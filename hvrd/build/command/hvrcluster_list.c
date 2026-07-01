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
#include "hvr_clu_param.h"
#include "hvr_ioctl.h"

#define FILEID	HVR_FILEID_CLU_LIST

void usage_list(void);
int list_main(int flag);
int print_host_conf(int flag, int max_host_name_len,
	int max_ip_addr_len,				/*P1010121*/
	int max_udp_port_len, int max_tcp_srcport_len,	/*P1010121*/
	int max_tcp_dstport_len,			/*P1020690*/
	clu_conf_t *head_clus);
int clu_list_free(clu_conf_t *head_clus);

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
void usage_list(void)
{


	/* hvrclusterコマンドlistオペレーションの使用方法を
	 * 標準エラー出力(メッセージカタログ使用)に出力する
	 * Usage: hvrcluster -o {list | ls} [-H]
	 */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrcluster -o {list | ls} [-H]\n"
		);
	return;
}

/*# ********************************************************************
list オペレーション処理

返り値
  0 :		正常終了
 -1 :		異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 hvrclusterコマンドのmain()より呼び出される
 listに関連する引数のチェックと構成処理を呼び出す

**********************************************************************/
int clu_list(
	int argc,		/*! i : 引数の数 */
	char *argv[])		/*! i : 引数の文字列のセット */
{
	extern int optind;	/*! getopt用 */
	extern int opterr;	/*! getopt用 */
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
		usage_list();
		return (-1);
	}

	/* クラスターをlistを表示する処理を呼び出す */
	rc = list_main(flag);
	return (rc);
}

/*# ******************************************************************
list オペレーションメイン関数

返り値
  0 :		正常終了
 -1 :		異常終了

ロック
 必須条件:	無し
 確保解放:	hvrcluster
 確保のみ:	無し
 解放のみ:	無し

特記事項
 clu_list()より呼び出される

**********************************************************************/
int list_main(
	int flag)		/*! i : 指定された引数のフラグ */
{
	int rc;			/*! 関数のリターンコード格納用 */
	int i;			/*! ループカウント用 */
	int len;		/*! 表示領域の長さ格納用 */
	int sv_errno;		/*! errnoの格納用 */
	int clu_fd;		/*! hvrcluster用fd */
	int devfd;		/*! /dev/hvrctl用fd */
	clu_conf_t *head_clus;	/*! 表示する情報のリストの先頭 */
	clu_conf_t *new_clus;	/*! 新規に追加するディスク */
	clu_conf_t *tail_clus;	/*! 表示する情報のリストの最後 */
	cfmax_len_t max_len;	/*! 文字列最大長格納用 */
	char err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字編集バッファ */
	struct hvr_clu_list_arg		list_arg;


	rc = 0;
	len = 0;
	sv_errno = 0;

	memset(&list_arg, 0, sizeof(list_arg));
	memset(&max_len, 0, sizeof(cfmax_len_t));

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

	/* ioctlを発行し、HVRクラスタを構成するホストの定義情報を取得する */
	list_arg.type = TYPE_CLU_LIST;
	rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_CLUSTER_LIST, &list_arg);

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

	if (list_arg.rc != RC_SUCCESS) {
		/* ioctlがエラー終了 */
		switch (list_arg.rc) {
		case RC_ENOSUP:
			/* activateオペレーションが一度も実行されていない場合はエラー終了 */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d", list_arg.rc, (FILEID + __LINE__));
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Host configuration definition file not loaded. errcode=%s\n",
				err_string);
			break;
		default:
			/*! その他エラー */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d", list_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n" ,
				err_string);
			break;
		}
		close(devfd);
		close(clu_fd);
		return (-1);
	}

	/* ホスト名を昇順に並び替える */
	qsort(&(list_arg.hostconf[0]), HVR_MAX_HOSTS,
		sizeof(struct hvr_clu_list_arg_conf),
		hvr_cmd_clu_list_hostname_cmp);

	/* ホスト定義情報を保存する領域を確保 */
	head_clus = NULL;
	tail_clus = NULL;
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		new_clus = (clu_conf_t *)malloc(sizeof(clu_conf_t));
		if (new_clus == NULL) {
			/* 確保に失敗 */
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Cannot allocate memory. errcode=%d,%ld,%d\n" ,
				ENOMEM, sizeof(clu_conf_t), (FILEID + __LINE__));

			/* 既に確保している分を解放する */
			rc = clu_list_free(head_clus);
			close(devfd);
			close(clu_fd);
			return (-1);
		}

		/* 確保した領域の初期化 */
		memset(new_clus, 0, sizeof(clu_conf_t));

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
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (list_arg.hostconf[i].host_name[0] == '\0') {
			continue;
		}
		/* host_nameに値を格納、最大長の更新 */
		strncpy(new_clus->host_name,
			list_arg.hostconf[i].host_name,
			sizeof(new_clus->host_name));

		len = strlen(new_clus->host_name);
		if (len > max_len.host_name) {
			max_len.host_name = len;
		}

/*P1010121 begin */
/*P1020690 begin */
		/* ha_mon_nameに値を格納、最大長の更新 */
		if (list_arg.hostconf[i].ha_mon_name[0] != '\0') {
			strncpy(new_clus->ha_mon_name,
				list_arg.hostconf[i].ha_mon_name,
				sizeof(new_clus->ha_mon_name));
		} else {
			/*! ha_mon_nameが未定義の場合はハイフンを格納 */
			strncpy(new_clus->ha_mon_name,
				H_STR_HYPHEN,
				sizeof(new_clus->ha_mon_name));
		}
		len = strlen(new_clus->ha_mon_name);
		if (len > max_len.ha_mon_name) {
			max_len.ha_mon_name = len;
		}
/*P1020690 end */
/*P1010121 end */

		/* ip_addrに値を格納、最大長の更新 */
		if (list_arg.hostconf[i].ip_addr[0] != '\0') {
			strncpy(new_clus->ip_addr,
				list_arg.hostconf[i].ip_addr,
				sizeof(new_clus->ip_addr));
		} else {
			/*! ip_addrが未定義の場合はハイフンを格納 */
			strncpy(new_clus->ip_addr,
				H_STR_HYPHEN,
				sizeof(new_clus->ip_addr));
		}
		
		len = strlen(new_clus->ip_addr);
		if (len > max_len.ip_addr) {
			max_len.ip_addr = len;
		}

/*P1010121 begin */
		/* udp_portを格納、最大長の更新 */
		if (list_arg.hostconf[i].udp_port != -1) {
			snprintf(new_clus->udp_port,
				 sizeof(new_clus->udp_port),
				 "%d", list_arg.hostconf[i].udp_port);
		} else {
			/*! udp_portが未定義の場合はハイフンを格納 */
			strncpy(new_clus->udp_port,
				H_STR_HYPHEN,
				sizeof(new_clus->udp_port));
		}
		len = strlen(new_clus->udp_port);
		if (len > max_len.udp_port) {
			max_len.udp_port = len;
		}

		/* tcp_srcportを格納、最大長の更新 */
		if (list_arg.hostconf[i].tcp_srcport != -1) {
			snprintf(new_clus->tcp_srcport,
				 sizeof(new_clus->tcp_srcport),
				 "%d", list_arg.hostconf[i].tcp_srcport);
		} else {
			/*! tcp_srcportが未定義の場合はハイフンを格納 */
			strncpy(new_clus->tcp_srcport,
				H_STR_HYPHEN,
				sizeof(new_clus->tcp_srcport));
		}

		len = strlen(new_clus->tcp_srcport);
		if (len > max_len.tcp_srcport) {
			max_len.tcp_srcport = len;
		}

		/* tcp_dstportを格納 */
		if (list_arg.hostconf[i].tcp_dstport != -1) {
			snprintf(new_clus->tcp_dstport,
				 sizeof(new_clus->tcp_dstport),
				 "%d", list_arg.hostconf[i].tcp_dstport);
		} else {
			/*! tcp_dstportが未定義の場合はハイフンを格納 */
			strncpy(new_clus->tcp_dstport,
				H_STR_HYPHEN,
				sizeof(new_clus->tcp_dstport));
		}
/*P1010121 end */
		/* 線形リストの次をポイントさせる */
		new_clus = new_clus->next;
	}

	/* ホストの定義情報を出力する */
	rc = print_host_conf(flag, max_len.host_name,
			     max_len.ip_addr,
			     max_len.udp_port,			/*P1010121*/
			     max_len.tcp_srcport,		/*P1010121*/
			     max_len.tcp_dstport,		/*P1020690*/
			     head_clus);

	/* クラスタ全体の定義情報を出力する */			/*P1010478*/
	/* print_host_confが1ホストも状態を表示しなかった場合は   P1010478
	 * クラスタ全体のオプションも出力しない			  P1010478
	 */							/*P1010478*/
	if (rc != 0) {						/*P1010478*/
		printf("\n");
		printf("%s\n", HVR_STR_OPTIONS);		/*P1010478*/
		printf("%s/%s:%d\n", HVR_STR_CLUSTER,
			HVR_CLU_PARAM_CLUSTER_ACT_TIMEOUT,
			list_arg.cluster_activate_timeout);
		
		printf("%s/%s:%d\n", HVR_STR_CLUSTER,
			HVR_CLU_PARAM_CLUSTER_DEACT_TIMEOUT,
			list_arg.cluster_deactivate_timeout);

		printf("%s/%s:%d\n", HVR_STR_CLUSTER,		    /*P1021253*/
			HVR_CLU_PARAM_CLUSTER_RECONNECT_TIMEOUT,    /*P1021253*/
			list_arg.cluster_reconnect_timeout);	    /*P1021253*/
		
		/* hab_online_tcp_timeoutパラメータは非公開のため表示しない	  P1021083
		 * カーネル空間で独自トレースに値を出力する	  P1021083
		 */						/*P1021083*/
	}							/*P1010478*/
	
	/* 確保したリストを解放する */
	rc = clu_list_free(head_clus);

	/* /dev/hvrctlをクローズする */
	close(devfd);

	/* コマンドのロック解放 */
	close(clu_fd);
	return (rc);
}

/*# *******************************************************************
print_host_conf関数

返り値
 状態を表示したホスト数					  P1010478

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 クラスタの接続状態を表示する

**********************************************************************/
int print_host_conf(
	int flag,			/* i : オプション情報 */
	int max_host_name_len,		/* i : nameの最大長 */
	int max_ip_addr_len,		/* i : ip_addrの最大長 */
	int max_udp_port_len,		/* i : udp_portの最大長 *//*P1010121*/
	int max_tcp_srcport_len,	/* i : tcp_srcportの最大長 *//*P1010121*/
	int max_tcp_dstport_len,	/* i : tcp_dstportの最大長 *//*P1020690*/
	clu_conf_t *head_clus)		/* i : 表示情報を格納している構造体の
					 *     チェーンの先頭
					 */
{
	int	i;			/* ループ用カウンタ */
	int	len;			/* 表示領域の長さの判定用 */
	clu_conf_t	*cur_clus;	/* 表示情報格納用構造体 */
	int	count;			/* 表示したホスト数 */	/*P1010478*/


	count = 0;
	
	/* ヘッダの表示 */
	if ((flag & LH_MASK) == LH_MASK) {
		/* 各項目のヘッダの長さを求め、値の最大長より
		 * ヘッダの方が長い場合、最大長を更新する
		 */
		len = strlen(H_HOST_NAME);
		if (len > max_host_name_len) {
			max_host_name_len = len;
		}
		/* 最大長分、空白を出力する */
		printf("%s ", H_HOST_NAME);
		for (i = max_host_name_len - len; i > 0; i--) {
			putchar(' ');
		}

		len = strlen(H_IP_ADDR);
		if (len > max_ip_addr_len) {
			max_ip_addr_len = len;
		}
		printf("%s ", H_IP_ADDR);
		for (i = max_ip_addr_len - len; i > 0; i--) {
			putchar(' ');
		}

		len = strlen(H_UDP_PORT);			/*P1010121*/
		if (len > max_udp_port_len) {			/*P1010121*/
			max_udp_port_len = len;			/*P1010121*/
		}
		printf("%s ", H_UDP_PORT);			/*P1010121*/
		for (i = max_udp_port_len - len; i > 0; i--) {	/*P1010121*/
			putchar(' ');
		}

		len = strlen(H_TCP_SRCPORT);			/*P1010121*/
		if (len > max_tcp_srcport_len) {		/*P1010121*/
			max_tcp_srcport_len = len;		/*P1010121*/
		}
		printf("%s ", H_TCP_SRCPORT);			/*P1010121*/
		for (i = max_tcp_srcport_len - len; i > 0; i--) { /*P1010121*/
			putchar(' ');
		}

/*P1020690 begin */
		len = strlen(H_TCP_DSTPORT);
		if (len > max_tcp_dstport_len) {
			max_tcp_dstport_len = len;
		}
		printf("%s ", H_TCP_DSTPORT);			/*P1010121*/
		for (i = max_tcp_dstport_len - len; i > 0; i--) {
			putchar(' ');
		}

		printf("%s\n", H_HA_MON_NAME);
/*P1020690 end */
	}

	/* 指定されたオプションに一致する擬似デバイスの情報を表示 */
	for (cur_clus = head_clus; cur_clus != NULL;
		cur_clus = cur_clus->next) {
		/* host_nameが未設定の場合、次のホストを出力する */
		if (cur_clus->host_name[0] == '\0') {
			continue;
		}
		
		count = count + 1;
		
		/* nameを出力 */
		printf("%s ", cur_clus->host_name);
		len = strlen(cur_clus->host_name);
		for (i = max_host_name_len - len; i > 0; i--) {
			putchar(' ');
		}

		/* ip_addrを出力 */
		printf("%s ", cur_clus->ip_addr);
		len = strlen(cur_clus->ip_addr);
		for (i = max_ip_addr_len - len; i > 0; i--) {
			putchar(' ');
		}

		/* udp_portを出力 */				/*P1010121*/
		printf("%s ", cur_clus->udp_port);		/*P1010121*/
		len = strlen(cur_clus->udp_port);		/*P1010121*/
		for (i = max_udp_port_len - len; i > 0; i--) {	/*P1010121*/
			putchar(' ');
		}

		/* tcp_srcportを出力 */				/*P1010121*/
		printf("%s ", cur_clus->tcp_srcport);		/*P1010121*/
		len = strlen(cur_clus->tcp_srcport);		/*P1010121*/
		for (i = max_tcp_srcport_len - len; i > 0; i--) { /*P1010121*/
			putchar(' ');
		}
		/* tcp_dstportを出力 */				/*P1010121*/
/*P1020690 begin */
		printf("%s ", cur_clus->tcp_dstport);		/*P1010121*/
		len = strlen(cur_clus->tcp_dstport);
		for (i = max_tcp_dstport_len - len; i > 0; i--) {
			putchar(' ');
		}

		/* ha_mon_nameを出力 */
		printf("%s\n", cur_clus->ha_mon_name);
/*P1020690 end */
	}
	return (count);						/*P1010478*/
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
 clu_conf_t型構造体からなるリスト用領域を開放する。

**********************************************************************/
int clu_list_free(
	clu_conf_t *head_clus)	/* i : 解放する領域の先頭リスト */
{
	clu_conf_t *new_clus;


	while (head_clus != NULL) {
		new_clus = head_clus;
		head_clus = new_clus->next;
		free(new_clus);
	}

	return (0);
}
