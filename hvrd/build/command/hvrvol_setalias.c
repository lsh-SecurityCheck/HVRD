/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1010119 rename file */

#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdint.h>
#include <dirent.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <errno.h>
#include <ctype.h>
#include <nl_types.h>		/*P1010118*/
#include <syslog.h>		/*P1010118*/

#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"	/*P1010118*/
#include "hvr_ioctl.h"
#include "hvr_nvme.h"
#include "hvr_macros.h"		/*P1010506*/
#include "hvr_common_subr.h"	/*P1010350*/

#define FILEID	HVR_FILEID_VOL_SETALIAS
char *setalias_cmdname;		/*P1021203*/

void usage_setalias(void);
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
void usage_setalias(void)
{
	/* hvrvolコマンドsetaliasオペレーションの使用方法を
	 * (メッセージカタログ使用)に出力する
	 * KALVxxxx-I Usage: hvrvol -o setalias
	 */
	fprintf(stderr, "KALVxxxx-I Usage: hvrvol -o [setalias | set]\n");
	return;
}


/*# ********************************************************************
ホストにアタッチされているNVMeボリュームの情報を全て取得する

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
int hvr_get_all_volumes(
	struct hvr_identify_volinfo identify_vols[], 
	int max_count)
{
	int		rc;		/* 本関数の戻り値 */
	int		sv_errno;	/* コマンドエラー原因 */
	DIR		*dir;		/* デバイスファイルがあるディレクトリ */
	struct dirent	*dent;		/* ディレクトリエントリ */
	int		identify_count;	/* カウンタ */
	int		ret;		/* 呼び出し関数の戻り値 */
	char		*search_p;	/* NVMeのブロックデバイスファイルが
					 * パーティションを指すか否かの判定に使用する変数
					 */
	int		fname_len;	/* ファイル名の文字長 */
	char		err_string[HVR_CMD_ERRSTRBUFSZ];


	rc = 0;
	ret = 0;
	fname_len = 0;
	search_p = NULL;
	dir = NULL;
	dent = NULL;


	/* /dev/をオープン */
	dir = opendir(HVR_VOLUME_PARENT_DIR);
	if (dir == NULL) {
		sv_errno = errno;
		switch (sv_errno) {
		case ENOMEM:
			/* メモリ不足 */
			fprintf(stderr, 
				"KALVxxxx-E %s: Cannot allocate memory. errcode=%d,%d,%d\n",	/*P1021203*/
				setalias_cmdname, 		/*P1021203*/
				sv_errno, 0, (FILEID + __LINE__));
			break;
		default:
			/*! オープンできない(IOエラー） */
			fprintf(stderr, "KALVxxxx-E %s: I/O error occurred.\n",	/*P1021203*/
				setalias_cmdname);				/*P1021203*/
			break;
		}
		rc = 1;
		return (rc);
	}
	
	errno = 0;						/*P1021203*/
	identify_count = 0;
	/* /dev/以下からNVMeデバイスファイル(/dev/nvmeXnY)を探し、Identifyを発行する */
	while ((dent = readdir(dir)) != NULL) {
		/* 名前の先頭4文字が"nvme"であるディスク全体を指す
		 * ブロックデバイス以外を無視する
		 */
		if (dent->d_type != DT_BLK) {
			continue;
		}
		rc = strncmp(dent->d_name, "nvme", 4);
		if (rc != 0) {
			continue;
		}
		/* NVMeボリュームのパーティションを指すデバイスファイルの、
		 * ファイル名はnvmeXnYpZである。ファイル名に'p'が含まれるか否かで
		 * パーティションであるかディスク全体であるかを判定している。
		 */
		search_p = strchr(dent->d_name, 'p');
		if (search_p != NULL) {
			continue;
		}
		/* 取得したデバイスファイル名が不当に長い場合はエラーにする */
		fname_len = strlen(dent->d_name);
		if (fname_len > HVR_MAX_VOLUME_DEVICENAME) {
			sv_errno = 0;
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E %s: Error occurred. errcode=%s\n",	/*P1021203*/
				setalias_cmdname, err_string);			/*P1021203*/
			rc = 1;
			closedir(dir);
			return (rc);
		}

		if (identify_count > max_count ) {
			/* 認識したNVMeデバイス数が上限を超えている場合はエラー */
			closedir(dir);
			return (EINVAL);
		}

		ret = hvr_indetify_volinfo(dent->d_name, 	/*P1010119*/
			&identify_vols[identify_count],		/*P1010119*/
			CMD_NAME_HVRVOL);			/*P1010119*/
		
		if (ret != 0) {
			closedir(dir);
			return (EINVAL);
		}
		identify_count++;
	}
	/* readdir()は次のディレクトリエントリが無いときとエラー発生時にNULLを返す。
	 * このため、ここでreaddir()が成功したか否かを判定している。
	 */
	sv_errno = errno;
	if (sv_errno != 0) {
		fprintf(stderr, 
			"KALVxxxx-E %s: An error occurred while accessing %s. errcode=%d,%d\n",	/*P1021203*/
			setalias_cmdname, 			/*P1021203*/
			HVR_VOLUME_PARENT_DIR,
			sv_errno, (FILEID + __LINE__));
		rc = 1;
		closedir(dir);
		return (rc);
	}
	return 0;
}

/*# ********************************************************************
取得したボリューム情報から引数mn(モデル番号)、sn(シリアル番号)と
一致する情報が存在するか検索する

返り値
 非NULL：モデル番号、シリアル番号と一致する情報が見つかった
 NULL  ：モデル番号、シリアル番号と一致する情報が見つからなかった

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
struct hvr_identify_volinfo *hvr_search_volinfo_from_model_and_serial(
	struct hvr_identify_volinfo identify_vols[], 
	int max_count, 
	char *mn, 
	char *sn)
{
	int rc;
	int i;
	struct hvr_identify_volinfo *volinfo;
	
	for (i = 0; i < max_count; i++) {
		volinfo = &identify_vols[i];
		rc = strncmp(volinfo->model_number,
			     mn, HVR_NVME_MN_LEN);
		if (rc != 0) {
			continue;
		}
		rc = strncmp(volinfo->serial_number, 
			     sn, HVR_NVME_SN_LEN);
		if (rc != 0) {
			continue;
		}
		return volinfo;
	}
	return NULL;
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
int vol_setalias(
	int argc,		/* i  : 引数の個数 */
	char *argv[],		/* i  : 引数の配列 */			/*P1021203*/
	char *call_cmdname)	/* i  : コール元コマンド名 */		/*P1021203*/
{
	extern int optind; 	/*! getopt用                                 */
	extern int opterr; 	/*! getopt用                                 */
	extern char *optarg;	/*! getopt用                                 */
	int old_opterr;		/*! getopt用                                 */
	int c;			/*! 引数解析用                               */
	int i;			/*! 引数解析用                               */
	int err_flag;		/*! 引数解析用                               */
	int rc;			/*! 返り値                                   */
	int uid;		/*! 実行権限確認用                           */
	int lineno;		/*! ボリュームエイリアス定義ファイルの行番号 */
	int itemlen;		/*! ボリュームエイリアス定義ファイルの項目長 */
	int define_flag;	/*! 入力行の定義有無の判定                   */
	int devfd;		/*! FileDescripter                           */
	int aliasfd;		/*! ボリュームエイリアス定義ファイル fd      */
	int sv_errno;		/*! errno退避用                              */
	int partno;		/*! 数値変換後のパーティション番号   P1010119*/
	int len;		/*! 文字列長                         P1010119*/
	char *endptr;		/*! strtol関数用                     P1010119*/
	FILE *conffd;		/*! ボリュームエイリアス定義ファイルアクセス */
	char aliasdef[HVR_CMD_BUL_LEN + 1];
				/*! ボリュームエイリアス定義ファイルから
				 *  一行読み込む際のバッファ
				 */
	int reg_vols;		/* 本setaliasオペレーションで登録したボリューム数 P1010506*/
	char model[HVR_CMD_BUL_LEN + 1];
	char volume_id[HVR_CMD_BUL_LEN + 1];
	char partition[HVR_CMD_BUL_LEN + 1];			/*P1010119*/
	char alias[HVR_CMD_BUL_LEN + 1];
	char wkbuf[HVR_CMD_BUL_LEN + 1];
	struct hvr_vol_setalias_arg set_alias_arg;
	struct hvr_vol_setalias_arg set_alias_results[HVR_MAX_VOL_DEV];	/*P1010506*//*P1010543*/
	struct hvr_identify_volinfo *volinfo;
	struct hvr_identify_volinfo identify_vols[HVR_MAX_DEVICE_PER_HOST];	/*P1021345*/
				/* ホストが認識している全NVMeブロックデバイスの
				 * Model NumberとSerial Numberを一時的に
				 * 格納する構造体の配列
				 */
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
				/* エラーメッセージ可変文字編集バッファ */
	
	
	setalias_cmdname = call_cmdname;			/*P1021203*/
	err_flag = 0;
	rc  = 0;
	uid = 0;
	itemlen = 0;
	reg_vols = 0;					/*P1010506*/
	
	memset(identify_vols, 0, sizeof(identify_vols));
/*P1010119 delete*/
	old_opterr = opterr;

	/* opterrに0を設定し、getopt()のメッセージを抑止する */
	opterr = 0;

	/* コマンドの引数解析 */
/*P1010119 begin*/
	while ((c = getopt(argc, argv, "o:")) != -1) {
		switch (c) {
		/* -oは、上位のmain関数の延長でチェックしているため
		 * ここでは何もしない
		 */
		case 'o':
			break;
			
		default:
			err_flag = 1;
			break;
		}
/*P1010119 end*/
	}
	
	opterr = old_opterr;
	
	/* シンタックスエラーなら終了 */
	if (err_flag != 0 || optind < argc) {
		hvr_cmd_emsg(CMD_NAME_HVRVOL,		/*P1010118*/
			HVR_MSGID_VOL_ESYNTAX,		/*P1010118*/
			HVR_MSGSTR_VOL_ESYNTAX,		/*P1010118*/
			HVR_CMD_MSG_PUT_STDERR,		/*P1010118*/
			HVR_CMD_MSG_SYSLOG_PUT_YES,	/*P1010118*/
			LOG_ERR);			/*P1010118*/
		usage_setalias();
/*P1010119 delete*/
		return (-1);				/*P1010119*/
	}

	/* 実行権限のチェック */
	uid = getuid();
	if (uid != 0) {
		/* root以外で実行している場合は、実行権限無しの
		 * エラーメッセージを出力し、
		 * 返り値1でコマンドを終了する。
		 */
		fprintf(stderr, 
			"KALVxxxx-E %s: Permission denied.\n", 	/*P1021203*/
			setalias_cmdname);			/*P1021203*/
/*P1010119 delete*/
		return (-1);				/*P1010119*/
	}

	/* ホストにアタッチされているNVMeボリュームの情報を全て取得する */
	rc = hvr_get_all_volumes(identify_vols, HVR_MAX_DEVICE_PER_HOST);	/*P1021345*/
	if (rc != 0) {
		/* ホストにアタッチされているボリュームの情報が 
		 * 取得できなかった場合はエラーで終了する。
		 */
		fprintf(stderr, 
			"KALVxxxx-E %s: NVMe volume information could not be obtained.\n",	/*P1021203*/
			setalias_cmdname);		/*P1021203*/
		return (-1);				/*P1010119*/
	}

	/* ボリュームエイリアス定義ファイル(/etc/hvrvol.conf)をオープンする */
	conffd = fopen(HVR_VOLCONFFILE, "r");

	/* もし、ボリュームエイリアス定義ファイルのオープンに失敗した場合、
	 * 以下の処理を実行する
	 */
	if (conffd == NULL) {
		sv_errno = errno;
		switch (sv_errno) {
		case ENOENT:
		/* ボリュームエイリアス定義ファイルが存在しない
		 * KALVxxxx-Iメッセージを出力して終了する 
		 */
			fprintf(stderr,
				"KALVxxxx-I %s: Volume alias definition file does not exist.\n", /*P1021203*/
				setalias_cmdname);	/*P1021203*/
			break;
		case EACCES:
		/* ボリュームエイリアス定義ファイルへのアクセス権が無い
		 * KALVxxxx-Eメッセージを出力して終了する 
		 */
			fprintf(stderr,
				"KALVxxxx-E %s: No permission to read volume alias definition file.\n", /*P1021203*/
				setalias_cmdname);			/*P1021203*/
			break;
		/* その他の場合 */
		default:
		/* 不明なエラーが発生した
		 * KALVxxxx-Eメッセージを出力して終了する 
		 */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d",
				  sv_errno, (FILEID + __LINE__));
			
			fprintf(stderr,
				"KALVxxxx-E %s: An error occurred while accessing %s. errcode=%s\n",	/*P1021203*/
				setalias_cmdname, 			/*P1021203*/
				HVR_VOLCONFFILE, err_string);
			break;
		}
		return (-1);				/*P1010119*/
	}

	/*! ****************************************************/
	/* コマンドの同時実行抑止                              */
	/*! ****************************************************/
	/* コマンドのロックを確保する     */
	/* hvrvol -o setaliasはクラスター構成前に実行するため、
	 * 同時実行を抑止する
	 */
	aliasfd = open(HVR_VOLFILE, O_RDONLY);
	if (aliasfd == -1) {
		sv_errno = errno;
		switch (sv_errno) {
		case ENOMEM:
			/* メモリ不足 */
			fprintf(stderr,
				"KALVxxxx-E %s: Cannot allocate memory. errcode=%d,%d,%d\n",	/*P1021203*/
				setalias_cmdname, 			/*P1021203*/
				sv_errno, 0, (FILEID + __LINE__));
			break;
		default:
			/*! オープンできない(IOエラー） */
			fprintf(stderr,
				"KALVxxxx-E %s: I/O error occurred.\n",	/*P1021203*/
				setalias_cmdname);			/*P1021203*/
			break;
		}
		fclose(conffd);
		return (-1);				/*P1010119*/
	}
	/* コマンドのロックができるまで待つ */
	rc = flock(aliasfd, LOCK_EX);
	if (rc == -1) {
		/*! ロック確保できなかった */
		sv_errno = errno;
		switch (sv_errno) {
		case EINTR:
			/* 割り込みで中断 */
			break;
		case ENOLCK:
			/* メモリ不足 */
			fprintf(stderr,
				"KALVxxxx-E %s: Cannot allocate memory. errcode=%d,%d,%d\n",	/*P1021203*/
				setalias_cmdname, 				/*P1021203*/
				sv_errno, 0, (FILEID + __LINE__));
			break;
		case EINVAL:
			/* 引数不正 */
			/*! 内部エラー */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d",
				  sv_errno, (FILEID + __LINE__));
			
			fprintf(stderr,
				"KALVxxxx-E %s: Internal error occurred. errcode=%s\n" ,	/*P1021203*/
				setalias_cmdname, err_string);			/*P1021203*/
			break;
		default:
			/* その他エラー */
			snprintf(err_string, sizeof(err_string),
				"%d,%d,%d",
				sv_errno, __LINE__, FILEID);

			fprintf(stderr,
				"KALVxxxx-E %s: Error occurred. errcode=%s\n",	/*P1021203*/
				setalias_cmdname, err_string);			/*P1021203*/
			break;
		}
		close(aliasfd);
		fclose(conffd);
		return (-1);				/*P1010119*/
	}

	/* シグナルをハンドル */
//	hvr_cmd_set_user_signal_to_ignore();

	/*! ******************************************************/
	/* ioctlコマンド発行準備                                 */
	/*! ******************************************************/
	/* ioctlでボリュームのエイリアス定義をドライバに反映する */
	devfd = open(HVR_DRVCTL_IFDEV_PATH, O_RDONLY);

	if (devfd == -1) {
		sv_errno = errno;
		switch (sv_errno) {
		case ENOMEM:
			/* メモリ不足 */
			fprintf(stderr,
				"KALVxxxx-E %s: Cannot allocate memory. errcode=%d,%d,%d\n",	/*P1021203*/
				setalias_cmdname, 	/*P1021203*/
				sv_errno, 0, (FILEID + __LINE__));
			break;
/*P1021358 begin*/
		case ENOENT:
			/*! /dev/hvrctlが存在しない */
			fprintf(stderr, 
				"KALVxxxx-E %s: Hitachi Volume Replication Driver was not loaded.\n",
				setalias_cmdname);
			break;
/*P1021358 end*/
		default:
			/*! その他のエラー */
			snprintf(err_string, sizeof(err_string),
				"%d,%d,%d",
				sv_errno, __LINE__, FILEID);
			
			fprintf(stderr, 
				"KALVxxxx-E %s: Error occurred. errcode=%s\n",	/*P1021203*/
				setalias_cmdname, err_string);			/*P1021203*/
			break;
		}
		close(aliasfd);
		fclose(conffd);
		return (-1);				/*P1010119*/
	}

	/* ボリュームエイリアス定義ファイルを解析する */
	lineno = 0;
	while (fgets(aliasdef, HVR_CMD_BUL_LEN + 1, conffd) != NULL) {
		lineno++;
		/* コメント行の場合、次の行を処理する */
		if (aliasdef[0] == '#') {
			continue;
		}
		/* 先頭が改行文字の場合、次の行を処理する */
		if (aliasdef[0] == '\n') {
			continue;
		}

/*P1010119 begin*/
		/* 先頭が改行文字(CR+LF)の場合、次の行を処理する */
		if ((aliasdef[0] == '\r') && (aliasdef[1] == '\n')) {
			continue;
		}
		/* 行の途中に「#」が存在する場合、「#」以降はコメントとして扱う */
		/*! コメントとして扱うため、\0に置き換える */
		itemlen = strlen(aliasdef);
		for (i = 0; i < itemlen; i++) {
			if (aliasdef[i] == '#') {
				aliasdef[i] = '\0';
			}
		}
		/* タブ文字は読み飛ばすため、半角スペースに置き換える */
		itemlen = strlen(aliasdef);
		for (i = 0; i < itemlen; i++) {
			if (aliasdef[i] == '\t') {
				aliasdef[i] = ' ';
			}
		}
/*P1010119 end*/
		/* 空白のみの行の場合、次の行を処理する */
		itemlen = strlen(aliasdef);
		define_flag = 0;
		for (i = 0; i < itemlen; i++) {
			rc = isspace(aliasdef[i]);
			if (rc == 0) {
				define_flag = 1;
				break;
			}
		}
		if (define_flag == 0) {
			continue;
		}
		/* 項目を読み込む前に格納する領域を初期化する */
		memset(&model, 0, sizeof(model));
		memset(&volume_id, 0, sizeof(volume_id));
		memset(&partition, 0, sizeof(partition));	/*P1010119*/
		memset(&alias, 0, sizeof(alias));
		memset(&wkbuf, 0, sizeof(wkbuf));
		
		sscanf(aliasdef, "%s %s %s %s %s",		/*P1010119*/
			model, volume_id, partition,		/*P1010119*/
			alias, wkbuf);				/*P1010119*/
		
		/* 空行は読み飛ばす */
		if (model[0] == '\0') {
			continue;
		}
		/* volume_idが未設定の場合、形式不正と判断し、メッセージを出力する */
		if (volume_id[0] == '\0') {
			fprintf(stderr,
				"KALVxxxx-E %s: Invalid volume alias definition statement. lineno=%d\n",	/*P1021203*/
				setalias_cmdname, lineno);	/*P1021203*/
			goto err;			/*P1020883*/
		}
/*P1010119 begin*/
		/* partitionが未設定の場合、形式不正と判断し、メッセージを出力する */
		if (partition[0] == '\0') {
			fprintf(stderr,
				"KALVxxxx-E %s: Invalid volume alias definition statement. lineno=%d\n",	/*P1021203*/
				setalias_cmdname, lineno);	/*P1021203*/
			goto err;			/*P1020883*/
		}
		/* partitionの値が「-」であれば、EBS全体のエイリアス
		 * 数値であれば、パーティション単位のエイリアスとして
		 * 登録する
		 */
		rc = strncmp(partition, H_STR_HYPHEN, 4);
		if (rc == 0) {
			/* EBS全体のエイリアスの時は誤参照防止のため、
			 * パーティション番号に-1を登録する
			 */
			partno = -1;
		} else {
			err_flag = 0;
			len = strlen(partition);
			if (len > HVR_MAX_PARTITION_LEN) {
				fprintf(stderr,
					"KALVxxxx-E %s: Partition is invalid. lineno=%d\n",	/*P1021203*/
					setalias_cmdname,	/*P1021203*/
					lineno);
				goto err;		/*P1020883*/
			}
			for (i = 0 ; i < len ; i++) {
				rc = isdigit(partition[i]);
				if (rc == 0) {
					fprintf(stderr,
						"KALVxxxx-E %s: Partition is invalid. lineno=%d\n",	/*P1021203*/
						setalias_cmdname, 	/*P1021203*/
						lineno);
					err_flag = 1;
					break;
				}
			}
			if (err_flag == 1) {
				goto err;		/*P1020883*/
			}
			/* 数値変換しパーティション番号を登録する */
			partno = (int)strtol(partition, &endptr, 10);
			if ((partno < HVR_MIN_PARTITION) ||
			    (partno > HVR_MAX_PARTITION)) {
				fprintf(stderr,
					"KALVxxxx-E %s: Partition is invalid. lineno=%d\n",	/*P1021203*/
					setalias_cmdname, 	/*P1021203*/
					lineno);
				goto err;		/*P1020883*/
			}
		}
/*P1010119 end*/
		/* モデルの長さが上限を超えている場合、
		 * 形式不正と判断し、メッセージを出力する
		 */
		itemlen = strlen(model);
		if (itemlen >  HVR_MAX_MODELNANE) {
			fprintf(stderr,
				"KALVxxxx-E %s: Invalid model '%s' was specified. lineno=%d\n",	/*P1021203*/
				setalias_cmdname, 	/*P1021203*/
				model, lineno);
			goto err;			/*P1020883*/
		}

/*P1010350 begin*/
		/* モデルがHVRDでサポートしていない文字列である場合、
		 * 形式不正と判断し、メッセージを出力する
		 */
		rc = hvr_cmn_check_support_model(model, itemlen);
		if (rc != 1) {
			fprintf(stderr,
				"KALVxxxx-E %s: Specified model '%s' is not supported. lineno=%d\n",	/*P1021203*/
				setalias_cmdname, 	/*P1021203*/
				model, lineno);
			goto err;			/*P1020883*/
		}
/*P1010350 end*/
		/* ボリュームIDが上限を超えている場合、
		 * 形式不正と判断し、メッセージを出力する
		 */
		itemlen = strlen(volume_id);
		if (itemlen >  HVR_MAX_VOLUME_ID) {
			fprintf(stderr,
				"KALVxxxx-E %s: Invalid volume id '%s' was specified. lineno=%d\n",	/*P1021203*/
				setalias_cmdname, 	/*P1021203*/
				volume_id, lineno);
			goto err;			/*P1020883*/
		}

		/* エイリアスの形式が誤っている場合、メッセージを出力する */
		rc = hvr_check_alias_format(alias);
		if (rc != 0) {
			fprintf(stderr,
				"KALVxxxx-E %s: Invalid alias '%s' was specified. lineno=%d\n",		/*P1021203*/
				setalias_cmdname, 	/*P1021203*/
				alias, lineno);
			goto err;			/*P1020883*/
		}
		/* aliasの後続にも文字列が存在する場合、
		 * 形式不正と判断し、メッセージを出力する
		 */
		if (wkbuf[0] != '\0') {
			fprintf(stderr,
				"KALVxxxx-E %s: Invalid volume alias definition statement. lineno=%d\n",/*P1021203*/
				setalias_cmdname, 	/*P1021203*/
				lineno);
			goto err;			/*P1020883*/
		}

		/* ioctl用の構造体をゼロクリアする */
		memset(&set_alias_arg, 0, sizeof(set_alias_arg));

		/* ioctl用の構造体に定義内容を格納する */
		set_alias_arg.type = TYPE_SET;
		volinfo = hvr_search_volinfo_from_model_and_serial(
				identify_vols,
				HVR_MAX_DEVICE_PER_HOST,	/*P1021345*/
				model, volume_id);
		if (volinfo == NULL) {
			set_alias_arg.device_type = TYPE_VOL_REMOTE;
		} else {
			set_alias_arg.device_type = TYPE_VOL_LOCAL;
			strncpy(set_alias_arg.devicename,
				volinfo->devicename,
				HVR_MAX_VOLUME_DEVICENAME);
		}
		strncpy(set_alias_arg.model, model, HVR_MAX_MODELNANE);
		strncpy(set_alias_arg.volume_id, volume_id, HVR_MAX_VOLUME_ID + 1); /*P1010522*/
		strncpy(set_alias_arg.alias, alias, HVR_MAX_ALIASNAME);
		set_alias_arg.partition = partno;	/*P1010119*/
		set_alias_arg.lineno = lineno;		/*P1020875*/

		/*P0000014 delete */

/*P1010506 begin*/
		/* 本オペレーションにより登録したボリュームエイリアス定義数が
		 * HVRDの最大ボリューム数に達している場合はエラー */
		if (reg_vols >= HVR_MAX_VOL_DEV) {		/*P1010543*/
			fprintf(stderr,
				"KALVxxxx-E %s: Exceeded the maximum number of volume alias definition statements. lineno=%d\n",	/*P1021203*/
				setalias_cmdname, 	/*P1021203*/
				lineno);
			goto err;	/*P1020848*/
		}

		/* 本コマンドでこれまでに登録したエイリアスと矛盾がある場合、メッセージを出力する */
		rc = hvr_validate_alias_consistency(&set_alias_arg, &set_alias_results[0], reg_vols);
		if (rc != 0) {
			switch (rc) {
/*P1010478 begin*/
			case HVR_RC_ALIAS_NUMPART_EXCEEDED:
				fprintf(stderr,
					"KALVxxxx-E %s: Exceeded the maximum number of volume alias definition statements for a single volume. lineno=%d\n",	/*P1021203*/
					setalias_cmdname,	/*P1021203*/
					lineno);
				break;
/*P1010478 end*/
			case HVR_RC_ALIAS_NAME_CONFLICT:
				fprintf(stderr,
					"KALVxxxx-E %s: Alias '%s' is already specified. lineno=%d\n",	/*P1021203*/
					setalias_cmdname,	/*P1021203*/
					alias, lineno);
				break;
			case HVR_RC_ALIAS_VOLUME_CONFLICT:
				fprintf(stderr,
					"KALVxxxx-E %s: Conflicted volume alias definition. lineno=%d\n",	/*P1021203*/
					setalias_cmdname, 	/*P1021203*/
					lineno);
				break;
			case HVR_RC_ALIAS_INVAL_PART_CONBO:
				fprintf(stderr,
					"KALVxxxx-E %s: Invalid partition combination detected. lineno=%d\n",	/*P1021203*/
					setalias_cmdname, 	/*P1021203*/
					lineno);
				break;
			default:
				/* その他エラー */
				snprintf(err_string, sizeof(err_string),
					"%d,%d,%d",
					rc, __LINE__, FILEID);

				fprintf(stderr,
					"KALVxxxx-E %s: Error occurred. errcode=%s\n",	/*P1021203*/
					setalias_cmdname, 	/*P1021203*/
					err_string);
				break;
			}
			goto err;	/*P1020848*/
		}
/*P1010506 end*/
		rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_SETALIAS, &set_alias_arg);
		if (rc != 0) {
			sv_errno = errno;
			/* ioctl失敗で終了 */
			switch (sv_errno) {
			case EINVAL:
				snprintf(err_string, sizeof(err_string),
					 "%d,%d",
					  sv_errno, (FILEID + __LINE__));
				
				fprintf(stderr, 
					"KALVxxxx-E %s: Internal error occurred. errcode=%s\n" ,	/*P1021203*/
					setalias_cmdname, 	/*P1021203*/
					err_string);
				break;
			default:
				/*! その他エラー */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d",
					  sv_errno, __LINE__, FILEID);
				fprintf(stderr, 
					"KALVxxxx-E %s: Error occurred. errcode=%s\n" ,	/*P1021203*/
					setalias_cmdname, 				/*P1021203*/
					err_string);
				break;
			}
			goto err;	/*P1020848*/
		}
		if (set_alias_arg.rc != RC_SUCCESS) {
/*P1021440 begin*/
			switch (set_alias_arg.rc) {
			case RC_CLST_STATUS:
				/* クラスタがReady状態ではない*/
				fprintf(stderr, 
					"KALVxxxx-E %s: Cluster status is not ready.\n",
					setalias_cmdname);
				break;
			default:
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d",
					  set_alias_arg.rc, __LINE__, FILEID);
				fprintf(stderr, 
					"KALVxxxx-E %s: Error occurred. errcode=%s\n" ,	/*P1021203*/
					setalias_cmdname, err_string);			/*P1021203*/
				break;
			}
/*P1021440 end*/
			goto err;	/*P1020848*/
		}

/*P1010506 begin*/	
		/* 登録に成功したエイリアス定義の情報をコピーする */
		if (reg_vols < HVR_MAX_VOL_DEV) {	/*P1010543*/
			memcpy(&set_alias_results[reg_vols], &set_alias_arg, sizeof(struct hvr_vol_setalias_arg));
		}
		reg_vols++;
/*P1010506 end*/
	}
	
/*P1020848 begin*/
	/* すべてを送り切ったことを通知 */
	set_alias_arg.type = TYPE_SET_END;
	rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_SETALIAS, &set_alias_arg);
	if (rc != 0) {
		sv_errno = errno;
		/* ioctl失敗で終了 */
		switch (sv_errno) {
		case EINVAL:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d",
				  sv_errno, (FILEID + __LINE__));
			
			fprintf(stderr, 
				"KALVxxxx-E %s: Internal error occurred. errcode=%s\n" ,	/*P1021203*/
				setalias_cmdname, err_string);	/*P1021203*/
			break;
		default:
			/*! その他エラー */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
			  sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E %s: Error occurred. errcode=%s\n" ,	/*P1021203*/
				setalias_cmdname, err_string);			/*P1021203*/
			break;
		}
		close(devfd);
		close(aliasfd);
		fclose(conffd);
		return (-1);
	}
	if (set_alias_arg.rc != RC_SUCCESS) {
		/* エラー種別ごとにメッセージを出力する */
		switch (set_alias_arg.rc) {
		case RC_ENOMEM:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  set_alias_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E %s: Out of memory. errcode=%s\n" ,	/*P1021203*/
				setalias_cmdname, err_string);			/*P1021203*/
			break;
		case RC_SET_CFG:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  set_alias_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E %s: Replication pseudo device is configured. lineno=%d, errcode=%s\n" , /*P1020875*//*P1021203*/
				setalias_cmdname, 			/*P1021203*/
				set_alias_arg.err_lineno, err_string);	/*P1020875*/
			break;
		case RC_SET_OTHER_ALIAS:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  set_alias_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E %s: Conflicted volume alias definition. lineno=%d, errcode=%s\n" ,	/*P1020875*//*P1021203*/
				setalias_cmdname, 			/*P1021203*/
				set_alias_arg.err_lineno, err_string);	/*P1020875*/
			break;
		case RC_SET_PARTITION:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  set_alias_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E %s: Invalid partition combination detected. lineno=%d, errcode=%s\n" , /*P1020875*//*P1021203*/
				setalias_cmdname, 			/*P1021203*/
				set_alias_arg.err_lineno, err_string);	/*P1020875*/
			break;
		case RC_SET_UPDATE:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  set_alias_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E %s: setalias update err. lineno=%d, errcode=%s\n" ,	/*P1020875*//*P1021203*/
				setalias_cmdname, 			/*P1021203*/
				set_alias_arg.err_lineno, err_string);	/*P1020875*/
			break;
		case RC_SET_PART_COUNT:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  set_alias_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E %s: Exceeded the maximum number of volume alias definition statements for a single volume. lineno=%d, errcode=%s\n" , /*P1020875*//*P1021203*/
				setalias_cmdname, 			/*P1021203*/
				set_alias_arg.err_lineno, err_string);	/*P1020875*/
			break;
		case RC_SET_DEL_ERR:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  set_alias_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E %s: Replication pseudo device is configured. %s, errcode=%s\n" , /*P1020875*//*P1021203*/
				setalias_cmdname, 			/*P1021203*/
				set_alias_arg.alias, err_string);	/*P1020875*/
			break;
		case RC_SET_VOL_CONFLICT:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  set_alias_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E %s: A combination with the same model, volume_id, and partition already exists. lineno=%d, errcode=%s\n" ,	/*P1020875*//*P1021203*/
				setalias_cmdname, 			/*P1021203*/
				set_alias_arg.err_lineno, err_string);	/*P1020875*/
			break;
		case RC_SET_ALIAS_CONFLICT:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  set_alias_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E %s: Alias name already exists. lineno=%d, errcode=%s\n" ,	/*P1020875*//*P1021203*/
				setalias_cmdname, 			/*P1021203*/
				set_alias_arg.err_lineno, err_string);	/*P1020875*/
			break;
/*P1020869 begin*/
		case RC_SET_PARTITION_INVALID:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  set_alias_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E %s: Partition is invalid. errcode=%s\n" ,	/*P1021203*/
				setalias_cmdname, err_string);		/*P1021203*/
			break;
/*P1020785 begin*/
		case RC_HOST_DISCONNECT:
			/* 処理中に相手ホストが切り離された場合 */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  set_alias_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E %s: The remote host was disconnected during processing. errcode=%s\n" ,	/*P1021203*/
				setalias_cmdname, err_string);	/*P1020921*//*P1021203*/
			break;
/*P1020785 end*/
/*P1020869 end*/
		default:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
				  set_alias_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E %s: Error occurred. errcode=%s\n" ,	/*P1021203*/
				setalias_cmdname, err_string);			/*P1021203*/
			break;
		}
		
		close(devfd);
		close(aliasfd);
		fclose(conffd);
		return (-1);
	}
/*P1020848 end*/
	
	/* 終了処理 */
	close(devfd);
	close(aliasfd);
	fclose(conffd);
	return (0);

/*P1020848 begin*/
err:
	set_alias_arg.type = TYPE_SET_ERR;
	rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_SETALIAS, &set_alias_arg);
	if (rc != 0) {
		sv_errno = errno;
		/* ioctl失敗で終了 */
		switch (sv_errno) {
		case EINVAL:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d",
				  sv_errno, (FILEID + __LINE__));
			
			fprintf(stderr, 
				"KALVxxxx-E %s: Internal error occurred. errcode=%s\n" ,	/*P1021203*/
				setalias_cmdname, err_string);	/*P1021203*/
			break;
		default:
			/*! その他エラー */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d",
			  sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E %s: Error occurred. errcode=%s\n" ,	/*P1021203*/
				setalias_cmdname, err_string);	/*P1021203*/
			break;
		}
	}
	close(devfd);
	close(aliasfd);
	fclose(conffd);
	return (-1);
/*P1020848 end*/
}
