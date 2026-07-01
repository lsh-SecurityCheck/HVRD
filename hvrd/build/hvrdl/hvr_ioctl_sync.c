
#include <linux/wait.h>
#include <linux/spinlock.h>
#include <linux/sched.h>
#include <linux/blkdev.h>        // block layer全般
#include <linux/bio.h>           // bio操作
#include <linux/mm.h>            // alloc_pages, __free_pages, PAGE_SIZE
#include <linux/slab.h>          // kmalloc, kfree
#include <linux/errno.h>         // エラーコード
#include <linux/mempool.h>       // mempool操作

#include "libhvrdl.h"

#include "hvr_ioctl.h"
#include "hvr_base.h"
#include "hvr_macros.h"
#include "hvr_replication_device.h"
#include "hvr_control_kern.h"
#include "hvr_transport.h"
#include "hvr_trace_data.h"
#include "hvr_trace.h"
#include "hvr_timer.h"

#include "hvr_iodone.h"
#include "hvr_dsm.h"


/*P1021130 begin*/
/*# ****************************************************************
hvr_async_copy_io_context構造体の初期化関数
返り値
 なし
ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し	
****************************************************************#*/
void hvr_init_async_copy_ctx(struct hvr_async_copy_io_context *ctx)
{
	ctx->activate_count = 0;				/*P1021388*/
	ctx->has_error = 0;					/*P1021388*/
	ctx->error_lba = 0;					/*P1021388*/
	ctx->error_code = 0;					/*P1021388*/
	ctx->overlap_userio = 0;				/*P1021388*/
	init_waitqueue_head(&ctx->wait_q);
	INIT_LIST_HEAD(&ctx->read_wait_queue);			/*P1021388*/
	INIT_LIST_HEAD(&ctx->read_allow_queue);			/*P1021388*/
	INIT_LIST_HEAD(&ctx->read_queue);			/*P1021388*/
	INIT_LIST_HEAD(&ctx->write_queue);
	INIT_LIST_HEAD(&ctx->write_exec_queue);			/*P1021388*/
	INIT_LIST_HEAD(&ctx->recycle_queue);

}

/*P1021388 delete*/
/*P1021388 begin*/
/*# ****************************************************************
指定したIO範囲をhrdevの発行中の非同期コピー用I/OのLBA,サイズに設定する
返り値
 0:		成功
 -ENOMEM:	失敗
ロック
 必須条件:	hrdev_lock
 確保解放:	無し
 解放確保:	hrdev_lock
 確保のみ:	無し
 解放のみ:	無し
備考
 本関数はhrdev_lockを確保した状態でリターンする
****************************************************************#*/
static int hvr_queue_asyncio_lba_and_size(
	unsigned long long read_lba,
	unsigned long long write_lba, 
	int iosize,
	struct hvr_rpl_device *hrdev)
{
	struct hvr_base *base;
	struct hvr_async_copy_io_context *ctx;
	struct hvr_async_copy_io *async_io;
	struct request *req;					/*P1021372*/


	base = hvr_get_hvr_base();
	ctx = &hrdev->rinfo.async_copy_ctx;


	/* struct hvr_async_copy_ioのリソース再利用のため、
	 * 再利用リストにあればリストから取り出して再利用する。
	 * 無い場合は新規に確保する */
	async_io = list_first_entry_or_null(&ctx->recycle_queue, struct hvr_async_copy_io, async_copy_list_ent);
	if (async_io != NULL) {
		list_del_init(&async_io->async_copy_list_ent);
		spin_unlock_irq(&hrdev->hrdev_lock);
	} else {
		spin_unlock_irq(&hrdev->hrdev_lock);
		async_io = kzalloc(sizeof(struct hvr_async_copy_io), GFP_KERNEL);
		if (async_io == NULL) {
			spin_lock_irq(&hrdev->hrdev_lock);
			return -ENOMEM;
		}
		async_io->req_wr = NULL;			/*P1021372*/
		async_io->hrdev = NULL;
		async_io->rcmnd = NULL;
		async_io->page = NULL;		
	}

/*P1021372 begin*/
	/* 再利用されたasync_ioがsyncのwrite発行処理をするよりも前に
	 * 未使用リストに戻されていた場合はsyncのwriteのrequestを確保したままである。
	 * ここで一旦解放してから再確保する
	 * なお、requestのメンバが既に設定されている場合があるためrequestの再利用はしない*/
	if (async_io->req_wr != NULL) {
		hvr_mq_free_request(async_io->req_wr);
		async_io->req_wr = NULL;
	}
	/* syncのwriteは擬似デバイスのIOパス(queue_rq)を使用するため
	 * 擬似デバイスのrequestを確保する。
	 * HVRDが発行するrequestであることを区別するため、HVR_REQ_PRV_OUT
	 * を指定して確保する。
	 * syncオペレーションのread実行待ち(read_wait_queue)への登録により前に、
	 * あらかじめwrite用のrequestも獲得しておく。
	 * read実行待ちにすると、これとLBAが重複するユーザデータwriteが
	 * requestを獲得したままの状態でで待機となる。
	 * syncのread後のwrite処理がrequestが枯渇状態でブロックした場合に、
	 * 双方のIO処理がお互いに停止(ハング)になるため。
	 */
	req = blk_mq_alloc_request(
			hrdev->queue,
			HVR_REQ_PRV_OUT,
			0);
	if (IS_ERR(req)) {
		spin_lock_irq(&hrdev->hrdev_lock);
		/* recycle_queueに接続することで関数の呼び出し元でまとめて解放する */
		async_io->req_wr = NULL;
		list_add_tail(&async_io->async_copy_list_ent, &ctx->recycle_queue);
		return -ENOMEM;
	}
	async_io->req_wr = req;

	/* LBA範囲とIO長を設定してread発行待ちキューに追加する */
	/* 本処理以降、syncのwriteが完了するまで
	 * 範囲が重複するユーザーIOの発行は保留される */
/*P1021372 end*/
	async_io->read_lba = read_lba;
	async_io->write_lba = write_lba;
	async_io->iosize = iosize;

	spin_lock_irq(&hrdev->hrdev_lock);
	list_add_tail(&async_io->async_copy_list_ent, &ctx->read_wait_queue);
	hvr_check_noexist_overlap_rcmnd(hrdev);
	return 0;
}
/*P1021388 end*/

/*# ************************************************************
非同期コピーIOの実行中カウントをデクリメントする関数
引数
 hrdev:レプリケーション用擬似デバイスの構造体へのポインタ
返り値 なし
ロック
 必須条件:	hrdev->hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
本関数は必ずhrdev->hrdev_lockで保護した状態で呼び出すこと
************************************************************#*/
static void hvr_dec_async_copy_activate_count(struct hvr_rpl_device *hrdev)
{	
/*P1021130 begin*/
/*P1021388 delete*/
	hrdev->rinfo.async_copy_ctx.activate_count--; /* 実行中のIO処理数をデクリメント */
	if(hrdev->rinfo.async_copy_ctx.activate_count < 0){
		pr_err("async_copy_ctx.activate_count is negative. reset to 0.¥n");
		hrdev->rinfo.async_copy_ctx.activate_count = 0;
	}
/*P1021130 end*/
}

/*# ********************************************************************
非同期コピーIOのリソースを解放する関数
引数
 async_io:非同期コピーIOの構造体へのポインタ
返り値 なし
ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し
特記事項 無し
************************************************************#*/
static void hvr_free_async_copy_io(struct hvr_async_copy_io *async_io)	/*P1021388*/
{
	struct hvr_base *base;
	

	base = hvr_get_hvr_base();

/*P1021372 begin*/
	if (async_io->req_wr != NULL) {
		hvr_mq_free_request(async_io->req_wr);
		async_io->req_wr = NULL;
	}
/*P1021372 end*/
	if (async_io->page != NULL) {
		__free_pages(async_io->page, 6);			/*P1010620*//*P1021388*/
	}
	if (async_io->rcmnd != NULL) {
		mempool_free(async_io->rcmnd, &base->rpl_cmnd_pool);	/*P1021388*/
	}
	kfree(async_io);						/*P1021388*/
}

/*# ********************************************************************
ioctlでのレプリケーション擬似デバイスのユーザデータ領域へのreadの完了処理

返り値
 RQ_END_IO_FREE:	正常終了

ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
static enum rq_end_io_ret hvr_end_p_async_read(
	struct request *req,
	blk_status_t blk_status)
{
	struct hvr_rpl_device	*hrdev;
	struct hvr_async_copy_io *async_io;				/*P1021388*/
	struct hvr_t_ioctl_repli_userdata_io_read trc_data;
	unsigned long irq;
	struct hvr_async_copy_io_context *ctx;


	async_io = req->end_io_data;					/*P1021388*/
	hrdev = async_io->hrdev;					/*P1021388*/
	ctx = &hrdev->rinfo.async_copy_ctx;				/*P1021130*/

	/* rquest配下のbioを全て解放する */
	hvr_rq_unprep_clone(req);

	spin_lock_irqsave(&hrdev->hrdev_lock, irq);

	/* リターンコード判定、write queueエンキュー*/
	if (blk_status != BLK_STS_OK) {
		/* IOエラーの場合はwriteを発行せずに完了処理へ */
		/* 独自トレース採取 */
		trc_data.line_num = __LINE__;
		trc_data.rc = -EIO;
		trc_data.blk_status = blk_status;
		trc_data.lba = req->__sector;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_USERDATA_IO_READ,
			&trc_data, sizeof(trc_data));

		hvr_dec_async_copy_activate_count(hrdev);	/* 実行中の処理数をデクリメント *//*P1021130*/
		ctx->has_error = 1; /* エラー発生を記録 */
		if((ctx->error_lba == 0) || 	/*P1021288*/
		   (ctx->error_lba > req->__sector)) {
			ctx->error_lba = async_io->write_lba;	/* エラー発生の最小LBAを記録 *//*P1021388*/
		}
		ctx->error_code = -EIO; /* エラー要因を記録 */
		/* async_io再利用キューにエンキューする */
		list_move_tail(&async_io->async_copy_list_ent, &ctx->recycle_queue);
	} else {
		/* IO成功の場合はwrite待ちキューにエンキューする */
		list_move_tail(&async_io->async_copy_list_ent, &ctx->write_queue);	/*P1021388*/
	}
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);		/*P1021379*/


	wake_up(&ctx->wait_q); /* IO完了を待っているプロセスを起こす */

	return RQ_END_IO_FREE;
}
/*# ****************************************************************
syncコマンドからの非同期コピーIOのリード処理
返り値
 成功:0
 失敗:-1
ロック
 必須条件:	無し
 確保解放:	rcmnd->cmnd_lock, hrdev->hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し	
特記事項
 無し
****************************************************************#*/
static int hvr_issue_async_read(
	struct hvr_vol_device *hvdev,					/*P1021388*/
	struct hvr_async_copy_io *async_io) 				/*P1021388*/
{
	struct hvr_base			*base;
	struct hvr_rpl_device	*hrdev;
	struct request_queue *rq;	/* ローカルボリュームのrequest queue*/
	struct request *req;	/* ローカルボリュームのrequest */
	struct hvr_rpl_cmnd *rcmnd;
	
	struct page *pages;	/* IOバッファ用のページ */
	blk_status_t rc;
	int ret;
	int nr_pages;
	int line_num;
	struct hvr_t_ioctl_repli_userdata_io_read 	trc_data;
	struct hvr_async_copy_io_context *ctx;
	unsigned long long read_lba;					/*P1021388*/
	unsigned long long write_lba;					/*P1021388*/
	unsigned long size;				/* IOサイズ(バイト) *//*P1021388*/


	base = hvr_get_hvr_base();
	
	rq = hvdev->rq;
	hrdev = hvdev->hrdev;
	ctx = &hrdev->rinfo.async_copy_ctx; /*1021130*/


	read_lba = async_io->read_lba;					/*P1021388*/
	write_lba = async_io->write_lba;				/*P1021388*/
	size = async_io->iosize * hrdev->blksize;			/*P1021388*/

	/* 必要なページ数を計算 */
	nr_pages = (size + PAGE_SIZE - 1) / PAGE_SIZE;


	if (async_io->page == NULL) {					/*P1021388*/
		/* IOバッファ用ページ確保(2**6ページ = 256KB) */
		pages = alloc_pages(GFP_KERNEL, 6);
		if (pages == NULL) {
			ret = RC_ENOMEM;
			line_num = __LINE__;
			goto err;
		}
		async_io->page = pages;					/*P1021388*/
	}

	if(async_io->rcmnd == NULL) {
		/* rcmnd確保 */
		rcmnd = hvr_alloc_rpl_cmnd(NULL, hrdev, NULL);
		if (rcmnd == NULL) {
			/* メモリ不足で確保に失敗した場合はI/O発行しない */
			/* 独自トレースはhvr_alloc_rpl_cmnd内で採取済み */
			ret = -ENOMEM;
			line_num = __LINE__;
			goto err;
		}
		async_io->rcmnd = rcmnd;
	}

	async_io->hrdev = hrdev;					/*P1021388*/
	rcmnd = async_io->rcmnd;					/*P1021388*/
	pages = async_io->page;						/*P1021388*/

	spin_lock_irq(&rcmnd->cmnd_lock);

	rcmnd->p_req_rpl = NULL;		/*P1010676*/
	rcmnd->p_rmng_upd_status = HVR_RMNG_UPD_NONE;

/*P1021005 begin*/
// syncオペレーションは本関数でreadを発行し、
// hvr_end_p_async_read関数でIO完了処理が終了するまで待つ。
// IO完了後、自前でrcmndを解放するため、
// rcmnd_refcountやentryを使った解放処理は不要である
//	list_add(&rcmnd->entry, &hrdev->rinfo.rcmnd_in_progress);
//	rcmnd->p_req_refcount |= HVR_RCMND_REQ_RCNT_ST_EBS1_IO;
//	
//	rcmnd->rcmnd_refcount++;	/* EBS1へIO中 */
/*P1021005 end*/

/*P1020992 begin*/
// syncのReadはパラメータ通りにリセットしてリトライするのは
// 現時点で対応しない。IO完了処理でもタイマーを再設定していない
//	rcmnd->rcmnd_refcount++;	/* TO_P3起動中 */
//	/* ローカルのボリュームのIOの完了のタイマーを起動する */
//	hvr_add_timer(HVR_TM_P_LOCAL_IO, rcmnd);
/*P1020992 end*/
	spin_unlock_irq(&rcmnd->cmnd_lock);
	
	/* ローカルのボリュームに発行するrequestを確保する */
	req = blk_mq_alloc_request(
			rq,
			REQ_OP_DRV_IN,
			0);
	if (IS_ERR(req)) {
		line_num = __LINE__;
		ret = -ENOMEM;
		goto err;
	}

	req->__sector = read_lba;
	req->__data_len = size;
	req->nr_phys_segments = nr_pages;
	req->cmd_flags = REQ_OP_READ;

	req->end_io = hvr_end_p_async_read;
	req->end_io_data = async_io;					/*P1021388*/

	req->bio = NULL;
	req->biotail = NULL;

	/* bioを確保する */
	req->bio = bio_alloc_bioset(rq->disk->part0,
					nr_pages, 0, GFP_KERNEL, &fs_bio_set);
	if (req->bio == NULL) {
		line_num = __LINE__;
		ret = -ENOMEM;
		goto free_rq;
	}

	req->bio->bi_end_io = hvr_end_clone_bio;

	ret = bio_add_page(req->bio, pages, size, 0);
	if (ret != size) {
		line_num = __LINE__;
		ret = -ENOMEM;
		goto free_bio;
	}

	spin_lock_irq(&rcmnd->cmnd_lock);
	rcmnd->req_local = req;
	rcmnd->issue_io[hvdev->rpl_id] = 1;
	/* 初回のIO発行時刻を保存する */
	rcmnd->rcount[hvdev->rpl_id].first_io_issue_time = jiffies;
	spin_unlock_irq(&rcmnd->cmnd_lock);

	rc = hvr_insert_cloned_request(req);
	if (rc != BLK_STS_OK) {
		line_num = __LINE__;
		ret = -EIO;
		goto free_bio;
	}

	return 0;

free_bio:
	bio_put(req->bio);
free_rq:
	hvr_mq_free_request(req);
err:
	spin_lock_irq(&hrdev->hrdev_lock);
	if (async_io != NULL) {						/*P1021388*/
		/* async_io再利用キューにエンキューする */		/*P1021388*/
		list_move_tail(&async_io->async_copy_list_ent, &ctx->recycle_queue);	/*P1021388*/
	}
	ctx->has_error = 1; /* エラー発生を記録 */
	if((ctx->error_lba == 0) || 	/*P1021288*/
	   (ctx->error_lba > read_lba)) {
		ctx->error_lba = read_lba; /* エラー発生の最小LBAを記録 */
	}
	ctx->error_code = ret; /* エラー要因を記録 */
	hvr_dec_async_copy_activate_count(hrdev); /* 実行中のIO処理数をデクリメント *//*P1021130*/
	spin_unlock_irq(&hrdev->hrdev_lock);				/*P1021379*/

	trc_data.line_num = line_num;
	trc_data.rc = ret;
	trc_data.lba = read_lba;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_USERDATA_IO_READ,
		&trc_data, sizeof(trc_data));
	return ret;
}

/*# ********************************************************************
ioctlでのレプリケーション擬似デバイスのユーザデータ領域へのwriteの完了処理

返り値
 RQ_END_IO_FREE:	正常終了

ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
static enum rq_end_io_ret hvr_end_p_async_write(
	struct request *req,
	blk_status_t blk_status)
{
	struct hvr_rpl_device	*hrdev;
	struct hvr_async_copy_io *async_io;				/*P1021388*/
	struct hvr_async_copy_io_context *ctx;
	struct hvr_t_ioctl_repli_userdata_io_write trc_data;
	unsigned long irq;


	async_io = req->end_io_data;					/*P1021388*/

	hrdev = async_io->hrdev;
	ctx = &hrdev->rinfo.async_copy_ctx; 	/*1021130*/

	/* rquest配下のbioを全て解放する */
	hvr_rq_unprep_clone(req);

	spin_lock_irqsave(&hrdev->hrdev_lock, irq);			/*P1021379*/

	/* リターンコード判定 */
	if (blk_status != BLK_STS_OK) {
		/* IOエラーの場合はwriteを発行せずに完了処理へ */
		/* 独自トレース採取 */
		trc_data.line_num = __LINE__;
		trc_data.rc = -EIO;
		trc_data.blk_status = blk_status;
		trc_data.lba = async_io->write_lba;			/*P1021388*/
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_USERDATA_IO_WRITE,
			&trc_data, sizeof(trc_data));
		ctx->has_error = 1; /* エラー発生を記録 */
		if((ctx->error_lba == 0) || 	/*P1021288*/
		   (ctx->error_lba > async_io->write_lba)) {		/*P1021388*/
			/* エラー発生の最小LBAを記録 */
			ctx->error_lba = async_io->write_lba;		/*P1021388*/
		}
		ctx->error_code = -EIO; /* エラー要因を記録 */
	}

	hvr_dec_async_copy_activate_count(hrdev); /* 実行中のIO処理数をデクリメント *//*P1021130*/

	/* 本関数完了後requestは解放されるためNULLを設定*/		/*P1021372*/
	async_io->req_wr = NULL;					/*P1021372*/
	/* async_io再利用キューにエンキューする */			/*P1021388*/
	list_move_tail(&async_io->async_copy_list_ent, &ctx->recycle_queue); 	/*P1021388*/

/*P1021388 begin*/
	/* SyncのWriteが完了したことにより、
	 * IO範囲の重複により発行を保留していたユーザーIOが
	 * 発行できるようになっている場合がある。 
	 * ハードウェアキューをキックすることでBlock層にユーザーIOの
	 * request発行をリトライさせる。 */
	if (ctx->overlap_userio != 0) {
		 blk_mq_run_hw_queues(hrdev->queue, true);
		/* blk_mq_run_hw_queues()で
		 * 保留していたユーザーIOをディスパッチするため
		 * IO範囲重複フラグを下げる
		 * なお、IO範囲の重複が解消しなかった場合は
		 * ディスパッチされたrequestのIO範囲重複判定により
		 * 再度本フラグが設定される */
		 ctx->overlap_userio = 0;
	}
/*P1021388 end*/
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

	wake_up(&ctx->wait_q); /* IO完了を待っているプロセスを起こす */

	return RQ_END_IO_FREE;
}

/*# ****************************************************************
非同期readの完了後に非同期writeを発行する処理
返り値
 成功:0
 失敗:-1
ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し	
特記事項
 無し
****************************************************************#*/
static int hvr_issue_async_write_after_read(
	struct hvr_async_copy_io *async_io)			/*P1021388*/
{
	struct hvr_rpl_device *hrdev;
	struct hvr_base *base;
	struct request_queue *rq;	/* ローカルボリュームのrequest queue*/
	struct request *req;		/* ローカルボリュームのrequest */
	blk_status_t rc;
	int ret;
	int nr_pages;
	int line_num;
	struct hvr_t_ioctl_repli_userdata_io_write trc_data;
	struct hvr_async_copy_io_context *ctx;
	unsigned long size;		/* IOサイズ(バイト)*/	/*P1021404*/


	base = hvr_get_hvr_base();
	
	hrdev = async_io->hrdev;				/*P1021388*/
	ctx = &hrdev->rinfo.async_copy_ctx; 			/*P1021130*/
	size = async_io->iosize * hrdev->blksize;		/*P1021404*/

	/* 擬似デバイスのrequest queueを取得 */
	rq = hrdev->gendisk->queue;

	/* Writeサイズのページ数を計算 */
	nr_pages = (size + PAGE_SIZE - 1) / PAGE_SIZE;	/*P1021388*//*P1021404*/


	/* 予め確保していたrequestを使用する */			/*P1021372*/
	req = async_io->req_wr;					/*P1021372*/
	if (req == NULL) {					/*P1021372*/
/*P1021372 delete*/
		line_num = __LINE__;
		ret = -ENOMEM;
		goto err;
	}

	req->__sector = async_io->write_lba;			/*P1021388*/
	req->__data_len = size;					/*P1021388*//*P1021404*/
	req->nr_phys_segments = nr_pages;

	req->end_io = hvr_end_p_async_write;
	req->end_io_data = async_io;

	req->bio = NULL;
	req->biotail = NULL;

	/* bioを確保する */
	req->bio = bio_alloc_bioset(rq->disk->part0,
					nr_pages, 0, GFP_KERNEL, &fs_bio_set);
	if (req->bio == NULL) {
		line_num = __LINE__;
		ret = -ENOMEM;
		goto free_rq;
	}

	ret = bio_add_page(req->bio,				/*P1021388*/
		async_io->page,					/*P1021388*/
		size,						/*P1021388*//*P1021404*/
		0);						/*P1021388*/
	if (ret != size) {					/*P1021388*//*P1021404*/
		line_num = __LINE__;
		ret = -ENOMEM;
		goto free_bio;
	}

	req->bio->bi_end_io = hvr_end_clone_bio;

	/* requestを擬似デバイスのRequest Queueへ投入する */
retry_insert:							/*P1021373*/
	rc = hvr_insert_cloned_request(req);
/*P1021373 begin*/
	switch (rc) {
	case BLK_STS_OK:
		break;
	case BLK_STS_DEV_RESOURCE:
		/* FALLTHROUGH */
	case BLK_STS_RESOURCE:
		 /* 他のIOを処理させるために1ms待ってからリトライする */
		msleep(1);
		goto retry_insert;
	case BLK_STS_IOERR:
		/* FALLTHROUGH */
	default:
/*P1021373 end*/
		line_num = __LINE__;
		ret = -EIO;
		goto free_bio;
	}

	return 0;

free_bio:
	bio_put(req->bio);
free_rq:							/*P1010691*/
	hvr_mq_free_request(req);
err:
	spin_lock_irq(&hrdev->hrdev_lock);
	/* write発行失敗のためNULLを設定*/			/*P1021372*/
	async_io->req_wr = NULL;				/*P1021372*/
	ctx->has_error = 1; /* エラー発生を記録 */
	if((ctx->error_lba == 0) || 	/*P1021288*/
	   (ctx->error_lba > async_io->write_lba)) {
		ctx->error_lba = async_io->write_lba; /* エラー発生の最小LBAを記録 */
	}
	ctx->error_code = ret; /* エラー要因を記録 */
	hvr_dec_async_copy_activate_count(hrdev); /* 実行中のIO処理数をデクリメント *//*P1021130*/
	/* async_io再利用キューにエンキューする */		/*P1021388*/
	list_move_tail(&async_io->async_copy_list_ent, &ctx->recycle_queue);	/*P1021388*/
	spin_unlock_irq(&hrdev->hrdev_lock);

	trc_data.line_num = line_num;
	trc_data.rc = ret;
	trc_data.lba = async_io->write_lba;			/*P1021388*/
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_USERDATA_IO_WRITE,
		&trc_data, sizeof(trc_data));

	wake_up(&ctx->wait_q); /* IO完了を待っているプロセスを起こす */

	return ret;
}

/*P1021130 begin*/
/*# ****************************************************************
指定したIO範囲がsyncの多重のIO範囲と重複するか確認する関数
返り値
 true:	IO範囲がsyncのIO範囲と重複する
 false:	IO範囲がsyncのIO範囲と重複しない
ロック
 必須条件:	hrdev->hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し	
****************************************************************#*/
bool hvr_check_overlap_async(
	unsigned long long lba, 
	int iosize, 
	struct hvr_rpl_device *hrdev)
{
	struct hvr_base *base;
	struct hvr_rinfo *rinfo;
	struct hvr_async_copy_io *async_io;			/*P1021388*/
	int overlap_exist;					/*P1021388*/

	overlap_exist = 0;					/*P1021388*/
	base = hvr_get_hvr_base();
	rinfo = &hrdev->rinfo;


/*P1021388 begin*/
	/*syncのread待ちもしくはsyncのread発行中のIO範囲が引数で指定されたIO範囲と
	 *重複していたらtrue */
	list_for_each_entry (async_io, &hrdev->rinfo.async_copy_ctx.read_wait_queue, async_copy_list_ent) {
		if (HVR_CHECK_RPLMNG_CONFLICT(lba, 
			lba + iosize,
			async_io->write_lba,
			async_io->write_lba +
				async_io->iosize) == 0) {
			overlap_exist = 1;
			goto end;
		}
	}

	list_for_each_entry (async_io, &hrdev->rinfo.async_copy_ctx.read_allow_queue, async_copy_list_ent) {
		if (HVR_CHECK_RPLMNG_CONFLICT(lba, 
			lba + iosize,
			async_io->write_lba,
			async_io->write_lba +
				async_io->iosize) == 0) {
			overlap_exist = 1;
			goto end;
		}
	}

	list_for_each_entry (async_io, &hrdev->rinfo.async_copy_ctx.read_queue, async_copy_list_ent) {
		if (HVR_CHECK_RPLMNG_CONFLICT(lba, 
			lba + iosize,
			async_io->write_lba,
			async_io->write_lba +
				async_io->iosize) == 0) {
			overlap_exist = 1;
			goto end;
		}
	}

	list_for_each_entry (async_io, &hrdev->rinfo.async_copy_ctx.write_queue, async_copy_list_ent) {
		if (HVR_CHECK_RPLMNG_CONFLICT(lba, 
			lba + iosize,
			async_io->write_lba,
			async_io->write_lba +
				async_io->iosize) == 0) {
			overlap_exist = 1;
			goto end;
		}
	}

	list_for_each_entry (async_io, &hrdev->rinfo.async_copy_ctx.write_exec_queue, async_copy_list_ent) {
		if (HVR_CHECK_RPLMNG_CONFLICT(lba, 
			lba + iosize,
			async_io->write_lba,
			async_io->write_lba +
				async_io->iosize) == 0) {
			overlap_exist = 1;
			goto end;
		}
	}

end:
	if (overlap_exist == 1) {
		/* SYNCのIO範囲と重複するユーザーIOが存在する事を記録することで
		 * SYNCのIO完了時にユーザーIOのrequestを再ディスパッチさせる */
		hrdev->rinfo.async_copy_ctx.overlap_userio = 1;
		return true;
	}

/*P1021388 end*/
	return false;
}

/*# ****************************************************************
syncでこれからユーザデータをReadしようとしている範囲と			P1021485
発行中のユーザーデータのWriteの範囲が重複していない事を判定する関数	P1021485
返り値
 true:	Write発行中のrcmndとIO範囲が重複しない				P1021485
 	syncのReadのIOが一つ以上存在する				P1021485
 false:	Write発行中のrcmndとIO範囲が重複しない				P1021485
 	syncのReadを検出する前に重複するReadを検出した			P1021485
ロック
 必須条件:	hrdev->hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し	
****************************************************************#*/
bool hvr_check_noexist_overlap_rcmnd(
	struct hvr_rpl_device *hrdev)
{
	struct hvr_rinfo *rinfo;
	struct hvr_rpl_cmnd *rcmnd;
	unsigned long long lba;
	long long iosize;
	struct hvr_base *base;
	struct hvr_async_copy_io *async_io;		/*P1021388*/
	struct hvr_async_copy_io *async_io_next;	/*P1021388*/
	int count;					/*P1021388*/


	base = hvr_get_hvr_base();
	rinfo = &hrdev->rinfo;
/*P1021388 begin*/
	count = 0;

	list_for_each_entry_safe(async_io, async_io_next, &hrdev->rinfo.async_copy_ctx.read_wait_queue, async_copy_list_ent) {
		lba = async_io->write_lba;
		iosize = async_io->iosize;

		/* syncのIO範囲(パーティション補正前)にWrite範囲(パーティション補正前)
		 * が重複する仕掛中のrcmndが無いか確認する
		 */
		/* syncオペレーションに発行されたユーザーIOのリスト(user_io_write_lba_list)に接続されている
		 * 全てのrcmndとIO範囲が重複していない事を確認する。 */
		list_for_each_entry (rcmnd, &rinfo->async_copy_ctx.user_io_write_lba_list, write_lba_entry) {
			if (HVR_CHECK_RPLMNG_CONFLICT(lba, 
				lba + iosize,
				rcmnd->sector,
				rcmnd->sector + rcmnd->nr_sectors) == 0) {
				/* syncのReadはLBAの昇順に発行するため、			P1021485
				 * LBAの昇順にソートされているリストread_wait_queueの要素と	P1021485
				 * 発行中WriteのIO範囲の重複を検出した時点で			P1021485
				 * 以後の探索を打ち切る						P1021485*/
				goto end;
			}
		}
		 /* 確認したrcmndをリストの末尾に移動する */
		list_move_tail(&async_io->async_copy_list_ent, &rinfo->async_copy_ctx.read_allow_queue);
		count++;
	}
end:
	if (count != 0) {
		return true;
	}

	return false;
/*P1021388 end*/
}
/*P1021130 end*/

/*# ****************************************************************
非同期コピーIO発行の条件を満たしているか確認する関数
返り値
 条件を満たしている:true
 条件を満たしていない:false
ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し	
特記事項
 trueを返すときはhrdev_lockを保持したまま返す。
 falseを返すときはhrdev_lockを解放してから返す。
****************************************************************#*/
static bool hvr_check_async_copy_event(
	struct hvr_rpl_device *hrdev)
{
	struct hvr_base *base;
	struct hvr_async_copy_io_context *ctx;


	base = hvr_get_hvr_base();
	ctx = &hrdev->rinfo.async_copy_ctx;

	spin_lock_irq(&hrdev->hrdev_lock);

	if (!list_empty(&ctx->write_queue) ||     /* write待ちがある */
        	(ctx->activate_count < base->cluster.hvr_max_async_copy_ios) || /* 新規readできる多重度の空きがある */
	        (ctx->has_error != 0) ||              /* IOエラーが発生している。*/
		!list_empty(&ctx->read_allow_queue)) {	/*P1021388*/
		return true;
	}

	spin_unlock_irq(&hrdev->hrdev_lock);
	return false;
}

/*# ****************************************************************
syncコマンドからの非同期コピーIO発行処理
返り値
 成功:0
 失敗:-1
ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し	
特記事項
 無し
****************************************************************#*/
int hvr_issue_async_copy_io(struct hvr_vol_device *hvdev, 
			unsigned long long read_lba, 
			unsigned long long write_lba, 
			int iosize)
{
	struct hvr_rpl_device *hrdev;
	struct hvr_async_copy_io *async_io_write;		/*P1021388*/
	struct hvr_async_copy_io *async_io_read;		/*P1021388*/
	struct list_head *list_next;
	struct hvr_async_copy_io_context *ctx;
	struct hvr_t_ioctl_repli_userdata_async_copy trc_data;
	int rc;
	struct hvr_base *base;
	struct hvr_async_copy_io *async_io;			/*P1021388*/
	struct hvr_async_copy_io *async_io_next;		/*P1021388*/



	rc = 0;
	hrdev = hvdev->hrdev;

	base = hvr_get_hvr_base();

	ctx = &hrdev->rinfo.async_copy_ctx;

	while(true) {
        	/* 条件を満たすまで待機(条件満たしているなら一切待機しない) */
		/* 条件を満たした場合、hvr_check_async_copy_event()内で
		 * hrdev_lockが確保される */
		wait_event(ctx->wait_q,
            		hvr_check_async_copy_event(hrdev));
		/* エラーが発生していたら、取りやめ。エラーリターンする */
		if (ctx->has_error != 0) {
/*P1021388 begin*/
			/* LBA重複の通常IO完了待ちはキャンセルする*/			
			list_for_each_entry_safe(async_io, async_io_next, &ctx->read_wait_queue, async_copy_list_ent) {
				hvr_dec_async_copy_activate_count(hrdev);
				/* async_io再利用キューにエンキューする */
				list_move_tail(&async_io->async_copy_list_ent, &ctx->recycle_queue);
			}
			list_for_each_entry_safe(async_io, async_io_next, &ctx->read_allow_queue, async_copy_list_ent) {
				hvr_dec_async_copy_activate_count(hrdev);
				/* async_io再利用キューにエンキューする */
				list_move_tail(&async_io->async_copy_list_ent, &ctx->recycle_queue);
			}
			/* blk_mq_run_hw_queues()で
			 * 保留していたユーザーIOをディスパッチするため
			 * IO範囲重複フラグを下げる */
			ctx->overlap_userio = 0;
/*P1021388 end*/
			spin_unlock_irq(&hrdev->hrdev_lock);
			/* 独自トレース採取 */
			trc_data.line_num = __LINE__;
			trc_data.rc = -EIO;
			trc_data.lba = ctx->error_lba;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_USERDATA_ASYNC_COPY,
				&trc_data, sizeof(trc_data));
/*P1021388 begin*/
			/* Syncがエラー終了したことにより、
			 * IO範囲の重複により発行を保留していたユーザーIOが
			 * 発行できるようになっている場合がある。 
			 * ハードウェアキューをキックすることでBlock層にユーザーIOの
			 * request発行をリトライさせる。 */
			 blk_mq_run_hw_queues(hrdev->queue, false);
/*P1021388 end*/
            		return -1;  /*エラー終了*/
        	}

		/* read完了済みのwrite待ちのデータがあればwriteを発行する */
		if (list_empty(&ctx->write_queue) == 0) {
			list_next = ctx->write_queue.next;
/*P1021388 begin*/
			async_io_write = list_entry(list_next, struct hvr_async_copy_io, async_copy_list_ent);
	        	if (async_io_write != NULL) {
				/* Write処理中キューに移動する P1021388*/
				list_move_tail(&async_io_write->async_copy_list_ent, &ctx->write_exec_queue); 
        			spin_unlock_irq(&hrdev->hrdev_lock);
        			hvr_issue_async_write_after_read(async_io_write);
        			continue;
			}
/*P1021388end*/
		}

/*P1021130 begin*/
/*P1021388 begin*/
		if (list_empty (&ctx->read_allow_queue) == 0) {
			/* 発行可能なreadがあれば、
			 * 発行中リストに移動してreadを発行する */
			list_next = ctx->read_allow_queue.next;
			async_io_read = list_entry(list_next, struct hvr_async_copy_io, async_copy_list_ent);
			list_move_tail(&async_io_read->async_copy_list_ent, &ctx->read_queue);
			spin_unlock_irq(&hrdev->hrdev_lock);
			hvr_issue_async_read(hvdev, async_io_read);
			continue;
		}
/*P1021388 end*/
		/* まだ新規にIO発行可能な場合はread_waint_queueに登録 */
		if (ctx->activate_count < base->cluster.hvr_max_async_copy_ios) {
			ctx->activate_count++;
			/* コピーするIO範囲を登録する */
			rc = hvr_queue_asyncio_lba_and_size(read_lba, write_lba, iosize, hrdev);
/*P1021372 begin*/
			if (rc != 0) {
				/* メモリの確保に失敗した場合はsync不可。*/
				ctx->has_error = 1;
				spin_unlock_irq(&hrdev->hrdev_lock);
				continue;
			}
/*P1021372 end*/
			spin_unlock_irq(&hrdev->hrdev_lock);
			break;
		}
/*P1021388 end*/
		spin_unlock_irq(&hrdev->hrdev_lock);
/*P1021130 end*/
	}

	return 0;
}

/*# ****************************************************************
非同期コピーIO発行の条件を満たしているか確認する関数
返り値
 条件を満たしている:true
 条件を満たしていない:false
ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し	
特記事項
 trueを返すときはhrdev_lockを保持したまま返す。
 falseを返すときはhrdev_lockを解放してから返す。
****************************************************************#*/
static bool hvr_check_inflight_async_copy_event(
	struct hvr_rpl_device *hrdev)
{
	struct hvr_async_copy_io_context *ctx;


	ctx = &hrdev->rinfo.async_copy_ctx;

	spin_lock_irq(&hrdev->hrdev_lock);
	if(!list_empty(&ctx->write_queue) ||       /* write待ちがある */
	   ctx->has_error != 0 ||		   /* IOエラーが発生している。P1021406*/
	   ctx->activate_count == 0 ||
	   !list_empty(&ctx->read_allow_queue)){   /* read発行待ちがある P1021388*/
		return true;
	}
	spin_unlock_irq(&hrdev->hrdev_lock);
	return false;
}

/*# ****************************************************************
inflightコピーIOの排出処理
返り値
 成功:0
 失敗:-1
ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し	
特記事項
 無し
****************************************************************#*/
void hvr_drain_inflight_copy_ios(struct hvr_vol_device *hvdev)
{
/*P1021406 delete*/
	struct list_head *list_next;	/**/
/*P1021406 delete*/
	struct hvr_async_copy_io_context *ctx;
	struct hvr_rpl_device *hrdev;
	struct hvr_base *base;
	struct hvr_async_copy_io *async_io;		/*P1021388*/
	struct hvr_async_copy_io *async_io_next;	/*P1021388*/
/*P1021406 delete*/


	hrdev = hvdev->hrdev;
	ctx = &hrdev->rinfo.async_copy_ctx;
	base = hvr_get_hvr_base();

	while (true) {
		async_io = NULL;					/*P1021388*/
		/* 条件を満たすまで待機(条件満たしているなら待機しない) */
		wait_event(ctx->wait_q,
			hvr_check_inflight_async_copy_event(hrdev));
/*P1021406 delete*/
		if (ctx->has_error != 0) {
/*P1021388 begin*/
/*P1021406 delete*/
			list_for_each_entry_safe(async_io, async_io_next, &ctx->read_wait_queue, async_copy_list_ent) {
				hvr_dec_async_copy_activate_count(hrdev);
				/* async_io再利用キューにエンキューする */
				list_move_tail(&async_io->async_copy_list_ent, &ctx->recycle_queue);
/*P1021406 delete*/
			}
			list_for_each_entry_safe(async_io, async_io_next, &ctx->read_allow_queue, async_copy_list_ent) {
				hvr_dec_async_copy_activate_count(hrdev);
				/* async_io再利用キューにエンキューする */
				list_move_tail(&async_io->async_copy_list_ent, &ctx->recycle_queue);
/*P1021406 delete*/
			}
			list_for_each_entry_safe(async_io, async_io_next, &ctx->write_queue, async_copy_list_ent) {
				hvr_dec_async_copy_activate_count(hrdev);
				/* async_io再利用キューにエンキューする */
				list_move_tail(&async_io->async_copy_list_ent, &ctx->recycle_queue);
/*P1021406 delete*/
			}
/*P1021406 delete*/
		} else {
			/* writeの残があるなら処理 */
			if (list_empty(&ctx->write_queue) == 0) {
				list_next = ctx->write_queue.next;
				async_io = list_entry(list_next, struct hvr_async_copy_io, async_copy_list_ent);
				/* Write処理中キューに移動する P1021388*/
				list_move_tail(&async_io->async_copy_list_ent, &ctx->write_exec_queue); 
				spin_unlock_irq(&hrdev->hrdev_lock);
       				hvr_issue_async_write_after_read(async_io);
				continue;
			}
			if (list_empty(&ctx->read_allow_queue) == 0) {
				/* 発行可能なreadがあれば、
				 * 発行中リストに移動してreadを発行する */
				list_next = ctx->read_allow_queue.next;
				async_io = list_entry(list_next, struct hvr_async_copy_io, async_copy_list_ent);
				list_move_tail(&async_io->async_copy_list_ent, &ctx->read_queue);
				spin_unlock_irq(&hrdev->hrdev_lock);
				hvr_issue_async_read(hvdev, async_io);
				continue;
			}
		}
		if (ctx->activate_count == 0) {
			spin_unlock_irq(&hrdev->hrdev_lock);
/*P1021406 begin*/
			/* free処理 */
			list_for_each_entry_safe(async_io, async_io_next, &ctx->recycle_queue, async_copy_list_ent) {
				list_del_init(&async_io->async_copy_list_ent);
				hvr_free_async_copy_io(async_io);
			}
/*P1021406 end*/
			break;
		}
		spin_unlock_irq(&hrdev->hrdev_lock);
/*P1021388 end*/
	}
	return;
}
