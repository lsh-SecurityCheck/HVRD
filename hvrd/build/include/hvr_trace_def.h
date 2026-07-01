/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/* P1010118 add file */

#ifndef _HVR_TRACE_H_DEF
#define _HVR_TRACE_H_DEF


#ifdef __KERNEL__
#include <asm/atomic.h>
#include <linux/cdev.h>
#endif /* __KERNEL__ */
#include <hvr_trace_common.h>

#define HVR_TRC_DEVICENAME			"hvrtrc"
	/* 独自トレース用デバイスのデバイスファイル名 */
#define HVR_TRC_IFDEVNAME_FOR_LOOKUP		"/dev"
	/* キャラクタデバイスの親ディレクトリ */

#define HVR_TRC_FILE_MODE	0644
	/* 独自トレースのファイルのパーミッション */

#define HVR_TRC_REC_SIZE	32
	/* トレースレコードのサイズ */
#define HVR_TOP_TRC_SIZE	22
	/* 先頭トレースレコードに格納できるトレースのサイズ */
#define HVR_FOLLOWING_TRC_SIZE	30
	/* 継続トレースレコードに格納できるトレースのサイズ */

#define HVR_MAX_TRC_SIZE 	1024
        /* 最大トレースデータサイズ
         * １つのトレースデータを格納するトレースレコード群の最大バイト数
         */

#define HVR_LIMIT_TRC_QDEPTH	64
	/* I/O面はqueue_depthに比例したサイズとするが、
	 * I/O面が大きくなりすぎるので64を上限とする。
	 */

#define HVR_TRCBUF_TYPE_NUM	2
	/* トレース面種類の数 */

/* トレースヘッダ構造体 */
struct hvr_trc_header {
	int		kind;
			/* トレース面を識別する値 */
	int		record_size;
			/* トレースレコードのサイズ */
	unsigned char*	trcbuf_addr;
			/* トレース面のアドレス */
	union		offset {
			int trcbuf_offset;
#ifdef __KERNEL__
			atomic_t trcbuf_offset_at;
#endif /* __KERNEL__ */
	} off;
			/* 次に出力するべきトレース面の先頭アドレスからの
			 * オフセット
			 * trcbuf_offset_at: I/O面におけるオフセット
			 * trcbuf_offset: それ以外の面におけるオフセット
		 	 */
	int		trcbuf_size;
			/* トレース面の物理サイズ */
	int		trcbuf_logical_size;
			/* トレース面の論理サイズ */
	unsigned char	filled_init_trc;
			/* 初期処理面に残領域があるか否かを示すフラグ */
};

/* 先頭トレースレコード */
struct hvr_top_element {
	unsigned short	id;
			/* トレース識別子(0x0000～0x7fff) */
	unsigned char	data[HVR_TOP_TRC_SIZE];      
			/* トレースデータ */
	int		sec;                     
			/* トレース書込み時間(Epochからの経過秒) */
	int		usec;
			/*  トレース書込み時間(マイクロ秒) */
};

/* 継続トレースレコード */
struct hvr_following_element {
	unsigned short	id;
			/* トレース識別子(0x8000) */
	unsigned char	data[HVR_FOLLOWING_TRC_SIZE];
			/* トレースデータ */
};

/* トレースレコード共用体 */
union hvr_trc_record {
	struct hvr_top_element		te;
					/*! 先頭トレースレコード */
	struct hvr_following_element	fe;
					/*! 継続トレースレコード */
};

/* 独自トレースの面種別 */
#define HVR_TRC_MAIN_INIT	0
	/*! トレース面が主要初期処理面であることを示す値 */
#define HVR_TRC_MAIN		1
	/*! トレース面が主要処理面であることを示す値 */
#define HVR_TRC_IOERR_INIT	2
	/*! トレース面がI/Oエラー初期面であることを示す値 */
#define HVR_TRC_IOERR	3
	/*! トレース面がI/Oエラー面であることを示す値 */
#define HVR_TRC_IO		4
	/*! トレース面がI/O面であることを示す値 */

/* 独自トレースIDと独自トレース用構造体は
 *  hvr_trace_data.hに定義している
 */


#ifdef __KERNEL__

/* トレース採取用キャラクタデバイスの管理用構造体 */
struct hvr_trace_chrdev {
	dev_t hvrtrc_devno;	/* /dev/hvrtrcのデバイス番号 */
	struct cdev chrdev;	/* /dev/hvrtrcのキャラクタデバイスの管理構造体 */
};

#endif /* __KERNEL__ */

#endif	/* _HVR_TRACE_DEF_H */
