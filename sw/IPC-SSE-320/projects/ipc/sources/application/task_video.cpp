#include "task_video.h"
#include "task_ai.h"

#include "hal_display.h"
#include "video_drv.h"

#include <cmsis_core.h>
#include <zephyr/kernel.h>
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
K_SEM_DEFINE(g_video_ai_result_sem, 0, 1);

#define TASK_VIDEO_STACK_SIZE 4096
#define TASK_VIDEO_PRIORITY 5
#define TASK_VIDEO_EVENTS_MASK (VIDEO_DRV_EVENT_FRAME | VIDEO_DRV_EVENT_OVERFLOW | VIDEO_DRV_EVENT_UNDERFLOW | VIDEO_DRV_EVENT_EOS)
// Keep AI overlay visible before live video overwrites the display again.
#if !defined(TASK_VIDEO_RESUME_DELAY_MS)
#define TASK_VIDEO_RESUME_DELAY_MS 500000
#endif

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
static atomic_t g_ai_infer_requested = ATOMIC_INIT(0);
static atomic_t g_video_ready = ATOMIC_INIT(0);
static atomic_t g_ai_run_pending = ATOMIC_INIT(0);

static void handle_ai_result(void);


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

    if ((event & VIDEO_DRV_EVENT_OVERFLOW) != 0U) {
        LOG_DBG("Video overflow");
    }
    if ((event & VIDEO_DRV_EVENT_UNDERFLOW) != 0U) {
        LOG_DBG("Video underflow");
    }
    if ((event & VIDEO_DRV_EVENT_EOS) != 0U) {
        LOG_DBG("Video end of stream");
    }

    if ((event & VIDEO_DRV_EVENT_FRAME) != 0U &&
        atomic_get(&g_ai_infer_requested) != 0) {
        atomic_set(&g_ai_infer_requested, 0);
        atomic_set(&g_waiting_ai_done, 1);
        (void)task_ai_notify_frame_ready();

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
    atomic_set(&g_video_ready, 1);
    atomic_set(&g_ai_infer_requested, 1);
    LOG_INF("Auto AI inference enabled");

    while (1) {
        (void)k_sem_take(&g_video_ai_result_sem, K_FOREVER);
        handle_ai_result();
    }
}

static void on_video_cb(uint32_t channel, uint32_t event)
{
    ARG_UNUSED(channel);
    handle_video_events(event);
    return;
}

static void handle_ai_result(void)
{
    if (atomic_get(&g_waiting_ai_done) == 0) {
        return;
    }

    if (atomic_cas(&g_ai_run_pending, 1, 0)) {
        (void)task_ai_notify_frame_ready();
        LOG_INF("AI result received; running pending inference immediately");
        return;
    }

    atomic_set(&g_waiting_ai_done, 0);
    if (TASK_VIDEO_RESUME_DELAY_MS > 0) {
        LOG_INF(
            "Holding AI overlay for %u ms before resuming video",
            (unsigned int)TASK_VIDEO_RESUME_DELAY_MS);
        k_msleep(TASK_VIDEO_RESUME_DELAY_MS);
    }
    if (VideoDrv_StreamStart(VIDEO_DRV_IN0, VIDEO_DRV_MODE_CONTINUOS) != VIDEO_DRV_OK) {
        LOG_WRN("Video stream restart failed after AI result");
    } else {
        atomic_set(&g_ai_infer_requested, 1);
        LOG_INF("AI result received, resume video stream");
    }
}

void task_video_on_ai_result(void)
{
    k_sem_give(&g_video_ai_result_sem);
}
