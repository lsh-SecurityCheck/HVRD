/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1010123 add file */


#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <syslog.h>
#include <hsyslog.h>
#include <sys/time.h>		/* sleep用 */
#include <time.h>		/* time用 */
#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"
#include "hvr_macros.h"
#include "hvr_ioctl.h"


#define FILEID	HVR_FILEID_REPLI_SYNC

void usage_sync(void);
int sync_main(char *r_name, int opt_fileid, int flag, int high_kb, int busy_kb);
void sync_complete_msg(int opt_fileid);
void sync_following_err_info_msg(int opt_fileid);
void hvr_sync_ioctl_msg(struct hvr_repli_sync_arg * sync_arg, int srclineno);
int  dirtyclr_main(char *r_name);


/* HVRDのsyslog出力関数を標準出力エラーのみに出力する関数
 */
void hvr_repli_cmd_emsg(
	char *ident,	/* i : メッセージ出力するプログラム名 */
	int msgno,	/* i : メッセージの番号 */
	char *defmsg,	/* i : デフォルトメッセージテキストのアドレス */
	int dest,	/* i : メッセージ出力先
			 *     HVR_CMD_MSG_PUT_STDOUT:stdout
			 *     HVR_CMD_MSG_PUT_STDERR:stderr
			 *     HVR_CMD_MSG_PUT_NONE:出力しない
			 */
	int log,	/* i : syslog出力オプション
			 *     HVR_CMD_MSG_SYSLOG_PUT_YES:出力する
			 *     HVR_CMD_MSG_SYSLOG_PUT_NO:出力しない
			 */
	int msg_level,	/* i : syslogのメッセージレベルを指定する */
	...)		/* i : 置換用の引数 */
{
	va_list         ap;                     /* 可変引数ポインタ(メッセージ用） */
	va_start(ap, msg_level);
	vprintf(defmsg, ap);
	va_end(ap);

//	fprintf(stderr, defmsg);
}

/* KALVのメッセージIDが確定するまで使用する仮のID */
enum {
	HVR_MSGID_REPLI_MID2802,
	HVR_MSGID_REPLI_MID2822,
	HVR_MSGID_REPLI_MID2866,
	HVR_MSGID_REPLI_MID2870,
	HVR_MSGID_REPLI_MID2874,
	HVR_MSGID_REPLI_MID2900,
	HVR_MSGID_REPLI_MID2904,
	HVR_MSGID_REPLI_MID2908,
	HVR_MSGID_REPLI_MID2914,
	HVR_MSGID_REPLI_MID2926,
	HVR_MSGID_REPLI_MID2928,			/*P1020810*/
	HVR_MSGID_REPLI_MID2944,
	HVR_MSGID_REPLI_MID2952,
	HVR_MSGID_REPLI_MID2962,
	HVR_MSGID_REPLI_MID2968,
	HVR_MSGID_REPLI_MID2990,
	HVR_MSGID_REPLI_MID3114,
	HVR_MSGID_REPLI_MID3124,
	HVR_MSGID_REPLI_MID3128,
	HVR_MSGID_REPLI_MIDSYNC1,
	HVR_MSGID_REPLI_MIDSYNC2,
	HVR_MSGID_REPLI_MIDSYNCCOMERR,				/*P1010619*/
	HVR_MSGID_REPLI_MIDENOENTRPL,				/*P1010631*/
//	HVR_MSGID_REPLI_MID2828,
//	HVR_MSGID_REPLI_MID2920,
//	HVR_MSGID_REPLI_MID2930,
//	HVR_MSGID_REPLI_MID2956,
//	HVR_MSGID_REPLI_MID2964,
//	HVR_MSGID_REPLI_MID2980,
//	HVR_MSGID_REPLI_MID2986,
//	HVR_MSGID_REPLI_MID3110,
//	HVR_MSGID_REPLI_MID3112,
//	HVR_MSGID_REPLI_MID3130,
//	HVR_MSGID_REPLI_MID3138,
//	HVR_MSGID_REPLI_MID3140,
	HVR_MSGID_REPLI_MID3126,
//	HVR_MSGID_REPLI_MID3156,
};

/* エラーメッセージ */
#define HVR_MSGSTR_REPLI_MID2802	"KALVxxxx-E hvrrepli: Syntax error.\n"
#define HVR_MSGSTR_REPLI_MID2822	"KALVxxxx-I Usage: hvrrepli -o sync -r hvrR [-a] [-v]\n" /*P1010512*/
#define HVR_MSGSTR_REPLI_MID2866	"KALVxxxx-I hvrrepli: Sync operation is completed.\n"
#define HVR_MSGSTR_REPLI_MID2870	"KALVxxxx-I hvrrepli: Sync operation at add operation is completed.\n"
#define HVR_MSGSTR_REPLI_MID2874	"KALVxxxx-I hvrrepli: Following error occurred while synchronizing.\n"
#define HVR_MSGSTR_REPLI_MID2900	"KALVxxxx-E hvrrepli: Could not open specified device.\n"
#define HVR_MSGSTR_REPLI_MID2904	"KALVxxxx-E hvrrepli: hvrR must indicate replication pseudo device.\n"
#define HVR_MSGSTR_REPLI_MID2908	"KALVxxxx-E hvrrepli: Internal error occurred. errcode=%s\n"
#define HVR_MSGSTR_REPLI_MID2914	"KALVxxxx-E hvrrepli: Specified device has been opened.\n"
#define HVR_MSGSTR_REPLI_MID2926	"KALVxxxx-E hvrrepli: Specified device is offline.\n"
#define HVR_MSGSTR_REPLI_MID2928	"KALVxxxx-E hvrrepli: Cannot execute because replication pseudo device is online-disable.\n"	/*P1020810*/
#define HVR_MSGSTR_REPLI_MID2944	"KALVxxxx-E hvrrepli: I/O error occurred.\n"
#define HVR_MSGSTR_REPLI_MID2952	"KALVxxxx-E hvrrepli: Could not update replication management area.\n"
#define HVR_MSGSTR_REPLI_MID2962	"KALVxxxx-E hvrrepli: Cannot allocate memory. errcode=%d,%d,%d\n"
#define HVR_MSGSTR_REPLI_MID2968	"KALVxxxx-E hvrrepli: Access control status is 'disable' or 'ro'.\n"
#define HVR_MSGSTR_REPLI_MID2990	"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n"
#define HVR_MSGSTR_REPLI_MID3114	"KALVxxxx-E hvrrepli: Specified device is occupied by another command.\n"
#define HVR_MSGSTR_REPLI_MID3124	"KALVxxxx-W hvrrepli: Configuration of replication pseudo device was changed while synchronizing.\n"
#define HVR_MSGSTR_REPLI_MID3128	"KALVxxxx-E hvrrepli: Cannot execute because another sync process is already running for the same replication pseudo device.\n"
#define HVR_MSGSTR_REPLI_MIDSYNC1	"KALVxxxx-E hvrrepli: Invalid device name format is specified for hvrR.\n"
#define HVR_MSGSTR_REPLI_MIDSYNC2	"KALVxxxx-E hvrrepli: The destination volume is not configured\n"
#define HVR_MSGSTR_REPLI_MIDSYNCCOMERR	"KALVxxxx-E hvrrepli: Failed due to control data communication error.\n" /*P1010619*/
#define HVR_MSGSTR_REPLI_MIDENOENTRPL	"KALVxxxx-E hvrrepli: Specified replication pseudo device does not exist.\n" /*P1010631*/
//#define HVR_MSGSTR_REPLI_MID2920	"KALVxxxx-E hvrrepli: Replication management area is invalid.\n"
//#define HVR_MSGSTR_REPLI_MID2956	"KALVxxxx-E hvrrepli: Device is blockaded.\n"
//#define HVR_MSGSTR_REPLI_MID2964	"KALVxxxx-E hvrrepli: The command has timed out because of competition with another command.\n"
//#define HVR_MSGSTR_REPLI_MID2982	"KALVxxxx-E hvrrepli: A parameter definition module does not exist.\n"
//#define HVR_MSGSTR_REPLI_MID2986	"KALVxxxx-E hvrrepli: Could not get access control status. errcode=%d\n"
//#define HVR_MSGSTR_REPLI_MID3110	"KALVxxxx-E hvrrepli: One LU belongs to specified replication pseudo device.\n"
//#define HVR_MSGSTR_REPLI_MID3112	"KALVxxxx-E hvrrepli: Cannot execute because specified replication pseudo device is not 'sync'.\n"
#define HVR_MSGSTR_REPLI_MID3126	"KALVxxxx-E hvrrepli: The status of replication pseudo device was changed to 'stale'.\n"
//#define HVR_MSGSTR_REPLI_MID3130	"KALVxxxx-E hvrrepli: Self mirror consistency recovery is 'off' for specified replication pseudo device.\n"
//#define HVR_MSGSTR_REPLI_MID3138	"KALVxxxx-E hvrrepli: Specified I/O throughput range is invalid.\n"
//#define HVR_MSGSTR_REPLI_MID3140	"KALVxxxx-E hvrrepli: Specified busy_th is larger than high_th.\n"
//#define HVR_MSGSTR_REPLI_MID3156	"KALVxxxx-E hvrrepli: The configuration of replication pseudo device was changed.\n"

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
void usage_sync(void)
{

	/* hvrrepliコマンドsyncオペレーションの使用方法を
	 * 標準エラー出力(メッセージカタログ使用)に出力する
	 * Usage: hvrrepli -o sync -r hvrR [-v]
	 */
	hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
		HVR_MSGID_REPLI_MID2822,
		HVR_MSGSTR_REPLI_MID2822,
		HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
		HVR_CMD_MSG_SYSLOG_PUT_NO,
		LOG_INFO);
					/* syslogへ出力しない */
	return;
}

/*# *****************************************************************
sync 完了メッセージ出力処理
 sync処理正常終了メッセージをsyslogに出力する。

返り値
 無し
 
ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
 無し

*********************************************************************/
void sync_complete_msg(
	int opt_fileid)		/* i : 呼び出しもとのファイルid */
{

	if (opt_fileid == HVR_FILEID_REPLI_ADD) {
		/* addからの呼び出し */
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID2870,
			HVR_MSGSTR_REPLI_MID2870,
			HVR_CMD_MSG_PUT_NONE,	/* メッセージ出力しない  */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_INFO);
				/* syslogへLOG_INFOで出力 */
	} else {
	
		/* sync自身からの呼び出し */
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID2866,
			HVR_MSGSTR_REPLI_MID2866,
			HVR_CMD_MSG_PUT_NONE, /* メッセージ出力しない  */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_INFO);
				/* syslogへLOG_INFOで出力 */
	}

	return;
}


/*# *****************************************************************
sync 処理エラーのインフォメーションメッセージ出力処理
 sync処理エラーのインフォメーションメッセージを
 標準エラー出力およびsyslogに出力する。

返り値
 無し
 
ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
 無し

*********************************************************************/
void sync_following_err_info_msg(
	int opt_fileid)		/* i : 呼び出しもとのファイルid */
{

	if (opt_fileid == HVR_FILEID_REPLI_ADD) {
		/* addからの呼び出し */
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID2874,
			HVR_MSGSTR_REPLI_MID2874,
			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_INFO);
				/* syslogへLOG_INFOで出力 */
	}

	return;
}

/*# *****************************************************************
sync オペレーション処理入り口
 syncに関連する引数のチェックが主な処理

返り値
 0  :	正常終了
 -1 :	異常終了
 
ロック
 必須条件:	無し
 確保解放:	hvrrepli
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
 「hvrrepli -o sync」処理ルーチン 
 hvrrepliコマンドのmain()より呼び出される

*********************************************************************/
int repli_sync(
	int argc,		/* i : 引数の数 */
	char *argv[])		/* i : 引数の文字列のセット */

{
	extern	int	optind;		/*! getopt用                  */
	extern	int	opterr; 	/*! getopt用                  */
	extern	char	*optarg;	/*! getopt用                  */
	int	old_opterr;		/*! getopt用		      */
	int	c;			/*! 引数解析用                */
	int	err_flag;		/*! 引数解析用                */
	int	eof_flag;		/*! eof検知用                 */
	int	flag;			/*! オプション格納用          */
	int	rc;
	char	*r_name;		/*! 擬似デバイス名            */
	int	high_kb;		/*! -hの引数のスループット(KB/sec) */
	int	busy_kb;		/*! -bの引数のスループット(KB/sec) */
//	char	*high_arg;		/*! -hの引数のスループット(文字列) */
//	char	*busy_arg;		/*! -bの引数のスループット(文字列) */
//	int	slen;			/* 文字列長 */
//	char	err_string[HVR_CMD_ERRSTRBUFSZ];
		/* エラーメッセージ可変文字編集バッファ */


	r_name	 = NULL;
	err_flag = 0;
	eof_flag = 0;
	flag	 = 0;
	high_kb = HVR_OMITTED_THROUGHPUT;
	busy_kb = HVR_OMITTED_THROUGHPUT;
//	high_arg = NULL;
//	busy_arg = NULL;

	old_opterr = opterr;	/* 退避する */
	opterr = 0; 		/* getopt()のエラーメッセージ出力を抑止する。 */

	/* コマンドのオプション解析 */
	while (eof_flag == 0) {
	/* オプション指定がなくなるまでgetopt()で解析する */
//		c = getopt(argc,argv, "o:r:h:b:auvc");
		c = getopt(argc,argv, "o:r:auv");		/*P1021130*/
		switch (c) {
		case EOF:	/* eof検知（オプション指定がなくなった） */
			eof_flag = 1;
			break;
		/* 擬似デバイス名の取得 */
		case 'r':
			if ((flag & R_MASK) == R_MASK) {
				err_flag = 1;
			}
			r_name = optarg;
			flag |= R_MASK;
			break;
		/* 全面コピーオプション */
		case 'a':
			if ((flag & A_MASK) == A_MASK) {
				err_flag = 1;
			}
			flag |= A_MASK;
			break;
/*P1021130 begin*/
		/* 運用中同期オプション */
		case 'u':
			if ((flag & U_MASK) == U_MASK) {
				err_flag = 1;
			}
			flag |= U_MASK;
			break;
/*P1021130 end*/
		/* 進捗表示オプション */
		case 'v':
			if ((flag & V_MASK) == V_MASK) {
				err_flag = 1;
			}
			flag |= V_MASK;
			break;
		///* dirtyレコードクリアオプション */
		//case 'c':
		//	if ((flag & C_MASK) == C_MASK) {
		//		err_flag = 1;
		//	}
		//	flag |= C_MASK;
		//	break;
		///* 流量制御オプション */
		//case 'h':
		//	if ((flag & H_MASK) == H_MASK) {
		//		err_flag = 1;
		//	}
		//	flag |= H_MASK;
		//	high_arg = optarg;
		//	break;
		//case 'b':
		//	if ((flag & B_MASK) == B_MASK) {
		//		err_flag = 1;
		//	}
		//	flag |= B_MASK;
		//	busy_arg = optarg;
		//	break;
		case 'o':
			break;	
		default:
			err_flag = 1;
			break;
		}	
	}

	opterr = old_opterr; /* 回復 */

	/* -cと-a,-u,-v,-h,-bのいずれかが同時に指定されている場合、エラー */
//	if (((flag & C_MASK) == C_MASK) && 
//	    (((flag & A_MASK) == A_MASK) || ((flag & U_MASK) == U_MASK) ||
//	    ((flag & V_MASK) == V_MASK) ||
//	    ((flag & H_MASK) == H_MASK) || ((flag & B_MASK) == B_MASK ))) {
//		err_flag = 1;
//	}

	/* -hが指定されているのにその引数が指定されていなかった場合、
	 * または-bが指定されているのにその引数が指定されていなかった場合、
	 * エラー
	 */
//	if ((((flag & H_MASK) == H_MASK) && (high_arg == NULL)) ||
//	    (((flag & B_MASK) == B_MASK) && (busy_arg == NULL))) {
//		err_flag = 1;
//	}

	/* -u指定が無く、-b指定が有るときエラー */
//	if (((flag & U_MASK) != U_MASK) && ((flag & B_MASK) == B_MASK)) {
//		err_flag = 1;
//	}

	if ((err_flag != 0) ||
	    ((flag & R_MASK) != R_MASK) ||
	    (optind < argc)) {	
		/* -rの2重指定、省略は引数不正で終了 */
		/* 余分なパラメタは引数不正で終了 */
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID2802,
			HVR_MSGSTR_REPLI_MID2802,
			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
				/* syslogへLOG_ERRで出力 */
		usage_sync();
		return (-1);
	}

	/* 擬似デバイス名の形式チェック */
	rc = hvr_check_repli_name(r_name);
	if (rc != 0) {
		/* 擬似デバイス名の形式不正は終了 */
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MIDSYNC1,
			HVR_MSGSTR_REPLI_MIDSYNC1,
			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
				/* syslogへLOG_ERRで出力 */
		return (-1);
	}

	/* -hの指定有の場合、引数に指定されたスループットを
	 * 文字列から数値に変換する関数を呼ぶ
	 */
//	if ((flag & H_MASK) == H_MASK) {
//		rc = hvr_repli_cmd_conv_throughput(high_arg, &high_kb);
		/* 引数不正エラーとして返ってきた場合、
		 * 引数不正エラーとする。
		 */
//		if (rc == -1) {
//			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
//				HVR_MSGID_REPLI_MID3138,
//				HVR_MSGSTR_REPLI_MID3138,
//				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
//				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
						/* syslogへLOG_ERRで出力 */
//			return (-1);
//		}
//	}

	/* -bの指定有の場合、引数に指定されたスループットを
	 * 文字列から数値に変換する関数を呼ぶ
	 */
//	if ((flag & B_MASK) == B_MASK) {
//		rc = hvr_repli_cmd_conv_throughput(busy_arg, &busy_kb);
		/* 引数不正エラーとして返ってきた場合、
		 * 引数不正エラーとする。
		 */
//		if (rc == -1) {
//			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
//				HVR_MSGID_REPLI_MID3138,
//				HVR_MSGSTR_REPLI_MID3138,
//				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
//				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
						/* syslogへLOG_ERRで出力 */
//			return (-1);
//		}
//	}

	/* high_kbとbusy_kbの妥当性をチェックする関数を呼び出す */
//	rc = hvr_check_throughput(high_kb, busy_kb);

//	switch (rc) {
//	case 0:
		/* 0の場合、妥当性に問題なし。 */
//		break;
//
//	case HVR_INVALID_THROUGHPUT:
		/* 引数不正エラーの場合、引数不正エラーとする。 */
//		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID3138,
//			HVR_MSGSTR_REPLI_MID3138,
//			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
//			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
					/* syslogへLOG_ERRで出力 */
//		return (-1);
//
//	case HVR_INVALID_THROUGHPUT_RELATION:
		/* 大小関係不正エラーの場合、大小関係不正エラーとする。 */
//		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID3140,
//			HVR_MSGSTR_REPLI_MID3140,
//			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
//			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
					/* syslogへLOG_ERRで出力 */
//		return (-1);
//
//	default:
		/* それ以外のエラーの場合、内部エラーとする。 */
//		snprintf(err_string, sizeof(err_string),
//			"%d,%d", rc, (FILEID + __LINE__));
//		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID2908,
//			HVR_MSGSTR_REPLI_MID2908,
//			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
//			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
//			err_string);      /* syslogへLOG_ERRで出力 */
//		return (-1);
//	}

	/* -cの指定有の場合、dirtyをクリアする処理を呼び、
	 * -cの指定無の場合、syncのメイン処理を呼ぶ
	 */
//	if((flag & C_MASK) == C_MASK) {
//		rc = dirtyclr_main(r_name);
//	} else {
		rc = sync_main(r_name, 0, flag, high_kb, busy_kb);
//	}
	return (rc);
}

/*# ******************************************************************
sync オペレーションメイン関数

返り値
 0  :	正常終了
 -1 :	異常終了
 
ロック
 必須条件:	無し
 確保解放:	hvrrepli,擬似デバイス
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
 「hvrrepli -o sync」処理のメインルーチン 
 repli_sync()より呼び出される 
 addコマンド処理からも呼ばれる
 コマンドの引数
	-r hvrR:VOLの内容をコピーするレプリケーション用擬似デバイスの
	        デバイスファイル名を"/dev/"を付けずに指定する
	-a     :LUの内容を全てコピーする。
	-h     :同期のスループットの上限値を指定する。(01-01非サポート)
	-b     :レプリケーション用擬似デバイスを使用中の同期の
	        スループットの上限値を指定する。(01-01非サポート)
	-u     :運用中同期を可能にする。(01-02以降でサポート)
	-v     :進捗を表示する。
*********************************************************************/
int sync_main(
	char *r_name,		/* i : 擬似デバイス名のポインタ */
	int  opt_fileid,	/* i : 呼び出しもとのファイルid */
	int  flag,		/* i : 指定したオプション	*/
	int high_kb,		/* i : -hで指定した同期コピーのスループットの
				 *     上限値。
				 *     HVR_OMITTED_THROUGHPUTの場合は、
				 *     スループットの指定無し。
				 */
	int busy_kb)		/* i : -bで指定した同期コピーのスループットの
				 *     上限値。
				 *   : HVR_OMITTED_THROUGHPUTの場合は、
				 *     スループットの指定無し。
				 */
{
	struct hvr_repli_sync_arg	sync_arg;
	struct hvr_single_open_arg	single_arg;
	struct hvr_repli_status_arg	r_status_arg;
	char	fname[PATH_MAX];	/* デバイスのフルパス名             */
	int	rc;
	int	sv_errno;
	int	complete;	/*! sync完了フラグ                  */
	int	err_flag;	/*! ioctl中に障害                   */
	int	retry_count;	/*! IOエラーによるリトライ回数      *//*P1020835*/
	int	control_fd;	/*! hvrctlのFD                      */
	int	devfd;		/*! デバイスオープン用	            */
	struct timeval start;	/*! 同期化開始時刻                  */
	struct timeval current;	/*! 同期化終了時刻                  */
	time_t 	pr_start_time;	/*! 同期化開始時刻(表示用)          */
	time_t 	pr_cur_time;	/*! 同期化開始時刻(表示用)          */
	char 	time_str[25];	/*! 同期化開始時刻文字列(表示用)    */
	unsigned long long	sv_diff_size;
				/*! 同期化開始時の差分量            */
	int	type;		/*! 行継続か改行かを指定            
				 *  TYPE_INPROGRESS / TYPE_DONE     
				 */
	unsigned long long complete_size;
				/*! コピーが完了した容量            */
	unsigned long long last_prog_time;
				/*! 前回進捗更新時の経過時間        */
	int	last_percent;	/*! 前回進捗更新時のパーセント      */
	int	stale_id;	/*! コピー先のVOLのレプリid         */
	int	do_retry;	/*! リトライ要否のフラグ            */
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字編集バッファ */


	/* 内部変数の初期化 */
	stale_id  = 0;
	type = TYPE_INPROGRESS;	
	
	/* /dev/hvrctlをopen */
	control_fd = open(HVR_DRVCTL_IFDEV_PATH, O_RDONLY);
	if (control_fd == -1) {
		sv_errno = errno;

		sync_following_err_info_msg(opt_fileid);

		switch (sv_errno) {
		case ENOMEM:
			/* メモリ不足 */
			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
				HVR_MSGID_REPLI_MID2962,
				HVR_MSGSTR_REPLI_MID2962,
				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
				sv_errno, 0, (FILEID + __LINE__));
					/* syslogへLOG_ERRで出力 */
			break;
/*P1021358 begin*/
		case ENOENT:
			/*! /dev/hvrctlが存在しない */
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Hitachi Volume Replication Driver was not loaded.\n");
			break;
/*P1021358 end*/
		default:
			/*! オープンできない(IOエラー） */
			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
				HVR_MSGID_REPLI_MID2944,
				HVR_MSGSTR_REPLI_MID2944,
				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
					/* syslogへLOG_ERRで出力 */
			break;
		}
		return (-1);
	}

	/* ***********************************************
	 * ioctl(HVR_REPLI_STATUS)を使用して、
	 * VOLのstatusを取得して擬似デバイスの
	 * syncが必要かを判定する
	 * ***********************************************
	 */
	/*! ***********************************************************/
	/* syncが必要かどうか確認するために擬似デバイスの状態を得る   */
	/*! ***********************************************************/
	memset(&r_status_arg, 0, sizeof(struct hvr_repli_status_arg));
	strncpy(r_status_arg.devname, r_name, 
		HVR_MAX_DEVNAME);
	r_status_arg.type = TYPE_STAT_RPL;

	rc = ioctl(control_fd, HVR_CTL_IOCTL_CMD_REPLI_STATUS,
		   &r_status_arg);
	if (rc != 0) {
		sv_errno = errno;
		sync_following_err_info_msg(opt_fileid);

		/* ioctl失敗で終了 */
		switch (sv_errno) {
		case EINVAL:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d",
				  sv_errno, (FILEID + __LINE__));
			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
				HVR_MSGID_REPLI_MID2908,
				HVR_MSGSTR_REPLI_MID2908,
				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
				err_string);      /* syslogへLOG_ERRで出力 */
			break;
		default:
			/*! その他エラー */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  sv_errno, __LINE__, FILEID);
			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
				HVR_MSGID_REPLI_MID2990,
				HVR_MSGSTR_REPLI_MID2990,
				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
				err_string);      /* syslogへLOG_ERRで出力 */
			break;
		}
		close(control_fd);
		return (-1);
	}

	if (r_status_arg.rc != RC_SUCCESS) {
		sync_following_err_info_msg(opt_fileid);
		
		switch (r_status_arg.rc) {
		case RC_ENOENT_RPL:				/*P1010631*/
			/* 擬似デバイスが存在しないため終了 */
			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
				HVR_MSGID_REPLI_MIDENOENTRPL,	/*P1010631*/
				HVR_MSGSTR_REPLI_MIDENOENTRPL,	/*P1010631*/
				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
					/* syslogへLOG_ERRで出力 */
			break;
/*P1020970 begin*/
		case RC_ENOENT_HOST:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Specified hostname in host:volX is invalid.\n");
			break;
		case RC_CLST_STATUS:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Cluster status is not ready.\n");
			break;
		case RC_CONN_NOT_READY:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Network connection is not ready.\n"); /*P1021165*/
			break;
/*P1020970 end*/
		case RC_ENOMEM:
			/* メモリ不足 */
			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
				HVR_MSGID_REPLI_MID2962,
				HVR_MSGSTR_REPLI_MID2962,
				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
				r_status_arg.rc, 0, (FILEID + __LINE__));
					/* syslogへLOG_ERRで出力 */
			break;
		case RC_ERROR:
			/* 内部エラー */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d",
				 r_status_arg.detail_errcode, 
				 (FILEID + __LINE__));
			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
				HVR_MSGID_REPLI_MID2908,
				HVR_MSGSTR_REPLI_MID2908,
				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
				err_string);
					/* syslogへLOG_ERRで出力 */
			break;
		default:
			/*RC_INVALID_TYPE, RC_DSM_ERR, RC_ENOENT_VOL*/
			/* その他エラーのため終了(内部エラー） */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d",
				  r_status_arg.rc, (FILEID + __LINE__));
			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
				HVR_MSGID_REPLI_MID2908,
				HVR_MSGSTR_REPLI_MID2908,
				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
				err_string);
					/* syslogへLOG_ERRで出力 */
			break;
		}
		close(control_fd);
		return (-1);
	}

	if (r_status_arg.rpl_info[0].activity == ST_OFFLINE) {
		sync_following_err_info_msg(opt_fileid);
		
		/* 擬似デバイスがOFFLINE状態でありsync出来ない */
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID2926,
			HVR_MSGSTR_REPLI_MID2926,
			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
				/* syslogへLOG_ERRで出力 */
		close(control_fd);
		return (-1);
	}

/*P1020810 begin*/
	if ((r_status_arg.rpl_info[0].activity == ST_ONLINE_DISABLE) ||
	    (r_status_arg.rpl_info[1].activity == ST_ONLINE_DISABLE)) {
		sync_following_err_info_msg(opt_fileid);
		
		/* pri、またはsecの擬似デバイスの状態が
		 * online-disableであるため、syncを実行できない
		 */
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID2928,
			HVR_MSGSTR_REPLI_MID2928,
			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
				/* syslogへLOG_ERRで出力 */
		close(control_fd);
		return (-1);
	}
/*P1020810 end*/

/*P1021400 begin*/
	/* ******************************************************
	 * 同期中(SYNCING)かチェックし、同期中ならエラー終了する。
	 * (データコピーをしない
	 * ******************************************************
	 */
	if (r_status_arg.rpl_status == ST_RSYNCING) {
		/* sync中 */
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID3128,
			HVR_MSGSTR_REPLI_MID3128,
			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
				/* syslogへLOG_ERRで出力 */
		close(control_fd);
		return (-1);
	}
/*P1021400 end*/

	/* ******************************************************
	 * 同期済みかチェックし、同期済みなら正常終了する。
	 * (データコピーをしない
	 * ******************************************************
	 */
	if (r_status_arg.vol_num == 1) {
		/* sync済み */
		sync_complete_msg(opt_fileid);
		close(control_fd);
		return(0);
	}
	if (r_status_arg.vol_num == 2) {
		if ((r_status_arg.vol_info[0].real_dev_status == ST_SYNC) &&
		    (r_status_arg.vol_info[1].real_dev_status == ST_SYNC)) {
			/* sync済み */
			sync_complete_msg(opt_fileid);
			close(control_fd);
			return(0);
		} else if ((r_status_arg.vol_info[0].real_dev_status == ST_SYNC) &&
			   (r_status_arg.vol_info[1].real_dev_status == ST_STALE)) {
			stale_id = 1;
		} else if ((r_status_arg.vol_info[0].real_dev_status == ST_STALE) && 
			   (r_status_arg.vol_info[1].real_dev_status == ST_SYNC)) {
			stale_id = 0;
		}
	}

	/*! *************************************************/
	/* 指定デバイスをopenする
	 * -uオプションの指定がない場合、排他openを使用する
	 * ことで処理中に他プロセスによるopenを抑止する
	 * -uオプションの指定がある場合、排他openを使用せず
	 * 処理中に他プロセスによるopenを抑止しない
	 */
	/*! *************************************************/

	/*レプリケーション用擬似デバイスをオープンする */
	snprintf(fname, sizeof(fname), "/dev/%s", r_name);
	devfd = open(fname, O_RDWR);
	if (devfd == -1 ) {
		/* デバイスがオープンできないとエラー */
		sv_errno = errno;

		sync_following_err_info_msg(opt_fileid);

		switch (sv_errno) {
		case EBUSY:
		/* 排他open中 */
			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
				HVR_MSGID_REPLI_MID3114,
				HVR_MSGSTR_REPLI_MID3114,
				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
					/* syslogへLOG_ERRで出力 */
			break;
		case ENOMEM:
			/* メモリ不足 */
			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
				HVR_MSGID_REPLI_MID2962,
				HVR_MSGSTR_REPLI_MID2962,
				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
				sv_errno, 0, (FILEID + __LINE__));
					/* syslogへLOG_ERRで出力 */
			break;
		default:
			/* 擬似デバイスのopen不可 */
			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
				HVR_MSGID_REPLI_MID2900,
				HVR_MSGSTR_REPLI_MID2900,
				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
					/* syslogへLOG_ERRで出力 */
			break;
		}
		close(control_fd);
		return (-1);
	}
	/* -uオプション指定無しの場合、排他openする */
	if ((flag & U_MASK) != U_MASK) {
		do {
			memset(&single_arg, 0, 
				sizeof(struct hvr_single_open_arg));
			strncpy(single_arg.rplname, r_name,
				HVR_MAX_DEVNAME);
			rc = ioctl(control_fd, HVR_CTL_IOCTL_SINGLE_OPEN, 
				   &single_arg);

			/* open中でなければリトライしない */
			if ((rc != 0) || (single_arg.rc != RC_BUSY)) {
				break;
			}

			/* リトライするか否か判定しウェイトする。 */
			do_retry = hvr_open_check_retry_controller(
			    &hvr_open_check_retry_count);
			
		} while (do_retry == 1);

		if (rc != 0) {
			sv_errno = errno;

			sync_following_err_info_msg(opt_fileid);

			/* ioctl失敗で終了 */
			switch (sv_errno) {
			case EINVAL:
				snprintf(err_string, sizeof(err_string),
				 	 "%d,%d",
					 sv_errno, (FILEID + __LINE__));
				hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
					HVR_MSGID_REPLI_MID2908,
					HVR_MSGSTR_REPLI_MID2908,
					HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
					HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
					err_string); /* syslogへLOG_ERRで出力 */
				break;
			default:
				/*! その他エラー */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d",
					  sv_errno, __LINE__, FILEID);
				hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
					HVR_MSGID_REPLI_MID2990,
					HVR_MSGSTR_REPLI_MID2990,
					HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
					HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
					err_string); /* syslogへLOG_ERRで出力 */
				break;
			}
			close(devfd);
			close(control_fd);
			return (-1);
		}

		if (single_arg.rc != RC_SUCCESS) {
			sync_following_err_info_msg(opt_fileid);
			
			switch (single_arg.rc) {
			case RC_ENOENT:
				/* 指定の擬似デバイスは存在しない */
				hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
					HVR_MSGID_REPLI_MID2904,
					HVR_MSGSTR_REPLI_MID2904,
					HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
					HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
						/* syslogへLOG_ERRで出力 */
				break;
			case RC_BUSY:
				/* 擬似デバイスは他で使用中のときは終了 */
				hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
					HVR_MSGID_REPLI_MID2914,
					HVR_MSGSTR_REPLI_MID2914,
					HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
					HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
						/* syslogへLOG_ERRで出力 */
				break;
/*P1010619 begin*/
			case RC_EXIST:
				/* 他で同期処理中 */
				hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
					HVR_MSGID_REPLI_MID3128,
					HVR_MSGSTR_REPLI_MID3128,
					HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
					HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
						/* syslogへLOG_ERRで出力 */
				break;
			case RC_DSM_ERR:
				/* 通信エラー発生 */
				hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
					HVR_MSGID_REPLI_MIDSYNCCOMERR,
					HVR_MSGSTR_REPLI_MIDSYNCCOMERR,
					HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
					HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
						/* syslogへLOG_ERRで出力 */
				break;
			case RC_BADF:
				/* openされていないのにHVR_CTL_IOCTL_SINGLE_OPEN実行 */
				/* 通常あり得ないエラーのため、内部エラーと同じにする */
/*P1010619 end */
			default:
				/* その他エラー発生で終了(内部エラー） */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d",
					  single_arg.rc, (FILEID + __LINE__));
				hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
					HVR_MSGID_REPLI_MID2908,
					HVR_MSGSTR_REPLI_MID2908,
					HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
					HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
						/* syslogへLOG_ERRで出力 */
					err_string);
				break;
			}
			close(devfd);
			close(control_fd);
			return (-1);
		}
	}

	/*! ************************************************************/
	/* hvrRの状態をsyncingに遷移し、データコピー実行の準備を行う。 */
	/*! ************************************************************/
	/* ioctl(HVR_REPLI_SYNC)の引数を設定する */
	memset(&sync_arg, 0, sizeof(struct hvr_repli_sync_arg));
	strncpy(sync_arg.repli_name, r_name,
		HVR_MAX_REPLI_DEVICENAME);
	sync_arg.high_throughput = high_kb;
	sync_arg.busy_throughput = busy_kb;
	/*! typeはTYPE_SYNC_STARTを設定 */
	sync_arg.type = TYPE_SYNC_START;
	
	/* aオプションの指定が有る場合funcにHVR_SYNC_ALL_COPYを設定する */
	if ((flag & A_MASK) == A_MASK) {
		sync_arg.func |= HVR_SYNC_ALL_COPY;
	}

/*P1021130 begin*/
	/* uオプションの指定が有る場合funcにHVR_SYNC_IN_OPEを設定する */
	if ((flag & U_MASK) == U_MASK) {
		sync_arg.func |= HVR_SYNC_IN_OPE;
	}
/*P1021130 end*/

	/* ioctl(HVR_REPLI_SYNC)を発行する */
	rc = ioctl(control_fd, HVR_CTL_IOCTL_CMD_REPLI_SYNC, &sync_arg);
	/* ioctlの成否を確認する */
	if (rc != 0) {
		/*! ioctlがエラー終了した場合 */
		sv_errno = errno;

		sync_following_err_info_msg(opt_fileid);

		switch (sv_errno) {
		/* 内部矛盾エラー */
		case EINVAL:
			snprintf(err_string, sizeof(err_string),
				"%d,%d",
				sv_errno, (FILEID + __LINE__));
			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
				HVR_MSGID_REPLI_MID2908,
				HVR_MSGSTR_REPLI_MID2908,
				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
				err_string);	/* syslogへLOG_ERRで出力 */
			break;
		/* Error occurred */
		default:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				 sv_errno, __LINE__, FILEID);
			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
				HVR_MSGID_REPLI_MID2990,
				HVR_MSGSTR_REPLI_MID2990,
				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
				err_string);	/* syslogへLOG_ERRで出力 */
			break;
		}
		goto out1;
	}
	/* HVR_REPLI_SYNCコマンドの成否を確認する */
	/*! type=TYPE_SYNC_STARTでRC_SYNC_COMPLETEが返ってきた場合は
	 *  正常終了する。
	 */
	if (sync_arg.rc == RC_SYNC_COMPLETE) {
		close(devfd);
		close(control_fd);
		return (0);
	}

	/* エラーの場合hvr_sync_ioctl_msg関数内でエラーメッセージを出力し、
	 * out1へブランチし終了する
	 */
	if ((sync_arg.rc != RC_SYNC_INPROGRESS) &&
	    (sync_arg.rc != RC_SYNC_COPY_DONE)) {
		sync_following_err_info_msg(opt_fileid);
		hvr_sync_ioctl_msg(&sync_arg, __LINE__);
		goto out1;
	}
	/* -vオプション指定有りの場合、同期化開始時刻、同期化開始時の差分量
	 * 見出しを表示する
	 */
	if ((flag & V_MASK) == V_MASK) {
		/* 表示用開始時刻の取得 */
		pr_start_time = time(NULL);
		/* 経過時間の開始時刻を取得 */
		gettimeofday(&start, NULL);
		
		strftime(time_str, sizeof(time_str),
		    "%Y/%m/%d %H:%M:%S", localtime(&pr_start_time));
		printf("%s sync start(%s -> %s)\n", time_str,
			r_status_arg.vol_info[1 - stale_id].alias_name,
			r_status_arg.vol_info[stale_id].alias_name);
		
		/* 差分の量を表示する */
		hvr_repli_cmd_print_difference(
		    r_status_arg.capacity, sync_arg.diff_size,
		    r_status_arg.diff_size_valid, 20, FILEID); 
		
		/* 見出しの出力 */
		printf("%s\n", HVR_VORBOSE_TILLE_LINE);
	}

	/* ioctl(SYNC)type=STARTでRC_SYNC_COPY_DONEが
	 * 返された場合は、改行を行うため
	 * typeにTYPE_DONEを指定する
	 */
	if (sync_arg.rc == RC_SYNC_COPY_DONE) {	
		type = TYPE_DONE;
	}

	/* ******************************************************
	 * データコピー処理
	 * ******************************************************
	 */

	err_flag = 0;
	complete = 0;
	retry_count = 0;					/*P1020835*/
	/*! 1回目のhvr_repli_cmd_print_progress_infoでは
	 *  必ず表示するように負の値を設定しておく
	 */
	last_percent   = -1;
	last_prog_time = 0;
	complete_size  = 0;

	/*! **              ***/
	/* sync繰り返し処理   */
	/*! **              ***/

	strncpy(sync_arg.repli_name, r_name,
	    HVR_MAX_REPLI_DEVICENAME);
	sync_arg.type = TYPE_SYNC_CONT;

	/* 1回のsyncサイズ(32Mバイト)をブロックカウントで設定 */
	sync_arg.blksize = (HVR_REPLI_CMD_SYNC_SIZE)/HVR_BLKSIZE;

	/* 同期化開始時のdiff_sizeを保存 */
	sv_diff_size = sync_arg.diff_size;
	while ((complete == 0) &&
	       (err_flag == 0)) {

		if (((flag & V_MASK) == V_MASK) &&
		    ((sync_arg.rc == RC_SYNC_INPROGRESS) ||
		     (sync_arg.rc == RC_SYNC_COPY_DONE))) {
			/* 現在の時間を採取する */
			pr_cur_time = time(NULL);
			gettimeofday(&current, NULL);
			/* 同期化の進捗を表示する */
			hvr_repli_cmd_print_progress_info(
			    sv_diff_size,
			    complete_size, &start, &current,
			    &last_percent, &last_prog_time, type);
		}

		sync_arg.rc = 0;		/* rcの初期化 */

/*P1020932 begin*/
		/* sync処理でのIOリトライが最後のリトライで
		 * あることをドライバへ通知するフラグを設定する。
		 * 最後のRC_EIOリトライでretry_lastを1にした後に、
		 * IOが正常終了した場合はretry_lastは0へ戻る。
		 */
		if (retry_count == HVR_CMD_SYNC_CONT_RETRY_CNT) {
			sync_arg.retry_last = 1;
		} else {
			sync_arg.retry_last = 0;
		}
/*P1020932 end*/

		rc = ioctl(control_fd, HVR_CTL_IOCTL_CMD_REPLI_SYNC, 
			   &sync_arg);
		/* ioctlでsync処理を行う */
		if (rc != 0) {
			sv_errno = errno;
			
			/* -v指定が有る場合改行を行う */
			HVR_CHECK_AND_STOP_VORBOSE(
			   flag, V_MASK);
			
			sync_following_err_info_msg(opt_fileid);
			
			/* ioctl失敗で終了 */
			switch (sv_errno) {
			case EINVAL:
				snprintf(err_string, sizeof(err_string),
					 "%d,%d",
					  sv_errno, (FILEID + __LINE__));
				hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
					HVR_MSGID_REPLI_MID2908,
					HVR_MSGSTR_REPLI_MID2908,
					HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
					HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
					err_string);      /* syslogへLOG_ERRで出力 */
				break;
			default:
				/*! その他エラー */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d",
					  sv_errno, __LINE__, FILEID);
				hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
					HVR_MSGID_REPLI_MID2990,
					HVR_MSGSTR_REPLI_MID2990,
					HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
					HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
					err_string);      /* syslogへLOG_ERRで出力 */
				break;
			}
			err_flag++;
			goto out1;
		}
		
		switch (sync_arg.rc) {
		case RC_SYNC_INPROGRESS:
			/* 成功（同期未完） */
			/* コピーが完了した容量を加算する */
			complete_size += sync_arg.sync_size;
			retry_count = 0;			/*P1020835*/
			type = TYPE_INPROGRESS;
			break;
		case RC_SYNC_COPY_DONE:
			/* 成功 (同期コピー完了、管理領域未更新) */
			/* コピーが完了したためコピー前の
			 * 差分の容量をコピーが完了した容量
			 * とする
			 */
			complete_size = sv_diff_size;
			type = TYPE_DONE;
			break;
		case RC_SYNC_COMPLETE:
			/* 成功（同期コピーと管理領域更新完了） */
			complete_size = r_status_arg.diff_size;
			complete++;
			HVR_CHECK_AND_STOP_VORBOSE(flag, V_MASK);
			break;
/*P1020835 begin*/
		case RC_EIO:
			/* IOエラーの場合は1s間隔3回リトライする */
			if (retry_count < HVR_CMD_SYNC_CONT_RETRY_CNT) {
				sleep(HVR_CMD_SYNC_CONT_INTERVAL_TIME);
				retry_count++;
				type = TYPE_INPROGRESS;
			} else {
				HVR_CHECK_AND_STOP_VORBOSE(
				   flag, V_MASK);
				err_flag++;
			}
			break;
/*P1020835 end*/
		default:
			/* その他のエラー発生（sync中断) */
			HVR_CHECK_AND_STOP_VORBOSE(
			   flag, V_MASK);
			err_flag++;
			break;
		}
	} /* while */

	/* -vオプション指定有りの場合、
	 * 同期化の完了時刻を表示する
	 */
	if ((complete != 0) && ((flag & V_MASK) == V_MASK)) {
		/* コピーの完了時刻を表示する */
		strftime(time_str, sizeof(time_str),
			 "%Y/%m/%d %H:%M:%S",
			 localtime(&pr_cur_time));
		printf("%s sync complete\n", time_str);
	}

	if ((sync_arg.rc != RC_SYNC_INPROGRESS) &&
	    (sync_arg.rc != RC_SYNC_COPY_DONE) &&
	    (sync_arg.rc != RC_SYNC_COMPLETE)) {
		sync_following_err_info_msg(opt_fileid);
	}

	/* hvr_sync_ioctl_msg関数を呼び出しメッセージを出力する */
	hvr_sync_ioctl_msg(&sync_arg, __LINE__);

	if (err_flag != 0) {
		if (sync_arg.rc == RC_SYNC_CHANGED_CFG) {
			/* RC_SYNC_CHANGED_CFGの場合は
			 * Warningなので正常終了
			 */
			rc = 0;
		} else {
			/* sync失敗。*/
			rc = -1;
		}
	} else {
		/* sync成功。*/
		/* syslogへsync完了のログを採取する */
		sync_complete_msg(opt_fileid);
		rc = 0;
	}

	close(devfd);
	close(control_fd);
	return(rc);

out1:
	/* 指定hvrRをcloseする */
	close(devfd);

	/* controlファイルをcloseする */
	close(control_fd);
	
	/* 返り値の設定 */
	if (sync_arg.rc == RC_SYNC_CHANGED_CFG) {
		/* RC_SYNC_CHANGED_CFGの場合は
		 * Warningなので正常終了
		 */
		rc = 0;
	} else {
		/* それ以外はエラー終了 */
		rc = -1;
	}
	return (rc);
}

/*# ******************************************************************
ioctl(HVR_REPLI_SYNCコマンド)のメッセージ出力用関数

返り値
 無し
 
ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
 ioctl(HVR_REPLI_SYNC)のメッセージ出力ルーチン
 sync_main()より呼び出される 
*********************************************************************/
void hvr_sync_ioctl_msg(
	struct hvr_repli_sync_arg *sync_arg,	/* i :ioctl発行時の
						 *    引数構造体
						 */
	int srclineno)				/* i :ソースの行番号 */
{
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
	
	/* sync_arg->rcの値に応じて、以下の処理を行う*/
	switch (sync_arg->rc) {
	/* 成功 (同期化未完) */
	case RC_SYNC_INPROGRESS:
	/* 成功 (同期コピー完了、管理領域未更新) */
	case RC_SYNC_COPY_DONE:
	/* 成功 (同期コピーと管理領域更新完了) */
	case RC_SYNC_COMPLETE:
		break;
	/* 擬似デバイスがない（sync中断)  */
	case RC_ENOENT:
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID2904,
			HVR_MSGSTR_REPLI_MID2904,
			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
				/* syslogへLOG_ERRで出力 */
		break;
	/* コピー先のVOLがない（sync中断)  */
	case RC_NOVOL:
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MIDSYNC2,
			HVR_MSGSTR_REPLI_MIDSYNC2,
			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
				/* syslogへLOG_ERRで出力 */
		break;
	/* 管理領域の更新に失敗（sync中断) */
	case RC_SYNC_EUPDATE:
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID2952,
			HVR_MSGSTR_REPLI_MID2952,
			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
				/* syslogへLOG_ERRで出力 */
		break;
	/* 擬似デバイスioエラー（sync中断) */
	case RC_EIO:
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID2944,
			HVR_MSGSTR_REPLI_MID2944,
			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
				/* syslogへLOG_ERRで出力 */
		break;
	/* アクセス制御状態がRWでない（sync中断) */
	case RC_ACCCTL_RDWR:
	/* habchdev rwのオンライン処理が実行された（sync中断)
	 * (一時的にアクセス制御状態がroまたはdisableになった)
	 */
	case RC_HAB_ONLINE_CONFLICT:
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID2968,
			HVR_MSGSTR_REPLI_MID2968,
			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
				/* syslogへLOG_ERRで出力 */
		break;
	/* オフラインのため継続できない（sync中断) */
	case RC_OFFLINE:
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID2926,
			HVR_MSGSTR_REPLI_MID2926,
			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
				/* syslogへLOG_ERRで出力 */
		break;
/*P1020810 begin*/
	/* online-disableのため継続できない（sync中断) */
	case RC_SYNC_ONLINE_DISABLE:
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID2928,
			HVR_MSGSTR_REPLI_MID2928,
			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
				/* syslogへLOG_ERRで出力 */
		break;
/*P1020810 end*/
	/* 擬似デバイスを構成するVOLがopen中（sync中断) */
	case RC_BUSY:
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID2914,
			HVR_MSGSTR_REPLI_MID2914,
			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
				/* syslogへLOG_ERRで出力 */
		break;
	/* メモリ不足 */
	case RC_ENOMEM:
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID2962,
			HVR_MSGSTR_REPLI_MID2962,
			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
			sync_arg->rc, 0, (FILEID + __LINE__));
				/* syslogへLOG_ERRで出力 */
		break;
	/* 既に同期中である */
	case RC_SYNC_EBUSY:
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID3128,
			HVR_MSGSTR_REPLI_MID3128,
			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
			sync_arg->rc, 0, (FILEID + __LINE__));
		break;
	/* 同期中にstale状態に変更された */
	case RC_SYNC_STALE:
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID3126,
			HVR_MSGSTR_REPLI_MID3126,
			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
			sync_arg->rc, 0, (FILEID + __LINE__));
		break;
	/* 同期中にレプリの構成が変更された */
	case RC_SYNC_CHANGED_CFG:
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID3124,
			HVR_MSGSTR_REPLI_MID3124,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_WARNING);
		break;
/*P1020970 begin*/
	case RC_HOST_DISCONNECT:
		/* 処理中に相手ホストが切り離された */
		fprintf(stderr, "KALVxxxx-E hvrrepli: The remote host was disconnected during processing.\n");
		break;
/*P1020970 end*/
/*P1021271 begin*/
	/*クラスタがReady状態ではない*/
	case RC_CLST_STATUS:
		fprintf(stderr, "KALVxxxx-E hvrrepli: Cluster status is not ready.\n");
		break;
/*P1021271 end*/
/*P1021412 begin*/
	/* デバイスが閉塞状態だった。または同期中に閉塞状態に変更された */
	case RC_BLOCKADE_RPL:
		fprintf(stderr, "KALVxxxx-E hvrrepli: Specified replication pseudo device is blockaded.\n");
		break;
/*P1021412 end*/
/*P1021416 begin*/
	/* 運用中同期のIO保留中の処理がタイムアウトした */
	case RC_TIMEDOUT:
		fprintf(stderr, "KALVxxxx-E hvrrepli: Operation timed out.\n");
		break;
/*P1021416 end*/
/*P1021475 begin*/
	/* 指定したhvrRのVOLが1つしか読み込めなかった */
	case RC_SYNC_READ_VOLNUM:
		fprintf(stderr, "KALVxxxx-E hvrrepli: The volume that belongs to specified pseudo device has configured in error condition.\n");	/*P1021506*/
		break;
/*P1021475 end*/
	/* 内部エラー発生（sync中断) */
	case RC_DSM_ERR:
	case RC_EINVAL:
	case RC_ERROR:
		snprintf(err_string, sizeof(err_string),
			 "%d,%d",
			  sync_arg->detail_errcode, (FILEID + __LINE__));
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID2908,
			HVR_MSGSTR_REPLI_MID2908,
			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
			err_string);      /* syslogへLOG_ERRで出力 */
		break;
//	case RC_MNGAREA_UPDATE_PENDING:
		/* delete/change -n実行後リブートしていない */
//		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID3156,
//			HVR_MSGSTR_REPLI_MID3156,
//			HVR_CMD_MSG_PUT_STDERR,
//			HVR_CMD_MSG_SYSLOG_PUT_YES,
//			LOG_ERR);
//		break;

	/* 引数に不正なスループットが指定されているときにコマンド側で
	 * エラーとするため、ioctl()でRC_SYNC_INVALID_THROUGHPUT,
	 * RC_SYNC_INVALID_THROUGHPUTが返ってきたときは内部エラーとする
	 */
//	case RC_SYNC_INVALID_THROUGHPUT:
//	case RC_SYNC_INVALID_THROUGHPUT_RELATION:
		/* defaultの処理へ進む。 */

 	case RC_INVALID_TYPE:
		/* ioctlのtype不正、defaultの処理へ進む。 */
	/* その他のエラー発生（sync中断) */
	default:
		snprintf(err_string, sizeof(err_string),
			 "%d,%d",
			  sync_arg->rc, (FILEID + __LINE__));
		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_MID2908,
			HVR_MSGSTR_REPLI_MID2908,
			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
			err_string);      /* syslogへLOG_ERRで出力 */
		break;
	}
	return;
}


/*# ******************************************************************
dirtyレコード領域クリア処理のメイン関数

返り値
 無し
 
ロック
 必須条件:	無し
 確保解放:	hvrrepli排他ロック
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
 dirtyレコード領域を有効レコード数0で更新する処理のメインルーチン
 -cオプション指定でsyncを実行した場合repli_sync()より呼び出される 
*********************************************************************/
//int dirtyclr_main(
//		char *r_name)		/* i :擬似デバイス名のポインタ */
//{
// 	int rc;
	
// 	struct 	hvr_repli_dirtyclr_arg	dirtyclr_arg;

// 	char	err_string[HVR_CMD_ERRSTRBUFSZ];	
// 		/* エラーメッセージ可変文字編集用バッファ */ 
		
// 	int	sv_errno;		/* errno保存用 */
// 	int	control_fd;		/* FileDescripter */
// 	int	repli_fd;		/* hvrrepliコマンド排他用 */
	
// 	/*! ******************************************************/
// 	/* hvrrepliコマンド同時実行抑止                         */
// 	/*! ******************************************************/

// 	repli_fd = open(HVR_REPLIFILE, O_RDONLY);
// 	if (repli_fd == -1) {
// 		sv_errno = errno;
// 		switch (sv_errno) {
// 		/* メモリ不足 */
// 		case ENOMEM:
// 			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 				HVR_MSGID_REPLI_MID2962,
// 				HVR_MSGSTR_REPLI_MID2962,
// 				HVR_CMD_MSG_PUT_STDERR, /*! stderrへ出力 */
// 				HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR,
// 				sv_errno, 0, (FILEID + __LINE__));
// 						/*! syslogへLOG_ERRで出力 */
// 			break;
// 		/* その他のエラー */
// 		default:
// 			snprintf(err_string, sizeof(err_string),
// 				"%d,%d,%d",
// 				sv_errno, __LINE__, FILEID);
// 			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 				HVR_MSGID_REPLI_MID2990,
// 				HVR_MSGSTR_REPLI_MID2990,
// 				HVR_CMD_MSG_PUT_STDERR, /*! stderrへ出力 */
// 				HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR,
// 				err_string);	/*! syslogへLOG_ERRで出力 */
// 			break;
// 		}
// 		/* out1へブランチし、エラー終了する */
// 		goto out1;
// 	}
// 	/* コマンドのロックが出来るまで待つ */
// 	rc = flock(repli_fd, LOCK_EX);
// 	if (rc == -1) {
// 		/*! ロック確保できなかった */
// 		sv_errno= errno;
// 		switch (sv_errno) {
// 		/* 割り込みで中断 */
// 		case EINTR:
// 			break;
// 		/* メモリ不足 */
// 		case ENOLCK:
// 			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 				HVR_MSGID_REPLI_MID2962,
// 				HVR_MSGSTR_REPLI_MID2962,
// 				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
// 				HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR,
// 				sv_errno, 0, (FILEID + __LINE__));
// 			break;
// 		/* 引数不正 */
// 		case EINVAL:
// 			/*! 引数不正の場合は内部エラーメッセージを出力 */
// 			snprintf(err_string, sizeof(err_string),
// 				"%d,%d",
// 				sv_errno, (FILEID + __LINE__));	
// 			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 				HVR_MSGID_REPLI_MID2908,
// 				HVR_MSGSTR_REPLI_MID2908,
// 				HVR_CMD_MSG_PUT_STDERR, /*! stderrへ出力 */
// 				HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR,
// 				err_string);	/*! syslogへLOG_ERRで出力 */
// 			break;
// 		/* Error occurred */
// 		default:
// 			snprintf(err_string, sizeof(err_string),
// 				"%d,%d,%d",
// 				sv_errno, __LINE__, FILEID);	
// 			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 				HVR_MSGID_REPLI_MID2990,
// 				HVR_MSGSTR_REPLI_MID2990,
// 				HVR_CMD_MSG_PUT_STDERR, /*! stderrへ出力 */
// 				HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR,
// 				err_string);	/*! syslogへLOG_ERRで出力 */
// 			break;
// 		}
// 		goto out2;
// 	}
	
// 	/*! ******************************************************/
// 	/* ioctlコマンド発行準備                                 */
// 	/*! ******************************************************/
// 	/* /proc/scsi/hvr/controlファイルをopenする */
// 	control_fd = open(HVR_CONTROLFILE, O_RDONLY);
// 	/* controlファイルのopenの返り値を確認する */
// 	if (control_fd == -1) {
// 		/*! open失敗 */
// 		sv_errno = errno;
// 		switch (sv_errno) {
// 		/* メモリ不足エラー */
// 		case ENOMEM:
// 			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 				HVR_MSGID_REPLI_MID2962,
// 				HVR_MSGSTR_REPLI_MID2962,
// 				HVR_CMD_MSG_PUT_STDERR, /*! stderrへ出力 */
// 				HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR,
// 				sv_errno, 0, (FILEID + __LINE__));
// 						/*! syslogへLOG_ERRで出力 */
// 			break;
// 		/* その他のエラー */
// 		default:
// 			snprintf(err_string, sizeof(err_string),
// 				"%d,%d,%d",
// 				sv_errno, __LINE__ , FILEID);	
// 			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 				HVR_MSGID_REPLI_MID2990,
// 				HVR_MSGSTR_REPLI_MID2990,
// 				HVR_CMD_MSG_PUT_STDERR, /*! stderrへ出力 */
// 				HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR,
// 				err_string);	/*! syslogへLOG_ERRで出力 */
// 			break;
// 		}
// 		goto out2;
// 	}
	
// 	/*! **************************************************/
// 	/* dirtyレコード領域を有効レコード数0で更新する      */
// 	/* ***************************************************/
// 	/* ioctl(HVR_REPLI_DIRTYCLR)の引数を設定する */
// 	memset(&dirtyclr_arg, 0, sizeof(struct hvr_repli_dirtyclr_arg));
// 	strncpy(dirtyclr_arg.repli_cfg_name,
// 	    r_name, HVR_MAX_DEVNAME);
// 	/* typeはTYPE__DIRTY_CLEARを設定 */
// 	dirtyclr_arg.type = TYPE_DIRTY_CLEAR;

// 	/* ioctl(HVR_REPLI_DIRTYCLR)を発行する */
// 	rc = ioctl(control_fd, HVR_REPLI_DIRTYCLR, &dirtyclr_arg);
// 	/* ioctlの成否を確認する */
// 	if (rc != 0) {
// 		/*! ioctlがエラー終了した場合 */
// 		sv_errno = errno;
// 		switch (sv_errno) {
// 		/* 内部矛盾エラー */
// 		case EINVAL:
// 			snprintf(err_string, sizeof(err_string),
// 				"%d,%d",
// 				sv_errno, (FILEID + __LINE__));	
// 			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 				HVR_MSGID_REPLI_MID2908,
// 				HVR_MSGSTR_REPLI_MID2908,
// 				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
// 				HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR,
// 				err_string);	/* syslogへLOG_ERRで出力 */
// 			break;
// 		/* Error occurred */
// 		default:
// 			snprintf(err_string, sizeof(err_string),
// 				"%d,%d,%d",
// 				sv_errno, __LINE__, FILEID);	
// 			hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 				HVR_MSGID_REPLI_MID2990,
// 				HVR_MSGSTR_REPLI_MID2990,
// 				HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
// 				HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR,
// 				err_string);	/* syslogへLOG_ERRで出力 */
// 			break;
// 		}
// 		goto out3;
// 	}

// 	/* HVR_REPLI_DIRTYCLRコマンドの成否を確認する */
// 	switch (dirtyclr_arg.rc) {
// 	/* 成功 */	
// 	case RC_SUCCESS:
// 		break;
// 	/* ミラーリング用擬似デバイスが存在しない */
// 	case RC_ENOENT:
// 		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 			HVR_MSGID_REPLI_MID2904,
// 			HVR_MSGSTR_REPLI_MID2904,
// 			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
// 			HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR);
// 					/* syslogへLOG_ERRで出力 */
// 		break;
// 	/* アクセス制御状態がrwでない */
// 	case RC_ACCCTL_RDWR:
// 	/* habchdev rwのオンライン処理が実行された
// 	 * (一時的にアクセス制御状態がroまたはdisableになった)
// 	 */
// 	case RC_HAB_ONLINE_CONFLICT:
// 		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 			HVR_MSGID_REPLI_MID2968,
// 			HVR_MSGSTR_REPLI_MID2968,
// 			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
// 			HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR);
// 					/* syslogへLOG_ERRで出力 */
// 		break;
// 	/* オフラインである */
// 	case RC_OFFLINE:
// 		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 			HVR_MSGID_REPLI_MID2926,
// 			HVR_MSGSTR_REPLI_MID2926,
// 			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
// 			HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR);
// 					/* syslogへLOG_ERRで出力 */
// 		break;
// 	/* ミラーリング用擬似デバイスを構成するLU数が不正 */
// 	case RC_CLEAR_LUNUM:
// 		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 			HVR_MSGID_REPLI_MID3110,
// 			HVR_MSGSTR_REPLI_MID3110,
// 			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
// 			HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR);
// 					/* syslogへLOG_ERRで出力 */
// 		break;
// 	/* ミラーリング用擬似デバイスのrepli_statusが不正 */
// 	case RC_CLEAR_BAD_MSTATUS:
// 		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 			HVR_MSGID_REPLI_MID3112,
// 			HVR_MSGSTR_REPLI_MID3112,
// 			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
// 			HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR);
// 					/* syslogへLOG_ERRで出力 */
// 		break;
// 	/* ミラーリング用擬似デバイスを構成するLUが閉塞している */
// 	case RC_BLOCKADE_LU:
// 		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 			HVR_MSGID_REPLI_MID2956,
// 			HVR_MSGSTR_REPLI_MID2956,
// 			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
// 			HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR);
// 					/* syslogへLOG_ERRで出力 */
// 		break;
// 	/* 自己整合性回復機能が無効である */
// 	case RC_CLEAR_NO_SELF_RECV:
// 		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 			HVR_MSGID_REPLI_MID3130,
// 			HVR_MSGSTR_REPLI_MID3130,
// 			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
// 			HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR);
// 					/* syslogへLOG_ERRで出力 */
// 		break;
// 	/* 管理領域の更新に失敗した */
// 	case RC_CLEAR_EUPDATE:
// 		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 			HVR_MSGID_REPLI_MID2952,
// 			HVR_MSGSTR_REPLI_MID2952,
// 			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
// 			HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR);
// 					/* syslogへLOG_ERRで出力 */
// 		break;
// 	/* コマンド実行中にI/Oエラーが発生した */
// 	case RC_EIO:
// 		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 			HVR_MSGID_REPLI_MID2944,
// 			HVR_MSGSTR_REPLI_MID2944,
// 			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
// 			HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR);
// 					/* syslogへLOG_ERRで出力 */
// 		break;
// 	/* メモリ不足が発生した */
// 	case RC_ENOMEM:
// 		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 			HVR_MSGID_REPLI_MID2962,
// 			HVR_MSGSTR_REPLI_MID2962,
// 			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
// 			HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR,
// 			dirtyclr_arg.rc, 0, (FILEID + __LINE__));
// 					/* syslogへLOG_ERRで出力 */
// 		break;
// 	/* delete/change -n実行後リブートしていない */
// 	case RC_MNGAREA_UPDATE_PENDING:
// 		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 			HVR_MSGID_REPLI_MID3156,
// 			HVR_MSGSTR_REPLI_MID3156,
// 			HVR_CMD_MSG_PUT_STDERR,
// 			HVR_CMD_MSG_SYSLOG_PUT_YES,
// 			LOG_ERR);
// 		break;
// 	/* HSRVL_REPLI_DIRTYCLRコマンドで内部矛盾を検出した */
// 	case RC_ERROR:
// 		snprintf(err_string, sizeof(err_string),
// 			"%d,%d",
// 			dirtyclr_arg.detail_errcode,
// 			(FILEID + __LINE__));	
// 		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 			HVR_MSGID_REPLI_MID2908,
// 			HVR_MSGSTR_REPLI_MID2908,
// 			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
// 			HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR,
// 			err_string);	/* syslogへLOG_ERRで出力 */
// 		break;
// 	/* 内部エラー発生 */
// 	default:
// 	/*! RC_INVALID_TYPEの場合、typeに指定した値が誤っている */
// 	/*! また、これら以外の返り値が設定されていた場合も内部矛盾とする */
// 		snprintf(err_string, sizeof(err_string),
// 			"%d,%d",
// 			dirtyclr_arg.rc,(FILEID + __LINE__));	
// 		hvr_repli_cmd_emsg(CMD_NAME_HVRREPLI,
// 			HVR_MSGID_REPLI_MID2908,
// 			HVR_MSGSTR_REPLI_MID2908,
// 			HVR_CMD_MSG_PUT_STDERR, /* stderrへ出力 */
// 			HVR_CMD_MSG_SYSLOG_PUT_YES,LOG_ERR,
// 			err_string);	/* syslogへLOG_ERRで出力 */
// 		break;
// 	}
	
// 	/* 返り値の設定 */
// 	if(dirtyclr_arg.rc != RC_SUCCESS) {
// 		rc = 1;
// 	}
	
// 	/* procファイルをcloseする */
// 	close(control_fd);
// 	/* コマンド排他用のファイルロックを解除する */
// 	close(repli_fd);
	
// 	return (rc);
// out3:
// 	close(control_fd);
// out2:
// 	close(repli_fd);
// out1:
// 	return (1);
//	return (0);
//}
