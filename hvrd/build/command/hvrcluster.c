/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


const char copyright[] =
"Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511\n";

const char license[] =
"Licensed Material of Hitachi, Ltd.\n\
Reproduction, use, modification or disclosure otherwise than\n\
permitted in the License Agreement is strictly prohibited.\n";

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <nl_types.h>		/*P1010118*/
#include <syslog.h>		/*P1010118*/

#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"	/*P1010118*/

/*! hvrclusterコマンドmain処理用構造体への値設定 */
struct hvr_cmd_operation	operation_list[] = {
	{"activate",	"activate",	HVR_CLU_OPE_ACTIVATE},
	{"deactivate",	"deactivate",	HVR_CLU_OPE_DEACTIVATE},
	{"list",	"ls",		HVR_CLU_OPE_LIST},	/*P1010118*/
	{"status",	"status",	HVR_CLU_OPE_STATUS},
	{"reconnect",	"reconnect",	HVR_CLU_OPE_RECONNECT},	/*P1021203*/
	{NULL,		NULL,		-1}
};

/* メッセージカタログ記述子はグローバル変数とする。 */
nl_catd 	hvr_cmd_hvr_cd;		/* メッセージカタログ記述子 */	/*P1010118*/

#define FILEID	HVR_FILEID_CLU_MAIN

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


	/* hvrclusterコマンドの使用方法を標準エラー出力
	 * (メッセージカタログ使用)に出力する
	 * Usage: hvrcluster -o オペレーション名 [Argument ...]
	 */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrcluster -o {activate | deactivate | reconnect | list | ls | status} [Argument ...]\n" /*P1010118*//*P1021203*/
		);
//	hvr_cmd_emsg(CMD_NAME_HVRCLUSTER,
//		HVR_MSGID_CLUSTER_MID2704,
//		HVR_MSGSTR_CLUSTER_MID2704,
//		HVR_CMD_MSG_PUT_STDERR,
//		HVR_CMD_MSG_SYSLOG_PUT_NO,
//		LOG_INFO);

	return;
}

/*# ****************************************************************************
main関数

返り値
   0 :		正常終了
 非0 :		異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*******************************************************************************/
int main(
	int argc,		/* i : 引数の個数 */
	char *argv[])		/* i : 引数の配列 */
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
	hvr_cmd_hvr_cd = catopen(HVR_CATALOG, 0);		/*P1010118*/

	alloc_size = argc*sizeof(char *);
	argv_work = (char **)malloc(alloc_size);
	if (argv_work == NULL) {
		/* メモリ不足 */
		fprintf(stderr, 
			"KALVxxxx-E hvrcluster: Cannot allocate memory. errcode=%d,%d,%d\n" ,
			ENOMEM, alloc_size, (FILEID + __LINE__));
//		hvr_cmd_emsg(CMD_NAME_HVRCLUSTER,
//			HVR_MSGID_CLUSTER_MID2706,
//			HVR_MSGSTR_CLUSTER_MID2706,
//			HVR_CMD_MSG_PUT_STDERR,
//			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
//			ENOMEM, alloc_size, (FILEID + __LINE__));

		/* メッセージカタログをクローズする。 */
		catclose(hvr_cmd_hvr_cd);			/*P1010118*/
		exit (1);
	}

	/* hvr_cmd_get_opname()の中のgetopt()で、argv[]の内容が
	 * 入れ替わる可能性があるため、ワーク用の領域にコピーする。
	 */
	for (i = 0; i < argc; i++) {
		argv_work[i] = argv[i];
	}

	/* 引数のチェック */
	operation = hvr_cmd_get_opname(argc, argv_work, "o:");

	/*! 引数を指定する場合としない場合があるオプションは、
	 * 指定しないオプションとして(コロンを付けずに)関数
	 * の第3引数に指定すること。
	 */
	/*! hvrclusterでは-oの引数に指定された内容の妥当性のみを
	 *  確認するため、hvr_cmd_get_opnameの第3引数に
	 *  は"o:"のみを指定している。
	 */

	if (operation == NULL) {
		/* 書式不正とする。 */
//		rc = hvr_cmd_put_cmdline(argc, argv, hvr_cmd_hvr_cd);
		hvr_cmd_emsg(CMD_NAME_HVRCLUSTER,		/*P1010118*/
			HVR_MSGID_CLUSTER_ESYNTAX,		/*P1010118*/
			HVR_MSGSTR_CLUSTER_ESYNTAX,		/*P1010118*/
			HVR_CMD_MSG_PUT_STDERR,			/*P1010118*/
			HVR_CMD_MSG_SYSLOG_PUT_YES,		/*P1010118*/
			LOG_ERR);				/*P1010118*/
		/* usageを表示(usage_main()関数呼び出し) */
		usage_main();
		/* メッセージカタログをクローズする。 */
		catclose(hvr_cmd_hvr_cd);			/*P1010118*/
		free(argv_work);				/*P0000030*/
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

	/* 状態を表示するオペレーション(status)以外は
	 * コマンドラインを出力する。
	 */
//	if (operation_no != 1) {
//		rc = hvr_cmd_put_cmdline(
//		     argc, argv, hvr_cmd_hvr_cd);
//	}

	if (rc == 0) {
		/* 実行権限のチェック */
		if ((operation_no != -1) &&			/*P1010118*/
		    (operation_no != HVR_CLU_OPE_LIST) &&	/*P1010118*/
		    (operation_no != HVR_CLU_OPE_STATUS)) {	/*P1010118*/
			uid = getuid();
			if (uid != 0) {
				/* 実行権限エラー */
				fprintf(stderr, 
					"KALVxxxx-E hvrcluster: Permission denied.\n"
				);
//				hvr_cmd_emsg(CMD_NAME_HVRCLUSTER,
//					HVR_MSGID_CLUSTER_MID2700,
//					HVR_MSGSTR_CLUSTER_MID2700,
//					HVR_CMD_MSG_PUT_STDERR,
//					HVR_CMD_MSG_SYSLOG_PUT_YES,
//					LOG_ERR);
				/* メッセージカタログをクローズする。 */
				catclose(hvr_cmd_hvr_cd);	/*P1010118*/
				free(argv_work);		/*P0000030*/
				exit (1);
			}
		}

		/* 各オペレーション毎の関数を呼ぶ */
		switch (operation_no) {
		case HVR_CLU_OPE_ACTIVATE:
			/* activateオペレーション */
			rc = clu_activate(argc, argv);
			break;
/*P1010118 begin */
		case HVR_CLU_OPE_DEACTIVATE:
			/* deactivateオペレーション */
			rc = clu_deactivate(argc, argv);
			break;
		case HVR_CLU_OPE_LIST:
			/* listオペレーション */
			rc = clu_list(argc, argv);
			break;
		case HVR_CLU_OPE_STATUS:
			/* statusオペレーション */
			rc = clu_status(argc, argv);
			break;
/*P1010118 end */
		case HVR_CLU_OPE_RECONNECT:			/*P1021203*/
			/* reconnectオペレーション */		/*P1021203*/
			rc = clu_reconnect(argc, argv);		/*P1021203*/
			break;					/*P1021203*/
		default:
			/* -o指定不正 */
			/* 書式不正とする。 */
			hvr_cmd_emsg(CMD_NAME_HVRCLUSTER,	/*P1010118*/
				HVR_MSGID_CLUSTER_ESYNTAX,	/*P1010118*/
				HVR_MSGSTR_CLUSTER_ESYNTAX,	/*P1010118*/
				HVR_CMD_MSG_PUT_STDERR,		/*P1010118*/
				HVR_CMD_MSG_SYSLOG_PUT_YES,	/*P1010118*/
				LOG_ERR);			/*P1010118*/
			/* usageを表示(usage_main()関数呼び出し) */
			usage_main();
			/* メッセージカタログをクローズする。 */
			catclose(hvr_cmd_hvr_cd);		/*P1010118*/
			free(argv_work);			/*P0000030*/
			exit (1);
		}
	}

	/* コマンド仕様にあわせ、異常時は1を設定する */
	if (rc != 0) {
		/* reconnectは返り値0、1、2を返すため、clu_reconnectの結果を返す。
		 * reconnect以外は返り値0、1のため、rcが非0の場合、1を返す。
	 	 */						/*P1021203*/
		if (operation_no != HVR_CLU_OPE_RECONNECT) {	/*P1021203*/
			rc = 1;					/*P1021203*/
		}						/*P1021203*/
	}

	/* メッセージカタログをクローズする。 */
	catclose(hvr_cmd_hvr_cd);				/*P1010118*/
	free(argv_work);					/*P0000030*/
	return (rc);
}
