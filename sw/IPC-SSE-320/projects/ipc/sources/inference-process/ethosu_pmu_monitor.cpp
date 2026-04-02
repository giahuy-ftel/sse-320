/*
 * SPDX-FileCopyrightText: <text>Copyright 2025 Arm Limited and/or its
 * affiliates <open-source-office@arm.com></text>
 * SPDX-License-Identifier: Apache-2.0
 */

#include <ethosu_driver.h>
#include <pmu_ethosu.h>
#include <zephyr/sys/printk.h>

#include <cinttypes>

#ifndef NPU_CLK_HZ
#define NPU_CLK_HZ 400000000ULL
#endif
#define PMU_PRINT_EVERY_N 5U
static uint32_t s_pmu_print_count = 0U;

/* Selected PMU events (configured via CMake definitions ETHOSU_PMU_EVENT_N) */
static const enum ethosu_pmu_event_type pmu_events[ETHOSU_PMU_NCOUNTERS] = {
	ETHOSU_PMU_EVENT_0, ETHOSU_PMU_EVENT_1, ETHOSU_PMU_EVENT_2, ETHOSU_PMU_EVENT_3,
#if (ETHOSU_PMU_NCOUNTERS > 4)
	ETHOSU_PMU_EVENT_4, ETHOSU_PMU_EVENT_5, ETHOSU_PMU_EVENT_6, ETHOSU_PMU_EVENT_7,
#endif
};

static inline uint32_t pmu_counter_mask(uint32_t idx)
{
	switch (idx) {
	case 0:
		return ETHOSU_PMU_CNT1_Msk;
	case 1:
		return ETHOSU_PMU_CNT2_Msk;
	case 2:
		return ETHOSU_PMU_CNT3_Msk;
	case 3:
		return ETHOSU_PMU_CNT4_Msk;
#if (ETHOSU_PMU_NCOUNTERS > 4)
	case 4:
		return ETHOSU_PMU_CNT5_Msk;
	case 5:
		return ETHOSU_PMU_CNT6_Msk;
	case 6:
		return ETHOSU_PMU_CNT7_Msk;
	case 7:
		return ETHOSU_PMU_CNT8_Msk;
#endif
	default:
		return 0;
	}
}

extern "C" void ethosu_inference_begin(struct ethosu_driver *drv, void *)
{
	ETHOSU_PMU_Enable(drv);

	for (uint32_t i = 0; i < ETHOSU_PMU_NCOUNTERS; ++i) {
		ETHOSU_PMU_Set_EVTYPER(drv, i, pmu_events[i]);
		ETHOSU_PMU_CNTR_Enable(drv, pmu_counter_mask(i));
	}

	ETHOSU_PMU_PMCCNTR_CFG_Set_Stop_Event(drv, ETHOSU_PMU_NPU_IDLE);
	ETHOSU_PMU_PMCCNTR_CFG_Set_Start_Event(drv, ETHOSU_PMU_NPU_ACTIVE);
	ETHOSU_PMU_CNTR_Enable(drv, ETHOSU_PMU_CCNT_Msk);
	ETHOSU_PMU_CYCCNT_Reset(drv);
	ETHOSU_PMU_EVCNTR_ALL_Reset(drv);
}

extern "C" void ethosu_inference_end(struct ethosu_driver *drv, void *)
{
	const uint64_t cycles = ETHOSU_PMU_Get_CCNTR(drv);
	const uint64_t inference_time_us = (cycles * 1000000ULL) / NPU_CLK_HZ;
	const uint64_t inference_time_ms_int = inference_time_us / 1000ULL;
	const uint64_t inference_time_ms_frac = inference_time_us % 1000ULL;

	ETHOSU_PMU_Disable(drv);
	++s_pmu_print_count;
	if ((s_pmu_print_count % PMU_PRINT_EVERY_N) != 0U) {
		return;
	}

	/*
	 * Use printk here instead of Zephyr LOG_* because this callback can run in
	 * timing-critical/ISR-like paths where deferred logging may be delayed or
	 * dropped under high inference frequency.
	 */
	printk("[PMU] npu_cycles=%llu inference_time_us=%llu inference_time_ms=%llu.%03llu\n",
	       (unsigned long long)cycles,
	       (unsigned long long)inference_time_us,
	       (unsigned long long)inference_time_ms_int,
	       (unsigned long long)inference_time_ms_frac);
}
