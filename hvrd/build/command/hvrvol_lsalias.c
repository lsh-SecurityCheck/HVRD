/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1010119 add file */

#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <errno.h>		/*! エラーコード用 */
#include <fcntl.h>		/*! openシステムコール用 */
#include <unistd.h>		/*! writeシステムコール用 */
#include <sys/file.h>		/*! flock用 */
#include <sys/ioctl.h>
#include <sys/stat.h>		/*! openシステムコール用 */
#include <sys/types.h>		/*! openシステムコール用 */
#include <nl_types.h>
#include <syslog.h>

#include "hvr_macros.h"
#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"
#include "hvr_ioctl.h"

#define FILEID	HVR_FILEID_VOL_LSALIAS

void usage_lsalias(void);
int lsalias_main(int flag);
int print_lsalias(int flag,
		  int max_model_len, 
		  int max_volume_id_len, 
		  int max_partition_len, 
		  list_vol_t *head_disk);
int lsalias_free(list_vol_t *head_disk);

/*# ********************************************************************
lsaliasオペレーションの使用方法を標準エラー出力に出力する。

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
void usage_lsalias(void)
{

	/* lsaliasオペレーションの使用方法を標準エラー出力に出力する */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrvol -o {lsalias | ls} [-H]\n"
		);
	return;
}

/*# ********************************************************************
ボリュームエイリアス定義／表示コマンドのlsaliasオペレーション

返り値
  0: 正常終了
 -1: 異常終了
 
ロック
 必須条件: 無し
 確保解放: 無し
 解放確保: 無し
 確保のみ: 無し
 解放のみ: 無し
 
特記事項
 なし

**********************************************************************/
int vol_lsalias(
	int argc,		/*! i : 引数の数               */
	char *argv[])		/*! i : 引数の文字列のセット   */
{
	extern int optind;	/*! getopt用                   */
	extern int opterr;	/*! getopt用                   */
	extern char *optarg;	/*! getopt用                   */
	int old_opterr;		/*! getopt用                   */
	int c;			/*! 引数解析用                 */
	int flag;		/*! フラグの判定用             */
	int err_flag;		/*! 引数解析用                 */
	int rc;			/*! リターンコード格納用       */
	
	
	flag = 0;
	err_flag = 0;
	rc = 0;

	old_opterr = opterr;
	/* opterrに0を設定し、getopt()のメッセージを抑止する */
	opterr = 0;
	
	/* コマンドの引数解析 */
	while ((c = getopt(argc, argv, "o:H")) != -1) {
		switch (c) {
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
		hvr_cmd_emsg(CMD_NAME_HVRVOL,
			HVR_MSGID_VOL_ESYNTAX,
			HVR_MSGSTR_VOL_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_YES,
			LOG_ERR);
		usage_lsalias();
		return (-1);
	}
	
	/* list処理実行 */
	rc = lsalias_main(flag);

	return (rc);
}

/*# ******************************************************************
lsalias オペレーションメイン関数

返り値
  0 : 正常終了
 -1 : 異常終了

ロック
 必須条件: 無し
 確保解放: 無し
 解放確保: 無し
 確保のみ: 無し
 解放のみ: 無し
 
特記事項
 vol_lsalias()より呼び出される

**********************************************************************/
int lsalias_main(
	int flag)
{
	int rc;			/*! 返り値                            */
	int i;			/*! ループカウンタ用                  */
	int len;		/*! 文字列長                          */
	int fd;			/*! デバイスファイル操作用用fd        */
	int sv_errno;		/*! errno退避用                       */
	int alias_cnt;		/*! HVRDが管理するエイリアス数        */
	char err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字バッファ  */
	struct hvr_vol_lsalias_arg lsalias_arg;
				/*! ボリューム情報取得用構造体        */
	struct hvr_repli_devlist vol_list;
				/*! エイリアス一覧取得用構造体        */
	struct hvr_repli_devinfo *list_array;
	list_vol_t *head_disk;	/*! 表示する情報のリストの先頭*/
	list_vol_t *new_disk;	/*! 新規に追加するディスク    */
	list_vol_t *tail_disk;	/*1 表示する情報のリストの最後*/
	vol_maxlen_t max_len;	/*! 表示情報の最大長格納用    */
	
	
	rc = 0;
	len = 0;
	sv_errno = 0;
	alias_cnt = 0;
	memset(&max_len, 0, sizeof(vol_maxlen_t));
	
	/* デバイスファイル操作用のopen */
	fd = open(HVR_DRVCTL_IFDEV_PATH, O_RDONLY);
	if (fd == -1) {
		sv_errno = errno;
		switch (sv_errno) {
		case ENOMEM:
			/* メモリ不足 */
			fprintf(stderr, 
				"KALVxxxx-E hvrvol: Cannot allocate memory. errcode=%d,%d,%d\n",
				sv_errno, 0, (FILEID + __LINE__));
			break;
/*P1021358 begin*/
		case ENOENT:
			/*! /dev/hvrctlが存在しない */
			fprintf(stderr, 
				"KALVxxxx-E hvrvol: Hitachi Volume Replication Driver was not loaded.\n");
			break;
/*P1021358 end*/
		default:
			/* open失敗 */
			snprintf(err_string, sizeof(err_string),
				"%d,%d,%d",
				sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrvol: Error occurred. errcode=%s\n",
				err_string);
		}
		return (-1);
	}

	/* ボリューム情報を格納する領域サイズを算出するため、
	 * 定義されているエイリアス数を取得する
	 */
	memset(&vol_list, 0, sizeof(struct hvr_repli_devlist));
	vol_list.type = TYPE_STAT_VOL_LIST;
	
	rc = ioctl(fd, HVR_CTL_IOCTL_CMD_REPLI_LIST, &vol_list);
	if (rc != 0) {
		sv_errno = errno;
		/* ioctl失敗で終了 */
		snprintf(err_string, sizeof(err_string),
			 "%d,%d,%d",
			 sv_errno, __LINE__, FILEID);
		fprintf(stderr, 
			"KALVxxxx-E hvrvol: Error occurred. errcode=%s\n" ,
			err_string);
		
		close(fd);
		return (-1);
	}
	
	if (vol_list.rc != RC_SUCCESS) {
		/* 一覧取得失敗 */
/*P1021440 begin*/
		switch (vol_list.rc) {
		case RC_CLST_STATUS:
			/* クラスタがReady状態ではない*/
			fprintf(stderr, 
				"KALVxxxx-E hvrvol: Cluster status is not ready.\n");
			break;
		default:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				 vol_list.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrvol: Error occurred. errcode=%s\n" ,
				err_string);
			break;
		}
/*P1021440 end*/
		close(fd);
		return (-1);
	}
	
	/* HVRDが管理するエイリアス数を取得 */
	alias_cnt = vol_list.dev_cnt;
	
	/* 取得したエイリアスを昇順に並べ替える */
	list_array = &(vol_list.dev_list[0]);
	qsort(list_array, alias_cnt,
	      sizeof(struct hvr_repli_devinfo),
	      hvr_cmd_alias_name_cmp);
	
	/* ボリューム情報を保存する領域をエイリアス数分、確保する */
	head_disk = NULL;
	tail_disk = NULL;
	for (i = 0; i < alias_cnt; i++) {
		new_disk = (list_vol_t *)malloc(sizeof(list_vol_t));
		if (new_disk == NULL) {
			/* 確保に失敗 */
			fprintf(stderr, 
				"KALVxxxx-E hvrvol: Cannot allocate memory. errcode=%d,%ld,%d\n" ,
				ENOMEM, sizeof(list_vol_t),
				(FILEID + __LINE__));
			
			/* 既に確保した分を解放 */
			rc = lsalias_free(head_disk);
			close(fd);
			
			return (-1);
		}
		
		/* 確保した領域の初期化 */
		memset(new_disk, 0, sizeof(list_vol_t));

		/* new_diskをリストの最後に追加する */
		if (head_disk == NULL) {
			head_disk = new_disk;
			tail_disk = new_disk;
		} else {
			tail_disk->next = new_disk;
			new_disk->next = NULL;
			tail_disk = new_disk;
		}
	}
	
	/* 作成したリストに情報を取得するエイリアスを登録する */
	new_disk = head_disk;
	for (i = 0; i < alias_cnt; i++) {
		strncpy(new_disk->alias,
			vol_list.dev_list[i].devname,
			HVR_MAX_ALIASNAME);
		
		/* 次のリストをポイントする */
		new_disk = new_disk->next;
	}
	
	/* ioctl()でエイリアスが定義されているボリュームの
	 * model、volume_idを取得する
	 */
	new_disk = head_disk;
	for (i = 0; i < alias_cnt; i++) {
		memset(&lsalias_arg, 0, sizeof(struct hvr_vol_lsalias_arg));
		
		/* タイプと検索キーになるエイリアスを設定 */
		lsalias_arg.type = TYPE_VOL_INFO;
		strncpy(lsalias_arg.alias,
			new_disk->alias,
			HVR_MAX_ALIASNAME);
		
		/*! ioctl発行 */
		rc = ioctl(fd, HVR_CTL_IOCTL_CMD_LSALIAS,
			   &lsalias_arg);
		
		if (rc != 0) {
			sv_errno = errno;
			/* ioctl失敗で終了 */
			switch (sv_errno) {
			case EINVAL:
				snprintf(err_string, sizeof(err_string),
					"%d,%d", sv_errno, (FILEID + __LINE__));
				fprintf(stderr, 
					"KALVxxxx-E hvrvol: Internal error occurred. errcode=%s\n",
					err_string);
				break;
			default:
				/*! その他エラー */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d", sv_errno, __LINE__, FILEID);
				fprintf(stderr, 
					"KALVxxxx-E hvrvol: Error occurred. errcode=%s\n",
					err_string);
				break;
			}
			/* ioctlがエラー終了した場合、
			 * 継続不可と判断し、エラー終了する
			 */
			/* 既に確保している分を解放する */
			lsalias_free(head_disk);
			close(fd);
			return (-1);
		}
		
		if (lsalias_arg.rc != RC_SUCCESS) {
			/* 情報取得に終了 */
/*P1021440 begin*/
			switch (lsalias_arg.rc) {
			case RC_CLST_STATUS:
				/* クラスタがReady状態ではない*/
				fprintf(stderr, 
					"KALVxxxx-E hvrvol: Cluster status is not ready.\n");
				break;
			default:
				snprintf(err_string, sizeof(err_string),
					"%d,%d", lsalias_arg.rc, (FILEID + __LINE__));
				fprintf(stderr, 
					"KALVxxxx-E hvrvol: Error occurred. errcode=%s\n",
					err_string);
				break;
			}
/*P1021440 end*/
			lsalias_free(head_disk);
			close(fd);
			
			return (-1);
		}
		
		/* モデル情報をリストに登録する */
		strncpy(new_disk->model, lsalias_arg.model,
			HVR_MAX_MODELNANE);
		
		/* 取得したモデル情報が最大長を超えた場合、
		 * 最大長を更新する
		 */
		len = strlen(new_disk->model);
		if (len > max_len.model) {
			max_len.model = len;
		}
		
		/* ボリュームIDをリストに登録する */
		strncpy(new_disk->volume_id,
			lsalias_arg.volume_id,
			HVR_MAX_VOLUME_ID + 1);			/*P1010522*/
		
		/* 取得したボリュームIDが最大長を超えた場合、
		 * 最大長を更新する
		 */
		len = strlen(new_disk->volume_id);
		if (len > max_len.volume_id) {
			max_len.volume_id = len;
		}
		
		/* パーティション番号をリストに登録する */
		/*! partitionが1より小さい値の場合は"-" */
		if (lsalias_arg.partition < 1) {
			strncpy(new_disk->partition,
				H_STR_HYPHEN,
				sizeof(new_disk->partition));
		} else {
			snprintf(new_disk->partition,
				 sizeof(new_disk->partition),
				 "%d", lsalias_arg.partition);
		}
		
		/* 取得したパーティション番号が最大長を超えた場合、
		 * 最大長を更新する
		 */
		len = strlen(new_disk->partition);
		if (len > max_len.partition) {
			max_len.partition = len;
		}
		new_disk = new_disk->next;
	}
	
	/* ボリューム情報を標準出力へ出力する */
	rc = print_lsalias(flag,
			   max_len.model,
			   max_len.volume_id,
			   max_len.partition,
			   head_disk);
	
	/* 確保した領域の解放 */
	lsalias_free(head_disk);
	
	close(fd);
	return (rc);
}

/*# *******************************************************************
print_lsalias関数

返り値
  0: 正常終了

ロック
 必須条件: 無し
 確保解放: 無し
 解放確保: 無し
 確保のみ: 無し
 解放のみ: 無し

特記事項
 ボリューム情報を表示する

**********************************************************************/
int print_lsalias(
	int flag,		/* i : オプション情報               */
	int max_model_len,	/* i : モデルの最大表示領域         */
	int max_volume_id_len,	/* i : ボリュームIDの最大表示領域   */
	int max_partition_len,	/* i : バーティション番号の最大表示領域 */
	list_vol_t *head_disk)	/* i : 情報を格納している構造体先頭 */

{
	int i;			/* ループ用カウンタ                 */
	int len;		/* 表示領域の長さの判定用           */
	int rc;			/* print_lsalias()の返り値          */
	list_vol_t *cur_disk;	/* 表示情報を格納している構造体の
				 * チェーンをたどる
				 */


	rc  = 0;
	len = 0;
	
	/* ヘッダの表示 */
	/* ヘッダ文字列が値の最大長より長い場合、最大長を更新 */
	if ((flag & LH_MASK) == LH_MASK) {
		len = strlen(H_VOL_MODEL);
		if (len > max_model_len) {
			max_model_len = len;
		}
		printf("%s  ", H_VOL_MODEL);
		for (i = max_model_len - len; i > 0; i--) {
			putchar(' ');
		}
		
		len = strlen(H_VOL_VOLUME_ID);
		if (len > max_volume_id_len) {
			max_volume_id_len = len;
		}
		printf("%s  ", H_VOL_VOLUME_ID);
		for (i = max_volume_id_len - len; i > 0; i--) {
			putchar(' ');
		}
		
		len = strlen(H_VOL_PARTITION);
		if (len > max_partition_len) {
			max_partition_len = len;
		}
		printf("%s  ", H_VOL_PARTITION);
		for (i = max_partition_len - len; i > 0; i--) {
			putchar(' ');
		}
		
		printf("%s\n", H_VOL_ALIAS);
	}
	
	/* エイリアスごとにボリューム情報を表示する */
	for (cur_disk = head_disk; cur_disk != NULL;
		cur_disk = cur_disk->next) {
		
		/*! モデル情報 */
		printf("%s  ", cur_disk->model);
		len = strlen(cur_disk->model);
		for (i = max_model_len - len; i > 0; i--) {
			putchar(' ');
		}
		
		/*! ボリュームID */
		printf("%s  ", cur_disk->volume_id);
		len = strlen(cur_disk->volume_id);
		for (i = max_volume_id_len - len; i > 0; i--) {
			putchar(' ');
		}
		
		/*! パーティション番号 */
		printf("%s  ", cur_disk->partition);
		len = strlen(cur_disk->partition);
		for (i = max_partition_len - len; i > 0; i--) {
			putchar(' ');
		}
		
		/*! エイリアス */
		printf("%s\n", cur_disk->alias);
	}
	return (rc);
}

/*# *******************************************************************
devctl_status関数内で確保する領域の解放処理

返り値
0: 正常終了

ロック
 必須条件: 無し
 確保解放: 無し
 解放確保: 無し
 確保のみ: 無し
 解放のみ: 無し

特記事項
 devctl_list_t型構造体からなるリスト用領域を開放する。

**********************************************************************/
int lsalias_free(
	list_vol_t *head_disk)	/* i : 解放する領域の先頭リスト */
{
	list_vol_t *new_disk;

	while (head_disk != NULL) {
		new_disk = head_disk;
		head_disk = new_disk->next;
		free(new_disk);
	}

	return (0);
}
