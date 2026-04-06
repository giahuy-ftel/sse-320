/* Place large ExecuTorch blobs in DDR4 instead of ISRAM/FLASH image region. */
#if DT_NODE_HAS_STATUS(DT_NODELABEL(ddr4), okay)
GROUP_START(DDR4)

SECTION_DATA_PROLOGUE(_EXECUTORCH_DDR4_MODEL_SECTION,,SUBALIGN(16))
{
	. = ALIGN(16);
	/* Generated model section name from ET_PTE_SECTION default */
	*(network_model_sec)
	. = ALIGN(16);
	*(input_data_sec)
	. = ALIGN(16);
	*(tensor_arena)
	. = ALIGN(16);
	*(ethosu_scratch)
	. = ALIGN(64);
	*(display_frame)
} GROUP_LINK_IN(DDR4)

GROUP_END(DDR4)
#endif
