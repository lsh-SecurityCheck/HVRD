/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

//#include "hvr_rhel_version.h"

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
#include <linux/pci.h>			/*P1010438*/
#include <linux/sched.h>		/*P1020885*/
#include <linux/sched/signal.h>	/*P1020885*/
#include <linux/bitops.h>					/*P1021168*/

#include "libhvrdl.h"

#include "hvr_ioctl.h" /*P1021136*/
#include "hvr_base.h"
#include "hvr_macros.h"
#include "hvr_replication_device.h"
#include "hvr_control_kern.h"
#include "hvr_transport.h"
#include "hvr_trace_data.h"		/*P1010118*/
#include "hvr_trace.h"
#include "hvr_timer.h"
#include "hvr_reonline.h"					/*P1021203*/

#include "hvr_iodone.h"
#include "hvr_dsm.h"

/*P1020885 begin*/
#define HVR_CONFIG_WAIT_INTERVAL	1000	/* config実行中をポーリングする間隔：1000ms = 1秒 */
#define HVR_CONFIG_MAX_WAIT_COUNT	120		/* config実行中をポーリングする最大回数：120回 */
/*P1020885 end*/

/*P1020785 begin*/
/*P1020945 delete*/
/*# ****************************************************************************
相手ホストが切り離された場合のために、				*P1020946*
hrdev構造体内に持つメモリ上の管理領域のキャッシュ情報を		*P1020946*
事前に保存領域に退避する。					*P1020946*

返り値
 無し
 
ロック
 必須条件:	無し
 確保解放:	hvdev_lock, 
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
void hvr_save_rplmng_from_hrdev(
	struct	hvr_rplmng	*save_rpl_mng,	/* 保存先のrplmngのポインタ *//*P1020946*/
	struct	hvr_rpl_device	*hrdev_ptr)	/* 保存対象のhrdev構造体のポインタ *//*P1020946*/
{
	int i;
	unsigned long irq;

	/* メモリ上の管理領域の情報を保存する */
	if (hrdev_ptr != NULL) {
		for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
			if (hrdev_ptr->hvdevs[i] != NULL) {
				spin_lock_irqsave(&hrdev_ptr->hvdevs[i]->hvdev_lock, irq);	/*P1020912*/
				if (hrdev_ptr->hvdevs[i]->rplmng != NULL) {
					memcpy(save_rpl_mng,
						hrdev_ptr->hvdevs[i]->rplmng, 
						sizeof(struct hvr_rplmng));
				}
				spin_unlock_irqrestore(&hrdev_ptr->hvdevs[i]->hvdev_lock, irq);	/*P1020912*/
			}
			save_rpl_mng++;
		}
	}
	
	return;
}
/*# ****************************************************************************
相手ホストが切り離されていた場合に、				*P1020946*
dsmのロールバック面をローカル面にコピーして元の状態に戻す。	*P1020946*

返り値
 無し
 
ロック
 必須条件:	無し
 確保解放:	dsm_lock, 
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 この関数を使うときは通信が切れて失敗していることが前提なので、
 writeロックは取らずにdsmのspinlockだけを取ってlocal面を戻す
*******************************************************************************/
void hvr_recover_dsm_rollback_to_local(
	struct hvr_save_block	*save_block)	/* 保存対象を格納した構造体 */
{

	unsigned long 			irq;
	unsigned long 			irq_dsm;			/*P1020923*/
	struct hvr_base			*base;
	struct hvr_dsm_cluster		*dsm_cluster;
	struct hvr_dsm_rdev		*dsm_rdev;

	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
	if (save_block->dsm_type == HVR_DSM_AREA_TYPE_CLUSTER) {
		dsm_cluster = &base->dsm_table->dsm_cluster;
		
		spin_lock_irqsave(&dsm_cluster->cluster_lock.dsm_lock, irq_dsm); 	/*P1020923*/
		memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL],
			&dsm_cluster->cluster[HVR_DSM_MEM_ROLLBACK],
			sizeof(struct hvr_dsm_cluster_entry));
		spin_unlock_irqrestore(&dsm_cluster->cluster_lock.dsm_lock, irq_dsm); /*P1020923*/
	} else if (save_block->dsm_type == HVR_DSM_AREA_TYPE_RDEV) {
		dsm_rdev = &base->dsm_table->dsm_rdev[save_block->rdev_id];
		
		spin_lock_irqsave(&dsm_rdev->rpl_dev_lock.dsm_lock, irq_dsm); 	/*P1020923*/
		memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL],
			&dsm_rdev->rdev[HVR_DSM_MEM_ROLLBACK],
			sizeof(struct hvr_dsm_rdev_entry));
		spin_unlock_irqrestore(&dsm_rdev->rpl_dev_lock.dsm_lock, irq_dsm);  /*P1020923*/
	}
	spin_unlock_irqrestore(&base->base_lock, irq);
	
	return;

}
/*# ****************************************************************************
相手ホストが切り離されていた場合に、		*P1020946*
保存領域に退避していたhvdev構造体内に持つ	*P1020946*
メモリ上の管理領域のキャッシュ情報に戻す。	*P1020946*

返り値
 無し
 
ロック
 必須条件:	無し
 確保解放:	hvdev_lock, 
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
void hvr_recover_rplmng_to_hvdev(
	struct	hvr_rplmng	*save_rpl_mng,	/* 回復時に使用する保存済みrplmngのポインタ *//*P1020946*/
	struct	hvr_vol_device	*hvdev_ptr)	/* 戻す対象のhvdev構造体のポインタ *//*P1020946*/
{
	unsigned long irq;
	
	/* 事前に保存しておいた
	 * hvdev構造体内に持つメモリ上の管理領域のキャッシュ情報に戻す *//*P1020946*/
	if (hvdev_ptr != NULL) {
		spin_lock_irqsave(&hvdev_ptr->hvdev_lock, irq);		/*P1020912*/
		if (hvdev_ptr->rplmng != NULL) {
			memcpy(hvdev_ptr->rplmng, 
				save_rpl_mng,
				sizeof(struct hvr_rplmng));
		}
		spin_unlock_irqrestore(&hvdev_ptr->hvdev_lock, irq);	/*P1020912*/
	}
	return;
}
/*# ****************************************************************************
相手ホストが切り離されていた場合に、			*P1020946*
事前に保存領域に退避していたhrdev構造体内に持つ		*P1020946*
メモリ上の管理領域のキャッシュ情報に戻す。		*P1020946*

返り値
 無し
 
ロック
 必須条件:	無し
 確保解放:	hvdev_lock, 
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
void hvr_recover_rplmng_to_hrdev(
	struct	hvr_rplmng	*save_rpl_mng,	/* 回復時に使用する保存済みrplmngのポインタ *//*P1020946*/
	struct	hvr_rpl_device	*hrdev_ptr)	/* 戻す対象のhrdev構造体のポインタ *//*P1020946*/
{
	int i;
	unsigned long irq;

	/* 事前に保存しておいた
	 * hrdev構造体内に持つメモリ上の管理領域のキャッシュ情報に戻す *//*P1020946*/
	if (hrdev_ptr != NULL) {
		for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
			if (hrdev_ptr->hvdevs[i] != NULL) {
				spin_lock_irqsave(&hrdev_ptr->hvdevs[i]->hvdev_lock, irq);	/*P1020912*/
				if (hrdev_ptr->hvdevs[i]->rplmng != NULL) {
					memcpy(hrdev_ptr->hvdevs[i]->rplmng, 
						save_rpl_mng,
						sizeof(struct hvr_rplmng));
				}
				spin_unlock_irqrestore(&hrdev_ptr->hvdevs[i]->hvdev_lock, irq);	/*P1020912*/
			}
			save_rpl_mng++;
		}
	}
	return;
}

/*# ****************************************************************************
相手ホストが切り離された場合のために、
hvr_dsm_rdevのグローバル面を
hrdev構造体内に持つhvr_dsm_rdevのグローバル面のバックアップ領域へ保存する。*P1020946*

返り値
 0:		正常終了
 -ENOMEM:	メモリ確保失敗
 
ロック
 必須条件:	rpl_dev_lock(read)
 確保解放:	hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
int hvr_save_dsm_rdev_to_hrdev(
	struct hvr_rpl_device	*hrdev,
	struct hvr_dsm_rdev	*dsm_rdev)
{
	unsigned long		irq;
	struct hvr_dsm_rdev_entry *old_dsm_rdev_entry;


	/* old_dsm_rdev_entry用のメモリをヒープから確保 */
	old_dsm_rdev_entry = (struct hvr_dsm_rdev_entry *)kmalloc(
		sizeof(struct hvr_dsm_rdev_entry), GFP_KERNEL);
	if (old_dsm_rdev_entry == NULL) {
		return -ENOMEM;
	}

	/* dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL]のメモリ情報を
	 * 確保したメモリへコピーする */
	memcpy(old_dsm_rdev_entry, &dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL],
		sizeof(struct hvr_dsm_rdev_entry));

	/* hrdev->old_dsm_rdev_entryへポインタを設定 */
	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	if (hrdev->old_dsm_rdev_entry != NULL) {
		kfree(hrdev->old_dsm_rdev_entry);
	}
	hrdev->old_dsm_rdev_entry = old_dsm_rdev_entry;
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

	return 0;
}

/*# ****************************************************************************
相手ホストが切り離されていた場合に、事前に保存しておいたEBSの管理領域の情報に戻す。*P1020946*

返り値
 0: 成功
 -errno: 失敗
 -EFAULT:ロック確保失敗
 
ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
int hvr_recover_vol_rplmng(
	struct	hvr_vol_device	*hvdev,		/* 戻す対象のEBSが属しているhvdev */
	struct	hvr_rplmng	*save_rpl_mng)	/* 保存しているrplmngのポインタ */
{
	int rc;
	unsigned long long	rplmng_lba;
	struct hvr_base		*base;		/*P1020901*/
	struct hvr_dsm_cluster	*dsm_cluster;	/*P1020901*/
	
/*P1020901 begin*/
	/* cluster_lock(read) */
	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		return (-EFAULT);
	}
	rplmng_lba
		= dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev->dev_id].rplmng_lba;
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
/*P1020901 end*/

	rc = hvr_ioctl_rpl_mng_io(hvdev,
		rplmng_lba + HVR_RPLMNG_TBL_OFFSET, (char *)save_rpl_mng,
		sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM,
		DMA_TO_DEVICE, 0);
	
	return rc;
}
/*P1020785 end*/
/*P1010438 begin*/
/*# ****************************************************************************
エイリアスから、仮想共有メモリに登録済みのvdev_idを取得する

返り値
vdev_id、または-1

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
int hvr_get_vdev_id_by_alias(const char *alias)
{
	int i;
	int rc;
	struct hvr_base		*base;
	struct hvr_dsm_cluster	*dsm_cluster;
	int	vdev_id;

	/* cluster_lock(read) */
	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		return -1;
	}

	for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
		if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_ids[i] ==
			HVR_DEV_ID_IN_USE) {
			
			rc = strncmp(dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
					vdev_dsm[i].alias,
				     alias,
				     HVR_MAX_ALIASNAME);
			if (rc == 0) {
				vdev_id = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
					vdev_dsm[i].vdev_id;
				hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
				return vdev_id;
			}
		}
	}
	
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
	return -1;
}
/*P1010438 end*/

/*P1010126 begin*/
/*# ****************************************************************************
エイリアスの種別がパーティションの場合、パーティションに対応する
管理領域のLBAを返す。

返り値
 LBA:      パーティションに対応する管理領域の先頭LBA

ロック
 必須条件:      hvdevのhvdev_lock
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し

*******************************************************************************/
unsigned long long hvr_get_rplmng_start_sector_for_partition(
	struct hvr_vol_device *hvdev,   /* i : 管理領域を確認するvolの
					 *     hvr_vol_device構造体
					 */
	unsigned long long mng_lba)	/* i : 管理領域パーティションの先頭 */
{
	unsigned long long	mng_lba_part;	/* 管理領域のLBA */

	/* 管理領域を作成したパーティションの先頭LBA +
	 * パーティション番号 * 2MB / ブロックサイズ
	 */
	mng_lba_part = mng_lba + 
			(hvdev->partition * (1024 * 1024 * 2) / HVR_BLKSIZE);
	return (mng_lba_part);
}
/*P1010126 end*/

/*P1010557 begin*/
/*# ****************************************************************************
 -lで指定されたホストとボリューム(host:vol)について、
 指定ホスト上に指定ボリュームがあるか(組み合わせが妥当か)を確認する


返り値
 0:  	   正常(指定されたボリュームとホストの組み合わせは適切である)
 -EINVAL:  異常(指定されたボリュームは指定されたホスト上にない。不適切である)

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
  本関数の判定は2ホスト構成の場合には動作するが、4ホスト構成では正しく判定できない。
*******************************************************************************/
int hvr_check_host_and_volume(
	struct hvr_host *host,
	struct hvr_vol_device *hvdev)
{
	int rc;
	struct hvr_base *base;


	base = hvr_get_hvr_base();
	rc = 0;
	if (hvdev->type == HVR_VOL_TYPE_LOCAL) {
		if (host != &base->self_host) {
			/*  ボリュームはコマンドを実行したホストに存在するが、
			    指定ホストがコマンドを実行したホストと異なる */
			rc = -EINVAL;
		}
	} else {
		if (host == &base->self_host) {
			/*  ボリュームはコマンドを実行したホストに存在しないが、
			    指定ホストはコマンドを実行したホストである */
			rc = -EINVAL;
		}
	}
	return rc;
}
/*P1010557 end*/


/*P1021245 begin*/
/*# ****************************************************************************
 指定されたhrdevを指定されたhndevの未登録エントリに設定する


返り値
 配列位置:	返り値の配列位置の未登録エントリに設定できた
 -EEXIST:	指定されたhrdevがすでに設定済。設定せず

ロック
 必須条件:      無し
 確保解放:      hndev_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

*******************************************************************************/
int hvr_set_hrdev_to_hndev(
	struct hvr_rpl_device	*hrdev,
	struct hvr_nvme_device	*hndev)
{
	int i;
	unsigned long irq;


	spin_lock_irqsave(&hndev->hndev_lock, irq);
	/* 既に登録されていたら設定しない */
	for  (i = 0; i < HVR_MAX_PART_PER_DEV; i++) {
		if (hndev->hrdevs[i] == hrdev) {
			spin_unlock_irqrestore(&hndev->hndev_lock, irq);
			
			return -EEXIST;
		}
	}

	for  (i = 0; i < HVR_MAX_PART_PER_DEV; i++) {
		if (hndev->hrdevs[i] == NULL) {
			hndev->hrdevs[i] = hrdev;
			spin_unlock_irqrestore(&hndev->hndev_lock, irq);
			
			return i;
		}
	}
	spin_unlock_irqrestore(&hndev->hndev_lock, irq);

	/* 未使用エントリが見つからなければ内部エラーでパニック */
	panic("KALVxxxx-E Internal Error. errinfo=%s,%d",
		"hvr_set_hrdev_to_hndev", __LINE__);
}


/*# ****************************************************************************
 指定されたhndevから指定されたhrdevのエントリを削除する


返り値
 配列位置:	返り値の配列位置のエントリを削除できた
 -ENOENT:	指定されたhrdevが設定されていなかった

ロック
 必須条件:      無し
 確保解放:      hndev_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

*******************************************************************************/
int hvr_unset_hrdev_from_hndev(
	struct hvr_rpl_device	*hrdev,
	struct hvr_nvme_device	*hndev)
{
	int i;
	unsigned long irq;


	spin_lock_irqsave(&hndev->hndev_lock, irq);
	for  (i = 0; i < HVR_MAX_PART_PER_DEV; i++) {
		if (hndev->hrdevs[i] == hrdev) {
			hndev->hrdevs[i] = NULL;
			spin_unlock_irqrestore(&hndev->hndev_lock, irq);
			
			return i;
		}
	}
	spin_unlock_irqrestore(&hndev->hndev_lock, irq);

	return -ENOENT;
}
/*P1021245 end*/


/*# ****************************************************************************
hvdevに指定されたボリュームにレプリケーション用管理領域を作成する。
本関数はhvr_ioctl_repli_enable()から呼び出される。

返り値
 0:     正常終了
 -1:    異常終了

ロック
 必須条件:      無し
 確保解放:      hvdev(実ボリューム)のhvdev_lock, base_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること

*******************************************************************************/
int hvr_repli_enable_main(
	struct hvr_vol_device *hvdev,		/* i  : enable対象のボリュームの
						 *      hvr_vol_device構造体
						 */
	struct hvr_repli_enable_arg *karg,	/* i  : ioctlの引数(カーネル空間)
						 */
	int flags,				/* i  : enable可否の判定条件を
						 *      スキップするかどうかを
						 *      示すフラグ
						 */
	int from_delete)			/* i  : delete要求からの
						 *      呼び出しフラグ。
						 *	0: enableからの呼び出し。
						 *	1: deleteからの呼び出し。
						 *	2: delete-nからの呼び出し。*/
{
	int			i;		/* カウンタ */
	struct hvr_rplmng	*mng_ptr;	/* 管理領域操作用 */
	int			rc;		/* 返り値 */
	unsigned long long	mng_head_lba;	/* 管理領域のLBA */
	char			*iobuf;		/* 管理領域IO用バッファ */
	unsigned int		iobuf_size;	/* 管理領域IO用バッファのサイズ */
	char			*mngbuf;	/* 管理領域用バッファ */
	unsigned int		mngbuf_size;	/* 管理領域用バッファのサイズ */
	int			re_enable;	/* 再有効化するか否か*/
	struct block_device	*part;		/* パーティションのblock_device*/
	unsigned long long	hvdev_real_sectors;/* 有効化対象LUのサイズ */
	unsigned long 		hvdevlock_flag;	/* hvdev_lock用フラグ */
	unsigned long long	mng_lba;	/* 管理領域のLBA */		/*P1010126*/
	struct hvr_rplmng	*mngptr;	/* 読み出した管理領域 */	/*P1010126*/
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_base		*base;
	int	device_or_partition;
	short	part_no_tbl[HVR_MAX_PART_PER_DEV];
	int	part_index;
	int	enabled;
	int	j;			/* カウンタ */
	struct timespec64	now_tv;	/*! レプリケーション管理領域更新時刻 *//*P1010504*/
	int	seqno_1,seqno_2;	/*! 管理領域をA/B両面更新するため両方を保持する *//*P1010530*/
	int	pre_seqno;		/*! 管理領域更新前のシーケンス番号 */		  /*P1010530*/
	struct hvr_rplmng	*mrmngA_ptr;	/*! 管理領域更新用バッファA面のアドレス *//*P1010530*/
	struct hvr_rplmng	*mrmngB_ptr;	/*! 管理領域更新用バッファB面のアドレス *//*P1010530*/
	struct hvr_t_ioctl_repli_nomem		trc_data1;
	struct hvr_t_ioctl_repli_repl 		trc_data2;
	struct hvr_t_ioctl_repli_capa 		trc_data3;
	struct hvr_t_ioctl_repli_part_noext	trc_data4;
	struct hvr_t_ioctl_repli_ioerr 		trc_data5;
	struct hvr_t_ioctl_repli_err 		trc_data6;


	rc = 0;
	re_enable = 0;
	enabled = 0;
	part_index = 0;
	device_or_partition = 0;
	ktime_get_real_ts64(&now_tv);				/*P1010504*/
	for (i = 0; i < HVR_MAX_PART_PER_DEV; i++) {
		part_no_tbl[i] = 0;
	}
	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;


	/* 管理領域IO用バッファの確保 */
	iobuf_size = (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);
	iobuf = (char *)kmalloc(iobuf_size, GFP_KERNEL);
	if (iobuf == NULL) {
		karg->rc = RC_ENOMEM;
		
		/* トレース保存 */
		trc_data1.hvdev = hvdev;
		trc_data1.line_num = __LINE__;
		trc_data1.rc = RC_ENOMEM;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NOMEM,
			&trc_data1, sizeof(trc_data1));
			
		return (0);
	}
	memset(iobuf, 0, iobuf_size);
	
	/* 管理領域用バッファの確保 */
	mngbuf_size = sizeof(struct hvr_rplmng);
	mngbuf = (char *)kmalloc(mngbuf_size, GFP_KERNEL);
	if (mngbuf == NULL) {
		karg->rc = RC_ENOMEM;
		kfree(iobuf);

		/* トレース保存 */
		trc_data1.hvdev = hvdev;
		trc_data1.line_num = __LINE__;
		trc_data1.rc = RC_ENOMEM;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NOMEM,
			&trc_data1, sizeof(trc_data1));

		return (0);
	}
	memset(mngbuf, 0, mngbuf_size);

	/* ph1: 管理領域用クリア用バッファの確保 */

	/* hvdev_lock確保 */
	spin_lock_irqsave(&(hvdev->hvdev_lock), hvdevlock_flag);

	/* ph1: hvdevが制御グループに属しているかチェック */
	
	/* hvdevがレプリケーションに組み込まれているかチェック */
	if (hvdev->hrdev != NULL) {
		/* レプリケーションに組み込まれている */
		karg->rc = RC_ED_REPLI;

		/* トレース保存 */
		trc_data2.hvdev = hvdev;
		trc_data2.line_num = __LINE__;
		trc_data2.rc = RC_ED_REPLI;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_REPL,
			&trc_data2, sizeof(trc_data2));

		goto out;
	}
	
	/* ボリューム(EBS)の有効化状態をもとに処理を決定する */
	/* 管理領域を読み込んで判断するため、ここでは行わない */

	part = NULL;
	if  (from_delete == HVR_FROM_NO_DELETE) {
		/* hvdevのサイズを保存する */
		hvdev_real_sectors = bdev_nr_sectors(hvdev->bdev);
	
		/* ボリュームのサイズが20MB未満かチェック */		/*P1010126*/
		if (hvdev_real_sectors 
			< ((1024 * 1024 * 20) / HVR_BLKSIZE)) {		/*P1010126*/
			karg->rc = RC_ED_SIZE;

			/* トレース保存 */
			trc_data3.hvdev = hvdev;
			trc_data3.line_num = __LINE__;
			trc_data3.rc = RC_ED_SIZE;
			trc_data3.real_sectors = hvdev_real_sectors;
			trc_data3.partsize = 0;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CAPA,
				&trc_data3, sizeof(trc_data3));

			goto out;
		}
		
		/* ボリュームのサイズが32EB超かチェック */
		if (hvdev_real_sectors >
		    HVR_REPLI_MAX_ENABLE_SIZE) {
			karg->rc = RC_ED_LGSIZE;
			
			/* トレース保存 */
			trc_data3.hvdev = hvdev;
			trc_data3.line_num = __LINE__;
			trc_data3.rc = RC_ED_LGSIZE;
			trc_data3.real_sectors = hvdev_real_sectors;
			trc_data3.partsize = 0;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CAPA,
				&trc_data3, sizeof(trc_data3));

			goto out;
		}

		/* パーティションが存在するか判定する */
		part = hvr_search_lowest_sector_parttion_from_bdev(
			hvdev->bdev);

		if (part == NULL) {
			karg->rc = RC_PART_ENOENT;

			/* トレース保存 */
			trc_data4.hvdev = hvdev;
			trc_data4.line_num = __LINE__;
			trc_data4.rc = RC_PART_ENOENT;
			hvr_global_trc(HVR_TRC_MAIN, 
			    HVR_T_IOCTL_REPLI_PART_NOEXT,
			    &trc_data4, sizeof(trc_data4));

			goto out;
		}

		/* パーティションのサイズが20MB未満がどうか判定する *//*P1010126*/
		if ((bdev_nr_sectors(part) * HVR_BLKSIZE) <
		    HVR_MIN_PARTSIZE) {
			karg->rc = RC_PART_SIZE;

			/* トレース保存 */
			trc_data3.hvdev = hvdev;
			trc_data3.partsize = bdev_nr_sectors(part);
			trc_data3.line_num = __LINE__;
			trc_data3.rc = RC_PART_SIZE;
			trc_data3.real_sectors = 0;
			trc_data3.partsize = bdev_nr_sectors(part);
			hvr_global_trc(HVR_TRC_MAIN, 
			    HVR_T_IOCTL_REPLI_CAPA,
			    &trc_data3, sizeof(trc_data3));
			goto out;
		}

		/* パーティションを含むデバイスと、有効化対象のデバイスの
		 * サイズが一致しているかどうか判定する。 
		 */
		/* この処理はadd側で実施するため、enable時点では不要*/

		/* パーティションの開始セクタをMB境界に合わせる */
		mng_head_lba = hvr_get_rplmng_start_sector_from_bdev(
				hvdev->bdev);
		mng_lba = mng_head_lba;

		/* 先頭の管理領域を読み込み、有効化済みか否か、
		 * 管理領域の形式(デバイス全体/パーティション単位)を確認する
		 */

		/* hvdev_lock解放 */
		spin_unlock_irqrestore(&(hvdev->hvdev_lock),
				hvdevlock_flag);
		
		rc = hvr_ioctl_rpl_mng_io(hvdev,
				mng_lba + HVR_RPLMNG_TBL_OFFSET,
				iobuf, iobuf_size,
				DMA_FROM_DEVICE, 0);
		
		if (rc != 0) {
			/* 管理領域readエラー */
			karg->rc = RC_EIO;
			
			/* トレース保存 */
			trc_data5.hvdev = hvdev;
			trc_data5.line_num = __LINE__;
			trc_data5.rc = RC_EIO;
			trc_data5.io_rc = rc;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_REPLI_IOERR,
				&trc_data5, sizeof(trc_data5));
			goto out_unlocked;
		}
		/* hvdev_lock確保 */
		spin_lock_irqsave(&(hvdev->hvdev_lock), hvdevlock_flag);
		
		/* 管理領域の形式チェック */
		mngptr = hvr_check_valid_rplmng(hvdev, iobuf);
		if (mngptr == NULL) {
			/* 先頭の管理領域が存在しない */
			/* 初めて有効化する */
			enabled = 0;
		} else {
			/* 先頭の管理領域が存在する */
			if (karg->type == TYPE_ENABLE_FORCE) {
				if (hvdev->device_type == HVR_DEVICE_TYPE_VOLUME) {
					/* 強制有効化のため、初回有効化と同じ扱いにする */
					device_or_partition = HVR_MNG_KIND_DEVICE;
					enabled = 0;
				} else {
					device_or_partition = HVR_MNG_KIND_PARTITION;
					
					/* PARTITIONの場合は、指定されたパーティションのみ上書きする */
					if (mngptr->config_blk.device_or_partition == HVR_MNG_KIND_PARTITION) {
						enabled = 1;
					} else {
					/* PARTITION以外の場合は、初期有効化と同じ扱いにする */
						enabled = 0;
					}

				}
			} else {
				/* 既に有効化されている */
				enabled = 1;
				if ((hvdev->device_type == HVR_DEVICE_TYPE_PARTITION) &&
				    (mngptr->config_blk.device_or_partition != HVR_MNG_KIND_PARTITION)) {
					karg->rc = RC_MNG_TYPE;
					
					/* トレース保存 */
					trc_data6.hvdev = hvdev;
					trc_data6.line_num = __LINE__;
					trc_data6.rc = RC_MNG_TYPE;
					hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_IOCTL_REPLI_ERR,
						&trc_data6, sizeof(trc_data6));
					
					goto out;
				}
				if ((hvdev->device_type == HVR_DEVICE_TYPE_VOLUME) &&
				    (mngptr->config_blk.device_or_partition != HVR_MNG_KIND_DEVICE)) {
					karg->rc = RC_MNG_TYPE;
					
					/* トレース保存 */
					trc_data6.hvdev = hvdev;
					trc_data6.line_num = __LINE__;
					trc_data6.rc = RC_MNG_TYPE;
					hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_IOCTL_REPLI_ERR,
						&trc_data6, sizeof(trc_data6));
					
					goto out;
				}
				device_or_partition = mngptr->config_blk.device_or_partition;
			}
			
			/*! 更新時に使用するため、退避しておく */
			for (i = 0; i < HVR_MAX_PART_PER_DEV; i++) {
				part_no_tbl[i] = mngptr->config_blk.part_no_tbl[i];
			}
		}
		
		/* 初めての有効化、かつ引数のデバイスがパーティションの場合、
		 * 管理領域を管理する管理領域を作成する
		 */
		if (enabled == 0) {
			if (hvdev->device_type == HVR_DEVICE_TYPE_PARTITION) {
				/* 管理領域の共通ヘッダの初期化 */
				memset(iobuf, 0, iobuf_size);
				mng_ptr = (struct hvr_rplmng *)iobuf;
				
				for (i = 0; i < HVR_MNGAREA_NUM; i++) {
					strncpy(mng_ptr->header_blk.identifier1, 
						HVR_MNGHEADER_EYECATCH, 
						sizeof(mng_ptr->header_blk.identifier1));
					
					strncpy(mng_ptr->header_blk.identifier2, 
						HVR_MNGHEADER_EYECATCH, 
						sizeof(mng_ptr->header_blk.identifier2));
					
					strncpy(mng_ptr->header_blk.version, HVR_VERSION,
						sizeof(mng_ptr->header_blk.version));
					
					mng_ptr->header_blk.mng_version  = HVR_MNG_VERSION;
					mng_ptr->header_blk.table_sector = HVR_TABLE_SECTOR;
					
					mng_ptr->config_blk.device_or_partition = HVR_MNG_KIND_PARTITION;
					
					/*! 初めての有効化のため、要素0にパーティション番号を設定する */
					mng_ptr->config_blk.part_no_tbl[0] = hvdev->partition;
					
					/* シーケンス番号を更新する */				/*P1010530*/
					/* 初回作成のため、シーケンス番号はA面は0、B面は1 */	/*P1010530*/
					mng_ptr->state_blk.seqno = i;				/*P1010530*/
					/* 管理領域更新時刻を設定する */			/*P1010504*/
					memcpy((void *)&(mng_ptr->state_blk.update_time), 	/*P1010504*/
					       (void *)&now_tv, sizeof(struct timespec64));	/*P1010504*/
					mng_ptr++;
				}
				
				/* hvdev_lock解放 */
				spin_unlock_irqrestore(&(hvdev->hvdev_lock),
						hvdevlock_flag);
				
				/* IO発行による管理領域の作成 */
				rc = hvr_ioctl_rpl_mng_io(hvdev,
					mng_lba + HVR_RPLMNG_TBL_OFFSET,
					iobuf, iobuf_size, 
					DMA_TO_DEVICE, 0);
				if (rc != 0) {
					/* 管理領域writeエラー */
					karg->rc = RC_EIO;
					
					/* トレース保存 */
					trc_data5.hvdev = hvdev;
					trc_data5.line_num = __LINE__;
					trc_data5.rc = RC_EIO;
					trc_data5.io_rc = rc;
					hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_IOCTL_REPLI_IOERR,
						&trc_data5, sizeof(trc_data5));
					goto out_unlocked;
				}
/*P1020808 begin */
				/* 管理用の先頭の管理領域のdirty領域と差分bitmap領域をクリアする */
				rc = hvr_clear_rplmng_area(
					hvdev,
					HVR_CLEAR_DIRTY |
					HVR_CLEAR_BITMAP |
					HVR_CLEAR_PAD,
					mng_lba);
				if (rc != 0) {
					/* 管理領域writeエラー */
					karg->rc = RC_EIO;
					
					/* トレース保存 */
					trc_data5.hvdev = hvdev;
					trc_data5.line_num = __LINE__;
					trc_data5.rc = RC_EIO;
					trc_data5.io_rc = rc;
					hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_IOCTL_REPLI_IOERR,
						&trc_data5, sizeof(trc_data5));
					goto out_unlocked;
				}
/*P1020808 end */
				/* hvdev_lock確保 */
				spin_lock_irqsave(&(hvdev->hvdev_lock), hvdevlock_flag);

				/* 有効化する管理領域の書き込み位置を算出する */
				part_index = 0;
				hvdev->partition_index = 0;
				mng_lba = mng_head_lba + (part_index + 1) * HVR_MNG_PARTSIZE_SECTOR;
			} else {
			/*! 初めての有効化、かつ引数のデバイスがデバイス全体の場合、
			 *  以降の処理で管理領域を作成するため、ここでは作成しない
			 */
				/* 有効化する管理領域の書き込み位置を算出する */
				mng_lba = mng_head_lba;
			}
			spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdevlock_flag);
		} else {
		/* 管理領域が存在する場合 */
			if (device_or_partition == HVR_MNG_KIND_PARTITION) {
			/* パーティション単位の場合 */
				/* 既に同じ番号のパーティションが登録されているか確認する */
				part_index = -1;
				for (i = 0; i < HVR_MAX_PART_PER_DEV; i++) {
					if (part_no_tbl[i] == hvdev->partition) {
						part_index = i;
						break;
					}
				}
				/* 同じバーティション番号が登録されていない場合
				 * 配列に空きが存在するか確認する
				 */
				if (part_index < 0) {
					for (i = 0; i < HVR_MAX_PART_PER_DEV; i++) {
						if (part_no_tbl[i] == 0) {
							part_index = i;
							break;
						}
					}
					/* 配列に空きがない場合、上限エラーで終了する */
					if (part_index < 0) {
						karg->rc = RC_ED_VOL_LIMIT_EXCEED;	/*P1020970*/
						
						/* トレース保存 */
						trc_data6.hvdev = hvdev;
						trc_data6.line_num = __LINE__;
						trc_data6.rc = RC_ED_VOL_LIMIT_EXCEED;	/*P1020970*/
						hvr_global_trc(HVR_TRC_MAIN, 
							HVR_T_IOCTL_REPLI_ERR,
							&trc_data6, sizeof(trc_data6));
						
						goto out;
					}
				} else {
				/* 同じバーティション番号が登録されている場合 */
					/* 強制更新要求がONの場合は再enableする */
					if (karg->type == TYPE_ENABLE_FORCE) {
						re_enable = 1;
					} else {
					/* 強制更新要求がOFFの場合はenable済で返る */
						spin_unlock_irqrestore(&(hvdev->hvdev_lock), 
								hvdevlock_flag);
						
						rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock,
								HVR_W_LOCK_TIMEOUT);
						
						if (rc != 0) {
							karg->rc = RC_DSM_ERR;
							
							/* トレース保存 */
							trc_data6.hvdev = hvdev;
							trc_data6.line_num = __LINE__;
							trc_data6.rc = RC_DSM_ERR;
							hvr_global_trc(HVR_TRC_MAIN, 
								HVR_T_IOCTL_REPLI_ERR,
								&trc_data6, sizeof(trc_data6));
							
							goto out_unlocked;
						}
						
/*P1020801 begin*/
						/* グローバル面をローカル面にコピーする */
						memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
							&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
							sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
						/* デバイスの状態にfreeを設定する */
						dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].
							vdev_dsm[hvdev->dev_id].real_dev_status = ST_FREE;
						
						dsm_cluster->seqno++;
						
						rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
						if (rc != 0) {
							hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
							karg->rc = RC_DSM_ERR;
							
							/* トレース保存 */
							trc_data6.hvdev = hvdev;
							trc_data6.line_num = __LINE__;
							trc_data6.rc = RC_DSM_ERR;
							hvr_global_trc(HVR_TRC_MAIN, 
								HVR_T_IOCTL_REPLI_ERR,
								&trc_data6, sizeof(trc_data6));
							
							goto out_unlocked;
						}
						hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
						
						/*P1020695 begin*/
						if (hvdev->rplmng == NULL) {
							rc = hvr_rplmng_remote_alloc_request(hvdev, mngptr, mngbuf);
							if (rc != 0) {
								karg->rc = rc;
								trc_data6.rc = rc;
							} else {
								karg->rc = RC_ED_ENABLE;
								trc_data6.rc = RC_ED_ENABLE;
							}
						} else {
							kfree(mngbuf);
							karg->rc = RC_ED_ENABLE;
							trc_data6.rc = RC_ED_ENABLE;
						}
						/*P1020695 end*/
						/*P1020695 delete*/
						/* トレース保存 */
						trc_data6.hvdev = hvdev;
						trc_data6.line_num = __LINE__;
						/*P1020695 delete*/
						hvr_global_trc(HVR_TRC_MAIN, 
							HVR_T_IOCTL_REPLI_ERR,
							&trc_data6, sizeof(trc_data6));
						
						goto out_unlocked;
					}
				}
				/* 追加するパーティションを先頭管理領域の配列に反映する */
				/* 管理領域の共通ヘッダの初期化 */
/*P1010530 delete*/
				mng_ptr = (struct hvr_rplmng *)iobuf;
				
				for (i = 0; i < HVR_MNGAREA_NUM; i++) {
					strncpy(mng_ptr->header_blk.identifier1, 
						HVR_MNGHEADER_EYECATCH, 
						sizeof(mng_ptr->header_blk.identifier1));
					
					strncpy(mng_ptr->header_blk.identifier2, 
						HVR_MNGHEADER_EYECATCH, 
						sizeof(mng_ptr->header_blk.identifier2));
					
					strncpy(mng_ptr->header_blk.version, HVR_VERSION,
						sizeof(mng_ptr->header_blk.version));
					
					mng_ptr->header_blk.mng_version  = HVR_MNG_VERSION;
					mng_ptr->header_blk.table_sector = HVR_TABLE_SECTOR;
					
					mng_ptr->config_blk.device_or_partition = HVR_MNG_KIND_PARTITION;
					
					/*! 退避していたパーティション番号を回復する */
					part_no_tbl[part_index] = hvdev->partition;
					for (j = 0; j < HVR_MAX_PART_PER_DEV; j++) {
						mng_ptr->config_blk.part_no_tbl[j] = 	/*P1010530*/
							part_no_tbl[j];			/*P1010530*/
					}
					/* 管理領域更新時刻を設定する */			/*P1010504*/
					memcpy((void *)&(mng_ptr->state_blk.update_time), 	/*P1010504*/
					       (void *)&now_tv, sizeof(struct timespec64));	/*P1010504*/
					
					mng_ptr++;
				}
/*P1010530 begin*/
				/* シーケンス番号を更新する */
				mrmngA_ptr = (struct hvr_rplmng *)iobuf;
				mrmngB_ptr = mrmngA_ptr;
				mrmngB_ptr++;
				
				/* A面とB面のシーケンス番号を比較し更新前のシーケンス番号を決める */
				if (mrmngA_ptr->state_blk.seqno > mrmngB_ptr->state_blk.seqno) {
					pre_seqno = mrmngA_ptr->state_blk.seqno;
				} else {
					pre_seqno = mrmngB_ptr->state_blk.seqno;
				}
				seqno_1 = pre_seqno + 1;
				seqno_2 = seqno_1   + 1;
				
				/* 更新したシーケンス番号をバッファに設定する */
				if ((seqno_1 % 2) == 0) {
					mrmngA_ptr->state_blk.seqno = seqno_1;
					mrmngB_ptr->state_blk.seqno = seqno_2;
				} else {
					mrmngA_ptr->state_blk.seqno = seqno_2;
					mrmngB_ptr->state_blk.seqno = seqno_1;
				}
/*P1010530 end*/
				/* hvdev_lock解放 */
				spin_unlock_irqrestore(&(hvdev->hvdev_lock),
						hvdevlock_flag);
				
				/* IO発行による管理領域の作成 */
				rc = hvr_ioctl_rpl_mng_io(hvdev,
					mng_lba + HVR_RPLMNG_TBL_OFFSET,
					iobuf, iobuf_size, 
					DMA_TO_DEVICE, 0);
				if (rc != 0) {
					/* 管理領域writeエラー */
					karg->rc = RC_EIO;
					
					/* トレース保存 */
					trc_data5.hvdev = hvdev;
					trc_data5.line_num = __LINE__;
					trc_data5.rc = RC_EIO;
					trc_data5.io_rc = rc;
					hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_IOCTL_REPLI_IOERR,
						&trc_data5, sizeof(trc_data5));
					goto out_unlocked;
				}
/*P1020726 begin*/
/*P1020814 delete */
/*P1020726 end*/
				/* hvdev_lock確保 */
				spin_lock_irqsave(&(hvdev->hvdev_lock), hvdevlock_flag);

				hvdev->partition_index = part_index;
				mng_lba = mng_head_lba + (part_index + 1) * HVR_MNG_PARTSIZE_SECTOR;
				
				spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdevlock_flag);
			} else {
			/* デバイス全体の場合 */
				/* 強制更新要求がONの場合は再enableする */
				if (karg->type == TYPE_ENABLE_FORCE) {
					re_enable = 1;
				} else {
				/* 強制更新要求がOFFの場合はenable済で返る */
					spin_unlock_irqrestore(&(hvdev->hvdev_lock), 
							hvdevlock_flag);
					
					rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, 
							HVR_W_LOCK_TIMEOUT);
					
					if (rc != 0) {
						karg->rc = RC_DSM_ERR;
						
						/* トレース保存 */
						trc_data6.hvdev = hvdev;
						trc_data6.line_num = __LINE__;
						trc_data6.rc = RC_DSM_ERR;
						hvr_global_trc(HVR_TRC_MAIN, 
							HVR_T_IOCTL_REPLI_ERR,
							&trc_data6, sizeof(trc_data6));
						
						goto out_unlocked;
					}
					
/*P1020801 begin*/
					/* グローバル面をローカル面にコピーする */
					memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
						&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
						sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
					/* デバイスの状態にfreeを設定する */
					dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].
						vdev_dsm[hvdev->dev_id].real_dev_status = ST_FREE;
					
					dsm_cluster->seqno++;
					
					rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
					if (rc != 0) {
						hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
						karg->rc = RC_DSM_ERR;
						
						/* トレース保存 */
						trc_data6.hvdev = hvdev;
						trc_data6.line_num = __LINE__;
						trc_data6.rc = RC_DSM_ERR;
						hvr_global_trc(HVR_TRC_MAIN, 
							HVR_T_IOCTL_REPLI_ERR,
							&trc_data6, sizeof(trc_data6));
						
						goto out_unlocked;
					}
					hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
					
					/*P1020695 begin*/
					if (hvdev->rplmng == NULL) {
						rc = hvr_rplmng_remote_alloc_request(hvdev, mngptr, mngbuf);
						if (rc != 0) {
							karg->rc = rc;
							trc_data6.rc = rc;
						} else {
							karg->rc = RC_ED_ENABLE;
							trc_data6.rc = RC_ED_ENABLE;
						}
					} else {
						kfree(mngbuf);
						karg->rc = RC_ED_ENABLE;
						trc_data6.rc = RC_ED_ENABLE;
					}
					/*P1020695 end*/
					/*P1020695 delete*/
					
					/* トレース保存 */
					trc_data6.hvdev = hvdev;
					trc_data6.line_num = __LINE__;
					/*P1020695 delete*/
					hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_IOCTL_REPLI_ERR,
						&trc_data6, sizeof(trc_data6));
					
					goto out_unlocked;
				}
				/* 有効化する管理領域の書き込み位置を算出する */
				mng_lba = mng_head_lba;
				spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdevlock_flag);
			}
			/* 管理領域の先頭lbaを反映する */
			rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock,
				HVR_W_LOCK_TIMEOUT);
			
			if (rc != 0) {
				karg->rc = RC_DSM_ERR;
				
				/* トレース保存 */
				trc_data6.hvdev = hvdev;
				trc_data6.line_num = __LINE__;
				trc_data6.rc = RC_DSM_ERR;
				hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_IOCTL_REPLI_ERR,
					&trc_data6, sizeof(trc_data6));
				
				goto out_unlocked;
			}
			
/*P1020801 begin*/
			/* グローバル面をローカル面にコピーする */
			memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
				&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
				sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
			
			dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].
				vdev_dsm[hvdev->dev_id].rplmng_lba = mng_lba;
			
			dsm_cluster->seqno++;
			
			rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
			if (rc != 0) {
				hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
				karg->rc = RC_DSM_ERR;
				
				/* トレース保存 */
				trc_data6.hvdev = hvdev;
				trc_data6.line_num = __LINE__;
				trc_data6.rc = RC_DSM_ERR;
				hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_IOCTL_REPLI_ERR,
					&trc_data6, sizeof(trc_data6));
				
				goto out_unlocked;
			}
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		}
/*P1010118 begin*/
	} else {
		spin_unlock_irqrestore(&(hvdev->hvdev_lock),
				hvdevlock_flag);
		/* deleteオペレーションから呼び出されるケース
		 * LBAはhvdev構造体から取得する
		 */
		rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
		if (rc != 0) {
			karg->rc = RC_DSM_ERR;
			
			/* トレース保存 */
			trc_data6.hvdev = hvdev;
			trc_data6.line_num = __LINE__;
			trc_data6.rc = RC_DSM_ERR;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_REPLI_ERR,
				&trc_data6, sizeof(trc_data6));
			
			goto out_unlocked;
		}
		
		mng_lba = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev->dev_id].rplmng_lba;
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
/*P1010118 end*/
	}

	/* ph1: 管理領域全体を0クリアする -c指定サポート時*/

	/* -f指定時は有効化済の管理領域を0クリアする */
	if ((karg->type == TYPE_ENABLE_FORCE) &&
	    (re_enable == 1) && 
	    (from_delete == HVR_FROM_NO_DELETE)) {
		memset(iobuf, 0, iobuf_size);		/*P1010126*/
		rc = hvr_ioctl_rpl_mng_io(hvdev,
			mng_lba + HVR_RPLMNG_TBL_OFFSET,
			iobuf, iobuf_size, DMA_TO_DEVICE, 0);
		if (rc != 0) {
			karg->rc = RC_EIO;

			/* トレース保存 */
			trc_data5.hvdev = hvdev;
			trc_data5.line_num = __LINE__;
			trc_data5.rc = RC_EIO;
			trc_data5.io_rc = rc;
			hvr_global_trc(HVR_TRC_MAIN, 
			    HVR_T_IOCTL_REPLI_IOERR,
			    &trc_data5, sizeof(trc_data5));
			goto out_unlocked;
		}
	}

	/* 管理領域の共通ヘッダの初期化 */
	memset(iobuf, 0, iobuf_size);
	mng_ptr = (struct hvr_rplmng *)iobuf;
	for (i = 0; i < HVR_MNGAREA_NUM; i++) {
		strncpy(mng_ptr->header_blk.identifier1, 
			HVR_MNGHEADER_EYECATCH, 
			sizeof(mng_ptr->header_blk.identifier1));

		strncpy(mng_ptr->header_blk.identifier2, 
			HVR_MNGHEADER_EYECATCH, 
			sizeof(mng_ptr->header_blk.identifier2));
		
		strncpy(mng_ptr->header_blk.version, HVR_VERSION,
			sizeof(mng_ptr->header_blk.version));
		
		mng_ptr->header_blk.mng_version  = HVR_MNG_VERSION;
		mng_ptr->header_blk.table_sector = HVR_TABLE_SECTOR;
		
		if (hvdev->device_type == HVR_DEVICE_TYPE_VOLUME) {
/*P1010532 begin*/
			mng_ptr->config_blk.device_or_partition = 
				HVR_MNG_KIND_DEVICE;
		} else {
			mng_ptr->config_blk.device_or_partition = 
				HVR_MNG_KIND_PARTITION;
		}
/*P1010532 end*/
		/* 管理領域更新時刻を設定する */			/*P1010504*/
		memcpy((void *)&(mng_ptr->state_blk.update_time), 	/*P1010504*/
		       (void *)&now_tv, sizeof(struct timespec64));	/*P1010504*/
		mng_ptr++;
	}

	/* IO発行による管理領域の作成 */
	rc = hvr_ioctl_rpl_mng_io(hvdev,
		mng_lba + HVR_RPLMNG_TBL_OFFSET,
		iobuf, iobuf_size, DMA_TO_DEVICE, 0);
	if (rc == 0) {
		/* 管理領域の更新成功 */
		karg->rc = RC_SUCCESS;
/*P1020726 begin*/
		rc = hvr_clear_rplmng_area(
			hvdev,					/*P1020808*/
			HVR_CLEAR_DIRTY |			/*P1020808*/
			HVR_CLEAR_BITMAP |			/*P1020808*/
			HVR_CLEAR_PAD,				/*P1020808*/
			mng_lba);				/*P1020808*/
		if (rc != 0) {
			/* 管理領域writeエラー */
			karg->rc = RC_EIO;
			
			/* トレース保存 */
			trc_data5.hvdev = hvdev;
			trc_data5.line_num = __LINE__;
			trc_data5.rc = RC_EIO;
			trc_data5.io_rc = rc;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_REPLI_IOERR,
				&trc_data5, sizeof(trc_data5));
			goto out_unlocked;
		}
/*P1020726 end*/
		rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
		if (rc != 0) {
			karg->rc = RC_DSM_ERR;
			
			/* トレース保存 */
			trc_data6.hvdev = hvdev;
			trc_data6.line_num = __LINE__;
			trc_data6.rc = RC_DSM_ERR;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_REPLI_ERR,
				&trc_data6, sizeof(trc_data6));
			
			goto out_unlocked;
		}
		
		/* hvdev_lock確保 */
		spin_lock_irqsave(&(hvdev->hvdev_lock), hvdevlock_flag);
		
		if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
			vdev_dsm[hvdev->dev_id].real_dev_status ==
				ST_DISABLE) {
/*P1020801 begin*/
			/* グローバル面をローカル面にコピーする */
			memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
				&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
				sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
			/* オンプレ版はhdevの下にI/Oエラー時の管理領域 */
			/* 更新用のI/Oバッファのポインタを設定していた。 */
			/* ポインタは1面目(A面目) */
			/* HVRDでも設定する */
			dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].
				vdev_dsm[hvdev->dev_id].real_dev_status =
					ST_FREE;
			
			dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].
				vdev_dsm[hvdev->dev_id].rplmng_lba = mng_lba;
			
			strncpy(((struct hvr_rplmng *)mngbuf)->	
				header_blk.identifier1,
				((struct hvr_rplmng *)iobuf)->
				header_blk.identifier1,
				sizeof(mng_ptr->header_blk.identifier1));
			strncpy(((struct hvr_rplmng *)mngbuf)->
				header_blk.identifier2,
				((struct hvr_rplmng *)iobuf)->
				header_blk.identifier2,
				sizeof(mng_ptr->header_blk.identifier2));
			
			strncpy(((struct hvr_rplmng *)mngbuf)->
				header_blk.version,
				HVR_VERSION,
				sizeof(mng_ptr->header_blk.version));
			
			hvdev->rplmng =
				(struct hvr_rplmng *)mngbuf;
			
			/* hvdev_lock解放 */
			spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdevlock_flag);
			
			dsm_cluster->seqno++;
			rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
			if (rc != 0) {
				hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
				karg->rc = RC_DSM_ERR;
				
				/* トレース保存 */
				trc_data6.hvdev = hvdev;
				trc_data6.line_num = __LINE__;
				trc_data6.rc = RC_DSM_ERR;
				hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_IOCTL_REPLI_ERR,
					&trc_data6, sizeof(trc_data6));
				
				goto out_unlocked;
			}
		} else if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
			vdev_dsm[hvdev->dev_id].real_dev_status ==
				ST_FREE) {

			/* ボリューム(EBS)の管理情報に書き込む内容を
			 * キャッシュに反映する。
			 */
			hvr_update_rplmng_cache(hvdev,
			    (struct hvr_rplmng *)iobuf);

			/* hvdev_lock解放 */
			spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdevlock_flag);

			kfree(mngbuf);

		}
		
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		kfree(iobuf);
		
	} else {
		/* 管理領域の更新失敗 */
		karg->rc = RC_EIO;

		kfree(iobuf);
		kfree(mngbuf);

		/* トレース保存 */
		trc_data5.hvdev = hvdev;
		trc_data5.line_num = __LINE__;
		trc_data5.rc = RC_EIO;
		trc_data5.io_rc = rc;
		hvr_global_trc(HVR_TRC_IOERR, HVR_T_IOCTL_REPLI_IOERR,
			&trc_data5, sizeof(trc_data5));
	}

	/* 正常終了 */
	return (0);

out:
	/* hvdev_lock解放 */
	spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdevlock_flag);
out_unlocked:
	if (karg->rc == RC_ED_ENABLE){			/*P1020695*/
		kfree(iobuf);				/*P1020695*/
	} else {					/*P1020695*/
		kfree(iobuf);
		kfree(mngbuf);
	}						/*P1020695*/

	/* エラー終了 */
	return (0);
}
/*P1010545 begin*/
/******************************************************************************* 
hvdevに指定されたボリュームのレプリケーション用の先頭部分の管理領域を無効化する    

返り値
 0:		正常終了
 RC_EIO:	IOエラー
 RC_INVALID:	管理領域不正

ロック
 必須条件:      無し
 確保解放:      hvdev(実ボリューム)のhvdev_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 第二引数のiobufは管理領域の本関数内で読み書きに使用するため
 関数の実行前後で内容が変更される。
*******************************************************************************/
int hvr_repli_disable_head_mng(struct hvr_vol_device *hvdev, char *iobuf)
{
	unsigned long irq;
	unsigned long line_no;
	sector_t mng_head_lba;	  /* ボリュームの先頭の管理領域のLBA */
	int part_no;		  /* disableを要求されたパーティション */
	int part_index;		  /* パーティションに割当られた管理領域の番号 */
	int lowest_part_index;    /* 元も小さいパーティションの管理領域の番号 */
	int rc;
	int i;
	struct timespec64 now_tv;	/* レプリケーション管理領域更新時刻 */
	struct hvr_rplmng *mngptr;	/* 最新の管理領域の面 */
	struct hvr_rplmng *mngAptr;	/* 管理領域のA面 */
	struct hvr_rplmng *mngBptr;	/* 管理領域のB面 */
	struct hvr_rplmng *save_part_rplmng; /* 管理領域退避用 */ /*P1020785*/
	struct hvr_t_ioctl_repli_ioerr trc_data;
	struct hvr_t_ioctl_repli_repl  trc_data2;


	spin_lock_irqsave(&hvdev->hvdev_lock, irq);
	mng_head_lba = hvr_get_rplmng_start_sector_from_bdev(
			hvdev->bdev);
	spin_unlock_irqrestore(&hvdev->hvdev_lock, irq);

	/* 先頭の管理領域を読み込む */
	rc = hvr_ioctl_rpl_mng_io(hvdev, mng_head_lba + HVR_RPLMNG_TBL_OFFSET, iobuf,
		sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM,
		DMA_FROM_DEVICE, 0);
	if (rc != 0) {
		line_no = __LINE__;
		goto io_err;
	}

	spin_lock_irqsave(&hvdev->hvdev_lock, irq);
	/* 読み込んだ管理領域の形式が正しいかチェックし、最新の面を取得 */
	mngptr = hvr_check_valid_rplmng(hvdev, iobuf);
	if (mngptr == NULL) {
		spin_unlock_irqrestore(&hvdev->hvdev_lock, irq);
		line_no = __LINE__;
		goto err_inval;
	}
	part_no = hvdev->partition;
	spin_unlock_irqrestore(&hvdev->hvdev_lock, irq);

	/* 管理領域上の種別もパーティション構成でenable済であることを確認する */
	if (mngptr->config_blk.device_or_partition != HVR_MNG_KIND_PARTITION) {
		line_no = __LINE__;
		goto err_inval;
	}

/*P1020785 begin*/
	/* 管理領域退避用メモリ確保と退避 */
	save_part_rplmng = kmalloc(sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM, GFP_KERNEL);
	if (save_part_rplmng == NULL) {
		line_no = __LINE__;
		goto io_err;
	}
	memset(save_part_rplmng, 0, sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);
	memcpy(save_part_rplmng, iobuf, sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);

	spin_lock_irqsave(&hvdev->hvdev_lock, irq);
	hvdev->save_part_rplmng = save_part_rplmng;
	spin_unlock_irqrestore(&hvdev->hvdev_lock, irq);
/*P1020785 end*/

	/* disableされたパーティションの割当を検索 */
	part_index = -1;
	for (i = 0; i < HVR_MAX_PART_PER_DEV; i++) {
		if (mngptr->config_blk.part_no_tbl[i] == part_no) {
			part_index = i;
			/* 自分の割当分を解除する */
			mngptr->config_blk.part_no_tbl[part_index] = 0;
			break;
		}
	}
	if (part_index == -1) {
		line_no = __LINE__;
		goto err_inval;
	}

	/* 全て0か(このデバイスでの最後のdisableか)を確認 */
	lowest_part_index = -1;
	for (i = 0; i < HVR_MAX_PART_PER_DEV; i++) {
		if (mngptr->config_blk.part_no_tbl[i] != 0) {
			lowest_part_index = i;
			break;
		}
	}
	if (lowest_part_index == -1) {
		/* 他に有効なパーティションがなければ
		 * 先頭管理領域も両面0(無効化(disable))で書き込む
		 */
		memset(iobuf, 0, sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);
	}
	else {
		/* 他に有効なパーティションがあるなら
		 * 自分の割当分を解除したデータを管理領域に書き込む
		 */
		/* 時刻を更新する */
		ktime_get_real_ts64(&now_tv);
		memcpy((void *)&(mngptr->state_blk.update_time),
		       (void *)&now_tv, sizeof(struct timespec64));

		mngAptr = (struct hvr_rplmng *)(iobuf);
		mngBptr = (struct hvr_rplmng *)(iobuf) + 1;
		if ((char *)mngptr == iobuf) {
			/* A面が最新(mngptrがA面)であれば、B面にcopy */
			memcpy(mngBptr, mngptr, sizeof(struct hvr_rplmng));
		}
		else {
			/* B面が最新(mngptrがB面)であれば、A面にcopy */
			memcpy(mngAptr, mngptr, sizeof(struct hvr_rplmng));
		}

		/* seqnoを更新する */
		if ((mngptr->state_blk.seqno % 2) == 0) {
			mngAptr->state_blk.seqno = mngptr->state_blk.seqno + 2;
			mngBptr->state_blk.seqno = mngptr->state_blk.seqno + 1;
		}
		else {
			mngAptr->state_blk.seqno = mngptr->state_blk.seqno + 1;
			mngBptr->state_blk.seqno = mngptr->state_blk.seqno + 2;
		}
	}

	/* 先頭管理領域を書き込み */
	rc = hvr_ioctl_rpl_mng_io(hvdev,
		mng_head_lba + HVR_RPLMNG_TBL_OFFSET, iobuf, 
		sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM,
		DMA_TO_DEVICE, 0);
	if (rc != 0) {
		line_no = __LINE__;
		goto io_err;
	}

	return 0;
io_err:
	trc_data.hvdev = hvdev;
	trc_data.line_num = line_no;
	trc_data.rc = RC_EIO;
	trc_data.io_rc = rc;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_IOERR,
		&trc_data, sizeof(trc_data));
	return RC_EIO;
err_inval:
	trc_data2.hvdev = hvdev;
	trc_data2.line_num = line_no;
	trc_data2.rc = RC_INVALID_MRMNG;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_REPL,
		&trc_data2, sizeof(trc_data2));
	return RC_INVALID_MRMNG;

}
/*P1010545 end*/
/*P1010118 begin*/
/*# ****************************************************************************
hvdevに指定されたボリュームのレプリケーション用管理領域を無効化する。
本関数はhvr_ioctl_repli_enable()から呼び出される。

返り値
 0:		正常終了
 -1:		異常終了

ロック
 必須条件:      無し
 確保解放:      hvdev(実ボリューム)のhvdev_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること

*******************************************************************************/
int hvr_repli_disable_main(
	struct hvr_vol_device *hvdev,		/* i  : disable対象のボリュームの
						 *      hvr_vol_device構造体
						 */
	struct hvr_repli_enable_arg *karg)	/* i  : ioctlの引数(カーネル空間) */
{
	int			rc;		/*! 返り値                       */
	int			line_num;	/*! エラー発生行                 */
	char			*iobuf;		/*! 管理領域IO用バッファ         */
	struct block_device	*part;		/*! パーティションのblock_device */
	struct hvr_rplmng	*mngptr;	/*! 読み出した管理領域の有効な面 */
	unsigned int		iobuf_size;	/*! 管理領域IO用バッファのサイズ */
	unsigned long int	irq;		/*! スピンロック用フラグ         */
	unsigned long long	mng_lba;	/*! 管理領域のLBA                */
	enum hvr_device_type    device_type;	/*P1010545*/
	struct hvr_base		*base;
	struct hvr_dsm_cluster	*dsm_cluster;

	struct hvr_t_ioctl_repli_nomem trc_data1;
	struct hvr_t_ioctl_repli_disabled trc_data2;
	struct hvr_t_ioctl_repli_part_noext trc_data3;
	struct hvr_t_ioctl_repli_repl trc_data4;
	struct hvr_t_ioctl_repli_ioerr trc_data5;


	rc = 0;
	iobuf_size = 0;

	/* 独自トレース採取 */
	
	/* 管理領域IO用バッファの確保 */
	iobuf_size = (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);
	iobuf = (char *)kmalloc(iobuf_size, GFP_KERNEL);
	if (iobuf == NULL) {
		karg->rc = RC_ENOMEM;
		line_num = __LINE__;
		
		/* トレース保存 */
		trc_data1.hvdev = hvdev;
		trc_data1.line_num = __LINE__;
		trc_data1.rc = RC_ENOMEM;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NOMEM,
			&trc_data1, sizeof(trc_data1));
		
		return (0);
	}
	memset(iobuf, 0, iobuf_size);
	
	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;
	/* cluster_lock(read) */
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		karg->rc = RC_DSM_ERR;
		line_num = __LINE__;
		goto err;
	}

	/* HVRDがサポートするVOL種別か判定する */
	/* 指定されたVOLがopen中の場合、エラー終了する */

	/* ボリューム(EBS)が無効化状態の場合、無効化済みで返る */
	if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
		vdev_dsm[hvdev->dev_id].real_dev_status == ST_DISABLE) {
		/* 無効化済み */
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
		karg->rc = RC_ED_DISABLE;
		line_num = __LINE__;

		/* トレース保存 */
		trc_data2.hvdev = hvdev;
		trc_data2.line_num = __LINE__;
		trc_data2.rc = RC_ED_DISABLE;
		trc_data2.repli_enable = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
			vdev_dsm[hvdev->dev_id].real_dev_status;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_DISABLED,
			&trc_data2, sizeof(trc_data2));

		goto err;
	}
	/* パーティションの開始セクタを取得する */
	mng_lba = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
				vdev_dsm[hvdev->dev_id].rplmng_lba;
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

	/* hvdev_lock確保 */
	spin_lock_irqsave(&(hvdev->hvdev_lock), irq);
	
	part = NULL;
	/* パーティションが存在するか判定する */
	part = hvr_search_lowest_sector_parttion_from_bdev(
		hvdev->bdev);
	
	if (part == NULL) {
		/* パーティションが存在しない */
		spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
		karg->rc = RC_PART_ENOENT;
		line_num = __LINE__;

		/* トレース保存 */
		trc_data3.hvdev = hvdev;
		trc_data3.line_num = __LINE__;
		trc_data3.rc = RC_PART_ENOENT;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_PART_NOEXT,
			&trc_data3, sizeof(trc_data3));
		goto err;
	}
	
	/* hvdevがレプリケーションに組み込まれているかチェック */
	if (hvdev->hrdev != NULL) {
		/* レプリケーションに組み込まれている */
		spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
		karg->rc = RC_ED_REPLI;
		line_num = __LINE__;

		/* トレース保存 */
		trc_data4.hvdev = hvdev;
		trc_data4.line_num = __LINE__;
		trc_data4.rc = RC_ED_REPLI;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_REPL,
			&trc_data4, sizeof(trc_data4));
		goto err;
	}
	
	/* hvdev_lock解放 */
	spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);

	/* 指定されたVOLの管理領域を読み込む */
	rc = hvr_ioctl_rpl_mng_io(hvdev, mng_lba + HVR_RPLMNG_TBL_OFFSET, iobuf,
			sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM,
			DMA_FROM_DEVICE, 0);
	
	if (rc != 0) {
		karg->rc = RC_EIO;
		line_num = __LINE__;

		/* トレース保存 */
		trc_data5.hvdev = hvdev;
		trc_data5.line_num = __LINE__;
		trc_data5.rc = RC_EIO;
		trc_data5.io_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_IOERR,
			&trc_data5, sizeof(trc_data5));
		goto err;
	}

	/* hvdev_lock確保 */
	spin_lock_irqsave(&(hvdev->hvdev_lock), irq);

	/* 読み込んだ管理領域の形式が正しいかチェック */
	mngptr = hvr_check_valid_rplmng(hvdev, iobuf);
	if (mngptr == NULL) {
		/* 管理領域の形式が不正 */
		spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
		karg->rc = RC_INVALID_MRMNG;
		line_num = __LINE__;

		/* トレース保存 */
		trc_data4.hvdev = hvdev;
		trc_data4.line_num = __LINE__;
		trc_data4.rc = RC_INVALID_MRMNG;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_REPL,
			&trc_data4, sizeof(trc_data4));
		goto err;
	}
/*P1010545 begin*/
	/* ボリューム(EBS全体)構成の場合、管理領域上もデバイス構成でなければエラー */
	device_type = hvdev->device_type;
	if (device_type == HVR_DEVICE_TYPE_VOLUME) {
		if (mngptr->config_blk.device_or_partition 
			!= HVR_MNG_KIND_DEVICE) {
			spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
			karg->rc = RC_INVALID_MRMNG;
			/* トレース保存 */
			trc_data4.hvdev = hvdev;
			trc_data4.line_num = __LINE__;
			trc_data4.rc = RC_INVALID_MRMNG;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_REPL,
				&trc_data4, sizeof(trc_data4));
			goto err;
		}
	}
/*P1010545 end*/

	/* hvdev_lock解放 */
	spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);

/*P1010545 begin*/
	/* パーティションに対するdisableであるかを判断する*/
	if (device_type == HVR_DEVICE_TYPE_PARTITION) {
		/* disableを要求されたのがパーティションの場合は、   */
		/* 先頭の管理領域上の自身に対する割当(part_no_tbl)の削除する */
		rc = hvr_repli_disable_head_mng(hvdev, iobuf);
		if (rc != 0) {
			karg->rc = rc;
			trc_data4.hvdev = hvdev;
			trc_data4.line_num = __LINE__;
			trc_data4.rc = rc;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_REPL,
				&trc_data4, sizeof(trc_data4));
			goto err;
		}
	}
/*P1010545 end*/
	/* ph1: 管理領域全体を0クリアする -c指定サポート時*/

	memset(iobuf, 0, iobuf_size);
	/* 管理領域の更新 */
	rc = hvr_ioctl_rpl_mng_io(hvdev,
		mng_lba + HVR_RPLMNG_TBL_OFFSET, iobuf, iobuf_size,
		DMA_TO_DEVICE, 0);
	if (rc != 0) {
		/* 管理領域の更新失敗 */
		karg->rc = RC_EIO;
		line_num = __LINE__;

		/* トレース保存 */
		trc_data5.hvdev = hvdev;
		trc_data5.line_num = __LINE__;
		trc_data5.rc = RC_EIO;
		trc_data5.io_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
		    HVR_T_IOCTL_REPLI_IOERR,
		    &trc_data5, sizeof(trc_data5));
		goto err;
	}

/*P1020808 delete*/

	/* 管理領域の更新成功 */
	karg->rc = RC_SUCCESS;

	/* hvdev_lock確保 */
	spin_lock_irqsave(&(hvdev->hvdev_lock), irq);
	
	/* パーティションの開始セクタに0を設定する */
//	hvdev->rplmng_lba = 0;
	
	/* 管理領域用構造体領域を解放する */
	if (hvdev->rplmng != NULL) {
		kfree(hvdev->rplmng);
		hvdev->rplmng = NULL;
	}
	
	/* hvdev_lock解放 */
	spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
	
	/* cluster_lock(write) */
	rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		karg->rc = RC_DSM_ERR;
		line_num = __LINE__;
		goto err;
	}
	
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
		&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
	
	/* ボリュームの管理領域を無効化状態に設定する */
	dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].
		vdev_dsm[hvdev->dev_id].real_dev_status = ST_DISABLE;
	
	/* updateする */
	dsm_cluster->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		karg->rc = RC_DSM_ERR;			/*P1020936*/
		kfree(iobuf);		/*P1010641*/
		return (-EFAULT);
	}
	hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
	
	kfree(iobuf);
	
	/* 正常終了 */
	return (0);

err:
	kfree(iobuf);
	/* エラー終了 */
	return (0);
}
/*# ****************************************************************************
リモートホストに接続するボリュームのレプリケーション用管理領域を無効化する。
本関数はhvr_ioctl_repli_enable()から呼び出される。

返り値
 0:		正常終了
 非0:		異常終了

ロック
 必須条件:      無し
 確保解放:      hvdev(実ボリューム)のhvdev_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること
*******************************************************************************/
int hvr_repli_disable_main_remote(
	struct hvr_vol_device *hvdev,		/* i  : disable対象のボリュームの
						 *      hvr_vol_device構造体
						 */
	struct hvr_connection	*conn,		/* i  : disable対象のボリュームが
						 *      接続するホストの接続情報
						 */
	struct hvr_repli_enable_arg *karg)	/* i  : ioctlの引数(カーネル空間) */
{
	int			rc;		/*! 返り値                       */
	int			line_num;	/*! エラー発生行                 */
	unsigned long int	irq;		/*! スピンロック用フラグ         */


	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;
	struct hvr_base		*base;
	struct hvr_dsm_cluster	*dsm_cluster;


	rc = 0;
	karg->rc = RC_SUCCESS;
	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;

	ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL, HVR_PKT_STYPE_DISABLE, HVR_PKT_SSTYPE_NONE, HVR_PKT_TYPE_REQ);
	ope_mng = hvr_tcp_create_sendmng(conn, ope_type, karg, sizeof(struct hvr_repli_enable_arg), hvr_tcp_send_operation_wait_callback);
	if (IS_ERR(ope_mng)) {
		karg->rc = RC_ENOMEM;
		return RC_ENOMEM;
	}
	rc = hvr_tcp_send_operation_wait(ope_mng);

	switch (rc) {
	case 0:
		if (ope_mng->result == 0) {
			karg->rc = RC_SUCCESS;
		} else {
			karg->rc = RC_EIO;
			line_num = __LINE__;
		}
		break;
	case -ENOMEM:
		karg->rc = RC_ENOMEM;
		line_num = __LINE__;
		break;
	default:
		karg->rc = RC_ERROR;
		line_num = __LINE__;
		break;
	}
	
	if (karg->rc != RC_SUCCESS) {
		/* 独自トレース採取 */
		return (karg->rc);
	}
	hvr_tcp_destroy_sendmng(ope_mng);

	/* cluster_lock(write) */
	rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		karg->rc = RC_DSM_ERR;
		line_num = __LINE__;
		return (-1);
	}
	
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
		&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
	
	/* ボリュームの管理領域を無効化状態に設定する */
	dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].
		vdev_dsm[hvdev->dev_id].real_dev_status = ST_DISABLE;
	
	/* updateする */
	dsm_cluster->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		karg->rc = RC_DSM_ERR;
		line_num = __LINE__;
		return (-1);
	}
	hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
	
	/* hvdev_lock確保 */
	spin_lock_irqsave(&(hvdev->hvdev_lock), irq);

	/* 管理領域用構造体領域を解放する */
	if (hvdev->rplmng != NULL) {
		kfree(hvdev->rplmng);
		hvdev->rplmng = NULL;
	}
	/* hvdev_lock解放 */
	spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
	
	/* 正常終了 */
	return (RC_SUCCESS);
}
/*P1010118 end*/

/*# ****************************************************************************
指定されたhvdev構造体にボリュームにレプリケーション用管理領域を作成する。

返り値
 0:     正常終了
 -ENOMEN:    異常終了

ロック
 必須条件:      無し
 確保解放:      hvdev(実ボリューム)のhvdev_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし

*******************************************************************************/
int hvr_repli_rplmng_alloc(
	struct hvr_vol_device *hvdev)		/* i  : 管理領域作成するhvdev */
{
	char			*mngbuf;	/* 管理領域用バッファ */
	unsigned int		mngbuf_size;	/* 管理領域用バッファのサイズ */

	/* 管理領域用バッファの確保 */
	mngbuf_size = sizeof(struct hvr_rplmng);
	mngbuf = (char *)kmalloc(mngbuf_size, GFP_KERNEL);
	if (mngbuf == NULL) {
		return (-ENOMEM);
	}
	memset(mngbuf, 0, mngbuf_size);
	
	hvdev->rplmng = (struct hvr_rplmng *)mngbuf;
	
	hvr_repli_init_rplmng_header(&(hvdev->rplmng->header_blk));
	
	return(0);
}


/*# ****************************************************************************
HVRL_REPLI_ENABLEコマンドの処理入口。ユーザから渡された構造体(arg)を読み取り、
typeを判別後、enableまたはdisable処理を行う

返り値
 0:     	正常終了
 -EFAULT: 	ユーザバッファにアクセスできない	

ロック
 必須条件:      無し
 確保解放:      hvr_dev_reg.reg_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 hvr_drvctl_ioctl関数から呼び出されるレプリケーション用ioctlコマンド。
 ioctlの実行結果は、arg->rcにより判定すること

*******************************************************************************/
int hvr_ioctl_repli_enable(
	void __user *arg) /* i  : ioctlの引数(ユーザ空間) */
{
	int 				rc;	/* 返り値 */
	struct hvr_vol_device		*hvdev;	/* 有効化するボリューム */
	struct hvr_repli_enable_arg	inarg;	/* 引数コピー用 */
	struct hvr_repli_enable_vdev_arg	vdev_arg;	/*P1010438*/

	unsigned long			irq;
	struct hvr_base			*base;
	struct hvr_connection		*conn;
	struct hvr_host			*host;
	char			*mngbuf;	/* 管理領域用バッファ */
	unsigned int		mngbuf_size;	/* 管理領域用バッファのサイズ */
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;
	int			i;
	int			vdev_id;			/*P1010438*/
	struct hvr_blkdev_timeout_ctrl	timeout_ctrl;	/* ブロックデバイス取得タイムアウト適応制御 *//*P1021520*/
/*P1020785 begin*/
	unsigned long long mng_head_lba;	/* パーティションの場合の先頭の管理領域LBA */
	struct	hvr_rplmng  *save_rplmng; /* 解放アドレス保存用 */
	struct  hvr_rplmng  *mrmng_ptr; /* 管理領域書き込み用A面*/
	struct	hvr_rplmng  *mrmngB_ptr; /* 管理領域書き込み用B面*/  
	int save_real_dev_status;   /* real_dev_status保存用 */ 
	int seqno_1,seqno_2;	/* 管理領域をA/B両面のseqno保存用 */
/*P1020785 end*/

/*P1010118 begin*/
	struct hvr_t_ioctl_repli_enable_enter		trc_data1;
	struct hvr_t_ioctl_repli_cpy_err		trc_data2;
	struct hvr_t_ioctl_repli_type_err		trc_data3;
	struct hvr_t_ioctl_repli_no_host_err		trc_data4;
	struct hvr_t_ioctl_repli_cluster_stat_err	trc_data5;
	struct hvr_t_ioctl_repli_no_conn_err		trc_data6;
	struct hvr_t_ioctl_repli_conn_stat_err		trc_data7;
	struct hvr_t_ioctl_repli_novdev_err		trc_data8;
	struct hvr_t_ioctl_repli_enable_main_err	trc_data9;
	struct hvr_t_ioctl_repli_enable_remote_err	trc_data10;
	struct hvr_t_ioctl_repli_enable_ret		trc_data11;
	struct hvr_t_ioctl_repli_enable_arg_err		trc_data12;	/*P1010495 begin*/
	struct hvr_t_ioctl_repli_ioerr			trc_data13;	/*P1020785*/
	struct hvr_t_ioctl_repli_nomem			trc_data14;	/*P1020785*/
	struct hvr_t_ioctl_repli_disable_no_rplmng	trc_data15;	/*P1021445*/

	struct hvr_dsm_cluster	*dsm_cluster;
	enum hvr_cluster_stat	save_clst_stat;				/*P1021411*/

	/* トレース保存 */
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ENABLE_ENTER,
		&trc_data1, sizeof(trc_data1));
/*P1010118 end*/

	/* ユーザ空間内の引数をカーネル空間にコピーする */
	rc = copy_from_user(&inarg, arg, sizeof(inarg)); 
	if (rc != 0) {
/*P1010118 begin*/
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CPY_ERR,
			&trc_data2, sizeof(trc_data2));
/*P1010118 end*/
		return (-EFAULT);
	}

	/* 引数チェック */
	switch (inarg.type) {
	case TYPE_ENABLE:
	case TYPE_DISABLE:					    /*P1010118*/
	case TYPE_ENABLE_FORCE:
//	case TYPE_FREE_BLK:
		inarg.rc = RC_SUCCESS;
		break;
	default:
		inarg.rc = RC_INVALID_TYPE;
/*P1010118 begin*/
		/* トレース保存 */
		trc_data3.line_num = __LINE__;
		trc_data3.rc = RC_INVALID_TYPE;
		trc_data3.type = inarg.type;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_TYPE_ERR,
			&trc_data3, sizeof(trc_data3));
/*P1010118 end*/
		/* リターン情報の設定 */
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}

	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
	dsm_cluster = &base->dsm_table->dsm_cluster;

	/* 指定されたホストが定義されているか */
	host = hvr_get_host_by_hostname(inarg.host_name);
	
	if (host == NULL) {
		/* 指定されたホストの定義がない */
		inarg.rc = RC_ENOENT_HOST;			/*P1010594*/
		spin_unlock_irqrestore(&base->base_lock, irq);
/*P1010118 begin*/
		trc_data4.line_num = __LINE__;
		trc_data4.rc = RC_ENOENT_HOST;			/*P1010594*/
		strncpy(trc_data4.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NO_HOST_ERR,
			&trc_data4, sizeof(trc_data4));
/*P1010118 end*/
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	spin_unlock_irqrestore(&base->base_lock, irq);
	
	/* cluster_lock(read) */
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
	
	/* クラスタの状態を退避 */					/*P1021411*/
	save_clst_stat = 						/*P1021411*/
	    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;		/*P1021411*/
	
	/* クラスタの状態がReady、Ready(S)以外はエラー */		/*P1021411*/
	if ((dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=	/*P1021411*/
		 HVR_CLST_STAT_READY) &&
	    (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=	/*P1021411*/
		 HVR_CLST_STAT_READY_S)) {				/*P1021411*/
		/* 状態不正 */
		inarg.rc = RC_CLST_STATUS;			/*P1020970*/
		trc_data5.clst_stat = 
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;	/*P1010118*/
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
/*P1010118 begin*/
		trc_data5.line_num = __LINE__;
		trc_data5.rc = RC_CLST_STATUS;		/*P1020970*/
		strncpy(trc_data5.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CLUSTER_STAT_ERR,
			&trc_data5, sizeof(trc_data5));
/*P1010118 end*/

		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
	
	spin_lock_irqsave(&base->base_lock, irq);
	
	/* 指定されたホストのconnectionの接続状態がreadyか */
	conn = hvr_get_connection_by_hostname(inarg.host_name);
	
	if (conn == NULL) {
		/* 構成不正 */
		inarg.rc = RC_CONN_NOT_READY;			/*P1020970*/
		spin_unlock_irqrestore(&base->base_lock, irq);
		
/*P1010118 begin*/
		trc_data6.line_num = __LINE__;
		trc_data6.rc = RC_CONN_NOT_READY;		/*P1020970*/
		strncpy(trc_data6.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NO_CONN_ERR,
			&trc_data6, sizeof(trc_data6));
/*P1010118 end*/
		
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	/* クラスタの状態がReadyの場合、
	 * 指定されたホストの接続状況を確認する。
	 */								/*P1021411*/
	if (save_clst_stat == HVR_CLST_STAT_READY) {			/*P1021411*/
		if (conn->stat != HVR_CON_STAT_READY) {
			/* 状態不正 */
			inarg.rc = RC_CONN_NOT_READY;			/*P1020970*/
			spin_unlock_irqrestore(&base->base_lock, irq);
			
/*P1010118 begin*/
			trc_data7.line_num = __LINE__;
			trc_data7.rc = RC_CONN_NOT_READY;		/*P1020970*/
			strncpy(trc_data7.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
			trc_data7.conn_stat = conn->stat;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CONN_STAT_ERR,
				&trc_data7, sizeof(trc_data7));
/*P1010118 end*/
			
			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
	}								/*P1021411*/
	
	spin_unlock_irqrestore(&base->base_lock, irq);

	/* 指定されたエイリアス名からhsdrvl_device構造体を取得する */
	hvdev = hvr_get_vdev_by_alias(inarg.alias_name);
	
	if (hvdev == NULL) {
		/* setaliasで設定済みでもない場合はエラー */	/*P1010438*/
		vdev_id = hvr_get_vdev_id_by_alias(inarg.alias_name); /*P1010438*/
		
		if (vdev_id == -1) {				/*P1010438*/
			/* hvdev構造体が見つからない */
			inarg.rc = RC_ENOENT_VOL;			/*P1010595*/;

/*P1010118 begin*/
			trc_data8.line_num = __LINE__;
			trc_data8.rc = RC_ENOENT_VOL;			/*P1010595*/;
			strncpy(trc_data8.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
			strncpy(trc_data8.hrdev_alias_name, inarg.alias_name, HVR_MAX_ALIASNAME);
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NOVDEV_ERR,
				&trc_data8, sizeof(trc_data8));
/*P1010118 end*/

			/* リターン情報の設定 */
			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}						/*P1010438*/

/*P1010438 begin*/
		/* cluster_lock(write) */
		rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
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
		
/*P1020801 begin*/
		/* グローバル面をローカル面にコピーする */
		memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
			&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
			sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/

		/* タイムアウト制御を初期化 */
		timeout_ctrl.timeout_count = 0;			/*P1021520*/
		timeout_ctrl.current_timeout_ms = HVR_BLKDEV_GET_LONG_TIMEOUT_MS;	/*P1021520*/

		/* setaliasで設定済みでhvdevがない場合は確保する */
		hvdev = hvr_vdev_create(vdev_id, &timeout_ctrl);	/*P1021520*/
		
		if (hvdev != NULL) {
			/* updateする */
			dsm_cluster->seqno++;
			rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
			if (rc != 0) {
				hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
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
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		
			if (save_clst_stat == HVR_CLST_STAT_READY) {	/*P1021411*/
				/* 相手ホスト側にvdev構造体を作成要求する */
				if (hvr_host_is_self(host) == 1) {
					conn = hvr_get_connection_to_remote_2host();
				}
				else {
					conn = hvr_get_connection_by_hostname(host->hostname);
				}
				
				vdev_arg.vdev_id = vdev_id;
				ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL, 
						HVR_PKT_STYPE_ENABLE_VDEV_CREATE,
						HVR_PKT_SSTYPE_NONE,
						HVR_PKT_TYPE_REQ);
				ope_mng = hvr_tcp_create_sendmng(conn,
						ope_type,
						&vdev_arg,
						sizeof(struct hvr_repli_enable_vdev_arg),
						hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
				if (IS_ERR(ope_mng)) {
					inarg.rc = RC_ENOMEM;
					/* リターン情報の設定 */
					rc = copy_to_user(arg, &inarg, sizeof(inarg));
					if (rc != 0) {
						return (-EFAULT);
					} else {
						return (0);
					}
				}
/*P1020892 end*/
				rc = hvr_tcp_send_operation_wait(ope_mng);

				switch (rc) {
				case 0:
					inarg.rc = ope_mng->result;	/*P1020936*/
					break;
				case -ENOMEM:
					inarg.rc  = RC_ENOMEM;
					break;
				default:
					inarg.rc  = RC_ERROR;
					break;
				}
				hvr_tcp_destroy_sendmng(ope_mng);
				if (inarg.rc != RC_SUCCESS) {
					/* hvdev構造体の作成失敗 */
					inarg.rc = RC_ENOENT_VOL;
					trc_data8.line_num = __LINE__;
					trc_data8.rc = RC_ENOENT_VOL;
					strncpy(trc_data8.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
					strncpy(trc_data8.hrdev_alias_name, inarg.alias_name, HVR_MAX_ALIASNAME);
					hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NOVDEV_ERR,
						&trc_data8, sizeof(trc_data8));

					/* リターン情報の設定 */
					rc = copy_to_user(arg, &inarg, sizeof(inarg));
					if (rc != 0) {
						return (-EFAULT);
					} else {
						return (0);
					}
				}
			}						/*P1021411*/
		} else {
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
			
			/* hvdev構造体の作成失敗 */
			inarg.rc = RC_ENOENT_VOL;
			trc_data8.line_num = __LINE__;
			trc_data8.rc = RC_ENOENT_VOL;
			strncpy(trc_data8.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
			strncpy(trc_data8.hrdev_alias_name, inarg.alias_name, HVR_MAX_ALIASNAME);
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NOVDEV_ERR,
				&trc_data8, sizeof(trc_data8));
			/* リターン情報の設定 */
			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
/*P1010438 end*/
	}

/*P1010495 begin*/
	/* -lで指定されたホストとボリュームの組み合わせが、コマンドを実行した
	 * ホストで保持しているボリュームエイリアス情報と矛盾していないかを判定する。
	 * エラー判定は以下の通り。
	 * 1. ボリュームがコマンドを実行したホストにアタッチされてあり、
	 *    かつ-lで指定されたホストがコマンドを実行したホストと異なる場合
	 * 2. ボリュームがコマンドを実行したホストにアタッチされてなく、
	 *    かつ-lで指定されたホストがコマンドを実行したホストと同じ場合 */
	rc = 0;
	if (hvdev->type == HVR_VOL_TYPE_LOCAL) {
		if (host != &base->self_host) {
			rc = -EINVAL;
			trc_data12.line_num = __LINE__;
		}
	} else {
		if (host == &base->self_host) {
			rc = -EINVAL;
			trc_data12.line_num = __LINE__;
		}
	}
	if (rc != 0) {
		trc_data12.rc = rc;
		trc_data12.arg_type = inarg.type;
		strncpy(trc_data12.host_name_arg, inarg.host_name, HVR_MAX_HOSTNAME);
		strncpy(trc_data12.host_name_self, base->self_host.hostname, HVR_MAX_HOSTNAME);
		trc_data12.hvdev_type = hvdev->type;
		strncpy(trc_data12.hrdev_alias_name, inarg.alias_name, HVR_MAX_ALIASNAME);
		
		inarg.rc = RC_ENOENT_VOL;

		/* リターン情報の設定 */
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
/*P1010495 end*/

	/* リファレンスカウンタのインクリメント */
//	hvr_hvdev_ref(hvdev);
	
	rc = 0;
	switch (inarg.type) {
	case TYPE_ENABLE:
	case TYPE_ENABLE_FORCE:
		if (hvdev->type == HVR_VOL_TYPE_LOCAL) {
			rc = hvr_repli_enable_main(hvdev, &inarg, 0, HVR_FROM_NO_DELETE);
			
			if ((rc != 0) || (inarg.rc != RC_SUCCESS)) {
/*P1020936 begin*/
				if (inarg.rc == RC_SUCCESS) {
					inarg.rc = RC_ERROR;
				}
/*P1020936 end*/
/*P1010118 begin*/
				trc_data9.line_num = __LINE__;
				trc_data9.rc = inarg.rc;
				trc_data9.main_rc = rc;
				trc_data9.arg_type = inarg.type;
				trc_data9.hvdev_type = hvdev->type;
				strncpy(trc_data9.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
				strncpy(trc_data9.hrdev_alias_name, inarg.alias_name, HVR_MAX_ALIASNAME);
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ENABLE_MAIN_ERR,
					&trc_data9, sizeof(trc_data9));
/*P1010118 end*/
				/* リターン情報の設定 */
				rc = copy_to_user(arg, &inarg, sizeof(inarg));
				if (rc != 0) {
					return (-EFAULT);
				} else {
					return (0);
				}
			}
			
			if (save_clst_stat == HVR_CLST_STAT_READY) {	/*P1021411*/
				/* 相手ホスト側のhvdev構造体に管理領域構造体の領域を確保する */
				for (i = 0; i < HVR_MAX_CONNECTION; i++) {
					conn = host->connections[i];
					if ((conn != NULL) &&
					    (strncmp(conn->r_host->hostname, 
						host->hostname,
						HVR_MAX_HOSTNAME) != 0)) {
						break;
					}
				}
				
				inarg.type = TYPE_RPLMNG_ALLOC;
				ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL, 
						HVR_PKT_STYPE_ENABLE,
						HVR_PKT_SSTYPE_NONE,
						HVR_PKT_TYPE_REQ);
				ope_mng = hvr_tcp_create_sendmng(conn,
						ope_type,
						&inarg,
						sizeof(struct hvr_repli_enable_arg),
						hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
				if (IS_ERR(ope_mng)) {
					inarg.rc = RC_ENOMEM;
					/* リターン情報の設定 */
					if (rc != 0) {
						return (-EFAULT);
					} else {
						return (0);
					}
				}
/*P1020892 end*/
				rc = hvr_tcp_send_operation_wait(ope_mng);

				switch (rc) {
				case 0:
					inarg.rc = ope_mng->result;	/*P1020936*/
					break;
				case -ENOMEM:
					inarg.rc  = RC_ENOMEM;
					break;
				default:
					inarg.rc  = RC_ERROR;
					break;
				}
				hvr_tcp_destroy_sendmng(ope_mng);
				if (inarg.rc != RC_SUCCESS) {
					kfree(mngbuf);

					trc_data10.line_num = __LINE__;
					trc_data10.rc = inarg.rc;
					trc_data10.remote_ope_rc = rc;
					trc_data10.arg_type = inarg.type;
					trc_data10.hvdev_type = hvdev->type;
					strncpy(trc_data10.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
					strncpy(trc_data10.hrdev_alias_name, inarg.alias_name, HVR_MAX_ALIASNAME);
					hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ENABLE_REMOTE_ERR,
						&trc_data10, sizeof(trc_data10));

					/* リターン情報の設定 */
					rc = copy_to_user(arg, &inarg, sizeof(inarg));
					if (rc != 0) {
						return (-EFAULT);
					} else {
						return (0);
					}
				}
			}						/*P1021411*/
		} else {
			/* リモート側 */
/*P1021411 begin*/
			/* クラスタの状態がReady(S)はエラー */
			if (save_clst_stat == HVR_CLST_STAT_READY_S) {
				/* リモート側は接続していない */
				inarg.rc = RC_CLST_STATUS;
				trc_data5.clst_stat = save_clst_stat;
				trc_data5.line_num = __LINE__;
				trc_data5.rc = RC_CLST_STATUS;
				strncpy(trc_data5.host_name, 
					inarg.host_name, 
					HVR_MAX_HOSTNAME);
				hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_IOCTL_REPLI_CLUSTER_STAT_ERR,
					&trc_data5, sizeof(trc_data5));
				
				rc = copy_to_user(arg, &inarg, sizeof(inarg));
				if (rc != 0) {
					return (-EFAULT);
				} else {
					return (0);
				}
			}
/*P1021411 end*/
			/* 管理領域用バッファの確保 */
			mngbuf_size = sizeof(struct hvr_rplmng);
			mngbuf = (char *)kmalloc(mngbuf_size, GFP_KERNEL);
			if (mngbuf == NULL) {
				inarg.rc  = RC_ENOMEM;
				/* リターン情報の設定 */
				rc = copy_to_user(arg, &inarg, sizeof(inarg));
				if (rc != 0) {
					return (-EFAULT);
				} else {
					return (0);
				}
			}
			memset(mngbuf, 0, mngbuf_size);
			
			ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL, HVR_PKT_STYPE_ENABLE, HVR_PKT_SSTYPE_NONE, HVR_PKT_TYPE_REQ);
			ope_mng = hvr_tcp_create_sendmng(conn, ope_type, &inarg, sizeof(struct hvr_repli_enable_arg), hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
			if (IS_ERR(ope_mng)) {
				inarg.rc  = RC_ENOMEM;
				kfree(mngbuf);
				/* リターン情報の設定 */
				rc = copy_to_user(arg, &inarg, sizeof(inarg));
				if (rc != 0) {
					return (-EFAULT);
				} else {
					return (0);
				}
			}
/*P1020892 end*/
			rc = hvr_tcp_send_operation_wait(ope_mng);

			switch (rc) {
			case 0:
				inarg.rc = ope_mng->result;	/*P1020936*/
				break;
			case -ENOMEM:
				inarg.rc  = RC_ENOMEM;
				break;
			default:
				inarg.rc  = RC_ERROR;
				break;
			}
			hvr_tcp_destroy_sendmng(ope_mng);

			if (inarg.rc != RC_SUCCESS) {
/*P0000008 end */
				kfree(mngbuf);

/*P1010118 begin*/
				trc_data10.line_num = __LINE__;
				trc_data10.rc = inarg.rc;
				trc_data10.remote_ope_rc = rc;
				trc_data10.arg_type = inarg.type;
				trc_data10.hvdev_type = hvdev->type;
				strncpy(trc_data10.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
				strncpy(trc_data10.hrdev_alias_name, inarg.alias_name, HVR_MAX_ALIASNAME);
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ENABLE_REMOTE_ERR,
					&trc_data10, sizeof(trc_data10));
/*P1010118 end*/

				/* リターン情報の設定 */
				rc = copy_to_user(arg, &inarg, sizeof(inarg));
				if (rc != 0) {
					return (-EFAULT);
				} else {
					return (0);
				}
			}
			
			hvdev->rplmng =
				(struct hvr_rplmng *)mngbuf;

			strncpy(hvdev->rplmng->header_blk.identifier1, 
				HVR_MNGHEADER_EYECATCH,
				sizeof(hvdev->rplmng->header_blk.identifier1));

			strncpy(hvdev->rplmng->header_blk.identifier2, 
				HVR_MNGHEADER_EYECATCH,
				sizeof(hvdev->rplmng->header_blk.identifier2));
			
			strncpy(hvdev->rplmng->header_blk.version,
				HVR_VERSION,
				sizeof(hvdev->rplmng->header_blk.version));
			
			hvdev->rplmng->header_blk.mng_version  = HVR_MNG_VERSION;
			hvdev->rplmng->header_blk.table_sector = HVR_TABLE_SECTOR;

		}
		
		/* ph1:エラーでなければマルチキャストで全ホストへ状態を送信 */
		/* cluster_lock(write) */
		rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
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
		
/*P1020801 begin*/
		/* グローバル面をローカル面にコピーする */
		memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
			&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
			sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
		
		/* 自身のローカル面を更新する */
		if (hvdev->type != HVR_VOL_TYPE_LOCAL &&
		    inarg.rc == RC_SUCCESS) {
			dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].
				vdev_dsm[hvdev->dev_id].real_dev_status =
					ST_FREE;
		}
		
		dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].vdev_dsm[hvdev->dev_id].real_dev_status = ST_FREE;
		
		/* updateする */
		dsm_cluster->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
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
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		
		break;
/*P1010118 begin*/
	case TYPE_DISABLE:
/*P1020785 begin*/
		/* ホスト間が切れた場合のhvdev回復用に確保 
		 * disableでは処理が正常終了した場合、hvdev->rplmngを解放する。
		 * 解放された場合はここで確保した領域を使用して回復する。
		 * 共通関数は2面確保するため、ここでは個別に1面のみ確保する。
		 */
		save_rplmng = kmalloc(sizeof(struct hvr_rplmng), GFP_KERNEL);
		if (save_rplmng == NULL) {
			inarg.rc  = RC_ENOMEM;

			/* トレース保存 */
			trc_data14.hvdev = hvdev;
			trc_data14.line_num = __LINE__;
			trc_data14.rc = RC_ENOMEM;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NOMEM,
			&trc_data14, sizeof(trc_data14));

			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
		memset(save_rplmng, 0, sizeof(struct hvr_rplmng));

		/* cluster_lock(read) */
		rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
		if (rc != 0) {
			kfree(save_rplmng);					/*P1021549*/
			inarg.rc  = RC_DSM_ERR;

			/* トレース保存 */
			trc_data6.line_num = __LINE__;
			trc_data6.rc = RC_DSM_ERR;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_REPLI_ERR,
				&trc_data6, sizeof(trc_data6));	

			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
/*P1021426 begin*/
		/* disable対象ボリュームはローカルに接続しておらず
		 * クラスタの状態がReady(S)の場合はエラー 
		 */
		if ((hvdev->type != HVR_VOL_TYPE_LOCAL) && 
		    (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat == 
		     HVR_CLST_STAT_READY_S)) {
			kfree(save_rplmng);					/*P1021549*/
			/* リモート側は接続していない */
			hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
			inarg.rc = RC_CLST_STATUS;
			trc_data5.clst_stat = save_clst_stat;
			trc_data5.line_num = __LINE__;
			trc_data5.rc = RC_CLST_STATUS;
			strncpy(trc_data5.host_name, 
				inarg.host_name, 
				HVR_MAX_HOSTNAME);
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_REPLI_CLUSTER_STAT_ERR,
				&trc_data5, sizeof(trc_data5));
			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
/*P1021426 end*/
		/* 回復用にreal_dev_statusとcluster seqnoを保存する */
		save_real_dev_status = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
			vdev_dsm[hvdev->dev_id].real_dev_status;

		/* cluster_unlock(read) */
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

		/* hvdev_lock確保 */
		spin_lock_irqsave(&(hvdev->hvdev_lock), irq);

		/* パーティションの場合の先頭の管理領域を保存するが、
		 * パーティション以外の場合は使用しないため、分岐に入らないように
		 * 明示的に初期化する。 
		 */
		hvdev->save_part_rplmng = NULL;
/*P1021445 begin */
		/* hvdev->rplmng(管理領域のメモリ上のキャッシュ)がNULLの場合は終了する。 
		 * メモリ上に確保されていないため、管理領域が有効・無効が判別できない状態。
		 * 管理領域を読み直して再判定すべきだが、P1021445時点ではdisableを失敗に
		 * してpanicを防止する。
		 */
		if (hvdev->rplmng == NULL) {
			spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
			kfree(save_rplmng);
			inarg.rc = RC_ED_DISABLE;

			/* トレース保存 */
			trc_data15.hvdev = hvdev;
			strncpy(trc_data15.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
			strncpy(trc_data15.hvdev_alias_name, inarg.alias_name, HVR_MAX_ALIASNAME);
			trc_data15.line_num = __LINE__;
			trc_data15.rc = RC_ED_DISABLE;
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_IOCTL_REPLI_DISABLE_NO_RPLMNG,
				&trc_data15, sizeof(trc_data15));

			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
/*P1021445 end */
		/* 回復用に管理領域のシーケンス番号を保存する */
		seqno_1 = hvdev->rplmng->state_blk.seqno;
		seqno_2 = seqno_1 + 1;

		/* hvdev_lock解放 */	
		spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);

		/* 回復用のhvdevの管理領域のキャッシュを保存 */
		hvr_save_rplmng_from_hvdev(save_rplmng, hvdev);
/*P1020785 end*/
		if (hvdev->type == HVR_VOL_TYPE_LOCAL) {
			/* ローカル側 */
			rc = hvr_repli_disable_main(hvdev, &inarg);
/*P1010565 begin*/
			if ((rc != 0) || (inarg.rc != RC_SUCCESS)) {
				trc_data9.line_num = __LINE__;
				trc_data9.rc = inarg.rc;
				trc_data9.main_rc = rc;
				trc_data9.arg_type = inarg.type;
				trc_data9.hvdev_type = hvdev->type;
				strncpy(trc_data9.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
				strncpy(trc_data9.hrdev_alias_name, inarg.alias_name, HVR_MAX_ALIASNAME);
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ENABLE_MAIN_ERR,
					&trc_data9, sizeof(trc_data9));
/*P1010565 end*/
				goto disable_err;	/*P1020785*/
			}
		} else {
			/* リモート側 */
			rc = hvr_repli_disable_main_remote(hvdev, conn, &inarg);
/*P1010565 begin*/
			if ((rc != 0) || (inarg.rc != RC_SUCCESS)) {
				trc_data9.line_num = __LINE__;
				trc_data9.rc = inarg.rc;
				trc_data9.main_rc = rc;
				trc_data9.arg_type = inarg.type;
				trc_data9.hvdev_type = hvdev->type;
				strncpy(trc_data9.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
				strncpy(trc_data9.hrdev_alias_name, inarg.alias_name, HVR_MAX_ALIASNAME);
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ENABLE_MAIN_ERR,
					&trc_data9, sizeof(trc_data9));
/*P1010565 end*/
				goto disable_err;	/*P1020785*/
			}
		}
		
		/* ph1:エラーでなければマルチキャストで全ホストへ状態を送信 */
		/* cluster_lock(write) */
		rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
		if (rc != 0) {
/*P1020785 begin*/
			inarg.rc = RC_DSM_ERR;
						
			/* トレース保存 */
			trc_data6.line_num = __LINE__;
			trc_data6.rc = RC_DSM_ERR;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_REPLI_ERR,
				&trc_data6, sizeof(trc_data6));	

			goto disable_err;
/*P1020785 end*/
		}

/*P1020801 begin*/
		/* グローバル面をローカル面にコピーする */
		memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
			&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
			sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
		
		/* 自身のローカル面を更新する */
		dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].vdev_dsm[hvdev->dev_id].real_dev_status = ST_DISABLE;
		
		/* updateする */
		dsm_cluster->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
/*P1020785 begin*/
			inarg.rc = RC_DSM_ERR;
						
			/* トレース保存 */
			trc_data6.line_num = __LINE__;
			trc_data6.rc = RC_DSM_ERR;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_REPLI_ERR,
				&trc_data6, sizeof(trc_data6));	

			goto disable_err;
/*P1020785 end*/
		}
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);

/*P1020785 begin*/
		/* hvdev->rplmngの回復用に確保した領域を解放する */
		if(save_rplmng != NULL){
			kfree(save_rplmng);
			save_rplmng = NULL;
		}
		/* パーティションの場合で先頭の管理領域を確保していた場合は解放する */
		if( hvdev->save_part_rplmng != NULL){
			kfree( hvdev->save_part_rplmng);
			hvdev->save_part_rplmng = NULL;
		}
/*P1020785 end*/
		break;
/*P1010118 end*/
//	case TYPE_FREE_BLK:
//		rc = hvr_repli_hdp_clear_main(hvdev, &inarg);
//		break;
	default:
		break;
	}
	/* リファレンスカウンタのデクリメント */
//	hvr_hvdev_unref(hvdev);

	/* リターン情報の設定 */
	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
/*P1010118 begin*/
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CPY_ERR,
			&trc_data2, sizeof(trc_data2));
/*P1010118 end*/

		return (-EFAULT);
	}
/*P1010118 begin*/
	/* トレース保存 */
	trc_data11.line_num = __LINE__;
	trc_data11.rc = inarg.rc;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ENABLE_RET,
		&trc_data11, sizeof(trc_data11));
/*P1010118 end*/

        return (0);

/*P1020785 begin*/
disable_err:
	/* 相手側ホストが接続しているか確認する */	
	conn = hvr_get_connection_to_remote_2host();
	if (conn == NULL) {
		/* 構成不正 */
		inarg.rc = RC_ENOENT;
		
		trc_data7.line_num = __LINE__;
		trc_data7.rc = RC_ENOENT;
		strncpy(trc_data7.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NO_CONN_ERR,
			&trc_data7, sizeof(trc_data7));

		/* hvdev->rplmngの回復用に確保した領域を解放する */	
		if(save_rplmng != NULL)	
		{
			kfree(save_rplmng);
			save_rplmng = NULL;
		}	
		goto err;			
	}
	spin_lock_irqsave(&base->base_lock, irq);
	rc = hvr_host_check_disconnect(conn);
	spin_unlock_irqrestore(&base->base_lock, irq);
	if (rc != 0) {
		/* 相手側ホストが接続していないでバックアップから回復する */

		/* 相手側ホストが切断しているので引数は以下に固定する。
		 * エラーはトレースのrcに保存する。
		 */
		inarg.rc = RC_HOST_DISCONNECT;

		trc_data7.line_num = __LINE__;
		trc_data7.rc = rc;
		strncpy(trc_data7.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
		trc_data7.conn_stat = conn->stat;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CONN_STAT_ERR,
			&trc_data7, sizeof(trc_data7));

		/* 開始時に保存したhvdev->rplmngの格納先save_rplmngは1面分を
		 * 両方の面に書き回復する。
		 * 2面分書くため、save_rplmngの確保では足らないので2面分のメモリを
		 * 確保する。回復する場合にしか使用しないため、直前で確保する。
		 */
		mrmng_ptr = kmalloc(sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM, GFP_KERNEL);
		if (mrmng_ptr == NULL) {
			inarg.rc = RC_ENOMEM;			/*P1020936*/
			/* トレース保存 */
			trc_data14.hvdev = hvdev;
			trc_data14.line_num = __LINE__;
			trc_data14.rc = RC_ENOMEM;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NOMEM,
			&trc_data14, sizeof(trc_data14));

			/* hvdev->rplmngの回復用に確保した領域を解放する */
			if(save_rplmng != NULL)	
			{
				kfree(save_rplmng);
				save_rplmng = NULL;
			}
			goto err;
		}
		/* 確保できた場合、回復開始 */

		/* hvdev_lock確保 */
		spin_lock_irqsave(&(hvdev->hvdev_lock), irq);

		/* 解放されているのでバックアップ先のポインタに戻して回復する。 */
		hvdev->rplmng = save_rplmng;

		/* hvdev_lock解放 */
		spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);

/*P1020924 begin*/
		rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
		if (rc != 0) {
			inarg.rc = RC_DSM_ERR;			/*P1020936*/
			/* トレース保存 */
			trc_data6.line_num = __LINE__;
			trc_data6.rc = RC_DSM_ERR;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_REPLI_ERR,
				&trc_data6, sizeof(trc_data6));	

			/* hvdev_lock確保 */
			spin_lock_irqsave(&(hvdev->hvdev_lock), irq);
			/* 更新できなかったのでhvdev->rplmngの領域を解放する */
			if(save_rplmng != NULL)	
			{
				kfree(save_rplmng);
				save_rplmng = NULL;
				/* save_rplmng = NULLでNULLになっているが明示的にNULLに設定する */
				hvdev->rplmng = NULL;
			}
			/* hvdev_lock解放 */
			spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);

			/* EBSへの書き込み用に確保したメモリを解放する */
			if(mrmng_ptr != NULL){
				kfree(mrmng_ptr);
				mrmng_ptr = NULL;
			}
			goto err;
		}

/*P1020801 begin*/
		/* グローバル面をローカル面にコピーする */
		memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
			&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
			sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
		
		/* バックアップからのローカル面を更新する */
		dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].vdev_dsm[hvdev->dev_id].real_dev_status 
			= save_real_dev_status;
		
		/* updateする */
		dsm_cluster->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
			inarg.rc = RC_DSM_ERR;			/*P1020936*/
			/* トレース保存 */
			trc_data6.line_num = __LINE__;
			trc_data6.rc = RC_DSM_ERR;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_REPLI_ERR,
				&trc_data6, sizeof(trc_data6));	

			/* hvdev_lock確保 */
			spin_lock_irqsave(&(hvdev->hvdev_lock), irq);
			/* 更新できなかったのでhvdev->rplmngの領域を解放する */
			if(save_rplmng != NULL)	
			{
				kfree(save_rplmng);
				save_rplmng = NULL;
				/* save_rplmng = NULLでNULLになっているが明示的にNULLに設定する */
				hvdev->rplmng = NULL;
			}
			/* hvdev_lock解放 */
			spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
			
			/* EBSへの書き込み用に確保したメモリを解放する */
			if(mrmng_ptr != NULL){
				kfree(mrmng_ptr);
				mrmng_ptr = NULL;
			}
			goto err;
		}
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
/*P1020924 end*/

		/* 初期化 */
		memset(mrmng_ptr, 0, sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);

		/* A面にコピー */
		memcpy((void *)mrmng_ptr, (void *)save_rplmng,
				sizeof(struct hvr_rplmng));
		mrmngB_ptr = mrmng_ptr;
		mrmngB_ptr++;

		/* B面にコピー */
		memcpy((void *)mrmngB_ptr, (void *)save_rplmng,
			sizeof(struct hvr_rplmng));

		/* シーケンス番号の設定 */			
		if ((seqno_1 % 2) == 0) {
			mrmng_ptr->state_blk.seqno = seqno_1;
			mrmngB_ptr->state_blk.seqno = seqno_2;
		} else {
			mrmng_ptr->state_blk.seqno = seqno_2;
			mrmngB_ptr->state_blk.seqno = seqno_1;
		}
		
		/* バックアップから書き戻して回復する */
		rc = hvr_recover_vol_rplmng(hvdev, mrmng_ptr);
		if (rc != RC_SUCCESS){
			/* 管理領域の更新失敗 */
			inarg.rc = RC_EIO;			/*P1020936*/
			/* トレース保存 */
			trc_data13.hvdev = hvdev;
			trc_data13.line_num = __LINE__;
			trc_data13.rc = RC_EIO;
			trc_data13.io_rc = rc;
			hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_IOCTL_REPLI_IOERR,
			&trc_data13, sizeof(trc_data13));
		}

		/* パーティションの場合は、先頭の管理領域を変更しているので
		 * 保存しているrplmngで回復する。
		 */
		if( hvdev->save_part_rplmng != NULL){
			/* 領域は先ほど使用した領域を初期化して使用する。 */
			/* 初期化 */
			memset(mrmng_ptr, 0, sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);

			/* 2面確保しているのでそのまま2面書き込む */
			memcpy((void *)mrmng_ptr, (void *)hvdev->save_part_rplmng,
					sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);

			/* hvr_get_rplmng_start_sector_from_bdev がbdevがNULLだと
			 * パニックする関数のため、NULLチェックを追加する。
			 */
			if(hvdev->bdev == NULL){

				/* トレース保存 */
				trc_data8.line_num = __LINE__;
				trc_data8.rc = RC_ENOENT_VOL;
				strncpy(trc_data8.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
				strncpy(trc_data8.hrdev_alias_name, inarg.alias_name, HVR_MAX_ALIASNAME);
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NOVDEV_ERR,
					&trc_data8, sizeof(trc_data8));
			}else{
			
				/* hvdev_lock取得 */
				spin_lock_irqsave(&hvdev->hvdev_lock, irq);
				
				/* 先頭の管理領域のセクター数を取得 */
				mng_head_lba = hvr_get_rplmng_start_sector_from_bdev(
						hvdev->bdev);
				
				/* hvdev_lock解放 */
				spin_unlock_irqrestore(&hvdev->hvdev_lock, irq);

				/* 先頭の管理領域をバックアップから書き戻して回復する */
				rc = hvr_ioctl_rpl_mng_io(hvdev,
					mng_head_lba + HVR_RPLMNG_TBL_OFFSET, (char *)mrmng_ptr,
					sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM,
					DMA_TO_DEVICE, 0);
				if (rc != RC_SUCCESS){
					/* 管理領域の更新失敗 */

					/* トレース保存 */
					trc_data13.hvdev = hvdev;
					trc_data13.line_num = __LINE__;
					trc_data13.rc = RC_EIO;
					trc_data13.io_rc = rc;
					hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_IOCTL_REPLI_IOERR,
					&trc_data13, sizeof(trc_data13));
				}
			}
		}

		/* EBSへの書き込み用に確保したメモリを解放する */
		if(mrmng_ptr != NULL){
			kfree(mrmng_ptr);
			mrmng_ptr = NULL;
		}

		/* save_rplmngはhvdev->rplmng として使用されるので解放しない。 */
		
	} else 	{

		/* エラーは発生したがホストの切り離しは発生したいない場合は回復しない。
		 * 回復しない場合はhvdev->rplmngの回復用に確保した領域を解放する。
		 */
		if(save_rplmng != NULL)	
		{
			kfree(save_rplmng);
			save_rplmng = NULL;
		}
	}	

err:

	/* パーティションの場合で先頭の管理領域を確保していた場合は解放する */
	if( hvdev->save_part_rplmng != NULL){
		kfree( hvdev->save_part_rplmng);
		hvdev->save_part_rplmng = NULL;
	}

	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CPY_ERR,
			&trc_data2, sizeof(trc_data2));
		return (-EFAULT);
	} else {
		return (0);
	}
/*P1020785 end*/
}

/*# ****************************************************************************
hvr_rplmng_header構造体の初期化処理

返り値
 なし

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
void hvr_repli_init_rplmng_header(
	struct hvr_rplmng_header *header_ptr)	/* i : 初期化するhvr_rplmng_header領域のアドレス */
{
	strncpy(header_ptr->identifier1, HVR_MNGHEADER_EYECATCH,
		sizeof(header_ptr->identifier1));
	strncpy(header_ptr->identifier2, HVR_MNGHEADER_EYECATCH,
		sizeof(header_ptr->identifier2));
	strncpy(header_ptr->version, HVR_VERSION,
		sizeof(header_ptr->version));
	
	header_ptr->table_sector = HVR_TABLE_SECTOR;
	header_ptr->mng_version  = HVR_MNG_VERSION;
	strncpy(header_ptr->version, HVR_VERSION,
		sizeof(header_ptr->version));

	return;
}

/*# ****************************************************************************
レプリケーション用ioctl関数のcreate処理

返り値
 RC_SUCCESS		正常終了
 RC_CR_REPLI_LU		異常終了：volがレプリケーション用擬似デバイスに組み込まれている
 RC_CR_DISABLE		異常終了：volが有効化されていない
 RC_ERROR		異常終了：volの管理領域I/Oバッファが存在しない
 RC_BUSY		異常終了：hvrR作成時のopen中エラー
 RC_ERROR		異常終了：hvrR作成時のエラー
 RC_EIO			異常終了：レプリケーション管理領域更新失敗
 RC_CR_REPLI_LIMIT	異常終了：デバイスの上限を超えている
 RC_CR_EUPDATE		異常終了：volのレプリケーション管理領域更新失敗
 RC_ENOMEM		異常終了：メモリ不足

ロック
 必須条件:	無し
 確保解放:	volのhvdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_repli_create_main(
	struct hvr_repli_create_arg *arg_ptr, 		/* i : ioctl引数領域の先頭アドレス */
	char *iobuf_ptr,				/* i : I/Oバッファアドレス */
	struct hvr_vol_device *vol0_device_ptr, 	/* i : devname0のvolのhvdevアドレス(またはNULL) */
	struct hvr_vol_device *vol1_device_ptr) 	/* i : devname1のvolのhvdevアドレス(またはNULL) */
{
	struct hvr_vol_device	*vol_device_ptr[HVR_RPL_MAX_DEV];	/*! volのhvdevアドレス*/
//	struct hvr_rinfo_vol	*rinfo_vol_ptr[HVR_RPL_MAX_DEV];	/*! volのレプリケーション情報構造体アドレス*/
//	sector_t		real_capacity[HVR_RPL_MAX_DEV];	/*! volの実容量 */
	struct hvr_rpl_device	*rpl_device_ptr;		/*! 作成した擬似デバイスのhrdevアドレス*/
	unsigned long long	io_lba[HVR_RPL_MAX_DEV];	/*! I/O領域の先頭LBA */
	struct hvr_rplmng	*rplmng_ptr;		/*! レプリケーション管理領域更新用バッファA面のアドレス */
	struct hvr_rplmng	*rplmngB_ptr;		/*! レプリケーション管理領域更新用バッファB面のアドレス */
	struct hvr_rplmng	*old_rplmng;		/*! バックアップ用レプリケーション管理テーブル */
	char			*wk_iobuf_ptr;		/*! I/Oバッファアドレスを進めるための内部ポインタ */
	struct hvr_rplmng	*rplmng_vol;		/*! hvr_vol_dev構造体内の管理領域バッファ */
	struct hvr_rpl_control_opt default_opt;		/*! 動作制御オプションのデフォルト値 */
	unsigned long int	irq;			/*! スピンロック用フラグ */
	int			rc;			/*! 呼出先関数のリターンコード */
	int			retcode;		/*! 本関数のリターンコード */
	int			i;			/*! ループカウンタ */
	struct timespec64	now_tv;			/*! レプリケーション管理領域更新時刻 */
	int			line_num;		/*! エラー発生行 */
	size_t			rpl_name_len;		/*! レプリケーション用擬似デバイス名の長さ */

	struct hvr_repli_config_single_arg	config_single_arg;
	struct hvr_repli_unconfig_single_arg	unconfig_single_arg;	/*P1020894*/
	struct hvr_host			*host;
	struct hvr_base			*base;
	struct hvr_connection		*conn;
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;
	unsigned long long	mng_lba;	/*! 管理領域のLBA                */
	char			vol_id[HVR_MAX_VOLUME_ID + 1];	/*P1010522*/

	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_dsm_cluster	*dsm_cluster;

	struct hvr_t_repli_mng_ioctl_err_create trc_data;
	int	remote_cfg;					/*P1020894*/
	enum hvr_cluster_stat	save_clst_stat;			/*P1021411*/



	vol_device_ptr[0] = vol0_device_ptr;
	vol_device_ptr[1] = vol1_device_ptr;
	ktime_get_real_ts64(&now_tv);
	rc = 0;
	retcode = 0;
	rpl_name_len = 0;
	remote_cfg = 0;					/*P1020894*/
	base = hvr_get_hvr_base();
	memset(vol_id, 0, HVR_MAX_VOLUME_ID + 1);	/*P1010522*/

	/* 動作制御オプションのデフォルト値の設定 */
	default_opt.self_recv    = HVR_RPL_SELF_RECV_DEFAULT;
	default_opt.self_recv_sz = HVR_RPL_SELF_RECV_SZ_DEFAULT;
	default_opt.diff_sync    = HVR_RPL_DIFF_SYNC_DEFAULT;
	default_opt.diff_thold   = HVR_RPL_DIFF_THOLD_DEFAULT;
	default_opt.auto_online  = HVR_RPL_AUTO_ONLINE_DEFAULT;
	default_opt.cfg_on_replica = HVR_RPL_CFG_ON_REPLICA_DEFAULT;
	memset(default_opt.reserve, 0, sizeof(default_opt.reserve));

	/* レプリケーション管理テーブルのバックアップ用の領域を確保 */
	old_rplmng = (struct hvr_rplmng *)kmalloc(
		sizeof(struct hvr_rplmng) * HVR_RPL_MAX_DEV, GFP_KERNEL);
	if (old_rplmng == NULL) {
		retcode  = RC_ENOMEM;
		line_num = __LINE__;

		goto err_unlocked_nonfree;
	}

	wk_iobuf_ptr = iobuf_ptr;
	for (i = 0; i < arg_ptr->vol_num; i++) {
		if (vol_device_ptr[i] == NULL) {
			retcode  = RC_ERROR;
			line_num = __LINE__;
			goto err_unlocked;
		}
		
		rplmng_ptr = (struct hvr_rplmng *)wk_iobuf_ptr;
		
		dsm_cluster = &base->dsm_table->dsm_cluster;
		/* cluster_lock(read) */
		rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
		if (rc != 0) {
			retcode  = RC_DSM_ERR;
			line_num = __LINE__;
			goto err_unlocked;
		}
		
		/* volが有効化されていなければエラーとする */
		if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
				vdev_dsm[vol_device_ptr[i]->dev_id].
				real_dev_status == ST_DISABLE) {

			hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);	/*P1010516*/
			retcode  = RC_CR_DISABLE;
			line_num = __LINE__;
			goto err_unlocked;
		}
		
		/* 管理領域開始位置、ボリュームIDを保存 */
		mng_lba = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
				vdev_dsm[vol_device_ptr[i]->dev_id].rplmng_lba;
		strncpy(vol_id,
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
			vdev_dsm[vol_device_ptr[i]->dev_id].serial_number,
			HVR_MAX_VOLUME_ID + 1);		/*P1010522*/

		save_clst_stat = 					/*P1021411*/
		    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;	/*P1021411*/

		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

		spin_lock_irqsave(&(vol_device_ptr[i]->hvdev_lock), irq);

		/* ph1:volが制御グループに属していればエラーとする */

		/* volに対して、hsdperfコマンド実行中であれば、
		 * エラーとする
		 */
		
		/* volを共有するホスト数が2以外であればエラーとする */
		/* volを共有するホストとの通信状態がReady以外であればエラーとする */
		/* volを共有するホストとの通信結果が不可であればエラーとする */

		/* volがレプリケーション用擬似デバイスに
		 * 組み込まれていればエラーとする
		 */
		if (vol_device_ptr[i]->hrdev != NULL) {
			spin_unlock_irqrestore(
				&(vol_device_ptr[i]->hvdev_lock), irq);
			retcode  = RC_CR_REPLI_VOL;
			line_num = __LINE__;
			goto err_unlocked;
		}

		/* volの管理領域I/Oバッファが存在しなければエラーとする */
		if (vol_device_ptr[i]->rpl_mng_rplcmnd == NULL) {
			spin_unlock_irqrestore(
				&(vol_device_ptr[i]->hvdev_lock), irq);
			retcode  = RC_ERROR;
			line_num = __LINE__;
			goto err_unlocked;
		}

		/* レプリケーション管理領域バッファの設定 */
		/* レプリケーション管理領域更新用バッファの初期化 */
		memset((void *)rplmng_ptr, 0, sizeof(struct hvr_rplmng));
		
		/* hvr_rplmng_header構造体の初期化 */
		hvr_repli_init_rplmng_header(&(rplmng_ptr->header_blk));
		
//		mng_off[i] = vol_device_ptr[i]->lu_cfg_value.repli_mng_offset;

		/* hvr_rplmng_config構造体の初期化 */
		strncpy(rplmng_ptr->config_blk.rpl_name,
			arg_ptr->repli_name,
			sizeof(rplmng_ptr->config_blk.rpl_name));
		
		if (vol_device_ptr[i] != NULL) {
			/* ホスト名とボリュームID,パーティションIDを格納する */
			strncpy(rplmng_ptr->config_blk.host_vol_name[0].host_name,
				arg_ptr->host_name,
				sizeof(rplmng_ptr->config_blk.host_vol_name[0].host_name));
			
			strncpy(rplmng_ptr->config_blk.host_vol_name[0].vol_id,
				vol_id,
				sizeof(rplmng_ptr->config_blk.host_vol_name[0].vol_id));
			rplmng_ptr->config_blk.host_vol_name[0].partition = 
				vol_device_ptr[i]->partition;

			/*  管理領域種別を格納 */
			if (vol_device_ptr[i]->device_type == HVR_DEVICE_TYPE_VOLUME) {
/*P1010532 begin*/
				rplmng_ptr->config_blk.device_or_partition = 
					HVR_MNG_KIND_DEVICE;
			} else {
				rplmng_ptr->config_blk.device_or_partition = 
					HVR_MNG_KIND_PARTITION;
			}
		}
/*P1010532 end*/

		/* 動作制御オプションの初期化(デフォルト値の設定) */
		memcpy(&rplmng_ptr->config_blk.control_opt,
			&default_opt,
			sizeof(struct hvr_rpl_control_opt));


		/*hvr_rplmng_state構造体の初期化*/
//		if (arg_ptr->vol_num > 1) {
//			rplmng_ptr->state_blk.nocopy_create_flag =
//				HVR_RPLMNG_2VOL_CREATE;
//		} else {
//			rplmng_ptr->state_blk.nocopy_create_flag =
//				HVR_RPLMNG_1VOL_CREATE;
//		}
		rplmng_ptr->state_blk.nocopy_create_flag = HVR_RPLMNG_1VOL_CREATE;
		rplmng_ptr->state_blk.all_data_unmatch_flag = HVR_RPL_UNMATCH_OFF;
		rplmng_ptr->state_blk.seqno = 0;

		memcpy((void *)&(rplmng_ptr->state_blk.update_time), 
		       (void *)&now_tv, sizeof(struct timespec64));
		rplmng_ptr->state_blk.rpl_status = HVR_RPL_STATE_SYNC; 

		if (vol_device_ptr[0] != NULL) {
			rplmng_ptr->state_blk.real_dev_status[0] =
				HVR_RPL_VOLSTATE_SYNC;
		}
//		if (vol_device_ptr[1] != NULL) {
//			rplmng_ptr->state_blk.real_dev_status[1] =
//				HVR_RPL_VOLSTATE_SYNC;
//		}
		rplmng_ptr->state_blk.rpl_id = i;

//		real_capacity[i] = vol_device_ptr[i]->lu_cfg_value.real_sectors;
//		io_lba[i] = vol_device_ptr[i]->rplmng_lba + HVR_RPLMNG_TBL_OFFSET;
		io_lba[i] = mng_lba;
		spin_unlock_irqrestore(&(vol_device_ptr[i]->hvdev_lock), irq);

		/* hvr_rplmng構造体をA面からB面へコピーする */
		rplmngB_ptr = rplmng_ptr;
		rplmngB_ptr++;
		memcpy((void *)rplmngB_ptr, (void *)rplmng_ptr, 
			sizeof(struct hvr_rplmng));
		rplmngB_ptr->state_blk.seqno++;

		/* 次のvol用にI/Oバッファのアドレスを進める */
//		wk_iobuf_ptr += (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM)
//			+ sizeof(struct hvr_dirty_record_area);
		wk_iobuf_ptr += (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);
	}

	/* volが2つ指定されている場合、容量が一致しなければエラーとする */
//	if (arg_ptr->vol_num > 1) {
//		if (real_capacity[0] != real_capacity[1]) {
//			retcode  = RC_ERROR; 
//			line_num = __LINE__;
//			goto err_unlocked;
//		}
		
		/* -n指定がある場合はエラー */
//		if (arg_ptr->next_valid == HVR_TRUE) {
//			retcode = RC_ERROR;
//			line_num = __LINE__;
//			goto err_unlocked;
//		}

		/* 管理領域の種類が一致しなければエラー */
//		if (rootfs_sdm[0] != rootfs_sdm[1]) {
//			retcode = RC_MNG_TYPE;
//			line_num = __LINE__;
//			goto err_unlocked;
//		}
		
		/* 管理領域のオフセットが一致しなければエラー */
//		if (mng_off[0] != mng_off[1]) {
//			retcode = RC_MNG_OFFSET;
//			line_num = __LINE__;
//			goto err_unlocked;
//		}
//
//	}

	/* hvr_rinfo_vol構造体内の管理領域バッファを設定する */
	/* 管理領域更新用に設定済みのバッファのB面をコピーする */
	rplmng_ptr = (struct hvr_rplmng *)iobuf_ptr;
	rplmng_ptr++;	/* 管理領域バッファに設定するのは、B面の内容 */
	
	/* wk_iobuf_ptrにはB面の先頭アドレスを退避しておく */
	wk_iobuf_ptr = (char *)rplmng_ptr;
	for (i = 0; i < arg_ptr->vol_num; i++) {
		rplmng_ptr = (struct hvr_rplmng *)wk_iobuf_ptr;

		spin_lock_irqsave(&(vol_device_ptr[i]->hvdev_lock), irq);
		rplmng_vol = vol_device_ptr[i]->rplmng;
		/* 管理領域の内容をバックアップする */
		memcpy(&old_rplmng[i], rplmng_vol, sizeof(struct hvr_rplmng));

		memcpy(rplmng_vol, rplmng_ptr, sizeof(struct hvr_rplmng));
		spin_unlock_irqrestore(&(vol_device_ptr[i]->hvdev_lock), irq);

		/* 次のvol用に管理領域のアドレスを進める */
//		wk_iobuf_ptr += (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM)
//			+ sizeof(struct hvr_dirty_record_area);
		wk_iobuf_ptr += (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);
	}

	/* レプリケーション用擬似デバイスを作成する */
	rpl_name_len = strlen(arg_ptr->repli_name);
//	rpl_device_ptr = hvr_create_rpl_device(arg_ptr->repli_name,
//				rpl_name_len,
//				vol0_device_ptr, 
//				vol1_device_ptr,
//				iobuf_ptr);
	
//	if (rpl_device_ptr == NULL) {
//		retcode  = RC_ERROR;
//		line_num = __LINE__;
//			pr_err("hvr_repli_create_main err = 6\n");
//		goto err_recvrplmng;
//	}
//	switch (rc) {
//	case -HVR_CFG_BUSY_LU_OF_REPLI:
//		/* open中エラー */
//		retcode  =  RC_BUSY;
//		line_num = __LINE__;
//		goto err_recvrplmng;
//		break;
//		
//	case -HVR_CFG_BELONG_CGP:	
//		/* アクセス制御グループに属している */
//		retcode  =  RC_ACCCTL_BUSY;
//		line_num = __LINE__;
//		goto err_recvrplmng;
//		break;
//		
//	case -HVR_CFG_PERF_EXEC_LU_OF_REPLI:
//		/* sdR0、またはsdR1に対して、hsdperfコマンド
//		 * 実行中である
//		 */
//		retcode  =  RC_PERF_BUSY_OF_LU;
//		line_num = __LINE__;
//		goto err_recvrplmng;
//		break;
//		
//	case -HVR_CFG_DEVICE_NUM_LIMIT:
//	  	/* デバイス数の上限を超えている */
//	  	retcode  = RC_CR_REPLI_LIMIT;
//	  	line_num = __LINE__;
//	  	goto err_recvrplmng;
//	  	break;
//
//	case -EIO:
//	  	/* I/Oエラーが発生 */
//	  	retcode  = RC_EIO;
//	  	line_num = __LINE__;
//	  	goto err_recvrplmng;
//	  	break;
//
//	case -ENOMEM:
//	  	/* メモリ不足 */
//	  	retcode  = RC_ENOMEM;
//	  	line_num = __LINE__;
//	  	goto err_recvrplmng;
//	  	break;
//
//	case 0:
//		break;
//	  	
//	default:
//		/* その他のエラー */
//		retcode  = RC_ERROR;
//		line_num = __LINE__;
//		goto err_recvrplmng;
//	}
	retcode = RC_SUCCESS;

	/* volのレプリケーション管理領域を更新する */
	wk_iobuf_ptr = iobuf_ptr;
	for (i = 0; i < arg_ptr->vol_num; i++) {
		rplmng_ptr = (struct hvr_rplmng *)wk_iobuf_ptr;
		
		if (vol_device_ptr[i] != NULL) {
			if (vol_device_ptr[i]->type == HVR_VOL_TYPE_LOCAL) {
				rc = hvr_ioctl_rpl_mng_io(
					vol_device_ptr[i],
					io_lba[i] + HVR_RPLMNG_TBL_OFFSET, 
					(char *)rplmng_ptr,
					sizeof(struct hvr_rplmng) 
						* HVR_MNGAREA_NUM,
					DMA_TO_DEVICE, 0);
				if (rc != RC_SUCCESS) {
					retcode  = RC_CR_EUPDATE;
					line_num = __LINE__;
					goto err_unlocked;

				}
			} else {
				/*ph0ではここにはこない*/
				/*リモート側のEBSの管理領域更新*/
			}
/*P1020726 begin*/
			rc = hvr_clear_rplmng_area(
				vol_device_ptr[i],			/*P1020808*/
				HVR_CLEAR_DIRTY | 			/*P1020808*/
				HVR_CLEAR_BITMAP | 			/*P1020808*/
				HVR_CLEAR_PAD, 				/*P1020808*/
				io_lba[i]);				/*P1020808*/
			if (rc != RC_SUCCESS) {
				retcode  = RC_CR_EUPDATE;
				line_num = __LINE__;
				goto err_unlocked;
			}
/*P1020726 end*/
		}
		/* 次のvol用に管理領域のアドレスを進める */
		wk_iobuf_ptr += (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);
	}
	
	/* レプリケーションデバイスを構成する */
	rpl_device_ptr = hvr_config_rpl_device(vol0_device_ptr, vol1_device_ptr);
	if (rpl_device_ptr == NULL) {
		retcode  = RC_ERROR;
		line_num = __LINE__;
		goto err_recvrplmng;
	}
	
	/* レプリケーション擬似でデバイスの状態を設定する */
	if (vol0_device_ptr != NULL) {
		/* rpl_dev_lock(write) */
		dsm_rdev = &base->dsm_table->dsm_rdev[rpl_device_ptr->id];

		rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
		if (rc != 0) {
			retcode  = RC_DSM_ERR;		/*P1020936*/
			line_num = __LINE__;
			goto err_recvrplmng;
		}
		
/*P1020801 begin*/
		/* グローバル面をローカル面にコピーする */
		memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
			&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
			sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
		
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[vol0_device_ptr->rpl_id] =
			HVR_RPL_VOLSTATE_SYNC;
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_count++;
		/* updateする */
		dsm_rdev->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
			retcode  = RC_DSM_ERR;		/*P1020936*/
			line_num = __LINE__;
			goto err_recvrplmng;
		}
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
	
	}
	
	/* ph1:2EBS指定のcreateサポート時に必要 */
//	if (vol1_device_ptr != NULL) {
//		rpl_device_ptr->rinfo.real_dev_status[vol1_device_ptr->rpl_id] =
//			HVR_RPL_VOLSTATE_SYNC;
//	}

	/* クラスタの状態がReadyの場合
	 * リモート側へ擬似デバイスの構成要求を発行する
	 */								/*P1021411*/
	if (save_clst_stat == HVR_CLST_STAT_READY) {			/*P1021411*/
		/* ioctl用の構造体をゼロクリアする */			/*P1010114*/
		memset(&config_single_arg, 0, 				/*P1010114*/
			sizeof(struct hvr_repli_config_single_arg));	/*P1010114*/
		
		/* リモートのホストへconfig要求を出す */
		
		
		/* ph0はsecondaryしかない前提でsecへconfig要求出す */
		host = &base->self_host;
		dsm_rdev = &base->dsm_table->dsm_rdev[rpl_device_ptr->id];
		
		for (i = 0; i < HVR_MAX_CONNECTION; i++) {
			conn = host->connections[i];
			if ((conn != NULL) &&
			    (strncmp(conn->r_host->hostname, 
					host->hostname,
					HVR_MAX_HOSTNAME) != 0)) {
				break;
			}
		}
		
		strncpy(config_single_arg.alias1, 
			vol0_device_ptr->alias, 
			HVR_MAX_ALIASNAME);
		strncpy(config_single_arg.rpl_name, 
			vol0_device_ptr->hrdev->devname, 
			HVR_MAX_REPLI_DEVICENAME);
		config_single_arg.rpl_capacity = get_capacity(vol0_device_ptr->rq->disk);
		config_single_arg.rdev_id = rpl_device_ptr->id;
		
		if (vol0_device_ptr != NULL) {
			memcpy(&config_single_arg.rplmng1,
			       vol0_device_ptr->rplmng,
			       sizeof(struct hvr_rplmng));
		}
		if (vol1_device_ptr != NULL) {
			memcpy(&config_single_arg.rplmng2,
			       vol1_device_ptr->rplmng,
			       sizeof(struct hvr_rplmng));
		}
		ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL, 
					      HVR_PKT_STYPE_CONFIG, 
					      HVR_PKT_SSTYPE_NONE, 
					      HVR_PKT_TYPE_REQ);
		ope_mng = hvr_tcp_create_sendmng(conn, ope_type, 
						 &config_single_arg, 
						 sizeof(struct hvr_repli_config_single_arg), 
						 hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
		if (IS_ERR(ope_mng)) {
			retcode  = RC_ENOMEM;
			line_num = __LINE__;
			goto err_recvrplmng;
		}
/*P1020892 end*/
		rc = hvr_tcp_send_operation_wait(ope_mng);

/*P0000008 begin */
		switch (rc) {
		case 0:
			if (ope_mng->result == 0) {
				retcode = 0;
			} else {
				retcode = RC_EIO;
			}
			break;
		case -ENOMEM:
			retcode  = RC_ENOMEM;
			break;
		default:
			retcode  = RC_ERROR;
			break;
		}
		hvr_tcp_destroy_sendmng(ope_mng);

		if (retcode != 0) {
/*P0000008 end */
			line_num = __LINE__;
			/* リターン情報の設定 */
			goto err_recvrplmng;
		}
	}							/*P1021411*/
	/* 擬似デバイスが作成できたので仮想共有メモリを更新する。 */
	/* rpl_dev_lock(write) */
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		retcode  = RC_DSM_ERR;		/*P1020936*/
		line_num = __LINE__;
		remote_cfg = 1;					/*P1020894*/
		goto err_recvrplmng;
	}
	
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
	
	/* 自身のローカル面を更新する */
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_status = HVR_RPL_STATE_SYNC;
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[vol0_device_ptr->rpl_id] =
			HVR_RPL_VOLSTATE_SYNC;
	strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].devname,
		arg_ptr->repli_name,
		HVR_MAX_REPLI_DEVICENAME);
	
	/* updateする */
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		retcode  = RC_DSM_ERR;		/*P1020936*/
		line_num = __LINE__;
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		remote_cfg = 1;					/*P1020894*/
		goto err_recvrplmng;
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

	kfree(old_rplmng);

	return (retcode);

err_recvrplmng:
	/* レプリケーション管理テーブルの復元 */
	wk_iobuf_ptr = (char *)old_rplmng;			/*P1020894*/
	for (i = 0; i < arg_ptr->vol_num; i++) {
		spin_lock_irqsave(&(vol_device_ptr[i]->hvdev_lock), irq);
		memcpy(vol_device_ptr[i]->rplmng, &old_rplmng[i],
			sizeof(struct hvr_rplmng));
		spin_unlock_irqrestore(&(vol_device_ptr[i]->hvdev_lock), irq);
/*P1020894 begin*/
		/* 書き換えたEBS上の管理領域を戻す */
		rc = hvr_ioctl_rpl_mng_io(
			vol_device_ptr[i],
			io_lba[i] + HVR_RPLMNG_TBL_OFFSET,
			wk_iobuf_ptr,
			sizeof(struct hvr_rplmng) 
				* HVR_MNGAREA_NUM,
			DMA_TO_DEVICE, 0);
		if (rc != RC_SUCCESS) {
			retcode = RC_CR_UNCFG_ERR;
			goto err_unlocked;
		}
		wk_iobuf_ptr += (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);
	}
	
	/* 相手ホストで擬似デバイス構成済みの場合は相手ホストに削除要求する */
	if ((remote_cfg == 1) && 				/*P1021411*/
	    (save_clst_stat == HVR_CLST_STAT_READY)) {		/*P1021411*/
		for (i = 0; i < HVR_MAX_CONNECTION; i++) {
			conn = host->connections[i];
			if ((conn != NULL) &&
			    (strncmp(conn->r_host->hostname, 
					host->hostname,
					HVR_MAX_HOSTNAME) != 0)) {
				break;
			}
		}
		/* 削除する擬似デバイス名を格納する */
		memset(&unconfig_single_arg, 0, 
			sizeof(struct hvr_repli_unconfig_single_arg));
	
		strncpy(unconfig_single_arg.rpl_name,
			arg_ptr->repli_name,
			sizeof(unconfig_single_arg.rpl_name));
	
		ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL,
				HVR_PKT_STYPE_UNCONFIG,
				HVR_PKT_SSTYPE_NONE,
				HVR_PKT_TYPE_REQ);
		ope_mng = hvr_tcp_create_sendmng(conn,
				ope_type,
				&unconfig_single_arg,
				sizeof(struct hvr_repli_unconfig_single_arg),
				hvr_tcp_send_operation_wait_callback);
		if (IS_ERR(ope_mng)) {
			retcode = RC_CR_UNCFG_ERR;
			goto err_unlocked;
		}
		rc = hvr_tcp_send_operation_wait(ope_mng);
		
		if (rc != 0 ||
		    ope_mng->result != 0 ){
			retcode = RC_CR_UNCFG_ERR;
		}
		hvr_tcp_destroy_sendmng(ope_mng);

		if (retcode == RC_CR_UNCFG_ERR) {
			goto err_unlocked;
		}
	}
	
	/* pri側の擬似デバイスが構成済みの場合は削除する */
	if (rpl_device_ptr != NULL) {
		rc = hvr_unconfig_rpl_device(rpl_device_ptr);
		if (rc != 0) {
			retcode = RC_CR_UNCFG_ERR;
		}
	}
/*P1020894 end*/

err_unlocked:
	kfree(old_rplmng);

err_unlocked_nonfree:
	arg_ptr->rc       = retcode;

	trc_data.line_num = line_num;
	trc_data.rc       = arg_ptr->rc;
	trc_data.hvdev0     = vol0_device_ptr;
	trc_data.hvdev1     = vol1_device_ptr;

	hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_MNG_IOCTL_ERR_CREATE,
		&trc_data, sizeof(trc_data));

	return (retcode);
}

/*P1020852 begin*/
/*# ****************************************************************************
レプリケーション用ioctl関数のcreate処理(2ボリューム対応版)

返り値
 RC_SUCCESS		正常終了
 RC_CR_REPLI_LU		異常終了：volがレプリケーション用擬似デバイスに組み込まれている
 RC_CR_DISABLE		異常終了：volが有効化されていない
 RC_MNG_OFFSET		異常終了：管理領域の開始位置が異なる	*P1020878*
 RC_ERROR		異常終了：volの管理領域I/Oバッファが存在しない
 RC_BUSY		異常終了：hvrR作成時のopen中エラー
 RC_ERROR		異常終了：hvrR作成時のエラー
 RC_EIO			異常終了：レプリケーション管理領域更新失敗
 RC_CR_REPLI_LIMIT	異常終了：デバイスの上限を超えている
 RC_CR_EUPDATE		異常終了：volのレプリケーション管理領域更新失敗
 RC_ENOMEM		異常終了：メモリ不足

ロック
 必須条件:	無し
 確保解放:	volのhvdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 vol0_device_ptrは本関数を実行するホストに接続されたボリュームであること
*******************************************************************************/
int hvr_repli_create_main_2vol(
	struct hvr_repli_create_arg *arg_ptr, 		/* i : ioctl引数領域の先頭アドレス */
	char *iobuf_ptr,				/* i : I/Oバッファアドレス */
	struct hvr_vol_device *vol0_device_ptr, 	/* i : devname0のvolのhvdevアドレス */
	struct hvr_vol_device *vol1_device_ptr) 	/* i : devname1のvolのhvdevアドレス */
{
	struct hvr_vol_device	*vol_device_ptr[HVR_RPL_MAX_DEV];	/*! volのhvdevアドレス*/
	struct hvr_rpl_device	*rpl_device_ptr;		/*! 作成した擬似デバイスのhrdevアドレス*/
	unsigned long long	io_lba[HVR_RPL_MAX_DEV];	/*! I/O領域の先頭LBA */
	struct hvr_rplmng	*rplmng_ptr;		/*! レプリケーション管理領域更新用バッファA面のアドレス */
	struct hvr_rplmng	*rplmngB_ptr;		/*! レプリケーション管理領域更新用バッファB面のアドレス */
	struct hvr_rplmng	*old_rplmng;		/*! バックアップ用レプリケーション管理テーブル */
	char			*wk_iobuf_ptr;		/*! I/Oバッファアドレスを進めるための内部ポインタ */
	struct hvr_rplmng	*rplmng_vol;		/*! hvr_vol_dev構造体内の管理領域バッファ */
	struct hvr_rpl_control_opt default_opt;		/*! 動作制御オプションのデフォルト値 */
	unsigned long int	irq;			/*! スピンロック用フラグ */
	int			rc;			/*! 呼出先関数のリターンコード */
	int			retcode;		/*! 本関数のリターンコード */
	int			i;			/*! ループカウンタ */
	struct timespec64	now_tv;			/*! レプリケーション管理領域更新時刻 */
	int			line_num;		/*! エラー発生行 */
	size_t			rpl_name_len;		/*! レプリケーション用擬似デバイス名の長さ */

	struct hvr_repli_config_single_arg	config_single_arg;
	struct hvr_repli_unconfig_single_arg	unconfig_single_arg;	/*P1020894*/
	struct hvr_host			*host;
	struct hvr_base			*base;
	struct hvr_connection		*conn;
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;
	unsigned long long	mng_lba0;			/*devname0のvdevの管理領域のLBA */
	unsigned long long	mng_lba1;			/*devname1のvdevの管理領域のLBA */
	char			vol_id0[HVR_MAX_VOLUME_ID + 1];	/*devname0のvdevのシリアルID*/
	char			vol_id1[HVR_MAX_VOLUME_ID + 1];	/*devname1のvdevのシリアルID*/
	enum hvr_device_type	create_device_type;		/*create時に構成するvdevの種類 */
	unsigned long long	cmp_vdev_real_sectors;		/*create時に構成するvdevの容量一致比較用*/

	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_dsm_cluster	*dsm_cluster;

	struct hvr_t_repli_mng_ioctl_err_create trc_data;
	int	remote_cfg;					/*P1020894*/


	vol_device_ptr[0] = vol0_device_ptr;
	vol_device_ptr[1] = vol1_device_ptr;
	ktime_get_real_ts64(&now_tv);
	rc = 0;
	retcode = 0;
	rpl_name_len = 0;
	mng_lba0 = 0;
	mng_lba1 = 0;
	remote_cfg = 0;						/*P1020894*/
	memset(vol_id0, 0, HVR_MAX_VOLUME_ID + 1);
	memset(vol_id1, 0, HVR_MAX_VOLUME_ID + 1);
	create_device_type = HVR_DEVICE_TYPE_NONE;
	cmp_vdev_real_sectors = 0;

	base = hvr_get_hvr_base();


	/* 動作制御オプションのデフォルト値の設定 */
	default_opt.self_recv    = HVR_RPL_SELF_RECV_DEFAULT;
	default_opt.self_recv_sz = HVR_RPL_SELF_RECV_SZ_DEFAULT;
	default_opt.diff_sync    = HVR_RPL_DIFF_SYNC_DEFAULT;
	default_opt.diff_thold   = HVR_RPL_DIFF_THOLD_DEFAULT;
	default_opt.auto_online  = HVR_RPL_AUTO_ONLINE_DEFAULT;
	default_opt.cfg_on_replica = HVR_RPL_CFG_ON_REPLICA_DEFAULT;
	memset(default_opt.reserve, 0, sizeof(default_opt.reserve));

	/* レプリケーション管理テーブルのバックアップ用の領域を確保 */
	old_rplmng = (struct hvr_rplmng *)kmalloc(
		sizeof(struct hvr_rplmng) * HVR_RPL_MAX_DEV, GFP_KERNEL);
	if (old_rplmng == NULL) {
		retcode  = RC_ENOMEM;
		line_num = __LINE__;

		goto err_unlocked_nonfree;
	}

	wk_iobuf_ptr = iobuf_ptr;


	dsm_cluster = &base->dsm_table->dsm_cluster;
	/* cluster_lock(read) */
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		goto err_unlocked;
	}

	/* 擬似デバイスを構成するvdevのエラーチェック */
	for (i = 0; i < arg_ptr->vol_num; i++) {
		/* 引数のvdevがNULLでれればエラー  */
		if (vol_device_ptr[i] == NULL) {
			hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
			retcode  = RC_DSM_ERR;		/*P1020936*/
			line_num = __LINE__;
			goto err_unlocked;
		}
		/* volが有効化されていなければエラー */
		if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vol_device_ptr[i]->dev_id].real_dev_status == ST_DISABLE) {
			hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
			retcode  = RC_CR_DISABLE;
			line_num = __LINE__;
			goto err_unlocked;
		}
	}

	/*2ボリューム指定時のみの比較処理*/
	if (arg_ptr->vol_num > 1) {
		/* デバイスの種類が一致していない場合はエラー */
		if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vol_device_ptr[0]->dev_id].device_type !=
		    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vol_device_ptr[1]->dev_id].device_type) {
			hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
			retcode  = RC_VOL_TYPE;
			line_num = __LINE__;
			goto err_unlocked;
		}
		
/*P1020878 begin*/
		/* 管理領域の開始位置が一致していない場合はエラー */
		if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vol_device_ptr[0]->dev_id].rplmng_lba !=
		    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vol_device_ptr[1]->dev_id].rplmng_lba) {
			hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
			retcode  = RC_MNG_OFFSET;
			line_num = __LINE__;
			goto err_unlocked;
		}
/*P1020878 end*/
		
		/* 容量が一致していない場合はエラー */
		if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vol_device_ptr[0]->dev_id].vdev_real_sectors !=
		    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vol_device_ptr[1]->dev_id].vdev_real_sectors) {
			hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
			retcode  = RC_CR_SIZE;				/*P1020874*/
			line_num = __LINE__;
			goto err_unlocked;
		}
		
		/* パーティションの場合は構成しようとしている
		 * パーティションの状態が一致しているかを比較する */
		if (vol_device_ptr[0]->device_type == HVR_DEVICE_TYPE_PARTITION) {
			/* パーティション番号が一致しているか */
			if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vol_device_ptr[0]->dev_id].partition !=
			    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vol_device_ptr[1]->dev_id].partition) {
				hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
				retcode = RC_PART_NUM;
				line_num = __LINE__;
				goto err_unlocked;
			}
			/*パーティションの開始位置が一致しているか*/
			if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vol_device_ptr[0]->dev_id].part_sec_start !=
			    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vol_device_ptr[1]->dev_id].part_sec_start) {
				hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
				retcode  = RC_PART_OFFSET;			/*P1020970*/
				line_num = __LINE__;
				goto err_unlocked;
			}
			/*パーティションのサイズが一致しているか*/
			if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vol_device_ptr[0]->dev_id].part_sec_size !=
			    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vol_device_ptr[1]->dev_id].part_sec_size) {
				hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
				retcode  = RC_PART_SIZE;
				line_num = __LINE__;
				goto err_unlocked;
			}
		}
	}

	/* 管理領域開始位置とボリュームIDとボリュームの種類を保存する */
	if (vol_device_ptr[0] != NULL) {
		mng_lba0 = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vol_device_ptr[0]->dev_id].rplmng_lba;
		strncpy(vol_id0,
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vol_device_ptr[0]->dev_id].serial_number,
			HVR_MAX_VOLUME_ID + 1);
		create_device_type = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vol_device_ptr[0]->dev_id].device_type;
	}
	if (vol_device_ptr[1] != NULL) {
		mng_lba1 = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vol_device_ptr[1]->dev_id].rplmng_lba;
		strncpy(vol_id1,
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vol_device_ptr[1]->dev_id].serial_number,
			HVR_MAX_VOLUME_ID + 1);
	}
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

	io_lba[0] = mng_lba0;	/*vol_device_ptr[0]のvdevの管理領域のLBA*/
	io_lba[1] = mng_lba1;	/*vol_device_ptr[1]のvdevの管理領域のLBA*/


	/* 書き込む管理領域の設定処理 */
	for (i = 0; i < arg_ptr->vol_num; i++) {
		rplmng_ptr = (struct hvr_rplmng *)wk_iobuf_ptr;

		spin_lock_irqsave(&(vol_device_ptr[i]->hvdev_lock), irq);

/*P1020868 begin*/
		/* volがレプリケーション用擬似デバイスに
		 * 組み込まれていればエラーとする
		 */
		if (vol_device_ptr[i]->hrdev != NULL) {
			spin_unlock_irqrestore(&(vol_device_ptr[i]->hvdev_lock), irq);
			retcode  = RC_CR_REPLI_VOL;
			line_num = __LINE__;
			goto err_unlocked;
		}
/*P1020868 end*/

		/* レプリケーション管理領域バッファの設定 */
		/* レプリケーション管理領域更新用バッファの初期化 */
		memset((void *)rplmng_ptr, 0, sizeof(struct hvr_rplmng));

		/* hvr_rplmng_header構造体の初期化 */
		hvr_repli_init_rplmng_header(&(rplmng_ptr->header_blk));

		/* hvr_rplmng_config構造体の初期化 */
		strncpy(rplmng_ptr->config_blk.rpl_name,
			arg_ptr->repli_name,
			sizeof(rplmng_ptr->config_blk.rpl_name));

		/* ホスト名とボリュームID,パーティションIDを格納する */
		if (vol_device_ptr[0] != NULL) {
			strncpy(rplmng_ptr->config_blk.host_vol_name[0].host_name,
				arg_ptr->host_name,
				sizeof(rplmng_ptr->config_blk.host_vol_name[0].host_name));
			strncpy(rplmng_ptr->config_blk.host_vol_name[0].vol_id,
				vol_id0,
				sizeof(rplmng_ptr->config_blk.host_vol_name[0].vol_id));
			rplmng_ptr->config_blk.host_vol_name[0].partition = 
				vol_device_ptr[0]->partition;
		}
		if (vol_device_ptr[1] != NULL) {
			strncpy(rplmng_ptr->config_blk.host_vol_name[1].host_name,
				arg_ptr->host_name1,
				sizeof(rplmng_ptr->config_blk.host_vol_name[1].host_name));
			strncpy(rplmng_ptr->config_blk.host_vol_name[1].vol_id,
				vol_id1,
				sizeof(rplmng_ptr->config_blk.host_vol_name[1].vol_id));
			rplmng_ptr->config_blk.host_vol_name[1].partition = 
				vol_device_ptr[1]->partition;
		}
		/*  管理領域種別を格納 */
		if (create_device_type == HVR_DEVICE_TYPE_VOLUME) {
			rplmng_ptr->config_blk.device_or_partition = HVR_MNG_KIND_DEVICE;
		} else {
			rplmng_ptr->config_blk.device_or_partition = HVR_MNG_KIND_PARTITION;
		}

		/* 動作制御オプションの初期化(デフォルト値の設定) */
		memcpy(&rplmng_ptr->config_blk.control_opt,
			&default_opt,
			sizeof(struct hvr_rpl_control_opt));

		/*hvr_rplmng_state構造体の初期化*/
		if (arg_ptr->vol_num > 1) {
			rplmng_ptr->state_blk.nocopy_create_flag = HVR_RPLMNG_2VOL_CREATE;
		} else {
			rplmng_ptr->state_blk.nocopy_create_flag = HVR_RPLMNG_1VOL_CREATE;
		}
		/*2vol指定でcreateする場合でもsync状態にするためUNMATCH_OFFを設定*/
		rplmng_ptr->state_blk.all_data_unmatch_flag = HVR_RPL_UNMATCH_OFF;
		rplmng_ptr->state_blk.seqno = 0;

		memcpy((void *)&(rplmng_ptr->state_blk.update_time), 
		       (void *)&now_tv, sizeof(struct timespec64));
		rplmng_ptr->state_blk.rpl_status = HVR_RPL_STATE_SYNC; 

		if (vol_device_ptr[0] != NULL) {
			rplmng_ptr->state_blk.real_dev_status[0] = HVR_RPL_VOLSTATE_SYNC;
		}
		if (vol_device_ptr[1] != NULL) {
			rplmng_ptr->state_blk.real_dev_status[1] = HVR_RPL_VOLSTATE_SYNC;
		}
		rplmng_ptr->state_blk.rpl_id = i;

		spin_unlock_irqrestore(&(vol_device_ptr[i]->hvdev_lock), irq);

		/* hvr_rplmng構造体をA面からB面へコピーする */
		rplmngB_ptr = rplmng_ptr;
		rplmngB_ptr++;
		memcpy((void *)rplmngB_ptr, (void *)rplmng_ptr, 
			sizeof(struct hvr_rplmng));
		rplmngB_ptr->state_blk.seqno++;

		/* 次のvol用にI/Oバッファのアドレスを進める */
		wk_iobuf_ptr += (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);
	}

	/* hvr_rinfo_vol構造体内の管理領域バッファを設定する */
	/* 管理領域更新用に設定済みのバッファのB面をコピーする */
	rplmng_ptr = (struct hvr_rplmng *)iobuf_ptr;
	rplmng_ptr++;	/* 管理領域バッファに設定するのは、B面の内容 */
	
	/* wk_iobuf_ptrにはB面の先頭アドレスを退避しておく */
	wk_iobuf_ptr = (char *)rplmng_ptr;
	for (i = 0; i < arg_ptr->vol_num; i++) {
		rplmng_ptr = (struct hvr_rplmng *)wk_iobuf_ptr;

		spin_lock_irqsave(&(vol_device_ptr[i]->hvdev_lock), irq);
		rplmng_vol = vol_device_ptr[i]->rplmng;
		/* 管理領域の内容をバックアップする */
		memcpy(&old_rplmng[i], rplmng_vol, sizeof(struct hvr_rplmng));

		memcpy(rplmng_vol, rplmng_ptr, sizeof(struct hvr_rplmng));
		spin_unlock_irqrestore(&(vol_device_ptr[i]->hvdev_lock), irq);

		/* 次のvol用に管理領域のアドレスを進める */
		wk_iobuf_ptr += (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);
	}

	/* レプリケーション用擬似デバイスを作成する */
	rpl_name_len = strlen(arg_ptr->repli_name);
	retcode = RC_SUCCESS;

	/* volのレプリケーション管理領域を更新する */
	wk_iobuf_ptr = iobuf_ptr;
	for (i = 0; i < arg_ptr->vol_num; i++) {
		rplmng_ptr = (struct hvr_rplmng *)wk_iobuf_ptr;
		
		if (vol_device_ptr[i] != NULL) {
			/* 管理領域(A面とB面)の書き込み */
			rc = hvr_ioctl_rpl_mng_io(
				vol_device_ptr[i],
				io_lba[i] + HVR_RPLMNG_TBL_OFFSET, 
				(char *)rplmng_ptr,
				sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM,
				DMA_TO_DEVICE,
				0);
			if (rc != RC_SUCCESS) {
				retcode  = RC_CR_EUPDATE;
				line_num = __LINE__;
				goto err_unlocked;
			}

			rc = hvr_clear_rplmng_area(
				vol_device_ptr[i],
				HVR_CLEAR_DIRTY |
				HVR_CLEAR_BITMAP |
				HVR_CLEAR_PAD,
				io_lba[i]);
			if (rc != RC_SUCCESS) {
				retcode  = RC_CR_EUPDATE;
				line_num = __LINE__;
				goto err_unlocked;
			}
		}
		/* 次のvol用に管理領域のアドレスを進める */
		wk_iobuf_ptr += (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);
	}
	
	/* レプリケーションデバイスを構成する */
	rpl_device_ptr = hvr_config_rpl_device(vol0_device_ptr, vol1_device_ptr);
	if (rpl_device_ptr == NULL) {
		retcode  = RC_ERROR;
		line_num = __LINE__;
		goto err_recvrplmng;
	}
	
	/* レプリケーション擬似でデバイスの状態を設定する */
	if (vol0_device_ptr != NULL) {
		/* rpl_dev_lock(write) */
		dsm_rdev = &base->dsm_table->dsm_rdev[rpl_device_ptr->id];

		rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
		if (rc != 0) {
			retcode  = RC_DSM_ERR;		/*P1020936*/
			line_num = __LINE__;
			goto err_recvrplmng;
		}
		
/*P1020801 begin*/
		/* グローバル面をローカル面にコピーする */
		memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
			&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
			sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
		
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[vol0_device_ptr->rpl_id] = HVR_RPL_VOLSTATE_SYNC;
		if (vol1_device_ptr != NULL) {
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[vol1_device_ptr->rpl_id] = HVR_RPL_VOLSTATE_SYNC;
		}
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_count = arg_ptr->vol_num;
		/* updateする */
		dsm_rdev->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
			retcode  = RC_DSM_ERR;		/*P1020936*/
			line_num = __LINE__;
			goto err_recvrplmng;
		}
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
	}

	/* リモートのホストへconfig要求を出す */
	host = &base->self_host;
	dsm_rdev = &base->dsm_table->dsm_rdev[rpl_device_ptr->id];

	/* 2ホスト構成前提の関数を呼び出しているため、
	 * 4ホスト構成対応の際は他の関数を使用すること */
	conn = hvr_get_connection_to_remote_2host();
	if (conn == NULL) {
		retcode  = RC_ERROR;
		line_num = __LINE__;
		goto err_recvrplmng;
	}

	/* ioctl用の構造体をゼロクリアする */
	memset(&config_single_arg, 0, sizeof(struct hvr_repli_config_single_arg));

	strncpy(config_single_arg.alias1, 
		vol0_device_ptr->alias, 
		HVR_MAX_ALIASNAME);
	if (vol1_device_ptr != NULL) {
		strncpy(config_single_arg.alias2,
			vol1_device_ptr->alias, 
			HVR_MAX_ALIASNAME);
	}
	strncpy(config_single_arg.rpl_name, 
		vol0_device_ptr->hrdev->devname, 
		HVR_MAX_REPLI_DEVICENAME);
	config_single_arg.rpl_capacity = get_capacity(vol0_device_ptr->rq->disk);
	config_single_arg.rdev_id = rpl_device_ptr->id;
	
	if (vol0_device_ptr != NULL) {
		memcpy(&config_single_arg.rplmng1,
		       vol0_device_ptr->rplmng,
		       sizeof(struct hvr_rplmng));
	}
	if (vol1_device_ptr != NULL) {
		memcpy(&config_single_arg.rplmng2,
		       vol1_device_ptr->rplmng,
		       sizeof(struct hvr_rplmng));
	}
	ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL, HVR_PKT_STYPE_CONFIG, HVR_PKT_SSTYPE_NONE, HVR_PKT_TYPE_REQ);
	ope_mng = hvr_tcp_create_sendmng(conn, ope_type, &config_single_arg, sizeof(struct hvr_repli_config_single_arg), hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
	if (IS_ERR(ope_mng)) {
		retcode  = RC_ENOMEM;
		line_num = __LINE__;
		goto err_recvrplmng;
	}
/*P1020892 end*/
	rc = hvr_tcp_send_operation_wait(ope_mng);
	switch (rc) {
	case 0:
		if (ope_mng->result == 0) {
			retcode = 0;
		} else {
			retcode = RC_EIO;
		}
		break;
	case -ENOMEM:
		retcode  = RC_ENOMEM;
		break;
	default:
		retcode  = RC_ERROR;
		break;
	}
	hvr_tcp_destroy_sendmng(ope_mng);

	if (retcode != 0) {
		line_num = __LINE__;
		/* リターン情報の設定 */
		goto err_recvrplmng;
	}

	/* 擬似デバイスが作成できたので仮想共有メモリを更新する。 */
	/* rpl_dev_lock(write) */
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		retcode  = RC_ERROR;
		line_num = __LINE__;
		remote_cfg = 1;					/*P1020894*/
		goto err_recvrplmng;
	}

/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
	
	/* 自身のローカル面を更新する */
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_status = HVR_RPL_STATE_SYNC;
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[vol0_device_ptr->rpl_id] = HVR_RPL_VOLSTATE_SYNC;
	if (vol1_device_ptr != NULL) {
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[vol1_device_ptr->rpl_id] = HVR_RPL_VOLSTATE_SYNC;
	}
	strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].devname,
		arg_ptr->repli_name,
		HVR_MAX_REPLI_DEVICENAME);

	/* updateする */
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		retcode  = RC_DSM_ERR;		/*P1020936*/
		line_num = __LINE__;
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		remote_cfg = 1;					/*P1020894*/
		goto err_recvrplmng;
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

	kfree(old_rplmng);

	return (retcode);

err_recvrplmng:
	/* レプリケーション管理テーブルの復元 */
	wk_iobuf_ptr = (char *)old_rplmng;			/*P1020894*/
	for (i = 0; i < arg_ptr->vol_num; i++) {
		spin_lock_irqsave(&(vol_device_ptr[i]->hvdev_lock), irq);
		memcpy(vol_device_ptr[i]->rplmng, &old_rplmng[i],
			sizeof(struct hvr_rplmng));
		spin_unlock_irqrestore(&(vol_device_ptr[i]->hvdev_lock), irq);
/*P1020894 begin*/
		/* 書き換えたEBS上の管理領域を戻す */
		rc = hvr_ioctl_rpl_mng_io(
			vol_device_ptr[i],
			io_lba[i] + HVR_RPLMNG_TBL_OFFSET, 
			wk_iobuf_ptr,
			sizeof(struct hvr_rplmng) 
				* HVR_MNGAREA_NUM,
			DMA_TO_DEVICE, 0);
		if (rc != RC_SUCCESS) {
			retcode = RC_CR_UNCFG_ERR;
			goto err_unlocked;
		}
		wk_iobuf_ptr += (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);

	}
	
	/* 相手ホストで擬似デバイス構成済みの場合は相手ホストに削除要求する */
	if (remote_cfg == 1) {
		for (i = 0; i < HVR_MAX_CONNECTION; i++) {
			conn = host->connections[i];
			if ((conn != NULL) &&
			    (strncmp(conn->r_host->hostname, 
					host->hostname,
					HVR_MAX_HOSTNAME) != 0)) {
				break;
			}
		}
		/* 削除する擬似デバイス名を格納する */
		memset(&unconfig_single_arg, 0, 
			sizeof(struct hvr_repli_unconfig_single_arg));
	
		strncpy(unconfig_single_arg.rpl_name,
			arg_ptr->repli_name,
			sizeof(unconfig_single_arg.rpl_name));
	
		ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL,
				HVR_PKT_STYPE_UNCONFIG,
				HVR_PKT_SSTYPE_NONE,
				HVR_PKT_TYPE_REQ);
		ope_mng = hvr_tcp_create_sendmng(conn,
				ope_type,
				&unconfig_single_arg,
				sizeof(struct hvr_repli_unconfig_single_arg),
				hvr_tcp_send_operation_wait_callback);
		if (IS_ERR(ope_mng)) {
			retcode = RC_CR_UNCFG_ERR;
			goto err_unlocked;
		}
		rc = hvr_tcp_send_operation_wait(ope_mng);
		
		if (rc != 0 ||
		    ope_mng->result != 0 ){
			retcode = RC_CR_UNCFG_ERR;
		}
		hvr_tcp_destroy_sendmng(ope_mng);

		if (retcode == RC_CR_UNCFG_ERR) {
			goto err_unlocked;
		}
	}
	
	/* pri側の擬似デバイスが構成済みの場合は削除する */
	if (rpl_device_ptr != NULL) {
		rc = hvr_unconfig_rpl_device(rpl_device_ptr);
		if (rc != 0) {
			retcode = RC_CR_UNCFG_ERR;
		}
	}
/*P1020894 end*/
err_unlocked:
	kfree(old_rplmng);

err_unlocked_nonfree:
	arg_ptr->rc       = retcode;

	trc_data.line_num = line_num;
	trc_data.rc       = arg_ptr->rc;
	trc_data.hvdev0     = vol0_device_ptr;
	trc_data.hvdev1     = vol1_device_ptr;

	hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_MNG_IOCTL_ERR_CREATE,
		&trc_data, sizeof(trc_data));

	return (retcode);
}

/*P1010118 begin*/
/*# ****************************************************************************
レプリケーション用ioctl関数のdelete処理

返り値
 RC_SUCCESS		正常終了
 RC_CR_REPLI_VOL	異常終了：hvrRが2EBSで構成されている
 RC_CR_ONLINE		異常終了：hvrRがオンライン状態
 RC_BUSY		異常終了：hvrR削除時のopen中エラー
 RC_CR_EUPDATE		異常終了：volのレプリケーション管理領域更新失敗
 RC_EIO			異常終了：リモート側への削除要求送信エラー
 RC_ENOMEM		異常終了：メモリ不足
 RC_ENOENT		異常終了：リモート側に指定したhvrRが存在しない
 RC_ERROR		異常終了：リモート側hvrR削除エラー

ロック
 必須条件:	無し
 確保解放:	volのhvdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_repli_delete_main(
	struct hvr_repli_create_arg *arg_ptr, 	/* i : ioctl引数領域の先頭アドレス */
	struct hvr_rpl_device *hvrR_ptr, 	/* i : 擬似デバイスのhrdevアドレス *//*P1021411*/
	 enum hvr_cluster_stat	save_clst_stat) /* i : delete実行時のクラスタの状態*//*P1021411*/
{
	struct hvr_vol_device	*hvdev_ptr;	/*! volのhvdevアドレス*/
	char save_rplname[HVR_MAX_REPLI_DEVICENAME + 1];
						/*! 削除する擬似デバイス名     */
	unsigned long int	irq;		/*! スピンロック用フラグ       */
	int			rc;		/*! 呼出先関数のリターンコード */
	int			retcode;	/*! 本関数のリターンコード     */
	int			line_num;	/*! エラー発生行               */
	int			rc_is_err;	/*! 返り値                     */
	int			i;		/*! ループカウンタ             */
	int			from_delete;
	struct hvr_host			*host;
	struct hvr_base			*base;
	struct hvr_connection		*conn;
	struct hvr_repli_enable_arg	enable_arg;
	struct hvr_repli_unconfig_single_arg	unconfig_single_arg;
	
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;
	
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_dsm_rdev_entry	*global_rdev_entry;
	int				dsm_host_id;
	
	struct hvr_t_repli_mng_ioctl_err_delete trc_data;
	
	hvdev_ptr = NULL;
	rc = 0;
	retcode = 0;
	memset(&save_rplname, 0, sizeof(save_rplname));
	
	/* 擬似デバイスのロック確保 */
	spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), irq);
	
	/* rpl_dev_lock(read) */
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hvrR_ptr->id];
	spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
	
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		retcode  = RC_DSM_ERR;				/*P1020936*/
		line_num = __LINE__;				/*P1020936*/
		goto err;					/*P1020936*/
	}
	dsm_host_id = hvr_get_dsm_host_by_hostname(base->self_host.hostname, hvrR_ptr->id);
	if (dsm_host_id == -1) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_DSM_ERR;				/*P1020936*/
		line_num = __LINE__;				/*P1020936*/
		goto err;					/*P1020936*/
	}
	global_rdev_entry = &dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL];

	/* 擬似デバイスが2EBS構成ならエラー終了する */
	if (global_rdev_entry->rpl_count == 2) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_CR_REPLI_VOL;
		line_num = __LINE__;
		goto err;
	}
	
	/* 擬似デバイスがオフライン状態でなければエラー終了する */
	if (global_rdev_entry->rdev_each_host[dsm_host_id].activity != HVR_RPL_ACT_OFFLINE) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_CR_ONLINE;
		line_num = __LINE__;
		goto err;
	}
	
/*P1020713 begin*/
	/* レプリケーション用擬似デバイスが閉塞していたらエラー終了する */
	if (global_rdev_entry->blockade == 1) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_BLOCKADE_RPL;
		line_num = __LINE__;
		goto err;
	}
/*P1020713 end*/
	
	/* 擬似デバイスがopenされているかチェックする */
	rc = hvr_check_dsm_open_count(hvrR_ptr);
	hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
	
	/* 擬似デバイスがopenされていたらエラー終了する */
	if (rc != 0) {
		retcode = RC_BUSY;
		line_num = __LINE__;
		goto err;
	}
	
	/* 擬似デバイスのロック確保 */
	spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), irq);
	
	/* ローカル側の擬似デバイスを削除後、リモート側の擬似デバイスを
	 * 削除するため、事前に擬似デバイス名を退避しておく
	 */
	strncpy(save_rplname, hvrR_ptr->devname,
		sizeof(save_rplname));

	/* 擬似デバイスを構成するhvdev構造体アドレスを取得する */
	if (hvrR_ptr->hvdevs[0] != NULL) {			/*P1010676*/
		hvdev_ptr = hvrR_ptr->hvdevs[0];		/*P1010676*/
	} else {
		hvdev_ptr = hvrR_ptr->hvdevs[1];		/*P1010676*/
	}
	
	/* 擬似デバイスのロックを解放 */
	spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);

	/* pri側の擬似デバイスを削除する */
	rc = hvr_unconfig_rpl_device(hvrR_ptr);
	if (rc != 0) {
		retcode  = rc;
		line_num = __LINE__;
		goto err;
	}
	
	/* 自ホスト情報を取得する */
	base = hvr_get_hvr_base();
	host = &base->self_host;

	/* 擬似デバイスを構成していたVOLの管理領域を更新する */
	/* enable処理を内部呼び出しすることで実現する */
	retcode = RC_SUCCESS;
	
	memset(&enable_arg, 0, sizeof(struct hvr_repli_enable_arg));
	enable_arg.type = TYPE_ENABLE_FORCE;
	
	/*! 擬似デバイスを構成するVOLのエイリアスを設定 */
	strncpy(enable_arg.alias_name,
		hvdev_ptr->alias,
		sizeof(enable_arg.alias_name));
	
	strncpy(enable_arg.host_name, 
		host->hostname,
		sizeof(enable_arg.host_name));
	
	from_delete = HVR_FROM_DELETE;
	rc = hvr_repli_enable_main(hvdev_ptr, &enable_arg, 0, from_delete);
	
	if ((rc != 0) || (enable_arg.rc != RC_SUCCESS)) {
		retcode = RC_CR_EUPDATE;
		line_num = __LINE__;
		goto err;
	}
	/*! ****************************************************/
	/* ph0はsecondaryしかない前提でsecへunconfig要求を出す */
	/*! ****************************************************/
	/* クラスタがReadyの時はsecにもunconfig要求を発行する P1021411*/
	if (save_clst_stat == HVR_CLST_STAT_READY) {	    /*P1021411*/
		for (i = 0; i < HVR_MAX_CONNECTION; i++) {
			conn = host->connections[i];
			if ((conn != NULL) &&
			    (strncmp(conn->r_host->hostname, 
					host->hostname,
					HVR_MAX_HOSTNAME) != 0)) {
				break;
			}
		}
		
		/* 削除する擬似デバイス名を格納する */
		memset(&unconfig_single_arg, 0, 
			sizeof(struct hvr_repli_unconfig_single_arg));
		
		strncpy(unconfig_single_arg.rpl_name,
			save_rplname,
			sizeof(unconfig_single_arg.rpl_name));
		
		ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL, 
					      HVR_PKT_STYPE_UNCONFIG, 
					      HVR_PKT_SSTYPE_NONE, 
					      HVR_PKT_TYPE_REQ);
		ope_mng = hvr_tcp_create_sendmng(conn, ope_type, 
					&unconfig_single_arg, 
					sizeof(struct hvr_repli_unconfig_single_arg), 
					hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
		if (IS_ERR(ope_mng)) {
			retcode = RC_ENOMEM;
			line_num = __LINE__;
			goto err;
		}
/*P1020892 end*/
		rc_is_err = hvr_tcp_send_operation_wait(ope_mng);
		
		switch (rc_is_err) {
		case 0:
			retcode = ope_mng->result;		/*P1020936*/
			line_num = __LINE__;
			break;
		case -ENOMEM:
			retcode  = RC_ENOMEM;
			line_num = __LINE__;
			break;
		case -ENODEV:
			retcode  = RC_ENOENT;
			line_num = __LINE__;
			break;
		case -EBUSY:
			retcode  = RC_BUSY;
			line_num = __LINE__;
			break;
		default:
			retcode  = RC_ERROR;
			line_num = __LINE__;
			break;
		}
		hvr_tcp_destroy_sendmng(ope_mng);
		
		if (retcode != 0) {
			line_num = __LINE__;
			goto err;
		}
	}						/*P1021411*/
	
	arg_ptr->rc = RC_SUCCESS;
	return (RC_SUCCESS);

err:
	arg_ptr->rc = retcode;
	trc_data.line_num = line_num;
	trc_data.rc       = arg_ptr->rc;
	trc_data.hrdev    = hvrR_ptr;
	trc_data.hvdev    = hvdev_ptr;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_REPLI_MNG_IOCTL_ERR_DELETE,
		&trc_data, sizeof(trc_data));
	
	return (retcode);
}
/*P1010118 end */

/*# ****************************************************************************
HVR_REPLI_CREATEコマンドの処理入口。ユーザから渡された構造体(arg)を読み取り、
typeを判別後、createまたはdelete処理を行う

返り値
 0		正常終了
 -EFAULT	ioctl引数のコピー失敗

ロック
 必須条件:	無し
 確保解放:	base->base_lock, hvr_dev_reg.reg_lock,
		volのhvdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 hvr_drvctl_ioctl関数から呼び出されるレプリケーション用ioctlコマンド。
 ioctlの実行結果は、arg->rcにより判定すること
 create: レプリケーション用擬似デバイスを作成する
 delete: レプリケーション用擬似デバイスを削除する
 
 hvrrepliコマンドのcreateでは2つのボリュームを指定して
 レプリケーション用擬似デバイスを作成することができない。
 ただし、今後サポートすることも考えられるため、ボリュームが複数
 指定された場合の処理を残しておく。
*******************************************************************************/
int hvr_ioctl_repli_create(
	void __user * arg) 	/* i/o  : ioctlへの引数	*/
{
	struct hvr_rpl_device	*hvrR_device_ptr;	/*! hvrRのhrdevアドレス */
	struct hvr_vol_device	*vol0_device_ptr;	/*! vol0のhvdevアドレス */
	struct hvr_vol_device	*vol1_device_ptr;	/*! vol1のhvdevアドレス */
	int			retcode;		/*! 本関数のリターンコード */
	char			*iobuf_ptr;		/*! I/Oバッファアドレス */
	int			iobuf_size;		/*! I/Oバッファサイズ */
	int			vol_num;		/*! create/deleteするボリューム数 */
	struct hvr_repli_create_arg	inarg;		/*! ioctl関数引数格納領域 */
	int			line_num;		/*! エラー発生行 */
	int			rc;
	unsigned long		irq;
	struct hvr_base		*base;
	struct hvr_connection	*conn;
	struct hvr_host		*host;			/* vol0が接続されているホスト*//*P1020852*/
	struct hvr_host		*host1;			/* vol1が接続されているホスト*//*P1020852*/

/*P1010118 begin*/
	struct hvr_t_ioctl_repli_create_enter		trc_data1;
	struct hvr_t_ioctl_repli_create_ret		trc_data2;
	struct hvr_t_ioctl_repli_create_err		trc_data3;
	struct hvr_t_ioctl_repli_dsm_lock_err		trc_data4;
	struct hvr_t_ioctl_repli_no_host_err		trc_data5;
	struct hvr_t_ioctl_repli_cluster_stat_err	trc_data6;
	struct hvr_t_ioctl_repli_no_conn_err		trc_data7;
	struct hvr_t_ioctl_repli_conn_stat_err		trc_data8;
/*P1010118 end*/

	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;
	enum hvr_cluster_stat	save_clst_stat;			/*P1021411*/


	line_num = 0;
	retcode  = 0;
	vol_num  = 0;
	hvrR_device_ptr = NULL;
	vol0_device_ptr = NULL;
	vol1_device_ptr = NULL;

/*P1010118 begin*/
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CREATE_ENTER,
		&trc_data1, sizeof(trc_data1));
/*P1010118 end*/

	/* ユーザ空間内の引数をカーネル空間にコピーする */
	rc = copy_from_user(&inarg, arg, sizeof(inarg));
	if (rc != 0) {
		retcode  = -EFAULT;
		line_num = __LINE__;
		goto err_trace;
	}
	inarg.detail_errcode = 0;
	
	/* 引数チェック */
	switch (inarg.type) {
	case TYPE_CREATE:
	case TYPE_DELETE:					/*P1010118*/
//	case TYPE_RECREATE:
		inarg.rc = RC_SUCCESS;
		break;
	default:
		inarg.rc = RC_INVALID_TYPE;
		line_num = __LINE__;
		goto out;
		break;
	}
	
	/* vol_numはTYPE_CREATEの場合のみ有効 */
	if ((inarg.type == TYPE_CREATE) &&
	    ((inarg.vol_num <= 0) || (inarg.vol_num > HVR_RPL_MAX_DEV))) {
		inarg.rc = RC_ERROR;
		line_num = __LINE__;
		goto out;
	}

//	down(&hvr_base.config_lock);
//	spin_lock(&hvr_base.base_lock);
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);

	/* 指定されたホストが定義されているか */
/*P1010118 begin */
	if (inarg.type == TYPE_CREATE) {
		host = hvr_get_host_by_hostname(inarg.host_name);
		
		if (host == NULL) {
			/* 指定されたホストの定義がない */
			inarg.rc = RC_ENOENT_HOST;			/*P1010598*/
			spin_unlock_irqrestore(&base->base_lock, irq);
			
			trc_data5.line_num = __LINE__;
			trc_data5.rc = RC_ENOENT_HOST;			/*P1010598*/
			strncpy(trc_data5.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NO_HOST_ERR,
				&trc_data5, sizeof(trc_data5));
			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
/*P1020852 begin*/
		/* 2ボリューム構成でcreateする場合は2ボリューム目のホストも取得する*/
		if (inarg.vol_num == 2) {
			host1 = hvr_get_host_by_hostname(inarg.host_name1);
			if (host1 == NULL) {
				/* 指定されたホストの定義がない */
				inarg.rc = RC_ENOENT_HOST;
				spin_unlock_irqrestore(&base->base_lock, irq);
				
				trc_data5.line_num = __LINE__;
				trc_data5.rc = RC_ENOENT_HOST;
				strncpy(trc_data5.host_name, inarg.host_name1, HVR_MAX_HOSTNAME);
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NO_HOST_ERR,
					&trc_data5, sizeof(trc_data5));
				rc = copy_to_user(arg, &inarg, sizeof(inarg));
				if (rc != 0) {
					return (-EFAULT);
				} else {
					return (0);
				}
			}

		}
/*P1020852 end*/
	}
/*P1010118 end */
	
	spin_unlock_irqrestore(&base->base_lock, irq);
	
	/* cluster_lock(read) */
	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		inarg.rc = RC_DSM_ERR;			/*P1020936*/
		trc_data4.line_num = __LINE__;
		trc_data4.rc = RC_DSM_ERR;
		trc_data4.lock_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_IOCTL_REPLI_DSM_LOCK_ERR,
			&trc_data4, sizeof(trc_data4));
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	save_clst_stat = 						/*P1021411*/
		dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;	/*P1021411*/
	/* クラスタの状態がreadyか */
	if ((dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=	/*P1021411*/
		 HVR_CLST_STAT_READY) &&				/*P1021411*/
	    (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=	/*P1021411*/
		 HVR_CLST_STAT_READY_S)) {				/*P1021411*/
		/* 状態不正 */
		inarg.rc = RC_CLST_STATUS;					/*P1020970*/
		trc_data6.clst_stat = 
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;	/*P1010118*/
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
/*P1010118 begin*/
		trc_data6.line_num = __LINE__;
		trc_data6.rc = RC_CLST_STATUS;				/*P1020970*/
		strncpy(trc_data6.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CLUSTER_STAT_ERR,
			&trc_data6, sizeof(trc_data6));
/*P1010118 end*/
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
	
	spin_lock_irqsave(&base->base_lock, irq);
	
	/* 指定されたホストのconnectionの接続状態がreadyか */
/*P1010118 begin */
	if (inarg.type == TYPE_CREATE) {
		conn = hvr_get_connection_by_hostname(inarg.host_name);
		
		if (conn == NULL) {
			/* 構成不正 */
			inarg.rc = RC_CONN_NOT_READY;		/*P1020970*/
			spin_unlock_irqrestore(&base->base_lock, irq);
			
			trc_data7.line_num = __LINE__;
			trc_data7.rc = RC_CONN_NOT_READY;			/*P1020970*/
			strncpy(trc_data7.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NO_CONN_ERR,
				&trc_data7, sizeof(trc_data7));
			
			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
		/* クラスタの状態がReadyの場合、
		 * 指定されたホストの接続状況を確認する。
		 */							/*P1021411*/
		if (save_clst_stat == HVR_CLST_STAT_READY) {		/*P1021411*/
			if (conn->stat != HVR_CON_STAT_READY) {
				/* 状態不正 */
				inarg.rc = RC_CONN_NOT_READY;				/*P1020970*/
				spin_unlock_irqrestore(&base->base_lock, irq);
				
				trc_data8.line_num = __LINE__;
				trc_data8.rc = RC_CONN_NOT_READY;			/*P1020970*/
				strncpy(trc_data8.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
				trc_data8.conn_stat = conn->stat;
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CONN_STAT_ERR,
					&trc_data8, sizeof(trc_data8));
				
				rc = copy_to_user(arg, &inarg, sizeof(inarg));
				if (rc != 0) {
					return (-EFAULT);
				} else {
					return (0);
				}
			}
		}							/*P1021411*/
	}
/*P1010118 end */
	
	spin_unlock_irqrestore(&base->base_lock, irq);

	/* repli_nameのレプリケーション用擬似デバイスファイル名に対する
	 * hvr_rpl_device構造体を検索し取得する
	 */
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	hvrR_device_ptr = hvr_get_rdev_by_rpl_devname(inarg.repli_name);
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);

	if (inarg.type == TYPE_CREATE) {
		/* 同名のレプリケーション用擬似デバイス名が存在すればエラーとする */
		/*! レプリケーション用擬似デバイス名の命名規則はhvrrepliコマンド側で実施済み */
		if (hvrR_device_ptr != NULL) {
			inarg.rc = RC_CR_REPLI_EXIST;
			line_num = __LINE__;
			goto out2;
		}
/*P1010118 begin */
	} else if (inarg.type == TYPE_DELETE) {
		if (hvrR_device_ptr == NULL) {
			inarg.rc = RC_ENOENT_RPL;			/*P1010628*/
			line_num = __LINE__;
			goto out2;
		}
/*P1010118 end */
	}

	/* devnameのデバイスファイル名に対するhvr_vol_device構造体を
	 * 検索し取得する。ただし、TYPE_CREATEの場合のみ。その他では、
	 * vol_numやvolの指定は見ない
	 */
	if (inarg.type == TYPE_CREATE) {
		vol_num = 0;
		if (inarg.devname0[0] != '\0') {
			vol_num++;
			/* コマンドの引数devnameはエイリアスが指定されるため、
			 * エイリアスでhvr_vol_device構造体を検索し取得する
			 */
			vol0_device_ptr = hvr_get_vdev_by_alias(inarg.devname0);
			if (vol0_device_ptr == NULL) {
//				spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
//				spin_unlock(&hvr_base.base_lock);
				inarg.rc = RC_ENOENT_VOL;
				line_num = __LINE__;
				goto out2;
			}
/*P1020721 begin*/
			/* 指定されたvolが指定されたホストに接続されているかを確認 */
			rc = hvr_check_host_and_volume(host, vol0_device_ptr);
			if (rc < 0) {
				inarg.rc = RC_ENOENT_VOL;
				line_num = __LINE__;
				goto out2;
			}
/*P1020721 end*/
//			hvr_hvdev_ref(vol0_device_ptr);
		}
/*P1020852 begin*/
		if (inarg.devname1[0] != '\0') {
			vol_num++;
			vol1_device_ptr = hvr_get_vdev_by_alias(inarg.devname1);
			if (vol1_device_ptr == NULL) {
				inarg.rc = RC_ENOENT_VOL;
				line_num = __LINE__;
				goto out2;
			}
/*P1020721 begin*/
			/* 指定されたvolが指定されたホストに接続されているかを確認 */
			rc = hvr_check_host_and_volume(host1, vol1_device_ptr);
			if (rc < 0) {
				inarg.rc = RC_ENOENT_VOL;
				line_num = __LINE__;
				goto out2;
			}
/*P1020721 end*/
		}
/*P1020852 end*/
		if (vol_num != inarg.vol_num) {
//			spin_unlock(&hvr_base.base_lock);
			inarg.rc = RC_ERROR;
			line_num = __LINE__;
			goto out2;
		}
	}

//	spin_unlock(&hvr_base.base_lock);

	rc = 0;
	switch (inarg.type) {
	case TYPE_CREATE:
		if (vol0_device_ptr->type == HVR_VOL_TYPE_LOCAL) {
			/* I/Oバッファ割り当て */
//			iobuf_size = ((sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM)
//				 + sizeof(struct hvr_dirty_record_area))
//				 * HVR_RPL_MAX_DEV;
			iobuf_size = (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM)
				 * HVR_RPL_MAX_DEV;
			iobuf_ptr = (char *)kmalloc(iobuf_size, GFP_KERNEL);
			if (iobuf_ptr == NULL) {
				inarg.rc = RC_ENOMEM;
				line_num = __LINE__;
				goto out2;
			}
			memset(iobuf_ptr, 0, iobuf_size);
/*P1020852 begin*/
			if (inarg.vol_num == 1) {
				inarg.rc = hvr_repli_create_main(&inarg, iobuf_ptr,
					vol0_device_ptr, vol1_device_ptr);
			} else if (inarg.vol_num == 2) {
				inarg.rc = hvr_repli_create_main_2vol(&inarg, iobuf_ptr,
					vol0_device_ptr, vol1_device_ptr);
			} else {
				inarg.rc = RC_ERROR;
			}
/*P1020852 end*/
			kfree(iobuf_ptr);
		} else {
/*P1021411 begin*/
			/* クラスタの状態がReady(S)はエラー */
			if (save_clst_stat == HVR_CLST_STAT_READY_S) {
				inarg.rc = RC_CLST_STATUS;
				trc_data6.clst_stat = save_clst_stat;
				trc_data6.line_num = __LINE__;
				trc_data6.rc = RC_CLST_STATUS;
				strncpy(trc_data6.host_name, 
					inarg.host_name, 
					HVR_MAX_HOSTNAME);
				hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_IOCTL_REPLI_CLUSTER_STAT_ERR,
					&trc_data6, sizeof(trc_data6));
				goto out2;
			}
/*P1021411 end*/
			
			/* リモート側にcreate処理を要求 */
			ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL, 
					HVR_PKT_STYPE_CREATE,
					HVR_PKT_SSTYPE_NONE,
					HVR_PKT_TYPE_REQ);
			ope_mng = hvr_tcp_create_sendmng(conn,
					ope_type,
					&inarg,
					sizeof(struct hvr_repli_create_arg),
					hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
			if (IS_ERR(ope_mng)) {
				inarg.rc = RC_ENOMEM;
				line_num = __LINE__;
				goto out2;
			}
/*P1020892 end*/
			rc = hvr_tcp_send_operation_wait(ope_mng);
			
			switch (rc) {
			case 0:
				inarg.rc = ope_mng->result;	/*P1020936*/
				retcode = ope_mng->result;	/*P1020999*/
				line_num = __LINE__;
				break;
			case -ENOMEM:
				retcode = RC_ENOMEM;
				line_num = __LINE__;
				break;
			case -ENODEV:
				retcode  = RC_ENOENT;
				line_num = __LINE__;
				break;
			default:
				retcode = RC_ERROR;
				line_num = __LINE__;
				break;
			}
		
			if (retcode != 0) {
				pr_err("remote create err\n");
				inarg.rc = retcode;
				line_num = __LINE__;
				goto out2;
			}
			hvr_tcp_destroy_sendmng(ope_mng);
		}
		break;
/*P1010118 begin */
	case TYPE_DELETE:
		inarg.rc = hvr_repli_delete_main(&inarg, 		/*P1021411*/
						 hvrR_device_ptr,	/*P1021411*/
						 save_clst_stat);	/*P1021411*/
		break;
/*P1010118 end */
	default:;
	}

out2:
//	if (vol1_device_ptr != NULL) {
//		hvr_hdev_unref(vol1_device_ptr);
//	}
//	if (vol0_device_ptr != NULL) {
//		hvr_hdev_unref(vol0_device_ptr);
//	}
//	if ((inarg.type == TYPE_DELETE) &&
//	    (hvrR_device_ptr != NULL) &&
//	    (((inarg.rc != RC_SUCCESS) && (inarg.rc != RC_CR_EUPDATE))
//	     || (inarg.next_valid == HVR_TRUE))) {
//		hvr_hdev_unref(hvrR_device_ptr);
//	}
//
//	up(&hvr_base.config_lock);
out:
	/* リターン情報の設定 */
	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
		retcode  = -EFAULT;
		line_num = __LINE__;
		goto err_trace;
	}

/*P1010118 begin*/
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	trc_data2.line_num = line_num;
	//trc_data2.cmd      = HVR_REPLI_CREATE;
	trc_data2.type     = inarg.type;
	trc_data2.arg_rc   = inarg.rc;
	trc_data2.rc       = rc;
	trc_data2.hvrR	  = hvrR_device_ptr;
	trc_data2.vol0	  = vol0_device_ptr;
	trc_data2.vol1	  = vol1_device_ptr;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CREATE_RET,
		&trc_data2, sizeof(trc_data2));
/*P1010118 end*/

	return (0);

err_trace:
/*P1010118 begin*/
	memset((void *)&trc_data3, 0, sizeof(trc_data3));
	//trc_data3.cmd      = HVR_REPLI_CREATE;
	trc_data3.arg_rc   = 0;
	trc_data3.type     = 0;
	trc_data3.line_num = line_num;
	trc_data3.rc       = retcode;
	trc_data3.hvrR	  = hvrR_device_ptr;
	trc_data3.vol0	  = vol0_device_ptr;
	trc_data3.vol1	  = vol1_device_ptr;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CREATE_ERR,
		&trc_data3, sizeof(trc_data3));
/*P1010118 end*/
	return (retcode);
}

/*# ****************************************************************************
読み込んだ管理領域の動作制御オプションがメモリ上と一致しているか比較する

返り値
 0:		一致している。
 -EINVAL:	一致していない。

ロック
 必須条件:      rpl_dev_lock
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 実行結果はkarg->rcに格納される

*******************************************************************************/
int hvr_repli_control_opt_match_check(
	struct	hvr_rplmng	*mng_buf,		/* 読み込んだ管理領域 */
	struct	hvr_rpl_control_opt	*cache_opt)	/* メモリ上のオプション */
{	
	struct hvr_rpl_control_opt	*mng_buf_opt;

	mng_buf_opt = &mng_buf->config_blk.control_opt;

	/*動作制御オプションの全ての値が一致していることを確認する。 */
	if (mng_buf_opt->diff_sync != cache_opt->diff_sync) {
		return (-EINVAL);
	}
	if (mng_buf_opt->diff_thold != cache_opt->diff_thold) {
		return (-EINVAL);
	}
	if (mng_buf_opt->self_recv != cache_opt->self_recv) {
		return (-EINVAL);
	}
	if (mng_buf_opt->self_recv_sz != cache_opt->self_recv_sz) {
		return (-EINVAL);
	}
	if (mng_buf_opt->auto_online != cache_opt->auto_online) {
		return (-EINVAL);
	}

	return (0);
}

/*P1021040 begin*/
/*P1021181 delete*/
/*# ****************************************************************************
有効なdirtyレコードを持つボリュームのIDを返す				P1021182

返り値
 有効なdirtyレコードが存在する場合はそのID、存在しない場合は-1を返す	P1021150 P1021182

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 有効なdirtyレコード(record_num > 0)が存在する場合、最初に見つかったものを返す。
　(両方ともの場合は事前にエラー判定を実施してから使用する。)

*******************************************************************************/
static int hvr_get_rpldev_id_with_valid_dirty_record(		/*P1021150*//*P1021183*/
	struct hvr_dirty_record_area **dirty_record_area)	/* io : dirtyレコード領域の配列 */
{
	int i;
/*P1021150 delete*/


	/* 有効なdirtyレコードが存在するボリュームのIDを返す。
	 * 存在しない場合、-1を返す。
	 */							/*P1021182*/
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
		if (dirty_record_area[i]->record_num > 0) {
			return i;			/*P1021150*/
		} 
	}

	return -1;			/*P1021150*/
}

/*# ****************************************************************************
指定されたIDに有効なdirtyレコードが存在するか否かを返す			P1021182

返り値
 有効なdirtyレコードが存在する場合は指定されたボリュームのID、		P1021182
 存在しない場合は-1を返す						P1021182

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 指定されたボリュームのIDに有効なdirtyレコード(record_num > 0)が	P1021182
 存在する場合、その値を返す。						P1021182

*******************************************************************************/
static int hvr_valid_dirty_record_area(				/*P1021183*/
	struct hvr_dirty_record_area **dirty_record_area,	/* io : dirtyレコード領域の配列 */
	int index)						/* i  : 処理対象のインデックス（0 or 1） */
{
/*P1021150 delete*/


	/* 指定されたボリュームのIDに有効なdirtyレコードが
	 * 存在する場合、ボリュームのIDを返す。
	 * 存在しない場合、-1を返す。
	 */							/*P1021182*/
	if (dirty_record_area[index]->record_num > 0) {
		return index;	/*P1021150*/
	}

	return -1;			/*P1021150*/
}

/*# ****************************************************************************
共有メモリとVOL上の全面不一致フラグを設定する。

返り値
 0:	成功
 0以外:	失敗

ロック
 必須条件:      無し
 確保解放:      rpl_dev_lock、cluster_lock		P1021151
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし

*******************************************************************************/
int hvr_repli_set_all_data_unmatch_flag(
	struct hvr_rpl_device *hrdev,				/*P1021151*/
	struct hvr_repli_online_check_arg *online_check,	/*P1021151*/
	int    req_update,					/*P1021151*/
	int    unmatch_flag)					/*P1021186*/
	{
	int rc;
	struct hvr_base			*base;
	struct hvr_dsm_rdev		*dsm_rdev;
/*P1021151 begin*/
	int i;
	int pri_id;
	int sec_id;
	unsigned long long	io_lba;		/* 更新先の管理領域のLBA */
	struct hvr_vol_device	*hvdev[HVR_RPL_MAX_DEV];
	unsigned long long	rplmng_lba[HVR_RPL_MAX_DEV];
	struct hvr_rplmng	*rplmng_ptr[HVR_RPL_MAX_DEV];
	struct timespec64	now_tv;		/* レプリケーション管理領域更新時刻 */
/*P1021151 end*/
	int increment_seqno;	/* P1021186*/
	struct hvr_t_repli_set_all_data_unmatch_on_err trc_data1;
	
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	
	rc = 0;
	pri_id = 0;						/*P1021151*/
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	
/*P1021151 begin*/
	/* オンライン整合性チェック前に読み込んだ
	 * pri側の管理領域アドレスを取得する 
	 */
	pri_id = online_check->update_id;
	hvdev[0] = hrdev->hvdevs[pri_id];
	rplmng_ptr[0] = (struct hvr_rplmng *)online_check->mng_buf[pri_id];
	rplmng_lba[0] = online_check->mng_lba[pri_id];
	
	sec_id = 1 - pri_id;
	hvdev[1] = hrdev->hvdevs[sec_id];
	rplmng_ptr[1] = (struct hvr_rplmng *)online_check->mng_buf[sec_id];
	rplmng_lba[1] = online_check->mng_lba[sec_id];
/*P1021186 begin*/
	if (rplmng_ptr[1] == NULL) {
		/*他系不在時はseqnoを10増やす*/
		increment_seqno = 10;
	}
	else{
		/*他系ありの場合通常インクリメント*/
		increment_seqno = 1;
	}
/*P1021186 end*/
	if (req_update != HVR_UPDATE_MNG) {
		/* dsmの全面不一致フラグをONに変更する */
		rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
		if (rc != 0) {
			/* トレース採取 */
			trc_data1.line_num = __LINE__;
			trc_data1.rc = rc;
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_REPLI_SET_ALL_DATA_UNMATCH_ON_ERR,
				&trc_data1, sizeof(trc_data1));
			return (RC_DSM_ERR);
		}
		/* グローバル面をローカル面にコピーする */
		memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
			&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
			sizeof(struct hvr_dsm_rdev_entry));
		
		/* 管理領域から取得したseqnoを格納する */
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno = 
			rplmng_ptr[0]->state_blk.seqno;
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno += increment_seqno;	/*P1021186*/
		
		/* dsm上の全面不一致フラグをONにする */
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].all_data_unmatch_flag = unmatch_flag;
		
		/* localを更新しているのでupdateする */
		dsm_rdev->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
			/* トレース採取 */
			trc_data1.line_num = __LINE__;
			trc_data1.rc = rc;
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_REPLI_SET_ALL_DATA_UNMATCH_ON_ERR,
				&trc_data1, sizeof(trc_data1));
			return (RC_DSM_ERR);
		}
		
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
	}
	
	if (req_update != HVR_UPDATE_DSM) {
		ktime_get_real_ts64(&now_tv);
		for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
/*P1021186 begin*/
			if (rplmng_ptr[i] == NULL) {
				continue;
			}
			rplmng_ptr[i]->state_blk.seqno += increment_seqno;
/*P1021186 end*/			
			/* 全面不一致フラグの更新をボリューム上の管理領域に反映する */
			/*! 管理領域はonline_check実行前に読み込んでいる。 */
			/*! 擬似デバイスの状態は変更せず、全面不一致フラグのみを更新する。 */
			rplmng_ptr[i]->state_blk.all_data_unmatch_flag = unmatch_flag;
			
			memcpy((void *)&(rplmng_ptr[i]->state_blk.update_time), 
				(void *)&now_tv, sizeof(struct timespec64));
			
			/* ディスク上の管理領域を書き換える */
			/* A面、B面のどちらを更新するかを決定する */
			io_lba = rplmng_lba[i] + HVR_RPLMNG_TBL_OFFSET;
			if ((rplmng_ptr[i]->state_blk.seqno % 2) != 0) {
				io_lba += HVR_TABLE_SECTOR;
			}
			
			rc = hvr_ioctl_rpl_mng_io(
				hvdev[i], 
				io_lba,
				(char *)rplmng_ptr[i],
				sizeof(struct hvr_rplmng),
				DMA_TO_DEVICE, 0);
			
			if (rc != 0) {
				/* トレース採取 */
				trc_data1.line_num = __LINE__;
				trc_data1.rc = rc;
				hvr_global_trc(HVR_TRC_MAIN,
					HVR_T_REPLI_SET_ALL_DATA_UNMATCH_ON_ERR,
					&trc_data1, sizeof(trc_data1));
				return (RC_ONLINE_EUPDATE);	/*P1021167*/
			}
		}
	}
/*P1021151 end*/
	return (0);
}
/*# ****************************************************************************
有効なdirtyレコードを差分ビットマップに反映する

返り値
 0:			反映成功
 RC_EINVAL:		引数不正
 RC_DSM_ERR:		dsmロック確保失敗
 RC_ONLINE_EUPDATE:	情報更新失敗

ロック
 必須条件:      無し
 確保解放:      cluster_lock、rpl_dev_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし。

*******************************************************************************/
int hvr_repli_online_conv_dirty_to_bitmap(
	struct hvr_rpl_device *hrdev,			/* i  : onlineにするhvrRのhvr_rpl_device構造体 */
	struct hvr_repli_online_check_arg *online_check)/* i  : 読み込んだ管理領域  */	/*P1021151*/
{
	int new_bits;
	int rc;						/*! 呼出先関数のリターンコード */
	unsigned long 			irq;
	unsigned long long 		io_lba;
	struct hvr_rinfo 		*rinfo;
	struct hvr_diff_bitmap_info	*diff_info;
	struct hvr_dirty_record_area	*dirty_area;	/*P1021151*/
	struct hvr_vol_device		*bitmap_hvdev;	/*P1021151*/
	struct hvr_vol_device		*dirty_hvdev;	/*P1021151*/
	struct hvr_t_repli_online_conv_dirty_to_bitmap_enter trc_data1;
	struct hvr_t_repli_online_conv_dirty_to_bitmap_ret   trc_data2;
	struct hvr_t_repli_online_conv_dirty_to_bitmap_err   trc_data3;
	
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	memset((void *)&trc_data3, 0, sizeof(trc_data3));
	
	trc_data1.line_num = __LINE__;
	trc_data1.hrdev = hrdev;
/*P1021151 delete*/
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_REPLI_ONLINE_CONV_DIRTY_TO_BITMAP_ENTER,
		&trc_data1, sizeof(trc_data1));
	
	/* 引数チェック */
	if (hrdev == NULL) {
		trc_data3.line_num = __LINE__;
		trc_data3.rc = RC_EINVAL;
		trc_data3.retcode = RC_EINVAL;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_REPLI_ONLINE_CONV_DIRTY_TO_BITMAP_ERR,
			&trc_data3, sizeof(trc_data3));
		return (RC_EINVAL);
	}
	
	/* 差分ビットマップを更新するhvdevアドレスを特定する */
	bitmap_hvdev = hrdev->hvdevs[online_check->update_id];
	if (bitmap_hvdev == NULL) {
		trc_data3.line_num = __LINE__;
		trc_data3.rc = RC_EINVAL;
		trc_data3.retcode = RC_EINVAL;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_REPLI_ONLINE_CONV_DIRTY_TO_BITMAP_ERR,
			&trc_data3, sizeof(trc_data3));
		return (RC_EINVAL);
	}
	
	rinfo = &hrdev->rinfo;
	rc = 0;
	new_bits = 0;
	diff_info = rinfo->diff_bm_info;
	
/*P1021151 begin*/
	/* 差分ビットマップを反映するhvdevの管理領域先頭LBAを取得 */
	io_lba = online_check->mng_lba[online_check->update_id];
	
	/* dirtyを差分ビットマップに反映する */
	/* 変換するdirty領域を特定する */
	dirty_area = online_check->dirty_record_area[online_check->conv_dirty_id];
	
	if (dirty_area == NULL) {
		/* 変換するdirtyレコードが指定されていない場合
		 * 差分ビットマップに反映しない。
		 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = 0;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_REPLI_ONLINE_CONV_DIRTY_TO_BITMAP_RET,
			&trc_data2, sizeof(trc_data2));
		return (0);				/*P1021100*/
	}
	if (dirty_area->record_num == 0) {
		/* 有効なdirtyレコードが0の場合
		 * 差分ビットマップに反映しない。
		 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = 0;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_REPLI_ONLINE_CONV_DIRTY_TO_BITMAP_RET,
			&trc_data2, sizeof(trc_data2));
		return (0);
	}
/*P1021151 end*/
	
	/* 有効レコードを差分ビットマップへ反映 */
	/*! 変換結果はdiff_info->diff_masterに格納される */
	rc = hvr_convert_dirty_to_diff_bitmap(dirty_area, diff_info, &new_bits);
	
	if (rc != 0) {
		/* トレース採取 */
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		trc_data3.retcode = RC_ONLINE_EUPDATE;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_REPLI_ONLINE_CONV_DIRTY_TO_BITMAP_ERR,
			&trc_data3, sizeof(trc_data3));
		return (RC_ONLINE_EUPDATE);
	}
	
	/* 差分ビットマップ領域を更新する */
	rc = hvr_ioctl_repli_bitmap_io(hrdev, bitmap_hvdev,	/*P1021151*/
		 io_lba + HVR_RPLMNG_BITMAP_OFFSET,
		 diff_info->diff_master.diff_bitmap_area,
		 DMA_TO_DEVICE, 0);				/*P1021130*/
	
	if (rc != 0) {
		/* トレース採取 */
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		trc_data3.retcode = RC_ONLINE_EUPDATE;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_REPLI_ONLINE_CONV_DIRTY_TO_BITMAP_ERR,
			&trc_data3, sizeof(trc_data3));
		return (RC_ONLINE_EUPDATE);
	}
	
	/* 更新が成功したのでディスク上を表すキャッシュに反映する */
	spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
	memcpy(&diff_info->diff_on_vol.diff_bitmap_area,
		&diff_info->diff_master.diff_bitmap_area,
		sizeof(struct hvr_diff_bitmap_area));
	
	/* 差分を記録(ON)しているビット数を設定する */
	hrdev->rinfo.diff_bm_info->pre_use_bit_count =
		hvr_get_pre_use_bit_count(hrdev,
		&(hrdev->rinfo.diff_bm_info->diff_master));
	
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
	
	if (hvr_check_bitmap_diff_thold(hrdev) == 1) {
		/* 閾値を超えている場合は全面不一致にする */
		rc = hvr_repli_set_all_data_unmatch_flag(	/*P1021186*/
			hrdev, online_check,
			HVR_UPDATE_DSM_MNG,
			HVR_RPL_UNMATCH_ON);			/*P1021186*/
		
		if (rc != 0) {
			/* トレース採取 */
			trc_data3.line_num = __LINE__;
			trc_data3.rc = rc;
			trc_data3.retcode = RC_ONLINE_EUPDATE;	/*P1021167*/
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_REPLI_ONLINE_CONV_DIRTY_TO_BITMAP_ERR,
				&trc_data3, sizeof(trc_data3));
			return (RC_DSM_ERR);
		}
	}
	
/*P1021151 begin*/
	/* dirtyレコードをクリアするhvdevアドレスを特定する */
	dirty_hvdev  = hrdev->hvdevs[online_check->conv_dirty_id];
	if (dirty_hvdev != NULL) {
		/* 差分ビットを更新したのでdirty領域をクリアする。 */
		rc = hvr_clear_rplmng_area(
			dirty_hvdev,
			HVR_CLEAR_DIRTY,
			io_lba);		/*P1021176*/
		
		if (rc != 0) {
			/* トレース採取 */
			trc_data3.line_num = __LINE__;
			trc_data3.rc = rc;
			trc_data3.retcode = RC_ONLINE_EUPDATE;
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_REPLI_ONLINE_CONV_DIRTY_TO_BITMAP_ERR,
				&trc_data3, sizeof(trc_data3));
			return (RC_ONLINE_EUPDATE);
		}
/*P1021151 end*/
	}
	
	trc_data2.line_num = __LINE__;
	trc_data2.rc = 0;
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_REPLI_ONLINE_CONV_DIRTY_TO_BITMAP_RET,
		&trc_data2, sizeof(trc_data2));
	
	return (0);
}
/*P1021040 end*/
/*# ****************************************************************************
オンライン整合性チェックを行う

返り値
 RC_SUCCESS:      online可
 RC_ONLINE_SUCC_SPLIT_STALE: 状態をstaleにしてonline OK			 *P1020969*
 RC_ONLINE_SUCC_DIRTY_STALE: 状態をstaleにしてonline OK			 *P1020969*
 RC_ONLINE_SUCC_SPLIT_DISCONNECT: 状態をstale(sync,stale)にしてonline可能*P1020969*
 			   ただしsecのactivityはon-disにする
 上記以外:    online不可

ロック
 必須条件:      無し
 確保解放:      rpl_dev_loc
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 実行結果はkarg->rcに格納される

*P1021539 begin*
【変数の意味】
 1. rpl_count : 擬似デバイスを構成するボリュームの定義数 (1 or 2)
                ※2vol定義で構成(config)時に未検出なvolがあっても、定義値[2]となる
                (ただし、2vol定義であっても管理領域の内容とhvrvol.confの定義が
                 一致していない場合は定義数[1]とする)
 2. succ_count: 管理領域を読み込めたボリュームの数 (1 or 2)
 3. rpl_id    : ボリュームの識別ID (0 or 1)。hrdev->hvdevs[] への格納順。
 4. pri_id    : primaryに指定されたホスト(-p)のボリュームの rpl_id
 5. pair_id   : primaryに指定されなかったホストのボリュームの rpl_id

【配列の添え字(インデックス)に関する注記】
 mng_buf[], dirty_record_area[], hvdev[], mng_buf[pri_id]->state_blk.real_dev_status[]
 sorted_mng_view[]
 上記は「rpl_id」順で格納されているので、同じインデックスでアクセス可能。
*P1021539 end*
*******************************************************************************/
int hvr_repli_online_check(
	struct hvr_rpl_device *hrdev,		/* i  : onlineにするhvrRのhvr_rpl_device構造体 */
	struct hvr_repli_online_arg *karg,
	struct hvr_repli_online_check_arg *arg2)	/*P1021150*/
{
	int	i, j;
	int	rc;
/*P1021150 delete*/
	int			pri_id;
	int			pair_id;
/*P1021150 delete*/
	struct hvr_dirty_record_area	*dirty_record_area[HVR_RPL_MAX_DEV];
	struct	hvr_rplmng	*mng_buf[HVR_RPL_MAX_DEV]; /* 管理領域 */
	struct hvr_base			*base;
	struct hvr_vol_device		*hvdev[HVR_RPL_MAX_DEV];
	struct hvr_dsm_rdev		*dsm_rdev;
	struct hvr_dsm_rdev_entry	*global_rdev_entry;
/*P1021150 delete*/
	struct hvr_t_repli_online_check_err	trc_data1;		/*P1010476*/
	struct hvr_t_repli_online_conv_err	trc_data2;		/*P1021040*/
	struct hvr_rplmng	*sorted_mng_view[HVR_RPL_MAX_DEV]; /* ソート済み管理領域 */ /*P1020895*/
	struct hvr_dsm_cluster	*dsm_cluster;						/*P1021475*/
	enum hvr_cluster_stat	clst_stat;	/* クラスタステータスのローカル変数 */	/*P1021475*/


	memset((void *)&trc_data1, 0, sizeof(trc_data1));		/*P1021040*/
	memset((void *)&trc_data2, 0, sizeof(trc_data2));		/*P1021040*/
	trc_data1.hrdev = hrdev;					/*P1010476*/

	karg->rc = RC_SUCCESS;
/*P1021150 delete*/
	pri_id = 0;
	pair_id = 0;
	
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
/*P1021150 delete*/
	global_rdev_entry = &dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL];

/*P1021150 delete*/
	/* 配列の初期値設定 */
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
/*P1021150 delete*/
		mng_buf[i] = arg2->mng_buf[i];		/*P1021150*/
		dirty_record_area[i] = arg2->dirty_record_area[i];	/*P1020757*//*P1021150*/
		hvdev[i] = hrdev->hvdevs[i];			/*P1010676*/
/*P1021150 delete*/
		sorted_mng_view[i] = arg2->sorted_mng_view[i];	/*P1020895*/
	}

	arg2->req_read_bitmap = HVR_REQ_READ_BITMAP_OFF;		/*P1021150*/
	arg2->conv_dirty_id = -1;				/*P1021150*/
	arg2->update_id = -1;					/*P1021150*/
/*P1021150 delete*/
	
	/* すべての管理領域の読み込みに失敗したらエラー */
	if (arg2->succ_count == 0) {	/*P1021150*/
		karg->rc = RC_EIO;
		trc_data1.line_num = __LINE__;					/*P1010476*/
		trc_data1.rc = RC_EIO;						/*P1010476*/
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_CHECK_ERR,	/*P1010476*/
			&trc_data1, sizeof(trc_data1));				/*P1010476*/
		goto out;
	}	

/*P1021150 delete*/

	/* すべてのdirty領域の読み込みに失敗したらエラー */
	if (arg2->dirty_succ_count == 0) {
		karg->rc = RC_EIO;
		trc_data1.line_num = __LINE__;
		trc_data1.rc = RC_EIO;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_CHECK_ERR,
			&trc_data1, sizeof(trc_data1));
		goto out;
	}
/*P1020757 end*/
	/*P1020726 end*/
/*P1021475 begin */
	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		karg->rc = RC_DSM_ERR;
		trc_data1.line_num = __LINE__;
		trc_data1.rc = RC_DSM_ERR;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_CHECK_ERR,
			&trc_data1, sizeof(trc_data1));
		goto out;
	}
	clst_stat = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
/*P1021475 end */

	/* rpl_dev_lock(read) */
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		karg->rc = RC_DSM_ERR;
		trc_data1.line_num = __LINE__;					/*P1010476*/
		trc_data1.rc = RC_DSM_ERR;					/*P1010476*/
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_CHECK_ERR,	/*P1010476*/
			&trc_data1, sizeof(trc_data1));				/*P1010476*/
		goto out;
	}
	
	/* 全ての管理領域の読み込みに成功 */
	if (arg2->succ_count == global_rdev_entry->rpl_count) {		/*P1021150*/
		if (global_rdev_entry->rpl_count == 1) {
			/* 擬似デバイスの構成数が1の場合 */
/*P1021150 begin*/
			if (mng_buf[0] != NULL) {
				i = 0;
			} else {
				i = 1;
			}
			pri_id = i;
			pair_id = (pri_id + 1) % HVR_RPL_MAX_DEV;
			arg2->update_id = pri_id;
/*P1021150 end*/			
			/* 擬似デバイス名が同じか */
			if (strncmp(global_rdev_entry->devname,
				    mng_buf[pri_id]->config_blk.rpl_name,
				    HVR_MAX_REPLI_DEVICENAME) != 0) {
				karg->rc = RC_CHK_ERPLCFG;
				trc_data1.line_num = __LINE__;			/*P1010476*/
				trc_data1.rc = RC_CHK_ERPLCFG;			/*P1010476*/
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_CHECK_ERR, /*P1010476*/
					&trc_data1, sizeof(trc_data1));		/*P1010476*/
				goto out_unlock;
			}
			/* Ready(S)の場合はペアのチェックをスキップする。 */
			if (clst_stat != HVR_CLST_STAT_READY_S) {			/*P1021495*/
				/* 構成するボリューム名とホスト名、ボリュームIDがメモリ上と同じか */
				if (strncmp(global_rdev_entry->rpl_host_vol_alias[pri_id].vol_id,
					mng_buf[pri_id]->config_blk.host_vol_name[pri_id].vol_id,
					HVR_MAX_VOLUME_ID) != 0 ||
				strncmp(global_rdev_entry->rpl_host_vol_alias[pri_id].host_name,
					mng_buf[pri_id]->config_blk.host_vol_name[pri_id].host_name,
					HVR_MAX_HOSTNAME) != 0 ||
				global_rdev_entry->rpl_host_vol_alias[pri_id].partition !=
					mng_buf[pri_id]->config_blk.host_vol_name[pri_id].partition) {
					karg->rc = RC_CHK_ERPLCFG;
					trc_data1.line_num = __LINE__;			/*P1010476*/
					trc_data1.rc = RC_CHK_ERPLCFG;			/*P1010476*/
					hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_CHECK_ERR, /*P1010476*/
						&trc_data1, sizeof(trc_data1));		/*P1010476*/
					goto out_unlock;
				}
			/*P1021475 begin */
				/* ペアとなるボリュームIDが入っていたらエラー */
				if (mng_buf[pri_id]->config_blk.host_vol_name[pair_id].vol_id[0] != '\0') {
					karg->rc = RC_CHK_ERPLCFG;
					trc_data1.line_num = __LINE__;		/*P1010476*/
					trc_data1.rc = RC_CHK_ERPLCFG;		/*P1010476*/
					hvr_global_trc(HVR_TRC_MAIN,
					    HVR_T_REPLI_ONLINE_CHECK_ERR,	/*P1010476*/
					    &trc_data1, sizeof(trc_data1));	/*P1010476*/
					goto out_unlock;
				}
			}								/*P1021495*/
			/* sync(sync,-)状態か */
			if (mng_buf[pri_id]->state_blk.
			    rpl_status == HVR_RPL_STATE_SYNC &&
			    mng_buf[pri_id]->state_blk.
			    real_dev_status[pri_id] == HVR_RPL_VOLSTATE_SYNC &&
			    mng_buf[pri_id]->state_blk.
			    real_dev_status[pair_id] == HVR_RPL_VOLSTATE_NONE) {
				/* karg->rcを仮設定して次の処理へ
				 * hvr_repli_control_opt_match_checkを実行していた
				 * Ready(S)の場合でも実行するため移動した。
				 */
				karg->rc = RC_SUCCESS;
			} else if (mng_buf[pri_id]->state_blk.
			    rpl_status == HVR_RPL_STATE_SYNC &&
			    mng_buf[pri_id]->state_blk.
			    real_dev_status[pri_id] == HVR_RPL_VOLSTATE_SYNC &&
			    mng_buf[pri_id]->state_blk.
			    real_dev_status[pair_id] == HVR_RPL_VOLSTATE_SYNC &&
			    clst_stat == HVR_CLST_STAT_READY_S) {
				/* Ready(S)の場合でsync(sync,sync)状態の場合
				 * karg->rcを仮設定して
				 * hvr_repli_control_opt_match_checkの実行へ
				 */
				karg->rc = RC_ONLINE_SUCC_STALE_SINGLE;	/*P1021539*/
			} else if (mng_buf[pri_id]->state_blk.
			    rpl_status == HVR_RPL_STATE_STALE &&
			    mng_buf[pri_id]->state_blk.
			    real_dev_status[pri_id] == HVR_RPL_VOLSTATE_SYNC &&
			    mng_buf[pri_id]->state_blk.
			    real_dev_status[pair_id] == HVR_RPL_VOLSTATE_STALE &&
			    clst_stat == HVR_CLST_STAT_READY_S) {
				/* Ready(S)の場合でstale(sync,stale)状態の場合
				 * karg->rcを仮設定して
				 * hvr_repli_control_opt_match_checkの実行へ
				 */
				karg->rc = RC_ONLINE_SUCC_SINGLE;	/*P1021488*//*P1021539*/
			} else {
				karg->rc = RC_CHK_ESTATUS;
				trc_data1.line_num = __LINE__;			/*P1010476*/
				trc_data1.rc = RC_CHK_ESTATUS;			/*P1010476*/
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_CHECK_ERR, /*P1010476*/
				    &trc_data1, sizeof(trc_data1));		/*P1010476*/
				goto out_unlock;
			}
			
			/* 動作制御オプションが一致しているか */
			rc = hvr_repli_control_opt_match_check(
			    mng_buf[pri_id],
			    &global_rdev_entry->control_opt);    /*P1020734*/
			if (rc != 0) {
				karg->rc = RC_CHK_EOPTION;
				trc_data1.line_num = __LINE__;
				trc_data1.rc = RC_CHK_EOPTION;
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_CHECK_ERR,
				    &trc_data1, sizeof(trc_data1));
				goto out_unlock;
			}
/*P1021150 delete*/
			if (clst_stat != HVR_CLST_STAT_READY_S) {
				/* Ready(S)以外の場合チェック完了はRC_SUCCESSを返す。 */
				karg->rc = RC_SUCCESS;
/*P1021488 begin */
			} else {
				/* Ready(S)の場合は状態に応じた値を返す。 */
				/* sync(sync,sync)状態の場合はRC_ONLINE_SUCC_STALE_SINGLEを返す。 *//*P1021539*/
				/* stale(sync,stale)状態の場合はRC_ONLINE_SUCC_SINGLEを返す。 *//*P1021539*/
				/* それ以外の状態の場合はRC_SUCCESSを返す。 */

				/* RC_ONLINE_SUCC_SINGLEとRC_ONLINE_SUCC_STALE_SINGLEの場合
				 * staleに変更するため、有効なdirtyレコードの情報を取得して
				 * arg2->conv_dirty_idに格納する。
				 */
				if (karg->rc == RC_ONLINE_SUCC_SINGLE
				    || karg->rc == RC_ONLINE_SUCC_STALE_SINGLE) {
					/* 有効なdirtyレコードの数があるか確認する。 */
					if (dirty_record_area[pri_id]->record_num > 0 ) {
						/* 有効なdirtyレコードの情報を取得する */
						arg2->conv_dirty_id =
						    hvr_get_rpldev_id_with_valid_dirty_record(dirty_record_area);
					}
				}
/*P1021488 end */
			}
			/*P1021475 end */
		} else {
			/* 擬似デバイスの構成数が2の場合 */
			for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
				/* 擬似デバイス名が同じか */
				if (strncmp(global_rdev_entry->devname,
					    mng_buf[i]->config_blk.rpl_name,
					    HVR_MAX_REPLI_DEVICENAME) != 0) {
					karg->rc = RC_CHK_ERPLCFG;
					trc_data1.line_num = __LINE__;		/*P1010476*/
					trc_data1.rc = RC_CHK_ERPLCFG;		/*P1010476*/
					hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_CHECK_ERR, /*P1010476*/
						&trc_data1, sizeof(trc_data1));	/*P1010476*/
					goto out_unlock;
				}
			
/*P1020724 begin*/
				for (j = 0; j < HVR_RPL_MAX_DEV; j++) {
					/* 構成するボリューム名とホスト名、ボリュームIDがメモリ上と同じか */
					if (strncmp(global_rdev_entry->rpl_host_vol_alias[j].vol_id,
						mng_buf[i]->config_blk.host_vol_name[j].vol_id,
						HVR_MAX_VOLUME_ID) != 0 ||
					    strncmp(global_rdev_entry->rpl_host_vol_alias[j].host_name,
					    	mng_buf[i]->config_blk.host_vol_name[j].host_name,
					    	HVR_MAX_HOSTNAME) != 0 ||
					    global_rdev_entry->rpl_host_vol_alias[j].partition !=
						mng_buf[i]->config_blk.host_vol_name[j].partition) {
						karg->rc = RC_CHK_ERPLCFG;
						trc_data1.line_num = __LINE__;		/*P1010476*/
						trc_data1.rc = RC_CHK_ERPLCFG;		/*P1010476*/
						hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_CHECK_ERR, /*P1010476*/
							&trc_data1, sizeof(trc_data1));	/*P1010476*/
						goto out_unlock;
					}
					
					/* priにするホストに接続しているEBSがどちらか決定する */
					if (strncmp(mng_buf[i]->config_blk.host_vol_name[j].host_name,
						    karg->host_name, HVR_MAX_HOSTNAME) == 0) {
						pri_id = j;
						arg2->update_id = pri_id;		/*P1021150*/
					}
				}
/*P1020724 end*/
			}
			
			if (mng_buf[0]->state_blk.seqno ==
			    mng_buf[1]->state_blk.seqno) {
				/* シーケンス番号が等しい場合 */
				
				/* 読み出した両方の管理領域を比較 */
				if (mng_buf[0]->state_blk.rpl_status ==
				    	mng_buf[1]->state_blk.rpl_status &&
				    mng_buf[0]->state_blk.real_dev_status[0] ==
				    	mng_buf[1]->state_blk.real_dev_status[0] &&
				    mng_buf[0]->state_blk.real_dev_status[1] ==
				    	mng_buf[1]->state_blk.real_dev_status[1]) {
					
					/* sync(sync,sync)
					   stale(sync,stale) primaryがsync
					   以外はエラー */
					if ((mng_buf[0]->state_blk.rpl_status ==
						HVR_RPL_STATE_SYNC &&
					     mng_buf[0]->state_blk.real_dev_status[0] ==
					    	HVR_RPL_VOLSTATE_SYNC &&
					     mng_buf[0]->state_blk.real_dev_status[1] ==
					    	HVR_RPL_VOLSTATE_SYNC) ||
					    (mng_buf[0]->state_blk.rpl_status ==
						HVR_RPL_STATE_STALE &&
					     mng_buf[0]->state_blk.real_dev_status[pri_id] ==
					    	HVR_RPL_VOLSTATE_SYNC &&
					     mng_buf[0]->state_blk.real_dev_status[1 - pri_id] ==
					    	HVR_RPL_VOLSTATE_STALE)) {
						/* 動作制御オプションが一致しているか */
						for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
							rc = hvr_repli_control_opt_match_check(
								mng_buf[i],
								&global_rdev_entry->control_opt); /*P1020734*/
							if (rc != 0) {
								karg->rc = RC_CHK_EOPTION;
								trc_data1.line_num = __LINE__;	/*P1010476*/
								trc_data1.rc = RC_CHK_EOPTION;	/*P1010476*/
								hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_CHECK_ERR, /*P1010476*/
									&trc_data1, sizeof(trc_data1)); /*P1010476*/
								goto out_unlock;
							}
						}
/*P1021119 begin*/
					} else {
						karg->rc = RC_CHK_ESTATUS;
						trc_data1.line_num = __LINE__;		/*P1010476*/
						trc_data1.rc = RC_CHK_ESTATUS;		/*P1010476*/
						hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_CHECK_ERR, /*P1010476*/
							&trc_data1, sizeof(trc_data1));	/*P1010476*/
						goto out_unlock;
					}
/*P1021119 end*/
/*P1020895 begin*/
				} else if ((sorted_mng_view[0]->state_blk.rpl_status ==
						HVR_RPL_STATE_STALE) &&
					   (sorted_mng_view[0]->state_blk.real_dev_status[0] ==
						HVR_RPL_VOLSTATE_SYNC) &&
					   (sorted_mng_view[0]->state_blk.real_dev_status[1] ==
						HVR_RPL_VOLSTATE_STALE) &&
					   (sorted_mng_view[1]->state_blk.rpl_status ==
						HVR_RPL_STATE_STALE) &&
					   (sorted_mng_view[1]->state_blk.real_dev_status[0] ==
						HVR_RPL_VOLSTATE_STALE) &&
					   (sorted_mng_view[1]->state_blk.real_dev_status[1] ==
						HVR_RPL_VOLSTATE_SYNC)) {
					/* それぞれのボリュームが、自身が最新の内容だと主張するケース。
					 * スプリットブレインで運用した可能性がある
					 */
/*P1021475 begin */
					/* スプリットブレインであるので、手動の-f以外ではエラーにする。*/
					if((karg->type != TYPE_ONLINE_FORCE )) {
						/* 手動の-f以外なのでエラー */
						karg->rc = RC_ONLINE_SPLIT_BRAIN;
						trc_data1.line_num = __LINE__;
						trc_data1.rc = RC_ONLINE_SPLIT_BRAIN;
						hvr_global_trc(HVR_TRC_MAIN,
						    HVR_T_REPLI_ONLINE_CHECK_ERR,
						    &trc_data1, sizeof(trc_data1));
						goto out_unlock;
					} else {
						/* 動作制御オプションが一致しているか */
						for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
							rc = hvr_repli_control_opt_match_check(
							    mng_buf[i],
							    &global_rdev_entry->control_opt); /*P1020734*/
							if (rc != 0) {
								karg->rc = RC_CHK_EOPTION;
								trc_data1.line_num = __LINE__;	/*P1010476*/
								trc_data1.rc = RC_CHK_EOPTION;	/*P1010476*/
								hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_CHECK_ERR, /*P1010476*/
								    &trc_data1, sizeof(trc_data1)); /*P1010476*/
								goto out_unlock;
							}
						}
						/* スプリットブレインなので全面不一致のstaleにしてonlineへ　*/
						arg2->req_read_bitmap = HVR_REQ_READ_BITMAP_ON;
						karg->rc = RC_ONLINE_SUCC_SPLIT_BRAIN_STALE_ALL_UNMATCH;
						trc_data1.line_num = __LINE__;
						trc_data1.rc = RC_ONLINE_SUCC_SPLIT_BRAIN_STALE_ALL_UNMATCH;
						hvr_global_trc(HVR_TRC_MAIN,
						    HVR_T_REPLI_ONLINE_CHECK_ERR,
						    &trc_data1, sizeof(trc_data1));
						goto out_unlock;
					}
/*P1021475 end */
/*P1020895 end*/
				} else {
					karg->rc = RC_CHK_ESTATUS;
					trc_data1.line_num = __LINE__;			/*P1010476*/
					trc_data1.rc = RC_CHK_ESTATUS;			/*P1010476*/
					hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_CHECK_ERR, /*P1010476*/
						&trc_data1, sizeof(trc_data1));		/*P1010476*/
					goto out_unlock;
				}
				/*P1020726 begin*/
				/* 01-02のみ限定の処理
				 * 自己整合性回復がないため、sync(sync,sync)の場合に片側にdirtyレコードがあった
				 * ら-fの場合のみsec側をstaleにしてonlineにするため、RC_ONLINE_SUCC_DIRTY_STALE
				 * を返す。-fなしの場合はonlineをエラーとする。
				 * また、どちらもdirtyレコードがある場合は不正な状態なのでonlineをエラーとする。
				 * 一時的な処理のため、削除されることを前提としているので、既存の処理に変更を
				 * 入れないようにsync(sync,sync)を再判定してから分岐を実施する。
				 */
/*P1021156 delete*/
/*P1021156 begin */
/*P1020758 begin */
				/* 参照前に両方のdirty領域の読み込みが成功していることをチェック */
				if (arg2->dirty_succ_count != 2){	/*P1021150*/

					/* 想定外のケースになるのでエラー終了とする。 */
					karg->rc = RC_CHK_ESTATUS;
					trc_data1.line_num = __LINE__;
					trc_data1.rc = RC_CHK_ESTATUS;
					hvr_global_trc(HVR_TRC_MAIN,
						HVR_T_REPLI_ONLINE_CHECK_ERR,
						&trc_data1, sizeof(trc_data1));
					goto out_unlock;
						
				}

				/* どちらにも有効なdirtyレコードが存在する場合 */
				if(dirty_record_area[1]->record_num > 0 && 
					dirty_record_area[0]->record_num > 0) {

					/* onlineをエラー終了 */
					karg->rc = RC_CHK_ESTATUS;
					trc_data1.line_num = __LINE__;
					trc_data1.rc = RC_CHK_ESTATUS;
					hvr_global_trc(HVR_TRC_MAIN,
						HVR_T_REPLI_ONLINE_CHECK_ERR,
						&trc_data1, sizeof(trc_data1));
					goto out_unlock;
				}
				/* sync(sync,sync)を再確認 */
				if (mng_buf[0]->state_blk.rpl_status ==
					HVR_RPL_STATE_SYNC &&
					mng_buf[0]->state_blk.real_dev_status[0] ==
					HVR_RPL_VOLSTATE_SYNC &&
					mng_buf[0]->state_blk.real_dev_status[1] ==
					HVR_RPL_VOLSTATE_SYNC){
/*P1021156 end */
/*P1021156 delete*/

					/* どちらかにのみ有効なdirtyレコードが存在する場合 */
					if (dirty_record_area[1]->record_num > 0 || 
						dirty_record_area[0]->record_num > 0) {
/*P1021156 begin*/
						/* 有効なdirtyレコードの情報を取得する */	/*P1021163*/
						arg2->conv_dirty_id = 				/*P1021183*/
							hvr_get_rpldev_id_with_valid_dirty_record(dirty_record_area); /*P1021040*//*P1021150*//*P1021183*/
						arg2->req_read_bitmap = HVR_REQ_READ_BITMAP_ON;		/*P1021150*/

						/* 対向側をstaleにしてonlineにする */
						karg->rc = RC_ONLINE_SUCC_DIRTY_SYNC;	/*P1021249*/
						trc_data1.line_num = __LINE__;
						trc_data1.rc = RC_ONLINE_SUCC_DIRTY_SYNC;	/*P1021249*/
						hvr_global_trc(HVR_TRC_MAIN,
							HVR_T_REPLI_ONLINE_CHECK_ERR,
							&trc_data1, sizeof(trc_data1));
						goto out_unlock;
					}
/*P1021156 end*/
/*P1020758 end*/
/*P1021040 begin*/
				} 
				/* stale(sync,stale) case*/ 	/*P1021119*/
				else { 				/*P1021119*/
/*P1021150 delete*/
/*P1021156 begin*/
					/* セカンダリ側に有効なdirtyレコードが存在する場合 強制オプション必須とする*/
					if((dirty_record_area[1 - pri_id]->record_num > 0) && 
					   (karg->type != TYPE_ONLINE_FORCE && karg->type != TYPE_ONLINE_HAB
						&& karg->type != TYPE_RE_ONLINE)) {	/*P1021183*//*P1021203*/ 

						/* 想定外のケースになるのでエラー終了とする。 */
						karg->rc = RC_CHK_ILLEGAL_DIRTY; 	/*P1021156*/
						trc_data1.line_num = __LINE__;
						trc_data1.rc = RC_CHK_ILLEGAL_DIRTY;	/*P1021156*/
						hvr_global_trc(HVR_TRC_MAIN,
							HVR_T_REPLI_ONLINE_CHECK_ERR,
							&trc_data1, sizeof(trc_data1));
						goto out_unlock;
					} else {

						/* 有効なdirtyレコードの情報を取得する */	/*P1021163*/
						arg2->conv_dirty_id = 				/*P1021183*/
							hvr_get_rpldev_id_with_valid_dirty_record(dirty_record_area); /*P1021040*//*P1021150*//*P1021183*/
						arg2->req_read_bitmap = HVR_REQ_READ_BITMAP_ON;	/*P1021150*/
						/* 対向側をstaleにしてonlineにする */
						karg->rc = RC_ONLINE_SUCC_STALE;
						trc_data1.line_num = __LINE__;
						trc_data1.rc = RC_ONLINE_SUCC_STALE;
						hvr_global_trc(HVR_TRC_MAIN,
							HVR_T_REPLI_ONLINE_CHECK_ERR,
							&trc_data1, sizeof(trc_data1));
						goto out_unlock;
					}
/*P1020758 end*/
/*P1021156 end*/
				}
/*P1021119 delete*/
				karg->rc = RC_SUCCESS;
			} else {
				/* シーケンス番号が等しくない場合 */
				if (mng_buf[pri_id]->state_blk.seqno >
				    mng_buf[1 - pri_id]->state_blk.seqno){
/*P1021040 begin*/
/*P1021156 delete*/
					/* 参照前に両方のdirty領域の読み込みが成功していることをチェック */
					if (arg2->dirty_succ_count != 2){	/*P1021150*/

						/* 想定外のケースになるのでエラー終了とする。 */
						karg->rc = RC_CHK_ESTATUS;
						trc_data1.line_num = __LINE__;
						trc_data1.rc = RC_CHK_ESTATUS;
						hvr_global_trc(HVR_TRC_MAIN,
							HVR_T_REPLI_ONLINE_CHECK_ERR,
							&trc_data1, sizeof(trc_data1));
						goto out_unlock;
							
					}

					/* どちらにも有効なdirtyレコードが存在する場合 */
					if(dirty_record_area[1]->record_num > 0 && 
						dirty_record_area[0]->record_num > 0) {

						/* onlineをエラー終了 */
						karg->rc = RC_CHK_ESTATUS;
						trc_data1.line_num = __LINE__;
						trc_data1.rc = RC_CHK_ESTATUS;
						hvr_global_trc(HVR_TRC_MAIN,
							HVR_T_REPLI_ONLINE_CHECK_ERR,
							&trc_data1, sizeof(trc_data1));
						goto out_unlock;
					}
/*P1021040 end*/
					/* priとなるホストに接続しているEBS側のが新しい場合 */
/*P1010611 begin*/
					if (mng_buf[pri_id]->state_blk.rpl_status ==
						HVR_RPL_STATE_STALE &&
					    mng_buf[pri_id]->state_blk.real_dev_status[pri_id] ==
					    	HVR_RPL_VOLSTATE_SYNC &&
					    mng_buf[pri_id]->state_blk.real_dev_status[1 - pri_id] ==
					    	HVR_RPL_VOLSTATE_STALE) {

/*P1021150 delete*/
/*P1020725 begin*/
/*P1021113 begin*/
						/* 動作制御オプションが一致しているか */
						for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
							rc = hvr_repli_control_opt_match_check(
								mng_buf[i],
								&global_rdev_entry->control_opt); /*P1020734*/
							if (rc != 0) {
								karg->rc = RC_CHK_EOPTION;
								trc_data1.line_num = __LINE__;
								trc_data1.rc = RC_CHK_EOPTION;
								hvr_global_trc(HVR_TRC_MAIN,
									HVR_T_REPLI_ONLINE_CHECK_ERR,
									&trc_data1, sizeof(trc_data1));
								goto out_unlock;
							}
						}
/*P1021113 end*/
/*P1020725 end */
/*P1021150 delete*/
/*P1021156 begin*/
						if (mng_buf[1 - pri_id]->state_blk.rpl_status ==
							HVR_RPL_STATE_SYNC &&
						    mng_buf[1 - pri_id]->state_blk.real_dev_status[pri_id] ==
						    	HVR_RPL_VOLSTATE_SYNC &&
						    mng_buf[1 - pri_id]->state_blk.real_dev_status[1 - pri_id] ==
						    	HVR_RPL_VOLSTATE_SYNC) {

							if((dirty_record_area[pri_id]->record_num > 0) && 
							   (karg->type != TYPE_ONLINE_FORCE && karg->type != TYPE_ONLINE_HAB
								&& karg->type != TYPE_RE_ONLINE)) {	/*P1021203*/ 

								/* 想定外のケースになるのでエラー終了とする。 */
								karg->rc = RC_CHK_ILLEGAL_DIRTY; 	/*P1021156*/
								trc_data1.line_num = __LINE__;
								trc_data1.rc = RC_CHK_ILLEGAL_DIRTY;	/*P1021156*/
								hvr_global_trc(HVR_TRC_MAIN,
									HVR_T_REPLI_ONLINE_CHECK_ERR,
								&trc_data1, sizeof(trc_data1));
								goto out_unlock;
							}

							arg2->req_read_bitmap = HVR_REQ_READ_BITMAP_ON;
							/* 有効なdirtyレコードの情報を取得する */	/*P1021163*/
							arg2->conv_dirty_id = 				/*P1021183*/
								hvr_get_rpldev_id_with_valid_dirty_record(dirty_record_area); /*P1021040*//*P1021150*//*P1021183*/

							/* rpl_staus:stale (real_dev_status:sync,stale)で
						    	 * オンラインに成功する */
							karg->rc = RC_ONLINE_SUCC_STALE;
/*P1021539 delete*/
						} else {
							/* rpl_status:stale (real_dev_status:sync,stale)でオンラインに成功する */
							karg->rc = RC_ONLINE_SUCC_STALE_ALL_UNMATCH; /*P1010624*//*P1020730*//*P1020969*//*P1021156*/
						}
/*P1010611 end*/
					} else if (
					    mng_buf[pri_id]->state_blk.rpl_status ==	/*P1021539*/
						HVR_RPL_STATE_SYNC &&
					    mng_buf[pri_id]->state_blk.real_dev_status[pri_id] ==	/*P1021539*/
					    	HVR_RPL_VOLSTATE_SYNC &&
					    mng_buf[pri_id]->state_blk.real_dev_status[1 - pri_id] ==	/*P1021539*/
					    	HVR_RPL_VOLSTATE_SYNC) {
/*P1021150 delete*/
/*P1020725 begin*/
/*P1021113 begin*/
/*P1021156 begin*/
						/* 動作制御オプションが一致しているか */
						for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
							rc = hvr_repli_control_opt_match_check(
								mng_buf[i],
								&global_rdev_entry->control_opt); /*P1020734*/
							if (rc != 0) {
								karg->rc = RC_CHK_EOPTION;
								trc_data1.line_num = __LINE__;
								trc_data1.rc = RC_CHK_EOPTION;
								hvr_global_trc(HVR_TRC_MAIN,
									HVR_T_REPLI_ONLINE_CHECK_ERR,
									&trc_data1, sizeof(trc_data1));
								goto out_unlock;
							}
						}
/*P1021113 end*/
/*P1020725 end*/
/*P1021150 delete*/
/*P1021040 begin*/
						/* sync(sync,sync)はsecをstaleにしてOK */
/*P1021150 delete*/
/*P1021040 end*/
/*P1021156 begin*/
						/*P1010624 begin*/
						/*! 本来であれば以下の状態でonlineを成功させる
						 *  hvrR: rpl status = stale
						 *  EBS1: activity = on-pri,real_dev_status = sync
						 *  EBS2: activity = on-dis,real_dev_status = stale
						 *  しかし01-01ではfオプションを指定しても
						 *  オンライン不可とする(制限事項)
						 */
						/*P1010624 end*/
						arg2->req_read_bitmap = HVR_REQ_READ_BITMAP_ON;
						karg->rc = RC_ONLINE_SUCC_SPLIT_STALE_ALL_UNMATCH;	/*P1010624*//*P1020730*//*P1020969*//*P1021156*/
						trc_data1.line_num = __LINE__;
						trc_data1.rc = RC_ONLINE_SUCC_SPLIT_STALE_ALL_UNMATCH; /*P1010624*//*P1020730*//*P1020969*//*P1021156*/
						hvr_global_trc(HVR_TRC_MAIN,
							HVR_T_REPLI_ONLINE_CHECK_ERR,
							&trc_data1, sizeof(trc_data1));
						goto out_unlock;			/*P1010624*/
/*P1021156 end*/
/*P1021156 delete*/
					} else {
						karg->rc = RC_CHK_ESTATUS;
						trc_data1.line_num = __LINE__;		/*P1010476*/
						trc_data1.rc = RC_CHK_ESTATUS;		/*P1010476*/
						hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_CHECK_ERR, /*P1010476*/
							&trc_data1, sizeof(trc_data1));	/*P1010476*/
					}
				} else {
/*P1021489 begin */	
					/* シーケンス番号がpri側が小さい場合			 *P1021539*
					 * pri側がstale(sync,stale)またはsync(sync,sync)の場合は *P1021539*
					 * 強制onlineの場合は全面不一致のstaleにしてonline成功。 *P1021539*
					 */
					if ((mng_buf[pri_id]->state_blk.rpl_status ==
					    HVR_RPL_STATE_STALE) &&
					    (mng_buf[pri_id]->state_blk.real_dev_status[pri_id] ==
					    HVR_RPL_VOLSTATE_SYNC) &&
					    (mng_buf[pri_id]->state_blk.real_dev_status[1 - pri_id] ==
					    HVR_RPL_VOLSTATE_STALE) ||			/*P1021553*/
					    (mng_buf[pri_id]->state_blk.rpl_status ==	/*P1021539*/
					    HVR_RPL_STATE_SYNC) &&			/*P1021539*/
					    (mng_buf[pri_id]->state_blk.real_dev_status[pri_id] == /*P1021539*/
					    HVR_RPL_STATE_SYNC) &&			/*P1021539*/
					    (mng_buf[pri_id]->state_blk.real_dev_status[1 - pri_id] == /*P1021539*/
					    HVR_RPL_VOLSTATE_SYNC)) {
							
						/* スプリットブレインである可能性があるので、手動の-f以外
						 * ではエラーにする。
						 */
						if((karg->type != TYPE_ONLINE_FORCE )) {
							/* 手動の-f以外なのでエラー */
							karg->rc = RC_ONLINE_SPLIT_BRAIN;
							trc_data1.line_num = __LINE__;
							trc_data1.rc = RC_ONLINE_SPLIT_BRAIN;
							hvr_global_trc(HVR_TRC_MAIN,
							    HVR_T_REPLI_ONLINE_CHECK_ERR,
							    &trc_data1, sizeof(trc_data1));
							goto out_unlock;
						} else {
							/* 動作制御オプションが一致しているか */
							for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
								rc = hvr_repli_control_opt_match_check(
								    mng_buf[i],
								    &global_rdev_entry->control_opt);
								if (rc != 0) {
									karg->rc = RC_CHK_EOPTION;
									trc_data1.line_num = __LINE__;
									trc_data1.rc = RC_CHK_EOPTION;
									hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_CHECK_ERR, /*P1010476*/
									    &trc_data1, sizeof(trc_data1));
									goto out_unlock;
								}
							}
							/* スプリットブレインである可能性があるため、
							 * 全面不一致のstaleにしてonlineへ
							 */
							arg2->req_read_bitmap = HVR_REQ_READ_BITMAP_ON;
							karg->rc = RC_ONLINE_SUCC_SPLIT_BRAIN_STALE_ALL_UNMATCH;
							trc_data1.line_num = __LINE__;
							trc_data1.rc = RC_ONLINE_SUCC_SPLIT_BRAIN_STALE_ALL_UNMATCH;
							hvr_global_trc(HVR_TRC_MAIN,
							    HVR_T_REPLI_ONLINE_CHECK_ERR,
							    &trc_data1, sizeof(trc_data1));
							goto out_unlock;
						}
					} else {
						karg->rc = RC_CHK_EPRI_SEQ_OLD;		/*P1021106*//*P1021156*/
						trc_data1.line_num = __LINE__;			/*P1010476*/
						trc_data1.rc = RC_CHK_EPRI_SEQ_OLD;		/*P1010476*//*P1021106*//*P1021156*/
						hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_CHECK_ERR, /*P1010476*/
						    &trc_data1, sizeof(trc_data1));		/*P1010476*/
						goto out_unlock;
					}
/*P1021489 end */
				}
			}
		}
	} else if (arg2->succ_count < global_rdev_entry->rpl_count) {	/*P1021150*/
		/* 一部の管理領域の読み込みに成功 */
		/* 読み込みできたほうの配列を決定 */
		if (mng_buf[0] != NULL) {
			i = 0;
		} else {
			i = 1;
		}
		
		/* 読み込み成功したEBSがpriにするホストに接続していなければエラー */
		if (strncmp(mng_buf[i]->config_blk.host_vol_name[hvdev[i]->rpl_id].host_name,	/*P1020723*/
			    karg->host_name,
			    HVR_MAX_HOSTNAME) != 0) {
			karg->rc = RC_EIO;
			goto out_unlock;
		}
		pri_id = i;	/*P1021150*/
		arg2->update_id = pri_id;	/*P1021150*/
		
		if (mng_buf[i]->state_blk.rpl_status ==
				HVR_RPL_STATE_STALE &&
		    mng_buf[i]->state_blk.real_dev_status[i] ==
			    	HVR_RPL_VOLSTATE_SYNC &&
		    mng_buf[i]->state_blk.real_dev_status[1 - i] ==
			    	HVR_RPL_VOLSTATE_STALE) {
/*P1020725 begin*/
			/* 動作制御オプションが一致しているか */
			rc = hvr_repli_control_opt_match_check(
				mng_buf[i],				/*P1021150*/
				&global_rdev_entry->control_opt);	/*P1020734*/
			if (rc != 0) {
				karg->rc = RC_CHK_EOPTION;
				trc_data1.line_num = __LINE__;
				trc_data1.rc = RC_CHK_EOPTION;
				hvr_global_trc(HVR_TRC_MAIN,
					HVR_T_REPLI_ONLINE_CHECK_ERR,
					&trc_data1, sizeof(trc_data1));
				goto out_unlock;
			}
/*P1020725 end*/
		    	/* stale(sync,stale) primaryがsyncはOK */
/*P1021040 begin*/
/*P1021150 delete*/
/*P1021150 begin*/
			/* 有効なdirtyレコードの情報を取得する */	/*P1021163*/
			arg2->conv_dirty_id = hvr_valid_dirty_record_area(dirty_record_area, i);	/*P1021183*/
			arg2->req_read_bitmap = HVR_REQ_READ_BITMAP_ON;
/*P1021150 end*/
/*P1021040 end*/
/*P1021156 begin*/
			if (arg2->is_disconn == 0) {
				/* ネットワーク障害以外 */
				karg->rc = RC_ONLINE_SUCC_STALE;
			} else {
				/* ネットワーク障害 */
				karg->rc = RC_ONLINE_SUCC_STALE_DISCONNECT;
			}
/*P1021156 end*/
			trc_data1.line_num = __LINE__;			/*P1021174*/
			trc_data1.rc = karg->rc;			/*P1021174*/
			hvr_global_trc(HVR_TRC_MAIN, 			/*P1021174*/
				HVR_T_REPLI_ONLINE_CHECK_ERR,		/*P1021174*/
				&trc_data1, sizeof(trc_data1));		/*P1021174*/
		} else if (
		    mng_buf[i]->state_blk.rpl_status ==
				HVR_RPL_STATE_SYNC &&
		    mng_buf[i]->state_blk.real_dev_status[i] ==
			    	HVR_RPL_VOLSTATE_SYNC &&
		    mng_buf[i]->state_blk.real_dev_status[1 - i] ==
			    	HVR_RPL_VOLSTATE_SYNC) {
		    	/* sync(sync,sync)はsecをstaleにしてOK */
/*P1021150 delete*/
/*P1010614 begin*/
			/* 2vol構成で片方のvolが読み込めなかった場合
			 * sync状態でも-fやtypeの設定なしで、secをstaleにして
			 * online可にする 
			 */
/*P1021484 delete */
/*P1020725 begin*/
			/* 動作制御オプションが一致しているか */
			rc = hvr_repli_control_opt_match_check(
				mng_buf[pri_id],
				&global_rdev_entry->control_opt);	/*P1020734*/
			if (rc != 0) {
				karg->rc = RC_CHK_EOPTION;
				trc_data1.line_num = __LINE__;
				trc_data1.rc = RC_CHK_EOPTION;
				hvr_global_trc(HVR_TRC_MAIN,
					HVR_T_REPLI_ONLINE_CHECK_ERR,
					&trc_data1, sizeof(trc_data1));
				goto out_unlock;
			}
/*P1020725 end*/
			/*P1010624 begin*/
			/*! 本来であれば以下の状態でonlineを成功させる
			 *  hvrR: rpl status = stale
			 *  EBS1: activity = on-pri,real_dev_status = sync
			 *  EBS2: activity = on-dis,real_dev_status = stale
			 *  しかし01-01ではfオプションを指定しても
			 *  オンライン不可とする(制限事項)
			 */
			/*P1010624 end*/
			/*P1020810 begin*/
			/*! sync(sync,sync)状態でsec側の管理領域が読めない
			 *  通信障害のため、on-disでオンラインにする
			 *  hvrR: rpl status = stale
			 *  EBS1: activity = on-pri,real_dev_status = sync
			 *  EBS2: activity = on-dis,real_dev_status = stale
			 */
			/*P1020810 end*/
/*P1021081 begin*/
			/* 管理領域を読めなかった要因が
			 * ネットワーク障害ならノードを切り離す
			 * ネットワーク障害以外ならノードを切り離さない
			 */
			if (arg2->is_disconn == 0) {		/*P1021150*/
			/* ネットワーク障害以外 */
				karg->rc = RC_ONLINE_SUCC_SPLIT_STALE;		/*P1021156*/
				trc_data1.line_num = __LINE__;
				trc_data1.rc = RC_ONLINE_SUCC_SPLIT_STALE;	/*P1021156*/
				hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_REPLI_ONLINE_CHECK_ERR,
					&trc_data1, sizeof(trc_data1));
			} else {
				/* ネットワーク障害 */
				karg->rc = RC_ONLINE_SUCC_SPLIT_DISCONNECT;	/*P1010624*//*P1020730*//*P1020810*//*P1020969*/
				trc_data1.line_num = __LINE__;
				trc_data1.rc = RC_ONLINE_SUCC_SPLIT_DISCONNECT;	/*P1010624*//*P1020730*//*P1020810*//*P1020969*/
				hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_REPLI_ONLINE_CHECK_ERR,
					&trc_data1, sizeof(trc_data1));
			}
/*P1021081 end*/
/*P1021040 begin*/
/*P1021150 begin*/
			arg2->req_read_bitmap = HVR_REQ_READ_BITMAP_ON;
			/* 有効なdirtyレコードの情報を取得する */	/*P1021163*/
			arg2->conv_dirty_id = hvr_valid_dirty_record_area(dirty_record_area, i);	/*P1021183*/
/*P1021150 end*/
/*P1021040 end*/
/*P1021484 delete */
			goto out_unlock;
/*P1010614 end*/
/*P1021156 begin*/
		} else if (mng_buf[i]->state_blk.real_dev_status[i] == 
				HVR_RPL_VOLSTATE_STALE &&
		 	   mng_buf[i]->state_blk.real_dev_status[1 - i] == 
				HVR_RPL_VOLSTATE_SYNC) {
			karg->rc = RC_CHK_EPRI_STALE;
			trc_data1.line_num = __LINE__;
			trc_data1.rc = RC_CHK_EPRI_STALE;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_CHECK_ERR,
				&trc_data1, sizeof(trc_data1));
			goto out_unlock;
/*P1021156 end*/
		} else {
			karg->rc = RC_CHK_ESTATUS;
			goto out_unlock;
		}
	} else {
		karg->rc = RC_EIO;
		goto out_unlock;
	}

//	karg->rc = RC_SUCCESS;

out_unlock:
	hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);

out:
/*P1020834 begin*/
/*P1021150 delete*/
/*P1020834 end*/
/*P1021150 delete*/

	return(karg->rc);

}
/*P1021203 begin*/
/*# ****************************************************************************
相手側のホストのdsm_host_idを取得する

返り値
 -1：相手側のホストのdsm_host_idを取得できなかった場合
 上記以外 : 相手側のホストのdsm_host_idを返す

ロック
 必須条件:      rpl_dev_lock
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
*******************************************************************************/
int hvr_get_other_dsm_host_id(const char *host_name, int hrdev_id)
{
	int i;
	int id;
	struct hvr_base	*base;


	base = hvr_get_hvr_base();

	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (base->cluster.host[i] != NULL) {
			if (strncmp(base->cluster.host[i]->hostname,
				    host_name,
				    HVR_MAX_HOSTNAME) != 0) {
				id = hvr_get_dsm_host_by_hostname(
					base->cluster.host[i]->hostname,
					hrdev_id);
				if (id == -1) {
					return -1;
				}
				return id;
			}
		}
	}
	return -1;
}
/*# ****************************************************************************
管理領域をボリュームから読み込む

返り値
 RC_DSM_ERR: DSMの更新に失敗した場合
 RC_ENOMEM: メモリ不足でバッファの確保に失敗した場合
 RC_EIO: 管理領域の読み込みに失敗した場合
 0: 正常終了

ロック
 必須条件:      無し
 確保解放:      cluster_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
*******************************************************************************/
int hvr_load_rpl_mng_areas(
	struct hvr_vol_device *hvdev[HVR_RPL_MAX_DEV],
	char *iobuf[HVR_RPL_MAX_DEV],
	struct hvr_repli_online_check_arg *online_check,
	enum hvr_cluster_stat clst_stat)	/*P1021475*/
{
	int i;
	int rc;
	int j;							/*P1020895*/

	/* バッファ確保 */
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
		iobuf[i] = (char *)kmalloc(
			sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM,
			GFP_KERNEL);

		if (iobuf[i] == NULL) {
			return RC_ENOMEM;
		}
		memset(iobuf[i], 0, sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);
	}

	/* レプリケーション用擬似デバイスを構成するvolの管理領域を読み込む */
	online_check->succ_count = 0;
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
		if (hvdev[i] != NULL) {
			/* 管理領域を取得 */
			rc = hvr_ioctl_rpl_mng_io(hvdev[i],
				online_check->mng_lba[i] + HVR_RPLMNG_TBL_OFFSET,
				iobuf[i],
				sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM,
				DMA_FROM_DEVICE, 0);

			if (rc == 0) {
				/* 取得成功 */
				online_check->mng_buf[i] =
					hvr_check_valid_rplmng(hvdev[i], iobuf[i]);
			
				if (online_check->mng_buf[i] != NULL) {
					online_check->succ_count++;
					/* 取得成功のIDをセット */
					online_check->pri_id = i;
				}
			} else if ((rc == -ETIMEDOUT) ||
				   (rc == -ENOTCONN )) {
				/* ネットワーク障害 */
				online_check->is_disconn = 1;
			}
/*P1021475 begin */
		} else {
			/* 管理領域の読み込みない構成のためvdevが構成されなかった。 */
			if (clst_stat == HVR_CLST_STAT_READY_S) {
				/* Ready(S)の場合、ネットワーク障害とみなす */
				online_check->is_disconn = 1;
			}
		}
/*P1021475 end */
	}
	
/*P1020895 begin*/
	/* 読み込んだ管理領域をconfig_blk.host_vol_name[]順に並べる */
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		/* 01-02時点では、host_vol_nameは[0..1]のみが使用されるので、
		 * HVR_RPL_MAX_DEV (= 2)までを対象にする。
		 * 4ホストのクラスタ構成のサポート時に見直し要
		 */
		if (i >= HVR_RPL_MAX_DEV) {
			break;
		}
		for (j = 0; j < HVR_RPL_MAX_DEV; j++) {
			if ((hvdev[j] == NULL) || (online_check->mng_buf[j] == NULL)) {
				continue;
			}
			/* それぞれの管理領域の内容に従って自身を配置する */
			if (strncmp(online_check->mng_buf[j]->config_blk.host_vol_name[i].vol_id,
					hvdev[j]->serial_number,
					HVR_MAX_VOLUME_ID + 1) == 0) {
				online_check->sorted_mng_view[i] = online_check->mng_buf[j];
			}
		}
	}
/*P1020895 end*/

	/* すべての管理領域の読み込みに失敗したらエラー */
	if (online_check->succ_count == 0) {
		return RC_EIO;
	}
	return 0;
}

/*# ****************************************************************************
dirty領域をボリュームから読み込む

返り値
 RC_DSM_ERR: DSMの更新に失敗した場合
 RC_ENOMEM: メモリ不足でバッファの確保に失敗した場合
 RC_EIO: dirty領域の読み込みに失敗した場合
 0: 正常終了

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
*******************************************************************************/
int hvr_load_dirty_areas(
	struct hvr_vol_device *hvdev[HVR_RPL_MAX_DEV],		/* i  : onlineにするhvrRのhvr_vol_device構造体 */
	char *dirty_record_iobuf[HVR_RPL_MAX_DEV],
	struct hvr_repli_online_check_arg *online_check)
{
	int 			rc;		/* 返り値 */
	int			i;
	int			check_rc;
	
	/* バッファ確保 */
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
		dirty_record_iobuf[i] = (char *)kmalloc(
			sizeof(struct hvr_dirty_record_area), 
			GFP_KERNEL);
		
		if (dirty_record_iobuf[i] == NULL) {
			return RC_ENOMEM;
		}
		memset(dirty_record_iobuf[i], 0, sizeof(struct hvr_dirty_record_area));
	}
	
	/* レプリケーション用擬似デバイスを構成するvolのdirty領域を読み込む  */
	online_check->dirty_succ_count = 0;
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
		if (hvdev[i] != NULL) {	
			/* dirty領域を取得 */
			rc = hvr_ioctl_rpl_mng_io(hvdev[i],
				online_check->mng_lba[i] + HVR_RPLMNG_DIRTY_OFFSET, 
				dirty_record_iobuf[i], 
				sizeof(struct hvr_dirty_record_area), 
				DMA_FROM_DEVICE, 0);
			
			if (rc == 0) {
				/* 繰り返しキャストしないように変数に置き換え */
				online_check->dirty_record_area[i] = 
					(struct hvr_dirty_record_area *)dirty_record_iobuf[i];
				
				/* 取得したdirty領域の妥当性を確認する */
				check_rc = hvr_validity_check_dirty_data(
						hvdev[i], 
						online_check->dirty_record_area[i], 
						online_check->mng_lba[i]);
				
				if (check_rc == 0) {
					/* 取得成功でカウントアップ */
					online_check->dirty_succ_count++;
				}
			}
		}
	}
	
	/* すべてのdirty領域の読み込みに失敗したらエラー */
	if (online_check->dirty_succ_count == 0) {
		return RC_EIO;
	}

	return 0;
}
/*P1021229 delete*/

/*# ****************************************************************************
hvr_repli_online_checkの結果、エラーケースと判定する。
以下の正常ケース以外の場合エラーとする。
 - RC_SUCCESS
 - RC_ONLINE_SUCC_SPLIT_STALE
 - RC_ONLINE_SUCC_DIRTY_STALE
 - RC_ONLINE_SUCC_SPLIT_DISCONNECT
 - RC_ONLINE_SUCC_SPLIT_STALE_ALL_UNMATCH
 - RC_ONLINE_SUCC_STALE_ALL_UNMATCH
 - RC_ONLINE_SUCC_STALE_DISCONNECT
 - RC_ONLINE_SUCC_SPLIT_BRAIN_STALE_ALL_UNMATCH
 - RC_ONLINE_SUCC_SINGLE
 - RC_ONLINE_SUCC_STALE

返り値
 1:     エラー判定
 0:     正常判定

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し
特記事項
 再onlineの場合、hvr_repli_online_checkの結果から再online対象が切断されていると判断
 できる場合は、再onlineを実施しないため、ここでエラーとする。

*******************************************************************************/
int hvr_is_online_error_case(int rc, struct hvr_repli_online_arg *karg)		/*P1021494*/
{
	/* 通常時のエラー判定 */
	if ((rc != RC_SUCCESS) &&
	    (rc != RC_ONLINE_SUCC_SPLIT_STALE) &&		/*P1010614*//*P1020969*/
	    (rc != RC_ONLINE_SUCC_DIRTY_STALE) &&		/*P1020969*/
		(rc != RC_ONLINE_SUCC_DIRTY_SYNC) &&			/*P1021249*/
		(rc != RC_ONLINE_SUCC_SPLIT_DISCONNECT) &&		/*P1020810*//*P1020969*/
	    (rc != RC_ONLINE_SUCC_SPLIT_STALE_ALL_UNMATCH) &&	/*P1021150*/
	    (rc != RC_ONLINE_SUCC_STALE_ALL_UNMATCH) &&		/*P1021150*/
	    (rc != RC_ONLINE_SUCC_STALE_DISCONNECT)  &&		/*P1021150*/
	    (rc != RC_ONLINE_SUCC_SPLIT_BRAIN_STALE_ALL_UNMATCH) && /*P1021475*/
	    (rc != RC_ONLINE_SUCC_SINGLE) &&			/*P1021475*/
	    (rc != RC_ONLINE_SUCC_STALE_SINGLE) &&			/*P1021488*/
	    (rc != RC_ONLINE_SUCC_STALE)) {			/*P1010611*/
		return 1;	/* エラー判定 */
/*P1021290 begin*/
	}
	
	/* 再onlineの場合 on-disとなる結果の場合にはエラーとする。*/
	if (karg->type == TYPE_RE_ONLINE) {
		if ((rc == RC_ONLINE_SUCC_SPLIT_DISCONNECT) 
		    || (rc == RC_ONLINE_SUCC_STALE_DISCONNECT)) {
			/* 再onlineの対象が切断されている場合エラーとする */
			return 1;
		}	
	}
/*P1021290 end*/
	return 0;	/* 正常判定 */
}
/*P1021582 begin*/
/*# ****************************************************************************
系切替やhabchdevのrw化、reconnect等による擬似デバイスの再onlineの処理結果を、
正常終了とみなして良いかを再判定する

返り値
 RC_SUCCESS:   運用継続可能な結果であり、コマンド全体では成功とみなして良い
 上記以外:     運用継続不可が想定される結果であり、コマンド全体でも失敗|警告とすべき

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し
特記事項
 無し
*******************************************************************************/
int hvr_is_operationally_online(int rc)
{
	/* 再onlineの処理結果が運用継続可能な結果の場合、
	 * コマンドでは成功(RC_SUCCESS)とみなす
	 */
	if((rc == RC_SUCCESS) ||
	   (rc == RC_ONLINE_SUCC_DIRTY_SYNC) ||
	   (rc == RC_ONLINE_SUCC_DIRTY_STALE)||
	   (rc == RC_ONLINE_SUCC_SINGLE) ||
	   (rc == RC_ONLINE_SUCC_SPLIT_BRAIN_STALE_ALL_UNMATCH) ||
	   (rc == RC_ONLINE_SUCC_SPLIT_DISCONNECT) ||
	   (rc == RC_ONLINE_SUCC_SPLIT_STALE) ||
	   (rc == RC_ONLINE_SUCC_SPLIT_STALE_ALL_UNMATCH) ||
	   (rc == RC_ONLINE_SUCC_STALE) ||
	   (rc == RC_ONLINE_SUCC_STALE_ALL_UNMATCH) ||
	   (rc == RC_ONLINE_SUCC_STALE_DISCONNECT) ||
	   (rc == RC_ONLINE_SUCC_STALE_SINGLE)){
	   	return RC_SUCCESS;
	}
	return rc;
}
/*# ****************************************************************************
reonlineによる疑似デバイスの再onlineの結果から、
正常終了とみなして良いかを再判定する

返り値
 RC_SUCCESS:   運用継続可能な状態であり、コマンド全体では成功とみなして良い
 上記以外:     運用継続不可が想定される結果であり、コマンド全体でも失敗|警告とすべき

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し
特記事項
 無し
*******************************************************************************/
int hvr_is_operationally_reonline(int rc)
{
	int reonline_rc;
	
	/* 擬似デバイスの再onlineの処理結果を、正常終了とみなして良いかを再判定する */
	reonline_rc = hvr_is_operationally_online(rc);
	
	/* 再onlineの処理結果により、再online対象が切断されていると判断できる場合は
	 * 運用継続不可とし、コマンドでは異常終了とみなす
	 */
	if((rc == RC_ONLINE_SUCC_SPLIT_DISCONNECT) ||
	   (rc == RC_ONLINE_SUCC_STALE_DISCONNECT)) {
	   	return rc;
	}
	return reonline_rc;
}
/*P1021582 end*/
/*# ****************************************************************************
1EBS構成時のホスト状態判定処理を関数化
onlineにするホストと相手のホストの状態からonlineにできないケースを判定する。

以下のケースはオンラインにできないとする。
- 指定されたホストがon-pri、相手ホストがon-disの場合 (-f指定なしの場合)
- 指定されたホストがon-dis、相手ホストがon-priの場合
- 上記以外の組み合わせ（その他はエラーとする）

返り値
 0:     正常終了
 1:     正常値以外

ロック
 必須条件:      dsm_rdev->rpl_dev_lock済み
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 再onlineでない場合のケースに実行される。

*******************************************************************************/
int hvr_check_1ebs_online_conditions(
	struct hvr_dsm_rdev_entry *global_rdev_entry,
	int dsm_host_id_pri,
	int dsm_host_id_other,
	struct hvr_repli_online_arg *karg)
{
	struct hvr_t_ioctl_repli_online_error trc_data1;	/* オンライン処理中エラー用トレース */
	
	/* 指定されたホストと相手がofflineの場合 */
	if (global_rdev_entry->rdev_each_host[dsm_host_id_pri].activity
		== HVR_RPL_ACT_OFFLINE &&
		global_rdev_entry->rdev_each_host[dsm_host_id_other].activity
		== HVR_RPL_ACT_OFFLINE) {
		/* 処理続行 */
		return 0;
	}
	/* 指定されたホストがon-pri,相手がon-disの場合 */
	else if (global_rdev_entry->rdev_each_host[dsm_host_id_pri].activity
		== HVR_RPL_ACT_ONLINE_PRIMARY &&
		global_rdev_entry->rdev_each_host[dsm_host_id_other].activity
		== HVR_RPL_ACT_ONLINE_DISABLE) {
		/* 強制online出なければエラー */
		if (karg->type != TYPE_ONLINE_FORCE && karg->type != TYPE_ONLINE_HAB) { /*P1021006*/
			karg->rc = RC_ONLINE_ALREADY;
			trc_data1.rc = RC_ONLINE_ALREADY;   /*P1010563*/
			trc_data1.line_num = __LINE__;      /*P1010563*/
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR, /*P1010563*/
				&trc_data1, sizeof(trc_data1));  /*P1010563*/
			return 1;
		}
		return 0;
	}
	/* 指定されたホストがon-dis,相手がon-priの場合 */
	else if (global_rdev_entry->rdev_each_host[dsm_host_id_pri].activity
		== HVR_RPL_ACT_ONLINE_DISABLE &&
		global_rdev_entry->rdev_each_host[dsm_host_id_other].activity
		== HVR_RPL_ACT_ONLINE_PRIMARY) {
		karg->rc = RC_ONLINE_DISABLE;
		trc_data1.rc = RC_ONLINE_DISABLE;      /*P1010563*/
		trc_data1.line_num = __LINE__;        /*P1010563*/
        	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR, /*P1010563*/
        	    &trc_data1, sizeof(trc_data1));     /*P1010563*/
        	return 1;
	}
	else {
		karg->rc = RC_ERROR;                   /*P1020970*/
		trc_data1.rc = RC_ERROR;              /*P1010563*//*P1020970*/
		trc_data1.line_num = __LINE__;        /*P1010563*/
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR, /*P1010563*/
			&trc_data1, sizeof(trc_data1));    /*P1010563*/
		return 1;
	}
}

/*# ****************************************************************************
2EBS構成時のホスト状態判定処理を関数
onlineにするホストと相手のホストの状態からonlineにできないケースを判定する。

以下のケースはオンラインにできないとする。
- 指定されたホストがon-pri、相手ホストがon-secまたはon-disの場合(-f指定なしの場合)
- 指定されたホストがon-sec、相手ホストがon-priの場合(-f指定なしの場合)
- 指定されたホストがon-dis、相手ホストがon-priの場合
上記以外の組み合わせ（その他はエラーとする）

返り値
 0:     正常終了
 1:     正常値以外

ロック
 必須条件:      dsm_rdev->rpl_dev_lock済み
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
int hvr_check_2ebs_online_conditions(
	struct hvr_dsm_rdev_entry *global_rdev_entry,
	int dsm_host_id_pri,
	int dsm_host_id_other,
	struct hvr_repli_online_arg *karg)
{
	struct hvr_t_ioctl_repli_online_error trc_data1;	/* オンライン処理中エラー用トレース */

	/* 指定されたホストと相手がofflineの場合 */
	if (global_rdev_entry->rdev_each_host[dsm_host_id_pri].activity == HVR_RPL_ACT_OFFLINE &&
	    global_rdev_entry->rdev_each_host[dsm_host_id_other].activity == HVR_RPL_ACT_OFFLINE) {
		/* 処理続行 */
		return 0;
	}
	/* 指定されたホストがon-pri,相手がon-sec or on-disの場合 */
	if (global_rdev_entry->rdev_each_host[dsm_host_id_pri].activity == HVR_RPL_ACT_ONLINE_PRIMARY &&
	    (global_rdev_entry->rdev_each_host[dsm_host_id_other].activity == HVR_RPL_ACT_ONLINE_SECONDARY ||
	     global_rdev_entry->rdev_each_host[dsm_host_id_other].activity == HVR_RPL_ACT_ONLINE_DISABLE)) {
		/* 強制online出なければエラー */
		if (karg->type != TYPE_ONLINE_FORCE && karg->type != TYPE_ONLINE_HAB
			&& karg->type != TYPE_RE_ONLINE) {	/*P1021006*/
			karg->rc = RC_ONLINE_ALREADY;
			trc_data1.rc = RC_ONLINE_ALREADY;	/*P1010563*/
			trc_data1.line_num = __LINE__;	/*P1010563*/
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR,	/*P1010563*/
			    &trc_data1, sizeof(trc_data1));	/*P1010563*/
			return 1;
		}
		return 0;
	}
	/* 指定されたホストがon-sec,相手がon-priの場合 */
	if (global_rdev_entry->rdev_each_host[dsm_host_id_pri].activity == HVR_RPL_ACT_ONLINE_SECONDARY &&
	    global_rdev_entry->rdev_each_host[dsm_host_id_other].activity == HVR_RPL_ACT_ONLINE_PRIMARY) {
		/* 強制online出なければエラー */
		if (karg->type != TYPE_ONLINE_FORCE && karg->type != TYPE_ONLINE_HAB
			&& karg->type != TYPE_RE_ONLINE) {	/*P1021006*/
			karg->rc = RC_ONLINE_ALREADY;
			trc_data1.rc = RC_ONLINE_ALREADY;	/*P1010563*/
			trc_data1.line_num = __LINE__;	/*P1010563*/
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR,	/*P1010563*/
			    &trc_data1, sizeof(trc_data1));	/*P1010563*/
			return 1;
		}
		return 0;
	}
	/* 指定されたホストがon-dis,相手がon-priの場合 */
	if (global_rdev_entry->rdev_each_host[dsm_host_id_pri].activity == HVR_RPL_ACT_ONLINE_DISABLE &&
	    global_rdev_entry->rdev_each_host[dsm_host_id_other].activity == HVR_RPL_ACT_ONLINE_PRIMARY) {
		karg->rc = RC_ONLINE_DISABLE;
		trc_data1.rc = RC_ONLINE_DISABLE;	/*P1010563*/
		trc_data1.line_num = __LINE__;	/*P1010563*/
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR,	/*P1010563*/
			&trc_data1, sizeof(trc_data1));	/*P1010563*/
		return 1;
	}
	/* その他はエラー */
	karg->rc = RC_ERROR;
	trc_data1.rc = RC_ERROR;	/*P1010563*//*P1020970*/
	trc_data1.line_num = __LINE__;	/*P1010563*/
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR,	/*P1010563*/
	    &trc_data1, sizeof(trc_data1));	/*P1010563*/
	return 1;
}
/*# ****************************************************************************
差分ビットマップの読み込みを実施して、メモリ上のhrdev->rinfo.diff_bm_infoに設定する。

返り値
 0:     正常終了
 RC_ENOMEM:     メモリの確保に失敗
 RC_EIO:        差分ビットマップの読み込みに失敗

ロック
 必須条件:      無し
 確保解放:      hrdev->hrdev_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし		

*******************************************************************************/
int hvr_load_and_set_diff_bitmap(
	struct hvr_rpl_device *hrdev,	/* i  : onlineにするhvrRのhvr_rpl_device構造体 */
	struct hvr_vol_device *src_dev,	/* i  : 差分ビットマップの読み込み元デバイス */
	unsigned long long bitmap_lba)	/* i  : 差分ビットマップのLBA */
{
	char *bitmap_iobuf = NULL;
	struct hvr_diff_bitmap_area *diff_bitmap_area;
	unsigned long irq;
	int rc;

	rc = 0;

	/* 差分ビットマップ用バッファ確保 */
	bitmap_iobuf = (char *)vmalloc(sizeof(struct hvr_diff_bitmap_area));
	if (bitmap_iobuf == NULL) {
		return RC_ENOMEM;
	}
	memset(bitmap_iobuf, 0, sizeof(struct hvr_diff_bitmap_area));

	/* src_devから差分ビットマップを読み込む */
	rc = hvr_ioctl_repli_bitmap_io(
			hrdev,
			src_dev,
			bitmap_lba,
			bitmap_iobuf,
			DMA_FROM_DEVICE,			/*P1021130*/
			0);					/*P1021130*/
	if (rc != 0) {
		vfree(bitmap_iobuf);
		return RC_EIO;
	}

	diff_bitmap_area = (struct hvr_diff_bitmap_area *)bitmap_iobuf;

	/* 差分ビットマップをメモリ上に反映する */
	spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
	memcpy(&(hrdev->rinfo.diff_bm_info->diff_on_vol.diff_bitmap_area),
	    diff_bitmap_area, sizeof(struct hvr_diff_bitmap_area));
	memcpy(&(hrdev->rinfo.diff_bm_info->diff_master.diff_bitmap_area),
	    diff_bitmap_area, sizeof(struct hvr_diff_bitmap_area));

	/* 差分を記録(ON)しているビット数を設定する */
	hrdev->rinfo.diff_bm_info->pre_use_bit_count = 
	    hvr_get_pre_use_bit_count(hrdev,
	    &(hrdev->rinfo.diff_bm_info->diff_master));
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
	vfree(bitmap_iobuf);
	return 0;
}

/*# ****************************************************************************
擬似デバイスからon-primaryのホストを検索し、ホスト名を取得する。

返り値
 0:     正常終了
 1:     エラー終了(取得失敗)

ロック
 必須条件:      無し
 確保解放:      dsm_rdev->rpl_dev_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
int hvr_get_pri_host_by_hostname(						/*P1021494*/
	struct hvr_dsm_rdev *dsm_rdev,	/* i  : 取得対象のhvr_dsm_rdev構造体 */
	struct hvr_repli_online_arg *inarg)	/* o  : ホスト名を格納する引数構造体 */
{
	struct hvr_dsm_rdev_entry *global_rdev_entry;
	int i;
	int rc;

	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		/* r_lockの取得に失敗 */
		return (-EFAULT);
	}
	global_rdev_entry = &dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL];

	/* activity == HVR_RPL_ACT_ONLINE_PRIMARY のホストを探す */
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (global_rdev_entry->rdev_each_host[i].activity
		    == HVR_RPL_ACT_ONLINE_PRIMARY) {
			strncpy(inarg->host_name,
			    global_rdev_entry->rdev_each_host[i].hostname,
			    HVR_MAX_HOSTNAME);
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			return 0;
		}
	}
	hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
	/* ONLINE_PRIMARYのホストが見つからなかった */
	return 1;
}

/*# ****************************************************************************
再online時にonlineにするホストを判定して、hvr_repli_online_mainをそのホスト上で
実行する

返り値
 0:     	正常終了

ロック
 必須条件:      無し
 確保解放:      base->base_lock、dsm_rdev->rpl_dev_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 実行結果はkarg->rcに設定される
  RC_SUCCESS:               正常終了
  RC_ENOENT_RPL:            擬似デバイスが見つからない
  RC_ENOENT_HOST:           ONLINE_PRIMARYのホストが見つからない
  RC_ENOMEM:                メモリ不足
  RC_ERROR:                 通信エラー等
  RC_DSM_ERR:               rpl_dev_lockのリーダー変更に失敗
  RC_ONLINE_HOST_DISCONNECT: 相手側ホストが接続していない
*******************************************************************************/
int hvr_repli_reonline_exec(
	struct hvr_rpl_device *hrdev,				/* i  : 対象の擬似似デバイス */
	struct hvr_repli_online_arg *karg) 			/* io : online引数構造体
								 * online実行用の情報と
								 * 実行結果を格納する
								 */
{
	int				rc;	/* 返り値 */
	int				online_rc;	/* 再オンラインでの返り値 P1021582 */
	unsigned long			irq;	/* スピンロック用フラグ */
	struct hvr_base			*base;
	struct hvr_connection		*conn;
/*P1021494 begin */
	struct hvr_t_repli_reonline_exec_enter		trc_data1;
	struct hvr_t_repli_reonline_exec_ret		trc_data2;
	struct hvr_t_repli_reonline_exec_no_host_err	trc_data3; /* ホスト探索エラー用トレース */
	struct hvr_t_repli_reonline_exec_nordev_err		trc_data4;
	struct hvr_t_repli_reonline_exec_no_conn_err		trc_data5;
	struct hvr_t_repli_reonline_exec_err	trc_data6;
	struct hvr_t_repli_reonline_exec_lock_chg_err	trc_data7;
	struct hvr_t_repli_reonline_exec_nomem_err	trc_data8;
	struct hvr_t_repli_reonline_exec_no_vol_err	trc_data9;	/*P1021496*/
/*P1021494 end */
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;
	unsigned int	is_primary_vol_attached; /*ボリュームが接続されているか*/ /*P1021496*/
	int i;									/*P1021496*/


	conn = NULL;	/*P1021297*/
	memset(&trc_data4, 0, sizeof(trc_data4));				/*P1021496*/
	memset(&trc_data5, 0, sizeof(trc_data5));				/*P1021496*/
	memset(&trc_data6, 0, sizeof(trc_data6));				/*P1021496*/
	memset(&trc_data7, 0, sizeof(trc_data7));				/*P1021496*/
	memset(&trc_data9, 0, sizeof(trc_data9));				/*P1021496*/

	/* トレース保存 */
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_REONLINE_EXEC_ENTER,		/*P1021494*/
		&trc_data1, sizeof(trc_data1));


	base = hvr_get_hvr_base();

	if (hrdev == NULL) {
		karg->rc = RC_ENOENT_RPL;
		/*擬似デバイスが指定されていない*/
		trc_data4.line_num = __LINE__;
		trc_data4.rc = karg->rc;
		strncpy(trc_data4.hrdev_repli_name, karg->repli_name, HVR_MAX_REPLI_DEVICENAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_REONLINE_EXEC_NORDEV_ERR,		/*P1021494*/
		    &trc_data4, sizeof(trc_data4));
		goto reonline_end;
	}

	spin_lock_irqsave(&base->base_lock, irq);
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	spin_unlock_irqrestore(&base->base_lock, irq);
	
	/* primaryホストを取得し、kargに設定する */
	rc = hvr_get_pri_host_by_hostname(dsm_rdev, karg);
	if (rc != 0) {
		karg->rc = RC_ENOENT_HOST;
		/*primaryホストの取得に失敗*/
		trc_data3.line_num = __LINE__;
		trc_data3.rc = RC_ENOENT_HOST;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_REONLINE_EXEC_NO_HOST_ERR,		/*P1021494*/
			&trc_data3, sizeof(trc_data3));
		goto reonline_end;
	}
/*P1021496 begin */
	/* on-primaryにするホストにボリュームが接続されているか確認する。
	 *
	 * reconnectの場合、hvr_ioctl_repli_online時点ではチェックできない。
	 * そのため、通常のonlineと同等のチェックをここで実施する。
	 * 
	 * reconnectによる再onlineでは、擬似デバイスの単位で実施され、既にonline状態
	 * になっているボリュームが対象となるので、ここでエラーになる場合は不良の場合
	 * のみである。
	 */
	is_primary_vol_attached = 0;
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		karg->rc = RC_DSM_ERR;
		trc_data9.line_num = __LINE__;
		trc_data9.rc = RC_DSM_ERR;
		strncpy(trc_data9.host_name, 
			karg->host_name, HVR_MAX_HOSTNAME);
		strncpy(trc_data9.hrdev_repli_name, 				/*P1021605*/
			hrdev->devname, HVR_MAX_REPLI_DEVICENAME);		/*P1021605*/
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_REPLI_REONLINE_EXEC_NO_VOL_ERR,
			&trc_data9, sizeof(trc_data9));
		goto reonline_end;
	}
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
		rc = strncmp(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[i].host_name,
			karg->host_name, HVR_MAX_HOSTNAME);
		if (rc == 0) {
			/* on-primaryにするホストにボリュームが接続されている */
			is_primary_vol_attached = 1;
			break;
		}
	}
	hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);

	/* 一致するホスト名が見つからなった場合はホスト名不正 */
	if (is_primary_vol_attached == 0) {
		/* on-primaryになっているのにホストにボリュームが接続されていない */
		karg->rc = RC_ENOENT_HOST;
		
		trc_data9.line_num = __LINE__;
		trc_data9.rc = RC_ENOENT_HOST;
		strncpy(trc_data9.host_name, 
		    karg->host_name, HVR_MAX_HOSTNAME);
		strncpy(trc_data9.hrdev_repli_name, 				/*P1021605*/
			hrdev->devname, HVR_MAX_REPLI_DEVICENAME);		/*P1021605*/
		hvr_global_trc(HVR_TRC_MAIN, 
		    HVR_T_REPLI_REONLINE_EXEC_NO_VOL_ERR,
		    &trc_data9, sizeof(trc_data9));
		goto reonline_end;
	}
/*P1021496 end */
	spin_lock_irqsave(&base->base_lock, irq);
	/* ホスト名がリモート側のホストか判定する */
	if(strncmp(karg->host_name, base->self_host.hostname,
	    HVR_MAX_HOSTNAME) != 0) {	
		/* リモート側のホストの場合はコマンド実行ホストを変更する */
		
		/* 相手ホストの接続情報の構造体を取得 */
		conn = hvr_get_connection_to_remote_2host();
		if(conn == NULL){
			spin_unlock_irqrestore(&base->base_lock, irq);
			/*接続しているホストがない*/
			karg->rc  = RC_ENOENT_HOST;
			trc_data5.line_num = __LINE__;
			trc_data5.rc = karg->rc;
			strncpy(trc_data5.host_name, karg->host_name, HVR_MAX_HOSTNAME);
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_REONLINE_EXEC_NO_CONN_ERR,		/*P1021494*/
				&trc_data5, sizeof(trc_data5));
			goto reonline_end;
		}
		spin_unlock_irqrestore(&base->base_lock, irq);

		ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL, 
						HVR_PKT_STYPE_ONLINE,
						HVR_PKT_SSTYPE_NONE,
						HVR_PKT_TYPE_REQ);
		ope_mng = hvr_tcp_create_sendmng(conn,
						ope_type,
						karg,
						sizeof(struct hvr_repli_online_arg),
						hvr_tcp_send_operation_wait_callback);

		if (IS_ERR(ope_mng)) {
			karg->rc  = RC_ENOMEM;
			/* トレース保存 */
			trc_data8.line_num = __LINE__;
			trc_data8.rc = karg->rc;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_REONLINE_EXEC_NOMEM_ERR,		/*P1021494*/
			    &trc_data8, sizeof(trc_data8));
			goto reonline_end;
		}

		rc = hvr_tcp_send_operation_wait(ope_mng);

		switch (rc) {
		case 0:
			karg->rc = ope_mng->result;
			break;
		case -ENOMEM:
			karg->rc  = RC_ENOMEM;
			break;
		default:
			karg->rc  = RC_ERROR;
			break;
		}
		hvr_tcp_destroy_sendmng(ope_mng);
		
/*P1021582 begin*/
	    	/* 再オンライン経由のオンライン化では、hvr_repli_online_main()で
	    	 * RC_SUCCESS以外にも成功を返すケース(以下のリターンコード)があるが
	    	 * コマンドへは全てRC_SUCCESSで返す。
	    	 */
	    	online_rc = hvr_is_operationally_reonline(karg->rc);
/*P1021582 end*/
	    	if (online_rc != RC_SUCCESS) {		/*P1021582*/
			trc_data6.line_num = __LINE__;
			trc_data6.rc = 0;
			trc_data6.main_rc = karg->rc;
			trc_data6.arg_type = karg->type;
			strncpy(trc_data6.host_name, karg->host_name, HVR_MAX_HOSTNAME);
			strncpy(trc_data6.hrdev_repli_name, karg->repli_name, HVR_MAX_REPLI_DEVICENAME);
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_REONLINE_EXEC_ERR,		/*P1021494*/
				&trc_data6, sizeof(trc_data6));
			goto reonline_end;					/*P1021352*/
		}


		/* 自ホストのrpl_dev_lockのリーダーをprimaryに変更する */
		rc = hvr_dsm_set_rpl_dev_lock_host(&base->dsm_table->dsm_rdev[hrdev->id]);
		if (rc != 0) {
			karg->rc = RC_DSM_ERR;
			trc_data7.line_num = __LINE__;
			trc_data7.rc = 0;
			trc_data7.main_rc = karg->rc;
			trc_data7.arg_type = karg->type;
			strncpy(trc_data7.host_name, karg->host_name, HVR_MAX_HOSTNAME);
			strncpy(trc_data7.hrdev_repli_name, karg->repli_name, HVR_MAX_REPLI_DEVICENAME);
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_REONLINE_EXEC_LOCK_CHG_ERR,		/*P1021494*/
				&trc_data7, sizeof(trc_data7));
		}
		goto reonline_end;
	}
	spin_unlock_irqrestore(&base->base_lock, irq);

	/* TYPE_RE_ONLINEでhvr_repli_online_mainを呼び出す */
	rc = hvr_repli_online_main(hrdev, karg);
/*P1021582 begin*/
	/* 再オンライン経由のオンライン化では、hvr_repli_online_main()で
	 * RC_SUCCESS以外にも成功を返すケース(以下のリターンコード)があるが
	 * コマンドへは全てRC_SUCCESSで返す。
	 */
	online_rc = hvr_is_operationally_reonline(karg->rc);
/*P1021582 end*/
	
	if (rc != 0 || online_rc != RC_SUCCESS) {	/*P1021582*/
		trc_data6.line_num = __LINE__;
		trc_data6.rc = rc;
		trc_data6.main_rc = karg->rc;
		trc_data6.arg_type = karg->type;
		strncpy(trc_data6.host_name, karg->host_name, HVR_MAX_HOSTNAME);
		strncpy(trc_data6.hrdev_repli_name, karg->repli_name, HVR_MAX_REPLI_DEVICENAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_REONLINE_EXEC_ERR,		/*P1021494*/
			&trc_data6, sizeof(trc_data6));
		goto reonline_end;                    /*P1021352*/
	}

/*P1021297 begin */
	/* 相手ホストでのrpl_dev_lockのリーダーを変更する */

	/* 相手ホストの接続情報の構造体を取得 */
	spin_lock_irqsave(&base->base_lock, irq);
	conn = hvr_get_connection_to_remote_2host();
	spin_unlock_irqrestore(&base->base_lock, irq);
	if (conn == NULL) {
		/* リモート側のホストがない */
		karg->rc  = RC_ENOENT_HOST;
		trc_data5.line_num = __LINE__;
		trc_data5.rc = karg->rc;
		strncpy(trc_data5.host_name, karg->host_name, HVR_MAX_HOSTNAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_REONLINE_EXEC_NO_CONN_ERR,		/*P1021494*/
			&trc_data5, sizeof(trc_data5));
		goto reonline_end;
	}
/*P1021297 end */
	/* 相手ホストのrpl_dev_lockのリーダーをTYPEへ変更する */
	karg->type = TYPE_ONLINE_LOCK_CHG;
	
	ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL, 
				    HVR_PKT_STYPE_ONLINE,
				    HVR_PKT_SSTYPE_NONE,
				    HVR_PKT_TYPE_REQ);
	ope_mng = hvr_tcp_create_sendmng(conn,
					    ope_type,
					    karg,
					    sizeof(struct hvr_repli_online_arg),
					    hvr_tcp_send_operation_wait_callback);
	
	if (IS_ERR(ope_mng)) {
		karg->rc  = RC_ENOMEM;
		trc_data8.line_num = __LINE__;
		trc_data8.rc = karg->rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_REONLINE_EXEC_NOMEM_ERR,		/*P1021494*/
		    &trc_data8, sizeof(trc_data8));
		goto reonline_end;
	}
	rc = hvr_tcp_send_operation_wait(ope_mng);

	switch (rc) {
	case 0:
		karg->rc = ope_mng->result;
		break;
	case -ENOMEM:
		karg->rc  = RC_ENOMEM;
		break;
	default:
		karg->rc  = RC_ERROR;
		break;
	}
	hvr_tcp_destroy_sendmng(ope_mng);

	if (karg->rc != RC_SUCCESS) {
		trc_data7.line_num = __LINE__;
		trc_data7.rc = 0;
		trc_data7.main_rc = karg->rc;
		trc_data7.arg_type = karg->type;
		strncpy(trc_data7.host_name, karg->host_name, HVR_MAX_HOSTNAME);
		strncpy(trc_data7.hrdev_repli_name, karg->repli_name, HVR_MAX_REPLI_DEVICENAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_REONLINE_EXEC_LOCK_CHG_ERR,		/*P1021494*/
		    &trc_data7, sizeof(trc_data7));

		/* 相手側ホストが接続しているか確認する */
		spin_lock_irqsave(&base->base_lock, irq);
		conn = hvr_get_connection_to_remote_2host();
		rc = hvr_host_check_disconnect(conn);
		spin_unlock_irqrestore(&base->base_lock, irq);
		if (rc != 0) {
			/* 相手側ホストが接続していない場合、
			 * コマンド実行前の状態には回復させず、
			 * コマンド側でエラーメッセージの出力のみ行う */
			if (karg->type == TYPE_ONLINE_LOCK_CHG) {
				karg->rc  = RC_ONLINE_HOST_DISCONNECT;
			}
		}
	}

reonline_end:
	/* トレース保存 */
	trc_data2.line_num = __LINE__;
	trc_data2.rc = karg->rc;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_REONLINE_EXEC_RET,		/*P1021494*/
	    &trc_data2, sizeof(trc_data2));
	return (0);
}
/*P1021203 end*/

/*P1021203 begin*/
/*# ********************************************************************
再接続時の再online処理のため
typeにTYPE_RE_ONLINEを指定してhvr_repli_online_mainを呼び出す関数。
間にhvr_repli_reonline_execが入っていおり、hvr_repli_reonline_execで
primary側の実行ホストを判定してから、primaryホストに移動後に
hvr_repli_online_mainを実行する。

返り値
 無し

ロック
 必須条件: 無し
 確保解放: reonline_mutex, hrdev_lock
 解放確保: 無し
 確保のみ: 無し
 解放のみ: 無し

特記事項
 無し
***********************************************************************/
void hvr_repli_reonline_work(
	struct work_struct *work)		/* i:workqueue用構造体 */
{
	struct hvr_rpl_device	*hrdev;
	struct hvr_repli_online_arg	online_arg;	/* online引数の構造体 */
	struct hvr_base	*base;	/*! base構造体 */
	struct hvr_t_repli_reonline_main_err	trc_data1;	/* 独自トレース */
	struct hvr_t_repli_reonline_ret	trc_data2;
	struct hvr_repli_reconnect_online *reonline;
	int rc;	/* 関数の戻り値の保存用 */
	int online_rc;	/* 再onlineでの戻り値 P1021582 */
/*P1021351 delete */


	rc = 0;

	hrdev = container_of(work, struct hvr_rpl_device, reonline_work);

	base = hvr_get_hvr_base();
	reonline = &base->reonline;

	/* online引数の構造体の初期化 */
	memset(&online_arg, 0, sizeof(struct hvr_repli_online_arg));

	/* 対象の疑似デバイスデ名を設定 */
	strncpy(online_arg.repli_name, hrdev->devname,
	    HVR_MAX_REPLI_DEVICENAME);	/*P1021298*/
	/* on-priとするホスト名はhvr_repli_reonline_execで設定 */
	online_arg.type = TYPE_RE_ONLINE;
	online_arg.rc = 0;

	rc = hvr_repli_reonline_exec(hrdev, &online_arg);

	/* hvr_repli_reonline_execの返り値のエラー判定。
	 * 01-02時点ではhvr_repli_reonline_execの返り値は常に0(正常終了)固定。
	 * そのため、エラー判定を通ることはない。
	 */
	if (rc != 0) {
		trc_data1.line_num = __LINE__;
		trc_data1.rc = rc;
		trc_data1.main_rc = online_arg.rc;
		trc_data1.arg_type = online_arg.type;
		strncpy(trc_data1.host_name, online_arg.host_name,
			HVR_MAX_HOSTNAME);
		strncpy(trc_data1.hrdev_repli_name, online_arg.repli_name,
			HVR_MAX_REPLI_DEVICENAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_REONLINE_MAIN_ERR,
			&trc_data1, sizeof(trc_data1));
	}

	/* オンライン処理が成功した場合、online_arg.rcにRC_SUCCESSが格納される。
	 * typeにTYPE_RE_ONLINEを指定した場合、以下の動作となる。
	 * - オンライン整合性チェックでRC_ONLINE_SUCC_STALE等が返された場合でも、
	 *   オンライン処理が成功した時はRC_SUCCESSを返す。
	 * - すでにオンライン状態の時でもRC_ONLINE_ALREADYを返さず、
	 *   オンライン処理を実行してRC_SUCCESSを返す。
	 */
	/* hvr_repli_reonline_execの実行結果のエラー判定 */
	online_rc = hvr_is_operationally_reonline(online_arg.rc);		/*P1021582*/
	
	if (online_rc != RC_SUCCESS) {					/*P1021582*/
		/* オンライン処理(hvr_repli_reonline_exec)失敗時には、
		 * コマンドへの返り値はRC_ONLINE_ERR_ONLINEを設定する。
		 * コマンド側でオンライン処理の失敗とそれ以外のエラーを
		 * 区別するため。
		 * hvrcluster -o reconnectでRC_ONLINE_ERR_ONLINEを
		 * 受け取った場合、再オンライン処理の失敗と判断する。
		 */
		mutex_lock(&reonline->reonline_mutex);		/*P1021225*/
		reonline->reonline_rc = RC_ONLINE_ERR_ONLINE;	/*P1021225*//*P1021494*/
		mutex_unlock(&reonline->reonline_mutex);	/*P1021225*/

		/* エラーの場合のトレースを出力 */
		trc_data1.line_num = __LINE__;
		trc_data1.rc = rc;
		trc_data1.main_rc = online_arg.rc;
		trc_data1.arg_type = online_arg.type;
		strncpy(trc_data1.host_name, online_arg.host_name,
			HVR_MAX_HOSTNAME);
		strncpy(trc_data1.hrdev_repli_name, online_arg.repli_name,
			HVR_MAX_REPLI_DEVICENAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_REONLINE_MAIN_ERR,
			&trc_data1, sizeof(trc_data1));
	}

/*P1021351 delete */

	/* 対象の疑似デバイスで再オンラインが完了したことをトレースに残す */
	trc_data2.line_num = __LINE__;
	trc_data2.hrdev = hrdev;
	trc_data2.rc = reonline->reonline_rc;
	strncpy(trc_data2.hrdev_repli_name, online_arg.repli_name,
		HVR_MAX_REPLI_DEVICENAME);
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_REONLINE_RET,
		&trc_data2, sizeof(trc_data2));

	/* 再オンライン用待機デバイスが空の場合は完了通知を行う */
	mutex_lock(&reonline->reonline_mutex);
	list_del_init(&hrdev->reonline_wait_list);

	if (list_empty(&reonline->reonline_wait_head)) {
		complete(&reonline->reonline_wait);
	}
	mutex_unlock(&reonline->reonline_mutex);
}

/*# ********************************************************************
対象疑似デバイスの再オンライン処理のため
ワークキューにワーク(reonline_work)を投入する。

返り値
 無し

ロック
 必須条件: 無し
 確保解放: 無し
 解放確保: 無し
 確保のみ: 無し
 解放のみ: 無し

特記事項
 無し
***********************************************************************/
void hvr_repli_reonline_wq_submit(
	struct hvr_rpl_device *hrdev)	/* i : 再オンライン対象の疑似デバイス */
{
	struct hvr_base	*base;	/*! base構造体 */
	struct hvr_t_repli_reonline_enter	trc_data1;	/* 独自トレース */


	base = hvr_get_hvr_base();

	/* 処理通過のトレース保存 */
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_REONLINE_ENTER,
		&trc_data1, sizeof(trc_data1));

	/* 再オンライン用の処理をワークに登録 */
	INIT_WORK(&hrdev->reonline_work, hvr_repli_reonline_work);
	/* hvr_repli_reonline_workが登録されたワークをワークキューに投入 */
	queue_work(base->workqueue, &hrdev->reonline_work);
}

/*# ****************************************************************************
再オンラインのワーク起動、ワークの完了を待ち合わせる

返り値
 0 :		正常終了
 上記以外 :	異常終了(reonline->reonline_rcの値)

ロック
 必須条件:	無し
 確保解放:	reonline_mutex
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 reonline->reonline_rcにオンライン処理の結果が格納される。
*******************************************************************************/
int hvr_repli_exec_reconnect_online(
	struct hvr_repli_reconnect_online *reonline)	/* io: 再オンラインの
							 *     管理用構造体
					 		 */
{
	struct list_head *list_next;	/*! オンライン化完了待ちリスト
					 *! 作成用のリストポインタ
					 */
	struct hvr_rpl_device	*hrdev;	/*! hvr_rpl_device構造体のポインタ */
	struct hvr_t_repli_reonline_wait trc_data1;	/*! 独自トレース用 */


	/* 再オンラインのロックを確保 */
	mutex_lock(&reonline->reonline_mutex);

	reonline->reonline_rc = 0;	/* オンライン化の結果を初期化 */

	/* 再オンライン待機用の疑似デバイスのリストに追加後、
	 * ワークキューに再オンライン処理を登録する
	 */
	list_next = reonline->reonline_head.next;
	while (list_next != &reonline->reonline_head) {
		hrdev = list_entry(list_next, struct hvr_rpl_device,
		    reonline_list);

		/* 再オンライン待機用の疑似デバイスのリストに追加 */
		list_add_tail(&hrdev->reonline_wait_list,
			&reonline->reonline_wait_head);

		/* 再オンライン処理をワークキュー経由で実施 */
		hvr_repli_reonline_wq_submit(hrdev);
		
		list_next = list_next->next;
	}

	/* 再オンライン処理完了待ちキューにオンライン完了待ちの
	 * 疑似デバイスがあれば待機する。なければリターンする。
	 * list_emptyはリストが空であるかどうかを判定する。空の場合1を返す。
	 */
	if (list_empty(&reonline->reonline_wait_head) == 0) {
		/* 再オンラインのロックを解放 */
		mutex_unlock(&reonline->reonline_mutex);

		/* 再オンライン処理の完了待ちのトレースを出力 */
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN,
		    HVR_T_REPLI_REONLINE_WAIT,
		    &trc_data1, sizeof(trc_data1));

		/* 再オンライン化処理が完了するまで待機する */
		hvr_wait_for_completion(&reonline->reonline_wait);
	} else {
		/* 再オンラインのロックを解放 */
		mutex_unlock(&reonline->reonline_mutex);
	}

	/* 返り値にrw化の結果を設定しリターンする */
	return (reonline->reonline_rc);
}

/*# ****************************************************************************
再オンライン対象の擬似デバイスをリストに登録する

返り値
  0:		正常終了
 -EFAULT:	rpl_dev_lockの確保失敗

ロック
 必須条件:	無し
 確保解放:	rpl_dev_lock(read), reg_lock, reonline_mutex
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 以下の条件を満たす擬似デバイスを再オンライン対象として抽出し、リストに追加する
 - rpl_countが2以上
 - 少なくとも1つのホストがONLINE状態である（両系ともにOFFLINEではない）
 ロック取得失敗時は処理を中断し、それまでに追加された要素を全てリストから削除する
*******************************************************************************/
int hvr_build_reonline_devlist(
	struct hvr_repli_reconnect_online *reonline)	/* io: 再オンラインの
							 *     管理用構造体
					 		 */
{
	int i;
	int j;
	int rc;
	int all_offline;
	unsigned long		irq;
	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_rpl_device	*hrdev;	/*! hvr_rpl_device構造体のポインタ */
	struct list_head	*list_next;
	struct list_head	*list_tmp;
/*P1021351 delete */
	struct hvr_t_build_reonline_devlist_err	trc_data_err;	/*P1021239*/


	rc = 0;
	base = hvr_get_hvr_base();
	
	for (i = 0; i < HVR_MAX_RPL_DEV; i++) {
		dsm_rdev = &base->dsm_table->dsm_rdev[i];
		/* rpl_dev_lock(read) */
		rc = hvr_dsm_r_lock(
			&dsm_rdev->rpl_dev_lock,
			HVR_R_LOCK_TIMEOUT, 0);
		if (rc != 0) {
/*P1021239 begin*/
			/* トレース保存 */
			trc_data_err.line_num = __LINE__;
			trc_data_err.rc = -EFAULT;
			trc_data_err.lock_rc = rc;
			trc_data_err.rdev_idx = i;
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_BUILD_REONLINE_DEVLIST_ERR,
				&trc_data_err, sizeof(trc_data_err));
/*P1021239 end*/

			/* エラー時は追加済みの要素を全てリストから削除 */
			mutex_lock(&reonline->reonline_mutex);
			list_for_each_safe(list_next, list_tmp,
			    &reonline->reonline_head) {
				list_del_init(list_next);
			}
			mutex_unlock(&reonline->reonline_mutex);
			return (-EFAULT);
		}

		/* rpl_countが1以下の場合は、再オンライン対象外 */
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count <= 1) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			continue;
		}

		/* 両系が共にOFFLINEの場合は、再オンライン対象外 */
		all_offline = 1;
		for (j = 0; j < HVR_MAX_HOSTS; j++) {
			/* ホスト名が設定されているエントリのみチェック */
			if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[j].hostname[0] == '\0') {
				continue;
			}
			if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[j].activity
				!= HVR_RPL_ACT_OFFLINE) {
				all_offline = 0;
				break;
			}
		}
		if (all_offline) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			continue;
		}

		/* hvr_rpl_deviceをrdev_idから取得 */
		spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
		hrdev = hvr_dev_reg.hvr_rdev_regs[dsm_rdev->rdev_id];
		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
		
		if (hrdev == NULL) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			continue;
		}

		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);

/*P1021351 delete */

		/* 再オンライン対象の疑似デバイスをリストに追加 */
		mutex_lock(&reonline->reonline_mutex);
		list_add_tail(&hrdev->reonline_list, &reonline->reonline_head);
		mutex_unlock(&reonline->reonline_mutex);
	}
	
	return 0;
}

/*# ****************************************************************************
レプリケーション用擬似デバイスの再オンライン処理のメイン関数。
再オンライン対象の擬似デバイスリストを構築し、再オンライン処理を実行する。

返り値
 0 :		正常終了
 -EBUSY:	再オンライン処理中
 上記以外 :	異常終了

ロック
 必須条件:	無し
 確保解放:	reonline_mutex
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
- エラー発生時、karg->rcにエラーコードを格納する。

- 再オンライン処理中に再度本関数が呼び出された場合、
  RC_ONLINE_BUSYを返して処理を中止する。
*******************************************************************************/
int hvr_repli_reonline_main(
	struct hvr_repli_online_arg *karg)	/* i  : ioctlの引数(カーネル空間) */
{
	int	rc;
	struct hvr_base		*base;
	struct hvr_repli_reconnect_online *reonline;
	struct hvr_t_ioctl_repli_online_error	trc_data1;
	struct list_head	*list_next, *list_tmp;		/*P1021240*/


	karg->rc = RC_SUCCESS;
	rc = 0;

	base = hvr_get_hvr_base();

	reonline = &base->reonline;

/*P1021241 begin*/
	/* 再オンライン処理中かチェック */
	mutex_lock(&reonline->reonline_mutex);
	if (reonline->reonline_inprogress != 0) {
		/* 再オンライン処理中の場合はエラーを返す */
		mutex_unlock(&reonline->reonline_mutex);
		karg->rc = RC_ONLINE_BUSY;
		trc_data1.rc = RC_ONLINE_BUSY;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR,
			&trc_data1, sizeof(trc_data1));
		return (-EBUSY);
	}
	/* 再オンライン処理中フラグをセット */
	reonline->reonline_inprogress = 1;
	mutex_unlock(&reonline->reonline_mutex);
/*P1021241 end*/

	/* 再オンライン用リストヘッドの初期化 */
	INIT_LIST_HEAD(&reonline->reonline_head);
	/* 再オンライン待機用リストヘッドの初期化 */
	INIT_LIST_HEAD(&reonline->reonline_wait_head);
	/* 再オンライン完了待ち用のcompletion初期化 */
	init_completion(&reonline->reonline_wait);
	/* 再オンライン結果の初期化 */
	reonline->reonline_rc = 0;

	strncpy(reonline->host_name, karg->host_name,
		HVR_MAX_HOSTNAME);	/*P1021298*/

	/* 再オンライン対象の擬似デバイスリストを構築 */
	rc = hvr_build_reonline_devlist(reonline);
	if (rc != 0) {
		/* リスト構築失敗時は返り値にエラーを設定してリターン */

		/* 終了トレース保存 */
		karg->rc = rc;

		trc_data1.rc = rc;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR,
			&trc_data1, sizeof(trc_data1));

		goto out;
	}

	/* 再オンライン対象リストが空の場合は正常終了 */
	if (list_empty(&reonline->reonline_head)) {
		karg->rc = RC_SUCCESS;
		goto out;
	}

	/* 再オンライン処理の実行(ワークキュー投入と完了待ち) */
	rc = hvr_repli_exec_reconnect_online(reonline);
	if (rc != 0) {
		/* 再オンライン処理失敗時は返り値にエラーを設定して処理続行 */

		/* 終了トレース保存 */
		karg->rc = rc;

		trc_data1.rc = rc;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR,
			&trc_data1, sizeof(trc_data1));

/*P1021226 delete*/
		goto out;					/*P1021351*/
	}

out:
	/* mutexを確保して個別フィールドをクリア */
	mutex_lock(&reonline->reonline_mutex);			/*P1021241*/
	/* 各エントリのreonline_listをクリア */
	list_for_each_safe(list_next, list_tmp, &reonline->reonline_head) {	/*P1021240*/
		list_del_init(list_next);					/*P1021240*/
	}									/*P1021240*/
	INIT_LIST_HEAD(&reonline->reonline_head);
	INIT_LIST_HEAD(&reonline->reonline_wait_head);
	reinit_completion(&reonline->reonline_wait);
	reonline->reonline_rc = 0;
	memset(reonline->host_name, 0, sizeof(reonline->host_name));
	/* 再オンライン処理中フラグをリセット */
	reonline->reonline_inprogress = 0;			/*P1021241*/
	mutex_unlock(&reonline->reonline_mutex);		/*P1021241*/

	return (rc);
}

/*P1021203 end*/

/*P1021332 begin*/
static int hvr_repli_online_refresh_ioseq(
	struct hvr_rpl_device *hrdev, 
	struct hvr_repli_online_arg *karg,
	int *online_rc)
{
	struct hvr_repli_online_arg	seqno_arg;/*P1020726*/
	struct hvr_t_ioctl_repli_online_error	trc_data1;
						/* オンライン処理中エラー用トレース */
	struct hvr_t_refresh_rpl_dev_ioseq	trc_data2;	/*P1020855*/
						/* IOシーケンス番号更新記録用トレース*//*P1020855*/
	unsigned int			ope_type; /*P1020726*/
	struct hvr_tcp_sendmsg_mng	*ope_mng; /*P1020726*/
	struct hvr_connection	*conn;		/*  online対象のボリュームが
						 *      接続するホストの接続情報
						 *//*P1020726*/
	struct hvr_vol_device		*vdev_remote;
	unsigned long irq;
	int rc;


	trc_data1.rc = 0;

	spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
	/* リモート(セカンダリ側)のconnectionを取得する */
	vdev_remote = hvr_get_remote_hvdev(hrdev);
	if (vdev_remote == NULL) {
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);	/*P1021530*/
		/* 擬似デバイスに属するvdevが2台であるにもかかわらず
		 * vdevの取得に失敗するのは内部矛盾している
		 * 擬似デバイスのonline化を失敗させる。 */
		karg->rc = RC_ERROR;					/*P1020970*/
		trc_data1.rc = RC_ERROR;				/*P1020970*/
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR,
			&trc_data1, sizeof(trc_data1));
		goto out2;
	}
	conn = hvr_get_connection_by_hvdev(vdev_remote);
	if (conn == NULL) {
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);	/*P1021530*/
		/* connectionの取得に失敗するのは内部矛盾している
		 * 擬似デバイスのonline化を失敗させる。 */
		karg->rc = RC_ERROR;					/*P1020970*/
		trc_data1.rc = RC_ERROR;				/*P1020970*/
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR,
			&trc_data1, sizeof(trc_data1));
		goto out2;
	}

	/* セカンダリ側に更新後のIOシーケンス番号を同期させる*/
	strncpy(seqno_arg.repli_name,
		karg->repli_name, HVR_MAX_REPLI_DEVICENAME);
	strncpy(seqno_arg.host_name,
		karg->host_name, HVR_MAX_HOSTNAME);
	seqno_arg.type = TYPE_REFRESH_IOSEQ;
	seqno_arg.old_ioseq = hrdev->completed_ioseq;
	seqno_arg.new_ioseq = hrdev->completed_ioseq + HVR_IOSEQ_INC_RDEV_ONLINE;

/*P1020855 begin*/
	trc_data2.hrdev 		= hrdev;
	trc_data2.is_err 		= 0;
	trc_data2.is_sender 		= 1;
	trc_data2.before_rdev_ioseq 	= hrdev->ioseq;
	trc_data2.before_completed_ioseq= hrdev->completed_ioseq;
	trc_data2.arg_old_ioseq 	= seqno_arg.old_ioseq;
	trc_data2.arg_new_ioseq 	= seqno_arg.new_ioseq;
/*P1020855 end*/

	/* シーケンス番号の更新 */
	hrdev->ioseq = hrdev->completed_ioseq + HVR_IOSEQ_INC_RDEV_ONLINE;
	hrdev->completed_ioseq = hrdev->ioseq - 1;

/*P1020855 begin*/
	trc_data2.after_rdev_ioseq 	= hrdev->ioseq;
	trc_data2.after_completed_ioseq = hrdev->completed_ioseq;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_REFRESH_RPL_DEV_IOSEQ,
		&trc_data2, sizeof(trc_data2));
/*P1020855 end*/		
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);

	/* セカンダリ側に更新後のIOシーケンス番号を送信する */
	ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL,
				HVR_PKT_STYPE_ONLINE,
				HVR_PKT_SSTYPE_NONE,
				HVR_PKT_TYPE_REQ);
	ope_mng = hvr_tcp_create_sendmng(conn, ope_type, &seqno_arg,	/*P1020788*/
				sizeof(struct hvr_repli_online_arg), 
				hvr_tcp_send_operation_wait_callback);
	if (IS_ERR(ope_mng)) {
		/* 強制オンラインが指定されているが、			  P1020767
		 * メモリ不足により後続の処理が実行できない状況であるため P1020767
		 * 擬似デバイスのonline化を失敗させる。 		  P1020767*/
/*P1020785 begin*/
		/* セカンダリ側へのIOシーケンス番号更新が失敗した場合
		 * 更新前のIOシーケンス番号に回復する
		 */
		/* 共有メモリ、管理領域はこの時点で更新していないため、
		 * 回復不要
		 */
		spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
		hrdev->ioseq = trc_data2.before_rdev_ioseq;
		hrdev->completed_ioseq = trc_data2.before_completed_ioseq;
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
/*P1020785 end*/
		karg->rc = RC_ENOMEM;
		trc_data1.rc = RC_ENOMEM;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR,
			&trc_data1, sizeof(trc_data1));
		goto out2;
	}
	rc = hvr_tcp_send_operation_wait(ope_mng);
/*P1020767 begin*/
	/* 送信処理のエラーチェック*/
	switch (rc) {
	case 0:
		break;
	case -EINVAL:
		/* 通信相手ホストとのhvr_connection構造体が存在しない */
		/* これからon-priにするホストが内部矛盾のためオンライン失敗にする*/
		karg->rc = RC_EINVAL;
		trc_data1.rc = RC_EINVAL;
		trc_data1.line_num = __LINE__;
/*P1020785 begin*/
		/* セカンダリ側へのIOシーケンス番号更新が失敗した場合
		 * 更新前のIOシーケンス番号に回復する
		 */
		spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
		hrdev->ioseq = trc_data2.before_rdev_ioseq;
		hrdev->completed_ioseq = trc_data2.before_completed_ioseq;
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
/*P1020785 end*/
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR,
			&trc_data1, sizeof(trc_data1));
		hvr_tcp_destroy_sendmng(ope_mng);
		goto out2;
		break;
	case -ENOENT:
		/* ソケットが存在しないため通信不可。
		 * online-disableにする */
		trc_data1.rc = RC_EFAULT;
		trc_data1.line_num = __LINE__;
		*online_rc = RC_ONLINE_SUCC_SPLIT_DISCONNECT;	/*P1020969*/
		break;
	case -EIO:
		/* ソケットの全バイトを送信できなかった */
		/* 送信相手のホストの状態が異常 */
		/* レプリケーション不可能な状態のためonline-disableにする */
		trc_data1.rc  = RC_EIO;
		trc_data1.line_num = __LINE__;
		*online_rc = RC_ONLINE_SUCC_SPLIT_DISCONNECT;	/*P1020969*/
		break;
	default:
		/* その他のエラー（あり得ない）ではonline-disableにする */
		trc_data1.rc = RC_ERROR;
		trc_data1.line_num = __LINE__;
		*online_rc = RC_ONLINE_SUCC_SPLIT_DISCONNECT;	/*P1020969*/
		break;
	}
	if (rc == 0) {
		switch (ope_mng->result) {
		case RC_SUCCESS:
			break;
		case -ETIMEDOUT:
			trc_data1.rc  = RC_TIMEDOUT;
			trc_data1.line_num = __LINE__;
			*online_rc = RC_ONLINE_SUCC_SPLIT_DISCONNECT;	/*P1020969*/
			break;
		case RC_EFAULT:
			/*相手ホストで処理中のIOが残っている*/
			trc_data1.rc = RC_EFAULT;
			trc_data1.line_num = __LINE__;
			*online_rc = RC_ONLINE_SUCC_STALE;
			break;
		case RC_EINVAL:
			/*相手ホストのIOシーケンス番号が現在の方が更新後よりも大きい*/
			trc_data1.rc = RC_EINVAL;
			trc_data1.line_num = __LINE__;
			*online_rc = RC_ONLINE_SUCC_STALE;
			break;
		case RC_ENOENT:
			/* 擬似デバイスが見つからなかった(内部矛盾) */
			trc_data1.rc = RC_EINVAL;
			trc_data1.line_num = __LINE__;
			*online_rc = RC_ONLINE_SUCC_SPLIT_DISCONNECT;	/*P1020969*/
			break;
		default:
			trc_data1.rc = RC_ERROR;
			trc_data1.line_num = __LINE__;
			*online_rc = RC_ONLINE_SUCC_STALE;
			break;
		}
	}
	/* IOシーケンス番号の付き処理が正常に完了しなかった場合はトレースを出力する。 */
	if (trc_data1.rc != 0) {
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR,
			&trc_data1, sizeof(trc_data1));
	}
/*P1020767 end*/
	hvr_tcp_destroy_sendmng(ope_mng);
	
	return 0;
out2:
	return -1;
}
/*P1021332 end*/
/*P1021249 begin*/
/*# ****************************************************************************
dirty recodeが示す領域の同期を試行する。
本関数はhvr_repli_online_main()から呼び出される。

返り値
 RC_SUCCESS                :　同期成功
 RC_EINVAL                 :　論理矛盾(Dirty Recode数64以上などありえないケース)
 RC_ENOENT                 :　dirty recode無し、vdevアドレス未設定
 RC_ENOMEM                 :　メモリ確保失敗
 RC_EIO                    :　プライマリ側Read 失敗
 RC_ONLINE_SUCC_DIRTY_STALE:　セカンダリ側Write失敗
ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し

*******************************************************************************/
int hvr_repli_online_try_dirty_sync(
	struct hvr_rpl_device *hrdev,
	struct hvr_repli_online_check_arg *online_check)
{
	int rc;
	struct hvr_t_ioctl_repli_online_error	trc_data1;
	struct hvr_dirty_record_area			*dirty_area;
	struct hvr_dirty_record					*dirty_rec;
	struct page								*pages;
	struct hvr_vol_device					*dirty_hvdev;
	struct hvr_vol_device					*pri_hvdev;
	struct hvr_vol_device					*sec_hvdev;


	int					dirty_area_id;
	unsigned short		dirty_rec_id;
	unsigned long long	dirty_lba;
	unsigned long long	dirty_length;
	unsigned long long	sync_seg_num;
	unsigned long long	sync_seg_cnt;
	unsigned long long	sync_seg_size;
	unsigned long long	sync_seg_len;
	unsigned long long	sync_seg_lba;
	unsigned long long	mng_lba;


	rc = RC_SUCCESS;
	dirty_area = NULL;
	dirty_rec = NULL;
	pages = NULL;
	dirty_hvdev = NULL;
	pri_hvdev = NULL;
	sec_hvdev = NULL;
	dirty_area_id = (int)-1;
	dirty_rec_id = (unsigned short)-1;
	dirty_lba = 0;
	dirty_length = 0;
	sync_seg_num = 0;
	sync_seg_cnt = 0;
	sync_seg_size = 0;
	sync_seg_len = 0;
	sync_seg_lba = 0;
	mng_lba = 0;

	if ((!hrdev) || (!online_check)) {
		trc_data1.rc = RC_EINVAL;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_TRY_DIRTY_SYNC,
			&trc_data1, sizeof(trc_data1));
		return RC_EINVAL;
	}
	sync_seg_size = (HVR_RINFO_SYNC_IO_SIZE / hrdev->blksize);

	dirty_area_id = online_check->conv_dirty_id;
	if (!(dirty_area_id < HVR_RPL_MAX_DEV)) {
		trc_data1.rc = RC_EINVAL;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_TRY_DIRTY_SYNC,
			&trc_data1, sizeof(trc_data1));
		return RC_EINVAL;
	}
	dirty_area = online_check->dirty_record_area[dirty_area_id];
	if (!dirty_area) {
		trc_data1.rc = RC_ENOENT;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_TRY_DIRTY_SYNC,
			&trc_data1, sizeof(trc_data1));
		return RC_ENOENT;
	}
	dirty_hvdev = hrdev->hvdevs[dirty_area_id];
	if (!dirty_hvdev) {
		trc_data1.rc = RC_ENOENT;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_TRY_DIRTY_SYNC,
			&trc_data1, sizeof(trc_data1));
		return RC_ENOENT;
	}
	if (dirty_area->record_num > HVR_DIRTY_RECORD_NUM) {
		trc_data1.rc = RC_EINVAL;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_TRY_DIRTY_SYNC,
			&trc_data1, sizeof(trc_data1));
		return RC_EINVAL;
	}
	if (!dirty_area->record_num) {
		trc_data1.rc = RC_ENOENT;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_TRY_DIRTY_SYNC,
			&trc_data1, sizeof(trc_data1));
		return RC_ENOENT;
	}
	pri_hvdev = hrdev->hvdevs[online_check->update_id];
	sec_hvdev = hrdev->hvdevs[1 - online_check->update_id];
	if ((!pri_hvdev) || (!sec_hvdev)) {
		trc_data1.rc = RC_ENOENT;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_TRY_DIRTY_SYNC,
			&trc_data1, sizeof(trc_data1));
		return RC_ENOENT;
	}
	pages = alloc_pages(GFP_KERNEL, 6);
	if (pages == NULL) {
		trc_data1.rc = RC_ENOMEM;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_TRY_DIRTY_SYNC,
			&trc_data1, sizeof(trc_data1));
		return RC_ENOMEM;
	}
	for (dirty_rec_id = 0; dirty_rec_id < dirty_area->record_num; dirty_rec_id++) {
		dirty_lba = 0;
		dirty_length = 0;
		dirty_rec = &dirty_area->dirty_record[dirty_rec_id];
		HVR_DIRTYLBA_CONV_TO_BLKLBA(dirty_rec->lba, dirty_lba);
		HVR_DIRTYLEN_CONV_TO_BLKLEN(dirty_rec->length, dirty_length);
		if (!dirty_length) { continue; }
		sync_seg_num = (((dirty_length - 1) / sync_seg_size) + 1);
		for (sync_seg_cnt = 0; sync_seg_cnt < sync_seg_num; sync_seg_cnt++)
		{
			sync_seg_lba = dirty_lba;
			if (dirty_length > sync_seg_size) {
				sync_seg_len = sync_seg_size;
				dirty_length -= sync_seg_size;
				dirty_lba += sync_seg_size;
			} else {
				sync_seg_len = dirty_length;
			}
			sync_seg_len *= hrdev->blksize;
			hrdev->rinfo.cmdio_inprogress_lba = sync_seg_lba;
			hrdev->rinfo.cmdio_inprogress_size = sync_seg_len;
			hrdev->rinfo.cmdio_inprogress = HVR_OPT_REPLI_ONLINE_SYNC;
			rc = hvr_ioctl_repli_userdata_io_read(
				pri_hvdev,
				sync_seg_lba + pri_hvdev->part_sec_start,
				pages,
				HVR_RINFO_SYNC_IO_SIZE,
				sync_seg_len,
				DMA_FROM_DEVICE,
				HVR_OPT_REPLI_SYNC);
			if (rc) {
				trc_data1.rc = RC_EIO;
				trc_data1.line_num = __LINE__;
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_TRY_DIRTY_SYNC,
					&trc_data1, sizeof(trc_data1));
				__free_pages(pages, 6);
				hrdev->rinfo.cmdio_inprogress_lba = 0;
				hrdev->rinfo.cmdio_inprogress_size = 0;
				hrdev->rinfo.cmdio_inprogress = 0;
				return RC_EIO;
			}
			rc = hvr_ioctl_repli_userdata_io_write(
				hrdev,
				sync_seg_lba,
				pages,
				HVR_RINFO_SYNC_IO_SIZE,
				sync_seg_len,
				DMA_TO_DEVICE,
				HVR_OPT_REPLI_SYNC);
			if (rc) {
				trc_data1.rc = RC_ONLINE_SUCC_DIRTY_STALE;
				trc_data1.line_num = __LINE__;
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_TRY_DIRTY_SYNC,
					&trc_data1, sizeof(trc_data1));
				__free_pages(pages, 6);
				hrdev->rinfo.cmdio_inprogress_lba = 0;
				hrdev->rinfo.cmdio_inprogress_size = 0;
				hrdev->rinfo.cmdio_inprogress = 0;
				return RC_ONLINE_SUCC_DIRTY_STALE;
			}
		}
	}
	__free_pages(pages, 6);
	hrdev->rinfo.cmdio_inprogress_lba = 0;
	hrdev->rinfo.cmdio_inprogress_size = 0;
	hrdev->rinfo.cmdio_inprogress = 0;

	mng_lba = online_check->mng_lba[dirty_area_id];
	rc = hvr_clear_rplmng_area(dirty_hvdev, HVR_CLEAR_DIRTY, mng_lba);
	if (rc) {
		trc_data1.rc = RC_ONLINE_EUPDATE;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_ONLINE_TRY_DIRTY_SYNC,
			&trc_data1, sizeof(trc_data1));
		return RC_ONLINE_EUPDATE;
	}

	return RC_SUCCESS;
}
/*P1021249 end*/
/*# ****************************************************************************
hrdevに指定されたレプリケーション用擬似デバイスをオンラインにする。
本関数はhvr_ioctl_repli_online()から呼び出される。

返り値
 0:     正常終了
 -1:    異常終了

ロック
 必須条件:      無し
 確保解放:      hrdev_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 実行結果はkarg->rcに格納される

*******************************************************************************/
int hvr_repli_online_main(
	struct hvr_rpl_device *hrdev,		/* i  : onlineにするhvrRのhvr_rpl_device構造体 */
	struct hvr_repli_online_arg *karg)	/* i  : ioctlの引数(カーネル空間) */
{
	int 			rc;		/* 返り値 */
	int			i, j;
	struct hvr_t_ioctl_repli_online_error	trc_data1;
						/* オンライン処理中エラー用トレース */
	struct hvr_t_ioctl_repli_rplcnt		trc_data3;
						/* レプリケーション構成ボリューム数
						 * エラー用トレース */
	struct hvr_connection	*conn;		/*  online対象のボリュームが
						 *      接続するホストの接続情報
						 *//*P1020726*/
//	struct hvr_vol_device		*hvdevs[HVR_RPL_MAX_DEV];
						/* 擬似デバイスを構成するボリューム *//*P1020727*/
	struct hvr_vol_device		*pri_hvdev;
						/* プライマリ側のボリューム *//*P1020727*/
	struct hvr_vol_device		*sec_hvdev;
						/* プライマリ側のボリューム *//*P1020792*/
	struct timespec64		now_tv;	/* レプリケーション管理領域更新時刻 *//*P1020727*/
	struct hvr_rplmng		*mng;
	struct hvr_rplmng_state		*state;
	unsigned long long		io_lba;		/* 更新先の管理領域のLBA *//*P1020727*/
	unsigned long long		rplmng_lba;	/* 管理領域の先頭LBA *//*P1020727*/

	struct hvr_base			*base;

	struct hvr_dsm_rdev		*dsm_rdev;
	struct hvr_dsm_rdev_entry	*global_rdev_entry;
	struct hvr_dsm_rdev_entry	*local_rdev_entry;
	struct hvr_dsm_cluster		*dsm_cluster;		/*P1020727*/
	
	int				dsm_host_id_pri;
	int				dsm_host_id_other;
	int				rpl_id;
	int				online_rc;
	unsigned long irq;
	struct hvr_rplmng		*save_rplmng;		/*P1020785*/
	struct hvr_save_block		save_block;		/*P1020785*/
	int				retcode;		/*P1020785*/
	int				line_num;		/*P1020785*/
	int				sv_rpl_count;		/*P1020785*/
/*P1021150 begin*/
	struct hvr_repli_online_check_arg	online_check;
	struct hvr_vol_device	*hvdev[HVR_RPL_MAX_DEV];
	unsigned long long	mng_lba[HVR_RPL_MAX_DEV];
					/* 管理領域のLBA */
	char			*iobuf[HVR_RPL_MAX_DEV];
					/* 管理領域取得用バッファ(2vol分) */
	char			*dirty_record_iobuf[HVR_RPL_MAX_DEV];
					/* dirty領域取得用バッファ(2vol分) */
	int			diff_sync;	/* 差分同期フラグ */
	struct hvr_rplmng	*rplmng_ptr;
/*P1021150 end*/
	enum hvr_cluster_stat	clst_stat;	/* クラスタステータスのローカル変数 */	/*P1021475*/
	struct hvr_vol_device	*vdev_remote;			/*P1021530*/


	rc = 0;
//	bitmap_buf = NULL;
	pri_hvdev = NULL;				/*P1020727*/
	sec_hvdev = NULL;				/*P1020792*/
	rplmng_lba = 0;					/*P1020727*/
	save_rplmng = NULL;				/*P1020785*/
	retcode = 0;					/*P1020785*/
	line_num = 0;					/*P1020785*/

	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;	/*P1020727*/
	vdev_remote = hvr_get_remote_hvdev(hrdev);		/*P1021530*/

	trc_data1.hrdev = hrdev;					/*P1010563*/

/*P1021384 begin*/
	/* バッファを未割当状態に初期化する */
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
		iobuf[i] = NULL;
		dirty_record_iobuf[i] = NULL;
	}
/*P1021384 end*/

	/* rpl_dev_lock(write) */
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
/*P1021083 begin*/
	if (karg->type == TYPE_ONLINE_HAB) {
		/* HABのオンラインの場合、タイムアウト3秒+バッファ時間
		 * (非公開パラメータhab_online_tcp_timeoutで変更可)
		 */
		rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock,
			base->cluster.hab_online_tcp_timeout
				+ HVR_W_LOCK_BUFFER_TIME);
	} else {
		/* HABのオンライン以外の場合、デフォルト(30秒) */
		rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock,
			HVR_W_LOCK_TIMEOUT);
	}
/*P1021083 end*/
	if (rc != 0) {
		karg->rc = RC_DSM_ERR;
		goto out;
	}
	
	global_rdev_entry = &dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL];
	local_rdev_entry = &dsm_rdev->rdev[HVR_DSM_MEM_LOCAL];
	
	/* レプリ構成vol数を退避 */
	sv_rpl_count = global_rdev_entry->rpl_count;	/*P1020785*/
	
/*P1021203 begin*/
	/* レプリ構成vol数を取得 */
	if (global_rdev_entry->rpl_count <= 0 ||
	    global_rdev_entry->rpl_count > HVR_RPL_MAX_DEV) {
		karg->rc = RC_ERROR;
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
			
		/* トレース保存 */
		trc_data3.hrdev = hrdev;
		trc_data3.rc = RC_ERROR;
		trc_data3.rpl_count = global_rdev_entry->rpl_count;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_RPLCNT,
			&trc_data3, sizeof(trc_data3));

		goto out;
	}
	
/*P1020714 begin*/
	/* レプリケーション用擬似デバイスが閉塞している、かつ、	  P1021244
	 * HABのrw化によるオンラインでなければエラー		  P1021244
	 */							/*P1021244*/
	if ((global_rdev_entry->blockade == HVR_RPL_BLOCKADE) &&	/*P1021244*/
	    (karg->type != TYPE_ONLINE_HAB)) {			/*P1021244*/
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
/*P1021327 delete*/
	/*P1020714 begin*/
		karg->rc = RC_BLOCKADE_RPL;
		trc_data1.rc = RC_BLOCKADE_RPL;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_IOCTL_REPLI_ONLINE_ERROR,
			&trc_data1, sizeof(trc_data1));
		goto out;
/*P1021327 delete*/
	/*P1020714 end*/
	}
/*P1021203 end*/

	/* primaryに指定されたホストのdsm_host_idを取得 */
	dsm_host_id_pri = hvr_get_dsm_host_by_hostname(karg->host_name, hrdev->id);
	if (dsm_host_id_pri == -1) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		karg->rc = RC_DSM_ERR;

		trc_data1.rc = RC_DSM_ERR;				/*P1010563*/
		trc_data1.line_num = __LINE__;				/*P1010563*/
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR, /*P1010563*/
			&trc_data1, sizeof(trc_data1));			/*P1010563*/

		goto out;
	}
	
/*P1021203 begin*/
	/* 相手側のホストのdsm_host_idを取得 */
	dsm_host_id_other = hvr_get_other_dsm_host_id(karg->host_name, hrdev->id);
	if (dsm_host_id_other == -1) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		karg->rc = RC_DSM_ERR;
		trc_data1.rc = RC_DSM_ERR;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR,
			&trc_data1, sizeof(trc_data1));
		goto out;
	}
/*P1021203 end*/

	/*通常時のactivityのチェック*/
	/* 1EBS構成の場合 */
/*P1021496 delete*/
	if (global_rdev_entry->rpl_count == 1) {
		rc = hvr_check_1ebs_online_conditions(global_rdev_entry, 
			dsm_host_id_pri, dsm_host_id_other, karg);	/*P1021350*/
		if (rc != 0) {						/*P1021350*/
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
			goto out;
		}
	}
	/* 2EBS構成の場合 */
	if (global_rdev_entry->rpl_count == 2) {
		rc = hvr_check_2ebs_online_conditions(global_rdev_entry, 
			dsm_host_id_pri, dsm_host_id_other, karg);		/*P1021350*/
		if (rc != 0) {							/*P1021350*/
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
			goto out;
		}
	}
	
	/* オンライン処理中の場合、エラーにする */
	if (global_rdev_entry->online_inprogress != HVR_ONLINE_INPROGRESS_OFF) {
		/* オンライン処理中 */
		karg->rc = RC_ONLINE_BUSY;
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

		/* トレース保存 */
		trc_data1.rc = RC_ONLINE_BUSY;				/*P1010563*/
		trc_data1.line_num = __LINE__;				/*P1010563*/
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR, /*P1010563*/
			&trc_data1, sizeof(trc_data1));			/*P1010563*/
		goto out;
	} else {
/*P1020801 begin*/
		/* グローバル面をローカル面にコピーする */
		memcpy(local_rdev_entry, 
			global_rdev_entry, 
			sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
		
		/*P1021006 begin */
		if (karg->type == TYPE_ONLINE_HAB) {
			local_rdev_entry->online_inprogress = HVR_ONLINE_INPROGRESS_ON_HAB;
		} else {
			local_rdev_entry->online_inprogress = HVR_ONLINE_INPROGRESS_ON_RPL; 
		}
		/*P1021006 end */

/*P1021543 begin*/
		/* online中はクラスタ全体で新規Write受付を停止する */
		local_rdev_entry->online_write_rx_stop = 1;

		/* dirtyレコードに記録された不一致部位を回復するためのwriteをon-secに要求することを、
		 * cmdio_inprogressに設定する。
		 * (これにより不一致部位を回復するon-pri→on-secへのwriteには、
		 *  そのパケットのonline_dirty_write_in_progressが1にセットされる。
		 *  online_write_rx_stop=1で、writeを禁止に設定していても、この回復用のwriteは処理をする)
		 */
		spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
		hrdev->rinfo.cmdio_inprogress = HVR_OPT_REPLI_ONLINE_SYNC;
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
/*P1021543 end*/

//		/* HABのオンライン処理を保留する。 */
//		hsd_hab_online_suspend(hdev);
	}
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		karg->rc = RC_DSM_ERR;
		trc_data1.rc = RC_DSM_ERR;				/*P1010563*/
		trc_data1.line_num = __LINE__;				/*P1010563*/
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR, /*P1010563*/
			&trc_data1, sizeof(trc_data1));			/*P1010563*/
		goto out2;
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

/*P1021203 begin*/
	/* online-primary側を基準に再onlineを実施するので、online-secondaryであった
	 * ホストをonline-primaryにする場合が再online時は発生しない。不要にIOを
	 * 止める可能性があるので再online時はチェックしない。
	 */
	if(karg->type != TYPE_RE_ONLINE) {
	/*P1020726 begin*/
		/* online-secondaryであったホストをonline-primaryにする場合において、
		* online-secondaryであった時点で発行された未完了のEBSへのWriteが
		* online-primaryになった後に反映される事でデータ破壊が発生する事を
		* 防ぐために、EBSへのWriteがすべて完了するまで待機する
		* IO受領の受付停止をして、readも受付停止する。
		* 01-02では本関数でボリュームへ仕掛中のIOが完了するまで待つ。
		* 01-03ではリセットを発行してEBSに仕掛中のIOを強制終了させることを検討する。*/
		rc = hvr_wait_for_vol_write_completion(hrdev);
		if (rc != 0) {
/*P1021543 begin*/
			/* エラー時もcmdio_inprogress をリセット */
			spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
			hrdev->rinfo.cmdio_inprogress = 0;
			spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
/*P1021543 end*/
/*P1020766 begin*/
			if (rc == -ETIMEDOUT) {
				karg->rc = RC_TIMEDOUT;
				trc_data1.rc = RC_TIMEDOUT;
			} else {
				karg->rc = RC_ERESTARTSYS;
				trc_data1.rc = RC_ERESTARTSYS;
			}
/*P1020766 end*/
			trc_data1.line_num = __LINE__;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR,
				&trc_data1, sizeof(trc_data1));
			goto out2;
		}
	/*P1020726 end*/
	}
/*P1021543 begin*/
	/* 待機完了後、dirty sync開始前にリセット */
	spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
	hrdev->rinfo.cmdio_inprogress = 0;
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
/*P1021543 end*/
/*P1021150 begin*/
	/* オンライン整合性チェックに必要な管理領域と
	 * dirty領域をボリュームから読み込む
	 */
	/* cluster_lock(read) */
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		karg->rc = RC_DSM_ERR;
		trc_data1.rc = RC_DSM_ERR;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_IOCTL_REPLI_ONLINE_ERROR,
			&trc_data1, sizeof(trc_data1));
		goto out2;
	}
	/* クラスタの状態をローカル変数へ取得 */
	clst_stat = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;		/*P1021475*/
	
	/* hvr_repli_online_check引数用構造体の初期化 */
	memset(&online_check, 0, sizeof(struct hvr_repli_online_check_arg));
	
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
		hvdev[i] = hrdev->hvdevs[i];
		if (hvdev[i] != NULL) {
			/* 管理領域の開始位置を保存する */
			mng_lba[i] = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
				vdev_dsm[hvdev[i]->dev_id].rplmng_lba;
			online_check.mng_lba[i] = mng_lba[i];
		}
	}
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
/*P1021203 begin*/
	rc = hvr_load_rpl_mng_areas(hvdev, iobuf, &online_check, clst_stat);	/*P1021475*/
	if (rc != 0) {
		/* 管理領域の読み込みに失敗した */
		karg->rc = rc;
		trc_data1.rc = rc;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_IOCTL_REPLI_ONLINE_ERROR,
			&trc_data1, sizeof(trc_data1));
		goto out2;
	}
/*P1021229 delete*/

	rc = hvr_load_dirty_areas(hvdev, dirty_record_iobuf, &online_check);
	if (rc != 0) {
		/* dirty領域の読み込みに失敗した */
		karg->rc = rc;
		trc_data1.rc = rc;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_IOCTL_REPLI_ONLINE_ERROR,
			&trc_data1, sizeof(trc_data1));
		goto out2;
	}
/*P1021203 end*/
/*P1021150 end*/

	/* オンライン整合性チェックを行う */
	online_rc = hvr_repli_online_check(hrdev, karg, &online_check);	/*P1021150*/
	/*hvr_repli_online_checkの結果、エラーだった場合をhvr_is_online_error_case関数で判定
	 * エラーケースの場合はオンライン処理を中止し、エラーであることを返す
	 */
	rc = hvr_is_online_error_case(online_rc, karg);		/*P1021350*//*P1021494*/
	if (rc == 1) {			/*P1010611*/ /*P1021203*//*P1021350*/
		karg->rc = online_rc;
		/*P1010615 delete*/
		trc_data1.rc = online_rc;				/*P1010563*/
		trc_data1.line_num = __LINE__;				/*P1010563*/
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR, /*P1010563*/
			&trc_data1, sizeof(trc_data1));			/*P1010563*/
		goto out2;
/*P1021150 begin*/
	} else {
/*P1021186 begin*/
		/* 差分ビットマップ非対応のバージョン[all_data_unmatchと差分ビットマップ領域が無効のバージョン]からの
		 * アップデートである。全面不一致とすべきところを「差分ビットマップなしのデータ一致」と誤認するため、
		 * 全面不一致フラグと差分ビットマップ領域およびバージョンを更新する。
		 */
		if (online_check.mng_buf[online_check.update_id]->header_blk.mng_version < HVR_MNG_VERSION_0102_1) {
			/*管理領域のバージョン、全面不一致フラグを更新する*/
			for(i = 0; i < HVR_RPL_MAX_DEV; i++) {
				if (online_check.mng_buf[i] == NULL) {
					continue;
				}
				online_check.mng_buf[i]->header_blk.mng_version = HVR_MNG_VERSION;
			}
			if (online_rc == RC_SUCCESS) {
				/*全面不一致フラグをOFFにする*/
				rc = hvr_repli_set_all_data_unmatch_flag(
					hrdev, &online_check,
					HVR_UPDATE_DSM_MNG,
					HVR_RPL_UNMATCH_OFF);
			}
			else  {
				/*全面不一致フラグをONにする*/
				rc = hvr_repli_set_all_data_unmatch_flag(
					hrdev, &online_check,
					HVR_UPDATE_DSM_MNG,
					HVR_RPL_UNMATCH_ON);
			}
			if (rc != 0) {
				karg->rc = RC_EIO;
				trc_data1.rc = RC_EIO;
				trc_data1.line_num = __LINE__;
				hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_IOCTL_REPLI_ONLINE_ERROR,
					&trc_data1, sizeof(trc_data1));
				goto out2;
			}
			/*差分ビットマップクリア*/
			for(i = 0; i < HVR_RPL_MAX_DEV; i++) {
				if (hvdev[i] == NULL) {
					continue;
				}
				rc = hvr_clear_rplmng_area(
					hvdev[i],
					HVR_CLEAR_BITMAP,
					mng_lba[i]);
				if (rc != 0) {
					karg->rc = RC_EIO;
					trc_data1.rc = RC_EIO;
					trc_data1.line_num = __LINE__;
					hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_IOCTL_REPLI_ONLINE_ERROR,
						&trc_data1, sizeof(trc_data1));
					goto out2;
				}
			}
		}
/*P1021186 end*/
		/* エラーではない場合は読み込んだ管理領域をキャッシュに反映する */
		for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
			if (hvdev[i] != NULL && online_check.mng_buf[i] != NULL) {
				memcpy(hvdev[i]->rplmng, 
				       online_check.mng_buf[i],
				       sizeof(struct hvr_rplmng));
			}
		}
	}
/*P1021150 end*/
	
/*P1020785 begin*/
	/* オンライン整合性チェックが完了した時点の
	 * 管理領域情報を退避しておく
	 */
	save_rplmng = hvr_alloc_save_rplmng();
	if (save_rplmng == NULL) {
		karg->rc = RC_ENOMEM;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_REPLI_ONLINE_ERROR,
				&trc_data1, sizeof(trc_data1));
		goto out2;
	}
	memset(save_rplmng, 0, 						/*P1020904*/
	       sizeof(struct hvr_rplmng) * HVR_RPL_MAX_DEV);		/*P1020904*/
	hvr_save_rplmng_from_hrdev(save_rplmng, hrdev);
	hvr_save_dsm_block(HVR_DSM_AREA_TYPE_RDEV,
			   hrdev->id, &save_block);
/*P1020785 end*/
/*P1021150 begin*/
	/* オンライン整合性チェックの結果に従い、差分情報を更新する */
	/* 差分同期機能が有効の場合、差分情報を更新する */
	diff_sync = online_check.mng_buf[online_check.update_id]->config_blk.control_opt.diff_sync;
	
	if (diff_sync == HVR_REPLI_CONTROL_OPT_ON) {
		/*P1021249 begin*/
		/* dirty recodeが示す領域の同期を試行するケース */
		/* セカンダリへのWrite失敗時はdirty styleに遷移させる */
		/*   (online_rc = RC_ONLINE_SUCC_DIRTY_STALEを設定しこの分岐を抜ける) */
		/* その他の試行失敗字はOnline失敗にする */
		if ((online_rc == RC_ONLINE_SUCC_DIRTY_SYNC) &&	/*P1021530*/
		    (vdev_remote != NULL)) {			/*P1021530*/
/*P1021332 begin*/
			rc = hvr_repli_online_refresh_ioseq(hrdev, karg, &online_rc);
			if (rc != 0) {
				goto out2;
			}
			if (online_rc != RC_ONLINE_SUCC_DIRTY_SYNC) {
				goto skip_dirty_sync;
			}
/*P1021332 end*/
			rc = hvr_repli_online_try_dirty_sync(hrdev, &online_check);
			if (rc) {
				if (rc == RC_ONLINE_SUCC_DIRTY_STALE) {
					online_rc = RC_ONLINE_SUCC_DIRTY_STALE;
					trc_data1.rc = RC_ONLINE_SUCC_DIRTY_STALE;
					trc_data1.line_num = __LINE__;
					hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR,
						&trc_data1, sizeof(trc_data1));
				} else {
					karg->rc = rc;
					trc_data1.rc = rc;
					trc_data1.line_num = __LINE__;
					hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR,
						&trc_data1, sizeof(trc_data1));
					goto out2;
				}
			} else {
				karg->rc = online_rc;	/*P1021582*/
			}
		}
skip_dirty_sync:	/*P1021332*/
		/*P1021249 end*/

		/* dirtyレコードをpri側の差分ビットマップに反映するケース */
		/*! RC_ONLINE_SUCC_STALE、RC_ONLINE_SUCC_STALE_DISCONNECTの場合
		 *  差分ビットマップを読まないケースもあるため、
		 *  req_read_bitmapを参照し判断する。
		 */
		if ((online_rc == RC_ONLINE_SUCC_DIRTY_STALE) ||
		    (online_rc == RC_ONLINE_SUCC_SPLIT_DISCONNECT) ||
		    (online_rc == RC_ONLINE_SUCC_SPLIT_STALE) ||
		    ((online_rc == RC_ONLINE_SUCC_STALE_DISCONNECT) && 
		     (online_check.req_read_bitmap == HVR_REQ_READ_BITMAP_ON)) ||
		    ((online_rc == RC_ONLINE_SUCC_STALE) && 
		     (online_check.req_read_bitmap == HVR_REQ_READ_BITMAP_ON)) ||		/*P1021488*/
		    (online_rc == RC_ONLINE_SUCC_SINGLE) ||					/*P1021488*/
		    (online_rc == RC_ONLINE_SUCC_STALE_SINGLE)) {				/*P1021488*/

			/*P1021330 delete */
			/* 差分ビットマップを読み込みメモリ上のhrdev->rinfo.diff_bm_infoに設定する。*/
			rc = hvr_load_and_set_diff_bitmap(
				hrdev,
				hvdev[online_check.update_id],
				mng_lba[online_check.update_id] + HVR_RPLMNG_BITMAP_OFFSET);
			if (rc != 0) {
				/* rcに関数のエラーが設定されているのでトレースにセットする。*/
				karg->rc = rc;
				trc_data1.rc = rc;
				trc_data1.line_num = __LINE__;
				hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_IOCTL_REPLI_ONLINE_ERROR,
					&trc_data1, sizeof(trc_data1));
				goto out2;
			}
			
			/* EBS1の管理領域を読みこんだ領域のアドレスを取得する */
			rplmng_ptr = online_check.mng_buf[online_check.update_id];
			
			if (rplmng_ptr->state_blk.all_data_unmatch_flag == HVR_RPL_UNMATCH_ON) {
				/* EBS1の管理領域の全面不一致フラグが既にONであれば
				 * 共有メモリの全面不一致フラグだけをONにする
				 */
				rc = hvr_repli_set_all_data_unmatch_flag(	/*1021186*/
					hrdev, &online_check, 
					HVR_UPDATE_DSM,
					HVR_RPL_UNMATCH_ON);			/*P1021186*/
				
				if (rc != 0) {
					/* トレース採取 */
					karg->rc = rc;
					trc_data1.rc = rc;
					trc_data1.line_num = __LINE__;
					hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_IOCTL_REPLI_ONLINE_ERROR,
						&trc_data1, sizeof(trc_data1));
					goto out2;
				}
			} else {
				/* EBS1の管理領域の全面不一致フラグはOFF */
				if (hvr_check_bitmap_diff_thold(hrdev) == 1) {
					/* 読み込んだ差分ビットマップが閾値を
					 * 超えている場合は全面不一致にする 
					 */
					/* 共有メモリとEBS1の管理領域の
					 * 全面不一致フラグをONにする
					 */
					rc = hvr_repli_set_all_data_unmatch_flag(	/*P1021186*/
						hrdev, &online_check, 
						HVR_UPDATE_DSM_MNG,
						HVR_RPL_UNMATCH_ON);			/*P1021186*/
					
					if (rc != 0) {
						/* トレース採取 */
						karg->rc = rc;
						trc_data1.rc = rc;
						trc_data1.line_num = __LINE__;
						hvr_global_trc(HVR_TRC_MAIN, 
							HVR_T_IOCTL_REPLI_ONLINE_ERROR,
							&trc_data1, sizeof(trc_data1));
						goto out2;
					}
				} else {
					/* 読み込んだ差分ビットマップが閾値以下の場合
					 * dirtyレコードを差分ビットマップに反映する 
					 */
					/*! conv_dirty_idが0、1以外は
					 *  dirtyを差分ビットマップに反映しない
					 */
					if ((online_check.conv_dirty_id == 0) ||
					    (online_check.conv_dirty_id == 1)) {
						rc = hvr_repli_online_conv_dirty_to_bitmap(
							hrdev,
							&online_check);
						
						if (rc != 0) {
							karg->rc = RC_ONLINE_EUPDATE;		/*P1021167*/
							trc_data1.rc = RC_ONLINE_EUPDATE;	/*P1021167*/
							trc_data1.line_num = __LINE__;
							hvr_global_trc(HVR_TRC_MAIN, 
								HVR_T_IOCTL_REPLI_ONLINE_ERROR,
								&trc_data1, sizeof(trc_data1));
							goto out2;
						}
					}
				}
			}
		}
	}
	/* 確保した管理領域、dirty領域、差分ビットマップ用領域の
	 * 解放は本関数の最後で行う
	 */
/*P1021150 end*/

	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		karg->rc = RC_DSM_ERR;
		trc_data1.rc = RC_DSM_ERR;				/*P1010563*/
		trc_data1.line_num = __LINE__;				/*P1010563*/
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR, /*P1010563*/
			&trc_data1, sizeof(trc_data1));			/*P1010563*/
		
		/* P1020795 begin*/
		/* ここに来るのはrpl_dev_lockの確保に失敗したケース。
		 * online_inprogressをOFFに戻す時も
		 * rpl_dev_lock確保に失敗するかもしれないが
		 * OFFに戻すよう試みる。
		 */
		goto out2;
		/* P1020795 end*/
	}

/*P1020726 begin*/
	/* 2ボリュームの構成の擬似デバイスが					P1021124
	 * online-disableにならずにオンライン可能な場合				P1021124
	 * 新しいシーケンス番号を採番して通知する */
	/* 東京AZの修正により、2ボリュームでも管理領域の読み込みが失敗しても擬似デバイス
	 * を構成するので、クラスタの状態の条件追加する。
	 * Ready(S)の場合は、オンライン可能な状態であってもシーケンス番号の採番
	 * と通知は行わない。
	 */
	if ((global_rdev_entry->rpl_count == 2) &&
	    (vdev_remote != NULL) &&						/*P1021530*/
	    (clst_stat != HVR_CLST_STAT_READY_S) &&				/*P1021530*/
	    (online_rc != RC_ONLINE_SUCC_STALE_DISCONNECT) &&			/*P1021124*/
	    (online_rc != RC_ONLINE_SUCC_SPLIT_DISCONNECT) &&			/*P1021124*/
	    (online_rc != RC_ONLINE_SUCC_DIRTY_SYNC) &&				/*P1021332*/
	    (online_rc != RC_ONLINE_SUCC_DIRTY_STALE)) {			/*P1021332*/
/*P1020855 delete*/
/*P1021332 begin*/
		rc = hvr_repli_online_refresh_ioseq(hrdev, karg, &online_rc);
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
			goto out2;
		}
	}
/*P1021332 end*/
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(local_rdev_entry, 
		global_rdev_entry, 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
/*P1020726 end*/
	/* primaryに設定されたホストをon-priに設定する。*/
	local_rdev_entry->rdev_each_host[dsm_host_id_pri].activity =
					HVR_RPL_ACT_ONLINE_PRIMARY;
	/* 相手ホストのactivityを設定する */
	if (global_rdev_entry->rpl_count == 1) {
		local_rdev_entry->rdev_each_host[dsm_host_id_other].activity =
					HVR_RPL_ACT_ONLINE_DISABLE;
		/*P1021475 begin */
		/* Ready(S)では通常の1VOL(sync(sync,-))以外の場合 
		 * 1volのstale(sync,stale)に変更する。
		 * sync(sync,sync)のRC_ONLINE_SUCC_SINGLEの場合、管理領域を更新する。
		 */
		if (clst_stat == HVR_CLST_STAT_READY_S && 
		    online_rc == RC_ONLINE_SUCC_STALE_SINGLE) {	/*P1021539*/

			/* primaryのvdevを取得する */
			pri_hvdev = hrdev->hvdevs[online_check.update_id];
			if (pri_hvdev == NULL) {
				retcode = RC_ONLINE_EUPDATE;
				line_num = __LINE__;
				karg->rc = retcode;
				trc_data1.rc = retcode;
				trc_data1.line_num = line_num;
				hvr_global_trc(HVR_TRC_MAIN,
				    HVR_T_IOCTL_REPLI_ONLINE_ERROR,
				    &trc_data1, sizeof(trc_data1));
				hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
				goto out2;
			}
			rpl_id = pri_hvdev->rpl_id;

			/* Read(s)で コピー前が2vol構成のだった場合、
			 * 1volのstale(sync,stale)に変更する。
			 */
			local_rdev_entry->rpl_status = HVR_RPL_STATE_STALE;			/*P1021488*/
			local_rdev_entry->real_dev_status[rpl_id] = HVR_RPL_VOLSTATE_SYNC;
			local_rdev_entry->real_dev_status[1 - rpl_id] = HVR_RPL_VOLSTATE_STALE;	/*P1021488*/
			/* EBS上もstale(sync,stale)に変更する */
			online_check.mng_buf[online_check.update_id]->state_blk
			    .rpl_status = HVR_RPL_STATE_STALE;					/*P1021488*/
			online_check.mng_buf[online_check.update_id]->state_blk
			    .real_dev_status[rpl_id] = HVR_RPL_VOLSTATE_SYNC;
			online_check.mng_buf[online_check.update_id]->state_blk
			    .real_dev_status[1 - rpl_id] = HVR_RPL_VOLSTATE_STALE;		/*P1021488*/
			
			/* シーケンス番号を更新 */
			online_check.mng_buf[online_check.update_id]->state_blk.seqno++;
			/* 時刻を更新 */
			ktime_get_real_ts64(&now_tv);
			memcpy((void *)&(online_check.mng_buf[online_check.update_id]->state_blk.
			    update_time),(void *)&now_tv, sizeof(struct timespec64));
			/* ディスク上の管理領域を書き換える */
			/* A面、B面のどちらを更新するかを決定する */
			io_lba = online_check.mng_lba[online_check.update_id] + HVR_RPLMNG_TBL_OFFSET;
			if ((online_check.mng_buf[online_check.update_id]->state_blk.seqno % 2) != 0) {
				io_lba += HVR_TABLE_SECTOR;
			}
			rc = hvr_ioctl_rpl_mng_io(
			    pri_hvdev, io_lba, (char *)online_check.mng_buf[online_check.update_id],
			    sizeof(struct hvr_rplmng),
			    DMA_TO_DEVICE, 0);
			if (rc != 0) {
				/* 管理領域更新失敗 */
				/* 既にReady(S)で切断状態
				 * 共有メモリをupdateする前なので、退避した内容で回復する
				 */
				hvr_recover_dsm_rollback_to_local(&save_block);
				hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
				
				karg->rc = RC_ONLINE_EUPDATE;
				trc_data1.rc = karg->rc;
				trc_data1.line_num = __LINE__;
				hvr_global_trc(HVR_TRC_MAIN,
				    HVR_T_IOCTL_REPLI_ONLINE_ERROR,
				    &trc_data1, sizeof(trc_data1));
				goto out2;
			}
		}
		/*P1021475 end */
/*P1021539 delete*/
		karg->rc = online_rc;	/*P1021582*/
	}
	
	if (global_rdev_entry->rpl_count == 2) {
		/* 状態をstaleにしてonline可の場合 */
		if ((online_rc == RC_ONLINE_SUCC_SPLIT_STALE) || /*P1010614*//*P1020810*//*P1020969*/
		    (online_rc == RC_ONLINE_SUCC_DIRTY_STALE) || /*P1020969*/
		    (online_rc == RC_ONLINE_SUCC_SPLIT_STALE_ALL_UNMATCH) ||	/*P1021150*/
		    (online_rc == RC_ONLINE_SUCC_SPLIT_DISCONNECT) ||		/*P1020810*//*P1021475*/	
		    (online_rc == RC_ONLINE_SUCC_SPLIT_BRAIN_STALE_ALL_UNMATCH)) {	/*P1021475*/
			/* 状態をstaleにする */
			
/*P1020810 begin*/
			if ((online_rc == RC_ONLINE_SUCC_SPLIT_STALE) ||		/*P1020969*/
			    (online_rc == RC_ONLINE_SUCC_SPLIT_STALE_ALL_UNMATCH) ||	/*P1021150*/
			    (online_rc == RC_ONLINE_SUCC_DIRTY_STALE) ||		/*P1020969*/	/*P1021475*/
			    (online_rc == RC_ONLINE_SUCC_SPLIT_BRAIN_STALE_ALL_UNMATCH)) {	/*P1021475*/
				/* 2EBS構成で両方の管理領域を読み込めた場合は
				 * sec側をon-secでオンラインを成功させる。
				 */
				local_rdev_entry->rdev_each_host[dsm_host_id_other].activity =
						HVR_RPL_ACT_ONLINE_SECONDARY;
			} else {
				/* 2EBS構成でpri側の管理領域しか読み込めなかった場合は
				 * sec側をon-disでオンラインを成功させる。
				 */
				local_rdev_entry->rdev_each_host[dsm_host_id_other].activity =
						HVR_RPL_ACT_ONLINE_DISABLE;
			}
/*P1020810 end*/
/*P1021150 begin*/
			/* RC_ONLINE_SUCC_SPLIT_STALE_ALL_UNMATCH,
			 * RC_ONLINE_SUCC_SPLIT_BRAIN_STALE_ALL_UNMATCHの時、
			 * 全面不一致フラグ(DSM)をONにする
			 */
			if (online_rc == RC_ONLINE_SUCC_SPLIT_STALE_ALL_UNMATCH || 		/*P1021475*/
			    online_rc == RC_ONLINE_SUCC_SPLIT_BRAIN_STALE_ALL_UNMATCH) {	/*P1021475*/
				local_rdev_entry->all_data_unmatch_flag = HVR_RPL_UNMATCH_ON;
			}
/*P1021150 end*/
			local_rdev_entry->rpl_status = HVR_RPL_STATE_STALE;
			
			/* プライマリ側に指定されたホストに接続されているvdevのrpl_idを取得する*//*P1020727*/
			for (i = 0; i < HVR_MAX_HOSTS; i++) {
				if (strncmp(local_rdev_entry->rpl_host_vol_alias[i].host_name,
					    karg->host_name,
					    HVR_MAX_HOSTNAME) == 0) {				/*P1020729*/
					
					for (j = 0; j < HVR_RPL_MAX_DEV; j++) {
						if (hrdev->hvdevs[j] == NULL) {			/*P1021475*/
							continue;				/*P1021475*/
						}						/*P1021475*/
						if (strncmp(local_rdev_entry->rpl_host_vol_alias[i].vol_id,
							    hrdev->hvdevs[j]->serial_number,	/*P1010676*/
							    HVR_MAX_VOLUME_ID) == 0) {
							pri_hvdev = hrdev->hvdevs[j];		/*P1020727*/
							sec_hvdev = hrdev->hvdevs[1 - j];	/*P1020792*/
							rpl_id = hrdev->hvdevs[j]->rpl_id;	/*P1010676*/
							break;
						}
					}
				}
			}
/*P1021475 begin */
			/* 擬似デバイスの構成数(rpl_count)と読み込みが成功したボリュームが
			 * 2でない場合がある。そのため、pri側で合ってもNULLチェックをする。
			 */
			if (pri_hvdev == NULL) {
				hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);			/*P1021544*/
				/* 相手側ホストが接続しているか確認する */
				spin_lock_irqsave(&base->base_lock, irq);
				conn = hvr_get_connection_to_remote_2host();
				if (conn == NULL) {
					spin_unlock_irqrestore(&base->base_lock, irq);
					karg->rc = RC_ONLINE_EUPDATE;
					trc_data1.rc = RC_ONLINE_EUPDATE;
					trc_data1.line_num = __LINE__;
					hvr_global_trc(HVR_TRC_MAIN,
					    HVR_T_IOCTL_REPLI_ONLINE_ERROR,
					    &trc_data1, sizeof(trc_data1));
					goto out2;
				}
				rc = hvr_host_check_disconnect(conn);
				spin_unlock_irqrestore(&base->base_lock, irq);
				if (rc != 0) {
					/* 接続していない場合、共有メモリを回復する */
					hvr_recover_dsm_rollback_to_local(&save_block);
					retcode = RC_HOST_DISCONNECT;
					line_num = __LINE__;
				} else {
					retcode  = RC_ONLINE_EUPDATE;
					line_num = __LINE__;
				}
				
				karg->rc = retcode;
				trc_data1.rc = retcode;
				trc_data1.line_num = line_num;
				hvr_global_trc(HVR_TRC_MAIN,
				    HVR_T_IOCTL_REPLI_ONLINE_ERROR,
				    &trc_data1, sizeof(trc_data1));
				goto out2;
			}
/*P1021475 end */
/*P1021203 begin*/
			if(karg->type == TYPE_RE_ONLINE || 		/*P1021519*/
			   online_rc == RC_ONLINE_SUCC_SPLIT_BRAIN_STALE_ALL_UNMATCH) { /*P1021519*/
				/* 再onlineの場合は明示的にstale(sync,stale)にする
				 * ため、プライマリ側のsyncの部分も上書きする。
				 */
				/* スプリットブレインで強制オンラインする場合、	*P1021519*
				 * DSM上のreal_dev_statusはseqnoの新しい方の	*P1021519*
			   	 * 情報を持っておりpri側がstaleのことがあるため	*P1021519*
				 * pri側にsyncを設定する 			*P1021519*/
				local_rdev_entry->real_dev_status[rpl_id] = HVR_RPL_VOLSTATE_SYNC;
			}
/*P1021203 end*/
			/* セカンダリ側のreal_dev_statusを強制的にstaleに設定する *//*P1020727*/
			local_rdev_entry->real_dev_status[1 - rpl_id] = HVR_RPL_VOLSTATE_STALE;	/*P1020729*/
			
/*P1020751 begin*/
			/* rpl_dev_lock(read) */
			rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock,
				HVR_R_LOCK_TIMEOUT, 0);
			if (rc != 0) {
/*P1020785 begin*/
				hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);			/*P1021544*/
				/* 相手側ホストが接続しているか確認する */
				spin_lock_irqsave(&base->base_lock, irq);
				conn = hvr_get_connection_to_remote_2host();
				rc = hvr_host_check_disconnect(conn);
				spin_unlock_irqrestore(&base->base_lock, irq);
				if (rc != 0) {
					/* 接続していない場合、共有メモリを回復する */
					hvr_recover_dsm_rollback_to_local(&save_block);
					retcode = RC_HOST_DISCONNECT;
					line_num = __LINE__;
				} else {
					retcode  = RC_DSM_ERR;
					line_num = __LINE__;
				}
				
				karg->rc = retcode;
				trc_data1.rc = retcode;
				trc_data1.line_num = line_num;
/*P1020785 end*/
				hvr_global_trc(HVR_TRC_MAIN,
					HVR_T_IOCTL_REPLI_ONLINE_ERROR,
					&trc_data1, sizeof(trc_data1));
				goto out2;
			}
			/* 管理領域の開始位置を取得する */
			rplmng_lba = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
					vdev_dsm[pri_hvdev->dev_id].rplmng_lba;
			hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
/*P1020751 end*/
/*P1020727 begin*/
			mng   = pri_hvdev->rplmng;
			state = &(mng->state_blk);
			
			/* hvdev上のキャッシュをstale状態に更新 */
			state->seqno++;				/*P1020751*/
			state->rpl_status	  = HVR_RPL_STATE_STALE;
			state->real_dev_status[rpl_id] = HVR_RPL_VOLSTATE_SYNC;
			state->real_dev_status[1 - rpl_id] = HVR_RPL_VOLSTATE_STALE;
/*P1021150 begin*/
			/* RC_ONLINE_SUCC_SPLIT_STALE_ALL_UNMATCH、
			 * RC_ONLINE_SUCC_SPLIT_BRAIN_STALE_ALL_UNMATCHの時、
			 * 全面不一致フラグ(管理領域)をONにする
			 */
			if (online_rc == RC_ONLINE_SUCC_SPLIT_STALE_ALL_UNMATCH || 		/*P1021475*/	
			    online_rc == RC_ONLINE_SUCC_SPLIT_BRAIN_STALE_ALL_UNMATCH) {	/*P1021475*/
				state->all_data_unmatch_flag = HVR_RPL_UNMATCH_ON;
			}
/*P1021150 end*/
			ktime_get_real_ts64(&now_tv);
			memcpy((void *)&(state->update_time),
				(void *)&now_tv, sizeof(struct timespec64));
			
			/* ディスク上の管理領域を書き換える */
			/* A面、B面のどちらを更新するかを決定する */
			io_lba = rplmng_lba + HVR_RPLMNG_TBL_OFFSET;
			if ((state->seqno % 2) != 0) {
				io_lba += HVR_TABLE_SECTOR;
			}
			rc = hvr_ioctl_rpl_mng_io(
				pri_hvdev, io_lba, (char *)mng,
				sizeof(struct hvr_rplmng),
				DMA_TO_DEVICE, 0);
			if (rc != 0) {
				/* 管理領域更新失敗 */
/*P1020785 begin*/
				/* 共有メモリをupdateする前なので、退避した内容で回復する */
				/* 相手側ホストが接続しているか確認する */
				spin_lock_irqsave(&base->base_lock, irq);
				conn = hvr_get_connection_to_remote_2host();
				rc = hvr_host_check_disconnect(conn);
				spin_unlock_irqrestore(&base->base_lock, irq);
				if (rc != 0) {
					/* 接続していない場合、共有メモリを回復する */
					hvr_recover_dsm_rollback_to_local(&save_block);
					retcode = RC_HOST_DISCONNECT;
					line_num = __LINE__;
				} else {
					retcode  = RC_ONLINE_EUPDATE;
					line_num = __LINE__;
				}
				
				karg->rc = retcode;
				trc_data1.rc = retcode;
				trc_data1.line_num = line_num;
/*P1020785 end*/
				hvr_global_trc(HVR_TRC_MAIN,
					HVR_T_IOCTL_REPLI_ONLINE_ERROR,
					&trc_data1, sizeof(trc_data1));
				
				/* 管理領域更新に失敗したため、online前の状態に回復する */
/*P1020785 delete*/
				state->seqno--;			/*P1020751*/
				state->rpl_status	  = HVR_RPL_STATE_SYNC;
				state->real_dev_status[rpl_id] = HVR_RPL_VOLSTATE_SYNC;
				state->real_dev_status[1 - rpl_id] = HVR_RPL_VOLSTATE_SYNC;
				state->all_data_unmatch_flag = HVR_RPL_UNMATCH_OFF;	/*P1021150*/
				hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

				goto out2;
			}
/*P1020792 begin*/
			/* 2EBS構成で両方の管理領域を読み込めた時は
			 * secの管理領域も更新する
			 */
			if (online_rc == RC_ONLINE_SUCC_SPLIT_STALE_ALL_UNMATCH ||	/*P1020969*//*P1021150*/
			    online_rc == RC_ONLINE_SUCC_DIRTY_STALE ||				/*P1021475*/	
			    online_rc == RC_ONLINE_SUCC_SPLIT_BRAIN_STALE_ALL_UNMATCH) {	/*P1020969*//*P1021475*/	
/*P1021475 begin */
				/* 擬似デバイスの構成数(rpl_count)と読み込みが成功したボリュームが
				 * 2でない場合がある。そのため、NULLチェックの場合は管理領域の更新
				 * を行わない。
				 */
				if (sec_hvdev != NULL) {
					rc = hvr_ioctl_rpl_mng_io(
						sec_hvdev, io_lba, (char *)mng,
						sizeof(struct hvr_rplmng),
						DMA_TO_DEVICE, 0);
				
					if (rc != 0) {
						/* sec側の管理領域更新失敗 */
						/* secの管理領域更新には失敗したが
						 * pri側は成功しているため
						 * online前の状態回復は行わない
						 */
						/* トレースだけ出力し、処理は継続する */
						trc_data1.rc = RC_ONLINE_EUPDATE;
						trc_data1.line_num = __LINE__;
						hvr_global_trc(HVR_TRC_MAIN,
						    HVR_T_IOCTL_REPLI_ONLINE_ERROR,
						    &trc_data1, sizeof(trc_data1));
					}
				} else {
					/* sec_hvdevがNULLの場合は、両方の管理領域を読み込めていない状態なので
					 * sec側の管理領域更新失敗と同等に扱う。
					 */
/*P1021475 end */
					/* トレースだけ出力し、処理は継続する */
					trc_data1.rc = RC_ONLINE_EUPDATE;
					trc_data1.line_num = __LINE__;
					hvr_global_trc(HVR_TRC_MAIN,
						HVR_T_IOCTL_REPLI_ONLINE_ERROR,
						&trc_data1, sizeof(trc_data1));
				}
			}
/*P1020792 end*/
			/* 管理領域更新したのでseqnoを+1する	  P1020734*/
			local_rdev_entry->rplmng_seqno++;	/*P1020734*/
			
			karg->rc = online_rc;			/*P1021582*/
/*P1020727 end*/
/*P1010611 begin*/
		} else if ((online_rc == RC_ONLINE_SUCC_STALE) ||
			   (online_rc == RC_ONLINE_SUCC_STALE_DISCONNECT) ||	/*P1021150*/
			   (online_rc == RC_ONLINE_SUCC_STALE_ALL_UNMATCH)) {	/*P1021150*/
			/* プライマリに指示されている方のホストに接続されているボリュームを
			 * syncにしてonlineに成功させる*/
			/* プライマリに指示されている方のホストに接続されているボリュームがstaleの場合は
			 * online_checkに失敗してこのパスが通ることはない */

			/* プライマリ側では無い方のホストをセカンダリに設定する */
			local_rdev_entry->rdev_each_host[dsm_host_id_other].activity =
					HVR_RPL_ACT_ONLINE_SECONDARY;
			local_rdev_entry->rpl_status = HVR_RPL_STATE_STALE;
			
			/* プライマリ側に指定されたホストに接続されているvdevのrpl_idを取得する */
			for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
				if (strncmp(local_rdev_entry->rpl_host_vol_alias[i].host_name,
					    karg->host_name,
					    HVR_MAX_HOSTNAME) == 0) {				/*P1020729*/
					
					for (j = 0; j < HVR_RPL_MAX_DEV; j++) {			/*P1021475*/
						if (hrdev->hvdevs[j] == NULL) {			/*P1021475*/
							continue;				/*P1021475*/
						}						/*P1021475*/
						if (strncmp(local_rdev_entry->rpl_host_vol_alias[i].vol_id,
							    hrdev->hvdevs[j]->serial_number,
							    HVR_MAX_VOLUME_ID) == 0) {
							rpl_id = hrdev->hvdevs[j]->rpl_id;
							break;
						}
					}
				}
			}
			
/*P1021203 begin*/
			if(karg->type == TYPE_RE_ONLINE) {
				/* 再onlineの場合は明示的にstale(sync,stale)にする
				 * ため、プライマリ側のsyncの部分も上書きする。
				 */
				local_rdev_entry->real_dev_status[rpl_id] = HVR_RPL_VOLSTATE_SYNC;
			}
/*P1021203 end*/
			/* セカンダリ側のreal_dev_statusを強制的にstaleに設定する */
			local_rdev_entry->real_dev_status[1 - rpl_id] = HVR_RPL_VOLSTATE_STALE;

/*P1021150 begin*/
			if (online_rc == RC_ONLINE_SUCC_STALE_DISCONNECT) {
				/* 2EBS構成でpri側の管理領域しか読み込めなかった場合は
				 * sec側をon-disでオンラインを成功させる。
				 */
				local_rdev_entry->rdev_each_host[dsm_host_id_other].activity =
						HVR_RPL_ACT_ONLINE_DISABLE;
			} else {
				/* 2EBS構成で両方の管理領域を読み込めた場合は
				 * sec側をon-secでオンラインを成功させる。
				 */
				local_rdev_entry->rdev_each_host[dsm_host_id_other].activity =
						HVR_RPL_ACT_ONLINE_SECONDARY;
			}
			/* RC_ONLINE_SUCC_STALE_ALL_UNMATCHの時は全面不一致にする */
			if (online_rc == RC_ONLINE_SUCC_STALE_ALL_UNMATCH) {
				/* 全面不一致フラグをONに変更する(dsm、管理領域) */
				local_rdev_entry->all_data_unmatch_flag = HVR_RPL_UNMATCH_ON;
				
				rc = hvr_repli_set_all_data_unmatch_flag(	/*P1021186*/
					hrdev, &online_check,
					HVR_UPDATE_MNG, 
					HVR_RPL_UNMATCH_ON);			/*P1021186*/
				
				if (rc != 0) {
					hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);		/*P1021544*/
					/* トレース採取 */
					karg->rc = rc;
					trc_data1.rc = rc;
					trc_data1.line_num = __LINE__;
					hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_IOCTL_REPLI_ONLINE_ERROR,
						&trc_data1, sizeof(trc_data1));
					goto out2;
				}
			}
/*P1021150 end*/

			/* セカンダリをstale状態にした上で成功で返す */	/*P1020898*/
			karg->rc = online_rc;			/*P1021582*/
/*P1010611 end*/
		} else {
			local_rdev_entry->rdev_each_host[dsm_host_id_other].activity =
					HVR_RPL_ACT_ONLINE_SECONDARY;
		}
	}
	
	/* dirtyレコードの対応が完了しているためデバイス閉塞解除	  P1021244
	 * 閉塞解除状態でも状態が変わらないため状態チェックは不要	  P1021244
	 */							/*P1021244*/
	local_rdev_entry->blockade = HVR_RPL_UNBLOCKADE;	/*P1021244*/
	spin_lock_irqsave(&(hrdev->hrdev_lock), irq);		/*P1021244*/
	hrdev->self_blockade = HVR_RPL_UNBLOCKADE;		/*P1021244*/
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);	/*P1021244*/

	/* localを更新しているのでupdateする */
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
/*P1020785 begin*/
		/* 共有メモリの更新に失敗した */
		/* 相手側ホストが接続しているか確認する */
		spin_lock_irqsave(&base->base_lock, irq);
		conn = hvr_get_connection_to_remote_2host();
		rc = hvr_host_check_disconnect(conn);
		spin_unlock_irqrestore(&base->base_lock, irq);
		
		if (rc != 0) {
			/* 相手側ホストが接続していない */
			/* 退避した内容で共有メモリを回復する */
			hvr_recover_dsm_rollback_to_local(&save_block);
			
			/* 管理領域とキャッシュも回復する */
			if ((sv_rpl_count == 2) && 
			    ((online_rc == RC_ONLINE_SUCC_SPLIT_STALE) ||	/*P1020969*/
			     (online_rc == RC_ONLINE_SUCC_DIRTY_STALE) ||	/*P1020969*/
			     (online_rc == RC_ONLINE_SUCC_SPLIT_STALE_ALL_UNMATCH) ||	/*P1021150*/
			     (online_rc == RC_ONLINE_SUCC_SPLIT_DISCONNECT))) {	/*P1020969*/
				/* hvdev上のキャッシュをonline前の状態に回復する */
				state->seqno++;	
				state->rpl_status = HVR_RPL_STATE_SYNC;
				state->real_dev_status[rpl_id] = HVR_RPL_VOLSTATE_SYNC;
				state->real_dev_status[1 - rpl_id] = HVR_RPL_VOLSTATE_SYNC;
				state->all_data_unmatch_flag = HVR_RPL_UNMATCH_OFF;	/*P1021150*/
				ktime_get_real_ts64(&now_tv);
				memcpy((void *)&(state->update_time),
					(void *)&now_tv, sizeof(struct timespec64));
				
				/* ディスク上の管理領域を書き換える */
				/* A面、B面のどちらを更新するかを決定する */
				io_lba = rplmng_lba + HVR_RPLMNG_TBL_OFFSET;
				if ((state->seqno % 2) != 0) {
					io_lba += HVR_TABLE_SECTOR;
				}
				rc = hvr_ioctl_rpl_mng_io(
					pri_hvdev, io_lba, (char *)mng,
					sizeof(struct hvr_rplmng),
					DMA_TO_DEVICE, 0);
				if (rc != 0) {
					/* 管理領域の回復に失敗したことを
					 * トレースに記録して処理を継続する
					 */
					trc_data1.rc = RC_ONLINE_EUPDATE;
					trc_data1.line_num = __LINE__;
					hvr_global_trc(HVR_TRC_MAIN, 
							HVR_T_IOCTL_REPLI_ONLINE_ERROR,
							&trc_data1, sizeof(trc_data1));
				}
			}
			retcode  = RC_HOST_DISCONNECT;
			line_num = __LINE__;
		} else {
			retcode  = RC_DSM_ERR;
			line_num = __LINE__;
		}
		karg->rc = retcode;
		trc_data1.rc = retcode;				/*P1010563*/
		trc_data1.line_num = line_num;			/*P1010563*/
/*P1020785 end*/
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR, /*P1010563*/
			&trc_data1, sizeof(trc_data1));			/*P1010563*/
		goto out2;
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

/*P1020969 begin*/
	/* RC_ONLINE_SUCC_SPLIT_DISCONNECT、
	 * RC_ONLINE_SUCC_STALE_DISCONNECTは
	 * 相手をon-disにしてオンライン成功させるため、
	 * 擬似デバイスはsplit状態にする */
	if ((online_rc == RC_ONLINE_SUCC_SPLIT_DISCONNECT) ||	/*P1021150*/
	    (online_rc == RC_ONLINE_SUCC_STALE_DISCONNECT)) {	/*P1021150*/
		/* 対象の擬似デバイスをsplit状態に設定 */
		hrv_split_rpl_device(hrdev);
	}
/*P1020969 end*/

	/* rpl_dev_lockのリーダーをprimaryに変更する */
	rc = hvr_dsm_set_rpl_dev_lock_host(dsm_rdev);
	if (rc != 0) {
/*P1020785 begin*/
		/* rpl_dev_lockのリーダー変更に失敗した */
		/* 相手側ホストが接続しているか確認する */
		spin_lock_irqsave(&base->base_lock, irq);
		conn = hvr_get_connection_to_remote_2host();
		rc = hvr_host_check_disconnect(conn);
		spin_unlock_irqrestore(&base->base_lock, irq);
		
		if (rc != 0) {
			/* 相手側ホストが接続していない */
			/* 退避した内容で共有メモリを回復する */
			hvr_recover_dsm_rollback_to_local(&save_block);
			
			/* 管理領域とキャッシュも回復する */
			if ((sv_rpl_count == 2) && 
			    ((online_rc == RC_ONLINE_SUCC_SPLIT_STALE) ||	/*P1020969*/
			     (online_rc == RC_ONLINE_SUCC_DIRTY_STALE) ||	/*P1020969*/
			     (online_rc == RC_ONLINE_SUCC_SPLIT_STALE_ALL_UNMATCH) ||	/*P1021150*/
			     (online_rc == RC_ONLINE_SUCC_SPLIT_DISCONNECT))) {	/*P1021475*/
				/* hvdev上のキャッシュをonline前の状態に回復する */
				state->seqno++;	
				state->rpl_status = HVR_RPL_STATE_SYNC;
				state->real_dev_status[rpl_id] = HVR_RPL_VOLSTATE_SYNC;
				state->real_dev_status[1 - rpl_id] = HVR_RPL_VOLSTATE_SYNC;
				state->all_data_unmatch_flag = HVR_RPL_UNMATCH_OFF;	/*P1021150*/
				ktime_get_real_ts64(&now_tv);
				memcpy((void *)&(state->update_time),
					(void *)&now_tv, sizeof(struct timespec64));
				
				/* ディスク上の管理領域を書き換える */
				/* A面、B面のどちらを更新するかを決定する */
				io_lba = rplmng_lba + HVR_RPLMNG_TBL_OFFSET;
				if ((state->seqno % 2) != 0) {
					io_lba += HVR_TABLE_SECTOR;
				}
				rc = hvr_ioctl_rpl_mng_io(
					pri_hvdev, io_lba, (char *)mng,
					sizeof(struct hvr_rplmng),
					DMA_TO_DEVICE, 0);
				if (rc != 0) {
					/* 管理領域更新失敗 */
					/* 管理領域の回復に失敗したことを
					 * トレースに記録して処理を継続する
					 */
					trc_data1.rc = RC_ONLINE_EUPDATE;
					trc_data1.line_num = __LINE__;
					hvr_global_trc(HVR_TRC_MAIN, 
							HVR_T_IOCTL_REPLI_ONLINE_ERROR,
							&trc_data1, sizeof(trc_data1));
				}
			}
			retcode  = RC_HOST_DISCONNECT;
			line_num = __LINE__;
		} else {
			retcode  = RC_DSM_ERR;
			line_num = __LINE__;
		}
		karg->rc = retcode;
		trc_data1.rc = retcode;				/*P1010563*/
		trc_data1.line_num = line_num;			/*P1010563*/
/*P1020785 end*/
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR, /*P1010563*/
			&trc_data1, sizeof(trc_data1));			/*P1010563*/
		goto out2;
	}

	/* 管理領域取得に失敗した側のポインタはNULLで呼び出す */
//	rc = hvr_repli_online_chk(hrdev, mng_buf[0], mng_buf[1], karg->type, &succ_mid);
//	karg->rc = rc;
//
//	if (rc == RC_ONLINE_SUCC_INTLK) {
//		/* たすきがけ障害の可能性ありだが、読み込みの成功したVOLの
//		 * 管理領域を更新し、ONLINEにする。HA Boosterの制御グループに
//		 * 属しており、アクセス制御状態がroの場合は、管理領域を更新
//		 * せずにONLINEにする。
//		 */
//		if ((hrdev->cgpid >= 0) &&
//		    (hrdev->mirror_cfg_value.acc_status == HSDRVL_ACC_STATUS_RO)) {
//			karg->rc = RC_ONLINE_SUCC_INTLK;
//
//			hdev->minfo.minfo_mirror.activity =
//				HSDRVL_MIRROR_ACT_ONLINE;
//		} else {
//			rc_io = hvr_repli_online_mng(hrdev.hvdevs[succ_mid],
//						      &spinlock_flag);
//			if (rc_io != 0) {
//				/* 管理領域の更新失敗 */
//				karg->rc = RC_ONLINE_EUPDATE;
//			} else {
//				/* 管理領域の更新成功 */
//				karg->rc = RC_ONLINE_SUCC_INTLK;
//
//				/* ミラー用擬似デバイスの状態を更新 */
//				hrdev.activity = HSDRVL_MIRROR_ACT_ONLINE;
//			}
//		}
//	} else if (rc == RC_ONLINE_SUCC_SRECV) {
//		/* dirty部位の内容をコピーしてからオンラインにする。ただし、
//		 * HA Boosterの制御グループに属しており、アクセス制御状態が
//		 * roの場合は、管理領域を更新せずにONLINEにする。
//		 */
//		if ((hdev->cgpid >= 0) &&
//		    (hdev->mirror_cfg_value.acc_status == HSDRVL_ACC_STATUS_RO)) {
//			karg->rc = RC_SUCCESS;
//
//			hdev->minfo.minfo_mirror.activity =
//				HSDRVL_MIRROR_ACT_ONLINE;
//		} else {
//			/* dirty部位の内容をコピーして一致させる。 */
//			/*P16SLO53 delete*/
//			rc_io = hsd_mirror_dirty_copy(hdev, &spinlock_flag);
//			/*P16SLO53 delete*/
//			if (rc_io != 0) {
//				/* I/Oエラーが発生 */
//				karg->rc = RC_EIO;
//			} else {
//				/* ditry部位の情報のコピーに成功していたらdirty
//				 * 部位の情報をクリア(有効レコード数0で更新)する
//				 */
//				rc_io = hsd_mirror_dirty_clear(hdev,
//					&spinlock_flag);
//				if (rc_io != 0) {
//					/* 管理領域の更新失敗 */
//					karg->rc = RC_ONLINE_EUPDATE;
//				} else {
//					/* 管理領域の更新成功 */
//					karg->rc = RC_SUCCESS;
//
//					/* ミラー用擬似デバイスの状態を更新 */
//					hdev->minfo.minfo_mirror.activity 
//						= HSDRVL_MIRROR_ACT_ONLINE;
//				}
//			}
//		}
//	} else if (rc == RC_ONLINE_SUCC_RDIFF) {
//		/* sync側のLUから差分ビットマップを読み込んでからオンライン
//		 * にする
//		 */
//		if (hdev->minfo.minfo_mirror.real_dev_status[0]
//			== HSDRVL_MIRROR_LUSTATE_SYNC) {
//			i = 0;
//		} else {
//			i = 1;
//		}
//		bitmap_lba = hdevR[i]->minfo.minfo_lu.mrmng_lba +
//			HSDRVL_MRMNG_BITMAP_OFFSET;
//
//		spin_unlock_irqrestore(hdev->hdev_lock, spinlock_flag);
//		bitmap_buf_size = sizeof(struct hsdrvl_mrmng_bitmap_area);
//		bitmap_buf = (char *)vmalloc(bitmap_buf_size);
//		if (bitmap_buf == NULL) {
//			spin_lock_irqsave(&(hdev->hdev_lock), spinlock_flag);
//			karg->rc = RC_ENOMEM;
//		} else {
//			memset(bitmap_buf, 0, bitmap_buf_size);
//
//			rc_io = hsd_ioctl_mirror_bitmap_io(hdevR[i], bitmap_lba,
//				bitmap_buf, DMA_FROM_DEVICE);
//			spin_lock_irqsave(&(hdev->hdev_lock), spinlock_flag);
//			if (rc_io != 0) {
//				if (rc_io == -ENOMEM) {
//					/* メモリ不足が発生 */
//					karg->rc = RC_ENOMEM;
//				} else {
//					/* I/Oエラーが発生 */
//					karg->rc = RC_EIO;
//				}
//			} else {
//				/* 差分ビットマップ領域の読み込み成功 */
//				memcpy(&hdev->minfo.minfo_mirror.
//					bitmap_info->master_cache,
//					bitmap_buf, bitmap_buf_size);
//				hdev->minfo.minfo_mirror.
//					bitmap_info->pre_use_bit_count = 
//				hsd_get_pre_use_bit_count(hdev,
//					&(hdev->minfo.minfo_mirror.
//					bitmap_info->master_cache));
//				karg->rc = RC_SUCCESS;
//
//				/* ミラー用擬似デバイスの状態を更新 */
//				hdev->minfo.minfo_mirror.activity 
//					= HSDRVL_MIRROR_ACT_ONLINE;
//			}
//		}
//	}

	
out2:
	/* オンライン化に失敗した場合 */
//	if (hrdev->rinfo.activity == HVR_RPL_ACT_OFFLINE) {
//		spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
//
//		/* レプリケーション用擬似デバイスに属するvolにリリースを発行する。 */
//		rc = hvr_release_repli(hrdev);
//		if (rc != 0) {
//			trc_data5.hrdev = hrdev;
//			trc_data5.line_num = __LINE__;
//			trc_data5.rc = RC_EIO;
//			trc_data5.io_rc = rc;
//			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_IOERR,
//				&trc_data5, sizeof(trc_data5));
//
//		}
//		spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
//	}
/*P1020924 delete*/
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		karg->rc = retcode;
		trc_data1.rc = retcode;				/*P1010563*/
		trc_data1.line_num = line_num;			/*P1010563*/
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR, /*P1010563*/
			&trc_data1, sizeof(trc_data1));			/*P1010563*/
	} else {
/*P1020801 begin*/
		/* グローバル面をローカル面にコピーする */
		memcpy(local_rdev_entry, 
			global_rdev_entry, 
			sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
		/* オンライン処理中フラグをOFF */
		local_rdev_entry->online_inprogress = HVR_ONLINE_INPROGRESS_OFF;
/*P1021543 begin*/
		/* dirty_sync完了後に新規Write受付停止を解除する */
		local_rdev_entry->online_write_rx_stop = 0;
/*P1021543 end*/
		/* localを更新しているのでupdateする */
		dsm_rdev->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
		if (rc != 0) {
			karg->rc = RC_DSM_ERR;
			trc_data1.rc = RC_DSM_ERR;			/*P1010563*/
			trc_data1.line_num = __LINE__;			/*P1010563*/
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ERROR, /*P1010563*/
				&trc_data1, sizeof(trc_data1));		/*P1010563*/
		}
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);		/*P1020794*/
	}
/*P1020794 delete*/
	if (save_rplmng != NULL) {			/*P1020785*/
		kfree(save_rplmng);			/*P1020785*/
	}						/*P1020785*/
/*P1021150 beign*/
	/* 確保済みの領域を解放する */
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
		if (iobuf[i] != NULL) {
			kfree(iobuf[i]);
		}
		if (dirty_record_iobuf[i] != NULL) {
			kfree(dirty_record_iobuf[i]);
		}
	}
/*P1021203 delete*/
/*P1021150 end*/
//	/* HABのオンライン処理を再開する。 */
//	hsd_hab_online_restart(hdev);
	
out:
//	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
//		kfree(iobuf[i]);
//	}

//	if (bitmap_buf != NULL) {
//		vfree(bitmap_buf);
//	}

	return (0);
}

/*P1010118 begin*/
/*# ****************************************************************************
hrdevに指定されたレプリケーション用擬似デバイスをオフラインにする。
本関数はhvr_ioctl_repli_online()から呼び出される。

返り値
 RC_SUCCESS:	正常終了
 RC_BUSY:	異常終了：hvrRがオープン中
 RC_EIO:	異常終了：I/Oエラー
 RC_ENOMEM:	異常終了：メモリ不足
 RC_ENOENT:	異常終了：リモート側に指定したhvrRが存在しない
 RC_ERROR:	異常終了：リモート側のhvrRオフライン化に失敗した

ロック
 必須条件:      無し
 確保解放:      hrdev_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 実行結果はkarg->rcに格納される

*******************************************************************************/
int hvr_repli_offline_main(
	struct hvr_rpl_device *hvrR_ptr,	/* i  : offlineにするhvrRのhvdev構造体 */
	struct hvr_repli_online_arg *karg)	/* i  : ioctlの引数(カーネル空間) */
{
	int 			rc;		/*! 返り値 */
	int			i;		/*! ループカウンタ */
	int			retcode;	/*! 本関数のリターンコード */
	int			line_num;	/*! エラー発生行 */
	struct hvr_base		*base;

	struct hvr_dsm_rdev		*dsm_rdev;
	struct hvr_dsm_rdev_entry	*global_rdev_entry;
	struct hvr_dsm_rdev_entry	*local_rdev_entry;
	int				dsm_host_id;
//	unsigned long			irq;			/*P1020786*/
	
	struct hvr_t_repli_offline_main_err trc_data1;
	
/*P1020806 begin */
	/* 11/10IR限定処理
	 * offline時のcloseが可能だった場合、dirtyをクリアする。
	 *
	 * クリア対象のVOLと独自トレースを定義する。
	 */
	struct hvr_vol_device	*vdev_pri;	/* pri側のVOLデバイス */
	struct hvr_vol_device	*vdev_sec;	/* sec側のVOLデバイス */
//	struct hvr_t_repli_offline_main_vdev_err trc_data2;	/* エラー時の独自トレース */
//	struct hvr_t_repli_offline_main_vdev_succ trc_data3;	/* 成功時の独自トレース */

	/* NULL判定するので初期化する */
	vdev_pri = NULL;
	vdev_sec = NULL;
/*P1020806 end */

	rc = 0;
	retcode = RC_SUCCESS;
	line_num = 0;
	
	
	/* rpl_dev_lock(write) */
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hvrR_ptr->id];
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		retcode = RC_DSM_ERR;			/*P1020936*/
		goto err;
	}
	dsm_host_id = hvr_get_dsm_host_by_hostname(base->self_host.hostname, hvrR_ptr->id);
	if (dsm_host_id == -1) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		retcode = RC_DSM_ERR;			/*P1020936*/
		goto err;
	}
	global_rdev_entry = &dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL];
	local_rdev_entry = &dsm_rdev->rdev[HVR_DSM_MEM_LOCAL];

	/* 擬似デバイスのactivityがofflineなら正常終了する */
	if (global_rdev_entry->rdev_each_host[dsm_host_id].activity == HVR_RPL_ACT_OFFLINE) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		retcode = RC_SUCCESS;
		return (0);
	}
	
	/* openされているかチェック */
	rc = hvr_check_dsm_open_count(hvrR_ptr);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		retcode = RC_BUSY;
		line_num = __LINE__;
		goto err;
	}
	
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(local_rdev_entry, 
		global_rdev_entry, 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
	
	/* 擬似デバイスをオフライン化 */
	/* クラスタ内のすべてのホストをoffline状態にする */
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		local_rdev_entry->rdev_each_host[i].activity = HVR_RPL_ACT_OFFLINE;
	}

	/* updateする */
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		retcode = RC_DSM_ERR;			/*P1020936*/
		line_num = __LINE__;			/*P1020936*/
		goto err;				/*P1020936*/
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

#if 0	
	/* ph0: 擬似デバイスが2EBS構成の場合、sec側にoffline要求 */
	if (global_rdev_entry->rpl_count == 2) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);	
	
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
		
		/* hrdev_lock確保 */
		spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), irq);
		
		/* offlineにする擬似デバイスのidを引数に格納する */
		offline_arg.rpl_device_id = hvrR_ptr->id;
		
		/* hrdev_lock解放 */
		spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
		
		/* リモート側にoffline化処理を送信 */
		ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_CLUSTER, 
				HVR_PKT_STYPE_OFFLINE,
				HVR_PKT_SSTYPE_NONE,
				HVR_PKT_TYPE_REQ);
		ope_mng = hvr_tcp_create_sendmng(conn,
				ope_type,
				&offline_arg,
				sizeof(struct hvr_repli_remote_online_arg),
				hvr_tcp_send_operation_wait_callback);
		rc_is_err = hvr_tcp_send_operation_wait(ope_mng);
		
		switch (rc_is_err) {
		case 0:
			if (ope_mng->result == 0) {
				retcode = RC_SUCCESS;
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
			retcode  = RC_ENOENT;
			line_num = __LINE__;
			break;
		default:
			retcode = RC_ERROR;
			line_num = __LINE__;
			break;
		}
		

		if (retcode != RC_SUCCESS) {
			goto err;
		}
	} else {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
	}
#endif

	/* rpl_dev_lockのリーダーを戻す */
	hvr_dsm_set_cluster_leader(&base->dsm_table->dsm_rdev[hvrR_ptr->id].rpl_dev_lock);

/*P1020808 delete */
	
	karg->rc = RC_SUCCESS;
	return (RC_SUCCESS);
err:
	trc_data1.hrdev = hvrR_ptr;
	trc_data1.line_num = line_num;
	trc_data1.rc = retcode;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_OFFLINE_MAIN_ERR,
		&trc_data1, sizeof(trc_data1));
	karg->rc = retcode;
	return (retcode);
}
/*P1010118 end*/

/*# ****************************************************************************
HVR_REPLI_ONLINEコマンドの処理入口。ユーザから渡された構造体(arg)を読み取り、
typeを判別後、onlineまたはoffline処理を行う

返り値
 0:     	正常終了
 -EFAULT: 	ユーザバッファにアクセスできない

ロック
 必須条件:      無し
 確保解放:      reg_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 hvr_drvctl_ioctl関数から呼び出されるレプリケーション用ioctlコマンド。
 ioctlの実行結果は、arg->rcにより判定すること

*******************************************************************************/
int hvr_ioctl_repli_online(
	void __user *arg) 			/* i  : ioctlの引数(ユーザ空間) */
{
	int				rc;	/* 返り値 */
        struct hvr_rpl_device	*hrdev;		/* online化する疑似デバイス */
        struct hvr_repli_online_arg	inarg;	/* 引数コピー用 */
	unsigned long			irq;	/* スピンロック用フラグ */
	struct hvr_base			*base;
	struct hvr_connection		*conn;
	struct hvr_host			*host;
/*P1010118 begin*/
	struct hvr_t_ioctl_repli_cpy_err	trc_data1; /* メモリ確保エラー用トレース */
	struct hvr_t_ioctl_repli_type_err	trc_data2; /* タイプ不正用トレース */
	struct hvr_t_ioctl_repli_no_host_err	trc_data3; /* ホスト探索エラー用トレース */
	struct hvr_t_ioctl_repli_cluster_stat_err	trc_data4;	/* クラスタ状態エラー用トレース */
	struct hvr_t_ioctl_repli_no_conn_err		trc_data5;
	struct hvr_t_ioctl_repli_conn_stat_err		trc_data6;
	struct hvr_t_ioctl_repli_nordev_err		trc_data7;
	struct hvr_t_ioctl_repli_online_main_err	trc_data8;
	struct hvr_t_ioctl_repli_online_enter		trc_data9;
	struct hvr_t_ioctl_repli_online_ret		trc_data10;
	struct hvr_t_ioctl_repli_offline_main_err	trc_data11;
	struct hvr_t_ioctl_repli_reonline_main_err	trc_data12;	/*P1021203*/
	
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_dsm_rdev	*dsm_rdev;		/*P1010564*/
	int			i;
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;
	unsigned int 			is_primary_vol_attached;    /*P1020862*/
	int				remote_split_flag;	    /*P1021203*/
	int				self_split_flag;	    /*P1021203*/
	enum hvr_cluster_stat	clst_stat;	/* クラスタステータスのローカル変数 */	/*P1021411*/

	memset((void *)&trc_data1, 0, sizeof(trc_data1));	/*P1021524*/
	memset((void *)&trc_data2, 0, sizeof(trc_data2));	/*P1021524*/
	memset((void *)&trc_data3, 0, sizeof(trc_data3));	/*P1021524*/
	memset((void *)&trc_data4, 0, sizeof(trc_data4));	/*P1021524*/
	memset((void *)&trc_data5, 0, sizeof(trc_data5));	/*P1021524*/
	memset((void *)&trc_data6, 0, sizeof(trc_data6));	/*P1021524*/
	memset((void *)&trc_data7, 0, sizeof(trc_data7));	/*P1021524*/
	memset((void *)&trc_data8, 0, sizeof(trc_data8));	/*P1021524*/
	memset((void *)&trc_data9, 0, sizeof(trc_data9));	/*P1021524*/
	memset((void *)&trc_data10, 0, sizeof(trc_data10));	/*P1021524*/
	memset((void *)&trc_data11, 0, sizeof(trc_data11));	/*P1021524*/
	memset((void *)&trc_data12, 0, sizeof(trc_data12));	/*P1021524*/

	remote_split_flag = 0;	/*P1021203*/
	self_split_flag = 0;	/*P1021203*/
	
	/* トレース保存 */
	trc_data9.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_ENTER,
		&trc_data9, sizeof(trc_data9));
/*P1010118 end*/

	/* ユーザ空間内の引数をカーネル空間にコピーする */
	rc = copy_from_user(&inarg, arg, sizeof(inarg)); 
	if (rc != 0) {
		/* トレース保存 */
/*P1010118 begin*/
		trc_data1.line_num = __LINE__;
		trc_data1.rc = -EFAULT;
		trc_data1.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CPY_ERR,
			&trc_data1, sizeof(trc_data1));
/*P1010118 end*/

		return (-EFAULT);
	}

	/* 引数チェック */
	switch (inarg.type) {
	case TYPE_ONLINE:
	case TYPE_ONLINE_FORCE:
	case TYPE_RE_ONLINE:					/*P1021203*/					
	case TYPE_OFFLINE:					    /*P1010118*/
		break;
	default:
		inarg.rc = RC_INVALID_TYPE;
/*P1010118 begin*/
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = RC_INVALID_TYPE;
		trc_data2.type = inarg.type;
		trc_data2.vol_num = 0;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_TYPE_ERR,
			&trc_data2, sizeof(trc_data2));
/*P1010118 end*/
		/* リターン情報の設定 */
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}

	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
/*P1010118 begin*/
	if ((inarg.type == TYPE_ONLINE) ||
	    (inarg.type == TYPE_ONLINE_FORCE)) {
		/* 指定されたホストが定義されているか */
		host = hvr_get_host_by_hostname(inarg.host_name);
		
		if (host == NULL) {
		/* 指定されたホストの定義がない */
			inarg.rc = RC_ENOENT_HOST;		/*P1010600*/
			spin_unlock_irqrestore(&base->base_lock, irq);
			
			trc_data3.line_num = __LINE__;
			trc_data3.rc = RC_ENOENT_HOST;		/*P1010600*/
			strncpy(trc_data3.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NO_HOST_ERR,
				&trc_data3, sizeof(trc_data3));
			
			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
	}
/*P1010118 end*/
	spin_unlock_irqrestore(&base->base_lock, irq);
	
	/* cluster_lock(read) */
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
/*P1021411 begin */
	/* 現在のクラスタ状態をローカル変数へ取得 */
	clst_stat = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
	/* onlineオペレーションからの実行の場合、*/		/*P1021539*/
	/* クラスタの状態がReady,Ready(S),Ready(E)か */		/*P1021539*/
	if ((clst_stat != HVR_CLST_STAT_READY &&
	     clst_stat != HVR_CLST_STAT_READY_E &&		/*P1021539*/
	     clst_stat != HVR_CLST_STAT_READY_S &&
	     inarg.type == TYPE_ONLINE) ||
	    (clst_stat != HVR_CLST_STAT_READY && 
	     clst_stat != HVR_CLST_STAT_READY_E &&
	     clst_stat != HVR_CLST_STAT_READY_S &&
	     inarg.type == TYPE_ONLINE_FORCE) ||			/*P1021203*/
	    (clst_stat != HVR_CLST_STAT_READY &&					/*P1021203*/
	     inarg.type == TYPE_RE_ONLINE)
	){				/*P1021203*/
		/* 状態不正 */
		inarg.rc = RC_CLST_STATUS;			/*P1020970*/
		trc_data4.clst_stat = clst_stat;	/*P1010118*/
/*P1021411 end */
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
/*P1010118 begin*/
		trc_data4.line_num = __LINE__;
		trc_data4.rc = RC_CLST_STATUS;		/*P1020970*/
		strncpy(trc_data4.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CLUSTER_STAT_ERR,
			&trc_data4, sizeof(trc_data4));
/*P1010118 end*/

		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

/*P1021203 begin*/
	/* 再オンラインの場合はここでvolのチェックは行わない。
	 * TYPE_RE_ONLINE時はホスト単位で実施されるため、この時点ではrepli_nameが
	 * 指定されていない。hvr_repli_online_execで擬似デバイス単位で改めて実施する
	 * のでこのタイミングではスキップする。
	 */
	if(inarg.type != TYPE_RE_ONLINE) {
		/* hvrRのデバイスファイル名に対するhvr_rpl_device構造体を検索し取得する */
		spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
		hrdev = hvr_get_rdev_by_rpl_devname(inarg.repli_name);
		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
		if (hrdev == NULL) {
			/* hvr_rpl_device構造体が見つからない */
			/* リターン情報の設定 */
			inarg.rc = RC_ENOENT_RPL;			/*P1010629*/
	/*P1010118 begin*/
			trc_data7.line_num = __LINE__;
			trc_data7.rc = inarg.rc;			/*P1010629*/
			strncpy(trc_data7.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
			strncpy(trc_data7.hrdev_repli_name, inarg.repli_name, HVR_MAX_REPLI_DEVICENAME);
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NORDEV_ERR,
				&trc_data7, sizeof(trc_data7));
	/*P1010118 end*/

			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
	/*P1020862 begin*/
		/* on-primaryにするホストに
		* ボリュームが接続されているか確認する
		*/
		is_primary_vol_attached = 0;
		dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
		rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
		if (rc != 0) {
			inarg.rc = RC_DSM_ERR;				/*P1020936*/
			trc_data3.line_num = __LINE__;
			trc_data3.rc = RC_DSM_ERR;			/*P1020936*/
			strncpy(trc_data3.host_name, 
				inarg.host_name, HVR_MAX_HOSTNAME);
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_REPLI_NO_HOST_ERR,
				&trc_data3, sizeof(trc_data3));
			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
		for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
			rc = strncmp(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[i].host_name,
				inarg.host_name, HVR_MAX_HOSTNAME);
			if (rc == 0) {
				/* on-primaryにするホストにボリュームが接続されている */
				is_primary_vol_attached = 1;
				break;
			}
		}
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
	/*P1020862 end*/
	}
/*P1021203 end*/

	spin_lock_irqsave(&base->base_lock, irq);
/*P1010118 begin*/
	if ((inarg.type == TYPE_ONLINE) ||
	    (inarg.type == TYPE_ONLINE_FORCE)) {	/*P1021203*/
		/* クラスタの状態がready(s)またはReady(E)の場合は、*//*P1021539*/
		/* connectionの接続状態のチェックをスキップする。 */	/*P1021411*/
		if (clst_stat != HVR_CLST_STAT_READY_S &&	/*P1021539*/
		    clst_stat != HVR_CLST_STAT_READY_E) {	/*P1021411*//*P1021539*/
			/* 指定されたホストのconnectionの接続状態がreadyか */
			conn = hvr_get_connection_by_hostname(inarg.host_name);
			
			if (conn == NULL) {
				/* 構成不正 */
				inarg.rc = RC_CONN_NOT_READY;		/*P1020970*/
				spin_unlock_irqrestore(&base->base_lock, irq);
				
				trc_data5.line_num = __LINE__;
				trc_data5.rc = RC_CONN_NOT_READY;	/*P1020970*/
				strncpy(trc_data5.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NO_CONN_ERR,
					&trc_data5, sizeof(trc_data5));
				
				rc = copy_to_user(arg, &inarg, sizeof(inarg));
				if (rc != 0) {
					return (-EFAULT);
				} else {
					return (0);
				}
			}
			
			if (conn->stat != HVR_CON_STAT_READY) {
				/* 状態不正 */
				inarg.rc = RC_CONN_NOT_READY;		/*P1020970*/
				spin_unlock_irqrestore(&base->base_lock, irq);
				
				trc_data6.line_num = __LINE__;
				trc_data6.rc = RC_CONN_NOT_READY;	/*P1020970*/
				strncpy(trc_data6.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
				trc_data6.conn_stat = conn->stat;
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CONN_STAT_ERR,
					&trc_data6, sizeof(trc_data6));
				
				rc = copy_to_user(arg, &inarg, sizeof(inarg));
				if (rc != 0) {
					return (-EFAULT);
				} else {
					return (0);
				}
			}
		}								/*P1021411*/
		
/*P1010564 begin*/
/*P1020862 delete*/
		/* 一致するホスト名が見つからなった場合はホスト名不正 */
		/* Ready(S)の場合、自ホスト以外はここでエラーになる。 */
	    	/* Ready(E)の場合、自ホスト以外かチェックし、*/ /*P1021539*/
	    	/* 自ホストでない場合はエラーにする */		/*P1021539*/
		if (is_primary_vol_attached == 0 ||		/*P1021539*/
		    (clst_stat == HVR_CLST_STAT_READY_E &&	/*P1021539*/
		     strncmp(inarg.host_name, 			/*P1021539*/
			base->self_host.hostname, 		/*P1021539*/
			HVR_MAX_HOSTNAME + 1) != 0)) {		/*P1020862*//*P1021539*/
			/* 状態不正 */
/*P1021539 begin*/
			if (clst_stat == HVR_CLST_STAT_READY_E) {
				inarg.rc = ONLINE_ENOTHOST_READY_E;
			} else if (clst_stat == HVR_CLST_STAT_READY_S) {
				inarg.rc = ONLINE_ENOTHOST_READY_S;
			} else {
				inarg.rc = RC_ENOENT_HOST;		/*P1010600*/
			}
/*P1021539 end*/
			spin_unlock_irqrestore(&base->base_lock, irq);
			
			trc_data3.line_num = __LINE__;
			trc_data3.rc = RC_ENOENT_HOST;		/*P1010600*/
			strncpy(trc_data3.host_name, 
				inarg.host_name, HVR_MAX_HOSTNAME);
			
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_REPLI_NO_HOST_ERR,
				&trc_data3, sizeof(trc_data3));
			
			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
/*P1010564 end*/
		/* primaryに指定されたホストへ処理要求する */
		if (strncmp(inarg.host_name, 
			    base->self_host.hostname,
			    HVR_MAX_HOSTNAME) != 0) {
			for (i = 0; i < HVR_MAX_CONNECTION; i++) {
				conn = base->self_host.connections[i];
				if ((conn != NULL) &&
				    (strncmp(conn->r_host->hostname, 
						inarg.host_name,
						HVR_MAX_HOSTNAME) == 0)) {
					break;
				}
			}
			
			spin_unlock_irqrestore(&base->base_lock, irq);
			ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL, 
						      HVR_PKT_STYPE_ONLINE,
						      HVR_PKT_SSTYPE_NONE,
						      HVR_PKT_TYPE_REQ);
			ope_mng = hvr_tcp_create_sendmng(conn,
							   ope_type,
							   &inarg,
							   sizeof(struct hvr_repli_online_arg),
							   hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
			if (IS_ERR(ope_mng)) {
				inarg.rc  = RC_ENOMEM;
				rc = copy_to_user(arg, &inarg, sizeof(inarg));
				if (rc != 0) {
					return (-EFAULT);
				} else {
					return (0);
				}
			}
/*P1020892 end*/
			rc = hvr_tcp_send_operation_wait(ope_mng);

			switch (rc) {
			case 0:
				inarg.rc = ope_mng->result;	/*P1020936*/
				break;
			case -ENOMEM:
				inarg.rc  = RC_ENOMEM;
				break;
			default:
				inarg.rc  = RC_ERROR;
				break;
			}
			hvr_tcp_destroy_sendmng(ope_mng);

			if (inarg.rc != RC_SUCCESS) {
				trc_data8.line_num = __LINE__;
				trc_data8.rc = 0;
				trc_data8.main_rc = inarg.rc;
				trc_data8.arg_type = inarg.type;
				strncpy(trc_data8.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
				strncpy(trc_data8.hrdev_repli_name, inarg.repli_name, HVR_MAX_REPLI_DEVICENAME);
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_MAIN_ERR,
					&trc_data8, sizeof(trc_data8));

				rc = copy_to_user(arg, &inarg, sizeof(inarg));
				if (rc != 0) {
					return (-EFAULT);
				} else {
					return (0);
				}
			}
			/*P1021292 delete */
			/* rpl_dev_lockのリーダーをprimaryに変更する */
			rc = hvr_dsm_set_rpl_dev_lock_host(&base->dsm_table->dsm_rdev[hrdev->id]);
			if (rc != 0) {
				inarg.rc = RC_DSM_ERR;
			}
			goto online_end;
		} 
	}
/*P1010118 end*/
	
	spin_unlock_irqrestore(&base->base_lock, irq);

	/* リファレンスカウンタのインクリメント */
//	hvr_hrdev_ref(hrdev);
//	spin_unlock(&hsd_base.base_lock);

	rc = 0;
	switch (inarg.type) {
	case TYPE_ONLINE:
	case TYPE_ONLINE_FORCE:
		rc = hvr_repli_online_main(hrdev, &inarg);
		
		if (rc != 0 || inarg.rc != RC_SUCCESS) {	/*P1010547*/
/*P1010118 begin*/
			trc_data8.line_num = __LINE__;
			trc_data8.rc = rc;			/*P1010547*/
			trc_data8.main_rc = inarg.rc;		/*P1010547*/
			trc_data8.arg_type = inarg.type;
			strncpy(trc_data8.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
			strncpy(trc_data8.hrdev_repli_name, inarg.repli_name, HVR_MAX_REPLI_DEVICENAME);
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_MAIN_ERR,
				&trc_data8, sizeof(trc_data8));
/*P1010118 end*/

			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
/*P1010547 begin*/
		} else if (inarg.rc != RC_SUCCESS) {
			trc_data8.line_num = __LINE__;
			trc_data8.rc = 0;
			trc_data8.main_rc = inarg.rc;
			trc_data8.arg_type = inarg.type;
			strncpy(trc_data8.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
			strncpy(trc_data8.hrdev_repli_name, inarg.repli_name, HVR_MAX_REPLI_DEVICENAME);
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_MAIN_ERR,
				&trc_data8, sizeof(trc_data8));

			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
/*P1010547 end*/
		}
		
		break;
/*P1010118 begin */
/*P1021203 begin*/
	case TYPE_RE_ONLINE:
		rc = hvr_repli_reonline_main(&inarg);
		
		if (rc != 0 || inarg.rc != RC_SUCCESS ) {
			trc_data12.line_num = __LINE__;
			trc_data12.rc = 0;
			trc_data12.main_rc = rc;
			trc_data12.arg_type = inarg.type;
			strncpy(trc_data12.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
			strncpy(trc_data12.hrdev_repli_name, inarg.repli_name, HVR_MAX_REPLI_DEVICENAME);
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_REONLINE_MAIN_ERR,
				&trc_data12, sizeof(trc_data12));

			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
		break;
/*P1021203 end*/
	case TYPE_OFFLINE:
		rc = hvr_repli_offline_main(hrdev, &inarg);
		
		if (rc != 0) {
			trc_data11.line_num = __LINE__;
			trc_data11.rc = 0;
			trc_data11.main_rc = rc;
			trc_data11.arg_type = inarg.type;
			strncpy(trc_data11.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
			strncpy(trc_data11.hrdev_repli_name, inarg.repli_name, HVR_MAX_REPLI_DEVICENAME);
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_OFFLINE_MAIN_ERR,
				&trc_data11, sizeof(trc_data11));

			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
		break;
/*P1010118 end */
	default:
		break;
	}

	/* リファレンスカウンタのデクリメント */
//	hvr_hrdev_unref(hrdev);

/*P1021219 begin*/
	/* TYPE_RE_ONLINEの場合は、以降の処理をスキップする。
	 * 再オンライン時は、hvr_repli_reonline_main関数で
	 * すべての対象デバイスのrpl_dev_lockリーダーを一括変更済みのため。
	 * （補足：dsm_rdev未設定により、後続の擬似デバイス切り離しチェックも実行不可）
	 */
	if (inarg.type == TYPE_RE_ONLINE) {
		goto online_end;
	}
/*P1021219 end*/

/*P1020974 begin*/
	/* 擬似デバイスを切り離している場合は相手ホストへのリーダー変更要求はしない */
	spin_lock_irqsave(&dsm_rdev->rpl_dev_lock.dsm_lock, irq);
	if (dsm_rdev->rpl_dev_lock.rpl_split == 1) {
		spin_unlock_irqrestore(&dsm_rdev->rpl_dev_lock.dsm_lock, irq);
		goto online_end;
	}
	spin_unlock_irqrestore(&dsm_rdev->rpl_dev_lock.dsm_lock, irq);
/*P1020974 end*/

/*P1021411 begin */
	/* Ready(S),Ready(E)の場合は相手側ホストへのリーダー変更はスキップする。 *//*P1021539*/
	if (clst_stat == HVR_CLST_STAT_READY_S ||		/*P1021539*/
	    clst_stat == HVR_CLST_STAT_READY_E) {		/*P1021539*/
		goto online_end;
	}
/*P1021411 end */
	/* 相手ホストでのrpl_dev_lockのリーダーを変更する */
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		conn = base->self_host.connections[i];
		if ((conn != NULL) &&
		    (strncmp(conn->r_host->hostname, 
				base->self_host.hostname,
				HVR_MAX_HOSTNAME) != 0)) {
			break;
		}
	}
/*P1020758 delete*/
	if (inarg.type == TYPE_ONLINE ||
	    inarg.type == TYPE_ONLINE_FORCE) {
		inarg.type = TYPE_ONLINE_LOCK_CHG;
	}
	if (inarg.type == TYPE_OFFLINE) {
		inarg.type = TYPE_OFFLINE_LOCK_CHG;
	}
	
	ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL, 
				      HVR_PKT_STYPE_ONLINE,
				      HVR_PKT_SSTYPE_NONE,
				      HVR_PKT_TYPE_REQ);
	ope_mng = hvr_tcp_create_sendmng(conn,
					   ope_type,
					   &inarg,
					   sizeof(struct hvr_repli_online_arg),
					   hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
	if (IS_ERR(ope_mng)) {
		inarg.rc  = RC_ENOMEM;
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
/*P1020892 end*/
	rc = hvr_tcp_send_operation_wait(ope_mng);

	switch (rc) {
	case 0:
		inarg.rc = ope_mng->result;	/*P1020936*/
		break;
	case -ENOMEM:
		inarg.rc  = RC_ENOMEM;
		break;
	default:
		inarg.rc  = RC_ERROR;
		break;
	}
	hvr_tcp_destroy_sendmng(ope_mng);

	if (inarg.rc != RC_SUCCESS) {
		trc_data8.line_num = __LINE__;
		trc_data8.rc = 0;
		trc_data8.main_rc = inarg.rc;
		trc_data8.arg_type = inarg.type;
		strncpy(trc_data8.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
		strncpy(trc_data8.hrdev_repli_name, inarg.repli_name, HVR_MAX_REPLI_DEVICENAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_MAIN_ERR,
			&trc_data8, sizeof(trc_data8));

/*P1020785 begin*/
		/* 相手側ホストが接続しているか確認する */
		spin_lock_irqsave(&base->base_lock, irq);
		conn = hvr_get_connection_to_remote_2host();
		rc = hvr_host_check_disconnect(conn);
		spin_unlock_irqrestore(&base->base_lock, irq);
		if (rc != 0) {
			/* 相手側ホストが接続していない場合、
			 * コマンド実行前の状態には回復させず、
			 * コマンド側でエラーメッセージの出力のみ行う */
			if (inarg.type == TYPE_ONLINE_LOCK_CHG) {
				inarg.rc  = RC_ONLINE_HOST_DISCONNECT;
			}
			if (inarg.type == TYPE_OFFLINE_LOCK_CHG) {
				inarg.rc  = RC_OFFLINE_HOST_DISCONNECT;
			}
		}
/*P1020785 end*/
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}

online_end:
	/* リターン情報の設定 */
	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
/*P1010118 begin*/
		/* トレース保存 */
		trc_data1.line_num = __LINE__;
		trc_data1.rc = -EFAULT;
		trc_data1.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CPY_ERR,
			&trc_data1, sizeof(trc_data1));
/*P1010118 end*/


		return (-EFAULT);
	}

/*P1010118 begin*/
	/* トレース保存 */
	trc_data10.line_num = __LINE__;
	trc_data10.rc = inarg.rc;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ONLINE_RET,
		&trc_data10, sizeof(trc_data10));
/*P1010118 end*/
	
	return (0);
}

/*# ****************************************************************************
レプリケーション用ioctl関数のadd処理

返り値
 RC_SUCCESS		正常終了
 RC_AR_REPLI		異常終了：sdRが他のミラーで使用されている
 RC_AR_DISABLE		異常終了：追加するsdRが有効化されていない
 RC_ERROR		異常終了：real_dev_status,lu_device不正
 RC_AR_SIZE		異常終了：追加するsdRとsdM組込済のsdRの実容量が不一致
 RC_ACCCTL_BUSY		異常終了：sdMまたは追加するsdRが制御グループに属している
 RC_PERF_BUSY_OF_LU	異常終了：sdRに対してhvrperfコマンド実行中	  P14SLL90
 RC_PERF_BUSY_OF_REPLI	異常終了：sdMに対してhvrperfコマンド実行中	  P14SLL90
 RC_PERF_BUSY_PAIR_LU_OF_REPLI						  P14SLL90
 			異常終了：sdMに組込済のsdRに対してhvrperfコマンド P14SLL90
 				  実行中				  P14SLL90
 RC_AR_LUNUM		異常終了：2つのLUで構成済み
 RC_AR_EUPDATE		異常終了：ミラー管理領域更新失敗
 RC_ENOMEM		異常終了：メモリ不足
 RC_BUSY		異常終了：sdRがオープン中
 RC_MNG_TYPE		異常終了：管理領域の種類が異なる		P1BSLT74 P1BSLT88
 RC_MNG_OFFSET		異常終了：管理領域の開始位置が異なる		P1BSLT74 *P1020878*
 RC_MNGAREA_UPDATE_PENDING						P1BSLT74
 			異常終了：delete/change -nが実行済み		P1BSLT74
 
ロック
 必須条件:	無し
 確保解放:	sdMのhdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_repli_add_main(
	struct hvr_repli_add_arg *arg_ptr, 	/* i : ioctl引数領域の先頭アドレス */
	struct hvr_rpl_device	*hvrR_ptr,	/*! hvrRのアドレス */
	struct hvr_vol_device	*hvdev_ptr,	/*! hvdevのアドレス */
	char *iobuf_ptr)			/* i : I/Oバッファアドレス */
{
	struct hvr_vol_device		*hvdev_pair_ptr;	/*! sdM組込済sdRのhvrrvl_device */
	struct hvr_rplmng		*mrmng_ptr;		/*! ミラー管理領域更新用バッファA面のアドレス */
	struct hvr_rplmng		*mrmngB_ptr;		/*! ミラー管理領域更新用バッファB面のアドレス */
	unsigned long			spinlock_flag;		/*! スピンロック用フラグ */
	int				rc;			/*! 呼出先関数のリターンコード */
	int				retcode;		/*! 本関数のリターンコード */
	int				repli_id;		/*! ミラーID */
	unsigned int			io_size;		/*! I/O長 */
	struct timespec64		now_tv;			/*! レプリケーション管理領域更新時刻 */
	int				line_num;		/*! エラー発生行 */
	int				seqno_1,seqno_2;	/*! 管理領域をA/B両面更新するため両方を保持する */
	int				pre_seqno;		/*! add失敗時にseqnoを回復するためのエントリ */
	struct hvr_t_repli_mng_ioctl_err_add	trc_data;	/*! トレースデータバッファ */

	struct hvr_base			*base;
	int				i;
	int				irq;			/*P1020785*/

	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_rplmng	*save_rplmg;			/*P1020785*/
	struct hvr_save_block	save_block;			/*P1020785*/
	struct hvr_connection	*conn;				/*P1020785*/
	int			dsm_host_id;
	unsigned long long	rplmng_lba;
	unsigned long long	rplmng_lba_pair;


	retcode = 0;						/*P1010379*/

	base = hvr_get_hvr_base();
	/* cluster_lock(read) */
	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		goto err_unlocked;
	}

	/* rpl_dev_lock(write) */
	dsm_rdev = &base->dsm_table->dsm_rdev[hvrR_ptr->id];
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		goto err_unlocked;
	}

	/* 指定したホストが定義されていない場合はエラーとする */
	/* 指定したボリューム(EBS)のエイリアスが定義されていない場合はエラーとする */
	/* クラスタの状態(cluster_status)がReady以外であればエラーとする */
	/* 指定したホストへの通信状態(connection)がReady以外であればエラーとする */
	/* ホストへの通信結果が正常じゃない場合はエラーとする */
	/* 指定したレプリケーション用擬似デバイスが存在しない場合はエラーとする */
	/* 指定したレプリケーション用擬似デバイスがofflineの場合はエラーとする */
	/* ボリューム(EBS)を共有したホストの数が2以外の場合はエラーとする */
	/* ボリューム(EBS)を共有する他ホストへの通信状態(connection)がReady以外であればエラーとする */
	/* ボリューム(EBS)を共有する他ホストへの通信結果が正常じゃない場合はエラーとする */

	/* 指定したボリューム(EBS)の管理領域上のreal_dev_statusがfree以外の場合はエラーとする */

	/* delete/change -n実行済みかチェックする */
	/* 2024.11版ではdelete/changeはない。 */

	/* hrdev_lock確保 */
	spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), spinlock_flag);

	/* 指定したボリューム(EBS)がすでに他の擬似デバイスの属していたらエラー */
	if (hvdev_ptr->hrdev != NULL) {
		retcode  = RC_AR_REPLI;
		line_num = __LINE__;
		goto err;
	}

	/* 追加するボリューム(EBS)が有効化されていなければエラー */
	if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
		vdev_dsm[hvdev_ptr->dev_id].real_dev_status ==
			ST_DISABLE) {
		retcode  = RC_AR_DISABLE;
		line_num = __LINE__;
		goto err;
	}

	/* レプリケーション疑似デバイスへの割当済ボリューム(EBS)が */
	/* 上限（２つ）ならエラー */
	/* repli_idを決定する前にボリューム(EBS)数を確認する。*/
	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count > HVR_RPL_MAX_DEV) {
		retcode  = RC_AR_VOLNUM;
		line_num = __LINE__;
		goto err;
	}

/*P1020712 begin*/
	/* レプリケーション用擬似デバイスが閉塞していたらエラー */
	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade == 1) {
		retcode  = RC_BLOCKADE_RPL;
		line_num = __LINE__;
		goto err;
	}
/*P1020712 end*/

	/* ボリューム(EBS)のrepli_idを決定する */
	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].real_dev_status[0] == HVR_RPL_VOLSTATE_NONE) {
		repli_id = 0;
	} else if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].real_dev_status[1] == HVR_RPL_VOLSTATE_NONE) {
		repli_id = 1;
	} else {
		retcode  = RC_ERROR;
		line_num = __LINE__;
		goto err;
	}
	if (hvrR_ptr->hvdevs[1 - repli_id] == NULL) {		/*P1010676*/
		retcode  = RC_ERROR;
		line_num = __LINE__;

		goto err;
	}

	hvdev_pair_ptr = hvrR_ptr->hvdevs[1 - repli_id];	/*P1010676*/

/*P1020878 begin*/
	/* 追加するボリューム(EBS)とレプリケーション疑似デバイスに組込済の */
	/* ボリューム(EBS)の管理領域の開始位置が不一致であればエラー */
	if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_ptr->dev_id].rplmng_lba !=
	    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_pair_ptr->dev_id].rplmng_lba) {
	    	retcode = RC_MNG_OFFSET;
	    	line_num = __LINE__;
	    	goto err;
	}
/*P1020878 end*/

	/* 追加するボリューム(EBS)とレプリケーション疑似デバイスに組込済の */
	/* ボリューム(EBS)の実容量が不一致であればエラー */
	if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_ptr->dev_id].vdev_real_sectors !=
	    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_pair_ptr->dev_id].vdev_real_sectors) {
		retcode = RC_AR_SIZE;
		line_num = __LINE__;
		goto err;
	}
	
	/* 追加するボリューム(EBS)が制御グループに属していればエラー */
	/* ボリューム(EBS)は制御できないため、制御グループチェックは行わない */

	/* レプリケーション疑似デバイスが制御グループに属していればエラー */
	/* 2024.11版では、制御グループチェックは行わない */

	/* 追加するボリューム(EBS)に対して、hvrperfコマンド実行中であれば、エラー */
	/* 2024.11版では、hvrperfコマンドはサポートしない */

	/* sdMに対して、hvrperfコマンド実行中であれば、エラー */
	/* 2024.11版では、hvrperfコマンドはサポートしない */

	/* sdM組込済のsdRに対して、hvrperfコマンド実行中であれば、エラー */
	/* 2024.11版では、hvrperfコマンドはサポートしない */

	/* 管理領域の種類が異なれば、エラー */
	/* HVRDではrootfsは対象外のため、チェックを行わない。 */

	/* デバイスタイプが一致しているか */
	if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_ptr->dev_id].device_type !=
	    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_pair_ptr->dev_id].device_type) {
		retcode = RC_VOL_TYPE;
		line_num = __LINE__;
		goto err;
	}
	
	/* パーティションの場合 */
	if (hvdev_ptr->device_type == HVR_DEVICE_TYPE_PARTITION) {
		/* パーティション番号が一致しているか */
		if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_ptr->dev_id].partition !=
		    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_pair_ptr->dev_id].partition) {
			retcode = RC_PART_NUM;
			line_num = __LINE__;
			goto err;
		}

		if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_ptr->dev_id].part_sec_start !=
		    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_pair_ptr->dev_id].part_sec_start) {
			retcode  = RC_PART_SIZE;
			line_num = __LINE__;
			goto err;
		}
		
		if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_ptr->dev_id].part_sec_size !=
		    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_pair_ptr->dev_id].part_sec_size) {
			retcode  = RC_PART_SIZE;
			line_num = __LINE__;
			goto err;
		}
	}
	
	rplmng_lba = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_ptr->dev_id].rplmng_lba;
	rplmng_lba_pair = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_pair_ptr->dev_id].rplmng_lba;
	
	/* 追加するEBSのreal_dev_statusがfreeか */
	if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_ptr->dev_id].real_dev_status !=
		ST_FREE) {
		retcode  = RC_AR_NOTFREE;
		line_num = __LINE__;
		goto err;
	}
	
/*P1020785 begin*/
	save_rplmg = hvr_alloc_save_rplmng();
	if (save_rplmg == NULL) {
		retcode = RC_ENOMEM;
		line_num = __LINE__;
		goto err;
	}
	memset(save_rplmg, 0, sizeof(struct hvr_rplmng) * HVR_RPL_MAX_DEV);

	hvr_save_rplmng_from_hrdev(save_rplmg, hvrR_ptr);
	hvr_save_dsm_block(HVR_DSM_AREA_TYPE_RDEV, hvrR_ptr->id, &save_block);
/*P1020785 end*/
	
	/* 下記条件成立時に実行する処理があったが、*/
	/* HVRDでは関連しないので削除する */
	/* HVR_FC_HBA_SUPPORT_LEVEL < HVR_FIVE_RX_SUPPORT */

	/* 追加するボリューム(EBS)の構造体内変数の更新 */
	hvdev_ptr->hrdev = hvrR_ptr;
//	hvdev_ptr->rplmng->state_blk.ioperm = HVR_RPL_IOPERM_NG;
	hvdev_ptr->rpl_id = repli_id;

	/* 自己整合性回復機能用のI/Oバッファが確保されている場合には
	 * minfo_lu.current_dirty_iobufを設定する。*/		/*P1020824*/
	/* 2024.11版では、本処理はない */

	/* レプリケーション疑似デバイスの構造体内変数の更新 */
	/* ph0では状態を無条件にSYNCにしているが、ph1時には修正要 */
//	hvrR_ptr->rinfo.rpl_count ++;
//	hvrR_ptr->rinfo.rpl_status = HVR_RPL_STATE_SYNC;
	hvrR_ptr->hvdevs[repli_id] = hvdev_ptr;		/*P1010676*/
//	hvrR_ptr->rinfo.real_dev_status[repli_id] =
//		HVR_RPL_VOLSTATE_SYNC;
//	hvrR_ptr->rinfo.nocopy_create_flag =
//		HVR_RPL_UNMATCH_ON;

	/* 自身のローカル面更新 */
/*P1020785 begin*/
	dsm_host_id = hvr_get_dsm_host_by_hostname(arg_ptr->host_name, hvrR_ptr->id);
	if (dsm_host_id == -1) {
		hvdev_ptr->hrdev = NULL;
		hvdev_ptr->rpl_id = 0;
		hvrR_ptr->hvdevs[repli_id] = NULL;
		
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		kfree(save_rplmg);
		goto err;
	}
/*P1020785 end*/
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
	
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_count ++;
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_status = HVR_RPL_STATE_STALE;
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[repli_id] = HVR_RPL_VOLSTATE_STALE;
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].all_data_unmatch_flag = HVR_RPL_UNMATCH_ON; /*P1021040*/
/*P1020785 delete*/
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rdev_each_host[dsm_host_id].activity = HVR_RPL_ACT_ONLINE_SECONDARY;
	
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (strncmp(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[i].host_name,	/*P1020800*/
			arg_ptr->host_name,
			HVR_MAX_HOSTNAME + 1) == 0) {
			strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[i].vol_id,
				dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_ptr->dev_id].serial_number,
				HVR_MAX_VOLUME_ID + 1);		/*P1010522*/
			strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[i].alias,
				arg_ptr->alias_name,
				HVR_MAX_ALIASNAME + 1);
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[i].partition =
				dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_ptr->dev_id].partition;
			break;
		}
	}
	/* 該当するhostがない場合は、空いているところに作成する */
	if (i == HVR_MAX_HOSTS) {
		for (i = 0; i < HVR_MAX_HOSTS; i++) {
			if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[i].host_name[0] == '\0') {	/*P1020800*/
				strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[i].host_name,
					arg_ptr->host_name,
					HVR_MAX_HOSTNAME + 1);
				strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[i].vol_id,
					dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_ptr->dev_id].serial_number,
					HVR_MAX_VOLUME_ID + 1);		/*P1010522*/
				strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[i].alias,
					arg_ptr->alias_name,
					HVR_MAX_ALIASNAME + 1);
				dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[i].partition =
					dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_ptr->dev_id].partition;
				break;
			}
		}
	}

	pre_seqno = hvdev_pair_ptr->rplmng->state_blk.seqno;	/*P1020734*/
	seqno_1 = pre_seqno + 1;				/*P1020734*/
	seqno_2 = seqno_1 + 1;					/*P1020734*/

	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno = seqno_2; /*P1020734*/
	
	spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), spinlock_flag);

	/* updateする */
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
/*P1020785 begin*/
		/* 追加するhvdev構造体の状態を更新前に戻す */
		spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), spinlock_flag);
		hvdev_ptr->hrdev = NULL;
		hvdev_ptr->rpl_id = 0;
		hvrR_ptr->hvdevs[repli_id] = NULL;
		spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), spinlock_flag);
		
		/* 相手側ホストが接続しているか確認する */
		spin_lock_irqsave(&base->base_lock, irq);
		conn = hvr_get_connection_to_remote_2host();
		rc = hvr_host_check_disconnect(conn);
		spin_unlock_irqrestore(&base->base_lock, irq);
		if (rc != 0) {
			/* 相手側ホストが接続していない場合、
			 * 共有メモリを更新前に戻す
			 */
			hvr_recover_dsm_rollback_to_local(&save_block);
			retcode  = RC_HOST_DISCONNECT;
			line_num = __LINE__;
		} else {
/*P1020785 end*/
			retcode  = RC_DSM_ERR;
			line_num = __LINE__;
		}
		kfree(save_rplmg);					/*P1020785*/
		goto err1;
	}

	spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), spinlock_flag);
	/* レプリケーション管理領域更新用バッファの初期化 */
	mrmng_ptr = (struct hvr_rplmng *)iobuf_ptr;
	memset((void *)mrmng_ptr, 0, sizeof(struct hvr_rplmng));

	/* hvr_rplmng_header構造体の初期化 */
	hvr_repli_init_rplmng_header(&(mrmng_ptr->header_blk));

	/* hvr_rplmng_config構造体の初期化 */
	strncpy(mrmng_ptr->config_blk.rpl_name,
		hvrR_ptr->devname,
		sizeof(mrmng_ptr->config_blk.rpl_name));

	/*  管理領域種別を格納 */
	if (hvdev_pair_ptr->device_type == HVR_DEVICE_TYPE_VOLUME) {
/*P1010532 begin*/
		mrmng_ptr->config_blk.device_or_partition = 
			HVR_MNG_KIND_DEVICE;
	} else {
		mrmng_ptr->config_blk.device_or_partition = 
			HVR_MNG_KIND_PARTITION;
	}
/*P1010532 end*/

	/* ホスト名とボリューム名を格納する */
	strncpy(mrmng_ptr->config_blk.host_vol_name[repli_id].host_name,
		arg_ptr->host_name,
		sizeof(mrmng_ptr->config_blk.host_vol_name[repli_id].host_name));
	strncpy(mrmng_ptr->config_blk.host_vol_name[repli_id].vol_id,
		dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_ptr->dev_id].serial_number,
		sizeof(mrmng_ptr->config_blk.host_vol_name[repli_id].vol_id));
	mrmng_ptr->config_blk.host_vol_name[repli_id].partition =
		dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev_ptr->dev_id].partition;
		

	strncpy(mrmng_ptr->config_blk.host_vol_name[1 - repli_id].host_name,
		hvdev_pair_ptr->rplmng->config_blk.host_vol_name[1 - repli_id].host_name,
		sizeof(mrmng_ptr->config_blk.host_vol_name[1 - repli_id].host_name));
	strncpy(mrmng_ptr->config_blk.host_vol_name[1 - repli_id].vol_id,
		hvdev_pair_ptr->rplmng->config_blk.host_vol_name[1 - repli_id].vol_id,
		sizeof(mrmng_ptr->config_blk.host_vol_name[1 - repli_id].vol_id));
	mrmng_ptr->config_blk.host_vol_name[1 - repli_id].partition =
		hvdev_pair_ptr->rplmng->config_blk.host_vol_name[1 - repli_id].partition;

	memcpy(&(mrmng_ptr->config_blk.control_opt),
		&(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].control_opt),	/*P1020734*/
		sizeof(struct hvr_rpl_control_opt));
	
	/* hvr_rplmng_state構造体の初期化 */
	mrmng_ptr->state_blk.rpl_status = HVR_RPL_STATE_STALE;
	mrmng_ptr->state_blk.all_data_unmatch_flag = HVR_RPL_UNMATCH_ON; /*P1021040*/
	mrmng_ptr->state_blk.real_dev_status[repli_id] =
		HVR_RPL_VOLSTATE_STALE;
	mrmng_ptr->state_blk.real_dev_status[1 - repli_id] =
		HVR_RPL_VOLSTATE_SYNC;
//	mrmng_ptr->state_blk.ioperm = HVR_RPL_IOPERM_NG;
	mrmng_ptr->state_blk.nocopy_create_flag =
		hvdev_pair_ptr->rplmng->state_blk.nocopy_create_flag;
//	mrmng_ptr->state_blk.all_data_unmatch_flag =
//		hvdev_pair_ptr->rplmng->state_blk.all_data_unmatch_flag;
	ktime_get_real_ts64(&now_tv);
	memcpy((void *)&(mrmng_ptr->state_blk.update_time), 
		(void *)&now_tv, sizeof(struct timespec64));

/*P1020734 delete*/

	io_size = (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);

	/* hrdev_lock解放 */
	spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), spinlock_flag);

	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);		/*P1020734*/
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);		/*P1020734*/

	/* hvr_rplmng構造体をA面からB面へコピーする */
	mrmngB_ptr = mrmng_ptr;
	mrmngB_ptr++;
	memcpy((void *)mrmngB_ptr, (void *)mrmng_ptr,
		sizeof(struct hvr_rplmng));
	
	if ((seqno_1 % 2) == 0) {
		mrmng_ptr->state_blk.seqno = seqno_1;
		mrmngB_ptr->state_blk.seqno = seqno_2;
	} else {
		mrmng_ptr->state_blk.seqno = seqno_2;
		mrmngB_ptr->state_blk.seqno = seqno_1;
	}

	/* レプリケーションを構成していたEBSのミラー管理領域を更新する */
	/* はじめは追加する側の管理領域を更新する */
	mrmng_ptr->state_blk.rpl_id = repli_id;
	mrmngB_ptr->state_blk.rpl_id = repli_id;

	/* 管理領域更新(追加側のボリューム) */
	rc = hvr_ioctl_rpl_mng_io(hvdev_ptr,
		rplmng_lba + HVR_RPLMNG_TBL_OFFSET, (char *)mrmng_ptr, io_size,
		DMA_TO_DEVICE, HVR_TCP_REQ_ADD);

	if (rc != RC_SUCCESS) {
		/* ミラーの情報を元に戻す */
		/* sdRのminfo_lu構造体内変数の更新 */
		
		/* hrdev_lock確保 */
		spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), spinlock_flag);
//		hvdev_ptr->hrdev = hvrR_ptr;
		hvdev_ptr->hrdev = NULL;		/*P1020785*/
		hvdev_ptr->rpl_id = 0;

		/* sdMのminfo_repli構造体内変数の更新 */
//		hvrR_ptr->rinfo.rpl_count--;
//		hvrR_ptr->rinfo.rpl_status = HVR_RPL_STATE_SYNC;
		hvrR_ptr->hvdevs[repli_id] = NULL;		/*P1010676*/
//		hvrR_ptr->rinfo.real_dev_status[repli_id] =
//			HVR_RPL_VOLSTATE_NONE;
//		hvrR_ptr->rinfo.nocopy_create_flag =		/*P1010676*/
//			HVR_RPL_UNMATCH_OFF;			/*P1010676*/
//		hvrR_ptr->rinfo.seqno = pre_seqno;		/*P1020734*/

		spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), spinlock_flag);

/*P1020924 delete*/
		/* rpl_dev_lock(write) */
		rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
		if (rc != 0) {
			retcode  = RC_DSM_ERR;
			line_num = __LINE__;
			goto err_unlocked;
		}
		
/*P1020801 begin*/
		/* グローバル面をローカル面にコピーする */
		memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
			&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
			sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
		
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_count --;
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_status = HVR_RPL_STATE_SYNC;
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[repli_id] = HVR_RPL_VOLSTATE_NONE;
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno = pre_seqno; /*P1020734*/
		
		/* updateする */
		dsm_rdev->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);	/*P1010618*/
			kfree(save_rplmg);				/*P1020785*/
			retcode  = RC_DSM_ERR;
			line_num = __LINE__;
			goto err_unlocked;				/*P1010618*/
		}
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

		kfree(save_rplmg);					/*P1020785*/
		retcode  = RC_AR_EUPDATE;
		line_num = __LINE__;
		goto err_unlocked;
	}

	/* hrdev_lock確保 */
	spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), spinlock_flag);

	/* ボリューム(EBS)の管理情報に書き込む内容をキャッシュに反映する。 */
	hvr_update_rplmng_cache(hvdev_ptr, mrmng_ptr);

	/* hrdev_lock解放 */
	spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), spinlock_flag);

	/* 追加される側の管理領域を更新する */
	mrmng_ptr->state_blk.rpl_id = 1 - repli_id;
	mrmngB_ptr->state_blk.rpl_id = 1 - repli_id;

	/* hrdev_lock確保 */
	spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), spinlock_flag);

	/* ボリューム(EBS)の管理情報に書き込む内容をキャッシュに反映する。 */
	hvr_update_rplmng_cache(hvdev_pair_ptr, mrmng_ptr);

	/* hrdev_lock解放 */
	spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), spinlock_flag);

	/* 擬似デバイスの属しているhndev構造体にレプリの情報を追加する */	/*P1021245*/
	hvr_set_hrdev_to_hndev(hvrR_ptr, hvdev_ptr->hndev);	/*P1021245*/

	/* 管理領域更新(レプリケーション済のボリューム) */
	rc = hvr_ioctl_rpl_mng_io(hvdev_pair_ptr,
		rplmng_lba_pair + HVR_RPLMNG_TBL_OFFSET, (char *)mrmng_ptr, io_size,
		DMA_TO_DEVICE, HVR_TCP_REQ_ADD);

	if (rc != RC_SUCCESS) {
/*P1020785 begin*/
		spin_lock_irqsave(&base->base_lock, irq);
		conn = hvr_get_connection_to_remote_2host();
		rc = hvr_host_check_disconnect(conn);
		spin_unlock_irqrestore(&base->base_lock, irq);
		if (rc != 0) {
			memcpy((void *)mrmng_ptr, (void *)&save_rplmg[repli_id],
				sizeof(struct hvr_rplmng));
			mrmngB_ptr = mrmng_ptr;
			mrmngB_ptr++;
			memcpy((void *)mrmngB_ptr, (void *)mrmng_ptr,
				sizeof(struct hvr_rplmng));
			
			if ((seqno_1 % 2) == 0) {
				mrmng_ptr->state_blk.seqno = seqno_1;
				mrmngB_ptr->state_blk.seqno = seqno_2;
			} else {
				mrmng_ptr->state_blk.seqno = seqno_2;
				mrmngB_ptr->state_blk.seqno = seqno_1;
			}
			rc = hvr_recover_vol_rplmng(hvdev_ptr, mrmng_ptr);
			if (rc != RC_SUCCESS){
				/* 追加側のボリュームの管理領域戻し失敗 */
				/* 追加側のボリュームの管理領域なので、
				 * 回復できなくても処理は継続する
				 */
				trc_data.line_num = __LINE__;
				trc_data.rc    = RC_AR_EUPDATE;
				trc_data.hrdev = hvrR_ptr;
				trc_data.hvdev = hvdev_ptr;
				
				hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_REPLI_MNG_IOCTL_ERR_ADD,
						&trc_data, sizeof(trc_data));
			}
			/* 共有メモリの情報を回復する */
			/* 0:HVR_DSM_MEM_GLOBAL
			 * 1:HVR_DSM_MEM_ROLLBACK
			 * 2:HVR_DSM_MEM_LOCAL
			 */
			for (i = 0; i < HVR_DSM_MEM_NUM; i++) {
				dsm_rdev->rdev[i].rpl_count --;
				dsm_rdev->rdev[i].rpl_status = HVR_RPL_STATE_SYNC;
				dsm_rdev->rdev[i].real_dev_status[repli_id] = HVR_RPL_VOLSTATE_NONE;
				dsm_rdev->rdev[i].rplmng_seqno = pre_seqno;
			}
			
			kfree(save_rplmg);
			retcode  = RC_HOST_DISCONNECT;
			line_num = __LINE__;
			goto err_unlocked;
		} else {
/*P1020785 end*/
			/* 既にsdMに組み込まれているsdR側で障害が発生した場合は */
			/* 両系障害が発生したのと同じである。 */
			/* この場合は、RC_AR_EUPDATEを返すしかできない */
			kfree(save_rplmg);				/*P1020785*/
			retcode = RC_AR_EUPDATE;
			line_num = __LINE__;
			goto err_unlocked;
		}							/*P1020785*/

	}

/*P1020726 begin*/
	/* vdevのdirty領域,差分bitmap,予備領域をクリアする *//*P1020808*/
	rc = hvr_clear_rplmng_area(
		hvdev_ptr,				/*P1020808*/
		HVR_CLEAR_DIRTY | 			/*P1020808*/
		HVR_CLEAR_BITMAP | 			/*P1020808*/
		HVR_CLEAR_PAD, 				/*P1020808*/
		rplmng_lba);				/*P1020808*/
	if (rc != 0) {
/*P1020785 begin*/
		spin_lock_irqsave(&base->base_lock, irq);
		conn = hvr_get_connection_to_remote_2host();
		rc = hvr_host_check_disconnect(conn);
		spin_unlock_irqrestore(&base->base_lock, irq);
		if (rc != 0) {
			memcpy((void *)mrmng_ptr, (void *)&save_rplmg[1 - repli_id],
				sizeof(struct hvr_rplmng));
			mrmngB_ptr = mrmng_ptr;
			mrmngB_ptr++;
			memcpy((void *)mrmngB_ptr, (void *)mrmng_ptr,
				sizeof(struct hvr_rplmng));
			
			if ((seqno_1 % 2) == 0) {
				mrmng_ptr->state_blk.seqno = seqno_1;
				mrmngB_ptr->state_blk.seqno = seqno_2;
			} else {
				mrmng_ptr->state_blk.seqno = seqno_2;
				mrmngB_ptr->state_blk.seqno = seqno_1;
			}
			rc = hvr_recover_vol_rplmng(hvdev_pair_ptr, mrmng_ptr);
			if (rc != RC_SUCCESS){
				/* レプリケーション済ボリュームの管理領域戻し失敗 */
				trc_data.line_num = __LINE__;
				trc_data.rc    = RC_AR_EUPDATE;
				trc_data.hrdev = hvrR_ptr;
				trc_data.hvdev = hvdev_ptr;
				
				hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_REPLI_MNG_IOCTL_ERR_ADD,
						&trc_data, sizeof(trc_data));
			}

			memcpy((void *)mrmng_ptr, (void *)&save_rplmg[repli_id],
				sizeof(struct hvr_rplmng));
			mrmngB_ptr = mrmng_ptr;
			mrmngB_ptr++;
			memcpy((void *)mrmngB_ptr, (void *)mrmng_ptr,
				sizeof(struct hvr_rplmng));
			
			if ((seqno_1 % 2) == 0) {
				mrmng_ptr->state_blk.seqno = seqno_1;
				mrmngB_ptr->state_blk.seqno = seqno_2;
			} else {
				mrmng_ptr->state_blk.seqno = seqno_2;
				mrmngB_ptr->state_blk.seqno = seqno_1;
			}
			rc = hvr_recover_vol_rplmng(hvdev_ptr, mrmng_ptr);
			if (rc != RC_SUCCESS){
				/* 追加側のボリュームの管理領域戻し失敗 */
				trc_data.line_num = __LINE__;
				trc_data.rc    = RC_AR_EUPDATE;
				trc_data.hrdev = hvrR_ptr;
				trc_data.hvdev = hvdev_ptr;
				
				hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_REPLI_MNG_IOCTL_ERR_ADD,
						&trc_data, sizeof(trc_data));
			}

			/* 共有メモリの情報を回復する */
/* P1020924 begin*/
			rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
			if (rc != 0) {
				kfree(save_rplmg);
				retcode  = RC_DSM_ERR;
				line_num = __LINE__;
				goto err_unlocked;
			}
			
/*P1020801 begin*/
			/* グローバル面をローカル面にコピーする */
			memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
				&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
				sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
			
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_count --;
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_status = HVR_RPL_STATE_SYNC;
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[repli_id] = HVR_RPL_VOLSTATE_NONE;
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno = pre_seqno;
			
			/* updateする */
			dsm_rdev->seqno++;
			rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
			if (rc != 0) {
				hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
				kfree(save_rplmg);
				retcode  = RC_DSM_ERR;
				line_num = __LINE__;
				goto err_unlocked;
			}
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
/* P1020924 end*/
			kfree(save_rplmg);
			retcode  = RC_HOST_DISCONNECT;
			line_num = __LINE__;
			goto err_unlocked;
		} else {
/*P1020785 end*/
			kfree(save_rplmg);				/*P1020785*/
			retcode = RC_AR_EUPDATE;
			line_num = __LINE__;
			goto err_unlocked;
		}							/*P1020785*/

	}
/*P1020726 end*/

	if (retcode != 0) {
/*P0000008 end */
		kfree(save_rplmg);					/*P1020785*/
		goto err_unlocked;
	}

	kfree(save_rplmg);						/*P1020785*/
	return (RC_SUCCESS);

err:
	/* hrdev_lock解放 */
	spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), spinlock_flag);
err1:
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

err_unlocked:
	arg_ptr->rc = retcode;

	trc_data.line_num = line_num;
	trc_data.rc       = arg_ptr->rc;
	trc_data.hrdev      = hvrR_ptr;
	trc_data.hvdev      = hvdev_ptr;

	hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_MNG_IOCTL_ERR_ADD,
		&trc_data, sizeof(trc_data));
	return (retcode);
}

/*P1010118 begin*/
/*# ****************************************************************************
レプリケーション用ioctl関数のremove処理

返り値
 RC_SUCCESS		正常終了
 RC_AR_REPLI		異常終了：VOLが他のミラーで使用されている
 RC_AR_LUNUM		異常終了：2つのVOLで構成済み
 RC_AR_STALE		異常終了：stale状態のVOLを残そうとしている
 RC_AR_EUPDATE		異常終了：残すVOLのレプリ管理領域更新失敗
 RC_AR_RMDEV_EUPDATE	異常終了：除去するVOLのレプリ管理領域更新失敗
 RC_ENOMEM		異常終了：メモリ不足
 RC_BUSY		異常終了：hvrRがオープン中
 RC_EIO			異常終了：I/Oエラー
 RC_ENOENT:		異常終了：リモート側に指定したhvrRが存在しない
 
ロック
 必須条件:	無し
 確保解放:	hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_repli_remove_main(
	struct hvr_repli_add_arg *arg_ptr, 	/* i : ioctl引数領域の先頭アドレス */
	struct hvr_rpl_device	*hvrR_ptr,	/* i : hvrRのアドレス */
	struct hvr_vol_device	*remove_hvdev_ptr,
						/* i : removeするVOLのhvdevのアドレス */
	char *iobuf_ptr)			/* i : I/Oバッファアドレス */
{
	struct hvr_vol_device	*remain_hvdev_ptr;
						/*! hvrRに残るVOLのhvdev */
	struct hvr_rplmng	*mrmng_ptr;	/*! ミラー管理領域更新用バッファA面のアドレス */
	struct hvr_rplmng	*mrmngB_ptr;	/*! ミラー管理領域更新用バッファB面のアドレス */
	struct hvr_base		*base;
	unsigned long		irq;		/*! スピンロック用フラグ */
	unsigned long long	io_lba;		/*! I/O領域の先頭LBA */
	unsigned int		io_size;	/*! I/O長 */
	int			rc;		/*! 呼出先関数のリターンコード */
	int			retcode;	/*! 本関数のリターンコード */
	int			line_num;	/*! エラー発生行 */
	int			seqno_1;	/*! 管理領域をA/B両面更新するため両方を保持する */
	int			seqno_2;	/*! 管理領域をA/B両面更新するため両方を保持する */
	int			pre_seqno;	/*! remove失敗時にseqnoを回復するためのエントリ */
	int			remove_rpl_id;	/*! 除去する側のrpl_id           */
	int			remain_rpl_id;	/*! 擬似デバイスに残る側のrpl_id */
	int			i;		/*! ループカウンタ               */
	struct timespec64	now_tv;		/*! レプリケーション管理領域更新時刻 */

	struct hvr_dsm_rdev	*dsm_rdev;
	int			dsm_host_id;
	unsigned long long	rplmng_lba_remain;	/* hvrRに残るボリュームの	P1010680
							 * 管理領域のLBA		P1010680*/
	unsigned long long	rplmng_lba_remove;	/* hvrRから削除するボリュームの	P1010680
							 * 管理領域のLBA		P1010680*/
	struct hvr_dsm_cluster	*dsm_cluster;
/*P1010610 begin*/
	int			sv_rm_vol_index;
	int			sv_rm_rpl_index;
	int			sv_rpl_count;
	int			sv_rpl_status;
	int			sv_real_dev_status;
	int			sv_activity;
	int			sv_remove_rpl_id;
	int			sv_nocopy_create_flag;
	char			sv_vol_id[HVR_MAX_VOLUME_ID + 1];
	char			sv_alias[HVR_MAX_ALIASNAME + 1];
	char			sv_host_name[HVR_MAX_HOSTNAME + 1];
	struct hvr_rpl_device	*sv_remove_hrdev;
	struct hvr_vol_device	*sv_remove_hvdev;
/*P1010610 end*/

/*P1020785 begin*/
	struct hvr_rplmng	*save_rplmg;
	struct hvr_save_block	save_block;
	struct hvr_connection	*conn;
/*P1020785 end*/


	struct hvr_t_repli_remove_main_err	trc_data;

	retcode = 0;						/*P1010379*/
/*P1010610 begin*/
	/* エラー時の状態回復用変数の初期化 */
	sv_rm_vol_index = 0;
	sv_rm_rpl_index = 0;
	sv_rpl_count = 0;
	sv_rpl_status = 0;
	sv_real_dev_status = 0;
	sv_activity = 0;
	sv_remove_rpl_id = 0;
	sv_nocopy_create_flag = 0;
	sv_remove_hrdev = NULL;
	sv_remove_hvdev = NULL;
	memset(&sv_vol_id, 0, HVR_MAX_VOLUME_ID + 1);
	memset(&sv_alias, 0, HVR_MAX_ALIASNAME + 1);
	memset(&sv_host_name, 0, HVR_MAX_HOSTNAME + 1);
/*P1010610 end*/

	/* rpl_dev_lock用に準備 */
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hvrR_ptr->id];
	dsm_cluster = &base->dsm_table->dsm_cluster;

	/* rpl_dev_lock(write) */
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		goto err;
	}
	
	/* 指定されたEBSが接続しているホストの状態がon-sec以外はエラー */
	dsm_host_id = hvr_get_dsm_host_by_hostname(arg_ptr->host_name, hvrR_ptr->id);
	if (dsm_host_id == -1) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		goto err;
	}
	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity !=
		HVR_RPL_ACT_ONLINE_SECONDARY) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_AR_NOTSEC;
		line_num = __LINE__;
		goto err;
	}

	/* 指定した擬似デバイスのrpl_statusがsyncingならエラー */
	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status == HVR_RPL_STATE_SYNCING) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_AR_BUSY;
		line_num = __LINE__;
		goto err;
	}

	/* レプリケーション用擬似デバイスへの割当済ボリューム
	 * (EBS)が1つならエラー
	 */
	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count == 1) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_AR_VOLNUM;
		line_num = __LINE__;
		goto err;
	}

/*P1020711 begin*/
	/* レプリケーション用擬似デバイスが閉塞していたらエラー */
	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade == 1) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_BLOCKADE_RPL;
		line_num = __LINE__;
		goto err;
	}
/*P1020711 end*/

	/* hrdev_lock確保 */
	spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), irq);
/*P1021475 begin */
	/* レプリケーション用擬似デバイスに割当済みのボリューム(EBS)が2つとも存在するか確認する */
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
		if (hvrR_ptr->hvdevs[i] == NULL) {
			spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
			retcode  = RC_AR_READ_VOLNUM;
			line_num = __LINE__;
			goto err;
		}
	}
/*P1021475 end */
	/* 指定したボリューム(EBS)が指定した擬似デバイスに
	 * 属していなければエラー
	 */
	remove_rpl_id = -1;
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
		if (hvrR_ptr->hvdevs[i] == remove_hvdev_ptr) {	/*P1010676*/
			remove_rpl_id = i;
			break;
		}
	}
	if (remove_rpl_id == -1) {
		spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_AR_REPLI;
		line_num = __LINE__;
		goto err;
	}
	
	/* 擬似デバイスに残すボリューム(EBS)のrpl_idを求める */
	remain_rpl_id = 1 - remove_rpl_id;
	remain_hvdev_ptr = hvrR_ptr->hvdevs[remain_rpl_id];	/*P1010676*/

	/* 指定したボリューム(EBS)がローカル側であればエラー */
	if (hvrR_ptr->hvdevs[remove_rpl_id]->type == HVR_VOL_TYPE_LOCAL) {	/*P1010676*/
		spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_AR_NOTSEC;
		line_num = __LINE__;
		goto err;
	}

	/* hvrRがオープン中であればエラー */
	spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);	/*P1020840*/
	rc = hvr_check_dsm_open_count(hvrR_ptr);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_BUSY;
		line_num = __LINE__;
		goto err;
	}
	spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), irq);	/*P1020840*/
	/* hvrRに対してI/Oを保留する */
	/* 滞留中I/Oが0になるまで待つ */


	/* 2つのボリュームの状態を確認する */
	switch(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].real_dev_status[remove_rpl_id]){
	case HVR_RPL_VOLSTATE_SYNC:
		if(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].real_dev_status[remain_rpl_id] == HVR_RPL_VOLSTATE_SYNC){
			/*! 状態に矛盾がないことを確認するだけで何もしない。 */
		}else if(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].real_dev_status[remain_rpl_id] == HVR_RPL_VOLSTATE_STALE){
			spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
			retcode  =  RC_AR_STALE;
			line_num = __LINE__;
			goto err;
		}else{
			spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
			retcode  = RC_ERROR;
			line_num = __LINE__;
			goto err;
		}
		break;
	case HVR_RPL_VOLSTATE_STALE:
		if(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].real_dev_status[remain_rpl_id] != HVR_RPL_VOLSTATE_SYNC){
			spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
			retcode  = RC_ERROR;
			line_num = __LINE__;
			goto err;
		}
		break;
	case HVR_RPL_VOLSTATE_NONE:
	default:
		spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_ERROR;
		line_num = __LINE__;
		goto err;
		break;
	}

/*P1020785 begin*/
	save_rplmg = hvr_alloc_save_rplmng();
	if (save_rplmg == NULL) {
		retcode = RC_ENOMEM;
		line_num = __LINE__;
		goto err;
	}
	memset(save_rplmg, 0, sizeof(struct hvr_rplmng) * HVR_RPL_MAX_DEV);

	hvr_save_rplmng_from_hrdev(save_rplmg, hvrR_ptr);
	hvr_save_dsm_block(HVR_DSM_AREA_TYPE_RDEV, hvrR_ptr->id, &save_block);
/*P1020785 end*/

	/* 除去するボリューム(EBS)の構造体内変数の退避と更新 */
	sv_remove_hrdev = remove_hvdev_ptr->hrdev;		/*P1010610*/
	sv_remove_rpl_id = remove_hvdev_ptr->rpl_id;		/*P1010610*/
	remove_hvdev_ptr->hrdev = NULL;
	remove_hvdev_ptr->rpl_id = 0;

	/* レプリケーション用擬似デバイスの構造体内変数の退避と更新 */
//	hvrR_ptr->rinfo.rpl_count = hvrR_ptr->rinfo.rpl_count - 1;
//	hvrR_ptr->rinfo.rpl_status = HVR_RPL_STATE_SYNC;
	sv_remove_hvdev = 					/*P1010610*/
		hvrR_ptr->hvdevs[remove_rpl_id];		/*P1010610*//*P1010676*/
	sv_nocopy_create_flag = 				/*P1010610*/
		hvrR_ptr->rinfo.nocopy_create_flag;		/*P1010610*/
	
	hvrR_ptr->hvdevs[remove_rpl_id] = NULL;			/*P1010676*/
//	hvrR_ptr->rinfo.real_dev_status[remove_rpl_id] = HVR_RPL_VOLSTATE_NONE;
	hvrR_ptr->rinfo.nocopy_create_flag = HVR_RPL_UNMATCH_OFF;

	sv_rpl_count  = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count;	/*P1010610*/
	sv_rpl_status = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status;	/*P1010610*/
	sv_real_dev_status = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].real_dev_status[remove_rpl_id];	/*P1010610*/

/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
	
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_count = dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_count - 1;
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_status = HVR_RPL_STATE_SYNC;
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[remove_rpl_id] = HVR_RPL_VOLSTATE_NONE;
	
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (strncmp(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[i].host_name,	/*P1020800*/
			arg_ptr->host_name,
			HVR_MAX_HOSTNAME) == 0) {
/*P1010610 begin*/
			/* 除去失敗時に状態を回復するため、除去前の情報を退避する */
			sv_rm_vol_index = i;
			strncpy(sv_vol_id, 
				dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[i].vol_id,
				HVR_MAX_VOLUME_ID + 1);
			strncpy(sv_alias, 
				dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[i].alias,
				HVR_MAX_ALIASNAME + 1);
			strncpy(sv_host_name, 
				dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[i].host_name,
				HVR_MAX_HOSTNAME + 1);
/*P1010610 end*/
			memset(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[i].vol_id,
				0,
				HVR_MAX_VOLUME_ID + 1);		/*P1010522*/
			memset(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[i].alias,
				0,
				HVR_MAX_ALIASNAME + 1);
			memset(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[i].host_name, /*P1010519*/
				0,				/*P1010519*/
				HVR_MAX_HOSTNAME + 1);		/*P1010519*/
			break;
		}
	}
	
	/*P1010519 begin*/
	/* 除去するVOLが接続するホストの擬似デバイス情報をクリアする*/
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (strncmp(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[i].hostname,
			    arg_ptr->host_name, 
			    HVR_MAX_HOSTNAME) == 0) {
			
			sv_rm_rpl_index = i;		/*P1010610*/
			sv_activity = dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rdev_each_host[i].activity; /*P1010610*/
			
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rdev_each_host[i].activity =
				HVR_RPL_ACT_ONLINE_DISABLE;
			
			break;
		}
	}
	pre_seqno = remain_hvdev_ptr->rplmng->state_blk.seqno;	/*P1020734*/
	seqno_1 = pre_seqno + 1;				/*P1020734*/
	seqno_2 = seqno_1 + 1;					/*P1020734*/

	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno = seqno_2; /*P1020734*/

	/*P1010519 end*/
	spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
	/* updateする */
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
/*P1020907 begin*/
		/* 相手側ホストが接続しているか確認する */
		spin_lock_irqsave(&base->base_lock, irq);
		conn = hvr_get_connection_to_remote_2host();
		rc = hvr_host_check_disconnect(conn);
		spin_unlock_irqrestore(&base->base_lock, irq);
		if (rc != 0) {
			/* 相手側ホストが接続していない場合、
			 * 共有メモリを更新前に戻す
			 */
			hvr_recover_dsm_rollback_to_local(&save_block);
			retcode  = RC_HOST_DISCONNECT;
			line_num = __LINE__;
		} else {
			retcode  = RC_DSM_ERR;
			line_num = __LINE__;
		}
/*P1020907 end*/
		/* 共有メモリが更新できないため、hvdev、hrdevだけを回復する */
		goto err_recovery;	/*P1010610*/
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

	/* cluster_lock(read) */
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		goto err_recovery_dsm;	/*P1010610*/
	}

	rplmng_lba_remain = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
				vdev_dsm[remain_hvdev_ptr->dev_id].rplmng_lba;
	rplmng_lba_remove = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].		/*P1010680*/
				vdev_dsm[remove_hvdev_ptr->dev_id].rplmng_lba;	/*P1010680*/
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

	spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), irq);
	/* レプリケーション管理領域更新用バッファの初期化 */
	mrmng_ptr = (struct hvr_rplmng *)iobuf_ptr;
	memset((void *)mrmng_ptr, 0, sizeof(struct hvr_rplmng));

	/* hvr_rplmng_header構造体の初期化 */
	hvr_repli_init_rplmng_header(&(mrmng_ptr->header_blk));

	/* hvr_rplmng_config構造体の初期化 */
	/* 擬似デバイス名を格納する */
	strncpy(mrmng_ptr->config_blk.rpl_name,
		hvrR_ptr->devname,
		sizeof(mrmng_ptr->config_blk.rpl_name));

	/*  管理領域種別を格納 */
	if (remain_hvdev_ptr->device_type == HVR_DEVICE_TYPE_VOLUME) {
/*P1010532 begin*/
		mrmng_ptr->config_blk.device_or_partition = 
			HVR_MNG_KIND_DEVICE;
	} else {
		mrmng_ptr->config_blk.device_or_partition = 
			HVR_MNG_KIND_PARTITION;
	}
/*P1010532 end*/

	/* ホスト名とボリューム名を格納する */
	strncpy(mrmng_ptr->config_blk.host_vol_name[remain_rpl_id].host_name,
		remain_hvdev_ptr->rplmng->config_blk.host_vol_name[remain_rpl_id].host_name,
		sizeof(mrmng_ptr->config_blk.host_vol_name[remain_rpl_id].host_name));

	strncpy(mrmng_ptr->config_blk.host_vol_name[remain_rpl_id].vol_id,
		remain_hvdev_ptr->rplmng->config_blk.host_vol_name[remain_rpl_id].vol_id,
		sizeof(mrmng_ptr->config_blk.host_vol_name[remain_rpl_id].vol_id));

	mrmng_ptr->config_blk.host_vol_name[remain_rpl_id].partition =
		remain_hvdev_ptr->rplmng->config_blk.host_vol_name[remain_rpl_id].partition;
/*P1010676 begin*/
/*P1020734 begin*/
	/* rpl_dev_lock(read) */
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);	/*P1020920*/
	if (rc != 0) {
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		goto err_recovery_dsm;
	}
/*P1020734 end*/

	/* 動作制御オプションを格納する */
	memcpy((void *)&mrmng_ptr->config_blk.control_opt,
		(void *)&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].control_opt, /*P1020734*/
		sizeof(struct hvr_rpl_control_opt));
	hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);		/*P1020734*/
/*P1010676 end*/
	/* hvr_rplmng_state構造体の初期化 */
	mrmng_ptr->state_blk.rpl_status = HVR_RPL_STATE_SYNC;

	/*! 除去するVOLはNONE、残すVOLはSYNC */
	mrmng_ptr->state_blk.real_dev_status[remove_rpl_id] = HVR_RPL_VOLSTATE_NONE;
	mrmng_ptr->state_blk.real_dev_status[remain_rpl_id] = HVR_RPL_VOLSTATE_SYNC;
	mrmng_ptr->state_blk.nocopy_create_flag = remain_hvdev_ptr->rplmng->state_blk.nocopy_create_flag;
	mrmng_ptr->state_blk.all_data_unmatch_flag = HVR_RPL_UNMATCH_OFF;

	ktime_get_real_ts64(&now_tv);
	memcpy((void *)&(mrmng_ptr->state_blk.update_time), 
		(void *)&now_tv, sizeof(struct timespec64));

/*P1020734 delete*/

	io_lba = rplmng_lba_remain;
	io_size = (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);

	/* hrdev_lock解放 */
	spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);

	/* hvr_rplmng構造体をA面からB面へコピーする */
	mrmngB_ptr = mrmng_ptr;
	mrmngB_ptr++;
	memcpy((void *)mrmngB_ptr, (void *)mrmng_ptr,
		sizeof(struct hvr_rplmng));
	
	if ((seqno_1 % 2) == 0) {
		mrmng_ptr->state_blk.seqno = seqno_1;
		mrmngB_ptr->state_blk.seqno = seqno_2;
	} else {
		mrmng_ptr->state_blk.seqno = seqno_2;
		mrmngB_ptr->state_blk.seqno = seqno_1;
	}

	/* 残すVOLのレプリケーション管理領域更新 */
	rc = hvr_ioctl_rpl_mng_io(remain_hvdev_ptr,
		io_lba + HVR_RPLMNG_TBL_OFFSET, (char *)mrmng_ptr, io_size,
		DMA_TO_DEVICE, 0);

	/* hrdev_lock確保 */
//	spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), irq);
	/* hvrRにIOの発行を保留していた状態を解除する。 */

	/* hrdev_lock解放 */
//	spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);

	if (rc != RC_SUCCESS) {
		/* 残るVOLの管理領域更新失敗は2点障害といえる */
		retcode  = RC_AR_EUPDATE;
		line_num = __LINE__;
		/* 管理領域更新に失敗したため、
		 * 共有メモリ、hvdev、hrdevをremove前の
		 * 状態に回復する
		 */
		goto err_recovery_dsm;	/*P1010610*/
	}

	/* dirty_mng構造体を初期化する */			/*P1020786*//*P1020837*/
	spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), irq);	/*P1020786*//*P1020837*/
	hvr_init_dirty_area_and_mng(hvrR_ptr);			/*P1020786*//*P1020837*//*P1020824*/
	spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);	/*P1020786*//*P1020837*/

/*P1020726 begin*/
	/* 残すボリュームのdirty領域,
	 * 差分bitmap,予備領域をクリアする */		/*P1020808*/
	rc = hvr_clear_rplmng_area(			/*P1020808*/
		remain_hvdev_ptr,			/*P1020808*/
		HVR_CLEAR_DIRTY | 			/*P1020808*/
		HVR_CLEAR_BITMAP | 			/*P1020808*/
		HVR_CLEAR_PAD, 				/*P1020808*/
		io_lba);				/*P1020808*/
	if (rc != 0) {
/*P1020785 begin*/
		spin_lock_irqsave(&base->base_lock, irq);
		conn = hvr_get_connection_to_remote_2host();
		rc = hvr_host_check_disconnect(conn);
		spin_unlock_irqrestore(&base->base_lock, irq);
		if (rc != 0) {
			memcpy((void *)mrmng_ptr, (void *)&save_rplmg[remain_rpl_id],
				sizeof(struct hvr_rplmng));
			mrmngB_ptr = mrmng_ptr;
			mrmngB_ptr++;
			memcpy((void *)mrmngB_ptr, (void *)mrmng_ptr,
				sizeof(struct hvr_rplmng));
			
			if ((seqno_1 % 2) == 0) {
				mrmng_ptr->state_blk.seqno = seqno_1;
				mrmngB_ptr->state_blk.seqno = seqno_2;
			} else {
				mrmng_ptr->state_blk.seqno = seqno_2;
				mrmngB_ptr->state_blk.seqno = seqno_1;
			}
			rc = hvr_recover_vol_rplmng(remain_hvdev_ptr, mrmng_ptr);
			if (rc != RC_SUCCESS){
				/* 残すボリュームの管理領域戻し失敗 */
				trc_data.line_num = __LINE__;
				trc_data.rc    = RC_AR_EUPDATE;
				trc_data.hrdev = hvrR_ptr;
				trc_data.hvdev = remain_hvdev_ptr;
				
				hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_REPLI_REMOVE_MAIN_ERR,
						&trc_data, sizeof(trc_data));
			}
			retcode  = RC_HOST_DISCONNECT;
			line_num = __LINE__;
		} else {
/*P1020785 end*/
			retcode  = RC_AR_EUPDATE;
			line_num = __LINE__;
			/* 管理領域更新に失敗したため、
			 * 共有メモリ、hvdev、hrdevをremove前の
			 * 状態に回復する
			 */
		}
		goto err_recovery_dsm;
	}							/*P1020785*/
/*P1020726 end*/

	/* 残すVOLの管理情報に書き込む内容をキャッシュに反映する。 */
	spin_lock_irqsave(&(remain_hvdev_ptr->hvdev_lock), irq);
	hvr_update_rplmng_cache(remain_hvdev_ptr, mrmng_ptr);
	spin_unlock_irqrestore(&(remain_hvdev_ptr->hvdev_lock), irq);

	/* 除去するVOLの管理領域の初期化 */
	mrmng_ptr = (struct hvr_rplmng *)iobuf_ptr;
	memset((void *)mrmng_ptr, 0, sizeof(struct hvr_rplmng));

	/* hvr_rplmng_header構造体の初期化 */
	hvr_repli_init_rplmng_header(&(mrmng_ptr->header_blk));


/*P1010556 begin */
	/*  管理領域種別を格納 */
	if (remove_hvdev_ptr->device_type == HVR_DEVICE_TYPE_VOLUME) {
		mrmng_ptr->config_blk.device_or_partition = 
			HVR_MNG_KIND_DEVICE;
	} else {
		mrmng_ptr->config_blk.device_or_partition = 
			HVR_MNG_KIND_PARTITION;
	}

	ktime_get_real_ts64(&now_tv);
	memcpy((void *)&(mrmng_ptr->state_blk.update_time), 
		(void *)&now_tv, sizeof(struct timespec64));

	mrmng_ptr->state_blk.seqno = 0;
	mrmngB_ptr->state_blk.seqno = 1;
/*P1010556 end */

/*P1010680 delete*/
	/* hvrRから除去するVOLの管理領域のLBAを設定する */		/*P1010680*/
	io_lba = rplmng_lba_remove;					/*P1010680*/

	/* hvr_rplmng構造体をA面からB面へコピーする */
	mrmngB_ptr = mrmng_ptr;
	mrmngB_ptr++;
	memcpy((void *)mrmngB_ptr, (void *)mrmng_ptr,
		sizeof(struct hvr_rplmng));

	/* 除去するVOLの管理情報に書き込む内容をキャッシュに反映する。 */
	spin_lock_irqsave(&(remove_hvdev_ptr->hvdev_lock), irq);
	hvr_update_rplmng_cache(remove_hvdev_ptr, mrmng_ptr);
	spin_unlock_irqrestore(&(remove_hvdev_ptr->hvdev_lock), irq);

	/* 除去するVOLのレプリケーション管理領域更新 */
	rc = hvr_ioctl_rpl_mng_io(remove_hvdev_ptr,
			io_lba + HVR_RPLMNG_TBL_OFFSET, (char *)mrmng_ptr, io_size,
			DMA_TO_DEVICE, 0);
	if(rc != 0){
/*P1020785 begin*/
		spin_lock_irqsave(&base->base_lock, irq);
		conn = hvr_get_connection_to_remote_2host();
		rc = hvr_host_check_disconnect(conn);
		spin_unlock_irqrestore(&base->base_lock, irq);
		if (rc != 0) {
			memcpy((void *)mrmng_ptr, (void *)&save_rplmg[remain_rpl_id],
				sizeof(struct hvr_rplmng));
			mrmngB_ptr = mrmng_ptr;
			mrmngB_ptr++;
			memcpy((void *)mrmngB_ptr, (void *)mrmng_ptr,
				sizeof(struct hvr_rplmng));
			
			if ((seqno_1 % 2) == 0) {
				mrmng_ptr->state_blk.seqno = seqno_1;
				mrmngB_ptr->state_blk.seqno = seqno_2;
			} else {
				mrmng_ptr->state_blk.seqno = seqno_2;
				mrmngB_ptr->state_blk.seqno = seqno_1;
			}
			rc = hvr_recover_vol_rplmng(remain_hvdev_ptr, mrmng_ptr);
			if (rc != RC_SUCCESS){
				/* 残すボリュームの管理領域戻し失敗 */
				trc_data.line_num = __LINE__;
				trc_data.rc    = RC_AR_EUPDATE;
				trc_data.hrdev = hvrR_ptr;
				trc_data.hvdev = remain_hvdev_ptr;
				
				hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_REPLI_REMOVE_MAIN_ERR,
						&trc_data, sizeof(trc_data));
			}
			
			/* 共有メモリの情報を回復する */
/* P1020924 begin*/
			rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
			if (rc != 0) {
				/* 回復処理中にエラー発生した場合は処理を打ち切る */
				retcode  = RC_DSM_ERR;
				line_num = __LINE__;
				goto err;
			}
/*P1020801 begin*/
			/* グローバル面をローカル面にコピーする */
			memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
				&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
				sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
			/* 更新した共有メモリを退避した情報でremove前の状態に回復する */
			/* ホスト間で共有する擬似デバイスの情報を回復する */
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_count = sv_rpl_count;
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_status = sv_rpl_status;
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[remove_rpl_id] = sv_real_dev_status;
			
			/* ホスト間で共有する擬似デバイスのボリューム情報を回復する */
			strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[sv_rm_vol_index].vol_id,
				sv_vol_id, HVR_MAX_VOLUME_ID + 1);
			strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[sv_rm_vol_index].alias,
				sv_alias, HVR_MAX_ALIASNAME + 1);
			strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[sv_rm_vol_index].host_name,
				sv_host_name, HVR_MAX_HOSTNAME + 1);

			/* ホスト間で共有する擬似デバイスの状態情報を回復する */
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rdev_each_host[sv_rm_rpl_index].activity = sv_activity;

			dsm_rdev->seqno++;

			rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
			if (rc != 0) {
				/* 回復処理中にエラー発生した場合は処理を打ち切る */
				hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
				retcode  = RC_DSM_ERR;
				line_num = __LINE__;
				goto err;
			}
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
/* P1020924 end*/
			
			/* 除去予定だったボリュームのhvdevを回復 */
			spin_lock_irqsave(&(remove_hvdev_ptr->hvdev_lock), irq);
			remove_hvdev_ptr->hrdev = sv_remove_hrdev;
			remove_hvdev_ptr->rpl_id = sv_remove_rpl_id;
			spin_unlock_irqrestore(&(remove_hvdev_ptr->hvdev_lock), irq);

			/* 擬似デバイスのhrdevを回復 */
			spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), irq);
			hvrR_ptr->hvdevs[remove_rpl_id] = sv_remove_hvdev;	/*P1010676*/
			hvrR_ptr->rinfo.nocopy_create_flag = sv_nocopy_create_flag;
			spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);

			retcode  = RC_HOST_DISCONNECT;
			line_num = __LINE__;
		} else {
/*P1020785 end*/
			/*! エラーは反映しない */
			/*! 除去するボリュームの管理領域更新エラーのため、状態は回復させない */
			retcode  = RC_AR_RMDEV_EUPDATE;
			line_num = __LINE__;
		}							/*P1020785*/
		goto err;
	}

/*P1020726 begin*/
	/* 削除するボリュームのdirty領域,
	 * 差分bitmap,予備領域をクリアする */		/*P1020808*/
	rc = hvr_clear_rplmng_area(			/*P1020808*/
		remove_hvdev_ptr,			/*P1020808*/
		HVR_CLEAR_DIRTY | 			/*P1020808*/
		HVR_CLEAR_BITMAP | 			/*P1020808*/
		HVR_CLEAR_PAD, 				/*P1020808*/
		io_lba);				/*P1020808*/
	if (rc != 0) {
/*P1020785 begin*/
		spin_lock_irqsave(&base->base_lock, irq);
		conn = hvr_get_connection_to_remote_2host();
		rc = hvr_host_check_disconnect(conn);
		spin_unlock_irqrestore(&base->base_lock, irq);
		if (rc != 0) {
			memcpy((void *)mrmng_ptr, (void *)&save_rplmg[remove_rpl_id],
				sizeof(struct hvr_rplmng));
			mrmngB_ptr = mrmng_ptr;
			mrmngB_ptr++;
			memcpy((void *)mrmngB_ptr, (void *)mrmng_ptr,
				sizeof(struct hvr_rplmng));
			
			if ((seqno_1 % 2) == 0) {
				mrmng_ptr->state_blk.seqno = seqno_1;
				mrmngB_ptr->state_blk.seqno = seqno_2;
			} else {
				mrmng_ptr->state_blk.seqno = seqno_2;
				mrmngB_ptr->state_blk.seqno = seqno_1;
			}
			rc = hvr_recover_vol_rplmng(remove_hvdev_ptr, mrmng_ptr);
			if (rc != RC_SUCCESS){
				//除去するVOLのレプリケーション管理領域の戻し失敗
				trc_data.line_num = __LINE__;
				trc_data.rc    = RC_AR_EUPDATE;
				trc_data.hrdev = hvrR_ptr;
				trc_data.hvdev = remove_hvdev_ptr;
				
				hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_REPLI_REMOVE_MAIN_ERR,
						&trc_data, sizeof(trc_data));
			}
			
			memcpy((void *)mrmng_ptr, (void *)&save_rplmg[remain_rpl_id],
				sizeof(struct hvr_rplmng));
			mrmngB_ptr = mrmng_ptr;
			mrmngB_ptr++;
			memcpy((void *)mrmngB_ptr, (void *)mrmng_ptr,
				sizeof(struct hvr_rplmng));
			
			if ((seqno_1 % 2) == 0) {
				mrmng_ptr->state_blk.seqno = seqno_1;
				mrmngB_ptr->state_blk.seqno = seqno_2;
			} else {
				mrmng_ptr->state_blk.seqno = seqno_2;
				mrmngB_ptr->state_blk.seqno = seqno_1;
			}
			rc = hvr_recover_vol_rplmng(remain_hvdev_ptr, mrmng_ptr);
			if (rc != RC_SUCCESS){
				//残すボリュームの管理領域戻し失敗
				trc_data.line_num = __LINE__;
				trc_data.rc    = RC_AR_EUPDATE;
				trc_data.hrdev = hvrR_ptr;
				trc_data.hvdev = remain_hvdev_ptr;
				
				hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_REPLI_REMOVE_MAIN_ERR,
						&trc_data, sizeof(trc_data));
			}

			/* 共有メモリの情報を回復する */
/* P1020924 begin*/
			rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
			if (rc != 0) {
				/* 回復処理中にエラー発生した場合は処理を打ち切る */
				retcode  = RC_DSM_ERR;
				line_num = __LINE__;
				goto err;
			}
/*P1020801 begin*/
			/* グローバル面をローカル面にコピーする */
			memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
				&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
				sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
			/* 更新した共有メモリを退避した情報でremove前の状態に回復する */
			/* ホスト間で共有する擬似デバイスの情報を回復する */
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_count = sv_rpl_count;
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_status = sv_rpl_status;
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[remove_rpl_id] = sv_real_dev_status;
			
			/* ホスト間で共有する擬似デバイスのボリューム情報を回復する */
			strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[sv_rm_vol_index].vol_id,
				sv_vol_id, HVR_MAX_VOLUME_ID + 1);
			strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[sv_rm_vol_index].alias,
				sv_alias, HVR_MAX_ALIASNAME + 1);
			strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[sv_rm_vol_index].host_name,
				sv_host_name, HVR_MAX_HOSTNAME + 1);

			/* ホスト間で共有する擬似デバイスの状態情報を回復する */
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rdev_each_host[sv_rm_rpl_index].activity = sv_activity;

			dsm_rdev->seqno++;

			rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
			if (rc != 0) {
				/* 回復処理中にエラー発生した場合は処理を打ち切る */
				hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
				retcode  = RC_DSM_ERR;
				line_num = __LINE__;
				goto err;
			}
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
/* P1020924 end*/
			
			/* 除去予定だったボリュームのhvdevを回復 */
			spin_lock_irqsave(&(remove_hvdev_ptr->hvdev_lock), irq);
			remove_hvdev_ptr->hrdev = sv_remove_hrdev;
			remove_hvdev_ptr->rpl_id = sv_remove_rpl_id;
			spin_unlock_irqrestore(&(remove_hvdev_ptr->hvdev_lock), irq);

			/* 擬似デバイスのhrdevを回復 */
			spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), irq);
			hvrR_ptr->hvdevs[remove_rpl_id] = sv_remove_hvdev;	/*P1010676*/
			hvrR_ptr->rinfo.nocopy_create_flag = sv_nocopy_create_flag;
			spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);

			retcode  = RC_HOST_DISCONNECT;
			line_num = __LINE__;
		} else {
/*P1020785 end*/
			/*! エラーは反映しない */
			/*! 除去するボリュームの管理領域更新エラーのため、状態は回復させない */
			retcode  = RC_AR_RMDEV_EUPDATE;
			line_num = __LINE__;
		}							/*P1020785*/
		goto err;
	}
/*P1020726 end*/

	/* 除去ボリュームの属しているhndev構造体からレプリの情報を削除する */	/*P1021245*/
	hvr_unset_hrdev_from_hndev(hvrR_ptr, remove_hvdev_ptr->hndev);	/*P1021245*/

	if (save_rplmg != NULL) {					/*P1020908*/
		kfree(save_rplmg);					/*P1020908*/
	}								/*P1020908*/
	arg_ptr->rc = RC_SUCCESS;
	return (RC_SUCCESS);

/*P1010610 begin*/
err_recovery_dsm:
	/* 共有メモリの情報を回復する */
/* P1020924 delete*/
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		/* 回復処理中にエラー発生した場合は処理を打ち切る */
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		goto err;
	}
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
	/* 更新した共有メモリを退避した情報でremove前の状態に回復する */
	/* ホスト間で共有する擬似デバイスの情報を回復する */
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_count = sv_rpl_count;
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_status = sv_rpl_status;
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[remove_rpl_id] = sv_real_dev_status;
	
	/* ホスト間で共有する擬似デバイスのボリューム情報を回復する */
	strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[sv_rm_vol_index].vol_id,
		sv_vol_id, HVR_MAX_VOLUME_ID + 1);
	strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[sv_rm_vol_index].alias,
		sv_alias, HVR_MAX_ALIASNAME + 1);
	strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[sv_rm_vol_index].host_name,
		sv_host_name, HVR_MAX_HOSTNAME + 1);

	/* ホスト間で共有する擬似デバイスの状態情報を回復する */
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rdev_each_host[sv_rm_rpl_index].activity = sv_activity;

	dsm_rdev->seqno++;

	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		/* 回復処理中にエラー発生した場合は処理を打ち切る */
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		goto err;
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

err_recovery:
	/* 共有メモリ更新前のエラー、メモリ上の情報を回復する */
	/* 除去予定だったボリュームのhvdevを回復 */
	spin_lock_irqsave(&(remove_hvdev_ptr->hvdev_lock), irq);
	remove_hvdev_ptr->hrdev = sv_remove_hrdev;
	remove_hvdev_ptr->rpl_id = sv_remove_rpl_id;
	spin_unlock_irqrestore(&(remove_hvdev_ptr->hvdev_lock), irq);

	/* 擬似デバイスのhrdevを回復 */
	spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), irq);
	hvrR_ptr->hvdevs[remove_rpl_id] = sv_remove_hvdev;	/*P1010676*/
	hvrR_ptr->rinfo.nocopy_create_flag = sv_nocopy_create_flag;
	spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);

/*P1010610 end*/
err:
	arg_ptr->rc = retcode;
	trc_data.line_num = line_num;
	trc_data.rc       = arg_ptr->rc;
	trc_data.hrdev      = hvrR_ptr;
	trc_data.hvdev      = remove_hvdev_ptr;

	hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_REMOVE_MAIN_ERR,
		&trc_data, sizeof(trc_data));

	if (save_rplmg != NULL) {					/*P1020908*/
		kfree(save_rplmg);					/*P1020908*/
	}								/*P1020908*/

	return (retcode);
}
/*P1010118 end*/
/*# ****************************************************************************
レプリケーション用ioctl関数のHVR_REPLI_ADDコマンド処理で
自ホストのhrdev,hvdev,hndevの情報を更新する

返り値
 無し
ロック
 必須条件:	無し
 確保解放:	rdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
*******************************************************************************/
int hvr_ioctl_add_remove_self_data_set(
	struct hvr_rpl_device *hrdev,
	struct hvr_vol_device *hvdev,
	int	type)
{
	int				i;
	int				rc;
	int				rpl_id;
	unsigned long			irq;


	rpl_id = -1;
	rc = 0;
	
	spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
	switch (type) {
	case TYPE_VOL_ADD:
	case TYPE_VOL_ADD_DATA:
		for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
			if (hrdev->hvdevs[i] == NULL) {		/*P1010676*/
				rpl_id = i;
			break;
			}
		}
		if (rpl_id == -1) {
			rc = RC_AR_REPLI;
			break;
		}

		hvdev->hrdev = hrdev;
		hvdev->rpl_id = rpl_id;
		hrdev->hvdevs[rpl_id] = hvdev;			/*P1010676*/

		spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);	/*P1021245*/
		hvr_set_hrdev_to_hndev(hrdev, hvdev->hndev);	/*P1021245*/
		spin_lock_irqsave(&(hrdev->hrdev_lock), irq);	/*P1021245*/

		break;
	case TYPE_VOL_REMOVE:
	case TYPE_VOL_REMOVE_DATA:
		for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
			if (hrdev->hvdevs[i] == hvdev) {	/*P1010676*/
				rpl_id = i;
				break;
			}
		}
		if (rpl_id == -1) {
			rc = RC_AR_REPLI;
			break;
		}
		
		hvdev->hrdev = NULL;
		hvdev->rpl_id = 0;
		hrdev->hvdevs[rpl_id] = NULL;			/*P1010676*/
		hrdev->rinfo.nocopy_create_flag = HVR_RPL_UNMATCH_OFF;

		spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);	/*P1021245*/
		hvr_unset_hrdev_from_hndev(hrdev, hvdev->hndev);	/*P1021245*/
		spin_lock_irqsave(&(hrdev->hrdev_lock), irq);	/*P1021245*/

		break;
	default:
	}
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
	
	return(rc);

}

/*# ****************************************************************************
レプリケーション用ioctl関数のHVR_REPLI_ADDコマンド処理

返り値
 0	正常終了
 -EFAULT	ioctl引数のコピー失敗

ロック
 必須条件:	無し
 確保解放:	config_lock, reserve_lock, base_lock, host_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること
 add   : レプリケーション用擬似デバイスにボリューム(EBS)を追加する
 remove: レプリケーション用擬似デバイスからボリューム(EBS)を除去する
*******************************************************************************/
int hvr_ioctl_repli_add(
	void __user * arg) 	/* i/o  : ioctlへの引数	*/
{
	struct hvr_rpl_device	*hvrR_ptr;		/*! hvrRのアドレス */
	struct hvr_vol_device	*hvdev_ptr;		/*! hvdevのアドレス */
	char			*iobuf_ptr;		/*! I/Oバッファアドレス */
	unsigned int		iobuf_size;		/*! I/Oバッファサイズ */
	int			retcode;		/*! 本関数のリターンコード */
	struct hvr_repli_add_arg inarg;		/*! ioctl関数引数格納領域 */
	int				line_num;		/*! エラー発生行 */
//	struct hvrrvl_t_repli_mng_ioctl_ret	trc_data;	/*! トレースデータバッファ */
	int			rc;
	unsigned long			irq;		/*! スピンロック用フラグ */
	struct hvr_base			*base;
	struct hvr_connection		*conn;
	struct hvr_host			*host;

/*P1010118 begin*/
	struct hvr_t_ioctl_repli_add_enter		trc_data1;
	struct hvr_t_ioctl_repli_cpy_err		trc_data2;
	struct hvr_t_ioctl_repli_no_host_err		trc_data3;
	struct hvr_t_ioctl_repli_cluster_stat_err	trc_data4;
	struct hvr_t_ioctl_repli_no_conn_err		trc_data5;
	struct hvr_t_ioctl_repli_conn_stat_err		trc_data6;
	struct hvr_t_ioctl_repli_novdev_err		trc_data7;
	struct hvr_t_ioctl_repli_nordev_err		trc_data8;
	struct hvr_t_ioctl_repli_rdev_act_err		trc_data9;
	struct hvr_t_ioctl_repli_mem_alloc_err		trc_data10;
	struct hvr_t_ioctl_repli_add_ret		trc_data11;
/*P1010118 end*/	
	struct hvr_t_ioctl_repli_mng_recv_err		trc_data12;	/*P1020905*/
	
	int			i;
	int			dsm_host_id;
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;
	struct hvr_rplmng	*save_hvdev_rplmg_1;	/*P1020785*/
	struct hvr_rplmng	*save_hvdev_rplmgB_1;	/*P1020785*/
	struct hvr_rplmng	*save_hvdev_rplmg_2;	/*P1020785*/
	struct hvr_rplmng	*save_hvdev_rplmgB_2;	/*P1020785*/
	struct hvr_save_block	save_block;		/*P1020785*/
	int	pre_seqno_1;				/*P1020785*/
	int	pre_seqno_2;				/*P1020785*/


	retcode = 0;						/*P1010379*/
	line_num  = 0;
	hvrR_ptr = NULL;
	hvdev_ptr = NULL;
	save_hvdev_rplmg_1 = NULL;			/*P1020785*/
	save_hvdev_rplmg_2 = NULL;			/*P1020785*/

/*P1010118 begin*/
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ADD_ENTER,
		&trc_data1, sizeof(trc_data1));
/*P1010118 end*/

	/* ユーザ空間内の引数をカーネル空間にコピーする */
	rc = copy_from_user(&inarg, arg, sizeof(inarg));
	if (rc != 0) {
		retcode  = -EFAULT;
		line_num = __LINE__;
/*P1010118 begin*/
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CPY_ERR,
			&trc_data2, sizeof(trc_data2));
/*P1010118 end*/
		goto err_trace;
	}

	inarg.detail_errcode = 0;

	/*引数チェック*/
	switch (inarg.type) {
	case TYPE_VOL_ADD:
	case TYPE_VOL_REMOVE:					/*P1010118*/
		inarg.rc = RC_SUCCESS;
		break;
	default:
		inarg.rc = RC_INVALID_TYPE;
		line_num = __LINE__;
		goto out;
		break;
	}

	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);

	/* 指定されたホストが定義されているか */
	host = hvr_get_host_by_hostname(inarg.host_name);
	
	if (host == NULL) {
		/* 指定されたホストの定義がない */
		inarg.rc = RC_ENOENT_HOST;		/*P1010601*/
		spin_unlock_irqrestore(&base->base_lock, irq);
		
/*P1010118 begin*/
		trc_data3.line_num = __LINE__;
		trc_data3.rc = inarg.rc;		/*P1010601*/
		strncpy(trc_data3.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NO_HOST_ERR,
			&trc_data3, sizeof(trc_data3));
/*P1010118 end*/
		
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	
	/* cluster_lock(read) */
	dsm_cluster = &base->dsm_table->dsm_cluster;
	/* rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0); */
	rc = hvr_dsm_r_lock_spin_no_base_lock(&dsm_cluster->cluster_lock);	/*P1021462*/
	if (rc != 0) {
		spin_unlock_irqrestore(&base->base_lock, irq);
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
	/* クラスタの状態がreadyか */
	if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=
		 HVR_CLST_STAT_READY) {
		/* 状態不正 */
		inarg.rc = RC_CLST_STATUS;			/*P1020970*/
		trc_data4.clst_stat =
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat ;	/*P1010118*/
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
		spin_unlock_irqrestore(&base->base_lock, irq);
/*P1010118 begin*/
		trc_data4.line_num = __LINE__;
		trc_data4.rc = RC_CLST_STATUS;		/*P1020970*/
		strncpy(trc_data4.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CLUSTER_STAT_ERR,
			&trc_data4, sizeof(trc_data4));
/*P1010118 end*/

		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
	
	/* 指定されたホストのconnectionの接続状態がreadyか */
	conn = hvr_get_connection_by_hostname(inarg.host_name);
	
	if (conn == NULL) {
		/* 構成不正 */
		inarg.rc = RC_CONN_NOT_READY;			/*P1020970*/
		spin_unlock_irqrestore(&base->base_lock, irq);

/*P1010118 begin*/
		trc_data5.line_num = __LINE__;
		trc_data5.rc = RC_CONN_NOT_READY;			/*P1020970*/
		strncpy(trc_data5.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NO_CONN_ERR,
			&trc_data5, sizeof(trc_data5));
/*P1010118 end*/

		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}

	if (conn->stat != HVR_CON_STAT_READY) {
		/* 状態不正 */
		inarg.rc = RC_CONN_NOT_READY;			/*P1020970*/
		spin_unlock_irqrestore(&base->base_lock, irq);
/*P1010118 begin*/
		trc_data6.line_num = __LINE__;
		trc_data6.rc = RC_CONN_NOT_READY;			/*P1020970*/
		strncpy(trc_data6.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
		trc_data6.conn_stat = conn->stat;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CONN_STAT_ERR,
			&trc_data6, sizeof(trc_data6));
/*P1010118 end*/
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	
	spin_unlock_irqrestore(&base->base_lock, irq);

	/* 指定されたエイリアス名からhsdrvl_device構造体を取得する */
	hvdev_ptr = hvr_get_vdev_by_alias(inarg.alias_name);
	
	if (hvdev_ptr == NULL) {
		/* hvdev構造体が見つからない */
		/* リターン情報の設定 */
		inarg.rc = RC_ENOENT_VOL;		/*P1010602*/
/*P1010118 begin*/
		trc_data7.line_num = __LINE__;
		trc_data7.rc = inarg.rc;		/*P1010602*/;
		strncpy(trc_data7.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
		strncpy(trc_data7.hrdev_alias_name, inarg.alias_name, HVR_MAX_ALIASNAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NOVDEV_ERR,
			&trc_data7, sizeof(trc_data7));
/*P1010118 end*/
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
/*P1010557 begin*/
	/* 指定されたvolが指定されたホストに接続されているかを確認 */
	rc = hvr_check_host_and_volume(host, hvdev_ptr);
	if (rc < 0) {
		inarg.rc = RC_ENOENT_VOL;		/*P1010602*/
		trc_data8.line_num = __LINE__;
		trc_data8.rc = inarg.rc;
		strncpy(trc_data8.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
		strncpy(trc_data8.hrdev_alias_name, inarg.alias_name, HVR_MAX_ALIASNAME);
		strncpy(trc_data8.hrdev_repli_name, inarg.repli_name, HVR_MAX_REPLI_DEVICENAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NORDEV_ERR,
			&trc_data8, sizeof(trc_data8));

		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
/*P1010557 end*/

	/* hvrRのデバイスファイル名に対するhvr_rpl_device構造体を検索し取得する */
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	hvrR_ptr = hvr_get_rdev_by_rpl_devname(inarg.repli_name);
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
	if (hvrR_ptr == NULL) {
		/* hvr_rpl_device構造体が見つからない */
		inarg.rc = RC_ENOENT_RPL;		/*P1010607*/
		
/*P1010118 begin*/
		trc_data8.line_num = __LINE__;
		trc_data8.rc = inarg.rc;		/*P1010607*/
		strncpy(trc_data8.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
		strncpy(trc_data8.hrdev_alias_name, inarg.alias_name, HVR_MAX_ALIASNAME);
		strncpy(trc_data8.hrdev_repli_name, inarg.repli_name, HVR_MAX_REPLI_DEVICENAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NORDEV_ERR,
			&trc_data8, sizeof(trc_data8));
/*P1010118 end*/
		/* リターン情報の設定 */
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}

	/* rpl_dev_lock(read) */
	dsm_rdev = &base->dsm_table->dsm_rdev[hvrR_ptr->id];
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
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
	dsm_host_id = hvr_get_dsm_host_by_hostname(base->self_host.hostname, hvrR_ptr->id);
	if (dsm_host_id == -1) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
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
	/* 指定された擬似デバイスの状態がONLINEでなければエラー */
	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity == HVR_RPL_ACT_OFFLINE) {
		/* リターン情報の設定 */
		inarg.rc = RC_AR_OFFLINE;
/*P1010118 begin*/
		trc_data9.line_num = __LINE__;
		trc_data9.rc = RC_ENOENT;
		strncpy(trc_data9.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
		strncpy(trc_data9.hrdev_alias_name, inarg.alias_name, HVR_MAX_ALIASNAME);
		strncpy(trc_data9.hrdev_repli_name, inarg.repli_name, HVR_MAX_REPLI_DEVICENAME);
		trc_data9.activity = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity;
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_RDEV_ACT_ERR,
			&trc_data9, sizeof(trc_data9));
/*P1010118 end*/
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	
	/* 自ホストがonline-primaryではない場合、primaryのホストへ処理要求をする */
	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity !=
			HVR_RPL_ACT_ONLINE_PRIMARY) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		/* 4ホスト構成になった場合は、primaryのホストを検索すること
		 * 現在は相手ホストがprimary */
		for (i = 0; i < HVR_MAX_CONNECTION; i++) {
			conn = base->self_host.connections[i];
			if ((conn != NULL) &&
			    (strncmp(conn->r_host->hostname, 
					base->self_host.hostname,
					HVR_MAX_HOSTNAME) != 0)) {
				break;
			}
		}
		
		ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL,
					      HVR_PKT_STYPE_ADD,
					      HVR_PKT_SSTYPE_NONE,
					      HVR_PKT_TYPE_REQ);
		ope_mng = hvr_tcp_create_sendmng(conn,
				ope_type,
				&inarg,
				sizeof(struct hvr_repli_add_arg),
				hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
		if (IS_ERR(ope_mng)) {
			inarg.rc = RC_ENOMEM;
			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
/*P1020892 end*/
		rc = hvr_tcp_send_operation_wait(ope_mng);

		switch (rc) {
		case 0:
			inarg.rc = ope_mng->result;	/*P1020936*/
			retcode  = ope_mng->result;	/*P1020999*/
			break;
		case -ENOMEM:
			retcode  = RC_ENOMEM;
			break;
		default:
			retcode  = RC_ERROR;
			break;
		}
		hvr_tcp_destroy_sendmng(ope_mng);

		if (retcode != 0) {
			pr_err("remote add err\n");
			inarg.rc = retcode;
			line_num = __LINE__;
		}
		
		if (retcode == 0) {
			/* add要求の場合は、自ホストに情報設定を行う */
			if (inarg.type == TYPE_VOL_ADD) {
				rc = hvr_ioctl_add_remove_self_data_set(
					hvrR_ptr,
					hvdev_ptr,
					TYPE_VOL_ADD);
				line_num = __LINE__;
				inarg.rc = rc;
			}
		
			/* remove要求の場合は、自ホストの情報削除を行う */
			if (inarg.type == TYPE_VOL_REMOVE) {
				rc = hvr_ioctl_add_remove_self_data_set(
					hvrR_ptr,
					hvdev_ptr,
					TYPE_VOL_REMOVE);
				line_num = __LINE__;
				inarg.rc = rc;
			}
		}
		goto out;
	}
/*P1021475 begin */
	/* remove要求の場合は、指定されたレプリの両方のhvdevがNULLでないことを確認する */
	if (inarg.type == TYPE_VOL_REMOVE) {
		for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
			if (hvrR_ptr->hvdevs[i] == NULL) {
				hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);	/*P1021503*/
				inarg.rc = RC_AR_READ_VOLNUM;
				line_num = __LINE__;
				goto out;
			}
		}
	}
/*P1021475 end */
/*P1020785 begin*/
	/* 状態を保存 */
	save_hvdev_rplmg_1 = hvr_alloc_save_rplmng();
	save_hvdev_rplmg_2 = hvr_alloc_save_rplmng();
	if (save_hvdev_rplmg_1 == NULL || save_hvdev_rplmg_2 == NULL) {
		inarg.rc = RC_ENOMEM;
		line_num = __LINE__;
		goto out;
	}
	memset(save_hvdev_rplmg_1, 0, sizeof(struct hvr_rplmng) * HVR_RPL_MAX_DEV);
	memset(save_hvdev_rplmg_2, 0, sizeof(struct hvr_rplmng) * HVR_RPL_MAX_DEV);

	hvr_save_rplmng_from_hvdev(save_hvdev_rplmg_1, hvdev_ptr);
	pre_seqno_1 = hvdev_ptr->rplmng->state_blk.seqno;
	if (inarg.type == TYPE_VOL_ADD) {
		if (hvrR_ptr->hvdevs[0] == NULL) {
			hvr_save_rplmng_from_hvdev(save_hvdev_rplmg_2, hvrR_ptr->hvdevs[1]);
			pre_seqno_2 = hvrR_ptr->hvdevs[1]->rplmng->state_blk.seqno;
		} else {
			hvr_save_rplmng_from_hvdev(save_hvdev_rplmg_2, hvrR_ptr->hvdevs[0]);
			pre_seqno_2 = hvrR_ptr->hvdevs[0]->rplmng->state_blk.seqno;
		}
	} else if (inarg.type == TYPE_VOL_REMOVE) {
		if (hvrR_ptr->hvdevs[0] == hvdev_ptr) {
			hvr_save_rplmng_from_hvdev(save_hvdev_rplmg_2, hvrR_ptr->hvdevs[1]);
			pre_seqno_2 = hvrR_ptr->hvdevs[1]->rplmng->state_blk.seqno;
		} else {
			hvr_save_rplmng_from_hvdev(save_hvdev_rplmg_2, hvrR_ptr->hvdevs[0]);
			pre_seqno_2 = hvrR_ptr->hvdevs[0]->rplmng->state_blk.seqno;
		}
	}
	hvr_save_dsm_block(HVR_DSM_AREA_TYPE_RDEV, hvrR_ptr->id,
			   &save_block);
/*P1020785 end*/
	hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
	
	/* I/Oバッファ割り当て */
	iobuf_size = (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);
	iobuf_ptr = (char *)kmalloc(iobuf_size, GFP_KERNEL);

	if (iobuf_ptr == NULL) {
/*P1010118 begin*/
		trc_data10.line_num = __LINE__;
		trc_data10.alloc_size = iobuf_size;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_MEM_ALLOC_ERR,
			&trc_data10, sizeof(trc_data10));
/*P1010118 end*/
		/* リファレンスカウンタのデクリメント */
//		if (hvdev_ptr != NULL) {
//			hvr_hdev_unref(hvdev_ptr);
//		}
//		hvr_hdev_unref(hvrR_ptr);
		inarg.rc = RC_ENOMEM;
		line_num = __LINE__;
		goto out;
	}
	memset(iobuf_ptr, 0, iobuf_size);

	switch (inarg.type) {
	case TYPE_VOL_ADD:
		/* 指定されたレプリケーション用擬似デバイスのrepli_statusと*/
		/* 追加ボリューム(EBS)のreal_dev_statusをstaleにする(ph0ではsync*/
		inarg.rc = hvr_repli_add_main(&inarg,
			hvrR_ptr, hvdev_ptr, iobuf_ptr);
		
		if (inarg.rc == RC_SUCCESS) {
			/* 自ホスト以外のホスト上に持っている情報削除を行う */
			for (i = 0; i < HVR_MAX_CONNECTION; i++) {
				conn = base->self_host.connections[i];
				if ((conn != NULL) &&
				    (strncmp(conn->r_host->hostname, 
					     base->self_host.hostname,
					     HVR_MAX_HOSTNAME) != 0)) {
					break;
				}
			}
			inarg.type = TYPE_VOL_ADD_DATA;
		
			ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL,
						      HVR_PKT_STYPE_ADD,
						      HVR_PKT_SSTYPE_NONE,
						      HVR_PKT_TYPE_REQ);
			ope_mng = hvr_tcp_create_sendmng(conn,
					ope_type,
					&inarg,
					sizeof(struct hvr_repli_add_arg),
					hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
			if (IS_ERR(ope_mng)) {
				inarg.rc = RC_ENOMEM;
				line_num = __LINE__;
				goto out;
			}
/*P1020892 end*/
			rc = hvr_tcp_send_operation_wait(ope_mng);

			switch (rc) {
			case 0:
				inarg.rc = ope_mng->result;	/*P1020936*/
				retcode = ope_mng->result;	/*P1020999*/
				break;
			case -ENOMEM:
				retcode  = RC_ENOMEM;
				break;
			default:
				retcode  = RC_ERROR;
				break;
			}
			hvr_tcp_destroy_sendmng(ope_mng);

			if (retcode != 0) {
				pr_err("remote add err\n");
				inarg.rc = retcode;
				line_num = __LINE__;
			}
		}

		break;
/*P1010118 begin */
	case TYPE_VOL_REMOVE:
		/* 指定された擬似デバイスからVOLを除去する。 */
		inarg.rc = hvr_repli_remove_main(&inarg,
			hvrR_ptr, hvdev_ptr, iobuf_ptr);
		
		if (inarg.rc == RC_SUCCESS) {
			/* 自ホスト以外のホスト上に持っている情報削除を行う */
			for (i = 0; i < HVR_MAX_CONNECTION; i++) {
				conn = base->self_host.connections[i];
				if ((conn != NULL) &&
				    (strncmp(conn->r_host->hostname, 
					     base->self_host.hostname,
					     HVR_MAX_HOSTNAME) != 0)) {
					break;
				}
			}
			inarg.type = TYPE_VOL_REMOVE_DATA;
		
			ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL,
						      HVR_PKT_STYPE_ADD,
						      HVR_PKT_SSTYPE_NONE,
						      HVR_PKT_TYPE_REQ);
			ope_mng = hvr_tcp_create_sendmng(conn,
					ope_type,
					&inarg,
					sizeof(struct hvr_repli_add_arg),
					hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
			if (IS_ERR(ope_mng)) {
				inarg.rc = RC_ENOMEM;
				line_num = __LINE__;
				goto out;
			}
/*P1020892 end*/
			rc = hvr_tcp_send_operation_wait(ope_mng);

			switch (rc) {
			case 0:
				inarg.rc = ope_mng->result;	/*P1020936*/
				retcode = ope_mng->result;	/*P1020999*/
				break;
			case -ENOMEM:
				retcode  = RC_ENOMEM;
				break;
			default:
				retcode  = RC_ERROR;
				break;
			}
			hvr_tcp_destroy_sendmng(ope_mng);

			if (retcode != 0) {
				pr_err("remote remove err\n");
				inarg.rc = retcode;
				line_num = __LINE__;
			}
		}
		
		break;
/*P1010118 end */
	default:;
	}

	kfree(iobuf_ptr);

/*P1020785 begin*/
	/* 相手ホストが切り離されていたら状態をエラー */
	spin_lock_irqsave(&base->base_lock, irq);
	conn = hvr_get_connection_to_remote_2host();
	rc = hvr_host_check_disconnect(conn);
	spin_unlock_irqrestore(&base->base_lock, irq);
	if (rc != 0) {
		if (inarg.type == TYPE_VOL_ADD_DATA) {
			save_hvdev_rplmgB_1 = save_hvdev_rplmg_1;
			save_hvdev_rplmgB_1++;
			memcpy((void *)save_hvdev_rplmgB_1, (void *)save_hvdev_rplmg_1,
				sizeof(struct hvr_rplmng));
			
			if ((pre_seqno_1 % 2) == 0) {
				save_hvdev_rplmg_1->state_blk.seqno = pre_seqno_1;
				save_hvdev_rplmgB_1->state_blk.seqno = pre_seqno_1 + 1;
			} else {
				save_hvdev_rplmg_1->state_blk.seqno = pre_seqno_1 + 1;
				save_hvdev_rplmgB_1->state_blk.seqno = pre_seqno_1;
			}
			rc = hvr_recover_vol_rplmng(hvdev_ptr, save_hvdev_rplmg_1);
			if (rc != RC_SUCCESS){
/*P1020905 begin*/
				/*追加側のボリュームの管理領域戻し失敗*/
				trc_data12.line_num = __LINE__;
				trc_data12.rc       = RC_AR_EUPDATE;
				trc_data12.hvdev0   = hvdev_ptr;
				trc_data12.hvdev1   = NULL;
				hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_IOCTL_REPLI_MNG_RECV_ERR,
						&trc_data12, sizeof(trc_data12));
/*P1020905 end*/
			}
			
			save_hvdev_rplmgB_2 = save_hvdev_rplmg_2;
			save_hvdev_rplmgB_2++;
			memcpy((void *)save_hvdev_rplmgB_2, (void *)save_hvdev_rplmg_2,
				sizeof(struct hvr_rplmng));
			
			if ((pre_seqno_2 % 2) == 0) {
				save_hvdev_rplmg_1->state_blk.seqno = pre_seqno_2;
				save_hvdev_rplmgB_1->state_blk.seqno = pre_seqno_2 + 1;
			} else {
				save_hvdev_rplmg_1->state_blk.seqno = pre_seqno_2 + 1;
				save_hvdev_rplmgB_1->state_blk.seqno = pre_seqno_2;
			}
			if (hvrR_ptr->hvdevs[0] == hvdev_ptr) {
				rc = hvr_recover_vol_rplmng(hvrR_ptr->hvdevs[1], save_hvdev_rplmg_2);
			} else {
				rc = hvr_recover_vol_rplmng(hvrR_ptr->hvdevs[0], save_hvdev_rplmg_2);
			}
			if (rc != RC_SUCCESS){
/*P1020905 begin*/
				/*レプリケーション済ボリュームの管理領域戻し失敗*/
				trc_data12.line_num = __LINE__;
				trc_data12.rc       = RC_AR_EUPDATE;
				trc_data12.hvdev0   = hvrR_ptr->hvdevs[0];
				trc_data12.hvdev1   = hvrR_ptr->hvdevs[1];
				hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_IOCTL_REPLI_MNG_RECV_ERR,
						&trc_data12, sizeof(trc_data12));
/*P1020905 end*/
			}
			
			hvdev_ptr->hrdev = hvrR_ptr;
			hvdev_ptr->rpl_id = 0;
			hvrR_ptr->hvdevs[hvrR_ptr->id] = NULL;
			/* 共有メモリの情報を回復する */
/* P1020924 begin*/
			rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
			if (rc != 0) {
				/* 回復処理中にエラー発生した場合は処理を打ち切る */
				retcode  = RC_DSM_ERR;
				line_num = __LINE__;
				goto out;
			}

/*P1020801 begin*/
			/* グローバル面をローカル面にコピーする */
			memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
				&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
				sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_count --;
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_status = HVR_RPL_STATE_SYNC;
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[hvrR_ptr->id] = HVR_RPL_VOLSTATE_NONE;
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno = pre_seqno_2;
			
			dsm_rdev->seqno++;

			rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
			if (rc != 0) {
				/* 回復処理中にエラー発生した場合は処理を打ち切る */
				hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
				retcode  = RC_DSM_ERR;
				line_num = __LINE__;
				goto out;
			}
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
/* P1020924 end*/
		} else if (inarg.type == TYPE_VOL_REMOVE_DATA) {
			save_hvdev_rplmgB_1 = save_hvdev_rplmg_1;
			save_hvdev_rplmgB_1++;
			memcpy((void *)save_hvdev_rplmgB_1, (void *)save_hvdev_rplmg_1,
				sizeof(struct hvr_rplmng));
			
			if ((pre_seqno_1 % 2) == 0) {
				save_hvdev_rplmg_1->state_blk.seqno = pre_seqno_1;
				save_hvdev_rplmgB_1->state_blk.seqno = pre_seqno_1 + 1;
			} else {
				save_hvdev_rplmg_1->state_blk.seqno = pre_seqno_1 + 1;
				save_hvdev_rplmgB_1->state_blk.seqno = pre_seqno_1;
			}
			rc = hvr_recover_vol_rplmng(hvdev_ptr, save_hvdev_rplmg_1);
			if (rc != RC_SUCCESS){
/*P1020905 begin*/
				/*取り外し側のボリュームの管理領域戻し失敗*/
				trc_data12.line_num = __LINE__;
				trc_data12.rc       = RC_AR_EUPDATE;
				trc_data12.hvdev0   = hvdev_ptr;
				trc_data12.hvdev1   = NULL;
				hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_IOCTL_REPLI_MNG_RECV_ERR,
						&trc_data12, sizeof(trc_data12));
/*P1020905 emd*/
			}
			
			save_hvdev_rplmgB_2 = save_hvdev_rplmg_2;
			save_hvdev_rplmgB_2++;
			memcpy((void *)save_hvdev_rplmgB_2, (void *)save_hvdev_rplmg_2,
				sizeof(struct hvr_rplmng));
			
			if ((pre_seqno_2 % 2) == 0) {
				save_hvdev_rplmg_1->state_blk.seqno = pre_seqno_2;
				save_hvdev_rplmgB_1->state_blk.seqno = pre_seqno_2 + 1;
			} else {
				save_hvdev_rplmg_1->state_blk.seqno = pre_seqno_2 + 1;
				save_hvdev_rplmgB_1->state_blk.seqno = pre_seqno_2;
			}
			if (hvrR_ptr->hvdevs[0] == NULL) {
				rc = hvr_recover_vol_rplmng(hvrR_ptr->hvdevs[1], save_hvdev_rplmg_2);
			} else {
				rc = hvr_recover_vol_rplmng(hvrR_ptr->hvdevs[0], save_hvdev_rplmg_2);
			}
			if (rc != RC_SUCCESS){
/*P1020905 begin*/
				/*レプリケーション済ボリュームの管理領域戻し失敗*/
				trc_data12.line_num = __LINE__;
				trc_data12.rc       = RC_AR_EUPDATE;
				trc_data12.hvdev0   = hvrR_ptr->hvdevs[0];
				trc_data12.hvdev1   = hvrR_ptr->hvdevs[1];
				hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_IOCTL_REPLI_MNG_RECV_ERR,
						&trc_data12, sizeof(trc_data12));
/*P1020905 end*/
			}
			
		}
		inarg.rc = RC_HOST_DISCONNECT;
		
		trc_data6.line_num = __LINE__;
		trc_data6.rc = RC_HOST_DISCONNECT;
		strncpy(trc_data6.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
		trc_data6.conn_stat = conn->stat;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CONN_STAT_ERR,
			&trc_data6, sizeof(trc_data6));

	}
/*P1020785 end*/

	/* リファレンスカウンタのデクリメント */
//	if (hvdev_ptr != NULL) {
//		hvr_hdev_unref(hvdev_ptr);
//	}
//	hvr_hdev_unref(hvrR_ptr);

out:
	kfree(save_hvdev_rplmg_1);				/*P1020785*/
	kfree(save_hvdev_rplmg_2);				/*P1020785*/
	
	/* リターン情報の設定 */
	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
		retcode  = -EFAULT;
		line_num = __LINE__;
		goto err_trace;
	}
/*P1010118 begin*/
	memset((void *)&trc_data11, 0, sizeof(trc_data11));
	trc_data11.cmd      = 0; /*HVR_REPLI_ADD*/
	trc_data11.arg_rc   = inarg.rc;
	trc_data11.type     = inarg.type;
	trc_data11.line_num = line_num;
	trc_data11.rc       = 0;
	trc_data11.hvrR	  = hvrR_ptr;
	trc_data11.vol	  = hvdev_ptr;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ADD_RET,
		&trc_data11, sizeof(trc_data11));
/*P1010118 end*/

	return (0);

err_trace:
/*P1010118 begin*/
	memset((void *)&trc_data11, 0, sizeof(trc_data11));
	trc_data11.cmd      = 0; /*HVR_REPLI_ADD*/
	trc_data11.arg_rc   = 0;
	trc_data11.type     = 0;
	trc_data11.line_num = line_num;
	trc_data11.rc       = retcode;
	trc_data11.hvrR	  = hvrR_ptr;
	trc_data11.vol	  = hvdev_ptr;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_ADD_RET,
		&trc_data11, sizeof(trc_data11));
/*P1010118 end*/
	return (retcode);
}

/*# ****************************************************************************
hvdevの管理領域を読み込んでレプリケーション用擬似デバイス構成時の
ペアとなるhvr_vol_device構造体アドレスを特定する
本関数はhvr_ioctl_repli_config()から呼び出される。

返り値
 ペアとなるhvr_vol_device構造体アドレス

ロック
 必須条件:      reg_lock,ペア元のhvdev_lock
 確保解放:      ペア先のhvdev_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し

*******************************************************************************/
struct hvr_vol_device * hvr_search_pair_hvdev_to_config_repli(
	struct hvr_vol_device	*hvdev,		/* i : 検索元のhvr_vol_device構造体   */
	int 			*config_count,	/*  o: 検索して見つかったhvr_vol_device
						 *     構造体の個数
						 */
	int			config_type)	/* i : configタイプ *//*P1021475*//*P1021501*/
{
	int			rc;		/* 返り値 */
	int			rc_host;	/* ホスト名比較結果 */
	int			rc_vol;		/* ボリューム名比較結果 */
	int			i;		/* カウンタ */
	int			j;		/* カウンタ */
	int			k;		/* カウンタ */
	int			vol_count;
	int			pair_match[HVR_MAX_CONNECTION];
	int			found_self;			/*P1020842*/
	int			source_vol_exists;	/* 複製元ボリュームの存在フラグ *//*P1021475*/
	int			clst_stat;		/* クラスタ状態 *//*P1021475*/
/*P1021504 delete */
	struct hvr_vol_device	*pair_hvdev;
	struct hvr_vol_device	*save_hvdev;
	struct hvr_vol_device	*check_hvdev;		/* 複製元ボリューム存在チェック用 *//*P1021475*/
	struct hvr_rpl_device	*hrdev;
	char pair_vol_id[HVR_MAX_VOLUME_ID + 1];	/*P1010522*/
	char			*iobuf;		/* 管理領域IO用バッファ */
	unsigned int		iobuf_size;	/* 管理領域IO用バッファのサイズ */
	int			line_num;	/* エラー発生行 */
	int			retcode;
	struct hvr_base		*base;
	struct hvr_dsm_cluster	*dsm_cluster;
	
	struct hvr_t_search_pair_hvdev_to_config_repli_err trc_data;


	*config_count = -1;					/*P1010685*/
	
	iobuf_size = (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM)
		 * HVR_RPL_MAX_DEV;
	iobuf = kmalloc(iobuf_size, GFP_KERNEL);
	if (iobuf == NULL) {
		*config_count = -1;
		goto err;
	}
	memset(iobuf, 0, iobuf_size);

	/* エイリアスがなければ擬似デバイスを構成しない */
	/*! あり得ない状態 */
	if (hvdev->alias[0] == '\0') {
		line_num = __LINE__;
		retcode  = RC_ERROR;
		goto err;
	}

	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;
	/* cluster_lock(read) */
	/* rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0); */
	rc = hvr_dsm_r_lock_spin(&dsm_cluster->cluster_lock);
	if (rc != 0) {
		line_num = __LINE__;
		retcode  = RC_DSM_ERR;
		goto err;
	}

	/* クラスタの状態を退避 */
	clst_stat = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;	/*P1021475*/

	/* 有効化されていなければ擬似デバイス名比較の対象外 */
	if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
		vdev_dsm[hvdev->dev_id].real_dev_status ==
			ST_DISABLE) {
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
		line_num = __LINE__;
		retcode  = RC_AR_DISABLE;
		goto err;
	}
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

	/* 構成済みの擬似デバイスに既に組み込まれているため、対象外 */
	if (hvdev->hrdev != NULL) {
		line_num = __LINE__;
		retcode  = RC_ERROR;
		goto err;
	}

/*P1010560 delete*/
//	/* local以外は管理領域を参照できないため、対象外 */
//	if (hvdev->type != HVR_VOL_TYPE_LOCAL) {
//		line_num = __LINE__;
//		retcode  = RC_ERROR;
//		goto err;
//	}

	/* 擬似デバイス名がなければ擬似デバイスを構成しない */
	if (hvdev->rplmng->config_blk.rpl_name[0] == '\0') {
		line_num = __LINE__;
		retcode  = RC_ERROR;
		goto err;
	}

	/* 既に同名の擬似デバイス名が構成されている場合の判定
	 * config時: 擬似デバイスが存在したらエラー
	 * reconnect時: 既存の擬似デバイスが必須（存在しない場合はエラー）
	 */
	hrdev = hvr_get_rdev_by_rpl_devname(
			hvdev->rplmng->config_blk.rpl_name);
	if (hrdev != NULL) {
/*P1021475 begin */
		if (config_type == HVR_RECONNECT_CONFIG) {	/*P1021501*/
/*P1021504 delete */
			/* reconnect時: 既存の擬似デバイスが見つかった場合、
			 * 未登録ボリュームの追加操作のためペア検索を継続
			 */
		} else {
			/* config時: 既に擬似デバイスが存在する場合はエラー */
			line_num = __LINE__;
			retcode  = RC_ERROR;
			goto err;
		}
/*P1021475 end */
	} else {
/*P1021505 begin */
		/* 擬似デバイスが見つからない場合 */
		if (config_type == HVR_RECONNECT_CONFIG) {	/*P1021501*/
			/* reconnect時: 擬似デバイスが存在しない場合はエラー
			 * reconnectは既存の擬似デバイスにボリュームを追加する操作のため
			 */
			line_num = __LINE__;
			retcode  = RC_ERROR;
			goto err;
		}
		/* config時: 擬似デバイスが存在しない場合は正常（新規作成） */
/*P1021505 end */
	}

/*P1020842 begin*/
	/* ボリューム複製時の擬似デバイス構成制御:
	 * 検索元のボリューム名が管理領域内に存在するか確認。
	 * 管理領域外の場合は複製ボリュームと判断し:
	 *   - 複製先のみ存在: 複製先での擬似デバイス構成を許可
	 *   - 複製元・複製先の両方存在: 複製元のみを構成対象とする
	 */
	found_self = 0;
	for (j = 0; j < HVR_MAX_CONNECTION; j++) {
		
		rc = strncmp(hvdev->serial_number,
			      hvdev->rplmng->config_blk.host_vol_name[j].vol_id,
			      HVR_MAX_VOLUME_ID);
		if (rc == 0) {
			found_self = 1;
			break;
		}
	}
/*P1020842 end*/

/*P1021475 begin */
	/* 検索元のボリュームIDが管理テーブル内に存在しない場合は、
	 * 複製先のボリュームと判断する。
	 */
	if (found_self == 0) {
		/* 検索元のボリュームは複製先のボリュームと判断 */

		/* 検索元が管理領域外（複製ボリューム）の場合、
		 * 管理領域内の複製元ボリュームがhvr_vdev_regsに登録され
		 * 管理領域読込済みかチェック
		 * 複製元が存在する場合、複製先では疑似デバイスを構成しない
		 */
		source_vol_exists = 0;
		
		for (j = 0; j < HVR_MAX_CONNECTION; j++) {
			/* 管理テーブルの未使用エントリはスキップ */
			if (hvdev->rplmng->config_blk.host_vol_name[j].vol_id[0] == '\0') {
				continue;
			}
			
			/* 管理テーブルに記録されている他のボリュームIDが
			 * hvr_vdev_regsに登録され管理領域読込済みか確認
			 */
			for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
				check_hvdev = hvr_dev_reg.hvr_vdev_regs[i];
				if (check_hvdev == NULL) {
					continue;
				}
				
				/* hvr_vdev_regs(hvrvol.conf)に登録されていても、
				 * 管理領域(rplmng)が読み込まれていない場合は
				 * 複製元ボリュームは存在しないものとして扱う
				 */
				if (check_hvdev->rplmng == NULL) {	/*P1021487*/
					continue;			/*P1021487*/
				}					/*P1021487*/

				if (strncmp(check_hvdev->serial_number,
					    hvdev->rplmng->config_blk.host_vol_name[j].vol_id,
					    HVR_MAX_VOLUME_ID) == 0) {
					source_vol_exists = 1;
					break;
				}
			}
			
			if (source_vol_exists) {
				break;
			}
		}
		
		if (source_vol_exists) {
			/* 複製元ボリュームが存在する場合、
			 * 複製先ボリュームは疑似デバイスの構成対象外
			 */
			line_num = __LINE__;
			retcode  = RC_ERROR;
			goto err;
		} else {
			/* 複製元ボリュームが存在しない場合、
			 * クラスタ状態がReady(S)(大阪1AZ等の単一AZ構成)のときのみ
			 * 複製先ボリュームとして単独疑似デバイス構成を許可
			 * 
			 * Ready(S)に限定する理由：
			 * Ready状態では複数ホストに同名の複製先ボリュームが
			 * 存在する可能性があり、構成対象が不定となるため
			 */
			if (clst_stat == HVR_CLST_STAT_READY_S) {
				*config_count = 1;
			}
			line_num = __LINE__;
			retcode  = RC_ERROR;
			goto err;
		}
	}
/*P1021475 end */

	memset(pair_vol_id, 0, sizeof(pair_vol_id));
	for (j = 0; j < HVR_MAX_CONNECTION; j++) {
	/* 擬似デバイスを構成するボリューム数を特定する */
		rc = strncmp(hvdev->serial_number,
			      hvdev->rplmng->config_blk.host_vol_name[j].vol_id,
			      HVR_MAX_VOLUME_ID);
		if (rc != 0) {
			/* ローカル側のボリューム名と異なるボリューム名が登録されている */
			/* 2ボリュームの擬似デバイスと判断する */
			strncpy(pair_vol_id, 
				hvdev->rplmng->config_blk.host_vol_name[j].vol_id,
			      HVR_MAX_VOLUME_ID + 1);	/*P1010522*/
			break;
		}
	}
	/* ローカル側のボリューム名しか登録されていない */
	/* 1ボリュームの擬似デバイスと判断する */
	if (pair_vol_id[0] == '\0') {
		*config_count = 1;
		line_num = __LINE__;
		retcode  = RC_ERROR;
		goto err;
	}
	
	/* 同じ擬似デバイス名を持つhvdevを検索する */
	vol_count = 0;
	for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
		pair_hvdev = hvr_dev_reg.hvr_vdev_regs[i];
		if (pair_hvdev == NULL) {
			continue;
		}
		
		/* 既に構成チェック済みであれば対象外 */
		if (pair_hvdev->repli_cfg_checked == 1) {
			continue;
		}

		/* 同一hvdev構造体は擬似デバイス名比較の対象外 */
		if (pair_hvdev == hvdev) {
			continue;
		}
		/* ローカル側ボリュームの管理領域に格納された
		 * 擬似デバイス構成ボリューム名と一致しなければ対象外
		 */
		rc = strncmp(pair_hvdev->serial_number, pair_vol_id,
			     HVR_MAX_VOLUME_ID);
		if (rc != 0) {
			continue;
		}
		
		/* rplmngがない場合は対象外 */			/*P1010685*/
		if (pair_hvdev->rplmng == NULL) {		/*P1010685*/
			continue;				/*P1010685*/
		}						/*P1010685*/
		
		/* 擬似デバイス名が未設定であれば比較の対象外 */
		if (pair_hvdev->rplmng->config_blk.rpl_name[0] == '\0') {
			continue;
		}
		
		/* 管理領域の擬似デバイス名が不一致ならペアではない */
		rc = strncmp(hvdev->rplmng->config_blk.rpl_name,
			     pair_hvdev->rplmng->config_blk.rpl_name,
			     HVR_MAX_REPLI_DEVICENAME);
		
		if (rc != 0) {
			continue;
		}

		/* 一致済みホストの記録を初期化する */
		for (j = 0; j < HVR_MAX_CONNECTION; j++) {	/*P1021554*/
			pair_match[j] = 0;
		}

		/* ホスト名とボリューム名がすべて一致しているか */
		for (j = 0; j < HVR_MAX_CONNECTION; j++) {
			for (k = 0; k < HVR_MAX_CONNECTION; k++) {
				/* 既に他の要素番号のホスト名、ボリューム名と
				 * 一致していたら、比較しない
				 */
				if (pair_match[k] == 0) {
					/* ホスト名比較 */
					rc_host = strncmp(
						hvdev->rplmng->config_blk.host_vol_name[j].host_name,
						pair_hvdev->rplmng->config_blk.host_vol_name[k].host_name,
						HVR_MAX_HOSTNAME);
					
					/* ボリュームID比較 */
					rc_vol  = strncmp(
						hvdev->rplmng->config_blk.host_vol_name[j].vol_id,
						pair_hvdev->rplmng->config_blk.host_vol_name[k].vol_id,
						HVR_MAX_VOLUME_ID);
					
					/* ホスト名、ボリューム名、パーティションすべて一致 */
					if ((rc_host == 0) && (rc_vol == 0) &&
					    (hvdev->rplmng->config_blk.host_vol_name[j].partition == 
					     pair_hvdev->rplmng->config_blk.host_vol_name[k].partition)) {
						/* 一致した配列の要素番号に一致済みと記録 */
						pair_match[k] = 1;
						break;
					}
				}
			}
		}
		/* 全ての要素が一致した場合、ペアと判定し
		 * hvr_vol_device構造体アドレスを退避
		 */
		if ((pair_match[0] == 1) && (pair_match[1] == 1) &&	/*P1021552*/
		    (pair_match[2] == 1) && (pair_match[3] == 1)) {	/*P1021552*/
			save_hvdev = pair_hvdev;
			vol_count++;
		}
	}
	
	/* 不要になったバッファを解放する */			    /*P0000037*/
	if (iobuf != NULL) {					    /*P0000037*/
		kfree(iobuf);					    /*P0000037*/
		iobuf = NULL;
	}							    /*P0000037*/
	/* ペアとなるhvr_vol_device構造体が見つからない */
	if (vol_count == 0) {
		/* 1volの擬似デバイスで構成する */
		*config_count = 1;
		line_num = __LINE__;
		retcode  = RC_ERROR;
		goto err;

	/* ペアとなるhvr_vol_device構造体が1つ見つかった */
	} else if (vol_count == 1) {
		/* 2volの擬似デバイスで構成する */
		*config_count = 2;
		return (save_hvdev);
		
	/* ペアとなるhvr_vol_device構造体が複数見つかった */
	} else {
		/* 正しい組み合わせが不明なため、擬似デバイスは構成しない */
		*config_count = -1;
		line_num = __LINE__;
		retcode  = RC_ERROR;
		goto err;
	}

err:
	if (iobuf != NULL) {
		kfree(iobuf);
	}
//	*config_count = -1;
	trc_data.line_num = line_num;
	trc_data.errrc = retcode;
	trc_data.hvdev = hvdev;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_SEARCH_PAIR_HVDEV_TO_CONFIG_REPLI_ERR,
		&trc_data, sizeof(trc_data));
	return (NULL);
}
/*# ****************************************************************************
iobuf(2面分の配列)に指定された管理領域の内容を参照し、アイキャッチ,バージョン,
管理テーブルサイズをチェックし、管理領域として存在するかを判定する。
両面が管理領域有りと判定した場合のみ管理領域有りと判定する。


返り値
 NULL:     管理領域として存在しない
 NULL以外: mngbufで示されたhvr_rplmng構造体配列のうち
	   シーケンス番号の大きい面の配列のポインタ

ロック
 必須条件:      hvdevのhvdev_lock
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 引数hvdevは独自トレース用に使用するため、参照する場合はNULLでないかどうかを
 確認した上で参照すること

*******************************************************************************/
struct hvr_rplmng *hvr_check_valid_rplmng(
	struct hvr_vol_device *hvdev,   /* i : 管理領域を確認するvolの
					 *     hvr_vol_device構造体
					 */
	char *iobuf)			/* i  : 管理領域バッファ(2面分) */
{
	int			i;
	struct hvr_rplmng 	*mng_ptr;	/* 管理領域操作用 */
	struct hvr_t_check_valid_rplmng_err trc_data1;
	
	
	mng_ptr = (struct hvr_rplmng *)iobuf;
	for (i = 0; i < HVR_MNGAREA_NUM; i++) {
		/* アイキャッチ、管理テーブルバージョン、管理テーブル長の確認 */
		if ((strncmp(mng_ptr->header_blk.identifier1,
			     HVR_MNGHEADER_EYECATCH,
			     sizeof(mng_ptr->header_blk.identifier1)) != 0)  ||
		    (strncmp(mng_ptr->header_blk.identifier2,
			     HVR_MNGHEADER_EYECATCH,
			     sizeof(mng_ptr->header_blk.identifier2)) != 0) ||
		    (strncmp(mng_ptr->header_blk.identifier1, 
			     mng_ptr->header_blk.identifier2,
			     sizeof(mng_ptr->header_blk.identifier1)) != 0) ||
		    (mng_ptr->header_blk.mng_version < HVR_MNG_VERSION_0101) ||	/*P1020808*/
		    (mng_ptr->header_blk.mng_version > HVR_MNG_VERSION) ||	/*P1020808*/
		    (mng_ptr->header_blk.table_sector != HVR_TABLE_SECTOR)) {
			/* アイキャッチ、管理テーブルバージョン、管理テーブル長
			 * の何れかが不正なら、リターン
			 */
			trc_data1.hvdev = hvdev;
			strncpy(trc_data1.identifier1, 
			     mng_ptr->header_blk.identifier1,
			     sizeof(mng_ptr->header_blk.identifier1));
			strncpy(trc_data1.identifier2, 
			     mng_ptr->header_blk.identifier2,
			     sizeof(mng_ptr->header_blk.identifier2));
			trc_data1.mng_version = mng_ptr->header_blk.mng_version;
			trc_data1.table_sector = mng_ptr->header_blk.table_sector;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_CHECK_VALID_RPLMNG_ERR,
				&trc_data1, sizeof(trc_data1));
			return (NULL);
		}
		mng_ptr++;
	}

	/* シーケンス番号の大きい管理領域面を返す */
	mng_ptr = (struct hvr_rplmng *)iobuf;
	if (HVR_SEQNO_LEFT_LARGE(mng_ptr->state_blk.seqno,
		(mng_ptr + 1)->state_blk.seqno)) {
		return (mng_ptr);
	} else {
		return (mng_ptr + 1);
	}

}

/*P1021475 begin */
/*******************************************************************************
全てのhvr_vol_device構造体の管理領域を最新に更新する

引数
 clst_stat      i :クラスタ状態

戻り値
 0              正常終了
 RC_DSM_ERR     DSMエラー
 RC_ENOMEM      メモリ領域確保失敗
 RC_EIO         I/Oエラー
 RC_ERROR       エラー

ロック
 必須条件:      無し
 確保解放:      hvdev_lock, cluster_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 本関数ではrplmng_lba（管理領域のLBA）の値を更新する。以下は動作説明。
 管理領域位置(SLOT)とrplmng_lbaの関係:
   SLOT:0     - 管理用先頭管理領域（ディスク全体用）
   SLOT:1以降 - パーティション別管理領域（パーティション構成時のみ）
 
 rplmng_lbaは、hvdevが使用する管理領域のLBA位置を保持する。
 
 本関数でのrplmng_lbaの変化は以下の通り:
   ディスク全体構成: 常にSLOT:0
   パーティション構成: 
     - hvdev作成時: SLOT:0
     - 本関数初回実行後: SLOT:1以降（該当パーティションの管理領域）
     - 本関数二回目以降: 更新なし

*******************************************************************************/
static int hvr_update_all_vol_rplmng(enum hvr_cluster_stat clst_stat)
{
	int			rc;		/* 返り値 */
	int			rc_is_err;	/* rcのエラーフラグ */
	int			index;		/* ループカウンタ(デバイス検索用) */
	int			i;		/* ループカウンタ */
	unsigned long		irq;		/* reg_lockスピンロック用フラグ */
	unsigned long		hvdev_irq;	/* hvdev_lockスピンロック用フラグ */
	struct hvr_base		*base;		/* HVR基本情報 */
	struct hvr_host		*host;		/* 自ホスト情報 */
	struct hvr_connection	*conn;		/* 相手ホストへの接続情報 */
	struct hvr_vol_device	*hvdev;		/* ボリュームデバイス構造体 */
	struct hvr_rplmng	*mngptr;	/* 管理領域チェック後の管理領域アドレス */
	struct hvr_rplmng	*iobufA_ptr;	/* 管理領域IOバッファA面 */
	struct hvr_rplmng	*iobufB_ptr;	/* 管理領域IOバッファB面 */
	char			*iobuf;		/* 管理領域IO用バッファ */
	char			*mngbuf;	/* 管理領域格納用バッファ */
	unsigned int		iobuf_size;	/* 管理領域IO用バッファのサイズ */
	unsigned int		mngbuf_size;	/* 管理領域格納用バッファのサイズ */
	unsigned int		mng_lba;	/* 管理領域のLBA */
	int			part_index;	/* パーティション要素番号 */
	struct hvr_tcp_sendmsg_mng	*ope_mng;	/* TCP送信管理構造体 */
	unsigned int		ope_type;	/* オペレーションタイプ */
	struct hvr_repli_config_update_rplmng_cache_arg config_update_rplmng_cache_arg;
						/* 管理領域キャッシュ同期用引数 */
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_t_ioctl_repli_nomem trc_data1;
	struct hvr_t_ioctl_repli_ioerr trc_data2;
	int			seqno_1;
	int			seqno_2;
	int			pre_seqno;

	rc = 0;
	base = hvr_get_hvr_base();
	
	iobuf_size = (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);
	iobuf = kmalloc(iobuf_size, GFP_KERNEL);
	if (iobuf == NULL) {
		trc_data1.hvdev = NULL;
		trc_data1.line_num = __LINE__;
		trc_data1.rc = RC_ENOMEM;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NOMEM,
			&trc_data1, sizeof(trc_data1));
		return (RC_ENOMEM);
	}
	memset(iobuf, 0, iobuf_size);
	
	/* 擬似デバイスを構成するhvdevを検索する前に
	 * 全てのhvr_vol_device構造体の管理領域を最新に更新する
	 */
	for (index = 0; index < HVR_MAX_VOL_DEV; index++) {
		spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
		hvdev = hvr_dev_reg.hvr_vdev_regs[index];
		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
		if (hvdev == NULL) {
			continue;
		}
		
		dsm_cluster = &base->dsm_table->dsm_cluster;
		rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
		if (rc != 0) {
			kfree(iobuf);
			return (RC_DSM_ERR);
		}
		
		/*パーティションの開始セクタをMB境界に合わせる*/
		mng_lba = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev->dev_id].rplmng_lba;
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
		if (mng_lba == 0) {
			continue;
		}
		
		/* hvr_ioctl_rpl_mng_io発行前にspin_lockはすべて解除する */
		rc = hvr_ioctl_rpl_mng_io(
			hvdev, mng_lba + HVR_RPLMNG_TBL_OFFSET, iobuf,
			iobuf_size, DMA_FROM_DEVICE, 0);
		if (rc != 0) {
			/* TODO:トレース出力 */
				/* 処理は継続する    */
			continue;
		}
		
		/* 読み込んだ管理領域が妥当か確認する */
		spin_lock_irqsave(&(hvdev->hvdev_lock), hvdev_irq);
		
		mngptr = hvr_check_valid_rplmng(hvdev, iobuf);
		if (mngptr == NULL) {
			/* 管理領域の形式が不正のため、有効化されていないと
			 * 判断し、次を処理する
			 */
			spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);
			
			rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
			if (rc != 0) {
				kfree(iobuf);
				return (RC_DSM_ERR);
			}
/*P1020801 begin*/
			/* グローバル面をローカル面にコピーする */
			memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
				&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
				sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
			dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].
				vdev_dsm[hvdev->dev_id].real_dev_status =
					ST_DISABLE;
			/* updateする */
			dsm_cluster->seqno++;
			rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
			if (rc != 0) {
				hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
				kfree(iobuf);
				return (RC_DSM_ERR);
			}
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
			continue;
		}
		if (hvdev->rplmng == NULL) {
			mngbuf_size = sizeof(struct hvr_rplmng);
			mngbuf = kmalloc(mngbuf_size, GFP_KERNEL);
			if (mngbuf == NULL) {
				spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);
				kfree(iobuf);
				trc_data1.hvdev = NULL;
				trc_data1.line_num = __LINE__;
				trc_data1.rc = RC_ENOMEM;
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NOMEM,
					&trc_data1, sizeof(trc_data1));
				return (RC_ENOMEM);
			}
			memset(mngbuf, 0, mngbuf_size);
			hvdev->rplmng = (struct hvr_rplmng *)mngbuf;
		}
		
		memcpy(hvdev->rplmng, mngptr, sizeof(struct hvr_rplmng));
		memset(iobuf, 0, iobuf_size);
		
		/* 管理領域種別がパーティション単位の場合、登録されているか確認する */
		if (hvdev->rplmng->config_blk.device_or_partition == HVR_MNG_KIND_PARTITION) {
/*P1021481 delete */
			/* hvdevのパーティション番号から該当する要素位置(part_index)を検索する。
			 * 
			 * 【二回目以降の動作について】
			 * mng_lba(rplmng_lba)が既にSLOT:1以降を指している場合、
			 * SLOT:1以降の管理領域を読み込むが、SLOT:1以降のpart_no_tbl[]では
			 * 値がすべて0のため、hvdev->partitionがヒットせず
			 * part_index < 0 となり continue する。
			 * その結果、mng_lba(rplmng_lba)は更新されない。
			 * （特記事項の「本関数二回目以降: 更新なし」に該当）
			 */
			part_index = -1;
			for (i = 0; i < HVR_MAX_PART_PER_DEV; i++) {
				if (hvdev->rplmng->config_blk.part_no_tbl[i] == hvdev->partition) {
					part_index = i;
					break;
				}
			}
			/* 管理領域に未登録のパーティション番号の場合、構成対象外 */
			if (part_index < 0) {
				spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);
				continue;
			}

/*P1021481 begin */
			/* 管理用の先頭の管理領域(SLOT:0)のdirty領域と
			 * 差分bitmap領域をクリアする
			 * ※このブロックに到達するのは初回のみのため、
			 *   mng_lbaは必ずSLOT:0を指している
			 */
			spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);
			
			rc = hvr_clear_rplmng_area(
			    hvdev,
			    HVR_CLEAR_DIRTY |
			    HVR_CLEAR_BITMAP |
			    HVR_CLEAR_PAD,
			    mng_lba);
			if (rc != 0) {
				/* 管理領域writeエラー */
				kfree(iobuf);
				trc_data2.hvdev = hvdev;
				trc_data2.line_num = __LINE__;
				trc_data2.rc = RC_EIO;
				trc_data2.io_rc = rc;
				hvr_global_trc(HVR_TRC_MAIN, 
				    HVR_T_IOCTL_REPLI_IOERR,
				    &trc_data2, sizeof(trc_data2));
				return (RC_EIO);
			}
/*P1021481 end */
			spin_lock_irqsave(&(hvdev->hvdev_lock), hvdev_irq);

			/* 管理領域に登録済のパーティション番号の場合
			 * 要素番号と管理領域の先頭オフセットを更新する
			 */
			hvdev->partition_index = part_index;
			mng_lba = mng_lba + (part_index + 1) * HVR_MNG_PARTSIZE_SECTOR;
			
			spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);
			
			/* 計算し直したlbaで管理領域をreadしなおす */
			rc = hvr_ioctl_rpl_mng_io(
				hvdev, mng_lba + HVR_RPLMNG_TBL_OFFSET,
				iobuf, iobuf_size,
				DMA_FROM_DEVICE, 0);
			
			if (rc != 0) {
				/* TODO:トレース出力 */
				/* 処理は継続する    */
				/*P1010621 delete*/
				continue;
			}
			
			spin_lock_irqsave(&(hvdev->hvdev_lock), hvdev_irq);
			
			mngptr = hvr_check_valid_rplmng(hvdev, iobuf);
			if (mngptr == NULL) {
				/* 管理領域の形式が不正のため、有効化されていないと
				 * 判断し、次を処理する
				 */
				spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);
				
				rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
				if (rc != 0) {
					kfree(iobuf);
					return (RC_DSM_ERR);
				}
/*P1020801 begin*/
				/* グローバル面をローカル面にコピーする */
				memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
					&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
					sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
				dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].
					vdev_dsm[hvdev->dev_id].real_dev_status =
						ST_DISABLE;
				/* updateする */
				dsm_cluster->seqno++;
				rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
				if (rc != 0) {
					hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
					kfree(iobuf);
					return (RC_DSM_ERR);
				}
				hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
				continue;
			}
			/* readし直した管理領域で更新する */
			memcpy(hvdev->rplmng, mngptr, sizeof(struct hvr_rplmng));
			memset(iobuf, 0, iobuf_size);
		}
/*P1020808 begin */
		/* 読み込んだ管理領域のバージョンが01-02より古い場合は
		 * dirty領域と差分bitmap領域と予備領域をクリアする。
		 * 01-01以前で作成した管理領域はdirty領域と差分bitmap領域を
		 * 初期化していないため、config時にクリアする */
		if (hvdev->rplmng->header_blk.mng_version < HVR_MNG_VERSION_0102) {
			spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);
			/* dirty領域と差分bitmap領域をクリア */
			rc = hvr_clear_rplmng_area(
				hvdev,
				HVR_CLEAR_DIRTY |
				HVR_CLEAR_BITMAP |
				HVR_CLEAR_PAD,
				mng_lba);
			if (rc != 0) {
				/* 管理領域writeエラー */
				kfree(iobuf);
				trc_data2.hvdev = hvdev;
				trc_data2.line_num = __LINE__;
				trc_data2.rc = RC_EIO;
				trc_data2.io_rc = rc;
				hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_IOCTL_REPLI_IOERR,
					&trc_data2, sizeof(trc_data2));
				return (RC_EIO);
			}
			spin_lock_irqsave(&(hvdev->hvdev_lock), hvdev_irq);
			/* hvdev内の管理テーブルバージョンを本バージョンに変更 */
			hvdev->rplmng->header_blk.mng_version =
				HVR_MNG_VERSION;
			
			/* A,B面のバージョンを書き換え */
			memcpy((struct hvr_rplmng *)iobuf, 
				hvdev->rplmng, sizeof(struct hvr_rplmng));
			
			iobufA_ptr = (struct hvr_rplmng *)iobuf;
			iobufB_ptr = iobufA_ptr;
			iobufB_ptr++;
			memcpy(iobufB_ptr,
				hvdev->rplmng, sizeof(struct hvr_rplmng));
			
			pre_seqno = hvdev->rplmng->state_blk.seqno;
			seqno_1 = pre_seqno + 1;
			seqno_2 = seqno_1 + 1;
			
			if ((seqno_1 % 2) == 0) {
				iobufA_ptr->state_blk.seqno = seqno_1;
				iobufB_ptr->state_blk.seqno = seqno_2;
			} else {
				iobufA_ptr->state_blk.seqno = seqno_2;
				iobufB_ptr->state_blk.seqno = seqno_1;
			}
			
			spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);
			rc = hvr_ioctl_rpl_mng_io(hvdev,
				mng_lba + HVR_RPLMNG_TBL_OFFSET,
				iobuf,
				iobuf_size,
				DMA_TO_DEVICE, 0);
			if (rc != 0) {
				/* 管理領域writeエラー */
				kfree(iobuf);
				trc_data2.hvdev = hvdev;
				trc_data2.line_num = __LINE__;
				trc_data2.rc = RC_EIO;
				trc_data2.io_rc = rc;
				hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_IOCTL_REPLI_IOERR,
					&trc_data2, sizeof(trc_data2));
				return (RC_EIO);
			}
			spin_lock_irqsave(&(hvdev->hvdev_lock), hvdev_irq);
			hvdev->rplmng->state_blk.seqno = seqno_2;
		}
		spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);
/*P1020808 end */
		
/*P1010569 begin */
		/********************************************************************/
		/* 管理領域を別ホストにも送信をして別ホスト上のhvdev->rplmngに設定させる */
		/* Readyの場合のみ実施。Ready(S)の場合はスキップ */
		/********************************************************************/
		if (clst_stat == HVR_CLST_STAT_READY) {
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
			config_update_rplmng_cache_arg.hvdev_id = hvdev->dev_id;
			memcpy(&config_update_rplmng_cache_arg.rplmng,
			    mngptr, sizeof(struct hvr_rplmng));

			ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL,
			    HVR_PKT_STYPE_CONFIG_UPDATE_RPLMNG_CACHE,
			    HVR_PKT_SSTYPE_NONE,
			    HVR_PKT_TYPE_REQ);
			ope_mng = hvr_tcp_create_sendmng(conn,
			    ope_type, &config_update_rplmng_cache_arg,
			    sizeof(struct hvr_repli_config_update_rplmng_cache_arg),
			    hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
			if (IS_ERR(ope_mng)) {
				kfree(iobuf);
				trc_data1.hvdev = NULL;
				trc_data1.line_num = __LINE__;
				trc_data1.rc = RC_ENOMEM;
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NOMEM,
				    &trc_data1, sizeof(trc_data1));
				return (RC_ENOMEM);
			}
/*P1020892 end*/
			rc_is_err = hvr_tcp_send_operation_wait(ope_mng);

			switch (rc_is_err) {
			case 0:
				if (ope_mng->result == 0) {
					rc = 0;
				} else {
					rc = RC_EIO;
				}
				break;
			case -ENOMEM:
				rc  = RC_ENOMEM;
				break;
			default:
				rc  = RC_ERROR;
				break;
			}
			hvr_tcp_destroy_sendmng(ope_mng);

			if (rc != 0) {
				pr_err("create remote config update cache err.\n");
				kfree(iobuf);
				return (rc);
			}
		}
/*P1010569 end */
		/***********************************************/
		/* hvdevの共有メモリ領域の管理領域LBAの情報を更新 */
		/***********************************************/
		rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
		if (rc != 0) {
			kfree(iobuf);
			return (RC_DSM_ERR);
		}
/*P1020801 begin*/
		/* グローバル面をローカル面にコピーする */
		memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
			&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
			sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
		
		dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].
			vdev_dsm[hvdev->dev_id].real_dev_status =
				ST_FREE;
		dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].
			vdev_dsm[hvdev->dev_id].rplmng_lba = mng_lba;
		
		/* updateする */
		dsm_cluster->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
			kfree(iobuf);
			return (RC_DSM_ERR);
		}
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
	}

	kfree(iobuf);
	return 0;
}
/*P1021475 end */

/*# ****************************************************************************
hvdevの管理領域を読み込んでレプリケーション用管理領域を構成する
本関数はhvr_ioctl_repli_config()から呼び出される。

返り値
 0:             正常終了
 RC_ENOMEM      メモリ領域確保失敗
 RC_ERROR       リモート側擬似デバイス構成失敗

ロック
 必須条件:      無し
 確保解放:      hvdev(実ボリューム)のhvdev_lock, base_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し

*******************************************************************************/
int hvr_config_rpl_device_all_nolock(void)
{
	int			rc;		/* 返り値 */
	int			index;
	int			config_count;
	int			list_count;
	int			size;
	unsigned long		irq;		/* スピンロック用フラグ */
	unsigned long		hvdev_irq;
	unsigned long		hrdev_irq;
/*P1021501 delete */
	struct hvr_vol_device	*hvdev;
	struct hvr_vol_device	*pair_hvdev;
	struct hvr_rpl_device	*hrdev;
	struct hvr_config_hvdev_list	*list_buf;
	struct hvr_config_hvdev_list	*save_buf;
/*P1021501 delete */
	struct hvr_base			*base;
	struct hvr_connection		*conn;
	struct hvr_host			*host;
/*P1021501 delete */
	struct hvr_repli_config_single_arg	config_single_arg;
	int				i;
	int 				rc_is_err;	/* 返り値 P0000008*/
/*P1021501 delete */

	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;

	struct hvr_dsm_rdev		*dsm_rdev;
	struct hvr_dsm_cluster		*dsm_cluster;
	enum hvr_cluster_stat		clst_stat;	/* クラスタ状態 *//*P1021411*/
	int				dsm_host_id;

	struct hvr_t_ioctl_repli_nomem trc_data1;
/*P1021501 delete */
	int				rpl_vol_id;		/*P1010560*/
	
/*P1021501 delete */
	struct hvr_vol_device	*active_mng_hvdev;		/*P1021191*/

	int			found_self;			/* ボリュームIDが管理テーブルに登録されているかのフラグ *//*P1021475*/
	int			valid_vol_count;		/* 管理テーブルに登録されている有効なボリューム数 *//*P1021475*/
	int			j;				/* ループカウンタ *//*P1021475*/
	struct hvr_vol_device	*check_hvdev;			/* 管理テーブルチェック用hvdev構造体 *//*P1021475*/

	
	rc = 0;
	config_count = 0;
/*P1021501 delete */
	list_count = 0;
	base = hvr_get_hvr_base();
	rpl_vol_id = 0;						/*P1010560*/
	
/*P1021411 begin */
	/* クラスタ状態を取得 */
	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		return (RC_DSM_ERR);
	}
	clst_stat = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
/*P1021411 end */
	
	/**********************************************************************/
	/* ph.0ではconfigはprimaryで実行される前提とする(運用でガード)        */
	/* primaryが判断し全ホストに構成を要求する                            */
	/**********************************************************************/

	/* 擬似デバイスを構成するvolのhvdev構造体アドレスを
	 * 格納する領域を確保
	 */
	size = (sizeof(struct hvr_config_hvdev_list) * HVR_MAX_VOL_DEV);
	list_buf  = (struct hvr_config_hvdev_list *)vmalloc(size);
	if (list_buf == NULL) {
		trc_data1.hvdev = NULL;
		trc_data1.line_num = __LINE__;
		trc_data1.rc = RC_ENOMEM;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NOMEM,
			&trc_data1, sizeof(trc_data1));
		return (RC_ENOMEM);
	}
	
	save_buf = list_buf;
	
/*P1021501 delete */
	memset(list_buf, 0, size);
/*P1021501 delete */
	
/*P1021475 begin */
	/* 擬似デバイスを構成するhvdevを検索する前に
	 * 全てのhvr_vol_device構造体の管理領域を最新に更新する
	 */
	rc = hvr_update_all_vol_rplmng(clst_stat);
	if (rc != 0) {
/*P1021501 delete */
		vfree(save_buf);
		return rc;
	}
/*P1021475 end */

	/* 全てのhvr_vol_device構造体に対して管理領域の情報から
	 * 擬似デバイスのペアとなるhvr_vol_device構造体を探しリストを作成する
	 */
	for (index = 0; index < HVR_MAX_VOL_DEV; index++) {
		spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
		hvdev = hvr_dev_reg.hvr_vdev_regs[index];
		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
		if (hvdev == NULL) {
			continue;
		}

		if (hvdev->rplmng == NULL) {			    /*P1010560*/
			continue;				    /*P1010560*/
		}						    /*P1010560*/
		
		spin_lock_irqsave(&(hvdev->hvdev_lock), hvdev_irq);
		
		/* 既に擬似デバイスでhvdevとペアとなるhvdev構造体を検索する */
		if (hvdev->repli_cfg_checked == 1) {
			spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);
			continue;
		}
		/* 擬似デバイスでhvdevとペアとなるhvdev構造体を検索する */
		pair_hvdev = hvr_search_pair_hvdev_to_config_repli(
				hvdev, &config_count, HVR_CONFIG);	/*P1021475*//*P1021501*/
	
/*P1010560 begin*/
		/* hvdevが擬似デバイスの0,1どちらに登録されているか検索する */
		for (i = 0; i < HVR_MAX_CONNECTION; i++) {
			if (strncmp(hvdev->rplmng->config_blk.host_vol_name[i].vol_id,
				hvdev->serial_number,
				HVR_MAX_VOLUME_ID + 1) == 0) {
				rpl_vol_id = i;
				break;
			}
		}
/*P1010560 end*/
		if (pair_hvdev != NULL) {
			/* 返り値がNULL以外=
			 * ペアとなるhvr_vol_deviceが見つかった
			 */
/*P1010560 begin*/
			/* 0に登録されているhvdevをhvdev1、
			 * 1に登録されているhvdevをhvdev2に設定 */
			if (rpl_vol_id == 0) {
				list_buf->hvdev1 = hvdev;
				list_buf->hvdev2 = pair_hvdev;
			}
			if (rpl_vol_id == 1) {
				list_buf->hvdev1 = pair_hvdev;
				list_buf->hvdev2 = hvdev;
			}
/*P1010560 end*/
			hvdev->repli_cfg_checked = 1;
			pair_hvdev->repli_cfg_checked = 1;
		} else if (config_count == 1) {
			/* 返り値がNULLでconfig_countが1
			 * =ペアとなるhvr_vol_deviceが見つからなかった
			 */
/*P1010560 begin*/
			if (rpl_vol_id == 0) {
				list_buf->hvdev1  = hvdev;
				list_buf->hvdev2 = NULL;
			}
			if (rpl_vol_id == 1) {
				list_buf->hvdev1  = NULL;
				list_buf->hvdev2 = hvdev;
			}
/*P1010560 end*/
			hvdev->repli_cfg_checked = 1;
		} else {
			hvdev->repli_cfg_checked = 1;		/*P1010685*/
			/* 上記以外は擬似デバイスを構成しない */
			spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);
			continue;
		}
		spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);
		
		/* hvr_config_hvdev_list構造体分、アドレスを更新 */
		list_buf = list_buf + 1;
		
		/* 登録した擬似デバイス数を更新 */
		list_count++;
	}
	
/*P1010118 begin*/
	/* 一覧を作成し終えたら、構成チェック済みフラグをリセットする */
	for (index = 0; index < HVR_MAX_VOL_DEV; index++) {
		spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
		hvdev = hvr_dev_reg.hvr_vdev_regs[index];
		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
		if (hvdev == NULL) {
			continue;
		}
		spin_lock_irqsave(&(hvdev->hvdev_lock), hvdev_irq);
		hvdev->repli_cfg_checked = 0;
		spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);
	}
/*P1010118 end*/
	
	/* レプリケーション用擬似デバイスの構成を要求                    */
	/*! 1vol構成であればpair_hvdevはNULL                             */
	/*! 2vol構成であればhvdev、pair_hvdevの両方にhvdevアドレスを格納 */
	list_buf = save_buf;
	for (index = 0; index < list_count; index++) {
		/* 擬似デバイスを構成するペアの配列から1ペアを取得する */
//		list_buf = &save_buf[index];			    /*P0000033*/
		
		/* ローカルに対して擬似デバイス構成を要求 */
		hrdev = hvr_config_rpl_device(list_buf->hvdev1,		/*P1010560*/
					      list_buf->hvdev2);	/*P1010560*/
		
		/* ph.0ではhvdevのidはローカルとリモートで一致している前提(運用ガード) */
		/* ph.0では定義ファイルは全ホスト同じ前提のため、このままとする        */
		/* ph.1ではローカルとリモートで不一致でも対応できるようにしたい        */
		/* リモートに対して擬似デバイス構成を要求 */
		/* ph0はsecondaryしかない前提でsecへconfig要求出す */
		/* Readyの場合のみ実施。Ready(S)の場合はスキップ */
		if ((hrdev != NULL) && (clst_stat == HVR_CLST_STAT_READY)) {	/*P1021411*/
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
			
/*P1010114 begin */
			/* ioctl用の構造体をゼロクリアする */
			memset(&config_single_arg, 0, 
				sizeof(struct hvr_repli_config_single_arg));
/*P1010114 end */
/*P1010560 begin*/
			if (list_buf->hvdev1 != NULL) {
				strncpy(config_single_arg.alias1, 
					list_buf->hvdev1->alias, 
					HVR_MAX_ALIASNAME);
				memcpy(&config_single_arg.rplmng1,
				       list_buf->hvdev1->rplmng,
				       sizeof(struct hvr_rplmng));
			} else {
				memset(config_single_arg.alias1, 0,
					 HVR_MAX_ALIASNAME);
			}

			if (list_buf->hvdev2 != NULL) {
				strncpy(config_single_arg.alias2, 
					list_buf->hvdev2->alias, 
					HVR_MAX_ALIASNAME);
				memcpy(&config_single_arg.rplmng2,
				       list_buf->hvdev2->rplmng,
				       sizeof(struct hvr_rplmng));
/*P1010560 end*/
			} else {
				memset(config_single_arg.alias2, 0,
					 HVR_MAX_ALIASNAME);
			}
			spin_lock_irqsave(&(hrdev->hrdev_lock), hrdev_irq);
			strncpy(config_single_arg.rpl_name, 
				hrdev->devname, 
				HVR_MAX_REPLI_DEVICENAME);
			config_single_arg.rdev_id = hrdev->id;
			spin_unlock_irqrestore(&(hrdev->hrdev_lock), hrdev_irq);
			
			ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL,
					HVR_PKT_STYPE_CONFIG,
					HVR_PKT_SSTYPE_NONE,
					HVR_PKT_TYPE_REQ);
			ope_mng = hvr_tcp_create_sendmng(conn, 
					ope_type, &config_single_arg,
					sizeof(struct hvr_repli_config_single_arg),
					hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
			if (IS_ERR(ope_mng)) {
/*P1021501 delete */
				vfree(save_buf);
				trc_data1.hvdev = NULL;
				trc_data1.line_num = __LINE__;
				trc_data1.rc = RC_ENOMEM;
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NOMEM,
					&trc_data1, sizeof(trc_data1));
				return (RC_ENOMEM);
			}
/*P1020892 end*/
			rc_is_err = hvr_tcp_send_operation_wait(ope_mng);
			
/*P0000008 begin */
			switch (rc_is_err) {
			case 0:
				if (ope_mng->result == 0) {
					rc = 0;
				} else {
					rc = RC_EIO;
				}
				break;
			case -ENOMEM:
				rc  = RC_ENOMEM;
				break;
			default:
				rc  = RC_ERROR;
				break;
			}
			hvr_tcp_destroy_sendmng(ope_mng);			

			if (rc != 0) {
/*P0000008 end */
				pr_err("create remote config err\n");
				
				/* リターン情報の設定 */
/*P1021501 delete */
				vfree(save_buf);
				return (rc);			/*P0000008*/
			}
		}
		/*! 構成できないケースもありそうなので、エラー判定はしない */
		if (hrdev != NULL) {
			/* rpl_dev_lock(write) */
			dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
			rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
			if (rc != 0) {
/*P1021501 delete */
				vfree(save_buf);
				return (RC_DSM_ERR);
			}
			dsm_host_id = hvr_get_dsm_host_by_hostname(
					base->self_host.hostname, 
					hrdev->id);
			if (dsm_host_id == -1) {
				hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
/*P1021501 delete */
				vfree(save_buf);
				return (RC_DSM_ERR);
			}
/*P1020801 begin*/
			/* グローバル面をローカル面にコピーする */
			memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
				&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
				sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
			hvdev = list_buf->hvdev1;		/*P1010560*/
			pair_hvdev = list_buf->hvdev2;		/*P1010560*/

/*P1021191 begin*/
			/*
			 * seqno が最新の方が有効としてそちらの管理領域を採用し、メモリ領域に設定する。
			 * (両方のreal_dev_statusを別々の管理領域から取得すると矛盾した組み合わせになる可能性がある。)
			 * 有効な管理領域を1つ選び、そのstate_blk全体を採用する。
			 */
			if (hvdev != NULL && pair_hvdev != NULL) {
				/* 両方存在する場合はseqnoの大きい方を選ぶ */
				if (HVR_SEQNO_LEFT_LARGE(pair_hvdev->rplmng->state_blk.seqno,
				    hvdev->rplmng->state_blk.seqno)) {
					active_mng_hvdev = pair_hvdev;
				} else {
					active_mng_hvdev = hvdev;
				}
			} else if (hvdev != NULL) {
				/* hvdevのみ存在
				 *（EBS2障害等でpair_hvdevがNULLの場合）
				 */
				active_mng_hvdev = hvdev;
			} else if (pair_hvdev != NULL) {
				/* pair_hvdevのみ存在
				 *（EBS1障害等でhvdevがNULLの場合）
				 */
				active_mng_hvdev = pair_hvdev;	/*P1021487*/
			} else {
				/* 両方NULL。存在しない */
				active_mng_hvdev = NULL;	/*P1021487*/
			}
			
			if (active_mng_hvdev != NULL) {
				dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_status =
					active_mng_hvdev->rplmng->state_blk.rpl_status;
				dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[0] =
					active_mng_hvdev->rplmng->state_blk.real_dev_status[0];
				dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[1] =
					active_mng_hvdev->rplmng->state_blk.real_dev_status[1];
				dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].all_data_unmatch_flag =
					active_mng_hvdev->rplmng->state_blk.all_data_unmatch_flag;
			}
/*P1021191 end*/

/*P1021475 begin */
			/* rpl_countの計算 */
			found_self = 0;
			valid_vol_count = 0;

			/* hvdevまたはpair_hvdevのボリュームID(serial_number)が
			 * 管理テーブル(config_blk.host_vol_name[].vol_id)に登録されて
			 * いるかをチェックする。
			 * - 登録されている場合(found_self == 1): ボリュームが複製されていない
			 * - 登録されていない場合(found_self == 0): 複製先ボリューム
			 */
			check_hvdev = NULL;
			if (hvdev != NULL) {
				check_hvdev = hvdev;
			} else {
				check_hvdev = pair_hvdev;
			}
			if (check_hvdev != NULL && check_hvdev->rplmng != NULL) {
				for (j = 0; j < HVR_MAX_CONNECTION; j++) {
					if (strncmp(check_hvdev->serial_number,
						    check_hvdev->rplmng->config_blk.host_vol_name[j].vol_id,
						    HVR_MAX_VOLUME_ID) == 0) {
						found_self = 1;
						break;
					}
				}
			}

			if (found_self == 0) {
				/* 複製先ボリュームのみの場合: 実際に存在するボリューム数
				 * (例: 大阪1AZでは複製先ボリュームのみ1つでrpl_count = 1)
				 */
				dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_count = 0;
				if (hvdev != NULL) {
					dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_count++;
				}
				if (pair_hvdev != NULL) {
					dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_count++;
				}
			} else {
				/* ボリュームが複製されていない場合:
				 * 管理テーブルに登録されている有効なボリューム数
				 * (例: 東京1AZでは2vol構成だとrpl_count = 2)
				 */
				for (j = 0; j < HVR_MAX_CONNECTION; j++) {
					if (check_hvdev->rplmng->config_blk.host_vol_name[j].vol_id[0] != '\0') {
						valid_vol_count++;
					}
				}
				dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_count = valid_vol_count;
			}
/*P1021475 end */

			if (hvdev != NULL) {
				spin_lock_irqsave(&(hvdev->hvdev_lock), hvdev_irq);
				/* ボリューム(local)の設定 */
				hvdev = list_buf->hvdev1;	/*P1010560*/
				hvdev->hrdev = hrdev;

				/* 擬似デバイスの設定 */
//				hrdev->rinfo.real_dev_status[0] = hvdev->rplmng->state_blk.real_dev_status[0];
/*P1021191 begin*/
				if (active_mng_hvdev != NULL) {
					hrdev->rinfo.nocopy_create_flag =
						active_mng_hvdev->rplmng->state_blk.nocopy_create_flag;
				}
/*P1021191 end*/
//				hrdev->rinfo.rpl_status = hvdev->rplmng->state_blk.rpl_status;

/*P1021191 delete*/
/*P1021475 delete */
				spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);

				/* NVMeデバイスの設定 */	/*P1021245*/
				hvr_set_hrdev_to_hndev(hrdev, hvdev->hndev);	/*P1021245*/
			}
			if (pair_hvdev != NULL) {
				spin_lock_irqsave(&(pair_hvdev->hvdev_lock), hvdev_irq);
				/* ボリューム(remote)の設定 */
				pair_hvdev = list_buf->hvdev2;	/*P1010560*/
				pair_hvdev->hrdev = hrdev;

				/* 擬似デバイスの設定 */
//				hrdev->rinfo.real_dev_status[1] = pair_hvdev->rplmng->state_blk.real_dev_status[1];
/*P1021191 delete*/
/*P1021475 delete */
				spin_unlock_irqrestore(&(pair_hvdev->hvdev_lock), hvdev_irq);

				/* NVMeデバイスの設定 */	/*P1021245*/
				hvr_set_hrdev_to_hndev(hrdev, pair_hvdev->hndev);	/*P1021245*/
			}
//			hrdev->rinfo.activity = HVR_RPL_ACT_OFFLINE;
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rdev_each_host[dsm_host_id].activity =
				HVR_RPL_ACT_OFFLINE;

			strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].devname,
				hrdev->devname,			/*P1021411*/
				HVR_MAX_REPLI_DEVICENAME);

			/* updateする */
			dsm_rdev->seqno++;
			rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
			if (rc != 0) {
				hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
/*P1021501 delete */
				vfree(save_buf);			/*P1010652*/
				return (RC_DSM_ERR);
			}
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		}
		list_buf = list_buf + 1;
	}

/*P1021501 delete */
	if (save_buf != NULL) {
		vfree(save_buf);
	}
	return (0);
}

/*P1010438 begin*/
/*# ****************************************************************************
指定されたsysfsのファイルから、デバイス情報を取得し、
文字列として安全に取り扱えるように加工をする
  * NULL文字終端無し          ->  NULL文字終端する
  * 末尾に空白文字(' ',\n等)  -> 末尾空白を除去する
  * 文字列中に' 'を含む       -> '_'に置換する。

返り値
 0:     成功
 1:	読込失敗

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 NULL文字終端分も含んだバッファとバッファサイズを指定すること
*******************************************************************************/
int hvr_read_volume_info_from_sysfs(char *path, char *str, ssize_t size)
{
	int	ret;
	int	i;
	int	len;
	char	*buf;
	size_t	file_size;


	buf = NULL;
	/* sysfsからのreadではsize-1でNULL文字終端分は空ける */
	ret = hvr_kernel_read_file_from_path(path, 0,
			(void *)&buf, size-1, &file_size,
			READING_POLICY);
	if (ret < 0) {
		return 1;
	}
	memcpy(str, buf, ret);
	str[size-1] = '\0';
	vfree(buf);

	/* 末尾の各種空白文字を除去 */
	for (i = ret-1; i >= 0; i--) {
		if (isspace(str[i]) == 0) {
			break;
		}
		str[i] = '\0';
	}

	/* 文字中の' 'を'_'に変換 */
	len = strnlen(str, size);
	for (i = 0; i < len; i++) {
		if (str[i] == ' ') {
			str[i] = '_';
		}
	}
	return 0;
}

/*# ****************************************************************************
hvr_device_find_child()のコールバック
gendisk構造体を取得し、model,serialが一致するか確認する

返り値
 0:     一致しない
 1:	一致する

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
*******************************************************************************/
int hvr_find_disk_callback(struct device *dev, void *data)
{
	int			ret;
	char			model_str[HVR_MAX_MODELNANE+1];
	char			serial_str[HVR_MAX_VOLUME_ID+1];
	char			path[PATH_MAX];
	struct gendisk			*gd;
	struct hvr_nvme_match_data	*match_data;
	
	
	match_data = (struct hvr_nvme_match_data *)data;

	/* kobj.nameがnvmeXnYであるかをチェックする */
	if (strncmp(dev->kobj.name, "nvme", 4) != 0) {
		return 0;
	}
	if (strchr(dev->kobj.name + 4 , 'n') == NULL) {
		return 0;
	}
	
	/* gendisk構造体を取得する */
	gd = dev_to_disk(dev);
	if (gd == NULL) {
		return 0;
	}

	/* 取得したgendiskがnvmeXnYであるかをチェックする */
	if (strncmp(gd->disk_name, "nvme", 4) != 0) {
		return 0;
	}
	if (strchr(gd->disk_name + 4 , 'n') == NULL) {
		return 0;
	}

	/* model名を取得し比較 */
	snprintf(path, sizeof(path),
		"/sys/class/block/%s/device/model", gd->disk_name);
	ret = hvr_read_volume_info_from_sysfs(
		path, model_str, sizeof(model_str));
	if (ret != 0) {
		return 0;
	}
	if (strncmp(model_str, 
		    match_data->model,
		    sizeof(model_str)) != 0) {
		return 0;
	}
	/* serial(volume_id)を取得し比較 */
	snprintf(path, sizeof(path),
		"/sys/class/block/%s/device/serial", gd->disk_name);
	ret = hvr_read_volume_info_from_sysfs(
		path, serial_str, sizeof(serial_str));
	if (ret != 0) {
		return 0;
	}
	if (strncmp(serial_str, 
		    match_data->serial,
		    sizeof(serial_str)) != 0) {
		return 0;
	}
	
	/* model,serialの両方が一致した場合は、デバイス名を格納 */
	snprintf(match_data->dev_name,
		sizeof(match_data->dev_name),
		"%s",
		gd->disk_name);

	return 1;
}

/*# ****************************************************************************
pci_get_classで取得した構造体からnvmeXnYのgendisk構造体を探す
nvmeXnYではなかった場合、子デバイスを探す。

返り値
 0:     一致しない
 1:	一致する

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
*******************************************************************************/
int hvr_find_child_dev(struct device *dev, void *data)
{
	struct hvr_nvme_match_data *match_data;
	
	match_data = (struct hvr_nvme_match_data *)data;
	
	if (hvr_device_find_child(dev,
				data,
				hvr_find_disk_callback)) {
		return 1;
	}
	return hvr_device_for_each_child(dev, data, hvr_find_child_dev);
}


/*# ****************************************************************************
共有メモリの情報でvdev構造体を作成する

返り値
 vdev_ptr:    作成したポインタ
 NULL:  作成しない

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 typeの更新対策:
 本関数には、自ホストに接続されていないEBSの場合に、
 「相手側に接続されている(type=REMOTE)」と決めつける不良がある。
 (どちらにも接続されていない場合を考慮していない)
 次バージョンにて修正予定。
 以下のような初回の構成時と、二回目の結果が変わるケースだけ、
 OSパニックに至る社外事故があったため対策済み。(F#1886参照)
 - 自ホストに接続(LOCAL)で作成された後にEBSをデタッチして、
   本関数を再実行して「相手に接続されている(REMOTE)」に変更。
 - 相手ホストに接続(REMOTE)で誤設定された後にEBSをアタッチして、
   本関数を再実行して「自分に接続されている(LOCAL)」に変更。
*******************************************************************************/
struct hvr_vol_device *hvr_vdev_create(
	int vdev_id,
	struct hvr_blkdev_timeout_ctrl *timeout_ctrl)	/* i/o: タイムアウト適応制御 *//*P1021520*/
{
	int	rc;
	
	struct hvr_vol_device		*vdev_ptr;
	struct hvr_base			*base;
	struct hvr_dsm_cluster		*dsm_cluster;
	struct	pci_dev			*pdev;
	struct hvr_nvme_match_data	match_data;
	char	nvme_device_filepath[PATH_MAX];
	int	type;
	int	found;
	
	struct hvr_t_config_vdev_all_err trc_data;
	
	memset((void *)&trc_data, 0, sizeof(trc_data));
	found = 0;
	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;

	if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_ids[vdev_id] ==
			HVR_DEV_ID_IN_USE) {
		strncpy(match_data.model,
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
				vdev_dsm[vdev_id].model_name,
			HVR_MAX_MODELNANE);
		match_data.model[HVR_MAX_MODELNANE] = '\0';
		strncpy(match_data.serial,
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
				vdev_dsm[vdev_id].serial_number,
			HVR_MAX_VOLUME_ID);
		match_data.serial[HVR_MAX_VOLUME_ID] = '\0';
	} else {
		return NULL;
	}
		
	pdev = NULL;
	memset(&match_data.dev_name,
		0,
		sizeof(match_data.dev_name));

	found = 0;
	/* model_nameとserial_numberに一致するNVMeのデバイスを探す */
	while ((pdev = pci_get_class(PCI_CLASS_STORAGE_EXPRESS, pdev)) != NULL) {
		rc = hvr_find_child_dev(&pdev->dev,&match_data);
		if(rc == 1) {
			found = 1;
			break;
		}
	}
		
	/* 見つかったらlocal,見つからないものはremote */
	if (found == 0) {
		type = HVR_VOL_TYPE_REMOTE;
	} else {
		type = HVR_VOL_TYPE_LOCAL;
		snprintf(nvme_device_filepath,
			sizeof(nvme_device_filepath),
			"%s%s",
			HVR_VOLUME_PARENT_DIR,
			match_data.dev_name);
	}

	if (type == HVR_VOL_TYPE_LOCAL) {
		vdev_ptr = hvr_register_vol_device(HVR_VOL_TYPE_LOCAL,
			nvme_device_filepath,
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vdev_id].model_name,
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vdev_id].serial_number,
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vdev_id].partition,
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vdev_id].alias,
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vdev_id].vdev_id,
			timeout_ctrl);				/*P1021520*/
		if (IS_ERR_OR_NULL(vdev_ptr) == 0) {		    /*P1010687*/
			/* typeの更新対策。詳細は特記事項参照 */
			if (vdev_ptr->type == HVR_VOL_TYPE_NONE) {	/*P1021575*/
				vdev_ptr->type = HVR_VOL_TYPE_LOCAL;	/*P1021575*/
			}						/*P1021575*/
		}
	} else {
		vdev_ptr = hvr_register_vol_device(HVR_VOL_TYPE_REMOTE,
			NULL,
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vdev_id].model_name,
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vdev_id].serial_number,
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vdev_id].partition,
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vdev_id].alias,
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vdev_id].vdev_id,
			timeout_ctrl);				/*P1021520*/
		if (IS_ERR_OR_NULL(vdev_ptr) == 0) {		    /*P1010687*/
			/* typeの更新対策。詳細は特記事項参照 */
			if (vdev_ptr->type == HVR_VOL_TYPE_NONE) {	/*P1021575*/
				vdev_ptr->type = HVR_VOL_TYPE_REMOTE;	/*P1021575*/
			}						/*P1021575*/
		}
	}
/*P1020839 begin*/
	if (IS_ERR_OR_NULL(vdev_ptr) == 0) {
		return vdev_ptr;
	} else {
		return NULL;
	}
/*P1020839 end*/
}


/*# ****************************************************************************
vdev構造体を作成する

返り値
 0:     	正常終了
 0以外:		作成失敗				P1020936

ロック
 必須条件:      無し
 確保解放:      cluster_lock(write)
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 is_reconnect=1の場合、DSM更新をスキップする。
 再接続時は接続元ホストの後処理でDSMを同期するため。
*******************************************************************************/
int hvr_config_vdev_all(
	int is_reconnect)	/* 再接続フラグ(1:再接続, 0:非再接続) */	/*P1021314*/
{
	int	rc;
	int	i;
	
	struct hvr_base			*base;
	struct hvr_dsm_cluster		*dsm_cluster;
	struct hvr_vol_device		*vdev_ptr;
	struct hvr_t_config_vdev_all_err trc_data;
	
	/* タイムアウト適応制御用のローカル変数 */
	struct hvr_blkdev_timeout_ctrl timeout_ctrl;		/*P1021520*/
	
	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;
	
	memset((void *)&trc_data, 0, sizeof(trc_data));
	
	/* タイムアウト制御の初期化 */
	timeout_ctrl.timeout_count = 0;				/*P1021520*/
	timeout_ctrl.current_timeout_ms = HVR_BLKDEV_GET_LONG_TIMEOUT_MS;	/*P1021520*/
	
	/* cluster_lock(write) */
	rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		return RC_DSM_ERR;		/*P1020936*/
	}
	
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
		&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
	
	/* 共有メモリで使用中のものの、model,serialに一致するボリュームが
	 * 接続されているかチェックし、local,remoteを決定してhvdevを作成する */
	for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
		vdev_ptr = hvr_vdev_create(i, &timeout_ctrl);	/*P1021520*/
		
		if (vdev_ptr == NULL) {
			continue;
		}
	}
	
	/* 再接続時はDSM更新をスキップする
	 * 接続元ホストの再接続の後処理で
	 * 接続元ホストのDSMを接続先ホストに同期する
	 */
	if (is_reconnect == 0) {				/*P1021314*/
		/* updateする */
		dsm_cluster->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
			trc_data.line_num = __LINE__;
			trc_data.rc = rc;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_CONFIG_VDEV_ALL_ERR,
			    &trc_data, sizeof(trc_data));
			return RC_DSM_ERR;			/*P1020936*/
		}
	}							/*P1021314*/
	hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
	
	return 0;
}
/*P1010438 end*/

/*# ****************************************************************************
hvdevの管理領域を読み込んでレプリケーション用管理領域を構成する
本関数はhvr_ioctl_repli_config()から呼び出される。

返り値
 0:     	正常終了
 -ENOMEM:	メモリ確保失敗

ロック
 必須条件:      無し
 確保解放:      hvdev(実ボリューム)のhvdev_lock, base_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し

*******************************************************************************/
int hvr_config_rpl_device_all(void)
{
	int			rc;		/* 返り値 */


	/**********************************************************************/
	/* 管理領域を読んでから構成が完了するまでロックでガードする必要がある */
	/* ただし、ph0では排他しない(運用でガード)                            */
	/* ph.1では構成ロックで排他が必要                                     */
	/**********************************************************************/
	rc = 0;
	rc = hvr_config_rpl_device_all_nolock();

	return (rc);

}

/*P1021203 begin*/
/*# ****************************************************************************
ホスト再接続時(reconnect)のDSM同期処理
成功した擬似デバイスのdsm_rdevを同期した後、dsm_clusterを同期する

返り値
 0:	正常終了
 負値:	異常終了

ロック
 必須条件:	無し
 確保解放:	rpl_dev_lock(write), cluster_lock(write)
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
int hvr_reconnect_sync_dsm(
	const int *success_rdev_ids,	/* i : 作成成功した擬似デバイスIDの配列 */
	int success_count)	/* i : 成功した擬似デバイス数 */
{
	int			rc;		/* 返り値 */
	int			i;		/* ループカウンタ */
	int			rdev_id;	/* 擬似デバイスID */
	struct hvr_base		*base;		/* HVR基本情報 */
	struct hvr_dsm_cluster	*dsm_cluster;	/* DSMクラスタ情報 */
	struct hvr_dsm_rdev	*dsm_rdev;	/* DSM擬似デバイス情報 */
	struct hvr_t_ioctl_repli_reconnect_config_err	trc_err;
						/* トレース用 */

	rc = 0;
	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;

	/* 成功した擬似デバイスのdsm_rdevを同期 */
	for (i = 0; i < success_count; i++) {
		rdev_id = success_rdev_ids[i];
		dsm_rdev = &base->dsm_table->dsm_rdev[rdev_id];

		rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
		if (rc != 0) {
			trc_err.line_num = __LINE__;
			trc_err.rc = rc;
			hvr_global_trc(HVR_TRC_MAIN,
			    HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_ERR,
			    &trc_err, sizeof(trc_err));
			return rc;
		}

		/* 接続元ホストのグローバル面をローカル面にコピーして同期 */
		memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL],
		    &dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL],
		    sizeof(struct hvr_dsm_rdev_entry));

		dsm_rdev->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);

		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

		if (rc != 0) {
			trc_err.line_num = __LINE__;
			trc_err.rc = rc;
			hvr_global_trc(HVR_TRC_MAIN,
			    HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_ERR,
			    &trc_err, sizeof(trc_err));
			return rc;
		}
	}

	/* dsm_clusterの同期 */
	rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		trc_err.line_num = __LINE__;
		trc_err.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
		    HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_ERR,
		    &trc_err, sizeof(trc_err));
		return rc;
	}

	/* 接続元ホストのグローバル面をローカル面にコピーして同期 */
	memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL],
	    &dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL],
	    sizeof(struct hvr_dsm_cluster_entry));

	dsm_cluster->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);

	hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);

	if (rc != 0) {
		trc_err.line_num = __LINE__;
		trc_err.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
		    HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_ERR,
		    &trc_err, sizeof(trc_err));
		return rc;
	}

	return 0;
}

/*# ****************************************************************************
再接続オペレーションにおける相手ホストへの擬似デバイス構成指示
以下の処理を行う:
1. 相手ホストのvdev構成（相手ホストに対してvdev作成要求を送信する）
2. 接続ホストのDSM上の擬似デバイス情報（管理領域キャッシュ）の同期
3. 相手ホストへ擬似デバイス(hrdev)の作成指示
4. 接続元ホストから相手ホストへのDSM同期処理

返り値
 0:	正常終了

ロック
 必須条件:	無し
 確保解放:	reg_lock, hvdev_lock, hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 - ioctlの実行結果は、karg->rcにより判定すること
 - rdevが一つも存在しない場合でも処理を継続する
   相手ホストへのvdev作成要求のみが実行され、他の処理はスキップされる
   相手ホストへのvdev作成要求を実行することで、
   再接続後にcreateオペレーションから擬似デバイスを構成可能な状態にする
 - 相手ホストでのrdev作成に失敗した場合でも処理を継続し、次のrdevの作成を試みる
 - エラーが発生した場合は最初のエラーをkarg->rcに設定して返却する

*******************************************************************************/
int hvr_repli_reconnect_config_main(
	struct hvr_repli_config_arg *karg)	/* i : ioctlの引数(カーネル空間) */
{
	int			rc;		/* 返り値 */
	int			i;		/* ループカウンタ(接続検索用) */
	int			index;		/* ループカウンタ(デバイス検索用) */
	int			retcode;	/* TCP送信の戻り値 */
	int			j;		/* ループカウンタ(ペア検索用) *//*P1021475*/
	int			config_count;	/* ペア検索結果カウント *//*P1021475*/
	int			rpl_vol_id;	/* 擬似デバイス内のボリュームID *//*P1021475*/
/*P1021559 delete */
	unsigned int		ope_type;	/* オペレーションタイプ */
	unsigned long		irq;		/* reg_lockスピンロック用フラグ */
	unsigned long		hvdev_irq;	/* hvdev_lockスピンロック用フラグ */
	unsigned long		hrdev_irq;	/* hrdev_lockスピンロック用フラグ */
/*P1021559 delete */
	struct hvr_base		*base;		/* HVR基本情報 */
	struct hvr_host		*host;		/* 自ホスト情報 */
	struct hvr_tcp_sendmsg_mng 	*ope_mng;	/* TCP送信管理構造体 */
	struct hvr_connection		*conn;		/* 相手ホストへの接続情報 */
	struct hvr_vol_device		*hvdev;		/* ボリュームデバイス構造体 */
	struct hvr_vol_device		*pair_hvdev;	/* ペアのボリュームデバイス構造体 *//*P1021475*/
	struct hvr_rpl_device		*hrdev;		/* 擬似デバイス構造体 */
	struct hvr_dsm_table		*dsm_table;	/* DSMテーブル *//*P1021475*/
	struct hvr_dsm_rdev		*dsm_rdev;	/* DSM擬似デバイス情報 *//*P1021475*/
/*P1021507 delete */
	struct hvr_repli_config_single_arg	*config_single_arg;
					/* 擬似デバイス構成用引数(動的確保) */
	struct hvr_repli_config_vdev_create_arg	config_vdev_create_arg;	/*P1021314*/
					/* vdev作成要求用引数 */
/*P1021441 delete */
	int			*success_rdev_ids;
					/* 作成成功した擬似デバイスIDの配列(動的確保) */
	int			success_count;	/* 成功した擬似デバイス数 */
	int			first_error;	/* 最初に発生したエラー */
	struct hvr_t_ioctl_repli_reconnect_config_err	trc_err;
						/* トレース用 */


	rc = 0;
	conn = NULL;
/*P1021441 delete */
	success_count = 0;
	first_error = 0;
/*P1021507 delete */
	config_single_arg = NULL;				/*P1021283*/
	success_rdev_ids = NULL;				/*P1021283*/

	/* 大きな構造体を動的メモリで確保 */
/*P1021507 delete */
	config_single_arg = kzalloc(
	    sizeof(struct hvr_repli_config_single_arg), GFP_KERNEL);
	success_rdev_ids = kzalloc(
	    sizeof(int) * HVR_MAX_RPL_DEV, GFP_KERNEL);

	if ((config_single_arg == NULL) ||			/*P1021507*/
	    (success_rdev_ids == NULL)) {
		karg->rc = RC_ENOMEM;
		trc_err.line_num = __LINE__;
		trc_err.rc = RC_ENOMEM;
		hvr_global_trc(HVR_TRC_MAIN,
		    HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_ERR,
		    &trc_err, sizeof(trc_err));
		goto cleanup;
	}

	base = hvr_get_hvr_base();
	host = &base->self_host;

/*P1021441 delete */

	/* 相手ホストを特定 */
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		conn = host->connections[i];
		if ((conn != NULL) &&
		    (strncmp(conn->r_host->hostname,
		    host->hostname,
		    HVR_MAX_HOSTNAME) != 0)) {
			break;
		}
	}

	if (conn == NULL) {
		karg->rc = RC_CONN_NOT_READY;
		trc_err.line_num = __LINE__;
		trc_err.rc = RC_CONN_NOT_READY;
		hvr_global_trc(HVR_TRC_MAIN,
		    HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_ERR,
		    &trc_err, sizeof(trc_err));
		goto cleanup;
	}

	/* 相手ホストに対してvdev作成要求を送信する
	 * 相手ホスト側でvdevが未構成の場合はvdev構成がされる
	 * 補足:
	 * - OS停止からの再接続 → 未構成のため構成実行
	 * - ネットワーク障害からの再接続 → 構成済みのためスキップ
	 */

	/* 相手ホストでDSM更新を実行
	 * 相手ホストのEBS情報を相手ホスト上で更新するため、
	 * is_reconnect=0を指定してvdev作成時にDSM更新を行う。
	 * これにより相手ホストのEBSで管理領域位置(rplmng_lba)は
	 * ディスク全体の位置で設定される。
	 * パーティション構成の場合は、後続のhvr_update_all_vol_rplmngで
	 * 管理領域を読み直し、rplmng_lbaはパーティション位置に修正される。
	 */
	config_vdev_create_arg.is_reconnect = 0;		/*P1021314*//*P1021475*/

	ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL,
	    HVR_PKT_STYPE_CONFIG_VDEV_CREATE,
	    HVR_PKT_SSTYPE_NONE,
	    HVR_PKT_TYPE_REQ);
	ope_mng = hvr_tcp_create_sendmng(conn,
	    ope_type,
	    &config_vdev_create_arg,				/*P1021314*/
	    sizeof(struct hvr_repli_config_vdev_create_arg),	/*P1021314*/
	    hvr_tcp_send_operation_wait_callback);

	if (IS_ERR(ope_mng)) {
		karg->rc = RC_ENOMEM;
		trc_err.line_num = __LINE__;
		trc_err.rc = RC_ENOMEM;
		hvr_global_trc(HVR_TRC_MAIN,
		    HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_ERR,
		    &trc_err, sizeof(trc_err));
		goto cleanup;
	}
	retcode = hvr_tcp_send_operation_wait(ope_mng);

	switch (retcode) {
	case 0:
		rc = ope_mng->result;
		break;
	case -ENOMEM:
		rc = RC_ENOMEM;
		break;
	default:
		rc = RC_ERROR;
		break;
	}
	hvr_tcp_destroy_sendmng(ope_mng);

	if (rc != 0) {
		karg->rc = rc;
		trc_err.line_num = __LINE__;
		trc_err.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
		    HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_ERR,
		    &trc_err, sizeof(trc_err));
		goto cleanup;
	}

/*P1021475 begin */
	/* 全ボリュームの管理領域を読み込み、相手ホストに同期
	 * 管理領域が読み込めていないボリュームは新規読み込み、
	 * 読み込み済みボリュームは再読み込みを実行。
	 * 読み込んだ管理領域(rplmng)を相手ホストに送信しキャッシュを同期。
	 * HVR_CLST_STAT_READY定数を指定することで、必ず相手ホストへの
	 * 管理領域キャッシュ同期を実行する。
	 */
	rc = hvr_update_all_vol_rplmng(HVR_CLST_STAT_READY);
	if (rc != 0) {
		karg->rc = rc;
		trc_err.line_num = __LINE__;
		trc_err.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
		    HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_ERR,
		    &trc_err, sizeof(trc_err));
		goto cleanup;
	}

	/* 擬似デバイスのペア検索と登録（東京1AZ対応）
	 * 
	 * [目的]
	 * Ready(S)状態でEBS1のみで疑似デバイスを構成した場合（東京1AZ）に、
	 * EBS障害からの復旧時にペア（EBS2）を再検索して登録する。
	 * ※Ready状態で疑似デバイスを構成した場合、ペア検索はスキップされる
	 * 
	 * [対象]
	 * すでに疑似デバイスが構成済みのEBSのみが対象。
	 * 疑似デバイスが未構成のEBSは何も行わない。
	 * （reconnectのconfigでは既存の疑似デバイスのみを扱う。
	 * config後にcreate済みのEBSをアタッチした場合、疑似デバイスは
	 * 未構成のため、reconnectでは疑似デバイス構成もペア検索も行わない）
	 * 
	 * [動作]
	 * - Ready(S)状態の場合: ペア検索を実行
	 *   - ペアが見つかった場合: ペアを登録
	 *   - ペアが見つからない場合: ペア登録は行わない（エラーにしない）
	 * - Ready状態の場合: 疑似デバイスのペアは既に認識済みのため、
	 *   ペア検索はスキップされる
	 */
	for (index = 0; index < HVR_MAX_VOL_DEV; index++) {
		spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
		hvdev = hvr_dev_reg.hvr_vdev_regs[index];
		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
		if (hvdev == NULL) {
			continue;
		}

		spin_lock_irqsave(&(hvdev->hvdev_lock), hvdev_irq);
		/* ペア検索の起点判定
		 * 以下の場合はスキップする:
		 * 1. 管理領域が読み込めていない（hvdev->rplmng == NULL）
		 * 2. 既に疑似デバイスに構成済み（hvdev->hrdev != NULL）
		 * 
		 * [検索制御の方針]
		 * ペアはEBS2（未構成側）を起点に検索する。
		 * EBS1は既にhvdev->hrdevが登録済みのため、EBS1を起点にすると
		 * 重複処理が発生する。そのため、未構成のEBS2のみを起点とする
		 * ことで制御を単純化する。
		 */
		if ((hvdev->rplmng == NULL) || (hvdev->hrdev != NULL)) {
			spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);
			continue;
		}

		/* ペアとなるhvdevを検索する */
		pair_hvdev = hvr_search_pair_hvdev_to_config_repli(
				hvdev, &config_count, HVR_RECONNECT_CONFIG);	/*P1021475*//*P1021501*/
	
		/* hvdevが擬似デバイスの0,1どちらに登録されているか検索する */
		rpl_vol_id = 0;
		for (j = 0; j < HVR_MAX_CONNECTION; j++) {
			if (strncmp(hvdev->rplmng->config_blk.host_vol_name[j].vol_id,
				hvdev->serial_number,
				HVR_MAX_VOLUME_ID + 1) == 0) {
				rpl_vol_id = j;
				break;
			}
		}
		
		spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);
		
		/* ペアが見つかった場合は、hrdevを検索して登録する */
		if (pair_hvdev != NULL) {
			hrdev = hvr_get_rdev_by_rpl_devname(
				hvdev->rplmng->config_blk.rpl_name);
			
			if (hrdev != NULL) {
				/* DSMロック確保→ローカルメモリ(hrdev, hvdev)更新→DSM更新の順で実行する。
				 * DSMロック取得失敗時には、ローカルメモリは未変更のままcleanupへ遷移。
				 * DSM更新失敗時には、ローカルメモリをロールバックしてcleanupへ遷移。
				 * これによりローカルメモリとDSMの不整合を防ぐことができる。
				 */

/*P1021558 delete */

				/* DSMのrpl_countを2に更新 */
				dsm_table = &base->dsm_table[0];
				dsm_rdev = &dsm_table->dsm_rdev[hrdev->id];
				
				rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
/*P1021511 begin */
				if (rc != 0) {
					/* DSMロック取得失敗 */
					karg->rc = rc;
					trc_err.line_num = __LINE__;
					trc_err.rc = rc;
					hvr_global_trc(HVR_TRC_MAIN,
					    HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_ERR,
					    &trc_err, sizeof(trc_err));
					goto cleanup;
				}
/*P1021511 end */

				/* グローバル面をローカル面にコピーする */
				memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL],
				    &dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL],
				    sizeof(struct hvr_dsm_rdev_entry));
				
				dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_count = 2;
				
				/* reconnectで追加されたボリュームのrpl_host_vol_aliasを更新 */
				strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[rpl_vol_id].vol_id,
				    hvdev->serial_number,
				    HVR_MAX_VOLUME_ID + 1);
				strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[rpl_vol_id].host_name,
				    hvdev->rplmng->config_blk.host_vol_name[rpl_vol_id].host_name,
				    HVR_MAX_HOSTNAME + 1);
				strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[rpl_vol_id].alias,
				    hvdev->alias,
				    HVR_MAX_ALIASNAME + 1);
				dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[rpl_vol_id].partition =
				    hvdev->partition;

/*P1021559 begin */
				/* ローカルメモリ(hrdev, hvdev)を更新
				 * race condition回避のため、
				 * 先にhvdevを更新してから hrdev->hvdevsに登録する。
				 * 注意:
				 * - EBS2のhvdevは疑似デバイス登録前のため、hvdev_lockは不要
				 * - pair_hvdev(EBS1)は既に登録済みのため更新不要
				 */
				spin_lock_irqsave(&(hrdev->hrdev_lock), hrdev_irq);
				
				/* 追加するEBS2のhvdevを先に更新 */
				hvdev->rpl_id = rpl_vol_id;
				hvdev->hrdev = hrdev;
				
				/* hrdev->hvdevsに登録 (追加するEBS2のみ) */
				hrdev->hvdevs[rpl_vol_id] = hvdev;
				
				spin_unlock_irqrestore(&(hrdev->hrdev_lock), hrdev_irq);
/*P1021559 end */

				/* updateする */
				dsm_rdev->seqno++;
				rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
				if (rc != 0) {
					/* DSM更新失敗 */
					/* 追加するhvdev構造体の状態を更新前に戻す */
/*P1021559 begin */
					spin_lock_irqsave(&(hrdev->hrdev_lock), hrdev_irq);
					hvdev->hrdev = NULL;
					hvdev->rpl_id = 0;
					hrdev->hvdevs[rpl_vol_id] = NULL;
					spin_unlock_irqrestore(&(hrdev->hrdev_lock), hrdev_irq);
/*P1021559 end */
					
					hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
					karg->rc = rc;
					trc_err.line_num = __LINE__;
					trc_err.rc = rc;
					hvr_global_trc(HVR_TRC_MAIN,
					    HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_ERR,
					    &trc_err, sizeof(trc_err));
					goto cleanup;
				}
				hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

/*P1021559 delete */

			}
		}
	}
/*P1021475 end */

/*P1021507 delete */

	/* 相手ホストへ擬似デバイス(hrdev)の作成指示
	 * 接続元ホストのhrdev情報を使って相手ホストに構成要求を送信
	 * 相手ホスト側でhrdevが未構成の場合はhrdev構成がされる
	 * 補足:
	 * - OS停止からの再接続 → 未構成のため構成実行
	 * - ネットワーク障害からの再接続 → 構成済みのためスキップ
	 */
	for (index = 0; index < HVR_MAX_RPL_DEV; index++) {
		spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
		hrdev = hvr_dev_reg.hvr_rdev_regs[index];
		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);

		if (hrdev == NULL) {
			continue;
		}

		spin_lock_irqsave(&(hrdev->hrdev_lock), hrdev_irq);

		/* ioctl用の構造体をゼロクリアする */
		memset(config_single_arg, 0,
		    sizeof(struct hvr_repli_config_single_arg));

		/* hrdevに紐づくhvdevの情報を設定 */
		if (hrdev->hvdevs[0] != NULL) {
			strncpy(config_single_arg->alias1,
			    hrdev->hvdevs[0]->alias,
			    HVR_MAX_ALIASNAME);
			if (hrdev->hvdevs[0]->rplmng != NULL) {
				memcpy(&config_single_arg->rplmng1,
				    hrdev->hvdevs[0]->rplmng,
				    sizeof(struct hvr_rplmng));
			}
		}

		if (hrdev->hvdevs[1] != NULL) {
			strncpy(config_single_arg->alias2,
			    hrdev->hvdevs[1]->alias,
			    HVR_MAX_ALIASNAME);
			if (hrdev->hvdevs[1]->rplmng != NULL) {
				memcpy(&config_single_arg->rplmng2,
				    hrdev->hvdevs[1]->rplmng,
				    sizeof(struct hvr_rplmng));
			}
		}

		strncpy(config_single_arg->rpl_name,
		    hrdev->devname,
		    HVR_MAX_REPLI_DEVICENAME);
		config_single_arg->rdev_id = hrdev->id;

		/* 再接続時は相手ホストでのDSM更新をスキップさせる
		 * 接続元ホストの再接続の後処理で
		 * 接続元ホストのDSMを接続先ホストに同期する
		 */
		config_single_arg->is_reconnect = 1;

		/* シーケンス番号の更新（相手側ホスト）
		 * on-sec側ではioseq < completed_ioseqとなる場合があるため、
		 * completed_ioseqを基準にioseq/completed_ioseqを再計算する。
		 * 先に相手ホスト側の更新用の値を計算して送信し、
		 * 相手ホスト側の更新が成功した場合、自ホスト側の
		 * ioseq/completed_ioseqを更新する。
		 */

		/* 相手ホストにIOシーケンス番号を同期させる値を計算して設定 */
		config_single_arg->ioseq = hrdev->completed_ioseq + HVR_IOSEQ_INC_RDEV_ONLINE;	/*P1021329*//*P1021391*/
		config_single_arg->completed_ioseq = config_single_arg->ioseq -1;		/*P1021329*//*P1021391*/

		spin_unlock_irqrestore(&(hrdev->hrdev_lock), hrdev_irq);

		/* 相手ホストに擬似デバイス構成要求を送信 */
		ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL,
		    HVR_PKT_STYPE_CONFIG,
		    HVR_PKT_SSTYPE_NONE,
		    HVR_PKT_TYPE_REQ);
		ope_mng = hvr_tcp_create_sendmng(conn,
		    ope_type, config_single_arg,
		    sizeof(struct hvr_repli_config_single_arg),
		    hvr_tcp_send_operation_wait_callback);

		if (IS_ERR(ope_mng)) {
			karg->rc = RC_ENOMEM;
			trc_err.line_num = __LINE__;
			trc_err.rc = RC_ENOMEM;
			hvr_global_trc(HVR_TRC_MAIN,
			    HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_ERR,
			    &trc_err, sizeof(trc_err));
			goto cleanup;
		}
		retcode = hvr_tcp_send_operation_wait(ope_mng);

		switch (retcode) {
		case 0:
			rc = ope_mng->result;
			break;
		case -ENOMEM:
			rc = RC_ENOMEM;
			break;
		default:
			rc = RC_ERROR;
			break;
		}
		hvr_tcp_destroy_sendmng(ope_mng);

		/* 最初の送信でエラーが発生した場合 */
		if (rc != RC_RECFG_RE_RDEV_ALREADY &&
		    rc != RC_RECFG_RE_RDEV_CREATED_AND_UPDATED_IOSEQ ) {	/*P1021391*//*P1021413*/
			/* エラーをトレースに記録し、次のrdevへ継続 */
			trc_err.line_num = __LINE__;
			trc_err.rc = rc;
			hvr_global_trc(HVR_TRC_MAIN,
			    HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_ERR,
			    &trc_err, sizeof(trc_err));
			if (first_error == 0) {
				first_error = rc;
			}
			continue;
		}

/*P1021391 begin */	
		/* 相手ホストからの応答を確認
		 * RC_RECFG_RE_RDEV_CREATED_AND_UPDATED_IOSEQ: 
		 * 相手側ホストで擬似デバイスが新規作成されてIOシーケンス番号が更新が
		 * されたため、自ホストのIOシーケンス番号も更新して同期する。
		 */	/*P1021413*/
		if (rc == RC_RECFG_RE_RDEV_CREATED_AND_UPDATED_IOSEQ) {	/*P1021413*/
			/* シーケンス番号の更新（自ホスト）
			 * 相手側で更新に成功した値で自ホストのIOシーケンス番号を更新 
			 */
			spin_lock_irqsave(&(hrdev->hrdev_lock), hrdev_irq);
			hrdev->ioseq = config_single_arg->ioseq;
			hrdev->completed_ioseq = config_single_arg->completed_ioseq;
			spin_unlock_irqrestore(&(hrdev->hrdev_lock), hrdev_irq);
		}
/*P1021391 end */
/*P1021286 begin*/
		/* 成功した擬似デバイスIDを記録 */
		if (success_count < HVR_MAX_RPL_DEV) {
			success_rdev_ids[success_count++] = hrdev->id;
		} else {
			/* 配列が満杯 - 理論上起こらないはずだが、
			 * 起きた場合はトレース記録
			 */
			trc_err.line_num = __LINE__;
			trc_err.rc = RC_ERROR;
			hvr_global_trc(HVR_TRC_MAIN,
			    HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_ERR,
			    &trc_err, sizeof(trc_err));
			/* 処理は継続（これ以上記録しないだけ）*/
		}
/*P1021286 end*/
	}

	/* 接続元ホストから相手ホストへのDSM同期処理
	 * 成功した擬似デバイスのdsm_rdevを同期し、dsm_clusterを同期
	 */
	if (success_count > 0) {
		rc = hvr_reconnect_sync_dsm(success_rdev_ids, success_count);
		if (rc != 0) {
			karg->rc = RC_DSM_ERR;
			trc_err.line_num = __LINE__;
			trc_err.rc = RC_DSM_ERR;
			hvr_global_trc(HVR_TRC_MAIN,
			    HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_ERR,
			    &trc_err, sizeof(trc_err));
			goto cleanup;
		}
	}

	/* エラーがあった場合は最初のエラーを返す */
	if (first_error != 0) {
		karg->rc = first_error;
	} else {
		karg->rc = RC_SUCCESS;
	}

cleanup:
/*P1021507 delete */
	if (config_single_arg != NULL) {			/*P1021283*//*P1021507*/
		kfree(config_single_arg);
	}							/*P1021283*/
	if (success_rdev_ids != NULL) {				/*P1021283*/
		kfree(success_rdev_ids);
	}							/*P1021283*/

	return (0);
}

/*# ****************************************************************************
HVR_REPLI_RECONNECT_CONFIGコマンドの処理入口。ユーザから渡された構造体(arg)を
読み取り、再接続用のconfig処理を行う

返り値
 0:		正常終了
 -EFAULT	ioctl引数のコピー失敗

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 hvr_drvctl_ioctl関数から呼び出されるレプリケーション用ioctlコマンド。

*******************************************************************************/
int hvr_ioctl_repli_reconnect_config(
	void __user *arg)	/* i : ioctlの引数(ユーザ空間) */
{
	int				rc;		/* 返り値 */
	struct hvr_base			*base;		/* HVR基本情報 */
	struct hvr_repli_config_arg	inarg;		/* ioctl関数引数格納領域 */
	struct hvr_dsm_cluster		*dsm_cluster;	/* DSMクラスタ情報 */
	struct hvr_t_ioctl_repli_reconnect_config_enter	trc_data1;
					/* トレースデータ(関数入口) */
	struct hvr_t_ioctl_repli_cpy_err		trc_data2;
					/* トレースデータ(コピーエラー) */
	struct hvr_t_ioctl_repli_cluster_stat_err	trc_data3;
					/* トレースデータ(クラスタ状態エラー) */
	struct hvr_t_ioctl_repli_reconnect_config_ret	trc_data4;
					/* トレースデータ(関数復帰) */

	memset((void *)&trc_data1, 0, sizeof(trc_data1));	/*P1021524*/
	memset((void *)&trc_data2, 0, sizeof(trc_data2));	/*P1021524*/
	memset((void *)&trc_data3, 0, sizeof(trc_data3));	/*P1021524*/
	memset((void *)&trc_data4, 0, sizeof(trc_data4));	/*P1021524*/

	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_ENTER,
	    &trc_data1, sizeof(trc_data1));

	/* ユーザ空間内の引数をカーネル空間にコピーする */
	rc = copy_from_user(&inarg, arg, sizeof(inarg)); 
	if (rc != 0) {
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CPY_ERR,
		    &trc_data2, sizeof(trc_data2));

		return (-EFAULT);
	}

	base = hvr_get_hvr_base();

	/* cluster_lock(read) */
	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		inarg.rc = RC_DSM_ERR;
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	/* クラスタの状態がReady、Ready(S)以外はエラー */
	if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat != HVR_CLST_STAT_READY &&	/*P1021475*/
	    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat != HVR_CLST_STAT_READY_S) {	/*P1021475*/
		/* 状態不正 */
		inarg.rc = RC_CLST_STATUS;
		trc_data3.clst_stat =
		    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
		trc_data3.line_num = __LINE__;
		trc_data3.rc = RC_CLST_STATUS;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CLUSTER_STAT_ERR,
		    &trc_data3, sizeof(trc_data3));
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

	/* hvr_repli_reconnect_config_mainを呼び出す */
	rc = hvr_repli_reconnect_config_main(&inarg);

	/* リターン情報の設定 */
	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CPY_ERR,
		    &trc_data2, sizeof(trc_data2));
		return (-EFAULT);
	}
	
	/* トレース保存 */
	trc_data4.line_num = __LINE__;
	trc_data4.rc = inarg.rc;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_RET,
	    &trc_data4, sizeof(trc_data4));

	return (0);
}
/*P1021203 end*/
/*# ****************************************************************************
hvdevに指定されたボリュームにレプリケーション用管理領域を作成する。
本関数はhvr_ioctl_repli_config()から呼び出される。

返り値
 0:     正常終了
 -1:    異常終了

ロック
 必須条件:      無し
 確保解放:      hvdev(実ボリューム)のhvdev_lock, base_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること

*******************************************************************************/
int hvr_repli_config_main(
	struct hvr_repli_config_arg *karg)	/* i  : ioctlの引数(カーネル空間) */
{
	int			rc;		/* 返り値 */
/*P1010438 begin*/
	int			i;
	int			retcode;
	unsigned int		ope_type;
	struct hvr_base		*base;
	struct hvr_host		*host;
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	struct hvr_connection		*conn;
	struct hvr_repli_config_vdev_create_arg	config_vdev_create_arg;	/*P1021314*/
	struct hvr_dsm_cluster	*dsm_cluster;	/* DSMクラスタ情報 *//*P1021411*/
	enum hvr_cluster_stat	clst_stat;	/* クラスタ状態 *//*P1021411*/
/*P1010438 end*/ 
	
	rc = 0;

	base = hvr_get_hvr_base();

/*P1021411 begin */
	/* クラスタ状態を取得 */
	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		karg->rc = RC_DSM_ERR;				/*P1021555*/
		return (0);					/*P1021555*/
	}
	clst_stat = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
/*P1021411 end */

/*P1010438 begin*/
	/* vdevを作成する(DSM更新あり) */
	rc = hvr_config_vdev_all(0);				/*P1021314*/
	if (rc != 0) {
		karg->rc = rc;
		return (0);
	}

/*P1021555 delete */

	/* 相手ホストにもvdev作成要求を出す */
	/* Readyの場合のみ実施。Ready(S)の場合はスキップ */
	if (clst_stat == HVR_CLST_STAT_READY) {			/*P1021411*/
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

		/* 相手ホストでもDSM更新を行う */
		config_vdev_create_arg.is_reconnect = 0;		/*P1021314*/

		ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL,
		    HVR_PKT_STYPE_CONFIG_VDEV_CREATE,
		    HVR_PKT_SSTYPE_NONE,
		    HVR_PKT_TYPE_REQ);
		ope_mng = hvr_tcp_create_sendmng(conn,
		    ope_type,
		    &config_vdev_create_arg,				/*P1021314*/
		    sizeof(struct hvr_repli_config_vdev_create_arg),	/*P1021314*/
		    hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
		if (IS_ERR(ope_mng)) {
			karg->rc = RC_ENOMEM;
			return (0);
		}
/*P1020892 end*/
		retcode = hvr_tcp_send_operation_wait(ope_mng);

		switch (retcode) {
		case 0:
			rc = ope_mng->result;		/*P1020936*/
			break;
		case -ENOMEM:
			rc  = RC_ENOMEM;
			break;
		default:
			rc  = RC_ERROR;
			break;
		}
		hvr_tcp_destroy_sendmng(ope_mng);

		if (rc != 0) {
			pr_err("remote vdev create err.\n");
			karg->rc = rc;
			return (0);
		}
	}							/*P1021411*/

/*P1010438 end*/
	/* 構成可能な擬似デバイスをすべて構成する */
	rc = hvr_config_rpl_device_all();
	
	/* 返り値の設定 */
	/* hvr_config_rpl_device_allはconfigオペレーション以外からも
	 * 今後、呼び出されることも想定し、hvr_repli_config_arg構造体は
	 * 渡していない。そのため、hvr_repli_config_arg構造体への戻り値の
	 * 設定は本関数で行っている
	 */
	karg->rc = rc;
	return (0);
}

/*P1010118 begin*/
/*# ****************************************************************************
指定された擬似デバイスの構成を削除する
本関数はhvr_ioctl_repli_config()から呼び出される。

返り値
 RC_SUCCESS	正常終了
 RC_UNCONF_NOT_OFFLINE	異常終了：hvrRがオフライン状態ではない *P1021518*
 RC_BUSY	異常終了：hvrRがオープン中
 RC_EIO		異常終了：I/Oエラーが発生した
 RC_ENOMEM	異常終了：メモリ不足
 RC_ERROR	異常終了：リモート側でエラーが発生した

ロック
 必須条件:      無し
 確保解放:      hrdev_lock、base_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること

*******************************************************************************/
int hvr_repli_unconfig_main(
	struct hvr_repli_config_arg *karg,	/* i  : ioctlの引数(カーネル空間) */
	struct hvr_rpl_device *hvrR_ptr)	/* i  : 構成削除する擬似デバイスのhrdev */
{
	char save_rplname[HVR_MAX_REPLI_DEVICENAME + 1];
						/*! 構成削除する擬似デバイス名 */
	unsigned long int	irq;		/*! スピンロック用フラグ       */
	int			rc;		/*! 呼出先関数のリターンコード */
	int			retcode;	/*! 本関数のリターンコード     */
	int			line_num;	/*! エラー発生行               */
	int			rc_is_err;	/*! 返り値                     */
	int			i;		/*! ループカウンタ             */
	struct hvr_host		*host;
	struct hvr_base		*base;
	struct hvr_connection	*conn;
	struct hvr_repli_unconfig_single_arg	unconfig_single_arg;
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;

	struct hvr_dsm_rdev	*dsm_rdev;
	int			dsm_host_id;
	struct hvr_dsm_cluster	*dsm_cluster;	/* DSMクラスタ情報 *//*P1021411*/
	enum hvr_cluster_stat	clst_stat;	/* クラスタ状態 *//*P1021411*/
	int			cgpid_local;		/*P1021566*/
	int			cgpid_remote;		/*P1021566*/
	int			acc_status_remote;	/*P1021566*/
	
	struct hvr_t_repli_unconfig_main_err trc_data;


	rc = 0;
	retcode  = 0;
	karg->rc = 0;
	line_num = 0;
	cgpid_local = 0;				/*P1021566*/
	cgpid_remote = 0;				/*P1021566*/
	acc_status_remote = 0;				/*P1021566*/
	memset(&save_rplname, 0, sizeof(save_rplname));

	/* rpl_dev_lock(read) */
	base = hvr_get_hvr_base();

/*P1021411 begin */
	/* クラスタ状態を取得 */
	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		goto err;
	}
	clst_stat = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
/*P1021411 end */

	dsm_rdev = &base->dsm_table->dsm_rdev[hvrR_ptr->id];
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		goto err;
	}
	dsm_host_id = hvr_get_dsm_host_by_hostname(base->self_host.hostname, hvrR_ptr->id);
	if (dsm_host_id == -1) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		goto err;
	}

	/* 擬似デバイスがオフライン状態でなければエラー終了する */
	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity != HVR_RPL_ACT_OFFLINE) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_UNCONF_NOT_OFFLINE;		/*P1021518*/
		line_num = __LINE__;
		goto err;
	}
	
	/* 擬似デバイスがopenされていたらエラー終了する */
	rc = hvr_check_dsm_open_count(hvrR_ptr);
	if (rc != 0) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_BUSY;
		line_num = __LINE__;
		goto err;
	}
/*P1021566 begin*/
	if (clst_stat == HVR_CLST_STAT_READY) {
		/* 相手ホストの擬似デバイスが制御グループ情報を取得する */
		rc = hvr_get_cgpid_info_remote(hvrR_ptr->devname, 
					       &cgpid_remote,
					       &acc_status_remote);
		
		/* 制御グループ、アクセス制御状態の取得に失敗した */
		if (rc != 0) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode  = rc;
			line_num = __LINE__;
			goto err;
		}
	}
/*P1021566 end*/
	
	hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
	
	/* 擬似デバイスのロックを確保 */			/*P1020840*/
	spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), irq);	/*P1020840*/

	/* ローカル側の擬似デバイスを削除、構造体解放後に
	 * リモート側の擬似デバイスを削除するため、
	 * 事前に擬似デバイス名を退避しておく
	 */
	strncpy(save_rplname, hvrR_ptr->devname,
		sizeof(save_rplname));
	
/*P1021566 begin*/
	/* 自ホストの擬似デバイスが制御グループ登録中の場合
	 * unconfig不可 
	 */
	cgpid_local = hvrR_ptr->cgpid;
	if ((cgpid_local >= 0) && (cgpid_local < HVR_HAB_MAXCGPNUM)) {
		spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
		retcode  = RC_REPLI_BELONG_CGP;
		line_num = __LINE__;
		goto err;
	}
	/* クラスタの状態がReadyの場合、相手ホストも確認する。 */
	if (clst_stat == HVR_CLST_STAT_READY) {
		/* 相手ホストの擬似デバイスが制御グループ登録中の場合
		 * unconfig不可 
		 */
		if ((cgpid_remote >= 0) && (cgpid_remote < HVR_HAB_MAXCGPNUM)) {
			spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
			retcode  = RC_REPLI_BELONG_CGP;
			line_num = __LINE__;
			goto err;
		}
	}
/*P1021566 end*/
	
	/* 擬似デバイスのロックを解放 */
	spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
	
	/*! ****************************************************/
	/* pri側の擬似デバイスを削除する                       */
	/*! ****************************************************/
	rc = hvr_unconfig_rpl_device(hvrR_ptr);
	if (rc != 0) {
		retcode = rc;
		line_num = __LINE__;
		goto err;
	}

	/* 自ホスト情報を取得する */
	base = hvr_get_hvr_base();
	host = &base->self_host;

	/*! ****************************************************/
	/* ph0はsecondaryしかない前提でsecへunconfig要求を出す */
	/*! ****************************************************/
	
	/* Readyの場合のみ実施。Ready(S)の場合はスキップ */
	if (clst_stat == HVR_CLST_STAT_READY) {			/*P1021411*/
		for (i = 0; i < HVR_MAX_CONNECTION; i++) {
			conn = host->connections[i];
			if ((conn != NULL) &&
			    (strncmp(conn->r_host->hostname,
			    host->hostname,
			    HVR_MAX_HOSTNAME) != 0)) {
				break;
			}
		}
		
		/* 削除する擬似デバイス名を格納する */
		memset(&unconfig_single_arg, 0,
		    sizeof(struct hvr_repli_unconfig_single_arg));
		
		strncpy(unconfig_single_arg.rpl_name,
		    save_rplname, sizeof(save_rplname));

		/* リモート側へ擬似デバイスの削除を要求する */
		ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL,
		    HVR_PKT_STYPE_UNCONFIG,
		    HVR_PKT_SSTYPE_NONE, HVR_PKT_TYPE_REQ);
		ope_mng = hvr_tcp_create_sendmng(conn,
		    ope_type,
		    &unconfig_single_arg,
		    sizeof(struct hvr_repli_unconfig_single_arg),
		    hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
		if (IS_ERR(ope_mng)) {
			retcode  = RC_ENOMEM;
			line_num = __LINE__;
			goto err;
		}
/*P1020892 end*/
		rc_is_err = hvr_tcp_send_operation_wait(ope_mng);

		switch (rc_is_err) {
		case 0:
			retcode = ope_mng->result;	/*P1020936*/
			karg->rc = ope_mng->result;	/*P1020936*/
			break;
		case -ENOMEM:
			retcode = RC_ENOMEM;
			break;
		default:
			retcode = RC_ERROR;
			break;
		}
		hvr_tcp_destroy_sendmng(ope_mng);

		if (retcode != 0) {
			line_num = __LINE__;
			goto err;
		}
	}							/*P1021411*/
	
	karg->rc = RC_SUCCESS;
	return (RC_SUCCESS);

err:
	trc_data.line_num = line_num;
	trc_data.rc = retcode;
	trc_data.hrdev = hvrR_ptr;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_UNCONFIG_MAIN_ERR,
		&trc_data, sizeof(trc_data));
	karg->rc = retcode;
	return (retcode);
}
/*P1010118 end*/

/*# ****************************************************************************
HVR_REPLI_CONFIGコマンドの処理入口。ユーザから渡された構造体(arg)を読み取り、
typeを判別後、config処理を行う

返り値
 0:     	正常終了
 -EFAULT	ioctl引数のコピー失敗

ロック
 必須条件:      無し
 確保解放:      base_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 hvr_drvctl_ioctl関数から呼び出されるレプリケーション用ioctlコマンド。

*******************************************************************************/
int hvr_ioctl_repli_config(
	void __user *arg) 	/* i  : ioctlの引数(ユーザ空間) */
{
	struct hvr_rpl_device		*hvrR_ptr;		     /*P1010118*/
						/*! hvrRのアドレス *//*P1010118*/
	int 				rc;	/* 返り値 */
	unsigned long			irq;	/* スピンロック用フラグ */
	struct hvr_base			*base;
	struct hvr_repli_config_arg	inarg;	/*! ioctl関数引数格納領域 */
/*P1010118 begin*/
	struct hvr_t_ioctl_repli_config_enter		trc_data1;
	struct hvr_t_ioctl_repli_cpy_err		trc_data2;
	struct hvr_t_ioctl_repli_type_err		trc_data3;
	struct hvr_t_ioctl_repli_cluster_stat_err	trc_data4;
	struct hvr_t_ioctl_repli_config_ret		trc_data5;
	struct hvr_t_ioctl_repli_nordev_err		trc_data6;

	struct hvr_dsm_cluster	*dsm_cluster;
	int wait_count;			/*P1020885*/

	memset((void *)&trc_data1, 0, sizeof(trc_data1));	/*P1021524*/
	memset((void *)&trc_data2, 0, sizeof(trc_data2));	/*P1021524*/
	memset((void *)&trc_data3, 0, sizeof(trc_data3));	/*P1021524*/
	memset((void *)&trc_data4, 0, sizeof(trc_data4));	/*P1021524*/
	memset((void *)&trc_data5, 0, sizeof(trc_data5));	/*P1021524*/
	memset((void *)&trc_data6, 0, sizeof(trc_data6));	/*P1021524*/

	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CONFIG_ENTER,
		&trc_data1, sizeof(trc_data1));
/*P1010118 end*/

	/* ユーザ空間内の引数をカーネル空間にコピーする */
	rc = copy_from_user(&inarg, arg, sizeof(inarg)); 
	if (rc != 0) {
/*P1010118 begin*/
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CPY_ERR,
			&trc_data2, sizeof(trc_data2));
/*P1010118 end*/

		return (-EFAULT);
	}

	/* 引数チェック */
	switch (inarg.type) {
	case TYPE_CONFIG:
	case TYPE_UNCONFIG:					    /*P1010118*/
		inarg.rc = RC_SUCCESS;
		break;
	default:
		inarg.rc = RC_INVALID_TYPE;
/*P1010118 begin*/
		/* トレース保存 */
		trc_data3.line_num = __LINE__;
		trc_data3.rc = RC_INVALID_TYPE;
		trc_data3.type = inarg.type;
		trc_data3.vol_num = 0;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_TYPE_ERR,
			&trc_data3, sizeof(trc_data3));
/*P1010118 end*/
		/* リターン情報の設定 */
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}

	base = hvr_get_hvr_base();

/*P1010661 begin*/
	if (inarg.type == TYPE_UNCONFIG) {
		
		/* 構成削除する擬似デバイスのhrdev構造体を特定する */
		spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
		hvrR_ptr = hvr_get_rdev_by_rpl_devname(inarg.repli_name);
		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
		
		if (hvrR_ptr == NULL) {
			/* hrdev構造体が見つからない */
			inarg.rc = RC_ENOENT_RPL;			/*P1010632*/
			trc_data6.line_num = __LINE__;
			trc_data6.rc = inarg.rc;			/*P1010632*/
			
			strncpy(trc_data6.hrdev_repli_name,
				inarg.repli_name,
				HVR_MAX_REPLI_DEVICENAME);
			
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_IOCTL_REPLI_NORDEV_ERR,
				&trc_data6, sizeof(trc_data6));
			
			/* リターン情報の設定 */
			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
	}
/*P1010661 end*/
	
	/* cluster_lock(read) */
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
	/* クラスタの状態がreadyかready(S)かを確認 */
	if ((dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=
		HVR_CLST_STAT_READY) &&
	    (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=	/*P1021411*/
		HVR_CLST_STAT_READY_S)) {				/*P1021411*/
		/* 状態不正 */
		inarg.rc = RC_CLST_STATUS;					/*P1020970*/
		trc_data4.clst_stat =
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;	/*P1010118*/
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
/*P1010118 begin*/
		trc_data4.line_num = __LINE__;
		trc_data4.rc = RC_CLST_STATUS;					/*P1020970*/
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CLUSTER_STAT_ERR,
			&trc_data4, sizeof(trc_data4));
/*P1010118 end*/
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

/*P1010559 begin*/
	rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		if (rc == -ECONNRESET) {			/*P1021521*/
			/* 通信先と接続失敗 */			/*P1021521*/
			inarg.rc = RC_CONF_COMM_ECONNECT;	/*P1021521*/
		} else {					/*P1021521*/
			inarg.rc = RC_DSM_ERR;			/*P1021521*/
		}						/*P1021521*/
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
/*P1020936 delete*/
	}
	/* 他のホストでconfig中の場合は、他のホストの処理完了を待機して自ホストでは処理を
	   「実施せずに」「成功」で応答する */
	if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].config_started	/*P1020906*/
		== HVR_CONFIG_OPE_INPROGRESS) {				/*P1020906*/
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		trc_data4.line_num = __LINE__;
		trc_data4.rc = 0;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CLUSTER_STAT_ERR,
			&trc_data4, sizeof(trc_data4));

/*P1020885 begin*/
		/* config処理が終了するまでポーリング */
		for (wait_count = 0; wait_count < HVR_CONFIG_MAX_WAIT_COUNT; wait_count++) {
			/* 1秒待機（interruptibleで割り込み可能） */
			schedule_timeout_interruptible(msecs_to_jiffies(HVR_CONFIG_WAIT_INTERVAL)); /* 1秒 */
			
			/* シグナル（Ctrl+C等）で中断された場合のチェック */
			if (signal_pending(current)) {
				inarg.rc = RC_EINTR;		/*P1020936*/
				rc = copy_to_user(arg, &inarg, sizeof(inarg));
				if (rc != 0) {
					return (-EFAULT);
				} else {
					return (-EINTR);
				}
			}

			rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
			if (rc != 0) {
				inarg.rc = RC_DSM_ERR;
				rc = copy_to_user(arg, &inarg, sizeof(inarg));
				if (rc != 0) {
					return (-EFAULT);
				} else {
					return (0);
				}
			}
			if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].config_started	/*P1020906*/
				== HVR_CONFIG_OPE_NOT_EXEC) {				/*P1020906*/
				/* config処理が終了したので、成功で終了 */
				hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
				inarg.rc = 0;
				rc = copy_to_user(arg, &inarg, sizeof(inarg));
				if (rc != 0) {
					return (-EFAULT);
				} else {
					return (0);
				}
			}
			
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
			trc_data4.line_num = __LINE__;
			trc_data4.rc = 0;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CLUSTER_STAT_ERR,
				&trc_data4, sizeof(trc_data4));
		}
/*P1020906 begin*/
		/* タイムアウトした場合、Configオペレーションの実行状態を失敗に更新し、再実行可能にする */
		rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
		if (rc != 0) {
			/* DSMのwriteロック取得失敗:
				inarg.rcは後続でタイムアウトをセットするため、ここでは何もしない */
		} else {
			/* DSM更新: Configオペレーションの実行状態を失敗に更新 */
			memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
				&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
				sizeof(struct hvr_dsm_cluster_entry));
			dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].config_started
				= HVR_CONFIG_OPE_FAILED;
			hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
			/* hvr_dsm_update()の成否に関わらず、writeロック解除 */
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		}
/*P1020906 end*/
		/* タイムアウトした場合はエラー返却 */
		inarg.rc = RC_TIMEDOUT;
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);			/*P1020936*/
		}
	}
/*P1020885 end*/
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
		&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
	/*開始をセットして他ホストからの実行を排他する*/
	dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].config_started	/*P1020906*/
		= HVR_CONFIG_OPE_INPROGRESS;			/*P1020906*/
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
	if (rc != 0) {
		inarg.rc = RC_DSM_ERR;
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
/*P1020936 delete*/
	}
	rc = hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
	if (rc != 0) {
		inarg.rc = RC_DSM_ERR;
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
/*P1020936 delete*/
	}
/*P1010559 end*/
	
/*P1010661 delete */

	rc = 0;
	switch (inarg.type) {
	case TYPE_CONFIG:
		rc = hvr_repli_config_main(&inarg);
		break;
/*P1010118 begin*/
	case TYPE_UNCONFIG:
		rc = hvr_repli_unconfig_main(&inarg, hvrR_ptr);
		break;
/*P1010118 end*/
	default:
		break;
	}

/*P1010559 begin*/
	/*configオペレーションの開始フラグを落とす(終了する)  */
	rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		inarg.rc = RC_DSM_ERR;
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
/*P1020936 delete*/
	}
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
		&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
	/* configを完了(開始フラグを落とす) */
	dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].config_started	/*P1020906*/
		= HVR_CONFIG_OPE_NOT_EXEC;			/*P1020906*/
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		inarg.rc = RC_DSM_ERR;
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
/*P1020936 delete*/
	}
	rc = hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
	if (rc != 0) {
		inarg.rc = RC_DSM_ERR;
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
/*P1020936 delete*/
	}
/*P1010559 end*/
	/* リターン情報の設定 */
	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
/*P1010118 begin*/
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CPY_ERR,
			&trc_data2, sizeof(trc_data2));
/*P1010118 end*/
		return (-EFAULT);
	}
	
/*P1010118 begin*/
		
	/* トレース保存 */
	trc_data5.line_num = __LINE__;
	trc_data5.rc = inarg.rc;
	trc_data5.type = inarg.type;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CONFIG_RET,
		&trc_data5, sizeof(trc_data5));
/*P1010118 end*/
	return (rc);
}

/*P1021487 begin */
/*# ****************************************************************************
ホスト名からボリュームのエイリアス名を検索する
エイリアス名が空の場合、管理領域とhvr_dev_regから検索して設定する

返り値
 0:		常に正常終了

ロック
 必須条件:      無し
 確保解放:      hvdev_lock, reg_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 既にalias_name(エイリアス名)が設定されている場合は検索をスキップする

*******************************************************************************/
static int hvr_search_vol_alias_by_hostname(
	struct hvr_vol_device *hvdev,			/* i  : 管理領域を持つボリュームデバイス *//*P1021502*/
	char *hostname,					/* i  : 検索対象のホスト名 */
	char *alias_name)				/* o  : 取得したエイリアス名 */
{
	int i;						/* ループカウンタ */
	int mng_idx;					/* 管理テーブルのインデックス */
	char *vol_id;					/* ボリュームID */
	int partition;					/* パーティション番号 */
	struct hvr_rpl_host_vol_name *host_vol_entry;	/* ホスト・ボリューム名エントリ */
	int volent_found;				/* ホスト・ボリューム名エントリが見つかったか *//*P1021526*/
	unsigned long hvdev_irq;			/* hvdev_lock用スピンロックフラグ *//*P1021502*/
	unsigned long reg_irq;				/* reg_lock用スピンロックフラグ *//*P1021502*/


	/* エイリアス名が既に設定されている場合は処理をスキップ */
	if (alias_name[0] != '\0') {
		return 0;
	}

/*P1021502 delete */

	/* hvdevがNULLの場合は正常終了(通常あり得ない) */
	if (hvdev == NULL) {
		return 0;
	}
	
	vol_id = NULL;
	partition = -1;
	volent_found = 0;					/*P1021526*/

	/* 管理テーブルから対象ホスト名のエントリを検索 */
	spin_lock_irqsave(&(hvdev->hvdev_lock), hvdev_irq);	/*P1021502*/
	for (mng_idx = 0; mng_idx < HVR_RPL_MAX_DEV; mng_idx++) {
		host_vol_entry = &hvdev->rplmng->config_blk.host_vol_name[mng_idx];
		if (strncmp(host_vol_entry->host_name,
		    hostname, HVR_MAX_HOSTNAME) == 0) {
			vol_id = host_vol_entry->vol_id;
			partition = host_vol_entry->partition;
			volent_found = 1;			/*P1021526*/
			break;
		}
	}
	spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);	/*P1021502*/
	
	/* 見つからなかった場合は正常終了 */
	if (vol_id == NULL || volent_found == 0) {		/*P1021526*/
		return 0;
	}
	
	/* hvr_dev_reg(hvrvol.conf)から該当するhvdevを検索 */
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), reg_irq);	/*P1021502*/
	for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
		hvdev = hvr_dev_reg.hvr_vdev_regs[i];
		if (hvdev != NULL) {
			spin_lock(&(hvdev->hvdev_lock));	/*P1021502*/
			if (strncmp(hvdev->serial_number, vol_id, HVR_MAX_VOLUME_ID + 1) == 0 &&
			    hvdev->partition == partition) {
				strncpy(alias_name,
				    hvdev->alias,
				    HVR_MAX_ALIASNAME);
				spin_unlock(&(hvdev->hvdev_lock));	/*P1021502*/
				break;
			}
			spin_unlock(&(hvdev->hvdev_lock));	/*P1021502*/
		}
	}
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), reg_irq);	/*P1021502*/
	
	return 0;
}

/*# ****************************************************************************
擬似デバイスが複製先ボリュームで構成されているかを判定する

返り値
 1:		複製先ボリュームで構成されている
 0:		通常構成（管理テーブルにボリュームIDが登録されている）

ロック
 必須条件:      無し
 確保解放:      hrdev_lock, hvdev_lock (各hvdev)
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 管理テーブルが読み込めない場合は通常構成(0)を返す
 1vol構成と2vol構成の両方に対応

*******************************************************************************/
static int hvr_is_configured_on_replica_vol(
	struct hvr_rpl_device *hvrR_ptr)		/* i  : レプリケーション用擬似デバイス */
{
	int i;						/* ループカウンタ */
	int mng_idx;					/* 管理テーブルのインデックス */
	struct hvr_vol_device *hvdev;			/* ボリュームデバイス構造体 */
	struct hvr_rpl_host_vol_name *host_vol_entry;	/* ホスト・ボリューム名エントリ */
	int found_in_mng;				/* 管理テーブル内発見フラグ */
	int hvdev_count;				/* NULLでないhvdev数 */
	int found_count;				/* 管理テーブルに見つかったhvdev数 */
	unsigned long hrdev_irq;			/* hrdev_lock用スピンロックフラグ *//*P1021502*/
	unsigned long hvdev_irq;			/* hvdev_lock用スピンロックフラグ *//*P1021502*/

	/* hvdevs[]の全てのNULLでないエントリをチェック
	 * 1vol構成: hvdevs[0]のみ
	 * 2vol構成: hvdevs[0]とhvdevs[1]の両方
	 */
	hvdev_count = 0;
	found_count = 0;
	
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
		/* hrdev_lockを取得してhvdevs[]配列にアクセス */
		spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), hrdev_irq);	/*P1021502*/
		
		if (hvrR_ptr->hvdevs[i] == NULL) {
			spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), hrdev_irq);	/*P1021502*/
			continue;
		}
		
		hvdev_count++;
		hvdev = hvrR_ptr->hvdevs[i];
		
		spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), hrdev_irq);	/*P1021502*/
		
		spin_lock_irqsave(&(hvdev->hvdev_lock), hvdev_irq);	/*P1021502*/
		
		/* 管理テーブルが読めない場合はスキップ */
		if (hvdev->rplmng == NULL) {
			spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);	/*P1021502*/
			continue;
		}
		
		/* 管理テーブルから自ボリュームのserial_number(ボリュームID)を検索 */
		found_in_mng = 0;
		for (mng_idx = 0; mng_idx < HVR_RPL_MAX_DEV; mng_idx++) {
			host_vol_entry = &hvdev->rplmng->config_blk.host_vol_name[mng_idx];
			
			/* vol_idが空の場合はスキップ */
			if (host_vol_entry->vol_id[0] == '\0') {
				continue;
			}
			
			/* 管理テーブル内にボリュームID(serial_number)が存在するかをチェック */
			if (strncmp(host_vol_entry->vol_id,
			    hvdev->serial_number, HVR_MAX_VOLUME_ID) == 0) {
				/* 管理テーブルにボリュームIDが登録されている */
				found_in_mng = 1;
				break;
			}
		}
		
		spin_unlock_irqrestore(&(hvdev->hvdev_lock), hvdev_irq);	/*P1021502*/
		
		/* 管理テーブルに見つかった場合、カウントを増やす */
		if (found_in_mng) {
			found_count++;
		}
	}
	
	/* hvdevが1つも取得できない場合、
	 * 判定不能だが、安全側に倒して通常構成(0)を返す
	 */
	if (hvdev_count == 0) {
		return 0;
	}
	
	/* 全てのhvdevが管理テーブルに見つかった場合 = 通常構成 */
	if (found_count == hvdev_count) {
		return 0;
	}
	
	/* 全てのhvdevが管理テーブルに見つからない場合 = 複製先ボリュームで構成 */
	if (found_count == 0) {
		return 1;
	}
	
	/* 混在(一部のみ見つかる)場合は異常だが、安全側に倒して通常構成とみなす */
	return 0;
}
/*P1021487 end */

/* P1010118 begin */
/*# ****************************************************************************
 hrdevに指定されたレプリケーション用擬似デバイスのレプリ情報を
 ドライバ内のテーブルから取得する

返り値
 0:		正常終了
 -1:		異常終了

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
無し

*******************************************************************************/
int hvr_repli_rstatus(
	struct hvr_rpl_device *hvrR_ptr,	/* i  : レプリ情報取得対象の
						 *      レプリケーション用擬似デバイス
						 *      のhvr_rpl_device構造体
						 */
	struct hvr_repli_status_arg *karg)	/* i  : ioctlの引数(カーネル空間) */
{
	int			i;
	int			j;		/*P1010570*/
	int			k;		/*P1021502*/
	int			count;		/*! karg->vol_info[]の添え字用 */
	int			matched_j;	/*! 一致したrpl_host_vol_aliasのインデックス *//*P1021487*/
	int			is_replica_config;	/* 複製先ボリュームで構成されているかの判定フラグ *//*P1021487*/
	int			rpl_id_not_found_idx;	/* rpl_idを取得できなかったvol_info[]のインデックス P1021568 */
	unsigned long 		irq;		/*! スピンロック用フラグ      */

	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_dsm_cluster	*dsm_cluster;	/*P1021475*/
	struct hvr_vol_device	*search_hvdev;	/*P1021502*/
	struct hvr_vol_device	*hvdev;		/*P1021568*/
	int			dsm_host_id;
	int 			rc;
	enum hvr_cluster_stat	clst_stat;	/* クラスタ状態 *//*P1021475*/


/*P1021346 begin*/
	if (hvrR_ptr == NULL) {
		return -1;
	}
	if (hvrR_ptr->gendisk == NULL) {
		return -1;
	}
/*P1021346 end*/

	base = hvr_get_hvr_base();

/*P1021475 begin */
	/* cluster_lock(read)を取得してクラスタ状態を取得 */
	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		return (-1);
	}
	clst_stat = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
/*P1021475 end */

	/* rpl_dev_lock(read) */
	dsm_rdev = &base->dsm_table->dsm_rdev[hvrR_ptr->id];
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		return (-1);
	}
	dsm_host_id = hvr_get_dsm_host_by_hostname(base->self_host.hostname, hvrR_ptr->id);
	if (dsm_host_id == -1) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		return (-1);
	}

	/* vol_infoを0クリアする */
	memset(karg->vol_info, 0, sizeof(karg->vol_info));

	/* diff_size有効フラグを有効にしておく */
	karg->diff_size_valid = 1;				/*P1010489*/

	/* 複製先ボリュームで構成されているかを判定 */
	is_replica_config = hvr_is_configured_on_replica_vol(hvrR_ptr);	/*P1021487*//*P1021502*/

	/* hrdev_lock確保 */
	spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), irq);

	/* レプリケーション用擬似デバイスの状態を設定 */
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[i].hostname[0] != '\0') {
			switch (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[i].activity) {
			case HVR_RPL_ACT_OFFLINE:
				karg->rpl_info[i].activity = ST_OFFLINE;
				break;
			case HVR_RPL_ACT_ONLINE_PRIMARY:
				karg->rpl_info[i].activity = ST_ONLINE_PRIMARY;
				break;
			case HVR_RPL_ACT_ONLINE_SECONDARY:
				karg->rpl_info[i].activity = ST_ONLINE_SECONDARY;
				break;
			case HVR_RPL_ACT_ONLINE_STANDBY:
				karg->rpl_info[i].activity = ST_ONLINE_STANDBY;
				break;
			case HVR_RPL_ACT_ONLINE_DISABLE:
				karg->rpl_info[i].activity = ST_ONLINE_DISABLE;
				break;
			default:
				karg->diff_size_valid = 0;	/*P1010489*/
				karg->rc = RC_ERROR;
				hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
				spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
				return (0);
				break;
			}
			/* ホスト名を設定 */
			strncpy(karg->rpl_info[i].host_name,
				dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[i].hostname,
				HVR_MAX_HOSTNAME);

/*P1021568 delete*/
		}
	}
	
	/* レプリケーション用擬似デバイスの同期化状態を設定 */
	switch (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status) {
	case HVR_RPL_STATE_SYNC:
		karg->rpl_status = ST_RSYNC;
		break;
	case HVR_RPL_STATE_SYNCING:
		karg->rpl_status = ST_RSYNCING;
		break;
	case HVR_RPL_STATE_STALE:
		karg->rpl_status = ST_RSTALE;
		break;
	default:
		karg->diff_size_valid = 0;			/*P1010489*/
		karg->rc = RC_ERROR;
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
		return (0);
		break;
	}
	
	/* 擬似デバイスの閉塞状態を取得する */
/*P1021375 begin */
	/* 表示用statusは DSM blockade と self_blockade の合成で決定する */
	if ((dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade == HVR_RPL_BLOCKADE) ||
		(hvrR_ptr->self_blockade == HVR_RPL_BLOCKADE)) {
		karg->blockade = ST_BLOCKADE;
	} else if ((dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade == HVR_RPL_UNBLOCKADE) &&
		(hvrR_ptr->self_blockade == HVR_RPL_UNBLOCKADE)) {
		karg->blockade = ST_UNBLOCKADE;
	} else {
		karg->rc = RC_ERROR;
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
		return (0);
	}
/*P1021375 end */
	
	/*P1010570 delete*/
	
	/* VOLのレプリ情報の有効エントリ数を設定 */
	karg->vol_num = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count;
	
//	/* rootfs向けミラーの管理領域があるパーティションを取得する。*/
//	hsd_get_mngofs_part(hdev, karg);

//	/* rootfs向けミラーの場合、管理領域のオフセットを格納する。*/
//	if (hdev->minfo.minfo_mirror.mrmng_offset !=
//	    HSDRVL_MIRROR_MNG_OFFSET_NO_ROOTFS) {
//		karg->mirror_mng_offset =
//		    hdev->minfo.minfo_mirror.mrmng_offset;
//	}

	/* レプリケーション用擬似デバイスの容量を設定 */
	karg->capacity = get_capacity(hvrR_ptr->gendisk);	/*P1010123*/

//	karg->hdp_valid = hdev->hdp_support;
/*P1010123 begin*/
	/* レプリケーション用擬似デバイスの差分の量を設定 */
	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count == 1) {
		karg->diff_size = 0;
	} else {
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status == HVR_RPL_STATE_SYNC) {
			karg->diff_size = 0;
		} else {
			karg->diff_size = karg->capacity;
		}
	}
/*P1010123 end*/
//	rc = hsd_mirror_mstatus_diff_size(hdev, karg);
//	if (rc != 0) {
//		karg->rc = RC_ERROR;
//		spin_unlock_irqrestore(hdev->hdev_lock, irq);
//		return (0);
//	}

	/* レプリケーション用擬似デバイスの動作制御オプションの値を設定 */
	karg->diff_sync  = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].control_opt.diff_sync;	/*P1020734*/
//	karg->diff_thold = hvrR_ptr->rinfo.control_opt.diff_thold;
//	karg->self_recv  = hvrR_ptr->rinfo.control_opt.self_recv;
	
//	karg->self_recv_sz = hvrR_ptr->rinfo.control_opt.self_recv_sz;
//	karg->auto_online  = hvrR_ptr->rinfo.control_opt.auto_online;
//	karg->cfg_on_replica = hvrR_ptr->rinfo.control_opt.cfg_on_replica;

	/*! real_dev_statusが0のままだとlistオペレーションで
	 *  disableと解釈するため、-1で初期化する
	 */
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
		karg->vol_info[i].real_dev_status = -1;
	}
	count = 0;

/*P1021502 delete */

/*P1021568 begin*/
	/* 擬似デバイスが2vol構成だが他ホストに接続されているボリュームの管理領域が読み取れないことで
	 * rpl_idを取得できなかったvol_info[]のインデックスの保持用変数を初期化する*/
	rpl_id_not_found_idx = -1;
/*P1021568 end*/

	/* VOLのレプリ情報を設定 */
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
/*P1010570 begin*/
		/* 擬似デバイスが構成されているホスト名が空なら
		 * 表示対象外のため、次を処理する
		 */
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[i].hostname[0] == '\0') {
			continue;
		}

/*P1021487 begin */
		/* まずホスト名一致を優先的に探索 */
		matched_j = -1;
		
		/* ホスト名が設定されているエントリから一致を探す */
		for (j = 0; j < HVR_RPL_MAX_DEV; j++) {
			if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[j].host_name[0] != '\0') {
				/* 擬似デバイスが構成されているホスト名と
				 * 擬似デバイスを構成するボリュームが接続するホスト名が同じ場合
				 * ボリュームの情報をコマンドへ返す構造体に設定する。
				 */
				rc = strncmp(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[i].hostname,
				    dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[j].host_name,
				    HVR_MAX_HOSTNAME);
				if (rc == 0) {
					matched_j = j;
					break;
				}
			}
		}
		
		/* ホスト名一致が見つからなかった場合、
		 * ホスト名が空のエントリを探して対応付ける
		 * （config時にペアが見つからなかった場合）
		 */
		if (matched_j < 0) {
			for (j = 0; j < HVR_RPL_MAX_DEV; j++) {
				if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[j].host_name[0] == '\0') {
					matched_j = j;
					break;
				}
			}
		}
/*P1021487 end */

		if (matched_j >= 0) {				/*P1021487*/
			j = matched_j;				/*P1021487*/

			/* VOL状態の設定 */
			switch (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].real_dev_status[j]) {
			case HVR_RPL_VOLSTATE_NONE:
				/* エントリ[i]は未使用 */
				continue;
				
			case HVR_RPL_VOLSTATE_SYNC:
				karg->vol_info[i].real_dev_status = ST_SYNC;
				break;
			
			case HVR_RPL_VOLSTATE_STALE:
				karg->vol_info[i].real_dev_status = ST_STALE;
				break;
				
			default:
				/* 矛盾検出 */
				karg->diff_size_valid = 0;	/*P1010489*/
				karg->rc = RC_ERROR;
				hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
				spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
				return (0);
			}
/*P1010519 delete*/

			/* レプリ構成ボリュームのエイリアス名の設定 */
			strncpy(karg->vol_info[i].alias_name,
			    dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[j].alias,
			    HVR_MAX_ALIASNAME);

/*P1021487 begin */
			/* Ready(S)状態でrpl_count==1（複製EBSのみconfig）
			 * かつ管理領域未読込の場合にunknown表示
			 * （大阪1AZのような複製ボリュームからの単独ホスト構成時）
			 */
			if ((clst_stat == HVR_CLST_STAT_READY_S) &&
			    (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count == 1) &&
			    (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[j].alias[0] == '\0')) {
				snprintf(karg->vol_info[i].alias_name,
				    HVR_MAX_ALIASNAME + 1,
				    "vol%d" HVR_RPL_UNKNOWN, j + 1);
			}

/*P1021487 end */

/*P1021502 begin */
			/* エイリアス名が空の場合、管理領域とhvr_dev_regから検索して更新 */
			if (karg->vol_info[i].alias_name[0] == '\0') {
				/* hrdev_lock保護下でhvdevs[]から管理領域を持つhvdevを取得 */
				search_hvdev = NULL;
				for (k = 0; k < HVR_RPL_MAX_DEV; k++) {
					if (hvrR_ptr->hvdevs[k] != NULL &&
					    hvrR_ptr->hvdevs[k]->rplmng != NULL) {
						search_hvdev = hvrR_ptr->hvdevs[k];
						break;
					}
				}
				
				/* ロック順序違反を回避するため、hrdev_lockを一時解放 */
				spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
				
				/* 管理領域とhvr_dev_regから検索 */
				hvr_search_vol_alias_by_hostname(search_hvdev,
				    dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[i].hostname,
				    karg->vol_info[i].alias_name);
				
				spin_lock_irqsave(&(hvrR_ptr->hrdev_lock), irq);
			}
/*P1021502 end */

			/* rpl_host_vol_aliasのhost_nameが設定されている場合はそれを使用、
			 * 空の場合はrdev_each_hostのhostnameを使用
			 */
			if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[j].host_name[0] != '\0') {
				strncpy(karg->vol_info[i].host_name,
				    dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[j].host_name,
				    HVR_MAX_HOSTNAME);
			} else {									/*P1021487*/
				strncpy(karg->vol_info[i].host_name,					/*P1021487*/
				    dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[i].hostname,	/*P1021487*/
				    HVR_MAX_HOSTNAME);							/*P1021487*/
			}										/*P1021487*/

/*P1021568 begin*/
			/* エイリアス名が一致するhvdevのrpl_idを設定する */
			hvdev = hvr_get_vdev_by_alias(karg->vol_info[i].alias_name);
			if (hvdev != NULL) {
				if(hvdev->hrdev != NULL) {
					karg->vol_info[i].rpl_id = hvdev->rpl_id;
				} else {
					/* ここに入るケースでは、2vol構成の擬似デバイスかつ
					 * 以下のいずれかに当てはまるため
					 * そのvdevのボリュームの管理領域から
					 * 正しいrpl_idをvdev->rpl_idに設定できていない。
					 *   a. 1AZ構成で起動(Ready(S)で起動)した場合
					 *   b. 他ホストに接続されている側のボリュームの
					 *      管理領域の読み取りが失敗した場合
					 * rpl_idを設定できないためvol_info[i]添え字を保持しておき
					 * 後で正しいrpl_idを設定できた要素からrpl_idを設定する。
					 * なお、1vol構成の場合は擬似デバイスが構成されている
					 * ホスト名が空になるためここには入らない */
					rpl_id_not_found_idx = i;
				}
			}
/*P1021568 end*/

			count++;
			
			/* 複製先構成でない（通常の1vol構成）場合のみ、
			 * rpl_countに達したらループを終了する。
			 * 複製先構成（大阪1AZ等）の場合は、管理領域未読込の
			 * ボリューム情報も表示するためループを継続する。
			 */
			if (is_replica_config == 0 &&		/*P1021487*/
			    count == dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count) {
				break;
			}
		}
/*P1010570 end*/
	}

/*P1021568 begin*/
	/* ホストに接続されているボリュームのrpl_idを基に
	 * ホストに接続されていないボリュームのrpl_idを設定する */
	if (rpl_id_not_found_idx != -1) {
		i = (rpl_id_not_found_idx + 1) % 2;
		karg->vol_info[rpl_id_not_found_idx].rpl_id = (karg->vol_info[i].rpl_id + 1) % 2;
	}
/*P1021568 end*/
	
	karg->rc = RC_SUCCESS;
	
	hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
	/* hdev_lock解放 */
	spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
	return (0);
}

/*# ****************************************************************************
hvdevに指定されたVOLのレプリケーション情報をドライバ内のテーブルから取得する

返り値
 0:		正常終了
 -1:		異常終了

ロック
 必須条件:      無し
 確保解放:      hdevのhdev_lock 
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
無し

*******************************************************************************/
int hvr_repli_vstatus(
	struct hvr_vol_device *hvdev,		/* i  : レプリ情報取得対象のVOLの
						 *      hvr_vol_device構造体
						 */
	struct hvr_repli_status_arg *karg)	/* i  : ioctlの引数(カーネル空間) */
{
	unsigned long 		irq;		/*! スピンロック用フラグ */
	int			rpl_id;		/*! 情報取得対象VOLのレプリID */
	int			pair_rpl_id;	/*! 情報取得対象VOLのペアのVOLのレプリID */
	int			rc;
	struct hvr_rpl_device	*hvrR_ptr;	/*! レプリケーション用擬似デバイス */
	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	int			dsm_host_id;
	struct hvr_dsm_cluster	*dsm_cluster;


	memset(karg->repli_name, 0, sizeof(karg->repli_name));
	karg->capacity = 0;
	karg->diff_size_valid = 0;
	karg->diff_size = 0;
	karg->self_recv = 0;
	karg->self_recv_sz = 0;
	karg->diff_sync = 0;
	karg->diff_thold = 0;
	karg->auto_online = 0;
	karg->cfg_on_replica = 0;
	karg->detail_errcode = 0;
	karg->rc = 0;
	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;
	
	/* vol_infoを0クリアする */
	memset(karg->vol_info, 0, sizeof(karg->vol_info));

	/* cluster_lock(read) */
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		return (-1);
	}

	/* hvdev_lock確保 */
	spin_lock_irqsave(&(hvdev->hvdev_lock), irq);
	
	if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
		vdev_dsm[hvdev->dev_id].real_dev_status == ST_DISABLE) {
		/* レプリケーション状態がdisableの場合 */
		karg->rpl_info[0].activity = ST_NOREPLI;
		karg->rpl_status = ST_NOREPLI;
		karg->vol_num    = 1;
		
		strncpy(karg->vol_info[0].alias_name,
			karg->devname,
			sizeof(karg->vol_info[0].alias_name));
		
		strncpy(karg->vol_info[0].host_name,
			karg->host_name,
			sizeof(karg->vol_info[0].host_name));
		
		karg->vol_info[0].rpl_id = 0;
		karg->vol_info[0].real_dev_status = ST_DISABLE;
		
		/* hvdev_lock解放 */
		spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
		
	} else if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
			 vdev_dsm[hvdev->dev_id].real_dev_status ==
			 	ST_FREE) {
		if (hvdev->hrdev == NULL) {
			/* レプリケーション状態がfreeの場合 */
			karg->rpl_info[0].activity = ST_NOREPLI;
			karg->rpl_status = ST_NOREPLI;
			karg->vol_num    = 1;
			
			strncpy(karg->vol_info[0].alias_name,
				karg->devname,
				sizeof(karg->vol_info[0].alias_name));
			
			strncpy(karg->vol_info[0].host_name,
				karg->host_name,
				sizeof(karg->vol_info[0].host_name));
			
			karg->vol_info[0].rpl_id = hvdev->rpl_id;
			karg->vol_info[0].real_dev_status = ST_FREE;
			
			/* hvdev_lock解放 */
			spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
		} else {
			/* レプリケーション状態がsync、syncingまたはstaleの場合 */
			hvrR_ptr = hvdev->hrdev;
			
			spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
			
			/* rpl_dev_lock(read) */
			dsm_rdev = &base->dsm_table->dsm_rdev[hvrR_ptr->id];
			rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
			if (rc != 0) {
				hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
				return (-1);
			}
			dsm_host_id = hvr_get_dsm_host_by_hostname(base->self_host.hostname, hvrR_ptr->id);
			if (dsm_host_id == -1) {
				hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
				hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
				return (-1);
			}
			
			spin_lock_irqsave(&(hvdev->hvdev_lock), irq);
			strncpy(karg->repli_name, hvrR_ptr->devname,
				sizeof(karg->repli_name));
			
			/* レプリケーション用擬似デバイスの状態を設定 */
			switch (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity) {
			case HVR_RPL_ACT_OFFLINE:
				karg->rpl_info[0].activity = ST_OFFLINE;
				break;
			case HVR_RPL_ACT_ONLINE_PRIMARY:
				karg->rpl_info[0].activity = ST_ONLINE_PRIMARY;
				break;
			case HVR_RPL_ACT_ONLINE_SECONDARY:
				karg->rpl_info[0].activity = ST_ONLINE_SECONDARY;
				break;
			case HVR_RPL_ACT_ONLINE_STANDBY:
				karg->rpl_info[0].activity = ST_ONLINE_STANDBY;
				break;
			case HVR_RPL_ACT_ONLINE_DISABLE:
				karg->rpl_info[0].activity = ST_ONLINE_DISABLE;
				break;
			default:
				karg->rc = RC_ERROR;
				spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
				hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
				hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
				return (0);
				break;
			}
			
			/* レプリケーション用擬似デバイスの同期化状態を設定 */
			switch (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status) {
			case HVR_RPL_STATE_SYNC:
				karg->rpl_status = ST_RSYNC;
				break;
			case HVR_RPL_STATE_SYNCING:
				karg->rpl_status = ST_RSYNCING;
				break;
			case HVR_RPL_STATE_STALE:
				karg->rpl_status = ST_RSTALE;
				break;
			default:
				karg->rc = RC_ERROR;
				spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
				hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
				hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
				return (0);
				break;
			}
			
			karg->vol_num = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count;
			
			rpl_id = hvdev->rpl_id;
			karg->vol_info[0].rpl_id = rpl_id;
			pair_rpl_id = 1 - rpl_id;
			
			strncpy(karg->vol_info[0].alias_name,
				dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[dsm_host_id].alias,
				sizeof(karg->vol_info[0].alias_name));
			
			strncpy(karg->vol_info[0].host_name,
				dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[dsm_host_id].host_name,
				sizeof(karg->vol_info[0].host_name));
			
			if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].real_dev_status[rpl_id] == HVR_RPL_VOLSTATE_SYNC) {
				karg->vol_info[0].real_dev_status = ST_SYNC;
			} else  {
				karg->vol_info[0].real_dev_status = ST_STALE;
			}
			
			/* 2VOLからhvrRが構成されている場合、
			 * ペアのVOLの情報をvol_info[1]に設定する。
			 */
			if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count == 2) {
				karg->vol_info[1].rpl_id = pair_rpl_id;
				
				strncpy(karg->vol_info[1].alias_name,
					dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[1 - dsm_host_id].alias,
					sizeof(karg->vol_info[1].alias_name));
				
				strncpy(karg->vol_info[1].host_name,
					dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[1 - dsm_host_id].host_name,
					sizeof(karg->vol_info[1].host_name));
				
				if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].real_dev_status[pair_rpl_id]
					== HVR_RPL_VOLSTATE_SYNC) {
					karg->vol_info[1].real_dev_status = ST_SYNC;
				} else  {
					karg->vol_info[1].real_dev_status = ST_STALE;
				}
			}
			/* レプリケーション用擬似デバイスの
			 * 動作制御オプションの値を設定
			 */
			karg->self_recv    = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].control_opt.self_recv;	/*P1020734*/
			karg->self_recv_sz = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].control_opt.self_recv_sz;	/*P1020734*/
			karg->diff_sync    = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].control_opt.diff_sync;	/*P1020734*/
			karg->diff_thold   = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].control_opt.diff_thold;	/*P1020734*/
			karg->auto_online  = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].control_opt.auto_online;	/*P1020734*/
			karg->cfg_on_replica = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].control_opt.cfg_on_replica;	/*P1020734*/
			
			/* hvdev_lock解放 */
			spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		}
	}
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
	
	karg->rc = RC_SUCCESS;
	return (0);
}

/*# ****************************************************************************
レプリケーション用ioctl関数のHVR_REPLI_STATUSコマンド処理

返り値
 0		正常終了
 -EFAULT	ioctl引数のコピー失敗

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること
*******************************************************************************/
int hvr_ioctl_repli_status(
	void __user * arg) 	/* i/o  : ioctlへの引数	*/
{
	struct hvr_rpl_device		*hvrR_ptr;	/*! hrdevのアドレス */
	struct hvr_vol_device		*hvdev_ptr;	/*! hvdevのアドレス */
	int				retcode;	/*! 本関数のリターンコード */
	struct hvr_repli_status_arg	inarg;		/*! ioctl関数引数格納領域 */
	int				line_num;	/*! エラー発生行 */
	int				rc;
	unsigned long			irq;		/*! スピンロック用フラグ */
	struct hvr_base			*base;
	struct hvr_connection		*conn;
	struct hvr_host			*host;

	struct hvr_t_ioctl_repli_status_enter		trc_data1;
	struct hvr_t_ioctl_repli_cpy_err		trc_data2;
	struct hvr_t_ioctl_repli_type_err		trc_data3;
	struct hvr_t_ioctl_repli_no_host_err		trc_data4;
	struct hvr_t_ioctl_repli_cluster_stat_err	trc_data5;
	struct hvr_t_ioctl_repli_no_conn_err		trc_data6;
	struct hvr_t_ioctl_repli_conn_stat_err		trc_data7;
	struct hvr_t_ioctl_repli_nordev_err		trc_data8;
	struct hvr_t_ioctl_repli_novdev_err		trc_data9;
	struct hvr_t_ioctl_repli_status_ret		trc_data10;

	struct hvr_dsm_cluster	*dsm_cluster;
	enum hvr_cluster_stat	save_clst_stat;		/*P1021411*/

	memset((void *)&trc_data1, 0, sizeof(trc_data1));	/*P1021524*/
	memset((void *)&trc_data2, 0, sizeof(trc_data2));	/*P1021524*/
	memset((void *)&trc_data3, 0, sizeof(trc_data3));	/*P1021524*/
	memset((void *)&trc_data4, 0, sizeof(trc_data4));	/*P1021524*/
	memset((void *)&trc_data5, 0, sizeof(trc_data5));	/*P1021524*/
	memset((void *)&trc_data6, 0, sizeof(trc_data6));	/*P1021524*/
	memset((void *)&trc_data7, 0, sizeof(trc_data7));	/*P1021524*/
	memset((void *)&trc_data8, 0, sizeof(trc_data8));	/*P1021524*/
	memset((void *)&trc_data9, 0, sizeof(trc_data9));	/*P1021524*/
	memset((void *)&trc_data10, 0, sizeof(trc_data10));	/*P1021524*/

	retcode   = 0;
	line_num  = 0;
	hvrR_ptr  = NULL;
	hvdev_ptr = NULL;

	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_STATUS_ENTER,
		&trc_data1, sizeof(trc_data1));

	/* ユーザ空間内の引数をカーネル空間にコピーする */
	rc = copy_from_user(&inarg, arg, sizeof(inarg));
	if (rc != 0) {
		retcode  = -EFAULT;
		line_num = __LINE__;

		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CPY_ERR,
			&trc_data2, sizeof(trc_data2));

		goto err_trace;
	}

	inarg.detail_errcode = 0;

	/*引数チェック*/
	switch (inarg.type) {
	case TYPE_STAT_RPL:
	case TYPE_STAT_VOL:
	case TYPE_STAT_VOL_IO:
		inarg.rc = RC_SUCCESS;
		break;
	default:
		inarg.rc = RC_INVALID_TYPE;

		/* トレース保存 */
		trc_data3.line_num = __LINE__;
		trc_data3.rc = RC_INVALID_TYPE;
		trc_data3.type = inarg.type;
		trc_data3.vol_num = 0;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_TYPE_ERR,
			&trc_data3, sizeof(trc_data3));

		/* リターン情報の設定 */
		goto err_ucopy;
		break;
	}

	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
	
	if ((inarg.type == TYPE_STAT_VOL) ||
	    (inarg.type == TYPE_STAT_VOL_IO)) {
		/* 指定されたホストが定義されているか */
		host = hvr_get_host_by_hostname(inarg.host_name);
		
		if (host == NULL) {
			/* 指定されたホストの定義がない */
			inarg.rc = RC_ENOENT_HOST;			/*P1010537*/
			spin_unlock_irqrestore(&base->base_lock, irq);

			trc_data4.line_num = __LINE__;
			trc_data4.rc = RC_ENOENT_HOST;			/*P1010537*/
			strncpy(trc_data4.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NO_HOST_ERR,
				&trc_data4, sizeof(trc_data4));

			/* リターン情報の設定 */
			goto err_ucopy;
		}
	}
	spin_unlock_irqrestore(&base->base_lock, irq);
	
	/* cluster_lock(read) */
	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
/*P1020936 begin*/
		inarg.rc = RC_DSM_ERR;
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			retcode  = -EFAULT;
			line_num = __LINE__;
			goto err_trace;
		}
/*P1020936 end*/
	}
	save_clst_stat = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;   /*P1021411*/
	/* クラスタの状態がready,ready(E),ready(S),error以外の場合はエラー *//*P1020742*//*P1021411*/
	if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=
		HVR_CLST_STAT_READY &&				   /*P1020742*/
	    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=  /*P1020742*/
		HVR_CLST_STAT_ERROR &&				   /*P1020742*/
	    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=  /*P1020742*/
		HVR_CLST_STAT_READY_E &&			   /*P1020742*//*P1021411*/
	    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=  /*P1021411*/
		HVR_CLST_STAT_READY_S) {			   /*P1021411*/
		/* 状態不正 */
		inarg.rc = RC_CLST_STATUS;		/*P1020970*/
		trc_data5.clst_stat =
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
		
		trc_data5.line_num = __LINE__;
		trc_data5.rc = RC_CLST_STATUS;		/*P1020970*/
		strncpy(trc_data5.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CLUSTER_STAT_ERR,
			&trc_data5, sizeof(trc_data5));

		/* リターン情報の設定 */
		goto err_ucopy;
	}
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
	spin_lock_irqsave(&base->base_lock, irq);
	
	if ((inarg.type == TYPE_STAT_VOL) ||
	    (inarg.type == TYPE_STAT_VOL_IO)) {
		if (save_clst_stat != HVR_CLST_STAT_READY_S) {		/*P1021411*/
			/* 指定されたホストのconnectionの接続状態がreadyか */
			conn = hvr_get_connection_by_hostname(inarg.host_name);
			
			if (conn == NULL) {
				/* 構成不正 */
				inarg.rc = RC_CONN_NOT_READY;		/*P1020970*/
				spin_unlock_irqrestore(&base->base_lock, irq);
				
				trc_data6.line_num = __LINE__;
				trc_data6.rc = RC_CONN_NOT_READY;		/*P1020970*/
				strncpy(trc_data6.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NO_CONN_ERR,
					&trc_data6, sizeof(trc_data6));
				
				/* リターン情報の設定 */
				goto err_ucopy;
			}
			
			if (conn->stat != HVR_CON_STAT_READY) {
				/* 状態不正 */
				inarg.rc = RC_CONN_NOT_READY;		/*P1020970*/
				spin_unlock_irqrestore(&base->base_lock, irq);
				
				trc_data7.line_num = __LINE__;
				trc_data7.rc = RC_CONN_NOT_READY;	/*P1020970*/
				strncpy(trc_data7.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
				trc_data7.conn_stat = conn->stat;
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CONN_STAT_ERR,
					&trc_data7, sizeof(trc_data7));
				
				/* リターン情報の設定 */
				goto err_ucopy;
			}
		}							/*P1021411*/
	}
	spin_unlock_irqrestore(&base->base_lock, irq);

	if (inarg.type == TYPE_STAT_RPL) {
		/* 指定された擬似デバイス名からhrdev構造体を取得する */
		spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
		hvrR_ptr = hvr_get_rdev_by_rpl_devname(inarg.devname);
		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
		
		if (hvrR_ptr == NULL) {
			/* hrdev構造体が見つからない */
			inarg.rc = RC_ENOENT_RPL;		/*P1010131*/

			trc_data8.line_num = __LINE__;
			trc_data8.rc = RC_ENOENT_RPL;		/*P1010131*/
			strncpy(trc_data8.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
			//strncpy(trc_data8.hrdev_alias_name, inarg.alias_name, HVR_MAX_ALIASNAME);
			strncpy(trc_data8.hrdev_repli_name, inarg.devname, HVR_MAX_REPLI_DEVICENAME);
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NORDEV_ERR,
			&trc_data8, sizeof(trc_data8));

			/* リターン情報の設定 */
			goto err_ucopy;
		}
	} else {
		/* 指定されたエイリアス名からhvdev構造体を取得する */
		hvdev_ptr = hvr_get_vdev_by_alias(inarg.devname);
		
		if (hvdev_ptr == NULL) {
			/* hvdev構造体が見つからない */
			inarg.rc = RC_ENOENT_VOL;		/*P1010131*/

			trc_data9.line_num = __LINE__;
			trc_data9.rc = RC_ENOENT_VOL;		/*P1010131*/
			strncpy(trc_data9.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
			//strncpy(trc_data9.hrdev_alias_name, inarg.alias_name, HVR_MAX_ALIASNAME);
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NOVDEV_ERR,
				&trc_data9, sizeof(trc_data9));

			/* リターン情報の設定 */
			goto err_ucopy;
		}
/*P1010537 begin*/
		/* 指定されたvolが指定されたホストに接続されているかを確認 */
		rc = hvr_check_host_and_volume(host, hvdev_ptr);
		if (rc < 0){
			inarg.rc = RC_ENOENT_VOL;
			trc_data9.line_num = __LINE__;
			trc_data9.rc = RC_ENOENT_VOL;
			strncpy(trc_data9.host_name, inarg.host_name, HVR_MAX_HOSTNAME);
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_NOVDEV_ERR,
				&trc_data9, sizeof(trc_data9));

			/* リターン情報の設定 */
			goto err_ucopy;
		}
/*P1010537 end*/
	}

	switch (inarg.type) {
	case TYPE_STAT_RPL:
/*P1021346 begin*/
		if (hvr_repli_rstatus(hvrR_ptr, &inarg) != 0) {
			inarg.rc = RC_ERROR;
			line_num = __LINE__;
			goto err_ucopy;
		}
/*P1021346 end*/
		break;
	case TYPE_STAT_VOL:
/*P1021346 begin*/
		if (hvr_repli_vstatus(hvdev_ptr, &inarg) != 0) {
			inarg.rc = RC_ERROR;
			line_num = __LINE__;
			goto err_ucopy;
		}
/*P1021346 end*/
		break;
	case TYPE_STAT_VOL_IO:
//		rc = hvr_repli_viostatus(hvdev_ptr, &inarg);
		break;
	default:
		break;
	}

	/* リターン情報の設定 */
	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
		retcode  = -EFAULT;
		line_num = __LINE__;
		goto err_trace;
	}

	memset((void *)&trc_data10, 0, sizeof(trc_data10));
	trc_data10.cmd      = 0; /*HVR_REPLI_STATUS*/
	trc_data10.arg_rc   = inarg.rc;
	trc_data10.type     = inarg.type;
	trc_data10.line_num = line_num;
	trc_data10.rc       = 0;
	//trc_data10.hvrR   = hvrR_ptr;
	//trc_data10.vol    = hvdev_ptr;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_STATUS_RET,
		&trc_data10, sizeof(trc_data10));

	/* 正常終了時の独自トレースを出力する */
	return (0);

err_trace:
	memset((void *)&trc_data10, 0, sizeof(trc_data10));
	trc_data10.cmd      = 0; /*HVR_REPLI_STATUS*/
	trc_data10.arg_rc   = inarg.rc;
	trc_data10.type     = inarg.type;
	trc_data10.line_num = line_num;
	trc_data10.rc       = retcode;
	//trc_data10.hvrR	  = hvrR_ptr;
	//trc_data10.vol	  = hvdev_ptr;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_STATUS_RET,
		&trc_data10, sizeof(trc_data10));

	/* エラー終了時の独自トレースを出力する */
	return (retcode);

err_ucopy:
	memset((void *)&trc_data10, 0, sizeof(trc_data10));
	trc_data10.cmd      = 0; /*HVR_REPLI_STATUS*/
	trc_data10.arg_rc   = inarg.rc;
	trc_data10.type     = inarg.type;
	trc_data10.line_num = line_num;
	trc_data10.rc       = retcode;
	//trc_data10.hvrR	  = hvrR_ptr;
	//trc_data10.vol	  = hvdev_ptr;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_STATUS_RET,
		&trc_data10, sizeof(trc_data10));

	/* エラー時のリターン情報の設定 */
	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
		return (-EFAULT);
	}
	return (0);
}

/*# ****************************************************************************
 hrdevに指定されたレプリケーション用擬似デバイスのレプリ情報を
 ドライバ内のテーブルから取得する

返り値
 0:		正常終了
 -1:		異常終了

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
無し

*******************************************************************************/
int hvr_repli_devlist(
	struct hvr_repli_devlist *karg)		/* i  : ioctlの引数(カーネル空間) */
{
	int			i;
	int			count;		/*! karg->dev_list[]の添え字用  */
	struct hvr_rpl_device	*hvrR_ptr;	/*! 擬似デバイスのhvdevポインタ */
	unsigned long 		irq;		/*! スピンロック用フラグ        */
	unsigned long 		save_irq;	/*! スピンロック用フラグ        */
	struct hvr_base		*base;		/*! base構造体 */
	struct hvr_dsm_cluster	*dsm_cluster;
	int vdev_id;
	int rc;

	struct hvr_t_repli_devlist trc_data;

	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, save_irq);
	dsm_cluster = &base->dsm_table->dsm_cluster;
	spin_unlock_irqrestore(&base->base_lock, save_irq);
	
	trc_data.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_DEVLIST,
		&trc_data, sizeof(trc_data));
	
	/* vol_infoを0クリアする */
	memset(karg->dev_list, 0, sizeof(karg->dev_list));
	
	count = 0;
	if (karg->type == TYPE_STAT_RPL_LIST) {
		/* 擬似デバイスの個数、デバイス名の一覧を格納 */
		/* reg_lock確保 */
		spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
		for (i = 0; i < HVR_MAX_RPL_DEV; i++) {
			if (hvr_dev_reg.hvr_rdev_regs[i] != NULL) {
				hvrR_ptr = hvr_dev_reg.hvr_rdev_regs[i];
				strncpy(karg->dev_list[count].devname,
					hvrR_ptr->devname,
					HVR_MAX_REPLI_DEVICENAME);
				
				/*! 擬似デバイス時はホスト名は不要 */
				karg->dev_list[count].host_name[0] = '\0';
				count = count + 1;
			}
		}
		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
	} else {
		/* hvrdが管理するVOLの個数、
		 * エイリアス、ホスト名の一覧を格納
		 */
		/* cluster_lock(read) */
		rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, 
				    HVR_R_LOCK_TIMEOUT, 0);
		if (rc != 0) {
			karg->rc = RC_DSM_ERR;				/*P1020936*/
			return (-1);
		}
		
		for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
			if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_ids[i] ==	/*P1010438*/
				HVR_DEV_ID_IN_USE) {			/*P1010438*/
				vdev_id = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].	/*P1010438*/
						vdev_dsm[i].vdev_id;;	/*P1010438*/
				
				/* VOLのエイリアスを格納 */
				strncpy(karg->dev_list[count].devname,
					dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vdev_id].alias,
					HVR_MAX_ALIASNAME);

				strncpy(karg->dev_list[count].host_name,
					dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[vdev_id].host_name,
					HVR_MAX_HOSTNAME);
				count = count + 1;
			}
		}
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
	}
	/* 管理している擬似デバイス数、またはボリューム数を格納 */
	karg->dev_cnt = count;
	karg->rc = RC_SUCCESS;
	
	trc_data.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_DEVLIST,
		&trc_data, sizeof(trc_data));

	return (0);
}

/*# ****************************************************************************
レプリケーション用ioctl関数のHVR_REPLI_LISTコマンド処理

返り値
 0		正常終了
 -EFAULT	ioctl引数のコピー失敗

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること
*******************************************************************************/
int hvr_ioctl_repli_list(
	void __user * arg) 	/* i/o  : ioctlへの引数	*/
{
	struct hvr_repli_devlist	*inarg;
					/*! ioctl関数引数格納領域 */
	int		retcode;	/*! 本関数のリターンコード */
	int		line_num;	/*! エラー発生行 */
	int		rc;		/*! 本関数内でコールする関数の返り値 */
	unsigned int	size;		/*! 確保する領域サイズ */
	struct hvr_base	*base;

	struct hvr_t_ioctl_repli_list_enter		trc_data1;
	struct hvr_t_ioctl_repli_mem_alloc_err		trc_data2;
	struct hvr_t_ioctl_repli_cpy_err		trc_data3;
	struct hvr_t_ioctl_repli_type_err		trc_data4;
	struct hvr_t_ioctl_repli_cluster_stat_err	trc_data5;
	struct hvr_t_ioctl_repli_list_ret		trc_data6;
	struct hvr_t_ioctl_repli_list_err		trc_data7;

	struct hvr_dsm_cluster	*dsm_cluster;

	memset((void *)&trc_data1, 0, sizeof(trc_data1));	/*P1021524*/
	memset((void *)&trc_data2, 0, sizeof(trc_data2));	/*P1021524*/
	memset((void *)&trc_data3, 0, sizeof(trc_data3));	/*P1021524*/
	memset((void *)&trc_data4, 0, sizeof(trc_data4));	/*P1021524*/
	memset((void *)&trc_data5, 0, sizeof(trc_data5));	/*P1021524*/
	memset((void *)&trc_data6, 0, sizeof(trc_data6));	/*P1021524*/
	memset((void *)&trc_data7, 0, sizeof(trc_data7));	/*P1021524*/

	rc = 0;
	size = 0;
	retcode   = 0;
	line_num  = 0;

	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_LIST_ENTER,
		&trc_data1, sizeof(trc_data1));

	size = sizeof(struct hvr_repli_devlist);
	inarg = (struct hvr_repli_devlist *)kmalloc(size, GFP_KERNEL);
	if (inarg == NULL) {
		trc_data2.line_num = __LINE__;
		trc_data2.alloc_size = size;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_MEM_ALLOC_ERR,
			&trc_data2, sizeof(trc_data2));

		return (-EFAULT);
	}
	
	/* 結果格納領域を0クリアする */
	memset(inarg, 0, sizeof(struct hvr_repli_devlist));

	/* ユーザ空間内の引数をカーネル空間にコピーする */
	rc = copy_from_user(inarg, arg, sizeof(struct hvr_repli_devlist));
	if (rc != 0) {
		retcode  = -EFAULT;
		line_num = __LINE__;

		/* トレース保存 */
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -EFAULT;
		trc_data3.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CPY_ERR,
			&trc_data3, sizeof(trc_data3));

		goto err_trace;
	}

	inarg->detail_errcode = 0;

	/*引数チェック*/
	switch (inarg->type) {
	case TYPE_STAT_RPL_LIST:
	case TYPE_STAT_VOL_LIST:
		inarg->rc = RC_SUCCESS;
		break;
	default:
		inarg->rc = RC_INVALID_TYPE;

		/* トレース保存 */
		trc_data4.line_num = __LINE__;
		trc_data4.rc = RC_INVALID_TYPE;
		trc_data4.type = inarg->type;
		trc_data4.vol_num = 0;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_TYPE_ERR,
			&trc_data4, sizeof(trc_data4));

		/* リターン情報の設定 */
		goto err_ucopy;
		break;
	}

	base = hvr_get_hvr_base();
	
	/* cluster_lock(read) */
	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
/*P1020936 begin*/
		inarg->rc  = RC_DSM_ERR;
		/* リターン情報の設定 */
		rc = copy_to_user(arg, inarg, sizeof(struct hvr_repli_devlist));
		if (rc != 0) {
			retcode  = -EFAULT;
			line_num = __LINE__;
			goto err_trace;
		}
/*P1020936 end*/
	}
	/* クラスタの状態がready,ready(E),ready(S),
	 * error以外の場合はエラー 
	 */						/*P1020742*//*P1021411*/
	if ((dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=  /*P1021411*/
		HVR_CLST_STAT_READY) &&				    /*P1020742*/
	    (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=  /*P1020742*/
		HVR_CLST_STAT_ERROR) &&				    /*P1020742*/
	    (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=  /*P1020742*/
		HVR_CLST_STAT_READY_E) &&			    /*P1020742*//*P1021411*/
	    (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=  /*P1021411*/
		HVR_CLST_STAT_READY_S)) {			    /*P1021411*/
		/* 状態不正 */
		/* リターン情報の設定 */
		inarg->rc = RC_CLST_STATUS;				/*P1020970*/
		trc_data5.clst_stat =
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

		trc_data5.line_num = __LINE__;
		trc_data5.rc = RC_CLST_STATUS;				/*P1020970*/
		//strncpy(trc_data5.host_name, inarg->host_name, HVR_MAX_HOSTNAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CLUSTER_STAT_ERR,
			&trc_data5, sizeof(trc_data5));

		goto err_ucopy;
	}
	
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

	switch (inarg->type) {
	case TYPE_STAT_RPL_LIST:
	case TYPE_STAT_VOL_LIST:
		rc = hvr_repli_devlist(inarg);
		if (rc != 0) {
			retcode  = -EFAULT;
			line_num = __LINE__;
			goto err_trace;
		}
		break;
	default:
		break;
	}

	/* リターン情報の設定 */
	rc = copy_to_user(arg, inarg, sizeof(struct hvr_repli_devlist));
	if (rc != 0) {
		retcode  = -EFAULT;
		line_num = __LINE__;
		goto err_trace;
	}

	/* 正常終了時の独自トレースを出力する */
	memset((void *)&trc_data6, 0, sizeof(trc_data6));
	trc_data6.cmd      = 0; /*HVR_REPLI_LIST*/
	trc_data6.arg_rc   = inarg->rc;
	trc_data6.type     = inarg->type;
	trc_data6.line_num = line_num;
	trc_data6.rc       = 0;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_LIST_RET,
		&trc_data6, sizeof(trc_data6));

	kfree(inarg);
	return (0);

err_trace:
	/* エラー終了時の独自トレースを出力する */
	memset((void *)&trc_data7, 0, sizeof(trc_data7));
	trc_data7.cmd      = 0; /*HVR_REPLI_LIST*/
	trc_data7.arg_rc   = inarg->rc;
	trc_data7.type     = inarg->type;
	trc_data7.line_num = line_num;
	trc_data7.rc       = 0;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_LIST_ERR,
		&trc_data7, sizeof(trc_data7));

	kfree(inarg);
	return (retcode);

err_ucopy:
	/* エラー時のリターン情報の設定 */
	rc = copy_to_user(arg, inarg, sizeof(struct hvr_repli_devlist));
	if (rc != 0) {
		kfree(inarg);
		return (-EFAULT);
	}
	kfree(inarg);
	return (0);
}

/* P1010118 end */

/*P1021040 begin*/
/*P1010123 begin*/
/*# *******************************************************************
ioctlからのビットマップ領域I/Oルーチン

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
 512KBを128KBずつ分割してhvr_ioctl_rpl_mng_io()でI/Oを発行する。 P1021141	
**********************************************************************/
int hvr_ioctl_repli_bitmap_io(
	struct hvr_rpl_device *hrdev,	/* i : 対象のhsdrvl_device構造体 */
	struct hvr_vol_device *hvdev,	
	unsigned long long lba,		/* i : LBA */
	char		*bitmap,	/* io: ビットマップ全体バッファ */
	enum dma_data_direction	direct,	/* i : DMA_FROM_DEVICE(read)/ 	  P1021130
					 *     DMA_TO_DEVICE(write)
					 */
	unsigned long timeout)		/* i : タイムアウト時間(ms) */	/*P1021130*/
{


	int			rc;		/*! 返り値 */
	unsigned long long	io_cur_lba;	/*! ビットマップ領域の
						 *  I/OカレントLBA(ブロック単位)
						 */ /*P1021141*/
	int			io_size;	/*! I/Oサイズ(ブロック単位) */
	int			io_count;	/*! I/O繰り返し回数 */
	int			i;		/*! ループカウンタ */
	char			*iobuf_start;		/*! I/O領域 */
	char			*iobuf_cur;	/* IOバッファの現在処理中のアドレス */

	struct hvr_t_ioctl_repli_bitmap_io_err	trc_data;

	if (direct == DMA_TO_DEVICE) {
		/* マスターからIOバッファ用にコピーする */
		memcpy(&hrdev->rinfo.diff_bm_info->diff_iobuf,
			bitmap,
			sizeof(struct hvr_diff_bitmap_area));
		iobuf_start = hrdev->rinfo.diff_bm_info->diff_iobuf.diff_bitmap_area;
	} else {
		iobuf_start = bitmap;
	}

	/* IOサイズ(ブロック単位) */ /*P1021141*/
	io_size = HVR_RINFO_BITMAP_IO_SIZE / hrdev->blksize;
	/* IO回数 */
	io_count = (sizeof(struct hvr_diff_bitmap_area) / HVR_RINFO_BITMAP_IO_SIZE); /*P1021162*/

	io_cur_lba = lba;
	iobuf_cur = iobuf_start;

	for (i = 0; i < io_count; i++) {

		if (direct == DMA_FROM_DEVICE) {			/*P1021117*/	/*P1021143*/
			memset((void *)iobuf_cur, 0, HVR_RINFO_BITMAP_IO_SIZE);	/*P1021067*/
		}								/*P1021117*/

		rc = hvr_ioctl_rpl_mng_io_timeout(hvdev, io_cur_lba, 	/*P1021130*/
					     (char *)iobuf_cur,
					     io_size * hrdev->blksize,	/*P1021130*/
					     direct,		/*P1021130*/
					     0,			/*P1021130*/
					     timeout);		/*P1021130*/

		if (rc != 0) {
			trc_data.io_cur_lba = io_cur_lba;
			trc_data.io_size = io_size;
			trc_data.iobuf_cur = iobuf_cur;
			trc_data.rc_rpl_mng_io = rc;
			hvr_repl_trc(hrdev, HVR_T_IOCTL_REPLI_BITMAP_IO_ERR,
			     &trc_data, sizeof(trc_data));
			return (rc);
		}

		io_cur_lba = io_cur_lba + io_size;
		iobuf_cur += io_size * hrdev->blksize;
	}

	return(0);
}
/*P1021040 end*/
/*# *******************************************************************
syncingに変更し、syncを開始する

返り値
 RC_SYNC_COPY_DONE: 成功(コピー完了)		P1020936
 RC_SYNC_INPROGRESS: 成功(コピー中)		P1020936
 RC_DSM_ERR: DSMのロックまたは更新に失敗	P1020936

ロック
 必須条件: 	無し
 確保解放:	rpl_dev_lock,cluster_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
**********************************************************************/
int hvr_repli_sync_main_start(
	struct hvr_repli_sync_arg *arg_ptr,	/* i  : ioctl引数領域の
						 *      先頭アドレス 
						 */
	struct hvr_rpl_device *hrdev,		/* i  : 処理対象のsdMの
						 *      hdev構造体 
						 */
	int src_repliid,			/* i  : sync側LUのミラーID */
/*P1021130 delete*/
	int *line_num)
{
	unsigned long long	rmng_lba;	/*P1021040*/
	struct hvr_rinfo *rinfo;
	struct hvr_diff_bitmap_info *diff_info;

	int 			rc;
	int 			retcode;
	
	struct hvr_base		*base;			/* base構造体 */
	struct hvr_dsm_rdev	*dsm_rdev;
	int			dsm_host_id;
/*P1021040 begin*/
/*P1021142 delete*/
	struct hvr_dsm_cluster		*dsm_cluster;
/*P1021103*/
	struct hvr_vol_device		*src_device_ptr;	/*! コピー元sdRのhdevアドレス */
	struct hvr_vol_device		*dest_device_ptr;	/*! コピー先sdRのhdevアドレス */
	struct hvr_vol_device		*hvdev;	/*! 処理対象のhdevアドレス */

	unsigned long long	mng_lba;
						/* 管理領域のLBA */
	char			*dirty_record_iobuf;
						/* dirty領域取得用バッファ(1vol分) */
	struct hvr_dirty_record_area	*dirty_record_area;
						/* dirty領域参照用のポインタ */
	unsigned long long io_lba;		
				/* dirty参照時の管理領域のLBA *//*P1021133*//*P1021195*/
	int new_bits;
	int total_new_bits;
	int all_data_unmatch_flag; 		/* 全面不一致フラグ */
	int diff_sync; 				/* 差分同期フラグ */
	unsigned int				byte;
	unsigned int				end_byte;
	int					end_bit;
	int					i;
/*P1021040 end*/
	unsigned long spinlock_flag;	/* スピンロック用フラグ */	/*P1021130*/
	unsigned long dsmr_timeout;	/* DSM Readロックのタイムアウト時間 */	/*P1021130*/
	unsigned long dsmw_timeout;	/* DSM Writeロックのタイムアウト時間 */	/*P1021130*/
	unsigned long io_timeout;	/* I/Oのタイムアウト時間 */	/*P1021130*/
	unsigned long iosuspend_timeout;			/*P1021130*/
		/* I/O保留状態ののタイムアウト時刻(jiffies) */	/*P1021130*/


	retcode = 0;						/*P1010379*/
	rinfo = &hrdev->rinfo;

	/* 同期の開始位置をLBA0に設定する */
	spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/
	rinfo->sync_cur_lba = 0;
/*P1021142 delete*/

	/* 差分ビットのカウントの初期化 */
	new_bits = 0;					/*P1021040*/
	total_new_bits = 0;				/*P1021040*/
	dirty_record_iobuf = NULL;			/*P1021040*/
	all_data_unmatch_flag = 0;			/*P1021099*/
	diff_sync = 0;					/*P1021099*/


	/* 擬似デバイスをcloseする時にsyncの後処理を行うため	  P1010538
	 * syncを発行したPIDを設定する。			  P1010538
	 */							/*P1010538*/
	rinfo->sync_start_pid = current->pid;			/*P1010538*/

	diff_info = rinfo->diff_bm_info;
	spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/

/*P1021130 begin*/
	/*通常のタイムアウト時間を設定*/
	dsmr_timeout = HVR_R_LOCK_TIMEOUT;
	dsmw_timeout = HVR_W_LOCK_TIMEOUT;
	io_timeout = 0;

	/* 運用中同期の指定がある場合はblock層からのI/Oを保留させ
	 * I/Oがなくなるまで待ち、
	 * I/O保留中の場合のタイムアウト時間を設定
	 */
	if ((arg_ptr->func & HVR_SYNC_IN_OPE) != 0) {
		spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);
		hvr_suspend_repli_blkio(hrdev);
		/* 仕掛中のI/Oがあれば、I/O完了待ちのスレッド数を
		 * インクリメントして仕掛中のI/Oの完了を待つ
		 */
		if (hrdev->p_inprogress_io > 0) {
			hrdev->complete_blkio_wait_count++;
			spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);
			hvr_wait_for_completion(&hrdev->complete_blkio_wait);
		} else {
			spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);
		}

		dsmr_timeout = HVR_R_LOCK_SYNC_IN_OPE_TIMEOUT;
		dsmw_timeout = HVR_W_LOCK_SYNC_IN_OPE_TIMEOUT;
		io_timeout = HVR_IO_SUSPEND_TO_MS;
		iosuspend_timeout = jiffies + msecs_to_jiffies(HVR_IO_SUSPEND_TO_MS);
	}
/*P1021130 end*/

	/* rpl_dev_lock(write) */
	base = hvr_get_hvr_base();
/*P1021103*/
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
/*P1021040 begin*/
	dsm_cluster = &base->dsm_table->dsm_cluster;

	/* priとsec側の両方のhvdevを取得(呼び出しものとでエラーチェック済み)*/
	src_device_ptr = hvr_get_local_hvdev(hrdev);
	dest_device_ptr = hvr_get_remote_hvdev(hrdev);

	/* pri側の管理領域の位置を保持する */
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, dsmr_timeout, 0);	/*P1021130*/
	if (rc != 0) {
		*line_num = __LINE__;
		retcode = RC_DSM_ERR;				/*P1021483*/
		goto err;					/*P1021483*/
	}
	mng_lba = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[src_device_ptr->dev_id].rplmng_lba;
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
/*P1021040 end*/

/*P1021130 begin*/
	/* 運用中同期の指定がある場合はI/O保留解除までのタイムアウトを確認 */
	if ((arg_ptr->func & HVR_SYNC_IN_OPE) != 0 &&
	    iosuspend_timeout <= jiffies) {
		*line_num = __LINE__;
		retcode = RC_TIMEDOUT;				/*P1021483*/
		goto err;					/*P1021483*/
	}

	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, dsmw_timeout);
/*P1021130 end*/
	if (rc != 0) {
		*line_num = __LINE__;	/*P1021040*/
		retcode = RC_DSM_ERR;				/*P1020936*//*P1021483*/
		goto err;					/*P1021483*/
	}
	dsm_host_id = hvr_get_dsm_host_by_hostname(base->self_host.hostname, hrdev->id);
	if (dsm_host_id == -1) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		*line_num = __LINE__;	/*P1021040*/
		retcode = RC_DSM_ERR;				/*P1020936*//*P1021483*/
		goto err;					/*P1021483*/
	}
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
	/* レプリケーション擬似デバイスの状態をsyncingに変更する */
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_status = HVR_RPL_STATE_SYNCING;
	
	/* Write lockがあるので合わせて読み込む */
	/* レプリケーション擬似デバイスの全面不一致フラグを読み込む */
	all_data_unmatch_flag = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].all_data_unmatch_flag;	/*P1021099*/
	/* レプリケーション擬似デバイスの差分同期フラグを読み込む */
	diff_sync = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].control_opt.diff_sync;	/*P1021099*/

	/* updateする */
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		*line_num = __LINE__;	/*P1021040*/
		retcode = RC_DSM_ERR;				/*P1021483*/
		goto err;					/*P1021483*/
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
/*P1021040 begin*/
	/* 差分同期機能が有効の場合 */
	if (diff_sync == HVR_REPLI_CONTROL_OPT_ON) {	/*P1021099*/

/*P1021142 begin*/
		/* 差分ビットマップに
		 * 反映するために必要なバッファの設定を行う
		 * 通常close時にバッファは解放されNULLになっている。
		 * ありえないが、防御的な処理としてここでNULLチェック。
		 */
		if (rinfo->cmd_bitmap_buf == NULL) {
			rinfo->cmd_bitmap_buf = (char *)vmalloc(HVR_RPLMNG_DIFF_SIZE);
			if (rinfo->cmd_bitmap_buf == NULL) {
				retcode = RC_ENOMEM;
				*line_num = __LINE__;
				goto err;
			}
		}

		/* 以降、syncで使用するため、初期化 */
		memset(rinfo->cmd_bitmap_buf, 0, HVR_RPLMNG_DIFF_SIZE);
/*P1021142 end*/

		/* 全コピーが必要(funcにHVR_SYNC_ALL_COPYが指定されているか
		 * または全面不一致フラグがON)の場合、
		 * 差分ビットマップ領域の使用可能なビットを全面不一致にする。
		 */
		if (((arg_ptr->func & HVR_SYNC_ALL_COPY) != 0) ||
			(all_data_unmatch_flag == HVR_RPL_UNMATCH_ON)) {	/*P1021099*/

			/* 差分ビットマップをすべて1(全面不一致)にする  */
			memset(rinfo->cmd_bitmap_buf, 		/*P1021142*/
				0x00, HVR_RPLMNG_DIFF_SIZE);

	 		/* 差分ビットマップ領域の使用可能なバイトの
	 		* 終端を求める
	 		*/
			spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/
	 		end_byte = diff_info->bit_all_count / BITS_PER_BYTE;    /*P1021168*/
	 		end_bit = diff_info->bit_all_count % BITS_PER_BYTE;    /*P1021168*/
				
	 		/* 使用可能なバイト数分、0xffを設定する */
	 		for (byte = 0; byte < end_byte; byte++) {
	 			memset(&rinfo->cmd_bitmap_buf[byte], 0xff, 1);	/*P1021142*/
	 		}
	 		/* 端数のビット分だけ、ONを設定する */
	 		for (i = 0; i < end_bit; i++) {
				HVR_BITMAP_BIT_SET_ON(
	 			rinfo->cmd_bitmap_buf[end_byte], i);	/*P1021142*/
	 		}
			spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/
				
/*P1021130 begin*/
			/* 運用中同期の指定がある場合はI/O保留解除までのタイムアウトを確認 */
			if ((arg_ptr->func & HVR_SYNC_IN_OPE) != 0 &&
			    iosuspend_timeout <= jiffies) {
				retcode = RC_TIMEDOUT;
				*line_num = __LINE__;
				goto err;
			}
/*P1021130 end*/

			/* sync側のボリュームへ差分ビットマップを書き込む */
	 		rc = hvr_ioctl_repli_bitmap_io(
	 		    hrdev, src_device_ptr,
	 		    mng_lba + HVR_RPLMNG_BITMAP_OFFSET,
	 		    rinfo->cmd_bitmap_buf,		/*P1021142*/
	 		    DMA_TO_DEVICE, io_timeout);		/*P1021130*/

			if (rc != 0) {
				retcode = RC_SYNC_EUPDATE;
				*line_num = __LINE__;
				goto err;
			}		    
			

			/* 更新が成功したのでキャッシュに反映する */
			spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/
			memcpy(&diff_info->diff_master.diff_bitmap_area,
				rinfo->cmd_bitmap_buf, 		/*P1021142*/
				sizeof(struct hvr_diff_bitmap_area));

			/* 更新が成功したのでディスク上を表すキャッシュに反映する */
			memcpy(&diff_info->diff_on_vol.diff_bitmap_area,
				&diff_info->diff_iobuf.diff_bitmap_area, 
				sizeof(struct hvr_diff_bitmap_area));

			/* 差分ビットの合計を全差分ビットの値に設定する */
			diff_info->pre_use_bit_count =
			diff_info->bit_all_count;

			/* 不一致ブロック数の総計(ユーザデータ領域全体)を
			 * diff_sizeに設定する。
			 */
			arg_ptr->diff_size = hrdev->rdev_cfg_value.sectors;
			spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/

			/* 全面不一致フラグがONの場合はOFFにする */
			if (all_data_unmatch_flag == HVR_RPL_UNMATCH_ON) {	/*P1021099*/
				
/*P1021130 begin*/
				/* 運用中同期の指定がある場合はI/O保留解除までのタイムアウトを確認 */
				if ((arg_ptr->func & HVR_SYNC_IN_OPE) != 0 &&
				    iosuspend_timeout <= jiffies) {
					*line_num = __LINE__;
					retcode = RC_TIMEDOUT;	/*P1021483*/
					goto err;		/*P1021483*/
				}

				rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, dsmw_timeout);
/*P1021130 end*/
				if (rc != 0) {
					*line_num = __LINE__;
					retcode = RC_DSM_ERR;	/*P1020936*//*P1021483*/
					goto err;		/*P1021483*/
				}

				/* グローバル面をローカル面にコピーする */
				memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
					&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
					sizeof(struct hvr_dsm_rdev_entry));
				dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].all_data_unmatch_flag =
									HVR_RPL_UNMATCH_OFF;
				dsm_rdev->seqno++;
				rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
				if (rc != 0) {
					hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
					*line_num = __LINE__;
					retcode = RC_DSM_ERR;	/*P1021483*/
					goto err;		/*P1021483*/
				}
				hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		
				/* sync側LUの管理領域の
				 * 状態情報ブロックを更新する 
				 */

/*P1021130 begin*/
				/* 運用中同期の指定がある場合はI/O保留解除までのタイムアウトを確認 */
				if ((arg_ptr->func & HVR_SYNC_IN_OPE) != 0 &&
				    iosuspend_timeout <= jiffies) {
					retcode = RC_TIMEDOUT;
					*line_num = __LINE__;
					goto err;
				}
/*P1021130 end*/

				/* IO 前にロックを解放する。*/
				rc = hvr_repli_syncing_update_hvdev_rplmng_state(
					hrdev,
					src_device_ptr,
					mng_lba,
					src_repliid,		/*P1021130*/
					io_timeout		/*P1021130*/
				);

				if (rc != 0) {
					retcode = RC_SYNC_EUPDATE;
					*line_num = __LINE__;
					goto err;
				}
			}		
		} else {
			/*P1021099*/
			/*
			* 差分同期モード：dirtyレコードに基づき差分ビットマップを更新し、
			* 不一致部位のみを同期対象として扱う。
			*/

			/* TODO
			 * 現在のバージョンでは通らない動作
			 * onlineでdirtyレコードを差分ビットマップに変換してしまうため、
			 * この処理時点では有効なdirtyレコードは存在しない。 
			 */

			/* pri/sec側の管理領域からdirtyレコード領域を読み取り、IOバッファへ展開する。
			* 読み取りLBAは mng_lba + HVR_RPLMNG_DIRTY_OFFSET、サイズは
			* sizeof(struct hvr_dirty_record_area)、方向は DMA_FROM_DEVICE。
			*/
			/* pri/secの両方の管理領域からdirtyを読み取り、差分bitmapへ反映する */

			/* dirtyレコード領域の読み込みバッファを確保 */
			dirty_record_iobuf = kmalloc(sizeof(struct hvr_dirty_record_area), GFP_KERNEL);
			if (dirty_record_iobuf == NULL) {
				/*P1021099*/
				retcode = RC_SYNC_EUPDATE;
				*line_num = __LINE__;
				goto err;
			}
			memset(dirty_record_iobuf, 0, sizeof(struct hvr_dirty_record_area));

			/* 両方のhvdevからdirtyレコード領域を読み込み、差分ビットマップへ反映する 
			 * 実際には片方のみdirtyレコードが存在するが読み込みを実施しないと判定出来ないため
			 * 両方読み込みを実施する。
			 */
			for (i = 0; i < HVR_RPL_MAX_DEV; i++) {  /*P1021103*/
				
/*P1021130 begin*/
				/* 運用中同期の指定がある場合はI/O保留解除までのタイムアウトを確認 */
				if ((arg_ptr->func & HVR_SYNC_IN_OPE) != 0 &&
				    iosuspend_timeout <= jiffies) {
					retcode = RC_TIMEDOUT;
					*line_num = __LINE__;
					goto err;
				}

				rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, dsmr_timeout, 0);
/*P1021130 end*/
				if (rc != 0) {
					/*P1021104*/
					*line_num = __LINE__;
					retcode = RC_DSM_ERR;	/*P1021483*/
					goto err;		/*P1021483*/
				}
				
				/* 対象hvdevの管理領域先頭LBAを取得 */
				if (src_device_ptr->rpl_id == i) {
					io_lba=dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
					vdev_dsm[src_device_ptr->dev_id].rplmng_lba;
					hvdev = src_device_ptr;
				}else{
					io_lba=dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
					vdev_dsm[dest_device_ptr->dev_id].rplmng_lba;
					hvdev = dest_device_ptr;
				}
				hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

				/* IO 前にロックを解放する。*/

/*P1021130 begin*/
				/* 運用中同期の指定がある場合はI/O保留解除までのタイムアウトを確認 */
				if ((arg_ptr->func & HVR_SYNC_IN_OPE) != 0 &&
				    iosuspend_timeout <= jiffies) {
					retcode = RC_TIMEDOUT;
					*line_num = __LINE__;
					goto err;
				}
/*P1021130 end*/

				/* dirtyレコード領域を読み込む */
				rc = hvr_ioctl_rpl_mng_io_timeout(hvdev,	/*P1021130*/
					io_lba + HVR_RPLMNG_DIRTY_OFFSET,
					(char *)dirty_record_iobuf,
					sizeof(struct hvr_dirty_record_area),
					DMA_FROM_DEVICE,
					0,			/*P1021130*/
					io_timeout);		/*P1021130*/
				if (rc != 0) {
					retcode = RC_SYNC_EUPDATE;
					*line_num = __LINE__;
					goto err;
				}
				dirty_record_area = (struct hvr_dirty_record_area *)dirty_record_iobuf;

				/* 有効なdirtyレコードが存在しない場合 */
				if(dirty_record_area->record_num == 0) {
					continue;
				}

				/* 読み込んだdirtyレコード領域の妥当性を確認する */
				/*P1021102 begin*/
				/* レプリケーション用擬似では構成時にチェックしているので必須のチェックで
				 * ないのでコメントアウト */
				//rc = hvr_validity_check_dirty_data(hvdev,dirty_record_area,io_lba);
				//if (rc != 0) {	
				//	retcode = RC_ERROR;
				//	*line_num = __LINE__;
				//	goto err;
				//}
				/*P1021102 end*/
				/* 有効レコードを差分ビットマップへ反映（新規ONビット数を取得） */
				rc = hvr_convert_dirty_to_diff_bitmap(dirty_record_area, diff_info, &new_bits);
				if (rc != 0) {
					retcode = RC_SYNC_EUPDATE;
					*line_num = __LINE__;
					goto err;
				}
		
/*P1021130 begin*/
				/* 運用中同期の指定がある場合はI/O保留解除までのタイムアウトを確認 */
				if ((arg_ptr->func & HVR_SYNC_IN_OPE) != 0 &&
				    iosuspend_timeout <= jiffies) {
					retcode = RC_TIMEDOUT;
					*line_num = __LINE__;
					goto err;
				}
/*P1021130 end*/

				/* 差分ビットマップ領域を更新する */
				rc = hvr_ioctl_repli_bitmap_io(hrdev, src_device_ptr,
					 io_lba + HVR_RPLMNG_BITMAP_OFFSET,
					 diff_info->diff_master.diff_bitmap_area,
					 DMA_TO_DEVICE, io_timeout);	/*P1021130*/
				if (rc != 0) {
					retcode  = RC_SYNC_EUPDATE;
					*line_num = __LINE__;
					goto err;
				}

				/* 更新が成功したのでキャッシュに反映する */
				spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/
				memcpy(&diff_info->diff_master.diff_bitmap_area,
					&diff_info->diff_iobuf.diff_bitmap_area, 
					sizeof(struct hvr_diff_bitmap_area));

				/* 更新が成功したのでディスク上を表すキャッシュに反映する */
				memcpy(&diff_info->diff_on_vol.diff_bitmap_area,
					&diff_info->diff_iobuf.diff_bitmap_area, 
					sizeof(struct hvr_diff_bitmap_area));
				spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/

/*P1021130 begin*/
				/* 運用中同期の指定がある場合はI/O保留解除までのタイムアウトを確認 */
				if ((arg_ptr->func & HVR_SYNC_IN_OPE) != 0 &&
				    iosuspend_timeout <= jiffies) {
					retcode = RC_TIMEDOUT;
					*line_num = __LINE__;
					goto err;
				}
/*P1021130 end*/

				/* 差分ビットを更新したのでdirty領域をクリアする。 */
				rc = hvr_clear_rplmng_area_timeout(	/*P1021130*/
					hvdev,
					HVR_CLEAR_DIRTY,
					io_lba,			/*P1021188*//*P1021130*/
					io_timeout);		/*P1021130*/
				if (rc != 0) {
					retcode  = RC_SYNC_EUPDATE;
					*line_num = __LINE__;
					goto err;
				}
				total_new_bits += new_bits;

				/* 次のhvdevへ切り替え前に使用した変数を初期化 */
				memset(dirty_record_iobuf, 0, sizeof(struct hvr_dirty_record_area));
				new_bits = 0;
			}

			spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/
			memcpy(rinfo->cmd_bitmap_buf, 		/*P1021142*/
				&diff_info->diff_master.diff_bitmap_area,
				sizeof(struct hvr_diff_bitmap_area));
			
			diff_info->pre_use_bit_count += total_new_bits;
			
			/* 不一致ブロック数の総計をdiff_sizeに設定する */
/*P1021136 begin*/
			rc = hvr_get_diff_size(src_device_ptr,
			diff_info->diff_master.diff_bitmap_area,
			diff_info->pre_use_bit_count,
			arg_ptr);
			spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/

			if(rc != 0){
				retcode = RC_SYNC_EUPDATE;
				*line_num = __LINE__;
				goto err;	
			}
/*P1021136 end*/	
		}

	} else {
		/* 全面同期として扱う */
		spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/
		arg_ptr->diff_size = hrdev->rdev_cfg_value.sectors;		/*P1010489*/
		spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/
		/*P1021099*/
	}

	if(dirty_record_iobuf != NULL){
		kfree(dirty_record_iobuf);
	}
/*P1021040 end*/

	spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/
	rinfo->sync_func = arg_ptr->func;

/*P1021130 begin*/
	/* sync開始時のhabchdev rwのオンライン処理の実行回数を保持する。 */
	rinfo->sync_start_hab_online_count = hrdev->hab_online_count;

	/* block層からのI/O保留を解除する */
	if ((arg_ptr->func & HVR_SYNC_IN_OPE) != 0) {
		hvr_restart_repli_blkio(hrdev);
	}
/*P1021130 end*/

	if (arg_ptr->diff_size == 0) {
		/* 同期コピーは不要であるため、sync_cur_lbaは
		 * ユーザデータ領域の終端に移動しておく
		 */
		hrdev->rinfo.sync_cur_lba = 
			hrdev->rdev_cfg_value.sectors;		/*P1020893*/
		retcode = RC_SYNC_COPY_DONE;
	} else {
		retcode = RC_SYNC_INPROGRESS;
	}
	spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/

	return (retcode);
/*P1021040 begin*/
err:
	/* syncを中断するがリトライを想定してhvrdではPIDをクリアしない */
	// rinfo->sync_start_pid  = 0;
	
/*P1021130 begin*/
	/* block層からのI/O保留を解除する */
	if ((arg_ptr->func & HVR_SYNC_IN_OPE) != 0) {
		spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);
		hvr_restart_repli_blkio(hrdev);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);
	}
/*P1021130 end*/

	/* hvrdではsyncingをstaleに戻す処理はmainの最後で実施されているのでここではそのままエラーで抜ける。*/
	if(dirty_record_iobuf != NULL){
		kfree(dirty_record_iobuf);
	}

	return (retcode);
/*P1021040 end*/
}

/*# ****************************************************************************
レプリケーション用擬似デバイスのsync完了時に、指定hvdevの管理領域の状態をSYNCに更新

返り値
0 : 成功
RC_SYNC_EUPDATE: 失敗

ロック
 解放確保:	hrdev_lock

特記事項
 割り込み禁止状態で使用すること。
 本関数内部でI/Oと通信処理およびその完了の待機を行うため、
 割り込み禁止を解除して再度禁止にする
*******************************************************************************/
int hvr_repli_sync_update_hvdev_mrmng_state(
	struct hvr_rpl_device *hrdev,
	struct hvr_vol_device *hvdev,
	unsigned long long rplmng_lba,
	int rpl_id,						/*P1021130*/
	unsigned long timeout)					/*P1021130*/
{
	int 				rc;
	struct timespec64		now_tv;		/* 更新時刻 */
	unsigned long long		io_lba;		/* 更新先の管理領域のLBA */
	struct hvr_rplmng		*mng;
	struct hvr_rplmng_state		*state;

	struct hvr_base		*base;				/*P1020734*/
	struct hvr_dsm_rdev	*dsm_rdev;			/*P1020734*/


	mng   = hvdev->rplmng;
	state = &(mng->state_blk);

	/* キャッシュ上の状態ブロックを初期化 */
	memset((void *)state, 0, sizeof(struct hvr_rplmng_state));

	spin_unlock_irq(&hrdev->hrdev_lock);  /*P1021348*/
/*P1020734 begin*/
	base = hvr_get_hvr_base();
	/* rpl_dev_lock(read) */
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);	/*P1020920*/
	if (rc != 0) {
		spin_lock_irq(&hrdev->hrdev_lock);  /*P1021348*/
		return RC_SYNC_EUPDATE;
	}
/*P1020734 end*/

	/* hvdev上のキャッシュをsync状態に更新 */
	state->seqno =
		dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rplmng_seqno + 1; /*P1020734*/
	hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);		/*P1020734*/

	
	state->rpl_id             = rpl_id;
	state->rpl_status	  = HVR_RPL_STATE_SYNC;
	state->real_dev_status[0] = HVR_RPL_VOLSTATE_SYNC;
	state->real_dev_status[1] = HVR_RPL_VOLSTATE_SYNC;
	state->nocopy_create_flag = hrdev->rinfo.nocopy_create_flag;
	state->all_data_unmatch_flag = HVR_RPL_UNMATCH_OFF;
	ktime_get_real_ts64(&now_tv);
	memcpy((void *)&(state->update_time),
		(void *)&now_tv, sizeof(struct timespec64));

	/* ディスク上の管理領域を書き換える */
	/*   A面、B面のどちらを更新するかを決定する */
	io_lba = rplmng_lba + HVR_RPLMNG_TBL_OFFSET;
	if ((state->seqno % 2) != 0) {			/*P1010533*/
		io_lba += HVR_TABLE_SECTOR;
	}

/*P1021348 delete*/
	/* FIXME: この関数(tcp通信を使用してioseqを更新せず書換)を使用すべきでない。
	          ioseq_noを使用する通常のI/O処理と同様に更新をする */
	rc = hvr_ioctl_rpl_mng_io_timeout(			/*P1021130*/
		hvdev, 
		io_lba,
		(char *)mng,
		sizeof(struct hvr_rplmng),
		DMA_TO_DEVICE, 0, timeout);			/*P1021130*/
	spin_lock_irq(&hrdev->hrdev_lock);

	if (rc != 0) {
		return RC_SYNC_EUPDATE;
	}

	return 0;
}

/*P1010677 begin*/
/*# ****************************************************************************
レプリケーション用ioctl関数のsync処理

返り値
	RC_SYNC_COMPLETE	正常終了：同期コピーと管理領域の更新完了
 	RC_SYNC_COPY_DONE	正常終了：同期コピー完了、管理領域は未更新
	RC_SYNC_INPROGRESS	正常終了：同期未完了
	RC_ACCCTL_RDWR		異常終了：hvrRのアクセス制御状態がrw状態でない
	RC_OFFLINE		異常終了：hvrRがオフライン
	RC_HAB_ONLINE_CONFLICT	異常終了：habchdev rwのオンラインが実行された
	RC_ERROR		異常終了：volのreal_dev_status不正
	RC_ERROR		異常終了：コピー元hvrRまたはコピー先hvrRのhdevアドレスがNULL
	RC_ERROR		異常終了：更新用ビットマップのアドレスがNULL
	RC_EIO			異常終了：データ読み出しまたは書き込み失敗
	RC_EIO			異常終了：同期中にレプリケーションの状態が変更された
	RC_ENOMEM		異常終了：メモリ不足
	RC_SYNC_EUPDATE		異常終了：レプリケーション管理領域更新失敗
	RC_SYNC_CHANGED_CFG	異常終了：同期中にレプリケーション用擬似デバイスの
					  構成変更が行われた
	RC_MNGAREA_UPDATE_PENDING
				異常終了：delete/change -nが実行済み
	RC_DSM_ERR		異常終了：仮想共有メモリの更新に失敗した
	RC_BLOCKADE_RPL		異常終了：デバイスが閉塞状態	  P1021412

ロック
 必須条件:	無し
 確保解放:	cluster_lock、rpl_dev_lock、hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
無し

*******************************************************************************/
/*P1010677 end*/
int hvr_repli_sync_main(
	struct hvr_repli_sync_arg *arg_ptr, 	/* i : ioctl引数領域の先頭アドレス */
	struct hvr_rpl_device *hrdev)		/* i : レプリケーション擬似デバイスのアドレス */
{
	struct hvr_rinfo		*rinfo;	/*! sdMのhsdrvl_minfo_mirror構造体アドレス */
	struct hvr_vol_device		*src_device_ptr;	/*! コピー元sdRのhdevアドレス */
	struct hvr_vol_device		*dest_device_ptr;		/*! コピー先sdRのhdevアドレス */
	unsigned long			spinlock_flag;		/*! スピンロック用フラグ */
	int				rc;			/*! 呼出先関数のリターンコード */
	int				retcode;		/*! 本関数のリターンコード */
	int				src_rpl_id;		/*! コピー元ミラーID */
	int				dest_rpl_id;		/*! コピー先ミラーID */
	unsigned long long		end_lba;		/*! LU中のユーザデータ領域の最終LBA +1 */
	unsigned long long		io_lba;			/*! I/O領域の先頭LBA */
	int				io_size;		/*! I/Oサイズ(ブロック単位) */
	int				io_count;		/*! I/O繰り返し回数 */
	int				i;			/*! ループカウンタ */
	int				line_num;		/*! エラー発生行 */

	struct hvr_rpl_control_opt	*hrdev_opt_ptr;	/*! dMのcontrol_optアドレス*/
	struct hvr_diff_bitmap_info	*hrdev_diff_bitinfo; /*! sdMのbitmap_infoアドレス */

/*P1021142 delete*/
	unsigned long update_bit_count;	/*! 更新予定の不一致部位のbit数 */

	int	total_count;		/*! I/O繰り返し回数 */
	int	bit;			/*! bit位置 */
	int	byte;			/*! byte位置 */
	int	update_top_byte;	/*! ビットマップの更新byte位置 */
	int	update_last_byte;	/*! ビットマップの更新終了byte位置 *//*P1021383*/
	int	update_flag;		/*! ビットマップの更新要否 */
	int	hab_online_suspend_flag;/*! habオンライン処理をサスペンド
					 * したか否かのフラグ
					 */
	int	origin_io_size;		/*! 基点とするIO以降にコピーした領域の
					 * サイズ(block)
					 */
	unsigned long	current_time;	/*! 現在時刻(jiffies) */
	unsigned long	start_ioctl_time; /*! 同期コピーのループに入ったときの
					 * 時刻(jiffies)
					 */
	unsigned long	start_io_time;	/*! 同期コピーIOの発行時刻(jiffies) */
	unsigned long	origin_io_time;	/*! 基点とするIOを発行した時刻(jiffies) */
	long	ioctl_elapsed_time;	/*! start_ioctl_timeからの経過時間
					 *  (jiffies)
					 */
	int	throughput;		/*! ウェイト時間を求めるために使用
					 * されるスループットの上限の値(KB/sec)
					 */
	int	prev_throughput;	/*! 前回適用したスループットの上限の値
					 *  (KB/sec)
					 */
	int	sync_size;		/*! コピーしたサイズ(block数) */

	struct block_device *bdev_part;	/* 管理領域を含むパーティションのbdev */
	unsigned long long start_mng_blk;/*! 管理領域開始セクタ */
	unsigned long long end_part_blk; /*! 管理領域を含むパーティションの終了セクタ */
	unsigned long long end_mng_blk;	/*! 管理領域終了セクタ */
	int	update_mrmng_rootfs;	/*! 管理領域の差分ビットクリア実行有無 *//*P1BSLT87*/
	int	mng_update_bit_count;	/*! 管理領域の差分ビット数 *//*P1BSLU52*/

	struct hvr_t_repli_sync_main trc_data1;
	struct hvr_t_repli_sync_main_err trc_data2;

	struct hvr_base *base;
	struct hvr_dsm_rdev	*dsm_rdev;
	int			dsm_host_id;
	struct hvr_dsm_cluster		*dsm_cluster;
	struct hvr_cfg_rdev_dsm		*dsm_cluster_cfg_rdev_dsm;
	unsigned long long		rplmng_lba_sync;
	unsigned long long		rplmng_lba_stale;
	unsigned long long		read_io_lba;			/*P1010697*//*P1020784*/

	unsigned long bit_num;		/*! 不一致部位のbit位置 */	/*P1021040*/
	unsigned long next_bit_num;	/*! 次の不一致部位のbit位置 */	/*P1021040*/
	int diff_sync;			/* 差分同期機能の有効・無効の状態 *//*P1021095*/
	unsigned long start_bit_num;	/*! 処理開始のbit位置 *//*P1021178*/
	unsigned long cur_bit_num;	/*! 現在処理中のbit位置 *//*P1021178*/
	unsigned long end_bit_num;	/*! 処理終了のbit位置 *//*P1021178*/
	int cur_byte;			/*! 現在処理中のbyte位置 *//*P1021178*/
	int cur_bit;			/*! 現在処理中のbyte内bit位置 *//*P1021178*/
	int in_io_suspend;		/* I/O保留中フラグ */	/*P1021130*/
	unsigned long io_timeout;	/* I/Oのタイムアウト時間 */	/*P1021130*/
	unsigned long dsmw_timeout;	/* DSM Writeロックのタイムアウト時間 */	/*P1021130*/
	unsigned long iosuspend_timeout;			/*P1021130*/
		/* I/O保留状態ののタイムアウト時刻(jiffies) */	/*P1021130*/
	unsigned char *cmd_bitmap_buf_work;	/*P1021362*/

	/* 内部変数の初期化 */
	end_lba 	= 0;
	dest_rpl_id 	= 0;
	src_rpl_id 	= 0;
	io_count 	= 0;
	byte		= 0;
	bit		= 0;
	update_top_byte	= 0;
	update_flag	= 0;
	update_bit_count = 0;
	dest_device_ptr  = NULL;
	src_device_ptr   = NULL;
	bdev_part = NULL;
/*P1021142 delete*/
	hab_online_suspend_flag = 0;
	sync_size	= 0;
	start_mng_blk	= 0;	
	end_part_blk	= 0;				
	end_mng_blk	= 0;					
	update_mrmng_rootfs = 0;
	mng_update_bit_count = 0;
	retcode = 0;
	bit_num = 0;						/*P1021040*/
	next_bit_num = 0;					/*P1021040*/
	diff_sync = 0;						/*P1021095*/
	start_bit_num = 0;					/*P1021178*/
	cur_bit_num = 0;					/*P1021178*/
	end_bit_num = 0;					/*P1021178*/
	cur_byte = 0;						/*P1021178*/
	cur_bit = 0;						/*P1021178*/
	in_io_suspend = 0;					/*P1021130*/
	cmd_bitmap_buf_work = NULL;				/*P1021362*/

	spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/
	rinfo = &(hrdev->rinfo);
//	hrdev_opt_ptr = &(rinfo->control_opt);				/*P1020734*/
	hrdev_diff_bitinfo = rinfo->diff_bm_info;
	spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/

/*P1021210 delete*/
	base = hvr_get_hvr_base();
	/* cluster_lock(read) */
	dsm_cluster = &base->dsm_table->dsm_cluster;
	dsm_cluster_cfg_rdev_dsm = 
		&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].cfg_rdev_dsm[hrdev->id];
	
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		retcode = RC_DSM_ERR;
		line_num = __LINE__;
		goto err;
	}
	
	/* 相手ホストで擬似デバイスが構成されているかチェック */
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (strncmp(dsm_cluster_cfg_rdev_dsm->cfg_rdev_dsm_each_host[i].host_name, 
			    base->self_host.hostname,
			    HVR_MAX_HOSTNAME) != 0) {
			if (dsm_cluster_cfg_rdev_dsm->cfg_rdev_dsm_each_host[i].rdev_cfg !=
				HVR_RPL_CONFIG) {
				retcode = RC_ENOENT;
				line_num = __LINE__;
				hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
				goto err;
			} else {
				break;
			}
		}
	}
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
	
	/* rpl_dev_lock(read) */
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];

	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		retcode = RC_DSM_ERR;
		line_num = __LINE__;
		goto err;
	}
	dsm_host_id = hvr_get_dsm_host_by_hostname(base->self_host.hostname, hrdev->id);
	if (dsm_host_id == -1) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		retcode = RC_DSM_ERR;
		line_num = __LINE__;
		goto err;
	}

	/* コマンド発行ホストで行う実行可否チェックと同じチェックを
	 * プライマリホスト上でも実行する
	 */
	if (arg_ptr->type == TYPE_SYNC_START) {
		/* レプリケーション擬似デバイスがOFFLINEの場合はエラー */
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity
				== HVR_RPL_ACT_OFFLINE) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode = RC_OFFLINE;
			line_num = __LINE__;
			goto err;
		}
/*P1020810 begin*/
		/* pri、またはsecのレプリケーション擬似デバイスがon-disであればエラー */
		for (i = 0; i < HVR_MAX_HOSTS; i++) {
			if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[i].hostname[0] != '\0') {
				if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[i].activity
					== HVR_RPL_ACT_ONLINE_DISABLE) {
					hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
					retcode = RC_SYNC_ONLINE_DISABLE;
					line_num = __LINE__;
					goto err;
				}
			}
		}
/*P1020810 end*/
		/* 擬似デバイスがstale状態でない場合はSYNCしない*/
		switch (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status) {
		/* syncが既に完了している */
		case HVR_RPL_STATE_SYNC:
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode = RC_SYNC_COMPLETE;
			line_num = __LINE__;
			goto err;
		/* syncが既に実行中である */
		case HVR_RPL_STATE_SYNCING:
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode = RC_SYNC_EBUSY;
			line_num = __LINE__;
			goto err;
		}
		
		/* レプリケーション擬似デバイスが2台構成でない場合はエラー */
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count != 2) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode = RC_NOVOL;
			line_num = __LINE__;
			goto err;
		}

		/* アクセス制御状態がdisable、またはroの場合はエラー */	/*P1021562*/
		spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);	/*P1021393*/
		if ((hrdev->rdev_cfg_value.acc_status == HVR_ACC_STATUS_DISABLE) ||	/*P1020893*//*P1021562*/
		    (hrdev->rdev_cfg_value.acc_status == HVR_ACC_STATUS_RO)) {		/*P1021562*/
			spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021393*/
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode = RC_ACCCTL_RDWR;
			line_num = __LINE__;
			goto err;
		}

/*P1021393 begin*/
		/* 擬似デバイスがblockade状態の場合はエラー */
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade == HVR_RPL_BLOCKADE ||
		    hrdev->self_blockade == HVR_RPL_BLOCKADE) {
			spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode = RC_BLOCKADE_RPL;
			line_num = __LINE__;
			goto err;
		}
		spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);
/*P1021393 end*/

		/* オンライン処理が実行中の場合はエラー */
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].online_inprogress
				== HVR_ONLINE_INPROGRESS_ON_HAB) { /*P1021006*/
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode  = RC_HAB_ONLINE_CONFLICT;
			line_num = __LINE__;
			goto err;
		}

	} else {
		/* レプリケーション擬似デバイスがOFFLINEの場合はエラー */
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity
				== HVR_RPL_ACT_OFFLINE) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode = RC_OFFLINE;
			line_num = __LINE__;
			goto err;
		}

/*P1020810 begin*/
		/* pri、またはsecのレプリケーション擬似デバイスがon-disであればエラー */
		for (i = 0; i < HVR_MAX_HOSTS; i++) {
			if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[i].hostname[0] != '\0') {
				if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[i].activity
					== HVR_RPL_ACT_ONLINE_DISABLE) {
					hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
					retcode = RC_SYNC_ONLINE_DISABLE;
					line_num = __LINE__;
					goto err;
				}
			}
		}
/*P1020810 end*/
		/* 擬似デバイスがsyncing状態でない場合はエラー*/
		switch (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status) {
		/* syncが既に完了している(本来あり得ない) */
		case HVR_RPL_STATE_SYNC:
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode = RC_SYNC_CHANGED_CFG;
			line_num = __LINE__;
			goto err;
		/* stale状態に変更された */
		case HVR_RPL_STATE_STALE:
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode = RC_SYNC_STALE;
			line_num = __LINE__;
			goto err;
		}
		
		/* レプリケーション擬似デバイスが2台構成でない場合はエラー */
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count != 2) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode = RC_NOVOL;
			line_num = __LINE__;
			goto err;
		}

		/* アクセス制御状態がdisable、またはroの場合はエラー */	/*P1021562*/
		spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/
		if ((hrdev->rdev_cfg_value.acc_status == HVR_ACC_STATUS_DISABLE) ||	/*P1020893*//*P1021562*/
		    (hrdev->rdev_cfg_value.acc_status == HVR_ACC_STATUS_RO)) {		/*P1021562*/
		
			spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode = RC_ACCCTL_RDWR;
			line_num = __LINE__;
			goto err;
		}

/*P1021393 begin*/
		/* 擬似デバイスがblockade状態の場合はエラー */
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade == HVR_RPL_BLOCKADE ||
		    hrdev->self_blockade == HVR_RPL_BLOCKADE) {
			spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode = RC_BLOCKADE_RPL;
			line_num = __LINE__;
			goto err;
		}
/*P1021393 end*/
		spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/

		/* オンライン処理が実行中の場合はエラー */
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].online_inprogress 
				== HVR_ONLINE_INPROGRESS_ON_HAB) { /*P1021006*//*P1021053*/
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode  = RC_HAB_ONLINE_CONFLICT;
			line_num = __LINE__;
			goto err;
		}

		if (0 /*★ioctl(HVR_CTL_IOCTL_CMD_REPLI_SYNC)のarg.type= 
			YPE_SYNC_START後にHABの再オンライン処理が実行されたか否か(*1) */) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode  = RC_HAB_ONLINE_CONFLICT;
			line_num = __LINE__;
			goto err;
		}
	}

	/* 差分同期機能の状態をローカルに保存する。 */
	diff_sync = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].control_opt.diff_sync; /*P1021095*/

/*P1021142 delete*/

	hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);

	/* コピー元とコピー先のvdevを取得する*/
	/* コピー方向はプライマリ->セカンダリ */
	src_device_ptr = hvr_get_local_hvdev(hrdev);
	if (src_device_ptr == NULL) {
		line_num = __LINE__;				/*P1020936*/
		retcode = RC_SYNC_READ_VOLNUM;			/*P1020936*//*P1021506*/
		goto err;
	}
	dest_device_ptr = hvr_get_remote_hvdev(hrdev);
	if (dest_device_ptr == NULL) {
		line_num = __LINE__;				/*P1020936*/
		retcode = RC_SYNC_READ_VOLNUM;			/*P1020936*//*P1021506*/
		goto err;
	}
	
	src_rpl_id = src_device_ptr->rpl_id;
	dest_rpl_id = dest_device_ptr->rpl_id;

	spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);
	/* I/Oサイズの計算及びI/O繰り返し回数の計算 */
	end_lba = hrdev->rdev_cfg_value.sectors;
	io_size = HVR_RINFO_SYNC_IO_SIZE / hrdev->blksize;

/*P1021178 delete*/

	total_count = arg_ptr->blksize / io_size;
	spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021095*/

	/*管理領域の開始LBAを取得する*/
	start_mng_blk = hvr_get_rplmng_start_sector_from_bdev(src_device_ptr->bdev);
	/*管理領域を含んでいるパーティションのblock_deviceを取得する*/
	bdev_part = hvr_search_lowest_sector_parttion_from_bdev(src_device_ptr->bdev);
	if (bdev_part == NULL) {
		goto err;
	}

	/*管理領域を含むパーティションの末尾のセクタを求める */
	end_part_blk = bdev_part->bd_start_sect + bdev_nr_sectors(bdev_part);
	/*P1010620 begin*/
	/*パーティションの末尾のセクタが256KB(syncの1回のIO量)の倍数ない場合でも
	 *パーティションの直後にあるユーザーデータが必ずコピーされるようにするために、
	 *パーティションの末尾の256KBをコピー対象にしている */
	/*P1010620 end*/
	end_mng_blk = HVR_ROUND_DOWN(end_part_blk - io_size, io_size);

	if (arg_ptr->type == TYPE_SYNC_START) {

/*P1021142 delete*/

		retcode = hvr_repli_sync_main_start(arg_ptr, hrdev, src_rpl_id, &line_num);	/*P1021130*/
		if ((retcode != RC_SYNC_INPROGRESS) &&
		(retcode != RC_SYNC_COPY_DONE)) {
			goto err;
		}
		goto out;
	}

	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		retcode = RC_DSM_ERR;
		line_num = __LINE__;
		goto err;
	}
	rplmng_lba_sync  = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[src_device_ptr->dev_id].rplmng_lba;
	rplmng_lba_stale = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[dest_device_ptr->dev_id].rplmng_lba;
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

	/* TYPE_SYNC_CONT要求の動作 */

	spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);
	/* コピーが全て完了している場合は、終了処理を行う。 */
	if (rinfo->sync_cur_lba >= hrdev->rdev_cfg_value.sectors) {
/*P1021130 begin*/
		/*通常のタイムアウト時間を設定*/
		io_timeout = 0;
		dsmw_timeout = HVR_W_LOCK_TIMEOUT;

		/* 運用中同期の指定がある場合はblock層からのI/Oを保留させ
		 * I/Oがなくなるまで待ち、
		 * I/O保留中の場合のタイムアウト時間を設定
		 */
		if ((arg_ptr->func & HVR_SYNC_IN_OPE) != 0) {
			hvr_suspend_repli_blkio(hrdev);
			in_io_suspend = 1;
			/* 仕掛中のI/Oがあれば、I/O完了待ちのスレッド数を
			 * インクリメントして仕掛中のI/Oの完了を待つ
			 */
			if (hrdev->p_inprogress_io > 0) {
				hrdev->complete_blkio_wait_count++;
				spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);
				hvr_wait_for_completion(&hrdev->complete_blkio_wait);
				spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);
			}

			io_timeout = HVR_IO_SUSPEND_TO_MS;
			dsmw_timeout = HVR_W_LOCK_SYNC_IN_OPE_TIMEOUT;
			iosuspend_timeout = jiffies + msecs_to_jiffies(HVR_IO_SUSPEND_TO_MS);
		}
/*P1021130 end*/

		/* syncだった側を先に更新(sdrvl-meとは逆順)*/
		rc = hvr_repli_sync_update_hvdev_mrmng_state(
			hrdev,
			src_device_ptr,
			rplmng_lba_sync,
			src_rpl_id,				/*P1021130*/
			io_timeout);				/*P1021130*/
		if (rc != 0) {
			spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);
			retcode  = RC_SYNC_EUPDATE;
			line_num = __LINE__;
			goto err;
		}

/*P1021130 begin*/
		/* 運用中同期の指定がある場合はI/O保留解除までのタイムアウトを確認 */
		if ((arg_ptr->func & HVR_SYNC_IN_OPE) != 0 &&
		    iosuspend_timeout <= jiffies) {
			spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);
			retcode = RC_TIMEDOUT;
			line_num = __LINE__;
			goto err;
		}
/*P1021130 end*/

		/* staleだった側を更新 */
		rc = hvr_repli_sync_update_hvdev_mrmng_state(
			hrdev,
			dest_device_ptr,
			rplmng_lba_stale,
			dest_rpl_id,				/*P1021130*/
			io_timeout);				/*P1021130*/
		if (rc != 0) {
			spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);
			retcode  = RC_SYNC_EUPDATE;
			line_num = __LINE__;
			goto err;
		}

		/* dirty_mng構造体を初期化する */		/*P1020786*//*P1020837*/
		hvr_init_dirty_area_and_mng(hrdev);		/*P1020786*//*P1020837*//*P1020824*/

		/* コピー完了時に不一致部位を記録済みのbit数を確実にリセット */
		rinfo->diff_bm_info->pre_use_bit_count = 0;	/*P1021230*/

		spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);


/*P1021130 begin*/
		/* 運用中同期の指定がある場合はI/O保留解除までのタイムアウトを確認 */
		if ((arg_ptr->func & HVR_SYNC_IN_OPE) != 0 &&
		    iosuspend_timeout <= jiffies) {
			retcode = RC_TIMEDOUT;
			line_num = __LINE__;
			goto err;
		}
/*P1021130 end*/

/*P1020726 begin*/
		/* vdevのdirty領域,差分bitmapをクリアする */	/*P1020808*/
		rc = hvr_clear_rplmng_area_timeout(		/*P1020808*//*P1021130*/
			src_device_ptr,				/*P1020808*/
			HVR_CLEAR_DIRTY | 			/*P1020808*/
			HVR_CLEAR_BITMAP, 			/*P1020808*/
			rplmng_lba_sync,			/*P1020808*//*P1021130*/
			io_timeout);				/*P1021130*/
		if (rc != 0) {
			retcode  = RC_SYNC_EUPDATE;		/*P1020835*/
			line_num = __LINE__;
			goto err;
		}

/*P1021130 begin*/
		/* 運用中同期の指定がある場合はI/O保留解除までのタイムアウトを確認 */
		if ((arg_ptr->func & HVR_SYNC_IN_OPE) != 0 &&
		    iosuspend_timeout <= jiffies) {
			retcode = RC_TIMEDOUT;
			line_num = __LINE__;
			goto err;
		}
/*P1021130 end*/

		rc = hvr_clear_rplmng_area_timeout(		/*P1020808*//*P1021130*/
			dest_device_ptr,			/*P1020808*/
			HVR_CLEAR_DIRTY | 			/*P1020808*/
			HVR_CLEAR_BITMAP, 			/*P1020808*/
			rplmng_lba_stale,			/*P1020808*//*P1021130*/
			io_timeout);				/*P1021130*/
		if (rc != 0) {
			retcode  = RC_SYNC_EUPDATE;		/*P1020835*/
			line_num = __LINE__;
			goto err;
		}
/*P1020726 end*/

/*P1021130 begin*/
		/* 運用中同期の指定がある場合はI/O保留解除までのタイムアウトを確認 */
		if ((arg_ptr->func & HVR_SYNC_IN_OPE) != 0 &&
		    iosuspend_timeout <= jiffies) {
			retcode = RC_TIMEDOUT;
			line_num = __LINE__;
			goto err;
		}
/*P1021130 end*/

		/* rpl_dev_lock(write) */
		rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, dsmw_timeout);	/*P1021130*/
		if (rc != 0) {
			retcode = RC_DSM_ERR;
			line_num = __LINE__;
			goto err;
		}
/*P1020801 begin*/
		/* グローバル面をローカル面にコピーする */
		memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
			&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
			sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_status = HVR_RPL_STATE_SYNC;
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[dest_rpl_id] = HVR_RPL_VOLSTATE_SYNC;
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno++;	/*P1020734*/
		
		/* updateする */
		dsm_rdev->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
			retcode = RC_DSM_ERR;
			line_num = __LINE__;
			goto err;
		}
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		
/*P1021130 begin*/
		/* block層からのI/O保留を解除する */
		if ((arg_ptr->func & HVR_SYNC_IN_OPE) != 0) {
			spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);
			hvr_restart_repli_blkio(hrdev);
			spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);
			in_io_suspend = 0;
		}
/*P1021130 end*/
		
		retcode = RC_SYNC_COMPLETE;
		goto out;
	}

	/* I/Oを発行するLBAを設定する */
	io_lba = rinfo->sync_cur_lba;

/*P1021040 begin*/
/*P1021095 delete*/

	/* 差分同期機能が有効な場合、不一致部位があるか判定し、
	 * bitmapの不一致部位に対応する領域のLBAを設定する。
	 */
	if (diff_sync == HVR_REPLI_CONTROL_OPT_ON) {		/*P1021095*/
		if (rinfo->cmd_bitmap_buf == NULL) {		/*P1021142*/
/*P1021095 delete*/
			spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021128*/
			retcode = RC_ERROR;
			line_num = __LINE__;
			goto err;
		}

		/* 不一致部位のLBAを検索する。 */
		rc = hvr_search_unmatch_data_lba(hrdev,
			rinfo->cmd_bitmap_buf, &io_lba, &bit_num, &byte, &bit);	/*P1021142*/
		if (rc != 0) {
			/* 不一致部位が見つからないため、
			 * 同期コピーを終了する。
			 */
			io_lba = end_lba;
			rinfo->sync_cur_lba = end_lba;
		}
	}

/*P1021095 delete*/
/*P1021040 end*/
/*P1021130 begin*/
	rinfo->cmdio_inprogress = HVR_OPT_REPLI_SYNC;
//	hvr_init_async_copy_ctx(&hrdev->rinfo.async_copy_ctx);	/*P1021130*/

	/* 前回のsync実行時のエラー情報をクリアする */
	hrdev->rinfo.async_copy_ctx.has_error = 0;		/*P1021388*/
	hrdev->rinfo.async_copy_ctx.error_lba = 0;		/*P1021388*/
	hrdev->rinfo.async_copy_ctx.error_code = 0;		/*P1021388*/
	

/*P1021130 end*/

	spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021095*/

/*P1021362 begin*/
	cmd_bitmap_buf_work = kmalloc(sizeof(struct hvr_diff_bitmap_area), GFP_KERNEL);
	if (cmd_bitmap_buf_work == NULL) {
		retcode = RC_ERROR;
		line_num = __LINE__;
		goto err;
	}
	memcpy(cmd_bitmap_buf_work,
		rinfo->cmd_bitmap_buf, 		/*P1021142*/
		sizeof(struct hvr_diff_bitmap_area));
/*P1021362 end*/

	/* 更新範囲の先頭byte位置を退避する。 */
	update_top_byte = HVR_ROUND_DOWN(byte, HVR_BLKSIZE);
	update_last_byte = 0;					/*P1021383*/
	update_flag = 0;
	update_bit_count = 0;

	current_time = jiffies;
	start_ioctl_time = current_time;
	origin_io_time = current_time;
	origin_io_size = 0;

/*P1021130 delete*/
	while ((io_lba < end_lba) && (io_count < total_count)) {
		/* 同期コピーIOの発行時刻を取得する。 */
		start_io_time = jiffies;

/*P1021130 begin*/
		/* habchdev rwのオンライン処理の実行回数が、
		 * sync開始時と異なる場合、sync中にオンライン
		 * 処理が実行されているため、エラーにする。
		 */
		spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);
		if (rinfo->sync_start_hab_online_count !=
		    hrdev->hab_online_count) {
			spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);
			retcode = RC_HAB_ONLINE_CONFLICT;
			line_num = __LINE__;
			goto err_io;				/*P1021408*/
		}

/*P1021393 begin*/
		/* 擬似デバイスがblockade状態(hrdev)の場合はエラー */
		if (hrdev->self_blockade == HVR_RPL_BLOCKADE) {
			spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);
			retcode = RC_BLOCKADE_RPL;
			line_num = __LINE__;
			goto err_io;				/*P1021408*/
		}
/*P1021393 end*/
		spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);
/*P1021130 end*/

		/* rpl_dev_lock(read) */
		rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
		if (rc != 0) {
			retcode = RC_DSM_ERR;
			line_num = __LINE__;
			goto err_io;				/*P1021408*/
		}
		/* 他IOのwriteエラー発生などで、
		 * ミラーの状態が変更されている場合はエラー。
		 */
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status == HVR_RPL_STATE_STALE) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode = RC_SYNC_STALE;
			line_num = __LINE__;
			goto err_io;				/*P1021408*/
		}

		/* ミラーを構成するLUが除去された場合はエラー。 */
		if ((dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status == HVR_RPL_STATE_SYNC) &&
		    (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count == 1)) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode = RC_SYNC_CHANGED_CFG;
			line_num = __LINE__;
			goto err_io;				/*P1021408*/
		}

/*P1021393 begin*/
		/* 擬似デバイスがblockade状態(DSM)の場合はエラー */
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade == HVR_RPL_BLOCKADE) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode = RC_BLOCKADE_RPL;
			line_num = __LINE__;
			goto err_io;				/*P1021408*/
		}
/*P1021393 end*/
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);

		/* 残LBAが1回のI/Oサイズより少ない場合、
		 * 残LBA分のI/Oを発行する
		 */
		if (io_size > end_lba - io_lba) {
			io_size = end_lba - io_lba;
		}

		/*P1010620 begin*/
		/* コピー範囲が管理領域であればスキップする。256KB単位のコピーなので
		 * 管理領域とデータ領域を同時にコピーすることはない。
		 * パーティション構成の場合は、コピー範囲に管理領域は存在しないので     *P1010697*
		 * チェックしてはならない						*P1010697*
		 */
		/*P1010620 end*/
		if ((((io_lba >= start_mng_blk) && (io_lba < end_mng_blk)) == 0) ||	/*P1010697*/
		      src_device_ptr->device_type == HVR_DEVICE_TYPE_PARTITION) {	/*P1010697*/

/*P1021130 delete*/
		      	
		      	read_io_lba = io_lba;						/*P1010697*/
		      	if (src_device_ptr->device_type == HVR_DEVICE_TYPE_PARTITION) {	/*P1010697*/
		      		/* パーティション構成の場合は擬似デバイス上のLBAに	 *P1010697*
		      		 * パーティションのLBAを足して、VOL上のLBAにする	 *P1010697*/
				read_io_lba += src_device_ptr->part_sec_start;		/*P1010697*/
		      	}								/*P1010697*/

/*P1021210 begin*/
			rc = hvr_issue_async_copy_io(src_device_ptr,
				read_io_lba,
				io_lba,
				io_size);	/*P1021310*/

			if (rc != 0) {
				retcode = RC_EIO;
				line_num = __LINE__;
				goto err_io;			/*P1021130*//*P1021408*/
			}
		}

		/* LBAを更新する。 */
		io_lba = io_lba + io_size;
		io_count++;
		
		/* 差分同期OFFの場合、IO発行時に同期済み容量を加算する */
		if (diff_sync == HVR_REPLI_CONTROL_OPT_OFF) {	/*P1021367*/
			sync_size += io_size;			/*P1021367*/
		}						/*P1021367*/

/*P1021362 delete*/
/*P1021040 begin*/
/*P1021095 delete*/

		/* 差分同期機能が有効な場合、 */
		if (diff_sync == HVR_REPLI_CONTROL_OPT_ON) {	/*P1021095*/
			/* 次のLBAに対するbyte/bit位置を取得する。 */
			next_bit_num = HVR_LBA_CONV_TO_BITMAP_BIT_OFFSET(
				io_lba, rinfo->diff_bm_info->bit_unit_size);

			/* bitに対応するユーザデータの同期コピーが
			 * 終了した場合は、当該ビットを更新する。
			 */
			if ((bit_num != next_bit_num) || (io_lba >= end_lba)) {

/*P1021178 begin*/
				/* 差分ビットマップでコピーが完了した、
				 * 対象ビットをOFFにする。
				 * I/Oサイズが単位サイズより大きい場合、
				 * 複数ビット分コピーされるため、
				 * 全てのビットをOFFにする。
				 */
				start_bit_num = bit_num;

				/* 終了LBAに達した場合は、終端ビットまで処理する */
				if (io_lba >= end_lba) {
					end_bit_num = rinfo->diff_bm_info->bit_all_count;	/*P1021410*/
				} else {
					end_bit_num = next_bit_num;
				}
				
				/* ビットマップの範囲を超えないように境界チェック
				 * 注: 仕様上、bit_unit_sizeはデバイス容量に応じて
				 * 自動調整されるため、end_bit_numは最大4194304に
				 * 収まる設計だが、万一の計算誤差や設定ミスに備えた
				 * セーフガードとして境界チェックを行う。
				 */
				if (end_bit_num >				/*P1021168*/
				    (HVR_RPLMNG_DIFF_SIZE * BITS_PER_BYTE)) {	/*P1021168*/
					end_bit_num = HVR_RPLMNG_DIFF_SIZE *	/*P1021168*/
					              BITS_PER_BYTE;		/*P1021168*/
				}
				
				/* 開始ビットから終了ビットの直前まで全てOFFにする */
				for (cur_bit_num = start_bit_num;
				     cur_bit_num < end_bit_num; cur_bit_num++) {
					cur_byte = cur_bit_num / BITS_PER_BYTE;	/*P1021168*/
					cur_bit = cur_bit_num % BITS_PER_BYTE;	/*P1021168*/
					/* ビットがONの場合のみカウントしてOFFにする */
					spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/
					if (HVR_BITMAP_BIT_IS_ON(				/*P1021230*/
					    cmd_bitmap_buf_work[cur_byte], cur_bit)) {	/*P1021230*//*P1021362*/
						HVR_BITMAP_BIT_SET_OFF(
							cmd_bitmap_buf_work[cur_byte], cur_bit);	/*P1021142*//*P1021362*/
						update_bit_count++;
						/* OFFにしたビットが管理する容量を同期済み容量として加算する(ブロック数) */	/*P1021367*/
						sync_size += rinfo->diff_bm_info->bit_unit_size / hrdev->blksize;	/*P1021367*/
					}							/*P1021230*/
					spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/
				}
/*P1021178 end*/

				update_flag = 1;

				/* 更新範囲の最終byte位置を計算
				 * 0の場合は負値計算を防ぐためスキップ
				 * それ以外: 最後のビット(end_bit_num-1) → byte位置に変換
				 */
				if (end_bit_num > 0) {						/*P1021383*/
					update_last_byte = (end_bit_num - 1) / BITS_PER_BYTE;	/*P1021383*/
				}								/*P1021383*/

				spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);	/*P1021134*/

				/* 次の不一致部位のLBAを検索する。 */
				rc = hvr_search_unmatch_data_lba(
				    hrdev, cmd_bitmap_buf_work,	/*P1021142*//*P1021362*/
				    &io_lba, &bit_num, &byte, &bit);
				if (rc != 0) {
					/* 不一致部位が見つからないため、
					 * 同期コピーを終了する。
					 */
					io_lba = end_lba;
/*P1021362 delete*/
				}
/*P1021210 delete*/
				spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021134*/
			}
		}

/*P1021095 delete*/
/*P1021040 end*/

		current_time = jiffies;


		/* 前回のIOのウェイトの時に選択したスループットと
		 * 今回のスループットが異なっていたら、
		 * 今回のIOを基点とする。
		 */
		if (prev_throughput != throughput) {
			origin_io_time = start_io_time;
			origin_io_size = io_size;
			prev_throughput = throughput;
		}
		else {
			/* スループットが同じなら、基点からのコピー
			 * サイズを更新する。
			 */
			origin_io_size += io_size;
		}
		/* 同期コピーのループに入ったときからの経過時間が
		 * 上限に達している場合、同期コピーIOの発行をやめる。
		 */
		ioctl_elapsed_time = (long)jiffies - (long)start_ioctl_time;
		if (ioctl_elapsed_time >= HVR_IOCTL_ELAPSED_LIMIT * HZ) {
			break;
		}
	}
/*P1021210 begin*/
	hvr_drain_inflight_copy_ios(src_device_ptr);	/*P1021210*//*P1021130*/
/*P1021388 begin*/
	spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);
	/* blk_mq_run_hw_queues()で
	 * Block層に保留していたユーザーIOをディスパッチするため
	 * IO範囲重複フラグを下げる */
	hrdev->rinfo.async_copy_ctx.overlap_userio = 0;
	spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);
	/* SyncのIOが完了したことにより、
	 * IO範囲の重複により発行を保留していたユーザーIOを
	 * 発行できるようになる。 
	 * ハードウェアキューをキックすることでBlock層にユーザーIOの
	 * request発行をリトライさせる。 */
	if ((arg_ptr->func & HVR_SYNC_IN_OPE) != 0) {
		blk_mq_run_hw_queues(hrdev->queue, false);
	}
/*P1021388 end*/
	if (hrdev->rinfo.async_copy_ctx.has_error != 0) {		/*P1021130*/
		retcode = RC_EIO;
		line_num = __LINE__;
		goto err;					/*P1021130*/
	}
/*P1021210 end*/

	spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/
	rinfo->cmdio_inprogress = 0;				/*P1021130*/

/*P1021040 begin*/
	rinfo->sync_cur_lba = io_lba;	/*P1021362*/

	/* ループ終了時点で、ビットマップの更新が必要であれば、
	 * ビットマップの更新を行う。
	 */
	if (update_flag != 0) {
		/* 更新範囲分の差分ビットマップ領域を更新する。 */
		memcpy(rinfo->cmd_bitmap_buf, cmd_bitmap_buf_work, sizeof(struct hvr_diff_bitmap_area));	/*P1021362*/
		rc = hvr_sync_bitmap_update(hrdev,
			src_device_ptr, update_top_byte, update_last_byte,	/*P1021383*/
			update_bit_count, rplmng_lba_sync,
			&spinlock_flag);			/*P1021134*/

		if (rc == RC_SYNC_CHANGED_CFG) {
			spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/
			retcode  = rc;
			line_num = __LINE__;
			goto err;
		}
		if (rc != 0) {
			spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/
			/* 更新が失敗した場合、エラーリターンする。 */
			retcode  = rc;
			line_num = __LINE__;
			goto err;				/*P1021130*/
		}

		/* 更新完了したので、更新要否フラグを初期化する。 */
		update_flag = 0;
		update_bit_count = 0;
	}

/*P1021095 delete*/

	/* 残りのコピー量を設定する */
	if (diff_sync == HVR_REPLI_CONTROL_OPT_ON) {		/*P1021095*/
/*P1021136 begin*/
		rc = hvr_get_diff_size(src_device_ptr,
		    rinfo->diff_bm_info->diff_master.diff_bitmap_area,
		    rinfo->diff_bm_info->pre_use_bit_count,
		    arg_ptr);
		if (rc != 0)  {
			spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/
			retcode = RC_ERROR;
			line_num = __LINE__;
			goto err;
		}
/*P1021136 end*/
	} else {
		arg_ptr->diff_size = end_lba - rinfo->sync_cur_lba;	/*P1010489*/
	}
	spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);	/*P1021130*/

/*P1021095 delete*/
/*P1021040 end*/

	arg_ptr->sync_size = sync_size;					/*P1010489*/

	retcode = RC_SYNC_INPROGRESS;
	goto out;

/*P1021408 begin*/
err_io:
	/* has_errorをONにしていないパスもあるためONにする */
	spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);
	hrdev->rinfo.async_copy_ctx.has_error = 1;
	spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);

	hvr_drain_inflight_copy_ios(src_device_ptr);	/*P1021288*//*P1021130*/
/*P1021388 begin*/
	spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);
	/* blk_mq_run_hw_queues()で
	 * Block層に保留していたユーザーIOをディスパッチするため
	 * IO範囲重複フラグを下げる */
	hrdev->rinfo.async_copy_ctx.overlap_userio = 0;
	spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);
	/* SyncのIOをエラーで完了させたことにより、
	 * IO範囲の重複により発行を保留していたユーザーIOを
	 * 発行できるようになる。 
	 * ハードウェアキューをキックすることでBlock層にユーザーIOの
	 * request発行をリトライさせる。 */
	if ((arg_ptr->func & HVR_SYNC_IN_OPE) != 0) {
		blk_mq_run_hw_queues(hrdev->queue, false);
	}
/*P1021388 end*/
/*P1021408 end*/

/*P1021130 begin*/
err:
	spin_lock_irqsave(&hrdev->hrdev_lock, spinlock_flag);

	/* 同期コピー用IO発行完了に状態を遷移する */
	rinfo->cmdio_inprogress = 0;

	/* block層からのI/O保留中だったらI/O保留を解除する */
	if (in_io_suspend != 0) {
		hvr_restart_repli_blkio(hrdev);
		in_io_suspend = 0;
	}
	spin_unlock_irqrestore(&hrdev->hrdev_lock, spinlock_flag);
/*P1021130 end*/

	/* P1020835 delete 
	 * IOエラーで状態をsyncingからstaleに戻すのは、close時に戻すため
	 * ここではやらない */
/*P1021130 delete*/
	/* P1020835 delete
	 * secからsync実行された場合、エラーの時に
	 * rinfo->sync_start_pidのクリアする契機がないので検討すること。*/
	trc_data2.hrdev = hrdev;
	trc_data2.line_num = line_num;
	trc_data2.rc = arg_ptr->rc;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_SYNC_MAIN_ERR,
		&trc_data2, sizeof(trc_data2));



out:
/*P1021362 begin*/
	if (cmd_bitmap_buf_work != NULL) {
		kfree(cmd_bitmap_buf_work);
	}
/*P1021362 end*/
	trc_data1.hrdev = hrdev;
	trc_data1.line_num = line_num;
	trc_data1.rc = arg_ptr->rc;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_REPLI_SYNC_MAIN,
		&trc_data1, sizeof(trc_data1));
/*P10210 delete*/
/*P1021142 delete*/

	return (retcode);

}

/*P1021040 begin*/
/*# ********************************************************************
不一致部位に対応するユーザデータのLBAを検索する。

返り値
 0  : 不一致部位がある
 -1 : 不一致部位がない

ロック
 必須条件:	hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
int hvr_search_unmatch_data_lba(
	struct hvr_rpl_device *hrdev,	/* i : レプリケーション擬似デバイスの
					 *     アドレス
					 */
	unsigned char *bitmap,		/* i : 検索するビットマップの
					 *     先頭アドレス
					 */
	unsigned long long *lba,	/* i : 検索を開始する
					 *     ユーザデータのLBA
					 *  o: 不一致部位の
					 *     ユーザデータのLBA
					 */
	unsigned long *bit_num,		/* o : 不一致部位のbit位置 */
	int		   *byte,	/* o : 不一致部位のbyte位置 */
	int		   *bit)	/* o : byte内のbit位置 */
{
	unsigned long bit_count;
	unsigned long unit_size;
	unsigned char cmp_byte;
	int	blksize;
	int	i;
	int	j;
	int	rc;
	unsigned long max_bit_indx;
	int max_byte_indx;
	int end_bit_indx;
	unsigned long long new_lba;


	i	 = 0;
	j	 = 0;
	rc	 = 0;
	*bit_num = 0;
	*byte	 = 0;
	*bit	 = 0;
	cmp_byte = 0;

	unit_size = hrdev->rinfo.diff_bm_info->bit_unit_size;
	blksize = hrdev->blksize;

	/* 引数LBAに対応するビットマップ先頭からのbit数を求める。 */
	bit_count = HVR_LBA_CONV_TO_BITMAP_BIT_OFFSET(*lba, unit_size);

	/* bit数からビットマップ先頭からのbyte位置を求める。 */
	i = bit_count / BITS_PER_BYTE;				/*P1021168*/

	/* 不一致部位を管理する総ビットを取得。 */
	max_bit_indx = hrdev->rinfo.diff_bm_info->bit_all_count;	/*P1021166*/
	/* ビットをバイトへ変換(余り切り上げ済み) */
	max_byte_indx = BITS_TO_BYTES(max_bit_indx);		/*P1021168*/

/*P1021168 delete*/

	end_bit_indx = 8;

/*P1021166 delete*/

	/* 不一致部位に対応するユーザ領域のlbaを求める。 */
	while (i < max_byte_indx) {
		rc = memcmp(&(bitmap[i]), &cmp_byte, 1);
		if (rc != 0) {
			/* 最後のバイトの場合、使用されていないビットを
			 * 検索対象から除外する。
			 */
			if (i == (max_byte_indx - 1)) {		/*P1021132*/
				/* 端数ビットがない場合は全ビットが検索対象、
				 * 端数ビットがある場合は検索ビットを絞る。
				 */
				if ((max_bit_indx % BITS_PER_BYTE) != 0) {		/*P1021152*//*P1021197*//*P1021202*//*P1021168*/
					end_bit_indx = max_bit_indx % BITS_PER_BYTE;	/*P1021152*//*P1021197*//*P1021168*/
				} else {						/*P1021152*//*P1021197*/
					end_bit_indx = BITS_PER_BYTE;			/*P1021152*//*P1021197*//*P1021168*/
				}							/*P1021152*//*P1021197*/
			}

			/* ビットが１つでも立っている場合は、
			 * ビット位置を特定する。
			 */
			for (j = 0; j < end_bit_indx; j++) {
				if (HVR_BITMAP_BIT_IS_ON(bitmap[i],j)) {
					*byte = i;
					*bit = j;
					*bit_num = ((i * BITS_PER_BYTE) + j);	/*P1021168*/
					new_lba = *bit_num * unit_size / blksize;
					if (new_lba > *lba) {
						*lba = new_lba;
					}
					return (0);
				}
			}
		}
		i++;
	}

	return (-1);

}

/*P1021383 begin */
/*# ********************************************************************
前半256KBのビットマップ部分更新を行う

2回目のI/O失敗時に、1回目で書き込んだ前半256KBのみをdiff_master/
diff_on_volに反映し、pre_use_bit_countから正確なビット数を減算する。

返り値
 無し

ロック
 必須条件:	hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
static void hvr_apply_partial_bitmap_update(
	struct hvr_diff_bitmap_info *bitmap_info_ptr,	/* i/o: ビットマップ管理情報 */
	unsigned char *bitmap_ptr,			/* i/o: diff_master */
	unsigned char *bitmap_on_vol,			/* i/o: diff_on_vol */
	unsigned char *bitmap_io_buf,			/* i  : 更新用I/Oバッファ */
	int update_top_byte,				/* i  : 更新先頭byte */
	int update_last_byte)				/* i  : 更新最終byte */
{
	unsigned long partial_bit_count;
	int partial_end_byte;
	int i;
	int bit;
	unsigned char before;
	unsigned char after;
	unsigned char diff;


	/* 内部変数の初期化 */
	partial_bit_count = 0;
	
	/* 前半256KBの終了位置を計算 */
	partial_end_byte = update_top_byte + HVR_UPD_BITMAP_SIZE;	/*P1021401*/
	if (partial_end_byte > (update_last_byte + 1)) {
		partial_end_byte = update_last_byte + 1;
	}
	
	/* 前半256KBの範囲で、OFFにされたビット数を計算 */
	for (i = update_top_byte; i < partial_end_byte; i++) {
		before = bitmap_ptr[i];
		after = bitmap_io_buf[i - update_top_byte];
		diff = before & ~after;	/* OFFにされたビット */
		
		/* diffの中のONビット数をカウント */
		for (bit = 0; bit < 8; bit++) {
			if (HVR_BITMAP_BIT_IS_ON(diff, bit)) {
				partial_bit_count++;
			}
		}
	}
	
	/* diff_master/diff_on_volに前半256KBを反映 */
	memcpy(&(bitmap_ptr[update_top_byte]), bitmap_io_buf, HVR_UPD_BITMAP_SIZE);	/*P1021401*/
	memcpy(bitmap_on_vol, bitmap_ptr, sizeof(struct hvr_diff_bitmap_area));
	
	/* 前半256KBで実際にOFFにされたビット数を減算 */
	if (partial_bit_count <= bitmap_info_ptr->pre_use_bit_count) {
		bitmap_info_ptr->pre_use_bit_count -= partial_bit_count;
	} else {
		/* 念のため: カウントがマイナスにならないよう0にする */
		bitmap_info_ptr->pre_use_bit_count = 0;
	}
}
/*P1021383 end */

/*# ********************************************************************
ビットマップを更新する。

返り値
 0:			正常終了
 RC_EIO:		ビットマップの更新状態にない
 RC_SYNC_EUPDATE:	ビットマップの更新に失敗した
 RC_SYNC_STALE:		ビットマップを更新前に他IOでwriteエラーが
 			発生し、レプリケーションの状態が変更された
 RC_SYNC_CHANGED_CFG:	ビットマップを更新前にレプリケーションの構成が変更された
 RC_DSM_ERR:		DSMロック確保に失敗した			  P1021130
 
ロック
 必須条件:	hrdev_lock
 確保解放:	無し
 解放確保:	hrdev_lock
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
int hvr_sync_bitmap_update(
	struct hvr_rpl_device *hrdev,
					/* i : レプリケーション擬似デバイスの
					 *     アドレス
					 */
	struct hvr_vol_device *src_device_ptr,
					/* i : コピー元EBS
					 *     のhvr_vol_device構造体
					 */
	int update_top_byte,		/* i : ビットマップの更新する
					 *     先頭byte (512Bアライメント調整済)
					 */
	int update_last_byte,		/* i : ビットマップの更新する
					 *     最終端のbyte
					 *//*P1021383*/
	unsigned long update_bit_count,	/* i : 更新bit数 */
	unsigned long long rplmng_lba_sync, /* i : rplmng領域同期用LBA */
	unsigned long *spinlock_flag)	/* io : スピンロック用フラグ */	/*P1021134*/

{


	struct hvr_rinfo		*rinfo;	
					/*! hvr_rinfo構造体アドレス */
	struct hvr_diff_bitmap_info *bitmap_info_ptr;
					/*! 差分ビットマップを管理する構造体へのポインタ */
	unsigned char *bitmap_ptr;	/*! ビットマップキャッシュのアドレス */
	unsigned char *bitmap_on_vol;	/*! ボリュームに反映されたビットマップキャッシュのアドレス */
	unsigned char *bitmap_update;	/*! 更新用ビットマップのアドレス */
	unsigned char *bitmap_io_buf;	/*! ビットマップのIOバッファアドレス */
	unsigned long long bitmap_lba;	/*! ビットマップの更新LBA */
	int rc;				/*! 呼出先関数のリターンコード */
	int io_size;			/*! ビットマップ更新サイズ */
	unsigned long io_timeout;	/* I/Oのタイムアウト時間 */	/*P1021130*/
	int rc_io_1;			/*! 1回目のビットマップ書き込み結果 *//*P1021383*/
	int rc_io_2;			/*! 2回目のビットマップ書き込み結果 *//*P1021383*/


	rinfo = &(hrdev->rinfo);
	bitmap_info_ptr = rinfo->diff_bm_info;
	bitmap_ptr = (unsigned char *) &(bitmap_info_ptr->diff_master);
	bitmap_on_vol = (unsigned char *) &(bitmap_info_ptr->diff_on_vol);
	bitmap_update = (unsigned char *)rinfo->cmd_bitmap_buf;
	bitmap_io_buf = (unsigned char *) &(rinfo->diff_bm_info->diff_iobuf);
	rc_io_1 = 0;						/*P1021383*/
	rc_io_2 = 0;						/*P1021383*/

/*P1021383 begin */
	/* update_top_byteからupdate_last_byteまでの範囲を計算 */

	/* update_last_byteをビットマップ領域内に制限（最大位置 = サイズ-1） */
	if (update_last_byte >= sizeof(struct hvr_diff_bitmap_area)) {
		update_last_byte = sizeof(struct hvr_diff_bitmap_area) - 1;
	}

	/* 更新バイト数(最終-先頭+1)を512バイト単位に切り上げてio_sizeを設定 */
	io_size = HVR_ROUND_UP(update_last_byte - update_top_byte + 1,
	    HVR_BLKSIZE);

	/* 差分ビットマップ領域の末尾を超えないように調整 */
	if (update_top_byte + io_size > sizeof(struct hvr_diff_bitmap_area)) {
		io_size = sizeof(struct hvr_diff_bitmap_area) - update_top_byte;
	}
/*P1021383 end */

	/* I/Oバッファを初期化し、I/Oバッファに
	 * 更新用ビットマップから更新範囲分コピーする。
	 */
	memset(bitmap_io_buf, 0, sizeof(struct hvr_diff_bitmap_area));
	memcpy(bitmap_io_buf, &(bitmap_update[update_top_byte]),
					io_size);

/*P1021130 begin*/
	/*通常のタイムアウト時間を設定*/
	io_timeout = 0;

	/* 運用中同期の指定がある場合はblock層からのI/Oを保留させ
	 * I/Oがなくなるまで待ち、
	 * I/O保留中の場合のタイムアウト時間を設定
	 */
	if ((rinfo->sync_func & HVR_SYNC_IN_OPE) != 0) {
		hvr_suspend_repli_blkio(hrdev);
		/* 仕掛中のI/Oがあれば、I/O完了待ちのスレッド数を
		 * インクリメントして仕掛中のI/Oの完了を待つ
		 */
		if (hrdev->p_inprogress_io > 0) {
			hrdev->complete_blkio_wait_count++;
			spin_unlock_irqrestore(&hrdev->hrdev_lock, *spinlock_flag);
			hvr_wait_for_completion(&hrdev->complete_blkio_wait);
			spin_lock_irqsave(&hrdev->hrdev_lock, *spinlock_flag);
		}

		io_timeout = HVR_IO_SUSPEND_TO_MS;
	}
/*P1021130 end*/

	/* ビットマップの更新LBAを求める。 */
	bitmap_lba = rplmng_lba_sync
		   + HVR_RPLMNG_BITMAP_OFFSET
		   + (update_top_byte / HVR_BLKSIZE);

	spin_unlock_irqrestore(&hrdev->hrdev_lock, *spinlock_flag);	/*P1021134*/

	/* 差分ビットマップ領域を更新する。 */

/*P1021383 begin */
	/* EBSの書き込み制限（256KB）を超える場合は2回に分けて書き込む */
	if (io_size > HVR_UPD_BITMAP_SIZE) {			/*P1021401*/
		/* 1回目: 256KBまで書き込む */
		rc_io_1 = hvr_ioctl_rpl_mng_io_timeout(src_device_ptr,
		    bitmap_lba,
		    (char *)bitmap_io_buf,
		    HVR_UPD_BITMAP_SIZE,			/*P1021401*/
		    DMA_TO_DEVICE,
		    0,				/*P1021130*/
		    io_timeout);		/*P1021130*/
		if (rc_io_1 == 0) {
			/* 2回目: 残りを書き込む */
			rc_io_2 = hvr_ioctl_rpl_mng_io_timeout(src_device_ptr,
			    bitmap_lba + HVR_UPD_BITMAP_OFFSET,			/*P1021401*/
			    (char *)bitmap_io_buf + HVR_UPD_BITMAP_SIZE,	/*P1021401*/
			    io_size - HVR_UPD_BITMAP_SIZE,			/*P1021401*/
			    DMA_TO_DEVICE,
			    0,			/*P1021130*/
			    io_timeout);	/*P1021130*/
			rc = rc_io_2;
		} else {
			rc = rc_io_1;
		}
	} else {
		/* 256KB以下の場合は1回で書き込む */
		rc = hvr_ioctl_rpl_mng_io_timeout(src_device_ptr,
		   	/*P1021130*/
					bitmap_lba,		/*P1021130*/
		    (char *)bitmap_io_buf,
		    io_size,
		    DMA_TO_DEVICE,
		    0,				/*P1021130*/
		    io_timeout);		/*P1021130*/
	}
/*P1021383 end */

	if (rc != 0) {
		/* 更新が失敗した場合、IO発行の保留を解除して
		 * エラーリターンする。
		 */
		spin_lock_irqsave(&hrdev->hrdev_lock, *spinlock_flag);	/*P1021134*/

/*P1021383 begin */
		/* 2回目失敗かつ1回目成功の場合、管理領域とメモリの不整合を防ぐため
		 * 前半256KBのみdiff_master/diff_on_volに反映する。
		 */
		if (io_size > HVR_UPD_BITMAP_SIZE && rc_io_1 == 0 && rc_io_2 != 0) {	/*P1021383*//*P1021401*/
			hvr_apply_partial_bitmap_update(bitmap_info_ptr,	/*P1021383*/
			    bitmap_ptr, bitmap_on_vol, bitmap_io_buf,		/*P1021383*/
			    update_top_byte, update_last_byte);			/*P1021383*/
		}								/*P1021383*/
/*P1021383 end */

/*P1021130 begin*/
		/* 運用中同期の指定がある場合はblock層からのI/O保留を解除する */
		if ((rinfo->sync_func & HVR_SYNC_IN_OPE) != 0) {
			hvr_restart_repli_blkio(hrdev);
		}
/*P1021130 end*/
		
		return (RC_SYNC_EUPDATE);
	}

	spin_lock_irqsave(&hrdev->hrdev_lock, *spinlock_flag);	/*P1021134*/

	/* ビットマップのキャッシュに更新内容を反映する。 */
	memcpy(&(bitmap_ptr[update_top_byte]), bitmap_io_buf,
				io_size);
	memcpy(bitmap_on_vol, bitmap_ptr,
				sizeof(struct hvr_diff_bitmap_area));

	/* 不一致部位を記録済みのbit数を減算する。 */
	bitmap_info_ptr->pre_use_bit_count -= update_bit_count;

/*P1021130 begin*/
	/* 運用中同期の指定がある場合はblock層からのI/O保留を解除する */
	if ((rinfo->sync_func & HVR_SYNC_IN_OPE) != 0) {
		hvr_restart_repli_blkio(hrdev);
	}
/*P1021130 end*/

	return (0);

}
/*P1021040 end*/

/*# ****************************************************************************
ioctl関数のHVR_REPLI_SYNCコマンド処理

返り値
 0		正常終了
 -EFAULT	異常終了：ioctl引数のコピー失敗

ロック
 必須条件:	無し
 確保解放:	reg_lock, rpl_dev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること
*******************************************************************************/
int hvr_ioctl_repli_sync(
	void __user * arg) 	/* i/o  : ioctlへの引数	*/
{
	struct hvr_base		*base;		/* base構造体 */
	struct hvr_rpl_device	*hrdev;		/*! hrdevアドレス */
	char			*iobuf_ptr;	/*! I/Oバッファアドレス */
	int			retcode;	/*! 本関数のリターンコード */
	struct hvr_repli_sync_arg	inarg;	/*! ioctl関数引数格納領域 */
	int				line_num;		/*! エラー発生行 */
	int			rc;
	unsigned long		irq_reg;
	unsigned long		irq;		/*P1010538*/

	struct hvr_t_ioctl_repli_sync_ret	trc_data;
	struct hvr_t_ioctl_repli_conn_stat_err	trc_data2;	/*P1020785*/
	struct hvr_t_ioctl_repli_cluster_stat_err	trc_data3;	/*P1021271*/
	struct hvr_dsm_rdev	*dsm_rdev;
	int			dsm_host_id;
	struct hvr_rplmng	*save_rplmg;			/*P1020785*/
	struct hvr_connection	*conn;				/*P1020785*/
	unsigned long long	rplmng_lba0;			/*P1020785*/
	unsigned long long	rplmng_lba1;			/*P1020785*/
	unsigned long long	io_lba0;			/*P1020785*/
	unsigned long long	io_lba1;			/*P1020785*/
	struct hvr_dsm_cluster	*dsm_cluster;			/*P1020785*/
	int			diff_sync;			/*P1021196*/

	int			in_io_suspend;			/*P1021130*/
	unsigned long		io_timeout;			/*P1021130*/
	unsigned long		dsmr_timeout;			/*P1021130*/
	unsigned long		dsmw_timeout;			/*P1021130*/
	struct hvr_dirty_record_area	*darea;			/*P1021130*/
	struct hvr_diff_bitmap_info	*diff_info;		/*P1021130*/
	int			new_bits;			/*P1021130*/
	struct hvr_vol_device	*hvdev;				/*P1021130*/


	retcode = 0;						/*P1010379*/
	base = hvr_get_hvr_base();
	line_num  = 0;
	iobuf_ptr = NULL;
	hrdev = NULL;
	save_rplmg = NULL;					/*P1020785*/
	conn = NULL;						/*P1020785*/
	in_io_suspend = 0;					/*P1021130*/
	/*通常のタイムアウト時間を設定*/			/*P1021130*/
	dsmr_timeout = HVR_R_LOCK_TIMEOUT;			/*P1021130*/
	dsmw_timeout = HVR_W_LOCK_TIMEOUT;			/*P1021130*/
	io_timeout = 0;						/*P1021130*/
	memset(&trc_data2, 0, sizeof(trc_data2));		/*P1020785*/
	dsm_cluster = &base->dsm_table->dsm_cluster;		/*P1021271*/

	/* ユーザ空間内の引数をカーネル空間にコピーする */
	rc = copy_from_user(&inarg, arg, sizeof(inarg));
	if (rc != 0) {
		retcode  = -EFAULT;
		line_num = __LINE__;
		goto err_trace;
	}

	inarg.detail_errcode = 0;

	base = hvr_get_hvr_base();				/*P1021130*/
	dsm_cluster = &base->dsm_table->dsm_cluster;		/*P1021130*/


	/* hvrRのデバイスファイル名に対するhvr_rpl_device構造体を検索し取得する */
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq_reg);
	hrdev = hvr_get_rdev_by_rpl_devname(inarg.repli_name);
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq_reg);
	if (hrdev == NULL) {
		/* hvr_rpl_device構造体が見つからない */
		/* リターン情報の設定 */
		inarg.rc = RC_ENOENT;

		trc_data.cmd = HVR_CTL_IOCTL_CMD_REPLI_SYNC;
		trc_data.arg_rc = inarg.rc;
		trc_data.line_num = __LINE__;
		trc_data.hrdev = NULL;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_SYNC_RET,
			&trc_data, sizeof(trc_data));

		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}

/*P1021271 begin*/
	if (inarg.type == TYPE_SYNC_START) {
		rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock,
				HVR_R_LOCK_TIMEOUT, 0);
		if (rc != 0) {
			inarg.rc = RC_DSM_ERR;
			line_num = __LINE__;
			goto out;
		}

		/* sync開始時、クラスタの状態がreadyであることを確認する */
		if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=
				HVR_CLST_STAT_READY) {
			inarg.rc = RC_CLST_STATUS;
			line_num = __LINE__;
			memset(&trc_data3, 0, sizeof(trc_data3));
			trc_data3.clst_stat = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
			hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
			trc_data3.line_num = line_num;
			trc_data3.rc = inarg.rc;
			hvr_global_trc(HVR_TRC_MAIN,
					HVR_T_IOCTL_REPLI_CLUSTER_STAT_ERR,
					&trc_data3, sizeof(trc_data3));
			goto out;
		}

		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
	}
/*P1021271 end*/

	/* rpl_dev_lock(read) */
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		inarg.rc = RC_DSM_ERR;
		line_num = __LINE__;
		goto out;
	}
	dsm_host_id = hvr_get_dsm_host_by_hostname(base->self_host.hostname, hrdev->id);
	if (dsm_host_id == -1) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		inarg.rc = RC_DSM_ERR;
		line_num = __LINE__;
		goto out;
	}

	if (inarg.type == TYPE_SYNC_START) {
		
		/* ★ read_lockを確保して仮想共有メモリから対象の擬似デバイスの情報を取得する。*/
		/* ★ 仮想共有メモリを使用して、オペレーションが実行中ででないかを判定する*/
		/* SYNC_STARTを実行できるかを判定する */
		//retcode = hvr_check_sync_start_executable(&inarg);
		retcode = RC_SUCCESS; 
		/* 同期コピー実行不可能な場合はエラーでioctlをリターンする */
		if (retcode != RC_SUCCESS) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			inarg.rc = retcode;
			line_num = __LINE__;
			goto out;
		}
		/* 同期コピーの開始命令をprimaryのホストへネットワークで送信する。
		 * ただし、ioctlを実行したホストがprimaryの場合は
		 * 同期処理を開始する。
		 */

/*P1020785 begin*/
		/* 相手ホストが切り離された場合用に状態を保存 */

		/* dsm_rdevの状態をhrdevのバックアップ領域へ保存 */
		rc = hvr_save_dsm_rdev_to_hrdev(hrdev, dsm_rdev);
		if (rc != 0) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			inarg.rc = RC_ENOMEM;
			line_num = __LINE__;
			goto out;
		}

		/* hrdevの管理領域のキャッシュ情報を領域を確保 */
		save_rplmg = hvr_alloc_save_rplmng();
		if (save_rplmg == NULL) {
			/* old_dsm_rdev_entryを解放 */
			spin_lock_irqsave(&hrdev->hrdev_lock, irq);
			if (hrdev->old_dsm_rdev_entry != NULL) {
				kfree(hrdev->old_dsm_rdev_entry);
				hrdev->old_dsm_rdev_entry = NULL;
			}
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);

			inarg.rc = RC_ENOMEM;
			line_num = __LINE__;
			goto out;
		}
		memset(save_rplmg, 0, sizeof(struct hvr_rplmng) * HVR_RPL_MAX_DEV);

		/* hrdevの管理領域のキャッシュ情報を保存 */
		hvr_save_rplmng_from_hrdev(save_rplmg, hrdev);

		spin_lock_irqsave(&hrdev->hrdev_lock, irq);
		hrdev->save_rplmng[0] = save_rplmg;
		hrdev->save_rplmng[1] = save_rplmg + 1;
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

/*P1020785 end*/

		/* 自ホストがprimaryの場合は即座に同期を実行する */
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity	/*P1020800*/
				== HVR_RPL_ACT_ONLINE_PRIMARY) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode = hvr_repli_sync_main(&inarg, hrdev);
		} else {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);

			/* P1010538 begin */
			/* 擬似デバイスをcloseする時にsyncの後処理を行うため
			 * syncを発行したPID(secondary)を設定する。
			 */
			spin_lock_irqsave(&hrdev->hrdev_lock, irq);
			hrdev->rinfo.sync_start_pid = current->pid;
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
			/* P1010538 end */

			/* primaryではない場合はprimaryのホストに
			 * 送信する。
			 */
			retcode = hvr_send_start_sync(&inarg);
		}

		if (retcode != RC_SUCCESS) {
			inarg.rc = retcode;
			line_num = __LINE__;
			goto out;
		}

		
	} else if (inarg.type == TYPE_SYNC_CONT) {
		/* ★仮想共有メモリ */
		/* 同期コピー要否のチェックが必要 */
		/* 自ホストがprimaryの場合は即座に同期を実行する */
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity ==	/*P1020800*/
			 HVR_RPL_ACT_ONLINE_PRIMARY) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode = hvr_repli_sync_main(&inarg, hrdev);
		} else {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			/* primaryではない場合はprimaryのホストに
			 * 送信する。
			 */
			retcode = hvr_send_start_sync(&inarg);
		}

	} else {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		inarg.rc = RC_INVALID_TYPE;
		line_num = __LINE__;
		goto out;
	}

/*P1020785 begin*/
	/* 相手ホストの接続状態を確認し、切断されている場合は
	 * 共有メモリ、rplmngの状態を元に戻す。
	 * 一部の例外を除きRC_SYNC_COPY_DONE, RC_SYNC_INPROGRESS以外の場合は
	 * 切断を確認する処理へ入る。
	 * RC_EIOの場合はretry_lastが0だと切断を確認する処理へ入らない。
	 * retry_lastが1になるのはRC_EIOリトライの最後のリトライ時のみ。
	 */
	if ((retcode == RC_EIO && inarg.retry_last == 1) ||		/*P1020928*/
	    (retcode != RC_SYNC_INPROGRESS && retcode != RC_EIO &&	/*P1020928*/
	     retcode != RC_SYNC_COPY_DONE)) {				/*P1021074*/

/*P1020928 begin*/
		/* バックアップ領域が存在しない場合は処理終了。
		 * 通常はバックアップ領域は存在する。
		 * このバックアップ領域が存在しない場合は意図しない動作となる。
		 */
		spin_lock_irqsave(&hrdev->hrdev_lock, irq);
		if (hrdev->save_rplmng[0] == NULL) {
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
			inarg.rc = RC_ERROR;
			line_num = __LINE__;
			goto out;
		}
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
/*P1020928 end*/

		/* 相手ホストの接続状態を確認する */
		spin_lock_irqsave(&base->base_lock, irq);
		conn = hvr_get_connection_to_remote_2host();
		if (conn == NULL) {
			spin_unlock_irqrestore(&base->base_lock, irq);
		
			trc_data2.rc = RC_ENOENT;
			trc_data2.host_name[0] = '\0';
			trc_data2.line_num = __LINE__;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CONN_STAT_ERR,
				&trc_data2, sizeof(trc_data2));
		
			inarg.rc = RC_ERROR;
			line_num = __LINE__;
			goto out;
		}
		rc = hvr_host_check_disconnect(conn);
		spin_unlock_irqrestore(&base->base_lock, irq);

		if (rc != 0) {
			/* 相手ホストの接続状態が切断された */
			/* 共有メモリ、rplmngの状態を元に戻す */

/*P1021130 begin*/
			/* 運用中同期の指定がある場合はblock層からのI/Oを保留させ
			 * I/Oがなくなるまで待ち、
			 * I/O保留中の場合のタイムアウト時間を設定
			 * I/O保留解除はclose処理で行う
			 */
			if ((inarg.func & HVR_SYNC_IN_OPE) != 0) {
				spin_lock_irqsave(&hrdev->hrdev_lock, irq);
				hvr_suspend_repli_blkio(hrdev);
				in_io_suspend = 1;
				/* 仕掛中のI/Oがあれば、I/O完了待ちのスレッド数を
				 * インクリメントして仕掛中のI/Oの完了を待つ
				 */
				if (hrdev->p_inprogress_io > 0) {
					hrdev->complete_blkio_wait_count++;
					spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
					hvr_wait_for_completion(&hrdev->complete_blkio_wait);
				} else {
					spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
				}

				dsmr_timeout = HVR_R_LOCK_SYNC_IN_OPE_TIMEOUT;
				dsmw_timeout = HVR_W_LOCK_SYNC_IN_OPE_TIMEOUT;
				io_timeout = HVR_IO_SUSPEND_TO_MS;
			}
/*P1021130 end*/

			trc_data2.rc = RC_HOST_DISCONNECT;
			trc_data2.host_name[0] = '\0';
			trc_data2.conn_stat = conn->stat;

			/* cluster_lock(read) */
			rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, dsmr_timeout, 0);	/*P1021130*/
			if (rc != 0) {
				trc_data2.line_num = __LINE__;
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CONN_STAT_ERR,
					&trc_data2, sizeof(trc_data2));

				inarg.rc = RC_DSM_ERR;
				line_num = __LINE__;
				goto out;
			}
			rplmng_lba0
				= dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hrdev->hvdevs[0]->dev_id].rplmng_lba;
			rplmng_lba1
				= dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hrdev->hvdevs[1]->dev_id].rplmng_lba;
			hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

			/* rpl_dev_lock(write) */
			dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
			rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, dsmw_timeout);	/*P1020924*//*P1021130*/
			if (rc != 0) {
				trc_data2.line_num = __LINE__;
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CONN_STAT_ERR,
					&trc_data2, sizeof(trc_data2));

				inarg.rc = RC_DSM_ERR;
				line_num = __LINE__;
				goto out;
			}

			spin_lock_irqsave(&hrdev->hrdev_lock, irq);

			/* 差分同期機能の状態をローカルに保存する。 */
			diff_sync = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].control_opt.diff_sync;	/*P1021196*/

			/* hrdevの管理領域のキャッシュ情報のシーケンス番号を更新 */
			/* EBS1, EBS2両方ともにシーケンス番号を更新する */
			hrdev->save_rplmng[0]->state_blk.seqno =
				dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rplmng_seqno + 1;
			hrdev->save_rplmng[1]->state_blk.seqno =
				dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rplmng_seqno + 1;

/*P1021196 begin*/
			/* TYPE_SYNC_CONTかつ差分同期機能が有効の場合は
			 * 全面不一致フラグをOFFにする。
			 * TYPE_SYNC_STARTで差分ビットマップへ変換済みであり、
			 * 差分ビットマップで同期進捗が管理されているため、
			 * 全面不一致フラグは復元せずOFFのままとする。
			 */
			if (inarg.type == TYPE_SYNC_CONT &&
			    diff_sync == HVR_REPLI_CONTROL_OPT_ON) {
				hrdev->save_rplmng[0]->state_blk.all_data_unmatch_flag =
					HVR_RPL_UNMATCH_OFF;
				hrdev->save_rplmng[1]->state_blk.all_data_unmatch_flag =
					HVR_RPL_UNMATCH_OFF;
			}
/*P1021196 end*/

			/* hvr_dsm_rdevのシーケンス番号を更新する */
			hrdev->old_dsm_rdev_entry->rplmng_seqno =
				dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rplmng_seqno + 1;

			/* ディスク上の管理領域を書き換える */
			/*   A面、B面のどちらを更新するかを決定する */
			io_lba0 = rplmng_lba0 + HVR_RPLMNG_TBL_OFFSET;
			if ((hrdev->save_rplmng[0]->state_blk.seqno % 2) != 0) {
				io_lba0 += HVR_TABLE_SECTOR;
			}
			io_lba1 = rplmng_lba1 + HVR_RPLMNG_TBL_OFFSET;
			if ((hrdev->save_rplmng[1]->state_blk.seqno % 2) != 0) {
				io_lba1 += HVR_TABLE_SECTOR;
			}
/*P1020801 begin*/
			/* グローバル面をローカル面にコピーする */
			memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
				&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
				sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
/*P1020924 begin*/
			/* hrdevへ保存していたdsm_rdevバックアップから */
			/* 共有メモリへ戻す */
			memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL],
				hrdev->old_dsm_rdev_entry,
				sizeof(struct hvr_dsm_rdev_entry));

/*P1021196 begin*/
			/* TYPE_SYNC_CONTかつ差分同期機能が有効の場合は
			 * 全面不一致フラグをOFFにする。
			 * TYPE_SYNC_STARTで差分ビットマップへ変換済みであり、
			 * 差分ビットマップで同期進捗が管理されているため、
			 * 全面不一致フラグは復元せずOFFのままとする。
			 */
			if (inarg.type == TYPE_SYNC_CONT &&
			    diff_sync == HVR_REPLI_CONTROL_OPT_ON) {
				dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].all_data_unmatch_flag =
					HVR_RPL_UNMATCH_OFF;
			}
/*P1021196 end*/

			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

			/* updateする */
			dsm_rdev->seqno++;
			rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
			if (rc != 0) {
				hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

				trc_data2.line_num = __LINE__;
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CONN_STAT_ERR,
					&trc_data2, sizeof(trc_data2));

				inarg.rc = RC_DSM_ERR;
				line_num = __LINE__;
				goto out;
			}
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
/*P1020924 end*/

			/* hrdevの管理領域のキャッシュ情報を戻す */
			hvr_recover_rplmng_to_hrdev(
				hrdev->save_rplmng[0],
				hrdev);

			/* EBSの管理領域を戻す */
			rc = hvr_ioctl_rpl_mng_io(hrdev->hvdevs[0],
				io_lba0, (char *)hrdev->save_rplmng[0],
				sizeof(struct hvr_rplmng),
				DMA_TO_DEVICE, io_timeout);	/*P1021130*/
			if (rc != 0) {
				trc_data2.line_num = __LINE__;
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CONN_STAT_ERR,
					&trc_data2, sizeof(trc_data2));
			}

			rc = hvr_ioctl_rpl_mng_io(hrdev->hvdevs[1],
				io_lba1, (char *)hrdev->save_rplmng[1],
				sizeof(struct hvr_rplmng),
				DMA_TO_DEVICE, io_timeout);	/*P1021130*/
			if (rc != 0) {
				trc_data2.line_num = __LINE__;
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CONN_STAT_ERR,
					&trc_data2, sizeof(trc_data2));
			}

			retcode = RC_HOST_DISCONNECT;

			trc_data2.line_num = __LINE__;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CONN_STAT_ERR,
				&trc_data2, sizeof(trc_data2));
		}
	}
/*P1020785 end*/

	inarg.rc = retcode;

out:

/*P1020785 begin*/
	/* 一部の例外を除きRC_SYNC_COPY_DONE, RC_SYNC_INPROGRESS以外の場合は
	 * sync処理を中断するため、共有メモリ、rplmngバックアップ領域を解放する。
	 * RC_EIOの場合はretry_lastが0だとsync処理を中断しないため解放しない。
	 * retry_lastが1になるのはRC_EIOリトライの最後のリトライ時のみ。
	 */
	if ((retcode == RC_EIO && inarg.retry_last == 1) ||		/*P1020928*/
	    (retcode != RC_SYNC_INPROGRESS && retcode != RC_EIO &&	/*P1020928*/
	     retcode != RC_SYNC_COPY_DONE)) {				/*P1021074*/
/*P1021130 begin*/
		/* 運用中同期の指定があり、I/O保留中でない場合は
		 * block層からのI/Oを保留させI/Oがなくなるまで待つ
		 * I/O保留解除はclose処理で行う
		 */
		if ((inarg.func & HVR_SYNC_IN_OPE) != 0 &&
		    in_io_suspend == 0) {
			spin_lock_irqsave(&hrdev->hrdev_lock, irq);
			hvr_suspend_repli_blkio(hrdev);
			in_io_suspend = 1;
			/* 仕掛中のI/Oがあれば、I/O完了待ちのスレッド数を
			 * インクリメントして仕掛中のI/Oの完了を待つ
			 */
			if (hrdev->p_inprogress_io > 0) {
				hrdev->complete_blkio_wait_count++;
				spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
				hvr_wait_for_completion(&hrdev->complete_blkio_wait);
			} else {
				spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
			}
		}
/*P1021130 end*/

		spin_lock_irqsave(&hrdev->hrdev_lock, irq);
		if (hrdev->save_rplmng[0] != NULL) {
			/* save_rplmngは2個連続したstruct hvr_rplmng領域を
			 * 確保している。そのためhrdev->save_rplmng[0]のみ
			 * を解放すればよい。
			 */
			kfree(hrdev->save_rplmng[0]);
			hrdev->save_rplmng[0] = NULL;
			hrdev->save_rplmng[1] = NULL;
		}

		if (hrdev->old_dsm_rdev_entry != NULL) {
			kfree(hrdev->old_dsm_rdev_entry);
			hrdev->old_dsm_rdev_entry = NULL;
		}
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

/*P1021400 begin*/
		/* 運用中同期の指定がある場合は、IO保留中にエラー処理する必要が
		 * あるため、ここでSTALE化およびdirtyレコードを差分bmに変換する
		 */
		if ((inarg.func & HVR_SYNC_IN_OPE) != 0 &&
		    retcode != RC_SYNC_COMPLETE) {
			/* unblkの処理を流用して必ずSTALE化、dirty-差分bm変換 */
			rc = hvr_devctl_unblk_conv_dirty_to_bitmap(hrdev, 1);
			if (rc != 0 && rc != RC_UNBLK_SUCC_DIRTY_STALE) {
				trc_data2.line_num = __LINE__;
				trc_data2.rc = RC_SYNC_EUPDATE;		/*P1021562*/
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_CONN_STAT_ERR,
					&trc_data2, sizeof(trc_data2));
				
				/* ioctlで返すsyncの実行結果には
				 * 最初にsyncがエラーになった要因を返す
				 */				/*P1021562*/
				inarg.rc = retcode;		/*P1021562*/
				line_num = __LINE__;
				goto out2;
			}
		}
/*P1021400 end*/
	}
/*P1020785 end*/

out2:								/*P1021130*/

/*P1021400 begin*/
	/* block層からのI/O保留中だったらI/O保留を解除する */
	if (in_io_suspend != 0) {
		spin_lock_irqsave(&hrdev->hrdev_lock, irq);
		hvr_restart_repli_blkio(hrdev);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		in_io_suspend = 0;
	}
/*P1021400 end*/

	/* リターン情報の設定 */
	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
		retcode  = -EFAULT;
		line_num = __LINE__;
		goto err_trace;
	}
	trc_data.cmd = HVR_CTL_IOCTL_CMD_REPLI_SYNC;
	trc_data.arg_rc = inarg.rc;
	trc_data.type = inarg.type;
	trc_data.line_num = line_num;
	trc_data.rc = 0;
	trc_data.hrdev = hrdev;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_SYNC_RET,
		&trc_data, sizeof(trc_data));
	return 0;

err_trace:
	trc_data.cmd = HVR_CTL_IOCTL_CMD_REPLI_SYNC;
	trc_data.arg_rc = 0;
	trc_data.type = 0;
	trc_data.line_num = line_num;
	trc_data.rc = retcode;
	trc_data.hrdev = hrdev;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_SYNC_RET,
		&trc_data, sizeof(trc_data));
	return retcode;
}


/*# ****************************************************************************
プライマリホストにネットワーク経由でIOCTL(HVR_CTL_IOCTL_CMD_REPLI_SYNC)を送信する

返り値
 0		正常終了
 RC_ENOMEM	異常終了：メモリ不足
 RC_ENOENT_RPL	異常終了：対象のRPLが存在しない
 RC_ERROR	異常終了：送信でエラーが発生した

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 プライマリホストから本関数が呼び出される事が無いようにすること
*******************************************************************************/
int hvr_send_start_sync(
		struct hvr_repli_sync_arg *karg) 	/* ioctlの引数(カーネル空間)*/
{
	struct hvr_base		*base;
	struct hvr_connection	*conn;
	struct hvr_host		*host;
	struct hvr_operation_result	*result_remote;

	int			retcode;	/*! 返り値                    */
	int			line_num;	/*! エラー発生行              */
	int 			rc_is_err;	/*! 返り値                    */
	int 			i;		/*! ループ用カウンタ          */

	struct hvr_t_send_start_sync trc_data;
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;

	result_remote = NULL;
	retcode = 0;
	karg->rc = RC_SUCCESS;
	
	base = hvr_get_hvr_base();
	host = &base->self_host;


	/* プライマリのホストとのコネクションを探索する */
	/* 本コードは仮で最初に見つかったホストをプライマリとしているが、
	 * 仮想共有メモリから判定する必要あり。
	 */
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		conn = host->connections[i];
		if ((conn != NULL) &&
		    (strncmp(conn->r_host->hostname, 
			     host->hostname,
			     HVR_MAX_HOSTNAME) != 0)) {
			break;
		}
	}
	/* リモート側に同期開始処理を送信 */
	
	ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL, HVR_PKT_STYPE_SYNC, HVR_PKT_SSTYPE_CNT_DATA_EXCHG, HVR_PKT_TYPE_REQ);
	ope_mng = hvr_tcp_create_sendmng(conn, ope_type, karg, sizeof(struct hvr_repli_sync_arg), hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
	if (IS_ERR(ope_mng)) {
		karg->rc = RC_ENOMEM;
		return RC_ENOMEM;
	}
/*P1020892 end*/
	rc_is_err = hvr_tcp_send_operation_wait(ope_mng);
	
	switch (rc_is_err) {
	case 0:
		if (ope_mng->result == RC_SYNC_COMPLETE ||
		    ope_mng->result == RC_SYNC_COPY_DONE ||
		    ope_mng->result == RC_SYNC_INPROGRESS) {
			retcode = ope_mng->result;
		} else {
			retcode = ope_mng->result;
			line_num = __LINE__;
		}
		if (ope_mng->resp_packet_size == sizeof(struct hvr_repli_sync_arg)) {
			memcpy((char *)karg, ope_mng->resp_packet_body + HVR_TCP_PKT_HDR_SZ,
			min_t(size_t, sizeof(struct hvr_repli_sync_arg), ope_mng->resp_packet_size));
		} else {
			retcode = RC_ERROR;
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
	
	
	if (retcode != RC_SYNC_COMPLETE &&
	    retcode != RC_SYNC_COPY_DONE &&
	    retcode != RC_SYNC_INPROGRESS) {
		pr_err("remote sync error. %d\n", line_num);
	}
	trc_data.line_num = line_num;
	trc_data.rc = retcode;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_SEND_START_SYNC,
		&trc_data, sizeof(trc_data));

	/* 終了 */
	return (retcode);
}


/*# ********************************************************************
ioctlでのレプリケーション擬似デバイスのユーザデータ領域へのreadの完了処理

返り値
 RQ_END_IO_FREE:	正常終了

ロック
 必須条件:	無し
 確保解放:	cmnd_lock、hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
enum rq_end_io_ret hvr_end_p_sync_read(
	struct request *req,
	blk_status_t blk_status)
{
	struct hvr_rpl_device	*hrdev;
	struct hvr_rpl_cmnd *rcmnd;
	int rpl_id_local;			/* プライマリ側の
						 * ローカルボリュームのID
						 */
	int retry_type;				/* リトライするか否かの判定結果 */
	unsigned long irq;
	unsigned int seq;

	rcmnd = req->end_io_data;

	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	hrdev = rcmnd->hrdev;
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);

	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	rpl_id_local = hvr_get_hvdev_rpl_id(hrdev, HVR_VOL_TYPE_LOCAL);
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

	spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
	seq = rcmnd->ioseq;


	/* ローカルボリュームのIOが完了した事を記録する */
	rcmnd->complete_io[rpl_id_local] = 1;

	/* IOの結果を格納する(IOの要求元で参照する) */
	rcmnd->blk_status = blk_status;					/*P1021034*/

	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);

/* 01-02の25/01/07のIR版では、syncオペレーションによるEBS1へのreadIOのリトライをHVRDで制御しない。
 */

#if 0									/*P1021044*/
	/* IOエラーの場合はリトライするかを判定する*/
	if (blk_status != BLK_STS_OK) {
		retry_type = hvr_decide_retry_type_local(hrdev, rcmnd, rpl_id_local);
		/* リトライする場合は再発行する */
		switch (retry_type) {
		case HVR_IO_NORETRY:
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
			break;
		case HVR_IO_DO_RETRY:	
		//	trc_data1.label = 10;
		//	trc_data1.local_req = local_req;
		//	trc_data1.blk_status = blk_status;
		//	trc_data1.rpl_cmnd = rcmnd;
		//	trc_data1.rpl_id_local = rpl_id_local;
		//	trc_data1.max_retry_count = 
		//		rcmnd->rcount[rpl_id_local].max_retry_io_count;
		//	trc_data1.retry_count = 
		//		rcmnd->rcount[rpl_id_local].retry_io_count;

			/* リトライするため、IO完了フラグをリセットする */
			rcmnd->complete_io[rpl_id_local] = 0;

			/* リトライ回数を増加させる */
			rcmnd->rcount[rpl_id_local].retry_io_count++;

			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
			hvr_queue_retry_io_local(rcmnd);
			return RQ_END_IO_NONE;
		case HVR_IO_RETRYOUT:
			/* IO完了/IOキャンセル共通処理を呼び出す */
			rcmnd->p_blk_status_local = blk_status;
			hvr_try_complete_req(hrdev, rcmnd,	/*P1020824*/
				   HVR_IODONE_TYPE_VOL_LOCAL, irq);
			break;
		default:
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);	/*P1010622*/
			break;
		}
	} else {
/*P1021005 begin*/
// syncオペレーションは本関数でcomplete発効後、
// hvr_ioctl_repli_userdata_io_readでrcmndを解放するため、
// rcmnd_refcountやentryを使った解放処理は不要である
//		rcmnd->p_req_refcount &= ~HVR_RCMND_REQ_RCNT_ST_EBS1_IO;
//		hvr_dec_rcmnd_refcount(rcmnd);	/* EBS1へIO中 */
//		if (rcmnd->p_req_refcount == 0x0) {
//			rcmnd->rcmnd_refcount++;	/* IOコールバック中 */
//			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
//			spin_lock_irqsave(&hrdev->hrdev_lock, irq);
//			/* IO処理中のrcmndのリスト(rcmnd_in_progress)から削除する */
//			list_del_init(&rcmnd->entry);
//			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
//			spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
//
//		}
//		hvr_delete_timer(HVR_TM_P_LOCAL_IO, rcmnd, 0, NULL);	/*P1010660*/
/*P1021005 end*/
		spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);		/*P1010660*/
	}
#endif	/*if 0*/							/*P1021044*/

	complete(&rcmnd->syncio_done_wait);

	/* rquest配下のbioを全て解放する */
	hvr_rq_unprep_clone(req);

	return RQ_END_IO_FREE;
}


/*# ********************************************************************
レプリケーション擬似デバイスのユーザデータ領域に対するIOを発行する。
(ioctl専用パス)

返り値
 0:			成功
 -EINVAL:		内部エラー
 -EIO:			IOエラー
 -ENOMEM:		メモリ不足
 BLK_STS_RESOURCE:	メモリ不足

ロック
 必須条件:	無し
 確保解放:	hrdev_lock,cmnd_lock hndev->hndev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
int hvr_ioctl_repli_userdata_io_read(
	struct hvr_vol_device *hvdev,	/* i  : IO対象のhvr_vol_device構造体 */
	unsigned long long lba,		/* i  : IOを発行するoffsetのLBA */
	struct page *buffer_pages,	/* io : データ転送のためのI/Oバッファ */
	unsigned int buffer_size,	/* i  : IOバッファサイズ */
	unsigned int read_size,		/* i  : Writeサイズ */
	enum dma_data_direction direct,	/* i  : データの転送方向
					 *      DMA_FROM_DEVICE(read)/
					 *      DMA_TO_DEVICE(write)
					 */
	int opt)			/* i  : 発行するIOの種類
					 *      HVR_OPT_MIRROR_COMPARE/
					 *      HVR_OPT_MIRROR_SYNC/
					 *      HVR_OPT_WAIT
					 */
{
	struct hvr_base			*base;
	struct request_queue *rq;	/* ローカルボリュームのrequest queue*/
	struct request *req;	/* ローカルボリュームのrequest */
	struct hvr_rpl_cmnd *rcmnd;
	struct hvr_rpl_device	*hrdev;

	unsigned long int irq_rdev;
	unsigned long int irq_rcmnd;

	blk_status_t rc;
	int ret;
	int nr_pages;
	int line_num;
	struct hvr_t_ioctl_repli_userdata_io_read trc_data;


	base = hvr_get_hvr_base();
	
	rq = hvdev->rq;
	hrdev = hvdev->hrdev;
	
	/* バッファサイズが不足している場合はエラー */
	if (buffer_size < read_size) {
		line_num = __LINE__;
		ret = -EINVAL;
		goto err;
	}

	/* 必要なページ数を計算 */
	nr_pages = (read_size + PAGE_SIZE - 1) / PAGE_SIZE;



	rcmnd = hvr_alloc_rpl_cmnd(NULL, hrdev, NULL);
	if (rcmnd == NULL) {
		/* メモリ不足で確保に失敗した場合はI/O発行しない */
		/* 独自トレースはhvr_alloc_rpl_cmnd内で採取済み */
		return BLK_STS_RESOURCE;
	}
	/*P1010676 delete*/
	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);

	rcmnd->p_req_rpl = NULL;		/*P1010676*/
	rcmnd->p_rmng_upd_status = HVR_RMNG_UPD_NONE;

/*P1021005 begin*/
// syncオペレーションは本関数でreadを発行し、
// hvr_end_p_sync_read関数でIO完了処理が終了するまで待つ。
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
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);

/*P1021245 begin*/
	if (hrdev->in_force_reset != 0) {
		ret = -EIO;
		line_num = __LINE__;
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		goto err;
	}
	hrdev->p_localreq_allocated++;
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
/*P1021245 end*/

	init_completion(&rcmnd->syncio_done_wait);
	
	/* ローカルのボリュームに発行するrequestを確保する */
	req = hvr_alloc_request_and_check_status(		/*P1021245*/
			rq,
			REQ_OP_DRV_IN,
			0,					/*P1021245*/
			hrdev,					/*P1021245*/
			1);					/*P1021245*/
	if (IS_ERR(req)) {
		line_num = __LINE__;
		ret = -ENOMEM;
		goto err;
	}

	req->__sector = lba;
	req->__data_len = read_size;
	req->nr_phys_segments = nr_pages;
	req->cmd_flags = REQ_OP_READ;

	req->end_io = hvr_end_p_sync_read;
	req->end_io_data = rcmnd;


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

	ret = bio_add_page(req->bio, buffer_pages, read_size, 0);
	if (ret != read_size) {
		line_num = __LINE__;
		ret = -ENOMEM;
		goto free_bio;
	}

	spin_lock_irqsave(&rcmnd->cmnd_lock, irq_rcmnd);
	rcmnd->req_local = req;
	rcmnd->issue_io[hvdev->rpl_id] = 1;
	/* 初回のIO発行時刻を保存する */
	rcmnd->rcount[hvdev->rpl_id].first_io_issue_time = jiffies;
	spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq_rcmnd);

	rc = hvr_insert_cloned_request(req);
	if (rc != BLK_STS_OK) {
		line_num = __LINE__;
		ret = -EIO;
		goto free_bio;
	}
	hvr_dec_p_localreq_allocated(hrdev);			/*P1021245*/

	wait_for_completion(&rcmnd->syncio_done_wait);
	ret = rcmnd->blk_status;				/*P1021034*/
	mempool_free(rcmnd, &base->rpl_cmnd_pool);
	return ret;						/*P1021034*/

free_bio:
	bio_put(req->bio);
free_rq:
	hvr_mq_free_request(req);
	hvr_dec_p_localreq_allocated(hrdev);			/*P1021245*/
err:
	trc_data.line_num = line_num;
	trc_data.rc = ret;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_USERDATA_IO_READ,
		&trc_data, sizeof(trc_data));
	return ret;
}

/*# ********************************************************************
レプリケーション擬似デバイスのユーザデータ領域に対するIOを発行する。
(ioctl専用パス)

返り値
 0:			成功
 -EINVAL:		内部エラー
 -ENOMEM:		メモリ不足

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
int hvr_ioctl_repli_userdata_io_write(
	struct hvr_rpl_device *hrdev,	/* i  : IO対象のhvr_vol_device構造体 */
	unsigned long long lba,		/* i  : IOを発行するoffsetのLBA */
	struct page *buffer_pages,	/* io : データ転送のためのI/Oバッファ */
	unsigned int buffer_size,	/* i  : IOバッファサイズ */
	unsigned int write_size,	/* i  : Writeサイズ */
	enum dma_data_direction direct,	/* i  : データの転送方向
					 *      DMA_FROM_DEVICE(read)/
					 *      DMA_TO_DEVICE(write)
					 */
	int opt)			/* i  : 発行するIOの種類
					 *      HVR_OPT_MIRROR_COMPARE/
					 *      HVR_OPT_MIRROR_SYNC/
					 *      HVR_OPT_WAIT
					 */
{
	struct hvr_base *base;
	struct request_queue *rq;	/* ローカルボリュームのrequest queue*/
	struct request *req;		/* ローカルボリュームのrequest */

	blk_status_t rc;
	int ret;
	int nr_pages;
	int line_num;
	struct hvr_t_ioctl_repli_userdata_io_write trc_data;


	base = hvr_get_hvr_base();
	

	/* 擬似デバイスのrequest queueを取得 */
	rq = hrdev->gendisk->queue;

	/* バッファサイズが不足している場合はエラー */
	if (buffer_size < write_size) {
		line_num = __LINE__;
		ret = -EINVAL;
		goto err;
	}

	/* Writeサイズのページ数を計算 */
	nr_pages = (write_size + PAGE_SIZE - 1) / PAGE_SIZE;

	/* 擬似デバイスのIOパス(queue_rq)を使用するために、
	 * 擬似デバイスのrequestを確保する */
	/* blk_execute_rq()でIOを発行するために
	 * cmd_flagsにREQ_OP_DRV_OUTフラグを立てる。
	 * また、HVRD以外(その他のドライバやfs)がREQ_OP_DRV_OUTを立てて
	 * 発行する場合がありえるため、それらと区別するためにREQ_DRVも立てる
	 */
	req = blk_mq_alloc_request(
			rq,
			HVR_REQ_PRV_OUT,
			0);
	if (IS_ERR(req)) {
		line_num = __LINE__;
		ret = -ENOMEM;
		goto err;
	}

	req->__sector = lba;
	req->__data_len = write_size;
	req->nr_phys_segments = nr_pages;


	req->bio = NULL;
	req->biotail = NULL;

	/* bioを確保する */
	req->bio = bio_alloc_bioset(rq->disk->part0,
					nr_pages, 0, GFP_KERNEL, &fs_bio_set);
	

	ret = bio_add_page(req->bio, buffer_pages, write_size, 0);
	if (ret != write_size) {
		line_num = __LINE__;
		ret = -ENOMEM;
		goto free_bio;
	}

	req->bio->bi_end_io = hvr_end_clone_bio;

	/* requestを擬似デバイスのRequest Queueへ投入する */
	rc = blk_execute_rq(req, true);

/*P1010691 begin*/
	if (rc != 0) {
		line_num = __LINE__;
		ret = -EIO;
		goto free_req;
	}
/*P1010691 end*/

	/* request構造体を解放する */
	hvr_mq_free_request(req);

	return 0;

free_bio:
	bio_put(req->bio);
free_req:							/*P1010691*/
	hvr_mq_free_request(req);
err:
	trc_data.line_num = line_num;
	trc_data.rc = ret;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_USERDATA_IO_WRITE,
		&trc_data, sizeof(trc_data));
	return ret;

}
/*P1010123 end*/
/*P1020690 begin*/
/*# ****************************************************************************
レプリケーション用ioctl関数のstale処理

返り値
 RC_SUCCESS:			正常終了
 RC_OFFLINE:			hvrRがオフラインである
 RC_STALE_NOT_ACTIVITY:		hvrRがonline-secondaryでない
 RC_STALE_VOLNUM		hvrRにVOLが1つしか属していない
 RC_STALE_NOT_SYNC:		hvrRがsync状態でない
 RC_STALE_READ_VOLNUM:		指定したhvrRのVOLが1つしか読み込めなかった
 RC_ACCCTL_RDWR:		hvrRのアクセス制御状態がrw状態でない
 RC_STALE_EUPDATE:		レプリケーション管理領域更新失敗
 RC_ERROR:			VOLの状態が矛盾している

ロック
 必須条件:	無し
 確保解放:	hrdev_lock、rpl_dev_lock、cluster_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し。

*******************************************************************************/
int hvr_repli_stale_main(
	struct hvr_repli_stale_arg *arg_ptr,	/* io : ioctl引数領域の先頭アドレス */
	struct hvr_rpl_device *hrdev,		/* i  : hvrRのhrdevアドレス */
	char *mng_iobuf_ptr)			/* i  : 管理領域更新用IOバッファアドレス */
{
	struct hvr_vol_device 	*stale_hvdev;	/*! staleにするvolのdevice構造体アドレス */
	struct hvr_vol_device 	*sync_hvdev;	/*! syncで残るvolのdevice構造体アドレス */
	struct hvr_rplmng_state	*rplmng_state_ptr;
						/*! レプリ管理領域更新用バッファのアドレス */
	struct hvr_rplmng	*mngptr;	/*! 管理領域の有効面アドレス   */
	struct timespec64	now_tv;		/*! レプリ管理領域更新時刻     */
	unsigned long		irq;		/*! スピンロック用フラグ       */
	unsigned long		hvdev_irq;	/*! スピンロック用フラグ       */
	unsigned long long	io_lba;		/*! 管理領域の先頭LBA          */
	unsigned long long	io_lba_wk;	/*! 管理領域の先頭LBA          */
	unsigned long		io_size;	/*! 管理領域IO用バッファサイズ */
	int			rc;		/*! 呼出先関数のリターンコード */
	int			retcode;	/*! 本関数のリターンコード     */
	int			line_num;	/*! エラー発生行               */
	int			stale_id;	/*! staleにするvolのレプリID   */
	int			sync_id;	/*! syncで残るvolのレプリID    */
	int			pre_seqno;	/*! seqno退避用                */
	int			pre_rpl_status;	/*! rpl_statusの退避用         */
	int			pre_real_dev_status;
						/*! real_dev_statusの退避用 */
	int			pre_all_data_unmatch_flag;
						/*! all_data_unmatch_flagの退避用 */
	int			dsm_host_id;
	char			*readbuf;	/*! 管理領域用バッファ         */
	unsigned int		read_size;	/*! 管理領域用バッファのサイズ */
	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_dsm_rdev_entry		*global_rdev_entry;
	struct hvr_t_repli_stale_mng_err	trc_data1;


	rc = 0;
	retcode = 0;
	line_num = 0;
	pre_seqno = 0;
	read_size = 0;
	stale_hvdev = NULL;
	sync_hvdev  = NULL;
	readbuf = NULL;
	
	/* トレースデータバッファの初期化 */
	memset((void *) &trc_data1, 0, sizeof(trc_data1));

	/* 管理領域read用バッファの確保 */
	read_size = (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);
	readbuf = (char *)kmalloc(read_size, GFP_KERNEL);
	if (readbuf == NULL) {
		retcode  = RC_ENOMEM;
		line_num = __LINE__;
		goto err;
	}
	memset(readbuf, 0, read_size);
	
	/* rpl_dev_lock(read) */
	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;
	
	spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);

	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock,
			    HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		goto err;
	}

	/* オペレーションを実行したホストのホストIDを特定する */
	dsm_host_id = hvr_get_dsm_host_by_hostname(
			base->self_host.hostname, hrdev->id);
	
	if (dsm_host_id == -1) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		goto err;
	}
	global_rdev_entry = &dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL];

	/* 擬似デバイスが2EBS構成以外エラー終了する */
	if (global_rdev_entry->rpl_count != 2) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_STALE_VOLNUM;
		line_num = __LINE__;
		goto err;
	}

	/* 擬似デバイスがオフライン状態ならエラー終了する */
	if (global_rdev_entry->rdev_each_host[dsm_host_id].activity == HVR_RPL_ACT_OFFLINE) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_OFFLINE;
		line_num = __LINE__;
		goto err;
	}

/*P1020888 delete*/
	/* 擬似デバイスの状態がsync,syncing以外エラー終了する */	/*P1021412*/
	if (global_rdev_entry->rpl_status != HVR_RPL_STATE_SYNC &&	/*P1021412*/
	    global_rdev_entry->rpl_status != HVR_RPL_STATE_SYNCING) {	/*P1021412*/
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_STALE_NOT_SYNC;
		line_num = __LINE__;
		goto err;
	}

	spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
	/* hvrRのアクセス制御状態がrw以外であればエラー */
	if (hrdev->rdev_cfg_value.acc_status != HVR_ACC_STATUS_RW) {	/*P1020891*/
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);		/*P1020890*/
		retcode  = RC_ACCCTL_RDWR;
		line_num = __LINE__;
		goto err;
	}
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);

//	/* habchdev rwのオンライン処理を保留する。 */
//	hsd_hab_online_suspend(sdM_device_ptr);
//
//	/* habchdev rwのオンライン処理中の場合、エラーにする。 */
//	if (sdM_minfo_mirror_ptr->online_inprogress ==
//	    HSDRVL_ONLINE_INPROGRESS_ON_HAB) {
//		retcode = RC_HAB_ONLINE_CONFLICT;
//		line_num = __LINE__;
//		goto err_unsuspend_hab_online;
//	}
//
//	/* sdMに対してのblock層からのIOを保留する */
//	hsd_suspend_mirror_blkio(sdM_device_ptr);
//
//	/* block層経由の滞留中IO数が0になるまで待つ */
//	hsd_wait_for_complete_mirror_blkio(sdM_device_ptr,
//	     &spinlock_flag, HSDRVL_NOUSE_TIMER, 0);

	spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
/*P1020888 begin*/
	/* 実行ホストのactivityはpriかsecか確認する */
	switch (global_rdev_entry->rdev_each_host[dsm_host_id].activity) {
	case HVR_RPL_ACT_ONLINE_PRIMARY:
		stale_hvdev = hvr_get_remote_hvdev(hrdev);
		sync_hvdev  = hvr_get_local_hvdev(hrdev);
		break;
	case HVR_RPL_ACT_ONLINE_SECONDARY:
		stale_hvdev = hvr_get_local_hvdev(hrdev);
		sync_hvdev  = hvr_get_remote_hvdev(hrdev);
		break;
	default:
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_ERROR;
		line_num = __LINE__;
		goto err;
	}
/*P1020888 end*/
/*P1021475 begin */
	if (stale_hvdev == NULL || sync_hvdev == NULL) {
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_STALE_READ_VOLNUM;
		line_num = __LINE__;
		goto err;
	}
/*P1021475 end */
	
	if (hrdev->hvdevs[0] == stale_hvdev) {
		stale_id = 0;
		sync_id  = 1;
	} else {
		stale_id = 1;
		sync_id  = 0;
	}
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);

	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		goto err_unsuspend;
	}

	/* 2つのVOLの状態に矛盾が無いことを確認する */
	/*! waitしている間にwriteエラーが発生した場合、
	 *  状態が変化している可能性があるため、再確認する
	 */
	switch (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
		vdev_dsm[stale_hvdev->dev_id].real_dev_status) {
	case HVR_RPL_VOLSTATE_SYNC:
		/* staleに変更するVOLのreal_dev_statusはsync */
		if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
		    vdev_dsm[sync_hvdev->dev_id].real_dev_status ==
		    HVR_RPL_VOLSTATE_SYNC) {
			/* syncで残すVOLのreal_dev_statusもsync */
			/*! 状態に矛盾がないことを確認するだけで何もしない。 */
		} else if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
		    vdev_dsm[sync_hvdev->dev_id].real_dev_status ==
		    HVR_RPL_VOLSTATE_STALE) {
			/* syncで残すVOLのreal_dev_statusがstale */
			hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode  = RC_STALE_REMAIN_VOL;
			line_num = __LINE__;
			goto err_unsuspend;
		} else {
			hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode  = RC_ERROR;
			line_num = __LINE__;
			goto err_unsuspend;
		}
		break;
	case HVR_RPL_VOLSTATE_STALE:
		/* staleに変更するVOLのreal_dev_statusはstale */
		if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
		    vdev_dsm[sync_hvdev->dev_id].real_dev_status ==
		    HVR_RPL_VOLSTATE_SYNC) {
			/* syncで残すVOLのreal_dev_statusはsync */
			/*! 状態に矛盾がないことを確認するだけで何もしない。 */
		} else {
			hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			retcode = RC_ERROR;
			line_num = __LINE__;
			goto err_unsuspend;
		}
		break;
	case HVR_RPL_VOLSTATE_NONE:
	default:
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_ERROR;
		line_num = __LINE__;
		goto err_unsuspend;
	}

	/* hvrRの状態を変更する前に、その状態を退避しておく。 */
	pre_rpl_status = global_rdev_entry->rpl_status;
	pre_real_dev_status = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].real_dev_status[stale_id];
	pre_seqno = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rplmng_seqno;	/*P1020734*/
	pre_all_data_unmatch_flag =
		dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].all_data_unmatch_flag; 	/*P1020734*/

	io_lba = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
			vdev_dsm[sync_hvdev->dev_id].rplmng_lba;
	io_lba_wk = io_lba;					/*P1020808*/
	
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
	hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);

	/* 指定されたVOLの管理領域を読み込む */
	/*! staleオペレーションはsecondaryホストから実行する
	 *  secondaryホストのrinfoはのseqnoが格納されていないため
	 *  レプリ管理領域からseqnoを取得する。
	 */
	rc = hvr_ioctl_rpl_mng_io(stale_hvdev, 
			io_lba + HVR_RPLMNG_TBL_OFFSET, readbuf,
			sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM,
			DMA_FROM_DEVICE, 0);
	
	if (rc != 0) {
		retcode  = RC_EIO;
		line_num = __LINE__;
		goto err_unsuspend;
	}
	
	spin_lock_irqsave(&(stale_hvdev->hvdev_lock), hvdev_irq);
	mngptr = hvr_check_valid_rplmng(stale_hvdev, readbuf);
	spin_unlock_irqrestore(&(stale_hvdev->hvdev_lock), hvdev_irq);
	if (mngptr == NULL) {
		/* 管理領域の形式が不正 */
		retcode  = RC_INVALID_MRMNG;
		line_num = __LINE__;
		goto err_unsuspend;
	}

	/* rpl_dev_lock(write) */
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		goto err_unsuspend;
	}
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
	/* レプリケーション擬似デバイスの状態をstaleに変更する */
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_status = HVR_RPL_STATE_STALE;

	/* 実行ホストのボリュームを状態をstaleに変更する */
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[stale_id] = HVR_RPL_VOLSTATE_STALE;

/*P1020734 begin*/
	/* hvrRのrinfo構造体内変数の更新 */
	/* 管理領域から取得したseqnoを格納する */
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno = mngptr->state_blk.seqno;
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno++;
//	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].all_data_unmatch_flag = HVR_RPL_UNMATCH_ON; /*P1021040*/
/*P1020734 end*/

/*P1020734 delete*/

	/* レプリ管理領域更新用バッファの初期化 */
	spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
	rplmng_state_ptr = (struct hvr_rplmng_state *) mng_iobuf_ptr;
	memset((void *)rplmng_state_ptr, 0, sizeof(struct hvr_rplmng_state));

	/* レプリ管理領域状態情報ブロックの更新 */
	rplmng_state_ptr->seqno = 
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno; /*P1020734*/
	rplmng_state_ptr->rpl_status = HVR_RPL_STATE_STALE;
	rplmng_state_ptr->real_dev_status[stale_id] = HVR_RPL_VOLSTATE_STALE;
	rplmng_state_ptr->real_dev_status[sync_id]  = HVR_RPL_VOLSTATE_SYNC;
	rplmng_state_ptr->nocopy_create_flag = hrdev->rinfo.nocopy_create_flag;
	rplmng_state_ptr->all_data_unmatch_flag = 
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].all_data_unmatch_flag; /*P1020734*/
	/* hrdevのロックを解放する */
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
	
	ktime_get_real_ts64(&now_tv);
	
	memcpy((void *)&(rplmng_state_ptr->update_time),
	       (void *)&now_tv, sizeof(struct timespec64));

	/* A面とB面のどちらを更新するかを決定 */
//	io_lba = sync_sdR_device_ptr->minfo.minfo_lu.mrmng_lba +
//	     HSDRVL_MRMNG_TBL_OFFSET + HSDRVL_MRMNG_A_STAT_OFFSET;
	io_lba = io_lba + HVR_RPLMNG_TBL_OFFSET + HVR_RPLMNG_A_STAT_OFFSET;
	if ((dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno % 2) != 0) { /*P1020734*/
		/* seqnoが奇数の場合はB面を更新 */
		/* LBAをレプリ管理領域の先頭へ進める */
		io_lba += HVR_TABLE_SECTOR;
	}
	io_size = sizeof(struct hvr_rplmng_state);
	
/*P1020734 begin*/
	/* updateする */
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		goto err_unsuspend;
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
/*P1020734 end*/

	/* 擬似デバイスを構成していたVOLのレプリ管理領域を更新する */
	/* はじめはsyncで残るVOLのレプリ管理領域を更新する */
	rplmng_state_ptr->rpl_id = sync_id;
	rc = hvr_ioctl_rpl_mng_io(sync_hvdev,
	    io_lba, (char *)rplmng_state_ptr, 
	    io_size, DMA_TO_DEVICE, 0);
	
	if (rc != RC_SUCCESS) {
		retcode = RC_STALE_EUPDATE;
		line_num = __LINE__;
		goto err_recv_lock;
	}

/*P1021207 delete*/
	/*! 構成変更を行わないため、キャッシュへの反映は不要 */

	/* stale対象のVOLのレプリ管理領域を更新する*/
	if (stale_hvdev != NULL) {
		rplmng_state_ptr->rpl_id = stale_id;
		rc = hvr_ioctl_rpl_mng_io(stale_hvdev, io_lba, 
			(char *)rplmng_state_ptr, io_size, 
			DMA_TO_DEVICE, 0);
		
		if (rc != RC_SUCCESS) {
			/* stale対象のVOLのレプリ管理領域の
			 * 更新に失敗した場合、正常終了するが
			 * 独自トレースは採取しておく。
			 */
			trc_data1.line_num = __LINE__;
			trc_data1.rc = rc;
			trc_data1.hvrR = hrdev;
			trc_data1.stale_hvdev = stale_hvdev;
			trc_data1.sync_hvdev  = sync_hvdev;
			strncpy(trc_data1.repli_name, 
				hrdev->devname, 
				HVR_MAX_REPLI_DEVICENAME);
			hvr_global_trc(HVR_TRC_MAIN,
			    HVR_T_REPLI_STALE_MNG_ERR,
			    &trc_data1, sizeof(trc_data1));
		}
	}

//	spin_lock_irqsave(&(hrdev->hrdev_lock), irq);

	/* 自己整合性回復機能が有効であれば
	 * dirtyレコード領域を有効レコード数0で更新する
	 */
//	if (sdM_minfo_mirror_ptr->control_opt.self_recv ==
//	    HSDRVL_MIRROR_CONTROL_OPT_ON) {
//		rc = hsd_mirror_dirty_clear(
//			sdM_device_ptr, &spinlock_flag);
//		if (rc != RC_SUCCESS) {
//			/* staleオペレーションは正常終了するが
//			 * 独自トレースは採取しておく。
//			 */
//			trc_data1.line_num = __LINE__;
//			trc_data1.rc = rc;
//			trc_data1.sdM = sdM_device_ptr;
//			trc_data1.stale_sdR = stale_sdR_device_ptr;
//			trc_data1.sync_sdR  = sync_sdR_device_ptr;
//			hsd_global_trc(HSDRVL_TRC_MAIN,
//			    HSDRVL_T_MIRROR_MNG_IOCTL_ERR_STALE,
//			    &trc_data1, sizeof(trc_data1));
//		}
//	}
//	
//	/* hvrRにIOの発行を保留していた状態を解除する。 */
//	hsd_restart_mirror_blkio(sdM_device_ptr);
//
//	/* habchdev rwのオンライン処理の保留を解除する。 */
//	hsd_hab_online_restart(sdM_device_ptr);
//
//	spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);

	/* 管理領域読み込み用バッファを解放する。 */
	if (readbuf != NULL) {
		kfree(readbuf);
	}
	return (RC_SUCCESS);
	
	/*! 以降、エラー処理 */
err_recv_lock:
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		/* 回復処理中にエラー発生した場合は処理を打ち切る */
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		goto err;
	}
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
	/* 更新した共有メモリ上の状態を元に戻す */
	if (pre_rpl_status != HVR_RPL_STATE_SYNCING) {
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_status = pre_rpl_status;
	} else {
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_status = HVR_RPL_STATE_STALE;
	}
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[stale_id] = pre_real_dev_status;

	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno =
		pre_seqno;					/*P1020734*/
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].all_data_unmatch_flag =
		pre_all_data_unmatch_flag;			/*P1020734*/

	/* updateする */
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		retcode  = RC_DSM_ERR;
		line_num = __LINE__;
		goto err;
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

err_unsuspend:
	/* sdMにIOの発行を保留していた状態を解除する。 */
//	hsd_restart_mirror_blkio(sdM_device_ptr);
//
//err_unsuspend_hab_online:
//	/* habchdev rwのオンライン処理の保留を解除する。 */
//	hsd_hab_online_restart(sdM_device_ptr);

err:
//	spin_unlock_irqrestore(sdM_device_ptr->hdev_lock, spinlock_flag);

	/* 管理領域読み込み用バッファを解放する。 */
	if (readbuf != NULL) {
		kfree(readbuf);
	}
	/* エラー終了時の独自トレースを採取する。 */
	trc_data1.line_num = line_num;
	trc_data1.rc = retcode;
	trc_data1.hvrR = hrdev;
	trc_data1.stale_hvdev = stale_hvdev;
	trc_data1.sync_hvdev  = sync_hvdev;
	strncpy(trc_data1.repli_name, 
		hrdev->devname, 
		HVR_MAX_REPLI_DEVICENAME);
	hvr_global_trc(HVR_TRC_MAIN, 
	    HVR_T_REPLI_STALE_MNG_ERR,
	    &trc_data1, sizeof(trc_data1));

	return (retcode);
}

/*# ****************************************************************************
レプリケーション用ioctl関数のHVR_REPLI_STALEコマンド処理

返り値
 0:			正常終了
 -EFAULT:		ioctl引数のコピー失敗

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること。
 arg->rcに格納される値は以下の通り。
 RC_INVALID_TYPE	異常終了：typeがTYPE_STALE以外
 RC_ENOENT_RPL		異常終了：指定されたhvrRが存在しない
 RC_ENOMEM		異常終了：IOバッファ確保に失敗した

 stale:指定されたレプリケーション用擬似デバイスをstale状態に変更する
*******************************************************************************/
int hvr_ioctl_repli_stale(
	void __user * arg)		/* io  : ioctlへの引数 */
{
	struct hvr_rpl_device	*hrdev;	/*! 指定されたhvrRのhrdevアドレス */
	unsigned long		mng_iobuf_size;	/*! 管理領域用IOバッファサイズ        */
	char			*mng_iobuf_ptr;	/*! 管理領域更新用IOバッファアドレス  */
	int			retcode;	/*! 本関数のリターンコード            */
	int			rc;		/*! 呼出先関数のリターンコード        */
	int			line_num;	/*! エラー発生行                      */
	unsigned long		irq;		/*! スピンロック用フラグ */
	struct hvr_base		*base;
	struct hvr_dsm_cluster	*dsm_cluster;

	struct hvr_repli_stale_arg	inarg;	/*! ioctl関数引数領域の先頭アドレス */
	struct hvr_t_ioctl_repli_stale_enter		trc_data1;
	struct hvr_t_ioctl_repli_stale_ret		trc_data2;
	struct hvr_t_ioctl_repli_stale_err		trc_data3;


	retcode = 0;
	rc = 0;
	line_num = 0;
	mng_iobuf_size = 0;
	hrdev = NULL;
	mng_iobuf_ptr = NULL;

	/* トレースデータバッファの初期化 */
	memset((void *) &trc_data1, 0, sizeof(trc_data1));
	memset((void *) &trc_data2, 0, sizeof(trc_data2));
	memset((void *) &trc_data3, 0, sizeof(trc_data3));

	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_REPLI_STALE_ENTER,
		&trc_data1, sizeof(trc_data1));

	/* ユーザ空間内の引数をカーネル空間にコピーする */
	rc = copy_from_user(&inarg, arg, sizeof(inarg));
	if (rc != 0) {
		retcode  = -EFAULT;
		line_num = __LINE__;
		goto err_trace;
	}
	
	inarg.detail_errcode = 0;
	
	/*引数typeのチェック*/
	switch (inarg.type) {
	case TYPE_STALE:
		inarg.rc = RC_SUCCESS;
		break;
	default:
		inarg.rc = RC_INVALID_TYPE;
		line_num = __LINE__;
		goto out;
		break;
	}

	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
	dsm_cluster = &base->dsm_table->dsm_cluster;
	spin_unlock_irqrestore(&base->base_lock, irq);
	/* cluster_lock(read) */
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		inarg.rc = RC_DSM_ERR;				/*P1020936*/
		line_num = __LINE__;
		goto out;
	}
	/* クラスタの状態がreadyか */
	if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=
		 HVR_CLST_STAT_READY) {
		/* 状態不正 */
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
		inarg.rc = RC_ENOENT;
		line_num = __LINE__;
		goto out;
	}
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
	
	/* 指定されたレプリケーション用擬似デバイスの
	 * hrdev構造体を取得する
	 */
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	hrdev = hvr_get_rdev_by_rpl_devname(inarg.repli_name);
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);

	if (hrdev == NULL) {
		/* hrdev構造体が見つからない */
		inarg.rc = RC_ENOENT_RPL;
		line_num = __LINE__;
		goto out;
	}

	/* 管理領域へIOを行うためのバッファの確保 */
	/*! 管理領域へのIOバッファは1面分確保する */
	mng_iobuf_size = sizeof(struct hvr_rplmng_state);
	mng_iobuf_ptr = (char *)kmalloc(mng_iobuf_size, GFP_KERNEL);
	if (mng_iobuf_ptr == NULL) {
		inarg.rc = RC_ENOMEM;
		line_num = __LINE__;
		goto out;
	}
	/* 確保したバッファの初期化 */
	memset(mng_iobuf_ptr, 0, mng_iobuf_size);

	/* 指定されたレプリケーション用擬似デバイスのrpl_statusと
	 * secondary側ボリュームのreal_dev_statusをstaleにする
	 */
	inarg.rc = hvr_repli_stale_main(&inarg,
			 hrdev, mng_iobuf_ptr);

	/* IOバッファの解放 */
	if (mng_iobuf_ptr != NULL) {
		kfree(mng_iobuf_ptr);
	}
	
out:
	/* カーネル空間内の引数をユーザ空間にコピーする */
	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
		retcode  = -EFAULT;
		line_num = __LINE__;
		goto err_trace;
	}

	trc_data2.arg_rc   = inarg.rc;
	trc_data2.type     = inarg.type;
	trc_data2.line_num = line_num;
	trc_data2.rc       = 0;
	trc_data2.hvrR     = hrdev;
	strncpy(trc_data2.repli_name, 
		inarg.repli_name, 
		HVR_MAX_REPLI_DEVICENAME);
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_IOCTL_REPLI_STALE_RET,
		&trc_data2, sizeof(trc_data2));
	
	return (0);

err_trace:
	trc_data3.arg_rc   = rc;
	trc_data3.type     = inarg.type;
	trc_data3.line_num = line_num;
	trc_data3.rc       = retcode;
	trc_data3.hvrR     = hrdev;
	strncpy(trc_data3.repli_name, 
		inarg.repli_name, 
		HVR_MAX_REPLI_DEVICENAME);
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_IOCTL_REPLI_STALE_ERR,
		&trc_data3, sizeof(trc_data3));
	
	return (retcode);
}
/*P1020690 end*/
/*P1020695 begin*/
/*# ****************************************************************************
hvdev->rplmngを設定してリモート側へも確保要求を行う

返り値
 0:			正常終了
 RC_EIO			TCP通信失敗
 RC_ENOMEM		リモート側でメモリ確保失敗
 RC_ERROR		TCP通信失敗
 RC_DSM_ERR		共有メモリ更新失敗

ロック
 必須条件:	無し
 確保解放:	base_lock, cluster_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し。

*******************************************************************************/
int hvr_rplmng_remote_alloc_request(
	struct hvr_vol_device	*hvdev,		/* io : 管理領域を設定するvolの
						 *     hvr_vol_device構造体
						 */
	struct hvr_rplmng	*mngptr,	/* i  : 読み出した管理領域 */
	char			*mngbuf)	/* i  : 呼び出し前に確保した
						 *      管理領域用バッファ
						 */
{
	unsigned long			irq;		/*! スピンロック用フラグ */
	struct hvr_host			*host;
	struct hvr_base			*base;
	struct hvr_connection		*conn;
	struct hvr_repli_config_update_rplmng_cache_arg
						config_update_rplmng_cache_arg;
	struct hvr_dsm_cluster		*dsm_cluster;
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;
	int 				rc_is_err;
	int				rc;
	int				i;

	/* 読みだした管理領域を管理領域用バッファにコピーし、
	 * 管理領域用バッファのアドレスをhvdev->rplmngに設定する。
	 */
	memcpy(mngbuf, mngptr, sizeof(struct hvr_rplmng));
	hvdev->rplmng = (struct hvr_rplmng *)mngbuf;
	
	/********************************************************************/
	/* 管理領域を別ホストにも送信をして別ホスト上のhvdev->rplmngに設定させる */
	/********************************************************************/
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
	host = &base->self_host;
	spin_unlock_irqrestore(&base->base_lock, irq);
	
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		conn = host->connections[i];
		if ((conn != NULL) &&
		    (strncmp(conn->r_host->hostname,
			host->hostname,
			HVR_MAX_HOSTNAME) != 0)) {
			break;
		}
	}
	config_update_rplmng_cache_arg.hvdev_id = hvdev->dev_id;
	memcpy(&config_update_rplmng_cache_arg.rplmng,
		mngptr, sizeof(struct hvr_rplmng));

	ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL,
			HVR_PKT_STYPE_CONFIG_UPDATE_RPLMNG_CACHE,
			HVR_PKT_SSTYPE_NONE,
			HVR_PKT_TYPE_REQ);
	ope_mng = hvr_tcp_create_sendmng(conn,
			ope_type, &config_update_rplmng_cache_arg,
			sizeof(struct hvr_repli_config_update_rplmng_cache_arg),
			hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
	if (IS_ERR(ope_mng)) {
		return (RC_ENOMEM);
	}
/*P1020892 end*/
	rc_is_err = hvr_tcp_send_operation_wait(ope_mng);
	
	switch (rc_is_err) {
	case 0:
		if (ope_mng->result == 0) {
			rc = 0;
		} else {
			rc = RC_EIO;
		}
		break;
	case -ENOMEM:
		rc  = RC_ENOMEM;
		break;
	default:
		rc  = RC_ERROR;
		break;
	}
	hvr_tcp_destroy_sendmng(ope_mng);

	if (rc != 0) {
		/* TCP通信が失敗した場合、hvdev->rplmngにNULLを設定する。
		 * 管理領域用バッファは呼び出し元で解放するので、ここでは
		 * 行わない。
		 */
		hvdev->rplmng = NULL;
		spin_lock_irqsave(&base->base_lock, irq);
		dsm_cluster = &base->dsm_table->dsm_cluster;
		spin_unlock_irqrestore(&base->base_lock, irq);
		rc_is_err = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
		if (rc_is_err != 0) {
			return (RC_DSM_ERR);
		}
/*P1020801 begin*/
		/* グローバル面をローカル面にコピーする */
		memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
			&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
			sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
		dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].
			vdev_dsm[hvdev->dev_id].real_dev_status =
				ST_DISABLE;

		/* updateする */
		dsm_cluster->seqno++;
		rc_is_err = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
		if (rc_is_err != 0) {
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
			return (RC_DSM_ERR);
		}
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
	}
	return (rc);
}
/*P1020695 end*/

/*P1020726 begin*/
/*# ****************************************************************************
online-secondaryとして発行していたEBSへのWrite(s_inprogress_wrio)が
すべて完了するまで待機する。

返り値
 0:			正常終了
 -ERESTARTSYS:		待機処理がシグナルにより中断された
 -EINVAL:		異常終了(通常あり得ない)
 -ETIMEDOUT		タイムアウト (対象擬似デバイスに設定されたIOタイムアウト値または
 				60秒の内のいずれか大きい値よりも処理時間が超過した場合)

ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

 特記事項
 本関数はオンライン処理中
 (global_rdev_entry->online_inprogressがHVR_ONLINE_INPROGRESS_OFF以外)でなければ
 呼び出してはならない

*******************************************************************************/
int hvr_wait_for_vol_write_completion(
	struct hvr_rpl_device *hrdev)
{
	unsigned long		irq;
/*P1020766 begin*/
	long				wait_rc;
	unsigned int		timeout_dsec;
	unsigned int		vol_rd_timeout_dsec;
	unsigned int		vol_wr_timeout_dsec;
	unsigned int		vol_rd_retry_timeout_dsec;
	unsigned int		vol_wr_retry_timeout_dsec;
	int					vol_rd_rcount;
	int					vol_wr_rcount;
	unsigned long		timeout_jiffies;
	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
/*P1020766 end*/


/*P1020766 begin*/
	wait_rc = 0;
	timeout_dsec = HVR_VOL_WRITE_WAIT_TIMEOUT_MIN_SEC * 10U;
	vol_rd_timeout_dsec = HVR_PARAM_DEF_VOL_RD_TIMEOUT;
	vol_wr_timeout_dsec = HVR_PARAM_DEF_VOL_WR_TIMEOUT;
	vol_rd_rcount = HVR_PARAM_DEF_VOL_RD_RCOUNT;
	vol_wr_rcount = HVR_PARAM_DEF_VOL_WR_RCOUNT;

	base = hvr_get_hvr_base();
	if (base != NULL && base->dsm_table != NULL) {
		int lock_rc;
		dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
		lock_rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
		if (lock_rc == 0) {
			vol_rd_timeout_dsec = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].vol_rd_timeout;
			vol_wr_timeout_dsec = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].vol_wr_timeout;
			vol_rd_rcount = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].vol_rd_rcount;
			vol_wr_rcount = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].vol_wr_rcount;
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		}
	}

	if (vol_rd_timeout_dsec == 0U) {
		vol_rd_timeout_dsec = HVR_PARAM_DEF_VOL_RD_TIMEOUT;
	}
	if (vol_wr_timeout_dsec == 0U) {
		vol_wr_timeout_dsec = HVR_PARAM_DEF_VOL_WR_TIMEOUT;
	}
	if (vol_rd_rcount < 0) {
		vol_rd_rcount = HVR_PARAM_DEF_VOL_RD_RCOUNT;
	}
	if (vol_wr_rcount < 0) {
		vol_wr_rcount = HVR_PARAM_DEF_VOL_WR_RCOUNT;
	}

	vol_rd_retry_timeout_dsec =
		vol_rd_timeout_dsec * (1U + (unsigned int)vol_rd_rcount);
	vol_wr_retry_timeout_dsec =
		vol_wr_timeout_dsec * (1U + (unsigned int)vol_wr_rcount);

	timeout_dsec = max(timeout_dsec, vol_rd_timeout_dsec);
	timeout_dsec = max(timeout_dsec, vol_wr_timeout_dsec);
	timeout_dsec = max(timeout_dsec, vol_rd_retry_timeout_dsec);
	timeout_dsec = max(timeout_dsec, vol_wr_retry_timeout_dsec);

	timeout_jiffies = msecs_to_jiffies((timeout_dsec + 20U) * 100U);
/*P1020766 end*/

	spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
	/* ボリュームへ発行中のWriteが無い場合は待機しない */
	if (hrdev->s_inprogress_wrio == 0) {
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
		return 0;
	}
	/* ボリュームへのWrite完了後などで呼び出される
	 * hvr_dec_s_inprogress_wrio()では、オンライン中であるかにかかわらず
	 * complete()を呼び出している。
	 * このため、completionを再度初期化してから完了を待機する。 */
	reinit_completion(&hrdev->vol_wr_cmpl_wait);
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);

/*P1020766 begin*/
	wait_rc = wait_for_completion_interruptible_timeout(
		&hrdev->vol_wr_cmpl_wait,
		timeout_jiffies);

	if (wait_rc > 0) {
		/* 正常終了の場合は何もしない */
	} else if (wait_rc == 0) {
		/* タイムアウト */
		return -ETIMEDOUT;
	} else if (wait_rc == -ERESTARTSYS) {
/*P1020766 end*/
		/* シグナルにより待機を中断された */
		return -ERESTARTSYS;
	} else {
		/* その他(あり得ない)*/
		return -EINVAL;
	}

	return 0;
}

/*# ****************************************************************************
リモート側のhvr_rpl_device構造体の値を更新する。

返り値
 0			正常終了
 -ENODEV		異常終了：指定されたデバイスが存在しない
 -EFAULT		異常終了：デバイスの状態異常により更新に失敗した

ロック
 必須条件:	無し
 確保解放:	hvr_dev_reg.reg_lock, hrdev->hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*******************************************************************************/
int hvr_refresh_rpl_dev_ioseq(
	struct hvr_rpl_device *hrdev,
	struct hvr_repli_online_arg *arg)
{
	unsigned long			irq;
	struct hvr_t_refresh_rpl_dev_ioseq trc_data1;
	int rc;


	/* hrdevを取得する */
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	hrdev = hvr_get_rdev_by_rpl_devname(arg->repli_name);
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
	if (hrdev == NULL) {
		/* hvr_rpl_device構造体が見つからない */
		/* リターン情報の設定 */
		arg->rc = RC_ENOENT_RPL;				/*P1020788*/
		return RC_ENOENT_RPL;					/*P1020788*/
	}

	spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
	/* トレース取得 */
	trc_data1.hrdev 		= hrdev;
	trc_data1.is_err 		= 0;
	trc_data1.is_sender 		= 0;
	trc_data1.before_rdev_ioseq 	= hrdev->ioseq;
	trc_data1.before_completed_ioseq= hrdev->completed_ioseq;
	trc_data1.after_rdev_ioseq 	= arg->new_ioseq;
	trc_data1.after_completed_ioseq = arg->new_ioseq - 1;
	trc_data1.arg_old_ioseq 	= arg->old_ioseq;
	trc_data1.arg_new_ioseq 	= arg->new_ioseq;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_REFRESH_RPL_DEV_IOSEQ,
		&trc_data1, sizeof(trc_data1));

	/* 処理中のWrite IOが残っている場合はエラー */
	if (hrdev->s_inprogress_wrio != 0) {
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
		arg->rc = RC_EFAULT;					/*P1020788*/
		trc_data1.is_err = arg->rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_REFRESH_RPL_DEV_IOSEQ,
			&trc_data1, sizeof(trc_data1));
		return RC_EFAULT;					/*P1020788*/
	}

	/* 更新後のIOシーケンス番号が現在のIOシーケンス番号よりも小さい場合はエラー */
	if (hvr_ioseq_compare(arg->new_ioseq, hrdev->ioseq) <= 0) {	/*P1020788*/
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
		arg->rc = RC_EINVAL;					/*P1020788*/
		trc_data1.is_err = arg->rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_REFRESH_RPL_DEV_IOSEQ,
			&trc_data1, sizeof(trc_data1));
		return RC_EINVAL;					/*P1020788*/
	}

	/* hvr_rpl_deviceのメンバの更新処理 */
	/* IOシーケンス番号を更新する */
	hrdev->ioseq = arg->new_ioseq;
	hrdev->completed_ioseq = hrdev->ioseq - 1;

	spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
	arg->rc = RC_SUCCESS;						/*P1020788*/
	return RC_SUCCESS;
}
/*P1020808 delete*/
/*P1020726 end*/
/*P1020808 begin*/
/*# *********************************************************************
指定された領域の管理領域エリアを0クリアする

返り値
 0    :	正常終了
 0以外:	クリアに失敗した

ロック
 必須条件:	無し
 確保解放:	無し
 
特記事項
 timeout=0の場合はOSデフォルトのIOタイマに従う			 P1021070
***************************************************************************/
int hvr_clear_rplmng_area_io(
	struct hvr_vol_device	*hvdev,
	unsigned long long	clear_start_lba,	/* クリア開始位置 */
	unsigned int 		clear_size,		/* クリアする全体のサイズ */	/*P1021070*/
	unsigned long		timeout)		/* タイムアウト時間(ms) */	/*P1021070*/
{
	int		rc;

	char			*iobuf;			/* 0データ用バッファ*/
	unsigned int 		buffsize; 		/* 確保するバッファのサイズ*/
	unsigned int 		res_size; 		/* クリアする残りのサイズ */
	unsigned long long	clear_io_lba;		/* IOするLBA位置 */
	unsigned int 		clear_io_size; 		/* IOするサイズ */
	
	
	/* IOバッファ確保 256KB以上のものは分割する*/
	buffsize = clear_size;
	if (clear_size > HVR_CLEAR_MNG_MAX_IOSIZE) {
		buffsize = HVR_CLEAR_MNG_MAX_IOSIZE;
	}
	iobuf = kmalloc(buffsize, GFP_KERNEL);
	if (iobuf == NULL) {
		return -ENOMEM;
	}
	memset(iobuf, 0, buffsize);

	/* 256KB以上のものは分割する */
	clear_io_lba = clear_start_lba;
	res_size = clear_size;
	while(res_size > 0) {
		if (res_size > HVR_CLEAR_MNG_MAX_IOSIZE) {
			clear_io_size = 
				HVR_CLEAR_MNG_MAX_IOSIZE;
		} else {
			clear_io_size = res_size;
		}
		
		rc = hvr_ioctl_rpl_mng_io_timeout(		/*P1021070*/
			hvdev,
			clear_io_lba,
			iobuf,
			clear_io_size,
			DMA_TO_DEVICE,
			0,					/*P1021070*/
			timeout);				/*P1021070*/
		if (rc != 0) {
			kfree(iobuf);
			return -EIO;
		}
		/* 残りのサイズを計算 */
		res_size = res_size - clear_io_size;
		
		/* 次のlba位置を設定 */
		clear_io_lba = clear_io_lba + 
			(clear_io_size / HVR_BLKSIZE);
	}
	kfree(iobuf);
	
	return 0;
}

/*# *********************************************************************
指定された領域の管理領域エリアを0クリアする処理を呼び出す(タイムアウト指定なし)	P1021070

返り値
 0    :	正常終了
 0以外:	クリアに失敗した

ロック
 必須条件:	無し
 確保解放:	無し
 
特記事項
 無し
***************************************************************************/
int hvr_clear_rplmng_area(
	struct hvr_vol_device *hvdev,
	int	clear_area,
	unsigned long long mng_lba)
{
/*P1021070 begin*/
	return hvr_clear_rplmng_area_timeout(hvdev, clear_area, mng_lba, 0);
}


/*# *********************************************************************
指定された領域の管理領域エリアを0クリアする処理を呼び出す

返り値
 0    :	正常終了
 0以外:	クリアに失敗した

ロック
 必須条件:	無し
 確保解放:	無し
 
特記事項
 timeout=0の場合はNVMe(OS)デフォルトのIOタイムアウト値に従う
***************************************************************************/
int hvr_clear_rplmng_area_timeout(
	struct hvr_vol_device *hvdev,
	int	clear_area,
	unsigned long long mng_lba,
	unsigned long timeout)
{
/*P1021070 end*/
	int		rc;

	unsigned long long	clear_start_lba;	/* クリア開始位置 */
	unsigned int 		clear_size; 		/* クリアする全体のサイズ */
	
	
	if (hvdev->type == HVR_VOL_TYPE_LOCAL) {
		/* 全体をクリアする */
		if (clear_area == HVR_CLEAR_ALL) {
			clear_size = HVR_RPLAREA_ALL_SIZE;
			clear_start_lba = 
				mng_lba + HVR_RPLMNG_TBL_OFFSET;
			rc = hvr_clear_rplmng_area_io(
				hvdev,
				clear_start_lba,
				clear_size,			/*P1021070*/
				timeout);			/*P1021070*/
			if (rc != 0) {
				return -EIO;
			}
			clear_area = 0;
		}
		/* 管理ブロックをクリアする */
		if (clear_area & HVR_CLEAR_MNGBLK) {
			clear_size =
				sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM;
			clear_start_lba =
				mng_lba + HVR_RPLMNG_TBL_OFFSET;
			rc = hvr_clear_rplmng_area_io(
				hvdev,
				clear_start_lba,
				clear_size,			/*P1021070*/
				timeout);			/*P1021070*/
			if (rc != 0) {
				return -EIO;
			}
		}
		/* dirtyをクリアする */
		if (clear_area & HVR_CLEAR_DIRTY) {
			clear_size = HVR_RPLMNG_DIRTY_SIZE;
			clear_start_lba = 
				mng_lba + HVR_RPLMNG_DIRTY_OFFSET;
			rc = hvr_clear_rplmng_area_io(
				hvdev,
				clear_start_lba,
				clear_size,			/*P1021070*/
				timeout);			/*P1021070*/
			if (rc != 0) {
				return -EIO;
			}
		}
		/* 予備領域(dirtyと差分の間)をクリアする */
		if (clear_area & HVR_CLEAR_PAD) {
			clear_size = HVR_RPLMNG_PAD_SIZE;
			clear_start_lba = 
				mng_lba + HVR_RPLMNG_PAD_OFFSET;
			rc = hvr_clear_rplmng_area_io(
				hvdev,
				clear_start_lba,
				clear_size,			/*P1021070*/
				timeout);			/*P1021070*/
			if (rc != 0) {
				return -EIO;
			}
		}
		/* 差分bitmapをクリアする */
		if (clear_area & HVR_CLEAR_BITMAP) {
			clear_size = HVR_RPLMNG_DIFF_SIZE;
			clear_start_lba = 
				mng_lba + HVR_RPLMNG_BITMAP_OFFSET;
			rc = hvr_clear_rplmng_area_io(
				hvdev,
				clear_start_lba,
				clear_size,			/*P1021070*/
				timeout);			/*P1021070*/
			if (rc != 0) {
				return -EIO;
			}
		}
	} else {
		/* 自ホストのEBSではない場合は、相手側でクリアする */
		rc = hvr_clear_remote_rpl_mng(
			hvdev,
			mng_lba,
			clear_area);
		if (rc != 0) {
			return -EIO;
		}
	}
	
	return 0;
}
/*P1020808 end*/

/*P1021040 begin*/
/*# ********************************************************************
dirtyレコード領域の妥当性チェック

返り値
 0:		dirtyレコード領域が妥当
 -1:		dirtyレコード領域が不当

ロック
 必須条件:	hdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本関数は自己整合性回復機能が有効(self_recv=on)の場合のみ、呼び出すこと。
1.1.70時点では有効無効が設定できないがdirtyレコード領域が常に有効である。
***********************************************************************/
int hvr_validity_check_dirty_data(
	struct hvr_vol_device *hvdev,	/* i : チェック対象のLUのhdev */
	struct hvr_dirty_record_area	*dirty_record_area, /* i : dirtyレコード領域 */
	unsigned long		rplmng_lba 	/* i : 管理領域のLBA */
)
{
	unsigned long		blk_lba;	/*! dirtyレコードのLBA格納用    */
	unsigned long		blk_length;	/*! dirtyレコードのlength格納用 */
	unsigned long           ru_sec;         /*! デバイスの終端セクタ(128KB調整) *//*P1BSLU60*/
	unsigned short		valid_record_num;/*! 有効レコード数 */
	unsigned short		rec_idx;
	int			err_line;
	struct rpl_t_validity_check_dirty_data_exit	trc_data1;


	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	blk_lba = 0;
	blk_length = 0;

	if (hvdev == NULL) {
		err_line = __LINE__;
		valid_record_num = 0;
		goto err;
	}

	/* dirtyレコード領域のアドレスがNULLの場合、
	 * dirtyレコード領域の妥当性チェックを行わずに、
	 * エラー終了する。
	 */
	if (dirty_record_area == NULL) {
		err_line = __LINE__;
		valid_record_num = 0;
		goto err;
	}

	/* dirtyレコード領域の有効レコード数が
	 * 上限を超えていたら、dirtyレコード領域は不当
	 */
	if (dirty_record_area->record_num > HVR_DIRTY_RECORD_NUM) {
		err_line = __LINE__;
		valid_record_num = dirty_record_area->record_num;
		goto err;
	}

	/* 全有効レコードに対して処理を行う。 */
	for (rec_idx = 0; rec_idx < dirty_record_area->record_num; rec_idx++) {
		HVR_DIRTYLBA_CONV_TO_BLKLBA(
			dirty_record_area->dirty_record[rec_idx].lba,
			blk_lba);
		
		HVR_DIRTYLEN_CONV_TO_BLKLEN(
			dirty_record_area->dirty_record[rec_idx].length,
			blk_length);
		
		if (hvdev->device_type != HVR_DEVICE_TYPE_PARTITION) {
			/* dirtyレコードのLBA終端がデバイスの終端(128KB境界調整)を超えている場合
			 * dirtyレコード領域は不当 (hvrdでは存在しない。)
			 */

			ru_sec = HVR_ROUND_UP(hvdev->hrdev->rdev_cfg_value.sectors,
				(HVR_DIRTY_UNIT_SIZE / HVR_BLKSIZE));
			if ((blk_lba + blk_length) > ru_sec) {
				err_line = __LINE__;
				valid_record_num = rec_idx;
				goto err;
			}

			/* dirty部位が管理領域の管理テーブルを含んでいる場合は
			* dirtyレコード領域は不当
			*/
//			if ((((blk_lba + blk_length) <=
//				rplmng_lba) ||
//				(blk_lba >= (rplmng_lba +
//				HVR_MNG_PARTSIZE_SECTOR))) == 0) {
//				err_line = __LINE__;
//				valid_record_num = rec_idx;
//				goto err;
//			}
		}
	}


	/* dirtyレコード領域の内容は妥当 */
	return (0);
err:
	/*! エラー終了 */
	trc_data1.line_num = err_line;
	trc_data1.hvdev = hvdev;
	trc_data1.record_num = valid_record_num;
	trc_data1.record_lba = blk_lba;
	trc_data1.record_length = blk_length;
    
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_VALIDITY_CHECK_DIRTY_DATA_EXIT,
		&trc_data1, sizeof(trc_data1));

	return (-1);
}

/*# ****************************************************************************
レプリケーション用擬似デバイスのsyncing中に、指定hvdevの管理領域の状態の
全面不一致フラグを更新する。

返り値
0 : 成功
RC_SYNC_EUPDATE: 失敗

ロック

ロック
 必須条件:	無し
 解放確保:	hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 割り込み禁止状態で使用すること。
 本関数内部でI/Oと通信処理およびその完了の待機を行うため、
 割り込み禁止を解除して再度禁止にする
*******************************************************************************/
int hvr_repli_syncing_update_hvdev_rplmng_state(
	struct hvr_rpl_device *hrdev,
	struct hvr_vol_device *hvdev,
	unsigned long long rplmng_lba,
	int rpl_id,						/*P1021130*/
	unsigned long timeout)					/*P1021130*/
{
	int 				rc;
	int				i;
	struct timespec64		now_tv;		/* 更新時刻 */
	unsigned long long		io_lba;		/* 更新先の管理領域のLBA */
	struct hvr_rplmng		*mng;
	struct hvr_rplmng_state		*state;

	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;


	mng   = hvdev->rplmng;
	state = &(mng->state_blk);

	/* キャッシュ上の状態ブロックを初期化 */
	memset((void *)state, 0, sizeof(struct hvr_rplmng_state));

	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];

	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		return RC_SYNC_EUPDATE;
	}

	/* stateをキャッシュ上の状態に更新 */
	state->seqno =
		dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rplmng_seqno + 1;

	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status ==
		HVR_RPL_STATE_SYNCING) {
		/* syncingの場合はstaleで書き込む */
		state->rpl_status =
			HVR_RPL_STATE_STALE;			/*P1021190*/
	} else {
		/* syncing出ない場合はキャッシュ上の状態を使用する */
		state->rpl_status =
		dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status;
	}
	for (i = 0; i< HVR_RPL_MAX_DEV; i++) {
		state->real_dev_status[i] =
			dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].real_dev_status[i];
	}
	state->all_data_unmatch_flag =
		dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].all_data_unmatch_flag;
	hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);

	state->rpl_id = rpl_id;
	spin_lock_irq(&hrdev->hrdev_lock);
	state->nocopy_create_flag =
		hrdev->rinfo.nocopy_create_flag;
	spin_unlock_irq(&hrdev->hrdev_lock);

	ktime_get_real_ts64(&now_tv);
	memcpy((void *)&(state->update_time),
		(void *)&now_tv, sizeof(struct timespec64));

	/* ディスク上の管理領域を書き換える */
	/*   A面、B面のどちらを更新するかを決定する */
	io_lba = rplmng_lba + HVR_RPLMNG_TBL_OFFSET;
	if ((state->seqno % 2) != 0) {
		io_lba += HVR_TABLE_SECTOR;
	}

	rc = hvr_ioctl_rpl_mng_io_timeout(			/*P1021130*/
		hvdev, 
		io_lba,
		(char *)mng,
		sizeof(struct hvr_rplmng),
		DMA_TO_DEVICE, 0, timeout);			/*P1021130*/
	

	if (rc != 0) {
		return RC_SYNC_EUPDATE;
	}

	return 0;
}
/*P1021040 end*/
