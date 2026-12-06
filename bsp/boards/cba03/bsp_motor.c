#include "bsp/bsp.h"
#include "board_rev_cfg.h"
#include "core/osal.h"

#include "n32h47x_48x.h"
#include "n32h47x_48x_adc.h"
#include "n32h47x_48x_dma.h"
#include "n32h47x_48x_gpio.h"
#include "n32h47x_48x_pga.h"
#include "n32h47x_48x_rcc.h"
#include "n32h47x_48x_spi.h"
#include "n32h47x_48x_tim.h"

#define MOTOR_POLL_LIMIT 50000u
#define MOTOR_CAL_SAMPLES 2048u

static bsp_foc_isr_cb_t g_foc_cb = NULL;
static volatile uint32_t g_isr_count = 0u;
static volatile uint16_t g_vbus_raw = 0u;
static uint16_t g_spi_tx_word = 0x0000u;
static volatile uint16_t g_spi_rx_word = 0u;

/* Zero-current ADC offsets (in physical phase order A/U=ADC3, B/V=ADC2, C/W=ADC1). */
static float g_offset_a = 2048.0f;
static float g_offset_b = 2048.0f;
static float g_offset_c = 2048.0f;
static volatile uint32_t g_cal_count = 0u;
static volatile uint32_t g_cal_sum_a = 0u;
static volatile uint32_t g_cal_sum_b = 0u;
static volatile uint32_t g_cal_sum_c = 0u;
static volatile bool g_cal_done = false;

static void init_spi1_encoder(void)
{
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_AFIO | RCC_APB2_PERIPH_SPI1,
                            ENABLE);
    RCC_EnableAHBPeriphClk(RCC_AHB_PERIPHEN_DMA2, ENABLE);
    RCC_EnableAHB1PeriphClk(RCC_AHB_PERIPHEN_GPIOA | RCC_AHB_PERIPHEN_GPIOB |
                                RCC_AHB_PERIPHEN_GPIOD,
                            ENABLE);

    /* Free PA15, PB3, PB4 from JTAG while preserving SWD (PA13/PA14). */
    GPIO_ConfigPinRemap(GPIOA_PORT_SOURCE, GPIO_PIN_SOURCE0, GPIO_RMP_SWJ_SWD);

    /* PA15 = Primary KTH7823 CS (active low, default high). */
    GPIO_SetBits(GPIOA, GPIO_PIN_15);
    GPIO_InitType gpio = {0};
    GPIO_InitStruct(&gpio);
    gpio.Pin = GPIO_PIN_15;
    gpio.GPIO_Mode = GPIO_MODE_OUTPUT_PP;
    gpio.GPIO_Slew_Rate = GPIO_SLEW_RATE_FAST;
    gpio.GPIO_Current = GPIO_DS_12mA;
    GPIO_InitPeripheral(GPIOA, &gpio);

    /* PD1 = Secondary KTH7823 CS (active low, default high). */
    GPIO_SetBits(GPIOD, GPIO_PIN_1);
    gpio.Pin = GPIO_PIN_1;
    GPIO_InitPeripheral(GPIOD, &gpio);

    /* PB3/4/5 = SPI1 SCK/MISO/MOSI (AF2). */
    gpio.Pin = GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5;
    gpio.GPIO_Mode = GPIO_MODE_AF_PP;
    gpio.GPIO_Pull = GPIO_NO_PULL;
    gpio.GPIO_Alternate = GPIO_AF2;
    GPIO_InitPeripheral(GPIOB, &gpio);

    /* SPI1: APB2 (120 MHz) / 16 = 7.5 MHz, Mode 3 (CPOL=1, CPHA=1), 16-bit MSB. */
    SPI_InitType spi = {0};
    SPI_InitStruct(&spi);
    spi.DataDirection = SPI_DIR_DOUBLELINE_FULLDUPLEX;
    spi.SpiMode = SPI_MODE_MASTER;
    spi.DataLen = SPI_DATA_SIZE_16BITS;
    spi.CLKPOL = SPI_CLKPOL_HIGH;
    spi.CLKPHA = SPI_CLKPHA_SECOND_EDGE;
    spi.NSS = SPI_NSS_SOFT;
    spi.BaudRatePres = SPI_BR_PRESCALER_16;
    spi.FirstBit = SPI_FB_MSB;
    SPI_Init(SPI1, &spi);
    SPI_Enable(SPI1, ENABLE);

    /* DMA2_CH1 = SPI1_RX, DMA2_CH2 = SPI1_TX.
     * Must disable BURST mode explicitly on N32H473 so single halfword completes. */
    DMA_InitType dma = {0};
    DMA_StructInit(&dma);
    dma.PeriphAddr = (uint32_t)(uintptr_t)&SPI1->DAT;
    dma.MemAddr = (uint32_t)(uintptr_t)&g_spi_rx_word;
    dma.Direction = DMA_DIR_PERIPH_SRC;
    dma.BufSize = 1u;
    dma.PeriphInc = DMA_PERIPH_INC_DISABLE;
    dma.MemoryInc = DMA_MEM_INC_DISABLE;
    dma.PeriphDataSize = DMA_PERIPH_DATA_WIDTH_HALFWORD;
    dma.MemDataSize = DMA_MEM_DATA_WIDTH_HALFWORD;
    dma.CircularMode = DMA_MODE_NORMAL;
    dma.Priority = DMA_PRIORITY_HIGH;
    dma.Mem2Mem = DMA_M2M_DISABLE;
    dma.BURST_BYPASS = DMA_BURST_BYPASS_DISABLE;
    dma.BURST_LEN = DMA_BURST_LEN_SINGLE;
    DMA_DeInit(DMA2_CH1);
    DMA_Init(DMA2_CH1, &dma);
    DMA_RequestRemap(DMA_REMAP_SPI1_RX, DMA2_CH1, ENABLE);

    dma.MemAddr = (uint32_t)(uintptr_t)&g_spi_tx_word;
    dma.Direction = DMA_DIR_PERIPH_DST;
    DMA_DeInit(DMA2_CH2);
    DMA_Init(DMA2_CH2, &dma);
    DMA_RequestRemap(DMA_REMAP_SPI1_TX, DMA2_CH2, ENABLE);

    SPI_I2S_EnableDma(SPI1, SPI_I2S_DMA_RX, ENABLE);
    SPI_I2S_EnableDma(SPI1, SPI_I2S_DMA_TX, ENABLE);
}

static void start_encoder_dma(void)
{
    GPIO_ResetBits(GPIOA, GPIO_PIN_15);
    DMA_EnableChannel(DMA2_CH1, DISABLE);
    DMA_EnableChannel(DMA2_CH2, DISABLE);
    DMA_ClearFlag(DMA_FLAG_TC1 | DMA_FLAG_TC2, DMA2);
    DMA_SetCurrDataCounter(DMA2_CH1, 1u);
    DMA_SetCurrDataCounter(DMA2_CH2, 1u);
    DMA_EnableChannel(DMA2_CH1, ENABLE);
    DMA_EnableChannel(DMA2_CH2, ENABLE);
}

static uint16_t finish_encoder_dma(void)
{
    for (uint32_t guard = 0u; guard < 2000u; guard++)
    {
        if (DMA_GetFlagStatus(DMA_FLAG_TC1, DMA2) == SET)
        {
            break;
        }
    }
    GPIO_SetBits(GPIOA, GPIO_PIN_15);
    return g_spi_rx_word;
}

static void init_pga(void)
{
    RCC_EnableAHB1PeriphClk(RCC_AHB_PERIPHEN_GPIOA, ENABLE);
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_PGA, ENABLE);

    /* PA1..PA6 = PGA1/2/3 differential shunt inputs. */
    GPIO_InitType gpio = {0};
    GPIO_InitStruct(&gpio);
    gpio.Pin = GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5 |
               GPIO_PIN_6;
    gpio.GPIO_Mode = GPIO_MODE_ANALOG;
    GPIO_InitPeripheral(GPIOA, &gpio);

    PGA_EnableIBIAS(ENABLE);

    PGA_InitType pga = {0};
    PGA_StructInit(&pga);
    pga.TimeAutoMuxEn = DISABLE;
    pga.Gain1 = PGA_CTRL_CH1GAIN_24_DIFF_48; /* Actual differential gain = 12 */
    pga.Gain2 = PGA_CTRL_CH2GAIN_24_DIFF_48;
    pga.DiffModeEn = ENABLE;
    pga.En1 = ENABLE;
    pga.En2 = ENABLE;

    /* PGA1: PA1+ / PA2- (physical Bridge 3 / W / ic). */
    pga.Vpsel = PGA1_CTRL_VPSEL_PA1;
    pga.Vmsel = PGA1_CTRL_VMSEL_PA2;
    PGA_Init(PGA1, &pga);

    /* PGA2: PA4+ / PA3- (physical Bridge 2 / V / ib). */
    pga.Vpsel = PGA2_CTRL_VPSEL_PA4;
    pga.Vmsel = PGA2_CTRL_VMSEL_PA3;
    PGA_Init(PGA2, &pga);

    /* PGA3: PA6+ / PA5- (physical Bridge 1 / U / ia). */
    pga.Vpsel = PGA3_CTRL_VPSEL_PA6;
    pga.Vmsel = PGA3_CTRL_VMSEL_PA5;
    PGA_Init(PGA3, &pga);
}

static void calibrate_adc(ADC_Module *adc, bool do_single, bool do_diff)
{
    ADC_Enable(adc, ENABLE);
    for (uint32_t g = 0u; g < MOTOR_POLL_LIMIT; g++)
    {
        if (ADC_GetFlagStatus(adc, ADC_FLAG_RDY) == SET)
        {
            break;
        }
    }

    if (do_single)
    {
        ADC_CalibrationOperation(adc, ADC_CALIBRATION_SINGLE_MODE);
        for (uint32_t g = 0u; g < MOTOR_POLL_LIMIT; g++)
        {
            if (ADC_GetCalibrationStatus(adc, ADC_CALIBRATION_SINGLE_MODE) ==
                RESET)
            {
                break;
            }
        }
    }

    if (do_diff)
    {
        ADC_CalibrationOperation(adc, ADC_CALIBRATION_DIFF_MODE);
        for (uint32_t g = 0u; g < MOTOR_POLL_LIMIT; g++)
        {
            if (ADC_GetCalibrationStatus(adc, ADC_CALIBRATION_DIFF_MODE) ==
                RESET)
            {
                break;
            }
        }
    }
}

static void init_adc_and_vbus_dma(void)
{
    RCC_EnableAHBPeriphClk(RCC_AHB_PERIPHEN_DMA1, ENABLE);
    RCC_EnableAHB1PeriphClk(RCC_AHB_PERIPHEN_ADC1 | RCC_AHB_PERIPHEN_ADC2 |
                                RCC_AHB_PERIPHEN_ADC3 | RCC_AHB_PERIPHEN_GPIOE,
                            ENABLE);

    /* ADC clock = AHB (240 MHz) / 8 = 30 MHz; 1M calibration clock = HSE (24 MHz) / 24. */
    ADC_ConfigClk(ADC_CTRL3_CKMOD_AHB, RCC_ADCHCLK_DIV8);
    RCC_ConfigAdc1mClk(RCC_ADC1MCLK_SRC_HSE, RCC_ADC1MCLK_DIV24);

    /* PE7 = VBUS_AD (ADC3_CH4). */
    GPIO_InitType gpio = {0};
    GPIO_InitStruct(&gpio);
    gpio.Pin = GPIO_PIN_7;
    gpio.GPIO_Mode = GPIO_MODE_ANALOG;
    GPIO_InitPeripheral(GPIOE, &gpio);

    /* DMA1_CH2: circular transfer of ADC3 regular conversion (VBUS) -> g_vbus_raw. */
    DMA_InitType dma = {0};
    DMA_StructInit(&dma);
    dma.PeriphAddr = (uint32_t)(uintptr_t)&ADC3->DAT;
    dma.MemAddr = (uint32_t)(uintptr_t)&g_vbus_raw;
    dma.Direction = DMA_DIR_PERIPH_SRC;
    dma.BufSize = 1u;
    dma.PeriphInc = DMA_PERIPH_INC_DISABLE;
    dma.MemoryInc = DMA_MEM_INC_DISABLE;
    dma.PeriphDataSize = DMA_PERIPH_DATA_WIDTH_HALFWORD;
    dma.MemDataSize = DMA_MEM_DATA_WIDTH_HALFWORD;
    dma.CircularMode = DMA_MODE_CIRCULAR;
    dma.Priority = DMA_PRIORITY_MEDIUM;
    dma.Mem2Mem = DMA_M2M_DISABLE;
    dma.BURST_BYPASS = DMA_BURST_BYPASS_DISABLE;
    dma.BURST_LEN = DMA_BURST_LEN_SINGLE;
    DMA_DeInit(DMA1_CH2);
    DMA_Init(DMA1_CH2, &dma);
    DMA_RequestRemap(DMA_REMAP_ADC3, DMA1_CH2, ENABLE);
    DMA_EnableChannel(DMA1_CH2, ENABLE);

    /* Initialize ADC1/2/3 with software triggers first for clean calibration. */
    ADC_InitType adc = {0};
    ADC_InitStruct(&adc);
    adc.WorkMode = ADC_WORKMODE_INDEPENDENT;
    adc.MultiChEn = DISABLE;
    adc.ContinueConvEn = DISABLE;
    adc.ExtTrigSelect = ADC_EXT_TRIG_REG_CONV_SOFTWARE;
    adc.DatAlign = ADC_DAT_ALIGN_R;
    adc.ChsNumber = 1u;
    adc.Resolution = ADC_DATA_RES_12BIT;

    ADC_Module *const adcs[3] = {ADC1, ADC2, ADC3};
    for (uint32_t i = 0u; i < 3u; i++)
    {
        ADC_Init(adcs[i], &adc);
        ADC_SetChannelSingleDiff(adcs[i], ADC_CH_1, ADC_DIFFERENTIAL_ENDED);
        ADC_EnableCH1PositiveEndConnetPGA_P(adcs[i], ENABLE);
        ADC_EnableCH1NegtiveEndConnetPGA_N(adcs[i], ENABLE);
        ADC_ConfigInjectedSequencerLength(adcs[i], 1u);
        ADC_ConfigInjectedChannel(adcs[i], ADC_CH_1, 1u,
                                  ADC_SAMP_TIME_CYCLES_7_5);
        ADC_ConfigExternalTrigInjectedConv(adcs[i],
                                           ADC_EXT_TRIG_INJ_CONV_SOFTWARE);
    }

    /* ADC3 regular rank 1 = VBUS (PE7, single-ended). */
    ADC_SetChannelSingleDiff(ADC3, ADC_CH_4, ADC_SINGLE_ENDED);
    ADC_ConfigRegularChannel(ADC3, ADC_CH_4, 1u, ADC_SAMP_TIME_CYCLES_71_5);
    ADC_SetDMATransferMode(ADC3, ADC_MULTI_REG_DMA_EACH_ADC);

    calibrate_adc(ADC1, false, true);
    calibrate_adc(ADC2, false, true);
    calibrate_adc(ADC3, true, true);

    /* Restore ATIM1_TRGO hardware triggers after calibration! */
    for (uint32_t i = 0u; i < 3u; i++)
    {
        ADC_ConfigExternalTrigInjectedConv(adcs[i],
                                           ADC_EXT_TRIG_INJ_CONV_ATIM1_TRGO);
    }
    ADC_ConfigExternalTrigRegularConv(ADC3, ADC_EXT_TRIG_REG_CONV_ATIM1_TRGO);
}

static void init_atim1_pwm(void)
{
    RCC_ConfigATimClk(RCC_ATIM_CLKSRC_SYSCLK);
    RCC_EnableAHBPeriphClk(RCC_AHB_PERIPHEN_ATIM1, ENABLE);
    RCC_EnableAHB1PeriphClk(RCC_AHB_PERIPHEN_GPIOA | RCC_AHB_PERIPHEN_GPIOB,
                            ENABLE);

    /* Configure ATIM1 registers with outputs disabled before switching GPIO AF. */
    TIM_TimeBaseInitType tb = {0};
    TIM_InitTimBaseStruct(&tb);
    tb.Prescaler = 0u;
    tb.CounterMode = TIM_CNT_MODE_CENTER_ALIGN1;
    tb.Period = BOARD_PWM_ARR;
    tb.ClkDiv = TIM_CLK_DIV1;
    tb.RepetCnt = 0u;
    TIM_InitTimeBase(ATIM1, &tb);

    OCInitType oc = {0};
    TIM_InitOcStruct(&oc);
    oc.OCMode = TIM_OCMODE_PWM1;
    oc.OutputState = TIM_OUTPUT_STATE_ENABLE;
    oc.OutputNState = TIM_OUTPUT_NSTATE_ENABLE;
    oc.Pulse = BOARD_PWM_ARR / 2u;
    oc.OCPolarity = TIM_OC_POLARITY_HIGH;
    oc.OCNPolarity = TIM_OCN_POLARITY_HIGH;
    oc.OCIdleState = TIM_OC_IDLE_STATE_RESET;
    oc.OCNIdleState = TIM_OCN_IDLE_STATE_RESET;

    TIM_InitOc1(ATIM1, &oc);
    TIM_InitOc2(ATIM1, &oc);
    TIM_InitOc3(ATIM1, &oc);
    TIM_ConfigOc1Preload(ATIM1, TIM_OC_PRE_LOAD_ENABLE);
    TIM_ConfigOc2Preload(ATIM1, TIM_OC_PRE_LOAD_ENABLE);
    TIM_ConfigOc3Preload(ATIM1, TIM_OC_PRE_LOAD_ENABLE);
    TIM_ConfigArPreload(ATIM1, ENABLE);

    TIM_BDTRInitType bdtr = {0};
    TIM_InitBkdtStruct(&bdtr);
    bdtr.OSSRState = TIM_OSSR_STATE_ENABLE;
    bdtr.OSSIState = TIM_OSSI_STATE_ENABLE;
    bdtr.LOCKLevel = TIM_LOCK_LEVEL_OFF;
    bdtr.DeadTime = BOARD_PWM_DEADTIME_TICKS;
    bdtr.Break = TIM_BREAK_IN_DISABLE;
    bdtr.AutomaticOutput = TIM_AUTO_OUTPUT_DISABLE;
    TIM_ConfigBkdt(ATIM1, &bdtr);

    TIM_SelectOutputTrig(ATIM1, TIM_TRGO_SRC_UPDATE);

    /* PA8/9/10 = GHS U/V/W (AF3), PB13/14/15 = GLS U/V/W (AF5). */
    GPIO_InitType gpio = {0};
    GPIO_InitStruct(&gpio);
    gpio.Pin = GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10;
    gpio.GPIO_Mode = GPIO_MODE_AF_PP;
    gpio.GPIO_Pull = GPIO_NO_PULL;
    gpio.GPIO_Slew_Rate = GPIO_SLEW_RATE_FAST;
    gpio.GPIO_Current = GPIO_DS_12mA;
    gpio.GPIO_Alternate = GPIO_AF3;
    GPIO_InitPeripheral(GPIOA, &gpio);

    gpio.Pin = GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15;
    gpio.GPIO_Alternate = GPIO_AF5;
    GPIO_InitPeripheral(GPIOB, &gpio);

    /* Priming sequence: guarantees UEV & TRGO always fire at CNT=ARR (low-side window midpoint). */
    TIM_EnableCtrlPwmOutputs(ATIM1, DISABLE);
    ATIM1->REPCNT = 0u;
    TIM_GenerateEvent(ATIM1, TIM_EVT_SRC_UPDATE);
    ATIM1->REPCNT = 1u;
    TIM_ClrIntPendingBit(ATIM1, TIM_INT_UPDATE);
    TIM_ConfigInt(ATIM1, TIM_INT_UPDATE, ENABLE);

    NVIC_SetPriority(ATIM1_UP_IRQn, 0u);
    NVIC_EnableIRQ(ATIM1_UP_IRQn);
    TIM_Enable(ATIM1, ENABLE);
}

static uint16_t duty_to_ccr(float duty)
{
    float d = duty;
    if (d < 0.05f)
    {
        d = 0.05f;
    }
    if (d > 0.90f)
    {
        d = 0.90f;
    }
    return (uint16_t)(d * (float)BOARD_PWM_ARR);
}

keel_err_t bsp_motor_start(bsp_foc_isr_cb_t cb)
{
    if (cb == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }

    g_foc_cb = cb;
    g_isr_count = 0u;
    g_cal_count = 0u;
    g_cal_sum_a = 0u;
    g_cal_sum_b = 0u;
    g_cal_sum_c = 0u;
    g_cal_done = false;

    init_spi1_encoder();
    init_pga();
    init_adc_and_vbus_dma();
    init_atim1_pwm();

    /* Wait up to 200 ms for 2048 zero-current offset samples (~51 ms @ 40 kHz). */
    for (uint32_t g = 0u; (g < 2000000u) && (!g_cal_done); g++)
    {
        __NOP();
    }

    return g_cal_done ? KEEL_OK : KEEL_ERR_TIMEOUT;
}

void bsp_motor_stop(void)
{
    ATIM1->BKDT &= ~(TIM_BKDT_AOEN | TIM_BKDT_MOEN);
}

uint32_t bsp_motor_isr_count(void)
{
    return g_isr_count;
}

keel_err_t bsp_motor_read_sec_encoder(uint16_t *out_raw)
{
    if (out_raw == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }

    uint32_t irq_state = osal_irq_save();
    GPIO_SetBits(GPIOA, GPIO_PIN_15);
    GPIO_ResetBits(GPIOD, GPIO_PIN_1);
    DMA_EnableChannel(DMA2_CH1, DISABLE);
    DMA_EnableChannel(DMA2_CH2, DISABLE);
    DMA_ClearFlag(DMA_FLAG_TC1 | DMA_FLAG_TC2, DMA2);
    DMA_SetCurrDataCounter(DMA2_CH1, 1u);
    DMA_SetCurrDataCounter(DMA2_CH2, 1u);
    DMA_EnableChannel(DMA2_CH1, ENABLE);
    DMA_EnableChannel(DMA2_CH2, ENABLE);

    bool done = false;
    for (uint32_t guard = 0u; guard < 2000u; guard++)
    {
        if (DMA_GetFlagStatus(DMA_FLAG_TC1, DMA2) == SET)
        {
            done = true;
            break;
        }
    }
    GPIO_SetBits(GPIOD, GPIO_PIN_1);
    uint16_t val = g_spi_rx_word;
    osal_irq_restore(irq_state);

    if (!done)
    {
        return KEEL_ERR_TIMEOUT;
    }
    *out_raw = val;
    return KEEL_OK;
}

/* Reason: CMSIS fixed vector name for 40 kHz FOC control loop */
void ATIM1_UP_IRQHandler(void); /* NOLINT(readability-identifier-naming) */
void ATIM1_UP_IRQHandler(void)  /* NOLINT(readability-identifier-naming) */
{
    ATIM1->STS = (uint32_t)(~TIM_INT_UPDATE);
    g_isr_count++;

    /* Launch SPI1 DMA for KTH7823 immediately so it overlaps with ADC conversion. */
    start_encoder_dma();

    /* Wait for ADC1/2/3 injected conversions triggered by ATIM1_TRGO. */
    for (uint32_t g = 0u; g < 500u; g++)
    {
        if ((ADC1->STS & ADC_FLAG_JENDC) && (ADC2->STS & ADC_FLAG_JENDC) &&
            (ADC3->STS & ADC_FLAG_JENDC))
        {
            break;
        }
    }

    /* Physical mapping verified in CBA03 hardware manual Section 5.2:
     * Bridge 1 (U/A) = ADC3, Bridge 2 (V/B) = ADC2, Bridge 3 (W/C) = ADC1. */
    uint32_t raw_a = ADC3->JDAT1 & 0x0FFFu;
    uint32_t raw_b = ADC2->JDAT1 & 0x0FFFu;
    uint32_t raw_c = ADC1->JDAT1 & 0x0FFFu;
    ADC1->STS = (uint32_t)(~ADC_FLAG_JENDC);
    ADC2->STS = (uint32_t)(~ADC_FLAG_JENDC);
    ADC3->STS = (uint32_t)(~ADC_FLAG_JENDC);

    uint16_t enc_raw = finish_encoder_dma();

    if (!g_cal_done)
    {
        ATIM1->BKDT &= ~(TIM_BKDT_AOEN | TIM_BKDT_MOEN);
        g_cal_sum_a += raw_a;
        g_cal_sum_b += raw_b;
        g_cal_sum_c += raw_c;
        g_cal_count++;
        if (g_cal_count >= MOTOR_CAL_SAMPLES)
        {
            g_offset_a = (float)g_cal_sum_a / (float)MOTOR_CAL_SAMPLES;
            g_offset_b = (float)g_cal_sum_b / (float)MOTOR_CAL_SAMPLES;
            g_offset_c = (float)g_cal_sum_c / (float)MOTOR_CAL_SAMPLES;
            g_cal_done = true;
        }
        return;
    }

    if (g_foc_cb == NULL)
    {
        ATIM1->BKDT &= ~(TIM_BKDT_AOEN | TIM_BKDT_MOEN);
        return;
    }

    /* Scheme B (standard positive convention): positive current flows INTO motor winding. */
    bsp_motor_sample_t sample = {
        .ia_a = -BOARD_I_SCALE_A_PER_COUNT * ((float)raw_a - g_offset_a),
        .ib_a = -BOARD_I_SCALE_A_PER_COUNT * ((float)raw_b - g_offset_b),
        .ic_a = -BOARD_I_SCALE_A_PER_COUNT * ((float)raw_c - g_offset_c),
        .v_bus = (float)g_vbus_raw * BOARD_VBUS_SCALE_V_PER_COUNT,
        .enc_raw = enc_raw,
    };

    bsp_motor_cmd_t cmd = {
        .pwm_enable = false,
        .da = 0.5f,
        .db = 0.5f,
        .dc = 0.5f,
    };

    g_foc_cb(&sample, &cmd);

    if (cmd.pwm_enable)
    {
        ATIM1->CCDAT1 = duty_to_ccr(cmd.da);
        ATIM1->CCDAT2 = duty_to_ccr(cmd.db);
        ATIM1->CCDAT3 = duty_to_ccr(cmd.dc);
        ATIM1->BKDT |= TIM_BKDT_MOEN;
    }
    else
    {
        ATIM1->BKDT &= ~(TIM_BKDT_AOEN | TIM_BKDT_MOEN);
        ATIM1->CCDAT1 = BOARD_PWM_ARR / 2u;
        ATIM1->CCDAT2 = BOARD_PWM_ARR / 2u;
        ATIM1->CCDAT3 = BOARD_PWM_ARR / 2u;
    }
}
