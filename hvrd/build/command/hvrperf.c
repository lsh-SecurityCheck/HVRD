/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/* P1010118 add file */

#include <stdio.h>
#include <stdlib.h>
#include <errno.h>		/*! エラーコード用 */
#include <nl_types.h>		/*! catopen用 */
#include <string.h>		/*! 文字列操作用 */
#include <syslog.h>		/*! 拡張syslog用 */
#include <hsyslog.h>		/*! 拡張syslog用 */
#include <unistd.h>		/*! writeシステムコール用 */
#include <fcntl.h>		/*! openシステムコール用 */
#include <sys/ioctl.h>		/*! ioctlシステムコール用 */
#include <sys/stat.h>		/*! openシステムコール用 */
#include <sys/types.h>		/*! openシステムコール用 */
#include <sys/file.h>		/*! flock用 */
#include <sys/time.h>		/*! sleep用 */
#include <time.h>		/*! time用 */
#include <getopt.h>		/*! getopt用 */
#include <limits.h>
#include <ctype.h>

#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"
#include "hvr_ioctl.h"
#include "hvr_perf.h"


const char copyright[] =
"Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511\n";

const char license[] =
"Licensed Material of Hitachi, Ltd.\n\
Reproduction, use, modification or disclosure otherwise than\n\
permitted in the License Agreement is strictly prohibited.\n";

/* メッセージカタログ記述子はグローバル変数とする。 */
nl_catd 	hvr_cmd_hvr_cd;		/* メッセージカタログ記述子 */

char maxlen_fmt[HVR_PERF_FMT_MAXWIDTH];
char maxlen_fmt1[HVR_PERF_FMT_MAXWIDTH];
char maxlen_fmt2[HVR_PERF_FMT_MAXWIDTH];
char maxlen_fmt3[HVR_PERF_FMT_MAXWIDTH];

int avg_header_len;
int max_header_len;
int min_header_len;

int max_read_ave_iops_hlen;
int max_read_max_iops_hlen;
int max_write_ave_iops_hlen;
int max_write_max_iops_hlen;
int max_read_ave_resp_hlen;
int max_read_min_resp_hlen;
int max_read_max_resp_hlen;
int max_write_ave_resp_hlen;
int max_write_min_resp_hlen;
int max_write_max_resp_hlen;

/* main()とhvr_parse_opt()でioctlを発行するため
 * グローバル変数にする
*/
int control_fd;

#define FILEID  HVR_FILEID_PERF

void usage_perf(void);
int hvr_parse_opt(int argc, char **argv, struct hvr_perf_start_arg *perf_start,
		  int *count, struct hvr_dev_list **devlist,
		  int *device_count, int *device_get_count);
int hvr_check_validity_device(char *str_arg, struct hvr_dev_list **devlist,
		  int *device_count, int *device_get_count);
int hvr_calc_maxwidth(struct hvr_perf_start_arg *perf_start,
		  struct hvr_io_perf *ioperf);
int hvr_calc_perf_range(struct hvr_perf_start_arg *perf_start,
		  struct hvr_io_perf *ioperf);
int hvr_calc_perfentry(struct hvr_perf_entry *perf_entry,
		  unsigned int span);
int hvr_print_header(void);
int hvr_print_perf(char *prname, struct hvr_perf_start_arg *perf_start,
		  struct hvr_io_perf *ioperf);
int hvr_print_perf_get_err(int line_num,
		  struct hvr_perf_get_arg *perf_get_arg,
		  int device_get_count);
int hvr_free_devlist(struct hvr_dev_list *head_disk);
int hvr_check_num_string(char *string);
int hvr_check_comma_separated(char *string, int *out_value_num);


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
void usage_perf(void)
{

	/* hvrperfコマンドの使用方法を
	 * 標準エラー出力(メッセージカタログ使用)に出力する
	 */
	fprintf(stderr,
		"KALVxxxx-I Usage: hvrperf -d device-name[,device-name...] [-r r1,r2,r3] [-s span] [-c count]\n"
		);
	return;
}

/*# ********************************************************************
性能統計情報を採取し表示するコマンド・メイン関数

返り値
 0:		正常終了
 1:		エラー終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
int main(
	int argc,		/* i : 引数の数 */
	char **argv)		/* i : 引数 */
{
	int rc;			/* 返り値 */
	int i;
	int j;
	int count;		/*! 繰り返し回数         */
	uid_t uid;		/*! ユーザID             */
	struct timeval first;	/*! 採取・出力の開始時刻 */
	struct timeval second;	/*! 採取・出力の終了時刻 */
	useconds_t elapsed_usec; /*! 採取・出力の所要時間 */
	int wait_usec;		/*! 次回の採取までの待ち時間           */
	char time_str[25];	/*! 採取・出力の開始時刻文字列(表示用) */
	time_t pr_time;		/*! 採取・出力の開始時刻(表示用）      */
	struct hvr_perf_start_arg perf_start;
	struct hvr_perf_start_arg *perf_start_arg;
				/*! START用構造体        */
	struct hvr_perf_get_arg *perf_get_arg;
	struct hvr_dev_list *devlist;
	struct hvr_dev_list *cur_disk;
	int start_arg_size;
	int get_arg_size;
	int device_count;
	int device_get_count;
	int retcode;
	int errnum;
				/*! 各カラムの最大文字数初期値 */
	int init_max_read_ave_iops_hlen;
	int init_max_read_max_iops_hlen;
	int init_max_write_ave_iops_hlen;
	int init_max_write_max_iops_hlen;
	int init_max_read_ave_resp_hlen;
	int init_max_read_min_resp_hlen;
	int init_max_read_max_resp_hlen;
	int init_max_write_ave_resp_hlen;
	int init_max_write_min_resp_hlen;
	int init_max_write_max_resp_hlen;
	char prname[HVR_MAX_DEVNAME * 2 + 5];
				/*! "hvrXXXX"の形式のデバイス名称 */
				/*todo:ebsのデバイス名にも対応する*/
	char err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字バッファ */

	cur_disk = NULL;
	devlist = NULL;
	perf_start_arg = NULL;
	perf_get_arg = NULL;
	retcode = 0;
	count = 0;
	
	/* カタログファイルをオープンする */
	hvr_cmd_hvr_cd = catopen(HVR_CATALOG, 0);
	
//	/* コマンドラインをsyslogに出力する */
//	rc = hvr_cmd_put_cmdline(argc, argv, hvr_cmd_hvr_cd);
//	if (rc != 0) {
//		retcode = 1;
//		goto out_cd_close;
//	}


	/* ユーザがrootであることを確かめる */
	uid = getuid();
	if (uid != ROOT_UID) {
		/* 実行権限エラー */
		fprintf(stderr,
			"KALVxxxx-E hvrperf: Permission denied.\n");
		retcode = 1;
		goto out_cd_close;
	}

	/*! ******************************************************/
	/* コマンド同時実行抑止                                  */
	/*! ******************************************************/
	/* コマンドの同時実行抑止は、クラスタ内の他のホストで
	 * 実行中のコマンドも含めて判定をする必要がある。
	 * この判定はカーネルドライバ側で実施をするため、
	 * ユーザ空間側(ここ)ではコマンドの同時実行抑止はしない。
	 */
	
	/* デバイスファイル操作用のopen */
	control_fd = open(HVR_DRVCTL_IFDEV_PATH, O_RDONLY);
	if (control_fd == -1) {
		/* オープンに失敗した場合は、失敗要因を示すエラーメッセージ
		 * を出力し、返り値１でコマンドを終了する。
		 */
		errnum = errno;
		switch (errnum) {
		case ENOMEM:
			/*! メモリ不足 */
			fprintf(stderr,
				"KALVxxxx-E hvrperf: Cannot allocate memory. errcode=%d,%d,%d\n",
				errnum, 0, (FILEID + __LINE__));
			break;
			
		case ENOENT:
			/*! /dev/hvrctlが存在しない */
			fprintf(stderr,
				"KALVxxxx-E hvrperf: Hitachi Volume Replication Driver was not loaded.\n");
			break;
			
		default:
			/* open失敗 */
			snprintf(err_string, sizeof(err_string),
				"%d,%d,%d", errnum, __LINE__, FILEID);
			fprintf(stderr,
				"KALVxxxx-E hvrperf: Error occurred. errcode=%s\n",
				err_string);
			break;
		}
		retcode = 1;
		goto out_cd_close;
	}
	
	/* オプションの解析と統計情報採取のための設定情報の構築 */
	rc = hvr_parse_opt(argc, argv, 
			   &perf_start, &count,
			   &devlist, &device_count,
			   &device_get_count);
	
	if (rc != 0) {
		/* devlistはhvr_parse_opt内で確保する */
		retcode = 1;
		goto out_ctl_close;
	}
	
	/* 表示するヘッダの各カラムの最大文字数を
	 * 初期値として設定しておく
	 */
	max_read_ave_iops_hlen  = strlen(H_PERF_AVG);
	max_read_max_iops_hlen  = strlen(H_PERF_MAX);
	max_write_ave_iops_hlen = strlen(H_PERF_AVG);
	max_write_max_iops_hlen = strlen(H_PERF_MAX);
	max_read_ave_resp_hlen  = strlen(H_PERF_AVG);
	max_read_min_resp_hlen  = strlen(H_PERF_MIN);
	max_read_max_resp_hlen  = strlen(H_PERF_MAX);
	max_write_ave_resp_hlen = strlen(H_PERF_AVG);
	max_write_min_resp_hlen = strlen(H_PERF_MIN);
	max_write_max_resp_hlen = strlen(H_PERF_MAX);
	
	/* 各カラムの最大文字数初期値を保存しておく */
	init_max_read_ave_iops_hlen  = max_read_ave_iops_hlen;
	init_max_read_max_iops_hlen  = max_read_max_iops_hlen;
	init_max_write_ave_iops_hlen = max_write_ave_iops_hlen;
	init_max_write_max_iops_hlen = max_write_max_iops_hlen;
	init_max_read_ave_resp_hlen  = max_read_ave_resp_hlen;
	init_max_read_min_resp_hlen  = max_read_min_resp_hlen;
	init_max_read_max_resp_hlen  = max_read_max_resp_hlen;
	init_max_write_ave_resp_hlen = max_write_ave_resp_hlen;
	init_max_write_min_resp_hlen = max_write_min_resp_hlen;
	init_max_write_max_resp_hlen = max_write_max_resp_hlen;
	
	/* START用の構造体を作成する */
	start_arg_size = sizeof(struct hvr_perf_start_arg) +
		(device_count * 
		 sizeof(struct hvr_perf_start_arg_deventry));
	perf_start_arg =
		(struct hvr_perf_start_arg *)malloc(start_arg_size);
	
	if (perf_start_arg == NULL) {
		/*! メモリ不足 */
		fprintf(stderr,
			"KALVxxxx-E hvrperf: Cannot allocate memory. errcode=%d,%d,%d\n",
			ENOMEM, start_arg_size, (FILEID + __LINE__));
		retcode = 1;
		goto out_ctl_close;
	}

	/* 確保したSTART用構造体を初期化する */
	memset(perf_start_arg, 0, start_arg_size);

	/* START用の情報を設定する */
	memcpy(perf_start_arg, &perf_start,
		sizeof(struct hvr_perf_start_arg));
	perf_start_arg->deventry_count = device_count;
	
	/* START用構造体にデバイス名を設定する */
	for (cur_disk = devlist, i = 0; cur_disk != NULL;
	     cur_disk = cur_disk->next, i++) {
		
		strncpy(perf_start_arg->deventry[i].devname,
			cur_disk->devname, HVR_MAX_DEVNAME);
	}
	
	/* 内部矛盾判定 */
	if (i != device_count) {
		snprintf(err_string, sizeof(err_string),
			 "%d,%d", EINVAL, (FILEID + __LINE__));
		fprintf(stderr,
			"KALVxxxx-E hvrperf: Internal error occurred. errcode=%s\n",
			err_string);
		retcode = 1;
		goto out_arg_free;
	}
	
	/* GETコマンド用の構造体を作成する */
	get_arg_size = sizeof(struct hvr_perf_get_arg) +
		(device_get_count * 
		 sizeof(struct hvr_perf_get_arg_deventry));
	
	perf_get_arg = (struct hvr_perf_get_arg *)malloc(get_arg_size);
	
	if (perf_get_arg == NULL) {
		/*! メモリ不足 */
		fprintf(stderr,
			"KALVxxxx-E hvrperf: Cannot allocate memory. errcode=%d,%d,%d\n",
			ENOMEM, get_arg_size, (FILEID + __LINE__));
		retcode = 1;
		goto out_arg_free;
	}
	
	memset(perf_get_arg, 0, get_arg_size);
	
	/* GETコマンド用の情報を設定する */
	perf_get_arg->deventry_count = device_get_count;

	for (cur_disk = devlist, i = 0; cur_disk != NULL;
	     cur_disk = cur_disk->next) {
		/*! レプリケーション擬似デバイスを前提にする */
		for (j = 0; j < HVR_RPL_MAX_DEV; j++) {
			/* 擬似デバイス名、擬似デバイスを構成するVOL名を設定する */
			if (cur_disk->vol_dev[j] != NULL) {
				strncpy(perf_get_arg->deventry[i].devname,
					cur_disk->vol_dev[j]->devname,
					HVR_MAX_DEVNAME);
				
				strncpy(perf_get_arg->deventry[i].rpl_devname,
					cur_disk->devname,
					HVR_MAX_DEVNAME);
				i++;
			}
		}
	}
	
	/* 内部矛盾判定 */
	if (i != device_get_count) {
		snprintf(err_string, sizeof(err_string),
			 "%d,%d", EINVAL, (FILEID + __LINE__));
		fprintf(stderr,
			"KALVxxxx-E hvrperf: Internal error occurred. errcode=%s\n",
			err_string);
		retcode = 1;
		goto out_arg_free;
	}
	
	/*! ****************************************************/
	/* HVR_CTL_IOCTL_CMD_PERF_STARTを実行する              */
	/*! ****************************************************/
	rc = ioctl(control_fd, 
		   HVR_CTL_IOCTL_CMD_PERF_START,
		   perf_start_arg);
	
	if (rc != 0) {
		errnum = errno;
		
		switch (errnum) {
		case EINVAL:
			/*! 内部エラー(引数不正) */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d", errnum, (FILEID + __LINE__));
			fprintf(stderr,
				"KALVxxxx-E hvrperf: Internal error occurred. errcode=%s\n",
				err_string);
			break;
			
		default:
			/*! その他エラー */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d", errnum, __LINE__, FILEID);
			fprintf(stderr,
				"KALVxxxx-E hvrperf: Error occurred. errcode=%s\n",
				err_string);
			break;
			
		}
		retcode = 1;
		goto out_arg_free;
	}
	
	/* 全デバイスの結果を判定する */
	for (i = 0; i < device_count; i++) {
		if (perf_start_arg->deventry[i].rc != 0) {
			switch (perf_start_arg->deventry[i].rc) {
			case RC_BUSY:					/*P1020936*/
				/* 他のhvrperfコマンドによって採取中 */
				fprintf(stderr,
					"KALVxxxx-E hvrperf: Cannot execute because another hvrperf is already running for the same device.\n");
				break;
				
			case RC_ENOMEM:					/*P1020936*/
				/* メモリ不足 */
				fprintf(stderr,
					"KALVxxxx-E hvrperf: Cannot allocate memory. errcode=%d,%d,%d\n",
					ENOMEM, 0, (FILEID + __LINE__));
				break;
				
			case RC_ENOENT:					/*P1020936*/
				/* デバイスが存在しない */
				fprintf(stderr,
					"KALVxxxx-E hvrperf: Specified device does not exist. %s\n",
					perf_get_arg->deventry[i].devname);
				break;
				
			default:
				/*! その他エラー */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d", 
					 perf_start_arg->deventry[i].rc, 
					 __LINE__, FILEID);
				fprintf(stderr,
					"KALVxxxx-E hvrperf: Error occurred. errcode=%s\n",
					err_string);
				break;
				
			}
			retcode = 1;
			goto out_arg_free;
		}
	}
	
	/* スパンタイム計測用に現在時刻を取得する */
	gettimeofday(&first, NULL);
	
	/*
	 * STARTコマンドはデバイス毎にメモリを確保しており時間がかかるため
	 * 次のGETコマンドを実行するまでにスパンタイムを超える可能性がある。
	 * そのためGETコマンドを実行してSTART実行からこの時点までの
	 * ドライバ内の統計情報をクリアし、ここから採取開始とする
	 */
	/*! ****************************************************/
	/* HVR_CTL_IOCTL_CMD_PERF_GETを実行する                */
	/*! ****************************************************/
	rc = ioctl(control_fd,
		   HVR_CTL_IOCTL_CMD_PERF_GET,
		   perf_get_arg);
	
	if (rc != 0) {
		errnum = errno;
		switch (errnum) {
		case EINVAL:
			/*! 内部エラー(引数不正) */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d", errnum, (FILEID + __LINE__));
			fprintf(stderr,
				"KALVxxxx-E hvrperf: Internal error occurred. errcode=%s\n",
				err_string);
			break;
		default:
			/*! その他エラー */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d", errnum, __LINE__, FILEID);
			fprintf(stderr,
				"KALVxxxx-E hvrperf: Error occurred. errcode=%s\n",
				err_string);
			break;
		}
		retcode = 1;
		goto out_arg_free;
	}
	
	/* GETコマンドの結果を判定しエラーであれば
	 * 適切なエラーメッセージを出力する
	 */
	rc = hvr_print_perf_get_err(__LINE__,
		perf_get_arg, device_get_count);
	
	if (rc != 0) {
		retcode = 1;
		goto out_arg_free;
	}
	
	gettimeofday(&second, NULL);
	elapsed_usec = (second.tv_sec - first.tv_sec) * 1000000 +
		(second.tv_usec - first.tv_usec);
	
	/*! ****************************************************/
	/* 統計情報取得用のioctlを発行する                     */
	/*! ****************************************************/
	for (i = 0; i < count; i++) {
		/* マイクロ秒の精度でwaitする時間を決定する */
		wait_usec = perf_start.span * 1000000 - elapsed_usec;
		if (wait_usec < 0) {
			wait_usec = 0;
		}
		
		/* 調整したスパンタイム時間分待つ */
		usleep(wait_usec);
		
		/* スパンタイム計測用に現在時刻を取得する */
		gettimeofday(&first, NULL);
		
		/* 統計情報取得のioctlを発行する。
		 * 性能統計情報はVOLのhvdevにのみ存在するため
		 * GETのみVOLに対して発行する（hvrRに対しては発行しない)
		 */
		rc = ioctl(control_fd,
			   HVR_CTL_IOCTL_CMD_PERF_GET,
			   perf_get_arg);
		
		if (rc != 0) {
			errnum = errno;
			switch (errnum) {
			case EINVAL:
				/*! 内部エラー(引数不正) */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d", errnum, (FILEID + __LINE__));
				fprintf(stderr,
					"KALVxxxx-E hvrperf: Internal error occurred. errcode=%s\n",
					err_string);
				break;
				
			default:
				/*! その他エラー */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d",
					 errnum, __LINE__, FILEID);
				fprintf(stderr,
					"KALVxxxx-E hvrperf: Error occurred. errcode=%s\n",
					err_string);
				break;
			}
			retcode = 1;
			goto out_arg_free;
		}
		
		/* GETコマンドの結果を判定しエラーであれば
		 * 適切なエラーメッセージを出力する
		 */
		rc = hvr_print_perf_get_err(__LINE__,
			perf_get_arg, device_get_count);
		
		if (rc != 0) {
			retcode = 1;
			goto out_arg_free;
		}
		
		/* 表示用に現在時刻を取得する */
		pr_time = time(NULL);

		/* 現在時刻を整形し表示する */
		strftime(time_str, sizeof(time_str),
			 "%Y/%m/%d %H:%M:%S",
			 localtime(&pr_time));
		
		printf("%s\n", time_str);
		
		/* デバイス毎に統計情報表示のための準備を行う */
		for (j = 0; j < device_get_count; j++) {
			/* レンジ毎の統計情報値を計算する */
			hvr_calc_perf_range(&perf_start,
				&perf_get_arg->deventry[j].ioperf);
			
			/* カラム毎の最大幅を計算する */
			hvr_calc_maxwidth(&perf_start,
				&perf_get_arg->deventry[j].ioperf);
		}
		
		/* ヘッダを表示する */
		hvr_print_header();
		
		/* 標準出力に結果を出力する */
		for (j = 0; j < device_get_count; j++) {
			//todo:現時点ではレプリケーション擬似デバイスのみを想定している
			if (perf_get_arg->deventry[j].rpl_devname[0] != '\0') {
				
				/* vol1 (hvrR) の文字列を作成する */
				memset(prname, 0, sizeof(prname));
				snprintf(prname, sizeof(prname),
					 "%s (%s)",
					 perf_get_arg->deventry[j].devname,
					 perf_get_arg->deventry[j].rpl_devname);
				
				hvr_print_perf(prname, &perf_start,
					       &perf_get_arg->deventry[j].ioperf);
			}
		}
		
		/* 各カラムの最大文字数を初期値に戻す */
		max_read_ave_iops_hlen  = init_max_read_ave_iops_hlen;
		max_read_max_iops_hlen  = init_max_read_max_iops_hlen;
		max_write_ave_iops_hlen = init_max_write_ave_iops_hlen;
		max_write_max_iops_hlen = init_max_write_max_iops_hlen;
		max_read_ave_resp_hlen  = init_max_read_ave_resp_hlen;
		max_read_min_resp_hlen  = init_max_read_min_resp_hlen;
		max_read_max_resp_hlen  = init_max_read_max_resp_hlen;
		max_write_ave_resp_hlen = init_max_write_ave_resp_hlen;
		max_write_min_resp_hlen = init_max_write_min_resp_hlen;
		max_write_max_resp_hlen = init_max_write_max_resp_hlen;
		
		/* スパンタイム計測用に現在時刻を取得する */
		gettimeofday(&second, NULL);
		
		/* 次回のusleepの秒数を決定する */
		elapsed_usec = (second.tv_sec - first.tv_sec) * 1000000 +
			(second.tv_usec - first.tv_usec);
	}
	
out_arg_free:
	if (perf_get_arg != NULL) {
		free(perf_get_arg);
	}

	if (perf_start_arg != NULL) {
		free(perf_start_arg);
	}
	
out_ctl_close:
	close(control_fd);
	
	/* mallocで確保した領域を解放する */
	if (devlist != NULL) {
		hvr_free_devlist(devlist);
	}
	
out_cd_close:
	catclose(hvr_cmd_hvr_cd);
	return (retcode);
}

/*# ********************************************************************
オプションの解析とエラーチェックを行い、指定されたデバイスの
デバイス情報リストを作成する

返り値
   0:		成功
 非0:		失敗

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 新たな領域を確保して返すため、呼び出し側は必要に応じて解放すること。
***********************************************************************/
int hvr_parse_opt(
	int argc_perf,		/* i : 引数の数                 */
	char **argv_perf,	/* i : 引数の文字列のセット     */
	struct hvr_perf_start_arg *perf_start,
				/* i : 境界値と統計間隔を格納する構造体 */
	int *count,		/*  o: 繰り返し回数 */
	struct hvr_dev_list **devlist,
				/*  o: デバイス情報のリスト     */
	int *device_count,	/*  o: devlistのエントリの数    */
	int *device_get_count)	/*  o: PERF_GETに指定するLUの数 */
{
	int i;
	int j;
	int rc;
	int border_str_len;
	int old_opterr;
	int syntax_err;
	int count_err;
	int span_err;
	int invalid_border;
	int cur_len;
	int value_num;
	int c;			/* getopt関数用 */
	extern char *optarg;	/* getopt関数用 */
	char spanflg;
	char countflg;
	char *endptr;		/* strtol関数用 */
	char *devname_arg;	/* デバイス名引数(引数のポインタ) */
	char *border_arg;	/* 境界値(引数のポインタ) */
	char *border_str;	/* 境界値("a,b,c"形式) */
	char *border_curp;
	char *border_p;
	unsigned int border_kb;	/* 境界値(KB) */


	memset(perf_start, 0, sizeof(struct hvr_perf_start_arg));
	devname_arg = NULL;
	border_arg  = NULL;
	border_str  = NULL;
	border_p    = NULL;
	spanflg     = 0;
	countflg    = 0;
	syntax_err  = 0;
	count_err   = 0;
	span_err    = 0;
	invalid_border = 0;
	
	/* デフォルト値の設定 */
	perf_start->span = HVR_PERF_DEFAULT_SPAN;	/* 1 */
	*count = HVR_PERF_DEFAULT_COUNT;		/* 1 */
	
	/* getopt()がエラーメッセージを出力するのを抑止する。 */
	old_opterr = opterr;
	opterr = 0;
	
	while ((c = getopt(argc_perf, argv_perf, "d:r:s:c:")) != EOF) {
		switch (c) {
		case 'd':
			if (devname_arg != NULL) {
				syntax_err = 1;
			}
			devname_arg = optarg;
			
			break;
		case 'r':
			if (border_arg != NULL) {
				syntax_err = 1;
			}
			border_arg = optarg;
			
			break;
		case 's':
			if (spanflg != 0) {
				syntax_err = 1;
			}
			spanflg = 1;

			/* 引数が数字のみかチェックする。 */
			rc = hvr_check_num_string(optarg);
			if (rc == 0) {
				perf_start->span =
					(unsigned int)strtol(optarg, &endptr, 10);
			} else {
				span_err = 1;
			}
			
			break;
		case 'c':
			if (countflg != 0) {
				syntax_err = 1;
			}
			countflg = 1;
			
			/* 引数が数字のみかチェックする。 */
			rc = hvr_check_num_string(optarg);
			if (rc == 0) {
				*count = (unsigned int)strtol(optarg, &endptr, 10);
			} else {
				count_err = 1;
			}
			
			break;
		default:
			syntax_err = 1;
			break;
		}
	}
	
	/* 退避しておいたopterrを回復する */
	opterr = old_opterr;
	
	/* オプションの解析が完了していなければエラー */
	if (argc_perf != optind) {
		goto syntax_out;
	}
	
	/* オプション解析結果がエラー、
	 * または必須オプションが指定されていなければエラー
	 */
	if ((syntax_err != 0) || (devname_arg == NULL)) {
		goto syntax_out;
	}
	
	/* -dの引数の構文をチェックする。 */
	rc = hvr_check_comma_separated(
		devname_arg, &value_num);
	
	if (rc != 0) {
		goto syntax_out;
	}
	
	/* -rの引数の構文をチェックする。 */
	if (border_arg != NULL) {
		rc = hvr_check_comma_separated(
			border_arg, &value_num);
		
		if (rc != 0 || value_num != 3) {
			goto syntax_out;
		}
	}
	
	/* 統計間隔の妥当性をチェックする */
	if ((span_err != 0) || 
	    (perf_start->span < HVR_PERF_MIN_SPAN) ||
	    (HVR_PERF_MAX_SPAN < perf_start->span)) {
		/*! 統計間隔不正 */
		fprintf(stderr,
			"KALVxxxx-E hvrperf: Specified span is invalid.\n");
		return (-1);
	}
	
	/* 繰り返し回数の妥当性をチェックする */
	if ((count_err != 0) || 
	    (*count < HVR_PERF_MIN_COUNT) ||
	    (HVR_PERF_MAX_COUNT < *count)) {
		fprintf(stderr,
			"KALVxxxx-E hvrperf: Specified count is invalid.\n");
		return (-1);
	}
	
	/* -rが指定されていなければ、レンジは使用しない */
	if (border_arg == NULL) {
		perf_start->use_range = 0;
	} else {
		perf_start->use_range = 1;
		
		/* 境界値を格納するためのテンポラリ領域を確保する */
		border_str_len = strlen(border_arg) + 1;
		border_str = (char *)malloc(border_str_len);
		
		if (border_str == NULL) {
			fprintf(stderr,
				"KALVxxxx-E hvrperf: Cannot allocate memory. errcode=%d,%d,%d\n",
				ENOMEM, border_str_len, (FILEID + __LINE__));
			return (-1);
		}
		strncpy(border_str, border_arg, border_str_len);
		
		/* 境界値の解析 */
		border_curp = border_str;
		for (i = 0; i < HVR_PERF_BORDER_NUM; i++) {
			if (i < (HVR_PERF_BORDER_NUM - 1)) {
				border_p = strchr(border_curp, ',');
				
				/* 規定数に満たない境界値しか指定されていない */
				if (border_p == NULL) {
					/* syntaxエラーにする */
					goto syntax_out;
				}
				
				*border_p = '\0';
			}
			
			/* 境界値に何も指定されていないかチェックする */
			if (*border_curp == '\0') {
				/* syntaxエラーにする */
				goto syntax_out;
			}
			
			/* 数値と小数点以外の文字があるかチェックする*/
			cur_len = strlen(border_curp);
			for (j = 0; j < cur_len; j++) {
				if (((isdigit(border_curp[j]) == 0)) &&
					(border_curp[j] != '.')) {
					
					/* I/O長不正 */
					invalid_border = 1;
					/* syntaxエラーを優先させるため継続する*/
				}
			}
			
			/* 文字列を数値に変換し、バイト単位で格納する */
			border_kb = (unsigned int)strtol(border_curp, &endptr, 10);
			perf_start->border[i] = border_kb * 1024;
			
			/* 文字列の先頭が有効な数値でなければエラー */
			if (border_curp == endptr) {
				/* I/O長不正 */
				invalid_border = 1;
				
				/* syntaxエラーを優先させるため継続する */
			}

			/* 数値の最後が".5"なら512バイト加算する */
			if (*endptr == '.' && *(endptr + 1) == '5' &&
				*(endptr + 2) == '\0') {
				perf_start->border[i] += 512;
				endptr += 2;
				
			} else if (*endptr == '.' && *(endptr + 1) == '0' &&
				*(endptr + 2) == '\0') {
				endptr += 2;
				
			}

			/* 有効な数値がない、または".5"のうしろに
			 * 文字列が存在したらエラー
			 */
			if (*endptr != '\0') {
				/* I/O長不正 */
				invalid_border = 1;
				
				/* syntaxエラーを優先させるため継続する */
			}
			
			border_curp = border_p + 1;
		}
		
		/* 規定以上の数の境界値が指定されていたらエラー */
		border_p = strchr(border_curp, ',');
		if (border_p != NULL) {
			/* syntaxエラーにする */
			goto syntax_out;
		}
		
		/* 有効でない数値を指定していたらエラー */
		if (invalid_border == 1) {
			
			/* I/O長不正 */
			goto border_out;
		}
		
		/* 境界値の範囲をチェックする */
		for (i = 0; i < HVR_PERF_BORDER_NUM; i++) {
			if ((perf_start->border[i] < HVR_PERF_MIN_BORDER) ||
			    (HVR_PERF_MAX_BORDER < perf_start->border[i])) {
				
				/* I/O長不正 */
				goto border_out;
			}
		}
		
		/* 同じ境界値が指定されていたらエラー */
		for (i = 0; i < HVR_PERF_BORDER_NUM - 1; i++) {
			for (j = i + 1; j < HVR_PERF_BORDER_NUM; j++) {
				if (perf_start->border[i] == perf_start->border[j]) {
					
					/* I/O長不正 */
					goto border_out;
				}
			}
		}
		
		/* 境界値の順序をチェックする */
		for (i = 0; i < HVR_PERF_BORDER_NUM - 1; i++) {
			if (perf_start->border[i] > perf_start->border[i + 1]) {
				
				/* I/O長順序不正 */
				goto border_out;
			}
		}
		
		/* 境界値格納用の領域を解放する */
		free(border_str);
		border_str = NULL;
	}
	
	/* 指定されたデバイスの情報を取得し妥当性をチェックする
	 * devlistにはユーザが指定したデバイスのリストが返される
	 */
	rc = hvr_check_validity_device(
		devname_arg, devlist, 
		device_count, device_get_count);
	
	if (rc != 0) {
		/* hvr_check_validity_device関数内でエラーを出力済み */
		return (-1);
	}

	return (0);

syntax_out:
	if (border_str != NULL) {
		free(border_str);
	}

	/* 構文エラーを出力 */
	fprintf(stderr,
		"KALVxxxx-E hvrperf: Syntax error.\n");
	
	/* usageを出力 */
	usage_perf();
	return (-1);

border_out:
	if (border_str != NULL) {
		free(border_str);
	}
	
	fprintf(stderr,
		"KALVxxxx-E hvrperf: Specified I/O range is invalid.\n");
	
	return (-1);

}
/*# ********************************************************************
ユーザが指定したデバイスの妥当性チェックとデバイスの情報を取得しリスト化する

返り値
   0:		成功
 非0:		失敗

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 新たな領域を確保して返すため、呼び出し側は必要に応じて解放すること。
***********************************************************************/
int
hvr_check_validity_device(
	char *str_arg,		/* i : ','区切りの複数のデバイス名 */
	struct hvr_dev_list **devlist,
				/*  o: デバイス情報のリスト        */
	int *dev_count,		/*  o: devlistのエントリの数       */
	int *dev_get_count)	/*  o: PERF_GETに指定するLUの数    */
{
	int rc;
	int i;
	int errnum;
	int device_count;	/*! HVR_START_PERFに指定するデバイス数*/
	int device_get_count;	/*! HVR_PERF_GETに指定するデバイス数  */
	char *str_local;
	char *token;
	char devname_work[HVR_MAX_DEVNAME + 1];
	size_t len;
	struct hvr_dev_list *head_disk;
	struct hvr_dev_list *tail_disk;
	struct hvr_dev_list *cur_disk;
	struct hvr_dev_list *target_disk;
	struct hvr_dev_list *new_disk;
	struct hvr_dev_list *new_rvol_disk;
	char *token_p;
	int token_eof;
	char err_string[HVR_CMD_ERRSTRBUFSZ];
	struct hvr_repli_status_arg status_arg;
				/*! ioctl関数の検索用                 */
	
	
	head_disk = NULL;
	tail_disk = NULL;
	new_disk  = NULL;
	str_local = NULL;
	device_count = 0;
	device_get_count = 0;
	rc = 0;
	
	/* 引数をローカルメモリにコピーする */
	len = strlen(str_arg) + 1;
	str_local = (char *) malloc(len);
	if (str_local == NULL) {
		fprintf(stderr,
			"KALVxxxx-E hvrperf: Cannot allocate memory. errcode=%d,%d,%d\n",
			ENOMEM, (int)len, (FILEID + __LINE__));
		return (-1);
	}
	strncpy(str_local, str_arg, len);
	
	/* ','で区切られたデバイス名を切り出し、
	 * デバイス名のリストを作成する
	 * 擬似デバイスの場合は擬似デバイスを構成するVOLの
	 * デバイス名も追加して作成する
	 */
	token_eof = 0; 
	for (token = str_local;
		token_eof != 1; token = token_p + 1) {
		
		token_p = strchr(token, ',');
		if (token_p != NULL) {
			*token_p = '\0';
		} else {
			token_eof = 1;
		}
		
		/* トークンが空ならsyntaxエラーにする */
		if (*token == '\0') {
			/* 構文エラーを出力 */
			fprintf(stderr,
				"KALVxxxx-E hvrperf: Syntax error.\n");
			
			/* usageを出力 */
			usage_perf();
			goto out;
		}
		
		/* デバイス名リストの領域を確保する */
		new_disk = (struct hvr_dev_list *)
			malloc(sizeof(struct hvr_dev_list));
		if (new_disk == NULL) {
			fprintf(stderr,
				"KALVxxxx-E hvrperf: Cannot allocate memory. errcode=%d,%d,%d\n",
				ENOMEM, (int)sizeof(struct hvr_dev_list),
				(FILEID + __LINE__));
			goto out;
		}
		memset(new_disk, 0, sizeof(struct hvr_dev_list));

		device_count++;
		device_get_count++;

		/* -dに指定されるデバイス名はレプリケーション用擬似デバイス */
		/*! -dにVOL名が指定される場合は、ここで擬似デバイスか否かを判定する */
		strncpy(devname_work, token, HVR_MAX_DEVNAME);
		devname_work[HVR_MAX_DEVNAME - 1] = '\0';
		strncpy(new_disk->devname,
			devname_work, (size_t) HVR_MAX_DEVNAME);
		
		new_disk->repli = 1;
		
		/* レプリケーション用擬似デバイスの場合 */
		if (new_disk->repli == 1) {
			
			/* レプリケーション内VOLのデバイス情報を取得する */
			memset(&status_arg, 0,
				sizeof(struct hvr_repli_status_arg));
			
			/* タイプと検索キーになる擬似デバイス名を設定 */
			status_arg.type = TYPE_STAT_RPL;
			strncpy(status_arg.devname,
				new_disk->devname,
				(size_t)HVR_MAX_REPLI_DEVICENAME);
			
			/* 擬似デバイス名をキーにして、
			 * 擬似デバイスを構成するVOL名を取得
			 */
			rc = ioctl(control_fd,
				   HVR_CTL_IOCTL_CMD_REPLI_STATUS,
				   &status_arg);
			
			if (rc != 0) {
				errnum = errno;
				/* ioctl失敗で終了 */
				switch (errnum) {
				case EINVAL:
					snprintf(err_string, sizeof(err_string),
						"%d,%d", errnum, (FILEID + __LINE__));
					fprintf(stderr,
						"KALVxxxx-E hvrperf: Internal error occurred. errcode=%s\n",
						err_string);
					break;
				default:
					/*! その他エラー */
					snprintf(err_string, sizeof(err_string),
						 "%d,%d,%d", errnum, __LINE__, FILEID);
					fprintf(stderr,
						"KALVxxxx-E hvrperf: Error occurred. errcode=%s\n",
						err_string);
					break;
				}
				goto out;
			}
			
			switch (status_arg.rc) {
			case RC_SUCCESS:
				break;
			default:
				snprintf(err_string, sizeof(err_string),
					"%d,%d", status_arg.rc, (FILEID + __LINE__));
				
				fprintf(stderr,
					"KALVxxxx-E hvrperf: Error occurred. errcode=%s\n",
					err_string);
				goto out;
				break;
			}
			
			/* 擬似デバイスを構成するVOL名の取得成功 */
			for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
				/* VOLのエイリアス名が定義されていたらリストに登録する */
				if (status_arg.vol_info[i].alias_name[0] != '\0') {
					new_rvol_disk = (struct hvr_dev_list *)
						malloc(sizeof(struct hvr_dev_list));
					
					if (new_rvol_disk == NULL) {
						fprintf(stderr,
							"KALVxxxx-E hvrperf: Cannot allocate memory. errcode=%d,%d,%d\n",
							ENOMEM, (int)sizeof(struct hvr_dev_list),
							(FILEID + __LINE__));
						goto out;
					}
					memset(new_rvol_disk, 0,
						sizeof(struct hvr_dev_list));
					
					strncpy(new_rvol_disk->devname,
						status_arg.vol_info[i].alias_name,
						(size_t) HVR_MAX_DEVNAME);
					
					/* リストに登録 */
					new_disk->vol_dev[i] = new_rvol_disk;
					device_get_count++;
				}
			}
			/* hvrRの分を引く */
			device_get_count--;
		}
		
		if (head_disk == NULL) {
			head_disk = new_disk;
			tail_disk = new_disk;
		} else {
			tail_disk->next = new_disk;
			new_disk->next  = NULL;
			tail_disk = new_disk;
		}
		new_disk = NULL;
	}

	/* 擬似デバイス内VOLも含めてデバイス名が重複しているかを
	 * デバイス名でチェックする
	 */
	for (target_disk = head_disk; target_disk != NULL;
	     target_disk = target_disk->next) {
		
		for (cur_disk = target_disk->next; cur_disk != NULL;
		     cur_disk = cur_disk->next) {
			
			/* 指定デバイスの重複チェック */
			rc = strncmp(target_disk->devname,
				     cur_disk->devname,
				     HVR_MAX_DEVNAME);
			if (rc == 0) {
				/* 重複エラー */
				fprintf(stderr,
					"KALVxxxx-E hvrperf: Duplicate device is specified. name=%s\n",
					target_disk->devname);
				goto out;
			}
			
			/* ターゲットが擬似デバイスの場合 */
			/* 擬似デバイス内VOLが他の指定デバイスと
			 * 重複していないかもチェックする
			 */
			if (target_disk->repli == 1) {
				for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
					if (target_disk->vol_dev[i] != NULL) {
						rc = strncmp(target_disk->vol_dev[i]->devname,
							cur_disk->devname,
							HVR_MAX_DEVNAME);
						if (rc == 0) {
							/* 重複エラー */
							fprintf(stderr,
								"KALVxxxx-E hvrperf: Duplicate device is specified. name=%s\n",
								cur_disk->devname);
							goto out;
						}
					}
				}
			} else {
			/* ターゲットはVOLの場合 */
			/* カレントが擬似デバイスであれば
			 * 擬似デバイス内のVOLと重複していないかチェックする
			 */
				if (cur_disk->repli == 1) {
					for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
						if (cur_disk->vol_dev[i] != NULL) {
							rc = strncmp(target_disk->devname,
								     cur_disk->vol_dev[i]->devname,
								     HVR_MAX_DEVNAME);
							if (rc  == 0) {
								/* 重複エラー */
								fprintf(stderr,
									"KALVxxxx-E hvrperf: Duplicate device is specified. name=%s\n",
									target_disk->devname);
								goto out;
							}
						}
					}
				}
			}
		}
	}

	*devlist = head_disk;
	*dev_count = device_count;
	*dev_get_count = device_get_count;

	free(str_local);
	return (0);

out:
	if (str_local != NULL) {
		free(str_local);
	}
	if (new_disk != NULL) {
		for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
			if (new_disk->vol_dev[i] != NULL) {
				free(new_disk->vol_dev[i]);
			}
		}
		free(new_disk);
	}
	hvr_free_devlist(head_disk);
	return (-1);
}


/*# ********************************************************************
性能統計情報からレンジ毎の値を計算する

返り値
 0:		成功

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
int
hvr_calc_perf_range(
	struct hvr_perf_start_arg *perf_start,	
					/* i : 境界値と統計間隔を格納する構造体 */
	struct hvr_io_perf *get_ioperf)	/* i : 統計情報 */
{
	int i;

	get_ioperf->read_total_io = 0;
	get_ioperf->write_total_io = 0;

	/* レンジ毎の統計情報値を計算する */
	for (i = 0; i < HVR_PERF_RANGE_NUM; i++) {
		/* R/W毎にIOPSとResponceの平均を計算する */
		hvr_calc_perfentry(&get_ioperf->read[i],  perf_start->span);
		hvr_calc_perfentry(&get_ioperf->write[i], perf_start->span);

		/* 全I/O数の合計を求める */
		get_ioperf->read_total_io  += get_ioperf->read[i].total_io;
		get_ioperf->write_total_io += get_ioperf->write[i].total_io;
		/* other_total_ioはドライバ内で加算済み */

		/* レンジを使用しない場合、先頭要素しか
		 * 使用していないためforループを抜ける
		 */
		if (perf_start->use_range == 0) {
			break;
		}
	}

	return 0;
}

/*# ********************************************************************
１秒ごとの性能統計情報からreadおよびwriteの平均,合計,最大値を計算する

返り値
 0:     成功

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/
int
hvr_calc_perfentry(
	struct hvr_perf_entry *perf_entry,
				/* i : 境界値毎の性能統計格納用構造体 */
	unsigned int span)	/* i : 統計間隔(秒) */
{
	unsigned int i;


	perf_entry->max_iops = 0;
	perf_entry->total_io = 0;

	for (i = 0; i < span; i++) {
		/* 境界値毎のI/O数の合計を求める */
		perf_entry->total_io += perf_entry->io_count[i];

		/* 境界値毎の最大I/O数を更新する */
		if (perf_entry->max_iops < perf_entry->io_count[i]) {
			perf_entry->max_iops = perf_entry->io_count[i];
		}
	}

	/* 境界値毎の平均I/O数および平均レスポンス時間を求める */
	perf_entry->ave_iops = perf_entry->total_io / span;
	if (perf_entry->total_io != 0) {
		perf_entry->ave_resp =
			perf_entry->total_resp / perf_entry->total_io;
	}


	/* Responceのminとmaxはドライバ内で設定済みのため
	 * ここでは何もせずに表示時にそのまま表示する
	 */

	return (0);

}

/*# ********************************************************************
取得した統計情報から各項目の最大文字列長を算出する

返り値
 0:     成功

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/
int
hvr_calc_maxwidth(
	struct hvr_perf_start_arg *perf_start,
				/* i : 境界値と統計間隔を格納する構造体 */
	struct hvr_io_perf *get_ioperf)
{				/* i : 統計情報 */
	int i;
	int len;
	char strbuf[HVR_PERF_MAXWIDTH];
	double msec;


	/* 各項目の文字列の最大幅を決定する */
	for (i = 0; i < HVR_PERF_RANGE_NUM; i++) {
		/* 各IOPSを文字列に変換して最大文字列長を算出する */
		snprintf(strbuf, HVR_PERF_MAXWIDTH,
			 "%lu", get_ioperf->read[i].ave_iops);
		
		len = strlen(strbuf);
		if (len > max_read_ave_iops_hlen) {
			max_read_ave_iops_hlen = len;
		}
		
		snprintf(strbuf, HVR_PERF_MAXWIDTH,
			 "%lu", get_ioperf->read[i].max_iops);
		
		len = strlen(strbuf);
		if (len > max_read_max_iops_hlen) {
			max_read_max_iops_hlen = len;
		}
		
		snprintf(strbuf, HVR_PERF_MAXWIDTH,
			 "%lu", get_ioperf->write[i].ave_iops);
		
		len = strlen(strbuf);
		if (len > max_write_ave_iops_hlen) {
			max_write_ave_iops_hlen = len;
		}
		
		snprintf(strbuf, HVR_PERF_MAXWIDTH,
			 "%lu", get_ioperf->write[i].max_iops);
		
		len = strlen(strbuf);
		if (len > max_write_max_iops_hlen) {
			max_write_max_iops_hlen = len;
		}
		
		/* 各レスポンス時間をミリ秒単位の文字列に変換して
		 * 最大文字列長を算出する。
		 * 表示する時もミリ秒単位に変換して表示しなければならない。
		 */
		msec = (double) get_ioperf->read[i].ave_resp / 1000;
		snprintf(strbuf, HVR_PERF_MAXWIDTH, "%.1f", msec);
		len = strlen(strbuf);
		if (len > max_read_ave_resp_hlen) {
			max_read_ave_resp_hlen = len;
		}
		
		msec = (double) get_ioperf->read[i].min_resp / 1000;
		snprintf(strbuf, HVR_PERF_MAXWIDTH, "%.1f", msec);
		len = strlen(strbuf);
		if (len > max_read_min_resp_hlen) {
			max_read_min_resp_hlen = len;
		}
		
		msec = (double) get_ioperf->read[i].max_resp / 1000;
		snprintf(strbuf, HVR_PERF_MAXWIDTH, "%.1f", msec);
		len = strlen(strbuf);
		if (len > max_read_max_resp_hlen) {
			max_read_max_resp_hlen = len;
		}
		
		msec = (double) get_ioperf->write[i].ave_resp / 1000;
		snprintf(strbuf, HVR_PERF_MAXWIDTH, "%.1f", msec);
		len = strlen(strbuf);
		if (len > max_write_ave_resp_hlen) {
			max_write_ave_resp_hlen = len;
		}
		
		msec = (double) get_ioperf->write[i].min_resp / 1000;
		snprintf(strbuf, HVR_PERF_MAXWIDTH, "%.1f", msec);
		len = strlen(strbuf);
		if (len > max_write_min_resp_hlen) {
			max_write_min_resp_hlen = len;
		}
		
		msec = (double) get_ioperf->write[i].max_resp / 1000;
		snprintf(strbuf, HVR_PERF_MAXWIDTH, "%.1f", msec);
		len = strlen(strbuf);
		if (len > max_write_max_resp_hlen) {
			max_write_max_resp_hlen = len;
		}
		
		/* レンジを使用しない場合、先頭要素しか
		 * 使用していないためforループを抜ける
		 */
		if (perf_start->use_range == 0) {
			break;
		}
	}


	/* total transfer size からover queue_depth countsまでは
	 * 左インデント固定のため、ここではインデントの調整は行わない
	 */


	/* ヘッダのフォーマットを格納する */
	/* ヘッダ(上段)のフォーマット 各項目の後ろの空白も最大文字幅に追加する */
	snprintf(maxlen_fmt1, HVR_PERF_FMT_MAXWIDTH,
		 "%%-18s%%-%ds%%-%ds\n",
		 (max_read_ave_iops_hlen  + 1) + (max_read_max_iops_hlen  + 1) +
		 (max_write_ave_iops_hlen + 1) + (max_write_max_iops_hlen + 1),
		 (max_read_ave_resp_hlen  + 1) + (max_read_min_resp_hlen  + 1) +
		 (max_read_max_resp_hlen  + 1) + (max_write_ave_resp_hlen + 1) +
		 (max_write_min_resp_hlen + 1) +  max_write_max_resp_hlen);

	/* ヘッダ(中段)のフォーマット 各項目の後ろの空白も最大文字幅に追加する */
	snprintf(maxlen_fmt2, HVR_PERF_FMT_MAXWIDTH,
		 "%%-18s%%-%ds%%-%ds%%-%ds%%-%ds\n",
		 (max_read_ave_iops_hlen  + 1) + (max_read_max_iops_hlen  + 1),
		 (max_write_ave_iops_hlen + 1) + (max_write_max_iops_hlen + 1),
		 (max_read_ave_resp_hlen  + 1) + (max_read_min_resp_hlen  + 1) +
		 (max_read_max_resp_hlen  + 1),
		 (max_write_ave_resp_hlen + 1) + (max_write_min_resp_hlen + 1) +
		  max_write_max_resp_hlen);

	/* ヘッダ(下段)のフォーマット 各項目の後ろの空白も最大文字幅に追加する */
	snprintf(maxlen_fmt3, HVR_PERF_FMT_MAXWIDTH,
		 "%%-18s%%-%ds%%-%ds%%-%ds%%-%ds%%-%ds%%-%ds%%-%ds%%-%ds%%-%ds%%-%ds\n",
		 (max_read_ave_iops_hlen  + 1), (max_read_max_iops_hlen  + 1),
		 (max_write_ave_iops_hlen + 1), (max_write_max_iops_hlen + 1),
		 (max_read_ave_resp_hlen  + 1), (max_read_min_resp_hlen  + 1),
		 (max_read_max_resp_hlen  + 1),
		 (max_write_ave_resp_hlen + 1), (max_write_min_resp_hlen + 1),
		  max_write_max_resp_hlen);

	/* 統計情報値のフォーマット */
	snprintf(maxlen_fmt, HVR_PERF_FMT_MAXWIDTH,
		 "%%%dlu %%%dlu %%%dlu %%%dlu %%%d.1f %%%d.1f %%%d.1f %%%d.1f %%%d.1f %%%d.1f\n",
		 max_read_ave_iops_hlen,  max_read_max_iops_hlen,
		 max_write_ave_iops_hlen, max_write_max_iops_hlen,
		 max_read_ave_resp_hlen,  max_read_min_resp_hlen,
		 max_read_max_resp_hlen,
		 max_write_ave_resp_hlen, max_write_min_resp_hlen,
		 max_write_max_resp_hlen);
	
	return (0);
}


/*# ********************************************************************
性能統計情報のヘッダを出力する

返り値
 0:     成功

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/
int
hvr_print_header(
	void)
{
	printf(maxlen_fmt1, H_PERF_IOB, H_PERF_IOPS, H_PERF_RESP);
	printf(maxlen_fmt2, "", H_PERF_READ, H_PERF_WRITE,
			H_PERF_READ, H_PERF_WRITE);
	printf(maxlen_fmt3, "", H_PERF_AVG, H_PERF_MAX, H_PERF_AVG, H_PERF_MAX,
			H_PERF_AVG, H_PERF_MIN, H_PERF_MAX,
			H_PERF_AVG, H_PERF_MIN, H_PERF_MAX);

	return (0);
}


/*# ********************************************************************
性能統計情報を出力する

返り値
 0: 		成功

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
int
hvr_print_perf(
	char *prname,			/* i : 表示するデバイス名 */
	struct hvr_perf_start_arg *perf_start,
					/* i : 境界値と統計間隔を格納する構造体 */
	struct hvr_io_perf *get_ioperf)	/* i : 統計情報 */
{
	int i;
	double range_low;
	double range_high;
	double throughput;
	double throughput_read;
	double throughput_write;
	double read_kb;
	double write_kb;
	double total_kb;
	unsigned long total_io;
	
	
	/* デバイス名を表示する */
	printf("%s\n", prname);
	
	for (i = 0; i < HVR_PERF_RANGE_NUM; i++) {
		/* 開始境界値(7文字)+ハイフン分(3文字)+終了境界値(7文字)+
		 * 空白1文字の合計18文字で境界値を表示する
		 */
		if (i == 0) {
			/* 先頭行 */
			/* 境界値指定がない場合は空白を表示する */
			if (perf_start->use_range == 0) {
				printf("                  ");
			} else {
				/* キロバイト単位で表示 */
				range_low =
					((double) perf_start->border[i] -
					 512) / 1024;
				printf("        - %7.1f ", range_low);
			}
		} else if (i == (HVR_PERF_RANGE_NUM - 1)) {
			/* 最終行 */
			range_high =
				(double) perf_start->border[i - 1] / 1024;
			printf("%7.1f -         ", range_high);
		} else {
			/* 中間行 */
			range_low = (double) perf_start->border[i - 1] / 1024;
			range_high =
				((double) perf_start->border[i] - 512) / 1024;
			printf("%7.1f - %7.1f ", range_low, range_high);
		}

		/* IOPSとResponceの性能情報値を表示する。
		 * Responceはミリ秒単位に変換して表示する。
		 */
		printf(maxlen_fmt, get_ioperf->read[i].ave_iops,
		       get_ioperf->read[i].max_iops,
		       get_ioperf->write[i].ave_iops,
		       get_ioperf->write[i].max_iops,
		       (double) get_ioperf->read[i].ave_resp / 1000,
		       (double) get_ioperf->read[i].min_resp / 1000,
		       (double) get_ioperf->read[i].max_resp / 1000,
		       (double) get_ioperf->write[i].ave_resp / 1000,
		       (double) get_ioperf->write[i].min_resp / 1000,
		       (double) get_ioperf->write[i].max_resp / 1000);

		/* レンジを使用しない場合、先頭要素しか
		 * 使用していないためforループを抜ける
		 */
		if (perf_start->use_range == 0) {
			break;
		}
	}


	read_kb = (double) get_ioperf->rbytes / 1024;
	write_kb = (double) get_ioperf->wbytes / 1024;
	total_kb = read_kb + write_kb;

	/* 転送量の表示 */
	printf("total transfer size     = %.1f KB (Read %.1f KB, Write %.1f KB)\n",
		total_kb, read_kb, write_kb);


	/* スループットの表示 */
	throughput = (double) (read_kb + write_kb) / perf_start->span;
	throughput_read = (double) read_kb / perf_start->span;
	throughput_write = (double) write_kb / perf_start->span;
	printf("throughput              = %.1f KB/sec (Read %.1f KB/sec, Write %.1f KB/sec)\n",
		throughput,
		throughput_read,
		throughput_write);

	/* I/O数の合計の表示 */
	total_io = get_ioperf->read_total_io +
		get_ioperf->write_total_io + get_ioperf->other_total_io;
	printf("total io                = %lu (Read %lu, Write %lu, Other %lu)\n", 
		total_io, get_ioperf->read_total_io,
		get_ioperf->write_total_io,
		get_ioperf->other_total_io);


	/* 最大同時I/O発行数の表示 */
	printf("max concurrent io       = %u\n", get_ioperf->max_cio_num);

	/* queue_depthを超えて保留したI/O要求数の表示 */
	printf("over queue_depth counts = %lu\n", get_ioperf->qdep_over_num);

	/* エラー数の出力 */
	printf("error                   = %lu\n", get_ioperf->err_num);

	printf("\n");

	return (0);
}

/*# ********************************************************************
HVR_PERF_GETコマンドの実行結果を判定し
適切なエラーメッセージを出力する

返り値
 0: HVR_PERF_GETコマンドが成功
 1: HVR_PERF_GETコマンドが失敗

ロック
 必須条件: 無し
 確保解放: 無し
 確保のみ: 無し
 解放のみ: 無し

特記事項
 HVR_PERF_GETコマンドで失敗した時にのみ呼び出す
***********************************************************************/
int
hvr_print_perf_get_err(
	int line_num,		/* i : 本関数を呼び出した箇所(ライン番号) */
	struct hvr_perf_get_arg *perf_get_arg, 
				/* i : 性能統計情報を格納した構造体 */
	int device_get_count)	/* i : HVR_PERF_GETコマンドに
				 *     指定したデバイス数 
				 */ 
{
	int i;
	char err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字バッファ */

	/* 全デバイスの結果を判定する */
	for (i = 0; i < device_get_count; i++) {
		
		if (perf_get_arg->deventry[i].rc != 0) {
			switch (perf_get_arg->deventry[i].rc) {
			case RC_ENOMEM:				/*P1020936*/
				/* メモリ不足 */
				fprintf(stderr,
					"KALVxxxx-E hvrperf: Cannot allocate memory. errcode=%d,%d,%d\n",
					RC_ENOMEM, 0, (FILEID + line_num));
				break;
				
			case RC_ENOENT:				/*P1020936*/
				/* デバイスが存在しない */
				fprintf(stderr,
					"KALVxxxx-E hvrperf: Specified device does not exist. %s\n",
					perf_get_arg->deventry[i].devname);
				break;

			case RC_EINVAL: 			/*P1020936*/
				/* STARTしていない */
			default:
				/* その他内部エラー */
				/*! その他エラー */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d", perf_get_arg->deventry[i].rc,
					 line_num, FILEID);
				fprintf(stderr,
					"KALVxxxx-E hvrperf: Error occurred. errcode=%s\n",
					err_string);
				break;
			}
			return (1);
		}
	}
	return (0);
}


/*# *******************************************************************
確保したデバイスリストの解放処理

返り値
 0 : 正常終了

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
**********************************************************************/
int
hvr_free_devlist(
	struct hvr_dev_list *head_disk) /* i : 解放する領域の先頭リスト */
{
	int i;
	struct hvr_dev_list *new_disk;

	while (head_disk != NULL) {
		new_disk  = head_disk;
		head_disk = new_disk->next;
		if (new_disk->repli == 1) {
			for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
				if (new_disk->vol_dev[i] != NULL) {
					free(new_disk->vol_dev[i]);
					new_disk->vol_dev[i] = NULL;
				}
			}
		}
		free(new_disk);
	}
	
	return (0);
}


/*# *******************************************************************
文字列が数字のみを含んでいる１文字以上の文字列であることをチェックする。

返り値
  0:	数字のみを含んでいる１文字以上の文字列である。
 -1:	数字のみを含んでいる１文字以上の文字列でない。

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
**********************************************************************/
int hvr_check_num_string(
	char *string)	/* i  : チェック対象の文字列 */
{
	int	i;
	int	len;
	int	is_digit;


	if (string[0] == '\0') {
		return (-1);
	}

	len = strlen(string);
	for (i = 0 ; i < len ; i++) {
		is_digit = isdigit(string[i]);
		if (is_digit == 0) {
			return (-1);
		}
	}

	return (0);
}
/*# *******************************************************************
文字列が１文字以上の文字をカンマで区切っている文字列、
またはカンマを含まない１文字以上の文字列である、ことをチェックする。

返り値
 0:	１文字以上の文字をカンマで区切っている文字列、またはカンマを
	含まない１文字以上の文字列である。
 -1:	１文字以上の文字をカンマで区切っている文字列でも、カンマを
	含まない１文字以上の文字列でもない。

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
**********************************************************************/
int
hvr_check_comma_separated(
	char *string,		/* i  : チェック対象の文字列   */
	int *out_value_num)	/*  o : stringに含まれる値の数 */
{
	char	*comma_ptr;
	char	*string_ptr;
	int	value_num;


	*out_value_num = 0;
	value_num = 0;


	if (string[0] == '\0') {
		return (-1);
	}
	
	/* 文字列の先頭から、カンマを探して文字列の妥当性を確認する。 */
	string_ptr = string;
	while (*string_ptr != '\0') {
		comma_ptr = strchr(string_ptr, ',');
		
		/* 最後の値に達したのでOKであることをリターンする。 */
		if (comma_ptr == NULL) {
			/* 値の数をカウントする。 */
			value_num++;
			
			*out_value_num = value_num;
			return (0);
		}
		
		/* 値がなく、次のカンマが現れたので、BADであることを
		 * リターンする。
		 */
		if (comma_ptr == string_ptr) {
			return (-1);
		}
		
		/* 値の数をカウントする。 */
		value_num++;
		
		/* カンマの次の文字に進む。 */
		string_ptr = comma_ptr + 1;
	}
	
	/* カンマの後ろに値がなく文字列が終わっているので、
	 * BADであることをリターンする。
	 */
	
	return (-1);
}
