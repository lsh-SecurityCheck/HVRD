/*
libhvrdl_moddule.c
Copyright (C) 2024, 2025, Hitachi, Ltd.
This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
*/


#include <linux/module.h>
#include <linux/blk-mq.h>
#include "include/libhvrdl.h"



blk_status_t hvr_insert_cloned_request(struct request *rq)
{
	return blk_insert_cloned_request(rq);
}
EXPORT_SYMBOL(hvr_insert_cloned_request);

int hvr_rq_prep_clone(struct request *rq, struct request *rq_src,
		struct bio_set *bs, gfp_t gfp_mask,
		int (*bio_ctr)(struct bio *, struct bio *, void *), void *data)
{
	return blk_rq_prep_clone(rq, rq_src, bs, gfp_mask, bio_ctr, data);
}
EXPORT_SYMBOL(hvr_rq_prep_clone);

void hvr_rq_unprep_clone(struct request *rq)
{
	blk_rq_unprep_clone(rq);
}
EXPORT_SYMBOL(hvr_rq_unprep_clone);

void hvr_mq_free_request(struct request *rq)
{
	blk_mq_free_request(rq);
}
EXPORT_SYMBOL(hvr_mq_free_request);

void hvr_abort_request(struct request *rq)
{
	blk_abort_request(rq);
}
EXPORT_SYMBOL(hvr_abort_request);

void hvr_bio_set_dev(struct bio *bio, struct block_device *bdev)
{
	bio_set_dev(bio, bdev);
}
EXPORT_SYMBOL(hvr_bio_set_dev);

struct workqueue_struct * hvr_alloc_workqueue(const char *fmt,
		unsigned int flags, int max_active)
{
	return alloc_workqueue(fmt, flags, max_active);
}
EXPORT_SYMBOL(hvr_alloc_workqueue);

void hvr_destroy_workqueue(struct workqueue_struct *wq)
{
	destroy_workqueue(wq);
}
EXPORT_SYMBOL(hvr_destroy_workqueue);

void hvr_cancel_work_sync(struct work_struct *work)
{
	cancel_work_sync(work);
}
EXPORT_SYMBOL(hvr_cancel_work_sync);

bool hvr_flush_work(struct work_struct *work)
{
	return flush_work(work);
}
EXPORT_SYMBOL(hvr_flush_work);

ssize_t hvr_kernel_read_file_from_path(const char *path,
	loff_t offset,
	void **buf, size_t buf_size,
	size_t *file_size,
	enum kernel_read_file_id id)
{
	return kernel_read_file_from_path(path,
		offset,
		buf,
		buf_size,
		file_size,
		id);
}
EXPORT_SYMBOL(hvr_kernel_read_file_from_path);

struct device *hvr_device_find_child(struct device *dev, void *data,
	int (*match)(struct device *dev, void *data))
{
	return device_find_child(dev, data, match);
}
EXPORT_SYMBOL(hvr_device_find_child);

int hvr_device_for_each_child(struct device *dev, void *data,
	int (*fn)(struct device *dev, void *data))
{
	return device_for_each_child(dev, data, fn);
}
EXPORT_SYMBOL(hvr_device_for_each_child);

int hvr_lib_module_init(void)
{
	return 0;
}

void hvr_lib_module_exit(void)
{
	return;
}

MODULE_LICENSE(HVR_LIB_MOD_LICENSE);
MODULE_VERSION(HVR_LIB_MOD_VERSION);
MODULE_DESCRIPTION(HVR_LIB_MOD_DESCRIPTION);
MODULE_AUTHOR(HVR_LIB_MOD_AUTHOR);

module_init(hvr_lib_module_init);
module_exit(hvr_lib_module_exit);