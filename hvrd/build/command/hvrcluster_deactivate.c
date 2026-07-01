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

#define FILEID	HVR_FILEID_CLU_DEACTIVATE

void usage_deactivate(void);
int deactivate_main(void);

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
void usage_deactivate(void)
{


	/* hvrclusterコマンドdeactivateオペレーションの使用方法を
	 * 標準エラー出力(メッセージカタログ使用)に出力する
	 * Usage: hvrcluster -o deactivate
	 */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrcluster -o deactivate\n"
		);
	return;
}

/*# ********************************************************************
deactivate オペレーション処理

返り値
  0 : 正常終了
 -1 : 異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 hvrclusterコマンドのmain()より呼び出される
 deactivateに関連する引数のチェックと構成処理を呼び出す

**********************************************************************/
int clu_deactivate(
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


	err_flag = 0;
	rc = 0;

	old_opterr = opterr;
	/* opterrに0を設定し、getopt()のメッセージを抑止する */
	opterr = 0;

	/* コマンドの引数解析 */
	while ((c = getopt(argc, argv, "o:")) != -1) {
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
	if (err_flag != 0 || optind < argc) {
		hvr_cmd_emsg(CMD_NAME_HVRCLUSTER,
			HVR_MSGID_CLUSTER_ESYNTAX,
			HVR_MSGSTR_CLUSTER_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_YES,
			LOG_ERR);
		usage_deactivate();
		return (-1);
	}

	/* クラスターをdeactivateする処理を呼び出す */
	rc = deactivate_main();
	return (rc);
}

/*# ******************************************************************
deactivate オペレーションメイン関数

返り値
  0 :		正常終了
 -1 :		異常終了

ロック
 必須条件:	無し
 確保解放:	hvrcluster
 確保のみ:	無し
 解放のみ:	無し

特記事項
 clu_deactivate()より呼び出される

**********************************************************************/
int deactivate_main(void)
{
	int rc;			/*! 関数のリターンコード格納用 */
	int sv_errno;		/*! errnoの格納用 */
	int clu_fd;		/*! hvrcluster用fd */
	int devfd;		/*! /dev/hvrctl用fd */
	char err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字編集バッファ */
	struct hvr_clu_activate_arg deact_arg;


	rc = 0;
	sv_errno = 0;
	memset(&deact_arg, 0, sizeof(deact_arg));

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

	/* ioctlを発行し、HVRのクラスタを非活性化する */
	deact_arg.type = TYPE_DEACTIVATE;
	rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_CLUSTER_DEACTIVATE, &deact_arg);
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
	if (deact_arg.rc != RC_SUCCESS) {
		snprintf(err_string, sizeof(err_string),
			 "%d,%d,%d", deact_arg.rc, __LINE__, FILEID);
		fprintf(stderr, 
			"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n" ,
			err_string);

		close(devfd);
		close(clu_fd);
		return (-1);
	}

	/* /dev/hvrctlをクローズする */
	close(devfd);

	/* コマンドのロック解放 */
	close(clu_fd);
	return (0);
}
