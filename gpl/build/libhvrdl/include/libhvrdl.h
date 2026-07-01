/*
libhvrdl.h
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


#ifndef _HVR_LIBHVRDL_H
#define _HVR_LIBHVRDL_H

#include <linux/blk-mq.h>
#include <linux/kernel_read_file.h>
#include <linux/nvme.h>

#define	HVR_LIB_MOD_LICENSE	"GPL v2"
#define HVR_LIB_MOD_VERSION	"1.1.150.0"
#define	HVR_LIB_MOD_AUTHOR	"Hitachi, Ltd."
#define	HVR_LIB_MOD_DESCRIPTION	"Hitachi Volume Replication Driver for Linux - Library"
#define HVR_LIB_NAME		"libhvrdl"

struct hvr_nvme_request {
	/* RHEL9 */
	struct nvme_command	*cmd;
	unsigned long long	result;
	unsigned char		genctr;
	unsigned char		retries;
	unsigned char		flags;
	unsigned short		status;  /* DNR(bit14)|SC(bits8-10)|SCT(bits0-7) */
};

static inline struct hvr_nvme_request *hvr_get_nvme_request(struct request *req)
{
	return blk_mq_rq_to_pdu(req);
}

/* ボリュームI/O */
blk_status_t hvr_insert_cloned_request(struct request *rq);
int hvr_rq_prep_clone(struct request *rq, struct request *rq_src,
		struct bio_set *bs, gfp_t gfp_mask,
		int (*bio_ctr)(struct bio *, struct bio *, void *), void *data);
void hvr_rq_unprep_clone(struct request *rq);
void hvr_mq_free_request(struct request *rq);
void hvr_abort_request(struct request *rq);
void hvr_bio_set_dev(struct bio *bio, struct block_device *bdev);
struct workqueue_struct * hvr_alloc_workqueue(const char *fmt,
		unsigned int flags, int max_active);
void hvr_destroy_workqueue(struct workqueue_struct *wq);
void hvr_cancel_work_sync(struct work_struct *work);
bool hvr_flush_work(struct work_struct *work);
ssize_t hvr_kernel_read_file_from_path(const char *path,
	loff_t offset,
	void **buf, size_t buf_size,
	size_t *file_size,
	enum kernel_read_file_id id);
struct device *hvr_device_find_child(struct device *dev, void *data,
	int (*match)(struct device *dev, void *data));
int hvr_device_for_each_child(struct device *dev, void *data,
	int (*fn)(struct device *dev, void *data));

#endif /* _HVR_LIBHVRDL_H */