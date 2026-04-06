#----------------------------------------------------------------------------
#  SPDX-FileCopyrightText: Copyright 2022, 2024-2025 Arm Limited and/or its
#  affiliates <open-source-office@arm.com>
#  SPDX-License-Identifier: Apache-2.0
#
#  Licensed under the Apache License, Version 2.0 (the "License");
#  you may not use this file except in compliance with the License.
#  You may obtain a copy of the License at
#
#      http://www.apache.org/licenses/LICENSE-2.0
#
#  Unless required by applicable law or agreed to in writing, software
#  distributed under the License is distributed on an "AS IS" BASIS,
#  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
#  See the License for the specific language governing permissions and
#  limitations under the License.
#----------------------------------------------------------------------------

#########################################################
#         Arm Ethos-U NPU initialization component      #
#########################################################


set(ETHOS_U_NPU_COMPONENT ethos_u_npu)
set(ETHOS_U_NPU_DRIVER_SRC_PATH "${ZEPHYR_BASE}/../modules/hal/ethos_u")
set(ETHOS_U_NPU_CONFIG_ID "H2048")
set(ETHOS_U_NPU_ID U85)
set(ETHOSU_TARGET_NPU_CONFIG ethos-u85-2048)
set(ETHOS_U_NPU_MEMORY_MODE Shared_Sram)

if (NOT DEFINED ETHOS_U_NPU_DRIVER_SRC_PATH)
    message(FATAL_ERROR "ETHOS_U_NPU_DRIVER_SRC_PATH should"
            " be defined when ETHOS_U_NPU_ENABLED=${ETHOS_U_NPU_ENABLED}")
endif()

# For the driver, we need to provide the CMSIS_PATH variable
set(CMSIS_PATH ${CMSIS_SRC_PATH} CACHE PATH "Path to CMSIS directory")

# Definitions that should be overridden by the platform wrapping this project.
# Otherwise, these defaults will be used.
set(ETHOS_U_BASE_ADDR    "0x50004000"    CACHE STRING "Ethos-U NPU base address")
set(ETHOS_U_IRQN         "16"            CACHE STRING "Ethos-U NPU Interrupt")
set(ETHOS_U_SEC_ENABLED  "1"             CACHE STRING "Ethos-U NPU Security enable")
set(ETHOS_U_PRIV_ENABLED "1"             CACHE STRING "Ethos-U NPU Privilege enable")

# Driver needs to know what MAC configuration to build for.
if (NOT DEFINED ETHOS_U_NPU_CONFIG_ID)
    set(ETHOS_U_NPU_CONFIG_ID "H128")
endif()

## Memory mode target definition
if (NOT DEFINED ETHOS_U_NPU_ID)
    set(ETHOS_U_NPU_ID U55)
endif()

if(ETHOS_U_NPU_CONFIG_ID MATCHES "^[A-Z]([0-9]+$)")
    set(ETHOSU_MACS ${CMAKE_MATCH_1})
else()
    message(FATAL_ERROR "Couldn't work out Ethos-U number of MACS from ${ETHOS_U_NPU_CONFIG_ID}")
endif()
set(ETHOSU_TARGET_NPU_CONFIG
        "ethos-${ETHOS_U_NPU_ID}-${ETHOSU_MACS}" CACHE STRING "Target Ethos-U configuration for driver.")

if (NOT DEFINED ETHOS_U_NPU_MEMORY_MODE)
    set(ETHOS_U_NPU_MEMORY_MODE Shared_Sram)
endif()

if (NOT DEFINED ETHOS_U_NPU_CACHE_SIZE)
    set(ETHOS_U_NPU_CACHE_SIZE 393216)
endif()

if (ETHOS_U_NPU_MEMORY_MODE STREQUAL Sram_Only)
    set(ETHOS_U_NPU_MEMORY_MODE_FLAG "-DETHOS_U_NPU_MEMORY_MODE=ETHOS_U_NPU_MEM_MODE_SRAM_ONLY")
elseif (ETHOS_U_NPU_MEMORY_MODE STREQUAL Shared_Sram)
    # Shared Sram can be used for Ethos-U55 and Ethos-U65
    set(ETHOS_U_NPU_MEMORY_MODE_FLAG "-DETHOS_U_NPU_MEMORY_MODE=ETHOS_U_NPU_MEMORY_MODE_SHARED_SRAM")
elseif (ETHOS_U_NPU_MEMORY_MODE STREQUAL Dedicated_Sram)
    # Dedicated Sram is used only for Ethos-U65 and Ethos-U85
    if (ETHOS_U_NPU_ID STREQUAL U65 OR ETHOS_U_NPU_ID STREQUAL U85)
        list(APPEND ETHOS_U_NPU_MEMORY_MODE_FLAG
            "-DETHOS_U_NPU_MEMORY_MODE=ETHOS_U_NPU_MEMORY_MODE_DEDICATED_SRAM"
            "-DETHOS_U_NPU_CACHE_SIZE=${ETHOS_U_NPU_CACHE_SIZE}")
    else ()
        message(FATAL_ERROR
            "Non compatible Ethos-U NPU memory mode and processor "
            "${ETHOS_U_NPU_MEMORY_MODE} - ${ETHOS_U_NPU_ID}. "
            "`dedicated_sram` can be used only for Ethos-U65 or Ethos-U85.")
    endif ()
else ()
    message(FATAL_ERROR "Non compatible Ethos-U NPU memory mode ${ETHOS_U_NPU_MEMORY_MODE}")
endif ()



# For Ethos-U driver, we need to override the default region configs
# Region numbers are decided by Vela and they do not need to conform to set rules.
# Traditionally they have been used as:
#
# Region 0: Weights and biases (and const tensors)
# Region 1: IFM/OFM/Calculation buffers (tensor arena)
# Region 2: Ethos-U'd dedicated cache region (fast cache memory)
#
# NOTE: The above scheme is completely dependent on Vela and could potentially
#       change.
#
# Common definitions:
# For Ethos-U55/U65/U85, region configs are set as:
#   0 or 1 = AXI0 set
#   2 or 3 = AXI1 set
target_compile_definitions(app PRIVATE
    NPU_REGIONCFG_2=1   # AXI0=M0
    NPU_REGIONCFG_3=1   # AXI0=M0
    NPU_REGIONCFG_4=1   # AXI0=M0
    NPU_REGIONCFG_5=1   # AXI0=M0
    NPU_REGIONCFG_6=1   # AXI0=M0
    NPU_REGIONCFG_7=1)  # AXI0=M0

# Definitions relevant for all NPUs but depend on memory mode
if (ETHOS_U_NPU_MEMORY_MODE STREQUAL Dedicated_Sram)
    target_compile_definitions(app PRIVATE
        NPU_QCONFIG=3       # AXI1=M1
        NPU_REGIONCFG_0=3   # AXI1=M1
        NPU_REGIONCFG_1=3)  # AXI1=M1
elseif (ETHOS_U_NPU_MEMORY_MODE STREQUAL Shared_Sram)
    target_compile_definitions(app PRIVATE
        NPU_QCONFIG=3       # AXI1=M1
        NPU_REGIONCFG_0=3   # AXI1=M1
        NPU_REGIONCFG_1=0)  # AXI0=M0
else()
    target_compile_definitions(app PRIVATE
        NPU_QCONFIG=0       # AXI0=M0
        NPU_REGIONCFG_0=0   # AXI0=M0
        NPU_REGIONCFG_1=0)  # AXI0=M0
endif()

# Ethos-U55 supports a maximum burst length of 64 bytes, Ethos-U65 supports up to 128 bytes,
# and Ethos-U85 supports up to 256 bytes.
# Although, this is system implementation dependent the platforms we build for should support the
# maximum burst length for all NPU configurations.
if (ETHOS_U_NPU_ID STREQUAL U65)
    target_compile_definitions(app PRIVATE
        AXI_LIMIT0_MAX_BEATS_BYTES=1
        AXI_LIMIT1_MAX_BEATS_BYTES=1
        AXI_LIMIT2_MAX_BEATS_BYTES=1
        AXI_LIMIT3_MAX_BEATS_BYTES=1) # 0 = 64 byte burst & 1 = 128 byte burst
elseif (ETHOS_U_NPU_ID STREQUAL U85)
    target_compile_definitions(app PRIVATE
        AXI_LIMIT_SRAM_MAX_BEATS=2
        AXI_LIMIT_EXT_MAX_BEATS=2) # 0 = 64 byte burst, 1 = 128 byte burst, 2 = 256 byte burst
endif()

## Include directories 
target_include_directories(app PRIVATE
    include
    )

## Component sources
target_sources(app PRIVATE
    ethosu_cpu_cache.c
    ethosu_npu_init.c
    )

target_compile_definitions(app
    PRIVATE
    ARM_NPU
    ${ETHOS_U_NPU_MEMORY_MODE_FLAG}
    ETHOS_U_BASE_ADDR=${ETHOS_U_BASE_ADDR}
    ETHOS_U_IRQN=${ETHOS_U_IRQN}
    ETHOS_U_SEC_ENABLED=${ETHOS_U_SEC_ENABLED}
    ETHOS_U_PRIV_ENABLED=${ETHOS_U_PRIV_ENABLED})

# Display status
message(STATUS "CMAKE_CURRENT_SOURCE_DIR: " ${CMAKE_CURRENT_SOURCE_DIR})
message(STATUS "*******************************************************")
message(STATUS "Component               : " ${ETHOS_U_NPU_COMPONENT})
message(STATUS "*******************************************************")
