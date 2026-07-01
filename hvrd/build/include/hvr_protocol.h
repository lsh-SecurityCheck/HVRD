/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#ifndef __HVR_PROTOCOL_H
#define __HVR_PROTOCOL_H

#include <linux/types.h>

#define HVR_EXPECTED_MTU	9001	/* 本製品がサポートするMTU[byte] */
#define HVR_PACKET_MAGIC	0x44525648	/* 本製品のパケット先頭のマジック番号 */
						/*   ASCIIコードで"HVRD" の値     */
#define HVR_PACKET_VER		0x0001		/* 本製品のパケット構造のバージョン */

/***********************************************/
/*  UDPパケットの定義部                        */
/***********************************************/

/* パケットの種別の値 */
/* 種別情報(4bit) */
enum hvr_pkt_type_bits {
	_HVR_PKT_TYP_USR_WRITE = 0x1,	/* Write要求用 */
	_HVR_PKT_TYP_USR_READ  = 0x2,	/* Read要求用(01-01では使用しない) */
	_HVR_PKT_TYP_MNG_WRITE = 0x3,	/* 管理領域Write用 */
	_HVR_PKT_TYP_MNG_READ  = 0x4,	/* 管理領域Read用(01-01では使用しない) */
};
/* 種別詳細(4bit) */
enum hvr_pkt_type_detail_bits {
	_HVR_PKT_DTL_WR_SND       = 0x1,	/* Writeデータ送信(pkt①) */
	_HVR_PKT_DTL_WR_CMPL      = 0x2,	/* Write完了通知(pkt②) */
	_HVR_PKT_DTL_IO_DONE      = 0x3,	/* IO完了通知(pkt③) */
	_HVR_PKT_DTL_RECV_BM      = 0x4,	/* 受信ビットマップ通知 */
	_HVR_PKT_DTL_MNG_UPD_REQ  = 0x5,	/* 管理領域更新要求 */
	_HVR_PKT_DTL_MNG_UPD_DONE = 0x6,	/* 管理領域更新完了通知 */
};

/* 経路種別(4bit) */
enum hvr_pkt_rt_bits {
	_HVR_PKT_RT_PRI_TO_SEC = 0x1,	/* primary→secondary */
	_HVR_PKT_RT_SEC_TO_PRI = 0x2,	/* secondary→primary */
	_HVR_PKT_RT_PRI_TO_ALL = 0x3,	/* primary→全ホスト */
};

/* 形式(4bit) */
enum hvr_pkt_fmt_bits {
	_HVR_PKT_FMT_TYPE1 = 0x1,	/* 形式1 */
	_HVR_PKT_FMT_TYPE2 = 0x2,	/* 形式2 */
	_HVR_PKT_FMT_TYPE3 = 0x3,	/* 形式3 */
};

/* パケットの種別(16bit)の値の下位何ビット目に格納されるか */
#define HVR_PKT_TYPE_BITS		12
#define HVR_PKT_TYPE_DETAIL_BITS	8
#define HVR_PKT_RT_BITS			4
#define HVR_PKT_FMT_BITS		0

/* 種別情報 */
#define HVR_PKT_TYP_USR_WRITE	\
		(_HVR_PKT_TYP_USR_WRITE << HVR_PKT_TYPE_BITS)
#define HVR_PKT_TYP_USR_READ	\
		(_HVR_PKT_TYP_USR_READ << HVR_PKT_TYPE_BITS)
#define HVR_PKT_TYP_MNG_WRITE	\
		(_HVR_PKT_TYP_MNG_WRITE << HVR_PKT_TYPE_BITS)
#define HVR_PKT_TYP_MNG_READ	\
		(_HVR_PKT_TYP_MNG_READ << HVR_PKT_TYPE_BITS)

/* 種別詳細 */
#define HVR_PKT_DTL_WR_SND		\
		(_HVR_PKT_DTL_WR_SND << HVR_PKT_TYPE_DETAIL_BITS)
#define HVR_PKT_DTL_WR_CMPL		\
		(_HVR_PKT_DTL_WR_CMPL << HVR_PKT_TYPE_DETAIL_BITS)
#define HVR_PKT_DTL_IO_DONE		\
		(_HVR_PKT_DTL_IO_DONE << HVR_PKT_TYPE_DETAIL_BITS)
#define HVR_PKT_DTL_RECV_BM		\
		(_HVR_PKT_DTL_RECV_BM << HVR_PKT_TYPE_DETAIL_BITS)
#define HVR_PKT_DTL_MNG_UPD_REQ		\
		(_HVR_PKT_DTL_MNG_UPD_REQ << HVR_PKT_TYPE_DETAIL_BITS)
#define HVR_PKT_DTL_MNG_UPD_DONE	\
		(_HVR_PKT_DTL_MNG_UPD_DONE << HVR_PKT_TYPE_DETAIL_BITS)

/* 経路種別 */
#define HVR_PKT_RT_PRI_TO_SEC		\
		(_HVR_PKT_RT_PRI_TO_SEC << HVR_PKT_RT_BITS)
#define HVR_PKT_RT_SEC_TO_PRI		\
		(_HVR_PKT_RT_SEC_TO_PRI << HVR_PKT_RT_BITS)
#define HVR_PKT_RT_PRI_TO_ALL		\
		(_HVR_PKT_RT_PRI_TO_ALL << HVR_PKT_RT_BITS)

/* 形式 */
#define HVR_PKT_FMT_TYPE1		\
		(_HVR_PKT_FMT_TYPE1 << HVR_PKT_FMT_BITS)
#define HVR_PKT_FMT_TYPE2		\
		(_HVR_PKT_FMT_TYPE2 << HVR_PKT_FMT_BITS)
#define HVR_PKT_FMT_TYPE3		\
		(_HVR_PKT_FMT_TYPE3 << HVR_PKT_FMT_BITS)

/* パケットの種別の01-01で有効な値 */
#define HVR_PKT_PRI_SEC_WDATA	\
	(HVR_PKT_TYP_USR_WRITE | HVR_PKT_DTL_WR_SND |	\
	 HVR_PKT_RT_PRI_TO_SEC | HVR_PKT_FMT_TYPE1)

#define HVR_PKT_PRI_ALL_UPD_MNG_REQ	\
	(HVR_PKT_TYP_MNG_WRITE | HVR_PKT_DTL_MNG_UPD_REQ |	\
	 HVR_PKT_RT_PRI_TO_ALL | HVR_PKT_FMT_TYPE1)

#define HVR_PKT_SEC_PRI_WR_CMPL	\
	(HVR_PKT_TYP_USR_WRITE | HVR_PKT_DTL_WR_CMPL |	\
	 HVR_PKT_RT_SEC_TO_PRI | HVR_PKT_FMT_TYPE2)

#define HVR_PKT_SEC_PRI_BM	\
	(HVR_PKT_TYP_USR_WRITE | HVR_PKT_DTL_RECV_BM | \
	 HVR_PKT_RT_SEC_TO_PRI | HVR_PKT_FMT_TYPE2)

#define HVR_PKT_SEC_PRI_UP_MNG_DONE	\
	(_HVR_PKT_TYP_MNG_WRITE	| HVR_PKT_DTL_MNG_UPD_DONE |	\
	 HVR_PKT_RT_SEC_TO_PRI  | HVR_PKT_FMT_TYPE2)

#define HVR_PKT_PRI_SEC_IOCMPL	\
	(HVR_PKT_TYP_USR_WRITE | HVR_PKT_DTL_IO_DONE |	\
	 HVR_PKT_RT_PRI_TO_SEC | HVR_PKT_FMT_TYPE3)

/* 共通ヘッダの「パケットの種類」を組み立てて返す関数 */
static inline unsigned int hvr_build_pkt_type(
	enum hvr_pkt_type_bits typ,		/* 種別情報 */
	enum hvr_pkt_type_detail_bits dtl,	/* 種別詳細 */
	enum hvr_pkt_rt_bits rt,		/* 経路種別 */
	enum hvr_pkt_fmt_bits fmt)
{
	return ((typ << HVR_PKT_TYPE_BITS) |
		(dtl << HVR_PKT_TYPE_DETAIL_BITS) |
		(rt << HVR_PKT_RT_BITS) |
		(fmt << HVR_PKT_FMT_BITS));
}	

/* パケットの種別が有効な値であるかを判定する関数 */
static inline bool hvr_pkt_type_valid(u16 pkt_type)
{
	/* 01-01であり得るパケットの種別の値の組み合わせであれば有効 */
	if ((pkt_type == HVR_PKT_PRI_SEC_WDATA) ||
	    (pkt_type == HVR_PKT_PRI_ALL_UPD_MNG_REQ) ||
	    (pkt_type == HVR_PKT_SEC_PRI_WR_CMPL) ||
	    (pkt_type == HVR_PKT_SEC_PRI_BM) ||
	    (pkt_type == HVR_PKT_SEC_PRI_UP_MNG_DONE) ||
	    (pkt_type == HVR_PKT_PRI_SEC_IOCMPL)) {
		return 1;
	}

	return 0;
}

/* パケットの共通ヘッダのサイズ(バイト) */
#define HVR_HEADER_CMN_SZ	16	
/* パケットの個別ヘッダのサイズ(バイト) */
#define HVR_HEADER_SPC_SZ	88
/* パケットの個別ヘッダと共通ヘッダのサイズの合計(バイト) */
#define HVR_HEADER_SZ		(HVR_HEADER_CMN_SZ + HVR_HEADER_SPC_SZ)

/* パケットのデータ部のサイズ */
#define HVR_PKT_DATA_NUM_PAGES	2
#define HVR_PKT_DATA_MAX_SIZE	(PAGE_SIZE * HVR_PKT_DATA_NUM_PAGES)	/* 8KB */
#define HVR_DATA_PAGE_ORDER 	(get_order(HVR_PKT_DATA_MAX_SIZE))	/* 1 */

#define HVR_PKT_DATA_MAX_VECS	(8)	/* 1パケットへ格納できる最大ページ数 */
#define HVR_PKT_VECSIZE		(1 + HVR_PKT_DATA_MAX_VECS)

/* 受信サイズ */
#define HVR_RECV_SZ	(HVR_HEADER_SZ + HVR_PKT_DATA_MAX_SIZE)

#define HVR_RECV_BM_BITS	512  /* 受信済みパケットのビットマップ幅 [bit] */
#define HVR_RECV_BM_BYTES	(BITS_TO_BYTES(HVR_RECV_BM_BITS))

/* 管理領域更新要求 */
#define HVR_PKT_REQ_MNG_STALE	1	/* stale化要求 */
#define HVR_PKT_REQ_MNG_SYNC	2	/* sync要求 */

struct hvr_mrmng_upd {
	char type;			/* 要求の種類 */
};

/* HVRパケット共通ヘッダ(16バイト) */
struct hvr_packet_cmn_hdr {
	u32 hvr_magic;		/* マジックナンバ */
	u32 cluster_id;		/* クラスタID */
	u16 ver;		/* パケットのバージョン */
	u16 pkt_type;		/* パケットの種類 */
	u8  reserved[4];	/* 予備領域 */
};

/* UDPパケット 形式1 (大きさは共通ヘッダ込みで104バイト) */
struct hvr_pkt_wdata_hdr {
	struct hvr_packet_cmn_hdr cmn_hdr;
	u16 dev_id;		/* 擬似デバイスID */
	u8 reserved_1[1];	/* 予備領域(1バイト) */
	u8 retries;		/* リトライ回数 */
	u32 ioseq;		/* IOシーケンス番号 */
	u64 p_rcmnd_addr;	/* primary側ホストのrpl_cmndアドレス */
	u32 cmd_flags;		/* IO種別 */
	u32 iolength;		/* IO長 */
	u64 sector;		/* 書き込み開始セクタ */
	u16 ioprio;		/* IO優先度 */
	u16 nr_pkts;		/* IOのパケットへの分割数 */
	u16 pkt_seqno;		/* パケットシーケンス番号 */
	u16 pkt_wdata_size;	/* 本パケットに格納された書き込みデータサイズ */
	u32 rplpmg_seqno;	/* 管理領域シーケンス番号 */
	u8 online_dirty_write_in_progress; /*オンライン処理中のdirty書き込みフラグ　P1021249*/
	u8 reserved_2[43];	/* 予備領域(43バイト) */
};

/* UDPパケット 形式2 (大きさは共通ヘッダ込みで104バイト) */
struct hvr_pkt_cmpl_or_bm_hdr {
	struct hvr_packet_cmn_hdr cmn_hdr;
	u16 dev_id;		/* 擬似デバイスID */
	u8 reserved_1[2];	/* 予備領域(2バイト) */
	u32 ioseq;		/* IOシーケンス番号 */
	u64 p_rcmnd_addr;	/* primary側ホストのrpl_cmndアドレス */
	u32 ioresult;		/* IO結果 */
	u8 reserved_2[4];	/* 予備領域(4バイト) */
	DECLARE_BITMAP(recv_bm,
		HVR_RECV_BM_BITS); /* secondary側の書き込みデータの
				    * 受信ビットマップ(512ビット)
				    */
};

/* UDPパケット 形式3 (大きさは共通ヘッダ込みで104バイト) */
struct hvr_pkt_io_cmpl_hdr {
	struct hvr_packet_cmn_hdr cmn_hdr;
	u16 dev_id;		/* 擬似デバイスID */
	u8 reserved_1[2];	/* 予備領域(2バイト) */
	u32 ioseq;		/* IOシーケンス番号 */
	u64 p_rcmnd_addr;	/* primary側ホストのrpl_cmndアドレス */
	u32 ioresult;		/* IO結果 */
	u32 cmpl_ioseq;		/* 完了済みIOシーケンス番号 */
	u8 reserved_2[64];	/* 予備領域(2バイト) */
};

/* 管理領域更新要求(ペイロード部) */
struct hvr_pkt_mng_upd_request {
	u8 type;
};

/***********************************************/
/*  TCPパケットの定義部                        */
/***********************************************/

/* パケットの種別(16bit)の中の[大分類/中分類/小分類/要求or応答]の各ビット位置 */
#define HVR_PKT_TYPE_BITS		12
#define HVR_PKT_SUBTYPE_BITS		8
#define HVR_PKT_SUBSUBTYPE_BITS		4
#define HVR_PKT_RESERVED_BITS		1
#define HVR_PKT_REQ_RES_BITS		0

/* パケットの種別(16bit)の中の[大分類/中分類/小分類/要求or応答]の各ビットマスク */
#define HVR_PKT_TYPE_MASK		0xf000
#define HVR_PKT_SUBTYPE_MASK		0x0f00
#define HVR_PKT_SUBSUBTYPE_MASK		0x00f0
#define HVR_PKT_REQ_RES_MASK		0x0001

/* パケットの種別(16bit)から[大分類/中分類/小分類/要求or応答]を個別に取り出すマクロ */
#define hvr_pkt_type(x)			(((x) & HVR_PKT_TYPE_MASK) >> HVR_PKT_TYPE_BITS)
#define hvr_pkt_subtype(x)		(((x) & HVR_PKT_SUBTYPE_MASK) >> HVR_PKT_SUBTYPE_BITS)
#define hvr_pkt_subsubtype(x)		(((x) & HVR_PKT_SUBSUBTYPE_MASK) >> HVR_PKT_SUBSUBTYPE_BITS)
#define hvr_pkt_req_res(x)		(((x) & HVR_PKT_REQ_RES_MASK) >> HVR_PKT_REQ_RES_BITS)


/*P1020087 begin*/
/* 大分類(Type)の最大要素数 */
#define HVR_OPE_FN_TYP_TBL_SZ		(HVR_PKT_TYP_CMD_COMMON + 1)		/*P1021566*/

/* 各中分類(Subtype)の最大要素数 */
#define HVR_OPE_FN_CLU_TBL_SZ		(HVR_PKT_STYPE_RECONNECT_DSM_RDEV_RECV + 1)
#define HVR_OPE_FN_VOL_TBL_SZ		(HVR_PKT_STYPE_LSALIAS + 1)
#define HVR_OPE_FN_RPL_TBL_SZ		(HVR_PKT_STYPE_END + 1)
#define HVR_OPE_FN_DSM_TBL_SZ		(HVR_PKT_STYPE_W_UNLOCK_REQ_OTHER_HOST + 1)
#define HVR_OPE_FN_LS_TBL_SZ		(HVR_PKT_STYPE_NONE + 1)
#define HVR_OPE_FN_MNGIO_TBL_SZ		(HVR_PKT_STYPE_CLEAR + 1)
#define HVR_OPE_FN_PARAM_TBL_SZ		(HVR_PKT_STYPE_SETPARAM + 1)
#define HVR_OPE_FN_DEVCTL_TBL_SZ	(HVR_PKT_STYPE_UNBLOCKADE + 1)
#define HVR_OPE_FN_COMMON_TBL_SZ	(HVR_PKT_STYPE_GET_CGPID_INFO + 1)	/*P1021566*/
/*P1020087 end*/

/* TCPの共通ヘッダのパケットの種類(2byte)の値 */
/* 種別大分類(15-12bit) */
#define HVR_PKT_TYP_INVALID		0x0	/* 不正な値 */
#define HVR_PKT_TYP_CMD_CLUSTER		0x1	/* hvrclusterコマンド */
#define HVR_PKT_TYP_CMD_VOL		0x2	/* hvrvolコマンド */
#define HVR_PKT_TYP_CMD_RPL		0x3	/* hvrrepliコマンド */
#define HVR_PKT_TYP_DSM			0x4	/* DSM(分散共有メモリ) */
#define HVR_PKT_TYP_LEADER_SELECT	0x5	/* リーダーホスト再選、交代 */
#define HVR_PKT_TYP_RPLMNG_IO		0x6	/* 管理領域IO */
#define HVR_PKT_TYP_CMD_PARAM		0x7	/* hvrsetparamコマンド */
#define HVR_PKT_TYP_CMD_DEVCTL		0x8	/* hvrdevctlコマンド */
#define HVR_PKT_TYP_CMD_COMMON		0x9	/* コマンド共通用 */		/*P1021566*/

/* 種別中分類(11-8bit) */
/*   HVR_PKT_TYP_CMD_CLUSTERの中分類 */
#define HVR_PKT_STYPE_NONE		0x0
#define HVR_PKT_STYPE_ACT		0x1	/* activateオペレーション */
#define HVR_PKT_STYPE_DEACT		0x2	/* deactivateオペレーション */
#define HVR_PKT_STYPE_RECONNECT		0x3	/* reconnectオペレーション *//*P1021203*/
#define HVR_PKT_STYPE_TCP_TRY		0x4	/* reconnect tcp通信チェック *//*P1021203*/
#define HVR_PKT_STYPE_RECONNECT_MODE_UPDATE	0x5	/* 再接続中フラグの更新要求 *//*P1021203*/
#define HVR_PKT_STYPE_RECONNECT_DSM_READ	0x6	/*P1021203*/
#define HVR_PKT_STYPE_RECONNECT_META_INIT	0x7	/*P1021203*/
#define HVR_PKT_STYPE_RECONNECT_DSM_RDEV_RECV	0x8	/*P1021203*/
/*   HVR_PKT_TYP_CMD_VOLの中分類 */
#define HVR_PKT_STYPE_SETALIAS		0x1	/* setaliasオペレーション */
#define HVR_PKT_STYPE_LSALIAS		0x2	/* lsaliasオペレーション */
/*   HVR_PKT_TYP_CMD_RPLの中分類 */
#define HVR_PKT_STYPE_ENABLE		0x1	/* enableオペレーション */
#define HVR_PKT_STYPE_ENABLE_VDEV_CREATE	0x5		    /*P1010438*/
						/* enableオペレーションのvdev作成 */
#define HVR_PKT_STYPE_DISABLE		0x2	/* disableオペレーション */
#define HVR_PKT_STYPE_CONFIG		0x3	/* configオペレーションの擬似デバイス構成要求 */
#define HVR_PKT_STYPE_CONFIG_UPDATE_RPLMNG_CACHE	0xe	    /*P1010569*/
						/* configオペレーションのhvdev */
#define HVR_PKT_STYPE_CONFIG_VDEV_CREATE	0xf		    /*P1010438*/
						/* configオペレーションのvdev作成 */
#define HVR_PKT_STYPE_UNCONFIG		0x4	/* unconfigオペレーション */
//#define HVR_PKT_STYPE_BLOCKADE	0x5	/* blockadeオペレーション */
#define HVR_PKT_STYPE_REMOVE		0x6	/* removeオペレーション */
#define HVR_PKT_STYPE_ONLINE		0x7	/* onlineオペレーション */
#define HVR_PKT_STYPE_OFFLINE		0x8	/* offlineオペレーション */
#define HVR_PKT_STYPE_SYNC		0x9	/* syncオペレーション */
#define HVR_PKT_STYPE_SETPARAM		0xa	/* setparamコマンド   */
#define HVR_PKT_STYPE_ADD		0xb	/* addオペレーション   */
#define HVR_PKT_STYPE_CREATE		0xc	/* createオペレーション   */
#define HVR_PKT_STYPE_GET_VDEV_INFO	0xd	/* vdevの情報取得 */	/*P1010560*/
#define HVR_PKT_STYPE_END		0xf	/* HVR_PKT_STYPEの最終値(HVR_PKT_STYPE_CONFIG_UPDATE_RPLMNG_CACHEで使用) *//*P1010569*//*P1010438*/
/*   HVR_PKT_TYP_DSMの中分類 */
#define HVR_PKT_STYPE_W_LOCK			0x1	/* 1a,1d:DSMのWriteロック(要求元-ロック制御ホスト) */
#define HVR_PKT_STYPE_W_LOCK_REQ_OTHER_HOST	0x2	/* 1b,1c:DSMのWriteロック要求(ロック制御ホスト-全体) */
#define HVR_PKT_STYPE_UPDATE			0x3	/* 2a,3c:DSMの更新(要求元-ロック制御ホスト) */
#define HVR_PKT_STYPE_UPDATE_LOCAL_OTHER_HOST	0x4	/* 2b,2c:DSMのローカル面更新(ロック制御ホスト-全体) */
#define HVR_PKT_STYPE_UPDATE_STOP_OTHER_HOST	0x5	/* DSMの更新中止を他ホストへ要求(ロック制御ホスト-全体) */
#define HVR_PKT_STYPE_UPDATE_GLOBAL_OTHER_HOST	0x6	/* 3a,3b:DSMのグローバル面更新(ロック制御ホスト-全体) */
#define HVR_PKT_STYPE_W_UNLOCK			0x7	/* 4a,4d:DSMのWriteロックの解除(要求元-ロック制御ホスト) */
#define HVR_PKT_STYPE_W_UNLOCK_REQ_OTHER_HOST	0x8	/* 4b,4c:DSMのWriteロックの解除(ロック制御ホスト-全体)*/
/*   HVR_PKT_TYP_RPLMNG_IOの中分類 */
#define HVR_PKT_STYPE_READ		0x1	/* 管理領域Read要求 */
#define HVR_PKT_STYPE_WRITE		0x2	/* 管理領域Write要求 */
#define HVR_PKT_STYPE_CLEAR		0x3	/* 管理領域クリア要求 */
/*   HVR_PKT_TYP_CMD_DEVCTLの中分類 */
#define HVR_PKT_STYPE_BLOCKADE		0x1	/* blockadeオペレーション */
#define HVR_PKT_STYPE_UNBLOCKADE	0x2	/* unblockadeオペレーション */	/*P1021193*/
/*   HVR_PKT_TYP_CMD_COMMONの中分類 */						/*P1021566*/
#define HVR_PKT_STYPE_GET_CGPID_INFO	0x1	/* 制御グループ情報取得 */	/*P1021566*/

/* 種別小分類(7-4bit) */
/*   HVR_PKT_TYP_LEADER_SELECTの小分類 */
#define HVR_PKT_SSTYPE_NONE		0x0	/* データ交換 */
#define HVR_PKT_SSTYPE_CNT_DATA_EXCHG	0x1	/* データ交換 */
#define HVR_PKT_SSTYPE_NOTIFY_LEADER	0x2	/* リーダー通知 */

/* 要求か応答かを示すビット(0bit) */
#define HVR_PKT_TYPE_REQ		0x0	/* 要求 */
#define HVR_PKT_TYPE_RES		0x1	/* 応答 */


/* パケットの共通ヘッダのサイズ(バイト) */
#define HVR_TCP_HEADER_CMN_SZ	32
/* パケットの個別ヘッダのサイズ(バイト) */
#define HVR_TCP_HEADER_SPC_SZ	32
/* TCP(オペレーション)の共通+個別ヘッダサイズ */
#define HVR_TCP_PKT_HDR_SZ	(HVR_TCP_HEADER_CMN_SZ + HVR_TCP_HEADER_SPC_SZ)

/* HVRD TCPパケット共通ヘッダ */
struct hvr_tcp_pkt_cmn_hdr {
	u32 hvr_magic;		/* マジックナンバ */
	u32 cluster_id;		/* クラスタID */
	u16 ver;		/* パケットのバージョン */
	u16 pkt_type;		/* パケットの種類 */
	u32 pkt_seqno;		/* パケットのseqno */
	u8  reserved[16];	/* 予備領域(16バイト) */
};

/* HVRD TCPパケット_個別ヘッダ */
struct hvr_tcp_pkt_spc_hdr {
	struct hvr_tcp_pkt_cmn_hdr cmn;
	u32	payload_size;	/* ペイロードサイズ */
	s32	ope_result;	/* オペレーションの応答値 */
	u8	reserved[24];
};

/*P0000052,P0000096 delete */

#endif /* __HVR_PROTOCOL_H */
