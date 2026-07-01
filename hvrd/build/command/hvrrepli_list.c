/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1010118 add file */

/* コンパイルに必要なヘッダファイル */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <syslog.h>

#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"
#include "hvr_ioctl.h"

#define FILEID	HVR_FILEID_REPLI_LIST

/* 動作制御オプションの情報を格納するデータベース用構造体 */
/*P1010138 begin*/
struct hvr_option_db {
	char *option_sentence;
	char *option_name;
};
/*P1010138 end*/
static struct hvr_option_db	option_db[] = {		/*P1010138*/
	{HVR_SENTENCE_DIFF_SYNC   , HVR_OPT_DIFF_SYNC},	/*P1010138*/
//	{HVR_SENTENCE_DIFF_THOLD  , HVR_OPT_DIFF_THOLD},
//	{HVR_SENTENCE_SELF_RECV   , HVR_OPT_SELF_RECV},
//	{HVR_SENTENCE_SELF_RECV_SZ, HVR_OPT_SELF_RECV_SZ},
//	{HVR_SENTENCE_AUTO_ONLINE , HVR_OPT_AUTO_ONLINE},
//	{HVR_SENTENCE_CFG_ON_REPLICA , HVR_OPT_CFG_ON_REPLICA},
};							/*P1010138*/

void usage_list(void);
int repli_list(int argc, char *argv[]);
int real_dev_list(int flag, char *host_name, char *alias_name);
int print_realdev(int flag, int max_real_len,
		  int max_repli_len,
		  rpl_pdev_t *head_disk);
int print_vol(rpl_pdev_t *cur_disk, int max_real_len,
		int max_repli_len);
int pdev_list(int flag, char *name);
int print_pdev(int flag, int max_repli_len, int max_act_len,
	int max_repli_st_len, int max_host_len,
	int max_real_len, int max_real_dev_st_len,
	rpl_pdev_t *head_disk);
int print_repli(rpl_pdev_t *cur_disk, int max_repli_len,
	int max_act_len, int max_repli_st_len,
	int max_host_len, int max_real_len,
	int max_real_dev_st_len);
int get_repli_statuscode_by_name(char *string);
int get_repli_statusname_by_code(int code, char *string);
int get_repli_activitycode_by_name(char *string);
int get_repli_activityname_by_code(int code, char *string);
int get_vol_statuscode_by_name(char *string);
int get_vol_statusname_by_code(int status_code, char *string);
int pdev_free(rpl_pdev_t *head_disk);
/*P1010138 begin*/
int conv_option_to_string(
	struct hvr_repli_status_arg *status_arg,
	rpl_pdev_t *new_disk);
int print_pdev_detail(int flag, int max_rpl_len,
	rpl_pdev_t *head_disk);
int print_control_option(rpl_pdev_t *cur_disk,
	int max_rpl_len);
/*P1010138 end*/

/*# ********************************************************************
Usageを標準エラー出力に出力する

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

***********************************************************************/
void usage_list(void)
{
	/* hvrrepliコマンドlistオペレーションの使用方法を
	 * 標準エラー出力(メッセージカタログ使用)に出力する
	 * Usage: hvrrepli -o list
	 */
	fprintf(stderr, 
	"KALVxxxx-I Usage: hvrrepli -o {list | ls} [-R] [-r hvrR] [-H]\n                  hvrrepli -o {list | ls} -L [-l host:volX] [-H]\n" /*P1010138*//*P1010275*/
		);
//	hsd_mirror_cmd_emsg(
//		CMD_NAME_HSDMIRROR,
//		HSDRVL_MSGID_MIRROR_MID2824,
//		HSDRVL_MSGSTR_MIRROR_MID2824,
//		HSDRVL_CMD_MSG_PUT_STDERR,
//		HSDRVL_CMD_MSG_SYSLOG_PUT_NO,	/* syslogへ出力しない */
//		LOG_INFO);
	
	return;
}

/*# *******************************************************************
listオペレーション処理入り口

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
 hvrrepliコマンドのmain()より呼び出される
 listに関連する引数のチェックとlistのメイン関数の実行

**********************************************************************/
int repli_list(
	int argc,		/* i : 引数の数 */
	char *argv[])		/* i : 引数の文字列のセット */
{
	extern int	optind;		/* getopt用 */
	extern int	opterr;		/* getopt用 */
	extern char	*optarg;	/* getopt用 */
	int	rc;			/* 関数の返り値 */
	char	*l_name;		/* -l指定の後の文字列 */
	char	*r_name;		/* -r指定の後の文字列 */
	int	flag;			/* フラグの判定用 */
	int	errflag;		/* 構文エラー判定用 */
	int	c;			/* getopt関数の返り値 */
	int	old_opterr;		/* 元のopterr変数 */
	char	host_name[HVR_MAX_HOSTNAME + 1];
					/* ホスト名称 */
	char	alias_name[HVR_MAX_ALIASNAME + 1];
					/* ボリュームのエイリアス */

	
	flag = 0;
	errflag = 0;
	l_name = "";
	r_name = "";

	/* opterrを保存 */
	old_opterr = opterr;

	/* opterrに0を設定し、getopt()のメッセージを抑止する */
	opterr = 0;

//	while ((c = getopt(argc, argv, "o:LRl:r:s:a:MHA")) != EOF) {
	while ((c = getopt(argc, argv, "o:LRl:r:H")) != EOF) {		/*P1010138*//*P1010275*/
		switch (c) {
		case 'L':
			if (((flag & LL_MASK) == LL_MASK) ||
			    ((flag & LR_MASK) == LR_MASK) ||
//			    ((flag & A_MASK)  == A_MASK)  ||
			    ((flag & R_MASK)  == R_MASK)) {
				errflag++;
			}
			flag |= LL_MASK;
			break;
		case 'R':
			if (((flag & LR_MASK) == LR_MASK) ||
			    ((flag & LL_MASK) == LL_MASK) ||
			    ((flag & L_MASK)  == L_MASK)) {
				errflag++;
			}
			flag |= LR_MASK;
			break;
		case 'l':
			if (((flag & L_MASK)  == L_MASK)  ||
			    ((flag & LR_MASK) == LR_MASK) ||
//			    ((flag & A_MASK)  == A_MASK)  ||
			    ((flag & R_MASK)  == R_MASK)) {
				errflag++;
			}
			l_name = optarg;
			/* ホスト名とエイリアスに分割 */
			rc = hvr_repli_cmd_separate_host_alias(
				l_name, host_name, alias_name);
			
			if (rc != 0) {
				if (rc == 2) {
					usage_list();
				}
				return (-1);
			}
			
			/* ホスト名の形式が誤っている場合、メッセージを出力する */	/*P1020706*/
			rc = hvr_check_host_format(host_name);				/*P1020706*/
			if (rc != 0) {							/*P1020706*/
				fprintf(stderr,						/*P1020706*/
					"KALVxxxx-E hvrrepli: Specified hostname in host:volX is invalid.\n"	/*P1020706*/
					);						/*P1020706*/
				return (-1);						/*P1020706*/
			}								/*P1020706*/
			
			/* エイリアスの形式が誤っている場合、メッセージを出力する */	/*P1020707*/
			rc = hvr_check_alias_format(alias_name);			/*P1020707*/
			if (rc != 0) {							/*P1020707*/
				fprintf(stderr,						/*P1020707*/
					"KALVxxxx-E hvrrepli: Specified aliasname in host:volX is invalid.\n"	/*P1020707*/
					);						/*P1020707*/
				return (-1);						/*P1020707*/
			}								/*P1020707*/

			flag |= L_MASK;
			break;
		case 'r':
			if (((flag & R_MASK)  == R_MASK)  ||
			    ((flag & LL_MASK) == LL_MASK) ||
//			    ((flag & LM_MASK) == LM_MASK) ||
			    ((flag & L_MASK)  == L_MASK)) {
				errflag++;
			}
			r_name = optarg;
			
			/* 指定された擬似デバイス名の命名規則チェック */
			rc = hvr_check_repli_name(r_name);
			if (rc != 0) {
				/*! レプリケーション用擬似デバイス名の形式不正 */
				fprintf(stderr, 
					"KALVxxxx-E hvrrepli: Invalid device name format is specified for hvrR.\n"
				);
				return (-1);
			}
			flag |= R_MASK;
			break;
//		case 's':
//			if (((flag & S_MASK)  == S_MASK)  ||
//			    ((flag & LA_MASK) == LA_MASK)) {
//				errflag++;
//			}
//			status = optarg;
//			flag |= S_MASK;
//			break;
//		 case 'a':
//			if (((flag & A_MASK)  == A_MASK)  ||
//			    ((flag & LL_MASK) == LL_MASK) ||
//			    ((flag & L_MASK)  == L_MASK)  ||
//			    ((flag & LM_MASK) == LM_MASK) ||
//			    ((flag & LA_MASK) == LA_MASK)) {
//				errflag++;
//			}
//			activity = optarg;
//			flag |= A_MASK;
//			break;
//		 case 'M':
//		 	if (((flag & LM_MASK) == LM_MASK) ||
//			    ((flag & LR_MASK) == LR_MASK) ||
//			    ((flag & R_MASK)  == R_MASK)  ||
//			    ((flag & A_MASK)  == A_MASK)) {
//				errflag++;
//			}
//			flag |= LM_MASK;
//			break;
		case 'H':
			if (((flag & LH_MASK) == LH_MASK) ||
			    ((flag & LA_MASK) == LA_MASK)) {
				errflag++;
			}
			flag |= LH_MASK;
			break;
/*P1010138 begin*/
		case 'A':
			if (((flag & LA_MASK) == LA_MASK) ||
//			    ((flag &  S_MASK) ==  S_MASK) ||
//			    ((flag &  A_MASK) ==  A_MASK) ||
			    ((flag & LH_MASK) == LH_MASK)) {
				errflag++;
			}
			flag |= LA_MASK;
			break;
/*P1010138 end*/
		case 'o':
			break;
		default:
			errflag++;
			break;
		}
	}

	/* opterrを元に戻す */
	opterr = old_opterr;

	if (((flag & L_MASK) == L_MASK) &&
	    ((flag & LL_MASK) == 0)) {
		errflag++;
	}
//	if (((flag & LM_MASK) == LM_MASK) &&
//	    ((flag & LL_MASK) == 0)) {
//		errflag++;
//	}
	if (optind < argc) {
		errflag++;
	}
	if (errflag != 0) {
		/* 引数が不正 */
		hvr_cmd_emsg(CMD_NAME_HVRREPLI,
			HVR_MSGID_REPLI_ESYNTAX,
			HVR_MSGSTR_REPLI_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_NO,
			LOG_ERR);

		usage_list();
		return (-1);
	}
	
	if ((flag & LL_MASK) == LL_MASK) {
		rc = real_dev_list(flag, host_name,
				   alias_name);
	} else {
		rc = pdev_list(flag, r_name);
	}
	return (rc);
}

/*# *******************************************************************
real_dev_list関数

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
 実VOLのレプリケーションに関する表示情報を格納する

**********************************************************************/
int real_dev_list(
	int flag,		/* i : 指定された引数のフラグ      */
	char *host_name,	/* i : -l で指定されたホスト名     */
	char *alias_name)	/* i : -l で指定されたエイリアス名 */
{
	int	rc;			/* 返り値                     */
	int	fd;			/* ファイルディスクリプタ     */
//	int	uid;			/* -M指定時の実行権限確認用   */
	int	i;			/* ループ用カウンタ           */
	int	j;			/* ループ用カウンタ           *//*P1010138*/
//	int	st_code;		/* -sで指定された文字列       */
	int	dev_cnt;		/* 表示するデバイス数         */
	int	len;			/* 表示領域確保用             */
//	int	tmp_st_code;		/* statusのコード格納用       */
	int	sv_errno;		/* エラーメッセージ出力用     */
	int	is_invalid_rpl_id;	/* 不正なrpl_idか否かのフラグ */
	int	is_not_sync_or_stale;	/* syncかstaleでないか否かのフラグ */
	int	rpl_id; 		/* VOLのrpl_id                */
	rpl_pdev_t	*head_disk;	/* 表示する情報のリストの先頭 */
	rpl_pdev_t	*new_disk;	/* 新規に追加するディスク     */
	rpl_pdev_t	*tail_disk;	/* 表示する情報のリストの最後 */
	rmax_len_t	max_len;	/* 表示情報の最大長格納用     */
	struct	hvr_repli_status_arg	repli_status_arg;
					/* ioctl関数の検索用          */
	struct	hvr_repli_devlist	vol_list;
	struct	hvr_repli_status_vol	*vol_info;
					/* vol_info[]へのポインタ     */
	struct	hvr_repli_devinfo	*vlist_array;
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
					/* エラーメッセージ出力用     */
	
	
	/* 変数の初期化 */
//	st_code = 0;
	memset(&max_len, 0, sizeof(rmax_len_t));

	/* -M指定の場合は権限チェックを行う。
	 * root以外のユーザはエラーにする
	 */
//	if ((flag & LM_MASK) == LM_MASK) {
//		uid = getuid();
//		if (uid != ROOT_UID) {
//			fprintf(stderr, 
//				"KALVxxxx-E hvrrepli: Permission denied.\n");
//			return (-1);
//		}
//	}
	
	/* デバイスファイル操作用のopen */
	fd = open(HVR_DRVCTL_IFDEV_PATH, O_RDONLY);
	if (fd == -1) {
		sv_errno = errno;
		switch (sv_errno) {
		case ENOMEM:	/* メモリ確保に失敗 */
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Cannot allocate memory. errcode=%d,%d,%d\n" ,
				sv_errno, 0, (FILEID + __LINE__));
			return (-1);
			break;
/*P1021358 begin*/
		case ENOENT:
			/*! /dev/hvrctlが存在しない */
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Hitachi Volume Replication Driver was not loaded.\n");
			return (-1);
			break;
/*P1021358 end*/
		default:	/* オープンに失敗(I/Oエラー) */
			snprintf(err_string, sizeof(err_string),
				"%d,%d,%d",
				sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n",
				err_string);
			return (-1);
			break;
		}
	}
	
	if ((flag & L_MASK) == L_MASK) {
		/* lオプション指定有の場合、
		 * 指定されたエイリアス、ホスト名を格納する
		 */
		dev_cnt = 1;
		strncpy(vol_list.dev_list[0].host_name,
			host_name,
			(size_t)HVR_MAX_HOSTNAME);
		
		strncpy(vol_list.dev_list[0].devname,
			alias_name,
			(size_t)HVR_MAX_ALIASNAME);
	} else {
		/* lオプション指定無の場合、
		 * ioctlでhvrdが管理するVOLのエイリアス、ホスト名を取得する
		 */
		memset(&vol_list, 0, sizeof(struct hvr_repli_devlist));
		vol_list.type = TYPE_STAT_VOL_LIST;
		
		rc = ioctl(fd, HVR_CTL_IOCTL_CMD_REPLI_LIST, &vol_list);
		
		if (rc != 0) {
			sv_errno = errno;
			/* ioctl失敗で終了 */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d", 
				 sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n" ,
				err_string);
			
			/* デバイスファイル操作用fdのclose */
			close(fd);
			return (-1);
		}
		if (vol_list.rc != RC_SUCCESS) {
			/* 一覧取得失敗 */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d", 
				 vol_list.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n" ,
				err_string);
			/* デバイスファイル操作用fdのclose */
			close(fd);
			return (-1);
		}
		/* hvrdが管理するボリューム数を取得 */
		dev_cnt = vol_list.dev_cnt;
		
		/* ボリューム名の昇順に並べ替える */
		vlist_array = &(vol_list.dev_list[0]);
		qsort(vlist_array, dev_cnt,
			sizeof(struct hvr_repli_devinfo),
			hvr_cmd_alias_name_cmp);
		/* ホスト名の昇順に並べ替える */
//		qsort(vlist_array, dev_cnt,
//			sizeof(struct hvr_repli_devinfo),
//			hvr_cmd_host_name_cmp);
	}

	/* VOLの情報を保存する領域を確保 */
	head_disk = NULL;
	tail_disk = NULL;
	for (i = 0; i < dev_cnt; i++) {
		new_disk = (rpl_pdev_t *)malloc(sizeof(rpl_pdev_t));
		if (new_disk == NULL) {
			/* 確保に失敗 */
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Cannot allocate memory. errcode=%d,%ld,%d\n" ,
				ENOMEM, sizeof(rpl_pdev_t),
				(FILEID + __LINE__));
			
			/* 既に確保した分を解放 */
			rc = pdev_free(head_disk);
			close(fd);
			return (-1);
		}
		
		/* 確保した領域の初期化 */
		memset(new_disk, 0, sizeof(rpl_pdev_t));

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

	/* 作成したリストにVOLのエイリアス、ホスト名を登録する */
	new_disk = head_disk;
	for (i = 0; i < dev_cnt; i++) {
		strncpy(new_disk->real_dev_key,
			vol_list.dev_list[i].devname,
			(size_t)HVR_MAX_ALIASNAME);
		
		strncpy(new_disk->host_name,
			vol_list.dev_list[i].host_name,
			(size_t)HVR_MAX_HOSTNAME);
		
		/* 次のリストをポイントする */
		new_disk = new_disk->next;
	}
		
	/* ioctl()のSTATUSコマンドを発行して、
	 * VOLのレプリ情報を取得する
	 */
	new_disk = head_disk;
	for (i = 0; i < dev_cnt; i++) {
		memset(&repli_status_arg, 0,
			sizeof(struct hvr_repli_status_arg));
		
//		if ((flag & LM_MASK) == LM_MASK) {
//			repli_status_arg.type = TYPE_STAT_VOL_IO;
//		} else {
			repli_status_arg.type = TYPE_STAT_VOL;
//		}
		
		/* ioctlの引数を設定 */
		strncpy(repli_status_arg.devname,
			new_disk->real_dev_key,
			(size_t)HVR_MAX_ALIASNAME);
		
		strncpy(repli_status_arg.host_name,
			new_disk->host_name,
			(size_t)HVR_MAX_HOSTNAME);
		
		rc = ioctl(fd, HVR_CTL_IOCTL_CMD_REPLI_STATUS,
			&repli_status_arg);
		
		if (rc != 0) {
			sv_errno = errno;
			/* ioctl失敗で終了 */
			switch (sv_errno) {
			case EINVAL:
				snprintf(err_string, sizeof(err_string),
					"%d,%d", 
					 sv_errno, (FILEID + __LINE__));
				fprintf(stderr,
					"KALVxxxx-E hvrrepli: Internal error occurred. errcode=%s\n",
					err_string);
				break;
			default:
				/*! その他エラー */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d",  
					 sv_errno, __LINE__, FILEID);
				fprintf(stderr,
					"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n",
					err_string);
				break;
			}
			pdev_free(head_disk);
			close(fd);
			return (-1);
		}
		switch (repli_status_arg.rc) {
		case RC_SUCCESS:
			break;
		case RC_ENOENT:
			/* 指定したホスト、エイリアスに合致するVOLが
			 * 存在しない場合、ハイフンを格納する。
			 */
/*P1010138 begin*/
			strncpy(new_disk->rpl_dev,
				H_STR_HYPHEN,
				HVR_MAX_REPLI_DEVICENAME);
			len = strlen(new_disk->host_name);
			if (len < 1) {
				strncpy(new_disk->host_name,
					H_STR_HYPHEN,
					HVR_MAX_HOSTNAME);
			}
			strncpy(new_disk->real_status,
				H_STR_HYPHEN,
				STATUS_SIZE);
			strncpy(new_disk->activity,
				H_STR_HYPHEN, ACT_SIZE);
			strncpy(new_disk->rpl_status,
				H_STR_HYPHEN, STATUS_SIZE);
			new_disk->vol_index = 0;
/*P1010138 end*/
			break;
		case RC_ENOENT_HOST:					/*P1010537*/
			/* -lで指定されたホストが存在しない（不正）の場合はエラー */	/*P1020708*/
			if ((flag & L_MASK) == L_MASK) {		/*P1020708*/
				fprintf(stderr,				/*P1020708*/
					"KALVxxxx-E hvrrepli: Specified hostname in host:volX is invalid.\n"	/*P1020708*/
				);					/*P1020708*/
				pdev_free(head_disk);			/*P1020708*/
				close(fd);				/*P1020708*/
				return (-1);				/*P1020708*/
			}						/*P1020708*/
			break;						/*P1020708*/
		case RC_ENOENT_VOL:					/*P1010537*/
			/* -l指定の場合はエラー */			/*P1010681*/
			if ((flag & L_MASK) == L_MASK) {		/*P1010681*/
				fprintf(stderr,					/*P1010537*/
					"KALVxxxx-E hvrrepli: Specified host:volX is invalid.\n"	/*P1010537*/
				);						/*P1010537*/

				pdev_free(head_disk);				/*P1010537*/
				close(fd);					/*P1010537*/
				return (-1);					/*P1010537*/
			}						/*P1010681*/
			break;						/*P1010537*/
		default:
			sv_errno = repli_status_arg.rc;
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d", 
				 sv_errno, __LINE__, FILEID);
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n" ,
				err_string);
			
			pdev_free(head_disk);
			close(fd);
			return (-1);
			break;
		}
		/* VOLが属する擬似デバイスがあれば、
		 * 擬似デバイス名を取得する。
		 * 擬似デバイスに属していなければ"-"を格納する。
		 */
		if (repli_status_arg.rc == RC_SUCCESS) {
			/* rpl_dev表示データを格納する。 */
			len = strlen(repli_status_arg.repli_name);
			if (len > 0) {
				strncpy(new_disk->rpl_dev,
					repli_status_arg.repli_name,
					(size_t)HVR_MAX_REPLI_DEVICENAME);
			} else {
				strncpy(new_disk->rpl_dev,
					H_STR_HYPHEN,
					(size_t)HVR_MAX_REPLI_DEVICENAME);
			}
			/* -Aオプションが指定されていない場合、
			 * および、rpl_idが不当な場合、
			 * および、real_dev_statusがsyncやstaleでない場合、
			 * real_dev_status, vol_indexのみを設定する。
			 */
			vol_info = &repli_status_arg.vol_info[0];
			
			/* rpl_idが0、1以外か判定する */
			rpl_id = vol_info->rpl_id;
			is_invalid_rpl_id = ((rpl_id != 0) && (rpl_id != 1));
			
			/* real_dev_statusがsync、stale以外か判定する */
			is_not_sync_or_stale =
				((vol_info->real_dev_status != ST_SYNC) &&
				 (vol_info->real_dev_status != ST_STALE));
			
			if (((flag & LA_MASK) != LA_MASK) ||
			    (is_invalid_rpl_id) ||
			    (is_not_sync_or_stale)) {
				if (is_invalid_rpl_id) {
					/* rpl_idが不当な値の場合、
					 * real_dev_statusの値は信用
					 * できないため、"N/A"にする。
					 */
					strncpy(new_disk->real_status,
						H_STR_NA, STATUS_SIZE);
				} else {
					/* rpl_idが正当な値の場合、
					 * real_dev_statusにvol_info[0]
					 * のreal_dev_statusを設定する
					 */
					get_vol_statusname_by_code(
						vol_info->real_dev_status,
						new_disk->real_status);
				}
				
				/* real_dev_statusがsync、stale以外の場合、
				 * activityとrpl_statusは"-"を出力する
				 */
				if (is_not_sync_or_stale) {
					strncpy(new_disk->real_dev,
						H_STR_HYPHEN, 
						HVR_MAX_ALIASNAME);
					strncpy(new_disk->activity,
						H_STR_HYPHEN, ACT_SIZE);
					strncpy(new_disk->rpl_status,
						H_STR_HYPHEN, STATUS_SIZE);
				} else {
//					if ((flag & LM_MASK) == LM_MASK) {
//						strncpy(new_disk->activity,
//							H_STR_HYPHEN, ACT_SIZE);
//					} else {
						get_repli_activityname_by_code(
							repli_status_arg.rpl_info[0].activity,
							new_disk->dev_info[0].activity);
//					}
					
					get_repli_statusname_by_code(
						repli_status_arg.rpl_status,
						new_disk->rpl_status);
					
					if (repli_status_arg.vol_info[0].alias_name[0] != '\0') {
						strncpy(new_disk->real_dev,
							repli_status_arg.vol_info[0].alias_name,
							HVR_MAX_ALIASNAME);
					}
				}
				/* 当該VOLのreal_dev_statusを入れた
				 * 配列のインデックスを設定する。
				 */
				new_disk->vol_index = 0;
			} else {
			/* -Aオプションが指定されている場合、
			 * 詳細表示で表示する情報を格納する。
			 */
//			
//				/* rootfs向けレプリの表示用パーティション名を格納 */
//				new_disk->rpl_mng_offset =
//				    repli_status_arg.rpl_mng_offset;
//				new_disk->part_number =
//				    repli_status_arg.part_number;
//
/*P1010138 begin*/
				/* メモリ上から取得している場合	 */
//				if ((flag & LM_MASK) != LM_MASK) {
					/* activityにレプリケーション用
					 * 擬似デバイスの活動状態を
					 * 設定する。
					 */
					get_repli_activityname_by_code(
					    repli_status_arg.rpl_info[0].activity,
					    new_disk->dev_info[0].activity);
//				} else {
//				/* VOLの管理領域から情報を取得している場合*/
//					/* activityにハイフンを設定する。 */
//					strncpy(new_disk->activity,
//					    H_STR_HYPHEN, ACT_SIZE);
//				}

				/* レプリケーション用擬似デバイスの
				 * rpl_statusを設定する。
				 */
				get_repli_statusname_by_code(
				    repli_status_arg.rpl_status,
				    new_disk->rpl_status);

				/* 当該VOLのreal_dev_statusを入れた
				 * 配列のインデックスを設定する。
				 */
				new_disk->vol_index = rpl_id;

				/* レプリケーション用擬似デバイスを
				 * 構成するVOLの情報を取得する。
				 * 詳細表示の場合は、rpl_id順に
				 * 配列へ格納する。
				 */
				for (j = 0; j < repli_status_arg.vol_num; j++) {
					vol_info = &repli_status_arg.vol_info[j];
					rpl_id = vol_info->rpl_id;
					strncpy(
					    new_disk->dev_info[rpl_id].real_dev, 
					    vol_info->alias_name,
					    HVR_MAX_ALIASNAME);
					
					get_vol_statusname_by_code(
					    vol_info->real_dev_status,
					    new_disk->dev_info[rpl_id].real_status);
				}
/*P1010138 end*/
//				/* capacity、diff_size_valid、
//				 * diff_sizeを格納する。
//				 */
//				new_disk->capacity  =
//				    repli_status_arg.capacity;
//				new_disk->diff_size =
//				    repli_status_arg.diff_size;
//				new_disk->diff_size_valid =
//				    repli_status_arg.diff_size_valid;
//
/*P1010138 begin*/
				/* 動作制御オプションの値を文字列に 
				 * 変換する。
				 */
				conv_option_to_string(
				    &repli_status_arg, new_disk);
/*P1010138 end*/
			}
		}
		new_disk = new_disk->next;
	}
	
	new_disk = head_disk;
	for (i = 0; i < dev_cnt; i++) {
		/* VOLと擬似デバイスの名前の文字列長を取得する
		 * -s指定なしの場合と
		 * -s指定ありかつstatusが一致する場合は取得する
		 * それ以外の場合は文字列長の取得はしない
		 */
//		tmp_st_code = get_vol_statuscode_by_name(
//			new_disk->real_status);
		
//		if (((flag & S_MASK) != S_MASK) ||
//		    (((flag & S_MASK) == S_MASK) &&
//		      (st_code == tmp_st_code))) {
			
			/* エイリアスの文字列長を算出 */
			len = strlen(new_disk->real_dev_key);
			if (len > max_len.real_dev) {
				max_len.real_dev = len;
			}
			
			/* ホスト名の文字列長を算出 */
			len = strlen(new_disk->host_name);
			if (len > max_len.host) {
				max_len.host = len;
			}
			
			/* 擬似デバイス名の文字列長を算出 */
			len = strlen(new_disk->rpl_dev);
			if (len > max_len.rpl_dev) {
				max_len.rpl_dev = len;
			}
//		}
		new_disk = new_disk->next;
	}

	/* listオペレーションに指定されたオプションに応じて、
	 * 取得したミラー情報から必要な情報を抜き出し、
	 * デバイス名順にソートして表示する
	 */
	if ((flag & LA_MASK) != LA_MASK) {
		rc = print_realdev(flag,
				   max_len.real_dev,
				   max_len.rpl_dev,
				   head_disk);
	} else {
		rc = print_pdev_detail(flag, 			/*P1010138*/
				       max_len.real_dev,	/*P1010138*/
				       head_disk);		/*P1010138*/
	}
	
	/* 確保した領域の解放 */
	pdev_free(head_disk);
	close(fd);
	return (rc);
}

/*# *******************************************************************
print_realdev関数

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
 VOLのレプリケーション情報を表示する
**********************************************************************/
int print_realdev(
	int flag,		/* i : オプション判定用フラグ     */
	int max_real_len,	/* i : 実LUの最大表示領域         */
	int max_repli_len,	/* i : 擬似デバイスの最大表示領域 */
	rpl_pdev_t *head_disk)	/* i : 表示情報を格納している構造体先頭 */
{
	int	rc;		/* print_vol関数の返り値          */
//	int	tmp_st_code;	/* statusのコード番号格納用       */
	int	i;		/* ループ用カウンタ               */
	int	len;		/* 表示領域の長さの判定用         */
	rpl_pdev_t	*cur_disk;
			/* 表示情報を格納している構造体のチェーンをたどる */


	rc = 0;

	/* ヘッダの表示 */
	if ((flag & LH_MASK) == LH_MASK) {
		len = strlen(H_REAL_DEV);
		if (len > max_real_len) {
			max_real_len = len;
		}
		printf("%s ", H_REAL_DEV);
		for (i = max_real_len - len; i > 0; i--) {
			putchar(' ');
		}
//		len = strlen(H_HOST);
//		if (len > max_host_len) {
//			max_host_len = len;
//		}
//		printf("%s ", H_HOST);
//		for (i = max_host_len - len; i > 0; i--) {
//			putchar(' ');
//		}
		len = strlen(H_RPL_PDEV);
		if (len > max_repli_len) {
			max_repli_len = len;
		}
		printf("%s ", H_RPL_PDEV);
		for (i = max_repli_len - len; i > 0; i--) {
			putchar(' ');
		}
		printf("%s\n", H_REAL_DEV_ST);
	}
	
	/* 実VOL　ホスト名　擬似デバイス　VOLの状態　の表示 */
//	if ((flag & S_MASK) == S_MASK) {
//		/* 指定されたreal_dev_statusと一致するVOLの情報のみ表示 */
//		for (cur_disk = head_disk; cur_disk != NULL;
//			cur_disk = cur_disk->next) {
//			tmp_st_code = get_vol_statuscode_by_name(
//					cur_disk->real_status);
//			
//			if (tmp_st_code == st_code) {
//				rc = print_vol(cur_disk,
//						max_real_len,
//						max_host_len,
//						max_repli_len);
//			} else {
//				continue;
//			}
//		}
//	} else {
		/* 全てのVOLの情報を表示する */
		for (cur_disk = head_disk; cur_disk != NULL;
			cur_disk = cur_disk->next) {
			rc = print_vol(cur_disk,
					max_real_len,
					max_repli_len);
		}
//	}
	
	return (rc);
}

/*# *******************************************************************
print_vol関数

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
int print_vol(
	rpl_pdev_t *cur_disk,	/* i : 表示情報を格納している構造体 */
	int max_real_len,	/* i : VOLの最大表示領域            */
	int max_repli_len)	/* i : 擬似デバイスの最大表示領域   */
{
	int	i;		/* ループ用カウンタ                 */
	int	len;		/* 文字列長格納用                   */

/*P1010681 begin*/
	/* hvdev構造体がないタイミングで-l指定なしでlistコマンドを
	 * 実行した場合、状態を取得できていないため、
	 * 状態未取得のボリュームについては出力しない */
	if (cur_disk->real_status[0] == '\0') {
		return(0);
	}
/*P1010681 end*/
	/* ボリューム名を出力する */
	printf("%s ", cur_disk->real_dev_key);
	len = strlen(cur_disk->real_dev_key);
	for (i = max_real_len - len; i > 0; i--) {
		putchar(' ');
	}

	/* ホスト名を出力する */
//	printf("%s ", cur_disk->host_name);
//	len = strlen(cur_disk->host_name);
//	for (i = max_host_len - len; i > 0; i--) {
//		putchar(' ');
//	}

	/* 擬似デバイス名を出力する */
	printf("%s ", cur_disk->rpl_dev);
	len = strlen(cur_disk->rpl_dev);
	for (i = max_repli_len - len; i > 0; i--) {
		putchar(' ');
	}

	/* real_dev_statusを出力する */
	printf("%s\n", cur_disk->real_status);

	return (0);
}

/*# *******************************************************************
pdev_list関数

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
 擬似デバイスの表示情報の格納

**********************************************************************/
int pdev_list(
	int flag,	/* i : 指定された引数のフラグ */
	char *name)	/* i : -r で指定された文字列 */
{
	int	rc;			/* 返り値                       */
	int	fd;			/* ファイルディスクリプタ       */
//	int	st_code;		/* 擬似デバイスのstatusコード   */
//	int	act_code;		/* 擬似デバイスのactivityコード */
	int	i;			/* ループ用カウンタ             */
	int	j;			/* ループ用カウンタ             */
	int	k;			/* ループ用カウンタ             *//*P1010675*/
	int	last_id;		/* ループ用カウンタ             *//*P1010675*/
	int	printed_rpl_info[HVR_MAX_HOSTS];			  /*P1010675*/
	int	pair_id;						  /*P1010675*/
	int	dev_cnt;		/* hvrdが管理する疑似デバイス数 */
//	int	tmp_st_code;		/* 表示するstatusのコード       */
//	int	tmp_act_code;		/* 表示するactivityのコード     */
	int	len;			/* 表示領域の長さ格納用         */
	int	sv_errno;		/* エラーコード格納用           */
	rpl_pdev_t	*head_disk;	/* 表示する情報のリストの先頭   */
	rpl_pdev_t	*new_disk;	/* 新規に追加するディスク       */
	rpl_pdev_t	*tail_disk;	/* 表示する情報のリストの最後   */
	pmax_len_t	max_len;	/* 文字列最大長格納用           */
	struct hvr_repli_status_arg	repli_status_arg;
					/* ioctl関数の検索用            */
	struct hvr_repli_devlist	rpl_list;
	struct hvr_repli_devinfo	*rlist_array;
	struct hvr_rpl_dev_info		*rlist_array2;			/*P1021527*/
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
					/* エラー情報格納用             */


	/*! -L指定時以外は-r指定はないので、-rのチェックは不要 */
	
	/* 変数の初期化 */
	rc = 0;
	len = 0;
	sv_errno = 0;
	dev_cnt  = 0;
//	st_code  = 0;
//	act_code = 0;
	memset(&max_len, 0, sizeof(pmax_len_t));

	/* statusとactivityの妥当性確認 */
//	if ((flag & S_MASK) == S_MASK) {
//		st_code = get_repli_statuscode_by_name(status);
//	}
//	if ((flag & A_MASK) == A_MASK) {
//		act_code = get_repli_activitycode_by_name(activity);
//	}
//	if (st_code == -1 || act_code == -1) {
//		fprintf(stderr, 
//			"KALVxxxx-E hvrrepli: Specified device status is invalid.\n");
//		hsd_mirror_cmd_emsg(
//			CMD_NAME_HSDMIRROR,
//			HSDRVL_MSGID_MIRROR_MID3136,
//			HSDRVL_MSGSTR_MIRROR_MID3136,
//			HSDRVL_CMD_MSG_PUT_STDERR,
//			HSDRVL_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
//		return (-1);
//	}
	
	/* デバイスファイル操作用のopen */
	fd = open(HVR_DRVCTL_IFDEV_PATH, O_RDONLY);
	if (fd == -1){
		sv_errno = errno;
		switch (sv_errno) {
		case ENOMEM:	/* メモリ確保に失敗 */
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Cannot allocate memory. errcode=%d,%d,%d\n" ,
				sv_errno, 0, (FILEID + __LINE__));
//			hsd_mirror_cmd_emsg(
//				CMD_NAME_HSDMIRROR,
//				HSDRVL_MSGID_MIRROR_MID2962,
//				HSDRVL_MSGSTR_MIRROR_MID2962,
//				HSDRVL_CMD_MSG_PUT_STDERR,
//				HSDRVL_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR,
//				sv_errno, 0, (FILEID + __LINE__));
			return (-1);
/*P1021358 begin*/
		case ENOENT:
			/*! /dev/hvrctlが存在しない */
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Hitachi Volume Replication Driver was not loaded.\n");
			return (-1);
			break;
/*P1021358 end*/
		default:	/* ファイルオープンに失敗 */
			snprintf(err_string, sizeof(err_string),
				"%d,%d,%d",
				sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n",
				err_string);
//			hsd_mirror_cmd_emsg(
//				CMD_NAME_HSDMIRROR,
//				HSDRVL_MSGID_MIRROR_MID2944,
//				HSDRVL_MSGSTR_MIRROR_MID2944,
//				HSDRVL_CMD_MSG_PUT_STDERR,
//				HSDRVL_CMD_MSG_SYSLOG_PUT_YES, LOG_ERR);
			return (-1);
		}
	}
	
	/* -r指定の場合は、指定された擬似デバイス名の
	 * レプリケーション情報を表示する
	 */
	if ((flag & R_MASK) == R_MASK) {
		/* 表示するデータの個数、指定されたデバイス名を格納 */
		dev_cnt = 1;
		strncpy(rpl_list.dev_list[0].devname,
			name, (size_t)HVR_MAX_REPLI_DEVICENAME);
	} else {
		/* ioctlでhvrdが管理するボリュームの一覧を取得する */
		memset(&rpl_list, 0, sizeof(struct hvr_repli_devlist));
		rpl_list.type = TYPE_STAT_RPL_LIST;
		rc = ioctl(fd, HVR_CTL_IOCTL_CMD_REPLI_LIST, 
			   &rpl_list);
		
		if (rc != 0) {
			sv_errno = errno;
			/* ioctl失敗で終了 */
			switch (sv_errno) {
			case EINVAL:
				snprintf(err_string, sizeof(err_string),
					 "%d,%d", sv_errno,
					 (FILEID + __LINE__));
				fprintf(stderr, 
					"KALVxxxx-E hvrrepli: Internal error occurred. errcode=%s\n" ,
					err_string);
				break;
			default:
				/*! その他エラー */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d",
					 sv_errno,  __LINE__, FILEID);
				fprintf(stderr, 
					"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n" ,
					err_string);
				break;
			}
			/* デバイスファイル操作用fdのclose */
			close(fd);
			return (-1);
		}
/*P1020970 begin*/
		if (rpl_list.rc != RC_SUCCESS) {
			if (rpl_list.rc == RC_CLST_STATUS) {
				fprintf(stderr, "KALVxxxx-E hvrrepli: Cluster status is not ready.\n");
			} else {
				/*RC_INVALID_TYPE, RC_DSM_ERR*/
				/* 一覧取得失敗 */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d", rpl_list.rc, __LINE__, FILEID);
				fprintf(stderr, 
					"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n" ,
					err_string);
			}
/*P1020970 end*/
			/* デバイスファイル操作用fdのclose */
			close(fd);
			return (-1);
		}
		/* hvrdが管理するボリューム数を取得 */
		dev_cnt = rpl_list.dev_cnt;
		
		/* 擬似デバイス名の昇順に並べ替える */
		rlist_array = &(rpl_list.dev_list[0]);
		qsort(rlist_array, dev_cnt,
			sizeof(struct hvr_repli_devinfo),
			hvr_cmd_rplname_cmp);
	}

	/* 擬似デバイスの情報を保存する領域を確保 */
	head_disk = NULL;
	tail_disk = NULL;
	for (i = 0; i < dev_cnt; i++) {
		new_disk = (rpl_pdev_t *)malloc(sizeof(rpl_pdev_t));
		if (new_disk == NULL) {
			/* 確保に失敗 */
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Cannot allocate memory. errcode=%d,%ld,%d\n" ,
				ENOMEM, sizeof(rpl_pdev_t),
				(FILEID + __LINE__));
//			hsd_mirror_cmd_emsg(
//				CMD_NAME_HSDMIRROR,
//				HSDRVL_MSGID_MIRROR_MID2962,
//				HSDRVL_MSGSTR_MIRROR_MID2962,
//				HSDRVL_CMD_MSG_PUT_STDERR,
//				HSDRVL_CMD_MSG_SYSLOG_PUT_YES,
//				LOG_ERR, errno, sizeof(rpl_pdev_t),
//				(FILEID + __LINE__));

			/* 既に確保している分を解放する */
			rc = pdev_free(head_disk);
			close(fd);
			return (-1);
		}
		/* 確保した領域の初期化 */
		memset(new_disk, 0, sizeof(rpl_pdev_t));
		
		/* new_diskをリストの最後に追加 */
		if (head_disk == NULL) {
			head_disk = new_disk;
			tail_disk = new_disk;
		} else {
			tail_disk->next = new_disk;
			new_disk->next = NULL;
			tail_disk = new_disk;
		}
	}
	
	/* レプリケーション用擬似デバイス名をリストに保存 */
	new_disk = head_disk;
	for (i = 0; i < dev_cnt; i++) {
		strncpy(new_disk->rpl_dev,
			rpl_list.dev_list[i].devname,
			(size_t)HVR_MAX_REPLI_DEVICENAME);
		
		/* 線形リストの次をポイントさせる */
		new_disk = new_disk->next;
	}

	/* ioctl()のSTATUSコマンドを発行して、
	 * 擬似デバイスのactivity、status、real_dev_statusを取得する
	 */
	new_disk = head_disk;
	for (i = 0; i < dev_cnt; i++) {
		memset(&repli_status_arg, 0,
			sizeof(struct hvr_repli_status_arg));
		
		/* タイプと検索キーになる擬似デバイス名を設定 */
		repli_status_arg.type = TYPE_STAT_RPL;
		strncpy(repli_status_arg.devname,
			new_disk->rpl_dev,
			(size_t)HVR_MAX_REPLI_DEVICENAME);
		
		rc = ioctl(fd, HVR_CTL_IOCTL_CMD_REPLI_STATUS,
			   &repli_status_arg);
		
		if (rc != 0) {
			sv_errno = errno;
			/* ioctl失敗で終了 */
			switch (sv_errno) {
			case EINVAL:
				snprintf(err_string, sizeof(err_string),
					"%d,%d", sv_errno, 
					(FILEID + __LINE__));
				fprintf(stderr, 
					"KALVxxxx-E hvrrepli: Internal error occurred. errcode=%s\n" ,
					err_string);
//				hsd_mirror_cmd_emsg(
//					CMD_NAME_HSDMIRROR,
//					HSDRVL_MSGID_MIRROR_MID2908,
//					HSDRVL_MSGSTR_MIRROR_MID2908,
//					HSDRVL_CMD_MSG_PUT_STDERR,
//					HSDRVL_CMD_MSG_SYSLOG_PUT_YES,
//					LOG_ERR, err_string);
				break;
			default:
				/*! その他エラー */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d", sv_errno, 
					__LINE__, FILEID);
				fprintf(stderr, 
					"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n" ,
					err_string);
//				hsd_mirror_cmd_emsg(CMD_NAME_HSDMIRROR,
//					HSDRVL_MSGID_MIRROR_MID2990,
//					HSDRVL_MSGSTR_MIRROR_MID2990,
//					HSDRVL_CMD_MSG_PUT_STDERR,
//					HSDRVL_CMD_MSG_SYSLOG_PUT_YES,
//					LOG_ERR,
//					err_string);
				break;
			}
			rc = pdev_free(head_disk);
			close(fd);
			return (-1);
		}
		
		switch (repli_status_arg.rc) {
		case RC_SUCCESS:
			break;
/*P1020970 begin*/
		case RC_ENOENT_HOST:
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Specified hostname in host:volX is invalid.\n");
			break;
		case RC_CLST_STATUS:
			/* クラスタがReady状態ではない*/
			fprintf(stderr, "KALVxxxx-E hvrrepli: Cluster status is not ready.\n");
			break;
		case RC_CONN_NOT_READY:
			/* 接続がReady状態ではない */
			fprintf(stderr, "KALVxxxx-E hvrrepli: Network connection is not ready.\n"); /*P1021165*/
			break;
		case RC_ENOENT_VOL:
			fprintf(stderr, "KALVxxxx-E hvrrepli: Specified host:volX is invalid.\n");
			break;	
/*P1020970 end*/
/*P1010633 begin*/
		case RC_ENOENT_RPL:
			/*@ 存在しないデバイス名が指定された*/
			fprintf(stderr,
				"KALVxxxx-E hvrrepli: Specified replication pseudo device does not exist.\n");
			rc = pdev_free(head_disk);
			close(fd);
			return (-1);
			break;
/*P1010633 end */
		default:
			/*
			RC_INVALID_TYPE, RC_DSM_ERR, 
			*/
			sv_errno = repli_status_arg.rc;
			snprintf(err_string, sizeof(err_string),
				"%d,%d", sv_errno, 
				(FILEID + __LINE__));
			fprintf(stderr, 
				"KALVxxxx-E hvrrepli: Error occurred. errcode=%s\n" ,
				err_string);
//			hsd_mirror_cmd_emsg(
//				CMD_NAME_HSDMIRROR,
//				HSDRVL_MSGID_MIRROR_MID2908,
//				HSDRVL_MSGSTR_MIRROR_MID2908,
//				HSDRVL_CMD_MSG_PUT_STDERR,
//				HSDRVL_CMD_MSG_SYSLOG_PUT_YES,
//				LOG_ERR, err_string);
			rc = pdev_free(head_disk);
			close(fd);
			return (-1);
			break;
		}
		
/*P1021527 delete*/
		new_disk->vol_num = repli_status_arg.vol_num;
		
		/* host名、エイリアス名を取得する */
/*P1010675 begin*/
		for (j = 0; j < HVR_MAX_HOSTS; j++) {
			printed_rpl_info[j] = 0;
		}
		last_id = 0;
		pair_id = 0;
		/* ボリュームが接続されているホスト、および擬似デバイスの情報を設定する */
		for (j = 0; j < HVR_MAX_HOSTS; j++) {
			if (repli_status_arg.vol_info[j].host_name[0] != '\0') {
				if (repli_status_arg.vol_info[j].alias_name[0] != '\0') {
					/* 擬似デバイスを構成するVOLのエイリアスをリストに設定 */
					strncpy(new_disk->dev_info[j].real_dev,
						repli_status_arg.vol_info[j].alias_name,
						HVR_MAX_ALIASNAME);
				} else {
					/* エイリアスが未設定の場合、N/Aを設定 */
					strncpy(new_disk->dev_info[j].real_dev,
						H_STR_NA, NA_SIZE);
				}
				
				/* 擬似デバイスを構成するVOLのreal_dev_statusを取得する */
				rc = get_vol_statusname_by_code(
					repli_status_arg.vol_info[j].real_dev_status,
					new_disk->dev_info[j].real_status);
				
				/* group idをリストに設定 */
				new_disk->dev_info[j].group_id =
				   repli_status_arg.vol_info[j].rpl_id;
				
				/*! 4ホスト構成サポート時は修正が必要 */
				pair_id = (repli_status_arg.vol_info[j].rpl_id + 1) % HVR_RPL_MAX_DEV;
				
				for (k = 0; k < HVR_MAX_HOSTS; k++) {
					/* VOLが接続するホスト名と一致するrplの情報を設定 */
					/*! VOLのホスト名が設定されているため、
					 *  一致するrpl情報は必ず存在する
					 */
					rc = strncmp(repli_status_arg.vol_info[j].host_name,
						     repli_status_arg.rpl_info[k].host_name,
						     HVR_MAX_HOSTNAME);
					if (rc == 0) {
						/* host名をリストに設定 */
						strncpy(new_disk->dev_info[j].host_name,
							repli_status_arg.rpl_info[k].host_name,
							HVR_MAX_HOSTNAME);
						
						/* activityをリストに設定 */
						rc = get_repli_activityname_by_code(
							repli_status_arg.rpl_info[k].activity,
							new_disk->dev_info[j].activity);
						printed_rpl_info[k] = 1;
					}
				}
				last_id = j;
			}
		}
		/* 擬似デバイスが構成されボリュームは追加されていない
		 * ホスト、および擬似デバイスの情報を設定する
		 */
		for (j = 0; j < HVR_MAX_HOSTS; j++) {
			
			/* 擬似デバイスの情報のみを表示する */
			if ((printed_rpl_info[j] == 0) &&
			    (repli_status_arg.rpl_info[j].host_name[0] != '\0')) {
				/* host名をリストに設定 */
				strncpy(new_disk->dev_info[last_id + 1].host_name,
					repli_status_arg.rpl_info[j].host_name,
					HVR_MAX_HOSTNAME);
				/* activityをリストに設定 */
				rc = get_repli_activityname_by_code(
					repli_status_arg.rpl_info[j].activity,
					new_disk->dev_info[last_id + 1].activity);

				/* ボリューム情報は取得できない
				 * ケースのため、"-"を設定
				 */				/*P1010692*/
				strncpy(new_disk->dev_info[last_id + 1].real_dev,
					H_STR_HYPHEN, 		/*P1010692*/
					HVR_MAX_ALIASNAME);	/*P1010692*/

				strncpy(new_disk->dev_info[last_id + 1].real_status, 
					H_STR_HYPHEN, 		/*P1010692*/
					STATUS_SIZE);		/*P1010692*/

				/* group idをリストに設定 */
				/*! 4ホスト構成サポート時は修正が必要 */
				new_disk->dev_info[last_id + 1].group_id = pair_id;
				last_id = last_id + 1;
			}
		}
/*P1010675 end*/
		
		/* 擬似デバイスの活動状態を取得する */
		rc = get_repli_statusname_by_code(
			repli_status_arg.rpl_status, 
			new_disk->rpl_status);
		
		/* 擬似デバイス名、擬似デバイスのactivity、status、
		 * 擬似デバイスを構成するVOLの名前の最大長を取得する
		 */
//		tmp_st_code = get_repli_statuscode_by_name(
//					new_disk->rpl_status);
//		tmp_act_code = get_repli_activitycode_by_name(
//					new_disk->activity);

		/* -s指定も-a指定もない場合は最大長を取得する
		 * -s指定か-a指定がある場合、または両方の指定が
		 * ある場合は、指定された内容と取得した内容が
		 * 一致するときのみ最大長を取得する
		 */
//		if ((((flag & S_MASK) != S_MASK) &&
//				((flag & A_MASK) != A_MASK)) ||
//			(((flag & S_MASK) == S_MASK) &&
//				((flag & A_MASK) == A_MASK) &&
//				(st_code == tmp_st_code) &&
//				(act_code == tmp_act_code)) ||
//			(((flag & S_MASK) == S_MASK) &&
//				((flag & A_MASK) != A_MASK) &&
//				(st_code == tmp_st_code)) ||
//			(((flag & S_MASK) != S_MASK) &&
//				((flag & A_MASK) == A_MASK) &&
//				(act_code == tmp_act_code))) {
//			
			len = strlen(new_disk->rpl_dev);
			if (len > max_len.rpl_dev) {
				max_len.rpl_dev = len;
			}
			
			len = strlen(new_disk->rpl_status);
			if (len > max_len.rpl_status) {
				max_len.rpl_status = len;
			}
			
			for (j = 0; j < HVR_MAX_HOSTS; j++) {
				if (new_disk->dev_info[j].host_name[0] != '\0') {
					len = strlen(new_disk->dev_info[j].activity);
					if (len > max_len.activity) {
						max_len.activity = len;
					}
					
					len = strlen(new_disk->dev_info[j].host_name);
					if (len > max_len.host) {
						max_len.host = len;
					}
					
					len = strlen(new_disk->dev_info[j].real_dev);
					if (len > max_len.real_dev) {
						max_len.real_dev = len;
					}
					
					len = strlen(new_disk->dev_info[j].real_status);
					if (len > max_len.real_status) {
						max_len.real_status = len;
					}
				}
			}
//		}

		/* 擬似デバイスに属するVOLの個数分のreal_dev_statusを
		 * 取得する
		 * VOLの個数はVOLのレプリ情報の有効エントリ数を使う
		 */
//		vol_count = 0;
//		if (new_disk->real_dev[0][0] == '\0') {
//			vol_count = 1;
//		}
//			
//		for (j = 0; j < repli_status_arg.vol_num; j++) {
//			rc = get_vol_statusname_by_code(
//				repli_status_arg.vol_info[j].real_dev_status,
//				new_disk->real_status[vol_count]);
//			vol_count++;
//		}

		/* cfg_on_replica動作制御オプションでON指定があり、
		 * レプリ構成時に障害によりVOLを認識できなかった場合、
		 * listオペレーションの表示用の文字列として、rev_dev[0]では
		 * sdR1(unknown)、rev_dev[1]ではsdR2(unknown)を作成する。
		 */
//		if (strncmp(new_disk->real_dev[0],
//		     HVR_RPL_VOLNAME1,
//		     HVR_RPL_VOLNAME_LEN + 1) == 0) {
//			snprintf(new_disk->real_dev[0],
//			    HVR_MAX_ALIASNAME, "%s%s", 
//			    HVR_RPL_VOLNAME1,
//			    HVR_RPL_UNKNOWN);
//		}
//
//		if (strncmp(new_disk->real_dev[1], 
//		     HVR_RPL_VOLNAME1,
//		     HVR_RPL_VOLNAME_LEN + 1) == 0) {
//			snprintf(new_disk->real_dev[1],
//			    HVR_MAX_ALIASNAME, "%s%s",
//			    HVR_RPL_VOLNAME2,
//			    HVR_RPL_UNKNOWN);
//		}
//
//		/* rootfs向けレプリの表示用パーティション名を格納 */
//		new_disk->rpl_mng_offset = 
//			repli_status_arg.rpl_mng_offset;
//		new_disk->part_number = 
//			repli_status_arg.part_number;
//

/*P1021527 begin*/
		/* group_id(rpl_id)の昇順でソートする */
		rlist_array2 = &(new_disk->dev_info[0]);
		qsort(rlist_array2, HVR_MAX_HOSTS,
			sizeof(struct hvr_rpl_dev_info),
			hvr_cmd_group_id_cmp);
/*P1021527 end*/

/*P1010138 begin*/
		/* -Aオプションが指定されている場合、詳細情報を格納する。 */
		if ((flag & LA_MASK) == LA_MASK) {
//			/* capacity、diff_size_valid、diff_sizeを格納する。 */
//			new_disk->capacity  = repli_status_arg.capacity;
//			new_disk->diff_size = repli_status_arg.diff_size;
//			new_disk->diff_size_valid =
//			    repli_status_arg.diff_size_valid;
			
			/* 動作制御オプションの値を文字列に変換する。 */
			conv_option_to_string(&repli_status_arg, new_disk);
		}
/*P1010138 end*/
		new_disk = new_disk->next;
	}

	/* listオペレーションに指定されたオプションに応じて、
	 * 取得したレプリ情報から必要な情報を抜き出し、
	 * デバイス名順にソートして表示する。
	 */
	if ((flag & LA_MASK) != LA_MASK) {
		rc = print_pdev(flag, max_len.rpl_dev,
			max_len.activity, max_len.rpl_status,
			max_len.host, max_len.real_dev,
			max_len.real_status, head_disk);
	} else {
		/* -Aオプションが指定されている場合は、
		 * 詳細な情報を表示する。
		 */
		rc = print_pdev_detail(flag, max_len.rpl_dev,	/*P1010138*/
			head_disk);				/*P1010138*/
	}

	/* 確保した領域の解放 */
	rc = pdev_free(head_disk);
	close(fd);
	return (rc);
}

/*# *******************************************************************
print_pdev関数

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
 擬似デバイスのレプリ情報を表示する

**********************************************************************/
int print_pdev(
	int flag,		/* i : オプション判定用フラグ */
	int max_repli_len,	/* i : 擬似デバイス名の最大表示領域 */
	int max_act_len,	/* i : 擬似デバイスのactivityの最大表示領域 */
	int max_repli_st_len,	/* i : 擬似デバイスのstatusの最大表示領域 */
	int max_host_len,	/* i : 擬似デバイスのhostの最大表示領域 */
	int max_real_len,	/* i : 擬似デバイス名の最大表示領域 */
	int max_real_dev_st_len,/* i : 擬似デバイスのstatusの最大表示領域 */
	rpl_pdev_t *head_disk)	/* i : 表示情報を格納している構造体のチェーンの先頭 */
{
	int	i;		/* ループ用カウンタ */
	int	len;		/* 表示領域の長さの判定用 */
	int	rc;		/* print_repli()の返り値 */
//	int	tmp_st_code;	/* statusのコード番号用 */
//	int	tmp_act_code;	/* activityのコード番号用 */
	rpl_pdev_t *cur_disk;	/* 表示情報を格納している構造体の
				 * チェーンをたどる
				 */


	rc = 0;

	/* ヘッダの表示 */
	if ((flag & LH_MASK) == LH_MASK) {
		/* ヘッダ文字列が値の最大長より長い場合、最大長を更新 */
		/* rpl_dev */
		len = strlen(H_RPL_PDEV);
		if (len > max_repli_len) {
			max_repli_len = len;
		}
		printf("%s ", H_RPL_PDEV);
		for (i = max_repli_len - len; i > 0; i--) {
			putchar(' ');
		}
		
		/* activity */
		len = strlen(H_ACTIVITY);
		if (len > max_act_len) {
			max_act_len = len;
		}
		printf("%s ", H_ACTIVITY);
		for (i = max_act_len - len; i > 0; i--) {
			putchar(' ');
		}
		
		/* rpl_status */
		len = strlen(H_RPL_ST);
		if (len > max_repli_st_len) {
			max_repli_st_len = len;
		}
		printf("%s ", H_RPL_ST);
		for (i = max_repli_st_len - len; i > 0; i--) {
			putchar(' ');
		}
		
		/* host */
		len = strlen(H_HOST);
		if (len > max_host_len) {
			max_host_len = len;
		}
		printf("%s ", H_HOST);
		for (i = max_host_len - len; i > 0; i--) {
			putchar(' ');
		}
		
		/* real_dev */
		len = strlen(H_REAL_DEV);
		if (len > max_real_len) {
			max_real_len = len;
		}
		printf("%s ", H_REAL_DEV);
		for (i = max_real_len - len; i > 0; i--) {
			putchar(' ');
		}
		
		/* real_dev_status */
		len = strlen(H_REAL_DEV_ST);
		if (len > max_real_dev_st_len) {
			max_real_dev_st_len = len;
		}
		printf("%s ", H_REAL_DEV_ST);
		for (i = max_real_dev_st_len - len; i > 0; i--) {
			putchar(' ');
		}
		
		/* group_id */
		printf("%s\n", H_GROUP_ID);
	}

	/* 指定されたオプションに一致する擬似デバイスの情報を表示 */
//	if ((flag & S_MASK) == S_MASK) {
//		if ((flag & A_MASK) == A_MASK) {
//			for (cur_disk = head_disk; cur_disk != NULL;
//				cur_disk = cur_disk->next) {
//				tmp_st_code = get_repli_statuscode_by_name(
//					cur_disk->rpl_status);
//				tmp_act_code = 
//					get_repli_activitycode_by_name(
//					cur_disk->activity);
//				if ((tmp_st_code == st_code) &&
//					(tmp_act_code == act_code)) {
//					/* 擬似デバイスの情報を表示する */
//					rc = print_repli(cur_disk,
//						max_repli_len, max_act_len,
//						max_repli_st_len, max_host_len,
//						max_real_len, max_real_dev_st_len);
//				} else {
//					continue;
//				}
//			}
//		} else {
//			for (cur_disk = head_disk; cur_disk != NULL;
//				cur_disk = cur_disk->next) {
//				tmp_st_code = get_repli_statuscode_by_name(
//					cur_disk->rpl_status);
//				if (tmp_st_code == st_code) {
//					/* 擬似デバイスの情報を表示する */
//					rc = print_repli(cur_disk,
//						max_repli_len, max_act_len,
//						max_repli_st_len, max_host_len,
//						max_real_len, max_real_dev_st_len);
//				} else {
//					continue;
//				}
//			}
//		}
//	} else {
//		if ((flag & A_MASK) == A_MASK) {
//			for (cur_disk = head_disk; cur_disk != NULL;
//				cur_disk = cur_disk->next) {
//				tmp_act_code = 
//					get_repli_activitycode_by_name(
//					cur_disk->activity);
//				if (tmp_act_code == act_code) {
//					/* 擬似デバイスの情報を表示する */
//					rc = print_repli(cur_disk,
//						max_repli_len, max_act_len,
//						max_repli_st_len, max_host_len,
//						max_real_len, max_real_dev_st_len);
//				} else {
//					continue;
//				}
//			}
//		} else {
			for (cur_disk = head_disk; cur_disk != NULL;
				cur_disk = cur_disk->next) {
				/* 擬似デバイスの情報を表示する */
				rc = print_repli(cur_disk,
					max_repli_len, max_act_len,
					max_repli_st_len, max_host_len,
					max_real_len, max_real_dev_st_len);
			}
//		}
//	}

	return (rc);
}

/*# *******************************************************************
print_repli関数

返り値
0:		正常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 擬似デバイスの情報を表示する。

**********************************************************************/
int print_repli(
	rpl_pdev_t *cur_disk,	/* i : 表示情報を格納している構造体 */
	int max_repli_len,	/* i : 擬似デバイス名の最大表示領域 */
	int max_act_len,	/* i : 擬似デバイスのactivityの最大表示領域 */
	int max_repli_st_len,	/* i : 擬似デバイスのstatusの最大表示領域 */
	int max_host_len,	/* i : 擬似デバイスのhostの最大表示領域 */
	int max_real_len,	/* i : VOLのデバイス名の最大表示領域 */
	int max_real_dev_st_len)
{
	int	i;		/* ループ用カウンタ */
	int	j;		/* ループ用カウンタ */
	int	len;		/* 文字列長格納用 */


	/* 擬似デバイスを構成するVOLの情報出力 */
	for (i = 0; i < HVR_MAX_HOSTS; i++) {				/*P1010519*/
		if (cur_disk->dev_info[i].activity[0] == '\0') {	/*P1010519*/
			continue;					/*P1010519*/
		}							/*P1010519*/
		/* rpl_devの出力 */
		printf("%s ", cur_disk->rpl_dev);
		len = strlen(cur_disk->rpl_dev);
		for (j = max_repli_len - len; j > 0; j--) {
			putchar(' ');
		}
		
		/* activityの出力 */
		printf("%s ", cur_disk->dev_info[i].activity);
		len = strlen(cur_disk->dev_info[i].activity);
		for (j = max_act_len - len; j > 0; j--) {
			putchar(' ');
		}
		
		/* rpl_statusの出力 */
		printf("%s ", cur_disk->rpl_status);
		len = strlen(cur_disk->rpl_status);
		for (j = max_repli_st_len - len; j > 0; j--) {
			putchar(' ');
		}
		
		/* hostの出力 */
		printf("%s ", cur_disk->dev_info[i].host_name);
		len = strlen(cur_disk->dev_info[i].host_name);
		for (j = max_host_len - len; j > 0; j--) {
			putchar(' ');
		}
		
		/* real_devの出力 */
		printf("%s ", cur_disk->dev_info[i].real_dev);
		len = strlen(cur_disk->dev_info[i].real_dev);
		for (j = max_real_len - len; j > 0; j--) {
			putchar(' ');
		}
		
		/* real_dev_statusの出力 */
		printf("%s ", cur_disk->dev_info[i].real_status);
		len = strlen(cur_disk->dev_info[i].real_status);
		for (j = max_real_dev_st_len - len; j > 0; j--) {
			putchar(' ');
		}
		
		/* group_idの出力 */
		printf("%d\n", cur_disk->dev_info[i].group_id);
	}
	
	return (0);
}

/*# *******************************************************************
get_repli_statuscode_by_name関数

返り値
 ST_RSTALE:	正常終了(stringが"stale"の場合)
 ST_RSYNC:	正常終了(stringが"sync"の場合)
 ST_RSYNCING:	正常終了(stringが"syncing"の場合)
 -1:		異常終了(stringが上記以外の場合)

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 レプリケーション用擬似デバイスの状態の文字列からstatusのcodeを取得する。

**********************************************************************/
int get_repli_statuscode_by_name(
	char *string)	/* i : 擬似デバイスのstatusを表す文字列 */
{
	int	rc;
	
	rc = strncmp(string, HVR_STR_STALE, STATUS_SIZE);
	if (rc == 0) {
		return ST_RSTALE;
	}
	rc = strncmp(string, HVR_STR_SYNC, STATUS_SIZE);
	if (rc == 0) {
		return ST_RSYNC;
	}
	rc = strncmp(string, HVR_STR_SYNCING, STATUS_SIZE);
	if (rc == 0) {
		return ST_RSYNCING;
	}
	
	return (-1);
}

/*# *******************************************************************
get_repli_statusname_by_code関数

返り値
0:		正常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 コード番号から擬似デバイスの状態の文字列を取得する。

**********************************************************************/
int get_repli_statusname_by_code(
	int code,	/* i : statusのコード番号 */
	char *string)	/* i : 擬似デバイスのstatusを表す文字列 */
{
	if (code == ST_RSTALE) {
		strncpy(string, HVR_STR_STALE, STATUS_SIZE);
		return (0);
	} else if (code == ST_RSYNC) {
		strncpy(string, HVR_STR_SYNC, STATUS_SIZE);
		return (0);
	} else if (code == ST_RSYNCING) {
		strncpy(string, HVR_STR_SYNCING, STATUS_SIZE);
		return (0);
	} else {
		strncpy(string, H_STR_NA, STATUS_SIZE);
		return (0);
	}
	
	return (0);
}

/*# *******************************************************************
get_repli_activitycode_by_name関数

返り値
ST_OFFLINE:		正常終了(stringが"offline"の場合)
ST_ONLINE_PRIMARY:	正常終了(stringが"online-primary"の場合)
ST_ONLINE_SECONDARY:	正常終了(stringが"online-secondary"の場合)
ST_ONLINE_STANDBY:	正常終了(stringが"online-standby"の場合)
ST_ONLINE_DISABLE:	正常終了(stringが"online-disable"の場合)
-1:			異常終了(stringが上記以外の場合)

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 擬似デバイスの状態の文字列からstatusのcodeを取得する。

**********************************************************************/
int get_repli_activitycode_by_name(
	char *string)	/* i : 擬似デバイスのactivityを表す文字列 */
{
	int	rc;
	
	rc = strncmp(string, HVR_STR_OFFLINE, ACT_SIZE);
	if (rc == 0) {
		return ST_OFFLINE;
	}
	rc = strncmp(string, HVR_STR_ONLINE_PRIMARY, ACT_SIZE);
	if (rc == 0) {
		return ST_ONLINE_PRIMARY;
	}
	rc = strncmp(string, HVR_STR_ONLINE_SECONDARY, ACT_SIZE);
	if (rc == 0) {
		return ST_ONLINE_SECONDARY;
	}
	rc = strncmp(string, HVR_STR_ONLINE_STANDBY, ACT_SIZE);
	if (rc == 0) {
		return ST_ONLINE_STANDBY;
	}
	rc = strncmp(string, HVR_STR_ONLINE_DISABLE, ACT_SIZE);
	if (rc == 0) {
		return ST_ONLINE_DISABLE;
	}
	
	return (-1);
}

/*# *******************************************************************
get_repli_activityname_by_code関数

返り値
0:		正常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 コード番号から擬似デバイスのactivityの文字列を取得する。

**********************************************************************/
int get_repli_activityname_by_code(
	int code,	/* i : 擬似デバイスのactivityのコード番号 */
	char *string)	/* o : 擬似デバイスのactivityを表す文字列 */
{
	if (code == ST_OFFLINE) {
		strncpy(string, HVR_STR_OFFLINE, ACT_SIZE);
		return (0);
	} else if (code == ST_ONLINE_PRIMARY) {
		strncpy(string, HVR_STR_ONLINE_PRIMARY, ACT_SIZE);
		return (0);
	} else if (code == ST_ONLINE_SECONDARY) {
		strncpy(string, HVR_STR_ONLINE_SECONDARY, ACT_SIZE);
		return (0);
	} else if (code == ST_ONLINE_STANDBY) {
		strncpy(string, HVR_STR_ONLINE_STANDBY, ACT_SIZE);
		return (0);
	} else if (code == ST_ONLINE_DISABLE) {
		strncpy(string, HVR_STR_ONLINE_DISABLE, ACT_SIZE);
		return (0);
	} else {
		strncpy(string, H_STR_NA, ACT_SIZE);
		return (0);
	}
	
	return (0);
}

/*# *******************************************************************
get_vol_statuscode_by_name関数

返り値
ST_DISABLE:	正常終了(stringが"disable"の場合)
ST_FREE:	正常終了(stringが"free"の場合)
ST_SYNC:	正常終了(stringが"sync"の場合)
ST_STALE:	正常終了(stringが"stale"の場合)
-1:		異常終了(stringが上記以外の場合)

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 VOLのstatusを表す文字列からコード番号を取得する。

**********************************************************************/
int get_vol_statuscode_by_name(
	char *string)	/* i : VOLのstatusを表す文字列 */
{
	int	rc;
	
	rc = strncmp(string, HVR_STR_DISABLE, STATUS_SIZE);
	if (rc == 0) {
		return ST_DISABLE;
	}
	rc = strncmp(string, HVR_STR_FREE, STATUS_SIZE);
	if (rc == 0) {
		return ST_FREE;
	}
	rc = strncmp(string, HVR_STR_SYNC, STATUS_SIZE);
	if (rc == 0) {
		return ST_SYNC;
	}
	rc = strncmp(string, HVR_STR_STALE, STATUS_SIZE);
	if (rc == 0) {
		return ST_STALE;
	}
	
	return (-1);
}

/*# *******************************************************************
get_vol_statusname_by_code関数

返り値
0:		正常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 コード番号から実VOLのstatusの文字列を取得する。

**********************************************************************/
int get_vol_statusname_by_code(
	int status_code,	/* i : VOLのstatusのコード番号 */
	char *string)		/* o : VOLのstatusを表す文字列 */
{
	if (status_code == ST_DISABLE) {
		strncpy(string, HVR_STR_DISABLE, STATUS_SIZE);
		return (0);
	} else if (status_code == ST_FREE) {
		strncpy(string, HVR_STR_FREE, STATUS_SIZE);
		return (0);
	} else if (status_code == ST_SYNC) {
		strncpy(string, HVR_STR_SYNC, STATUS_SIZE);
		return (0);
	} else if (status_code == ST_STALE) {
		strncpy(string, HVR_STR_STALE, STATUS_SIZE);
		return (0);
	} else {
		strncpy(string, H_STR_NA, STATUS_SIZE);
		return (0);
	}
	
	return (0);
}


/*# *******************************************************************
pdev_list関数内で確保する領域の解放処理

返り値
0:		正常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 rpl_pdev_t型構造体からなるリスト用領域を開放する。

**********************************************************************/
int pdev_free(
	rpl_pdev_t *head_disk)	/* i : 解放する領域の先頭リスト */
{
	rpl_pdev_t	*new_disk;

	while (head_disk != NULL) {
		new_disk = head_disk;
		head_disk = new_disk->next;
		free(new_disk);
	}

	return (0);
}
/*P1010138 begin*/
/*# ********************************************************************
動作制御オプションの値を文字列に変換する。

返り値
 0:		成功

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し。

***********************************************************************/
int conv_option_to_string(
	struct hvr_repli_status_arg *status_arg,
				/* i  : ミラーの状態を格納した構造体アドレス */
	rpl_pdev_t *new_disk)	/* i  : 表示情報を格納している構造体の
				 *      先頭アドレス
				 */
{


	/*! ****************************************************/
	/* 動作制御オプションの項目に応じて文字列に変換する。  */
	/*! ****************************************************/
	/* -r指定で入力エラーの場合、各項目にN/Aを格納する。*/
	if (status_arg->rc == RC_EIO) {
		strncpy(new_disk->diff_sync, 
			H_STR_NA,
			H_MAX_OPT_VALUE_LEN);
		strncpy(new_disk->self_recv, 
			H_STR_NA,
			H_MAX_OPT_VALUE_LEN);
		strncpy(new_disk->auto_online, 
			H_STR_NA,
			H_MAX_OPT_VALUE_LEN);
		strncpy(new_disk->cfg_on_replica, 
			H_STR_NA,
			H_MAX_OPT_VALUE_LEN);
		strncpy(new_disk->self_recv_sz, 
			H_STR_NA,
			H_MAX_OPT_VALUE_LEN);
		strncpy(new_disk->diff_thold, 
			H_STR_NA,
			H_MAX_OPT_VALUE_LEN);
		return (0);
	}

	/* sync, stale以外は、各項目に"-"を格納する。*/
	if ((status_arg->vol_info[0].real_dev_status != ST_SYNC) &&
	    (status_arg->vol_info[0].real_dev_status != ST_STALE)) {
		strncpy(new_disk->diff_sync, 
			H_STR_HYPHEN,
			H_MAX_OPT_VALUE_LEN);
		strncpy(new_disk->self_recv, 
			H_STR_HYPHEN,
			H_MAX_OPT_VALUE_LEN);
		strncpy(new_disk->auto_online, 
			H_STR_HYPHEN,
			H_MAX_OPT_VALUE_LEN);
		strncpy(new_disk->cfg_on_replica, 
			H_STR_HYPHEN,
			H_MAX_OPT_VALUE_LEN);
		strncpy(new_disk->self_recv_sz, 
			H_STR_HYPHEN,
			H_MAX_OPT_VALUE_LEN);
		strncpy(new_disk->diff_thold, 
			H_STR_HYPHEN,
			H_MAX_OPT_VALUE_LEN);
		return (0);
	}

	/* diff_syncメンバの値をoff/onに変換する。 */
	/*! 0または1以外の値が返された場合、N/Aに変換する。 */
	if (status_arg->diff_sync == HVR_REPLI_CONTROL_OPT_OFF) {
		strncpy(new_disk->diff_sync, 
			H_STR_OFF,
			H_MAX_OPT_VALUE_LEN);
		
	} else if (status_arg->diff_sync == HVR_REPLI_CONTROL_OPT_ON) {
		strncpy(new_disk->diff_sync, 
			H_STR_ON,
			H_MAX_OPT_VALUE_LEN);
		
	} else {
		strncpy(new_disk->diff_sync, 
			H_STR_NA,
			H_MAX_OPT_VALUE_LEN);
	}

	/* 01-01ではdiff_syncメンバのみ表示するため、
	 * 以降の変換は行わない。
	 */
//	/* diff_tholdメンバの値を10進文字列に変換する。 */
//	snprintf(new_disk->diff_thold, H_MAX_OPT_VALUE_LEN,
//		 "%d%%", status_arg->diff_thold);
//
//	/* self_recvメンバの値をoff/onに変換する。 */
//	/*! 0または1以外の値が返された場合、N/Aに変換する。 */
//	if (status_arg->self_recv == HVR_REPLI_CONTROL_OPT_OFF) {
//		strncpy(new_disk->self_recv, H_STR_OFF,
//		    H_MAX_OPT_VALUE_LEN);
//		
//	} else if (status_arg->self_recv == HVR_REPLI_CONTROL_OPT_ON) {
//		strncpy(new_disk->self_recv, H_STR_ON,
//		    H_MAX_OPT_VALUE_LEN);
//		
//	} else {
//		strncpy(new_disk->self_recv, H_STR_NA,
//		    H_MAX_OPT_VALUE_LEN);
//		
//	}
//
//	/* self_recv_szメンバの値を10進文字列に変換する。 */
//	snprintf(new_disk->self_recv_sz, H_MAX_OPT_VALUE_LEN,
//		 "%dMB", status_arg->self_recv_sz);
//
//	/* auto_onlineメンバの値をoff/onに変換する。 */
//	/*! 0または1以外の値が返された場合、N/Aに変換する。 */
//	if (status_arg->auto_online == HVR_REPLI_CONTROL_OPT_OFF) {
//		strncpy(new_disk->auto_online, H_STR_OFF,
//		    H_MAX_OPT_VALUE_LEN);
//		
//	} else if (status_arg->auto_online == HVR_REPLI_CONTROL_OPT_ON) {
//		strncpy(new_disk->auto_online, H_STR_ON,
//		    H_MAX_OPT_VALUE_LEN);
//		
//	} else {
//		strncpy(new_disk->auto_online, H_STR_NA,
//		    H_MAX_OPT_VALUE_LEN);
//	}
//
 //	/* cfg_on_replicaメンバの値をoff/onに変換する。 */
//	/*! 0または1以外の値が返された場合、N/Aに変換する。 */
//	if (status_arg->cfg_on_replica == HVR_REPLI_CONTROL_OPT_OFF) {
//		strncpy(new_disk->cfg_on_replica, H_STR_OFF,
//		    H_MAX_OPT_VALUE_LEN);
//		
//	} else if (status_arg->cfg_on_replica == HVR_REPLI_CONTROL_OPT_ON) {
//		strncpy(new_disk->cfg_on_replica, H_STR_ON,
//		    H_MAX_OPT_VALUE_LEN);
//
//	} else {
//		strncpy(new_disk->cfg_on_replica, H_STR_NA,
//		     H_MAX_OPT_VALUE_LEN);
//	}
	
	return (0);
}
/*# *******************************************************************
レプリケーション用擬似デバイスの詳細情報を表示する。

返り値
 0:	正常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 -Aオプションを指定してlistオペレーションを実行した場合に呼び出される。

**********************************************************************/
int print_pdev_detail(
	int flag,		/* i :  オプション判定用フラグ */
	int max_devname_len,    /* i :  デバイス名の最大長     */
	rpl_pdev_t *head_disk)	/* i :  表示情報を格納している
				 * 	構造体のチェーンの先頭
				 */
{
	int	i;		/*! ループ用カウンタ           */
	int	j;		/*! ループ用カウンタ           */
	int	len;		/*! 文字列長格納用             */
	rpl_pdev_t	*cur_disk;
	char	opt_string[H_MAX_OPT_SENTENCE_LEN];


	/* 内部変数の初期化 */
	i   = 0;
	j   = 0;
	len = 0;

	/*! ****************************************************/
	/* レプリケーション用擬似デバイスの詳細情報を表示する。*/
	/*! ****************************************************/
	for (cur_disk = head_disk; cur_disk != NULL;
		cur_disk = cur_disk->next) {
		
		if ((flag & LL_MASK) != LL_MASK) {
			/* レプリケーション用擬似デバイスのデバイス名を
			 * 表示する。
			 */
			printf("%s\n", cur_disk->rpl_dev);
		} else {
			/* VOLのエイリアスを表示する。 */
			printf("%s\n", cur_disk->real_dev_key);
			
			/* VOLが構成するレプリケーション用擬似デバイスの
			 * デバイス名を表示する。
			 */
			HVR_PUT_SPACE(i, max_devname_len);
			len = strlen(H_RPL_PDEV);
			printf("%s ", H_RPL_PDEV);
			
			HVR_PUT_SPACE(i, H_MAX_OPT_SENTENCE_LEN - len);
			printf("%s ", H_STR_COLON);
			if (cur_disk->rpl_dev[0] != '\0') {
				printf("%s\n", cur_disk->rpl_dev);
			} else {
				printf("%s\n", H_STR_HYPHEN);
			}
		}
		
		/* レプリケーション用擬似デバイスの
		 * activityを表示する。
		 */
		HVR_PUT_SPACE(i, max_devname_len);
		len = strlen(H_ACTIVITY);
		printf("%s ", H_ACTIVITY);
		
		HVR_PUT_SPACE(i, H_MAX_OPT_SENTENCE_LEN - len);
		printf("%s ", H_STR_COLON);
		printf("%s\n", cur_disk->activity);
		
		/* レプリケーション用擬似デバイスの
		 * 状態を表示する。
		 */
		HVR_PUT_SPACE(i, max_devname_len);
		len = strlen(H_RPL_ST);
		printf("%s ", H_RPL_ST);
		
		HVR_PUT_SPACE(i, H_MAX_OPT_SENTENCE_LEN - len);
		printf("%s ", H_STR_COLON);
		printf("%s\n", cur_disk->rpl_status);
		
		/* レプリケーションを構成するVOLのエイリアスと
		 * 状態を表示する。
		 */
		for (j = 0; j < HVR_RPL_MAX_DEV; j++) {
			
			/* real_devの表示 */
			HVR_PUT_SPACE(i, max_devname_len);
			snprintf(opt_string, sizeof(opt_string),
				 "real_dev[%d]", j + 1);
			len = strlen(opt_string);
			printf("%s ", opt_string);
			
			HVR_PUT_SPACE(i, H_MAX_OPT_SENTENCE_LEN - len);
			printf("%s ", H_STR_COLON);
			
			if (cur_disk->dev_info[j].real_dev[0] != '\0') {
				printf("%s\n", cur_disk->dev_info[j].real_dev);
			} else {
				/*! real_devが空欄の場合は「-」を表示 */
				printf("%s\n", H_STR_HYPHEN);
			}
			
			/* real_dev_statusの表示 */
			HVR_PUT_SPACE(i, max_devname_len);
			snprintf(opt_string, sizeof(opt_string),
				 "real_dev_status[%d]", j + 1);
			len = strlen(opt_string);
			printf("%s ", opt_string);
			
			HVR_PUT_SPACE(i, H_MAX_OPT_SENTENCE_LEN - len);
			printf("%s ", H_STR_COLON);

			if (cur_disk->dev_info[j].real_status[0] != '\0') {
				printf("%s\n", cur_disk->dev_info[j].real_status);
			} else {
				/*! real_statusが空欄の場合は「-」を表示 */
				printf("%s\n", H_STR_HYPHEN);
			}
		}

//		/* difference(差分の割合、差分の量、sdMの容量)を表示する。 */
//		if ((!strncmp(cur_disk->mirror_status, H_STR_HYPHEN, STATUS_SIZE)) ||
//		    (!strncmp(cur_disk->mirror_status, H_STR_NA, STATUS_SIZE))) {
//			HSDRVL_PUT_SPACE(i, max_devname_len);
//			len = strlen(HSDRVL_STR_DIFFERENCE);
//			printf("%s ", HSDRVL_STR_DIFFERENCE);
//			HSDRVL_PUT_SPACE(i, H_MAX_OPT_SENTENCE_LEN - len);
//			printf("%s ", H_STR_COLON);
//			printf("%s\n", cur_disk->mirror_status);
//		} else {
//			hsd_mirror_cmd_print_difference(cur_disk->capacity,
//			    cur_disk->diff_size, cur_disk->diff_size_valid,
//			    max_devname_len, FILEID);
//		}
//		/* mirror_mng_part(rootfs向け管理領域のオフセット)を表示 */
//		HSDRVL_PUT_SPACE(i, max_devname_len);
//		printf("%s ", HSDRVL_SENTENCE_MNG_PART);
//		len = strlen(HSDRVL_SENTENCE_MNG_PART);
//		HSDRVL_PUT_SPACE(i, H_MAX_OPT_SENTENCE_LEN - len);
//		printf("%s ", H_STR_COLON);
//		
//		if (cur_disk->mirror_mng_offset != 0) {
//			/* rootfs向けミラーであればオフセットも合わせて出力する */
//			if (cur_disk->part_number != -1) {
//				if ((flag & LL_MASK) != LL_MASK) {
//					printf("%s%d(%lldMB)\n", cur_disk->mirror_dev,
//						cur_disk->part_number, 
//						cur_disk->mirror_mng_offset);
//			   	} else {
//					printf("%s%d(%lldMB)\n",
//					    cur_disk->real_dev_key,
//					    cur_disk->part_number,
//					    cur_disk->mirror_mng_offset);
//				}
//			} else {
//				printf("%s(%lldMB)\n", 
//					H_STR_HYPHEN,
//					cur_disk->mirror_mng_offset);
//			}
//		} else {
//			printf("%s\n", H_STR_HYPHEN);
//		}
		
		/* 各動作制御オプションの説明、値を表示する。 */
		print_control_option(cur_disk, max_devname_len);
		
		/* 次に表示するデバイスが存在する場合は、改行を挿入する。 */
		if (cur_disk->next != NULL) {
			printf("\n");
		}
	}
	
	return (0);
}
/*# *******************************************************************
レプリケーション用擬似デバイスの動作制御オプションを標準出力に出力する関数

返り値
 0:		成功

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し。

**********************************************************************/
int print_control_option(
	rpl_pdev_t *cur_disk,	/* i : 表示情報を格納している構造体 */
	int max_rpl_dev_len)	/* i : rpl_devの最大長              */
{
	struct hvr_option_db *op_db;
				/*! 動作制御オプションの情報を格納した
				 *  構造体のポインタ
				 */
	int i;			/*! ループ用カウンタ               */
	int len;		/*! 文字列長格納用                 */
	int opt_index;		/*! ループ用カウンタ               */
	int diff_sync_len;	/*! diff_syncの値の長さ格納用      */
	int max_op_value_len;	/*! 動作制御オプションの値の最大長 */
//	int diff_thold_len;	/*! diff_tholdの値の長さ格納用     */
//	int self_recv_len;	/*! self_recvの値の長さ格納用      */
//	int self_recv_sz_len;	/*! self_recv_szの値の長さ格納用   */
//	int auto_online_len;	/*! auto_onlineの値の長さ格納用    */
//	int cfg_on_replica_len;	/*! cfg_on_replicaの値の長さ格納用 */


	/* 内部変数の初期化 */
	i   = 0;
	len = 0;
	opt_index = 0;
	diff_sync_len    = 0;
	max_op_value_len = 0;
//	diff_thold_len   = 0;
//	self_recv_len    = 0;
//	self_recv_sz_len = 0;
//	auto_online_len  = 0;

	/*! ****************************************************/
	/* 動作制御オプションの値の最大長を算出する            */
	/*! ****************************************************/
	diff_sync_len = strlen(cur_disk->diff_sync);
	if (diff_sync_len > max_op_value_len) {
		max_op_value_len = diff_sync_len;
	}
	
	/*! diff_thold */
//	diff_thold_len = strlen(cur_disk->diff_thold);
//	if (diff_thold_len > max_op_value_len) {
//		max_op_value_len = diff_thold_len;
//	}
//	
//	self_recv_len = strlen(cur_disk->self_recv);
//	if (self_recv_len > max_op_value_len) {
//		max_op_value_len = self_recv_len;
//	}
//	
//	/*! self_recv_sz */
//	self_recv_sz_len = strlen(cur_disk->self_recv_sz);
//	if (self_recv_sz_len > max_op_value_len) {
//		max_op_value_len = self_recv_sz_len;
//	}
//	
//	auto_online_len = strlen(cur_disk->auto_online);
//	if (auto_online_len > max_op_value_len) {
//		max_op_value_len = auto_online_len;
//	}
//	
//	cfg_on_replica_len	= strlen(cur_disk->cfg_on_replica);
//	if (cfg_on_replica_len > max_op_value_len) {
//		max_op_value_len = cfg_on_replica_len;
//	}

	/*! ****************************************************/
	/* 動作制御オプションを表示する                        */
	/*! ****************************************************/
	for (opt_index = 0; opt_index < HVR_CONTROL_OPTION_NUM;
	    opt_index++) {
		
		op_db = &option_db[opt_index];
		
		/*! rpl_dev分の半角スペースを表示 */
		HVR_PUT_SPACE(i, max_rpl_dev_len);
		
		/* 動作制御オプションの説明を表示 */
		len = strlen(op_db->option_sentence);
		printf("%s ", op_db->option_sentence);
		
		/*! 説明の最後からコロンまでを半角スペースで表示 */
		HVR_PUT_SPACE(i, H_MAX_OPT_SENTENCE_LEN - len);
		printf("%s ", H_STR_COLON);
		
		/* 動作制御オプションの値を表示 */
		if (opt_index == 0) {
			len = diff_sync_len;
			printf("%s ", cur_disk->diff_sync);
//		} else if (opt_index == 1) {
//			len = diff_thold_len;
//			printf("%s ", cur_disk->diff_thold);
//		} else if (opt_index == 2) {
//			len = self_recv_len;
//			printf("%s ", cur_disk->self_recv);
//		} else if (opt_index == 3) {
//			len = self_recv_sz_len;
//			printf("%s ", cur_disk->self_recv_sz);
//		} else if (opt_index == 4) {
//			len = auto_online_len;
//			printf("%s ", cur_disk->auto_online);
//		} else {
//			len = cfg_on_replica_len;
//			printf("%s ", cur_disk->cfg_on_replica);
		}
		/*! 値の最大長まで半角スペースを表示 */
		HVR_PUT_SPACE(i, max_op_value_len - len);
		
		/* 動作制御オプションの名称を表示 */
		printf("<%s>\n", op_db->option_name);
	}
	return (0);
}
/*P1010138 end*/
