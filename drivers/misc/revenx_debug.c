// SPDX-License-Identifier: GPL-2.0
/* Optional RevenX early-boot diagnostics; never enabled in vanilla builds. */
#include <linux/delay.h>
#include <linux/init.h>
#include <linux/kmod.h>
#include <linux/module.h>
#include <linux/printk.h>
#include <linux/workqueue.h>

static void revenx_debug_work_fn(struct work_struct *work)
{
	/* Android SELinux blocks direct execution of rootfs scripts. */
	static char *argv[] = { "/system/bin/sh", "/revenx-debug.sh", NULL };
	static char *envp[] = {
		"HOME=/",
		"PATH=/system/bin:/system/xbin:/vendor/bin:/sbin",
		NULL,
	};
	int attempt, ret = 0;

	(void)work;
	pr_info("RevenX debug work started\n");
	for (attempt = 0; attempt < 3; attempt++) {
		pr_info("RevenX debug capture attempt %d start\n", attempt + 1);
		ret = call_usermodehelper(argv[0], argv, envp, UMH_WAIT_PROC);
		pr_info("RevenX debug capture attempt %d returned %d\n",
			attempt + 1, ret);
		if (!ret)
			break;
		pr_warn("RevenX debug capture attempt %d failed: %d\n",
			attempt + 1, ret);
		msleep(20000);
	}
}

static DECLARE_DELAYED_WORK(revenx_debug_work, revenx_debug_work_fn);

static int __init revenx_debug_init(void)
{
#ifndef REVENX_BOOT_DEBUG
	return 0;
#endif
	pr_info("RevenX debug work scheduled\n");
	schedule_delayed_work(&revenx_debug_work, msecs_to_jiffies(20000));
	return 0;
}
late_initcall(revenx_debug_init);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("RevenX early-boot diagnostic helper");
