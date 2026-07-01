/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#ifndef __HVR_TIMER_H_
#define __HVR_TIMER_H_

#include <linux/interrupt.h>

#include "hvr_replication_device.h"

/* タイマの種別 */
/*P1020951 TO_P1 delete*/
#define HVR_TM_P_SEC_IODONE	102
#define HVR_TM_P_LOCAL_IO	103
#define HVR_TM_S_LOCAL_IO   201
#define HVR_TM_S_BM_IO      202
#define HVR_TM_S_RPL_IODONE 203

/* タイマデフォルト値 */
#define HVR_P_TM_SEC_IODONE_TO_MS	400	/* 400ms */     /*P1010553*/

#define HVR_SEC_IO_MAX_COUNT		60	/* 60回 */
#define HVR_SEC_IO_END_TO_MS		5000	/* 5000ms */	/*P1021069*/
#define HVR_RCV_BM_TIMEOUT1_TO_MS	200	/* 200ms */	/*P1021032*/
#define HVR_RCV_BM_TIMEOUTS_TO_MS	400	/* 400ms */	/*P1021032*/
//#define HVR_RCV_BM_MAX_COUNT		86	/* 86回 */	/*P1021032*/
#define HVR_DIRTY_CLEAR_TO_MS		3000	/* 3000ms */	/*P1021070*/

#define HVR_TCP_RES_TIME_MS		100	/* 100ms */	/*P1010121*//*P1021083*/
#define HVR_TCP_RES_TIME_ACTIVATE	300	/* 300s */	/*P1010121*/
#define HVR_TCP_RES_TIMEOUT		60	/* 60s */
#define HVR_TCP_RES_TIMEOUT_DSM		10	/* 10s */	/*P1010450*/
#define HVR_TCP_RES_TIMEOUT_CHECK	3	/* 3s */	/*P1021319*/

#define HVR_IO_SUSPEND_TO_MS		1000	/* 1000ms */	/*P1021130*/

/* タイマーの状態 */
#define HVR_TM_STS_INVALID	0	/* タイマー未初期化状態 */
#define HVR_TM_STS_INITIALIZED	1	/* タイマー未開始 */
#define HVR_TM_STS_ACTIVE	2	/* タイマー監視中 */
#define HVR_TM_STS_FIRED	3	/* タイムアウト発生 */
#define HVR_TM_STS_DEAD		4	/* タイマー終了 */

#define HVR_TIMER_DELETE    1
#define HVR_TIMER_NO_DELETE 0

/*P1021014 begin*/
/*hvr_add_timer()で監視開始済みのタイマーの期限の変更を許可するか */
#define HVR_TIMER_NO_MODIFY	0
#define HVR_TIMER_MODIFY	1
/*P1021014 end*/

void hvr_p_local_io_timeout(struct timer_list *rtimer);		/*P1020951*/
int hvr_s_timer_cancel(struct hvr_rpl_cmnd *rcmnd);
extern void hvr_add_timer(int timer_type, struct hvr_rpl_cmnd *cmnd);
extern void hvr_mod_timer(int timer_type, struct hvr_rpl_cmnd *cmnd);	/*P1021014*//*P1021025*/
extern void hvr_add_timer_internal(int timer_type, struct hvr_rpl_cmnd *cmnd, int extend_expire);	/*P1021014*/
extern int hvr_delete_timer(int timer_type,struct hvr_rpl_cmnd *cmnd,int delete_sync, unsigned long *irq);

int hvr_try_to_del_timer_sync(struct timer_list *timer);

extern void hvr_tcp_resp_timeout(struct timer_list *rtimer);	/*P1010121*/
void hvr_tcp_resp_timeout_work(struct work_struct *work);	/*P1010121*/
void hvr_rpl_mng_io_timeout(struct timer_list *rtimer);		/*P1021069*/
void hvr_p_timer_cancel_work(struct work_struct *work);

void hvr_s_local_io_timeout(struct timer_list *rtimer);
void hvr_s_bm_io_timeout(struct timer_list *rtimer);
void hvr_s_rpl_iodone_timeout(struct timer_list *rtimer);
void hvr_s_cancel_timer_and_free_rpl_cmnd_work(struct work_struct *work);
//void hvr_cancel_timer_and_free_rpl_cmnd_work_force(struct work_struct *work);	/*P1020994*/
#endif /* __HVR_TIMER_H_*/
