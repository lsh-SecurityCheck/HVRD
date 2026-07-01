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
#include "hvr_timer.h"
#include "hvr_trace_data.h"	/*P1010118*/
#include "hvr_iodone.h"
#include "hvr_dsm.h"

#define pr_request_err(fmt, args...) \
	pr_err("hvrdl: request-%05d: " fmt, __LINE__, ## args)


#define HVR_MSG_INTERNAL_ERR "panic"

/*# ********************************************************************
inconsistent_policyパラメータの指定に従い、レプリケーション擬似デバイスを
閉塞、もしくはカーネルをパニックさせる関数。

返り値
 無し

ロック
 必須条件:	hrdev.hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
//void hvr_inconsistent_policy(
//	struct hvr_rpl_device *hrdev)	/* i : 処理対象のレプリケーション擬似
//					 *     デバイスのhvr_rpl_device構造体
//					 */
//{
//	struct hvr_t_inconsistent_policy	trc_data1;
//
//
//	/* 独自トレースの主要処理面に情報を採取する */
//	trc_data1.hrdev			= hrdev;
//	trc_data1.inconsistent_policy	= hrdev->rdev_cfg_value.inconsistent_policy;
//
//	hvr_global_trc(HVR_TRC_IOERR, HVR_T_INCONSISTENT_POLICY,
//		&trc_data1, sizeof(trc_data1));
//
//	///* HSDRVL_R_MIRROR_INCONSISTENT_P(整合性を保証できない
//	// * 可能性を検出)のRASLOG情報を出力する
//	// */
//	//hsd_raslog(HSDRVL_R_MIRROR_INCONSISTENT_P,
//	//	hrdev, NULL, NULL);
//
//	switch (hrdev->rdev_cfg_value.inconsistent_policy) {
//	/* inconsistent_policyがblockadeの場合は、 */
//	case HVR_INCONSISTENT_POLICY_BLOCKADE:
//		/* 当該ミラーリング用擬似デバイスを閉塞させる */
//		hvr_blockade_rdev(hrdev);
//
//		break;
//
//	/* inconsistent_policyがpanicの場合は、 */
//	case HVR_INCONSISTENT_POLICY_PANIC:
//
//		/* panic()関数を実行することでパニックさせる */
//		panic(HVR_MSG_INTERNAL_ERR);
//
//		break;
//
//	default:
//		/* ありえない条件。
//		 * 独自トレースは関数の頭で採取しているため採取しない。
//		 */
//		break;
//	}
//}

/*P1020732 begin*/
/*# ********************************************************************
レプリケーション擬似デバイスを閉塞状態にする関数。

返り値
 0:	擬似デバイスの閉塞状態への変更に成功			P1021064
   	擬似デバイスが既に閉塞状態である			P1021064
 -EBUSY:DSMロックの獲得に失敗した				P1021064
 -EIO:	DSMの更新に失敗した					P1021064

ロック
 必須条件:	無し
 確保解放:	hrdev.hrdev_lock、rpl_dev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
int hvr_blockade_rdev(						/*P1021064*/
	struct hvr_rpl_device *hrdev)	/* i : 閉塞状態とするレプリケーション擬似
					 *     デバイスのhvr_rpl_device構造体
					 */
{
	struct hvr_base *base;
	struct hvr_dsm_rdev *dsm_rdev;				/*P1021064*/
	int rc;
	unsigned long irq;
	struct hvr_t_blockade_rdev_err trc_data1;
	
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

	/* hvr_dsm_w_lock */
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		/* 独自トレース */
		trc_data1.hrdev = hrdev;
		trc_data1.label = 10;
		trc_data1.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_BLOCKADE_RDEV_ERR,
			&trc_data1, sizeof(trc_data1));
		return (-EBUSY);				/*P1021064*/
	}

/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/

	/* 既にレプリケーション用擬似デバイスが閉塞されていれば、リターンする */
	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade == HVR_RPL_BLOCKADE) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		return (0);					/*P1021064*/
	}

	/* レプリケーション用擬似デバイスの状態を閉塞状態とする */
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].blockade = HVR_RPL_BLOCKADE;

	/* localを更新しているのでupdateする */
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		/* 独自トレース */
		trc_data1.hrdev = hrdev;
		trc_data1.label = 20;
		trc_data1.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_BLOCKADE_RDEV_ERR,
			&trc_data1, sizeof(trc_data1));
		
		/* エラー終了 */
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		return (-EIO);					/*P1021064*/
	}
	/* hvr_dsm_w_unlock */
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
	
//	/* HVR_R_REPLI_BLOCKADE_P（レプリケーション用擬似デバイスの閉塞）の
//	 * RASLOG情報を出力する
//	 */
//	hvr_raslog(HVR_R_REPLI_BLOCKADE_P, hrdev, NULL, NULL);
//
//	/* レプリケーション擬似デバイスに対して、I/O強制終了処理を行う */
//	hvr_io_cancellation_repli(hrdev);

	return (0);						/*P1021064*/
}
/*P1020732 end*/


/*# ********************************************************************
レプリケーション擬似デバイスに対するI/O強制終了処理を起動する関数。

返り値
  無し

ロック
 必須条件:	hrdev.hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 I/O強制終了処理は、hfclddへ発行中の要求がない場合は本関数内で完了する。
 hfclddへ発行中の要求がある場合は、hfclddへ発行中の要求がなくなったところ
 (iodone)で完了する。

***********************************************************************/
//void hvr_io_cancellation_repli(
//	struct hvr_rpl_device *hrdev)	/* i : I/O強制終了処理を行う
//					 *     レプリケーション擬似デバイスの
//					 *      hvr_rpl_device構造体
//					 */
//{
//	struct hvr_rpl_cmnd *rcmnd;
//	struct hvr_rpl_cmnd *rcmnd_end;
//	int rpl_id_local;
//	int rpl_id_remote;
//	unsigned long irq_rcmnd;
//
//	rpl_id_local = hvr_get_hvdev_rpl_id(hrdev, HVR_VOL_TYPE_LOCAL);
//	rpl_id_remote = (rpl_id_local + 1) % 2;
//	
//	/* レプリケーション擬似デバイスで受領したすべてのIO(rcmnd)を
//	 * エラーにする。
//	 */
//
//	/* 全てのIOをエラーにするため、
//	 * 管理領域用のrcmndを除く、すべてのrcmndをIO処理中のリストに移動する。
//	 */
//	list_for_each_entry_safe(rcmnd, rcmnd_end, &hrdev->rinfo.rcmnd_self_update_mrmng_list, entry) {
//		list_move_tail(&rcmnd->entry, &hrdev->rinfo.rcmnd_in_progress);
//	}
//
//	list_for_each_entry_safe(rcmnd, rcmnd_end, &hrdev->rinfo.rcmnd_wait_update_mrmng_list, entry) {
//		list_move_tail(&rcmnd->entry, &hrdev->rinfo.rcmnd_in_progress);
//	}
//
//
//	/* 全てのIOをエラーにする */
//	list_for_each_entry_safe(rcmnd, rcmnd_end, &hrdev->rinfo.rcmnd_in_progress, entry) {
//		spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);
//		/* rcmndのIO結果をIOエラーにする */
//		rcmnd->blk_status = BLK_STS_IOERR;
//		/* 管理領域更新bitをクリアする */
//		rcmnd->p_rmng_upd_status = HVR_RMNG_UPD_NONE;
//		/* ローカルボリュームとリモートボリュームで、
//		 * 完了していない側(両方の場合もある)のrcmndを完了状態にする。
//		 */
//		if (rcmnd->complete_io[rpl_id_local] == 0) {
//			if (rcmnd->complete_io[rpl_id_remote] == 0) {
//				hvr_try_complete_req(hrdev, rcmnd, (HVR_IODONE_TYPE_RPLMNG | HVR_IODONE_TYPE_VOL_LOCAL | HVR_IODONE_TYPE_VOL_REMOTE), irq_rcmnd);
//			} else {
//				hvr_try_complete_req(hrdev, rcmnd, 
//					(HVR_IODONE_TYPE_RPLMNG |
//					 HVR_IODONE_TYPE_VOL_LOCAL), irq_rcmnd);
//			}
//		} else if (rcmnd->complete_io[rpl_id_remote] == 0){
//			hvr_try_complete_req(hrdev, rcmnd, 
//				(HVR_IODONE_TYPE_RPLMNG |
//				 HVR_IODONE_TYPE_VOL_REMOTE), irq_rcmnd);
//		} else {
//			/* IOが両方とも既に完了している状態はあり得ない */
//			panic("internal error");
//		}
//	}
//}

/*# ********************************************************************
セカンダリ側でIOエラーが発生した場合の共通処理

返り値
 0:	成功(エラー終了したrcmndで管理領域を更新しない)
 1:	成功(エラー終了したrcmndで管理領域を更新する)
 負の値:失敗
ロック
 必須条件:	hrdev->hrdev_lock, rcmnd->cmnd_lock, dsm->rpl_dev_lock *P1021512*
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	rcmnd->cmnd_lock
特記事項:
 本関数は直接使用せず、hvr_p_sec_error_handle_dsm_r_nolockedを使用すること *P1021512*
***********************************************************************/
static int hvr_p_sec_error_handle_internal(			    /*P1021512*/
	struct hvr_rpl_cmnd *rcmnd,	/* セカンダリ側IOがエラー終了したrcmnd */
	struct hvr_rpl_device *hrdev,	/* セカンダリ側IOがエラー終了したhrdev */
	bool dsm_locked)                /* dsm->rpl_dev_lockの確保済か否か    *//*P1021512*/
{
	int rcmnd_moved;
	int rc;
	int local_rpl_id;

	struct hvr_rpl_cmnd *rcmnd_ent;		/* リストから取り出したrcmnd */
	struct hvr_rpl_cmnd *rcmnd_ent_end;	/* リストから取り出したrcmnd */

	int diff_bit_onvol;
	int diff_bit_master;

	struct hvr_t_p_sec_error_handle	trc_data1;

	struct hvr_base *base;
	struct hvr_dsm_rdev	*dsm_rdev;
/*P1021040 begin*/
	unsigned long unit_size;	/* 差分ビットマップ1bitで管理する
					 * ユーザデータ領域のbyte数
					 */
	int start_bit_off;		/* 開始LBAのビット */
	int end_bit_off;		/* 終了LBAのビット */
/*P1021040 end*/


	rcmnd_moved = 0;

	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];

	local_rpl_id = hvr_get_hvdev_rpl_id(hrdev, HVR_VOL_TYPE_LOCAL);	/*P1020833*/

/*P1020833 begin*/
	/* IO強制終了処理中にセカンダリから報告されたIO結果がエラーの場合は
	 * プライマリ側のIO結果が成功の場合のみ擬似デバイスをstale化する */
	if ((rcmnd->p_io_cancel_flag_remote == HVR_RCMND_IOC_IODONE) &&
	    (rcmnd->complete_io[local_rpl_id] == 1) &&
	    (rcmnd->p_blk_status_local == BLK_STS_OK)) {
		trc_data1.line_num = __LINE__;
		trc_data1.rcmnd = rcmnd;
		trc_data1.hrdev = hrdev;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_P_SEC_ERROR_HANDLE,
				&trc_data1, sizeof(trc_data1));
	} else if (rcmnd->p_io_cancel_flag_remote != HVR_RCMND_IOC_NONE){
		/*IO強制終了処理により終了されたIOと
		 *IO強制終了処理中にリトライアウトしたIOではstale化しない */
		spin_unlock(&rcmnd->cmnd_lock);
		return 0;
	} else {
		/* IO強制終了処理中でない場合はstale化する*/
		trc_data1.line_num = __LINE__;
		trc_data1.rcmnd = rcmnd;
		trc_data1.hrdev = hrdev;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_P_SEC_ERROR_HANDLE,
				&trc_data1, sizeof(trc_data1));
	}
/*P1020833 end*/

	if (dsm_locked == false) {				    /*P1021512*/
		/*rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);*//*P1020847*/
		rc = hvr_dsm_r_lock_spin(&dsm_rdev->rpl_dev_lock);/*P1020847*/
		if (rc != 0) {
			trc_data1.line_num = __LINE__;
			trc_data1.rcmnd = rcmnd;
			trc_data1.hrdev = hrdev;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_P_SEC_ERROR_HANDLE,
					&trc_data1, sizeof(trc_data1));
			spin_unlock(&rcmnd->cmnd_lock);
			return -EINVAL;
		}
	}							    /*P1021512*/

	/* レプリケーション擬似デバイスがsync状態の場合はstale化を実施する */	
	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status ==
		HVR_RPL_STATE_SYNC ||				/*P1020807*//*P1021130*/
	    dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status ==  	/*P1021130*/
		HVR_RPL_STATE_SYNCING) {			/*P1021130*/
/*P1020833 delete*/
		/* レプリケーション擬似デバイスをstaleにするため、
		 * エラーが発生したrcmndにstale化の管理領域更新フラグを立てる
		 */
		rcmnd->p_rmng_upd_status |= HVR_RMNG_UPD_RPL_DEV_STATUS;
		rcmnd->p_rmng_upd_status |= HVR_RMNG_UPD_DIRTY_CLEAR;	/*P1021040*/

		/* エラーになったrcmndはIO処理中リストに接続されている。
		 * このリストから自分で管理領域を更新するrcmndのリスト①へ
		 * 移動する。
		 */
		list_move_tail(&rcmnd->entry,
			       &hrdev->rinfo.rcmnd_self_update_mrmng_list);
		rcmnd_moved = 1;
	}
	
	/* エラーになったWrite範囲が既に差分としてボリュームへ
	 * 反映済みかを判定する。反映済みの場合は既にstale状態
	 * であると考えられるため、このrcmndのエラーにより
	 * staleに変更する必要はない。
	 */
	rc = hvr_check_diff_bitmap_update(
		hrdev,
		blk_rq_pos(rcmnd->p_req_rpl),
		blk_rq_sectors(rcmnd->p_req_rpl));
	switch (rc) {
	case HVR_RC_DIFF_NO_UPD:				/*P1021040*/
		/*「管理領域②(ディスク上のコピー) 差分bitmap」の当該bitがonの場合
		 * 差分bitmapは更新しない */
		break;
	case HVR_RC_DIFF_UPD_AFTER_IO:				/*P1021040*/
		/* 「管理領域②(ディスク上のコピー) 差分bitmap」の当該bitがoffで、
		 * 「「管理領域①(最新)差分bitmap」の当該bitがonの場合
		 * 別IOで差分が更新されるので、
		 * 「発行中の管理領域更新完了待ちrcmndリスト②」へ移動する */
		rcmnd->p_rmng_upd_status |= HVR_RMNG_UPD_DIFF_BITMAP;
		if (rcmnd_moved == 0) {				/*P1021040*/
			list_move_tail(&rcmnd->entry,
			       &hrdev->rinfo.rcmnd_wait_update_mrmng_list);
		}						/*P1021040*/

		break;
	case HVR_RC_DIFF_UPD:					/*P1021040*/
		/*「管理領域②(ディスク上のコピー) 差分bitmap」の当該bitがoffで、
		 *「管理領域①(最新)差分bitmap」の当該bitがoffの場合
		 * 自分のIOにより差分ビットマップを更新する */
		rc = hvr_write_diff_bitmap(			/*P1021040*/
			hrdev,					/*P1021040*/
			blk_rq_pos(rcmnd->p_req_rpl),		/*P1021040*/
			blk_rq_sectors(rcmnd->p_req_rpl));	/*P1021040*/
		rcmnd->p_rmng_upd_status |= HVR_RMNG_UPD_DIFF_BITMAP;
		if (rcmnd_moved == 0) {
			/* エラーになったrcmndはIO処理中リストに接続されている。
			 * このリストから自分で管理領域を更新するrcmndのリスト①へ
			 * 移動する。
			 */
			list_move_tail(&rcmnd->entry,
				       &hrdev->rinfo.rcmnd_self_update_mrmng_list);
		}
		break;
	default:
		/* 内部エラー(あり得ない) */
		trc_data1.line_num = __LINE__;
		trc_data1.rcmnd = rcmnd;
		trc_data1.hrdev = hrdev;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_P_SEC_ERROR_HANDLE,
				&trc_data1, sizeof(trc_data1));
		if (dsm_locked == false ){			    /*P1021512*/
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);  /*P1021512*/
		}						    /*P1021512*/
		spin_unlock(&rcmnd->cmnd_lock);
		return -EINVAL;
	}
	
	if (((rcmnd->p_rmng_upd_status & HVR_RMNG_UPD_RPL_DEV_STATUS) == 0) &&
	    ((rcmnd->p_rmng_upd_status & HVR_RMNG_UPD_DIFF_BITMAP) == 0)) {
		/* 「管理領域更新bit(stale)」「管理領域更新bit(差分bitmap)」の
		 * どちらもセットされていない場合は何もしない */
		if (dsm_locked == false ){			    /*P1021512*/
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);  /*P1021512*/
		}						    /*P1021512*/
		spin_unlock(&rcmnd->cmnd_lock);
		return 0;
	}

	/*rcmnd(IO)に「管理領域更新bit(管理領域更新後IO完了)」をセットする。 */
	rcmnd->p_rmng_upd_status |= HVR_RMNG_UPD_CMP_IO_AFTER_UPD; /*P1010450*/
	/* 管理領域更新状態にする */
	rcmnd->p_req_refcount |= HVR_RCMND_REQ_RCNT_ST_UPDATE_MRMNG;
	
	/* ローカルボリュームへのIOが既に完了しているかを判定する *//*P1020833*/
	if (rcmnd->complete_io[local_rpl_id] == 1) {		/*P1010450*/
		base = hvr_get_hvr_base();
		queue_work(base->workqueue, &hrdev->p_update_rplmng_work);
	}
/*P1020841 begin*/
	else {
		panic("KALVxxxx-E: Internal Error. error_code=complete_io[local_rpl_id]!=1");
	}
/*P1020841 end*/
	spin_unlock(&rcmnd->cmnd_lock);

/*P1021215 delete*/
	if (dsm_locked == false ){				    /*P1021512*/
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);	    /*P1021512*/
	}				  			    /*P1021512*/
	return 1;
}

/*P1021512 begin*/
/*# ********************************************************************
セカンダリ側でIOエラーが発生した場合の共通処理(dsm_r_lockをビジー獲得する不良版)

返り値
 0:	成功(エラー終了したrcmndで管理領域を更新しない)
 1:	成功(エラー終了したrcmndで管理領域を更新する)
 負の値:失敗
ロック
 必須条件:	hrdev->hrdev_lock, rcmnd->cmnd_lock, dsm->rpl_dev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	rcmnd->cmnd_lock
特記事項:
 本関数にはdsm->rpl_dev_lock(ウェイト型排他)をビジーループで獲得する不良がある。
  (ロックが衝突するとカーネルハングアップに至る)
 本関数は使用せず、呼出し元でdsm->rpl_dev_lockを獲得してから
 hvr_p_sec_error_handle_dsm_r_nolocked()を使用すること。
***********************************************************************/
int hvr_p_sec_error_handle(
	struct hvr_rpl_cmnd *rcmnd,	/* セカンダリ側IOがエラー終了したrcmnd */
	struct hvr_rpl_device *hrdev)	/* セカンダリ側IOがエラー終了したhrdev */
{
	return hvr_p_sec_error_handle_internal(rcmnd, hrdev, false);
}

/*# ********************************************************************
セカンダリ側でIOエラーが発生した場合の共通処理(dsm_r_lockを獲得しない安全版)

返り値
 0:	成功(エラー終了したrcmndで管理領域を更新しない)
 1:	成功(エラー終了したrcmndで管理領域を更新する)
 負の値:失敗
ロック
 必須条件:	hrdev->hrdev_lock, rcmnd->cmnd_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	rcmnd->cmnd_lock
特記事項
 hvr_p_sec_error_handle()[不良有]ではなく、本関数を使用すること。
 hvr_p_sec_error_handle()の使用箇所を全て本関数に置き換えたら、
 本関数をリネームし、hvr_p_sec_error_handle()[不良有]と置き換える
***********************************************************************/
int hvr_p_sec_error_handle_dsm_r_nolocked(
	struct hvr_rpl_cmnd *rcmnd,	/* セカンダリ側IOがエラー終了したrcmnd */
	struct hvr_rpl_device *hrdev)	/* セカンダリ側IOがエラー終了したhrdev */
{
	return hvr_p_sec_error_handle_internal(rcmnd, hrdev, true);
}
/*P1021512 end*/

/*P1010450 begin*/
/*# ********************************************************************
通信不可となったホストを切り離す

返り値
 0:	切り離し成功
 負の値:失敗
ロック
 必須条件:	base_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
int hrv_split_host(
	struct hvr_connection *conn)
{

	conn->stat = HVR_CON_STAT_ERROR;
	
	/* 必要な後処理を入れる
	 * 01-01では状態変更のみ実施 */
	 
	return 0;

}

/*# ********************************************************************
擬似デバイスの自ホストでのactivityがonline-primaryであるかを	*P1021399*
確認後に、対象の擬似デバイスの共有メモリを「切り離し済」状態に	*P1021399*
設定する。

返り値
 0:	切り離し成功
 負の値:失敗
ロック
 必須条件:	無し
 確保解放:	dsm_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
online-primaryでない場合は「切り離し状態」の設定をせずに	*P1021399*
成功(0)を返す							*P1021399*
***********************************************************************/
int hrv_split_rpl_device(
	struct hvr_rpl_device	*hrdev)
{
	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	unsigned long		save_irq;
	int			i;			/*P1021399*/


	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];

	spin_lock_irqsave(&dsm_rdev->rpl_dev_lock.dsm_lock, save_irq);
/*P1021399 begin*/
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (strncmp(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].
				rdev_each_host[i].hostname,
			    base->self_host.hostname,
			    HVR_MAX_HOSTNAME) == 0) {
			if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].
					rdev_each_host[i].activity ==
			    HVR_RPL_ACT_ONLINE_PRIMARY) {
				dsm_rdev->rpl_dev_lock.rpl_split = 1;
			}
		}
	}
/*P1021399 end*/
	spin_unlock_irqrestore(&dsm_rdev->rpl_dev_lock.dsm_lock, save_irq);
	
	/* 必要な後処理を入れる
	 * 01-01では状態変更のみ実施 */
	 
	return 0;

}
/*P1010450 end*/
/*P1021397 begin*/
/*# ********************************************************************
指定した擬似デバイスの共有メモリを「切り離し済」状態に設定する。

返り値
 0:	切り離し成功

ロック
 必須条件:	無し
 確保解放:	dsm_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本関数はレプリケーション用擬似デバイスの状態チェックを行わずに
 切り離し済状態に設定する。
 hvr_split_rpl_deviceはレプリケーション用擬似デバイスの状態を
 チェックし、切り離し済状態にするため、原則hvr_split_rpl_deviceを
 使用すること。
***********************************************************************/
int hvr_split_rpl_device_force(
	struct hvr_rpl_device	*hrdev)	/* i : 切り離し済にするhrdev構造体アドレス */
{
	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	unsigned long		save_irq;
	
	
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];

	spin_lock_irqsave(&dsm_rdev->rpl_dev_lock.dsm_lock, save_irq);
	dsm_rdev->rpl_dev_lock.rpl_split = 1;
	spin_unlock_irqrestore(&dsm_rdev->rpl_dev_lock.dsm_lock, save_irq);
	
	return 0;
}
/*P1021397 end*/
/*P1020732 begin*/
/*# ********************************************************************
レプリケーション擬似デバイスをstale状態にする関数

返り値
 0:     staleに変更した、または既にstale
 0以外: staleに変更が失敗した

ロック
 必須条件:	無し
 確保解放:	hrdev.hrdev_lock、hvr_dsm_w_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
int hvr_stale_rdev(
	struct hvr_rpl_device *hrdev,	/* i : stale状態とするレプリケーション擬似
					 *     デバイスのhvr_rpl_device構造体
					 */
	int stale_id)			/* i : staleにするvolのid*/
{
	struct hvr_base *base;
	struct hvr_dsm_rdev	*dsm_rdev;
	int rc;
	unsigned long irq;
	struct hvr_t_stale_rdev_err trc_data1;
	
	
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
	
	/* hvr_dsm_w_lock */
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);	/*P1021122*/
	
	if (rc != 0) {
		/* 独自トレース */
		trc_data1.hrdev = hrdev;
		trc_data1.label = 10;
		trc_data1.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_STALE_RDEV_ERR,
			&trc_data1, sizeof(trc_data1));
		return -ENOENT;
	}
	
	/* 既にレプリケーション用擬似デバイスがstaleであれば、リターンする */
	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status == HVR_RPL_STATE_STALE) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		
		trc_data1.hrdev = hrdev;
		trc_data1.label = 20;
		trc_data1.rc = 0;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_STALE_RDEV_ERR,
			&trc_data1, sizeof(trc_data1));
		return 0;
	}

/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/

	/* 共有メモリのrpl_status、real_dev_statusをstaleに更新する */
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_status = HVR_RPL_STATE_STALE;
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[stale_id] =
				HVR_RPL_VOLSTATE_STALE;
	
	/* updateする */
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	
	if (rc != 0) {
		/* 独自トレース */
		trc_data1.hrdev = hrdev;
		trc_data1.label = 30;
		trc_data1.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_STALE_RDEV_ERR,			/*P1020944*/
			&trc_data1, sizeof(trc_data1));
		
		/* エラー終了 */
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		return -ENOENT;
	}
	/* hvr_dsm_w_unlock */
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
	
	return 0;
}
/*P1020732 end*/

/*P1020726 begin*/
/*# ********************************************************************
レプリケーション擬似デバイスに対するI/O強制終了処理を起動する関数。

返り値
  無し

ロック
 必須条件:	hrdev->hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 01-02ではI/O強制終了を実装しないため何もしない。

***********************************************************************/
void hvr_io_cancellation(struct hvr_rpl_device *hrdev) {
	return;
}

/*# ********************************************************************
レプリケーション擬似デバイスに対するI/O遮断処理を起動する関数。

返り値
  HVR_IO_FENCING_COMPLETED:	I/O遮断処理を起動し、本関数内で完了した
  HVR_IO_FENCING_INPROGRESS:	I/O遮断処理を起動し、本関数内で完了しなかった
  HVR_IO_FENCING_INPROGRESS:	既にI/O遮断処理が実行中であった

ロック
 必須条件:	hrdev->hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 I/O遮断処理は、処理中のWriteのRequestがない場合
 (inprogress_wrio=0の場合)は本関数内で完了する。
 hfclddへ発行中のwrite要求やリセット要求がある場合は、要求がなくなった
 ところ(iodone)で完了する。

***********************************************************************/
int hvr_io_fencing_repli(
	struct hvr_rpl_device *hrdev,	/* i : I/O遮断処理を行う擬似デバイスの
					 *     hrdev構造体
					 */
	int use_io_cancel,		/* i : I/O遮断時にI/O強制終了処理を
					 *     実行するか否か
					 */
	unsigned long *irq)		/* i : IRQ */
{
	int	pre_io_cancel;		/* io_cancelの一時退避用変数 */
	struct hvr_t_iodone_io_fencing_term trc_data1;


	/* I/O遮断処理中であるかを判定し、I/O遮断処理中であるならリターンする */
	if (hrdev->io_fencing == 1) {
		return (HVR_IO_FENCING_INPROGRESS);
	}

	/* I/O遮断処理中状態を設定する */
	hrdev->io_fencing = 1;

	/* 01-02ではIO強制終了機能でリセットしないため、
	 * io_cancelフラグの設定のみを行う。 */
#if 0								/*P1020833*/
	/* I/O強制終了処理を実行する指定がされている場合、I/O強制終了処理を
	 * 実行する。指定されていない場合は、io_cancelを1に設定し、以降のI/O
	 * を全てエラーにする。
	 */
	if (use_io_cancel == HVR_IO_FENCING_IOCANCEL_USED) {
		hvr_io_cancellation(hrdev);
	} else {
		pre_io_cancel   = hrdev->io_cancel;

	}
#endif								/*P1020833*/

	/* [01-02限定]IO強制終了状態を設定する。*/		/*P1020833*/
	hrdev->io_cancel = 1;			 		 /*P1020833*/


	if (hrdev->queue != NULL){
		spin_unlock_irqrestore(&hrdev->hrdev_lock, *irq);
		/* ブロック層に滞留しているrequestを
		 *hvr_rpl_dev_queue_rq()でエラーにする */
		blk_mq_run_hw_queues(hrdev->queue, false);
		spin_lock_irqsave(&hrdev->hrdev_lock, *irq);
	}

	/* I/O遮断処理の完了判定 */
	/* 処理中のWriteのRequestの数を判定し、要求数が0なら */
	if (hrdev->p_inprogress_io <= 0) {
		/* I/O遮断処理中状態を解除する */
		hrdev->io_fencing = 0;

		/* 01-02ではio_cancelフラグを強制的にONにしているため、
		 * IOがすべて完了したタイミングでOFFにする */
#if 0								/*P1020833*/
		/* I/O強制終了処理を実行していない場合は、I/O強制終了処理中
		 * 状態を元に戻す。
		 */
		if (use_io_cancel != HVR_IO_FENCING_IOCANCEL_USED) {
			hrdev->io_cancel = pre_io_cancel;
		}
#endif								/*P1020833*/
		/* [01-02限定]IO強制終了状態を解除する。*/	/*P1020833*/
		hrdev->io_cancel = 0;			  	/*P1020833*/

		/* I/O遮断処理が完了したことを独自トレースのI/Oエラー面に
		 * 採取する
		 */
		trc_data1.label = 25;
		trc_data1.hrdev = hrdev;
		trc_data1.cgpid = hrdev->cgpid;
		trc_data1.io_fencing = hrdev->io_fencing;
		trc_data1.io_cancel = hrdev->io_cancel;
		trc_data1.cgpcntl_work_req_flag = hrdev->cgpcntl_work_req_flag;
		trc_data1.p_inprogress_io = hrdev->p_inprogress_io;
		trc_data1.s_inprogress_wrio = hrdev->s_inprogress_wrio;

		hvr_global_trc(HVR_TRC_MAIN,
			       HVR_T_IODONE_IO_FENCING_TERM,
			       &trc_data1, sizeof(trc_data1));

//		/* 保留されているI/Oがあった場合に、そのI/Oを発行するために
//		 * iodone処理用のタスクレットをスケジュールする
//		 */
//		tasklet_schedule(&hdev->iodone_tasklet);

		/* HVR_IO_FENCING_COMPLETEDを返り値に設定してリターン */
		return (HVR_IO_FENCING_COMPLETED);
	}
	
	/* HVR_IO_FENCING_INPROGRESSを返り値に設定してリターン */
	return (HVR_IO_FENCING_INPROGRESS);
}
/*P1020726 end*/
