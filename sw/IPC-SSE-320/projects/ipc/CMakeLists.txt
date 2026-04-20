# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

# Match ExecuTorch Zephyr sample behavior: avoid install/export checks for
# Zephyr-provided targets when building as an app.
set(CMAKE_SKIP_INSTALL_RULES
    ON
    CACHE BOOL "" FORCE
)

# Default board for this app when `west build` is invoked without `-b`.
# CLI/environment board settings still take precedence.
if(NOT BOARD)
  set(BOARD mps4/corstone320/fvp CACHE STRING "Default board for IPC app")
endif()

set(DTC_OVERLAY_FILE
    ${CMAKE_CURRENT_SOURCE_DIR}/boards/overlays/mps4_corstone320_sram_16mb.overlay)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(ipc)

zephyr_linker_sources_ifdef(CONFIG_SOC_SERIES_MPS4 SECTIONS linker.ld)

# User-facing display/NPU configuration knobs.
# Module/platform CMake files consume these cache variables.
# Keep these here so `west build ... -- -D...` stays discoverable from app root.
set(HDLCD_RES_WIDTH 640 CACHE STRING "HDLCD output width in pixels")
set(HDLCD_RES_HEIGHT 640 CACHE STRING "HDLCD output height in pixels")
set(HDLCD_PIXEL_FORMAT "BGR565" CACHE STRING "HDLCD/VSI pixel format: GRAYSCALE8, BGR565, RGB888, or ARGB8888")
set_property(CACHE HDLCD_PIXEL_FORMAT PROPERTY STRINGS GRAYSCALE8 BGR565 RGB888 ARGB8888)
set(HDLCD_TIMING_H_FRONT_PORCH "16" CACHE STRING "HDLCD horizontal front porch")
set(HDLCD_TIMING_H_SYNC "64" CACHE STRING "HDLCD horizontal sync width")
set(HDLCD_TIMING_H_BACK_PORCH "80" CACHE STRING "HDLCD horizontal back porch")
set(HDLCD_TIMING_V_FRONT_PORCH "3" CACHE STRING "HDLCD vertical front porch")
set(HDLCD_TIMING_V_SYNC "4" CACHE STRING "HDLCD vertical sync width")
set(HDLCD_TIMING_V_BACK_PORCH "13" CACHE STRING "HDLCD vertical back porch")
set(ETHOS_U_NPU_CACHE_SIZE 1600000 CACHE STRING "Ethos-U dedicated fast-memory buffer size in bytes")
set(NPU_CLK_HZ 400000000ULL CACHE STRING "NPU clock frequency in Hz")


option(ET_LOG_DUMP_OUTPUT_ENABLE "Enable output dump logs" OFF)

if(ET_LOG_DUMP_OUTPUT_ENABLE)
  add_compile_definitions(ET_LOG_DUMP_OUTPUT)
endif()

# ExecuTorch: optional model embedding flow aligned with:
# modules/lib/executorch/zephyr/samples/hello-executorch/CMakeLists.txt
set(ET_PTE_FILE_PATH
    "./sources/models/yolo26/yolo26_ethosu_u85_2048.pte"
    CACHE FILEPATH "Path to ExecuTorch .pte/.bpte model to embed as model_pte.h"
)
set(ET_PTE_SECTION
    "network_model_sec"
    CACHE STRING "Section attribute used for generated model data"
)

# YOLO postprocess tuning defaults (can still be overridden via `west build -- -D...`).
set(ET_YOLO_SCORE_THRESHOLD
    "0.10"
    CACHE STRING "YOLO confidence threshold used in postprocess"
)
set(ET_YOLO_NMS_IOU_THRESHOLD
    "0.70"
    CACHE STRING "YOLO NMS IoU threshold used in postprocess"
)
set(ET_INPUT_FLOAT_NORMALIZE_01
    "1"
    CACHE STRING "Float input preprocessing: scale RGB from [0..255] to [0..1]"
)
set(ET_INPUT_FLOAT_IMAGENET_NORM
    "0"
    CACHE STRING "Float input preprocessing: apply ImageNet mean/std normalization"
)
set(ET_YOLO_RAW_HEAD_BOX_FORMAT
    "1"
    CACHE STRING "YOLO raw head box format: 0=xywh, 1=ltrb"
)
set(ET_YOLO_DEBUG_VERBOSE
    "0"
    CACHE STRING "YOLO postprocess verbose tensor logging (0=off, 1=on)"
)
add_compile_definitions(
  ET_YOLO_SCORE_THRESHOLD=${ET_YOLO_SCORE_THRESHOLD}
  ET_YOLO_NMS_IOU_THRESHOLD=${ET_YOLO_NMS_IOU_THRESHOLD}
  ET_INPUT_FLOAT_NORMALIZE_01=${ET_INPUT_FLOAT_NORMALIZE_01}
  ET_INPUT_FLOAT_IMAGENET_NORM=${ET_INPUT_FLOAT_IMAGENET_NORM}
  ET_YOLO_RAW_HEAD_BOX_FORMAT=${ET_YOLO_RAW_HEAD_BOX_FORMAT}
  ET_YOLO_DEBUG_VERBOSE=${ET_YOLO_DEBUG_VERBOSE}
)

include(${CMAKE_CURRENT_SOURCE_DIR}/sources/cmake/executorch_model.cmake)
ipc_configure_executorch_model()

add_subdirectory(sources)
