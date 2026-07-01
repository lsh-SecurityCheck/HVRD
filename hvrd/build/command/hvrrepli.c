/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <nl_types.h>	/*P1010118*/
#include <syslog.h>	/*P1010118*/

#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"	/*P1010118*/

const char copyright[] =
"Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511\n";

const char license[] =
"Licensed Material of Hitachi, Ltd.\n\
Reproduction, use, modification or disclosure otherwise than\n\
permitted in the License Agreement is strictly prohibited.\n";

/*! hvrrepliコマンド オペレーション一覧 */
struct hvr_cmd_operation operation_list[] = {
	{"enable",	"enable",	HVR_REPLI_OPE_ENABLE},
	{"disable",	"disable",	HVR_REPLI_OPE_DISABLE},
	{"create",	"create",	HVR_REPLI_OPE_CREATE},
	{"delete",	"del",		HVR_REPLI_OPE_DELETE},
	{"add", 	"add",		HVR_REPLI_OPE_ADD},
	{"remove",	"rm",		HVR_REPLI_OPE_REMOVE},
	{"online",	"on",		HVR_REPLI_OPE_ONLINE},
	{"offline",	"off",		HVR_REPLI_OPE_OFFLINE},
	{"sync",	"sync",		HVR_REPLI_OPE_SYNC},
	{"list",	"ls",		HVR_REPLI_OPE_LIST},
	{"compare",	"cmp",		HVR_REPLI_OPE_COMPARE},
	{"config",	"config",	HVR_REPLI_OPE_CONFIG},
	{"unconfig",	"unconfig",	HVR_REPLI_OPE_UNCONFIG},
	{"stale",	"stale",	HVR_REPLI_OPE_STALE},	/*P1020690*/
	// {"change",	"ch",		HVR_REPLI_OPE_CHANGE},
	{NULL,		NULL,		-1}
};

/* メッセージカタログ記述子はグローバル変数とする。 */
nl_catd 	hvr_cmd_hvr_cd;		/* メッセージカタログ記述子 */	/*P1010118*/

/* オープンチェックリトライ用のリトライカウンタ */
int	hvr_open_check_retry_count = 0;

#define FILEID	HVR_FILEID_REPLI_MAIN

void usage_main(void);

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
void usage_main(void)
{

	/* hvrrepliコマンドの使用方法を標準エラー出力
	 * (メッセージカタログ使用)に出力する
	 * Usage: hvrrepli -o オペレーション名 [Argument ...]
	 */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrrepli -o {enable | create | add | sync | remove | rm | delete | del | disable | list | ls | online | on | offline | off | stale | config | unconfig} [Argument ...]\n"	/*P1010118*//*P1010123*//*P1020690*/
		);
//	hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//		HVR_MSGID_REPLI_MID2804,
//		HVR_MSGSTR_REPLI_MID2804,
//		HVR_CMD_MSG_PUT_STDERR,
//		HVR_CMD_MSG_SYSLOG_PUT_NO,
//		LOG_INFO);

	return;
}


/*# ****************************************************************************
main関数

返り値
 0	正常終了
 非0	異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
 無し
*******************************************************************************/
int main(
	int argc,		/* i  : 引数の個数		*/
	char *argv[])		/* i  : 引数の配列		*/
{
	char	*operation;	/*! -oで指定したオペレーション */
	int	operation_no;	/*! オペレーションに対応する番号 */
	int	rc;		/*! 返り値 */
	int	uid;		/*! 実行権限確認用 */
	int	i;		/*! ループカウンタ */
	int	cmp_rc1;	/*! operation_list.op1比較リターンコード */
	int	cmp_rc2;	/*! operation_list.op2比較リターンコード */
	int	alloc_size;	/*! argv[]を退避する領域のサイズ */
	char	**argv_work;	/*! argv[]を退避する領域 */


	rc = 0;

	/* メッセージカタログをオープンする。 */
	/*! カタログオープンに失敗した場合は、デフォルトメッセージを使用する。 */
	/*! 第2引数の0はLANG環境変数を使用するという意味 */
	hvr_cmd_hvr_cd = catopen(HVR_CATALOG, 0);	/*P1010118*/

	alloc_size = argc*sizeof(char *);
	argv_work = (char **)malloc(alloc_size);
	if (argv_work == NULL) {
		/* メモリ不足 */
		fprintf(stderr, 
			"KALVxxxx-E hvrrepli: Cannot allocate memory. errcode=%d,%d,%d\n" ,
			ENOMEM, alloc_size, (FILEID + __LINE__));
//		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID2962,
//			HVR_MSGSTR_REPLI_MID2962,
//			HVR_CMD_MSG_PUT_STDERR,
//			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
//			ENOMEM, alloc_size, (FILEID + __LINE__));

		/* メッセージカタログをクローズする。 */
		catclose(hvr_cmd_hvr_cd);		/*P1010118*/
		exit (1);
	}

	/* hvr_cmd_get_opname()の中のgetopt()で、argv[]の内容が
	 * 入れ替わる可能性があるため、ワーク用の領域にコピーする。
	 */
	for (i = 0; i < argc; i++) {
		argv_work[i] = argv[i];
	}

	/* 引数のチェック */
	operation = hvr_cmd_get_opname(argc, argv_work, 
		"o:");
	/*! 引数を指定する場合としない場合があるオプションは、
	 * 指定しないオプションとして(コロンを付けずに)関数
	 * の第3引数に指定すること。
	 */
	/*! hvrrepliでは-oの引数に指定された内容の妥当性のみを
	 *  確認するため、hvr_cmd_get_opnameの第3引数に
	 *  は"o:"のみを指定している。
	 */

	if (operation == NULL) {
		/* 書式不正とする。 */
//		rc = hvr_cmd_put_cmdline(
//		     argc, argv, hvr_cmd_hvr_cd);

		hvr_cmd_emsg(CMD_NAME_HVRREPLI,		/*P1010118*/
			HVR_MSGID_REPLI_ESYNTAX,	/*P1010118*/
			HVR_MSGSTR_REPLI_ESYNTAX,	/*P1010118*/
			HVR_CMD_MSG_PUT_STDERR,		/*P1010118*/
			HVR_CMD_MSG_SYSLOG_PUT_YES,	/*P1010118*/
			LOG_ERR);			/*P1010118*/
		/* usageを表示(usage_main()関数呼び出し) */
		usage_main();
		/* メッセージカタログをクローズする。 */
		catclose(hvr_cmd_hvr_cd);		/*P1010118*/
		free(argv_work);				/*P0000031*/
		exit (1);
	}

	/* オペレーション名のチェック(無効時は-1が設定される) */
	/* -oに従った関数を呼び出す処理実行 */
	operation_no = -1;
	i = 0;
	while ((operation_list[i].op1 != NULL) &&
		(operation_no == -1)) {
		cmp_rc1 = strncmp(operation_list[i].op1,
				  operation,
				  strlen(operation_list[i].op1) + 1);
		cmp_rc2 = strncmp(operation_list[i].op2,
				  operation,
				  strlen(operation_list[i].op2) + 1);
		if ((cmp_rc1 == 0) || (cmp_rc2 == 0)) {
			/* 有効なオペレーション */
			operation_no = operation_list[i].operation_no;
			break;
		}
		i++;
	}

	/* 状態を表示するオペレーション(list)以外は
	 * コマンドラインを出力する。
	 */
//	if (operation_no != HVR_REPLI_OPE_LIST) {
//		rc = hvr_cmd_put_cmdline(
//		     argc, argv, hvr_cmd_hvr_cd);
//	}
	
	if (rc == 0) {
		/* 実行権限のチェック */
		/* listは権限チェック不要。不正オペレーション名については、
		 * 次の処理でエラーになるため、本処理はそのまま通過させる
		 */
		if ((operation_no != -1) &&
		    (operation_no != HVR_REPLI_OPE_LIST)) {
			uid = getuid();
			if (uid != ROOT_UID) {
				/* 実行権限エラー */
				fprintf(stderr, 
					"KALVxxxx-E hvrrepli: Permission denied.\n");
//				hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//					HVR_MSGID_REPLI_MID2800,
//					HVR_MSGSTR_REPLI_MID2800,
//					HVR_CMD_MSG_PUT_STDERR,
//					HVR_CMD_MSG_SYSLOG_PUT_YES,
//					LOG_ERR);
				/* メッセージカタログをクローズする。 */
				catclose(hvr_cmd_hvr_cd);	/*P1010118*/
				free(argv_work);		/*P0000031*/
				exit (1);
			}
		}

		/* 各オペレーション毎の関数を呼ぶ */
		switch (operation_no) {
		case HVR_REPLI_OPE_ENABLE:
			/* enableオペレーション */
			rc = repli_enable(argc, argv);
			break;

/*P1010118 begin*/
		case HVR_REPLI_OPE_DISABLE:
			/* disableオペレーション */
			rc = repli_disable(argc, argv);
			break;
/*P1010118 end*/

		case HVR_REPLI_OPE_CREATE:
			/* createオペレーション */
			rc = repli_create(argc, argv);
			/* 戻り値が2の場合、そのままの値をコマンドの
			 * 戻り値として返す。
			 */
			if (rc == 2) {
				catclose(hvr_cmd_hvr_cd);	/*P1010118*/
				free(argv_work);		/*P0000031*/
				exit (rc);
			}
			break;

/*P1010118 begin*/
		case HVR_REPLI_OPE_DELETE:
			/* deleteオペレーション */
			rc = repli_delete(argc, argv);
			break;
/*P1010118 end*/

		case HVR_REPLI_OPE_ADD:
			/* addオペレーション */
			rc = repli_add(argc, argv);
			break;

/*P1010118 begin*/
		case HVR_REPLI_OPE_REMOVE:
			/* removeオペレーション */
			rc = repli_remove(argc, argv);
			break;
/*P1010118 end*/

		case HVR_REPLI_OPE_ONLINE:
			/* onlineオペレーション */
			rc = repli_online(argc, argv);
			break;

/*P1010118 begin*/
		case HVR_REPLI_OPE_OFFLINE:
			/* offlineオペレーション */
			rc = repli_offline(argc, argv);
			break;
/*P1010118 end*/
/*P1010123 begin*/
		case HVR_REPLI_OPE_SYNC:
			/* syncオペレーション */
			rc = repli_sync(argc, argv);
			break;
/*P1010123 end*/
/*P1010118 begin*/
		case HVR_REPLI_OPE_LIST:
			/* listオペレーション */
			rc = repli_list(argc, argv);
			break;
/*P1010118 end*/

//		case HVR_REPLI_OPE_COMPARE:
//			/* compareオペレーション */
//			/*! compareオペレーションは
//			 *  他オペレーションと返り値が
//			 *  異なるため、repli_compare側で
//			 *  全て設定している。
//			 *  0 : 成功(内容一致)
//			 *  1 : 失敗
//			 *  2 : 成功(内容不一致)
//			 */
//			rc = repli_compare(argc, argv);
//			break;

		case HVR_REPLI_OPE_CONFIG:
			/* configオペレーション */
			rc = repli_config(argc, argv);
			break;
/*P1010118 begin*/
		case HVR_REPLI_OPE_UNCONFIG:
			/* unconfigオペレーション */
			rc = repli_unconfig(argc, argv);
			break;
/*P1010118 end*/
/*P1020690 begin*/
		case HVR_REPLI_OPE_STALE:
			/* staleオペレーション */
			rc = repli_stale(argc, argv);
			break;
/*P1020690 end*/
//		case HVR_REPLI_OPE_CHANGE:
//			/* changeオペレーション */
//			rc = repli_change(argc, argv);
//			break;

		default:
			/* -o指定不正 */
			/* 書式不正とする。 */
			hvr_cmd_emsg(CMD_NAME_HVRREPLI,		/*P1010118*/
				HVR_MSGID_REPLI_ESYNTAX,	/*P1010118*/
				HVR_MSGSTR_REPLI_ESYNTAX,	/*P1010118*/
				HVR_CMD_MSG_PUT_STDERR,		/*P1010118*/
				HVR_CMD_MSG_SYSLOG_PUT_YES,	/*P1010118*/
				LOG_ERR);			/*P1010118*/
			/* usageを表示(usage_main()関数呼び出し) */
			usage_main();
			/* メッセージカタログをクローズする。 */
			catclose(hvr_cmd_hvr_cd);		/*P1010118*/
			free(argv_work);			/*P0000031*/
			exit (1);
		}
	}
	
	/* コマンド仕様にあわせ、異常時は1を設定する */
	if (rc != 0) {
		/* compare以外は異常時の処理を実行する。
		 * (compareはrepli_compareの結果をそのまま設定するため
	 	* この処理は実行しない。)
	 	*/
		if (operation_no != HVR_REPLI_OPE_COMPARE) {
			rc = 1;
		}
	}

	/* メッセージカタログをクローズする。 */
	catclose(hvr_cmd_hvr_cd);				/*P1010118*/

	free(argv_work);					/*P0000031*/
	return (rc);
}


