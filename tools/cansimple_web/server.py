#!/usr/bin/env python3
"""Zero-dependency Web Control Console server for CBA03 ODrive CANSimple (CAN FD / Classic CAN).

Protocol source of truth:
  - middleware/can_proto.h & middleware/can_proto.c
  - middleware/foc_ctrl.h & middleware/foc_ctrl.c
  - app/app.c & drivers/kth7823.c
  - docs/cba03_cansimple.dbc
"""

from __future__ import annotations

import argparse
from collections import deque
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import math
from pathlib import Path
import queue
import socket
import struct
import subprocess
import threading
import time
from typing import Any
from urllib.parse import urlparse

# Linux SocketCAN constants (<linux/can.h> & <linux/can/raw.h>)
AF_CAN = getattr(socket, "AF_CAN", 29)
CAN_RAW = getattr(socket, "CAN_RAW", 1)
SOL_CAN_RAW = getattr(socket, "SOL_CAN_RAW", 101)
CAN_RAW_FD_FRAMES = getattr(socket, "CAN_RAW_FD_FRAMES", 5)

CAN_MTU = 16
CANFD_MTU = 72
CANFD_BRS = 0x01
CAN_EFF_FLAG = 0x80000000
CAN_RTR_FLAG = 0x40000000
CAN_ERR_FLAG = 0x20000000
CAN_SFF_MASK = 0x000007FF

# CBA03 physical & firmware constants (from app/app.c, foc_ctrl.c, kth7823.h)
TWO_PI = 2.0 * math.pi
ROTOR_KT_NM_PER_A = 0.032
GEAR_RATIO = 9.0
ENCODER_CPR = 65536
VERNIER_SEC_RATIO = -30.0 / 27.0
DEFAULT_VEL_LIMIT_REV_S = 210.0 / TWO_PI  # ~33.4225 rev/s (2005 RPM rotor / 223 RPM out)
MIN_VEL_LIMIT_REV_S = 1.0 / TWO_PI        # ~0.1592 rev/s
MAX_VEL_LIMIT_REV_S = 220.0 / TWO_PI      # ~35.0141 rev/s
DEFAULT_CURRENT_LIMIT_A = 4.0
MIN_CURRENT_LIMIT_A = 0.5
MAX_CURRENT_LIMIT_A = 6.0
VBUS_MIN_V = 10.0
VBUS_MAX_V = 60.0
ALIGN_DURATION_S = 1.6  # 64000 ticks @ 40 kHz

# FOC fault bitmask (middleware/foc_ctrl.h)
FAULT_OVERVOLTAGE = 1 << 0
FAULT_UNDERVOLTAGE = 1 << 1
FAULT_OVERCURRENT = 1 << 2
FAULT_NOT_CALIBRATED = 1 << 3

# ODrive CANSimple command IDs (middleware/can_proto.h)
CMD_HEARTBEAT = 0x01
CMD_ESTOP = 0x02
CMD_SET_AXIS_STATE = 0x07
CMD_GET_ENCODER_ESTIMATES = 0x09
CMD_GET_ENCODER_COUNT = 0x0A
CMD_SET_CONTROLLER_MODE = 0x0B
CMD_SET_INPUT_POS = 0x0C
CMD_SET_INPUT_VEL = 0x0D
CMD_SET_INPUT_TORQUE = 0x0E
CMD_SET_LIMITS = 0x0F
CMD_GET_IQ = 0x14
CMD_GET_BUS_VOLT_CURR = 0x17
CMD_CLEAR_ERRORS = 0x18
CMD_GET_TORQUES = 0x1C

CMD_NAMES: dict[int, str] = {
    CMD_HEARTBEAT: "Heartbeat",
    CMD_ESTOP: "Estop",
    CMD_SET_AXIS_STATE: "Set_Axis_State",
    CMD_GET_ENCODER_ESTIMATES: "Get_Encoder_Estimates",
    CMD_GET_ENCODER_COUNT: "Get_Encoder_Count",
    CMD_SET_CONTROLLER_MODE: "Set_Controller_Mode",
    CMD_SET_INPUT_POS: "Set_Input_Pos",
    CMD_SET_INPUT_VEL: "Set_Input_Vel",
    CMD_SET_INPUT_TORQUE: "Set_Input_Torque",
    CMD_SET_LIMITS: "Set_Limits",
    CMD_GET_IQ: "Get_Iq",
    CMD_GET_BUS_VOLT_CURR: "Get_Bus_Voltage_Current",
    CMD_CLEAR_ERRORS: "Clear_Errors",
    CMD_GET_TORQUES: "Get_Torques",
}

STATE_NAMES: dict[int, str] = {
    0: "UNDEFINED",
    1: "IDLE",
    3: "FULL_CALIBRATION",
    7: "ENCODER_OFFSET_CAL",
    8: "CLOSED_LOOP",
}

CTRL_MODE_NAMES: dict[int, str] = {
    1: "TORQUE",
    2: "VELOCITY",
    3: "POSITION",
}

QUERYABLE_CMDS = {
    CMD_GET_ENCODER_ESTIMATES,
    CMD_GET_ENCODER_COUNT,
    CMD_GET_IQ,
    CMD_GET_BUS_VOLT_CURR,
    CMD_GET_TORQUES,
}

STATIC_DIR = Path(__file__).resolve().parent
STATIC_ASSETS: dict[str, tuple[str, str]] = {
    "/": ("index.html", "text/html; charset=utf-8"),
    "/index.html": ("index.html", "text/html; charset=utf-8"),
}

PROTOCOL_SPEC: dict[str, Any] = {
    "kt_nm_per_a": ROTOR_KT_NM_PER_A,
    "gear_ratio": GEAR_RATIO,
    "encoder_cpr": ENCODER_CPR,
    "vernier_ratio": VERNIER_SEC_RATIO,
    "default_vel_limit_rev_s": round(DEFAULT_VEL_LIMIT_REV_S, 3),
    "min_vel_limit_rev_s": round(MIN_VEL_LIMIT_REV_S, 3),
    "max_vel_limit_rev_s": round(MAX_VEL_LIMIT_REV_S, 3),
    "default_current_limit_a": DEFAULT_CURRENT_LIMIT_A,
    "min_current_limit_a": MIN_CURRENT_LIMIT_A,
    "max_current_limit_a": MAX_CURRENT_LIMIT_A,
    "vbus_min_v": VBUS_MIN_V,
    "vbus_max_v": VBUS_MAX_V,
    "align_duration_s": ALIGN_DURATION_S,
}


def clamp(val: float, lo: float, hi: float) -> float:
    return max(lo, min(hi, val))


def make_arb_id(node_id: int, cmd_id: int) -> int:
    return ((node_id & 0x3F) << 5) | (cmd_id & 0x1F)


def split_arb_id(arb_id: int) -> tuple[int, int]:
    return (arb_id >> 5) & 0x3F, arb_id & 0x1F


def list_can_interfaces() -> list[dict[str, Any]]:
    """Discover Linux SocketCAN interfaces with optional bitrate/FD metadata."""
    details_by_name: dict[str, dict[str, Any]] = {}
    try:
        raw = subprocess.check_output(
            ["ip", "-details", "-json", "link", "show", "type", "can"],
            text=True,
            timeout=1.5,
            stderr=subprocess.DEVNULL,
        )
        for item in json.loads(raw):
            name = item.get("ifname")
            if not name:
                continue
            info_data = item.get("linkinfo", {}).get("info_data", {})
            bt = info_data.get("bittiming", {})
            dbt = info_data.get("data_bittiming", {})
            flags = info_data.get("ctrlmode", [])
            details_by_name[name] = {
                "bitrate": bt.get("bitrate"),
                "dbitrate": dbt.get("bitrate"),
                "fd": "FD" in flags,
                "can_state": info_data.get("state", ""),
            }
    except Exception:
        pass

    ifaces: list[dict[str, Any]] = []
    net_dir = Path("/sys/class/net")
    if net_dir.is_dir():
        for entry in sorted(net_dir.iterdir()):
            try:
                dev_type = (entry / "type").read_text().strip()
                if dev_type == "280":  # ARPHRD_CAN
                    operstate = (entry / "operstate").read_text().strip().upper()
                    meta = details_by_name.get(entry.name, {})
                    ifaces.append(
                        {
                            "name": entry.name,
                            "state": operstate,
                            "bitrate": meta.get("bitrate"),
                            "dbitrate": meta.get("dbitrate"),
                            "fd": meta.get("fd"),
                            "can_state": meta.get("can_state", ""),
                        }
                    )
            except OSError:
                continue
    return ifaces


def pack_can_frame(
    arb_id: int, data: bytes, is_fd: bool, brs: bool, is_rtr: bool = False
) -> bytes:
    """Pack a Linux struct can_frame (16B) or struct canfd_frame (72B)."""
    cid = arb_id & CAN_SFF_MASK
    if is_fd:
        if len(data) > 64:
            raise ValueError("CAN FD payload exceeds 64 bytes")
        flags = CANFD_BRS if brs else 0
        padded = data.ljust(64, b"\x00")
        return struct.pack("<IBB2x64s", cid, len(data), flags, padded)
    if len(data) > 8:
        raise ValueError("Classic CAN payload exceeds 8 bytes")
    if is_rtr:
        cid |= CAN_RTR_FLAG
    padded = data.ljust(8, b"\x00")
    return struct.pack("<IB3x8s", cid, len(data), padded)


def unpack_can_frame(raw: bytes) -> tuple[int, bytes, bool, bool, bool, bool, bool]:
    """Unpack Linux SocketCAN frame -> (arb_id, data, is_fd, brs, is_rtr, is_eff, is_err)."""
    if len(raw) == CANFD_MTU:
        cid, length, flags, data = struct.unpack("<IBB2x64s", raw)
        is_eff = bool(cid & CAN_EFF_FLAG)
        is_err = bool(cid & CAN_ERR_FLAG)
        length = min(length, 64)
        return (
            cid & CAN_SFF_MASK,
            data[:length],
            True,
            bool(flags & CANFD_BRS),
            False,
            is_eff,
            is_err,
        )
    if len(raw) == CAN_MTU:
        cid, dlc, data = struct.unpack("<IB3x8s", raw)
        is_eff = bool(cid & CAN_EFF_FLAG)
        is_rtr = bool(cid & CAN_RTR_FLAG)
        is_err = bool(cid & CAN_ERR_FLAG)
        dlc = min(dlc, 8)
        return (
            cid & CAN_SFF_MASK,
            data[:dlc],
            False,
            False,
            is_rtr,
            is_eff,
            is_err,
        )
    raise ValueError(f"Unexpected CAN frame length: {len(raw)}")


def encode_command(cmd: str, params: dict[str, Any]) -> tuple[int, bytes, bool]:
    """Encode high-level ODrive CANSimple command -> (cmd_id, payload, is_rtr)."""
    if cmd == "estop":
        return CMD_ESTOP, b"", False
    if cmd == "clear_errors":
        return CMD_CLEAR_ERRORS, b"", False
    if cmd == "set_axis_state":
        state = int(params.get("state", 1))
        if state < 0 or state > 255:
            raise ValueError("Axis state out of range [0..255]")
        return CMD_SET_AXIS_STATE, struct.pack("<I", state), False
    if cmd == "set_controller_mode":
        ctrl_mode = int(params.get("control_mode", 2))
        input_mode = int(params.get("input_mode", 1))
        return CMD_SET_CONTROLLER_MODE, struct.pack("<II", ctrl_mode, input_mode), False
    if cmd == "set_input_pos":
        pos = float(params.get("pos", 0.0))
        vel_ff = int(round(float(params.get("vel_ff", 0.0)) * 1000.0))
        trq_ff = int(round(float(params.get("torque_ff", 0.0)) * 1000.0))
        vel_ff = max(-32768, min(32767, vel_ff))
        trq_ff = max(-32768, min(32767, trq_ff))
        return CMD_SET_INPUT_POS, struct.pack("<fhh", pos, vel_ff, trq_ff), False
    if cmd == "set_input_vel":
        vel = float(params.get("vel", 0.0))
        trq_ff = float(params.get("torque_ff", 0.0))
        return CMD_SET_INPUT_VEL, struct.pack("<ff", vel, trq_ff), False
    if cmd == "set_input_torque":
        torque = float(params.get("torque", 0.0))
        return CMD_SET_INPUT_TORQUE, struct.pack("<f", torque), False
    if cmd == "set_limits":
        vel_limit = float(params.get("vel_limit", DEFAULT_VEL_LIMIT_REV_S))
        current_limit = float(params.get("current_limit", DEFAULT_CURRENT_LIMIT_A))
        return CMD_SET_LIMITS, struct.pack("<ff", vel_limit, current_limit), False
    if cmd == "query":
        qcmd = int(params.get("cmd_id", CMD_GET_TORQUES))
        if qcmd not in QUERYABLE_CMDS:
            raise ValueError(f"Command 0x{qcmd:02X} is not queryable")
        return qcmd, b"", bool(params.get("rtr", False))
    raise ValueError(f"Unknown command: {cmd}")


def decode_telemetry(cmd_id: int, data: bytes) -> dict[str, Any] | None:
    """Decode ODrive CANSimple motor-to-host telemetry payload."""
    if cmd_id == CMD_HEARTBEAT and len(data) >= 6:
        axis_error, axis_state, flags = struct.unpack("<IBB", data[:6])
        return {
            "axis_error": axis_error,
            "axis_state": axis_state,
            "axis_state_name": STATE_NAMES.get(axis_state, f"STATE_{axis_state}"),
            "flags": flags,
            "calibrated": bool(flags & 0x01),
        }
    if cmd_id == CMD_GET_ENCODER_ESTIMATES and len(data) >= 8:
        pos, vel = struct.unpack("<ff", data[:8])
        return {"pos_turns": pos, "vel_turns_s": vel}
    if cmd_id == CMD_GET_ENCODER_COUNT and len(data) >= 8:
        shadow, cpr = struct.unpack("<ii", data[:8])
        return {"shadow_count": shadow, "count_in_cpr": cpr}
    if cmd_id == CMD_GET_IQ and len(data) >= 8:
        iq_set, iq_meas = struct.unpack("<ff", data[:8])
        return {"iq_setpoint_a": iq_set, "iq_measured_a": iq_meas}
    if cmd_id == CMD_GET_BUS_VOLT_CURR and len(data) >= 8:
        vbus, ibus = struct.unpack("<ff", data[:8])
        return {"bus_voltage_v": vbus, "bus_current_a": ibus}
    if cmd_id == CMD_GET_TORQUES and len(data) >= 8:
        t_tgt, t_est = struct.unpack("<ff", data[:8])
        return {"torque_target_nm": t_tgt, "torque_estimate_nm": t_est}
    return None


def decode_command_summary(cmd_id: int, data: bytes, is_rtr: bool) -> dict[str, Any] | None:
    """Decode host-to-motor command payload for human-readable bus monitor display."""
    if is_rtr or (cmd_id in QUERYABLE_CMDS and len(data) == 0):
        return {"query": CMD_NAMES.get(cmd_id, f"0x{cmd_id:02X}")}
    if cmd_id == CMD_ESTOP:
        return {"action": "E-STOP"}
    if cmd_id == CMD_CLEAR_ERRORS:
        return {"action": "CLEAR_ERRORS"}
    if cmd_id == CMD_SET_AXIS_STATE and len(data) >= 4:
        st = struct.unpack("<I", data[:4])[0]
        return {"requested_state": st, "state_name": STATE_NAMES.get(st, f"STATE_{st}")}
    if cmd_id == CMD_SET_CONTROLLER_MODE and len(data) >= 8:
        cm, im = struct.unpack("<II", data[:8])
        return {
            "control_mode": cm,
            "control_mode_name": CTRL_MODE_NAMES.get(cm, f"MODE_{cm}"),
            "input_mode": im,
        }
    if cmd_id == CMD_SET_INPUT_POS and len(data) >= 4:
        pos = struct.unpack("<f", data[:4])[0]
        vel_ff = struct.unpack("<h", data[4:6])[0] * 0.001 if len(data) >= 6 else 0.0
        trq_ff = struct.unpack("<h", data[6:8])[0] * 0.001 if len(data) >= 8 else 0.0
        return {"pos_turns": pos, "vel_ff": vel_ff, "torque_ff": trq_ff}
    if cmd_id == CMD_SET_INPUT_VEL and len(data) >= 4:
        vel = struct.unpack("<f", data[:4])[0]
        trq_ff = struct.unpack("<f", data[4:8])[0] if len(data) >= 8 else 0.0
        return {"vel_turns_s": vel, "torque_ff": trq_ff}
    if cmd_id == CMD_SET_INPUT_TORQUE and len(data) >= 4:
        trq = struct.unpack("<f", data[:4])[0]
        return {"torque_nm": trq}
    if cmd_id == CMD_SET_LIMITS and len(data) >= 8:
        vlim, ilim = struct.unpack("<ff", data[:8])
        return {"vel_limit_rev_s": vlim, "current_limit_a": ilim}
    return None


class MockMotorSim:
    """Physics & state-machine simulator matching CBA03 firmware (app.c & foc_ctrl.c)."""

    def __init__(self) -> None:
        self.reset()

    def reset(self) -> None:
        self.node_id = 0
        self.axis_state = 1  # IDLE
        self.ctrl_mode = 2   # VELOCITY (firmware boot default)
        self.calibrated = False
        self.axis_error = 0
        self.align_remaining_s = 0.0
        self.align_start_pos = 0.0
        self.pos = 0.0
        self.vel = 0.0
        self.target_pos = 0.0
        self.target_vel = 0.0
        self.target_torque = 0.0
        self.iq_set = 0.0
        self.iq_meas = 0.0
        self.vel_int = 0.0
        self.vel_limit = DEFAULT_VEL_LIMIT_REV_S
        self.current_limit = DEFAULT_CURRENT_LIMIT_A
        self.vbus = 24.2
        self.ibus = 0.05

    def handle_tx(self, node_id: int, cmd_id: int, payload: bytes) -> list[tuple[int, bytes]]:
        """Process incoming host command; return immediate query reply frames if any."""
        if node_id != self.node_id:
            return []

        if cmd_id == CMD_ESTOP:
            self.axis_state = 1
            self.align_remaining_s = 0.0
            self.iq_set = 0.0
            return []

        if cmd_id == CMD_CLEAR_ERRORS:
            self.axis_error = 0
            self.axis_state = 1
            self.align_remaining_s = 0.0
            return []

        if cmd_id == CMD_SET_AXIS_STATE and len(payload) >= 4:
            req = struct.unpack("<I", payload[:4])[0]
            if req == 1:
                self.axis_state = 1
                self.align_remaining_s = 0.0
            elif req in (3, 7):
                if self.axis_error == 0:
                    self.axis_state = 3
                    self.align_remaining_s = ALIGN_DURATION_S
                    self.align_start_pos = self.pos
            elif req == 8:
                if self.axis_error != 0:
                    pass
                elif not self.calibrated:
                    self.axis_error |= FAULT_NOT_CALIBRATED
                    self.axis_state = 1
                else:
                    # Firmware bump-less position latch on closed-loop entry
                    self.target_pos = self.pos
                    self.axis_state = 8
            return []

        if cmd_id == CMD_SET_CONTROLLER_MODE and len(payload) >= 8:
            cm = struct.unpack("<I", payload[:4])[0]
            if cm in (1, 2, 3):
                self.ctrl_mode = cm
            return []

        if cmd_id == CMD_SET_INPUT_POS and len(payload) >= 4:
            self.target_pos = struct.unpack("<f", payload[:4])[0]
            return []

        if cmd_id == CMD_SET_INPUT_VEL and len(payload) >= 4:
            self.target_vel = struct.unpack("<f", payload[:4])[0]
            return []

        if cmd_id == CMD_SET_INPUT_TORQUE and len(payload) >= 4:
            self.target_torque = struct.unpack("<f", payload[:4])[0]
            return []

        if cmd_id == CMD_SET_LIMITS and len(payload) >= 8:
            vlim, ilim = struct.unpack("<ff", payload[:8])
            self.vel_limit = clamp(vlim, MIN_VEL_LIMIT_REV_S, MAX_VEL_LIMIT_REV_S)
            self.current_limit = clamp(ilim, MIN_CURRENT_LIMIT_A, MAX_CURRENT_LIMIT_A)
            return []

        if cmd_id == CMD_GET_ENCODER_ESTIMATES:
            return [(CMD_GET_ENCODER_ESTIMATES, self.pack_encoder())]
        if cmd_id == CMD_GET_ENCODER_COUNT:
            return [(CMD_GET_ENCODER_COUNT, self.pack_enc_count())]
        if cmd_id == CMD_GET_IQ:
            return [(CMD_GET_IQ, self.pack_iq())]
        if cmd_id == CMD_GET_BUS_VOLT_CURR:
            return [(CMD_GET_BUS_VOLT_CURR, self.pack_bus_vi())]
        if cmd_id == CMD_GET_TORQUES:
            return [(CMD_GET_TORQUES, self.pack_torques())]
        return []

    def inject_fault(self, mask: int) -> None:
        self.axis_error |= mask & 0xFFFFFFFF
        if self.axis_error != 0:
            self.axis_state = 1
            self.align_remaining_s = 0.0

    def step(self, dt: float) -> None:
        if self.axis_error != 0:
            self.axis_state = 1
            self.align_remaining_s = 0.0

        if self.axis_state == 3:  # Alignment sequence (~1.6 s)
            self.align_remaining_s -= dt
            progress = 1.0 - max(0.0, self.align_remaining_s) / ALIGN_DURATION_S
            # Small 1/14 rev electrical sweep out & back
            sweep = (1.0 / 14.0) * math.sin(progress * math.pi)
            target = self.align_start_pos + sweep
            self.vel = (target - self.pos) / max(dt, 1e-4)
            self.pos = target
            self.iq_set = 0.0
            self.iq_meas = 0.35 * math.sin(progress * math.pi)
            if self.align_remaining_s <= 0.0:
                self.calibrated = True
                self.axis_state = 1
                self.vel = 0.0
                self.iq_meas = 0.0
        elif self.axis_state == 8:  # Closed-loop control
            if self.ctrl_mode == 3:  # Position (cascaded P -> PI vel)
                pos_err = self.target_pos - self.pos
                vel_ref = clamp(pos_err * 8.0, -self.vel_limit, self.vel_limit)
                vel_err = vel_ref - self.vel
                self.vel_int = clamp(
                    self.vel_int + vel_err * 1.8 * dt,
                    -self.current_limit,
                    self.current_limit,
                )
                self.iq_set = clamp(
                    vel_err * 0.28 + self.vel_int,
                    -self.current_limit,
                    self.current_limit,
                )
            elif self.ctrl_mode == 2:  # Velocity (PI matching foc_ctrl.c)
                vel_ref = clamp(self.target_vel, -self.vel_limit, self.vel_limit)
                vel_err = vel_ref - self.vel
                self.vel_int = clamp(
                    self.vel_int + vel_err * 2.2 * dt,
                    -self.current_limit,
                    self.current_limit,
                )
                self.iq_set = clamp(
                    vel_err * 0.25 + self.vel_int,
                    -self.current_limit,
                    self.current_limit,
                )
            else:  # Torque (current)
                self.vel_int = 0.0
                iq_cmd = self.target_torque / ROTOR_KT_NM_PER_A
                self.iq_set = clamp(iq_cmd, -self.current_limit, self.current_limit)

            # First-order current & rotor inertia dynamics (~0.35 A no-load @ 30 rev/s)
            self.iq_meas += (self.iq_set - self.iq_meas) * 0.55
            viscous = 0.00022 * self.vel
            coulomb = 0.0045 * math.tanh(self.vel * 8.0)
            net_torque = self.iq_meas * ROTOR_KT_NM_PER_A - viscous - coulomb
            accel_rev_s2 = net_torque / 0.00035
            self.vel = clamp(
                self.vel + accel_rev_s2 * dt,
                -self.vel_limit * 1.15,
                self.vel_limit * 1.15,
            )
            self.pos += self.vel * dt
        else:  # IDLE coast-down
            self.vel_int = 0.0
            self.vel *= math.exp(-dt * 4.5)
            if abs(self.vel) < 1e-4:
                self.vel = 0.0
            self.pos += self.vel * dt
            self.iq_set = 0.0
            self.iq_meas *= 0.4

        # Realistic bus voltage droop & power draw
        p_mech = abs(self.iq_meas * ROTOR_KT_NM_PER_A * self.vel * TWO_PI)
        p_copper = (self.iq_meas ** 2) * 0.414 * 1.5
        self.vbus = 24.2 - min(1.2, (p_mech + p_copper) * 0.006)
        self.ibus = 0.06 + (p_mech + p_copper) / max(self.vbus, 1.0)

    def pack_heartbeat(self) -> bytes:
        flags = 0x01 if self.calibrated else 0x00
        return struct.pack("<IBB2x", self.axis_error, self.axis_state, flags)

    def pack_encoder(self) -> bytes:
        return struct.pack("<ff", self.pos, self.vel)

    def pack_enc_count(self) -> bytes:
        raw_pri = int(round(self.pos * ENCODER_CPR)) & 0xFFFF
        raw_sec = int(round(self.pos * VERNIER_SEC_RATIO * ENCODER_CPR)) & 0xFFFF
        return struct.pack("<ii", raw_pri, raw_sec)

    def pack_iq(self) -> bytes:
        return struct.pack("<ff", self.iq_set, self.iq_meas)

    def pack_bus_vi(self) -> bytes:
        return struct.pack("<ff", self.vbus, self.ibus)

    def pack_torques(self) -> bytes:
        return struct.pack(
            "<ff",
            self.iq_set * ROTOR_KT_NM_PER_A,
            self.iq_meas * ROTOR_KT_NM_PER_A,
        )


class CanBridge:
    """Thread-safe SocketCAN / Mock CANSimple bridge with SSE fan-out and stats."""

    def __init__(self) -> None:
        self._lock = threading.Lock()
        self._sock: socket.socket | None = None
        self._iface: str = ""
        self._is_fd: bool = True
        self._brs: bool = True
        self._mock: bool = False
        self._running: bool = False
        self._thread: threading.Thread | None = None
        self._nodes: dict[int, dict[str, Any]] = {}
        self._frames: deque[dict[str, Any]] = deque(maxlen=300)
        self._subscribers: list[queue.Queue[str]] = []
        self._rx_ts_window: deque[float] = deque(maxlen=500)
        self._rx_total: int = 0
        self._tx_total: int = 0
        self._err_frames: int = 0
        self._mock_sim = MockMotorSim()

    def _stats_locked(self, now: float | None = None) -> dict[str, Any]:
        ts = now if now is not None else time.time()
        cutoff = ts - 1.0
        while self._rx_ts_window and self._rx_ts_window[0] < cutoff:
            self._rx_ts_window.popleft()
        return {
            "rx_total": self._rx_total,
            "tx_total": self._tx_total,
            "rx_hz": len(self._rx_ts_window),
            "err_frames": self._err_frames,
        }

    def _nodes_copy_locked(self) -> dict[str, dict[str, Any]]:
        return {str(k): dict(v) for k, v in self._nodes.items()}

    def status(self) -> dict[str, Any]:
        with self._lock:
            return {
                "connected": self._running,
                "iface": self._iface,
                "is_fd": self._is_fd,
                "brs": self._brs,
                "mock": self._mock,
                "nodes": self._nodes_copy_locked(),
                "stats": self._stats_locked(),
                "ifaces": list_can_interfaces(),
                "spec": PROTOCOL_SPEC,
            }

    def connect(
        self, iface: str, is_fd: bool = True, brs: bool = True, mock: bool = False
    ) -> dict[str, Any]:
        self.disconnect()
        with self._lock:
            self._iface = "mock" if mock else iface
            self._is_fd = is_fd
            self._brs = brs
            self._mock = mock
            self._nodes.clear()
            self._frames.clear()
            self._rx_ts_window.clear()
            self._rx_total = 0
            self._tx_total = 0
            self._err_frames = 0

            if mock:
                self._mock_sim.reset()
            else:
                sock = socket.socket(AF_CAN, socket.SOCK_RAW, CAN_RAW)
                sock.setsockopt(SOL_CAN_RAW, CAN_RAW_FD_FRAMES, 1)
                sock.settimeout(0.1)
                sock.bind((iface,))
                self._sock = sock

            self._running = True
            target = self._mock_loop if mock else self._rx_loop
            self._thread = threading.Thread(target=target, daemon=True)
            self._thread.start()

        st = self.status()
        self._publish("status", st)
        return st

    def disconnect(self) -> dict[str, Any]:
        with self._lock:
            was_running = self._running
            self._running = False
            sock = self._sock
            self._sock = None
            thread = self._thread
            self._thread = None
        if sock is not None:
            try:
                sock.close()
            except OSError:
                pass
        if thread is not None and thread.is_alive():
            thread.join(timeout=1.0)
        st = self.status()
        if was_running:
            self._publish("status", st)
        return st

    def send_command(
        self, node_id: int, cmd: str, params: dict[str, Any]
    ) -> dict[str, Any]:
        if node_id < 0 or node_id > 63:
            raise ValueError("Node ID must be in [0..63]")
        cmd_id, payload, is_rtr = encode_command(cmd, params)
        arb_id = make_arb_id(node_id, cmd_id)
        return self._send_internal(arb_id, payload, None, None, is_rtr)

    def send_raw(
        self,
        arb_id: int,
        data_hex: str,
        is_fd: bool | None = None,
        brs: bool | None = None,
        is_rtr: bool = False,
    ) -> dict[str, Any]:
        if arb_id < 0 or arb_id > CAN_SFF_MASK:
            raise ValueError("Standard 11-bit arb_id must be in [0x000..0x7FF]")
        cleaned = data_hex.replace(" ", "").replace(",", "").replace("0x", "").strip()
        payload = bytes.fromhex(cleaned) if cleaned else b""
        if len(payload) > 8:
            raise ValueError("CBA03 CANSimple payload length must be <= 8 bytes")
        return self._send_internal(arb_id, payload, is_fd, brs, is_rtr)

    def inject_mock_fault(self, fault_mask: int) -> dict[str, Any]:
        with self._lock:
            if not self._running or not self._mock:
                raise RuntimeError("Fault injection is only available in mock simulation mode")
            self._mock_sim.inject_fault(fault_mask)
        return {"ok": True, "fault_mask": fault_mask}

    def _send_internal(
        self,
        arb_id: int,
        payload: bytes,
        is_fd_override: bool | None,
        brs_override: bool | None,
        is_rtr: bool,
    ) -> dict[str, Any]:
        node_id, cmd_id = split_arb_id(arb_id)
        with self._lock:
            if not self._running:
                raise RuntimeError("CAN interface is not connected")
            is_fd = self._is_fd if is_fd_override is None else is_fd_override
            brs = (self._brs if brs_override is None else brs_override) and is_fd
            mock = self._mock
            sock = self._sock

        effective_rtr = is_rtr and not is_fd
        if mock:
            with self._lock:
                replies = self._mock_sim.handle_tx(node_id, cmd_id, payload)
        else:
            raw = pack_can_frame(arb_id, payload, is_fd=is_fd, brs=brs, is_rtr=effective_rtr)
            assert sock is not None
            sock.send(raw)
            replies = []

        decoded_tx = decode_command_summary(cmd_id, payload, effective_rtr)
        frame_rec = self._record_frame(
            "TX", arb_id, node_id, cmd_id, payload, is_fd, brs, effective_rtr, decoded_tx
        )

        if mock and replies:
            for reply_cmd, reply_data in replies:
                self._record_frame(
                    "RX",
                    make_arb_id(node_id, reply_cmd),
                    node_id,
                    reply_cmd,
                    reply_data,
                    True,
                    True,
                    False,
                    decode_telemetry(reply_cmd, reply_data),
                )

        return {"ok": True, "frame": frame_rec}

    def subscribe(self) -> queue.Queue[str]:
        q: queue.Queue[str] = queue.Queue(maxsize=128)
        with self._lock:
            self._subscribers.append(q)
        return q

    def unsubscribe(self, q: queue.Queue[str]) -> None:
        with self._lock:
            if q in self._subscribers:
                self._subscribers.remove(q)

    def _publish(self, event: str, data: dict[str, Any]) -> None:
        msg = f"event: {event}\ndata: {json.dumps(data, separators=(',', ':'))}\n\n"
        with self._lock:
            subs = list(self._subscribers)
        for q in subs:
            try:
                q.put_nowait(msg)
            except queue.Full:
                try:
                    q.get_nowait()
                    q.put_nowait(msg)
                except queue.Empty:
                    pass

    def _record_frame(
        self,
        direction: str,
        arb_id: int,
        node_id: int,
        cmd_id: int,
        payload: bytes,
        is_fd: bool,
        brs: bool,
        is_rtr: bool,
        decoded: dict[str, Any] | None,
    ) -> dict[str, Any]:
        now = time.time()
        rec = {
            "ts": round(now, 4),
            "dir": direction,
            "arb_id": f"0x{arb_id:03X}",
            "node_id": node_id,
            "cmd_id": cmd_id,
            "cmd_hex": f"0x{cmd_id:02X}",
            "cmd_name": CMD_NAMES.get(cmd_id, f"CMD_0x{cmd_id:02X}"),
            "fd": is_fd,
            "brs": brs,
            "rtr": is_rtr,
            "len": len(payload),
            "hex": payload.hex(" ").upper(),
            "decoded": decoded,
        }
        with self._lock:
            if direction == "RX":
                self._rx_total += 1
                self._rx_ts_window.append(now)
                node = self._nodes.setdefault(node_id, {"node_id": node_id})
                if decoded is not None:
                    node.update(decoded)
                node["last_seen"] = rec["ts"]
            else:
                self._tx_total += 1
            self._frames.append(rec)
        self._publish("frame", rec)
        return rec

    def _publish_telemetry_snapshot(self, now: float) -> None:
        with self._lock:
            nodes = self._nodes_copy_locked()
            stats = self._stats_locked(now)
        self._publish("telemetry", {"ts": round(now, 4), "nodes": nodes, "stats": stats})

    def _rx_loop(self) -> None:
        last_snap = 0.0
        while True:
            with self._lock:
                if not self._running or self._sock is None:
                    break
                sock = self._sock
            try:
                raw = sock.recv(CANFD_MTU)
            except socket.timeout:
                now = time.time()
                if now - last_snap >= 0.04:
                    last_snap = now
                    self._publish_telemetry_snapshot(now)
                continue
            except OSError:
                break

            try:
                arb_id, payload, is_fd, brs, is_rtr, is_eff, is_err = unpack_can_frame(raw)
            except ValueError:
                continue

            if is_err:
                with self._lock:
                    self._err_frames += 1
                continue
            if is_eff or is_rtr:
                continue

            node_id, cmd_id = split_arb_id(arb_id)
            decoded = decode_telemetry(cmd_id, payload)
            self._record_frame(
                "RX", arb_id, node_id, cmd_id, payload, is_fd, brs, False, decoded
            )

            now = time.time()
            if now - last_snap >= 0.025:
                last_snap = now
                self._publish_telemetry_snapshot(now)

    def _mock_loop(self) -> None:
        dt = 0.02  # 50 Hz fast telemetry
        tick = 0
        while True:
            t0 = time.monotonic()
            with self._lock:
                if not self._running:
                    break
                self._mock_sim.step(dt)
                nid = self._mock_sim.node_id
                enc_bytes = self._mock_sim.pack_encoder()
                iq_bytes = self._mock_sim.pack_iq()
                tick += 1
                slow_tick = (tick % 5) == 0
                hb_bytes = self._mock_sim.pack_heartbeat() if slow_tick else b""
                vi_bytes = self._mock_sim.pack_bus_vi() if slow_tick else b""
                cnt_bytes = self._mock_sim.pack_enc_count() if slow_tick else b""

            # 50 Hz: Get_Encoder_Estimates (0x09) & Get_Iq (0x14)
            self._record_frame(
                "RX",
                make_arb_id(nid, CMD_GET_ENCODER_ESTIMATES),
                nid,
                CMD_GET_ENCODER_ESTIMATES,
                enc_bytes,
                True,
                True,
                False,
                decode_telemetry(CMD_GET_ENCODER_ESTIMATES, enc_bytes),
            )
            self._record_frame(
                "RX",
                make_arb_id(nid, CMD_GET_IQ),
                nid,
                CMD_GET_IQ,
                iq_bytes,
                True,
                True,
                False,
                decode_telemetry(CMD_GET_IQ, iq_bytes),
            )

            # 10 Hz: Heartbeat (0x01), Bus V/I (0x17), Encoder Count (0x0A)
            if slow_tick:
                self._record_frame(
                    "RX",
                    make_arb_id(nid, CMD_HEARTBEAT),
                    nid,
                    CMD_HEARTBEAT,
                    hb_bytes,
                    True,
                    True,
                    False,
                    decode_telemetry(CMD_HEARTBEAT, hb_bytes),
                )
                self._record_frame(
                    "RX",
                    make_arb_id(nid, CMD_GET_BUS_VOLT_CURR),
                    nid,
                    CMD_GET_BUS_VOLT_CURR,
                    vi_bytes,
                    True,
                    True,
                    False,
                    decode_telemetry(CMD_GET_BUS_VOLT_CURR, vi_bytes),
                )
                self._record_frame(
                    "RX",
                    make_arb_id(nid, CMD_GET_ENCODER_COUNT),
                    nid,
                    CMD_GET_ENCODER_COUNT,
                    cnt_bytes,
                    True,
                    True,
                    False,
                    decode_telemetry(CMD_GET_ENCODER_COUNT, cnt_bytes),
                )

            self._publish_telemetry_snapshot(time.time())
            elapsed = time.monotonic() - t0
            sleep_s = dt - elapsed
            if sleep_s > 0:
                time.sleep(sleep_s)


BRIDGE = CanBridge()


class WebHandler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, format: str, *args: Any) -> None:
        return

    def _send_bytes(self, code: int, content_type: str, body: bytes) -> None:
        self.send_response(code)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def _send_json(self, code: int, payload: dict[str, Any]) -> None:
        body = json.dumps(payload, separators=(",", ":")).encode("utf-8")
        self._send_bytes(code, "application/json; charset=utf-8", body)

    def _read_json(self) -> dict[str, Any]:
        length = int(self.headers.get("Content-Length", "0"))
        if length > 65536:
            raise ValueError("Request body too large")
        raw = self.rfile.read(length) if length > 0 else b"{}"
        data = json.loads(raw.decode("utf-8"))
        if not isinstance(data, dict):
            raise ValueError("JSON payload must be an object")
        return data

    def do_GET(self) -> None:
        path = urlparse(self.path).path

        asset = STATIC_ASSETS.get(path)
        if asset is not None:
            filename, mime = asset
            file_path = STATIC_DIR / filename
            if not file_path.is_file():
                self._send_json(HTTPStatus.NOT_FOUND, {"error": f"Missing asset: {filename}"})
                return
            self._send_bytes(HTTPStatus.OK, mime, file_path.read_bytes())
            return

        if path == "/api/status":
            self._send_json(HTTPStatus.OK, BRIDGE.status())
            return

        if path == "/api/stream":
            self.send_response(HTTPStatus.OK)
            self.send_header("Content-Type", "text/event-stream; charset=utf-8")
            self.send_header("Cache-Control", "no-cache")
            self.send_header("Connection", "keep-alive")
            self.end_headers()
            q = BRIDGE.subscribe()
            try:
                init_msg = f"event: status\ndata: {json.dumps(BRIDGE.status(), separators=(',', ':'))}\n\n"
                self.wfile.write(init_msg.encode("utf-8"))
                self.wfile.flush()
                while True:
                    try:
                        msg = q.get(timeout=5.0)
                    except queue.Empty:
                        msg = ": keepalive\n\n"
                    self.wfile.write(msg.encode("utf-8"))
                    self.wfile.flush()
            except (BrokenPipeError, ConnectionResetError, OSError):
                pass
            finally:
                BRIDGE.unsubscribe(q)
            return

        self._send_json(HTTPStatus.NOT_FOUND, {"error": "Not found"})

    def do_POST(self) -> None:
        path = urlparse(self.path).path
        try:
            body = self._read_json()
            if path == "/api/connect":
                iface = str(body.get("iface", "can0"))
                is_fd = bool(body.get("is_fd", True))
                brs = bool(body.get("brs", True))
                mock = bool(body.get("mock", False))
                self._send_json(
                    HTTPStatus.OK, BRIDGE.connect(iface, is_fd=is_fd, brs=brs, mock=mock)
                )
                return
            if path == "/api/disconnect":
                self._send_json(HTTPStatus.OK, BRIDGE.disconnect())
                return
            if path == "/api/command":
                node_id = int(body.get("node_id", 0))
                cmd = str(body.get("cmd", ""))
                params = body.get("params") or {}
                self._send_json(HTTPStatus.OK, BRIDGE.send_command(node_id, cmd, params))
                return
            if path == "/api/raw":
                arb_id = int(body.get("arb_id", 0))
                data_hex = str(body.get("data_hex", ""))
                is_fd = body.get("is_fd")
                brs = body.get("brs")
                is_rtr = bool(body.get("is_rtr", False))
                self._send_json(
                    HTTPStatus.OK,
                    BRIDGE.send_raw(
                        arb_id,
                        data_hex,
                        is_fd=None if is_fd is None else bool(is_fd),
                        brs=None if brs is None else bool(brs),
                        is_rtr=is_rtr,
                    ),
                )
                return
            if path == "/api/mock/fault":
                mask = int(body.get("fault_mask", 0))
                self._send_json(HTTPStatus.OK, BRIDGE.inject_mock_fault(mask))
                return
            self._send_json(HTTPStatus.NOT_FOUND, {"error": "Not found"})
        except Exception as exc:
            self._send_json(HTTPStatus.BAD_REQUEST, {"error": str(exc)})


def _detect_lan_ips() -> list[str]:
    """Best-effort detection of local IPv4 addresses (excluding loopback/docker)."""
    ips: list[str] = []
    try:
        out = subprocess.check_output(
            ["ip", "-4", "-o", "addr", "show", "scope", "global"],
            text=True,
            timeout=2.0,
        )
        for line in out.splitlines():
            parts = line.split()
            if len(parts) >= 4:
                iface = parts[1]
                ip = parts[3].split("/")[0]
                if not iface.startswith(("docker", "br-", "veth")):
                    ips.append(f"{ip} ({iface})")
    except Exception:
        pass
    if not ips:
        try:
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
                s.connect(("8.8.8.8", 80))
                ips.append(str(s.getsockname()[0]))
        except OSError:
            pass
    return ips


def main() -> None:
    parser = argparse.ArgumentParser(description="CBA03 ODrive CANSimple Web Console Server")
    parser.add_argument("--host", default="0.0.0.0", help="Bind address (default: 0.0.0.0)")
    parser.add_argument("--port", type=int, default=8785, help="HTTP port (default: 8785)")
    parser.add_argument("--iface", default="", help="Auto-connect CAN interface (e.g. can0)")
    parser.add_argument("--mock", action="store_true", help="Auto-start in mock simulation mode")
    args = parser.parse_args()

    if args.mock:
        BRIDGE.connect("mock", is_fd=True, brs=True, mock=True)
    elif args.iface:
        try:
            BRIDGE.connect(args.iface, is_fd=True, brs=True, mock=False)
        except OSError as exc:
            print(f"[WARN] Failed to auto-connect {args.iface}: {exc}")

    server = ThreadingHTTPServer((args.host, args.port), WebHandler)
    print(f"CBA03 ODrive CANSimple Web Console listening on http://{args.host}:{args.port}")
    if args.host == "0.0.0.0":
        print(f"  Local: http://127.0.0.1:{args.port}")
        for ip_info in _detect_lan_ips():
            ip = ip_info.split()[0]
            print(f"  LAN:   http://{ip}:{args.port}  [{ip_info}]")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nShutting down...")
    finally:
        BRIDGE.disconnect()
        server.server_close()


if __name__ == "__main__":
    main()
