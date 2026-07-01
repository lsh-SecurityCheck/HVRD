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

#define FILEID	HVR_FILEID_CLU_STATUS

void usage_status(void);
int status_main(int flag);
int print_status(int flag, int max_clu_status_len,
	int max_host_from_len, int max_host_to_len,
	clu_status_t *head_clus);
int print_cluster(clu_status_t *cur_clus,
	int max_clu_status_len, int max_host_from_len,
	int max_host_to_len);
int get_clustatus_by_code(int clustatus_code, char *string);
int get_connection_by_code(int connection_code, char *string);
int clu_status_free(clu_status_t *head_clus);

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
void usage_status(void)
{


	/* hvrclusterコマンドstatusオペレーションの使用方法を
	 * 標準エラー出力(メッセージカタログ使用)に出力する
	 * Usage: hvrcluster -o status [-H]
	 */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrcluster -o status [-H]\n"
		);
	return;
}

/*# ********************************************************************
status オペレーション処理

返り値
  0 : 		正常終了
 -1 : 		異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 hvrclusterコマンドのmain()より呼び出される
 statusに関連する引数のチェックと構成処理を呼び出す

**********************************************************************/
int clu_status(
	int argc,		/*! i : 引数の数 */
	char *argv[])		/*! i : 引数の文字列のセット */
{
	extern int optind; 	/*! getopt用 */
	extern int opterr; 	/*! getopt用 */
	extern char *optarg;	/*! getopt用 */
	int old_opterr;		/*! getopt用 */
	int c;			/*! 引数解析用 */
	int flag;		/*! フラグの判定用 */
	int err_flag;		/*! 引数解析用 */
	int rc;			/*! リターンコード格納用 */


	flag = 0;
	err_flag = 0;
	rc = 0;

	old_opterr = opterr;
	/* opterrに0を設定し、getopt()のメッセージを抑止する */
	opterr = 0;

	/* コマンドの引数解析 */
	while ((c = getopt(argc, argv, "o:H")) != -1) {
		switch (c) {
		case 'o':
			break;
		case 'H':
			if ((flag & LH_MASK) == LH_MASK) {
				err_flag = 1;
			}
			flag |= LH_MASK;
			break;
		default:
			err_flag = 1;
			break;
		}
	}

	opterr = old_opterr;

	/* シンタックスエラーなら終了 */
	if (err_flag != 0 || optind < argc) {
		hvr_cmd_emsg(CMD_NAME_HVRCLUSTER,
			HVR_MSGID_CLUSTER_ESYNTAX,
			HVR_MSGSTR_CLUSTER_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_NO,
			LOG_ERR);
		usage_status();
		return (-1);
	}

	/* クラスターをstatusを表示する処理を呼び出す */
	rc = status_main(flag);
	return (rc);
}

/*# ******************************************************************
status オペレーションメイン関数

返り値
  0 :		正常終了
 -1 :		異常終了

ロック
 必須条件:	無し
 確保解放:	hvrcluster
 確保のみ:	無し
 解放のみ:	無し

特記事項
 clu_status()より呼び出される

**********************************************************************/
int status_main(
	int flag)		 /*! i : 指定された引数のフラグ */
{
	int rc;			 /*! 関数のリターンコード格納用 */
	int i;			 /*! ループカウント用 */
	int j;			 /*! ループカウント用 */
	int len;		 /*! 表示領域の長さ格納用 */
	int sv_errno;		 /*! errnoの格納用 */
	int clu_fd;		 /*! hvrcluster用fd */
	int devfd;		 /*! /dev/hvrctl用fd */
	clu_status_t *head_clus; /*! 表示する情報のリストの先頭 */
	clu_status_t *new_clus;	 /*! 新規に追加するディスク */
	clu_status_t *tail_clus; /*! 表示する情報のリストの最後 */
	stmax_len_t max_len;	 /*! 文字列最大長格納用 */
	char err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字編集バッファ */

	struct hvr_clu_status_arg status_arg;
	struct hvr_clu_status_arg_ent	*to_array;
	struct hvr_clu_status_arg_part	*from_array;

	rc = 0;
	len = 0;
	sv_errno = 0;

	memset(&status_arg, 0, sizeof(status_arg));
	memset(&max_len, 0, sizeof(stmax_len_t));

	
	/*! ****************************************************/
	/* コマンドの同時実行抑止                              */
	/*! ****************************************************/
	/* コマンドのロックを確保する     */
	/* hvrclusterコマンドはクラスター構成前に実行するため、
	 * 同時実行を抑止する
	 */
	clu_fd = open(HVR_CLUFILE, O_RDONLY);
	if (clu_fd == -1) {
		sv_errno = errno;
		switch (sv_errno) {
		case ENOMEM:
			/*! メモリ不足 */
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Cannot allocate memory. errcode=%d,%d,%d\n",
				sv_errno, 0, (FILEID + __LINE__));
			break;
		default:
			/*! その他 */
			snprintf(err_string, sizeof(err_string),
				"%d,%d,%d", sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n",
				err_string);
			break;
		}
		return (-1);
	}

	/* コマンドのロックができるまで待つ */
	rc = flock(clu_fd, LOCK_EX);

	/*! コマンドのロックを確保できなかった場合、異常終了する。 */
	if (rc != 0) {
		sv_errno = errno;
		switch (sv_errno) {
		case EINTR:
			/*! シグナル割り込みで中断 */
			break;
		case ENOLCK:
			/*! メモリ不足 */
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Cannot allocate memory. errcode=%d,%d,%d\n",
				sv_errno, 0, (FILEID + __LINE__));
			break;
		case EINVAL:
			/* 引数不正 */
			/*! 内部エラー */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d", sv_errno, (FILEID + __LINE__));

			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Internal error occurred. errcode=%s\n",
				err_string);
			break;
		default:
			/*! その他 */
			snprintf(err_string, sizeof(err_string),
				"%d,%d,%d", sv_errno, __LINE__, FILEID);

			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n",
				err_string);
			break;
		}
		close(clu_fd);
		return (-1);
	}

	/*! ******************************************************/
	/* ioctlコマンド発行準備                                 */
	/*! ******************************************************/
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
				"KALVxxxx-E hvrcluster: Cannot allocate memory. errcode=%d,%d,%d\n",
				sv_errno, 0, (FILEID + __LINE__));
			break;
/*P1021358 begin*/
		case ENOENT:
			/*! /dev/hvrctlが存在しない */
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Hitachi Volume Replication Driver was not loaded.\n");
			break;
/*P1021358 end*/
		default:
			/*! その他のエラー */
			snprintf(err_string, sizeof(err_string),
				"%d,%d,%d", sv_errno, __LINE__, FILEID);
			
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n",
				err_string);
			break;
		}
		close(clu_fd);
		return (-1);
	}

	/* ioctlを発行し、HVRのクラスタの状態を取得する */
	status_arg.type = TYPE_CLU_STATUS;
	rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_CLUSTER_STATUS, &status_arg);
	if (rc != 0) {
		sv_errno = errno;
		/* ioctl失敗で終了 */
		switch (sv_errno) {
		case EINVAL:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d", sv_errno, (FILEID + __LINE__));
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Internal error occurred. errcode=%s\n",
				err_string);
			break;
		default:
			/*! その他エラー */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d", sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n",
				err_string);
			break;
		}
		close(devfd);
		close(clu_fd);
		return (-1);
	}
	if (status_arg.rc != RC_SUCCESS) {
		snprintf(err_string, sizeof(err_string),
			 "%d,%d,%d", status_arg.rc, __LINE__, FILEID);
		fprintf(stderr, 
			"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n" ,
			err_string);

		close(devfd);
		close(clu_fd);
		return (-1);
	}

	/* 接続先ホスト名の昇順に並び替える */
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		to_array = &(status_arg.hostinfo[i].host[0]);
		qsort(to_array, HVR_MAX_HOSTS,
			sizeof(struct hvr_clu_status_arg_ent),
			hvr_cmd_hostto_name_cmp);
	}
	/* 接続元ホスト名の昇順に並び替える */
	from_array = &(status_arg.hostinfo[0]);
	qsort(from_array, HVR_MAX_HOSTS,
		sizeof(struct hvr_clu_status_arg_part),
		hvr_cmd_hostfrom_name_cmp);

	/* クラスタ情報を保存する領域を確保 */
	head_clus = NULL;
	tail_clus = NULL;
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		new_clus = (clu_status_t *)malloc(sizeof(clu_status_t));
		if (new_clus == NULL) {
			/* 確保に失敗 */
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Cannot allocate memory. errcode=%d,%ld,%d\n" ,
				ENOMEM, sizeof(clu_status_t), (FILEID + __LINE__));

			/* 既に確保している分を解放する */
			rc = clu_status_free(head_clus);
			close(devfd);
			close(clu_fd);
			return (-1);
		}

		/* 確保した領域の初期化 */
		memset(new_clus, 0, sizeof(clu_status_t));

		/* new_clusをリストの最後に追加 */
		if (head_clus == NULL) {
			head_clus = new_clus;
			tail_clus = new_clus;
		} else {
			tail_clus->next = new_clus;
			new_clus->next = NULL;
			tail_clus = new_clus;
		}
	}

	/* ioctlで取得した情報をリストへ格納 */
	new_clus = head_clus;

	/* クラスタの状態を取得する */
	rc = get_clustatus_by_code(status_arg.clst_stat,
				   new_clus->clu_status);
	/* clu_statusの最大長を取得する */
	len = strlen(new_clus->clu_status);
	if (len > max_len.clu_status) {
		max_len.clu_status = len;
	}
	for (i = 0; i < HVR_MAX_HOSTS; i++) {

		for (j = 0; j < HVR_MAX_HOSTS; j++) {
			if (status_arg.hostinfo[i].host_from[0] == '\0') {
				continue;
			}
			strncpy(new_clus->host_from[j],
				status_arg.hostinfo[i].host_from,
				HVR_MAX_HOSTNAME);
			len = strlen(new_clus->host_from[j]);
			if (len > max_len.host_from) {
				max_len.host_from = len;
			}

			strncpy(new_clus->host_to[j],
				status_arg.hostinfo[i].host[j].host_to,
				HVR_MAX_HOSTNAME);

			len = strlen(new_clus->host_to[j]);
			if (len > max_len.host_to) {
				max_len.host_to = len;
			}

			/* ホスト間の接続状態を取得する */
			rc = get_connection_by_code(
				status_arg.hostinfo[i].host[j].stat,
				new_clus->host_connect[j]);
		}
		/* 線形リストの次をポイントさせる */
		new_clus = new_clus->next;
	}

	/* クラスタの状態を出力する */
	rc = print_status(flag, max_len.clu_status,
			  max_len.host_from, max_len.host_to,
			  head_clus);

	/* 確保したリストを解放する */
	rc = clu_status_free(head_clus);

	/* /dev/hvrctlをクローズする */
	close(devfd);

	/* コマンドのロック解放 */
	close(clu_fd);
	return (rc);
}

/*# *******************************************************************
print_status関数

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
 クラスタの接続状態を表示する

**********************************************************************/
int print_status(
	int flag,
	int max_clu_status_len,		/* i : cluster_statusの最大表示領域 */
	int max_host_from_len,		/* i : 接続元ホスト名の最大表示領域 */
	int max_host_to_len,		/* i : 接続先ホスト名の最大表示領域 */
	clu_status_t *head_clus)	/* i : 表示情報を格納している構造体の
					 *     チェーンの先頭
					 */
{
	int	i;			/* ループ用カウンタ */
	int	len;			/* 表示領域の長さの判定用   */
	int	rc;			/* print_cluster()の返り値  */
	clu_status_t	*cur_clus;	/* 表示情報格納用構造体     */


	rc = 0;
	/* ヘッダの表示 */
	if ((flag & LH_MASK) == LH_MASK) {
		len = strlen(H_CLU_STATUS);
		if (len > max_clu_status_len) {
			max_clu_status_len = len;
		}
		printf("%s ", H_CLU_STATUS);
		for (i = max_clu_status_len - len; i > 0; i--) {
			putchar(' ');
		}

		len = strlen(H_HOST_FROM);
		if (len > max_host_from_len) {
			max_host_from_len = len;
		}
		printf("%s ", H_HOST_FROM);
		for (i = max_host_from_len - len; i > 0; i--) {
			putchar(' ');
		}

		len = strlen(H_HOST_TO);
		if (len > max_host_to_len) {
			max_host_to_len = len;
		}
		printf("%s ", H_HOST_TO);
		for (i = max_host_to_len - len; i > 0; i--) {
			putchar(' ');
		}

		printf("%s\n", H_CONNECTION);
	}

	/* クラスタの状態を表示 */
	printf("%s\n", head_clus->clu_status);

	/* 指定されたオプションに一致する擬似デバイスの情報を表示 */
	for (cur_clus = head_clus; cur_clus != NULL;
		cur_clus = cur_clus->next) {
		/* 擬似デバイスの情報を表示する */
		rc = print_cluster(cur_clus, max_clu_status_len,
				   max_host_from_len, max_host_to_len);
	}

	return (rc);
}

/*# *******************************************************************
print_cluster関数

返り値
 0 :		正常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 クラスタの状態情報を表示する。

**********************************************************************/
int print_cluster(
	clu_status_t *cur_clus,	/* i : 表示情報を格納している構造体 */
	int max_clu_status_len,	/* i : クラスタの状態の最大表示領域 */
	int max_host_from_len,	/* i : 接続元ホストの最大表示領域 */
	int max_host_to_len)	/* i : 接続先ホストの最大表示領域 */
{
	int i;			/* ループ用カウンタ */
	int j;			/* ループ用カウンタ */
	int len;		/* 文字列長格納用 */


	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		/* 接続元ホストが空の場合、次を処理する */
		if (cur_clus->host_from[i][0] == '\0') {
			continue;
		}
		/* 接続先ホストが空の場合、次を処理する */
		if (cur_clus->host_to[i][0] == '\0') {
			continue;
		}
		/* 接続元ホスト、接続先ホスト、接続状態を出力する */
		for (j = max_clu_status_len + 1; j > 0; j--) {
			putchar(' ');
		}
		printf("%s ", cur_clus->host_from[i]);
		len = strlen(cur_clus->host_from[i]);
		for (j = max_host_from_len - len; j > 0; j--) {
			putchar(' ');
		}
		printf("%s ", cur_clus->host_to[i]);
		len = strlen(cur_clus->host_to[i]);
		for (j = max_host_to_len - len; j > 0; j--) {
			putchar(' ');
		}
		printf("%s\n", cur_clus->host_connect[i]);
	}

	return (0);
}

/*# *******************************************************************
get_clustatus_by_code関数

返り値
 0 :		正常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 コード番号からクラスタのstatusの文字列を取得する。

**********************************************************************/
int get_clustatus_by_code(
	int clustatus_code,	/* i : statusのコード番号 */
	char *string)		/* o : statusを表す文字列 */
{


	switch (clustatus_code) {
	case HVR_CLST_STAT_STOP:
		strncpy(string, HVR_STR_STOP,
			CLUSTATUS_SIZE);
		break;
	case HVR_CLST_STAT_CONNECTING:
		strncpy(string, HVR_STR_CONNECTING,
			CLUSTATUS_SIZE);
		break;
	case HVR_CLST_STAT_READY:
		strncpy(string, HVR_STR_READY,
			CLUSTATUS_SIZE);
		break;
	case HVR_CLST_STAT_READY_E:
		strncpy(string, HVR_STR_READY_E,
			CLUSTATUS_SIZE);
		break;
/*P1021411 begin*/
	case HVR_CLST_STAT_READY_S:
		strncpy(string, HVR_STR_READY_S,
			CLUSTATUS_SIZE);
		break;
/*P1021411 end*/
	case HVR_CLST_STAT_ERROR:
		strncpy(string, HVR_STR_ERROR,
			CLUSTATUS_SIZE);
		break;
	case HVR_CLST_STAT_NONE:
	default:
		strncpy(string, H_STR_HYPHEN,
			CLUSTATUS_SIZE);
		break;
	}

	return (0);
}

/*# *******************************************************************
get_connection_by_code関数

返り値
 0 :		正常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 コード番号からconnectionの文字列を取得する。

**********************************************************************/
int get_connection_by_code(
	int connection_code,	/* i : connectionのコード番号 */
	char *string)		/* o : connectionを表す文字列 */
{


	switch (connection_code) {
	case HVR_CON_STAT_DISCONNECTED:
		strncpy(string, HVR_STR_DISCONNECTED,
			CONNECT_SIZE);
		break;
	case HVR_CON_STAT_CONNECTING:
		strncpy(string, HVR_STR_CONNECTING,
			CONNECT_SIZE);
		break;
	case HVR_CLST_STAT_READY:
		strncpy(string, HVR_STR_READY,
			CONNECT_SIZE);
		break;
	case HVR_CON_STAT_ERROR:
		strncpy(string, HVR_STR_ERROR,
			CONNECT_SIZE);
		break;
	case HVR_CON_STAT_UNKNOWN:
		strncpy(string, HVR_STR_UNKNOWN,
			CONNECT_SIZE);
		break;
	case HVR_CON_STAT_NONE:
	default:
		strncpy(string, H_STR_HYPHEN,
			CONNECT_SIZE);
		break;
	}

	return (0);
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
 clu_status_t型構造体からなるリスト用領域を開放する。

**********************************************************************/
int clu_status_free(
	clu_status_t *head_clus)	/* i : 解放する領域の先頭リスト */
{
	clu_status_t	*new_clus;


	while (head_clus != NULL) {
		new_clus = head_clus;
		head_clus = new_clus->next;
		free(new_clus);
	}

	return (0);
}
