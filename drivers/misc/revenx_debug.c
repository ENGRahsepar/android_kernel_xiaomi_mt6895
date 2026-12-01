// SPDX-License-Identifier: GPL-2.0
#include <linux/init.h>
#include <linux/jiffies.h>
#include <linux/kmod.h>
#include <linux/module.h>
#include <linux/printk.h>
#include <linux/workqueue.h>

#ifdef REVENX_BOOT_DEBUG
static void revenx_debug_work_fn(struct work_struct *work)
{
	static char *argv[] = { "/system/bin/sh", "/revenx-debug.sh", NULL };
	static char *envp[] = {
		"HOME=/",
		"PATH=/system/bin:/system/xbin:/vendor/bin:/sbin",
		NULL,
	};
	int ret;

	(void)work;
	pr_info("RevenX debug userspace log bridge launch\n");
	ret = call_usermodehelper(argv[0], argv, envp, UMH_NO_WAIT);
	if (ret)
		pr_warn("RevenX debug userspace launch failed: %d\n", ret);
}
static DECLARE_DELAYED_WORK(revenx_debug_work, revenx_debug_work_fn);
#endif

static int __init revenx_debug_init(void)
{
#ifndef REVENX_BOOT_DEBUG
	return 0;
#else
	/* Android and logd must exist before the logcat bridge can start. */
	schedule_delayed_work(&revenx_debug_work, msecs_to_jiffies(20000));
	return 0;
#endif
}
late_initcall(revenx_debug_init);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("RevenX delayed Android log bridge");
