/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#ifndef __HVR_IODONE_H
#define __HVR_IODONE_H

#include <linux/socket.h>
#include <linux/types.h>
#include <linux/inet.h>
#include "hvr_base.h"
#include "hvr_cluster.h"
#include "hvr_macros.h"

/* hvr_dec_rcmnd_refcount()の戻り値 */
/* rcmndは参照不可 */
#define HVR_RCMND_FREE		0
/* まだ参照rcmndが参照されている */
#define HVR_RCMND_REFERENCED	1

/* secへのwrite完了(ユーザデータ、管理領域)時のコールバック関数 */	/*P1020732*/
typedef enum rq_end_io_ret (*hvr_endio_callback_fn)(			/*P1020732*/
			    struct request *local_req,			/*P1020732*/
			    blk_status_t blk_status);			/*P1020732*/

extern void hvr_try_complete_req(struct hvr_rpl_device *hrdev,	/*P1020824*/
	struct hvr_rpl_cmnd *rcmnd,				/*P1020824*/
	int iodone_type,					/*P1020824*/
	unsigned long irq_rcmnd);				/*P1020824*/
extern enum rq_end_io_ret hvr_end_p_local_rq(struct request *local_req, blk_status_t blk_status);
extern int hvr_dec_rcmnd_refcount(struct hvr_rpl_cmnd *rcmnd);
extern void hvr_free_wait_rpl_cmnd_locked(struct hvr_rpl_device *hrdev, struct hvr_rpl_cmnd *rcmnd_bf, unsigned long irq);
extern int hvr_decide_retry_type_remote(struct hvr_rpl_device *hrdev,struct hvr_rpl_cmnd *rcmnd);
extern int hvr_p_sec_error_handle(struct hvr_rpl_cmnd *rcmnd, struct hvr_rpl_device *hrdev);
extern int hvr_p_sec_error_handle_dsm_r_nolocked(struct hvr_rpl_cmnd *rcmnd, struct hvr_rpl_device *hrdev); /*P1021512*/
extern void hvr_p_free_rpl_cmnd_work(struct work_struct *work);
extern void hvr_p_del_timer_and_free_mng_rcmnd_work(struct work_struct *work);	/*P1021015*/
extern enum rq_end_io_ret hvr_local_rpl_mng_iodone(struct request *req, blk_status_t blk_status);
extern int hrv_split_host(struct hvr_connection *conn);		/*P1010450*/
extern int hrv_split_rpl_device(struct hvr_rpl_device *hrdev);	/*P1010450*/
extern int hvr_split_rpl_device_force(struct hvr_rpl_device *hrdev);	/*P1021397*/
int hvr_decide_retry_type_rplmng_local(struct hvr_rpl_device *hrdev, struct hvr_rpl_cmnd *rcmnd, int id_local);
extern void hvr_dec_p_inprogress_io(struct hvr_rpl_device *hrdev);	/*P1020726*/
extern void hvr_iodone_io_fencing_term(struct hvr_rpl_device *hrdev);	/*P1020726*/
extern void hvr_dec_s_inprogress_wrio(struct hvr_rpl_device *hrdev);	/*P1020726*/
extern int hvr_retry_io_local_rplio(struct hvr_rpl_cmnd *rcmnd);	/*P1021044*/
extern int hvr_retry_io_local_userio(struct hvr_rpl_cmnd *rcmnd);	/*P1021044*/
extern int hvr_retry_io_local_mngio(struct hvr_rpl_cmnd *rcmnd);	/*P1021044*/
extern int hvr_retry_io_local_userio_realloc_req(struct hvr_rpl_cmnd *rcmnd); /*P1021245*/
extern int hvr_retry_io_local_mngio_realloc_req(struct hvr_rpl_cmnd *rcmnd);  /*P1021245*/

#endif /* __HVR_IODONE_H */
