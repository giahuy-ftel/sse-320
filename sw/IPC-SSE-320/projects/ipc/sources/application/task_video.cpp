#include "task_video.h"
#include "task_ai.h"
#include "app.h"

#include "hal_display.h"
#include "video_drv.h"

#include <cmsis_core.h>
#include <zephyr/kernel.h>
#include <zephyr/zbus/zbus.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/printk.h>

// #include "system_event.h"

/**
 * ################################################################
 *                          THREAD
 * ################################################################
 */
LOG_MODULE_REGISTER(task_video);

// This channel will push a signel
ZBUS_CHAN_DEFINE(video_chan,
                 sys_msg_type_t,
                 NULL,                          // validator
                 NULL,                          // user_data
                 ZBUS_OBSERVERS(task_ai_sub),
                 ZBUS_MSG_INIT()
                );

#define TASK_VIDEO_STACK_SIZE 4096
#define TASK_VIDEO_PRIORITY 5
#define TASK_VIDEO_EVENTS_MASK (VIDEO_DRV_EVENT_FRAME | VIDEO_DRV_EVENT_OVERFLOW | VIDEO_DRV_EVENT_UNDERFLOW | VIDEO_DRV_EVENT_EOS)

static void task_video_entry(void *arg1, void *arg2, void *arg3);

K_THREAD_DEFINE(task_video_tid,            /* thread name/id */
                TASK_VIDEO_STACK_SIZE,     /* stack size */
                task_video_entry,          /* entry */
                NULL, NULL, NULL,
                TASK_VIDEO_PRIORITY,       /* priority */
                0,                      /* options */
                0);                     /* start delay */


static void handle_video_events(uint32_t event);
static void on_video_cb(uint32_t channel, uint32_t event);


/**
 * ################################################################
 *                          IMPLEMENTATIONS
 * ################################################################
 */

static void handle_video_events(uint32_t event)
{
    sys_msg_type_t msg_type;

    if ((event & VIDEO_DRV_EVENT_OVERFLOW) != 0U) {
        LOG_DBG("Video overflow");
    }
    if ((event & VIDEO_DRV_EVENT_UNDERFLOW) != 0U) {
        LOG_DBG("Video underflow");
    }
    if ((event & VIDEO_DRV_EVENT_EOS) != 0U) {
        LOG_DBG("Video end of stream");
    }

    if ((event & VIDEO_DRV_EVENT_FRAME) != 0U) {
        msg_type = SYS_MSG_VIDEO_FRAME;
        zbus_chan_pub(&video_chan, &msg_type, K_FOREVER);
        // task_ai_trigger_inference();
    }
}

static void task_video_entry(void *arg1, void *arg2, void *arg3)
{
    ARG_UNUSED(arg1);
    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);

    LOG_INF("Task video entry");

    hal_display_init(on_video_cb);

    while (1) {
        k_sleep(K_FOREVER);
    }
}

static void on_video_cb(uint32_t channel, uint32_t event)
{
    ARG_UNUSED(channel);
    handle_video_events(event);
    return;
}
