// SPDX-License-Identifier: GPL-2.0
/* Optional RevenX early-boot diagnostics; never enabled in vanilla builds. */
#include <linux/init.h>
#include <linux/kmod.h>
#include <linux/module.h>
#include <linux/printk.h>

static int __init revenx_debug_init(void)
{
	static char *argv[] = { "/system/bin/sh", "/revenx-debug.sh", NULL };
	static char *envp[] = {
		"HOME=/",
		"PATH=/system/bin:/system/xbin:/vendor/bin:/sbin",
		NULL,
	};
	int ret;

#ifndef REVENX_BOOT_DEBUG
	return 0;
#endif
	/* Launch before Android loads SELinux policy. The script handles all
	 * delayed captures in this one process, avoiding later execute_no_trans
	 * denials for both the script and the Android shell.
	 */
	pr_info("RevenX debug userspace capture launch\n");
	ret = call_usermodehelper(argv[0], argv, envp, UMH_NO_WAIT);
	if (ret)
		pr_warn("RevenX debug userspace launch failed: %d\n", ret);
	return 0;
}
late_initcall(revenx_debug_init);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("RevenX early-boot diagnostic helper");
