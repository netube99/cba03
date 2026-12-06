#include "bsp/boards/cba03/bsp_can.h"
#include "bsp/bsp.h"

#include <string.h>

#include "n32h47x_48x.h"
#include "n32h47x_48x_fdcan.h"
#include "n32h47x_48x_gpio.h"
#include "n32h47x_48x_rcc.h"

/* FDCAN2 message RAM in SRAM (512 words = 2 KB). */
static uint32_t g_fdcan_msg_ram[512] CORE_ALIGNED(4);
static FDCAN_MsgRamType g_fdcan_msg_info = {0};
static bool g_can_ready = false;

static uint32_t len_to_dlc(uint8_t len)
{
    static const uint32_t dlc_tbl[9] = {
        FDCAN_DLC_BYTES_0, FDCAN_DLC_BYTES_1, FDCAN_DLC_BYTES_2,
        FDCAN_DLC_BYTES_3, FDCAN_DLC_BYTES_4, FDCAN_DLC_BYTES_5,
        FDCAN_DLC_BYTES_6, FDCAN_DLC_BYTES_7, FDCAN_DLC_BYTES_8,
    };
    return (len <= 8u) ? dlc_tbl[len] : FDCAN_DLC_BYTES_8;
}

static uint8_t dlc_to_len(uint32_t dlc)
{
    uint8_t val = (uint8_t)((dlc >> 16u) & 0x0Fu);
    return (val <= 8u) ? val : 8u;
}

keel_err_t cba03_can_init(void)
{
    /* FDCAN kernel clock = PLL (240 MHz) / 6 = 40 MHz. */
    RCC_ConfigFDCANPllClk(RCC_FDCAN_PLLSRC_DIV6);
    RCC_ConfigFDCANClksrc(RCC_FDCAN_CLKSRC_PLL);

    RCC_EnableAHB1PeriphClk(RCC_AHB_PERIPHEN_GPIOB, ENABLE);
    RCC_EnableAPB1PeriphClk(RCC_APB1_PERIPH_FDCAN2, ENABLE);

    /* PB6 = FDCAN2_TX (AF27), PB7 = FDCAN2_RX (AF28). */
    GPIO_InitType gpio = {0};
    GPIO_InitStruct(&gpio);
    gpio.Pin = GPIO_PIN_6;
    gpio.GPIO_Mode = GPIO_MODE_AF_PP;
    gpio.GPIO_Pull = GPIO_PULL_UP;
    gpio.GPIO_Slew_Rate = GPIO_SLEW_RATE_FAST;
    gpio.GPIO_Current = GPIO_DS_12mA;
    gpio.GPIO_Alternate = GPIO_AF27;
    GPIO_InitPeripheral(GPIOB, &gpio);

    gpio.Pin = GPIO_PIN_7;
    gpio.GPIO_Mode = GPIO_MODE_INPUT;
    gpio.GPIO_Pull = GPIO_PULL_UP;
    gpio.GPIO_Alternate = GPIO_AF28;
    GPIO_InitPeripheral(GPIOB, &gpio);

    FDCAN_DeInit(FDCAN2);
    memset(g_fdcan_msg_ram, 0, sizeof(g_fdcan_msg_ram));

    /* CAN FD with BRS @ 40 MHz kernel clock:
     * - Nominal: 1 Mbit/s (Presc=1, Seg1=31, Seg2=8, SJW=2 -> 40 TQ, 80.0% SP)
     * - Data   : 5 Mbit/s (Presc=1, Seg1=5,  Seg2=2, SJW=1 ->  8 TQ, 75.0% SP)
     */
    FDCAN_InitType init = {0};
    init.FrameFormat = FDCAN_FRAME_FD_BRS;
    init.Mode = FDCAN_MODE_NORMAL;
    init.AutoRetransmission = ENABLE;
    init.TransmitPause = DISABLE;
    init.ProtocolException = DISABLE;
    init.Prescaler = 1u;
    init.SyncJumpWidth = 2u;
    init.TimeSeg1 = 31u;
    init.TimeSeg2 = 8u;
    init.DataPrescaler = 1u;
    init.DataSyncJumpWidth = 1u;
    init.DataTimeSeg1 = 5u;
    init.DataTimeSeg2 = 2u;
    init.MsgRamStrAddr = (uint32_t)(uintptr_t)g_fdcan_msg_ram;
    init.MsgRamOffset = 0u;
    init.StdFilterSize = 2u;
    init.ExtFilterSize = 0u;
    init.RxFifo0Size = 16u;
    init.RxFifo1Size = 0u;
    init.RxBufferSize = 0u;
    init.TxEventSize = 0u;
    init.TxBufferSize = 0u;
    init.RxFifo0DataSize = FDCAN_DATA_BYTES_8;
    init.RxFifo1DataSize = FDCAN_DATA_BYTES_8;
    init.RxBufferDataSize = FDCAN_DATA_BYTES_8;
    init.TxBufferDataSize = FDCAN_DATA_BYTES_8;
    init.TxFifoQueueMode = FDCAN_TX_FIFO_MODE;
    init.TxFifoQueueSize = 8u;
    init.pMsgInfo = &g_fdcan_msg_info;

    if (FDCAN_Init(FDCAN2, &init) != SUCCESS)
    {
        return KEEL_ERR_IO;
    }

    /* ISO 11898-1:2015 CAN FD + mandatory TDC for 5 Mbit/s data phase. */
    FDCAN_EnableISOMode(FDCAN2);
    FDCAN_ConfigTxDelayCompensation(FDCAN2, 5u, 5u);
    FDCAN_EnableTxDelayCompensation(FDCAN2);

    /* Accept standard data & remote frames in RX FIFO0; reject extended frames. */
    FDCAN_ConfigGlobalFilter(FDCAN2, FDCAN_ACCEPT_STD_IN_RX_FIFO0,
                             FDCAN_REJECT_EXT, FDCAN_FILTER_STD_REMOTE,
                             FDCAN_REJECT_EXT_REMOTE);
    FDCAN_Start(FDCAN2);

    g_can_ready = true;
    return KEEL_OK;
}

keel_err_t bsp_can_send(const bsp_can_frame_t *frame)
{
    if ((!g_can_ready) || (frame == NULL) || (frame->len > 8u))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    FDCAN_TxHeaderType hdr = {0};
    hdr.IdType = FDCAN_STANDARD_ID;
    hdr.ID = frame->id & 0x7FFu;
    hdr.TxFrameType = frame->is_rtr ? FDCAN_REMOTE_FRAME : FDCAN_DATA_FRAME;
    hdr.DataLength = len_to_dlc(frame->len);
    hdr.ErrorState = FDCAN_ESI_ACTIVE;
    hdr.FDFormat = frame->is_fd ? FDCAN_FD_CAN : FDCAN_CLASSIC_CAN;
    hdr.BitRateSwitch =
        (frame->is_fd && frame->brs) ? FDCAN_BRS_ON : FDCAN_BRS_OFF;
    hdr.TxEventFifo = FDCAN_NO_TX_EVENTS;
    hdr.MsgMarker = 0u;

    uint8_t buf[8] = {0};
    memcpy(buf, frame->data, frame->len);

    if (FDCAN_AddMsgToTxFifoQ(FDCAN2, &hdr, buf) != SUCCESS)
    {
        return KEEL_ERR_BUSY;
    }
    return KEEL_OK;
}

bool bsp_can_recv(bsp_can_frame_t *out_frame)
{
    if ((!g_can_ready) || (out_frame == NULL))
    {
        return false;
    }

    if (FDCAN_GetRxFifoFillLevel(FDCAN2, FDCAN_RX_FIFO0) == 0u)
    {
        return false;
    }

    FDCAN_RxHeaderType hdr = {0};
    uint8_t buf[8] = {0};
    if (FDCAN_GetRxMsg(FDCAN2, FDCAN_RX_FIFO0, &hdr, buf) != SUCCESS)
    {
        return false;
    }

    out_frame->id = hdr.ID;
    out_frame->len = dlc_to_len(hdr.DataLength);
    out_frame->is_fd = (hdr.FDFormat == FDCAN_FD_CAN);
    out_frame->brs = (hdr.BitRateSwitch == FDCAN_BRS_ON);
    out_frame->is_rtr = (hdr.RxFrameType == FDCAN_REMOTE_FRAME);
    memcpy(out_frame->data, buf, out_frame->len);
    return true;
}

void bsp_can_poll_recovery(void)
{
    if (!g_can_ready)
    {
        return;
    }

    FDCAN_ProtocolStatus status = {0};
    FDCAN_GetProtocolStatus(FDCAN2, &status);
    if (status.BusOff != 0u)
    {
        FDCAN_Start(FDCAN2);
    }
}
