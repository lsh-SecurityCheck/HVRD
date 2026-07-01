/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

#include <linux/net.h>
#include <linux/inet.h>
#include <linux/socket.h>
#include <linux/udp.h>
#include <linux/ip.h>
#include <linux/blk-mq.h>

#include <linux/delay.h>

#include "hvr_base.h"
#include "hvr_cluster.h"
#include "hvr_timer.h"
#include "hvr_replication_device.h"
#include "hvr_transport.h"
#include "hvr_iodone.h"
#include "hvr_trace_data.h"
#include "hvr_trace.h"
#include "hvr_worker.h"	/*P1021291*/

#include "libhvrdl.h"


#define pr_timeout_err(fmt, args...) \
	pr_err("hvrdl: timeout-%05d: " fmt, __LINE__, ## args)


/*# ********************************************************************
rcmndが解放待ちやIO完了済みかを確認する

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
int hvr_p_check_rcmnd_completed(
	struct hvr_rpl_device *hrdev,
	struct hvr_rpl_cmnd *rcmnd)
{
	int rc;

	rc = hvr_p_check_ioseq_completed(hrdev, rcmnd->ioseq);
	return rc;
}

/*P1020951 TO_P1 delete*/

/*# ********************************************************************
secondaryへのI/O監視用タイムアウト処理
(IO要求secondary送信～secondary write完了受信)

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	rpl_cmnd->cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
void hvr_p_sec_iodone_timeout(struct timer_list *rtimer)
{
	struct hvr_rpl_cmnd	*rcmnd;
	struct hvr_rpl_device	*hrdev;
	unsigned long		irq;
	unsigned long		timeout;	/* 再送時のタイムアウト時刻 */
	void			*fn;
	int rc;
	int retry_type;
	struct hvr_nvme_request *nvme;				/*P1021001*/
	struct hvr_t_p_sec_iodone_timeout trc_data1;


	rc = 0;

	/* タイムアウトが発生したrcmndを取得する */
	rcmnd = from_timer(rcmnd, rtimer, p_tm_sec_iodone_timer);
	hrdev = rcmnd->hrdev;

/*P1021001 begin*/
	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	spin_lock(&rcmnd->cmnd_lock);

	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	trc_data1.hrdev			= hrdev;
	trc_data1.rcmnd			= rcmnd;
	trc_data1.ioseq			= rcmnd->ioseq;
	trc_data1.p_pkt2_complete	= rcmnd->p_pkt2_complete;
	trc_data1.p_req_rpl		= rcmnd->p_req_rpl;
	if (rcmnd->p_req_rpl != NULL) {
		trc_data1.cmd_flags	= rcmnd->p_req_rpl->cmd_flags;
		trc_data1.req_op	= req_op(rcmnd->p_req_rpl);

		nvme = hvr_get_nvme_request(rcmnd->p_req_rpl);
		if (nvme != NULL) {
			trc_data1.retries = nvme->retries;
			trc_data1.status  = nvme->status;
		}
	}
/*P1021001 end*/

	/* タイムアウトが発生したrcmndが既に解放待ち状態の場合は
	 * 何もしない
	 */
	if (hvr_p_check_rcmnd_completed(hrdev, rcmnd) == 1) {
		spin_unlock(&rcmnd->cmnd_lock);			/*P1021001*/
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		return;
	}

	/*secondary側からのIO完了通知(パケット②)を受け付けている状態)の場合*/
	if (rcmnd->p_pkt2_complete == 1) {
		spin_unlock(&rcmnd->cmnd_lock);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		return;
	}

/*P1021245 begin*/
	/* secondary側へのIOが既にキャンセルされている場合は何もしない */
	if (rcmnd->canceled_io[rcmnd->rpl_id_pair] == 1) {
		spin_unlock(&rcmnd->cmnd_lock);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		return;
	}
/*P1021245 end*/

	retry_type = hvr_decide_retry_type_remote(hrdev, rcmnd);
	if (retry_type == HVR_IO_DO_RETRY) {			/*P1020833*/
		/* 再送時のタイマーを再設定する */
		trc_data1.label = 30;
		rcmnd->p_req_refcount |= HVR_RCMND_REQ_RCNT_ST_EBS2_IO;
/*P1021014 delete*/
		hvr_mod_timer(HVR_TM_P_SEC_IODONE, rcmnd);	/*P1020951*//*P1021014*//*P1021025*/

		spin_unlock(&rcmnd->cmnd_lock);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		hvr_p_queue_rcmnd_task(rcmnd, HVR_RCMND_TYPE_WRITE);
/*P1020833 begin*/
	} else if((retry_type == HVR_IO_RETRYOUT) || 
		  (retry_type == HVR_IO_RETRYOUT_WHILE_IOCANCEL)) {
/*P1020732 begin*/
		/* IO強制終了処理中にタイムアウトした事を記録する */
		if (retry_type == HVR_IO_RETRYOUT_WHILE_IOCANCEL) {
			rcmnd->p_io_cancel_flag_remote = HVR_RCMND_IOC_TIMEOUT;
		}
/*P1020833 end*/
		if ((rcmnd->p_req_rpl->cmd_flags & HVR_REQ_PRV_OUT) != HVR_REQ_PRV_OUT) {	/*P1020835*/
			/* HVRDデーモンに「HAモニタへの障害AZの問合せ」を要求する。 */
			rc = hvr_ha_mon_req_check_com(hrdev, rcmnd);
			
			if (rc != 0) {
				/* 擬似デバイスを切り離し済みにする */		/*P1010450*/
				hrv_split_rpl_device(hrdev);			/*P1010450*/
				trc_data1.rc    = rc;
			
				/* セカンダリ側のIO結果はエラーとする */
				rcmnd->p_blk_status_remote = BLK_STS_IOERR;
			
				/*! 1はpkt2がリトライアウトしたことを意味する */
				rcmnd->p_to2_retryout = 1;
				
				/* secへのIOがタイムアウトし、その延長で以下のいずれかが発生した場合、
				 * hvr_p_sec_error_handleをコールする。
				 * (1)HAモニタに問い合わせする前でエラーが発生した。
				 * (2)HAモニタに問い合わせ結果がエラー終了した。
				 * hvr_p_sec_error_handleではworkqueueを起動し共有メモリをstaleに変更、
				 * EBS1の管理領域を更新、secへstale要求パケットを送信する
				 */
				rc = hvr_p_sec_error_handle(rcmnd, hrdev);
			
				if (rc == 1) {
					/* stale書き込みを要求したので、
					 * stale化が終わったらIOエラーにするケース
					 */
					/* cmnd_lockはhvr_p_sec_error_handleで解放済 */
					spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
					trc_data1.label = 40;	/*P1021001*/
				} else {
					/* stale書き込みが終わった(実施済み)
					 * 既にstaleだったため、IOを完了させる
					 */
					spin_lock(&rcmnd->cmnd_lock);
					spin_unlock(&hrdev->hrdev_lock);
					hvr_try_complete_req(hrdev, rcmnd,	/*P1020824*/
						HVR_IODONE_TYPE_VOL_REMOTE, irq);
					trc_data1.label = 41;	/*P1021001*/
				}
			} else {
				/* HAモニタのコールバック関数でIOエラーにする
				 * 処理を行っているため、ここでは何もしない
				 */
				spin_unlock(&rcmnd->cmnd_lock);
				spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
				trc_data1.label = 50;
			}
/*P1020835 begin*/
		} else {
			trc_data1.label = 55;			/*P1021001*/
			/* syncオペレーションのwriteでタイムアウトした場合は
			 * HAモニタへの障害問い合わせは実施しない*/
			rcmnd->blk_status = BLK_STS_IOERR;

			/* セカンダリ側のIO結果はエラーとする */
			rcmnd->p_blk_status_remote = BLK_STS_IOERR;
			
			/*! 1はpkt2がリトライアウトしたことを意味する */
			rcmnd->p_to2_retryout = 1;
			
			spin_unlock(&hrdev->hrdev_lock); /*irqの回復はhvr_try_complete_req内でやる*/
			hvr_try_complete_req(hrdev, rcmnd,	/*P1020824*/
				HVR_IODONE_TYPE_VOL_REMOTE, irq);
		}
/*P1020835 end*/
/*P1020833 begin*/
	} else if (retry_type == HVR_IO_CANCELED) {
		trc_data1.label = 60;				/*P1021001*/

		/* IO強制終了処理中にタイムアウトした事を記録する */
		rcmnd->p_io_cancel_flag_remote = HVR_RCMND_IOC_TIMEOUT;
		
		rc = hvr_p_sec_error_handle(rcmnd, hrdev);
		if (rc != 0) {
			/* あり得ないケース。トレースのラベルを変更する */
			trc_data1.label = 65;			/*P1021001*/
		}
		/*hvr_p_sec_error_handleでcmnd_lockを解放しているため
		 * 再度確保する */
		spin_lock(&rcmnd->cmnd_lock);
		spin_unlock(&hrdev->hrdev_lock);
		hvr_try_complete_req(hrdev, rcmnd,		/*P1020824*/
			HVR_IODONE_TYPE_VOL_REMOTE, irq);
	} else {
/*P1020833 end*/
		spin_unlock(&rcmnd->cmnd_lock);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		trc_data1.label = 100;				/*P1020732*/
	}

/*P1021001 begin*/
	trc_data1.p_io_cancel_flag_remote = rcmnd->p_io_cancel_flag_remote;
	hvr_global_trc(HVR_TRC_IOERR, HVR_T_P_SEC_IODONE_TIMEOUT,
		&trc_data1, sizeof(trc_data1));
/*P1021001 end*/
}

/*# ********************************************************************
TO3 EBS1へのIOタイムアウト処理

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	rpl_cmnd->cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
void hvr_p_local_io_timeout(struct timer_list *rtimer)		/*P1020951*/
{
	struct hvr_rpl_cmnd	*rcmnd;		/* タイムアウトが発生したIOの
						 * rcmnd
						 */
	struct hvr_rpl_device	*hrdev;
	int			rpl_id_local;	/* ローカルボリュームのrpl_id */
	unsigned long		irq_rdev;
	unsigned long		irq_cmnd;
	struct hvr_t_p_local_io_timeout trc_data1;		/*P1020951*/


	/* タイムアウトが発生したrcmndを取得する */
	rcmnd = from_timer(rcmnd, rtimer, p_tm_local_io_timer);

	hrdev = rcmnd->hrdev;
	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq_cmnd);

/*P1021001 begin*/
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	trc_data1.hrdev			= hrdev;
	trc_data1.mrmng_update_done	= hrdev->rinfo.mrmng_update_done;
	trc_data1.rcmnd			= rcmnd;
	trc_data1.type			= rcmnd->type;
	trc_data1.ioseq			= rcmnd->ioseq;
	trc_data1.req_local		= rcmnd->req_local;
/*P1021001 end*/

/*P1020951 begin*/
	/* 管理領域IOかユーザIOか確認 */
	if (rcmnd->type == HVR_RCMND_TYPE_MRMNG_UPD) {
		/* 管理領域の更新が完了済みの場合は何もしない */
		if (hrdev->rinfo.mrmng_update_done != 0) {
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_cmnd);
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);

/*P1021001 begin*/
			trc_data1.label = 10;
			hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_P_LOCAL_IO_TIMEOUT,	/*P1020951*/
				&trc_data1, sizeof(trc_data1));
/*P1021001 end*/
			return;
		}

	} else {
/*P1020993 begin*/
		/* タイムアウトが発生したrcmndが既に解放待ち状態の場合は
		 * 何もしない
		 */
		rpl_id_local = hvr_get_hvdev_rpl_id(hrdev, HVR_VOL_TYPE_LOCAL);
		trc_data1.rpl_id_local = rpl_id_local;				/*P1021001*/
		trc_data1.complete_io = rcmnd->complete_io[rpl_id_local];	/*P1021001*/
		if (rcmnd->ioseq_no_use == HVR_RCMND_IOSEQ_USE) {		/*P1021042*/
			if (hvr_p_check_rcmnd_completed(hrdev, rcmnd) == 1) {
				spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_cmnd);	/*P1021002*/
				spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);

/*P1021001 begin*/
				trc_data1.label = 20;
				hvr_global_trc(HVR_TRC_IOERR,
					HVR_T_P_LOCAL_IO_TIMEOUT, 	/*P1020951*/
					&trc_data1, sizeof(trc_data1));
/*P1021001 end*/
				return;
			}
		}								/*P1021042*/
/*P1020993 end*/

		/* ユーザIOが完了済みの場合は何もしない */
		if (rcmnd->complete_io[rpl_id_local] == 1) {
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_cmnd);
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);

/*P1021001 begin*/
			trc_data1.label = 30;
			hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_P_LOCAL_IO_TIMEOUT, 	/*P1020951*/
				&trc_data1, sizeof(trc_data1));
/*P1021001 end*/
			return;
		}

/*P1021208 begin*/
		/* ユーザIOが発行前の場合は何もしない */
		if (rcmnd->issue_io[rpl_id_local] == 0) {
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_cmnd);
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);

			trc_data1.label = 35;
			hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_P_LOCAL_IO_TIMEOUT,
				&trc_data1, sizeof(trc_data1));
			return;
		}
/*P1021208 end*/
	}
/*P1020951 end*/

/*P1021245 begin*/
	/* hab disable対象の制御グループに属する擬似デバイスが使用しているNVMeボリュームと
	 * 同じボリュームを使用している制御グループ外の擬似デバイスへのIOもリセットの影響を受けて
	 * IOエラーになる。このケースではsysfsのリセット完了を待ってからリトライするため、
	 * 一度requestを解放し、sysfsが完了してから再確保する。
	 * たまたまrequest解放後とタイムアウトでタイミングが重なってしまった場合は何もしない */
	if (rcmnd->req_local == NULL) {
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_cmnd);
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);

			trc_data1.label = 37;
			hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_P_LOCAL_IO_TIMEOUT,
				&trc_data1, sizeof(trc_data1));
			return;
	}
/*P1021245 end*/

/*P1021001 begin*/
	trc_data1.label = 40;
	hvr_global_trc(HVR_TRC_IOERR,
		HVR_T_P_LOCAL_IO_TIMEOUT, 			/*P1020951*/
		&trc_data1, sizeof(trc_data1));
/*P1021001 end*/

	/* リセットでもIO応答が返らない場合に備えてタイムアウトを設定する。
	 * IO中断成功後、HVRDがIOをリトライするときにはタイムアウトは元の無効値に戻す */
	rcmnd->req_local->timeout = HVR_IO_RESCUE_TIMEOUT;	/*P1021177*/
	/* EBS1へリセット発行 */				/*P1020951*/
	hvr_abort_request(rcmnd->req_local);			/*P1020951*/

	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_cmnd);
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);

}


/*P1020951 hvr_p_local_io_timeout_rplmng() delete*/

/*# *******************************************************************
タイマーの削除を試みる。

返り値
 なし

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_try_to_del_timer_sync(struct timer_list *timer)
{
	return try_to_del_timer_sync(timer);
}

/*# *******************************************************************
レプリケーション用擬似デバイスへのIO関連タイマ設定
(監視開始済みタイマの期限変更禁止版)

返り値
 なし

ロック
 必須条件:	rpl_cmnd->cmnd_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
**********************************************************************/
/*P1021014 begin*/
void hvr_add_timer(
		int timer_type,			/*タイマの種類*/
		struct hvr_rpl_cmnd *cmnd)	/*hvr_rpl_cmnd構造体のアドレス*/
{
	hvr_add_timer_internal(timer_type, cmnd, HVR_TIMER_NO_MODIFY);
}
/*# *******************************************************************
レプリケーション用擬似デバイスへのIO関連タイマ設定
(監視開始済みタイマの期限変更許可版)

返り値
 なし

ロック
 必須条件:	rpl_cmnd->cmnd_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本関数は一度もhvr_add_timer*関数を呼び出して初期化した事が無いタイマーを
 指定しても呼び出すことができる
**********************************************************************/
void hvr_mod_timer(							/*P1021025*/
		int timer_type,			/*タイマの種類*/
		struct hvr_rpl_cmnd *cmnd)	/*hvr_rpl_cmnd構造体のアドレス*/
{
	hvr_add_timer_internal(timer_type, cmnd, HVR_TIMER_MODIFY);
}

/*# *******************************************************************
レプリケーション用擬似デバイスへのIO関連タイマ設定

返り値
 なし

ロック
 必須条件:	rpl_cmnd->cmnd_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 expire_modifyにHVR_TIMER_MODIFYが指定された

**********************************************************************/
void hvr_add_timer_internal(
		int timer_type,			/*タイマの種類*/
		struct hvr_rpl_cmnd *cmnd,	/*hvr_rpl_cmnd構造体のアドレス*/
		int expire_modify)		/*タイマーが監視中の場合
						 *期限の変更を許可するか否か*/
{
/*P1021014 end*/
	struct timer_list	*timer;
	unsigned long		timeout;
	void			*fn;
	int			status;
	struct hvr_t_add_timer_interr trc_data1;
	struct hvr_t_add_timer trc_data2;
	
	/* タイマーの状態を取得する */
	switch (timer_type) {
/*P1020951 TO_P1 delete*/
	case HVR_TM_P_SEC_IODONE:
		status = cmnd->p_tm_sec_iodone_status;
		break;
	case HVR_TM_P_LOCAL_IO:
		status = cmnd->p_tm_local_io_status;
		break;
	case HVR_TM_S_LOCAL_IO:
		status = cmnd->s_tm_local_io_status;
		break;
	case HVR_TM_S_BM_IO:
		status = cmnd->s_tm_bm_io_status;
		break;
	case HVR_TM_S_RPL_IODONE:
		status = cmnd->s_tm_rpl_iodone_status;
		break;
	default:
		/* タイマーの種類が不明な場合(あり得ない)は
		 * 何もしない
		 */
		trc_data1.label = 10;
		trc_data1.arg_timer_type = timer_type;
		trc_data1.cmnd = cmnd;
		trc_data1.status = 0;
		trc_data1.timer_fn = 0;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_ADD_TIMER_INTERR,
			&trc_data1, sizeof(trc_data1));
		return;
	}

	/* すでにタイマ起動している場合かつ期限変更不可な場合はreturnする *//*P1021014*/
	if ((status == HVR_TM_STS_ACTIVE) &&				    /*P1021014*/
	    (expire_modify == HVR_TIMER_NO_MODIFY)) {			    /*P1021014*/
		trc_data2.label = 10;
		trc_data2.arg_timer_type = timer_type;
		trc_data2.cmnd = cmnd;
		trc_data2.status = status;
		trc_data2.timer_fn = 0;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_ADD_TIMER,
			&trc_data2, sizeof(trc_data2));
		return;
	}

	/* タイマに設定する情報をセット */
	switch (timer_type) {
/*P1020951 TO_P1 delete*/
	case HVR_TM_P_SEC_IODONE:
		timer = &cmnd->p_tm_sec_iodone_timer;
/*P1020951 begin*/
		/* リトライアウト時刻が設定されており、
		 * タイムアウト時刻がリトライアウト時刻を超えていたら
		 * リトライアウトフラグを立て、リトライアウト時刻までとする
		 */
		if ((cmnd->rcount[cmnd->rpl_id_pair].retryout_time != 0) &&
		    (jiffies + cmnd->p_tm_sec_iodone_to_hz >=
		     cmnd->rcount[cmnd->rpl_id_pair].retryout_time)) {
			timeout = cmnd->rcount[cmnd->rpl_id_pair].retryout_time;
		} else {
			timeout = jiffies + cmnd->p_tm_sec_iodone_to_hz;
		}
/*P1020951 end*/
/*P1021017 begin*/
// 以下の処理でリトライ回数が減ることによって
// ヒートランでセカンダリ側で分割したパケットがすべて受信できず
// すぐにStale化したため現時点ではコメントアウトする
//		/* 次回のパケット再送のタイムアウト時間を2倍にする */	/*P1020998*/
//		cmnd->p_tm_sec_iodone_to_hz *= 2;		/*P1020998*/
/*P1021017 end*/
		cmnd->p_tm_sec_iodone_to_fn = hvr_p_sec_iodone_timeout;
		fn = cmnd->p_tm_sec_iodone_to_fn;
		cmnd->p_tm_sec_iodone_start_time = jiffies;
		cmnd->p_tm_sec_iodone_status = HVR_TM_STS_ACTIVE;
		break;
	case HVR_TM_P_LOCAL_IO:
		timer = &cmnd->p_tm_local_io_timer;
/*P1020951 begin*/
		/* リトライアウト時刻が設定されており、
		 * タイムアウト時刻がリトライアウト時刻を超えていたら
		 * リトライアウトフラグを立て、リトライアウト時刻までとする
		 */
		if ((cmnd->rcount[cmnd->rpl_id_local].retryout_time != 0) &&
		    (jiffies + cmnd->p_tm_local_io_to_hz >=
		     cmnd->rcount[cmnd->rpl_id_local].retryout_time)) {
			timeout = cmnd->rcount[cmnd->rpl_id_local].retryout_time;
		} else {
			timeout = jiffies + cmnd->p_tm_local_io_to_hz;
		}
		cmnd->p_tm_local_io_to_fn = hvr_p_local_io_timeout;
/*P1020951 end*/
		fn = cmnd->p_tm_local_io_to_fn;
		cmnd->p_tm_local_io_start_time = jiffies;
		cmnd->p_tm_local_io_status = HVR_TM_STS_ACTIVE;
		break;

	case HVR_TM_S_LOCAL_IO:
		timer = &cmnd->s_tm_local_io_timer;
/*P1020996 begin*/
		/* リトライアウト時刻が設定されており、
		 * タイムアウト時刻がリトライアウト時刻を超えていたら
		 * リトライアウトフラグを立て、リトライアウト時刻までとする
		 */
		if ((cmnd->rcount[cmnd->rpl_id_local].retryout_time != 0) &&
		    (jiffies + cmnd->s_tm_local_io_to_hz >=
		     cmnd->rcount[cmnd->rpl_id_local].retryout_time)) {
			timeout = cmnd->rcount[cmnd->rpl_id_local].retryout_time;
		} else {
			timeout = jiffies + cmnd->s_tm_local_io_to_hz;
		}
/*P1020996 end*/
		cmnd->s_tm_local_io_to_fn = hvr_s_local_io_timeout;
		fn = cmnd->s_tm_local_io_to_fn;
		cmnd->s_tm_local_io_start_time = jiffies;
		cmnd->s_tm_local_io_status = HVR_TM_STS_ACTIVE;
		break;

	case HVR_TM_S_BM_IO:
		timer = &cmnd->s_tm_bm_io_timer;
/*P1021032 begin*/
		/* リトライアウト時刻が設定されており、
		 * タイムアウト時刻がリトライアウト時刻を超えていたら
		 * リトライアウトフラグを立て、リトライアウト時刻までとする
		 */
		if ((cmnd->rcount[cmnd->rpl_id_pair].retryout_time != 0) &&
		    (jiffies + cmnd->s_tm_bm_io_to_hz >=
		     cmnd->rcount[cmnd->rpl_id_pair].retryout_time)) {
			timeout = cmnd->rcount[cmnd->rpl_id_pair].retryout_time;
		} else {
			timeout = jiffies + cmnd->s_tm_bm_io_to_hz;
		}
		
		/* 2回目以降のpkt1再送要求タイムアウト時間は400msにする */
		cmnd->s_tm_bm_io_to_hz = HVR_MSEC_TO_HZ(HVR_RCV_BM_TIMEOUTS_TO_MS);
/*P1021032 end*/
		cmnd->s_tm_bm_io_to_fn = hvr_s_bm_io_timeout;
		fn = cmnd->s_tm_bm_io_to_fn;
		cmnd->s_tm_bm_io_start_time = jiffies;
		cmnd->s_tm_bm_io_status = HVR_TM_STS_ACTIVE;
		break;

	case HVR_TM_S_RPL_IODONE:
		timer = &cmnd->s_tm_rpl_iodone_timer;
/*P1020986 begin*/
		/* リトライアウト時刻が設定されており、
		 * タイムアウト時刻がリトライアウト時刻を超えていたら
		 * リトライアウトフラグを立て、リトライアウト時刻までとする
		 */
		if ((cmnd->rcount[cmnd->rpl_id_pair].retryout_time != 0) &&
		    (jiffies + cmnd->s_tm_rpl_iodone_to_hz >=
		     cmnd->rcount[cmnd->rpl_id_pair].retryout_time)) {
			timeout = cmnd->rcount[cmnd->rpl_id_pair].retryout_time;
		} else {
			timeout = jiffies + cmnd->s_tm_rpl_iodone_to_hz;
		}
/*P1020986 end*/
		/* 次回のパケット再送のタイムアウト時間を2倍にする */	/*P1020998*/
		cmnd->s_tm_rpl_iodone_to_hz *= 2;		/*P1020998*/
		cmnd->s_tm_rpl_iodone_to_fn = hvr_s_rpl_iodone_timeout;
		fn = cmnd->s_tm_rpl_iodone_to_fn;
		cmnd->s_tm_rpl_iodone_start_time = jiffies;
		cmnd->s_tm_rpl_iodone_status = HVR_TM_STS_ACTIVE;
		break;

	default:
		/* タイマーの種類が不明な場合(あり得ない)は
		 * 何もしない
		 */
		trc_data1.label = 20;
		trc_data1.arg_timer_type = timer_type;
		trc_data1.cmnd = cmnd;
		trc_data1.status = status;
		trc_data1.timer_fn = 0;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_ADD_TIMER_INTERR,
			&trc_data1, sizeof(trc_data1));
		return;
	}
	
	/* タイマを起動またはタイマ期限の変更をする */	/*P1021014*/
	/* 既に監視中またはコールバック起動中のタイマに対し
	 * timer_setupを呼び出すとタイマのリストやフラグを破壊するため
	 * 呼び出さない */
	if ((status != HVR_TM_STS_ACTIVE) &&		/*P1021014*/
	    (status != HVR_TM_STS_FIRED)) {		/*P1021014*/
		timer_setup(timer, fn, 0);
	}						/*P1021014*/
	timer->expires = timeout;
	mod_timer(timer, timeout);

}

/*# *******************************************************************
hvr_add_timerで設定したタイマクリア

返り値
 HVR_TIMER_DELETE	: 引数で指定された種類のタイマーを停止した
 HVR_TIMER_NO_DELETE	: 引数で指定された種類のタイマーを停止しなかった

ロック
 必須条件:	rpl_cmnd->cmnd_lock
 確保解放:	無し
 解放確保:	rpl_cmnd->cmnd_lock
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_delete_timer(
	int timer_type,			/* タイマーの種類 */
	struct hvr_rpl_cmnd *cmnd,	/* 削除するタイマーを含む */
	int delete_sync,		/* タイマーが既に実行中の場合、
					 * 関数が完了するまで
					 * タイマーの削除を待つか
					 */
	unsigned long *irq)
{
	int timer_deleted;

	struct timer_list	*timer;
	int			status;
	// struct hvr_t_delete_timer trc_data1;			    /*P1020955*/
	struct hvr_t_delete_timer_interr trc_data2;

	timer_deleted = HVR_TIMER_NO_DELETE;

	/* タイマーの状態を取得する */
	switch (timer_type) {
/*P1020951 TO_P1 delete*/

	case HVR_TM_P_SEC_IODONE:
		status = cmnd->p_tm_sec_iodone_status;
		timer = &cmnd->p_tm_sec_iodone_timer;
		break;

	case HVR_TM_P_LOCAL_IO:
		status = cmnd->p_tm_local_io_status;
		timer = &cmnd->p_tm_local_io_timer;
		break;
	
	case HVR_TM_S_LOCAL_IO:
		status = cmnd->s_tm_local_io_status;
		timer = &cmnd->s_tm_local_io_timer;
		break;

	case HVR_TM_S_BM_IO:
		status = cmnd->s_tm_bm_io_status;
		timer = &cmnd->s_tm_bm_io_timer;
		break;

	case HVR_TM_S_RPL_IODONE:
		status = cmnd->s_tm_rpl_iodone_status;
		timer = &cmnd->s_tm_rpl_iodone_timer;
		break;
	
	default:
		/* タイマーの種類が不明な場合(あり得ない)は
		 * 何もせずreturnする
		 */
		trc_data2.label = 10;
		trc_data2.arg_timer_type = timer_type;
		trc_data2.cmnd = cmnd;
		trc_data2.status = 0;
		trc_data2.timer_fn = 0;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_DELETE_TIMER_INTERR,
			&trc_data2, sizeof(trc_data2));
		return HVR_TIMER_NO_DELETE;
	}

	/* タイマが有効でない場合(設定済でも起動中でもない)はreturnする */
	if ((status != HVR_TM_STS_ACTIVE) &&
	   (status != HVR_TM_STS_FIRED)) {
/*P1020955 begin*/
		// trc_data1.label = 10;
		// trc_data1.arg_timer_type = timer_type;
		// trc_data1.cmnd = cmnd;
		// trc_data1.status = status;
		// trc_data1.timer_fn = 0;
		// hvr_global_trc(HVR_TRC_MAIN, HVR_T_DELETE_TIMER,
		// 	&trc_data1, sizeof(trc_data1));
/*P1020955 end*/
		return HVR_TIMER_NO_DELETE;
	}
	
	/* delete_syncフラグがON(1)の場合、削除対象のタイマーの
	 * タイムアウトハンドラが実行していた場合完了するまで
	 * 待ってからタイマーを削除する。
	 */
	if (delete_sync == 1) {
		spin_unlock_irqrestore(&cmnd->cmnd_lock, *irq);
		del_timer_sync(timer);
		spin_lock_irqsave(&cmnd->cmnd_lock, *irq);
	} else {
		del_timer(timer);
	}
	
	switch (timer_type) {
/*P1020951 TO_P1 delete*/
	case HVR_TM_P_SEC_IODONE:
		cmnd->p_tm_sec_iodone_status = HVR_TM_STS_DEAD;
		break;
	case HVR_TM_P_LOCAL_IO:
		cmnd->p_tm_local_io_status = HVR_TM_STS_DEAD;
		break;
	case HVR_TM_S_LOCAL_IO:
		cmnd->s_tm_local_io_status = HVR_TM_STS_DEAD;
		break;
	case HVR_TM_S_BM_IO:
		cmnd->s_tm_bm_io_status = HVR_TM_STS_DEAD;
		break;
	case HVR_TM_S_RPL_IODONE:
		cmnd->s_tm_rpl_iodone_status = HVR_TM_STS_DEAD;
		break;
	default:
		/* タイマーの種類が不明な場合(あり得ない)は
		 * 何もせずreturnする
		 */
		trc_data2.label = 20;
		trc_data2.arg_timer_type = timer_type;
		trc_data2.cmnd = cmnd;
		trc_data2.status = 0;
		trc_data2.timer_fn = 0;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_DELETE_TIMER_INTERR,
			&trc_data2, sizeof(trc_data2));
		return HVR_TIMER_NO_DELETE;
	}
	return HVR_TIMER_DELETE;
}

/*# ********************************************************************
プライマリ側タイマキャンセル用workqueue

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
void hvr_p_timer_cancel_work(struct work_struct *work)
{
	struct hvr_rpl_cmnd *rcmnd;
	unsigned long irq;

/*P1020951 TO_P1 delete*/
	int p2_deleted;
	int p3_deleted;

	rcmnd = container_of(work, struct hvr_rpl_cmnd, timer_cancel_work);

	/* タイマを全てキャンセルする */
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
/*P1020951 TO_P1 delete*/
	/* TO_P2(セカンダリへのIO完了タイムアウト) */
	p2_deleted = hvr_delete_timer(HVR_TM_P_SEC_IODONE, rcmnd, 1, &irq);
	/* TO_P3(ローカルボリュームへのIO(管理領域含む)タイムアウト) */
	p3_deleted = hvr_delete_timer(HVR_TM_P_LOCAL_IO, rcmnd, 1, &irq);
	/* タイマのキャンセルによりrpl_cmndを参照しなくなるため参照カウンタを減らす */
/*P1020951 TO_P1 delete*/
	if (p2_deleted == HVR_TIMER_DELETE) {
		hvr_dec_rcmnd_refcount(rcmnd);		/* TO_P2完 */
	}
	if (p3_deleted == HVR_TIMER_DELETE) {
		hvr_dec_rcmnd_refcount(rcmnd);		/* TO_P3完 */
	}
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);

}


/*# *******************************************************************
セカンダリ側のタイマをキャンセルする

返り値
 0: rcmnd解放ワークキューが起動しなかった
 1: rcmnd解放ワークキューが起動した。
 
ロック
 必須条件:	無し
 確保解放:	cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし

**********************************************************************/
int hvr_s_timer_cancel(
	struct hvr_rpl_cmnd *rcmnd)
{
	unsigned long irq;
	int s1_deleted;
	int s2_deleted;
	int s3_deleted;
	int dec_count;	/*P1021077*/
	int rc;
	struct hvr_t_s_timer_cancel_enter trc_data1;
	struct hvr_t_s_timer_cancel_ret   trc_data2;
	

	rc = 0;
	dec_count = 0; 	/*P1021077*/
/*P1020955 begin*/
	// memset((void *)&trc_data1, 0, sizeof(trc_data1));
	// trc_data1.line_num = __LINE__;
	// hvr_global_trc(HVR_TRC_MAIN,
	// 	HVR_T_S_TIMER_CANCEL_ENTER,
	// 	&trc_data1, sizeof(trc_data1));
/*P1020955 end*/

	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	
	/* TO_S1(EBS2へのIOタイマ)をキャンセルする
	 * (del_timer_sync)
	 */
	s1_deleted = hvr_delete_timer(HVR_TM_S_LOCAL_IO, rcmnd, 1, &irq);
	
	/* TO_S2(受信ビットマップ送信待ち用のタイマ)をキャンセルする
	 * (del_timer_sync)
	 */
	s2_deleted = hvr_delete_timer(HVR_TM_S_BM_IO, rcmnd, 1, &irq);
	
	/* TO_S3(パケット③受信待ちタイマ)をキャンセルする
	 * (del_timer_sync)
	 */
	s3_deleted = hvr_delete_timer(HVR_TM_S_RPL_IODONE, rcmnd, 1, &irq);
	
	/* hvr_delete_timer内でタイマ設定済みフラグはoffにしているため、
	 * ここではrcmnd_refcountの減算だけをする
	 */
/*P1021077 delete*/
	if (s1_deleted == HVR_TIMER_DELETE) {
		hvr_dec_rcmnd_refcount(rcmnd);	/* c:EBS2へのIOタイマ起動中 */
		dec_count++;	/*P1021077*/
	}
	
	if (s2_deleted == HVR_TIMER_DELETE) {
		hvr_dec_rcmnd_refcount(rcmnd);	/* d:受信bitmapタイマ中 */
		dec_count++;	/*P1021077*/
	}
	
	if (s3_deleted == HVR_TIMER_DELETE) {
		hvr_dec_rcmnd_refcount(rcmnd);	/* e:パケット③受信待ちタイマ中 */
		dec_count++;	/*P1021077*/
	}
	
	if (dec_count != 0) {	/*P1021077*/
		/* rcmndの解放処理がスケジュールされた */
		rc = 1;
	}

	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
	
/*P1020955 begin*/
	// memset((void *)&trc_data2, 0, sizeof(trc_data2));
	// trc_data2.line_num = __LINE__;
	// hvr_global_trc(HVR_TRC_MAIN,
	// 	HVR_T_S_TIMER_CANCEL_RET,
	// 	&trc_data2, sizeof(trc_data2));
/*P1020955 end*/
	return rc;
}

/*# ********************************************************************
TO_S1 EBS2へのIOタイムアウト(ユーザデータwriteと管理領域更新共通)

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	rdev_lock、cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
void hvr_s_local_io_timeout(
	struct timer_list *rtimer)
{
	struct hvr_rpl_cmnd *rcmnd;
	struct hvr_rpl_device *hrdev;
	struct request *req;
	unsigned long irq_rdev;
	unsigned long irq;
	int rc;
	int rpl_id;
	struct hvr_t_s_local_io_timeout trc_data1;		/*P1021001*/
	
	
	/* タイムアウトが発生したrcmndを取得する */
	rcmnd = from_timer(rcmnd, rtimer, s_tm_local_io_timer);
	hrdev = rcmnd->hrdev;

	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);

	rpl_id = hvr_get_hvdev_rpl_id(hrdev, HVR_VOL_TYPE_LOCAL);
	
/*P1021001 begin*/
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	trc_data1.hrdev			= hrdev;
	trc_data1.mrmng_update_done	= hrdev->rinfo.mrmng_update_done;
	trc_data1.rcmnd			= rcmnd;
	trc_data1.type			= rcmnd->type;
	trc_data1.rpl_id_local		= rpl_id;
	trc_data1.ioseq			= rcmnd->ioseq;
	trc_data1.complete_io		= rcmnd->complete_io[rpl_id];
	trc_data1.req_local		= rcmnd->req_local;
/*P1021001 end*/

/*P1020996 begin*/
	/* 管理領域IOかユーザIOか確認 */
	if (rcmnd->type == HVR_RCMND_TYPE_MRMNG_UPD) {
		/* 管理領域の更新が完了済みの場合は何もしない */
		if (hrdev->rinfo.mrmng_update_done != 0) {
			/* 完了済みの場合は、cmnd_lock,rdev_lockを解放して終了 */
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
			
/*P1021001 begin*/
			trc_data1.label = 10;
			hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_S_LOCAL_IO_TIMEOUT, 
				&trc_data1, sizeof(trc_data1));
/*P1021001 end*/
			return;
		}
	} else {
		/* 完了済seq_noからすでに完了済みのIOかどうかをチェックする。*/
		rc = hvr_s_check_ioseq_completed(hrdev, rcmnd->ioseq);
		if (rc == 1) {
			/* 完了済みの場合は、cmnd_lock,rdev_lockを解放して終了 */
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
			
/*P1021001 begin*/
			trc_data1.label = 20;
			hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_S_LOCAL_IO_TIMEOUT, 
				&trc_data1, sizeof(trc_data1));
/*P1021001 end*/
			return;
		}
		
		/* EBS2へのiodone済みフラグがセットされている場合は、
		 * cmnd_lock(IO), rdev_lockを解放して終了する。
		 */
		if (rcmnd->complete_io[rpl_id] == 1) {
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
			
/*P1021001 begin*/
			trc_data1.label = 30;
			hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_S_LOCAL_IO_TIMEOUT, 
				&trc_data1, sizeof(trc_data1));
/*P1021001 end*/
			return;
		}
	}
/*P1020996 end*/

	req = rcmnd->req_local;

	/* リセットでもIO応答が返らない場合に備えてタイムアウトを設定する。
	 * IO中断成功後、HVRDがIOをリトライするときにはタイムアウトは元の無効値に戻す */
	req->timeout = HVR_IO_RESCUE_TIMEOUT;	/*P1021177*/

	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);

/*P1021001 begin*/
	trc_data1.label = 40;
	hvr_global_trc(HVR_TRC_IOERR,
		HVR_T_S_LOCAL_IO_TIMEOUT, 
		&trc_data1, sizeof(trc_data1));
/*P1021001 end*/

	/* 対象のIOに対するNVMe Abort Command(中断要求)をEBS2へ要求する。
	 * 後処理はこのAbort Commandにより中断されたIOのiodoneで判定する）
	 */
	hvr_abort_request(req);					/*P1020996*/

	return;
}

/*# ********************************************************************
TO_S2 bitmap送信タイマのタイムアウト

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	rdev_lock、cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
void hvr_s_bm_io_timeout(
	struct timer_list *rtimer)
{
	struct hvr_rpl_cmnd *rcmnd;
	struct hvr_rpl_device *hrdev;
	unsigned long irq;
	unsigned int is_bm_full;
	int rc;
	int i;	/*P1021250*/
	unsigned long current_time;
	unsigned long retryout_time;
	
	struct hvr_t_s_bm_io_timeout_enter trc_data1;
	struct hvr_t_s_bm_io_timeout_ret   trc_data2;
	struct hvr_t_s_bm_io_timeout_err   trc_data3;
/*P1021077 delete*/

	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_S_BM_IO_TIMEOUT_ENTER,
		&trc_data1, sizeof(trc_data1));
	
	/* タイムアウトが発生したrcmndを取得する */
	rcmnd = from_timer(rcmnd, rtimer, s_tm_bm_io_timer);
	hrdev = rcmnd->hrdev;
	
	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	
	/* 完了済seq_noからすでに完了済みのIOかどうかをチェックする。*/
	rc = hvr_s_check_ioseq_completed(hrdev, rcmnd->ioseq);
	if (rc == 1) {
		/* 完了済みの場合は、rdev_lockを解放して終了 */
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		
		memset((void *)&trc_data3, 0, sizeof(trc_data3));
		trc_data3.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_S_BM_IO_TIMEOUT_ERR,
			&trc_data3, sizeof(trc_data3));
		return;
	}
	
	spin_lock(&rcmnd->cmnd_lock);
	spin_unlock(&hrdev->hrdev_lock);
	
	/* rcmnd(IO)に擬似デバイスへのIO完了済フラグがセットされている場合は、
	 * すでにpkt③が届いているので、rcmnd_refcountを-1して終了する。
	 */
	if (rcmnd->rpl_complete_io == HVR_RPL_IO_COMPLETE) {
/*P1021062 delete*/		
		memset((void *)&trc_data3, 0, sizeof(trc_data3));
		trc_data3.rpl_io_complete = rcmnd->rpl_complete_io;
		
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
		trc_data3.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_S_BM_IO_TIMEOUT_ERR,
			&trc_data3, sizeof(trc_data3));
		return;
	}
	
	/* bitmapの送信が必要かチェックする。*/
	current_time = jiffies;
	/* retryout_time(リトライを打ち切る時間)は
	 * sec側のretryout_time時間を設定する。
	 */
	retryout_time = 					/*P1021032*/
	    rcmnd->rcount[rcmnd->rpl_id_pair].retryout_time;	/*P1021032*/
	
	is_bm_full = bitmap_full(rcmnd->recv_pkt_bitmap,
				 rcmnd->nr_pkts);
/*P1021032 begin*/
	/* 独自トレースに出力する情報を格納する。*/
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	trc_data2.is_bm_full = is_bm_full;
	trc_data2.s_tm_retry_bm_io_cur_count = rcmnd->s_tm_retry_bm_io_cur_count;
	trc_data2.current_time  = current_time;
	trc_data2.retryout_time = retryout_time;
/*P1021032 end*/
	
	if (is_bm_full == 0) {
		/* パケットがすべて受信できていない */
/*P1021032 begin*/
		/* 01-02では時間上限でリトライアウトを打ち切っている。
		 * そのため、回数上限は設定しない。
		 */
//		if ((rcmnd->s_tm_retry_bm_io_max_count > 
//		     rcmnd->s_tm_retry_bm_io_cur_count) &&
//		    (retryout_time > current_time)) {
		if (retryout_time > current_time) {
/*P1021032 end*/
			trc_data2.line_num = __LINE__;		/*P1021032*/
			rcmnd->type = HVR_RCMND_TYPE_SEND_BM;	/*P1021032*/
			
			/* リトライ回数上限、タイムアウト上限に
			 * 達していない場合(再送する場合)
			 */
			rcmnd->rcmnd_refcount++;	/* f:受信bitmap送信中 */
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
			
			/* 送信用キューにbimap送信するrcmndをキューイングする*/
			hvr_s_queue_rcmnd_task(rcmnd, HVR_RCMND_TYPE_SEND_BM);
			
			/* TO_S2(受信ビットマップ送信待ち用のタイマ)を
			 * 再度起動する(add_timer)
			 */
			spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
			hvr_mod_timer(HVR_TM_S_BM_IO, rcmnd);	/*P1021062*//*P1021025*/
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
			
		} else {
			/* リトライ回数上限、タイムアウト上限に達している場合
			 * (再送しない場合)
			 */
			trc_data2.line_num = __LINE__;		/*P1021032*/
/*P1021250 begin*/
			rcmnd->pkt1_processed_cnt = bitmap_weight(rcmnd->recv_pkt_bitmap, rcmnd->nr_pkts);
			for (i=0; i<rcmnd->pkt1_processed_cnt; i++) {
				hvr_dec_recv_pkt_count(rcmnd, __LINE__, i);	/*P1021291*/
			}
/*P1021250 end*/
/*P1021077 delete*/
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
			
			/*※pkt②でパケット揃わなかったことを通知するかは別途要検討。★*/
		}
	} else {
		/* すべてのパケット受信済みの場合(再送しない場合)は、
		 * 何もせずに終わる。
		 */						/*P1021032*/
		trc_data2.line_num = __LINE__;			/*P1021032*/
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
	}
/*P1021032 delete*/
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_S_BM_IO_TIMEOUT_RET,
		&trc_data2, sizeof(trc_data2));
	
	return;
}

/*# ********************************************************************
TO_S3擬似デバイスへのIO完了pkt③受信待ち

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	rdev_lock、cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
void hvr_s_rpl_iodone_timeout(
	struct timer_list *rtimer)
{
	struct hvr_rpl_cmnd *rcmnd;
	struct hvr_rpl_device *hrdev;
	unsigned long irq_rdev;
	unsigned long irq;
	int rc;
	struct hvr_nvme_request *nvme;				/*P1021001*/
	struct hvr_t_s_rpl_iodone_timeout trc_data1;		/*P1021001*/
/*P1021077 delete*/


	/* タイムアウトが発生したrcmndを取得する */
	rcmnd = from_timer(rcmnd, rtimer, s_tm_rpl_iodone_timer);
	hrdev = rcmnd->hrdev;
	
	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
/*P1021001 begin*/
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	trc_data1.hrdev			= hrdev;
	trc_data1.rcmnd			= rcmnd;
	trc_data1.ioseq			= rcmnd->ioseq;
	trc_data1.rpl_complete_io	= rcmnd->rpl_complete_io;
	trc_data1.req_local		= rcmnd->req_local;
	if (rcmnd->req_local != NULL) {
		trc_data1.cmd_flags	= rcmnd->req_local->cmd_flags;
		trc_data1.req_op	= req_op(rcmnd->req_local);

		nvme = hvr_get_nvme_request(rcmnd->req_local);
		if (nvme != NULL) {
			trc_data1.retries = nvme->retries;
			trc_data1.status  = nvme->status;
		}
	}
/*P1021001 end*/

	/* 完了済seq_noからすでに完了済みのIOかどうかをチェックする。*/
	rc = hvr_s_check_ioseq_completed(hrdev, rcmnd->ioseq);
	
	if (rc == 1) {
		/* 完了済みの場合は終了 */
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);	/*P1021001*/
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		
		return;
	}
	
	
	/* rcmnd(IO)に擬似デバイスへのIO完了済フラグがセットされている場合は、
	 * pkt③を受信して、すでに完了処理が動作済みなので
	 * cmnd_lock(IO),rdev_lockを解放して終了する。
	 */
	if (rcmnd->rpl_complete_io == HVR_RPL_IO_COMPLETE) {
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		
		return;
	}

	/* pkt②の再送が必要かチェックする。*/
	rc = hvr_decide_retry_type_remote(hrdev, rcmnd);	/*P1020986*/
	if (rc == HVR_IO_DO_RETRY) {				/*P1020986*/
		trc_data1.label = 10;				/*P1021001*/

		rcmnd->rcmnd_refcount++;	/* d:パケット②送信中 *//*P1021065*/
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		
		/* 送信用キューに再度完了通知(pkt②)のrcmndをキューイングする */
		hvr_s_queue_rcmnd_task(rcmnd, HVR_RCMND_TYPE_WRITE_CMPL);
	} else {
		trc_data1.label = 20;				/*P1021001*/
/*P1021077 delete*/
		
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
	}

/*P1021001 begin*/
	hvr_global_trc(HVR_TRC_IOERR,
		HVR_T_S_RPL_IODONE_TIMEOUT,
		&trc_data1, sizeof(trc_data1));
/*P1021001 end*/

	return;
}
/*# ********************************************************************
タイマキャンセルとrcmndを解放するwork(secondary)

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	rdev_lock,cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
void hvr_s_cancel_timer_and_free_rpl_cmnd_work(
	struct work_struct *work)
{
	struct hvr_rpl_cmnd *rcmnd;	/* 解放するrcmnd */
	struct hvr_rpl_cmnd *rcmnd_itr;	/* ループ参照用rcmnd*/
	struct hvr_rpl_cmnd *rcmnd_free_last;	/* 解放するrcmndのうち最も
						 * シーケンス番号が大きい要素 */
	struct hvr_rpl_device *hrdev;
	struct hvr_base       *base;
	unsigned long irq_rdev;
	unsigned long irq;
	int rc;
	int i;						/*P1010509*/
	struct hvr_t_cancel_tm_and_free_rpl_cmnd_work_enter trc_data1;
	struct hvr_t_cancel_tm_and_free_rpl_cmnd_work_ret   trc_data2;
	struct hvr_t_cancel_tm_and_free_rpl_cmnd_work_err   trc_data3;
	
	i = 0;						/*P1010509*/
	

	
	rcmnd = container_of(work, struct hvr_rpl_cmnd, rcmnd_free_work);
	hrdev = rcmnd->hrdev;

/*P1020955 begin*/
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	trc_data1.line_num = __LINE__;
	hvr_repl_trc(hrdev,
		HVR_T_CANCEL_TM_AND_FREE_RPL_CMND_WORK_ENTER,
		&trc_data1, sizeof(trc_data1));
/*P1020955 end*/

	/* タイマキャンセル処理を呼び出す */
	rc = hvr_s_timer_cancel(rcmnd);
	if (rc == 1){
		/* タイマキャンセル中に本処理が再スケジュールされたたため、
		   ここでは何もしない*/
		return;
	}

	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);

	/* rcmnd_refcountが1以上の場合は、
	 * cmnd_lock(IO),rdev_lockを解放しリターンする。
	 */
	if (rcmnd->rcmnd_refcount >= 1 ) {
		memset((void *)&trc_data3, 0, sizeof(trc_data3));
		trc_data3.line_num = __LINE__;
		trc_data3.rcmnd = rcmnd;
		trc_data3.rcmnd_refcount = rcmnd->rcmnd_refcount;
		
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CANCEL_TM_AND_FREE_RPL_CMND_WORK_ERR,
			&trc_data3, sizeof(trc_data3));
		return;
	}
	
	list_del_init(&rcmnd->entry);
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
	base = hvr_get_hvr_base();
	
/*P1010509 begin*/
	/* 受信したユーザデータを解放する */
	for (i = 0; i < rcmnd->nr_pkts; i++) {
		if(rcmnd->pages[i] != NULL) {
			mempool_free(rcmnd->pages[i], &base->page_pool);
		}
	}
/*P1010509 end*/
	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
/*P1021250 begin*/
	for (i = 0; i < rcmnd->nr_pkts - rcmnd->pkt1_processed_cnt; i++) {	/*P1010509*/
		hvr_dec_recv_pkt_count(rcmnd, __LINE__, i);	/*P1021291*/
	}
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	trc_data2.ioseq = rcmnd->ioseq;
	trc_data2.nr_pkts = rcmnd->nr_pkts;
	trc_data2.pkt1_processed_cnt = rcmnd->pkt1_processed_cnt;
/*P1021250 end*/
	/* rcmnd_refcountが0の場合は解放待ちリストにキューイングする */
	list_del_init(&rcmnd->entry);
	hvr_list_add_sorted(&rcmnd->entry, &hrdev->wait_free_rpl_cmnd_head, hvr_ioseq_compare_list);

	rcmnd_free_last = NULL;
	/* 完了済seqnoの値を、「解放待ちリスト（昇順ソート済み）内の要素で、
	 * 完了済seqnoから連続しかつ最も大きいシーケンス番号」に更新する。 */
	list_for_each_entry(rcmnd_itr, 
			&hrdev->wait_free_rpl_cmnd_head, entry) {
		if (hvr_ioseq_compare(rcmnd_itr->ioseq, hrdev->completed_ioseq + 1) == 0) {
			hrdev->completed_ioseq = rcmnd_itr->ioseq;
			rcmnd_free_last = rcmnd_itr;
		} 						    /*P1010693*/
		else if (hvr_ioseq_compare(rcmnd_itr->ioseq, hrdev->completed_ioseq + 1) < 0) { /*P1010693*/
			rcmnd_free_last = rcmnd_itr; 		    /*P1010693*/
		}						    /*P1010693*/
		else {						    /*P1010693*/
			/* wait_free_rpl_cmnd_headはシーケンス番号の昇順で
			 * ソートされているため、この条件に一致した時点で
			 * 完了したrcmndのシーケンス番号が歯抜けになっている。
			 * これより後のリストの要素を探索する必要は無い */
			 break;
		}
	}

	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
	/* hrdev->rdev_lockはhvr_free_wait_rpl_cmnd_locked()内で解放する */

	// /* 解放待ちリストに登録されているrcmndを解放する */
	if (rcmnd_free_last != NULL) {
		hvr_free_wait_rpl_cmnd_locked(hrdev, rcmnd_free_last, irq_rdev);
	}
	else {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
	}

	trc_data2.line_num = __LINE__;
	trc_data2.pkt_count = atomic_read(&base->hvr_recv_pkt_count);	/*P1021250*/
	hvr_repl_trc(hrdev,					    /*P1020955*/
		HVR_T_CANCEL_TM_AND_FREE_RPL_CMND_WORK_RET,
		&trc_data2, sizeof(trc_data2));
	
	return;
}

/*P1020994 begin*/
#if 0
/*# ********************************************************************
タイマキャンセルとrcmndを解放するwork(secondary、強制終了時)

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	rdev_lock,cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
void hvr_cancel_timer_and_free_rpl_cmnd_work_force(
	struct work_struct *work)
{
	struct hvr_base *base;

	struct hvr_rpl_device *hrdev;
	struct hvr_rpl_cmnd *rcmnd_itr;
	struct hvr_rpl_cmnd *rcmnd_wq;
	struct hvr_rpl_cmnd *rcmnd_end;

	struct list_head free_tmp_head;	/* 解放するrcmndへのチェイン */
	
	unsigned long irq_rdev;
	unsigned long irq;
	unsigned long irq_timer;		/*P1020994*/

	int s1_deleted;
	int s2_deleted;
	int s3_deleted;
	struct hvr_t_cancel_tm_and_free_rpl_cmnd_work_force_enter trc_data1;
	struct hvr_t_cancel_tm_and_free_rpl_cmnd_work_force_ret   trc_data2;


	base = hvr_get_hvr_base();

	INIT_LIST_HEAD(&free_tmp_head);

	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_CANCEL_TM_AND_FREE_RPL_CMND_WORK_FORCE_ENTER,
		&trc_data1, sizeof(trc_data1));
	
	rcmnd_wq = container_of(work, struct hvr_rpl_cmnd, force_rcmnd_free_work);
	hrdev = rcmnd_wq->hrdev;
	
	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	
	/* 確保済みrpl_cmndのリストに登録されているrcmndで、
	 * 完了済seqnoより小さいrcmnd全てに対して、以下を実施する。
	 */
	list_for_each_entry_safe(rcmnd_itr, rcmnd_end,
		&hrdev->alloc_rpl_cmnd_head,
		entry) {
		
		/* rcmndのseqが完了済seqno以上の場合は次のrcmndを処理する */
		if (hvr_ioseq_compare(rcmnd_itr->ioseq, hrdev->completed_ioseq) >= 0) {
			continue;
		}
		
/*P1021008 begin*/
		/* セルフデッドロック防止
		 * cmnd_lockは通常のspin_lockで取得（IRQは既に無効化済み）
		 */
		spin_lock(&rcmnd_itr->cmnd_lock);
/*P1021008 end*/

		/* 確保済みrpl_cmndのリストをリストからはずす。*/
		list_del_init(&rcmnd_itr->entry);
		
		/*P1010660 delete*/
/*P1021008 begin*/
		/* cmnd_lock保持中なのでIRQ再有効化を避ける
		 * spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev)を使うと
		 * irq_rdevに保存されたIRQ有効状態に戻ってしまい、
		 * cmnd_lock保持中にIRQが割り込んでセルフデッドロックする。
		 * そのためspin_unlock()を使いIRQは無効化したままにする。
		 */
		spin_unlock(&hrdev->hrdev_lock);
/*P1021008 end*/
		
/*P1021008 begin*/
		/* タイマー削除時に使用するIRQフラグを取得
		 * hvr_delete_timer()内でcmnd_lockを解放/再取得するため、
		 * 現在のIRQ状態を保存する */
		local_irq_save(irq_timer);
/*P1021008 end*/
		
		/* TO_S1(EBS2へのIOタイマ)をキャンセルする
		 * (del_timer_sync)
		 */
		s1_deleted = hvr_delete_timer(HVR_TM_S_LOCAL_IO, rcmnd_itr, 1, &irq_timer);		/*P1021008*/
		
		/* TO_S2(受信ビットマップ送信待ち用のタイマ)を
		 * キャンセルする(del_timer_sync)、
		 */
		s2_deleted = hvr_delete_timer(HVR_TM_S_BM_IO, rcmnd_itr, 1, &irq_timer);		/*P1021008*/
		
		/* TO_S3(パケット③受信待ちタイマ)をキャンセルする
		 * (del_timer_sync)
		 */
		s3_deleted = hvr_delete_timer(HVR_TM_S_RPL_IODONE, rcmnd_itr, 1, &irq_timer);	/*P1021008*/
		
/*P1021008 begin*/
		/* 通常のspin_lockで再取得（IRQは無効化されたまま） */
		spin_lock(&hrdev->hrdev_lock);
		
		/* 解放待ちリストにキューイング*/
		/*P1010660 delete*/
		list_add(&rcmnd_itr->entry, &free_tmp_head);
		/* 通常のspin_unlockで解放（IRQはまだ無効化されたまま） */
		spin_unlock(&rcmnd_itr->cmnd_lock);
		local_irq_restore(irq_timer);
/*P1021008 end*/
	}
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
	
	/* 解放待ちリストにキューイングされている
	 * 完了済seqno以下のrpl_cmndを全て解放する。
	 */
	list_for_each_entry_safe(rcmnd_itr, rcmnd_end,
			&free_tmp_head, entry) {
		list_del_init(&rcmnd_itr->entry);
/*P1010509 begin*/
/*P1020994 begin*/
		/* rcmndを特定した後、ロックを取得してからページ解放を行う */
		spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
		spin_lock_irqsave(&rcmnd_itr->cmnd_lock, irq);
		
		/* ページ解放（共通関数で二重解放も防止）
		 * 関数内でロック解放/再取得される */
		hvr_free_rcmnd_pages(rcmnd_itr, hrdev, &irq_rdev, &irq);
		
		/* mempool_free実行前に、rcmnd本体の解放準備を行う
		 * rcmnd_refcountを特別な値にして解放中であることを示す */
		rcmnd_itr->rcmnd_refcount = -1;
		
		/* ロック解放 */
		spin_unlock_irqrestore(&rcmnd_itr->cmnd_lock, irq);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
/*P1020994 end*/
/*P1010509 end*/
		mempool_free(rcmnd_itr, &base->rpl_cmnd_pool);
	}
	
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	trc_data2.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_CANCEL_TM_AND_FREE_RPL_CMND_WORK_FORCE_RET,
		&trc_data2, sizeof(trc_data2));
	
	return;
}
#endif
/*P1020994 end*/

/*P1010121 begin*/
/*# ********************************************************************
TCPの応答待ちタイムアウト処理 

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	base_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
void hvr_tcp_resp_timeout(struct timer_list *rtimer)
{
	struct hvr_base *base;
	struct hvr_tcp_sendmsg_mng *ope_mng_it;
	struct hvr_tcp_sendmsg_mng *ope_mng;
	
	unsigned long	current_time;
	unsigned long	interval_time;
	unsigned long	resp_timeout;
	int conn_id;
	int		timeout_entry;
	
	struct timer_list	*timer;
	unsigned long		timeout;

	unsigned long irq;

	
	timeout_entry = 0;
	base = hvr_get_hvr_base();
	
	spin_lock_irqsave(&base->base_lock, irq);

	base->self_host.tcp_resp_status = HVR_TM_STS_FIRED;
	
	/* タイムアウト時間を過ぎているものをチェックする */
	current_time = jiffies;
	interval_time = HVR_MSEC_TO_HZ(HVR_TCP_RES_TIME_MS);	/*P1021083*/
	
	for (conn_id = 0; conn_id < HVR_MAX_HOSTS; conn_id++) {
/*P1020785 delete*/

		/* 応答待ちリストに要求がなければ終了する */
		if (list_empty(&base->self_host.ope_res_wait_list[conn_id]) != 0) {
			continue;
		}
	
		/* 応答待ちリストの中からタイムアウト時間を過ぎているものがないか確認 */
		list_for_each_entry(ope_mng_it, &base->self_host.ope_res_wait_list[conn_id], entry) {
			ope_mng = ope_mng_it;
			resp_timeout = ope_mng_it->resp_timeout - current_time;
			if (ope_mng_it->resp_timeout < current_time) {
				timeout_entry = 1;
				break;
			}
		}
		
		/* タイムアウトを超えたエントリがある場合は、タイムアウトした要求のsocketを
		   closeして、以降の送信受信を遮断停止する。sock_releaseはwqで行う*/
		if (timeout_entry == 1) {
			/* 応答待ちリストの要求をすべて取り出して、完了させる処理を起動 */
			queue_work(base->workqueue, 
				&base->self_host.connections[conn_id]->timeout_work);
		}
	}
	
	/* タイマを再設定 */
	if (base->self_host.tcp_resp_status != HVR_TM_STS_ACTIVE) {
		base->self_host.tcp_resp_status = HVR_TM_STS_ACTIVE;

		timer = &base->self_host.tcp_resp_timer;
		timeout = jiffies + interval_time;
		mod_timer(timer, timeout);
	}
	spin_unlock_irqrestore(&base->base_lock, irq);
	return;
}


/*# ********************************************************************
TCPの応答待ちタイムアウト後処理 

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	base_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
void hvr_tcp_resp_timeout_work(struct work_struct *work)
{
	struct hvr_base *base;
	struct hvr_tcp_sendmsg_mng *ope_mng;
	struct hvr_tcp_sendmsg_mng *ope_mng_end;
	struct hvr_connection *conn;
	int conn_id;
//	struct socket *sock_out;
//	struct socket *sock_inc;
	struct list_head	work_list;
	
	unsigned long	current_time;
	
	unsigned long irq;


	base = hvr_get_hvr_base();
	current_time = jiffies;
	conn = container_of(work, struct hvr_connection, timeout_work);
	INIT_LIST_HEAD(&work_list);

	spin_lock_irqsave(&base->base_lock, irq);

	/* クローズするconn_idを求める */
	for (conn_id = 0; conn_id < HVR_MAX_HOSTS; conn_id++) {
		if (conn == base->self_host.connections[conn_id]) {
			break;
		}
	}
	
	if (conn_id >= HVR_MAX_HOSTS) {
		/* 該当するconn_idがない場合は内部エラー */
		spin_unlock_irqrestore(&base->base_lock, irq);
		return;
	}

	/* タイムアウトとなったホストを切り離す */		/*P1010450*/
	hvr_host_disconnect(conn);				/*P1020785*/

	/* 本来はここでソケットのシャットダウン、
	 * ソケットのクローズ スレッドシャットダウンをやるが、
	 * 01-01では止めない */
//	kernel_sock_shutdown(sock_out, SHUT_RDWR);
//	sock_release(sock_out);
//	kernel_sock_shutdown(sock_inc, SHUT_RDWR);
//	sock_release(sock_inc);
	
//	spin_lock_irqsave(&base->base_lock, irq);
//	base->self_host.sk_tcp_out[conn_id] = NULL;
//	base->self_host.sk_tcp_inc[conn_id] = NULL;

	/* 応答待ちリスト内全ての要求に対してコールバック関数を呼びだし、
	 * リストから削除する。 */
	list_for_each_entry_safe(ope_mng, ope_mng_end,
		 &base->self_host.ope_res_wait_list[conn_id], entry) {
		list_del_init(&ope_mng->entry);
		list_add_tail(&ope_mng->entry, &work_list);
	}
	
	spin_unlock_irqrestore(&base->base_lock, irq);
		
	list_for_each_entry_safe(ope_mng, ope_mng_end,
		&work_list, entry) {
		/* オペレーションの結果を設定 */
		ope_mng->result = -ETIMEDOUT;
		ope_mng->resp_packet_body = NULL;
		ope_mng->resp_packet_size = 0;

		/* コールバック関数を起動する */
		if (ope_mng->resp_fn != NULL) {
			ope_mng->resp_fn(ope_mng);
		} else {
			hvr_tcp_destroy_sendmng(ope_mng);
		}
	}
	
	return;
}
/*P1010121 end*/

/*P1021069 begin*/
/*# ********************************************************************
リモートのEBSへのIOタイムアウト処理

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
void hvr_rpl_mng_io_timeout(struct timer_list *rtimer)
{
	struct hvr_rpl_cmnd	*rcmnd;		/* タイムアウトが発生したIOの
						 * rcmnd
						 */
	struct hvr_t_rpl_mng_io_timeout trc_data1;


	/* タイムアウトが発生したrcmndを取得する */
	rcmnd = from_timer(rcmnd, rtimer, p_tm_local_io_timer);

	trc_data1.rcmnd		= rcmnd;
	trc_data1.req_local	= rcmnd->req_local;

	trc_data1.label = 10;
	hvr_global_trc(HVR_TRC_IOERR,
		HVR_T_RPL_MNG_IO_TIMEOUT,
		&trc_data1, sizeof(trc_data1));

	/* リセットでもIO応答が返らない場合に備えてタイムアウトを設定する。
	 * IO中断成功後、HVRDがIOをリトライするときにはタイムアウトは元の無効値に戻す */
	rcmnd->req_local->timeout = HVR_IO_RESCUE_TIMEOUT;	/*P1021177*/

	/* EBSへリセット発行 */
	hvr_abort_request(rcmnd->req_local);
}
/*P1021069 end*/
