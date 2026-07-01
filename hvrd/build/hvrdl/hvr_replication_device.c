/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#include <linux/module.h>
#include <linux/spinlock.h>
#include <linux/blkdev.h>
#include <linux/blk-mq.h>
#include <linux/kthread.h>					/*P1021520*/
#include <linux/completion.h>					/*P1021520*/
#include <linux/slab.h>						/*P1021520*/
#include <linux/atomic.h>					/*P1021520*/

#include "libhvrdl.h"

#include "hvr_base.h"
#include "hvr_replication_device.h"
#include "hvr_timer.h"
#include "hvr_transport.h"
#include "hvr_trace_data.h"
#include "hvr_trace.h"
#include "hvr_dsm.h"
#include "hvr_ioctl.h"		/*P1010560*/
#include "hvr_control_kern.h"	/*P1021388*/
#include "hvr_macros.h"	/*P1021532*/

#define pr_rpldev_err(fmt, args...) \
	pr_err("hvrdl:rpldev-%05d: " fmt, __LINE__, ## args)



static const struct blk_mq_ops rpl_dev_mq_ops = {
	.queue_rq = hvr_rpl_dev_queue_rq,
	.complete = hvr_rpl_complete
};

static const struct block_device_operations rpl_dev_fops = {
	.open = hvr_rpl_open,
	.release = hvr_rpl_close,
	.owner = THIS_MODULE,
};

/*# ****************************************************************************
レプリケーション擬似デバイスのパラメータにデフォルト値を設定する

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
void hvr_set_param_default_rdev(struct hvr_rpl_device *hrdev)
{
	struct hvr_rdev_cfg_value *rdev_cfg_value;
	rdev_cfg_value = &hrdev->rdev_cfg_value;

/*P1020951 delete*/
	rdev_cfg_value->inconsistent_policy =			/*P1020732*/
			 HVR_INCONSISTENT_POLICY_BLOCKADE;	/*P1020732*/
}

/* HVR内の
   ボリューム、およびレプリケーション用擬似デバイスの
   hvr_xxx_device構造体アドレスを保持するレジストリ領域*/
//struct hvr_dev_registry hvr_dev_reg;

/*-----------------------------------------------------*/
/* デバイスレジストリ(登録)機能 */
/*-----------------------------------------------------*/
/*# ****************************************************************************
ボリュームおよびレプリケーション用擬似デバイスを登録する
hvr_dev_registry構造体の初期化処理

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
void hvr_init_dev_registry(void)
{
	memset(&hvr_dev_reg, 0, sizeof(hvr_dev_reg));
	spin_lock_init(&(hvr_dev_reg.reg_lock));
}

/*# ****************************************************************************
エイリアスが定義されたボリュームを共有仮想メモリ、
およびhvr_dev_registry構造体に登録する

返り値
  0:		正常終了
 -1:		エラー終了

ロック
 必須条件:	無し
 確保解放:	base_lock、reg_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
int hvr_set_vdev(struct hvr_vol_device *hvdev, enum hvr_vol_type type, int vdev_id)	/*P1010438*/
{
	unsigned long int irq;
	struct hvr_t_set_vdev_enter	trc_data1;
	struct hvr_t_set_vdev_ret	trc_data2;
	struct hvr_t_set_vdev_err	trc_data3;


	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	memset((void *)&trc_data3, 0, sizeof(trc_data3));
	
	/* トレース保存 */
	trc_data1.line_num = __LINE__;
	trc_data1.hvdev = hvdev;
	trc_data1.type = type;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_SET_VDEV_ENTER,
		&trc_data1, sizeof(trc_data1));

/*P1010438 delete*/
	
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	hvr_dev_reg.hvr_vdev_regs[vdev_id] = hvdev;
	hvdev->dev_id = vdev_id;
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);

/*P1010438 delete*/
	
	trc_data2.line_num = __LINE__;
	trc_data2.hvdev = hvdev;
	trc_data2.vdev_id = vdev_id;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_SET_VDEV_RET,
		&trc_data2, sizeof(trc_data2));

	return 0;

//	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
//	for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
//		if (hvr_dev_reg.hvr_vdev_regs[i] == NULL) {
//			hvr_dev_reg.hvr_vdev_regs[i] = hvdev;
//			hvdev->dev_id = i;
//			spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
//			return i;
//		}
//	}
//	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
//	pr_rpldev_err("Failed to set vdev in registry.\n");
//	return -1;
}

/*# ****************************************************************************
共有仮想メモリ、およびhvr_dev_registry構造体に登録されている
ボリュームを登録解除する

返り値
  0:		正常終了
 -1:		エラー終了

ロック
 必須条件:	無し
 確保解放:	base_lock、cluster_lock、reg_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
int hvr_unset_vdev(struct hvr_vol_device *hvdev)
{
//	int i;
	int rc;
	unsigned long int irq;
	struct hvr_base *base;
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_dsm_cluster_entry	*cluster_local;
	struct hvr_t_unset_vdev_enter	trc_data1;
	struct hvr_t_unset_vdev_ret	trc_data2;
	struct hvr_t_unset_vdev_err	trc_data3;


	/* トレース保存 */
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	memset((void *)&trc_data3, 0, sizeof(trc_data3));
	
	trc_data1.line_num = __LINE__;
	trc_data1.hvdev = hvdev;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_UNSET_VDEV_ENTER,
		&trc_data1, sizeof(trc_data1));
	
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
	dsm_cluster = &base->dsm_table->dsm_cluster;
	cluster_local = &dsm_cluster->cluster[HVR_DSM_MEM_LOCAL];

	spin_unlock_irqrestore(&base->base_lock, irq);
	/* cluster_lock(write) */
	rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_UNSET_VDEV_ERR,
			&trc_data3, sizeof(trc_data3));
		return -1;
	}
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(cluster_local, 
		&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/

	/* vdev_idを未使用にする。*/
	cluster_local->vdev_ids[hvdev->dev_id] = HVR_DEV_ID_IN_UNUSE;
	
	/* updateする */
	dsm_cluster->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_UNSET_VDEV_ERR,
			&trc_data3, sizeof(trc_data3));
		return -1;
	}
	
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	hvr_dev_reg.hvr_vdev_regs[hvdev->dev_id] = NULL;		/*P1010662*/
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);

	/* unlock */
	hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);

	trc_data2.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_UNSET_VDEV_RET,
		&trc_data2, sizeof(trc_data2));
	return 0;

//	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
//	for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
//		if (hvr_dev_reg.hvr_vdev_regs[i] == hvdev) {
//			hvr_dev_reg.hvr_vdev_regs[i] = NULL;
//			spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
//			return 0;
//		}
//	}
//	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
//	pr_rpldev_err("Not found unsetting vdev in registry.\n");
//	return -1;
}

/*# ****************************************************************************
構成されたレプリケーション用擬似デバイスを共有仮想メモリ、
およびhvr_dev_registry構造体に登録する

返り値
  0:		正常終了
 -1:		エラー終了

ロック
 必須条件:	無し
 確保解放:	cluster_lock、reg_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
int hvr_set_rdev(struct hvr_rpl_device *hrdev, int rdev_id)
{
//	int i;
	int rc;
/*P1021451 delete*/
	struct hvr_base *base;
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_t_set_rdev_enter	trc_data1;
	struct hvr_t_set_rdev_ret	trc_data2;
	struct hvr_t_set_rdev_err	trc_data3;


	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	memset((void *)&trc_data3, 0, sizeof(trc_data3));
	
	/* トレース保存 */
	trc_data1.line_num = __LINE__;
	trc_data1.hrdev = hrdev;
	trc_data1.rdev_id = rdev_id;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_SET_RDEV_ENTER,
		&trc_data1, sizeof(trc_data1));

	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;
	
	/* rdev_idが-1の場合はdsm_rdevを割り当て、rdev_idを決定する。 */
	if (rdev_id < 0) {
		/* cluster_lock(write) */
		rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
		if (rc != 0) {
			trc_data3.line_num = __LINE__;
			trc_data3.rc = rc;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_SET_RDEV_ERR,
				&trc_data3, sizeof(trc_data3));
			return -1;
		}
		
/*P1020801 begin*/
		/* グローバル面をローカル面にコピーする */
		memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
			&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
			sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
		/* rdev_idを決定し、ローカル面を更新する */
		dsm_rdev = hvr_dsm_rdev_alloc();
		if (dsm_rdev == NULL) {
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
			trc_data3.line_num = __LINE__;
			trc_data3.dsm_rdev = dsm_rdev;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_SET_RDEV_ERR,
				&trc_data3, sizeof(trc_data3));
			return -1;
		}
		rdev_id = dsm_rdev->rdev_id;
		
		/* updateする */
		dsm_cluster->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
			trc_data3.line_num = __LINE__;
			trc_data3.rc = rc;
			trc_data3.dsm_rdev = dsm_rdev;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_SET_RDEV_ERR,
				&trc_data3, sizeof(trc_data3));
			return -1;
		}
/*P1021451 delete*/
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
	} else {
/*P1021451 delete*/
		;
	}
	
	trc_data2.line_num = __LINE__;
	trc_data2.hrdev = hrdev;
	trc_data2.rdev_id = rdev_id;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_SET_RDEV_RET,
		&trc_data2, sizeof(trc_data2));

	return rdev_id;
	
//	for (i = 0; i < HVR_MAX_RPL_DEV; i++) {
//		if (hvr_dev_reg.hvr_rdev_regs[i] == NULL) {
//			hvr_dev_reg.hvr_rdev_regs[i] = hrdev;
//			spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
//			return i;
//		}
//	}
//	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
//	pr_rpldev_err("Failed to set rdev in registry.\n");
//	return -1;
}

/*# ****************************************************************************
共有仮想メモリ、およびhvr_dev_registry構造体に登録されている
レプリケーション用擬似デバイスを登録解除する

返り値
  0:		正常終了
 -1:		エラー終了

ロック
 必須条件:	無し
 確保解放:	base_lock、cluster_lock、reg_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
int hvr_unset_rdev(struct hvr_rpl_device *hrdev)
{
	int rc;
	unsigned long int irq;
	struct hvr_base *base;
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_t_unset_rdev_enter	trc_data1;
	struct hvr_t_unset_rdev_ret	trc_data2;
	struct hvr_t_unset_rdev_err	trc_data3;


	/* トレース保存 */
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	memset((void *)&trc_data3, 0, sizeof(trc_data3));
	
	trc_data1.line_num = __LINE__;
	trc_data1.hrdev = hrdev;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_UNSET_RDEV_ENTER,
		&trc_data1, sizeof(trc_data1));
	
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	dsm_cluster = &base->dsm_table->dsm_cluster;
	spin_unlock_irqrestore(&base->base_lock, irq);

	/* cluster_lock(write) */
	rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_UNSET_RDEV_ERR,
			&trc_data3, sizeof(trc_data3));
		return -1;
	}
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
		&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/

	/* dsm_rdevを未使用にする。*/
	hvr_dsm_rdev_free(dsm_rdev);
	
	/* updateする */
	dsm_cluster->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_UNSET_RDEV_ERR,
			&trc_data3, sizeof(trc_data3));
		return -1;
	}
	
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	hvr_dev_reg.hvr_rdev_regs[hrdev->id] = NULL;
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);

	/* unlock */
	hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);

	/* 差分ビットマップ領域を解放する */
	hvr_free_diff_bitmap_info(hrdev->rinfo.diff_bm_info);

/*P1021109 begin*/
	/* 更新用ビットマップキャッシュのアドレスがNULL以外の場合、
	 * 領域を解放する。通常sync完了時(擬似デバイスクローズ時)に解放されるが、	*P1021141*
	 * 異常終了した場合などに備えてここでも解放する。
	 */
	if (hrdev->rinfo.cmd_bitmap_buf != NULL) {
		vfree(hrdev->rinfo.cmd_bitmap_buf);
	}
/*P1021109 end*/

	trc_data2.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_UNSET_RDEV_RET,
		&trc_data2, sizeof(trc_data2));
	
	return 0;
	
//	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
//	if (hvr_dev_reg.hvr_rdev_regs[hrdev->id] == hrdev) {
//		hvr_dev_reg.hvr_rdev_regs[hrdev->id] = NULL;
//		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
//		return 0;
//	}
//	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
//	pr_rpldev_err("Failed to set rdev in registry.\n");
//	return -1;
}


/*# ****************************************************************************
エイリアスから、登録済みのhvdevを取得する

返り値
hrdev構造体アドレス、またはNULL

ロック
 必須条件:	無し
 確保解放:	reg_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
struct hvr_vol_device * hvr_get_vdev_by_alias(const char *alias)
{
	int i;
	int rc;
	unsigned long int irq;
	struct hvr_vol_device *hvdev;

	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
		hvdev = hvr_dev_reg.hvr_vdev_regs[i];
		if (hvdev == NULL) {
			continue;
		}
		rc = strncmp(hvdev->alias, alias, HVR_MAX_ALIASNAME);
		if (rc == 0) {
			spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
			return hvdev;
		}
	}
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
	return NULL;
}

/*# ****************************************************************************
IDから、登録済みのhvdevを取得する

返り値
hrdev構造体アドレス、またはNULL

ロック
 必須条件:	無し
 確保解放:	reg_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
struct hvr_vol_device * hvr_get_vdev_by_id(int dev_id)
{
	unsigned long int irq;
	struct hvr_vol_device *hvdev;


	if (dev_id < 0 || dev_id >= HVR_MAX_VOL_DEV) {		    /*P1010569*/
		return NULL;					    /*P1010569*/
	}		  					    /*P1010569*/
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	hvdev = hvr_dev_reg.hvr_vdev_regs[dev_id];
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);

	return hvdev;
}

/*# ********************************************************************
IDから、登録済みのhvdev構造体アドレスを取得する

返り値
 hrdev構造体アドレス、またはNULL

ロック
 必須条件:	無し
 確保解放:	reg_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 hrdev構造体の有無は呼び出し元で確認すること。

***********************************************************************/
struct hvr_rpl_device * hvr_get_rdev_by_id(int rdev_id)
{
	unsigned long int irq;
	struct hvr_rpl_device *hrdev;

	hrdev = NULL;

	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	hrdev = hvr_dev_reg.hvr_rdev_regs[rdev_id];
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);

	return hrdev;
}

/*# ********************************************************************
擬似デバイス名から、hrdev構造体アドレスを取得する

返り値
 hrdev構造体アドレス、またはNULL

ロック
 必須条件:	無し
 確保解放:	reg_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項

***********************************************************************/
struct hvr_rpl_device * hvr_get_rdev_by_rplname(const char *rpl_dev_name)
{
	unsigned long int irq;
	struct hvr_rpl_device *hrdev;
	int i;

	hrdev = NULL;

	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	for (i = 0; i < HVR_MAX_RPL_DEV; i++) {
		if (hvr_dev_reg.hvr_rdev_regs[i] != NULL) {
			if (strncmp(hvr_dev_reg.hvr_rdev_regs[i]->devname,
			    rpl_dev_name,
			    HVR_MAX_REPLI_DEVICENAME) == 0) {
				hrdev = hvr_dev_reg.hvr_rdev_regs[i];
				break;
			    }
		}
	}
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);

	return hrdev;
}

/*P1021520 begin */
/*# ****************************************************************************
blkdev_get_by_pathを実行するkthreadワーカー関数

kthread内でblkdev_get_by_pathを実行し、完了通知を行う。
タイムアウト発生時は自身でメモリを解放する。

返り値
 0: 正常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 参照カウンタによるクリーンアップ管理については
 hvr_blkdev_get_by_path_timeout() の特記事項を参照。
*******************************************************************************/
static int hvr_blkdev_get_worker(void *data)	/* i : struct hvr_blkdev_get_context構造体へのポインタ */
{
	struct hvr_blkdev_get_context *bget_ctx;	/* blkdev取得用コンテキスト */
/*P1021565 delete */

	bget_ctx = data;					/*P1021550*/
/*P1021565 delete */
	
	/* blkdev_get_by_pathを実行 */
	bget_ctx->bdev = blkdev_get_by_path(bget_ctx->path, bget_ctx->mode, bget_ctx->holder);
	
	if (IS_ERR(bget_ctx->bdev)) {
		bget_ctx->rc = PTR_ERR(bget_ctx->bdev);
	} else {
		bget_ctx->rc = 0;
	}

/*P1021565 delete */

/*P1021565 begin */
	/* 完了通知 */
	/* 必ずcomplete()してから参照カウントのデクリメントが必要。
	 * 詳細はhvr_blkdev_get_by_path_timeout()の特記事項を参照。
	 */
	complete(&bget_ctx->done);

	/* 参照カウンタをデクリメント。
	 * もし参照カウントが0の場合はクリーンアップをワーカー側で実行。
	 */
	if (atomic_dec_and_test(&bget_ctx->refcount) != 0) {
		/* 自分が最後: クリーンアップ実行 */
		/* ワーカーが最後になるのはタイムアウト発生時または
		 * 正常完了でメインが先に終了した場合。
		 * blkdev_usedフラグで判定:
		 *   0(タイムアウト): 誰も使わないのでblkdev_put実行
		 *   1(正常/エラー完了): メインが使用中、blkdev_putスキップ
		 */
		if (atomic_read(&bget_ctx->blkdev_used) == 0) {	/*P1021581*/
			/* タイムアウト時: 成功していればblkdev_put */
			if (IS_ERR(bget_ctx->bdev) == 0) {
				blkdev_put(bget_ctx->bdev, bget_ctx->mode);
			}
		}
		kfree(bget_ctx);
	}
/*P1021565 end */

	return 0;
}

/*# ****************************************************************************
タイムアウト付きblkdev_get_by_path

EBS無応答障害時にblkdev_get_by_pathがmutex_lock待ちで
ハングする問題に対処するため、kthreadで非同期実行しタイムアウトを実装する。

返り値
 block_deviceポインタ;				正常終了
 PTR_ERR(-ETIMEDOUT、タイムアウト発生);		エラー終了
 PTR_ERR(-ENOMEM、メモリ不足);			エラー終了
 PTR_ERR(その他、blkdev_get_by_pathのエラー);	エラー終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 タイムアウト発生時、バックグラウンドスレッドはハングしたまま残る。
 これはLinuxカーネルのmutex_lockの仕様上、強制中断が不可能なため。
 将来的にEBSが復旧すれば、スレッドは自然に終了する。
 
 【参照カウンタによるクリーンアップ管理】
 初期値: 2 (メイン=1、ワーカー=1)
 各スレッド終了時にatomic_dec_and_test()を実行。
 参照カウンタ(refcount)が0になったスレッドがクリーンアップを実行。
 ※ メイン: hvr_blkdev_get_by_path_timeout
    ワーカー: hvr_blkdev_get_worker
 
 [タイムアウト時]
   最後のスレッド: 通常はワーカー、稀にメイン
   クリーンアップ: bdev が有効なら blkdev_put()、その後kfree(bget_ctx)
 
 [正常/エラー完了時]
   最後のスレッド: メインまたはワーカー（どちらもあり得る）
   ※ワーカーが最後の場合、main_completedフラグ=1のためblkdev_put()をスキップ
   クリーンアップ: kfree(bget_ctx)のみ(bdevは呼び出し元が管理)
 
 【処理順序の重要性】
 ワーカーはcomplete()を先に実行してからatomic_dec_and_test()を実行。
 逆の順序（デクリメント→complete()）だと、タイムアウト時に
 メインが参照カウントをデクリメントして0になった場合、メインがbget_ctxを解放し、
 その後ワーカーがcomplete(&bget_ctx->done)を実行してuse-after-freeが発生する。
*******************************************************************************/
static struct block_device *hvr_blkdev_get_by_path_timeout(
				const char *path,		/* i : デバイスパス (例: "/dev/nvme1n1") */
				fmode_t mode,			/* i : オープンモード (例: FMODE_READ) */
				void *holder,			/* i : ホルダー (通常NULL) */
				unsigned int timeout_ms)	/* i : タイムアウト時間(ms)、0の場合は10ms */
{
	struct hvr_blkdev_get_context *bget_ctx;	/* blkdev取得用コンテキスト */
	struct block_device *bdev;			/* 取得したblock_device */
	unsigned long timeout_jiffies;			/* タイムアウト値(jiffies) */
	unsigned long ret;				/* wait_for_completion_timeoutの戻り値 */
/*P1021565 delete */
	struct hvr_t_blkdev_get_timeout_err	trc_data1;	/* トレースログデータ */
	
	/* デフォルトタイムアウト: 10ミリ秒 */
	if (timeout_ms == 0) {
		timeout_ms = HVR_BLKDEV_GET_TIMEOUT_MS;
	}
	
	/* トレースデータの共通項目を初期化 */
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	strncpy(trc_data1.path, path, PATH_MAX - 1);
	trc_data1.path[PATH_MAX - 1] = '\0';
	trc_data1.timeout_ms = timeout_ms;
	
	/* コンテキスト構造体を確保 */
	bget_ctx = kzalloc(sizeof(*bget_ctx), GFP_KERNEL);
	if (!bget_ctx) {
		/* トレース保存 (メモリ不足エラー) */
		trc_data1.line_num = __LINE__;
		trc_data1.rc = -ENOMEM;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_BLKDEV_GET_TIMEOUT_ERR,
		    &trc_data1, sizeof(trc_data1));
		return ERR_PTR(-ENOMEM);
	}
	
	/* コンテキストを初期化 */
	bget_ctx->path = path;
	bget_ctx->mode = mode;
	bget_ctx->holder = holder;
	bget_ctx->bdev = NULL;
	bget_ctx->rc = 0;
/*P1021565 delete */
	atomic_set(&bget_ctx->refcount, 2);	/* メインとワーカーで1つずつ *//*P1021565*/
	atomic_set(&bget_ctx->blkdev_used, 0);	/* 初期値: 未使用 *//*P1021565*//*P1021581*/
	init_completion(&bget_ctx->done);
	
	/* kthreadを起動 */
	bget_ctx->thread = kthread_run(hvr_blkdev_get_worker, bget_ctx,
	    HVR_BLKDEV_GET_THREAD_NAME);
	if (IS_ERR(bget_ctx->thread)) {
		bdev = ERR_CAST(bget_ctx->thread);
		
		/* トレース保存 (kthread起動エラー) */
		trc_data1.line_num = __LINE__;
		trc_data1.rc = PTR_ERR(bdev);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_BLKDEV_GET_TIMEOUT_ERR,
		    &trc_data1, sizeof(trc_data1));
		
		kfree(bget_ctx);
		return bdev;
	}
	
	/* タイムアウト付きで完了を待機 */
	timeout_jiffies = msecs_to_jiffies(timeout_ms);
	ret = wait_for_completion_timeout(&bget_ctx->done, timeout_jiffies);
	
	if (ret == 0) {
		/* タイムアウト発生 */
		/* 
		 * 注意: kthread_stop()は呼ばない
		 * スレッドがmutex_lock待ちでハングしている場合、
		 * kthread_stop()も永久にブロックする。
		 * スレッドはハングしたまま残るが、これは
		 * Linuxカーネルの仕様上避けられない。
		 */
/*P1021565 delete */
		
		/* トレース保存 (タイムアウト) */
		trc_data1.line_num = __LINE__;
		trc_data1.rc = -ETIMEDOUT;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_BLKDEV_GET_TIMEOUT_ERR,
		    &trc_data1, sizeof(trc_data1));
		
		bdev = ERR_PTR(-ETIMEDOUT);

/*P1021565 begin */
		/* 参照カウンタをデクリメント。
		 * もし参照カウントが0の場合はクリーンアップをメイン側で実行。
		 */
		if (atomic_dec_and_test(&bget_ctx->refcount) != 0) {
			/* 自分が最後: クリーンアップ実行 */
			/* 
			 * タイムアウト時にメインが最後になるのは稀だが、
			 * ワーカーがcomplete()直後にタイムアウトした場合に発生する。
			 * ワーカーが成功していた場合はblkdev_putが必要。
			 */
			if (IS_ERR(bget_ctx->bdev) == 0) {
				/* タイムアウト後に成功していた場合、
				 * 誰も使わないのでputする
				 */
				blkdev_put(bget_ctx->bdev, bget_ctx->mode);
			}
			kfree(bget_ctx);
		}
/*P1021565 end */

	} else {
		/* 正常完了またはエラー完了 */
		if (bget_ctx->rc) {
			/* エラー終了 */
			bdev = ERR_PTR(bget_ctx->rc);
			
			/* トレース保存 (エラー) */
			trc_data1.line_num = __LINE__;
			trc_data1.rc = bget_ctx->rc;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_BLKDEV_GET_TIMEOUT_ERR,
			    &trc_data1, sizeof(trc_data1));
		} else {
			/* blkdev使用フラグを設定。
			 * このフラグにより、参照カウントのデクリメントが
			 * メイン→ワーカーの順で実行されても、
			 * ワーカー側でblkdev_put()を行わないようにする。
			 */
			atomic_set(&bget_ctx->blkdev_used, 1);	/*P1021581*/
			
			/* 正常終了 */
			bdev = bget_ctx->bdev;
		}

/*P1021565 begin */

/*P1021581 delete */

		/* 参照カウンタをデクリメント。
		 * もし参照カウントが0の場合はクリーンアップをメイン側で実行。
		 */
		if (atomic_dec_and_test(&bget_ctx->refcount) != 0) {
			/* 自分が最後: クリーンアップ実行 */
			/* 正常完了時にメインが最後になった場合のみここに到達 */
			/* bget_ctxを解放（bdevは呼び出し元に返すので解放しない） */
			kfree(bget_ctx);
		}
/*P1021565 end */

	}
	
	return bdev;
}
/*P1021520 end */

/*# ****************************************************************************
指定ボリューム(/dev/nvme0n1等)にエイリアスをつけてHVRD内に登録する

返り値
hrdev構造体アドレス;				正常終了
PTR_ERR(-ENOMEM、メモリ不足);			エラー終了
PTR_ERR(-ENODEV、パーティション特定不可);	エラー終了
PTR_ERR(-ENODEV、先頭パーティションを指定した);	エラー終了	P1010479
PTR_ERR(-ENODEV、hvdev登録失敗);		エラー終了

ロック
 必須条件:	cluster_lock(write)				P1010438
 確保解放:	base_lock、cluster_lock、reg_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
struct hvr_vol_device *hvr_register_vol_device(
				enum hvr_vol_type type,
				const char *dev_path,
				const char *model,
				const char *serial,
				const int  partition,		/*P1010119*/
				const char *alias,
				int vdev_id,			/*P1010438*/
				struct hvr_blkdev_timeout_ctrl *timeout_ctrl)	/* i/o: タイムアウト適応制御 *//*P1021520*/
{
	struct hvr_vol_device *hvdev;
	int rc;
	unsigned long int irq;					/*P1021245*/
	unsigned int timeout_ms;	/* 使用するタイムアウト値 *//*P1021520*/
/*P1010479 begin*/
	struct block_device *bdev_part;		/* 最もボリュームの先頭に
						 * 近い位置にあるパーティションの
						 * block_device構造体アドレス
						 */
/*P1010479 end*/
	struct hvr_base *base;			/* P1010438 */
	struct hvr_dsm_cluster	*dsm_cluster;	/* P1010438 */
	struct device	*ctldev;				/*P1021245*/
	struct pci_dev	*pdev;					/*P1021245*/

	struct hvr_t_reg_vol_device_enter	trc_data1;
	struct hvr_t_reg_vol_device_ret		trc_data2;
	struct hvr_t_reg_vol_device_err		trc_data3;


	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	memset((void *)&trc_data3, 0, sizeof(trc_data3));
	
	/* トレース保存 */
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_REG_VOL_DEVICE_ENTER,
		&trc_data1, sizeof(trc_data1));

/*P1010438 begin*/
	/* 指定されたエイリアス名のhvdev構造体がすでにある場合は
	 * そのポインタを返却する */
	hvdev = hvr_get_vdev_by_alias(alias);
	
	if (hvdev != NULL) {
		return hvdev;
	}
/*P1010438 end*/

	hvdev = kzalloc(sizeof(struct hvr_vol_device), GFP_KERNEL);
	if (hvdev == NULL) {
		pr_rpldev_err("Failed to alloc memory of volume device.\n");
		trc_data3.line_num = __LINE__;
		trc_data3.size = sizeof(struct hvr_vol_device);
		hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_REG_VOL_DEVICE_ERR,
				&trc_data3, sizeof(trc_data3));
		return ERR_PTR(-ENOMEM);
	}

	if (type == HVR_VOL_TYPE_LOCAL) {
		/* タイムアウト値の決定 */
		timeout_ms = timeout_ctrl->current_timeout_ms;	/*P1021520*/
		
		/* EBS無応答障害対策: タイムアウト付きでblkdev_get_by_pathを実行
		 * blkdev_get_by_pathがmutex_lock待ちでハングした場合でも、
		 * 指定時間後にエラーを返却する。
		 * 
		 * 状況に合わせてタイムアウト値を変える:
		 * - 初期値: 500ms
		 *   理由: 他のタスクから無応答障害ではない正常なblkdev_get_by_pathが
		 *         実行中でmutex_lock待ちによる遅延が発生した場合の誤検知を防ぐため
		 * - 20回タイムアウト後: 10ms
		 *   理由: タイムアウトが累積して20回に達した場合は真の無応答障害と判断できるため
		 * 
		 * 測定結果: 62us～190us (平均約83us) で完了確認済み (t3.small環境)
		 * HVR_VOL_TYPE_LOCAL最大vdev数512の場合（全てタイムアウトする最悪ケース）:
		 *   - 最初の20個: 20 × 500ms = 10秒
		 *   - 残りの492個: 492 × 10ms = 4.92秒
		 *   - 合計: 約15秒
		 */
		hvdev->bdev = hvr_blkdev_get_by_path_timeout(dev_path,	/*P1021520*/
		    FMODE_READ, NULL, timeout_ms);			/*P1021520*/

/*P1021520 begin */
		/* タイムアウト結果に応じてカウンターを更新 */
		if (IS_ERR(hvdev->bdev) && PTR_ERR(hvdev->bdev) == -ETIMEDOUT) {
			/* タイムアウト発生: カウンターを増やす */
			timeout_ctrl->timeout_count++;
			
			/* 20回タイムアウトで短いタイムアウトに切り替え
			 * 一回短いタイムアウトに切り替え後は、
			 * 再度切り替え処理に入らないようにする
			 */
			if (timeout_ctrl->timeout_count >=
			    HVR_BLKDEV_GET_MAX_TIMEOUT_COUNT &&
			    timeout_ctrl->current_timeout_ms != HVR_BLKDEV_GET_TIMEOUT_MS) {
				
				timeout_ctrl->current_timeout_ms = HVR_BLKDEV_GET_TIMEOUT_MS;
				
				pr_rpldev_err("Switching to short timeout (%dms) after %d timeouts\n",
				    HVR_BLKDEV_GET_TIMEOUT_MS,
				    timeout_ctrl->timeout_count);
			}
		}
/*P1021520*/

		if (IS_ERR(hvdev->bdev)) {
			pr_rpldev_err("Failed to get block device %s. rc=%px\n", 
				dev_path, hvdev->bdev);
			rc = PTR_ERR(hvdev->bdev);
			trc_data3.line_num = __LINE__;
			trc_data3.hvdev = hvdev;
			trc_data3.rc = rc;
			hvr_global_trc(HVR_TRC_MAIN,
					HVR_T_REG_VOL_DEVICE_ERR,
					&trc_data3, sizeof(trc_data3));
			kfree(hvdev);
			return ERR_PTR(rc);
		}
		
/*P1010126 begin*/
		/* 引数partitionが正の値であればhvr_vol_device構造体で
		 * 管理するパーティション情報を格納する。
		 */
		if (partition > 0) {
			rc = hvr_search_start_sector_parttion_from_bdev(
					hvdev->bdev, 
					partition,
					&(hvdev->part_sec_start),
					&(hvdev->part_sec_size));
			if (rc != 0) {
				pr_rpldev_err("Specified partition does not exist.\n");
				trc_data3.line_num = __LINE__;
				trc_data3.hvdev = hvdev;
				trc_data3.rc = rc;
				hvr_global_trc(HVR_TRC_MAIN,
					HVR_T_REG_VOL_DEVICE_ERR,
					&trc_data3, sizeof(trc_data3));
				kfree(hvdev);
				blkdev_put(hvdev->bdev, FMODE_READ);
				return ERR_PTR(-ENODEV);
			}
/*P1010479 begin*/
			/* 先頭パーティション番号が指定された場合、
			 * エイリアスの登録は失敗させる
			 */
			bdev_part = hvr_search_lowest_sector_parttion_from_bdev(
					hvdev->bdev);
			
			if (bdev_part == NULL) {
				/* パーティションが存在しない */
				trc_data3.line_num = __LINE__;
				trc_data3.hvdev = hvdev;
				trc_data3.rc = 0;
				hvr_global_trc(HVR_TRC_MAIN,
					HVR_T_REG_VOL_DEVICE_ERR,
					&trc_data3, sizeof(trc_data3));
				kfree(hvdev);
				blkdev_put(hvdev->bdev, FMODE_READ);
				return ERR_PTR(-ENODEV);
			}
			
			/* 先頭パーティション番号を指定した場合、エラー */
			if (bdev_part->bd_partno == partition) {
				trc_data3.line_num = __LINE__;
				trc_data3.hvdev = hvdev;
				trc_data3.rc = 0;
				trc_data3.partition = partition;
				hvr_global_trc(HVR_TRC_MAIN,
					HVR_T_REG_VOL_DEVICE_ERR,
					&trc_data3, sizeof(trc_data3));
				kfree(hvdev);
				blkdev_put(hvdev->bdev, FMODE_READ);
				return ERR_PTR(-ENODEV);
			}
/*P1010479 end*/
		} else {
		/* 正の値以外の場合は、誤参照を防ぐため、-1を設定する */
			hvdev->part_sec_start = HVR_PART_INVALID_START;
			hvdev->part_sec_size  = HVR_PART_INVALID_SIZE;
		}
/*P1010126 end*/
		
		hvdev->rq = bdev_get_queue(hvdev->bdev);
		if (!hvdev->rq) {
			pr_rpldev_err("Failed to retrieve request queue.\n");
			trc_data3.line_num = __LINE__;
			trc_data3.hvdev = hvdev;
			trc_data3.rc = -ENODEV;
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_REG_VOL_DEVICE_ERR,
				&trc_data3, sizeof(trc_data3));
			kfree(hvdev);
			blkdev_put(hvdev->bdev, FMODE_READ);
			return ERR_PTR(-ENODEV);
		}
/*P1010438 begin*/ 
		base = hvr_get_hvr_base();
		dsm_cluster = &base->dsm_table->dsm_cluster;
		
		dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].vdev_dsm[vdev_id].part_sec_start =
					hvdev->part_sec_start;
		dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].vdev_dsm[vdev_id].part_sec_size =
					hvdev->part_sec_size;
		/* 接続しているホスト名(自ホストのホスト名)を設定 */
		strncpy(dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].vdev_dsm[vdev_id].host_name,
				base->self_host.hostname,
				HVR_MAX_HOSTNAME);
		dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].vdev_dsm[vdev_id].rplmng_lba = 
				hvr_get_rplmng_start_sector_from_bdev(hvdev->bdev);
		dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].vdev_dsm[vdev_id].vdev_real_sectors = 
				bdev_nr_sectors(hvdev->bdev);
/*P1010438 end*/ 
	}

/*P1021245 begin*/
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	hvdev->ndev_id = hvr_get_ndevid_by_serial(serial);
	if (hvdev->ndev_id == -1) {
		/*setaliasされていないシリアル番号*/
		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);

		trc_data3.line_num = __LINE__;
		trc_data3.hvdev = hvdev;
		trc_data3.rc = -ENODEV;
		strncpy(trc_data3.serial, serial, HVR_MAX_VOLUME_ID + 1);
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_REG_VOL_DEVICE_ERR,
			&trc_data3, sizeof(trc_data3));
		if (type == HVR_VOL_TYPE_LOCAL) {
			blkdev_put(hvdev->bdev, FMODE_READ);
		}
		kfree(hvdev);
		return ERR_PTR(-ENODEV);
	}
	hvdev->hndev = hvr_dev_reg.hvr_ndev_regs[hvdev->ndev_id];

	/* ローカルのhndevにNVMe Controller Reset用sysfsのパスが未設定であれば設定 */
	if (type == HVR_VOL_TYPE_LOCAL &&
	    hvdev->hndev->sysfspath[0] == '\0') {
		ctldev = hvr_nvme_bdev_to_ctrl_dev(hvdev->bdev);
		pdev = hvr_nvme_ctrl_dev_to_pci_dev(ctldev);
		rc = hvr_get_nvme_controller_reset_sysfs_path(
			pdev, ctldev, hvdev->hndev->sysfspath, PATH_MAX);
		if (rc != 0) {
			spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);

			trc_data3.line_num = __LINE__;
			trc_data3.hvdev = hvdev;
			trc_data3.rc = rc;
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_REG_VOL_DEVICE_ERR,
				&trc_data3, sizeof(trc_data3));
			blkdev_put(hvdev->bdev, FMODE_READ);
			kfree(hvdev);
			return ERR_PTR(-ENODEV);
		}
	}
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
/*P1021245 end*/

	spin_lock_init(&hvdev->hvdev_lock);
	strncpy(hvdev->alias, alias, HVR_MAX_ALIASNAME);
	//FIXME: Did not set eyecatch.
	hvdev->alias[HVR_MAX_ALIASNAME] = '\0';			/*P1010114*/
	hvdev->type = type;
	hvdev->perf_info = NULL;				/*P1010118*/
	// hvdev->host = self;

	strncpy(hvdev->model_name, model, HVR_MAX_MODELNANE);
	strncpy(hvdev->serial_number, serial, HVR_MAX_VOLUME_ID + 1);	/*P1010522*/
/*P1010126 begin*/
	/* partitionの値は以下を示す
	 * 正の値の場合はaliasはパーティションに対して定義
	 * 0以下の場合はaliasはボリューム全体に対して定義
	 */
	hvdev->partition = partition;
	if (partition > 0) {
		hvdev->device_type = HVR_DEVICE_TYPE_PARTITION;
	} else {
		hvdev->device_type = HVR_DEVICE_TYPE_VOLUME;
	}
/*P1010126 end*/
	
	rc = hvr_set_vdev(hvdev, type, vdev_id);		/*P1010438*/
	if (rc < 0) {
		pr_rpldev_err("Failed to set vdev.\n");
		trc_data3.line_num = __LINE__;
		trc_data3.hvdev = hvdev;
		trc_data3.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_REG_VOL_DEVICE_ERR,
			&trc_data3, sizeof(trc_data3));
		kfree(hvdev);
		if (type == HVR_VOL_TYPE_LOCAL) {
			blkdev_put(hvdev->bdev, FMODE_READ);
		}
		return ERR_PTR(-ENODEV);
	}

	trc_data2.line_num = __LINE__;
	trc_data2.hvdev = hvdev;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_REG_VOL_DEVICE_RET,
		&trc_data2, sizeof(trc_data2));
	
	return hvdev;
}

/*# ****************************************************************************
登録されているhvdevを登録解除する

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
void hvr_unregister_vol_device(struct hvr_vol_device *hvdev)
{
	blkdev_put(hvdev->bdev, FMODE_READ);
	kfree(hvdev);
}

/*# ****************************************************************************
HVRのmajor番号を登録する

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	base_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
int hvr_register_rpl_dev_major(void)
{
	int rc; 
	struct hvr_base *base;
	unsigned long irq;

	rc = register_blkdev(0, HVR_NAME);
	if (rc < 0) {
		return rc;
	}

	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
	base->majorno = rc;
	spin_unlock_irqrestore(&base->base_lock, irq);

	return 0;
}

/*# ****************************************************************************
HVRのmajor番号を登録解除する

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	base_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
void hvr_unregister_rpl_dev_major(void)
{
	int major;
	struct hvr_base *base;
	unsigned long irq;

	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
	major = base->majorno;
	spin_unlock_irqrestore(&base->base_lock, irq);

	unregister_blkdev(major, HVR_NAME);
	return;
}


/*# ****************************************************************************
管理領域を読み込み、擬似デバイス名を取得する

返り値
  0:		正常終了
 -1:		異常終了(メモリ不足、管理領域読み込み失敗)

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
int hvr_read_rplmng_rpl_dev_name_sync(struct hvr_vol_device *hvdev,
					char *name, size_t size)
{
	int			rc;		/* 返り値 */
	char			*iobuf;		/* 管理領域IO用バッファ */
	unsigned int		iobuf_size;	/* 管理領域IO用バッファのサイズ */
	struct hvr_rplmng	*rplmng_ptr;	/* レプリケーション管理領域のアドレス */
	unsigned long long	io_lba;

	struct hvr_base		*base;		/* base構造体 */
	struct hvr_dsm_cluster	*dsm_cluster;

	base = hvr_get_hvr_base();

	iobuf_size = (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM)
		 * HVR_RPL_MAX_DEV;
	iobuf = (char *)kmalloc(iobuf_size, GFP_KERNEL);
	if (iobuf == NULL) {
		pr_rpldev_err("Failed to iobuf alloc.\n");
		return -1;
	}
	memset(iobuf, 0, iobuf_size);

	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		kfree(iobuf);		/*P1010644*/
		return -EFAULT;
	}
	io_lba = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[hvdev->dev_id].rplmng_lba;
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

	rc = hvr_ioctl_rpl_mng_io(hvdev, io_lba + HVR_RPLMNG_TBL_OFFSET,
			iobuf,
			sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM,
			DMA_FROM_DEVICE, 0);
	if (rc != 0) {
		pr_rpldev_err("Failed to hvr_ioctl_rpl_mng_io.\n");
		kfree(iobuf);
		return -1;
	}
	rplmng_ptr = hvdev->rplmng;
	
	if (rplmng_ptr == NULL) {
		pr_rpldev_err("rplmng_ptr NULL.\n");
		kfree(iobuf);
		return -1;
	}
	
	/* TBD: 管理領域の内容が正しいかのチェック用のルーチンいるかも */
	
	strncpy(name, rplmng_ptr->config_blk.rpl_name, size);
	kfree(iobuf);
		
	return 0;
}

/*# ********************************************************************
hvr_rplinfo構造体を初期化する

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
void hvr_init_rinfo(struct hvr_rpl_device *hrdev)
{
	struct hvr_rinfo *rinfo;
	
	rinfo = &hrdev->rinfo;
//	rinfo->activity = HVR_RPL_ACT_OFFLINE;
//	int i;
	
//	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
//		rinfo->real_dev_status[i] = HVR_RPL_VOLSTATE_NONE;
//	}
	

	INIT_LIST_HEAD(&rinfo->rcmnd_self_update_mrmng_list);
	INIT_LIST_HEAD(&rinfo->rcmnd_wait_update_mrmng_list);
	INIT_LIST_HEAD(&rinfo->rcmnd_in_progress);

	INIT_LIST_HEAD(&rinfo->free_dirty_head);
	INIT_LIST_HEAD(&rinfo->static_dirty_head);
	INIT_LIST_HEAD(&rinfo->dirty_lba_head);
	INIT_LIST_HEAD(&rinfo->dirty_lru_head);
	INIT_LIST_HEAD(&rinfo->async_copy_ctx.user_io_write_lba_list);		/*P1021386*/

	hvr_init_async_copy_ctx(&rinfo->async_copy_ctx);			/*P1021388*/

	//INIT_LIST_HEAD(&rinfo->inprogress_wr_head);
	//INIT_LIST_HEAD(&rinfo->mrmng_req_head);
	//INIT_LIST_HEAD(&rinfo->mrmng_update_wait_head);
}


/*# ********************************************************************
レプリケーション用擬似デバイスのメモリを確保し、デバイスファイルを作成する

返り値
 hvdev構造体アドレス:	正常終了
 NULL:			異常終了

ロック
 必須条件:	無し
 確保解放:	base_lock、cluster_lock、rpl_dev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
struct hvr_rpl_device *hvr_alloc_rpl_device(
				const char *rpl_dev_name,
				struct hvr_vol_device *hvdev1,
				struct hvr_vol_device *hvdev2,
				int rdev_id,
				int is_reconnect)		/*P1021203*/
{
	struct hvr_rpl_device *hrdev;
	int rc;
	struct hvr_base *base;
	int major;
	unsigned long irq;
	unsigned long long rpl_capacity;			    /*P1010579*/
	int			i;
	int 			j;
	struct hvr_host		*host;
	struct hvr_vol_device	*hvdev_local;			    /*P0000007*/
	struct hvr_vol_device	*hvdev_remote;			/*P1010560*/
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_cfg_rdev_dsm	*dsm_cluster_cfg_rdev_dsm;
/*P1010560 begin*/
	struct hvr_repli_get_vdev_info_arg	arg;
	struct hvr_connection			*conn;
	struct hvr_tcp_sendmsg_mng 		*ope_mng;
	unsigned int				ope_type;
	int					retcode;
	int					line_num;
/*P1010560 end*/
	int			seqno0;				/*P1010689*/
	int			seqno1;				/*P1010689*/

	struct hvr_t_create_rpl_device_enter	trc_data1;
	struct hvr_t_create_rpl_device_ret	trc_data2;
	struct hvr_t_create_rpl_device_err	trc_data3;


	seqno0 = 0;						/*P1010689*/
	seqno1 = 0;						/*P1010689*/
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	memset((void *)&trc_data3, 0, sizeof(trc_data3));
	
	/* トレース保存 */
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_CREATE_RPL_DEVICE_ENTER,
		&trc_data1, sizeof(trc_data1));

	hrdev = hvr_get_rdev_by_rplname(rpl_dev_name);		/*P1010438*/
	
	if (hrdev == NULL) {					/*P1010438*/
		hrdev = kzalloc(sizeof(struct hvr_rpl_device), GFP_KERNEL);
		if (hrdev == NULL) {
			pr_rpldev_err("hvrd: Failed to allocate memory for replication device.\n");
			trc_data3.line_num = __LINE__;
			trc_data3.size = sizeof(struct hvr_rpl_device);
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_CREATE_RPL_DEVICE_ERR,
				&trc_data3, sizeof(trc_data3));
			return NULL;
		}
		spin_lock_init(&hrdev->hrdev_lock);
	
		/* hrdev.rinfoを初期化する */
		hvr_init_rinfo(hrdev);

		hrdev->id = hvr_set_rdev(hrdev, rdev_id);
		hrdev->cgpid = -1;				/*P1020447*/
	}							/*P1010438*/

	hrdev->perf_info = NULL;				    /*P1010118*/
	hrdev->hvdevs[0] = hvdev1;				    /*P1010676*/
	hrdev->hvdevs[1] = hvdev2;				    /*P1010676*/


	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);

	/* cluster_lock(read, write)とrpl_dev_lock(write) */
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	dsm_cluster = &base->dsm_table->dsm_cluster;
	dsm_cluster_cfg_rdev_dsm = &dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].cfg_rdev_dsm[hrdev->id];
	spin_unlock_irqrestore(&base->base_lock, irq);

	rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		trc_data3.hrdev = hrdev;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CREATE_RPL_DEVICE_ERR,
			&trc_data3, sizeof(trc_data3));
		kfree(hrdev);
		return NULL;
	}
	
/*P1021411 begin*/
	/* Ready(S)の場合、自ホストだけで処理を継続する */
	/*! 擬似デバイス作成時にDSMも切り離し状態にしておく */
	if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat == HVR_CLST_STAT_READY_S) {
		rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, 0);
	} else {
		rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	}
/*P1021411 end*/
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		trc_data3.hrdev = hrdev;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CREATE_RPL_DEVICE_ERR,
			&trc_data3, sizeof(trc_data3));
		kfree(hrdev);
		return NULL;
	}

/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
		&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_cluster_entry));
	
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/

	/* hvr_cfg_rdev_dsmに構成済みの擬似デバイスの情報を設定する */
	spin_lock_irqsave(&base->base_lock, irq);
	dsm_cluster_cfg_rdev_dsm->rdev_id = hrdev->id;
	strncpy(dsm_cluster_cfg_rdev_dsm->rpl_name,
		rpl_dev_name,
		HVR_MAX_REPLI_DEVICENAME);
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (strncmp(dsm_cluster_cfg_rdev_dsm->cfg_rdev_dsm_each_host[i].host_name, 
			    base->self_host.hostname,
			    HVR_MAX_HOSTNAME) == 0) {
			dsm_cluster_cfg_rdev_dsm->cfg_rdev_dsm_each_host[i].rdev_cfg =
				HVR_RPL_CONFIG;
			break;
		}
	}
	if (i >= HVR_MAX_HOSTS) {
		for (i = 0; i < HVR_MAX_HOSTS; i++) {
			if (dsm_cluster_cfg_rdev_dsm->cfg_rdev_dsm_each_host[i].host_name[0] == '\0') {
				strncpy(dsm_cluster_cfg_rdev_dsm->cfg_rdev_dsm_each_host[i].host_name, 
					    base->self_host.hostname,
					    HVR_MAX_HOSTNAME);
				dsm_cluster_cfg_rdev_dsm->cfg_rdev_dsm_each_host[i].rdev_cfg =
					HVR_RPL_CONFIG;
				break;
			}
		}
	}

	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
		if (hrdev->hvdevs[i] == NULL) {
			continue;
		}

		hrdev->hvdevs[i]->rpl_id = i;
		hrdev->hvdevs[i]->hrdev = hrdev;
		
		if (hrdev->hvdevs[i]->type == HVR_VOL_TYPE_LOCAL) {
			hrdev->hvdevs[i]->host[i] = &base->self_host;
			strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[i].host_name,
				base->self_host.hostname,
				HVR_MAX_HOSTNAME);
		}
		if (hrdev->hvdevs[i]->type == HVR_VOL_TYPE_REMOTE) {
			for (j = 0; j < HVR_MAX_CONNECTION; j++) {
				if (base->cluster.host[j] != NULL) {
					host = base->cluster.host[j];
					if (strncmp(host->hostname, 
						    base->self_host.hostname,
					 	    HVR_MAX_HOSTNAME) != 0) {
						break;
					}
				}
			}
			hrdev->hvdevs[i]->host[i] = host;
			strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[i].host_name,
				host->hostname,
				HVR_MAX_HOSTNAME);
		}

		/* 擬似デバイスの属しているhndev構造体にレプリの情報を追加する */	/*P1021245*/
		hvr_set_hrdev_to_hndev(hrdev, hrdev->hvdevs[i]->hndev);	/*P1021245*/

		strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[i].vol_id,
			hrdev->hvdevs[i]->serial_number,
			HVR_MAX_VOLUME_ID + 1);		/*P1010522*/
		strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[i].alias,
			hrdev->hvdevs[i]->alias,
			HVR_MAX_ALIASNAME + 1);
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_host_vol_alias[i].partition =
			hrdev->hvdevs[i]->partition;

		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[i] =
			hrdev->hvdevs[i]->rplmng->state_blk.real_dev_status[i];
	}
	
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (base->cluster.host[i] != NULL) {
			if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].			/*P1010492*/
				rdev_each_host[i].hostname[0] == '\0') {	/*P1010492*/
				strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rdev_each_host[i].hostname,
					base->cluster.host[i]->hostname,
					HVR_MAX_HOSTNAME + 1);
			}							/*P1010492*/
		}
	}

	strncpy(dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].devname,
		rpl_dev_name,
		HVR_MAX_REPLI_DEVICENAME);
	
/*P1020951 begin*/
	/* パラメータのデフォルト値を共有メモリに格納する */
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_timeout    = HVR_PARAM_DEF_RPL_TIMEOUT;
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].vol_rd_rcount  = HVR_PARAM_DEF_VOL_RD_RCOUNT;
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].vol_rd_timeout = HVR_PARAM_DEF_VOL_RD_TIMEOUT;
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].vol_wr_rcount  = HVR_PARAM_DEF_VOL_WR_RCOUNT;
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].vol_wr_timeout = HVR_PARAM_DEF_VOL_WR_TIMEOUT;
/*P1020951 end*/
	/* real_dev_statusがsync側の動作制御オプションをコピーする */
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {					/*P1021080*/
		if ((dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[i] ==
			HVR_RPL_VOLSTATE_SYNC) &&		/*P1010685*/
		    (hrdev->hvdevs[i] != NULL)) {		/*P1010685*/
			memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].control_opt,	/*P1020734*/
			       &hrdev->hvdevs[i]->rplmng->config_blk.control_opt,
			       sizeof(struct hvr_rpl_control_opt));
			break;
		}
	}
	
/*P1020734 begin*/
	/* 管理領域のseqnoで大きいほうをrinfoにセット */
	if (hrdev->hvdevs[0] != NULL) {
		seqno0 = hrdev->hvdevs[0]->rplmng->state_blk.seqno;
	}
	if (hrdev->hvdevs[1] != NULL) {
		seqno1 = hrdev->hvdevs[1]->rplmng->state_blk.seqno;
	}
	
	if (seqno0 > seqno1) {
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno = seqno0;
	} else {
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rplmng_seqno  = seqno1;
	}
/*P1020734 end*/

	spin_unlock_irqrestore(&base->base_lock, irq);

	/* DSM更新（クラスタ構成情報の同期）
	 * 
	 * cfg_rdev_dsmはクラスタ全体の擬似デバイス構成情報を管理するため、
	 * reconnect時も常にDSM更新を行い、全ホストで同期する。
	 * 
	 * [東京1AZ対応: reconnectでのペア登録時の同期の必要性]
	 * Ready(S)状態でEBS1のみで疑似デバイスを構成した場合（東京1AZ）、
	 * host1のDSM上ではEBS2側のrdev_cfgはHVR_RPL_UNCONFIG（未構成）
	 * となっている。この状態でreconnectを実行し、ペアのEBS2を疑似
	 * デバイスに登録する場合、host2上でEBS2側のrdev_cfgを
	 * HVR_RPL_CONFIG（構成済み）に更新してから、このDSM更新を実行
	 * することで、host1側のDSM情報と同期される。
	 */
	dsm_cluster->seqno++;
/*P1021475 delete */
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		trc_data3.hrdev = hrdev;
		hvr_global_trc(HVR_TRC_MAIN,
		    HVR_T_CREATE_RPL_DEVICE_ERR,
		    &trc_data3, sizeof(trc_data3));
		kfree(hrdev);
		return NULL;
	}
/*P1021475 delete */

	/* 再接続時はdsm_rdev更新をスキップする(再接続元からの同期で更新するため) */
	if (is_reconnect == 0) {				/*P1021203*/
		dsm_rdev->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
			trc_data3.line_num = __LINE__;
			trc_data3.rc = rc;
			trc_data3.hrdev = hrdev;
			hvr_global_trc(HVR_TRC_MAIN,
			    HVR_T_CREATE_RPL_DEVICE_ERR,
			    &trc_data3, sizeof(trc_data3));
			kfree(hrdev);
			return NULL;
		}
	}							/*P1021203*/

	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
	hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);

	strncpy(hrdev->devname, rpl_dev_name,
		HVR_MAX_REPLI_DEVICENAME);
		
	hrdev->tagset.ops = &rpl_dev_mq_ops;
	hrdev->tagset.nr_hw_queues = 1;
	hrdev->tagset.queue_depth = HVR_MAX_HW_QUEUES;
	hrdev->tagset.numa_node = NUMA_NO_NODE;
	hrdev->tagset.cmd_size = sizeof(struct hvr_drv_private);
	hrdev->tagset.flags = BLK_MQ_F_SHOULD_MERGE | BLK_MQ_F_STACKING | \
				BLK_MQ_F_BLOCKING;
	hrdev->tagset.driver_data = hrdev;

	rc = blk_mq_alloc_tag_set(&hrdev->tagset);
	if (rc != 0) {
		pr_rpldev_err("Failed to alloc tag set.\n");
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		trc_data3.hrdev = hrdev;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CREATE_RPL_DEVICE_ERR,
			&trc_data3, sizeof(trc_data3));
		goto error_free_hrdev;
	}
	hrdev->gendisk = blk_mq_alloc_disk(&hrdev->tagset, hrdev);
	if (IS_ERR(hrdev->gendisk) ) {
		pr_rpldev_err("Failed to alloc disk.\n");
		trc_data3.line_num = __LINE__;
		trc_data3.rc = PTR_ERR(hrdev->gendisk);
		trc_data3.hrdev = hrdev;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CREATE_RPL_DEVICE_ERR,
			&trc_data3, sizeof(trc_data3));
		goto error_free_tagset;
	}
	hrdev->queue = hrdev->gendisk->queue;

/*P0000007 begin*/
	/* 擬似デバイスのqueueの各上限値(limits)の初期値設定             */
	/* どのような下位デバイスであっても問題ない、安全な値をまず初期設定 */
	blk_set_stacking_limits(&hrdev->queue->limits);

	/* セカンダリ側でパケットを受信後のsegmentのサイズに制限。ここで制限をしない場合、
	   受信側がHVR_MAX_RECV_SEG_SIZE単位に分割した結果セカンダリ側のNVMeドライバの
	   Scatter-gather転送の上限を超えIOエラーとなる場合がある */
	blk_queue_virt_boundary(hrdev->queue, 0);		    /*P0000017*/
	blk_queue_max_segment_size(
			hrdev->queue, HVR_MAX_RECV_SEG_SIZE);	    /*P0000017*/

	/* 擬似デバイスのqueueのlimitsを実ボリュームの値をベースに再設定 */
	/* hvr_get_local_hvdev()はhrdev_lockの確保が必須だが、
	 * 本関数以外がhrdevを参照することは無いためロックを確保せずに呼び出している */
	hvdev_local = hvr_get_local_hvdev(hrdev);
	if (hvdev_local != NULL) {
		/* 下位NVMeデバイスからqueueのlimitsを引き継ぐ */
		/* FIXME: 正しくは両ボリュームから「上限が低い方」の値を使用する。*/
		rc = blk_stack_limits(
				&hrdev->queue->limits,
				&hvdev_local->rq->limits, 0);
		if (rc < 0) {
			pr_rpldev_err(
				"WARN: Failed to inherit dev attributes dev:%s->dev:%s.\n",
				hvdev_local->alias,
				rpl_dev_name);
		}
		/* 最大セグメントはHVRDと実ボリュームの上限のいずれか小さいほうで設定 */
		blk_queue_max_segments(hrdev->queue,
			min_t(unsigned short, HVR_MAX_RECV_SEGMENT, 
				hvdev_local->rq->limits.max_segments));
		
/*P1010560 begin*/
		/* capacityを取得する */
		if (hvdev_local->device_type == HVR_DEVICE_TYPE_PARTITION) {
			rc = hvr_search_start_sector_parttion_from_bdev(
				hvdev_local->bdev, 
				hvdev_local->partition,
				&(hvdev_local->part_sec_start),
				&(hvdev_local->part_sec_size));
			rpl_capacity = hvdev_local->part_sec_size;
		} else {
			hvdev_local->capacity = get_capacity(hvdev_local->rq->disk);
			rpl_capacity = hvdev_local->capacity;
		}
/*P1010560 end*/
	} else {
/*P1010560 begin*/
		/* 相手ホストに接続したEBSしかない擬似デバイスの場合は
		 * 相手ホスト側に情報取得を要求する */
		hvdev_remote = hvr_get_remote_hvdev(hrdev);
		if (hvdev_remote == NULL) {
			trc_data3.line_num = __LINE__;
			trc_data3.rc = -ENOENT;
			trc_data3.hrdev = hrdev;
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_CREATE_RPL_DEVICE_ERR,
				&trc_data3, sizeof(trc_data3));
			goto error_free_tagset;
		}
		
		/* 発行先のconnectionを求める */
		base = hvr_get_hvr_base();
		spin_lock_irqsave(&base->base_lock, irq);
		conn = hvr_get_connection_by_hvdev(hvdev_remote);
		spin_unlock_irqrestore(&base->base_lock, irq);
		if (conn == NULL) {
			trc_data3.line_num = __LINE__;
			trc_data3.rc = rc;
			trc_data3.hrdev = hrdev;
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_CREATE_RPL_DEVICE_ERR,
				&trc_data3, sizeof(trc_data3));
			goto error_free_tagset;
		}
		/* リモート側にvdevの情報取得を要求 */
		memset(&arg, 0, 
			sizeof(struct hvr_repli_get_vdev_info_arg));
		strncpy(arg.serial_number, 
			hvdev_remote->serial_number,
			HVR_MAX_VOLUME_ID + 1);
		if (hvdev_remote->device_type == HVR_DEVICE_TYPE_PARTITION) {
			arg.partition = hvdev_remote->partition;
		} else {
			arg.partition = -1;
		}
		
		ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_RPL, 
				HVR_PKT_STYPE_GET_VDEV_INFO,
				HVR_PKT_SSTYPE_NONE,
				HVR_PKT_TYPE_REQ);
		ope_mng = hvr_tcp_create_sendmng(conn,
				ope_type,
				&arg,
				sizeof(struct hvr_repli_get_vdev_info_arg),
				hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
		if (IS_ERR(ope_mng)) {
			trc_data3.line_num = __LINE__;
			trc_data3.rc = -ENOMEM;
			trc_data3.hrdev = hrdev;
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_CREATE_RPL_DEVICE_ERR,
				&trc_data3, sizeof(trc_data3));
			goto error_free_tagset;
		}
/*P1020892 end*/
		rc = hvr_tcp_send_operation_wait(ope_mng);
		
		switch (rc) {
		case 0:
			if (ope_mng->result == 0) {
				retcode = RC_SUCCESS;
			} else {
				retcode = RC_EIO;
				line_num = __LINE__;
			}
			/* 取得した情報をargにコピーする */
			if (ope_mng->resp_packet_size ==
				sizeof(struct hvr_repli_get_vdev_info_arg)) {
				memcpy(&arg, ope_mng->resp_packet_body + HVR_TCP_PKT_HDR_SZ,
					min_t(size_t,
						sizeof(struct hvr_repli_get_vdev_info_arg),
						ope_mng->resp_packet_size));
			} else {
				retcode = RC_EIO;
				line_num = __LINE__;
			}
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
			trc_data3.line_num = line_num;
			trc_data3.rc = retcode;
			trc_data3.hrdev = hrdev;
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_CREATE_RPL_DEVICE_ERR,
				&trc_data3, sizeof(trc_data3));
			goto error_free_tagset;
		}
		hvr_tcp_destroy_sendmng(ope_mng);
		
		if (hvdev_remote->device_type == HVR_DEVICE_TYPE_PARTITION) {
			hvdev_remote->part_sec_start = arg.part_sec_start;
			hvdev_remote->part_sec_size  = arg.part_sec_size;
			rpl_capacity = hvdev_remote->part_sec_size;
		} else {
			hvdev_remote->part_sec_start = HVR_PART_INVALID_START;
			hvdev_remote->part_sec_size  = HVR_PART_INVALID_SIZE;
			hvdev_remote->capacity = arg.capacity;
			rpl_capacity = hvdev_remote->capacity;
		}
		
		rc = blk_stack_limits(
				&hrdev->queue->limits,
				&arg.queue_limits, 0);
		if (rc < 0) {
			pr_rpldev_err(
				"WARN: Failed to inherit dev attributes dev:%s->dev:%s.\n",
				hvdev_remote->alias,
				rpl_dev_name);
		}
		/* 最大セグメントはHVRDと実ボリュームの上限のいずれか小さいほうで設定 */
		blk_queue_max_segments(hrdev->queue,
			min_t(unsigned short, HVR_MAX_RECV_SEGMENT, 
				arg.queue_limits.max_segments));
		
/*P1010560 end*/
	}
/*P0000007 end*/

	/* ph1では転送データの無いrequestを処理できないため、
	 * 転送データを含まないrequest要求
	 * (Discard, Secure Erase, Write Zeros)をサポートしないことを
	 * 設定する */
	hrdev->queue->limits.discard_granularity = 0;
	hrdev->queue->limits.max_discard_sectors = 0;
	hrdev->queue->limits.max_write_zeroes_sectors = 0;
	hrdev->queue->limits.max_secure_erase_sectors = 0;

	spin_lock_irqsave(&base->base_lock, irq);
	major = base->majorno;
	spin_unlock_irqrestore(&base->base_lock, irq);

	hrdev->gendisk->major = major;
	hrdev->gendisk->first_minor = hrdev->id * 		/*P0000025*/
		HVR_MINORS_PER_DEVICE;				/*P0000025*/
	hrdev->gendisk->minors = HVR_MINORS_PER_DEVICE;		/*P0000025*/
	hrdev->gendisk->fops = &rpl_dev_fops;
	hrdev->gendisk->private_data = hrdev;
	strncpy(hrdev->gendisk->disk_name, rpl_dev_name,
		sizeof(hrdev->gendisk->disk_name));
	set_capacity(hrdev->gendisk, rpl_capacity);

	/* 擬似デバイスのセクタ数をcfgに保持する */
	hrdev->rdev_cfg_value.sectors = rpl_capacity;
	hrdev->blksize = HVR_BLKSIZE;

	hrdev->p_inprogress_io = 0;				/*P1020726*/
	hrdev->s_inprogress_wrio = 0;				/*P1020726*/

	/* 独自トレースのIO面の初期化 */
	rc = hvr_init_trc_io(hrdev);			/*P1010118*/
	if (rc != 0) {
		pr_rpldev_err("IO_trace initialization of hvrR failed.\n");
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		trc_data3.hrdev = hrdev;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CREATE_RPL_DEVICE_ERR,
			&trc_data3, sizeof(trc_data3));
		goto error_put_disk;
	}

	/* HVRD固有の情報の初期化*/
	/* シーケンス番号のラップアラウンド評価のため、
	 * あえて大きい値で初期化している
	 */
	hrdev->ioseq = 0xffffff00;
	hrdev->completed_ioseq = hrdev->ioseq - 1;
	INIT_LIST_HEAD(&hrdev->queuelist);
	INIT_LIST_HEAD(&hrdev->wait_free_rpl_cmnd_head);

/*P1020734 delete*/

	/* 確保したrcmndのリスト(セカンダリのみ) */
	INIT_LIST_HEAD(&hrdev->alloc_rpl_cmnd_head);
	
	
	INIT_WORK(&hrdev->p_update_rplmng_work, hvr_update_rplmng_work);
/*P1020927 begin*/
	INIT_WORK(&hrdev->rplmng_ioerror_work, hvr_rplmng_ioerror_work);
/*P1020927 end*/

	/* completionの初期化 */			/*P1020726*/
	init_completion(&hrdev->vol_wr_cmpl_wait);	/*P1020726*/
	init_completion(&hrdev->last_close_dirty_clear_wait);	/*P1020808*/
	init_completion(&hrdev->complete_blkio_wait);		/*P1021130*/

	/*管理領域用rcmndの確保*/
	hrdev->p_rcmnd_mng = hvr_alloc_rpl_cmnd(NULL, hrdev, NULL);

	hvr_set_param_default_rdev(hrdev);
/*P1010138 begin*/

	/* レプリケーション用擬似デバイスの
	 * 動作制御オプションの値に従い資源を確保する。
	 */
	/* 動作制御オプションはオンライン時に擬似デバイスを構成する
	 * 全ホストに反映、資源を確保するのが正しい。
	 * 01-02以降、動作制御オプションは共有メモリに移動し
	 * 全ホストで参照できるよう修正すること。
	 */
/*P1020734 begin*/
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		trc_data3.hrdev = hrdev;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CREATE_RPL_DEVICE_ERR,
			&trc_data3, sizeof(trc_data3));
		goto error_put_disk;
	}
/*P1020734 end*/
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
/*P1020956 begin*/
	rc = hvr_apply_control_opt(hrdev, hvdev_local, hvdev_remote);
	if (rc != 0) {
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		trc_data3.hrdev = hrdev;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CREATE_RPL_DEVICE_ERR,
			&trc_data3, sizeof(trc_data3));
		goto error_put_disk;
	}
/*P1020956 end*/

/*P1021024 begin*/
	/* 管理領域用rcmndにプライマリ側のタイマーのタイムアウト値を設定
	 * 本処理はセカンダリと共通だがセカンダリの管理領域IOは
	 * hrdev->p_rcmnd_mngを使用していないため問題無い
	 */
	hrdev->p_rcmnd_mng->p_tm_local_io_to_hz = HVR_MSEC_TO_HZ(
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].vol_wr_timeout * 100);
/*P1021024 end*/

/*P1020734 begin*/
	/* updateする */
	/* 再接続時はDSM更新をスキップする(再接続元からの同期で更新するため) */
	if (is_reconnect == 0) {				/*P1021203*/
		dsm_rdev->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
			trc_data3.line_num = __LINE__;
			trc_data3.rc = rc;
			trc_data3.hrdev = hrdev;
			hvr_global_trc(HVR_TRC_MAIN,
			    HVR_T_CREATE_RPL_DEVICE_ERR,
			    &trc_data3, sizeof(trc_data3));
			goto error_put_disk;
		}
	}							/*P1021203*/

	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
/*P1020734 end*/

	rc = add_disk(hrdev->gendisk);
	if (rc != 0 ) {
		pr_rpldev_err("Failed to add disk.\n");
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		trc_data3.hrdev = hrdev;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CREATE_RPL_DEVICE_ERR,
			&trc_data3, sizeof(trc_data3));
		goto error_put_disk;
	}
/*P1021451 begin*/
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	hvr_dev_reg.hvr_rdev_regs[hrdev->id] = hrdev;
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
/*P1021451 end*/	
	trc_data2.line_num = __LINE__;
	trc_data2.hrdev = hrdev;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_CREATE_RPL_DEVICE_RET,
		&trc_data2, sizeof(trc_data2));

	return hrdev;

error_put_disk:
	put_disk(hrdev->gendisk);
error_free_tagset:
	blk_mq_free_tag_set(&hrdev->tagset);
error_free_hrdev:
	hvr_unset_rdev(hrdev);
	kfree(hrdev);

	trc_data2.line_num = __LINE__;
	trc_data2.hrdev = NULL;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_CREATE_RPL_DEVICE_RET,
		&trc_data2, sizeof(trc_data2));

	return NULL;
}

/*# ********************************************************************
指定したレプリケーション用擬似デバイスの動作制御オプションをホストへ反映する
 (online/再online時に管理領域の動作制御optの値をデバイスに反映)

返り値
 0:		成功
 -ENOMEM:	メモリ不足

ロック
 必須条件:	rpl_dev_lock
 確保解放:	base_lock, rdev_lock, vdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 25/09/04 本関数は以下の問題があり全面見直し要。コメントアウトする
   * 自ホストのEBS上データを優先して動作制御optを反映する処理になっており、
     クラスタ間で同期取れない可能性
   * 自ホストの擬似デバイスでしか反映ができず。
***********************************************************************/
int hvr_apply_control_opt(					/*P1020956*/
	struct hvr_rpl_device *hrdev,
	struct hvr_vol_device *hvdev_local,
	struct hvr_vol_device *hvdev_remote)
{
	int rc;
/*P1020734 begin*/
	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	unsigned long		irq;
/*P1020734 end*/


/*P1020734 begin*/
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
/*P1020734 end*/
	/* 自ホストに接続しているEBSがある場合は、自ホスト側のEBSから取得する */
	if (hvdev_local != NULL) {
		memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].control_opt,	/*P1020734*/
			&hvdev_local->rplmng->config_blk.control_opt,
			sizeof(struct hvr_rpl_control_opt));
	} else {
		if (hvdev_remote != NULL) {
			memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].control_opt, /*P1020734*/
				&hvdev_remote->rplmng->config_blk.control_opt,
				sizeof(struct hvr_rpl_control_opt));
		}
	}
	
	/* 差分同期機能が有効であればリソースを確保する*/
	if (dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].control_opt.	/*P1020734*/
		diff_sync == HVR_REPLI_CONTROL_OPT_ON) {	/*P1021403*/
/*P1020854 begin*/
		if (hrdev->rinfo.diff_bm_info == NULL) {
			/*メモリ未確保であれば確保する*/
			hrdev->rinfo.diff_bm_info =
				hvr_alloc_diff_bitmap_info(hrdev);
			if (hrdev->rinfo.diff_bm_info == NULL) {	/*P1020956*/
				return -ENOMEM;			/*P1020956*/
			}					/*P1020956*/
		} else {
			/*メモリ確保済であれば0クリアする*/
			memset(hrdev->rinfo.diff_bm_info, 0,
				sizeof(struct hvr_diff_bitmap_info));
		}
/*P1020854 end*/
	}

	if (hrdev->rinfo.diff_bm_info != NULL) {
		hrdev->rinfo.diff_bm_info->bit_unit_size = hvr_get_bit_unit_size(hrdev);
/*P1021403 begin*/
		/* 擬似デバイスを作成するホストに接続している
		 * ボリューム情報からbit_all_countを算出する。
		 */
		if (hvdev_local != NULL) {
			hrdev->rinfo.diff_bm_info->bit_all_count =
				(hrdev->rdev_cfg_value.sectors *
					queue_logical_block_size(hvdev_local->rq)) /
				hrdev->rinfo.diff_bm_info->bit_unit_size;
				
			if ((hrdev->rdev_cfg_value.sectors
			    * queue_logical_block_size(hvdev_local->rq))
			    % hrdev->rinfo.diff_bm_info->
				bit_unit_size != 0) {
				hrdev->rinfo.diff_bm_info->bit_all_count++;
			}
		} else {
			hrdev->rinfo.diff_bm_info->bit_all_count =
				(hrdev->rdev_cfg_value.sectors *
					queue_logical_block_size(hvdev_remote->rq)) /
				hrdev->rinfo.diff_bm_info->bit_unit_size;
				
			if ((hrdev->rdev_cfg_value.sectors
			    * queue_logical_block_size(hvdev_remote->rq))
			    % hrdev->rinfo.diff_bm_info->
				bit_unit_size != 0) {
				hrdev->rinfo.diff_bm_info->bit_all_count++;
			}
		}
/*P1021403 end*/
		/* diff_tholdに対するビット数を設定する */
		hrdev->rinfo.diff_bm_info->bit_count_limit =
		    hvr_get_bit_limit_count(hrdev);

		/* 差分を記録(ON)しているビット数を設定する */
		hrdev->rinfo.diff_bm_info->pre_use_bit_count =		/*P1021040*/
		    hvr_get_pre_use_bit_count(hrdev,			/*P1021040*/
		    &(hrdev->rinfo.diff_bm_info->diff_master));		/*P1021040*/
		
/*P1021153 begin*/
		/* 差分bitmap書き込み位置の初期化 */
		hrdev->rinfo.diff_bm_info->update_bitmap_start =
			HVR_RPLMNG_DIFF_SIZE;
		hrdev->rinfo.diff_bm_info->update_bitmap_end = 0;
/*P1021153 end*/
	}

	/* 自己整合性回復機能が有効であればリソースを確保する*/
	if (dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].control_opt.	/*P1020734*/
			self_recv == HVR_REPLI_CONTROL_OPT_ON) {		/*P1020853*/
/*P1020854 begin*/
		if (hrdev->rinfo.dirty_areas == NULL) {
			/*メモリ未確保であれば確保する*/
			rc = hvr_make_dirty_resource(hrdev);
			if (rc != 0) {				/*P1020956*/
				return rc;			/*P1020956*/
			}					/*P1020956*/
		}
/*P1020854 end*/
	}
	return 0;						/*P1020956*/
}


/*# ********************************************************************
レプリケーション用擬似デバイスを構成する

返り値
 hvdev構造体アドレス:	構成成功
 NULL:			構成失敗

ロック
 必須条件:	無し
 確保解放:	base_lock、cluster_lock、rpl_dev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
struct hvr_rpl_device *hvr_config_rpl_device(struct hvr_vol_device *hvdev1,
					     struct hvr_vol_device *hvdev2)
{
	struct hvr_rpl_device *hrdev;
	struct hvr_vol_device *read_hvdev;			/*P1010560*/
	char rpl_dev_name[HVR_MAX_REPLI_DEVICENAME + 1];	/*P1010108*/
	int rc;
	struct hvr_t_config_rpl_device_enter	trc_data1;
	struct hvr_t_config_rpl_device_ret	trc_data2;
	struct hvr_t_config_rpl_device_err	trc_data3;


	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	memset((void *)&trc_data3, 0, sizeof(trc_data3));

	trc_data1.line_num = __LINE__;
	trc_data1.hvdev1 = hvdev1;
	trc_data1.hvdev2 = hvdev2;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_CONFIG_RPL_DEVICE_ENTER,
		&trc_data1, sizeof(trc_data1));

	memset(rpl_dev_name, 0, sizeof(rpl_dev_name));		/*P1010115*/

/*P1010560 begin*/
	/* hvdev1がNULLではない場合はhvdev1から、NULLの場合はhvdev2の
	 * 管理領域から擬似デバイス名をreadする */
	if (hvdev1 != NULL) {
		read_hvdev = hvdev1;
	} else {
		read_hvdev = hvdev2;
	}
/*P1010560 end*/

	rc = hvr_read_rplmng_rpl_dev_name_sync(read_hvdev,	/*P1010560*/
		rpl_dev_name, HVR_MAX_REPLI_DEVICENAME);
	if (rc != 0 ) {
		pr_rpldev_err("Failed to read replication management area.\n");
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CONFIG_RPL_DEVICE_ERR,
			&trc_data3, sizeof(trc_data3));
		return NULL;
	}
	
	if (rpl_dev_name[0] == '\0') {
		/* 擬似デバイス配下にいないボリュームのためNULLを返す */
		return NULL;
	}
	
	rpl_dev_name[HVR_MAX_REPLI_DEVICENAME] = '\0';		/*P1010108*/
	
/*P1010126 begin*/
	/* 擬似デバイスのサイズを格納する */
//	if (hvdev1->device_type == HVR_DEVICE_TYPE_VOLUME) {
	/* 擬似デバイスを構成するデバイスがボリュームの場合は
	 * ボリューム全体のサイズを格納する
	 */
//		rpl_capacity = get_capacity(hvdev1->rq->disk);
//	} else {
	/* 擬似デバイスを構成するデバイスがパーティションの場合は
	 * パーティションのサイズを格納する
	 */
//		rpl_capacity = hvdev1->part_sec_size;
//	}
/*P1010126 end*/
	
	hrdev = hvr_alloc_rpl_device(rpl_dev_name, hvdev1, hvdev2, -1, 0);  /*P1010579*//*P1021203*/

	trc_data2.line_num = __LINE__;
	trc_data2.hrdev = hrdev;
	strncpy(trc_data2.rpl_dev_name, rpl_dev_name,
		HVR_MAX_REPLI_DEVICENAME);
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_CONFIG_RPL_DEVICE_RET,
		&trc_data2, sizeof(trc_data2));

	return hrdev;

}


/*# ********************************************************************
レプリケーション用擬似デバイスの構成を削除する

返り値
 0:		正常終了		P1020936
 0以外:		異常終了		P1020936

ロック
 必須条件:	無し
 確保解放:	cluster_lock、rpl_dev_lock、hvdev_lock	P1021532
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本関数実行時にhrdevのメモリは解放される		P1021532
***********************************************************************/
int hvr_unconfig_rpl_device(struct hvr_rpl_device *hrdev)
{
	int 				rc;
	int 				i;
	int					cgpid;			/*P1021200*/
	unsigned long		irq_hrdev;		/*P1021200*/
	struct hvr_base			*base;
	struct hvr_dsm_cluster		*dsm_cluster;
	struct hvr_cfg_rdev_dsm		*dsm_cluster_cfg_rdev_dsm;
	struct hvr_dsm_rdev		*dsm_rdev;
	struct hvr_vol_device	*hvdev_ptr;	/*! volのhvdevアドレス*/ /*P1021532*/

	struct hvr_t_unconfig_rpl_device_enter	trc_data1;
	struct hvr_t_unconfig_rpl_device_ret	trc_data2;
	struct hvr_t_unconfig_rpl_device_err	trc_data3;


	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	memset((void *)&trc_data3, 0, sizeof(trc_data3));

	trc_data1.line_num = __LINE__;
	trc_data1.hrdev = hrdev;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_UNCONFIG_RPL_DEVICE_ENTER,
		&trc_data1, sizeof(trc_data1));

	hvdev_ptr = NULL;	/*P1021532*/

	base = hvr_get_hvr_base();

/*P1021200 begin*/
	/* 制御グループ登録中の擬似デバイスはunconfig不可 */
	spin_lock_irqsave(&(hrdev->hrdev_lock), irq_hrdev);
	cgpid = hrdev->cgpid;
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq_hrdev);
	if ((cgpid >= 0) && (cgpid < HVR_HAB_MAXCGPNUM)) {
		trc_data3.line_num = __LINE__;
		trc_data3.rc = RC_HAB_ONLINE_CONFLICT;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_UNCONFIG_RPL_DEVICE_ERR,
			&trc_data3, sizeof(trc_data3));
		return RC_HAB_ONLINE_CONFLICT;
	}
/*P1021200 end*/

	/* cluster_lock(write) */
	dsm_cluster = &base->dsm_table->dsm_cluster;
	dsm_cluster_cfg_rdev_dsm = 
		&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].cfg_rdev_dsm[hrdev->id];
	
	rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_UNCONFIG_RPL_DEVICE_ERR,
			&trc_data3, sizeof(trc_data3));
		return RC_DSM_ERR;			/*P1020936*/
	}
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
		&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
	
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (strncmp(dsm_cluster_cfg_rdev_dsm->cfg_rdev_dsm_each_host[i].host_name, 
			    base->self_host.hostname,
			    HVR_MAX_HOSTNAME) == 0) {
			dsm_cluster_cfg_rdev_dsm->cfg_rdev_dsm_each_host[i].rdev_cfg =
				HVR_RPL_UNCONFIG;
			break;
		}
	}
	/* updateする */
	dsm_cluster->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_UNCONFIG_RPL_DEVICE_ERR,
			&trc_data3, sizeof(trc_data3));
		return RC_DSM_ERR;			/*P1020936*/
	}
	hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
	
	/* rpl_dev_lock(write) */
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_UNCONFIG_RPL_DEVICE_ERR,
			&trc_data3, sizeof(trc_data3));
		return RC_DSM_ERR;			/*P1020936*/
	}
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
	
/*P1010685 begin*/
	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count != 0) {
		memset(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL],
			0,
			sizeof(struct hvr_dsm_rdev_entry));
	}
/*P1010685 end*/
	
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_UNCONFIG_RPL_DEVICE_ERR,
			&trc_data3, sizeof(trc_data3));
		return RC_DSM_ERR;			/*P1020936*/
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
	
/*P1021532 begin*/
	/* レプリケーション用の擬似デバイス(hrdev)の参照と
	 * 実デバイス(hndev)の参照がある場合は削除する
	 */
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
		if (hrdev->hvdevs[i] != NULL) {
			hvdev_ptr = hrdev->hvdevs[i];
			/* 擬似デバイス(hrdev)の参照を削除する */
			spin_lock_irqsave(&(hvdev_ptr->hvdev_lock), irq_hrdev);
			hvdev_ptr->hrdev = NULL;
			spin_unlock_irqrestore(&(hvdev_ptr->hvdev_lock), irq_hrdev);
			/* 実デバイス(hndev)の参照を削除する */
			hvr_unset_hrdev_from_hndev(hrdev, hvdev_ptr->hndev);
		}
		hvdev_ptr = NULL;	/* このローカル変数の参照はここまで */
	}
/*P1021532 end*/

	del_gendisk(hrdev->gendisk);
	hvr_term_trc_io(hrdev);					    /*P1010118*/
	blk_mq_free_tag_set(&hrdev->tagset);
	put_disk(hrdev->gendisk);
	hvr_unset_rdev(hrdev);
	kfree(hrdev);

	trc_data2.line_num = __LINE__;
	trc_data2.rc = 0;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_UNCONFIG_RPL_DEVICE_RET,
		&trc_data2, sizeof(trc_data2));

	return 0;
}


/*# ****************************************************************************
ボリューム全体を指すblock_device構造体から、セクタが最も小さい位置にある
パーティションのblock_device構造体を検索する関数

返り値
 NULL		以下のいずれかに該当する
 		1. 引数で渡されたbdev_wholeが指すボリュームに
 		   パーティションが存在しない
 		2. 引数で渡されたbdev_wholeがパーティションである(通常ありえない)
 		3. bd_diskがNULLだった(通常ありえない)
 NULL以外	LBAが最も小さい位置にあるパーティションのblock_deviceのアドレス

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
 無し
*******************************************************************************/
struct block_device *hvr_search_lowest_sector_parttion_from_bdev(
	struct block_device *bdev_whole)	/* ボリューム(EBS)全体のbdev */
{
	unsigned long xa_index;			/* xarrayのforeach用のインデックス */
	sector_t lowest_sector;			/* 最もボリュームの先頭に近い位置にある
						 * パーティションの開始セクタ
						 */
	sector_t tmp_sector;			/* 開始セクタの一時変数 */
	struct block_device *tmp_bdev_part;	/* block_deviceの一時変数 */
	struct block_device *bdev_part;		/* 最もボリュームの先頭に近い位置にある
						 * パーティションのblock_device
						 */
	struct gendisk *gendisk;		/* ボリュームのgendisk */
	struct hvr_t_search_lowest_sector_enter	trc_data1;
	struct hvr_t_search_lowest_sector_ret	trc_data2;
	struct hvr_t_search_lowest_sector_err	trc_data3;


	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	memset((void *)&trc_data3, 0, sizeof(trc_data3));
	
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_SEARCH_LOWEST_SECTOR_ENTER,
		&trc_data1, sizeof(trc_data1));
	
	xa_index = 0;
	lowest_sector = U64_MAX;
	tmp_sector = 0;
	tmp_bdev_part = NULL;
	bdev_part = NULL;
	gendisk = NULL;


	if (bdev_is_partition(bdev_whole) != 0) {
		trc_data3.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_SEARCH_LOWEST_SECTOR_ERR,
			&trc_data3, sizeof(trc_data3));
		return NULL;
	}

	gendisk = bdev_whole->bd_disk;
	if (gendisk == NULL) {
		return NULL;
	}
	
	/* 最もボリュームの先頭に近い位置にあるパーティションを探索する */
	xa_for_each(&(gendisk->part_tbl), xa_index, tmp_bdev_part) {
		if (tmp_bdev_part == NULL) {
			continue;
		}
		/* ボリューム全体のblock_deviceを
		 * 取り出した場合は処理しない。
		 */
		if (bdev_is_partition(tmp_bdev_part) == 0) {
			continue;
		}
		tmp_sector = tmp_bdev_part->bd_start_sect;
		if (tmp_sector == 0) {
			/* パーティションの場合、開始セクタが0になることはあり得ない。
			 * (パーティションが存在する場合ボリュームの
			 *  先頭にはパーティションテーブルがあるため)
			 */
			continue;
		} 
		if (tmp_sector < lowest_sector) {
			lowest_sector = tmp_sector;
			bdev_part = tmp_bdev_part;
		}
	}
	
	if (bdev_part != NULL) {
		//パーティションが見つかった事を記録する
		trc_data2.line_num = __LINE__;
		trc_data2.bdev_part = bdev_part;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_SEARCH_LOWEST_SECTOR_RET,
			&trc_data2, sizeof(trc_data2));
		return bdev_part;
	} else {
		//パーティションが見つからなかった事を記録する
		trc_data2.line_num = __LINE__;
		trc_data2.bdev_part = NULL;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_SEARCH_LOWEST_SECTOR_RET,
			&trc_data2, sizeof(trc_data2));
		return NULL;
	}
	
	return NULL;
}


/*# ****************************************************************************
ボリューム全体を指すblock_device構造体から、管理領域の開始位置セクタを返す関数

返り値
 0		セクタが最も小さい位置にあるパーティションの取得に失敗した
 0より大きい値	セクタが最も小さい位置にあるパーティション上の管理領域の開始位置のセクタ

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
 Linuxカーネルでは1セクタを512バイトで扱う(SECTOR_SIZE定数)ため、
 本関数が返す開始セクタも512バイト単位で表される値である。
 管理領域の開始位置は、管理領域用パーティションの先頭からMB単位になるように切り上げた位置である。
 (パーティションの先頭が管理領域の開始とは限らない点に注意する)
*******************************************************************************/
sector_t hvr_get_rplmng_start_sector_from_bdev(
	struct block_device *bdev_whole)
{
	struct block_device *bdev_part;	 /* 最もボリュームの先頭に近い位置にある
					 * パーティション
					 */
	sector_t sect_part_start;	/* 最もボリュームの先頭に近い位置にある
					 * パーティションの開始セクタ
					 */
	sector_t sect_mrmng_start;	/* 管理領域の開始セクタ */
	
	bdev_part = NULL;
	sect_part_start = 0;
	sect_mrmng_start = 0;

	bdev_part = hvr_search_lowest_sector_parttion_from_bdev(bdev_whole);
	
	if (bdev_part == NULL) {
		return NULL;
	}

	sect_part_start = bdev_part->bd_start_sect;

	/* パーティションの開始セクタを1MB(2048セクタ)単位に切り上げて
	 * 管理領域の開始セクタを求める。
	 */
	sect_mrmng_start = HVR_ROUND_UP(sect_part_start, HVR_SECTOR_1MB);

	return sect_mrmng_start;
}
/*P1010126 begin*/
/*# ****************************************************************************
ボリューム全体を指すblock_device構造体から、引数partitionに一致する
パーティションの開始セクタ、サイズを取得する関数

返り値
 0		引数partitionに一致するパーティションの情報を取得できた。
 1		引数partitionに一致するパーティションの情報を取得できなかった。

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
 無し
*******************************************************************************/
int hvr_search_start_sector_parttion_from_bdev(
	struct block_device *bdev_whole,	/* ボリューム(EBS)全体のbdev    */
	int partition,				/* パーティション番号           */
	unsigned long long *part_sec_start,	/* パーティションの開始セクタ   */
	unsigned long long *part_sec_size)	/* パーティションのサイズ       */
{
	unsigned long xa_index;			/* xarrayのforeach用のindex     */
	sector_t tmp_start;			/* 開始セクタの一時変数         */
	sector_t tmp_size;			/* サイズの一時変数             */
	int tmp_partno;				/* パーティション番号の一時変数 */
	struct block_device *tmp_bdev_part;	/* block_deviceの一時変数       */
	struct gendisk *gendisk;		/* ボリュームのgendisk          */
	
	
	xa_index   = 0;
	tmp_start  = 0;
	tmp_size   = 0;
	tmp_partno = 0;
	tmp_bdev_part = NULL;
	gendisk = NULL;

	if (bdev_is_partition(bdev_whole) != 0) {
		return 1;
	}
	
	gendisk = bdev_whole->bd_disk;
	if (gendisk == NULL) {
		return 1;
	}
	
	/* パーティションテーブルを探索する */
	xa_for_each(&(gendisk->part_tbl), xa_index, tmp_bdev_part) {
		if (tmp_bdev_part == NULL) {
			continue;
		}
		/* ボリューム全体のblock_deviceを
		 * 取り出した場合は処理しない。
		 */
		if (bdev_is_partition(tmp_bdev_part) == 0) {
			continue;
		}
		
		tmp_start  = tmp_bdev_part->bd_start_sect;
		tmp_size   = tmp_bdev_part->bd_nr_sectors;
		tmp_partno = tmp_bdev_part->bd_partno;
		
		if (tmp_start == 0) {
			/* パーティションの場合、開始セクタが0になることはあり得ない。
			 * (パーティションが存在する場合ボリュームの
			 *  先頭にはパーティションテーブルがあるため)
			 */
			continue;
		} 
		/* パーティション番号が一致した場合、情報を返す */
		if (tmp_partno == partition) {
			*part_sec_start = tmp_start;
			*part_sec_size  = tmp_size;
			return 0;
		}
	}
	
	/* 引数partitionに一致するパーティション情報が見つからない場合、1を返す */
	return 1;
}
/*P1010126 end*/
