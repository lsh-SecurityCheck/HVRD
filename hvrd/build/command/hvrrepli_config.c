/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>		/*! エラーコード用 */
#include <unistd.h>		/*! writeシステムコール用 */
#include <fcntl.h>		/*! openシステムコール用 */
#include <sys/ioctl.h>
#include <syslog.h>		/*P1010118*/

#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"	/*P1010118*/
#include "hvr_ioctl.h"


#define FILEID	HVR_FILEID_REPLI_CONFIG


void usage_config(void);
int config_main(void );

/*# ********************************************************************
Usageを標準エラー出力に出力する

返り値
 無し

ロック
 必須条件: 無し
 確保解放: 無し
 確保のみ: 無し
 解放のみ: 無し

特記事項
 無し

***********************************************************************/
void usage_config(void)
{

	/* hvrrepliコマンドconfigオペレーションの使用方法を
	 * 標準エラー出力(メッセージカタログ使用)に出力する
	 * Usage: hvrrepli -o config
	 */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrrepli -o config\n"
		);
//	hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//		HVR_MSGID_REPLI_MID2826,
//		HVR_MSGSTR_REPLI_MID2826,
//		HVR_CMD_MSG_PUT_STDERR,
//		HVR_CMD_MSG_SYSLOG_PUT_NO,  
//		LOG_INFO);
	return;
}


/*# ********************************************************************
config オペレーション処理

返り値
 0 : 正常終了
 -1 : 異常終了
 
ロック
 必須条件: 無し
 確保解放: 無し
 確保のみ: 無し
 解放のみ: 無し
 
特記事項
 hvrrepliコマンドのmain()より呼び出される
 configに関連する引数のチェックと構成処理を呼び出す

**********************************************************************/
int repli_config(
	int argc,		/*! i : 引数の数 */
	char *argv[])		/*! i : 引数の文字列のセット */
{
	extern int opterr;	/*! getopt用 */
	extern int opterr;	/*! getopt用 */
	int old_opterr;		/*! getopt用 */
	int c;			/*! 引数解析用 */
	int err_flag;		/*! 引数解析用 */
	int rc;			/*! リターンコード格納用 */
	
	
	err_flag = 0;

	old_opterr = opterr;
	/* opterrに0を設定し、getopt()のメッセージを抑止する */
	opterr = 0;

	/* コマンドの引数解析 */
	while ((c = getopt(argc, argv, "o:")) != -1) {
		/* オプション指定がなくなるまでgetopt()で解析する */
		switch (c) {
		case 'o':
			break;
		default:
			err_flag = 1;
			break;
		}
	}

	opterr = old_opterr;
	
	/* シンタックスエラーなら終了 */
	if (err_flag != 0 ||
		optind < argc) {
		hvr_cmd_emsg(CMD_NAME_HVRREPLI,		/*P1010118*/
			HVR_MSGID_REPLI_ESYNTAX,	/*P1010118*/
			HVR_MSGSTR_REPLI_ESYNTAX,	/*P1010118*/
			HVR_CMD_MSG_PUT_STDERR,		/*P1010118*/
			HVR_CMD_MSG_SYSLOG_PUT_YES,	/*P1010118*/
			LOG_ERR);			/*P1010118*/
		usage_config();
		return (-1);
	}
	
	/* レプリケーション用擬似デバイスを構成する処理を呼び出す */
	rc = config_main();
	return (rc);
}

/*# ******************************************************************
config オペレーションメイン関数

返り値
 0 : 正常終了
 -1 : 異常終了

ロック
 必須条件: 無し
 確保解放: hvrrepli
 確保のみ: 無し
 解放のみ: 無し
 
特記事項
 repli_config()より呼び出される

**********************************************************************/
int config_main(void)
{
//	int	retcode;	/*! 返り値の格納用 */
	int	rc;		/*! 関数のリターンコード格納用 */
	int	sv_errno;	/*! errnoの格納用 */  
	int	devfd;		/*! /dev/hvrctl用ディスクリプタ */
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字編集バッファ */
	struct hvr_repli_config_arg	config_arg;
				/*! config要求用構造体 */
	
	
	rc = 0;
	sv_errno = 0;

	/* /dev/hvrctlをオープンする */
	devfd = open(HVR_DRVCTL_IFDEV_PATH, O_RDONLY);
	/* オープンに失敗した場合は、エラーメッセージを出力し、
	 * 返り値-１で本関数を終了する。
	 */
	if (devfd == -1) {
		sv_errno = errno;
		switch (sv_errno) {
		case ENOMEM:
			/*! メモリ不足 */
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
//			hvr_cmd_emsg(CMD_NAME_HVRREPLI,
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

	/* /dev/hvrctlにレプリケーション用擬似デバイスの
	 *  構成要求を発行する
	 */
	memset(&config_arg, 0, sizeof(struct hvr_repli_config_arg));
	config_arg.type = TYPE_CONFIG;
	config_arg.rc = 0;

	rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_REPLI_CONFIG, &config_arg);

	if (rc != 0) {
		sv_errno = errno;
		/* ioctl失敗で終了 */
		switch (sv_errno) {
		case EINVAL:
			/*! 引数不正 */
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

	if (config_arg.rc != RC_SUCCESS) {
	/* config失敗 */
/*P1020970 begin*/
		if (config_arg.rc == RC_ENOENT_RPL) {
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Specified replication pseudo device does not exist.\n");
		} else if (config_arg.rc == RC_TIMEDOUT) {
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Operation timed out.\n");
		} else if (config_arg.rc == RC_CLST_STATUS) {
			fprintf(stderr, "KALVxxxx-E hvrrepli: Cluster status is not ready.\n");
		} else if (config_arg.rc == RC_TIMEDOUT) {
			fprintf(stderr,	"KALVxxxx-E hvrrepli: Operation timed out.\n");
		} else if (config_arg.rc == RC_CONF_COMM_ECONNECT) {					/*P1021521*/
			/* 通信先と接続ができなかった */						/*P1021521*/
			fprintf(stderr,	"KALVxxxx-E hvrrepli: Failed to connect to the remote host.\n"); /*P1021521*/
		} else {
			/*
			RC_INVALID_TYPE
			RC_DSM_ERR
			RC_ERROR
			RC_EINTR			
			*/
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				config_arg.rc, __LINE__, FILEID);
		
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n",
				err_string);
		}
/*P1020970 end*/
		/* デバイスファイル操作用fdのclose */
		close(devfd);
		return (-1);
	}
	/* /dev/hvrctlをクローズする */
	close(devfd);
	return (0);
}
