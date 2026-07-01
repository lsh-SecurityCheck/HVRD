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


#define FILEID	HVR_FILEID_REPLI_DELETE

void usage_delete(void);
int delete_main(char *r_name);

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
void usage_delete(void)
{

	/* hvrrepliコマンドdeleteオペレーションの使用方法を
	 * 標準エラー出力(メッセージカタログ使用)に出力する
	 * Usage: hvrrepli -o delete
	 */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrrepli -o {delete | del} -r hvrR\n"
		);
//	hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//		HVR_MSGID_REPLI_MID2810,
//		HVR_MSGSTR_REPLI_MID2810,
//		HSDRVL_CMD_MSG_PUT_STDERR,	/* stderrへ出力 */
//		HSDRVL_CMD_MSG_SYSLOG_PUT_NO,
//		LOG_INFO);
//						/* syslogへ出力しない */
	return;
}


/*# ********************************************************************
delete オペレーション処理入り口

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
 deleteに関連する引数のチェックが主な処理

**********************************************************************/
int repli_delete(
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
	int		flag; 	/* 引数解析用(擬似デバイス名用)       *//*P1020316*/
	int		rc;


	r_name	   = NULL;
	err_flag   = 0;
	flag	   = 0;			/*P1020316*/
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
			flag |= R_MASK;						/*P1020316*/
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
		usage_delete();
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
		usage_delete();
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

	rc = delete_main(r_name);
	return (rc);
}

/*# ******************************************************************
delete オペレーションメイン関数

返り値
  0 : 		正常終了
 -1 : 		異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
 repli_delete()より呼び出される

**********************************************************************/
int delete_main(
	char *r_name)		/* i : 擬似デバイス名のポインタ */
{
	int	rc;		/* 返り値                               */
	int	devfd;		/* FileDescripter                       */
	int	sv_errno;	/* errno退避用                          */
	int	do_retry;	/* リトライ要否のフラグ                 */
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
				/* エラーメッセージ可変文字編集バッファ */
	struct	hvr_repli_create_arg	delete_arg;
				/* ioctl I/F用構造体                    */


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

	/* ioctl(HVR_REPLI_CREATE)を発行する */
	do {
		memset(&delete_arg, 0, sizeof(struct hvr_repli_create_arg));
		
		/*! delete時はホスト名は指定しない */
		delete_arg.type = TYPE_DELETE;
		strncpy(delete_arg.repli_name, r_name, 
			sizeof(delete_arg.repli_name));
		delete_arg.next_valid = 0;
		rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_REPLI_CREATE, &delete_arg);
		
		/* ボリュームがopen中でなければリトライしない */
		if ((rc != 0) || (delete_arg.rc != RC_BUSY)) {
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
	if (delete_arg.rc != RC_SUCCESS) {
		/* delete失敗 */
/*P1010628 begin */
		if (delete_arg.rc == RC_ENOENT_RPL) {
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Specified replication pseudo device does not exist.\n");
		} else if (delete_arg.rc == RC_BLOCKADE_RPL) {		/*P1020713*/
			/* 指定した擬似デバイスは閉塞しています*/	/*P1020713*/
			fprintf(stderr,					/*P1020713*/
				"KALVxxxx-E hvrrepli: Specified replication pseudo device is blockaded.\n");	/*P1020713*/
/*P1020970 begin*/
		} else if (delete_arg.rc == RC_ENOENT_HOST) {
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Specified hostname in host:volX is invalid.\n");
		} else if (delete_arg.rc == RC_CLST_STATUS) {
			fprintf(stderr, "KALVxxxx-E hvrrepli: Cluster status is not ready.\n");
		} else if (delete_arg.rc == RC_CONN_NOT_READY) {
			fprintf(stderr, "KALVxxxx-E hvrrepli: Network connection is not ready.\n"); /*P1021165*/
		} else if (delete_arg.rc == RC_ENOENT_VOL) {
			fprintf(stderr,	"KALVxxxx-E hvrrepli: Specified host:volX is invalid.\n");
		} else if (delete_arg.rc == RC_ENOMEM) {
			fprintf(stderr,	"KALVxxxx-E hvrrepli: Cannot allocate memory.\n");
		} else if (delete_arg.rc == RC_CR_ONLINE) {
			fprintf(stderr,	"KALVxxxx-E hvrrepli: Specified device is online.\n");
		} else if (delete_arg.rc == RC_BUSY) {
			fprintf(stderr,	"KALVxxxx-E hvrrepli: Specified device has been opened.\n");
		} else if (delete_arg.rc == RC_CR_EUPDATE) {
			fprintf(stderr,	"KALVxxxx-E hvrrepli: Could not update replication management area.\n");
		} else if (delete_arg.rc == RC_CR_REPLI_VOL) {
			fprintf(stderr,	"KALVxxxx-E hvrrepli: More than one alias belong to specified replication pseudo device.\n");
		} else {						/*P1020713*/
			/*RC_INVALID_TYPE*/
			/*RC_ERROR*/
			/*RC_DSM_ERR*/
/*P1020970 end*/
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				delete_arg.rc, __LINE__, FILEID);

			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n",
				err_string);
		}
/*P1010628 end */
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
