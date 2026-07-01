/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/* P1010122 add file */

#include <linux/time.h>
#include <linux/timer.h>
#include <linux/jiffies.h>
#include <linux/errno.h>
#include <linux/spinlock.h>
#include <linux/interrupt.h>
#include <linux/fs.h>
#include <linux/list.h>			/* リスト操作用 */
#include <linux/gfp.h>			/* kmalloc()用 */
#include <linux/slab.h>			/* kmalloc()用 */
#include <linux/namei.h>		/* path_lookup()用 */
#include <linux/dcache.h>		/* lookup_one_len()用 */
#include <linux/timer.h>
#include <linux/vmalloc.h>

#include "hvr_ioctl.h"
#include "hvr_control_kern.h"
#include "hvr_macros.h"
#include "hvr_replication_device.h"
#include "hvr_hab.h"
#include "hvr_trace_data.h"
#include "hvr_trace.h"
#include "hvr_dsm.h"
#include "libhvrdl.h"						/*P1020747*/
#include "hvr_raslog.h"
#include "hvr_timer.h"						/*P1021070*/
#include "hvr_iodone.h"						/*P1021397*/
#include "hvr_transport.h"					/*P1021566*/

//#include <hvr_reserve.h>

/* mutex_lock(), mutex_unlock()がロック・アンロックする
 * inode->i_mutexは、Linuxの構造体にあるため、デバッグ情報の
 * 領域が設けられていない。デバッグ機能に対応することができない
 * ため、mutex_lock(), mutex_unlock()のデバッグ用マクロを
 * 解除する。
 */
//#ifdef HSDRVL_DEBUG_LOCK
//#undef mutex_lock
//#undef mutex_unlock
//#endif /*HSDRVL_DEBUG_LOCK*/

static char *hvr_habstat[4] = {
	"rw",		/* HVR_ACC_STATUS_RW */
	"ro",		/* HVR_ACC_STATUS_RO */
	"NA",		/* 存在しないアクセス制御状態 */
	"di"		/* HVR_ACC_STATUS_DISABLE */
};

/* キャラクタデバイス/dev/hsdlctlに対応するメソッド */
static struct file_operations hvr_hab_fops = {
	.owner		= THIS_MODULE,
	.open		= hvr_hsdlctl_open,
	.release	= hvr_hsdlctl_release,
	.read		= hvr_hsdlctl_read,
	.write		= hvr_hsdlctl_write,
};



/*# ****************************************************************************
HA Boosterの初期化を行う

返り値
 0 :		正常終了

ロック
 必須条件:	無し
 確保解放:	i_mutex
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*******************************************************************************/
int hvr_habinit(void)
{
	int rc;					/*! 呼出関数のリターンコード */
	int retcode;				/*! 本関数のリターンコード */
	struct hvr_cgpcntl_array *hcgp_array;	/*! hvr_cgpcntl_array構造体
						 *! のメモリ確保に使う一時変数
						 */
	hvr_path path;				/*! /dev/hsdlctlを示す構造体 */
	struct dentry *dentry;			/*! /dev/hsdlctlのディレクトリ
						 *! エントリを示す構造体
						 */
	struct hvr_t_hab_init trc_data;		/*! 独自トレースに渡す構造体 */
	struct hvr_cgpcntl *hcgp;		/*! 登録先制御グループの管理
						 *! テーブルエントリ
						 */
	int i;					/*! ループ用 */
	struct user_namespace *user_ns;		/*! ユーザー名前空間 */
	struct hvr_base	*base;			/*! base構造体 */


	/* 本関数のリターンコードを0で初期化しておく */
	retcode = 0;
	base = hvr_get_hvr_base();

	/* 制御グループを管理するテーブルにメモリを割当てる */
	hcgp_array = (struct hvr_cgpcntl_array*)vmalloc(
	    sizeof(struct hvr_cgpcntl_array));
	if (hcgp_array == NULL) {
		/* 確保に失敗したら、独自トレースにその旨出力する */
		trc_data.label = 10;
		trc_data.retcode = -ENOMEM;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_HAB_INIT,
		    &trc_data, sizeof(trc_data));
		retcode = -ENOMEM;
		goto error1;
	}
	/* テーブル全体を一旦ゼロクリアする */
	memset(hcgp_array, '\0', sizeof(struct hvr_cgpcntl_array));
	/* アイキャッチの文字列をテーブルにコピーする */
	strncpy(hcgp_array->eyecatch, HVR_HAB_CGPCNTLARRAY_EYECATCH,
	    sizeof(hcgp_array->eyecatch));

	/* 制御グループ単位に保持し、初期化が必要な構造体等を初期化する
	 * ・I/O強制終了処理やレプリオンライン化で使用するタスクレット
	 * ・I/O強制終了処理やレプリオンラインの完了を待ち合わせる
	 *   completion構造体
	 * ・制御グループ毎のロック
	 */
	for (i = 0; i < HVR_HAB_MAXCGPNUM; i++) {
		hcgp = &hcgp_array->hcgp[i];
		/* ワークを初期化する */
		INIT_WORK(&hcgp->cgpcntl_work,			/*P1020726*/
		    hvr_habcgpcntl_work);			/*P1020726*/
		/* completion構造体を初期化する */
		init_completion(&hcgp->cgpcntl_wait);
		/* 制御グループのmutexを初期化する */
		mutex_init(&hcgp->cgpcntl_mutex);		/*P1021013*/
		/* タイムアウトフラグを初期化する */
		atomic_set(&hcgp->timeout_occurred, 0);		/*P1021013*/
		/* 制御グループに属するデバイスをチェインする
		 * list_head構造体を初期化する
		 */
		INIT_LIST_HEAD(&hcgp->cgp_head);
		INIT_LIST_HEAD(&hcgp->cgp_wait_head);
		/* タイマ類を初期化する */
		/* TODO: 1031_SEIR向では無効化。11E_工完版での実装を予定。 */
		// timer_setup(&hcgp->cgpcntl_timer,		/*P1020726*/
		//     hvr_timeout_timer_handle, 0);		/*P1020726*/
		/* パラメタ類を初期化する */
		hcgp->acc_status = HVR_ACC_STATUS_DISABLE;
		hcgp->rw_timeout = HVR_HAB_RWTO_DEFAULT;
		hcgp->disable_timeout = HVR_HAB_DITO_DEFAULT;
		hcgp->use_io_cancel_flag = HVR_HAB_USE_IOCANCEL;

		/* ACCCTL_IO_ERRORのRASLOGを出力できる状態にセットする。 */
		atomic_set(&hcgp->can_log_accctl_io_error_disable, 1);	/*P1020726*/
		atomic_set(&hcgp->can_log_accctl_io_error_ro, 0);	/*P1020726*/
	}

	base->hcgp_array = hcgp_array;

	/* /dev/hsdlctlのデバイス番号をカーネルに登録する */
	rc = alloc_chrdev_region(&hcgp_array->chrdevno, 0, 1,
	    HVR_HAB_CTLDEVNAME);
	if (rc != 0) {
		/* 登録に失敗したら、独自トレースにその旨出力する */
		trc_data.label = 20;
		trc_data.retcode = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_HAB_INIT,
		    &trc_data, sizeof(trc_data));
		retcode = -ENOMEM;
		goto error2;
	}

	/* /dev/hsdlctlをキャラクタデバイスとして登録するための
	 * cdev構造体を初期化し、カーネルにcdev構造体を登録する
	 */
	cdev_init(&hcgp_array->chrcdev, &hvr_hab_fops);
	hcgp_array->chrcdev.owner = THIS_MODULE;
	rc = cdev_add(&hcgp_array->chrcdev, hcgp_array->chrdevno, 1);
	if (rc != 0) {
		/* 登録に失敗したら、独自トレースにその旨出力する */
		trc_data.label = 30;
		trc_data.retcode = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_HAB_INIT,
		    &trc_data, sizeof(trc_data));
		retcode = rc;
		goto error3;
	}

	/* /dev/hsdlctlのpathを取得する */
	memset(&path, 0, sizeof(path));
	rc = HVR_PATH_LOOKUP(HVR_HAB_IFDEVICENAME_FOR_LOOKUP,
		LOOKUP_DIRECTORY, &path);


	if (rc != 0) {
		/* 取得に失敗したら、独自トレースにその旨出力する */
		trc_data.label = 40;
		trc_data.retcode = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_HAB_INIT,
		    &trc_data, sizeof(trc_data));
		retcode = rc;
		goto error3;
	}

	/* lookup_one_len(),vfs_mknod()の実行中はinodeを排他する */
	HVR_INODE_LOCK(HVR_C_dentry(path));

	/* /dev/hsdlctlのディレクトリエントリ構造体を得る */
	dentry = lookup_one_len(HVR_HAB_CTLDEVNAME, HVR_C_dentry(path),
	    strlen(HVR_HAB_CTLDEVNAME));
	rc = PTR_ERR(dentry);
	if (IS_ERR(dentry)) {
		/* inode.i_mutexをアンロックする */
		HVR_INODE_UNLOCK(HVR_C_dentry(path));
		/* 取得に失敗したら、独自トレースにその旨出力する */
		trc_data.label = 50;
		trc_data.retcode = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_HAB_INIT,
		    &trc_data, sizeof(trc_data));
		retcode = rc;
		goto error3;
	}

	user_ns = mnt_user_ns(path.mnt);
	/* /dev/hsdlctlを作成する */
	rc = vfs_mknod(user_ns ,HVR_C_dentry(path)->d_inode, dentry,
	    S_IFCHR|S_IRUSR|S_IWUSR|S_IRGRP|S_IROTH,
	    hcgp_array->chrdevno);

	/* /dev/hsdlctlのディレクトリエントリ参照数を下げる */
	dput(dentry);
	/* inode.i_mutexをアンロックする */
	HVR_INODE_UNLOCK(HVR_C_dentry(path));
	/* /dev/hsdlctlのパス参照数を下げる */
	HVR_C_path_release(&path);
	if (rc != 0) {
		/* /dev/hsdlctlの作成に失敗したら、独自トレースに
		 * その旨出力する
		 */
		trc_data.label = 60;
		trc_data.retcode = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_HAB_INIT,
		    &trc_data, sizeof(trc_data));
		retcode = rc;
		goto error3;
	}

/*P1020747 begin */
	/* アクセス制御用workqueueを割当てる */
	base->cgpcntl_wq = hvr_alloc_workqueue(
		"hvrcgpcntl_wq", 0, 0);
	if (base->cgpcntl_wq == NULL) {
		trc_data.label = 70;
		trc_data.retcode = -ENOMEM;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_HAB_INIT,
		    &trc_data, sizeof(trc_data));
		retcode = -ENOMEM;
		goto error3;
	}
/*P1020747 end */

	return (0);

error3:
	/* cdev構造体を削除する */
	cdev_del(&hcgp_array->chrcdev);
	/* /dev/hsdlctlのデバイス番号をカーネルから削除する */
	unregister_chrdev_region(hcgp_array->chrdevno, 1);
error2:
	vfree(hcgp_array);
error1:
	return (retcode);
}

/*# ****************************************************************************
HA Boosterの終了処理を行う

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	i_mutex
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*******************************************************************************/
void hvr_habterm(void)
{
	int rc;
	hvr_path path;			/*! /dev/hsdlctlを示す構造体 */
	struct dentry *dentry;
	struct user_namespace *user_ns;
	struct hvr_base	*base;		/*! base構造体 */


	base = hvr_get_hvr_base();
	/* /dev/hsdlctlのpathを取得する */
	memset(&path, 0, sizeof(path));

	rc = HVR_PATH_LOOKUP(HVR_HAB_IFDEVICENAME_FOR_LOOKUP, 
		LOOKUP_DIRECTORY, &path);
	if (rc != 0) {
		/* 構造体の取得に失敗したら、以後の処理は出来ないので
		 * そのまま放置してreturnする
		 */
		return;
	}

	/* lookup_one_len(),vfs_unlink()の実行中はinode.i_mutexをロックする */
	HVR_INODE_LOCK(HVR_C_dentry(path));

	/* /dev/hsdlctlのディレクトリエントリ構造体を得る */
	dentry = lookup_one_len(HVR_HAB_CTLDEVNAME, HVR_C_dentry(path),
	    strlen(HVR_HAB_CTLDEVNAME));
	rc = PTR_ERR(dentry);
	if (IS_ERR(dentry)) {
		/* inode.i_mutexをアンロックする */
		HVR_INODE_UNLOCK(HVR_C_dentry(path));
		/* 構造体の取得に失敗したら、以後の処理は出来ないので
		 * そのまま放置してreturnする
		 */
		return;
	}

	/* /dev/hsdlctlファイルを削除する */
	user_ns = mnt_user_ns(path.mnt);
	vfs_unlink(user_ns, HVR_C_dentry(path)->d_inode, dentry, NULL);

	/* /dev/hsdlctlのディレクトリエントリ参照数を下げる */
	dput(dentry);
	/* inode.i_mutexをアンロックする */
	HVR_INODE_UNLOCK(HVR_C_dentry(path));
	/* /dev/hsdlctlのパス参照数を下げる */
	HVR_C_path_release(&path);

	/* cdev構造体を削除する */
	cdev_del(&base->hcgp_array->chrcdev);
	/* /dev/hsdlctlのデバイス番号をカーネルから削除する */
	unregister_chrdev_region(base->hcgp_array->chrdevno, 1);
	/* 制御グループ管理テーブルのメモリを解放する */
	vfree(base->hcgp_array);
	/* アクセス制御用workqueueを解放する */
	hvr_destroy_workqueue(base->cgpcntl_wq);		/*P1020747*/

	return;
}

/*# ****************************************************************************
制御グループへデバイスを登録する

返り値
  0	 :	正常終了
 -ENODEV :	指定したデバイスが見つからない
 -EBUSY	 :	指定したデバイスは制御グループに登録済み

ロック
 必須条件:	無し
 確保解放:	hvr_dev_reg.reg_lock, hvr_rpl_device.hrdev_lock,
 		hvr_cgpcntl.cgpcntl_mutex P10210013
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*******************************************************************************/
int hvr_habregdev(
	int			cgpid,		/* i : 登録先制御グループの
						 *     制御グループID
						 */
	char			*devname)	/* i : 登録対象のデバイス名 */
{
	struct hvr_rpl_device	*hrdev;	/*! 登録対象デバイスのhvr_rpl_device
					 *  構造体のポインタ
					 */
	struct hvr_cgpcntl	*hcgp;	/*! 登録先制御グループの管理テーブル
					 *  エントリ
					 */
	struct hvr_base	*base;		/*! base構造体 */
	unsigned long	irq_reg;	/*! ロック時の割り込みレベル保存用 */
	unsigned long	save_irq;	/*! ロック時の割り込みレベル保存用 */
	unsigned long	save_irq2;	/*! ロック時の割り込みレベル保存用 */
	int		retcode;	/*! 本関数の返り値 */
	struct hvr_t_habreg_nodev	trc_data1;
	struct hvr_t_habreg_ebusy	trc_data2;
	struct hvr_t_habreg_already	trc_data3;
	struct hvr_t_habreg_hab_online	trc_data4;
	int			do_hab_online;	/*! HABのオンライン中フラグ */


	/* 本関数の返り値を初期化 */
	retcode = 0;

	/* デバイス構成・削除のロックを確保する */
	/* hsdではデバイス検索の関数に必要なセマフォアconfig_lockを取得
	 * していたがhvrdでは対応するhvr_get_rdev_by_rpl_devnameで必要
	 * なreg_lockでロックを取得する。 デバイス参照数を設定しないので
	 * ロックは処理の最後に解放する。base_lockのコメントが残っている
	 * 理由についてはhsd_hdev_refのコメント参照。
	 */
//	spin_lock(&hsd_base.base_lock);
	spin_lock_irqsave(&hvr_dev_reg.reg_lock, irq_reg);
	/* 指定されたデバイス名のレプリケーション用擬似デバイスを検索する */
	hrdev = hvr_get_rdev_by_rpl_devname(devname);
	spin_unlock_irqrestore(&hvr_dev_reg.reg_lock, irq_reg); /*暫定対策*//*P1021013*/

	/* もし、hvr_rpl_device構造体が見つからなかったら */
	if (hrdev == NULL) {
		/* 独自トレースに対象デバイスが存在しない旨を出力する */
		strncpy(trc_data1.devname, devname, HVR_MAX_DEVNAME);
		trc_data1.cgpid = cgpid;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_HABREG_NODEV,
		    &trc_data1, sizeof(trc_data1));
		/* デバイスが存在しない旨を示すENODEVを返して終了する */
		retcode = -ENODEV;
		goto error1;
	}
	/* 
	 * 01-02時点でデバイスの参照数の更新をhvrd全体として実施されていない。
	 * 後の更新のため、コメントとして残す。
	 */
//	hsd_hdev_ref(hdev);
//	spin_unlock(&hsd_base.base_lock);

	/* hvr_cgpcntl構造体のポインタを求める */
	base = hvr_get_hvr_base();
	hcgp = &base->hcgp_array->hcgp[cgpid];

	/* hvr_cgpcntl構造体のmutexを確保 */
	mutex_lock(&hcgp->cgpcntl_mutex);			/*P1021013*/

	/* 登録先の制御グループ内のレプリケーション用擬似デバイスが	
	 * habchdev rwによるオンライン処理中か判定する。 
	 * 本来、アクセス制御状態の変更中か否かの判定
	 * (hcgp->cgpcntl_inprg_accchgのチェック)の後に本判定を	
	 * 行うべきであるが、同一スレッドが同時に複数のhrdev_lock
	 * を掛けることを避けるために、本判定を行うhvr_check_
	 * hab_online_inprogress()関数をhrdev_lockの前に呼び出し、
	 * hcgp->cgpcntl_inprg_accchgのチェックの後に
	 * hab_online_inprogress()関数の返り値でエラー判定する。
	 * これは、同一のcgpcntl_mutexの中であるため、
	 * hcgp->cgpcntl_inprg_accchgの値が変わらないことを
	 * 利用している。
	 */
	do_hab_online = hvr_check_hab_online_inprogress(hcgp);

	/* hrdev_lockを確保 */
	spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq2);

	/* もし、見つかったデバイスが制御グループに既に登録されていたら */
	if (hrdev->cgpid != -1) {
		/* 独自トレースに、デバイスが既に制御グループに登録済みで
		 * ある旨を出力する
		 */
		strncpy(trc_data2.devname, devname, HVR_MAX_DEVNAME);
		trc_data2.cgpid_specified = cgpid;
		trc_data2.cgpid_already = hrdev->cgpid;
		/* 独自トレースに出力する */
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_HABREG_EBUSY,
		    &trc_data2, sizeof(trc_data2));
		/* 登録済みを示すEBUSYを返して終了する */
		retcode = -EBUSY;
		goto error2;
	}

	/* 登録先の制御グループがアクセス制御状態の変更中
	 * (ただし、habchdev rwのタイムアウト後のオンライン
	 * 処理中は除く)の場合は、状態変更中のエラー値として
	 * -EALREADYを返して終了する。
	 */
	if (hcgp->cgpcntl_inprg_accchg != 0) {
		/* 独自トレースにアクセス制御状態変更中の旨を出力する */
		strncpy(trc_data3.devname, devname, HVR_MAX_DEVNAME);
		trc_data3.cgpid = cgpid;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_HABREG_ALREADY,
		    &trc_data3, sizeof(trc_data3));
		retcode = -EALREADY;
		goto error2;
	}

	/* 登録先の制御グループ内のレプリケーション用擬似デバイスが
	 * habchdev rwのタイムアウト後もオンライン処理中の場合、
	 * 状態変更中のエラー値として-EALREADYを返す。
	 */
	if (do_hab_online != 0) {
		/* 独自トレースにアクセス制御状態変更中の旨を出力する */
		strncpy(trc_data4.devname, devname, HVR_MAX_DEVNAME);
		trc_data4.cgpid = cgpid;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_HABREG_HAB_ONLINE,
		    &trc_data4, sizeof(trc_data4));
		retcode = -EALREADY;
		goto error2;
	}

	/* 見つかったデバイスのアクセス制御状態を、登録先制御グループと
	 * 同じに設定する。
	 */
	hrdev->cgpid = cgpid;
	hrdev->rdev_cfg_value.acc_status = hcgp->acc_status;

	/* hab_online用のhvr_hab_online_workを登録 */
	INIT_WORK(&hrdev->hab_online_work, hvr_hab_online_work);
	/* completionを初期化 */
	init_completion(&hrdev->hab_rw_wait);

	/* 見つかったデバイスをhcgpの登録済みデバイスのリストに追加する */
	list_add_tail(&hrdev->cgp_list, &hcgp->cgp_head);

	/* hrdev_lockを解放 */
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq2);
	/* hvr_cgpcntl構造体のmutexを解放 */
	mutex_unlock(&hcgp->cgpcntl_mutex);			/*P1021013*/

	/* 
	 * 01-02時点でデバイスの参照数の更新をhvrd全体として実施されていない。
	 * 後の更新のため、コメントとして残す。
	 */
//	spin_lock(&hsd_base.base_lock);
//	hsd_hdev_unref(hdev);
//	spin_unlock(&hsd_base.base_lock);

	/* デバイス構成・削除のロックを解放する */
	/* reg_lockを解放 */
//	spin_unlock_irqrestore(&hvr_dev_reg.reg_lock, irq_reg); 暫定対策P1021013

	return (0);

/* 以降、エラー処理 */
error2:
	/* hrdev_lockを解放 */
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq2);
	/* hvr_cgpcntl構造体のロックを解放 */
	mutex_unlock(&hcgp->cgpcntl_mutex);		/*P1021013*/
	/* 
	 * 01-02時点でデバイスの参照数の更新をhvrd全体として実施されていない。
	 * 後の更新のため、コメントとして残す。
	 */
//	spin_lock(&hsd_base.base_lock);
//	hsd_hdev_unref(hdev);
error1:
//	spin_unlock(&hsd_base.base_lock);
	/* デバイス構成・削除のロックを解放 */
	/* reg_lockを解放 */
//	spin_unlock_irqrestore(&hvr_dev_reg.reg_lock, irq_reg);  暫定対策P1021013

	return (retcode);
}

/*# ****************************************************************************
制御グループからデバイスを登録解除する

返り値
  0	   :	正常終了
 -ENODEV   :	指定したデバイスが制御グループに登録されていない
 		(存在しない場合も含む)
 -EALREADY :	指定したデバイスがアクセス制御状態の変更中

ロック
 必須条件:	無し
 確保解放:	hvr_rpl_device.hrdev_lock,
 		hvr_cgpcntl.cgpcntl_mutex P1021013,
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*******************************************************************************/
int hvr_habunregdev(
	int			cgpid,		/* i : 登録先制御グループの
						 *     制御グループID
						 */
	char			*devname)	/* i : 登録対象のデバイス名 */
{
	struct hvr_rpl_device	*hrdev;	/*! 登録対象デバイスのhvr_rpl_device
					 *! 構造体のポインタ
					 */
	unsigned long	irq_reg;	/*! ロック時の割り込みレベル保存用 */
	unsigned long	save_irq;	/*! ロック時の割り込みレベル保存用 */
	unsigned long	save_irq2;	/*! ロック時の割り込みレベル保存用 */
	struct hvr_cgpcntl	*hcgp;	/* 登録先制御グループの
					 * 管理テーブルエントリ
					 */
	struct hvr_t_habunreg_nodev		trc_data1;
	struct hvr_t_habunreg_notbelong		trc_data2;
	struct hvr_t_habunreg_already		trc_data3;
	struct hvr_t_habunreg_hab_online	trc_data4;
	int		retcode;	/*! 本関数の終了コード */
	int		do_hab_online;	/*! HABのオンライン中フラグ */
	struct hvr_base *base;		/* base構造体 */


	/* 本関数の返り値を初期化 */
	retcode = 0;

	/* reg_lockを確保 */
	spin_lock_irqsave(&hvr_dev_reg.reg_lock, irq_reg);
	/* レプリケーション用擬似デバイスとして検索する */
	hrdev = hvr_get_rdev_by_rpl_devname(devname);
	spin_unlock_irqrestore(&hvr_dev_reg.reg_lock, irq_reg); /*暫定対策*//*P1021013*/

	/* もし、hvr_rpl_device構造体が見つからなかったら */
	if (hrdev == NULL) {
		/* 独自トレースに対象デバイスが存在しない旨を出力する */
		strncpy(trc_data1.devname, devname, HVR_MAX_DEVNAME);
		trc_data1.cgpid = cgpid;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_HABUNREG_NODEV,
		    &trc_data1, sizeof(trc_data1));
		/* 制御グループに登録されていないことを示すENODEVを返して終了する */
		retcode = -ENODEV;
		goto out1;
	}

	base = hvr_get_hvr_base();

	/* hvr_cgpcntl構造体のポインタを求める */
	hcgp = &base->hcgp_array->hcgp[cgpid];

	/* hvr_cgpcntl構造体のmutexを確保 */
	mutex_lock(&hcgp->cgpcntl_mutex);			/*P1021013*/

	/* 登録解除対象のデバイスが登録されている制御グループ内
	 * のレプリケーション用擬似デバイスがhabchdev rwによる
	 * オンライン処理中か判定する。
	 * 本来、アクセス制御状態の変更中か否かの判定
	 * (hcgp->cgpcntl_inprg_accchgのチェック)の後に本判定を
	 * 行うべきであるが、同一スレッドが同時に複数のhrdev_lock
	 * を掛けることを避けるために、本判定を行うhvr_check_
	 * hab_online_inprogress()関数をhrdev_lockの前に呼び出し
	 * hcgp->cgpcntl_inprg_accchgのチェックの後に
	 * hab_online_inprogress()関数の返り値でエラー判定する。
	 * これは、同一のcgpcntl_mutexの中であるため、
	 * hcgp->cgpcntl_inprg_accchgの値が変わらないことを
	 * 利用している。
	 */
	do_hab_online = hvr_check_hab_online_inprogress(hcgp);

	/* hrdev_lockを確保 */
	spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq2);

	/* もし、見つかったデバイスが制御グループに登録されていない場合 */
	if (hrdev->cgpid == -1) {
		/* 独自トレースに対象デバイスが存在しない旨を出力する */
		strncpy(trc_data2.devname, devname, HVR_MAX_DEVNAME);
		trc_data2.cgpid = cgpid;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_HABUNREG_NOTBELONG,
		    &trc_data2, sizeof(trc_data2));
		/* 制御グループに登録されていないことを示すENODEVを返して終了する */
		retcode = -ENODEV;
		goto out2;
	}

	/* 登録解除対象のデバイスが登録されている制御グループが
	 * アクセス制御状態の変更中(ただし、habchdev rwの
	 * タイムアウト後のオンライン処理中は除く)の場合は、
	 * 状態変更中のエラー値として-EALREADYを返して終了する。
	 */
	if (hcgp->cgpcntl_inprg_accchg != 0) {
		/* 独自トレースにアクセス制御状態変更中の旨を出力する */
		strncpy(trc_data3.devname, devname, HVR_MAX_DEVNAME);
		trc_data3.cgpid = cgpid;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_HABUNREG_ALREADY,
		    &trc_data3, sizeof(trc_data3));
		retcode = -EALREADY;
		goto out2;
	}

	/* 登録解除対象のデバイスが登録されている制御グループ内
	 * のレプリケーション用擬似デバイスがhabchdev rwのタイム
	 * アウト後もオンライン処理中の場合、状態変更中の
	 * エラー値として-EALREADYを返す。
	 */
	if (do_hab_online != 0) {
		/* 独自トレースにアクセス制御状態変更中の旨を出力する */
		strncpy(trc_data4.devname, devname, HVR_MAX_DEVNAME);
		trc_data4.cgpid = cgpid;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_HABUNREG_HAB_ONLINE,
		    &trc_data4, sizeof(trc_data4));

		retcode = -EALREADY;
		goto out2;
	}

	/* 見つかったデバイスをhcgpの登録済みデバイスのリストから削除する */
	list_del_init(&hrdev->cgp_list);
	hrdev->rdev_cfg_value.acc_status = HVR_ACC_STATUS_RW;
	hrdev->cgpid = -1;

out2:
	/* hrdev_lockを解放 */
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq2);
	/* hvr_cgpcntl構造体のmutexを解放 */
	mutex_unlock(&hcgp->cgpcntl_mutex);			/*P1021013*/

out1:
	/* reg_lockを解放 */
//	spin_unlock_irqrestore(&hvr_dev_reg.reg_lock, irq_reg); 暫定対策P1021013

	return (retcode);
}

/*# ****************************************************************************
制御グループに属するデバイスのアクセス制御状態をrwに変更する。

返り値
 0 :		正常終了
 -EIO :		入出力エラー
-ETIMEDOUT :	タイムアウトエラー(01-02ではコメントアウト)

ロック
 必須条件:	無し
 確保解放:	hvr_cgpcntl.cgpcntl_mutex P1021013,
		hvr_rpl_device.hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本関数呼び出し前にcgpcntl_inprg_accchgを1に設定している。これにより、本関数
 実行中に制御グループへの登録、登録解除や他のアクセス制御状態の変更は行われない。
 レプリケーション用擬似デバイスのアクセス制御状態をrwに変更する場合には、
 レプリケーション用擬似デバイスをhvr_repli_online_mainでオンラインにする。
  habchdevでのオンラインの判定に失敗した場合、実行前にオンライン状態であっても
 レプリケーション用擬似デバイスはオフラインになる。(hvr_repli_online_main内で
 実施)
 以下の機能は01-02では未実装だが検討し取り込み予定である。

 レプリケーション用擬似デバイスに対してhvrrepliコマンドによるオンラインが実行中
 であった場合には、オンライン処理完了まで本関数内でウェイトして待つ。

*******************************************************************************/
int hvr_habchdev_rw(
	struct hvr_cgpcntl *hcgp,	/* io: rw化対象制御グループの
					 *     管理テーブルへのポインタ
					 */			/*P1021397*/
	int nw_check_skip)					/*P1021397*/
{
	struct list_head *list_next;	/*! オンライン化完了待ちリスト
					 *! 作成用のリストポインタ
					 */
	struct list_head work_list_head;/*! ワーク用のリスト */
	unsigned long	save_irq1;	/*! ロック確保時の割り込みレベル保存用 */
	unsigned long	save_irq2;	/*! ロック確保時の割り込みレベル保存用 */
	unsigned long	jif;		/*! タイムアウトエラーとする時間を格納
					 *! する変数
					 */
	struct hvr_rpl_device	*hrdev;	/*! hvr_rpl_device構造体のポインタ */
	struct hvr_t_habch_wait trc_data1;	/*! 独自トレース用 */
	struct hvr_t_habch_host_disconnect trc_data2;	/*! 独自トレース用 *//*P1021397*/
	struct hvr_base		*base;			/* base構造体 */
	struct hvr_connection *conn;	/*! hvr_connection構造体のポインタ *//*P1021397*/


	save_irq1 = 0;						/*P1021397*/
	/* ワーク用のリストを初期化する */
	INIT_LIST_HEAD(&work_list_head);
	/* base構造体のアドレス取得 */
	base = hvr_get_hvr_base();

	/* hvr_cgpcntl構造体のロックを確保 */
	mutex_lock(&hcgp->cgpcntl_mutex);			/*P1021013*/

	/* アクセス制御状態の変更の結果を格納する変数を初期化する。 */
	hcgp->acc_changed_rc = 0;

	/* タイムアウトする時間を計算し変数に設定する  */
	jif = jiffies + HVR_HAB_MSEC2HZ(hcgp->rw_timeout);

	/* レプリケーション用擬似デバイスへののIOを保留する。 */
//	hsd_suspend_mirror_blkio_belong_cgp(hcgp);

	/* レプリケーション用擬似デバイスへのIOが完了するのを待つ。 */
//	rc_iowait = hsd_wait_for_complete_mirror_blkio_belong_cgp(
//	    hcgp, jif, &save_irq1);
	/*! 完了待ちの結果は、アクセス制御状態のrw化の後に行う。*/

	/* 制御グループに属するレプリケーション用擬似デバイスに
	 * 関して、mrmng_update_wait_headに接続されたmcmndを
	 * mrmng_req_headに戻す。また、使用されているdirty_mng
	 * 構造体を未使用状態にする。
	 */
//	hsd_move_mcmnd_and_free_dirty_belong_cgp(hcgp);

	/*P1020726 begin */
	/* 制御グループに属する全てのデバイスのアクセス制御状態を変更する。
	 * suspendの処理が未実装なのでwhileを分けないので、リストも作成する
	 */
	list_next = hcgp->cgp_head.next;
	while (list_next != &hcgp->cgp_head) {
		hrdev = list_entry(list_next, struct hvr_rpl_device,
		    cgp_list);
		/* hrdev_lockを確保する */
		spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq2);

		/* アクセス制御をrwに変更する */
		hrdev->rdev_cfg_value.acc_status = HVR_ACC_STATUS_RW;

		/* online対象のデバイスをワークリストに追加 */
		list_add_tail(&hrdev->cgp_wait_list, &work_list_head);
		
		/* hrdev_lockを解放する */
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq2);
		list_next = list_next->next;
	}

	/* デバイスのアクセス制御状態をrwに変更後、IO完了待ちの
	 * 結果を判定する。
	 */
//	if (rc_iowait != 0) {
//		hcgp->acc_changed_rc = rc_iowait;
//		goto error2;
//	}

/*P1021397 begin*/
	/* HAモニタからrw_s化を要求されたため、待機系ホストとの
	 * 通信を切断し、DSMロックでのホスト間通信は行わないようにする。
	 */
	if (nw_check_skip == 1) {
		spin_lock_irqsave(&base->base_lock, save_irq1);
		
		/* 待機系ホストを特定する */
		conn = hvr_get_connection_to_remote_2host();
		if (conn != NULL) {
			/* 該当するconnのホストを切り離す。 */
			hvr_host_disconnect(conn);
			
			trc_data2.hcgp = hcgp;
			trc_data2.conn = conn;
			trc_data2.line_num = __LINE__;
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_HABCH_HOST_DISCONNECT,
				&trc_data2, sizeof(trc_data2));
			
			/*! 該当するconnがない場合はここでホスト切り離しはせず
			 *  オンライン処理を実行する。
			 */
		}
		spin_unlock_irqrestore(&base->base_lock, save_irq1);
	}
/*P1021397 end*/
	/* レプリケーション用擬似デバイスのオンライン処理を発行。
	 * ワークリストに登録したデバイスに対してオンライン処理を実行する。 
	 */
	while (list_empty(&work_list_head) == 0) {
		list_next = work_list_head.next;
		hrdev = list_entry(list_next,
			struct hvr_rpl_device, cgp_wait_list);
		/* 参照したらリストから削除 */
		list_del_init(list_next);
		/* hrdev_lockを確保する */
		spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq2);

		/* オンライン処理完了待ちキューにキューイングし、処理完了時に
		 * スケジュールしてもらうためのフラグを設定する
		 */
		hrdev->cgpcntl_work_req_flag = 1;
		
/*P1021397 begin*/
		/* HAモニタからrw_s化要求された場合、
		 * DSMロックでのホスト間通信は行わないようにするため
		 * 制御グループに登録している擬似デバイスを切り離す。
		 */
		if (nw_check_skip == 1) {
			hvr_split_rpl_device_force(hrdev);
		}
/*P1021397 end*/
		/* 制御グループの待機デバイスのリストに追加 */
		list_add_tail(&hrdev->cgp_wait_list, &hcgp->cgp_wait_head);

		/* hrdev_lockを解放する */
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq2);

		/* オンライン処理をwork_queue 経由で実施*/
		hvr_hab_online_wq_submit(hrdev);

		/* 次のデバイスへ */
		list_next = list_next->next;
	}		
	/*P1020726 end */

	/* TODO: Readを分離した場合は必要になるのでコメントアウトで残す。 */
	/* レプリケーション用擬似デバイスのオンライン処理に先立ち全ての
	 * レプリケーション用擬似デバイスのオンライン処理中フラグをONに設定する
	 */
	list_next = hcgp->cgp_head.next;			/*P1021130*/
	while (list_next != &hcgp->cgp_head) {			/*P1021130*/
		hrdev = list_entry(list_next, struct hvr_rpl_device,	/*P1021130*/
		    cgp_list);					/*P1021130*/
		/* hrdev_lockを確保する */
		spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq2);	/*P1021130*/

	/* オンライン処理中フラグを設定したレプリケーション用擬似
	 * デバイスをワークキューに接続する
	 */
//			/* delete/change -n実行済の場合、
//			 * オンラインを実施しない。
//			 */
//			if (hdev->minfo.minfo_mirror.pending_exe != 0) {
//				hcgp->acc_changed_rc = -EIO;
//				spin_unlock_irqrestore(
//				    hdev->hdev_lock, save_irq2);
//				trc_data2.hcgp = hcgp;
//				trc_data2.hdev = hdev;
//				trc_data2.pending_exe = 
//				    hdev->minfo.minfo_mirror.pending_exe;
//				hsd_global_trc(HSDRVL_TRC_MAIN,
//				    HSDRVL_T_HABCH_ROOTFS_PENDING,
//				    &trc_data2, sizeof(trc_data2));
//				list_next = list_next->next;
//				continue;
//			}
//			
			/* habchdev rwのオンライン実行回数を1回増やす。 */
			hrdev->hab_online_count++;		/*P1021130*/

			/* HABのオンライン処理をsuspendする要求がある場合、 */
//			while (hrdev->hab_online_suspend_count > 0) {
				/* HA Boosterがオンライン完了を待っていることを
				 * 示すフラグをONに設定する
				 */
//				hrdev->hab_online_pending =
//					HVR_ONLINE_PENDING_ON;

				/* ロックを解放し、先行のオンライン完了まで
				 * ウェイトする。
				 */
//				spin_unlock_irqrestore(&(hrdev->hrdev_lock),
//					save_irq2);
//				spin_unlock_irqrestore(&hcgp->cgpcntl_lock,
//					save_irq1);

//				hvr_wait_for_completion(&hrdev->hab_online_wait);
				
//				spin_lock_irqsave(&hcgp->cgpcntl_lock,
//					save_irq1);

//				/* タイムアウト時間に達していたら、タイムアウト
//				 * を設定し、エラー終了処理へ
//				 */
//				/*! time_afterは第1引数が第2引数より後なら真 */
//				/*! コマンドのオンライン処理が遅延するとタイム
//				 * アウト時間を超過してしまうが、通常運用で
//				 * hsdmirrorコマンドとHA Boosterのオンラインが
//				 * 競合することは無いので影響は無い。
//				 */
//				if ((hcgp->rw_timeout > 0) &&
//				    (time_after(jiffies, jif) != 0)) {
//					hcgp->acc_changed_rc = -ETIMEDOUT;
//					goto error2;
//				}
//				spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq2);

				/* HA Boosterがオンライン完了を待っていることを
				 * 示すフラグをOFFに設定する
				 */
//				hrdev->hab_online_pending =
//					HVR_ONLINE_PENDING_OFF;
//			}

			/* オンライン中はオンライン処理の中で実施されるので、こちらで一旦設定しない。 */
//			spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq2);
//			spin_unlock_irqrestore(&hcgp->cgpcntl_lock,  save_irq1);
//			/* rpl_dev_lock(write) */
//			dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
//			rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
//			if (rc != 0) {
//				spin_lock_irqsave(&hcgp->cgpcntl_lock, save_irq1);	/*P1010657*/
//				continue;
//			}
//			/* オンライン処理中フラグをONにする */
//			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].online_inprogress = HVR_ONLINE_INPROGRESS_ON_HAB;
//			/* updateする */
//			dsm_rdev->seqno++;
//			rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
//			if (rc != 0) {
//				hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
//				spin_lock_irqsave(&hcgp->cgpcntl_lock, save_irq1);	/*P1010657*/
//				continue;
//			}
//			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
//			spin_lock_irqsave(&hcgp->cgpcntl_lock, save_irq1);
//			spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq2);
//
//			hsd_suspend_mirror_blkio(hdev);
//			
			/* オンライン処理中フラグを設定したレプリケーション用擬似
			 * デバイスをワークキューに接続する
			 */
//			list_add_tail(&hrdev->cgp_wait_list, &work_list_head);
//		}
		/* hrdev_lockを解放する */			/*P1021130*/
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq2);	/*P1021130*/
		list_next = list_next->next;			/*P1021130*/
	}							/*P1021130*/

	/* 保留していたレプリケーション用擬似デバイスのオンライン処理を行う */
//	while (list_empty(&work_list_head) == 0) {
//		list_next = work_list_head.next;
//		hrdev = list_entry(list_next,
//			struct hvr_rpl_device, cgp_wait_list);
//		list_del_init(list_next);

//#if (HSDRVL_FC_HBA_SUPPORT_LEVEL >= HSDRVL_FIVE_RX_SUPPORT)
//		/* 管理領域更新用のI/O資源確保を予約。
//		 * 確保済資源が無い場合は待機する。
//		 * I/O完了(割り込みコンテキスト)内で
//		 * メモリ確保を伴う待機処理は実施できないため
//		 * 排他解除と割り込み許可をした上で事前予約する。
//		 * 以下のOnline処理の完了時に予約解放する
//		 *  - 本関数内(I/O失敗によるOnline不可)
//		 *  - hsd_hab_online_mrrchk(管理領域更新不要でOnlineまたはOnline失敗)
//		 *  - hsd_hab_online_mrmng_complete(管理領域更新実施後)
//		 *  - hsd_release_mirror_delayed(管理領域更新実施後)
//		 */
//		spin_unlock_irqrestore(&hcgp->cgpcntl_lock, save_irq1);
//		hsdrvl_mq_reserve_mrmng_rqs_wait(hdev, HSDRVL_REQ_OP_SCSI_OUT);
//		spin_lock_irqsave(&hcgp->cgpcntl_lock, save_irq1);
//#endif
		/* hrdev_lockを確保する */
//		spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq2);

		/* オンライン処理完了待ちキューにキューイングし、処理完了時に
		 * タスクレットをスケジュールしてもらうためのフラグを設定する
		 */
//		list_add_tail(&hrdev->cgp_wait_list, &hcgp->cgp_wait_head);
//		hrdev->cgpcntl_tasklet_req_flag = 1;

		/* レプリを構成するVOLに、オンラインのためのI/O発行中を設定する。
		 * （I/O発行時にhrdev_lockが外れるため、レプリを構成する全ての
		 *  VOLにここで発行中を設定する。
		 */

		 /* hrdev_lockを解放しI/O発行 */
//		spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq2);

//		for (i = 0; i < HVR_MAXREPLI; i++) {
//			hvdev[i] = hrdev->hvdevs[i];		/*P1010676*/
//			if (hvdev[i] != NULL) {
//				hvdev[i]->hab_online_io_flag = 1;
//			}
//		}

		/* I/O発行に成功したVOL数を数えるためのカウンタを0クリアする */
//		succcnt = 0;

		/* レプリを構成するVOLにオンラインのためのI/Oを発行する */
//		for (i = 0; i < HVR_MAXREPLI; i++) {
//			if (hvdev[i] == NULL) {
//				continue;
//			}
//
//			/* レプリケーション用擬似デバイスのリザーブ機能が
//			 * 有効な場合、
//			 */
//			if (hdev->mirror_cfg_value.reserve_policy == 1) {
//				/* レプリケーション用擬似デバイスに属しているLUを
//				 * リザーブする。
//				 */
//				spin_unlock_irqrestore(hdev->hdev_lock,
//					save_irq2);
//				spin_unlock_irqrestore(&hcgp->cgpcntl_lock,
//					save_irq1);
//				rc = hsd_reserve_lu_in_mirror(hdevR[i]);
//				spin_lock_irqsave(&hcgp->cgpcntl_lock,
//					save_irq1);
//				spin_lock_irqsave(hdev->hdev_lock, save_irq2);
//
//				/* リザーブの結果を判定する。 */
//				if (rc != 0) {
//					/* リザーブに失敗したら、Read発行中の
//					 * 状態を解除し、Read結果をエラーと
//					 * みなす。
//					 */
//					hdevR[i]->minfo.minfo_lu.hab_online_io_flag = 0;
//					hdevR[i]->minfo.minfo_lu.hab_online_io_result = -EIO;
//
//					/* 次のLUに進む。
//					 * またはループを抜ける。
//					 */
//					continue;
//				}
//			}
//
//
//			/* hrdev_lockを解放しI/O発行 */
//			spin_unlock_irqrestore(&(hrdev->hrdev_lock),
//				save_irq2);
//#if HSDRVL_FC_HBA_SUPPORT_LEVEL >= HSDRVL_FIVE_RX_SUPPORT
//			/* FIVE-RX版の場合、IO発行処理のblk_get_requestで
//			 * 割り込み禁止のまま待ちとなるため、cgpcntl_lockを
//			 * 一時的に解放する。FIVE-FX版では待ち状態にはならない。
//			 */
//			spin_unlock_irqrestore(&hcgp->cgpcntl_lock, save_irq1);
//#endif
//			/* cluster_lock(read) */
//			dsm_cluster = &base->dsm_table->dsm_cluster;
//			rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
//			if (rc != 0) {
//				hcgp->acc_changed_rc = -EIO;
//				continue;
//			}
//			/* レプリケーション管理テーブルのlbaを求める */
//			mng_lba = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].
//					vdev_dsm[hvdev[i]->dev_id].rplmng_lba;
//			hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
//
//			mngsize = (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM)
//			  + sizeof(struct hvr_dirty_record_area);
//			 
//			/* 01-01ではメモリ上のactivityだけをonlineにするため、
//			 * 管理領域へのIOは行っていない★
//			 * 正式サポート時は管理領域にIOを発行しオンライン化する
//			 */
//			rc = hvr_hab_rpl_mng_io(hvdev[i], mng_lba,
//			    (char*)hvdev[i]->hab_mrmng,
//			    mngsize);
//
//#if HSDRVL_FC_HBA_SUPPORT_LEVEL >= HSDRVL_FIVE_RX_SUPPORT
//			spin_lock_irqsave(&hcgp->cgpcntl_lock, save_irq1);
//#endif
//			/* hrdev_lockを再確保する */
//			spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq2);
//
//			/* I/Oの発行結果が、*/
//			if (rc == 0) {
//				/* 成功ならI/O発行に成功したLU数を+1 */
//				succcnt++;
//			} else {
//				/* 失敗ならI/O発行中を解除し、I/O結果に-EIOを
//				 * 設定する。
//				 */
//				hvdev[i]->hab_online_io_flag = 0;
//				hvdev[i]->hab_online_io_result = -EIO;
//			}
//		}

//		spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq2);
		/* rpl_dev_lock(write) */
//		dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
//		rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
//		if (rc != 0) {
//			hcgp->acc_changed_rc = -EIO;
//			continue;
//		}
//		dsm_host_id = hvr_get_dsm_host_by_hostname(base->self_host.hostname, hrdev->id);
//		if (dsm_host_id == -1) {
//			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
//			hcgp->acc_changed_rc = -EIO;
//			continue;
//		}
//
//		/* レプリケーションを構成する全てのVOLへのI/O発行に失敗した場合、*/
//		if (succcnt == 0) {
//			/* オンライン化失敗のRASLOGを出力する */
//			hsd_log_mirror_online_faild(hdev);

			/* レプリケーション用擬似デバイスをオフラインにする。
			 * オンライン状態からオフラインにする場合には、
			 * ドライバ内に保留している要求をエラーにしてから
			 * オフラインにする。
			 */
			/*! hsd_hab_online_mrrchk()を呼ばずに、オンラインを
			 * 失敗させるので、ここでオフラインを設定する。
			 */
//			if (hdev->minfo.minfo_mirror.activity ==
//				HSDRVL_MIRROR_ACT_ONLINE) {
//				hsd_hab_online_req_error(hdev);
//			}

//			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rdev_each_host[dsm_host_id].activity
//				= HVR_RPL_ACT_OFFLINE;

//			/* レプリケーションに属しているVOLをリリースする。 */
//			spin_unlock_irqrestore(hdev->hdev_lock, save_irq2);
//			spin_unlock_irqrestore(&hcgp->cgpcntl_lock, save_irq1);
//			hsd_release_mirror(hdev);
//			spin_lock_irqsave(&hcgp->cgpcntl_lock, save_irq1);
//			spin_lock_irqsave(hdev->hdev_lock, save_irq2);
//
//			/*! リリースのIOがエラーでも処理は変わらないので、
//			 * エラー判定は行わない。なお、独自トレースは、
//			 * 呼び出し先の中で出力されている。
//			 */
//
			/* オンライン処理中フラグをOFFにする */
//			dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].online_inprogress =
//				HVR_ONLINE_INPROGRESS_OFF;

//#if (HSDRVL_FC_HBA_SUPPORT_LEVEL >= HSDRVL_FIVE_RX_SUPPORT)
//			/* 管理領域更新用に仮予約した資源を解放する */
//			hsdrvl_mq_release_mrmng_rqs(hdev);
//#endif
//			hsd_restart_mirror_blkio(hdev);
//
			/* オンライン失敗を設定する。 */
//			hcgp->acc_changed_rc = -EIO;

		/* 1つ以上のVOLへのI/O発行に成功し、全てのVOLへのI/Oが完了
		 * している場合、本関数からオンライン化を行う
		 */
//		} else if (((hvdev[0] == NULL) ||
//		     ((hvdev[0] != NULL) &&
//		      (hvdev[0]->hab_online_io_flag == 0))) &&
//		    ((hvdev[1] == NULL) ||
//		     ((hvdev[1] != NULL) &&
//		      (hvdev[1]->hab_online_io_flag == 0)))) {
			/* オンライン処理中フラグがONなら、レプリケーション用擬似
			 * デバイスのオンライン判定処理を呼出す
			 */
//			if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].online_inprogress ==
//				HVR_ONLINE_INPROGRESS_ON_HAB) {

				/* 暫定で無条件にオンライン化している
				 * オンライン化の条件が整理されたらhvr_hab_online_rplchkを
				 * 実装しオンライン化可能な時だけオンライン化する★
				 */
//				dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rdev_each_host[dsm_host_id].activity
//						= HVR_RPL_ACT_ONLINE_PRIMARY;
//				hsd_hab_online_mrrchk(NULL,
//					hdev, hdevR[0], hdevR[1]);
//			}

			/* オンライン失敗なら、 */
			/*! (オンライン処理中フラグがオフでデバイスの状態
			 * がオフラインならオンライン失敗と判断する)
			 */
//			if ((dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].online_inprogress ==
//				HVR_ONLINE_INPROGRESS_OFF) &&
//			    (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity ==
//				HVR_RPL_ACT_OFFLINE)) {
//
//				/* オンライン失敗を設定する */
//				hcgp->acc_changed_rc = -EIO;
//			}
//		}

		/* updateする */
//		dsm_rdev->seqno++;
//		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
//		if (rc != 0) {
//			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
//			hcgp->acc_changed_rc = -EIO;
//			continue;
//		}
//		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
//	}

	/* オンラインに失敗したデバイスがあれば、エラー終了処理へ */
//	if (hcgp->acc_changed_rc == -EIO) {
//		goto error1;
//	}

	/*P1020726 begin */
	/* オンライン処理完了待ちキューにオンライン完了待ちのデバイスがあれば
	 * タイマーを設定し、ウェイトする。なければ、リターンする。
	 * list_emptyはリストが空であるかどうかを判定する。空の場合1を返す。
	 */
	if (list_empty(&hcgp->cgp_wait_head) == 0) {
		/* HA Boosterがオンライン完了を待っていることを示すフラグを
		 * 設定する
		 */
		hcgp->cgpcntl_waiting_flag = 1;

		/* TODO: 01-02では対象外のため、コメントアウト */
		/* online化のタイムアウト判定用のタイマを作成・起動する */
//		if (hcgp->rw_timeout > 0) {
//			/* hvr_timeout_timer_handle()をタイマへ登録する */
//			hcgp->cgpcntl_timer.expires = jiffies +
//			    HVR_HAB_MSEC2HZ(hcgp->rw_timeout);
//			add_timer(&hcgp->cgpcntl_timer);
//		}
		/* hvr_cgpcntl構造体のロックを解放 */
		mutex_unlock(&hcgp->cgpcntl_mutex);		/*P1021013*/

		/* これからwaitに入る旨を独自トレースに出力する */
		trc_data1.hcgp = hcgp;
		hvr_global_trc(HVR_TRC_MAIN,
		    HVR_T_HABCH_WAIT,
		    &trc_data1, sizeof(trc_data1));

		/* オンライン化処理が完了するか、タイムアウトするまで
		 * ウェイトする
		 */
		hvr_wait_for_completion(&hcgp->cgpcntl_wait);
		/* TODO: 01-02では対象外のため、コメントアウト */
//		del_timer_sync(&hcgp->cgpcntl_timer);

	} else {

		/* hvr_cgpcntl構造体のロックを解放 */
		mutex_unlock(&hcgp->cgpcntl_mutex);		/*P1021013*/

	}
	/*P1020726 end */

	/* sdMへのIOの保留を解除する。 */
//	spin_lock_irqsave(&hcgp->cgpcntl_lock, save_irq1);
//	hsd_restart_mirror_blkio_belong_cgp(hcgp);
//	spin_unlock_irqrestore(&hcgp->cgpcntl_lock, save_irq1);

	/* 返り値にrw化の結果を設定しリターンする */
	return (hcgp->acc_changed_rc);

//error2:
//	/* タイムアウトでオンライン化のI/Oを発行する前に終了する場合には
//	 * 制御グループに属する全てのデバイスをオフラインにする
//	 */
//	list_next = hcgp->cgp_head.next;
//	while (list_next != &hcgp->cgp_head) {
//		hdev = list_entry(list_next,
//			struct hsdrvl_device, cgp_list);
//		/* hdev_lockを確保する */
//		spin_lock_irqsave(hdev->hdev_lock, save_irq2);
//		if ((HSDRVL_IS_MIRROR(hdev->disk_type)) &&
//		    (hdev->minfo.minfo_mirror.mrmng_offset ==
//		    HSDRVL_MIRROR_MNG_OFFSET_NO_ROOTFS)) {
//			/* オンライン化失敗のRASLOGを出力する */
//			hsd_log_mirror_online_faild(hdev);
//
//			/* オンライン状態からオフラインにする場合には、
//			 * ドライバ内に保留している要求をエラーにしてから
//			 * オフラインにする。
//			 */
//			if (hdev->minfo.minfo_mirror.activity ==
//				HSDRVL_MIRROR_ACT_ONLINE) {
//				hsd_hab_online_req_error(hdev);
//			}
//			hdev->minfo.minfo_mirror.activity =
//				HSDRVL_MIRROR_ACT_OFFLINE;
//
//			/* ミラーに属しているLUをリリースする。 */
//			spin_unlock_irqrestore(hdev->hdev_lock, save_irq2);
//			spin_unlock_irqrestore(&hcgp->cgpcntl_lock, save_irq1);
//			hsd_release_mirror(hdev);
//			spin_lock_irqsave(&hcgp->cgpcntl_lock, save_irq1);
//			spin_lock_irqsave(hdev->hdev_lock, save_irq2);
//
//			/*! リリースのIOがエラーでも処理は変わらないので、
//			 * エラー判定は行わない。なお、独自トレースは、
//			 * 呼び出し先の中で出力されている。
//			 */
//
//		}
//		/* hdev_lockを解放する */
//		spin_unlock_irqrestore(hdev->hdev_lock,
//			save_irq2);
//		list_next = list_next->next;
//	}
//
//	/* ワークキューに接続されたデバイスの後始末を行う */
//	while (list_empty(&work_list_head) == 0) {
//		list_next = work_list_head.next;
//		hdev = list_entry(list_next,
//			struct hsdrvl_device, cgp_wait_list);
//
//		list_del_init(list_next);
//
//		/* hdev_lockを確保する */
//		spin_lock_irqsave(hdev->hdev_lock, save_irq2);
//
//		/* オンライン処理中フラグをOFFに戻す */
//		hdev->minfo.minfo_mirror.online_inprogress =
//			HSDRVL_ONLINE_INPROGRESS_OFF;
//
//		hsd_restart_mirror_blkio(hdev);
//
//		/* hdev_lockを解放する */
//		spin_unlock_irqrestore(hdev->hdev_lock, save_irq2);
//	}
//
//error1:
	/* オンライン処理完了待ちキューに接続されたデバイスの後始末を行う */
//	while (list_empty(&hcgp->cgp_wait_head) == 0) {
//		list_next = hcgp->cgp_wait_head.next;
//		hrdev = list_entry(list_next, 
//			struct hvr_rpl_device, cgp_wait_list);
//
//		list_del_init(list_next);
//
//		/* hrdev_lockを確保する */
//		spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq2);
//
//		/* タスクレットがスケジュールされないようにする */
//		hrdev->cgpcntl_tasklet_req_flag = 0 ;
//
//		/* hrdev_lockを解放する */
//		spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq2);
//	}

//		list_del_init(list_next);

		/* hrdev_lockを確保する */
//		spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq2);

		/* タスクレットがスケジュールされないようにする */
//		hrdev->cgpcntl_workqueue_req_flag = 0;

		/* hrdev_lockを解放する */
//		spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq2);
//	}

//	/* sdMへのIOの保留を解除する。 */
//	hsd_restart_mirror_blkio_belong_cgp(hcgp);

	/* hvr_cgpcntl構造体のロックを解放 */
//	spin_unlock_irqrestore(&hcgp->cgpcntl_lock, save_irq1);

	/* 返り値にrw化の結果を設定しリターンする */
//	return (hcgp->acc_changed_rc);
}

/*# ****************************************************************************
制御グループのに属するデバイスのアクセス制御状態をdisableに変更する

返り値
 0 :		正常終了

ロック
 必須条件:	無し
 確保解放:	hvr_rpl_device.hrdev_lock, hvr_cgpcntl.cgpcntl_mutex P1021013
 		hvdev->hvdev_lock, hndev->hndev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*******************************************************************************/
int hvr_habchdev_disable(
	struct hvr_cgpcntl	*hcgp)		/* io: 設定対象制御グループの
						 *     管理テーブルエントリ
						 */
{
	struct list_head	*list_next;	/*! リセット完了待ちリスト
						 *! 作成用のリストポインタ
						 */
	struct list_head	*list_next_next;/*! リセット完了待ちリスト
						 *! 作成用のリストポインタ
						 */
	unsigned long		save_irq1;	/*! ロック確保時の割り込み
						 *! レベル保存用
						 */
	unsigned long		save_irq2;	/*! ロック確保時の割り込み
						 *! レベル保存用
						 */
	struct hvr_rpl_device	*hrdev;		/*! hvrRのhvr_rpl_device構造体の
						 *! ポインタ
						 */
	int			rc;		/*! 呼出した関数の返却値 */
	int			queueddev;	/*! 待ちリストに繋いだデバイス数 */
	struct hvr_t_habch_wait trc_data1;	/*! 独自トレース用 */

	struct hvr_vol_device	*hvdev;	/*! ローカルボリュームのvdev */ /*P1020805*/
/*P1021245 delete*/

	struct hvr_base		*base;				/*P1020808*/

/*P1021245 begin*/
	int i;					/* ループ用変数 */
	int cgpid;
	struct list_head	list_he;
	struct hvr_nvme_device *hndev;


	base = hvr_get_hvr_base();
/*P1021245 end*/
/*P1021245 delete*/

	/* hvr_cgpcntl構造体のロックを確保 */
	mutex_lock(&hcgp->cgpcntl_mutex);			/*P1021013*/

	/* ワーク中で使用するリターンコード変数を初期化する */
	hcgp->acc_changed_rc = 0;

	/* 待ちリストに繋いだデバイス数のカウンタを0にリセットする */
	queueddev = 0;

	/* リセット対象NVMeデバイスのリストを初期化する */	/*P1021245*/
	INIT_LIST_HEAD(&list_he);				/*P1021245*/

	/* 一旦、制御グループに属するデバイス全部をcgp_wait_listに追加して、
	 * チェインを完成させる。アクセス制御状態の設定もこのループ内で行い、
	 * リセット要求は次のループで行う
	 */
	list_next = hcgp->cgp_head.next;
	while (list_next != &hcgp->cgp_head) {
		hrdev = list_entry(list_next, struct hvr_rpl_device,
		    cgp_list);
		/* hrdev_lockを確保する */
		spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq2);
		hrdev->rdev_cfg_value.acc_status =
		    HVR_ACC_STATUS_DISABLE;

/*P1020803 begin*/
		/* hrdevに対しdisable処理中フラグをセットする*/
		hrdev->hab_disable_in_progress = 1;
		/* disable失敗フラグを初期化する */
		hrdev->hab_disable_has_error = 0;
/*P1020803 end*/

		/* cgp_wait_headのチェインに追加する */
		list_add_tail(&hrdev->cgp_wait_list, &hcgp->cgp_wait_head);

		/* I/O強制終了処理完了時にワークをスケジュール
		 * するよう、フラグを立てる
		 */
		hrdev->cgpcntl_work_req_flag = 1;		/*P1020726*/

/*P1021245 delete*/

		/* hrdev_lockを解放する */
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq2);
		list_next = list_next->next;
	}

	/* TODO: 1031_SEIR向では無効化。11E_工完版での実装を予定。 */
	/* disable化のタイムアウト判定用のタイマを作成・起動する */
	// if (hcgp->disable_timeout > 0) {
	// 	/* hvr_timeout_timer_handle()をタイマへ登録する */
	// 	hcgp->cgpcntl_timer.expires = jiffies +
	// 	    HVR_HAB_MSEC2HZ(hcgp->disable_timeout);
	// 	add_timer(&hcgp->cgpcntl_timer);
	// }

/*P1021245 begin*/
	/* disable対象の擬似デバイスに属するNVMeボリュームを
	 * リセット発行処理のキューに追加する。 */
	/* リセット発行対象のNVMeボリュームの配列を作成する */
	list_next = hcgp->cgp_wait_head.next;
	while (list_next != &hcgp->cgp_wait_head) {
		hrdev = list_entry(list_next, struct hvr_rpl_device, cgp_wait_list);
		/* hrdev_lockを確保する */
		spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq2);
		/* 次のエントリのポインタを確保しておく */
		list_next_next = list_next->next;
		hvdev = hvr_get_local_hvdev(hrdev);
		cgpid = hrdev->cgpid;
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq2);

/*P1021534 begin */
		/* EBS障害の場合、ローカルのhvdevは未作成なので
		 * NVMeボリュームへのI/O発行対象がないため、リセットを行わない。
		 */
		if (hvdev == NULL) {
			/* 次のエントリへポインタを進める */
			list_next = list_next_next;
			continue;
		}
/*P1021534 end */

		spin_lock_irqsave(&hvdev->hvdev_lock, save_irq2);
		hndev = hvdev->hndev;
		spin_unlock_irqrestore(&hvdev->hvdev_lock, save_irq2);

/*P1021534 begin */
		/* hvdevは存在するがNVMeデバイスが未初期化の場合
		 * NVMeボリュームへのI/O発行対象がないため、リセットを行わない。
		 * (EBS障害の場合は上のhvdev==NULLチェックでスキップ済み、
		 * 念のためのNULLチェック。)
		 */
		if (hndev == NULL) {
			/* 次のエントリへポインタを進める */
			list_next = list_next_next;
			continue;
		}
/*P1021534 end */

		/* 他の制御グループのdisable要求でリセット対象になっていなければ
		 * 制御グループIDを登録してリセット対象リストに追加する
		 */
		spin_lock_irqsave(&hndev->hndev_lock, save_irq2);
		if (list_empty(&hndev->reset_entry) != 0) {
			hndev->disable_req_cgpid = cgpid;
			list_add(&hndev->reset_entry, &list_he);
		}
		spin_unlock_irqrestore(&hndev->hndev_lock, save_irq2);

		/* 次のエントリへポインタを進める */
		list_next = list_next_next;
	}

	/* リセット発行対象に対しNVMe Controller Resetを非同期で発行する */
	list_next = list_he.next;
	while (list_next != &list_he) {
		/* 次のエントリのポインタを確保しておく */
		list_next_next = list_next->next;

		hndev = list_entry(list_next, struct hvr_nvme_device, reset_entry);

		spin_lock_irqsave(&hndev->hndev_lock, save_irq2);

		reinit_completion(&hndev->reset_pre_wait);
		reinit_completion(&hndev->reset_comp_wait);
		/* Controller Reset対象のNVMeボリュームのhrdevに
		 * Controller Reset発行準備中である事を設定する
		 * この時点からController Resetが完了するまでの間IOはエラーとなる。*/
		for  (i = 0; i < HVR_MAX_PART_PER_DEV; i++) {
			if (hndev->hrdevs[i] != NULL) {
				spin_lock(&hndev->hrdevs[i]->hrdev_lock);
				hndev->hrdevs[i]->in_force_reset = 1;
				spin_unlock(&hndev->hrdevs[i]->hrdev_lock);
			}
		}

		/* リセット発行用workをスケジュールする */
		queue_work(base->cgpcntl_wq, &hndev->prepare_reset_work);

		spin_unlock_irqrestore(&hndev->hndev_lock, save_irq2);

		/* 次のエントリへポインタを進める */
		list_next = list_next_next;
	}
/*P1021245 end*/

/*P1020726 begin */
	/* cgp_wait_listに追加した疑似デバイス全部について、
	 * その疑似デバイス配下のEBSへリセットを行う
	 */
	list_next = hcgp->cgp_wait_head.next;
	while (list_next != &hcgp->cgp_wait_head) {
		hrdev = list_entry(list_next, struct hvr_rpl_device,
		    cgp_wait_list);
		/* hrdev_lockを確保する */
		spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq2);
		/* 次のエントリのポインタを確保しておく */
		list_next_next = list_next->next;

		/* I/O遮断処理を実施する(制御グループの設定で、
		 * I/O強制終了処理を行わない設定になっている
		 * 時は、I/O強制終了処理を行わない)
		 */
		rc = hvr_io_fencing_repli(hrdev,
		    ((hcgp->use_io_cancel_flag & HVR_HAB_USE_IOCANCEL) != 0)?
		    (HVR_IO_FENCING_IOCANCEL_USED):
		    (HVR_IO_FENCING_IOCANCEL_NOT_USED),
		    &save_irq2);
		/* 強制終了対象のI/Oが無いなど、I/O強制終了
		 * 処理の完了を待つ必要が無い場合、当該
		 * デバイスをI/O強制終了完了待ちキューから
		 * 外す
		 */
		if (rc == HVR_IO_FENCING_COMPLETED) {
			list_del_init(list_next);
			/* I/O強制終了処理完了時にワークを
			 * スケジュールしないよう、フラグを下ろす
			 */
			hrdev->cgpcntl_work_req_flag = 0;
		} else {
			/* リセットが起動したら、待ちリストに
			 * 繋がっているデバイスのカウンタを
			 * インクリメントする
			 */
			queueddev++;
		}

		/* hrdev_lockを解放する */
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq2);
		/* 次のエントリへポインタを進める */
		list_next = list_next_next;
	}

	/* I/O強制終了処理完了待ちキューが空でなければ、完了を
	 * 待つためにwaitに落ちる
	 */
	if (queueddev != 0) {
		/* キューが空ではない */

		/* 完了待ちフラグをONにする
		 * (ワークが使う)	
		 */
		hcgp->cgpcntl_waiting_flag = 1;

		/* hvr_cgpcntl構造体のロックを解放 */
		mutex_unlock(&hcgp->cgpcntl_mutex);		/*P1021013*/

		/* これからwaitに入る旨を独自トレースに出力する */
		trc_data1.hcgp = hcgp;
		hvr_global_trc(HVR_TRC_MAIN,
		    HVR_T_HABCH_WAIT,
		    &trc_data1, sizeof(trc_data1));

		/* I/O遮断が完了するか、タイムアウトするまでウェイトする */
		hvr_wait_for_completion(&hcgp->cgpcntl_wait);
	} else {
		/* キューが空 */
		/* hvr_cgpcntl構造体のロックを解放 */
		mutex_unlock(&hcgp->cgpcntl_mutex);		/*P1021013*/
		/* TODO: 1031_SEIR向では無効化。11E_工完版での実装を予定。 */
		// del_timer_sync(&hcgp->cgpcntl_timer);	/*P1020748*/
	}
/*P1020726 end */

/*P1021245 delete*/

/*P1021245 begin*/
	/* リセット発行対象をリストから削除し、リセット発行可能に戻す */
	list_next = list_he.next;
	while (list_next != &list_he) {
		/* 次のエントリのポインタを確保しておく */
		list_next_next = list_next->next;

		hndev = list_entry(list_next, struct hvr_nvme_device, reset_entry);

		spin_lock_irqsave(&hndev->hndev_lock, save_irq2);
		list_del_init(&hndev->reset_entry);
		spin_unlock_irqrestore(&hndev->hndev_lock, save_irq2);

		/* 次のエントリへポインタを進める */
		list_next = list_next_next;
	}
/*P1021245 end*/

	/* disable化処理中にI/Oエラーもしくはタイムアウトが発生していれば、
	 * 対応するエラーコードを返して終了する
	 */
	return (hcgp->acc_changed_rc);
}

/*# ****************************************************************************
制御グループのアクセス制御状態を変更する

返り値
  0	 :	正常終了
 -EINVAL :	アクセス制御状態を示す値が不正

ロック
 必須条件:	無し
 確保解放:	reserve_lock, hvr_cgpcntl.cgpcntl_mutex P1021013,
		hsdrvl_device.hdev_lock, host_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*******************************************************************************/
int hvr_habchdev(
	int		cgpid,		/* i : 設定対象の制御グループID */
	int		status,		/* i : アクセス制御状態 */	/*P1021397*/
	int		nw_check_skip)	/* i : ネットワークの通信状態をスキップするか
					 *     否かを指定するフラグ
					 */				/*P1021397*/
{
	struct hvr_cgpcntl	*hcgp;	/*! 設定対象制御グループの
					 *! 管理テーブルエントリ
					 */
	struct hvr_rpl_device	*hrdev;		/*! アクセス制御状態を変更する
						 *! 対象のLUのdevice構造体
						 */
	struct list_head	*list_next;	/*! 制御グループに属するLUの
						 *! リストをたぐる時に使用する
						 *! リストのヘッダ構造体
						 */
	struct list_head	*list_next_next;/*! 制御グループに属するLUの
						 *! リストをたぐる時に使用する
						 *! リストのヘッダ構造体
						 */
	unsigned long		save_irq;	/*! ロック確保時の割込みレベル
						 *! 保存用
						 */
	unsigned long		save_irq2;	/*! ロック確保時の割込みレベル
						 *! 保存用
						 */
	int			retcode;	/*! 関数のリターンコード */
	int			status_old;	/*! 変更前のアクセス制御状態 */
	int			devnum;		/*! 制御グループに属する
						 *! デバイスの個数
						 */
	struct hvr_t_habch_enter	trc_data1;
	struct hvr_t_habch_exit		trc_data2;
	struct hvr_r_accctl_set		ras_data1; /*P1020726*/
	int				rc;	/*! 関数の返り値 */
	struct hvr_base *base;		/* base構造体 */


	base = hvr_get_hvr_base();
	/* 本関数の返却値を0にセットしておく */
	retcode = 0;

	/* hvr_cgpcntl構造体のポインタを求める */
	hcgp = &base->hcgp_array->hcgp[cgpid];

	/* 関数突入を表す独自トレースを出力 */
	trc_data1.cgpid = cgpid;
	trc_data1.status_old = hcgp->acc_status;
	trc_data1.status_new = status;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_HABCH_ENTER,
	    &trc_data1, sizeof(trc_data1));

	/* 制御グループに属しているデバイスの数をカウントする(RASLOG用) */
	list_next = hcgp->cgp_head.next;
	devnum = 0;
	while (list_next != &hcgp->cgp_head) {
		devnum++;
		list_next = list_next->next;
	}

	switch (status) {
	case HVR_ACC_STATUS_RW:
		/* hvr_cgpcntl構造体のmutexを確保 */
		mutex_lock(&hcgp->cgpcntl_mutex);			/*P1021013*/
		/* 変更前のアクセス制御状態を保存する */
		status_old = hcgp->acc_status;
		/* もし、アクセス制御状態の設定中(ただし、
		 * habchdev rwのタイムアウト後のオンライン
		 * 処理中は除く)であれば
		 */
		if (hcgp->cgpcntl_inprg_accchg != 0) {
			/* 後から来たアクセス制御状態変更要求はエラーとする */
			/* hvr_cgpcntl構造体のmutexを解放 */
			mutex_unlock(&hcgp->cgpcntl_mutex);		/*P1021013*/
			retcode = -EBUSY;
			goto out1;
		}

		/* もし、制御グループ内のレプリケーション用擬似
		 * デバイスがhabchdev rwのタイムアウト後も
		 * オンライン処理中の場合、
		 */
		rc = hvr_check_hab_online_inprogress(hcgp);
		if (rc != 0) {
			/* アクセス制御状態変更要求はエラー。 */
			mutex_unlock(&hcgp->cgpcntl_mutex);		/*P1021013*/
			
			retcode = -EBUSY;
			goto out1;
		}

		/* アクセス制御状態変更中を示すフラグをセットする */
		hcgp->cgpcntl_inprg_accchg = 1;
		/* アクセス制御状態をセットする */
		hcgp->acc_status = status;
		mutex_unlock(&hcgp->cgpcntl_mutex);		/*P1021013*/

		/*P1021430 delete*/ 
		/* 既にアクセス制御状態がrwであっても実行 */
		retcode = hvr_habchdev_rw(hcgp, nw_check_skip);	/*P1021397*/
		/*P1020726 begin */ 
		/* 処理がタイムアウトした場合、RASLOGにその旨出力する */
		if (retcode == -ETIMEDOUT) {
			memset(&ras_data1, 0, sizeof(ras_data1));
			ras_data1.control_group_id = cgpid;
			ras_data1.befor_status = status_old;
			ras_data1.after_status = status;
			ras_data1.device_no = devnum;
			hvr_raslog(HVR_R_ACCCTL_RW_TIMEOUT, NULL, NULL,
			    &ras_data1, NULL);
		}
		/*P1020726 end */
		/* hvr_cgpcntl構造体のmutexを確保 */
		mutex_lock(&hcgp->cgpcntl_mutex);			/*P1021013*/
		/* アクセス制御状態変更中を示すフラグをリセットする */
		hcgp->cgpcntl_inprg_accchg = 0;
		/* hvr_cgpcntl構造体のmutexを解放 */
		mutex_unlock(&hcgp->cgpcntl_mutex);			/*P1021013*/
		break;
	case HVR_ACC_STATUS_RO:
		/* hvr_cgpcntl構造体のmutexを確保 */
		mutex_lock(&hcgp->cgpcntl_mutex);			/*P1021013*/
		/* 変更前のアクセス制御状態を保存する */
		status_old = hcgp->acc_status;
		/* もし、アクセス制御状態の設定中(ただし、
		 * habchdev rwのタイムアウト後のオンライン
		 * 処理中は除く)であれば
		 */
		if (hcgp->cgpcntl_inprg_accchg != 0) {
			/* 後から来たアクセス制御状態変更要求はエラーとする */
			/* hvr_cgpcntl構造体のmutexを解放 */
			mutex_unlock(&hcgp->cgpcntl_mutex);		/*P1021013*/
			retcode = -EBUSY;
			goto out1;
		}

		/* もし、制御グループ内のミラーリング用擬似
		 * デバイスがhabchdev rwのタイムアウト後も
		 * オンライン処理中の場合、
		 */
		rc = hvr_check_hab_online_inprogress(hcgp);
		if (rc != 0) {
			/* アクセス制御状態変更要求はエラー。 */
			mutex_unlock(&hcgp->cgpcntl_mutex);		/*P1021013*/
			
			retcode = -EBUSY;
			goto out1;
		}

		/* アクセス制御状態変更中を示すフラグをセットする */
		hcgp->cgpcntl_inprg_accchg = 1;

		/* アクセス制御状態を変更した場合、ACCCTL_IO_ERRORの
		 * RASLOGを出力できる状態にする。
		 */
		if (status != status_old) {
			/*! アトミックに値を更新する。 */
			(void)cmpxchg(
			    (__s32 *)&hcgp->can_log_accctl_io_error_ro,
			    0, 1);
		}

		/* ROに設定する時はI/O強制終了などの付随する処理を行わず、
		 * 単にアクセス制御状態の設定のみ行う。
		 */
		list_next = hcgp->cgp_head.next;
		while (list_next != &hcgp->cgp_head) {
			list_next_next = list_next->next;
			hrdev = list_entry(list_next, struct hvr_rpl_device,
			    cgp_list);
			/* hrdev_lockを確保 */
			spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq2);

			/* レプリケーション用擬似デバイス(hvrR)の
			 * アクセス制御状態をroに設定する。
			 */
			hrdev->rdev_cfg_value.acc_status =
			    HVR_ACC_STATUS_RO;

			/* hrdev_lockを解放する */
			spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq2);
			list_next = list_next_next;
		}
		hcgp->acc_status = status;
		/* アクセス制御状態変更中を示すフラグをリセットする */
		hcgp->cgpcntl_inprg_accchg = 0;
		/* hvr_cgpcntl構造体のmutexを解放 */
		mutex_unlock(&hcgp->cgpcntl_mutex);			/*P1021013*/
		break;
	case HVR_ACC_STATUS_DISABLE:
		/* hvr_cgpcntl構造体のmutexを確保 */
		mutex_lock(&hcgp->cgpcntl_mutex);			/*P1021013*/
		/* 変更前のアクセス制御状態を保存する */
		status_old = hcgp->acc_status;
		/* もし、アクセス制御状態の設定中(ただし、
		 * habchdev rwのタイムアウト後のオンライン
		 * 処理中は除く)であれば
		 */
		if (hcgp->cgpcntl_inprg_accchg != 0) {
			/* 後から来たアクセス制御状態変更要求はエラーとする */
			/* hvr_cgpcntl構造体のmutexを解放 */
			mutex_unlock(&hcgp->cgpcntl_mutex);		/*P1021013*/
			retcode = -EBUSY;
			goto out1;
		}

		/* もし、制御グループ内のミラーリング用擬似
		 * デバイスがhabchdev rwのタイムアウト後も
		 * オンライン処理中の場合、
		 */
		rc = hvr_check_hab_online_inprogress(hcgp);
		if (rc != 0) {
			/* アクセス制御状態変更要求はエラー。 */
			mutex_unlock(&hcgp->cgpcntl_mutex);		/*P1021013*/
			
			retcode = -EBUSY;
			goto out1;
		}

		/* アクセス制御状態変更中を示すフラグをセットする */
		hcgp->cgpcntl_inprg_accchg = 1;
		/* アクセス制御状態をセットする */
		hcgp->acc_status = status;

		/* アクセス制御状態を変更した場合、ACCCTL_IO_ERRORの
		 * RASLOGを出力できる状態にする。
		 */
		if (status != status_old) {
			/*! アトミックに値を更新する。 */
			(void)cmpxchg(
			    (__s32 *)&hcgp->can_log_accctl_io_error_disable,
			    0, 1);
		}

		/* hvr_cgpcntl構造体のmutexを解放 */
		mutex_unlock(&hcgp->cgpcntl_mutex);			/*P1021013*/
		/* もし設定前のアクセス制御状態がdisable以外の場合は、
		 * I/O強制終了処理を行う。
		 */
		if (status_old != HVR_ACC_STATUS_DISABLE) {
			retcode = hvr_habchdev_disable(hcgp);
		}
		/*P1020726 begin */
		/* 処理がタイムアウトした場合、RASLOGにその旨出力する */
		if (retcode == -ETIMEDOUT) {
			memset(&ras_data1, 0, sizeof(ras_data1));
			ras_data1.control_group_id = cgpid;
			ras_data1.befor_status = status_old;
			ras_data1.after_status = status;
			ras_data1.device_no = devnum;
			hvr_raslog(HVR_R_ACCCTL_DI_TIMEOUT, NULL, NULL,
			    &ras_data1, NULL);
		}
		/*P1020726 end */
		/* hvr_cgpcntl構造体のmutexを確保 */
		mutex_lock(&hcgp->cgpcntl_mutex);			/*P1021013*/
		/* アクセス制御状態変更中を示すフラグをリセットする */
		hcgp->cgpcntl_inprg_accchg = 0;
		/* hvr_cgpcntl構造体のmutexを解放 */
		mutex_unlock(&hcgp->cgpcntl_mutex);			/*P1021013*/
		break;
	default:
		status_old = hcgp->acc_status;
		retcode = -EINVAL;
		break;
	}

	/*P1020726 begin */
	/* アクセス制御状態変更の旨をRASLOGに出力する */
	if (status_old != status) {
		memset(&ras_data1, 0, sizeof(ras_data1));
		ras_data1.control_group_id = cgpid;
		ras_data1.befor_status = status_old;
		ras_data1.after_status = status;
		ras_data1.device_no = devnum;
		hvr_raslog(HVR_R_ACCCTL_SET, NULL, NULL, &ras_data1, NULL);
	}
	/*P1020726 end */

out1:
	/* 関数終了の旨を独自トレースに出力する */
	trc_data2.cgpid = cgpid;
	trc_data2.status_old = status_old;
	trc_data2.status_new = status;
	trc_data2.rc = retcode;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_HABCH_EXIT,
	    &trc_data2, sizeof(trc_data2));

	return (retcode);
}

/*# ****************************************************************************
制御グループのアクセス制御状態を取得する

返り値
 >=0 :		正常終了(コピーした文字列の長さを返す)

ロック
 必須条件:	無し
 確保解放:	hsdrvl_cgpcntl.cgpcntl_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 buffに指定するバッファは十分なサイズ(67KB)を確保しておくこと。

*******************************************************************************/
int hvr_hablsdev(
	char *buff,		/* o : データ書き出し先のバッファの
				 *     先頭アドレス
				 */
	size_t len,		/* i : ユーザバッファの大きさ */
	loff_t *off)		/* io: ユーザバッファの書き込み開始地点の
				 *     オフセット
				 */
{
	unsigned long	save_irq;	/*! ロック時の割り込みレベル保存用 */
	int		cgpid;		/*! ループ用 */
	int		lsdevoff;	/*! アクセス制御状態を書き込む位置の
					 *! バッファ先頭からのオフセット
					 */
	struct hvr_cgpcntl	*hcgp;	/*! 設定対象制御グループの
					 *! 管理テーブルエントリのポインタ
					 */
	struct list_head *listhd;
	struct hvr_rpl_device *hrdev;
	struct hvr_base *base;		/* base構造体 */


	base = hvr_get_hvr_base();
	lsdevoff = 0;
	for (cgpid = 0; cgpid < HVR_HAB_MAXCGPNUM; cgpid++) {
		/* hvr_cgpcntl構造体のポインタを求める */
		hcgp = &base->hcgp_array->hcgp[cgpid];

		/* hvr_cgpcntl構造体のmutexを確保 */
		mutex_lock(&hcgp->cgpcntl_mutex);			/*P1021013*/

		/* アクセス制御状態などのパラメタをバッファに格納する */
		lsdevoff += snprintf(buff + lsdevoff,
		    HVR_HAB_CGPSTATBUF_DEVNMOFF + 1,
		    "%04d,st=%2s,rwto=%10d,dito=%10d,cancel=%1s",
		    cgpid, hvr_habstat[hcgp->acc_status], hcgp->rw_timeout,
		    hcgp->disable_timeout,
		    (hcgp->use_io_cancel_flag == HVR_HAB_USE_IOCANCEL)?
		    ("y"):("n"));
		/* 登録されているデバイス名を一行にしてバッファに格納する */
		for (listhd = hcgp->cgp_head.next; listhd != &hcgp->cgp_head;
		     listhd = listhd->next) {
			hrdev = list_entry(listhd, struct hvr_rpl_device,
			    cgp_list);
			if (hrdev != NULL) {		/*P1021200*/
				lsdevoff += snprintf(buff + lsdevoff, 16,
			    	",%s", hrdev->devname);
			}							/*P1021200*/
		}
		*(buff + lsdevoff++) = '\n';

		/* hvr_cgpcntl構造体のmutexを解放 */
		mutex_unlock(&hcgp->cgpcntl_mutex);			/*P1021013*/
	}
	*(buff + lsdevoff++) = '\0';

	return (lsdevoff);
}

/*# ****************************************************************************
制御グループのタイムアウト時間等の制御パラメタを設定する

返り値
 0 :		正常終了

ロック
 必須条件:	無し
 確保解放:	hvr_cgpcntl.cgpcntl_mutex P1021013
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*******************************************************************************/
int hvr_habsetcgp(
	int		cgpid,		/* i : 変更対象制御グループID */
	int		rw_to,		/* i : rw化のタイム
					 *     アウト時間
					 */
	int		disable_to,	/* i : disable化のタイム
					 *     アウト時間
					 */
	int		use_io_cancel)	/* i : disable化時にI/O
					 *     強制終了処理を実行
					 *     するか否か
					 */
{
	struct hvr_cgpcntl	*hcgp;	/*! 設定対象制御グループの構造体の
					 *  ポインタ
					 */
	unsigned long		save_irq;/*! ロック時の割り込みレベル保存用 */
	struct hvr_t_habset_succ	trc_data1;
	struct hvr_base *base;		/* base構造体 */

	/* base構造体のアドレス取得 */
	base = hvr_get_hvr_base();
	/* hvr_cgpcntl構造体のポインタを求める */
	hcgp = &base->hcgp_array->hcgp[cgpid];

	/* hvr_cgpcntl構造体のmutexを確保 */
	mutex_lock(&hcgp->cgpcntl_mutex);			/*P1021013*/

	if (rw_to >= 0) {
		hcgp->rw_timeout = rw_to;
	}
	if (disable_to >= 0) {
		hcgp->disable_timeout = disable_to;
	}
	if (use_io_cancel >= 0) {
		hcgp->use_io_cancel_flag = use_io_cancel;
	}

	/* hvr_cgpcntl構造体のmutexを解放 */
	mutex_unlock(&hcgp->cgpcntl_mutex);			/*P1021013*/

	/* 制御グループの制御パラメタを変更した旨を独自トレースに出力する */
	trc_data1.rw_timeout = rw_to;
	trc_data1.disable_timeout = disable_to;
	trc_data1.use_io_cancel = use_io_cancel;
	trc_data1.cgpid = cgpid;	/*P14SLL90*/
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_HABSET_SUCC,
	    &trc_data1, sizeof(trc_data1));

	return (0);
}

/*# *******************************************************************
ミラー管理領域へのI/Oルーチン

返り値
  0	:	成功
 -errno	:	失敗

ロック
 必須条件:	無し
 確保解放:	hsdrvl_device構造体のhdev_lock(下位ルーチンの
 		hsd_issue_syncio()内で確保解放)
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_hab_rpl_mng_io(
	struct hvr_vol_device *hdev,	/* i : 対象のhvr_vol_device構造体 */
	unsigned long long	lba,	/* i : LBA */
	char		*buffer,	/* io: データ転送のためのI/Oバッファ */
	unsigned int	buffer_size)	/* i : バッファ長 */
{
//	int				scsi_result;
//	unsigned char			sense_key;
//	unsigned char			sense_code[2];
//	int				resid;
//	int				errno_result;
	int				rc;
//
//	unsigned char	scsi_bytes[MAX_COMMAND_SIZE];
//
//
//	scsi_result = 0;
//	sense_key = 0;
//	resid = 0;
//	errno_result = 0;
//
//	/* SCSIコマンドバイト列をスタックに作成する */
//	memset(&scsi_bytes, 0, sizeof(scsi_bytes));
//	if (hdev->cdb16 == 1) {
//		/* 16バイトCDB用READ/WRITEコマンドの設定 */
//		scsi_bytes[0] = READ_16;
//		scsi_bytes[2] = (lba >> 56) & 0xff;
//		scsi_bytes[3] = (lba >> 48) & 0xff;
//		scsi_bytes[4] = (lba >> 40) & 0xff;
//		scsi_bytes[5] = (lba >> 32) & 0xff;
//		scsi_bytes[6] = (lba >> 24) & 0xff;
//		scsi_bytes[7] = (lba >> 16) & 0xff;
//		scsi_bytes[8] = (lba >> 8 ) & 0xff;
//		scsi_bytes[9] = (lba      ) & 0xff;
//
//		scsi_bytes[10] = ((buffer_size / hdev->blksize) >> 24) & 0xff;
//		scsi_bytes[11] = ((buffer_size / hdev->blksize) >> 16) & 0xff;
//		scsi_bytes[12] = ((buffer_size / hdev->blksize) >> 8) & 0xff;
//		scsi_bytes[13] = ((buffer_size / hdev->blksize)     ) & 0xff;
//
//
//	} else {
//		/* 10バイトCDB用READ/WRITEコマンドの設定 */
//		scsi_bytes[0] = READ_10;
//		scsi_bytes[2] = (lba >> 24) & 0xff;
//		scsi_bytes[3] = (lba >> 16) & 0xff;
//		scsi_bytes[4] = (lba >>  8) & 0xff;
//		scsi_bytes[5] = (lba      ) & 0xff;
//		scsi_bytes[7] = ((buffer_size / hdev->blksize) >> 8) & 0xff;
//		scsi_bytes[8] = ((buffer_size / hdev->blksize)     ) & 0xff;
//	}
//
//	/* 同期I/O発行共通関数(hsd_issue_syncio)を発行する。
//	 * hsd_issue_syncio()のopt引数には、非同期IOである
//	 * ことを表すHSDRVL_OPT_ASYNCをセットする。
//	 */
//	memset(sense_code, 0, sizeof(sense_code)); 
//	rc = hsd_issue_syncio(hdev, scsi_bytes, buffer, buffer_size,
//			DMA_FROM_DEVICE, &scsi_result, &sense_key,
//			sense_code, &resid, &errno_result,
//			HSDRVL_OPT_ASYNC);
//
//	/* 成功を記録して0をリターンする */
//	hsd_lu_trc(hdev, HSDRVL_T_MIRROR_MNG_IO_SUCC, NULL, 0);
//
	rc = 0;
	return (rc);
}

/*P1020726 begin */
/*# ********************************************************************
アクセス制御状態変更のタイムアウト時間監視用割り込みハンドラ。
アクセス制御状態変更の完了判定用のワークをスケジュールする。

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	hvr_cgpcntl.cgpcntl_mutex P1021013
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 タイマー割り込みハンドラから呼び出される。

***********************************************************************/
void hvr_timeout_timer_handle(
	struct timer_list *htimer)	/* i : タイムアウト監視対象の制御
					 *     グループ管理テーブルのアドレス
					 */
{
	struct hvr_cgpcntl		*hcgp;
	struct hvr_base			*base;	/* base構造体 */
	struct hvr_t_hab_timer		trc_data1;
	unsigned long			save_irq;


	/* マクロを用いてhcgpを求める */
	hcgp = from_timer(hcgp, htimer, cgpcntl_timer);

	/* base構造体のアドレス取得 */
	base = hvr_get_hvr_base();

/*P1021013 begin */
	/* タイムアウトが発生したことをatomic変数で設定 */
	atomic_set(&hcgp->timeout_occurred, 1);

	/* タイムアウト時間を超過し、タイマーハンドラが呼び出されたことを
	 * 独自トレースの主要処理面に採取する
	 */
	trc_data1.hcgp = hcgp;
	trc_data1.jiffies = jiffies;
	trc_data1.cgpcntl_waiting_flag = hcgp->cgpcntl_waiting_flag;

	hvr_global_trc(HVR_TRC_MAIN, HVR_T_HAB_TIMER,
			    &trc_data1, sizeof(trc_data1));

	/* hvr_habcgpcntl_work()をスケジュールする */
	queue_work(base->cgpcntl_wq, &hcgp->cgpcntl_work);
/*P1021013 end */
}

/*# ********************************************************************
ワークとして実行される制御グループのアクセス制御状態変更の完了判定処理。
アクセス制御状態の変更完了待ちのキューから変更が完了しているhvr_rpl_deviceを
取り外し、全てのhvr_rpl_device構造体のアクセス制御状態の変更が成功で完了して
いる場合はhvr_cgpcntl構造体に成功を設定し、ウェイトしている処理をウェイク
アップする。タイムアウト時間を超過している場合は、アクセス制御状態の変更完了
待ちキューから全てのhvr_rpl_deviceを取り外し、hvr_cgpcntl構造体に失敗を設定
し、ウェイトしている処理をウェイクアップする。

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	hvr_cgpcntl.cgpcntl_lock, hvr_rpl_device.hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本ワークは、iodone処理とタイムアウト時間監視用のタイマーハンドラから
 スケジュールされる。

***********************************************************************/
void hvr_habcgpcntl_work(
	struct work_struct *work)	/* i : アクセス制御状態の変更対象の制御
					 *     グループ管理テーブルのアドレス
					 */
{
	struct hvr_cgpcntl		*hcgp;
	struct hvr_rpl_device		*hrdev;
	struct hvr_t_hab_work_wakeup	trc_data1;
	unsigned long			save_irq2;
	int				rc;
	int				online_rc;	/*P1021582*/
	struct list_head		*list_next;
	struct list_head		*list_next_next;


	/* 引数workからhcgpを求める */
	hcgp = container_of(work, struct hvr_cgpcntl, cgpcntl_work);

/*P1021013 begin */
	/* mutexを確保する */
	mutex_lock(&hcgp->cgpcntl_mutex);

	/* タイムアウトが発生したかを確認 */
	rc = atomic_cmpxchg(&hcgp->timeout_occurred, 1, 0);
	if (rc != 0) { 
		/* タイムアウトで要求を終了するために-ETIMEDOUTを設定する */
		hcgp->acc_changed_rc = -ETIMEDOUT;
	}

	/* HA Boosterがアクセス制御状態の完了を待ち中でないなら、*/
	if (hcgp->cgpcntl_waiting_flag == 0) {
		/* mutexを解放する */
		mutex_unlock(&hcgp->cgpcntl_mutex);
/*P1021013 end */
		/* リターンする */
		return;
	}

	/* アクセス制御状態の変更完了待ちのキューを検索し、アクセス制御状態の
	 * 変更が完了しているhvr_rpl_device構造体をキューを削除する
	 */
	list_next = hcgp->cgp_wait_head.next;

	while (list_next != &hcgp->cgp_wait_head) {
		list_next_next = list_next->next;

		/* 処理対象のhrdevのアドレスを求める */
		hrdev = list_entry(list_next, 
				struct hvr_rpl_device, cgp_wait_list);

		/* hrdev_lockを確保する */
		spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq2);

		/* デバイスのrw化やdisable化が完了しているかを判定する */
		if (hrdev->cgpcntl_work_req_flag == 0) {
			/* 処理が完了している場合は、hvr_rpl_device構造体を
			 * キューから削除する
			 */
			list_del_init(list_next);
			
			/* rw化を行っている場合は、取り出したhvr_rpl_deviceの
			 * onlineに成功したかを判定する
			 */
			/*! rw化で、アクセス制御状態の変更完了待ちのキューに
			 * 接続されるのは、ミラーリング用擬似デバイスの
			 * hvr_rpl_device構造体のみのため、 hvr_rpl_deviceが
			 * ミラーリング用擬似デバイスであるかLUであるかを
			 * 判定する必要は無い
			 */
			if (hcgp->acc_status == HVR_ACC_STATUS_RW) {

/*P1021582 begin*/
				/* habchdev(rw化)経由のオンライン化では、hvr_repli_online_main()で
				 * RC_SUCCESS以外にも成功を返すケース(以下のリターンコード)があるが
				 * コマンドへは全てRC_SUCCESSで返す。
				 */
				online_rc = hvr_is_operationally_online(hrdev->hab_online_rc);
/*P1021582 end*/
				/* online処理が失敗した場合、アクセス制御状態の
				 * 変更結果に-EIOを設定し、hrdev_lockを解放し、
				 * ループから抜ける。
				 */
				if (online_rc != RC_SUCCESS) {		/*P1021582*/
					hcgp->acc_changed_rc = -EIO;
				
					spin_unlock_irqrestore(&(hrdev->hrdev_lock),
						save_irq2);
					break;
				}
			}
/*P1020803 begin*/
			/* disable化で、on-sec側のWriteでIOエラーが発生していた場合は
			 * 2重障害が発生しているためdisable化を失敗にする */
			if (hcgp->acc_status == HVR_ACC_STATUS_DISABLE) {
				/* disable処理中である事を示すフラグをクリアする */
				hrdev->hab_disable_in_progress = 0;
				
				if (hrdev->hab_disable_has_error == 1) {
					/* disableが失敗した事をsyslogに出力する */
					/* 今後のraslog対応時にraslogに出力するように修正する */
					pr_err("KALVXXXX-E Failed to change Access Control status to 'disable' because write I/O succeeded on online-primary, but an error occurred on online-secondary within '%s'. cgpid=%d", hrdev->devname, hrdev->cgpid);
					hcgp->acc_changed_rc = -EIO;
				}
			}
/*P1020803 end*/
		}
		/* hrdev_lockを解放する */
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq2);
		list_next = list_next_next;
	}

	/* アクセス制御状態の変更完了待ちのキューにhvr_rpl_deviceが残って
	 * いるか否かを判定する
	 */
	rc = list_empty(&hcgp->cgp_wait_head);

	/* アクセス制御状態の変更完了待ちのキューにhvr_rpl_deviceが残って
	 * いる場合は、
	 */
	if (rc == 0) {
		/* アクセス制御状態の変更がエラーでない場合は、 */
		if (hcgp->acc_changed_rc == 0) {
			/* mutexを解放する */
			mutex_unlock(&hcgp->cgpcntl_mutex); /*P1021013*/

			/* リターンする */
			return;
		} else {
			/* アクセス制御状態の変更がエラーの場合、以下を行う */
			while (list_empty(&hcgp->cgp_wait_head) == 0) {
				list_next = hcgp->cgp_wait_head.next;

				/* 処理対象のhrdevのアドレスを求める */
				hrdev = list_entry(list_next, 
					struct hvr_rpl_device, cgp_wait_list);

				/* アクセス制御状態の変更完了待ちのキューから
				 * hvr_rpl_deviceを削除する
				 */
				list_del_init(list_next);

				/* hrdev_lockを確保する */
				spin_lock_irqsave(&(hrdev->hrdev_lock), 
				save_irq2);

				/* ワークがスケジュールされないようにする */
				hrdev->cgpcntl_work_req_flag = 0;

/*P1020803 begin*/
				/* disable処理中である事を示すフラグをクリアする */
				if (hcgp->acc_status == HVR_ACC_STATUS_DISABLE) {
					hrdev->hab_disable_in_progress = 0;
				}
/*P1020803 end*/

				/* hrdev_lockを解放する */
				spin_unlock_irqrestore(&(hrdev->hrdev_lock), 
				save_irq2);
			}
		}
	/* アクセス制御状態の変更完了待ちのキューにhvr_rpl_deviceが残って
	 * いない場合は、
	 */
	} else {
		/* -ETIMEDOUTを成功終了とする */
		if (hcgp->acc_changed_rc == -ETIMEDOUT) {
			hcgp->acc_changed_rc = 0;
		}
	}

	/*! 要求元をウェイクアップする処理を行う */
	/* HA Boosterのアクセス制御状態の完了待ちを解除する */
	hcgp->cgpcntl_waiting_flag = 0;

	/* waitで待っている要求元をwakeupすることを主要処理面に出力する */
	trc_data1.hcgp = hcgp;
	trc_data1.acc_changed_rc = hcgp->acc_changed_rc;

	hvr_global_trc(HVR_TRC_MAIN, HVR_T_HAB_WORK_WAKEUP,
			    &trc_data1, sizeof(trc_data1));

	/* mutexを解放する */
	mutex_unlock(&hcgp->cgpcntl_mutex); /*P1021013*/

	/* タイマーを削除する。既に動作中の場合はハンドラ処理の完了を待つ */
	/* TODO: 1031_SEIR向では無効化。11E_工完版での実装を予定。 */
	// del_timer_sync(&hcgp->cgpcntl_timer);		/*P1020748*/

	/* waitで待っている要求元をcomplete()関数でwakeupする */
	complete(&hcgp->cgpcntl_wait);
}
/*P1020726 end */

/*# ********************************************************************
制御グループに属するミラーリング用擬似デバイスへのIOを保留する。

返り値
 0 :		成功

ロック
 必須条件:	cgpcntl_lock
 確保解放:	hdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
//int hsd_suspend_mirror_blkio_belong_cgp(
//	struct hsdrvl_cgpcntl *hcgp)	/* i : IO保留対象の制御グループの
//					 *     管理テーブルへのポインタ
//					 */
//{
//	struct list_head *list_next;
//	struct hsdrvl_device	*hdev;
//	unsigned long 	save_irq;
//
//
//	/* 制御グループに属する全てのミラーリング用擬似デバイスに対して、
//	 * ミラーリング用擬似デバイスへのIOを保留する。
//	 */
//	list_next = hcgp->cgp_head.next;
//	while (list_next != &hcgp->cgp_head) {
//		hdev = list_entry(list_next, struct hsdrvl_device, cgp_list);
//		spin_lock_irqsave(hdev->hdev_lock, save_irq);
//
//		/* デバイスがミラーリング用擬似デバイスの場合、 */
//		if (HSDRVL_IS_MIRROR(hdev->disk_type)) {
//			/* ミラーリング用擬似デバイスへのIOを保留する。 */
//			hsd_suspend_mirror_blkio(hdev);
//		}
//
//		spin_unlock_irqrestore(hdev->hdev_lock, save_irq);
//		list_next = list_next->next;
//	}
//
//
//	return (0);
//}

/*# ********************************************************************
制御グループに属するミラーリング用擬似デバイスへのIOが完了するまで待つ。

返り値
  0	    :	成功
 -ETIMEDOUT :	タイムアウト発生

ロック
 必須条件:	cgpcntl_lock
 確保解放:	hdev_lock
 解放確保:	cgpcntl_lock
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
//int hsd_wait_for_complete_mirror_blkio_belong_cgp(
//	struct hsdrvl_cgpcntl *hcgp,	/* i : IO完了待ち対象の制御グループの
//					 *     管理テーブルへのポインタ
//					 */
//	unsigned long timeout_jif,	/* i : タイムアウト時刻 */
//	unsigned long *cgpcntl_lock_flag)
//					/* i : cgpcntl_lockのロック時の
//					 *     spinlock_flagへのアドレス
//					 */
//{
//	struct hsdrvl_t_wait_mirror_io_belong_cgp_exit	trc_data1;
//	struct hsdrvl_t_wait_mirror_io_belong_cgp_wait	trc_data2;
//	int			use_timeout_timer;
//	struct list_head	*list_next;
//	struct hsdrvl_device	*hdev;
//	unsigned long		save_irq;
//	int			rc;
//
//
//	/* タイムアウト用のタイマーを設定する必要があるか否かをフラグに
//	 * 設定する。
//	 */
//	if (hcgp->rw_timeout > 0) {
//		use_timeout_timer = HSDRVL_USE_TIMER;
//	} else {
//		use_timeout_timer = HSDRVL_NOUSE_TIMER;
//	}
//
//	/* 制御グループに属する全てのミラーリング用擬似デバイスに対して、
//	 * ミラーリング用擬似デバイスへのIOがなくなるのを待つ。
//	 */
//	list_next = hcgp->cgp_head.next;
//	while (list_next != &hcgp->cgp_head) {
//		hdev = list_entry(list_next, struct hsdrvl_device, cgp_list);
//		spin_unlock_irqrestore(&hcgp->cgpcntl_lock,
//		    *cgpcntl_lock_flag);
//		spin_lock_irqsave(hdev->hdev_lock, save_irq);
//
//		/* デバイスがミラーリング用擬似デバイスの場合、 */
//		if (HSDRVL_IS_MIRROR(hdev->disk_type)) {
//			/* ウェイト開始を独自トレースに記録する。 */
//			trc_data2.hcgp = hcgp;
//			trc_data2.hdev = hdev;
//			hsd_global_trc(HSDRVL_TRC_MAIN,
//			    HSDRVL_T_WAIT_MIRROR_IO_BELONG_CGP_WAIT,
//			    &trc_data2, sizeof(trc_data2));
//
//			/* ミラーリング用擬似デバイスへのIOがなくなるのを
//			 * 待つ。
//			 */
//			rc = hsd_wait_for_complete_mirror_blkio(hdev,
//			    &save_irq, use_timeout_timer, timeout_jif);
//
//			/* タイムアウトに達していたら、エラー終了する。 */
//			if (rc != 0) {
//				spin_unlock_irqrestore(hdev->hdev_lock,
//				    save_irq);
//				spin_lock_irqsave(&hcgp->cgpcntl_lock,
//				    *cgpcntl_lock_flag);
//
//				trc_data1.label = 10;
//				trc_data1.hcgp = hcgp;
//				trc_data1.rc = rc;
//				hsd_global_trc(HSDRVL_TRC_MAIN,
//				    HSDRVL_T_WAIT_MIRROR_IO_BELONG_CGP_EXIT,
//				    &trc_data1, sizeof(trc_data1));
//
//				return (rc);
//			}
//		}
//
//		spin_unlock_irqrestore(hdev->hdev_lock, save_irq);
//		spin_lock_irqsave(&hcgp->cgpcntl_lock, *cgpcntl_lock_flag);
//		list_next = list_next->next;
//	}
//
//	/* 本関数完了を独自トレースに記録する。 */
//	trc_data1.label = 20;
//	trc_data1.hcgp = hcgp;
//	trc_data1.rc = 0;
//	hsd_global_trc(HSDRVL_TRC_MAIN,
//	    HSDRVL_T_WAIT_MIRROR_IO_BELONG_CGP_EXIT,
//	    &trc_data1, sizeof(trc_data1));
//
//	return (0);
//}

/*# ********************************************************************
制御グループに属するミラーリング用擬似デバイスへのIOの保留を解除する。

返り値
 0 :		成功

ロック
 必須条件:	cgpcntl_lock
 確保解放:	hdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
//int hsd_restart_mirror_blkio_belong_cgp(
//	struct hsdrvl_cgpcntl *hcgp)	/* i : IO保留解除対象の制御グループ
//					 *     の管理テーブルへのポインタ
//					 */
//{
//	struct list_head *list_next;
//	struct hsdrvl_device	*hdev;
//	unsigned long	save_irq;
//
//
//	/* 制御グループに属する全てのミラーリング用擬似デバイスに対して、
//	 * ミラーリング用擬似デバイスへのIOの保留を解除する。
//	 */
//	list_next = hcgp->cgp_head.next;
//	while (list_next != &hcgp->cgp_head) {
//		hdev = list_entry(list_next, struct hsdrvl_device, cgp_list);
//		spin_lock_irqsave(hdev->hdev_lock, save_irq);
//
//		/* デバイスがミラーリング用擬似デバイスの場合、 */
//		if (HSDRVL_IS_MIRROR(hdev->disk_type)) {
//			/* ミラーリング用擬似デバイスへのIOの保留を解除する。
//			 */
//			hsd_restart_mirror_blkio(hdev);
//		}
//
//		spin_unlock_irqrestore(hdev->hdev_lock, save_irq);
//		list_next = list_next->next;
//	}
//
//
//	return (0);
//}

/*# ********************************************************************
制御グループに属するレプリケーション用擬似デバイスが
によるオンライン処理中か否かを判定する。

返り値
  0	      :	HABオンライン処理中ではない。
 -EINPROGRESS :	HABオンライン処理中である。

ロック
 必須条件:  cgpcntl_mutex P1021013
 確保解放:	rpl_dev_lock(dsm_lock),hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
int hvr_check_hab_online_inprogress(
	struct hvr_cgpcntl *hcgp)	/* i : オンライン処理中か否かを
					 *     判定する制御グループの
					 *     管理テーブルへのポインタ
					 */
{
	struct hvr_t_check_hab_online_inprogress trc_data1;
	struct list_head	*list_next;
	struct hvr_rpl_device	*hrdev;
	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	unsigned long		save_irq;
	int rc;

	base = hvr_get_hvr_base();

	/* 制御グループに属するレプリケーション用擬似デバイスに対して、
	 * オンライン処理中か否かを判定する。
	 */
	list_next = hcgp->cgp_head.next;
	while (list_next != &hcgp->cgp_head) {
		hrdev = list_entry(list_next, struct hvr_rpl_device, cgp_list);
		spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq);

		/* rpl_dev_lock(read) */
		dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq); /*P1021013*/
		rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, 
			HVR_R_LOCK_TIMEOUT, 0);
		if (rc != 0) {
			/* 「HABオンライン処理中」を返り値で返す。 */
			return (-EINPROGRESS);
		}
		/* レプリケーション用擬似デバイスがオンライン処理中の場合 */
/*P1021006 begin */
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].online_inprogress ==
			 HVR_ONLINE_INPROGRESS_ON_HAB) {
/*P1021006 end */
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
/*P1021013 deleted*/
			trc_data1.hcgp = hcgp;
			trc_data1.hrdev = hrdev;
			hvr_global_trc(HVR_TRC_MAIN,
			    HVR_T_CHECK_HAB_ONLINE_INPROGRESS,
			    &trc_data1, sizeof(trc_data1));

			/* 「オンライン処理中」を返り値で返す。 */
			return (-EINPROGRESS);
		}
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
/*P1021013 deleted*/
		list_next = list_next->next;
	}

	/* 「HABオンライン処理中ではない」を返す。 */
	return (0);
}

/*# ********************************************************************
habchdev rwのオンライン処理を保留する。

返り値
 無し

ロック
 必須条件:	hdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
//void hsd_hab_online_suspend(
//	struct hsdrvl_device	*hdev)	/* i : HABのオンライン処理を
//					 *     保留させるsdMのhdev
//					 */
//{
//	/* habchdev rwのonineを保留する要因の数を1増やす。 */
//	hdev->hab_online_suspend_count++;
//}

/*# ********************************************************************
habchdev rwのオンライン処理の保留を解除する。

返り値
 無し

ロック
 必須条件:	hdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
//void hsd_hab_online_restart(
//	struct hsdrvl_device	*hdev)	/* i : HABのオンライン処理の
//					 *     保留を解除するsdMのhdev
//					 */
//{
//	/* habchdev rwのonineを保留する要因の数を1減らす。 */
//	hdev->hab_online_suspend_count--;
//
//	/* HABのオンライン処理で保留していて、保留する要因の数が
//	 * なくなっている場合、保留を解除する。
//	 */
//	if ((hdev->hab_online_pending == HSDRVL_ONLINE_PENDING_ON) &&
//	    (hdev->hab_online_suspend_count == 0)) {
//		complete(&hdev->hab_online_wait);
//	}
//}

/*# ********************************************************************
制御グループに属するミラーリング用擬似デバイスに関して、mrmng_update_wait_head
に接続されたmcmndをmrmng_req_headに戻す。また、使用されているdirty_mng構造体
を未使用状態にする。

返り値
 0 :		成功

ロック
 必須条件:	cgpcntl_lock
 確保解放:	hdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
//int hsd_move_mcmnd_and_free_dirty_belong_cgp(
//	struct hsdrvl_cgpcntl *hcgp)	/* i : 処理対象の制御グループの
//					 *     管理テーブルへのポインタ
//					 */
//{
//	struct list_head *list_next;
//	struct hsdrvl_device	*hdev;
//	unsigned long 	save_irq;
//
//
//	/* 制御グループに属する全てのミラーリング用擬似デバイスに対して、
//	 * hsd_move_mcmnd_to_req_head()とhsd_free_dirty_mng()を呼び出す
//	 */
//	list_next = hcgp->cgp_head.next;
//	while (list_next != &hcgp->cgp_head) {
//		hdev = list_entry(list_next, struct hsdrvl_device, cgp_list);
//		spin_lock_irqsave(hdev->hdev_lock, save_irq);
//
//		/* デバイスがミラーリング用擬似デバイスの場合、 */
//		if (HSDRVL_IS_MIRROR(hdev->disk_type)) {
//			/* hsd_move_mcmnd_to_req_head()を呼び出す */
//			hsd_move_mcmnd_to_req_head(hdev);
//
//			/* 自己整合性回復機能が有効な場合、
//			 * hsd_free_dirty_mng()を呼び出す
//			 */
//			if (hdev->minfo.minfo_mirror.control_opt.self_recv ==
//				HSDRVL_MIRROR_CONTROL_OPT_ON) {
//				hsd_free_dirty_mng(hdev);
//			}
//		}
//
//		spin_unlock_irqrestore(hdev->hdev_lock, save_irq);
//		list_next = list_next->next;
//	}
//
//	return (0);
//}

/*# ********************************************************************
habchdev rwのオンライン処理でミラーの状態をオンラインからオフラインに
変更する場合にドライバ内に保留しているI/O(mrmng_req_headに接続されたI/O)を
エラーにする。

返り値
 0 :		成功

ロック
 必須条件:	hdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
//int hsd_hab_online_req_error(
//	struct hsdrvl_device	*hdev)	/* i : HABのrw化でオフラインにする
//					 *     sdMのhdev
//					 */
//{
//	struct hsdrvl_minfo_mirror	*minfo_mirror;
//	struct hsdrvl_mcmnd		*mcmnd;
//	struct list_head		*list_next;
//	int	rc;
//
//
//	minfo_mirror = &hdev->minfo.minfo_mirror;
//
//	/* hsdldd内で保留中(mrmng_req_head)のmcmndを強制終了する */
//	while (1) {
//		rc = list_empty(&minfo_mirror->mrmng_req_head);
//
//		if (rc != 0) {
//			break;
//		}
//
//		list_next = minfo_mirror->mrmng_req_head.next;
//		mcmnd = list_entry(list_next, struct hsdrvl_mcmnd, mrmng_list);
//		list_del_init(list_next);
//
//		mcmnd->rcode = HSDRVL_END_THAT_ERROR;
//
//		hsd_mirror_blkdone(mcmnd);
//	}
//
//	return (0);
//}

/*# ********************************************************************
ACCCTL_IO_ERRORのRASLOGを出力するか判定し、アクセス制御状態変更後の
初回エラーなら出力する。

返り値
 無し

ロック
 必須条件:	hdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
//void hsd_log_accctl_io_error(
//	struct hsdrvl_device *hdev,
//				/* i : エラーが発生したデバイスのhdev */
//	int acc_status)		/* i : エラー発生時のacc_status */
//{
//	struct hsdrvl_cgpcntl	*hcgp;
//	atomic_t		*can_log_p;
//	int			can_log_flag;
//
//
//	/* エラーが発生したデバイスが属する制御グループの管理構造体を
//	 * 取得する。
//	 */
//	hcgp = &hsd_base.hcgp_array->hcgp[hdev->cgpid];
//
//	/* エラーが発生した時のアクセス制御状態に応じて、RASLOGを出力
//	 * してよいか判定するフラグを選ぶ。
//	 */
//	if (acc_status == HSDRVL_ACC_STATUS_DISABLE) {
//		can_log_p = &hcgp->can_log_accctl_io_error_disable;
//	} else {
//		can_log_p = &hcgp->can_log_accctl_io_error_ro;
//	}
//
//	/* アトミックにフラグの値を取得すると同時に0を設定する。
//	 * フラグが1だったら初回のエラーなので、RASLOGを出力する。
//	 */
//	can_log_flag = cmpxchg((__s32 *)can_log_p, 1, 0);
//	if (can_log_flag == 1) {
//		hsd_raslog(HSDRVL_R_ACCCTL_IO_ERROR, hdev, &acc_status, NULL);
//	}
//}

/*# ********************************************************************
MIRROR_ONLINE_FAILDのRASLOGを出力する。MIRROR_OFFLINE_IO_ERRORのRASLOGを
出力できるようにする。

返り値
 無し

ロック
 必須条件:	hdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
//void hsd_log_mirror_online_faild(
//	struct hsdrvl_device *hdev)
//				/* i : エラーが発生したデバイスのhdev */
//{
//	struct hsdrvl_minfo_mirror	*minfo_mirror;
//
//
//	minfo_mirror = &hdev->minfo.minfo_mirror;
//
//	hsd_raslog(HSDRVL_R_MIRROR_ONLINE_FAILD, hdev, NULL, NULL);
//
//	/* MIRROR_OFFLINE_IO_ERRORのRASLOGを出力できる状態にする。 */
//	minfo_mirror->can_log_mirror_offline_io_error = 1;
//}

/*P1020726 begin */
/*# ********************************************************************
オンライン処理 (replication device の online メイン処理) を
workqueue (非同期コンテキスト) 上で実行するコールバック。

返り値
 なし

ロック
 必須条件: なし
 確保解放: 
		hvr_rpl_device.hrdev_lock
 解放確保: なし
 確保のみ: なし
 解放のみ: なし

特記事項
 hvr_habcgpcntl_workで各hrdevを待ち合わせる処理となっている。
 hvr_repli_online_mainからReadを分離した場合、廃止予定の関数。

***********************************************************************/
void hvr_hab_online_work(
	struct work_struct *w)		   /* i:workqueue用構造体 */
{
	struct hvr_rpl_device *hrdev;
	struct hvr_repli_online_arg	online_arg; /* online引数の構造体 */
	struct hvr_base	*base;		/*! base構造体 */
	struct hvr_cgpcntl	*hcgp;	/*! 登録先制御グループの管理テーブル */
	struct hvr_t_hab_online_main_err	trc_data1;	/* 独自トレース */
	struct hvr_t_hab_online_ret	trc_data2;
	unsigned long		save_irq;/*! ロック時の割り込みレベル保存用 */
	int rc; /* 関数の戻り値の保存用 */
	
	hrdev = container_of(w, struct hvr_rpl_device, hab_online_work);
	base = hvr_get_hvr_base();
	rc = 0;

	/* 制御グループを取得 */
	hcgp = &base->hcgp_array->hcgp[hrdev->cgpid];

	/* online引数の構造体の初期化 */
	memset(&online_arg, 0, sizeof(struct hvr_repli_online_arg));

	/* 自ホスト名を設定する */
	/* online_argにデバイス名をコピー */
	strncpy(online_arg.repli_name, hrdev->devname, 
		sizeof(online_arg.repli_name));
	strncpy(online_arg.host_name, base->self_host.hostname, 
		sizeof(online_arg.host_name));
	online_arg.type = TYPE_ONLINE_HAB; /*P1021006*/
	online_arg.rc = 0;

	/* 01-02での実装　onlineのメイン処理を実行 */
	rc = hvr_repli_online_main(hrdev, &online_arg);

	/* hvr_repli_online_mainのエラー判定。01-02時点では分岐しないがエラーが
	 * 戻るようになった場合のために判定処理を追加しておく。
	 */
	if(rc != 0) {

		/* hvr_repli_online_main関数がエラーだった場合トレースを出力する */
		trc_data1.line_num = __LINE__;
		trc_data1.rc = rc;
		trc_data1.main_rc = online_arg.rc;
		trc_data1.arg_type = online_arg.type;
		strncpy(trc_data1.host_name, online_arg.host_name, 
			HVR_MAX_HOSTNAME);
		strncpy(trc_data1.hrdev_repli_name, online_arg.repli_name, 
			HVR_MAX_REPLI_DEVICENAME);
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_HAB_ONLINE_MAIN_ERR,
			&trc_data1, sizeof(trc_data1));
		/* 制御グループのキューにスケジュールが必要なので処理を継続する */

	}
/*P1020791 begin*/
    /*! すでにオンライン状態の時はRC_ONLINE_ALREADYを返すが、	*P1021582*
     *  typeにTYPE_ONLINE_FORCEを指定した場合、
     *  hvr_repli_online_mainはRC_ONLINE_ALREADYを返さない。
     */
	/* onlineのメイン処理エラー判定 */
	if(online_arg.rc != RC_SUCCESS) {
/*P1020791 end*/

		/* hrdev_lockを確保する */
		spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq);

		/* onlineのメイン処理がエラーだった場合、エラーを保存 */
		hrdev->hab_online_rc = online_arg.rc;

		/* hrdev_lockを解放する */
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq);

		/* エラーの場合のトレースを出力 */
		trc_data1.line_num = __LINE__;
		trc_data1.rc = rc;
		trc_data1.main_rc = online_arg.rc;
		trc_data1.arg_type = online_arg.type;
		strncpy(trc_data1.host_name, online_arg.host_name, 
			HVR_MAX_HOSTNAME);
		strncpy(trc_data1.hrdev_repli_name, online_arg.repli_name, 
			HVR_MAX_REPLI_DEVICENAME);
			/* 新規 or ラベルを変える　*/
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_HAB_ONLINE_MAIN_ERR,
			&trc_data1, sizeof(trc_data1));
		/* 制御グループのキューにスケジュールが必要なので処理を継続する */

	} else {

		/* hrdev_lockを確保する */
		spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq);

		/* 正常終了 */
		hrdev->hab_online_rc = 0;

		/* hrdev_lockを解放する */
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq);

	}

	/* hrdev_lockを確保する */
	spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq);

	/* online処理が終わったのでデバイスのフラグをリセット */
	hrdev->cgpcntl_work_req_flag = 0;

	/* hrdev_lockを解放する */
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq);

	/* hvr_habcgpcntl_workがコールされるwork_structをワークキューに投入 */
	queue_work(base->cgpcntl_wq, &hcgp->cgpcntl_work);

	/* completeの受け取り先がないので関数が終わったことをトレースに残す */
	trc_data2.line_num = __LINE__;
	trc_data2.hrdev = hrdev;
	trc_data2.rc = hrdev->hab_online_rc;
	strncpy(trc_data2.hrdev_repli_name, online_arg.repli_name, 
		HVR_MAX_REPLI_DEVICENAME);
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_HAB_ONLINE_RET,
		&trc_data2, sizeof(trc_data2));

	/* 完了通知を行う。01-02時点では待つ処理はない。*/
	complete(&hrdev->hab_rw_wait);
}

/*# ********************************************************************
replication device のオンライン処理を非同期に開始するため
workqueue に hab_online_work を投入する。

返り値
 なし

ロック
 必須条件: なし
 確保解放: なし
 解放確保: なし
 確保のみ: なし
 解放のみ: なし

 特記事項
 hvr_repli_online_mainからReadを分離した場合、廃止予定の関数。
 
***********************************************************************/
void hvr_hab_online_wq_submit(
	struct hvr_rpl_device *hrdev)	/* io : rw化の対象デバイス
									 * hab_online_rcにonlineの戻り値を
									 * 格納する
									 */
{
	struct hvr_base	*base;		/*! base構造体 */
	struct hvr_t_hab_online_enter	trc_data1;	/* 独自トレース */
	base = hvr_get_hvr_base();

	/* 処理通過のトレース保存 */
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_HAB_ONLINE_ENTER,
	&trc_data1, sizeof(trc_data1));

	/* hvr_hab_online_workが登録されたwork_structをワークキューに投入 */
	queue_work(base->cgpcntl_wq, &hrdev->hab_online_work);
}

/*P1020726 end */
/*P1021566 begin*/
/*# ****************************************************************************
リモートホストに接続する擬似デバイスの制御グループ、アクセス制御状態を取得する。

返り値
 0:		取得成功
 RC_EINVAL:	取得失敗(擬似デバイスが指定されていない)
 RC_ENOMEM:	取得失敗(メモリ確保失敗)
 RC_ENOENT_RPL:	取得失敗(指定した擬似デバイスが存在しない)
 RC_EIO:	取得失敗(通信エラー)
 RC_ERROR:	取得失敗(その他エラー)

ロック
 必須条件:      無し
 確保解放:      base_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

実行環境
 プロセスのみ

特記事項
 制御グループに属していない場合、acc_statusを参照しないこと。
 ・戻り値が0以外であるとき、引数のcpgidとacc_statusの値は不定で参照不可。
 ・引数cgpidが-1(対象擬似デバイスが制御グループに含まれない)で返る時は、
   acc_statusの値は不定、参照不可。
 ・本関数はクラスタの状態がReadyの時だけ呼び出し可能。
*******************************************************************************/
int hvr_get_cgpid_info_remote(
	char *rpl_name,		/* i  : 制御グループの情報を取得する
				 *      擬似デバイス名
				 */
	int  *cgpid,		/*  o : 相手ホストの制御グループ */
	int  *acc_status)	/*  o : 相手ホストのアクセス制御状態 */
{
	int	rc;		/*! 返り値                       */
	int	retcode;	/*! 返り値                       */
	int	line_num;	/*! エラー発生行                 */
	int	i;
	unsigned long		irq;
	struct hvr_base		*base;
	struct hvr_host		*host;
	struct hvr_connection	*conn;
	unsigned int		ope_type;
	struct hvr_tcp_sendmsg_mng 		*ope_mng;
	struct hvr_repli_get_cgpid_info_arg	cgpid_info_arg;
	struct hvr_t_get_cgpid_info_remote_ret trc_data1;
	struct hvr_t_get_cgpid_info_remote_err trc_data2;
	
	
	rc = 0;
	retcode = 0;
	line_num = __LINE__;
	
	/*! 0は制御グループでは有効な値のため、-1で初期化する */
	*cgpid = -1;
	*acc_status = -1;
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	
	/* 引数が指定されているか確認する */
	if (rpl_name == NULL) {
		trc_data2.rc = RC_EINVAL;
		trc_data2.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN,
		    HVR_T_GET_CGPID_INFO_REMOTE_ERR,
		    &trc_data2, sizeof(trc_data2));
		return (RC_EINVAL);
	}
	
	/* 自ホスト情報を取得する */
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
	
	/* 制御グループ情報を取得する擬似デバイス名を格納する */
	memset(&cgpid_info_arg, 0,
	       sizeof(struct hvr_repli_get_cgpid_info_arg));
	
	strncpy(cgpid_info_arg.rpl_name, rpl_name, 
		HVR_MAX_REPLI_DEVICENAME);
	
	/* 相手ホストに制御グループ情報取得を要求する */
	ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_COMMON, 
				      HVR_PKT_STYPE_GET_CGPID_INFO, 
				      HVR_PKT_SSTYPE_NONE, 
				      HVR_PKT_TYPE_REQ);
	
	ope_mng = hvr_tcp_create_sendmng(conn, 
					 ope_type, 
					 &cgpid_info_arg, 
					 sizeof(struct hvr_repli_get_cgpid_info_arg), 
					 hvr_tcp_send_operation_wait_callback);
	if (IS_ERR(ope_mng)) {
		trc_data2.rc = RC_ENOMEM;
		trc_data2.line_num = __LINE__;
		strncpy(trc_data2.rpl_name, rpl_name, 
			HVR_MAX_REPLI_DEVICENAME);
		hvr_global_trc(HVR_TRC_MAIN,
		    HVR_T_GET_CGPID_INFO_REMOTE_ERR,
		    &trc_data2, sizeof(trc_data2));
		return (RC_ENOMEM);
	}
	
	rc = hvr_tcp_send_operation_wait(ope_mng);
	
	switch (rc) {
	case 0:
		if (ope_mng->result == 0) {
			/* 制御グループ情報の取得成功 */
			/* 取得した情報をargにコピーする */
			if (ope_mng->resp_packet_size ==
				sizeof(struct hvr_repli_get_cgpid_info_arg)) {
				memcpy(&cgpid_info_arg, ope_mng->resp_packet_body + HVR_TCP_PKT_HDR_SZ,
					min_t(size_t,
						sizeof(struct hvr_repli_get_cgpid_info_arg),
						ope_mng->resp_packet_size));
				
				retcode = RC_SUCCESS;
				*cgpid = cgpid_info_arg.cgpid;
				*acc_status = cgpid_info_arg.acc_status;
			} else {
				retcode  = RC_EIO;
				line_num = __LINE__;
			}
		} else if (ope_mng->result == -ENODEV) {
			/* 指定した擬似デバイスが構成されていなかった */
			retcode = RC_ENOENT_RPL;
			line_num = __LINE__;
		} else {
			retcode  = RC_EIO;
			line_num = __LINE__;
		}
		break;
	case -ENOMEM:
		retcode  = RC_ENOMEM;
		line_num = __LINE__;
		break;
	default:
		retcode  = RC_ERROR;
		line_num = __LINE__;
		break;
	}
	
	hvr_tcp_destroy_sendmng(ope_mng);
	
	if (retcode != RC_SUCCESS) {
		/* エラー時の独自トレースを採取する */
		trc_data2.rc = retcode;
		trc_data2.line_num = line_num;
		strncpy(trc_data2.rpl_name, rpl_name, 
			HVR_MAX_REPLI_DEVICENAME);
		hvr_global_trc(HVR_TRC_MAIN,
		    HVR_T_GET_CGPID_INFO_REMOTE_ERR,
		    &trc_data2, sizeof(trc_data2));
		return (retcode);
	}
	
	/* 正常終了 */
	trc_data1.rc = RC_SUCCESS;
	trc_data1.line_num = __LINE__;
	trc_data1.cgpid = *cgpid;
	trc_data1.acc_status = *acc_status;
	strncpy(trc_data1.rpl_name, rpl_name, 
		HVR_MAX_REPLI_DEVICENAME);
	hvr_global_trc(HVR_TRC_MAIN,
	    HVR_T_GET_CGPID_INFO_REMOTE_RET,
	    &trc_data1, sizeof(trc_data1));
	
	return (RC_SUCCESS);
}
/*P1021566 end*/
