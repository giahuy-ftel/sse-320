/*
 * SPDX-FileCopyrightText: Copyright 2021-2022 Arm Limited and/or its affiliates <open-source-office@arm.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Licensed under the Apache License, Version 2.0 (the License); you may
 * not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an AS IS BASIS, WITHOUT
 * WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "ethosu_monitor.hpp"

#include <array>
#include <inttypes.h>
#include <stdio.h>

#if __has_include(<zephyr/kernel.h>)
#include <zephyr/kernel.h>
#endif

#if __has_include(<cmsis_core.h>)
#include <cmsis_core.h>
#endif

#if __has_include(<m-profile/armv8m_pmu.h>)
#include <m-profile/armv8m_pmu.h>
#elif __has_include(<pmu_armv8.h>)
#include <pmu_armv8.h>
#endif

#include <executorch/runtime/platform/log.h>

namespace {

struct PerfState {
    uint32_t delegationCount = 0;
    uint64_t armCycleCountStart = 0;
    uint64_t armBackendExecuteCycleCountStart = 0;
    uint64_t armBackendExecuteCycleCount = 0;
    uint64_t armWhenNPURunCycleCountStart = 0;
    uint64_t armWhenNPURunCycleCount = 0;
    uint64_t pmuCycleCount = 0;
};

#if defined(ETHOSU_PMU_EVENT_7)
constexpr std::array<ethosu_pmu_event_type, 8> kEthosuEventIds = {
    static_cast<ethosu_pmu_event_type>(ETHOSU_PMU_EVENT_0),
    static_cast<ethosu_pmu_event_type>(ETHOSU_PMU_EVENT_1),
    static_cast<ethosu_pmu_event_type>(ETHOSU_PMU_EVENT_2),
    static_cast<ethosu_pmu_event_type>(ETHOSU_PMU_EVENT_3),
    static_cast<ethosu_pmu_event_type>(ETHOSU_PMU_EVENT_4),
    static_cast<ethosu_pmu_event_type>(ETHOSU_PMU_EVENT_5),
    static_cast<ethosu_pmu_event_type>(ETHOSU_PMU_EVENT_6),
    static_cast<ethosu_pmu_event_type>(ETHOSU_PMU_EVENT_7)};
#elif defined(ETHOSU_PMU_EVENT_3)
constexpr std::array<ethosu_pmu_event_type, 4> kEthosuEventIds = {
    static_cast<ethosu_pmu_event_type>(ETHOSU_PMU_EVENT_0),
    static_cast<ethosu_pmu_event_type>(ETHOSU_PMU_EVENT_1),
    static_cast<ethosu_pmu_event_type>(ETHOSU_PMU_EVENT_2),
    static_cast<ethosu_pmu_event_type>(ETHOSU_PMU_EVENT_3)};
#else
#error PMU events are not configured. Define ETHOSU_PMU_EVENT_0..N in CMake.
#endif

constexpr size_t kEthosuNumEvents =
    (kEthosuEventIds.size() < ETHOSU_PMU_NCOUNTERS) ? kEthosuEventIds.size()
                                                    : ETHOSU_PMU_NCOUNTERS;

PerfState gPerfState;
std::array<uint64_t, ETHOSU_PMU_NCOUNTERS> gPmuEventCounts = {0};

double cyclesToMs(uint64_t cycles, uint64_t hz) {
    if (hz == 0U) {
        return 0.0;
    }
    return (1000.0 * static_cast<double>(cycles)) / static_cast<double>(hz);
}

double safePerInference(uint64_t value, int numInferences) {
    const int n = (numInferences > 0) ? numInferences : 1;
    return static_cast<double>(value) / static_cast<double>(n);
}

double safePerInferenceMs(double value, int numInferences) {
    const int n = (numInferences > 0) ? numInferences : 1;
    return value / static_cast<double>(n);
}

} // namespace

EthosUMonitor::EthosUMonitor(Backend __backend, bool _merge)
    : numEvents(0), backend(__backend), merge(_merge), mergeCount(0), prevRecord{} {}

void EthosUMonitor::monitorSample(ethosu_driver* drv) {
    switch (backend) {
    case EVENT_RECORDER: {
#if ETHOSU_HAS_EVENT_RECORDER
        const EthosuEventRecord record = {ETHOSU_PMU_Get_CCNTR(drv),
                                          ETHOSU_PMU_Get_QREAD(drv),
                                          ETHOSU_PMU_Get_STATUS(drv),
                                          {{ethosuEventIds[0], ETHOSU_PMU_Get_EVCNTR(drv, 0)},
                                           {ethosuEventIds[1], ETHOSU_PMU_Get_EVCNTR(drv, 1)},
                                           {ethosuEventIds[2], ETHOSU_PMU_Get_EVCNTR(drv, 2)},
                                           {ethosuEventIds[3], ETHOSU_PMU_Get_EVCNTR(drv, 3)}}};

        if (merge && prevRecord.qread == record.qread && prevRecord.status == record.status) {
            mergeCount++;
            break;
        }

        prevRecord.qread = record.qread;
        prevRecord.status = record.status;
        EventRecordData(EventID(EventLevelDetail, EthosuEventComponentNo, 0), &record, sizeof(record));
        break;
#else
        // Event Recorder is not available in this build, fallback to PRINTF behavior.
#endif
    }
    case PRINTF:
    default:
        for (size_t i = 0; i < numEvents; i++) {
            ET_LOG(Info, "ethosu_pmu_cntr%zu : %" PRIu32, i, ETHOSU_PMU_Get_EVCNTR(drv, 0));
        }
    }
}

void EthosUMonitor::release(ethosu_driver* drv) {
    ETHOSU_PMU_Disable(drv);
}

size_t EthosUMonitor::getMergeCount() const {
    return mergeCount;
}

extern "C" {

void ethosu_inference_begin(struct ethosu_driver* drv, void*) {
    ETHOSU_PMU_Enable(drv);
    ETHOSU_PMU_PMCCNTR_CFG_Set_Stop_Event(drv, ETHOSU_PMU_NPU_IDLE);
    ETHOSU_PMU_PMCCNTR_CFG_Set_Start_Event(drv, ETHOSU_PMU_NPU_ACTIVE);

    uint32_t enableMask = ETHOSU_PMU_CCNT_Msk;
    for (size_t i = 0; i < kEthosuNumEvents; ++i) {
        ETHOSU_PMU_Set_EVTYPER(drv, i, kEthosuEventIds[i]);
        enableMask |= (1u << i);
    }
    ETHOSU_PMU_CNTR_Enable(drv, enableMask);
    ETHOSU_PMU_EVCNTR_ALL_Reset(drv);
    ETHOSU_PMU_CYCCNT_Reset(drv);

    gPerfState.armWhenNPURunCycleCountStart = ARM_PMU_Get_CCNTR();
}

void ethosu_inference_end(struct ethosu_driver* drv, void*) {
    gPerfState.delegationCount++;
    gPerfState.pmuCycleCount += ETHOSU_PMU_Get_CCNTR(drv);

    for (size_t i = 0; i < kEthosuNumEvents; ++i) {
        gPmuEventCounts[i] += ETHOSU_PMU_Get_EVCNTR(drv, i);
    }
    ETHOSU_PMU_Disable(drv);

    gPerfState.armWhenNPURunCycleCount +=
        (ARM_PMU_Get_CCNTR() - gPerfState.armWhenNPURunCycleCountStart);
}

void EthosUBackend_execute_begin() {
    gPerfState.armBackendExecuteCycleCountStart = ARM_PMU_Get_CCNTR();
}

void EthosUBackend_execute_end() {
    gPerfState.armBackendExecuteCycleCount +=
        (ARM_PMU_Get_CCNTR() - gPerfState.armBackendExecuteCycleCountStart);
}

} // extern "C"

void StartMeasurements() {
    gPerfState = {};
    gPmuEventCounts.fill(0);
    gPerfState.armCycleCountStart = ARM_PMU_Get_CCNTR();
}

void StopMeasurements(int num_inferences) {
    const uint32_t inferenceCycleCount =
        ARM_PMU_Get_CCNTR() - gPerfState.armCycleCountStart;

    ARM_PMU_CNTR_Disable(
        PMU_CNTENCLR_CCNTR_ENABLE_Msk | PMU_CNTENCLR_CNT0_ENABLE_Msk |
        PMU_CNTENCLR_CNT1_ENABLE_Msk);

    ET_LOG(Info, "NPU Inferences : %d", num_inferences);
    ET_LOG(
        Info,
        "inference_cycle_cntr : %" PRIu32 " (%.2f per inference)",
        inferenceCycleCount,
        safePerInference(static_cast<uint64_t>(inferenceCycleCount), num_inferences));
    ET_LOG(
        Info,
        "NPU delegations: %u (%.2f per inference)",
        gPerfState.delegationCount,
        safePerInference(gPerfState.delegationCount, num_inferences));
    ET_LOG(Info, "Ethos-U PMU report:");
    ET_LOG(
        Info,
        "ethosu_pmu_cycle_cntr : %" PRIu64 " (%.2f per inference)",
        gPerfState.pmuCycleCount,
        safePerInference(gPerfState.pmuCycleCount, num_inferences));

    for (size_t i = 0; i < kEthosuNumEvents; ++i) {
        ET_LOG(
            Info,
            "ethosu_pmu_cntr%zu : %" PRIu64 " (%.2f per inference)",
            i,
            gPmuEventCounts[i],
            safePerInference(gPmuEventCounts[i], num_inferences));
    }

#if defined(CONFIG_SYS_CLOCK_HW_CYCLES_PER_SEC)
    const uint64_t cpuHz = static_cast<uint64_t>(CONFIG_SYS_CLOCK_HW_CYCLES_PER_SEC);
    const double inferenceTotalMs = cyclesToMs(inferenceCycleCount, cpuHz);
    ET_LOG(
        Info,
        "Estimated inference time (cycle-based): %.3f ms total, %.3f ms/inference (CPU @ %" PRIu64
        " Hz)",
        inferenceTotalMs,
        safePerInferenceMs(inferenceTotalMs, num_inferences),
        cpuHz);
#else
    ET_LOG(
        Info,
        "Estimated inference time (cycle-based): unavailable (CONFIG_SYS_CLOCK_HW_CYCLES_PER_SEC is not defined)");
#endif

#if defined(NPU_CLK_HZ)
    const uint64_t npuHz = static_cast<uint64_t>(NPU_CLK_HZ);
    const double totalMs = cyclesToMs(gPerfState.pmuCycleCount, npuHz);
    ET_LOG(
        Info,
        "Estimated NPU active time (PMU): %.3f ms total, %.3f ms/inference (NPU @ %" PRIu64
        " Hz)",
        totalMs,
        safePerInferenceMs(totalMs, num_inferences),
        npuHz);
#else
    ET_LOG(
        Info,
        "Estimated NPU active time (PMU): unavailable (define NPU_CLK_HZ for time conversion)");
#endif
}
