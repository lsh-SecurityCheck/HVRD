/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/* P1010118 add file */

#include <linux/string.h>
#include <linux/errno.h>
#include <linux/list.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include <linux/time.h>
#include <linux/gfp.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>
#include <linux/blk-mq.h>
#include <linux/uaccess.h>

#include "hvr_macros.h"
#include "hvr_perf.h"
#include "hvr_replication_device.h"
#include "hvr_ioctl.h"					/*P1020936*/

/*# ********************************************************************
性能統計情報採取のHVR_CTL_IOCTL_PERF_START処理

返り値
 0: 		成功
 0以外:		失敗

ロック
 必須条件:	無し
 確保解放:	base_lock, hdev_lock
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
int hvr_ioctl_perf_start(
	void __user * arg)	/* i  : ioctlの引数(ユーザ空間) */
{
	int rc;
	int i;
	struct hvr_perf_start_arg start_arg;
	struct hvr_perf_start_arg *uarg;
	struct hvr_perf_start_arg_deventry *start_buf;
	int start_bufsize;


	/* トレース保存 */
	
	/* ユーザ空間内の引数をカーネル空間にコピーする */
	uarg = (struct hvr_perf_start_arg *) arg;
	rc = copy_from_user(&start_arg, uarg,
			    sizeof(struct hvr_perf_start_arg));
	if (rc != 0) {
		/* トレース保存 */
		return (-EFAULT);
	}
	
	/* デバイス数分の配列を確保する */
	start_bufsize = start_arg.deventry_count * 
			sizeof(start_arg.deventry);
	start_buf = (struct hvr_perf_start_arg_deventry *)
			vmalloc(start_bufsize);
	
	if (start_buf == NULL) {
		/* 先頭のエントリにエラーコードを入れておく */
		start_arg.deventry[0].rc = RC_ENOMEM;			/*P1020936*/
		
		/* トレース保存 */
		/* リターンコードの設定 */
		rc = copy_to_user(uarg, &start_arg,
				  sizeof(start_arg));
		if (rc != 0) {
			/* トレース保存 */
			return (-EFAULT);
		}
		return (0);
	}
	memset(start_buf, 0, start_bufsize);

	/* ユーザ空間内のデバイス配列引数をカーネル空間にコピーする */
	rc = copy_from_user(start_buf,
			    &uarg->deventry,
			    start_bufsize);
	if (rc != 0) {
		vfree(start_buf);
		
		/* トレース保存 */
		return (-EFAULT);
	}


	/* デバイス毎に統計情報開始処理を実行する */
	for (i = 0; i < start_arg.deventry_count; i++) {
		rc = hvr_perf_start_device(&start_buf[i],
					   &start_arg);
		if (rc != 0) {
			/* 成功したhdevのperf_info領域は
			 * closeの延長で解放させる。
			 */
			break;
		}
	}
	
	/* 結果をユーザ空間へコピーする */
	rc = copy_to_user(&uarg->deventry,
			  start_buf,
			  start_bufsize);
	if (rc != 0) {
		vfree(start_buf);
		
		/* トレース保存 */
		return (-EFAULT);
	}
	
	/* 配列の領域を解放する */
	vfree(start_buf);
	
	/* トレース保存 */
	return (0);
}



/*# ********************************************************************
デバイス毎に性能統計情報の採取を開始する。

返り値
 0: 		成功
 0以外: 	失敗

ロック
 必須条件:	無し
 確保解放:	reg_lock, hrdev_lock
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
int hvr_perf_start_device(
	struct hvr_perf_start_arg_deventry *start_buf,
			/* io : デバイス毎の実行結果 */
	struct hvr_perf_start_arg *start_arg)
			/* i  : 採取用の情報         */
{
	int i;
	int j;
	int retcode;
	int bufind;
	pid_t pid;
	struct timespec64 now;
	struct hvr_perf_info *perf_info_array[3];
	struct hvr_rpl_device *hrdev;
	struct hvr_vol_device *hvdev;
	unsigned long save_irq;


	retcode = 0;
	bufind  = 0;
	for (i = 0; i < 3; i++) {
		perf_info_array[i] = NULL;
	}
	
	pid = current->pid;
	
	/* トレース保存 */
	
	/* hvr_perf_info構造体の領域を3面分別々に確保する。
	 * 自hrdev用1つとレプリ内VOL用2つ
	 */
	for (i = 0; i < 3; i++) {
		perf_info_array[bufind] =
			(struct hvr_perf_info *)
			vmalloc(sizeof(struct hvr_perf_info));
		
		if (perf_info_array[bufind] == NULL) {
			start_buf->rc = RC_ENOMEM;		/*P1020936*/
			
			/* トレース保存 */
			for (j = 0; j < i; j++) {
				vfree(perf_info_array[j]);
			}
			
			return (-1);
		}
		memset(perf_info_array[bufind], 0,
			sizeof(struct hvr_perf_info));
		bufind++;
	}

	/* hrdevの取得 */
	spin_lock_irqsave(&hvr_dev_reg.reg_lock, save_irq);
	
	hrdev = hvr_get_rdev_by_rpl_devname(start_buf->devname);
	if (hrdev == NULL) {
		spin_unlock_irqrestore(
			&hvr_dev_reg.reg_lock, save_irq);
		
		pr_err("hvr_perf: rpl_device does not exist.\n");
		start_buf->rc = RC_ENOENT;			/*P1020936*/
		retcode = -1;
		goto out;
	}
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), save_irq);
	
	/* 統計情報採取中であるかチェックする */
	spin_lock_irqsave(&hrdev->hrdev_lock, save_irq);
	
	if (hrdev->perf_info != NULL) {
		spin_unlock_irqrestore(
			&hrdev->hrdev_lock, save_irq);
		/* 統計情報採取中 */
		start_buf->rc = RC_BUSY;			/*P1020936*/
		
		/* トレース保存 */
		retcode = -1;
		goto out;
	}
	/* 擬似デバイスを構成するVOLも統計情報採取中であるか
	 * チェックする
	 */
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
		hvdev = hrdev->hvdevs[i];			/*P1010676*/
		if ((hvdev != NULL ) &&
		    (hvdev->perf_info != NULL)) {
			spin_unlock_irqrestore(
				&hrdev->hrdev_lock, save_irq);
			/* 統計情報採取中 */
			start_buf->rc = RC_BUSY;		/*P1020936*/
			
			/* トレース保存 */
			retcode = -1;
			goto out;
		}
	}
	
	/* この時点で成功が確定する */
	ktime_get_real_ts64(&now);
	
	/* perf_info構造体をhrdevに設定する */
	bufind = 0;
	hrdev->perf_info = perf_info_array[bufind];
	perf_info_array[bufind] = NULL;
	
	hrdev->perf_info->span_start_time = now;
	hrdev->perf_info->start_pid = pid;
	hrdev->perf_info->span = start_arg->span;
	hrdev->perf_info->use_range = start_arg->use_range;
	for (i = 0; i < HVR_PERF_BORDER_NUM; i++) {
		hrdev->perf_info->border[i] = 
			start_arg->border[i];
	}
	
	/* 擬似デバイスを構成するVOLに対してもperf_info構造体を設定する */
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
		hvdev = hrdev->hvdevs[i];			/*P1010676*/
		if (hvdev != NULL) {
			bufind++;
			hvdev->perf_info = perf_info_array[bufind];
			perf_info_array[bufind] = NULL;
			hvdev->perf_info->span_start_time = now;
			hvdev->perf_info->start_pid = pid;
			hvdev->perf_info->span = start_arg->span;
			hvdev->perf_info->use_range = start_arg->use_range;
			for (j = 0; j < HVR_PERF_BORDER_NUM; j++) {
				hvdev->perf_info->border[j] =
					start_arg->border[j];
			}
		}
	}
	
	start_buf->rc = 0;
	retcode = 0;
	spin_unlock_irqrestore(&hrdev->hrdev_lock, save_irq);
	
out:
	/* 必要のないperf_info構造体を解放する */
	for (i = 0; i < 3; i++) {
		if (perf_info_array[i] != NULL) {
			vfree(perf_info_array[i]);
		}
	}
	return (retcode);
}


/*# ********************************************************************
性能統計情報採取のHVR_CTL_IOCTL_PERF_GET処理

返り値
 0: 		成功
 0以外: 	失敗

ロック
 必須条件:	無し
 確保解放:	base_lock, hrdev_lock
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
int hvr_ioctl_perf_get(
	void __user * arg)	/* i  : ioctlの引数(ユーザ空間) */
{
	int rc;
	int i;
	int retcode;
	struct hvr_perf_get_arg *uarg;
	struct hvr_perf_get_arg *get_arg;
	struct hvr_perf_get_arg_deventry *get_buf;
	int get_bufsize;


	retcode = 0;
	get_arg = NULL;
	get_buf = NULL;

	/* トレース保存 */

	uarg = (struct hvr_perf_get_arg *)arg;

	/* ユーザ空間内の引数をコピーするためのバッファを確保する */
	get_arg = (struct hvr_perf_get_arg *)
		vmalloc(sizeof(struct hvr_perf_get_arg));
	
	if (get_arg == NULL) {
		/* トレース保存 */
		retcode = RC_ENOMEM;					/*P1020936*/
		
		/* retcodeだけをコピーして返す */
		rc = copy_to_user(&uarg->deventry[0].rc, 
				  &retcode,
				  sizeof(uarg->deventry[0].rc));
		
		/* ユーザバッファへのコピーに失敗したら
		 * ioctl()自体をエラーにする
		 */
		if (rc != 0) {
			/* トレース保存 */
			retcode = -EFAULT;
		} else {
			/* ioctl()自体は成功として返す */
			retcode = 0;
		}
		goto out1;
	}

	/* ユーザ空間内の引数をカーネル空間にコピーする */
	rc = copy_from_user(get_arg, arg,
			    sizeof(struct hvr_perf_get_arg));
	if (rc != 0) {
		/* トレース保存 */
		retcode = -EFAULT;
		goto out2;
	}


	/* デバイス数分の配列を確保する */
	get_bufsize = get_arg->deventry_count * 
			sizeof(get_arg->deventry);

	/* kmallocでは1回の確保で最大256K(xeonでは128k)までしか
	 * 確保できないのでvmallocを使用する。
	 */
	get_buf = (struct hvr_perf_get_arg_deventry *)
			vmalloc(get_bufsize);
	
	if (get_buf == NULL) {
		/* 先頭のエントリにエラーコードを入れておく */
		get_arg->deventry[0].rc = RC_ENOMEM;			/*P1020936*/
		
		/* トレース保存 */
		/* リターン情報の設定 */
		rc = copy_to_user(arg, get_arg,
				  sizeof(struct hvr_perf_get_arg));
		
		if (rc != 0) {
			/* トレース保存 */
			retcode = -EFAULT;
		} else {
			/* ioctl()自体は成功として返す */
			retcode = 0;
		}
		goto out2;
	}

	memset(get_buf, 0, get_bufsize);

	/* ユーザ空間内のデバイス配列引数をカーネル空間にコピーする */
	rc = copy_from_user(get_buf,
			    uarg->deventry,
			    get_bufsize);
	if (rc != 0) {
		/* トレース保存 */
		retcode = -EFAULT;
		goto out3;
	}
	
	/* デバイス毎に統計情報採取処理を実行する */
	for (i = 0; i < get_arg->deventry_count; i++) {
		rc = hvr_perf_get_device(&get_buf[i],
					 get_arg);
		if (rc != 0) {
			break;
		}
	}
	
	/* 結果をユーザ空間へコピーする */
	rc = copy_to_user(uarg->deventry,
			  get_buf,
			  get_bufsize);
	
	if (rc != 0) {
		/* トレース保存 */
		retcode = -EFAULT;
		goto out3;
	}
	
out3:
	if (get_buf != NULL) {
		vfree(get_buf);
	}
out2:
	if (get_arg != NULL) {
		vfree(get_arg);
	}
out1:
	/* トレース保存 */
	return (retcode);
}


/*# ********************************************************************
デバイス毎に性能統計情報を採取する。

返り値
 0    : 成功
 0以外: 失敗

ロック
 必須条件:	無し
 確保解放:	reg_lock, hrdev_lock
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
int hvr_perf_get_device(
	struct hvr_perf_get_arg_deventry *get_buf,
			/* io : デバイス毎の実行結果 */
	struct hvr_perf_get_arg *get_arg)
			/* i  : 採取用の情報 */
{
	int retcode;
	pid_t pid;
	struct timespec64 now;	
//	struct hvr_rpl_device *hrdev;
	struct hvr_vol_device *hvdev;
	unsigned long save_irq;

	/* トレース保存 */
	retcode = 0;

	/* hrdevの取得 */
//	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), save_irq);
	
//	hrdev = hvr_get_rdev_by_rpl_devname(get_buf->rpl_devname);
//	if (hrdev == NULL) {
//		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), save_irq);
//		pr_err("hvr_perf: rpl_device does not exist.\n");
//		get_buf->rc = -ENOENT;
//		
		/* トレース保存 */
//		return (-1);
//	}
	hvdev = hvr_get_vdev_by_alias(get_buf->devname);
	if (hvdev == NULL) {
//		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), save_irq);
		pr_err("hvr_perf: volume does not exist.\n");
		get_buf->rc = RC_ENOENT;			/*P1020936*/
		
		/* トレース保存 */
		return (-1);
	}
//	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), save_irq);

	spin_lock_irqsave(&hvdev->hvdev_lock, save_irq);
	/* 統計情報採取中であるかチェックする */
	pid = current->pid;
	if ((hvdev->perf_info == NULL) ||
	    (hvdev->perf_info != NULL  &&
	     hvdev->perf_info->start_pid != pid)) {
		spin_unlock_irqrestore(&hvdev->hvdev_lock, save_irq);
		pr_err("hvr_perf: Cannot execute because another hvrperf is already running for the same device.volume does not exist.\n");
		get_buf->rc = RC_EINVAL;			/*P1020936*/
		
		/* トレース保存 */
		return (-1);
	}
	
	/* 統計情報を取得する */
	memcpy(&get_buf->ioperf,
	       &hvdev->perf_info->ioperf,
	       sizeof(get_buf->ioperf));
	
	/* 統計情報を取得したので0クリアする */
	memset(&hvdev->perf_info->ioperf, 0, 
		sizeof(hvdev->perf_info->ioperf));
	
	/* 次回の取得開始時刻として現在時刻を設定する */
	ktime_get_real_ts64(&now);
	hvdev->perf_info->span_start_time = now;

	spin_unlock_irqrestore(&hvdev->hvdev_lock, save_irq);
	return (retcode);

}

/*# ********************************************************************
指定した2つの時刻の経過秒を求める

返り値
 指定した2つの時刻の経過秒数

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
int hvr_get_elpsd_time(
	struct timespec64 *now_time,	/* i : 比較対象の時刻(現在) */
	struct timespec64 *old_time,	/* i : 比較対象の時刻(I/O発行時刻) */
	unsigned long *usec)		/*  o: 経過時間(マイクロ秒) */
{
	int elpsd_sec;
	unsigned long elpsd_usec;
	int cmprc;
	
	
	elpsd_sec  = 0;
	elpsd_usec = 0;
	
	cmprc = timespec64_compare(old_time, now_time);
	if (cmprc >= 0) {
		/* I/O発行時刻が現在時刻より未来か同時刻なら
		 * 経過時間は0秒とする 
		 */
		elpsd_sec = 0;
		elpsd_usec = 0;
	} else {
		/* 小数点を切り捨てて経過時間(秒)を求める */
		if (old_time->tv_nsec > now_time->tv_nsec) {
			elpsd_sec = (now_time->tv_sec - 1) - old_time->tv_sec;
		} else {
			elpsd_sec = now_time->tv_sec - old_time->tv_sec;
		}
		
		/* 経過実時間(マイクロ秒)を求める */
		elpsd_usec =
			(now_time->tv_sec -
			 old_time->tv_sec) * USEC_PER_SEC +
			 HVR_NSEC_TO_USEC(now_time->tv_nsec - old_time->tv_nsec);
	}
	
	*usec = elpsd_usec;
	
	return (elpsd_sec);
}
