/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/* P1010118 add file */

#ifndef _HVR_TRC_COMMON_H
#define _HVR_TRC_COMMON_H


#include <hvr_macros.h>
#define HVR_VERS_LEN		12	/* todo エラー対策のために */
//#include <hvr_replication_device.h>	/* Todo: HVR_VERS_LENの定義場所を考える */

#define HVR_INFO_RESERVED    4
	/* 独自トレース管理情報の予約領域サイズ */

#define HVR_TRC_INFO_SIZE    sizeof(struct hvr_trc_info)
	/* 独自トレース管理情報の全体サイズ */

/* 独自トレース全体の管理情報 */
struct hvr_trc_info {
	char		version[HVR_VERS_LEN];
			/* hvrdlのバージョン */
	char		reserved[HVR_INFO_RESERVED];
			/* 予約領域 */
	size_t		trc_size;
			/* 独自トレース全体のサイズ */
        unsigned int	trc_io;
			/* I/O面の個数 */
        unsigned int	hvr_info_size;
			/* hvrdlの管理情報のサイズ */
};

#define HVR_T_EMPTY				0x0000
	/* 独自トレースのレコードが空であることを示すID */

#define HVR_TRC_FOLLOWING_FLAG			0x8000
	/*! 継続トレースレコード */

#define HVR_TRCRPT_START_MSG	"hvrdl_trcrpt_start"
	/* hvrtrcrptからのTRC採取開始をキャラクタデバイスへ
	 * 通知するための文字列(eye catch)
	 */
#define HVR_TRCRPT_START_MSG_SIZE	19
	/* HVR_TRCRPT_START_MSGの文字数(終端文字を含む) */
#define HVR_TRCRPT_FD_UNMATCH	201
	/* hvrtrcrptのwriteで使用したファイルディスクリプタと
	 * readで使用したファイルディスクリプタが不一致だった
	 * 場合のリターンコード
	 */

#endif
