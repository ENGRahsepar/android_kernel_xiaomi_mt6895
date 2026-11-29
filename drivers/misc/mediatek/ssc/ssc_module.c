// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/device.h>
#include <linux/kernel.h>
#include <linux/kobject.h>
#include <linux/module.h>
#include <linux/kobject.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/mutex.h>
#include <linux/suspend.h>
#include <linux/atomic.h>
#include <linux/platform_device.h>
#include <linux/regulator/consumer.h>
#include <ssc_module.h>
#include <mt-plat/ssc.h>

//#define SSC_SYSFS_VLOGIC_BOUND_SUPPORT

#if IS_ENABLED(CONFIG_MTK_AEE_FEATURE)
#include <mt-plat/aee.h>
#endif

#if IS_ENABLED(CONFIG_ARM_SCMI_PROTOCOL)
#include <linux/scmi_protocol.h>
#include <tinysys-scmi.h>
#endif

#if IS_ENABLED(CONFIG_GPU_SUPPORT)
#include <mtk_gpufreq.h>
#endif

#if IS_ENABLED(CONFIG_MTK_AEE_FEATURE)
#define ssc_aee_print(string, args...) do {\
	char ssc_name[100];\
	int ret;\
	ret = snprintf(ssc_name, 100, "[SSC] "string, ##args); \
	if (ret > 0)\
		aee_kernel_exception_api(__FILE__, __LINE__, \
		DB_OPT_MMPROFILE_BUFFER | DB_OPT_NE_JBT_TRACES, \
		ssc_name, "[SSC] error:"string, ##args); \
		pr_info("[SSC] error:"string, ##args);  \
	} while (0)
#else
#define ssc_aee_print(string, args...) \
	pr_info("[SSC] error:"string, ##args)
#endif

#define MTK_SSC_DTS_COMPATIBLE "mediatek,ssc"
#define MTK_GPU_DTS_COMPATIBLE "mediatek,gpueb"
#define SSC_VCORE_REGULATOR "dvfsrc-vcore"
#define PLT_SSC_INIT     (0x504C5403) /*magic*/

struct kobject *ssc_kobj;
EXPORT_SYMBOL_GPL(ssc_kobj);

unsigned int ssc_enable;
EXPORT_SYMBOL_GPL(ssc_enable);

static BLOCKING_NOTIFIER_HEAD(vlogic_bound_chain);
static struct regulator *ssc_vcore_voter;

static int set_vcore_vlogic_bound(bool en)
{
	int ret;

	if (!ssc_vcore_voter) {
		pr_info("[SSC] invalid vcore regulator\n");
		return -1;
	}

	if (en)
		ret = regulator_set_voltage(ssc_vcore_voter, 600000, INT_MAX);
	else
		ret = regulator_set_voltage(ssc_vcore_voter, 575000, INT_MAX);

	if (ret) {
		pr_info("[SSC] vcore vlogic bound %s fail\n", en ? "enable" : "disable");
		return -1;
	}

	return 0;
}


static int set_gpu_vlogic_bound(int en)
{

	int ret = 0;

#if IS_ENABLED(CONFIG_GPU_SUPPORT)
	/* floor value for GPU = mV * 100 */
	if (en)
		ret = gpufreq_set_limit(TARGET_DEFAULT, LIMIT_SRAMRC,
					GPUPPM_KEEP_IDX, 60000);
	else
		ret = gpufreq_set_limit(TARGET_DEFAULT, LIMIT_SRAMRC,
					GPUPPM_KEEP_IDX, GPUPPM_RESET_IDX);

	if (ret)
		pr_info("[SSC] gpu vlogic bound %s fail\n", en ? "enable" : "disable");
#endif
	return ret;
}

static int ssc_vlogic_bound_event(struct notifier_block *notifier, unsigned long event,
				void *data)
{

	unsigned int request_id = *((unsigned int *)data);

	pr_info("[SSC] request ID = 0x%x, event = 0x%lx\n", request_id, event);

	switch (event) {
	case SSC_ENABLE_VLOGIC_BOUND:
		set_gpu_vlogic_bound(1);
		set_vcore_vlogic_bound(1);
		return NOTIFY_DONE;
	case SSC_DISABLE_VLOGIC_BOUND:
		set_vcore_vlogic_bound(0);
		set_gpu_vlogic_bound(0);
		return NOTIFY_DONE;
	case SSC_TIMEOUT:
		return NOTIFY_DONE;
	default:
		return NOTIFY_BAD;
	}
	return NOTIFY_OK;
}
static struct notifier_block ssc_vlogic_notifier_func = {
	.notifier_call = ssc_vlogic_bound_event,
	.priority = 0,
};

static int ssc_vlogic_bound_call_chain(unsigned int val, unsigned int request_id)
{
	int ret;

	ret = blocking_notifier_call_chain(&vlogic_bound_chain, val, &request_id);

	if (ret == NOTIFY_DONE || ret == NOTIFY_OK)
		return 0;
	else
		return -1;
}
static atomic_t vlogic_bound_counter;
static DEFINE_MUTEX(vlogic_bound_lock);

int ssc_vlogic_bound_register_notifier(struct notifier_block *nb)
{
	return blocking_notifier_chain_register(&vlogic_bound_chain, nb);
}
EXPORT_SYMBOL_GPL(ssc_vlogic_bound_register_notifier);

int ssc_vlogic_bound_unregister_notifier(struct notifier_block *nb)
{
	return blocking_notifier_chain_unregister(&vlogic_bound_chain, nb);
}
EXPORT_SYMBOL_GPL(ssc_vlogic_bound_unregister_notifier);


int ssc_enable_vlogic_bound(int request_id)
{
	int ret = 0;

	guard(mutex)(&vlogic_bound_lock);
	if (!ssc_enable)
		return -ENODEV;
	if (request_id < 0 || request_id >= SSC_REQUEST_NUM)
		return -EINVAL;
	if (atomic_read(&vlogic_bound_counter) == INT_MAX)
		return -EOVERFLOW;
	if (atomic_read(&vlogic_bound_counter) == 0) {
		ret = ssc_vlogic_bound_call_chain(SSC_ENABLE_VLOGIC_BOUND, request_id);
		if (ret)
			return ret;
	}
	atomic_inc(&vlogic_bound_counter);
	return 0;
}
EXPORT_SYMBOL_GPL(ssc_enable_vlogic_bound);

int ssc_disable_vlogic_bound(int request_id)
{
	int ret;

	guard(mutex)(&vlogic_bound_lock);
	if (!ssc_enable)
		return -ENODEV;
	if (request_id < 0 || request_id >= SSC_REQUEST_NUM ||
	    atomic_read(&vlogic_bound_counter) <= 0)
		return -EINVAL;
	if (atomic_read(&vlogic_bound_counter) == 1) {
		ret = ssc_vlogic_bound_call_chain(SSC_DISABLE_VLOGIC_BOUND, request_id);
		if (ret)
			return ret;
	}
	atomic_dec(&vlogic_bound_counter);
	return 0;
}
EXPORT_SYMBOL_GPL(ssc_disable_vlogic_bound);

#ifdef SSC_SYSFS_VLOGIC_BOUND_SUPPORT
static ssize_t vlogic_bound_store(struct kobject *kobj,
	struct kobj_attribute *attr, const char *buf, size_t count)
{
	char mode[10];

	if (sscanf(buf, "%9s", mode) != 1)
		return -EPERM;

	if (strcmp(mode, "enable") == 0)
		ssc_enable_vlogic_bound(SSC_SW);
	else if (strcmp(mode, "disable") == 0)
		ssc_disable_vlogic_bound(SSC_SW);

	return count;
}
static ssize_t vlogic_bound_show(struct kobject *kobj,
	struct kobj_attribute *attr, char *buf)
{
	int len = 0;

	len = snprintf(buf, PAGE_SIZE, "[SSC] bound cnt = %d\n",
			atomic_read(&vlogic_bound_counter));

	return len;

}
DEFINE_ATTR_RW(vlogic_bound);
#endif

static unsigned int safe_vlogic_uV = 0xFFFFFFFF;
unsigned int ssc_get_safe_vlogic_uV(void)
{
	return safe_vlogic_uV;
}

#define SSC_TIMEOUT_NUM 6
static const char * const ssc_timeout_name[] = {
	"SSC",
	"GPU",
	"ISP",
	"CORE",
	"APU",
	"SRAM",
};

#if IS_ENABLED(CONFIG_ARM_SCMI_PROTOCOL)
static int ssc_scmi_feature_id;
static int plt_scmi_feature_id;

#define SSC_TIMEOUT_MASK_SHIFT (16)

static void ssc_notification_handler(u32 feature_id, scmi_tinysys_report *report)
{
#define LOG_BUF_SIZE 30
	char log_buf[LOG_BUF_SIZE] = { 0 };
	int log_size = 0;
	int i, timeout;
	int timeout_mask_shift = SSC_TIMEOUT_MASK_SHIFT;

	if (report->p1 == SSC_STATUS_ERR) {
		/* SSC timeout notifiy */
		ssc_vlogic_bound_call_chain(SSC_TIMEOUT, SSC_ERR);

		timeout = report->p2;

		pr_info("[SSC] %s, timeout_sta = 0x%x, sram_sta = 0x%x, misc = 0x%x\n",
			__func__, report->p2, report->p3, report->p4);

		for (i = 1 ; i < SSC_TIMEOUT_NUM ; i++) {
			timeout_mask_shift = (i - 1) * 2 + SSC_TIMEOUT_MASK_SHIFT;
			if ((timeout & (0x1U << i)) &&
			    ((timeout & (0x3 << timeout_mask_shift)) == 0x0)) {
				log_size += scnprintf(log_buf + log_size,
				LOG_BUF_SIZE - log_size, "%s",
				ssc_timeout_name[i]);
			}
		}
		pr_info("[SSC] CRDISPATCH_KEY:  SSC VIOLATION: %s\n", log_buf);
		BUG_ON(1);

	}
}
#endif


static int ssc_start(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *node = dev->of_node;
	struct scmi_tinysys_info_st *tinfo;
	u32 enable;
#if IS_ENABLED(CONFIG_GPU_SUPPORT)
	struct device_node *gpu;
	u32 gpu_enabled = 0;
#endif
	int ret;

	ret = of_property_read_u32(node, "ssc-enable", &enable);
	if (ret)
		return ret;
	if (!enable)
		return 0;
	tinfo = get_scmi_tinysys_info();
	if (!tinfo || !tinfo->sdev || !tinfo->ph)
		return -EPROBE_DEFER;
	ret = of_property_read_u32(tinfo->sdev->dev.of_node, "scmi-ssc", &ssc_scmi_feature_id);
	if (ret)
		return ret;
	ret = of_property_read_u32(tinfo->sdev->dev.of_node, "scmi-plt", &plt_scmi_feature_id);
	if (ret)
		return ret;
	if (ssc_scmi_feature_id >= SCMI_TINYSYS_CB_MAX ||
	    plt_scmi_feature_id >= SCMI_TINYSYS_CB_MAX)
		return -EINVAL;
	ret = of_property_read_u32(node, MTK_SSC_SAFE_VLOGIC_STRING, &safe_vlogic_uV);
	if (ret)
		return ret;
	ssc_vcore_voter = devm_regulator_get(dev, SSC_VCORE_REGULATOR);
	if (IS_ERR(ssc_vcore_voter))
		return PTR_ERR(ssc_vcore_voter);
#if IS_ENABLED(CONFIG_GPU_SUPPORT)
	gpu = of_find_compatible_node(NULL, NULL, MTK_GPU_DTS_COMPATIBLE);
	if (!gpu)
		return -ENODEV;
	ret = of_property_read_u32(gpu, "gpueb-support", &gpu_enabled);
	of_node_put(gpu);
	if (ret)
		return ret;
	if (!gpu_enabled) {
		ret = gpufreq_set_limit(TARGET_DEFAULT, LIMIT_SRAMRC, GPUPPM_KEEP_IDX, 60000);
		if (ret)
			return ret;
	}
#endif
	ssc_kobj = kobject_create_and_add("ssc", kernel_kobj);
	if (!ssc_kobj)
		return -ENOMEM;
	atomic_set(&vlogic_bound_counter, 0);
	ret = ssc_vlogic_bound_register_notifier(&ssc_vlogic_notifier_func);
	if (ret)
		goto put_kobject;
	scmi_tinysys_register_event_notifier(ssc_scmi_feature_id, ssc_notification_handler);
	ret = scmi_tinysys_event_notify(ssc_scmi_feature_id, 1);
	if (ret)
		goto clear_notifier;
	ret = scmi_tinysys_common_set(tinfo->ph, plt_scmi_feature_id,
				     PLT_SSC_INIT, 0, 0, 0, 0);
	if (ret) {
		scmi_tinysys_event_notify(ssc_scmi_feature_id, 0);
		goto clear_notifier;
	}
	ssc_enable = 1;
	dev_info(dev, "SSC ready: firmware feature %u, safe vlogic %u uV\n",
		 ssc_scmi_feature_id, safe_vlogic_uV);
	return 0;
clear_notifier:
	scmi_tinysys_register_event_notifier(ssc_scmi_feature_id, NULL);
	ssc_vlogic_bound_unregister_notifier(&ssc_vlogic_notifier_func);
put_kobject:
	kobject_put(ssc_kobj);
	ssc_kobj = NULL;
	return ret;
}

static const struct of_device_id ssc_of_ids[] = {
	{ .compatible = MTK_SSC_DTS_COMPATIBLE },
	{}
};
MODULE_DEVICE_TABLE(of, ssc_of_ids);

static struct platform_driver mt_ssc_pdrv = {
	.probe = ssc_start,
	.driver = {
		.name = "ssc_dvfs",
		.of_match_table = ssc_of_ids,
		.suppress_bind_attrs = true,
	},
};

static int __init ssc_init(void)
{
	return platform_driver_register(&mt_ssc_pdrv);
}
module_init(ssc_init);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MediaTek SSC controller");
MODULE_AUTHOR("MediaTek Inc.");
