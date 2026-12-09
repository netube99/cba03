#!/usr/bin/env python3
"""Lightweight BARR-C:2018 format, clang-tidy, and whitelist architecture gate for keel."""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import dataclasses
import json
import os
import posixpath
import re
import shutil
import stat
import subprocess
import sys
from pathlib import Path

ROOT_DIR = Path(__file__).resolve().parent.parent

SELF_DIRS = ("targets", "middleware", "core", "drivers", "bsp", "tests")
ARCH_ISOLATED_DIRS = ("targets", "middleware", "core", "drivers")
TIDY_DIRS = (
    "targets",
    "middleware",
    "core",
    "drivers",
    "bsp/mcu/host",
    "bsp/boards/host_sim",
    "tests",
)
C_EXTENSIONS = {".c", ".h"}

BLOCK_COMMENT_RE = re.compile(r"/\*.*?\*/", re.DOTALL)
LINE_COMMENT_RE = re.compile(r"//[^\n]*")
CMAKE_COMMENT_RE = re.compile(r"#[^\n]*")
INCLUDE_RE = re.compile(r'^\s*#\s*include\s*([<"])([^">]+)[">]', re.MULTILINE)
FIND_PROGRAM_RE = re.compile(r"find_program\(\s*\w+\s+([^\s\)]+)")
GITMODULE_PATH_RE = re.compile(r"^\s*path\s*=\s*(.+?)\s*$", re.MULTILINE)
MCU_CMAKE_REF_RE = re.compile(r"bsp/mcu/([A-Za-z0-9_.-]+)/mcu\.cmake")
THIRD_PARTY_REF_RE = re.compile(r"third_party/([A-Za-z0-9_.-]+)")

# Strict C17 standard headers (+ <atomic> for C++17 ringbuf.h interop guard)
BSP_DOMAIN_HEADER_RE = re.compile(r"^bsp/bsp(?:_[a-z0-9_]+)?\.h$")
SU_LINE_RE = re.compile(r"^(.+?):(\d+):(\d+):(.+?)\t(\d+)\t(\S+)$")
C17_STD_HEADERS = {
    "assert.h",
    "complex.h",
    "ctype.h",
    "errno.h",
    "fenv.h",
    "float.h",
    "inttypes.h",
    "iso646.h",
    "limits.h",
    "locale.h",
    "math.h",
    "setjmp.h",
    "signal.h",
    "stdalign.h",
    "stdarg.h",
    "stdatomic.h",
    "stdbool.h",
    "stddef.h",
    "stdint.h",
    "stdio.h",
    "stdlib.h",
    "stdnoreturn.h",
    "string.h",
    "tgmath.h",
    "time.h",
    "uchar.h",
    "wchar.h",
    "wctype.h",
    "atomic",
}

CORE_GENERATED_HEADERS = {
    "fw_meta_gen.h",
    "keel_osal_cfg.h",
}

# Portable standalone third-party headers explicitly permitted in middleware/
PORTABLE_MIDDLEWARE_HEADERS: set[str] = set()

# FreeRTOS native headers permitted ONLY in Zone B (app/ and middleware/rtos/)
FREERTOS_NATIVE_HEADERS = {
    "FreeRTOS.h",
    "task.h",
    "queue.h",
    "semphr.h",
    "event_groups.h",
    "stream_buffer.h",
    "message_buffer.h",
    "timers.h",
    "projdefs.h",
}


@dataclasses.dataclass(frozen=True)
class TargetPolicy:
    use_drivers: bool = True
    use_middleware: bool = True
    allow_freertos: bool = True


@dataclasses.dataclass(frozen=True)
class PresetInfo:
    name: str
    binary_dir: Path
    board: str
    board_rev: str
    target: str
    osal_backend: str
    diag_backend: str
    sanitizer: str
    toolchain_file: Path | None


def _default_target_name() -> str:
    targets_root = ROOT_DIR / "targets"
    if targets_root.exists():
        found = sorted(
            p.name
            for p in targets_root.iterdir()
            if p.is_dir() and (p / "target.cmake").exists()
        )
        if len(found) == 1:
            return found[0]
        if "app" in found:
            return "app"
        if found:
            return found[0]
    return "app"


def _strip_cmake_comments(text: str) -> str:
    return CMAKE_COMMENT_RE.sub("", text)


def _parse_target_policy(target_name: str) -> TargetPolicy:
    cmake_path = ROOT_DIR / "targets" / target_name / "target.cmake"
    if not cmake_path.exists():
        return TargetPolicy()
    text = _strip_cmake_comments(cmake_path.read_text(encoding="utf-8", errors="replace"))

    use_drivers = True
    matches = re.findall(r"set\(\s*KEEL_TARGET_USE_DRIVERS\s+([^\s\)]+)", text)
    if matches:
        use_drivers = matches[-1].strip('"\'').upper() not in ("OFF", "0", "FALSE")

    use_middleware = True
    matches = re.findall(r"set\(\s*KEEL_TARGET_USE_MIDDLEWARE\s+([^\s\)]+)", text)
    if matches:
        use_middleware = matches[-1].strip('"\'').upper() not in ("OFF", "0", "FALSE")

    allow_freertos = True
    matches = re.findall(r"set\(\s*KEEL_TARGET_ALLOWED_OSAL\s+([^\)]+)\)", text)
    if matches:
        tokens = [t.strip('"\'') for t in matches[-1].split()]
        allow_freertos = "freertos" in tokens

    return TargetPolicy(
        use_drivers=use_drivers,
        use_middleware=use_middleware,
        allow_freertos=allow_freertos,
    )


def _expand_preset_vars(value: str, preset_name: str) -> str:
    return value.replace("${sourceDir}", str(ROOT_DIR)).replace(
        "${presetName}", preset_name
    )


def _resolve_preset_entry(
    name: str,
    raw_map: dict[str, dict],
    visiting: set[str],
) -> dict:
    if name in visiting:
        raise ValueError(f"Cyclic preset inheritance detected at '{name}'")
    entry = raw_map[name]
    visiting.add(name)

    merged: dict = {"cacheVariables": {}}
    inherits = entry.get("inherits", [])
    if isinstance(inherits, str):
        inherits = [inherits]
    for parent_name in inherits:
        if parent_name not in raw_map:
            raise ValueError(f"Preset '{name}' inherits unknown preset '{parent_name}'")
        parent = _resolve_preset_entry(parent_name, raw_map, visiting)
        for k, v in parent.items():
            if k == "cacheVariables":
                merged["cacheVariables"].update(v)
            elif k not in ("name", "hidden", "inherits"):
                merged[k] = v

    for k, v in entry.items():
        if k == "cacheVariables":
            merged["cacheVariables"].update(v)
        else:
            merged[k] = v

    visiting.remove(name)
    return merged


def discover_presets() -> list[PresetInfo]:
    presets_path = ROOT_DIR / "CMakePresets.json"
    if not presets_path.exists():
        return []
    data = json.loads(presets_path.read_text(encoding="utf-8"))
    entries = data.get("configurePresets", [])
    raw_map = {e["name"]: e for e in entries if e.get("name")}
    result: list[PresetInfo] = []
    for raw_entry in entries:
        if raw_entry.get("hidden", False):
            continue
        name = raw_entry.get("name", "")
        if not name:
            continue
        entry = _resolve_preset_entry(name, raw_map, set())
        raw_bin = entry.get("binaryDir", f"${{sourceDir}}/build/{name}")
        binary_dir = Path(_expand_preset_vars(raw_bin, name))
        cache = entry.get("cacheVariables", {})
        raw_tc = cache.get("CMAKE_TOOLCHAIN_FILE")
        target_name = str(cache.get("KEEL_TARGET", "")).strip() or _default_target_name()
        result.append(
            PresetInfo(
                name=name,
                binary_dir=binary_dir,
                board=str(cache.get("BOARD", "host_sim")),
                board_rev=str(cache.get("BOARD_REV", "1_0")),
                target=target_name,
                osal_backend=str(cache.get("KEEL_OSAL_BACKEND", "baremetal")),
                diag_backend=str(cache.get("KEEL_DIAG_BACKEND", "uart")),
                sanitizer=str(cache.get("KEEL_SANITIZER", "none")),
                toolchain_file=(
                    Path(_expand_preset_vars(str(raw_tc), name)) if raw_tc else None
                ),
            )
        )
    return result


def _required_toolchain_program(tc_path: Path) -> str | None:
    if tc_path.exists():
        text = tc_path.read_text(encoding="utf-8", errors="replace")
        for match in FIND_PROGRAM_RE.finditer(text):
            prog = match.group(1).strip('"\'')
            if prog.endswith("gcc") or prog.endswith("clang"):
                return prog
    if "arm-none-eabi" in tc_path.name:
        return "arm-none-eabi-gcc"
    return None


def _registered_third_party_submodules() -> set[str]:
    gitmodules = ROOT_DIR / ".gitmodules"
    if not gitmodules.exists():
        return set()
    names: set[str] = set()
    text = gitmodules.read_text(encoding="utf-8", errors="replace")
    for raw_path in GITMODULE_PATH_RE.findall(text):
        norm = posixpath.normpath(raw_path)
        if norm.startswith("third_party/"):
            sub_name = norm.split("/", 2)[1]
            if sub_name:
                names.add(sub_name)
    return names


def _board_required_submodules(board_name: str) -> list[str]:
    registered = _registered_third_party_submodules() - {"freertos_kernel", "segger_rtt"}
    if not registered:
        return []

    board_cmake = ROOT_DIR / "bsp" / "boards" / board_name / "board.cmake"
    if not board_cmake.exists():
        return []

    cmake_texts = [_strip_cmake_comments(board_cmake.read_text(encoding="utf-8", errors="replace"))]
    for mcu_name in MCU_CMAKE_REF_RE.findall(cmake_texts[0]):
        mcu_cmake = ROOT_DIR / "bsp" / "mcu" / mcu_name / "mcu.cmake"
        if mcu_cmake.exists():
            cmake_texts.append(
                _strip_cmake_comments(mcu_cmake.read_text(encoding="utf-8", errors="replace"))
            )

    found: set[str] = set()
    for text in cmake_texts:
        for ref in THIRD_PARTY_REF_RE.findall(text):
            if ref in registered:
                found.add(ref)
    return sorted(found)


def preset_skip_reason(preset: PresetInfo) -> str | None:
    if not (ROOT_DIR / "targets" / preset.target / "target.cmake").exists():
        return f"target '{preset.target}' not present"
    if not (ROOT_DIR / "bsp" / "boards" / preset.board / "board.cmake").exists():
        return f"board '{preset.board}' not present"
    if preset.osal_backend == "freertos":
        if not (ROOT_DIR / "bsp" / "rtos" / "freertos").exists():
            return "bsp/rtos/freertos not present"
        if not (ROOT_DIR / "third_party" / "freertos_kernel" / "tasks.c").exists():
            return "third_party/freertos_kernel not initialized"
    if preset.diag_backend in ("rtt", "both"):
        if not (ROOT_DIR / "third_party" / "segger_rtt" / "RTT" / "SEGGER_RTT.c").exists():
            return "third_party/segger_rtt not initialized"
    for submod in _board_required_submodules(preset.board):
        sub_dir = ROOT_DIR / "third_party" / submod
        if not sub_dir.exists() or not any(sub_dir.iterdir()):
            return f"third_party/{submod} not initialized"
    if preset.toolchain_file is not None:
        prog = _required_toolchain_program(preset.toolchain_file)
        if prog and not shutil.which(prog):
            return f"cross-compiler '{prog}' not found in PATH"
    return None


def find_primary_host_preset(presets: list[PresetInfo]) -> PresetInfo | None:
    eligible_host = [
        p
        for p in presets
        if p.board == "host_sim"
        and p.sanitizer == "none"
        and preset_skip_reason(p) is None
    ]
    for p in eligible_host:
        if p.name == "host_sim":
            return p
    return eligible_host[0] if eligible_host else None


def c_files_from_compile_db(
    cc_db: Path,
    include_prefixes: tuple[str, ...],
    exclude_prefixes: tuple[str, ...] = (),
) -> list[Path]:
    entries = json.loads(cc_db.read_text(encoding="utf-8"))
    root_resolved = ROOT_DIR.resolve()
    seen: set[Path] = set()
    files: list[Path] = []
    for item in entries:
        raw_file = item.get("file", "")
        if not raw_file:
            continue
        p = Path(raw_file)
        if not p.is_absolute():
            p = Path(item.get("directory", str(ROOT_DIR))) / p
        p = p.resolve()
        if p.suffix != ".c" or p in seen or not p.exists():
            continue
        try:
            rel_str = p.relative_to(root_resolved).as_posix()
        except ValueError:
            continue
        if not any(rel_str.startswith(prefix) for prefix in include_prefixes):
            continue
        if any(rel_str.startswith(prefix) for prefix in exclude_prefixes):
            continue
        seen.add(p)
        files.append(p)
    return sorted(files)


def iter_self_files(dirs: tuple[str, ...], exts: set[str]) -> list[Path]:
    files: list[Path] = []
    for d in dirs:
        base = ROOT_DIR / d
        if not base.exists():
            continue
        for path in sorted(base.rglob("*")):
            if path.is_file() and path.suffix in exts:
                files.append(path)
    return files


def run_format(check_only: bool, files: list[Path] | None = None) -> int:
    clang_format = shutil.which("clang-format")
    if not clang_format:
        print("ERROR: clang-format not found in PATH", file=sys.stderr)
        return 1

    targets = files if files is not None else iter_self_files(SELF_DIRS, C_EXTENSIONS)
    if not targets:
        print("No C/H files found to format.")
        return 0

    cmd = [clang_format]
    if check_only:
        cmd.extend(["--dry-run", "--Werror"])
    else:
        cmd.append("-i")
    cmd.extend(str(p) for p in targets)

    res = subprocess.run(cmd, cwd=ROOT_DIR)
    if res.returncode == 0:
        mode = "check" if check_only else "in-place"
        print(f"[format:{mode}] OK ({len(targets)} files)")
    return res.returncode


def _strip_comments(text: str) -> str:
    return LINE_COMMENT_RE.sub("", BLOCK_COMMENT_RE.sub("", text))


def _is_include_allowed(
    top_layer: str,
    rel_posix: str,
    inc_norm: str,
    delim: str,
    has_freertos: bool,
    target_policies: dict[str, TargetPolicy] | None = None,
) -> bool:
    if inc_norm.startswith("../") or inc_norm.startswith("/"):
        return False
    if delim == "<" and inc_norm in C17_STD_HEADERS:
        return True
    if inc_norm == "core/osal_port.h":
        return rel_posix == "core/osal.c"
    if top_layer == "core":
        return inc_norm.startswith("core/") or inc_norm in CORE_GENERATED_HEADERS
    if top_layer == "drivers":
        return inc_norm.startswith(("core/", "drivers/"))
    if top_layer == "middleware":
        if inc_norm.startswith(("core/", "drivers/", "middleware/")):
            return True
        if inc_norm in PORTABLE_MIDDLEWARE_HEADERS:
            return True
        return (
            has_freertos
            and rel_posix.startswith("middleware/rtos/")
            and inc_norm in FREERTOS_NATIVE_HEADERS
        )
    if top_layer == "bsp_contract":
        return (
            inc_norm.startswith(("core/", "drivers/"))
            or BSP_DOMAIN_HEADER_RE.match(inc_norm) is not None
        )
    if top_layer == "targets":
        parts = rel_posix.split("/")
        if len(parts) < 3:
            return False
        tname = parts[1]
        policy = (
            target_policies.get(tname, TargetPolicy())
            if target_policies is not None
            else TargetPolicy()
        )
        if inc_norm.startswith("core/") or inc_norm.startswith(f"targets/{tname}/"):
            return True
        if BSP_DOMAIN_HEADER_RE.match(inc_norm) is not None:
            return True
        if inc_norm.startswith("drivers/"):
            return policy.use_drivers
        if inc_norm.startswith("middleware/"):
            return policy.use_middleware
        return has_freertos and policy.allow_freertos and inc_norm in FREERTOS_NATIVE_HEADERS
    return False


def check_arch_boundaries() -> int:
    """Strict source-level whitelist DAG check across isolated layers, targets, and bsp."""
    violations: list[str] = []
    has_freertos = (ROOT_DIR / "bsp" / "rtos" / "freertos").exists()
    target_policies: dict[str, TargetPolicy] = {}
    targets_root = ROOT_DIR / "targets"
    if targets_root.exists():
        for entry in sorted(targets_root.iterdir()):
            if entry.is_dir():
                target_policies[entry.name] = _parse_target_policy(entry.name)

    files = iter_self_files(ARCH_ISOLATED_DIRS, C_EXTENSIONS)

    for path in files:
        rel = path.relative_to(ROOT_DIR)
        rel_posix = rel.as_posix()
        top_layer = rel.parts[0]
        clean_text = _strip_comments(path.read_text(encoding="utf-8", errors="replace"))
        for match in INCLUDE_RE.finditer(clean_text):
            delim, raw_inc = match.group(1), match.group(2)
            inc_norm = posixpath.normpath(raw_inc)
            if not _is_include_allowed(
                top_layer, rel_posix, inc_norm, delim, has_freertos, target_policies
            ):
                violations.append(
                    f"{rel}: include '{raw_inc}' not permitted by {top_layer}/ whitelist"
                )

    bsp_contract_files = sorted(
        p
        for p in (ROOT_DIR / "bsp").glob("bsp*.h")
        if p.is_file()
        and BSP_DOMAIN_HEADER_RE.match(p.relative_to(ROOT_DIR).as_posix()) is not None
    )
    for path in bsp_contract_files:
        rel = path.relative_to(ROOT_DIR)
        rel_posix = rel.as_posix()
        clean_text = _strip_comments(path.read_text(encoding="utf-8", errors="replace"))
        for match in INCLUDE_RE.finditer(clean_text):
            delim, raw_inc = match.group(1), match.group(2)
            inc_norm = posixpath.normpath(raw_inc)
            if not _is_include_allowed(
                "bsp_contract", rel_posix, inc_norm, delim, has_freertos, target_policies
            ):
                violations.append(
                    f"{rel}: include '{raw_inc}' not permitted in hardware-free bsp/bsp*.h contract"
                )

    mcu_files = iter_self_files(("bsp/mcu",), C_EXTENSIONS)
    for path in mcu_files:
        rel = path.relative_to(ROOT_DIR)
        clean_text = _strip_comments(path.read_text(encoding="utf-8", errors="replace"))
        for match in INCLUDE_RE.finditer(clean_text):
            inc_norm = posixpath.normpath(match.group(2))
            if inc_norm.startswith("bsp/boards/") or inc_norm == "board_rev_cfg.h":
                violations.append(
                    f"{rel}: bsp/mcu/ must not depend on board header '{match.group(2)}'"
                )
            if inc_norm.startswith("targets/"):
                violations.append(
                    f"{rel}: bsp/mcu/ must not depend on target header '{match.group(2)}'"
                )

    board_files = iter_self_files(("bsp/boards",), C_EXTENSIONS)
    for path in board_files:
        rel = path.relative_to(ROOT_DIR)
        clean_text = _strip_comments(path.read_text(encoding="utf-8", errors="replace"))
        for match in INCLUDE_RE.finditer(clean_text):
            inc_norm = posixpath.normpath(match.group(2))
            if inc_norm.startswith("targets/"):
                violations.append(
                    f"{rel}: bsp/boards/ must not depend on target header '{match.group(2)}' (use core/entry.h)"
                )

    if violations:
        print("[arch-boundary] FAILED:", file=sys.stderr)
        for v in violations:
            print(f"  {v}", file=sys.stderr)
        return 1

    total_checked = len(files) + len(bsp_contract_files) + len(mcu_files) + len(board_files)
    print(f"[arch-boundary] OK ({total_checked} files checked)")
    return 0


def ensure_compile_commands(build_dir: Path, preset: str) -> Path | None:
    cc_db = build_dir / "compile_commands.json"
    if cc_db.exists():
        return cc_db

    print(f"[lint] {cc_db} not found; configuring {preset} preset...")
    res = subprocess.run(["cmake", "--preset", preset], cwd=ROOT_DIR)
    if res.returncode != 0 or not cc_db.exists():
        print("ERROR: failed to generate compile_commands.json", file=sys.stderr)
        return None
    return cc_db


_CROSS_TIDY_EXTRA_ARGS: dict[str, list[str]] = {}


def _get_cross_tidy_extra_args(compiler_prog: str) -> list[str]:
    if compiler_prog in _CROSS_TIDY_EXTRA_ARGS:
        return _CROSS_TIDY_EXTRA_ARGS[compiler_prog]

    args: list[str] = []
    compiler = shutil.which(compiler_prog)
    if compiler:
        triple_res = subprocess.run(
            [compiler, "-dumpmachine"],
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
        )
        triple = triple_res.stdout.strip()
        if triple.startswith("riscv-"):
            # Clang requires explicit XLEN (riscv32-*/riscv64-*) instead of generic riscv-*.
            triple = "riscv32-" + triple[len("riscv-") :]
        if triple.startswith(("arm", "thumb", "riscv")):
            args.append(f"--extra-arg=--target={triple}")

        res = subprocess.run(
            [compiler, "-E", "-x", "c", "-v", "/dev/null"],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            text=True,
        )
        in_inc = False
        for line in res.stderr.splitlines():
            if "#include <...> search starts here:" in line:
                in_inc = True
                continue
            if in_inc:
                if line.startswith("End of search list."):
                    break
                inc = Path(line.strip()).resolve()
                # Skip GCC internal headers (/lib/gcc/...) so Clang uses its own builtins.
                if inc.exists() and "/lib/gcc/" not in inc.as_posix():
                    args.append(f"--extra-arg=-isystem{inc}")
    elif "arm-none-eabi" in compiler_prog:
        args.append("--extra-arg=--target=arm-none-eabi")
    _CROSS_TIDY_EXTRA_ARGS[compiler_prog] = args
    return args


def _default_jobs() -> int:
    return max(1, os.cpu_count() or 1)


def _tidy_batch(
    clang_tidy: str,
    build_dir: Path,
    c_files: list[Path],
    werror: bool,
    cross_compiler: str | None = None,
    jobs: int = 1,
) -> int:
    if not c_files:
        return 0

    base_cmd = [
        clang_tidy,
        "-p",
        str(build_dir),
        "--quiet",
        "--extra-arg=-Wno-unknown-warning-option",
    ]
    if cross_compiler is not None:
        # Precompute on main thread before entering ThreadPoolExecutor.
        base_cmd.extend(_get_cross_tidy_extra_args(cross_compiler))
    if werror:
        base_cmd.append("--warnings-as-errors=*")

    def _run_one(src: Path) -> tuple[int, str, str]:
        res = subprocess.run(
            [*base_cmd, str(src)],
            cwd=ROOT_DIR,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        return res.returncode, res.stdout, res.stderr

    max_workers = max(1, min(jobs, len(c_files)))
    if max_workers == 1:
        results = [_run_one(p) for p in c_files]
    else:
        with ThreadPoolExecutor(max_workers=max_workers) as pool:
            results = list(pool.map(_run_one, c_files))

    rc = 0
    for file_rc, out_txt, err_txt in results:
        if out_txt:
            sys.stdout.write(out_txt)
        if err_txt:
            sys.stderr.write(err_txt)
        if file_rc != 0 and rc == 0:
            rc = file_rc

    if rc == 0:
        print(
            f"[lint:clang-tidy] OK ({len(c_files)} translation units in {build_dir.name})"
        )
    return rc


def run_lint(
    build_dir: Path | None,
    werror: bool,
    strict: bool = False,
    preset_name: str | None = None,
    jobs: int | None = None,
) -> int:
    arch_rc = check_arch_boundaries()
    if arch_rc != 0:
        return arch_rc

    clang_tidy = shutil.which("clang-tidy")
    if not clang_tidy:
        print("ERROR: clang-tidy not found in PATH", file=sys.stderr)
        return 1

    eff_jobs = max(1, jobs if jobs is not None else _default_jobs())
    presets = discover_presets()

    if preset_name is not None:
        preset_map = {p.name: p for p in presets}
        if preset_name not in preset_map:
            avail = ", ".join(sorted(preset_map)) or "(none)"
            print(
                f"ERROR: unknown preset '{preset_name}'. Available: {avail}",
                file=sys.stderr,
            )
            return 1
        preset = preset_map[preset_name]
        reason = preset_skip_reason(preset)
        if reason is not None:
            print(f"[lint] ERROR: {preset.name} skipped: {reason}", file=sys.stderr)
            return 1
        target_dir = build_dir if build_dir is not None else preset.binary_dir
        cc_db = ensure_compile_commands(target_dir, preset.name)
        if cc_db is None:
            return 1
        cross_compiler = (
            _required_toolchain_program(preset.toolchain_file)
            if preset.toolchain_file is not None
            else None
        )
        prefixes = (
            ("bsp/", "targets/", "middleware/", "core/", "drivers/")
            if cross_compiler is not None
            else tuple(f"{d}/" for d in (*TIDY_DIRS, "bsp/rtos"))
        )
        exclude_pfx = (
            ("bsp/mcu/host/", "bsp/boards/host_sim/")
            if cross_compiler is not None
            else ()
        )
        c_files = c_files_from_compile_db(
            cc_db, include_prefixes=prefixes, exclude_prefixes=exclude_pfx
        )
        return _tidy_batch(
            clang_tidy,
            target_dir,
            c_files,
            werror,
            cross_compiler=cross_compiler,
            jobs=eff_jobs,
        )

    primary = find_primary_host_preset(presets)
    if primary is None:
        print("ERROR: no eligible host_sim preset found", file=sys.stderr)
        return 1

    primary_dir = build_dir if build_dir is not None else primary.binary_dir
    cc_db = ensure_compile_commands(primary_dir, primary.name)
    if cc_db is None:
        return 1

    tidy_prefixes = tuple(f"{d}/" for d in (*TIDY_DIRS, "bsp/rtos"))
    c_files = c_files_from_compile_db(cc_db, include_prefixes=tidy_prefixes)
    linted_host_files: set[Path] = set(c_files)
    linted_cross_files: set[tuple[str, Path]] = set()
    rc = _tidy_batch(clang_tidy, primary_dir, c_files, werror, jobs=eff_jobs)
    if rc != 0:
        return rc

    for preset in presets:
        if preset.name == primary.name or preset.sanitizer != "none":
            continue
        reason = preset_skip_reason(preset)
        if reason is not None:
            if strict:
                print(
                    f"[lint] ERROR (strict): {preset.name} skipped: {reason}",
                    file=sys.stderr,
                )
                return 1
            print(f"[lint] SKIP {preset.name}: {reason}")
            continue
        preset_cc_db = ensure_compile_commands(preset.binary_dir, preset.name)
        if preset_cc_db is None:
            return 1

        cross_compiler = (
            _required_toolchain_program(preset.toolchain_file)
            if preset.toolchain_file is not None
            else None
        )
        if cross_compiler is not None:
            extra_files = c_files_from_compile_db(
                preset_cc_db,
                include_prefixes=("bsp/", "targets/", "middleware/", "core/", "drivers/"),
                exclude_prefixes=("bsp/mcu/host/", "bsp/boards/host_sim/"),
            )
            batch = [
                f
                for f in extra_files
                if f.relative_to(ROOT_DIR).parts[0] == "bsp"
                or (cross_compiler, f) not in linted_cross_files
            ]
            for f in batch:
                if f.relative_to(ROOT_DIR).parts[0] != "bsp":
                    linted_cross_files.add((cross_compiler, f))
        else:
            extra_files = c_files_from_compile_db(
                preset_cc_db,
                include_prefixes=("bsp/", "targets/", "middleware/", "core/", "drivers/", "tests/"),
            )
            batch = [
                f
                for f in extra_files
                if f.relative_to(ROOT_DIR).parts[0] == "bsp" or f not in linted_host_files
            ]
            linted_host_files.update(batch)

        rc = _tidy_batch(
            clang_tidy,
            preset.binary_dir,
            batch,
            werror,
            cross_compiler=cross_compiler,
            jobs=eff_jobs,
        )
        if rc != 0:
            return rc

    return 0


def install_hooks() -> int:
    git_hooks = ROOT_DIR / ".git" / "hooks"
    if not git_hooks.exists():
        print("ERROR: .git/hooks directory not found", file=sys.stderr)
        return 1

    dst = git_hooks / "pre-commit"
    dst.write_text(
        '#!/bin/sh\nexec "$(git rev-parse --show-toplevel)/tools/pre-commit" "$@"\n',
        encoding="utf-8",
    )
    mode = dst.stat().st_mode
    dst.chmod(mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
    print(f"[hooks] Installed forwarding pre-commit hook -> {dst.relative_to(ROOT_DIR)}")
    return 0


def run_stack_report(build_dir: Path | None, preset_name: str | None, top_n: int) -> int:
    if preset_name is not None and build_dir is not None:
        print("ERROR: specify either --preset or --build-dir, not both", file=sys.stderr)
        return 1

    if preset_name is not None:
        presets = {p.name: p for p in discover_presets()}
        if preset_name not in presets:
            avail = ", ".join(sorted(presets)) or "(none)"
            print(
                f"ERROR: unknown preset '{preset_name}'. Available: {avail}",
                file=sys.stderr,
            )
            return 1
        build_dir = presets[preset_name].binary_dir

    search_root = build_dir if build_dir is not None else (ROOT_DIR / "build")
    if not search_root.exists():
        print(f"ERROR: build directory not found: {search_root}", file=sys.stderr)
        return 1

    su_files = sorted(search_root.rglob("*.su"))
    if not su_files:
        print(f"No .su stack-usage files found under {search_root}. Build a GCC preset first.")
        return 0

    grouped: dict[str, list[tuple[int, str, str]]] = {}
    for su_path in su_files:
        rel_parts = su_path.relative_to(search_root).parts
        group_label = (
            rel_parts[0] if build_dir is None and len(rel_parts) > 1 else search_root.name
        )
        bucket = grouped.setdefault(group_label, [])
        for line in su_path.read_text(encoding="utf-8", errors="replace").splitlines():
            m = SU_LINE_RE.match(line.strip())
            if not m:
                continue
            src, lineno, _col, func, size_s, kind = m.groups()
            bucket.append((int(size_s), kind, f"{Path(src).name}:{lineno} {func}"))

    limit = max(1, top_n)
    for group_label in sorted(grouped):
        records = grouped[group_label]
        records.sort(key=lambda r: (-r[0], r[2]))
        print(
            f"[stack] {group_label}: Top {min(limit, len(records))} of {len(records)} functions:"
        )
        for size, kind, loc in records[:limit]:
            print(f"  {size:5d} B  [{kind:<15}]  {loc}")
    return 0


def run_ci(strict: bool = False, jobs: int | None = None) -> int:
    rc = run_format(check_only=True)
    if rc != 0:
        return rc

    eligible_presets: list[PresetInfo] = []
    for preset in discover_presets():
        reason = preset_skip_reason(preset)
        if reason is not None:
            if strict:
                print(
                    f"[ci] ERROR (strict): {preset.name} skipped: {reason}",
                    file=sys.stderr,
                )
                return 1
            print(f"[ci] SKIP {preset.name}: {reason}")
            continue
        eligible_presets.append(preset)

    # Refresh CMake configure first so compile_commands.json reflects latest .cmake edits before lint.
    for preset in eligible_presets:
        res = subprocess.run(
            ["cmake", "--preset", preset.name, "-DENABLE_WERROR=ON"],
            cwd=ROOT_DIR,
        )
        if res.returncode != 0:
            return res.returncode

    rc = run_lint(build_dir=None, werror=True, strict=strict, jobs=jobs)
    if rc != 0:
        return rc

    for preset in eligible_presets:
        res = subprocess.run(["cmake", "--build", "--preset", preset.name], cwd=ROOT_DIR)
        if res.returncode != 0:
            return res.returncode

        if preset.board == "host_sim":
            cycles = "--cycles=3" if preset.osal_backend == "freertos" else "--cycles=2"
            host_bin = preset.binary_dir / f"host_sim_rev{preset.board_rev}_{preset.target}"
            for cmd in (
                [str(host_bin), cycles],
                [
                    "ctest",
                    "--test-dir",
                    str(preset.binary_dir),
                    "--output-on-failure",
                    "--timeout",
                    "30",
                ],
            ):
                try:
                    res = subprocess.run(cmd, cwd=ROOT_DIR, timeout=30)
                except subprocess.TimeoutExpired:
                    print(f"[ci] TIMEOUT running {' '.join(cmd)}", file=sys.stderr)
                    return 1
                if res.returncode != 0:
                    return res.returncode

    return 0


def main() -> int:
    parser = argparse.ArgumentParser(
        description="BARR-C:2018 & architecture check runner for keel"
    )
    sub = parser.add_subparsers(dest="command", required=True)

    p_fmt = sub.add_parser("format", help="Format self-written C/H files")
    p_fmt.add_argument("--check", action="store_true", help="Check without modifying")
    p_fmt.add_argument("--staged", action="store_true", help="Only staged git files")

    sub.add_parser("arch", help="Run fast whitelist architecture DAG boundary check")

    p_lint = sub.add_parser(
        "lint", help="Run clang-tidy (all eligible presets) and whitelist arch check"
    )
    p_lint.add_argument("--preset", default=None, help="Only lint a single CMake preset")
    p_lint.add_argument("--build-dir", default=None, help="Primary host build dir override")
    p_lint.add_argument("--no-werror", action="store_true", help="Allow clang-tidy warnings")
    p_lint.add_argument("--strict", action="store_true", help="Fail if any preset is skipped")
    p_lint.add_argument(
        "-j",
        "--jobs",
        type=int,
        default=None,
        help="Parallel clang-tidy workers (default: CPU count)",
    )

    p_all = sub.add_parser("all", help="Run format --check and lint")
    p_all.add_argument("--build-dir", default=None, help="Primary host build dir override")
    p_all.add_argument("--strict", action="store_true", help="Fail if any preset is skipped")
    p_all.add_argument(
        "-j",
        "--jobs",
        type=int,
        default=None,
        help="Parallel clang-tidy workers (default: CPU count)",
    )

    p_ci = sub.add_parser("ci", help="Run all checks, -Werror builds, host_sim, and ctest")
    p_ci.add_argument("--strict", action="store_true", help="Fail if any preset is skipped")
    p_ci.add_argument(
        "-j",
        "--jobs",
        type=int,
        default=None,
        help="Parallel clang-tidy workers (default: CPU count)",
    )

    p_stack = sub.add_parser(
        "stack", help="Report top-N stack-consuming functions from GCC .su files"
    )
    p_stack.add_argument("--preset", default=None, help="CMake preset name to scan")
    p_stack.add_argument("--build-dir", default=None, help="Specific build directory to scan")
    p_stack.add_argument("--top", type=int, default=10, help="Number of functions per build dir")

    sub.add_parser("install-hooks", help="Install git pre-commit hook")

    args = parser.parse_args()

    if args.command == "format":
        files = None
        if args.staged:
            out = subprocess.check_output(
                ["git", "diff", "--cached", "--name-only", "--diff-filter=ACM"],
                cwd=ROOT_DIR,
                text=True,
            )
            files = []
            for line in out.splitlines():
                p = Path(line.strip())
                if p.parts and p.parts[0] in SELF_DIRS and p.suffix in C_EXTENSIONS:
                    files.append(ROOT_DIR / p)
        return run_format(check_only=args.check, files=files)

    if args.command == "arch":
        return check_arch_boundaries()

    if args.command == "lint":
        bdir = (ROOT_DIR / args.build_dir) if args.build_dir else None
        return run_lint(
            bdir,
            werror=not args.no_werror,
            strict=args.strict,
            preset_name=args.preset,
            jobs=args.jobs,
        )

    if args.command == "all":
        rc = run_format(check_only=True)
        if rc != 0:
            return rc
        bdir = (ROOT_DIR / args.build_dir) if args.build_dir else None
        return run_lint(bdir, werror=True, strict=args.strict, jobs=args.jobs)

    if args.command == "ci":
        return run_ci(strict=args.strict, jobs=args.jobs)

    if args.command == "stack":
        bdir = (ROOT_DIR / args.build_dir) if args.build_dir else None
        return run_stack_report(bdir, preset_name=args.preset, top_n=args.top)

    if args.command == "install-hooks":
        return install_hooks()

    return 1


if __name__ == "__main__":
    sys.exit(main())
