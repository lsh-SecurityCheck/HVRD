/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#include <linux/module.h>

#include "hvr_base.h"
#include "hvr_replication_device.h"
#include "hvr_worker.h"
#include "hvr_ioctl.h"
#include "hvr_control_kern.h"
#include "hvr_trace.h"			/*P1010118*/
#include "hvr_dsm.h"
#include "hvr_timer.h"						/*P1021070*/

int hvr_rpl_open(struct block_device *bdev, fmode_t mode)
{
	int i;
	int rc;							/*P1010492*/
	struct hvr_base *base;
	struct hvr_rpl_device *hrdev;
	struct hvr_dsm_rdev		*dsm_rdev;
	int			dsm_host_id;			/*P1010492*/
	unsigned long save_irq;					/*P1020808*/


	base = hvr_get_hvr_base();

	hrdev = (struct hvr_rpl_device *)bdev->bd_disk->private_data;
	if (hrdev == NULL) {
		return -EINVAL;
	}

/*P1020808 begin*/
	/* close処理でdirtyクリア処理中の場合は終わるまで待つ */
	rc = 0;
	spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq);
	if (hrdev->last_close == HVR_RPL_LAST_CLOSE_OFF) {	/*P1020840*/
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq);
	} else {
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq);
		rc = wait_for_completion_interruptible(
			&hrdev->last_close_dirty_clear_wait);
	}
	if (rc != 0) {
		return -ERESTARTSYS;
	}
/*P1020808 end*/
	
	/* rpl_dev_lock(write) */
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		return -EINVAL;
	}
	
	dsm_host_id = hvr_get_dsm_host_by_hostname(		/*P1010492*/
		base->self_host.hostname,			/*P1010492*/
		hrdev->id);					/*P1010492*/
	if (dsm_host_id == -1) {				/*P1010492*/
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);	/*P1010492*/
		return -EINVAL;					/*P1010492*/
	}							/*P1010492*/

	/* 擬似デバイスがオフライン、またはonline-disableの場合はエラー */
	if ((dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].
		rdev_each_host[dsm_host_id].activity ==		/*P1010492*/
			HVR_RPL_ACT_OFFLINE) ||
	    (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].
		rdev_each_host[dsm_host_id].activity ==		/*P1010492*/
			HVR_RPL_ACT_ONLINE_DISABLE)) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		return -EINVAL;
	}
	
	/* 排他open中の場合はエラー */
	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].single_open_flag != 0) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		return -EBUSY;
	}
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
	/* オープン中カウントを増加する */
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (strncmp(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[i].hostname,
				base->self_host.hostname,
				HVR_MAX_HOSTNAME) == 0) {
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rdev_each_host[i].open_count++;
			break;
		}
	}

	/* rpl_dev_lock(write) update*/
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		return -EINVAL;
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
	return 0;
}

void hvr_rpl_close(struct gendisk *gd, fmode_t mode)
{
	int i;
	int rc;							/*P1010492*/
	unsigned long save_irq;
	unsigned long save_irq_1;			/*P1021395*/
	unsigned long save_irq_2;			/*P1020808*/
	struct hvr_base *base;
	struct hvr_rpl_device *hrdev;
	struct hvr_vol_device *hvdev;			/*P1020808*/
	struct hvr_dsm_rdev		*dsm_rdev;
	struct hvr_dsm_cluster		*dsm_cluster;	/*P1020808*/
	pid_t pid;					/*P1010538*/
	unsigned long long	mng_lba;		/*P1020808*/
	int			last_close;		/*P1020808*/
	int 			acc_status;		/*P1021082*/
	unsigned char		*bitmap_buf;		/*P1021109*/
/*P1021395 begin*/
	int			rdev_dsm_direct;
			/* NW障害等によりdsmのロックが獲得できない場合に、
			 * 強制的にDSMを書き換えてcloseに必要な処理を
			 * 実施する場合、1をセットする */
/*P1021395 end*/


	last_close = 0;					/*P1020808*/
	rdev_dsm_direct = 0;				/*P1021395*/
	pid = current->pid;				/*P1010538*/
	bitmap_buf = NULL;				/*P1021109*/
	base = hvr_get_hvr_base();

	hrdev = (struct hvr_rpl_device *)gd->private_data;
	if (hrdev == NULL) {
		return;
	}

	/* rpl_dev_lock(write) */
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];

	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq);	/*P1021395*/
	if (rc != 0) {
/*P1021395 begin*/
		/* 自ホストがon-priの擬似デバイスの場合は
		 * 強制モードでのロックを試みる。
		 * on-secの場合はロックは取らずに直接設定する */
		spin_lock_irqsave(&dsm_rdev->rpl_dev_lock.dsm_lock, save_irq_1);
		for (i = 0; i < HVR_MAX_HOSTS; i++) {
			if (strncmp(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].
					rdev_each_host[i].hostname,
				     base->self_host.hostname,
				     HVR_MAX_HOSTNAME) == 0) {
				if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].
						rdev_each_host[i].activity ==
						HVR_RPL_ACT_ONLINE_PRIMARY) {
					spin_unlock_irqrestore(&dsm_rdev->rpl_dev_lock.dsm_lock, save_irq_1);
					spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq);
					rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, 0);
					if (rc != 0){
						/* 強制でもエラーの場合は終了 */
						return;
					}
					spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq);
					spin_lock_irqsave(&dsm_rdev->rpl_dev_lock.dsm_lock, save_irq_1);
					break;
				} else if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].
						rdev_each_host[i].activity ==
						HVR_RPL_ACT_ONLINE_SECONDARY) {
					/* on-secでw_lockがエラーになった場合は
					 * openカウンタ、sync中の状態は戻す必要があるため
					 * DSMを直接書き換える */
					rdev_dsm_direct = 1;
					break;
				} else {
					/* on-pri,on-sec以外はありえない */
					spin_unlock_irqrestore(&dsm_rdev->rpl_dev_lock.dsm_lock, save_irq_1);
					spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq);
					return;
				}
			}
		}
		/* on-secでw_lockが取得できなかった場合は、直接DSMを設定するので
		 * dsm_lockを取得したままにし、リターンするときに解放する */
		if (rdev_dsm_direct != 1) {
			spin_unlock_irqrestore(&dsm_rdev->rpl_dev_lock.dsm_lock, save_irq_1);
		}
	}

/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
	/* 排他open中の場合は排他open状態を解除する */
	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].single_open_flag != 0) {
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].single_open_flag = 0;
		if (rdev_dsm_direct == 1) {				/*P1021395*/
			dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].		/*P1021395*/
				single_open_flag = 0;			/*P1021395*/
		}							/*P1021395*/
	}
/*P1021395 delet */
	/* オープン中カウントを減少する */
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (strncmp(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[i].hostname,
				base->self_host.hostname,
				HVR_MAX_HOSTNAME) == 0) {
			if (dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rdev_each_host[i].open_count > 0) { /*P1021418*/
				dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rdev_each_host[i].open_count--;
				if (rdev_dsm_direct == 1) {			/*P1021395*/
					dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].	/*P1021395*/
						rdev_each_host[i].open_count--; /*P1021395*/
				}						/*P1021395*/
			} else {					        /*P1021418*/
				pr_err("%s: Prevented open_count from going below zero. closed-by=%s(%d)\n", /*P1021418*/
					hrdev->devname, current->comm, current->pid);			     /*P1021418*/
			}					    /*P1021418*/
/*P1020808 begin*/
			/* 自ホストがon-priでopen_countが0になった場合は
			 * 最後のcloseであることを覚えておく */
			if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].	/*P1020800*/
				rdev_each_host[i].activity ==
					HVR_RPL_ACT_ONLINE_PRIMARY &&
			    dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].
				rdev_each_host[i].open_count == 0) {
				hrdev->last_close = HVR_RPL_LAST_CLOSE_ON; /*P1020840*/
			}
/*P1020808 end*/
			break;
		}
	}
	/*P1010538 begin */
	/* 自プロセスがsync実行中であればsync終了処理を行う */
	if (hrdev->rinfo.sync_start_pid == pid) {
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status == HVR_RPL_STATE_SYNCING) {
			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_status = HVR_RPL_STATE_STALE;
			if (rdev_dsm_direct == 1) {			/*P1021395*/
				dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].	/*P1021395*/
					rpl_status = HVR_RPL_STATE_STALE; /*P1021395*/
			}						/*P1021395*/
		}
		hrdev->rinfo.sync_cur_lba = 0;
		hrdev->rinfo.sync_func = 0;
		hrdev->rinfo.sync_start_pid = 0;

		/* vfreeはsleepするためspin_lockを解放した後に
		 * bitmap_bufを解放する。
		 */
		if (hrdev->rinfo.cmd_bitmap_buf != NULL) {		/*P1021109*/
			bitmap_buf = hrdev->rinfo.cmd_bitmap_buf;	/*P1021109*/
			hrdev->rinfo.cmd_bitmap_buf = NULL;		/*P1021109*/
		}
	}
/*P1021395 begin*/
	/* on-secでw_lockが取得できなかった場合は、以降の処理は必要ないため
	 * ロックを解除してbitmap_bufがある場合freeして終了する */
	if (rdev_dsm_direct == 1) {
		spin_unlock_irqrestore(&dsm_rdev->rpl_dev_lock.dsm_lock, save_irq_1);
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq);
		
		if (bitmap_buf != NULL) {
			vfree(bitmap_buf);
		}
		return;
	}
/*P1021395 end*/
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq);
	/*P1010538 end */

	if (bitmap_buf != NULL) {				/*P1021109*//*P1021146*/
		vfree(bitmap_buf);				/*P1021109*//*P1021146*/
	}							/*P1021109*//*P1021146*/

	/* rpl_dev_lock(write) update*/
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

/*P1021146 delete*/
		return;
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

/*P1021146 delete*/

	/* rpl_dev_lock(read) */			/*P1021193*/
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);	/*P1021193*/
	if (rc != 0) {					/*P1021193*/
		return;					/*P1021193*/
	}						/*P1021193*/

/*P1020808 begin*/
	spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq);
	if (hrdev->last_close == HVR_RPL_LAST_CLOSE_ON) {	/*P1020840*/
/*P1021082 begin*/
		/* 最終クローズでかつ、擬似デバイスのアクセス制御状態が
		 * disable以外の場合、dirty領域をクリアする
		 */
		/* 擬似デバイスのアクセス制御状態の取得 */
		if ((hrdev->cgpid >= 0) && (hrdev->cgpid < HVR_HAB_MAXCGPNUM)) {
			acc_status = hrdev->rdev_cfg_value.acc_status;
		} else {
			/* 擬似デバイスが制御グループに属していない場合は
			 * 擬似デバイスに設定されたアクセス制御状態を
			 * 参照するべきではないため、Read,Write可能を設定する */
			acc_status = HVR_ACC_STATUS_RW;
		}

		if ((acc_status != HVR_ACC_STATUS_DISABLE) &&	/*P1021125*/
		    (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status == HVR_RPL_STATE_SYNC) && /*P1021125*//*P1021193*/
		    (hrdev->self_blockade == HVR_RPL_UNBLOCKADE) &&	/*P1021193*/
		    (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade == HVR_RPL_UNBLOCKADE)) {	/*P1021193*/

			/* dirty_mng構造体を初期化する */	/*P1020837*/
			hvr_init_dirty_area_and_mng(hrdev);	/*P1020786*//*P1020837*//*P1020824*/

			hvdev = hvr_get_local_hvdev(hrdev);	/*P1020836*/
			spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq);
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);	/*P1021193*/

/*P1020836 begin*/
			dsm_cluster = &base->dsm_table->dsm_cluster;
			/* cluster_lock(read) */
			rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
			if (rc != 0) {
				return;
			}
			/* パーティションの開始セクタを取得する */
			spin_lock_irqsave(&hvdev->hvdev_lock, save_irq_2);
			mng_lba = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
					vdev_dsm[hvdev->dev_id].rplmng_lba;
			spin_unlock_irqrestore(&hvdev->hvdev_lock, save_irq_2);
			hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
/*P1020836 end*/
			/* 最終closeの延長のdirtyクリアは3秒で打ち切る */	/*P1021070*/
			rc = hvr_clear_rplmng_area_timeout(	/*P1021070*/
				hvdev,
				HVR_CLEAR_DIRTY,		/*P1021155*/
				mng_lba,			/*P1021070*/
				HVR_DIRTY_CLEAR_TO_MS);		/*P1021070*/

			spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq);
/*P1021193 begin*/
			hrdev->last_close = HVR_RPL_LAST_CLOSE_OFF;	/*P1020840*/
			complete(&hrdev->last_close_dirty_clear_wait);
			spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq);
		} else {
			hrdev->last_close = HVR_RPL_LAST_CLOSE_OFF;	/*P1020840*/
			complete(&hrdev->last_close_dirty_clear_wait);
			spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq);
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		}
/*P1021082 end*/
	} else {
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq);
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
/*P1021193 end*/
	}
/*P1020808 end*/
}
