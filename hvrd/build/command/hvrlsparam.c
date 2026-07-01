/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */
/* P1010131 add file */

const char copyright[] =
"Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511\n";

const char license[] =
"Licensed Material of Hitachi, Ltd.\n\
Reproduction, use, modification or disclosure otherwise than\n\
permitted in the License Agreement is strictly prohibited.\n";

#include <errno.h>
#include <fcntl.h>
#include <hsyslog.h>
#include <syslog.h>
#include <nl_types.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <ctype.h>
#include <sys/ioctl.h>

#include "hvr_macros.h"
#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"
#include "hvr_ioctl.h"
#include "hvrlsparam.h"

/* 以下の値はグローバル変数で持たせておく */
	/* カタログのディスクリプタ       */
	/* 当該ファイルの処理中の行番号   */
	/* /dev/hvrctl用ディスクリプタ    */
nl_catd hvr_cmd_hvr_cd;
int lineno = 0;
int devfd;

/*# ****************************************************************************
Usage(KALD2604-I メッセージ)を標準エラー出力に出力する

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し。

*******************************************************************************/
void hvrlsparam_usage(void)
{
	/* パラメタ表示コマンドの使用方法を標準エラー出力に出力する
	 * KALD2604-I Usage: hvrlsparam [-d device-name [-p parameter-name]]
	 *                   hvrlsparam -a -d device-name [-p parameter-name]
	 */

	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrlsparam [-d device-name [-p parameter-name]]\n                  hvrlsparam -a -d device-name [-p parameter-name]\n"
		);
//	hsd_cmd_msg(hvr_cmd_hvr_cd,
//		 HSDRVL_MSGSET_LSPARAM,
//		 HSDRVL_MSGID_LSPARAM_USAGE,
//		 HSDRVL_MSGSTR_LSPARAM_USAGE,
//		 HSDRVL_CMD_MSG_PUT_STDERR,
//		 HSDRVL_CMD_MSG_SYSLOG_PUT_NO,
//		 HSDRVL_LSPARAM_IDENT,
//		 (LOG_NDELAY | LOG_PID),
//		 LOG_USER,
//		 LOG_INFO,
//		 HSDRVL_CMD_MSG_SYSLOG_RETRY_CNT);
	return;
}

/*# ****************************************************************************
Hitachi Volume Replication Driver for Linux の各種パラメータを表示する

返り値
 0:		正常終了
 1:		異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し。

*******************************************************************************/
int main(
	int	argc,			/* i : コマンドライン引数の数     */
	char	*argv[])		/* i : コマンドライン引数の配列   */
{

	int	return_code;		/* コマンドの返り値               */
	int	i;			/* ループ用カウンタ               */
	int	rc;			/* 返り値                         */
	uint	flag;		/* フラグの判定用 *//*P1020316*/
	int	errnum;			/* errno保存用                    */
	char	devname[HVR_MAX_DEVNAME + 1];
					/* -d オプション 指定デバイス名   */
	char	paramname[HVR_PARAM_MAX_NAME + 1];
					/* -p オプション 指定パラメータ   */
	int	paramname_len;		/* -p オプション 指定パラメータ長 */
	int	error_flag;		/* 構文解析エラーフラグ           */
	
	
	return_code = 0;
	rc = 0;
	flag = 0;			/*P1020316*/
	errnum   = 0;
	paramname_len = 0;
	error_flag = 0;		/*P1020316*/
	memset(&devname,   0, HVR_MAX_DEVNAME + 1);
	memset(&paramname, 0, HVR_PARAM_MAX_NAME + 1);

	/* (標準エラー出力へ出力する際に使う)メッセージカタログをオープンする */
	/*! カタログオープンに失敗した場合は、デフォルトメッセージを使用する */
	/*! 第2引数のゼロは、環境変数LANGを参照することを意味している */
	hvr_cmd_hvr_cd = catopen(HVR_CATALOG, 0);

	/*! 表示系コマンドはコマンドラインを出力しない*/
	/* 引数チェックを行う */

	return_code = hvrlsparam_argcheck(
		argc,			/* 引数数                           */
		argv,			/* 引数                             */
		&flag,		/* 指定されたオプションを示すフラグ *//*P1020316*/
		devname,		/* -d オプション 指定デバイス名     */
		paramname,		/* -p オプション 指定パラメータ     */
		&paramname_len);	/* -p オプション 指定パラメータ長   */
	
	if (return_code != 0) {
		catclose(hvr_cmd_hvr_cd);
		return (1);
	}
	
	/* /dev/hvrctlをオープンする */
	devfd = open(HVR_DRVCTL_IFDEV_PATH, O_RDONLY);
	
	/* オープンに失敗した場合は、エラーメッセージを出力し、
	 * 返り値-１で本関数を終了する。
	 */
	if (devfd == -1) {
		errnum = errno;
		switch (errnum) {
		case ENOMEM:
			/*! メモリ不足 */
			fprintf(stderr, 
				"KALVxxxx-E hvrlsparam: Cannot allocate memory. errcode=%d,%d,%d\n",
				errnum, 0, __LINE__);
			break;
/*P1021358 begin*/
		case ENOENT:
			/*! /dev/hvrctlが存在しない */
			fprintf(stderr, 
				"KALVxxxx-E hvrlsparam: Hitachi Volume Replication Driver was not loaded.\n");
			break;
/*P1021358 end*/
		default:
			/*! その他のエラー */
			fprintf(stderr, 
				"KALVxxxx-E hvrlsparam: Error occurred. errcode=%d,%d\n",
				errnum, __LINE__);
			break;
		}
		catclose(hvr_cmd_hvr_cd);
		return (1);
	}
	
	/* -dオプションが指定された場合
	 * デバイスがVOLか擬似デバイスは特定する。
	 */
	if ((flag & D_MASK) == D_MASK) {	/*P1020316*/
		/* レプリケーション用擬似デバイス名の形式チェック */
		rc = hvr_check_repli_name(devname);
		
		if (rc != 0) {
			fprintf(stderr, 
				"KALVxxxx-E hvrlsparam: Specified device '%s' is invalid.\n",
				devname);
			close(devfd);
			catclose(hvr_cmd_hvr_cd);
			return (1);
		}
		/* -pオプションが指定された場合
		 * 指定されたパラメータが有効か確認する。
		 */
		if ((flag & P_MASK) == P_MASK) {	/*P1020316*/
			error_flag = 1;
			for (i = 0; i < HVR_DEVICE_PARAM_NUM; i++) {
				/* 指定されたパラメータが定義されているか確認する */
				rc = strncmp(paramname,
					     device_param_attr[i].param_name,
					     HVR_PARAM_MAX_NAME);
				if (rc == 0) {
					/* 指定されたパラメータが有効か確認する */
					if ((device_param_attr[i].flag & 
						HVR_RPL_UPDATE) != 0) {
						error_flag = 0;
						break;
					}
				}
			}
			/* 指定されたパラメータ名が不正 */
			if (error_flag == 1) {
				fprintf(stderr, 
					"KALVxxxx-E hvrlsparam: Invalid parameter '%s' was specified.\n",
					paramname);
				close(devfd);
				catclose(hvr_cmd_hvr_cd);
				return (1);
			}
		}
	}
	/* -aオプションが指定された場合
	 * hvrlsparam_option_a()を呼び出す。
	 */
	if ((flag & A_MASK) == A_MASK) {			/*P1020316*/
		rc = hvrlsparam_option_a(flag, 			/*P1020316*/
					 devname,	/*P1010505*/
					 paramname);

	} else if ((flag & D_MASK) == D_MASK) {		/*P1020316*/
	/* -aオプションが指定されておらず、-dオプションが
	 * 指定された場合、-pオプションの有無で処理を分岐する
	 */
		/* -pオプションが指定されている場合には、
		 * 引数に-pオプションで指定されたパラメータの
		 * 情報を設定しhsdlsparam_option_d()を呼び出す。
		 */
		if ((flag & P_MASK) == P_MASK) {		/*P1020316*/
			rc = hvrlsparam_option_d(flag, 		/*P1020316*/
						 devname,
						 paramname);
			
		/* -pオプションが指定されていない場合には、
		 * 引数にパラメータの情報を設定せずに
		 * hvrlsparam_option_d()を呼び出す。
		 */
		} else {
			rc = hvrlsparam_option_d(flag, 		/*P1020316*/
						 devname, 
						 NULL);
		}
	} else {
	/* その他の場合(-a,-d,-pオプションが
	 * 指定されていない場合)
	 * hvrlsparam_option_null()を呼び出す。
	 */
		rc = hvrlsparam_option_null(flag);		/*P1020316*/
	}
	if (rc == 0) {
		return_code = 0;
	} else {
		return_code = 1;
	}

	/* /dev/hvrctlのクローズ */
	close(devfd);
	/* メッセージカタログのクローズ */
	catclose(hvr_cmd_hvr_cd);
	return (return_code);
}

/*# ****************************************************************************
コマンドの引数チェックを行う

返り値
 0:		正常終了
 -EINVAL:	引数不正

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し。

*******************************************************************************/
int hvrlsparam_argcheck(
	int	argc,			/* i : コマンドライン引数の数         */
	char	*argv[],		/* i : コマンドライン引数の配列       */
	uint	*flag,		/* o : 処理ルーチンタイプ             *//*P1020316*/
	char	devname[],		/* o : -d オプション 指定デバイス名   */
	char	paramname[],		/* o : -p オプション 指定パラメータ   */
	int	*paramname_len)		/* o : -p オプション 指定パラメータ長 */
{
	int		return_code;
	int		optcd;
	int		old_opterr;	/* 元のopterr変数 */
	char		*arg_devname;
	char		*arg_paramname;
	int		arg_len;
	extern int	opterr;		/* getopt()用 */
	extern int	optind;		/* getopt()用 */


	return_code = 0;
	*flag = 0;				/*P1020316*/
	arg_devname = NULL;
	arg_paramname = NULL;

	/* getopt()がエラーメッセージを出力するのを抑止する。 */
	old_opterr = opterr;
	opterr = 0;

	/* 引数のオプションを１つずつ読み込む。 */
	while (1) {
		optcd = getopt(argc, argv, "ad:p:");

		/* 引数のオプションがなくなった場合、読み込みをやめる。 */
		if (optcd == -1) {
			break;
		}

		switch (optcd) {
		/* -aオプションがあった場合、 */
		case 'a':
			/* -aオプションが重複している場合、構文エラー。 */
			if ((*flag & A_MASK) == A_MASK) {	/*P1020316*/
				return_code = -EINVAL;
			}

			/* -aオプションが指定されたことを保持する。 */
			*flag |= A_MASK;					/*P1020316*/
			break;

		/* -dオプションがあった場合、 */
		case 'd':
			/* -dオプションが重複している場合、構文エラー。 */
			if ((*flag & D_MASK) == D_MASK) {	/*P1020316*/
				return_code = -EINVAL;
			}
			/* -dオプションが指定されたことを保持する。 */
			*flag |= D_MASK;					/*P1020316*/
			
			/* デバイス名を保持する。 */
			arg_devname = optarg;
			break;

		/* -pオプションがあった場合、 */
		case 'p':
			/* -pオプションが重複している場合、構文エラー。 */
			if ((*flag & P_MASK) == P_MASK) {	/*P1020316*/
				return_code = -EINVAL;
			}

			/* -pオプションが指定されたことを保持する。 */
			*flag |= P_MASK;					/*P1020316*/

			/* パラメータ名を保持する。 */
			arg_paramname = optarg;
			break;

		/* 不当なオプションがあった場合、 */
		case '?':
		default :
			/* 構文エラーとする。 */
			return_code = -EINVAL;
			break;
		}
	}

	/* opterrを変更前の値に戻す。 */
	opterr = old_opterr;

	/* オプションが付かない値だけの引数がある場合、
	 * 構文エラーとする。
	 */
	if (optind < argc) {
		return_code = -EINVAL;
	}
	
	/* -aオプションがあり、-dオプションがない場合、
	 * 構文エラーとする。
	 */
	if (((*flag & A_MASK) == A_MASK) &&	/*P1020316*/
	    ((*flag & D_MASK) == 0)) {		/*P1020316*/
		return_code = -EINVAL;
	}

	/* -dオプションがなく、-pオプションがある場合、
	 * 構文エラーとする。
	 */
	if (((*flag & D_MASK) == 0) &&		/*P1020316*/
	    ((*flag & P_MASK) == P_MASK)) {	/*P1020316*/
		return_code = -EINVAL;
	}

	/* -dオプションが指定された場合、
	 * 引数devnameにデバイス名を設定する。
	 */
	if ((*flag & D_MASK) == D_MASK) {	/*P1020316*/
		strncpy(devname, arg_devname, HVR_MAX_DEVNAME);

		/* デバイス名がデバイス名の最大長以上の場合、
		 * 文字列の終端に'\0'と一つ前に '*'を設定する。
		 * (あらゆるデバイス名と一致しないようにするため。）
		 */
		arg_len = strlen(arg_devname);
		if (arg_len >= HVR_MAX_DEVNAME) {
			devname[HVR_MAX_DEVNAME - 1] = '\0';
			devname[HVR_MAX_DEVNAME - 2] = '*';
		}
	}

	/* -pオプションが指定された場合、
	 * 引数paramnameにパラメータ名を設定する。
	 */
	if ((*flag & P_MASK) == P_MASK) {	/*P1020316*/
		strncpy(paramname, arg_paramname, HVR_PARAM_MAX_NAME);

		/* パラメータ名がパラメータ名の最大長以上の場合、
		 * 文字列の終端に'\0'と一つ前に '*'を設定する。
		 * (あらゆるパラメータ名と一致しないようにするため。）
		 */
		arg_len = strlen(arg_paramname);
		if (arg_len >= HVR_PARAM_MAX_NAME) {
			paramname[HVR_PARAM_MAX_NAME - 1] = '\0';
			paramname[HVR_PARAM_MAX_NAME - 2] = '*';
		}
		*paramname_len = strlen(paramname);
	}

	if (return_code != 0) {
		/* 標準エラー出力にエラーメッセージを出力する */
		/* KALD2602-E メッセージ出力 */
		fprintf(stderr, 
			"KALVxxxx-E hvrlsparam: Syntax error.\n"
		);
//		hsd_cmd_msg(
//			hvr_cmd_hvr_cd,
//			HSDRVL_MSGSET_LSPARAM,
//			HSDRVL_MSGID_LSPARAM_ESYNTAX,
//			HSDRVL_MSGSTR_LSPARAM_ESYNTAX,
//			HSDRVL_CMD_MSG_PUT_STDERR,
//			HSDRVL_CMD_MSG_SYSLOG_PUT_NO,
//			HSDRVL_LSPARAM_IDENT,
//			(LOG_NDELAY | LOG_PID),
//			LOG_USER,
//			LOG_ERR,
//			HSDRVL_CMD_MSG_SYSLOG_RETRY_CNT);
		/* KALD2604-I メッセージ出力 */
		hvrlsparam_usage();
	}
	return (return_code);
}

/*# ****************************************************************************
指定されたデバイスの指定されたパラメータ情報を標準出力に出力する

返り値
 0:		正常終了
-1:		異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し。

*******************************************************************************/
int hvrlsparam_option_d(
	int	flag,	/* i : コマンドに指定したオプションの有無 *//*P1020316*/
	char	*devname,	/* i : -dオプションの指定デバイス名       */
	char	*paramname)	/* i : -pオプションの指定パラメータ
	                         *     -pオプションの指定なしの場合はNULL
	                         */
{
	int	rc;


	rc = 0;
	/*! 01-01ではドライバ、VOLのパラメータは存在しない */
	/*! エラーメッセージは呼び出し先で出力済み */
	/*! *****************/
	/* RPLの処理       */
	/*! *****************/
	/* 指定したRPLのパラメータを出力する */
	rc = print_param_value(flag,		/*P1020316*/
			       devname, paramname);

	return (rc);
}

/*# ****************************************************************************
全てのデバイスのパラメータ情報を標準出力に出力する

返り値
 0:		正常終了
-1:		異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し。

*******************************************************************************/
int hvrlsparam_option_null(
	int	flag)	/* i : コマンドに指定したオプションの有無 *//*P1020316*/
{
	int	rc;


	rc = 0;
	/* driver の処理 */
	/*! 01-01ではドライバのパラメータは存在しない */

	/* VOL の処理 */
	/*! 01-01ではVOLのパラメータは存在しない */

	/*! *****************/
	/* RPLの処理        */
	/*! ******************/
	/* 全RPLのパラメータを出力する */
	rc = print_param_value(flag, NULL, NULL);	/*P1020316*/

	return (rc);
}
/*# *******************************************************************
print_param_value関数

返り値
 0:		正常終了
-1:		異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 パラメータ情報を格納する

**********************************************************************/
int print_param_value(
	int flag,		/* i : 指定された引数のフラグ     *//*P1020316*/
	char *devname,		/* i : -dで指定されたデバイス名   */
	char *paramname)	/* i : -pで指定されたパラメータ名 */
{
	int rc;			/* 返り値                         */
	int errnum;		/* errno保存用                    */
	int i;			/* ループ用カウンタ               */
	int dev_cnt;		/* 表示するデバイス数             */
	param_dev_t *head_disk;	/* 表示する情報のリストの先頭     */
	param_dev_t *new_disk;	/* 新規に追加するディスク         */
	param_dev_t *tail_disk;	/* 表示する情報のリストの最後     */
	struct hvr_param_lsparam_arg lsparam_arg;
	struct hvr_repli_devlist vol_list;
	struct hvr_repli_devinfo *list_array;
	
	
	rc = 0;
	errnum = 0;
	dev_cnt = 0;
	memset(&vol_list, 0, sizeof(struct hvr_repli_devlist));
	
	if ((flag & D_MASK) == D_MASK) {	/*P1020316*/
		/* dオプション指定有の場合、
		 * 指定されたエイリアスを格納する
		 */
		dev_cnt = 1;
		vol_list.dev_list[0].host_name[0] = '\0';
		strncpy(vol_list.dev_list[0].devname,
			devname, (size_t)HVR_MAX_DEVNAME);
	} else {
		/* dオプション指定無の場合、
		 * 擬似デバイスの一覧を取得する
		 */
		vol_list.type = TYPE_STAT_RPL_LIST;
		
		rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_REPLI_LIST, 
			   &vol_list);
		if (rc != 0) {
			errnum = errno;
			/* ioctl失敗で終了 */
			fprintf(stderr, 
				"KALVxxxx-E hvrlsparam: Error occurred. errcode=%d,%d\n",
				errnum, __LINE__);
			return (-1);
		}
		if (vol_list.rc != RC_SUCCESS) {
			/* 一覧取得失敗 */
/*P1021440 begin*/
			switch (vol_list.rc) {
			case RC_CLST_STATUS:
				/* クラスターの状態がReadyではない */
				fprintf(stderr, 
					"KALVxxxx-E hvrlsparam: Cluster status is not ready.\n");
				break;
			default:
				fprintf(stderr, 
					"KALVxxxx-E hvrlsparam: Error occurred. errcode=%d,%d\n",
					vol_list.rc, __LINE__);
				break;
			}
/*P1021440 end*/
			return (-1);
		}
		/* hvrdが管理するボリューム数を取得 */
		dev_cnt = vol_list.dev_cnt;
		
		/* ボリューム名の昇順に並べ替える */
		list_array = &(vol_list.dev_list[0]);
		qsort(list_array, dev_cnt,
			sizeof(struct hvr_repli_devinfo),
			hvr_cmd_alias_name_cmp);
	}

	/* パラメータ情報を保存する領域を確保 */
	head_disk = NULL;
	tail_disk = NULL;
	for (i = 0; i < dev_cnt; i++) {
		new_disk = (param_dev_t *)malloc(sizeof(param_dev_t));
		if (new_disk == NULL) {
			/* 確保に失敗 */
			fprintf(stderr, 
				"KALVxxxx-E hvrlsparam: Cannot allocate memory. errcode=%d,%ld,%d\n" ,
				ENOMEM, sizeof(param_dev_t), __LINE__);
			
			/* 既に確保した分を解放 */
			param_dev_free(head_disk);
			return (-1);
		}
		
		/* 確保した領域の初期化 */
		memset(new_disk, 0, sizeof(param_dev_t));
		
		/* new_diskをリストの最後に追加する */
		if (head_disk == NULL) {
			head_disk = new_disk;
			tail_disk = new_disk;
		} else {
			tail_disk->next = new_disk;
			new_disk->next = NULL;
			tail_disk = new_disk;
		}
	}
	
	/* 作成したリストにデバイス名を登録する */
	new_disk = head_disk;
	for (i = 0; i < dev_cnt; i++) {
		strncpy(new_disk->devname,
			vol_list.dev_list[i].devname,
			(size_t)HVR_MAX_DEVNAME);
		
		/* 次のリストをポイントする */
		new_disk = new_disk->next;
	}
		
	/* ioctl()のHVR_CTL_IOCTL_CMD_LSPARAMコマンドを発行して、
	 * パラメータ情報を取得する
	 */
	new_disk = head_disk;
	for (i = 0; i < dev_cnt; i++) {
		memset(&lsparam_arg, 0,
			sizeof(struct hvr_param_lsparam_arg));
		
		/* ioctlの引数を設定 */
		lsparam_arg.type = TYPE_LSPARAM_RPL;
		
		strncpy(lsparam_arg.devname, new_disk->devname,
			(size_t)HVR_MAX_DEVNAME);
		
		rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_LSPARAM, 
			   &lsparam_arg);
		
		if (rc != 0) {
			errnum = errno;
			/* ioctl失敗で終了 */
			switch (errnum) {
			case EINVAL:
				fprintf(stderr, 
					"KALVxxxx-E hvrlsparam: Internal error occurred. errcode=%d,%d\n",
					errnum, __LINE__);
				break;
			default:
				/*! その他エラー */
				fprintf(stderr, 
					"KALVxxxx-E hvrlsparam: Error occurred. errcode=%d,%d\n",
					errnum, __LINE__);
				break;
			}
			param_dev_free(head_disk);
			return (-1);
		}
		switch (lsparam_arg.rc) {
		case RC_SUCCESS:
			break;
/*P1020951 begin*/
		case RC_ENOENT_RPL:
			/*@ 存在しないデバイス名が指定された */
			fprintf(stderr,
				"KALVxxxx-E hvrlsparam: Specified device does not exist.\n");
			param_dev_free(head_disk);
			return (-1);
			break;
/*P1020951 end*/
/*P1021440 begin*/
		case RC_ENOENT:
			/*@ クラスターの状態がReadyではない */
			fprintf(stderr, 
				"KALVxxxx-E hvrlsparam: Cluster status is not ready.\n");
			param_dev_free(head_disk);
			return (-1);
			break;
/*P1021440 end*/
		default:
			errnum = lsparam_arg.rc;
			fprintf(stderr, 
				"KALVxxxx-E hvrlsparam: Error occurred. errcode=%d,%d\n",
				errnum, __LINE__);
			param_dev_free(head_disk);
			return (-1);
			break;
		}
		
		new_disk->rpl_timeout    = lsparam_arg.rpl_timeout;
		new_disk->vol_rd_rcount  = lsparam_arg.vol_rd_rcount;
		new_disk->vol_rd_timeout = lsparam_arg.vol_rd_timeout;
		new_disk->vol_wr_rcount  = lsparam_arg.vol_wr_rcount;
		new_disk->vol_wr_timeout = lsparam_arg.vol_wr_timeout;
		
		new_disk = new_disk->next;
	}
	
	/* リストに登録したパラメータ情報を出力する*/
	rc = print_param_rdev(flag, devname, 	/*P1020316*/
			      paramname, head_disk);
	
	/* 確保した領域の解放 */
	param_dev_free(head_disk);
	return (rc);
}
/*# *******************************************************************
print_param_vdev関数

返り値
  0:		正常終了
非0:		エラー

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 擬似デバイスのパラメータ値を表示する

**********************************************************************/
//int print_param_vdev(
//	int flag,		/* i : オプション判定用フラグ */
//	char *devname,		/* i : -dでエイリアス             */
//	char *paramname,
//	param_dev_t *head_disk)
//{
//	int	rc;		/* print_repli()の返り値 */
//	param_dev_t *cur_disk;
//		/* 表示情報を格納している構造体のチェーンをたどる */
//
//
//	rc = 0;
//	printf("# %s\n", HVR_CMD_COMMENT_VOL);
//
//	/* dオプション指定なしの場合、全デバイスを出力する。 */
//	/*! pオプションはdオプションが必須のため、
//	 *  dオプション指定なし、pオプション指定ありのケースはない
//	 */
//	if ((flag & HVR_HVRLSPARAM_OPTION_D) == 0) {
//		for (cur_disk = head_disk; cur_disk != NULL;
//			cur_disk = cur_disk->next) {
//			printf("# %s\n",cur_disk->devname);
//			
//			printf("%s/%s:%d\n", cur_disk->devname,
//			       HVR_PARAM_NAME_VOL_RD_RCOUNT,
//			       cur_disk->vol_rd_rcount);
//			
//			printf("%s/%s:%.1f\n", cur_disk->devname,
//			       HVR_PARAM_NAME_VOL_RD_TIMEOUT,
//			       (double)cur_disk->vol_rd_timeout/10);
//			
//			printf("%s/%s:%d\n", cur_disk->devname,
//			       HVR_PARAM_NAME_VOL_WR_RCOUNT,
//			       cur_disk->vol_wr_rcount);
//			
//			printf("%s/%s:%.1f\n", cur_disk->devname,
//			       HVR_PARAM_NAME_VOL_WR_TIMEOUT,
//			       (double)cur_disk->vol_wr_timeout/10);
//			
//			/* 次に表示するデバイスが存在する場合は、
//			 * 改行を挿入する。
//			 */
//			if (cur_disk->next != NULL) {
//				printf("\n");
//			}
//		}
//	} else {
//		/* dオプション指定あり、pオプション指定なしの場合
//		 * 特定のデバイスだけを出力する。
//		 */
//		if ((flag & HVR_HVRLSPARAM_OPTION_P) == 0) {
//			for (cur_disk = head_disk; cur_disk != NULL;
//				cur_disk = cur_disk->next) {
//				rc = strncmp(devname, cur_disk->devname, 
//						HVR_MAX_DEVNAME);
//				if (rc != 0) {
//					continue;
//				}
//				printf("# %s\n",cur_disk->devname);
//				
//				printf("%s/%s:%d\n", cur_disk->devname,
//				       HVR_PARAM_NAME_VOL_RD_RCOUNT,
//				       cur_disk->vol_rd_rcount);
//				
//				printf("%s/%s:%.1f\n", cur_disk->devname,
//				       HVR_PARAM_NAME_VOL_RD_TIMEOUT,
//				       (double)cur_disk->vol_rd_timeout/10);
//				
//				printf("%s/%s:%d\n", cur_disk->devname,
//				       HVR_PARAM_NAME_VOL_WR_RCOUNT,
//				       cur_disk->vol_wr_rcount);
//				
//				printf("%s/%s:%.1f\n", cur_disk->devname,
//				       HVR_PARAM_NAME_VOL_WR_TIMEOUT,
//				       (double)cur_disk->vol_wr_timeout/10);
//				break;
//			}
//		} else {
//		/* dオプション指定あり、pオプション指定ありの場合
//		 * 特定のデバイスだけを出力する。
//		 */
//			for (cur_disk = head_disk; cur_disk != NULL;
//				cur_disk = cur_disk->next) {
//				rc = strncmp(devname, cur_disk->devname, 
//						HVR_MAX_DEVNAME);
//				if (rc != 0) {
//					continue;
//				}
//				printf("# %s\n",cur_disk->devname);
//				
//				rc = strncmp(paramname, HVR_PARAM_NAME_VOL_RD_RCOUNT, 
//						HVR_PARAM_MAX_NAME);
//				if (rc == 0) {
//					printf("%s/%s:%d\n", cur_disk->devname,
//					       HVR_PARAM_NAME_VOL_RD_RCOUNT,
//					       cur_disk->vol_rd_rcount);
//					break;
//				}
//				rc = strncmp(paramname, HVR_PARAM_NAME_VOL_RD_TIMEOUT, 
//						HVR_PARAM_MAX_NAME);
//				if (rc == 0) {
//					printf("%s/%s:%.1f\n", cur_disk->devname,
//					       HVR_PARAM_NAME_VOL_RD_TIMEOUT,
//					       (double)cur_disk->vol_rd_timeout/10);
//					break;
//				}
//				rc = strncmp(paramname, HVR_PARAM_NAME_VOL_WR_RCOUNT, 
//						HVR_PARAM_MAX_NAME);
//				if (rc == 0) {
//					printf("%s/%s:%d\n", cur_disk->devname,
//					       HVR_PARAM_NAME_VOL_WR_RCOUNT,
//					       cur_disk->vol_wr_rcount);
//					break;
//				}
//				rc = strncmp(paramname, HVR_PARAM_NAME_VOL_WR_TIMEOUT, 
//						HVR_PARAM_MAX_NAME);
//				if (rc == 0) {
//					printf("%s/%s:%.1f\n", cur_disk->devname,
//					       HVR_PARAM_NAME_VOL_WR_TIMEOUT,
//					       (double)cur_disk->vol_wr_timeout/10);
//					break;
//				}
//			}
//		}
//	}
//	return (rc);
//}

/*# *******************************************************************
print_param_rdev関数

返り値
  0:		正常終了
非0:		エラー終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 擬似デバイスのパラメータ値を表示する

**********************************************************************/
int print_param_rdev(
	int flag,		/* i : オプション判定用フラグ         */
	char *devname,		/* i : 擬似デバイス名                 */
	char *paramname,	/* i : パラメータ名                   */
	param_dev_t *head_disk)	/* i : パラメータ情報を格納したリスト */
{
	int	rc;		/* 返り値 */
	param_dev_t *cur_disk;	/* 表示情報を格納している構造体のチェーン */


	rc = 0;
	/* 見出しの文字列を出力 */
	printf("# %s\n", HVR_CMD_COMMENT_RPL);
	
	/* dオプション指定なしの場合、全擬似デバイスを出力 */
	if ((flag & D_MASK) == 0) {		/*P1020316*/
		for (cur_disk = head_disk; cur_disk != NULL;
			cur_disk = cur_disk->next) {
		
			printf("# %s\n",cur_disk->devname);
			printf("%s/%s:%.1f\n", cur_disk->devname,
			       HVR_PARAM_NAME_RPL_TIMEOUT,
			       (double)cur_disk->rpl_timeout/10);
			
			printf("%s/%s:%d\n", cur_disk->devname,
			       HVR_PARAM_NAME_VOL_RD_RCOUNT,
			       cur_disk->vol_rd_rcount);
			
			printf("%s/%s:%.1f\n", cur_disk->devname,
			       HVR_PARAM_NAME_VOL_RD_TIMEOUT,
			       (double)cur_disk->vol_rd_timeout/10);
			
			printf("%s/%s:%d\n", cur_disk->devname,
			       HVR_PARAM_NAME_VOL_WR_RCOUNT,
			       cur_disk->vol_wr_rcount);
			
			printf("%s/%s:%.1f\n", cur_disk->devname,
			       HVR_PARAM_NAME_VOL_WR_TIMEOUT,
			       (double)cur_disk->vol_wr_timeout/10);
			
			/* 次に表示するデバイスが存在する場合は、
			 * 改行を挿入する。
			 */
			if (cur_disk->next != NULL) {
				printf("\n");
			}
		}
	} else {
		/* dオプション指定あり、pオプション指定なしの場合
		 * 特定のデバイスだけを出力する。
		 */
		if ((flag & P_MASK) == 0) {		/*P1020316*/
			for (cur_disk = head_disk; cur_disk != NULL;
				cur_disk = cur_disk->next) {
				rc = strncmp(devname, cur_disk->devname, 
						HVR_MAX_DEVNAME);
				if (rc != 0) {
					continue;
				}
				printf("# %s\n",cur_disk->devname);
				printf("%s/%s:%.1f\n", cur_disk->devname,
				       HVR_PARAM_NAME_RPL_TIMEOUT,
				       (double)cur_disk->rpl_timeout/10);
				
				printf("%s/%s:%d\n", cur_disk->devname,
				       HVR_PARAM_NAME_VOL_RD_RCOUNT,
				       cur_disk->vol_rd_rcount);
				
				printf("%s/%s:%.1f\n", cur_disk->devname,
				       HVR_PARAM_NAME_VOL_RD_TIMEOUT,
				       (double)cur_disk->vol_rd_timeout/10);
				
				printf("%s/%s:%d\n", cur_disk->devname,
				       HVR_PARAM_NAME_VOL_WR_RCOUNT,
				       cur_disk->vol_wr_rcount);
				
				printf("%s/%s:%.1f\n", cur_disk->devname,
				       HVR_PARAM_NAME_VOL_WR_TIMEOUT,
				       (double)cur_disk->vol_wr_timeout/10);
				break;
			}
		} else {
		/* dオプション指定あり、pオプション指定ありの場合
		 * 特定のデバイスだけを出力する。
		 */
			for (cur_disk = head_disk; cur_disk != NULL;
				cur_disk = cur_disk->next) {
				rc = strncmp(devname, 
					     cur_disk->devname, 
					     HVR_MAX_DEVNAME);
				if (rc != 0) {
					continue;
				}
				printf("# %s\n",cur_disk->devname);
				
				rc = strncmp(paramname, 
					     HVR_PARAM_NAME_RPL_TIMEOUT, 
					     HVR_PARAM_MAX_NAME);
				if (rc == 0) {
					printf("%s/%s:%.1f\n", 
					       cur_disk->devname,
					       HVR_PARAM_NAME_RPL_TIMEOUT,
					       (double)cur_disk->rpl_timeout/10);
					break;
				}
				rc = strncmp(paramname, 
					     HVR_PARAM_NAME_VOL_RD_RCOUNT, 
					     HVR_PARAM_MAX_NAME);
				if (rc == 0) {
					printf("%s/%s:%d\n", 
					       cur_disk->devname,
					       HVR_PARAM_NAME_VOL_RD_RCOUNT,
					       cur_disk->vol_rd_rcount);
					break;
				}
				rc = strncmp(paramname, 
					     HVR_PARAM_NAME_VOL_RD_TIMEOUT, 
					     HVR_PARAM_MAX_NAME);
				if (rc == 0) {
					printf("%s/%s:%.1f\n", 
					       cur_disk->devname,
					       HVR_PARAM_NAME_VOL_RD_TIMEOUT,
					       (double)cur_disk->vol_rd_timeout/10);
					break;
				}
				rc = strncmp(paramname, 
					     HVR_PARAM_NAME_VOL_WR_RCOUNT, 
					     HVR_PARAM_MAX_NAME);
				if (rc == 0) {
					printf("%s/%s:%d\n", 
					       cur_disk->devname,
					       HVR_PARAM_NAME_VOL_WR_RCOUNT,
					       cur_disk->vol_wr_rcount);
					break;
				}
				rc = strncmp(paramname, 
					     HVR_PARAM_NAME_VOL_WR_TIMEOUT, 
					     HVR_PARAM_MAX_NAME);
				if (rc == 0) {
					printf("%s/%s:%.1f\n", 
					       cur_disk->devname,
					       HVR_PARAM_NAME_VOL_WR_TIMEOUT,
					       (double)cur_disk->vol_wr_timeout/10);
					break;
				}
			}
		}
	}
	return (rc);
}

/*# ********************************************************************
パラメータ属性のデフォルト値や範囲などを表示する

返り値
 0:		正常終了
 1:		エラー終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し。

***********************************************************************/
int hvrlsparam_option_a(
	int	flag,	/* i : コマンドに指定したオプションの有無 *//*P1020316*/
	char	*devname,	/* i : -dで指定されたデバイス名  P1010505 */
	char	*paramname)	/* i : -p オプションで指定されたパラメータ名 */
{
	int i;				/* ループ用カウンタ           */
	int len;			/* 表示領域確保用             */
	param_attr_t *head_disk;	/* 表示する情報のリストの先頭 */
	param_attr_t *new_disk;		/* 新規に追加するディスク     */
	param_attr_t *tail_disk;	/* 表示する情報のリストの最後 */
	parammax_len_t max_len;		/* 表示情報の最大長格納用     */
/*P1010505 begin*/
	struct hvr_param_lsparam_arg lsparam_arg;
					/* 情報取得用構造体           */
	int rc;				/* ioctlの返り値              */
	int errnum;			/* errno保存用                */
/*P1010505 emd*/

	/* 変数の初期化 */
	memset(&max_len, 0, sizeof(rmax_len_t));

/*P1010505 begin*/
	memset(&lsparam_arg, 0,
		sizeof(struct hvr_param_lsparam_arg));
	
	/* ioctlの引数を設定 */
	lsparam_arg.type = TYPE_LSPARAM_RPL;
	
	/* 構成有無を確認する擬似デバイス名を格納する */
	strncpy(lsparam_arg.devname, devname,
		HVR_MAX_DEVNAME);
	
	/* devnameに指定されたデバイスが構成されているか確認する */
	rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_LSPARAM, 
		   &lsparam_arg);
	
	if (rc != 0) {
		errnum = errno;
		/* ioctl失敗で終了 */
		switch (errnum) {
		case EINVAL:
			fprintf(stderr, 
				"KALVxxxx-E hvrlsparam: Internal error occurred. errcode=%d,%d\n",
				errnum, __LINE__);
			break;
		default:
			/*! その他エラー */
			fprintf(stderr, 
				"KALVxxxx-E hvrlsparam: Error occurred. errcode=%d,%d\n",
				errnum, __LINE__);
			break;
		}
		return (1);
	}
	switch (lsparam_arg.rc) {
	case RC_SUCCESS:
		break;
	default:
		/* 構成されていない場合はエラー終了する */
		fprintf(stderr, 
			"KALVxxxx-E hvrlsparam: Error occurred. errcode=%d,%d\n",
			lsparam_arg.rc, __LINE__);
		return (1);
		break;
	}
/*P1010505 end*/
	
	/* パラメータ情報を保存する領域を確保 */
	head_disk = NULL;
	tail_disk = NULL;
	for (i = 0; i < HVR_DEVICE_PARAM_NUM; i++) {
		new_disk = (param_attr_t *)malloc(sizeof(param_attr_t));
		if (new_disk == NULL) {
			/* 確保に失敗 */
			fprintf(stderr, 
				"KALVxxxx-E hvrlsparam: Cannot allocate memory. errcode=%d,%ld,%d\n" ,
				ENOMEM, sizeof(param_attr_t), __LINE__);
			
			/* 既に確保した分を解放 */
			param_attr_free(head_disk);
			return (1);
		}
		/* 確保した領域の初期化 */
		memset(new_disk, 0, sizeof(param_attr_t));
		
		/* new_diskをリストの最後に追加する */
		if (head_disk == NULL) {
			head_disk = new_disk;
			tail_disk = new_disk;
		} else {
			tail_disk->next = new_disk;
			new_disk->next = NULL;
			tail_disk = new_disk;
		}
	}
	/* 作成したリストにパラメータの属性を登録する */
	new_disk = head_disk;
	for (i = 0; i < HVR_DEVICE_PARAM_NUM; i++) {
		strncpy(new_disk->param_name,
			device_param_attr[i].param_name,
			(size_t)HVR_PARAM_MAX_NAME);
		
		new_disk->flag = device_param_attr[i].flag;
		
		if ((device_param_attr[i].type & HVR_PARAM_DECIMAL) != 0) {
			/* パラメータの属性が小数の場合 */
			snprintf(new_disk->default_value,
				 sizeof(new_disk->default_value), "%.1f",
				 (double)device_param_attr[i].default_value_num / 10);
			
			snprintf(new_disk->range,
				 sizeof(new_disk->range), "%.1f - %.1f",
				 (double)device_param_attr[i].min_range / 10,
				 (double)device_param_attr[i].max_range / 10);
			
			snprintf(new_disk->step,
				 sizeof(new_disk->step), "%.1f",
				 (double)device_param_attr[i].step / 10);
		} else {
			/* パラメータの属性が整数の場合 */
			snprintf(new_disk->default_value,
				 sizeof(new_disk->default_value), "%lld",
				 device_param_attr[i].default_value_num);
			
			snprintf(new_disk->range,
				 sizeof(new_disk->range), "%lld - %lld",
				 device_param_attr[i].min_range,
				 device_param_attr[i].max_range);
			
			snprintf(new_disk->step,
				 sizeof(new_disk->step), "%lld",
				 device_param_attr[i].step);
		}
		/* パラメータ名の文字列長を算出 */
		len = strlen(new_disk->param_name);
		if (len > max_len.param_name) {
			max_len.param_name = len;
		}
		/* defaultの文字列長を算出 */
		len = strlen(new_disk->default_value);
		if (len > max_len.default_value) {
			max_len.default_value = len;
		}
		/* rangeの文字列長を算出 */
		len = strlen(new_disk->range);
		if (len > max_len.range) {
			max_len.range = len;
		}
		/* 次のリストをポイントする */
		new_disk = new_disk->next;
	}
	
	/* パラメータ属性のリストを表示する。 */
	print_param_attr(flag, 	/*P1020316*/
			 paramname, max_len.param_name,
			 max_len.default_value, max_len.range,
			 head_disk);

	/* 確保した領域の解放 */
	param_attr_free(head_disk);
	return (0);
}

/*# ********************************************************************
パラメータ属性を表示する

返り値
 0:		正常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し。

***********************************************************************/
int print_param_attr(
	int flag,		/* i : オプション判定用フラグ     */
	char *paramname,	/* i : 属性を表示するパラメータ名 */
	int max_param_len,	/* i : パラメータ名最大表示領域   */
	int max_default_len,	/* i : defaultの最大表示領域      */
	int max_range_len,	/* i : rangeの最大表示領域        */
	param_attr_t *head_disk)  /* i : 表示情報を格納している構造体先頭 */
{
	int rc;			/* print_vol関数の返り値          */
	int i;			/* ループ用カウンタ               */
	int len;		/* 表示領域の長さの判定用         */
	param_attr_t *cur_disk;	/* 表示情報を格納している構造体のチェーン */


	rc = 0;

	/* ヘッダの表示 */
	len = strlen(H_PARAMETER);
	if (len > max_param_len) {
		max_param_len = len;
	}
	printf("%s ", H_PARAMETER);
	for (i = max_param_len - len; i > 0; i--) {
		putchar(' ');
	}
	
	len = strlen(H_DEFAULT);
	if (len > max_default_len) {
		max_default_len = len;
	}
	printf("%s ", H_DEFAULT);
	for (i = max_default_len - len; i > 0; i--) {
		putchar(' ');
	}
	
	len = strlen(H_RANGE);
	if (len > max_range_len) {
		max_range_len = len;
	}
	printf("%s ", H_RANGE);
	for (i = max_range_len - len; i > 0; i--) {
		putchar(' ');
	}
	
	printf("%s\n", H_STEP);
	
	/* パラメータ属性を表示する */
	for (cur_disk = head_disk; cur_disk != NULL;
		cur_disk = cur_disk->next) {
		
		/* pオプション指定ありの場合、
		 * 出力対象パラメータと名称が一致しているか確認する
		 */
		if ((flag & P_MASK) == P_MASK) {	/*P1020316*/
			rc = strncmp(cur_disk->param_name, paramname,
				     HVR_PARAM_MAX_NAME);
			if (rc == 0) {
				rc = print_attr(cur_disk, max_param_len,
						max_default_len, max_range_len);
			}
		} else {
		/* pオプション指定なしの場合、全パラメータの属性を出力する */
			rc = print_attr(cur_disk, max_param_len,
					max_default_len, max_range_len);
		}
	}
	return (rc);
}
/*# *******************************************************************
print_attr関数

返り値
0:		正常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 VOLの情報を表示する。

**********************************************************************/
int print_attr(
	param_attr_t *cur_disk,	/* i : 表示情報を格納している構造体 */
	int max_param_len,	/* i : VOLの最大表示領域            */
	int max_default_len,	/* i : hostの最大表示領域           */
	int max_range_len)	/* i : 擬似デバイスの最大表示領域   */
{
	int i;			/* ループ用カウンタ                 */
	int len;		/* 文字列長格納用                   */
	
	
	/* parameterを出力する */
	printf("%s ", cur_disk->param_name);
	len = strlen(cur_disk->param_name);
	for (i = max_param_len - len; i > 0; i--) {
		putchar(' ');
	}
	
	/* defaultを出力する */
	printf("%s ", cur_disk->default_value);
	len = strlen(cur_disk->default_value);
	for (i = max_default_len - len; i > 0; i--) {
		putchar(' ');
	}
	
	/* rangeを出力する */
	printf("%s ", cur_disk->range);
	len = strlen(cur_disk->range);
	for (i = max_range_len - len; i > 0; i--) {
		putchar(' ');
	}
	
	/* stepを出力する */
	printf("%s\n", cur_disk->step);

	return (0);
}
/*# *******************************************************************
print_param_value関数内で確保する領域の解放処理

返り値
0:		正常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 param_dev_t型構造体からなるリスト用領域を解放する。

**********************************************************************/
int param_dev_free(
	param_dev_t *head_disk)	/* i : 解放する領域の先頭リスト */
{
	param_dev_t *new_disk;

	while (head_disk != NULL) {
		new_disk = head_disk;
		head_disk = new_disk->next;
		free(new_disk);
	}

	return (0);
}
/*# *******************************************************************
print_param_value関数内で確保する領域の解放処理

返り値
0:		正常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 param_dev_t型構造体からなるリスト用領域を解放する。

**********************************************************************/
int param_attr_free(
	param_attr_t *head_disk)	/* i : 解放する領域の先頭リスト */
{
	param_attr_t *new_disk;

	while (head_disk != NULL) {
		new_disk = head_disk;
		head_disk = new_disk->next;
		free(new_disk);
	}
	return (0);
}
