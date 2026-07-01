/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1010133 add file */

#ifndef _HVR_HVRLRASLOG_H
#define _HVR_HVRLRASLOG_H

/* RASLOG 内部メッセージID */
/*! RASLOG内部メッセージのIDをHSDRVL_R_XXXXという名前で記述する
 *  (XXXXは任意の英数字)。
 */
#define HVR_R_FAILED_MODULE_INIT	2
						/* KALV0002-E */
#define HVR_R_FAILED_MODULE_EXIT	4
						/* KALV0004-E */
//#if (HSDRVL_FC_HBA_SUPPORT_LEVEL >= HSDRVL_FIVE_RX_SUPPORT)
//#define HSDRVL_R_PANIC_DEV_CFG_TIMEOUT	6
//#endif
//						/* KALD0006-E */
//#define HSDRVL_R_PANIC_HDEV_LOCK_ERROR	100
//						/* KALD0101-E */
//#define HSDRVL_R_DEVICE_BUSY_ON_REMOVE	102
//						/* KALD0102-W */
//#define HSDRVL_R_INSERT_LU_ERROR	104			
//						/* KALD0104-E */
//#define HSDRVL_R_SCSI_ST_T		201
//						/* KALD0201-E */
//#define HSDRVL_R_SCSI_ST_P		203
//						/* KALD0203-E */
//#define HSDRVL_R_QFULL_P		204			
//						/* KALD0204-E */
//#define HSDRVL_R_RSV_CONFLICT_P	206
//						/* KALD0206-E */
//#define HSDRVL_R_UNK_SCSI_ST_T	209
//						/* KALD0209-E */
//#define HSDRVL_R_UNK_SCSI_ST_P	211
//						/* KALD0211-E */
//#define HSDRVL_R_CHK_COND_T		213
//						/* KALD0213-E */
//#define HSDRVL_R_CHK_COND_P		215
//						/* KALD0215-E */
//#define HSDRVL_R_RECOVERED		216
//						/* KALD0216-W */
//#define HSDRVL_R_DP_POOL_FULL		218
//						/* KALD0218-E */
//#define HSDRVL_R_DATA_PROTECT_P	220
//						/* KALD0220-E */
//#define HSDRVL_R_NOT_READY_P		222
//						/* KALD0222-E */
//#define HSDRVL_R_DEGENERATED_T	225
//						/* KALD0225-E */
//#define HSDRVL_R_DEGENERATED_P	227
//						/* KALD0227-E */
//#define HSDRVL_R_ILLEGAL_REQ_P	230
//						/* KALD0230-E */
//#define HSDRVL_R_TIMEOUT_P		235
//						/* KALD0235-E */
//#define HSDRVL_R_IO_TERM_T		236
//						/* KALD0236-E */
//#define HSDRVL_R_IO_TERM_P		239
//						/* KALD0239-E */
//#define HSDRVL_R_DISK_CACHE_P		241
//						/* KALD0241-E */
//#define HSDRVL_R_DISK_BUSY		242
//						/* KALD0242-E */
//#define HSDRVL_R_PRSV_CONFLICT	244
//						/* KALD0244-E */
//#define HSDRVL_R_BLOCKADE_RESERVE	246
//						/* KALD0246-E */
//#define HSDRVL_R_BLOCKADE_RELEASE	248
//						/* KALD0248-E */
//#define HSDRVL_R_FAILED_RELEASE	250
//						/* KALD0250-E */
//#define HSDRVL_R_RESERVE_NOT_SUPPORT	252
//						/* KALD0252-E */
//#define HSDRVL_R_ILLEGAL_REQ_W	254
//						/* KALD0254-W */
//#define HSDRVL_R_BLK_LUPATH_OVER_RESPONSE 256
//						/* KALD0256-W */
//#define HSDRVL_R_BLK_LUPATH_OVER_COUNT	258
//						/* KALD0258-E */
//#if HSDRVL_FC_HBA_SUPPORT_LEVEL >= HSDRVL_FIVE_RX_SUPPORT
//#define HSDRVL_R_RESERVE_NOT_SUPPORT_FIVE_RX 260
//						/* KALD0260-E */
//#endif
//#define HSDRVL_R_BLOCKADE_P		291
//						/* KALD0291-E */
//#define HSDRVL_R_MIRROR_INTERLOCKING_ERRORS	301
//						/* KALD0301-E */
//#define HSDRVL_R_IOCTL_REQ_WR_CMD	302
//						/* KALD0302-E */
//#define HSDRVL_R_MIRROR_BLOCKADE_P	304
//						/* KALD0304-E */
//#define HSDRVL_R_MIRROR_STALE_P	306
//						/* KALD0306-E */
//#define HSDRVL_R_MIRROR_MNGIO_ERRORS_P	308
//						/* KALD0308-E */
//#define HSDRVL_R_MIRROR_AUTOONLINE_P	310
//						/* KALD0310-E */
//#define HSDRVL_R_MIRROR_INCONSISTENT_P	312
//						/* KALD0312-E */
//#define HSDRVL_R_ROOTFS_MIRROR_LU_NOT_CONFIG	314
//						/* KALD0314-W */
//#define HSDRVL_R_MIRROR_HDP_NOT_SUPPORT	316
//						/* KALD0316-W */
//#define HSDRVL_R_MIRROR_OFFLINE_IO_ERROR 318
//						/* KALD0318-E */
//#define HSDRVL_R_RESP_TIME_OVER_LIMIT	320
//						/* KALD0320-W */
//#define HSDRVL_R_ROOTFS_MIRROR_STALE	322
//						/* KALD0322-W */
//#define HSDRVL_R_DKMAP_NODEF		400
//						/* KALD0400-W */
//#define HSDRVL_R_DKMAP_NOTCONFIG	402
//						/* KALD0402-W */
//#define HSDRVL_R_CONFIG_CONFLICT	404
//						/* KALD0404-W */
//#define HSDRVL_R_DKMAP_NOTMATCH	406
//						/* KALD0406-W */
//#define HSDRVL_R_REPLICA_CONFLICT	408
//						/* KALD0408-W */
//
#define HVR_R_ACCCTL_SET		9000 /*P1020726*/
//						/* KALD9000-I */
#define HVR_R_ACCCTL_RW_TIMEOUT	9002 /*P1020726*/
//						/* KALD9002-E */
#define HVR_R_ACCCTL_DI_TIMEOUT	9004 /*P1020726*/
//						/* KALD9004-E */
//#define HVR_R_ACCCTL_IO_ERROR	9006
//						/* KALD9006-E */
//#define HSDRVL_R_MIRROR_ONLINE_FAILD	9008
//						/* KALD9008-E */
//
//
/* hvr_raslog()に渡す情報を格納する構造体の定義 */
/* 詳細データSTATUS CODEを格納する構造体。
 * モジュールの初期化やクリーンアップ時に出力するRASLOGメッセージで使用する。
 */
struct hvr_r_modinit {
	int	label;
	int	rc;
};

/* LUまたはミラーリング用疑似デバイスを特定するデバイスタイプや
 * hsdrvl_lu_cfg構造体またはhsdrvl_mirror_cfg構造体のポインタを
 * 格納する構造体。
 * デバイス構成チェック処理時に出力するRASLOGメッセージで使用する。
 */
//struct hsdrvl_r_cfgcheck {
//	int	dev_type;
//	union {
//		struct 	hsdrvl_lu_cfg *lu_p;
//		struct 	hsdrvl_mirror_cfg *mirror_p;
//	} cfgdb;
//};

/* hvr_R_ACCCTL_SET用パラメタ */
struct hvr_r_accctl_set {
	int control_group_id;
	int befor_status;
	int after_status;
	int device_no;
};

/* hdev_lock張り替え失敗時のraslog情報 */
//struct hsdrvl_r_panic_hdev_lock_error {
//	int	label;
//	int	error;
//};

/* 詳細データSTATUS CODEを格納する構造体。
 * CFGDBアクセス時に出力するRASLOGメッセージで使用する。
 */
//struct hsdrvl_r_cfgdb {
//	int	label;
//	int	rc;
//};

//#if (HSDRVL_FC_HBA_SUPPORT_LEVEL >= HSDRVL_FIVE_RX_SUPPORT)
/* LU検出後構成処理の完了待ち時にタイムアウトが発生したためpanicさせる場合に
 * 出力するraslogの情報
 */
//struct hsdrvl_r_panic_dev_cfg_timeout {
//	int	boot_code;
//	int	detect_lu_count;
//	int	detect_mirror_count;
//	int	scan_start_targets;
//	int	scan_end_targets;
//};
//#endif

/* LUのデバイスを削除しようとして削除できない状態の時、ウェイトする前に
 * 出力するraslogの情報
 */
//struct hsdrvl_r_device_busy_on_remove {
//	int	syncio_used_count;
//	int	mrmngio_pending_count;
//	int	retry_pending_count;
//	int	reset_pending_count;
//	int	syncio_pending_count;
//	int	in_iodone;
//	int	inprogress_io;
//	int	perf_device;
//	int	cgpid;
//	int	mirror_device;
//	int	opened;
//	int	open_count;
//	int	host_no;
//};

/* autoonline失敗時のraslog情報 */
//struct hsdrvl_r_autoonline_error {
//	int	label;
//	int	rc;
//};

/* ペア重複時のraslog情報 */
//struct hsdrvl_r_replica_conflict {
//	char	mirror_name[HSDRVL_MAX_DEVNAME];
//};

/* LU組み入れ失敗時のraslog情報 */
//struct hsdrvl_r_insert_lu_error{
//	int	rc;
//	int	label;
//	struct	hsdrvl_device *hdev_r;
//	struct	hsdrvl_device *hdev_m;
//};

/* hvr_raslog()で使用するマクロ定義 */
#define HVR_RESOURCE_NAME		"hvrdl"
	/* モジュールの初期化やクリーンアップ時にRASLOGのリソース名称として
	 * 格納する文字列
	 */
//#if HSDRVL_FC_HBA_SUPPORT_LEVEL >= HSDRVL_FIVE_RX_SUPPORT
	/* LU検出後構成処理の完了待ち時にタイムアウトした場合に
	 * RASLOGのリソース名称として格納する文字列
	 */
//#define HSDRVL_RESOURCE_NAME_CFGCMPL	"hsdlcfgcmpl"
//#endif
//#define HSDRVL_SENSE_LEN		6
//	/* SENSEをk/ccqqで表した時の文字列長 */
//#define HSDRVL_SENTDATA_LEN		8
//	/* SENTDATAの出力長 */
//#define HSDRVL_DEVTYPE_LU		0
//	/* 出力対象デバイスがLU */
//#define HSDRVL_DEVTYPE_MIRROR		1
//	/* 出力対象デバイスがMIRROR */
//#define HSDRVL_RASLOG_INTERVAL_DISK_BUSY	(60 * HZ)
//	/* DISK_BUSYのraslogを出力する間隔 */
//#define HSDRVL_RESERVATION_KEY_LEN	18
//	/* RESERVATION KEYの文字列長 */
//#define HSDRVL_LUPATHID_LEN		2
//	/* PATH IDの文字列長 */

/* _hraslog()の返り値 */
#define HVR_RASLOG_SUCCESS		0
	/* RASLOG出力処理が成功 */
#define HVR_RASLOG_FAILED		1
	/* RASLOG出力処理が失敗 */
#define HVR_RASLOG_NOT_LOADING		2
	/* RASLOGモジュールがロードされていない */

#define HVR_RASLOG_MAX_RETRY		3
	/* _hraslog()の返り値が失敗であった場合の最大リトライ回数 */

/* hsd_raslog()で使用する構造体の定義 */
/* RASLOGメッセージに出力するデータを格納する構造体は
 * 独自トレース出力でも使用するので、hvr_trace_data.hに定義している。
 */

/* プロトタイプ宣言 */
/* hvr_raslog.c */
extern int hvr_raslog(unsigned int, struct hvr_vol_device *, struct hvr_rpl_device *, void *, void *);
extern void hvr_raslog_common_data(unsigned int, struct hvr_t_raslog_df *, struct hvr_vol_device *, struct hvr_rpl_device *, void *);
extern unsigned int hvr_raslog_detail(unsigned int, struct hvr_t_raslog_df *r, struct hvr_vol_device *, struct hvr_rpl_device *, void *, int *);
extern unsigned int hvr_raslog_module_fail(struct hvr_t_raslog_df *, struct hvr_vol_device *, struct hvr_rpl_device *, struct hvr_r_modinit *, unsigned int);
//extern unsigned int hsdrvl_raslog_detail_scsi(struct hsdrvl_t_raslog_df *, struct hsdrvl_device *, struct hsdrvl_cmnd *, unsigned int);
//extern unsigned int hsdrvl_raslog_detail_scsi_from_buf(struct hsdrvl_t_raslog_df *,struct hsdrvl_device *,unsigned char *,unsigned int);
//extern unsigned int hsdrvl_raslog_detail_drv_info(struct hsdrvl_t_raslog_df *, struct hsdrvl_device *, struct hsdrvl_cmnd *, unsigned int);
//extern unsigned int hsdrvl_raslog_detail_sense(struct hsdrvl_t_raslog_df *, struct hsdrvl_device *, struct hsdrvl_cmnd *, unsigned int);
//extern unsigned int hsdrvl_raslog_detail_sense_data(struct hsdrvl_t_raslog_df *, struct hsdrvl_device *, struct hsdrvl_cmnd *, unsigned int);
//extern unsigned int hsdrvl_raslog_detail_sentdata(struct hsdrvl_t_raslog_df *, struct hsdrvl_device *, struct hsdrvl_cmnd *, unsigned int);
//
//extern unsigned int hsdrvl_raslog_detail_hdev_default_devname(struct hsdrvl_t_raslog_df *, struct hsdrvl_device *, struct hsdrvl_r_cfgcheck *, unsigned int);
//extern unsigned int hsdrvl_raslog_detail_cfgdb_default_devname(struct hsdrvl_t_raslog_df *, struct hsdrvl_device *, struct hsdrvl_r_cfgcheck *, unsigned int);
//extern unsigned int hsdrvl_raslog_detail_accctl_set(struct hsdrvl_t_raslog_df *,struct hsdrvl_device *, struct hsdrvl_r_accctl_set *, unsigned int);
//extern unsigned int hsdrvl_raslog_detail_accctl_io_error(struct hsdrvl_t_raslog_df *raslog_buf, struct hsdrvl_device *hdev, int *acc_status_p, unsigned int offset);	/*P1JSLW76*/
//extern unsigned int hsdrvl_raslog_detail_mirror_stale(struct hsdrvl_t_raslog_df *, struct hsdrvl_device *, unsigned int);
//extern unsigned int hsdrvl_raslog_panic_hdev_lock_error(struct hsdrvl_t_raslog_df *, struct hsdrvl_device *, struct hsdrvl_r_panic_hdev_lock_error *, unsigned int);	/*P11SLI95*/
//extern unsigned int hsdrvl_raslog_autoonline_error(struct hsdrvl_t_raslog_df *, struct hsdrvl_device *, struct hsdrvl_r_autoonline_error *, unsigned int);	/*P16SLO27*/
//extern unsigned int hsdrvl_raslog_insert_lu_error(struct hsdrvl_t_raslog_df *, struct hsdrvl_device *, struct hsdrvl_r_insert_lu_error *, unsigned int); /*P1DSLV34*/
//extern unsigned int hsdrvl_raslog_detail_reservation_key(struct hsdrvl_t_raslog_df *, struct hsdrvl_device *, unsigned long long *, unsigned int); /*P1ESLV63*/
//extern unsigned int hsdrvl_raslog_detail_lupathid(struct hsdrvl_t_raslog_df *, struct hsdrvl_device *, int *, unsigned int);	/*P1LSLX24*/
//extern unsigned int hsdrvl_raslog_detail_resp_devname(struct hsdrvl_t_raslog_df *, struct hsdrvl_device *, int, unsigned int);	/*P1NSLX47*/ /*P1NSLX81*/
#endif
