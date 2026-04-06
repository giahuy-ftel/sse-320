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
#include <zephyr/sys/atomic.h>

// #include "system_event.h"

/**
 * ################################################################
 *                          THREAD
 * ################################################################
 */
LOG_MODULE_REGISTER(task_video);

ZBUS_SUBSCRIBER_DEFINE(task_video_sub, 4);

// This channel will push a signel
ZBUS_CHAN_DEFINE(video_chan,
                 sys_msg_type_t,
                 NULL,                          // validator
                 NULL,                          // user_data
                 ZBUS_OBSERVERS(task_ai_sub, task_video_sub),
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
static atomic_t g_waiting_ai_done = ATOMIC_INIT(0);


/**
 * ################################################################
 *                          IMPLEMENTATIONS
 * ################################################################
 */

static void handle_video_events(uint32_t event)
{
    if (atomic_get(&g_waiting_ai_done) != 0) {
        return;
    }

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
        atomic_set(&g_waiting_ai_done, 1);

        if (VideoDrv_StreamStop(VIDEO_DRV_IN0) != VIDEO_DRV_OK) {
            LOG_WRN("Video stream stop failed after first frame");
        } else {
            LOG_INF("Published frame to AI task, waiting AI result");
        }
    }
}

static void task_video_entry(void *arg1, void *arg2, void *arg3)
{
    ARG_UNUSED(arg1);
    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);

    LOG_INF("Task video entry");

    hal_display_init(on_video_cb);

    const struct zbus_channel *chan;
    while (1) {
        if (!zbus_sub_wait(&task_video_sub, &chan, K_FOREVER)) {
            if (chan == &video_chan) {
                sys_msg_type_t msg;
                zbus_chan_read(&video_chan, &msg, K_NO_WAIT);
                if (msg == SYS_MSG_AI_RESULT && atomic_get(&g_waiting_ai_done) != 0) {
                    atomic_set(&g_waiting_ai_done, 0);
                    if (VideoDrv_StreamStart(VIDEO_DRV_IN0, VIDEO_DRV_MODE_CONTINUOS) != VIDEO_DRV_OK) {
                        LOG_WRN("Video stream restart failed after AI result");
                    } else {
                        LOG_INF("AI result received, resume video stream");
                    }
                }
            }
        }
    }
}

static void on_video_cb(uint32_t channel, uint32_t event)
{
    ARG_UNUSED(channel);
    handle_video_events(event);
    return;
}
