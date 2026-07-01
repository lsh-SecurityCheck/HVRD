/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1010118 add file */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <syslog.h>

#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"
#include "hvr_ioctl.h"

#define FILEID	HVR_FILEID_REPLI_OFFLINE

int  offline_main(char *r_name);
void usage_offline(void);

/*# ****************************************************************************
Usageを標準エラー出力に出力する

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
void usage_offline(void)
{

	/* hvrrepliコマンドofflineオペレーションの使用方法を
	 * 標準エラー出力(メッセージカタログ使用)に出力する
	 * Usage: hvrrepli -o offline
	 */
	fprintf(stderr, 
	"KALVxxxx-I Usage: hvrrepli -o {offline | off} -r hvrR\n"
		);
//	hvr_cmd_emsg(CMD_NAME_HSDREPLI,
//		HVR_MSGID_REPLI_MID2818,
//		HVR_MSGSTR_REPLI_MID2818,
//		HVR_CMD_MSG_PUT_STDERR,
//		HVR_CMD_MSG_SYSLOG_PUT_NO,
//		LOG_INFO);

	return;
}


/*# ****************************************************************************
offline オペレーション処理入り口

返り値
 0  :		正常終了
 -1 :		異常終了
 
ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
 hvrrepliコマンドのmain()より呼び出される
 offlineに関連する引数のチェックし、offline_mainを呼ぶ。
*******************************************************************************/
int repli_offline(
	int argc,			/* i  : 引数の個数	     */
	char *argv[])			/* i  : 引数の配列	     */
{
	extern	int	optind; 	/*! getopt用		     */
	extern	int	opterr;		/*! getopt用 		     */
	extern	char	*optarg;	/*! getopt用		     */
	int	c;			/*! 引数解析用		     */
	int	err_flag;		/*! 引数解析用		     */
	int	flag;			/*! フラグの判定用		     *//*P1020316*/
	int	rc;			/*! 返り値		     */
	int	old_opterr;		/*! 元のopterr変数	     */
	char	*r_name;		/*! hvrR名		     */


	rc = 0;
	err_flag = 0;
	flag  = 0;		/*P1020316*/
	r_name = "";

	/* opterrを保存 */
	old_opterr = opterr;

	/* opterrに0を設定し、getopt()のメッセージを抑止する */
	opterr = 0;

	while ((c = getopt(argc,argv,"o:r:")) != -1) {
		switch (c) {
		/* hvrR名の取得 */
		case 'r':
			if ((flag & R_MASK) == R_MASK) {	/*P1020316*/
				err_flag = 1;
			}
			r_name = optarg;
			flag |= R_MASK;						/*P1020316*/
			break;

		/* -oは、上位のmain関数の延長でチェックしているため
		   ここでは何もしない */
		case 'o':
			break;

		default:
			err_flag = 1;
			break;
		}
	}

	/* opterrを元に戻す */
	opterr = old_opterr;

	/* 指定引数のチェック */
	if ((err_flag != 0) || (optind < argc)) {
		/* 引数不正 */
		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_ESYNTAX,
			HVR_MSGSTR_REPLI_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_YES,
			LOG_ERR);
		/* usageを表示(usage_offline()関数呼び出し) */
		usage_offline();
		return (-1);
	}

	/* -r指定有無のチェック */
	if ((flag & R_MASK) == 0) {		/*P1020316*/
		/* 必須オペランドなし */
		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_ESYNTAX,
			HVR_MSGSTR_REPLI_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_YES,
			LOG_ERR);
		/* usageを表示(usage_offline()関数呼び出し) */
		usage_offline();
		return (-1);
	}

	/* レプリケーション用擬似デバイス名の形式チェック */
	rc = hvr_check_repli_name(r_name);

	if (rc != 0) {
		/*! レプリケーション用擬似デバイス名の形式不正 */
		fprintf(stderr, 
			"KALVxxxx-E hvrrepli: Invalid device name format is specified for hvrR.\n"
			);
//		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_RREPLI_MID2984,
//			HVR_MSGSTR_RREPLI_MID2984,
//			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
//			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
//						/* syslogへLOG_ERRで出力 */
		return (-1);
	}

	/* offline処理実行 */
	rc = offline_main(r_name);

	return (rc);
}

/*# ****************************************************************************
offline オペレーションメイン関数

返り値
 0  :		正常終了
 -1 :		異常終了
 
ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
「hvrrepli -o offfline」処理のメインルーチン
 repli_offline()より呼び出される
*******************************************************************************/
int offline_main(
	char	*r_name)		/*! hvrR名                           */
{
	int	rc;			/*! 返り値                           */
	int	devfd;			/*! デバイスファイル排他操作用fd     */
	int	sv_errno;		/*! errno退避用                      */
	int	do_retry;		/*! リトライ要否のフラグ             */
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
					/*! エラーメッセージ可変文字バッファ */
	struct hvr_repli_online_arg	offline_arg;
					/*! デバイスのアクセス制御情報構造体 */
					/*! offline要求用構造体              */


	rc = 0;
	do_retry = 0;

	/* デバイスファイル操作用のopen */
	devfd = open(HVR_DRVCTL_IFDEV_PATH, O_RDONLY);
	if (devfd == -1) {
		sv_errno = errno;
		switch (sv_errno) {
		case ENOMEM:
			/* メモリ不足 */
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Cannot allocate memory. errcode=%d,%d,%d\n" ,
				sv_errno, 0, (FILEID + __LINE__));
//			hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//				HVR_MSGID_REPLI_MID2962,
//				HVR_MSGSTR_REPLI_MID2962,
//				HVR_CMD_MSG_PUT_STDERR,
//				HVR_CMD_MSG_SYSLOG_PUT_YES,
//				LOG_ERR,
//				sv_errno, 0, (FILEID + __LINE__));
			break;
/*P1021358 begin*/
		case ENOENT:
			/*! /dev/hvrctlが存在しない */
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Hitachi Volume Replication Driver was not loaded.\n");
			break;
/*P1021358 end*/
		default:
			/* open失敗 */
			snprintf(err_string, sizeof(err_string),
				"%d,%d,%d",
				sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n",
				err_string);
//			hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//				HVR_MSGID_REPLI_MID2990,
//				HVR_MSGSTR_REPLI_MID2990,
//				HVR_CMD_MSG_PUT_STDERR,
//				HVR_CMD_MSG_SYSLOG_PUT_YES,
//				LOG_ERR,
//				err_string);
		}
		return (-1);
	}

	/*! ******************************************************/
	/* コマンド同時実行抑止                                  */
	/*! ******************************************************/
	/* コマンドの同時実行抑止は、クラスタ内の他のホストで
	 * 実行中のコマンドも含めて判定をする必要がある。
	 * この判定はカーネルドライバ側で実施をするため、
	 * ユーザ空間側(ここ)ではコマンドの同時実行抑止はしない。
	 */

//	/* ユーザからのシグナルを無視 */
//	hvr_cmd_set_user_signal_to_ignore();

	/* OFFLINE実行 */
	do {
		memset(&offline_arg, 0, 
			sizeof(struct hvr_repli_online_arg));
		strncpy(offline_arg.repli_name, 
			r_name, sizeof(offline_arg.repli_name));
		offline_arg.type = TYPE_OFFLINE;
		
		rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_REPLI_ONLINE,
			&offline_arg);

		/* open中でなければリトライしない */
		if ((rc != 0) || (offline_arg.rc != RC_BUSY)) {
			break;
		}
		
		/* リトライするか否か判定しウェイトする。 */
		do_retry = hvr_open_check_retry_controller(
		    &hvr_open_check_retry_count);
	} while (do_retry == 1);
	
	if (rc != 0) {
		sv_errno = errno;
		/* ioctl失敗で終了 */
		switch (sv_errno) {
		case EINVAL:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d", sv_errno,
				 (FILEID + __LINE__));
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Internal error occurred. errcode=%s\n" ,
				err_string);
//			hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//				HVR_MSGID_REPLI_MID2908,
//				HVR_MSGSTR_REPLI_MID2908,
//				HVR_CMD_MSG_PUT_STDERR,
//				HVR_CMD_MSG_SYSLOG_PUT_YES,
//				LOG_ERR,
//				err_string);
			break;
		default:
			/*! その他エラー */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n" ,
				err_string);
//			hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//				HVR_MSGID_REPLI_MID2990,
//				HVR_MSGSTR_REPLI_MID2990,
//				HVR_CMD_MSG_PUT_STDERR,
//				HVR_CMD_MSG_SYSLOG_PUT_YES,
//				LOG_ERR,
//				err_string);
			break;
		}
		
		/* デバイスファイル操作用fdのclose */
		close(devfd);
		return (-1);
	}

	if (offline_arg.rc != RC_SUCCESS) {
		/* offline失敗 */
/*P1010630 begin */
		if (offline_arg.rc == RC_ENOENT_RPL) {
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Specified replication pseudo device does not exist.\n");
/*P1020785 begin */
		} else if (offline_arg.rc == RC_OFFLINE_HOST_DISCONNECT) {
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  offline_arg.rc, __LINE__, FILEID);
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Host disconnected. Status is offline.\n" ,	/*P1020942*/
				err_string);
/*P1020785 end *//*P1020942*/
/*P1020970 begin*/
		} else if (offline_arg.rc == RC_ENOENT_HOST) {
			/* 指定されたホストが見つからなかった */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  offline_arg.rc, __LINE__, FILEID);
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Specified host is invalid. errcode=%s\n" ,
				err_string);
		} else if (offline_arg.rc == RC_CLST_STATUS) {
			/* クラスタがReady状態ではない */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  offline_arg.rc, __LINE__, FILEID);
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Cluster status is not ready. errcode=%s\n" ,
				err_string);
		} else if (offline_arg.rc == RC_BUSY) {
			/* デバイスがopen中 */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  offline_arg.rc, __LINE__, FILEID);
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Specified device has been opened. errcode=%s\n" ,	/*P1020897*/
				err_string);
		} else if (offline_arg.rc == RC_ENOMEM) {
			/* デバイスがopen中 */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  offline_arg.rc, __LINE__, FILEID);
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Cannot allocate memory. errcode=%s\n" ,
				err_string);
/*P1020970 end*/
		} else {
			/* RC_INVALID_TYPE */
			/* RC_DSM_ERR */
			/* RC_ERROR */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  offline_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n" ,
				err_string);
		}
/*P1010630 end */
//		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID2908,
//			HVR_MSGSTR_REPLI_MID2908,
//			HVR_CMD_MSG_PUT_STDERR,
//			HVR_CMD_MSG_SYSLOG_PUT_YES,
//			LOG_ERR,
//			err_string);

		/* デバイスファイル操作用fdのclose */
		close(devfd);
		return (-1);
	}

	/* デバイスファイル操作用fdのclose */
	close(devfd);
	return (rc);
}
