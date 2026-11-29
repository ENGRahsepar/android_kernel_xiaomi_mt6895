/* SPDX-License-Identifier: GPL-2.0 */
#ifndef MTK_VCODEC_AVC_HQ_H
#define MTK_VCODEC_AVC_HQ_H

/* MT6895 AVC HQ reconstruction drifts outside the validated size ranges.
 * Keep the requested AVC profile and rate control; select normal quality only
 * for affected large frames. The underlying HQ reconstruction fault remains unresolved.
 */
static inline int mtk_venc_avc_quality(const char *platform, bool avc, bool secure,
                                     unsigned int width, unsigned int height,
                                     int requested)
{
 if (!platform || (strcmp(platform, "mt6895") &&
                   strcmp(platform, "platform:mt6895")) ||
     !avc || secure || requested <= 0)
  return requested;

 if ((width <= 1920 && height <= 2160) ||
     (width <= 2560 && height <= 1536) ||
     (width <= 3200 && height <= 1088))
  return requested;

 return 0;
}

#endif
