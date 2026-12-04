// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/device.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <linux/printk.h>
#include <linux/slab.h>
#include <mt-plat/aee.h>
#include <soc/mediatek/emi.h>

struct emi_slb {
	unsigned int dump_cnt;
	struct reg_info_t *dump_reg;

	unsigned int clear_reg_cnt;
	struct reg_info_t *clear_reg;

	unsigned int emi_slb_cnt;
	void __iomem **emi_mpu_base;
	void __iomem **emi_slb_base;

	/* interrupt id */
	unsigned int irq;

	/* debugging log for EMI MPU violation */
	char *vio_msg;
	atomic_t in_msg_dump;
	struct work_struct work;

};

static bool emislb_range_valid(resource_size_t bytes, u32 offset, u32 words)
{
	return bytes >= sizeof(u32) && IS_ALIGNED(offset, sizeof(u32)) &&
		words && offset <= bytes - sizeof(u32) &&
		words <= (bytes - offset) / sizeof(u32);
}

static void set_regs(
	struct reg_info_t *reg_list, unsigned int reg_cnt,
	void __iomem *emi_mpu_base)
{
	unsigned int i, j;

	for (i = 0; i < reg_cnt; i++)
		for (j = 0; j < reg_list[i].leng; j++)
			writel(reg_list[i].value, emi_mpu_base +
				reg_list[i].offset + 4 * j);

	/*
	 * Use the memory barrier to make sure the interrupt signal is
	 * de-asserted (by programming registers) before exiting the
	 * ISR and re-enabling the interrupt.
	 */
	mb();
}

static void clear_violation(
	struct emi_slb *slb, unsigned int emi_id)
{
	void __iomem *emi_mpu_base;

	emi_mpu_base = slb->emi_mpu_base[emi_id];

	set_regs(slb->clear_reg,
		slb->clear_reg_cnt, emi_mpu_base);
}

static void emislb_vio_dump(struct work_struct *work)
{
	struct emi_slb *slb;

	slb = container_of(work, struct emi_slb, work);
	if (!slb)
		return;

	if (slb->vio_msg)
		aee_kernel_exception("EMISLB", slb->vio_msg);

	atomic_set(&slb->in_msg_dump, 0);
}
static void emislb_cancel_work(void *data)
{
	struct emi_slb *slb = data;

	cancel_work_sync(&slb->work);
}

static irqreturn_t emislb_violation_irq(int irq, void *dev_id)
{
	struct emi_slb *slb = (struct emi_slb *)dev_id;
	struct reg_info_t *dump_reg = slb->dump_reg;
	void __iomem *emi_slb_base;
	unsigned int emi_id, i;
	ssize_t msg_len;
	int n, nr_vio;
	bool violation;
	bool capture = atomic_cmpxchg(&slb->in_msg_dump, 0, 1) == 0;

	nr_vio = 0;
	msg_len = 0;
	for (emi_id = 0; emi_id < slb->emi_slb_cnt; emi_id++) {
		violation = false;
		emi_slb_base = slb->emi_slb_base[emi_id];

		for (i = 0; i < slb->dump_cnt; i++) {
			dump_reg[i].value = readl(
				emi_slb_base + dump_reg[i].offset);
			if (dump_reg[i].value)
				violation = true;
		}

		if (!violation)
			continue;

		nr_vio++;
		for (i = 0; i < slb->dump_cnt; i++)
			if (capture && msg_len < MTK_EMI_MAX_CMD_LEN) {
				n = scnprintf(slb->vio_msg + msg_len,
					MTK_EMI_MAX_CMD_LEN - msg_len,
					"%s(%d),%s(%x),%s(%x);\n",
					"emi", emi_id,
					"off", dump_reg[i].offset,
					"val", dump_reg[i].value);
				msg_len += (n < 0) ? 0 : (ssize_t)n;
			}

		clear_violation(slb, emi_id);
	}

	if (nr_vio && capture && msg_len) {
		pr_info("%s: %s", __func__, slb->vio_msg);
		schedule_work(&slb->work);
	}

	if (capture && !msg_len)
		atomic_set(&slb->in_msg_dump, 0);
	return IRQ_HANDLED;
}

static const struct of_device_id emislb_of_ids[] = {
	{.compatible = "mediatek,common-emislb",},
	{}
};
MODULE_DEVICE_TABLE(of, emislb_of_ids);

static int emislb_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *node = dev->of_node;
	struct device_node *mpu;
	struct emi_slb *slb;
	struct resource mpu_res, *res;
	u32 *dump;
	int ret, count, i, j;

	slb = devm_kzalloc(dev, sizeof(*slb), GFP_KERNEL);
	if (!slb)
		return -ENOMEM;
	count = of_property_count_u32_elems(node, "reg");
	if (count <= 0 || count % 4)
		return -EINVAL;
	slb->emi_slb_cnt = count / 4;
	slb->emi_slb_base = devm_kcalloc(dev, slb->emi_slb_cnt,
					 sizeof(*slb->emi_slb_base), GFP_KERNEL);
	slb->emi_mpu_base = devm_kcalloc(dev, slb->emi_slb_cnt,
					 sizeof(*slb->emi_mpu_base), GFP_KERNEL);
	if (!slb->emi_slb_base || !slb->emi_mpu_base)
		return -ENOMEM;
	count = of_property_count_u32_elems(node, "dump");
	if (count <= 0)
		return -EINVAL;
	slb->dump_cnt = count;
	dump = devm_kcalloc(dev, count, sizeof(*dump), GFP_KERNEL);
	slb->dump_reg = devm_kcalloc(dev, count, sizeof(*slb->dump_reg), GFP_KERNEL);
	if (!dump || !slb->dump_reg)
		return -ENOMEM;
	ret = of_property_read_u32_array(node, "dump", dump, count);
	if (ret)
		return ret;
	for (i = 0; i < count; i++)
		slb->dump_reg[i].offset = dump[i];
	count = of_property_count_u32_elems(node, "clear");
	if (count <= 0 || count % 3)
		return -EINVAL;
	static_assert(sizeof(struct reg_info_t) == 3 * sizeof(u32));
	slb->clear_reg_cnt = count / 3;
	slb->clear_reg = devm_kcalloc(dev, slb->clear_reg_cnt,
					 sizeof(*slb->clear_reg), GFP_KERNEL);
	if (!slb->clear_reg)
		return -ENOMEM;
	ret = of_property_read_u32_array(node, "clear", (u32 *)slb->clear_reg, count);
	if (ret)
		return ret;
	mpu = of_parse_phandle(node, "mediatek,emimpu-reg", 0);
	if (!mpu)
		return -ENODEV;
	for (i = 0; i < slb->emi_slb_cnt; i++) {
		res = platform_get_resource(pdev, IORESOURCE_MEM, i);
		ret = of_address_to_resource(mpu, i, &mpu_res);
		if (!res || ret) {
			ret = ret ? ret : -EINVAL;
			goto put_node;
		}
		for (j = 0; j < slb->dump_cnt; j++)
			if (!emislb_range_valid(resource_size(res), dump[j], 1)) {
				ret = -EINVAL;
				goto put_node;
			}
		for (j = 0; j < slb->clear_reg_cnt; j++)
			if (!emislb_range_valid(resource_size(&mpu_res),
					slb->clear_reg[j].offset, slb->clear_reg[j].leng)) {
				ret = -EINVAL;
				goto put_node;
			}
		slb->emi_slb_base[i] = devm_ioremap_resource(dev, res);
		if (IS_ERR(slb->emi_slb_base[i])) {
			ret = PTR_ERR(slb->emi_slb_base[i]);
			goto put_node;
		}
		/* The MPU driver also owns this shared register bank. */
		slb->emi_mpu_base[i] = devm_ioremap(dev, mpu_res.start, resource_size(&mpu_res));
		if (!slb->emi_mpu_base[i]) {
			ret = -ENOMEM;
			goto put_node;
		}
	}
	of_node_put(mpu);
	slb->vio_msg = devm_kzalloc(dev, MTK_EMI_MAX_CMD_LEN, GFP_KERNEL);
	if (!slb->vio_msg)
		return -ENOMEM;
	INIT_WORK(&slb->work, emislb_vio_dump);
	atomic_set(&slb->in_msg_dump, 0);
	/* IRQ devres is newer: stop delivery before cancelling the worker. */
	ret = devm_add_action_or_reset(dev, emislb_cancel_work, slb);
	if (ret)
		return ret;
	ret = platform_get_irq(pdev, 0);
	if (ret < 0)
		return ret;
	slb->irq = ret;
	ret = devm_request_irq(dev, slb->irq, emislb_violation_irq, 0, "emislb", slb);
	if (ret)
		return ret;
	platform_set_drvdata(pdev, slb);
	dev_info(dev, "EMI SLB monitor ready: %u banks, irq %u\n", slb->emi_slb_cnt, slb->irq);
	return 0;
put_node:
	of_node_put(mpu);
	return ret;
}

static struct platform_driver emislb_driver = {
	.probe = emislb_probe,
	.driver = {
		.name = "emislb_driver",
		.owner = THIS_MODULE,
		.of_match_table = emislb_of_ids,
	},
};

static __init int emislb_init(void)
{
	int ret;

	pr_info("emislb was loaded\n");

	ret = platform_driver_register(&emislb_driver);
	if (ret) {
		pr_info("emislb: failed to register driver\n");
		return ret;
	}

	return 0;
}

module_init(emislb_init);

MODULE_DESCRIPTION("MediaTek EMI SLB MPU Driver");
MODULE_LICENSE("GPL");

