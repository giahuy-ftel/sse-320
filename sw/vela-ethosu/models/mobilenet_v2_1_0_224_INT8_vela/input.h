#if (defined(CONFIG_SOC_SERIES_MPS3) || defined(CONFIG_SOC_SERIES_MPS4)) && \
    DT_NODE_HAS_STATUS(DT_NODELABEL(ddr4), okay)
#define INPUT_ATTR __aligned(4) __attribute__((section("tflm_input")))
#else
#define INPUT_ATTR __aligned(4) __attribute__((section(".rodata.tflm_input")))
#endif

/* Placeholder input buffer for inference-check. */
INPUT_ATTR uint8_t inputData[150528] = { 0 };
