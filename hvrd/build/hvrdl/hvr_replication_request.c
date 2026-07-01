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
#include "hvr_dsm.h"
#include "hvr_control_kern.h"	/*P1021130*/


#define pr_request_err(fmt, args...) \
	pr_err("hvrdl: request-%05d: " fmt, __LINE__, ## args)

#define HVR_MSG_INTERNAL_ERR "panic"

/*# ****************************************************************************
[Primary側] rpl_cmnd構造体を返す

返り値
 rpl_cmndへのポインタ:	正常終了

ロック
 必須条件:	無し
 確保解放:	無
 解放確保:	無
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本関数は、request構造体が解放されていない(IO完了をしていない)場合のみ使用すること
*******************************************************************************/
struct hvr_rpl_cmnd *hvr_rq_to_local_rpl_cmnd(struct request *req)
{
	struct hvr_drv_private *priv;

	priv = blk_mq_rq_to_pdu(req);
	return priv->rpl_cmnd;
}


/*# *******************************************************************
擬似デバイスで受領したrequestが
HVRDのドライバ内で発行されたか否かを判定する

返り値
 0以外: reqはHVRDのドライバ内から発行されたrequestである
 0    : reqはHVRDのドライバ内から発行されたrequestではない

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
**********************************************************************/
static inline int hvr_is_req_private(struct request *req)
{
	return ((req->cmd_flags == HVR_REQ_PRV_IN) ||
		(req->cmd_flags == HVR_REQ_PRV_OUT));
}

/*P0000019 begin */
/*# *******************************************************************
複製をするbioの初期設定

返り値
 0: 正常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本関数は、hvr_rq_prep_clone関数の引数として設定をし
 hvr_rq_prep_cloneから実行される。
 本関数の引数や戻り値の型はhvr_rq_prep_cloneの仕様によるものである。
**********************************************************************/
int hvr_setup_clone_rq_bio					/*P1020951*/
				(struct bio *bio,
				 struct bio *bio_orig,
				 void *data)
{
	/* bioの終了時にコールバックされる関数をセット */
	bio->bi_end_io = hvr_end_clone_bio;
	return 0;
}
/*P0000019 end */


/*# ****************************************************************************
[Primary/Secondary共通] rpl_cmnd構造体を事前確保する。

返り値
 rpl_cmndのアドレス:	正常終了
 NULL:			確保失敗(メモリ不足)	

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 割り込み禁止状態でhvr_alloc_rpl_cmnd()を呼び出さなければならない場合のみ
 本関数でrcmndを確保する。
 本関数でrcmndを確保したがrcmndを使用しない場合はhvr_free_prealloced_rpl_cmnd()で解放すること
*******************************************************************************/
struct hvr_rpl_cmnd *hvr_prealloc_rpl_cmnd(void)
{
	struct hvr_base *base;
	struct hvr_rpl_cmnd *rcmnd;
	struct hvr_t_prealloc_rpl_cmnd_err trc_data1;

	base = hvr_get_hvr_base();

	rcmnd = mempool_alloc(&base->rpl_cmnd_pool, GFP_NOIO);
	if (rcmnd == NULL) {
		trc_data1.rpl_cmnd_pool = (char *)&base->rpl_cmnd_pool;
		hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_PREALLOC_RPL_CMND_ERR,
				&trc_data1, sizeof(trc_data1));
		return ERR_PTR(-ENOMEM);
	}

	return rcmnd;
}

void hvr_free_prealloced_rpl_cmnd(struct hvr_rpl_cmnd *prealcd_rcmnd)
{
	struct hvr_base *base;
	base = hvr_get_hvr_base();

	mempool_free(prealcd_rcmnd, &base->rpl_cmnd_pool);
}

/*# ****************************************************************************
[Primary/Secondary共通] rpl_cmnd構造体を確保し初期設定する

返り値
 rpl_cmndのアドレス : 正常終了
 ERR_PTR(-ENOMEM)   : 確保失敗(メモリ不足)	
 ERR_PTR(-ETIMEDOUT): DSMのロック確保失敗(hvr_dsm_r_lockの返り値)

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 割り込み許可状態で本関数を呼び出す場合:pre_rcmndにNULLを指定すること。
 割り込み禁止状態で本関数を呼び出す場合:hvr_prealloc_rpl_cmnd()でrcmndを確保してから、
					rcmndのアドレスを引数pre_rcmndに指定すること。
*******************************************************************************/
struct hvr_rpl_cmnd *hvr_alloc_rpl_cmnd(
	struct request *req,			/* 擬似デバイスで受領したrequest */
	struct hvr_rpl_device *hrdev,		/* 擬似デバイスのrdev */
	struct hvr_rpl_cmnd *prealcd_rcmnd)		/* 事前に確保したrcmnd */
{
	struct hvr_rpl_cmnd *cmnd;
	struct hvr_drv_private *priv;
	struct hvr_base *base;
	struct hvr_dsm_rdev *dsm_rdev;				/*P1020951*/
	int rc;							/*P1020951*/
	int i;

	struct hvr_t_alloc_rpl_cmnd_err trc_data1;

	base = hvr_get_hvr_base();

	/* rcmndが事前確保されている場合はそのrcmndを使用する */
	if (prealcd_rcmnd != NULL) {
		cmnd = prealcd_rcmnd;
	} else {
		cmnd = mempool_alloc(&base->rpl_cmnd_pool, GFP_NOIO);
	}
	if (cmnd == NULL) {
		trc_data1.req = req;
		trc_data1.hrdev = hrdev;
		hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_ALLOC_RPL_CMND_ERR,
				&trc_data1, sizeof(trc_data1));
		return ERR_PTR(-ENOMEM);
	}

	memset(cmnd, 0, sizeof(struct hvr_rpl_cmnd));
	INIT_LIST_HEAD(&cmnd->entry);				/*P1021130*/
	INIT_LIST_HEAD(&cmnd->ent_iodone_to);			/*P1020976*/
	INIT_LIST_HEAD(&cmnd->dirty_rcmnd_list);		/*P1020786*/
	INIT_LIST_HEAD(&cmnd->sendmsg_task.entry);
	cmnd->sendmsg_task.status = HVR_SENDMSG_TASK_STS_STOP;
	INIT_LIST_HEAD(&cmnd->sendmsg_busy_head);
	INIT_LIST_HEAD(&cmnd->ent_iodone_to);			/*P1020951*/
	INIT_LIST_HEAD(&cmnd->write_lba_entry);			/*P1021386*/
	spin_lock_init(&cmnd->cmnd_lock);

	/* ioseqで管理をするrcmnd(ioseqが有効)を設定 */
	cmnd->ioseq_no_use = HVR_RCMND_IOSEQ_USE;

/*P1020951 begin*/
	/* ローカルボリュームのrpl_rdを取得する */
	cmnd->rpl_id_local = hvr_get_hvdev_rpl_id(hrdev, HVR_VOL_TYPE_LOCAL);
	cmnd->rpl_id_pair = (cmnd->rpl_id_local + 1) % HVR_RPL_MAX_DEV;

	cmnd->p_tm_sec_iodone_to_hz =
		HVR_MSEC_TO_HZ(HVR_P_TM_SEC_IODONE_TO_MS);
/*P1020951 end*/

/*P1021032 begin*/
	/* bm受信のタイムアウトは初回200ms(priからのpkt①再送×0.5)
	 * 2回目以降は400ms(priからのpkt①再送と同じ)とする
	 */
	cmnd->s_tm_bm_io_to_hz = HVR_MSEC_TO_HZ(HVR_RCV_BM_TIMEOUT1_TO_MS);
/*P1021032 end*/
	cmnd->s_tm_rpl_iodone_to_hz = HVR_MSEC_TO_HZ(HVR_P_TM_SEC_IODONE_TO_MS); /*P1020986*/

	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
		cmnd->rcount[i].max_retry_io_count = 50; /* 回数。*/
	}

	cmnd->hrdev = hrdev;

	cmnd->hvdev = hvr_get_local_hvdev(hrdev);
	cmnd->hvdev_remote = hvr_get_remote_hvdev(hrdev);

	INIT_WORK(&cmnd->p_local_write_work, hvr_issue_write_local_work);
	INIT_WORK(&cmnd->p_req_force_err_work, hvr_retryout_local_rq_work);	/*P1021245*/

	/* 擬似デバイスのrequestが存在する場合はプライマリ側、 
	 * 存在しない場合はセカンダリ側の、
	 * それぞれ専用のrcmnd解放関数をworkに登録する */
	if (req != NULL) {
		INIT_WORK(&cmnd->rcmnd_free_work, hvr_p_free_rpl_cmnd_work);
	} else {
//		INIT_WORK(&cmnd->force_rcmnd_free_work, hvr_cancel_timer_and_free_rpl_cmnd_work_force);	/*P1020994*/
		INIT_WORK(&cmnd->rcmnd_free_work, hvr_s_cancel_timer_and_free_rpl_cmnd_work);
	}
	
	INIT_WORK(&cmnd->timer_cancel_work, hvr_p_timer_cancel_work);
	INIT_WORK(&cmnd->rcmnd_retry_local_io_work, hvr_do_retry_io_local_work);
	INIT_WORK(&cmnd->rcmnd_bitmap_upd_split_work, hvr_bitmap_upd_split_work);	/*P1021118*/

	/* 擬似デバイスのrequestの直後の領域(PDU)に確保された
	 * HVRD固有領域にrcmndのアドレスを保持する */
	if (req != NULL) {
		priv = blk_mq_rq_to_pdu(req);
		priv->rpl_cmnd = cmnd;
	}

	return cmnd;
}

/*P1021245 begin*/
/*# ****************************************************************************
 requestを確保する。blk_mq_alloc_request関数をNOWAITで無限に実施し、
 リトライのたびにアクセス制御状態やリセット準備中かを確認する。

返り値
 requestのアドレス : 正常終了
 ERR_PTR(-EIO)     : IOエラーとする状態であった

ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock, hndev->hndev_lock(リセット中のみ)
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

*******************************************************************************/
struct request *hvr_alloc_request_and_check_status(
	struct request_queue *q,
	blk_opf_t opf,
	blk_mq_req_flags_t flags,
	struct hvr_rpl_device *hrdev,
	int acc_check)			/* アクセス制御状態のチェック有無 */
{
	unsigned long irq;
	int acc_status;
	struct hvr_vol_device *hvdev;
	struct hvr_nvme_device *hndev;
	struct request *req;
	unsigned long remaning;					/*P1021305*/


	struct hvr_t_check_status_err trc_data1;


	trc_data1.hrdev = hrdev;

	/* 未発行のrequest数をインクリメント済みなので
	 * デクリメント→状態確認→インクリメント→blk_mq_alloc_request
	 * を繰り返す
	 */
	do {
		/* 未発行のrequest数をデクリメント */
		hvr_dec_p_localreq_allocated(hrdev);

		spin_lock_irqsave(&hrdev->hrdev_lock, irq);
		acc_status = hrdev->rdev_cfg_value.acc_status;

		/* 擬似デバイスのアクセス制御状態の取得 */
		if ((hrdev->cgpid >= 0) && (hrdev->cgpid < HVR_HAB_MAXCGPNUM)) {
			acc_status = hrdev->rdev_cfg_value.acc_status;
		} else {
			/* 擬似デバイスが制御グループに属していない場合は
			 * 擬似デバイスに設定されたアクセス制御状態を
			 * 参照するべきではないため、Read,Write可能を設定する */
			acc_status = HVR_ACC_STATUS_RW;
		}

		trc_data1.acc_status = acc_status;
		trc_data1.in_force_reset = hrdev->in_force_reset;

		/* アクセス制御状態のチェック有で
		 * アクセス制御状態がdisableならエラー
		 */
		if (acc_check != 0 && 
		    acc_status == HVR_ACC_STATUS_DISABLE) {
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

			trc_data1.label = 10;
			hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_CHECK_STATUS_ERR, 
				&trc_data1, sizeof(trc_data1));
			return ERR_PTR(-EIO);
		}

		/* IOエラーにする擬似デバイス以外でリセット処理中なら
		 * リセット完了まで待機する
		 */
		if (hrdev->in_force_reset != 0) {
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

			hvdev = hvr_get_local_hvdev(hrdev);
			hndev = hvdev->hndev;

			trc_data1.label = 20;
			hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_CHECK_STATUS_ERR, 
				&trc_data1, sizeof(trc_data1));

			/* リセット中のため新規のrequestの取得不可
			 * リセット完了まで待機する */
/*P1021305 begin*/
			remaning = hvr_wait_for_completion_nvme_reset_timeout(
					&hndev->reset_comp_wait,
					hndev,
					HVR_NVME_RESET_WAIT_TO_HZ);
			if (remaning == 0) {
				/* リセットが完了していないためIO発行不可 */
				trc_data1.label = 25;
				hvr_global_trc(HVR_TRC_IOERR,
					HVR_T_CHECK_STATUS_ERR, 
					&trc_data1, sizeof(trc_data1));
				return ERR_PTR(-EBUSY);
			}
/*P1021305 end*/
			spin_lock_irqsave(&hrdev->hrdev_lock, irq);
		}

/*P1021428 begin*/
		/* デバイスが取り外されていればエラー */
		if (blk_queue_dying(q) != 0) {
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

			trc_data1.label = 30;
			hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_CHECK_STATUS_ERR, 
				&trc_data1, sizeof(trc_data1));
			return ERR_PTR(-ENODEV);
		}
/*P1021428 end*/

		/* 未発行のrequest数をインクリメント */
		hrdev->p_localreq_allocated++;
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

		req = blk_mq_alloc_request(q, opf, flags | BLK_MQ_REQ_NOWAIT);
		if (IS_ERR(req)) {
			/* CPUを他のタスク(IO完了など)に明け渡す。
			 * 3msの値はBLK_MQ_REQ_NOWAIT指定無しで呼び出した場合の
			 * 動作を元に決定した */
			msleep(3);
		} else {
			break;
		}
		
	} while (1);

	return req;
}

/*# *******************************************************************
DSMは参照せず、メモリ上の状態からrequestがIO発行不可か判定する
(リトライ時やprep_rp通過後に使用する)

返り値
 0	:	IO発行可能
 -EIO	:	IO発行不可

ロック
 必須条件:	hrdev->hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
**********************************************************************/
int hvr_check_ioerr_by_nodsm(
	struct hvr_rpl_device *hrdev,	/* レプリケーション擬似デバイスのアドレス */
	struct request *req)		/* 発行可否を判定するrequestのアドレス */
{
	int write_direction;
	int acc_status;

	struct hvr_t_check_ioerr_by_nodsm_err trc_data1;


	write_direction = rq_data_dir(req);
	acc_status = hrdev->rdev_cfg_value.acc_status;

	/* 擬似デバイスのアクセス制御状態の取得 */
	if ((hrdev->cgpid >= 0) && (hrdev->cgpid < HVR_HAB_MAXCGPNUM)) {
		acc_status = hrdev->rdev_cfg_value.acc_status;
	} else {
		/* 擬似デバイスが制御グループに属していない場合は
		 * 擬似デバイスに設定されたアクセス制御状態を
		 * 参照するべきではないため、Read,Write可能を設定する */
		acc_status = HVR_ACC_STATUS_RW;
	}

	trc_data1.hrdev = hrdev;
	trc_data1.write_direction = write_direction;
	trc_data1.acc_status = acc_status;
	trc_data1.self_blockade = hrdev->self_blockade;

	/* 以下の流れでIO発行不可を判定する
	 * 1.ユーザIO、共通のHVRD内IO共通にエラーとする条件
	 * 2.ユーザIO、共通のHVRD内IOを分け、それぞれのエラーとする条件
	 * 3.ReadとWriteを分け、それぞれのエラーとする条件
	 */

	/* ユーザIO、共通のHVRD内IO共通にIO発行不可とする条件
	 * 1.レプリケーション擬似デバイスがblockade状態である
	 */
	if (hrdev->self_blockade == HVR_RPL_BLOCKADE) {
		trc_data1.label = 10;

		hvr_global_trc(HVR_TRC_IOERR,
			HVR_T_CHECK_IOERR_BY_NODSM_ERR, 
			&trc_data1, sizeof(trc_data1));
		return -EIO;
	}

	/* ユーザIO */
	if (hvr_is_req_private(req) == 0) {
		/* ユーザIOのReadにIO発行不可とする条件
		 * 1.アクセス制御状態がdisableである
		 */
		if (write_direction == READ) {
			if (acc_status == HVR_ACC_STATUS_DISABLE) {
				trc_data1.label = 20;

				hvr_global_trc(HVR_TRC_IOERR,
					HVR_T_CHECK_IOERR_BY_NODSM_ERR, 
					&trc_data1, sizeof(trc_data1));
				return -EIO;
			}
		/* ユーザIOのWriteにIO発行不可とする条件
		 * 1.アクセス制御状態がrw以外である
		 */
		} else {
			if (acc_status != HVR_ACC_STATUS_RW) {
				trc_data1.label = 30;

				hvr_global_trc(HVR_TRC_IOERR,
					HVR_T_CHECK_IOERR_BY_NODSM_ERR, 
					&trc_data1, sizeof(trc_data1));
				return -EIO;
			}
		}
	/* sync */
	} else {
		/* syncのReadにIO発行不可とする条件
		 * 1.アクセス制御状態がdisableである
		 */
		if (write_direction == READ) {
			if (acc_status == HVR_ACC_STATUS_DISABLE) {
				trc_data1.label = 40;

				hvr_global_trc(HVR_TRC_IOERR,
					HVR_T_CHECK_IOERR_BY_NODSM_ERR, 
					&trc_data1, sizeof(trc_data1));
				return -EIO;
			}
		}
	}

	return 0;
}
/*P1021245 end*/

/*# *******************************************************************
レプリケーション擬似デバイスが受領したrequestの発行可否を判定する

返り値
 BLK_STS_OK	:	IO発行可能
 BLK_STS_IOERR	:	IO発行不可

ロック
 必須条件:	hrdev->hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
**********************************************************************/
blk_status_t hvr_rpl_dev_prep_rq(
	struct hvr_rpl_device *hrdev,	/* レプリケーション擬似デバイスのアドレス */
	struct request_queue *req_q,	/* レプリケーション擬似デバイスの
					 * Request Queueへのアドレス */
	struct request *req)		/* 発行可否を判定するrequestのアドレス */
{
	blk_status_t rc;
	int write_direction;
	struct hvr_t_prep_rq_ioerr trc_data1;
	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	int			dsm_host_id;
	int			i;
	int			rpl_id;
	int			rplmng_io_part;				/*P1020483*/
	int 			acc_status;				/*P1020726*/


	rc = BLK_STS_IOERR;

	write_direction = rq_data_dir(req);
	acc_status = hrdev->rdev_cfg_value.acc_status;			/*P1020726*/

/*P1020726 begin*/
	/* 擬似デバイスのアクセス制御状態の取得 */
	if ((hrdev->cgpid >= 0) && (hrdev->cgpid < HVR_HAB_MAXCGPNUM)) {
		acc_status = hrdev->rdev_cfg_value.acc_status;
	} else {
		/* 擬似デバイスが制御グループに属していない場合は
		 * 擬似デバイスに設定されたアクセス制御状態を
		 * 参照するべきではないため、Read,Write可能を設定する */
		acc_status = HVR_ACC_STATUS_RW;
	}
/*P1020726 end*/

	rplmng_io_part = 1;						/*P1020483*/

	/* 転送データを含まないrequest要求
	 * (Discard, Secure Erase, Write Zeros)はエラー
	 */
	if (bio_has_data(req->bio) == 0) {
		return BLK_STS_IOERR;
	}

	/* rpl_dev_lock(read) */
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	rc = hvr_dsm_try_r_lock(&dsm_rdev->rpl_dev_lock);
	if (rc != 0) {
		return BLK_STS_RESOURCE;
	}
	dsm_host_id = hvr_get_dsm_host_by_hostname(base->self_host.hostname, hrdev->id);
	if (dsm_host_id == -1) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		return BLK_STS_IOERR;
	}

	/* 以下のいずれかに該当する場合はIO発行不可
	   ただし、online中のdirtyのデータコピー(整合性回復)中のwriteはIO許可する。*P1021335*
	 * 1.レプリケーション擬似デバイスがblockade状態である
	 * 2.レプリケーション擬似デバイスのactivityがOFFLINEである
	 * 3.レプリケーション擬似デバイスのアクセス制御状態がdisableである。*P1020726*
	 */
	if ((hrdev->self_blockade == HVR_RPL_BLOCKADE ||		/*P1020939*//*P1021332*/
	     dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade		/*P1010676*/
			== HVR_RPL_BLOCKADE || 			/*P1010676*/
	     dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity
			== HVR_RPL_ACT_OFFLINE ||		/*P1021249*//*P1021332*/
	     acc_status == HVR_ACC_STATUS_DISABLE ) &&	/*P1020726*//*P1021332*/
	    (hrdev->rinfo.cmdio_inprogress != HVR_OPT_REPLI_ONLINE_SYNC)) {	/*P1021332*/
		rc = BLK_STS_IOERR;
		
		trc_data1.label = 10;				/*P1020483*/
		trc_data1.hrdev = hrdev;
		trc_data1.self_blockade = hrdev->self_blockade;	/*P1021244*/
		trc_data1.blockade = 				/*P1010676*/
			dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade; /*P1010676*/
		trc_data1.activity = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity;

		trc_data1.cmd_flags = req->cmd_flags;
		trc_data1.direction = write_direction;
		trc_data1.rplmng_io_part = rplmng_io_part;		/*P1020483*/
		trc_data1.acc_status = acc_status;
		hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_PREP_RQ_IOERR, 
				&trc_data1, sizeof(trc_data1));

/* P1020786 begin */
/* P1021130 begin */
	/* 以下のいずれかに該当する場合はIOを保留させる
	 * 1.sync中ではない場合は、ユーザIOの数(syncのIOを除く)が32(01-02暫定数値)以上である	 P1021388
	 * 2.sync中の場合は、ユーザIOの数(syncのIOを除く)が					 P1021388
	 *   「32-syncのIOの最大多重度」(01-02暫定数値)以上である				 P1021388
	 * 3.block層からのI/O保留中状態
	 * 4.ユーザWriteの範囲がhvrrepliのsyncオペレーションのI/O範囲と重複している
	 */
	} else if ((hrdev->rinfo.cmdio_inprogress != HVR_OPT_REPLI_SYNC &&			/*P1021388*/
		    hvr_is_req_private(req) == 0 && hrdev->p_inprogress_io >= 32) ||		/*P1021388*/
		   (hrdev->rinfo.cmdio_inprogress == HVR_OPT_REPLI_SYNC &&			/*P1021388*/
		    hvr_is_req_private(req) == 0 && 						/*P1021388*/
		    hrdev->p_inprogress_io >= (32 - base->cluster.hvr_max_async_copy_ios)) ||	/*P1021388*/
		   hrdev->rinfo.io_suspend != 0 ||
		   (hvr_is_req_private(req) == 0 &&
		    write_direction == WRITE && 
		    hrdev->rinfo.cmdio_inprogress == HVR_OPT_REPLI_SYNC &&
		    hvr_check_overlap_async(blk_rq_pos(req), blk_rq_sectors(req), hrdev) == true)) {
/* P1021130 end */
		rc = BLK_STS_DEV_RESOURCE;
/* P1020786 end */
/* P1021245 begin*/
	} else if (hrdev->in_force_reset != 0) {
		/* 同じNVMeボリュームを使用する別の擬似デバイスが属する制御グループで
		 * disableが実行されたことによるNVMe Controller Resetに
		 * 巻き込まれてしまった擬似デバイスへ発行されたIOである。
		 * リセット完了までの間はBLK_STS_RESOURCEで応答することで
		 * Block層にリトライさせる */
		rc = BLK_STS_RESOURCE;
/* P1021245 end*/
	} else if (write_direction == READ) {
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity
			 == HVR_RPL_ACT_ONLINE_PRIMARY) {
/*P1010566 begin */
			/* 仮想メモリのhvr_rpl_host_vol_aliasの配列位置から
			 * primary側のボリュームのrpl_id(0or1)を求める*/
			for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
				if (strncmp(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].
						rdev_each_host[dsm_host_id].hostname,
					    dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].
					    	rpl_host_vol_alias[i].host_name,
						HVR_MAX_HOSTNAME + 1) == 0) {
					rpl_id = i;
					break;
				}
			}
/*P1010566 end */
			/* online-primaryであるにもかかわらずローカル側のvdevが
			 * sync以外になる事はあり得ない */
			if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].real_dev_status[rpl_id]
				 == HVR_RPL_VOLSTATE_SYNC) {
				rc = BLK_STS_OK;
/*P1020483 begin */
				if (hvr_is_req_private(req) == 0) {
					/* reqがHVRDのドライバ内から発行されたrequestではない場合 */
					/* デバイス(EBS)単位で構成している
					 * レプリケーション用疑似デバイスへのread要求が
					 * レプリ管理領域と重複していないか判定する */
					rplmng_io_part = hvr_check_io_rplmng_conflict(hrdev,req);
					if (rplmng_io_part != 1) {
						rc = BLK_STS_IOERR;
						
						trc_data1.label = 20;
						trc_data1.hrdev = hrdev;
						trc_data1.blockade = 
							dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade;
						trc_data1.activity = 
							dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity;
						trc_data1.cmd_flags = req->cmd_flags;
						trc_data1.direction = write_direction;
						trc_data1.rplmng_io_part = rplmng_io_part;
						trc_data1.acc_status = acc_status;	/*P1020726*/
						hvr_global_trc(HVR_TRC_IOERR, 
							HVR_T_PREP_RQ_IOERR, 
							&trc_data1, sizeof(trc_data1));
					}
				}

/*P1020483 end */
			} else {
				rc = BLK_STS_IOERR;
					
				trc_data1.label = 30;			/*P1020483*/
				trc_data1.hrdev = hrdev;
				trc_data1.blockade = 			/*P1010676*/
					dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade; /*P1010676*/
				trc_data1.activity = 
					dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity;
				trc_data1.cmd_flags = req->cmd_flags;
				trc_data1.direction = write_direction;
				trc_data1.rplmng_io_part = rplmng_io_part;	/*P1020483*/
				trc_data1.acc_status = acc_status;		/*P1020726*/
				hvr_global_trc(HVR_TRC_IOERR,
						HVR_T_PREP_RQ_IOERR, 
						&trc_data1, sizeof(trc_data1));
			}
		} else if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity
				 == HVR_RPL_ACT_ONLINE_SECONDARY || 
			   dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity
			   	 == HVR_RPL_ACT_ONLINE_STANDBY){
			/* activityがonline-primary, online-secondaryの場合は
			 * ローカル側とリモート側のreal_dev_statusがsyncの場合のみIO発行可 */
			if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].real_dev_status[0]
				== HVR_RPL_VOLSTATE_SYNC &&
			    dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].real_dev_status[1]
			    	== HVR_RPL_VOLSTATE_SYNC) {
				rc = BLK_STS_OK;
			} else {
				rc = BLK_STS_IOERR;
				
				trc_data1.label = 40;				/*P1020483*/
				trc_data1.hrdev = hrdev;
				trc_data1.blockade = 				/*P1010676*/
					dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade; /*P1010676*/
				trc_data1.activity = 
					dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity;
				trc_data1.cmd_flags = req->cmd_flags;
				trc_data1.direction = write_direction;
				trc_data1.rplmng_io_part = rplmng_io_part;	/*P1020483*/
				trc_data1.acc_status = acc_status;		/*P1020726*/
				hvr_global_trc(HVR_TRC_IOERR,
						HVR_T_PREP_RQ_IOERR, 
						&trc_data1, sizeof(trc_data1));
			}
		} else {
			/* activityがonline-primary, online-secondary,
			 * online-standby以外の場合はエラー(通常あり得ない) */
			rc = BLK_STS_IOERR;
			
			trc_data1.label = 50;				/*P1020483*/
			trc_data1.hrdev = hrdev;
			trc_data1.blockade = 				/*P1010676*/
				dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade; /*P1010676*/
			trc_data1.activity = 
				dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity;
			trc_data1.cmd_flags = req->cmd_flags;
			trc_data1.direction = write_direction;
			trc_data1.rplmng_io_part = rplmng_io_part;	/*P1020483*/
			trc_data1.acc_status = acc_status;		/*P1020726*/
			hvr_global_trc(HVR_TRC_IOERR,
					HVR_T_PREP_RQ_IOERR, 
					&trc_data1, sizeof(trc_data1));
		}
	} else {
		/* write */
/*P1021543 begin*/
		if ((dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].online_write_rx_stop != 0) &&
		    (hrdev->rinfo.cmdio_inprogress != HVR_OPT_REPLI_ONLINE_SYNC)) {
			/* online時の同期処理中は新規Write受付を保留する */
			rc = BLK_STS_RESOURCE;
			trc_data1.label = 75;
			trc_data1.hrdev = hrdev;
			trc_data1.blockade =
				dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade;
			trc_data1.activity =
				dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity;
			trc_data1.cmd_flags = req->cmd_flags;
			trc_data1.direction = write_direction;
			trc_data1.rplmng_io_part = rplmng_io_part;
			trc_data1.acc_status = acc_status;
			hvr_global_trc(HVR_TRC_IOERR,
				HVR_T_PREP_RQ_IOERR,
				&trc_data1, sizeof(trc_data1));
		} else if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity
			 == HVR_RPL_ACT_ONLINE_PRIMARY && 
		    acc_status == HVR_ACC_STATUS_RW ) {			/*P1020726*/
/*P1021543 end*/
			rc = BLK_STS_OK;
/*P1020483 begin */
			if (hvr_is_req_private(req) == 0) {
				/* reqがHVRDのドライバ内から発行されたrequestではない場合 */
				/* デバイス(EBS)単位で構成している
				 * レプリケーション用疑似デバイスへのwrite要求が
				 * レプリ管理領域と重複していないか判定する */
				rplmng_io_part = hvr_check_io_rplmng_conflict(hrdev,req);
				if (rplmng_io_part != 1) {
					rc = BLK_STS_IOERR;
					
					trc_data1.label = 60;
					trc_data1.hrdev = hrdev;
					trc_data1.blockade = 
						dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade;
					trc_data1.activity = 
						dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity;
					trc_data1.cmd_flags = req->cmd_flags;
					trc_data1.direction = write_direction;
					trc_data1.rplmng_io_part = rplmng_io_part;
					trc_data1.acc_status = acc_status;	/*P1020726*/
					hvr_global_trc(HVR_TRC_IOERR, 
						HVR_T_PREP_RQ_IOERR, 
						&trc_data1, sizeof(trc_data1));
				}
			}

			
/*P1020483 end */
		} else {
			/*P1021249 begin*/
			if (hrdev->rinfo.cmdio_inprogress == HVR_OPT_REPLI_ONLINE_SYNC) {
				rc = BLK_STS_OK;
			} else {
				/*P1021249 end*/
							/* activityがonline-primaryかつ
			 * アクセス制御状態がrw以外の場合は
			 * write発行不可
			 */
				rc = BLK_STS_IOERR;

				trc_data1.label = 70;				/*P1020483*/
				trc_data1.hrdev = hrdev;
				trc_data1.blockade = 				/*P1010676*/
					dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade; /*P1010676*/
				trc_data1.activity =
					dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rdev_each_host[dsm_host_id].activity;
				trc_data1.cmd_flags = req->cmd_flags;
				trc_data1.direction = write_direction;
				trc_data1.rplmng_io_part = rplmng_io_part;		/*P1020483*/
				trc_data1.acc_status = acc_status;		/*P1020726*/
				hvr_global_trc(HVR_TRC_IOERR,
					HVR_T_PREP_RQ_IOERR,
					&trc_data1, sizeof(trc_data1));
			}
		}
	}
	hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);

	/* 擬似デバイスで処理中のIOの数をインクリメントする */		/*P1020726*/
	if (rc == BLK_STS_OK) {						/*P1020726*/
		hrdev->p_inprogress_io++;				/*P1020726*/
	}								/*P1020726*/

	return rc;
}

/*# *******************************************************************
レプリケーション擬似デバイスへのrequestを受け取る

返り値
 BLK_STS_OK:		正常終了
 BLK_STS_IOERR	:	IO要求を発行できない
 BLK_STS_DEV_RESOURCE:	queue_depth分IO発行中などでIO要求を発行できる状態ではない

ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock, rcmnd->cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
blk_status_t hvr_rpl_dev_queue_rq(
	struct blk_mq_hw_ctx *hw_ctx,
	const struct blk_mq_queue_data *qd)
{
	struct hvr_base *base;
	struct request_queue *req_q;	/* 擬似デバイスのRequest Queue */
	struct request *req;		/* 擬似デバイスで受領したrequest */
	struct hvr_rpl_device *hrdev;
	struct hvr_vol_device *hvdev_remote;	/* remoteボリュームのvdev */	/*P1010450*/

	struct hvr_rpl_cmnd *rcmnd;
	int rq_direction;		/* requestがREAD, WRITEのどちらであるか */

	unsigned long irq_rdev;		/* hrdev_lockロック時のIRQ退避用変数 */
	unsigned long irq_rcmnd;	/* cmnd_lockロック時のIRQ退避用変数 */

	blk_status_t rc_preprq;		/* hvr_rpl_dev_prep_rqの戻り値 */
	int rc;				/* 呼び出し関数の戻り値 */

	int id_remote;
	unsigned long long reception_time;	/* 受付時刻 */	/*P1020951*/

	struct hvr_t_rpl_dev_queue_rq_ret trc_data1;	/*P1020911*/
	struct hvr_t_rpl_dev_queue_rq_interr trc_data2;

	struct hvr_dsm_rdev	*dsm_rdev;
	int	rpl_count;


	/*request受付時刻を保持する*/				/*P1020951*/
	reception_time = jiffies;				/*P1020951*/

	base = hvr_get_hvr_base();
	req_q = hw_ctx->queue;
	req = qd->rq;
	rpl_count = 0;

/*P1020911 begin*/
	/* トレース出力の共通情報を設定 */
	trc_data1.hw_ctx	= hw_ctx;
	trc_data1.qd		= (struct blk_mq_queue_data *)qd;
	trc_data1.req_q		= req_q;
	trc_data1.flag 		= req_q->queue_flags;
	trc_data1.req 		= req;
	trc_data1.ioseq 	= 0;
	trc_data1.rq_direction	= rq_data_dir(req);
	trc_data1.sector	= blk_rq_pos(req);
	trc_data1.nr_sectors	= blk_rq_sectors(req);
	trc_data1.cmd_flags	= req->cmd_flags;
	trc_data1.rq_flags	= req->rq_flags;

	trc_data2.req_q		= req_q;
	trc_data2.flag		= req_q->queue_flags;
	trc_data2.req		= req;
	trc_data2.rq_direction	= rq_data_dir(req);
	trc_data2.sector	= blk_rq_pos(req);
	trc_data2.nr_sectors	= blk_rq_sectors(req);
	trc_data2.cmd_flags	= req->cmd_flags;
	trc_data2.rq_flags	= req->rq_flags;
/*P1020911 end*/

	hrdev = (struct hvr_rpl_device *)(req_q->queuedata);
	if (hrdev == NULL) {
		trc_data2.line_num = __LINE__;
		trc_data2.rc = 0;				/*P1020911*/
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_RPL_DEV_QUEUE_RQ_INTERR,
				&trc_data2, sizeof(trc_data2));
		return BLK_STS_IOERR;
	}

	rq_direction = rq_data_dir(req);

/*P1021386 begin*/
	/* rcmndを確保する */
	rcmnd = hvr_alloc_rpl_cmnd(req, hrdev, NULL);
	if (rcmnd == NULL) {
		/* メモリ不足で確保に失敗した場合はI/O発行しない */

/*P1020911 begin*/
		trc_data2.line_num = __LINE__;
		trc_data2.rc = rcmnd;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_RPL_DEV_QUEUE_RQ_INTERR,
				&trc_data2, sizeof(trc_data2));
/*P1020911 end*/
		return BLK_STS_RESOURCE;
	}
	rcmnd->sector = blk_rq_pos(req);			/*P1020786*//*P1021130*/
	rcmnd->nr_sectors = blk_rq_sectors(req);		/*P1020786*//*P1021130*/

	/* request構造体の要求が発行可能か判定する */
	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	rc_preprq = hvr_rpl_dev_prep_rq(hrdev, req_q, req);
/*P1020911 begin*/
	if (rc_preprq != BLK_STS_OK) {
		trc_data2.line_num = __LINE__;
		trc_data2.rc = rc_preprq;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_RPL_DEV_QUEUE_RQ_INTERR,
				&trc_data2, sizeof(trc_data2));
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		/* まだタイマ、リスト等未使用であるため、workqueue使用せず、直にfreeする */
		mempool_free(rcmnd, &base->rpl_cmnd_pool);
		return rc_preprq;
	}
	else if (hvr_is_req_private(req) == 0 &&
		 rq_direction == WRITE) {
		 /* SYNC実行中のユーザIO write要求である場合は
		  * 書き込みLBAリストに要求のLBAを追加する */
		list_add(&rcmnd->write_lba_entry,
			&hrdev->rinfo.async_copy_ctx.user_io_write_lba_list);
	}
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
/*P1021386 end*/
/*P1020911 end*/

	/* 擬似デバイスのrequestのアドレスを保持する */
	rcmnd->p_req_rpl = req;
/*P1020951 begin*/
	/* requestの受付時刻を保持する */
	rcmnd->rcount[rcmnd->rpl_id_pair].first_io_issue_time = reception_time;
	rcmnd->rcount[rcmnd->rpl_id_local].first_io_issue_time = reception_time;
/*P1020951 end*/

	/* block層にIOの受付を通知 */
	blk_mq_start_request(req);

	/* IOの受付を独自トレースに記録する */
	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);

	rcmnd->p_rmng_upd_status = HVR_RMNG_UPD_NONE;

	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);

	/* rpl_dev_lock(read) */
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
/*P1020726 begin*/
		/* Write中LBA範囲をリストに登録後にIOエラーが		P1021535
		 * 確定したため、リストから削除してから			P1021535
		 * 擬似デバイスで処理中のIOの数をデクリメントする	P1021535*/
		spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
		hvr_write_lba_list_del(hrdev, rcmnd);			/*P1021535*/
		hvr_dec_p_inprogress_io(hrdev);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
/*P1020726 end*/

/*P1020911 begin*/
		trc_data2.line_num = __LINE__;
		trc_data2.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_RPL_DEV_QUEUE_RQ_INTERR,
				&trc_data2, sizeof(trc_data2));
/*P1020911 end*/
		return (BLK_STS_IOERR);
	}
	rpl_count = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count;

/*P1020992 begin*/
	/* プライマリ側のタイマーのタイムアウト値を設定 */
	rcmnd->rcount[rcmnd->rpl_id_pair].retryout_time =
		reception_time +
		HVR_MSEC_TO_HZ(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_timeout * 100);

	if (rq_direction == READ) {
		rcmnd->p_tm_local_io_to_hz = HVR_MSEC_TO_HZ(
			dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].vol_rd_timeout * 100);
		rcmnd->rcount[rcmnd->rpl_id_local].retryout_time =
			reception_time +
			rcmnd->p_tm_local_io_to_hz *
			(1 + dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].vol_rd_rcount);

	} else {
		rcmnd->p_tm_local_io_to_hz = HVR_MSEC_TO_HZ(
			dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].vol_wr_timeout * 100);
		rcmnd->rcount[rcmnd->rpl_id_local].retryout_time =
			reception_time +
			rcmnd->p_tm_local_io_to_hz *
			(1 + dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].vol_wr_rcount);
	}
/*P1020992 end*/

	/* Writeの場合で、
	 * レプリケーション擬似デバイスがsync or syncing状態かつ
	 * 自己整合性回復機能がONの場合はdirty領域の更新要否判定する
	 */
/*P1010553 begin*/
	if ((hvr_is_req_private(req) == 0) &&			/*P1020726*/
	    rq_direction == WRITE &&				/*P1020726*/
	    (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status == HVR_RPL_STATE_SYNC ||	/*P1020726*//*P1021130*/
	     dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status == HVR_RPL_STATE_SYNCING) &&	/*P1021130*/
	    /*01-02は無条件で自己整合性機能が有効のため判定をコメントアウト*/	/*P1020786*/
//	    hrdev->rinfo.control_opt.self_recv == HVR_REPLI_CONTROL_OPT_ON &&	/*P1020786*/
	    rpl_count == 2) {					/*P1020726*/
//	dirty書き込み完了後のユーザIO書き込みでrequset解放されていて
//	OSパニックすることがあるのでSEIR4では暫定的に以下判定とする
//	  →01-02でdirtyレコードの書き込みを有効化する		/*P1020726*/
//	if (0) {						/*P1020726*/
/*P1010553 end*/
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		
		spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
		spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);
		
		/* 今回のWrite範囲がdirtyとして反映済みの領域であるかを判定する
		   既にDirtyとした領域であればDirty領域の更新無しにIOを発行できる */
		rc = hvr_determine_dirty_write_action(		/*P1020824*/
			hrdev,
			rcmnd->sector,				/*P1020786*/
			rcmnd->nr_sectors);			/*P1020786*/

		switch (rc) {
		case HVR_RC_NO_NEED_UPDATE_DIRTY:		/*P1020824*/
			/* 即時発行可能であれば、発行中のrcmndとして	P1020786
			 * dirty_mng構造体にrcmndを登録し、Writeを	P1020786
			 * 発行する				P1020786
			 */					/*P1020786*/
			/* IO処理中リストにrcmndを登録する */		/*P1020830*/
			list_add(&rcmnd->entry,				/*P1020830*/
				&hrdev->rinfo.rcmnd_in_progress);	/*P1020830*/
/*P1021386 delete*/

			/*Hitしたdrty_mngにrcmndを登録し、LRU順を更新*/	/*P1020786*/
			hvr_insert_rcmnd_to_dirty_mng(hrdev, rcmnd);	/*P1020786*/
			break;
		case HVR_RC_WAIT_COMPLETION_OF_DIRTY:		/*P1020824*/
			/* 他のWriteによりディスクへ最新のdirty領域を更新中なので完了まで待つ */
			/* 判定した最新のdirty領域のseqnoを記憶し	P1020815
			 * 更新されたdirty領域のseqnoが記憶したseqno以上であれば	P1020815
			 * IOを発行してよい判断する		P1020815
			 */					/*P1020815*/
			rcmnd->dirty_update_seqno = 		/*P1020815*/
				hrdev->rinfo.dirty_areas->next_dirty_iobuf.seqno;	/*P1020815*//*P1020824*/
			list_add(&rcmnd->entry, &hrdev->rinfo.rcmnd_wait_update_mrmng_list);
/*P1021386 delete*/

			rcmnd->p_rmng_upd_status |= HVR_RMNG_UPD_DIRTY;
			rcmnd->p_rmng_upd_status |= HVR_RMNG_UPD_ISSUE_IO_AFTER_UPD;
			/* 管理領域更新フラグON */					/*P1021068*/
			rcmnd->p_req_refcount |= HVR_RCMND_REQ_RCNT_ST_UPDATE_MRMNG;	/*P1021068*/
			/* dirty更新完了待ちのrcmndとして 	P1020786
			 * dirty_mng構造体にrcmndを登録する 	P1020786
			 */					/*P1020786*/
			hvr_insert_rcmnd_to_dirty_mng(hrdev, rcmnd);	/*P1020786*/
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);	/*P1020811*/
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);	/*P1020811*/

/*P1020911 begin*/
			trc_data1.line_num = __LINE__;
			hvr_repl_trc(hrdev, HVR_T_RPL_DEV_QUEUE_RQ_RET, 
				&trc_data1, sizeof(trc_data1));
/*P1020911 end*/

			return BLK_STS_OK;			/*P1020811*/
		case HVR_RC_UPDATE_DIRTY_BEFORE_IO:		/*P1020824*/
			/* 自分のIOによりメモリ上のDirty領域を更新しディスクに反映する */
			list_add(&rcmnd->entry,			/*P1020827*/
				&hrdev->rinfo.rcmnd_self_update_mrmng_list);	/*P1020827*/
/*P1021386 delete*/

			/*rcmdをdirty_mng構造体と最新面のdirty領域に追加する*/	/*P1020786*/
			hvr_update_dirty_area_and_mng(hrdev, rcmnd);	/*P1020786*/

			/* 更新予定のdirty領域のseqnoを記憶し	P1020815
			 * 更新されたdirty領域のseqnoが記憶したseqno以上であれば	P1020815
			 * IOを発行してよい判断する		P1020815
			 */					/*P1020815*/
			rcmnd->dirty_update_seqno = 		/*P1020815*/
				hrdev->rinfo.dirty_areas->next_dirty_iobuf.seqno;	/*P1020815*//*P1020824*/
			/* dirty領域の更新が必要なので先にDirty領域の更新をさせる */
			rcmnd->p_rmng_upd_status |= HVR_RMNG_UPD_DIRTY;
			rcmnd->p_rmng_upd_status |= HVR_RMNG_UPD_ISSUE_IO_AFTER_UPD;
			/* 管理領域更新フラグON */					/*P1021068*/
			rcmnd->p_req_refcount |= HVR_RCMND_REQ_RCNT_ST_UPDATE_MRMNG;	/*P1021068*/
			/* 管理領域の更新およびIO発行をする */	/*P1020786*/
			queue_work(base->workqueue, &hrdev->p_update_rplmng_work);	/*P1020786*/
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);	/*P1020811*/
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);	/*P1020811*/

/*P1020911 begin*/
			trc_data1.line_num = __LINE__;
			hvr_repl_trc(hrdev, HVR_T_RPL_DEV_QUEUE_RQ_RET, 
				&trc_data1, sizeof(trc_data1));
/*P1020911 end*/

			return BLK_STS_OK;			/*P1020811*/
		default:
			/* 内部エラー(あり得ない) */
			trc_data2.line_num = __LINE__;
			trc_data2.rc = 0;			/*P1020911*/
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_RPL_DEV_QUEUE_RQ_INTERR,
					&trc_data2, sizeof(trc_data2));
			rcmnd->rcmnd_refcount = 0;
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
			/* Write中LBA範囲をリストに登録後にIOエラーが		P1021535
			 * 確定したため、リストから削除してから			P1021535
			 * 擬似デバイスで処理中のIOの数をデクリメントする *//*P1020726*//*P1021535*/
			hvr_write_lba_list_del(hrdev, rcmnd);			/*P1021535*/
			hvr_dec_p_inprogress_io(hrdev);			    /*P1020726*/
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
			/* rcmndを強制的に解放する
			 * 本分岐処理が実行された場合、
			 * 本関数以外でrcmndを参照していないため、refcountを0に設定しても問題無い*/
			queue_work(base->workqueue, &rcmnd->rcmnd_free_work);
		
			return BLK_STS_IOERR;
		}
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);	/*P1010548*/
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);	/*P1010548*/

	} else if ((hvr_is_req_private(req) == 0) &&
		   rq_direction == WRITE && 
		   dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].control_opt.	/*P1021040*/
			diff_sync == HVR_REPLI_CONTROL_OPT_ON && 	/*P1021040*/
/*P1021217 begin*/
		   dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status == HVR_RPL_STATE_STALE &&
		   dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].all_data_unmatch_flag !=
		   		HVR_RPL_UNMATCH_ON) {
/*P1021217 end*/
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);

		spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
		spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);

		/* stale状態の場合は差分ビットマップの更新の要否を判定する */
		/* (全面不一致フラグがONの場合は本ブロックに到達しないため更新不要) */	/*P1021217*/
		rc = hvr_check_diff_bitmap_update(
			hrdev,
			blk_rq_pos(req),
			blk_rq_sectors(req));
		switch (rc) {
		case HVR_RC_DIFF_NO_UPD:
/*P1021386 delete*/
			break;
		case HVR_RC_DIFF_UPD_AFTER_IO:
			/* 他のWriteによりボリュームへの差分ビットマップ領域を更新中なので完了まで待つ */
			list_add(&rcmnd->entry, &hrdev->rinfo.rcmnd_wait_update_mrmng_list);
/*P1021386 delete*/

			/* 先に差分ビットマップを更新させる */
			rcmnd->p_rmng_upd_status |= HVR_RMNG_UPD_DIFF_BITMAP;	/*P1010450*/
			rcmnd->p_rmng_upd_status |= HVR_RMNG_UPD_ISSUE_IO_AFTER_UPD; /*P1010450*/
/*P1021185 begin*/
			/* 管理領域更新 */
			rcmnd->p_req_refcount |= HVR_RCMND_REQ_RCNT_ST_UPDATE_MRMNG;
			
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
			
			trc_data1.line_num = __LINE__;
			hvr_repl_trc(hrdev, HVR_T_RPL_DEV_QUEUE_RQ_RET, 
				&trc_data1, sizeof(trc_data1));
			
			return BLK_STS_OK;
/*P1021185 end*/
		case HVR_RC_DIFF_UPD:
			/* 自分のIOによりメモリ上の差分ビットマップを更新しボリュームに反映する */
			rc = hvr_write_diff_bitmap(hrdev ,blk_rq_pos(req),
						   blk_rq_sectors(req));
			list_add(&rcmnd->entry, &hrdev->rinfo.rcmnd_self_update_mrmng_list);
/*P1021386 delete*/

			/* 管理領域の更新およびIO発行処理をスケジュールする */
			queue_work(base->workqueue, &hrdev->p_update_rplmng_work);
			/* 先に差分ビットマップを更新させる */
			rcmnd->p_rmng_upd_status |= HVR_RMNG_UPD_DIFF_BITMAP;	/*P1010450*/
			rcmnd->p_rmng_upd_status |= HVR_RMNG_UPD_ISSUE_IO_AFTER_UPD; /*P1010450*/
/*P1021185 begin*/
			/* 管理領域更新 */
			rcmnd->p_req_refcount |= HVR_RCMND_REQ_RCNT_ST_UPDATE_MRMNG;
			
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
			
			trc_data1.line_num = __LINE__;
			hvr_repl_trc(hrdev, HVR_T_RPL_DEV_QUEUE_RQ_RET, 
				&trc_data1, sizeof(trc_data1));
			
			return BLK_STS_OK;
/*P1021185 end*/
		default:
			/* 内部エラー(あり得ない) */
			trc_data2.line_num = __LINE__;
			trc_data2.rc = 0;			/*P1020911*/
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_RPL_DEV_QUEUE_RQ_INTERR,
					&trc_data2, sizeof(trc_data2));
			rcmnd->rcmnd_refcount = 0;
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
			/* Write中LBA範囲をリストに登録後にIOエラーが		P1021535
			 * 確定したため、リストから削除してから			P1021535
			 * 擬似デバイスで処理中のIOの数をデクリメントする *//*P1020726*//*P1021535*/
			hvr_write_lba_list_del(hrdev, rcmnd);			/*P1021535*/
			hvr_dec_p_inprogress_io(hrdev);				/*P1020726*/
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
			/* rcmndを強制的に解放する
			 * 本分岐処理が実行された場合、
			 * 本関数以外でrcmndを参照していないため、refcountを0に設定しても問題無い*/
			queue_work(base->workqueue, &rcmnd->rcmnd_free_work);

			return BLK_STS_IOERR;
		}
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);	/*P1010548*/
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);	/*P1010548*/

	} else {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		/*P1010548 delete*/
	}

	/* rpl_dev_lock(read) */					/*P1010548*/
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0); /*P1010548*/
	if (rc != 0) {							/*P1010548*/
/*P1020726 begin*/
		/* Write中LBA範囲をリストに登録後にIOエラーが		P1021535
		 * 確定したため、リストから削除してから			P1021535
		 * 擬似デバイスで処理中のIOの数をデクリメントする */	/*P1021535*/
		spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
		hvr_write_lba_list_del(hrdev, rcmnd);			/*P1021535*/
		hvr_dec_p_inprogress_io(hrdev);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
/*P1020726 end*/

/*P1020911 begin*/
		trc_data2.line_num = __LINE__;
		trc_data2.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_RPL_DEV_QUEUE_RQ_INTERR,
				&trc_data2, sizeof(trc_data2));
/*P1020911 end*/
		return (BLK_STS_IOERR);					/*P1010548*/
	}								/*P1010548*/

	if (hvr_is_req_private(req) != 0) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);		/*P1010548*/
		spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);	/*P1010548*/
		spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);	/*P1010548*/

		/* ドライバ内で発行したrequestの場合、セカンダリにのみIOを発行する */
		/* IO処理中リストにrcmndを登録する */
		list_add(&rcmnd->entry, &hrdev->rinfo.rcmnd_in_progress);
/*P1021386 delete*/

		rcmnd->p_req_refcount |= HVR_RCMND_REQ_RCNT_ST_EBS2_IO;

		rcmnd->rcmnd_refcount++;	/* パケット1の送信処理中 */

		rcmnd->ioseq = hrdev->ioseq;

		trc_data1.ioseq = rcmnd->ioseq;			/*P1020911*/

		/* IO発行順シーケンス番号をインクリメントする */
		hrdev->ioseq++;

		/* セカンダリ側ボリュームへIOを発行した事を記録する */	/*P1021055*/
		rcmnd->issue_io[rcmnd->rpl_id_pair] = 1;		/*P1021055*/

		rcmnd->type = HVR_RCMND_TYPE_WRITE;
/*P1020882 begin*/
/*P1020951 TO_P1 delete*/
		/* セカンダリへ発行したIOの完了待ちのタイマーを起動する */
		rcmnd->rcmnd_refcount++;	/* TO_P2起動中 */
		hvr_add_timer(HVR_TM_P_SEC_IODONE, rcmnd);
/*P1020882 end*/

		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		/* セカンダリボリュームへIOを発行するために
		 * rcmndを送信用キューにキューイングする。
		 * また、送信スレッドを起床する。
		 */
		hvr_p_queue_rcmnd_task(rcmnd, HVR_RCMND_TYPE_WRITE);

/*P1021185 delete*/
	} else if (rq_direction == WRITE &&
		   (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status	/*P1010548*//*P1021130*/
		   	== HVR_RPL_STATE_SYNC ||			/*P1010548*//*P1021130*/
		    dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status	/*P1021130*/
		   	== HVR_RPL_STATE_SYNCING) &&			/*P1021130*/
		   rpl_count == 2) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);		/*P1010548*/
		spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);	/*P1010548*/
		spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);	/*P1010548*/

		/* 管理領域の更新が不要な場合(通常Write)
		 * dirtyの書き込み判定で追加していなければ
		 * IO処理中リストにrcmndを登録する */
		if (list_empty(&rcmnd->entry) != 0) {		/*P1020830*/
			list_add(&rcmnd->entry,			/*P1020830*/
				&hrdev->rinfo.rcmnd_in_progress);	/*P1020830*/
/*P1021386 delete*/
		}						/*P1020830*/

		rcmnd->p_req_refcount |= HVR_RCMND_REQ_RCNT_ST_EBS1_IO;
		rcmnd->p_req_refcount |= HVR_RCMND_REQ_RCNT_ST_EBS2_IO;

		rcmnd->rcmnd_refcount++;	/* パケット1の送信処理中 */
		rcmnd->rcmnd_refcount++;	/* EBS1へIO中 */
		rcmnd->ioseq = hrdev->ioseq;

		trc_data1.ioseq = rcmnd->ioseq;			/*P1020911*/

		/* IO発行順シーケンス番号をインクリメントする */
		hrdev->ioseq++;

		hvdev_remote = hvr_get_remote_hvdev(hrdev);	/*P1010450*/
		rcmnd->issue_io[hvdev_remote->rpl_id] = 1;	/*P1010450*/

		rcmnd->type = HVR_RCMND_TYPE_WRITE;

		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		/* セカンダリボリュームへIOを発行するために
		 * rcmndを送信用キューにキューイングする。
		 * また、送信スレッドを起床する。
		 */
		hvr_p_queue_rcmnd_task(rcmnd, HVR_RCMND_TYPE_WRITE);

		spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);

/*P1020951 TO_P1 delete*/
		
		rcmnd->rcmnd_refcount++;	/* TO_P2起動中 */
		/* セカンダリへ発行したIOの完了待ちのタイマーを起動する */
		hvr_add_timer(HVR_TM_P_SEC_IODONE, rcmnd);
		
		rcmnd->rcmnd_refcount++;	/* TO_P3起動中 */
		/* ローカルのボリュームのIOの完了のタイマーを起動する */
		hvr_add_timer(HVR_TM_P_LOCAL_IO, rcmnd);

		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
		/* EBS1へIOを発行する */
/*P1021245 begin*/
		rc = hvr_clone_req_and_issue_local(hrdev, req, rcmnd);
		/* requestの発行に失敗した場合はリトライアウト処理をする */
		if (rc != 0) {
			/* リトライアウト処理のためにここでhvr_retryout_local_rq()を直接呼び出すと、
			 * 「block層への擬似デバイスのIO発行処理完了の報告(queue_rq()のreturn)」よりも
			 * 「block層への擬似デバイスのIO完了報告(blk_mq_complete_request())」の方が
			 * 先になってしまう。遅延実行させることでこれを防止する。*/
			queue_work(base->workqueue, &rcmnd->p_req_force_err_work);
			trc_data1.line_num = __LINE__;
			hvr_repl_trc(hrdev, HVR_T_RPL_DEV_QUEUE_RQ_RET, &trc_data1, sizeof(trc_data1));
			return BLK_STS_OK;
		}
/*P1021245 end*/
	} else {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);		/*P1010548*/
		spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);	/*P1010548*/
		spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);	/*P1010548*/

		/* Read,または1ボリューム構成でのWriteの場合(管理領域の更新不要) */
		/* IO処理中リストにrcmndを登録する */
		list_add(&rcmnd->entry, &hrdev->rinfo.rcmnd_in_progress);
/*P1021386 delete*/
		/* IO発行順シーケンス番号の設定やインクリメントをせず、
		/  ioseqの管理外で要求。このI/Oは自ホストのみで完結するため、
		/  online-secondary側に通信せずお互いが認識する
		/  完了済みシーケンス番号がズレてしまうため */
		// rcmnd->ioseq = hrdev->ioseq;
		// hrdev->ioseq++;
		rcmnd->ioseq_no_use = HVR_RCMND_IOSEQ_NO_USE;

		rcmnd->p_req_refcount |= HVR_RCMND_REQ_RCNT_ST_EBS1_IO;
		
/*P1020951 TO_P1 delete*/

		rcmnd->rcmnd_refcount++;	/* TO_P3起動中 */
		/* ローカルのボリュームのIOの完了のタイマーを起動する */
		hvr_add_timer(HVR_TM_P_LOCAL_IO, rcmnd);
		
		rcmnd->rcmnd_refcount++;	/* EBS1へIO中 */

		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);

		/* EBS1へIOを発行する */
/*P1021245 begin*/
		rc = hvr_clone_req_and_issue_local(hrdev, req, rcmnd);
		/* requestの発行に失敗した場合はリトライアウト処理をする */
		if (rc != 0) {
			/* リトライアウト処理のためにここでhvr_retryout_local_rq()を直接呼び出すと、
			 * 「block層への擬似デバイスのIO発行処理完了の報告(queue_rq()のreturn)」よりも
			 * 「block層への擬似デバイスのIO完了報告(blk_mq_complete_request())」の方が
			 * 先になってしまう。遅延実行させることでこれを防止する。*/
			queue_work(base->workqueue, &rcmnd->p_req_force_err_work);
			trc_data1.line_num = __LINE__;
			hvr_repl_trc(hrdev, HVR_T_RPL_DEV_QUEUE_RQ_RET, &trc_data1, sizeof(trc_data1));
			return BLK_STS_OK;
		}
/*P1021245 end*/
	}

/*P1020911 begin*/
	trc_data1.line_num = __LINE__;
	hvr_repl_trc(hrdev, HVR_T_RPL_DEV_QUEUE_RQ_RET, &trc_data1, sizeof(trc_data1));
/*P1020911 end*/
	
	return BLK_STS_OK;
}

/*# *******************************************************************
ローカル側ボリュームへのIO発行(遅延実行用)

返り値
 0	:	IO発行に成功
 0以外	:	IO発行に失敗

ロック
 必須条件:	無し
 確保解放:	
 解放確保:	hrdev->hrdev_lock, rpl_cmnd->cmnd_lock
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本関数は、ローカル側ボリュームへの管理領域IOのiodoneから呼び出すこと。
**********************************************************************/
void hvr_issue_write_local_work(struct work_struct *work)
{
	struct hvr_rpl_cmnd *rcmnd;
	struct hvr_rpl_device *hrdev;
	struct hvr_base		*base;				/*P1010548*/
	struct hvr_dsm_rdev	*dsm_rdev;			/*P1010548*/
	struct hvr_vol_device *hvdev_remote;	/* remoteボリュームのvdev */	/*P1010450*/

	int id_remote;
	int			rc;				/*P1010548*/
	int rpl_timeout;					/*P1021043*/

	unsigned long irq_rcmnd;
	unsigned long irq_rdev;

	struct hvr_t_issue_write_local_work_err trc_data1;

	rcmnd = container_of(work, struct hvr_rpl_cmnd, p_local_write_work);
	hrdev = rcmnd->hrdev;
	base = hvr_get_hvr_base();				/*P1010548*/

	/* 管理領域の更新が完了しているため、本関数の処理は
	 * 管理領域が不要な場合のWrite時の処理(hvr_rpl_dev_queue_rq内)と
	 * 以下を除いて同じである。 
	 * P1020951 TO_P1 delete
	 * ② 管理領域へのIOを発行済みのため、p_req_refcountの
	 *    ローカルボリュームの発行フラグと、rcmndの参照カウンタを上げない。
	 */

	/* rpl_dev_lock(read) */				/*P1010548*/
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];	/*P1010548*/
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock,		/*P1010548*/
				HVR_R_LOCK_TIMEOUT, 0);		/*P1010548*/
	if (rc != 0) {						/*P1010548*/
		trc_data1.label = 10;				/*P1010548*/
		trc_data1.hrdev = hrdev;			/*P1010548*/
		trc_data1.rpl_cmnd = rcmnd;			/*P1010548*/
		trc_data1.rc = rc;				/*P1010548*/
		hvr_repl_trc(hrdev, HVR_T_ISSUE_WRITE_LOCAL_WORK_ERR, /*P1010548*/
			     &trc_data1, sizeof(trc_data1));	/*P1010548*/
/* P1021457 begin */
		spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);
		rcmnd->blk_status = BLK_STS_IOERR;
		hvr_try_complete_req(hrdev, rcmnd,
			   HVR_IODONE_TYPE_VOL_LOCAL, irq_rcmnd);
/* P1021457 end */
		return;						/*P1010548*/
	}							/*P1010548*/
	

	/* DIRTY書き込み後の通常WRITEの要求*/			/*P1020786*/
	if ((dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status	/*P1010548*//*P1021130*/
		== HVR_RPL_STATE_SYNC ||			/*P1010548*//*P1021130*/
	     dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status	/*P1021130*/
		== HVR_RPL_STATE_SYNCING) &&			/*P1021130*/
	    dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count	/*P1010548*/
	    	== 2) {						/*P1010548*/
		
		rpl_timeout = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_timeout;	/*P1021043*/

		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);	/*P1010548*/

		/* 管理領域の更新が不要な場合(通常Write)*/
		spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
		/* hvr_rpl_dev_queue_rq内と異なりrcmndが参照される可能性があるため、
		 * 先にcmnd_lockを確保する。 */
		spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);

//		/* IO処理中リストにrcmndを登録する */
//		list_add(&rcmnd->entry, &hrdev->rinfo.rcmnd_in_progress);

		/* ②のため、ここでp_req_refcountへ
		 * ローカルボリュームへのIO発行フラグを設定しない */
/* P1020820 begin */
		if ((rcmnd->p_req_refcount &
			HVR_RCMND_REQ_RCNT_ST_EBS2_IO) == 0){
			rcmnd->p_req_refcount |=
				HVR_RCMND_REQ_RCNT_ST_EBS2_IO;
			rcmnd->rcmnd_refcount++;	/* パケット2の送信処理中 */
		}
/* P1020820 end */

		rcmnd->ioseq = hrdev->ioseq;
		
		hvdev_remote = hvr_get_remote_hvdev(hrdev);	/*P1010450*/
		rcmnd->issue_io[hvdev_remote->rpl_id] = 1;	/*P1010450*/

		/* IO発行順シーケンス番号をインクリメントする */
		hrdev->ioseq++;

		rcmnd->type = HVR_RCMND_TYPE_WRITE;
	
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		/* セカンダリボリュームへIOを発行するために
		 * rcmndを送信用キューにキューイングする。
		 * また、送信スレッドを起床する。
		 */
		hvr_p_queue_rcmnd_task(rcmnd, HVR_RCMND_TYPE_WRITE);

		spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);

/*P1021043 begin*/
		/* dirty書き込みが完了した現在の時刻を基準に
		 * セカンダリ側のIO完了待ちのタイムアウト時刻を再設定する。
		 * (プライマリ側関連のタイムアウト時刻はIO受領時刻基準のままにする) */
		rcmnd->rcount[rcmnd->rpl_id_pair].retryout_time = jiffies + HVR_MSEC_TO_HZ(rpl_timeout * 100);
/*P1021043 end*/

		rcmnd->rcmnd_refcount++;	/* TO_P2起動中 */
		/* セカンダリへ発行したIOの完了待ちのタイマーを起動する */
		hvr_add_timer(HVR_TM_P_SEC_IODONE, rcmnd);

		rcmnd->rcmnd_refcount++;	/* TO_P3起動中 */
		/* ローカルのボリュームのIOの完了のタイマーを起動する */
		hvr_add_timer(HVR_TM_P_LOCAL_IO, rcmnd);

		/* ②のため、ここでrcmndの参照カウンタをインクリメントしない */

		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
		/* EBS1へIOを発行する */
/*P1021245 begin*/
		rc = hvr_clone_req_and_issue_local(hrdev, rcmnd->p_req_rpl, rcmnd);
		/* requestの発行に失敗した場合はリトライアウト処理をする */
		if (rc != 0) {
			trc_data1.label = 15;
			trc_data1.hrdev = hrdev;
			trc_data1.rpl_cmnd = rcmnd;
			trc_data1.rc = rc;
			hvr_repl_trc(hrdev, HVR_T_ISSUE_WRITE_LOCAL_WORK_ERR,
				     &trc_data1, sizeof(trc_data1));
			spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
			spin_lock(&rcmnd->cmnd_lock);
			hvr_retryout_local_rq(BLK_STS_IOERR, hrdev, rcmnd, irq_rdev);
			return;
		}
/*P1021245 end*/
/*P1010548 begin*/
	} else {
		/* stale状態のため、EBS1側にしかIO発行しない場合 */
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		
		spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
		spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);

		/* IO発行順シーケンス番号の設定やインクリメントをせず、
		/  ioseqの管理外で要求。このI/Oは自ホストのみで完結するため、
		/  online-secondary側に通信せずお互いが認識する
		/  完了済みシーケンス番号がズレてしまうため */
		rcmnd->ioseq_no_use = HVR_RCMND_IOSEQ_NO_USE;  	    /*P1010553*/

		/* ②のため、p_req_refcountへ
		 * ローカルボリュームへのIO発行フラグを設定しない */
		
		rcmnd->rcmnd_refcount++;	/* TO_P3起動中 */
		/* ローカルのボリュームのIOの完了のタイマーを起動する */
		hvr_add_timer(HVR_TM_P_LOCAL_IO, rcmnd);
		/* ②のため、ここでrcmndの参照カウンタをインクリメントしない */

		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);

		/* EBS1へIOを発行する */
/*P1021245 begin*/
		rc = hvr_clone_req_and_issue_local(hrdev, rcmnd->p_req_rpl, rcmnd);
		/* requestの発行に失敗した場合はリトライアウト処理をする */
		if (rc != 0) {
			trc_data1.label = 15;
			trc_data1.hrdev = hrdev;
			trc_data1.rpl_cmnd = rcmnd;
			trc_data1.rc = rc;
			hvr_repl_trc(hrdev, HVR_T_ISSUE_WRITE_LOCAL_WORK_ERR,
				     &trc_data1, sizeof(trc_data1));
			spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
			spin_lock(&rcmnd->cmnd_lock);
			hvr_retryout_local_rq(BLK_STS_IOERR, hrdev, rcmnd, irq_rdev);
			return;
		}
/*P1021245 end*/
	}
/*P1010548 end*/
}

/*# *******************************************************************
自ノードのEBSへのIO発行

返り値
 0	 :	IO発行に成功
 -ENODEV :	ローカルボリュームのvdevが存在しない(IO発行不可)
 -ENOMEM :	メモリ不足によりIO発行不可
 -EINVAL :	パーティションの範囲外にIOを発行しようとした(IO発行不可)
 -EIO    :	hvr_insert_cloned_request()の失敗によりIO発行に失敗
 
ロック
 必須条件:	無し
 確保解放:	
 解放確保:	hrdev->hrdev_lock, rpl_cmnd->cmnd_lock
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_clone_req_and_issue_local(
	struct hvr_rpl_device *hrdev,		/* 発行元のhvr_rpl_device構造体 */
	struct request *req_rpl,		/* 複製元のrequest構造体 */
	struct hvr_rpl_cmnd *rpl_cmnd)
{
	int rc;
	blk_status_t ret;
	struct request_queue *rq;	/* ローカルボリュームのrequest queue*/
	struct hvr_vol_device *hvdev;	/* ローカルボリュームのvdev */
	struct hvr_nvme_device *hndev; 				/*P1021245*/
	struct request *req_clone;	/* ローカルボリュームのrequest */
	int acc_status;

	unsigned long now;		/* 現在時刻(jiffies) */	/*P1021305*/
	unsigned long remaning;		/* NVMe Controller Reset完了待ちの残り時間 *//*P1021305*/
	unsigned long timeout;		/* NVMe Controller Reset完了待ちのタイムアウト時間 *//*P1021305*/

	unsigned long irq;
	int rq_direction;		/* 複製元のrequestのIO方向 */
	
	struct hvr_t_clone_req_and_try_issue_err trc_data1;
	struct hvr_t_clone_req_and_try_issue trc_data2;
	
	rq_direction = rq_data_dir(req_rpl);
	
	/* 発行先となるローカルボリュームのvdevを取得する */
	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	hvdev = hvr_get_local_hvdev(hrdev);
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
	if (hvdev == NULL) {
		trc_data1.label = 10;
		trc_data1.hrdev = hrdev;
		trc_data1.req = req_rpl;
		trc_data1.rpl_cmnd = rpl_cmnd;
		trc_data1.hvdev = NULL;
		trc_data1.rc = 0;
		hvr_repl_trc(hrdev, HVR_T_CLONE_REQ_AND_TRY_ISSUE_ERR,	/*P1021205*/
			     &trc_data1, sizeof(trc_data1));
		return -ENODEV;
	}

/*P1021245 begin*/
	hndev = hvdev->hndev;

	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	/* IO発行不可の状態となっている場合、IOエラーとする */
	rc = hvr_check_ioerr_by_nodsm(hrdev, req_rpl);
	if (rc != 0) {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		trc_data1.label = 13;
		trc_data1.hrdev = hrdev;
		trc_data1.req = req_rpl;
		trc_data1.rpl_cmnd = rpl_cmnd;
		trc_data1.hvdev = NULL;
		trc_data1.rc = 0;
		hvr_repl_trc(hvdev->hrdev, HVR_T_CLONE_REQ_AND_TRY_ISSUE_ERR,
			     &trc_data1, sizeof(trc_data1));
		return -EIO;
	}

	/* IOエラーにする擬似デバイス以外でリセット処理中
	 * リセット完了まで待機する
	 */
	if (hrdev->in_force_reset != 0) {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		trc_data1.label = 15;
		trc_data1.hrdev = hrdev;
		trc_data1.req = req_rpl;
		trc_data1.rpl_cmnd = rpl_cmnd;
		trc_data1.hvdev = NULL;
		trc_data1.rc = 0;
		hvr_repl_trc(hvdev->hrdev, HVR_T_CLONE_REQ_AND_TRY_ISSUE_ERR,
			     &trc_data1, sizeof(trc_data1));
		/* リセット中のため新規のrequestの取得不可
		 * リセット完了まで待機する */
/*P1021305 begin*/
		now = jiffies;
 		if ((rpl_cmnd->p_tm_local_io_status == HVR_TM_STS_ACTIVE) &&
		    (time_before(now, rpl_cmnd->p_tm_local_io_timer.expires) != 0)) {
			/* プライマリIOのタイムアウトまでの残り時間の90%をタイムアウト時刻にする */
			timeout = ((rpl_cmnd->p_tm_local_io_timer.expires - now) / 10) * 9;
			remaning = hvr_wait_for_completion_nvme_reset_timeout(&hndev->reset_comp_wait, hndev, timeout);
		} else {
			/* タイマが動作していない場合は通常あり得ないため、
			 * IOエラーにする */
			remaning = 0;
		}
		if (remaning == 0) {
			/* リセットが完了していないためIO発行不可 */
			trc_data1.label = 17;
			hvr_repl_trc(hvdev->hrdev, HVR_T_CLONE_REQ_AND_TRY_ISSUE_ERR,
			     &trc_data1, sizeof(trc_data1));
			return -EIO;
		}
/*P1021305 end*/
		spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	}
	hrdev->p_localreq_allocated++;
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

	
/*P1021245 end*/

	rq = hvdev->rq;

	/* ローカルのボリュームに発行するrequestを確保する */
	/* IOエラー時などにNVMeドライバが内部でリトライすることを	P1020951
	 * 防ぐため、リトライ禁止フラグ(REQ_FAILFAST_*)を設定する	P1020951*/
	req_clone = hvr_alloc_request_and_check_status(		/*P1021245*/
			rq,
			req_rpl->cmd_flags | REQ_NOMERGE | HVR_REQ_FAILFAST,	/*P1021044*/
			0,					/*P1021245*/
			hrdev,					/*P1021245*/
			1);					/*P1021245*/
	if (IS_ERR(req_clone)) {
		trc_data1.label = 20;
		trc_data1.hrdev = hrdev;
		trc_data1.req = req_rpl;
		trc_data1.rpl_cmnd = rpl_cmnd;
		trc_data1.hvdev = hvdev;
		hvr_repl_trc(hvdev->hrdev, HVR_T_CLONE_REQ_AND_TRY_ISSUE_ERR,
			     &trc_data1, sizeof(trc_data1));
		return -ENOMEM;
	}
	
	req_clone->bio = NULL;
	req_clone->biotail = NULL;
	
	/* requestのクローンを作成する */
	rc = hvr_rq_prep_clone(req_clone, 
				req_rpl,
				NULL,
				GFP_NOIO,
				hvr_setup_clone_rq_bio,
				rpl_cmnd);
	if (rc < 0) {
		trc_data1.label = 20;
		trc_data1.hrdev = hrdev;
		trc_data1.req = req_rpl;
		trc_data1.rpl_cmnd = rpl_cmnd;
		trc_data1.hvdev = hvdev;
		trc_data1.rc = rc;
		hvr_repl_trc(hvdev->hrdev, HVR_T_CLONE_REQ_AND_TRY_ISSUE_ERR,
			     &trc_data1, sizeof(trc_data1));
		/* IO発行不可のためrequestを解放する */
		/* hvr_rq_prep_clone()は失敗時にbioを解放するため、bioの解放処理は不要 */
		hvr_mq_free_request(req_clone);
		hvr_dec_p_localreq_allocated(hrdev);		/*P1021245*/
		return -ENOMEM;
	}
	
	/* IO完了時に必要な情報を設定する */
	req_clone->end_io = hvr_end_p_local_rq;
	req_clone->end_io_data = rpl_cmnd;

	/* Block層が監視するIOタイムアウトを無効化することで、	 	  P1020951
	 * NVMeドライバでIOタイムアウトを制御させないようにする		  P1020951*/
	req_clone->timeout = HVR_BLK_NO_TIMEOUT_VALUE;			/*P1020951*//*P1020997*/

/*P1010126 begin*/
	/* 種別がパーティションであれば、IO開始位置に
	 * パーティション先頭オフセットを加算する
	 */
	if (hvdev->device_type == HVR_DEVICE_TYPE_PARTITION) {
		req_clone->__sector = 
			req_clone->__sector + 
			hvdev->part_sec_start;
		
		/* IO開始位置がパーティションの範囲外であればIOエラー */
		if ((hvdev->part_sec_start + hvdev->part_sec_size) < 
			req_clone->__sector)  {
			pr_err("hvrdl: invalid sector rc = %lld,%lld,%lld\n",
				hvdev->part_sec_start, 
				hvdev->part_sec_size, 
				req_clone->__sector);
			trc_data1.label = 30;
			trc_data1.hrdev = hrdev;
			trc_data1.req = req_rpl;
			trc_data1.rpl_cmnd = rpl_cmnd;
			trc_data1.hvdev = hvdev;
			trc_data1.rc = BLK_STS_IOERR;
			hvr_repl_trc(hvdev->hrdev, 
				     HVR_T_CLONE_REQ_AND_TRY_ISSUE_ERR,
				     &trc_data1, sizeof(trc_data1));
			hvr_rq_unprep_clone(req_clone);
			hvr_mq_free_request(req_clone);
			hvr_dec_p_localreq_allocated(hrdev);	/*P1021245*/
			return -EINVAL;
		}
	}
/*P1010126 end*/
	
	spin_lock_irqsave(&rpl_cmnd->cmnd_lock, irq);
	/* FIXME: rpl_cmnd->issue_io は
	   リモート側とローカル側の分をcmnd_lock内でまとめて更新しなければならない。*/
	rpl_cmnd->req_local = req_clone;
	rpl_cmnd->issue_io[hvdev->rpl_id] = 1;

/*P1021044 begin*/
	/* 擬似デバイス経由によるEBS1へのIOのリトライ専用関数を設定する */
	rpl_cmnd->retry_fn = hvr_retry_io_local_rplio;
	
	/* リトライ時に再設定するためIO長とLBAを保持する */
	rpl_cmnd->__data_len = req_clone->__data_len;
	rpl_cmnd->__sector = req_clone->__sector;
	rpl_cmnd->cmd_flags = req_clone->cmd_flags;		/*P1021245*/
/*P1021044 end*/
	spin_unlock_irqrestore(&rpl_cmnd->cmnd_lock, irq);

	/* 複製したrequestをキューに入れて発行する */
	ret = hvr_insert_cloned_request(req_clone);
	switch (ret) {
	case BLK_STS_OK:
		break;
	default:
		trc_data1.label = 40;			/*P1010126*/
		trc_data1.hrdev = hrdev;
		trc_data1.req = req_rpl;
		trc_data1.rpl_cmnd = rpl_cmnd;
		trc_data1.hvdev = hvdev;
		trc_data1.rc = ret;
		hvr_repl_trc(hvdev->hrdev, HVR_T_CLONE_REQ_AND_TRY_ISSUE_ERR,
			     &trc_data1, sizeof(trc_data1));
		hvr_rq_unprep_clone(req_clone);
		hvr_mq_free_request(req_clone);
		hvr_dec_p_localreq_allocated(hrdev);		/*P1021245*/
		return -EIO;
	}

	hvr_dec_p_localreq_allocated(hrdev);			/*P1021245*/

/*P1020843 begin*/
	trc_data2.hrdev = hrdev;
	trc_data2.hvdev = hvdev;
	trc_data2.rpl_cmnd = rpl_cmnd;
	trc_data2.req = req_rpl;
	trc_data2.clone_req = req_clone;
/*P1020843 end*/
	hvr_repl_trc(hvdev->hrdev, HVR_T_CLONE_REQ_AND_TRY_ISSUE,	/*P1010118*/
			&trc_data2, sizeof(trc_data2));			/*P1010118*/

	return 0;
}

/*P1021044 delete hvr_setup_request_for_retry()*/
/*# *******************************************************************
指定したWrite範囲をdirty部位として、dirty領域更新が必要かどうかを判定する
 
返り値
 HVR_RC_NO_NEED_UPDATE_DIRTY:		dirty領域の更新無しにI/Oを発行可能		P1020726 P1020824
 HVR_RC_WAIT_COMPLETION_OF_DIRTY:	dirty領域を更新中のI/Oの完了後に発行可能	P1020726 P1020824
 HVR_RC_UPDATE_DIRTY_BEFORE_IO:		dirty領域更新が必要				P1020726 P1020824

ロック
 必須条件:	hrdev_lock、cmnd_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

注意事項
 HVR_RC_NO_NEED_UPDATE_DIRTYやHVR_RC_WAIT_COMPLETION_OF_DIRTYの場合は、	P1020824
 hrdev_lockを保持したまま(アトミックに)write範囲をdirtyレコードに
 登録しなければならない。
 アンロックするとその間にhvr_dirty_mng_shrink(縮小処理)が動作して
 レコードが削除される可能性がある

**********************************************************************/
int hvr_determine_dirty_write_action(				/*P1020824*/
	struct hvr_rpl_device *hrdev,	/* i  : Write先のhrdev構造体 */
	unsigned long long lba,		/* i  : Writeの先頭LBA */
	unsigned long long sectors)	/* i  : 512B単位のWrite長	P1020824
					 *      (dirtyレコード上の長さ	P1020824
					 *       単位128kBとは異なる) */	/*P1020824*/
{
	struct hvr_dirty_areas *dareas;
	int rc;
	
	
	rc = 0;
	
	dareas = hrdev->rinfo.dirty_areas;
	
/* P1020818 begin */
	rc = hvr_check_write_part_all_dirty(			/*P1020824*/
		lba, sectors, &dareas->next_dirty_iobuf);	/*P1020824*/
	if (rc != 0) {
		/* マスタに含まれていない 
		 * マスタに含まれない、ということは自分のdirtyレコードは
		 * 仮に今ディスクに反映済だったとしても
		 * 次回の管理領域更新によって消去される。
		 * ここで、再度書き込みを要求する
		 */
		return HVR_RC_UPDATE_DIRTY_BEFORE_IO;		/*P1020824*/
	}

	rc = hvr_check_write_part_all_dirty(			/*P1020824*/
		lba, sectors, &dareas->dirty_on_vol);		/*P1020824*/
	if (rc != 0) {
		/* マスタに含まれるが、ディスク上に反映されていない。
		 *  => ディスクへの反映を待つ
		 */
		return HVR_RC_WAIT_COMPLETION_OF_DIRTY;		/*P1020824*/
	}

	/* マスタ(次の最新面)とディスクの双方に含まれているため、
	 * すぐ発行して良い。
	 */
	return HVR_RC_NO_NEED_UPDATE_DIRTY;	/*P1020824*/
/* P1020818 begin */
}

/*# *******************************************************************
指定したWrite範囲がdirtyレコード領域に全て含まれるかどうかを判定する
 
返り値
 0: 全て含む
 1: 全ては含んでいない

ロック
 必須条件:	hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_check_write_part_all_dirty(
	unsigned long long write_lba,			/* i  : Writeの先頭LBA 
							 *      (block単位)
							 */
	unsigned long long write_bsize,			/* i  : Writeのサイズ
							 *      (block単位)
							 */
	struct hvr_dirty_record_area *darea)		/* i  : 判定対象のdirty
							 *	レコード領域
							 */ 
{
	unsigned long long	dc_blk_start_lba;
	unsigned long long	dc_blk_end_lba;
	unsigned long long	dc_blk_length;
	int 			i;


	for (i = 0; i < darea->record_num; i++) {
		/* dirtyレコードのdirty部位開始位置情報を
		 * 1ブロック512バイトの単位のLBAに変換する 
		 */
		HVR_DIRTYLBA_CONV_TO_BLKLBA(
			darea->dirty_record[i].lba, dc_blk_start_lba);
		HVR_DIRTYLEN_CONV_TO_BLKLEN(
			darea->dirty_record[i].length, dc_blk_length);

		dc_blk_end_lba = dc_blk_start_lba + dc_blk_length;
		/* キャッシュに全て含むか判定する */
		if (HVR_INCLUDE_WRITE_PART(write_lba, 
			(write_lba + write_bsize), 
			dc_blk_start_lba, dc_blk_end_lba) != 0) {
			return (0);
		}
	}
	return (1);
}


/*# *******************************************************************
dirtyレコードに記録する
 
返り値
 なし

ロック
 必須条件:	hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
void hvr_set_dirty_area(
		unsigned long long write_lba,	/* Writeの先頭LBA(block単位) */ 
		unsigned long long write_bsize,	/* Writeのサイズ(block単位) */
		struct hvr_dirty_record *drecord) /*書き込み先のdirtyレコード*/
{
	/* LBAを1ブロック128KBの単位に変換して記録する */
	HVR_BLKLBA_CONV_TO_DIRTYLBA(write_lba, drecord->lba);
	/* サイズを1ブロック128KBの単位に変換する */
	HVR_BLKLEN_CONV_TO_DIRTYLEN(write_bsize, drecord->length);
}

/*P1020786 begin */
/*# *******************************************************************
指定したrcmdからdirty_mng構造体と最新面のdirty領域を更新する
 
返り値
 0:	成功

ロック
 必須条件:	hrdev_lock、cmnd_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_update_dirty_area_and_mng(
	struct hvr_rpl_device *hrdev,			/* i  : 差分管理の対象となる
							 *	hrdev構造体 
							 */
	struct hvr_rpl_cmnd *rcmnd)			/* i  : 差分管理の対象となる 
							 *	rcmnd構造体 
							 */
{
	struct hvr_rinfo		*rinfo;
	struct hvr_dirty_mng	 	*dirty_mng;
	struct hvr_dirty_record 	*drec;
	struct list_head		*list_next;
	unsigned long long		dirty_length;
	int				indx;
	int				rc;


	rinfo = &hrdev->rinfo;

	/* dirty_mng構造体のリストを更新する */
	hvr_dirty_mng_update_rcmnd(hrdev, rcmnd, NULL);

	/* dirty総量が上限を超えているかチェックする */
	rc = hvr_check_exceed_dirty_limit(hrdev);

	/* 上限を超えていたら上限以下になるようにdirty_mngを作り直す */
	if (rc == 1) {
		hvr_dirty_mng_shrink(hrdev);
	}

	/* dirty_mng構造体の内容を最新のdirtyレコード領域に反映する */
	drec = rinfo->dirty_areas->next_dirty_iobuf.dirty_record;	/*P1020824*/
	indx = 0;

	list_next = rinfo->dirty_lba_head.next;
	while (list_next != &rinfo->dirty_lba_head) {
		dirty_mng = list_entry(list_next, 
					struct hvr_dirty_mng,
					dirty_lba_list);

		/* LBAを1ブロック128KBの単位に変換する */
		HVR_BLKLBA_CONV_TO_DIRTYLBA(
			dirty_mng->start_lba, drec[indx].lba);

		dirty_length = dirty_mng->end_lba - dirty_mng->start_lba;

		/* サイズを1ブロック128KBの単位に変換する */
		HVR_BLKLEN_CONV_TO_DIRTYLEN(
			dirty_length, drec[indx].length);
		indx++;
		list_next = list_next->next;
	}

	rinfo->dirty_areas->next_dirty_iobuf.seqno++;		/*P1020824*/
	rinfo->dirty_areas->next_dirty_iobuf.record_num = indx;	/*P1020824*/

	return 0;
}
/*P1020786 end */

/*# *******************************************************************
指定したWrite範囲を差分がある領域として差分ビットマップ領域に記録する
 
返り値
 0:	成功
 0以外: 失敗

ロック
 必須条件:	hrdev_lock、cmnd_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_write_diff_bitmap(
	struct hvr_rpl_device *hrdev,			/* i  : 差分管理の対象となる
							 *	hrdev構造体 
							 */
	unsigned long long write_lba,			/* i  : Writeの先頭LBA 
							 *      (block単位)
							 */
	unsigned long long write_bsize)			/* i  : Writeのサイズ
							 *      (block単位)
							 */
{
	struct hvr_rinfo	*rinfo;
	int			i;
	unsigned long		unit_size;
	int			start_bit_off; 
	int			start_byte_off; 
	int			end_bit_off; 
	int			cur_byte_off; 
	int			cur_bit_off; 
	unsigned char		*diff_bm_master;	/* メモリ上の最新の
							 * 差分ビットマップ
							 */
	struct hvr_t_write_diff_bitmap_interr	trc_data1;

	rinfo = &hrdev->rinfo;	
	diff_bm_master = rinfo->diff_bm_info->diff_master.diff_bitmap_area;
	unit_size = rinfo->diff_bm_info->bit_unit_size;

	/* Writeの先頭と終端LBAを差分ビットマップ領域先頭からの
	 * ビットオフセットに変換する
 	*/
	start_bit_off = HVR_LBA_CONV_TO_BITMAP_BIT_OFFSET(
				write_lba, unit_size);
	/* 終端オフセット(end_bit_off)はそのオフセット自身も
	 * 不一致部位に含まれる
	 */
	end_bit_off = HVR_LBA_CONV_TO_BITMAP_BIT_OFFSET(
				(write_lba + write_bsize - 1),
				unit_size);
	start_byte_off = start_bit_off / 8; 

	if (start_byte_off >= rinfo->diff_bm_info->update_bitmap_offset) {
		/* Write先LBAに相当するupdate用差分ビットマップキャッシュ内
		 * のオフセットをもとめる
		 */
		cur_byte_off = 0;
		cur_bit_off  = 0;
	
		diff_bm_master = rinfo->diff_bm_info->diff_master.diff_bitmap_area;

		for (i = start_bit_off; i <= end_bit_off; i++) { 
			cur_bit_off = i % 8;
			cur_byte_off = i / 8;
			cur_byte_off = cur_byte_off -
			    rinfo->diff_bm_info->update_bitmap_offset;

			if (HVR_BITMAP_BIT_IS_ON(
				diff_bm_master[cur_byte_off], cur_bit_off) == 0) {
				/* 新たに不一致となるため不一致部位ビット数を
				 * カウントアップする
				 */
				rinfo->diff_bm_info->pre_use_bit_count++;
				HVR_BITMAP_BIT_SET_ON(
					diff_bm_master[cur_byte_off], 
					cur_bit_off);
/*P1021153 begin*/
				/* 差分書き込み時の開始位置と終了位置を
				 * 求めるために、rinfoに最小値と最大値を覚えてく。
				 * この値は差分の管理領域更新時に初期化する */
				if (cur_byte_off < 
					rinfo->diff_bm_info->
						update_bitmap_start) {
					rinfo->diff_bm_info
						->update_bitmap_start
							= cur_byte_off;
				}
				if (cur_byte_off > 
					rinfo->diff_bm_info->
						update_bitmap_end) {
					rinfo->diff_bm_info
						->update_bitmap_end
							= cur_byte_off;
				}
/*P1021153 end*/
			}

		}

		if (cur_bit_off != 0 && (cur_byte_off >= 
			rinfo->diff_bm_info->update_bitmap_length)) {
			/* 内部エラー
			 * I/Oバッファを越えて不一致部位を書き込んでいる 
		 	 */
			trc_data1.hrdev = hrdev;
			trc_data1.label = 1;
			trc_data1.sector = write_lba;
			trc_data1.nr_sectors = write_bsize;
			trc_data1.cur_bit_off = cur_bit_off;
			trc_data1.cur_byte_off = cur_byte_off;

			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_WRITE_DIFF_BITMAP_INTERR,
				&trc_data1, sizeof(trc_data1));

			return (1);
		}
	} else {
		/* 内部エラー
		 * Write範囲がupdate用キャッシュに収まっていない
		 */
		trc_data1.hrdev = hrdev;
		trc_data1.label = 2;
		trc_data1.sector = write_lba;
		trc_data1.nr_sectors = write_bsize;
		trc_data1.cur_bit_off = start_bit_off;

		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_WRITE_DIFF_BITMAP_INTERR,
			&trc_data1, sizeof(trc_data1));
		return (1);
	}
	return (0);

}


/*# *******************************************************************
指定した差分ビットマップ領域の、			*P1021040*
Writeの範囲で全てのビットがONかどうかを判定する。	*P1021040*
 
返り値
 0: 指定した範囲のビットは全てON			*P1021040*
 1: 指定した範囲のビットはOFFのビットが含まれる		*P1021040*

ロック
 必須条件:	hdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_check_bit_of_bitmap(
	int		start_bit_off,	/* i  : 差分ビットマップ領域内の 
					 *      Write開始ビット位置
					 */
	int		end_bit_off,	/* i  : 差分ビットマップ領域内の
					 *      Write終端ビット位置 (終端
					 *      オフセットもWrite範囲に含まれる)
					 */
	unsigned char	*diff_bitmap_area)	/* i  : 対象の差分ビットマップ
					 	 *      領域
					 	 */
{
	
	int 		i;
	int		cur_byte_off;
	int		cur_bit_off;
	unsigned char	byte;		/*P1021040*/
	
/* P1021040 begin */
	for (i = start_bit_off; i <= end_bit_off; i++) {
		cur_bit_off  = i % 8;
		cur_byte_off = i / 8;
		
		byte = diff_bitmap_area[cur_byte_off];
		
		/* 当該ビットがONであるかを判定する */
		if (HVR_BITMAP_BIT_IS_ON(byte, cur_bit_off) == 0) {
			/* 当該ビットがOFFの場合 */
			return (1);
		}
	}
	
	/* 指定した差分ビットマップ領域内の、
	 * Write範囲のビットが全てONの場合
	 */
	return (0);
	
/* P1021040 end */
}

/* P1020786 begin */
/*# *******************************************************************
Write中およびdirty更新完了待ちのrcmnd構造体をdirty_mng構造体に登録する
 
返り値
 0: 成功
 1: 失敗 (該当するdirty_mngが見つからなかった）

ロック
 必須条件:	hrdev_lock、cmnd_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_insert_rcmnd_to_dirty_mng(
	struct hvr_rpl_device *hrdev,			/* i  : 対象となる
							 *	hrdev構造体 
							 */
	struct hvr_rpl_cmnd *rcmnd)			/* i  : 対象となる 
							 *	rcmnd構造体 
							 */
{
	struct hvr_dirty_mng	 		*dirty_mng;
	struct list_head			*list_next;
	struct list_head			*list_next_next;
	unsigned long long			rcmnd_start_lba;
	unsigned long long			rcmnd_end_lba;
	struct hvr_rinfo			*rinfo;


	rcmnd_start_lba = HVR_ROUND_DOWN(rcmnd->sector,
			(HVR_DIRTY_UNIT_SIZE / HVR_BLKSIZE));
	rcmnd_end_lba = HVR_ROUND_UP(
			(rcmnd->sector + rcmnd->nr_sectors),
			(HVR_DIRTY_UNIT_SIZE / HVR_BLKSIZE));

	rinfo = &hrdev->rinfo;
	list_next = rinfo->dirty_lba_head.next;

	while (list_next != &rinfo->dirty_lba_head) {
		list_next_next = list_next->next;
		dirty_mng = list_entry(list_next, struct hvr_dirty_mng,
						dirty_lba_list);

		/* rcmndのWrite範囲を全て含むdirty_mngにrcmndを登録する */
		if (HVR_INCLUDE_WRITE_PART(rcmnd_start_lba, 
			rcmnd_end_lba, 
			dirty_mng->start_lba, dirty_mng->end_lba) != 0) {
			list_add_tail(&rcmnd->dirty_rcmnd_list, 
					&dirty_mng->dirty_rcmnd_head);

			/* dirty_mngを更新したのでdirty_lru_listの
			 * 先頭に移動する 
			 */
			list_del_init(&dirty_mng->dirty_lru_list);
			list_add(&dirty_mng->dirty_lru_list, 
				&rinfo->dirty_lru_head);
			return (0);
		}

		list_next = list_next_next;
	}

	/* カーネルパニックする */
	panic("KALVxxxx-E Internal Error. errinfo=%s,%d",
		"replication_request", __LINE__);

	return (1);
}
/* P1020786 end */

/*# *******************************************************************
dirty量が上限を超えているかチェックする
 
返り値
 0: 上限を超えていない
 1: 上限を超えている 

ロック
必須条件:	hrdev_lock, rpl_dev_lock(read)
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_check_exceed_dirty_limit(
	struct hvr_rpl_device *hrdev)	/* i  : dirty_mng構造体を管理する
					 *      レプリケーション擬似デバイスの
					 *	hrdev構造体 
					 */
{
	struct list_head		*mng_list_next;
	struct hvr_dirty_mng		*dirty_mng;
	unsigned long long		dirty_sum;
	unsigned long long		self_recv_limit;
	struct hvr_rinfo		*rinfo;
/*P1020734 begin*/
	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	
	
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
/*P1020734 end*/
	rinfo = &hrdev->rinfo;
	dirty_sum = 0;

	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].control_opt.	/*P1020734*/
		self_recv_sz == 0) {				/*P1020734*/
		return (1);
	}

/* P1020786 begin */
	/*01-02では100MB固定*/
//	if (rinfo->control_opt.self_recv_sz == 0) {
//		return (1);
//	}
/* P1020786 end */

	/* dirty総量を求める */
	mng_list_next = rinfo->dirty_lba_head.next;
	while (mng_list_next != 
		&rinfo->dirty_lba_head) {
		dirty_mng = list_entry(mng_list_next, 
					struct hvr_dirty_mng,
					dirty_lba_list);
		dirty_sum += dirty_mng->end_lba - dirty_mng->start_lba;
		mng_list_next = mng_list_next->next;
	}

	self_recv_limit = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].	/*P1020734*/
		control_opt.self_recv_sz * 1024 * 1024 / HVR_BLKSIZE; 

//	self_recv_limit = rinfo->control_opt.self_recv_sz *	/*P1020786*/
	self_recv_limit = 100 *					/*P1020786*/
		1024 * 1024 / HVR_BLKSIZE; 

	/* dirty部位総量が上限を超えている */
	if (dirty_sum > self_recv_limit) {
		return (1);
	}

	return (0);
}


/*# *******************************************************************
dirty領域更新要求からdirty_mng構造体のリストを更新する。
 
返り値
 0: 成功
 1: 失敗

ロック
 必須条件:	hdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hsd_issue_dirty_io(
	struct hvr_rpl_device	*hrdev)
{
//	struct hvr_rpl_cmnd 	*rcmnd;
//	struct hvr_rinfo	*rinfo;
//	int rc;
//	/* dirty_mng構造体のリストを更新する */
//	hvr_dirty_mng_update(hrdev, NULL);
//
////	rinfo->dirty_seqno++;
//
//	/* dirty総量が上限を超えているかチェックする */
//	rc = hvr_check_exceed_dirty_limit(hrdev);
//
//	/* 上限を超えていたら上限以下になるようにdirty_mngを作り直す */
//	if (rc == 1) {
//		hvr_dirty_mng_shrink(hdev);
//	}
//
//	/* dirty_mng構造体の内容を更新先LU側のdirty_cacheに反映する */
//	hdev_r = minfo_mptr->lu_device[issue_mirror_id];
//	drec = hdev_r->minfo.minfo_lu.current_dirty_iobuf->dirty_record;
//	indx = 0;
//
//	list_next = minfo_mptr->dirty_lba_head.next;
//	while (list_next != &minfo_mptr->dirty_lba_head) {
//		dirty_mng = list_entry(list_next, 
//					struct hsdrvl_dirty_mng,
//					dirty_lba_list);
//
//		/* LBAを1ブロック128KBの単位に変換する */
//		HSDRVL_BLKLBA_CONV_TO_DIRTYLBA(
//			dirty_mng->start_lba, drec[indx].lba);
//
//		dirty_length = dirty_mng->end_lba - dirty_mng->start_lba;
//
//		/* サイズを1ブロック128KBの単位に変換する */
//		HSDRVL_BLKLEN_CONV_TO_DIRTYLEN(
//			dirty_length, drec[indx].length);
//		indx++;
//		list_next = list_next->next;
//	}
//
//	hdev_r->minfo.minfo_lu.current_dirty_iobuf->seqno = minfo_mptr->dirty_seqno;
//	hdev_r->minfo.minfo_lu.current_dirty_iobuf->record_num = indx;
//
//	lba = hdev_r->minfo.minfo_lu.mrmng_lba + HSDRVL_MRMNG_DIRTY_OFFSET;

	return (0);
}

/*# *******************************************************************
dirty_mng構造体を更新する
 
返り値
 0: 成功
 1: 失敗

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_dirty_mng_update(
	struct hvr_rpl_device	*hrdev,	/* i  : dirty_mng構造体を管理する
					 *      sdMのhdev構造体 
					 */
	struct list_head	*head)	/* i  : 新たにdirty_mng構造体を取得した
					 *      場合のLRUリストへの挿入先 
					 *      (取得したdirty_mngをheadの後ろ
					 *       に挿入する)
					 */
{
	struct list_head		*rcmnd_list_next;
	struct list_head		*rcmnd_list_next_next;
	struct hvr_rpl_cmnd 		*rcmnd;
	struct hvr_rinfo		*rinfo;


	rinfo = &hrdev->rinfo;

	rcmnd_list_next = rinfo->rcmnd_self_update_mrmng_list.next;

	/* dirty領域更新要求をひとつずつ取得する */
	while (rcmnd_list_next != &rinfo->rcmnd_self_update_mrmng_list) {
		rcmnd_list_next_next = rcmnd_list_next->next;
		rcmnd = list_entry(rcmnd_list_next, struct hvr_rpl_cmnd,
						entry);		/*P1020827*/

		/* 取得したrcmndでdirty_mng構造体を更新する */	/*P1020786*/
		hvr_dirty_mng_update_rcmnd(hrdev, rcmnd, head);	/*P1020786*/

		rcmnd_list_next = rcmnd_list_next_next;
	}

	return (0);
}

/* P1020786 begin */
/*# *******************************************************************
指定したrcmdからdirty_mng構造体を更新する
 
返り値
 0: 成功
 1: 失敗

ロック
 必須条件:	hrdev_lock、cmnd_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_dirty_mng_update_rcmnd(
	struct hvr_rpl_device	*hrdev,	/* i  : dirty_mng構造体を管理する
					 *      sdMのhdev構造体 
					 */
	struct hvr_rpl_cmnd *rcmnd,	/* i  : 差分管理の対象となる 
					 *	rcmnd構造体 
					 */
	struct list_head	*head)	/* i  : 新たにdirty_mng構造体を取得した
					 *      場合のLRUリストへの挿入先 
					 *      (取得したdirty_mngをheadの後ろ
					 *       に挿入する)
					 */
{
	struct list_head		*mng_list_next;
	struct list_head		*mng_list_next_next;
	struct hvr_dirty_mng		*dirty_mng;
	struct hvr_dirty_mng		*merge_mng;
	unsigned long long 		rcmnd_start_lba;
	unsigned long long 		rcmnd_end_lba;
	struct hvr_rinfo		*rinfo;


	rinfo = &hrdev->rinfo;

	/* dirty_mng構造体で管理しているLBAは128Kアライメントのため
	 * rcmndのLBAを128Kアラインメントに変換する 
	 */
	rcmnd_start_lba = HVR_ROUND_DOWN(rcmnd->sector,
			(HVR_DIRTY_UNIT_SIZE / HVR_BLKSIZE));
	rcmnd_end_lba = HVR_ROUND_UP(
			(rcmnd->sector + rcmnd->nr_sectors),
			(HVR_DIRTY_UNIT_SIZE / HVR_BLKSIZE));

	merge_mng = NULL;

	/* dirty_mng構造体管理リストを更新する */
	mng_list_next = rinfo->dirty_lba_head.next;
	while (mng_list_next != 
		&rinfo->dirty_lba_head) {
		mng_list_next_next = mng_list_next->next;
		dirty_mng = list_entry(mng_list_next, 
					struct hvr_dirty_mng,
					dirty_lba_list);

		/* rcmndのWrite範囲をdirty_mngに更新反映後は
		 * 更新反映したdirty_mngが他のdirty_mngと
		 * マージ可能かを試みる
		 */ 
		if (merge_mng != NULL) {
			/* カレントのdirty_mngの先頭LBAが、更新反映した
			 * dirty_mngの範囲に含まれていて
			 */
			if ((dirty_mng->start_lba >= 
			    merge_mng->start_lba) && 
			    (dirty_mng->start_lba <= 
			     merge_mng->end_lba)) {

				/* カレントのdirty_mngの終端LBAが、更新反映した
				 * dirty_mngの終端LBAを越えていたら更新反映した
				 * dirty_mngの終端LBAを拡張する
				 */
				if (dirty_mng->end_lba > 
					merge_mng->end_lba) {
				    merge_mng->end_lba = dirty_mng->end_lba;
				}

				/* カレントのdirty_mngに繋がっているWrite未完の
				 * rcmndを、更新反映したdirty_mngに繋ぎなおす
				 */
				list_splice_init(
					&dirty_mng->dirty_rcmnd_head,
					&merge_mng->dirty_rcmnd_head);

				/* カレントのdirty_mngを解放し、
				 * マージを継続する 
				 */
				list_del_init(&dirty_mng->dirty_lba_list);
				list_del_init(&dirty_mng->dirty_lru_list);
				list_add_tail(&dirty_mng->free_dirty_list,
					&rinfo->free_dirty_head);
			} else {
				/* マージするdirty_mngがないので
				 * dirty領域更新要求取り出しを継続する 
				 */
				break;
			}

		/* dirty_mngのdirty範囲にrcmndのWrite範囲が
		 * 一部でも含まれていれば(LBAが隣接している場合も含む)、
		 * dirty_mngを拡張する
		 */
		} else if (((rcmnd_end_lba < dirty_mng->start_lba) ||
			(rcmnd_start_lba > dirty_mng->end_lba)) == 0) {

			/* rcmndの先頭LBAがdirty_mngの先頭LBAよりも
			 * 小さければdirty_mngの先頭LBAを拡張する 
			 */
			if (rcmnd_start_lba < dirty_mng->start_lba) {
			    dirty_mng->start_lba = rcmnd_start_lba;
			}

			/* rcmndの終端LBAがdirty_mngの終端LBAよりも
			 * 大きければdirty_mngの終端LBAを拡張する 
			 */
			if (rcmnd_end_lba > dirty_mng->end_lba) {
			    dirty_mng->end_lba = rcmnd_end_lba;
			}

			merge_mng = dirty_mng;

			/* dirty更新完了待ちのrcmndとして
			 * dirty_mngに登録する 
			 */
/* P1020849 begin */
			/* hvr_dirty_mng_shrink()からの呼び出しの場合は
			 * 全dirty_mng構築済みの状態からdirty_mngひとつを
			 * 分割させる。該当のdirty_mngに含まれるrcmndを
			 * rcmnd_self_update_mrmng_listに追加して、
			 * 再作成するが、rcmnd_self_update_mrmng_listに
			 * 元々接続していた該当dirty_mngでないdirty_mng
			 * に接続していたrcmndはdirty_rcmnd_listを空にしてい
			 * ないため空でないrcmndは追加しない(2重追加になる)。
			 */
			if (list_empty(&rcmnd->dirty_rcmnd_list) != 0) {
				list_add_tail(&rcmnd->dirty_rcmnd_list,
				      &dirty_mng->dirty_rcmnd_head);
			}
/* P1020849 end */

			/* 更新したdirty_mngをLRUリストの先頭に移動する。
			 * hvr_dirty_mng_shrink()からの呼び出しの場合は
			 * LRUリスト更新済みのため移動は行わない。
			 */
			if (head == NULL) {
				list_del_init(
					&dirty_mng->dirty_lru_list);
				list_add(&dirty_mng->dirty_lru_list,
					&rinfo->dirty_lru_head);
			}
			/* 次のループでは更新反映したdirty_mngが
			 * 次のdirty_mngとマージ可能かを試みる
			 */
		}
		mng_list_next = mng_list_next_next;
	}

	/* rcmndをdirty_mngにマージできなかった場合は、空のdirty_mngか
	 * または最も古いdirty_mngを取得して更新する
	 */
	if (merge_mng == NULL) {
		dirty_mng = hvr_dirty_mng_renew(hrdev,
			rcmnd_start_lba, rcmnd_end_lba, head);
		list_add_tail(&rcmnd->dirty_rcmnd_list,
			&dirty_mng->dirty_rcmnd_head);
	}

	return (0);
}
/* P1020786 end */


/*# *******************************************************************
未使用または空のdirty_mng構造体を取得し、
引数に指定したdirty部位の範囲をdirty_mng構造体に設定する。
 
返り値
 dirty_mng構造体のアドレス

ロック
 必須条件:	hdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
struct hvr_dirty_mng *hvr_dirty_mng_renew(
	struct hvr_rpl_device *hrdev,	/* i  : dirty_mng構造体を管理する
					 *      sdMのhdev構造体 
					 */
	unsigned long long  start_lba,	/* i  : dirty部位の先頭LBA
					 *      (128KBアライン調整済み)
					 */
	unsigned long long  end_lba,	/* i  : dirty部位の終端LBA
					 *      (128KBアライン調整済み)
					 */
	struct list_head *head)		/* i  : dirty_mng構造体のLRUリスト挿入先
					 *      (dirty_mngをheadの後ろに	
					 *       挿入する)
					 */
{
	struct list_head			*list_next;
	struct list_head			*list_next_next;
	struct list_head			*mng_lru_list_prev;
	struct list_head			*mng_lru_list_prev_prev;
	struct hvr_dirty_mng			*dirty_mng;
	struct hvr_dirty_mng			*dmng;
	struct hvr_rinfo			*rinfo;
	int					added_dmng;
	struct hvr_t_dirty_mng_renew_interr	trc_data1;


	rinfo = &hrdev->rinfo;
	dirty_mng = NULL;
	added_dmng = 0;

	/* 空きdirty_mng構造体を取得する */
	if (list_empty(&rinfo->free_dirty_head) == 0) {
		/* P1020786 delete */
		list_next = rinfo->free_dirty_head.next;
		dirty_mng = list_entry(list_next, 
			struct hvr_dirty_mng, free_dirty_list);
		list_del_init(list_next);
	} else {
		/* 空きdirty_mng構造体がない場合は古いdirty_mngを取得する */
		mng_lru_list_prev = rinfo->dirty_lru_head.prev;
		while (mng_lru_list_prev != 
			&rinfo->dirty_lru_head) {
			mng_lru_list_prev_prev = mng_lru_list_prev->prev;
			dirty_mng = list_entry(mng_lru_list_prev, 
						struct hvr_dirty_mng,
						dirty_lru_list);

			/* Write中およびdirty更新完了待ちのrcmndが
			 * 登録されていないdirty_mngを取得する
			 */
			if (list_empty(&dirty_mng->dirty_rcmnd_head) != 0) {
				list_del_init(&dirty_mng->dirty_lru_list);
				list_del_init(&dirty_mng->dirty_lba_list);
				break;	
			}
			mng_lru_list_prev = mng_lru_list_prev_prev;
		}
	}

	/* 取り出せるdirty_mngがない場合(qdepthを超えるI/Oが実行中)は
	 * 内部エラー 
	 */
	if (dirty_mng == NULL) {
		trc_data1.hrdev = hrdev;
		trc_data1.start_lba = start_lba;
		trc_data1.end_lba = end_lba;

		hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_DIRTY_MNG_RENEW_INTERR,
				&trc_data1, sizeof(trc_data1));
		
		/* カーネルパニックする */
		panic("KALVxxxx-E Internal Error. errinfo=%s,%d",	/*P1020786*/
			"replication_request", __LINE__);		/*P1020786*/
	}

	dirty_mng->start_lba = start_lba;
	dirty_mng->end_lba = end_lba;

	/* 再作成したdirty_mngをLBA順に並ぶように適切な位置に挿入する */
	if (list_empty(&rinfo->dirty_lba_head) == 1) {
		list_add(&dirty_mng->dirty_lba_list, 
			&rinfo->dirty_lba_head);
	} else {
		list_next = rinfo->dirty_lba_head.next;
		while (list_next != &rinfo->dirty_lba_head) {
			list_next_next = list_next->next;
			dmng = list_entry(list_next, 
					struct hvr_dirty_mng,
					dirty_lba_list);
			if (dmng->start_lba > end_lba) {
				/* このdmngの前に挿入する */
				__list_add(&dirty_mng->dirty_lba_list, 
					dmng->dirty_lba_list.prev, 
					&dmng->dirty_lba_list);
				added_dmng = 1;
				break;
			}
			list_next = list_next_next;
		}
		if (added_dmng == 0) {
			list_add_tail(&dirty_mng->dirty_lba_list,
				&rinfo->dirty_lba_head);
		}
	}

	/* LRUリストへの挿入先の指定がある時は指定したheadの後ろに挿入する */
	if (head != NULL) {
		list_add(&dirty_mng->dirty_lru_list, head); 
	} else {
	/* dirty_mngを更新したのでLRUリストの先頭に挿入する */
		list_add(&dirty_mng->dirty_lru_list, 
			&rinfo->dirty_lru_head);
	}

	return (dirty_mng);
}



/* P1020830 begin */
/*# *******************************************************************
指定したentryが接続されているrinfoのリストをの先頭を取得する
 
返り値
 entryが接続されているrinfoのリストをの先頭アドレス

ロック
 必須条件:	hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし

**********************************************************************/
struct list_head *hvr_rcmnd_get_list_head(
	struct hvr_rinfo *rinfo,		/* i  : 対象のrinfo */
	struct list_head *entry)		/* i  : 対象のrcmnd->entry */
{
	struct hvr_rpl_cmnd		*rcmnd;

	/*rcmnd_in_progressに接続されているか*/
	list_for_each_entry (rcmnd,
		&rinfo->rcmnd_in_progress,
		entry) {
		if (entry == &rcmnd->entry) {
			return &rinfo->rcmnd_in_progress;
		}
	}

	/*rcmnd_self_update_mrmng_listに接続されているか*/
	list_for_each_entry (rcmnd,
		&rinfo->rcmnd_self_update_mrmng_list,
		entry) {
		if (entry == &rcmnd->entry) {
			return &rinfo->rcmnd_self_update_mrmng_list;
		}
	}

	/*rcmnd_wait_update_mrmng_listに接続されているか*/
	list_for_each_entry (rcmnd,
		&rinfo->rcmnd_wait_update_mrmng_list,
		entry) {
		if (entry == &rcmnd->entry) {
			return &rinfo->rcmnd_wait_update_mrmng_list;
		}
	}

	/* あり得ない */
	panic("KALVxxxx-E Internal Error. errinfo=%s,%d",
		"replication_request", __LINE__);

	return NULL;
}
/* P1020830 end */

/* P1020786 begin */
/*# *******************************************************************
dirty_mng構造体管理リストの全dirty_mng構造体のdirty総量が上限以下になるまで
dirty_mng構造体の分割、削除を行う。
 
返り値
 0: 上限以下になった
 1: 分割・削除しても上限以下にならなかった

ロック
 必須条件:	hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 mrmng_req_headに更新要求(mcmnd)がある状態で呼び出してはならない

**********************************************************************/
int hvr_dirty_mng_shrink(
	struct hvr_rpl_device	*hrdev)	/* i  : dirty_mng構造体を管理する
					 *      レプリケーション擬似デバイスの
					 *	hrdev構造体 
					 */
{
	struct list_head		*mng_lru_list_prev;
	struct list_head		*mng_lru_list_prev_prev;
	struct list_head		*list_next;
	struct list_head		*list_next_next;
	struct hvr_dirty_mng		*dirty_mng;
	struct hvr_rpl_cmnd		*rcmnd;
	struct hvr_rinfo		*rinfo;
	int 				rc;


	rinfo = &hrdev->rinfo;

	/* dirty_mngが古い順に、Write中およびdirty更新完了待ちのrcmndが
	 * 登録されていないdirty_mngの削除を行う 
	 */
	mng_lru_list_prev = rinfo->dirty_lru_head.prev;
	while (mng_lru_list_prev != 
		&rinfo->dirty_lru_head) {
		mng_lru_list_prev_prev = mng_lru_list_prev->prev;
		dirty_mng = list_entry(mng_lru_list_prev, 
					struct hvr_dirty_mng,
					dirty_lru_list);

		/* Write中およびdirty更新完了待ちのrcmndが
		 * 登録されていないdirty_mngを削除する 
		 */
		if (list_empty(&dirty_mng->dirty_rcmnd_head) != 0) {
			list_del_init(&dirty_mng->dirty_lru_list);
			list_del_init(&dirty_mng->dirty_lba_list);
			list_add_tail(&dirty_mng->free_dirty_list,
				      &rinfo->free_dirty_head);

			rc = hvr_check_exceed_dirty_limit(hrdev);
			/* dirty総量が上限以下であれば終了する */
			if (rc == 0) {
				return (0);
			}
		}
		mng_lru_list_prev = mng_lru_list_prev_prev;
	}

/* P1020830 begin */
	/* これからself_update_mrmng_listにはinprogressリストからも
	 * rcmndが移動してきてかつ、処理完了後にそれぞれ正しいリストに
	 * 戻す必要がある元々self_update_mrmng_listに接続されていたrcmndには、
	 * 記録する処理が他にないのでself_update_mrmng_list に属していたことを
	 * あらかじめ記録しておく。 
	 */
	list_for_each_entry (rcmnd,
		&rinfo->rcmnd_self_update_mrmng_list,
		entry) {
		rcmnd->entry_org_head = 
			&rinfo->rcmnd_self_update_mrmng_list;
	}
/* P1020830 end */

	/* dirty_mngが古い順に、Write中およびdirty更新完了待ちのrcmndが
	 * 登録されているdirty_mngの分割を行う 
	 */
	mng_lru_list_prev = rinfo->dirty_lru_head.prev;
	while (mng_lru_list_prev != 
		&rinfo->dirty_lru_head) {
		mng_lru_list_prev_prev = mng_lru_list_prev->prev;
		dirty_mng = list_entry(mng_lru_list_prev, 
					struct hvr_dirty_mng,
					dirty_lru_list);

		/* Write中およびdirty更新完了待ちのrcmndが登録されている
		 * dirty_mngを解放し、登録されているrcmndから再度
		 * dirty_mngを作り直す
		 */
		list_next = dirty_mng->dirty_rcmnd_head.next;
		while (list_next != &dirty_mng->dirty_rcmnd_head) {
			list_next_next = list_next->next;
			rcmnd = list_entry(list_next, 
					struct hvr_rpl_cmnd,
					dirty_rcmnd_list);
			list_del_init(&rcmnd->dirty_rcmnd_list);

/* P1020830 begin */
			/* rcmnd->entryが接続されていたリスト先頭のアドレスを退避する
			 *  (属していたリストを保存する)
			 */
			rcmnd->entry_org_head = 
				hvr_rcmnd_get_list_head(rinfo, &rcmnd->entry);
/* P1020830 end */

			/* rcmndをdirty更新要求リストに繋ぐ */
			list_del_init(&rcmnd->entry);
			list_add_tail(&rcmnd->entry, 
				&rinfo->rcmnd_self_update_mrmng_list);

			list_next = list_next_next;
		}

		/* dirty_mngを解放する */
		list_del_init(&dirty_mng->dirty_lru_list);
		list_del_init(&dirty_mng->dirty_lba_list);
		list_add_tail(&dirty_mng->free_dirty_list,
			&rinfo->free_dirty_head);

		/* dirty更新要求リストからdirty_mngを再作成する。
		 * dirty_mngを解放したので、解放したdirty_mngの
		 * LRU順リストの位置に、再作成したdirty_mngを
		 * 配置するようにする。
		 * (mng_lru_list_prev_prevの後方に配置する)
		 */
		hvr_dirty_mng_update(hrdev, mng_lru_list_prev_prev);

		/* dirty_mngの再作成が終わったのでdirty更新要求リストの
		 * rcmndを更新完了待ちキューへ戻す
		 */
		list_next = rinfo->rcmnd_self_update_mrmng_list.next;
		while (list_next != 
			&rinfo->rcmnd_self_update_mrmng_list) {
			list_next_next = list_next->next;
			rcmnd = list_entry(list_next,
					struct hvr_rpl_cmnd,
					entry);
/*P1020879 begin*/
			if (rcmnd->entry_org_head ==
				&rinfo->rcmnd_self_update_mrmng_list) {
				/* 元々rcmnd_self_update_mrmng_listに
				 * 接続していたrcmndなら何もしない。
				 */
				list_next = list_next_next;
				continue;
			}
 
			list_del_init(list_next);
/*P1020879 end*/
/* P1020830 begin */
			if (rcmnd->entry_org_head ==
				&rinfo->rcmnd_in_progress) {
				/* 既にwrite発行中であったなら
				 * inprogress(進行中)リストに戻す
				 */
				list_add_tail(list_next,
					&rinfo->rcmnd_in_progress);
			}
			else {
				/* その他のwrite未発行の物は、
				 * 管理領域更新待ちにする
				 * (管理領域更新後にwrite発行)
				 */
				list_add_tail(list_next,
					&rinfo->rcmnd_wait_update_mrmng_list);
			}
/* P1020830 end */
			list_next = list_next_next;
		}

		rc = hvr_check_exceed_dirty_limit(hrdev);
		/* dirty総量が上限以下であれば終了する */
		if (rc == 0) {
			return (0);
		}

		mng_lru_list_prev = mng_lru_list_prev_prev;
	}

	/* 発行中I/Oを含んでいるdirty_mngしか残っておらず、
	 * 残ったdirty_mngもこれ以上は分割不可能。
	 * ただし上限以下にならなくても発行中I/Oを含む
	 * dirty_mngしか残っていないのでWriteの発行は可能。
	 */

	return (1);
}
/* P1020786 end */

/*# *******************************************************************
指定したWrite範囲を差分がある領域として、
差分ビットマップ更新が必要かどうかを判定する
 
返り値
 0: 差分ビットマップ領域の更新無しにI/Oを発行可能
 1: 差分ビットマップ領域を更新中のI/Oの完了後に発行可能 
 2: 差分ビットマップ領域更新が必要

ロック
 必須条件:	hrdev_lock、cmnd_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
**********************************************************************/
int hvr_check_diff_bitmap_update(
	struct hvr_rpl_device *hrdev,	/* i  : Write先のhrdev構造体 */
	unsigned long long lba,		/* i  : Writeの先頭LBA */
	unsigned long long bsize)	/* i  : Writeのブロック数 */
{

/*P1021040 delete*/
	unsigned long unit_size;	/* 差分ビットマップ1bitで管理する
					 * ユーザデータ領域のbyte数
					 */
	int start_bit_off;		/* 開始LBAのビット */
	int end_bit_off;		/* 終了LBAのビット */

/*P1021040 begin*/
	/*差分ビットマップ領域への記録を打ち切るまでの閾値が超過している場合、
	 *差分ビットマップ領域の更新は不要
	 */
	if (hvr_check_bitmap_diff_thold(hrdev) == 1) {	/*P1021079*/
		return HVR_RC_DIFF_NO_UPD;		/*P1021079*/
	}						/*P1021079*/
/*P1021040 end*/
	
	unit_size = hrdev->rinfo.diff_bm_info->bit_unit_size;
	
	/* LBA範囲を差分ビットマップ上のビットの範囲に変換する */
	start_bit_off = HVR_LBA_CONV_TO_BITMAP_BIT_OFFSET(lba, unit_size);
	end_bit_off = HVR_LBA_CONV_TO_BITMAP_BIT_OFFSET(
				(lba + bsize - 1),
				unit_size);

	/* 全範囲が差分有りとしてボリュームへ書き込まれている場合は
	 * 差分ビットマップ領域の更新は不要
	 */
	if (hvr_check_bit_of_bitmap(start_bit_off, end_bit_off,		/*P1021040*/
				    hrdev->rinfo
				    .diff_bm_info->diff_on_vol
				    .diff_bitmap_area) == 0) {		/*P1021040*/
		return HVR_RC_DIFF_NO_UPD;
	}
	/* 全範囲が差分有りとしてメモリ上の差分ビットマップに記録されている場合は、
	 * 他のWriteによってボリューム上の差分ビットマップが更新中である。
	 * 差分ビットマップの更新とそのWriteが完了するまで本Writeの発行を待機する。
	 */
	if (hvr_check_bit_of_bitmap(start_bit_off, end_bit_off,		/*P1021040*/
				    hrdev->rinfo
				    .diff_bm_info->diff_master
				    .diff_bitmap_area) == 0) {		/*P1021040*/
		return HVR_RC_DIFF_UPD_AFTER_IO;
	}
	
	/* Write範囲のうち、一部でもメモリ上の差分ビットマップ領域に含まれていない場合は
	 * 差分ビットマップを更新してからWriteを発行する。
	 */
	return HVR_RC_DIFF_UPD;
/*P1021040 delete*/
}

/*# ********************************************************************
管理領域更新用workqueue(プライマリ側)

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

注意事項
 単一pageでのIOを発行するためIOバッファはkmalloc()で確保した領域かつ
 4KB以内でないとならない。
***********************************************************************/
void hvr_update_rplmng_work(struct work_struct *work)
{
	struct hvr_rpl_cmnd *rcmnd;	/* 自分で管理領域を更新するrcmnd */
	struct hvr_rpl_cmnd *rcmnd_end;
	struct hvr_rpl_device *hrdev;	/* 管理領域を更新する擬似デバイス*/
	struct hvr_vol_device *hvdev;	/* IO発行先vdev */

	struct hvr_dirty_areas *dirty_areas;		/* dirty領域のバッファ */
	struct hvr_diff_bitmap_info *diff_bm_info;	/* 差分ビットマップの管理 */

	unsigned long irq;

	struct hvr_t_update_mrmng_work trc_data1;

	unsigned long long iosize;	/*IOバッファのサイズ*/
	char *rplmng_iobuf;
	unsigned long long rplmng_lba;
	struct hvr_base *base;
	struct hvr_dsm_cluster	*dsm_cluster;
	int rc;
	int			p_rmng_upd_status;		/*P1010450*/
	struct hvr_dsm_rdev	*dsm_rdev;			/*P1010450*/
	struct hvr_rplmng	*iobuf;				/*P1010450*/
	struct timespec64	now_tv;				/*P1010450*/
	unsigned long long	io_lba;				/*P1010450*/
	unsigned long long	max_retryout_time;		/*P1020951*/
	unsigned long long	pair_retryout_time;		/*P1020992*/
	int			all_pkt2_complete;		/*P1020995*/
	int			dirty_clear;			/*P1021087*/
	int			update_top_byte;		/*P1021153*/
	int			update_end_byte;		/*P1021153*/


	hrdev = container_of(work, struct hvr_rpl_device, p_update_rplmng_work);
	dirty_areas = hrdev->rinfo.dirty_areas;
	diff_bm_info = hrdev->rinfo.diff_bm_info;

	rplmng_iobuf = NULL;
	iosize = 0;
	p_rmng_upd_status = 0;					/*P1010450*/
	max_retryout_time = 0;					/*P1020951*/
	pair_retryout_time = 0;					/*P1020992*/
	dirty_clear = 0;					/*P1021087*/
	update_top_byte = 0;					/*P1021153*/
	update_end_byte = 0;					/*P1021153*/

	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	/*ローカル側のvdevを取得する*/
	hvdev = hvr_get_local_hvdev(hrdev);
	if(hvdev == NULL) {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		trc_data1.label = 20;
		trc_data1.hrdev = hrdev;
		trc_data1.rcmnd = NULL;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_UPDATE_MRMNG_WORK,
			&trc_data1, sizeof(trc_data1));
		return;
	}

	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

	/* cluster_lock(read) */
	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		trc_data1.label = 30;
		trc_data1.hrdev = hrdev;
		trc_data1.rcmnd = NULL;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_UPDATE_MRMNG_WORK,
			&trc_data1, sizeof(trc_data1));
		return;
	}
	rplmng_lba = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev->dev_id].rplmng_lba;
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

	spin_lock_irqsave(&hrdev->hrdev_lock, irq);

	/* 管理領域更新用のrcmndが使用中の場合は終了する */
	if (hrdev->rinfo.rplmng_rcmnd_status == HVR_RPLMNG_RCMND_INUSE) {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		trc_data1.label = 40;
		trc_data1.hrdev = hrdev;
		trc_data1.rcmnd = NULL;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_UPDATE_MRMNG_WORK,
			&trc_data1, sizeof(trc_data1));
		return;
	}

	/* 自分で管理領域を更新するrcmndが無い場合は終了する */
	if (list_empty(&hrdev->rinfo.rcmnd_self_update_mrmng_list)) {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		trc_data1.label = 50;
		trc_data1.hrdev = hrdev;
		trc_data1.rcmnd = NULL;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_UPDATE_MRMNG_WORK,
			&trc_data1, sizeof(trc_data1));
		return;
	}

	/* 自分で管理領域を更新するrcmndを取り出し、
	 * 発行中の管理領域更新完了待ちrcmndに追加する。
	 */
	/* 01-02ではstale化要求とdirty要求のみのためすべて	P1020786
	 * 移動しているが、他の要求が増えたり、差分同期を	P1020786
	 * サポートしたら見直しが必要。				P1020786
	 */							/*P1020786*/
	all_pkt2_complete = 1;					/*P1020995*/
	list_for_each_entry_safe(rcmnd,
				 rcmnd_end,
				 &hrdev->rinfo.rcmnd_self_update_mrmng_list,
				 entry) {
/*P1010450 begin*/
		/* stale化要求がある場合は、状態を変更する */
		if ((rcmnd->p_rmng_upd_status & HVR_RMNG_UPD_RPL_DEV_STATUS) != 0) {
			hvdev->rplmng->state_blk.rpl_status =
				HVR_RPL_STATE_STALE;
			hvdev->rplmng->state_blk.real_dev_status[1 - hvdev->rpl_id] =
				HVR_RPL_VOLSTATE_STALE;
			/* stale化を要求することになったIOが1つでも完了していない
			 * (PKT②未受信)の場合、複製先はNWK無応答と判断し、
			 * sec側の擬似デバイスのactivityをonline-disableに変更する。
			 */						/*P1020995*/
			all_pkt2_complete &= rcmnd->p_pkt2_complete;	/*P1020995*/
		}
		
/*P1021087 begin*/
		/* dirtyクリア要求のみのrcmndがあるか */
		if ((rcmnd->p_rmng_upd_status & HVR_RMNG_UPD_DIRTY_CLEAR) != 0 &&
		    (rcmnd->p_rmng_upd_status & HVR_RMNG_UPD_DIFF_BITMAP) == 0 &&
		    (rcmnd->p_rmng_upd_status & HVR_RMNG_UPD_RPL_DEV_STATUS) == 0) {
			dirty_clear = 1;
		}
/*P1021087 end*/
		p_rmng_upd_status |= rcmnd->p_rmng_upd_status;
/*P1010450 end*/
/*P1020951 begin*/
		/* 最大のリトライアウト時刻を保持する */
		if (max_retryout_time == 0 || 
		    max_retryout_time < 
		    	rcmnd->rcount[rcmnd->rpl_id_local].retryout_time) {
			max_retryout_time = 
				rcmnd->rcount[rcmnd->rpl_id_local].retryout_time;
			pair_retryout_time = 			/*P1020992*/
				rcmnd->rcount[rcmnd->rpl_id_pair].retryout_time;	/*P1020992*/
		}
/*P1020951 end*/
/*P1021040 delete*/
	}

/*P1021040 begin*/
	/* 自分で管理領域更新するリストにstale化要求がある場合 */
	if ((p_rmng_upd_status & HVR_RMNG_UPD_RPL_DEV_STATUS) != 0) { /*P1021087*/
		list_for_each_entry_safe(rcmnd,
				 rcmnd_end,
				 &hrdev->rinfo.rcmnd_self_update_mrmng_list,
				 entry) {
			/* dirty要求はdirtyを差分に変換してstale化後に  *P1021087*
			   差分bitmap更新する				*P1021087*/
			if ((rcmnd->p_rmng_upd_status &
				HVR_RMNG_UPD_DIRTY) != 0) {
				/* dirtyを差分bitmapに変換する
				 * (管理領域①(最新)を更新) */
				hvr_convert_dirty_to_diff_bitmap(
					&(hrdev->rinfo.dirty_areas
						->next_dirty_iobuf),
					hrdev->rinfo.diff_bm_info,
					NULL);		/*P1021139*/
				
				/* dirty更新要求をクリアして、
				 * 差分bitmap更新要求に変換 */
				rcmnd->p_rmng_upd_status &=
					~HVR_RMNG_UPD_DIRTY;
				rcmnd->p_rmng_upd_status |=
					HVR_RMNG_UPD_DIFF_BITMAP;
			}
			/* stale化要求の場合は
			 * 管理領域更新完了待ちリストに移動する。
			 * stale化要求と差分bitmap更新の両方がある場合は
			 * stale化の管理領域更新が完了したときに
			 * 自分で管理領域更新リストに入れなおす */
			if ((rcmnd->p_rmng_upd_status &
				HVR_RMNG_UPD_RPL_DEV_STATUS) != 0) {
				list_move(&rcmnd->entry,
					  &hrdev->rinfo.rcmnd_wait_update_mrmng_list);
			}
		}
/*P1021087 begin*/
	/* stale化要求がなく、dirtyクリア要求単体のrcmndがある場合 */
	} else if (dirty_clear != 0) {
		list_for_each_entry_safe(rcmnd,
				 rcmnd_end,
				 &hrdev->rinfo.rcmnd_self_update_mrmng_list,
				 entry) {
			/* dirtyクリア要求を先に発行するので、
			 * dirtyクリア要求を待ちリストに移動し、
			 * 他の要求はそのままにする*/
			if ((rcmnd->p_rmng_upd_status & 
				HVR_RMNG_UPD_DIRTY_CLEAR) != 0 &&
			    (rcmnd->p_rmng_upd_status & 
			    	HVR_RMNG_UPD_DIFF_BITMAP) == 0 &&
			    (rcmnd->p_rmng_upd_status &
			    	HVR_RMNG_UPD_RPL_DEV_STATUS) == 0) {
				p_rmng_upd_status = rcmnd->p_rmng_upd_status;
				/* 管理領域更新完了待ちリストに移動する。*/
				list_move(&rcmnd->entry,
				  &hrdev->rinfo.rcmnd_wait_update_mrmng_list);
			}
		}
/*P1021087 end*/
	/* stale化要求がない場合 */
	} else {
		list_for_each_entry_safe(rcmnd,			/*P1021087*/
			 rcmnd_end,				/*P1021087*/
			 &hrdev->rinfo.rcmnd_self_update_mrmng_list,/*P1021087*/
			 entry) {				/*P1021087*/
			/* dirty要求と差分bitmap要求の両方がリストにある場合 */
			if ((p_rmng_upd_status & HVR_RMNG_UPD_DIRTY) != 0 &&
			    (p_rmng_upd_status & HVR_RMNG_UPD_DIFF_BITMAP) != 0) {
				/* 擬似デバイスの状態がstaleの場合は
				 * dirtyを差分に変換する */
				if (hvdev->rplmng->state_blk.rpl_status ==
					HVR_RPL_STATE_STALE) {
					/* dirty要求は差分に変換する */
					if ((rcmnd->p_rmng_upd_status & 
						HVR_RMNG_UPD_DIRTY) != 0) {
						/* dirtyを差分bitmapに変換する
						 * (管理領域①(最新)を更新) */
						hvr_convert_dirty_to_diff_bitmap(
							&(hrdev->rinfo.dirty_areas
								->next_dirty_iobuf),
							hrdev->rinfo.diff_bm_info,
							NULL);		/*P1021139*/
					
						/* dirty更新要求をクリアして、
						 * 差分bitmap更新要求に変換 */
						rcmnd->p_rmng_upd_status &=
							~HVR_RMNG_UPD_DIRTY;
						rcmnd->p_rmng_upd_status |=
							HVR_RMNG_UPD_DIFF_BITMAP;
					}
					/* 管理領域更新完了待ちリストに移動する。*/
					list_move(&rcmnd->entry,
					  &hrdev->rinfo.rcmnd_wait_update_mrmng_list);
				} else {
					/* syncの状態で差分bitmap要求があるのは
					 * ありえない */
					panic("KALVxxxx-E Internal Error. errinfo=%s,%d",
						"hvr_update_rplmng_work", __LINE__);
				}
			} else {
				/* 管理領域更新完了待ちリストに移動する。*/
				list_move(&rcmnd->entry,
				  &hrdev->rinfo.rcmnd_wait_update_mrmng_list);
			}
		}
	}
/*P1021040 end*/
	
	/* 管理領域IO用rcmnd使用フラグを立てる */
	hrdev->rinfo.rplmng_rcmnd_status = HVR_RPLMNG_RCMND_INUSE;
	
	/*P1010553 delete*/
	/* hrdev->ioseqをインクリメントしない (本来はインクリメント必要)
	   01-01の実装では管理領域更新の完了時に、
	   completed_ioseq[完了済み]の更新をしておらず、以後のIOを解放できなくなる
	   01-01では管理領域IOはioseqでの管理対象外とする
	   P1010553*/

/*P1010450 begin*/
	if ((p_rmng_upd_status & HVR_RMNG_UPD_RPL_DEV_STATUS) != 0) {
		/* 管理領域IOを発行するにはrdev_lockを外す必要があるため、
		 * IO発行前に管理領域発行用バッファへコピーしておく。
		 */
		rplmng_iobuf = hrdev->rinfo.mrmng_update_buffer;	/*P1020863*/
		memcpy(rplmng_iobuf, hvdev->rplmng, sizeof(struct hvr_rplmng));
		
		iobuf = (struct hvr_rplmng *)rplmng_iobuf;
/*P1020734 begin*/
		/* rpl_dev_lock(read) */
		dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);	/*P1020961*/
		rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock,
			HVR_R_LOCK_TIMEOUT, 0);
		if (rc != 0) {
/*P1020734 begin*/
			panic("KALVxxxx-E DSM read lock error. errcode=%d", __LINE__);
			/* panicではなく、stale化失敗に対する後処理が必要だが
			 * 暫定対策としてpanicとする
			 */
/*P1020734 end*/

			trc_data1.label = 55;
			trc_data1.hrdev = hrdev;
			trc_data1.rcmnd = NULL;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_UPDATE_MRMNG_WORK,
				&trc_data1, sizeof(trc_data1));
			return;
		}
		iobuf->state_blk.seqno =
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno + 1;
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		spin_lock_irqsave(&hrdev->hrdev_lock, irq);	/*P1020961*/
/*P1020734 end*/
		ktime_get_real_ts64(&now_tv);
		memcpy((void *)&(iobuf->state_blk.update_time),
			(void *)&now_tv, sizeof(struct timespec64));
	
		/* A面、B面のどちらを更新するかを決定する */
		io_lba = rplmng_lba + HVR_RPLMNG_TBL_OFFSET;
		if ((iobuf->state_blk.seqno % 2) != 0) {
			io_lba += HVR_TABLE_SECTOR;
		}

		iosize = sizeof(struct hvr_rplmng);		/*P1020821*/
	} else if ((p_rmng_upd_status & HVR_RMNG_UPD_DIRTY) != 0) {	/*P1021040*/
		io_lba = rplmng_lba + 
			 HVR_RPLMNG_TBL_OFFSET + 
			 HVR_RPLMNG_DIRTY_START_SECTOR;
		iosize = sizeof(struct hvr_dirty_record_area);	/*P1020821*/
		rplmng_iobuf =				/*P1020863*/
			(char *)&dirty_areas->current_dirty_iobuf;	/*P1020863*/
		memcpy(rplmng_iobuf,			/*P1020786*//*P1020863*/
			&dirty_areas->next_dirty_iobuf,	/*P1020786*//*P1020824*/
			sizeof(struct hvr_dirty_record_area));	/*P1020786*/
/*P1021040 begin*/
	} else if ((p_rmng_upd_status & HVR_RMNG_UPD_DIFF_BITMAP) != 0) {
/*P1021153 begin*/
		/* 開始と終了位置を512B単位に調整する */
		update_top_byte = 
			HVR_ROUND_DOWN(diff_bm_info->update_bitmap_start, HVR_BLKSIZE);
		update_end_byte = 
			HVR_ROUND_UP(diff_bm_info->update_bitmap_end + 1, HVR_BLKSIZE);

		iosize = update_end_byte - update_top_byte;
		 
		io_lba = rplmng_lba + 
			 HVR_RPLMNG_TBL_OFFSET + 
			 HVR_RPLMNG_BITMAP_START_SECTOR +
			(update_top_byte / HVR_BLKSIZE);
		
		memcpy(&diff_bm_info->diff_iobuf,
			&diff_bm_info->diff_master,
			sizeof(struct hvr_diff_bitmap_area));
		
		rplmng_iobuf = (char *)&diff_bm_info->diff_iobuf
					+ update_top_byte;
/*P1021153 end*/
	} else if ((p_rmng_upd_status & HVR_RMNG_UPD_DIRTY_CLEAR) != 0) {
		io_lba = rplmng_lba + 
			 HVR_RPLMNG_TBL_OFFSET + 
			 HVR_RPLMNG_DIRTY_START_SECTOR;
		iosize = sizeof(struct hvr_dirty_record_area);
		rplmng_iobuf =
			(char *)&dirty_areas->current_dirty_iobuf;
		memset(rplmng_iobuf,
			0,
			sizeof(struct hvr_dirty_record_area));
	} else {
		/* 何も要求がないのはありえない */
		panic("KALVxxxx-E Internal Error. errinfo=%s,%d",
			"hvr_update_rplmng_work", __LINE__);
	}
/*P1021040 end*/

/*P1020929 begin*/
	/* 管理領域更新用のrcmndの設定 */
	if ((p_rmng_upd_status & HVR_RMNG_UPD_RPL_DEV_STATUS) != 0) {
		/* stale化の場合は、on-secへも更新要求をするために、ioseqが必要。
		 * ioseqの採番と番号の記録のために、
		 * 事前確保領域(hrdev->p_rcmnd_mng)ではなく、メモリ確保をする  */
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		rcmnd = hvr_alloc_rpl_cmnd(NULL, hrdev, NULL);
		if (IS_ERR_OR_NULL(rcmnd) != 0) {
			panic("KALVxxxx-E Cannot allocate memory. errcode=%d", __LINE__);
			/* panicではなく、事前確保された領域を使って
			 * on-priのボリュームの管理領域だけでも
			 * staleに更新する(on-secには通知しない)べきである。
			 * これには後続のon-secへの送信処理等の修正も必要なため
			 * 暫定対策としてpanicとする
			   rcmnd = hrdev->p_rcmnd_mng;  */
		}
		INIT_LIST_HEAD(&rcmnd->entry);
		spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	} else {
		/* primaryのみで更新write完了するためioseqは採番しない。
		 * 事前確保された領域を使用する */
		rcmnd = hrdev->p_rcmnd_mng;
	}
/*P1020929 end*/
	spin_lock(&rcmnd->cmnd_lock);

/*P1021005 begin*/
	/* 暫定対策。
	 * 本対策ではOnlineやデバイス構成の時に設定し、
	 * I/Oのたびに設定しないようにしたい
	 */
	/* hvr_alloc_rpl_cmnd()でon-sec用の解放処理が設定されてしまうので
	 * on-pri用の関数に上書きする */
	INIT_WORK(&rcmnd->rcmnd_free_work, hvr_p_del_timer_and_free_mng_rcmnd_work);	/*P1021015*/
/*P1021005 end*/

/*P1020929 begin*/
	if (rcmnd == hrdev->p_rcmnd_mng) {
		rcmnd->ioseq_no_use = HVR_RCMND_IOSEQ_NO_USE;
		rcmnd->rcmnd_refcount = 1;  /* EBS1 write */
	} else {
		rcmnd->ioseq_no_use = HVR_RCMND_IOSEQ_USE;
		rcmnd->ioseq = hrdev->ioseq;
		hrdev->ioseq++;
		rcmnd->rcmnd_refcount = 2;  /* EBS1 writeおよびsecondary送信*/
	}
/*P1020929 end*/
	rcmnd->type = HVR_RCMND_TYPE_MRMNG_UPD;
	rcmnd->sector = rplmng_lba;				    /*P1020732*/
	rcmnd->nr_sectors = iosize;				    /*P1020732*/
	rcmnd->rcount[rcmnd->rpl_id_local].retryout_time = max_retryout_time;	/*P1020951*/
	rcmnd->rcount[rcmnd->rpl_id_pair].retryout_time = pair_retryout_time;	/*P1020992*/
	
/* P1020786 begin */
	/*どの管理領域更新か管理領域のrcmndに記憶しておく*/
	/*dirtyレコード領域の更新であればseqnoも記憶しておく*/
	if ((p_rmng_upd_status & HVR_RMNG_UPD_RPL_DEV_STATUS) != 0) {
		rcmnd->p_rmng_issue_status =
			HVR_RMNG_UPD_RPL_DEV_STATUS;
		rcmnd->dirty_update_seqno = 0;
		
	} else if ((p_rmng_upd_status & HVR_RMNG_UPD_DIRTY) != 0) {
		rcmnd->p_rmng_issue_status =
			HVR_RMNG_UPD_DIRTY;
		rcmnd->dirty_update_seqno =
			(&dirty_areas->current_dirty_iobuf)->seqno;	/*P1020824*/
		
/*P1021040 begin*/
	} else if ((p_rmng_upd_status & HVR_RMNG_UPD_DIFF_BITMAP) != 0) {
		rcmnd->p_rmng_issue_status =
			HVR_RMNG_UPD_DIFF_BITMAP;
		rcmnd->dirty_update_seqno = 0;
		
/*P1021153 begin*/
		/* 差分bitmap更新で1回のIOが256KBを超える場合は
		 * IOを2回に分けるため、
		 * 残りの先頭と完了位置をrcmndに覚えておく */
		if (iosize > HVR_UPD_BITMAP_SIZE) {
			iosize = HVR_UPD_BITMAP_SIZE;
		
			rcmnd->update_bitmap_start = 
				update_top_byte + HVR_UPD_BITMAP_SIZE;
			rcmnd->update_bitmap_end = update_end_byte;
		}
		/* rinfoの開始、終了位置はhrdev_lock解除後に
		 * 更新されるので初期化しておく */
		diff_bm_info->update_bitmap_start =
			HVR_RPLMNG_DIFF_SIZE;
		diff_bm_info->update_bitmap_end = 0;
/*P1021153 end*/
	} else {
		rcmnd->p_rmng_issue_status =
			HVR_RMNG_UPD_DIRTY_CLEAR;
		rcmnd->dirty_update_seqno = 0;
	}
/*P1021040 end*/
/* P1020786 end */
	
	rcmnd->retry_fn = hvr_retry_io_local_mngio;		/*P1020951*/
	
	spin_unlock(&rcmnd->cmnd_lock);
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
	
/*P1010450 begin*/
	if ((p_rmng_upd_status & HVR_RMNG_UPD_RPL_DEV_STATUS) != 0) {
		/* rpl_dev_lock(write) */
		dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
/*P1021122 begin*/
		if (all_pkt2_complete != 0) {
			/* stale化を要求するrcmndが全てPKT2の応答を受けている場合:
                         * ネットワーク障害ではない (on-secのEBS IOエラー等である)
                         * 共有メモリのロックを通常通り獲得する */
			rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_STALE_IOPATH_TIMEOUT);
			
		} else {
			/* stale化を要求するrcmndが全てPKT2の応答を受けていない場合:
			 * ネットワーク障害が発生していると判断し、
			 * 共有メモリのロックを強制獲得しon-secondaryの共有メモリは切り離す */
			/* 擬似デバイスを切り離し状態にする */	/*P1021371*/
			hrv_split_rpl_device(hrdev);		/*P1021371*/
			rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, 0);
		}
/*P1021122 end*/
		if (rc != 0) {
/*P1020734 begin*/
			panic("KALVxxxx-E DSM write lock error. errcode=%d", __LINE__);
			/* panicではなく、stale化失敗に対する後処理が必要だが
			 * 暫定対策としてpanicとする
			 */
/*P1020734 end*/

			trc_data1.label = 60;
			trc_data1.hrdev = hrdev;
			trc_data1.rcmnd = NULL;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_UPDATE_MRMNG_WORK,
				&trc_data1, sizeof(trc_data1));
			return;
		}

/*P1020801 begin*/
		/* グローバル面をローカル面にコピーする */
		memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
			&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
			sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
		
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_status = HVR_RPL_STATE_STALE;
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[1 - hvdev->rpl_id]
			= HVR_RPL_VOLSTATE_STALE;
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno++; /*P1020734*/
		
/*P1020992 begin*/
		/* stale化管理領域更新のタイムアウト値を設定 */	/*P1021088*/
		rcmnd->p_tm_local_io_to_hz = HVR_MSEC_TO_HZ(
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].vol_wr_timeout * 100);
/*P1020992 end*/
/*P1021088 begin*/
		rcmnd->rcount[rcmnd->rpl_id_local].retryout_time =
			jiffies +
			rcmnd->p_tm_local_io_to_hz *
			(1 + dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].vol_wr_rcount);
/*P1021088 end*/

		dsm_rdev->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
		if (rc != 0) {
/*P1020734 begin*/
			panic("KALVxxxx-E DSM update error. errcode=%d", __LINE__);
			/* panicではなく、stale化失敗に対する後処理が必要だが
			 * 暫定対策としてpanicとする
			 */
/*P1020734 end*/

			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
			trc_data1.label = 70;
			trc_data1.hrdev = hrdev;
			trc_data1.rcmnd = NULL;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_UPDATE_MRMNG_WORK,
				&trc_data1, sizeof(trc_data1));
			return;
		}
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		
		/* 01-01では仮メッセージを出力する。本来はraslog出力 */
		pr_err("KALVxxxx-E The rpl_status of %s was changed to 'stale'.\n", hrdev->devname);
	}
/*P1010450 end*/

	/* EBS1の管理領域にIOを発行する */
	rc = hvr_rpl_mng_issue_io(hrdev,			/*P1021245*/
		rcmnd,
		io_lba,						/*P1010450*/
		iosize,
		rplmng_iobuf,					/*P1020863*/
		DMA_TO_DEVICE);

/*P1021245 begin*/
	if (rc != 0) {
		trc_data1.label = 75;
		trc_data1.hrdev = hrdev;
		trc_data1.rcmnd = NULL;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_UPDATE_MRMNG_WORK,
			&trc_data1, sizeof(trc_data1));
		hrdev->rinfo.mrmng_update_done = 1;
		hvr_retryout_local_rpl_mng_req(hrdev, rcmnd);
	}
/*P1021245 end*/

	if ((p_rmng_upd_status & HVR_RMNG_UPD_RPL_DEV_STATUS) != 0) { /*P1010450*/
		/* secondary,standbyへEBS2がstaleであることを通知するため、
		 * 送信用キューにrcmnd(管理領域)をキューイングする
		 */
		hvr_p_queue_rcmnd_task(rcmnd, HVR_RCMND_TYPE_MRMNG_UPD);

		/*完了を待たずにHAモニタへstale化要求を発行する */	/*P1020732*/
		hvr_ha_mon_req_dev_stale(hrdev);		     /*P1020732*//*P1020929*/
		
/*P1020995 begin*/
		/* PKT②を受けていない場合は複製先はNWK無応答である。
		 * online-disableに変更する。
		 */
		if (all_pkt2_complete == 0) {
			/* 01-02時点ではHAモニタのstale化の結果に関わらず
			 * sec側の擬似デバイスのactivityをonline-disableに
			 * 変更する
			 */					/*P1020846*/
			rc = hvr_sec_ioerr_activity_disable(	/*P1020846*/
				hrdev, HVR_VOL_TYPE_REMOTE);	/*P1020846*/
		}
/*P1020995 end*/
	}
}
/*P1020929 begin*/
/*# ********************************************************************
管理領域更新用に確保をしたon-primaryのrcmndの解放を試みる
 (rcmndへの参照を下げる。まだ参照が残っている場合は解放をしない)

返り値
 無し

ロック
 必須条件:	hrdev_lock
 確保解放:	cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

注意事項
***********************************************************************/
void hvr_try_free_rplmng_rcmnd(struct hvr_rpl_cmnd *rcmnd)
{
	struct hvr_base *base;
	unsigned long irq;


	/* 参照カウンタチェック */
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	rcmnd->rcmnd_refcount--;
	if (rcmnd->rcmnd_refcount > 0) {
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
		return;
	}
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);

	base = hvr_get_hvr_base();				/*P1021015*/
	queue_work(base->workqueue, &rcmnd->rcmnd_free_work);	/*P1021015*/

/*P1021015 delete*/

}
/*P1020929 end*/

/*# *******************************************************************
seq_noからIO完了済みかを判定する(primary側でチェックする場合)

返り値
 0: IO未完了
 1: IO完了済み

ロック
 必須条件:	hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_p_check_ioseq_completed(
		struct hvr_rpl_device *hrdev,
		unsigned long ioseq)
{
	struct hvr_rpl_cmnd *rcmnd;
	
	/* 完了済みIOのうち、シーケンス番号が連続しているもので最も大きい値と
	 * と比較して、比較元が同じか小さい場合はIO完了済みと判定する */
	if (hvr_ioseq_compare(ioseq, hrdev->completed_ioseq) <= 0) {
		return 1;
	}
	/* 完了済みIOのうち、シーケンス番号が歯抜け(連続していない)である値
	 * と比較して、比較元と値が同じであればIO完了済みと判定する */
	list_for_each_entry(rcmnd, &hrdev->wait_free_rpl_cmnd_head, entry) {
		if (hvr_ioseq_compare(ioseq, rcmnd->ioseq) == 0) {
			return 1;
		}
	}
	return 0;
}

/*# *******************************************************************
seq_noからIO完了済みかを判定する(secondary側でチェックする場合)

返り値
 0: IO未完了
 1: IO完了済み

ロック
 必須条件:	hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_s_check_ioseq_completed(
		struct hvr_rpl_device *hrdev,
		unsigned int ioseq)
{
	struct hvr_rpl_cmnd *rcmnd;
	
	if (hvr_ioseq_compare(ioseq, hrdev->completed_ioseq) <= 0) {
		return 1;
	}
	list_for_each_entry(rcmnd, &hrdev->wait_free_rpl_cmnd_head, entry) {
		if (hvr_ioseq_compare(ioseq, rcmnd->ioseq) == 0) {
			return 1;
		}
	}
	return 0;
}

/*# *******************************************************************
デバイス(EBS)単位で構成しているレプリケーション用擬似デバイスへの
IO要求がレプリ管理領域と重複していないかを判定する

返り値
-1: vdevの取得に失敗
 0: IO要求がレプリ管理領域と重複している
 1: IO要求がレプリ管理領域と重複していない

ロック
 必須条件:	dsm_lock、hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
**********************************************************************/
int hvr_check_io_rplmng_conflict(
		struct hvr_rpl_device *hrdev,
		struct request *req)
{
	struct hvr_vol_device *hvdev;			/* ローカルボリュームのvdev */
	unsigned long long	start_rplmng_lba; 	/* 管理領域の先頭LBA */
	unsigned long long	end_rplmng_lba;   	/* 管理領域の終端LBA */
	int	rplmng_io_part; 					/* 管理領域へのIO可否 */
	struct hvr_base		*base;
	struct hvr_dsm_cluster		*dsm_cluster;
	unsigned long irq;
	
	rplmng_io_part = 1;
	
	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;
	
	/* 管理領域IO発行先(vdev)のvdevを取得する */
	hvdev = hvr_get_local_hvdev(hrdev);
	if (hvdev == NULL) {
		return -1;
	}
	
	if (hvdev->device_type == HVR_DEVICE_TYPE_VOLUME) {
		/* レプリ管理領域テーブルの先頭と末尾の位置を算出 */
		start_rplmng_lba = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
						vdev_dsm[hvdev->dev_id].rplmng_lba;
		end_rplmng_lba = start_rplmng_lba + HVR_MNG_PARTSIZE_SECTOR;
		
		/* レプリ管理領域と重複しているかチェック */
		rplmng_io_part = HVR_CHECK_RPLMNG_CONFLICT(
			blk_rq_pos(req),
			blk_rq_pos(req) + blk_rq_sectors(req),
			start_rplmng_lba, end_rplmng_lba);
	}
	return rplmng_io_part;
}

/*P1020927 begin*/
/*# *******************************************************************
管理領域IOがエラー完了時の遅延処理用work				P1021064

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本関数を呼び出したホストの擬似デバイスのacrivityがonline-primaryと	P1021064
 online-secondaryのどちらであるかによって処理が異なる。			P1021064
 on-priの場合はhvr_local_rpl_mng_iocomplete()の後半処理を行う。		P1021064
 on-secの場合はhvr_end_s_local_rplmng_rq()の後半処理を行う。		P1021064
**********************************************************************/
void hvr_rplmng_ioerror_work(struct work_struct *work)
{
/*P1021064 begin*/
	struct hvr_rpl_device *hrdev;
	struct hvr_base *base;
	struct hvr_dsm_rdev *dsm_rdev;
	int dsm_host_id;
	int activity;
	int rc;

	struct hvr_t_rplmng_ioerror_work trc_data1;
	
	hrdev = container_of(work, struct hvr_rpl_device, rplmng_ioerror_work);
	
	/* rpl_dev_lock(read) */
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];

	/* トレース採取 */
	trc_data1.hrdev = hrdev;
	trc_data1.activity = 0;

	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		trc_data1.label = 10;
		trc_data1.rc = rc;
		hvr_repl_trc(hrdev, HVR_T_RPLMNG_IOERROR_WORK,
				&trc_data1, sizeof(trc_data1));
		return;
	}
	dsm_host_id = hvr_get_dsm_host_by_hostname(base->self_host.hostname, hrdev->id);
	if (dsm_host_id == -1) {
		trc_data1.label = 20;
		trc_data1.rc = dsm_host_id;
		hvr_repl_trc(hrdev, HVR_T_RPLMNG_IOERROR_WORK,
				&trc_data1, sizeof(trc_data1));
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		return;
	}
	/* 擬似デバイスの状態を取得する */
	activity = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity;

	switch (activity) {
	case HVR_RPL_ACT_ONLINE_PRIMARY:
		/* 本関数を呼び出したホストがonline-primaryの場合は、
		 * online-secondaryへのIOの失敗により、
		 * online-primaryホストのボリュームへstale化の管理領域更新を
		 * しようとしたが失敗した場合である(二重障害) */
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		/* 擬似デバイスをblockadeに変更する */
		rc = hvr_blockade_rdev(hrdev);
		break;
	case HVR_RPL_ACT_ONLINE_SECONDARY:
		/* 本関数を呼び出したホストがonline-secondaryの場合は、
		 * online-secondaryのボリュームへstale化の管理領域更新が
		 * 失敗した場合である */
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		/* activityをonline-disableに変更する */
		rc = hvr_sec_ioerr_activity_disable(hrdev, HVR_VOL_TYPE_LOCAL);
		break;
	default:
		trc_data1.label = 50;
		trc_data1.rc = 0;
		trc_data1.activity = activity;
		hvr_repl_trc(hrdev, HVR_T_RPLMNG_IOERROR_WORK,
				&trc_data1, sizeof(trc_data1));
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		break;
	}

	trc_data1.label = 100;
	trc_data1.rc = rc;
	trc_data1.activity = activity;
	hvr_repl_trc(hrdev, HVR_T_RPLMNG_IOERROR_WORK,
			&trc_data1, sizeof(trc_data1));
/*P1021064 end*/
}
/*P1020927 end*/

/*P1021040 begin*/
/*# *******************************************************************
差分ビットマップ領域への記録を打ち切るまでの閾値が
超過しているか否かを判定する

返り値
-1: vdevの取得に失敗
 0: 閾値以下のため差分ビットマップ領域更新必要
 1: 閾値超過のため差分ビットマップ領域更新不要

ロック
 必須条件:	hrdev_lock、cmnd_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
**********************************************************************/
int hvr_check_bitmap_diff_thold(struct hvr_rpl_device *hrdev)
{
	struct hvr_vol_device	*hvdev;		/* ローカルボリュームのvdev */
	struct hvr_rinfo	*rinfo;
	unsigned long		rplmng_bit_count;	/* 管理領域分の差分ビットマップ数 */
	
	struct hvr_t_check_bitmap_diff_thold_err trc_data1;
	
	rinfo = &hrdev->rinfo;
	
	/* hvdevを取得する。 */
	hvdev = hvr_get_local_hvdev(hrdev);
	if (hvdev == NULL) {
		trc_data1.hvdev = NULL;
		trc_data1.hrdev = hrdev;
		trc_data1.line_num = __LINE__;
		hvr_repl_trc(hrdev, HVR_T_CHECK_BITMAP_DIFF_THOLD_ERR,
			&trc_data1, sizeof(trc_data1));
		return (-1);
	}
	
/*P1021079 begin*/
	/* ディスク全体の場合、管理領域分の差分ビットマップ数を算出する。*/
	rplmng_bit_count = 0;
	if (hvdev->device_type == HVR_DEVICE_TYPE_VOLUME) {
		if (hvr_rplmng_bit_count(hrdev, &rplmng_bit_count) != 0) {	/*P1021147*/
			trc_data1.hvdev = hvdev;				/*P1021147*/
			trc_data1.hrdev = hrdev;				/*P1021147*/
			trc_data1.line_num = __LINE__;				/*P1021147*/
			hvr_repl_trc(hrdev, HVR_T_CHECK_BITMAP_DIFF_THOLD_ERR,	/*P1021147*/
				&trc_data1, sizeof(trc_data1));			/*P1021147*/
			return (-1);						/*P1021147*/
		}								/*P1021147*/
	}
	
	if ((rinfo->diff_bm_info->pre_use_bit_count >
	     rinfo->diff_bm_info->bit_count_limit) ||
	    (rinfo->diff_bm_info->pre_use_bit_count >=
	    (rinfo->diff_bm_info->bit_all_count -
	    	rplmng_bit_count))) {
	    	/* 閾値を超過している場合は差分ビットマップ領域更新不要 */
	    	return (1);
	}
/*P1021079 end*/
	return (0);
	
}
/*P1021040 end*/
