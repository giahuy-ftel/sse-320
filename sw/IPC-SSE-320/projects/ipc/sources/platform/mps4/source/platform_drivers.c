/*
 * SPDX-FileCopyrightText: Copyright 2024-2025 Arm Limited and/or its
 * affiliates <open-source-office@arm.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "platform_drivers.h"

#include <zephyr/logging/log.h>

#include "smm_mps4.h"       /* Memory map for MPS4. */
#include "hdlcd_drv.h"      /* HDLCD driver */
#include "peripheral_irqs.h"    /* Interrupt numbers */

#include <inttypes.h>
#include <string.h>

LOG_MODULE_REGISTER(platform_drivers, LOG_LEVEL_DBG);

#if defined(ARM_NPU)
#include "ethosu_npu_init.h"


#if defined(ETHOS_U_NPU_TIMING_ADAPTER_ENABLED)
#include "ethosu_ta_init.h"
#endif /* ETHOS_U_NPU_TIMING_ADAPTER_ENABLED */

#endif /* ARM_NPU */

#if !defined(USE_SEMIHOSTING)
// #include "uart_stdout.h"    /* stdout over UART. */
#endif /* !defined(USE_SEMIHOSTING) */

/**
 * @brief   Checks if the platform is valid by checking
 *          the CPU ID for the FPGA implementation against
 *          the register from the CPU core.
 * @return  0 if successful, 1 otherwise
 */
static int verify_platform(void);

/**
 * @brief   Initialises the HDLCD for MPS4 platform
 * @return  0 if successful, error code otherwise.
 */
static int platform_hdlcd_init(void);

/** Platform name */
static const char* s_platform_name = DESIGN_NAME;

#define DISPLAY_FRAME_SIZE (HDLCD_RES_HEIGHT * HDLCD_RES_WIDTH * HDLCD_BYTES_PER_PIXEL)
static uint8_t s_display_frame[DISPLAY_FRAME_SIZE] __attribute__((aligned(64))); // Put into normal SRAM
    // __attribute__((section("video_frame_ddr"), aligned(64)));

static int platform_set_hdlcd_framebuffer_base(uintptr_t addr);

int platform_init(void)
{
    int state;
    // SystemCoreClockUpdate();    /* From start up code */

#if !defined(USE_SEMIHOSTING)
    /* UART init - will enable valid use of printf (stdout
     * re-directed at this UART (UART0) */
    // UartStdOutInit();
#endif /* !defined(USE_SEMIHOSTING) */

    // if (0 != (err = verify_platform())) {
    //     return err;
    // }

#if defined(__ICACHE_PRESENT) && (__ICACHE_PRESENT == 1U)
    LOG_INF("Enabling I-cache.");
    SCB_EnableICache();
#endif /* __ICACHE_PRESENT */

#if defined(__DCACHE_PRESENT) && (__DCACHE_PRESENT == 1U)
    LOG_INF("Enabling D-cache.");
    SCB_EnableDCache();
#endif /* __DCACHE_PRESENT */

#if defined(ARM_NPU)

#if defined(ETHOS_U_NPU_TIMING_ADAPTER_ENABLED)
    /* If the platform has timing adapter blocks along with Ethos-U core
     * block, initialise them here. */
    if (0 != (state = arm_ethosu_timing_adapter_init())) {
        return state;
    }
#endif /* ETHOS_U_NPU_TIMING_ADAPTER_ENABLED */

    

    /* If Arm Ethos-U NPU is to be used, we initialise it here */
    if (0 != (state = arm_ethosu_npu_init())) {
        return state;
    }


#endif /* ARM_NPU */

    /* Set the frame buffer for hdlcd first*/
    platform_set_hdlcd_framebuffer_base((uintptr_t)s_display_frame);

    /* Initialise HDLCD device. */
    if (0 != (state = platform_hdlcd_init())) {
        return state;
    }

    /* Print target design APP_INFO */
    LOG_INF("Target system design: %s", s_platform_name);
    return 0;
}

void platform_release(void)
{
    __disable_irq();
}

const char* platform_name(void)
{
    return s_platform_name;
}

#define CREATE_MASK(msb, lsb)           (int)(((1U << ((msb) - (lsb) + 1)) - 1) << (lsb))
#define MASK_BITS(arg, msb, lsb)        (int)((arg) & CREATE_MASK(msb, lsb))
#define EXTRACT_BITS(arg, msb, lsb)     (int)(MASK_BITS(arg, msb, lsb) >> (lsb))

__attribute__((unused)) static int verify_platform(void)
{
    uint32_t id = 0;
    uint32_t fpgaid = 0;
    uint32_t apnote = 0;
    uint32_t rev = 0;
    uint32_t aid = 0;
    uint32_t fpga_clk = 0;
    const uint32_t ascii_A = (uint32_t)('A');

    /* Initialise the LEDs as the switches are */
    MPS4_FPGAIO->LED = MPS4_FPGAIO->SWITCHES & 0xFF;

    LOG_INF("Processor internal clock: %" PRIu32 "Hz", MPS4_SCC->CFG_ACLK);

    /* Get revision APP_INFOrmation from various registers */
    rev = MPS4_SCC->CFG_REG4;
    fpgaid = MPS4_SCC->SCC_ID;
    aid = MPS4_SCC->SCC_AID;
    apnote = EXTRACT_BITS(fpgaid, 15, 4);
    fpga_clk = MPS4_SCC->CFG_ACLK;

    LOG_INF("V2M-MPS4 revision %c", (char)(rev + ascii_A));
    LOG_INF("Application Note AN%" PRIx32 ", Revision %c", apnote,
        (char)(EXTRACT_BITS(aid, 23, 20) + ascii_A));
    LOG_INF("MPS4 build %d", EXTRACT_BITS(aid, 31, 24));
    LOG_INF("MPS4 core clock has been set to: %" PRIu32 "Hz", fpga_clk);

    /* Display CPU ID */
    id = SCB->CPUID;
    LOG_INF("CPU ID: 0x%08" PRIx32 "", id);

    if(EXTRACT_BITS(id, 15, 8) == 0xD2) {
        if (EXTRACT_BITS(id, 7, 4) == 3) {
            LOG_INF("CPU: Cortex-M85 r%dp%d",
                  EXTRACT_BITS(id, 23, 20),EXTRACT_BITS(id, 3, 0));
#if defined (ARMv81MML_DSP_DP_MVE_FP) || defined (CPU_CORTEX_M85)
            /* CPU ID should be "0x_41_0f_d2_30" for Cortex-M85 */
            return 0;
#endif /* (ARMv81MML_DSP_DP_MVE_FP) || (CPU_CORTEX_M85) */
        } else if (EXTRACT_BITS(id, 7, 4) == 2) {
            LOG_INF("CPU: Cortex-M55 r%dp%d",
                EXTRACT_BITS(id, 23, 20),EXTRACT_BITS(id, 3, 0));
#if defined (CPU_CORTEX_M55)
            /* CPU ID should be "0x_41_0f_d2_20" for Cortex-M55 */
            return 0;
#endif /* CPU_CORTEX_M55 */
        } else if (EXTRACT_BITS(id, 7, 4) == 1) {
            LOG_INF("CPU: Cortex-M33 r%dp%d",
                EXTRACT_BITS(id, 23, 20),EXTRACT_BITS(id, 3, 0));
#if defined (CPU_CORTEX_M33)
            return 0;
#endif /* CPU_CORTEX_M33 */
        } else if (EXTRACT_BITS(id, 7, 4) == 0) {
            LOG_INF("CPU: Cortex-M23 r%dp%d",
                EXTRACT_BITS(id, 23, 20),EXTRACT_BITS(id, 3, 0));
        } else {
            LOG_INF("CPU: Cortex-M processor family");
        }
    } else if (EXTRACT_BITS(id, 15, 8) == 0xC6) {
        LOG_INF("CPU: Cortex-M%d+ r%dp%d",
            EXTRACT_BITS(id, 7, 4), EXTRACT_BITS(id, 23, 20),
            EXTRACT_BITS(id, 3, 0));
    } else {
        LOG_INF("CPU: Cortex-M%d r%dp%d",
            EXTRACT_BITS(id, 7, 4), EXTRACT_BITS(id, 23, 20),
            EXTRACT_BITS(id, 3, 0));
    }

    /* If the CPU is anything other than Arm Cortex-M33, Arm Cortex-M55 or
     * Arm Cortex-M85, we return 1 */
    LOG_ERR("CPU mismatch!");
    return 1;
}

static const struct hdlcd_dev_cfg_t HDLCD_DEV_CFG_S = {
    .base = HDLCD_BASE_S,
    .polarities = (POLARITIES_DATA_POLARITY_Msk |
                   POLARITIES_DATAEN_POLARITY_Msk |
                   POLARITIES_HSYNC_POLARITY_Pos),
    .bus_options = ((4 << BUS_OPTIONS_MAX_OUTSTANDING_Pos) |
                    BUS_OPTIONS_BURST_16_Msk)};

struct hdlcd_dev_data_t HDLCD_DEV_DATA_S = {.is_initialized = false};

struct hdlcd_dev_t HDLCD_DEV_S = {
    &(HDLCD_DEV_CFG_S),
    &(HDLCD_DEV_DATA_S)};


static struct hdlcd_dev_t* platform_get_hdlcd_dev()
{
    return &HDLCD_DEV_S;
}

int platform_set_hdlcd_framebuffer_base(uintptr_t addr)
{
    struct hdlcd_dev_t* hdlcd_dev = platform_get_hdlcd_dev();

    if ((addr & 0x7U) != 0U) {
        LOG_ERR("HDLCD framebuffer base must be 8-byte aligned: 0x%" PRIxPTR "", addr);
        return -1;
    }

    hdlcd_set_framebuffer_base((uint32_t)addr);

    if (hdlcd_dev->data->is_initialized &&
        hdlcd_set_frame_buffer_base_address(hdlcd_dev, (uint32_t)addr) != HDLCD_ERR_NONE) {
        LOG_ERR("Failed to update HDLCD framebuffer base: 0x%" PRIxPTR "", addr);
        return -1;
    }

    return 0;
}

uintptr_t platform_get_hdlcd_framebuffer_base(void)
{
    return (uintptr_t)hdlcd_get_framebuffer_base();
}
int platform_get_hdlcd_frame_size(void)
{ 
    return DISPLAY_FRAME_SIZE;
}

static void HDLCD_Handler(void)
{
    /* Clear IRQ */
    hdlcd_clear_irq(platform_get_hdlcd_dev(), INT_DMA_END_Msk);
    __NVIC_ClearPendingIRQ(HDLCD_IRQn);
}

static void enable_hdlcd_irq(void)
{
    NVIC_ClearPendingIRQ(HDLCD_IRQn);
    NVIC_SetVector(HDLCD_IRQn, (uint32_t)HDLCD_Handler);
    NVIC_EnableIRQ(HDLCD_IRQn);
    hdlcd_enable_irq(platform_get_hdlcd_dev(), INT_DMA_END_Msk);
}

static int platform_hdlcd_init(void)
{
    /* Initialise HDLCD */
    struct hdlcd_dev_t* hdlcd_dev = platform_get_hdlcd_dev();
    const uint32_t fb_base = hdlcd_get_framebuffer_base();
    enum hdlcd_error_t hdlcd_err = hdlcd_init(hdlcd_dev);

    if (hdlcd_err != HDLCD_ERR_NONE) {
        LOG_ERR("HDLCD initialization failed.");
        return hdlcd_err;
    }
    LOG_DBG("HDLCD device init");

    hdlcd_err = hdlcd_static_config(hdlcd_dev);
    if (hdlcd_err != HDLCD_ERR_NONE) {
        LOG_ERR("Failed to set HDLCD resolution.");
        return hdlcd_err;
    }

#if HDLCD_USE_CUSTOM_TIMING
    const struct hdlcd_resolution_cfg_t custom_res = {
        .h_data = HDLCD_RES_WIDTH,
        .h_front_porch = HDLCD_TIMING_H_FRONT_PORCH,
        .h_sync = HDLCD_TIMING_H_SYNC,
        .h_back_porch = HDLCD_TIMING_H_BACK_PORCH,
        .v_data = HDLCD_RES_HEIGHT,
        .v_front_porch = HDLCD_TIMING_V_FRONT_PORCH,
        .v_sync = HDLCD_TIMING_V_SYNC,
        .v_back_porch = HDLCD_TIMING_V_BACK_PORCH,
    };

    hdlcd_err = hdlcd_set_custom_resolution(hdlcd_dev, &custom_res);
#else
    const enum hdlcd_resolution_t res =
#if (HDLCD_RES_HEIGHT == 240) && (HDLCD_RES_WIDTH == 320)
        HDLCD_RES_320x240;
#elif (HDLCD_RES_HEIGHT == 480) && (HDLCD_RES_WIDTH == 640)
        HDLCD_RES_VGA;
#elif (HDLCD_RES_HEIGHT == 720) && (HDLCD_RES_WIDTH == 1280)
        HDLCD_RES_HD720;
#elif (HDLCD_RES_HEIGHT == 1080) && (HDLCD_RES_WIDTH == 1920)
        HDLCD_RES_HD1080;
#else
        HDLCD_RES_VGA;
#endif

    hdlcd_err = hdlcd_set_resolution(hdlcd_dev, res);
#endif

    if (hdlcd_err != HDLCD_ERR_NONE) {
        LOG_ERR("Failed to set HDLCD resolution.");
        return hdlcd_err;
    }

#if HDLCD_USE_CUSTOM_TIMING
    LOG_INF("HDLCD custom resolution: %ux%u (hfp=%u, hsync=%u, hbp=%u, vfp=%u, vsync=%u, vbp=%u)",
             HDLCD_RES_WIDTH,
             HDLCD_RES_HEIGHT,
             HDLCD_TIMING_H_FRONT_PORCH,
             HDLCD_TIMING_H_SYNC,
             HDLCD_TIMING_H_BACK_PORCH,
             HDLCD_TIMING_V_FRONT_PORCH,
             HDLCD_TIMING_V_SYNC,
             HDLCD_TIMING_V_BACK_PORCH);
#else
    LOG_INF("HDLCD resolution id: %d (%ux%u)", res, HDLCD_RES_WIDTH, HDLCD_RES_HEIGHT);
#endif
    enable_hdlcd_irq();

    if (fb_base == 0U) {
        LOG_ERR("HDLCD framebuffer base is not configured.");
        LOG_ERR("Call platform_set_hdlcd_framebuffer_base() before platform_init().");
        return HDLCD_ERR;
    }

    struct hdlcd_buffer_cfg_t cfg = {
        .base_address = fb_base,
        .line_length = HDLCD_RES_WIDTH * HDLCD_BYTES_PER_PIXEL,
        .line_count = HDLCD_RES_HEIGHT - 1,
        .line_pitch = HDLCD_RES_WIDTH * HDLCD_BYTES_PER_PIXEL,
        .pixel_format = ((HDLCD_BYTES_PER_PIXEL - 1) << PIXEL_FORMAT_BYTES_PER_PIXEL_Pos)
    };

    hdlcd_err = hdlcd_buffer_config(hdlcd_dev, &cfg);
    if (hdlcd_err != HDLCD_ERR_NONE) {
        LOG_ERR("Failed to set HDLCD config.");
        return hdlcd_err;
    }
    LOG_DBG("HDLCD base address set");

#if (HDLCD_BYTES_PER_PIXEL == 1)
    const struct hdlcd_pixel_cfg_t hdlcd_pixel_cfg = {
        .red.default_color   = 0x00,
        .red.bit_size        = 0x8,
        .red.offset          = 0x00,
        .green.default_color = 0x00,
        .green.bit_size      = 0x8,
        .green.offset        = 0x00,
        .blue.default_color  = 0x00,
        .blue.bit_size       = 0x8,
        .blue.offset         = 0x00
    };
#elif (HDLCD_BYTES_PER_PIXEL == 2)
    /*
     * VSI stream is configured as BGR565, so map LCD color extractors as:
     * bits[15:11] = Blue, bits[10:5] = Green, bits[4:0] = Red.
     */
    const struct hdlcd_pixel_cfg_t hdlcd_pixel_cfg = {
        .red.default_color   = 0x00,
        .red.bit_size        = 0x5,
        .red.offset          = 0x00,
        .green.default_color = 0x00,
        .green.bit_size      = 0x6,
        .green.offset        = 0x5,
        .blue.default_color  = 0x00,
        .blue.bit_size       = 0x5,
        .blue.offset         = 0x0B
    };
#else
    const struct hdlcd_pixel_cfg_t hdlcd_pixel_cfg = {
        .red.default_color   = 0x00,
        .red.bit_size        = 0x8,
        .red.offset          = 0x00,
        .green.default_color = 0x00,
        .green.bit_size      = 0x8,
        .green.offset        = 0x8,
        .blue.default_color  = 0x00,
        .blue.bit_size       = 0x8,
        .blue.offset         = 0x10
    };
#endif

    hdlcd_err = hdlcd_pixel_config(hdlcd_dev, &hdlcd_pixel_cfg);
    if (hdlcd_err != HDLCD_ERR_NONE) {
        LOG_ERR("Failed to set HDLCD pixel config.");
        return hdlcd_err;
    }

    memset((uint8_t*)fb_base, 0, cfg.line_pitch * cfg.line_count + 1);

    hdlcd_err = hdlcd_enable(hdlcd_dev);
    if (hdlcd_err != HDLCD_ERR_NONE) {
        LOG_ERR("Failed to enable HDLCD.");
    }

    LOG_DBG("HDLCD device initialised.");
    return 0;
}
