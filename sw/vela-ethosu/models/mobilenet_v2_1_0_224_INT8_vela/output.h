#if (defined(CONFIG_SOC_SERIES_MPS3) || defined(CONFIG_SOC_SERIES_MPS4)) && \
    DT_NODE_HAS_STATUS(DT_NODELABEL(ddr4), okay)
#define OUTPUT_ATTR __aligned(4) __attribute__((section("tflm_output")))
#else
#define OUTPUT_ATTR __aligned(4) __attribute__((section(".rodata.tflm_output")))
#endif

/* Inference-check mode: skip strict expected-output compare. */
#define MODEL_DISABLE_EXPECTED_OUTPUT_CHECK 1
OUTPUT_ATTR uint8_t expectedOutputData[] = { 0x00 };
