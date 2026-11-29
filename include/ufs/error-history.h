/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _UFS_ERROR_HISTORY_H
#define _UFS_ERROR_HISTORY_H

#include <linux/stddef.h>
#include <linux/types.h>

struct ufs_hba;

#define UFS_ERROR_HISTORY_LENGTH 10

/* Private diagnostic events must never be passed to variant event_notify(). */
enum ufs_error_reason {
	UFS_ERROR_AUTO_HIBERN8,
	UFS_ERROR_FATAL,
	UFS_ERROR_LINK_STARTUP,
	UFS_ERROR_LINK_NOT_PRESENT,
	UFS_ERROR_RESUME,
	UFS_ERROR_SUSPEND,
	UFS_ERROR_WL_SUSPEND,
	UFS_ERROR_WL_RESUME,
	UFS_ERROR_HOST_RESET,
	UFS_ERROR_ABORT,
	UFS_ERROR_UIC_COMMAND,
	UFS_ERROR_DEVICE_COMMAND,
	UFS_ERROR_UIC_POWER,
	UFS_ERROR_HIBERN8_ENTER,
	UFS_ERROR_HIBERN8_EXIT,
	UFS_ERROR_POWER_MODE,
	UFS_ERROR_HANDLER,
	UFS_ERROR_TRANSFER_RESPONSE,
	UFS_ERROR_LINK_OFF,
	UFS_ERROR_REASON_COUNT,
};

struct ufs_error_entry {
	enum ufs_error_reason reason;
	u32 value;
};

struct ufs_error_snapshot {
	u64 count;
	u32 nr_entries;
	/* Most recent first, including repeated events of the same type. */
	struct ufs_error_entry entries[UFS_ERROR_HISTORY_LENGTH];
};

void ufshcd_error_history_init(struct ufs_hba *hba);
void ufshcd_record_event_error(struct ufs_hba *hba, u32 event, u32 value);
void ufshcd_record_error(struct ufs_hba *hba, enum ufs_error_reason reason,
			 u32 value);
int ufshcd_get_error_history(struct ufs_hba *hba,
			    struct ufs_error_snapshot *snapshot);

static inline const char *ufshcd_error_reason_name(enum ufs_error_reason reason)
{
	switch (reason) {
	case UFS_ERROR_AUTO_HIBERN8: return "auto_hibern8_err\n";
	case UFS_ERROR_FATAL: return "fatal_err\n";
	case UFS_ERROR_LINK_STARTUP: return "link_startup_fail\n";
	case UFS_ERROR_LINK_NOT_PRESENT: return "link_startup_fail_not_present\n";
	case UFS_ERROR_RESUME: return "ufs_resume_fail\n";
	case UFS_ERROR_SUSPEND: return "ufs_suspend_fail\n";
	case UFS_ERROR_WL_SUSPEND: return "wlun_suspend_fail\n";
	case UFS_ERROR_WL_RESUME: return "wlun_resume_fail\n";
	case UFS_ERROR_HOST_RESET: return "host_reset\n";
	case UFS_ERROR_ABORT: return "task_abort\n";
	case UFS_ERROR_UIC_COMMAND: return "wait_for_uic_cmd_fail\n";
	case UFS_ERROR_DEVICE_COMMAND: return "wait_for_dev_cmd_fail\n";
	case UFS_ERROR_UIC_POWER: return "uic_pwr_ctrl_error\n";
	case UFS_ERROR_HIBERN8_ENTER: return "hibern8_enter_fail\n";
	case UFS_ERROR_HIBERN8_EXIT: return "hibern8_exit_fail\n";
	case UFS_ERROR_POWER_MODE: return "change_power_mode_fail\n";
	case UFS_ERROR_HANDLER: return "ufshcd_err_handler\n";
	case UFS_ERROR_TRANSFER_RESPONSE: return "transfer_rsp_status_fail\n";
	case UFS_ERROR_LINK_OFF: return "ufshcd_link_off_fail\n";
	default: return NULL;
	}
}

#endif
