#include "legacy-mt6895-camera/drivers/media/platform/mtk-isp/mtk-imgsys-dma.h"
#include <linux/hashtable.h>
#include <linux/vmalloc.h>
#include <linux/of_platform.h>
// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 MediaTek Inc.
 *
 * Author: Frederic Chen <frederic.chen@mediatek.com>
 *
 */

#include <linux/platform_device.h>
#include <linux/module.h>
#include <linux/of_device.h>
#include <linux/pm_runtime.h>
#include <linux/remoteproc.h>
#include <linux/suspend.h>
#include <linux/rtc.h>
//#include <linux/remoteproc/mtk_scp.h>
#include <linux/videodev2.h>
#include <media/videobuf2-dma-contig.h>
#include <media/v4l2-ioctl.h>
#include <media/v4l2-subdev.h>
#include <media/v4l2-event.h>
#include <linux/dma-mapping.h>
#include "mtk_imgsys-dev.h"
#include "mtk_imgsys-hw.h"
#include "mtk-hcp.h"
#include "mtkdip.h"
#include "mtk_imgsys-cmdq.h"

#include "mtk_imgsys-data.h"

#define CLK_READY

static struct device *imgsys_pm_dev;

static int mtk_imgsys_sd_subscribe_event(struct v4l2_subdev *subdev,
				      struct v4l2_fh *fh,
				      struct v4l2_event_subscription *sub)
{
	switch (sub->type) {
	case V4L2_EVENT_FRAME_SYNC:
		return v4l2_event_subscribe(fh, sub, 64, NULL);
	default:
		return -EINVAL;
	}
}


static int mtk_imgsys_subdev_s_stream(struct v4l2_subdev *sd,
				   int enable)
{
	struct mtk_imgsys_pipe *pipe = mtk_imgsys_subdev_to_pipe(sd);
	int ret;

	if (enable) {
		ret = mtk_imgsys_hw_streamon(pipe);
		if (ret)
			dev_info(pipe->imgsys_dev->dev,
				"%s:%s: pipe(%d) streamon failed\n",
				__func__, pipe->desc->name, pipe->desc->id);
	} else {
		ret = mtk_imgsys_hw_streamoff(pipe);
		if (ret)
			dev_info(pipe->imgsys_dev->dev,
				"%s:%s: pipe(%d) streamon off with errors\n",
				__func__, pipe->desc->name, pipe->desc->id);
	}

	return ret;
}

static int mtk_imgsys_subdev_get_fmt(struct v4l2_subdev *sd,
				  struct v4l2_subdev_state *cfg,
				  struct v4l2_subdev_format *fmt)
{
	struct mtk_imgsys_pipe *imgsys_pipe = mtk_imgsys_subdev_to_pipe(sd);
	struct v4l2_mbus_framefmt *mf;

	u32 pad = fmt->pad;

	if (fmt->which == V4L2_SUBDEV_FORMAT_ACTIVE) {
		fmt->format = imgsys_pipe->nodes[pad].pad_fmt;
	} else {
		mf = v4l2_subdev_state_get_format(cfg, pad);
		fmt->format = *mf;
	}

	dev_dbg(imgsys_pipe->imgsys_dev->dev,
		"get(try:%d) node:%s(pad:%d)fmt: %dx%d",
		fmt->which, imgsys_pipe->nodes[pad].desc->name, pad,
		fmt->format.width, fmt->format.height);

	return 0;
}

static int mtk_imgsys_subdev_set_fmt(struct v4l2_subdev *sd,
				  struct v4l2_subdev_state *cfg,
				  struct v4l2_subdev_format *fmt)
{
	struct mtk_imgsys_pipe *imgsys_pipe = mtk_imgsys_subdev_to_pipe(sd);
	struct v4l2_mbus_framefmt *mf;
	u32 pad = fmt->pad;

	dev_dbg(imgsys_pipe->imgsys_dev->dev, "set(try:%d) node:%s(pad:%d)fmt: %dx%d",
		fmt->which, imgsys_pipe->nodes[pad].desc->name, pad,
		fmt->format.width, fmt->format.height);

	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY)
		mf = v4l2_subdev_state_get_format(cfg, pad);
	else
		mf = &imgsys_pipe->nodes[pad].pad_fmt;

	fmt->format.code = mf->code;

	/* Clamp the w and h based on the hardware capabilities */
	if (imgsys_pipe->subdev_pads[pad].flags & MEDIA_PAD_FL_SOURCE) {
		fmt->format.width = clamp(fmt->format.width,
					  MTK_DIP_CAPTURE_MIN_WIDTH,
					  MTK_DIP_CAPTURE_MAX_WIDTH);
		fmt->format.height = clamp(fmt->format.height,
					   MTK_DIP_CAPTURE_MIN_HEIGHT,
					   MTK_DIP_CAPTURE_MAX_HEIGHT);
	} else {
		fmt->format.width = clamp(fmt->format.width,
					  MTK_DIP_OUTPUT_MIN_WIDTH,
					  MTK_DIP_OUTPUT_MAX_WIDTH);
		fmt->format.height = clamp(fmt->format.height,
					   MTK_DIP_OUTPUT_MIN_WIDTH,
					   MTK_DIP_OUTPUT_MAX_WIDTH);
	}

	*mf = fmt->format;

	return 0;
}

static int mtk_imgsys_subdev_get_selection(struct v4l2_subdev *sd,
					struct v4l2_subdev_state *cfg,
					struct v4l2_subdev_selection *sel)
{
	struct v4l2_rect *try_sel, *r;
	struct mtk_imgsys_pipe *imgsys_pipe = mtk_imgsys_subdev_to_pipe(sd);

	dev_dbg(imgsys_pipe->imgsys_dev->dev,
		"get subdev %s sel which %d target 0x%4x rect [%dx%d]",
		imgsys_pipe->desc->name, sel->which, sel->target,
		sel->r.width, sel->r.height);

	if (sel->pad != MTK_IMGSYS_VIDEO_NODE_ID_WROT_A_CAPTURE &&
	    sel->pad != MTK_IMGSYS_VIDEO_NODE_ID_WROT_B_CAPTURE) {
		dev_dbg(imgsys_pipe->imgsys_dev->dev,
			"g_select failed(%s:%d):not support\n",
			imgsys_pipe->nodes[sel->pad].desc->name, sel->pad);
		return -EINVAL;
	}

	switch (sel->target) {
	case V4L2_SEL_TGT_CROP:
		try_sel = v4l2_subdev_state_get_crop(cfg, sel->pad);
		/* effective resolution */
		r = &imgsys_pipe->nodes[sel->pad].crop;
		break;
	default:
		dev_dbg(imgsys_pipe->imgsys_dev->dev,
			"s_select failed(%s:%d):target(%d) not support\n",
			imgsys_pipe->nodes[sel->pad].desc->name, sel->pad,
			sel->target);
		return -EINVAL;
	}

	if (sel->which == V4L2_SUBDEV_FORMAT_TRY)
		sel->r = *try_sel;
	else
		sel->r = *r;

	return 0;
}

static int mtk_imgsys_subdev_set_selection(struct v4l2_subdev *sd,
					struct v4l2_subdev_state *cfg,
					struct v4l2_subdev_selection *sel)
{
	struct v4l2_rect *rect, *try_sel;
	struct mtk_imgsys_pipe *imgsys_pipe = mtk_imgsys_subdev_to_pipe(sd);

	dev_dbg(imgsys_pipe->imgsys_dev->dev,
		"set subdev %s sel which %d target 0x%4x rect [%dx%d]",
		imgsys_pipe->desc->name, sel->which, sel->target,
		sel->r.width, sel->r.height);

	if (sel->pad != MTK_IMGSYS_VIDEO_NODE_ID_WROT_A_CAPTURE &&
	    sel->pad != MTK_IMGSYS_VIDEO_NODE_ID_WROT_B_CAPTURE) {
		dev_dbg(imgsys_pipe->imgsys_dev->dev,
			"g_select failed(%s:%d):not support\n",
			imgsys_pipe->nodes[sel->pad].desc->name, sel->pad);
		return -EINVAL;
	}

	switch (sel->target) {
	case V4L2_SEL_TGT_CROP:
		try_sel = v4l2_subdev_state_get_crop(cfg, sel->pad);
		rect = &imgsys_pipe->nodes[sel->pad].crop;
		break;
	default:
		dev_dbg(imgsys_pipe->imgsys_dev->dev,
			"s_select failed(%s:%d):target(%d) not support\n",
			imgsys_pipe->nodes[sel->pad].desc->name, sel->pad,
			sel->target);
		return -EINVAL;
	}

	if (sel->which == V4L2_SUBDEV_FORMAT_TRY)
		*try_sel = sel->r;
	else
		*rect = sel->r;

	return 0;
}

static int mtk_imgsys_link_setup(struct media_entity *entity,
			      const struct media_pad *local,
			      const struct media_pad *remote,
			      u32 flags)
{
	struct mtk_imgsys_pipe *pipe =
		container_of(entity, struct mtk_imgsys_pipe, subdev.entity);
	u32 pad = local->index;

	WARN_ON(entity->obj_type != MEDIA_ENTITY_TYPE_V4L2_SUBDEV);
	WARN_ON(pad >= pipe->desc->total_queues);

	mutex_lock(&pipe->lock);

	if (flags & MEDIA_LNK_FL_ENABLED)
		pipe->nodes_enabled++;
	else
		pipe->nodes_enabled--;

	pipe->nodes[pad].flags &= ~MEDIA_LNK_FL_ENABLED;
	pipe->nodes[pad].flags |= flags & MEDIA_LNK_FL_ENABLED;

	dev_dbg(pipe->imgsys_dev->dev,
		"%s: link setup, flags(0x%x), (%s)%d -->(%s)%d, nodes_enabled(0x%llx)\n",
		pipe->desc->name, flags, local->entity->name, local->index,
		remote->entity->name, remote->index, pipe->nodes_enabled);

	mutex_unlock(&pipe->lock);

	return 0;
}

/* This vendor ABI carries its sub-buffer offset in reserved fields, not in
 * vb2 data_offset. Reject an unsupported second offset rather than ignore it.
 */
static bool mtk_imgsys_vb2_plane_valid(struct vb2_buffer *vb, unsigned int plane,
				     unsigned int size)
{
	return size && !vb->planes[plane].data_offset &&
		vb->planes[plane].length >= size;
}

static int mtk_imgsys_vb2_meta_buf_prepare(struct vb2_buffer *vb)
{
	struct mtk_imgsys_pipe *pipe = vb2_get_drv_priv(vb->vb2_queue);
	struct mtk_imgsys_video_device *node =
					mtk_imgsys_vbq_to_node(vb->vb2_queue);
	struct device *dev = pipe->imgsys_dev->dev;
	const struct v4l2_format *fmt = &node->vdev_fmt;

	if (vb->num_planes != 1)
		return -EINVAL;
	if (!mtk_imgsys_vb2_plane_valid(vb, 0, fmt->fmt.meta.buffersize)) {
		dev_dbg(dev,
			"%s:%s:%s: size error(user:%d, required:%d)\n",
			__func__, pipe->desc->name, node->desc->name,
			vb->planes[0].length, fmt->fmt.meta.buffersize);
		return -EINVAL;
	}
#ifdef SIZE_CHECK
	if (vb->planes[0].bytesused != fmt->fmt.meta.buffersize) {
		dev_info(dev,
			"%s:%s:%s: bytesused(%d) must be %d\n",
			__func__, pipe->desc->name, node->desc->name,
			vb->planes[0].bytesused,
			fmt->fmt.meta.buffersize);
		return -EINVAL;
	}
#endif

	return 0;
}

static int mtk_imgsys_vb2_video_buf_prepare(struct vb2_buffer *vb)
{
	struct mtk_imgsys_pipe *pipe = vb2_get_drv_priv(vb->vb2_queue);
	struct mtk_imgsys_video_device *node =
					mtk_imgsys_vbq_to_node(vb->vb2_queue);
	struct device *dev = pipe->imgsys_dev->dev;
	const struct v4l2_format *fmt = &node->vdev_fmt;
	struct mtk_imgsys_dev_buffer *buffer = mtk_imgsys_vb2_buf_to_dev_buf(vb);
	const struct v4l2_pix_format_mplane *dynamic = &buffer->fmt.fmt.pix_mp;
	unsigned int size;
	unsigned int i;

	if (!fmt->fmt.pix_mp.num_planes ||
	    fmt->fmt.pix_mp.num_planes > VIDEO_MAX_PLANES ||
	    vb->num_planes != fmt->fmt.pix_mp.num_planes)
		return -EINVAL;
	if (!is_desc_fmt(node->dev_q.dev_fmt) && dynamic->num_planes &&
	    dynamic->num_planes != vb->num_planes)
		return -EINVAL;
	for (i = 0; i < vb->num_planes; i++) {
		size = fmt->fmt.pix_mp.plane_fmt[i].sizeimage;
		if (!is_desc_fmt(node->dev_q.dev_fmt) && dynamic->num_planes) {
			if (!dynamic->plane_fmt[i].sizeimage ||
			    dynamic->plane_fmt[i].bytesperline > dynamic->plane_fmt[i].sizeimage)
				return -EINVAL;
			size = max(size, dynamic->plane_fmt[i].sizeimage);
		}
		if (!mtk_imgsys_vb2_plane_valid(vb, i, size)) {
			dev_dbg(dev,
				"%s:%s:%s: size error(user:%d, max:%d)\n",
				__func__, pipe->desc->name, node->desc->name,
				vb->planes[i].length, size);
			return -EINVAL;
		}
	}

	return 0;
}

static int mtk_imgsys_vb2_buf_out_validate(struct vb2_buffer *vb)
{
	struct vb2_v4l2_buffer *v4l2_buf = to_vb2_v4l2_buffer(vb);

	if (v4l2_buf->field == V4L2_FIELD_ANY)
		v4l2_buf->field = V4L2_FIELD_NONE;

	if (v4l2_buf->field != V4L2_FIELD_NONE)
		return -EINVAL;

	return 0;
}

static int mtk_imgsys_vb2_meta_buf_init(struct vb2_buffer *vb)
{
	struct vb2_v4l2_buffer *b = to_vb2_v4l2_buffer(vb);
	struct mtk_imgsys_dev_buffer *dev_buf =
					mtk_imgsys_vb2_buf_to_dev_buf(vb);
	struct mtk_imgsys_pipe *pipe = vb2_get_drv_priv(vb->vb2_queue);
	struct mtk_imgsys_video_device *node =
					mtk_imgsys_vbq_to_node(vb->vb2_queue);


	INIT_LIST_HEAD(&dev_buf->list);
	INIT_LIST_HEAD(&dev_buf->iova_map_table.list);
	spin_lock_init(&dev_buf->iova_map_table.lock);

	dev_dbg(pipe->imgsys_dev->dev,
		"%s:%s:%s: buf type(%d), idx(%d), mem(%d)\n",
		__func__, pipe->desc->name, node->desc->name, b->vb2_buf.type,
		b->vb2_buf.index, b->vb2_buf.memory);

	if (vb->num_planes != 1)
		return -EINVAL;
	/* vb2 maps the attachment for vbq->dev before invoking buf_init. Its
	 * DMA cookie is an IOVA, never a physical address for phys_to_page().
	 * Both active ISP metadata users share that exact device/domain.
	 */
	dev_buf->isp_daddr[0] = vb2_dma_contig_plane_dma_addr(vb, 0);
	dev_buf->scp_daddr[0] = dev_buf->isp_daddr[0];
	if (b->vb2_buf.memory == VB2_MEMORY_MMAP)
		dev_buf->va_daddr[0] = (u64)vb2_plane_vaddr(vb, 0);

	dev_dbg(pipe->imgsys_dev->dev,
		"%s:%s: buf type(%d), idx(%d), mem(%d), p(%d) i_daddr(0x%llx), s_daddr(0x%llx), va_daddr(0x%llx)\n",
		pipe->desc->name, node->desc->name, b->vb2_buf.type,
		b->vb2_buf.index, b->vb2_buf.memory, 0,
		dev_buf->isp_daddr[0], dev_buf->scp_daddr[0],
		dev_buf->va_daddr[0]);

	return 0;
}

static int mtk_imgsys_vb2_video_buf_init(struct vb2_buffer *vb)
{
	struct vb2_v4l2_buffer *b = to_vb2_v4l2_buffer(vb);
	struct mtk_imgsys_dev_buffer *dev_buf =
					mtk_imgsys_vb2_buf_to_dev_buf(vb);
	struct mtk_imgsys_pipe *pipe = vb2_get_drv_priv(vb->vb2_queue);
	struct mtk_imgsys_video_device *node =
					mtk_imgsys_vbq_to_node(vb->vb2_queue);
	int i;

	INIT_LIST_HEAD(&dev_buf->list);
	INIT_LIST_HEAD(&dev_buf->iova_map_table.list);
	spin_lock_init(&dev_buf->iova_map_table.lock);

	dev_dbg(pipe->imgsys_dev->dev,
		"%s:%s:%s: buf type(%d), idx(%d), mem(%d)\n",
		__func__, pipe->desc->name, node->desc->name, b->vb2_buf.type,
		b->vb2_buf.index, b->vb2_buf.memory);

	for (i = 0; i < vb->num_planes; i++) {
		dev_buf->scp_daddr[i] = 0;
		dev_buf->isp_daddr[i] =	vb2_dma_contig_plane_dma_addr(vb, i);

		dev_dbg(pipe->imgsys_dev->dev,
			"%s:%s: buf type(%d), idx(%d), mem(%d), p(%d) i_daddr(0x%llx), s_daddr(0x%llx)\n",
			pipe->desc->name, node->desc->name, b->vb2_buf.type,
			b->vb2_buf.index, b->vb2_buf.memory, i,
			dev_buf->isp_daddr[i], dev_buf->scp_daddr[i]);
	}
	return 0;
}

static void mtk_imgsys_vb2_buf_finish(struct vb2_buffer *vb)
{
	struct mtk_imgsys_dev_buffer *buffer = mtk_imgsys_vb2_buf_to_dev_buf(vb);
	struct mtk_imgsys_video_device *node = mtk_imgsys_vbq_to_node(vb->vb2_queue);

	/* DONE/ERROR already unbound the object. Do not cancel a newly reused
	 * request through an old buffer's still-retained vb->request pointer.
	 */
	if (vb->req_obj.req && vb->request) {
		struct mtk_imgsys_request *req = mtk_imgsys_media_req_to_imgsys_req(vb->request);

		mtk_imgsys_request_cancel(req);
		mutex_lock(&req->job_lock);
		spin_lock(&node->buf_list_lock);
		if (!list_empty(&buffer->list))
			list_del_init(&buffer->list);
		spin_unlock(&node->buf_list_lock);
		mutex_unlock(&req->job_lock);
	} else {
		/* Core emergency reclaim may already have unbound the request.
		 * Remove list ownership without following its stale request pointer.
		 */
		spin_lock(&node->buf_list_lock);
		if (!list_empty(&buffer->list))
			list_del_init(&buffer->list);
		spin_unlock(&node->buf_list_lock);
	}
	mtk_imgsys_kva_finish(mtk_imgsys_vb2_buf_to_dev_buf(vb));
	mtk_imgsys_release_iova_table(mtk_imgsys_vb2_buf_to_dev_buf(vb));
}

static void mtk_imgsys_vb2_queue_meta_buf_cleanup(struct vb2_buffer *vb)
{
	/* vb2 owns its allocation/import DMA mapping and releases it exactly once. */
	mtk_imgsys_vb2_buf_finish(vb);
}

/* Request validation runs before buf_queue. Capture the same native queue
 * metadata before descriptor preparation; retain userspace dynamic data for
 * non-descriptor video buffers. Queue formats are fixed while buffers exist. */
static int mtk_imgsys_snapshot_buffer_metadata(
		struct mtk_imgsys_dev_buffer *dev_buf,
		const struct mtk_imgsys_video_device *node)
{
	if (!node->dev_q.dev_fmt || !node->desc)
		return -EINVAL;
	dev_buf->dev_fmt = node->dev_q.dev_fmt;
	if (is_desc_fmt(dev_buf->dev_fmt)) {
		dev_buf->fmt = node->vdev_fmt;
		dev_buf->dma_port = node->desc->dma_port;
		dev_buf->rotation = node->rotation;
		dev_buf->crop.c = node->crop;
		dev_buf->compose = node->compose;
	}
	return 0;
}

static void mtk_imgsys_vb2_buf_queue(struct vb2_buffer *vb)
{
	struct vb2_v4l2_buffer *b = to_vb2_v4l2_buffer(vb);
	struct mtk_imgsys_dev_buffer *dev_buf =
					mtk_imgsys_vb2_buf_to_dev_buf(vb);
	struct mtk_imgsys_request *req;
	struct mtk_imgsys_video_device *node =
					mtk_imgsys_vbq_to_node(vb->vb2_queue);
	struct mtk_imgsys_pipe *pipe = vb2_get_drv_priv(vb->vb2_queue);
	int buf_count;
	bool cancelled;

	if (!vb->request) {
		vb2_buffer_done(vb, VB2_BUF_STATE_ERROR);
		return;
	}
	req = mtk_imgsys_media_req_to_imgsys_req(vb->request);
	mutex_lock(&req->job_lock);
	cancelled = req->buffers_cancelled;
	if (cancelled && node->started) {
		mutex_unlock(&req->job_lock);
		vb2_buffer_done(vb, VB2_BUF_STATE_ERROR);
		return;
	}
	//get qbuf dynamic info to devbuf for desc mode(-)
#ifdef BUF_QUEUE_LOG
	dev_dbg(pipe->imgsys_dev->dev,
			"[%s] portid(%d), rotat(%d), hflip(%d), vflip(%d)\n",
			__func__,
			dev_buf->dma_port,
			dev_buf->rotation,
			dev_buf->hflip,
			dev_buf->vflip);

	for (i = 0; i < dev_buf->fmt.fmt.pix_mp.num_planes; i++) {
		dev_dbg(pipe->imgsys_dev->dev,
			"[%s] width(%d), width(%d), sizeimage(%d), bytesperline(%d)\n",
			__func__,
			dev_buf->fmt.fmt.pix_mp.width,
			dev_buf->fmt.fmt.pix_mp.height,
			dev_buf->fmt.fmt.pix_mp.plane_fmt[i].sizeimage,
			dev_buf->fmt.fmt.pix_mp.plane_fmt[i].bytesperline);
	}

	dev_dbg(pipe->imgsys_dev->dev,
		"%s:%s: buf type(%d), idx(%d), mem(%d), i_daddr(0x%llx), s_daddr(0x%llx)\n",
		req->imgsys_pipe->desc->name, node->desc->name, b->vb2_buf.type,
		b->vb2_buf.index, b->vb2_buf.memory, dev_buf->isp_daddr[0],
		dev_buf->scp_daddr[0]);
#endif
	spin_lock(&node->buf_list_lock);
	list_add_tail(&dev_buf->list, &node->buf_list);
	spin_unlock(&node->buf_list_lock);

	buf_count = atomic_dec_return(&req->buf_count);
	req->tstate.time_qreq = ktime_get_boottime_ns()/1000;
	mutex_unlock(&req->job_lock);
	if (!buf_count && !cancelled) {
		dev_dbg(pipe->imgsys_dev->dev,
			"framo_no: (%d), reqfd-%d\n",
			req->img_fparam.frameparam.frame_no, b->request_fd);
		req->tstate.req_fd = b->request_fd;
		mutex_lock(&req->imgsys_pipe->lock);
		mtk_imgsys_pipe_try_enqueue(req->imgsys_pipe);
		mutex_unlock(&req->imgsys_pipe->lock);
	}
}

static int mtk_imgsys_vb2_meta_queue_setup(struct vb2_queue *vq,
					unsigned int *num_buffers,
					unsigned int *num_planes,
					unsigned int sizes[],
					struct device *alloc_devs[])
{
	struct mtk_imgsys_video_device *node = mtk_imgsys_vbq_to_node(vq);
	unsigned int size = node->vdev_fmt.fmt.meta.buffersize;

	if (!size || (*num_planes && (*num_planes != 1 || sizes[0] < size)))
		return -EINVAL;
	if (!*num_planes) {
		*num_planes = 1;
		sizes[0] = size;
	}
	*num_buffers = clamp_val(*num_buffers, 1, VB2_MAX_FRAME);
	return 0;
}

static int mtk_imgsys_vb2_video_queue_setup(struct vb2_queue *vq,
					 unsigned int *num_buffers,
					 unsigned int *num_planes,
					 unsigned int sizes[],
					 struct device *alloc_devs[])
{
	struct mtk_imgsys_video_device *node = mtk_imgsys_vbq_to_node(vq);
	const struct v4l2_pix_format_mplane *fmt = &node->vdev_fmt.fmt.pix_mp;
	unsigned int i;

	if (!fmt->num_planes || fmt->num_planes > VIDEO_MAX_PLANES ||
	    (*num_planes && *num_planes != fmt->num_planes))
		return -EINVAL;
	for (i = 0; i < fmt->num_planes; i++)
		if (!fmt->plane_fmt[i].sizeimage ||
		    (*num_planes && sizes[i] < fmt->plane_fmt[i].sizeimage))
			return -EINVAL;
	if (!*num_planes) {
		*num_planes = fmt->num_planes;
		for (i = 0; i < *num_planes; i++)
			sizes[i] = fmt->plane_fmt[i].sizeimage;
	}
	*num_buffers = clamp_val(*num_buffers, 1, VB2_MAX_FRAME);
	return 0;
}

static void mtk_imgsys_return_all_buffers(struct mtk_imgsys_pipe *pipe,
				       struct mtk_imgsys_video_device *node,
				       enum vb2_buffer_state state)
{
	struct mtk_imgsys_dev_buffer *buffer, *next;
	struct mtk_imgsys_request *req;

	dev_dbg(pipe->imgsys_dev->dev, "%s: returning queued buffers\n", __func__);

	for (;;) {
		spin_lock(&node->buf_list_lock);
		if (list_empty(&node->buf_list)) {
			spin_unlock(&node->buf_list_lock);
			break;
		}
		buffer = list_first_entry(&node->buf_list, struct mtk_imgsys_dev_buffer, list);
		req = mtk_imgsys_media_req_to_imgsys_req(buffer->vbb.vb2_buf.request);
		media_request_get(&req->req);
		spin_unlock(&node->buf_list_lock);

		/* Serialize cancellation against descriptor parsing and completion.
		 * Rescan after taking the mutex: the originally observed buffer may
		 * already have been returned by the normal completion path.
		 */
		if (state != VB2_BUF_STATE_QUEUED)
			mtk_imgsys_request_cancel(req);
		mutex_lock(&req->job_lock);
		spin_lock(&node->buf_list_lock);
		list_for_each_entry_safe(buffer, next, &node->buf_list, list) {
			if (buffer->vbb.vb2_buf.request != &req->req)
				continue;
			list_del_init(&buffer->list);
			if (state == VB2_BUF_STATE_QUEUED)
				atomic_inc(&req->buf_count);
			vb2_buffer_done(&buffer->vbb.vb2_buf, state);
		}
		spin_unlock(&node->buf_list_lock);
		mutex_unlock(&req->job_lock);
		media_request_put(&req->req);
	}
}

static bool mtk_imgsys_node_cancelled(struct mtk_imgsys_video_device *node)
{
	struct mtk_imgsys_dev_buffer *buffer;
	bool cancelled = false;

	spin_lock(&node->buf_list_lock);
	list_for_each_entry(buffer, &node->buf_list, list) {
		struct mtk_imgsys_request *req = mtk_imgsys_media_req_to_imgsys_req(
			buffer->vbb.vb2_buf.request);

		if (READ_ONCE(req->buffers_cancelled)) {
			cancelled = true;
			break;
		}
	}
	spin_unlock(&node->buf_list_lock);
	return cancelled;
}

static int mtk_imgsys_vb2_start_streaming(struct vb2_queue *vq,
							unsigned int count)
{
	struct mtk_imgsys_pipe *pipe = vb2_get_drv_priv(vq);
	struct mtk_imgsys_video_device *node = mtk_imgsys_vbq_to_node(vq);
	int ret;

	dev_dbg(pipe->imgsys_dev->dev, "%s: %u buffers at start\n", __func__, count);
	mutex_lock(&pipe->imgsys_dev->mdev.graph_mutex);
	mutex_lock(&pipe->lock);
	if (node->started) {
		mutex_unlock(&pipe->lock);
		mutex_unlock(&pipe->imgsys_dev->mdev.graph_mutex);
		return 0;
	}
	/* buf_queue cannot return ERROR before a start callback that may fail:
	 * core requires every owned buffer back as QUEUED on that path.
	 */
	if (mtk_imgsys_node_cancelled(node)) {
		ret = -ECANCELED;
		goto fail;
	}
	if (!(node->flags & MEDIA_LNK_FL_ENABLED)) {
		ret = -ENOLINK;
		goto fail;
	}
	if (pipe->draining || pipe->imgsys_dev->connection_uncertain ||
	    pipe->nodes_streaming >= pipe->nodes_enabled) {
		ret = -EBUSY;
		goto fail;
	}
	if (!pipe->nodes_streaming) {
		ret = __media_pipeline_start(&node->vdev.entity.pads[0], &pipe->pipeline);
		if (ret)
			goto fail;
		pipe->pipeline_started = true;
	}
	pipe->nodes_streaming++;
	if (pipe->nodes_streaming == pipe->nodes_enabled) {
		ret = v4l2_subdev_call(&pipe->subdev, video, s_stream, 1);
		if (ret < 0) {
			pipe->nodes_streaming--;
			if (!pipe->nodes_streaming && pipe->pipeline_started) {
				__media_pipeline_stop(&node->vdev.entity.pads[0]);
				pipe->pipeline_started = false;
			}
			goto fail;
		}
	}
	node->started = true;
	/* buf_queue ran before this callback. Its complete jobs need a kick. */
	mtk_imgsys_pipe_try_enqueue(pipe);
	mutex_unlock(&pipe->lock);
	mutex_unlock(&pipe->imgsys_dev->mdev.graph_mutex);
	return 0;
fail:
	mutex_unlock(&pipe->lock);
	mutex_unlock(&pipe->imgsys_dev->mdev.graph_mutex);
	mtk_imgsys_return_all_buffers(pipe, node, VB2_BUF_STATE_QUEUED);
	return ret;
}

static void mtk_imgsys_vb2_stop_streaming(struct vb2_queue *vq)
{
	struct mtk_imgsys_pipe *pipe = vb2_get_drv_priv(vq);
	struct mtk_imgsys_video_device *node = mtk_imgsys_vbq_to_node(vq);
	int ret;

	mutex_lock(&pipe->imgsys_dev->mdev.graph_mutex);
	mutex_lock(&pipe->lock);
	if (node->started) {
		if (pipe->streaming || pipe->draining) {
			/* 6.12 commits s_stream_enabled=false even if stop fails.
			 * A draining retry must reach hardware, not the wrapper's
			 * already-stopped fast path. The first stop owns the wrapper.
			 */
			if (pipe->streaming)
				ret = v4l2_subdev_call(&pipe->subdev, video, s_stream, 0);
			else
				ret = mtk_imgsys_hw_streamoff(pipe);
			if (ret)
				dev_info(pipe->imgsys_dev->dev, "%s: streamoff failed %d\n",
					__func__, ret);
		}
		node->started = false;
		pipe->nodes_streaming--;
		if (!pipe->nodes_streaming && pipe->pipeline_started) {
			__media_pipeline_stop(&node->vdev.entity.pads[0]);
			pipe->pipeline_started = false;
		}
	}
	mutex_unlock(&pipe->lock);
	mutex_unlock(&pipe->imgsys_dev->mdev.graph_mutex);
	mtk_imgsys_return_all_buffers(pipe, node, VB2_BUF_STATE_ERROR);
}

static void mtk_imgsys_vb2_request_complete(struct vb2_buffer *vb)
{
	struct mtk_imgsys_video_device *node = mtk_imgsys_vbq_to_node(vb->vb2_queue);
	struct media_request *request = vb->req_obj.req;

	if (!request)
		return;
	media_request_get(request);
	mtk_imgsys_request_cancel(mtk_imgsys_media_req_to_imgsys_req(request));
	v4l2_ctrl_request_complete(request, &node->ctrl_handler);
	media_request_put(request);
}

static int mtk_imgsys_videoc_querycap(struct file *file, void *fh,
				   struct v4l2_capability *cap)
{
	struct mtk_imgsys_pipe *pipe = video_drvdata(file);

	strscpy(cap->driver, pipe->desc->name,
		sizeof(cap->driver));
	strscpy(cap->card, pipe->desc->name,
		sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info),
		 "platform:%s", dev_name(pipe->imgsys_dev->mdev.dev));

	return 0;
}

static int mtk_imgsys_videoc_try_fmt(struct file *file, void *fh,
				  struct v4l2_format *f)
{
	struct mtk_imgsys_pipe *pipe = video_drvdata(file);
	struct mtk_imgsys_video_device *node = mtk_imgsys_file_to_node(file);
	const struct mtk_imgsys_dev_format *dev_fmt;
	struct v4l2_format try_fmt;

	memset(&try_fmt, 0, sizeof(try_fmt));

	dev_fmt = mtk_imgsys_pipe_find_fmt(pipe, node,
					f->fmt.pix_mp.pixelformat);
	if (!dev_fmt) {
		dev_fmt = &node->desc->fmts[node->desc->default_fmt_idx];
		dev_dbg(pipe->imgsys_dev->dev,
			"%s:%s:%s: dev_fmt(%d) not found, use default(%d)\n",
			__func__, pipe->desc->name, node->desc->name,
			f->fmt.pix_mp.pixelformat, dev_fmt->format);
	}

	mtk_imgsys_pipe_try_fmt(pipe, node, &try_fmt, f, dev_fmt);
	*f = try_fmt;

	return 0;
}

static int mtk_imgsys_videoc_g_fmt(struct file *file, void *fh,
				struct v4l2_format *f)
{
	struct mtk_imgsys_video_device *node = mtk_imgsys_file_to_node(file);

	*f = node->vdev_fmt;

	return 0;
}

static int mtk_imgsys_videoc_s_fmt(struct file *file, void *fh,
				struct v4l2_format *f)
{
	struct mtk_imgsys_video_device *node = mtk_imgsys_file_to_node(file);
	struct mtk_imgsys_pipe *pipe = video_drvdata(file);
	const struct mtk_imgsys_dev_format *dev_fmt;

	if (pipe->streaming || vb2_is_busy(&node->dev_q.vbq))
		return -EBUSY;

	dev_fmt = mtk_imgsys_pipe_find_fmt(pipe, node,
					f->fmt.pix_mp.pixelformat);
	if (!dev_fmt) {
		dev_fmt = &node->desc->fmts[node->desc->default_fmt_idx];
		dev_dbg(pipe->imgsys_dev->dev,
			"%s:%s:%s: dev_fmt(%d) not found, use default(%d)\n",
			__func__, pipe->desc->name, node->desc->name,
			f->fmt.pix_mp.pixelformat, dev_fmt->format);
	}

	memset(&node->vdev_fmt, 0, sizeof(node->vdev_fmt));

	mtk_imgsys_pipe_try_fmt(pipe, node, &node->vdev_fmt, f, dev_fmt);
	*f = node->vdev_fmt;

	node->dev_q.dev_fmt = dev_fmt;
	node->vdev_fmt = *f;
	node->crop.left = 0; /* reset crop setting of nodes */
	node->crop.top = 0;
	node->crop.width = f->fmt.pix_mp.width;
	node->crop.height = f->fmt.pix_mp.height;
	node->compose.left = 0;
	node->compose.top = 0;
	node->compose.width = f->fmt.pix_mp.width;
	node->compose.height = f->fmt.pix_mp.height;

	return 0;
}

static int mtk_imgsys_videoc_enum_framesizes(struct file *file, void *priv,
					  struct v4l2_frmsizeenum *sizes)
{
	struct mtk_imgsys_pipe *pipe = video_drvdata(file);
	struct mtk_imgsys_video_device *node = mtk_imgsys_file_to_node(file);
	const struct mtk_imgsys_dev_format *dev_fmt;

	dev_fmt = mtk_imgsys_pipe_find_fmt(pipe, node, sizes->pixel_format);

	if (!dev_fmt || sizes->index)
		return -EINVAL;

	sizes->type = node->desc->frmsizeenum->type;
	sizes->stepwise.max_width =
		node->desc->frmsizeenum->stepwise.max_width;
	sizes->stepwise.min_width =
		node->desc->frmsizeenum->stepwise.min_width;
	sizes->stepwise.max_height =
		node->desc->frmsizeenum->stepwise.max_height;
	sizes->stepwise.min_height =
		node->desc->frmsizeenum->stepwise.min_height;
	sizes->stepwise.step_height =
		node->desc->frmsizeenum->stepwise.step_height;
	sizes->stepwise.step_width =
		node->desc->frmsizeenum->stepwise.step_width;

	return 0;
}

static int mtk_imgsys_videoc_enum_fmt(struct file *file, void *fh,
				   struct v4l2_fmtdesc *f)
{
	struct mtk_imgsys_video_device *node = mtk_imgsys_file_to_node(file);

	if (f->index >= node->desc->num_fmts)
		return -EINVAL;

	strscpy(f->description, node->desc->description,
		sizeof(f->description));
	f->pixelformat = node->desc->fmts[f->index].format;
	f->flags = 0;

	return 0;
}

static int mtk_imgsys_meta_enum_format(struct file *file, void *fh,
				    struct v4l2_fmtdesc *f)
{
	struct mtk_imgsys_video_device *node = mtk_imgsys_file_to_node(file);

	if (f->index > 0)
		return -EINVAL;

	strscpy(f->description, node->desc->description,
		sizeof(f->description));

	f->pixelformat = node->vdev_fmt.fmt.meta.dataformat;
	f->flags = 0;

	return 0;
}

static int mtk_imgsys_videoc_g_meta_fmt(struct file *file, void *fh,
				     struct v4l2_format *f)
{
	struct mtk_imgsys_video_device *node = mtk_imgsys_file_to_node(file);
	*f = node->vdev_fmt;

	return 0;
}

static int mtk_imgsys_videoc_s_meta_fmt(struct file *file, void *fh,
				     struct v4l2_format *f)
{
	struct mtk_imgsys_video_device *node = mtk_imgsys_file_to_node(file);
	struct mtk_imgsys_pipe *pipe = video_drvdata(file);
	const struct mtk_imgsys_dev_format *dev_fmt;

	if (pipe->streaming || vb2_is_busy(&node->dev_q.vbq))
		return -EBUSY;

	dev_fmt = mtk_imgsys_pipe_find_fmt(pipe, node,
						f->fmt.meta.dataformat);

		if (!dev_fmt) {
			dev_fmt =
				&node->desc->fmts[node->desc->default_fmt_idx];
			dev_info(pipe->imgsys_dev->dev,
				"%s:%s:%s: dev_fmt(%d) not found, use default(%d)\n",
				__func__, pipe->desc->name, node->desc->name,
				f->fmt.meta.dataformat, dev_fmt->format);
		}

	memset(&node->vdev_fmt, 0, sizeof(node->vdev_fmt));

	f->fmt.meta.dataformat = dev_fmt->format;

	if (dev_fmt->buffer_size <= 0) {
		dev_dbg(pipe->imgsys_dev->dev,
			"%s: Invalid meta buf size(%u), use default(%u)\n",
			pipe->desc->name, dev_fmt->buffer_size,
			MTK_DIP_DEV_META_BUF_DEFAULT_SIZE);

		f->fmt.meta.buffersize =
			MTK_DIP_DEV_META_BUF_DEFAULT_SIZE;
	} else {
		f->fmt.meta.buffersize = dev_fmt->buffer_size;
	}

	node->dev_q.dev_fmt = dev_fmt;
	node->vdev_fmt = *f;

	return 0;
}


static int mtk_imgsys_video_device_s_ctrl(struct v4l2_ctrl *ctrl)
{
	struct mtk_imgsys_video_device *node =
		container_of(ctrl->handler,
			     struct mtk_imgsys_video_device, ctrl_handler);

	if (ctrl->id != V4L2_CID_ROTATE) {
		pr_debug("[%s] doesn't support ctrl(%d)\n",
			 node->desc->name, ctrl->id);
		return -EINVAL;
	}

	node->rotation = ctrl->val;

	return 0;
}

static int mtk_imgsys_vidioc_qbuf(struct file *file, void *priv,
				  struct v4l2_buffer *buf)
{
	struct mtk_imgsys_pipe *pipe = video_drvdata(file);
	struct mtk_imgsys_video_device *node = mtk_imgsys_file_to_node(file);
	struct vb2_queue *q = &node->dev_q.vbq;
	struct vb2_buffer *vb;
	struct mtk_imgsys_dev_buffer *dev_buf;
	struct buf_info dyn_buf_info;
	int ret = 0, i = 0;
	unsigned long user_ptr = 0;
	struct mtk_imgsys_request *imgsys_req;
	struct media_request *req;
#ifndef USE_V4L2_FMT
	struct v4l2_plane_pix_format *vfmt;
	struct plane_pix_format *bfmt;
#endif
	/* This hook runs before vb2's normal index/plane/request validation. */
	vb = vb2_get_buffer(q, buf->index);
	if (!vb || !vb->num_planes || vb->num_planes > VIDEO_MAX_PLANES ||
	    buf->type != q->type || buf->memory != q->memory ||
	    vb->state != VB2_BUF_STATE_DEQUEUED)
		return -EINVAL;
	if (!(buf->flags & V4L2_BUF_FLAG_REQUEST_FD))
		return -EBADR;
	if (V4L2_TYPE_IS_MULTIPLANAR(buf->type) &&
	    (!buf->m.planes || !buf->length || buf->length < vb->num_planes ||
	     buf->length > VIDEO_MAX_PLANES))
		return -EINVAL;
	dev_buf = mtk_imgsys_vb2_buf_to_dev_buf(vb);

	//support dynamic change size&fmt for std mode flow
	req = media_request_get_by_fd(&pipe->imgsys_dev->mdev, buf->request_fd);
	if (IS_ERR(req))
		return PTR_ERR(req);
	imgsys_req = mtk_imgsys_media_req_to_imgsys_req(req);
	mutex_lock(&imgsys_req->job_lock);
	if (imgsys_req->job_owner || atomic_read(&imgsys_req->callback_refs)) {
		mutex_unlock(&imgsys_req->job_lock);
		media_request_put(req);
		return -EBUSY;
	}
	imgsys_req->tstate.time_qbuf = ktime_get_boottime_ns()/1000;
	mutex_unlock(&imgsys_req->job_lock);
	media_request_put(req);
	/* Start from a validated queue format, including its plane count. */
	dev_buf->fmt = node->vdev_fmt;
	if (V4L2_TYPE_IS_MULTIPLANAR(buf->type) &&
	    !is_desc_fmt(node->dev_q.dev_fmt)) {
		user_ptr =
			(((unsigned long)(buf->m.planes[0].reserved[0]) << 32) |
			((unsigned long)buf->m.planes[0].reserved[1]));

		if (user_ptr) {
			ret = copy_from_user(&dyn_buf_info,
						   (void *)(size_t)user_ptr,
						   sizeof(struct buf_info));
			if (ret != 0) {
				dev_dbg(pipe->imgsys_dev->dev,
					"[%s]%s:%s:copy_from_user fail !!!\n",
					__func__,
					pipe->desc->name, node->desc->name);
				return -EFAULT;
			}
			if (!mtk_imgsys_pipe_find_fmt(pipe, node,
					dyn_buf_info.fmt.fmt.pix_mp.pixelformat) ||
			    dyn_buf_info.fmt.fmt.pix_mp.width < node->desc->frmsizeenum->stepwise.min_width ||
			    dyn_buf_info.fmt.fmt.pix_mp.width > node->desc->frmsizeenum->stepwise.max_width ||
			    dyn_buf_info.fmt.fmt.pix_mp.height < node->desc->frmsizeenum->stepwise.min_height ||
			    dyn_buf_info.fmt.fmt.pix_mp.height > node->desc->frmsizeenum->stepwise.max_height)
				return -EINVAL;
#ifdef USE_V4L2_FMT
			if (dyn_buf_info.fmt.fmt.pix_mp.num_planes != node->vdev_fmt.fmt.pix_mp.num_planes)
				return -EINVAL;
			dev_buf->fmt.fmt.pix_mp = dyn_buf_info.fmt.fmt.pix_mp;
#else
			dev_buf->fmt.fmt.pix_mp.width =
					dyn_buf_info.fmt.fmt.pix_mp.width;
			dev_buf->fmt.fmt.pix_mp.height =
					dyn_buf_info.fmt.fmt.pix_mp.height;
			dev_buf->fmt.fmt.pix_mp.pixelformat =
					dyn_buf_info.fmt.fmt.pix_mp.pixelformat;
			for (i = 0; i < IMGBUF_MAX_PLANES; i++) {
				vfmt = &dev_buf->fmt.fmt.pix_mp.plane_fmt[i];
				bfmt =
				&dyn_buf_info.fmt.fmt.pix_mp.plane_fmt[i];
				vfmt->sizeimage = bfmt->sizeimage;
				vfmt->bytesperline = bfmt->bytesperline;
			}
#endif
			dev_buf->crop = dyn_buf_info.crop;
			/* dev_buf->compose = dyn_buf_info.compose; */
			dev_buf->rotation = dyn_buf_info.rotation;
			dev_buf->hflip = dyn_buf_info.hflip;
			dev_buf->vflip = dyn_buf_info.vflip;

			dev_dbg(pipe->imgsys_dev->dev,
					"[%s] portid(%d), rotat(%d), hflip(%d), vflip(%d)\n",
					__func__,
					dev_buf->dma_port,
					dev_buf->rotation,
					dev_buf->hflip,
					dev_buf->vflip);

			for (i = 0;
				i < dev_buf->fmt.fmt.pix_mp.num_planes; i++) {
				dev_dbg(pipe->imgsys_dev->dev,
					"[%s] width(%d), width(%d), sizeimage(%d), bytesperline(%d)\n",
					__func__,
					dev_buf->fmt.fmt.pix_mp.width,
					dev_buf->fmt.fmt.pix_mp.width,
			dev_buf->fmt.fmt.pix_mp.plane_fmt[i].sizeimage,
			dev_buf->fmt.fmt.pix_mp.plane_fmt[i].bytesperline);
			}
		} else {
			dev_dbg(pipe->imgsys_dev->dev,
				"[%s]%s: stdmode videonode(%s) qbuf bufinfo(reserved) is null!\n",
				__func__, pipe->desc->name, node->desc->name);
			/*
			 * update fiexd pipeline node info for update devbuf
			 * lately
			 */
			{
				dev_buf->fmt = node->vdev_fmt;
				dev_buf->dma_port = node->desc->dma_port;
				dev_buf->rotation = node->rotation;
				dev_buf->crop.c = node->crop;
				dev_buf->compose = node->compose;
			}
		}
	} else {
		dev_dbg(pipe->imgsys_dev->dev,
			"[%s]%s:%s: no need to cache bufinfo,videonode fmt is DESC or SingleDevice(%d)!\n",
			__func__,
			pipe->desc->name,
			node->desc->name,
			node->dev_q.dev_fmt->format);
	}
	if ((node->desc->id == MTK_IMGSYS_VIDEO_NODE_ID_CTRLMETA_OUT) ||
		(node->desc->id == MTK_IMGSYS_VIDEO_NODE_ID_TUNING_OUT)) {
		dev_buf->dataofst = buf->reserved2;
	} else {
		if (!V4L2_TYPE_IS_MULTIPLANAR(buf->type))
			return -EINVAL;
		dev_buf->dataofst = buf->m.planes[0].reserved[2];
	}

	ret =  vb2_ioctl_qbuf(file, priv, buf);
	if (ret != 0) {
		pr_info("[%s] %s:%s: vb2_ioctl_qbuf fail\n",
			__func__,
			pipe->desc->name, node->desc->name);
		return ret;
	}

	return ret;
}

static bool get_user_by_file(struct file *filp, struct mtk_imgsys_user **user)
{
	bool found = false;
	struct mtk_imgsys_pipe *pipe = video_drvdata(filp);
	struct mtk_imgsys_dev *imgsys_dev = pipe->imgsys_dev;

	mutex_lock(&imgsys_dev->imgsys_users.user_lock);
	list_for_each_entry((*user), &imgsys_dev->imgsys_users.list, entry) {
		if ((*user) == NULL)
			continue;

		if ((*user)->fh == filp->private_data) {
			found = true;
			pr_debug("%s: user(%p) found! id(%d)", __func__, (*user),
				(*user)->id);
			break;
		}
	}
	mutex_unlock(&imgsys_dev->imgsys_users.user_lock);
	return found;
}

#ifdef BATCH_MODE_V3
static int mtkdip_ioc_dqbuf(struct file *filp, void *arg)
{
	struct mtk_imgsys_user *user = NULL;
	int ret = 0;

	if (!get_user_by_file(filp, &user))
		return -EINVAL;

	if (list_empty(&user->done_list)
	    && user->state == DIP_STATE_STREAMON) {
		pr_info("%s: list empty, wait", __func__);

		ret = wait_event_interruptible(user->done_wq,
						!list_empty(&user->done_list)
					|| user->state != DIP_STATE_STREAMON);
	}

	if (ret == 0) {
		struct frame_param_pack *pack = (struct frame_param_pack *)arg;
		struct done_frame_pack *dp;
		unsigned long flags;

		spin_lock_irqsave(&user->lock, flags);
		if (user->state == DIP_STATE_STREAMON &&
			(!list_empty(&user->done_list) && user->dqdonestate)) {
			dp = list_first_entry(&user->done_list,
				struct done_frame_pack, done_entry);
			list_del(&dp->done_entry);
			memcpy(pack, &dp->pack,
			       sizeof(struct frame_param_pack));
			vfree(dp);
		}
		spin_unlock_irqrestore(&user->lock, flags);

		pr_info(
		"[dip-drv][j.deque] user(%d) deque success! frame_pack=(num_frames(%d), seq_no(%llx), cookie(%x))\n",
		user->id, pack->num_frames, pack->seq_num, pack->cookie);
	}

	return ret;
}

static void mtkdip_save_pack(struct frame_param_pack *pack,
			    struct mtk_imgsys_request *imgsys_req)
{
	imgsys_req->done_pack = vzalloc(sizeof(struct done_frame_pack),
				     GFP_KERNEL);
	memcpy(&imgsys_req->done_pack->pack, pack,
	       sizeof(struct frame_param_pack));


}

static int mtkdip_fill_req(struct mtk_imgsys_dev *imgsys_dev,
			      struct mtk_imgsys_request *req,
			      struct frame_param_pack *pack,
			      struct mtk_imgsys_user *user)
{
	int i, ret;
	struct img_ipi_frameparam *packed_frame = pack->frame_params;

	req->unprocessed_count = pack->num_frames;
	for (i = 0; i < req->unprocessed_count; i++) {
		struct mtk_imgsys_hw_subframe *subframe;
		struct img_ipi_frameparam *frame, *prev_frame;

		/**
		 * Note: subframe->buffer is tile buffer,
		 *       subframe->frameparam is img_ipi_frameparam
		 *       we set offset in scp_daddr for user daemon access
		 */

		subframe = imgsys_working_buf_alloc_helper(imgsys_dev);
		if (subframe == NULL) {
			pr_info("%s: Failed to allocate subframe(%p), free(%d),used(%d)\n",
				__func__,
				subframe,
				imgsys_dev->imgsys_freebufferlist.cnt,
				imgsys_dev->imgsys_usedbufferlist.cnt);
			ret = wait_event_interruptible(user->enque_wq,
				imgsys_working_buf_alloc_helper(imgsys_dev));
			return ret;
		}

		frame = (struct img_ipi_frameparam *)subframe->frameparam.vaddr;

		if (i == 0) {
			struct img_sw_addr *ipi_addr;

			ipi_addr = &req->img_fparam.frameparam.self_data;
			ipi_addr->va = (u64)subframe->frameparam.vaddr;
			ipi_addr->pa = (u32)subframe->frameparam.scp_daddr
					- imgsys_dev->working_buf_mem_scp_daddr;
		}

		copy_from_user((void *)subframe->frameparam.vaddr,
				       (void *)packed_frame,
				       sizeof(struct img_ipi_frameparam));

		spin_lock(&imgsys_dev->imgsys_usedbufferlist.lock);
		list_del(&subframe->list_entry);
		imgsys_dev->imgsys_usedbufferlist.cnt--;
		spin_unlock(&imgsys_dev->imgsys_usedbufferlist.lock);

		spin_lock(&req->working_buf_list.lock);
		list_add_tail(&subframe->list_entry,
			      &req->working_buf_list.list);
		req->working_buf_list.cnt++;
		spin_unlock(&req->working_buf_list.lock);

		frame->framepack_buf_va = (u64)subframe->frameparam.vaddr;

		/* Use our own tuning buffer */
		frame->tuning_data.iova = subframe->tuning_buf.isp_daddr;
		frame->tuning_data.present = ((struct img_ipi_frameparam *)
				frame->framepack_buf_va)->tuning_data.present;
		frame->tuning_data.pa = subframe->tuning_buf.scp_daddr
					- imgsys_dev->working_buf_mem_scp_daddr;
		frame->tuning_data.va = (u64)subframe->tuning_buf.vaddr
			- (u64)mtk_hcp_get_reserve_mem_virt(DIP_MEM_FOR_HW_ID);
		memset(subframe->tuning_buf.vaddr, 0, DIP_TUNING_SZ);
		dev_dbg(imgsys_dev->dev,
			"packed_frame->tuning_data.present:0x%llx, idx(%d), f_no(%d), in(%d), out(%d)\n",
			frame->tuning_data.present,
			frame->index, frame->frame_no,
			frame->num_inputs, frame->num_outputs);

		if (frame->tuning_data.present)
			copy_from_user(subframe->tuning_buf.vaddr,
			       (void *)frame->tuning_data.present,
			       DIP_TUNING_SZ);

		memset(subframe->buffer.vaddr, 0, DIP_SUB_FRM_SZ);

		frame->config_data.va = (u64)subframe->config_data.vaddr;
		frame->config_data.pa = subframe->config_data.scp_daddr
					- imgsys_dev->working_buf_mem_scp_daddr;
		frame->config_data.offset = (u64)subframe->config_data.vaddr
			- (u64)mtk_hcp_get_reserve_mem_virt(DIP_MEM_FOR_HW_ID);
		memset(subframe->config_data.vaddr, 0, DIP_COMP_SZ);

		/* fill the current buffer address in the previous frame */
		if (i > 0 && i < (req->unprocessed_count)) {

			/**
			 * we send offset of the frameparam to user space
			 */
			prev_frame->dip_param.next_frame =
					subframe->frameparam.scp_daddr
					- imgsys_dev->working_buf_mem_scp_daddr;
			dev_dbg(imgsys_dev->dev, "next_frame offset:%x\n",
				 prev_frame->dip_param.next_frame);
		}

		prev_frame = frame;

		if (i == (req->unprocessed_count - 1))
			prev_frame->dip_param.next_frame = 0;

		/* Get next frame in the frame_param_pack */
		packed_frame++;
	}
	return 0;
}

static void init_buffer_list(struct mtk_imgsys_hw_working_buf_list *list)
{
	INIT_LIST_HEAD(&list->list);
	spin_lock_init(&list->lock);
	list->cnt = 0;
}

static int mtkdip_ioc_qbuf(struct file *filp, void *arg)
{
	struct mtk_imgsys_user *user = NULL;
	struct mtk_imgsys_pipe *pipe = video_drvdata(filp);
	struct mtk_imgsys_dev *imgsys_dev = pipe->imgsys_dev;
	struct mtk_imgsys_request *imgsys_req;
	struct frame_param_pack *pack = (struct frame_param_pack *)arg;
	int ret = 0;
	unsigned long flag;

	ret = get_user_by_file(filp, &user);
	if (!ret) {
		pr_info("%s: cannot find user\n", __func__);
		return -EINVAL;
	}

	if (user->state != DIP_STATE_STREAMON) {
		pr_info("%s: cannot queue buffer before streamon\n", __func__);
		return -EINVAL;
	}

	// generate mtk dip request, with pipe and id
	imgsys_req = vzalloc(sizeof(*imgsys_req), GFP_KERNEL);
	if (!imgsys_req) {
		ret = -ENOMEM;
		pr_info("%s: Failed to allocate dip request\n", __func__);
		return ret;
	}
	imgsys_req->imgsys_pipe = pipe;
	imgsys_req->id = mtk_imgsys_pipe_next_job_id_batch_mode(pipe, user->id);
	init_buffer_list(&imgsys_req->working_buf_list);
	init_buffer_list(&imgsys_req->scp_done_list);
	init_buffer_list(&imgsys_req->runner_done_list);
	init_buffer_list(&imgsys_req->mdp_done_list);

	if (!mtk_imgsys_can_enqueue(imgsys_dev, pack->num_frames)) {
		ret = wait_event_interruptible(user->enque_wq,
			mtk_imgsys_can_enqueue(imgsys_dev, pack->num_frames));
		if (ret == -ERESTARTSYS) {
			pr_info("%s: interrupted by a signal!\n", __func__);
			return ret;
		}
	}

	// put frame parameter in mtk dip request
	ret = mtkdip_fill_req(imgsys_dev, imgsys_req, pack, user);
	if (ret) {
		pr_info("%s: Failed to fill dip request\n", __func__);
		return ret;
	}
	mtkdip_save_pack(pack, imgsys_req);
	imgsys_req->is_batch_mode = 1;
	// add job to pipe->pipe_job_running_list
	spin_lock_irqsave(&pipe->running_job_lock, flag);
	list_add_tail(&imgsys_req->list, &pipe->pipe_job_running_list);
	pipe->num_jobs++;
	spin_unlock_irqrestore(&pipe->running_job_lock, flag);

	mtk_imgsys_hw_enqueue(imgsys_dev, imgsys_req);
	return 0;
}

static int mtkdip_ioc_streamon(struct file *filp)
{
	struct mtk_imgsys_user *user = NULL;
	struct mtk_imgsys_pipe *pipe = NULL;
	int ret = 0;

	ret = get_user_by_file(filp, &user);
	if (!ret) {
		pr_info("%s: cannot find user\n", __func__);
		return -EINVAL;
	}
	pr_info("%s: id(%d)\n", __func__, user->id);
	pipe = video_drvdata(filp);
	ret = mtk_imgsys_hw_streamon(pipe);
	if (ret == 0) {
		unsigned long flags;

		spin_lock_irqsave(&user->lock, flags);
		user->state = DIP_STATE_STREAMON;
		user->dqdonestate = false;
		spin_unlock_irqrestore(&user->lock, flags);
	}
	return ret;
}

static int mtkdip_ioc_streamoff(struct file *filp)
{
	struct mtk_imgsys_user *user = NULL;
	struct mtk_imgsys_pipe *pipe = NULL;
	int ret = 0;

	ret = get_user_by_file(filp, &user);
	if (!ret) {
		pr_info("%s: cannot find user\n", __func__);
		return -EINVAL;
	}
	pr_info("%s: id(%d)\n", __func__, user->id);
	pipe = video_drvdata(filp);

	ret = mtk_imgsys_hw_streamoff(pipe);
	if (ret == 0) {
		struct done_frame_pack *dp;
		unsigned long flags;

		spin_lock_irqsave(&user->lock, flags);
		list_for_each_entry(dp, &user->done_list, done_entry) {
			list_del(&dp->done_entry);
			vfree(dp);
		}
		user->state = DIP_STATE_STREAMOFF;
		user->dqdonestate = false;
		spin_unlock_irqrestore(&user->lock, flags);
		wake_up_all(&user->done_wq);
	}

	return ret;
}

static int mtkdip_ioc_g_reg_size(struct file *filp, void *arg)
{
	struct mtk_imgsys_user *user = NULL;
	struct mtk_imgsys_pipe *pipe = NULL;
	struct mtk_imgsys_dev *imgsys_dev = NULL;
	int ret = 0;
	int *reg_size = (int *)arg;

	ret = get_user_by_file(filp, &user);
	if (!ret) {
		pr_info("%s: cannot find user\n", __func__);
		return -EINVAL;
	}
	pr_info("%s: id(%d)\n", __func__, user->id);
	pipe = video_drvdata(filp);
	imgsys_dev = pipe->imgsys_dev;
	*reg_size = imgsys_dev->reg_table_size;

	return 0;
}

static int mtkdip_ioc_g_isp_version(struct file *filp, void *arg)
{
	struct mtk_imgsys_user *user = NULL;
	struct mtk_imgsys_pipe *pipe = NULL;
	struct mtk_imgsys_dev *imgsys_dev = NULL;
	int ret = 0;
	int *isp_version = (int *)arg;

	ret = get_user_by_file(filp, &user);
	if (!ret) {
		pr_info("%s: cannot find user\n", __func__);
		return -EINVAL;
	}
	pr_info("%s: id(%d)\n", __func__, user->id);
	pipe = video_drvdata(filp);
	imgsys_dev = pipe->imgsys_dev;
	*isp_version = imgsys_dev->isp_version;
	return 0;
}

static int mtkdip_ioc_set_user_enum(struct file *filp, void *arg)
{
	int ret = 0;
	struct mtk_imgsys_user *user;

	ret = get_user_by_file(filp, &user);
	if (!ret) {
		pr_info("%s: cannot find user\n", __func__);
		return -EINVAL;
	}

	user->user_enum = *(int *)arg;
	pr_info("%s: id(%d) user_enum(%d)\n", __func__,
		user->id, user->user_enum);
	return 0;

}

long mtk_imgsys_vidioc_default(struct file *file, void *fh,
			   bool valid_prio, unsigned int cmd, void *arg)
{
	struct v4l2_fh *handle = fh;

	pr_debug("%s cmd: %d handle: %p\n", __func__, cmd, handle);

	switch (cmd) {
	case MTKDIP_IOC_QBUF:
		return mtkdip_ioc_qbuf(file, arg);
	case MTKDIP_IOC_DQBUF:
		return mtkdip_ioc_dqbuf(file, arg);
	case MTKDIP_IOC_STREAMON:
		return mtkdip_ioc_streamon(file);
	case MTKDIP_IOC_STREAMOFF:
		return mtkdip_ioc_streamoff(file);
	case MTKDIP_IOC_G_REG_SIZE:
		return mtkdip_ioc_g_reg_size(file, arg);
	case MTKDIP_IOC_G_ISP_VERSION:
		return mtkdip_ioc_g_isp_version(file, arg);
	case MTKDIP_IOC_S_USER_ENUM:
		return mtkdip_ioc_set_user_enum(file, arg);
	default:
		pr_info("%s: non-supported cmd\n", __func__);
		return -ENOTTY;
	}

	return 0;
}
#endif

static int mtkdip_ioc_add_kva(struct v4l2_subdev *subdev, void *arg)
{
	struct mtk_imgsys_pipe *pipe = mtk_imgsys_subdev_to_pipe(subdev);
	int ret = mtk_imgsys_add_kva(pipe, arg);

	if (ret)
		return ret;
	return mtk_hcp_send_async(pipe->imgsys_dev->scp_pdev,
		HCP_IMGSYS_UVA_FDS_ADD_ID, arg, sizeof(struct fd_info), 0);
}

static int mtkdip_ioc_del_kva(struct v4l2_subdev *subdev, void *arg)
{
	struct mtk_imgsys_pipe *pipe = mtk_imgsys_subdev_to_pipe(subdev);
	int ret = mtk_imgsys_del_kva(pipe, arg);

	if (ret)
		return ret;
	return mtk_hcp_send_async(pipe->imgsys_dev->scp_pdev,
		HCP_IMGSYS_UVA_FDS_DEL_ID, arg, sizeof(struct fd_info), 0);
}

static int mtkdip_ioc_iova(struct v4l2_subdev *subdev, void *arg, bool add)
{
	struct mtk_imgsys_pipe *pipe = mtk_imgsys_subdev_to_pipe(subdev);
	struct fd_tbl *table = arg;
	struct fd_info info = {};
	size_t size;
	int ret;

	if (!table->fds || !table->fd_num || table->fd_num > ARRAY_SIZE(info.fds))
		return -EINVAL;
	size = table->fd_num * sizeof(info.fds[0]);
	if (copy_from_user(info.fds, (void __user *)table->fds, size))
		return -EFAULT;
	info.fd_num = table->fd_num;
	ret = add ? mtk_imgsys_add_iova(pipe, &info) : mtk_imgsys_del_iova(pipe, &info);
	if (ret)
		return ret;
	return mtk_hcp_send_async(pipe->imgsys_dev->scp_pdev,
		add ? HCP_IMGSYS_IOVA_FDS_ADD_ID : HCP_IMGSYS_IOVA_FDS_DEL_ID,
		&info, sizeof(info), 0);
}

static int mtkdip_ioc_add_iova(struct v4l2_subdev *subdev, void *arg)
{
	return mtkdip_ioc_iova(subdev, arg, true);
}

static int mtkdip_ioc_del_iova(struct v4l2_subdev *subdev, void *arg)
{
	return mtkdip_ioc_iova(subdev, arg, false);
}


static int mtkdip_ioc_s_init_info(struct v4l2_subdev *subdev, void *arg)
{
	/* struct mtk_imgsys_pipe *pipe = mtk_imgsys_subdev_to_pipe(subdev); */
	struct init_info *info = (struct init_info *)arg;
	struct mtk_imgsys_pipe *pipe;

	pipe = container_of(subdev, struct mtk_imgsys_pipe, subdev);
	pipe->init_info = *info;
	/* TODO: HCP API */

	pr_info("%s sensor_info width:%d height:%d\n", __func__,
				info->sensor.full_wd, info->sensor.full_ht);

	return 0;
}

static int mtkdip_ioc_set_control(struct v4l2_subdev *subdev, void *arg)
{
	struct mtk_imgsys_pipe *pipe = mtk_imgsys_subdev_to_pipe(subdev);
	struct ctrl_info *ctrl = (struct ctrl_info *)arg;
	int ret = -1;

	if (!ctrl) {
		return -EINVAL;
		dev_dbg(pipe->imgsys_dev->dev, "%s:NULL usrptr\n", __func__);
	}

	pr_info("%s set control:%d, %d\n", __func__, ctrl->id, ctrl->value);

	switch (ctrl->id) {
	case V4L2_CID_IMGSYS_APU_DC:
		ret = mtk_hcp_set_apu_dc(pipe->imgsys_dev->scp_pdev,
			ctrl->value, sizeof(ctrl->value));
		fallthrough;
	default:
	  pr_info("%s: non-supported ctrl id(%x)\n", __func__, ctrl->id);
		break;
	}

	return ret;
}

long mtk_imgsys_subdev_ioctl(struct v4l2_subdev *subdev, unsigned int cmd,
								void *arg)
{

	pr_debug("%s cmd: %d\n", __func__, cmd);

	switch (cmd) {
	case MTKDIP_IOC_ADD_KVA:
		return mtkdip_ioc_add_kva(subdev, arg);
	case MTKDIP_IOC_DEL_KVA:
		return mtkdip_ioc_del_kva(subdev, arg);
	case MTKDIP_IOC_ADD_IOVA:
		return mtkdip_ioc_add_iova(subdev, arg);
	case MTKDIP_IOC_DEL_IOVA:
		return mtkdip_ioc_del_iova(subdev, arg);
	case MTKDIP_IOC_S_INIT_INFO:
		return mtkdip_ioc_s_init_info(subdev, arg);
	case MTKDIP_IOC_SET_CONTROL:
		return mtkdip_ioc_set_control(subdev, arg);
	default:
		pr_info("%s: non-supported cmd(%x)\n", __func__, cmd);
		return -ENOTTY;
	}

	return 0;
}


/* Pipe descriptors are immutable for the media device's lifetime. */
static unsigned int mtk_imgsys_request_map_count(struct mtk_imgsys_dev *imgsys)
{
	unsigned int count = 0;
	int i;

	for (i = 0; i < MTK_IMGSYS_PIPE_ID_TOTAL_NUM; i++)
		if (imgsys->cust_pipes[i].total_queues > 0)
			count = max(count, (unsigned int)imgsys->cust_pipes[i].total_queues);
	return count;
}

/* Compare queue addresses before accessing any driver-private buffer state. */
static struct mtk_imgsys_video_device *
mtk_imgsys_request_find_node(struct mtk_imgsys_dev *imgsys,
			   struct vb2_queue *queue, struct mtk_imgsys_pipe **owner)
{
	int i, j;

	for (i = 0; i < MTK_IMGSYS_PIPE_ID_TOTAL_NUM; i++) {
		struct mtk_imgsys_pipe *pipe = &imgsys->imgsys_pipe[i];

		if (!pipe->desc || !pipe->nodes)
			continue;
		for (j = 0; j < pipe->desc->total_queues; j++) {
			if (queue == &pipe->nodes[j].dev_q.vbq) {
				*owner = pipe;
				return &pipe->nodes[j];
			}
		}
	}
	return NULL;
}

static struct media_request *mtk_imgsys_request_alloc(struct media_device *mdev)
{
	struct mtk_imgsys_request *imgsys_req = NULL;
	struct media_request *req = NULL;
	struct mtk_imgsys_dev *imgsys = mtk_imgsys_mdev_to_dev(mdev);
	unsigned int count = mtk_imgsys_request_map_count(imgsys);

	if (!count)
		return NULL;
	imgsys_req = vzalloc(sizeof(*imgsys_req));

	if (imgsys_req) {
		mtk_imgsys_request_mappings_init(imgsys_req);
		mtk_imgsys_job_init(imgsys_req);
		mtk_imgsys_request_work_init(imgsys_req);
		imgsys_req->buf_map = kvcalloc(count, sizeof(*imgsys_req->buf_map),
					     GFP_KERNEL);
		if (!imgsys_req->buf_map) {
			vfree(imgsys_req);
			return NULL;
		}
		req = &imgsys_req->req;
	} else
		pr_info("%s: vzalloc fails\n", __func__);

	return req;
}

static void mtk_imgsys_request_free(struct media_request *req)
{
	struct mtk_imgsys_request *imgsys_req =
					mtk_imgsys_media_req_to_imgsys_req(req);
	if (imgsys_req->used)
		wait_for_completion_timeout(&imgsys_req->done, HZ);
	mtk_imgsys_request_mappings_release(imgsys_req);
	kvfree(imgsys_req->buf_map);
	vfree(imgsys_req);

}

static int mtk_imgsys_request_validate_locked(struct media_request *req)
{
	struct media_request_object *obj;
	struct mtk_imgsys_dev *imgsys_dev = mtk_imgsys_mdev_to_dev(req->mdev);
	struct mtk_imgsys_request *imgsys_req =
					mtk_imgsys_media_req_to_imgsys_req(req);
	struct mtk_imgsys_pipe *pipe = NULL;
	struct mtk_imgsys_pipe *pipe_prev = NULL;
	struct mtk_imgsys_dev_buffer **buf_map = imgsys_req->buf_map;
	unsigned int count = mtk_imgsys_request_map_count(imgsys_dev);
	int buf_count = 0;

	mtk_imgsys_request_mappings_release(imgsys_req);
	imgsys_req->buf_fd = 0;
	imgsys_req->buf_va_daddr = 0;
	imgsys_req->buf_same = false;

	memset(buf_map, 0, count * sizeof(*buf_map));
	imgsys_req->imgsys_pipe = NULL;
	atomic_set(&imgsys_req->buf_count, 0);
	imgsys_req->used = false;

	list_for_each_entry(obj, &req->objects, list) {
		struct vb2_buffer *vb;
		struct mtk_imgsys_dev_buffer *dev_buf;
		struct mtk_imgsys_video_device *node;

		if (!vb2_request_object_is_buffer(obj))
			continue;

		vb = container_of(obj, struct vb2_buffer, req_obj);
		node = mtk_imgsys_request_find_node(imgsys_dev, vb->vb2_queue, &pipe);
		if (!node || !node->desc)
			goto invalid;
		if (pipe_prev && pipe != pipe_prev)
			goto invalid;
		/* IDs index both the pipe's node array and this request map. */
		if (node->desc->id < 0 || node->desc->id >= pipe->desc->total_queues ||
		    (unsigned int)node->desc->id >= count ||
		    node != &pipe->nodes[node->desc->id] ||
		    buf_map[node->desc->id])
			goto invalid;

		pipe_prev = pipe;
		dev_buf = mtk_imgsys_vb2_buf_to_dev_buf(vb);
		if (mtk_imgsys_snapshot_buffer_metadata(dev_buf, node))
			goto invalid;
		imgsys_req->buf_map[node->desc->id] = dev_buf;
		buf_count++;

		dev_dbg(pipe->imgsys_dev->dev,
			"%s:%s: added buf(%p) to pipe-job(%p), buf_count(%d)\n",
			pipe->desc->name, node->desc->name, dev_buf,
			imgsys_req, buf_count);
	}

	if (!pipe) {
		dev_dbg(imgsys_dev->dev,
			"%s: no buffer in the request(%p)\n",
			req->debug_str, req);

		return -EINVAL;
	}

	atomic_set(&imgsys_req->buf_count, buf_count);
	atomic_set(&imgsys_req->swfrm_cnt, 0);
	imgsys_req->id = mtk_imgsys_pipe_next_job_id(pipe);
	imgsys_req->imgsys_pipe = pipe;
	imgsys_req->tstate.time_sendtask = 0;
	init_completion(&imgsys_req->done);
	imgsys_req->used = true;
	mtk_imgsys_pipe_debug_job(pipe, imgsys_req);

	return 0;

invalid:
	/* A failed validation must not leave a partially usable request map. */
	memset(buf_map, 0, count * sizeof(*buf_map));
	return -EINVAL;
}

static int mtk_imgsys_vb2_request_validate(struct media_request *req)
{
	struct mtk_imgsys_request *job = mtk_imgsys_media_req_to_imgsys_req(req);
	int ret;

	flush_work(&job->iova_work);
	mutex_lock(&job->job_lock);
	/* A vb2 cancellation is not evidence that firmware has stopped using it. */
	if (job->job_owner || atomic_read(&job->callback_refs))
		ret = -EBUSY;
	else {
		job->buffers_cancelled = false;
		ret = mtk_imgsys_request_validate_locked(req);
	}
	mutex_unlock(&job->job_lock);
	if (ret)
		return ret;
	ret = vb2_request_validate(req);
	if (ret)
		return ret;
	mutex_lock(&job->job_lock);
	ret = mtk_imgsys_request_prepare_descriptors(job);
	if (ret)
		mtk_imgsys_request_mappings_release(job);
	mutex_unlock(&job->job_lock);
	if (ret) {
		struct media_request_object *obj;

		/* Mirror vb2 validation rollback for our post-import failure. */
		list_for_each_entry_reverse(obj, &req->objects, list)
			if (obj->ops->unprepare)
				obj->ops->unprepare(obj);
	}
	return ret;
}

static void mtk_imgsys_vb2_request_queue(struct media_request *req)
{
	struct mtk_imgsys_dev *imgsys_dev = mtk_imgsys_mdev_to_dev(req->mdev);
	struct mtk_imgsys_request *imgsys_req =
					mtk_imgsys_media_req_to_imgsys_req(req);
	struct mtk_imgsys_pipe *pipe = imgsys_req->imgsys_pipe;
	unsigned long flag;

	mutex_lock(&pipe->lock);
	if (mtk_imgsys_job_register(imgsys_req)) {
		mutex_lock(&imgsys_req->job_lock);
		imgsys_req->buffers_cancelled = true;
		mutex_unlock(&imgsys_req->job_lock);
		mutex_unlock(&pipe->lock);
		vb2_request_queue(req);
		return;
	}
	spin_lock_irqsave(&pipe->pending_job_lock, flag);
	list_add_tail(&imgsys_req->list, &pipe->pipe_job_pending_list);
	pipe->num_pending_jobs++;
	dev_dbg(imgsys_dev->dev,
		"%s:%s: current num of pending jobs(%d)\n",
		__func__, pipe->desc->name, pipe->num_pending_jobs);
	spin_unlock_irqrestore(&pipe->pending_job_lock, flag);
#if MTK_V4L2_BATCH_MODE_SUPPORT == 1
	#ifdef BATCH_MODE_V3
	imgsys_req->is_batch_mode = false;
	dev_dbg(imgsys_dev->dev,
		"%s:is_batch_mode(%d)\n",
		__func__, imgsys_req->is_batch_mode);
	#endif
#endif
	mutex_unlock(&pipe->lock);
	vb2_request_queue(req);
}

int mtk_imgsys_v4l2_fh_open(struct file *filp)
{
	struct mtk_imgsys_user *user;
	struct mtk_imgsys_pipe *pipe = video_drvdata(filp);
	//struct mtk_imgsys_video_device *node = mtk_imgsys_file_to_node(filp);
	struct mtk_imgsys_dev *imgsys_dev = pipe->imgsys_dev;
	static unsigned short count = MTK_IMGSYS_PIPE_ID_REPROCESS;

	v4l2_fh_open(filp);
	// keep fh in user structure
	user = vzalloc(sizeof(*user));
	user->fh = filp->private_data;
	user->id = ++count;
	init_waitqueue_head(&user->done_wq);
	init_waitqueue_head(&user->enque_wq);
	INIT_LIST_HEAD(&user->done_list);
	user->dqdonestate = false;
	user->state = DIP_STATE_INIT;
	spin_lock_init(&user->lock);

	// add user to list head
	mutex_lock(&imgsys_dev->imgsys_users.user_lock);
	list_add_tail(&user->entry, &imgsys_dev->imgsys_users.list);
	mutex_unlock(&imgsys_dev->imgsys_users.user_lock);
	pr_debug("%s: id(%d)\n", __func__, user->id);
	return 0;
}

int mtk_imgsys_v4l2_fh_release(struct file *filp)
{
	struct mtk_imgsys_user *user;
	struct mtk_imgsys_pipe *pipe = video_drvdata(filp);
	struct mtk_imgsys_dev *imgsys_dev = pipe->imgsys_dev;
	int ret = 0;

	pr_debug("%s: filp(%p)\n", __func__, filp);
	ret = get_user_by_file(filp, &user);
	if (ret < 0) {
		pr_info("%s: cannot find user\n", __func__);
	} else {
		// delete user to list head
		mutex_lock(&imgsys_dev->imgsys_users.user_lock);
		list_del(&user->entry);
		mutex_unlock(&imgsys_dev->imgsys_users.user_lock);
		pr_debug("%s: id(%d)\n", __func__, user->id);
		vfree(user);
	}
	vb2_fop_release(filp);

	return 0;
}

int mtk_imgsys_dev_media_register(struct device *dev,
			       struct media_device *media_dev)
{
	int ret;

	media_dev->dev = dev;
	strscpy(media_dev->model, MTK_DIP_DEV_DIP_MEDIA_MODEL_NAME,
		sizeof(media_dev->model));
	snprintf(media_dev->bus_info, sizeof(media_dev->bus_info),
		 "platform:%s", dev_name(dev));
	media_dev->hw_revision = 0;
	media_dev->ops = &mtk_imgsys_media_req_ops;
	media_device_init(media_dev);

	ret = media_device_register(media_dev);
	if (ret) {
		dev_info(dev, "failed to register media device (%d)\n", ret);
		media_device_unregister(media_dev);
		media_device_cleanup(media_dev);
		return ret;
	}

	dev_dbg(dev, "Registered media device: %s, %p", media_dev->model,
		media_dev);

	return 0;
}

static int mtk_imgsys_video_device_v4l2_register(struct mtk_imgsys_pipe *pipe,
					   struct mtk_imgsys_video_device *node)
{
	struct vb2_queue *vbq = &node->dev_q.vbq;
	struct video_device *vdev = &node->vdev;
	struct media_link *link;
	int ret;

	mutex_init(&node->dev_q.lock);

	vdev->device_caps = node->desc->cap;
	vdev->ioctl_ops = node->desc->ops;
	node->vdev_fmt.type = node->desc->buf_type;
	mtk_imgsys_pipe_load_default_fmt(pipe, node, &node->vdev_fmt);

	/* Pad direction is validated during registration on 6.12. */
	node->vdev_pad.flags = V4L2_TYPE_IS_OUTPUT(node->desc->buf_type) ?
		MEDIA_PAD_FL_SOURCE : MEDIA_PAD_FL_SINK;

	ret = media_entity_pads_init(&vdev->entity, 1, &node->vdev_pad);
	if (ret) {
		dev_info(pipe->imgsys_dev->dev,
			"failed initialize media entity (%d)\n", ret);
		goto err_mutex_destroy;
	}

	vbq->type = node->vdev_fmt.type;
	vbq->io_modes = VB2_MMAP | VB2_DMABUF;
	vbq->ops = node->desc->vb2_ops;
	vbq->mem_ops = &vb2_dma_contig_memops;
	vbq->dev = pipe->imgsys_dev->dev;
	/* Metadata historically permitted firmware reads and writes. */
	vbq->bidirectional = node->desc->vb2_ops == &mtk_imgsys_vb2_meta_ops;
	vbq->supports_requests = true;
	vbq->requires_requests = true;
	vbq->buf_struct_size = sizeof(struct mtk_imgsys_dev_buffer);
	vbq->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_COPY;
	vbq->min_queued_buffers = 0;
	vbq->drv_priv = pipe;
	vbq->lock = &node->dev_q.lock;

	ret = vb2_queue_init(vbq);
	if (ret) {
		dev_info(pipe->imgsys_dev->dev,
			"%s:%s:%s: failed to init vb2 queue(%d)\n",
			__func__, pipe->desc->name, node->desc->name,
			ret);
		goto err_media_entity_cleanup;
	}

	/* Native 5.10 video_device.name was 32 bytes; the retained HAL
	 * uses those truncated names to discover media entities. */
	snprintf(vdev->name, min_t(size_t, sizeof(vdev->name), 32),
		 "%s %s", pipe->desc->name,
		 node->desc->name);
	vdev->entity.name = vdev->name;
	vdev->entity.function = MEDIA_ENT_F_IO_V4L;
	vdev->entity.ops = NULL;
	vdev->release = video_device_release_empty;
	vdev->fops = &mtk_imgsys_v4l2_fops;
	vdev->lock = &node->dev_q.lock;
	if (node->desc->supports_ctrls)
		vdev->ctrl_handler = &node->ctrl_handler;
	else
		vdev->ctrl_handler = NULL;
	vdev->v4l2_dev = &pipe->imgsys_dev->v4l2_dev;
	vdev->queue = &node->dev_q.vbq;
	vdev->vfl_dir = V4L2_TYPE_IS_OUTPUT(node->desc->buf_type) ?
		VFL_DIR_TX : VFL_DIR_RX;

	if (node->desc->smem_alloc) {
		vdev->queue->dev = &pipe->imgsys_dev->scp_pdev->dev;
		dev_dbg(pipe->imgsys_dev->dev,
			"%s:%s: select smem_vb2_alloc_ctx(%p)\n",
			pipe->desc->name, node->desc->name,
			vdev->queue->dev);
	} else {
		vdev->queue->dev = pipe->imgsys_dev->dev;
		dev_dbg(pipe->imgsys_dev->dev,
			"%s:%s: select default_vb2_alloc_ctx(%p)\n",
			pipe->desc->name, node->desc->name,
			pipe->imgsys_dev->dev);
	}

	video_set_drvdata(vdev, pipe);

	ret = video_register_device(vdev, VFL_TYPE_VIDEO, -1);
	if (ret) {
		dev_info(pipe->imgsys_dev->dev,
			"failed to register video device (%d)\n", ret);
		goto err_vb2_queue_release;
	}
	dev_dbg(pipe->imgsys_dev->dev, "registered vdev: %s\n",
		vdev->name);

	if (V4L2_TYPE_IS_OUTPUT(node->desc->buf_type))
		ret = media_create_pad_link(&vdev->entity, 0,
					    &pipe->subdev.entity,
					    node->desc->id, node->flags);
	else
		ret = media_create_pad_link(&pipe->subdev.entity,
					    node->desc->id, &vdev->entity,
					    0, node->flags);
	if (ret)
		goto err_video_unregister_device;

	vdev->intf_devnode = media_devnode_create(&pipe->imgsys_dev->mdev,
						  MEDIA_INTF_T_V4L_VIDEO, 0,
						  VIDEO_MAJOR, vdev->minor);
	if (!vdev->intf_devnode) {
		ret = -ENOMEM;
		goto err_rm_links;
	}

	link = media_create_intf_link(&vdev->entity,
				      &vdev->intf_devnode->intf,
				      node->flags);
	if (!link) {
		ret = -ENOMEM;
		goto err_rm_devnode;
	}

	return 0;

err_rm_devnode:
	media_devnode_remove(vdev->intf_devnode);

err_rm_links:
	media_entity_remove_links(&vdev->entity);

err_video_unregister_device:
	video_unregister_device(vdev);

err_vb2_queue_release:
	vb2_queue_release(&node->dev_q.vbq);

err_media_entity_cleanup:
	media_entity_cleanup(&node->vdev.entity);

err_mutex_destroy:
	mutex_destroy(&node->dev_q.lock);

	return ret;
}

static int mtk_imgsys_pipe_v4l2_ctrl_init(struct mtk_imgsys_pipe *imgsys_pipe)
{
	int i, ret;
	struct mtk_imgsys_video_device *ctrl_node;

	for (i = 0; i < MTK_IMGSYS_VIDEO_NODE_ID_TOTAL_NUM; i++) {
		ctrl_node = &imgsys_pipe->nodes[i];
		if (!ctrl_node->desc->supports_ctrls)
			continue;

		v4l2_ctrl_handler_init(&ctrl_node->ctrl_handler, 1);
		v4l2_ctrl_new_std(&ctrl_node->ctrl_handler,
			&mtk_imgsys_video_device_ctrl_ops, V4L2_CID_ROTATE,
				  0, 270, 90, 0);
		ret = ctrl_node->ctrl_handler.error;
		if (ret) {
			dev_info(imgsys_pipe->imgsys_dev->dev,
				"%s create rotate ctrl failed:(%d)",
				ctrl_node->desc->name, ret);
			goto err_free_ctrl_handlers;
		}
	}

	return 0;

err_free_ctrl_handlers:
	for (; i >= 0; i--) {
		ctrl_node = &imgsys_pipe->nodes[i];
		if (!ctrl_node->desc->supports_ctrls)
			continue;
		v4l2_ctrl_handler_free(&ctrl_node->ctrl_handler);
	}

	return ret;
}

static void mtk_imgsys_pipe_v4l2_ctrl_release(
					struct mtk_imgsys_pipe *imgsys_pipe)
{
	struct mtk_imgsys_video_device *ctrl_node =
		&imgsys_pipe->nodes[MTK_IMGSYS_VIDEO_NODE_ID_WROT_A_CAPTURE];

	v4l2_ctrl_handler_free(&ctrl_node->ctrl_handler);
}

int mtk_imgsys_pipe_v4l2_register(struct mtk_imgsys_pipe *pipe,
			       struct media_device *media_dev,
			       struct v4l2_device *v4l2_dev)
{
	int i, ret;

	ret = mtk_imgsys_pipe_v4l2_ctrl_init(pipe);
	if (ret) {
		dev_info(pipe->imgsys_dev->dev,
			"%s: failed(%d) to initialize ctrls\n",
			pipe->desc->name, ret);

		return ret;
	}

	pipe->streaming = 0;

	/* Initialize subdev media entity */
	pipe->subdev_pads = devm_kcalloc(pipe->imgsys_dev->dev,
					 pipe->desc->total_queues,
					 sizeof(*pipe->subdev_pads),
					 GFP_KERNEL);
	if (!pipe->subdev_pads) {
		dev_info(pipe->imgsys_dev->dev,
			"failed to alloc pipe->subdev_pads (%d)\n", ret);
		ret = -ENOMEM;
		goto err_release_ctrl;
	}
	/* Pad direction is validated during registration on 6.12. */
	for (i = 0; i < pipe->desc->total_queues; i++)
		pipe->subdev_pads[i].flags =
			V4L2_TYPE_IS_OUTPUT(pipe->nodes[i].desc->buf_type) ?
			MEDIA_PAD_FL_SINK : MEDIA_PAD_FL_SOURCE;

	ret = media_entity_pads_init(&pipe->subdev.entity,
				     pipe->desc->total_queues,
				     pipe->subdev_pads);
	if (ret) {
		dev_info(pipe->imgsys_dev->dev,
			"failed initialize subdev media entity (%d)\n", ret);
		goto err_free_subdev_pads;
	}

	/* Initialize subdev */
	v4l2_subdev_init(&pipe->subdev, &mtk_imgsys_subdev_ops);

	pipe->subdev.entity.function =
		MEDIA_ENT_F_PROC_VIDEO_PIXEL_FORMATTER;
	pipe->subdev.entity.ops = &mtk_imgsys_media_ops;
	pipe->subdev.flags =
		V4L2_SUBDEV_FL_HAS_DEVNODE | V4L2_SUBDEV_FL_HAS_EVENTS;
	pipe->subdev.ctrl_handler = NULL;

	snprintf(pipe->subdev.name, sizeof(pipe->subdev.name),
		 "%s", pipe->desc->name);
	v4l2_set_subdevdata(&pipe->subdev, pipe);

	ret = v4l2_device_register_subdev(&pipe->imgsys_dev->v4l2_dev,
					  &pipe->subdev);
	if (ret) {
		dev_info(pipe->imgsys_dev->dev,
			"failed initialize subdev (%d)\n", ret);
		goto err_media_entity_cleanup;
	}

	dev_dbg(pipe->imgsys_dev->dev,
		"register subdev: %s, ctrl_handler %p\n",
		 pipe->subdev.name, pipe->subdev.ctrl_handler);

	/* Create video nodes and links */
	for (i = 0; i < pipe->desc->total_queues; i++) {
		ret = mtk_imgsys_video_device_v4l2_register(pipe,
							 &pipe->nodes[i]);
		if (ret)
			goto err_unregister_subdev;
	}

	return 0;

err_unregister_subdev:
	v4l2_device_unregister_subdev(&pipe->subdev);

err_media_entity_cleanup:
	media_entity_cleanup(&pipe->subdev.entity);

err_free_subdev_pads:
	devm_kfree(pipe->imgsys_dev->dev, pipe->subdev_pads);

err_release_ctrl:
	mtk_imgsys_pipe_v4l2_ctrl_release(pipe);

	return ret;
}

void mtk_imgsys_pipe_v4l2_unregister(struct mtk_imgsys_pipe *pipe)
{
	unsigned int i;

	for (i = 0; i < pipe->desc->total_queues; i++) {
		video_unregister_device(&pipe->nodes[i].vdev);
		vb2_queue_release(&pipe->nodes[i].dev_q.vbq);
		media_entity_cleanup(&pipe->nodes[i].vdev.entity);
		mutex_destroy(&pipe->nodes[i].dev_q.lock);
	}

	v4l2_device_unregister_subdev(&pipe->subdev);
	media_entity_cleanup(&pipe->subdev.entity);
	mtk_imgsys_pipe_v4l2_ctrl_release(pipe);
}

static void mtk_imgsys_dev_media_unregister(struct mtk_imgsys_dev *imgsys_dev)
{
	media_device_unregister(&imgsys_dev->mdev);
	media_device_cleanup(&imgsys_dev->mdev);
}

static int mtk_imgsys_dev_v4l2_init(struct mtk_imgsys_dev *imgsys_dev)
{
	struct media_device *media_dev = &imgsys_dev->mdev;
	struct v4l2_device *v4l2_dev = &imgsys_dev->v4l2_dev;
	int i;
	int ret;

	ret = mtk_imgsys_dev_media_register(imgsys_dev->dev, media_dev);
	if (ret) {
		dev_info(imgsys_dev->dev,
			"%s: media device register failed(%d)\n",
			__func__, ret);
		return ret;
	}

	v4l2_dev->mdev = media_dev;
	v4l2_dev->ctrl_handler = NULL;

	ret = v4l2_device_register(imgsys_dev->dev, v4l2_dev);
	if (ret) {
		dev_info(imgsys_dev->dev,
			"%s: v4l2 device register failed(%d)\n",
			__func__, ret);
		goto err_release_media_device;
	}

	for (i = 0; i < MTK_IMGSYS_PIPE_ID_TOTAL_NUM; i++) {
		ret = mtk_imgsys_pipe_init(imgsys_dev,
					&imgsys_dev->imgsys_pipe[i],
					&imgsys_dev->cust_pipes[i]);
		if (ret) {
			dev_info(imgsys_dev->dev,
				"%s: Pipe id(%d) init failed(%d)\n",
				imgsys_dev->imgsys_pipe[i].desc->name,
				i, ret);
			goto err_release_pipe;
		}
	}

	ret = v4l2_device_register_subdev_nodes(&imgsys_dev->v4l2_dev);
	if (ret) {
		dev_info(imgsys_dev->dev,
			"failed to register subdevs (%d)\n", ret);
		goto err_release_pipe;
	}

	return 0;

err_release_pipe:
	for (i--; i >= 0; i--)
		mtk_imgsys_pipe_release(&imgsys_dev->imgsys_pipe[i]);

	v4l2_device_unregister(v4l2_dev);

err_release_media_device:
	mtk_imgsys_dev_media_unregister(imgsys_dev);

	return ret;
}

void mtk_imgsys_dev_v4l2_release(struct mtk_imgsys_dev *imgsys_dev)
{
	int i;

	for (i = 0; i < MTK_IMGSYS_PIPE_ID_TOTAL_NUM; i++)
		mtk_imgsys_pipe_release(&imgsys_dev->imgsys_pipe[i]);

	v4l2_device_unregister(&imgsys_dev->v4l2_dev);
	media_device_unregister(&imgsys_dev->mdev);
	media_device_cleanup(&imgsys_dev->mdev);
}

static void mtk_imgsys_free_queues(struct mtk_imgsys_dev *d)
{
 unsigned int i;
 /* Reverse acquisition order; destroy_workqueue drains each owned queue. */
 for (i = RUNNER_WQ_NR; i > 0; i--) {
  if (d->mdp_wq[i - 1]) {
   destroy_workqueue(d->mdp_wq[i - 1]);
   d->mdp_wq[i - 1] = NULL;
  }
 }
 if (d->composer_wq) { destroy_workqueue(d->composer_wq); d->composer_wq = NULL; }
 if (d->enqueue_wq) { destroy_workqueue(d->enqueue_wq); d->enqueue_wq = NULL; }
 if (d->mdpcb_wq) { destroy_workqueue(d->mdpcb_wq); d->mdpcb_wq = NULL; }
}

static int mtk_imgsys_res_init(struct platform_device *pdev,
 struct mtk_imgsys_dev *d)
{
 unsigned int i;
 init_waitqueue_head(&d->flushing_waitq);
 d->mdpcb_wq = alloc_ordered_workqueue("imgsys_mdp_callback",
  __WQ_LEGACY | WQ_MEM_RECLAIM | WQ_FREEZABLE);
 if (!d->mdpcb_wq) goto fail;
 d->enqueue_wq = alloc_ordered_workqueue("imgsys_enqueue",
  __WQ_LEGACY | WQ_MEM_RECLAIM | WQ_FREEZABLE | WQ_HIGHPRI);
 if (!d->enqueue_wq) goto fail;
 d->composer_wq = alloc_ordered_workqueue("imgsys_composer",
  __WQ_LEGACY | WQ_MEM_RECLAIM | WQ_FREEZABLE);
 if (!d->composer_wq) goto fail;
 for (i = 0; i < RUNNER_WQ_NR; i++) {
  d->mdp_wq[i] = alloc_ordered_workqueue("imgsys_runner_%d",
   __WQ_LEGACY | WQ_MEM_RECLAIM | WQ_FREEZABLE, i);
  if (!d->mdp_wq[i]) goto fail;
 }
 return 0;
fail:
 mtk_imgsys_free_queues(d);
 return -ENOMEM;
}

static void mtk_imgsys_res_release(struct mtk_imgsys_dev *imgsys_dev)
{

	mtk_imgsys_free_queues(imgsys_dev);

	atomic_set(&imgsys_dev->num_composing, 0);
	atomic_set(&imgsys_dev->imgsys_enqueue_cnt, 0);
	atomic_set(&imgsys_dev->imgsys_user_cnt, 0);

	mutex_destroy(&imgsys_dev->imgsys_users.user_lock);
}

static int __maybe_unused mtk_imgsys_pm_suspend(struct device *dev)
{
	struct mtk_imgsys_dev *imgsys_dev = dev_get_drvdata(dev);
	int ret, num;

	ret = wait_event_timeout
		(imgsys_dev->flushing_waitq,
		 !(num = atomic_read(&imgsys_dev->num_composing)),
		 msecs_to_jiffies(1000 / 30 * DIP_COMPOSING_MAX_NUM * 3));
	if (!ret && num) {
		dev_info(dev, "%s: flushing SCP job timeout, num(%d)\n",
			__func__, num);

		return -EBUSY;
	}
#ifdef NEED_PM

	if (pm_runtime_suspended(dev)) {
		dev_info(dev, "%s: pm_runtime_suspended is true, no action\n",
			__func__);
		return 0;
	}

	ret = pm_runtime_put_sync(dev);
	if (ret) {
		dev_info(dev, "%s: pm_runtime_put_sync failed:(%d)\n",
			__func__, ret);
		return ret;
	}
#endif
	return 0;
}

static int __maybe_unused mtk_imgsys_pm_resume(struct device *dev)
{
#ifdef NEED_PM
	int ret;

	if (pm_runtime_suspended(dev)) {
		dev_info(dev, "%s: pm_runtime_suspended is true, no action\n",
			__func__);
		return 0;
	}

	ret = pm_runtime_get_sync(dev);
	if (ret) {
		dev_info(dev, "%s: pm_runtime_get_sync failed:(%d)\n",
			__func__, ret);
		return ret;
	}
#endif
	return 0;
}


#if IS_ENABLED(CONFIG_PM)
static int imgsys_pm_event(struct notifier_block *notifier,
			unsigned long pm_event, void *unused)
{
	struct timespec64 ts;
	struct rtc_time tm;

	ktime_get_ts64(&ts);
	rtc_time64_to_tm(ts.tv_sec, &tm);

	switch (pm_event) {
	case PM_HIBERNATION_PREPARE:
		return NOTIFY_DONE;
	case PM_RESTORE_PREPARE:
		return NOTIFY_DONE;
	case PM_POST_HIBERNATION:
		return NOTIFY_DONE;
	case PM_SUSPEND_PREPARE: /*enter suspend*/
		mtk_imgsys_pm_suspend(imgsys_pm_dev);
		return NOTIFY_DONE;
	case PM_POST_SUSPEND:    /*after resume*/
		mtk_imgsys_pm_resume(imgsys_pm_dev);
		return NOTIFY_DONE;
	}

	return NOTIFY_OK;
}

static struct notifier_block imgsys_notifier_block = {
	.notifier_call = imgsys_pm_event,
	.priority = 0,
};
#endif


static void mtk_imgsys_clear_dma_parms(void *data)
{
 struct device *dev = data;
 dev->dma_parms = NULL;
}

#if IS_ENABLED(CONFIG_PM)
static void mtk_imgsys_pm_unregister(struct platform_device *pdev)
{
 if (imgsys_pm_dev == &pdev->dev) {
  unregister_pm_notifier(&imgsys_notifier_block);
  imgsys_pm_dev = NULL;
 }
}
#endif

static void mtk_imgsys_remove(struct platform_device *pdev);

static int mtk_imgsys_probe(struct platform_device *pdev)
{
	struct mtk_imgsys_dev *imgsys_dev;
	const struct cust_data *data;
#if MTK_CM4_SUPPORT
	phandle rproc_phandle;
#endif
	struct device_link *link;
	int larbs_num, i;
	int ret;

	imgsys_dev = devm_kzalloc(&pdev->dev, sizeof(*imgsys_dev), GFP_KERNEL);
	if (!imgsys_dev)
		return -ENOMEM;


	data = of_device_get_match_data(&pdev->dev);

	init_imgsys_pipeline(data);

	imgsys_dev->cust_pipes = data->pipe_settings;
	imgsys_dev->modules = data->imgsys_modules;

	imgsys_dev->dev = &pdev->dev;
	imgsys_dev->imgsys_resource = &pdev->resource[0];
	dev_set_drvdata(&pdev->dev, imgsys_dev);
	imgsys_dev->imgsys_stream_cnt = 0;
	imgsys_dev->clks = data->clks;
	imgsys_dev->num_clks = data->clk_num;
	imgsys_dev->num_mods = data->mod_num;
	imgsys_dev->dump = data->dump;
#ifdef CLK_READY
	ret = devm_clk_bulk_get(&pdev->dev, imgsys_dev->num_clks,
							imgsys_dev->clks);
	if (ret) {
		dev_info(&pdev->dev, "Failed to get clks:%d\n",
			ret);
	}
#endif
	if (dma_set_mask_and_coherent(&pdev->dev, DMA_BIT_MASK(34)))
		dev_info(&pdev->dev, "%s:No DMA available\n", __func__);

	if (!pdev->dev.dma_parms) {
		pdev->dev.dma_parms =
			devm_kzalloc(imgsys_dev->dev, sizeof(*pdev->dev.dma_parms), GFP_KERNEL);
		if (!pdev->dev.dma_parms)
			return -ENOMEM;
		ret = devm_add_action_or_reset(&pdev->dev,
			mtk_imgsys_clear_dma_parms, &pdev->dev);
		if (ret)
			return ret;
	}
	if (pdev->dev.dma_parms) {
		dma_set_max_seg_size(imgsys_dev->dev, (unsigned int)DMA_BIT_MASK(34));
	}

#if MTK_CM4_SUPPORT
	imgsys_dev->scp_pdev = scp_get_pdev(pdev);
	if (!imgsys_dev->scp_pdev) {
		dev_info(imgsys_dev->dev,
			"%s: failed to get scp device\n",
			__func__);
		return -EINVAL;
	}

	if (of_property_read_u32(imgsys_dev->dev->of_node, "mediatek,scp",
				 &rproc_phandle)) {
		dev_info(imgsys_dev->dev,
			"%s: could not get scp device\n",
			__func__);
		return -EINVAL;
	}

	imgsys_dev->rproc_handle = rproc_get_by_phandle(rproc_phandle);
	if (!imgsys_dev->rproc_handle) {
		dev_info(imgsys_dev->dev,
			"%s: could not get DIP's rproc_handle\n",
			__func__);
		return -EINVAL;
	}
#else
	imgsys_dev->scp_pdev = mtk_hcp_get_plat_device(pdev);
	if (!imgsys_dev->scp_pdev) {
		dev_info(imgsys_dev->dev,
			"%s: failed to get hcp device\n",
			__func__);
		return -EINVAL;
	}
#endif

	larbs_num = of_count_phandle_with_args(pdev->dev.of_node,
						"mediatek,larbs", NULL);
	dev_info(imgsys_dev->dev, "%d larbs to be added", larbs_num);
	for (i = 0; i < larbs_num; i++) {
		struct device_node *larb_node;
		struct platform_device *larb_pdev;

		larb_node = of_parse_phandle(pdev->dev.of_node, "mediatek,larbs", i);
		if (!larb_node) {
			dev_info(imgsys_dev->dev,
				"%s: %d larb node not found\n", __func__, i);
			continue;
		}

		larb_pdev = of_find_device_by_node(larb_node);
		if (!larb_pdev) {
			of_node_put(larb_node);
			dev_info(imgsys_dev->dev,
				"%s: %d larb device not found\n", __func__, i);
			continue;
		}
		of_node_put(larb_node);

		link = device_link_add(&pdev->dev, &larb_pdev->dev,
				DL_FLAG_PM_RUNTIME | DL_FLAG_STATELESS);
		if (!link)
			dev_info(imgsys_dev->dev, "unable to link SMI LARB idx %d\n", i);

	}

	atomic_set(&imgsys_dev->imgsys_enqueue_cnt, 0);
	atomic_set(&imgsys_dev->imgsys_user_cnt, 0);
	atomic_set(&imgsys_dev->num_composing, 0);
	mutex_init(&imgsys_dev->hw_op_lock);
	/* Limited by the co-processor side's stack size */
	sema_init(&imgsys_dev->sem, DIP_COMPOSING_MAX_NUM);

	ret = mtk_imgsys_hw_working_buf_pool_init(imgsys_dev);
	if (ret) {
		dev_info(&pdev->dev, "working buffer init failed(%d)\n", ret);
		return ret;
	}

	ret = mtk_imgsys_dev_v4l2_init(imgsys_dev);
	if (ret) {
		dev_info(&pdev->dev, "v4l2 init failed(%d)\n", ret);

		goto err_release_working_buf_pool;
	}

	ret = mtk_imgsys_res_init(pdev, imgsys_dev);
	if (ret) {
		dev_info(imgsys_dev->dev,
			"%s: mtk_imgsys_res_init failed(%d)\n", __func__, ret);

		ret = -EBUSY;
		goto err_release_deinit_v4l2;
	}

	imgsys_cmdq_init(imgsys_dev, 1);

	#if DVFS_QOS_READY
	mtk_imgsys_mmdvfs_init(imgsys_dev);

	mtk_imgsys_mmqos_init(imgsys_dev);
	#endif

	//pm_runtime_set_autosuspend_delay(&pdev->dev, 3000);
	//pm_runtime_use_autosuspend(&pdev->dev);
	pm_runtime_enable(&pdev->dev);
	INIT_LIST_HEAD(&imgsys_dev->imgsys_users.list);
	mutex_init(&imgsys_dev->imgsys_users.user_lock);

	imgsys_pm_dev = &pdev->dev;
#if IS_ENABLED(CONFIG_PM)
	ret = register_pm_notifier(&imgsys_notifier_block);
	if (ret) {
		dev_info(imgsys_dev->dev, "failed to register notifier block.\n");
		imgsys_pm_dev = NULL;
		mtk_imgsys_remove(pdev);
		return ret;
	}
#endif
	return 0;

err_release_deinit_v4l2:
	mtk_imgsys_dev_v4l2_release(imgsys_dev);
err_release_working_buf_pool:
	mtk_imgsys_hw_working_buf_pool_release(imgsys_dev);
	return ret;
}

static void mtk_imgsys_remove(struct platform_device *pdev)
{
	struct mtk_imgsys_dev *imgsys_dev = dev_get_drvdata(&pdev->dev);

	unsigned int i;

#if IS_ENABLED(CONFIG_PM)
	/* Retire the blocking callback before queues and drvdata can disappear. */
	mtk_imgsys_pm_unregister(pdev);
#endif
	for (i = 0; i < ARRAY_SIZE(imgsys_dev->imgsys_pipe); i++)
		cancel_work_sync(&imgsys_dev->imgsys_pipe[i].drain_work);
	flush_fd_kva_list(imgsys_dev);
	mtk_imgsys_res_release(imgsys_dev);
	pm_runtime_disable(&pdev->dev);
	mtk_imgsys_dev_v4l2_release(imgsys_dev);
	for (i = 0; i < ARRAY_SIZE(imgsys_dev->imgsys_pipe); i++)
		mtk_imgsys_flush_iova_cache(&imgsys_dev->imgsys_pipe[i]);
	mtk_imgsys_hw_working_buf_pool_release(imgsys_dev);
	mutex_destroy(&imgsys_dev->hw_op_lock);
	#if DVFS_QOS_READY
	mtk_imgsys_mmqos_uninit(imgsys_dev);
	mtk_imgsys_mmdvfs_uninit(imgsys_dev);
	#endif
	imgsys_cmdq_release(imgsys_dev);

	return;
}

static int __maybe_unused mtk_imgsys_runtime_suspend(struct device *dev)
{
	struct mtk_imgsys_dev *imgsys_dev = dev_get_drvdata(dev);

#if MTK_CM4_SUPPORT
	rproc_shutdown(imgsys_dev->rproc_handle);
#endif

	clk_bulk_disable_unprepare(imgsys_dev->num_clks,
				   imgsys_dev->clks);

	dev_dbg(dev, "%s: disabled imgsys clks\n", __func__);

	return 0;
}

static int __maybe_unused mtk_imgsys_runtime_resume(struct device *dev)
{
	struct mtk_imgsys_dev *imgsys_dev = dev_get_drvdata(dev);
	int ret;

	ret = clk_bulk_prepare_enable(imgsys_dev->num_clks,
				      imgsys_dev->clks);
	if (ret) {
		dev_info(imgsys_dev->dev,
			"%s: failed to enable dip clks(%d)\n",
			__func__, ret);
		return ret;
	}

	dev_dbg(dev, "%s: enabled imgsys clks\n", __func__);

#if MTK_CM4_SUPPORT
	ret = rproc_boot(imgsys_dev->rproc_handle);
#endif
	if (ret) {
#if MTK_CM4_SUPPORT
		dev_info(dev, "%s: FW load failed(rproc:%p):%d\n",
			__func__, imgsys_dev->rproc_handle,	ret);
#endif
		clk_bulk_disable_unprepare(imgsys_dev->num_clks,
					   imgsys_dev->clks);

		return ret;
	}
#if MTK_CM4_SUPPORT
	dev_dbg(dev, "%s: FW loaded(rproc:%p)\n",
		__func__, imgsys_dev->rproc_handle);
#endif

	return 0;
}

static const struct dev_pm_ops mtk_imgsys_pm_ops = {
	SET_RUNTIME_PM_OPS(mtk_imgsys_runtime_suspend,
						mtk_imgsys_runtime_resume, NULL)
};

static const struct of_device_id mtk_imgsys_of_match[] = {
	/* Native xaga ISP7.1 binding; retain the generic binding below. */
	{ .compatible = "mediatek,imgsys-isp71", .data = (void *)&imgsys_data},
	{ .compatible = "mediatek,imgsys", .data = (void *)&imgsys_data},
	{}
};
MODULE_DEVICE_TABLE(of, mtk_imgsys_of_match);

static struct platform_driver mtk_imgsys_driver = {
	.probe   = mtk_imgsys_probe,
	.remove  = mtk_imgsys_remove,
	.driver  = {
		.name = "camera-dip",
		.owner	= THIS_MODULE,
		.pm = &mtk_imgsys_pm_ops,
		.of_match_table = of_match_ptr(mtk_imgsys_of_match),
	}
};

module_platform_driver(mtk_imgsys_driver);

MODULE_AUTHOR("Frederic Chen <frederic.chen@mediatek.com>");
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("Mediatek DIP driver");


MODULE_IMPORT_NS("DMA_BUF");
