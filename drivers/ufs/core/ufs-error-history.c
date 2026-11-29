// SPDX-License-Identifier: GPL-2.0-only
#include <linux/device.h>
#include <linux/errno.h>
#include <linux/export.h>
#include <linux/limits.h>
#include <linux/list.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <ufs/error-history.h>
#include <ufs/ufshcd.h>

struct ufs_error_history {
	struct list_head node;
	struct ufs_hba *hba;
	struct ufs_error_snapshot snapshot;
};

/* Independent of host_lock: errors can be reported with that lock held. */
static DEFINE_SPINLOCK(ufs_error_history_lock);
static LIST_HEAD(ufs_error_histories);

static void ufshcd_error_history_release(void *data)
{
	struct ufs_error_history *history = data;
	unsigned long flags;

	spin_lock_irqsave(&ufs_error_history_lock, flags);
	list_del(&history->node);
	spin_unlock_irqrestore(&ufs_error_history_lock, flags);
}

void ufshcd_error_history_init(struct ufs_hba *hba)
{
	struct ufs_error_history *history;
	unsigned long flags;
	int ret;

	/* Keep the public ufs_hba layout unchanged for variant modules. */
	history = devm_kzalloc(hba->dev, sizeof(*history), GFP_KERNEL);
	if (!history) {
		dev_warn(hba->dev, "error history unavailable: no memory\n");
		return;
	}
	history->hba = hba;
	spin_lock_irqsave(&ufs_error_history_lock, flags);
	list_add_tail(&history->node, &ufs_error_histories);
	spin_unlock_irqrestore(&ufs_error_history_lock, flags);
	ret = devm_add_action_or_reset(hba->dev, ufshcd_error_history_release,
				       history);
	if (ret)
		dev_warn(hba->dev, "error history unavailable: %d\n", ret);
}

void ufshcd_record_error(struct ufs_hba *hba, enum ufs_error_reason reason,
			 u32 value)
{
	struct ufs_error_history *history;
	unsigned long flags;

	if ((unsigned int)reason >= UFS_ERROR_REASON_COUNT)
		return;
	spin_lock_irqsave(&ufs_error_history_lock, flags);
	list_for_each_entry(history, &ufs_error_histories, node) {
		struct ufs_error_snapshot *snapshot = &history->snapshot;
		unsigned int i;

		if (history->hba != hba)
			continue;
		for (i = UFS_ERROR_HISTORY_LENGTH - 1; i; i--)
			snapshot->entries[i] = snapshot->entries[i - 1];
		snapshot->entries[0].reason = reason;
		snapshot->entries[0].value = value;
		if (snapshot->count != U64_MAX)
			snapshot->count++;
		if (snapshot->nr_entries < UFS_ERROR_HISTORY_LENGTH)
			snapshot->nr_entries++;
		break;
	}
	spin_unlock_irqrestore(&ufs_error_history_lock, flags);
}

void ufshcd_record_event_error(struct ufs_hba *hba, u32 event, u32 value)
{
	enum ufs_error_reason reason;

	switch (event) {
	case UFS_EVT_AUTO_HIBERN8_ERR: reason = UFS_ERROR_AUTO_HIBERN8; break;
	case UFS_EVT_FATAL_ERR: reason = UFS_ERROR_FATAL; break;
	case UFS_EVT_LINK_STARTUP_FAIL:
		reason = value ? UFS_ERROR_LINK_STARTUP : UFS_ERROR_LINK_NOT_PRESENT;
		break;
	case UFS_EVT_RESUME_ERR: reason = UFS_ERROR_RESUME; break;
	case UFS_EVT_SUSPEND_ERR: reason = UFS_ERROR_SUSPEND; break;
	case UFS_EVT_WL_SUSP_ERR: reason = UFS_ERROR_WL_SUSPEND; break;
	case UFS_EVT_WL_RES_ERR: reason = UFS_ERROR_WL_RESUME; break;
	case UFS_EVT_HOST_RESET: reason = UFS_ERROR_HOST_RESET; break;
	case UFS_EVT_ABORT: reason = UFS_ERROR_ABORT; break;
	default: return;
	}
	ufshcd_record_error(hba, reason, value);
}

int ufshcd_get_error_history(struct ufs_hba *hba,
			    struct ufs_error_snapshot *snapshot)
{
	struct ufs_error_history *history;
	unsigned long flags;
	int ret = -ENODATA;

	if (!hba || !snapshot)
		return -EINVAL;
	spin_lock_irqsave(&ufs_error_history_lock, flags);
	list_for_each_entry(history, &ufs_error_histories, node) {
		if (history->hba != hba)
			continue;
		*snapshot = history->snapshot;
		ret = 0;
		break;
	}
	spin_unlock_irqrestore(&ufs_error_history_lock, flags);
	return ret;
}
EXPORT_SYMBOL_GPL(ufshcd_get_error_history);
