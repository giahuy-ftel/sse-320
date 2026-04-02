#if (defined(CONFIG_SOC_SERIES_MPS3) || defined(CONFIG_SOC_SERIES_MPS4)) && \
    DT_NODE_HAS_STATUS(DT_NODELABEL(ddr4), okay)
#define OUTPUT_ATTR __aligned(4) __attribute__((section("tflm_output")))
#else
#define OUTPUT_ATTR __aligned(4) __attribute__((section(".rodata.tflm_output")))
#endif

/*
 * Expected output captured from this model/input pair on Corstone-320 FVP.
 * Tensor format: [no_person_score, person_score].
 */
OUTPUT_ATTR uint8_t expectedOutputData[] = { 0x50, 0xb0 };
