function(ipc_configure_executorch_model)
  if(NOT ET_PTE_FILE_PATH)
    message(STATUS "ET_PTE_FILE_PATH not set; skipping ExecuTorch model_pte.h generation")
    return()
  endif()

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
endfunction()
