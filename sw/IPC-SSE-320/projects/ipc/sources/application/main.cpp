#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/printk.h>

#include "platform_drivers.h"

LOG_MODULE_REGISTER(main);

int main(void)
{
    LOG_INF("Main program entry!\n");

    if (platform_init() != 0) {
        LOG_ERR("Platform_init failed\n");
        return -1;
    }

    while(1)
    {
        k_msleep(100);
    }

    return 0;
}
