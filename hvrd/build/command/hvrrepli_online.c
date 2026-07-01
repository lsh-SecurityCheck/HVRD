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

#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"	/*P1010118*/
#include "hvr_ioctl.h"

#define FILEID	HVR_FILEID_REPLI_ONLINE
/*P1021203 delete*/

int  online_main(char *r_name, char *p_name, int flag);	/*P1020316*/
void usage_online(void);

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
void usage_online(void)
{

	/* hvrrepliコマンドonlineオペレーションの使用方法を P14SLL94
	 * 標準エラー出力(メッセージカタログ使用)に出力する  P14SLL94
	 * Usage: hvrrepli -o online
	 */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrrepli -o {online | on} -r hvrR -p host [-f]\n"
		);
//	hvr_cmd_emsg(CMD_NAME_HSDREPLI,
//		HVR_MSGID_REPLI_MID2818,
//		HVR_MSGSTR_REPLI_MID2818,
//		HVR_CMD_MSG_PUT_STDERR,
//		HVR_CMD_MSG_SYSLOG_PUT_NO,
//		LOG_INFO);

	return;
}


/*# ****************************************************************************
online オペレーション処理入り口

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
 onlineに関連する引数のチェックし、online_mainを呼ぶ。
*******************************************************************************/
int repli_online(
	int argc,		/* i  : 引数の個数		*/
	char *argv[])		/* i  : 引数の配列		*/
{
	extern	int	optind; 	/*! getopt用		     */
	extern	int	opterr;		/*! getopt用 		     */
	extern	char	*optarg;	/*! getopt用		     */
	int	c;			/*! 引数解析用		     */
	int	err_flag;		/*! 引数解析用		     */
	int	flag;			/*! フラグの判定用		     *//*P1020316*/
	char	*r_name;		/*! hvrR名		     */
	char	*p_name;		/*! host名		     */
	int	rc;			/*! 返り値		     */
	int	slen;			/*! 文字列長		     */
	int	old_opterr;		/*! 元のopterr変数	     */

	err_flag = 0;
	flag  = 0;		/*P1020316*/
	r_name = "";
	p_name = "";

	/* opterrを保存 */
	old_opterr = opterr;

	/* opterrに0を設定し、getopt()のメッセージを抑止する */
	opterr = 0;

	while ((c = getopt(argc,argv,"o:r:p:f")) != -1) {
		switch (c) {
		/* hvrR名の取得 */
		case 'r':
			if ((flag & R_MASK) == R_MASK) {	/*P1020316*/
				err_flag = 1;
			}
			r_name = optarg;
			flag |= R_MASK;						/*P1020316*/
			break;

		/* host名の取得 */
		case 'p':
			if ((flag & P_MASK) == P_MASK) {	/*P1020316*/
				err_flag = 1;
			}
			p_name = optarg;
			flag |= P_MASK;						/*P1020316*/
			break;

		/* 強制オプション */
		case 'f':
			if ((flag & F_MASK) == F_MASK) {	/*P1020316*/
				err_flag = 1;
			}
			flag |= F_MASK;						/*P1020316*/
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
		/* usageを表示(usage_online()関数呼び出し) */
		usage_online();
		return (-1);
	}

	/* -r、-p指定有無のチェック */
	if (((flag & R_MASK) == 0) ||		/*P1020316*/
	    ((flag & P_MASK) == 0)) {		/*P1020316*/
		/* 必須オペランドなし */
		hvr_cmd_emsg(CMD_NAME_HVRREPLI,		/*P1010118*/
			HVR_MSGID_REPLI_ESYNTAX,	/*P1010118*/
			HVR_MSGSTR_REPLI_ESYNTAX,	/*P1010118*/
			HVR_CMD_MSG_PUT_STDERR,		/*P1010118*/
			HVR_CMD_MSG_SYSLOG_PUT_YES,	/*P1010118*/
			LOG_ERR);			/*P1010118*/
		/* usageを表示(usage_online()関数呼び出し) */
		usage_online();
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

	/* ホスト名の形式が誤っている場合、メッセージを出力する */	/*P1010589*/
	rc = hvr_check_host_format(p_name);				/*P1010589*/
	if (rc != 0) {							/*P1010589*/
		fprintf(stderr, 
			"KALVxxxx-E hvrrepli: Invalid host name.\n");
//		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID2902,
//			HVR_MSGSTR_REPLI_MID2902,
//			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
//			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
			                  /* syslogへLOG_ERRで出力 */
		return (-1);
	}

	/* online処理実行 */
	rc = online_main(r_name, p_name, flag);	/*P1020316*/

	return (rc);
}


/*# ****************************************************************************
online オペレーションメイン関数

戻り値
 0  :	正常終了
 -1 :	異常終了
 
ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
「hvrrepli -o online」処理のメインルーチン
 repli_online()より呼び出される
*******************************************************************************/
int online_main(
	char	*r_name,	/* i  : hvrR名                  */
	char	*p_name,	/* i  : host名                  */
	int	flag)		/* i  : 指定された引数のフラグ  *//*P1020316*/
{
	int	rc;		/*! 返り値 */
	int	devfd;		/*! デバイスファイル排他操作用fd */
	int	sv_errno;	/*! errno退避用 */
	/*! エラーメッセージ可変文字バッファ */
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
	int	retries;					    /*P1020862*/


	/*! デバイスのアクセス制御情報構造体 */
	/* online要求用構造体 */
	struct hvr_repli_online_arg	online_arg;

	rc = 0;

	/* -f指定時は、強制実行メッセージを出力 */
	if ((flag & F_MASK) == F_MASK) {		/*P1020316*/
		/* 強制実行 */
		fprintf(stderr, 
			"KALVxxxx-W hvrrepli: Forced flag is specified.\n");
//		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID2906,
//			HVR_MSGSTR_REPLI_MID2906,
//			HVR_CMD_MSG_PUT_STDERR,
//			HVR_CMD_MSG_SYSLOG_PUT_YES,
//			LOG_WARNING);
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

	/* ONLINE実行！ */
	memset(&online_arg, 0, 
		sizeof(struct hvr_repli_online_arg));
	strncpy(online_arg.repli_name, 
		r_name, sizeof(online_arg.repli_name));
	strncpy(online_arg.host_name, 
		p_name, sizeof(online_arg.host_name));
	if ((flag & F_MASK) == 0) {		/*P1020316*/
		online_arg.type = TYPE_ONLINE;
	} else {
		online_arg.type = TYPE_ONLINE_FORCE;
	}
	online_arg.rc = 0;
/*P1020862 begin*/
	for(retries = 0; retries < HVR_ONLINE_BUSY_RETRY_MAX; retries++) {
		rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_REPLI_ONLINE,
			&online_arg);
		if (rc != 0 || online_arg.rc != RC_ONLINE_BUSY) {
			break;
		}
		/* 他ホストでonline実施中(busy)の場合がある。
		 * リトライにてその完了を待つ */
		sleep(HVR_ONLINE_BUSY_RETRY_INTERVAL);
	}
/*P1020862 end*/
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

	if (online_arg.rc != RC_SUCCESS) {
	/* online失敗 */
/*P1010547 begin*/
		rc = -1;
		switch (online_arg.rc) {
		case RC_ONLINE_ALREADY:
			/* 既にONLINE */
			/* ONLINE時は、何もせず終了する。
			 * SANRISEドライバと同じ仕様とするため、rc=0を設定。
			 */
			rc = 0;
			break;
		case RC_ONLINE_SUCC_STALE:							/*P1020898*/
/*P1021157 delete*/
			/* stale(sync/stale)のままオンライン成功 */				/*P1021057*/
			rc = 0;									/*P1020898*/
			break;									/*P1020898*/
/*P1020970 begin*/
		case RC_CLST_STATUS:
			/* クラスタがReady状態ではない*/
			fprintf(stderr, "KALVxxxx-E hvrrepli: Cluster status is not ready.\n");
			break;
		case RC_CONN_NOT_READY:
			/* 接続がReady状態ではない */
			fprintf(stderr, "KALVxxxx-E hvrrepli: The connection status to the specified host is not ready.\n"); /*P1021165*//*P1021539*/
			break;
		case RC_CHK_EOPTION:
			/* 動作制御オプションが一致しない */
			fprintf(stderr, "KALVxxxx-E hvrrepli: Control option does not match.\n");
			break;
		case RC_ENOMEM:
			/* メモリ確保に失敗 */
			fprintf(stderr, "KALVxxxx-E hvrrepli: Cannot allocate memory.\n");
			break;
		case RC_ONLINE_DISABLE:
			/* online-primaryにしようとしたホストがonline-disable状態のためオンライン化不可 */
			fprintf(stderr, "KALVxxxx-E hvrrepli: Specified host is 'online-disable' state.\n");
			break;
		case RC_ERESTARTSYS:
			/* シグナルによるオンライン化処理の中断 */
			/* エラーを出力せずに終了する */
			rc = 0;
			break;
		case RC_ONLINE_EUPDATE:
			/* 管理領域の更新に失敗 */
			fprintf(stderr, "KALVxxxx-E hvrrepli: Could not update replication management area.\n");
			break;
		case RC_EIO:
			/* 管理領域の読み込みに失敗 */
			fprintf(stderr, "KALVxxxx-E hvrrepli: Could not read replication management area.\n");
			break;
/*P1020970 end*/
/*P1010600 begin */
		case RC_ENOENT_HOST:
			/* ホスト名不正 */
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Specified host is invalid.\n");
			break;
/*P1010600 end */
/*P1021539 begin*/
		case ONLINE_ENOTHOST_READY_E:
			/* Ready(E)の状態で-pに相手ホストを指定した */
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: The cluster status is Ready(E), but a remote host has been specified.\n");
			break;
		case ONLINE_ENOTHOST_READY_S:
			/* Ready(S)の状態で-pに相手ホストを指定した */
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: The cluster status is Ready(S), but a remote host has been specified.\n");
			break;
/*P1021539 end*/
/*P1010629 begin */
		case RC_ENOENT_RPL:
			/*  存在しないデバイス名が指定された。 */
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Specified replication pseudo device does not exist.\n");
			break;
/*P1010629 end */
/*P1020714 begin */
		case RC_BLOCKADE_RPL:
			/* 指定した擬似デバイスは閉塞しています*/
			fprintf(stderr,	
				"KALVxxxx-E hvrrepli: Specified replication pseudo device is blockaded.\n");
			break;
/*P1020714 end */
/*P1020873 begin */
		case RC_ONLINE_BUSY:
			/* オンライン処理が既に動作中(リトライで完了待機したがタイムアウト) */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  online_arg.rc, __LINE__, FILEID);
			fprintf(stderr,	
				"KALVxxxx-E hvrrepli: The operation timed out because another online is currently running.\n");
			break;
/*P1020873 end */
/*P1020753 begin */
		case RC_CHK_ESTATUS:
			/* 状態が不正、又は両系にdirtyが存在 *//*P1021157*/
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Management area's status is invalid. errcode=%d\n", online_arg.rc);	/*P1021157*/
			break;
/*P1020753 end */
/*P1020785 begin */
		case RC_ONLINE_HOST_DISCONNECT:
			/* オンライン処理が正常終了した後、
			 * 相手ホストと通信に失敗してオンラインのままエラーとなった */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  online_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Host disconnected. Status is online.\n" ,	/*P1020942*/
				err_string);
			break;
/*P1020785 end */
/*P1021105 begin */
		case RC_ONLINE_INTLK:
			/* スプリットブレイン状態の可能性を検知しました */
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: The possibility of split-brain status has been detected.\n");
			break;
		case RC_CHK_ERPLCFG:
			/* レプリケーション構成に問題があるため失敗 */
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Configuration of the replication pseudo device is corrupted.\n");
			break;
/*P1021105 end */
/*P1021106 begin */
/*P1021157 bebin*/
		case RC_CHK_EPRI_SEQ_OLD:
			/* -online-primaryに指定した方がデータが古いので失敗 */
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Management area's status is invalid. The data on the primary volume is outdated.\n");	/*P1021157*/
			break;
		case RC_CHK_ILLEGAL_DIRTY:	/*P1021156*/
			/* staleなのに有効なdirtyレコードが存在し、-f指定無し*/
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Management area's status is invalid.  errcode=%d\n", online_arg.rc);	/*P1021157*/
			break;
		case RC_CHK_EPRI_STALE:		/*P1021156*/
			/* -online-primaryに指定した方がstale状態なので失敗。*/
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Specified host is in a 'stale' state.\n");	/*P1021157*/
			break;
		case RC_ONLINE_SUCC_STALE_DISCONNECT:	/* ネットワーク障害でEBS2 on-disableにして stale -> stale のままオンライン成功*/
		case RC_ONLINE_SUCC_SPLIT_DISCONNECT:	/* ネットワーク障害でEBS2 on-disableにして sync  -> stale にしてオンライン成功*/
			fprintf(stderr, 
				"KALVxxxx-W hvrrepli: hvrrepli: Network error occurred, the status of destination volume was changed to 'online-disable'. errcode=%d\n", online_arg.rc);	/*P1021157*/
				/*P1021157*/
			rc = 0;
			break;
		case RC_ONLINE_SUCC_SPLIT_STALE_ALL_UNMATCH:
			/* primary/secondaryでデータが不一致で、-online-primaryに指定した方がデータが新しいが、syncで見えているため、stale(全面不一致)で立ち上げる*/
			fprintf(stderr, 
				"KALVxxxx-W hvrrepli: The status of replication pseudo device was changed to 'stale'.\n");
			rc = 0;
			break;
		case RC_ONLINE_SUCC_DIRTY_STALE:
			/* primary/secondaryでデータが一致しsync状態だが、dirtyが存在するため、staleで立ち上げる*/
			fprintf(stderr, 
				"KALVxxxx-W: hvrrepli: Potential data inconsistency detected. Changing 'rpl_status' to 'stale'.\n");
			rc = 0;
			break;
/*P1021249 begin*/
		case RC_ONLINE_SUCC_DIRTY_SYNC:
			/* primary/secondaryでデータが一致しsync状態だが、dirtyが存在し、dirtyの反映成功*/
			rc = 0;
			break;
/*P1021249 end*/
		case RC_ONLINE_SUCC_STALE_ALL_UNMATCH:
			/* -online-primaryに指定した方がデータが新しい、primaryEBSがstale(sync/stale)、secondaryEBSがsync(sync/sync)以外で見えているため、stale(全面不一致)で立ち上げる*/
			rc = 0;
			break;
		case RC_ONLINE_SUCC_SPLIT_STALE:
			/* ネットワーク障害以外の要因で他系読み込み失敗、sync->stale(全面不一致)で立ち上げる*/
			rc = 0;
			break;
/*P1021157 end*/
/*P1021106 end */
/*P1020895 begin */
		case RC_ONLINE_SPLIT_BRAIN:
			/* スプリットブレインで運用した可能性がある場合 */
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Can't online, the replication pseudo device was operated under the split-brain. errcode=%d\n",
				online_arg.rc);
			break;
/*P1020895 end */
/*P1021475 begin */
		case RC_ONLINE_SUCC_SINGLE:
			/* Ready(S)で起動し1vol構成に変更したが、すでにstaleなのでメッセージは出力しない */ /*P1021539*/
			break;
/*P1021539 begin*/
		case RC_ONLINE_SUCC_STALE_SINGLE:
			/* スナップショットから作成してReady(S)で起動したかつコピー元がsyncの場合、staleにして1vol構成に変更したことを通知する。 */
			fprintf(stderr,
				"KALVxxxx-W hvrrepli: One of the volumes making up the replication pseudo device was not visible. The status of replication pseudo device was changed to 'stale'.\n"); 
			break;
/*P1021539 end*/
		case RC_ONLINE_SUCC_SPLIT_BRAIN_STALE_ALL_UNMATCH:
			/* スプリットブレインで運用した可能性があるケースを手動の-fでオンライン成功させた場合 */
			fprintf(stderr, 
				"KALVxxxx-W hvrrepli: The replication pseudo device was operated under the split-brain. Forced online succeeded.\n");
			rc = 0;
			break;
/*P1021475 end */
/*P1020970 begin*/
		/* 内部矛盾 */
		case RC_INVALID_TYPE:
		case RC_DSM_ERR:
		case RC_ERROR:
		case RC_EINVAL:
/*P1020970 end*/
		default:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  online_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n" ,
				err_string);
//		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID2908,
//			HVR_MSGSTR_REPLI_MID2908,
//			HVR_CMD_MSG_PUT_STDERR,
//			HVR_CMD_MSG_SYSLOG_PUT_YES,
//			LOG_ERR,
//			err_string);
			break;
		}
		/* デバイスファイル操作用fdのclose */
		close(devfd);
		return (rc);
/*P1010547 end*/
	}

	/* デバイスファイル操作用fdのclose */
	close(devfd);
	return (rc);
}
