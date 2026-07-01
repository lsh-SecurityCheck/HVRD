/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1010119 rename file */

#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdint.h>
#include <dirent.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <errno.h>
#include <nl_types.h>		/*P1010118*/
#include <syslog.h>		/*P1010118*/

#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"	/*P1010118*/
#include "hvr_ioctl.h"
#include "hvr_nvme.h"

const char copyright[] =
"Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511\n"; /*P1010119*/

const char license[] =
"Licensed Material of Hitachi, Ltd.\n\
Reproduction, use, modification or disclosure otherwise than\n\
permitted in the License Agreement is strictly prohibited.\n";

/* ファイル識別ID */
#define FILEID	HVR_FILEID_LSDEV
/*P1010119 delete */

/* メッセージカタログ記述子はグローバル変数とする。 */
nl_catd 	hvr_cmd_hvr_cd;		/* メッセージカタログ記述子 */	/*P1010118*/

void usage(void);				/*P1010119*/
int print_listdev(int max_model_len, 		/*P1010120*/
		  int max_volume_id_len, 	/*P1010120*/
		  list_vol_t *head_disk);	/*P1010120*/
int listdev_free(list_vol_t *head_disk);	/*P1010120*/

/*# ********************************************************************
デバイス情報表示コマンドの使用方法を標準エラー出力に出力する。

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
void usage(void)
{


	/*usage表示のメッセージを標準エラー出力に出力する */
	fprintf(stderr, "KALVxxxx-I Usage: hvrlsdev\n");	/*P1010120*/
	return;
}

/*# ****************************************************************************
main関数

返り値
   0 :		正常終了
 非0 :		異常終了

ロック
 必須条件:	無し
 確保解放:	hvrlsdev(コマンド同時実行防止のためのファイルロック)
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*******************************************************************************/
int main(
	int argc,		/* i  :引数の個数 */
	char *argv[])		/* i  :引数の配列 */
{
	int	rc;		/* 本関数の返り値 */
	int	ret;		/* 本関数から呼び出した関数の返り値 */
	int	hvrlsdev_fd;	/* hvrlsdevコマンドのfd */
	int	sv_errno;	/* コマンドエラー原因 */
	int	syntax_err;	/* コマンド引数の構文エラー */
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
	char	optchr;		/* getopt引数取得用 */
/*P1010120 delete */
	int	old_optind;	/* getopt()呼び出し前時点のoptindの値 */
	int	old_opterr;	/* getopt()呼び出し前時点のopterrの値 */
	extern int	optind;	/* getopt()用 */
	extern int	opterr;	/* getopt()用 */
	uid_t	uid;		/* 特権ユーザ確認用 */
	int	fname_len;	/* ファイル名の文字長 */
	char	*search_p;	/* NVMeのブロックデバイスファイルが
				 * パーティションを指すか否かの判定に使用する変数
				 */
	DIR	*dir;		/* デバイスファイルがあるディレクトリ */
	struct dirent	*dent;	/* ディレクトリエントリ */

/*P1010120 begin */
	struct hvr_identify_volinfo volinfo[HVR_MAX_VOL_DEV_PER_HOST];	/*P1021345*/
				/* 取得したボリュームの情報を格納する構造体配列 */
	struct hvr_identify_volinfo *list_array;
	int	i;
	int	len;		/* 項目の文字長 */
	int	dev_cnt;	/* 情報を表示するデバイス数 */
	list_vol_t *head_disk;	/* 表示する情報のリストの先頭 */
	list_vol_t *new_disk;	/* 新規に追加するディスク */
	list_vol_t *tail_disk;	/* 表示する情報のリストの最後 */
	vol_maxlen_t max_len;	/* 表示情報の最大長格納用 */
/*P1010120 end */


	rc = 0;
	ret = 0;
	syntax_err = 0;
	optchr = 0;
	sv_errno = 0;
	search_p = NULL;
	dir = NULL;
	dent = NULL;
	memset(&max_len, 0, sizeof(vol_maxlen_t));
/*P1010120 delete */

	/* もしroot権限を持たないユーザが本コマンドを実行した場合は
	 * 以下を実行する。
	 */
	uid = getuid();
	if (uid != 0) {
		fprintf(stderr, "KALVxxxx-E hvrlsdev: Permission denied.\n");
		rc = 1;
		return (rc);
	}

	/* メッセージカタログをオープンする。 */
	/*! カタログオープンに失敗した場合は、デフォルトメッセージを使用する。 */
	/*! 第2引数の0はLANG環境変数を使用するという意味 */
	hvr_cmd_hvr_cd = catopen(HVR_CATALOG, 0);	/*P1010118*/

	/* catopenの成否に関わらず処理は継続するため、	  P1010118
	 * errnoを0クリアしておく			  P1010118
	 */						/*P1010118*/
	errno = 0;					/*P1010118*/

	/* optind, opterrを保存 */
	old_optind = optind;
	old_opterr = opterr;

	/* getopt()のメッセージを抑止する */
	opterr = 0;

	/* 引数の解析 */
	while ((optchr = getopt(argc, argv, "")) != -1) {	/*P1010120*/
/*P1010120 delete */
		syntax_err = 1;
		break;
	}

	/* optind, opterrを元に戻す */
	optind = old_optind;
	opterr = old_opterr;

	/* コマンドで許容された引数以外が与えられている場合は構文エラー */
	if (syntax_err != 0) {
		hvr_cmd_emsg(CMD_NAME_HVRLSDEV,		/*P1010118*/
			HVR_MSGID_LSDEV_ESYNTAX,	/*P1010118*/
			HVR_MSGSTR_LSDEV_ESYNTAX,	/*P1010118*/
			HVR_CMD_MSG_PUT_STDERR,		/*P1010118*/
			HVR_CMD_MSG_SYSLOG_PUT_YES,	/*P1010118*/
			LOG_ERR);			/*P1010118*/
		usage();
		catclose(hvr_cmd_hvr_cd);		/*P1010118*/
		rc = 1;
		return (rc);
	}

/*P1010120 delete */
	/* コマンド同時実行抑止 */
	hvrlsdev_fd = open(HVR_LSDEVFILE, O_RDONLY);
	if (hvrlsdev_fd == -1) {
		sv_errno = errno;
		switch (sv_errno) {
		case ENOMEM:
			/* メモリ不足 */
			fprintf(stderr, 
				"KALVxxxx-E hvrlsdev: Cannot allocate memory. errcode=%d,%d,%d\n",
				sv_errno, 0, (FILEID + __LINE__));
			break;
		default:
			/*! オープンできない(IOエラー） */
			fprintf(stderr, "KALVxxxx-E hvrlsdev: I/O error occurred.\n");
			break;
		}
		rc = 1;
		catclose(hvr_cmd_hvr_cd);		/*P1010118*/
		return (rc);
	}
	/* コマンドのロックができるまで待つ */
	rc = flock(hvrlsdev_fd, LOCK_EX);
	if (rc == -1) {
		/*! ロック確保できなかった */
		sv_errno = errno;
		switch (sv_errno) {
		case EINTR:
			/* 割り込みで中断 */
			break;
		case ENOLCK:
			/* メモリ不足 */
			fprintf(stderr, 
				"KALVxxxx-E hvrlsdev: Cannot allocate memory. errcode=%d,%d,%d\n",
				sv_errno, 0, (FILEID + __LINE__));
			break;
		case EINVAL: /* 引数不正 */
			/*! 内部エラー */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d",
				  sv_errno, (FILEID + __LINE__));
			fprintf(stderr, 
				"KALVxxxx-E hvrlsdev: Internal error occurred. errcode=%s\n",
				err_string);
			break;
		default: /* その他エラー */
			snprintf(err_string, sizeof(err_string),
			         "%d,%d,%d",
			          sv_errno, __LINE__, FILEID);
			fprintf(stderr, "KALVxxxx-E hvrlsdev: Error occurred. errcode=%s\n",
				err_string);
			break;
		}
		close(hvrlsdev_fd);
		catclose(hvr_cmd_hvr_cd);	/*P1010118*/
		rc = 1;
		return (rc);
	}

	/* /dev/をオープン */
	dir = opendir(HVR_VOLUME_PARENT_DIR);
	if (dir == NULL) {
		sv_errno = errno;
		switch (sv_errno) {
		case ENOMEM:
			/* メモリ不足 */
			fprintf(stderr, 
				"KALVxxxx-E hvrlsdev: Cannot allocate memory. errcode=%d,%d,%d\n",
				sv_errno, 0, (FILEID + __LINE__));
			break;
		default:
			/*! オープンできない(IOエラー） */
			fprintf(stderr, "KALVxxxx-E hvrlsdev: I/O error occurred.\n");
			break;
		}
		rc = 1;
		close(hvrlsdev_fd);
		catclose(hvr_cmd_hvr_cd);	/*P1010118*/
		return (rc);
	}

/*P1010120 delete */
	/* /dev/以下からNVMeデバイスファイル(/dev/nvmeXnY)を探し、
	 * Identifyを発行する
	 */
	dev_cnt = 0;						/*P1010120*/
	while ((dent = readdir(dir)) != NULL) {
		/* 名前の先頭4文字が"nvme"であるディスク全体を指す
		 * ブロックデバイス以外を無視する
		 */
		if (dent->d_type != DT_BLK) {
			continue;
		}
		if (strncmp(dent->d_name, "nvme", 4) != 0) {
			continue;
		}
		/* NVMeボリュームのパーティションを指すデバイスファイルの、
		 * ファイル名はnvmeXnYpZである。ファイル名に'p'が含まれるか否かで
		 * パーティションであるかディスク全体であるかを判定している。
		 */
		search_p = strchr(dent->d_name, 'p');
		if (search_p != NULL) {
			continue;
		}
		/* 取得したデバイスファイル名が不当に長い場合はエラーにする */
		fname_len = strlen(dent->d_name);
		if (fname_len > HVR_MAX_VOLUME_DEVICENAME) {
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  fname_len, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrlsdev: Error occurred. errcode=%s\n",
				err_string);
			closedir(dir);
			close(hvrlsdev_fd);
			catclose(hvr_cmd_hvr_cd);		/*P1010118*/
			return (1);
		}
		/* NVMeデバイスにIdentifyを発行して		  P1010120
		 * デバイス情報を取得する			  P1010120
		 */						/*P1010120*/
		memset(&volinfo[dev_cnt], 0, 			/*P1010120*/
			sizeof(struct hvr_identify_volinfo));	/*P1010120*/
								/*P1010120*/
		ret = hvr_indetify_volinfo(			/*P1010119*/
			dent->d_name, &volinfo[dev_cnt], 	/*P1010120*/
			CMD_NAME_HVRLSDEV);			/*P1010119*/

		if (ret != 0) {
			/* エラーメッセージはhvr_indetify_volinfoで
			 * 出力済み
		 	 */
			closedir(dir);				/*P1010120*/
			close(hvrlsdev_fd);			/*P1010120*/
			catclose(hvr_cmd_hvr_cd);		/*P1010118*/
			return (1);				/*P1010120*/
		}
		volinfo[dev_cnt].alias_name[0] = '\0';		/*P1010120*/
		dev_cnt = dev_cnt + 1;				/*P1010120*/
	}							/*P1010120*/
	/* readdir()は次のディレクトリエントリが無いときと
	 * エラー発生時にNULLを返す。
	 * このため、ここでreaddir()が成功したか否かを判定している。
	 */
	sv_errno = errno;
	if (sv_errno != 0) {
		fprintf(stderr, 
			"KALVxxxx-E hvrlsdev: An error occurred while accessing %s. errcode=%d,%d\n",
			HVR_VOLUME_PARENT_DIR, sv_errno, (FILEID + __LINE__));
		closedir(dir);
		close(hvrlsdev_fd);
		catclose(hvr_cmd_hvr_cd);		/*P1010118*/
		return (1);
	}
/*P1010120 begin */
	/* volume idで昇順にソートする */
	list_array = &(volinfo[0]);
	qsort(list_array, dev_cnt,
	      sizeof(struct hvr_identify_volinfo),
	      hvr_cmd_volume_id_cmp);

	head_disk = NULL;
	tail_disk = NULL;
	/* 表示するデバイス情報の個数分、構造体を確保する */
	for (i = 0; i < dev_cnt; i++) {
		new_disk = (list_vol_t *)malloc(sizeof(list_vol_t));
		if (new_disk == NULL) {
			/* 確保に失敗 */
			fprintf(stderr, 
				"KALVxxxx-E hvrlsdev: Cannot allocate memory. errcode=%d,%ld,%d\n" ,
				ENOMEM, sizeof(list_vol_t),
				(FILEID + __LINE__));
			
			/* 既に確保した分を解放 */
			listdev_free(head_disk);
			closedir(dir);
			close(hvrlsdev_fd);
			catclose(hvr_cmd_hvr_cd);
			return (1);
		}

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
	/* 作成したリストに情報を登録する */
	new_disk = head_disk;
	for (i = 0; i < dev_cnt; i++) {
		/* モデル情報をリストに登録する */
		strncpy(new_disk->model, 
			volinfo[i].model_number,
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
			volinfo[i].serial_number,
			HVR_MAX_VOLUME_ID + 1);			/*P1010522*/

		/* 取得したボリュームIDが最大長を超えた場合、
		 * 最大長を更新する
		 */
		len = strlen(new_disk->volume_id);
		if (len > max_len.volume_id) {
			max_len.volume_id = len;
		}

		/* 次のリストをポイントする */
		new_disk = new_disk->next;
	}
	/* デバイス情報を標準出力へ出力する */
	rc = print_listdev(max_len.model,
			   max_len.volume_id,
			   head_disk);

	/* 確保した領域の解放 */
	listdev_free(head_disk);
/*P1010120 end */
	closedir(dir);
	close(hvrlsdev_fd);
	catclose(hvr_cmd_hvr_cd);			/*P1010118*/

	return (0);
}

/*P1010120 begin */
/*# *******************************************************************
print_listdev関数

返り値
   0 :		正常終了
 非0 :		エラー

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 デバイス情報を表示する

**********************************************************************/
int print_listdev(
	int max_model_len,	/* i : モデルの最大表示領域 */
	int max_volume_id_len,	/* i : ボリュームIDの最大表示領域 */
	list_vol_t *head_disk)	/* i : 情報を格納している構造体先頭 */

{
	int i;			/* ループ用カウンタ */
	int len;		/* 表示領域の長さの判定用 */
	int rc;			/* print_listdev()の返り値 */
	list_vol_t *cur_disk;	/* 表示情報を格納している構造体の
				 * チェーンをたどる
				 */


	rc  = 0;
	len = 0;

	/* ヘッダの表示 */
	/* ヘッダ文字列が値の最大長より長い場合、最大長を更新 */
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

	printf("%s  ", H_VOL_PARTITION);
	printf("%s\n", H_VOL_ALIAS);

	/* デバイス情報を表示する */
	/*! hvrlsdevではパーティション、エイリアスは表示しない */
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
		/*! partitionの開始位置まで半角スペースを挿入する */
		for (i = max_volume_id_len - len; i > 0; i--) {
			putchar(' ');
		}
		printf("\n");
	}
	return (rc);
}

/*# *******************************************************************
関数内で確保する領域の解放処理

返り値
 0 :		正常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 list_vol_t型構造体からなるリスト用領域を開放する。

**********************************************************************/
int listdev_free(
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
/*P1010120 end */
