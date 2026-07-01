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

#include "hvr_macros.h"
#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"
#include "hvr_ioctl.h"

#define FILEID	HVR_FILEID_REPLI_REMOVE


void usage_remove(void);
int remove_main(char *host_name, char *alias_name, char *r_name);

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
void usage_remove(void)
{

	/* hvrrepliコマンドremoveオペレーションの使用方法を
	 * 標準エラー出力(メッセージカタログ使用)に出力する
	 * Usage: hvrrepli -o remove
	 */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrrepli -o {remove | rm} -l host:volX -r hvrR\n"
		);
//	hvr_cmd_emsg(CMD_NAME_HSDREPLI,
//		HVR_MSGID_REPLI_MID2814,
//		HVR_MSGSTR_REPLI_MID2814,
//		HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
//		HVR_CMD_MSG_SYSLOG_PUT_NO, 
//		LOG_INFO);
					/* syslogへ出力しない */
	
	return;
}


/*# *******************************************************************
remove オペレーション処理入り口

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
 removeに関連する引数のチェックが主な処理

**********************************************************************/
int repli_remove(
	int argc,		/* i : 引数の数 */
	char *argv[])		/* i : 引数の文字列のセット */
{
	extern	int	optind; 	/* getopt用		     */
	extern	int	opterr; 	/* getopt用		     */
	extern	char	*optarg;	/* getopt用		     */
	int	old_opterr;		/* getopt用		     */
	int	c;			/* 引数解析用		     */
	int	err_flag;		/* 引数解析用		     */
	int	flag; 		/* フラグの判定用   *//*P1020316*/
	char	*l_name;		/* host:volXの値格納	     */
	char	*r_name;		/* hvrR名		     */
	int	rc;			/* 返り値 */
	char	host_name[HVR_MAX_HOSTNAME + 1];
					/* ホスト名称                */
	char	alias_name[HVR_MAX_ALIASNAME + 1];
					/* ボリュームのエイリアス    */


	l_name = NULL;
	r_name = NULL;
	flag  = 0;		/*P1020316*/
	err_flag = 0;
	memset(host_name, 0, sizeof(host_name));
	memset(alias_name,  0, sizeof(alias_name));

	old_opterr = opterr;	/* 退避する */
	opterr = 0; 		/* getopt()のエラーメッセージ出力を抑止する。 */

	while ((c = getopt(argc, argv, "o:l:r:")) != -1) {
		switch (c) {
		/* host:volXの取得 */
		case 'l':
			if ((flag & L_MASK) == L_MASK) {	/*P1020316*/
				err_flag = 1;
			}
			l_name = optarg;
			flag |= L_MASK;						/*P1020316*/
			break;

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
	if ((err_flag != 0) ||
	    (optind < argc)) {
		/* 引数不正 */
		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_ESYNTAX,
			HVR_MSGSTR_REPLI_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_YES,
			LOG_ERR);
		/* usageを表示(usage_remove()関数呼び出し) */
		usage_remove();
		return (-1);
	}

	/* -l、-r指定有無のチェック */
	if (((flag & L_MASK) == 0) ||		/*P1020316*/
	    ((flag & R_MASK) == 0)) {		/*P1020316*/
		/* 必須オペランドなし */
		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_ESYNTAX,
			HVR_MSGSTR_REPLI_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_YES,
			LOG_ERR);
		/* usageを表示(usage_remove()関数呼び出し) */
		usage_remove();
		return (-1);
	}

	/*
	 * ':'で区切られている
	 *   ホスト名とエイリアスに分離
	 */
	rc = hvr_repli_cmd_separate_host_alias(
		l_name, host_name, alias_name);

	if (rc != 0) {
		if (rc == 2) {
			usage_remove();
		}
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

	/* ホスト名の形式が誤っている場合、メッセージを出力する */	/*P1010592*/
	rc = hvr_check_host_format(host_name);				/*P1010592*/
	if (rc != 0) {							/*P1010592*/
		fprintf(stderr,						/*P1010592*/
			"KALVxxxx-E hvrrepli: Specified hostname in host:volX is invalid.\n"	/*P1010592*/
			);						/*P1010592*/
		return (-1);						/*P1010592*/
	}								/*P1010592*/

	/* エイリアスの形式が誤っている場合、メッセージを出力する */	/*P1010593*/
	rc = hvr_check_alias_format(alias_name);			/*P1010593*/
	if (rc != 0) {							/*P1010593*/
		fprintf(stderr,						/*P1010593*/
			"KALVxxxx-E hvrrepli: Specified aliasname in host:volX is invalid.\n"	/*P1010593*/
			);						/*P1010593*/
		return (-1);						/*P1010593*/
	}								/*P1010593*/

	/* remove処理のメイン関数を呼ぶ */
	rc = remove_main(host_name, alias_name, r_name);

	return (rc);
}

/*# *******************************************************************
remove オペレーションメイン関数

返り値
  0 : 		正常終了
 -1 : 		異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 repli_remove()より呼び出される。

**********************************************************************/
int remove_main(
	char *host_name,	/* i : ホスト名称 		     */
	char *alias_name,	/* i : ボリュームのエイリアス	     */
	char *r_name)		/* i : hvrR名			     */
{
	int	rc;		/*! 返り値                           */
	int	devfd;		/*! デバイスファイル排他操作用fd     */
	int	do_retry;	/*! リトライ要否のフラグ             */
	int	sv_errno;	/*! errno退避領域                    */
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字編集バッファ */

	/*! デバイスのアクセス制御情報構造体 */
	/*! remove要求用構造体 */
	struct hvr_repli_add_arg	remove_arg;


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

	/* 擬似デバイスへのボリュームの除去処理を行う */
	do {
		memset(&remove_arg, 0, sizeof(struct hvr_repli_add_arg));
		remove_arg.type = TYPE_VOL_REMOVE;
		strncpy(remove_arg.host_name, 
			host_name, sizeof(remove_arg.host_name));
		strncpy(remove_arg.alias_name, 
			alias_name, sizeof(remove_arg.alias_name));
		strncpy(remove_arg.repli_name, 
			r_name, sizeof(remove_arg.repli_name));

		rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_REPLI_ADD, &remove_arg);

		/* hvrRがopen中でなければ、リトライしない */
		if ((rc != 0) || (remove_arg.rc != RC_BUSY)) {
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

	if (remove_arg.rc != RC_SUCCESS) {
		/* remove失敗 */
/*P1010603 begin*/
		switch (remove_arg.rc) {
		case RC_ENOENT_HOST:
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Specified hostname in host:volX is invalid.\n");
			break;
		case RC_ENOENT_VOL:					/*P1010604*/
			fprintf(stderr,					/*P1010604*/
				"KALVxxxx-E hvrrepli: Specified host:volX is invalid.\n"); /*P1010604*/
			break;						/*P1010604*/
		case RC_ENOENT_RPL:					/*P1010606*/
			/*@ 存在しないデバイス名が指定された		  P1010606*/
			fprintf(stderr,					/*P1010606*/
				"KALVxxxx-E hvrrepli: Specified replication pseudo device does not exist.\n"); /*P1010606*/
			break;						/*P1010606*/
		case RC_BLOCKADE_RPL:					/*P1020711*/
			/* 指定した擬似デバイスは閉塞しています		  P1020711*/
			fprintf(stderr,					/*P1020711*/
				"KALVxxxx-E hvrrepli: Specified replication pseudo device is blockaded.\n"); /*P1020711*/
			break;						/*P1020711*/
/*P1020970 begin*/
		case RC_CLST_STATUS:
			/* クラスタがReady状態ではない*/
			fprintf(stderr, "KALVxxxx-E hvrrepli: Cluster status is not ready.\n");
			break;
		case RC_CONN_NOT_READY:
			/* 接続がReady状態ではない */
			fprintf(stderr, "KALVxxxx-E hvrrepli: Network connection is not ready.\n"); /*P1021165*/
			break;
		case RC_ENOMEM:
			/* メモリ確保に失敗 */
			fprintf(stderr, "KALVxxxx-E hvrrepli: Cannot allocate memory.\n");
			break;
		case RC_HOST_DISCONNECT:
			/* 処理中に相手ホストが切り離された */
			fprintf(stderr, "KALVxxxx-E hvrrepli: The remote host was disconnected during processing.\n");
			break;
		case RC_AR_OFFLINE:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Specified device is offline.\n");
			break;
		case RC_AR_EUPDATE:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Could not update replication management area.\n");
			break;
		case RC_AR_REPLI:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Specified host:volX already belongs to another replication pseudo device.\n");
			break;
		case RC_AR_NOTSEC:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Specified host:volX belongs to online-primary host.\n");
			break;
		case RC_AR_BUSY:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Specified replication pseudo device is busy.\n");
			break;
		case RC_AR_VOLNUM:
			fprintf(stderr, "KALVxxxx-E hvrrepli: No aliases left to remove.\n");
			break;
		case RC_BUSY:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Specified replication pseudo device is open.\n");
			break;
		case RC_AR_STALE:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Specified host:volX is stale.\n");
			break;
/*P1021475 begin*/
		/* 指定したhvrRのVOLが読み込めなかった */
		case RC_AR_READ_VOLNUM:
			fprintf(stderr, "KALVxxxx-E hvrrepli: The volume that belongs to specified pseudo device has configured in error condition.\n");	/*P1021506*/
			break;
/*P1021475 end*/
		default:
			/*RC_INVALID_TYPE*/
			/*RC_DSM_ERR*/
			/*RC_ERROR*/
			/*RC_AR_REPLI*/
			/*RC_AR_RMDEV_EUPDATE*/
/*P1020970 end*/
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  remove_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n" ,
				err_string);
/*P1010603 end */
//		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID2908,
//			HVR_MSGSTR_REPLI_MID2908,
//			HVR_CMD_MSG_PUT_STDERR,
//			HVR_CMD_MSG_SYSLOG_PUT_YES,
//			LOG_ERR,
//			err_string);

			break;						/*P1010603*/
		}							/*P1010603*/
		/* デバイスファイル操作用fdのclose */
		close(devfd);
		return (-1);
	}

	/* デバイスファイル操作用fdのclose */
	close(devfd);
	return (rc);
}
