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
#include "hvr_cmd_msg.h"
#include "hvr_ioctl.h"


#define FILEID	HVR_FILEID_REPLI_DISABLE

int disable_main(char *host_name, char *vol_name, int flag);	/*P1020316*/
void usage_disable(void);

/*# ****************************************************************************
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
*******************************************************************************/
void usage_disable(void)
{

	/* hvrrepliコマンドdisableオペレーションの使用方法を
	 * 標準エラー出力(メッセージカタログ使用)に出力する
	 * Usage: hvrrepli -o disable
	 */
	fprintf(stderr, 
	"KALVxxxx-I Usage: hvrrepli -o disable -l host:volX [-y]\n"
		);
//	hvr_cmd_emsg(CMD_NAME_HSDREPLI,
//		HVR_MSGID_REPLI_MID2806,
//		HVR_MSGSTR_REPLI_MID2806,
//		HVR_CMD_MSG_PUT_STDERR,
//		HVR_CMD_MSG_SYSLOG_PUT_NO,
//		LOG_INFO);

	return;
}


/*# ****************************************************************************
disableオペレーション処理入り口

返り値
  0 :		正常終了
 -1 :		異常終了
 
ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
 hvrrepliコマンドのmain()より呼び出される
 disableに関連する引数のチェックし、disable_mainを呼ぶ。
*******************************************************************************/
int repli_disable(
	int argc,		/* i  : 引数の個数		*/
	char *argv[])		/* i  : 引数の配列		*/
{
	extern	int	optind; 	/*! getopt用		  */
	extern	int	opterr;		/*! getopt用		  */
	extern	char	*optarg;	/*! getopt用		  */
	int	c;			/*! 引数解析用		  */
	int	err_flag;		/*! エラー有無判定	  */
	int	flag;			/*! フラグの判定用 *//*P1020316*/
	char	*lname; 		/*! host:volXの値格納	  */
	int	rc;			/*! 返り値		  */
	int	old_opterr;		/*! 元のopterr変数	  */
	char	host_name[HVR_MAX_HOSTNAME + 1]; /* ホスト名称    */
	char	alias_name[HVR_MAX_ALIASNAME + 1];   /* ボリュームのエイリアス   */

	/* 初期化処理 */
	lname = NULL;
	flag = 0;		/*P1020316*/
	err_flag = 0;
	memset(host_name, 0, sizeof(host_name));
	memset(alias_name,  0, sizeof(alias_name));

	/* opterrを保存 */
	old_opterr = opterr;

	/* opterrに0を設定し、getopt()のメッセージを抑止する */
	opterr = 0;

	while ((c = getopt(argc, argv, "o:l:yc")) != -1) {
		switch (c) {
		/* host:volXの取得 */
		case 'l':
			if ((flag & L_MASK) == L_MASK) {	/*P1020316*/
				err_flag = 1;
			}
			lname = optarg;
			flag |= L_MASK;						/*P1020316*/
			break;

		/* 実行確認プロンプト表示オプション */
		case 'y':
			if ((flag & Y_MASK) == Y_MASK) {	/*P1020316*/
				err_flag = 1;
			}
			flag |= Y_MASK;						/*P1020316*/
			break;

		/* 領域初期化オプション */
//		case 'c':
//			if ((flag & C_MASK) == C_MASK) {	/*P1020316*/
//				err_flag = 1;
//			}
//			flag |= C_MASK;						/*P1020316*/
//			break;

		/* -oは、上位のmain関数の延長でチェックしているため
		   ここでは何もしない */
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
	if ((err_flag != 0) ||
	    (optind < argc)) {
		/* 引数不正 */
		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_ESYNTAX,
			HVR_MSGSTR_REPLI_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_YES,
			LOG_ERR);
		/* usageを表示(usage_disable()関数呼び出し) */
		usage_disable();
		return (-1);
	}

	/* -l指定有無のチェック */
	if ((flag & L_MASK) == 0) {		/*P1020316*/
		/* 必須オペランドなし */
		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_ESYNTAX,
			HVR_MSGSTR_REPLI_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_YES,
			LOG_ERR);
		/* usageを表示(usage_disable()関数呼び出し) */
		usage_disable();
		return (-1);
	}

	/*
	 * ':'で区切られている
	 *   ホスト名とボリューム名に分離
	 */
	rc = hvr_repli_cmd_separate_host_alias(
		lname, host_name, alias_name);

	if (rc != 0) {
		if (rc == 2) {
			usage_disable();
		}
		return (-1);
	}

	/* ホスト名の形式が誤っている場合、メッセージを出力する */	/*P1010585*/
	rc = hvr_check_host_format(host_name);				/*P1010585*/
	if (rc != 0) {							/*P1010585*/
		fprintf(stderr,						/*P1010585*/
			"KALVxxxx-E hvrrepli: Specified hostname in host:volX is invalid.\n"	/*P1010585*/
			);						/*P1010585*/
		return (-1);						/*P1010585*/
	}								/*P1010585*/

	/* エイリアスの形式が誤っている場合、メッセージを出力する */	/*P1010586*/
	rc = hvr_check_alias_format(alias_name);			/*P1010586*/
	if (rc != 0) {							/*P1010586*/
		fprintf(stderr,						/*P1010586*/
			"KALVxxxx-E hvrrepli: Specified aliasname in host:volX is invalid.\n"	/*P1010586*/
			);						/*P1010586*/
		return (-1);						/*P1010586*/
	}								/*P1010586*/

	/* disable処理実行 */
	rc = disable_main(host_name, alias_name, flag);	/*P1020316*/

	return (rc);
}


/*# ****************************************************************************
disable オペレーションメイン関数

返り値
  0 :		正常終了
 -1 :		異常終了
 
ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
「hvrrepli -o disable」処理のメインルーチン
 repli_disable()より呼び出される
*******************************************************************************/
int disable_main(
	char	*host_name,	/* i : ホスト名のポインタ	*/
	char	*alias_name,	/* i : ボリュームのエイリアス	*/
	int	flag)		/* i : 実行確認プロンプト有無	*//*P1020316*/
{
	int	rc;		/*! 返り値 */
	int	devfd;		/*! デバイスファイル排他操作用fd */
	int	slen;		/*! 文字列長		  */
	int	sv_errno;	/*! errno退避用 */
	int	do_retry;	/*! リトライ要否のフラグ*/
	char	reply[HVR_REPLI_INPUTBUFSZ]; /*! y/n確認用 */
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字バッファ */

	/*! デバイスのアクセス制御情報構造体 */
	/*! disable要求用構造体 */
	struct hvr_repli_enable_arg	disable_arg;

	rc = 0;
	do_retry = 0;

	/*! ***************************************** */
	/* -y無しのときの、コマンド続行可否の確認     */
	/*! ***************************************** */

	if ((flag & Y_MASK) == 0) {		/*P1020316*/
		/* 指定無しの場合、確認メッセージを出力する */
		fprintf(stdout, 
		"KALVxxxx-Q hvrrepli: Contents of specified volume will be destroyed. Are you sure?[y/n] ");
//		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID4800,
//			HVR_MSGSTR_REPLI_MID4800,
//			HVR_CMD_MSG_PUT_STDOUT,
//			HVR_CMD_MSG_SYSLOG_PUT_NO,
//			LOG_INFO);

		fflush(stdout);
		fgets(reply, HVR_REPLI_INPUTBUFSZ, stdin);
		slen = strlen(reply);
		/* y以外が投入された場合や、複数文字が投入された場合、
		 * 実行せずと判断し、終了する
		 */
		if ((slen != 2) || (reply[0] != 'y')) {
			/*! 処理中断 */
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
				"KALVxxxx-E hvrrepli: Cannot allocate memory. errcode=%d,%d,%d\n" ,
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
			/* open失敗 */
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

//	/* ユーザからのシグナルを無視 */
//	hvr_cmd_set_user_signal_to_ignore();

	/* 無効化実行！ */
	do {
		memset(&disable_arg, 0, 
			sizeof(struct hvr_repli_enable_arg));
		strncpy(disable_arg.host_name, 
			host_name, 
			sizeof(disable_arg.host_name));
		strncpy(disable_arg.alias_name, 
			alias_name, 
			sizeof(disable_arg.alias_name));

		disable_arg.type = TYPE_DISABLE;
		disable_arg.rc = 0;
		rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_REPLI_ENABLE,
			&disable_arg);
		
		/* open中でなければリトライしない */
		if ((rc != 0) || (disable_arg.rc != RC_BUSY)) {
			break;
		}

		/* リトライするか否か判定しウェイトする。 */
		do_retry = hvr_open_check_retry_controller(
		    &hvr_open_check_retry_count);
	} while (do_retry == 1);

	if (rc != 0) {
		sv_errno = errno;

		/* ioctl失敗で終了 */
		switch (sv_errno) {
		case EINVAL:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d",
				 sv_errno, (FILEID + __LINE__));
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
				 "%d,%d,%d",
				 sv_errno, __LINE__, FILEID);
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

	if ((disable_arg.rc != RC_SUCCESS) &&		/*P1020970*/
	    (disable_arg.rc != RC_ED_DISABLE)) {	/*P1020970*/
		/* disable失敗 */
/*P1010596 begin */
/*P1020970 begin*/
		switch (disable_arg.rc) {
		case RC_CLST_STATUS:
			/* クラスタがReady状態ではない*/
			fprintf(stderr, "KALVxxxx-E hvrrepli: Cluster status is not ready.\n");
			break;
		case RC_CONN_NOT_READY:
			/* 接続がReady状態ではない */
			fprintf(stderr, "KALVxxxx-E hvrrepli: Network connection is not ready.\n"); /*P1021165*/
			break;
		case RC_ENOMEM:
			/* メモリ確保に失敗 */
			fprintf(stderr, "KALVxxxx-E hvrrepli: Cannot allocate memory.\n");
			break;
		case RC_EIO:
			/* 管理領域へのIOに失敗 */
			fprintf(stderr, "KALVxxxx-E hvrrepli: Could not operate I/O to replication management area.\n");
			break;
		case RC_ENOENT_HOST:
			/* ホスト名不正 */
			fprintf(stderr, "KALVxxxx-E hvrrepli: Specified hostname in host:volX is invalid.\n");
			break;
		case RC_ENOENT_VOL:									/*P1010597*/
			/* 管理領域の読み込みに失敗 */							/*P1010597*/
			fprintf(stderr, "KALVxxxx-E hvrrepli: Specified host:volX is invalid.\n");	/*P1010597*/
			break;
		case RC_HOST_DISCONNECT:								/*P1020785*/
			/* 処理中に相手ホストが切り離された */						/*P1020785*/
			snprintf(err_string, sizeof(err_string),					/*P1020785*/
				 "%d,%d,%d",								/*P1020785*/
				  disable_arg.rc, __LINE__, FILEID);					/*P1020785*/
			fprintf(stderr, 								/*P1020785*/
				"KALVxxxx-E hvrrepli: The remote host was disconnected during processing. errcode=%s\n" ,/*P1020785*/
				err_string);								/*P1020785*/
			break;
		case RC_ED_REPLI:
			/* ボリュームは既にレプリケーション擬似デバイスに属している */
			fprintf(stderr, "KALVxxxx-E hvrrepli: Specified host:volX belongs to replication pseudo device.\n");
			break;
		case RC_PART_ENOENT:
			/* ボリューム上にパーティションが存在しない */
			fprintf(stderr, "KALVxxxx-E hvrrepli: Could not find a partition for replication management area.\n");
			break;
		case RC_INVALID_MRMNG:
			/* 管理領域の種類が一致しない */
			fprintf(stderr, "KALVxxxx-E hvrrepli: Replication management area is invalid.\n");
			break;
		/* 以下は内部矛盾のためすべてdefaultのエラーメッセージを出力する */
		case RC_ENOENT:
		case RC_INVALID_TYPE:
		case RC_DSM_ERR:
		case RC_ERROR:
		default:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  disable_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n" ,
				err_string);
			break;
		}
/*P1020970 end*/

/*P1010596 end */
//		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID2908,
//			HVR_MSGSTR_REPLI_MID2908,
//			HVR_CMD_MSG_PUT_STDERR,
//			HVR_CMD_MSG_SYSLOG_PUT_YES,
//			LOG_ERR,
//			err_string);

		/* デバイスファイル操作用fdのclose */
		close(devfd);
		return (-1);
	}

	/* デバイスファイル操作用fdのclose */
	close(devfd);
	return (rc);
}
