/*
 * SPDX-FileCopyrightText: Copyright 2025 Arm Limited and/or
 * its affiliates <open-source-office@arm.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#include "hal_display.h"
#include "font_9x15_h.h"

#include "platform_drivers.h"
#include "video_drv.h"

#include <inttypes.h>
#include <string.h>
#include <assert.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(hal_display_mps4, LOG_LEVEL_DBG);

#if !defined(UNUSED)
#define UNUSED(X) (void)X      /* To avoid gcc/g++ warnings */
#endif /* UNUSED */

#if !defined(__arm__)
#error "This file writes to a fixed address (compile-time determined) meant for MCU targets."
#endif /* !defined(__arm__) */

#if !defined(HDLCD_BYTES_PER_PIXEL) | \
    !defined(HDLCD_RES_WIDTH) | \
    !defined(HDLCD_RES_HEIGHT)
#error "Pixel width, height and width should be defined."
#endif /* required definition check. */

#if (HDLCD_BYTES_PER_PIXEL == 4) || (HDLCD_BYTES_PER_PIXEL == 3) || (HDLCD_BYTES_PER_PIXEL == 2) || (HDLCD_BYTES_PER_PIXEL == 1)
struct pixel_value {
#if HDLCD_BYTES_PER_PIXEL == 2
    uint16_t rgb565;
#elif HDLCD_BYTES_PER_PIXEL == 1
    uint8_t gray;
#else
    uint8_t red;
    uint8_t green;
    uint8_t blue;
#if HDLCD_BYTES_PER_PIXEL == 4
    uint8_t alpha;
#endif
#endif
} __attribute__((packed));
#else
#error "Only GRAYSCALE8, RGB565, RGB24 and RGB32 are supported."
#endif

#define FRAME_RATE 15U

/**
* Text and background colour
*/
#define BG_COLOUR  0    /* Background colour */
#define TXT_COLOUR 1    /* Text colour */

static volatile struct pixel_value s_colour[] = {
    {
#if HDLCD_BYTES_PER_PIXEL == 2
        .rgb565 = 0x0000
#elif HDLCD_BYTES_PER_PIXEL == 1
        .gray = 0x00
#else
        .red = 0,
        .green = 0,
        .blue = 0,
#if HDLCD_BYTES_PER_PIXEL == 4
        .alpha = 0
#endif
#endif
    },
    {
#if HDLCD_BYTES_PER_PIXEL == 2
        .rgb565 = 0xFFFF
#elif HDLCD_BYTES_PER_PIXEL == 1
        .gray = 0xFF
#else
        .red = 0xff,
        .green = 0xff,
        .blue = 0xff,
#if HDLCD_BYTES_PER_PIXEL == 4
        .alpha = 0
#endif
#endif
    },
};

static hal_display_dev dev = {
    .name = "MPS4 HDLCD",
    .hor_res = 0,
    .ver_res = 0,
    .bytes_per_pixel = 0,
    .colour_format = HAL_DISPLAY_COLOUR_FORMAT_INVALID,
    .initialized = false,
};

static hal_display_dev* get_display_device(void)
{
    return &dev;
}

static uint8_t* get_framebuffer_base(void)
{
    return (uint8_t*)platform_get_hdlcd_framebuffer_base();
}

static int show_title(void)
{
    int ret = 0;
#if defined(DISPLAY_TITLE_STRING)
    const char *title = DISPLAY_TITLE_STRING;
    if (get_display_device()->initialized) {
        hal_display_set_text_color(0xFFFF);
        ret = hal_display_show_text(title, strlen(title), 10, 0, false);
    }
#endif /* DISPLAY_TITLE_STRING */
    return ret;
}

int hal_display_init(hal_display_event_t cb)
{
    get_display_device()->initialized = true;
    const hal_display_clr_format fmt = (hal_display_clr_format)HDLCD_COLOUR_FORMAT;
    hal_display_configure(HDLCD_RES_WIDTH, HDLCD_RES_HEIGHT, fmt, cb);
    return show_title();
}

int hal_display_configure(uint32_t width, uint32_t height, hal_display_clr_format format, hal_display_event_t cb)
{
    hal_display_dev* dev = get_display_device();
    if (!dev->initialized) {
        return -1;
    }

    if (VideoDrv_Initialize(cb) != VIDEO_DRV_OK) {
        LOG_ERR("VideoDrv_Initialize failed");
        return -1;
    }
    LOG_INF("VideoDrv_Initialize ok");
    
    if (VideoDrv_Configure(VIDEO_DRV_IN0,
                           width,
                           height,
                           HDLCD_VIDEO_COLOR_FORMAT,
                           FRAME_RATE) != VIDEO_DRV_OK) {
        LOG_ERR("VideoDrv_Configure failed");
        return -1;
    }
    LOG_INF("VideoDrv_Configure ok");

    int display_frame_size = platform_get_hdlcd_frame_size();
    void* s_display_frame = (void*)platform_get_hdlcd_framebuffer_base();
    if (VideoDrv_SetBuf(VIDEO_DRV_IN0, s_display_frame, display_frame_size) != VIDEO_DRV_OK) {
        LOG_ERR("VideoDrv_SetBuf failed");
        return -1;
    }
    LOG_INF("VideoDrv_SetBuf ok");

    if (VideoDrv_StreamStart(VIDEO_DRV_IN0, VIDEO_DRV_MODE_CONTINUOS) != VIDEO_DRV_OK) {
        LOG_ERR("VideoDrv_StreamStart failed");
        return -1;
    }
    LOG_INF("VideoDrv_StreamStart ok");

    dev->hor_res = width;
    dev->ver_res = height;

    char fmt_str[16];
    memset(fmt_str, 0, sizeof(fmt_str));

    switch (format) {
    case HAL_DISPLAY_COLOUR_FORMAT_GRAYSCALE8:
        strncpy(fmt_str, "GRAYSCALE8", sizeof(fmt_str) - 1);
        dev->bytes_per_pixel = 1;
        break;
    case HAL_DISPLAY_COLOUR_FORMAT_BGR565:
        strncpy(fmt_str, "BGR565", sizeof(fmt_str) - 1);
        dev->bytes_per_pixel = 2;
        break;
    case HAL_DISPLAY_COLOUR_FORMAT_RGB888:
        strncpy(fmt_str, "RGB888", sizeof(fmt_str) - 1);
        dev->bytes_per_pixel = 3;
        break;
    case HAL_DISPLAY_COLOUR_FORMAT_ARGB8888:
        strncpy(fmt_str, "ARGB8888", sizeof(fmt_str) - 1);
        dev->bytes_per_pixel = 4;
        break;
    default:
        LOG_ERR("Unsupported colour format");
        return -3;
    }

    dev->colour_format = format;
    dev->initialized = true;

    LOG_INF("Device %s configured", dev->name);
    LOG_INF("Resolution:    %" PRIu32 " x %" PRIu32 "", dev->hor_res, dev->ver_res);
    LOG_INF("Colour format: %s", fmt_str);
    return 0;
}
uint32_t hal_display_get_frame_size(void)
{    
    hal_display_dev* dev = get_display_device();
    if (!dev->initialized) {
        return -1;
    }
    return dev->hor_res * dev->ver_res * dev->bytes_per_pixel;
}

uint32_t hal_display_get_width(void)
{
    hal_display_dev* dev = get_display_device();
    if (dev->initialized) {
        return dev->hor_res;
    }
    return 0;
}

uint32_t hal_display_get_height(void)
{
    hal_display_dev* dev = get_display_device();
    if (dev->initialized) {
        return dev->ver_res;
    }
    return 0;
}

int hal_display_show_image(const uint8_t* data, const uint32_t width,
    const uint32_t height, const uint32_t channels,
    const uint32_t pos_x, const uint32_t pos_y,
    const uint32_t downsample_factor)
{
    LOG_DBG("image display: (x, y, w, h) = "
        "(%" PRIu32 ", %" PRIu32 ", %" PRIu32 ", %" PRIu32 ")",
        pos_x, pos_y, width, height);
    LOG_DBG("image display: channels = %" PRIu32 ", downsample factor = %" PRIu32 "",
        channels, downsample_factor);

    const uint32_t line_stride = HDLCD_RES_WIDTH * HDLCD_BYTES_PER_PIXEL;
    uint8_t* dst = get_framebuffer_base();
    uint8_t* src = (uint8_t*)data;

    if (dst == NULL) {
        LOG_ERR("HDLCD framebuffer base is not set");
        return -1;
    }

    if (channels <= HDLCD_BYTES_PER_PIXEL) {
        for (uint32_t j = 0; j < height/downsample_factor; ++j) {
            uint8_t* dst_row = dst + ((j + pos_y) * line_stride);
            uint8_t* src_row = src + (j * width * channels * downsample_factor);
            for (uint32_t i = 0; i < width/downsample_factor; ++i) {
                memcpy(dst_row + ((pos_x + i) * HDLCD_BYTES_PER_PIXEL),
                   src_row + (i * channels * downsample_factor),
                   channels);
            }
        }
    } else {
        LOG_ERR("Unsupported number of channels %" PRIu32 "", channels);
        return -1;
    }
    return 0;
}

/**
 * @brief       Gets the pixel values (RGB) from RGB16 value
 * @param[in]   color   16-bit value representing RGB656
 * @return      colour expressed as `struct pixel_value`.
 */
static struct pixel_value get_color_from_rgb565(unsigned short color)
{
#if HDLCD_BYTES_PER_PIXEL != 2
    const uint8_t red = ((color >> 11) & 0x1F) << 3;
    const uint8_t green = ((color >> 5) & 0x3F) << 2;
    const uint8_t blue = ((color >> 0) & 0x1F) << 3;
#endif

    struct pixel_value tmp = {
#if HDLCD_BYTES_PER_PIXEL == 2
        .rgb565 = color
#elif HDLCD_BYTES_PER_PIXEL == 1
        .gray = (uint8_t)(((uint16_t)red * 30U + (uint16_t)green * 59U + (uint16_t)blue * 11U) / 100U)
#else
        .red = red,
        .green = green,
        .blue = blue,
#if HDLCD_BYTES_PER_PIXEL == 4
        .alpha = 0
#endif
#endif
    };
    return tmp;
}

/**
 * @brief     Draws a character to framebuffer.
 * @param[in] x     Horizontal position to draw from.
 * @param[in] y     Vertical position to draw from.
 * @param[in] cw    Character width (depends on the font).
 * @param[in] ch    Character width (depends on the font).
 * @param[in] c     Character to be drawn.
 */
static void draw_char(
        unsigned int x, unsigned int y,
        unsigned int cw, unsigned int ch,
        unsigned char *c)
{
    unsigned int i, j, k, pixs;

    /* Health check: out of bounds? */
    if ((x + cw) > HDLCD_RES_WIDTH || (y + ch) > HDLCD_RES_HEIGHT) {
        return;
    }

    uint8_t* dst = get_framebuffer_base();
    if (dst == NULL) {
        return;
    }

    dst +=
        (y * HDLCD_RES_WIDTH * HDLCD_BYTES_PER_PIXEL) +
        (x * HDLCD_BYTES_PER_PIXEL);
    struct pixel_value* dst_pixel = (struct pixel_value*)dst;

    k  = (cw + 7)/8;

    if (k == 1) {
        for (j = 0; j < ch; ++j) {
            pixs = *(unsigned char  *)c;
            c += 1;
            for (i = 0; i < cw; ++i) {
                 dst_pixel[i] = s_colour[(pixs >> i) & 1];
            }
            dst_pixel += HDLCD_RES_WIDTH;
        }
    }
    else if (k == 2) {
        for (j = 0; j < ch; ++j) {
            pixs = *(unsigned short *)c;
            c += 2;
            for (i = 0; i < cw; ++i) {
                dst_pixel[i] = s_colour[(pixs >> i) & 1];
            }
            dst_pixel += HDLCD_RES_WIDTH;
        }
    }
}

/**
 * @brief     Renders a character on framebuffer.
 * @param[in] ln    Line number (depends on the font).
 * @param[in] col   Horizontal position to draw from.
 * @param[in] fi    Font index to use.
 * @param[in] c     Character to be drawn.
 */
static void render_char(
        unsigned int ln, unsigned int col,
        unsigned char fi, unsigned char c)
{
    c -= 32;
    switch (fi) {
    case 0: /* Font 9 x 15. */
        draw_char(col * 9, ln * 15, 9, 15, (unsigned char *)&Font_9x15_h[c * 15]);
        break;
    }
}

int hal_display_show_text(const char* str, const size_t str_sz,
    const uint32_t pos_x, const uint32_t pos_y,
    const bool allow_multiple_lines)
{
    hal_display_dev* dev = get_display_device();
    assert(dev->initialized);

    /* We use a font 0 which is 9x15. */
    const uint32_t x_span =  9; /* Each character is this  9 pixels "wide". */
    const uint32_t y_span = 15; /* Each character is this 15 pixels "high". */

    if (str_sz == 0) {
        return 1;
    }

    /* If not within the LCD bounds, return error. */
    if (pos_x + x_span > dev->hor_res || pos_y + y_span > dev->ver_res) {
        return 1;
    } else {
        const unsigned char font_idx = 0; /* We are using the custom font = 0 */

        const uint32_t col = pos_x/x_span;
        const uint32_t max_cols = dev->hor_res/x_span - 1;
        const uint32_t max_lines = dev->ver_res/y_span - 1;

        uint32_t i = 0;
        uint32_t current_line = pos_y/y_span;
        uint32_t current_col = col;

        /* Display the string on the LCD. */
        for (i = 0; i < str_sz; ++i) {

            if (allow_multiple_lines) {

                /* If the next character won't fit. */
                if (current_col > max_cols) {
                    current_col = col;

                    /* If the next line won't fit. */
                    if (++current_line  > max_lines) {
                        return 1;
                    }
                }
            }

            render_char(current_line, current_col++, font_idx, str[i]);
        }
    }
    return 0;
}

int hal_display_show_box(const uint32_t pos_x, const uint32_t pos_y,
    const uint32_t width, const uint32_t height, const uint16_t color,
    const uint32_t line_width, const bool is_fill)
{
    hal_display_dev* dev = get_display_device();
    assert(dev->initialized);

    if ((width == 0U) || (height == 0U)) {
        return 0;
    }

    /* If origin is outside LCD bounds, return error. */
    if ((pos_x >= dev->hor_res) || (pos_y >= dev->ver_res)) {
        return 1;
    }

    const uint32_t draw_w = ((pos_x + width) > dev->hor_res) ? (dev->hor_res - pos_x) : width;
    const uint32_t draw_h = ((pos_y + height) > dev->ver_res) ? (dev->ver_res - pos_y) : height;
    struct pixel_value fill = get_color_from_rgb565(color);

    struct pixel_value *fb = (struct pixel_value *)get_framebuffer_base();
    if (fb == NULL) {
        LOG_ERR("HDLCD framebuffer base is not set");
        return -1;
    }

    if (is_fill) {
        for (uint32_t y = 0; y < draw_h; ++y) {
            struct pixel_value *row = fb + ((pos_y + y) * dev->hor_res) + pos_x;
            for (uint32_t x = 0; x < draw_w; ++x) {
                row[x] = fill;
            }
        }
        return 0;
    }

    uint32_t lw = line_width;
    if (lw == 0U) {
        lw = 1U;
    }

    if ((lw * 2U >= draw_w) || (lw * 2U >= draw_h)) {
        for (uint32_t y = 0; y < draw_h; ++y) {
            struct pixel_value *row = fb + ((pos_y + y) * dev->hor_res) + pos_x;
            for (uint32_t x = 0; x < draw_w; ++x) {
                row[x] = fill;
            }
        }
        return 0;
    }

    for (uint32_t y = 0; y < lw; ++y) {
        struct pixel_value *top = fb + ((pos_y + y) * dev->hor_res) + pos_x;
        struct pixel_value *bot = fb + ((pos_y + (draw_h - 1U - y)) * dev->hor_res) + pos_x;
        for (uint32_t x = 0; x < draw_w; ++x) {
            top[x] = fill;
            bot[x] = fill;
        }
    }

    for (uint32_t y = lw; y < (draw_h - lw); ++y) {
        struct pixel_value *row = fb + ((pos_y + y) * dev->hor_res) + pos_x;
        for (uint32_t x = 0; x < lw; ++x) {
            row[x] = fill;
        }
        for (uint32_t x = (draw_w - lw); x < draw_w; ++x) {
            row[x] = fill;
        }
    }

    return 0;
}

int hal_display_clear(const uint16_t color)
{
    struct pixel_value c = get_color_from_rgb565(color);
    s_colour[BG_COLOUR] = c;

    struct pixel_value * dst = (struct pixel_value *)get_framebuffer_base();
    if (dst == NULL) {
        LOG_ERR("HDLCD framebuffer base is not set");
        return -1;
    }
    for (uint32_t j = 0; j < HDLCD_RES_WIDTH * HDLCD_RES_HEIGHT; ++j) {
        *dst++ = c;
    }

    return show_title();
}

int hal_display_set_text_color(const uint16_t color)
{
    assert(get_display_device()->initialized);
    s_colour[TXT_COLOUR] = get_color_from_rgb565(color);
    return 0;
}
