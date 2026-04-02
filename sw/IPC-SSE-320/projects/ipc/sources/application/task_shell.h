#ifndef TASK_SHELL_H_
#define TASK_SHELL_H_

#include <stdint.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/kernel_version.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/version.h>

int cmd_uname(const struct shell *sh, size_t argc, char **argv);
int cmd_version(const struct shell *sh, size_t argc, char **argv);
int cmd_reboot(const struct shell *sh, size_t argc, char **argv);
int cmd_uptime(const struct shell *sh, size_t argc, char **argv);
int cmd_echo(const struct shell *sh, size_t argc, char **argv);
int cmd_clear(const struct shell *sh, size_t argc, char **argv);
int cmd_free(const struct shell *sh, size_t argc, char **argv);
int cmd_ps(const struct shell *sh, size_t argc, char **argv);



SHELL_CMD_REGISTER(uname, NULL, "uname [-a]", cmd_uname);
SHELL_CMD_REGISTER(version, NULL, "show version", cmd_version);
SHELL_CMD_REGISTER(reboot, NULL, "reboot device", cmd_reboot);
SHELL_CMD_REGISTER(uptime, NULL, "show uptime", cmd_uptime);
SHELL_CMD_REGISTER(echo, NULL, "echo <text>", cmd_echo);
SHELL_CMD_REGISTER(clear, NULL, "clear terminal", cmd_clear);
SHELL_CMD_REGISTER(free, NULL, "show memory info", cmd_free);
SHELL_CMD_REGISTER(ps, NULL, "show thread info", cmd_ps);

#endif