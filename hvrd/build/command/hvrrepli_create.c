/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <syslog.h>		/*P1010118*/
//#include <hsyslog.h>

#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"	/*P1010118*/
#include "hvr_ioctl.h"


#define FILEID  HVR_FILEID_REPLI_CREATE

void usage_create(void);
int create_main(char *r_name, char host_name[][HVR_MAX_HOSTNAME + 1],  /*P1020852*/
		char alias_name[][HVR_MAX_ALIASNAME + 1], int l_flag); /*P1020852*/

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
void usage_create(void)
{

	/* hvrrepliコマンドcreateオペレーションの使用方法を
	 * 標準エラー出力(メッセージカタログ使用)に出力する
	 * Usage: hvrrepli -o create
	 */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrrepli -o create -r hvrR -l host1:volX1[,host2:volX2]\n"
		);					/*P1020852 P1020858*/
//	hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//		HVR_MSGID_REPLI_MID2810,
//		HVR_MSGSTR_REPLI_MID2810,
//		HSDRVL_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
//		HSDRVL_CMD_MSG_SYSLOG_PUT_NO,
//		LOG_INFO);
//		                     /* syslogへ出力しない */
	return;
}


/*# ********************************************************************
create オペレーション処理入り口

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
 createに関連する引数のチェックが主な処理

**********************************************************************/
int repli_create(
	int argc,		/* i : 引数の数 */
	char *argv[])		/* i : 引数の文字列のセット */
{
	extern	int	optind; 	/* getopt用                           */
	extern	int	opterr; 	/* getopt用                           */
	extern	char	*optarg;	/* getopt用                           */
	int	old_opterr;		/* getopt用                           */
	int	c;			/* 引数解析用                         */
	int	err_flag;		/* 引数解析用                         */
	int	l_flag; 		/* 引数解析用(ボリューム名用)         */
	int	flag; 		/* フラグの判定用       *//*P1020316*/
	/* ホスト名称(2ボリューム指定化に伴い配列) P1020852*/
	char	host_name[HVR_RPL_MAX_DEV][HVR_MAX_HOSTNAME + 1];   /*P1020852*/
	/* エイリアス名称(2ボリューム指定化に伴い配列) P1020852*/
	char	alias_name[HVR_RPL_MAX_DEV][HVR_MAX_ALIASNAME + 1]; /*P1020852*/
	char	*lname_arg;		/* ボリューム名称                     */
	char	*lnames;	/* ボリューム名称(-l指定値分割用)     P1020852*/
	/* ホスト名:エイリアス名(host:volX) P1020852*/
	char	l_name[HVR_RPL_MAX_DEV][HVR_MAX_HOST_ALIASNAME+1];  /*P1020852*/
	char	*r_name;		/* 擬似デバイス名                     */
	char	*wkp;			/* ワークポインタ             P1020852*/
	char	*wkp1;			/* ワークポインタ             P1020852*/
	int	i;			/* ワーク変数                 P1020852*/
	int	rc;


	lname_arg  = NULL;
	r_name	   = NULL;
	err_flag   = 0;
	l_flag	   = 0;
	flag	   = 0;		/*P1020316*/
	for (i = 0; i < HVR_RPL_MAX_DEV; i++) {			/*P1020859*/
		memset(host_name[i], 0, (HVR_MAX_HOSTNAME+1));	/*P1020859*/
		memset(alias_name[i], 0, (HVR_MAX_ALIASNAME+1)); /*P1020859*/
		memset(l_name[i], 0, (HVR_MAX_HOST_ALIASNAME+1)); /*P1020852 P1020859*/
	}							/*P1020859*/

	old_opterr = opterr;	/* 退避する */
	opterr = 0; 		/* getopt()のエラーメッセージ出力を抑止する。 */

	/* コマンドのオプション解析 */
	while ((c = getopt(argc, argv, "o:l:r:")) != -1) {
	/* オプション指定がなくなるまでgetopt()で解析する */
		switch (c) {
		case 'l':	/* ボリューム名の取得 */
			if ((flag & L_MASK) == L_MASK) {	/*P1020316*/
				/* -lオペランド指定数オーバー */
				err_flag = 1;
			}
			lname_arg = optarg;
			l_flag = 1;
			flag |= L_MASK;						/*P1020316*/
			break;
		case 'r':	/* レプリケーション用擬似デバイス名の取得 */
			if ((flag & R_MASK) == R_MASK) {	/*P1020316*/
				err_flag = 1;
			}
			r_name = optarg;
			flag |= R_MASK;						/*P1020316*/
			break;
		case 'o':
			break;
		default:
			err_flag = 1;
			break;
		}
	}

	opterr = old_opterr; /* 回復 */

	/* 不正なオプションを指定した場合、エラーにする。 */
	if ((err_flag != 0) || (optind < argc)) {
		hvr_cmd_emsg(CMD_NAME_HVRREPLI,		/*P1010118*/
			HVR_MSGID_REPLI_ESYNTAX,	/*P1010118*/
			HVR_MSGSTR_REPLI_ESYNTAX,	/*P1010118*/
			HVR_CMD_MSG_PUT_STDERR,		/*P1010118*/
			HVR_CMD_MSG_SYSLOG_PUT_YES,	/*P1010118*/
			LOG_ERR);			/*P1010118*/
		usage_create();
		return (-1);
	}

	/* -l,-r引数が省略されたかを判定（省略はエラーにする）
	 * シンタックスエラーなら終了
	 */
	if (((flag & L_MASK) == 0) || ((flag & R_MASK) == 0)) {	/*P1020316*/
		/*! 引数不正 */
		hvr_cmd_emsg(CMD_NAME_HVRREPLI,		/*P1010118*/
			HVR_MSGID_REPLI_ESYNTAX,	/*P1010118*/
			HVR_MSGSTR_REPLI_ESYNTAX,	/*P1010118*/
			HVR_CMD_MSG_PUT_STDERR,		/*P1010118*/
			HVR_CMD_MSG_SYSLOG_PUT_YES,	/*P1010118*/
			LOG_ERR);			/*P1010118*/
		usage_create();
		return (-1);
	}

/*P1020852 begin */
	/*
	 * ','で区切られている
	 *   ホスト名:エイリアス名(host:volX)を分離
	 */
	lnames = lname_arg;	/* 解析文字列の先頭アドレスを設定 */
	if (lnames[0] == ',') {	/*! 先頭がカンマならエラー */
		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_ESYNTAX,
			HVR_MSGSTR_REPLI_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_YES,
			LOG_ERR);
			                  /* syslogへLOG_ERRで出力 */
		usage_create();
		return (-1);
	}
	i = strlen(lnames);
	if (lnames[i - 1] == ',') {	/*! 最後がカンマならエラー */
		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_ESYNTAX,
			HVR_MSGSTR_REPLI_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_YES,
			LOG_ERR);
			                  /* syslogへLOG_ERRで出力 */
		usage_create();
		return (-1);
	}
	wkp = strstr(lnames, ",");	/*! 区切り文字の位置を求める */
	if (wkp != NULL) {
		i = wkp - lnames;	/*! 先頭の文字列の長さを求める */
		wkp1 = strstr(wkp + 1, ","); /* 区切り記号が２個以上あるか? */
		if (wkp1 != NULL ) {
			/* 2個以上の場合、エラー */
			hvr_cmd_emsg(CMD_NAME_HVRREPLI,
				HVR_MSGID_REPLI_ESYNTAX,
				HVR_MSGSTR_REPLI_ESYNTAX,
				HVR_CMD_MSG_PUT_STDERR,
				HVR_CMD_MSG_SYSLOG_PUT_YES,
				LOG_ERR);
				                  /* syslogへLOG_ERRで出力 */
			usage_create();
			return (-1);
		}
	}
	if (i <= HVR_MAX_HOST_ALIASNAME) {
		/*! 文字列長が不正でない */
		/*! 長さ０は先頭が,でないことをチェック済みなのでチェック不要 */
		strncpy(l_name[0], lnames, i);
		l_name[0][i] = '\0';
	} else {	/*! host:volXの長さが不正 */
		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_ESYNTAX,
			HVR_MSGSTR_REPLI_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_YES,
			LOG_ERR);
			                  /* syslogへLOG_ERRで出力 */
		usage_create();					/*P1020857*/
		return (-1);
	}
	if (wkp == NULL) {
		/*! 2個目のhost:volXの指定がない */
		i = 0;
		l_name[1][i] = '\0';
	} else {
		/*! 2個目のhost:volXの切り出し */
		wkp++;	/* ,を飛ばして次の文字列の先頭をポイントする */
		i = strlen(wkp);
		if (i <= HVR_MAX_HOST_ALIASNAME) {
			/*! 2個目のhost:volXの長さが不正でない */
			/*! 長さ0は最後が,でないことをチェック済みなので */
			/*! チェック不要 */
			strncpy(l_name[1], wkp, i);
			l_name[1][i] = '\0';
		} else {
			/*! 2個目のhost:volXの長さが不正である */
			hvr_cmd_emsg(CMD_NAME_HVRREPLI,
				HVR_MSGID_REPLI_ESYNTAX,
				HVR_MSGSTR_REPLI_ESYNTAX,
				HVR_CMD_MSG_PUT_STDERR,
				HVR_CMD_MSG_SYSLOG_PUT_YES,
				LOG_ERR);
				                  /* syslogへLOG_ERRで出力 */
			usage_create();				/*P1020857*/
			return (-1);
		}
	}
	if (strlen(l_name[1]) != 0) {
		l_flag = 2;
	}
/*P1020852 end */

	/*
	 * ':'で区切られている
	 *   ホスト名とボリューム名に分離
	 */
	/* ホスト名:ボリューム名(host:volX)の指定数分実行 P1020852*/
	for (i = 0; i < l_flag; i++) {				/*P1020852*/
		rc = hvr_repli_cmd_separate_host_alias(
			l_name[i], host_name[i], alias_name[i]); /*P1020852*/

		if (rc != 0) {
			if (rc == 2) {
				usage_create();
			}
			return (-1);
		}
	}							/*P1020852*/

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

	/* ホスト名とエイリアス名の形式チェック P1020852*/
	/* ホスト名:エイリアス名(host:volX)の指定数分実行 P1020852*/
	for (i = 0; i < l_flag; i++) {				/*P1020852*/
		/* ホスト名の形式が誤っている場合、メッセージを出力する */	/*P1010587*/
		rc = hvr_check_host_format(host_name[i]);			/*P1010587 P1020852*/
		if (rc != 0) {							/*P1010587*/
			fprintf(stderr,						/*P1010587*/
				"KALVxxxx-E hvrrepli: Specified hostname in host:volX is invalid.\n"	/*P1010587*/
				);						/*P1010587*/
			return (-1);						/*P1010587*/
		}								/*P1010587*/

		/* エイリアスの形式が誤っている場合、メッセージを出力する */	/*P1010588*/
		rc = hvr_check_alias_format(alias_name[i]);			/*P1010588 P1020852*/
		if (rc != 0) {							/*P1010588*/
			fprintf(stderr,						/*P1010588*/
				"KALVxxxx-E hvrrepli: Specified aliasname in host:volX is invalid.\n"	/*P1010588*/
				);						/*P1010588*/
			return (-1);						/*P1010588*/
		}								/*P1010588*/
	}							/*P1020852*/

/*P1020852 begin */
	/* 2ボリューム指定時、ホスト名とエイリアス名の重複チェック*/
	if (l_flag == 2) {
		/* ホスト名の重複チェック */
		rc = strncmp(host_name[0], host_name[1], (HVR_MAX_HOSTNAME + 1));

		if (rc == 0) {
			fprintf(stderr,
				"KALVxxxx-E hvrepli: Could not create a replication pseudo device because of same hostname.\n"
				);
			return (-1);
		}

		/* エイリアス名の重複チェック */
		rc = strncmp(alias_name[0], alias_name[1], (HVR_MAX_ALIASNAME + 1));

		if (rc == 0) {
			fprintf(stderr,
				"KALVxxxx-E hvrepli: Could not create a replication pseudo device because of same aliasname.\n"
				);
			return (-1);
		}
	}
/*P1020852 end */

	rc = create_main(r_name, host_name, 
			 alias_name, l_flag);
	return (rc);
}

/*# ******************************************************************
create オペレーションメイン関数

戻り値
 0  : 正常終了
 -1 : 異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
 repli_create()より呼び出される

**********************************************************************/
int create_main(
	char *r_name,		/* i : 擬似デバイス名のポインタ */
	char host_name[][HVR_MAX_HOSTNAME + 1],   /* i : ホスト名の配列 P1020852*/
	char alias_name[][HVR_MAX_ALIASNAME + 1], /* i : エイリアス名の配列 P1020852*/
	int l_flag)		/* i : LU名数 */
{
	int	rc;
	int	devfd;			/* FileDescripter    */
	int	sv_errno;
	struct	hvr_repli_create_arg create_arg;
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
		/* エラーメッセージ可変文字編集バッファ */
	int	do_retry;		/* リトライ要否のフラグ*/


	rc = 0;
	do_retry = 0;


	/*! ******************************************************/
	/* ioctlコマンド発行準備                                 */
	/*! ******************************************************/
	/* /dev/hvrctlファイルをopenする */
	devfd = open(HVR_DRVCTL_IFDEV_PATH, O_RDONLY);
	if (devfd == -1) {
		sv_errno = errno;
		switch (sv_errno) {
		case ENOMEM:
			/* メモリ不足 */
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Cannot allocate memory. errcode=%d,%d,%d\n",
				sv_errno, 0, (FILEID + __LINE__));
//			hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//				HVR_MSGID_REPLI_MID2962,
//				HVR_MSGSTR_REPLI_MID2962,
//				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
//				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
//				sv_errno, 0, (FILEID + __LINE__));
//				                  /* syslogへLOG_ERRで出力 */
			break;
/*P1021358 begin*/
		case ENOENT:
			/*! /dev/hvrctlが存在しない */
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Hitachi Volume Replication Driver was not loaded.\n");
			break;
/*P1021358 end*/
		default:
			/*! その他のエラー */
			snprintf(err_string, sizeof(err_string),
				"%d,%d,%d",
				sv_errno, __LINE__, FILEID);

			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n",
				err_string);
//			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
//				HVR_MSGID_REPLI_MID2990,
//				HVR_MSGSTR_REPLI_MID2990,
//				HVR_CMD_MSG_PUT_STDERR,
//				HVR_CMD_MSG_SYSLOG_PUT_YES,
//				LOG_ERR,
//				err_string);
			break;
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

//	/* シグナルをハンドル */
//	hvr_cmd_set_user_signal_to_ignore();

	/* ioctl(HVR_REPLI_CREATE)を発行する */
	do {
		memset(&create_arg, 0, sizeof(struct hvr_repli_create_arg));
		create_arg.type = TYPE_CREATE;
		strncpy(create_arg.repli_name, r_name, 
			sizeof(create_arg.repli_name));
		strncpy(create_arg.host_name, host_name[0], /*P1020852*/
			sizeof(create_arg.host_name));
		strncpy(create_arg.devname0, alias_name[0], /*P1020852*/
			sizeof(create_arg.devname0));
/*P1020852 begin */
		strncpy(create_arg.host_name1, host_name[1],
			sizeof(create_arg.host_name1));
		strncpy(create_arg.devname1, alias_name[1],
			sizeof(create_arg.devname1));
/*P1020852 end */
		create_arg.vol_num = l_flag;
		create_arg.next_valid = 0;
		rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_REPLI_CREATE, &create_arg);

		/* ボリュームがopen中でなければリトライしない */
		if ((rc != 0) || (create_arg.rc != RC_BUSY)) {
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
				"KALVxxxx-E hvrrepli: Internal error occurred. errcode=%s\n",
				err_string);
//			hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//				HVR_MSGID_REPLI_MID2908,
//				HVR_MSGSTR_REPLI_MID2908,
//				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
//				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
//				err_string);      /* syslogへLOG_ERRで出力 */
			break;
		default:
			/*! その他エラー */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n",
				err_string);
//			hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//				HVR_MSGID_REPLI_MID2990,
//				HVR_MSGSTR_REPLI_MID2990,
//				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
//				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
//				err_string);      /* syslogへLOG_ERRで出力 */
			break;
			}
		close(devfd);
		return (-1);
	}
	if (create_arg.rc != RC_SUCCESS) {
	/* create失敗 */
/*P1010598 begin */
		if (create_arg.rc == RC_ENOENT_HOST) {
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Specified hostname in host:volX is invalid.\n");
/*P1020970 begin*/
		} else if (create_arg.rc == RC_CLST_STATUS) {
			fprintf(stderr, "KALVxxxx-E hvrrepli: Cluster status is not ready.\n");
		} else if (create_arg.rc == RC_CONN_NOT_READY) {
			fprintf(stderr, "KALVxxxx-E hvrrepli: Network connection is not ready.\n"); /*P1021165*/
		} else if (create_arg.rc == RC_ENOENT_VOL) {						/*P1010599*/
			fprintf(stderr,									/*P1010599*/
				"KALVxxxx-E hvrrepli: Specified host:volX is invalid.\n");		/*P1010599*/
		} else if (create_arg.rc == RC_CR_REPLI_EXIST) {					/*P1010625*/
			fprintf(stderr,									/*P1010625*/
				"KALVxxxx-E hvrrepli: Specified replication pseudo device already exist.\n"); /*P1010625*/
		} else if (create_arg.rc == RC_CR_REPLI_VOL) {						/*P1010664*/
			fprintf(stderr,									/*P1010664*/
				"KALVxxxx-E hvrrepli: Specified host:volX already exist.\n");		/*P1010664*/
/*P1020866 begin */
		} else if (create_arg.rc == RC_VOL_TYPE) {
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Could not create a replication pseudo device because of volume type unmatch.\n"); /*P1020871*/
/*P1020878 begin */
		} else if (create_arg.rc == RC_MNG_OFFSET) {
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Could not create a replication pseudo device because of management area offset mismatch.\n");
/*P1020878 end */
		} else if (create_arg.rc == RC_CR_SIZE) {							/*P1020874*/
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Could not create a replication pseudo device because of volume size unmatch.\n"); /*P1020871*/
		} else if (create_arg.rc == RC_PART_NUM) {
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Could not create a replication pseudo device because of partition number unmatch.\n"); /*P1020871*/
		} else if (create_arg.rc == RC_PART_SIZE) {
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Could not create a replication pseudo device because of partition size unmatch.\n"); /*P1020871*/
/*P1020866 end */
/*P1020872 begin */
		} else if (create_arg.rc == RC_CR_EUPDATE) {
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Could not update replication management area.\n");

		} else if (create_arg.rc == RC_PART_NUM) {
			/* 2vol create時に指定されたエイリアスのパーティション番号が一致しない */
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Specified aliases have inconsistent partition numbers.\n");
		} else if (create_arg.rc == RC_PART_SIZE) {
			/* 2vol create時に指定されたエイリアスのサイズが異なる */
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Specified aliases have different partition size.\n");
		} else if (create_arg.rc == RC_PART_OFFSET) {
			/* 2vol create時に指定されたエイリアスの開始位置が異なる */
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Specified aliases have different partition start offset.\n");
		} else if (create_arg.rc == RC_CR_DISABLE) {
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Specified volume is not enabled.\n");
/*P1020872 end */
/*P1020894 begin*/
		} else if (create_arg.rc == RC_CR_UNCFG_ERR) {
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Create operation failed. Please unconfigure the replication pseudo device and then try again. \n"); /*P1021349*/
/*P1020894 end*/
		} else {
			/*RC_INVALID_TYPE*/
			/*RC_ERROR*/
			/*RC_DSM_ERR*/
			/*RC_ENOENT*/
/*P1020970 end*/
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				create_arg.rc, __LINE__, FILEID);
		
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n",
				err_string);
		}
/*P1010598 end */
//		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID2908,
//			HVR_MSGSTR_REPLI_MID2908,
//			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
//			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
//			err_string);      /* syslogへLOG_ERRで出力 */
		close(devfd);
		return (-1);
	}

	/* レプリケーション用擬似デバイスが追加されるまで待つ */
//	rc = hvr_cmd_statwait_device(
//		 r_name,
//		 REPLI_STATWAIT_MODE_ADD);

//	if (rc != 0) {
		/* レプリケーション用擬似デバイスの追加待ち合わせが
		 * タイムアウトした場合は、エラーメッセージを出力し、
		 * 返り値に－１を設定する。
		 */
//		fprintf(stderr, 
//			"KALVxxxx-E hvrrepli: The command has timed out.\n"
//			);
//		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID2918,
//			HVR_MSGSTR_REPLI_MID2918,
//			HVR_CMD_MSG_PUT_STDERR, /*! stderrへ出力 */
//			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
//			                  /*! syslogへLOG_ERRで出力 */

//		close(devfd);
//		return (-1);
//	}

	close(devfd);
	return (0);
}
