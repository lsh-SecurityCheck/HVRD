/* Copyright (C) 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */
/*P1020690 add file*/

#include <linux/module.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/namei.h>
#include <linux/dcache.h>
#include <linux/vmalloc.h>

#include "hvr_base.h"
#include "hvr_ioctl.h"
#include "hvr_replication_device.h"
#include "hvr_service.h"
#include "hvr_trace_data.h"
#include "hvr_trace.h"


/* キャラクタデバイス/dev/hvrsvcに対応するメソッド */
static struct file_operations hvr_svc_fops = {
	.owner		= THIS_MODULE,
	.open		= hvr_drvsvc_open,
	.release	= hvr_drvsvc_release,
	.read		= hvr_drvsvc_read,
	.write		= hvr_drvsvc_write,
	.unlocked_ioctl	= NULL,
};

/* キャラクタデバイスを管理する構造体(hvr_svc_chrdev) */
static struct hvr_drv_service_chrdev *hvr_svc_chrdev;


/*# ****************************************************************************
ドライバ全体のコントロール用キャラクタデバイス(/dev/hvrsvc)を作成する

返り値
 0:		正常終了
 0以外:		異常終了

ロック
 必須条件:	無し
 確保解放:	/dev/のi_mutex
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし

*******************************************************************************/
int hvr_create_drv_service_chdev(void)
{
	int rc;				/* 呼出関数のリターンコード */
	int retcode;			/* 本関数のリターンコード */
	struct path path;		/* /dev/のpath構造体 */
	struct dentry *dentry;		/* /dev/hvrsvcのディレクトリエントリ */
	struct user_namespace *user_ns;	/* ユーザー名前空間 */
	int line_num;			/* エラー発生行 */
	
	struct hvr_t_create_svc_chdev_err		trc_data1;

	retcode = 0;
	rc = 0;
	dentry = NULL;
	user_ns = NULL;
	line_num = 0;

	/* キャラクタデバイス管理用構造体のメモリを確保する */
	hvr_svc_chrdev = (struct hvr_drv_service_chrdev *)vmalloc(
		sizeof(struct hvr_drv_service_chrdev));
	if (hvr_svc_chrdev == NULL) {
		/* 確保に失敗したら、独自トレースにその旨出力する */
		line_num = __LINE__;
		retcode = -ENOMEM;
		goto error1;
	}
	/* 構造体を一旦ゼロクリアする */
	memset(hvr_svc_chrdev, 0, sizeof(struct hvr_drv_service_chrdev));

	/* /dev/hvrsvcのデバイス番号をカーネルに登録する */
	rc = alloc_chrdev_region(&hvr_svc_chrdev->hvrsvc_devno, 0, 1,
		HVR_DRVSVC_DEVICENAME);
	if (rc != 0) {
		/* Todo:登録に失敗した事をトレース採取 */
		line_num = __LINE__;
		retcode = -ENOMEM;
		goto error2;
	}

	/* /dev/hvrsvcをキャラクタデバイスとして登録するための
	 * cdev構造体を初期化し、カーネルにcdev構造体を登録する
	 */
	cdev_init(&hvr_svc_chrdev->chrdev, &hvr_svc_fops);
	hvr_svc_chrdev->chrdev.owner = THIS_MODULE;
	rc = cdev_add(&hvr_svc_chrdev->chrdev, hvr_svc_chrdev->hvrsvc_devno, 1);
	if (rc != 0) {
		/* Todo:登録に失敗した事をトレース採取 */
		line_num = __LINE__;
		retcode = rc;
		goto error3;
	}
	
	/* /dev/のpath構造体を取得する */
	memset(&path, 0, sizeof(path));
	rc = kern_path(HVR_DRVSVC_IFDEVNAME_FOR_LOOKUP,
		LOOKUP_DIRECTORY, &path);
	if (rc != 0) {
		/* Todo:取得に失敗した事をトレース採取 */
		line_num = __LINE__;
		retcode = rc;
		goto error3;
	}

	/* lookup_one_len(),vfs_mknod()の実行中はinodeを
	 * 排他(Reader/Writerセマフォのwriteロック)する
	 */
	inode_lock(path.dentry->d_inode);
	
	/* /dev/hvrsvcのディレクトリエントリ構造体を得る */
	dentry = lookup_one_len(HVR_DRVSVC_DEVICENAME, path.dentry,
		strlen(HVR_DRVSVC_DEVICENAME));
	rc = PTR_ERR(dentry);
	if (IS_ERR(dentry)) {
		/* Todo:ディレクトリエントリの取得に失敗した事をトレース採取 */
		line_num = __LINE__;
		retcode = rc;
		goto error4;
	}

	user_ns = mnt_user_ns(path.mnt);
	/* /dev/hvrsvcを作成する */
	rc = vfs_mknod(user_ns, path.dentry->d_inode, dentry,
		S_IFCHR|S_IRUSR|S_IWUSR|S_IRGRP|S_IROTH,
		hvr_svc_chrdev->hvrsvc_devno);

	/* /dev/hvrsvcのディレクトリエントリ参照数を下げる */
	dput(dentry);
	/* inode.i_mutexをアンロックする */
	inode_unlock(path.dentry->d_inode);
	/* /dev/hvrsvcのパス参照数を下げる */
	path_put(&path);
	/* dput(), inode_unlock(), path_put()は値を返さない。
	 * また、vfs_mknod()の成否にかかわらず呼び出しが必要なため、
	 * vfs_mknod()の成否判定より先に呼び出す。
	 */
	if (rc != 0) {
		/* /dev/hvrsvcの作成に失敗したら、独自トレースに
		 * その旨出力する
		 */
		line_num = __LINE__;
		retcode = rc;
		goto error3;
	}

	return (0);

error4:
	/* inode.i_mutexをアンロックする */
	inode_unlock(path.dentry->d_inode);
error3:
	/* cdev構造体を削除する */
	cdev_del(&hvr_svc_chrdev->chrdev);
	/* /dev/hvrsvcのデバイス番号をカーネルから削除する */
	unregister_chrdev_region(hvr_svc_chrdev->hvrsvc_devno, 1);
error2:
	vfree(hvr_svc_chrdev);
error1:
	trc_data1.line_num = line_num;
	trc_data1.rc = retcode;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_CREATE_SVC_CHDEV_ERR,
		&trc_data1, sizeof(trc_data1));
	return (retcode);
}


/*# ****************************************************************************
ドライバ全体のコントロール用キャラクタデバイス(/dev/hvrsvc)の削除処理を行う

返り値
 なし

ロック
 必須条件:	無し
 確保解放:	/dev/のi_mutex
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし

*******************************************************************************/
void hvr_release_drv_service_chdev(void)
{
	int rc;				/* 呼出関数のリターンコード */
	struct path path;		/* /dev/のpath構造体 */
	struct dentry *dentry;		/* /dev/hvrsvcのディレクトリエントリ */
	struct user_namespace *user_ns;	/* ユーザー名前空間 */
/*P1020773 begin*/
	unsigned long irq;
	struct hvr_base *base;
	struct hvr_hamon_if *hamon_if;
	struct list_head *ent;
	struct hvr_daemon_req_comm *comm;
	struct hvr_daemon_req_comm *comm_end;

	base = hvr_get_hvr_base();
	hamon_if = base->hamon_if;
/*P1020773 end*/

	rc = 0;
	memset(&path, 0, sizeof(path));

/*P1021209 delete*/
	
	/* /dev/のpath構造体を取得する */
	rc = kern_path(HVR_DRVSVC_IFDEVNAME_FOR_LOOKUP,
		LOOKUP_DIRECTORY, &path);
	if (rc != 0) {
		/* 構造体の取得に失敗したら、以後の処理は出来ないので
		 * そのまま放置してreturnする
		 */
		pr_err("failed: kern_path() rc = %d,%d\n", rc, __LINE__);	/*P1020774*/
		return;
	}
	
	/* lookup_one_len(),vfs_unlink()の実行中はinodeを
	 * 排他(Reader/Writerセマフォのwriteロック)する
	 */
	inode_lock(path.dentry->d_inode);
	
	/* /dev/hvrsvcのディレクトリエントリ構造体を得る */
	dentry = lookup_one_len(HVR_DRVSVC_DEVICENAME, path.dentry,
		strlen(HVR_DRVSVC_DEVICENAME));
	rc = PTR_ERR(dentry);
	if (IS_ERR(dentry)) {
		/* inode.i_mutexをアンロックする */
		inode_unlock(path.dentry->d_inode);
		
		/* 構造体の取得に失敗したら、以後の処理は出来ないので
		 * そのまま放置してreturnする
		 */
		pr_err("failed: lookup_one_len() rc = %d,%d\n", rc, __LINE__);	/*P1020774*/
		return;
	}

	user_ns = mnt_user_ns(path.mnt);
	/* /dev/hvrsvcを削除する */
	vfs_unlink(user_ns, path.dentry->d_inode, dentry, NULL);

	/* /dev/hvrsvcのディレクトリエントリ参照数を下げる */
	dput(dentry);
	/* inode.i_mutexをアンロックする */
	inode_unlock(path.dentry->d_inode);
	/* /dev/のパス参照数を下げる */
	path_put(&path);

	/* cdev構造体を削除する */
	cdev_del(&hvr_svc_chrdev->chrdev);
	/* /dev/hsdlctlのデバイス番号をカーネルから削除する */
	unregister_chrdev_region(hvr_svc_chrdev->hvrsvc_devno, 1);
	vfree(hvr_svc_chrdev);
	
	/*P1020773 P1021209 begin*/
	spin_lock_irqsave(&hamon_if->hamon_svc_lock, irq);
	/* 処理中キューから要求を取り出す */
	/* 要求待ちキューから要求を取り出す */
	/*P1021209 begin*/
	list_for_each_entry_safe(comm, comm_end, &hamon_if->hamon_request_q, entry) {
		/* タイマーを削除する */
		spin_unlock_irqrestore(&hamon_if->hamon_svc_lock, irq);
		del_timer_sync(&comm->req_timeout);
		spin_lock_irqsave(&hamon_if->hamon_svc_lock, irq);
		/* 要求待ちキューから削除する */
		list_del_init(&comm->entry);
		hvr_free_daemon_request(comm);
	}
	list_for_each_entry_safe(comm, comm_end, &hamon_if->hamon_completion_q, entry) {
		/* タイマーを削除する */
		spin_unlock_irqrestore(&hamon_if->hamon_svc_lock, irq);
		del_timer_sync(&comm->req_timeout);
		spin_lock_irqsave(&hamon_if->hamon_svc_lock, irq);
		/* 処理中キューから削除する */
		list_del_init(&comm->entry);
		hvr_free_daemon_request(comm);
	}
	/*P1021209 end*/
	spin_unlock_irqrestore(&hamon_if->hamon_svc_lock, irq);
	vfree(hamon_if);
	/*P1020773 P1021209 end*/

	return;
}

/*# ****************************************************************************
HAモニタインタフェース用初期化

返り値
 なし

ロック
 必須条件:	無し
 確保解放:	base_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_init_hamon_if(void)
{
	struct hvr_base *base;		/* base構造体 */
	struct hvr_hamon_if *hamon_if;
	unsigned long save_irq;	

	save_irq = 0;
	base = hvr_get_hvr_base();

	/* キャラクタデバイス管理用構造体のメモリを確保する */
	hamon_if = (struct hvr_hamon_if *)vmalloc(
		sizeof(struct hvr_hamon_if));
	if (hamon_if == NULL) {
		/* 確保に失敗したら、独自トレースにその旨出力する */
		//hvr_global_trc();
		return -ENOMEM;
	}

	spin_lock_irqsave(&base->base_lock, save_irq);
	base->hamon_if = hamon_if;
	spin_unlock_irqrestore(&base->base_lock, save_irq);

	/* 構造体をゼロクリアする */
	memset(hamon_if, 0, sizeof(struct hvr_hamon_if));

	/* 新しい要求のwaitqueueの初期化 */
	init_waitqueue_head(&hamon_if->service_read_waitq);
	
	INIT_LIST_HEAD(&hamon_if->hamon_request_q);
	INIT_LIST_HEAD(&hamon_if->hamon_completion_q);

	spin_lock_init(&hamon_if->hamon_svc_lock);

	/* /dev/hvrsvcデバイスファイルを作成する */
	hvr_create_drv_service_chdev();

	return 0;
}
