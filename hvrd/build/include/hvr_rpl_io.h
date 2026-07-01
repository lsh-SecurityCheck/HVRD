/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#ifndef _HVR_RPL_IO_H
#define _HVR_RPL_IO_H

#include <linux/spinlock.h>
#include <linux/blk-mq.h>
#include <linux/interrupt.h>

#include "hvr_base.h"
#include "hvr_cluster.h"
#include "hvr_macros.h"



void hvr_send_stale_request(struct hvr_rpl_cmnd *rcmnd);
void hvr_send_iocomplete(struct hvr_rpl_cmnd *rcmnd);

void hvr_s_send_write_complete(struct hvr_rpl_cmnd *rcmnd);
void hvr_s_send_wr_stale_complete(struct hvr_rpl_cmnd *rcmnd);		/*P1020732*/

int hvr_s_send_recv_bm(struct hvr_rpl_cmnd *rcmnd);			/*P1020656*/

int hvr_read_rplmng_and_init_stale(struct hvr_rpl_device *hrdev,	/*P1020732*/
				   struct hvr_vol_device *hvdev,	/*P1020732*/
				   unsigned long long io_lba);		/*P1020732*/

#endif /* _HVR_RPL_IO_H */
