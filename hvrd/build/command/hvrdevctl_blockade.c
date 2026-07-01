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
#include "hvr_ioctl.h"
#include "hvr_cmd_msg.h"

#define FILEID	HVR_FILEID_DEVCTL_BLK

int  blockade_main(char *r_name, int flag);	/*P1020316*/
void usage_blockade(void);

/*# ****************************************************************************
blockadeオペレーションの使用方法を標準エラー出力に出力する。

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 当該関数を呼び出す前に、カタログファイルがオープンされて
 いなければならない。

*******************************************************************************/
void usage_blockade(void)
{


	/* blockadeオペレーションの使用方法を標準エラー出力に出力する */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrdevctl -o {blockade | blk} -r hvrR [-y]\n"
		);
	return;
}

/*# ****************************************************************************
閉塞制御／表示コマンドのblockadeオペレーション

返り値
  0 :		正常終了
 -1 :		異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*******************************************************************************/
int devctl_blockade(
	int argc,			/* i  : 引数の個数 */
	char *argv[])			/* i  : 引数の配列 */
{
	extern int  optind; 		/*! getopt用 */
	extern int  opterr;		/*! getopt用 */
	extern char *optarg;		/*! getopt用 */
	char *r_name;			/*! hvrR名 */
	int c;				/*! 引数解析用 */
	int err_flag;			/*! エラー有無判定 */
	int flag;			/*! フラグの判定用 *//*P1020316*/
	int rc;				/*! 返り値 */
	int old_opterr;			/*! 元のopterr変数 */


	/* 初期化処理 */
	r_name = NULL;
	rc     = 0;
	flag = 0;	/*P1020316*/
	err_flag = 0;

	/* opterrを保存 */
	old_opterr = opterr;

	/* opterrに0を設定し、getopt()のメッセージを抑止する */
	opterr = 0;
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
		case 'y':
			if ((flag & Y_MASK) == Y_MASK) {	/*P1020316*/
				err_flag = 1;
			}
			flag |= Y_MASK;						/*P1020316*/
			break;
		/* -oは、上位のmain関数の延長でチェックしているため
		 * ここでは何もしない
		 */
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
		hvr_cmd_emsg(CMD_NAME_HVRDEVCTL,
			HVR_MSGID_DEVCTL_ESYNTAX,
			HVR_MSGSTR_DEVCTL_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_YES,
			LOG_ERR);
		/* usageを表示(usage_blockade()関数呼び出し) */
		usage_blockade();
		return (-1);
	}

	/* -r指定有無のチェック */
	if ((flag & R_MASK) == 0) {			/*P1020316*/
		/* 必須オペランドなし */
		hvr_cmd_emsg(CMD_NAME_HVRDEVCTL,
			HVR_MSGID_REPLI_ESYNTAX,
			HVR_MSGSTR_REPLI_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_YES,
			LOG_ERR);
		/* usageを表示(usage_blockade()関数呼び出し) */
		usage_blockade();
		return (-1);
	}

	/* レプリケーション用擬似デバイス名の形式チェック */
	rc = hvr_check_repli_name(r_name);

	if (rc != 0) {
		/*! レプリケーション用擬似デバイス名の形式不正 */
		fprintf(stderr, 
			"KALVxxxx-E hvrdevctl: Invalid device name format is specified for hvrR.\n");
		return (-1);
	}

	/* blockade処理実行 */
	rc = blockade_main(r_name, flag);	/*P1020316*/

	return (rc);
}

/*# ****************************************************************************
blockade オペレーションメイン関数

返り値
  0 :		正常終了
 -1 :		異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*******************************************************************************/
int blockade_main(
	char	*r_name,	/* i : hvrR名 */
	int	flag)		/* i : 指定された引数のフラグ *//*P1020316*/
{
	int rc;			/*! 返り値 */
	int devfd;		/*! デバイスファイル排他操作用fd */
	int slen;		/*! 文字列長 */
	int sv_errno;		/*! errno退避用 */
	char reply[10];		/*! y/n確認用 */
	char err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字バッファ */
	struct hvr_devctl_blockade_arg blockade_arg;
				/*! デバイスのアクセス制御情報構造体 */
				/*! blockade要求用構造体 */


	memset(err_string, 0, sizeof(err_string));
	memset(reply, 0, sizeof(reply));
	rc = 0;
	slen = 0;

	/*! ***************************************** */
	/* -y無しのときの、コマンド続行可否の確認     */
	/*! ***************************************** */
	if ((flag & Y_MASK) == 0) {		/*P1020316*/
		/* 指定無しの場合、確認メッセージを出力する */
		fprintf(stdout, 
		"KALVxxxx-Q hvrdevctl: This operation changes the blockade status of the specified device. Are you sure?[y/n] ");

		fflush(stdout);
		fgets(reply, sizeof(reply), stdin);
		slen = strlen(reply);
		/* y以外が投入された場合や、複数文字が投入された場合、
		 * 実行せずと判断し、終了する
		 */
		if ((slen != 2) || (reply[0] != 'y')) {
			/*! 処理中断 */
			fprintf(stdout, 
			"KALVxxxx-I hvrdevctl: Blockade status was not changed.\n");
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
				"KALVxxxx-E hvrdevctl: Cannot allocate memory. errcode=%d,%d,%d\n",
				sv_errno, 0, (FILEID + __LINE__));
			break;
/*P1021358 begin*/
		case ENOENT:
			/*! /dev/hvrctlが存在しない */
			fprintf(stderr, 
				"KALVxxxx-E hvrdevctl: Hitachi Volume Replication Driver was not loaded.\n");
			break;
/*P1021358 end*/
		default:
			/* open失敗 */
			snprintf(err_string, sizeof(err_string),
				"%d,%d,%d",
				sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrdevctl: Error occurred. errcode=%s\n",
				err_string);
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

	/*! ******************************************************/
	/* blockade実行                                          */
	/*! ******************************************************/
	memset(&blockade_arg, 0, sizeof(blockade_arg));

	/* 閉塞したい擬似デバイスのデバイス名を指定する */
	strncpy(blockade_arg.rpl_name, 
		r_name, sizeof(blockade_arg.rpl_name));
	blockade_arg.type = TYPE_BLOCKADE;
	blockade_arg.rc = 0;

	rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_DEVCTL_BLOCKADE,
			&blockade_arg);
	if (rc != 0) {
		sv_errno = errno;
		/* ioctl失敗で終了 */
		switch (sv_errno) {
		case EINVAL:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d", sv_errno, (FILEID + __LINE__));
			fprintf(stderr,
				"KALVxxxx-E hvrdevctl: Internal error occurred. errcode=%s\n" ,
				err_string);
			break;
		default:
			/*! その他エラー */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d", sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrdevctl: Error occurred. errcode=%s\n" ,
				err_string);
			break;
		}
		/* デバイスファイル操作用fdのclose */
		close(devfd);
		return (-1);
	}

	if (blockade_arg.rc != RC_SUCCESS) {
		/* blockade失敗 */
/*P1010578 begin*/
		switch (blockade_arg.rc) {
		case RC_ENOENT_RPL:
			/*@ 存在しないデバイス名が指定された */
			fprintf(stderr,
				"KALVxxxx-E hvrdevctl: Specified device does not exist.\n");
			break;
/*P1021440 begin*/
		case RC_CLST_STATUS:
			/* クラスタがReady状態ではない*/
			fprintf(stderr, 
				"KALVxxxx-E hvrdevctl: Cluster status is not ready.\n");
			break;
/*P1021440 end*/
		default:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d", blockade_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrdevctl: Error occurred. errcode=%s\n" ,
				err_string);
			break;
		}
/*P1010578 end */
		/* デバイスファイル操作用fdのclose */
		close(devfd);
		return (-1);
	}
	/* デバイスファイル操作用fdのclose */
	close(devfd);
	return (rc);
}
