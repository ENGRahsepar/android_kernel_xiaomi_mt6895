/* SPDX-License-Identifier: GPL-2.0 */
#ifndef MTK_VCODEC_FIRMWARE_IDS_H
#define MTK_VCODEC_FIRMWARE_IDS_H

#include <linux/string.h>

/* MT6895 firmware retains the combined decoder/encoder codec namespace. */
static inline unsigned int mtk_vcodec_firmware_id(const char *platform,
		unsigned int codec_id, bool encoder)
{
	if (!platform || (strcmp(platform, "mt6895") &&
			strcmp(platform, "platform:mt6895")))
		return codec_id;
	if (encoder)
		return codec_id && codec_id <= 7 ? codec_id + 12 : 0;
	/* The split namespace inserts H.266 before VP8; this firmware has no H.266. */
	if (codec_id == 4 || codec_id > 13)
		return 0;
	return codec_id > 4 ? codec_id - 1 : codec_id;
}
#endif
