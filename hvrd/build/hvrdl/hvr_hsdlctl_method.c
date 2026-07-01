/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/* P1010122 add file */

#include <linux/kernel.h>
#include <linux/gfp.h>
#include <linux/slab.h>

#include "hvr_ioctl.h"
#include "hvr_control_kern.h"
#include "hvr_macros.h"
#include "hvr_replication_device.h"
#include "hvr_hab.h"
#include "hvr_trace_data.h"

/*# ********************************************************************
/dev/hsdlctlのオープン処理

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
int hvr_hsdlctl_open(struct inode *inode, struct file *filep)
{


	/* 何も処理せずに成功を返す */
	return (0);
}

/*# ********************************************************************
/dev/hsdlctlのクローズ処理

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
int hvr_hsdlctl_release(struct inode *inode, struct file *filep)
{


	/* 何も処理せずに成功を返す */
	return (0);
}

/*# ********************************************************************
HA Boosterに対するコマンド文の構文解析

返り値
  0	 :	成功
 -EINVAL :	構文エラー

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
int hvr_hsdlctl_parsecommand(
	char *cmdline,
	struct hvr_hsdlctl_cmdparam *cmdparam)
{
	int retcode;			/*! 本関数のリターンコード */
	int cgpid;			/*! 制御グループIDを格納するための
					 *! 一時変数
					 */
	char paramstr[HVR_MAX_DEVNAME];	/*! デバイス名を格納するための
					 *! 一時変数(32バイト)
					 */
	long paramval;			/*! 数値で指定されるパラメタを
					 *! 格納するための一時変数
					 */
	char dummy[2];			/*! パラメタ部分の後ろに来る不正な
					 *! 文字列を拾うためのダミーバッファ
					 */


	if (sscanf(cmdline, "%d,reg=%15s %1s",
	    &cgpid, paramstr, dummy) == 2) {
		/* コマンド列は制御グループへのデバイスの登録 */
		strncpy(cmdparam->devname, paramstr,
			HVR_MAX_DEVNAME);
		cmdparam->cgpid = cgpid;
		retcode = HVR_HAB_OP_REGDEV;
	} else if (sscanf(cmdline, "%d,unreg=%15s %1s",
	    &cgpid, paramstr, dummy) == 2) {
		/* コマンド列は制御グループからのデバイスの削除 */
		strncpy(cmdparam->devname, paramstr,
			 HVR_MAX_DEVNAME);
		cmdparam->cgpid = cgpid;
		retcode = HVR_HAB_OP_UNREGDEV;
	} else if (sscanf(cmdline, "%d,status=%7s %1s",
	    &cgpid, paramstr, dummy) == 2) {
		/* コマンド列は制御グループのアクセス制御状態の変更 */
		cmdparam->cgpid = cgpid;
		retcode = HVR_HAB_OP_CHDEV;
		if (strncmp(paramstr, "rw", 3) == 0) {
			cmdparam->status = HVR_ACC_STATUS_RW;
			cmdparam->nw_check_skip = 0;		/*P1021397*/
/*P1021390 begin*/
		} else if (strncmp(paramstr, "rw_s", 5) == 0) {
			/* 系切替で既に旧実行系がダウン・ネットワーク
			 * 遮断を実施済みのため、HVRD内ではホスト間の
			 * 通信チェック(3sタイムアウト)はスキップする。
			 */
			cmdparam->status = HVR_ACC_STATUS_RW;
			cmdparam->nw_check_skip = 1;		/*P1021397*/
/*P1021390 end*/
		} else if (strncmp(paramstr, "ro", 3) == 0) {
			cmdparam->status = HVR_ACC_STATUS_RO;
		} else if (strncmp(paramstr, "disable", 8) == 0) {
			cmdparam->status = HVR_ACC_STATUS_DISABLE;
		} else {
			retcode = -EINVAL;
		}
	} else if (sscanf(cmdline, "%d,rw_to=%ld %1s",
	    &cgpid, (long*)&paramval, dummy) == 2) {
		/* コマンド列は制御グループのrw化のタイムアウト時間の変更 */
		cmdparam->cgpid = cgpid;
		retcode = HVR_HAB_OP_SETCGP;
		if ((paramval < 0) ||
		    (paramval > HVR_HAB_RWTO_MAX)) {
			retcode = -EINVAL;
		}
		/* 変更しないパラメタは-1を入れておく */
		cmdparam->rw_timeout = paramval;
		cmdparam->disable_timeout = -1;
		cmdparam->use_io_cancel = -1;
	} else if (sscanf(cmdline, "%d,disable_to=%ld %1s",
	    &cgpid, (long*)&paramval, dummy) == 2) {
		/* コマンド列は制御グループのdisable化のタイムアウト
		 * 時間の変更
		 */
		cmdparam->cgpid = cgpid;
		retcode = HVR_HAB_OP_SETCGP;
		if ((paramval < 0) ||
		    (paramval > HVR_HAB_DITO_MAX)) {
			retcode = -EINVAL;
		}
		/* 変更しないパラメタは-1を入れておく */
		cmdparam->rw_timeout = -1;
		cmdparam->disable_timeout = paramval;
		cmdparam->use_io_cancel = -1;
	} else if (sscanf(cmdline, "%d,use_io_cancel=%3s %1s",
	    &cgpid, paramstr, dummy) == 2) {
		/* コマンド列はI/O強制終了機能の使用可否の変更 */
		cmdparam->cgpid = cgpid;
		retcode = HVR_HAB_OP_SETCGP;
		/* 変更しないパラメタは-1を入れておく */
		cmdparam->rw_timeout = -1;
		cmdparam->disable_timeout = -1;
		if (strncmp(paramstr, "yes", 4) == 0) {
			cmdparam->use_io_cancel = HVR_HAB_USE_IOCANCEL;
		} else if (strncmp(paramstr, "no", 3) == 0) {
			cmdparam->use_io_cancel = HVR_HAB_NOUSE_IOCANCEL;
		} else {
			retcode = -EINVAL;
		}
	} else {
		retcode = -EINVAL;
	}

	if ((retcode != -EINVAL) &&
	    ((cgpid < 0) || (cgpid >= HVR_HAB_MAXCGPNUM))) {
		/* 制御グループIDが不正であることを示す-ERANGEを
		 * 返却値にセットする
		 */
		retcode = -ERANGE;
	}

	return (retcode);
}

/*# ********************************************************************
/dev/hsdlctlからのread処理

返り値
  0	 :	成功(後続のデータは無し)
 >0	 :	成功(後続のデータが有る可能性がある)
 -EFAULT :	データコピー中にエラーが発生した
 -ENOMEM :	一時バッファの確保に失敗した

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
ssize_t hvr_hsdlctl_read(
	struct file *filep,	/* i : /dev/hsdlctlに対応するfile構造体 */
	char __user *ubuf,	/* o : アクセス制御状態の一覧書き込み先の
				 *     ユーザバッファの先頭アドレス
				 */
	size_t len,		/* i : ユーザバッファの大きさ */
	loff_t *off)		/* io: ユーザバッファの書き込み開始地点の
				 *     オフセット
				 */
{
	int rc;			/*! 呼出した関数の返却値 */
	char *kbuf;		/*! パラメータ一覧を格納する一時バッファ */
	unsigned long copysz;	/*! コピーするサイズ */


	/* 一時バッファ用のメモリを確保する */
	kbuf = vmalloc(HVR_HAB_CGPSTATBUF_SIZE);
	if (kbuf == NULL) {
		return (-ENOMEM);
	}

	/* 制御グループのパラメータ一覧をバッファに格納する
	 * (rcにはパラメタ一覧の文字列長が返ってくる)
	 */
	rc = hvr_hablsdev(kbuf, HVR_HAB_CGPSTATBUF_SIZE, off);

	/* 指定されたオフセットがパラメータ一覧のサイズを超えて
	 * いる場合は0を返す(コピーする対象が無い)
	 */
	if (rc <= *off) {
		/* 確保しておいた一時バッファを解放する */
		vfree(kbuf);
		return (0);
	}

	/* ユーザ空間上のバッファにパラメータ一覧をコピーする
	 * (rc(hvr_hablsdev()が作成した文字列の長さ)、引数len、
	 * rc-*off(コピーすべき文字列の残りの長さ)のうち
	 * 一番小さい値を、コピーするサイズとして使用する)
	 */
	copysz = (len < rc)?(len):(rc);
	copysz = ((rc - *off) < copysz)?(rc - *off):(copysz);
	rc = copy_to_user(ubuf, kbuf + *off, copysz);
	if (rc != 0) {
		/* 確保しておいた一時バッファを解放する */
		vfree(kbuf);
		return (-EFAULT);
	}

	/* 呼出元が指定したオフセット値の変数を更新する */
	*off += copysz;

	/* 確保しておいた一時バッファを解放する */
	vfree(kbuf);

	/* コピーした文字列長を返却値としてリターンする */
	return ((ssize_t)copysz);
}

/*# ********************************************************************
/dev/hsdlctlへのwrite処理

返り値
 >=0	 :	成功(書き込んだデータのサイズが返る)
 -ENOMEM :	一時バッファの確保に失敗

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
ssize_t hvr_hsdlctl_write(
	struct file *filep,	/* i : /dev/hsdlctlに対応するfile構造体 */
	const char __user *ubuf,/* o : アクセス制御状態の一覧書き込み先の
				 *     ユーザバッファの先頭アドレス
				 */
	size_t len,		/* i : ユーザバッファの大きさ */
	loff_t *off)		/* io: ユーザバッファの書き込み開始地点の
				 *     オフセット
				 */
{
	int rc;			/*! 呼出した関数の返却値 */
	long retcode;		/*! 本関数のリターンコード */
	char *kbuf;		/*! 指定されたコマンドを格納するバッファ */
	struct hvr_hsdlctl_cmdparam cmdparam;
				/*! コマンドの解析結果を格納する構造体 */


	/* デフォルトの返り値として、指定されたユーザバッファの大きさを
	 * 設定する
	 */
	retcode = len;

	/* コマンドを格納するバッファを確保する */
	kbuf = (char*)kmalloc(len + 1, GFP_KERNEL);
	if (kbuf == NULL) {
		retcode = -ENOMEM;
		goto error1;
	}

	/* コマンドをユーザ空間からコピーする */
	rc = copy_from_user(kbuf, ubuf, len);
	if (rc != 0) {
		retcode = -EFAULT;
		goto error2;
	}
	/* バッファオーバラン防止のため、バッファ末尾に'\0'を書き込む */
	kbuf[len] = '\0';

	/* ユーザ空間からコピーしたコマンドを解析し、制御用パラメータを得る */
	memset(&cmdparam, '\0', sizeof(cmdparam));
	rc = hvr_hsdlctl_parsecommand(kbuf, &cmdparam);

	/* 解析したコマンドに基づき、各メイン処理に分岐する */
	switch (rc) {
	case HVR_HAB_OP_REGDEV:
		/* reg:制御グループにデバイスを登録する */
		rc = hvr_habregdev(cmdparam.cgpid, cmdparam.devname);
		break;
	case HVR_HAB_OP_UNREGDEV:
		/* unreg:制御グループからデバイスを削除する */
		rc = hvr_habunregdev(cmdparam.cgpid, cmdparam.devname);
		break;
	case HVR_HAB_OP_CHDEV:
		rc = hvr_habchdev(cmdparam.cgpid, cmdparam.status,	/*P1021397*/
				  cmdparam.nw_check_skip);		/*P1021397*/
		break;
		/* 01-02では対象外のため、コメントアウト */
//	case HVR_HAB_OP_SETCGP:
//		/* rw_to/disable_to/use_io_cancel:制御グループの制御パラメタを
//		 * 設定する
//		 */
//		rc = hvr_habsetcgp(cmdparam.cgpid, cmdparam.rw_timeout,
//		    cmdparam.disable_timeout, cmdparam.use_io_cancel);
//		break;
	default:
		/* 上記以外の値の場合は、コマンドが文法エラーなど
		 * hvr_hsdctl_paesecommand()がエラーとなっている
		 * ので、rcをそのまま本関数の返却値とする
		 */
		break;
	}

	/* 呼出した関数が成功の返り値(0)を返した場合は、引数offの
	 * 値を更新する
	 */
	if (rc == 0) {
		*off += len;
		retcode = len;
	} else {
		retcode = rc;
	}

error2:
	kfree(kbuf);
error1:
	return ((ssize_t)retcode);
}
