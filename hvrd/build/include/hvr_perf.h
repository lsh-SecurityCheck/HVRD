/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/* P1010118 add file */

/* 本ヘッダはコマンドとカーネル両方からinclude可能 */

#ifndef _HVR_PERF_H
#define _HVR_PERF_H

#ifdef __KERNEL__
#include <linux/time.h>
#endif /* __KERNEL__ */

#ifdef __KERNEL__
#include "hvr_replication_device.h"
#endif /* __KERNEL__ */

#define HVR_PERF_MIN_SPAN	1	/* スパン最小値 */
#define HVR_PERF_MAX_SPAN	600	/* スパン最大値 */
#define HVR_PERF_MIN_COUNT	1	/* 繰り返し回数最小値 */
#define HVR_PERF_MAX_COUNT	65536	/* 繰り返し回数最大値 */
#define HVR_PERF_MIN_BORDER	1024	/* 境界値(バイト単位)最小値 */
#define HVR_PERF_MAX_BORDER	(16 * 1024 * 1024 - 512)
					/* 境界値(バイト単位)最大値 */

#define HVR_PERF_BORDER_NUM	3	/* 指定する境界値の数 */
#define HVR_PERF_RANGE_NUM	(HVR_PERF_BORDER_NUM + 1)
					/* 境界数 */
#define HVR_PERF_DEFAULT_SPAN	1	/* スパンデフォルト値 */
#define HVR_PERF_DEFAULT_COUNT	1	/* 繰り返し回数デフォルト値 */

#define HVR_PERF_MAXWIDTH	64	/* 各表示項目の最大幅長 */
#define HVR_PERF_FMT_MAXWIDTH	256	/* １行の表示形式最大幅長 */

#define HVR_PERF_IO_SUCCESS	0	/* I/Oが成功 */
#define HVR_PERF_IO_ERROR	1	/* I/Oが失敗 */

/* hrdevロックをかけた状態で呼び出さなければならない */
/* 指定デバイスが性能統計情報採取中であるかどうかを判定するマクロ */
#define HVR_PERF_DEVICE(hrdev) \
	((hrdev->perf_info == NULL) ? 0 : 1)

/* 指定hcmndが性能統計情報採取対象であるかどうかを判定するマクロ */
/* #define HSDRVL_PERF_HCMND(hdev, hcmnd)		\ */
/* 	((hcmnd->perf_issue_time.tv_sec != 0) ||	\ */
/* 	 (hcmnd->perf_retry_issue_time.tv_sec != 0)) 	  */

/* 指定hcmndのI/O発行時刻を求めるマクロ */
/*#define HSDRVL_PERF_GET_ISSUETIME(hcmnd)		\ */
/*	((hcmnd->perf_retry_issue_time.tv_sec != 0) ?	\ */
/*		&hcmnd->perf_retry_issue_time :		\ */
/*		((hcmnd->perf_issue_time.tv_sec != 0) ?	\ */
/*		&hcmnd->perf_issue_time : NULL))	  */

/* 指定rpl_cmndが性能統計情報採取対象であるかどうかを判定するマクロ */
/* リトライについては現時点では考慮しない */
#define HVR_PERF_RPL_CMND(hrdev, rpl_cmnd)		\
		(rpl_cmnd->perf_issue_time.tv_sec != 0)

/* rpl_cmndのI/O発行時刻を求める。リトライについては現時点では考慮しない */
#define HVR_PERF_GET_ISSUETIME(rpl_cmnd)			\
		((rpl_cmnd->perf_issue_time.tv_sec != 0) ?	\
		 &rpl_cmnd->perf_issue_time : NULL)

/* READ/WRITE毎のIOPS,Responce情報構造体 */
struct hvr_perf_entry {
	unsigned long io_count[HVR_PERF_MAX_SPAN + 1];
					/* 1秒ごとのI/O数 +1はバグ解析用予備 */
	unsigned long total_io;		/* 合計I/O数 (ドライバ内では使用しない) */
	unsigned long max_iops;		/* 1秒あたりの最大I/O数 (ドライバ内では使用しない) */
	unsigned long ave_iops;		/* 1秒あたりの平均I/O数 (ドライバ内では使用しない) */
	unsigned long max_resp;		/* 最長レスポンス時間(usec) */
	unsigned long min_resp;		/* 最短レスポンス時間(usec) */
	unsigned long total_resp;	/* 合計レスポンス時間(usec) */
	unsigned long ave_resp;		/* 平均レスポンス時間(usec) (ドライバ内では使用しない) */
};

/* 性能統計情報 */
struct hvr_io_perf {
	struct hvr_perf_entry read[HVR_PERF_RANGE_NUM];		/* Read用 */
	struct hvr_perf_entry write[HVR_PERF_RANGE_NUM];	/* Write用 */
	unsigned long err_num;	/* エラー発生回数 */
	unsigned long qdep_over_num;
	/* queue_depthを超えたためblock層からの
	 * I/O要求発行を保留した回数
	 */
	/* I/Oの最大同時発行数 */
	unsigned int max_cio_num;	/* READのI/O発行数 (ドライバ内では使用しない) */
	unsigned long read_total_io;	/* WRITEのI/O発行数 (ドライバ内では使用しない) */
	unsigned long write_total_io;	/* READ/WRITE以外のI/O発行数 (ドライバ内では使用しない) */
	unsigned long other_total_io;	/* READ/WRITE以外のI/O発行数 */
	unsigned long rbytes;		/* readバイト数 */
	unsigned long wbytes;		/* writeバイト数 */
};

/* hvdevに格納する性能統計情報構造体 */
struct hvr_perf_info {
	HVR_TIMESPEC_T span_start_time;
					/* GET開始時刻 */
	unsigned int span;		/* 一回のGET時間(秒) */
	unsigned int use_range;		/* I/O長別に採取をするかどうか */
	unsigned int border[HVR_PERF_BORDER_NUM];
					/* I/O長境界値 (バイト単位) */
	unsigned int start_pid;		/* HVR_PERF_STARTコマンド実行PID */
	struct hvr_io_perf ioperf;	/* 統計情報 */
};

/* HVR_PERF_STARTコマンド用のデバイス情報構造体 */
struct hvr_perf_start_arg_deventry {
	char devname[HVR_MAX_DEVNAME + 1];
				/* 統計情報採取開始対象のデバイス名 */
	int rc;			/* エラーコード */
};

/* HVR_PERF_STARTコマンド用構造体 */
struct hvr_perf_start_arg {
	unsigned int span;	/* 統計間隔(秒) */
	unsigned int use_range;	/* レンジを使用するかどうか
				 * 1: 使用する 0: 使用しない
				 */
	unsigned int border[HVR_PERF_BORDER_NUM];
				/* 境界値(バイト) */
	int deventry_count;
	struct hvr_perf_start_arg_deventry deventry[1];
};

/* HVR_PERF_GETコマンド用のデバイス情報構造体 */
struct hvr_perf_get_arg_deventry {
	char devname[HVR_MAX_DEVNAME + 1];
					/* 統計情報採取対象のデバイス名 */
	char rpl_devname[HVR_MAX_DEVNAME + 1];
	struct hvr_io_perf ioperf;	/* 採取する統計情報 */
	int rc;				/* エラーコード */
};

/* HVR_PERF_GETコマンド用構造体 */
struct hvr_perf_get_arg {
	int deventry_count;
	struct hvr_perf_get_arg_deventry deventry[1];
};

/* hvrperfコマンド内部構造体 */
struct hvr_dev_list {
	char devname[HVR_MAX_DEVNAME + 1];	/* 指定(構成)デバイス名 */
	int fd;					/* /proc/デバイスファイルのfd */
	int repli;				/* レプリケーション用擬似デバイスか否か */
	struct hvr_perf_get_arg get_arg;	/* GET用構造体 */
	struct hvr_dev_list *vol_dev[HVR_RPL_MAX_DEV];	/* レプリの場合の構成デバイス */
	struct hvr_dev_list *next;
};

#ifdef __KERNEL__
extern int hvr_perf_io(struct hvr_rpl_device *hrdev, struct hvr_rpl_cmnd *rpl_cmnd, int result);
extern int hvr_perf_start_device(struct hvr_perf_start_arg_deventry *start_buf, struct hvr_perf_start_arg *start_arg);
extern int hvr_perf_get_device(struct hvr_perf_get_arg_deventry *get_buf, struct hvr_perf_get_arg *get_arg);
extern int hvr_get_elpsd_time(struct timespec64 *now_time, struct timespec64 *old_time, unsigned long *usec);

#endif /* __KERNEL__ */

#endif /* _HVR_PERF_H */
