/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1010119 rename file */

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

#include "hvr_base.h"
#include "hvr_macros.h"
#include "hvr_ioctl.h"
#include "hvr_replication_device.h"
#include "hvr_control_kern.h"
#include "hvr_transport.h"
#include "hvr_trace_data.h"		/*P1010118*/
#include "hvr_trace.h"			/*P1010118*/
#include "hvr_dsm.h"

/*P1010126 begin*/
/*# ****************************************************************************
モデル名、シリアル番号が一致し、かつデバイスの種別がパーティションの
登録済みhvdevの個数を返す

返り値
 モデル名、シリアル番号が一致し、かつデバイスの種別がパーティションの
 登録済みhvdevの個数

ロック
 必須条件:	無し
 確保解放:	cluster_lock(read)
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*******************************************************************************/
int hvr_get_alias_cnt_for_vdev(
		const char *model,
		const char *serial)
{
	int i;
	int cnt;
	int rc1;
	int rc2;
	struct hvr_base			*base;			/*P1010438*/
	struct hvr_dsm_cluster		*dsm_cluster;		/*P1010438*/
	int rc;							/*P1010438*/
	struct hvr_t_get_alias_cnt_for_vdev	trc_data;	/*P1010438*/

	memset((void *)&trc_data, 0, sizeof(trc_data));		/*P1010438*/
	cnt = 0;

/*P1010438 begin */
	/* cluster_lock(read) */
	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, 
			    HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		trc_data.line_num = __LINE__;
		trc_data.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_GET_ALIAS_CNT_FOR_VDEV,
			&trc_data, sizeof(trc_data));
		return -1;
	}

	for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
		if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_ids[i] ==
			HVR_DEV_ID_IN_USE) {
			rc1 = strncmp(dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
					vdev_dsm[i].model_name,
					model, 
					HVR_MAX_MODELNANE);
			rc2 = strncmp(dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
					vdev_dsm[i].serial_number,
					serial, 
					HVR_MAX_VOLUME_ID);
			/* モデル名、シリアル番号が一致し、かつ
			 * パーティションへのエイリアスの場合、+1する
			 */
			if ((rc1 == 0) && (rc2 == 0) &&
			    (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
					vdev_dsm[i].device_type ==
			    	HVR_DEVICE_TYPE_PARTITION)) {
				cnt = cnt + 1;
			}
		} else {
			continue;
		}
	}
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
/*P1010438 end */

	return cnt;
}
/*P1010126 end*/
/*P1010438 begin*/ 
/*# ****************************************************************************
エイリアスが定義されたボリュームを共有仮想メモリ、
およびhvr_dev_registry構造体に登録する

返り値
  0:		正常終了
 -1:		エラー終了

ロック
 必須条件:	cluster_lock					*P1020848*
 確保解放:	無し
 解放確保:	base_lock
 確保のみ:	無し
 解放のみ:	無し

特記事項
 すべての定義の登録、削除が終わった後にDSMをupdateするので、	*P1020848*
 本関数内ではcluster_localを参照する				*P1020848*
*******************************************************************************/
int hvr_set_dsm(enum hvr_vol_type type,
		const char *model,
		const char *serial,
		const int  partition,
		const char *alias)
{
	int i;
	int rc;
	unsigned long int irq;
	struct hvr_base *base;
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_dsm_cluster_entry	*cluster_local;
	int vdev_id;
	struct hvr_t_set_vdev_enter	trc_data1;
	struct hvr_t_set_vdev_ret	trc_data2;
	struct hvr_t_set_vdev_err	trc_data3;


	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	memset((void *)&trc_data3, 0, sizeof(trc_data3));
	
	/* トレース保存 */
	trc_data1.line_num = __LINE__;
	trc_data1.type = type;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_SET_VDEV_ENTER,
		&trc_data1, sizeof(trc_data1));

	vdev_id = -1;
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
	dsm_cluster = &base->dsm_table->dsm_cluster;
	cluster_local = &dsm_cluster->cluster[HVR_DSM_MEM_LOCAL];

	spin_unlock_irqrestore(&base->base_lock, irq);
	
/*P1020848 delete*/
	/* 指定されたmodel,serial,partitonが一致するものは
	   割り当て済みのvdev_idを使用する */
	for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
/*P1020848 begin*/
		if (strncmp(model,
			    cluster_local->vdev_dsm[i].model_name,
			    HVR_MAX_MODELNANE) == 0 &&
		    strncmp(serial,
			    cluster_local->vdev_dsm[i].serial_number,
			    HVR_MAX_VOLUME_ID + 1) == 0 &&
		    cluster_local->vdev_dsm[i].partition == partition) {
/*P1020848 end*/
			vdev_id = cluster_local->vdev_dsm[i].vdev_id;
			break;
		}
	}
	
	if (vdev_id == -1) {
		/* 空いているvdev_idを探す。*/
		for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
			if (cluster_local->vdev_ids[i] == HVR_DEV_ID_IN_UNUSE) { /*P1020848*/
				cluster_local->vdev_dsm[i].vdev_id = i;
				vdev_id = i;
				break;
			}
		}
	}
	
	/* 空きがなかった場合はエラー */
	if (vdev_id == -1) {
		trc_data3.line_num = __LINE__;
		trc_data3.vdev_id = vdev_id;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_SET_VDEV_ERR,
			&trc_data3, sizeof(trc_data3));
		return -1;
	} else {
		/* 自身のローカル面を更新 */
		cluster_local->vdev_ids[vdev_id] = HVR_DEV_ID_IN_USE;
		cluster_local->current_vdev_id = vdev_id;
		
		strncpy(cluster_local->vdev_dsm[vdev_id].alias, 
			alias, 
			HVR_MAX_ALIASNAME);
		
		if (partition > 0) {
			cluster_local->vdev_dsm[vdev_id].device_type =
				HVR_DEVICE_TYPE_PARTITION;
		} else {
			cluster_local->vdev_dsm[vdev_id].device_type =
				HVR_DEVICE_TYPE_VOLUME;
		}
		
		cluster_local->vdev_dsm[vdev_id].partition =
			partition;
		strncpy(cluster_local->vdev_dsm[vdev_id].serial_number,
			serial,
			HVR_MAX_VOLUME_ID + 1);
		cluster_local->vdev_dsm[vdev_id].
			serial_number[HVR_MAX_VOLUME_ID] = '\0';

		strncpy(cluster_local->vdev_dsm[vdev_id].model_name,
			model,
			HVR_MAX_MODELNANE);
		cluster_local->vdev_dsm[vdev_id].
			model_name[HVR_MAX_MODELNANE] = '\0';		
		if (type == HVR_VOL_TYPE_LOCAL) {
			/* 接続しているホスト名(自ホストのホスト名)を設定 */
			strncpy(cluster_local->vdev_dsm[vdev_id].host_name,
				base->self_host.hostname,
				HVR_MAX_HOSTNAME);
			cluster_local->vdev_dsm[vdev_id].
				host_name[HVR_MAX_HOSTNAME] = '\0';
		}
	}

/*P1020848 delete*/
	
	trc_data2.line_num = __LINE__;
	trc_data2.vdev_id = vdev_id;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_SET_VDEV_RET,
		&trc_data2, sizeof(trc_data2));

	return 0;

}
/*P1010438 end*/ 

/*P1020848 begin*/ 
/*# ****************************************************************************
指定されたエイリアス定義が保存済みの定義と重複しているかチェックする

返り値
  0:		正常終了
  RC_SET_VOL_CONFLICT:	model,volume_id,partitionが全て同じ指定の行がある
  RC_SET_PART_CONFLICT:	model,volume_idが同じ指定、
  					かつpartitionが"-"と1～128の両方の行がある
  RC_SET_NAME_CONFLICT:	aliasが同じ指定の行がある

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
int hvr_save_setalias_data_equal_check(
	struct hvr_vol_setalias_arg *seta_arg)
{
	struct hvr_base *base;
	struct hvr_vol_setalias_entry	*save_alias_ent;
	struct hvr_vol_setalias_entry	*save_alias_ent_end;
	
	base = hvr_get_hvr_base();
	
	list_for_each_entry_safe(save_alias_ent, save_alias_ent_end,
		 &base->cluster.alias_list_head, alias_list) {
		
		/* model,volume_idが同じ指定 */
		if (strncmp(save_alias_ent->model,
			seta_arg->model, HVR_MAX_MODELNANE) == 0 &&
		    strncmp(save_alias_ent->volume_id, 
			seta_arg->volume_id, HVR_MAX_VOLUME_ID) == 0) {
			
			/* model,volume_id,partitionが全て同じ指定の行がある場合はエラー */
			if(save_alias_ent->partition == seta_arg->partition) {
				return (RC_SET_VOL_CONFLICT);
			}
		
			/* リスト内のpartitionが"-"(-1)で、
			 * 指定したpartitionが"1～128"の場合はエラー*/
			if (save_alias_ent->partition == -1) {
				if (seta_arg->partition >= HVR_MIN_PARTITION &&
				    seta_arg->partition <= HVR_MAX_PARTITION) {
				    	return (RC_SET_PARTITION);
				}
			}
			
			/* リスト内のpartitionが"1～128"で、
			 * 指定したpartitionが"-"(-1)の場合はエラー */
			if (save_alias_ent->partition >= HVR_MIN_PARTITION &&
			    save_alias_ent->partition <= HVR_MAX_PARTITION) {
				if (seta_arg->partition == -1) {
					return (RC_SET_PARTITION);
				}
			}
		}
		
		/* aliasが同じ指定の行がある場合はエラー */
		if (strncmp(save_alias_ent->alias, 
			seta_arg->alias, HVR_MAX_ALIASNAME) == 0) {
			return (RC_SET_ALIAS_CONFLICT);
		}
	}
	
	return 0;
}

/*# ****************************************************************************
定義ファイルで指定したaliasのボリュームで擬似デバイスを構成済みかチェックする

返り値
  0:		擬似デバイスは構成されていない
 -1:		擬似デバイスは構成済み
 -EFAULT:	rpl_dev_lockの確保失敗

ロック
 必須条件:	cluster_lock
 確保解放:	rpl_dev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
int hvr_setalias_rdev_cfg_check(
	char *alias)
{
	int i;
	int j;
	int rc;
	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	
	rc = 0;
	base = hvr_get_hvr_base();
	
	for (i = 0; i < HVR_MAX_RPL_DEV; i++) {
		dsm_rdev = &base->dsm_table->dsm_rdev[i];
		/* rpl_dev_lock(read) */
		rc = hvr_dsm_r_lock(
			&dsm_rdev->rpl_dev_lock,
			HVR_R_LOCK_TIMEOUT, 0);
		if (rc != 0) {
			return (-EFAULT);
		}
		/* rpl_countが0の場合は、この配列を使用していないため、
		 * 次の擬似デバイスのチェックを行う */
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count == 0) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			continue;
		}
		for (j = 0; j < HVR_RPL_MAX_DEV; j++) {
			rc = strncmp(
				dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].
					rpl_host_vol_alias[j].alias,
				alias,
				HVR_MAX_ALIASNAME);
			if (rc == 0) {
				hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
				return -1;
			}
		}
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
	}
	
	return 0;
}


/*# ****************************************************************************
指定したmodel,volume_id,partitionの組み合わせの定義が
仮想共有メモリで別のaliasで存在するかチェックする

返り値
  0:		正常終了
 -1:		エラー終了

ロック
 必須条件:	cluster_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 すべての定義の登録、削除が終わった後にDSMをupdateするので、
 本関数内ではcluster_localを参照する
*******************************************************************************/
int hvr_setalias_other_alias_check(
	struct hvr_vol_setalias_entry *save_alias_ent,
	char *other_alias)
{
	int i;
	struct hvr_base			*base;
	struct hvr_dsm_cluster		*dsm_cluster;
	struct hvr_dsm_cluster_entry	*cluster_local;
	
	base = hvr_get_hvr_base();
	cluster_local = &base->dsm_table->dsm_cluster.cluster[HVR_DSM_MEM_LOCAL];
	
	for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
		if (cluster_local->vdev_ids[i] ==
				HVR_DEV_ID_IN_UNUSE) {
			continue;
		}
		
		/* model,volume_id,partitionがすべて一致し、別のaliasで存在する場合はエラー */
		if (strncmp(cluster_local->vdev_dsm[i].model_name,
			save_alias_ent->model,
			HVR_MAX_MODELNANE) == 0 &&
		    strncmp(cluster_local->vdev_dsm[i].serial_number,
			save_alias_ent->volume_id,
			HVR_MAX_VOLUME_ID) == 0 &&
		    cluster_local->vdev_dsm[i].partition ==
			save_alias_ent->partition &&
		    strncmp(cluster_local->vdev_dsm[i].alias,
			save_alias_ent->alias,
			HVR_MAX_ALIASNAME) != 0) {
			strncpy(other_alias, cluster_local->vdev_dsm[i].alias,
				HVR_MAX_ALIASNAME + 1);
			
			return -1;
		}
	}
	
	return 0;
}

/*# ****************************************************************************
指定された定義の保存領域を解放する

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
void hvr_setalias_entry_free(void)
{
	struct hvr_base *base;
	struct hvr_vol_setalias_entry	*alias_ent;
	struct hvr_vol_setalias_entry	*alias_ent_end;
	
	
	base = hvr_get_hvr_base();

	list_for_each_entry_safe(
		alias_ent, alias_ent_end, 
		&base->cluster.alias_list_head,
		alias_list) {
		
		list_del_init(&alias_ent->alias_list);
		kfree(alias_ent);
	
	}
}

/*P1021245 begin*/
/*# ****************************************************************************
dsm_clusterの情報からhvrdlが管理するhvr_nvme_device構造体を更新する

返り値
  0:		正常終了
  RC_ENOMEM:	メモリ不足
  RC_ENOENT:	未使用エントリ無

ロック
 必須条件:	reg_lock, cluster_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

*******************************************************************************/
int hvr_setalias_update_ndev_reg(struct hvr_dsm_cluster_entry *cluster_entry)
{
	int			reg_index;
	int			dsm_index;
	int			match_flg;
	struct hvr_nvme_device*	hndev;


	/* hvr_ndev_regsのhndevのvolume_idと一致するエントリが
	 * dsm_clusterに存在しなければ、当該hndevを削除する
	 */
	for (reg_index = 0; reg_index < HVR_MAX_DEVICE; reg_index++) {
		hndev = hvr_dev_reg.hvr_ndev_regs[reg_index];

		if (hndev == NULL) {
			continue;
		}

		/* hndevのvolume_idと一致するエントリがdsm_clusterに存在するか */
		match_flg = 0;
		for (dsm_index = 0; dsm_index < HVR_MAX_VOL_DEV; dsm_index++) {
			if (cluster_entry->vdev_ids[dsm_index] ==
				HVR_DEV_ID_IN_UNUSE) {
				continue;
			}

			if (strncmp(hndev->serial_number,
				cluster_entry->vdev_dsm[dsm_index].serial_number,
				HVR_MAX_VOLUME_ID) == 0) {
				/* 一致するエントリが存在した */
				match_flg = 1;
				break;
			}
		}

		if (match_flg == 0) {
			/* dsm_clusterにvolume_idが一致するエントリ存在が
			 * 存在しないため、当該hndevを削除する
			 */
			hvr_dev_reg.hvr_ndev_regs[reg_index] = NULL;
			kfree(hndev);
			hvr_dev_reg.ndev_cnt--;
		}
	}

	/* dsm_clusterのエントリのvolume_idと一致するhndevが
	 * hvr_ndev_regsに存在しなければ、新規にhndevを作成して登録する
	 */
	for (dsm_index = 0; dsm_index < HVR_MAX_VOL_DEV; dsm_index++) {
		if (cluster_entry->vdev_ids[dsm_index] ==
			HVR_DEV_ID_IN_UNUSE) {
			continue;
		}

		/* dsm_clusterのエントリのvolume_idと一致する
		 * hndevがhvr_ndev_regsに存在するか
		 */
		match_flg = 0;
		for (reg_index = 0; reg_index < HVR_MAX_DEVICE; reg_index++) {
			hndev = hvr_dev_reg.hvr_ndev_regs[reg_index];

			if (hndev == NULL) {
				continue;
			}

			if (strncmp(hndev->serial_number,
				cluster_entry->vdev_dsm[dsm_index].serial_number,
				HVR_MAX_VOLUME_ID) == 0) {
				/* 一致するhndevが存在した */
				match_flg = 1;
				break;
			}
		}

		if (match_flg == 0) {
			/* hvr_ndev_regsにvolume_idが一致するエントリ存在が
			 * 存在しないため、新規にhndevを作成して登録する
			 */
			/* 未使用のエントリを検索する */
			for (reg_index = 0; reg_index < HVR_MAX_DEVICE; reg_index++) {
				hndev = hvr_dev_reg.hvr_ndev_regs[reg_index];

				if (hndev == NULL) {
					break;
				}
			}

			/* 未使用エントリが見つからなければエラー */			/*P1021345*/
			if (reg_index == HVR_MAX_DEVICE) {
				return RC_ENOENT;					/*P1021345*/
			}

			hndev = kzalloc(sizeof(struct hvr_nvme_device), GFP_KERNEL);
			if (hndev == NULL) {
				return RC_ENOMEM;
			}

			strncpy(hndev->serial_number, 
				cluster_entry->vdev_dsm[dsm_index].serial_number,
				HVR_MAX_VOLUME_ID + 1);
			
			INIT_LIST_HEAD(&hndev->reset_entry);
			init_completion(&hndev->reset_pre_wait);
			init_completion(&hndev->reset_comp_wait);
			INIT_WORK(&hndev->prepare_reset_work, hvr_prepare_and_queue_nvme_ctrl_reset_work);
			INIT_WORK(&hndev->perform_reset_work, hvr_nvme_ctrl_reset_work);
			spin_lock_init(&hndev->hndev_lock);

			hvr_dev_reg.hvr_ndev_regs[reg_index] = hndev;
			hvr_dev_reg.ndev_cnt++;
		}
	}

#if 0
/* デバッグコード
 * hvr_dev_reg.hvr_ndev_regsの有効エントリのメンバをすべて表示
 */
pr_err("ndev_dbg: hvr_dev_reg.ndev_cnt=%d\n", hvr_dev_reg.ndev_cnt);
for (reg_index = 0; reg_index < HVR_MAX_DEVICE; reg_index++) {
	hndev = hvr_dev_reg.hvr_ndev_regs[reg_index];

	if (hndev == NULL) {
		continue;
	}

	pr_err("ndev_dbg: reg_index=%d, hndev->serial_number=%s, hndev->sysfspath=%s\n",
		reg_index, hndev->serial_number, hndev->sysfspath);
	pr_err("ndev_dbg: hrdevs 0=%x, 1=%x, 2=%x, 3=%x, 4=%x, 5=%x, 6=%x, 7=%x\n",
		hndev->hrdevs[0], hndev->hrdevs[1], hndev->hrdevs[2], hndev->hrdevs[3], 
		hndev->hrdevs[4], hndev->hrdevs[5], hndev->hrdevs[6], hndev->hrdevs[7]);
}
#endif

	return 0;
}
/*P1021245 end*/

/*# ****************************************************************************
指定されたエイリアス定義が登録可能かチェックし、
共有仮想メモリ、およびhvr_dev_registry構造体に登録する

返り値
  0:		正常終了
 -1:		エラー終了

ロック
 必須条件:	cluster_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 すべての定義の登録、削除が終わった後にDSMをupdateするので、
 本関数内ではcluster_localを参照する
*******************************************************************************/
int hvr_setalias_check_and_update(struct hvr_dsm_cluster *dsm_cluster, int *err_lineno) /*P1020875*/
{
	int	i, j;
	int	rc;
	int	line_num;
	int	retcode;
	char	other_alias[HVR_MAX_ALIASNAME + 1];
	unsigned long	irq;
	
	int	alias_match;
	int	model_vol_same_count;
	
	struct	hvr_base *base;
	struct	hvr_dsm_cluster_entry	*cluster_local;
	struct	hvr_vol_setalias_entry	*alias_ent;
	struct	hvr_vol_setalias_entry	*alias_ent_end;
	struct hvr_vol_device		*hvdev;
	
	struct hvr_t_ioctl_vol_set_update	trc_data1;
	
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));

	base = hvr_get_hvr_base();
	cluster_local = &dsm_cluster->cluster[HVR_DSM_MEM_LOCAL];
	
	list_for_each_entry_safe(
		alias_ent, alias_ent_end, 
		&base->cluster.alias_list_head,
		alias_list) {
		
		alias_match = 0;
		
		/* 指定したaliasがDSMメモリ上に存在するか */
		for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
			if (cluster_local->vdev_ids[i] ==
				HVR_DEV_ID_IN_UNUSE) {
				continue;
			}

			if (strncmp(cluster_local->vdev_dsm[i].alias,
				alias_ent->alias,
				HVR_MAX_ALIASNAME) == 0) {
				/* 一致した場合 */
				alias_match = 1;
				break;
			}
		}
		
		/* 指定したaliasがメモリ上に存在した場合 */
		if (alias_match == 1) {
			/* model,volume_id,partitionすべてが一致するか */
			if (strncmp(cluster_local->vdev_dsm[i].model_name,
				alias_ent->model,
				HVR_MAX_MODELNANE) == 0 &&
			    strncmp(cluster_local->vdev_dsm[i].serial_number,
				alias_ent->volume_id,
				HVR_MAX_VOLUME_ID) == 0 &&
			    cluster_local->vdev_dsm[i].partition == 
				alias_ent->partition) {
				/* 一致。変更なし */
				/* 次のチェックを行う */
				continue;
			}
			
			/* 定義ファイルで指定したaliasのボリュームで、
			 * 擬似デバイスを構成済みか */
			rc = hvr_setalias_rdev_cfg_check(
				alias_ent->alias);
			
			if (rc != 0){
				/* 構成済み エラー */
				retcode  = RC_SET_CFG;
				line_num = __LINE__;
				goto err;
			}
			
			/* 指定したmodel,volume_id,partitionの組み合わせの
			 * 定義がメモリで別のaliasで存在するか */
			rc = hvr_setalias_other_alias_check(
				alias_ent, other_alias);
			if (rc != 0){
				/* 存在したらエラー */
				retcode  = RC_SET_OTHER_ALIAS;
				line_num = __LINE__;
				goto err;
			}
			
			/* 同じmodel,volume_idの組み合わせで
			 * partitionの種別が別のものがあるか */
			model_vol_same_count = 0;
			for (j = 0; j < HVR_MAX_VOL_DEV; j++) {
				if (cluster_local->vdev_ids[j] ==
					HVR_DEV_ID_IN_UNUSE) {
					continue;
				}

				if (strncmp(cluster_local->vdev_dsm[j].model_name,
					alias_ent->model,
					HVR_MAX_MODELNANE) == 0 &&
				    strncmp(cluster_local->vdev_dsm[j].serial_number,
					alias_ent->volume_id,
					HVR_MAX_VOLUME_ID) == 0) {
					
					/* partitonの種別が異なる */
					if ((alias_ent->partition == -1 &&
					     cluster_local->vdev_dsm[j].partition != -1) || 
					    (alias_ent->partition >= 1 &&
					     cluster_local->vdev_dsm[j].partition == -1)) {
					
						/* エラー */
						retcode  = RC_SET_PARTITION;
						line_num = __LINE__;
						goto err;
					 }
					/* 同じpartition種別の定義をカウント */
					model_vol_same_count++;
				}
			}
				
			/* 同じmodel,volume_idの組み合わせの定義の数 */
			if (alias_ent->partition == -1) {
				if (model_vol_same_count == 1){
					/* ありえないパターン */
					/* model,volume_id,partitionが、
					 * すべてが一致するかの判定ではじかれる */
					/* 構成変更 */
					/* DSMを書き換える */
					rc = hvr_set_dsm(alias_ent->device_type,
						alias_ent->model,
						alias_ent->volume_id,
						alias_ent->partition,
						alias_ent->alias);
					if (rc != 0) {
						retcode  = RC_SET_UPDATE;
						line_num = __LINE__;
						goto err;
					}
					continue;
				}
				
				if(model_vol_same_count > 1){
					/* エラー */
					retcode  = RC_SET_PART_COUNT;
					line_num = __LINE__;
					goto err;
				}
			} else if (alias_ent->partition >= HVR_MIN_PARTITION &&	/*P1020869*/
				   alias_ent->partition <= HVR_MAX_PARTITION) {
				if (model_vol_same_count <= HVR_MAX_PART_PER_DEV){
					/* 構成変更 */
					/* DSMを書き換える */
					rc = hvr_set_dsm(alias_ent->device_type,
						alias_ent->model,
						alias_ent->volume_id,
						alias_ent->partition,
						alias_ent->alias);
					if (rc != 0) {
						retcode  = RC_SET_UPDATE;
						line_num = __LINE__;
						goto err;
					}
					continue;
				}
			
				if(model_vol_same_count > HVR_MAX_PART_PER_DEV){
					/* エラー */
					retcode  = RC_SET_PART_COUNT;
					line_num = __LINE__;
					goto err;
				}
/*P1020869 begin*/
			} else {
				/* partitionに指定された値が"-"でもなく
				 * 1～128の範囲でもない場合はエラー
				 * ※コマンド側でpartitionの範囲チェックを
				 *   行っているので、ここに入ることはない
				 */
				retcode  = RC_SET_PARTITION_INVALID;
				line_num = __LINE__;
				goto err;
			}
/*P1020869 end*/
		} else {
			/* 指定したaliasがメモリ上に存在しない場合 */
			/* 指定したmodel,volume_id,partitionの組み合わせの
			 * 定義がメモリで別のaliasで存在するか */
			rc = hvr_setalias_other_alias_check(
				alias_ent, other_alias);

			if (rc != 0){
				/* 存在する */
				/* 指定したmodel,volume_id,partitionの組み合わせで、
				 * 別のaliasで擬似デバイスが構成済みか*/
				rc = hvr_setalias_rdev_cfg_check(
					other_alias);
				if(rc != 0){
					/* 構成済みのためエラー*/
					retcode  = RC_SET_CFG;
					line_num = __LINE__;
					goto err;
				}
				
				/* 構成済みではない場合は、aliasの変更 */
				for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
					if (strncmp(other_alias,
						    cluster_local->vdev_dsm[i].alias,
						    HVR_MAX_ALIASNAME) == 0) {
						strncpy(cluster_local->vdev_dsm[i].alias,
							alias_ent->alias,
							HVR_MAX_ALIASNAME);
						cluster_local->vdev_dsm[i].alias[HVR_MAX_ALIASNAME] = '\0';
						break;
					}
				}
				/* hvdevを更新する */
				/* hdev構造体が作成済みではない場合は終了 */
				spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
				hvdev = hvr_dev_reg.hvr_vdev_regs[i];
				spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
				if (hvdev != NULL) {
					spin_lock_irqsave(&(hvdev->hvdev_lock), irq);
					strncpy(hvdev->alias,
						alias_ent->alias,
						HVR_MAX_ALIASNAME);
					hvdev->alias[HVR_MAX_ALIASNAME] = '\0';
					spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
				}
				continue;
			}

			/* 同じmodel,volume_idの組み合わせで
			 * partitionの種別が別のものがあるか */
			model_vol_same_count = 0;
			for (j = 0; j < HVR_MAX_VOL_DEV; j++) {
				if (cluster_local->vdev_ids[j] ==
					HVR_DEV_ID_IN_UNUSE) {
					continue;
				}
				if (strncmp(cluster_local->vdev_dsm[j].model_name,
					alias_ent->model,
					HVR_MAX_MODELNANE) == 0 &&
				    strncmp(cluster_local->vdev_dsm[j].serial_number,
					alias_ent->volume_id,
					HVR_MAX_VOLUME_ID) == 0) {
					
					/* partitonの種別が異なる */
					if ((alias_ent->partition == -1 &&
					     cluster_local->vdev_dsm[j].partition != -1) || 
					    (alias_ent->partition >= 1 &&
					     cluster_local->vdev_dsm[j].partition == -1)) {
					
						/* エラー */
						retcode  = RC_SET_PARTITION;
						line_num = __LINE__;
						goto err;
					 }
					/* 同じpartition種別の定義をカウント */
					model_vol_same_count++;
				}
			}
				
			/* 同じmodel,volume_idの組み合わせの定義の数をチェック */
			/* EBS構成の場合 */
			if (alias_ent->partition == -1) {
				/* すでに1つある場合 */
				if(model_vol_same_count >= 1){
					/* ありえないパターン */
					/* コマンド側でエラーにする */
					/* エラー */
					retcode  = RC_SET_PART_COUNT;
					line_num = __LINE__;
					goto err;
				} else {
					/* 構成変更 または 新規追加 */
					/* DSMを書き換える */
					rc = hvr_set_dsm(alias_ent->device_type,
						alias_ent->model,
						alias_ent->volume_id,
						alias_ent->partition,
						alias_ent->alias);
					if (rc != 0) {
						retcode  = RC_SET_UPDATE;
						line_num = __LINE__;
						goto err;
					}
					continue;
				}
			/* パーティション構成の場合 */
			} else if (alias_ent->partition >= HVR_MIN_PARTITION &&	/*P1020869*/
				   alias_ent->partition <= HVR_MAX_PARTITION) {
			    	/* すでに8個以上ある場合 */
				if(model_vol_same_count >= HVR_MAX_PART_PER_DEV){
					/* ありえないパターン */
					/* コマンド側でエラーにする */
					/* エラー */
					retcode  = RC_SET_PART_COUNT;
					line_num = __LINE__;
					goto err;
				} else {
					/* 構成変更 または 新規追加 */
					/* DSMを書き換える */
					rc = hvr_set_dsm(alias_ent->device_type,
						alias_ent->model,
						alias_ent->volume_id,
						alias_ent->partition,
						alias_ent->alias);
					if (rc != 0) {
						retcode  = RC_SET_UPDATE;
						line_num = __LINE__;
						goto err;
					}
					continue;
				}
/*P1020869 begin*/
			} else {
				/* partitionに指定された値が"-"でもなく
				 * 1～128の範囲でもない場合はエラー
				 * ※コマンド側でpartitionの範囲チェックを
				 *   行っているので、ここに入ることはない
				 */
				retcode  = RC_SET_PARTITION_INVALID;
				line_num = __LINE__;
				goto err;
			}
/*P1020869 end*/
		}
	}
	
	trc_data1.line_num = __LINE__;
	trc_data1.rc = 0;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_VOL_SET_UPDATE,
		&trc_data1, sizeof(trc_data1));

	return 0;

err:
	*err_lineno = alias_ent->lineno;				/*P1020875*/
	trc_data1.line_num = line_num;					/*P1021245*/
	trc_data1.rc = retcode;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_VOL_SET_UPDATE,	/*P1021245*/
		&trc_data1, sizeof(trc_data1));
	return(retcode);

}

/*# ****************************************************************************
登録されている定義が削除対象かチェックして、削除する

返り値
  0:		正常終了
 -1:		エラー終了

ロック
 必須条件:	cluster_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 すべての定義の登録、削除が終わった後にDSMをupdateするので、
 本関数内ではcluster_localを参照する
*******************************************************************************/
int hvr_setalias_delete(struct hvr_dsm_cluster *dsm_cluster, char *err_alias) /*P1020875*/
{
	int	i;
	int	rc;
	int	retcode;
	int	line_num;
	int	dsm_match;
	unsigned int irq;
	
	struct hvr_base *base;
	struct hvr_vol_device		*hvdev;
	struct hvr_dsm_cluster_entry	*cluster_local;
	struct hvr_vol_setalias_entry	*alias_ent;
	struct hvr_vol_setalias_entry	*alias_ent_end;

	struct hvr_t_ioctl_vol_set_delete	trc_data1;
	

	memset((void *)&trc_data1, 0, sizeof(trc_data1));

	base = hvr_get_hvr_base();
	cluster_local = &dsm_cluster->cluster[HVR_DSM_MEM_LOCAL];

	for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
		dsm_match = 0;
		if (cluster_local->vdev_ids[i] == HVR_DEV_ID_IN_UNUSE) {
			/* 使用していない場合は次のDSMへ */
			continue;
		}
		list_for_each_entry_safe(
				alias_ent, alias_ent_end, 
				&base->cluster.alias_list_head,
				alias_list) {
			/* alias変更以外の場合はDSM,hvdevを作り直すため、*P1020861*
			 * model_name,volume_id,partitionが一致する	 *P1020861*
			 * DSM場合は、削除しない。			 *P1020861*/
			if (strncmp(cluster_local->vdev_dsm[i].model_name, /*P1020861*/
				alias_ent->model,
				HVR_MAX_MODELNANE) == 0 &&
			    strncmp(cluster_local->vdev_dsm[i].serial_number,
				alias_ent->volume_id,
				HVR_MAX_VOLUME_ID) == 0 &&
			    cluster_local->vdev_dsm[i].partition == 
				alias_ent->partition) {
				dsm_match = 1;
				break;
			}
		}
		/* 一致したDSMは残すので、次のDSMをチェックする */
		if (dsm_match == 1) {
			continue;
		}
		
		/* 一致するものがなかった場合は、そのaliasで
		   擬似デバイスが構成されているかチェック */
		rc = hvr_setalias_rdev_cfg_check(
			cluster_local->vdev_dsm[i].alias);
		if (rc != 0) {
			retcode  = RC_SET_DEL_ERR;
			strncpy(err_alias, 				/*P1020875*/
				cluster_local->vdev_dsm[i].alias,	/*P1020875*/
				HVR_MAX_ALIASNAME + 1); 		/*P1020875*/
			line_num = __LINE__;
			goto err1;
		}

		/* DSMから情報を削除 */
		cluster_local->vdev_ids[i] = HVR_DEV_ID_IN_UNUSE;
		memset(&(cluster_local->vdev_dsm[i]),
			0,
			sizeof(struct hvr_vdev_dsm));

		/* hvdev構造体を削除 */
		spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
		hvdev = hvr_dev_reg.hvr_vdev_regs[i];
		if (hvdev != NULL) {
			if (hvdev->rplmng != NULL) {
				kfree(hvdev->rplmng);
			}
			hvr_dev_reg.hvr_vdev_regs[i] = NULL;
			kfree(hvdev);
		}
		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
	
		trc_data1.line_num = __LINE__;
		trc_data1.vdev_id = i;
		trc_data1.rc = 0;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_VOL_SET_DELETE,
			&trc_data1, sizeof(trc_data1));
	}							/*P1020860*/

	return(0);
	
err1:
	trc_data1.vdev_id = i;
	trc_data1.rc = retcode;
	trc_data1.line_num = line_num;				/*P1021245*/
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_VOL_SET_DELETE,	/*P1021245*/
		&trc_data1, sizeof(trc_data1));

	return(retcode);
}
/*P1020848 end*/ 
/*P1021323 delete */

/*# ****************************************************************************
指定されたVOLのモデル、シリアル番号、パーティション番号をhvdevに設定する。

返り値
  0:		正常終了
 -EFAULT:	ユーザバッファにアクセスできない
 -EBUSY:	1デバイスに登録できるエイリアスの上限を超えている

ロック
 必須条件:	無し
 確保解放:	hvdev_lock、reg_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ioctlの実行結果は、karg->rcにより判定すること

*******************************************************************************/
int hvr_ioctl_setalias(
	void __user * arg)			/* i  : ioctlの引数(ユーザ空間) */
{
	int rc;					/* 呼び出した関数の戻り値 */
	unsigned long save_irq;			/* IRQ */ /*P1020785*/
	int line_num;					/*P1020848*/
	int i;						/*P1020848*/
	int err_lineno;					/*P1020875*/

	struct hvr_base *base;			/* base構造体 */
	struct hvr_vol_setalias_arg *uarg;	/* ユーザから渡されたコマンド引数のユーザ空間のアドレス */
	struct hvr_vol_setalias_arg seta_arg;	/* ユーザから渡されたコマンド引数 */
	struct hvr_vol_device *vdev_ptr;
	struct hvr_dsm_cluster *dsm_cluster;			/*P1010477*/

/*P1010119 begin*/
	struct hvr_t_ioctl_vol_enter	trc_data1;
	struct hvr_t_ioctl_vol_cpy_err	trc_data2;
	struct hvr_t_ioctl_vol_ret	trc_data4;
/*P1010119 end*/
	struct hvr_t_ioctl_vol_cluster_stat_err	trc_data5;	/*P1010477*/
	struct hvr_t_ioctl_vol_conn_stat_err	trc_data6;	/*P1020785*/
	
/*P1020848 begin*/
	struct hvr_vol_setalias_entry	*alias_entry;
	struct hvr_connection	*conn;
	struct hvr_host		*host;
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;
/*P1020848 end*/
	char	err_alias[HVR_MAX_ALIASNAME + 1];		/*P1020875*/
	enum hvr_cluster_stat	save_clst_stat;			/*P1021411*/
	
	
	rc = 0;
	vdev_ptr = NULL;

	uarg = (struct hvr_vol_setalias_arg *)arg;
	base = hvr_get_hvr_base();

/*P1010118 begin*/
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_IOCTL_VOL_ENTER,				/*P1010119*/
		&trc_data1, sizeof(trc_data1));
/*P1010118 end*/

	rc = copy_from_user(&seta_arg, uarg, sizeof(seta_arg));
	if (rc != 0) {
/*P1010118 begin*/
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_IOCTL_VOL_CPY_ERR,		/*P1010119*/
			&trc_data2, sizeof(trc_data2));
/*P1010118 end*/
		return (-EFAULT);
	}

/*P1010477 begin*/
	/* cluster_lock(read) */
	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, 
			    HVR_R_LOCK_TIMEOUT, 0);
	
	if (rc != 0) {
		/* DSMロック確保失敗 */
		seta_arg.rc = RC_DSM_ERR;
		memset((void *)&trc_data4, 0, sizeof(trc_data4));
		trc_data4.cmd = 0;
		trc_data4.arg_rc = RC_DSM_ERR;
		trc_data4.type = seta_arg.type;
		trc_data4.line_num = __LINE__;
		trc_data4.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_VOL_RET,
			&trc_data4, sizeof(trc_data4));
		
		rc = copy_to_user(uarg, &seta_arg, sizeof(seta_arg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
/*P1021411 begin*/
	/* クラスタの状態がReady、Ready(S)以外の場合、エラー終了する */
	if ((dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat != 
		HVR_CLST_STAT_READY) && 
	    (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat != 
	    	HVR_CLST_STAT_READY_S)) {
/*P1021411 end*/
		/* 状態不正 */
		seta_arg.rc = RC_CLST_STATUS;			/*P1021296*/
		memset((void *)&trc_data5, 0, sizeof(trc_data5));
		trc_data5.clst_stat = 
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
		
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
		
		trc_data5.line_num = __LINE__;
		trc_data5.rc = RC_CLST_STATUS;			/*P1021296*/
		
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_IOCTL_VOL_CLUSTER_STAT_ERR,
			&trc_data5, sizeof(trc_data5));
		
		rc = copy_to_user(uarg, &seta_arg, sizeof(seta_arg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
/*P1010477 end*/

/*P1020848 begin*/
	switch (seta_arg.type) {
	case TYPE_SET:
		/* 受け取った情報を保存する */
		alias_entry = kmalloc(sizeof(struct hvr_vol_setalias_entry), GFP_KERNEL);
		if (alias_entry == NULL) {
			seta_arg.rc = RC_ENOMEM;
			line_num = __LINE__;
			goto err;
		}
		memset(alias_entry, 0, sizeof(struct hvr_vol_setalias_entry)); /*P1020867*/
		
		/* ioctlで渡ってきて保存済みのものとの重複チェック */
		rc = hvr_save_setalias_data_equal_check(
			&seta_arg);
		if (rc != 0) {
			/* 重複しているのでエラー */
			seta_arg.rc = rc;
			seta_arg.err_lineno = seta_arg.lineno;	 /*P1020875*/
			line_num = __LINE__;
			goto err;
		}
		
		alias_entry->device_type = seta_arg.device_type;
		strncpy(alias_entry->devicename,
			seta_arg.devicename,
			HVR_MAX_VOLUME_DEVICENAME);
		strncpy(alias_entry->model,
			seta_arg.model,
			HVR_MAX_MODELNANE);
		strncpy(alias_entry->volume_id,
			seta_arg.volume_id,
			HVR_MAX_VOLUME_ID);
		strncpy(alias_entry->alias,
			seta_arg.alias,
			HVR_MAX_ALIASNAME);
		alias_entry->partition = seta_arg.partition;
		alias_entry->lineno = seta_arg.lineno;		 /*P1020875*/
		
		INIT_LIST_HEAD(&alias_entry->alias_list);
		list_add_tail(&alias_entry->alias_list,
			&base->cluster.alias_list_head);
		
		break;
	case TYPE_SET_END:

		/* cluster_lock(write) */
		rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
		if (rc != 0) {
			seta_arg.rc  = RC_DSM_ERR;
			line_num = __LINE__;
			goto err;
		}
		/* グルーバル面をローカル面へ反映 */
		memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
			&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL],
			sizeof(struct hvr_dsm_cluster_entry));
		
		/* クラスタの状態を退避しておく */			/*P1021411*/
		save_clst_stat = 					/*P1021411*/
		    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;	/*P1021411*/
/*P1020861 begin*/
		/* 不要となるDSM,hvdevを削除 */
		rc = hvr_setalias_delete(dsm_cluster, err_alias);	/*P1020875*/
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
			seta_arg.rc = rc;
			strncpy(seta_arg.alias, err_alias, HVR_MAX_ALIASNAME + 1);  /*P1020875*/
			line_num = __LINE__;
			goto err;
		}
/*P1020861 end*/
		/* 保存した情報と、DSMに持っている情報を比較して設定 */
		rc = hvr_setalias_check_and_update(dsm_cluster, &err_lineno); /*P1020875*/
		
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
			seta_arg.rc = rc;
			seta_arg.err_lineno = err_lineno;		 /*P1020875*/
			line_num = __LINE__;
			goto err;
		}
		

/*P1021245 begin*/
		/* 更新済みのDSMの情報からhndevの一覧を更新 */
		spin_lock_irqsave(&(hvr_dev_reg.reg_lock), save_irq);
		rc = hvr_setalias_update_ndev_reg(
			&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL]);
		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), save_irq);
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
			seta_arg.rc = rc;
			line_num = __LINE__;
			goto err;
		}
/*P1021245 end*/

/*P1020861 delete*/
		/* updateする */
		dsm_cluster->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
			seta_arg.rc  = RC_DSM_ERR;
			line_num = __LINE__;
			goto err;
		}
		
		/* unlock */
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		
		/* 保存済みの領域を解放する */
		hvr_setalias_entry_free();
		
		/* クラスタの状態がReadyの場合、
		 * 相手ホストの更新要求を発行する。
		 * Ready(S)の場合は発行しない。
		 */						/*P1021411*/
		if (save_clst_stat == HVR_CLST_STAT_READY) {	/*P1021411*/
			/* 相手ホストへvdev構造体の更新を要求する */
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
			
			ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_VOL, 
					HVR_PKT_STYPE_SETALIAS,
					HVR_PKT_SSTYPE_NONE,
					HVR_PKT_TYPE_REQ);
			ope_mng = hvr_tcp_create_sendmng(conn,
					ope_type,
					NULL,
					0,
					hvr_tcp_send_operation_wait_callback);
/*P1020892 begin*/
			if (IS_ERR(ope_mng)) {
				seta_arg.rc  = RC_ENOMEM;
				line_num = __LINE__;
				goto err;
			}
/*P1020892 end*/
			rc = hvr_tcp_send_operation_wait(ope_mng);

			switch (rc) {
			case 0:
				seta_arg.rc = ope_mng->result;	/*P1020936*/
				break;
			case -ENOMEM:
				seta_arg.rc  = RC_ENOMEM;
				break;
			default:
				seta_arg.rc  = RC_ERROR;
				break;
			}
			hvr_tcp_destroy_sendmng(ope_mng);
			if (seta_arg.rc != RC_SUCCESS) {
				line_num = __LINE__;
				goto err;
			}
		}						/*P1021411*/
		break;
	case TYPE_SET_ERR:
		/* 保存済みの領域を解放する */
		hvr_setalias_entry_free();
		
		break;
/*P1021323 delete*/	
	default:
		/* ありえないパターン */
		seta_arg.rc = RC_INTERNAL;
		line_num = __LINE__;
		goto err;
	}
/*P1020848 end*/
/*P1020848 delete*/
/*P1010118 begin*/
	memset((void *)&trc_data4, 0, sizeof(trc_data4));
	trc_data4.cmd      = 0;
	trc_data4.arg_rc   = seta_arg.rc;
	trc_data4.type     = seta_arg.type;
	trc_data4.line_num = __LINE__;
	trc_data4.rc       = 0;
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_IOCTL_VOL_RET,				/*P1010119*/
		&trc_data4, sizeof(trc_data4));
/*P1010118 end*/

	/* リターン情報の設定 */
	rc = copy_to_user(uarg, 
		&seta_arg, sizeof(seta_arg));
	if (rc != 0) {
		return (-EFAULT);
	}

	return 0;


/*P1020848 begin*/
err:
/*P1020785 begin*/
	conn = hvr_get_connection_to_remote_2host();
	if (conn == NULL) {
		/* 構成不正 */
		seta_arg.rc = RC_ENOENT;
		
		trc_data6.line_num = __LINE__;
		trc_data6.rc = RC_ENOENT;
		trc_data6.host_name[0] = '\0';
		trc_data6.conn_stat = 0;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_VOL_CONN_STAT_ERR,
			&trc_data6, sizeof(trc_data6));			
	} else {
		spin_lock_irqsave(&base->base_lock, save_irq);
		rc = hvr_host_check_disconnect(conn);
		spin_unlock_irqrestore(&base->base_lock, save_irq);
		if (rc != 0) {
			/* 相手ホストが切り離されている場合 */

			/* hvdev構造体が解放されている場合、回復出来ない旨通知 */
			seta_arg.rc  = RC_HOST_DISCONNECT;

			/* トレースを保存　*/
			trc_data6.line_num = line_num;
			trc_data6.rc = 	rc;
			strncpy(trc_data6.host_name, conn->hostname, HVR_MAX_HOSTNAME);
			trc_data6.conn_stat = conn->stat;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_VOL_CONN_STAT_ERR,
				&trc_data6, sizeof(trc_data6));
		}
	}
/*P1020785 end*/
	hvr_setalias_entry_free();
	
	memset((void *)&trc_data4, 0, sizeof(trc_data4));
	trc_data4.cmd = 0;
	trc_data4.arg_rc = seta_arg.rc;
	trc_data4.type = seta_arg.type;
	trc_data4.line_num = line_num;				/*P1021411*/
	trc_data4.rc = rc;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_VOL_RET,	/*P1021245*/
		&trc_data4, sizeof(trc_data4));
	
	rc = copy_to_user(uarg, &seta_arg, sizeof(seta_arg));
	if (rc != 0) {
		return (-EFAULT);
	} else {
		return (0);
	}
/*P1020848 end*/
}
/*P1010119 begin*/
/*# ****************************************************************************
共有メモリに指定されたVOLのモデル、シリアル番号、パーティション番号を取得する。*P1010438*
本関数はhvr_ioctl_vol_lsalias()から呼び出される。

返り値
  0:	正常終了

ロック
必須条件:	cluster_lock(read)					*P1010438*
 確保解放:	無し							*P1010438*
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ioctlの実行結果は、karg->rcにより判定すること

*******************************************************************************/
int hvr_vol_lsalias_main(
	int vdev_id,				/* i  : 対象のvdev_id *//*P1010438*/
	struct hvr_vol_lsalias_arg *karg)	/* i  : ioctlの引数(カーネル空間) */
{
	int retcode;				/*! 本関数のリターンコード */
	struct hvr_base			*base;			/*P1010438*/
	struct hvr_dsm_cluster		*dsm_cluster;		/*P1010438*/


	retcode = 0;
	karg->rc = RC_SUCCESS;
	
	base = hvr_get_hvr_base();				/*P1010438*/
	dsm_cluster = &base->dsm_table->dsm_cluster;		/*P1010438*/
	
	/* モデル、シリアル番号、パーティション番号を取得する */
	strncpy(karg->model,
		dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].	/*P1010438*/
			vdev_dsm[vdev_id].model_name,		/*P1010438*/
		HVR_MAX_MODELNANE);
	
	strncpy(karg->volume_id,
		dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].	/*P1010438*/
			vdev_dsm[vdev_id].serial_number,	/*P1010438*/
		HVR_MAX_VOLUME_ID + 1);				/*P1010522*/
	
	karg->partition = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].	/*P1010438*/
			vdev_dsm[vdev_id].partition;			/*P1010438*/
	
	/* 終了 */
	return (retcode);
}

/*# ****************************************************************************
HVR_CTL_IOCTL_CMD_LSALIASコマンドの処理入口。
ユーザから渡された構造体(arg)を読み取り、typeを判別後、
指定されたエイリアスのボリューム情報を取得する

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
int hvr_ioctl_vol_lsalias(
	void __user *arg) 			/* i  : ioctlの引数(ユーザ空間) */
{
	int 				rc;	/* 返り値 */
	struct hvr_vol_lsalias_arg	inarg;	/* 引数コピー用 */

	struct hvr_base			*base;
	
	struct hvr_t_ioctl_vol_enter		trc_data1;
	struct hvr_t_ioctl_vol_ret		trc_data2;
	struct hvr_t_ioctl_vol_cpy_err		trc_data3;
	struct hvr_t_ioctl_vol_arg_type_err	trc_data4;
	struct hvr_t_ioctl_vol_cluster_stat_err	trc_data5;
	struct hvr_t_ioctl_vol_novdev_err	trc_data6;
	struct hvr_t_ioctl_vol_main_err		trc_data7;
	
	struct hvr_dsm_cluster	*dsm_cluster;
	int			vdev_id;		/*P1010438*/

	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	
	/* トレース保存 */
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_IOCTL_VOL_ENTER,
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
			HVR_T_IOCTL_VOL_CPY_ERR,
			&trc_data3, sizeof(trc_data3));
		return (-EFAULT);
	}
	
	/* 引数チェック */
	switch (inarg.type) {
	case TYPE_VOL_INFO:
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
			HVR_T_IOCTL_VOL_ARG_TYPE_ERR,
			&trc_data4, sizeof(trc_data4));
		
		/* リターン情報の設定 */
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
		break;
	}
	
	base = hvr_get_hvr_base();
	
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
	/* クラスタの状態がReady,Ready(E),Ready(S),
	 * error以外の場合はエラー 
	 */							    /*P1020785*//*P1021411*/
	if ((dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=  /*P1021411*/
		HVR_CLST_STAT_READY) &&				    /*P1020785*/
	    (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=  /*P1020785*/
		HVR_CLST_STAT_ERROR) &&				    /*P1020785*/
	    (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=  /*P1020785*/
		HVR_CLST_STAT_READY_E) &&			    /*P1020785*//*P1021411*/
	    (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=  /*P1021411*/
		HVR_CLST_STAT_READY_S)) {			    /*P1021411*/
		/* 状態不正 */
		inarg.rc = RC_ENOENT;	/* TODO:返り値検討*/
		
		memset((void *)&trc_data5, 0, sizeof(trc_data5));
		trc_data5.clst_stat = 
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
		
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
		
		trc_data5.line_num = __LINE__;
		trc_data5.rc = RC_ENOENT;
		
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_IOCTL_VOL_CLUSTER_STAT_ERR,
			&trc_data5, sizeof(trc_data5));
		
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
	
/*P1010438 begin*/
	/* 指定されたエイリアスからvdev_idを取得する */
	vdev_id = hvr_get_vdev_id_by_alias(inarg.alias);
	
	if (vdev_id == -1) {
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
		/* 対象のvdev_idが見つからない */
		inarg.rc = RC_ENOENT_VOL;
		
		memset((void *)&trc_data6, 0, sizeof(trc_data6));
		
		trc_data6.line_num = __LINE__;
		trc_data6.rc = RC_ENOENT_VOL;
		strncpy(trc_data6.hvdev_alias_name, 
			inarg.alias, HVR_MAX_ALIASNAME);
		
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_IOCTL_VOL_NOVDEV_ERR,
			&trc_data6, sizeof(trc_data6));
		
		/* リターン情報の設定 */
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
	}	}
/*P1010438 end*/
	
	rc = 0;
	switch (inarg.type) {
	case TYPE_VOL_INFO:
		/* 指定したボリュームのボリューム情報を取得する */
		rc = hvr_vol_lsalias_main(vdev_id, &inarg);	/*P1010438*/
		
		if (rc != 0) {
			memset((void *)&trc_data7, 0, sizeof(trc_data7));
			trc_data7.line_num = __LINE__;
			trc_data7.rc = inarg.rc;
			trc_data7.main_rc = rc;
			trc_data7.arg_type = inarg.type;
			strncpy(trc_data7.hvdev_alias_name, 
				inarg.alias, HVR_MAX_ALIASNAME);
			
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_VOL_MAIN_ERR,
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
			HVR_T_IOCTL_VOL_CPY_ERR,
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
		HVR_T_IOCTL_VOL_RET,
		&trc_data2, sizeof(trc_data2));
	
	return (0);
}
/*P1010119 end*/
