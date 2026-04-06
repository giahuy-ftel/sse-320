set(TARGET_SUBSYSTEM sse-320)


# Although the device is capable of better resolutions,
# we currently stick to a conservative default that is known to work.
set(HDLCD_RES_WIDTH 224 CACHE STRING "HDLCD output width in pixels")
set(HDLCD_RES_HEIGHT 224 CACHE STRING "HDLCD output height in pixels")
set(HDLCD_PIXEL_FORMAT "BGR565" CACHE STRING "HDLCD/VSI pixel format: GRAYSCALE8, BGR565, RGB888, or ARGB8888")
set_property(CACHE HDLCD_PIXEL_FORMAT PROPERTY STRINGS GRAYSCALE8 BGR565 RGB888 ARGB8888)

# Optional custom HDLCD timing values. Leave empty to use built-in presets.
set(HDLCD_TIMING_H_FRONT_PORCH "100" CACHE STRING "HDLCD horizontal front porch")
set(HDLCD_TIMING_H_SYNC "5" CACHE STRING "HDLCD horizontal sync width")
set(HDLCD_TIMING_H_BACK_PORCH "100" CACHE STRING "HDLCD horizontal back porch")
set(HDLCD_TIMING_V_FRONT_PORCH "100" CACHE STRING "HDLCD vertical front porch")
set(HDLCD_TIMING_V_SYNC "5" CACHE STRING "HDLCD vertical sync width")
set(HDLCD_TIMING_V_BACK_PORCH "100" CACHE STRING "HDLCD vertical back porch")

# Dedicated fast-memory buffer size in bytes for Ethos-U spilling.
# This must be large enough for the Vela-compiled model's fast-memory region.
set(ETHOS_U_NPU_CACHE_SIZE 1600000 CACHE STRING "Ethos-U dedicated fast-memory buffer size in bytes")
set(NPU_CLK_HZ 400000000ULL)
add_compile_definitions(NPU_CLK_HZ=${NPU_CLK_HZ})

add_subdirectory(platform/mps4)
add_subdirectory(module)

add_subdirectory(application)

add_subdirectory(events)

add_subdirectory(vsi-interface)

add_subdirectory(driver/mali-c55)
add_subdirectory(inference-process)
