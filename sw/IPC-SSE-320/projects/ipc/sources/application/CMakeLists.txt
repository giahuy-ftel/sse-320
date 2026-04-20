set(APPLICATION_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/main.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/task_ai.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/task_video.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ai_preprocess.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ai_pipeline.cpp
)

target_sources(app PRIVATE ${APPLICATION_SOURCES})

target_include_directories(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
