/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1010125 add file */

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
#include "hvr_param.h"
#include "hvr_trace_data.h"
#include "hvr_trace.h"
#include "hvr_dsm.h"

/*# ****************************************************************************
指定されたボリュームのパラメータを設定する。
本関数はhvr_ioctl_setparam()から呼び出される。

返り値
  0 :		正常終了
 -1 :		異常終了

ロック
 必須条件:	無し
 確保解放:	hvdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること

*******************************************************************************/
//int hvr_setparam_vol_main(
//	struct hvr_vol_device *hvdev,		/* i : 設定対象のボリュームの
//						 *     hvr_vol_device構造体
//						 */
//	struct hvr_param_setparam_arg *karg)	/* i : ioctlの引数(カーネル空間) */
//{
//	int			rc;		/*! 返り値 */
//	unsigned long int	irq;		/*! スピンロック用フラグ */
//
//
//	karg->rc = RC_SUCCESS;
//	
//	/* hvdev_lock確保 */
//	spin_lock_irqsave(&(hvdev->hvdev_lock), irq);
//	rc = strncmp(karg->param_name, HVR_PARAM_NAME_VOL_WR_TIMEOUT,
//			HVR_PARAM_MAX_NAME);
//	if (rc == 0) {
//		hvdev->vdev_cfg_value.vol_wr_timeout = (int)karg->paramval;
//		spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
//		return (0);
//	}
//
//	rc = strncmp(karg->param_name, HVR_PARAM_NAME_VOL_RD_TIMEOUT,
//			HVR_PARAM_MAX_NAME);
//	if (rc == 0) {
//		hvdev->vdev_cfg_value.vol_rd_timeout = (int)karg->paramval;
//		spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
//		return (0);
//	}
//
//	rc = strncmp(karg->param_name, HVR_PARAM_NAME_VOL_WR_RCOUNT,
//			HVR_PARAM_MAX_NAME);
//	if (rc == 0) {
//		hvdev->vdev_cfg_value.vol_wr_rcount = (int)karg->paramval;
//		spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
//		return (0);
//	}
//
//	rc = strncmp(karg->param_name, HVR_PARAM_NAME_VOL_RD_RCOUNT,
//			HVR_PARAM_MAX_NAME);
//	if (rc == 0) {
//		hvdev->vdev_cfg_value.vol_rd_rcount = (int)karg->paramval;
//		spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
//		return (0);
//	}
//	karg->rc = -EINVAL;
//	spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
//	
//	/* ph0: 擬似デバイスが2EBS構成の場合、sec側にunblockade要求 */
//	if (hvrR_ptr->rinfo.rpl_count == 2) {
//		/* hrdev_lock解放 */
//		spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
//		retcode = hvr_devctl_blockade_remote(hvrR_ptr, karg);
//		
//	} else {
//		/* hrdev_lock解放 */
//		spin_unlock_irqrestore(&(hvrR_ptr->hrdev_lock), irq);
//	}
//	
//	/* 終了 */
//	return (1);
//}

/*# ****************************************************************************
リモートホストに接続する擬似デバイスにパラメータを設定する。
本関数はhvr_setparam_rpl_main()から呼び出される。

返り値
  0:		正常終了
 -1:		異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 kargｰ>typeの指定に従い、閉塞・閉塞解除を要求する。
*******************************************************************************/
int hvr_setparam_rpl_remote(
	struct hvr_rpl_device	*hvrR_ptr,	/* i  : 閉塞・閉塞解除する擬似
						 *      デバイスのhvr_rpl_device
						 *      構造体アドレス
						 */
	struct hvr_param_setparam_arg *karg)	/* i  : ioctlの引数(カーネル空間) */
{
	int			retcode;	/*! 返り値                    */
	int			line_num;	/*! エラー発生行              */
	int 			i;		/*! ループ用カウンタ          */
	int			rc;
	struct hvr_base		*base;
	struct hvr_connection	*conn;
	struct hvr_host		*host;
	unsigned int		ope_type;
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	
	retcode = 0;
	karg->rc = RC_SUCCESS;
	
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
	
	ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_PARAM,
				HVR_PKT_STYPE_SETPARAM,
				HVR_PKT_SSTYPE_NONE,
				HVR_PKT_TYPE_REQ);
	ope_mng = hvr_tcp_create_sendmng(conn, ope_type, karg,
				sizeof(struct hvr_param_setparam_arg), 
				hvr_tcp_send_operation_wait_callback);
	if (IS_ERR(ope_mng)) {
		return RC_ENOMEM;
	}
	rc = hvr_tcp_send_operation_wait(ope_mng);
	
	switch (rc) {
	case 0:
		retcode = ope_mng->result;		/*P1020936*/
		line_num = __LINE__;			/*P1020936*/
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
	
	if (retcode != RC_SUCCESS) {
		pr_err("remote setparam error. %d\n", line_num);
	}
	hvr_tcp_destroy_sendmng(ope_mng);
		
	/* 終了 */
	return (retcode);
}

/*# ****************************************************************************
指定された擬似デバイスのパラメータを共有メモリに設定する。
本関数はhvr_ioctl_setparam()から呼び出される。

返り値
  0 :		正常終了
 -1 :		異常終了

ロック
 必須条件:	無し
 確保解放:	hrdev_lock、rpl_dev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること

*******************************************************************************/
int hvr_setparam_rpl_main(
	struct hvr_rpl_device *hrdev,		/* i : 設定対象の擬似デバイスの
						 *     hvr_rpl_device構造体
						 */
	struct hvr_param_setparam_arg *karg)	/* i : ioctlの引数(カーネル空間) */
{
	int	rc;				/*! 返り値 */
	int	retcode;			/*! 返り値 */
	unsigned long int	irq;		/*! スピンロック用フラグ */
/*P1020951 begin*/
	int			line_num;	/*! エラー発生行 */
	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_save_block	save_block;
	struct hvr_connection	*conn;
	struct hvr_t_setparam_rpl_main_suc	trc_data1;
	struct hvr_t_setparam_rpl_main_err	trc_data2;
/*P1020951 end*/
	
	
	karg->rc = RC_SUCCESS;
	retcode = 0;
	
/*P1020951 begin*/
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	
	/* rpl_dev_lock(write) */
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		retcode = RC_DSM_ERR;
		karg->rc = retcode;				/*P1020990*/
		trc_data2.rc = rc;
		
		/* hrdev_lock確保 */
		spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
		trc_data2.hrdev = hrdev;
		strncpy(trc_data2.repli_name, 			/*P1020987*/
			hrdev->devname, 
			HVR_MAX_REPLI_DEVICENAME);
		/* hrdev_lock解放 */
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
		
		trc_data2.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_SETPARAM_RPL_MAIN_ERR,
			&trc_data2, sizeof(trc_data2));
		return (retcode);
	}
	
	/* hvdev_lock確保 */
	spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
	/* 共有メモリを更新する前の状態を退避しておく */
	hvr_save_dsm_block(HVR_DSM_AREA_TYPE_RDEV, hrdev->id, &save_block);
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
	
	/* パラメータを共有メモリに反映する */
	/*! 今の処理ではパラメータが増えるたびにstrncmpが増えていき、
	 *  保守性が悪いため処理方式の変更要
	 */
	if (karg->rpl_timeout.set == HVR_SETPARAM_UPDATE_ON) {
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_timeout = karg->rpl_timeout.value;
	}
	if (karg->vol_rd_rcount.set == HVR_SETPARAM_UPDATE_ON) {
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].vol_rd_rcount = karg->vol_rd_rcount.value;
	}
	if (karg->vol_rd_timeout.set == HVR_SETPARAM_UPDATE_ON) {
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].vol_rd_timeout = karg->vol_rd_timeout.value;
	}
	if (karg->vol_wr_rcount.set == HVR_SETPARAM_UPDATE_ON) {
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].vol_wr_rcount = karg->vol_wr_rcount.value;
	}
	if (karg->vol_wr_timeout.set == HVR_SETPARAM_UPDATE_ON) {
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].vol_wr_timeout = karg->vol_wr_timeout.value;
	}
	
	/* localを更新しているのでupdateする */
	dsm_rdev->seqno++;
	
	/* globalへ反映する */
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		/* 反映失敗 */
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		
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
		
		karg->rc = retcode;				/*P1020990*/
		trc_data2.rc = retcode;
		trc_data2.line_num = line_num;
		
		spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
		trc_data2.hrdev = hrdev;
		strncpy(trc_data2.repli_name, 			/*P1020987*/
			hrdev->devname, 
			HVR_MAX_REPLI_DEVICENAME);
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
		
		/* トレース採取 */
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_SETPARAM_RPL_MAIN_ERR,
			&trc_data2, sizeof(trc_data2));
		return (retcode);
	}
	
	/* 共有メモリに反映したことを独自トレースに記録する */
	trc_data1.line_num = __LINE__;
	trc_data1.rc = rc;
	trc_data1.hrdev = hrdev;
	
	spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
	strncpy(trc_data1.repli_name, 
		hrdev->devname, 
		HVR_MAX_REPLI_DEVICENAME);
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
	
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_SETPARAM_RPL_MAIN_SUC,
		&trc_data1, sizeof(trc_data1));
	
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
	
	/* 終了 */
	return (0);
/*P1020951 end*/
}

/*# ****************************************************************************
HVR_CTL_IOCTL_CMD_SETPARAMコマンドの処理入口。
ユーザから渡された構造体(arg)を読み取り、typeを判別後、
指定されたデバイスに指定されたパラメータの値を設定する

返り値
  0	 :	正常終了
 -EFAULT :	ユーザバッファにアクセスできない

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
int hvr_ioctl_setparam(
	void __user *arg) 			/* i : ioctlの引数(ユーザ空間) */
{
	int	rc;			/* 返り値 */
	int	retcode;		/* 返り値 */
	struct hvr_rpl_device	*hrdev;	/* パラメータを設定するRPL */
	struct hvr_param_setparam_arg	inarg;	/* 引数コピー用 */

	unsigned long			irq;
	struct hvr_base			*base;
	
	struct hvr_t_ioctl_setparam_enter		trc_data1;
	struct hvr_t_ioctl_setparam_ret			trc_data2;
	struct hvr_t_ioctl_setparam_cpy_err		trc_data3;
	struct hvr_t_ioctl_setparam_type_err		trc_data4;
	struct hvr_t_ioctl_setparam_cluster_stat_err	trc_data5;
	struct hvr_t_ioctl_setparam_nodev_err		trc_data6;
	struct hvr_t_ioctl_setparam_main_err		trc_data7;
	struct hvr_t_ioctl_setparam_dsm_lock_err	trc_data8;

	struct hvr_dsm_cluster	*dsm_cluster;
/*P1020951 delete*/
	
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));

	/* トレース保存 */
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_SETPARAM_ENTER,
		&trc_data1, sizeof(trc_data1));

	/* ユーザ空間内の引数をカーネル空間にコピーする */
	rc = copy_from_user(&inarg, arg, sizeof(inarg)); 
	if (rc != 0) {
		/* トレース保存 */
		memset((void *)&trc_data3, 0, sizeof(trc_data3));
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -EFAULT;
		trc_data3.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_SETPARAM_CPY_ERR,
			&trc_data3, sizeof(trc_data3));
		return (-EFAULT);
	}

	/* 引数チェック */
	switch (inarg.type) {
//	case TYPE_SETPARAM_VOL:
	case TYPE_SETPARAM_RPL:
	case TYPE_SETPARAM_RPL_RESET:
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
			HVR_T_IOCTL_SETPARAM_TYPE_ERR,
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
		inarg.rc = RC_DSM_ERR;			/*P1020936*/
		trc_data8.line_num = __LINE__;
		trc_data8.rc = EFAULT;
		trc_data8.lock_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_IOCTL_SETPARAM_DSM_LOCK_ERR,
			&trc_data8, sizeof(trc_data8));
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}

/*P1021411 begin*/
	/* クラスタの状態がReady、Ready(S)か */
	if ((dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat != 
		HVR_CLST_STAT_READY) &&
	    (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat != 
	    	HVR_CLST_STAT_READY_S)) {
/*P1021411 end*/
		/* 状態不正 */
		inarg.rc = RC_ENOENT;	/* TODO:返り値検討 */
		memset((void *)&trc_data5, 0, sizeof(trc_data5));
		trc_data5.clst_stat = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

		trc_data5.line_num = __LINE__;
		trc_data5.rc = RC_ENOENT;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_IOCTL_SETPARAM_CLUSTER_STAT_ERR,
			&trc_data5, sizeof(trc_data5));

		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

	rc = 0;
	switch (inarg.type) {
//	case TYPE_SETPARAM_VOL:
//		/* 指定されたデバイス名からhvdev構造体を取得する */
//		hvdev = hvr_get_vdev_by_alias(inarg.devname);
//		if (hvdev == NULL) {
//			/* hvdev構造体が見つからない */
//			inarg.rc = RC_ENOENT_RPL;
//			memset((void *)&trc_data6, 0, sizeof(trc_data6));
//			trc_data6.line_num = __LINE__;
//			trc_data6.rc = RC_ENOENT_VOL;
//			strncpy(trc_data6.devname, 
//				inarg.devname, HVR_MAX_DEVNAME);
//			hvr_global_trc(HVR_TRC_MAIN, 
//				HVR_T_IOCTL_SETPARAM_NODEV_ERR,
//				&trc_data6, sizeof(trc_data6));
//
//			/* リターン情報の設定 */
//			rc = copy_to_user(arg, &inarg, sizeof(inarg));
//			if (rc != 0) {
//				return (-EFAULT);
//			} else {
//				return (0);
//			}
//		}
//		/* VOLのパラメータを設定する */
//		rc = hvr_setparam_vol_main(hvdev, &inarg);
//		if (rc != 0) {
//			memset((void *)&trc_data7, 0, sizeof(trc_data7));
//			trc_data7.line_num = __LINE__;
//			trc_data7.rc = inarg.rc;
//			trc_data7.main_rc = rc;
//			trc_data7.arg_type = inarg.type;
//			strncpy(trc_data7.devname, 
//				inarg.devname, HVR_MAX_DEVNAME);
//			strncpy(trc_data7.param_name, 
//				inarg.param_name, HVR_PARAM_MAX_NAME);
//			hvr_global_trc(HVR_TRC_MAIN, 
//				HVR_T_IOCTL_SETPARAM_MAIN_ERR,
//				&trc_data7, sizeof(trc_data7));
//			
//			/* リターン情報の設定 */
//			rc = copy_to_user(arg, &inarg, sizeof(inarg));
//			if (rc != 0) {
//				return (-EFAULT);
//			} else {
//				return (0);
//			}
//		}
//		break;
//
	case TYPE_SETPARAM_RPL:
	case TYPE_SETPARAM_RPL_RESET:
		/* 指定されたデバイス名からhrdev構造体を取得する */
		spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
		hrdev = hvr_get_rdev_by_rpl_devname(inarg.devname);
		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);

		if (hrdev == NULL) {
			/* hrdev構造体が見つからない */
			inarg.rc = RC_ENOENT_RPL;
			memset((void *)&trc_data6, 0, sizeof(trc_data6));
			trc_data6.line_num = __LINE__;
			trc_data6.rc = RC_ENOENT_RPL;
			strncpy(trc_data6.devname, 
				inarg.devname, HVR_MAX_DEVNAME);
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_SETPARAM_NODEV_ERR,
				&trc_data6, sizeof(trc_data6));

			/* リターン情報の設定 */
			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
		/* 擬似デバイスのパラメータを設定する */
		retcode = hvr_setparam_rpl_main(hrdev, &inarg);
		if (retcode != 0) {
			memset((void *)&trc_data7, 0, sizeof(trc_data7));
			trc_data7.line_num = __LINE__;
			trc_data7.rc = inarg.rc;
			trc_data7.main_rc = retcode;
			trc_data7.arg_type = inarg.type;
			strncpy(trc_data7.devname, 
				inarg.devname, HVR_MAX_DEVNAME);
/*P1020951 delete*/
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_SETPARAM_MAIN_ERR,
				&trc_data7, sizeof(trc_data7));

			/* リターン情報の設定 */
			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
/*P1020951 delete*/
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
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_SETPARAM_CPY_ERR,
			&trc_data3, sizeof(trc_data3));
		return (-EFAULT);
	}
	/* トレース保存 */
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	trc_data2.line_num = __LINE__;
	trc_data2.type = inarg.type;
	trc_data2.arg_rc = inarg.rc;
	trc_data2.rc = retcode;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_SETPARAM_RET,
		&trc_data2, sizeof(trc_data2));
	return (0);		/*P1020936*/
}

/*P1010131 begin */
/*# ****************************************************************************
指定されたボリュームのパラメータを取得する。
本関数はhvr_ioctl_lsparam()から呼び出される。

返り値
  0 :		正常終了
 -1 :		異常終了

ロック
 必須条件:	無し
 確保解放:	hvdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること

*******************************************************************************/
//int hvr_lsparam_vol_main(
//	struct hvr_vol_device *hvdev,		/* i : 設定対象のボリュームの
//						 *     hvr_vol_device構造体
//						 */
//	struct hvr_param_lsparam_arg *karg)	/* i : ioctlの引数(カーネル空間) */
//{
//	unsigned long int	irq;		/*! スピンロック用フラグ */
//
//
//	karg->rc = RC_SUCCESS;
//
//	/* hvdev_lock確保 */
//	spin_lock_irqsave(&(hvdev->hvdev_lock), irq);
//
//	karg->vol_rd_rcount = hvdev->vdev_cfg_value.vol_rd_rcount;
//	karg->vol_rd_timeout = hvdev->vdev_cfg_value.vol_rd_timeout;
//
//	karg->vol_wr_rcount = hvdev->vdev_cfg_value.vol_wr_rcount;
//	karg->vol_wr_timeout = hvdev->vdev_cfg_value.vol_wr_timeout;
//
//	spin_unlock_irqrestore(&(hvdev->hvdev_lock), irq);
//
//	/* 終了 */
//	return (0);
//}

/*# ****************************************************************************
指定された擬似デバイスのパラメータを取得する。
本関数はhvr_ioctl_lsparam()から呼び出される。

返り値
  0 :		正常終了
 -1 :		異常終了

ロック
 必須条件:	無し
 確保解放:	rpl_dev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること

*******************************************************************************/
int hvr_lsparam_rpl_main(
	struct hvr_rpl_device *hrdev,		/* i : 表示対象の擬似デバイスの	P1020951
						 *     hvr_rpl_device構造体
						 */
	struct hvr_param_lsparam_arg *karg)	/* i : ioctlの引数(カーネル空間) */
{
/*P1020951 begin*/
	int	rc;				/* 返り値 */
	int	retcode;			/* 返り値 */
	struct hvr_base			*base;
	struct hvr_dsm_rdev		*dsm_rdev;
	struct hvr_dsm_rdev_entry	*global_rdev_entry;
	struct hvr_t_lsparam_rpl_main_err	trc_data1;


	memset(&trc_data1, 0, sizeof(trc_data1));
	retcode = 0;
	rc = 0;
/*P1020951 end*/
	karg->rc = RC_SUCCESS;

/*P1020951 begin*/
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	
	/* rpl_dev_lock(read) */
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		/* 確保失敗 */
		retcode = RC_DSM_ERR;
		karg->rc = RC_DSM_ERR;
		trc_data1.rc = karg->rc;
		trc_data1.dsm_rc = rc;
		trc_data1.hrdev = hrdev;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_LSPARAM_RPL_MAIN_ERR,
			&trc_data1, sizeof(trc_data1));
		
		return (retcode);
	}
	
	global_rdev_entry = &dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL];
	
	/* 共有メモリからパラメータ値を取得する */
	karg->rpl_timeout    = global_rdev_entry->rpl_timeout;
	karg->vol_rd_rcount  = global_rdev_entry->vol_rd_rcount;
	karg->vol_rd_timeout = global_rdev_entry->vol_rd_timeout;
	karg->vol_wr_rcount  = global_rdev_entry->vol_wr_rcount;
	karg->vol_wr_timeout = global_rdev_entry->vol_wr_timeout;
	
	hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
/*P1020951 end*/

	/* 終了 */
	return (0);
}

/*# ****************************************************************************
HVR_CTL_IOCTL_CMD_LSPARAMコマンドの処理入口。
ユーザから渡された構造体(arg)を読み取り、typeを判別後、
指定されたデバイスに指定されたパラメータの値を設定する

返り値
  0	 :	正常終了
 -EFAULT :	ユーザバッファにアクセスできない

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
int hvr_ioctl_lsparam(
	void __user *arg) 			/* i : ioctlの引数(ユーザ空間) */
{
	int 				rc;	/* 返り値 */
	struct hvr_rpl_device		*hrdev;	/* パラメータを設定するRPL */
	struct hvr_param_lsparam_arg	inarg;	/* 引数コピー用 */

	unsigned long			irq;
	struct hvr_base			*base;

	struct hvr_t_ioctl_lsparam_enter		trc_data1;
	struct hvr_t_ioctl_lsparam_ret			trc_data2;
	struct hvr_t_ioctl_lsparam_cpy_err		trc_data3;
	struct hvr_t_ioctl_lsparam_type_err		trc_data4;
	struct hvr_t_ioctl_lsparam_cluster_stat_err	trc_data5;
	struct hvr_t_ioctl_lsparam_nodev_err		trc_data6;
	struct hvr_t_ioctl_lsparam_main_err		trc_data7;
	struct hvr_t_ioctl_lsparam_dsm_lock_err		trc_data8;

	struct hvr_dsm_cluster	*dsm_cluster;

	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));

	/* トレース保存 */
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_LSPARAM_ENTER,
		&trc_data1, sizeof(trc_data1));

	/* ユーザ空間内の引数をカーネル空間にコピーする */
	rc = copy_from_user(&inarg, arg, sizeof(inarg)); 
	if (rc != 0) {
		/* トレース保存 */
		memset((void *)&trc_data3, 0, sizeof(trc_data3));
		trc_data3.line_num = __LINE__;
		trc_data3.rc = -EFAULT;
		trc_data3.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_LSPARAM_CPY_ERR,
			&trc_data3, sizeof(trc_data3));
		return (-EFAULT);
	}

	/* 引数チェック */
	switch (inarg.type) {
//	case TYPE_LSPARAM_VOL:
	case TYPE_LSPARAM_RPL:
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
			HVR_T_IOCTL_LSPARAM_TYPE_ERR,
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
		inarg.rc = RC_DSM_ERR;				/*P1020936*/
		trc_data8.line_num = __LINE__;
		trc_data8.rc = RC_DSM_ERR;			/*P1020936*/
		trc_data8.lock_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_IOCTL_LSPARAM_DSM_LOCK_ERR,
			&trc_data8, sizeof(trc_data8));
		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}

	/* クラスタの状態がready,ready(E),error以外の場合はエラー *//*P1020785*/
	if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=
		HVR_CLST_STAT_READY &&				   /*P1020785*/
	    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=  /*P1020785*/
		HVR_CLST_STAT_ERROR &&				   /*P1020785*/
	    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=  /*P1020785*/
		HVR_CLST_STAT_READY_E &&			   /*P1020785*//*P1021411*/
	    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat !=  /*P1021411*/
		HVR_CLST_STAT_READY_S) {			   /*P1021411*/
		/* 状態不正 */
		inarg.rc = RC_ENOENT;	/* TODO:返り値検討 */
		memset((void *)&trc_data5, 0, sizeof(trc_data5));
		trc_data5.clst_stat = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

		trc_data5.line_num = __LINE__;
		trc_data5.rc = RC_ENOENT;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_IOCTL_LSPARAM_CLUSTER_STAT_ERR,
			&trc_data5, sizeof(trc_data5));

		rc = copy_to_user(arg, &inarg, sizeof(inarg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

	rc = 0;
	switch (inarg.type) {
//	case TYPE_LSPARAM_VOL:
//		/* 指定されたデバイス名からhvdev構造体を取得する */
//		hvdev = hvr_get_vdev_by_alias(inarg.devname);
//		if (hvdev == NULL) {
//			/* hvdev構造体が見つからない */
//			inarg.rc = RC_ENOENT_RPL;
//			memset((void *)&trc_data6, 0, sizeof(trc_data6));
//			trc_data6.line_num = __LINE__;
//			trc_data6.rc = RC_ENOENT_VOL;
//			strncpy(trc_data6.devname, 
//				inarg.devname, HVR_MAX_DEVNAME);
//			hvr_global_trc(HVR_TRC_MAIN, 
//				HVR_T_IOCTL_LSPARAM_NODEV_ERR,
//				&trc_data6, sizeof(trc_data6));
//			
//			/* リターン情報の設定 */
//			rc = copy_to_user(arg, &inarg, sizeof(inarg));
//			if (rc != 0) {
//				return (-EFAULT);
//			} else {
//				return (0);
//			}
//		}
//		/* VOLのパラメータを設定する */
//		rc = hvr_lsparam_vol_main(hvdev, &inarg);
//		if (rc != 0) {
//			memset((void *)&trc_data7, 0, sizeof(trc_data7));
//			trc_data7.line_num = __LINE__;
//			trc_data7.rc = inarg.rc;
//			trc_data7.main_rc = rc;
//			trc_data7.arg_type = inarg.type;
//			strncpy(trc_data7.devname, 
//				inarg.devname, HVR_MAX_DEVNAME);
//			hvr_global_trc(HVR_TRC_MAIN, 
//				HVR_T_IOCTL_LSPARAM_MAIN_ERR,
//				&trc_data7, sizeof(trc_data7));
//			
//			/* リターン情報の設定 */
//			rc = copy_to_user(arg, &inarg, sizeof(inarg));
//			if (rc != 0) {
//				return (-EFAULT);
//			} else {
//				return (0);
//			}
//		}
//		break;

	case TYPE_LSPARAM_RPL:
		/* 指定されたデバイス名からhrdev構造体を取得する */
		spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
		hrdev = hvr_get_rdev_by_rpl_devname(inarg.devname);
		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);

		if (hrdev == NULL) {
			/* hrdev構造体が見つからない */
			inarg.rc = RC_ENOENT_RPL;
			memset((void *)&trc_data6, 0, sizeof(trc_data6));
			trc_data6.line_num = __LINE__;
			trc_data6.rc = RC_ENOENT_RPL;
			strncpy(trc_data6.devname, 
				inarg.devname, HVR_MAX_DEVNAME);
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_LSPARAM_NODEV_ERR,
				&trc_data6, sizeof(trc_data6));

			/* リターン情報の設定 */
			rc = copy_to_user(arg, &inarg, sizeof(inarg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
		/* 擬似デバイスのパラメータを設定する */
		rc = hvr_lsparam_rpl_main(hrdev, &inarg);
		if (rc != 0) {
			memset((void *)&trc_data7, 0, sizeof(trc_data7));
			trc_data7.line_num = __LINE__;
			trc_data7.rc = inarg.rc;
			trc_data7.main_rc = rc;
			trc_data7.arg_type = inarg.type;
			strncpy(trc_data7.devname, 
				inarg.devname, HVR_MAX_DEVNAME);
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_LSPARAM_MAIN_ERR,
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
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_LSPARAM_CPY_ERR,
			&trc_data3, sizeof(trc_data3));
		return (-EFAULT);
	}
	/* トレース保存 */
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	trc_data2.line_num = __LINE__;
	trc_data2.type = inarg.type;
	trc_data2.arg_rc = inarg.rc;
	trc_data2.rc = rc;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_LSPARAM_RET,
		&trc_data2, sizeof(trc_data2));
	return (0);
}
/*P1010131 end */
