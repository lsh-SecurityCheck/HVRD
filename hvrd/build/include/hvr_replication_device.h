/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#ifndef __HVR_REPLICATION_DEVICE_H_
#define __HVR_REPLICATION_DEVICE_H_

#include <linux/spinlock.h>
#include <linux/blk-mq.h>
#include <linux/interrupt.h>
#include <linux/wait.h>			/*P1021210*/
#include <linux/completion.h>					/*P1021520*/
#include <linux/kthread.h>					/*P1021520*/
#include <linux/atomic.h>					/*P1021520*/
#include "hvr_base.h"
#include "hvr_cluster.h"
#include "hvr_clu_param.h"		/*P1021130*/
#include "hvr_macros.h"
#include "hvr_hab.h"			/*P1010122*/

#define HVR_EYECATCH_LEN 16
#define HVR_MAX_DEVPATH 1024
/* P1010118 delete */
#define HVR_MAX_HW_QUEUES 32

#define HVR_HOST_PER_VOL 2

#define HVR_RPL_EYECATCH_LEN	64	/* 管理領域共通部アイキャッチの長さ */
#define HVR_VERS_LEN		12	/* バージョン名の長さ */
/* P1010123 delete */

/* 管理領域パーティションの最小サイズ(20MB) */	/*P1010126*/
#define	HVR_MIN_PARTSIZE	0x1400000	/*P1010126*/

/* 管理領域サイズ(1.5MB) */
#define	HVR_MNG_PARTSIZE_SECTOR	0xC00

/* hvr_rplmng_header構造体のアイキャッチ */
#define HVR_MNGHEADER_EYECATCH	"Hitachi Volume Replication Driver"
#define	HVR_MNGAREA_NUM		2	/* 管理領域の面数 */
#define	HVR_MNG_VERSION		26	/* 管理領域のバージョン */    /*P1010502*//*P1020808*/
                                        /*   1: ～01-00       */    /*P1010502*/
					/*   2: 01-01       */    /*P1010502*//*P1020808*/
					/*  10: 01-02～	*/	/*P1020808*/
					/*  26: 01-02 (差分同期サポート)～	*/	/*P1021186*/
#define	HVR_MNG_VERSION_0101	2	/*P1020808*/
#define	HVR_MNG_VERSION_0102	10	/*P1020808*/
#define HVR_MNG_VERSION_0102_1	26	/*P1021186*/
//#define	HVR_MNG_MIN_VERSION	1	/* 管理バージョン最小値 */
#define	HVR_TABLE_SECTOR	3	/* テーブルセクタ数 */
/*P1010450 begin*/
#define HVR_RPLMNG_DIRTY_SECTOR 1	/* dirty領域のセクタ数 */
#define HVR_RPLMNG_RESERVE	761	/* dirty領域と差分bitmapの間の
					 * 予備領域のセクタ数 */
#define HVR_RPLMNG_DIRTY_START_SECTOR (HVR_TABLE_SECTOR * HVR_MNGAREA_NUM)
					/* 管理領域先頭からdirty領域先頭までのセクタ数 */
#define HVR_RPLMNG_BITMAP_START_SECTOR (HVR_RPLMNG_DIRTY_START_SECTOR + \
					HVR_RPLMNG_DIRTY_SECTOR + \
					HVR_RPLMNG_RESERVE)
					/* 管理領域先頭から差分bitmap先頭までのセクタ数 */
/*P1010450 end*/

#define HVR_FROM_NO_DELETE	0x0	/* enable処理からの呼び出し */
#define HVR_FROM_DELETE		0x1	/* delete処理からの呼び出し *//*P1010118*/
//#define HVR_FROM_DELETE_NFLG	0x2	/* delete -n処理からの呼び出し */

/* configオペレーションとreconnect configオペレーションの識別用定数 */
#define HVR_CONFIG		0	/* config時 */		/*P1021501*/
#define HVR_RECONNECT_CONFIG	1	/* reconnect時 */	/*P1021501*/

/* struct hvr_vol_deviceのrepli_enableの値 */
#define	HVR_STATUS_DISABLE		0
#define	HVR_STATUS_ENABLE		1

#define HVR_IO_DO_RETRY			0
#define HVR_IO_NORETRY			1
#define HVR_IO_RETRYOUT			2
#define HVR_IO_CANCELED			3 /* IO終了処理による強制終了 *//*P1020833*/
#define HVR_IO_RETRYOUT_WHILE_IOCANCEL	4 /* IO強制終了処理中にリトライ上限回数に達した *//*P1020833*/
#define HVR_IO_DO_RETRY_REALLOC_REQ	5 /* リトライ可(ただしリセット中のためrequestの解放および再確保要)*/

/*P1020833 begin*/
/*rcmndのp_io_cancel_flag_remoteの値*/
#define HVR_RCMND_IOC_NONE			0	/*IO強制終了処理中に完了したIOではない*/
#define HVR_RCMND_IOC_IODONE			1	/*IO強制終了処理中にセカンダリからIO完了が報告されたIO*/
#define HVR_RCMND_IOC_TIMEOUT			2	/*IO強制終了処理中にタイムアウトしたIO*/
/*P1020833 end*/

/* rcmndのメモリプールがrcmndの領域を最低限保持する数 */
#define HVR_MEMPOOL_MIN_NUM_RCMND	32

/* メモリプールに事前確保するページの組の数 */
#define HVR_MEMPOOL_MIN_NUM_PAIRPAGES	2048
#define HVR_MEMPOOL_NUM_PAGES_ORDER	1

/* hvr_recv_pkt_mngのメモリプールが
 * hvr_recv_pkt_mngの領域を最低限保持する数
 */
#define HVR_MEMPOOL_MIN_NUM_RX_PKT_MNG	512
/* 受信パケットのヘッダのメモリプールが
 * 領域を最低限保持する数
 */
#define HVR_MEMPOOL_MIN_NUM_RX_PKT_HDR	512

/* ディスク上の管理領域の各ブロック数 */
#define HVR_RPLMNG_HEADER_BLK_COUNT (HVR_ROUND_UP(sizeof(struct hvr_rplmng_header), \
					 HVR_BLKSIZE) / HVR_BLKSIZE)
#define HVR_RPLMNG_CONFIG_BLK_COUNT (HVR_ROUND_UP(sizeof(struct hvr_rplmng_config), \
					 HVR_BLKSIZE) / HVR_BLKSIZE)
#define HVR_RPLMNG_STATE_BLK_COUNT  (HVR_ROUND_UP(sizeof(struct hvr_rplmng_state), \
					 HVR_BLKSIZE) / HVR_BLKSIZE)

#define HVR_SEQNO_LEFT_LARGE(seqno1,seqno2) \
	(typecheck(unsigned int, seqno1) && \
	 typecheck(unsigned int, seqno2) && \
	 ((int)(seqno2) - (int)(seqno1) < 0))

/* 管理領域先頭から管理テーブルまでのオフセット [セクタ] */
#define HVR_RPLMNG_TBL_OFFSET	(128 * 1024 / 512)
#define HVR_RPLMNG_AREA		2	/* 管理領域の面の数 AB面 */
#define HVR_RPLMNG_ONE_BLK_COUNT (HVR_RPLMNG_HEADER_BLK_COUNT + HVR_RPLMNG_CONFIG_BLK_COUNT + HVR_RPLMNG_STATE_BLK_COUNT)
#define HVR_RPLMNG_A_STAT_OFFSET	2	/* 管理領域A面の状態情報ブロックの先頭位置 *//*P1020690*/

/* 管理領域の終了位置の128KBバウンダリ */
#define HVR_SECTOR_128KB		256
/* 管理領域の開始位置の1MBバウンダリ */
#define HVR_SECTOR_1MB			2048

/* レプリケーション擬似デバイスの状態 */
#define HVR_RPL_STATE_STALE		0
#define HVR_RPL_STATE_SYNC		1
#define HVR_RPL_STATE_SYNCING		2

/* レプリケーション擬似デバイスを構成するEBSの状態 */
#define HVR_RPL_VOLSTATE_NONE		0
#define HVR_RPL_VOLSTATE_SYNC		1
#define HVR_RPL_VOLSTATE_STALE		2

/* 動作制御オプションのデフォルト値 */
#define HVR_RPL_SELF_RECV_DEFAULT	1	/* 自己整合性回復機能は有効 */
#define HVR_RPL_SELF_RECV_SZ_DEFAULT	100	/* dirty部位をとして記録する容量の上限値は100MB */
#define HVR_RPL_DIFF_SYNC_DEFAULT	1	/* 差分同期機能は有効 *//*P1010138*/
#define HVR_RPL_DIFF_THOLD_DEFAULT	100	/* 不一致部位の記録を打ち切る閾値は100% */
#define HVR_RPL_AUTO_ONLINE_DEFAULT	0	/* 自動オンライン機能は無効 */
#define HVR_RPL_CFG_ON_REPLICA_DEFAULT	0	/* 複製先ミラー構成機能は無効 */

/* online_inprogressの値 */
#define HVR_ONLINE_INPROGRESS_OFF	0	/* オンライン処理中ではない */
#define HVR_ONLINE_INPROGRESS_ON_RPL	1	/* hvrrepliコマンドによるオンライン処理中である */
#define HVR_ONLINE_INPROGRESS_ON_HAB	2	/* habchdevコマンドによるオンライン処理中である *//*P1010122*/

#define HVR_RPLMNG_1VOL_CREATE		0	/* 1vol指定でhvrRをcreateした */
#define HVR_RPLMNG_2VOL_CREATE		1	/* 2vol指定でhvrRをcreateした */

#define HVR_RPL_ACT_OFFLINE		0	/* offline */
#define HVR_RPL_ACT_ONLINE_PRIMARY	1	/* online-primary */
#define HVR_RPL_ACT_ONLINE_SECONDARY	2	/* online-secondary */
#define HVR_RPL_ACT_ONLINE_STANDBY	3	/* online-standby */
#define HVR_RPL_ACT_ONLINE_DISABLE	4	/* online-disable */

#define HVR_RPL_IOPERM_OK		0
#define HVR_RPL_IOPERM_NG		1

#define HVR_RPL_UNMATCH_OFF		0
#define HVR_RPL_UNMATCH_ON		1

#define HVR_RPL_DELETED_OFF		0	/* 擬似デバイス未削除 */
#define HVR_RPL_DELETED_ON		1	/* 擬似デバイス削除済み */

#define HVR_RPL_IO_NOT_COMPLETE		0	/* 擬似デバイスへのIO未完了 */
#define HVR_RPL_IO_COMPLETE		1	/* 擬似デバイスへのIO完了済み */

/* P1010118 begin */
/* blockadeの値 */
#define HVR_RPL_UNBLOCKADE		0
#define HVR_RPL_BLOCKADE		1
/* P1010118 end */

#define HVR_RPL_LAST_CLOSE_OFF		0	/* close処理中ではない P1020840*/
#define HVR_RPL_LAST_CLOSE_ON		1	/* close処理中 P1020840*/

/* 1デバイス当たりに確保するマイナー番号数。*/			/*P0000025*/
#define	HVR_MINORS_PER_DEVICE	256				/*P0000025*/

/* I/Oパケットの受信およびWrite用のページ関連の定義 */
#define HVR_MAX_RECV_SEGMENT 			256	   /* 最大個数 */
#define HVR_RECV_SEG_PAGE_ORDER			3	   /* 2^3 PAGE */
#define HVR_MAX_RECV_SEG_SIZE	\
	(PAGE_SIZE << HVR_RECV_SEG_PAGE_ORDER)	   /* セグメントサイズ */

/* 管理領域更新専用のrcmndが使用中が否かを示す値 */
#define HVR_RPLMNG_RCMND_FREE		0	/* 未使用 */
#define HVR_RPLMNG_RCMND_INUSE		1	/* 使用中 */

/* hvr_dirty_areasのバッファ領域を示す配列の添え字 */
#define HVR_DIRTY_RCDAREA_MASTER	0	/* メモリ上の最新のdirty領域 */
#define HVR_DIRTY_RCDAREA_ON_VOL	1	/* ボリュームに反映された内容と同じdirty領域 */
#define HVR_DIRTY_RCDAREA_IOBUF		2	/* 最新のdirty領域をボリュームに書き込むための一時I/Oバッファ */

/* dirtyレコード領域の最大レコード数 */
#define HVR_DIRTY_RECORD_NUM		63

/* 差分ビットマップの最大bit数 */
#define HVR_BITMAP_MAX_BIT_NUM	(512 * 1024 * 8)

/*P1021118 begin*/
/* 差分ビットマップの1IOあたりの最大長 */
#define HVR_UPD_BITMAP_SIZE (256 * 1024)

/* 差分ビットマップの2回目書き込み時のオフセット [セクタ] */
#define HVR_UPD_BITMAP_OFFSET (256 * 1024 / 512)
/*P1021118 end*/

/* LBAから差分ビットマップのオフセット(ビット単位)に変換するマクロ */
#define HVR_LBA_CONV_TO_BITMAP_BIT_OFFSET(lba, unitsize) \
	(lba * HVR_BLKSIZE / unitsize)

/* 差分ビットマップのビットがONかどうかを判定するマクロ */
#define HVR_BITMAP_BIT_IS_ON(byte, target_bit) \
	(byte & (1 << (7 - target_bit)))

/* 差分ビットマップのビットをONに設定するマクロ */
#define HVR_BITMAP_BIT_SET_ON(byte, target_bit) \
	(byte |= (1 << (7 - target_bit)))

/* 差分ビットマップのビットをOFFに設定するマクロ */
#define HVR_BITMAP_BIT_SET_OFF(byte, target_bit) \
	(byte &= ~(1 << (7 - target_bit)))

/*P1010123 begin */
/* レプリケーション管理領域から管理テーブルまでのオフセット [セクタ] */
#define HVR_RPLMNG_TBL_OFFSET	(128 * 1024 / 512)

/* レプリケーション管理領域からdirty領域までのオフセット [セクタ] */
#define HVR_RPLMNG_DIRTY_OFFSET	(131 * 1024 / 512)

/* レプリケーション管理領域から予約領域までのオフセット [セクタ] */	/*P1020808*/
#define HVR_RPLMNG_PAD_OFFSET (HVR_RPLMNG_DIRTY_OFFSET + (HVR_RPLMNG_DIRTY_SIZE / 512))	/*P1020808*/

/* レプリケーション管理領域から差分bitmap領域までのオフセット [セクタ] */
#define HVR_RPLMNG_BITMAP_OFFSET	(512 * 1024 / 512)

/* dirty領域のサイズ [バイト] */
#define HVR_RPLMNG_DIRTY_SIZE (512)

/* 差分ビットマップ領域のサイズ [バイト] */
#define HVR_RPLMNG_DIFF_SIZE  (512 * 1024)

/* 予約領域のサイズ [バイト] */				/*P1020808*/
#define HVR_RPLMNG_PAD_SIZE ((380 * 1024) + 512)	/*P1020808*/

/* レプリケーション管理領域サイズ [セクタ] */
#define HVR_RPLMNG_AREA_SIZE	(1024 * 1024 / 512)

/* レプリケーション管理領域エリア全体の最大サイズ [バイト] */
#define HVR_RPLAREA_ALL_SIZE	(1024 * 1024 * 2)
/*P1010123 end */

/* 管理領域クリア時の1回あたりの最大サイズ */
#define HVR_CLEAR_MNG_MAX_IOSIZE	(256 * 1024)

/* start_lbaとend_lbaで指定されたI/O範囲の全範囲が
 * src_start_lbaとsrc_end_lbaで示されるI/O範囲に含まれるかを判定するマクロ
 * 全範囲が含まれる場合は真
 */
#define HVR_INCLUDE_WRITE_PART(						\
	start_lba, end_lba, src_start_lba, src_end_lba) 		\
	((start_lba >= src_start_lba) && (start_lba < src_end_lba) &&	\
	 (end_lba > src_start_lba) && (end_lba <= src_end_lba))

/* 指定したI/O範囲が重複しているかどうかを判定するマクロ
 * 重複していない場合は真
 */
#define HVR_CHECK_RPLMNG_CONFLICT(			\
	start_lba, end_lba, src_start_lba, src_end_lba)	\
	(((end_lba) <= (src_start_lba)) || ((start_lba) >= (src_end_lba)))	/*P1020483*/

/* Write時に差分ビットマップ領域に書き込む１回あたりの最大サイズ */
#define HVR_DIFF_MAX_IOSIZE	(32 * 1024)

/* dirtyレコードで管理する1ブロックのサイズ */
#define HVR_DIRTY_UNIT_SIZE	(128 * 1024)

/* online処理におけるhvr_wait_for_vol_write_completion() 関数タイムアウト監視時間最小値 */
#define HVR_VOL_WRITE_WAIT_TIMEOUT_MIN_SEC	60U		/*P1020766*/

/* dirtyレコード内のdirty部位開始位置情報を
 * 1ブロック512バイト単位のLBAに変換するマクロ 
 */
#define HVR_DIRTYLBA_CONV_TO_BLKLBA(d, b) {	\
	b = 0;					\
	b += ((unsigned long long)d[0] << 48);	\
	b += ((unsigned long long)d[1] << 40);	\
	b += ((unsigned long long)d[2] << 32);	\
	b += ((unsigned long long)d[3] << 24);	\
	b += ((unsigned long long)d[4] << 16);	\
	b += ((unsigned long long)d[5] << 8);	\
}

/* dirtyレコード内のdirty部位長さ情報を
 * 1ブロック512バイト単位のブロック数に変換するマクロ
 */
#define HVR_DIRTYLEN_CONV_TO_BLKLEN(d, b) {	\
	b = 0;					\
	b += ((unsigned long long)d[0] << 16);	\
	b += ((unsigned long long)d[1] << 8);	\
}

/* LBAをdirtyレコードのdirty部位開始位置情報に変換するマクロ */
#define HVR_BLKLBA_CONV_TO_DIRTYLBA(b, d) {	\
	d[0] = (b >> 48) & 0xff;		\
	d[1] = (b >> 40) & 0xff;		\
	d[2] = (b >> 32) & 0xff;		\
	d[3] = (b >> 24) & 0xff;		\
	d[4] = (b >> 16) & 0xff;		\
	d[5] = (b >> 8) & 0xff;			\
}

/* ブロックサイズ(512B)をdirtyレコードのdirty部位長さ情報に変換するマクロ */
#define HVR_BLKLEN_CONV_TO_DIRTYLEN(b, d) {	\
	d[0] = (b >> 16) & 0xff;		\
	d[1] = (b >> 8) & 0xff;			\
}

/*P1020786 begin */
/* seqnoを比較するマクロ   */
/* true:seqno1>seqno2, false:seqno1<=seqno2 */
#define HVR_SEQNO_LEFT_LARGE(seqno1,seqno2) \
	(typecheck(unsigned int, seqno1) && \
	 typecheck(unsigned int, seqno2) && \
	 ((int)(seqno2) - (int)(seqno1) < 0))
/*P1020786 end */

/* hvr_rpl_cmndのrequestの参照状態(req_refcount)のビットマップ */
enum req_refcount_state {
	HVR_RCMND_REQ_RCNT_ST_REQ_FREE = 0x0,		/* requestを参照していない */
	HVR_RCMND_REQ_RCNT_ST_EBS1_IO = 0x1,		/* EBS1へIOを発行中 */
	HVR_RCMND_REQ_RCNT_ST_EBS2_IO = 0x2,		/* EBS2へIOを発行中 */
	HVR_RCMND_REQ_RCNT_ST_KTHD_SENDMSG = 0x4,	/* パケット送信kthdのsendmsgを実行中 */
	HVR_RCMND_REQ_RCNT_ST_UPDATE_MRMNG = 0x8	/* 管理領域更新 */
};

enum rcmnd_rplmng_update_flag {
	HVR_RMNG_UPD_NONE = 0x0,		/* 管理領域を更新していない */
	HVR_RMNG_UPD_RPL_DEV_STATUS = 0x1,	/* rpl_dev_status(sync,stale化)更新要求 */
	HVR_RMNG_UPD_DIFF_BITMAP = 0x2,		/* 差分bitmap更新要求 */
	HVR_RMNG_UPD_DIRTY = 0x4,		/* dirty更新要求 */
	HVR_RMNG_UPD_ISSUE_IO_AFTER_UPD = 0x8,	/* 管理領域更新後IO発行 */
	HVR_RMNG_UPD_CMP_IO_AFTER_UPD = 0x10,	/* 管理領域更新後IO完了 */
	HVR_RMNG_UPD_DIRTY_CLEAR = 0x20		/* dirty領域クリア要求 *//*P1021040*/
};

/* hvr_rpl_cmndのioseqを使用するか否か*/
#define HVR_RCMND_IOSEQ_USE        	0	/* ioseqで管理する(標準) */
#define HVR_RCMND_IOSEQ_NO_USE          1	/* ioseqで管理しない */

/* どのIOを完了状態に設定するかを示すフラグ(複数指定可) */
#define HVR_IODONE_TYPE_NONE		0x0		/* フラグ未指定(不正) */
#define HVR_IODONE_TYPE_VOL_LOCAL	0x1		/* ローカルボリューム */
#define HVR_IODONE_TYPE_VOL_REMOTE	0x2		/* リモートボリューム */
#define HVR_IODONE_TYPE_RPLMNG		0x4		/* 管理領域IOの完了処理 */
#define HVR_IODONE_TYPE_INVALID		0x8		/* 無効値(不正) */

/* dirty領域の更新要否を示す戻り値 */
#define HVR_RC_NO_NEED_UPDATE_DIRTY	0x0	/* dirty領域の更新無しにI/Oを発行可能 */	/*P1020824*/
#define HVR_RC_WAIT_COMPLETION_OF_DIRTY	0x1	/* dirty領域を更新中のI/Oの完了後に発行可能 */	/*P1020824*/
#define HVR_RC_UPDATE_DIRTY_BEFORE_IO	0x2	/* dirty領域更新が必要 */	/*P1020824*/

/* 差分ビットマップの更新要否を示す戻り値 */
#define HVR_RC_DIFF_NO_UPD		0x0	/* 差分ビットマップの更新無しにI/Oを発行可能 */
#define HVR_RC_DIFF_UPD_AFTER_IO	0x1	/* 差分ビットマップを更新中のI/Oの完了後に発行可能 */
#define HVR_RC_DIFF_UPD			0x2	/* 差分ビットマップ更新が必要 */


/*P1020808 begin*/
/* 管理領域クリアの対象エリア */
#define HVR_CLEAR_MNGBLK		0x01	/* 管理ブロック */
#define HVR_CLEAR_DIRTY			0x02	/* dirty領域 */
#define HVR_CLEAR_BITMAP		0x04	/* 差分ビットマップ領域 */
#define HVR_CLEAR_PAD			0x08	/* dirtyと差分の間の予約領域 */
#define HVR_CLEAR_ALL			0x0f	/* 全面 */
/*P1020808 end*/

/* P1010126 begin */
/* パーティションの先頭セクタ 無効値 */
#define HVR_PART_INVALID_START		-1
/* パーティションサイズ 無効値 */
#define HVR_PART_INVALID_SIZE		-1
/* P1010126 end */

/* device_or_partitionの指定値 */
#define HVR_MNG_KIND_NONE		0
#define HVR_MNG_KIND_DEVICE		1
#define HVR_MNG_KIND_PARTITION		2

/* HVRDのドライバから擬似デバイスのRequest Queueへ発行した
 * requestであるかを区別するためのフラグ(01-01ではPRV_INは未使用)
 */
#define HVR_REQ_PRV_IN	(REQ_OP_DRV_IN  | REQ_DRV)
#define HVR_REQ_PRV_OUT (REQ_OP_DRV_OUT | REQ_DRV)

/* 擬似デバイスのオンライン化時にIOシーケンス番号を増加させる値 */	/*P1020726*/
#define HVR_IOSEQ_INC_RDEV_ONLINE	0x10000	

/* タイムアウト未設定(requestのタイムアウトに設定可能な最大値。		P1020997
 * 事実上のタイムアウト無効) 						P1020997*/
#define HVR_BLK_NO_TIMEOUT_VALUE	UINT_MAX

/* リセット要求後のタイムアウト時間。
 * タイムアウトをした場合は、必要に応じてより強度の高いリセットでIO中断を要請する。
 *   ・リセット要求済でIOタイムアウトの場合、NVMeドライバはController Reset実行し
 *   　強制的に実行中の全てのIOを中断させる。
 *   ・NVMeドライバがNVMe aclの上限等によりAbort Commnadを発行できていなかった場合
 *   　NVMeドライバは、このタイムアウト時に改めてAbort Commnadを要求する。 */
#define HVR_IO_RESCUE_TIMEOUT	msecs_to_jiffies(200)		    /*P1021177*/

/*P1021044 begin*/
/* NVMeドライバ内部でのrequestのリトライ処理を抑制するために、
 * request.cmd_flagsでONにするビット列 */
#define HVR_REQ_FAILFAST		REQ_FAILFAST_MASK

/*P1021305 begin*/
/* 管理領域IO発行時にNVMe Controller Resetが発行中だった場合の
 * リセット完了までの待機時間の固定値(jiffies) */
#define HVR_NVME_RESET_WAIT_TO_HZ	(msecs_to_jiffies(15 * 1000))
/*P1021305 end*/

/* ローカルボリュームで完了したrequestを再発行する際に
 * request.rq_flagsでOFFにするビット列 */
#define HVR_RQ_FLAGS_CLEAR_MASK		(RQF_SOFTBARRIER | RQF_DONTPREP | RQF_TIMED_OUT)
/*P1021044 end*/

/*P1021520 begin */
/* blkdev_get_by_path タイムアウト関連定数 */
#define HVR_BLKDEV_GET_TIMEOUT_MS		10	/* デフォルトタイムアウト(ms) */
#define HVR_BLKDEV_GET_LONG_TIMEOUT_MS		500	/* 初期タイムアウト(ms) */
#define HVR_BLKDEV_GET_MAX_TIMEOUT_COUNT	20	/* 長いタイムアウトから短いタイムアウトへ切り替える閾値 */
#define HVR_BLKDEV_GET_THREAD_NAME		"hvr_blkdev_get"	/* kthread名 */
/*P1021520 end */

/*P1021565 delete */

/*P1021130, P1021380begin*/
/*hvr_async_copy_io_context.overlap_rcmnd_wait_flgで使用する
 IO範囲が重複するrcmnd完了の待ち状態を示す定数 */
#define HVR_ASYNC_COPY_OVERLAP_NO_ENT 		0	/* 初期値 */
#define HVR_ASYNC_COPY_OVERLAP_WAITING 		1	/* IO範囲が重複するrcmnd完了を待っている状態 */
#define HVR_ASYNC_COPY_OVERLAP_WAITED 		2	/* IO範囲が重複するrcmnd完了を待ち終わった状態(IO未発行) */
#define HVR_ASYNC_COPY_OVERLAP_EXECUTING	3       /* IO範囲が重複するrcmnd完了を待ち終わった状態(IO発行中) */
/*P1021130, P1021380end*/

/* タイムアウトハンドラ */
typedef void (* hvr_rpl_iodone_to_fn)(struct timer_list *rtimer);
typedef void (* hvr_sec_iodone_to_fn)(struct timer_list *rtimer);
typedef void (* hvr_local_io_to_fn)(struct timer_list *rtimer);
typedef void (* hvr_sec_io_end_retry_fn)(struct timer_list *rtimer);

enum hvr_vol_type {
	HVR_VOL_TYPE_NONE = 0,
	HVR_VOL_TYPE_LOCAL = 1,
	HVR_VOL_TYPE_REMOTE = 2,
};
enum hvr_device_type {					/*P1010126*/
	HVR_DEVICE_TYPE_NONE = 0,			/*P1010126*/
	HVR_DEVICE_TYPE_VOLUME = 1,			/*P1010126*/
	HVR_DEVICE_TYPE_PARTITION = 2,			/*P1010126*/
};							/*P1010126*/

/*P1021520 begin */
/* blkdev_get_by_pathタイムアウト処理用コンテキスト */
struct hvr_blkdev_get_context {
	const char *path;		/* デバイスパス */
	fmode_t mode;			/* オープンモード */
	void *holder;			/* ホルダー */
	struct block_device *bdev;	/* 取得したblock_device */
	int rc;				/* エラーコード */
	struct completion done;		/* 完了通知用 */
	struct task_struct *thread;	/* 実行中のkthread */
/*P1021565 delete */
	atomic_t refcount;		/* 参照カウンタ *//*P1021565*/
	atomic_t blkdev_used;		/* blkdev使用フラグ *//*P1021565*//*P1021581*/
};

/* タイムアウト適応制御用構造体 */
struct hvr_blkdev_timeout_ctrl {
	int timeout_count;		/* タイムアウト累積回数 */
	unsigned int current_timeout_ms;/* 現在のタイムアウト値(ms) */
};
/*P1021520 end */

/*P1010438 begin*/
struct hvr_nvme_match_data{
	char	model[HVR_MAX_MODELNANE + 1];
	char	serial[HVR_MAX_VOLUME_ID + 1];
	char	dev_name[32];
};
/*P1010438 end*/

/*P1021245 begin*/
/* NVMe(EBS) */
/* hndev */
struct hvr_nvme_device {
	char serial_number[HVR_MAX_VOLUME_ID + 1];	/* シリアル番号(装置製番) */
	struct hvr_rpl_device *hrdevs[HVR_MAX_PART_PER_DEV];	/* NVMeデバイス内の擬似デバイス */
	char sysfspath[PATH_MAX + 1];			/* NVMe Controller Reset用sysfsのフルパス
							 * 注意!!リモートのNVMeのhndevには設定しない
							 */
	int disable_req_cgpid;				/* disable要求した制御グループのID */
	struct list_head reset_entry;			/* NVMe Controller Reset発行対象リストへの接続用 */
	struct completion reset_pre_wait;		/* HABのdisable要求でNVMe Contoller Resetが
							 * 発行できる状態になるまでの待機用 */
	struct completion reset_comp_wait;		/* HABのdisable要求でのNVMe Contoller Reset完了待機用 */
	struct work_struct prepare_reset_work;		/* NVMe Controller Resetの発行準備から
							 * 発行処理のキューイングを行うwork */
	struct work_struct perform_reset_work;		/* NVMe Controller Reset発行用work */
	spinlock_t hndev_lock;
};
/*P1021245 end*/

/* ボリューム(EBS) */
/* hvdev */
struct hvr_vol_device {
	char eyecatch[HVR_EYECATCH_LEN];		/* アイキャッチ */
	char alias[HVR_MAX_ALIASNAME + 1];		/*P1010114*/
	char devname[HVR_MAX_VOLUME_DEVICENAME];	/* デバイス名 */
	char model_name[HVR_MAX_MODELNANE];		/* モデル名(型番) */
	char serial_number[HVR_MAX_VOLUME_ID + 1];	/* シリアル番号(装置製番) *//*P1010522*/
	char reserve[3];				/* リザーブ領域 *//*P1010114*/
	int partition;					/* パーティション番号 *//* P1010119 */
	int partition_index;				/* 種別がパーティション単位の場合、
							 * 管理領域の作成位置を示すインデックス
							 */
	enum hvr_device_type device_type;		/* 本構造体で管理するデバイス種別 *//*P1010126*/
	unsigned long long part_sec_start;		/* 本構造体で管理するパーティションの先頭セクタ *//*P1010126*/
	unsigned long long part_sec_size;		/* 本構造体で管理するパーティションサイズ *//*P1010126*/
	unsigned long long capacity;			/* device_typeがVOLUMEの場合のデバイスのサイズ */ /*P1010560*/

	int ndev_id;					/* _device構造体を識別するID（0～HVR_MAX_DEVICE-1の値）*//*P1021245*/
	struct hvr_nvme_device *hndev;			/* NVMeデバイス *//*P1021245*/
	int dev_id;					/* vol_device構造体を識別するID（0～HVR_MAX_VOL_DEV-1の値）*/
	struct hvr_rpl_device *hrdev;			/* 擬似デバイス */

	struct hvr_host *host[HVR_HOST_PER_VOL];

	enum hvr_vol_type type;

	struct block_device *bdev;
	struct request_queue *rq;

	struct hvr_rplmng	*rplmng;	/* 管理領域用構造体のポインタ */
	int			rpl_id;		/* rplデバイスの0or1のどちらか */
	struct hvr_rpl_cmnd	*rpl_mng_rplcmnd;	/* 管理領域I/O用 */
	
//	int repli_enable;			/* レプリケーション用に有効化しているか */
//						/* どうかを示すフラグ。 */
	int repli_cfg_checked;			/* レプリ構成処理work用:
						 * レプリケーション用擬似デバイスの構成チェック済みで
						 * あることを表す。
						 */
	struct hvr_rplmng	*save_part_rplmng;	/* 相手ホストが切り離された場合用の保存用ポインタ
							 * パーティションの場合のパーティション管理用の
							 * 先頭の管理領域をIO時に保存する。2面保存する。 
							 */    /*P1020785*/
/*P1010122 begin */
	struct hvr_rplmng	*hab_mrmng;	/* HABのオンラインでのI/Oバッファ用のポインタ。 */
	int hab_online_io_flag;			/* HABがオンライン要求でI/Oを発行していることを示すフラグ。 */
	int hab_online_io_result;		/* HABがオンライン要求で発行したI/Oの結果。 */
/*P1010122 end */
	struct hvr_perf_info 	*perf_info;	/* 性能統計情報を格納する構造体 *//*P1010118*/

	spinlock_t hvdev_lock;
};

/* レプケーション用擬似デバイスの動作制御オプション */
struct hvr_rpl_control_opt {
	int self_recv;		/* 自己整合性回復機能の有効・無効の状態 */
	int self_recv_sz;	/* dirtyレコードにdirty部位をとして記録する容量の上限[MB] */
	int diff_sync;		/* 差分同期機能の有効・無効の状態 */
	int diff_thold;		/* 差分同期機能が有効な時に差分ビットマップ領域への
				 * 不一致部位の記録を打ち切る閾値
				 */
	int auto_online;	/* 自動オンライン機能の有効・無効の状態 */
	int cfg_on_replica;	/* 複製先ミラー構成機能の有効・無効の状態 */
	char reserve[16];	/* リザーブ領域 */
};

/* レプリケーションを構成するEBSが接続しているホスト名＋VOL_ID */
struct hvr_rpl_host_vol_name {
	char host_name[HVR_MAX_HOSTNAME_MNG];
				/* ホスト名
				 * ホスト名の有効長はHVR_MAX_HOSTNAMEだが
				 * 将来の予備も含めて32バイト、分確保する
				 */
	char vol_id[HVR_MAX_VOLUME_ID_MNG];
				/* レプリケーション用擬似デバイスを構成する
				 * EBSのボリュームID(NVMe Identifyコマンド、
				 * CNS=1h[Controller data structure]で応答
				 * されるSerial Numberの値。
				 * ボリュームIDの最大長はHVR_MAX_VOLUME_IDで
				 * 定義されているが、将来の予備も含めて64バイト分、確保する
				 */
	int partition;
};

/* レプリケーション用管理テーブル共通ヘッダブロック */
struct hvr_rplmng_header {
	char identifier1[HVR_RPL_EYECATCH_LEN];	/* アイキャッチ1 */
	int mng_version;			/* 管理領域のバージョン */
	char version[HVR_VERS_LEN];		/* この管理テーブルを作成したhvrdのバージョン */
	int table_sector;			/* 管理テーブル長（セクタ単位）*/
	char reserve1[172];			/* リザーブ領域1 */
	char identifier2[HVR_RPL_EYECATCH_LEN];	/* アイキャッチ2 */
	char reserve2[192];			/* リザーブ領域2 */
};

/* レプリケーション用管理テーブル構成情報ブロック */
struct hvr_rplmng_config {
	char rpl_name[HVR_MAX_REPLI_DEVICENAME_MNG];
				/* レプリケーション用擬似デバイスのデバイスファイル名
				 * 擬似デバイス名の有効長はHVR_MAX_REPLI_DEVICENAMEだが
				 * 将来の予備も含めて32バイト分、確保する
				 */
	struct hvr_rpl_host_vol_name host_vol_name[HVR_MAX_CONNECTION];
				/* レプリケーション用擬似デバイスを
				 * 構成するEBSのホスト名とボリュームID
				 */
	struct hvr_rpl_control_opt control_opt;
				/* レプリケーション用擬似デバイスの動作制御オプション */
	int device_or_partition;
				/* 擬似デバイスをデバイス全体で構成するか、
				 * パーティションで構成するかを意味する
				 * 0:無効(enable済ならあり得ない、不整値)
				 * 1:デバイス全体で擬似デバイスを構成
				 * 2:パーティション毎に擬似デバイスを構成
				 */
	short part_no_tbl[HVR_MAX_PART_PER_DEV];
				/* 0:無効,  1～128:パーティション番号 */
	char reserve[20];	/* リザーブ領域 */
};

/* レプリケーション用管理テーブル状態情報ブロック */
struct hvr_rplmng_state {
	unsigned int seqno;		/* 更新時のシーケンス番号 */
	char reserve1[4];		/* リザーブ領域1 */
	struct timespec64 update_time;	/* 更新時刻 */
	int rpl_status;			/* レプリケーション用擬似デバイスの状態 */
	int real_dev_status[HVR_RPL_MAX_DEV];	/* レプリケーションを構成するEBSの状態 */
	int rpl_id;			/* レプリケーションID。この管理テーブルが作成されているEBSのID */
	int nocopy_create_flag;		/* 同期コピー無しでcreateオペレーションを行ったか否かを判定するフラグ。 */
	int all_data_unmatch_flag;	/* レプリケーション用擬似デバイスが全面不一致であるか否かを判定するフラグ。 */
	char reserve2[464];		/* リザーブ領域2 */
};

/* レプリケーション用管理テーブルを示す構造体 */
struct hvr_rplmng {
	struct hvr_rplmng_header header_blk;	/* 共通ヘッダブロック */
	struct hvr_rplmng_config config_blk;	/* 構成情報ブロック */
	struct hvr_rplmng_state state_blk;	/* 状態情報ブロック */
};

struct hvr_dirty_mng {
	struct list_head free_dirty_list;
					/* 未使用のhvr_dirty_mng構造体へのチェイン */
	struct list_head static_dirty_list;
					/* 全hvr_dirty_mng構造体へのチェイン */
	struct list_head dirty_lba_list;/* 他のhvr_dirty_mng構造体へのチェイン(LBA順) */
	struct list_head dirty_lru_list;/* 他のhvr_dirty_mng構造体へのチェイン(LRU順) */
	struct list_head dirty_rcmnd_head;
					/* 発行中rcmndやdirty領域更新完了待ちのrcmndへのチェイン */
	unsigned long long start_lba;	/* dirty部位の先頭LBA(単位は512B。格納する値は0x100の倍数) */
	unsigned long long end_lba;	/* dirty部位の終端LBA(単位は512B。格納する値は0x100の倍数) */
};

/* dirty領域の個々のdirtyレコード */
struct hvr_dirty_record {
	unsigned char lba[6];		/* dirty部位の開始位置（LBA。単位は128KB) */
	unsigned char length[2];	/* dirty領域の長さ（単位は128KB) */
};

/* dirty領域 */
struct hvr_dirty_record_area {
	unsigned int seqno;		/* 更新時のシーケンス番号 */
	unsigned short record_num;	/* dirtyレコード領域内の有効な(使用している)dirtyレコードの数 */
	char reserve[2];		/* リザーブ領域 */
	struct hvr_dirty_record dirty_record[HVR_DIRTY_RECORD_NUM];
					/* dirty部位の情報を管理するレコード(単位は128KB) */
};

/* dirty領域のバッファ */
struct hvr_dirty_areas {
	struct hvr_dirty_record_area next_dirty_iobuf;		/* メモリ上の最新のdirty領域 */	/*P1020824*/
	struct hvr_dirty_record_area dirty_on_vol;		/* ボリュームに反映された内容と同じdirty領域 */
	struct hvr_dirty_record_area current_dirty_iobuf;	/* 最新のdirty領域をボリュームに	*P1020824*
								 * 書き込むための一時I/Oバッファ
								 */
};

/* 差分ビットマップ領域 */
struct hvr_diff_bitmap_area {
	unsigned char diff_bitmap_area[512*1024];	/* 差分ビットマップ領域 */
};

/* 差分ビットマップ領域の管理情報 */
struct hvr_diff_bitmap_info {
	unsigned long bit_unit_size;	/* 1bitで管理するユーザデータ領域のサイズ(単位はB) */
	unsigned long bit_count_limit;	/* 不一致部位を記録する上限bit数 */
	unsigned long bit_all_count;	/* 不一致部位を管理する総bit数 */
	unsigned long pre_use_bit_count;/* 不一致部位を記録済み(記録予定も含む)のbit数 */
	unsigned int seqno;		/* 差分ビットマップ更新発行時のシーケンス番号 */
	unsigned int master_seqno;	/* 差分ビットマップ更新完了時のシーケンス番号 */
	int update_bitmap_offset;	/* 最新の差分ビットマップ更新I/Oの差分ビットマップ領域の先頭からのオフセット(単位はB) */
	int update_bitmap_length;	/* 最新の差分ビットマップ更新I/Oの更新長(単位はB) */
	struct hvr_diff_bitmap_area diff_master; /* メモリ上の最新の差分ビットマップ領域 */
	struct hvr_diff_bitmap_area diff_on_vol; /* ボリュームに反映された内容と同じ差分ビットマップ領域 */
	struct hvr_diff_bitmap_area diff_iobuf;	 /* 最新の差分ビットマップ領域をボリュームに
						  * 書き込むための一時I/Oバッファ
						  */
	int update_bitmap_start;	/* 書き込み開始位置(bitmapの先頭からのオフセット(単位はB)) *//*P1021153*/
	int update_bitmap_end;		/* 書き込み終了位置(bitmapの先頭からのオフセット(単位はB)) *//*P1021153*/
};

/*P1021210 begin*/
struct hvr_async_copy_io_context {
	wait_queue_head_t	wait_q;			/* IO完了イベントの待機用キュー */
	struct list_head	read_wait_queue;	/* 非同期Read開始待ち(IO重複解消前)キュー*//*P1021388*/
	struct list_head        read_allow_queue;	/* 非同期Read開始待ち(IO重複解消後)キュー*//*P1021388*/
	struct list_head	read_queue;		/* 実行中の非同期Readキュー *//*P1021388*/
	struct list_head	write_queue;		/* Write待ちキュー(read完了後のIO要求) */
	struct list_head	write_exec_queue;	/* Write実行中キュー *//*P1021388*/
	struct list_head	recycle_queue;		/* hvr_async_copy_ioの再利用キュー */
	struct list_head	user_io_write_lba_list;	/* ユーザIOのwrite要求のLBA管理用リスト P1021386*/
	int			activate_count;		/* 実行中のIO(read→write)処理数 */
	int			has_error;		/* エラーの発生有無 */
	unsigned long long	error_lba;		/* エラー発生の最小LBA *//*P1021388*/
	int			error_code;		/* エラー要因 */
	int			overlap_userio;		/* syncのIOとIO範囲が重複している事により、P1021388
							 * 発行を保留しているユーザーIOが存在するか *//*P1021388*/
/*P1021388 delete*/
};

/*P1021388 begin*/
struct hvr_async_copy_io {
	struct list_head	async_copy_list_ent;	/* IO状態(read待ち等)キューへの接続用 */
	struct hvr_rpl_device	*hrdev;			/* 対象のレプリケーション用擬似デバイスへのポインタ */
	struct request		*req_wr;		/* write用の擬似デバイスのrequest*//*P1021372*/
	struct hvr_rpl_cmnd	*rcmnd;			/* read用 rcmnd*/
	struct page		*page;			/* 同期コピー用I/Oのデータバッファ */
	unsigned long long	read_lba;		/*EBSからの読み込み元LBA*/
	unsigned long long	write_lba;		/*擬似デバイスへの書き込み先LBA*/
							/*補: 読み込みはEBSに対しIOを直接発行するのに対し、
							 *書き込みは擬似デバイス経由IOで発行する。
							 *擬似デバイスがパーティション構成の場合
							 *read_lbaは「write_lba+パーティション分のオフセット」となる*/
	int			iosize;			/*IO長(単位はブロック)*/
};
/*P1021388 end*/


/*P1021210 end*/

/* レプリケーション擬似デバイスのレプリケーションに関する情報を管理する構造体 */
struct hvr_rinfo {
//	int rpl_count;				/* レプリケーション構成のボリューム数 *//*dsmに移動*/
	int nocopy_create_flag;			/* 2ボリュームを指定して同期コピー無しでcreateオペレーションを行ったか否か */
//	int all_data_unmatch_flag;		/* レプリケーション用擬似デバイスが全面不一致であるか否か */
//	unsigned int seqno;			/* 更新時のシーケンス番号 */
	struct timespec64 update_time;		/* 更新時刻 */
//	int rpl_status;				/* レプリケーション用擬似デバイスの状態 *//*dsmに移動*/
//	int activity;				/* レプリケーション用擬似デバイスの活動状態 *//*dsmに移動*/
//	int real_dev_status[HVR_RPL_MAX_DEV];	/* レプリケーションを構成するボリュームの状態 *//*dsmに移動*/
/*P1010676 delete*/
	int rpl_deleted;			/* 擬似デバイス削除済みフラグ */
//	struct hvr_rpl_control_opt control_opt;	/* レプリケーション用擬似デバイスの動作制御オプション */

/*P1010123 begin */
	/* sync処理関連 */
	unsigned long long sync_cur_lba;	/* 同期コピー済みのLBA */
	unsigned int sync_start_pid;		/* HVR_REPLI_SYNCEコマンド実行PID *//*P1010538*/
	int sync_func;				/* HVR_REPLI_SYNCコマンド
						 * 実行時に指定された要求機能
						 * フラグ */
	int cmdio_inprogress;			/* 比較用I/Oまたは同期コピー用発行中フラグ */
	unsigned long long cmdio_inprogress_lba;/* 発行中の比較用I/Oまたは同期コピー用I/OのLBA */
	unsigned long long cmdio_inprogress_size; /* 発行中の比較用I/Oまたは同期コピー用I/Oのサイズ */
/*P1010123 end */
/*P1021130 begin */
	struct hvr_async_copy_io_context async_copy_ctx;	/* 非同期コピー用のI/Oコンテキスト構造体 *//*P1021210*/
	int io_suspend;				/* hrdev IOを保留中 */
	int sync_start_hab_online_count;	/* sync開始時のhabchdev rwのオンライン実行数 */
/*P1021130 end */

/* compare処理関係 */
	//今のところ無し
/* 管理領域関連 */
	int rplmng_rcmnd_status;		/* 管理領域更新用rcmndが使用中かどうかを示すフラグ */

	int mrmng_update_req;			/* 管理領域更新要求フラグ */
	int mrmng_update_inprogress;		/* 管理領域更新中フラグ */
	int mrmng_update_done;			/* 管理領域更新done済みフラグ */
	int mrmng_update_rc;			/* 管理領域更新結果 */

	char mrmng_update_buffer[PAGE_SIZE];	/* 管理領域更新時のWrite用バッファ */	/*P1020863*/
	
	struct list_head rcmnd_self_update_mrmng_list;	/* 自分で管理領域を更新するrcmndのリスト① */
	struct list_head rcmnd_wait_update_mrmng_list;	/* 発行中の管理領域更新完了待ちrcmndリスト② */
	struct list_head rcmnd_in_progress;		/* IO処理中リスト③ */

/* dirty領域関連 */
	int dirty_record_count;			/* dirtyレコード数(63固定) */
	int free_dirty_mng_count;		/* 未使用のdirty_mng構造体の数 */
	int lba_dirty_mng_count;		/* LBA順リストに繋がっているdirty_mng構造体の数(独自トレース内でのみ設定) */
	int lru_dirty_mng_count;		/* LRU順リストに繋がっているdirty_mng構造体の数(独自トレース内でのみ設定) */
	unsigned int dirty_seqno;		/* dirtyレコード領域へシーケンス番号 */
//	int last_dirty_update_id;		/* 最後にdirtyレコード領域の更新I/Oを発行したLUのmirror_id */
	struct list_head free_dirty_head;	/* 未使用のhvr_dirty_mng構造体へのチェイン */
	struct list_head static_dirty_head;	/* 全hvr_dirty_mng構造体へのチェイン */
	struct list_head dirty_lba_head;	/* dirtyレコードを管理する構造体へのチェイン（LBA順） */
	struct list_head dirty_lru_head;	/* dirtyレコードを管理する構造体へのチェイン（LRU順） */
	struct hvr_dirty_areas *dirty_areas;	/* dirty領域のキャッシュ(512B×3面)へのポインタ */

/* 差分ビットマップ関連 */
	struct hvr_diff_bitmap_info *diff_bm_info;	/* 差分ビットマップを管理する構造体へのポインタ */

	struct list_head rplmng_req_head;	/* dirtyレコード領域更新要求または差分ビットマップ領域更新要求のrcmndへのチェイン(request取り出し順） */
	struct list_head rplmng_update_wait_head;/* dirtyレコード領域更新完了または差分ビットマップ更新完了待ちrcmndへのチェイン */

	unsigned char *cmd_bitmap_buf;		/* syncまたはcompareオペレーションで差分ビットマップ領域を更新する際に使用するバッファへのポインタ *//*P1021040*/
};

/* hrdev */
struct hvr_rpl_device {
	char eyecatch[HVR_EYECATCH_LEN];	/* アイキャッチ */
	char devname[HVR_MAX_REPLI_DEVICENAME + 1];	 /* デバイス名称 */ /*P1010115*/
	int id;					/* rpl_device構造体を識別するID（0～HVR_MAX_RPL_DEV-1の値） */
	struct hvr_vol_device *hvdevs[HVR_RPL_MAX_DEV];	/* 擬似デバイスを構成するボリューム *//*P1010676*/
						/* 擬似デバイスを構成するボリュームのhvdevポインタ*//*P1010676*/
	struct gendisk *gendisk;		/* gendisk構造体へのポインタ */
	struct request_queue *queue;
	struct blk_mq_tag_set tagset;

	struct hvr_trc_header trc_io_header;	/* 独自トレースのI/O面のヘッダ */ /*P1010118*/

	struct hvr_rinfo rinfo;			/* レプリケーション情報の管理構造体 */

	struct hvr_rdev_cfg_value rdev_cfg_value;	/* レプリケーション擬似デバイスの設定 */

	struct hvr_rpl_cmnd *p_rcmnd_mng;	/* rcmnd(管理領域) */ /*P1010123*/

	int dev_deleted;			/* 擬似デバイス削除済みフラグ */
	int last_close;				/* 最後のclose中 *//*P1020840*/
	struct completion last_close_dirty_clear_wait;	/* 最後のcloseでのdirtyクリア待ち*/ /*P1020808*/

//	int open_count;				/* openカウンタ *//*dsmに移動*/
	int blksize;				/* ブロックサイズ */
//	int online_inprogress;			/* online処理中フラグ */ /*dsmに移動*/
	int self_blockade;			/* 自ホストが異常であり閉塞 *//*P1020939*/

//	int single_open_flag;			/* デバイスが排他オープン中であるかを示すフラグ */ /*P1010123*//*dsmに移動*/

	struct hvr_host *host;

	unsigned int ioseq;			/* 現在のI/Oシーケンス番号 */

	int p_inprogress_io;			/* 擬似デバイスで処理中のIOの数(プライマリ側のみ有効) *//*P1020726*/
	int s_inprogress_wrio;			/* レプリケーション先へWrite処理中の数(セカンダリ側のみ有効) *//*P1020726*/

	unsigned char io_cancel;		/* I/O強制終了処理中フラグ */	/*P1020726*/
	unsigned char io_fencing;		/* I/O遮断処理中フラグ */	/*P1020726*/

/* P1021245 begin */
	/* 以下の2つのメンバはNVMeデバイスに紐づく情報のためhndevに持つのが適切だが、
	 * IOのパスでhndevのロックが必要になり、同じNVMeデバイスの別のhrdevの
	 * 性能に影響を与えるためhrdevで管理する。
	 */
	int p_localreq_allocated;		/* ローカルEBSへのIO発行用requestを確保したが、
						 * まだrequest queueへ発行できていない数 */
	unsigned char in_force_reset;		/* NVMeボリュームに対し、
						 * NVMe Controller Resetを発行中または
						 * 発行待ち状態である事を示すフラグ */
/* P1021245 end */

/*P1021386 delete*/
	struct hvr_perf_info *perf_info;	/* 性能統計情報を格納する構造体 *//*P1010118*/
/* P1010122 begin */
	int cgpid;				/* デバイスの属する制御グループのID */
	struct list_head cgp_list;		/* 同一cgpidに属するhvr_rpl_device構造体の
						 * チェイン
						 */
	struct list_head cgp_wait_list;		/* 制御グループのdisable化時のI/O遮断やrw化時の
						 * onlineが未完了のhvr_rpl_device構造体のチェイン
						 */
	int hab_online_suspend_count;		/* habchdev rwのオンラインの保留要求数 */
	int hab_online_count;			/* habchdev rwのオンライン実行回数
						 * (HABのオンライン処理を保留する前に
						 * カウントアップする)
						 */
	int hab_online_pending;			/* HABoosterがonline完了待ちしているかどうか */
	struct completion hab_online_wait;	/* HABoosterがonline完了を待つイベント */
/* P1010122 end */
	int complete_blkio_wait_count;		/* レプリケーション用擬似デバイスのblock層経由のI/O完了待ち数 */ /*P1021130*/
	struct completion complete_blkio_wait;	/* レプリケーション用擬似デバイスのblock層経由のI/O完了待ちイベント */ /*P1021130*/
	unsigned char hab_disable_has_error;	/* disable処理が失敗したことを示すフラグ *//*P1020803*/
	unsigned char hab_disable_in_progress;	/* レプリケーション擬似デバイスがdisable処理中であるかを示すフラグ *//*P1020803*/
	unsigned char cgpcntl_work_req_flag;	/* I/O遮断完了時やonline完了時にワークのスケジュール要否をフラグ */
	spinlock_t hrdev_lock;
	unsigned int completed_ioseq;		/* プライマリまたはセカンダリ側でWriteが完了したI/Oのうち、
						 * 連番に歯抜けが無くかつ最も新しいシーケンス番号
						 */
	struct list_head wait_free_rpl_cmnd_head;/* rcmnd解放待ちのリスト */
	struct list_head alloc_rpl_cmnd_head;	 /* セカンダリ側で確保済みrcmndのリスト */

	struct work_struct	p_update_rplmng_work;	/* 管理領域更新用work */
/*P1020927 begin*/
	struct work_struct	rplmng_ioerror_work;	/* 管理領域IOエラー時のSTALE遷移処理用work */
/*P1020927 end*/

	struct list_head mng_done_wait_head;	/* done処理待ちrpm_cmdへのチェイン */
	spinlock_t mng_done_wait_lock;		/* mng_done_wait_headの保護 */

	struct list_head queuelist;      	/* 確保済みrpl_cmndのリスト */

	struct work_struct	hab_online_work;	/* hab_online用のwork_struct */	/*P1020726*/
	struct completion hab_rw_wait;    /* HABoosterがrw変更時のonline完了を待つイベント */	/*P1020726*/
	int hab_online_rc;			/* hab_online用の戻り値 */	/*P1020726*/
	struct completion vol_wr_cmpl_wait;	/* online-secondaryとして発行していたEBSへのWriteが*/ /*P1020726*/
						/* すべて完了するまで待機するcompletetion */
/*P1021245 delete*/

	struct hvr_rplmng *save_rplmng[HVR_RPL_MAX_DEV];	/* 相手ホストが切り離された場合用 hrdevの管理領域のキャッシュ情報 */	/*P1020785*/
	struct hvr_dsm_rdev_entry *old_dsm_rdev_entry;		/* 相手ホストが切り離された場合用 dsm_rdevバックアップ */	/*P1020785*/

/*P1021203 begin*/
	struct work_struct reonline_work;	/* 再オンライン用のwork_struct */
	struct list_head reonline_list;		/* 再オンライン対象の
						 * hvr_rpl_device構造体のチェイン
						 */
	struct list_head reonline_wait_list;	/* 再オンラインの処理未完了の
						 * hvr_rpl_device構造体のチェイン
						 */
/*P1021351 delete */
/*P1021203 end*/
};

/* リモート側の管理領域読み書き用の転送用構造体 */
struct hvr_rpl_mng_transport {
	char			alias[HVR_MAX_ALIASNAME + 1]; /*P1010114*/
	char			reserve[3];	/* リザーブ領域 */ /*P1010114*/
	unsigned long long	lba;
	struct hvr_rplmng	buffer[HVR_MNGAREA_NUM];	/*P1010501*/
	unsigned int		buffer_size;
	int			rpl_id;
	int			rpl_device_id;
	int			type;
};
/*P1020808 begin*/
/* リモート側の管理領域クリア要求用構造体 */
struct hvr_rpl_mng_clear {
	char			alias[HVR_MAX_ALIASNAME + 1];
	char			reserve[3];
	unsigned long long	lba;
	int			clear_area;
};
/*P1020808 end*/

/* リモートへのCONFIG_SINGLE設定用構造体 */
struct hvr_repli_config_single_arg {
	char			alias1[HVR_MAX_ALIASNAME + 1]; /*P1010114*/
	char			alias2[HVR_MAX_ALIASNAME + 1]; /*P1010114*/
	char			rpl_name[HVR_MAX_REPLI_DEVICENAME + 1]; /*P1021795*/
	char			reserve[2]; /* リザーブ領域 */ /*P1010114*/
	unsigned long long	rpl_capacity;		      /*P1010579*/
	int			rdev_id;
	int			is_reconnect;	/* 再接続フラグ(1:再接続, 0:非再接続) *//*P1021203*/
	struct hvr_rplmng	rplmng1;
	struct hvr_rplmng	rplmng2;
	unsigned int		ioseq;			/* IOシーケンス番号(再接続時同期用) *//*P1021329*/
	unsigned int		completed_ioseq;	/* 完了済みIOシーケンス番号(再接続時同期用) *//*P1021329*/
};

/*P1010569 begin*/
/* リモートへのhvdev->rplmngの設定要求の構造体 */
struct hvr_repli_config_update_rplmng_cache_arg {
	int			hvdev_id;	/* キャッシュ設定するhvdevのID */
	struct hvr_rplmng	rplmng;		/* キャッシュする管理領域本体 */
};
/*P1010569 end*/

/* リモートへのvdev作成要求の構造体 */
struct hvr_repli_config_vdev_create_arg {			/*P1021314*/
	int			is_reconnect;	/* 再接続フラグ(1:再接続, 0:非再接続) *//*P1021314*/
};								/*P1021314*/

/*P1010118 begin */
/* リモートへのUNCONFIG設定用構造体 */
struct hvr_repli_unconfig_single_arg {
	char			rpl_name[HVR_MAX_REPLI_DEVICENAME + 1];
	char			reserve[3]; /* リザーブ領域 */
};
/*P1010118 end */

/* リモートへのonline/offline要求用構造体 */			/*P1010118*/
struct hvr_repli_remote_online_arg {
	int			rpl_device_id;
};

/*P1010118 begin */
/* リモートへのremove要求用構造体 */
struct hvr_repli_remote_remove_arg {
	int			rpl_device_id;
	char			alias[HVR_MAX_ALIASNAME + 1];
	char			reserve[3]; /* リザーブ領域 */
};
/*P1010118 end */


/*P1010560 begin*/
/* リモートのvdev情報取得用構造体 */
struct hvr_repli_get_vdev_info_arg {
	char			serial_number[HVR_MAX_VOLUME_ID + 1];
	int partition;
	unsigned long long	capacity;
	unsigned long long	part_sec_start;
	unsigned long long	part_sec_size;
	struct queue_limits	queue_limits;
	
};
/*P1010560 end*/
/*P1021293 delete*/

/* デバイス(NVMeおよびボリュームおよび擬似デバイス)レジストリ */	/*P1021245*/
struct hvr_dev_registry {
	int vdev_cnt;
	struct hvr_vol_device* hvr_vdev_regs[HVR_MAX_VOL_DEV];
	int rdev_cnt;
	struct hvr_rpl_device* hvr_rdev_regs[HVR_MAX_RPL_DEV];
	int ndev_cnt;					/*P1021245*/
	struct hvr_nvme_device* hvr_ndev_regs[HVR_MAX_DEVICE];	/*P1021245*/

	spinlock_t reg_lock;
};

/*P1021566 begin */
/* リモートへの制御グループ情報の取得用用構造体 */
struct hvr_repli_get_cgpid_info_arg {
	char	rpl_name[HVR_MAX_REPLI_DEVICENAME + 1];
	int	cgpid;
	int	acc_status;
};
/*P1021566 end */

/* remoteのIO完了ハンドラ */
typedef void (* hvr_remote_io_end_fn)(struct hvr_rpl_cmnd *cmnd);

struct hvr_rcount {
	int	retry_io_count;		/* IOのリトライ回数 */
	int	max_retry_io_count;	/* IOのリトライ上限回数 */
	unsigned long long first_io_issue_time;	/* 初回の発行時刻(jiffies) */
	unsigned long long retryout_time;	/* リトライアウト時刻(jiffies) */	/*P1020951*/
};

/* リストのソートで使用する比較関数 */
typedef int (* hvr_compare_fn)(struct list_head *, struct list_head *);

/* ローカルボリュームへのIOのリトライで使用する関数 */				/*P1021044*/
typedef int (* hvr_local_io_retry_fn)(struct hvr_rpl_cmnd *cmnd);		/*P1021044*/

/* WriteIO用の制御ブロック */
struct hvr_rpl_cmnd {
	struct list_head entry;	/* ユーザI/Oの管理用リストへのチェイン
				 * ユーザI/Oの場合、本変数は、
				 * 以下のうち1つのリストへ
				 * 常に登録されていなければならない
				 * ■プライマリ
				 * ・自分で管理領域を更新するrcmndのリスト
				 *   (rcmnd_self_update_mrmng_list)
				 * ・発行中の管理領域更新完了待ちrcmndリスト
				 *   (rcmnd_wait_update_mrmng_list)
				 * ・IO処理中のrcmndのリスト(rcmnd_in_progress)
				 * ・rcmnd解放待ちのリスト
				 *   (wait_free_rpl_cmnd_head)
				 * ■セカンダリ(セカンダリでは管理領域用rcmndを含む)
				 * ・確保済みrpl_cmndのリスト(alloc_rpl_cmnd_head)
				 * ・解放待ちリスト(wait_free_rpl_cmnd_head)
				 * ・強制解放待ちリスト
				 *   (hvr_cancel_timer_and_free_rpl_cmnd_work_force()の
				 *    free_tmp_head)
				 */

/* P1020830 begin */
	struct list_head *entry_org_head;	/* entryが接続されていた元のlist
						 * の先頭を指すdirtyの縮小処理で
						 * のみ一時的に使用する
						 */
/* P1020830 end */

	struct list_head ent_mngcmpl;	/* hvr_local_rpl_mng_iocomplete関数内で
					 * 一時的にrcmndへの参照を
					 * リストで保持する場合に使用する
					 * リストへのチェイン。
					 */

	struct list_head ent_iodone_to;	/* hvr_p_rpl_iodone_timeout
					 * 関数内で一時的にrcmndへの参照を
					 * リストで保持する場合に使用する
					 * リストへのチェイン。
					 */

	unsigned int ioseq;		/* シーケンス番号 */
	unsigned int ioseq_no_use;	/* シーケンス番号を有効にするか */
	int nr_pages;
	struct page *pages[HVR_MAX_RECV_SEGMENT]; /*ペイロードの先頭のpage構造体のアドレス
						   *(ペイロード部の2番目以降のpage構造体のアドレスは含まない)*/
	int payload_len[HVR_MAX_RECV_SEGMENT];	  /*ペイロードの長さ*/

	int data_len;
	int nr_pkts;
	int pkt1_processed_cnt; /* システム受信PKT1から本RCMD処理済みとして減算した数 P1021250*/
	struct list_head	queue_entry;
	struct list_head	dirty_rcmnd_list;

	struct list_head	write_lba_entry;	/* syncコマンドとの排他に用いるwrite処理中のrcmndリスト接続用 P1021386*/

	unsigned long long sector;		/* I/O発行先LBA */
	unsigned long nr_sectors;		/* I/Oサイズ(ブロック単位) */

	DECLARE_BITMAP(recv_pkt_bitmap, HVR_RECV_BM_BITS);
	int p_bm_recieved;			/* 受信bitmapを受信した回数 */

	enum hvr_rpl_cmnd_type {
		HVR_RCMND_TYPE_INVALID = 0x0,		/* 不正状態 */
		HVR_RCMND_TYPE_INITIAL = 0x1,		/* 初期状態 */
		HVR_RCMND_TYPE_WRITE = 0x2,		/* Write送信(pkt①) */
		HVR_RCMND_TYPE_WRITE_CMPL = 0x3,	/* 完了通知(pkt②)
							 * 管理領域更新要求への完了通知を含む
							 */
		HVR_RCMND_TYPE_IODONE = 0x4,		/* 擬似デバイスのIO完了通知 */
		HVR_RCMND_TYPE_MRMNG_UPD = 0x5,		/* 管理領域の更新要求 */
		HVR_RCMND_TYPE_SEND_BM = 0x6,		/* 受信bitmap送信要求 */	     /*P1020732*/
		HVR_RCMND_TYPE_WRITE_STALE_CMPL = 0x7	/* 管理領域にstale書き込み完了通知 *//*P1020732*/
		// HVR_RCMND_STATE_SEC_RECV = 0x2,		/* データ受信中 */
		// HVR_RCMND_STATE_SEC_WRITE = 0x3,		/* Sec側書き込み中 */
		// HVR_RCMND_STATE_SEC_WRITE_CMPL = 0x4,	/* Sec側書き込み完 */
		// HVR_RCMND_STATE_PRI_WRITE_CMPL = 0x5,	/* Pri側書き込み完 */
		// HVR_RCMND_STATE_PRI_SEC_WRITE_CMPL = 0x6,	/* 両側書き込み完 */
		// HVR_RCMND_STATE_FREE = 0x7			/* 資源解放中 */
	} type;

	spinlock_t cmnd_lock;				/* hvr_rpl_cmnd構造体のメンバを保護するロック */

	struct request		*p_req_rpl;		/* pri: 擬似デバイスのqueue_rqで受領したrequest */
	struct request		*req_local;		/* ローカルのボリュームへ発行するrequest */
	unsigned long		s_prim_rcmnd_addr;	/* sec: パケット①で受信したrcmndのアドレスを
							 *      一時的に保持する変数(アドレスは無効のため
							 *      セカンダリ側ではアクセス禁止)
							 */
	blk_status_t		blk_status;		/* プライマリ側の擬似デバイスとしての結果 */
	blk_status_t		p_blk_status_local;	/* ローカルボリュームへ発行したIOの結果 */
	blk_status_t		p_blk_status_remote;	/* pri: セカンダリ側のIO結果 */
	int			p_io_cancel_flag_remote;/* pri: IO強制終了終了処理中に完了した	P1020833
							 *      IOの状態を保持するフラグ 	P1020833*/
	blk_status_t		p_blk_status_rplmng;	/* pri: セカンダリ側の管理領域IO結果 *//*P1020732*/
	blk_status_t		s_blk_status_local;	/* ローカルボリュームへ発行したIOの結果 */
	int			rpl_id_local;		/* ローカルボリュームのrpl_id */	/*P1020951*/
	int			rpl_id_pair;		/* リモートボリュームのrpl_id */	/*P1020951*/
	int			issue_io[HVR_RPL_MAX_DEV];	/* pri: IOを発行するか */
	int			complete_io[HVR_RPL_MAX_DEV];	/* pri: IOが完了したか */
	int			rpl_complete_io;	/* 擬似デバイスへのIOが完了したか */
	int			canceled_io[HVR_RPL_MAX_DEV];   /* IO未完了時にタイムアウトにてエラー終了とした *//*P1020733*/


	struct hvr_rcount	rcount[HVR_RPL_MAX_DEV]; /* rcmndのリトライ回数を管理する構造体 */

	int			p_pkt2_complete;	/* セカンダリ側からIO完了通知を受領したか */

	struct completion	ref_cmpl;		/* pri: sec: 本コマンドの参照終了の待機 */

	void 			(*cmpl_fn)(struct hvr_rpl_cmnd *); /* コマンド終了時関数 *//*P0000106*/

	hvr_remote_io_end_fn	remote_io_end_fn;	/* remote側I/O完了ハンドラ */
	int			sending;		/* pri: secondaryへ再送処理中 */
	int			complete_delay;		/* pri: 再送中のため擬似デバイスへのIO完了を保留中 */

	struct hvr_rpl_device	*hrdev;			/* pri sec: rdevへのポインタ */
	struct hvr_vol_device	*hvdev_remote;		/* pri:  remote側になるvolの構造体ポインタ */
	struct hvr_vol_device	*hvdev;			/* pri: IO発行したvolの構造体ポインタ */
	char			*rplmng;		/* 管理領域読み込み用構造体のポインタ */
	int			buffer_len;		/* ? 管理領域のバッファサイズ */
	
	u64			bm_sent_time;		/* 最後にプライマリへ受信bitmapを送信した時刻(jiffies) */
//	struct work_struct	send_recv_bm_work;	/* プライマリへ受信bitmapを送信するwork */

//	struct work_struct	event_work;		/* work */
	struct work_struct	p_local_write_work;	/* ローカルボリュームへのwrite用work */
	struct work_struct	p_rpl_mng_io_work;	/* 管理領域IO発行用共通処理呼び出し用 */
	struct work_struct	p_req_force_err_work;	/* 擬似デバイスに発行されたIOをprep_rq()でIO処理可と判定したが、P1021245
							 * primaryのボリュームへIOを発行する直前でIO発行不可となった場合にP1021245
							 * primaryへのボリュームIOのリトライアウト相当の処理を遅延実行するwork P1021245*/

	struct work_struct	timer_cancel_work;
	struct work_struct	force_rcmnd_free_work;
	
	unsigned int dirty_update_seqno;		/* rcmndが発行可能になるdirtyレコード領域のシーケンス番号 */ /*P1020786*/

	struct list_head	rplmng_list;		

	/* 以下のsendmsg_~~~メンバはbase.send_wk.task_lockで排他保護する */
	int	p_rmng_issue_status;			/* 発行したrcmndの管理領域更新ビット */	/*P1020786*/
	struct hvr_sendmsg_task	sendmsg_task;		/* ネットワーク送信用タスク */
	struct list_head	sendmsg_busy_head;	/* ネットワーク送信要求の登録待ちリスト */

	struct list_head mng_done_wait_list;		/* done処理待ちhcmndへのチェイン */
	struct completion mng_done_wait;		/* done完了待ちイベント */

	struct completion syncio_done_wait;		/* 同期IO完了待ちイベント */
	
	int is_extra_io;				/* ユーザーIO以外(ioctl等)により確保rcmndであるか */ /*P1010123*/

	hvr_local_io_retry_fn	retry_fn;		/* ローカルボリュームに発行したrequestのリトライ関数 */ /*P1021044*/
	unsigned long long __sector;			/* requestリトライ時用req->__sector退避変数 */		/*P1021044*/
	unsigned int __data_len;			/* requestリトライ時用req->__data_len退避変数 */	/*P1021044*/
	unsigned int cmd_flags;				/* IOリトライでrequestの再確保が必要な場合のreq->cmnd_flags退避変数 */
	struct page *mng_retryio_buf_page;		/* hvr_rpl_mng_issue_ioの管理領域IOのリトライのbioのページ構造体のアドレス*//*P1021052*/
	unsigned int mng_retryio_buf_size;		/* hvr_rpl_mng_issue_ioの管理領域IOのリトライのbioのサイズ*//*P1021052*/
	unsigned int mng_retryio_buf_off;		/* hvr_rpl_mng_issue_ioの管理領域IOのリトライのbioのオフセット*//*P1021052*/
	char *mng_retryio_buffer;			/* 管理領域IOのリトライデータのアドレス。					*P1021149*
							 * vmallocで確保した領域は1pageではおさまらず、連続したpage領域でもないため、	*P1021149*
							 * リトライ時は1pageずつ設定しなおす必要がある					*P1021149*
							 */
	int update_bitmap_start;			/* 差分bitmap残りの開始位置*//*P1021153*/
	int update_bitmap_end;				/* 差分bitmap残りの終了位置*//*P1021153*/
	/* TBD */
	
	int	p_rmng_upd_status;			/* 管理領域更新ビット */
	int	p_req_refcount; 			/* hrdevで受領したrequestの参照カウンタ */
	int	rcmnd_refcount;				/* rcmndの参照カウンタ。0になったらrcmndが解放される */

	struct work_struct	rcmnd_free_work;	/* 自身のrcmndを解放するためのwork */

	struct work_struct	rcmnd_retry_local_io_work;	/* pri,sec: ローカル側ボリュームへ発行したrequestの
								 * リトライ(requestの再発行)の遅延実行用work
								 * requestの完了の延長で使用する */
	struct work_struct	rcmnd_bitmap_upd_split_work;	/* 差分ビットマップ分割書き込み用work */	/*P1021118*/
	/* プライマリ側タイマー */
/*P1020951 TO_P1 delete */

	/* TO_P2(セカンダリへのIO完了タイムアウト) */
	struct timer_list	p_tm_sec_iodone_timer;		/* タイマー本体 */
	int			p_tm_sec_iodone_status;		/* タイマーの状態 */
	hvr_sec_iodone_to_fn	p_tm_sec_iodone_to_fn;		/* タイムアウト時の呼び出し関数 */
	int			p_tm_sec_iodone_to_hz;		/* タイムアウト時間(Hz) */
	unsigned long long	p_tm_sec_iodone_start_time;	/* タイマー開始時刻(jiffies) */
	int			p_to2_retryout;			/* リトライアウト実施済みか否か */

	/* TO_P3(ローカルボリュームへのIO(管理領域含む)タイムアウト) */
	struct timer_list	p_tm_local_io_timer;		/* タイマー本体 */
	int			p_tm_local_io_status;		/* タイマーの状態 */
	hvr_local_io_to_fn	p_tm_local_io_to_fn;		/* タイムアウト時の呼び出し関数 */
	int			p_tm_local_io_to_hz;		/* タイムアウト時間(Hz) */
	unsigned long long	p_tm_local_io_start_time;	/* タイマー開始時刻(jiffies) */

	/* セカンダリ側タイマー */
	/* TO_S1(ローカルボリュームへのIO(管理領域含む)タイムアウト) */
	struct timer_list	s_tm_local_io_timer;		/* タイマー本体 */
	int			s_tm_local_io_status;		/* タイマーの状態 */
	hvr_local_io_to_fn	s_tm_local_io_to_fn;		/* タイムアウト時の呼び出し関数 */
	int			s_tm_local_io_to_hz;		/* タイムアウト時間(Hz) */
	unsigned long long	s_tm_local_io_start_time;	/* タイマー開始時刻(jiffies) */

	/* TO_S2(ビットマップ送信タイムアウト) */
	struct timer_list	s_tm_bm_io_timer;		/* タイマー本体 */
	int			s_tm_bm_io_status;		/* タイマーの状態 */
	hvr_sec_iodone_to_fn	s_tm_bm_io_to_fn;		/* タイムアウト時の呼び出し関数 */
	int			s_tm_bm_io_to_hz;		/* タイムアウト時間(Hz) */
	unsigned long long	s_tm_bm_io_start_time;		/* タイマー開始時刻(jiffies) */

	/* TO_S3(擬似デバイスのIO完了タイムアウト) */
	struct timer_list	s_tm_rpl_iodone_timer;		/* タイマー本体 */
	int			s_tm_rpl_iodone_status;		/* タイマーの状態 */
	hvr_sec_iodone_to_fn	s_tm_rpl_iodone_to_fn;		/* タイムアウト時の呼び出し関数 */
	int			s_tm_rpl_iodone_to_hz;		/* タイムアウト時間(Hz) */
	unsigned long long	s_tm_rpl_iodone_start_time;	/* タイマー開始時刻(jiffies) */

	unsigned long long 	s_tm_retry_bm_io_interval;	/* todo fixme */
	int			s_tm_retry_bm_io_max_count;
	int			s_tm_retry_bm_io_cur_count;
	int			s_tm_retry_rpl_iodone_max_count;	/* write_complete 送信リトライMAX*//*P1020986*/
	int			s_tm_retry_rpl_iodone_cur_count;	/* write complete 送信リトライ回数*//*P1020986*/
};

/* レプリケーション用擬似デバイスのrequestの配下のprivateデータ */
struct hvr_drv_private {
	struct hvr_rpl_cmnd *rpl_cmnd;
	struct hvr_rpl_cmnd *back;				    /*P0000106*/
};

/*P1020945 begin*/
/* 通信断時に戻す対象を記録する構造体 */
struct hvr_save_block {
	int dsm_type;		/* 対象がclusterかrdevかを記録する */
	int rdev_id;		/* 対象がrdevの場合、rdev_idを記録する
				 * clusterの場合は0固定
				 */
};
/*P1020945 end*/


extern struct hvr_dev_registry hvr_dev_reg;

/*-----------------------------------------------------*/
/* デバイスレジストリ(登録・管理)機能 */
/*-----------------------------------------------------*/
void hvr_init_dev_registry(void);
struct hvr_vol_device *hvr_register_vol_device(
			enum hvr_vol_type type,
			const char *dev_path,
			const char *model,
			const char *serial,
			const int  partition,			/*P1010119*/
			const char *alias,
			int vdev_id,				/*P1010438*/
			struct hvr_blkdev_timeout_ctrl *timeout_ctrl);	/*P1021520*/
void hvr_unregister_vol_device(struct hvr_vol_device *hvdev);
struct hvr_vol_device * hvr_get_vdev_by_alias(const char *alias);
struct hvr_vol_device * hvr_get_vdev_by_id(int dev_id);

/*-----------------------------------------------------*/
/* major番号の登録/解除 */
/*-----------------------------------------------------*/
int hvr_register_rpl_dev_major(void);
void hvr_unregister_rpl_dev_major(void);

/*-----------------------------------------------------*/
/* 擬似デバイス作成(create)/削除(delete)機能 */
/*-----------------------------------------------------*/
struct hvr_rpl_device *hvr_alloc_rpl_device(const char *rpl_dev_name,
					struct hvr_vol_device *hvdev1,
					struct hvr_vol_device *hvdev2,
					int rdev_id,
					int is_reconnect);	/*P1021203*/
int *hvr_delete_rpl_device(struct hvr_rpl_device);

/*-----------------------------------------------------*/
/* 擬似デバイス構成(config)機能 */
/*-----------------------------------------------------*/
struct hvr_rpl_device *hvr_config_rpl_device(
					struct hvr_vol_device *hvdev1,
					struct hvr_vol_device *hvdev2); 
struct hvr_rpl_device *hvr_config_all_rpl_devices(void); 
int  hvr_unconfig_rpl_device(struct hvr_rpl_device *hrdev);
struct hvr_vol_device * hvr_vdev_create(
				int vdev_id,
				struct hvr_blkdev_timeout_ctrl *timeout_ctrl);	/*P1010438*//*P1021520*/

/*-----------------------------------------------------*/
/* 擬似デバイスIO */
/*-----------------------------------------------------*/
void hvr_end_clone_bio(struct bio *clone);			/*P0000019*/
void hvr_end_rplmng_bio(struct bio *bio);
extern void hvr_rpl_complete(struct request *);
extern blk_status_t hvr_rpl_dev_queue_rq(
				struct blk_mq_hw_ctx *hw_ctx,
				const struct blk_mq_queue_data *qd);
extern int hvr_rpl_mng_update_state(
	struct hvr_vol_device *hvdev,
	int rpl_id);

/*-----------------------------------------------------*/
/* 管理領域のパーティション探索 */
/*-----------------------------------------------------*/
extern struct block_device *hvr_search_lowest_sector_parttion_from_bdev(
			struct block_device *bdev_whole);
extern sector_t hvr_get_rplmng_start_sector_from_bdev(
			struct block_device *bdev_whole);
extern int hvr_search_start_sector_parttion_from_bdev(		/*P1010126*/
			struct block_device *bdev_whole,	/*P1010126*/
			int partition,				/*P1010126*/
			unsigned long long *part_sec_start,	/*P1010126*/
			unsigned long long *part_sec_size);	/*P1010126*/
extern int hvr_ioctl_rpl_mng_io(
			struct hvr_vol_device *hvdev,
			unsigned long long lba,
			char *buffer,
			unsigned int buffer_size,
			enum dma_data_direction direct,
			int type);
/*P1021070 begin*/
extern int hvr_ioctl_rpl_mng_io_timeout(
			struct hvr_vol_device *hvdev,
			unsigned long long lba,
			char *buffer,
			unsigned int buffer_size,
			enum dma_data_direction direct,
			int type,
			unsigned long timeout);
/*P1021070 end*/
extern void hvr_update_rplmng_cache(
			struct hvr_vol_device *hvdev,
			struct hvr_rplmng *iobuf);
extern int hvr_get_ndevid_by_serial(const char *serial_number);	/*P1021245*/
extern struct hvr_vol_device *hvr_get_vdev_by_vol_id_and_partition(/*P1021242*/
			char *vol_id, int partition);	/*P1021242*/
extern struct hvr_vol_device *hvr_get_vdev_by_vol_devname(
			char *devname);
extern struct hvr_rpl_device *hvr_get_rdev_by_rpl_devname(
			char *devname);
extern void hvr_hvdev_ref(
			struct hvr_vol_device *hvdev);
extern void hvr_hvdev_unref(
			struct hvr_vol_device *hvdev);
extern int hvr_rplmng_bit_count(			/*P1021040*/
    struct hvr_rpl_device *hrdev,			/*P1021040*/
    unsigned long *rplmng_bit_count_ptr);		/*P1021147*/
extern int hvr_get_diff_size(		/*P1021040*//*P1021136*/
	struct hvr_vol_device *hvdev,			/*P1021040*/
	unsigned char *bitmap,				/*P1021040*/
	unsigned long diff_bit,				/*P1021040*//*P1021136*/
	struct hvr_repli_sync_arg *arg_ptr);		/*P1021136*/
/*P1021114*/
/*P1021040 end*/	
/*-----------------------------------------------------*/
/* 構造体探索 */
/*-----------------------------------------------------*/
struct hvr_connection *hvr_get_connection_by_hvdev(struct hvr_vol_device *hvdev);
struct hvr_connection *hvr_get_connection_by_hosts(struct hvr_host *from, struct hvr_host *to);
struct hvr_connection *hvr_get_connection_to_remote_2host(void);    /*P1010438*/

/*-----------------------------------------------------*/
/* 管理領域IO */
/*-----------------------------------------------------*/
int hvr_rpl_mng_make_and_send_request(
	struct hvr_vol_device *hvdev,
	unsigned long long	lba,
	char		*buffer,
	unsigned int	buffer_size,
	enum dma_data_direction	direct);
/*P1021069 begin*/
int hvr_rpl_mng_make_and_send_request_timeout(
	struct hvr_vol_device *hvdev,
	unsigned long long	lba,
	char		*buffer,
	unsigned int	buffer_size,
	enum dma_data_direction	direct,
	unsigned long timeout);
/*P1021069 end*/

/*-----------------------------------------------------*/
/* hvr_rpl_device構造体配下の情報探索 */
/*-----------------------------------------------------*/
/*P0000004 begin */
extern int hvr_get_hvdev_rpl_id(
		struct hvr_rpl_device *hrdev,
		enum hvr_vol_type type);
extern struct hvr_vol_device *hvr_get_local_hvdev(
		struct hvr_rpl_device *hrdev);

extern struct hvr_vol_device *hvr_get_remote_hvdev(
		struct hvr_rpl_device *hrdev);
/*P0000004 end */
extern struct hvr_vol_device *hvr_get_hvdev_by_type(	/*P1020690*/
	struct hvr_rpl_device *hrdev,			/*P1020690*/
	enum hvr_vol_type type);			/*P1020690*/
/*-----------------------------------------------------*/
/* seq_noによるIO完了設定、検索 */
/*-----------------------------------------------------*/
int hvr_s_check_ioseq_completed(
		struct hvr_rpl_device *hrdev,
		unsigned int ioseq);
struct hvr_rpl_cmnd *hvr_rq_to_local_rpl_cmnd(struct request *req);

/*-----------------------------------------------------*/
/* 動作制御オプション                                  */
/*-----------------------------------------------------*/
int hvr_apply_control_opt(struct hvr_rpl_device *hrdev,		/*P1020956*/
			   struct hvr_vol_device *hvdev_local,
			   struct hvr_vol_device *hvdev_remote);

/*-----------------------------------------------------*/
/* 差分ビットマップ領域 */
/*-----------------------------------------------------*/
struct hvr_diff_bitmap_info *hvr_alloc_diff_bitmap_info(struct hvr_rpl_device *hrdev);
void hvr_free_diff_bitmap_info(struct hvr_diff_bitmap_info *bitmap_info);

/*-----------------------------------------------------*/
/* dirty領域 */
/*-----------------------------------------------------*/
extern int hvr_check_write_part_all_dirty(unsigned long long write_lba, unsigned long long write_bsize, struct hvr_dirty_record_area *darea);
int hvr_check_bit_of_bitmap(int start_bit_off, int end_bit_off, unsigned char *diff_bitmap_area);	/*P1021040*/

/* P1020786 begin */
int hvr_determine_dirty_write_action(				/*P1020824*/
	struct hvr_rpl_device *hrdev,			/* i : Write先のhrdev構造体 */
	unsigned long long lba,				/* i : Writeの先頭LBA */
	unsigned long long sectors);			/* i  : 512B単位のWrite長	P1020824
							 *      (dirtyレコード上の長さ	P1020824
							 *       単位128kBとは異なる) */	/*P1020824*/

int hvr_update_dirty_area_and_mng(
	struct hvr_rpl_device *hrdev,			/* i : 差分管理の対象となる
							 *     hrdev構造体 
							 */
	struct hvr_rpl_cmnd *rcmnd);			/* i  : 差分管理の対象となる 
							 *	rcmnd構造体 
							 */
int hvr_insert_rcmnd_to_dirty_mng(
	struct hvr_rpl_device *hrdev,			/* i  : 対象となる
							 *	hrdev構造体 
							 */
	struct hvr_rpl_cmnd *rcmnd);			/* i  : 対象となる 
							 *	rcmnd構造体 
							 */
int hvr_check_exceed_dirty_limit(
	struct hvr_rpl_device *hrdev);			/* i  : dirty_mng構造体を管理する
							 *      レプリケーション擬似デバイスの
							 *	hrdev構造体 
							 */
int hvr_dirty_mng_update_rcmnd(
	struct hvr_rpl_device	*hrdev,			/* i  : dirty_mng構造体を管理する
							 *      sdMのhdev構造体 
							 */
	struct hvr_rpl_cmnd *rcmnd,			/* i  : 対象となる 
							 *	rcmnd構造体 
							 */
	struct list_head	*head);			/* i  : 新たにdirty_mng構造体を取得した
							 *      場合のLRUリストへの挿入先 
							 *      (取得したdirty_mngをheadの後ろ
							 *       に挿入する)
							 */
/* P1020786 end */

int hvr_dirty_mng_update(struct hvr_rpl_device *hrdev, struct list_head	*head);

extern struct hvr_dirty_mng *hvr_alloc_dirty_mng(struct hvr_rpl_device *hrdev);
extern void hvr_free_dirty_resource(struct hvr_dirty_areas *cache, struct list_head *list);
extern struct hvr_dirty_mng *hvr_dirty_mng_renew(struct hvr_rpl_device *hrdev, unsigned long long start_lba, unsigned long long end_lba, struct list_head *head);

/* P1020830 begin */
struct list_head *hvr_rcmnd_get_list_head(
	struct hvr_rinfo *rinfo,			/* i  : 対象のrinfo */
	struct list_head *entry);			/* i  : 対象のrcmnd->entry */
/* P1020830 end */
/* P1020786 begin */
int hvr_dirty_mng_shrink(
	struct hvr_rpl_device	*hrdev);		/* i  : dirty_mng構造体を管理する
							 *      レプリケーション擬似デバイスの
							 *	hrdev構造体 
							 */
/* P1020786 end */

extern int hvr_write_diff_bitmap(struct hvr_rpl_device *hrdev, unsigned long long write_lba, unsigned long long write_bsize);
int hvr_check_bitmap_diff_thold(struct hvr_rpl_device *hrdev);	/*P1021040*/
int hvr_check_diff_bitmap_update(struct hvr_rpl_device *hrdev, unsigned long long lba, unsigned long long bsize);
int hvr_make_dirty_resource(struct hvr_rpl_device *hrdev);

int hvr_alloc_dirty_resource( struct hvr_rpl_device *hrdev, int alloc_num, struct hvr_dirty_areas **dareas, struct list_head *free_list, struct list_head *static_list);
void hvr_queue_retry_io_local(struct hvr_rpl_cmnd *rcmnd);
void hvr_do_retry_io_local_work(struct work_struct *work);
/* P1020786 begin */
int hvr_init_dirty_area_and_mng(				/*P1020824*/
	struct hvr_rpl_device *hrdev);			/* i  : 対象となる
							 *	hrdev構造体 
							 */
/* P1020786 end */

int hvr_decide_retry_type_local(struct hvr_rpl_device *hrdev,struct hvr_rpl_cmnd *rpl_cmnd, int id_local);
/*P1021245 begin*/
int hvr_check_ioerr_by_nodsm(struct hvr_rpl_device *hrdev, struct request *req);
struct request *hvr_alloc_request_and_check_status(
	struct request_queue *q,
	blk_opf_t opf,
	blk_mq_req_flags_t flags,
	struct hvr_rpl_device *hrdev,
	int acc_check);
/*P1021245 end*/
struct hvr_rpl_cmnd *hvr_alloc_rpl_cmnd(struct request *req, struct hvr_rpl_device *hrdev, struct hvr_rpl_cmnd *prealcd_rcmnd);
struct hvr_rpl_cmnd *hvr_prealloc_rpl_cmnd(void);
void hvr_free_prealloced_rpl_cmnd(struct hvr_rpl_cmnd *prealcd_rcmnd);

struct hvr_connection *hvr_get_connection_by_src_addr(
struct hvr_host *desthost, struct sockaddr_in *srcaddr_in, int protocol);	/*P1010121*/
int hvr_get_connection_id(struct hvr_connection *conn);				/*P1010121*/
struct hvr_rpl_device *hvr_get_rdev_by_id(int rdev_id);
int hvr_get_dsm_host_by_hostname(const char *hostname, int rdev_id);
int hvr_check_dsm_open_count(struct hvr_rpl_device *hrdev);


void hvr_wait_for_completion(struct completion *event);
int hvr_clone_req_and_issue_local(struct hvr_rpl_device *hrdev,
				  struct request *req_rpl,
				  struct hvr_rpl_cmnd *rpl_cmnd);
int hvr_setup_request_for_retry(struct hvr_rpl_device *hrdev, struct request *req, struct hvr_rpl_cmnd *rcmnd);	/*P1021000*/
/*P1020821 begin*/
int hvr_rpl_mng_issue_io(struct hvr_rpl_device *hrdev, 
			 struct hvr_rpl_cmnd *rcmnd, 
			 unsigned long long lba, 
			 unsigned int buf_sz, 
			 char *buffer, 				/*P1020863*/
			 enum dma_data_direction direct);
/*P1020821 end*/
void hvr_build_pkt_cmn_header_iopath(unsigned int type, unsigned int cluster_id,
				     struct hvr_packet_cmn_hdr *hdr);
int hvr_recv_wdata_cmpl(struct hvr_pkt_io_cmpl_hdr *hdr, struct page *pages);
enum rq_end_io_ret hvr_local_rpl_mng_iocomplete(struct request *req,
						blk_status_t blk_status,
						struct hvr_rpl_cmnd *rcmnd);
extern void hvr_retryout_local_rpl_mng_req(struct hvr_rpl_device *hrdev, struct hvr_rpl_cmnd *rcmnd);/*P1021245*/
int hvr_blockade_rdev(struct hvr_rpl_device *hrdev);		/*P1021064*/
void hvr_io_cancellation_repli(struct hvr_rpl_device *hrdev);
int hvr_io_fencing_repli(struct hvr_rpl_device *hrdev, int use_io_cancel, unsigned long *irq);	/*P1020726*/
int hvr_ioseq_compare(unsigned int left, unsigned int right);

int hvr_p_check_ioseq_completed(struct hvr_rpl_device *hrdev,
				unsigned long ioseq);
void hvr_issue_write_local_work(struct work_struct *work);
void hvr_update_rplmng_work(struct work_struct *work);
void hvr_try_free_rplmng_rcmnd(struct hvr_rpl_cmnd *rcmnd);	    /*P1020929*/
int hvr_check_io_rplmng_conflict(struct hvr_rpl_device *hrdev, struct request *req);		/*P1020483*/
enum rq_end_io_ret hvr_end_s_local_rq(struct request *local_req, blk_status_t blk_status);
void hvr_rplmng_ioerror_work(struct work_struct *work);			/*P1020927*/
void hvr_bitmap_upd_split_work(struct work_struct *work);		/*P1021118*/

/*P1020732 begin*/
int hvr_stale_rdev(struct hvr_rpl_device *hrdev, int stale_id);

enum rq_end_io_ret hvr_end_s_local_rplmng_rq(struct request *local_req, blk_status_t blk_status);
struct hvr_host *hvr_get_sec_host(struct hvr_vol_device *hvdev,
				   enum hvr_vol_type type);
int hvr_sec_ioerr_activity_disable(struct hvr_rpl_device *hrdev,
				   enum hvr_vol_type type);
int hvr_ha_mon_req_check_com(struct hvr_rpl_device *hrdev, struct hvr_rpl_cmnd *rcmnd);
int hvr_ha_mon_req_dev_stale(struct hvr_rpl_device *hrdev);	    /*P1020929*/
/*P1020732 end*/
/*P1020945 begin*/
struct hvr_rplmng *hvr_alloc_save_rplmng(void);
void hvr_save_rplmng_from_hvdev(struct hvr_rplmng *save_rpl_mng, struct hvr_vol_device *hvdev_ptr);
void hvr_save_dsm_block(int dsm_type, int rdev_id, struct hvr_save_block *save_block);
/*P1020945 end*/
void hvr_recover_dsm_rollback_to_local(			/*P1020951*/
	struct hvr_save_block *save_block);		/*P1020951*/
void hvr_suspend_repli_blkio(struct hvr_rpl_device *hrdev);	/*P1021130*/
void hvr_restart_repli_blkio(struct hvr_rpl_device *hrdev);	/*P1021130*/
/*P1021386 delete*/
void hvr_write_lba_list_del(struct hvr_rpl_device *hrdev, struct hvr_rpl_cmnd *rcmnd);	/*P1021386*/

int hvr_rpl_open(struct block_device *bdev, fmode_t mode);
void hvr_rpl_close(struct gendisk *gd, fmode_t mode);

unsigned long hvr_get_bit_limit_count(struct hvr_rpl_device *hrdev);
unsigned long hvr_get_bit_unit_size(struct hvr_rpl_device *hrdev);
unsigned long hvr_get_pre_use_bit_count(struct hvr_rpl_device *hrdev, struct hvr_diff_bitmap_area *bitmap);	/*P1021040*/
/*P1021040 begin*/
int hvr_convert_dirty_to_diff_bitmap(
	struct hvr_dirty_record_area	*dirty_iobuf,
	struct hvr_diff_bitmap_info		*bitinfo,
	int *new_diff_bit_out);
/*P1021040 end*/
extern int hvr_ioseq_compare(unsigned int left, unsigned int right);
extern int hvr_ioseq_compare_list(struct list_head *left, struct list_head *right);
extern void hvr_list_add_sorted(struct list_head *new, struct list_head *head, hvr_compare_fn cmp_fn);

extern int hvr_get_vdev_id_by_alias(const char *alias);		/*P1010438*/
/*P1021245 begin*/
extern int hvr_set_hrdev_to_hndev(
	struct hvr_rpl_device	*hrdev,
	struct hvr_nvme_device	*hndev);
extern int hvr_unset_hrdev_from_hndev(
	struct hvr_rpl_device	*hrdev,
	struct hvr_nvme_device	*hndev);
/*P1021245 end*/

int hvr_repli_vdev_dirty_clear(struct hvr_vol_device *vdev);			/*P1020726*/
int hvr_clear_rplmng_area(struct hvr_vol_device *hvdev, int clear_area, unsigned long long mng_lba); /*P1020808*/
int hvr_clear_rplmng_area_timeout(struct hvr_vol_device *hvdev,	/*P1021070*/
	int clear_area,						/*P1021070*/
	unsigned long long mng_lba,				/*P1021070*/
	unsigned long timeout);					/*P1021070*/

int hvr_clear_remote_rpl_mng(struct hvr_vol_device *hvdev, unsigned long long lba, int clear_area); /*P1020808*/

int hvr_setup_clone_rq_bio(struct bio *bio, struct bio *bio_orig, void *data);
extern int hvr_validity_check_dirty_data(struct hvr_vol_device *hvdev,	
	struct hvr_dirty_record_area	*dirty_record_area, 
	unsigned long		rplmng_lba);	/*P1021040*/
extern int hvr_repli_syncing_update_hvdev_rplmng_state(
	struct hvr_rpl_device *hrdev,
	struct hvr_vol_device *hvdev,
	unsigned long long rplmng_lba,
	int rpl_id,						/*P1021040*//*P1021130*/
	unsigned long timeout);					/*P1021130*/
/*P1021040 begin*/
extern int hvr_ioctl_repli_bitmap_io(
	struct hvr_rpl_device *hrdev,
	struct hvr_vol_device *hvdev,
	unsigned long long lba,
	char *bitmap,
	enum dma_data_direction	direct,				/*P1021130*/
	unsigned long timeout);					/*P1021130*/
/*P1021040 end*/
/*P1021245 begin*/
extern int hvr_get_nvme_controller_reset_sysfs_path(struct pci_dev *pdev, struct device *ctrl_dev, char *buf, size_t buf_size);
extern struct device *hvr_nvme_bdev_to_ctrl_dev(struct block_device *bdev);
extern struct pci_dev *hvr_nvme_ctrl_dev_to_pci_dev(struct device *ctrl_dev);
extern int hvr_execute_nvme_sysfs_ctrlreset(char *sysfspath);
extern void hvr_dec_p_localreq_allocated(struct hvr_rpl_device *hrdev);
extern void hvr_retryout_local_rq_work(struct work_struct *work);
extern void hvr_retryout_local_rq(blk_status_t blk_status, struct hvr_rpl_device *hrdev, struct hvr_rpl_cmnd *rcmnd, unsigned long irq);
extern void hvr_prepare_and_queue_nvme_ctrl_reset_work(struct work_struct *work);
extern void hvr_nvme_ctrl_reset_work(struct work_struct *work);
extern void hvr_wait_for_completion_nvme_reset(struct completion *comp,struct hvr_nvme_device *hndev);
/*P1021245 end*/
extern unsigned long hvr_wait_for_completion_nvme_reset_timeout(struct completion *comp, struct hvr_nvme_device *hndev, unsigned long timeout);	/*P1021305*/
#endif  /* __HVR_REPLICATION_DEVICE_H_ */
