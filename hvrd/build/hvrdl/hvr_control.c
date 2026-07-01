/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#include <linux/module.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/namei.h>
#include <linux/dcache.h>
#include <linux/vmalloc.h>

#include "hvr_base.h"
#include "hvr_ioctl.h"
#include "hvr_replication_device.h"
#include "hvr_control_kern.h"

/* キャラクタデバイス/dev/hvrctlに対応するメソッド */
static struct file_operations hvr_drvctl_fops = {
	.owner		= THIS_MODULE,
	.open		= hvr_drvctl_open,
	.release	= hvr_drvctl_release,
	.read		= hvr_drvctl_read,
	.write		= hvr_drvctl_write,
	.unlocked_ioctl	= hvr_drvctl_ioctl,
};

/* キャラクタデバイスを管理する構造体(hvr_ctl_chrdev)
 * Todo: 本変数の格納先を決定する。hvr_baseで問題なさそうだが
 * 念のため確認
 */
static struct hvr_drv_control_chrdev *hvr_ctl_chrdev;

/*# ****************************************************************************
ドライバ全体のコントロール用キャラクタデバイス(/dev/hvrctl)を作成する

返り値
 0     :	正常終了
 0以外 :	異常終了

ロック
 必須条件:	無し
 確保解放:	/dev/のi_mutex
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*******************************************************************************/
int hvr_create_drv_control_chdev(void)
{
	int rc;				/* 呼出関数のリターンコード */
	int retcode;			/* 本関数のリターンコード */
	struct path path;		/* /dev/のpath構造体 */
	struct dentry *dentry;		/* /dev/hvrctlのディレクトリエントリ */
	struct user_namespace *user_ns;	/* ユーザー名前空間 */


	retcode = 0;
	rc = 0;
	dentry = NULL;
	user_ns = NULL;

	/* キャラクタデバイス管理用構造体のメモリを確保する */
	hvr_ctl_chrdev = (struct hvr_drv_control_chrdev *)vmalloc(
		sizeof(struct hvr_drv_control_chrdev));
	if (hvr_ctl_chrdev == NULL) {
		/* 確保に失敗したら、独自トレースにその旨出力する */
		//hvr_global_trc();
		retcode = -ENOMEM;
		goto error1;
	}
	/* 構造体を一旦ゼロクリアする */
	memset(hvr_ctl_chrdev, 0, sizeof(struct hvr_drv_control_chrdev));

	/* /dev/hvrctlのデバイス番号をカーネルに登録する */
	rc = alloc_chrdev_region(&hvr_ctl_chrdev->hvrctl_devno, 0, 1,
		HVR_DRVCTL_DEVICENAME);
	if (rc != 0) {
		/* Todo:登録に失敗した事をトレース採取 */
		//hvr_global_trc();
		pr_err("failed: alloc_chrdev_region() rc = %d,%d\n", rc, __LINE__);
		retcode = -ENOMEM;
		goto error2;
	}

	/* /dev/hvrctlをキャラクタデバイスとして登録するための
	 * cdev構造体を初期化し、カーネルにcdev構造体を登録する
	 */
	cdev_init(&hvr_ctl_chrdev->chrdev, &hvr_drvctl_fops);
	hvr_ctl_chrdev->chrdev.owner = THIS_MODULE;
	rc = cdev_add(&hvr_ctl_chrdev->chrdev, hvr_ctl_chrdev->hvrctl_devno, 1);
	if (rc != 0) {
		/* Todo:登録に失敗した事をトレース採取 */
		//hvr_global_trc();
		pr_err("failed: cdev_add() rc = %d,%d\n", rc, __LINE__);
		retcode = rc;
		goto error3;
	}

	/* /dev/のpath構造体を取得する */
	memset(&path, 0, sizeof(path));
	rc = kern_path(HVR_DRVCTL_IFDEVNAME_FOR_LOOKUP,
		LOOKUP_DIRECTORY, &path);
	if (rc != 0) {
		/* Todo:取得に失敗した事をトレース採取 */
		//hvr_global_trc();
		pr_err("failed: kern_path() rc = %d,%d\n", rc, __LINE__);
		retcode = rc;
		goto error3;
	}

	/* lookup_one_len(),vfs_mknod()の実行中はinodeを
	 * 排他(Reader/Writerセマフォのwriteロック)する
	 */
	inode_lock(path.dentry->d_inode);

	/* /dev/hvrctlのディレクトリエントリ構造体を得る */
	dentry = lookup_one_len(HVR_DRVCTL_DEVICENAME, path.dentry,
		strlen(HVR_DRVCTL_DEVICENAME));
	rc = PTR_ERR(dentry);
	if (IS_ERR(dentry)) {
		/* Todo:ディレクトリエントリの取得に失敗した事をトレース採取 */
		//hvr_global_trc();
		pr_err("failed: lookup_one_len() rc = %d,%d\n", rc, __LINE__);
		retcode = rc;
		goto error4;
	}

	user_ns = mnt_user_ns(path.mnt);
	/* /dev/hvrctlを作成する */
	rc = vfs_mknod(user_ns, path.dentry->d_inode, dentry,
		S_IFCHR|S_IRUSR|S_IWUSR|S_IRGRP|S_IROTH,
		hvr_ctl_chrdev->hvrctl_devno);

	/* /dev/hvrctlのディレクトリエントリ参照数を下げる */
	dput(dentry);
	/* inode.i_mutexをアンロックする */
	inode_unlock(path.dentry->d_inode);
	/* /dev/hvrctlのパス参照数を下げる */
	path_put(&path);
	/* dput(), inode_unlock(), path_put()は値を返さない。
	 * また、vfs_mknod()の成否にかかわらず呼び出しが必要なため、
	 * vfs_mknod()の成否判定より先に呼び出す。
	 */
	if (rc != 0) {
		/* /dev/hvrctlの作成に失敗したら、独自トレースに
		 * その旨出力する
		 */
		//hvr_global_trc();
		pr_err("failed: vfs_mknod() rc = %d,%d\n", rc, __LINE__);
		retcode = rc;
		goto error3;
	}

	return (0);

error4:
	/* inode.i_mutexをアンロックする */
	inode_unlock(path.dentry->d_inode);
error3:
	/* cdev構造体を削除する */
	cdev_del(&hvr_ctl_chrdev->chrdev);
	/* /dev/hvrctlのデバイス番号をカーネルから削除する */
	unregister_chrdev_region(hvr_ctl_chrdev->hvrctl_devno, 1);
error2:
	vfree(hvr_ctl_chrdev);
error1:
	return (retcode);
}

/*# ****************************************************************************
ドライバ全体のコントロール用キャラクタデバイス(/dev/hvrctl)の削除処理を行う

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	/dev/のi_mutex
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*******************************************************************************/
void hvr_release_drv_control_chdev(void)
{
	int rc;				/* 呼出関数のリターンコード */
	struct path path;		/* /dev/のpath構造体 */
	struct dentry *dentry;		/* /dev/hvrctlのディレクトリエントリ */
	struct user_namespace *user_ns;	/* ユーザー名前空間 */


	rc = 0;
	memset(&path, 0, sizeof(path));

	/* /dev/のpath構造体を取得する */
	rc = kern_path(HVR_DRVCTL_IFDEVNAME_FOR_LOOKUP,
		LOOKUP_DIRECTORY, &path);
	if (rc != 0) {
		/* 構造体の取得に失敗したら、以後の処理は出来ないので
		 * そのまま放置してreturnする
		 */
		pr_err("failed: kern_path() rc = %d,%d\n", rc, __LINE__);
		return;
	}

	/* lookup_one_len(),vfs_unlink()の実行中はinodeを
	 * 排他(Reader/Writerセマフォのwriteロック)する
	 */
	inode_lock(path.dentry->d_inode);

	/* /dev/hvrctlのディレクトリエントリ構造体を得る */
	dentry = lookup_one_len(HVR_DRVCTL_DEVICENAME, path.dentry,
		strlen(HVR_DRVCTL_DEVICENAME));
	rc = PTR_ERR(dentry);
	if (IS_ERR(dentry)) {
		/* inode.i_mutexをアンロックする */
		inode_unlock(path.dentry->d_inode);
		pr_err("failed: lookup_one_len() rc = %d,%d\n", rc, __LINE__);
		/* 構造体の取得に失敗したら、以後の処理は出来ないので
		 * そのまま放置してreturnする
		 */
		return;
	}

	user_ns = mnt_user_ns(path.mnt);
	/* /dev/hvrctlを削除する */
	vfs_unlink(user_ns, path.dentry->d_inode, dentry, NULL);

	/* /dev/hvrctlのディレクトリエントリ参照数を下げる */
	dput(dentry);
	/* inode.i_mutexをアンロックする */
	inode_unlock(path.dentry->d_inode);
	/* /dev/のパス参照数を下げる */
	path_put(&path);

	/* cdev構造体を削除する */
	cdev_del(&hvr_ctl_chrdev->chrdev);
	/* /dev/hsdlctlのデバイス番号をカーネルから削除する */
	unregister_chrdev_region(hvr_ctl_chrdev->hvrctl_devno, 1);
	vfree(hvr_ctl_chrdev);

	return;
}
