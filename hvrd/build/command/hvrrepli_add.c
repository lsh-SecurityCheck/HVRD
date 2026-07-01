/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <syslog.h>		/*P1010118*/

#include "hvr_macros.h"
#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"	/*P1010118*/
#include "hvr_ioctl.h"

#define FILEID	HVR_FILEID_REPLI_ADD

void usage_add(void);
int add_main(char *host_name, char *alias_name, 
	char *r_name, int flag);	/*P1020316*/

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
void usage_add(void)
{

	/* hvrrepliコマンドaddオペレーションの使用方法を
	 * 標準エラー出力(メッセージカタログ使用)に出力する
	 * Usage: hvrrepli -o add
	 */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrrepli -o add -l host:volX -r hvrR [-y]\n"
		);
//	hvr_cmd_emsg(CMD_NAME_HSDREPLI,
//		HVR_MSGID_REPLI_MID2814,
//		HVR_MSGSTR_REPLI_MID2814,
//		HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
//		HVR_CMD_MSG_SYSLOG_PUT_NO, 
//		LOG_INFO);
		                     /* syslogへ出力しない */
	
	return;
}


/*# *******************************************************************
add    オペレーション処理入り口

戻り値
 0  :	正常終了
 -1 :	異常終了
 
ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
 hvrrepliコマンドのmain()より呼び出される
 add   に関連する引数のチェックが主な処理

**********************************************************************/
int repli_add(
	int argc,		/* i : 引数の数 */
	char *argv[])		/* i : 引数の文字列のセット */
{
	extern	int	optind; 	/* getopt用		     */
	extern	int	opterr; 	/* getopt用		     */
	extern	char	*optarg;	/* getopt用		     */
	int	old_opterr;		/* getopt用		     */
	int	c;			/* 引数解析用		     */
	int	err_flag;		/* 引数解析用		     */
	int	flag; 		/* host:volX指定有無判定用   *//*P1020316*/
	char	*l_name;		/* host:volXの値格納	     */
	char	*r_name;		/* hvrR名		     */
	int	rc;			/* 返り値 */
	char	host_name[HVR_MAX_HOSTNAME + 1]; /* ホスト名称       */
	char	alias_name[HVR_MAX_ALIASNAME + 1];   /* ボリュームのエイリアス   */


	l_name = NULL;
	r_name = NULL;
	flag  = 0;		/*P1020316*/
	err_flag = 0;
	memset(host_name, 0, sizeof(host_name));
	memset(alias_name,  0, sizeof(alias_name));

	old_opterr = opterr;	/* 退避する */
	opterr = 0; 		/* getopt()のエラーメッセージ出力を抑止する。 */

	while ((c = getopt(argc, argv, "o:l:r:y")) != -1) {
		switch (c) {
		/* host:volXの取得 */
		case 'l':
			if ((flag & L_MASK) == L_MASK) {	/*P1020316*/
				err_flag = 1;
			}
			l_name = optarg;
			flag |= L_MASK;						/*P1020316*/
			break;

		/* hvrR名の取得 */
		case 'r':
			if ((flag & R_MASK) == R_MASK) {	/*P1020316*/
				err_flag = 1;
			}
			r_name = optarg;
			flag |= R_MASK;						/*P1020316*/
			break;

		/* 実行確認プロンプト表示オプション */
		case 'y':
			if ((flag & Y_MASK) == Y_MASK) {	/*P1020316*/
				err_flag = 1;
			}
			flag |= Y_MASK;						/*P1020316*/
			break;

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
		hvr_cmd_emsg(CMD_NAME_HVRREPLI,		/*P1010118*/
			HVR_MSGID_REPLI_ESYNTAX,	/*P1010118*/
			HVR_MSGSTR_REPLI_ESYNTAX,	/*P1010118*/
			HVR_CMD_MSG_PUT_STDERR,		/*P1010118*/
			HVR_CMD_MSG_SYSLOG_PUT_YES,	/*P1010118*/
			LOG_ERR);			/*P1010118*/
		/* usageを表示(usage_add()関数呼び出し) */
		usage_add();
		return (-1);
	}

	/* -l、-r指定有無のチェック */
	if (((flag & L_MASK) == 0) ||		/*P1020316*/
	    ((flag & R_MASK) == 0)) {		/*P1020316*/
		/* 必須オペランドなし */
		hvr_cmd_emsg(CMD_NAME_HVRREPLI,		/*P1010118*/
			HVR_MSGID_REPLI_ESYNTAX,	/*P1010118*/
			HVR_MSGSTR_REPLI_ESYNTAX,	/*P1010118*/
			HVR_CMD_MSG_PUT_STDERR,		/*P1010118*/
			HVR_CMD_MSG_SYSLOG_PUT_YES,	/*P1010118*/
			LOG_ERR);			/*P1010118*/
		/* usageを表示(usage_add()関数呼び出し) */
		usage_add();
		return (-1);
	}

	/*
	 * ':'で区切られている
	 *   ホスト名とエイリアスに分離
	 */
	rc = hvr_repli_cmd_separate_host_alias(
		l_name, host_name, alias_name);

	if (rc != 0) {
		if (rc == 2) {
			usage_add();
		}
		return (-1);
	}

	/* レプリケーション用擬似デバイス名の形式チェック */
	rc = hvr_check_repli_name(r_name);

	if (rc != 0) {
		/*! レプリケーション用擬似デバイス名の形式不正 */
		fprintf(stderr, 
			"KALVxxxx-E hvrrepli: Invalid device name format is specified for hvrR.\n"
			);
//		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_RREPLI_MID2984,
//			HVR_MSGSTR_RREPLI_MID2984,
//			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
//			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
//			                  /* syslogへLOG_ERRで出力 */
		return (-1);
	}

	/* ホスト名の形式が誤っている場合、メッセージを出力する */	/*P1010590*/
	rc = hvr_check_host_format(host_name);				/*P1010590*/
	if (rc != 0) {							/*P1010590*/
		fprintf(stderr,						/*P1010590*/
			"KALVxxxx-E hvrrepli: Specified hostname in host:volX is invalid.\n"	/*P1010590*/
			);						/*P1010590*/
		return (-1);						/*P1010590*/
	}								/*P1010590*/

	/* エイリアスの形式が誤っている場合、メッセージを出力する */	/*P1010591*/
	rc = hvr_check_alias_format(alias_name);			/*P1010591*/
	if (rc != 0) {							/*P1010591*/
		fprintf(stderr,						/*P1010591*/
			"KALVxxxx-E hvrrepli: Specified aliasname in host:volX is invalid.\n"	/*P1010591*/
			);						/*P1010591*/
		return (-1);						/*P1010591*/
	}								/*P1010591*/

	/* add処理のメイン関数を呼ぶ */
	rc = add_main(host_name, alias_name, r_name, 
			 flag);	/*P1020316*/

	return (rc);
}

/*# *******************************************************************
add オペレーションメイン関数

戻り値
 0 : 正常終了
 -1 : 異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 repli_add()より呼び出される。

**********************************************************************/
int add_main(
	char *host_name,	/* i : ホスト名称 		     */
	char *alias_name,	/* i : ボリュームのエイリアス	     */
	char *r_name,		/* i : hvrR名			     */
	int flag)		/* i : 指定された引数のフラグ           *//*P1020316*/
{
	int	rc;		/* 返り値 */
	char	reply[HVR_REPLI_INPUTBUFSZ]; /*! y/n確認用 */
	int	devfd;		/*! デバイスファイル排他操作用fd */
	int	slen;		/*! 文字列長		  */
	int	do_retry;	/* リトライ要否のフラグ */
	int	sv_errno;	/* errno退避領域 */
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
		/* エラーメッセージ可変文字編集バッファ */

	/*! デバイスのアクセス制御情報構造体 */
	/*! add要求用構造体 */
	struct hvr_repli_add_arg	add_arg;

	rc = 0;
	do_retry = 0;

	/*! ***************************************** */
	/* -y無しのときの、コマンド続行可否の確認     */
	/*! ***************************************** */

	if ((flag & Y_MASK) == 0) {		/*P1020316*/
		/* 指定無しの場合、確認メッセージを出力する */
		fprintf(stdout, 
		"KALVxxxx-Q hvrrepli: Contents of specified volume will be destroyed. Are you sure?[y/n] ");  /*P0000011*/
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

	/*! ****		  ***/
	/* コマンド同時実行抑止     */
	/*! ****		  ***/
	/* HVRDでは、コマンド同時実行抑止をEC2間で制御する。*/
	/* EC2間で制御するためには、実行抑止をカーネル内で実施する。*/
	/* ユーザ空間でEC2間で実行しているコマンドの実行抑止できないため、*/
	/* そのため、ユーザ空間でコマンド実行抑止の処理を実装しない。*/

//	/* ユーザからのシグナルを無視 */
//	hvr_cmd_set_user_signal_to_ignore();

	/* 擬似デバイスへのボリュームの追加処理を行う */
	do {
		memset(&add_arg, 0, sizeof(struct hvr_repli_add_arg));
		add_arg.type = TYPE_VOL_ADD;
		strncpy(add_arg.host_name, 
			host_name, sizeof(add_arg.host_name));
		strncpy(add_arg.alias_name, 
			alias_name, sizeof(add_arg.alias_name));
		strncpy(add_arg.repli_name, 
			r_name, sizeof(add_arg.repli_name));

		rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_REPLI_ADD, &add_arg);

		/* hvrRがopen中でなければ、リトライしない */
		if ((rc != 0) || (add_arg.rc != RC_BUSY)) {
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
			          sv_errno,
			          (FILEID + __LINE__));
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

	if (add_arg.rc != RC_SUCCESS) {
	/* add失敗 */
/*P1010601 begin*/
		switch (add_arg.rc) {
		case RC_ENOENT_HOST:
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Specified hostname in host:volX is invalid.\n");
			break;
		case RC_ENOENT_VOL:					/*P1010602*/
			fprintf(stderr,					/*P1010602*/
				"KALVxxxx-E hvrrepli: Specified host:volX is invalid.\n"); /*P1010602*/
			break;						/*P1010602*/
		case RC_ENOENT_RPL:					/*P1010607*/
			/*@ 存在しないデバイス名が指定された		  P1010607*/
			fprintf(stderr,					/*P1010607*/
				"KALVxxxx-E hvrrepli: Specified replication pseudo device does not exist.\n"); /*P1010607*/
			break;						/*P1010607*/
/*P1020712 begin */
		case RC_BLOCKADE_RPL:
			/* 指定した擬似デバイスは閉塞しています*/
			fprintf(stderr,	
				"KALVxxxx-E hvrrepli: Specified replication pseudo device is blockaded.\n");
			break;
/*P1020970 begin*/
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
		case RC_HOST_DISCONNECT:
			/* 処理中に相手ホストが切り離された */
			fprintf(stderr, "KALVxxxx-E hvrrepli: The remote host was disconnected during processing.\n");
			break;
		case RC_AR_OFFLINE:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Specified device is offline.\n");
			break;
		case RC_AR_EUPDATE:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Could not update replication management area.\n");
			break;
		case RC_AR_REPLI:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Specified host:volX already belongs to another replication pseudo device.\n");
			break;
		case RC_AR_DISABLE:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Specified host:volX is not enabled.\n");
			break;
		case RC_AR_VOLNUM:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Maximum alias count reached for the replication pseudo device.\n");
			break;
		case RC_AR_SIZE:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Sizes of specified host:volX are not equal.\n");
			break;
		case RC_VOL_TYPE:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Alias type of specified host:volX are not match.\n");
			break;
		case RC_PART_NUM:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Specified aliases have inconsistent partition numbers.\n");
			break;
		case RC_PART_SIZE:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Specified aliases have different partition size.\n");
			break;						
		case RC_PART_OFFSET:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Specified aliases have different partition start offset.\n");
			break;			
		case RC_INVALID_TYPE:
		case RC_DSM_ERR:
		case RC_ERROR:
/*P1020970 end*/
/*P1020712 end */
/*P1020878 begin */
		case RC_MNG_OFFSET:
			/* 指定した2volの管理領域の開始位置が不一致です */
			fprintf(stderr,	
				"KALVxxxx-E hvrrepli: Could not create a replication pseudo device because of management area offset mismatch.\n");
			break;
/*P1020878 end */
		default:
			snprintf(err_string, sizeof(err_string),
			         "%d,%d,%d",
			          add_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n" ,
				err_string);
/*P1010601 end */
//		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID2908,
//			HVR_MSGSTR_REPLI_MID2908,
//			HVR_CMD_MSG_PUT_STDERR,
//			HVR_CMD_MSG_SYSLOG_PUT_YES,
//			LOG_ERR,
//			err_string);

			break;						/*P1010601*/
		}							/*P1010601*/
		/* デバイスファイル操作用fdのclose */
		close(devfd);
		return (-1);
	}

	/* デバイスファイル操作用fdのclose */
	close(devfd);
	return (rc);
}
