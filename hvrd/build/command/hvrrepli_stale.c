/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1020690 add file */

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

#define FILEID	HVR_FILEID_REPLI_STALE

void usage_stale(void);
int stale_main(char *r_name, int flag);	/*P1020316*/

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
void usage_stale(void)
{

	/* hvrrepliコマンドstaleオペレーションの使用方法を
	 * 標準エラー出力(メッセージカタログ使用)に出力する
	 * Usage: hvrrepli -o stale
	 */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrrepli -o stale -r hvrR [-y]\n"
		);
//	hvr_cmd_emsg(CMD_NAME_HSDREPLI,
//		HVR_MSGID_REPLI_MID2814,
//		HVR_MSGSTR_REPLI_MID2814,
//		HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
//		HVR_CMD_MSG_SYSLOG_PUT_NO,
//		LOG_INFO);		/* syslogへ出力しない */
	
	return;
}


/*# *******************************************************************
staleオペレーション処理入り口

戻り値
 0  :	正常終了
 -1 :	異常終了
 
ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
 hvrrepliコマンドのmain()より呼び出される
 staleに関連する引数のチェックが主な処理

**********************************************************************/
int repli_stale(
	int argc,		/* i : 引数の数 */
	char *argv[])		/* i : 引数の文字列のセット */
{
	extern	int	optind; 	/* getopt用                  */
	extern	int	opterr; 	/* getopt用                  */
	extern	char	*optarg;	/* getopt用                  */
	int	old_opterr;		/* getopt用                  */
	int	c;			/* 引数解析用                */
	int	err_flag;		/* 引数解析用                */
	int	flag; 		/* フラグの判定用        *//*P1020316*/
	char	*r_name;		/* hvrR名                    */
	int	rc;			/* 返り値                    */


	rc = 0;
	flag = 0;		/*P1020316*/
	err_flag = 0;

	old_opterr = opterr;	/* 退避する */
	opterr = 0; 		/* getopt()のエラーメッセージ出力を抑止する。 */

	while ((c = getopt(argc, argv, "o:r:y")) != -1) {
		switch (c) {
		/* hvrR名の取得 */
		case 'r':
			if ((flag & R_MASK) == R_MASK) {	/*P1020316*/
				err_flag = 1;
			}
			r_name = optarg;
			flag |= R_MASK;						/*P1020316*/
			break;

		/* 実行確認プロンプト表示オプション */
		case 'y':
			if ((flag & Y_MASK) == Y_MASK) {	/*P1020316*/
				err_flag = 1;
			}
			flag |= Y_MASK;						/*P1020316*/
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
		/* usageを表示(usage_stale()関数呼び出し) */
		usage_stale();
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
		/* usageを表示(usage_stale()関数呼び出し) */
		usage_stale();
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

	/* stale処理のメイン関数を呼ぶ */
	rc = stale_main(r_name, flag);	/*P1020316*/

	return (rc);
}

/*# *******************************************************************
stale オペレーションメイン関数

戻り値
 0  : 正常終了
 -1 : 異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 repli_stale()より呼び出される。

**********************************************************************/
int stale_main(
	char *r_name,		/* i : hvrR名			     */
	int flag)		/* i : 指定された引数のフラグ            *//*P1020316*/
{
	int	rc;		/* 返り値                            */
	char	reply[HVR_REPLI_INPUTBUFSZ]; /* y/n確認用            */
	int	devfd;		/* デバイスファイル排他操作用fd      */
	int	slen;		/* 文字列長                          */
	int	sv_errno;	/* errno退避領域                     */
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
				/* エラーメッセージ可変文字編集バッファ */

	struct hvr_repli_stale_arg	stale_arg;
				/* stale要求用構造体 */

	rc = 0;

	/*! *******************************************************/
	/* -y無しのとき同期化解除の実行可否のプロンプトを表示する */
	/*! *******************************************************/
	if ((flag & Y_MASK) == 0) {		/*P1020316*/
		/* 指定無しの場合、確認メッセージを出力する */
		fprintf(stdout, 
		"KALVxxxx-Q hvrrepli: The status of specified replication pseudo device will be changed to 'stale'. Are you sure?[y/n] "
			);
//		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID4800,
//			HVR_MSGSTR_REPLI_MID4800,
//			HVR_CMD_MSG_PUT_STDOUT,
//			HVR_CMD_MSG_SYSLOG_PUT_NO,
//			LOG_INFO);

		fflush(stdout);
		fgets(reply, HVR_REPLI_INPUTBUFSZ, stdin);
		slen = strlen(reply);
		/* y以外が投入された場合や、複数文字が投入された場合、
		 * 実行せずと判断し、終了する
		 */
		if ((slen != 2) || (reply[0] != 'y')) {
			/*! 処理中断 */
			return (0);
		}
	}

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
	/* 同期している状態を削除する処理                        */
	/*! ******************************************************/
	memset(&stale_arg, 0, sizeof(struct hvr_repli_stale_arg));
	stale_arg.type = TYPE_STALE;
	strncpy(stale_arg.repli_name, r_name, 
		sizeof(stale_arg.repli_name));
	
	/* ioctl(HVR_CTL_IOCTL_CMD_REPLI_STALE)を発行する */
	rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_REPLI_STALE, &stale_arg);
	
	/* ioctlの成否を確認する */
	if (rc != 0) {
		sv_errno = errno;
		/*! ioctlがエラー終了した場合 */
		switch (sv_errno) {
		case EINVAL:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d", sv_errno, (FILEID + __LINE__));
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
				 "%d,%d,%d", sv_errno, __LINE__, FILEID);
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

	if (stale_arg.rc != RC_SUCCESS) {
	/* stale失敗 */
		switch (stale_arg.rc) {
		/* 存在しないデバイス名が指定された*/
		case RC_ENOENT_RPL:
			fprintf(stderr,	
				"KALVxxxx-E hvrrepli: Specified replication pseudo device does not exist.\n");
			break;
		/* 指定したhvrRがオフラインのため終了 */
		case RC_OFFLINE:
			fprintf(stderr,	
				"KALVxxxx-E hvrrepli: Specified device is offline.\n");
			break;
		/* 指定したhvrRがonline-secondary以外のため終了 */
		case RC_STALE_NOT_ACTIVITY:
			fprintf(stderr,	
				"KALVxxxx-E hvrrepli: Specified device is not online-secondary.\n");
			break;
		/* 指定したhvrRが1VOL構成のため終了 */
		case RC_STALE_VOLNUM:
			fprintf(stderr,	
				"KALVxxxx-E hvrrepli: One volume belongs to specified replication pseudo device.\n");
			break;
		/* 指定したhvrRの状態がSYNCではないため終了 */
		case RC_STALE_NOT_SYNC:
			fprintf(stderr,	
				"KALVxxxx-E hvrrepli: Specified replication pseudo device is not sync.\n");
			break;
/*P1021475 begin */				
		/* 指定したhvrRのVOLが読み込めなかったので終了 */
		case RC_STALE_READ_VOLNUM:
			fprintf(stderr,	
				"KALVxxxx-E hvrrepli: The volume that belongs to specified pseudo device has configured in error condition.\n");
			break;
/*P1021475 end */
		default:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d", stale_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n" ,
				err_string);
//			hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//				HVR_MSGID_REPLI_MID2908,
//				HVR_MSGSTR_REPLI_MID2908,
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
	/* デバイスファイル操作用fdのclose */
	close(devfd);
	return (rc);
}
