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

#define FILEID	HVR_FILEID_DEVCTL_UNBLK

int unblockade_main(char *r_name, int flag);	/*P1020316*/
void usage_unblockade(void);

/*# ****************************************************************************
unblockadeオペレーションの使用方法を標準エラー出力に出力する。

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
void usage_unblockade(void)
{


	/* unblockadeオペレーションの使用方法を標準エラー出力に出力する */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrdevctl -o {unblockade | unblk} [-r hvrR]\n"
		);
	return;
}

/*# ****************************************************************************
閉塞制御／表示コマンドのunblockadeオペレーション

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
int devctl_unblockade(
	int argc,			/* i : 引数の個数 */
	char *argv[])			/* i : 引数の配列 */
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
	rc       = 0;
	r_name   = NULL;
	flag   = 0;			/*P1020316*/
	err_flag = 0;

	/* opterrを保存 */
	old_opterr = opterr;

	/* opterrに0を設定し、getopt()のメッセージを抑止する */
	opterr = 0;
	while ((c = getopt(argc, argv, "o:r:")) != -1) {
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
		/* usageを表示(usage_unblockade()関数呼び出し) */
		usage_unblockade();
		return (-1);
	}

	/* -r指定ありの場合、特定の擬似デバイスだけを閉塞解除する */
	/* -r指定なしの場合、HVRが管理する全擬似デバイスを閉塞解除する */
	if ((flag & R_MASK) == R_MASK) {		/*P1020316*/
		/* レプリケーション用擬似デバイス名の形式チェック */
		rc = hvr_check_repli_name(r_name);

		if (rc != 0) {
			/*! レプリケーション用擬似デバイス名の形式不正 */
			fprintf(stderr, 
				"KALVxxxx-E hvrdevctl: Invalid device name format is specified for hvrR.\n");
			return (-1);
		}
	}

	/* unblockade処理実行 */
	rc = unblockade_main(r_name, flag);	/*P1020316*/

	return (rc);
}

/*# ****************************************************************************
unblockade オペレーションメイン関数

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
int unblockade_main(
	char *r_name,		/* i : hvrR名 */
	int flag)		/* i : 指定された引数のフラグ *//*P1020316*/
{
	int i;			/*! ループカウント用 */
	int rc;			/*! 返り値 */
	int devfd;		/*! デバイスファイル排他操作用fd */
	int sv_errno;		/*! errno退避用 */
	int dev_cnt;		/*! unblockadeするデバイス数 */
	int err_flag;		/*! unblockade中にエラーが発生したことを
				 *  記録するフラグ
				 */
	char err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字バッファ */
	struct hvr_devctl_blockade_arg unblockade_arg;
				/*! デバイスのアクセス制御情報構造体 */
				/*! unblockade要求用構造体 */
	struct hvr_repli_devlist rpl_list;
				/*! 擬似デバイス一覧格納用 */
	struct hvr_repli_devinfo *rlist_array;
				/*! 擬似デバイス名sort用 */


	rc = 0;
	dev_cnt = 0;
	err_flag = 0;
	memset(err_string, 0, sizeof(err_string));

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

	memset(&rpl_list, 0, sizeof(struct hvr_repli_devlist));
	if ((flag & R_MASK) == R_MASK) {		/*P1020316*/
	/* rオプション指定ありの場合、指定された擬似デバイス名を格納する */
		dev_cnt = 1;
		strncpy(rpl_list.dev_list[0].devname,
			r_name, HVR_MAX_REPLI_DEVICENAME);
	} else {
	/* rオプション指定なしの場合、擬似デバイスの一覧を取得する */
		rpl_list.type = TYPE_STAT_RPL_LIST;
		rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_REPLI_LIST, &rpl_list);

		if (rc != 0) {
			sv_errno = errno;
			/* ioctl失敗で終了 */
			switch (sv_errno) {
			case EINVAL:
				snprintf(err_string, sizeof(err_string),
					 "%d,%d", sv_errno,
					 (FILEID + __LINE__));
				fprintf(stderr, 
					"KALVxxxx-E hvrdevctl: Internal error occurred. errcode=%s\n",
					err_string);
				break;
			default:
				/*! その他エラー */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d",
					 sv_errno, __LINE__, FILEID);
				fprintf(stderr, 
					"KALVxxxx-E hvrdevctl: Error occurred. errcode=%s\n",
					err_string);
				break;
			}
			/* デバイスファイル操作用fdのclose */
			close(devfd);
			return (-1);
		}
		if (rpl_list.rc != RC_SUCCESS) {
			/* 一覧取得失敗 */
/*P1021440 begin*/
			switch (rpl_list.rc) {
			case RC_CLST_STATUS:
				/* クラスタがReady状態ではない*/
				fprintf(stderr, 
					"KALVxxxx-E hvrdevctl: Cluster status is not ready.\n");
				break;
			default:
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d", rpl_list.rc, __LINE__, FILEID);
				fprintf(stderr, 
					"KALVxxxx-E hvrdevctl: Error occurred. errcode=%s\n",
					err_string);
				break;
			}
/*P1021440 end*/
			/* デバイスファイル操作用fdのclose */
			close(devfd);
			return (-1);
		}
		/* hvrdが管理するボリューム数を取得 */
		dev_cnt = rpl_list.dev_cnt;

		/* 擬似デバイス名の昇順に並べ替える */
		rlist_array = &(rpl_list.dev_list[0]);
		qsort(rlist_array, dev_cnt,
			sizeof(struct hvr_repli_devinfo),
			hvr_cmd_rplname_cmp);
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
	/* unblockade実行                                        */
	/*! ******************************************************/

	/* dev_list構造体に格納された擬似デバイスを閉塞解除する */
	for (i = 0; i < dev_cnt; i++) {
		memset(&unblockade_arg, 0, sizeof(unblockade_arg));
		strncpy(unblockade_arg.rpl_name,
			rpl_list.dev_list[i].devname,
			sizeof(unblockade_arg.rpl_name));
		unblockade_arg.type = TYPE_UNBLOCKADE;
		
		rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_DEVCTL_BLOCKADE,
				&unblockade_arg);

		if (rc != 0) {
			sv_errno = errno;
			/* ioctl失敗で終了 */
			switch (sv_errno) {
			case EINVAL:
				snprintf(err_string, sizeof(err_string),
					 "%d,%d", 
					 sv_errno, (FILEID + __LINE__));
				fprintf(stderr,
					"KALVxxxx-E hvrdevctl: Internal error occurred. errcode=%s\n" ,
					err_string);
				break;
			default:
				/*! その他エラー */
				/*! エラーでも処理は継続する */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d", sv_errno, __LINE__, FILEID);
				fprintf(stderr, 
					"KALVxxxx-E hvrdevctl: Error occurred. errcode=%s\n" ,
					err_string);
				break;
			}
			/* 途中でエラー発生 */
			/* メッセージを出力し処理は継続する */
			err_flag = 1;
			continue;
		}

		if (unblockade_arg.rc != RC_SUCCESS) {
			/* unblockade失敗 */
/*P1010581 begin*/
			switch (unblockade_arg.rc) {
/*P1021193 begin*/
			case RC_UNBLK_SUCC_DIRTY_STALE:
				/*@ sync状態だが、dirtyが存在するため、staleで閉塞解除する */
				fprintf(stderr,
					"KALVxxxx-W: hvrdevctl: Potential data inconsistency detected. Changing 'rpl_status' to 'stale'.\n");
				break;
/*P1021193 end */
			case RC_ENOENT_RPL:
				/*@ 存在しないデバイス名が指定された */
				fprintf(stderr,
					"KALVxxxx-E hvrdevctl: Specified device does not exist.\n");
				err_flag = 1;			/*P1021193*/
				break;
/*P1021440 begin*/
			case RC_CLST_STATUS:
				/* クラスタがReady状態ではない*/
				fprintf(stderr, 
					"KALVxxxx-E hvrdevctl: Cluster status is not ready.\n");
				err_flag = 1;
				break;
/*P1021440 end*/
			default:
				/*! エラーメッセージを出力し次の擬似デバイスを処理する */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d", 
					 unblockade_arg.rc, __LINE__, FILEID);
				fprintf(stderr, 
					"KALVxxxx-E hvrdevctl: Error occurred. errcode=%s\n" ,
					err_string);
				err_flag = 1;			/*P1021193*/
				break;
			}
/*P1010581 end */
		}
	}
	/* デバイスファイル操作用fdのclose */
	close(devfd);

	if (err_flag == 1) {
		rc = -1;
	} else {
		rc = 0;
	}
	return (rc);
}
