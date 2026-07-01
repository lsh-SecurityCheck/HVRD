/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1010118 add file */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <nl_types.h>
#include <syslog.h>

#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"

const char copyright[] =
"Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511\n";

const char license[] =
"Licensed Material of Hitachi, Ltd.\n\
Reproduction, use, modification or disclosure otherwise than\n\
permitted in the License Agreement is strictly prohibited.\n";

/*! hvrdevctlコマンド オペレーション一覧 */
struct hvr_cmd_operation operation_list[] = {
	{"blockade",	"blk",		HVR_DEVCTL_OPE_BLK},
	{"unblockade",	"unblk",	HVR_DEVCTL_OPE_UNBLK},
	{"list",	"ls",		HVR_DEVCTL_OPE_LIST},
	{NULL,		NULL,		-1}
};

/* メッセージカタログ記述子はグローバル変数とする。 */
nl_catd 	hvr_cmd_hvr_cd;		/* メッセージカタログ記述子 */

#define FILEID	HVR_FILEID_DEVCTL_MAIN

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


	/* hvrdevctlコマンドの使用方法を標準エラー出力
	 * (メッセージカタログ使用)に出力する
	 * Usage: hvrdevctl -o オペレーション名 [Argument ...]
	 */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrdevctl -o  {list | ls | blockade | blk | unblockade | unblk} [Argument ...]\n"
		);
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
	int argc,		/* i  : 引数の個数 */
	char *argv[])		/* i  : 引数の配列 */
{
	char *operation;	/*! -oで指定したオペレーション */
	char **argv_work;	/*! argv[]を退避する領域 */
	int operation_no;	/*! オペレーションに対応する番号 */
	int rc;			/*! 返り値 */
	int uid;		/*! 実行権限確認用 */
	int i;			/*! ループカウンタ */
	int cmp_rc1;		/*! operation_list.op1比較用 */
	int cmp_rc2;		/*! operation_list.op2比較用 */
	int alloc_size;		/*! argv[]を退避する領域のサイズ */


	rc = 0;

	/* メッセージカタログをオープンする。 */
	/*! カタログオープンに失敗した場合は、デフォルトメッセージを使用する。 */
	/*! 第2引数の0はLANG環境変数を使用するという意味 */
	hvr_cmd_hvr_cd = catopen(HVR_CATALOG, 0);

	alloc_size = argc*sizeof(char *);
	argv_work = (char **)malloc(alloc_size);
	if (argv_work == NULL) {
		/* メモリ不足 */
		fprintf(stderr, 
			"KALVxxxx-E hvrdevctl: Cannot allocate memory. errcode=%d,%d,%d\n" ,
			ENOMEM, alloc_size, (FILEID + __LINE__));

		/* メッセージカタログをクローズする。 */
		catclose(hvr_cmd_hvr_cd);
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
	/*! hvrdevctlでは-oの引数に指定された内容の妥当性のみを
	 *  確認するため、hvr_cmd_get_opnameの第3引数には
	 *  "o:"のみを指定している。
	 */

	if (operation == NULL) {
		/* 書式不正とする。 */
//		rc = hvr_cmd_put_cmdline(argc, argv, hvr_cmd_hvr_cd);
		hvr_cmd_emsg(CMD_NAME_HVRDEVCTL,
			HVR_MSGID_DEVCTL_ESYNTAX,
			HVR_MSGSTR_DEVCTL_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_YES,
			LOG_ERR);
		/* usageを表示(usage_main()関数呼び出し) */
		usage_main();
		/* メッセージカタログをクローズする。 */
		catclose(hvr_cmd_hvr_cd);
		free(argv_work);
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

	if (rc == 0) {
		/* 実行権限のチェック */
		/* listは権限チェック不要。不正オペレーション名については、
		 * 次の処理でエラーになるため、本処理はそのまま通過させる
		 */
		if ((operation_no != -1) &&
		    (operation_no != HVR_DEVCTL_OPE_LIST)) {
			uid = getuid();
			if (uid != ROOT_UID) {
				/* 実行権限エラー */
				fprintf(stderr, 
					"KALVxxxx-E hvrdevctl: Permission denied.\n");
				/* メッセージカタログをクローズする。 */
				catclose(hvr_cmd_hvr_cd);
				free(argv_work);
				exit (1);
			}
		}

		/* 各オペレーション毎の関数を呼ぶ */
		switch (operation_no) {
		case HVR_DEVCTL_OPE_BLK:
			/* blockadeオペレーション */
			rc = devctl_blockade(argc, argv);
			break;
		case HVR_DEVCTL_OPE_UNBLK:
			/* unblockadeオペレーション */
			rc = devctl_unblockade(argc, argv);
			break;
		case HVR_DEVCTL_OPE_LIST:
			/* listオペレーション */
			rc = devctl_list(argc, argv);
			break;
		default:
			/* -o指定不正 */
			/* 書式不正とする。 */
			hvr_cmd_emsg(CMD_NAME_HVRDEVCTL,
				HVR_MSGID_DEVCTL_ESYNTAX,
				HVR_MSGSTR_DEVCTL_ESYNTAX,
				HVR_CMD_MSG_PUT_STDERR,
				HVR_CMD_MSG_SYSLOG_PUT_YES,
				LOG_ERR);
			/* usageを表示(usage_main()関数呼び出し) */
			usage_main();
			/* メッセージカタログをクローズする。 */
			catclose(hvr_cmd_hvr_cd);
			free(argv_work);
			exit (1);
		}
	}

	/* コマンド仕様にあわせ、異常時は1を設定する */
	if (rc != 0) {
		rc = 1;
	}

	/* メッセージカタログをクローズする。 */
	catclose(hvr_cmd_hvr_cd);
	free(argv_work);
	return (rc);
}
