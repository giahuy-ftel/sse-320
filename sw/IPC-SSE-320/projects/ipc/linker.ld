/* Place large ExecuTorch blobs in DDR4 instead of ISRAM/FLASH image region. */
#if DT_NODE_HAS_STATUS(DT_NODELABEL(ddr4), okay)
GROUP_START(DDR4)

SECTION_DATA_PROLOGUE(_EXECUTORCH_DDR4_SECTION,,SUBALIGN(16))
{
	. = ALIGN(16);
	/* Generated model section name from ET_PTE_SECTION default */
	*(network_model_sec)
	/* Backward-compatible: older setting used .data.model_pte */
	*(.data.model_pte)
	/* Large mutable/input pools used by runner */
	*(input_data_sec)
	*(expected_output_data_sec)
	*(output_data_sec)
} GROUP_LINK_IN(DDR4)

GROUP_END(DDR4)
#endif
