/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1010118 add file */

#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <errno.h>		/*! エラーコード用 */
#include <fcntl.h>		/*! openシステムコール用 */
#include <unistd.h>		/*! writeシステムコール用 */
#include <sys/ioctl.h>
#include <sys/stat.h>		/*! openシステムコール用 */
#include <sys/types.h>		/*! openシステムコール用 */
#include <nl_types.h>
#include <syslog.h>

#include "hvr_macros.h"
#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"
#include "hvr_ioctl.h"

#define FILEID	HVR_FILEID_DEVCTL_LIST

void usage_list(void);
int list_main(int flag, char *r_name, int arg_st_code);
int print_devctl(int max_repli_len, int flag, int arg_st_code,
		 devctl_list_t *head_disk);
int get_devctl_statuscode_by_name(char *string);
int get_devctl_statusname_by_code(int code, char *string);
int devctl_free(devctl_list_t *head_disk);

/*# ********************************************************************
listオペレーションの使用方法を標準エラー出力に出力する。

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
void usage_list(void)
{


	/* listオペレーションの使用方法を標準エラー出力に出力する */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrdevctl -o {list | ls} [-r hvrR] [-s status] [-H]\n"
		);
	return;
}

/*# ********************************************************************
閉塞制御／表示コマンドのlistオペレーション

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

**********************************************************************/
int devctl_list(
	int argc,		/*! i : 引数の数 */
	char *argv[])		/*! i : 引数の文字列のセット */
{
	extern int optind;	/*! getopt用 */
	extern int opterr;	/*! getopt用 */
	extern char *optarg;	/*! getopt用 */
	char *r_name;		/*! hvrR名 */
	char *status;		/*! -s指定の後の文字列 */
	int old_opterr;		/*! getopt用 */
	int c;			/*! 引数解析用 */
	int rc1;		/*! cmp結果用 */
	int rc2;		/*! cmp結果用 */
	int flag;		/*! フラグの判定用 */
	int err_flag;		/*! 引数解析用 */
	int rc;			/*! リターンコード格納用 */
	int arg_st_code;	/*! 引数に指定されたstatus */


	flag = 0;
	err_flag = 0;
	rc = 0;

	old_opterr = opterr;
	/* opterrに0を設定し、getopt()のメッセージを抑止する */
	opterr = 0;

	/* コマンドの引数解析 */
	while ((c = getopt(argc, argv, "o:r:s:H")) != -1) {
		switch (c) {
		/* hvrR名の取得 */
		case 'r':
			if ((flag & R_MASK) == R_MASK) {
				err_flag = 1;
			}
			r_name = optarg;
			flag |= R_MASK;
			break;
		/* statusの取得 */
		case 's':
			if ((flag & S_MASK) == S_MASK) {
				err_flag = 1;
			}
			status = optarg;
			flag |= S_MASK;
			break;
		/* ヘッダの指定有無 */
		case 'H':
			if ((flag & LH_MASK) == LH_MASK) {
				err_flag = 1;
			}
			flag |= LH_MASK;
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

	opterr = old_opterr;

	/* シンタックスエラーなら終了 */
	if (err_flag != 0 || optind < argc) {
		hvr_cmd_emsg(CMD_NAME_HVRDEVCTL,
			HVR_MSGID_DEVCTL_ESYNTAX,
			HVR_MSGSTR_DEVCTL_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_YES,
			LOG_ERR);
		usage_list();
		return (-1);
	}

	/* -r指定ありの場合、特定の擬似デバイスの閉塞状態を表示する
	 * -r指定なしの場合、HVRが管理する全擬似デバイスの
	 * 閉塞状態を表示する
	 */
	if ((flag & R_MASK) == R_MASK) {
		/* レプリケーション用擬似デバイス名の形式チェック */
		rc = hvr_check_repli_name(r_name);

		if (rc != 0) {
			/*! レプリケーション用擬似デバイス名の形式不正 */
			fprintf(stderr, 
				"KALVxxxx-E hvrdevctl: Invalid device name format is specified for hvrR.\n");
			return (-1);
		}
	}

	if ((flag & S_MASK) == S_MASK) {
		rc1 = strncmp(status, HVR_DEVSTATUS_BLOCKADE,
			      HVR_DEVSTATUS_LEN);
		rc2 = strncmp(status, HVR_DEVSTATUS_UNBLOCKADE,
			      HVR_DEVSTATUS_LEN);
		if((rc1 != 0) && (rc2 != 0)) {
			fprintf(stderr, 
				"KALVxxxx-E hvrdevctl: Specified device status is invalid.\n");
			return (-1);
		}
		/* -sオプションの引数に指定されたstatusをコードに変換する */
		/*! 指定されたstatusがblockade、unblockadeであるかは
		 *  確認済みなので、返り値の判定は不要
		 */
		arg_st_code = get_devctl_statuscode_by_name(status);
	}

	/* list処理実行 */
	rc = list_main(flag, r_name, arg_st_code);

	return (rc);
}

/*# ******************************************************************
list オペレーションメイン関数

返り値
  0 :		正常終了
 -1 :		異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 devctl_list()より呼び出される

**********************************************************************/
int list_main(
	int flag,		/*! i : オプション情報 */
	char *r_name,		/*! i : 指定されたhvrR */
	int arg_st_code)	/*! i : 指定されたstatus種別 */
{
	int rc;			/*! 返り値 */
	int i;			/*! ループカウンタ用 */
	int devfd;		/*! デバイスファイル排他操作用fd */
	int len;		/*! 文字列長 */
	int sv_errno;		/*! errno退避用 */
	int dev_cnt;		/*! 構成されているhvrR数 */
	char err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字バッファ */
	struct hvr_repli_status_arg status_arg;
				/*! ioctl関数の検索用 */
	struct hvr_repli_devlist rpl_list;
				/*! 擬似デバイス一覧格納用 */
	struct hvr_repli_devinfo *rlist_array;
				/*! 擬似デバイス名sort用 */
	devctl_list_t *head_disk;	/*! 表示する情報のリストの先頭 */
	devctl_list_t *new_disk;	/*! 新規に追加するディスク */
	devctl_list_t *tail_disk;	/*1 表示する情報のリストの最後 */
	devctl_maxlen_t max_len;	/*! 表示情報の最大長格納用 */


	rc = 0;
	len = 0;
	sv_errno = 0;

	memset(&max_len, 0, sizeof(devctl_maxlen_t));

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
			break;
		}
		return (-1);
	}

	memset(&rpl_list, 0, sizeof(struct hvr_repli_devlist));
	if ((flag & R_MASK) == R_MASK) {
	/* rオプション指定ありの場合、
	 * 指定された擬似デバイス名を格納する
	 */
		dev_cnt = 1;
		strncpy(rpl_list.dev_list[0].devname,
			r_name, HVR_MAX_REPLI_DEVICENAME);
	} else {
	/* rオプション指定なしの場合、擬似デバイスの一覧を取得する */
		rpl_list.type = TYPE_STAT_RPL_LIST;
		rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_REPLI_LIST, 
			   &rpl_list);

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

	/* 擬似デバイスの情報を保存する領域を確保 */
	head_disk = NULL;
	tail_disk = NULL;
	for (i = 0; i < dev_cnt; i++) {
		new_disk = (devctl_list_t *)malloc(sizeof(devctl_list_t));
		if (new_disk == NULL) {
			/* 確保に失敗 */
			fprintf(stderr, 
				"KALVxxxx-E hvrdevctl: Cannot allocate memory. errcode=%d,%ld,%d\n" ,
				ENOMEM, sizeof(devctl_list_t), 
				(FILEID + __LINE__));

			/* 既に確保している分を解放する */
			devctl_free(head_disk);
			close(devfd);
			return (-1);
		}

		/* 確保した領域の初期化 */
		memset(new_disk, 0, sizeof(devctl_list_t));

		/* new_diskをリストの最後に追加 */
		if (head_disk == NULL) {
			head_disk = new_disk;
			tail_disk = new_disk;
		} else {
			tail_disk->next = new_disk;
			new_disk->next = NULL;
			tail_disk = new_disk;
		}
	}
	/* レプリケーション用擬似デバイス名をリストに保存 */
	new_disk = head_disk;
	for (i = 0; i < dev_cnt; i++) {
		strncpy(new_disk->rpl_name,
			rpl_list.dev_list[i].devname,
			HVR_MAX_REPLI_DEVICENAME);

		/* 線形リストの次をポイントさせる */
		new_disk = new_disk->next;
	}

	/* ioctl()のHVR_CTL_IOCTL_CMD_REPLI_STATUSコマンドを
	 * 発行して、擬似デバイスの閉塞状態を取得する
	 */
	new_disk = head_disk;
	for (i = 0; i < dev_cnt; i++) {
		memset(&status_arg, 0,
			sizeof(struct hvr_repli_status_arg));

		/* タイプと検索キーになる擬似デバイス名を設定 */
		status_arg.type = TYPE_STAT_RPL;
		strncpy(status_arg.devname,
			new_disk->rpl_name,
			HVR_MAX_REPLI_DEVICENAME);

		rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_REPLI_STATUS,
			   &status_arg);

		if (rc != 0) {
			sv_errno = errno;
			/* ioctl失敗で終了 */
			switch (sv_errno) {
			case EINVAL:
				snprintf(err_string, sizeof(err_string),
					 "%d,%d",
					 sv_errno, (FILEID + __LINE__));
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
			/* ioctlがエラー終了した場合、
			 * 継続不可と判断し、エラー終了する
			 */
			/* 既に確保している分を解放する */
			devctl_free(head_disk);
			close(devfd);
			return (-1);
		}

		if (status_arg.rc != RC_SUCCESS) {
/*P1010582 begin*/
			switch (status_arg.rc) {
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
				sv_errno = status_arg.rc;
				snprintf(err_string, sizeof(err_string),
					"%d,%d", sv_errno, (FILEID + __LINE__));
				fprintf(stderr, 
					"KALVxxxx-E hvrdevctl: Error occurred. errcode=%s\n",
					err_string);
				break;
			}
/*P1010582 end */
			devctl_free(head_disk);
			close(devfd);
			return (-1);
		}

		/* 取得した閉塞状態を文字列に変換しリストに格納する */
		rc = get_devctl_statusname_by_code(
			status_arg.blockade,
			new_disk->blockade);
		
		len = strlen(new_disk->rpl_name);
		if (len > max_len.rpl_name) {
			max_len.rpl_name = len;
		}

		new_disk = new_disk->next;
	}

	/* リストに格納した情報を出力する */
	rc = print_devctl(max_len.rpl_name, flag,
			  arg_st_code, head_disk);

	/* 確保した領域の解放 */
	devctl_free(head_disk);

	close(devfd);
	return (rc);
}

/*# *******************************************************************
print_devctl関数

返り値
 0 :		正常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 擬似デバイスの閉塞情報を表示する

**********************************************************************/
int print_devctl(
	int max_repli_len,	/* i : 擬似デバイス名の最大表示領域 */
	int flag,		/* i : オプション情報 */
	int arg_st_code,	/* i : 擬似デバイスのstatus */
	devctl_list_t *head_disk)
				/* i : 情報を格納している構造体先頭 */
{
	int i;			/* ループ用カウンタ */
	int len;		/* 表示領域の長さの判定用 */
	int rc;			/* print_repli()の返り値 */
	int tmp_st_code;	/* statusのコード番号用 */
	devctl_list_t *cur_disk;
		/* 表示情報を格納している構造体のチェーンをたどる */


	rc = 0;
	len = 0;

	/* ヘッダの表示 */
	if ((flag & LH_MASK) == LH_MASK) {
		/* ヘッダ文字列が値の最大長より長い場合、最大長を更新 */
		len = strlen(H_DEVICE_NAME);
		if (len > max_repli_len) {
			max_repli_len = len;
		}
		printf("%s ", H_DEVICE_NAME);
		for (i = max_repli_len - len; i > 0; i--) {
			putchar(' ');
		}

		/* status */
		printf("%s\n", H_DEVCTL_ST);
	}

	/* sオプションに指定された閉塞状態の
	 * 擬似デバイスの閉塞状態を表示
	 */
	if ((flag & S_MASK) == S_MASK) {
		for (cur_disk = head_disk; cur_disk != NULL;
			cur_disk = cur_disk->next) {
			/*! get_devctl_statuscode_by_nameが-1を
			 *  返してもarg_st_codeと一致することはないため
			 *  ここでのエラー判定は不要
			 */
			tmp_st_code = get_devctl_statuscode_by_name(
				cur_disk->blockade);

			if (tmp_st_code == arg_st_code) {
				printf("%s ", cur_disk->rpl_name);
				len = strlen(cur_disk->rpl_name);
				for (i = max_repli_len - len; i > 0; i--) {
					putchar(' ');
				}

				/* statusの出力 */
				printf("%s\n", cur_disk->blockade);
			} else {
				continue;
			}
		}
	} else {
	/* 全ての擬似デバイスの閉塞状態を表示 */
		for (cur_disk = head_disk; cur_disk != NULL;
			cur_disk = cur_disk->next) {

			printf("%s ", cur_disk->rpl_name);
			len = strlen(cur_disk->rpl_name);
			for (i = max_repli_len - len; i > 0; i--) {
				putchar(' ');
			}

			/* statusの出力 */
			printf("%s\n", cur_disk->blockade);
		}
	}
	return (rc);
}

/*# *******************************************************************
get_devctl_statuscode_by_name関数

返り値
  ST_BLOCKADE	:	正常終了(stringが"blockade"の場合)
  ST_UNBLOCKADE	:	正常終了(stringが"unblockade"の場合)
 -1		:	異常終了(stringが上記以外の場合)

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 レプリケーション用擬似デバイスの閉塞状態の文字列から
 statusのcodeを取得する。

**********************************************************************/
int get_devctl_statuscode_by_name(
	char *string)	/* i : 擬似デバイスのstatusを表す文字列 */
{
	int rc;


	rc = strncmp(string, HVR_DEVSTATUS_BLOCKADE,
		     HVR_DEVSTATUS_LEN);
	if (rc == 0) {
		return ST_BLOCKADE;
	}
	rc = strncmp(string, HVR_DEVSTATUS_UNBLOCKADE,
		     HVR_DEVSTATUS_LEN);
	if (rc == 0) {
		return ST_UNBLOCKADE;
	}
	return (-1);
}

/*# *******************************************************************
get_devctl_statusname_by_code関数

返り値
 0 :		正常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 コード番号から擬似デバイスの閉塞状態の文字列を取得する。

**********************************************************************/
int get_devctl_statusname_by_code(
	int code,	/* i : statusのコード番号 */
	char *string)	/* i : 擬似デバイスのstatusを表す文字列 */
{


	if (code == ST_BLOCKADE) {
		strncpy(string, HVR_DEVSTATUS_BLOCKADE,
			HVR_DEVSTATUS_LEN);
		return (0);
	} else if (code == ST_UNBLOCKADE) {
		strncpy(string, HVR_DEVSTATUS_UNBLOCKADE,
			HVR_DEVSTATUS_LEN);
		return (0);
	} else {
		strncpy(string, H_STR_NA, HVR_DEVSTATUS_LEN);
		return (0);
	}
	
	return (0);
}

/*# *******************************************************************
devctl_status関数内で確保する領域の解放処理

返り値
 0 :		正常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 devctl_list_t型構造体からなるリスト用領域を開放する。

**********************************************************************/
int devctl_free(
	devctl_list_t *head_disk)	/* i : 解放する領域の先頭リスト */
{
	devctl_list_t *new_disk;


	while (head_disk != NULL) {
		new_disk = head_disk;
		head_disk = new_disk->next;
		free(new_disk);
	}

	return (0);
}
