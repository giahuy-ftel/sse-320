#----------------------------------------------------------------------------
#  SPDX-FileCopyrightText: Copyright 2024-2025 Arm Limited and/or its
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
#           MPS4 platform support library               #
#########################################################

# Define target specific base addresses here (before adding the components)
set(UART0_BASE              "0x48203000"    CACHE STRING "UART base address")
set(UART0_BAUDRATE          "115200"        CACHE STRING "UART baudrate")
# set(SYSTEM_CORE_CLOCK       "25000000"      CACHE STRING "System peripheral clock (Hz)")

set(ETHOS_U_IRQN            "16"            CACHE STRING "Ethos-U Interrupt")
set(ETHOS_U_SEC_ENABLED     "1"             CACHE STRING "Ethos-U NPU Security enable")
set(ETHOS_U_PRIV_ENABLED    "1"             CACHE STRING "Ethos-U NPU Privilege enable")

if (ETHOS_U_SEC_ENABLED)
    set(ETHOS_U_BASE_ADDR   "0x50004000"    CACHE STRING "Ethos-U NPU base address")
    if (ETHOS_U_NPU_TIMING_ADAPTER_ENABLED AND TARGET_SUBSYSTEM STREQUAL sse-320)
        set(TA_SRAM_BASE    "0x50006000"    CACHE STRING "Ethos-U NPU SRAM timing adapter")
        set(TA_EXT_BASE     "0x50006800"    CACHE STRING "Ethos-U NPU EXT timing adapter")
    endif()
else ()
    set(ETHOS_U_BASE_ADDR   "0x40004000"    CACHE STRING "Ethos-U NPU base address")
    if (ETHOS_U_NPU_TIMING_ADAPTER_ENABLED AND TARGET_SUBSYSTEM STREQUAL sse-320)
        set(TA_SRAM_BASE    "0x40006000"    CACHE STRING "Ethos-U NPU SRAM timing adapter")
        set(TA_EXT_BASE     "0x40006800"    CACHE STRING "Ethos-U NPU EXT timing adapter")
    endif()
endif ()

## Include directories - private
target_include_directories(app PRIVATE
    include
    include/sse-320
    source
    )

## Platform sources
target_sources(app PRIVATE
    source/hdlcd_drv.c
    source/platform_drivers.c)

if (HDLCD_PIXEL_FORMAT STREQUAL "GRAYSCALE8")
    set(HDLCD_BYTES_PER_PIXEL 1)
    set(HDLCD_COLOUR_FORMAT 1)
    set(HDLCD_VIDEO_COLOR_FORMAT 1)
elseif (HDLCD_PIXEL_FORMAT STREQUAL "RGB888")
    set(HDLCD_BYTES_PER_PIXEL 3)
    set(HDLCD_COLOUR_FORMAT 2)
    set(HDLCD_VIDEO_COLOR_FORMAT 2)
elseif (HDLCD_PIXEL_FORMAT STREQUAL "BGR565")
    set(HDLCD_BYTES_PER_PIXEL 2)
    set(HDLCD_COLOUR_FORMAT 3)
    set(HDLCD_VIDEO_COLOR_FORMAT 3)
elseif (HDLCD_PIXEL_FORMAT STREQUAL "ARGB8888")
    set(HDLCD_BYTES_PER_PIXEL 4)
    set(HDLCD_COLOUR_FORMAT 7)
    set(HDLCD_VIDEO_COLOR_FORMAT 2)
else()
    message(FATAL_ERROR "Unsupported HDLCD_PIXEL_FORMAT='${HDLCD_PIXEL_FORMAT}'")
endif()

set(_have_custom_timing TRUE)
foreach(_timing_var
    HDLCD_TIMING_H_FRONT_PORCH
    HDLCD_TIMING_H_SYNC
    HDLCD_TIMING_H_BACK_PORCH
    HDLCD_TIMING_V_FRONT_PORCH
    HDLCD_TIMING_V_SYNC
    HDLCD_TIMING_V_BACK_PORCH)
    if (("${${_timing_var}}" STREQUAL "") OR ("${${_timing_var}}" STREQUAL "0"))
        set(_have_custom_timing FALSE)
    endif()
endforeach()

if (_have_custom_timing)
    set(HDLCD_USE_CUSTOM_TIMING 1)
elseif ((HDLCD_RES_WIDTH EQUAL 320) AND (HDLCD_RES_HEIGHT EQUAL 240))
    set(HDLCD_USE_CUSTOM_TIMING 0)
    set(HDLCD_TIMING_H_FRONT_PORCH 8)
    set(HDLCD_TIMING_H_SYNC 32)
    set(HDLCD_TIMING_H_BACK_PORCH 40)
    set(HDLCD_TIMING_V_FRONT_PORCH 4)
    set(HDLCD_TIMING_V_SYNC 4)
    set(HDLCD_TIMING_V_BACK_PORCH 8)
elseif ((HDLCD_RES_WIDTH EQUAL 480) AND (HDLCD_RES_HEIGHT EQUAL 320))
    set(HDLCD_USE_CUSTOM_TIMING 1)
    set(HDLCD_TIMING_H_FRONT_PORCH 12)
    set(HDLCD_TIMING_H_SYNC 48)
    set(HDLCD_TIMING_H_BACK_PORCH 60)
    set(HDLCD_TIMING_V_FRONT_PORCH 3)
    set(HDLCD_TIMING_V_SYNC 4)
    set(HDLCD_TIMING_V_BACK_PORCH 8)
elseif ((HDLCD_RES_WIDTH EQUAL 640) AND (HDLCD_RES_HEIGHT EQUAL 480))
    set(HDLCD_USE_CUSTOM_TIMING 0)
    set(HDLCD_TIMING_H_FRONT_PORCH 16)
    set(HDLCD_TIMING_H_SYNC 64)
    set(HDLCD_TIMING_H_BACK_PORCH 80)
    set(HDLCD_TIMING_V_FRONT_PORCH 3)
    set(HDLCD_TIMING_V_SYNC 4)
    set(HDLCD_TIMING_V_BACK_PORCH 13)
elseif ((HDLCD_RES_WIDTH EQUAL 1280) AND (HDLCD_RES_HEIGHT EQUAL 720))
    set(HDLCD_USE_CUSTOM_TIMING 0)
    set(HDLCD_TIMING_H_FRONT_PORCH 64)
    set(HDLCD_TIMING_H_SYNC 128)
    set(HDLCD_TIMING_H_BACK_PORCH 192)
    set(HDLCD_TIMING_V_FRONT_PORCH 3)
    set(HDLCD_TIMING_V_SYNC 5)
    set(HDLCD_TIMING_V_BACK_PORCH 20)
elseif ((HDLCD_RES_WIDTH EQUAL 1920) AND (HDLCD_RES_HEIGHT EQUAL 1080))
    set(HDLCD_USE_CUSTOM_TIMING 0)
    set(HDLCD_TIMING_H_FRONT_PORCH 128)
    set(HDLCD_TIMING_H_SYNC 200)
    set(HDLCD_TIMING_H_BACK_PORCH 328)
    set(HDLCD_TIMING_V_FRONT_PORCH 4)
    set(HDLCD_TIMING_V_SYNC 5)
    set(HDLCD_TIMING_V_BACK_PORCH 36)
else()
    message(FATAL_ERROR
        "Unsupported HDLCD resolution ${HDLCD_RES_WIDTH}x${HDLCD_RES_HEIGHT}. "
        "Set HDLCD_TIMING_* cache variables to use a custom timing profile.")
endif()

## Compile definitions
target_compile_definitions(app PRIVATE
    HDLCD_BYTES_PER_PIXEL=${HDLCD_BYTES_PER_PIXEL}
    HDLCD_RES_WIDTH=${HDLCD_RES_WIDTH}
    HDLCD_RES_HEIGHT=${HDLCD_RES_HEIGHT}
    HDLCD_COLOUR_FORMAT=${HDLCD_COLOUR_FORMAT}
    HDLCD_VIDEO_COLOR_FORMAT=${HDLCD_VIDEO_COLOR_FORMAT}
    HDLCD_USE_CUSTOM_TIMING=${HDLCD_USE_CUSTOM_TIMING}
    HDLCD_TIMING_H_FRONT_PORCH=${HDLCD_TIMING_H_FRONT_PORCH}
    HDLCD_TIMING_H_SYNC=${HDLCD_TIMING_H_SYNC}
    HDLCD_TIMING_H_BACK_PORCH=${HDLCD_TIMING_H_BACK_PORCH}
    HDLCD_TIMING_V_FRONT_PORCH=${HDLCD_TIMING_V_FRONT_PORCH}
    HDLCD_TIMING_V_SYNC=${HDLCD_TIMING_V_SYNC}
    HDLCD_TIMING_V_BACK_PORCH=${HDLCD_TIMING_V_BACK_PORCH})


# Set the CPU profiling definition
# if (CPU_PROFILE_ENABLED)
#     target_compile_definitions(${PLATFORM_DRIVERS_TARGET} PUBLIC CPU_PROFILE_ENABLED)
# endif()



# 3. Display status:
message(STATUS "CMAKE_CURRENT_SOURCE_DIR: " ${CMAKE_CURRENT_SOURCE_DIR})
message(STATUS "*******************************************************")
message(STATUS "Library                 : " ${PLATFORM_DRIVERS_TARGET})
message(STATUS "CMAKE_SYSTEM_PROCESSOR  : " ${CMAKE_SYSTEM_PROCESSOR})
message(STATUS "*******************************************************")
