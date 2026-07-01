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
#include <unistd.h>
#include <dlfcn.h>
#include <HA_mon.h>

/* HAモニタの共有オブジェクトのパス */
#define HVR_HAMON_LIB_PATH	"/opt/hitachi/HAmon/lib/hvrd_api/libHAmon64_hvrd.so"


#define HVR_MSG_SYNTAX_ERR	"Syntax Error.\n"
#define HVR_MSG_USAGE		"Usage: hvrhamonctl -r <request> -h <host> [-d <repli_dev>] [-v <version>].\n"
#define HVR_MSG_ARG_LEN_WARN	"Error: the length of the argument \'%c\'(%ld) exceeds the maximum length of %d.\n"

/* コマンドオプション(引数)の種別を示すビット */
#define OPT_REQ_BIT	(0x01 << 0)	/* request(-r) */
#define OPT_HOST_BIT	(0x01 << 1)	/* host(-h)    */
#define OPT_DEV_BIT	(0x01 << 2)	/* device(-d)  */
#define OPT_VER_BIT	(0x01 << 3)	/* version(-v) */

/* 機能種別コード(-rオプション)毎の必須コマンドオプションの定義 */
#define NW_CHK_OPT_MASK		(OPT_REQ_BIT | OPT_HOST_BIT)	/* NETWORK_CHECKの必須オプション     */
#define REQ_HOST_RESET_OPT_MASK	(OPT_REQ_BIT | OPT_HOST_BIT)	/* REQ_HOST_RESETの必須オプション    */
#define RES_HOST_RESET_OPT_MASK	(OPT_REQ_BIT | OPT_HOST_BIT)	/* RESULT_HOST_RESETの必須オプション */
#define DEV_STALE_OPT_MASK	(OPT_REQ_BIT | OPT_HOST_BIT | OPT_DEV_BIT) /* HVR_DEV_STALEの必須オプション */

/* mon_control_hvrd_parm構造体の各メンバに格納する文字列の最大長(null文字を含まない) */
#define HVR_HOST_NAME_MAX	(MON_HVRD_HOST_NAME_MAX - 1)		/* request.host */
#define HVR_REPLI_DEV_NAME_MAX	(MON_HVRD_REPLI_DEV_NAME_MAX -1)	/* request.repli_dev */

/*# ********************************************************************
機能種別コード(req)を標準出力に出力する関数

返り値
 無し
ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/
void print_request(
	unsigned char req)	/* 機能種別コード */
{
	switch (req) {
	case MON_HVRD_NETWORK_CHECK:
		printf("request: MON_HVRD_NETWORK_CHECK\n");
		break;
	case MON_HVRD_REQ_HOST_RESET:
		printf("request: MON_HVRD_REQ_HOST_RESET\n");
		break;
	case MON_HVRD_RESULT_HOST_RESET:
		printf("request: MON_HVRD_RESULT_HOST_RESET\n");
		break;
	case MON_HVRD_HVR_DEV_STALE:
		printf("request: MON_HVRD_HVR_DEV_STALE\n");
		break;
	default:
		printf("Unknown request type. req=%d\n", req);
		break;
	}
}

/*# ********************************************************************
HAモニタの処理結果を標準出力に出力する関数

返り値
 無し
ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/
void print_mon_control_hvrd_parm(
		unsigned char req,			/* 機能種別コード */
		struct mon_control_hvrd_parm *parm,	/* mon_control_hvrd_parm構造体のアドレス */
		int mon_rc)				/* mon_control_hvrd()の戻り値 */
{
	/* 機能種別コードを出力 */
	print_request(req);
	/* mon_control_hvrd()の戻り値を出力 */
	printf("mon_control_hvrd() rc=%d\n", mon_rc);
	/* mon_control_hvrd_parm構造体の各メンバーを出力 */
	printf("=====print mon_control_hvrd_parm=====\n");
	printf("if_version:%d\n", parm->if_version);
	switch (req) {
	case MON_HVRD_NETWORK_CHECK:
		printf("network_check.result:%d\n",	parm->request.network_check.result);
		printf("network_check.reserved1:%s\n",	parm->request.network_check.reserved1);
		printf("network_check.host:%s\n",	parm->request.network_check.host);
		printf("network_check.reserved2:%s\n",	parm->request.network_check.reserved2);
		break;
	case MON_HVRD_REQ_HOST_RESET:
		printf("req_host_reset.result:%d\n",	parm->request.req_host_reset.result);
		printf("req_host_reset.reserved1:%s\n",	parm->request.req_host_reset.reserved1);
		printf("req_host_reset.host:%s\n",	parm->request.req_host_reset.host);
		printf("req_host_reset.reserved2:%s\n",	parm->request.req_host_reset.reserved2);
		break;
	case MON_HVRD_RESULT_HOST_RESET:
		printf("result_host_reset.result:%d\n",		parm->request.result_host_reset.result);
		printf("result_host_reset.reserved1:%s\n",	parm->request.result_host_reset.reserved1);
		printf("result_host_reset.host:%s\n",		parm->request.result_host_reset.host);
		printf("result_host_reset.reserved2:%s\n",	parm->request.result_host_reset.reserved2);
		break;
	case MON_HVRD_HVR_DEV_STALE:
		printf("hvr_dev_stale.result:%d\n", parm->request.hvr_dev_stale.result);
		printf("hvr_dev_stale.cmd_rc:%d\n", parm->request.hvr_dev_stale.cmd_rc);
		printf("hvr_dev_stale.host:%s\n", parm->request.hvr_dev_stale.host);
		printf("hvr_dev_stale.reserved1:%s\n", parm->request.hvr_dev_stale.reserved1);
		printf("hvr_dev_stale.repli_dev:%s\n", parm->request.hvr_dev_stale.repli_dev);
		printf("hvr_dev_stale.reserved2:%s\n", parm->request.hvr_dev_stale.reserved2);
		printf("hvr_dev_stale.reserved3:%s\n", parm->request.hvr_dev_stale.reserved3);
		break;
	default:
		printf("Unknown request type req=%d\n", req);
		break;
	}
	printf("=====================================\n");
}



int main(
	int argc,		/* 引数の個数 */
	char *argv[])		/* 引数の配列 */
{
	/* コマンドライン解析用変数 */
	extern int optind; 	/* getopt用   */
	extern int opterr; 	/* getopt用   */
	extern char *optarg;	/* getopt用   */
	int old_opterr;		/* getopt用   */
	int c;			/* 引数解析用 */
	int flag;		/* フラグの判定用 */
	int err_flag;		/* 引数解析用 */
	char *endptr;		/* strtol用 */
	size_t arg_len;		/* 引数の文字列長 */

	int arg_req;		/* 引数-r */
	char *arg_host;		/* 引数-h */
	char *arg_rdev;		/* 引数-d */
	int arg_ver;		/* 引数-v */

	/* ライブラリ動的ロード用変数 */
	void *handle;		/* 共有オブジェクトへのハンドラ */
	char *dl_err_msg;	/* dlerror()が返すエラーメッセージの文字列のアドレス */
	/* HAモニタ関数のポインタ */
	long (*mon_control_hvrd)(unsigned char, struct mon_control_hvrd_parm *);

	unsigned char req;			/* 機能種別コード */
	struct mon_control_hvrd_parm hp;	/* HAモニタに渡すパラメータ */
	int mon_result;				/* mon_control_hvrd()の戻り値 */

	flag = 0;
	err_flag = 0;
	endptr = NULL;
	arg_req = 0;
	arg_host = NULL;
	arg_rdev = NULL;
	arg_ver = 1;
	arg_len = 0;
	mon_result = 0;
	
	handle = NULL;
	dl_err_msg = NULL;
	mon_control_hvrd = NULL;

	old_opterr = opterr;
	/* opterrに0を設定し、getopt()のメッセージを抑止する */
	opterr = 0;

	/* コマンドの引数解析 */
	while ((c = getopt(argc, argv, "r:h:d:v:"))!= -1) {
		switch (c) {
		case 'r':
			if ((flag & OPT_REQ_BIT) != 0) {
				err_flag = 1;
			}
			flag |= OPT_REQ_BIT;
			
			arg_req = (int)strtol(optarg, &endptr, 10);
			/* 数字以外の文字列が含まれる場合または
			 * 引数が空の場合はエラー
			 */
			if ((*endptr == '\0' && endptr != optarg) == 0) {
				err_flag = 1;
			}
			break;
		case 'h':
			if ((flag & OPT_HOST_BIT) != 0) {
				err_flag = 1;
			}
			flag |= OPT_HOST_BIT;
			
			arg_host = optarg;
			arg_len = strlen(arg_host);
			/* 引数で渡された文字が最大長を超えている場合はエラーメッセージを出力 */
			if (arg_len > HVR_HOST_NAME_MAX) {
				fprintf(stderr, HVR_MSG_ARG_LEN_WARN, c, arg_len, HVR_HOST_NAME_MAX);
				err_flag = 1;
			}
			break;
		case 'd':
			if ((flag & OPT_DEV_BIT) != 0) {
				err_flag = 1;
			}
			flag |= OPT_DEV_BIT;
			
			arg_rdev = optarg;
			arg_len = strlen(arg_rdev);
			/* 引数で渡された文字が最大長を超えている場合はエラーメッセージを出力 */
			if (arg_len > HVR_REPLI_DEV_NAME_MAX) {
				fprintf(stderr, HVR_MSG_ARG_LEN_WARN, c, arg_len, HVR_REPLI_DEV_NAME_MAX);
				err_flag = 1;
			}
			break;
		case 'v':
			if ((flag & OPT_VER_BIT) != 0) {
				err_flag = 1;
			}
			flag |= OPT_VER_BIT;
			arg_ver = (int)strtol(optarg, &endptr, 10);
			if ((*endptr == '\0' && endptr != optarg) == 0) {
				err_flag = 1;
			}
			break;
		default:
			err_flag = 1;
			break;
		}
	}

	/* 退避していたopterr変数の値を戻す */
	opterr = old_opterr;

	/* 引数-rで指定された「機能種別コードに対応する値」が
	 * 有効な値であるかを判定する。
	 * また、機能種別コード毎に必要な引数が指定されているかを判定する。
	 * 不要な引数が指定されていた場合は、
	 * 構文エラー扱いにはしないが、以降の処理でそれらの引数の値を参照しない。
	 */
	if (arg_req == 1) {
		if ((flag & NW_CHK_OPT_MASK) == NW_CHK_OPT_MASK) {
			req = MON_HVRD_NETWORK_CHECK;
		} else {
			err_flag = 1;
		}
	} else if (arg_req == 2) {
		if ((flag & REQ_HOST_RESET_OPT_MASK) == REQ_HOST_RESET_OPT_MASK) {
			req = MON_HVRD_REQ_HOST_RESET;
		} else {
			err_flag = 1;
		}
	} else if (arg_req == 3) {
		if ((flag & RES_HOST_RESET_OPT_MASK) == RES_HOST_RESET_OPT_MASK) {
			req = MON_HVRD_RESULT_HOST_RESET;
		} else {
			err_flag = 1;
		}
	} else if (arg_req == 4) {
		if ((flag & DEV_STALE_OPT_MASK) == DEV_STALE_OPT_MASK) {
			req = MON_HVRD_HVR_DEV_STALE;
		} else {
			err_flag = 1;
		}
	} else {
		err_flag = 1;
	}

	if (err_flag != 0) {
		/* 構文エラーと使い方の出力 */
		fprintf(stderr, HVR_MSG_SYNTAX_ERR);
		fprintf(stderr, HVR_MSG_USAGE);
		return 1;
	}

	/* HAモニタに渡す構造体の設定処理部 */
	memset(&hp, 0, sizeof(struct mon_control_hvrd_parm));

	/* インタフェースのバージョン指定が無ければ1 */
	if ((flag & OPT_VER_BIT) != 0) {
		hp.if_version = arg_ver;
	} else {
		hp.if_version = 1;
	}

	/* 機能種別コードごとに構造体への設定が必要なメンバを設定する */
	switch (req) {
	case MON_HVRD_NETWORK_CHECK:
		strncpy(hp.request.network_check.host, arg_host, HVR_HOST_NAME_MAX);
		hp.request.network_check.host[HVR_HOST_NAME_MAX] = '\0';
		break;
	case MON_HVRD_REQ_HOST_RESET:
		strncpy(hp.request.req_host_reset.host, arg_host, HVR_HOST_NAME_MAX);
		hp.request.req_host_reset.host[HVR_HOST_NAME_MAX] = '\0';
		break;
	case MON_HVRD_RESULT_HOST_RESET:
		strncpy(hp.request.result_host_reset.host, arg_host, HVR_HOST_NAME_MAX);
		hp.request.result_host_reset.host[HVR_HOST_NAME_MAX] = '\0';
		break;
	case MON_HVRD_HVR_DEV_STALE:
		strncpy(hp.request.hvr_dev_stale.host, arg_host, HVR_HOST_NAME_MAX);
		hp.request.hvr_dev_stale.host[HVR_HOST_NAME_MAX] = '\0';
		strncpy(hp.request.hvr_dev_stale.repli_dev, arg_rdev, HVR_REPLI_DEV_NAME_MAX);
		hp.request.hvr_dev_stale.repli_dev[HVR_REPLI_DEV_NAME_MAX] = '\0';
		break;
	default:
		fprintf(stderr, "hvrhamonctl: An error occurred. errcode=%d\n", __LINE__);
		return 1;
		break;
	}

	/* 直後のdlopen()が失敗した場合にエラーメッセージを確実に取得できるように
	 * エラーメッセージを初期化する。
	 */
	dlerror();

	/* HAモニタライブラリの動的ロード */
	handle = dlopen(HVR_HAMON_LIB_PATH, RTLD_NOW);
	if (handle == NULL) {
		dl_err_msg = dlerror();
		fprintf(stderr, "%s errcode=%d\n", dl_err_msg, __LINE__);
		return (1);
	}

	/* 直後のdlsym()が失敗した場合にエラーメッセージを確実に取得できるように
	 * エラーメッセージを初期化する。
	 */
	dlerror();

	/* mon_control_hvrd()のシンボルを取得 */
	mon_control_hvrd = dlsym(handle, "mon_control_hvrd");
	if (mon_control_hvrd == NULL) {
		dl_err_msg = dlerror();
		fprintf(stderr, "%s errcode=%d\n", dl_err_msg, __LINE__);
		dlclose(handle);
		return (1);
	}

	/* HAモニタへ要求 */
	mon_result = mon_control_hvrd(req ,&hp);

	/* HAモニタライブラリのハンドラのクローズ */
	dlclose(handle);

	/* 実行結果の表示 */
	print_mon_control_hvrd_parm(req, &hp, mon_result);

	return (0);
}
