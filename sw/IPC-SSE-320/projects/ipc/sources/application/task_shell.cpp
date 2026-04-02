#include "task_shell.h"


int cmd_uname(const struct shell *sh, size_t argc, char **argv)
{
	bool opt_a = false;
	uint32_t ver = sys_kernel_version_get();

	if (argc > 1 && strcmp(argv[1], "-a") == 0) {
		opt_a = true;
	}

	if (opt_a) {
		shell_print(sh,
			    "Zephyr %u.%u.%u %s %s",
			    SYS_KERNEL_VER_MAJOR(ver),
			    SYS_KERNEL_VER_MINOR(ver),
			    SYS_KERNEL_VER_PATCHLEVEL(ver),
			    CONFIG_BOARD,
#if defined(CONFIG_ARM)
			    "arm"
#elif defined(CONFIG_X86)
			    "x86"
#else
			    "unknown-arch"
#endif
		);
	} else {
		shell_print(sh, "Zephyr");
	}

	return 0;
}

int cmd_version(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	uint32_t ver = sys_kernel_version_get();

	shell_print(sh, "Zephyr version: %u.%u.%u",
		    SYS_KERNEL_VER_MAJOR(ver),
		    SYS_KERNEL_VER_MINOR(ver),
		    SYS_KERNEL_VER_PATCHLEVEL(ver));

	shell_print(sh, "Board: %s", CONFIG_BOARD);
	return 0;
}

int cmd_reboot(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	shell_print(sh, "Rebooting...");
	sys_reboot(SYS_REBOOT_COLD);
	return 0;
}

int cmd_uptime(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	int64_t ms = k_uptime_get();
	int64_t sec = ms / 1000;
	int64_t min = sec / 60;
	int64_t hr  = min / 60;
	int64_t day = hr / 24;

	sec %= 60;
	min %= 60;
	hr  %= 24;

	shell_print(sh, "up %lld days, %02lld:%02lld:%02lld",
		    day, hr, min, sec);
	return 0;
}

int cmd_echo(const struct shell *sh, size_t argc, char **argv)
{
	for (size_t i = 1; i < argc; i++) {
		shell_fprintf(sh, SHELL_NORMAL, "%s", argv[i]);
		if (i + 1 < argc) {
			shell_fprintf(sh, SHELL_NORMAL, " ");
		}
	}
	shell_fprintf(sh, SHELL_NORMAL, "\n");
	return 0;
}

int cmd_clear(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	shell_fprintf(sh, SHELL_NORMAL, "\033[2J\033[H");
	return 0;
}

int cmd_free(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

#if defined(CONFIG_HEAP_MEM_POOL_SIZE) && (CONFIG_HEAP_MEM_POOL_SIZE > 0)
	shell_print(sh, "heap configured: %d bytes", CONFIG_HEAP_MEM_POOL_SIZE);
#else
	shell_print(sh, "heap not enabled");
#endif

	shell_print(sh, "detailed heap stats not implemented");
	return 0;
}

int cmd_ps(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

#if defined(CONFIG_THREAD_MONITOR)
	shell_print(sh, "thread monitor enabled");
#else
	shell_print(sh, "thread monitor not enabled");
#endif
	return 0;
}
