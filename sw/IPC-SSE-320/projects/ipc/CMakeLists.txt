# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

# Match ExecuTorch Zephyr sample behavior: avoid install/export checks for
# Zephyr-provided targets when building as an app.
set(CMAKE_SKIP_INSTALL_RULES
    ON
    CACHE BOOL "" FORCE
)

set(DTC_OVERLAY_FILE
    ${CMAKE_CURRENT_SOURCE_DIR}/boards/overlays/mps4_corstone320_sram_16mb.overlay)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(ipc)

zephyr_linker_sources_ifdef(CONFIG_SOC_SERIES_MPS4 SECTIONS linker.ld)

add_subdirectory(sources)


option(ET_LOG_DUMP_OUTPUT_ENABLE "Enable output dump logs" OFF)

if(ET_LOG_DUMP_OUTPUT_ENABLE)
  add_compile_definitions(ET_LOG_DUMP_OUTPUT)
endif()


# ExecuTorch: optional model embedding flow aligned with:
# modules/lib/executorch/zephyr/samples/hello-executorch/CMakeLists.txt
set(ET_PTE_FILE_PATH
    "./sources/models/mobilenet/mv2_arm_delegate_ethos-u85-2048.pte"
    CACHE FILEPATH "Path to ExecuTorch .pte/.bpte model to embed as model_pte.h"
)
set(ET_PTE_SECTION
    "network_model_sec"
    CACHE STRING "Section attribute used for generated model data"
)

if(ET_PTE_FILE_PATH)
  if(NOT IS_ABSOLUTE "${ET_PTE_FILE_PATH}")
    get_filename_component(
      ET_PTE_FILE_PATH "${ET_PTE_FILE_PATH}" ABSOLUTE BASE_DIR
      "${CMAKE_CURRENT_SOURCE_DIR}"
    )
  endif()

  if(NOT EXISTS "${ET_PTE_FILE_PATH}")
    message(
      FATAL_ERROR
        "Could not find ExecuTorch model at ET_PTE_FILE_PATH: ${ET_PTE_FILE_PATH}"
    )
  endif()

  if(NOT DEFINED EXECUTORCH_DIR)
    if(DEFINED ZEPHYR_EXECUTORCH_MODULE_DIR)
      set(EXECUTORCH_DIR ${ZEPHYR_EXECUTORCH_MODULE_DIR})
      message(STATUS "Using Zephyr module discovery: EXECUTORCH_DIR=${EXECUTORCH_DIR}")
    else()
      message(
        FATAL_ERROR
          "ExecuTorch module not found. Set EXECUTORCH_DIR or ensure Zephyr module discovery defines ZEPHYR_EXECUTORCH_MODULE_DIR."
      )
    endif()
  endif()

  find_package(
    Python3
    COMPONENTS Interpreter
    REQUIRED
  )

  set(_model_pte_header ${CMAKE_CURRENT_BINARY_DIR}/model_pte.h)
  set(_et_pte_to_header_script
      ${EXECUTORCH_DIR}/examples/arm/executor_runner/pte_to_header.py
  )
  add_custom_command(
    OUTPUT ${_model_pte_header}
    COMMAND
      ${Python3_EXECUTABLE}
      ${_et_pte_to_header_script} --pte
      ${ET_PTE_FILE_PATH} --outdir ${CMAKE_CURRENT_BINARY_DIR} --section
      ${ET_PTE_SECTION}
    DEPENDS ${ET_PTE_FILE_PATH}
            ${_et_pte_to_header_script}
    COMMENT "Converting ${ET_PTE_FILE_PATH} to model_pte.h"
  )
  add_custom_target(gen_model_header DEPENDS ${_model_pte_header})
  add_dependencies(app gen_model_header)
  target_include_directories(app PRIVATE ${CMAKE_CURRENT_BINARY_DIR})

  message(STATUS "ExecuTorch model embedding enabled with: ${ET_PTE_FILE_PATH}")
else()
  message(STATUS "ET_PTE_FILE_PATH not set; skipping ExecuTorch model_pte.h generation")
endif()
