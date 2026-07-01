/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#include <linux/module.h>
#include <linux/spinlock.h>
#include <linux/blkdev.h>
#include <linux/blk-mq.h>

#include "libhvrdl.h"

#include "hvr_base.h"
#include "hvr_replication_device.h"
#include "hvr_transport.h"
#include "hvr_timer.h"
#include "hvr_iodone.h"
#include "hvr_trace.h"
#include "hvr_trace_data.h"
#include "hvr_dsm.h"


/*# *******************************************************************
ローカルボリュームの管理領域IOの完了の受付関数

返り値


ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock, rpl_cmnd->cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 rpl_cmnd->cmnd_lockを取った状態で呼び出すこと。
 本関数はcmnd_lockを外してからリターンする。

**********************************************************************/
enum rq_end_io_ret hvr_local_rpl_mng_iodone(
	struct request *req,
	blk_status_t blk_status)
{
	struct hvr_rpl_cmnd *rcmnd;		/* IOが完了したrcmnd */
	struct hvr_rpl_device	*hrdev;
	struct hvr_base *base;
	enum rq_end_io_ret io_ret;
	unsigned long irq_rcmnd;
	int rc;
	struct list_head	list_he;

	rcmnd = req->end_io_data;
	hrdev = rcmnd->hrdev;
	
	INIT_LIST_HEAD(&list_he);

//	spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);
	hrdev->rinfo.mrmng_update_done = 1;
/* P1020849 begin */
	/* 01-02ではタイムアウトした時の処理はOSカーネルのIO Reset用処理を
	 * コールする等の作りこみの不足があるため、呼び出さないようにする。
	 */
//	rc = hvr_try_to_del_timer_sync(&rcmnd->p_tm_local_io_timer);
//	if (rc < 0) {
//		/* 成功時が>=0なので、失敗時は負。-1とは限らない*/
//		/* タイマハンドラでタイムアウト処理が起動中のため、
//		 * IOの完了処理はハンドラで実施する。
//		 */
//		base = hvr_get_hvr_base();
//		queue_work(base->workqueue, &rcmnd->timer_cancel_work);
//		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
//		return RQ_END_IO_NONE;
//	}
/* P1020849 end */
//	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
	io_ret = hvr_local_rpl_mng_iocomplete(req, blk_status, rcmnd);

	return io_ret;
}
/*P1021118 begin*/
/*# ********************************************************************
差分ビットマップ領域分割更新用workqueue

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	cmnd_lock,rdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

注意事項
***********************************************************************/
void hvr_bitmap_upd_split_work(struct work_struct *work)
{
	struct hvr_rpl_cmnd *rcmnd;	/* 自分で管理領域を更新するrcmnd */
	struct hvr_rpl_device *hrdev;	/* 管理領域を更新する擬似デバイス*/
	struct hvr_vol_device *hvdev;	/* IO発行先vdev */
	struct hvr_base 		*base;
	struct hvr_dsm_cluster		*dsm_cluster;
	struct hvr_diff_bitmap_info	*diff_bm_info;
	struct hvr_t_bitmap_upd_split_work trc_data1;

	int rc;
	unsigned long		irq;
	unsigned long long	iosize;
	unsigned long long	rplmng_lba;
	unsigned long long	io_lba;
	char			*rplmng_iobuf;

	base = hvr_get_hvr_base();
	rcmnd = container_of(work, struct hvr_rpl_cmnd, rcmnd_bitmap_upd_split_work);
	hrdev = rcmnd->hrdev;
	diff_bm_info = hrdev->rinfo.diff_bm_info;

	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	/* 管理領域更新IOのタイマーを停止する */
	hvr_delete_timer(HVR_TM_P_LOCAL_IO, rcmnd, 1, &irq);
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);

	rplmng_iobuf = NULL;
	iosize = 0;
	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	/*ローカル側のvdevを取得する*/
	hvdev = hvr_get_local_hvdev(hrdev);
	if(hvdev == NULL) {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		trc_data1.label = 10;
		trc_data1.hrdev = hrdev;
		trc_data1.rcmnd = NULL;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_BITMAP_UPD_SPLIT_WORK,
			&trc_data1, sizeof(trc_data1));
		return;
	}
/*P1021153 delete*/
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		trc_data1.label = 20;
		trc_data1.hrdev = hrdev;
		trc_data1.rcmnd = NULL;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_BITMAP_UPD_SPLIT_WORK,
			&trc_data1, sizeof(trc_data1));
		return;
	}
	/* 更新する管理領域のLBAを取得する */
	rplmng_lba = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev->dev_id].rplmng_lba;
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

/*P1021153 begin*/
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	io_lba = rplmng_lba + 
		 HVR_RPLMNG_TBL_OFFSET + 
		 HVR_RPLMNG_BITMAP_START_SECTOR +
		(rcmnd->update_bitmap_start / HVR_BLKSIZE);
	iosize = rcmnd->update_bitmap_end -
			rcmnd->update_bitmap_start;
	rplmng_iobuf =
		(char *)&hrdev->rinfo.diff_bm_info->diff_iobuf +
		rcmnd->update_bitmap_start;
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
	rcmnd->update_bitmap_start = 0;				/*P1021161*/
/*P1021153 end*/

	rc = hvr_rpl_mng_issue_io(hrdev,			/*P1021245*/
		rcmnd,
		io_lba,	
		iosize,
		rplmng_iobuf,
		DMA_TO_DEVICE);
/*P1021245 begin*/
	if (rc != 0) {
		/* IO発行不可な場合はIOエラーでリトライアウトした場合と同じ処理をする */
		hrdev->rinfo.mrmng_update_done = 1;
		hvr_retryout_local_rpl_mng_req(hrdev, rcmnd);
	}
/*P1021245 end*/
	return;
}
/*P1021118 end*/

/*P1021245 begin*/
/*# *******************************************************************
ローカルボリュームの管理領域IOの完了処理のうち、
リトライアウト処理を行う関数

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock　rcmnd_cur->cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
**********************************************************************/
void hvr_retryout_local_rpl_mng_req(
	struct hvr_rpl_device *hrdev,
	struct hvr_rpl_cmnd *rcmnd)
{
	struct hvr_base *base;
	unsigned long irq_rdev;
	unsigned long irq_rcmnd;
	
	struct hvr_rpl_cmnd *rcmnd_cur;
	struct hvr_rpl_cmnd *rcmnd_end;
	struct hvr_rpl_cmnd *rcmnd_mng_upd;	/* 管理領域更新完了待ちのrcmnd */
	struct hvr_rpl_cmnd *rcmnd_mng_upd_end;
	struct list_head	list_he;	/*「発行中の管理領域更新完了待ち
						 * rcmndリスト②」から取り出した
						 * 全てのrcmndを一時保存するリスト */
	struct hvr_vol_device *hvdev;
	int rpl_id_local;
	int rpl_id_remote;

	base = hvr_get_hvr_base();

	INIT_LIST_HEAD(&list_he);

	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	hvdev = hvr_get_local_hvdev(hrdev);
	rpl_id_local = hvr_get_hvdev_rpl_id(hrdev, HVR_VOL_TYPE_LOCAL);
	rpl_id_remote = (rpl_id_local + 1) % 2;
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
	
	if (hrdev->rdev_cfg_value.inconsistent_policy ==	/*P1020893*/
		HVR_INCONSISTENT_POLICY_PANIC) {
		panic("panic due to inconsistent_policy");
	} else if(hrdev->rdev_cfg_value.inconsistent_policy ==	/*P1020893*/
		HVR_INCONSISTENT_POLICY_BLOCKADE) {
/*P1020951 begin*/
		/* リトライアウトしたrcmnd(管理領域)が
		 * stale化要求または差分bitamp要求なら擬似デバイスを閉塞し、P1021040
		 * 受領したすべてのIO(rcmnd)をエラーにする。
		 * リトライアウトしたrcmnd(管理領域)が
		 * dirty領域更新要求ならseqno以下の
		 * 管理領域更新完了待ちIO(rcmnd)をエラーにする。
		 */
		if (rcmnd->p_rmng_issue_status ==
			HVR_RMNG_UPD_RPL_DEV_STATUS ||		/*P1021040*/
		    rcmnd->p_rmng_issue_status ==		/*P1021040*/
			HVR_RMNG_UPD_DIFF_BITMAP ||		/*P1021040*/
		    rcmnd->p_rmng_issue_status ==		/*P1021040*/
			HVR_RMNG_UPD_DIRTY_CLEAR) {		/*P1021040*/
/*P1021064 delete*/
					/* 擬似デバイスを閉塞する */
			queue_work(base->workqueue, &hrdev->rplmng_ioerror_work);

			spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
			/* 相手ホストが切り離されている場合でも、		  P1021064
			 * 確実に擬似デバイスを閉塞させるため自ホストを閉塞する   P1021064*/
			hrdev->self_blockade = HVR_RPL_BLOCKADE;		/*P1021064*//*P1021238*/
			
			/* すべての管理領域更新完了待ちrcmndをI/O発行用リストに
			 * 移動する
			 */
			list_for_each_entry_safe(rcmnd_cur, rcmnd_end,
				&hrdev->rinfo.rcmnd_self_update_mrmng_list, entry) {
				INIT_LIST_HEAD(&rcmnd_cur->ent_mngcmpl);		/*P1021098*/
				list_add(&rcmnd_cur->ent_mngcmpl, &list_he);		/*P1021098*/
				list_move_tail(&rcmnd_cur->entry, &hrdev->rinfo.rcmnd_in_progress);
			}

			list_for_each_entry_safe(rcmnd_cur, rcmnd_end,
				&hrdev->rinfo.rcmnd_wait_update_mrmng_list, entry) {
				INIT_LIST_HEAD(&rcmnd_cur->ent_mngcmpl);		/*P1021098*/
				list_add(&rcmnd_cur->ent_mngcmpl, &list_he);		/*P1021098*/
				list_move_tail(&rcmnd_cur->entry, &hrdev->rinfo.rcmnd_in_progress);
			}
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);		/*P1021098*/

			list_for_each_entry_safe(rcmnd_cur, rcmnd_end, &list_he, ent_mngcmpl) {	/*P1021098*/
				spin_lock_irqsave(&rcmnd_cur->cmnd_lock, irq_rcmnd);
				/* rcmndのIO結果をIOエラーにする */
				rcmnd_cur->blk_status = BLK_STS_IOERR;
				/* 管理領域更新bitをクリアする */
				rcmnd_cur->p_rmng_upd_status = HVR_RMNG_UPD_NONE;

				if (rcmnd_cur->complete_io[rpl_id_local] == 0) {	/*P1021050*/
					if (rcmnd_cur->complete_io[rpl_id_remote] == 0) {/*P1021050*/
						hvr_try_complete_req(hrdev, rcmnd_cur,	/*P1020824*//*P1021050*/
							(HVR_IODONE_TYPE_RPLMNG |
							HVR_IODONE_TYPE_VOL_LOCAL |
							HVR_IODONE_TYPE_VOL_REMOTE),
							irq_rcmnd);
					} else {
						hvr_try_complete_req(hrdev, rcmnd_cur, 	/*P1020824*//*P1021050*/
							(HVR_IODONE_TYPE_RPLMNG |
							HVR_IODONE_TYPE_VOL_LOCAL), irq_rcmnd);
					}
				} else if (rcmnd_cur->complete_io[rpl_id_remote] == 0){
					hvr_try_complete_req(hrdev, rcmnd_cur, 		/*P1020824*//*P1021050*/
						(HVR_IODONE_TYPE_RPLMNG |
						HVR_IODONE_TYPE_VOL_REMOTE), irq_rcmnd);
				} else {
					/* EBS1,EBS2のどちらも完了している。
					 * このIOはEBS2のIOエラーによりstale化を要求したIOである。
					 * IOエラーとなった時点で「EBS2のIO完(TYPE_VOL_REMOTE)」をすると、
					 * stale化の書き込みが完了するよりも前に、rcmnd解放してしまう場合がある。
					 * ここで「EBS2のIO完(TYPE_VOL_REMOTE)」も合わせて実施する */
					hvr_try_complete_req(hrdev, rcmnd_cur,		/*P1021047*/
						(HVR_IODONE_TYPE_RPLMNG |		/*P1021047*/
						 HVR_IODONE_TYPE_VOL_REMOTE), irq_rcmnd); /*P1021047*/
				}
			}
			spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);		/*P1021098*/

		/* リトライアウトしたrcmnd(管理領域)がdirty領域更新要求 */
		} else if (rcmnd->p_rmng_issue_status ==
			HVR_RMNG_UPD_DIRTY) {
			spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
			/* リトライアウトしたrcmndのseqno以下の
			 * 管理領域更新完了待ちrcmndを
			 * I/Oエラー用リストに移動する
			 */
			list_for_each_entry_safe(rcmnd_mng_upd,
						 rcmnd_mng_upd_end,
						 &hrdev->rinfo.rcmnd_wait_update_mrmng_list,
						 entry) {
				if (((rcmnd_mng_upd->p_rmng_upd_status &
				      HVR_RMNG_UPD_DIRTY) != 0) &&
				    (HVR_SEQNO_LEFT_LARGE(
					rcmnd_mng_upd->dirty_update_seqno,
					rcmnd->dirty_update_seqno) ==
					0)) {
					INIT_LIST_HEAD(&rcmnd_mng_upd->ent_mngcmpl);
					list_add(&rcmnd_mng_upd->ent_mngcmpl, &list_he);
					list_del_init(&rcmnd_mng_upd->entry);		/*P1021054*/

					/* dirty_mng構造体に接続していれば解除 */			  /*P1021212*/
					/* 本排他区間で実施しないと、IO受付処理でdirtyヒットを誤判定し  */  /*P1021212*/
					/* rcmnd_wait_update_mrmng_listに投入され放置(IO無応答)に至る */  /*P1021212*/
					if (list_empty(&rcmnd_mng_upd->dirty_rcmnd_list) == 0) {	/*P1021212*/
						list_del_init(&rcmnd_mng_upd->dirty_rcmnd_list);	/*P1021212*/
					}								/*P1021212*/
				}
			}
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);		/*P1021054*/

			list_for_each_entry_safe(rcmnd_cur, rcmnd_end,
				&list_he, ent_mngcmpl) {
				spin_lock_irqsave(&rcmnd_cur->cmnd_lock, irq_rcmnd);
				/* rcmndのIO結果をIOエラーにする */
				rcmnd_cur->blk_status = BLK_STS_IOERR;
				/* 管理領域更新bitをクリアする */
				rcmnd_cur->p_rmng_upd_status = HVR_RMNG_UPD_NONE;
/*P1021054 begin*/
				/* dirtyの書き込み完了を待機していてまだ仕掛かっていないrcmndを
				 * 強制終了する。他にrcmndを参照している処理は無いため、通常の
				 * hvr_try_complete_req()を使用して参照カウンタ等をチェックしながら
				 * IOを完了させる処理はしない */
				

				/* dirty書き込みの完了を待機しているIOのためにrcmndを
				 * 参照している状況はあり得ない */						
				if (rcmnd_cur->rcmnd_refcount != 0) {
					panic("KALVxxxx-E Internal Error. errinfo=%s,%d",
						"rpl_mng_iocomplete", __LINE__);
				}
				if (rcmnd_cur->p_req_rpl == NULL) {
					panic("KALVxxxx-E Internal Error. errinfo=%s,%d",
						"rpl_mng_iocomplete", __LINE__);
				}

				/* まだIO発行処理に仕掛かっておらずIOシーケンス番号を採番していないため、
				 * IOシーケンス番号を未設定である事を示すフラグを設定してからrcmndを解放する */
				rcmnd_cur->ioseq_no_use = HVR_RCMND_IOSEQ_NO_USE;

				spin_unlock_irqrestore(&rcmnd_cur->cmnd_lock, irq_rcmnd);

				blk_mq_end_request(rcmnd_cur->p_req_rpl, BLK_STS_IOERR);

/*P1021173 begin*/
				/* 擬似デバイスのIO完了をBlock層に報告済みのため
				 * 処理中のIOの数をデクリメントする */
				spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
				hvr_dec_p_inprogress_io(hrdev);
				hvr_write_lba_list_del(hrdev, rcmnd_cur);	/*P1021386*//*P1021405*//*P1021533*/
				spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
/*P1021173 end*/
				/* rcmndを解放する
				 * dirty書き込みの完了を待機しているrcmndを
				 * 他に参照している処理は無いため直接解放処理を起動しても問題無い */
				queue_work(base->workqueue, &rcmnd_cur->rcmnd_free_work);
/*P1021054 end*/
			}
			spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);		/*P1021054*/
		}
/*P1020951 end*/
		hvr_try_free_rplmng_rcmnd(rcmnd);   /*P1020929*/
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
	}
}
/*P1021245 end*/

/*# *******************************************************************
ローカルボリュームの管理領域IOの完了処理を行う関数

返り値


ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock, rpl_cmnd->cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 rpl_cmnd->cmnd_lockを取った状態で呼び出すこと。
 本関数はcmnd_lockを外してからリターンする。

**********************************************************************/
enum rq_end_io_ret hvr_local_rpl_mng_iocomplete(
	struct request *req,
	blk_status_t blk_status,
	struct hvr_rpl_cmnd *rcmnd)
{
	unsigned long irq_rdev;
	unsigned long irq_rcmnd;
	struct hvr_rpl_device	*hrdev;
	struct hvr_rpl_cmnd *rcmnd_mng_upd;	/* 管理領域更新完了待ちのrcmnd */
	struct hvr_rpl_cmnd *rcmnd_mng_upd_end;
	struct list_head	list_he;	/*「発行中の管理領域更新完了待ち
						 * rcmndリスト②」から取り出した
						 * 全てのrcmndを一時保存するリスト */
/*P1021245 delete*/
	int rpl_id_local;
	int rpl_id_remote;
	int rc;
	struct hvr_base *base;		/* base構造体 */
	struct hvr_dsm_rdev	*dsm_rdev;	/*P1010676*/
/*P1021040 begin*/
	unsigned long unit_size;	/* 差分ビットマップ1bitで管理する
					 * ユーザデータ領域のbyte数
					 */
	int start_bit_off;		/* 開始LBAのビット */
	int end_bit_off;		/* 終了LBAのビット */
/*P1021040 end*/

	
	base = hvr_get_hvr_base();

	INIT_LIST_HEAD(&list_he);

	hrdev = rcmnd->hrdev;

	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	rpl_id_local = hvr_get_hvdev_rpl_id(hrdev, HVR_VOL_TYPE_LOCAL);
	rpl_id_remote = (rpl_id_local + 1) % 2;
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);

	//領域更新に成功した場合
	if (blk_status == BLK_STS_OK) {
		spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
/*P1020786 begin */
		/* 完了したrcmnd(管理領域)がstale化要求なら */
		if (rcmnd->p_rmng_issue_status ==
			HVR_RMNG_UPD_RPL_DEV_STATUS) {
			/* 差分bitmap更新が残っていたら			P1021040
			 * もう一度自分で管理領域更新するリストに戻す 	P1021040
			 * それ以外はIO発行用リストに移動する 		P1021040*/
			list_for_each_entry_safe(rcmnd_mng_upd,
						 rcmnd_mng_upd_end,
						 &hrdev->rinfo.rcmnd_wait_update_mrmng_list,
						 entry) {
				INIT_LIST_HEAD(&rcmnd_mng_upd->ent_mngcmpl);
/*P1021040 begin*/
				/* stale化要求設定時にdirtyがあった場合は
				 * 差分に変換しているのでdirtyが残っていることは
				 * ありえない */
				if ((rcmnd_mng_upd->p_rmng_upd_status &
					HVR_RMNG_UPD_DIRTY) != 0) {
					panic("KALVxxxx-E Internal Error. errinfo=%s,%d",
						"hvr_local_rpl_mng_iocomplete", __LINE__);
				}
				
				/* 差分bitmap更新,dirtyクリアが残っていたら
				 * stale化要求ビットはクリアして
				 * 自分で更新リストへ移動 */
				if ((rcmnd_mng_upd->p_rmng_upd_status &
					HVR_RMNG_UPD_RPL_DEV_STATUS) != 0 &&
				    ((rcmnd_mng_upd->p_rmng_upd_status &
					HVR_RMNG_UPD_DIFF_BITMAP) != 0 ||
				     (rcmnd_mng_upd->p_rmng_upd_status &
					HVR_RMNG_UPD_DIRTY_CLEAR) != 0)) {
					rcmnd_mng_upd->p_rmng_upd_status
						&= ~HVR_RMNG_UPD_RPL_DEV_STATUS;
					list_move(&rcmnd_mng_upd->entry,
					  &hrdev->rinfo.rcmnd_self_update_mrmng_list);
				} else {
/*P1021040 end*/
					list_add(&rcmnd_mng_upd->ent_mngcmpl, &list_he);
					list_move(&rcmnd_mng_upd->entry,
					  &hrdev->rinfo.rcmnd_in_progress);
				}					/*P1021040*/
			}
		/* 完了したrcmnd(管理領域)がdirty領域更新要求なら */
		} else if (rcmnd->p_rmng_issue_status ==
			HVR_RMNG_UPD_DIRTY) {
			/* 更新した管理領域の内容を
			 * 「管理領域②(ディスク上のコピー)」に反映する。
			 */
			memcpy(&hrdev->rinfo.dirty_areas->dirty_on_vol,
				&hrdev->rinfo.dirty_areas->current_dirty_iobuf,	/*P1020824*/
				sizeof(struct hvr_dirty_record_area));

			/* 完了したrcmndのseqno以下の管理領域更新完了待ちrcmndを
			 * I/O発行用リストに移動する
			 */
			list_for_each_entry_safe(rcmnd_mng_upd,
						 rcmnd_mng_upd_end,
						 &hrdev->rinfo.rcmnd_wait_update_mrmng_list,
						 entry) {
				if (((rcmnd_mng_upd->p_rmng_upd_status &	/*P1020817*/
				      HVR_RMNG_UPD_DIRTY) != 0) &&	/*P1020817*/
				    (HVR_SEQNO_LEFT_LARGE(	/*P1020817*/
					rcmnd_mng_upd->dirty_update_seqno,
					rcmnd->dirty_update_seqno) ==
					0)) {			/*P1020817*/
					INIT_LIST_HEAD(&rcmnd_mng_upd->ent_mngcmpl);
					list_add(&rcmnd_mng_upd->ent_mngcmpl, &list_he);
					list_move(&rcmnd_mng_upd->entry,
						  &hrdev->rinfo.rcmnd_in_progress);
				}
			}
/*P1021040 begin*/
		/* 完了したrcmnd(管理領域)が差分bitmap更新要求なら */
		} else if (rcmnd->p_rmng_issue_status ==
/*P1021153 begin*/
/*P1021118 begin*/
			HVR_RMNG_UPD_DIFF_BITMAP) {
/*P1021118 end*/
			/* 残りの更新があった場合 */
			if (rcmnd->update_bitmap_start != 0) {
				queue_work(base->workqueue, &rcmnd->rcmnd_bitmap_upd_split_work);
				spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
				return RQ_END_IO_FREE;
			} else {
				rcmnd->update_bitmap_start = 0;
				rcmnd->update_bitmap_end = 0;
			}
/*P1021153 end*/
			/* 更新した管理領域の内容を
			 * 「管理領域②(ディスク上のコピー)」に反映する。
			 */
			memcpy(&hrdev->rinfo.diff_bm_info->diff_on_vol,
				&hrdev->rinfo.diff_bm_info->diff_iobuf,
				sizeof(struct hvr_diff_bitmap_area));

			/* 管理領域更新完了待ちrcmndのうち、差分bitmap更新要求で
			 * すでに「管理領域②(ディスク上のコピー)」が
			 * onになっているものはI/O発行用リストに移動する
			 */
			list_for_each_entry_safe(rcmnd_mng_upd,
						 rcmnd_mng_upd_end,
						 &hrdev->rinfo.rcmnd_wait_update_mrmng_list,
						 entry) {
				/* dirtyクリアが残っていたら
				 * 差分bitmap更新要求ビットはクリアして
				 * 自分で更新リストへ移動 */
				if ((rcmnd_mng_upd->p_rmng_upd_status &
					HVR_RMNG_UPD_DIFF_BITMAP) != 0 &&
				     (rcmnd_mng_upd->p_rmng_upd_status &
					HVR_RMNG_UPD_DIRTY_CLEAR) != 0) {
					rcmnd_mng_upd->p_rmng_upd_status
						&= ~HVR_RMNG_UPD_DIFF_BITMAP;
					list_move(&rcmnd_mng_upd->entry,
					  &hrdev->rinfo.rcmnd_self_update_mrmng_list);
				} else {
					if ((rcmnd_mng_upd->p_rmng_upd_status &
						HVR_RMNG_UPD_DIFF_BITMAP) != 0) {
						unit_size = 
							hrdev->rinfo.diff_bm_info
								->bit_unit_size;
						start_bit_off = 
							HVR_LBA_CONV_TO_BITMAP_BIT_OFFSET(
								blk_rq_pos(rcmnd_mng_upd->p_req_rpl),
								unit_size);
						end_bit_off = HVR_LBA_CONV_TO_BITMAP_BIT_OFFSET
							((blk_rq_pos(rcmnd_mng_upd->p_req_rpl)
							  + blk_rq_sectors(rcmnd_mng_upd->p_req_rpl)
							  - 1),
							unit_size);
						rc = hvr_check_bit_of_bitmap(
							start_bit_off,
							end_bit_off,
							hrdev->rinfo
							    .diff_bm_info->diff_on_vol
							    .diff_bitmap_area);
						if (rc == 0) {
							INIT_LIST_HEAD(&rcmnd_mng_upd->ent_mngcmpl);
							list_add(&rcmnd_mng_upd->ent_mngcmpl, &list_he);
							list_move(&rcmnd_mng_upd->entry,
								  &hrdev->rinfo.rcmnd_in_progress);
						}
					}
				}
			}
		/* 完了したrcmnd(管理領域)がdirtyクリア要求なら */
		} else if (rcmnd->p_rmng_issue_status ==
			HVR_RMNG_UPD_DIRTY_CLEAR) {
			memcpy(&hrdev->rinfo.dirty_areas->dirty_on_vol,
				&hrdev->rinfo.dirty_areas->current_dirty_iobuf,
				sizeof(struct hvr_dirty_record_area));
			memcpy(&hrdev->rinfo.dirty_areas->next_dirty_iobuf,
				&hrdev->rinfo.dirty_areas->current_dirty_iobuf,
				sizeof(struct hvr_dirty_record_area));

			/* dirtyクリア要求のもととなった要求を
			 * I/O発行用リストに移動する
			 */
			list_for_each_entry_safe(rcmnd_mng_upd,
						 rcmnd_mng_upd_end,
						 &hrdev->rinfo.rcmnd_wait_update_mrmng_list,
						 entry) {
				if (((rcmnd_mng_upd->p_rmng_upd_status &
				      HVR_RMNG_UPD_DIRTY_CLEAR) != 0)) {
					INIT_LIST_HEAD(&rcmnd_mng_upd->ent_mngcmpl);
					list_add(&rcmnd_mng_upd->ent_mngcmpl, &list_he);
					list_move(&rcmnd_mng_upd->entry,
						  &hrdev->rinfo.rcmnd_in_progress);
				}
			}
/*P1021040 end*/
		}
/*P1020786 end */
		hvr_try_free_rplmng_rcmnd(rcmnd);		    /*P1020929*/
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);

		/* 発行中の管理領域更新完了待ちrcmnd
		 * (ユーザIOのrcmnd,rcmnd_mng_upd)を処理する
		 */
		list_for_each_entry_safe(rcmnd_mng_upd,
					 rcmnd_mng_upd_end,
					 &list_he,
					 ent_mngcmpl) {
			spin_lock_irqsave(&rcmnd_mng_upd->cmnd_lock, irq_rcmnd);
			if ((rcmnd_mng_upd->p_rmng_upd_status &
			     HVR_RMNG_UPD_ISSUE_IO_AFTER_UPD) != 0) {
				rcmnd_mng_upd->p_rmng_upd_status = HVR_RMNG_UPD_NONE;
				/* 管理領域IOを完了状態にする */
/*P1020820 begin */
				/* EBS1の書き込み(ユーザデータIO)が必要なことを記録する P1021022
				 * hvr_try_complete_reqより前でないと	P1020824
				 * hvr_try_complete_req内で管理領域書き込み分の	P1020824
				 * カウンタが落ちてIOを不当に終了してしまう */
				rcmnd_mng_upd->p_req_refcount |= HVR_RCMND_REQ_RCNT_ST_EBS1_IO;
				rcmnd_mng_upd->rcmnd_refcount++;
/*P1021022 delete*/
/*P1020820 end */
				hvr_try_complete_req(hrdev, rcmnd_mng_upd,	/*P1020824*/
					HVR_IODONE_TYPE_RPLMNG, irq_rcmnd);
				/* EBS1,EBS2へのIO発行処理*/
				queue_work(base->workqueue, &rcmnd_mng_upd->p_local_write_work);
			} else if ((rcmnd_mng_upd->p_rmng_upd_status &
				    HVR_RMNG_UPD_CMP_IO_AFTER_UPD) != 0) {
				rcmnd_mng_upd->p_rmng_upd_status = HVR_RMNG_UPD_NONE;

/*P1010450 begin*/
				if (rcmnd_mng_upd->complete_io[rpl_id_local] == 0) {
					if (rcmnd_mng_upd->complete_io[rpl_id_remote] == 0) {
						hvr_try_complete_req(hrdev, rcmnd_mng_upd,	/*P1020824*/
							(HVR_IODONE_TYPE_RPLMNG |
							HVR_IODONE_TYPE_VOL_LOCAL |
							HVR_IODONE_TYPE_VOL_REMOTE),
							irq_rcmnd);
					} else {
						hvr_try_complete_req(hrdev, rcmnd_mng_upd, 	/*P1020824*/
							(HVR_IODONE_TYPE_RPLMNG |
							HVR_IODONE_TYPE_VOL_LOCAL), irq_rcmnd);
					}
				} else if (rcmnd_mng_upd->complete_io[rpl_id_remote] == 0){
					hvr_try_complete_req(hrdev, rcmnd_mng_upd, 	/*P1020824*/
						(HVR_IODONE_TYPE_RPLMNG |
						HVR_IODONE_TYPE_VOL_REMOTE), irq_rcmnd);
				} else {
					/* EBS1,EBS2のどちらも完了している。
					 * このIOはEBS2のIOエラーによりstale化を要求したIOである。
					 * IOエラーとなった時点で「EBS2のIO完(TYPE_VOL_REMOTE)」をすると、
					 * stale化の書き込みが完了するよりも前に、rcmnd解放してしまう場合がある。
					 * ここで「EBS2のIO完(TYPE_VOL_REMOTE)」も合わせて実施する */
					hvr_try_complete_req(hrdev, rcmnd_mng_upd,	/*P1021047*/
						(HVR_IODONE_TYPE_RPLMNG |		/*P1021047*/
						 HVR_IODONE_TYPE_VOL_REMOTE), irq_rcmnd); /*P1021047*/
				}
/*P1010450 end*/
			}
			else {
				spin_unlock_irqrestore(&rcmnd_mng_upd->cmnd_lock, irq_rcmnd);
			}
		}
		queue_work(base->workqueue, &hrdev->p_update_rplmng_work);
	} else {
		/* 管理領域更新に失敗 */
		/* 管理領域更新のIOのリトライ要否を判定する */
		rc = hvr_decide_retry_type_local(hrdev, rcmnd, rpl_id_local);	/*P1020951*/
		if (rc == HVR_IO_DO_RETRY) {
			/* リトライの場合 */
			spin_lock(&rcmnd->cmnd_lock);				/*P1021245*/
			/* 「管理領域更新done済みフラグ」をクリア */
			hrdev->rinfo.mrmng_update_done = 0;

			/* requestの再投入が確定したので確保済み数を上げる */	/*P1021245*/
			hrdev->p_localreq_allocated++;				/*P1021245*/
/*P1020951 begin*/
			/* リトライ回数を増加させる */
			rcmnd->rcount[rpl_id_local].retry_io_count++;

			/* 再送時のタイマーを再設定する */
/*P1021014 delete*/
			hvr_mod_timer(HVR_TM_P_LOCAL_IO, rcmnd);		/*P1021014*//*P1021025*/

			spin_unlock(&rcmnd->cmnd_lock);				/*P1021245*/
			/* ローカルボリュームへ再度IOを発行する */
			hvr_queue_retry_io_local(rcmnd);
/*P1020951 end*/

			/* requestを再利用するため、__blk_mq_end_request()の延長で
			 * requestが解放されないようにRQ_END_IO_NONEを指定する */
			return RQ_END_IO_NONE;			    /*P1020933*/
/*P1021245 begin*/
		} else if (rc == HVR_IO_DO_RETRY_REALLOC_REQ) {
			/* このパスに入る場合発行先NVMeボリュームに対し
			 * sysfsインタフェースでNVMe Controller Resetを発行中である。
			 * このsysfsはrequestを全て解放する(q_usage_counterが0になる)まで
			 * 完了しないため、まずrequestを解放し、sysfsが完了するのを待ってから
			 * リトライする */
			/* リトライの場合 */
			spin_lock(&rcmnd->cmnd_lock);
			/* 「管理領域更新done済みフラグ」をクリア */
			hrdev->rinfo.mrmng_update_done = 0;

			rcmnd->retry_fn = hvr_retry_io_local_mngio_realloc_req;	/*P1021245*/

			/* リトライ回数を増加させる */
			rcmnd->rcount[rpl_id_local].retry_io_count++;

			/* 再送時のタイマーを再設定する */
			hvr_mod_timer(HVR_TM_P_LOCAL_IO, rcmnd);		/*P1021025*/

			spin_unlock(&rcmnd->cmnd_lock);
			/* ローカルボリュームへ再度IOを発行する */
			hvr_queue_retry_io_local(rcmnd);

			return RQ_END_IO_FREE;
		} else if (rc == HVR_IO_RETRYOUT) {
			/* 初回のrequestを発行せずにIOエラーにする場合は
			 * リトライアウト時と同じ処理を行うため、
			 * リトライアウト処理はhvr_retryout_local_rpl_mng_reqで行う */
			hvr_retryout_local_rpl_mng_req(hrdev, rcmnd);
/*P1021245 end*/
		}
	}
	return RQ_END_IO_FREE;
}


/*# *******************************************************************
ioctlからの管理領域I/Oルーチン

返り値
 0: 成功
 -errno: 失敗

ロック
 必須条件: 	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
**********************************************************************/
int hvr_ioctl_rpl_mng_io(
	struct hvr_vol_device *hvdev,	/* i : 対象のhvr_vol_device構造体 */
	unsigned long long	lba,	/* i : LBA */
	char		*buffer,	/* io: データ転送のためのI/Oバッファ */
	unsigned int	buffer_size,	/* i : バッファ長 */
	enum dma_data_direction	direct,	/* i : DMA_FROM_DEVICE(read) */ 
					/*     DMA_TO_DEVICE(write) */
	int	type)			/* i : 呼び出し元のオペレーション */
{
/*P1021070 begin*/
	return hvr_ioctl_rpl_mng_io_timeout(
		hvdev,
		lba,
		buffer,
		buffer_size,
		direct,
		type,
		0);
}

/*# *******************************************************************
ioctlからの管理領域I/Oルーチン(タイムアウト指定あり)

返り値
 0: 成功
 -errno: 失敗

ロック
 必須条件: 	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 タイムアウト指定は、HVR_VOL_TYPE_LOCAL(NVMeへのIO)の場合しか有効にならない。
 timeout=0の場合、OSデフォルトのNVMeのIOタイムアウトに従う
**********************************************************************/
int hvr_ioctl_rpl_mng_io_timeout(
	struct hvr_vol_device *hvdev,	/* i : 対象のhvr_vol_device構造体 */
	unsigned long long	lba,	/* i : LBA */
	char		*buffer,	/* io: データ転送のためのI/Oバッファ */
	unsigned int	buffer_size,	/* i : バッファ長 */
	enum dma_data_direction	direct,	/* i : DMA_FROM_DEVICE(read) */ 
					/*     DMA_TO_DEVICE(write) */
	int	type,			/* i : 呼び出し元のオペレーション */
	unsigned long timeout)		/* i : タイムアウト時間(ms) */
{
/*P1021070 end*/
	int rc;
	struct hvr_rpl_mng_transport	mng_transport;
	struct hvr_connection		*conn;
	struct hvr_base			*base;
	unsigned long			irq;
	
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;
	
	char *payload;		/* パケットのペイロード部 */
	int payload_size;	/* ペイロードの大きさ */

/*P1021194 begin*/
	struct hvr_t_ioctl_rpl_mng_io_timeout_err	trc_data1;
/*P1021471 begin */
	/* hvdevのNULLチェック
	 * 東京1AZの変更(EBS障害対応)により、hvdevにNULLが設定される
	 * ケースが追加された。また、Ready(S)状態ではペア側のhvdevが
	 * NULLとなるため、東京1AZ時点でReady(S)状態で呼び出される
	 * ケースはないが、もしREMOTE指定された場合もここのNULL
	 * チェックでガードする。
	 */
	if (hvdev == NULL) {
		trc_data1.label = 5;				/*P1021510*/
		trc_data1.rc = -EINVAL;				/*P1021510*/
		hvr_global_trc(HVR_TRC_MAIN, 
		    HVR_T_IOCTL_RPL_MNG_IO_TIMEOUT_ERR,
		    &trc_data1, sizeof(trc_data1));
		return -EINVAL;
	}
/*P1021471 end */

	trc_data1.hvdev = hvdev;
	trc_data1.hvdev_type = hvdev->type;
/*P1021194 end*/

	/* TODO: 対象のhvdevにIO発行できるかチェックする */
		
	/* IO対象のEBSがlocalかremoteか判定する */
	if (hvdev->type == HVR_VOL_TYPE_LOCAL) {
		/* 管理領域IO用のrequestを作成して発行する。*/
		rc = hvr_rpl_mng_make_and_send_request_timeout(	/*P1021070*/
			hvdev,
			lba,
			buffer,
			buffer_size,
			direct,					/*P1021070*/
			timeout);				/*P1021070*/
		if (rc != 0) {
/*P1021194 begin*/
			trc_data1.label = 10;
			trc_data1.rc = rc;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_RPL_MNG_IO_TIMEOUT_ERR,
				&trc_data1, sizeof(trc_data1));
/*P1021194 end*/
			return rc;
		}
	} else {
		/*DBG 2EBSローカルでのデバッグ用*/
//		rc = hvr_rpl_mng_make_and_send_request(
//			hvdev,
//			lba,
//			buffer,
//			buffer_size,
//			direct);
		/*DBG*/
		
		/* 発行先のconnectionを求める */
		base = hvr_get_hvr_base();
		spin_lock_irqsave(&base->base_lock, irq);
		conn = hvr_get_connection_by_hvdev(hvdev);
		
		if (conn == NULL) {
			spin_unlock_irqrestore(&base->base_lock, irq);
/*P1021194 begin*/
			trc_data1.label = 20;
			trc_data1.rc = -ENOENT;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_RPL_MNG_IO_TIMEOUT_ERR,
				&trc_data1, sizeof(trc_data1));
/*P1021194 end*/
			return rc;
		}

		spin_unlock_irqrestore(&base->base_lock, irq);


		strncpy(mng_transport.alias,
			hvdev->alias,
			sizeof(mng_transport.alias));
		
		mng_transport.lba = lba;
/*P1021148 delete*/
		mng_transport.buffer_size = buffer_size;
		
		payload_size = sizeof(struct hvr_rpl_mng_transport);
		payload = (char *)&mng_transport;
		
		mng_transport.type = type;

		if (direct == DMA_FROM_DEVICE) {
			ope_type = hvr_build_ope_type(HVR_PKT_TYP_RPLMNG_IO, HVR_PKT_STYPE_READ, HVR_PKT_SSTYPE_NONE, HVR_PKT_TYPE_REQ);
		} else {
/*P1021148 begin*/
			memcpy((char *)&mng_transport.buffer, buffer,
				buffer_size);				/*P1010501*/
/*P1021148 end*/
			ope_type = hvr_build_ope_type(HVR_PKT_TYP_RPLMNG_IO, HVR_PKT_STYPE_WRITE, HVR_PKT_SSTYPE_NONE, HVR_PKT_TYPE_REQ);
		}

		ope_mng = hvr_tcp_create_sendmng(conn, ope_type, payload, payload_size, hvr_tcp_send_operation_wait_callback);
		if (IS_ERR(ope_mng)) {
/*P1021194 begin*/
			trc_data1.label = 30;
			trc_data1.rc = PTR_ERR(ope_mng);
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_RPL_MNG_IO_TIMEOUT_ERR,
				&trc_data1, sizeof(trc_data1));
/*P1021194 end*/
			return -ENOMEM;
		}
		/*P1010612 delete */
		rc = hvr_tcp_send_operation_wait(ope_mng);

/*P1021081 begin*/
		if (rc != 0) {
/*P1021194 begin*/
			trc_data1.label = 40;
			trc_data1.rc = rc;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_RPL_MNG_IO_TIMEOUT_ERR,
				&trc_data1, sizeof(trc_data1));
/*P1021194 end*/
			return rc;
		} else if (ope_mng->result != 0) {
/*P1021081 end*/
/*P1021194 begin*/
			trc_data1.label = 50;
			trc_data1.rc = ope_mng->result;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_RPL_MNG_IO_TIMEOUT_ERR,
				&trc_data1, sizeof(trc_data1));
/*P1021194 end*/
			return ope_mng->result;
		}

		/* 読み込んだ管理領域をコピーする */
		if (direct == DMA_FROM_DEVICE) {
			if (ope_mng->resp_packet_body != NULL) {
				memcpy(buffer, 
				       (char *)ope_mng->resp_packet_body + HVR_TCP_PKT_HDR_SZ,
				       buffer_size);
				
			}
		}
		hvr_tcp_destroy_sendmng(ope_mng);
	}
	
	return 0;
	
}

/*# ********************************************************************
管理領域更新で発行したI/Oの完了処理。

返り値
 なし

ロック
 必須条件:	
 確保解放:	
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
enum rq_end_io_ret hvr_end_rplmng_io(
	struct request *req,
	blk_status_t blk_status)
{
	struct hvr_rpl_cmnd 	*rpl_cmnd;
	int			direction;
	char			*dst;
	
	rpl_cmnd = req->end_io_data;
	
	if (blk_status != BLK_STS_OK) {
		goto err;
	}
	
	/* readの場合は読み出した管理領域の情報をrplmngにコピーする*/
//	direction = rq_data_dir(req);
//	if (direction == 0) {
//		dst = kmap_atomic(rpl_cmnd->page_buffer);
//		memcpy(rpl_cmnd->rplmng, dst, rpl_cmnd->buffer_len);
//		memcpy(rpl_cmnd->rplmng, rcmnd->buffer★, rpl_cmnd->buffer_len);
//		kunmap_atomic(dst);
//	}
	
	rpl_cmnd->complete_io[rpl_cmnd->hvdev->rpl_id] = 1;
	
	
err:
	rpl_cmnd->blk_status = blk_status;			/*P1021063*/
	
	/* waitしている同期I/Oをwakeupする */
	complete(&rpl_cmnd->mng_done_wait);
	
	return RQ_END_IO_FREE;
}

/*P1010123 begin*/
/*# ********************************************************************
管理領域のI/O用のrequestを作成する。(タイムアウト指定なし)	 P1021069

返り値
 0:	成功
 -errno: 失敗

ロック
 必須条件:	
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項


***********************************************************************/
int hvr_rpl_mng_make_and_send_request(
	struct hvr_vol_device *hvdev,	/* i : 対象のhvr_vol_device構造体 */
	unsigned long long	lba,	/* i : LBA */
	char		*buffer,	/* io: データ転送のためのI/Oバッファ */
	unsigned int	buffer_size,	/* i : バッファ長 */
	enum dma_data_direction	direct)	/* i : DMA_FROM_DEVICE(read)/ 
					 *     DMA_TO_DEVICE(write)
					 */
{
/*P1021069 begin*/
	return hvr_rpl_mng_make_and_send_request_timeout(
		hvdev, lba, buffer, buffer_size, direct, 0);
}

/*# ********************************************************************
管理領域のI/O用のrequestを作成する。

返り値
 0:	成功
 -errno: 失敗

ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 timeout=0の場合はNVMe(OS)デフォルトのIOタイムアウト値に従う

***********************************************************************/
int hvr_rpl_mng_make_and_send_request_timeout(
	struct hvr_vol_device *hvdev,	/* i : 対象のhvr_vol_device構造体 */
	unsigned long long	lba,	/* i : LBA */
	char		*buffer,	/* io: データ転送のためのI/Oバッファ */
	unsigned int	buffer_size,	/* i : バッファ長 */
	enum dma_data_direction	direct,	/* i : DMA_FROM_DEVICE(read)/ 
					 *     DMA_TO_DEVICE(write)
					 */
	unsigned long timeout)		/* i : タイムアウト時間(ms) */
{
/*P1021069 end*/
	int ret;
	struct request *req;
	
	struct request_queue *rq;
	struct page		*page_buffer;
	char			*dst;
	struct bio		*bio;
	struct bio_vec		bvec;
	struct bvec_iter	iter;
	struct hvr_rpl_cmnd 	*rpl_cmnd;
	unsigned int		current_offset;
	char			*current_buffer;	/*P1020808*/
	unsigned int		remain_size;		/*P1020808*/
	unsigned int		len_to_add;		/*P1020808*/
	struct timer_list	*timer;			/*P1021069*/
	int			buf_type;		/*P1021071*/
	int			nr_pages;		/*P1021071*/
	unsigned long		remaning;		/*P1021305*/
	
	blk_opf_t	flags;
	blk_opf_t	bi_opf;


	unsigned long irq;				/*P1021245*/

	rq = hvdev->rq;	

/*P1021575 begin */
	/* hvdev->rqの妥当性チェック */
	if (rq == NULL) {
		pr_err("hvrdl: Invalid state detected. Cannot access management area. alias=%s\n",
		    hvdev->alias);
		return -EINVAL;
	}

	/* REMOTEタイプのボリュームに対してローカルI/O操作を実行してはいけない */
	if (hvdev->type == HVR_VOL_TYPE_REMOTE) {
		pr_err("hvrdl: Invalid state detected. Cannot access management area. alias=%s, type=%d\n",
		    hvdev->alias, hvdev->type);
		return -ENODEV;
	}
/*P1021575 end */

/*P1021069 begin*/
	if (timeout == 0) {
		if (direct == DMA_TO_DEVICE) {
			flags = REQ_OP_DRV_OUT;
			bi_opf = REQ_OP_WRITE;
		} else {
			flags = REQ_OP_DRV_IN;
			bi_opf = REQ_OP_READ;
		}
	} else {
		if (direct == DMA_TO_DEVICE) {
			flags = REQ_OP_WRITE | HVR_REQ_FAILFAST;
		} else {
			flags = REQ_OP_READ | HVR_REQ_FAILFAST;
		}
	}
/*P1021069 end*/

/*P1021245 begin*/
	if (hvdev->hrdev != NULL) {
		spin_lock(&hvdev->hrdev->hrdev_lock);
		if (hvdev->hrdev->in_force_reset != 0) {
			spin_unlock(&hvdev->hrdev->hrdev_lock);
			/* リセット中のため新規のrequestの取得不可
			 * リセット完了まで待機する */
/*P1021305 begin*/
			remaning = hvr_wait_for_completion_nvme_reset_timeout(
						&hvdev->hndev->reset_comp_wait,
						hvdev->hndev,
						HVR_NVME_RESET_WAIT_TO_HZ);
			/* リセット完了待ちがタイムアウトした場合はIO発行不可 */
			if (remaning == 0) {
				return -EINVAL;
			}
/*P1021305 end*/
			spin_lock(&hvdev->hrdev->hrdev_lock);
		}
		hvdev->hrdev->p_localreq_allocated++;
		spin_unlock(&hvdev->hrdev->hrdev_lock);

		/* requestを確保する */
		req = hvr_alloc_request_and_check_status(
				rq,
				flags,
				0,
				hvdev->hrdev,
				0);
	} else {
		/* requestを確保する */
		req = blk_mq_alloc_request(
				rq,
				flags,
				0);
	}
/*P1021245 end*/
	if(IS_ERR(req)) {
		pr_err("hvrdl: hvr_ioctl_rpl_mng_io alloc error\n");
		return -ENOMEM;;
	}
	
	/* requset構造体に情報設定 */
	if (timeout == 0) {					/*P1021069*/
		req->cmd_flags = bi_opf;			/*P1021069*/
	}							/*P1021069*/
	req->__sector = lba;
        req->__data_len = buffer_size;

	/* バッファ先頭アドレスはPAGE_SIZE(4KB)アライメント	 *P1021192*
	 * なので1セグメント追加する必要はないが、安全性の	 *P1021192*
	 * ために固定的に+1しておく				 *P1021192*
	 */
	nr_pages = ((buffer_size + PAGE_SIZE - 1) / PAGE_SIZE) + 1;	/*P1021071*//*P1021192*/

	/* bio構造体作成 */
	bio = bio_alloc(hvdev->bdev,
			nr_pages,				/*P1021071*/
			bi_opf,
			GFP_KERNEL);
	if(!bio){
		pr_err("hvr_rpl_mng_make_and_send_request: bio_alloc err\n");
		hvr_mq_free_request(req);
		if (hvdev->hrdev != NULL) {			/*P1021245*/
			hvr_dec_p_localreq_allocated(hvdev->hrdev);	/*P1021245*/
		}						/*P1021245*/
		return -ENOMEM;
	}

	hvr_bio_set_dev(bio, hvdev->bdev);
	bio->bi_opf = bi_opf;
	bio->bi_iter.bi_sector = lba;
	bio->bi_end_io = hvr_end_clone_bio;			    /*P0000019*/

	/* 確保した領域がkmalloc or vmallocで確保したかチェック */
	buf_type = is_vmalloc_addr(buffer);			/*P1021071*/

/*P1020808 beign*/
	/* bioのpageに設定 */
	current_buffer = buffer;
	current_offset = offset_in_page(current_buffer);
	remain_size = buffer_size;
	while (remain_size > 0) {
		/* bufferをpageに変換 */
/*P1021071 begin*/
		if (buf_type == 0) {
			/* kmallocで確保したメモリ領域 */
			page_buffer = virt_to_page(current_buffer);
		} else {
			/* vmallocで確保したメモリ領域 */
			page_buffer = vmalloc_to_page(current_buffer);
		}
/*P1021071 end*/
		len_to_add = PAGE_SIZE - current_offset;
		if (len_to_add > remain_size) {
			len_to_add = remain_size;
		}
		
		ret = bio_add_page(bio, page_buffer, len_to_add, current_offset);
	
		if (ret != len_to_add) {			/*P1021071*/
			pr_err("hvr_rpl_mng_make_and_send_request: bio_add_page err\n");
			bio_put(bio);
			hvr_mq_free_request(req);
			if (hvdev->hrdev != NULL) {			/*P1021245*/
				hvr_dec_p_localreq_allocated(hvdev->hrdev);	/*P1021245*/
			}						/*P1021245*/
			return -ENOMEM;
		}
		
		current_buffer = current_buffer + ret;
		remain_size = remain_size - ret;
		
		current_offset = current_offset + ret;

		/* ページを使い切ったらoffsetをリセット */
		if (current_offset >= PAGE_SIZE) {
			current_offset = current_offset - PAGE_SIZE;
		}
	}
/*P1020808 end*/
	
	/* requsetにbioを追加 */
	ret = blk_rq_append_bio(req, bio);
	
	switch (ret) {
	case BLK_STS_OK:
		break;
	default:
		pr_err("hvr_rpl_mng_make_and_send_request:hvr_execute_rq_nowait err rc = %x\n", ret);
		bio_put(bio);
		hvr_mq_free_request(req);
		if (hvdev->hrdev != NULL) {			/*P1021245*/
			hvr_dec_p_localreq_allocated(hvdev->hrdev);	/*P1021245*/
		}						/*P1021245*/
		return -EIO;
	}
	

	/* 管理領域更新用のhvr_rpl_cmnd確保 */
	rpl_cmnd = (struct hvr_rpl_cmnd *)kzalloc(sizeof(struct hvr_rpl_cmnd), GFP_KERNEL);
	if (rpl_cmnd == NULL) {
		pr_err("hvr_rpl_mng_make_and_send_request: kzalloc err\n");
		bio_put(bio);
		hvr_mq_free_request(req);
		if (hvdev->hrdev != NULL) {			/*P1021245*/
			hvr_dec_p_localreq_allocated(hvdev->hrdev);	/*P1021245*/
		}						/*P1021245*/
		return -ENOMEM;
	}
	
	hvdev->rpl_mng_rplcmnd = rpl_cmnd;
	
	/* IO完了時に使う情報を設定する */
	rpl_cmnd->hrdev = hvdev->hrdev;
	rpl_cmnd->hvdev = hvdev;
	rpl_cmnd->issue_io[hvdev->rpl_id] = 1;
	/* 初回のIO発行時刻を保存する */
	rpl_cmnd->rcount[hvdev->rpl_id].first_io_issue_time = jiffies;

	req->end_io = hvr_end_rplmng_io;
	req->end_io_data = rpl_cmnd;
	
	/* 完了待ち初期化 */
	INIT_LIST_HEAD(&rpl_cmnd->mng_done_wait_list);
	init_completion(&rpl_cmnd->mng_done_wait);

/*P1021069 begin*/
	if (timeout != 0) {
		/* Block層が監視するIOタイムアウトを無効化することで、
		 * NVMeドライバでIOタイムアウトを制御させないようにする
		 */
		req->timeout = HVR_BLK_NO_TIMEOUT_VALUE;

		/* IOリセットに必要な情報を保存する */
		rpl_cmnd->req_local = req;

		/* タイマー設定。p_tm_local_io_timerを流用する */
		timer = &rpl_cmnd->p_tm_local_io_timer;
		timer_setup(timer, hvr_rpl_mng_io_timeout, 0);
		timer->expires = jiffies + HVR_MSEC_TO_HZ(timeout);
		mod_timer(timer, timer->expires);
		
	}
/*P1021069 end*/

	ret = hvr_insert_cloned_request(req);
	//hvr_execute_rq_nowait(req, false);
	
	switch (ret) {
	case BLK_STS_OK:
		break;
	default:
		pr_err("hvr_rpl_mng_make_and_send_request:hvr_execute_rq_nowait err rc = %x\n", ret);
		/* TODO: rpl_cmnd解放*/
		__rq_for_each_bio(bio, req) {
			bio_for_each_segment(bvec, bio, iter) {
				page_buffer = bvec.bv_page;
			}
			bio_put(bio);
		}
		hvr_mq_free_request(req);
		kfree(rpl_cmnd);
		if (hvdev->hrdev != NULL) {			/*P1021245*/
			hvr_dec_p_localreq_allocated(hvdev->hrdev);	/*P1021245*/
		}						/*P1021245*/
		return -EIO;
	}

	if (hvdev->hrdev != NULL) {				/*P1021245*/
		hvr_dec_p_localreq_allocated(hvdev->hrdev);	/*P1021245*/
	}							/*P1021245*/

	hvr_wait_for_completion(&rpl_cmnd->mng_done_wait);

/*P1021069 begin*/
	if (timeout != 0) {
		del_timer_sync(timer);
	}
/*P1021069 end*/

	ret = rpl_cmnd->blk_status;				/*P1021063*/

	/* IO完了したので、rpl_cmndは解放する */
	/* 解放★*/
	kfree(rpl_cmnd);
	
	return ret;						/*P1021063*/
}
/*P1010123 end*/


/*# ********************************************************************
EBSの管理領域の状態情報ブロックを更新するI/Oを作成し、投入する。

返り値
 0:	成功
 -errno: 失敗

ロック
 必須条件:	
 確保解放:	
 解放確保:	
 確保のみ:	無し
 解放のみ:	無し

特記事項
 01-02時点では当該関数の使用無し。不良があるため使用する場合は	
 修正が必要。(DSM(仮想共有メモリ)で、
 LOCAL面ではなくGLOBAL面を直接更新かけている箇所あり。)
 また、その他の処理についても動作実績なし。

***********************************************************************/
int hvr_rpl_mng_update_state(
	struct hvr_vol_device *hvdev,	/* i : 対象のhvr_rpl_device構造体 */
	int rpl_id)			/* i : 管理領域を更新するEBSのrpl_id */
{
	struct hvr_rpl_device	*hrdev;
	struct hvr_rplmng	*rplmng;
	
	unsigned long long	io_lba;
	unsigned int		io_length;
	int			i;
	int			rc;
	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	int			dsm_host_id;
	struct hvr_dsm_cluster	*dsm_cluster;

	
	hrdev = hvdev->hrdev;
	rplmng = hvdev->rplmng;
	
	/* rpl_dev_lock(write) */
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];

	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		return -EBUSY;
	}
	dsm_host_id = hvr_get_dsm_host_by_hostname(base->self_host.hostname, hrdev->id);
	if (dsm_host_id == -1) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		return -EFAULT;
	}

	/* I/Oバッファに状態情報ブロックの更新内容を設定する */
	/* 管理テーブルのシーケンス番号を更新する */
	dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rplmng_seqno++;	/*P1020734*/

	/* I/Oバッファに状態情報ブロックの更新内容を設定する */
	memset(&rplmng->state_blk, 0, sizeof(struct hvr_rplmng_state));
	rplmng->state_blk.seqno =
		dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rplmng_seqno; /*P1020734*/
	
	ktime_get_real_ts64(&rplmng->state_blk.update_time);
	rplmng->state_blk.rpl_status = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status;

	for (i = 0; i< HVR_RPL_MAX_DEV; i++) {
		rplmng->state_blk.real_dev_status[i] =
				dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].real_dev_status[i];
	}
	rplmng->state_blk.rpl_id = rpl_id;
	//rplmng->state_blk.ioperm = hrdev.ioperm;
	rplmng->state_blk.nocopy_create_flag =
		hrdev->rinfo.nocopy_create_flag;
	rplmng->state_blk.all_data_unmatch_flag =
		dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].all_data_unmatch_flag; /*P1020734*/

	/* updateする */
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		return (-EFAULT);
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
	
	/* 書き込み位置を求める */
	/* cluster_lock(read) */
	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		return -EBUSY;
	}
	io_lba = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev->dev_id].rplmng_lba
		    + HVR_RPLMNG_TBL_OFFSET;

	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

	
	if (rplmng->state_blk.seqno % HVR_RPLMNG_AREA) {
		/* seqnoが偶数のときはA面、奇数のときはB面 */
		io_lba += HVR_RPLMNG_ONE_BLK_COUNT;
	}

	io_length = HVR_RPLMNG_STATE_BLK_COUNT * HVR_BLKSIZE;
	
	/* IO対象のEBSがlocalかremoteか判定する */
	if (hvdev->type == HVR_VOL_TYPE_LOCAL) {
		rc = hvr_rpl_mng_make_and_send_request(
			hvdev,
			io_lba,
			(unsigned char *)&rplmng->state_blk,
			io_length,
			DMA_TO_DEVICE);
		
	} else {
		/* remote用のIO発行処理を呼び出す */
	}
	
	if (rc != 0) {
		pr_err("hvr_rpl_mng_update_state: err rc=%x\n",rc);
		return rc;
	}
	
	return 0;
}


/*# ********************************************************************
管理領域IO発行共通関数

返り値
 0:	成功
 -errno: 失敗

ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
int hvr_rpl_mng_issue_io(
	struct hvr_rpl_device *hrdev,	/* i : 管理領域を書き込む
					 *     レプリケーション擬似デバイス*/
	struct hvr_rpl_cmnd *rcmnd,
	unsigned long long	lba,	/* i : 書き込み開始位置LBA */
	unsigned int	buf_sz,		/* i : バッファ長 */
	char		*buffer,	/* io: データ転送のためのI/Oバッファ */	/*P1020863*/
	enum dma_data_direction	direct) /* i : DMA転送方向
					 *     DMA_FROM_DEVICE(read)または
					 *     DMA_TO_DEVICE(write)
					 */
{
	struct request_queue	*rq;	/* 管理領域IO発行先vdevの
					 * request queue
					 * (01-01ではローカル側ボリューム固定)
					 */
	struct request		*req;	/* 管理領域IO用のrequest */
	struct hvr_vol_device	*hvdev;	/* 管理領域IO発行先のvdev
					 * (01-01ではローカル側ボリューム固定)
					 */
	blk_opf_t	flags;		/* requestのフラグ */
/*P1021048 delete*/
	unsigned long irq;
/*P1021149 delete*/
/*P1021137 delete*/
	int ret;
	int acc_status;						/*P1021245*/

	struct timer_list	*timer;
	unsigned long		timeout;
	void			*fn;

	unsigned long		remaning;			/*P1021305*/

	struct hvr_t_rpl_mng_issue_io_err trc_data1;

/*P1021040 begin*/
	int		nr_pages;
	int		buf_type;
	struct page	*page_buffer;
	unsigned int	current_offset;
	char		*current_buffer;
	unsigned int	remain_size;
	unsigned int	len_to_add;
/*P1021040 end*/

	ret = 0;
	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	/* 管理領域IO発行先(vdev)のvdevを取得する */
	hvdev = hvr_get_local_hvdev(hrdev);
	if (hvdev == NULL) {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		trc_data1.label = 10;
		trc_data1.hrdev = hrdev;
		trc_data1.hvdev = NULL;
		trc_data1.lba = lba;
		trc_data1.buffer = buffer;			/*P1020863*/
		trc_data1.buffer_size = buf_sz;
		trc_data1.direct = direct;
		trc_data1.rq = NULL;
		trc_data1.req = NULL;
		trc_data1.ret = 0;
		hvr_repl_trc(hrdev, HVR_T_RPL_MNG_ISSUE_IO_ERR,	/*P1021205*/
			     &trc_data1, sizeof(trc_data1));
		return -EINVAL;
	}

/*P1021245 begin*/
	/* 擬似デバイスのアクセス制御状態の取得 */
	if ((hrdev->cgpid >= 0) && (hrdev->cgpid < HVR_HAB_MAXCGPNUM)) {
		acc_status = hrdev->rdev_cfg_value.acc_status;
	} else {
		/* 擬似デバイスが制御グループに属していない場合は
		 * 擬似デバイスに設定されたアクセス制御状態を
		 * 参照するべきではないため、Read,Write可能を設定する */
		acc_status = HVR_ACC_STATUS_RW;
	}
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

	/* IO発行不可の状態となっている場合、IOエラーとする */
	if ((acc_status == HVR_ACC_STATUS_DISABLE) ||
	    (acc_status == HVR_ACC_STATUS_RO && direct == DMA_TO_DEVICE) ) {
		trc_data1.label = 12;
		trc_data1.hrdev = hrdev;
		trc_data1.hvdev = hvdev;
		trc_data1.lba = lba;
		trc_data1.buffer = buffer;
		trc_data1.buffer_size = buf_sz;
		trc_data1.direct = direct;
		trc_data1.rq = NULL;
		trc_data1.req = NULL;
		trc_data1.ret = 0;
		hvr_repl_trc(hvdev->hrdev, HVR_T_RPL_MNG_ISSUE_IO_ERR,
			     &trc_data1, sizeof(trc_data1));
		return -EINVAL;
	}

	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	if (hrdev->in_force_reset != 0) {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		trc_data1.label = 15;
		trc_data1.hrdev = hrdev;
		trc_data1.hvdev = hvdev;
		trc_data1.lba = lba;
		trc_data1.buffer = buffer;
		trc_data1.buffer_size = buf_sz;
		trc_data1.direct = direct;
		trc_data1.rq = NULL;
		trc_data1.req = NULL;
		trc_data1.ret = 0;
		hvr_repl_trc(hvdev->hrdev, HVR_T_CLONE_REQ_AND_TRY_ISSUE_ERR,
			     &trc_data1, sizeof(trc_data1));
		/* リセット中のため新規のrequestの取得不可
		 * リセット完了まで待機する */
/*P1021305 begin*/
		remaning = hvr_wait_for_completion_nvme_reset_timeout(
					&hvdev->hndev->reset_comp_wait,
					hvdev->hndev,
					HVR_NVME_RESET_WAIT_TO_HZ);
		/* リセット完了待ちがタイムアウトした場合はIO発行不可 */
		if (remaning == 0) {
			trc_data1.label = 17;
			hvr_global_trc(HVR_TRC_MAIN, 
			    HVR_T_CLONE_REQ_AND_TRY_ISSUE_ERR,
			    &trc_data1, sizeof(trc_data1));
			return -EINVAL;
		}
/*P1021305 end*/
		spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	}
	hrdev->p_localreq_allocated++;
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
/*P1021245 end*/

	rq = hvdev->rq;

	/* 確保するrequestに設定するフラグを指定する */
	if (direct == DMA_TO_DEVICE) {
		flags = REQ_OP_WRITE | HVR_REQ_FAILFAST;	/*P1021048*/
	} else {
		flags = REQ_OP_READ | HVR_REQ_FAILFAST;		/*P1021048*/
	}

	/* request構造体を確保する */
	req = hvr_alloc_request_and_check_status(		/*P1021245*/
			rq,
			flags,					/*P1021044*//*P1021048*/
			0,					/*P1021245*/
			hrdev,					/*P1021245*/
			1);					/*P1021245*/
	if (IS_ERR(req)) {
		/* requestが確保できなかった場合はトレース出力してリターン */
		trc_data1.label = 20;
		trc_data1.hrdev = hrdev;
		trc_data1.hvdev = hvdev;
		trc_data1.lba = lba;
		trc_data1.buffer = buffer;			/*P1020863*/
		trc_data1.buffer_size = buf_sz;
		trc_data1.direct = direct;
		trc_data1.rq = NULL;
		trc_data1.req = NULL;
		trc_data1.ret = 0;
		hvr_repl_trc(hvdev->hrdev, HVR_T_RPL_MNG_ISSUE_IO_ERR,
			     &trc_data1, sizeof(trc_data1));
		return -ENOMEM;
	}

	/* requset構造体に情報設定 */
/*P1021048 delete*/
	req->__sector = lba;
	req->__data_len = buf_sz;

	/* バッファの先頭アドレスがPAGE_SIZE(4KB)アライメント	 *P1021192*
	 * からずれていた時のために+1している			 *P1021192*
	 */
	nr_pages = ((buf_sz + PAGE_SIZE - 1) / PAGE_SIZE) + 1;	/*P1021040*//*P1021192*/

	/* bio構造体作成 */
	req->bio = bio_alloc_bioset(hvdev->bdev, 
				nr_pages,	/* bi_vcnt*/	/*P1021040*/
				0,		/* bi_opf */
				GFP_NOIO,	/* GFP_xx flags*/
				&fs_bio_set);	/* bio_set */
	if (req->bio == NULL) {
		trc_data1.label = 30;
		trc_data1.hrdev = hrdev;
		trc_data1.hvdev = hvdev;
		trc_data1.lba = lba;
		trc_data1.buffer = buffer;			/*P1020863*/
		trc_data1.buffer_size = buf_sz;
		trc_data1.direct = direct;
		trc_data1.rq = NULL;
		trc_data1.req = NULL;
		trc_data1.ret = 0;
		hvr_repl_trc(hvdev->hrdev, HVR_T_RPL_MNG_ISSUE_IO_ERR,
			     &trc_data1, sizeof(trc_data1));
		hvr_mq_free_request(req);
		hvr_dec_p_localreq_allocated(hrdev);		/*P1021245*/
		return -ENOMEM;					/*P1021206*/
	}
	
	/* bio完了時の起動関数をセット */
	req->bio->bi_end_io = hvr_end_rplmng_bio;

/*P1021040 begin*/
	/* 確保した領域がvmallocで確保したかチェック */
	buf_type = is_vmalloc_addr(buffer);

	current_buffer = buffer;
	current_offset = offset_in_page(buffer);
	remain_size = buf_sz;
/*P1021040 end*/

/*P1021052 begin*/
	/* リトライで必要な情報をrcmndに保存する */
	rcmnd->nr_pages = nr_pages;				/*P1021149*/
	/* 複数ページを設定する可能性がある場合は、		 *P1021149*
	 * リトライ時にページを再設定するので、			 *P1021149*
	 * mng_retryio_buf_pageにはNULLを設定しておく */	/*P1021149*/
	rcmnd->mng_retryio_buf_page = NULL;			/*P1021149*/
	rcmnd->mng_retryio_buf_size = buf_sz;
	rcmnd->mng_retryio_buf_off =  current_offset;		/*P1021040*/
	rcmnd->mng_retryio_buffer = buffer;			/*P1021149*/
	rcmnd->__sector = lba;
	rcmnd->__data_len = buf_sz;
	rcmnd->cmd_flags = req->cmd_flags;			/*P1021245*/
/*P1021052 end*/

/*P1021040 begin*/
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
			trc_data1.label = 40;
			trc_data1.hrdev = hrdev;
			trc_data1.hvdev = hvdev;
			trc_data1.lba = lba;
			trc_data1.buffer = buffer;
			trc_data1.buffer_size = buf_sz;
			trc_data1.direct = direct;
			trc_data1.rq = NULL;
			trc_data1.req = NULL;
			trc_data1.ret = ret;			/*P1021101*/
			hvr_repl_trc(hvdev->hrdev, HVR_T_RPL_MNG_ISSUE_IO_ERR,
				     &trc_data1, sizeof(trc_data1));
			bio_put(req->bio);
			req->bio = NULL;
			hvr_mq_free_request(req);
			hvr_dec_p_localreq_allocated(hrdev);	/*P1021245*/
			break;
		}
		
		current_buffer = current_buffer + ret;
		remain_size = remain_size - ret;
		
		current_offset = current_offset + ret;

		/* ページを使い切ったらoffsetをリセット */
		if (current_offset >= PAGE_SIZE) {
			current_offset = current_offset - PAGE_SIZE;
		}
	}
/*P1021040 end*/
	
//	ret = blk_rq_append_bio(req, bio);
//	switch (ret) {
//	case BLK_STS_OK:
//		break;
//	default:
//		pr_err("hvr_rpl_mng_issue_io: err rc = %x\n", ret);
//		bio_put(bio);
//		req->bio = NULL;
//		hvr_mq_free_request(req);
//		return -EIO;
//	}

/*P1020989 begin*/
	/* 管理領域更新done済みフラグをOFFにする		  P1020951
	 * タイマーのコールバック関数でONならリセットしない	  P1020951
	 */							/*P1020951*/
	hrdev->rinfo.mrmng_update_done = 0;			/*P1020951*/

	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	/* タイマー起動 */
	hvr_add_timer(HVR_TM_P_LOCAL_IO, rcmnd);		/*P1020951*/
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
/*P1020989 end*/

	/* 完了時のコールバック関数を指定 */
	req->end_io = hvr_local_rpl_mng_iodone;
	req->end_io_data = rcmnd;

	/* Block層が監視するIOタイムアウトを無効化することで、		  P1021044
	 * NVMeドライバでIOタイムアウトを制御させないようにする 	  P1021044*/
	req->timeout = HVR_BLK_NO_TIMEOUT_VALUE;			/*P1021044*/

	rcmnd->req_local = req;
	ret = hvr_insert_cloned_request(req);
	switch (ret) {
	case BLK_STS_OK:
		break;
	default:
		trc_data1.label = 60;
		trc_data1.hrdev = hrdev;
		trc_data1.hvdev = hvdev;
		trc_data1.lba = lba;
		trc_data1.buffer = buffer;			/*P1020863*/
		trc_data1.buffer_size = buf_sz;
		trc_data1.direct = direct;
		trc_data1.rq = NULL;
		trc_data1.req = NULL;
		trc_data1.ret = ret;				/*P1021101*/
		hvr_repl_trc(hvdev->hrdev, HVR_T_RPL_MNG_ISSUE_IO_ERR,
			     &trc_data1, sizeof(trc_data1));
		bio_put(req->bio);
		req->bio = NULL;
		hvr_mq_free_request(req);
		hvr_dec_p_localreq_allocated(hrdev);		/*P1021245*/
		return -EIO;
	}

	hvr_dec_p_localreq_allocated(hrdev);			/*P1021245*/

	return 0;
}

/*P1020808 begin*/
/*# *******************************************************************
自ホストに接続していないEBSの管理領域をクリアする

返り値
 0: 成功
 -errno: 失敗

ロック
 必須条件: 	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
**********************************************************************/
int hvr_clear_remote_rpl_mng(
	struct hvr_vol_device *hvdev,	/* i : 対象のhvr_vol_device構造体 */
	unsigned long long	lba,	/* i : 管理領域のLBA */
	int	clear_area)		/* i : クリアする領域 */
{
	int rc;
	struct hvr_rpl_mng_clear	rpl_mng_clear;
	struct hvr_connection		*conn;
	struct hvr_base			*base;
	unsigned long			irq;
	
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;
	
	char *payload;		/* パケットのペイロード部 */
	int payload_size;	/* ペイロードの大きさ */


	/* 発行先のconnectionを求める */
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
	conn = hvr_get_connection_by_hvdev(hvdev);
		
	if (conn == NULL) {
		spin_unlock_irqrestore(&base->base_lock, irq);
		pr_err("hvr_ioctl_rpl_mng_io: err conn NULL\n");
		return -ENODEV;
	}

	spin_unlock_irqrestore(&base->base_lock, irq);

	strncpy(rpl_mng_clear.alias,
			hvdev->alias,
			sizeof(rpl_mng_clear.alias));
		
	rpl_mng_clear.lba = lba;

	rpl_mng_clear.clear_area = clear_area;
		
	payload_size = sizeof(struct hvr_rpl_mng_clear);
	payload = (char *)&rpl_mng_clear;

	ope_type = hvr_build_ope_type(
			HVR_PKT_TYP_RPLMNG_IO,
			HVR_PKT_STYPE_CLEAR,
			HVR_PKT_SSTYPE_NONE,
			HVR_PKT_TYPE_REQ);

	ope_mng = hvr_tcp_create_sendmng(
			conn,
			ope_type,
			payload,
			payload_size,
		hvr_tcp_send_operation_wait_callback);
	if (IS_ERR(ope_mng)) {
		return -ENOMEM;
	}
	rc = hvr_tcp_send_operation_wait(ope_mng);

	if (rc != 0 || ope_mng->result != 0) {
		pr_err("hvr_ioctl_rpl_mng_io: err ope_mng->result=%x\n",ope_mng->result);
		return ope_mng->result;
	}
	hvr_tcp_destroy_sendmng(ope_mng);
	
	return 0;
	
}
/*P1020808 end*/

