#
# SPDX-FileCopyrightText: Copyright 2019-2023, 2025 Arm Limited and/or its affiliates <open-source-office@arm.com>
# SPDX-License-Identifier: Apache-2.0
#
# Licensed under the Apache License, Version 2.0 (the License); you may
# not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
# www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an AS IS BASIS, WITHOUT
# WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
#

target_include_directories(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})


target_sources(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/arm_memory_allocator.cpp)
target_sources(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/arm_perf_monitor.cpp)
# target_sources(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/arm_executor_runner.cpp)

if(NOT DEFINED EXECUTORCH_DIR)
    if(DEFINED ZEPHYR_EXECUTORCH_MODULE_DIR)
        set(EXECUTORCH_DIR ${ZEPHYR_EXECUTORCH_MODULE_DIR})
    else()
        message(FATAL_ERROR "ExecuTorch module not found for inference-process.")
    endif()
endif()

include(${EXECUTORCH_DIR}/tools/cmake/Utils.cmake)

target_link_libraries(app PRIVATE libexecutorch)

if(TARGET executorch_delegate_ethos_u)
    executorch_target_link_options_shared_lib(executorch_delegate_ethos_u)
    target_link_libraries(app PRIVATE executorch_delegate_ethos_u)
    message(STATUS "Linking ExecuTorch Ethos-U delegate")
endif()
if(TARGET portable_kernels)
    executorch_target_link_options_shared_lib(portable_kernels)
    target_link_libraries(app PRIVATE portable_kernels)
endif()
if(TARGET portable_ops_lib)
    target_link_libraries(app PRIVATE portable_ops_lib)
endif()
if(TARGET quantized_kernels)
    executorch_target_link_options_shared_lib(quantized_kernels)
    target_link_libraries(app PRIVATE quantized_kernels)
endif()
if(TARGET cortex_m_kernels)
    executorch_target_link_options_shared_lib(cortex_m_kernels)
    target_link_libraries(app PRIVATE cortex_m_kernels)
endif()
if(TARGET cortex_m_ops_lib)
    executorch_target_link_options_shared_lib(cortex_m_ops_lib)
    target_link_libraries(app PRIVATE cortex_m_ops_lib)
endif()
if(TARGET ethosu_core_driver)
    target_link_libraries(app PRIVATE ethosu_core_driver)
endif()

# Always enable Ethos-U compile path for inference monitor/runner sources.
target_compile_definitions(app PRIVATE ETHOSU)
if(DEFINED NPU_CLK_HZ)
    target_compile_definitions(app PRIVATE NPU_CLK_HZ=${NPU_CLK_HZ})
endif()

# PMU event selection for Ethos-U monitor callbacks.
if(CONFIG_ETHOS_U85_128 OR CONFIG_ETHOS_U85_256 OR CONFIG_ETHOS_U85_512 OR CONFIG_ETHOS_U85_1024 OR CONFIG_ETHOS_U85_2048)
    target_compile_definitions(app PRIVATE ETHOSU ETHOSU85)
    set(ETHOSU_PMU_EVENT_0 ETHOSU_PMU_SRAM_RD_DATA_BEAT_RECEIVED  CACHE STRING "PMU Event #0")
    set(ETHOSU_PMU_EVENT_1 ETHOSU_PMU_SRAM_WR_DATA_BEAT_WRITTEN   CACHE STRING "PMU Event #1")
    set(ETHOSU_PMU_EVENT_2 ETHOSU_PMU_EXT_RD_DATA_BEAT_RECEIVED   CACHE STRING "PMU Event #2")
    set(ETHOSU_PMU_EVENT_3 ETHOSU_PMU_EXT_WR_DATA_BEAT_WRITTEN    CACHE STRING "PMU Event #3")
    set(ETHOSU_PMU_EVENT_4 ETHOSU_PMU_SRAM0_RD_DATA_BEAT_RECEIVED CACHE STRING "PMU Event #4")
    set(ETHOSU_PMU_EVENT_5 ETHOSU_PMU_SRAM1_RD_DATA_BEAT_RECEIVED CACHE STRING "PMU Event #5")
    set(ETHOSU_PMU_EVENT_6 ETHOSU_PMU_SRAM2_RD_DATA_BEAT_RECEIVED CACHE STRING "PMU Event #6")
    set(ETHOSU_PMU_EVENT_7 ETHOSU_PMU_SRAM3_RD_DATA_BEAT_RECEIVED CACHE STRING "PMU Event #7")
    target_compile_definitions(app PRIVATE
        ETHOSU_PMU_EVENT_0=${ETHOSU_PMU_EVENT_0}
        ETHOSU_PMU_EVENT_1=${ETHOSU_PMU_EVENT_1}
        ETHOSU_PMU_EVENT_2=${ETHOSU_PMU_EVENT_2}
        ETHOSU_PMU_EVENT_3=${ETHOSU_PMU_EVENT_3}
        ETHOSU_PMU_EVENT_4=${ETHOSU_PMU_EVENT_4}
        ETHOSU_PMU_EVENT_5=${ETHOSU_PMU_EVENT_5}
        ETHOSU_PMU_EVENT_6=${ETHOSU_PMU_EVENT_6}
        ETHOSU_PMU_EVENT_7=${ETHOSU_PMU_EVENT_7}
    )
else()
    set(ETHOSU_PMU_EVENT_0 ETHOSU_PMU_AXI0_RD_DATA_BEAT_RECEIVED CACHE STRING "PMU Event #0")
    set(ETHOSU_PMU_EVENT_1 ETHOSU_PMU_AXI0_WR_DATA_BEAT_WRITTEN  CACHE STRING "PMU Event #1")
    set(ETHOSU_PMU_EVENT_2 ETHOSU_PMU_AXI1_RD_DATA_BEAT_RECEIVED CACHE STRING "PMU Event #2")
    set(ETHOSU_PMU_EVENT_3 ETHOSU_PMU_AXI1_WR_DATA_BEAT_WRITTEN  CACHE STRING "PMU Event #3")
    target_compile_definitions(app PRIVATE
        ETHOSU_PMU_EVENT_0=${ETHOSU_PMU_EVENT_0}
        ETHOSU_PMU_EVENT_1=${ETHOSU_PMU_EVENT_1}
        ETHOSU_PMU_EVENT_2=${ETHOSU_PMU_EVENT_2}
        ETHOSU_PMU_EVENT_3=${ETHOSU_PMU_EVENT_3}
    )
endif()
