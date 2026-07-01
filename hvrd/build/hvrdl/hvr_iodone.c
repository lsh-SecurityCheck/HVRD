/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#include <linux/module.h>
#include <linux/spinlock.h>
#include <linux/blkdev.h>
#include <linux/blk-mq.h>

#include "libhvrdl.h"

#include "hvr_base.h"
#include "hvr_trace.h"		/*P1010118*/
#include "hvr_replication_device.h"
#include "hvr_transport.h"
#include "hvr_iodone.h"
#include "hvr_timer.h"
#include "hvr_trace_data.h"	/*P1010118*/
#include "hvr_worker.h"		/*P1021291*/


#define HVR_MSG_INTERNAL_ERR "panic"


/*# *******************************************************************
IO完了/IOキャンセル共通関数

返り値
 無し

ロック
 必須条件:	rpl_cmnd->cmnd_lock
 確保解放:	hrdev->hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	rpl_cmnd->cmnd_lock

特記事項
 rpl_cmnd->cmnd_lockを取った状態で呼び出すこと。
 本関数はcmnd_lockを外してからリターンする。

**********************************************************************/
void hvr_try_complete_req(					/*P1020824*/
		struct hvr_rpl_device *hrdev,
		struct hvr_rpl_cmnd *rcmnd,
		int iodone_type,		/* 完了状態にするIOの種類 */
		unsigned long irq_rcmnd)	/* rcmndのIRQ */
{
	unsigned long irq_rdev;
	struct request *req;					/*P1020958*/	

	struct hvr_t_try_complete_req trc1;			    /*P1020910*/
	struct hvr_t_try_complete_req_err trc2;			    /*P1020910*/

/*P1021245 delete*/

/*P1020910 begin*/
	/* トレースの採取 */
	trc1.rcmnd = rcmnd;
	if (rcmnd->p_req_rpl != NULL) {
		trc1.request = rcmnd->p_req_rpl;
	} else {
		trc1.request = NULL;
	}
	trc1.arg_type = iodone_type;
	trc1.req_refcnt = rcmnd->p_req_refcount;
	trc1.rcmnd_refcnt = rcmnd->rcmnd_refcount;
	trc1.blk_sts = rcmnd->blk_status;
	trc1.blk_sts_l = rcmnd->p_blk_status_local;
	trc1.blk_sts_r = rcmnd->p_blk_status_remote;
	trc1.issue0 = rcmnd->issue_io[0];
	trc1.issue1 = rcmnd->issue_io[1];
	trc1.complete0 = rcmnd->complete_io[0];
	trc1.complete1 = rcmnd->complete_io[1];
	trc1.canceled0 = rcmnd->canceled_io[0];
	trc1.canceled1 = rcmnd->canceled_io[1];
	trc1.pkt2_complete = rcmnd->p_pkt2_complete;
	trc1.hrdev = hrdev;
	trc1.ioseq_no_use = rcmnd->ioseq_no_use;
	trc1.ioseq = rcmnd->ioseq;
	hvr_repl_trc(hrdev, HVR_T_TRY_COMPLETE_REQ, &trc1, sizeof(trc1));
/*P1020910 end*/

	/* 完了状態にさせるIOの種類が不正な場合(あり得ない)はパニックする */
	if (iodone_type == HVR_IODONE_TYPE_NONE ||
	    iodone_type >= HVR_IODONE_TYPE_INVALID) {
		memcpy((void *)&trc2, (void *)&trc1, sizeof(trc2)); /*P1020910*/
		hvr_global_trc(HVR_TRC_IOERR,			    /*P1020910*/
			       HVR_T_TRY_COMPLETE_REQ_ERR,	    /*P1020910*/
			       (void *)&trc2, sizeof(trc2));	    /*P1020910*/
		panic(HVR_MSG_INTERNAL_ERR);
	}

	/* 完了させるIOの種類に応じてrequestの参照フラグのビットを落とす */
	if ((iodone_type & HVR_IODONE_TYPE_VOL_LOCAL) != 0) {
		rcmnd->p_req_refcount &= ~HVR_RCMND_REQ_RCNT_ST_EBS1_IO;
	}
	if ((iodone_type & HVR_IODONE_TYPE_VOL_REMOTE) != 0) {
		rcmnd->p_req_refcount &= ~HVR_RCMND_REQ_RCNT_ST_EBS2_IO;
	}
	if ((iodone_type & HVR_IODONE_TYPE_RPLMNG) != 0) {
		rcmnd->p_req_refcount &= ~HVR_RCMND_REQ_RCNT_ST_UPDATE_MRMNG;	/*P1021049*/
	}

/*P1021457 begin*/
	/* requestを参照しなくなった場合はIO完了処理を実施するため
	 * rcmnd_refcountをデクリメント前にインクリメントする
	 * (rcmnd_refcountが処理中に0になり、rcmndが解放されるのを防ぐ)
	 */
	if (rcmnd->p_req_refcount == 0x0) {
		rcmnd->rcmnd_refcount++;	/* IOコールバック中 */
	}
/*P1021457 end*/

	/* 完了・キャンセルさせるIO種別に応じてrequestの参照カウントを下げる */
	if ((iodone_type & HVR_IODONE_TYPE_VOL_LOCAL) != 0) {
		hvr_dec_rcmnd_refcount(rcmnd);	/* EBS1へIO中 */
	}
	if ((iodone_type & HVR_IODONE_TYPE_VOL_REMOTE) != 0) {
		hvr_dec_rcmnd_refcount(rcmnd);	/* パケット①送信処理中 */
	}

	/* requestを参照しなくなった場合はIO完了処理 */
	if (rcmnd->p_req_refcount == 0x0) {
/*P1021457 delete*/
/*P1021245 delete*/

		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
		spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
		/* IO処理中のrcmndのリスト(rcmnd_in_progress)から削除する */
		list_del_init(&rcmnd->entry);
/* P1020812,P1020813 begin */
		/* rcmndがdirty_mng構造体のdirty_rcmnd_headからの
		 * リストに接続されている場合は、取り外す
		 */
		/* rcmndのdirty_rcmnd_listが他と接続されている場合に、
		 * dirty_rcmnd_headからのリストに接続されていると判断
		 * する
		 */
		if (list_empty(&rcmnd->dirty_rcmnd_list) == 0) {
			list_del_init(&rcmnd->dirty_rcmnd_list);
		}
/* P1020812,P1020813 end */
	
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);

		/* レプリケーション擬似デバイスが受領したrequsetを完了する */
		/* NULLチェックを追加 */ /*P1020733 start*/ /*P1020731*/ /*P1020728*/
		if (rcmnd->p_req_rpl != NULL) {
			req = rcmnd->p_req_rpl;		/*P1020958*/
			rcmnd->p_req_rpl = NULL;	/*P1020958*/
			blk_mq_complete_request(req);	/*P1020958*/
		} else {
			panic("Internal error, the request is already NULL. ioseq:%u rcmnd=%px\n", rcmnd->ioseq, rcmnd);
		}
		/*P1020733 start*/ /*P1020731*/ /*P1020728*/

/*P1020726 begin*/
		/* 擬似デバイスで処理中のIOの数をデクリメントする */
		spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);

/*P1021245 delete*/

/*P1021386 delete*/

		hvr_dec_p_inprogress_io(hrdev);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
/*P1020726 end*/
		return;
	}

	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
}


/*# *******************************************************************
ローカルボリュームのrequestをリトライ種別を決定する関数

返り値
 HVR_IO_DO_RETRY: リトライする
 HVR_IO_DO_RETRY_REALLOC_REQ: リトライする(requestの再確保要)
 HVR_IO_RETRYOUT: リトライしない(リトライアウト処理の実施が必要)

ロック
 必須条件:	hrdev->hrdev_lock, rcmnd->cmnd_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_decide_retry_type_local(
			struct hvr_rpl_device *hrdev,
			struct hvr_rpl_cmnd *rcmnd,
			int id_local)	/* プライマリ側の
					 * ローカルボリュームのID */
{
/*P1021001 begin*/
	struct hvr_nvme_request *nvme;
	struct hvr_t_decide_retry_type_local trc_data1;
	int rc;							/*P1021245*/
	int acc_status;
	int write_direction;

	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	trc_data1.hrdev			= hrdev;
	trc_data1.rcmnd			= rcmnd;
	trc_data1.rpl_id_local		= id_local;
	trc_data1.retry_io_count	= rcmnd->rcount[id_local].retry_io_count;
	trc_data1.max_retry_io_count	= rcmnd->rcount[id_local].max_retry_io_count;	/*P1021044*/
	trc_data1.retryout_time		= rcmnd->rcount[id_local].retryout_time;	/*P1021044*/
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
	trc_data1.jiffies		= jiffies;
/*P1021001 end*/

/*P1020951 begin*/
/*P1021245 begin*/
	/* IO発行不可の場合はリトライしない */
	rc = hvr_check_ioerr_by_nodsm(hrdev, rcmnd->req_local);
	if (rc != 0) {
		trc_data1.label = 35;
		hvr_global_trc(HVR_TRC_IOERR,
			HVR_T_DECIDE_RETRY_TYPE_LOCAL, 
			&trc_data1, sizeof(trc_data1));
		return HVR_IO_RETRYOUT;
	}
/*P1021245 end*/
	/* リトライ回数を確認 */
	else if (rcmnd->rcount[id_local].retry_io_count <=		/*P1020991*//*P1021245*/
			rcmnd->rcount[id_local].max_retry_io_count) {
		/* リトライ回数上限未達 */
		/* リトライアウト時刻設定済なら時刻も確認 */
		if (rcmnd->rcount[id_local].retryout_time == 0) {
			/* リトライアウト時刻未設定ならリトライ回数のみでOK */
/*P1021245 begin*/
			if (hrdev->in_force_reset != 0) {
				trc_data1.label = 15;
				hvr_global_trc(HVR_TRC_IOERR,
					HVR_T_DECIDE_RETRY_TYPE_LOCAL, 
					&trc_data1, sizeof(trc_data1));
				/* リトライする。ただし、当該NVMeボリュームに対し
				 * sysfsインタフェースでNVMe Controller Resetを
				 * 発行中であり、NVMeボリュームのrequest queueの
				 * q_usage_counterが0になるまでsysfsへのwriteが完了しないため
				 * requestを解放する。リトライはsysfsが完了してから行う*/
				return HVR_IO_DO_RETRY_REALLOC_REQ;
			} else {
/*P1021001 begin*/
				trc_data1.label = 10;
				hvr_global_trc(HVR_TRC_IOERR,
					HVR_T_DECIDE_RETRY_TYPE_LOCAL, 
					&trc_data1, sizeof(trc_data1));
/*P1021001 end*/
				return HVR_IO_DO_RETRY;
			}
/*P1021245 end*/
		} else if (jiffies < rcmnd->rcount[id_local].retryout_time) {
			/* リトライアウト時刻に達していない */
/*P1021245 begin*/
			if (hrdev->in_force_reset != 0) {
				trc_data1.label = 25;
				hvr_global_trc(HVR_TRC_IOERR,
					HVR_T_DECIDE_RETRY_TYPE_LOCAL, 
					&trc_data1, sizeof(trc_data1));
				/* リトライする。ただし、当該NVMeボリュームに対し
				 * sysfsインタフェースでNVMe Controller Resetを
				 * 発行中であり、NVMeボリュームのrequest queueの
				 * q_usage_counterが0になるまでsysfsへのwriteが完了しないため
				 * requestを解放する。リトライはsysfsが完了してから行う*/
				return HVR_IO_DO_RETRY_REALLOC_REQ;
			} else {
/*P1021001 begin*/
				trc_data1.label = 20;
				hvr_global_trc(HVR_TRC_IOERR,
					HVR_T_DECIDE_RETRY_TYPE_LOCAL, 
					&trc_data1, sizeof(trc_data1));
/*P1021001 end*/
				return HVR_IO_DO_RETRY;
			}
/*P1021245 end*/
		}
	}
/*P1020951 end*/
	
	/* リトライ回数上限、またはリトライアウト時刻のいずれかに
	 * 達したためリトライアウトする */
/*P1021001 begin*/
	trc_data1.label = 30;
	hvr_global_trc(HVR_TRC_IOERR,
		HVR_T_DECIDE_RETRY_TYPE_LOCAL, 
		&trc_data1, sizeof(trc_data1));
/*P1021001 end*/

	return HVR_IO_RETRYOUT;
}


/*# *******************************************************************
リモートホストへのパケット送信のリトライ種別を決定する関数

返り値
 HVR_IO_DO_RETRY: リトライする
 HVR_IO_RETRYOUT: リトライアウトする
 HVR_IO_CANCEL: IOを強制終了する					P1020833
 HVR_IO_RETRYOUT_WHILE_IOCANCEL: リトライアウトする(IO強制終了中の場合)	P1020833

ロック
 必須条件:	hrdev.hrdev_lock、rpl_cmnd->cmnd_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_decide_retry_type_remote(
			struct hvr_rpl_device *hrdev,
			struct hvr_rpl_cmnd *rcmnd)
{
/*P1021001 begin*/
	struct hvr_t_decide_retry_type_remote trc_data1;


	trc_data1.hrdev		= hrdev;
	trc_data1.io_cancel	= hrdev->io_cancel;
	trc_data1.rcmnd		= rcmnd;
	trc_data1.rpl_id_pair	= rcmnd->rpl_id_pair;
	trc_data1.retryout_time	= rcmnd->rcount[rcmnd->rpl_id_pair].retryout_time;
	trc_data1.jiffies	= jiffies;
/*P1021001 end*/

	/* リトライアウト時刻を超えていないか確認 */		/*P1020951*//*P1020991*/
	if (jiffies < rcmnd->rcount[rcmnd->rpl_id_pair].retryout_time) {	/*P1020951*//*P1020991*/
/*P1020833 begin*/
		/* リトライアウト時刻を超えていない場合かつ 
		 * 強制終了されるIOの場合はリトライしない */
		if (hrdev->io_cancel == 1) {
/*P1021001 begin*/
			trc_data1.label = 10;
			hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_DECIDE_RETRY_TYPE_REMOTE, 
				&trc_data1, sizeof(trc_data1));
			return HVR_IO_CANCELED;
		}
/*P1020833 end*/
		/* リトライアウト時刻を超えていないためリトライ可能 */
		trc_data1.label = 20;
		hvr_global_trc(HVR_TRC_IOERR,
			HVR_T_DECIDE_RETRY_TYPE_REMOTE, 
			&trc_data1, sizeof(trc_data1));
		return HVR_IO_DO_RETRY;
	} else {
/*P1020833 begin*/
		/* IO強制終了中にリトライアウト時刻を超えた場合 */
		if (hrdev->io_cancel == 1) {
			trc_data1.label = 30;
			hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_DECIDE_RETRY_TYPE_REMOTE, 
				&trc_data1, sizeof(trc_data1));
			return HVR_IO_RETRYOUT_WHILE_IOCANCEL;
		}
/*P1020833 end*/
		/* リトライアウト時刻を超えたためリトライアウトする */
		trc_data1.label = 40;
		hvr_global_trc(HVR_TRC_IOERR,
			HVR_T_DECIDE_RETRY_TYPE_REMOTE, 
			&trc_data1, sizeof(trc_data1));
		return HVR_IO_RETRYOUT;
	}

	/* 判定に失敗した場合(あり得ない)リトライアウトに倒す */	
	trc_data1.label = 100;
	hvr_global_trc(HVR_TRC_IOERR,
		HVR_T_DECIDE_RETRY_TYPE_REMOTE, 
		&trc_data1, sizeof(trc_data1));
/*P1021001 end*/

	return HVR_IO_RETRYOUT;
}

/*# *******************************************************************
擬似デバイスのIO結果を確定させる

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
void hvr_decide_rcmnd_blk_status(struct hvr_rpl_cmnd *rcmnd)
{
	/* 擬似デバイスのIO結果がエラーで確定している場合は何もしない*/
	if (rcmnd->blk_status != BLK_STS_OK) {
		return;
	}

/*P1021055 begin*/
	/* syncオペレーションによるユーザーデータのwriteの場合は、
	 * セカンダリ側のみにIOを発行しているため、
	 * セカンダリ側のIO結果を擬似デバイスのIO結果とする */
	if ((rcmnd->issue_io[rcmnd->rpl_id_local] == 0) &&
	    (rcmnd->issue_io[rcmnd->rpl_id_pair] == 1)) {
		rcmnd->blk_status = rcmnd->p_blk_status_remote;
		return;
	}
/*P1021055 end*/
	
	/* プライマリ側のローカルボリュームがIOエラーの場合は 
	 * セカンダリ側のIO結果にかかわらず
	 * 擬似デバイスのIOはエラーにする */
	if (rcmnd->p_blk_status_local != BLK_STS_OK) {
		rcmnd->blk_status = BLK_STS_IOERR;
	}
/*P1020833 begin*/
	/* IO強制終了処理中にセカンダリ側がタイムアウトした場合は
	 * プライマリ側が成功した場合のみIOエラーにする */
	if ((rcmnd->p_io_cancel_flag_remote == HVR_RCMND_IOC_TIMEOUT) && 
	    (rcmnd->p_blk_status_local == BLK_STS_OK)) {
		rcmnd->blk_status = BLK_STS_IOERR;
	}
/*P1020833 end*/
}

/*# *******************************************************************
レプリケーション擬似デバイスへのIO完了

返り値
 なし

ロック
 必須条件:	無し
 確保解放:	rcmnd->cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本関数はIO完了処理(blk_mq_complete_request)のコールバック関数としてのみ使用。
 直接呼出しは禁止である。

**********************************************************************/
void hvr_rpl_complete(
	struct request *req)		/* IOが完了したrequest */
{
	struct hvr_base *base;					/*P1021172*/
	struct hvr_rpl_cmnd *rcmnd;
	struct hvr_rpl_device *hrdev;

	unsigned long irq;

	struct hvr_t_rpl_complete_interr trc_data1;
	struct hvr_t_rpl_complete trc_data2;
	struct hvr_t_rpl_complete_hab_disable_err trc_data3;	/*P1020803*/


	base = hvr_get_hvr_base();				/*P1021172*/

	/* プライマリ側の擬似デバイスで受領したrequestの直後の領域
	 * (ドライバ固有領域)からrcmndを取得する */
	rcmnd = hvr_rq_to_local_rpl_cmnd(req);
	if (rcmnd == NULL) {
		/* rcmndがNULLなのは不良のため
		 * パニックする。 */
		trc_data1.label = 10;
		trc_data1.req = req;
		trc_data1.rcmnd = NULL;
		trc_data1.prev_rcmnd = NULL;
		hvr_global_trc(HVR_TRC_MAIN,
		       HVR_T_RPL_COMPLETE_INTERR,
		       &trc_data1, sizeof(trc_data1));
		panic("Internal Error: hvr_rpl_complete");
	}

	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	rcmnd->p_req_rpl = NULL;
	/* 擬似デバイスとしてのIO結果を確定する */
	hvr_decide_rcmnd_blk_status(rcmnd);
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);

	blk_mq_end_request(req, rcmnd->blk_status);
/*P1021386 begin*/
	hrdev = rcmnd->hrdev;
	spin_lock_irqsave(&hrdev->hrdev_lock, irq);		/*P1021405*/
	hvr_write_lba_list_del(hrdev, rcmnd);
/*P1020803 begin*/
	/* 擬似デバイスがdisable処理中の場合、
	 * on-pri側へのWriteが成功しているにもかかわらず、
	 * on-sec側へのWriteが失敗しているIOが一つでもある場合は
	 * on-priとon-sec間でデータ不一致(破壊)が発生している可能性があるため、
	 * disableを失敗する事で系切替を抑止する。*/
	if (hrdev->hab_disable_in_progress == 1) {
		spin_lock(&rcmnd->cmnd_lock);
		if ((rcmnd->issue_io[rcmnd->rpl_id_local] == 1) &&
		    (rcmnd->issue_io[rcmnd->rpl_id_pair] == 1) &&
		    (rcmnd->p_blk_status_local == BLK_STS_OK) &&
		    (rcmnd->p_blk_status_remote != BLK_STS_OK)) {
			hrdev->hab_disable_has_error = 1;
			/* disable失敗の原因になったIOをトレースに記録する */
			trc_data3.hrdev = hrdev;
			trc_data3.rcmnd = rcmnd;
			trc_data3.req = req;
			trc_data3.ioseq = rcmnd->ioseq;
			trc_data3.sector = rcmnd->sector;
			trc_data3.nr_sectors = rcmnd->nr_sectors;
			trc_data3.blk_status_rpl = (__force int)rcmnd->blk_status;
			trc_data3.blk_status_loc = (__force int)rcmnd->p_blk_status_local;
			trc_data3.blk_status_rem = (__force int)rcmnd->p_blk_status_remote;

			hvr_global_trc(HVR_TRC_IOERR,
			       HVR_T_RPL_COMPLETE_HAB_DISABLE_ERR,
			       &trc_data3, sizeof(trc_data3));
		}
		spin_unlock(&rcmnd->cmnd_lock);
	}
/*P1020803 end*/
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);	/*P1021405*/
/*P1021386 end*/
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	/* 解放前に独自トレースに必要な情報を採取する */
	trc_data2.req = req;
	trc_data2.rcmnd = rcmnd;

/*P1021172 begin*/
	/* on-secのホストへIOを発行しないrcmndの場合は
	   IO完了パケットを送信せずにrcmndを解放する。
	 */
	if (rcmnd->ioseq_no_use == HVR_RCMND_IOSEQ_NO_USE) {
		rcmnd->type = HVR_RCMND_TYPE_IODONE;
		/* タイマキャンセル用workqueueを起動する*/
		/* 起動したworkの完了待ち合わせはrcmndの解放処理
		 * (hvr_p_free_rpl_cmnd_work)で行う */
		queue_work(base->workqueue, &rcmnd->timer_cancel_work);
		hvr_dec_rcmnd_refcount(rcmnd);	/* f:IOコールバック中 */
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
		hvr_repl_trc(hrdev, HVR_T_RPL_COMPLETE, &trc_data2, sizeof(trc_data2));
		return;
	}
/*P1021172 end*/

	rcmnd->rcmnd_refcount++;	/* g:パケット③送信中 */
	hvr_dec_rcmnd_refcount(rcmnd);	/* f:IOコールバック中 */

	rcmnd->type = HVR_RCMND_TYPE_IODONE;
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
	
	hvr_repl_trc(hrdev, HVR_T_RPL_COMPLETE, &trc_data2, sizeof(trc_data2));

	/* IO完了通知のrcmndのパケット送信処理をキューイングする */
	hvr_p_queue_rcmnd_task(rcmnd, HVR_RCMND_TYPE_IODONE);
}


/*P1021044 begin*/
/*# *******************************************************************
擬似デバイスに発行されたユーザーIOにより、on-pri側ボリュームへ発行した
ユーザIOのrequestを再発行する(read, write共通)。
返り値
 0	 :	成功(requestの発行に成功)
 -ENODEV :	ローカルボリュームのvdevが存在しない(IO発行不可)
 -ENOMEM :	メモリ不足によりIO発行不可
 -EINVAL :	パーティションの範囲外にIOを発行しようとした(IO発行不可)

ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock,rcmnd->cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項

 本関数は失敗してもrequestを解放しない。本関数の呼び出し元で
 requestを解放すること。
**********************************************************************/
int hvr_retry_io_local_rplio(struct hvr_rpl_cmnd *rcmnd)
{
	struct hvr_rpl_device *hrdev;		/* 発行元のhvr_rpl_device構造体 */
	struct hvr_vol_device *hvdev;		/* ローカルボリュームのvdev */
	int rpl_id_local;			/* ローカル側ボリュームのrpl_id */
	struct request *req;			/* リトライするrequest構造体 */

	unsigned long irq;
	int rc;

	struct hvr_t_retry_io_local trc_data1;
	struct hvr_t_retry_io_local_err trc_data2;


	/* hvdevを取得する */
	hrdev = rcmnd->hrdev;
	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	hvdev = hvr_get_local_hvdev(hrdev);
	if (hvdev == NULL) {
		trc_data2.line_num = __LINE__;
		trc_data2.hrdev = hrdev;
		trc_data2.req = NULL;
		trc_data2.rcmnd = rcmnd;
		trc_data2.ioseq = rcmnd->ioseq;
		hvr_global_trc(HVR_TRC_IOERR,
			HVR_T_RETRY_IO_LOCAL_ERR,
			&trc_data2, sizeof(trc_data2));
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);	/*P1021072*/
		return -ENODEV;
	}
	rpl_id_local = hvdev->rpl_id;
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

	/* リトライするrequestを取得する */
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	req = rcmnd->req_local;
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
	if (req == NULL) {
		trc_data2.line_num = __LINE__;
		trc_data2.hrdev = hrdev;
		trc_data2.req = NULL;
		trc_data2.rcmnd = rcmnd;
		trc_data2.ioseq = rcmnd->ioseq;
		hvr_global_trc(HVR_TRC_IOERR,
			HVR_T_RETRY_IO_LOCAL_ERR,
			&trc_data2, sizeof(trc_data2));
		return -ENOENT;
	}

	/* リトライのために必要なrequestのメンバの再設定処理 */
	req->bio = NULL;
	req->biotail = NULL;

	/* 擬似デバイスが受領したrequestから複製する */
	rc = hvr_rq_prep_clone(req, 
				rcmnd->p_req_rpl,
				NULL,
				GFP_NOIO,
				hvr_setup_clone_rq_bio,
				rcmnd);
	if (rc < 0) {
		/* hvr_rq_prep_clone()は失敗時にbioを解放するため、bioの解放処理は不要 */
		trc_data2.line_num = __LINE__;
		trc_data2.req = req;
		trc_data2.hrdev = hrdev;
		trc_data2.rcmnd = rcmnd;
		trc_data2.ioseq = rcmnd->ioseq;
		hvr_global_trc(HVR_TRC_IOERR,
			HVR_T_RETRY_IO_LOCAL_ERR,
			&trc_data2, sizeof(trc_data2));
		return -ENOMEM;
	}

	/* 初回request発行時に保存したLBAとIO長を設定する */
	req->__sector = rcmnd->__sector;
	req->__data_len = rcmnd->__data_len;

	/* Block層やNVMeドライバ設定したフラグを参照することで
	 * 意図しない動作をしてしまうことを防ぐためフラグをクリアする */
	req->rq_flags &= ~HVR_RQ_FLAGS_CLEAR_MASK;

	/* Block層が監視するIOタイムアウトを無効化する*/
	req->timeout = HVR_BLK_NO_TIMEOUT_VALUE;

	/* requestの状態を未発行状態に戻す */
	WRITE_ONCE(req->state, MQ_RQ_IDLE);

	/* requestをキューに入れて再発行する */
	blk_mq_requeue_request(req, true);

	return 0;
}


/*# *******************************************************************
擬似デバイスが受領したrequestを複製せずに、on-priまたはon-sec側の
ボリュームへ発行したユーザーIOのrequestを再発行する。
返り値
 0	 :	成功(requestの発行に成功)
 -ENODEV :	ローカルボリュームのvdevが存在しない(IO発行不可)
 -ENOMEM :	メモリ不足によりIO発行不可
 -EINVAL :	パーティションの範囲外にIOを発行しようとした(IO発行不可)

ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock,rcmnd->cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項

 本関数は失敗してもrequestを解放しない。本関数の呼び出し元で
 requestを解放すること。
**********************************************************************/
int hvr_retry_io_local_userio(struct hvr_rpl_cmnd *rcmnd)
{
	struct hvr_rpl_device *hrdev;		/* 発行元のhvr_rpl_device構造体 */
	struct hvr_vol_device *hvdev;		/* ローカルボリュームのvdev */
	int rpl_id_local;			/* ローカル側ボリュームのrpl_id */
	struct request *req;			/* リトライするrequest構造体 */

	int i;
	size_t ret;
	unsigned long irq;
	int rc;

	struct hvr_t_retry_io_local trc_data1;
	struct hvr_t_retry_io_local_err trc_data2;

	/* hvdevを取得する */
	hrdev = rcmnd->hrdev;
	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	hvdev = hvr_get_local_hvdev(hrdev);
	if (hvdev == NULL) {
		trc_data2.line_num = __LINE__;
		trc_data2.hrdev = hrdev;
		trc_data2.req = NULL;
		trc_data2.rcmnd = rcmnd;
		trc_data2.ioseq = rcmnd->ioseq;
		hvr_global_trc(HVR_TRC_IOERR,
			HVR_T_RETRY_IO_LOCAL_ERR,
			&trc_data2, sizeof(trc_data2));
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);	/*P1021072*/
		return -ENODEV;
	}
	rpl_id_local = hvdev->rpl_id;
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

	/* リトライするrequestを取得する */
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	req = rcmnd->req_local;
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
	if (req == NULL) {
		trc_data2.line_num = __LINE__;
		trc_data2.hrdev = hrdev;
		trc_data2.req = NULL;
		trc_data2.rcmnd = rcmnd;
		trc_data2.ioseq = rcmnd->ioseq;
		hvr_global_trc(HVR_TRC_IOERR,
			HVR_T_RETRY_IO_LOCAL_ERR,
			&trc_data2, sizeof(trc_data2));
		return -ENOENT;
	}

	/* リトライのために必要なrequestのメンバの再設定処理 */
	req->bio = NULL;
	req->biotail = NULL;

	/* 初回request発行時に保存したLBAとIO長を設定する */
	req->__sector = rcmnd->__sector;
	req->__data_len = rcmnd->__data_len;

	/* bio群を確保する */
	req->bio = bio_alloc_bioset(req->q->disk->part0, 
				rcmnd->nr_pages, /* bi_vcnt*/
				0,              /* bi_opf */
				GFP_KERNEL,     /* GFP_xx flags*/
				&fs_bio_set);   /* bio_set */

	/* bio完了時の起動関数をセット */
	req->bio->bi_end_io = hvr_end_clone_bio;

	/* pageをbioに設定する */
	for (i = 0; i < rcmnd->nr_pkts; i++) {
		ret = bio_add_page(req->bio,     /* 対象bio  */
				rcmnd->pages[i], /* pages */
				rcmnd->payload_len[i], /* 有効データの長さ*/
				0);             /* offset  */
		if (ret != rcmnd->payload_len[i]) {
			pr_err("bio_add_page error\n");
			trc_data2.line_num = __LINE__;
			trc_data2.req = req;
			trc_data2.hrdev = hrdev;
			trc_data2.rcmnd = rcmnd;
			trc_data2.ioseq = rcmnd->ioseq;
			hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_RETRY_IO_LOCAL_ERR,
				&trc_data2, sizeof(trc_data2));
			return -EIO;
		}
	}

	/* Block層やNVMeドライバ設定したフラグを参照することで
	 * 意図しない動作をしてしまうことを防ぐためフラグをクリアする */
	req->rq_flags &= ~HVR_RQ_FLAGS_CLEAR_MASK;

	/* Block層が監視するIOタイムアウトを無効化する*/
	req->timeout = HVR_BLK_NO_TIMEOUT_VALUE;

	/* requestの状態を未発行状態に戻す */
	WRITE_ONCE(req->state, MQ_RQ_IDLE);

	/* requestをキューに入れて再発行する */
	blk_mq_requeue_request(req, true);

	return 0;
}

/*P1021245 begin*/
/*# *******************************************************************
on-priのボリュームへ発行したユーザーIOを
擬似デバイスが受領したrequestを再度複製してから発行する

返り値
 0	 :	成功(requestの発行に成功)
 0以外   :	失敗(hvr_clone_req_and_issue_local)

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本関数が呼ばれる場合、発行先NVMeボリュームに対し
 sysfsインタフェースでNVMe Controller Resetを発行中である。
 sysfs完了のためにrequestを解放する必要があるため、
 rcmnd->req_localがNULLに設定されていることで
 hvr_retry_io_local_userio()でリトライできないケースにおいて
 本関数でリトライする。
**********************************************************************/
int hvr_retry_io_local_userio_realloc_req(struct hvr_rpl_cmnd *rcmnd)
{
	int rc;


	rc = hvr_clone_req_and_issue_local(rcmnd->hrdev, rcmnd->p_req_rpl, rcmnd);

	return rc;
}
/*P1021245 end*/

/*# *******************************************************************
dirty領域の更新やstale化要求による管理領域更新IO専用のリトライ関数。
返り値
 0	 :	成功(requestの発行に成功)
 -ENODEV :	ローカルボリュームのvdevが存在しない(IO発行不可)
 -ENOMEM :	メモリ不足によりIO発行不可
 -EINVAL :	パーティションの範囲外にIOを発行しようとした(IO発行不可)

ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock,rcmnd->cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項

 本関数は失敗してもrequestを解放しない。本関数の呼び出し元で
 requestを解放すること。
**********************************************************************/
int hvr_retry_io_local_mngio(struct hvr_rpl_cmnd *rcmnd)
{
	struct hvr_rpl_device *hrdev;		/* 発行元のhvr_rpl_device構造体 */
	struct hvr_vol_device *hvdev;		/* ローカルボリュームのvdev */
	int rpl_id_local;			/* ローカル側ボリュームのrpl_id */
	struct request *req;			/* リトライするrequest構造体 */

	int i;
	int ret;						/*P1021149*/
	unsigned long irq;
	int rc;

	struct hvr_t_retry_io_local trc_data1;

/*P1021149 begin*/
	int		buf_type;
	struct page	*page_buffer;
	unsigned int	current_offset;
	char		*current_buffer;
	unsigned int	remain_size;
	unsigned int	len_to_add;
/*P1021149 end*/

	/* hvdevを取得する */
	hrdev = rcmnd->hrdev;
	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	hvdev = hvr_get_local_hvdev(hrdev);
	if (hvdev == NULL) {
		return -ENODEV;
	}
	rpl_id_local = hvdev->rpl_id;
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

	/* リトライするrequestを取得する */
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	req = rcmnd->req_local;
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
	if (req == NULL) {
		return -ENOENT;
	}

	/* リトライのために必要なrequestのメンバの再設定処理 */
	req->bio = NULL;
	req->biotail = NULL;

	/* 初回request発行時に保存したLBAとIO長を設定する */
	req->__sector = rcmnd->__sector;
	req->__data_len = rcmnd->__data_len;

	/* bio群を確保する */
	req->bio = bio_alloc_bioset(req->q->disk->part0, 
				rcmnd->nr_pages, /* bi_vcnt*//*P1021052*//*P1021149*/
				0,              /* bi_opf */
				GFP_KERNEL,     /* GFP_xx flags*/
				&fs_bio_set);   /* bio_set */

	/* bio完了時の起動関数をセット */
	req->bio->bi_end_io = hvr_end_clone_bio;

/*P1021149 begin*/
	/* mng_retryio_buf_pageがNULLの場合は複数pageのケースがあるため、
	 * rcmndのmng_retryio_bufferに設定されている情報からbioを再設定する */
	if (rcmnd->mng_retryio_buf_page == NULL){
		buf_type = is_vmalloc_addr(rcmnd->mng_retryio_buffer);
		current_buffer = rcmnd->mng_retryio_buffer;
		current_offset = offset_in_page(rcmnd->mng_retryio_buffer);
		remain_size = rcmnd->mng_retryio_buf_size;

		while (remain_size > 0) {
			if (buf_type == 0) {
				page_buffer = virt_to_page(current_buffer);
			} else {
				page_buffer = vmalloc_to_page(current_buffer);
			}
			
			len_to_add = PAGE_SIZE - current_offset;
			if (len_to_add > remain_size) {
				len_to_add = remain_size;
			}
			
			ret = bio_add_page(req->bio, page_buffer, len_to_add, current_offset);
			
			if (ret < 0) {
				pr_err("bio_add_page error\n");
				return -EIO;
			}
			
			current_buffer = current_buffer + ret;
			remain_size = remain_size - ret;
			
			current_offset = current_offset + ret;

			/* ページを使い切ったらoffsetをリセット */
			if (current_offset >= PAGE_SIZE) {
				current_offset = current_offset - PAGE_SIZE;
			}
		}
	/* hvr_vol_write_remoteのリトライから呼ばれた場合は単一page */
	} else {
/*P1021149 end*/
/*P1021052 begin*/
		/* pageをbioに設定する */
		ret = bio_add_page(req->bio,		/* 対象bio  */
			rcmnd->mng_retryio_buf_page,	/* pages */
			rcmnd->mng_retryio_buf_size,	/* 有効データの長さ*/
			rcmnd->mng_retryio_buf_off);	/* offset  */
		if (ret != rcmnd->mng_retryio_buf_size) {
			pr_err("bio_add_page error\n");
			return -EIO;
		}
/*P1021052 end*/
	}							/*P1021149*/

	/* Block層やNVMeドライバ設定したフラグを参照することで
	 * 意図しない動作をしてしまうことを防ぐためフラグをクリアする */
	req->rq_flags &= ~HVR_RQ_FLAGS_CLEAR_MASK;

	/* Block層が監視するIOタイムアウトを無効化する*/
	req->timeout = HVR_BLK_NO_TIMEOUT_VALUE;

	/* requestの状態を未発行状態に戻す */
	WRITE_ONCE(req->state, MQ_RQ_IDLE);

	/* requestをキューに入れて再発行する */
	blk_mq_requeue_request(req, true);

	return 0;
}

/*P1021044 end*/


/*P1021245 begin*/
/*# *******************************************************************
dirty領域の更新やstale化要求による管理領域更新IOを
requestを再確保してから再発行する

返り値
 0	 :	成功(requestの発行に成功)
 0以外   :	hvr_rpl_mng_issue_io()の戻り値

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本関数が呼ばれる場合、発行先NVMeボリュームに対し
 sysfsインタフェースでNVMe Controller Resetを発行中である。
 sysfs完了のためにrequestを解放する必要があるため、
 hvr_retry_io_local_mngio()でリトライできないケースにおいて
 本関数でリトライする。
**********************************************************************/
int hvr_retry_io_local_mngio_realloc_req(struct hvr_rpl_cmnd *rcmnd)
{
	int rc;
	enum req_op op;
	enum dma_data_direction	direct;


	/* 前回のhvr_rpl_mng_issue_io()でrequestから保存した
	 * cmd_flagsから転送方向を決定する */
	op = rcmnd->cmd_flags & REQ_OP_MASK;
	if (op_is_write(op) != 0) {
		direct = DMA_TO_DEVICE;
	} else {
		direct = DMA_FROM_DEVICE;
	}

	rc = hvr_rpl_mng_issue_io(rcmnd->hrdev,
				rcmnd,
				rcmnd->__sector,
				rcmnd->__data_len,
				rcmnd->mng_retryio_buffer,
				direct);

	return rc;
}
/*P1021245 end*/


/*# *******************************************************************
自ノードのEBSのIOリトライ処理work(遅延実行用)

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	rcmnd->cmnd_lock hrdev->hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
**********************************************************************/
void hvr_do_retry_io_local_work(struct work_struct *work)
{
	struct hvr_rpl_cmnd *rcmnd;
	struct hvr_rpl_device *hrdev;				/*P1021245*/
	struct hvr_vol_device *hvdev;				/*P1021245*/
	blk_status_t retry_rc;
	unsigned long now;					/*P1021305*/
	unsigned long remaning;					/*P1021305*/
	unsigned long timeout;					/*P1021305*/

	int rc;							/*P1021044*/
	
	unsigned long irq;
	
	struct hvr_t_retry_io_local trc_data1;			/*P1021044*/
	struct hvr_t_retry_io_local_err trc_data2;		/*P1021044*/
		
	rcmnd = container_of(work, struct hvr_rpl_cmnd, rcmnd_retry_local_io_work);

	hrdev = rcmnd->hrdev;					/*P1021245*/
	hvdev = rcmnd->hvdev;					/*P1021245*/

	now = jiffies;						/*P1021305*/

/*P1021044 begin*/
	trc_data1.rcmnd = rcmnd;
	trc_data1.ioseq = rcmnd->ioseq;
	trc_data2.rcmnd = rcmnd;				/*P1021057*/
	trc_data2.ioseq = rcmnd->ioseq;				/*P1021057*/

/*P1021245 begin*/
	/* NVMeボリュームのリセットを完了させるために
	 * requestを解放した場合はrequestを再度確保する。*/
	if (rcmnd->req_local == NULL) {
/*P1021305 begin*/
		if ((rcmnd->p_tm_local_io_status == HVR_TM_STS_ACTIVE) &&
		    (time_before(now, rcmnd->p_tm_local_io_timer.expires) != 0)) {
			/* on-priの場合、IOタイムアウトのハンドラが先に起動する事を防ぐために、
			 * IOタイムアウト時刻までの残り時間の90%までリセットの完了を待機する */
			timeout = ((rcmnd->p_tm_local_io_timer.expires - now) / 10) * 9;

			/* リセットの完了を待機してからrequestを確保する */
			remaning = hvr_wait_for_completion_nvme_reset_timeout(
							&hvdev->hndev->reset_comp_wait,
							hvdev->hndev,
							timeout);
		} else if (rcmnd->p_tm_local_io_status != HVR_TM_STS_INVALID) {
			/* priかつ何らかの原因でタイマーが動作中ではない場合は
			 * pri側をリトライアウトにする
			 * なお、本関数のworkのスケジュール元は、
			 * タイマーをセットした直後に本workを起動しているため、
			 * 通常本パスに入る事はあり得ない */
			trc_data2.line_num = __LINE__;
			hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_RETRY_IO_LOCAL_ERR,
				&trc_data2, sizeof(trc_data2));
			remaning = 0;
		} else {
			/* priでしか使用しないタイマーが初期化されていない場合は
			 * 不良である(通常あり得ない)。この場合は何もしない。*/
			trc_data2.line_num = __LINE__;
			hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_RETRY_IO_LOCAL_ERR,
				&trc_data2, sizeof(trc_data2));
			return;
		}

		if (remaning != 0) {
			/* タイムアウト時刻までにリセットが完了。
			 * requestの確保処理をする */
			spin_lock_irqsave(&hrdev->hrdev_lock, irq);
			hrdev->p_localreq_allocated++;
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		} else {
			/* リセットが完了しなかった場合はIO発行不可のためリトライアウトする */
			trc_data2.line_num = __LINE__;
			hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_RETRY_IO_LOCAL_ERR,
				&trc_data2, sizeof(trc_data2));
			/* 管理領域IOかユーザIOか確認 */
			if (rcmnd->type == HVR_RCMND_TYPE_MRMNG_UPD) {
				hvr_retryout_local_rpl_mng_req(hrdev, rcmnd);
			} else {
				spin_lock_irqsave(&hrdev->hrdev_lock, irq);
				spin_lock(&rcmnd->cmnd_lock);
				hvr_retryout_local_rq(BLK_STS_IOERR, hrdev, rcmnd, irq);
			}
			return;
		}
/*P1021305 end*/
	}
/*P1021245 end*/

	/* IO種別毎のリトライ関数を実行する */
	if (rcmnd->retry_fn == NULL) {
		trc_data2.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_IOERR,			/*P1021057*/
			HVR_T_RETRY_IO_LOCAL_ERR,
			&trc_data2, sizeof(trc_data2));
		/* リトライ関数がNULLはあり得ないのでパニックする */		/*P1021075*/
		panic("KALVxxxx-E: Internal Error. errcode=%d, %px\n", __LINE__, rcmnd); /*P1021075*/
		return;
	}
	rc = rcmnd->retry_fn(rcmnd);
	if (rc != 0) {
		/* リトライ失敗時のトレースはretry_fn関数内で採取済 */
/*P1021045 begin*/
		/* blk_mq_end_request()を呼び出すことで
		 * IOエラーとしてrequestを完了させる。
		 * IO発行処理のリトライ実施の要否の判定および
		 * IO完了処理はblk_mq_end_request()から呼び出される
		 * request->end_io()で実施する */
		if (rcmnd->req_local == NULL) {
			/* ここ到達することは通常あり得ない
			 * (requestの二重完了などの不良が考えられる)*/
			trc_data2.line_num = __LINE__;
			hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_RETRY_IO_LOCAL_ERR,
				&trc_data2, sizeof(trc_data2));
			hvr_dec_p_localreq_allocated(hrdev);	/*P1021245*/
			return;
		}
		hvr_dec_p_localreq_allocated(hrdev);		/*P1021245*/
		blk_mq_end_request(rcmnd->req_local, BLK_STS_IOERR);
/*P1021045 end*/
		spin_lock_irqsave(&hrdev->hrdev_lock, irq);		/*P1021405*/
		hvr_write_lba_list_del(hrdev, rcmnd);		/*P1021386*/
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);	/*P1021405*/
		return;
	}
	hvr_dec_p_localreq_allocated(hrdev);			/*P1021245*/
	trc_data1.label = 100;
	trc_data1.hrdev = rcmnd->hrdev;
	trc_data1.req = rcmnd->req_local;
	trc_data1.rcmnd = rcmnd;
	trc_data1.ioseq = rcmnd->ioseq;
	hvr_repl_trc(rcmnd->hrdev, 
		HVR_T_RETRY_IO_LOCAL,
		&trc_data1, sizeof(trc_data1));
/*P1021044 end*/
/*P1020951 delete*/
}


/*# *******************************************************************
自ノードのEBSのIOリトライの発行をキューイングする

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 IO完了の延長など、直接hvr_do_retry_io_localを呼び出すことができない場合に
 本関数を使用する。
**********************************************************************/
void hvr_queue_retry_io_local(
	struct hvr_rpl_cmnd *rcmnd)
{
	struct hvr_base *base;
	
	base = hvr_get_hvr_base();
	queue_work(base->workqueue, &rcmnd->rcmnd_retry_local_io_work);
}

/*P1021245 begin*/
/*# *******************************************************************
プライマリのローカルボリュームのIO完了処理の遅延実行用work

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock, rcmnd->cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本関数でhrdev->hrdev_lock, rcmnd->cmnd_lockを確保し、
 hvr_retryout_local_rq()で解放される。
**********************************************************************/
void hvr_retryout_local_rq_work(struct work_struct *work)
{
	struct hvr_rpl_cmnd *rcmnd;
	struct hvr_rpl_device *hrdev;
	struct hvr_vol_device *hvdev;
	
	unsigned long irq;

	struct hvr_t_retryout_local_rq_work trc_data1;


	rcmnd = container_of(work, struct hvr_rpl_cmnd, p_req_force_err_work);

	hrdev = rcmnd->hrdev;

	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	spin_lock(&rcmnd->cmnd_lock);

	trc_data1.hrdev = rcmnd->hrdev;
	trc_data1.req_rpl = rcmnd->p_req_rpl;
	trc_data1.req = rcmnd->req_local;
	trc_data1.rcmnd = rcmnd;
	trc_data1.ioseq = rcmnd->ioseq;

	trc_data1.label = 100;
	hvr_repl_trc(rcmnd->hrdev, 
		HVR_T_RETRYOUT_LOCAL_RQ_WORK,
		&trc_data1, sizeof(trc_data1));

	hvr_retryout_local_rq(BLK_STS_IOERR, hrdev, rcmnd, irq);
}


/*# *******************************************************************
プライマリのローカルボリュームのIO完了処理

返り値
 無し

ロック
 必須条件:	hrdev->hrdev_lock, rcmnd->cmnd_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本関数はhrdev->hrdev_lock, rcmnd->cmnd_lockを
 解放してから終了する。
**********************************************************************/
void hvr_retryout_local_rq(
	blk_status_t blk_status,
	struct hvr_rpl_device *hrdev,
	struct hvr_rpl_cmnd *rcmnd,
	unsigned long irq)
{
	struct list_head	list_he;	/* IO処理中のrmcndを一時的に保持する
						 * リスト
						 */
	struct hvr_rpl_cmnd	*rcmnd_lst;	/* リストから取り出したrcmnd */
	struct hvr_rpl_cmnd	*rcmnd_lst_end;	/* リストから取り出したrcmnd */
	int			iodone_type;	/* キャンセルするIOの種類 */
	int 			rpl_id_local;	/* プライマリ側の
						 * ローカルボリュームのID
						 */
	struct hvr_base *base;			/* base構造体 *//*P1021193*/


	base = hvr_get_hvr_base();				/*P1021193*/

	rpl_id_local = hvr_get_hvdev_rpl_id(hrdev, HVR_VOL_TYPE_LOCAL);

	/* リトライアウトによりIO結果が確定するため		  P1021060
	 * ボリュームのIOが完了した事を保存する 		  P1021060*/
	rcmnd->complete_io[rpl_id_local] = 1;			/*P1021060*/

	/* 擬似デバイスを閉塞する 				  P1021193*/
	queue_work(base->workqueue, &hrdev->rplmng_ioerror_work);/*P1021193*/
	/* 相手ホストが切り離されている場合でも、		  P1021193
	 * 確実に擬似デバイスを閉塞させるため自ホストを閉塞する   P1021193*/
	hrdev->self_blockade = HVR_RPL_BLOCKADE;		/*P1021193*/

	spin_unlock(&rcmnd->cmnd_lock);				/*P1021012*//*P1021245*/

	/* レプリケーション擬似デバイスで受領したすべてのIO(rcmnd)を
	 * エラーにする。
	 */
/*P1021012 delete*/
/*P1021214 delete*/
	INIT_LIST_HEAD(&list_he);

	/* IO処理中のrcmndをすべて一時的に保持する */
	list_for_each_entry_safe(rcmnd_lst, rcmnd_lst_end,
				 &hrdev->rinfo.rcmnd_in_progress, entry) {
/*P1020976 begin*/
		/* 他のrcmndのタイムアウトも並行して起動をしていて、
		 * 対象のrcmnd_lstがそちらのローカルのリスト(list_he)に
		 * 既に含まれていたら、
		 * そちらに後の処理を任せる(そうしないと二重doneになる)
		 * こちらでは何もしない。
		 */
		spin_lock(&rcmnd_lst->cmnd_lock);		/*P1021245*/
		if (list_empty(&rcmnd_lst->ent_iodone_to) != 0) {
			list_add(&rcmnd_lst->ent_iodone_to, &list_he);
		}
		spin_unlock(&rcmnd_lst->cmnd_lock);		/*P1021245*/
/*P1020976 end*/
	}
/*P1021012 delete*/
/*P1021245 delete*/
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);	/*P1021012*/


	list_for_each_entry_safe(rcmnd_lst, rcmnd_lst_end,
				 &list_he, ent_iodone_to) {
		spin_lock_irqsave(&rcmnd_lst->cmnd_lock, irq);

		iodone_type = 0; /*P1020733*/
		/* 未完了のIOをすべてエラーで完了させる */
		rcmnd_lst->blk_status = BLK_STS_IOERR;
		/* ローカルボリュームへのIOが未完了の場合 */
		if ((rcmnd_lst->issue_io[rcmnd->rpl_id_local] == 1) &&
			(rcmnd_lst->complete_io[rcmnd->rpl_id_local] == 0)) {
//			iodone_type |= HVR_IODONE_TYPE_VOL_LOCAL; /*P1020733*/
			pr_err("hvrdl:ERR:primary write-timeout: cancel cmd local complete_io=0"
				" rcnmd=%px\n",rcmnd_lst); /*P1020733*/
		}

		/* リモートボリュームへのIOが未完了の場合 */
		if ((rcmnd_lst->issue_io[rcmnd->rpl_id_pair] == 1) &&
			(rcmnd_lst->complete_io[rcmnd->rpl_id_pair] == 0)) {
			iodone_type |= HVR_IODONE_TYPE_VOL_REMOTE;
/*P1021245 begin*/
			/* IOキャンセルフラグを立てることで、
			 * pkt②受信待ちタイマーのキャンセルが間に合わず起動してしまった場合でも
			 * hvr_try_complete_req()を二重に呼び出してしまうことを防ぐ。 */
			rcmnd_lst->canceled_io[rcmnd->rpl_id_pair] = 1;
/*P1021245 end*/
			pr_err("hvrdl:ERR:primary write-timeout: cancel cmd remote complete_io=0"
				 " rcnmd=%px\n",rcmnd_lst); /*P1020733*/
		}
/*P1021214 delete*/
		/* hrdevのロックを外しているため、既にrcmndのボリュームへのIOが
		 * 完了している場合がある。その場合は何もしない。
		 */
		if (iodone_type != 0) {
			/* IOをエラーで完了させる */
			/* cmnd_lockはhvr_try_complete_req内で解放する */	/*P1020824*/
			rcmnd_lst->canceled_io[rcmnd->rpl_id_local] = 1;	/* タイムアウト処理済 *//*P1020733*/
			hvr_try_complete_req(hrdev, rcmnd_lst, iodone_type, irq);	/*P1020824*/
		} else {
			/* 通常は通らないが解放漏れ防止のための処理 */
			spin_unlock_irqrestore(&rcmnd_lst->cmnd_lock, irq);
		}
	}
/*P1020951 end*/
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);		/*P1021012*/
	/* ローカル側へのIO結果を保存する */
	rcmnd->p_blk_status_local = blk_status;
	/* 本関数のreturn後requestは解放されるため、
	 * requestの誤参照を防ぐためにNULLを設定する */
	rcmnd->req_local = NULL;
	hvr_try_complete_req(hrdev, rcmnd,	/*P1020824*/
		   HVR_IODONE_TYPE_VOL_LOCAL, irq);
}
/*P1021245 end*/

/*# *******************************************************************
プライマリのローカルボリュームのIO完了

返り値
 RQ_END_IO_FREE

ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock
         :      rpl_cmnd->cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 rpl_cmnd->cmnd_lockを確保した状態でhvr_try_complete_req()を呼び出し、	P1020824
 hvr_try_complete_req()内でrpl_cmnd->cmnd_lockが解放される	P1020824
**********************************************************************/
enum rq_end_io_ret hvr_end_p_local_rq(
	struct request *local_req,		/* プライマリのローカルボリュームに
						 * 発行したrequest構造体
						 */
	blk_status_t blk_status)
{
	struct hvr_rpl_device	*hrdev;
	struct hvr_rpl_cmnd *rcmnd;
	int rpl_id_local;			/* プライマリ側の
						 * ローカルボリュームのID
						 */

	int retry_type;				/* リトライするか否かの判定結果 */
/*P1020951 begin*/
	unsigned long		timeout;	/* 再送時のタイムアウト時刻 */
	void			*fn;
/*P1021245 delete*/
/*P1021012 delete*/
/*P1020951 end*/
	unsigned long irq;
	struct hvr_base *base;			/* base構造体 *//*P1021193*/

	struct hvr_t_end_p_local_rq trc_data1;			/*P1021041*/


	rcmnd = local_req->end_io_data;

	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	hrdev = rcmnd->hrdev;
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
	
	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	rpl_id_local = hvr_get_hvdev_rpl_id(hrdev, HVR_VOL_TYPE_LOCAL);
/*P1021012 delete*/
	spin_lock(&rcmnd->cmnd_lock);				/*P1021012*/

	base = hvr_get_hvr_base();				/*P1021193*/

/*P1021060 delete*/
	/*P1020733 start*/
	/* キャンセル済のIOのチェックを行う */
	if (rcmnd->canceled_io[rpl_id_local] == 1) {
		pr_err("command already canceled ioseq=%u \n", rcmnd->ioseq);
		rcmnd->blk_status = BLK_STS_IOERR;
	}
	/*P1020733 end*/

/*P1020951 begin*/
	/* トレース情報を設定 */
	trc_data1.local_req = local_req;
	trc_data1.blk_status = blk_status;
	trc_data1.rpl_cmnd = rcmnd;
	trc_data1.rpl_id_local = rpl_id_local;
/*P1020951 end*/

	/* IOエラーの場合はリトライするかを判定する*/
	if (blk_status != BLK_STS_OK) {
		retry_type = hvr_decide_retry_type_local(hrdev, rcmnd, rpl_id_local);
		/* リトライする場合は再発行する */
		switch (retry_type) {
/*P1020951 delete*/
		case HVR_IO_DO_RETRY:	
			trc_data1.label = 10;

/*P1021060 delete*/
			hrdev->p_localreq_allocated++;				/*P1021245*/
			/* リトライ回数を増加させる */
			rcmnd->rcount[rpl_id_local].retry_io_count++;

			/* 再送時のタイマーを再設定する */			/*P1020951*/
/*P1021014 delete*/
			hvr_mod_timer(HVR_TM_P_LOCAL_IO, rcmnd);	/*P1020951*//*P1021014*//*P1021025*/

			spin_unlock(&rcmnd->cmnd_lock);				/*P1021012*/
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);	/*P1021012*/

			/* ローカルボリュームへ再度IOを発行する */
			hvr_queue_retry_io_local(rcmnd);

			hvr_repl_trc(hrdev, HVR_T_END_P_LOCAL_RQ,		/*P1020951*//*P1021041*/
				&trc_data1, sizeof(trc_data1));			/*P1020951*//*P1021041*/

			/* requestを再利用するため、__blk_mq_end_request()の延長で
			 * requestが解放されないようにRQ_END_IO_NONEを指定する */
			return RQ_END_IO_NONE;
/*P1021245 begin*/
		case HVR_IO_DO_RETRY_REALLOC_REQ:
			/* このパスに入る場合発行先NVMeボリュームに対し
			 * sysfsインタフェースでNVMe Controller Resetを発行中である。
			 * このsysfsはrequestを全て解放する(q_usage_counterが0になる)まで
			 * 完了しないため、まずrequestを解放し、sysfsが完了するのを待ってから
			 * リトライする */
			trc_data1.label = 15;

			/* リトライ回数を増加させる */
			rcmnd->rcount[rpl_id_local].retry_io_count++;

			/* 再送時のタイマーを再設定する */
			hvr_mod_timer(HVR_TM_P_LOCAL_IO, rcmnd);		/*P1021025*/

			/* ローカル側へのIO結果を保存する */
			rcmnd->p_blk_status_local = blk_status;

			/* 解放するrequestの誤参照防止のためNULLを設定する。
			 * また、リトライ処理時にrequestの再確保が
			 * 必要であるかの判定に使われる */
			rcmnd->req_local = NULL;
			rcmnd->retry_fn = hvr_retry_io_local_userio_realloc_req;

			spin_unlock(&rcmnd->cmnd_lock);
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

			/* ローカルボリュームへ再度IOを発行する */
			hvr_queue_retry_io_local(rcmnd);

			hvr_repl_trc(hrdev, HVR_T_END_P_LOCAL_RQ,
				&trc_data1, sizeof(trc_data1));
			/* rquest配下のbioを全て解放する */
			hvr_rq_unprep_clone(local_req);
			/* リトライ時にrequestを確保するため解放する*/
			return RQ_END_IO_FREE;
		case HVR_IO_RETRYOUT:
/*P1020951 begin*/
			/* 初回のrequestを発行せずにIOエラーにするケースでは
			 * リトライアウト処理と同じ処理を行うため、
			 * リトライアウト処理はhvr_retryout_local_rqに移動済 */
			hvr_retryout_local_rq(blk_status, hrdev, rcmnd, irq);
/*P1021245 end*/
			trc_data1.label = 20;
			hvr_repl_trc(hrdev, HVR_T_END_P_LOCAL_RQ,		/*P1020951*//*P1021041*/
				&trc_data1, sizeof(trc_data1));			/*P1020951*//*P1021041*/
			break;
		default:
			/* ここへ到達する事はあり得ない */			/*P1021060*/
			/* リトライせず完了させるためIOが完了した事を保存する *//*P1021060*/
			rcmnd->complete_io[rpl_id_local] = 1;			/*P1021060*/
			spin_unlock(&rcmnd->cmnd_lock);				/*P1010623*//*P1021012*/
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);	/*P1021012*/
			break;
		}
	} else {
		spin_unlock(&hrdev->hrdev_lock);				/*P1021012*/
		/* ボリュームのIOが完了した事を保存する */			/*P1021060*/
		rcmnd->complete_io[rpl_id_local] = 1;				/*P1021060*/
		/* ローカル側へのIO結果を保存する */
		rcmnd->p_blk_status_local = blk_status;
		/* 本関数のreturn後requestは解放されるため、
		 * requestの誤参照を防ぐためにNULLを設定する */
		rcmnd->req_local = NULL;

		/* IO完了/IOキャンセル共通処理を呼び出す */
		hvr_try_complete_req(hrdev, rcmnd,		/*P1020824*/
			   HVR_IODONE_TYPE_VOL_LOCAL, irq);
	}

	/* rquest配下のbioを全て解放する */
	hvr_rq_unprep_clone(local_req);

	/* requestを解放させるためにRQ_END_IO_FREEを指定する */
	return RQ_END_IO_FREE;
}

/*P1020996 hvr_s_decide_retry_type_local() delete*/

/*# *******************************************************************
EBS2へのIOのiodone(ユーザデータwriteと管理領域更新共通)

返り値
 BLK_STS_OK	:正常終了
 BLK_STS_IOERR	:エラー終了

ロック
 必須条件:	無し
 確保解放:	cmnd_lock、hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
**********************************************************************/
enum rq_end_io_ret hvr_end_s_local_rq(
	struct request *local_req,	/* セカンダリのローカルボリュームに
					 * 発行したrequest構造体
					 */
	blk_status_t blk_status)
{
	struct hvr_rpl_device *hrdev;
	struct hvr_rpl_cmnd *rcmnd;
	int rpl_id_local;
	int retry_type;
	
	unsigned long irq;
	unsigned long irq_rdev;
	
	unsigned int seq;
	int rc;
	struct hvr_t_end_s_local_rq trc_data1;
	int i;		/*P1021250*/


	rcmnd = local_req->end_io_data;

	/* IO対象の擬似デバイスを特定する */
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	hrdev = rcmnd->hrdev;
	seq = rcmnd->ioseq;
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);

	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	rpl_id_local = hvr_get_hvdev_rpl_id(hrdev, HVR_VOL_TYPE_LOCAL);

	/* 完了済seq_noからすでに完了済みのIOかどうかをチェックする。*/
	rc = hvr_s_check_ioseq_completed(hrdev, seq);
	if (rc == 1) {
		/* 完了済みの場合は終了する */

		/* Write仕掛中のIO数をデクリメントする *//*P1020726*/
		hvr_dec_s_inprogress_wrio(hrdev);	/*P1020726*/
		
		trc_data1.label = 10;
		trc_data1.local_req = local_req;
		trc_data1.blk_status = blk_status;
		trc_data1.rpl_cmnd = rcmnd;
		trc_data1.rpl_id_local = rpl_id_local;
		trc_data1.completed_ioseq = hrdev->completed_ioseq;
		trc_data1.seq = seq;
		
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_END_S_LOCAL_RQ,
			&trc_data1, sizeof(trc_data1));

		spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
		/* ボリュームのIOが完了した事を記録する */			/*P1021060*/
		rcmnd->complete_io[rpl_id_local] = 1;				/*P1021060*/

		/* 本関数のreturn後requestは解放されるため、
		 * requestの誤参照を防ぐためにNULLを設定する */
		rcmnd->req_local = NULL;
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);

		/* bioとrequestを解放する */
		hvr_rq_unprep_clone(local_req);
		return RQ_END_IO_FREE;
	}
	
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);

/*P1021060 delete*/
	/* 擬似デバイスへのIOが完了している場合は
	 * rcmnd_refcountを-1し終了する
	 */
	
	if (rcmnd->rpl_complete_io == HVR_RPL_IO_COMPLETE) {
		/* ボリュームのIOが完了した事を記録する */			/*P1021060*/
		rcmnd->complete_io[rpl_id_local] = 1;				/*P1021060*/

		/* Write仕掛中のIO数をデクリメントする */
		hvr_dec_s_inprogress_wrio(hrdev);

		/* 擬似デバイスへのIOが完了しているため、
		 * pkt②の送信は不要
		 */
		trc_data1.label = 20;
		trc_data1.local_req = local_req;
		trc_data1.blk_status = blk_status;
		trc_data1.rpl_cmnd = rcmnd;
		trc_data1.rpl_id_local = rpl_id_local;
		trc_data1.completed_ioseq = hrdev->completed_ioseq;
		trc_data1.seq = seq;
		trc_data1.rpl_io_complete = rcmnd->rpl_complete_io;

		hvr_dec_rcmnd_refcount(rcmnd);	/* b:EBS2へのIO中 */

		/* 本関数のreturn後requestは解放されるため、
		 * requestの誤参照を防ぐためにNULLを設定する */
		rcmnd->req_local = NULL;

		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_END_S_LOCAL_RQ,
			&trc_data1, sizeof(trc_data1));

		/* bioとrequestを解放する */
		hvr_rq_unprep_clone(local_req);
		return RQ_END_IO_FREE;
	}

	/* IOエラーの場合はリトライするか判定する。*/
	if (blk_status != BLK_STS_OK) {
		retry_type = hvr_decide_retry_type_local(	/*P1020996*/
			hrdev, rcmnd, rpl_id_local);		/*P1020996*/
		if (retry_type == HVR_IO_DO_RETRY) {
			/* リトライする */
			/* EBS2へIOを再度発行して終了する */
			trc_data1.label = 30;
			trc_data1.local_req = local_req;
			trc_data1.blk_status = blk_status;
			trc_data1.rpl_cmnd = rcmnd;
			trc_data1.rpl_id_local = rpl_id_local;
			trc_data1.completed_ioseq = hrdev->completed_ioseq;
			trc_data1.seq = seq;
			trc_data1.rpl_io_complete = rcmnd->rpl_complete_io;
			trc_data1.max_retry_count = 
				rcmnd->rcount[rpl_id_local].max_retry_io_count;
			trc_data1.retry_count = 
				rcmnd->rcount[rpl_id_local].retry_io_count;

/*P1021060 delete*/

			/* リトライ回数を増加させる */
			rcmnd->rcount[rpl_id_local].retry_io_count++;

			/* 再送時のタイマーを再設定する */			/*P1020996*/
/*P1021014 delete*/
			hvr_mod_timer(HVR_TM_S_LOCAL_IO, rcmnd);	/*P1020996*//*P1021014*//*P1021025*/

			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);

			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_END_S_LOCAL_RQ,
				&trc_data1, sizeof(trc_data1));
			
			hvr_queue_retry_io_local(rcmnd);

			/* requestを再利用するため、__blk_mq_end_request()の延長で
			 * requestが解放されないようにRQ_END_IO_NONEを指定する */
			return RQ_END_IO_NONE;
			
		}
	}

	/* IO成功またはIOのリトライアウトのため					  P1021060
	 * ボリュームへのIOが完了した事を記録する */				/*P1021060*/
	rcmnd->complete_io[rpl_id_local] = 1;					/*P1021060*/

	rcmnd->s_blk_status_local = blk_status;			/*P1020996*/
	rcmnd->type = HVR_RCMND_TYPE_WRITE_CMPL;

	rcmnd->rcmnd_refcount++;	/* d:パケット②送信中 */
	hvr_dec_rcmnd_refcount(rcmnd);	/* b:EBS2へのIO完     */

	/* 本関数のreturn後requestは解放されるため、
	 * requestの誤参照を防ぐためにNULLを設定する */
	rcmnd->req_local = NULL;

	/* Write仕掛中のIO数をデクリメントする */	/*P1020726*/
	hvr_dec_s_inprogress_wrio(hrdev);		/*P1020726*/

/*P1021250 begin*/
	for (i=0; i < (rcmnd->nr_pkts - rcmnd->pkt1_processed_cnt); i++) {
		hvr_dec_recv_pkt_count(rcmnd, __LINE__, i);	/*P1021291*/
	}
	rcmnd->pkt1_processed_cnt = rcmnd->nr_pkts;
/*P1021250 end*/
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);

	/* 送信用キューに完了通知(pkt②)のrcmndをキューイングする*/
	hvr_s_queue_rcmnd_task(rcmnd, HVR_RCMND_TYPE_WRITE_CMPL);

	/* EBS2へのIO用のbioを全て解放する(blk_mq_unprep_clone)。*/
	hvr_rq_unprep_clone(local_req);
	return RQ_END_IO_FREE;
}

/*P1020732 begin*/
/*# *******************************************************************
EBS2への管理領域IOのiodone(管理領域更新)

返り値
 BLK_STS_OK	:正常終了
 BLK_STS_IOERR	:エラー終了

ロック
 必須条件:	無し
 確保解放:	cmnd_lock、hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
**********************************************************************/
enum rq_end_io_ret hvr_end_s_local_rplmng_rq(
	struct request *local_req,	/* セカンダリの管理領域に
					 * 発行したrequest構造体
					 */
	blk_status_t blk_status)
{
	struct hvr_rpl_device *hrdev;
	struct hvr_rpl_cmnd *rcmnd;
	int rpl_id_local;
	
	unsigned long irq;
	unsigned long irq_rdev;
	
	unsigned int seq;
	int rc;
	struct hvr_t_end_s_local_rplmng_rq trc_data1;
/*P1021122 delete*/

	memset((void *)&trc_data1, 0, sizeof(trc_data1));
/*P1020922 delete*/
	rcmnd = local_req->end_io_data;

	/* IO対象の擬似デバイスを特定する */
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	hrdev = rcmnd->hrdev;
	seq = rcmnd->ioseq;
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);

	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	rpl_id_local = hvr_get_hvdev_rpl_id(hrdev, HVR_VOL_TYPE_LOCAL);

/*P1020922 begin*/
	trc_data1.label = 10;
	strncpy(trc_data1.rpl_name, hrdev->devname, 
		HVR_MAX_REPLI_DEVICENAME);
	trc_data1.hrdev = hrdev;
	trc_data1.local_req = local_req;
	trc_data1.blk_status = blk_status;
	trc_data1.rpl_cmnd = rcmnd;
	trc_data1.rpl_id_local = rpl_id_local;
	trc_data1.completed_ioseq = hrdev->completed_ioseq;
	trc_data1.seq = seq;
	hvr_global_trc(HVR_TRC_IOERR,
		HVR_T_END_S_LOCAL_RPLMNG_RQ,
		&trc_data1, sizeof(trc_data1));
/*P1020922 end*/

	/* 管理領域更新done済みフラグをONにする */		/*P1020996*/
	hrdev->rinfo.mrmng_update_done = 1;			/*P1020996*/

	/* 管理領域IO用rcmnd使用フラグを未使用に変更する */	/*P1020798*/
	hrdev->rinfo.rplmng_rcmnd_status = 			/*P1020798*/
		HVR_RPLMNG_RCMND_FREE;				/*P1020798*/

	/* 完了済seq_noからすでに完了済みのIOかどうかをチェックする。*/
	rc = hvr_s_check_ioseq_completed(hrdev, seq);
	if (rc == 1) {
		/* 完了済みの場合は終了する */
		trc_data1.label = 20;
		strncpy(trc_data1.rpl_name, hrdev->devname, 	/*P1020922*/
			HVR_MAX_REPLI_DEVICENAME);		/*P1020922*/
		trc_data1.local_req = local_req;
		trc_data1.blk_status = blk_status;
		trc_data1.rpl_cmnd = rcmnd;
		trc_data1.rpl_id_local = rpl_id_local;
		trc_data1.completed_ioseq = hrdev->completed_ioseq;
		trc_data1.seq = seq;
		
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		
		hvr_global_trc(HVR_TRC_IOERR,			/*P1020922*/
			HVR_T_END_S_LOCAL_RPLMNG_RQ,
			&trc_data1, sizeof(trc_data1));

		spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
		/* 管理領域のIOが完了した事を記録する */	/*P1021060*/
		rcmnd->complete_io[rpl_id_local] = 1;		/*P1021060*/
		
		/* 本関数のreturn後requestは解放されるため、
		 * requestの誤参照を防ぐためにNULLを設定する */
		rcmnd->req_local = NULL;
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);

		/* bioとrequestを解放する */
		hvr_rq_unprep_clone(local_req);
		
/*P1021122 delete*/
		
		complete(&rcmnd->mng_done_wait);		/*P1021086*/
		return RQ_END_IO_FREE;
	}
	
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
/*P1021060 delete*/
/*P1020996 begin*/
	/* IOエラーの場合はリトライするか判定する。*/
	if (blk_status != BLK_STS_OK) {
		rc = hvr_decide_retry_type_local(
			hrdev, rcmnd, rpl_id_local);
		if (rc == HVR_IO_DO_RETRY) {
			/* リトライする */
			/* EBS2へIOを再度発行して終了する */
			trc_data1.label = 30;
			strncpy(trc_data1.rpl_name, hrdev->devname,
				HVR_MAX_REPLI_DEVICENAME);
			trc_data1.local_req = local_req;
			trc_data1.blk_status = blk_status;
			trc_data1.rpl_cmnd = rcmnd;
			trc_data1.rpl_id_local = rpl_id_local;
			trc_data1.completed_ioseq = hrdev->completed_ioseq;
			trc_data1.seq = seq;
			
			hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_END_S_LOCAL_RPLMNG_RQ,
				&trc_data1, sizeof(trc_data1));

			/* 「管理領域更新done済みフラグ」をクリア */
			hrdev->rinfo.mrmng_update_done = 0;

			/* リトライ回数を増加させる */
			rcmnd->rcount[rpl_id_local].retry_io_count++;

			/* 再送時のタイマーを再設定する */
/*P1021014 delete*/
			hvr_mod_timer(HVR_TM_S_LOCAL_IO, rcmnd);	/*P1021014*//*P1021025*/

			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);

			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_END_S_LOCAL_RQ,
				&trc_data1, sizeof(trc_data1));
			
			hvr_queue_retry_io_local(rcmnd);

			/* requestを再利用するため、__blk_mq_end_request()の延長で
			 * requestが解放されないようにRQ_END_IO_NONEを指定する */
			return RQ_END_IO_NONE;
			
		}
	}
/*P1020996 end*/

	/* ここに到達した時点で管理領域IOはIO成功または				  P1021060
	 * リトライアウトである事が確定するため、				  P1021060
	 * 管理領域のIOが完了した事を記録する */				/*P1021060*/
	rcmnd->complete_io[rpl_id_local] = 1;					/*P1021060*/

	rcmnd->s_blk_status_local = blk_status;
	rcmnd->type = HVR_RCMND_TYPE_WRITE_STALE_CMPL;
	
	hvr_dec_rcmnd_refcount(rcmnd);	/* b:EBS2へのIO完     */
	
	/* 本関数のreturn後requestは解放されるため、
	 * requestの誤参照を防ぐためにNULLを設定する */
	rcmnd->req_local = NULL;
	
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
	
	/* 送信用キューにstale書き込み完了通知のrcmndをキューイングする*/
	hvr_s_queue_rcmnd_task(rcmnd, HVR_RCMND_TYPE_WRITE_STALE_CMPL);
	
	/* EBS2へのIO用のbioを全て解放する(blk_mq_unprep_clone)。*/
	hvr_rq_unprep_clone(local_req);
	
/*P1021122 delete*/

/*P1020922 begin*/
	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	trc_data1.label = 100;
	strncpy(trc_data1.rpl_name, hrdev->devname, 
		HVR_MAX_REPLI_DEVICENAME);
	trc_data1.hrdev = hrdev;
	trc_data1.local_req = local_req;
	trc_data1.blk_status = blk_status;
	trc_data1.rpl_cmnd = rcmnd;
	trc_data1.rpl_id_local = rpl_id_local;
	trc_data1.completed_ioseq = hrdev->completed_ioseq;
	trc_data1.seq = seq;
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
	hvr_global_trc(HVR_TRC_IOERR,
		HVR_T_END_S_LOCAL_RPLMNG_RQ,
		&trc_data1, sizeof(trc_data1));
/*P1020922 end*/
	
	return RQ_END_IO_FREE;
}
/*P1020732 end*/

/*# *******************************************************************
rcmnd_refcount減算の共通関数

返り値
 HVR_RCMND_REFERENCED	: rcmndは参照可(rcmndが参照されている)
 HVR_RCMND_FREE		: rcmndは参照不可(rcmndは解放中もしくは解放済み)

ロック
 必須条件:	rpl_cmnd->cmnd_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_dec_rcmnd_refcount(struct hvr_rpl_cmnd *rcmnd)
{
	struct hvr_base *base;		/* base構造体 */

	struct hvr_t_dec_rcmnd_refcount_interr	trc_data1;
	
	base = hvr_get_hvr_base();
	
	/* カウンタが0の場合は不良。内部エラーにしてパニックする */
	if (rcmnd->rcmnd_refcount == 0) {
		trc_data1.rcmnd = rcmnd;
		trc_data1.hrdev = rcmnd->hrdev;
		hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_DEC_RCMND_REFCOUNT_INTERR,
				&trc_data1, sizeof(trc_data1));
		panic("rcmnd->rcmnd_refcount = %d\n", rcmnd->rcmnd_refcount);
	}

	rcmnd->rcmnd_refcount--;
	/* 他がrcmndを参照している場合はrcmndを解放せずにリターンする */
	if (rcmnd->rcmnd_refcount >= 1) {
		return HVR_RCMND_REFERENCED;
	}
	
	/* プライマリから呼び出された場合、rcmndを解放する。
	 * セカンダリから呼び出された場合、タイマをキャンセルし、
	 * 自身(rcmnd)を解放する。
	 */

	queue_work(base->workqueue, &rcmnd->rcmnd_free_work);
	return HVR_RCMND_FREE;
}

/*# *******************************************************************
rcmndを解放するwork(プライマリ専用)

返り値
 なし

ロック
 必須条件:	無し
 確保解放:	rpl_cmnd->cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
void hvr_p_free_rpl_cmnd_work(struct work_struct *work)
{

	struct hvr_rpl_device *hrdev;
	struct hvr_base     *base;
	struct hvr_rpl_cmnd *rcmnd;	/* 本workで新たに解放するrcmnd */
	struct hvr_rpl_cmnd *rcmnd_itr;	/* ループ参照用rcmnd*/
	struct hvr_rpl_cmnd *rcmnd_free_last;	/* 解放するrcmndのうち最も
	 					 * シーケンス番号が大きい要素 */


	unsigned long irq_rdev;
	unsigned long irq_rcmnd;

	struct hvr_t_free_rpl_cmnd_work_interr	trc_data1;

	rcmnd = container_of(work, struct hvr_rpl_cmnd, rcmnd_free_work);

	/* タイマキャンセル用workが起動中であれば完了を待つ */	/*P1021172*/
	hvr_flush_work(&rcmnd->timer_cancel_work);		/*P1021172*/

	spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);
	hrdev = rcmnd->hrdev;
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);

	/* カウンタが0でない場合(あり得ない)は不良のため、内部エラーでパニックする */
	if (rcmnd->rcmnd_refcount != 0) {
		trc_data1.rcmnd = rcmnd;
		trc_data1.hrdev = hrdev;
		hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_FREE_RPL_CMND_WORK_INTERR,
				&trc_data1, sizeof(trc_data1));
		panic("rcmnd->rcmnd_refcount=%d. errcode=%px, %px\n", rcmnd->rcmnd_refcount, rcmnd, hrdev);  /*P1020882*/
	}

	list_del_init(&rcmnd->entry);
	if (list_empty(&rcmnd->dirty_rcmnd_list) == 0) {	/*P1021201*/
		list_del_init(&rcmnd->dirty_rcmnd_list);	/*P1021201*/
	}							/*P1021201*/

	base = hvr_get_hvr_base();
	if (rcmnd->ioseq_no_use == HVR_RCMND_IOSEQ_NO_USE) {
		/* ioseqの管理外の場合(Readや1EBSへのwrite)は、
		    completed_seq(完了済みseq)を更新する処理はせずに、
		    領域解放だけ行う。*/
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		mempool_free(rcmnd, &base->rpl_cmnd_pool);
		return;
	}

	/* rcmnd_refcountが0の場合は解放待ちリストにキューイングする */
	hvr_list_add_sorted(&rcmnd->entry, &hrdev->wait_free_rpl_cmnd_head, hvr_ioseq_compare_list);
	rcmnd_free_last = NULL;
	/* 完了済seqnoの値を、「解放待ちリスト（昇順ソート済み）内の要素で、
	 * 完了済seqnoから連続しかつ最も大きいシーケンス番号」に更新する。 */
	list_for_each_entry(rcmnd_itr, 
			&hrdev->wait_free_rpl_cmnd_head, entry) {
		if (hvr_ioseq_compare(rcmnd_itr->ioseq, hrdev->completed_ioseq + 1) == 0) {
			hrdev->completed_ioseq = rcmnd_itr->ioseq;
			rcmnd_free_last = rcmnd_itr;
		} else {
			/* wait_free_rpl_cmnd_headはシーケンス番号の昇順で
			 * ソートされているため、この条件に一致した時点で
			 * 完了したrcmndのシーケンス番号が歯抜けになっている。
			 * これより後のリストの要素を探索する必要は無い */
			 break;
		}
	}

	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
	/* hrdev->rdev_lockはhvr_free_wait_rpl_cmnd_locked()内で解放する */

	/* 解放待ちリストに登録されているrcmndを解放する */
	if (rcmnd_free_last != NULL){
		hvr_free_wait_rpl_cmnd_locked(hrdev, rcmnd_free_last, irq_rdev);
	}
	else {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
	}
}

/*P1021015 begin*/
/*# *******************************************************************
プライマリの管理領域用rcmndのタイマーを停止し、
必要に応じてrcmndを解放する関数

返り値
 なし

ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock, rpl_cmnd->cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
void hvr_p_del_timer_and_free_mng_rcmnd_work(struct work_struct *work)
{

	struct hvr_rpl_device *hrdev;
	struct hvr_base     *base;
	struct hvr_rpl_cmnd *rcmnd;	/* 本workで新たに解放するrcmnd */
	struct hvr_rpl_cmnd *rcmnd_itr;	/* ループ参照用rcmnd*/
	struct hvr_rpl_cmnd *rcmnd_free_last;	/* 解放するrcmndのうち最も
	 					 * シーケンス番号が大きい要素 */


	unsigned long irq;

	struct hvr_t_free_rpl_cmnd_work_interr	trc_data1;

	base = hvr_get_hvr_base();

	rcmnd = container_of(work, struct hvr_rpl_cmnd, rcmnd_free_work);

	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	hrdev = rcmnd->hrdev;
	/* 管理領域更新IOのタイマーを停止する */
	hvr_delete_timer(HVR_TM_P_LOCAL_IO, rcmnd, 1, &irq);
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);

	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	/* 次の管理領域IOを受付可能(FREE)に設定*/
	hrdev->rinfo.rplmng_rcmnd_status = HVR_RPLMNG_RCMND_FREE;
	
	/*管理領域更新用workを起動し、残留した管理領域更新待ちIOを発行する*/
	queue_work(base->workqueue, &hrdev->p_update_rplmng_work);
	
	/* 管理領域更新用rcmndが事前確保されたものである場合は解放せずにreturnする*/
	if (rcmnd == rcmnd->hrdev->p_rcmnd_mng) {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		return;
	}

	spin_lock(&rcmnd->cmnd_lock);

	/* カウンタが0でない場合(あり得ない)は不良のため、内部エラーでパニックする */
	if (rcmnd->rcmnd_refcount != 0) {
		trc_data1.rcmnd = rcmnd;
		trc_data1.hrdev = hrdev;
		hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_FREE_RPL_CMND_WORK_INTERR,
				&trc_data1, sizeof(trc_data1));
		panic("rcmnd->rcmnd_refcount=%d. errcode=%px, %px\n", rcmnd->rcmnd_refcount, rcmnd, hrdev);  /*P1020882*/
	}

	list_del_init(&rcmnd->entry);
	if (rcmnd->ioseq_no_use == HVR_RCMND_IOSEQ_NO_USE) {
		/* ioseqの管理外の場合(Readや1EBSへのwrite)は、
		    completed_seq(完了済みseq)を更新する処理はせずに、
		    領域解放だけ行う。*/
		spin_unlock(&rcmnd->cmnd_lock);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		mempool_free(rcmnd, &base->rpl_cmnd_pool);
		return;
	}

	/* rcmnd_refcountが0の場合は解放待ちリストにキューイングする */
	hvr_list_add_sorted(&rcmnd->entry, &hrdev->wait_free_rpl_cmnd_head, hvr_ioseq_compare_list);
	rcmnd_free_last = NULL;
	/* 完了済seqnoの値を、「解放待ちリスト（昇順ソート済み）内の要素で、
	 * 完了済seqnoから連続しかつ最も大きいシーケンス番号」に更新する。 */
	list_for_each_entry(rcmnd_itr, 
			&hrdev->wait_free_rpl_cmnd_head, entry) {
		if (hvr_ioseq_compare(rcmnd_itr->ioseq, hrdev->completed_ioseq + 1) == 0) {
			hrdev->completed_ioseq = rcmnd_itr->ioseq;
			rcmnd_free_last = rcmnd_itr;
		} else {
			/* wait_free_rpl_cmnd_headはシーケンス番号の昇順で
			 * ソートされているため、この条件に一致した時点で
			 * 完了したrcmndのシーケンス番号が歯抜けになっている。
			 * これより後のリストの要素を探索する必要は無い */
			 break;
		}
	}

	spin_unlock(&rcmnd->cmnd_lock);
	/* hrdev->rdev_lockはhvr_free_wait_rpl_cmnd_locked()内で解放する */

	/* 解放待ちリストに登録されているrcmndを解放する */
	if (rcmnd_free_last != NULL){
		hvr_free_wait_rpl_cmnd_locked(hrdev, rcmnd_free_last, irq);
	} else {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
	}
}
/*P1021015 end*/

/*# *******************************************************************
解放待ちのrpl_cmndが解放できるかを判定し、解放可能な場合は解放する

返り値
 無し
 
ロック
 必須条件:	hrdev->hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	hrdev->hrdev_lock

特記事項

**********************************************************************/
void hvr_free_wait_rpl_cmnd_locked(
			struct hvr_rpl_device *hrdev,	/* 擬似デバイスのhrdev */
			struct hvr_rpl_cmnd *rcmnd_bf,	/* rcmnd解放待ちリストの要素のうち、
							 * 解放可能かつ最もシーケンス番号が
							 * 大きいrcmndのアドレス */
			unsigned long irq)		/* rdevのIRQ */
{
	struct list_head free_tmp_head;	/* 解放するrcmndへのチェイン */
	struct hvr_rpl_cmnd *rcmnd;
	struct hvr_rpl_cmnd *rcmnd_tmp;
	struct hvr_base *base;

	INIT_LIST_HEAD(&free_tmp_head);

	base = hvr_get_hvr_base();

	/* rdev_lockを確保したままではmempool_free()を呼び出すことができないため、
	 * rcmnd解放待ちリストの先頭要素から、
	 * 解放可能かつ最もシーケンス番号が大きい要素までを
	 * 解放待ち一時リストに移動する */
	list_cut_position(&free_tmp_head,
		&hrdev->wait_free_rpl_cmnd_head, &rcmnd_bf->entry);
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

	
	list_for_each_entry_safe(rcmnd, rcmnd_tmp, &free_tmp_head, entry) {
		list_del_init(&rcmnd->entry);
		mempool_free(rcmnd, &base->rpl_cmnd_pool);
	}
}

/*# *******************************************************************
複製をしたbioの完了時の処理

返り値: 無

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
**********************************************************************/
void hvr_end_clone_bio(struct bio *clone)
{
	bio_put(clone);
}

/*# *******************************************************************
管理領域用bioの完了時の処理

返り値: 無

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
**********************************************************************/
void hvr_end_rplmng_bio(struct bio *bio)
{
	bio_put(bio);
}

/*P1020951 hvr_decide_retry_type_rplmng_local() delete*/

/*P1020726 begin*/
/*# *******************************************************************
p_inprogress_io(擬似デバイスで処理中のIOの数)を減算し、
カウンタが0になった場合は必要に応じてI/O遮断の完了処理をする関数


返り値
 無し

ロック
 必須条件:	hrdev->hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
**********************************************************************/
void hvr_dec_p_inprogress_io(
	struct hvr_rpl_device *hrdev)
{
	struct hvr_t_dec_p_inprogress_io trc_data;

	/* カウンタが0の場合は不良。内部エラーにしてパニックする */
	if (hrdev->p_inprogress_io == 0) {
		trc_data.hrdev = hrdev;					/*P1020909*/
		trc_data.p_inprogress_io = hrdev->p_inprogress_io;	/*P1020909*/
		trc_data.io_fencing = hrdev->io_fencing;		/*P1020909*/
		trc_data.complete_blkio_wait_count = 		/*P1021130*/
			hrdev->complete_blkio_wait_count;	/*P1021130*/
		hvr_global_trc(HVR_TRC_IOERR, 				/*P1020909*/
			HVR_T_DEC_P_INPROGRESS_IO,			/*P1020909*/
			&trc_data, sizeof(trc_data));			/*P1020909*/
		panic("KALVxxxx-E Internal Error occurred. errcode=%d", __LINE__);
	}

	/* カウンタのデクリメント */
	hrdev->p_inprogress_io--;
/*P1020909 begin*/
	/* 最終のIOの時、IO面にトレースを採取 */
	if (hrdev->p_inprogress_io == 0) {
		trc_data.hrdev = hrdev;
		trc_data.p_inprogress_io = hrdev->p_inprogress_io;
		trc_data.io_fencing = hrdev->io_fencing;
		trc_data.complete_blkio_wait_count = 		/*P1021130*/
			hrdev->complete_blkio_wait_count;	/*P1021130*/
		hvr_repl_trc(hrdev, 
			HVR_T_DEC_P_INPROGRESS_IO,
			&trc_data, sizeof(trc_data));
	}
/*P1020909 end*/

	/* I/O遮断中で、発行中のWrite（RESET要求も含む）が0なら
	 * I/O遮断の完了処理関数を呼び出す。
	 */
	/* I/O遮断の対象とするコマンドにはボリュームのリセットも含まれるため、
	 * I/O強制終了のボリュームのリセットの保留処理より後に、遮断の完了処理を
	 * 行う必要がある。
	 */
	if ((hrdev->io_fencing == 1) &&
	    (hrdev->p_inprogress_io <= 0)) {
		hvr_iodone_io_fencing_term(hrdev);
	}

/*P1021130 begin*/
	/* 運用中同期がblock層からのI/Oがなくなるまで待っている状態で、
	 * 発行中のWriteが0なら完了待ちしているスレッド数分起こす
	 */
	if ((hrdev->complete_blkio_wait_count > 0) &&
	    (hrdev->p_inprogress_io <= 0)) {
		for (; hrdev->complete_blkio_wait_count > 0; 
			hrdev->complete_blkio_wait_count--) {
			complete(&hrdev->complete_blkio_wait);
		}
	}
/*P1021130 end*/


}

/*# *******************************************************************
I/O遮断処理の完了処理。処理中のWriteのRequestの数が
0になったタイミングで実行される。

返り値
 無し

ロック
 必須条件:	hrdev->hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
void hvr_iodone_io_fencing_term(
	struct hvr_rpl_device *hrdev)	/* I/O遮断を完了するhrdev構造体 */
{
	struct hvr_base		*base;
	struct hvr_t_iodone_io_fencing_term trc_data1;
	struct hvr_cgpcntl *hcgp;		/* 制御グループの管理
						 * テーブルエントリ */


	base = hvr_get_hvr_base();

	/* I/O遮断状態を解除する */
	hrdev->io_fencing = 0;
	
	/* [01-02限定]IO強制終了状態を解除する。*/		/*P1020833*/
	hrdev->io_cancel = 0;			 		/*P1020833*/

	/* I/O遮断処理が完了したことを独自トレースのI/Oエラー面に
	 * 採取する
	 */
	trc_data1.label = 10;
	trc_data1.hrdev = hrdev;
	trc_data1.cgpid = hrdev->cgpid;
	trc_data1.io_fencing = hrdev->io_fencing;
	trc_data1.cgpcntl_work_req_flag = hrdev->cgpcntl_work_req_flag;
	trc_data1.io_cancel = hrdev->io_cancel;
	trc_data1.p_inprogress_io = hrdev->p_inprogress_io;
	trc_data1.s_inprogress_wrio = hrdev->s_inprogress_wrio;

	hvr_global_trc(HVR_TRC_MAIN,
		       HVR_T_IODONE_IO_FENCING_TERM,
		       &trc_data1, sizeof(trc_data1));

	/* HA Boosterからdisable要求が掛かっている場合は
	 * アクセス制御状態を変更する処理を起動する。*/
	if (hrdev->cgpcntl_work_req_flag == 1) {
		hrdev->cgpcntl_work_req_flag = 0;
		if ((hrdev->cgpid >= 0) &&
		    (hrdev->cgpid < HVR_HAB_MAXCGPNUM)) {
			/* hcgpメンバはドライバの初期化処理の延長でメモリ領域が確保された後は
			 * ドライバアンロードまで領域が解放される事が無いため、
			 * ロック無しで参照している */
			hcgp = &base->hcgp_array->hcgp[hrdev->cgpid];
			queue_work(base->workqueue, &hcgp->cgpcntl_work);
		}
	}

}

/*# *******************************************************************
s_inprogress_wrio(セカンダリでEBSへWrite仕掛中のRequestの数)を減算し、
カウンタが0になった場合にの完了処理をする関数


返り値
 無し

ロック
 必須条件:	hrdev->hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
void hvr_dec_s_inprogress_wrio(
	struct hvr_rpl_device *hrdev)
{
	struct hvr_t_dec_s_inprogress_wrio trc_data;


	/* カウンタが0の場合は不良。内部エラーにしてパニックする */
	if (hrdev->s_inprogress_wrio == 0) {
		trc_data.hrdev = hrdev;				    /*P1020909*/
		trc_data.s_inprogress_wrio = hrdev->s_inprogress_wrio; /*P1020909*/
		hvr_global_trc(HVR_TRC_MAIN,  			    /*P1020909*/
			HVR_T_DEC_S_INPROGRESS_WRIO,  		    /*P1020909*/
			&trc_data, sizeof(trc_data));  		    /*P1020909*/
		panic("KALVxxxx-E Internal Error occurred. errcode=%d", __LINE__);
	}

	/* カウンタのデクリメント */
	hrdev->s_inprogress_wrio--;

	if (hrdev->s_inprogress_wrio == 0) {
/*P1020909 begin*/
		trc_data.hrdev = hrdev;
		trc_data.s_inprogress_wrio = hrdev->s_inprogress_wrio;
		hvr_repl_trc(hrdev, 
			HVR_T_DEC_S_INPROGRESS_WRIO,
			&trc_data, sizeof(trc_data));
/*P1020909 end*/
		complete(&hrdev->vol_wr_cmpl_wait);
	}
}
/*P1020726 end*/
