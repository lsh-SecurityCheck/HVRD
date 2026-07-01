/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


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
#include <nl_types.h>		/*P1010118*/
#include <syslog.h>		/*P1010118*/

/*P1021203 delete */

#include "hvr_macros.h"
#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"	/*P1010118*/
#include "hvr_clu_param.h"
#include "hvr_ioctl.h"

/*P1010525 delete */

#define FILEID	HVR_FILEID_CLU_ACTIVATE

void usage_activate(void);
int activate_main(void);					/*P1021458*//*P1021475*/

/*P1010525 delete */
/*P1021203 delete */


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
void usage_activate(void)
{


	/* hvrclusterコマンドactivateオペレーションの使用方法を
	 * 標準エラー出力(メッセージカタログ使用)に出力する
	 * Usage: hvrcluster -o activate
	 */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrcluster -o activate\n"	/*P1021458*//*P1021475*/
		);
	return;
}

/*# ********************************************************************
activate オペレーション処理

返り値
  0 :		正常終了
 -1 :		異常終了

ロック
 必須条件:	無し
 確保解放:	hvrcluster
 確保のみ:	無し
 解放のみ:	無し

特記事項
 hvrclusterコマンドのmain()より呼び出される
 activateに関連する引数のチェックと構成処理を呼び出す

**********************************************************************/
int clu_activate(
	int argc,		/*! i : 引数の数 */
	char *argv[])		/*! i : 引数の文字列のセット */
{
	extern int optind; 	/*! getopt用 */
	extern int opterr; 	/*! getopt用 */
	extern char *optarg;	/*! getopt用 */
	int old_opterr;		/*! getopt用 */
	int c;			/*! 引数解析用 */
	int err_flag;		/*! 引数解析用 */
	int rc;			/*! リターンコード格納用 */
/*P1021475 delete*/


	err_flag = 0;
	rc = 0;

	old_opterr = opterr;
	/* opterrに0を設定し、getopt()のメッセージを抑止する */
	opterr = 0;

	/* コマンドの引数解析 */
	while ((c = getopt(argc, argv, "o:")) != -1) {		/*P1021458*//*P1021475*/
		switch (c) {
		case 'o':
			break;
/*P1021475 delete*/
		default:
			err_flag = 1;
			break;
		}
	}

	opterr = old_opterr;

	/* シンタックスエラーなら終了 */
	if (err_flag != 0 || optind < argc) {
		hvr_cmd_emsg(CMD_NAME_HVRCLUSTER,	/*P1010118*/
			HVR_MSGID_CLUSTER_ESYNTAX,	/*P1010118*/
			HVR_MSGSTR_CLUSTER_ESYNTAX,	/*P1010118*/
			HVR_CMD_MSG_PUT_STDERR,		/*P1010118*/
			HVR_CMD_MSG_SYSLOG_PUT_YES,	/*P1010118*/
			LOG_ERR);			/*P1010118*/
		usage_activate();
		return (-1);
	}

	/* クラスターを活性化する処理を呼び出す */
	rc = activate_main();				/*P1021458*//*P1021475*/
	return (rc);
}

/*# ******************************************************************
activate オペレーションメイン関数

返り値
  0 :		正常終了
 -1 :		異常終了

ロック
 必須条件:	無し
 確保解放:	hvrcluster
 確保のみ:	無し
 解放のみ:	無し

特記事項
 clu_activate()より呼び出される

**********************************************************************/
int activate_main()					/*P1021458*//*P1021475*/
{
	int rc;			/*! 関数のリターンコード格納用 */
	int i;			/*! ループカウント用 */
	int sv_errno;		/*! errnoの格納用 */
	int clu_fd;		/*! hvrcluster用fd */
	int devfd;		/*! /dev/hvrctl用fd */
/*P1021203 delete */
	FILE *conffd;		/*! ホスト定義ファイルアクセス用 */
/*P1021203 delete */
	int valid_host_num;	/*! 有効なホスト定義を何行
				 *  読みとったかのカウンタ
				 */
/*P1021203 delete */
	char err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字
				 *  編集バッファ
				 */
	char host_name_self[HVR_MAX_HOSTNAME + 1];
				/* 自ホスト名 */
/*P1021203 delete */
	struct hvr_clu_activate_arg activate_arg;
/*P1021203 delete */
	
	
	rc = 0;
	sv_errno = 0;
	valid_host_num = 0;
/*P1021203 delete */
	
	memset(&activate_arg, 0, sizeof(activate_arg));
	memset(host_name_self, 0, sizeof(host_name_self));
/*P1010118 begin */
	/* ioctl用の構造体メンバを初期化する */
	/*! パラメータ定義の有無を判断するため、-1で初期化している */
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		activate_arg.hosts[i].udp_port = -1;		/*P1010121*/
		activate_arg.hosts[i].tcp_srcport = -1;		/*P1010121*/
		activate_arg.hosts[i].tcp_dstport = -1;		/*P1010121*/
	}
/*P1010118 end */

/*P1010525 begin */
	/*! ****************************************************/
	/* hvrhosts.confのOpen処理                             */
	/*! ****************************************************/
	conffd = hvr_open_hosts_conf_file(HVR_CLU_OPE_ACTIVATE);
	if (conffd == NULL) {
		return (-1); 
	}
/*P1010525 end */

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
				"%d,%d,%d",
				sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n",
				err_string);
			break;
		}
		fclose(conffd);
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
				 "%d,%d",
				  sv_errno, (FILEID + __LINE__));

			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Internal error occurred. errcode=%s\n",
				err_string);
			break;
		default:
			/*! その他 */
			snprintf(err_string, sizeof(err_string),
				"%d,%d,%d",
				sv_errno, __LINE__, FILEID);

			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n",
				err_string);
			break;
		}
		close(clu_fd);
		fclose(conffd);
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
				"%d,%d,%d",
				sv_errno, __LINE__, FILEID);

			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n",
				err_string);
			break;
		}
		close(clu_fd);
		fclose(conffd);
		return (-1);
	}

/*P1010525 begin */
	/*! ****************************************************/
	/* ホスト定義ファイル(hvrhosts.conf)の解析             */
	/*! ****************************************************/
	rc = hvr_parse_hosts_conf_file(conffd, &activate_arg,HVR_CLU_OPE_ACTIVATE);
	if (rc != 0) {
		close(devfd);
		close(clu_fd);
		fclose(conffd);
		return (-1); 
	}
/*P1010525 end */
/*P1021203 begin */
	/* ホスト定義ファイルの全ての定義解析が完了 */
	/* ホストごとに必須パラメータが指定されているか確認する */
	rc = hvr_check_required_param_in_hostdef(&activate_arg, &valid_host_num);
	if (rc != 0) {
		/* 必須パラメータが指定されていない、
		 * または自ホストの情報が定義されていない場合は
		 * エラー終了する
		 */
		close(devfd);
		close(clu_fd);
		fclose(conffd);
		return (-1);
	}
/*P1021203 end */
	
	activate_arg.type = TYPE_ACTIVATE;
	activate_arg.max_host_count = HVR_MAX_HOSTS;
	activate_arg.valid_host_count = valid_host_num;
/*P1021475 delete*/
	/* ioctlを発行し、HVRのクラスターを活性化する */
	rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_CLUSTER_ACTIVATE, &activate_arg);
	if (rc != 0) {
		sv_errno = errno;
		/* ioctl失敗で終了 */
		switch (sv_errno) {
		case EINVAL:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d",
				  sv_errno, (FILEID + __LINE__));
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Internal error occurred. errcode=%s\n",
				err_string);
			break;
		default:
			/*! その他エラー */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n",
				err_string);
			break;
		}
		close(devfd);
		close(clu_fd);
		fclose(conffd);
		return (-1);
	}
/*P1010670 begin*/
	switch (activate_arg.rc) {
	case RC_SUCCESS:
		break;
	case RC_ACTIVATION_ALREADY_ATTEMPT:
		fprintf(stderr, 
			"KALVxxxx-E hvrcluster: A prior activation attempt has been recorded.\n");
		close(devfd);
		close(clu_fd);
		fclose(conffd);
		return (-1);
/*P1021411 begin*/
	case RC_CLST_READY_S:					/*P1021436*/
		fprintf(stderr, 
			"KALVxxxx-W hvrcluster: Cluster status has been activated with Ready(S).\n");
		close(devfd);
		close(clu_fd);
		fclose(conffd);
		/* Ready(S)で起動、処理継続可能なため正常終了*/	/*P1021452*/
		return (0);					/*P1021452*/
/*P1021411 end*/
/*P1021449 begin*/
	case RC_TIMEDOUT:
		fprintf(stderr, 
			"KALVxxxx-E hvrcluster: Operation timed out.\n");
		close(devfd);
		close(clu_fd);
		fclose(conffd);
		return (-1);
/*P1021449 end*/
/*P1021473 begin*/
	case RC_ENOMEM:
		/* メモリ確保失敗 */
		fprintf(stderr,
			"KALVxxxx-E hvrcluster: Cannot allocate memory.\n");
		close(devfd);
		close(clu_fd);
		fclose(conffd);
		return (-1);
	case RC_CLU_COMM_ECONNECT:
		/* 通信先と接続ができなかった */
		fprintf(stderr,
			"KALVxxxx-E hvrcluster: Failed to connect to the remote host.\n");
		close(devfd);
		close(clu_fd);
		fclose(conffd);
		return (-1);
/*P1021473 end*/
/*P1021475 begin*/
	case RC_CLU_ACT_NOT_ALLOW_READY_S:
		fprintf(stderr, 
			"KALVxxxx-E hvrcluster: Cluster cannot be established because cluster state is already Ready.\n");
		close(devfd);
		close(clu_fd);
		fclose(conffd);
		return (-1);
/*P1021475 end*/
/*P1021464 begin*/
	case RC_EINTR:
		/*! シグナル割り込みで中断 */
		close(devfd);
		close(clu_fd);
		fclose(conffd);
		return (-1);
/*P1021464 end*/
	default:
/*P1010670 end*/
		snprintf(err_string, sizeof(err_string),
			 "%d,%d,%d",
			  activate_arg.rc, __LINE__, FILEID);
		fprintf(stderr, 
			"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n" ,
			err_string);

		close(devfd);
		close(clu_fd);
		fclose(conffd);
		return (-1);
	}

	/* /dev/hvrctlをクローズする */
	close(devfd);

	/* コマンドのロック解放 */
	close(clu_fd);

	/* ホスト定義ファイルをクローズする */
	fclose(conffd);
	return (0);
}

/*P1010525 delete */
/*P1021203 delete */
