// SPDX-License-Identifier: GPL-2.0
/* Optional RevenX early-boot diagnostics; never enabled in vanilla builds. */
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/init.h>
#include <linux/kmod.h>
#include <linux/kthread.h>
#include <linux/module.h>
#include <linux/printk.h>

static int revenx_debug_thread(void *unused)
{
	static char *argv[] = { "/revenx-debug.sh", NULL };
	static char *envp[] = {
		"HOME=/",
		"PATH=/system/bin:/system/xbin:/vendor/bin:/sbin",
		NULL,
	};
	int attempt, ret = 0;

	(void)unused;
	pr_info("RevenX debug thread started\n");
	for (attempt = 0; attempt < 3; attempt++) {
		msleep(20000);
		pr_info("RevenX debug capture attempt %d start\n", attempt + 1);
		ret = call_usermodehelper(argv[0], argv, envp, UMH_WAIT_PROC);
		pr_info("RevenX debug capture attempt %d returned %d\n",
			attempt + 1, ret);
		if (!ret)
			break;
		pr_warn("RevenX debug capture attempt %d failed: %d\n",
			attempt + 1, ret);
	}
	return ret;
}

static int __init revenx_debug_init(void)
{
	struct task_struct *thread;

#ifndef REVENX_BOOT_DEBUG
		return 0;
#endif

	thread = kthread_run(revenx_debug_thread, NULL, "revenx_debug");
	if (IS_ERR(thread)) {
		pr_err("RevenX debug thread failed: %ld\n", PTR_ERR(thread));
		return PTR_ERR(thread);
	}
	return 0;
}
late_initcall(revenx_debug_init);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("RevenX early-boot diagnostic helper");
