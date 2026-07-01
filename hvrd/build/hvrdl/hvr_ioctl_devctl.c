/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1010118 add file */

#include <linux/module.h>
#include <linux/stddef.h>
#include <linux/compiler.h>
#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/blkdev.h>
#include <linux/list.h>
#include <linux/blkdev.h>
#include <linux/spinlock.h>
#include <linux/interrupt.h>
#include <linux/vmalloc.h>
#include <linux/delay.h>

#include "hvr_base.h"
#include "hvr_macros.h"
#include "hvr_ioctl.h"
#include "hvr_replication_device.h"
#include "hvr_control_kern.h"
#include "hvr_transport.h"
#include "hvr_trace_data.h"
#include "hvr_trace.h"
#include "hvr_dsm.h"

/*# ****************************************************************************
リモートホストに接続する擬似デバイスを閉塞・閉塞解除する。
本関数はhvr_devctl_blockade_main()、hvr_devctl_unblockade_mainから呼び出される。

返り値
  0:		正常終了
  0以外:	異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 kargｰ>typeの指定に従い、閉塞・閉塞解除を要求する。
*******************************************************************************/
int hvr_devctl_blockade_remote(
	struct hvr_rpl_device	*hvrR_ptr,	/* i  : 閉塞・閉塞解除する擬似
						 *      デバイスのhvr_rpl_device
						 *      構造体アドレス
						 */
	struct hvr_devctl_blockade_arg *karg)	/* i  : ioctlの引数(カーネル空間) */
{
	int			retcode;	/*! 返り値                    */
	int			line_num;	/*! エラー発生行              */
	int 			i;		/*! ループ用カウンタ          */
	struct hvr_base		*base;
	struct hvr_connection	*conn;
	struct hvr_host		*host;
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;
	unsigned short			subtype;		/*P1021193*/
	int rc;
	

	retcode = 0;
	
	base = hvr_get_hvr_base();
	host = &base->self_host;
	
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		conn = host->connections[i];
		if ((conn != NULL) &&
		    (strncmp(conn->r_host->hostname, 
			     host->hostname,
			     HVR_MAX_HOSTNAME) != 0)) {
			break;
		}
	}
	
	if (karg->type == TYPE_BLOCKADE) {			/*P1021193*/
		subtype = HVR_PKT_STYPE_BLOCKADE;		/*P1021193*/
	} else {						/*P1021193*/
		subtype = HVR_PKT_STYPE_UNBLOCKADE;		/*P1021193*/
	}							/*P1021193*/
	ope_type = hvr_build_ope_type(
			HVR_PKT_TYP_CMD_DEVCTL, 
			subtype, 				/*P1021193*/
			HVR_PKT_SSTYPE_NONE, 
			HVR_PKT_TYPE_REQ);
	ope_mng = hvr_tcp_create_sendmng(
			conn, ope_type, karg, 
			sizeof(struct hvr_devctl_blockade_arg), 
			hvr_tcp_send_operation_wait_callback);
	if (IS_ERR(ope_mng)) {
		return RC_ENOMEM;
	}
	rc = hvr_tcp_send_operation_wait(ope_mng);

	switch (rc) {
	case 0:
		if (ope_mng->result == 0) {
			retcode = RC_SUCCESS;
		} else if (ope_mng->result == RC_UNBLK_SUCC_DIRTY_STALE) {	/*P1021193*/
			retcode = RC_UNBLK_SUCC_DIRTY_STALE;	/*P1021193*/
		} else {
			retcode = RC_EIO;
			line_num = __LINE__;
		}
		break;
	case -ENOMEM:
		retcode = RC_ENOMEM;
		line_num = __LINE__;
		break;
	case -ENODEV:
		retcode  = RC_ENOENT_RPL;
		line_num = __LINE__;
		break;
	default:
		retcode = RC_ERROR;
		line_num = __LINE__;
		break;
	}
	hvr_tcp_destroy_sendmng(ope_mng);
	
	if (retcode != RC_SUCCESS && 				/*P1021193*/
	    retcode != RC_UNBLK_SUCC_DIRTY_STALE) {		/*P1021193*/
		pr_err("remote blockade/unblockade error. %d\n", line_num);
	}
	
	/* 終了 */
	return (retcode);
}

/*P1021193 begin*/
/*# ****************************************************************************
unblockadeオペレーションでstale化してdirtyレコードを差分bmに変換する

返り値
  0:				正常終了
  RC_UNBLK_SUCC_DIRTY_STALE:	dirtyによりstale化して正常終了
  上記以外:			異常終了

ロック
 必須条件:	無し
 確保解放:	hrdev_lock, cluster_lock(read)
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

*******************************************************************************/
int hvr_devctl_unblk_conv_dirty_to_bitmap(
	struct hvr_rpl_device	*hrdev,		/* i  : 閉塞解除する擬似
						 *      デバイスのhvr_rpl_device
						 *      構造体アドレス
						 */
	int always_stale)			/* i  : 必ずstale化するか */	/*P1021400*/
{
	int				rc;
	int				succ_rc;
	unsigned long 			irq;
	unsigned long long		mng_lba;	/* 管理領域のLBA */
	char				*mng_buf;	/* 管理領域更新用IOバッファアドレス  */
	int				new_bits;
	struct hvr_base			*base;
	struct hvr_dsm_cluster		*dsm_cluster;
	struct hvr_vol_device		*hvdev;
	struct hvr_dirty_record_area	*darea;		/* dirty領域管理構造体 */
	struct hvr_diff_bitmap_info	*diff_info;	/* 差分bm領域管理構造体 */
	struct hvr_repli_stale_arg	stale_arg;
	struct hvr_dsm_rdev		*dsm_rdev;		/*P1021412*/
	struct hvr_t_devctl_unblk_conv_dirty_to_bitmap_err	trc_data1;


	memset(&trc_data1, 0, sizeof(trc_data1));
	trc_data1.hrdev = hrdev;

	succ_rc = 0;
	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];	/*P1021412*/

/*P1021400 begin*/
/*P1021412 begin*/
	/* 必ずSTALE化する場合、dirtyの有無に関わらずSTALE以外ならSTALE化 */
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		trc_data1.line_num = __LINE__;
		rc = RC_DSM_ERR;
		goto err;
	}
	if (always_stale != 0 &&
	    dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status != HVR_RPL_STATE_STALE) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
/*P1021412 end*/

		/* hvr_repli_stale_main関数を呼び出しstale化する */
		/* hvr_repli_stale_main関数の引数を準備 */
		memset(&stale_arg, 0, sizeof(stale_arg));
		stale_arg.type = TYPE_STALE;
		strncpy(stale_arg.repli_name, hrdev->devname, 
			sizeof(stale_arg.repli_name));
	
		mng_buf = (char *)kmalloc(
			sizeof(struct hvr_rplmng_state), GFP_KERNEL);
		if (mng_buf == NULL) {
			trc_data1.line_num = __LINE__;
			rc = RC_ENOMEM;
			goto err;
		}
		memset(mng_buf, 0, sizeof(struct hvr_rplmng_state));
	
		/* stale化 */
		rc = hvr_repli_stale_main(&stale_arg, hrdev, mng_buf);
		if (mng_buf != NULL) {
			kfree(mng_buf);
		}
		if (rc != RC_SUCCESS) {
			trc_data1.line_num = __LINE__;
			rc = RC_EIO;
			goto err;
		}
	} else {						/*P1021412*/
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);	/*P1021412*/
	}
/*P1021400 end*/

	spin_lock_irqsave(&hrdev->hrdev_lock, irq);

	/* ローカルのhvdevを取得する */
	hvdev = hvr_get_local_hvdev(hrdev);

	darea = &hrdev->rinfo.dirty_areas->next_dirty_iobuf;
	diff_info = hrdev->rinfo.diff_bm_info;

	trc_data1.drec_num = darea->record_num;

	/* 最新のdirtyレコード領域にdirtyレコードが存在する */
	if (darea->record_num > 0) {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

		/* 途中でエラーになったときに回復不能な状態にならないよう
		 * stale化、dirtyレコードの差分bm変換、dirtyレコードクリアの
		 * 順で処理する
		 * ・差分bm変換で失敗→stale化済みなのでdirtyが削除されず、
		 *   再閉塞解除後にsyncでdirtyを差分bmに変換して回復
		 * ・dirtyクリアで失敗→stale化、差分bm変換済みなので問題無し
		 */
/*P1021400 begin*/
/*P1021412 begin*/
		/* dirtyが有るときだけSTALE化するケースはSTALE以外ならここでSTALE化 */
		rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
		if (rc != 0) {
			trc_data1.line_num = __LINE__;
			rc = RC_DSM_ERR;
			goto err;
		}
		if (always_stale == 0 &&
		    dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status != HVR_RPL_STATE_STALE) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
/*P1021412 end*/

			/* hvr_repli_stale_main関数を呼び出しstale化する */
			/* hvr_repli_stale_main関数の引数を準備 */
			memset(&stale_arg, 0, sizeof(stale_arg));
			stale_arg.type = TYPE_STALE;
			strncpy(stale_arg.repli_name, hrdev->devname, 
				sizeof(stale_arg.repli_name));
	
			mng_buf = (char *)kmalloc(
				sizeof(struct hvr_rplmng_state), GFP_KERNEL);
			if (mng_buf == NULL) {
				trc_data1.line_num = __LINE__;
				rc = RC_ENOMEM;
				goto err;
			}
			memset(mng_buf, 0, sizeof(struct hvr_rplmng_state));
	
			/* stale化 */
			rc = hvr_repli_stale_main(&stale_arg, hrdev, mng_buf);
			if (mng_buf != NULL) {
				kfree(mng_buf);
			}
			if (rc != RC_SUCCESS) {
				trc_data1.line_num = __LINE__;
				rc = RC_EIO;
				goto err;
			}
		} else {						/*P1021412*/
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);	/*P1021412*/
		}
/*P1021400 end*/

		/* 有効レコードを差分ビットマップへ反映 */
		/*! 変換結果はdiff_info->diff_masterに格納される */
		new_bits = 0;
		spin_lock_irqsave(&hrdev->hrdev_lock, irq);
		hvr_convert_dirty_to_diff_bitmap(
			darea, diff_info, &new_bits);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

		/* 管理領域のLBAを取得する */
		/* cluster_lock(read) */
		rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
		if (rc != 0) {
			trc_data1.line_num = __LINE__;
			rc = RC_DSM_ERR;
			goto err;
		}
		mng_lba = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
			vdev_dsm[hvdev->dev_id].rplmng_lba;
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

		/* 差分ビットマップ領域を更新する */
		rc = hvr_ioctl_repli_bitmap_io(hrdev,
			hvdev,
			mng_lba + HVR_RPLMNG_BITMAP_OFFSET,
			diff_info->diff_master.diff_bitmap_area,
			DMA_TO_DEVICE,				/*P1021130*/
			0);					/*P1021130*/
		if (rc != 0) {
			trc_data1.line_num = __LINE__;
			rc = RC_EIO;
			goto err;
		}

		/* 更新が成功したのでディスク上を表すキャッシュに反映する */
		spin_lock_irqsave(&hrdev->hrdev_lock, irq);
		memcpy(&diff_info->diff_on_vol.diff_bitmap_area,
			&diff_info->diff_master.diff_bitmap_area,
			sizeof(struct hvr_diff_bitmap_area));

		/* 差分を記録(ON)しているビット数を設定する */
		hrdev->rinfo.diff_bm_info->pre_use_bit_count =
			hvr_get_pre_use_bit_count(hrdev,
			&(hrdev->rinfo.diff_bm_info->diff_master));

		/* 差分ビットを更新したのでdirty領域をクリアする */
		/* hrdevのdirty_mng・dirty領域を初期化 */
		hvr_init_dirty_area_and_mng(hrdev);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

		/* 管理領域のdirty領域をクリア */
		rc = hvr_clear_rplmng_area(hvdev,
			HVR_CLEAR_DIRTY,
			mng_lba);
		if (rc != 0) {
			trc_data1.line_num = __LINE__;
			rc = RC_EIO;
			goto err;
		}

		succ_rc = RC_UNBLK_SUCC_DIRTY_STALE;
	} else {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
	}

	return (succ_rc);
err:
	/* トレースを出力 */
	trc_data1.rc = rc;
	hvr_global_trc(HVR_TRC_MAIN, 
	    HVR_T_DEVCTL_UNBLK_CONV_DIRTY_TO_BITMAP_ERR,
	    &trc_data1, sizeof(trc_data1));

	return (rc);
}
/*P1021193 end*/

/*# ****************************************************************************
hrdevに指定された擬似デバイスを閉塞状態にする。
本関数はhvr_ioctl_devctl_blockade()から呼び出される。

返り値
  0:	正常終了
 -1:	異常終了

ロック
 必須条件:	無し
 確保解放:	hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること

*******************************************************************************/
int hvr_devctl_blockade_main(
	struct hvr_rpl_device *hvrR_ptr,	/* i  : 閉塞対象の擬似デバイスの
						 *      hvr_rpl_device構造体
						 */
	struct hvr_devctl_blockade_arg *karg,	/* i  : ioctlの引数(カーネル空間) *//*P1021411*/
	enum hvr_cluster_stat save_clst_stat)	/* i  : blockade実行時のクラスタ状態 *//*P1021411*/
{
	int			retcode;	/*! 返り値               */
	unsigned long int	irq;		/*! スピンロック用フラグ */	/*P1021193*/
	int			rc;		/*! 呼出先関数のリターンコード P1010676*/
	struct hvr_base		*base;		/*P1010676*/
	struct hvr_dsm_rdev	*dsm_rdev;	/*P1010676*/
/*P1010498 delete*/


	retcode = 0;
	rc = 0;							/*P1010676*/
	karg->rc = RC_SUCCESS;

	base = hvr_get_hvr_base();				/*P1010676*/
	dsm_rdev = &base->dsm_table->dsm_rdev[hvrR_ptr->id];	/*P1010676*/

/*P1010676 begin*/
	/* blockadeかどうか参照し、blockadeじゃない場合は更新する */
	/* 共有メモリのread,writeが発生するが、writeでロックする */
	/* rpl_dev_lock(write) */
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		/* エラー終了 */
		return (-1);
	}
	/* 既に閉塞状態であれば、何もせずに正常終了する */
	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade == HVR_RPL_BLOCKADE) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		return (RC_SUCCESS);
	}
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
	/* 指定された擬似デバイスを閉塞状態にする */
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].blockade = HVR_RPL_BLOCKADE;

	/* localを更新しているのでupdateする */
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		/* エラー終了 */
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		return (-1);
	}

	spin_lock_irqsave(&hvrR_ptr->hrdev_lock, irq);		/*P1021193*/
	hvrR_ptr->self_blockade = HVR_RPL_BLOCKADE; 		/*P1021193*/
	spin_unlock_irqrestore(&hvrR_ptr->hrdev_lock, irq);	/*P1021193*/

	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
/*P1010676 end */
//	/* hrdev_lock確保 */
//	spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), irq);
	
//	/* 既に閉塞状態であれば、何もせずに正常終了する */
//	if (hvrR_ptr->blockade == HVR_RPL_BLOCKADE) {
//		spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
//		return (RC_SUCCESS);
//	}
	
//	/* 指定された擬似デバイスを閉塞状態にする */
//	hvrR_ptr->blockade = HVR_RPL_BLOCKADE;
/*P1010498 delete*/
//	spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
	
/*P1010498 begin*/
	/* クラスタの状態がReadyの時はリモート側ホストへ
	 * 閉塞状態を反映する
	 * クラスタの状態がReady以外の時は1ホストで
	 * 運用しているため、リモート側ホストへの反映は
	 * 行わない
	 */						/*P1021411*/
	if (save_clst_stat == HVR_CLST_STAT_READY) {	/*P1021411*/
		/* リモート側ホストへ閉塞状態を反映する */
		retcode = hvr_devctl_blockade_remote(hvrR_ptr, karg);
		
		karg->rc = retcode;
		if (retcode != 0) {
			/* エラー終了 */
			return (-1);
		}
	}						/*P1021411*/
	/* 終了 */
	return (0);
/*P1010498 end*/
}
/*# ****************************************************************************
hvrR_ptrに指定された擬似デバイスの閉塞状態を解除する。
本関数はhvr_devctl_unblockade_main()から呼び出される。

返り値
  0:	正常終了
 -1:	異常終了

ロック
 必須条件:	無し
 確保解放:	hrdev_lock、rpl_dev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること

*******************************************************************************/
int hvr_devctl_unblockade_main(
	struct hvr_rpl_device *hvrR_ptr,	/* i  : 閉塞解除対象の擬似デバイスの
						 *      hvr_rpl_device構造体
						 */
	struct hvr_devctl_blockade_arg *karg,	/* i  : ioctlの引数(カーネル空間) *//*P1021411*/
	enum hvr_cluster_stat save_clst_stat)	/* i  : unblockade実行時のクラスタ状態 *//*P1021411*/
{
	unsigned long int	irq;		/*! スピンロック用フラグ */ /*P1020939*/
	int			rc;		/*! 呼出先関数のリターンコード P1010676*/
	int			dsm_host_id;			/*P1021193*/
	struct hvr_base		*base;		/*P1010676*/
	struct hvr_dsm_rdev	*dsm_rdev;	/*P1010676*/
/*P1010498 delete*/
	struct hvr_t_devctl_unblockade_main_err	trc_data1;	/*P1021193*/


	rc = 0;							/*P1010676*/
	memset(&trc_data1, 0, sizeof(trc_data1));		/*P1021193*/
	trc_data1.hrdev = hvrR_ptr;				/*P1021193*/

	base = hvr_get_hvr_base();				/*P1010676*/
	dsm_rdev = &base->dsm_table->dsm_rdev[hvrR_ptr->id];	/*P1010676*/

/*P1021193 begin*/
	/* rpl_dev_lock(read) */
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		trc_data1.line_num = __LINE__;
		karg->rc = RC_DSM_ERR;
		goto err2;
	}

	spin_lock_irqsave(&hvrR_ptr->hrdev_lock, irq);

	trc_data1.self_blkd = hvrR_ptr->self_blockade;
	trc_data1.dsm_blkd = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade;

	/* 閉塞状態かつon-Priかつsync状態かつ2vol構成であれば
	 * dirtyレコードを差分bmに変換し、stale化する
	 */
	/* 閉塞状態 */
	if ((hvrR_ptr->self_blockade == HVR_RPL_BLOCKADE) ||
	    (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade == HVR_RPL_BLOCKADE)) {

		/* dsm_host_idを取得 */
		dsm_host_id = hvr_get_dsm_host_by_hostname(
			base->self_host.hostname, hvrR_ptr->id);
		spin_unlock_irqrestore(&hvrR_ptr->hrdev_lock, irq);

		if (dsm_host_id == -1) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			trc_data1.line_num = __LINE__;
			karg->rc = RC_DSM_ERR;
			goto err2;
		}

		trc_data1.activity = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].
			rdev_each_host[dsm_host_id].activity;
		trc_data1.rpl_status = 
			dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status;
		trc_data1.rpl_count = 
			dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count;

		/* on-Priかつsync状態かつ2vol構成 */
		if ((dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].
			rdev_each_host[dsm_host_id].activity
				== HVR_RPL_ACT_ONLINE_PRIMARY) &&
		    (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status
			== HVR_RPL_STATE_SYNC)                 &&
		    (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count == 2)) {

			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);

			/* dirtyレコードを差分bmに変換し、stale化 */
			rc = hvr_devctl_unblk_conv_dirty_to_bitmap(hvrR_ptr, 0);	/*P1021400*/
			if (rc == RC_UNBLK_SUCC_DIRTY_STALE) {
				karg->rc = rc;
			} else if (rc != 0) {
				trc_data1.line_num = __LINE__;
				karg->rc = rc;
				goto err2;
			}
		} else {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		}
	} else {
		spin_unlock_irqrestore(&hvrR_ptr->hrdev_lock, irq);
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
	}

	/* クラスタの状態がReadyの時はリモート側ホストへ
	 * 閉塞状態解除を反映する
	 * クラスタの状態がReady以外の時は1ホストで
	 * 運用しているため、リモート側ホストへの反映は
	 * 行わない
	 */						/*P1021411*/
	if (save_clst_stat == HVR_CLST_STAT_READY) {	/*P1021411*/
		/* リモートホストに処理要求 */
		rc = hvr_devctl_blockade_remote(hvrR_ptr, karg);
		if (rc == RC_UNBLK_SUCC_DIRTY_STALE) {
			karg->rc = rc;
		} else if (rc != 0) {
			trc_data1.line_num = __LINE__;
			karg->rc = rc;
			goto err2;
		}
	}						/*P1021411*/

	/* rpl_dev_lock(write) */
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		trc_data1.line_num = __LINE__;
		karg->rc = RC_DSM_ERR;
		goto err2;
	}
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));

	/* DSMの閉塞状態がblockadeであればunblockadeに変更・更新 */
	if (dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].blockade ==
		HVR_RPL_BLOCKADE) {
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].blockade =
			HVR_RPL_UNBLOCKADE;

		/* localを更新しているのでupdateする */
		dsm_rdev->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
			trc_data1.line_num = __LINE__;
			karg->rc = RC_DSM_ERR;
			goto err2;
		}
	}

	spin_lock_irqsave(&hvrR_ptr->hrdev_lock, irq);	/*P1020939*/
	hvrR_ptr->self_blockade = HVR_RPL_UNBLOCKADE;	/*P1020939*/
	spin_unlock_irqrestore(&hvrR_ptr->hrdev_lock, irq);	/*P1020939*/

	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

	return (0);
err2:
	/* トレースを出力 */
	trc_data1.rc = karg->rc;
	hvr_global_trc(HVR_TRC_MAIN, 
	    HVR_T_DEVCTL_UNBLOCKADE_MAIN_ERR,
	    &trc_data1, sizeof(trc_data1));

	return (-1);
/*P1021193 end*/
}

/*# ****************************************************************************
HVR_CTL_IOCTL_CMD_DEVCTL_BLOCKADEコマンドの処理入口。
ユーザから渡された構造体(arg)を読み取り、typeを判別後、
blockadeまたはunblockade処理を行う

返り値
 0:     	正常終了
 -EFAULT: 	ユーザバッファにアクセスできない

ロック
 必須条件:	無し
 確保解放:	hvr_dev_reg.reg_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 hvr_drvctl_ioctl関数から呼び出されるレプリケーション用ioctlコマンド。
 ioctlの実行結果は、arg->rcにより判定すること

*******************************************************************************/
int hvr_ioctl_devctl_blockade(
	void __user *arg) 			/* i  : ioctlの引数(ユーザ空間) */
{
	int 				rc;	/* 返り値 */
	struct hvr_rpl_device		*hrdev;	/* 閉塞・閉塞解除する擬似デバイス */
	struct hvr_devctl_blockade_arg	inarg;	/* 引数コピー用 */
	unsigned long int	irq;		/*! スピンロック用フラグ */

	struct hvr_base			*base;
	
	struct hvr_t_ioctl_devctl_blockade_enter	trc_data1;
	struct hvr_t_ioctl_devctl_blockade_ret		trc_data2;
	struct hvr_t_ioctl_devctl_cpy_err		trc_data3;
	struct hvr_t_ioctl_devctl_type_err		trc_data4;
	struct hvr_t_ioctl_devctl_cluster_stat_err	trc_data5;
	struct hvr_t_ioctl_devctl_novdev_err		trc_data6;
	struct hvr_t_ioctl_devctl_blockade_main_err	trc_data7;
	struct hvr_t_ioctl_devctl_unblockade_main_err	trc_data8;
	struct hvr_dsm_cluster	*dsm_cluster;
	enum hvr_cluster_stat	save_clst_stat;		/*P1021411*/
	
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	
	/* トレース保存 */
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_IOCTL_DEVCTL_BLOCKADE_ENTER,
		&trc_data1, sizeof(trc_data1));
	
	/* ユーザ空間内の引数をカーネル空間にコピーする */
	rc = copy_from_user(&inarg, arg, sizeof(inarg)); 
	if (rc != 0) {
		/* トレース保存 */
		memset((void *)&trc_data3, 0, sizeof(trc_data3));
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -EFAULT;
		trc_data3.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_IOCTL_DEVCTL_CPY_ERR,
			&trc_data3, sizeof(trc_data3));
		return (-EFAULT);
	}
	
	/* 引数チェック */
	switch (inarg.type) {
	case TYPE_BLOCKADE:
	case TYPE_UNBLOCKADE:
		inarg.rc = RC_SUCCESS;
		break;
		
	default:
		inarg.rc = RC_INVALID_TYPE;
		/* トレース保存 */
		memset((void *)&trc_data4, 0, sizeof(trc_data4));
		trc_data4.line_num = __LINE__;
		trc_data4.rc = RC_INVALID_TYPE;
		trc_data4.type = inarg.type;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_IOCTL_DEVCTL_TYPE_ERR,
			&trc_data4, sizeof(trc_data4));
		
		/* リターン情報の設定 */
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	
	/* cluster_lock(read) */
	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
/*P1020936 begin*/
		inarg.rc = RC_DSM_ERR;
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
/*P1020936 end*/
	}
	
/*P1021411 begin*/
	/* クラスタの状態を退避
	 * hvr_devctl_blockade_main、hvr_devctl_unblockade_mainで
	 * リモートへの通信要否判定で使用する。
	 */
	save_clst_stat = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
	
	/* クラスタの状態がReady、Ready(S)か */
	if ((dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat != 
		HVR_CLST_STAT_READY) &&
	    (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat != 
	    	HVR_CLST_STAT_READY_S)) {
/*P1021411 end*/
		/* 状態不正 */
		inarg.rc = RC_CLST_STATUS;		/*P1021440*/
		
		memset((void *)&trc_data5, 0, sizeof(trc_data5));
		trc_data5.clst_stat = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
		
		trc_data5.line_num = __LINE__;
		trc_data5.rc = RC_CLST_STATUS;		/*P1021440*/
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_IOCTL_DEVCTL_CLUSTER_STAT_ERR,
			&trc_data5, sizeof(trc_data5));
		
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
	
	/* 指定された擬似デバイス名からhrdev構造体を取得する */
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	hrdev = hvr_get_rdev_by_rpl_devname(inarg.rpl_name);
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
	
	if (hrdev == NULL) {
		/* hrdev構造体が見つからない */
		inarg.rc = RC_ENOENT_RPL;
		
		memset((void *)&trc_data6, 0, sizeof(trc_data6));
		trc_data6.line_num = __LINE__;
		trc_data6.rc = RC_ENOENT_RPL;
		strncpy(trc_data6.hrdev_repli_name, 
			inarg.rpl_name, HVR_MAX_REPLI_DEVICENAME);
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_IOCTL_DEVCTL_NOVDEV_ERR,
			&trc_data6, sizeof(trc_data6));
		
		/* リターン情報の設定 */
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	
	rc = 0;
	switch (inarg.type) {
	case TYPE_BLOCKADE:
		/* 擬似デバイスをblockade状態にする */
		rc = hvr_devctl_blockade_main(hrdev, &inarg,		/*P1021411*/
					      save_clst_stat);		/*P1021411*/
		
		if (rc != 0) {
			memset((void *)&trc_data7, 0, sizeof(trc_data7));
			trc_data7.line_num = __LINE__;
			trc_data7.rc = inarg.rc;
			trc_data7.main_rc = rc;
			trc_data7.arg_type = inarg.type;
			trc_data7.clst_stat = save_clst_stat;		/*P1021411*/
			strncpy(trc_data7.hrdev_repli_name, 
				inarg.rpl_name, HVR_MAX_REPLI_DEVICENAME);
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_DEVCTL_BLOCKADE_MAIN_ERR,
				&trc_data7, sizeof(trc_data7));
			
			/* リターン情報の設定 */
			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
		break;
		
	case TYPE_UNBLOCKADE:
		/* 擬似デバイスをunblockade状態にする */
		rc = hvr_devctl_unblockade_main(hrdev, &inarg,		/*P1021411*/
						save_clst_stat);	/*P1021411*/
		
		if (rc != 0) {
			memset((void *)&trc_data8, 0, sizeof(trc_data8));
			trc_data8.line_num = __LINE__;
			trc_data8.rc = inarg.rc;
			trc_data8.main_rc = rc;
			trc_data8.arg_type = inarg.type;
			trc_data8.clst_stat = save_clst_stat;		/*P1021411*/
			strncpy(trc_data8.hrdev_repli_name, 
				inarg.rpl_name, HVR_MAX_REPLI_DEVICENAME);
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_DEVCTL_UNBLOCKADE_MAIN_ERR,
				&trc_data8, sizeof(trc_data8));
			
			/* リターン情報の設定 */
			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
		break;
		
	default:
		break;
	}
	
	/* リターン情報の設定 */
	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
		/* トレース保存 */
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -EFAULT;
		trc_data3.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_IOCTL_DEVCTL_CPY_ERR,
			&trc_data3, sizeof(trc_data3));
		return (-EFAULT);
	}
	
	/* トレース保存 */
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	trc_data2.line_num = __LINE__;
	trc_data2.type = inarg.type;
	trc_data2.arg_rc = inarg.rc;
	trc_data2.rc = rc;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_IOCTL_DEVCTL_BLOCKADE_RET,
		&trc_data2, sizeof(trc_data2));
	
	return (0);
}
