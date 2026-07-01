/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

#ifndef _HVR_MACROS_H
#define _HVR_MACROS_H

/* 定数定義 */
#define	HVR_MOD_LICENSE		"Proprietary"
#define HVR_MOD_VERSION		"1.1.150.0"
#define	HVR_MOD_AUTHOR		"Hitachi, Ltd."
#define	HVR_MOD_DESCRIPTION	"Hitachi Volume Replication Driver for Linux"
#define HVR_NAME		"hvrdl"
#define HVR_VERSION		"01-01-150"

/*P1010123 begin */
#define HVR_BLKSIZE				512
	/* block層が扱うブロックサイズ（バイト数）。 */

#define HVR_REPLI_CMD_SYNC_SIZE			32 * 1024 * 1024
	/* レプリコマンド内SYNC I/O処理用 */

#define HVR_OPEN_CHECK_RETRY_MAX_COUNT		8
	/* オープンチェックの最大リトライ回数 */

#define HVR_OPEN_CHECK_RETRY_SHORT_WAIT_COUNT	4
	/* オープンチェックの短いウェイト時間のリトライ回数 */

#define HVR_OPEN_CHECK_RETRY_LONG_WAIT		100
	/* オープンチェックリトライの長いウェイト時間(msec) */

#define HVR_OPEN_CHECK_RETRY_SHORT_WAIT		30
	/* オープンチェックリトライの短いウェイト時間(msec) */
/*P1010123 end */

#define HVR_MAX_VOLUME_DEVICENAME	32	/* 「/dev/」が付かないボリュームのデバイス名称の最大長 */
#define HVR_MIN_REPLI_DEVICENAME	4	/* レプリケーション用擬似デバイス名称の最小長 *//*P1010116*/
#define HVR_MAX_REPLI_DEVICENAME	15	/* レプリケーション用擬似デバイス名称の最大長 */
#define HVR_MAX_REPLI_DEVICENAME_MNG	32	/* レプリケーション用擬似デバイス名称の最大長
						 * 管理領域の擬似デバイス名の領域サイズは
						 * 将来の予備を含めて32バイト確保している。
						 */
#define HVR_MAX_HOSTNAME		24	/* ホスト名の最大長 */
#define HVR_MAX_HOSTNAME_MNG		32	/* ホスト名の最大長
						 * 管理領域の擬似デバイス名の領域サイズは
						 * 将来の予備を含めて32バイト確保している。
						 */
#define HVR_MAX_ALIASNAME		16	/* エイリアス名の最大長 */
/*P1010118 begin */
#define HVR_MAX_DEVNAME			32	/* デバイスの最大長 */
#define HVR_RPL_MAX_DEV			2	/* レプリケーション用擬似デバイスを構成するデバイス数 */
#define HVR_MAX_RPL_DEV			512	/* HVRDが管理できる擬似デバイスの最大数 *//*P1010542*/
#define HVR_HOST_PER_VOL		2	/* VOLを共有する最大ホスト数 */
#define HVR_MAX_CONNECTION		4	/* HVRクラスタの最大接続ホスト数 */
#define HVR_MAX_HA_MON_NAME		32	/* ha_mon_nameの最大長 */
/*P1010118 end */
/* ホスト名:エイリアス名(host:volX)の最大長(+1はコロン(:)分) P1020852*/
#define HVR_MAX_HOST_ALIASNAME		(HVR_MAX_HOSTNAME + 1 + HVR_MAX_ALIASNAME)	/*P1020852*/

/*P0000095 delete */
#define HVR_PARAM_MAX_NAME		32	/* パラメータ名の最大長 *//*P1010125*/
#define HVR_MAX_IPADDR			15	/* IPアドレスの最大長 */
#define HVR_MAX_MODELNANE		40	/* モデル文字列長 */
#define HVR_MAX_VOLUME_ID		20	/* ボリュームID長 */
#define HVR_MAX_VOLUME_ID_MNG		64	/* ボリュームID長
						 * 管理領域のボリュームIDの領域サイズは
						 * 将来の予備を含めて64バイト確保している。
						 */
#define HVR_MAX_PARTITION_LEN		3	/* パーティション番号(10進数表記文字列)最大長 *//*P1010119*/
#define HVR_MAX_PARTITION		128	/* 指定可能なパーティション番号の最大値 *//*P1010119*/
#define HVR_MIN_PARTITION		1	/* 指定可能なパーティション番号の最大値 *//*P1010119*/
#define HVR_MAX_PART_PER_DEV		8	/* 1デバイスに作成可能な擬似デバイス用パーティション数 *//*P1010126*/

/*P1010543 begin*/
#define HVR_MAX_DEVICE_PER_HOST		64	/* 1ホストに接続可能なデバイス(EBS)総数 */	/*P1021345*/
#define HVR_MAX_DEVICE			(HVR_MAX_DEVICE_PER_HOST * 2)				/*P1021345*/
						/* クラスタ内に接続可能なデバイス(EBS)総数 */	/*P1021345*/
						/* 1ホストあたり接続可能なデバイス(EBS)64 × 2ホスト *//*P1021345*/
#define HVR_MAX_VOL_DEV			(HVR_MAX_DEVICE * HVR_MAX_PART_PER_DEV)
						/* HVRDが管理できる(デバイスやパーティションを含めた)
						 * VOLの最大数
						 */
/*P1010543 end*/
/*P1021345 begin*/
#define HVR_MAX_VOL_DEV_PER_HOST	(HVR_MAX_DEVICE_PER_HOST * HVR_MAX_PART_PER_DEV)
						/* 1ホストで管理できる(デバイスやパーティションを含めた)
						 * VOLの最大数(64×8)
						 */
/*P1021345 end*/

#define HVR_MAX_FUNCNAME		64	/* 独自トレースに出力する関数名の最大長*/
#define HVR_MAX_SHORT_MSG		64	/* 独自トレースに出力する詳細情報の最大長*/

/* レプリケーション用擬似デバイスを構成するボリュームの最大数 */
#define HVR_MAXREPLI        2

#define HVR_MAX_HOSTS			4	/* クラスター内の最大ホスト数
						 * fixme:HVR_MAX_CONNECTIONと意味が被ってないか確認する
						 */
/*P1020726 begin*/
/* I/O遮断処理の起動中/完了を示す定数 */
#define HVR_IO_FENCING_COMPLETED	0
#define HVR_IO_FENCING_INPROGRESS	1

/* I/O遮断処理でI/O強制終了処理を実行するか否かを示す定数 */
#define HVR_IO_FENCING_IOCANCEL_USED		0
#define HVR_IO_FENCING_IOCANCEL_NOT_USED	1
/*P1020726 end*/

#define HVR_NSEC_TO_USEC(x)		((x) / NSEC_PER_USEC)		/*P1010118*/

#define HVR_MSEC_TO_HZ(msec)		((msec) * HZ / 1000)
#define HVR_SEC_TO_HZ(sec)		((sec) * HZ)

/* 値をラウンドアップするマクロ */
#define HVR_ROUND_UP(a,b)	(((a) + (b) - 1) & ~((b)-1))
/* 値をラウンドダウンするマクロ */
#define HVR_ROUND_DOWN(a,b)	((a) & ~((b)-1))

/* シーケンス番号の比較で、値がラップアラウンドされていると判定する
 * 差の絶対値
 */
#define HVR_SEQ_CMP_WRAP_UINT_TH	(UINT_MAX / 2)

/* P1010118 begin */
/* timespec64構造体とtimespec構造体の置換マクロ */
#ifdef __KERNEL__
#define HVR_TIMESPEC_T			struct timespec64
#else
#define HVR_TIMESPEC_T			struct timespec
#endif

/* 複製先レプリケーション構成機能が有効のレプリケーションで、
 * 片VOLが未構成の時のVOLデバイス名
 */
#define HVR_RPL_VOLNAME1	"vol1"
#define HVR_RPL_VOLNAME2	"vol2"
#define	HVR_RPL_UNKNOWN		"(unknown)"
#define	HVR_RPL_VOLNAME_LEN	sizeof(HVR_RPL_VOLNAME1)

/* レプリケーションの動作制御オプションの有効・無効の値 */
#define	HVR_REPLI_CONTROL_OPT_OFF	0	/* 無効 */
#define	HVR_REPLI_CONTROL_OPT_ON	1	/* 有効 */

/* P1010122 begin */
/* hrdev->hab_online_pendingの値 */
#define HVR_ONLINE_PENDING_OFF	0	/* HA Boosterがオンライン完了を待っていない */
#define HVR_ONLINE_PENDING_ON	1	/* HA Boosterがオンライン完了を待っている */

/* アクセス制御状態を示すビット値 */
#define HVR_ACC_STATUS_RW		0x00000000	/* r/w許可 */
#define HVR_ACC_STATUS_RO		0x00000001	/* write禁止 */
#define HVR_ACC_STATUS_WO		0x00000002	/* read禁止 */
#define HVR_ACC_STATUS_DISABLE	(HVR_ACC_STATUS_RO | HVR_ACC_STATUS_WO)	/* r/w禁止 */
/* P1010122 end */

/*P1010123 begin */
/*P1021111 delete*/
#define HVR_RINFO_SYNC_IO_SIZE	(256 * 1024)	/* SYNC処理時のI/Oサイズ *//*P1010620*/

#define HVR_RINFO_BITMAP_IO_SIZE	(256 * 1024)	/* 差分ビットマップ一括書き込み時のI/Oサイズ *//*P1010620*//*P1021169*/

#define HVR_RINFO_SYNC_BITMAP_UPDATE_SIZE	512	/* SYNC処理時の差分bitmapの更新サイズ *//*P1021040*/

/* hvr_issue_syncio()などの引数に指定するマクロ定数 */
#define HVR_OPT_WAIT			0
	/* block層からのIOと排他のhsdldd内で待つIOの発行を指定する。 */
#define HVR_OPT_ASYNC		1
	/* 非同期IOの発行を指定する。 */
#define HVR_OPT_REPLI_COMPARE	2
	/* compareオペレーションによる内容比較用のIOの発行を指定する。 */
#define HVR_OPT_REPLI_SYNC		3
	/* syncオペレーションによる同期コピー用のIOの発行を指定する。 */
#define HVR_OPT_REPLI_ONLINE_SYNC	4
	/* online処理中の同期コピー用のIOの発行を指定する。 P1021249*/
#define HVR_IOCTL_ELAPSED_LIMIT	1
	/* ioctl()の中で処理を行う時間の上限(sec) */
/*P1010123 end */

/* クタスタの接続状態 */
enum hvr_cluster_stat {
	HVR_CLST_STAT_NONE = 0,
	HVR_CLST_STAT_STOP,
	HVR_CLST_STAT_CONNECTING,
	HVR_CLST_STAT_READY,
	HVR_CLST_STAT_READY_E,
	HVR_CLST_STAT_READY_S,		/*P1021411*/
	HVR_CLST_STAT_ERROR
};

/* ホスト間の接続状態 */
enum hvr_conn_stat {
	HVR_CON_STAT_NONE = 0,
	HVR_CON_STAT_DISCONNECTED,
	HVR_CON_STAT_CONNECTING,
	HVR_CON_STAT_READY,
	HVR_CON_STAT_ERROR,
	HVR_CON_STAT_UNKNOWN
};
/* P1010118 end */
/* P1010133 begin */
/* RASLOG出力用 */
#define HVR_RASLOG_ID_LEN		9 
	/* RASLOGのメッセージIDの長さ+1 */
#define HVR_RESOURCE_NAME_LEN		64
	/* RASLOGのリソース名称の長さ */
#define HVR_DETAIL_AREA_SIZE		512
	/* 詳細データ領域サイズ */
/* P1010133 end */

/*P1010580 begin */
/* ヘッダの定義類(後で移動する) */
/* HVRDで設定できるポート番号(最小) */
#define HVR_NETWORK_VALID_PORT_MIN	1			/*P0000026*//*P1010499*/
/* HVRDで設定できるポート番号(最大) */				/*P0000026*/
#define HVR_NETWORK_VALID_PORT_MAX	65535			/*P0000026*/
/*P1010580 end */

#endif /* _HVR_MACROS_H */
