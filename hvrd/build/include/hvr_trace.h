/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/* P1010118 add file */

#ifndef _HVR_TRACE_H
#define _HVR_TRACE_H

#ifdef __KERNEL__
#include <asm/atomic.h>
#include <linux/cdev.h>
#include "hvr_replication_device.h"
#endif /* __KERNEL__ */
#include "hvr_trace_common.h"

#ifdef __KERNEL__

extern int hvr_init_trc(void);
extern int hvr_create_trace_chdev(void);
extern void hvr_remove_trace_chdev(void);
extern int hvr_trc_open(struct inode *inode, struct file *filep);
extern int hvr_trc_release(struct inode *inode, struct file *filep);
extern ssize_t hvr_trc_read(struct file *filep, char __user *ubuf, size_t len, loff_t *off);
extern ssize_t hvr_trc_write(struct file *filep, const char __user *ubuf, size_t len, loff_t *off);
extern int hvr_global_trc(int kind,int id, void *buf, unsigned int size);
extern int hvr_repl_trc(struct hvr_rpl_device *hrdev,int id,void *buf, unsigned int size);
extern int hvr_init_trc_io(struct hvr_rpl_device *hrdev);
extern void hvr_term_trc_io(struct hvr_rpl_device *hrdev);

#endif /* __KERNEL__ */

#endif	/* _HVR_TRACE_H */
