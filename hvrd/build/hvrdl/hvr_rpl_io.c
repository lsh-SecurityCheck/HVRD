/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

#include <linux/net.h>
#include <linux/inet.h>
#include <linux/socket.h>
#include <linux/udp.h>
#include <linux/ip.h>
#include <linux/blk-mq.h>
#include <linux/build_bug.h>

#include <linux/delay.h>
#include <linux/uio.h>

#include "hvr_base.h"
#include "hvr_protocol.h"
#include "hvr_connection.h"
#include "hvr_cluster.h"
#include "hvr_replication_device.h"
#include "hvr_transport.h"
#include "hvr_ioctl.h"
#include "hvr_control_kern.h"
#include "hvr_timer.h"
#include "hvr_worker.h"
#include "hvr_trace_data.h"
#include "hvr_trace.h"
#include "hvr_transport.h"
#include "hvr_iodone.h"
#include "hvr_dsm.h"
#include "hvr_rpl_io.h"

#include "libhvrdl.h"



#define pr_transp_err(fmt, args...) \
	pr_err("hvrdl: transp-%05d: " fmt, __LINE__, ## args)

/* 共通ヘッダの初期設定 */
void hvr_build_pkt_cmn_header_iopath(
	unsigned int type,		/* パケットの種類 */
	unsigned int cluster_id,	/* クラスタID */
	struct hvr_packet_cmn_hdr *hdr)	/* 共通ヘッダのアドレス */
{
	memset(hdr, 0, sizeof(struct hvr_packet_cmn_hdr));
	hdr->hvr_magic = HVR_PACKET_MAGIC;
	hdr->cluster_id = cluster_id;
	hdr->ver = HVR_PACKET_VER;
	hdr->pkt_type = type;
}

/* 個別ヘッダ(形式1)の初期設定 */
void hvr_init_pkt_wdata_header(
	struct hvr_rpl_cmnd *rcmnd,
	struct request *req,
	int dev_id,
	unsigned char retries,
	unsigned int ioseq,
	int nr_pkts,
	int cmdio_inprogress,	/*オンライン処理中のdirty書き込みフラグ　P1021249*/
	struct hvr_pkt_wdata_hdr *hdr)
{
	hdr->dev_id = dev_id;
	hdr->retries = retries;
	hdr->ioseq = ioseq;
	hdr->p_rcmnd_addr = (u64)rcmnd;
	hdr->cmd_flags = req->cmd_flags;
	hdr->iolength = blk_rq_bytes(req);
	hdr->sector = blk_rq_pos(req);
	hdr->ioprio = req->ioprio;
	hdr->nr_pkts = nr_pkts;
	hdr->pkt_seqno = 0;		/* 本メンバはここでは設定しない */
	hdr->pkt_wdata_size = 0; 	/* 本メンバはここでは設定しない*/
	hdr->rplpmg_seqno = 0;		/* 本メンバはここでは設定しない*/
/*P1021249 begin*/
	/* オンライン処理中のdirty書き込みフラグ P1021249*/
	if (cmdio_inprogress == HVR_OPT_REPLI_ONLINE_SYNC) {
		hdr->online_dirty_write_in_progress = 1;
	} else {
		hdr->online_dirty_write_in_progress = 0;
	}
	/*P1021249 end*/
}

/*# ****************************************************************************
パケットのヘッダのIOシーケンスに対応するhvr_rpl_cmnd構造体を取得する

返り値
 NULL以外	ヘッダのIOシーケンス番号に対応するhvr_rpl_cmnd構造体のアドレス
 NULL		取得失敗(ヘッダのIOシーケンス番号が不正な値であるか、
 			 対応するrcmndが既に完了している)
ロック
 必須条件:      rdev_lock
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
  無し
*******************************************************************************/
struct hvr_rpl_cmnd *hvr_p_get_rcmnd_by_hdr(
	struct hvr_rpl_device *hrdev,
	struct hvr_pkt_cmpl_or_bm_hdr *h) {
	if (hvr_p_check_ioseq_completed(hrdev ,h->ioseq) == 0) {
		return (struct hvr_rpl_cmnd *)(uintptr_t)(h->p_rcmnd_addr);
	}

	return NULL;
}


/******************************************************************************/
/* secondary側データ書き込み関連処理 */
/******************************************************************************/
/* [Sec] request構造体初期設定 */
static void hvr_init_remote_request(struct request *rq, 
				struct hvr_pkt_wdata_hdr *h,
				struct hvr_rpl_cmnd *rpl_cmnd)
{

	/* FIXME: blk-mq.hによれば、直接設定してはいけないメンバ */
	rq->__sector = h->sector;
	rq->__data_len = h->iolength;
	
/*P1021046 delete*/

	rq->nr_phys_segments = rpl_cmnd->nr_pages;

	rq->end_io_data = rpl_cmnd;
}


/* [Sec] Write要求*/
blk_status_t hvr_vol_write_remote(			/*P1020732*/
	struct hvr_rpl_cmnd *cmnd,			/*P1020732*/
	hvr_endio_callback_fn hvr_endio_cb_fn)		/*P1020732*/
{
	int i;
	blk_status_t rc;
	size_t ret;
	struct hvr_rpl_device *hrdev;
	struct hvr_vol_device *vdev;
	struct request *rq;

	unsigned long int irq_rdev;
	unsigned long int irq_cmnd;

	int rpl_id_local;

	struct hvr_t_vol_write_remote trc_data;			/*P1010118*/

	hrdev = cmnd->hrdev;
	vdev = cmnd->hvdev_remote;
	cmnd->req_local->end_io = hvr_endio_cb_fn;		/*P1020732*/

	rq = cmnd->req_local;
	rq->bio = bio_alloc_bioset(rq->q->disk->part0, 
				cmnd->nr_pages, /* bi_vcnt*/
				0,              /* bi_opf */
				GFP_KERNEL,     /* GFP_xx flags*/
				&fs_bio_set);   /* bio_set */

	/* bio完了時の起動関数をセット */
	rq->bio->bi_end_io = hvr_end_clone_bio;

	/* pageをbioに設定する */
	for (i = 0; i < cmnd->nr_pkts; i++) {
		ret = bio_add_page(rq->bio,     /* 対象bio  */
				cmnd->pages[i], /* pages */
				cmnd->payload_len[i], /* 有効データの長さ*/
				0);             /* offset  */

		if (ret != cmnd->payload_len[i]) {
			pr_transp_err("bio_add_page error\n");
			rc = BLK_STS_IOERR;
			goto write_err_exit;
		}
	}

	/* Block層が監視するIOタイムアウトを無効化することで、		P1021044
	 * NVMeドライバでIOタイムアウトを制御させないようにする 	P1021044*/
	rq->timeout = HVR_BLK_NO_TIMEOUT_VALUE;				/*P1021044*/

	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	spin_lock_irqsave(&cmnd->cmnd_lock, irq_cmnd);
	/* 初回のIO発行時刻を保存する */
	rpl_id_local = hvr_get_hvdev_rpl_id(hrdev, HVR_VOL_TYPE_LOCAL);
	cmnd->rcount[rpl_id_local].first_io_issue_time = jiffies;
	
	/* リトライ時に再設定するためIO長とLBAを保持する */		/*P1021044*/
	cmnd->__data_len = cmnd->req_local->__data_len;			/*P1021044*/
	cmnd->__sector = cmnd->req_local->__sector;			/*P1021044*/
	cmnd->cmd_flags = cmnd->req_local->cmd_flags;			/*P1021245*/
	spin_unlock_irqrestore(&cmnd->cmnd_lock, irq_cmnd);
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);

	/* ボリュームへI/O要求 */
	rc = hvr_insert_cloned_request(cmnd->req_local);
	if (rc != BLK_STS_OK) {
		pr_transp_err("Failed to write request on secondary.\n");
		goto write_err_exit;	
	}

	hvr_repl_trc(hrdev, HVR_T_VOL_WRITE_REMOTE, &trc_data, sizeof(trc_data));	/*P1010118*/

	return BLK_STS_OK;

write_err_exit:
	/* write要求失敗。write完了処理を起動 */
	//cmnd->type = HVR_RCMND_STATE_SEC_WRITE_CMPL;
	cmnd->blk_status = rc;
	return rc;
}

/******************************************************************************/
/* 受信ハンドラのwork */
/******************************************************************************/
/*# ********************************************************************
[Pri→Sec]request データ受信ハンドラ(pkt①) work
***********************************************************************/
int hvr_s_recv_wdata_seg_work(
	struct hvr_packet_cmn_hdr *cmn_hdr,
	struct page *pages)
{
	struct hvr_base *base;

	struct hvr_pkt_wdata_hdr *hdr;
	int rc;
	struct hvr_t_s_recv_wdata_seg_work_interr trc_data1;

	base = hvr_get_hvr_base();	
	
	if (cmn_hdr == NULL) {
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_S_RECV_WDATA_SEG_WORK_INTERR,
			&trc_data1, sizeof(trc_data1));
		return -EINVAL;
	}
	
	hdr = (struct hvr_pkt_wdata_hdr *)cmn_hdr;
	rc = hvr_recv_wdata_seg(hdr, pages);
	if (rc != 0) {
		/* エラー終了時はデータ領域を解放する */
		/*P1010509 delete*/
		if (pages != NULL) {
			mempool_free(pages, &base->page_pool);
		}
		hvr_dec_recv_pkt_count(NULL, __LINE__, -1);	/*P1021291*/
	}
	/* ヘッダは本関数の呼び出し元で解放する */

	return 0;
}

/*# ********************************************************************
[Pri→Sec]擬似デバイスI/O完了(pkt③)受領ハンドラ work
***********************************************************************/
int hvr_s_recv_wdata_cmpl_work(
	struct hvr_packet_cmn_hdr *cmn_hdr,
	struct page *pages)
{
	struct hvr_base *base;
	struct hvr_pkt_io_cmpl_hdr *hdr;
	int rc;
	struct hvr_t_s_recv_wdata_cmpl_work_interr trc_data1;

	base = hvr_get_hvr_base();

	if (cmn_hdr == NULL) {
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_S_RECV_WDATA_CMPL_WORK_INTERR,
			&trc_data1, sizeof(trc_data1));
		return -EINVAL;
	}
	
	hdr = (struct hvr_pkt_io_cmpl_hdr *)cmn_hdr;
	rc = hvr_recv_wdata_cmpl(hdr, pages);
	/* データ領域を解放する */
	if (pages != NULL) {
		mempool_free(pages, &base->page_pool);
		/*P1010509 delete*/
	}
	return 0;
}

/*# ********************************************************************
[Pri→Sec] 管理領域更新パケット受信処理本体(カーネルスレッド) work
***********************************************************************/
int hvr_s_recv_mngdata_seg_work(			/*P1020732*/
	struct hvr_packet_cmn_hdr *cmn_hdr,
	struct page *pages)
{
	struct hvr_base *base;				/*P1020732*/
	struct hvr_pkt_wdata_hdr *hdr;
	int rc;
	struct hvr_t_s_recv_mngdata_seg_work_interr trc_data1;
	
	
	base = hvr_get_hvr_base();			/*P1020732*/
	
	if (cmn_hdr == NULL) {
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_S_RECV_MNGDATA_SEG_WORK_INTERR,
			&trc_data1, sizeof(trc_data1));
		return -EINVAL;				/*P1020732*/
	}

	hdr = (struct hvr_pkt_wdata_hdr *)cmn_hdr;
	rc = hvr_recv_mngdata_seg(hdr, pages);
	
	/* データ領域を解放する */			/*P1020732*/
	if (pages != NULL) {				/*P1020732*/
		mempool_free(pages, &base->page_pool);	/*P1020732*/
	}						/*P1020732*/
	/* ヘッダは本関数の呼び出し元で解放する */	/*P1020732*/
	return 0;					/*P1020732*/
}


/*# *******************************************************************
プライマリ側の受信パケットの処理関数
**********************************************************************/
/*# ****************************************************************************
プライマリ側で受信したパケットの共通処理

返り値
 なし
ロック
 必須条件:      無し
 確保解放:      ■関数成功時
 		　無し
 		■関数失敗時
 		　hrdev->hrdev_lock, rcmnd->cmnd_lock
 解放確保:      無し
 確保のみ:      ■関数成功時
 		　hrdev->hrdev_lock, rcmnd->cmnd_lock
 		■関数失敗時
		　無し
 解放のみ:      無し

特記事項
  本関数は成功時にhrdev->hrdev_lockとrcmnd->cmnd_lockのロックを保持した状態でリターンする
*******************************************************************************/
int hvr_p_proc_common(
	struct hvr_packet_cmn_hdr *h,	/* ヘッダ */
	struct page *pages,		/* ペイロード */
	struct hvr_rpl_device **hrdev_ptr,	/*取得したrdevのアドレスの格納先 */
 	struct hvr_rpl_cmnd **rcmnd_ptr,	/*取得したrcmndのアドレスの格納先 */
	unsigned long *irq)
{
	int rc;
	struct hvr_base *base;
	struct hvr_pkt_cmpl_or_bm_hdr *hdr;
	
	struct hvr_rpl_device *hrdev;
	struct hvr_rpl_cmnd *rcmnd;
	
	base = hvr_get_hvr_base();
	hdr = (struct hvr_pkt_cmpl_or_bm_hdr *)h;

	rc = 0;
	/* Todo:共通化したい */
	/* 受信パケットからrdevを特定する */
	/* rdevが既に解放済みの場合は何もしない*/
	*hrdev_ptr = hvr_get_rdev_by_id(hdr->dev_id);
	if (*hrdev_ptr == NULL) {
		return 1;
	}
	
	hrdev = *hrdev_ptr;
	
	spin_lock_irqsave(&hrdev->hrdev_lock, *irq);
	rc = hvr_p_check_ioseq_completed(hrdev, hdr->ioseq);
	if (rc != 0) {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, *irq);
		return 2;
	}
	/* 擬似デバイス削除済みの場合は受信パケットを処理しない */
	if (hrdev->dev_deleted != 0) {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, *irq);
		return 3;
	}
	/* rcmnd発行済を取得する */
	*rcmnd_ptr = hvr_p_get_rcmnd_by_hdr(hrdev, hdr);
	/* ヘッダのIOシーケンス番号に対応するrcmndが
	 * 既に完了していた場合は何もしない
	 */
	if (*rcmnd_ptr == NULL) {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, *irq);
		return 4;
	}

	rcmnd = *rcmnd_ptr;

	spin_lock(&rcmnd->cmnd_lock);
	if (rcmnd->p_to2_retryout != 0) {
		spin_unlock(&rcmnd->cmnd_lock);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, *irq);
		return 5;
	}

/*P1020833 begin*/
	/* IOシーケンスにあるrcmndがIOが強制終了処理中にタイムアウトした場合
	 * 受信したセカンダリのIO結果を無視しIO強制終了を優先する */
	if (rcmnd->p_io_cancel_flag_remote != HVR_RCMND_IOC_NONE) {
		spin_unlock(&rcmnd->cmnd_lock);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, *irq);
		return 6;
	}
/*P1020833 end*/

/*P1020986 begin*/
	/* pkt②完了通知が既に受信済みの場合は処理しない */
	if (rcmnd->p_pkt2_complete == 1) {
		spin_unlock(&rcmnd->cmnd_lock);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, *irq);
		return 7;
	}
/*P1020986 end*/
	return 0;
}

/*# ****************************************************************************
受信ビットマップ通知のパケットから、受信ビットマップをプライマリに反映する

返り値
 なし
ロック
 必須条件:      無し
 確保解放:      hrdev->hrdev_lock, rcmnd->cmnd_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
  無し
*******************************************************************************/
int hvr_p_proc_bm_recv(
	struct hvr_packet_cmn_hdr *h,	/* 共通ヘッダ+個別ヘッダ部 */
	struct page *pages)		/* ペイロード部(存在しないためNULL)) */
{
	struct hvr_rpl_device *hrdev;
	struct hvr_rpl_cmnd *rcmnd;
	unsigned long irq;

	struct hvr_base *base;
	struct hvr_pkt_cmpl_or_bm_hdr *hdr;

	int rc;
	
	base = hvr_get_hvr_base();

	hdr = (struct hvr_pkt_cmpl_or_bm_hdr *)h;
	
	rc = hvr_p_proc_common((struct hvr_packet_cmn_hdr *)hdr, NULL, &hrdev,	/*P1021032*/
			&rcmnd, &irq);
	if (rc != 0) {
		/*P1010509 delete*/
		return 0;
	}

	bitmap_copy(rcmnd->recv_pkt_bitmap, hdr->recv_bm, HVR_RECV_BM_BITS);
	rcmnd->p_bm_recieved++;

	spin_unlock(&rcmnd->cmnd_lock);
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
	
	/*P1010509 delete*/
	return 0;
}

/*# ****************************************************************************
secondary→primaryへの管理領域更新完了通知のパケットに格納される実行結果から
HAモニタ経由のstale化要求を発行するか判定する

返り値
 なし

ロック
 必須条件:      無し
 確保解放:      hrdev->hrdev_lock, rcmnd->cmnd_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
  無し
*******************************************************************************/
int hvr_p_proc_rplmng_upd_done(
	struct hvr_packet_cmn_hdr *h,	/* 共通ヘッダ+個別ヘッダ部 */
	struct page *pages)		/* ペイロード部(存在しないためNULL)) */
{
	struct hvr_rpl_device *hrdev;
	struct hvr_rpl_cmnd *rcmnd;
	unsigned long irq;

	struct hvr_base *base;
	struct hvr_pkt_cmpl_or_bm_hdr *hdr;

	int rc;
	struct hvr_t_proc_rplmng_upd_done trc_data1;
	
	trc_data1.label = 10;				/*P1020732*/
	hvr_global_trc(HVR_TRC_MAIN, 			/*P1020732*/
		HVR_T_PROC_RPLMNG_UPD_DONE,		/*P1020732*/
		&trc_data1, sizeof(trc_data1));		/*P1020732*/
	
	base = hvr_get_hvr_base();
	hdr = (struct hvr_pkt_cmpl_or_bm_hdr *)h;
	
	rc = hvr_p_proc_common((struct hvr_packet_cmn_hdr *)hdr, pages, &hrdev,
			&rcmnd, &irq);
	if (rc != 0) {
		/*P1010509 delete*/
		return 0;
	}

	spin_unlock(&rcmnd->cmnd_lock);				/*P1020732*/
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);	/*P1020732*/

	/*P1010509 delete*/
	return 0;
}

/*# ****************************************************************************
受信ビットマップ通知のパケットから、受信ビットマップをプライマリに反映する

返り値
 なし
ロック
 必須条件:      無し
 確保解放:      hrdev->hrdev_lock, rcmnd->cmnd_lock, dsm->rpl_dev_lock *P1021512*
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
  無し
*******************************************************************************/
int hvr_p_proc_wcmpl(
	struct hvr_packet_cmn_hdr *h,	/* 共通ヘッダ+個別ヘッダ部 */
	struct page *pages)		/* ペイロード部(存在しないためNULL)) */
{
	struct hvr_rpl_device *hrdev;
	struct hvr_rpl_cmnd *rcmnd;
	unsigned long irq;

	struct hvr_base *base;
	struct hvr_pkt_cmpl_or_bm_hdr *hdr;

	int rc;
	int id_remote;
	struct hvr_dsm_rdev	*dsm_rdev;			    /*P1021512*/
	bool			dsm_r_locked;			    /*P1021512*/


	base = hvr_get_hvr_base();
	hdr = (struct hvr_pkt_cmpl_or_bm_hdr *)h;

/*P1021512 begin*/
	dsm_r_locked = false;
	if(hdr->ioresult != BLK_STS_OK) {
		dsm_rdev = &base->dsm_table->dsm_rdev[hdr->dev_id];
		rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
		if ( rc != 0 ) {
			panic("KALVxxxx-E: Failed to handle online-secondary I/O error due to critical resource busy. errcode=%px,%d\n", &dsm_rdev->rpl_dev_lock, hdr->dev_id);
		}
		dsm_r_locked = true;
	}
/*P1021512 end*/

	rc = hvr_p_proc_common((struct hvr_packet_cmn_hdr *)hdr, pages, &hrdev,
			&rcmnd, &irq);
	if (rc != 0) {
		/*P1010509 delete*/
		goto out_dsm_r_unlock;				    /*P1021512*/
	}

/*P1020833 begin*/
	/*IO強制終了処理中にIOが完了した事を記録する*/
	if (hrdev->io_cancel == 1) {
		rcmnd->p_io_cancel_flag_remote = HVR_RCMND_IOC_IODONE;
	}
/*P1020833 end*/

	/* セカンダリからIO完了通知を受信した事を記録する */
	rcmnd->p_pkt2_complete = 1;
	id_remote = hvr_get_hvdev_rpl_id(hrdev, HVR_VOL_TYPE_REMOTE);	/*P1020733*/
	rcmnd->complete_io[id_remote] = 1;				/*P1020733*/

	/* セカンダリ側のIO結果を保存する */
	rcmnd->p_blk_status_remote = hdr->ioresult;

	/* セカンダリ側のIOがエラーの場合は
	 * セカンダリ側IOエラー終了時の共通処理を呼び出す
	 */
	if (hdr->ioresult != BLK_STS_OK) {
/*P1021422 begin*/
		if ((rcmnd->p_req_rpl->cmd_flags & HVR_REQ_PRV_OUT) != HVR_REQ_PRV_OUT) {
			rc = hvr_p_sec_error_handle_dsm_r_nolocked(rcmnd, hrdev); /*P1021512*/
			/* 管理領域を更新する場合はreturnする*/
			if (rc == 1) {
				spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
				/*P1010509 delete*/
				goto out_dsm_r_unlock;		    /*P1021512*/
			}
			/*hvr_p_sec_error_handle()内でrcmnd_lockを解放済みだが、
			 *hvr_try_complete_req()内でrcmnd_lockを	P1020824
			 *アンロックするため再度確保する */		/*P1020824*/
			spin_lock(&rcmnd->cmnd_lock);
		} else {
			/* syncオペレーションのIOの場合は、管理領域更新の判断等はスキップして即IOエラー*/
			rcmnd->blk_status = BLK_STS_IOERR;
			rcmnd->p_blk_status_remote = BLK_STS_IOERR;
		}
/*P1021422 end*/
	}
	
	spin_unlock(&hrdev->hrdev_lock);

	if (rcmnd->p_rmng_upd_status == HVR_RMNG_UPD_NONE) {
		/*P1020733 start*/
		/*すでにタイムアウトしていたら、キャンセルされているため何もしない*/
		if (rcmnd->canceled_io[(id_remote + 1) % HVR_RPL_MAX_DEV] != 1) {
			hvr_try_complete_req(hrdev, rcmnd, 	/*P1020824*/
				HVR_IODONE_TYPE_VOL_REMOTE, irq);
		}
		else {
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
		}
		/*P1020733 end*/
	} else {							/*P1010659*/
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);		/*P1010659*/
	}
	/* ヘッダは本関数の呼び出し元で解放する */
	/*P1010509 delete*/

out_dsm_r_unlock:						    /*P1021512*/
	if (dsm_r_locked == true) {				    /*P1021512*/
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);	    /*P1021512*/
	}							    /*P1021512*/

	return 0;
}

/******************************************************************************/
/* 受信ハンドラ */
/*   受信ハンドラでは、パケットを受信のみを行い速やかにリターンする。 */
/*   (次のパケット受信に回し、パケットドロップによる性能劣化を防ぐ) */
/*   受信後に必要な後続タスクは非同期実行とすること。*/
/******************************************************************************/
/*# ********************************************************************
[Pri→Sec]request データ受信ハンドラ(pkt①)

返り値
 0:		成功
 -ENOENT:	hrdevが存在しない
 -EALREADY:	受信したパケットは過去に受信済みであった
 -ENOMEM:	メモリ不足

ロック
 必須条件:	無し
 確保解放:	cmnd_lock、hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 返り値が非0の場合は、呼び出し元でパケット、データ領域の解放を行う。
***********************************************************************/
int hvr_recv_wdata_seg(
	struct hvr_pkt_wdata_hdr *hdr,
	struct page *pages)
{
	struct hvr_pkt_wdata_hdr *h;
	struct hvr_rpl_device *hrdev;
	struct hvr_vol_device *hvdev;
	struct hvr_rpl_cmnd *rcmnd;
	struct hvr_rpl_cmnd *rcmnd_itr;
	struct hvr_rpl_cmnd *rcmnd_prealloced;	/* 事前確保したrcmnd */
	int rcmnd_prealloced_used;		/* 事前確保したrcmndが使用された事を示すフラグ */

	unsigned long irq_rdev;
	unsigned long irq;
	unsigned int is_bm_full;
	int rc;
	int rpl_id;						/*P1010126*/
	struct hvr_t_recv_wdata_seg_enter trc_data1;
	struct hvr_t_recv_wdata_seg_ret   trc_data2;
	struct hvr_t_recv_wdata_seg_err   trc_data3;
	struct hvr_t_recv_wdata_seg_status_err trc_data4;

	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	int			dsm_host_id;

	unsigned int		cmd_flags;			/*P1021046*/

	rcmnd_prealloced_used = 0;

	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	memset((void *)&trc_data3, 0, sizeof(trc_data3));
	memset((void *)&trc_data4, 0, sizeof(trc_data4));

	
	/* 受信したパケットの中のIO発行先(hrdevのID)からhrdevを特定する。*/
	h = (struct hvr_pkt_wdata_hdr *)hdr;
	
	hrdev = hvr_get_rdev_by_id(h->dev_id);
	if (hrdev == NULL) {
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -ENOENT;
		trc_data3.dev_id = h->dev_id;
		
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_RECV_WDATA_SEG_ERR,
			&trc_data3, sizeof(trc_data3));
		
		return -ENOENT;
	}

	trc_data1.ioseq = h->ioseq;				    /*P1020955*/
	trc_data1.pri_rcmnd = (struct hvr_rpl_cmnd *)((uintptr_t)h->p_rcmnd_addr); /*P1020955*/
	trc_data1.pkt_seqno = h->pkt_seqno;			    /*P1020955*/
	trc_data1.nr_pkt = h->nr_pkts;				    /*P1020955*/
	hvr_repl_trc(hrdev,					    /*P1020955*/
		HVR_T_RECV_WDATA_SEG_ENTER,			    /*P1020955*/
		&trc_data1, sizeof(trc_data1));			    /*P1020955*/

	/* rcmndのメモリを事前確保する。
	 * 事前確保したrcmndは、受信したパケットが初めて受信するシーケンス番号で
	   ある場合(hvr_alloc_rpl_cmnd()を呼び出す場合)のみ使用する。
	   それ以外の場合はこのrcmndは使用せず、本関数終了時点で解放する。 */
	rcmnd_prealloced = hvr_prealloc_rpl_cmnd();
	if (rcmnd_prealloced == NULL) {
		return -ENOMEM;
	}
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);
		return -EIO;
	}

	/* rdev_lock確保 */
	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	/* EBS2のidを確保しておく */
	rpl_id = hvr_get_hvdev_rpl_id(hrdev, HVR_VOL_TYPE_LOCAL);
	
	hvdev = hrdev->hvdevs[rpl_id];				/*P1010676*/

	/* hrdev構造体に擬似デバイス削除済みフラグが
	 * セットされている場合は、受信したパケットを読み捨てる
	 */
	if (hrdev->rinfo.rpl_deleted == HVR_RPL_DELETED_ON) {
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -ENOENT;
		trc_data3.rpl_deleted = hrdev->rinfo.rpl_deleted;
		strncpy(trc_data3.rpl_name, hrdev->devname, 
			HVR_MAX_REPLI_DEVICENAME);
		
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);		/*P1010635*/
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_RECV_WDATA_SEG_ERR,
			&trc_data3, sizeof(trc_data3));
		hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);
		return -ENOENT;
	}
	
	/* 完了済seqnoから既に完了したIOのパケットかどうかを確認する。*/
	rc = hvr_s_check_ioseq_completed(hrdev, h->ioseq);
	
	if (rc == 1) {
		/* 完了済みの場合はそのパケットを読み捨てる*/
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -EALREADY;
		trc_data3.h_ioseq = h->ioseq;
		trc_data3.rdev_ioseq = hrdev->ioseq;
		strncpy(trc_data3.rpl_name, hrdev->devname, 
			HVR_MAX_REPLI_DEVICENAME);
		
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_RECV_WDATA_SEG_ERR,
			&trc_data3, sizeof(trc_data3));
		hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);
		return -EALREADY;
	}
	
	dsm_host_id = hvr_get_dsm_host_by_hostname(base->self_host.hostname, hrdev->id);
	if (dsm_host_id == -1) {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);
		return -EFAULT;
	}

/*P1020726 begin*/
	/* 本来新規にボリュームへWriteしてはならないタイミングで
	 * パケット①を受信しWriteしてしまう事によるデータ破壊を防ぐために
	 * 以下のいずれかの条件に当てはまる場合はパケット①を処理せず破棄する
	 * a. rpl_statusがstaleである
	 * b. activityがonline-secondary以外である
	 * c. 擬似デバイスがonline化処理中である
	 */
/*P1020726 end*/
/*P1021249 begin*/
	if ((dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status == HVR_RPL_STATE_STALE) ||
		(((dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity	/*P1020726*/
			!= HVR_RPL_ACT_ONLINE_SECONDARY) ||	/*P1020726*/
			(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].online_inprogress 			/*P1020726*/
				!= HVR_ONLINE_INPROGRESS_OFF)) &&	/*P1021249*/
				(h->online_dirty_write_in_progress == 0))) {				/*P1021249*/
				/* 発行不可の場合は受信したパケットを読み捨てる */
		trc_data4.line_num = __LINE__;
		trc_data4.rc = -EIO;
		strncpy(trc_data4.rpl_name, hrdev->devname, 
			HVR_MAX_REPLI_DEVICENAME);
		trc_data4.rpl_status = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status;
		trc_data4.activity = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity;
		
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_RECV_WDATA_SEG_STATUS_ERR,
			&trc_data4, sizeof(trc_data4));
		hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);

		return -EIO;
	}
	rcmnd = NULL;
	/* 受信したパケットのIO発行順seqnoに対応するrcmndが存在するか確認する */
	list_for_each_entry(rcmnd_itr, &hrdev->alloc_rpl_cmnd_head, entry) {
		if (rcmnd_itr->ioseq == h->ioseq) {
			rcmnd = rcmnd_itr;
			break;
		}
	}
	if ((rcmnd == NULL) || (rcmnd->ioseq != h->ioseq)) {
		/* 対応するrcmndがない場合(初めて受信した場合)はrcmndを確保する */
		rcmnd = hvr_alloc_rpl_cmnd(NULL, hrdev, rcmnd_prealloced);
		if (rcmnd == NULL) {
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);	/*P1021020*/
			/* メモリ不足で確保に失敗した場合はI/O発行しない */
			/* 独自トレースはhvr_alloc_rpl_cmnd内で採取済み  */
			hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);
			return -ENOMEM;			/*P1020705*/
		}

		rcmnd_prealloced_used = 1;

		rcmnd->nr_pages = h->nr_pkts * HVR_PKT_DATA_NUM_PAGES;
		rcmnd->nr_pkts = h->nr_pkts;
		rcmnd->data_len = h->iolength;
		rcmnd->ioseq = h->ioseq;

		/* プライマリ側のrequest構造体のアドレスを保存する */
		rcmnd->s_prim_rcmnd_addr = h->p_rcmnd_addr;

		/* 確保済みrpl_cmndリストに登録 */
		list_add(&rcmnd->entry, &hrdev->alloc_rpl_cmnd_head);

		rcmnd->rcmnd_refcount++;	/* a:パケット受信中 */

/*P1020992 begin*/
		/* セカンダリ側のタイムアウト値の設定
		 * EBS2へのWriteはrpl_timeout値内で打ち切られるよう
		 * リトライアウトまでの時間はrpl_timeoutの90%とし、
		 * リトライ間隔はrpl_timeoutの90%よりvol_wr_timeoutが
		 * 長かった場合、rpl_timeoutの90%とする
		 * パケット送信のプライマリ側のWrite打切りまで続けられるよう	P1020986
		 * リトライアウトまでの時間はrpl_timeoutと			P1020986
		 * vol_wr_timeout * (1 + vol_wr_rcount)の大きい方の150%とする	P1020986
		 */
/*P1021019 begin*/
		rcmnd->rcount[rcmnd->rpl_id_local].retryout_time =
			jiffies +
			HVR_MSEC_TO_HZ(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_timeout * 90);
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_timeout * 90 <
			dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].vol_wr_timeout * 100) {
			rcmnd->s_tm_local_io_to_hz = HVR_MSEC_TO_HZ(
				dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_timeout * 90);
		} else {
			rcmnd->s_tm_local_io_to_hz = HVR_MSEC_TO_HZ(
				dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].vol_wr_timeout * 100);
		}
/*P1020986 begin*/
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_timeout <
			dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].vol_wr_timeout *
			(1 + dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].vol_wr_rcount)) {
			rcmnd->rcount[rcmnd->rpl_id_pair].retryout_time =
				jiffies +
				HVR_MSEC_TO_HZ(
					dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].vol_wr_timeout *
					(1 + dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].vol_wr_rcount) *
					150);
		} else {
			rcmnd->rcount[rcmnd->rpl_id_pair].retryout_time =
				jiffies +
				HVR_MSEC_TO_HZ(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_timeout * 150);
		}
/*P1020986 end*/
/*P1021019 end*/
	}
	hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
/*P1020992 end*/
	
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	
	/* 受信bitmapを確認して既に受信済みのパケットかどうかを確認する。 */
	if (test_bit(h->pkt_seqno, rcmnd->recv_pkt_bitmap)) {
		/* 受信済みであればそのパケットを読み捨てる */
		/* ビットの位置、セグメント位置情報、データサイズなども採取する */
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -EALREADY;
		trc_data3.pkt_seqno = h->pkt_seqno;	/*P1021032*/
		strncpy(trc_data3.rpl_name, hrdev->devname, 
			HVR_MAX_REPLI_DEVICENAME);
		
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);

		/* 出力先はMAIN面でよいか？ */
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_RECV_WDATA_SEG_ERR,
			&trc_data3, sizeof(trc_data3));
		/* 事前確保したrcmndを使用していない場合のみ解放する */
		if (rcmnd_prealloced_used == 0) {
			hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);
		}

		return -EALREADY;
	} else {
		/* 受信したパケットのユーザデータ部(page)のアドレスをrcmndに保持する */
		rcmnd->pages[h->pkt_seqno] = pages;
		/* ペイロード部のユーザーデータのサイズ保持する */
		rcmnd->payload_len[h->pkt_seqno] = h->pkt_wdata_size;
		/* 受信しておらず、今回初回受信のため、bitmapを更新していく */
		bitmap_set(rcmnd->recv_pkt_bitmap, h->pkt_seqno, 1);
		
		/* 受信bitmapが全てのパケット受信済みになったか確認する */
		is_bm_full = bitmap_full(rcmnd->recv_pkt_bitmap,
					 rcmnd->nr_pkts);
		
		if (is_bm_full != 0) {
			/* 必要なパケットをすべて受信済みのため、EBS2へwriteする。 */
			rcmnd->rcmnd_refcount++;	/* b:EBS2へのIO中 */
			hvr_dec_rcmnd_refcount(rcmnd);	/* a:パケット受信完 */

/*P1020726 begin*/
			/* ボリュームへWrite仕掛中のIO数をインクリメントする
			 * このカウンタは、仕掛中のWriteが残っている状態で
			 * 擬似デバイスのonline-secondaryからonline-primaryへの変更要求が
			 * された場合でも、仕掛中のWriteがすべて完了するまで
			 * online化処理を待機させるのに使用される。*/
			hrdev->s_inprogress_wrio++;
/*P1020726 end*/
			
			/* メモリ確保前にアンロックし、割り込み禁止を解除する */
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
/*P1021046 begin*/
			/* syncオペレーションによるユーザデータIO(HVR_REQ_PRV_*がON)の場合は
			 * NVMeドライバがパススルー要求として処理してしまう事を防ぐために
			 * REQ_OP_DRV_*フラグはONにせず、REQ_OP_{READ,WRITE}のみをONにする。
			 */
			if ((h->cmd_flags & HVR_REQ_PRV_OUT) == HVR_REQ_PRV_OUT) {		/*P1021076*/
				cmd_flags = REQ_OP_WRITE | HVR_REQ_FAILFAST;
			} else if ((h->cmd_flags & HVR_REQ_PRV_IN) == HVR_REQ_PRV_IN) {		/*P1021076*/
				cmd_flags = REQ_OP_READ | HVR_REQ_FAILFAST;
			} else {
				cmd_flags = h->cmd_flags | HVR_REQ_FAILFAST;
			}

			/* EBS2へのIO用のrequsetを確保する */
			rcmnd->req_local = blk_mq_alloc_request(hvdev->rq, cmd_flags, 0); /*P1021044*/
/*P1021046 end*/
			/* requsetを初期化 */
			hvr_init_remote_request(rcmnd->req_local, h, rcmnd);
			
/*P1010126 begin*/
			/* rdev_lock確保 */
			spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
			/* 種別がパーティションであればIO開始位置にパーティション先頭オフセットを加算する */
			if (hrdev->hvdevs[rpl_id]->device_type == HVR_DEVICE_TYPE_PARTITION) {	/*P1010676*/
				rcmnd->req_local->__sector = 
					rcmnd->req_local->__sector + 
					hrdev->hvdevs[rpl_id]->part_sec_start;			/*P1010676*/
			}
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
/*P1010126 end*/

/*P1020996 begin*/
			spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
			/* リトライ時にIOセクタを保持する */			/*P1021044*/
			rcmnd->sector = rcmnd->req_local->__sector;		/*P1021044*/

			rcmnd->rcmnd_refcount++;	/* c:EBS2へのIOタイマ起動中 */
			
			/* TO_S1_EBS2へのIOタイマ設定済みフラグ」をonにして、
			 * TO_S1(EBS2へのIO完了タイマ)起動する
			 */
			hvr_add_timer(HVR_TM_S_LOCAL_IO, rcmnd);
			
			/* リトライ時に起動する関数を設定する*/			/*P1021044*/
			rcmnd->retry_fn = hvr_retry_io_local_userio;		/*P1021044*/
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
/*P1020996 end*/

			/* ⑥ bioを確保して、受信したデータのpageをそのbioにマップしてrequsetに設定する。*/
			/* ⑦ EBS2へIOを発行(blk_mq_insert_cloned_request)する。*/
			rc = hvr_vol_write_remote(rcmnd, hvr_end_s_local_rq);	/*P1020732*/
			if (rc != BLK_STS_OK) {
				pr_transp_err("Failed to write request on secondary.\n");
				spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev); /*P1020726*/
				/* Writeの発行に失敗したため、			P1020726
				 * Write仕掛中のIO数をデクリメントする 		P1020726 */
				hvr_dec_s_inprogress_wrio(hrdev);		/*P1020726*/
				spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev); /*P1020726*/
			}

		} else {
			/* 全てのパケットを受信していない場合 */
			/* TO_S2_受信ビットマップ送信待ち用のタイマ設定済みフラグが
			 * onの場合はcmnd_lock(IO)、rdev_lockを解放してリターンする。
			 */
			if (rcmnd->s_tm_bm_io_status == HVR_TM_STS_ACTIVE) {
				/*独自トレース*/
				trc_data3.line_num = __LINE__;
				trc_data3.rc = 0;
				strncpy(trc_data3.rpl_name, hrdev->devname, 
					HVR_MAX_REPLI_DEVICENAME);
				
				spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
				spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
				
				/*P1020955 begin*/
				/*FIXME: 採取量が過剰。採取している情報も採取先も
				         タイミングも正常パスなのにERRがついてるのも
				         NGなため一旦削除 */
				// hvr_global_trc(HVR_TRC_MAIN,
				// 	HVR_T_RECV_WDATA_SEG_ERR,
				// 	&trc_data3, sizeof(trc_data3));
				/*P1020955 end*/

				/* 既にタイマ監視は設定済みのため、成功で返る */

				/* 事前確保したrcmndを使用していない場合のみ解放する */
				if (rcmnd_prealloced_used == 0) {
					hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);
				}
				return 0;
			}
			/* 新規にタイマ監視を設定する */
			rcmnd->rcmnd_refcount++;	/* c:受信bitmapタイマー起動 */
			
			/* TO_S2_受信ビットマップ送信待ち用のタイマ設定済みフラグをon
			 * TO_S2(受信ビットマップ送信待ち用のタイマ)を起動する(add_timer)
			 */
			hvr_add_timer(HVR_TM_S_BM_IO, rcmnd);
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		}
	}
	
	trc_data2.line_num = __LINE__;
	trc_data2.rc = 0;
	hvr_repl_trc(hrdev,					    /*P1020955*/
		HVR_T_RECV_WDATA_SEG_RET,
		&trc_data2, sizeof(trc_data2));
	/* 事前確保したrcmndを使用していない場合のみ解放する */
	if (rcmnd_prealloced_used == 0) {
		hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);
	}
	return 0;
}

/*P1010693 begin*/
/*# ********************************************************************
引数s_ioseqからe_ioseqまでで該当するioseqのrcmndを完了・解放待ちへ変更する。
(過去にパケットロストやパケット到達順の逆転等により
 解放待ちへ遷移できなかったrcmndを一括で完了・解放待ちにする)

返り値
 なし

ロック
 必須条件:	rdev_lock
 確保解放:	cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
void hvr_s_complete_rcmnd_batch(struct hvr_rpl_device *hrdev, 
		      	        unsigned int s_ioseq, 
	            	        unsigned int e_ioseq)
{
	unsigned long irq;
	struct hvr_rpl_cmnd *rcmnd;
	struct hvr_base *base;


	base = hvr_get_hvr_base();

	list_for_each_entry(rcmnd, &hrdev->alloc_rpl_cmnd_head, entry) {
		if ((hvr_ioseq_compare(rcmnd->ioseq, s_ioseq) >= 0) &&
		    (hvr_ioseq_compare(rcmnd->ioseq, e_ioseq) <= 0) ) {
			spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
			if (rcmnd->rpl_complete_io != HVR_RPL_IO_COMPLETE) {
				/* rcmnd(IO)に擬似デバイスへのIO完了済フラグをセットする */
				rcmnd->rpl_complete_io = HVR_RPL_IO_COMPLETE;
				/* タイマキャンセルとrcmnd解放workqueueを起動する */
				queue_work(base->workqueue,
						&rcmnd->rcmnd_free_work);
			}
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
		}
	}
}
/*P1010693 end*/

/*# ********************************************************************
[Pri→Sec]擬似デバイスI/O完了(pkt③)受領ハンドラ

返り値
 0:	成功
 0以外  未受信

ロック
 必須条件:	無し
 確保解放:	rdev_lock、cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
int hvr_recv_wdata_cmpl(
	struct hvr_pkt_io_cmpl_hdr *hdr,
	struct page *pages)
{
	struct hvr_pkt_io_cmpl_hdr *h;
	struct hvr_rpl_device *hrdev;
	struct hvr_rpl_cmnd *rcmnd_itr;
	struct hvr_rpl_cmnd *rcmnd;
	unsigned long irq_rdev;
	unsigned long irq;
	unsigned int prev_cmpl_ioseq;
	struct hvr_t_recv_wdata_cmpl_enter trc_data1;
	struct hvr_t_recv_wdata_cmpl_ret   trc_data2;
	struct hvr_t_recv_wdata_cmpl_err   trc_data3;

	int rc;
	
	struct hvr_base *base;		/* base構造体 */

	base = hvr_get_hvr_base();
	rc = 0;

	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	memset((void *)&trc_data3, 0, sizeof(trc_data3));
	
	/* 受信したパケットの中のIO発行先(hrdevのID)からhrdevを特定する。*/
	h = (struct hvr_pkt_io_cmpl_hdr *)hdr;

	hrdev = hvr_get_rdev_by_id(h->dev_id);
	if (hrdev == NULL) {
		trc_data3.line_num = __LINE__;
		trc_data3.dev_id = h->dev_id;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_RECV_WDATA_CMPL_ERR,
			&trc_data3, sizeof(trc_data3));

		return -ENOENT;
	}
	
	trc_data1.line_num = __LINE__;				    /*P1020955*/
	hvr_repl_trc(hrdev, 					    /*P1020955*/
		HVR_T_RECV_WDATA_CMPL_ENTER,			    /*P1020955*/
		&trc_data1, sizeof(trc_data1));			    /*P1020955*/

	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	
	/* hrdev構造体の擬似デバイス削除済みフラグがonの場合は
	 * 受信したパケットを読み捨てる
	 */
	if (hrdev->rinfo.rpl_deleted == HVR_RPL_DELETED_ON) {
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -ENOENT;
		trc_data3.rpl_deleted = hrdev->rinfo.rpl_deleted;
		strncpy(trc_data3.rpl_name, hrdev->devname, 
			HVR_MAX_REPLI_DEVICENAME);
		
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_RECV_WDATA_CMPL_ERR,
			&trc_data3, sizeof(trc_data3));
		return -ENOENT;
	}
	/* 完了済seqnoから既に完了したIOのパケットかどうかを確認する。*/
	rc = hvr_s_check_ioseq_completed(hrdev, h->ioseq);
	if (rc == 1) {
		/* 完了済みの場合はそのパケットを読み捨てる */
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -EALREADY;
		trc_data3.h_ioseq = h->ioseq;
		trc_data3.rdev_ioseq = hrdev->ioseq;
		strncpy(trc_data3.rpl_name, hrdev->devname, 
			HVR_MAX_REPLI_DEVICENAME);
		
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_RECV_WDATA_CMPL_ERR,
			&trc_data3, sizeof(trc_data3));
		return -EALREADY;
	}
/*P1010693 begin*/
	/* primary側の完了済みシーケンス番号を反映する */
	if  (hvr_ioseq_compare(h->cmpl_ioseq, hrdev->completed_ioseq) > 0 ){
		prev_cmpl_ioseq = hrdev->completed_ioseq;
		hrdev->completed_ioseq = h->cmpl_ioseq;
		/* rcmndを一括で完了に変更する*/
		hvr_s_complete_rcmnd_batch(hrdev, 
			prev_cmpl_ioseq, hrdev->completed_ioseq);
	}
/*P1010693 end*/

	rcmnd = NULL;
	/* 受信したパケットのIO発行順seqnoに対応するrcmndが存在するか確認する */
	list_for_each_entry(rcmnd_itr, &hrdev->alloc_rpl_cmnd_head, entry) {
		if (rcmnd_itr->ioseq == h->ioseq) {
			rcmnd = rcmnd_itr;
			break;
		}
	}
	if ((rcmnd == NULL) || (rcmnd->ioseq != h->ioseq)) {
		/* rcmndがない場合はすでにrcmnd解放済み、
		 * またはpkt①を受けていないrcmndなのでパケットを読み捨てる
		 */
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -EALREADY;
		trc_data3.h_ioseq = h->ioseq;
		trc_data3.rcmnd_ioseq = 0;
		strncpy(trc_data3.rpl_name, hrdev->devname, 
			HVR_MAX_REPLI_DEVICENAME);
		
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_RECV_WDATA_CMPL_ERR,
			&trc_data3, sizeof(trc_data3));
		return -EALREADY;
	}
	
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	
	if (rcmnd->rpl_complete_io != HVR_RPL_IO_COMPLETE) {	    /*P1010693*/
		/* rcmnd(IO)に擬似デバイスへのIO完了済フラグをセットする */
		rcmnd->rpl_complete_io = HVR_RPL_IO_COMPLETE;
		
		/* タイマキャンセルとrcmnd解放workqueueを起動する */
		queue_work(base->workqueue, &rcmnd->rcmnd_free_work);
	}	 						    /*P1010693*/
	
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
	
	trc_data2.line_num = __LINE__;
	trc_data2.rc = 0;
	hvr_repl_trc(hrdev, HVR_T_RECV_WDATA_CMPL_RET,		    /*P1020955*/
		&trc_data2, sizeof(trc_data2));
	
	return 0;
}

/*# ********************************************************************
 [Pri→Sec] 管理領域更新パケット受信処理本体(カーネルスレッド)

返り値
 0:	成功
 0以外  未受信

ロック
 必須条件:	無し
 確保解放:	hrdev_lock、cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
int hvr_recv_mngdata_seg(
	struct hvr_pkt_wdata_hdr *hdr,
	struct page *pages)
{
	struct hvr_pkt_wdata_hdr *h;
	struct hvr_rpl_device *hrdev;
	struct hvr_vol_device *hvdev;				/*P1020732*/
	struct hvr_rpl_cmnd *rcmnd_itr;
	struct hvr_rpl_cmnd *rcmnd;
	struct hvr_rpl_cmnd *rcmnd_prealloced;	/* 事前確保したrcmnd */
	int rcmnd_prealloced_used;		/* 事前確保したrcmndが使用された事を示すフラグ */

	unsigned long irq_rdev;
	unsigned long irq;

	int rc;
	int rpl_id;						/*P1020732*/
	char *rplmng_iobuf;					/*P1020732*/
	unsigned long long rplmng_lba;				/*P1020732*/
	struct page *rplmng_iobuf_page;	/*管理領域用IOバッファ*//*P1020732*/
	unsigned long long io_lba;				/*P1020732*/
	unsigned int cmd_flags;					/*P1021046*/
	struct hvr_t_recv_mngdata_seg_enter trc_data1;
	struct hvr_t_recv_mngdata_seg_ret   trc_data2;
	struct hvr_t_recv_mngdata_seg_err   trc_data3;
	struct hvr_t_recv_mngdata_seg_seq   trc_data4;
	struct hvr_base *base;		/* base構造体 */
	char *buf;
	struct hvr_mrmng_upd *upd;
	struct hvr_mrmng_upd upd_body;				/*P1021085*/

	struct hvr_dsm_rdev		*dsm_rdev;	/*P1020734*/

	
	base = hvr_get_hvr_base();

	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	memset((void *)&trc_data3, 0, sizeof(trc_data3));
	memset((void *)&trc_data4, 0, sizeof(trc_data4));

	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_RECV_MNGDATA_SEG_ENTER,
		&trc_data1, sizeof(trc_data1));

	rcmnd_prealloced_used = 0;

	/* 受信したパケットの中のIO発行先(hrdevのID)からhrdevを特定する */
	h = (struct hvr_pkt_wdata_hdr *)hdr;
	
	hrdev = hvr_get_rdev_by_id(h->dev_id);
	if (hrdev == NULL) {
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -ENOENT;
		trc_data3.dev_id = h->dev_id;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_RECV_MNGDATA_SEG_ERR,
			&trc_data3, sizeof(trc_data3));
		return -ENOENT;
	}

/*P1020732 begin*/
	/* パケットで送られてくるpagesには
	 * stale要求のフラグだけが設定されている
	 * (管理領域のデータは送られてこない)
	 */
	upd = &upd_body;					/*P1021085*/
	buf = kmap_local_page(pages);
	memcpy(upd, buf, sizeof(struct hvr_mrmng_upd));		/*P1021085*/
	kunmap_local(buf);					/*P1021085*/
	buf = NULL;						/*P1021085*/
/*P1020732 end*/
	
	/* rcmndのメモリを事前確保する。
	 * 事前確保したrcmndは、受信したパケットが初めて受信するシーケンス番号で
	   ある場合(hvr_alloc_rpl_cmnd()を呼び出す場合)のみ使用する。
	   それ以外の場合はこのrcmndは使用せず、本関数終了時点で解放する。 */
	rcmnd_prealloced = hvr_prealloc_rpl_cmnd();
	if (rcmnd_prealloced == NULL) {
/*P1020732 begin*/
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -ENOMEM;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_RECV_MNGDATA_SEG_ERR,
			&trc_data3, sizeof(trc_data3));
/*P1020732 end*/
		return -ENOMEM;
	}

/*P1020732 begin*/
	/* EBS2のidを確保しておく */
	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);	/*P1020831*/
	rpl_id = hvr_get_hvdev_rpl_id(hrdev, 
				      HVR_VOL_TYPE_LOCAL);
	
	hvdev = hrdev->hvdevs[rpl_id];
	
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
	
	/* stale化要求の場合、以下を実施する*/
	/* 共有メモリのrpl_statusがすでにstaleか確認する */
	if (upd->type == HVR_PKT_REQ_MNG_STALE) {
		/* 共有メモリのrpl_statusがすでにstaleか確認し
		 * stale以外であればstaleに変更する
		 */
		rc = hvr_stale_rdev(hrdev, rpl_id);
		
		if (rc != 0) {
			trc_data3.line_num = __LINE__;
			trc_data3.rc = rc;
			spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
			strncpy(trc_data3.rpl_name, 
				hrdev->devname, 
				HVR_MAX_REPLI_DEVICENAME);
			
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_RECV_MNGDATA_SEG_ERR,
				&trc_data3, sizeof(trc_data3));
			
			hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);
			return rc;
		}
	}
/*P1020732 end*/
	/* rdev_lock確保 */
	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];	/*P1020734*/

	/* hrdev構造体の擬似デバイス削除済みフラグがonの場合は
	 * 受信したパケットを読み捨てる
	 */
	if (hrdev->rinfo.rpl_deleted == HVR_RPL_DELETED_ON) {
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -ENOENT;
		trc_data3.rpl_deleted = hrdev->rinfo.rpl_deleted;
		strncpy(trc_data3.rpl_name, hrdev->devname, 
			HVR_MAX_REPLI_DEVICENAME);
		
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_RECV_MNGDATA_SEG_ERR,
			&trc_data3, sizeof(trc_data3));
		hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);
		return -ENOENT;
	}
	/* 完了済seqnoから既に完了したIOのパケットかどうかを確認する */
	rc = hvr_s_check_ioseq_completed(hrdev, h->ioseq);
	
	if (rc == 1) {
		/* 完了済みの場合はそのパケットを読み捨てる */
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -EALREADY;
		trc_data3.h_ioseq = h->ioseq;
		trc_data3.rdev_ioseq = hrdev->ioseq;
		trc_data3.completed_ioseq = hrdev->completed_ioseq;	/*P1020732*/
		strncpy(trc_data3.rpl_name, hrdev->devname, 
			HVR_MAX_REPLI_DEVICENAME);
		
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_RECV_MNGDATA_SEG_ERR,
			&trc_data3, sizeof(trc_data3));
		hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);

		return -EALREADY;
	}
	
	rcmnd = NULL;
	/* 受信したパケットのseqnoに対応するrcmndが存在するか確認する。*/
	list_for_each_entry(rcmnd_itr, &hrdev->alloc_rpl_cmnd_head, entry) {
		if (rcmnd_itr->ioseq == h->ioseq) {
			rcmnd = rcmnd_itr;
			break;
		}
	}
	if ((rcmnd == NULL) || (rcmnd->ioseq != h->ioseq)) {
		/* 存在しない場合(初めて受信した場合)はrcmnd確保する。 */
		/* ★この時点でrequest構造体を確保していないため、hvr_alloc_rpl_cmndは使えない？ */
		rcmnd = hvr_alloc_rpl_cmnd(NULL, hrdev, rcmnd_prealloced);
		rcmnd_prealloced_used = 1;
/*P1020732 begin*/
		/* rcmndへIOに必要な情報を格納する */
		spin_lock(&rcmnd->cmnd_lock);
		
		rcmnd->ioseq = h->ioseq;
		rcmnd->sector = h->sector;
		rplmng_lba = rcmnd->sector;
		
		/* プライマリ側のrcmnd構造体のアドレスを保存する */
		rcmnd->s_prim_rcmnd_addr = h->p_rcmnd_addr;
		
		/* 確保済みrpl_cmndリストに登録 */
		list_add(&rcmnd->entry, &hrdev->alloc_rpl_cmnd_head);
/*P1020732 end*/
		rcmnd->rcmnd_refcount++;	/* a:パケット受信中 */
		spin_unlock(&rcmnd->cmnd_lock);	/*P1020732*/
	} else {
		/* 存在する場合は、同じ要求が届いたということなので、
		 * パケットを読み捨てる。
		 */
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -EALREADY;
		trc_data3.h_ioseq = h->ioseq;
		trc_data3.rcmnd_ioseq = rcmnd->ioseq;
		strncpy(trc_data3.rpl_name, hrdev->devname, 
			HVR_MAX_REPLI_DEVICENAME);
		
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_RECV_MNGDATA_SEG_ERR,
			&trc_data3, sizeof(trc_data3));
		hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);

		return -EALREADY;
	}
	
	/* 受信したパケットの管理領域seqnoが、
	 * 当該hrdevの最新の管理領域seqno以下の場合は、
	 * パケットを読み捨てる。
	 */
	//if (h->rplpmg_seqno <= hrdev->completed_ioseq) {
	if (hvr_ioseq_compare(h->ioseq, hrdev->completed_ioseq) <= 0) {	/*P1020732*/

		trc_data3.line_num = __LINE__;
		trc_data3.rc = -EALREADY;
		trc_data3.h_ioseq = h->ioseq;		/*P1020732*/
		trc_data3.completed_ioseq = hrdev->completed_ioseq;
		strncpy(trc_data3.rpl_name, hrdev->devname, 
			HVR_MAX_REPLI_DEVICENAME);
		
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_RECV_MNGDATA_SEG_ERR,
			&trc_data3, sizeof(trc_data3));
		/* 事前確保したrcmndを使用していない場合のみ解放する */
		if (rcmnd_prealloced_used == 0) {
			hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);
		}
		return -EALREADY;
	}
	
/*P1020798 begin*/
	/* 管理領域更新用のrcmndが使用中の場合は終了する */
	if (hrdev->rinfo.rplmng_rcmnd_status == HVR_RPLMNG_RCMND_INUSE) {
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -EBUSY;
		trc_data3.h_ioseq = h->ioseq;
		trc_data3.rdev_ioseq = hrdev->ioseq;
		trc_data3.completed_ioseq = hrdev->completed_ioseq;
		strncpy(trc_data3.rpl_name, hrdev->devname, 
			HVR_MAX_REPLI_DEVICENAME);
		
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_RECV_MNGDATA_SEG_ERR,
			&trc_data3, sizeof(trc_data3));
		
		/* 事前確保したrcmndを使用していない場合のみ解放する */
		if (rcmnd_prealloced_used == 0) {
			hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);
		}
		
		return -EBUSY;
	}
	
	/* 管理領域IO用rcmnd使用フラグを立てる */
	hrdev->rinfo.rplmng_rcmnd_status = HVR_RPLMNG_RCMND_INUSE;
/*P1020798 end*/
/*P1020732 begin*/
	if (upd->type == HVR_PKT_REQ_MNG_STALE) {
		/* EBS2の管理領域を読み込み、
		 * hvdevの管理領域(キャッシュ)に反映
		 * キャッシュの内容にstale化に必要な情報を設定する
		 */
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		rc = hvr_read_rplmng_and_init_stale(hrdev, hvdev, rplmng_lba);
		spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
		
		if (rc != 0) {
			trc_data3.line_num = __LINE__;
			trc_data3.rc = rc;
			strncpy(trc_data3.rpl_name, 
				hrdev->devname, 
				HVR_MAX_REPLI_DEVICENAME);
			
			hrdev->rinfo.rplmng_rcmnd_status = 	/*P1020798*/
				HVR_RPLMNG_RCMND_FREE;		/*P1020798*/
			
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
			
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_RECV_MNGDATA_SEG_ERR,
				&trc_data3, sizeof(trc_data3));
			
			/* 事前確保したrcmndを使用していない場合のみ解放する */
			if (rcmnd_prealloced_used == 0) {
				hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);
			}
			return rc;
		}
		/* 管理領域更新用要求のIOバッファを確保 */
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);	/*P1020961*/
		rplmng_iobuf_page = mempool_alloc(&base->page_pool, GFP_NOIO);	/*P1021144*/
		spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);	/*P1020961*/

		if (rplmng_iobuf_page == NULL) {
			trc_data3.line_num = __LINE__;
			trc_data3.rc = -ENOMEM;
			strncpy(trc_data3.rpl_name, 
				hrdev->devname, 
				HVR_MAX_REPLI_DEVICENAME);
			
			hrdev->rinfo.rplmng_rcmnd_status = 	/*P1020798*/
				HVR_RPLMNG_RCMND_FREE;		/*P1020798*/
			
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
			
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_RECV_MNGDATA_SEG_ERR,
				&trc_data3, sizeof(trc_data3));
			
			/* 事前確保したrcmndを使用していない場合のみ解放する */
			if (rcmnd_prealloced_used == 0) {
				hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);
			}
			return -ENOMEM;
		}
		
		/* hvr_read_rplmng_and_init_staleで読み込んだ管理領域を
		 * IOバッファにコピーする
		 */
		rplmng_iobuf = kmap_local_page(rplmng_iobuf_page);
		memcpy(rplmng_iobuf, hvdev->rplmng, 
			sizeof(struct hvr_rplmng));
		
		/* kmap_local_pageした領域をunmapする */		/*P1021085*/
		kunmap_local(rplmng_iobuf);				/*P1021085*/
		
		/* A面、B面のどちらを更新するかを決定する */
		io_lba = rplmng_lba + HVR_RPLMNG_TBL_OFFSET;
		if ((hvdev->rplmng->state_blk.seqno % 2) != 0) {
			io_lba += HVR_TABLE_SECTOR;
		}
		
		/* rcmndに情報を設定する */
		spin_lock(&rcmnd->cmnd_lock);
		rcmnd->type = HVR_RCMND_TYPE_MRMNG_UPD;
		rcmnd->ioseq_no_use = HVR_RCMND_IOSEQ_NO_USE;
		rcmnd->pages[0] = rplmng_iobuf_page;
		rcmnd->payload_len[0] = sizeof(struct hvr_rplmng);
		rcmnd->nr_pages = 1;
		rcmnd->nr_pkts  = 1;
		rcmnd->sector = io_lba;
		rcmnd->nr_sectors = sizeof(struct hvr_rplmng);
		/* 管理領域IOのリトライに必要な情報を保存する */	/*P1021058*/
		rcmnd->mng_retryio_buf_page = rplmng_iobuf_page;	/*P1021058*/
		rcmnd->mng_retryio_buf_size = sizeof(struct hvr_rplmng);/*P1021058*/
		rcmnd->mng_retryio_buf_off =  0;			/*P1021058*/
		rcmnd->mng_retryio_buffer =  NULL;			/*P1021149*/
		spin_unlock(&rcmnd->cmnd_lock);
	}
/*P1020732 end*/
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	rcmnd->rcmnd_refcount++;	/* b:EBS2へのIO中 */
	
	/* 管理領域更新はパケット分割されないので、
	 * ここで受信完了となるので-1する
	 */
	hvr_dec_rcmnd_refcount(rcmnd);	/* a:パケット受信中 */
	
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
	
/*P1020734 begin*/
	/* 当該hrdevの最新の管理領域seqnoを
	 * 今回受け取った管理領域seqnoに更新する。
	 */
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -EALREADY;
		trc_data3.rplpmg_seqno = h->rplpmg_seqno;
		
		spin_lock_irqsave(&hrdev->hrdev_lock, 		/*P1020798*/
					irq_rdev);		/*P1020798*/
		trc_data3.completed_ioseq = hrdev->completed_ioseq;
		strncpy(trc_data3.rpl_name, hrdev->devname, 
			HVR_MAX_REPLI_DEVICENAME);
		
		hrdev->rinfo.rplmng_rcmnd_status = 		/*P1020798*/
			HVR_RPLMNG_RCMND_FREE;			/*P1020798*/
		spin_unlock_irqrestore(&hrdev->hrdev_lock, 	/*P1020798*/
					irq_rdev);		/*P1020798*/
		
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_RECV_MNGDATA_SEG_ERR,
			&trc_data3, sizeof(trc_data3));
		/* 事前確保したrcmndを使用していない場合のみ解放する */
		if (rcmnd_prealloced_used == 0) {
			hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);
		}
		if (rplmng_iobuf_page != NULL) {				/*P1021144*/
			mempool_free(rplmng_iobuf_page, &base->page_pool);	/*P1021144*/
		}								/*P1021144*/
		return -EIO;
	}
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno =
		 h->rplpmg_seqno;
	
/*P1020992 begin*/
	/* セカンダリ側のタイムアウト値の設定
	 * EBS2へのWriteはrpl_timeout値内で打ち切られるよう
	 * リトライアウトまでの時間はrpl_timeoutの90%とし、
	 * リトライ間隔はrpl_timeoutの90%よりvol_wr_timeoutが
	 * 長かった場合、rpl_timeoutの90%とする
	 * パケット送信のプライマリ側のWrite打切りまで続けられるよう	P1020986
	 * リトライアウトまでの時間はrpl_timeoutと			P1020986
	 * vol_wr_timeout * (1 + vol_wr_rcount)の大きい方の150%とする	P1020986
	 */
	rcmnd->rcount[rcmnd->rpl_id_local].retryout_time =
		jiffies +
		HVR_MSEC_TO_HZ(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_timeout * 90);
	if (dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_timeout * 90 <
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].vol_wr_timeout * 100) {
		rcmnd->s_tm_local_io_to_hz = HVR_MSEC_TO_HZ(
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_timeout * 90);
	} else {
		rcmnd->s_tm_local_io_to_hz = HVR_MSEC_TO_HZ(
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].vol_wr_timeout * 100);
	}
/*P1020986 begin*/
	if (dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_timeout <
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].vol_wr_timeout *
		(1 + dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].vol_wr_rcount)) {
		rcmnd->rcount[rcmnd->rpl_id_pair].retryout_time =
			jiffies +
			HVR_MSEC_TO_HZ(
				dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].vol_wr_timeout *
				(1 + dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].vol_wr_rcount) *
				150);
	} else {
		rcmnd->rcount[rcmnd->rpl_id_pair].retryout_time =
			jiffies +
			HVR_MSEC_TO_HZ(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_timeout * 150);
	}
/*P1020986 end*/
/*P1020992 end*/

	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -EALREADY;
		trc_data3.rplpmg_seqno = h->rplpmg_seqno;
		
		spin_lock_irqsave(&hrdev->hrdev_lock, 		/*P1020798*/
					irq_rdev);		/*P1020798*/
		
		trc_data3.completed_ioseq = hrdev->completed_ioseq;
		strncpy(trc_data3.rpl_name, hrdev->devname, 
			HVR_MAX_REPLI_DEVICENAME);
		
		hrdev->rinfo.rplmng_rcmnd_status = 		/*P1020798*/
			HVR_RPLMNG_RCMND_FREE;			/*P1020798*/
		spin_unlock_irqrestore(&hrdev->hrdev_lock, 	/*P1020798*/
					irq_rdev);		/*P1020798*/
		
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_RECV_MNGDATA_SEG_ERR,
			&trc_data3, sizeof(trc_data3));
		/* 事前確保したrcmndを使用していない場合のみ解放する */
		if (rcmnd_prealloced_used == 0) {
			hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);
		}
		if (rplmng_iobuf_page != NULL) {				/*P1021144*/
			mempool_free(rplmng_iobuf_page, &base->page_pool);	/*P1021144*/
		}								/*P1021144*/
		return -EIO;
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
/*P1020734 end*/
	
	cmd_flags = REQ_OP_WRITE | HVR_REQ_FAILFAST;		/*P1021046*/
/*P1020732 begin*/
	/* EBS2へのIO用のrequsetを確保する */
	rcmnd->req_local = blk_mq_alloc_request(
				hvdev->rq, 
				cmd_flags, 0);			/*P1021044*//*P1021046*/
	
	/* requsetを初期化 */
	hvr_init_remote_request(rcmnd->req_local, 
				h, rcmnd);
	
	/* 更新する管理領域の面の先頭LBAを設定 */
	rcmnd->req_local->__sector = io_lba;
	
/*P1020996 begin*/
	/* 管理領域更新done済みフラグをOFFにする
	 * タイマーのコールバック関数でONならリセットしない
	 */
	hrdev->rinfo.mrmng_update_done = 0;

	/* TO_S1_EBS2へのIOタイマ設定済みフラグをonにして、
	 * TO_S1(EBS2へのIO完了タイマ)を起動する
	 */
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	rcmnd->rcmnd_refcount++;	/* c:EBS2へのIOタイマ起動中 */
	/* リトライ時に起動する関数を設定する*/			/*P1021057*/
	rcmnd->retry_fn = hvr_retry_io_local_mngio;		/*P1021057*/
	hvr_add_timer(HVR_TM_S_LOCAL_IO, rcmnd);
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
/*P1020996 end*/

	/* completionの初期化 */				/*P1021086*/
	init_completion(&rcmnd->mng_done_wait);			/*P1021086*/

	/* EBS2へIOを発行(blk_mq_insert_cloned_request)する。★ */
	rc = hvr_vol_write_remote(rcmnd, hvr_end_s_local_rplmng_rq);
	if (rc != BLK_STS_OK) {
		pr_transp_err(
			"Failed to write request on secondary rplmng.\n");
	}
/*P1020732 end*/
	
	hvr_wait_for_completion(&rcmnd->mng_done_wait);		/*P1021086*/
	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	
//	buf = kmap_local_page(pages);		P1020732
//	upd = (struct hvr_mrmng_upd *)buf;	P1020732

	/* stale化要求の場合、以下を実施する*/
	if (upd->type == HVR_PKT_REQ_MNG_STALE) {
		/* stale要求のseqnoがsecのメモリ上に持つ
		 * 完了済seqno以下の場合は終了する
		 */
		if (hvr_ioseq_compare(h->ioseq, hrdev->completed_ioseq) <= 0) {	/*P1020732*/
			trc_data4.line_num = __LINE__;
			trc_data4.type = upd->type;
			trc_data4.h_ioseq = h->ioseq;				/*P1020732*/
			trc_data4.completed_ioseq = hrdev->completed_ioseq;
			strncpy(trc_data4.rpl_name, hrdev->devname, 
				HVR_MAX_REPLI_DEVICENAME);
			
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_RECV_MNGDATA_SEG_RET,
				&trc_data4, sizeof(trc_data4));
			/* 事前確保したrcmndを使用していない場合のみ解放する */
			if (rcmnd_prealloced_used == 0) {
				hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);
			} else {
/*P1021144 begin*/
				/*stale化による管理領域更新の場合、online-primaryのホストは
				 *擬似デバイスのへのIO完了(pkt③)を送信しないため、
				 *IO完了後rcmndを解放する。 */
				spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
				if (rcmnd->rpl_complete_io != HVR_RPL_IO_COMPLETE) {
					/* rcmnd解放のworkの二重起動を防ぐため、
					 * 擬似デバイスへのIO完了済フラグをセットする */
					rcmnd->rpl_complete_io = HVR_RPL_IO_COMPLETE;
					/* タイマキャンセルとrcmnd解放workqueueを起動する */
					queue_work(base->workqueue, &rcmnd->rcmnd_free_work);
				}
				spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
/*P1021144 end*/
			}
/*P1021144 delete*/

			return 0;
		} else {
		/* 大きい場合は、secのメモリ上に持つ
		 * 完了済seqnoを「stale要求のseqno-1」に更新する。
		 */
			hrdev->completed_ioseq = h->ioseq - 1;	/*P1020732*/
		}
/*P1021144 delete*/
/*P1021144 begin*/
		if (rcmnd_prealloced_used != 0) {
			/*stale化による管理領域更新の場合、online-primaryのホストは
			 *擬似デバイスのへのIO完了(pkt③)を送信しないため、
			 *IO完了後rcmndを解放する。 */
			spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
			if (rcmnd->rpl_complete_io != HVR_RPL_IO_COMPLETE) {
				/* rcmnd解放のworkの二重起動を防ぐため、
				 * 擬似デバイスへのIO完了済フラグをセットする */
				rcmnd->rpl_complete_io = HVR_RPL_IO_COMPLETE;
				/* タイマキャンセルとrcmnd解放workqueueを起動する */
				queue_work(base->workqueue, &rcmnd->rcmnd_free_work);
			}
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
		}
/*P1021144 end*/
	}
	
	/* sync要求の場合、以下を実施する。*/
	if (upd->type == HVR_PKT_REQ_MNG_SYNC) {
		/* sync要求時に受け取った完了済seqnoが
		 * secのメモリ上に持つ完了済seqno以下の場合は終了する。
		 */
		if (hvr_ioseq_compare(h->rplpmg_seqno, hrdev->completed_ioseq) <= 0) {
			trc_data4.line_num = __LINE__;
			trc_data4.type = upd->type;
			trc_data4.rplpmg_seqno = h->rplpmg_seqno;
			trc_data4.completed_ioseq = hrdev->completed_ioseq;
			strncpy(trc_data4.rpl_name, hrdev->devname, 
				HVR_MAX_REPLI_DEVICENAME);
			
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_RECV_MNGDATA_SEG_RET,
				&trc_data4, sizeof(trc_data4));
			/* 事前確保したrcmndを使用していない場合のみ解放する */
			if (rcmnd_prealloced_used == 0) {
				hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);
			}
			return 0;
		} else {
		/* 大きい場合は、secのメモリ上に持つ
		 * 完了済seqnoを「sync要求時に受け取った完了済seqno」に更新する。
		 */
			hrdev->completed_ioseq = h->rplpmg_seqno;
		}
	}
	
/*P1020994 begin*/
	/* タイマキャンセルとrcmnd解放workqueueを起動する。*/
//	queue_work(base->workqueue, &rcmnd->force_rcmnd_free_work);
/*P1020994 end*/
	
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
	
	trc_data2.line_num = __LINE__;
	trc_data2.rc = 0;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_RECV_MNGDATA_SEG_RET,
		&trc_data2, sizeof(trc_data2));
	/* 事前確保したrcmndを使用していない場合のみ解放する */
	if (rcmnd_prealloced_used == 0) {
		hvr_free_prealloced_rpl_cmnd(rcmnd_prealloced);
	}
	return 0;
}



/*# *******************************************************************
rcmndの状態に合わせてパケットを送信する処理
**********************************************************************/
/*# ****************************************************************************
引数で指定したrcmnd構造体を、送信タスクキューに挿入する。
また、送信タスク処理スレッドを一つ起動し、rcmndを処理させる。

返り値
 0: 成功

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
  スレッド起動(hvr_run_sendmsg_workers)を正常終了していなければならない
*******************************************************************************/
int hvr_com_queue_rcmnd_task(
		struct hvr_rpl_cmnd *cmnd,
		int task_type,
		sendmsg_task_fn task_fn)
{
	int rc;


	rc = hvr_sendmsg_work_on(
		&cmnd->sendmsg_task,
		task_type, task_fn, (void *)cmnd);
	if (rc == 0) {
		return 0;
	}
	if (rc == -ENOMEM) {
		/* ENOMEMを返却するべきだが、本関数の要求元が
		 * リカバリ処理をしていない(困難)。ここでパニックさせる
		 */
		panic("KALVxxxx-E Out of memory for critical operation. errcode=%d,%d",
			rc, __LINE__);
	}
	/* あり得ない。内部エラー */
	panic("KALVxxxx-E Internal Error. errcode=%d,%d", rc, __LINE__);
	return 0;
}

/*# ****************************************************************************
On-pri側: UDPパケットの送信を要求する

返り値
 0: 成功
 -ENOMEM: メモリ不足

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
  スレッド起動(hvr_run_sendmsg_workers)を正常終了していなければならない
*******************************************************************************/
int hvr_p_queue_rcmnd_task(
		struct hvr_rpl_cmnd *cmnd,
		int task_type)
{
	int rc;

	rc = hvr_com_queue_rcmnd_task(cmnd, task_type,
		hvr_p_process_rcmnd_work);
	return rc;
}

/*# ****************************************************************************
rcmndの送信スレッド本体

返り値
 なし
ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
  なし
*******************************************************************************/
void hvr_p_process_rcmnd_work(void *data, int task_type)	/*P1021590*/
{
	struct hvr_rpl_cmnd *rcmnd;


	rcmnd = (struct hvr_rpl_cmnd *)data;

	switch (task_type) {
	/* rcmndの種類が管理領域更新(01-01ではstale化)の場合 */
	case HVR_RCMND_TYPE_MRMNG_UPD:
		/* セカンダリとスタンバイホストにstale化要求を送信する */
		hvr_send_stale_request(rcmnd);
		break;
	/* rcmndの種類がWrite(pkt①)の場合 */
	case HVR_RCMND_TYPE_WRITE:
		hvr_send_request(rcmnd);
		break;
	/* rcmndの種類が完了通知(pkt③)の場合 */
	case HVR_RCMND_TYPE_IODONE:
		hvr_send_iocomplete(rcmnd);
		break;
	default:
		break;
	}

}

/*# ****************************************************************************
On-sec側: UDPパケットの送信を要求する

返り値
 0: 成功
 -ENOMEM: メモリ不足

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
  スレッド起動(hvr_run_sendmsg_workers)を正常終了していなければならない
*******************************************************************************/
int hvr_s_queue_rcmnd_task(
		struct hvr_rpl_cmnd *cmnd,
		int task_type)
{
	int rc;


	rc = hvr_com_queue_rcmnd_task(cmnd, task_type,
		hvr_s_process_rcmnd_work);
	return rc;
}

/*# ****************************************************************************
rcmndの送信スレッド本体(sec)

返り値
 なし
ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
  なし
*******************************************************************************/
void hvr_s_process_rcmnd_work(
	void *data,						/*P1021590*/
	int  task_type)						/*P1021590*/
{
	struct hvr_rpl_device *hrdev;
	struct hvr_rpl_cmnd *rcmnd;
	int rc;
	unsigned long irq;
//	unsigned long irq_rdev;
	struct hvr_t_s_process_rcmnd_work trc_data1;			/*P1020656*/
	struct hvr_t_s_process_rcmnd_work_err trc_data2;		/*P1020656*/

	rcmnd = (struct hvr_rpl_cmnd *)data;

	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));		/*P1020656*/
	hrdev = rcmnd->hrdev;
	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	
	/* 完了済seq_noからすでに完了済みのIOかどうかをチェックする*/
	rc = hvr_s_check_ioseq_completed(hrdev, rcmnd->ioseq);
	if (rc == 1) {
/*P1021246 begin*/
		spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
		if (rcmnd->type == HVR_RCMND_TYPE_WRITE_CMPL ||
		    rcmnd->type == HVR_RCMND_TYPE_SEND_BM) {
				hvr_dec_rcmnd_refcount(rcmnd);
		}
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
/*P1021246 end*/
		/* 完了済みの場合は終了 */
		trc_data1.label = 10;
		trc_data1.rpl_cmnd = rcmnd;
		trc_data1.completed_ioseq = hrdev->completed_ioseq;
		trc_data1.ioseq = rcmnd->ioseq;
		strncpy(trc_data1.rpl_name, hrdev->devname, 
			HVR_MAX_REPLI_DEVICENAME);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_S_PROCESS_RCMND_WORK,
			&trc_data1, sizeof(trc_data1));
		return;
	}
	spin_lock(&rcmnd->cmnd_lock);
	spin_unlock(&hrdev->hrdev_lock);

	switch (rcmnd->type) {
	case HVR_RCMND_TYPE_WRITE_CMPL:
		/* 完了通知(pkt②)送信 */
		/* 擬似デバイスへのIO完了済フラグがセットされている場合は、
		 * すでに完了しているので、pkt②は投げず、以下を実施して終了する。
		 */
		if (rcmnd->rpl_complete_io == HVR_RPL_IO_COMPLETE) {
			/* d:パケット②送信中 */
			hvr_dec_rcmnd_refcount(rcmnd);

			trc_data1.label = 20;
			trc_data1.rpl_cmnd = rcmnd;
			trc_data1.ioseq = rcmnd->ioseq;
			trc_data1.rpl_complete_io = rcmnd->rpl_complete_io;
			
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_S_PROCESS_RCMND_WORK,
				&trc_data1, sizeof(trc_data1));
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
			return;
		}
		

/*P1020986 begin*/
		/* タイマーを設定する */
/*P1021014 delete*/
		hvr_mod_timer(HVR_TM_S_RPL_IODONE, rcmnd);		/*P1021014*//*P1021025*/

		/* pkt②初回送信時は、以下を実施する。*/
		if (rcmnd->s_tm_retry_rpl_iodone_cur_count == 0) {
			/* e:TO_S3(パケット③受信待ちタイマ)起動) */
			rcmnd->rcmnd_refcount++;
/*P1021065 delete*/
		}
		rcmnd->s_tm_retry_rpl_iodone_cur_count++;
/*P1020986 end*/
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);

		/* pkt②送信*/
		hvr_s_send_write_complete(rcmnd);

/*P1021065 begin*/
		spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
		/* d:パケット②送信中 */
		hvr_dec_rcmnd_refcount(rcmnd);
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
/*P1021065 end*/
		break;
	case HVR_RCMND_TYPE_SEND_BM:
		/* 擬似デバイスへのIO完了済フラグがセットされている場合は、
		 * すでに完了しているので、受信bitmapは投げずに終了する。
		 */
		if (rcmnd->rpl_complete_io == HVR_RPL_IO_COMPLETE) {
			/* f:受信bitmap送信中 */
			hvr_dec_rcmnd_refcount(rcmnd);
			
			trc_data1.label = 30;
			trc_data1.rpl_cmnd = rcmnd;
			trc_data1.ioseq = rcmnd->ioseq;
			trc_data1.rpl_complete_io = rcmnd->rpl_complete_io;
			
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_S_PROCESS_RCMND_WORK,
				&trc_data1, sizeof(trc_data1));
			
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
			return;
		}
		/* 受信ビットマップ送信 */
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
/*P1020656 begin */
		rc = hvr_s_send_recv_bm(rcmnd);
		if (rc != 0) {
			trc_data2.line_num = __LINE__;
			trc_data2.rc = rc;
			
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_S_PROCESS_RCMND_WORK_ERR,
				&trc_data2, sizeof(trc_data2));
			return;
		}
/*P1020656 end */
		spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
		rcmnd->s_tm_retry_bm_io_cur_count++;
		/* f:受信bitmap送信中 */
		hvr_dec_rcmnd_refcount(rcmnd);
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
		break;
/*P1020732 begin*/
	case HVR_RCMND_TYPE_WRITE_STALE_CMPL:
		/* stale化書き込み完了通知送信 */
		/* pkt送信*/
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
		hvr_s_send_wr_stale_complete(rcmnd);
		break;
/*P1020732 end*/
	default:
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);		/*P1010638*/
		break;
	}
	return;
}




/******************************************************************************/
/* Primary側Writeデータ送信処理
   (hvr_p_process_rcmnd_work()から呼び出される関数群)
*******************************************************************************/

/*# ****************************************************************************
引数で指定されたrequestに紐づくユーザデータを含むpageの数を数える

返り値
 0以上:		ユーザーデータを含むページの数
ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 同じpage構造体が複数のbio_vecにマッピングされている場合は複数回カウントする。
 なお、requestに紐づくpageの対応関係は以下の通り。({1}は1個、{1..*}は1個以上(上限は未考慮)の意味)
    request {1} <--> {1..*} bio {1} <--> {1..*} bio_vec {1} <--> {1} bv_page
*******************************************************************************/
inline int hvr_count_pages_in_request(struct request *req)
{
	int num_pages;	/* ユーザデータを含むページ数 */
	struct bio_vec bvec;
	struct req_iterator iter;

	num_pages = 0;
	
	/* 「requestに配下の全てのbio」の配下のbio_vecからpageを取得する */
	rq_for_each_segment(bvec, req, iter) {
		/* ユーザーデータを含まない場合はカウントしない*/
		if ((bvec.bv_page == NULL) ||
		    (bvec.bv_len == 0)) {
			continue;
		}
		num_pages++;
	}
	return num_pages;
}

/*# ****************************************************************************
引数で指定されたrequestのユーザデータの送信に必要なパケット数の計算

返り値
  0以上:	ユーザーデータの送信に必要なパケット数
ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
  ・pl_max_vec_sizeの値は必ずpl_max_byte/PAGE_SIZE以上でなければならない
  ・pl_max_byteの値は必ずPAGE_SIZEの整数倍でなければならない
*******************************************************************************/
inline int hvr_count_num_pkts_request(
		struct request *req,	/*request構造体 */
		int pl_max_vec_size,	/*HVRDパケットのペイロード部の最大分割数*/
		int pl_max_byte)	/*HVRDパケットのペイロード部の最大サイズ
					 *(PAGE_SIZEの整数倍であること)*/
{
	struct bio_vec bvec;
	struct req_iterator iter;
	
	int num_pkts;		/* 必要パケット数 */
	int pkt_remain_vec;	/* 計算中のパケットの処理可能残分割数 */
	int pkt_remain_byte;	/* 計算中のパケットの格納可能残バイト数 */
	int bv_remain_byte;	/* 処理中のbvecの残バイト数*/

	/*カウント前の初期化*/
	num_pkts = 0;
	pkt_remain_vec = pl_max_vec_size;
	pkt_remain_byte = pl_max_byte;
	bv_remain_byte = 0;
	/* 「requestに配下の全てのbio」の配下のbio_vecからpageを取得する */
	rq_for_each_segment(bvec, req, iter) {
		/* ユーザーデータを含まない場合はカウントしない*/
		if ((bvec.bv_page == NULL) ||
		    (bvec.bv_len == 0)) {
			continue;
		}
		/* bvecの処理開始 */
		bv_remain_byte = bvec.bv_len;
		while (bv_remain_byte > 0) {
			/*bvecのbv_pageが指すユーザデータを全て格納可能な場合*/
			if (pkt_remain_byte >= bv_remain_byte) {
				pkt_remain_byte -= bv_remain_byte;
				bv_remain_byte  -= bv_remain_byte;	/*0*/
				pkt_remain_vec--;
			} else { /*bvecのbv_pageが指すユーザデータを一部しか格納できない場合*/
				bv_remain_byte  -= pkt_remain_byte;
				pkt_remain_byte -= pkt_remain_byte;	/*0*/
				pkt_remain_vec--;
			}

			/* これ以上パケットに格納できない場合は、パケット数をカウントアップし、
			 * 次のパケットについて計算する */
			if ((pkt_remain_byte == 0) ||	/*パケットのペイロード部の空きが無い*/
			    (pkt_remain_vec == 0)) {	/*これ以上pageをペイロードへメモリマップできない*/
				num_pkts++;
				pkt_remain_vec = pl_max_vec_size;
				pkt_remain_byte = pl_max_byte;
			}
		}
	}
	/* ペイロード部を使い切る前にbvecのループを抜けた場合はカウントする */
	if ((pkt_remain_vec != pl_max_vec_size) || 
		(pkt_remain_byte != pl_max_byte)) {
		num_pkts++;
	}
	return num_pkts;
}



/*# ****************************************************************************
Write要求のrequest構造体をすべて送信する

返り値
 なし
ロック
 必須条件:      無し
 確保解放:      rcmnd->cmnd_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
  無し
*******************************************************************************/
ssize_t hvr_send_request_all(struct hvr_rpl_cmnd *rcmnd,
			struct hvr_connection *conn)
{
	int i;
	struct socket *sock;		/* socket */
	struct request *req;
	struct bio_vec bvec;		/* 処理中のbvec(ページへのマッピング) */
	struct req_iterator iter;	/* イテレータ*/

	char *page_vaddr;		/* 現在処理中のpageの仮想アドレス*/
	char **mapped_pages;		/* kmapを実行したページ群の記録 */
	int pages_mapped;		/* kmapを実行したページ数 */
	

	int nr_pkts;			/* requestのデータ送信に必要なパケット数 */	
	unsigned int max_payload_size;	/* ペイロードの最大サイズ */
	unsigned int max_payload_vecs;	/* ペイロード部へマッピング可能な最大page数*/
	unsigned int nsegs;		/* ユーザデータを含むpage構造体の総数 */


	struct hvr_pkt_wdata_hdr hdr = {0};	/* パケットのヘッダ */
	struct kvec iov[HVR_PKT_VECSIZE];	/* ヘッダ + 8pages(最大) */

	int pkt_seq;		/* 現在のパケットの分割番号 */
	int cur_vec;		/* 処理中のkvec[]の要素番号*/
	int pkt_remain_vec;	/* 計算中のパケットの処理可能残分割数 */
	int pkt_remain_byte;	/* 計算中のパケットの格納可能残バイト数 */
	int bv_remain_byte;	/* 処理中のbvecの残バイト数*/

	int pkt_plsize;		/* ペイロードサイズ(sendmsg直前でのみ算出) */
	int pkt_vecs;		/* vecs(sendmsg直前でのみ算出)*/

	int len;		/* sendmsgで送信したバイト数 */
	int rc;

	struct msghdr msg = {
		.msg_flags = MSG_NOSIGNAL,
		.msg_name = &conn->udp_peer_addr_in,		/*P1010121*/
		.msg_namelen = sizeof(struct sockaddr_in)
	};

	pages_mapped = 0;
	pkt_seq = 0;
	req = rcmnd->p_req_rpl;

	sock = conn->l_host->sk_udp;				/*P1010121*/
	max_payload_size = HVR_PKT_DATA_MAX_SIZE;	/* 2pages = 8192Bytes*/
	max_payload_vecs = HVR_PKT_DATA_MAX_VECS;	/* 8vecs */

	/* ユーザデータを含むpage構造体を数える */
	nsegs = hvr_count_pages_in_request(req);

	/* map中のpageの記録用領域 */
	mapped_pages = kmalloc(sizeof(struct page *) * nsegs, GFP_KERNEL);
	if (mapped_pages == NULL) {
		pr_transp_err("Cannot allocate to memory.\n");	/*P1021032*/
		return -ENOMEM;
	}
	/* パケットの分割数を算出する */
	nr_pkts = hvr_count_num_pkts_request(req, max_payload_vecs, max_payload_size);

	/* 共通ヘッダの設定 */
	hvr_build_pkt_cmn_header_iopath(HVR_PKT_PRI_SEC_WDATA,
					conn->cluster_id,
					&hdr.cmn_hdr);
	/* 形式1の個別ヘッダで、
	 * 分割されたパケット毎に内容が変化しないメンバの設定
	 */
	hvr_init_pkt_wdata_header(rcmnd,
			req,
			rcmnd->hrdev->id,
			0,
			rcmnd->ioseq,
			nr_pkts,
			rcmnd->hrdev->rinfo.cmdio_inprogress,	/*P1021249*/
			&hdr);

	/* kvecの初期化 */
	for (i = 0; i < HVR_PKT_VECSIZE; i++) {
		iov[i].iov_base = NULL;
		iov[i].iov_len = 0;
	}

	/* 送信パケットのヘッダ部分を設定する */
	iov[0].iov_base = &hdr;
	iov[0].iov_len = sizeof(struct hvr_pkt_wdata_hdr);


	/*初回パケット送信前の初期化*/
	cur_vec = 1;	/*Writeデータはiov[1]以降*/
	pkt_remain_vec = max_payload_vecs;
	pkt_remain_byte = max_payload_size;
	bv_remain_byte = 0;
	rq_for_each_segment(bvec, req, iter) {
		/* ユーザーデータを含まない場合は何もしない*/
		if ((bvec.bv_page == NULL) ||
		    (bvec.bv_len == 0)) {
			continue;
		}
		/* bvecの処理開始 */
		bv_remain_byte = bvec.bv_len;
		/* 後でkunmap_localできるようにkmap_local_pageしたアドレスを保持する */
		page_vaddr = kmap_local_page(bvec.bv_page);
		mapped_pages[pages_mapped] = page_vaddr;
		pages_mapped++;

		while (bv_remain_byte > 0) {
			/*bvecのbv_pageが指すユーザデータを全て格納可能な場合*/
			if (pkt_remain_byte >= bv_remain_byte) {
				/* 「(page内のユーザーデータの先頭位置)+(ペイロードに設定済のバイト数)」 */
				iov[cur_vec].iov_base = (page_vaddr + bvec.bv_offset) + (bvec.bv_len - bv_remain_byte);
				iov[cur_vec].iov_len  = bv_remain_byte;
				pkt_remain_byte -= bv_remain_byte;
				bv_remain_byte  -= bv_remain_byte;	/*0*/
				cur_vec++;
				pkt_remain_vec--;
			} else { /*bvecのbv_pageが指すユーザデータを一部しか格納できない場合*/
				iov[cur_vec].iov_base = (page_vaddr + bvec.bv_offset) + (bvec.bv_len - bv_remain_byte);
				iov[cur_vec].iov_len  = pkt_remain_byte;
				bv_remain_byte  -= pkt_remain_byte;
				pkt_remain_byte -= pkt_remain_byte;	/*0*/
				cur_vec++;
				pkt_remain_vec--;
			}
			
			/* これ以上パケットに格納できない場合は、パケットを送信する */
			if ((pkt_remain_byte == 0) ||	/*パケットのペイロード部の空きが無い*/
			    (pkt_remain_vec == 0)) {	/*これ以上pageをペイロードへメモリマップできない*/
				/* ペイロードのサイズを算出する */
				pkt_plsize = max_payload_size - pkt_remain_byte;
				/*scatter gather(kvec)の要素数を算出する*/
				pkt_vecs = (max_payload_vecs - pkt_remain_vec) + 1;	/*ヘッダ分を+1*/
				
				hdr.pkt_seqno = pkt_seq;
				hdr.pkt_wdata_size = pkt_plsize;
				hdr.rplpmg_seqno = 0;
				len = kernel_sendmsg(sock,
						     &msg,
						     iov,
						     cur_vec,
						     sizeof(struct hvr_pkt_wdata_hdr) + pkt_plsize);
				if (len <= 0) {
					pr_transp_err("Failed to send rc=%d\n", len);
					rc = -ENOMEM;
					goto free_unmap_exit;
				}
				cur_vec = 1;	/*Writeデータはiov[1]以降*/
				pkt_remain_vec = max_payload_vecs;
				pkt_remain_byte = max_payload_size;
				pkt_seq++;
			}
		}
	}
	if (cur_vec > 1) {
		/* ペイロードのサイズを算出する */
		pkt_plsize = max_payload_size - pkt_remain_byte;
		/*scatter gather(kvec)の要素数を算出する*/
		pkt_vecs = (max_payload_vecs - pkt_remain_vec) + 1;	/*ヘッダ分を+1*/		
		
		/* 未送信のページがあればヘッダを設定して送信*/
		hdr.pkt_seqno = pkt_seq;
		hdr.pkt_wdata_size = pkt_plsize;
		hdr.rplpmg_seqno = 0;
		len = kernel_sendmsg(
		    sock, &msg, iov, cur_vec,
		    sizeof(struct hvr_pkt_wdata_hdr) + pkt_plsize);
		if (len <= 0) {
			pr_transp_err("Failed to send rc=%d\n", len);
			rc = -ENOMEM;
			goto free_unmap_exit;
		}
	}
	rc = 0;

free_unmap_exit:
	/* kmap_local_page()はマッピングしたページを
	 * スタックで管理しているため、mapと逆順でunmapする。 */
	for (i = pages_mapped - 1; i >= 0; i--) {
		kunmap_local(mapped_pages[i]);
	}
	kfree(mapped_pages);

	return rc;
}

/*# ****************************************************************************
Write要求のrequest構造体のうち、再送が必要なパケットのみ送信する

返り値
 なし
ロック
 必須条件:      無し
 確保解放:      rcmnd->cmnd_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
  無し
*******************************************************************************/
ssize_t hvr_send_request_pt(struct hvr_rpl_cmnd *rcmnd,
			struct hvr_connection *conn)
{
	int i;
	struct socket *sock;		/* socket */
	struct request *req;
	struct bio_vec bvec;		/* 処理中のbvec(ページへのマッピング) */
	struct req_iterator iter;	/* イテレータ*/

	char *page_vaddr;		/* 現在処理中のpageの仮想アドレス*/
	char **mapped_pages;		/* kmapを実行したページ群の記録 */
	int pages_mapped;		/* kmapを実行したページ数 */
	

	int nr_pkts;			/* requestのデータ送信に必要なパケット数 */	
	unsigned int max_payload_size;	/* ペイロードの最大サイズ */
	unsigned int max_payload_vecs;	/* ペイロード部へマッピング可能な最大page数*/
	unsigned int nsegs;		/* ユーザデータを含むpage構造体の総数 */


	struct hvr_pkt_wdata_hdr hdr = {0};	/* パケットのヘッダ */
	struct kvec iov[HVR_PKT_VECSIZE];	/* ヘッダ + 8pages(最大) */

	int pkt_seq;		/* 現在のパケットの分割番号 */
	int cur_vec;		/* 処理中のkvec[]の要素番号*/
	int pkt_remain_vec;	/* 計算中のパケットの処理可能残分割数 */
	int pkt_remain_byte;	/* 計算中のパケットの格納可能残バイト数 */
	int bv_remain_byte;	/* 処理中のbvecの残バイト数*/

	int pkt_plsize;		/* ペイロードサイズ(sendmsg直前でのみ算出) */
	int pkt_vecs;		/* vecs(sendmsg直前でのみ算出)*/

	int len;		/* sendmsgで送信したバイト数 */
	int rc;

	unsigned long irq;

	struct msghdr msg = {
		.msg_flags = MSG_NOSIGNAL,
		.msg_name = &conn->udp_peer_addr_in,		/*P1010121*/
		.msg_namelen = sizeof(struct sockaddr_in)
	};

	pages_mapped = 0;
	pkt_seq = 0;
	req = rcmnd->p_req_rpl;

	sock = conn->l_host->sk_udp;				/*P1010121*/
	max_payload_size = HVR_PKT_DATA_MAX_SIZE;	/* 2pages = 8192Bytes*/
	max_payload_vecs = HVR_PKT_DATA_MAX_VECS;	/* 8vecs */

	/* ユーザデータを含むpage構造体を数える */
	nsegs = hvr_count_pages_in_request(req);

	/* map中のpageの記録用領域 */
	mapped_pages = kmalloc(sizeof(struct page *) * nsegs, GFP_KERNEL);
	if (mapped_pages == NULL) {
		pr_transp_err("Cannot allocate to memory.\n");	/*P1021032*/
		return -ENOMEM;
	}
	/* パケットの分割数を算出する */
	nr_pkts = hvr_count_num_pkts_request(req, max_payload_vecs, max_payload_size);

	/* 共通ヘッダの設定 */
	hvr_build_pkt_cmn_header_iopath(HVR_PKT_PRI_SEC_WDATA,
					conn->cluster_id,
					&hdr.cmn_hdr);
	/* 形式1の個別ヘッダで、
	 * 分割されたパケット毎に内容が変化しないメンバの設定
	 */
	hvr_init_pkt_wdata_header(rcmnd,
			req,
			rcmnd->hrdev->id,
			0,
			rcmnd->ioseq,
			nr_pkts,
			rcmnd->hrdev->rinfo.cmdio_inprogress,	/*P1021249*/
			&hdr);

	/* kvecの初期化 */
	for (i = 0; i < HVR_PKT_VECSIZE; i++) {
		iov[i].iov_base = NULL;
		iov[i].iov_len = 0;
	}

	/* 送信パケットのヘッダ部分を設定する */
	iov[0].iov_base = &hdr;
	iov[0].iov_len = sizeof(struct hvr_pkt_wdata_hdr);


	/*初回パケット送信前の初期化*/
	cur_vec = 1;	/*Writeデータはiov[1]以降*/
	pkt_remain_vec = max_payload_vecs;
	pkt_remain_byte = max_payload_size;
	bv_remain_byte = 0;
	rq_for_each_segment(bvec, req, iter) {
		/* ユーザーデータを含まない場合は何もしない*/
		if ((bvec.bv_page == NULL) ||
		    (bvec.bv_len == 0)) {
			continue;
		}
		/* bvecの処理開始 */
		bv_remain_byte = bvec.bv_len;
		/* 後でkunmap_localできるようにkmap_local_pageしたアドレスを保持する */
		page_vaddr = kmap_local_page(bvec.bv_page);
		mapped_pages[pages_mapped] = page_vaddr;
		pages_mapped++;

		while (bv_remain_byte > 0) {
			/*bvecのbv_pageが指すユーザデータを全て格納可能な場合*/
			if (pkt_remain_byte >= bv_remain_byte) {
				/* 「(page内のユーザーデータの先頭位置)+(ペイロードに設定済のバイト数)」 */
				iov[cur_vec].iov_base = (page_vaddr + bvec.bv_offset) + (bvec.bv_len - bv_remain_byte);
				iov[cur_vec].iov_len  = bv_remain_byte;
				pkt_remain_byte -= bv_remain_byte;
				bv_remain_byte  -= bv_remain_byte;	/*0*/
				cur_vec++;
				pkt_remain_vec--;
			} else { /*bvecのbv_pageが指すユーザデータを一部しか格納できない場合*/
				iov[cur_vec].iov_base = (page_vaddr + bvec.bv_offset) + (bvec.bv_len - bv_remain_byte);
				iov[cur_vec].iov_len  = pkt_remain_byte;
				bv_remain_byte  -= pkt_remain_byte;
				pkt_remain_byte -= pkt_remain_byte;	/*0*/
				cur_vec++;
				pkt_remain_vec--;
			}
			
			/* これ以上パケットに格納できない場合は、パケットを送信する */
			if ((pkt_remain_byte == 0) ||	/*パケットのペイロード部の空きが無い*/
			    (pkt_remain_vec == 0)) {	/*これ以上pageをペイロードへメモリマップできない*/
				/* ペイロードのサイズを算出する */
				pkt_plsize = max_payload_size - pkt_remain_byte;
				/*scatter gather(kvec)の要素数を算出する*/
				pkt_vecs = (max_payload_vecs - pkt_remain_vec) + 1;	/*ヘッダ分を+1*/
				
				hdr.pkt_seqno = pkt_seq;
				hdr.pkt_wdata_size = pkt_plsize;
				hdr.rplpmg_seqno = 0;
				spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
				if (test_bit(pkt_seq, rcmnd->recv_pkt_bitmap) == 0) {	/*P1021032*/
					spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
					len = kernel_sendmsg(sock,
							     &msg,
							     iov,
							     cur_vec,
							     sizeof(struct hvr_pkt_wdata_hdr) + pkt_plsize);
					if (len <= 0) {
						pr_transp_err("Failed to send rc=%d\n", len);
						rc = -ENOMEM;
						goto free_unmap_exit;
					}
					spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
				}
				spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
				cur_vec = 1;	/*Writeデータはiov[1]以降*/
				pkt_remain_vec = max_payload_vecs;
				pkt_remain_byte = max_payload_size;
				pkt_seq++;
			}
		}
	}
	if (cur_vec > 1) {
		/* ペイロードのサイズを算出する */
		pkt_plsize = max_payload_size - pkt_remain_byte;
		/*scatter gather(kvec)の要素数を算出する*/
		pkt_vecs = (max_payload_vecs - pkt_remain_vec) + 1;	/*ヘッダ分を+1*/		
		
		/* 未送信のページがあればヘッダを設定して送信*/
		hdr.pkt_seqno = pkt_seq;
		hdr.pkt_wdata_size = pkt_plsize;
		hdr.rplpmg_seqno = 0;
		spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
		if (test_bit(pkt_seq, rcmnd->recv_pkt_bitmap) == 0) {	/*P1021032*/
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
			len = kernel_sendmsg(
			    sock, &msg, iov, cur_vec,
			    sizeof(struct hvr_pkt_wdata_hdr) + pkt_plsize);
			if (len <= 0) {
				pr_transp_err("Failed to send rc=%d\n", len);
				rc = -ENOMEM;
				goto free_unmap_exit;
			}
			spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
		}
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
	}
	rc = 0;

free_unmap_exit:
	/* kmap_local_page()はマッピングしたページを
	 * スタックで管理しているため、mapと逆順でunmapする。 */
	for (i = pages_mapped - 1; i >= 0; i--) {
		kunmap_local(mapped_pages[i]);
	}
	kfree(mapped_pages);

	return rc;
}

/*# ****************************************************************************
セカンダリに必要なWriteデータを送信する

返り値
 なし
ロック
 必須条件:      無し
 確保解放:      rcmnd->cmnd_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
  無し
*******************************************************************************/
ssize_t hvr_send_request(struct hvr_rpl_cmnd *rcmnd)
{
	struct hvr_rpl_device *hrdev;
	unsigned int irq_rdev;
	unsigned int irq_rcmnd;
	struct hvr_connection *conn;

	ssize_t bytes_sent;

	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	int			dsm_host_id;
	int			rc;
	int			id_local;

	hrdev = rcmnd->hrdev;
	bytes_sent = 0;

/*P1021245 delete*/

	/* rpl_dev_lock(read) */
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		return -EBUSY;
	}
	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);
	
	/* rcmndを参照していない場合(staleによりrequestが完了した後に
	 * 本スレッドが起動してしまった場合など)はセカンダリボリュームへの
	 * WriteはIOキャンセルされているため何もしない
	 */
	if (rcmnd->p_req_refcount == HVR_RCMND_REQ_RCNT_ST_REQ_FREE) {
		
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		return -EINVAL;
	}
	/*P1020733 start*/
	/*すでにタイムアウトしていたら、キャンセルされているため何もしない*/
	id_local = hvr_get_hvdev_rpl_id(hrdev, HVR_VOL_TYPE_LOCAL);
	if (rcmnd->canceled_io[id_local] == 1) {
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		return -EINVAL;
	}
	/*P1020733 end*/

	dsm_host_id = hvr_get_dsm_host_by_hostname(base->self_host.hostname, hrdev->id);
	if (dsm_host_id == -1) {
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);	/*P1010639*/
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);	/*P1010639*/
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		return -EFAULT;
	}

	/* 既に擬似デバイスの状態がstaleであった場合はstale化実行時に
	 * セカンダリボリュームへのwriteはキャンセルされているため
	 * 何もしない
	 */
	if ((dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity
		== HVR_RPL_STATE_STALE) &&
		(hrdev->rinfo.cmdio_inprogress != HVR_OPT_REPLI_ONLINE_SYNC)) {	/*P1021249*/
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		return -EINVAL;
	} else {
		/* syncの場合はパケット送信処理を行う*/
		rcmnd->p_req_refcount |= HVR_RCMND_REQ_RCNT_ST_KTHD_SENDMSG;
		conn = hvr_get_connection_by_hvdev(rcmnd->hvdev);
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		/* セカンダリから受信ビットマップを一度も受信していない場合は 
		 * 全パケットを送信する
		 */
/*P1020055 begin*/
		if (conn != NULL) {
			if (rcmnd->p_bm_recieved == 0) {
				bytes_sent = hvr_send_request_all(rcmnd, conn);
			} else {
				bytes_sent = hvr_send_request_pt(rcmnd, conn);
			}
		} else {
			/* パケット送信不可のためhvr_send_request_*を呼び出さない。
			 * その上でrcmndのフラグを下げるなどの後処理を行うことで、
			 * 「パケットを送信したがすべて喪失した」場合と同じ
			 * 処理にさせる。*/
			bytes_sent = 0;
		}
/*P1020055 end*/
		spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);
		rcmnd->p_req_refcount &= ~HVR_RCMND_REQ_RCNT_ST_KTHD_SENDMSG;

		if (rcmnd->p_req_refcount == HVR_RCMND_REQ_RCNT_ST_REQ_FREE) {
			rcmnd->rcmnd_refcount++;	/* IOコールバック中 */

/*P1021245 delete*/

			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
			spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
			/* IO処理中リストに繋がれている本rcmndをリストからはずす */
			list_del_init(&rcmnd->entry);
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
			blk_mq_complete_request(rcmnd->p_req_rpl);
/*P1020726 begin*/
			/* Block層に擬似デバイスのRequestの完了報告をしたため、
			 * 擬似デバイスで処理中のIOの数をデクリメントする */
			spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);

/*P1021245 delete*/

			hvr_dec_p_inprogress_io(hrdev);
/* P1020812,P1020813 begin */
			/* rcmndがdirty_mng構造体のdirty_rcmnd_headからの
			 * リストに接続されている場合は、取り外す
			 */
			/*! rcmndのdirty_rcmnd_listが他と接続されている場合に、
			 * dirty_rcmnd_headからのリストに接続されていると判断
			 * する
			 */
			if (list_empty(&rcmnd->dirty_rcmnd_list) == 0) {
				list_del_init(&rcmnd->dirty_rcmnd_list);
			}
/* P1020812,P1020813 end */

			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
/*P1020726 end*/
			spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);
		}
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
	}
	return bytes_sent;
}

/*# ****************************************************************************
セカンダリとスタンバイホストにstale化要求を送信する。

返り値
 なし
ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
　無し
*******************************************************************************/
void hvr_send_stale_request(struct hvr_rpl_cmnd *rcmnd) {
	int rc;
	struct hvr_connection *conn;
	unsigned long irq;		        /*P1020929*/
	unsigned long irq_rcmnd;		/*P1020732*/
	int	seqno0;				/*P1020732*/
	int	seqno1;				/*P1020732*/


	char *buf = kmalloc(sizeof(struct hvr_pkt_wdata_hdr) + sizeof(struct hvr_pkt_mng_upd_request), GFP_KERNEL);
	struct hvr_pkt_wdata_hdr *hdr = (struct hvr_pkt_wdata_hdr *)buf;
	struct hvr_pkt_mng_upd_request *pl = (struct hvr_pkt_mng_upd_request *)(buf + sizeof(struct hvr_pkt_wdata_hdr));
	conn = hvr_get_connection_by_hvdev(rcmnd->hvdev);

/*P1020055 begin*/
	/* 相手ホストとの接続情報が取得できない場合（通常あり得ない）は
	 * パケット送信不可 */
	if (conn == NULL) {
		kfree(buf);
		spin_lock_irqsave(&rcmnd->hrdev->hrdev_lock, irq);
		hvr_try_free_rplmng_rcmnd(rcmnd);
		spin_unlock_irqrestore(&rcmnd->hrdev->hrdev_lock, irq);
		return;
	}
/*P1020055 end*/

	/* 共通ヘッダを書き込む */
	hvr_build_pkt_cmn_header_iopath(HVR_PKT_PRI_ALL_UPD_MNG_REQ,
		conn->cluster_id,
		&hdr->cmn_hdr);
	pl->type = HVR_PKT_REQ_MNG_STALE;

/*P1020732 begin*/
	seqno0 = 0;
	seqno1 = 0;
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);
	hdr->dev_id = rcmnd->hrdev->id;
	hdr->retries = 0;
	hdr->ioseq  = rcmnd->ioseq;			/*P1020701*//*P1020931*/
	hdr->p_rcmnd_addr = (u64)rcmnd;
	hdr->cmd_flags = REQ_OP_WRITE;
	hdr->iolength = rcmnd->nr_sectors;
	hdr->sector = rcmnd->sector;
	hdr->ioprio = 0;
	hdr->nr_pkts = 1;
	hdr->pkt_seqno = 0;
	hdr->pkt_wdata_size  = sizeof(struct hvr_pkt_mng_upd_request);
	/* 管理領域のseqnoで大きいほうをpktにセット */
	if (rcmnd->hrdev->hvdevs[0] != NULL) {
		seqno0 = rcmnd->hrdev->hvdevs[0]->rplmng->state_blk.seqno;
	}
	if (rcmnd->hrdev->hvdevs[1] != NULL) {
		seqno1 = rcmnd->hrdev->hvdevs[1]->rplmng->state_blk.seqno;
	}
	
	if (seqno0 > seqno1) {
		hdr->rplpmg_seqno = seqno0 + 1;
	} else {
		hdr->rplpmg_seqno = seqno1 + 1;
	}
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);
/*P1020732 end*/

	/* パケット送信 */
	rc = hvr_send(conn, buf,
		sizeof(struct hvr_pkt_wdata_hdr) +
		sizeof(struct hvr_pkt_mng_upd_request),
		0);
	if (rc < 0) {
		pr_transp_err("Failed to send stale request all. rc=%ld\n",
			rc);
	}
	kfree(buf);

	spin_lock_irqsave(&rcmnd->hrdev->hrdev_lock, irq);	    /*P1020929*/
	hvr_try_free_rplmng_rcmnd(rcmnd);			    /*P1020929*/
	spin_unlock_irqrestore(&rcmnd->hrdev->hrdev_lock, irq);	    /*P1020929*/

	return;
	
}

/*# ****************************************************************************
IOの完了通知を送信する。

返り値
 なし
ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
　無し
*******************************************************************************/
void hvr_send_iocomplete(struct hvr_rpl_cmnd *rcmnd) {
	int rc;
	struct hvr_connection *conn;
	unsigned long irq;

	struct hvr_pkt_io_cmpl_hdr hdr;
	struct hvr_rpl_device *hrdev;				    /*P1010693*/
	struct hvr_base *base;


	base = hvr_get_hvr_base();
	
	conn = hvr_get_connection_by_hvdev(rcmnd->hvdev);

/*P1020055 begin*/	
	/* 相手ホストとの接続情報が取得できない場合（通常あり得ない）
	 * パケット送信はできないため、タイマーキャンセルなどの
	 * 後処理のみ実施することでrcmndの漏れを防ぐ。*/
	if (conn == NULL) {
		goto cancel_timer;
	}
/*P1020055 end*/
	
	/* 共通ヘッダを書き込む */
	hvr_build_pkt_cmn_header_iopath(HVR_PKT_PRI_SEC_IOCMPL,
		conn->cluster_id,
		&hdr.cmn_hdr);

	hdr.dev_id = rcmnd->hrdev->id;
	hdr.ioseq = rcmnd->ioseq;
	hdr.p_rcmnd_addr = (u64)rcmnd;
	hdr.ioresult = rcmnd->blk_status;
	hrdev = rcmnd->hrdev;			    		    /*P1010693*/
	spin_lock_irqsave(&hrdev->hrdev_lock, irq);		    /*P1010693*/
	hdr.cmpl_ioseq = hrdev->completed_ioseq;		    /*P1010693*/
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);	    /*P1010693*/

	/* パケット送信 */
	rc = hvr_send(conn, (unsigned char *)&hdr,
		sizeof(hdr),
		0);
	if (rc < 0) {
		pr_transp_err("Failed to send iocomplete all. rc=%ld\n",
			rc);
	}

cancel_timer:							    /*P1020055*/
	/* タイマキャンセル用workqueueを起動する*/
	queue_work(base->workqueue, &rcmnd->timer_cancel_work);
	hvr_flush_work(&rcmnd->timer_cancel_work);

	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	hvr_dec_rcmnd_refcount(rcmnd);	/* g:パケット③送信中) */
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
}

/*# *******************************************************************
セカンダリ側からプライマリへのwrite完了送信
**********************************************************************/
void hvr_s_send_write_complete(
	struct hvr_rpl_cmnd *rcmnd)
{
	int rc;
	struct hvr_connection *conn;
	unsigned long irq;
	char *buf;
	struct hvr_pkt_cmpl_or_bm_hdr *hdr;
	struct hvr_packet_cmn_hdr *cmn_hdr;


	buf = kmalloc(sizeof(struct hvr_pkt_cmpl_or_bm_hdr),
		      GFP_KERNEL);
/*P1010655 begin */
	/* パケットの領域確保のチェックをする。 */
	if (buf == NULL) {
		/* パケットの領域確保に失敗した場合、
		 * パケットが送信できず、セカンダリ側がとまっているようにみえるため、
		 * 本来はパケットの領域確保をリトライし、
		 * パケットを送信する必要がある(01-02以降で修正予定)。
		 */
		/* 01-01ではセカンダリ側のメモリ解放が漏れるが、
		 * プライマリ側がNULL panicするのを避けるため、NULLチェックのみ実施し、
		 * プライマリ側がタイムアウト検出でセカンダリ側を切り離すようにする。
		 */
		return;
	}
/*P1010655 end */
	hdr = (struct hvr_pkt_cmpl_or_bm_hdr *)buf;
	cmn_hdr = (struct hvr_packet_cmn_hdr *)buf;
	conn = hvr_get_connection_by_hvdev(rcmnd->hvdev);

/*P1020055 begin*/
	/* 相手ホストとの接続情報が取得できない場合（通常あり得ない）
	 * パケット送信不可のため何もしない */
	if (conn == NULL) {
		kfree(buf);
		return;
	}
/*P1020055 end*/

	/* 共通ヘッダを書き込む */
	hvr_build_pkt_cmn_header_iopath(
		HVR_PKT_SEC_PRI_WR_CMPL,
		conn->cluster_id,
		cmn_hdr);
	
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	hdr->dev_id = rcmnd->hrdev->id;
	hdr->ioseq = rcmnd->ioseq;
	hdr->p_rcmnd_addr = rcmnd->s_prim_rcmnd_addr;
	hdr->ioresult = rcmnd->s_blk_status_local;
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);

	/* パケット送信 */
	rc = hvr_send(conn, (unsigned char*)buf,
		sizeof(struct hvr_pkt_cmpl_or_bm_hdr),
		0);
	if (rc < 0) {
		pr_transp_err(
			"Failed to send write_complete. rc=%d\n", rc);
	}
	kfree(buf);					/*P1010645*/
	return;
}

/*P1020732 begin*/
/*# *******************************************************************
セカンダリ側からプライマリへのstale書き込み完了送信
**********************************************************************/
void hvr_s_send_wr_stale_complete(
	struct hvr_rpl_cmnd *rcmnd)
{
	int rc;
	struct hvr_connection *conn;
	unsigned long irq;
	char *buf;
	struct hvr_pkt_cmpl_or_bm_hdr *hdr;
	struct hvr_packet_cmn_hdr *cmn_hdr;


	buf = kmalloc(sizeof(struct hvr_pkt_cmpl_or_bm_hdr),
		      GFP_KERNEL);
	
	/* パケットの領域確保のチェックをする。 */
	if (buf == NULL) {
		/* パケットの領域確保に失敗した場合、
		 * パケットが送信できず、セカンダリ側がとまっているようにみえるため、
		 * 本来はパケットの領域確保をリトライし、
		 * パケットを送信する必要がある(01-02以降で修正予定)。
		 */
		/* 01-01ではセカンダリ側のメモリ解放が漏れるが、
		 * プライマリ側がNULL panicするのを避けるため、NULLチェックのみ実施し、
		 * プライマリ側がタイムアウト検出でセカンダリ側を切り離すようにする。
		 */
		return;
	}
	
	hdr = (struct hvr_pkt_cmpl_or_bm_hdr *)buf;
	cmn_hdr = (struct hvr_packet_cmn_hdr *)buf;
	conn = hvr_get_connection_by_hvdev(rcmnd->hvdev);

/*P1020055 begin*/
	/* 相手ホストとの接続情報が取得できない場合（通常あり得ない）は何もしない */
	if (conn == NULL) {
		kfree(buf);
		return;
	}
/*P1020055 end*/

	/* 共通ヘッダを書き込む */
	hvr_build_pkt_cmn_header_iopath(
		HVR_PKT_SEC_PRI_UP_MNG_DONE,
		conn->cluster_id,
		cmn_hdr);
	
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	hdr->dev_id = rcmnd->hrdev->id;
	hdr->ioseq = rcmnd->ioseq;
	hdr->p_rcmnd_addr = rcmnd->s_prim_rcmnd_addr;
	hdr->ioresult = rcmnd->s_blk_status_local;
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);

/*P1021590 begin*/
	/* STALE化書き込み、TCP応答処理でのrcmndの参照が完了
	 * 受信スレッドを起床させてrcmndを解放する
	 */
	complete(&rcmnd->mng_done_wait);
/*P1021590 end*/

	/* パケット送信 */
	rc = hvr_send(conn, (unsigned char*)buf,
		sizeof(struct hvr_pkt_cmpl_or_bm_hdr),
		0);
	if (rc < 0) {
		pr_transp_err(
			"Failed to send write_stale_complete. rc=%d\n", rc);
	}
	kfree(buf);
	return;
}
/*P1020732 end*/
/*# ****************************************************************************
セカンダリ側からプライマリへビットマップを送信する

返り値
 なし

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
　無し
*******************************************************************************/
int hvr_s_send_recv_bm(				/*P1020656*/
	struct hvr_rpl_cmnd *rcmnd)
{
	int rc;
	struct hvr_connection *conn;
	unsigned long irq;
	char *buf;
	struct hvr_pkt_cmpl_or_bm_hdr *hdr;
	struct hvr_packet_cmn_hdr *cmn_hdr;


	buf = kmalloc(sizeof(struct hvr_pkt_cmpl_or_bm_hdr),
		      GFP_KERNEL);
/*P1020656 begin */
	if (buf == NULL) {
		return (-ENOMEM);
	}
/*P1020656 end */
	hdr = (struct hvr_pkt_cmpl_or_bm_hdr *)buf;
	cmn_hdr = (struct hvr_packet_cmn_hdr *)buf;
	conn = hvr_get_connection_by_hvdev(rcmnd->hvdev);

/*P1020055 begin*/
	/* 相手ホストとの接続情報が取得できない場合（通常あり得ない）はエラー*/
	if (conn == NULL) {
		kfree(buf);
		return (-EINVAL);
	}
/*P1020055 end*/
	
	/* 共通ヘッダを書き込む */
	hvr_build_pkt_cmn_header_iopath(
		HVR_PKT_SEC_PRI_BM,
		conn->cluster_id,
		cmn_hdr);
	
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	hdr->dev_id = rcmnd->hrdev->id;
	hdr->ioseq = rcmnd->ioseq;
	hdr->p_rcmnd_addr = rcmnd->s_prim_rcmnd_addr;
	hdr->ioresult = 0;
	bitmap_copy(hdr->recv_bm,
		    rcmnd->recv_pkt_bitmap,
		    HVR_RECV_BM_BITS);
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);

	/* パケット送信 */
	rc = hvr_send(conn, (unsigned char*)buf,
		sizeof(struct hvr_pkt_cmpl_or_bm_hdr),
		0);
	if (rc < 0) {
		pr_transp_err(
			"Failed to send recv_bitmap. rc=%d\n", rc);
	}
	kfree(buf);					/*P1010646*/
	return 0;					/*P1020656*/
}

/*P1020732 begin*/
/*# ********************************************************************
HAモニタに障害AZの問合せを発行する

返り値
 0:		問い合わせを発行した
 0以外:		問い合わせを発行できなかった

ロック
 必須条件:	hrdev_lock、rpl_cmnd->cmnd_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
int hvr_ha_mon_req_check_com(
	struct hvr_rpl_device *hrdev,
	struct hvr_rpl_cmnd *rcmnd)
{
	struct hvr_daemon_req_comm *hamon_req;
	int			rc;
	int			alloc_size;
	struct hvr_vol_device 	*hvdev;
	struct hvr_host		*sec_host;
	struct hvr_t_ha_mon_req_check_com trc_data1;


	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	trc_data1.label = 10;
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_HA_MON_REQ_CHECK_COM,
		&trc_data1, sizeof(trc_data1));

	/* 問い合わせ結果を格納する領域を確保する。 */
	hamon_req = hvr_alloc_daemon_request(
			/*P1020746 del*/
			1, &alloc_size);
	
	if (hamon_req == NULL) {
		/* 領域確保失敗 */
		/* タイムアウトしたセカンダリ側のIO結果はエラーとする */
		trc_data1.label = 20;
		trc_data1.rc = ENOMEM;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_HA_MON_REQ_CHECK_COM,
			&trc_data1, sizeof(trc_data1));

		return ENOMEM;
	}
	
	/* secのhvdev構造体を取得する */
	hvdev = hvr_get_hvdev_by_type(hrdev, HVR_VOL_TYPE_REMOTE);
	if (hvdev == NULL) {
		/* secのhvdev取得できない */
		trc_data1.label = 30;
		trc_data1.rc = ENOENT;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_HA_MON_REQ_CHECK_COM,
			&trc_data1, sizeof(trc_data1));
		
		return ENOENT;
	}
	
	/* hvdev構造体からsecのhost構造体を取得する */
	sec_host = hvr_get_sec_host(hvdev, HVR_VOL_TYPE_REMOTE);
	if (sec_host == NULL) {
		/* secのhost構造体アドレスを取得できない */
		trc_data1.label = 40;
		trc_data1.rc = ENOENT;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_HA_MON_REQ_CHECK_COM,
			&trc_data1, sizeof(trc_data1));
		
		return ENOENT;
	}
	
	/* sec側のhost構造体にha_mon_nameが設定されていない */
	if (sec_host->ha_mon_name[0] == '\0') {
		trc_data1.label = 50;
		trc_data1.rc = ENOENT;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_HA_MON_REQ_CHECK_COM,
			&trc_data1, sizeof(trc_data1));
		
		return ENOENT;
	}
	/* sec側のha_mon_nameと擬似デバイス名を引数の構造体に格納する */
	strncpy(hamon_req->host_name, 
		sec_host->ha_mon_name,
		HVR_MAX_HA_MON_NAME);
	
	strncpy(hamon_req->repli_dev, 
		hrdev->devname,
		HVR_MAX_REPLI_DEVICENAME);
	
	/* rcmnd構造体アドレスはコールバック関数で使用する */
	hamon_req->rcmnd_ptr = rcmnd;
	/* IOシーケンス番号を引数の構造体に格納する */	/*P1020847*/
	hamon_req->ioseq = rcmnd->ioseq;	/*P1020847*/
	hamon_req->hrdev = hrdev;	/*P1020880*/
	
	/* HVRDデーモンに「HAモニタへの障害AZの問合せ」を発行する。 */
	rc = hvr_daemon_req(
		HVR_DRVSVC_REQ_CHECK_COM,			/*P1020744*/
		hvr_sec_io_timeout_check_com_cb,
		hamon_req,
		HVR_DRVSVC_DATASIZE);
	
	if (rc != HVR_DAEMON_NORMAL) {
		/* HAモニタへの問い合わせが失敗した場合は、
		 * セカンダリ側のIO結果はエラーとする 
		 */
		trc_data1.label = 60;
		trc_data1.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_HA_MON_REQ_CHECK_COM,
			&trc_data1, sizeof(trc_data1));
		
		return rc;
	}
	
	/* HAモニタへ問い合わせが要求が発行された*/
	trc_data1.label = 100;
	trc_data1.rc = rc;
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_HA_MON_REQ_CHECK_COM,
		&trc_data1, sizeof(trc_data1));
		
	return 0;
}
/*# ********************************************************************
HAモニタにsecの擬似デバイスへstale化要求を発行する

返り値
 0:		stale化要求が発行された
 0以外:		stale化要求が発行されなかった

ロック
 必須条件:	無し
 確保解放:	hrdev_lock、rpl_cmnd->cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
int hvr_ha_mon_req_dev_stale(
	struct hvr_rpl_device *hrdev)
{
	struct hvr_daemon_req_comm *hamon_req;
	int			rc;
	int			alloc_size;
	struct hvr_vol_device 	*hvdev;
	struct hvr_host		*sec_host;
	struct hvr_t_ha_mon_req_dev_stale trc_data1;


	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	trc_data1.label = 10;
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_HA_MON_REQ_DEV_STALE,
		&trc_data1, sizeof(trc_data1));

	/* HAモニタへのstale化要求用領域確保 */
	hamon_req = hvr_alloc_daemon_request(
			/*P1020746 del*/
			1, &alloc_size);
	
	if (hamon_req == NULL) {
		/* 領域確保失敗 */
		trc_data1.label = 20;
		trc_data1.rc = ENOMEM;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_HA_MON_REQ_DEV_STALE,
			&trc_data1, sizeof(trc_data1));
			
		return ENOMEM;
	}
	
	/* secのhvdev構造体を取得する */
	hvdev = hvr_get_hvdev_by_type(hrdev, HVR_VOL_TYPE_REMOTE);
	if (hvdev == NULL) {
		/* secのhvdev取得できない */
		trc_data1.label = 30;
		trc_data1.rc = ENOENT;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_HA_MON_REQ_DEV_STALE,
			&trc_data1, sizeof(trc_data1));

		return ENOENT;
	}
	
	/* hvdev構造体からsecのhost構造体を取得する */
	sec_host = hvr_get_sec_host(hvdev, HVR_VOL_TYPE_REMOTE);
	if (sec_host == NULL) {
		/* secのhost構造体アドレスを取得できない */
		trc_data1.label = 40;
		trc_data1.rc = ENOENT;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_HA_MON_REQ_DEV_STALE,
			&trc_data1, sizeof(trc_data1));

		return ENOENT;
	}
	
	/* sec側のhost構造体にha_mon_nameが設定されていない */
	if (sec_host->ha_mon_name[0] == '\0') {
		trc_data1.label = 50;
		trc_data1.rc = ENOENT;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_HA_MON_REQ_DEV_STALE,
			&trc_data1, sizeof(trc_data1));
		
		return ENOENT;
	}
	/* sec側のha_mon_nameと擬似デバイス名を引数の構造体に格納する */
	strncpy(hamon_req->host_name, 
		sec_host->ha_mon_name,
		HVR_MAX_HA_MON_NAME);
	
	strncpy(hamon_req->repli_dev, 
		hrdev->devname,
		HVR_MAX_REPLI_DEVICENAME);
	
	/* hrdev構造体アドレスはコールバック関数で使用する */	
	hamon_req->hrdev = hrdev;		/*P1020889*/
	
	/* HVRDデーモンに「secへのstale化要求」を発行する。 */
	rc = hvr_daemon_req(
		HVR_DRVSVC_REQ_HVR_DEV_STALE,			/*P1020744*/
		hvr_sec_mng_ioerr_dev_stale_cb,
		hamon_req,
		HVR_DRVSVC_DATASIZE);
	
	if (rc != HVR_DAEMON_NORMAL) {
		/* HAモニタへのstale化要求が失敗した場合は、
		 * セカンダリ側のIO結果はエラーとする 
		 */
		trc_data1.label = 60;
		trc_data1.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_HA_MON_REQ_DEV_STALE,
			&trc_data1, sizeof(trc_data1));
		return rc;
	}
	
	/* HAモニタ経由でstale化要求が発行された*/
	trc_data1.label = 100;
	trc_data1.rc = rc;
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_HA_MON_REQ_DEV_STALE,
		&trc_data1, sizeof(trc_data1));
	return 0;
}
/*# ********************************************************************
secondaryへのI/Oタイムアウト発生時にHAモニタへ問い合わせ結果を
受信するコールバック関数

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	hrdev_lock、rpl_cmnd->cmnd_lock, dsm->rpl_dev_lock *P1021512*
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
void hvr_sec_io_timeout_check_com_cb(
	struct hvr_daemon_req_comm *p, 
	int result)
{
	struct hvr_rpl_cmnd	*rcmnd;
	struct hvr_rpl_device	*hrdev;
	struct hvr_base		*base;				/*P1021512*/
	struct hvr_dsm_rdev	*dsm_rdev;			/*P1021512*/
	unsigned long irq;
	int sec_stale_req;
	int rc;
	struct hvr_t_p_sec_io_timeout_check_com_cb trc_data1;


	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	sec_stale_req = 0;
	
	rcmnd = (struct hvr_rpl_cmnd *)p->rcmnd_ptr;
	hrdev = p->hrdev; /*P1020880*/
	base = hvr_get_hvr_base();				/*P1021512*/
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];	/*P1021512*/
	
	if (result != HVR_MON_NORMAL) {
		/* HAモニタへの問い合わせがエラー終了した。 */
		trc_data1.label = 10;
		sec_stale_req = 1;
	} else {
		
		switch (p->rinf) {
		case HVR_MON_PROB_OWN:
			/* レプリケーション元の通信障害 */
			/* 系切替のケース */
			/* 自ホスト異常の閉塞状態にする */		/*P1020939*/
			spin_lock_irqsave(&hrdev->hrdev_lock, irq);	/*P1020939*/
			if (hrdev->self_blockade != HVR_RPL_BLOCKADE) { /*P1020939*/
				pr_err("KALVxxxx-E The replication device %s is blockade status.\n", hrdev->devname); /*P1020939*/
			}						/*P1020939*/
			hrdev->self_blockade = HVR_RPL_BLOCKADE;	/*P1020939*/
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq); /*P1020939*/
//			hvr_blockade_rdev(hrdev);
			
			trc_data1.label = 40;
			sec_stale_req = 0;
			break;
/*P1020690 end */
		case HVR_MON_PROB_OPO:
			/* レプリケーション先の通信障害 */
			trc_data1.label = 50;	/*P1020690*/
			sec_stale_req = 1;
			break;
			
		case HVR_MON_PROB_EQU:
			/* 通信状態に差異が無いので、primary側での業務継続を優先
			 * secondary側はstaleにする
			 */
			trc_data1.label = 60;	/*P1020690*/
			sec_stale_req = 1;
			break;
		default:
			/* 上記以外 */
			/* 障害個所を特定できなかったので、primary側での業務継続を優先
			 * secondary側はstaleにする
			 */
			trc_data1.label = 70;	/*P1020690*/
			sec_stale_req = 1;
			break;
		}
	}

/*P1021512 begin*/
	if (sec_stale_req == 1) {
		rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
		if (rc != 0) {
			panic("KALVxxxx-E: Failed to handle online-secondary response timeout due to critical resource busy. errcode=%px,%d\n",
				&dsm_rdev->rpl_dev_lock, hrdev->id);
		}
	}
/*P1021512 end*/

	spin_lock_irqsave(&hrdev->hrdev_lock, irq);

/*P1020847 begin*/
	/* IOシーケンス番号が異なる場合は、すでにsec側から正常応答を受信完了し、
	 * コマンド自体完了していて次のコマンドとして利用されている状態なので終了する
	 */
	if (hvr_p_check_ioseq_completed(hrdev, p->ioseq) == 1) {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		trc_data1.label = 90;
		goto end;					/*P1021512*/
	}

	spin_lock(&rcmnd->cmnd_lock);

	/* pkt2のIO完了処理が完了している場合は、
	 * sec側のIOタイムアウト処理は不要なので終了する
	 **/
	if (rcmnd->p_pkt2_complete != 0) {
		spin_unlock(&rcmnd->cmnd_lock);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		trc_data1.label = 80;
		goto end;					/*P1021512*/
	}
/*P1020847 end*/

	if (sec_stale_req == 1) {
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
		rc = hvr_p_sec_error_handle_dsm_r_nolocked(rcmnd, hrdev);	/*P1021512*/
		
		if (rc == 1) {
			/* stale書き込みを要求したので、
			 * stale化が終わったらIOエラーにするケース
			 */
			/* cmnd_lockはhvr_p_sec_error_handleで解放済 */
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		} else {
			/* stale書き込みが終わった(実施済み)
			 * すでにstaleだったのでIO完了
			 */
			spin_lock(&rcmnd->cmnd_lock);
			spin_unlock(&hrdev->hrdev_lock);
			hvr_try_complete_req(hrdev, rcmnd,	/*P1020824*/
				HVR_IODONE_TYPE_VOL_REMOTE, irq);
		}
	} else {
		/* セカンダリ側のIO結果はエラーとする */
		rcmnd->p_blk_status_remote = BLK_STS_IOERR;
		
		/*! 1はpkt2がリトライアウトしたことを意味する */
		rcmnd->p_to2_retryout = 1;

		/* EBS1のwriteが終わっているか判定し、
		   完了していてiodoneをコール済みの場合は、
		   HVR_IODONE_TYPE_VOL_REMOTEだけiodoneする。
		   呼んでなかったらHVR_IODONE_TYPE_VOL_LOCALもiodoneする*/
		
		/* 対象のrcmndのIO結果をIOエラーにする */
		rcmnd->p_blk_status_local = BLK_STS_IOERR;
		
		spin_unlock(&hrdev->hrdev_lock);
		
		/* IO完了/IOキャンセル共通処理を呼び出す */
		hvr_try_complete_req(hrdev, rcmnd,		/*P1020824*/
				HVR_IODONE_TYPE_VOL_REMOTE, irq);
	}
	
end:								/*P1021512*/
	if (sec_stale_req == 1) {				/*P1021512*/
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);	/*P1021512*/
	}							/*P1021512*/

	trc_data1.hrdev = hrdev;
	trc_data1.rcmnd = rcmnd;
	trc_data1.rinf  = p->rinf;
	trc_data1.result = result;
	hvr_repl_trc(hrdev, 
		     HVR_T_P_SEC_IO_TIMEOUT_CHECK_COM_CB,
		     &trc_data1, sizeof(trc_data1));
	
	/* HAモニタ問い合わせ用に確保した領域の解放 */
	hvr_free_daemon_request(p);
	
	return;
}
/*# ********************************************************************
HAモニタ経由でstale化を行った時の実行結果を受信するコールバック関数

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	hrdev_lock、rpl_cmnd->cmnd_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
void hvr_sec_mng_ioerr_dev_stale_cb(
	struct hvr_daemon_req_comm *p, 
	int result)
{
	struct hvr_base		*base;
	struct hvr_rpl_device	*hrdev;
	struct hvr_t_p_sec_io_timeout_dev_stale_cb trc_data1;


	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	base = hvr_get_hvr_base();
	hrdev = p->hrdev;			/*P1020889*/

//	if (result != HVR_MON_NORMAL) {
//		/* HAモニタ経由のstale化がエラー終了した。 */
//		goto stale_err;
//	}
//	
//	switch (p->rinf) {
//	case HVR_MON_STALE_SUCCESS:
//		/* stale化が正常終了した */
//		/* sec側の擬似デバイスのactivityをonline-disableに変更する */
//		break;
//	case HVR_MON_STALE_HVRD_FAIL:
//		/* secのstale化がエラー終了した */
//		
//		break;
//	case HVR_MON_STALE_HAMON_FAIL:
//		/* HAモニタ内でエラーが発生しstale化が失敗した */
//		break;
//	default:
//		/* 上記以外 */
//		break;
//	}
	
/*P1020846 delete*/
	trc_data1.label = 100;
	trc_data1.hrdev = hrdev;
	trc_data1.result = result;
	trc_data1.rinf = p->rinf;;
	
	/* トレースを出力 */
	hvr_repl_trc(hrdev, 
		     HVR_T_P_SEC_IO_TIMEOUT_DEV_STALE_CB,
		     &trc_data1, sizeof(trc_data1));
	
	/* HAモニタ問い合わせ用に確保した領域の解放 */
	hvr_free_daemon_request(p);
	
	return;
}
/*# ********************************************************************
secの管理領域をreadし、stale化に必要な情報を設定する

返り値
 0: stale化に必要な設定が完了した
 0以外: stale化に必要な設定に失敗した
 
ロック
 必須条件:	無し
 確保解放:	hrdev_lock、hvdev_lock、rpl_cmnd->cmnd_lock、rpl_dev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
int hvr_read_rplmng_and_init_stale(
	struct hvr_rpl_device *hrdev,
	struct hvr_vol_device *hvdev,
	unsigned long long io_lba)	/* 管理領域の読み込み開始位置 */
{
	unsigned long hrdev_irq;
	unsigned long hvdev_irq;
	int rpl_id;
	int rc;
	struct hvr_rplmng *mngptr;	/*! 管理領域の有効面アドレス   */
	struct timespec64 now_tv;	/*! レプリ管理領域更新時刻     */
	char *readbuf;			/*! 管理領域用バッファ         */
	unsigned int read_size;		/*! 管理領域用バッファのサイズ */
	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_t_read_rplmng_and_init_stale trc_data1;


	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	trc_data1.label = 10;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_READ_RPLMNG_AND_INIT_STALE,
		&trc_data1, sizeof(trc_data1));

	base = hvr_get_hvr_base();
	spin_lock_irqsave(&(hrdev->hrdev_lock), hrdev_irq);
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), hrdev_irq);

	/* 管理領域read用バッファの確保 */
	read_size = (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);
	readbuf = (char *)kmalloc(read_size, GFP_KERNEL);
	if (readbuf == NULL) {
		trc_data1.hrdev = hrdev;
		trc_data1.label = 20;
		trc_data1.rc = -ENOMEM;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_READ_RPLMNG_AND_INIT_STALE,
			&trc_data1, sizeof(trc_data1));
		return -ENOMEM;
	}
	memset(readbuf, 0, read_size);
	
	spin_lock_irqsave(&(hrdev->hrdev_lock), hrdev_irq);
	
	/* EBS2側のhvdevアドレスを取得 */
	rpl_id = hvr_get_hvdev_rpl_id(hrdev, 
				      HVR_VOL_TYPE_LOCAL);
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), hrdev_irq);
	
	rc = hvr_ioctl_rpl_mng_io(hvdev, 
			io_lba + HVR_RPLMNG_TBL_OFFSET, 
			readbuf,
			sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM,
			DMA_FROM_DEVICE, 0);
	
	if (rc != 0) {
		kfree(readbuf);
		trc_data1.hrdev = hrdev;
		trc_data1.label = 30;
		trc_data1.rc = -EIO;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_READ_RPLMNG_AND_INIT_STALE,
			&trc_data1, sizeof(trc_data1));
		return -EIO;
	}

	spin_lock_irqsave(&(hvdev->hvdev_lock), hvdev_irq);
	mngptr = hvr_check_valid_rplmng(hvdev, readbuf);
	spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);
	
	if (mngptr == NULL) {
		/* 管理領域の形式が不正 */
		kfree(readbuf);
		trc_data1.hrdev = hrdev;
		trc_data1.label = 40;
		trc_data1.rc = -EIO;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_READ_RPLMNG_AND_INIT_STALE,
			&trc_data1, sizeof(trc_data1));
		return -EIO;
	}

	/* rpl_dev_lock(write) */
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		kfree(readbuf);
		trc_data1.hrdev = hrdev;
		trc_data1.label = 50;
		trc_data1.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_READ_RPLMNG_AND_INIT_STALE,
			&trc_data1, sizeof(trc_data1));
		return -EIO;
	}

/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
	
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno = mngptr->state_blk.seqno;
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno++;

	/* hvrRのrinfo構造体内変数の更新 */
	/* 管理領域から取得したseqnoを格納する */
	spin_lock_irqsave(&(hrdev->hrdev_lock), hrdev_irq);
	
	/* レプリ管理領域状態情報ブロックの更新 */
	mngptr->state_blk.seqno = dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno;
	mngptr->state_blk.rpl_status = HVR_RPL_STATE_STALE;
	mngptr->state_blk.real_dev_status[rpl_id] = HVR_RPL_VOLSTATE_STALE;
	mngptr->state_blk.real_dev_status[1 - rpl_id]  = HVR_RPL_VOLSTATE_SYNC;
	
	ktime_get_real_ts64(&now_tv);
	
	memcpy((void *)&(mngptr->state_blk.update_time),
	       (void *)&now_tv, sizeof(struct timespec64));

	/* hvdevの管理領域(キャッシュ)に反映する */
	memcpy(hvdev->rplmng,
	       mngptr, sizeof(struct hvr_rplmng));
	
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), hrdev_irq);
	
	/* updateする */
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		kfree(readbuf);
		trc_data1.hrdev = hrdev;
		trc_data1.label = 60;
		trc_data1.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_READ_RPLMNG_AND_INIT_STALE,
			&trc_data1, sizeof(trc_data1));
		return -EIO;
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

	trc_data1.label = 100;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_READ_RPLMNG_AND_INIT_STALE,
		&trc_data1, sizeof(trc_data1));

	kfree(readbuf);
	return 0;
}
/*P1020732 end*/
