#if (defined(CONFIG_SOC_SERIES_MPS3) || defined(CONFIG_SOC_SERIES_MPS4)) && \
    DT_NODE_HAS_STATUS(DT_NODELABEL(ddr4), okay)
#define INPUT_ATTR __aligned(4) __attribute__((section("tflm_input")))
#else
#define INPUT_ATTR __aligned(4) __attribute__((section(".rodata.tflm_input")))
#endif

/*
 * Person-detection model expects a 96x96 grayscale tensor (9216 bytes).
 * This default input is zero-initialized placeholder data.
 */
INPUT_ATTR uint8_t inputData[96 * 96] = { 0 };
