/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#include <linux/module.h>
#include <linux/fs.h>

#include "hvr_macros.h"
#include "hvr_perf.h"			/*P1010118*/
#include "hvr_replication_device.h"
#include "hvr_ioctl.h"
#include "hvr_control_kern.h"
#include "hvr_trace_data.h"		/*P1010118*/
#include "hvr_trace.h"			/*P1010118*/
#include "hvr_dsm.h"			/*P1010118*/

/*# ********************************************************************
/dev/hvrctlのオープン処理

返り値
 0 :		成功

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
int hvr_drvctl_open(
	struct inode *inode,	/* i : /dev/hvrctlのinode */
	struct file *filep)	/* i : /dev/hvrctlのfilep */
{


	/* 何も処理せずに成功を返す */
	return (0);
}

/*# ********************************************************************
/dev/hvrctlのクローズ処理

返り値
 0 :		成功

ロック
 必須条件:	無し
 確保解放:	reg_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
int hvr_drvctl_release(
	struct inode *inode,	/* i : /dev/hvrctlのinode */
	struct file *filep)	/* i : /dev/hvrctlのfilep */
{
/*P1010118 begin */
	struct hvr_rpl_device	*hrdev;
	struct hvr_vol_device	*hvdev;
	struct hvr_perf_info	*perf_info[3];
	struct hvr_perf_info	*sv_perf_info;
	pid_t pid;
	pid_t sv_start_pid;
	int index;
	int i;
	int infind;
	unsigned long irq;


	for (i = 0; i < 3; i++) {
		perf_info[i] = NULL;
	}

	pid = current->pid;
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);

	/* 自プロセスが性能統計情報採取中であれば採取終了処理を行う */
	for (index = 0; index < HVR_MAX_RPL_DEV; index++) {
		hrdev = hvr_dev_reg.hvr_rdev_regs[index];
		
		if (hrdev == NULL) {
			continue;
		}
		if (hrdev->perf_info == NULL) {
			continue;
		}
		infind = 0;
		if (hrdev->perf_info->start_pid == pid) {
			perf_info[infind] = hrdev->perf_info;
			infind++;
			sv_perf_info = hrdev->perf_info;
			sv_start_pid = hrdev->perf_info->start_pid;
			hrdev->perf_info->start_pid = 0;
			hrdev->perf_info = NULL;

			/* 擬似デバイスを構成するVOLも採取終了処理を行う */
			for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
				hvdev = hrdev->hvdevs[i];	/*P1010676*/
				if ((hvdev != NULL) &&
				    (hvdev->perf_info != NULL) &&
				    (hvdev->perf_info->start_pid == pid)) {
					perf_info[infind] = hvdev->perf_info;
					infind++;
					hvdev->perf_info->start_pid = 0;
					hvdev->perf_info = NULL;
					
					/* LUの削除処理を起こす */
//					hsd_notify_end_of_using_device(hdev_r);
				}
			}
		}
		/* 不要になった領域を解放する */
		for (i = 0; i < 3; i++) {
			if (perf_info[i] != NULL) {
				vfree(perf_info[i]);
			}
		}

	}
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);

/*P1010118 end */
	return (0);
}

/*# ********************************************************************
/dev/hvrctlのread処理

返り値
 -EINVAL :	失敗

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
ssize_t hvr_drvctl_read(
	struct file *filep,	/* i : /dev/hvrctlのfilep */
	char __user *ubuf,	/* o : 書き込み先のユーザバッファの
				 *     先頭アドレス
				 */
	size_t len,		/* i : ユーザバッファの大きさ */
	loff_t *off)		/* io: ユーザバッファの書き込み開始地点の
				 *     オフセット
				 */
{


	/* readは使用しないため-EINVALを返す */
	return -EINVAL;
}

/*# ********************************************************************
/dev/hvrctlのwrite処理

返り値
 -EINVAL :	失敗

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
ssize_t hvr_drvctl_write(
	struct file *filep,	/* i : /dev/hvrctlのfilep */
	const char __user *ubuf,/* i : 読み込み元のユーザバッファの
				 *     先頭アドレス
				 */
	size_t len,		/* i : ユーザバッファの大きさ */
	loff_t *off)		/* io: ユーザバッファの読み込み開始地点の
				 *     オフセット
				 */
{


	/* writeは使用しないため-EINVALを返す */
	return -EINVAL;
}

/*# ********************************************************************
/dev/hvrctlのioctl処理

返り値
  0	:	成功
 -errno :	本関数から呼び出した関数の返り値。

ロック
 必須条件:	無し
 確保解放:	本関数はカーネルからの呼び出しのみのため、記載を省略。
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
long hvr_drvctl_ioctl(
	struct file *filep,	/* i : /dev/hvrctlに対応するfile構造体*/
	unsigned int cmd,	/* i : コマンド */
	unsigned long arg)	/* io: ユーザから渡されるバッファアドレス */
{
	int rc;
	struct hvr_t_drvctl_ioctl_enter	trc_data1;	/*P1010118*/
	struct hvr_t_drvctl_ioctl_ret	trc_data2;	/*P1010118*/


	rc = 0;

/*P1010118 begin */
	trc_data1.filep = filep;
	trc_data1.cmd = cmd;
	trc_data1.arg = arg;
	hvr_global_trc(HVR_TRC_MAIN, 
		       HVR_T_DRVCTL_IOCTL_ENTER,
		       &trc_data1, 
		       sizeof(trc_data1));
/*P1010118 end */

	/* Todo:各オペレーションに対応するカーネル関数を作成次第
	 * 呼び出す処理を追加する。
	 */
	switch (cmd) {
	case HVR_CTL_IOCTL_CMD_REPLI_ENABLE:
		rc = hvr_ioctl_repli_enable((void __user *)arg);
		break;
	case HVR_CTL_IOCTL_CMD_REPLI_CREATE:
		rc = hvr_ioctl_repli_create((void __user *)arg);
		break;
/*P1010118 delete */
	case HVR_CTL_IOCTL_CMD_REPLI_ADD:
		rc = hvr_ioctl_repli_add((void __user *)arg);
		break;
/*P1010118 delete */
	case HVR_CTL_IOCTL_CMD_REPLI_ONLINE:
		rc = hvr_ioctl_repli_online((void __user *)arg);
		break;
/*P1010118 delete */
	case HVR_CTL_IOCTL_CMD_REPLI_SYNC:
		rc = hvr_ioctl_repli_sync((void __user *)arg);	/*P1010123*/
		break;
	case HVR_CTL_IOCTL_CMD_REPLI_LIST:
		rc = hvr_ioctl_repli_list((void __user *)arg);	/*P1010118*/
		break;
/* P1010118 begin */
	case HVR_CTL_IOCTL_CMD_REPLI_STATUS:
		rc = hvr_ioctl_repli_status((void __user *)arg);
		break;
/* P1010118 end */
	case HVR_CTL_IOCTL_CMD_REPLI_COMPARE:
		//rc = dummy();
		break;
	case HVR_CTL_IOCTL_CMD_REPLI_CONFIG:
		rc = hvr_ioctl_repli_config((void __user *)arg);
		break;
	case HVR_CTL_IOCTL_CMD_REPLI_RECONNECT_CONFIG:				/*P1021203*/
		rc = hvr_ioctl_repli_reconnect_config((void __user *)arg);	/*P1021203*/
		break;								/*P1021203*/
/*P1010118 delete */
/*P1020690 begin */
	case HVR_CTL_IOCTL_CMD_REPLI_STALE:
		rc = hvr_ioctl_repli_stale((void __user *)arg);
		break;
/* P1020690 end */
	case HVR_CTL_IOCTL_CMD_CLUSTER_ACTIVATE:
		/* activate実行フラグ関数外で切り替える。*/
		/* 急遽入れることになったため、関数外で実施している。
		 * 今後、activate実行フラグを切り替える処理を関数内に入れることも検討する。
		 */	/*P1021258*/
		hvr_cluster_set_activating();	/* activate実行フラグをONにする */	/*P1021258*//*P1021494*/
		rc = hvr_ioctl_cluster_activate((void __user *)arg);
		hvr_cluster_unset_activating();	/* activate実行フラグをOFFにする */	/*P1021258*//*P1021494*/
		break;
/*P1010118 begin */
	case HVR_CTL_IOCTL_CMD_CLUSTER_DEACTIVATE:
		rc = hvr_ioctl_cluster_deactivate((void __user *)arg);
		break;
	case HVR_CTL_IOCTL_CMD_CLUSTER_LIST:
		rc = hvr_ioctl_cluster_list((void __user *)arg);
		break;
/*P1010118 end */
	case HVR_CTL_IOCTL_CMD_CLUSTER_STATUS:
		rc = hvr_ioctl_cluster_status((void __user *)arg); /*P1010118*/
		break;
	case HVR_CTL_IOCTL_CMD_CLUSTER_RECONNECT:			/*P1021203*/
		rc = hvr_ioctl_cluster_reconnect((void __user *)arg);	/*P1021203*/
		break;							/*P1021203*/
	case HVR_CTL_IOCTL_CMD_SETALIAS:
		rc = hvr_ioctl_setalias((void __user *)arg);
		break;
	case HVR_CTL_IOCTL_CMD_LSALIAS:				/*P1010119*/
		rc = hvr_ioctl_vol_lsalias((void __user *)arg);	/*P1010119*/
		break;						/*P1010119*/
/*P1010118 begin */
	case HVR_CTL_IOCTL_CMD_DEVCTL_BLOCKADE:
		rc = hvr_ioctl_devctl_blockade((void __user *)arg);
		break;
	case HVR_CTL_IOCTL_CMD_PERF_START:
		rc = hvr_ioctl_perf_start((void __user *)arg);
		/*P1010419 del*/
		break;
	case HVR_CTL_IOCTL_CMD_PERF_GET:
		rc = hvr_ioctl_perf_get((void __user *)arg);
		/*P1010419 del*/
		break;
/*P1010118 end */
/*P1010123 begin */
	case HVR_CTL_IOCTL_SINGLE_OPEN:
		rc = hvr_ioctl_single_open((void __user *)arg);
		/*P1010419 del*/
		break;
/*P1010123 end */
	case HVR_CTL_IOCTL_CMD_SETPARAM:			/*P1010125*/
		rc = hvr_ioctl_setparam((void __user *)arg);	/*P1010125*/
		break;						/*P1010125*/
	case HVR_CTL_IOCTL_CMD_LSPARAM:				/*P1010131*/
		rc = hvr_ioctl_lsparam((void __user *)arg);	/*P1010131*/
		break;						/*P1010131*/
	default:
		rc = -EINVAL;
		break;
	}

/*P1010118 begin */
	trc_data2.filep = filep;
	trc_data2.cmd = cmd;
	trc_data2.arg = arg;
	trc_data2.rc = rc;
	/* 独自トレースに関数終了を出力 */
	hvr_global_trc(HVR_TRC_MAIN, 
		       HVR_T_DRVCTL_IOCTL_RET,
		       &trc_data2, 
		       sizeof(trc_data2));
/*P1010118 end */

	return (rc);
}

/*P1010123 begin */
/*# ****************************************************************************
HVR_SINGLE_OPENコマンド本体
ユーザから渡された構造体(arg)を読み取り、指定されたレプリケーション擬似デバイスを
排他open状態に設定する。

返り値
  0	 :	正常終了
 -EFAULT :	ユーザバッファにアクセスできない

ロック
 必須条件:	無し
 確保解放:	base_lock, hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること

*******************************************************************************/
int hvr_ioctl_single_open(
        void __user *arg)	/* i : ioctlの引数(ユーザ空間) */
{
	int rc;
	struct hvr_base *base;
	struct hvr_rpl_device *hrdev;
	struct hvr_single_open_arg	inarg;
	struct hvr_t_single_open_cpin	trc_data1;
	struct hvr_t_single_open_cpout	trc_data2;
	struct hvr_t_single_open_err	trc_data3;
	char rplname[HVR_MAX_DEVNAME + 1];
	unsigned long	save_irq;
	struct hvr_dsm_rdev	*dsm_rdev;
	int			dsm_host_id;
	int			self_open_count;
	int			other_open_count;		/*P1010539*/
	int			i;				/*P1010539*/


	base = hvr_get_hvr_base();

	/* 引数をカーネル空間にコピーする */
	rc = copy_from_user((void *)&inarg,
		(void __user *)arg, 
		sizeof(struct hvr_single_open_arg));
	if (rc != 0) {
		/* 独自トレース出力 */
		trc_data1.uarg = (unsigned long)arg;
		trc_data1.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_SINGLE_OPEN_CPIN,
				&trc_data1, sizeof(trc_data1));
		
		return (-EFAULT);
	}

	strncpy(rplname, inarg.rplname, HVR_MAX_DEVNAME);

	/* レプリケーション擬似デバイス名からhrdevを取得する */
	spin_lock_irqsave(&base->base_lock, save_irq);
	hrdev = hvr_get_rdev_by_rpl_devname(rplname);
	spin_unlock_irqrestore(&base->base_lock, save_irq);

	/* hrdevが取得できない場合はエラー */
	if (hrdev == NULL) {
		inarg.rc = RC_ENOENT;
		/* 独自トレースの主要処理面に、エラーを出力する。 */
		trc_data3.uarg = (unsigned long)arg;
		strncpy(trc_data3.rplname,
			rplname, HVR_MAX_DEVNAME);
		trc_data3.hrdev = hrdev;
		trc_data3.arg_rc = inarg.rc;
		trc_data3.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_SINGLE_OPEN_ERR,		/*P1010492*/
				&trc_data3, sizeof(trc_data3));
		goto out1;
	}

	/* rpl_dev_lock(write) */
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, 
			    HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		inarg.rc = RC_DSM_ERR;
		/* 独自トレースの主要処理面に、エラーを出力する。 */
		trc_data3.uarg = (unsigned long)arg;
		strncpy(trc_data3.rplname,
			rplname, HVR_MAX_DEVNAME);
		trc_data3.hrdev = hrdev;
		trc_data3.arg_rc = inarg.rc;
		trc_data3.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_SINGLE_OPEN_ERR,		/*P1010492*/
				&trc_data3, sizeof(trc_data3));
		goto out1;
	}
	dsm_host_id = hvr_get_dsm_host_by_hostname(
			base->self_host.hostname, hrdev->id);
	if (dsm_host_id == -1) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		inarg.rc = RC_DSM_ERR;
		/* 独自トレースの主要処理面に、エラーを出力する。 */
		trc_data3.uarg = (unsigned long)arg;
		strncpy(trc_data3.rplname,
			rplname, HVR_MAX_DEVNAME);
		trc_data3.hrdev = hrdev;
		trc_data3.arg_rc = inarg.rc;
		trc_data3.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_SINGLE_OPEN_ERR,		/*P1010492*/
				&trc_data3, sizeof(trc_data3));
		goto out1;
	}

	/* 自身のopen_countをセット */
	self_open_count = 
		dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].open_count;
/*P1010539 begin*/
	/* 他ホストでのopen_countをセット */
	other_open_count = 0;
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (i != dsm_host_id) {
			if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[i].open_count != 0) {
				other_open_count++;
			}
		}
	}
/*P1010539 end*/
	/* クラスタ間でopen_countが0かどうか */
	rc = hvr_check_dsm_open_count(hrdev);

	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].single_open_flag == 0 && 
		self_open_count == 1 &&				/*P1010539*/
		other_open_count == 0) {			/*P1010539*/
/*P1020801 begin*/
		/* グローバル面をローカル面にコピーする */
		memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
			&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
			sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].single_open_flag = 1;	
		inarg.rc = RC_SUCCESS;
	} else if (rc == 0) { 
		inarg.rc = RC_BADF;
	} else if (rc != 0) { 
		inarg.rc = RC_BUSY;
	} else if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].single_open_flag == 1) { 
		inarg.rc = RC_EXIST;
	}

	if (inarg.rc == RC_SUCCESS){
		dsm_rdev->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
		if (rc != 0) {
			inarg.rc = RC_DSM_ERR;
		}
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

out1:
	/* ユーザ空間へコピーする */
	rc = copy_to_user(arg, &inarg, 
		sizeof(struct hvr_single_open_arg));

	/* もし、コピーが失敗した場合、 */
	if (rc != 0) {
		/* 独自トレースの主要処理面に、エラーを出力する。 */
		trc_data2.uarg = (unsigned long)arg;
		memcpy(trc_data2.rplname, rplname, 
			HVR_MAX_DEVNAME);
		trc_data2.rc = rc;
		trc_data2.arg_rc = inarg.rc;
		hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_SINGLE_OPEN_CPOUT,
				&trc_data2, sizeof(trc_data2));

		return (-EFAULT);
	}
	return (0);					/*P1010492 P1010619*/
}
/*P1010123 end */
