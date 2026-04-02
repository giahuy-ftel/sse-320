#----------------------------------------------------------------------------
#  SPDX-FileCopyrightText: Copyright 2022, 2024-2025 Arm Limited and/or
#  its affiliates <open-source-office@arm.com>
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
# Display component                                     #
#########################################################
# Create static library for LCD Stubs
set(DISPLAY_MPS4_TARGET hal_display_mps4)
# set(HDLCD_RES_WIDTH 480 CACHE STRING "Frame width - target HDLCD resolution")
# set(HDLCD_RES_HEIGHT 320 CACHE STRING "Frame height - target HDLCD resolution")
# set(HDLCD_BYTES_PER_PIXEL 4 CACHE STRING "Bytes per pixel for HDLCD")

## Include directories 
target_include_directories(app PRIVATE
    include
    )
## Component sources
target_sources(app PRIVATE
    hal_display_mps4.c
    )

get_property(_app_defs TARGET app PROPERTY COMPILE_DEFINITIONS)
if(NOT _app_defs)
    set(_app_defs "")
endif()

set(_display_defs "")
if(DEFINED HDLCD_BYTES_PER_PIXEL AND NOT "${HDLCD_BYTES_PER_PIXEL}" STREQUAL ""
   AND NOT "HDLCD_BYTES_PER_PIXEL=${HDLCD_BYTES_PER_PIXEL}" IN_LIST _app_defs)
    list(APPEND _display_defs "HDLCD_BYTES_PER_PIXEL=${HDLCD_BYTES_PER_PIXEL}")
endif()
if(DEFINED HDLCD_RES_WIDTH AND NOT "${HDLCD_RES_WIDTH}" STREQUAL ""
   AND NOT "HDLCD_RES_WIDTH=${HDLCD_RES_WIDTH}" IN_LIST _app_defs)
    list(APPEND _display_defs "HDLCD_RES_WIDTH=${HDLCD_RES_WIDTH}")
endif()
if(DEFINED HDLCD_RES_HEIGHT AND NOT "${HDLCD_RES_HEIGHT}" STREQUAL ""
   AND NOT "HDLCD_RES_HEIGHT=${HDLCD_RES_HEIGHT}" IN_LIST _app_defs)
    list(APPEND _display_defs "HDLCD_RES_HEIGHT=${HDLCD_RES_HEIGHT}")
endif()

target_compile_definitions(app
    PRIVATE
    ${_display_defs}
    $<$<BOOL:${DISPLAY_TITLE_EN}>:DISPLAY_TITLE_STRING=\"${DISPLAY_TITLE_STRING}\">
    )

# Display status
message(STATUS "CMAKE_CURRENT_SOURCE_DIR:" ${CMAKE_CURRENT_SOURCE_DIR})
message(STATUS "*******************************************************")
message(STATUS "Component:                 " ${DISPLAY_MPS4_TARGET})
message(STATUS "*******************************************************")
