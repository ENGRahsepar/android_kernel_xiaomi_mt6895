// SPDX-License-Identifier: GPL-2.0
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/init.h>
#include <linux/kmod.h>
#include <linux/kthread.h>
#include <linux/module.h>
#include <linux/printk.h>

#ifdef REVENX_BOOT_DEBUG
static int revenx_debug_thread(void *data)
{
	static char *argv[] = { "/system/bin/sh", "/revenx-debug.sh", NULL };
	static char *envp[] = {
		"HOME=/",
		"PATH=/system/bin:/system/xbin:/vendor/bin:/sbin",
		NULL,
	};
	int ret;

	(void)data;
	/* Android and logd must exist before the logcat bridge can start. */
	msleep(20000);
	pr_info("RevenX debug userspace log bridge launch\n");
	ret = call_usermodehelper(argv[0], argv, envp, UMH_NO_WAIT);
	if (ret)
		pr_warn("RevenX debug userspace launch failed: %d\n", ret);
	return 0;
}
#endif

static int __init revenx_debug_init(void)
{
#ifndef REVENX_BOOT_DEBUG
	return 0;
#else
	struct task_struct *task;

	task = kthread_run(revenx_debug_thread, NULL, "revenx_debug");
	if (IS_ERR(task)) {
		pr_err("RevenX debug thread creation failed: %ld\n", PTR_ERR(task));
		return PTR_ERR(task);
	}
	return 0;
#endif
}
late_initcall(revenx_debug_init);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("RevenX Android log bridge thread");
