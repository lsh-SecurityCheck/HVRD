/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1010118 add file */

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <syslog.h>

#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"
#include "hvr_ioctl.h"


#define FILEID	HVR_FILEID_REPLI_UNCONFIG

void usage_unconfig(void);
int unconfig_main(char *r_name);

/*# ********************************************************************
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

***********************************************************************/
void usage_unconfig(void)
{

	/* hvrrepliコマンドunconfigオペレーションの使用方法を
	 * 標準エラー出力(メッセージカタログ使用)に出力する
	 * Usage: hvrrepli -o unconfig
	 */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrrepli -o unconfig -r hvrR\n"
		);
//	hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//		HVR_MSGID_REPLI_MID2810,
//		HVR_MSGSTR_REPLI_MID2810,
//		HSDRVL_CMD_MSG_PUT_STDERR,
//		HSDRVL_CMD_MSG_SYSLOG_PUT_NO,
//		LOG_INFO);
	return;
}


/*# ********************************************************************
unconfig オペレーション処理入り口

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
 unconfigに関連する引数のチェックが主な処理

**********************************************************************/
int repli_unconfig(
	int argc,			/* i : 引数の数 */
	char *argv[])			/* i : 引数の文字列のセット */
{
	extern	int	optind; 	/* getopt用                           */
	extern	int	opterr; 	/* getopt用                           */
	extern	char	*optarg;	/* getopt用                           */
	char		*r_name;	/* 擬似デバイス名                     */
	int		old_opterr;	/* getopt用                           */
	int		c;		/* 引数解析用                         */
	int		err_flag;	/* 引数解析用                         */
	int		flag; 	/* フラグの判定用       *//*P1020316*/
	int		rc;


	r_name	 = NULL;
	err_flag = 0;
	flag   = 0;		/*P1020316*/
	rc = 0;
	old_opterr = opterr;	/* 退避する */
	opterr = 0; 		/* getopt()のエラーメッセージ出力を抑止する。 */

	/* コマンドのオプション解析 */
	while ((c = getopt(argc, argv, "o:r:")) != -1) {
	/* オプション指定がなくなるまでgetopt()で解析する */
		switch (c) {
		case 'r':
			/* レプリケーション用擬似デバイス名の取得 */
			if ((flag & R_MASK) == R_MASK) {	/*P1020316*/
				err_flag = 1;
			}
			r_name = optarg;
			flag |= R_MASK;					/*P1020316*/
			break;
		case 'o':
			break;
		default:
			err_flag = 1;
			break;
		}
	}

	opterr = old_opterr; /* 回復 */

	/* 不正なオプションを指定した場合、エラーにする。 */
	if ((err_flag != 0) || (optind < argc)) {
		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_ESYNTAX,
			HVR_MSGSTR_REPLI_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_YES,
			LOG_ERR);
		usage_unconfig();
		return (-1);
	}

	/* -r引数が省略されたかを判定（省略はエラーにする）
	 * シンタックスエラーなら終了
	 */
	if ((flag & R_MASK) == 0) {		/*P1020316*/
		/*! 引数不正 */
		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_ESYNTAX,
			HVR_MSGSTR_REPLI_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_YES,
			LOG_ERR);
		usage_unconfig();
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
//			HVR_CMD_MSG_PUT_STDERR,
//			HVR_CMD_MSG_SYSLOG_PUT_YES,
//			LOG_ERR);
		return (-1);
	}

	rc = unconfig_main(r_name);
	return (rc);
}

/*# ******************************************************************
unconfig オペレーションメイン関数

返り値
 0  : 		正常終了
 -1 : 		異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
 repli_unconfig()より呼び出される

**********************************************************************/
int unconfig_main(
	char *r_name)		/* i : 擬似デバイス名のポインタ */
{
	int	rc;		/* 返り値                            */
	int	devfd;		/* FileDescripter                    */
	int	sv_errno;	/* errno退避用                       */
	int	do_retry;	/* リトライ要否のフラグ              */
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
				/* エラーメッセージ可変文字編集バッファ */
	struct	hvr_repli_config_arg	unconfig_arg;
				/* ioctl I/F用構造体                 */


	rc = 0;
	do_retry = 0;

	/*! ******************************************************/
	/* ioctlコマンド発行準備                                 */
	/*! ******************************************************/
	/* /dev/hvrctlファイルをopenする */
	devfd = open(HVR_DRVCTL_IFDEV_PATH, O_RDONLY);
	if (devfd == -1) {
		sv_errno = errno;
		switch (sv_errno) {
		case ENOMEM:
			/* メモリ不足 */
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Cannot allocate memory. errcode=%d,%d,%d\n",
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
			/*! その他のエラー */
			snprintf(err_string, sizeof(err_string),
				"%d,%d,%d",
				sv_errno, __LINE__, FILEID);
			
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n",
				err_string);
//			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
//				HVR_MSGID_REPLI_MID2990,
//				HVR_MSGSTR_REPLI_MID2990,
//				HVR_CMD_MSG_PUT_STDERR,
//				HVR_CMD_MSG_SYSLOG_PUT_YES,
//				LOG_ERR,
//				err_string);
			break;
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

//	/* シグナルをハンドル */
//	hvr_cmd_set_user_signal_to_ignore();

	/* ioctl(HVR_CTL_IOCTL_CMD_REPLI_UNCONFIG)を発行する */
	do {
		memset(&unconfig_arg, 0, sizeof(struct hvr_repli_config_arg));
		unconfig_arg.type = TYPE_UNCONFIG;
		strncpy(unconfig_arg.repli_name, r_name, 
			sizeof(unconfig_arg.repli_name));
		rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_REPLI_CONFIG, &unconfig_arg);
		
		/* ボリュームがopen中でなければリトライしない */
		if ((rc != 0) || (unconfig_arg.rc != RC_BUSY)) {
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
				 "%d,%d", sv_errno, (FILEID + __LINE__));
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Internal error occurred. errcode=%s\n",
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
				 "%d,%d,%d", sv_errno, __LINE__, FILEID);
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
			break;
		}
		close(devfd);
		return (-1);
	}
	if (unconfig_arg.rc != RC_SUCCESS) {
		/* delete失敗 */
/*P1010632 begin */
		if (unconfig_arg.rc == RC_ENOENT_RPL) {
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Specified replication pseudo device does not exist.\n");
/*P1021200 begin*/
		} else if (unconfig_arg.rc == RC_REPLI_BELONG_CGP) {	/*P1021566*/
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: The specified replication pseudo device is assigned to a control group.\n");
/*P1021200 end*/
/*P1020970 begin*/
		} else if (unconfig_arg.rc == RC_TIMEDOUT) {
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Operation timed out.\n");
		} else if (unconfig_arg.rc == RC_CLST_STATUS) {
			fprintf(stderr, "KALVxxxx-E hvrrepli: Cluster status is not ready.\n");
		} else if (unconfig_arg.rc == RC_TIMEDOUT) {
			fprintf(stderr,	"KALVxxxx-E hvrrepli: Operation timed out.\n");
		} else if (unconfig_arg.rc == RC_UNCONF_NOT_OFFLINE) {		/*P1021518*/
			/* 指定したhvrRがオフライン状態ではないため失敗 */	/*P1021518*/
			fprintf(stderr,	"KALVxxxx-E hvrrepli: Can't unconfig the specified replication pseudo device because it is not offline.\n");	/*P1021518*/
		} else if (unconfig_arg.rc == RC_BUSY) {
			fprintf(stderr,	"KALVxxxx-E hvrrepli: Specified device is busy.\n");
		} else {
			/*
			RC_INVALID_TYPE
			RC_DSM_ERR
			RC_ERROR
			RC_EINTR			
			*/
/*P1020970 end*/
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				unconfig_arg.rc, __LINE__, FILEID);
		
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n",
				err_string);
		}
/*P1010632 end */
//		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID2908,
//			HVR_MSGSTR_REPLI_MID2908,
//			HVR_CMD_MSG_PUT_STDERR,
//			HVR_CMD_MSG_SYSLOG_PUT_YES,
//			LOG_ERR,
//			err_string);
		close(devfd);
		return (-1);
	}

	close(devfd);
	return (0);
}
