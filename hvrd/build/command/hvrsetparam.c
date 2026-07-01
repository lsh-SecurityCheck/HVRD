/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */
/* P1010125 add file */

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
#include <sys/file.h>
#include <sys/ioctl.h>
#include <limits.h>

#include "hvr_macros.h"
#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"
#include "hvr_ioctl.h"
#include "hvrsetparam.h"

#define FILEID	HVR_FILEID_SETPARAM

/* 以下の値はグローバル変数で持たせておく */
	/* カタログのディスクリプタ */
	/* パラメータ定義ファイル中の処理中の行番号 */
nl_catd 		hvr_cmd_hvr_cd;
struct hvr_param_attr 	param_info;

int lineno = 0;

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
void usage(void)
{
	/* パラメータ設定コマンドの使用方法を標準エラー出力
	 * (メッセージカタログ使用)に出力する
	 * KALD2204-I Usage: hvrsetparam [-R -d device-name] [-f]
	 */
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrsetparam [-R -d device-name] [-f]\n"
		);
	return;
}

/*! ホスト手動再接続で提供するhvrcluser -o reconnectでは、
 *  reconnectオペレーションの延長でパラメータの設定を行う。
 *  そのため、パラメータ定義ファイルの解析とパラメータの設定は
 *  共通関数化する。
 */
/*P1021203 delete*/
/*# ********************************************************************
パラメータ定義ファイルを読み込みパラメータを設定するコマンド・メイン関数

返り値
 0:	正常終了
 1:	エラー終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
int main(
	int argc,	/* i :コマンドライン引数の数 */
	char *argv[])	/* i :コマンドライン引数の配列 */
{

	uid_t	uid;		/*! コマンド実行権限のチェック用 */
	int	rc;		/*! 内部関数用リターンコード     */
	int	sv_errno;	/*! errno格納用                  */
	uint	flag;		/*! 指定されたオプションを示すフラグ */
	int err_flag;		/*! 引数解析用 *//*P1020316*/
/*P1021203 delete*/
	int	optchr;		/*! オプション指定の文字         */
/*P1021203 delete*/
	char	devname[HVR_MAX_DEVNAME];
				/*! パラメータ定義文から抽出したデバイス名 */
/*P1021203 delete*/
	char	inputbuf[HVR_SETPARAM_INPUTBUFSZ]; 
				/*! 入力用バッファ */
	int	inputlen;
	int	old_optind;	/*! 元のoptind変数 */
	int	old_opterr;	/*! 元のopterr変数 */
/*P1021203 delete*/
	int	devfd;		/*! /dev/hvrctl用ディスクリプタ */
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字編集バッファ */
/*P1021203 delete*/
	
	
	sv_errno = 0;
	flag = 0;
	err_flag = 0;	/*P1020316*/

	/* (標準エラー出力へ出力する際に使う)メッセージカタログをopenする */
	/*! カタログオープンに失敗した場合は、デフォルトメッセージを使用する */
	/*! 第2引数のゼロは、環境変数LANGを参照することを意味している */
	hvr_cmd_hvr_cd = catopen(HVR_CATALOG, 0);

	/* コマンドラインの出力 */
//	rc = hsd_cmd_put_cmdline(argc, argv, hvr_cmd_hvr_cd);

	/* もしroot権限を持たないユーザが本コマンドを実行した場合は
	 * 以下を実行する
	 */
	uid = getuid();
	if (uid != 0) {
		/* 実行権限エラー */
		fprintf(stderr, 
			"KALVxxxx-E hvrsetparam: Permission denied.\n"
		);
//		rc = hsd_cmd_msg(hvr_cmd_hvr_cd,
//				 HVR_MSGSET_SETPARAM,
//				 HVR_MSGID_SETPARAM_EPERMSION,
//				 HVR_MSGSTR_SETPARAM_EPERMSION,
//				 HVR_CMD_MSG_PUT_STDERR,
//				 HVR_CMD_MSG_SYSLOG_PUT_YES,
//				 HVR_SETPARAM_IDENT,
//				 (LOG_NDELAY | LOG_PID),
//				 LOG_USER,
//				 LOG_ERR,
//				 HVR_CMD_MSG_SYSLOG_RETRY_CNT);

		/* 1を返してコマンド終了する */
		catclose(hvr_cmd_hvr_cd);
		return (1);
	}

	/* 引数解析を行う前に、optind, opterrを退避しておく */
	old_optind = optind;
	old_opterr = opterr;

	/* opterrに0を設定し、getopt()のメッセージを抑止する */
	opterr = 0;

	/* 引数解析を行う */
	while ((optchr = getopt(argc, argv, "Rd:f")) != EOF) {
		switch (optchr) {
		case 'f':
			/* 既に-fオプションが指定されている場合は、
			 * 文法エラーとして扱い、エラーフラグを立てる
			 */
			if ((flag & F_MASK) == F_MASK) {	/*P1020316*/
				err_flag = 1;					/*P1020316*/
			} else {					/*P1010311*/
			/* -fオプションが指定された場合は、指定された
			 * オプションを示すフラグをONに設定する
			 */
				flag |= F_MASK;					/*P1020316*/
			}						/*P1010311*/
			break;
		/* -dの場合 */
		case 'd':
			/* もし引数フラグセット済みならシンタックスエラー */
			if ((flag & D_MASK) == D_MASK) {	/*P1020316*/
				err_flag = 1;					/*P1020316*/
				break;
			} else {
			/* 引数フラグをセット */
				flag |= D_MASK;					/*P1020316*/
			}
			
			inputlen = strlen(optarg);
			
			/* もし入力文字列の長さが、デバイス名の最大長未満なら、
			 * デバイス名をセットする
			 */
			if (inputlen < HVR_MAX_DEVNAME) {
				strncpy(devname, optarg, HVR_MAX_DEVNAME - 1);
				devname[HVR_MAX_DEVNAME - 1] = '\0';
				
			} else {
			/* 入力文字列の長さがデバイス名の最大長以上なら、
			 * '\0'をセットする
			 */
				devname[0] = '\0';
			}
			break;

		/* -Rの場合 */
		case 'R':
			/* もしフラグセット済みならシンタックスエラー */
			if ((flag & LR_MASK) == LR_MASK) {	/*P1020316*/
				err_flag = 1;					/*P1020316*/
				/*P1010311 del*/
			} else {
			/* 引数フラグをセット */
				flag |= LR_MASK;				/*P1020316*/
			}
			break;
		default:
			/* それ以外のオプションが指定された場合は
			 * 文法エラーなのでエラーフラグを立てる
			 */
			err_flag = 1;						/*P1020316*/
			break;								/*P1020316*/
		}
	}

	/* 
	 * -Rオプション指定有り、-dオプション指定無しの場合、
	 * または、-Rオプション指定無し、-dオプション指定有りの場合、
	 * 構文エラーとする。
	 */
/*P1020316 begin*/
	 if ((((flag & LR_MASK) == LR_MASK) &&
	      ((flag & D_MASK) == 0)) ||
	     (((flag & LR_MASK) == 0) && 
	      ((flag & D_MASK) == D_MASK))) {
		
		err_flag = 1;
	}
/*P1020316 end*/

	if (optind != argc) {
		/* フラグ以外の引数が指定されている場合は
		 * 文法エラーとしてエラーフラグを立てる
		 */
		err_flag = 1;	/*P1020316*/
	}

	/* 退避しておいたoptind, opterrを回復する */
	optind = old_optind;
	opterr = old_opterr;

	if (err_flag != 0) {	/*P1020316*/
		/* オプション指定エラーの旨を標準
		 * エラー出力と拡張syslogに出力する
		 */
		fprintf(stderr, 
			"KALVxxxx-E hvrsetparam: Syntax error.\n"
		);
//		rc = hsd_cmd_msg(hvr_cmd_hvr_cd,
//				 HVR_MSGSET_SETPARAM,
//				 HVR_MSGID_SETPARAM_ESYNTAX,
//				 HVR_MSGSTR_SETPARAM_ESYNTAX,
//				 HVR_CMD_MSG_PUT_STDERR,
//				 HVR_CMD_MSG_SYSLOG_PUT_YES,
//				 HVR_SETPARAM_IDENT,
//				 (LOG_NDELAY | LOG_PID),
//				 LOG_USER,
//				 LOG_ERR,
//				 HVR_CMD_MSG_SYSLOG_RETRY_CNT);
		
		/* usageを表示(usage()関数呼び出し) */
		usage();
		/* カタログファイルをクローズする */
		catclose(hvr_cmd_hvr_cd);
		/* 1を返してコマンド終了する */
		return (1);
	}

	/* -fオプションが指定されていない場合、実行可否をユーザに入力させる */
	if ((flag & F_MASK) == 0) {		/*P1020316*/
		/* プロンプトの文字列をカタログから取得 */
		fprintf(stdout, 
		"KALVxxxx-Q hvrsetparam: Set parameters?[y/n] ");

//		rc = hsd_cmd_msg(hvr_cmd_hvr_cd,
//				 HVR_MSGSET_SETPARAM,
//				 HVR_MSGID_SETPARAM_QCONTINUE,
//				 HVR_MSGSTR_SETPARAM_QCONTINUE,
//				 HVR_CMD_MSG_PUT_STDOUT,
//				 HVR_CMD_MSG_SYSLOG_PUT_NO,
//				 HVR_SETPARAM_IDENT,
//				 (LOG_NDELAY | LOG_PID),
//				 LOG_USER,
//				 LOG_INFO,
//				 HVR_CMD_MSG_SYSLOG_RETRY_CNT);

		/* プロンプトに対する入力を取得 */
		fflush(stdout);
		fgets(inputbuf, HVR_SETPARAM_INPUTBUFSZ, stdin);
		inputlen = strlen(inputbuf);
		/* y以外が投入された場合や、複数文字が投入された場合、
		 * 実行せずと判断し、終了する
		 */
		if ((inputlen != 2) || (inputbuf[0] != 'y')) {
			/* 標準エラー出力と拡張syslogに、パラメータ設定処理を
			 * 実行しない旨を出力する
			 */
			fprintf(stderr, 
				"KALVxxxx-I hvrsetparam: Parameter setting was not done.\n"
			);
//			rc = hsd_cmd_msg(hvr_cmd_hvr_cd,
//				 HVR_MSGSET_SETPARAM,
//				 HVR_MSGID_SETPARAM_QUIT,
//				 HVR_MSGSTR_SETPARAM_QUIT,
//				 HVR_CMD_MSG_PUT_STDERR,
//				 HVR_CMD_MSG_SYSLOG_PUT_YES,
//				 HVR_SETPARAM_IDENT,
//				 (LOG_NDELAY | LOG_PID),
//				 LOG_USER,
//				 LOG_INFO,
//				 HVR_CMD_MSG_SYSLOG_RETRY_CNT);

			/* カタログファイルをクローズする */
			catclose(hvr_cmd_hvr_cd);
			/* 0を返してコマンド終了する */
			return (0);
		}
	}
	
	/* /dev/hvrctlをオープンする */
	devfd = open(HVR_DRVCTL_IFDEV_PATH, O_RDONLY);
	/* オープンに失敗した場合は、エラーメッセージを出力し、
	 * 返り値-１で本関数を終了する。
	 */
	if (devfd == -1) {
		sv_errno = errno;
		switch (sv_errno) {
		case ENOMEM:
			/*! メモリ不足 */
			fprintf(stderr, 
				"KALVxxxx-E hvrsetparam: Cannot allocate memory. errcode=%d,%d,%d\n",
				sv_errno, 0, (FILEID + __LINE__));
			break;
/*P1021358 begin*/
		case ENOENT:
			/*! /dev/hvrctlが存在しない */
			fprintf(stderr, 
				"KALVxxxx-E hvrsetparam: Hitachi Volume Replication Driver was not loaded.\n");
			break;
/*P1021358 end*/
		default:
			/*! その他のエラー */
			snprintf(err_string, sizeof(err_string),
				"%d,%d,%d",
				sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrsetparam: Error occurred. errcode=%s\n",
				err_string);
			break;
		}
		catclose(hvr_cmd_hvr_cd);
		return (1);
	}

	/* 制限解除ファイルの有無を確認する */
//	rc = hsd_cmd_unlimitfile_check();

//	if (rc == 0) {
//		/* /etc/.hvr_param_unlimit が存在する場合
//		 * パラメータ設定可能範囲制限解除フラグ(グローバル変数)を
//		 * オンにする(デフォルトはオフ)
//		 */
//		param_unlimit = HVR_PARAM_UNLIMITED;
//	}
//
//	memset(&drv_cfg, 0, sizeof(drv_cfg));
//
//	/* メモリ(hsdldd)上のdrv_cfgを取得する */
//	rc = hsd_cfgdb_drv_cfg_get(HVR_CFGDB_ACCESS_CURRENT,
//				NULL,
//				HVR_CFGDB_KEY_NONE,
//				&drv_cfg);
//
//	srclineno   = __LINE__;
//	sv_errno  = rc;
//	
//	/* 取得に失敗した場合、エラーメッセージを出力する */
//	if (rc != 0) {
//		switch (rc) {
//		case -ENOMEM:
//		/* -ENOMEMの場合、メモリ不足 */
//			rc = setparam_enomem_error(sv_errno, srclineno, 0);
//			break;
//		case -ESRCH:
//		/* ドライバ全体のレコード取得で-ESRCHはその時点で内部矛盾 */
//		case -EINVAL:
//		/* 引数不正の場合 */
//		case -ENOENT:
//		/* パラメタ定義モジュールがない場合 */
//			rc = setparam_internal_error(sv_errno, srclineno);
//			break;
//		case -EIO:
//		default:
//		/* その他のエラー */
//			sv_errno	  = rc;
//			rc = setparam_etc_error(sv_errno, srclineno);
//			break;
//		}
//		/* カタログファイルをクローズする */
//		catclose(hvr_cmd_hvr_cd);
//
//		/* 1を返してコマンドを終了する */
//		return(1);
//	}
//
//	driver_flag = drv_cfg.driver_flag;
//
//	/* LUのCURRENTのレコードのキャッシュを取得する。 */
//	rc = hsd_cache_lu_cfg_set(HVR_CFGDB_ACCESS_CURRENT,
//		&hsdrvl_cache_current_lu_cfg);
//	if (rc != 0) {
//		catclose(hvr_cmd_hvr_cd);
//		return (1);
//	}
//
//	/* 更新前のCURRENTのレコードを保持しておく。 */
//	memcpy(hsdrvl_lu_cfg_org, hsdrvl_cache_current_lu_cfg.list,
//		sizeof(hsdrvl_lu_cfg_org));
//
//	/* LUのCFGDBのレコードのキャッシュを取得する。 */
//	rc = hsd_cache_lu_cfg_set(HVR_CFGDB_ACCESS_CFGDB,
//		&hsdrvl_cache_cfgdb_lu_cfg);
//	if (rc != 0) {
//		catclose(hvr_cmd_hvr_cd);
//		return (1);
//	}
//
//	/* レプリのCURRENTのレコードのキャッシュを取得する。 */
//	rc = hsd_cache_mirror_cfg_set(HVR_CFGDB_ACCESS_CURRENT,
//		&hsdrvl_cache_current_mirror_cfg);
//	if (rc != 0) {
//		catclose(hvr_cmd_hvr_cd);
//		return (1);
//	}
//
//	/* 更新前のCURRENTのレコードを保持しておく。 */
//	memcpy(hsdrvl_mirror_cfg_org, hsdrvl_cache_current_mirror_cfg.list,
//		sizeof(hsdrvl_mirror_cfg_org));
//
//	/* ミラーのCFGDBのレコードのキャッシュを取得する。 */
//	rc = hsd_cache_mirror_cfg_set(HVR_CFGDB_ACCESS_CFGDB,
//		&hsdrvl_cache_cfgdb_mirror_cfg);
//	if (rc != 0) {
//		catclose(hvr_cmd_hvr_cd);
//		return (1);
//	}

	/* デバイスの定義情報が初回は必ず読み込まれるように初期化する。 */
//	device_info.disk_type = 0;
//	device_info.detail_disk_type = 0;

	/* -Rオプション確認の指定有無を確認する */
	if ((flag & LR_MASK) == LR_MASK) {		/*P1020316*/
		/*!******************************************************/
		/* -Rオプション指定有りの場合、-Rオプションメイン処理へ */
		/*!******************************************************/
		rc = setparam_reset_main(devname, devfd);
		
		/* -Rオプション指定時の処理のリターンコードを確認する */
		if (rc != 0) {
			rc = 1;
		} else {
			rc = 0;
			fprintf(stderr,
				"KALVxxxx-I hvrsetparam: Parameters have been set.\n"
				);
		}
		close(devfd);
		catclose(hvr_cmd_hvr_cd);
		return (rc);
	}

	/* パラメータ定義ファイル(/etc/hvrparam.conf)を解析し
	 * 解析結果をhvrdカーネルに反映する
	 */						/*P1021203*/
	rc = hvr_cmd_purse_hvrparam_and_set_param(	/*P1021203*/
		devfd, CMD_NAME_HVRSETPARAM);		/*P1021203*/
/*P1021203 delete*/
	/* /dev/hvrctlをcloseする */
	close(devfd);
	/* カタログファイルをクローズする */
	catclose(hvr_cmd_hvr_cd);

	/* コマンドを終了する */			/*P1021203*/
	return (rc);					/*P1021203*/
}
/*# ********************************************************************
-Rオプション指定時の主要処理を行う

返り値
 0:		成功
 非0:		失敗
 
ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし。

***********************************************************************/
int setparam_reset_main(
	char	*devname,	/* i  : パラメータ値をリセットするデバイス名 */
	int	devfd)		/* i  : fd */

{
	int	rc;		/*! リターンコード */
	int	sv_errno;	/*! errno格納用    */
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字編集バッファ */
	struct hvr_param_setparam_arg setparam_arg;

	/* 内部変数の初期化 */
	rc = 0;
	sv_errno = 0;
	
	/* 引数device-nameに指定された文字列を確認
	 * devname[0]が'\0'の場合、エラー終了する。
	 */
	if (devname[0] == '\0') {
		fprintf(stderr,
			"KALVxxxx-E hvrsetparam: Specified device does not exist.\n");
		return (1);
	}
	
	/* device-nameに指定された内容が擬似デバイスの
	 * 命名規則に則しているか確認する
	 */
	rc = hvr_check_repli_name(devname);
	
	if (rc != 0) {
		/* 命名規則に反しているか場合、
		 * デバイス名不正エラーで終了する
		 */
		fprintf(stderr,
			"KALVxxxx-E hvrsetparam: Specified device does not exist.\n");
		return (1);
	}
	
	/* ioctlへの引数指定 */
	/* パラメータをデフォルト値でリセットするため、
	 * デバイス名だけを指定する
	 */
	memset(&setparam_arg, 0,
		sizeof(struct hvr_param_setparam_arg));
	
	setparam_arg.type = TYPE_SETPARAM_RPL_RESET;
	strncpy(setparam_arg.devname, devname, 
		HVR_MAX_DEVNAME);
/*P1020951 begin*/
	/* 各パラメータにデフォルト値を設定する */
	/* -R指定のため、行番号は0を格納している */
	setparam_arg.rpl_timeout.value = HVR_PARAM_DEF_RPL_TIMEOUT;
	setparam_arg.rpl_timeout.set = HVR_SETPARAM_UPDATE_ON;
	setparam_arg.rpl_timeout.lineno = 0;
	
	setparam_arg.vol_rd_rcount.value = HVR_PARAM_DEF_VOL_RD_RCOUNT;
	setparam_arg.vol_rd_rcount.set = HVR_SETPARAM_UPDATE_ON;
	setparam_arg.vol_rd_rcount.lineno = 0;
	
	setparam_arg.vol_rd_timeout.value = HVR_PARAM_DEF_VOL_RD_TIMEOUT;
	setparam_arg.vol_rd_timeout.set = HVR_SETPARAM_UPDATE_ON;
	setparam_arg.vol_rd_timeout.lineno = 0;
	
	setparam_arg.vol_wr_rcount.value = HVR_PARAM_DEF_VOL_WR_RCOUNT;
	setparam_arg.vol_wr_rcount.set = HVR_SETPARAM_UPDATE_ON;
	setparam_arg.vol_wr_rcount.lineno = 0;
	
	setparam_arg.vol_wr_timeout.value = HVR_PARAM_DEF_VOL_WR_TIMEOUT;
	setparam_arg.vol_wr_timeout.set = HVR_SETPARAM_UPDATE_ON;
	setparam_arg.vol_wr_timeout.lineno = 0;
/*P1020951 end*/
	
	rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_SETPARAM,
		   &setparam_arg);
	
	if (rc != 0) {
		sv_errno = errno;
		/* ioctl失敗で終了 */
		switch (sv_errno) {
		case EINVAL:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d",
				  sv_errno, (FILEID + __LINE__));
			fprintf(stderr, 
				"KALVxxxx-E hvrsetparam: Internal error occurred. errcode=%s\n",
				err_string);
			break;
		default:
			/*! その他エラー */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrsetparam: Error occurred. errcode=%s\n",
				err_string);
			break;
		}
		return (1);
	}
	if (setparam_arg.rc != RC_SUCCESS) {
		/* ioctl失敗で終了 */
		switch (setparam_arg.rc) {
		case RC_ENOENT_RPL:
			/*@ 存在しないデバイス名が指定された */
			fprintf(stderr,
				"KALVxxxx-E hvrsetparam: Specified device does not exist.\n");
			break;
		default:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  setparam_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrsetparam: Error occurred. errcode=%s\n" ,
				err_string);
			break;
		}
		return (1);
	}
	/*! 終了 */
	return (rc);
}
