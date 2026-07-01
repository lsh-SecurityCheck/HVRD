/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <unistd.h>
#include <limits.h>			/*P1010118*/
#include <nl_types.h>			/*P1010118*/
#include <syslog.h>			/*P1010118*/
#include <ctype.h>			/*P1010123*/
#include <sys/time.h>			/*P1010123*/
#include <sys/ioctl.h>			/*P1010131*/

/*P1021203 begin */
#include <sys/socket.h>		/*! ホスト内のNIC IF設定取得用 */
#include <netinet/in.h>
#include <arpa/inet.h>
#include <net/if.h>
/*P1021203 end */

#include "hvr_macros.h"
#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"
#include "hvr_ioctl.h"			/*P1010118*/
#include "hvrsetparam.h"		/*P1010125*/
#include "hvr_clu_param.h"		/*P1010525*/

/*P1010525 begin */
/*! ホスト定義ファイルパラメータ一覧 */
/*! 01-01ではha_mon_nameパラメータはサポートしないため、蓋をする */
struct hvr_clu_param_list param_list[] = {
	{HVR_CLU_PARAM_CLUSTER_ACT_TIMEOUT,
	 HVR_CLU_PARAM_NO_CLUSTER_ACT_TIMEOUT, HVR_KIND_CLUSTER},
	{HVR_CLU_PARAM_CLUSTER_DEACT_TIMEOUT,
	 HVR_CLU_PARAM_NO_CLUSTER_DEACT_TIMEOUT, HVR_KIND_CLUSTER},
	{HVR_CLU_PARAM_IP, 
	 HVR_CLU_PARAM_NO_IP, HVR_KIND_HOST},
	{HVR_CLU_PARAM_UDP_PORT,
	 HVR_CLU_PARAM_NO_UDP_PORT, HVR_KIND_HOST},
	{HVR_CLU_PARAM_TCP_SRCPORT,
	 HVR_CLU_PARAM_NO_TCP_SRCPORT, HVR_KIND_HOST},
	{HVR_CLU_PARAM_TCP_DSTPORT,
	 HVR_CLU_PARAM_NO_TCP_DSTPORT, HVR_KIND_HOST},
	{HVR_CLU_PARAM_HA_MON_NAME,				/*P1020690*/
	 HVR_CLU_PARAM_NO_HA_MON_NAME, HVR_KIND_HOST},		/*P1020690*/
	{HVR_CLU_PARAM_HAB_ONLINE_TCP_TIMEOUT,			/*P1021083*/
	 HVR_CLU_PARAM_NO_HAB_ONLINE_TCP_TIMEOUT, HVR_KIND_CLUSTER},	/*P1021083*/
	{HVR_CLU_PARAM_CLUSTER_RECONNECT_TIMEOUT,			/*P1021253*/
	 HVR_CLU_PARAM_NO_CLUSTER_RECONNECT_TIMEOUT, HVR_KIND_CLUSTER},	/*P1021253*/
	{HVR_CLU_PARAM_HVR_MAX_ASYNC_COPY_IOS,			/*P1021210*/
	 HVR_CLU_PARAM_NO_HVR_MAX_ASYNC_COPY_IOS, HVR_KIND_CLUSTER},	/*P1021210*/
	{NULL, -1, -1}
	};
/*P1010525 end */

/*P1010125 delete */

/* メッセージカタログ記述子はグローバル変数とする。 */
extern nl_catd 	hvr_cmd_hvr_cd;		/* メッセージカタログ記述子 */	/*P1010118*/

#define FILEID	HVR_FILEID_CMD_COMMON

/*# ****************************************************************************
オペレーション名を取得する

返り値
 NULL以外:	-oで指定された文字列へのポインタ
 NULL	 :	異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*******************************************************************************/
char *hvr_cmd_get_opname(
	int argc,		/* i : 引数の個数 */
	char *argv[],		/* i : 引数の配列 */
	char *valid_flag)	/* i : 当該コマンドで使用するすべて
				 *     フラグのORを取った文字列
				 */
{
	extern int	optind;		/*! getopt()用 */
	extern int	opterr;		/*! getopt()用 */
	extern char	*optarg;	/*! getopt()用 */
	int		c;		/*! getopt()の返り値 */
	int		syntax_err;	/*! シンタクスエラーを示す */
	int		o_flag_exist;	/*! -oフラグが存在することを示す */
	int		old_optind;	/*! 元のoptind変数 */
	int		old_opterr;	/*! 元のopterr変数 */
	char		*opname;	/*! オペレーション名 */


	/* フラグを初期化 */
	syntax_err = 0;
	o_flag_exist = 0;

	/* optind, opterrを保存 */
	old_optind = optind;
	old_opterr = opterr;
	opterr = 0;
	opname = "";

	while ((c = getopt(argc, argv, valid_flag)) != -1) {
		switch (c) {
		case 'o':
			if (o_flag_exist != 0) {
			/* オペレーションの複数指定はエラー */
				syntax_err = 1;
			} else {
			/* オペレーションが指定されているとき */
				opname = optarg;
				o_flag_exist = 1;
			}
			break;
		default:
			break;
		}
	}

	optind = old_optind;
	opterr = old_opterr;

	if (o_flag_exist == 0) {
		/* オペレーションが指定されていないときシンタックスエラー */
		syntax_err = 1;
	}

	if (syntax_err != 0) {
		return (NULL);
	} else {
		return (opname);
	}
}

/*# ****************************************************************************
コロン区切りで指定されたホスト名とエイリアスを分ける

返り値
 0 :		正常終了(ホスト名、エイリアス指定あり)
 1 :		異常終了(ホスト名、またはエイリアスの指定なし)
 2 :		異常終了(書式不正、usageの出力が必要)

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*******************************************************************************/
int hvr_repli_cmd_separate_host_alias(
	char *lname_arg,		/* i : lオプションに指定された引数 */
	char *host_name,		/* o : ホスト名 */
	char *alias_name)		/* o : エイリアス名 */
{
	char	*lnames;		/* ボリューム名称 */
	char	*wkp;			/* ワークポインタ */
	char	*wkp1;			/* ワークポインタ */
	int	hostlen;		/* ホスト名長 */
	int	aliaslen;		/* エイリアス名長 */
	int	arglen;			/* 引数長 */


	lnames  = NULL;
	wkp     = NULL;
	wkp1    = NULL;
	hostlen = 0;
	aliaslen = 0;
	arglen  = 0;

	/* 解析文字列の先頭アドレスを設定 */
	/*! 先頭がコロンならエラー */
	lnames = lname_arg;
	if (lnames[0] == ':') {
		fprintf(stderr, 
			"KALVxxxx-E hvrrepli: Syntax error.\n"
			);
//		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID2802,
//			HVR_MSGSTR_REPLI_MID2802,
//			HVR_CMD_MSG_PUT_STDERR,
//			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
		return (2);
	}

	/*! 最後がコロンならエラー */
	arglen = strlen(lnames);
	if (lnames[arglen - 1] == ':') {
		fprintf(stderr, 
			"KALVxxxx-E hvrrepli: Syntax error.\n"
			);
//		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID2802,
//			HVR_MSGSTR_REPLI_MID2802,
//			HVR_CMD_MSG_PUT_STDERR,
//			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
		return (2);
	}

	/*! 区切り文字の位置を求める */
	wkp = strstr(lnames, ":");
	if (wkp != NULL) {
		/*! 先頭の文字列の長さを求める */
		hostlen = wkp - lnames;
		/* 区切り記号が2個以上あるか? */
		wkp1 = strstr(wkp + 1, ":");
		if (wkp1 != NULL ) {
			/* 2個以上の場合、エラー */
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Syntax error.\n"
				);
//			hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//				HVR_MSGID_REPLI_MID2802,
//				HVR_MSGSTR_REPLI_MID2802,
//				HVR_CMD_MSG_PUT_STDERR,
//				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
			return (2);
		}
	}
	if (hostlen <= HVR_MAX_HOSTNAME) {
		/*! 文字列長が不正でない */
		/*! 長さ0は先頭が,でないことをチェック済みなのでチェック不要 */
		strncpy(host_name, lnames, hostlen);
		host_name[hostlen] = '\0';
	} else {
		/*! ホスト名の長さが不正 */
		fprintf(stderr, 
			"KALVxxxx-E hvrrepli: Invalid host name.\n"
			);
//		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID2950,
//			HVR_MSGSTR_REPLI_MID2950,
//			HVR_CMD_MSG_PUT_STDERR,
//			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
		return (1);
	}
	if (wkp == NULL) {
		/*! 2個目のボリューム名の指定がない */
		fprintf(stderr, 
			"KALVxxxx-E hvrrepli: Syntax error.\n"
			);
//		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//			HVR_MSGID_REPLI_MID2802,
//			HVR_MSGSTR_REPLI_MID2802,
//			HVR_CMD_MSG_PUT_STDERR,
//			HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
		return (2);
	} else {
		/*! ボリューム名の切り出し */
		/* :の次の文字列の先頭をポイントする */
		wkp++;
		aliaslen = strlen(wkp);
		if (aliaslen <= HVR_MAX_ALIASNAME) {
			/*! ボリューム名の長さが不正でない */
			/*! 長さ0は最後が,でないことをチェック済みなので */
			/*! チェック不要 */
			strncpy(alias_name, wkp, aliaslen);
			alias_name[aliaslen] = '\0';
		} else {
			/*! ボリューム名長が不正である */
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Invalid volume name.\n"
				);
//			hvr_cmd_emsg(CMD_NAME_HVRREPLI,
//				HVR_MSGID_REPLI_MID2952,
//				HVR_MSGSTR_REPLI_MID2952,
//				HVR_CMD_MSG_PUT_STDERR,
//				HVR_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
			return (1);
		}
	}
	return (0);
}

/*P1010583 begin*/
/*# ********************************************************************
ホスト名の形式チェック

返り値
  0 :		正常なホスト名
 -1 :		不正なホスト名

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
int hvr_check_host_format(
	char *hostname)		/* i : 定義されたホスト名 */
{			
	int	i;
	int	hostlen;
	char	*parse;


	/* 初期化処理 */
	i = 0;
	hostlen = 0;
	parse = NULL;

	/* 引数のホスト名の長さを求める */
	hostlen = strlen(hostname);

	/* ホスト名が空欄の場合はエラー */
	if (hostlen == 0) {
		return (-1);
	}

	/* ホスト名の最大長より長い場合はエラー */
	if (hostlen > HVR_MAX_HOSTNAME) {
		return (-1);
	}

	/* 可変部分の先頭アドレスを求める */
	parse = hostname;

	for (i = 0; i < hostlen; i++) {
		if ((isalnum(parse[i]) == 0) && (parse[i] != '-')) {
			/* 0-9a-zA-Z(英数字)およびハイフン以外ならエラー */
			return (-1);
		}
	}
	return (0);
}
/*P1010583 end*/

/*# ********************************************************************
レプリケーション用擬似デバイスのデバイス名のチェック

返り値
  0 :		正常なデバイス名
 -1 :		不正なデバイス名

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
int hvr_check_repli_name(
	char *devname)	/* i : レプリケーション用擬似デバイスのデバイス名 */
{			
	int	rc;
	int	i;
	int	devlen;
	int	len;
	char	*parse;


	rc = 0;
	i = 0;
	devlen = 0;
	len = 0;

	/* 引数のデバイス名の長さを求める */
	devlen = strlen(devname);
/*P1010116 begin */
	/* レプリケーション用擬似デバイスの最小長より短い場合はエラー */
	if (devlen < HVR_MIN_REPLI_DEVICENAME) {
		return (-1);
	}
/*P1010116 end */

	/* レプリケーション用擬似デバイスの最大長より長い場合はエラー */
	if (devlen > HVR_MAX_REPLI_DEVICENAME) {
		return (-1);
	}

	/* 接頭辞 "hvr" が一致しないとエラー */
	rc = strncmp(devname, PREFIX_STR, PREFIX_LEN);
	if (rc != 0) {
		return (-1);
	}

	/* 最後の1文字が英小文字でなければエラー */
	if ((devname[devlen - 1] < 'a') ||
	    (devname[devlen - 1] > 'z')) {
		return (-1);
	}

	/* 可変部分の先頭アドレスを求める */
	parse = devname + PREFIX_LEN;
	/* 可変部分の長さを求める */
	len = devlen - PREFIX_LEN - 1;

	for (i = 0; i < len; i++) {
		if ((parse[i] >= '0') && ('9' >= parse[i])) {
			/* 可変部分が数字なら次の文字を処理する */
			continue;
		}
		if ((parse[i] >= 'a') && ('z' >= parse[i])) {
			/* 可変部分が英小文字なら次の文字を処理する */
			continue;
		}
/*P0000093 delete */
		/* 数字、英小文字以外ならエラー */		/*P0000093*/
		return (-1);
	}
	return (0);
}

/*# ********************************************************************
エイリアスの形式チェック

返り値
  0 :		正常なエイリアス
 -1 :		不正なエイリアス

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
int hvr_check_alias_format(
	char *alias)	/* i : 定義されたボリュームのエイリアス */
{			
	int	i;
	int	aliaslen;
	/*P1010616 delete */
	char	*parse;


	/* 引数のエイリアスの長さを求める */
	aliaslen= strlen(alias);

	/* エイリアスが空欄の場合はエラー */		/*P1010506*/
	if (aliaslen == 0) {				/*P1010506*/
		return (-1);				/*P1010506*/
	}						/*P1010506*/

	/* エイリアスの最大長より長い場合はエラー */
	if (aliaslen > HVR_MAX_ALIASNAME) {
		return (-1);
	}

	/* 可変部分の先頭アドレスを求める */
	parse = alias;

	/*P1010616 delete */

	for (i = 0; i < aliaslen; i++) {		/*P1010616*/
		if ((parse[i] >= '0') && ('9' >= parse[i])) {
			/* 可変部分が数字なら次の文字を処理する */
			continue;
		}
		if ((parse[i] >= 'a') && ('z' >= parse[i])) {
			/* 可変部分が英小文字なら次の文字を処理する */
			continue;
		}
		/* 数字、英小文字以外ならエラー */
		return (-1);
	}
	return (0);
}

/*P1010506 begin*/
/*# ********************************************************************
エイリアスが登録済のエイリアスと矛盾が無いかを検証する

返り値
 0 :				 登録済みのエイリアスと矛盾していない
 HVR_RC_ALIAS_NAME_CONFLICT :	エイリアス名が重複している
 HVR_RC_ALIAS_VOLUME_CONFLICT:	model,serial,volume_idの組み合わせが重複している
 HVR_RC_ALIAS_INVAL_PART_CONBO: 同じボリュームに対しボリューム全体と
 				パーティションを登録しようとしている
 HVR_RC_ALIAS_NUMPART_EXCEEDED	1ボリュームあたりの最大パーティション数を超過した

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
int hvr_validate_alias_consistency(
	struct hvr_vol_setalias_arg *set_alias_arg,	/* 検証対象のエイリアス */
	struct hvr_vol_setalias_arg *set_alias_results,	/* 登録済みのエイリアス */
	int reg_vols)					/* 登録済みのエイリアスの数 */
{
	int i;		/* ループ用変数 */
	int rc;		/* 呼び出し関数実行結果格納用変数 */
	int alias_match_count;	/* 検証対象と同じmodelとvolume_idを持つ	P1010478
				 * エイリアスの数			P1010478 */

	i = 0;
	alias_match_count = 0;				/*P1010478*/

	/* エイリアスが既に登録されている場合はエラー */
	for (i = 0; i < reg_vols; i++) {
		rc = strncmp(set_alias_arg->alias,
			set_alias_results[i].alias, HVR_MAX_ALIASNAME);
		if (rc == 0) {
			return (HVR_RC_ALIAS_NAME_CONFLICT);
		}
	}
	
	/* 登録しようとしているエイリアスのmodelとvolume_idが、
	 * 登録済みのエイリアスのものと一致する場合において、
	 * 以下に該当するものは矛盾するためエラー
	 * 1. パーティション番号が一致する
	 * 2. 登録しようとしているものと登録済みのもののいずれか一方でも
	 *    ディスク全体が指定されている場合 */
	for (i = 0; i < reg_vols; i++) {
		rc = strncmp(set_alias_arg->model,
			set_alias_results[i].model, HVR_MAX_MODELNANE);
		if (rc != 0) {
			continue;
		}
		rc = strncmp(set_alias_arg->volume_id,
			set_alias_results[i].volume_id, HVR_MAX_VOLUME_ID);
		if (rc != 0) {
			continue;
		}
/*P1010478 begin*/
		/*ここに到達した時点で検証対象とmodelとvolume_idが同じである事が確定する*/
		alias_match_count++;
		
		/* 1ボリュームあたりの最大パーティション数を超過した*/
		if (alias_match_count >= HVR_MAX_PART_PER_DEV) {
			return (HVR_RC_ALIAS_NUMPART_EXCEEDED);
		}
/*P1010478 end*/
		/* 同じパーティションが既に登録されている */
		if (set_alias_arg->partition == set_alias_results[i].partition) {
			return (HVR_RC_ALIAS_VOLUME_CONFLICT);
		}
		/* 同じボリュームに対しパーティションとボリューム全体それぞれの
		 * エイリアスを登録しようとしている */
		if (set_alias_arg->partition == -1) {
			return (HVR_RC_ALIAS_INVAL_PART_CONBO);
		} else if (set_alias_results[i].partition == -1) {
			return (HVR_RC_ALIAS_INVAL_PART_CONBO);
		}
	}

	return 0;
}
/*P1010506 end*/

/*# *******************************************************************
シグナルハンドラの設定

返り値
 0     :	正常終了
 0以外 :	異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 Ctrl+Cなどのシグナルを無視する設定にする
 対象となるシグナルは、SIGHUP、SIGINT、SIGTERM、SIGQUITの4つ。
 Ph1(01-01)時点で設定の実行契機がないため、
 コメント化し処理未実装にする。

***********************************************************************/
//int hvr_cmd_set_user_signal_to_ignore(void)
//{
//	int		rc;		/* 返り値 */
//	int		i;
//	int		signals[] = {SIGHUP, SIGINT, SIGTERM, SIGQUIT};
//	int		signal_num;
//	struct sigaction action;
//
//
//	/* sigaction構造体をセットする */
//	action.sa_handler = SIG_IGN;
//	sigemptyset(&action.sa_mask);
//	action.sa_flags = 0;
//
//	/* シグナルハンドラを設定する */
//	rc = 0;
//	signal_num = sizeof(signals) / sizeof(int);
//	for (i = 0; i < signal_num; i++) {
//		rc = sigaction(signals[i], &action, NULL);
//		if (rc != 0) {
//			break;
//		}
//	}
//
//	return (rc);
//}

/*# *******************************************************************
シグナルハンドラの設定解除

返り値
 0     :	正常終了
 0以外 :	異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 Ctrl+Cなどのシグナルを無視する設定をクリアする
 対象となるシグナルは、SIGHUP、SIGINT、SIGTERM、SIGQUITの4つ。

シグナルハンドラの設定解除について
 シグナルハンドラの設定解除は、hvrrepli -o enableで
 -cオプションを指定した場合、レプリケーション管理領域と
 パーティションテーブルを除いた領域の0クリアする際、
 設定解除,再設定の順で実行する。
 hvrrepli -o enableの-cオプションのサポートはPh1(01-01)以降を
 予定しており、Ph0(01-00)時点で設定解除の実行契機がないため、
 コメント化し処理未実装にする。

***********************************************************************/
//int hvr_cmd_clear_user_signal_to_ignore(void)
//{
//	int		rc;		/* 返り値 */
//	int		i;
//	int		signals[] = {SIGHUP, SIGINT, SIGTERM, SIGQUIT};
//	int		signal_num;
//	struct sigaction action;


	/* sigaction構造体をセットする */
//	action.sa_handler = SIG_DFL;
//	sigemptyset(&action.sa_mask);
//	action.sa_flags = 0;

	/* シグナルハンドラを設定する */
//	rc = 0;
//	signal_num = sizeof(signals) / sizeof(int);
//	for (i = 0; i < signal_num; i++) {
//		rc = sigaction(signals[i], &action, NULL);
//		if (rc != 0) {
//			break;
//		}
//	}

//	return(rc);
//}

/*P1010118 begin */
/*# *******************************************************************
hvrrepli -o list用
ボリュームをエイリアス名でソートする場合のqsort用のcomparison関数

返り値
 0  :		異常終了(ボリュームのエイリアス名が等しい場合)
 負 :		正常終了(第一引数のボリュームのエイリアス名が小さい)
 正 :		正常終了(第二引数のボリュームのエイリアス名が小さい)

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 2つのボリュームのエイリアス名の文字列を比較する関数。
 qsort関数でエイリアス名で昇順に並べるために使用する。

**********************************************************************/
int hvr_cmd_alias_name_cmp(
	const void *array1,	/* i : 表示する情報を格納した構造体 */
	const void *array2)	/* i : 表示する情報を格納した構造体 */
{
	int	rc;		/* 返り値 */
	struct hvr_repli_devinfo	*r_array1;
				/* キャストした値を格納 */
	struct hvr_repli_devinfo	*r_array2;
				/* キャストした値を格納 */
	char	devname1[HVR_MAX_ALIASNAME + 1];
	char	devname2[HVR_MAX_ALIASNAME + 1];


	r_array1 = (struct hvr_repli_devinfo *)array1;
	r_array2 = (struct hvr_repli_devinfo *)array2;

	strncpy(devname1, r_array1->devname, HVR_MAX_ALIASNAME + 1);
	strncpy(devname2, r_array2->devname, HVR_MAX_ALIASNAME + 1);
	rc = strncmp(devname1, devname2, HVR_MAX_ALIASNAME + 1);

	return (rc);
}


/*P1021527 delete*/

/*# *******************************************************************
hvrrepli -o list用
レプリケーション用擬似デバイスをデバイス名でソートする場合のqsort用の
comparison関数

返り値
 0  :		異常終了(レプリケーション用擬似デバイス名が等しい場合)
 負 :		正常終了(第一引数のレプリケーション用擬似デバイス名が小さい)
 正 :		正常終了(第二引数のレプリケーション用擬似デバイス名が小さい)

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 2つのレプリケーション用擬似デバイスのデバイス名の文字列を比較する関数。
 qsort関数でデバイス名で昇順に並べるために使用する。

**********************************************************************/
int hvr_cmd_rplname_cmp(
	const void *array1,	/* i : 表示する情報を格納した構造体 */
	const void *array2)	/* i : 表示する情報を格納した構造体 */
{
	int	rc;		/* 返り値 */
	struct hvr_repli_devinfo	*p_array1;/* キャストした値を格納 */
	struct hvr_repli_devinfo	*p_array2;/* キャストした値を格納 */
	char	devname1[HVR_MAX_REPLI_DEVICENAME + 1];
	char	devname2[HVR_MAX_REPLI_DEVICENAME + 1];


	p_array1 = (struct hvr_repli_devinfo *)array1;
	p_array2 = (struct hvr_repli_devinfo *)array2;

	strncpy(devname1, p_array1->devname, HVR_MAX_REPLI_DEVICENAME + 1);
	strncpy(devname2, p_array2->devname, HVR_MAX_REPLI_DEVICENAME + 1);
	rc = strncmp(devname1, devname2, HVR_MAX_REPLI_DEVICENAME + 1);

	return (rc);
}

/*# *******************************************************************
hvrrepli -o list用
ホスト名でソートする場合のqsort用のcomparison関数

返り値
 0  :		異常終了(ホスト名が等しい場合)
 負 :		正常終了(第一引数のホスト名が小さい)
 正 :		正常終了(第二引数のホスト名が小さい)

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 2つのホスト名の文字列を比較する関数。
 qsort関数でホスト名で昇順に並べるために使用する。

**********************************************************************/
int hvr_cmd_host_name_cmp(
	const void *array1,	/* i : 表示する情報を格納した構造体 */
	const void *array2)	/* i : 表示する情報を格納した構造体 */
{
	int	rc;		/* 返り値 */
	struct hvr_repli_devinfo	*r_array1;
				/* キャストした値を格納 */
	struct hvr_repli_devinfo	*r_array2;
				/* キャストした値を格納 */
	char	hostname1[HVR_MAX_HOSTNAME + 1];
	char	hostname2[HVR_MAX_HOSTNAME + 1];


	r_array1 = (struct hvr_repli_devinfo *)array1;
	r_array2 = (struct hvr_repli_devinfo *)array2;

	strncpy(hostname1, r_array1->host_name, HVR_MAX_HOSTNAME + 1);
	strncpy(hostname2, r_array2->host_name, HVR_MAX_HOSTNAME + 1);
	rc = strncmp(hostname1, hostname2, HVR_MAX_HOSTNAME + 1);

	return (rc);
}

/*P1021527 begin*/
/*# *******************************************************************
hvrrepli -o list用
group_idの昇順でソートする場合のqsort用のcomparison関数

返り値
 0  :		group_idは同じ(通常あり得ない)
 負 :		第一引数のgroup_idが小さい
 正 :		第二引数のgroup_idが小さい

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 hvrrepli -o listのgroup_id列を昇順でソートするための
 qsort関数用比較関数である。

**********************************************************************/
int hvr_cmd_group_id_cmp(
	const void *array1,
	const void *array2)
{
	const struct hvr_rpl_dev_info *va;
	const struct hvr_rpl_dev_info *vb;


	va = (const struct hvr_rpl_dev_info *)array1;
	vb = (const struct hvr_rpl_dev_info *)array2;

	/* 昇順ソート（小さい順）*/
	if (va->group_id < vb->group_id)
	{
		return -1;
	}
	if (va->group_id > vb->group_id) {
		return 1;
	}

	return 0;
}
/*P1021527 end*/

/*# *******************************************************************
hvrcluster -o status用
接続先ホスト名でソートする場合のqsort用のcomparison関数

返り値
 0  :		異常終了(ホスト名が等しい場合)
 負 :		正常終了(第一引数のホスト名が小さい)
 正 :		正常終了(第二引数のホスト名が小さい)

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 2つのホスト名の文字列を比較する関数。
 qsort関数でホスト名で昇順に並べるために使用する。

**********************************************************************/
int hvr_cmd_hostto_name_cmp(
	const void *array1,	/* i : 表示する情報を格納した構造体 */
	const void *array2)	/* i : 表示する情報を格納した構造体 */
{
	int	rc;		/* 返り値 */
	struct hvr_clu_status_arg_ent	*r_array1;
	struct hvr_clu_status_arg_ent	*r_array2;
	char	host_to1[HVR_MAX_HOSTNAME + 1];
	char	host_to2[HVR_MAX_HOSTNAME + 1];


	r_array1 = (struct hvr_clu_status_arg_ent *)array1;
	r_array2 = (struct hvr_clu_status_arg_ent *)array2;

	strncpy(host_to1, r_array1->host_to, HVR_MAX_HOSTNAME + 1);
	strncpy(host_to2, r_array2->host_to, HVR_MAX_HOSTNAME + 1);
	rc = strncmp(host_to1, host_to2, HVR_MAX_HOSTNAME + 1);

	return (rc);
}

/*# *******************************************************************
hvrcluster -o status用
接続元ホスト名でソートする場合のqsort用のcomparison関数

返り値
 0  :		異常終了(ホスト名が等しい場合)
 負 :		正常終了(第一引数のホスト名が小さい)
 正 :		正常終了(第二引数のホスト名が小さい)

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 2つのホスト名の文字列を比較する関数。
 qsort関数でホスト名で昇順に並べるために使用する。

**********************************************************************/
int hvr_cmd_hostfrom_name_cmp(
	const void *array1,	/* i : 表示する情報を格納した構造体 */
	const void *array2)	/* i : 表示する情報を格納した構造体 */
{
	int	rc;		/* 返り値 */
	struct hvr_clu_status_arg_part	*r_array1;
	struct hvr_clu_status_arg_part	*r_array2;
	char	host_from1[HVR_MAX_HOSTNAME + 1];
	char	host_from2[HVR_MAX_HOSTNAME + 1];


	r_array1 = (struct hvr_clu_status_arg_part *)array1;
	r_array2 = (struct hvr_clu_status_arg_part *)array2;

	strncpy(host_from1, r_array1->host_from, HVR_MAX_HOSTNAME + 1);
	strncpy(host_from2, r_array2->host_from, HVR_MAX_HOSTNAME + 1);
	rc = strncmp(host_from1, host_from2, HVR_MAX_HOSTNAME + 1);

	return (rc);
}

/*# *******************************************************************
hvrcluster -o list用
定義情報を表示するホスト名でソートする場合のqsort用のcomparison関数

返り値
 0  :		異常終了(ホスト名が等しい場合)
 負 :		正常終了(第一引数のホスト名が小さい)
 正 :		正常終了(第二引数のホスト名が小さい)

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 2つのホスト名の文字列を比較する関数。
 qsort関数でホスト名で昇順に並べるために使用する。

**********************************************************************/
int hvr_cmd_clu_list_hostname_cmp(
	const void *array1,	/* i : 表示する情報を格納した構造体 */
	const void *array2)	/* i : 表示する情報を格納した構造体 */
{
	int	rc;		/* 返り値 */
	struct hvr_clu_list_arg_conf	*r_array1;
	struct hvr_clu_list_arg_conf	*r_array2;
	char	host_name1[HVR_MAX_HOSTNAME + 1];
	char	host_name2[HVR_MAX_HOSTNAME + 1];


	r_array1 = (struct hvr_clu_list_arg_conf *)array1;
	r_array2 = (struct hvr_clu_list_arg_conf *)array2;

	strncpy(host_name1, r_array1->host_name, HVR_MAX_HOSTNAME + 1);
	strncpy(host_name2, r_array2->host_name, HVR_MAX_HOSTNAME + 1);
	rc = strncmp(host_name1, host_name2, HVR_MAX_HOSTNAME + 1);

	return (rc);
}
/*P1010118 end */
/*P1010120 end */

/*# *******************************************************************
hvrlsdev用
ボリュームIDでソートする場合のqsort用のcomparison関数

返り値
 0  :		異常終了(ボリュームIDが等しい場合)
 負 :		正常終了(第一引数のボリュームIDが小さい)
 正 :		正常終了(第二引数のボリュームIDが小さい)

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 2つのデバイス情報のボリュームIDの文字列を比較する関数。
 qsort関数でボリュームIDを昇順に並べるために使用する。

**********************************************************************/
int hvr_cmd_volume_id_cmp(
	const void *array1,	/* i : 表示する情報を格納した構造体 */
	const void *array2)	/* i : 表示する情報を格納した構造体 */
{
	int	rc;		/* 返り値 */
	struct hvr_identify_volinfo	*r_array1;
				/* キャストした値を格納 */
	struct hvr_identify_volinfo	*r_array2;
				/* キャストした値を格納 */
	char	volume_id1[HVR_MAX_VOLUME_ID + 1];	/*P1010522*/
	char	volume_id2[HVR_MAX_VOLUME_ID + 1];	/*P1010522*/


	r_array1 = (struct hvr_identify_volinfo *)array1;
	r_array2 = (struct hvr_identify_volinfo *)array2;

	strncpy(volume_id1, r_array1->serial_number,
		HVR_MAX_VOLUME_ID + 1);			/*P1010522*/
	strncpy(volume_id2, r_array2->serial_number,
		HVR_MAX_VOLUME_ID + 1);			/*P1010522*/
	rc = strncmp(volume_id1, volume_id2,
		HVR_MAX_VOLUME_ID);

	return (rc);
}
/*P1010120 end */

/*P1010118 begin */
/*# ****************************************************************************
メッセージを標準出力、標準エラーとsyslogに出力する

返り値
  0 :		正常(SYSLOG出力できていないこともありえる)
 -1 :		内部エラー（errnoにエラーコードを返す)

ロック
 必須条件:	無し
 確保解放:	hsyslog
 確保のみ:	無し
 解放のみ:	無し

特記事項
 メッセージ長が最大4095バイトまでしか処理できない。

*******************************************************************************/
int hvr_cmd_msg(
	nl_catd	hvr_cd, /* i : メッセージカタログの識別子 */
	int msg_set,	/* i : メッセージのセット番号 */
	int msg_num,	/* i : メッセージの番号 */
	char *def_msg,	/* i : デフォルトメッセージテキストのアドレス */
	int dest,	/* i : メッセージ出力先
			 *     HVR_CMD_MSG_PUT_STDOUT:stdout
			 *     HVR_CMD_MSG_PUT_STDERR:stderr
			 *     HVR_CMD_MSG_PUT_NONE:出力しない
			 */
	int log,	/* i : syslog出力オプション
			 *     HVR_CMD_MSG_SYSLOG_PUT_YES:出力する
			 *     HVR_CMD_MSG_SYSLOG_PUT_NO:出力しない
			 */
	char *ident,	/* i : syslogを出力するプログラム名 */
	int opt,	/* i : syslogのオプションを指定する */
	int facility,	/* i : syslogのファシリティを指定する */
	int msg_level,	/* i : syslogのメッセージレベルを指定する */
	int retry,	/* i : syslogのリトライカウントを指定する
			 *     HVR_CMD_MSG_SYSLOG_RETRY_CNT:標準値(3)
			 */
	...)		/* i : 置換用の引数 */
{
	int		rc;		/* リターンコード */
	int		sv_errno;	/* errno退避用 */
	va_list 	ap;		/* 可変引数ポインタ(メッセージ用） */
	va_list 	ap2;		/* 可変引数ポインタ（syslog用） */


	rc = 0;		/* 初期化 */

	/* 可変引数リストを取得する */
	va_start(ap, retry);
	va_start(ap2, retry);

	/* va_list版の関数でメッセージ、syslog出力を行う */
	rc = hvr_cmd_vmsg(
		hvr_cd,    /*!  メッセージカタログの識別子 */
		msg_set,   /*!  メッセージのセット番号 */
		msg_num,   /*!  メッセージの番号 */
		def_msg,   /*!  デフォルトメッセージテキストのアドレス */
		dest,	   /*!  メッセージ出力先 */
		log,	   /*!  syslog出力オプション */
		ident,	   /*!  syslogを出力するプログラム名 */
		opt,	   /*!  syslogのオプションを指定する */
		facility,  /*!  syslogのファシリティを指定する */
		msg_level, /*!  syslogのメッセージレベルを指定する */
		retry,	   /*!  syslogのリトライカウントを指定する */
		ap,	   /*!  置換用の引数のva_list(メッセージ用) */
		ap2);	   /*!  置換用の引数のva_list(syslog用) */
	sv_errno = errno;	/* エラーコードを退避する */

	/* 可変引数リストをクリーンアップする */
	va_end(ap2);
	va_end(ap);

	errno = sv_errno;	/* hvr_cmd_vmsgのエラーコードを返却する */
	return (rc);
}

/*# ****************************************************************************
メッセージを標準出力、標準エラーとsyslogに出力する(va_list版）

返り値
  0 :		正常(SYSLOG出力できていないこともありえる)
 -1 :		内部エラー（errnoにエラーコードを返す)

ロック
 必須条件:	無し
 確保解放:	hsyslog
 確保のみ:	無し
 解放のみ:	無し

特記事項
 メッセージ長が最大4095バイトまでしか処理できない。
 可変引数はva_listで指定する。
 valistはメッセージ用とsyslog用で同じものを指定した場合、動作を保障しない。

*******************************************************************************/
int hvr_cmd_vmsg(
	nl_catd	hvr_cd, /* i : メッセージカタログの識別子 */
	int msg_set,	/* i : メッセージのセット番号 */
	int msg_num,	/* i : メッセージの番号 */
	char *def_msg,	/* i : デフォルトメッセージテキストのアドレス */
	int dest,	/* i : メッセージ出力先
			 *     HVR_CMD_MSG_PUT_STDOUT:stdout
			 *     HVR_CMD_MSG_PUT_STDERR:stderr
			 *     HVR_CMD_MSG_PUT_NONE:出力しない
			 */
	int log,	/* i : syslog出力オプション
			 *     HVR_CMD_MSG_SYSLOG_PUT_YES:出力する
			 *     HVR_CMD_MSG_SYSLOG_PUT_NO:出力しない
			 */
	char *ident,	/* i : syslogを出力するプログラム名 */
	int opt,	/* i : syslogのオプションを指定する */
	int facility,	/* i : syslogのファシリティを指定する */
	int msg_level,	/* i : syslogのメッセージレベルを指定する */
	int retry,	/* i : syslogのリトライカウントを指定する
			 *     HVR_CMD_MSG_SYSLOG_RETRY_CNT:標準値(3)
			 */
	va_list ap,	/* i : 置換用の引数のva_list(メッセージ用) */
	va_list ap2)	/* i : 置換用の引数のva_list(syslog用) */
{
//	int		rc;			/* リターンコード */
//	int		i;			/* リトライカウンタの更新用 */
//	int		sv_errno;		/* errno退避用 */
//	int		loop_end;		/* ループ終了判定用 */
	char		*err_msg;		/* エラーメッセージ */
	char 		msgbuf[LINE_MAX + HVR_PARAMDEF_LEN];
						/* メッセージ編集バッファ */
//	int		ident_flag;		/* 呼び出し元判定用 */


//	rc = 0;		/* 初期化 */
//	sv_errno = 0;	/* 初期化 */
//	loop_end = 0;   /* 初期化 */

	/* stdout,stderr出力 */
	switch (dest) {
	/* stdout,stderr */
	case HVR_CMD_MSG_PUT_STDOUT:
	case HVR_CMD_MSG_PUT_STDERR:
	case (HVR_CMD_MSG_PUT_STDOUT + HVR_CMD_MSG_PUT_STDERR):
		/* メッセージ出力が必要 */
		/* メッセージテキストを作成する */
		err_msg = catgets(hvr_cd, msg_set,
				msg_num,
				def_msg);
		vsnprintf(msgbuf, sizeof(msgbuf), err_msg, ap);
		msgbuf[sizeof(msgbuf)-1] = '\0';
		if ((dest & HVR_CMD_MSG_PUT_STDERR) == HVR_CMD_MSG_PUT_STDERR) {
			/* stderrにメッセージ出力 */
			fprintf(stderr, "%s", msgbuf);
		}
		if ((dest & HVR_CMD_MSG_PUT_STDOUT) == HVR_CMD_MSG_PUT_STDOUT) {
			/* stdoutにメッセージ出力 */
			fprintf(stdout, "%s", msgbuf);
		}
		break;
	case HVR_CMD_MSG_PUT_NONE:
		break;
	default:
		/* stderrにメッセージ出力 */
		fprintf(stderr, "hvr_cmd_vmsg() dest invalid\n");
		return (-1);
	}

	/* 拡張syslog出力 */
	switch (log) {
	/* syslog出力 */
	case HVR_CMD_MSG_SYSLOG_PUT_YES:
#if 0 /* Todo:拡張syslogサポートは一旦保留 */
		/* syslog用のメッセージ作成 */
		vsnprintf(msgbuf, sizeof(msgbuf), def_msg, ap2);
		msgbuf[sizeof(msgbuf)-1] = '\0';
		/* 拡張syslogデーモンへ接続する(_hopenlog()呼出し) */
		i = retry;
		loop_end = 0;   /* 初期化 */
		rc = 0;
		while (loop_end == 0) {
			rc = _hopenlog(ident, opt, facility, NULL);
			sv_errno = errno;
			if (rc == -1) {
				switch (sv_errno) {
				case ECONNREFUSED:
					/* syslogデーモン未起動 */
					loop_end = 1;
					/* syslog使用不可,
				         * リトライしない
					 */
					break;
				case ENOBUFS:
					/* メモリ不足 */
				case ENOMEM:
					/* メモリ不足 */
				case EINTR:
					/* シグナル発生 */
					/* リトライカウンタ減算 */
					i--;
					if (i <= 0) {
						/* リトライ上限を超えたら終了 */
						loop_end = 1;
					} else {
						/* リトライする */
						sleep(HVR_CMD_MSG_SLEEP_TIME);
					}
					break;
				case EINVAL:
					/* 引数不正 */
				default:
					/* 知らないエラーコード */
					/* 内部エラーで終了 */
					loop_end = 1;
				}
			} else {
				loop_end = 1; /* 正常なのでループ終了 */
			}
		}

		if (rc != 0) {
			/* _hopenlog失敗時はKALD2000-WまたはKALD8002-Wを出力 */
			/* HA Boosterから呼ばれた場合はKALD8002-Wで、
			 * HVRDLから呼ばれた場合はKALD2000-Wで
			 * メッセージテキストを作成する
			 */
			ident_flag = strncmp(ident, "hab", 3);
			if (ident_flag != 0) {
				err_msg = catgets(hvr_cd,
					HVR_MSGSET_COMMON,
					HVR_MSGID_COMMON_WSYSLOGOERR,
					HVR_MSGSTR_COMMON_WSYSLOGOERR);
			} else {
				err_msg = catgets(hvr_cd,
					HVR_MSGSET_HABCOMMON,
					HVR_MSGID_HABCOMMON_WSYSLOGOERR,
					HVR_MSGSTR_HABCOMMON_WSYSLOGOERR);
			}

			snprintf(msgbuf, sizeof(msgbuf), err_msg,
				ident, sv_errno);
			msgbuf[sizeof(msgbuf)-1] = '\0';
			/* stderrにメッセージ出力 */
			fprintf(stderr, "%s", msgbuf);

			errno = sv_errno;
			return (0);
		}

		if (rc == 0) {
			/* syslogがopen出来たのでsyslog出力する */
			loop_end = 0;   /* 初期化 */
			i = retry;
			while (loop_end == 0) {
				rc = _hsyslog((facility | msg_level),
					"%s", msgbuf);
				sv_errno = errno;
				if (rc == -1) {
					/* エラー発生 */
					switch (sv_errno) {
					case ECONNREFUSED:
						/* syslogデーモン未起動 */
						loop_end = 1;
						/* syslog使用不可,
					         * リトライしない
						 */
						break;
					case EAGAIN:
						/* システムリソース不足 */
					case ENOBUFS:
						/* メモリ不足 */
					case ENOMEM:
						/* メモリ不足 */
					case EINTR:
						/* シグナル発生 */
						/* リトライカウンタ減算 */
						i--;
						if (i <= 0) {
							/* リトライ上限を超えたら終了 */
							loop_end = 1;
						} else {
							/* リトライする */
							sleep(
							 HVR_CMD_MSG_SLEEP_TIME);
						}
						break;
					case EINVAL:
						/* 引数不正 */
					default:
						/* 知らないエラーコード */
						/* 内部エラーで終了 */
						loop_end = 1;
					}
				} else {
					loop_end = 1; /* 正常なのでループ終了 */
				}
			}
			/* 拡張syslogへの接続を終了する */
			_hcloselog();
		}

		if (rc != 0) {
			/* _hsyslog失敗時はKALD2000-WまたはKALD8002-Wを出力 */
			/* HA Boosterから呼ばれた場合はKALD8002-Wで、
			 * HVRDLから呼ばれた場合はKALD2000-Wで
			 * メッセージテキストを作成する
			 */
			ident_flag = strncmp(ident, "hab", 3);
			if (ident_flag != 0) {
				err_msg = catgets(hvr_cd,
					HVR_MSGSET_COMMON,
					HVR_MSGID_COMMON_WSYSLOGOERR,
					HVR_MSGSTR_COMMON_WSYSLOGOERR);
			} else {
				err_msg = catgets(hvr_cd,
					HVR_MSGSET_HABCOMMON,
					HVR_MSGID_HABCOMMON_WSYSLOGOERR,
					HVR_MSGSTR_HABCOMMON_WSYSLOGOERR);
			}

			snprintf(msgbuf, sizeof(msgbuf), err_msg,
				ident, sv_errno);
			msgbuf[sizeof(msgbuf)-1] = '\0';
			/* stderrにメッセージ出力 */
			fprintf(stderr, "%s", msgbuf);

			errno = sv_errno;
			return (0);
		}
#endif /* if 0 */
		break;
	case HVR_CMD_MSG_SYSLOG_PUT_NO:
		break;
	default:
		/* stderrにメッセージ出力 */
		fprintf(stderr, "hvr_cmd_vmsg() log invalid\n");
		return (-1);
	}

	return (0);
}

/*# ****************************************************************************
エラーメッセージを標準出力、標準エラーとsyslogに出力する

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 メッセージ長が最大2047バイトまでしか処理できない。
 グローバル変数 hvr_cmd_hvr_cd に事前にメッセージカタログ識別子を
 設定しておく必要がある。

*******************************************************************************/
void hvr_cmd_emsg(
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
	int 	rc;		   /*! リターンコード */
	int		sv_errno;  /* errno退避用 */
	va_list         stdout_ap; /*! 可変引数ポインタ(stdout/stderr) */
	va_list         syslog_ap; /*! 可変引数ポインタ(syslog) */
	/*! エラーメッセージ可変文字編集バッファ */
//	char	err_string[HVR_CMD_ERRSTRBUFSZ];


	/* 可変引数リストを取得する */
	va_start(stdout_ap, msg_level);
	va_start(syslog_ap, msg_level);

	/* mirrorコマンド用のエラーメッセージとsyslogを出力する。 */
	rc = hvr_cmd_vmsg(hvr_cmd_hvr_cd,
			HVR_MSGSET_COMMON,
			msgno,
			defmsg,
			dest,		/* msg出力先 */
			log,		/* msg出力先,syslog有無 */
			ident,
			(LOG_NDELAY | LOG_PID), /* syslog opt */
			LOG_USER,	/* syslog facility */
			msg_level,	/* syslog msg_level */
			HVR_CMD_MSG_SYSLOG_RETRY_CNT, /* retry count */
			stdout_ap,	/* 置換文字va_list(stdout/stderr) */
			syslog_ap);	/* 置換文字va_list(syslog) */

	sv_errno = errno;	/* エラーコードを退避する */

#if 0
	if (rc == -1) {
		/* 内部エラー発生 */
		snprintf(err_string, sizeof(err_string),
		         "%d,%d",
		          sv_errno, (FILEID + __LINE__));
		hsd_cmd_msg(hsd_cmd_hsd_cd,
	                    HVR_MSGSET_MIRROR,
	                    HVR_MSGID_MIRROR_MID2908,
	                    HVR_MSGSTR_MIRROR_MID2908,
	                    HVR_CMD_MSG_PUT_STDERR,
	                    HVR_CMD_MSG_SYSLOG_PUT_YES,
	                    ident,
	                    (LOG_NDELAY | LOG_PID), /* syslog opt */
	                    LOG_USER,	/* syslog facility */
	                    LOG_ERR,	/* syslog msg_level */
	                    HVR_CMD_MSG_SYSLOG_RETRY_CNT, /* retry count */
			    err_string); /* エラーコード */
		/* syslogが出ないだけなので処理は続行する */
	}
#endif
	/* 可変引数リストをクリーンアップする */
	va_end(syslog_ap);
	va_end(stdout_ap);

	errno = sv_errno;	/* hsd_cmd_vmsgのエラーコード返却する */

	return ;
}

/*# ********************************************************************
定義ファイルから読み込んだ定義文を解析して、
対象ホスト名、パラメータ名、パラメータ値を得る

返り値
  0	 :	成功
 -EINVAL :	linebufで渡された行の文法が不正
 -ENOMEM :	作業用のメモリ領域が確保できなかった
 -ESRCH	 :	パラメータ定義文に指定されたデバイス名を保持する
		レコードが存在しなかった

ロック
 必須条件:	ファイルロック
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
int hvr_cmd_parse_param(
	int  type,		/* i : 構文解析するコマンド種別 */
	const char *linebuf,	/* i : 定義文を格納した文字列バッファ */
	char *targetname,	/* o : パラメータの設定先名称を格納する文字列バッファ */
	char *paramname,	/* o : パラメータ名を格納する文字列バッファ */
	long long  *paramval,	/* o : パラメータ値を格納する数値バッファ */
	char *paramval_str)	/* o : パラメータ値を格納する文字列バッファ */
{
	int		i;		/*! ループカウンタ用 */
	int		tokenidx;	/*! トークンの配列番号 */
	int		tokenstridx;	/*! トークン内の文字配列番号 */
	char		tokenchar;	/*! 字句解析対象文字 */
	int		linebufidx;	/*! 字句解析する行の配列番号 */
	int		token_type;	/*! トークンの組合せタイプ */
	int		rc;		/*! リターンコード */	/*P1010125*/
	long long	paramval10;	/*! 小数パラメータ用 */	/*P1010125*/
//	int		errnum;		/*! 返り値保存用 */
//	long long	value;		/*! 計算用 */
	char		tokenchar_next;
	struct hvr_param_token	token[HVR_TOKEN_NUM];


	/* linubufで指定された文字列をトークンに分割する */
	for (i = 0; i < HVR_TOKEN_NUM; i++) {
		memset(token[i].token, '\0', HVR_TOKEN_LEN);
		token[i].flag = HVR_TOKEN_EMPTY;
	}

	/* 新たなトークンを確保する。 */
	/* 文字種別を表すフラグはHVR_TOKEN_EMPTYとしておく */
	linebufidx  = 0;
	tokenidx    = 0;
	tokenstridx = 0;
	token_type  = 0;
	memset(paramval_str, 0, HVR_PARAMVAL_STR_LEN);

	/* 1行を解析し終わるまで字句解析を繰り返す */
	while (1) {
		tokenchar = linebuf[linebufidx];
		linebufidx++;
		/* linebufから1文字読み込む */
		/* 読み込んだ1文字を解析する */
		/* 現在のトークンがパラメータの文字列の場合 */
		if (token[tokenidx].flag == HVR_TOKEN_STRING) {
			/* パラメータの文字列の終端の場合 */
			if ((tokenchar == '#')  ||
			    (tokenchar == '\n') ||
			    (tokenchar == '\r') ||
			    (tokenchar == '\0')) {
				/* paramval_strの終端の空白を取り除く。 */
				for (i = strlen(paramval_str) - 1 ; 
				    i >= 0 ; i--) {
					if (   (paramval_str[i] == ' ')
					    || (paramval_str[i] == '\t')) {
						paramval_str[i] = '\0';
					} else {
						break;
					}
				}

				/* パラメータの文字列の終端は必ず
				 * １行の終端になるので、tokenidxなどは
				 * 更新しない。
				 */
			} else {
				/* パラメータの文字列の終端ではない場合、
				 * 読み込んだ文字を現在処理中のトークンに
				 * 追記する
				 */
				paramval_str[tokenstridx++] = tokenchar;

				if (tokenstridx >= HVR_PARAMVAL_STR_LEN) {
					/* トークンに入りきれない長さの文字列が
					 * 入ってきたら、文法エラーとして扱う
					 */
					return (-EINVAL);
				}

				/* 次の文字を取りに行く。 */
				continue;
			}
		} else {
		/* 現在のトークンがパラメータの文字列ではない場合、 */
			/* 直前が":"であり、現在のトークンがまだ決まって
			 * おらず(HVR_TOKEN_EMPTYである)、
			 * その後の文字がa～zA～Zの場合、
			 * パラメータの文字列であると判断する。
			 */
			 if ((tokenidx >= 2)
			    && (token[tokenidx - 1].flag == HVR_TOKEN_COLON)
			    && (token[tokenidx].flag == HVR_TOKEN_EMPTY)
			    && (((tokenchar >='a') && (tokenchar <= 'z'))
			     || ((tokenchar >='A') && (tokenchar <= 'Z')))) {
				/* 読み込んだ文字を現在処理中のトークンに
				 * 追記する
				 */
				paramval_str[tokenstridx++] = tokenchar;

				/* １文字目なので、トークンに入りきらないかの
				 * チェックは行わない。
				 */

				/* トークンのフラグをHVR_TOKEN_STRINGに設定する */
				token[tokenidx].flag = HVR_TOKEN_STRING;

				/* 次の文字を取りに行く。 */
				continue;
			}
		}
		if ((tokenchar == ' ') || (tokenchar == '\t')) {
			/* スペースまたはタブ文字の場合
			 * トークンには入れないが、トークンの区切りとして扱う。
			 * 現在処理中のトークンがHVR_TOKEN_EMPTY以外なら
			 * 新たなトークンを確保する
			 */
			if (token[tokenidx].flag != HVR_TOKEN_EMPTY) {
				tokenidx++;
				if (tokenidx >= HVR_TOKEN_NUM) {
					return (-EINVAL);
				}
			}

		} else if ((tokenchar >= '0') && (tokenchar <= '9')) {
			/* 数字の場合
			 * 読み込んだ文字を現在処理中のトークンに追記する
			 */
			token[tokenidx].token[tokenstridx++] = tokenchar;
			if (tokenstridx >= HVR_TOKEN_LEN) {
				/* トークンに入りきれない長さの文字列が
				 * 入ってきたら、文法エラーとして扱う
				 */
				 return (-EINVAL);
			}
			/* トークンのフラグは、現状がHVR_TOKEN_EMPTYなら、
			 * HVR_TOKEN_DECIMALに設定する。
			 * 現状がHVR_TOKEN_DECIMALか
			 * HVR_TOKEN_ALPHDECならトークンの属性は変更しない。
			 */
			if (token[tokenidx].flag == HVR_TOKEN_EMPTY) {
				token[tokenidx].flag = HVR_TOKEN_DECIMAL;
			}

		} else if ((tokenchar == '_') || 
			   ((tokenchar >='a') && (tokenchar <= 'z'))) {
			/* 英字かアンダーバーの場合
			 * 読み込んだ文字を現在処理中のトークンに追記する
			 */
			token[tokenidx].token[tokenstridx++] = tokenchar;
			if (tokenstridx >= HVR_TOKEN_LEN) {
				/* トークンに入りきれない長さの文字列が
				 * 入ってきたら、文法エラーとして扱う
				 */
				 return (-EINVAL);
			}
			/* トークンのフラグをHVR_TOKEN_ALPHDECに設定する */
			token[tokenidx].flag = HVR_TOKEN_ALPHDEC;

		} else if ((type == HVR_PARSE_TYPE_ACTIVATE) &&
			   ((tokenchar >= 'A') && (tokenchar <= 'Z'))) {
			
			token[tokenidx].token[tokenstridx++] = tokenchar;
			if (tokenstridx >= HVR_TOKEN_LEN) {
				/* トークンに入りきれない長さの文字列が
				 * 入ってきたら、文法エラーとして扱う
				 */
				 return (-EINVAL);
			}
			/* トークンのフラグをHVR_TOKEN_ALPHDECに設定する */
			token[tokenidx].flag = HVR_TOKEN_ALPHDEC;

		} else if (tokenchar == ':') {
			/* コロン':'の場合、独立したトークンとなるので、
			 * 新たなトークンを確保し、読み込んだ文字を
			 * 新たなトークンに入れる。
			 */
			if (token[tokenidx].flag != HVR_TOKEN_EMPTY) {
				tokenidx++;
				if (tokenidx >= HVR_TOKEN_NUM) {
					return (-EINVAL);
				}
			}
			token[tokenidx].token[0] = tokenchar;

			/* 新たなトークンのフラグはHVR_TOKEN_COLONとする。 */
			token[tokenidx].flag = HVR_TOKEN_COLON;

			/* 処理中のトークンを、':'を入れたトークンの
			 * 次のトークンにする
			 */
			tokenidx++;
			if (tokenidx >= HVR_TOKEN_NUM) {
				return (-EINVAL);
			}
			tokenstridx = 0;

		} else if (tokenchar == '/') {
			/* スラッシュ'/'の場合
			 * 独立したトークンとなるので、新たなトークン
			 * を確保し、読み込んだ文字を新たなトークンに入れる。
			 */
			if (token[tokenidx].flag != HVR_TOKEN_EMPTY) {
				tokenidx++;
				if (tokenidx >= HVR_TOKEN_NUM) {
					/* トークンを使い果たすほど複雑な
					 * 定義文は文法エラーとする
					 */
					return (-EINVAL);
				}
			}
			token[tokenidx].token[0] = tokenchar;
			token[tokenidx].token[1] = '\0';
			/* 新たなトークンのフラグはHVR_TOKEN_SLASHとする。 */
			token[tokenidx].flag = HVR_TOKEN_SLASH;

			/* 処理中のトークンを、'/'を入れたトークンの
			 * 次のトークンにする
			 */
			tokenidx++;
			if (tokenidx >= HVR_TOKEN_NUM) {
				return (-EINVAL);
			}
			tokenstridx = 0;

		} else if ((tokenchar == '\n') || (tokenchar == '\0')) {
			/* 改行文字かヌル文字の場合
			 * 一行の終わりなので、トークンは作成しない
			 */
			/* ループを終了して構文解析に入る */
			break;

		} else if (tokenchar == '#') {
			/* #の場合
			 * これ以降はコメントなので読み飛ばす
			 */
			/* ループを終了して構文解析に入る */
			break;

		} else if (tokenchar == '.') {
			/* ピリオドの場合
			 * 独立したトークンとなるので、新たなトークンを確保し、
			 * 読み込んだ文字を新たなトークンに入れる。
			 */
			if (token[tokenidx].flag != HVR_TOKEN_EMPTY) {
				tokenidx++;
				if (tokenidx >= HVR_TOKEN_NUM) {
					/* トークンを使い果たすほど複雑な
					 * 定義文は文法エラーとする
					 */
					return (-EINVAL);
				}
			}
			token[tokenidx].token[0] = tokenchar;
			/* 新たなトークンのフラグはHVR_TOKEN_PERIODとする */
			token[tokenidx].flag = HVR_TOKEN_PERIOD;
			/* 処理中のトークンを、'.'を入れたトークンの
			 * 次のトークンにする
			 */
			tokenidx++;
			if (tokenidx >= HVR_TOKEN_NUM) {
				return (-EINVAL);
			}
			tokenstridx = 0;

		} else if (tokenchar == '-') {
			/* マイナス'-'の場合 */
			if (type == HVR_PARSE_TYPE_SETPARAM) {
				/* 独立したトークンとなるので、新たなトークンを確保し、
				 * 読み込んだ文字を新たなトークンに入れる。
				 */
				if (token[tokenidx].flag != HVR_TOKEN_EMPTY) {
					tokenidx++;
					if (tokenidx >= HVR_TOKEN_NUM) {
						/* トークンを使い果たすほど複雑な
						 * 定義文は文法エラーとする
						 */
						return (-EINVAL);
					}
				}
				token[tokenidx].token[0] = tokenchar;
				/* 新たなトークンのフラグはHVR_TOKEN_MINUSとする。 */
				token[tokenidx].flag = HVR_TOKEN_MINUS;
				/* 処理中のトークンを、'-'を入れたトークンの
				 * 次のトークンにする
				 */
				tokenidx++;
				if (tokenidx >= HVR_TOKEN_NUM) {
					return (-EINVAL);
				}
				tokenstridx = 0;
			} else {
				token[tokenidx].token[tokenstridx++] = tokenchar;
				if (tokenstridx >= HVR_TOKEN_LEN) {
					return (-EINVAL);
				}
				token[tokenidx].flag = HVR_TOKEN_ALPHDEC;
			}

		} else if (tokenchar == '\r') {
			/* 復帰文字の場合
			 * 次の1文字が改行文字であるかを判定する。
			 * 復帰文字の次が改行文字の場合
			 * EOLと判定し字句解析を終了する。
			 * 復帰文字の次が改行文字以外の場合
			 * -EINVALで終了する。
			 */
			if (linebufidx < HVR_PARAMDEF_LEN + 1) {
				tokenchar_next = linebuf[linebufidx];
				if (tokenchar_next == '\n') {
					break;
				}
			}
			return (-EINVAL);

		} else {
			/* その他の文字の場合
			 * 文法エラーであるため、
			 * -EINVALを返却値としてリターンする
			 */
			return (-EINVAL);
		}
	/*! ループはここまで */
	}

	/* 作成したトークンからパラメータ設定先名、パラメータ名を確定する */
	if (type == HVR_PARSE_TYPE_SETPARAM) {
		/* hvrsetparamからの解析要求 */
		if (token[0].flag == HVR_TOKEN_EMPTY) {
			/* トークンが空の場合
			 * 最初のトークンがHVR_TOKEN_EMPTY)の場合、
			 * 以下のように設定する。
			 * targetname ←""
			 * paramname  ←""
			 * paramval   ←0
			 */
			strncpy(targetname, "", HVR_PARAM_MAX_TARGET);
			strncpy(paramname,  "", HVR_PARAM_MAX_NAME);
			token_type = HVR_PARAM_COMMENT_SENTENCE;

//		} else if ((token[0].flag == HVR_TOKEN_ALPHDEC) &&
//			   (token[1].flag == HVR_TOKEN_COLON  ) &&
//			   (token[2].flag == HVR_TOKEN_DECIMAL) &&
//			   (token[3].flag == HVR_TOKEN_EMPTY)) {
			/* ドライバ全体のパラメータ(少数点含まない)を示す
			 * トークン列の場合
			 * トークンの並びが「英数字 - コロン - 数字」の場合、
			 * 以下のように設定する。
			 * targetname ←"driver"
			 * paramname  ←英数字
			 * paramval   ←数字
			 */
//			strncpy(targetname, HVR_CMD_STR_DRIVER, HVR_MAX_DEVNAME);
//			strncpy(paramname, token[0].token, HVR_PARAM_MAX_NAME);
//			token_type = HVR_PARAM_INT_VALUE_FOR_DRIVER;
//
//		} else if ((token[0].flag == HVR_TOKEN_ALPHDEC) &&
//			   (token[1].flag == HVR_TOKEN_COLON  ) &&
//			   (token[2].flag == HVR_TOKEN_DECIMAL) &&
//			   (token[3].flag == HVR_TOKEN_PERIOD ) &&
//			   (token[4].flag == HVR_TOKEN_DECIMAL) &&
//			   (token[5].flag == HVR_TOKEN_EMPTY)) {
			/* ドライバ全体のパラメータ(少数点含む)を示す
			 * トークン列の場合
			 * トークンの並びが「英数字 - コロン - 数字 - ピリオド -
			 * 数字」」の場合、以下のように設定する。
			 * targetname ←"driver"
			 * paramname  ←英数字
			 * paramval   ←数字・ピリオド・数字の部分を10倍する
			 */
//			strncpy(targetname, HVR_CMD_STR_DRIVER, HVR_MAX_DEVNAME);
//			strncpy(paramname, token[0].token, HVR_PARAM_MAX_NAME);
//			token_type = HVR_PARAM_DEC_VALUE_FOR_DRIVER;
//
/*P1010125 begin */
		} else if ((token[0].flag == HVR_TOKEN_ALPHDEC) &&
			   (token[1].flag == HVR_TOKEN_SLASH  ) &&
			   (token[2].flag == HVR_TOKEN_ALPHDEC) &&
			   (token[3].flag == HVR_TOKEN_COLON  ) &&
			   (token[4].flag == HVR_TOKEN_DECIMAL) &&
			   (token[5].flag == HVR_TOKEN_EMPTY)) {
			/* ホストに関するパラメータ(少数点含まない)を示すトークン列の場合
			 * トークンの並びが「英数字 - スラッシュ - 英数字 -
			 * コロン - 数字」」の場合、以下のように設定する。
			 * targetname ←最初の英数字
			 * paramname  ←2つ目の英数字
			 * paramval   ←数字
			 */
			strncpy(targetname, token[0].token, HVR_MAX_DEVNAME);
			strncpy(paramname,  token[2].token, HVR_PARAM_MAX_NAME);
			token_type = HVR_PARAM_INT_VALUE_FOR_DEVICE;

		} else if ((token[0].flag == HVR_TOKEN_ALPHDEC) &&
			   (token[1].flag == HVR_TOKEN_SLASH  ) &&
			   (token[2].flag == HVR_TOKEN_ALPHDEC) &&
			   (token[3].flag == HVR_TOKEN_COLON  ) &&
			   (token[4].flag == HVR_TOKEN_DECIMAL) &&
			   (token[5].flag == HVR_TOKEN_PERIOD ) &&
			   (token[6].flag == HVR_TOKEN_DECIMAL) &&
			   (token[7].flag == HVR_TOKEN_EMPTY)) {
			/* ホストに関するパラメータ(少数点含む)を示すトークン列の場合
			 * トークンの並びが「英数字 - スラッシュ - 英数字 -
			 * コロン - 数字 - ピリオド - 数字」の場合、
			 * 以下のように設定する。
			 * targetname ←最初の英数字
			 * paramname  ←2つ目の英数字
			 * paramval   ←数字・ピリオド・数字の部分を10倍する
			 * にそれぞれコピーする
			 */
			strncpy(targetname, token[0].token, HVR_MAX_DEVNAME);
			strncpy(paramname, token[2].token, HVR_PARAM_MAX_NAME);
			token_type = HVR_PARAM_DEC_VALUE_FOR_DEVICE;
/*P1010125 end */
//		} else if ((token[0].flag == HVR_TOKEN_ALPHDEC) &&
//			   (token[1].flag == HVR_TOKEN_SLASH  ) &&
//			   (token[2].flag == HVR_TOKEN_ALPHDEC) &&
//			   (token[3].flag == HVR_TOKEN_COLON  ) &&
//			   (token[4].flag == HVR_TOKEN_MINUS  ) &&
//			   (token[5].flag == HVR_TOKEN_DECIMAL) &&
//			   (token[6].flag == HVR_TOKEN_EMPTY)) {
			/* ホストに関するパラメータ(少数点含まない)を示すトークン列の場合
			 * トークンの並びが「英数字 - スラッシュ - 英数字 -
			 * コロン - マイナス - 数字」」の場合、以下のように設定する。
			 * targetname ←最初の英数字
			 * paramname  ←2つ目の英数字
			 * paramval   ←マイナス・数字
			 */
//			strncpy(targetname, token[0].token, HVR_MAX_DEVNAME);
//			strncpy(paramname,  token[2].token, HVR_PARAM_MAX_NAME);
//			token_type = HVR_PARAM_MINUS_INT_VALUE_FOR_DEVICE;
//
//		} else if ((token[0].flag == HVR_TOKEN_ALPHDEC) &&
//			   (token[1].flag == HVR_TOKEN_COLON  ) &&
//			   (token[2].flag == HVR_TOKEN_MINUS  ) &&
//			   (token[3].flag == HVR_TOKEN_DECIMAL) &&
//			   (token[4].flag == HVR_TOKEN_EMPTY)) {
			/* ドライバ全体のパラメータ(少数点含まない)を示す
			 * トークン列の場合
			 * トークンの並びが「英数字 - コロン - マイナス - 数字」ならば
			 * 以下のように設定する。
			 * targetname ←"driver"
			 * paramname  ←英数字
			 * paramval   ←数字
			 */
//			strncpy(targetname, HVR_CMD_STR_DRIVER, HVR_MAX_DEVNAME);
//			strncpy(paramname, token[0].token, HVR_PARAM_MAX_NAME);
//			token_type = HVR_PARAM_MINUS_INT_VALUE_FOR_DRIVER;
//
//		} else if ((token[0].flag == HVR_TOKEN_ALPHDEC) &&
//			   (token[1].flag == HVR_TOKEN_COLON  ) &&
//			   (token[2].flag == HVR_TOKEN_STRING ) &&
//			   (token[3].flag == HVR_TOKEN_EMPTY)) {
			/* ドライバ全体のパラメータ(文字列)を示す
			 * トークン列の場合
			 * トークンの並びが「英数字 - コロン - 文字列」の場合、
			 * 以下のように設定する。
			 * targetname   ←"driver"
			 * paramname    ←英数字
			 * paramval_str ←文字列
			 */
//			strncpy(targetname, HVR_CMD_STR_DRIVER, HVR_MAX_DEVNAME);
//			strncpy(paramname, token[0].token, HVR_PARAM_MAX_NAME);
//			token_type = HVR_PARAM_STR_VALUE_FOR_DRIVER;
//
//		} else if ((token[0].flag == HVR_TOKEN_ALPHDEC) &&
//			   (token[1].flag == HVR_TOKEN_COLON  ) &&
//			   (token[2].flag == HVR_TOKEN_MINUS  ) &&
//			   (token[3].flag == HVR_TOKEN_EMPTY)) {
			/* ドライバ全体のパラメータ("-")を示す
			 * トークン列の場合
			 * トークンの並びが「英数字 - コロン - マイナス」の場合、
			 * 以下のように設定する。
			 * targetname   ←"driver"
			 * paramname    ←英数字
			 * paramval_str ←"-"
			 */
//			strncpy(targetname, HVR_CMD_STR_DRIVER, HVR_MAX_DEVNAME);
//			strncpy(paramname, token[0].token, HVR_PARAM_MAX_NAME);
//			paramval_str[0] = '-';
//			token_type = HVR_PARAM_STR_VALUE_FOR_DRIVER;
		} else {			/*P1010125*/
			return (-EINVAL);	/*P1010125*/
		}				/*P1010125*/
	} else {
		/* hvrcluster -o activateからの解析要求 */
		if (token[0].flag == HVR_TOKEN_EMPTY) {
			/* トークンが空の場合 */
			strncpy(targetname, "", HVR_PARAM_MAX_TARGET);
			strncpy(paramname,  "", HVR_PARAM_MAX_NAME);
			token_type = HVR_PARAM_COMMENT_SENTENCE;

		/*! token[0]にはホスト名が格納される			  P1010503
		 *  ホスト名は英字、数字、ハイフンが指定可能		  P1010503
		 */							/*P1010503*/
		} else if (((token[0].flag == HVR_TOKEN_ALPHDEC) ||	/*P1010503*/
			    (token[0].flag == HVR_TOKEN_DECIMAL)) &&	/*P1010503*/
			   (token[1].flag == HVR_TOKEN_SLASH  ) &&
			   (token[2].flag == HVR_TOKEN_ALPHDEC) &&
			   (token[3].flag == HVR_TOKEN_COLON  ) &&
			   (token[4].flag == HVR_TOKEN_DECIMAL) &&
			   (token[5].flag == HVR_TOKEN_EMPTY  )) {
			/* トークンの並びが
			 *「英数字-スラッシュ-英数字-コロン-数字」の場合、
			 * 以下のように設定する。
			 * targetname ←最初の英数字(ホスト名)
			 * paramname  ←2つ目の英数字(パラメータ名)
			 * paramval   ←数字(値)
			 */
			/* パラメータ名の妥当性は呼び出し元で確認する */
			strncpy(targetname, token[0].token, HVR_PARAM_MAX_TARGET);
			strncpy(paramname,  token[2].token, HVR_PARAM_MAX_NAME);
			token_type = HVR_PARAM_INT_VALUE_FOR_HOST;

		} else if (((token[0].flag == HVR_TOKEN_ALPHDEC) ||	/*P1010503*/
			    (token[0].flag == HVR_TOKEN_DECIMAL)) &&	/*P1010503*/
			   (token[1].flag == HVR_TOKEN_SLASH  ) &&
			   (token[2].flag == HVR_TOKEN_ALPHDEC) &&
			   (token[3].flag == HVR_TOKEN_COLON  ) &&
			   (token[4].flag == HVR_TOKEN_STRING ) &&
			   (token[5].flag == HVR_TOKEN_EMPTY) ) {
			/* トークンの並びが
			 *「英数字-スラッシュ-英数字-コロン-文字列」の場合、
			 * 以下のように設定する。
			 * targetname   ←最初の英数字(ホスト名)
			 * paramname    ←2つ目の英数字(パラメータ名)
			 * paramval_str ←文字列
			 */
			strncpy(targetname, token[0].token, HVR_PARAM_MAX_TARGET);
			strncpy(paramname,  token[2].token, HVR_PARAM_MAX_NAME);
			token_type = HVR_PARAM_STR_VALUE_FOR_HOST;
		} else if (((token[0].flag == HVR_TOKEN_ALPHDEC) ||	/*P1010503*/
			    (token[0].flag == HVR_TOKEN_DECIMAL)) &&	/*P1010503*/
			   (token[1].flag  == HVR_TOKEN_SLASH  ) &&
			   (token[2].flag  == HVR_TOKEN_ALPHDEC) &&
			   (token[3].flag  == HVR_TOKEN_COLON  ) &&
			   (token[4].flag  == HVR_TOKEN_DECIMAL) &&
			   (token[5].flag  == HVR_TOKEN_PERIOD ) &&
			   (token[6].flag  == HVR_TOKEN_DECIMAL) &&
			   (token[7].flag  == HVR_TOKEN_PERIOD ) &&
			   (token[8].flag  == HVR_TOKEN_DECIMAL) &&
			   (token[9].flag  == HVR_TOKEN_PERIOD ) &&
			   (token[10].flag == HVR_TOKEN_DECIMAL) &&
			   (token[11].flag == HVR_TOKEN_EMPTY)) {
			/* トークンの並びが
			 *「英数字-スラッシュ-英数字-コロン-
			 *  数字-ピリオド-数字-ピリオド-数字-ピリオド-数字」の場合、
			 * 以下のように設定する。
			 * targetname   ←最初の英数字(ホスト名)
			 * paramname    ←2つ目の英数字(パラメータ名)
			 * paramval_str ←[4].[6].[8].[10]の値を結合して格納
			 */
			strncpy(targetname, token[0].token, HVR_PARAM_MAX_TARGET);
			strncpy(paramname,  token[2].token, HVR_PARAM_MAX_NAME);
			token_type = HVR_PARAM_STR_IPADDR_FOR_HOST;
		} else {
			return (-EINVAL);
		}
	}

	/* 作成したトークンを元に、構文解析を行う */
	switch (token_type) {
	case HVR_PARAM_COMMENT_SENTENCE:
		*paramval = 0;
		break;
	case HVR_PARAM_INT_VALUE_FOR_HOST:
 		sscanf(token[4].token, "%lld", paramval);
		break;
/*P1010121 begin */
/*P1020690 begin */
	case HVR_PARAM_STR_VALUE_FOR_HOST:
		/* ha_mon_nameパラメータ以外がここにきたらエラー */
		if (strncmp(paramname,
			    HVR_CLU_PARAM_HA_MON_NAME,
			    HVR_PARAM_MAX_NAME) != 0) {
			return (-EINVAL);
		}
		*paramval = 0;
		break;
/*P1020690 end */
/*P1010121 end */
	case HVR_PARAM_STR_IPADDR_FOR_HOST:
		/* IPアドレスの各値のいずれかが0～255の間でなければエラー */	/*P1010349*/
		if ((atoi(token[4].token) < 0 || atoi(token[4].token) > 255) ||	/*P1010349*/
		    (atoi(token[6].token) < 0 || atoi(token[6].token) > 255) ||	/*P1010349*/
		    (atoi(token[8].token) < 0 || atoi(token[8].token) > 255) ||	/*P1010349*/
		    (atoi(token[10].token) < 0 || atoi(token[10].token) > 255)) {	/*P1010349*/
			return (-EINVAL);					/*P1010349*/
		}								/*P1010349*/
		/* パラメータ名の妥当性は呼び出し元で確認する */
		snprintf(paramval_str, HVR_PARAMVAL_STR_LEN,
			 "%s.%s.%s.%s",
			 token[4].token, token[6].token,
			 token[8].token, token[10].token);
		break;
//	case HVR_PARAM_INT_VALUE_FOR_DRIVER:
		/* 小数第一位までで表現するパラメータで、小数部分が省略
		 * されてるケースもここに該当してしまうので、チェック
		 * して小数第一位までで表現するパラメータだった場合は
		 * 値を10倍する
		 */
// 		sscanf(token[2].token, "%lld", paramval);
//		
//		for (i = 0; i < HVR_DRV_PARAM_NUM; i++) {
//			if (strncmp(paramname,
//				    drv_info.drv_param_attr[i].param_name,
//				    HVR_PARAM_MAX_NAME) == 0) {
//
		/* 合致するパラメータが見つかった */
		/* 見つかったパラメータが小数第一位までで
		 * 表現するパラメータの場合、抽出したパラメータを10倍する
		 */
//				if ((drv_info.drv_param_attr[i].type &
//				     HVR_PARAM_DECIMAL) != 0) {
//					*paramval = *paramval * 10;
//				}
//				break;
//			}
//		}
//		break;
//	case HVR_PARAM_DEC_VALUE_FOR_DRIVER:
		/* 指定されたパラメータが整数型のパラメータの場合、
		 * 小数で指定されるのは文法エラーとして扱う
		 */
//		for (i = 0; i < HVR_DRV_PARAM_NUM; i++) {
//			if (strncmp(paramname,
//				    drv_info.drv_param_attr[i].param_name,
//				    HVR_PARAM_MAX_NAME) == 0) {
		/* 合致するパラメータが見つかった */
		/* 見つかったパラメータが整数で表現するパラメータの場合、
		 * 文法エラーとする
		 */
//				if ((drv_info.drv_param_attr[i].type &
//				     HVR_PARAM_DECIMAL) == 0) {
//					return (-EINVAL);
//				}
//				break;
//			}
//		}
		/* もし、小数点第二位以降が指定されていたら
		 * 文法エラーとして扱う
		 */
//		rc = strlen(token[4].token);
//		if (rc > 1) {
//			return -EINVAL;
//		}
//
//		sscanf(token[2].token, "%lld", &paramval10);
//		sscanf(token[4].token, "%lld", paramval);
//		*paramval += paramval10 * 10;
//		break;
/*P1010125 begin */
	case HVR_PARAM_INT_VALUE_FOR_DEVICE:
		sscanf(token[4].token, "%lld", paramval);
		
		/* 小数第一位までで表現するパラメータで、小数部分が省略
		 * されてるケースもここに該当してしまうので、チェック
		 * して小数第一位までで表現するパラメータだった場合は
		 * 値を10倍する
		 */

		for (i = 0; i < HVR_DEVICE_PARAM_NUM; i++) {
			/* パラメータ名が存在するか確認する
			 * device_infoにはデフォルトデバイス名から特定した
			 * 装置モデルの定義情報の先頭アドレスを格納してくる
			 */
			if (strncmp(paramname,
				    device_param_attr[i].param_name,
				    HVR_PARAM_MAX_NAME) == 0) {

			/* 合致するパラメータが見つかった */
			/* 見つかったパラメータが小数第一位までで表現する
			 * パラメータの場合、抽出したパラメータを10倍する
			 */
				if ((device_param_attr[i].type &
				     HVR_PARAM_DECIMAL) != 0) {
					*paramval = *paramval * 10;
				}
				break;
			}
		}
		break;
	case HVR_PARAM_DEC_VALUE_FOR_DEVICE:
		/* 指定されたパラメータが整数で表現するパラメータの場合、
		 * 小数で指定されるのは文法エラーとして扱う
		 */

		for (i = 0; i < HVR_DEVICE_PARAM_NUM; i++) {
			/* パラメータ名が存在するか確認する
			 * device_infoにはデフォルトデバイス名から特定した
			 * 装置モデルの定義情報の先頭アドレスを格納してくる
			 */
			if (strncmp(paramname,
				    device_param_attr[i].param_name,
				    HVR_PARAM_MAX_NAME) == 0) {
			/* 合致するパラメータが見つかった */
			/* 見つかったパラメータが整数で表現するパラメータの場合、
			 * 文法エラーとして-EINVALを返す
			 */
				if ((device_param_attr[i].type &
				     HVR_PARAM_DECIMAL) == 0) {
					return (-EINVAL);
				}
				break;
			}
		}
		/* もし、小数点第二位以降が指定されていたら
		 * 文法エラーとして扱う
		 */
		rc = strlen(token[6].token);
		if (rc > 1) {
			return -EINVAL;
		}
		sscanf(token[4].token, "%lld", &paramval10);
		sscanf(token[6].token, "%lld", paramval);
		*paramval += paramval10 * 10;
		break;
/*P1010125 end */
//	case HVR_PARAM_MINUS_INT_VALUE_FOR_DEVICE:
		/* 小数第一位までで表現するパラメータで、小数部分が省略
		 * され、マイナスをつけた場合もここに該当してしまうので、
		 * チェックする。小数型パラメータの場合、文法エラーとして
		 * -EINVALを返す
		 */
//		for (i = 0; i < HVR_DEVICE_PARAM_NUM; i++) {
//
			/* パラメータ名が存在するか確認する
			 * device_infoにはデフォルトデバイス名から特定した
			 * 装置モデルの定義情報の先頭アドレスを格納してくる
			 */
//
//			if (strncmp(paramname,
//				    device_info.device_param_attr[i].param_name,
//				    HVR_PARAM_MAX_NAME) == 0) {
//
//				if ((device_info.device_param_attr[i].type &
//				     HVR_PARAM_DECIMAL) != 0) {
//					return (-EINVAL);
//				}
//				break;
//			}
//		}
		/* 指定されたパラメータは整数型と判明した場合、
		 * パラメータ値を-1で乗算して値を格納する。
		 */
//		sscanf(token[5].token, "%lld", &value);
//		value 	 = (-1) * value;
//		*paramval = value;
//		break;
//	case HVR_PARAM_MINUS_INT_VALUE_FOR_DRIVER:
		/* 小数第一位までで表現するパラメータで、小数部分が省略
		 * され、マイナスをつけた場合もここに該当してしまうので、
		 * チェックする。小数型パラメータの場合、文法エラーとして
		 * -EINVALを返す
		 */
//		for (i = 0; i < HVR_DRV_PARAM_NUM; i++) {
			/* パラメータ名が存在するか確認する
			 * device_infoにはデフォルトデバイス名から特定した
			 * 装置モデルの定義情報の先頭アドレスを格納してくる
			 */
//			if (strncmp(paramname,
//				    drv_info.drv_param_attr[i].param_name,
//				    HVR_PARAM_MAX_NAME) == 0) {
//
//				if ((drv_info.drv_param_attr[i].type &
//				     HVR_PARAM_DECIMAL) != 0) {
//					return (-EINVAL);
//				}
//				break;
//			}
//		}
		/* 指定されたパラメータは整数型と判明した場合、
		 * パラメータ値を-1で乗算して値を格納する。
		 */
//		sscanf(token[3].token, "%lld", &value);
//		value 	 = (-1) * value;
//		*paramval = value;
//		break;
//	case HVR_PARAM_STR_VALUE_FOR_DRIVER:
		/* パラメータが文字列の場合、
		 * ゴミが残らないように0クリアしておく
		 */
//		*paramval = 0;
//		break;
	default:
		return (-EINVAL);
	}
	/* 本関数の処理は終了。0を返り値としてリターンする */
	return (0);
}
/*P1010118 end */

/*P1010123 begin */
/*# *******************************************************************
differenceの値(差分の量の割合、差分の量、ユーザデータ領域の容量)を表示する。

返り値
 0 :		成功

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_repli_cmd_print_difference(
	unsigned long long capacity,	/* i : ミラーの容量(block数) */
	unsigned long long diff_size,	/* i : 差分の量(block数) */
	int diff_size_valid,		/* i : diff_sizeの有効フラグ */
	int space_num,			/* i : difference表示位置までの空白数 */
	int file)			/* i : 本関数コール元のFILEID */
{
	int			i;		/*! ループ用カウンタ */
//	int			len;		/*! 文字列長格納用 */
	int			diff_percent;	/*! 表示する差分の量の割合 */
	unsigned long long	pr_capacity;	/*! 表示するsdMの容量 */
	unsigned long long	pr_diff_size;	/*! 表示する差分の量 */


	/* 内部変数の初期化 */
	i   = 0;
//	len = 0;
	diff_percent = 0;
	pr_capacity  = 0;
	pr_diff_size = 0;

	/*! space_num分の半角スペースを表示 */
	HVR_PUT_SPACE(i, space_num);

	/* 見出しの表示 */
//	len = strlen(HVR_STR_DIFFERENCE);
	printf("%s ", HVR_STR_DIFFERENCE);

	/*! sync,compareの場合は、見出しの直後にコロンを表示するが
	 *  listの場合は、動作制御オプションと位置をそろえるため、
	 *  半角スペースを挿入する必要がある。
	 */
//	if (file == HVR_FILEID_REPLI_LIST) {
//		HSDRVL_PUT_SPACE(i, H_MAX_OPT_SENTENCE_LEN - len);
//	}

	printf("%s ", H_STR_COLON);

	/* diff_sizeの値が無効の場合、N/Aを表示する。 */
	if (diff_size_valid == 0) {
		/*! stale状態のsdMでsync側のLUが構成されて
		 *  いない場合、差分の量を取得できないことがある。
		 */
		printf("%s\n", H_STR_NA);
	} else {
	/* diff_sizeの値が有効の場合、割合、容量を表示する。 */
		/*! 表示するユーザデータ領域はMB単位で端数は切り上げで表示 */
		pr_capacity =
		    (((unsigned long long)capacity * HVR_BLKSIZE) +
		    (1024 * 1024 -1)) / 1024 / 1024;

		/*! 表示する差分の量はMB単位で端数は切り上げで表示 */
		pr_diff_size =
		    (((unsigned long long)diff_size * HVR_BLKSIZE) +
		    (1024 * 1024 -1)) / 1024 / 1024;

		/*! 表示する差分の量の割合は小数点以下を切り捨てて表示 */
		diff_percent = (pr_diff_size * 100) / pr_capacity;

		/*! ただし、差分の量が1%未満の場合は切り上げて表示 */
		if ((diff_percent < 1) && (diff_size > 0)) {
			diff_percent = 1;
		}

		printf("%d%%(%lldMB/%lldMB)\n",
		    diff_percent, pr_diff_size, pr_capacity);
	}
	return (0);
}

/*# *******************************************************************
比較、および同期の進捗、平均スループットを表示する。

返り値
 0 :		成功

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_repli_cmd_print_progress_info(
	unsigned long long total_size,		/* i  : 比較、または同期を行う
						 *      サイズ(block数)
						 */
	unsigned long long complete,		/* i  : 比較、または同期が完了した
						 *      サイズ(block数)
						 */
	struct timeval *start_time,		/* i  : 開始時間 */
	struct timeval *cur_time,		/* i  : 本関数呼び出し時の時間 */
	int *last_percent,			/* io : 前回更新時のパーセント */
	unsigned long long *last_prog_time,	/* io : 前回更新時の経過時間 */
	int type)				/* i  : 行継続か改行かを指定
						 *      TYPE_INPROGRESS/
						 *      TYPE_DONE
						 */
{
	int			i;		/*! ループ用カウンタ */
	int			len;		/*! ループ用カウンタ */
	int			space_num;	/*! インデント調節用 */
	int			pr_prog_percent;/*! 表示する差分の量の割合 */
	double			pr_throughput;	/*! 表示するスループットの値 */
	unsigned long long	prog_time;	/*! 経過時間 */
	unsigned long long	pr_total_size;	/*! 表示する全容量 */
	unsigned long long	pr_complete;	/*! 表示する完了した容量 */
	unsigned long long	pr_prog_time_h;	/*! 表示する経過時間(H) */
	int			pr_prog_time_m;	/*! 表示する経過時間(M) */
	int			pr_prog_time_s;	/*! 表示する経過時間(S) */
	char work_str[128];			/*! 文字列格納用 */
	struct timeval		diff_time;      /*! 経過時間(timeval) */
	double			prog_time_high_precision;
						/*! 高精度経過時間(秒) */


	/* 内部変数の初期化 */
	i = 0;
	len = 0;
	space_num = 0;
	pr_prog_percent = 0;
	pr_throughput   = 0;
	pr_total_size   = 0;
	pr_complete     = 0;
	pr_prog_time_h  = 0;
	pr_prog_time_m  = 0;
	pr_prog_time_s  = 0;
	prog_time = 0;

	/* 進捗を算出する。 */
	pr_total_size = (((unsigned long long)total_size *
			HVR_BLKSIZE) + (1024 * 1024 -1)) / 1024 / 1024;
	pr_complete = (((unsigned long long)complete * HVR_BLKSIZE) +
		      (1024 * 1024 -1)) / 1024 / 1024;

	/* 表示する差分の量の割合を
	 * 「表示する完了した容量×100÷表示する全容量」
	 * として算出する。
	 * ただし表示する全容量が0の場合、
	 * 表示する差分の量の割合を100とする。
	 */
	if (pr_total_size == 0) {
		pr_prog_percent = 100;
	} else {
		pr_prog_percent = (pr_complete * 100) / pr_total_size;
	}

	/* 経過時間を算出する。 */
	prog_time = cur_time->tv_sec - start_time->tv_sec;

	/*! ただし経過時間が１秒未満の場合は１秒に補正する。 */
	if ((prog_time == 0) &&
	    (cur_time->tv_usec - start_time->tv_usec) != 0) {
		prog_time = 1;
	}
	pr_prog_time_h = prog_time / 3600;
	pr_prog_time_m = (prog_time % 3600) / 60;
	pr_prog_time_s = ((prog_time % 3600) % 60);

	/* 進捗度が前回更新時の進捗度と等しい場合、かつ
	 * 経過時間の秒数の1の位を切捨てた時間が前回更新時と
	 * 等しい場合、何もせずリターンする。
	 */
	if ((pr_prog_percent == *last_percent) &&
	    ((prog_time / 10) * 10) == *last_prog_time) {
		return (0);
	}

	/* 今回の進捗度と経過時間を退避しておく。 */
	*last_percent = pr_prog_percent;
	*last_prog_time = prog_time / 10 * 10;

	/* stdoutをクリアする。 */
	memcpy(work_str, HVR_REFRESH_PROGRESS_LINE,
	    sizeof(HVR_REFRESH_PROGRESS_LINE));
	printf(work_str);
	fflush(stdout);
	memset(work_str, 0, 128);

	/* 経過時間を表示する。 */
	printf("+%lld:%02d:%02d ",
	    pr_prog_time_h, pr_prog_time_m, pr_prog_time_s);

	if (pr_prog_time_h < 10) {
		space_num = 2;
	} else if (pr_prog_time_h < 100) {
		space_num = 1;
	}
	HVR_PUT_SPACE(i, space_num);

	/* 平均スループットを算出する。 */

	/* 表示する平均スループットは
	 * 「表示する完了した容量÷経過時間」で算出する。
	 * 表示する際は小数点第二位で四捨五入が行われ、小数点第一位までを
	 * MB単位で表示する。
	 * ただし、表示する全容量が0の場合、
	 * 表示する平均スループットは0MB/secとする。
	 */
	if (pr_total_size == 0) {
		pr_throughput = 0;
	} else {
		/* 秒未満も含めた高精度の経過時間を求める。 */
		timersub(cur_time, start_time, &diff_time);
		prog_time_high_precision = diff_time.tv_sec
					 + (double)diff_time.tv_usec/1000000;

		/* 経過時間が1秒未満の場合、1秒に補正する。 */
		if (prog_time_high_precision < 1.0) {
			prog_time_high_precision = 1.0;
		}
		pr_throughput = (double)pr_complete / prog_time_high_precision;
	}

	/* 表示形式に成型し、表示する。 */
	snprintf(work_str, sizeof(work_str), "%d%%(%lldMB/%lldMB) ",
		 pr_prog_percent, pr_complete, pr_total_size);

	len = strlen(work_str);
	printf("%s", work_str);
	HVR_PUT_SPACE(i, 28 - len);

	printf("%.1fMB/sec", pr_throughput);

	fflush(stdout);
	if (type == TYPE_INPROGRESS) {
		printf("\r");

	}

	return (0);
}

/*# ******************************************************************
指定されたスループットを文字列からKB/sec単位の数値に変換する

返り値
  0 :		正常終了
 -1 :		異常終了(引数不正エラー)

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*********************************************************************/
int hvr_repli_cmd_conv_throughput(
	char *throughput_arg,		/* i  : 指定されたMB/sec単位の
					 *      スループット(文字列)
					 */
	int *throughput_kb_p)		/* io : KB/sec単位のスループット
					 *      (ポインタ)
					 */
{
	int	throughput_len;		/* 指定されたスループット(文字列)の長さ
					 */
	int	throughput_mb;		/* MB/sec単位のスループット(数値) */
	int	throughput_kb;		/* KB/sec単位のスループット(数値) */
	int	throughput_kb_fin;	/* KB/sec単位のスループット
					 * (小数点第一位部分)
					 */
	char	*endptr1;		/* 数字部分の終端 */
	char	*endptr2;		/* 小数部分の終端 */
	int	i;


	throughput_kb_fin = 0;
	throughput_len = strlen(throughput_arg);

	/* 文字列の長さが、文字列をKB/sec単位の数値に変換した際、
	 * ioctlに引き渡し可能な値(intのデータ範囲の上限値の
	 * 2147483647)より大きくなる可能性のある長さの場合、
	 * 引数不正エラーでリターンする。
	 * (2147483647 KB/sec ≒ 2097151.9 MB/secなので、
	 * 文字列の長さが9より大きい場合はエラーとする。)
	 */
	if (throughput_len > 9) {
		return (-1);
	}

	/* 数値と小数点以外の文字であれば引数不正エラーでリターンする */
	for (i = 0; i < throughput_len; i++) {
		if ((isdigit(throughput_arg[i]) == 0) &&
			(throughput_arg[i] != '.')) {
			return (-1);
		}
	}

	/* 先頭が数字でない場合は、エラーとする。 */
	if (isdigit(throughput_arg[0]) == 0) {
		return (-1);
	}

	/* strtol()を用いて文字列を数値(MB/sec)に変換する */
	throughput_mb =
		(unsigned int) strtol(throughput_arg, &endptr1, 10);

	/* KB/secに換算したとき、intのデータ範囲の上限値の
	 * 2147483647より大きくなる数値
	 * (2147483647 KB/sec ≒ 2097151.9 MB/secなので、2097151より
	 * 大きい数値)の場合はエラーとする。
	 */
	if (throughput_mb > 2097151) {
		return (-1);
	}

	/* MB/secの数値をKB/secに変換する。 */
	throughput_kb = throughput_mb * 1024;

	/* 整数部分の後ろに小数点があり、その後ろに数値がある場合、
	 * KB/secに変換して加算する
	 */
	if ((*endptr1 == '.') && (isdigit(*(endptr1 + 1)) != 0)) {
		throughput_kb_fin =
			(unsigned int) strtol(endptr1 + 1, &endptr2, 10);
		endptr1 += 2;
	}

	/* 小数点第二位以下に文字列が存在した場合、
	 * または小数点のあとに数値がない場合、エラーとする
	 */
	if (*endptr1 != '\0') {
		return (-1);
	}

	/* スループットに小数部分を足す。 */
	throughput_kb += throughput_kb_fin * 1024 / 10;

	/* KB/sec単位のスループットを示すポインタに、値を格納する */
	*throughput_kb_p = throughput_kb;

	return (0);
}

/*# ********************************************************************
openチェックのリトライ制御とclose待ちのためのウェイトをする。

返り値
 0 :		リトライアウト
 1 :		リトライ

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
int hvr_open_check_retry_controller(
	int	*retry_count)	/* io : 通算のリトライカウント */
{
	int	wait_time_ms;


	/* 最大リトライ回数に達していたら、リトライアウトする。 */
	if (*retry_count >= HVR_OPEN_CHECK_RETRY_MAX_COUNT) {
		/* リトライアウトを返す。 */
		return (0);
	} else if (*retry_count >=
	    HVR_OPEN_CHECK_RETRY_SHORT_WAIT_COUNT) {
	/* 既に短いウェイト時間を行う回数に達していたら */
		/* 長いウェイト時間を設定する。 */
		wait_time_ms = HVR_OPEN_CHECK_RETRY_LONG_WAIT;
	} else {
	/* 短いウェイト時間を行う回数に達していなければ */
		/* 短いウェイト時間を設定する。 */
		wait_time_ms = HVR_OPEN_CHECK_RETRY_SHORT_WAIT;
	}

	/* closeされるのを待つ。 */
	usleep(wait_time_ms*1000);

	/* リトライ回数をカウントする。 */
	(*retry_count)++;

	/* リトライすることを返す。 */
	return (1);
}
/*P1010123 end */

/*P1010525 begin */
/*# ********************************************************************
 hvrclusterコマンド用共通関数(hvrhosts.confファイルopen処理)

返り値
 NULL :		openエラー
 conffd :	ファイルポインタ

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
  関数の引数 ope_type は現時点では未使用であるが、今後オペレーション別に
 メッセージID等コントロールできるよう用意。

***********************************************************************/
FILE *hvr_open_hosts_conf_file(
	int ope_type)			/* hvrcluster のオペレーションを示す番号 */
{
    FILE *conffd;
    int sv_errno;
    char err_string[HVR_CMD_ERRSTRBUFSZ];


    conffd = fopen(HVR_HOSTSCONFFILE, "r");
    if (conffd == NULL) {
        sv_errno = errno;
        switch (sv_errno) {
        case ENOENT:
            fprintf(stderr,
                "KALVxxxx-I hvrcluster: Hosts definition file does not exist.\n");
            break;
        case EACCES:
            fprintf(stderr,
                "KALVxxxx-E hvrcluster: No permission to read hosts definition file.\n");
            break;
        default:
            snprintf(err_string, sizeof(err_string),
                     "%d,%d", sv_errno, (FILEID + __LINE__));
            fprintf(stderr,
                "KALVxxxx-E hvrcluster: An error occurred while accessing %s. errcode=%s\n",
                HVR_HOSTSCONFFILE, err_string);
            break;
        }
        return NULL;
    }

    return conffd;
}

/*# ********************************************************************
 hvrclusterコマンド用共通関数（ホスト定義ファイル(hvrhosts.conf)内の解析処理

返り値
  0 :		正常終了
 -1 :		異常終了(文法エラー)

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 関数の引数 ope_type は現時点では未使用であるが、今後オペレーションによって
 メッセージID等コントロールできるよう用意。

***********************************************************************/
int hvr_parse_hosts_conf_file(
	FILE *conffd, 			/* ホスト定義ファイルアクセス用 */
	struct hvr_clu_activate_arg *activate_arg,
					/* パラメータ値格納用構造体 */
	int ope_type) 			/* hvrcluster のオペレーションを示す番号 */
{
	char hostdef[HVR_CMD_BUL_LEN + 1];
				/*! ホスト定義ファイルから
				 *  一行読み込む際のバッファ
				 */
	char host_name[HVR_CMD_BUL_LEN + 1];
				/*! ホスト名格納領域 */
	char param_name[HVR_CMD_BUL_LEN + 1];
				/*! パラメーター名格納領域 */
	char param_str[HVR_CMD_BUL_LEN + 1];
				/*! パラメーター値格納領域 */
	long long paramval;	/*! パラメータ値(整数値) */
	int lineno;		/*! ホスト定義ファイルの行番号 */
	int rc;			/*! 関数のリターンコード格納用 */
	int func_rc;		/*! リターンコード用 */		/*P1010609*/
	int i;			 /*! ループカウント用 */
	int param_no;		/*! パラメータ名に対応する番号 */
	int itemlen;		/*! 長さを格納するワーク */
	int index;		/*! パラメータ値格納要素番号 */
	char *search;		/* 文字検索用 */


	/* ホスト定義ファイルを解析する */
	lineno = 0;
	func_rc = 0;						/*P1010609*/
	while (fgets(hostdef, HVR_CMD_BUL_LEN + 1, conffd) != NULL) {
		lineno++;

		/* 項目を読み込む前に格納する領域を初期化する */
		memset(host_name,  0, sizeof(host_name));
		memset(param_name, 0, sizeof(param_name));
		memset(param_str,  0, sizeof(param_str));

		rc = hvr_cmd_parse_param(HVR_PARSE_TYPE_ACTIVATE,
				hostdef,
				host_name,
				param_name,
				&paramval,
				param_str);

		if (rc == -EINVAL) {
			/* 読み込んだ行の構文が不正 */
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Invalid host definition statement. lineno=%d\n",
				lineno);
			func_rc = -1;				/*P1010609*/
			continue;
		}
		/* ホスト名が空は次を処理する */
		if (host_name[0] == '\0') {
			continue;
		}

		/* ホスト名に'_'が含まれている場合はホスト名不正 */
		/*! '_'はパラメータ名では使用可能文字だが
		 *  ホスト名では使用不可の文字に分類されるため、
		 *  hvr_cmd_parse_paramで解析後にホスト名に'_'が
		 *  含まれるか確認する
		 */
		search = strchr(host_name, '_');
		if (search != NULL) {
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Invalid host name '%s' was specified. lineno=%d\n",
				host_name, lineno);
			func_rc = -1;				/*P1010609*/
			continue;
		}

		/* ホスト名の長さが上限を超えている場合、
		 * 形式不正と判断し、メッセージを出力する
		 */
		itemlen = strlen(host_name);
		if (itemlen >  HVR_MAX_HOSTNAME) {
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Invalid host name '%s' was specified. lineno=%d\n",
				host_name, lineno);
			func_rc = -1;				/*P1010609*/
			continue;
		}
		/* 読み込んだパラメータの対象を確認する */
		rc = strncmp(host_name, HVR_STR_CLUSTER, HVR_MAX_HOSTNAME);
		if (rc == 0) {
			/* クラスタ全体のパラメータを設定する */
			rc = set_cluster_param((struct hvr_clu_activate_arg *)activate_arg,			/*P1010609*/
					  param_name,
					  paramval,
					  lineno,
					  ope_type);
			if (rc != 0) {
				func_rc = -1;			/*P1010609*/
			}
			continue;
		}

		/* ホスト名が既に登録されているか確認する */
		index = -1;
		for (i = 0; i < HVR_MAX_HOSTS; i++) {
			rc = strncmp(activate_arg->hosts[i].host_name,
				     host_name, HVR_MAX_HOSTNAME);
			/* ホスト名が既に登録されていればループを抜ける */
			if (rc == 0) {
				index = i;
				break;
			}
		}
		/* ホスト名が登録されていない場合、空いている要素に登録する */
		if (index == -1) {
			for (i = 0; i < HVR_MAX_HOSTS; i++) {
				if (activate_arg->hosts[i].host_name[0] == '\0') {
					strncpy(activate_arg->hosts[i].host_name,
						host_name,
						HVR_MAX_HOSTNAME);
					index = i;
					break;
				}
			}
			/* 要素に空きがない、または3ホスト以上の定義を検出した場合、
			 * 最大ホスト数を超えているため、終了する。
			 * 01-01ではクラスタを構成できるホストは2ホストまでとする。
			 */
			if ((index == -1) || (index >= 2)) {
				fprintf(stderr,
					"KALVxxxx-E hvrcluster: Too many host definitions. lineno=%d\n",
					 lineno);
				return (-1);
			}
		}
		/* パラメータ名が有効か確認する */
		param_no = -1;
		i = 0;
		while ((param_list[i].name != NULL) &&
			(param_no == -1)) {
			if (param_list[i].kind == HVR_KIND_HOST) {
				rc = strncmp(param_list[i].name,
					  param_name,
					  strlen(param_list[i].name) + 1);
				if (rc == 0) {
					/* 有効なパラメータ */
					param_no = param_list[i].param_no;
					break;
				}
			}
			i++;
		}

		/* パラメータごとの処理を行う */
		switch (param_no) {
		case HVR_CLU_PARAM_NO_IP:
			strncpy(activate_arg->hosts[index].ip_addr, 
				param_str, 
				sizeof(activate_arg->hosts[index].ip_addr));
			break;
		case HVR_CLU_PARAM_NO_UDP_PORT:
		case HVR_CLU_PARAM_NO_TCP_SRCPORT:
		case HVR_CLU_PARAM_NO_TCP_DSTPORT:
/*P1010580 begin */
			if (((int)paramval < HVR_NETWORK_VALID_PORT_MIN) ||
			    ((int)paramval > HVR_NETWORK_VALID_PORT_MAX)) {
				/* ポート番号が範囲外の場合、エラーメッセージを出力し、次の行を処理する */
				fprintf(stderr,
					"KALVxxxx-E hvrcluster: Parameter value is out of range. lineno=%d\n",
					lineno);
				func_rc = -1;			/*P1010609*/
				continue;
			}else{
				if (param_no == HVR_CLU_PARAM_NO_UDP_PORT) {
					activate_arg->hosts[index].udp_port = 
						(int)paramval;
				} else if (param_no == HVR_CLU_PARAM_NO_TCP_SRCPORT) {
					activate_arg->hosts[index].tcp_srcport = 
						(int)paramval;
				} else {
					activate_arg->hosts[index].tcp_dstport = 
						(int)paramval;
				}
			}
/*P1010580 end */
			break;
/*P1020690 begin */
		case HVR_CLU_PARAM_NO_HA_MON_NAME:
			strncpy(activate_arg->hosts[index].ha_mon_name, 
				param_str, 
				sizeof(activate_arg->hosts[index].ha_mon_name));
			break;
/*P1020690 end */
		default:
			/* パラメータ名が無効な場合、次の行を処理する */
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Invalid parameter '%s' was specified. lineno=%d\n",
				param_name, lineno);
			func_rc = -1;				/*P1010609*/
			continue;
			break;
		}
	}
	return (func_rc);					/*P1010609*/
}

/*# ********************************************************************
 hvrclusterコマンド用共通関数（クラスタ全体のパラメータを設定処理）
 
返り値
 0:		正常終了
-1:		異常終了					P1010609

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 関数の引数 ope_type は現時点では未使用であるが、今後オペレーション別に
 メッセージID等コントロールできるよう用意。

**********************************************************************/
int set_cluster_param(
	struct hvr_clu_activate_arg *act_arg,	/* パラメータ値格納用構造体 */
	char *param_name,		/* パラメーター名格納領域 */
	long long paramval,		/* パラメータ値(整数値) */
	int  lineno,			/* ホスト定義ファイルの行番号 */
	int ope_type)			/* hvrcluster のオペレーションを示す番号 */
{
	int func_rc;			/*! リターンコード用 */	/*P1010609*/
	int rc1;			/*! リターンコード格納用 */
	int rc2;			/*! リターンコード格納用 */
	int rc3;			/*! リターンコード格納用 */	/*P1021083*/
	int rc4;			/*! リターンコード格納用 */     /*P1021253*/
	int rc5;			/*! リターンコード格納用 */	/*P1021210*/


	func_rc = 0;			/* 初期化 */		/*P1010609*/

	/* クラスタ全体のパラメータか確認する */
	rc1 = strncmp(param_name,
		      HVR_CLU_PARAM_CLUSTER_ACT_TIMEOUT,
		      HVR_PARAM_MAX_NAME);
	
	rc2 = strncmp(param_name,
		      HVR_CLU_PARAM_CLUSTER_DEACT_TIMEOUT,
		      HVR_PARAM_MAX_NAME);

	rc3 = strncmp(param_name,				/*P1021083*/
		      HVR_CLU_PARAM_CLUSTER_RECONNECT_TIMEOUT,	/*P1021253*/
		      HVR_PARAM_MAX_NAME);			/*P1021253*/
		      
	rc4 = strncmp(param_name,				/*P1021253*/
		      HVR_CLU_PARAM_HAB_ONLINE_TCP_TIMEOUT,	/*P1021083*/
		      HVR_PARAM_MAX_NAME);			/*P1021083*/
	
	rc5 = strncmp(param_name,				/*P1021210*/
		      HVR_CLU_PARAM_HVR_MAX_ASYNC_COPY_IOS,	/*P1021210*/
		      HVR_PARAM_MAX_NAME);			/*P1021210*/

	/* 指定されたパラメータがcluster_activate_timeoutの場合 */
	if (rc1 == 0) {
		/* 指定されたパラメータ値が指定可能範囲内か確認する */
		if ((paramval < HVR_CLU_MIN_CLUSTER_ACTIVATE_TIMEOUT) ||
		    (paramval > HVR_CLU_MAX_CLUSTER_ACTIVATE_TIMEOUT)) {
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Parameter value is out of range. lineno=%d\n",
				lineno);
		    	func_rc = -1;				/*P1010609*/
		} else {
			/* パラメータ値をioctl用構造体に格納する */
			act_arg->cluster_activate_timeout = (int)paramval;
		}
/*P1010609 delete */
	}
	/* 指定されたパラメータがcluster_deactivate_timeoutの場合 */
	if (rc2 == 0) {
		/* 指定されたパラメータ値が指定可能範囲内か確認する */
		if ((paramval < HVR_CLU_MIN_CLUSTER_DEACTIVATE_TIMEOUT) ||
		    (paramval > HVR_CLU_MAX_CLUSTER_DEACTIVATE_TIMEOUT)) {
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Parameter value is out of range. lineno=%d\n",
				lineno);
			func_rc = -1;				/*P1010609*/
		} else {
			/* パラメータ値をioctl用構造体に格納する */
			act_arg->cluster_deactivate_timeout = (int)paramval;
		}
/*P1010609 delete */
	}
/*P1021253 begin*/
	/* 指定されたパラメータがcluster_reconnect_timeoutの場合 */
	if (rc3 == 0) {
		/* 指定されたパラメータ値が指定可能範囲内か確認する */
		if ((paramval < HVR_CLU_MIN_CLUSTER_RECONNECT_TIMEOUT) ||
		    (paramval > HVR_CLU_MAX_CLUSTER_RECONNECT_TIMEOUT)) {
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Parameter value is out of range. lineno=%d\n",
				lineno);
			func_rc = -1;
		} else {
			/* パラメータ値をioctl用構造体に格納する */
			act_arg->cluster_reconnect_timeout = (int)paramval;
		}
	}
/*P1021253 end*/
/*P1021083 begin*/
	/* 指定されたパラメータがdsm_tcp_timeoutの場合 */
	if (rc4 == 0) {					            /*P1021253*/
		/* 指定されたパラメータ値が指定可能範囲内か確認する */
		if ((paramval < HVR_CLU_MIN_HAB_ONLINE_TCP_TIMEOUT) ||
		    (paramval > HVR_CLU_MAX_HAB_ONLINE_TCP_TIMEOUT)) {
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Parameter value is out of range. lineno=%d\n",
				lineno);
			func_rc = -1;
		} else {
			/* パラメータ値をioctl用構造体に格納する */
			act_arg->hab_online_tcp_timeout = (int)paramval;
		}
	}
/*P1021083 end*/
/*P1021210 begin*/
	/* 指定されたパラメータがhvr_max_async_copy_iosの場合 */
	if (rc5 == 0) {
		/* 指定されたパラメータ値が指定可能範囲内か確認する */
		if ((paramval < HVR_CLU_MIN_HVR_MAX_ASYNC_COPY_IOS) ||
		    (paramval > HVR_CLU_MAX_HVR_MAX_ASYNC_COPY_IOS)) {
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Parameter value is out of range. lineno=%d\n",
				lineno);
			func_rc = -1;
		} else {
			/* パラメータ値をioctl用構造体に格納する */
			act_arg->hvr_max_async_copy_ios = (int)paramval;
		}
	}
/*P1021210 end*/
	if ((rc1 != 0) && (rc2 != 0) && (rc3 != 0) && (rc4 !=0) && (rc5 != 0)) { /*P1021083*//*P1021210*//*P1021253*/
		/* パラメータ名が無効な場合、次の行を処理する */
		fprintf(stderr,
			"KALVxxxx-E hvrcluster: Invalid parameter '%s' was specified. lineno=%d\n",
			param_name, lineno);
		func_rc = -1;					/*P1010609*/
	}
	return (func_rc);					/*P1010609*/
}
/*P1010525 end */
/*P1021203 begin */
/*# ********************************************************************
指定IPアドレス(IPv4,10進数文字列)が自ホストのIPであるかを判断する

返り値
 0:	実行したホストのIPアドレスではない(自ホスト内に該当するIPを持つIFがない)
 1:	実行したホストのIPアドレスである(自ホスト内に該当するIPを持つIFがある)
-1:	異常終了(メモリ不足)
-2:     異常終了(引数形式不正)
-3:	異常終了(ネットワークIFの取得失敗)

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_is_self_host(char *ipv4addr)
{
 	struct ifconf ifc;
 	struct ifreq *ifr;
 	struct sockaddr_in *ifadr;
 	struct in_addr addr;
 	int rc;
 	int fd;
 	int num;
 	int i;


	/* 10進数IPv4表記をバイナリ形式へ変換 */
	rc = inet_aton(ipv4addr, &addr);
	if (rc != 1) {
 	 	return -2;
	}       

 	fd = socket(AF_INET, SOCK_DGRAM, 0);
 	if (fd < 0) {
		return -1;
	}

	/* ifconfの格納に必要なバッファサイズを問合せ */
	ifc.ifc_len = 0;
	ifc.ifc_ifcu.ifcu_buf = NULL;
	rc = ioctl(fd, SIOCGIFCONF, &ifc);
	if (rc < 0 || ifc.ifc_len == 0)
	{
		close(fd);
		return -3;
	}

	/* インタフェースの一覧とIPv4アドレスを取得 */
	ifc.ifc_ifcu.ifcu_buf = (void *)malloc(ifc.ifc_len);
	rc = ioctl(fd, SIOCGIFCONF, &ifc);
	if (rc < 0 || ifc.ifc_len == 0)
	{
		free(ifc.ifc_ifcu.ifcu_buf);
		close(fd);
		return -3;
	}

 	/* 取得したインターフェース数 */
	num = ifc.ifc_len / sizeof(struct ifreq);

	/* IPが一致するインターフェースを探す */
	ifr = (struct ifreq *)ifc.ifc_ifcu.ifcu_buf;
	for (i = 0; i < num; i++)
	{
		ifadr = (struct sockaddr_in *)(&ifr[i].ifr_addr);
		if (ifadr->sin_addr.s_addr == addr.s_addr) {
			free(ifc.ifc_ifcu.ifcu_buf);
			return 1;
		}
	}

	free(ifc.ifc_ifcu.ifcu_buf);
	close(fd);

	return 0;
}
/*# ********************************************************************
ホスト定義ファイルにクラスタ構成に必要なパラメータが指定されているか確認する

返り値
 0:	必要なパラメータはすべて指定されている
 1:	必要なパラメータが指定されていない

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_check_required_param_in_hostdef(
	struct hvr_clu_activate_arg *act_arg,	/* パラメータ値格納用構造体 */
	int *valid_host_num)			/* 定義ファイルで定義されたホスト数 */
{
	int	i;
	int	rc;
	int	self_host_found;
	int	must_flag;
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字編集バッファ */
	
	
	rc = 0;
	must_flag = 0;
	self_host_found = 0;
	
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (act_arg->hosts[i].host_name[0] == '\0') {
			continue;
		}
		/* 実行ホストのIPの定義が存在するか確認する */
		rc = hvr_is_self_host(act_arg->hosts[i].ip_addr);
		if (rc == 1) {
			act_arg->hosts[i].is_self_host = 1;
			self_host_found = 1;
		} else if (rc < 0) {
			/*! エラー(自ホストのIPを取得できず) */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d", rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n",
				err_string);
			must_flag = 1;
		}
		
		/* 必須パラメータが定義されているか確認する */
		if (act_arg->hosts[i].ip_addr[0] == '\0') {
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Parameters must be specified. host=%s parameter=%s\n",
				act_arg->hosts[i].host_name, HVR_CLU_PARAM_IP);
			must_flag = 1;
		}
		if (act_arg->hosts[i].udp_port == -1) {
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Parameters must be specified. host=%s parameter=%s\n",
				act_arg->hosts[i].host_name, HVR_CLU_PARAM_UDP_PORT);
			must_flag = 1;
		}
		if (act_arg->hosts[i].tcp_srcport == -1) {
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Parameters must be specified. host=%s parameter=%s\n",
				act_arg->hosts[i].host_name, HVR_CLU_PARAM_TCP_SRCPORT);
			must_flag = 1;
		}
		if (act_arg->hosts[i].tcp_dstport == -1) {
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Parameters must be specified. host=%s parameter=%s\n",
				act_arg->hosts[i].host_name, HVR_CLU_PARAM_TCP_DSTPORT);
			must_flag = 1;
		}
		*valid_host_num = *valid_host_num + 1;
	}
	if (must_flag == 1) {
		return (1);
	}
	
	/* 自ホストの情報が定義されていない場合はエラー */
	if (self_host_found == 0) {
		fprintf(stderr,
			"KALVxxxx-E hvrcluster: No definition was found for this host.\n");
		return (1);
	}
	return (0);
}
/*# ********************************************************************
パラメータ値が設定可能範囲内であるか判定した上で、パラメータ値の更新を
行う関数

返り値
 0:		成功
 -EINVAL:	linebufで渡された行の文法が不正
 -ERANGE:	無効なパラメタ値が指定された
 -EAGAIN:	当該関数内でエラーメッセージを出力済みのエラー
 -ENOENT:	無効なデバイス名が指定された

ロック
 必須条件:	ファイルロック
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 P1021203のエンハンスにより、パラメータ定義ファイル(/etc/hvrparam.conf)の
 処理はhvrsetparamコマンドとhvrclusterコマンドreconnectオペレーションで
 実行することになったため、hvrsetparam.cのsetparam()を関数名変更＆移動。

***********************************************************************/
int hvr_cmd_setparam(
	char *devname,		/* i  : デバイス名を格納する文字列バッファ
				 * 	(ドライバ全体のパラメタを表す
				 * 	場合は""を指定すること)
				 */
	char *paramname,	/* i  : パラメータ名を指定する文字列
				 * 	バッファのポインタ
				 */
	long long paramval,	/* i  : パラメータ値 */
	struct hvr_param_setparam_arg *rdev_param_regs,				/*P1021203*/
				/* i  : パラメータ格納領域の先頭アドレス */	/*P1020951*/
	int	lineno,		/* i  : パラメータ定義ファイルの行番号 */	/*P1021203*/
	char *cmd_name)		/* i  : 実行中のプログラム名 */			/*P1021203*/
{
	int	i;		/* ループ用インデクス値 */
	int	rc;		/* 各種関数の返却値 */
	int	paramidx;	/* パラメータ値の種別を示すインデクス値 */
	long long	param_min;
				/* 取得したパラメータの属性
				 * パラメータ最小値
				 */
	long long	param_max;
				/* 取得したパラメータの属性
				 * パラメータ最大値 
				 */
/*P1020951 delete*/
	int match;					/*P1020951*/
	int index;					/*P1020951*/
	struct hvr_param_setparam_arg *rdev_param;	/*P1020951*/


	/* 内部変数の初期化 */
	i         = 0;
	rc        = 0;
	paramidx  = 0;
	param_min = 0;
	param_max = 0;
	
	/* 空行またはコメント行の場合、何もせずに成功の返却値を
	 * 返してリターンする
	 */
	if ((strncmp(devname, "", 3) == 0) &&
	     (strncmp(paramname, "", 3) == 0) &&
	     (paramval == 0)) {
		/* liname=="", paramname="", paramval=0の場合 */
		return (0);
	}
	
	/* レプリケーション用擬似デバイス名の形式チェック */
	rc = hvr_check_repli_name(devname);
	
	if (rc != 0) {
		/* 指定されたデバイス名がレプリケーション用擬似デバイスの
		 * 命名規則に合致しない場合、パラメータは設定しない
		 */
		return (-ENOENT);
	}
	/*@ パラメータ値が適正か、存在しないパラメータ名を指定して
	 *  いないか、等をチェックする
	 */
	/* パラメータの属性の格納構造体に該当するパラメータ名が
	 * 存在するか検索を繰り返す
	 */
	for (i = 0; i < HVR_DEVICE_PARAM_NUM; i++) {
		/* もし、param_info構造体のparam_nameとparamnameが
		 * 一致した場合、処理を継続する。
		 */
		rc = strncmp(paramname,
			     device_param_attr[i].param_name,
			     HVR_PARAM_MAX_NAME);
		if (rc == 0) {
			/* paramnameと一致するパラメータが
			 * 見つかった場合、検索を終了する。
			 */
			break;
		}
	}
	paramidx = i;

	/* paramnameに指定したパラメータがパラメータ定義情報に
	 * 存在しない場合は、パラメータ名が不正であると判断し、
	 * -EINVALを返り値としてリターンする
	 */
	if (paramidx == HVR_DEVICE_PARAM_NUM) {
		return (-EINVAL);
	} else {
	/* 合致するエントリがある場合(else)は以下の処理を行う */
		/* いずれかの条件に当てはまるなら-EINVAL
		 * 定義されているモデルでは使用可能か
		 * 制限状態だが更新可能フラグがOFF
		 * 制限解除状態だが制限解除時更新可能フラグがOFF
		 */
		if ((device_param_attr[paramidx].flag &
			HVR_PARAM_USABLE) == 0) {
			return (-EINVAL);
		}
		
		if ((device_param_attr[paramidx].flag &
			HVR_SETPARAM_UPDATE) == 0) {
			return (-EINVAL);
		}

		/* 制限解除フラグの状態に応じたパラメタの最大値、
		 * 最小値を得る
		 */
		param_min = device_param_attr[paramidx].min_range;
		param_max = device_param_attr[paramidx].max_range;

		/* パラメータ値が設定可能範囲内か確認する。 */
		if ((paramval < param_min) || (param_max < paramval)) {
			/* 設定可能範囲外の場合は-ERANGEを
			 * 返り値にしてリターンする
			 */
			return (-ERANGE);
		}

	}

/*P1020951 begin*/
	/* リストからデバイス名を検索しパラメータ値を格納する */
	match = -1;
	for (index = 0; index < HVR_MAX_RPL_DEV; index++) {
		rdev_param = &rdev_param_regs[index];
		
		if (rdev_param->devname[0] == '\0') {
			continue;
		}
		/* 対象デバイスのパラメータを管理する領域を特定 */
		rc = strncmp(rdev_param->devname, devname, HVR_MAX_DEVNAME);
		if (rc == 0) {
			match = index;
			break;
		}
	}
	/* 対象デバイスのパラメータを管理する領域を特定できなかった場合、
	 * 空き領域に新規登録する
	 */
	if (match == -1) {
		for (index = 0; index < HVR_MAX_RPL_DEV; index++) {
			rdev_param = &rdev_param_regs[index];
			
			if (rdev_param->devname[0] == '\0') {
				/* 空きあり、デバイス名を登録する */
				match = index;
				strncpy(rdev_param->devname, devname, HVR_MAX_DEVNAME);
				break;
			}
		}
		if (match == -1) {
			/* 空きなし、デバイス名が多すぎるでエラー終了 */
			fprintf(stderr,
				"KALVxxxx-E %s: Too many devices specified.\n", /*P1021203*/
				cmd_name);					/*P1021203*/
			return (1);
		}
	}
	/* 引数に指定されたパラメータに指定された値を設定する */
	switch (paramidx) {
	case HVR_PARAM_ID_RPL_TIMEOUT:
		rdev_param->rpl_timeout.value = paramval;
		rdev_param->rpl_timeout.set = HVR_SETPARAM_UPDATE_ON;
		rdev_param->rpl_timeout.lineno = lineno;
		break;
	case HVR_PARAM_ID_VOL_RD_RCOUNT:
		rdev_param->vol_rd_rcount.value = paramval;
		rdev_param->vol_rd_rcount.set = HVR_SETPARAM_UPDATE_ON;
		rdev_param->vol_rd_rcount.lineno = lineno;
		break;
	case HVR_PARAM_ID_VOL_RD_TIMEOUT:
		rdev_param->vol_rd_timeout.value = paramval;
		rdev_param->vol_rd_timeout.set = HVR_SETPARAM_UPDATE_ON;
		rdev_param->vol_rd_timeout.lineno = lineno;
		break;
	case HVR_PARAM_ID_VOL_WR_RCOUNT:
		rdev_param->vol_wr_rcount.value = paramval;
		rdev_param->vol_wr_rcount.set = HVR_SETPARAM_UPDATE_ON;
		rdev_param->vol_wr_rcount.lineno = lineno;
		break;
	case HVR_PARAM_ID_VOL_WR_TIMEOUT:
		rdev_param->vol_wr_timeout.value = paramval;
		rdev_param->vol_wr_timeout.set = HVR_SETPARAM_UPDATE_ON;
		rdev_param->vol_wr_timeout.lineno = lineno;
		break;
	default:
		return (-EINVAL);
		break;
	}
/*P1020951 end*/
	/* 0を返り値にしてリターンする */
	return (0);
}
/*# ********************************************************************
更新したパラメータの値を共有メモリへ反映を要求する関数

返り値
 0:		成功
 1:		失敗

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 P1021203のエンハンスにより、パラメータ定義ファイル(/etc/hvrparam.conf)の
 処理はhvrsetparamコマンドとhvrclusterコマンドreconnectオペレーションで
 実行することになったため、hvrsetparam.cのsetparam_update()を関数名変更＆移動。

***********************************************************************/
int hvr_cmd_setparam_update(
	struct hvr_param_setparam_arg *rdev_param_regs,
	int  devfd,		/* i  : fd 	P1021203*/
	char *cmd_name)		/* i : 実行中のプログラム名 P1021203*/
{
	int	rc;		/* 各種関数の返却値 */
	int	index;
	int	sv_errno;	/*! errno退避用                          */
	struct	hvr_param_setparam_arg	setparam_arg;
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字編集バッファ */
	struct hvr_param_setparam_arg *rdev_param;


	/* 内部変数の初期化 */
	rc = 0;
	index = 0;
	sv_errno = 0;
	
	/* 共有メモリへパラメータを反映要求する */
	for (index = 0; index < HVR_MAX_RPL_DEV; index++) {
		rdev_param = &rdev_param_regs[index];
		
		/* デバイス名が空の場合は未使用なので次の要素を処理する */
		if (rdev_param->devname[0] == '\0') {
			continue;
		}
		
		/* ioctlの引数にデバイス単位でコピーする */
		memcpy(&setparam_arg, rdev_param,
			sizeof(struct hvr_param_setparam_arg));
		
		setparam_arg.type = TYPE_SETPARAM_RPL;
		
		/* パラメータ値を共有メモリに反映する */
		rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_SETPARAM, &setparam_arg);
		if (rc != 0) {
			sv_errno = errno;
			/* ioctl失敗で終了 */
			switch (sv_errno) {
			case EINVAL:
				snprintf(err_string, sizeof(err_string),
					 "%d,%d",
					  sv_errno, (FILEID + __LINE__));
				fprintf(stderr, 
					"KALVxxxx-E %s: Internal error occurred. errcode=%s\n", /*P1021203*/
					cmd_name, err_string);					/*P1021203*/
				break;
			default:
				/*! その他エラー */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d",
					  sv_errno, __LINE__, FILEID);
				fprintf(stderr, 
					"KALVxxxx-E %s: Error occurred. errcode=%s\n",  /*P1021203*/
					cmd_name, err_string);				/*P1021203*/
				break;
			}
			return (1);
		}
		if (setparam_arg.rc != RC_SUCCESS) {
			/* ioctl失敗で終了 */
			switch (setparam_arg.rc) {
			case RC_ENOENT_RPL:
				/* 存在しないデバイス名が指定された */
				fprintf(stderr,
					"KALVxxxx-E %s: Specified device '%s' is invalid.\n",   /*P1021203*/
					cmd_name, setparam_arg.devname);			/*P1021203*/
				break;
			case RC_DSM_ERR:
				/* 通信エラー発生 */
				fprintf(stderr,	
					"KALVxxxx-E %s: Failed due to control data communication error.\n", /*P1021203*/
					cmd_name);							    /*P1021203*/
				return (1);			/*P1020985*/
				break;
			case RC_HOST_DISCONNECT:
				/* 処理中に相手ホストが切り離された場合 */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d",
					  setparam_arg.rc, __LINE__, FILEID);
				fprintf(stderr, 
					"KALVxxxx-E %s: The remote host was disconnected during processing. errcode=%s\n" , /*P1021203*/
					cmd_name, err_string);								    /*P1021203*/
				return (1);			/*P1020985*/
				break;
			case RC_ENOENT:
				/* クラスターの状態がReadyではない */
				fprintf(stderr,	
					"KALVxxxx-E %s: Cluster status is not ready.\n", /*P1021203*/
					cmd_name);					 /*P1021203*/
				return (1);			/*P1020985*/
				break;
			default:
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d",
					  setparam_arg.rc, __LINE__, FILEID);
				fprintf(stderr, 
					"KALVxxxx-E %s: Error occurred. errcode=%s\n" , /*P1021203*/
					cmd_name, err_string);				/*P1021203*/
				return (1);			/*P1020985*/
				break;
			}
/*P1020985 delete*/
		}
	}
	/* 0を返り値にしてリターンする */
	return (0);
}
/*# ********************************************************************
パラメータ定義ファイルを読み込みパラメータを設定する関数

返り値
 0:	正常終了
 1:	エラー終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 P1021203のエンハンスにより、パラメータ定義ファイル(/etc/hvrparam.conf)の
 処理はhvrsetparamコマンドとhvrclusterコマンドreconnectオペレーションで
 実行することになったため、hvrsetparam.cのmain()から処理切り出し。

***********************************************************************/
int hvr_cmd_purse_hvrparam_and_set_param(
	int  devfd,		/* i : /dev/hvrctl用ディスクリプタ */
	char *cmd_name)		/* i : 実行中のプログラム名 */
{

	int	rc;		/*! 内部関数用リターンコード     */
	int	sv_errno;	/*! errno格納用                  */
	long	confsize;	/*! パラメタ定義ファイルのサイズ */
	FILE	*conffd;	/*! パラメータ定義ファイルアクセス用 */
	char	paramdef[HVR_PARAMDEF_LEN + 1];
				/*! パラメータ定義ファイルから
				 *  一行読み込む際のバッファ
				 */
	char	*paramdefptr;	/*! パラメータ定義文の読み込みの成否を
				 *  格納するポインタ 
				 */
	char	*lfptr;		/*! パラメータ定義文中の改行コードを
				 *  サーチする時に使用
				 */
	int	paramdeflen;	/*! パラメータ定義文の長さ */
	char	devname[HVR_MAX_DEVNAME];
				/*! パラメータ定義文から抽出したデバイス名 */
	char	paramname[HVR_PARAM_MAX_NAME]; 
				/*! パラメータ定義文から抽出したパラメータ名 */
	long long	paramval;
				/*! パラメータ定義文から抽出したパラメータ値 */
	char	paramval_str[HVR_PARAMVAL_STR_LEN];
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字編集バッファ */
	int	lineno;		/*! パラメータ定義ファイルの行番号 */
	struct hvr_param_setparam_arg *rdev_param_regs;	/*P1020951*/
	int rdev_param_size;				/*P1020951*/

	sv_errno = 0;
	lineno = 0;

	/* パラメータ定義ファイル(/etc/hvrparam.conf)をオープンする */
	conffd = fopen(HVR_PARAMCONFFILE, "r");

	/* もし、パラメータ定義ファイルのオープンに失敗した場合、
	 * 以下の処理を実行する
	 */
	if (conffd == NULL) {
		/* errnoの値によって処理を分岐する(switch) */
		sv_errno = errno;
		switch (sv_errno) {
		/* errno=ENOENTの場合 */
		case ENOENT:
			/* パラメータ定義ファイルが存在しない
			 * KALD2222-Iメッセージを出力して終了する 
			 */
			fprintf(stderr,
				"KALVxxxx-I %s: Parameter definition file does not exist.\n",
				cmd_name);
			break;
		/* errno=EACCESの場合 */
		case EACCES:
			/* 設定ファイルへのアクセス権が無い
			 * KALD2228-Eメッセージを出力して終了する 
			 */
			fprintf(stderr,
				"KALVxxxx-E %s: No permission to read parameter definition file.\n",
				cmd_name);
			break;
		/* その他の場合 */
		default:
			/* 不明なエラーが発生した */
			/* 標準エラー出力と拡張syslogにエラー発生の旨を
			 * 出力する
			 */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d",
				  sv_errno, (FILEID + __LINE__));
			fprintf(stderr,
				"KALVxxxx-E %s: An error occurred while accessing %s. errcode=%s\n",
				cmd_name, HVR_PARAMCONFFILE, err_string);
			break;
		}
		/* 設定されたリターンコードを返してコマンドを終了する */
		return (1);
	}
	
	/* パラメータ定義ファイルのサイズを取得し、
	 * 10MBを超えていればエラーにする
	 */
	/* パラメータ定義ファイルの最後尾にシークする */
	fseek(conffd, 0, SEEK_END);
	/* パラメータ定義ファイルの先頭からのオフセット値を得る */
	confsize = ftell(conffd);
	if (confsize > HVR_SETPARAM_CONFFSIZE) {
		/* パラメータ定義ファイルのサイズが10MBを
		 * 超えていた場合、KALD2240-Eメッセージを出力する
		 */
		fprintf(stderr,
			"KALVxxxx-E %s: Parameter definition file is too large.\n",
			cmd_name);

		/* パラメータ定義ファイルをクローズする */
		fclose(conffd);
		/* 失敗の戻り値を返して終了する */
		return (1);
	}
	/* パラメータ定義ファイルの先頭に巻き戻す */
	fseek(conffd, 0, SEEK_SET);

/*P1020951 begin*/
	/* デバイス単位のパラメータ値を保存する領域を確保 */
	rdev_param_regs = NULL;
	rdev_param_size = sizeof(struct hvr_param_setparam_arg) * HVR_MAX_RPL_DEV;
	rdev_param_regs = (struct hvr_param_setparam_arg *)malloc(rdev_param_size);
	if (rdev_param_regs == NULL) {
		/* 確保に失敗 */
		fprintf(stderr, 
			"KALVxxxx-E %s: Cannot allocate memory. errcode=%d,%d,%d\n" ,
			cmd_name, ENOMEM, rdev_param_size, (FILEID + __LINE__));
		
		fclose(conffd);
		return (1);
	}
	
	/* 確保した領域の初期化 */
	memset(rdev_param_regs, 0, rdev_param_size);
/*P1020951 end*/

	/* パラメータ定義ファイルの全ての行を処理するまで、
	 * パラメータの構文解析と/dev/hvrctlファイルへの書き込みを
	 * 繰り返す
	 */
	lineno = 1;
	while (fgets(paramdef, HVR_PARAMDEF_LEN + 1,
		     conffd) != NULL) {
		/* 1行がとても長い(2048バイト以上)入力があった
		 * 場合は、その行はエラーにする
		 */
		paramdeflen = strlen(paramdef);
		if (paramdeflen >= HVR_PARAMDEF_LEN) {
			/* KALD2238-Eメッセージを出力する */
			fprintf(stderr,
				"KALVxxxx-E %s: Parameter definition statement is too long. lineno=%d\n",
				cmd_name, lineno);
			/* 行末に'\n'が来るか、ファイルの最後に来るまで
			 * 繰り返し読み込み処理を行う
			 */
			do {
				lfptr = strchr(paramdef, '\n');
				if (lfptr != NULL) {
					break;
				}
				paramdefptr = fgets(paramdef,
						HVR_PARAMDEF_LEN,
						conffd);
			} while (paramdefptr != NULL); 
			/* 行末まで読み飛ばした後は次の行を
			 * 処理する
			 */
			lineno++;
			continue;
		}
		
		/* hvr_cmd_parse_param関数を呼び出し、
		 * パラメータ定義ファイルから読み出した
		 * 1行から、デバイス名、パラメータ名、
		 * パラメータ値を切り出す
		 */
		rc = hvr_cmd_parse_param(HVR_PARSE_TYPE_SETPARAM,
				paramdef, 
				devname,
				paramname, 
				&paramval,
				paramval_str);
		
		/* hvr_cmd_parse_param関数の戻り値によって、以下の処理を分岐する */
		switch (rc) {
		/*@ -EINVALの場合 */
		case -EINVAL:
			/* 不正なパラメータ定義文が指定されたと判断し、
			 * 拡張syslogと標準エラー出力にメッセージを出力する
			 */
			fprintf(stderr,
				"KALVxxxx-E %s: Invalid parameter definition statement. lineno=%d\n",
				cmd_name, lineno);
			/* 以降の処理は飛ばして次の行を処理する */
			lineno++;
			continue;
		/*@ ゼロの場合 */
		case 0:
			/* ここでは何もしない。分岐を終了して、
			 * 分岐処理以降の処理を行う
			 */
			break;

		/*@ その他の場合 */
		default:
			/* ここに来ることはないはず */
			/* 拡張syslogと標準エラー出力に
			 *  MSG_CMD_INTERNAL_ERRORを出力する
			 */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d",
				  rc, (FILEID + __LINE__));
			fprintf(stderr,
				"KALVxxxx-E %s: Internal error occurred. errcode=%s\n",
				cmd_name, err_string);
			/* パラメータ定義ファイルをクローズする */
			free(rdev_param_regs);		/*P1020951*/
			fclose(conffd);

			/* 1を返してコマンドを終了する */
			return (1);
		}
		/* hvr_cmd_setparam関数を呼び出し、パラメータ値の範囲チェックと
		 * パラメータ更新処理を行う P1021203
		 */
		rc = hvr_cmd_setparam(devname, paramname,	/*P1021203*/
			      paramval,
			      rdev_param_regs,			/*P1021203*/
			      lineno,				/*P1021203*/
			      cmd_name);			/*P1021203*/

		/* hvr_cmd_setparam関数の戻り値によって、以下の処理を分岐する P1021203*/
		switch (rc) {
		/*@ -EINVALの場合 */
		case -EINVAL:
			/*@ 存在しないパラメータ名が指定された */
			/* 拡張syslogと標準エラー出力に
			 * パラメータ名不正のmsgを出力する
			 */
			fprintf(stderr,
				"KALVxxxx-E %s: Invalid parameter '%s' was specified. lineno=%d\n",
				cmd_name, paramname, lineno);
			break;

		/*@ -ERANGEの場合 */
		case -ERANGE:
			/*@ パラメータ値が範囲を超えている */
			/* 拡張syslogと標準エラー出力に
			 * パラメータ値不正のmsgを出力する
			 */
			fprintf(stderr,
				"KALVxxxx-E %s: Parameter value is out of range. lineno=%d\n",
				cmd_name, lineno);
			break;
			
		/*@ -ENOENTの場合 */
		case -ENOENT:
			/*@ 存在しないデバイス名が指定された */
			fprintf(stderr,
				"KALVxxxx-E %s: Specified device '%s' is invalid. lineno=%d\n",
				cmd_name, devname, lineno);
			break;
			
		/*@ ゼロの場合 */
		case 0:
			/*@ パラメータ名/パラメータ値ともに
			 *  適正な値が設定されており、
			 *  パラメータ設定処理は正常に終了した
			 */
			/*! ここでは何もしない */
			break;

		/*@ 1の場合 */
		case 1:
			/* エラー検出時に既にmsgを出力している
			 * 場合に該当。
			 * ここではメッセージは出力せず、
			 * コマンドをエラー終了させる。
			 * パラメータ定義ファイル、
			 * メッセージカタログをクローズする
			 */
			/* ここまで設定したパラメータを共有メモリに
			 * 反映し終了する 
			 */						/*P1020951*/
			hvr_cmd_setparam_update(			/*P1021203*/
					rdev_param_regs, devfd, 	/*P1021203*/
					cmd_name);			/*P1021203*/
			free(rdev_param_regs);				/*P1020951*/
			fclose(conffd);
			return (1);
			break;

		/*@ その他の場合 */
		default:
			/* ここに来ることは有り得ない */
			/* 拡張syslogと標準エラー出力に内部矛盾
			 * を示すmsgを出力する
			 */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d",
				  rc, (FILEID + __LINE__));
			fprintf(stderr,
				"KALVxxxx-E %s: Internal error occurred. errcode=%s\n",
				cmd_name, err_string);
			/* ここまで設定したパラメータを共有メモリに
			 * 反映し終了する 
			 */						/*P1020951*/
			hvr_cmd_setparam_update(			/*P1021203*/
					rdev_param_regs, devfd,		/*P1021203*/
					cmd_name);			/*P1021203*/
			free(rdev_param_regs);				/*P1020951*/
			/* パラメータ定義ファイルをクローズする */
			fclose(conffd);
			/* 1を返してコマンドを終了する */
			return (1);
		}
		/* パラメータ定義ファイルの次の行を処理する */
		lineno++;
	}
	/*! 繰り返し処理ここまで */
	
/*P1020951 begin*/
	/* 設定したパラメータを共有メモリに反映する */
	rc = hvr_cmd_setparam_update(					/*P1021203*/
				rdev_param_regs, devfd, 		/*P1021203*/
				cmd_name);				/*P1021203*/
	if (rc != 0) {
		free(rdev_param_regs);
		fclose(conffd);
		return (1);
	}
	/* 確保したパラメータ用領域を解放する */
	free(rdev_param_regs);
/*P1020951 end*/
	
	/* パラメータ定義ファイルをcloseする */
	fclose(conffd);
	
	/* コマンドを実行した旨を標準出力と拡張syslogに出力する */
	fprintf(stderr,
		"KALVxxxx-I %s: Parameters have been set.\n",
		cmd_name);

	/* 0を返してコマンドを終了する */
	return (0);
}

/*# ********************************************************************
 ボリュームエイリアス定義ファイルopen処理関数

返り値
 NULL :		openエラー
 conffd :	ファイルポインタ

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
  無し。
***********************************************************************/
FILE *hvr_open_vol_conf_file(
	char *cmd_name)		/* ボリュームエイリアス定義ファイルを
				 * openするコマンド名
				 */
{
	FILE *conffd;
	int sv_errno;
	char err_string[HVR_CMD_ERRSTRBUFSZ];


	conffd = fopen(HVR_VOLCONFFILE, "r");
	if (conffd == NULL) {
		sv_errno = errno;
		switch (sv_errno) {
		case ENOENT:
			fprintf(stderr,
				"KALVxxxx-E %s: Volume alias definition file does not exist.\n",
				cmd_name);
			break;
		case EACCES:
			fprintf(stderr,
				"KALVxxxx-E %s: No permission to read Volume alias definition file.\n",
				cmd_name);
			break;
		default:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d", sv_errno, (FILEID + __LINE__));
			fprintf(stderr,
				"KALVxxxx-E %s: An error occurred while accessing %s. errcode=%s\n",
				cmd_name, HVR_VOLCONFFILE, err_string);
			break;
		}
		return NULL;
	}
	return conffd;
}
/*# ********************************************************************
コマンドを実行したホストのホスト名(自ホスト名)を設定する関数

返り値
 0:	正常終了
 -1:	エラー終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 hvrhosts.confから解析済みのactivate_argから自ホスト名を取得する

***********************************************************************/
int hvr_cmd_gethostname(
	char *host_name,				/* ホスト名を設定する領域 */
	struct hvr_clu_activate_arg *activate_arg)	/* hvrhosts.confの解析結果 *//*P1021316*/
{
	int i;
	int found;


	found = 0;

/*P1021316 delete */

/*P1021316 begin */
	/* 初期化 */
	memset(host_name, 0, (HVR_MAX_HOSTNAME + 1));

	/* hvrhosts.confから自ホストのホスト名を取得する */
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (activate_arg->hosts[i].is_self_host == 1) {
			strncpy(host_name, 
			    activate_arg->hosts[i].host_name,
			    HVR_MAX_HOSTNAME);
			host_name[HVR_MAX_HOSTNAME] = '\0';
			found = 1;
			break;
		}
	}

	/* 自ホストが見つからない場合はエラー */
	if (found == 0) {
		return(-1);
	}
/*P1021316 end */

	return(0);
}
/*P1021203 end*/
