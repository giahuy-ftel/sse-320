#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include "platform_drivers.h"

int main(void)
{
    printk("Main program entry!\n");

    if (platform_init() != 0) {
        printk("platform_init failed\n");
        return -1;
    }

    while(1)
    {
        k_msleep(100);
    }

    return 0;
}
