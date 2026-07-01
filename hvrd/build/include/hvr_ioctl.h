/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#ifndef _HVR_IOCTL_H
#define _HVR_IOCTL_H

#include "hvr_macros.h"

/* カーネル<->コマンド(ユーザ空間)間のインタフェース
 * 本ファイルはユーザ空間とカーネル空間の両方からinclude可能
 */

/*# ****************************************************************************
	定数定義
*******************************************************************************/
/* HVRDのコマンドとカーネル部のインタフェースとなる
 * /dev/キャラクタデバイス
 */
/* キャラクタデバイスへのフルパス */
#define HVR_DRVCTL_IFDEV_PATH			"/dev/hvrctl"
/* キャラクタデバイスの親ディレクトリ */
#define HVR_DRVCTL_IFDEVNAME_FOR_LOOKUP		"/dev"
/* キャラクタデバイスのファイル名 */
#define HVR_DRVCTL_DEVICENAME			"hvrctl"

/* NVMeボリュームの親ディレクトリ */
#define HVR_VOLUME_PARENT_DIR			"/dev/"

/* ドライバ操作用デバイスファイルへの
 * ioctl()のcmd引数のマジックナンバー
 */
#define HVR_CTL_IOCTL_CMD_REPLI_ENABLE		0x01
#define HVR_CTL_IOCTL_CMD_REPLI_DISABLE		0x02
#define HVR_CTL_IOCTL_CMD_REPLI_CREATE		0x03
#define HVR_CTL_IOCTL_CMD_REPLI_DELETE		0x04
#define HVR_CTL_IOCTL_CMD_REPLI_ADD		0x05
#define HVR_CTL_IOCTL_CMD_REPLI_REMOVE		0x06
#define HVR_CTL_IOCTL_CMD_REPLI_ONLINE		0x07
#define HVR_CTL_IOCTL_CMD_REPLI_OFFLINE		0x08
#define HVR_CTL_IOCTL_CMD_REPLI_SYNC		0x09
#define HVR_CTL_IOCTL_CMD_REPLI_LIST		0x0a
#define HVR_CTL_IOCTL_CMD_REPLI_COMPARE		0x0b
#define HVR_CTL_IOCTL_CMD_REPLI_CONFIG		0x0c
#define HVR_CTL_IOCTL_CMD_REPLI_UNCONFIG	0x0d
#define HVR_CTL_IOCTL_CMD_REPLI_STATUS		0x0e	/*P1010118*/
#define HVR_CTL_IOCTL_CMD_REPLI_STALE		0x0f	/*P1020690*/
#define HVR_CTL_IOCTL_CMD_REPLI_RECONNECT_CONFIG	0x10	/*P1021203*/

#define HVR_CTL_IOCTL_CMD_CLUSTER_ACTIVATE	0x21
#define HVR_CTL_IOCTL_CMD_CLUSTER_STATUS	0x22
#define HVR_CTL_IOCTL_CMD_CLUSTER_DEACTIVATE	0x23	/*P1010118*/
#define HVR_CTL_IOCTL_CMD_CLUSTER_LIST		0x24	/*P1010118*/
#define HVR_CTL_IOCTL_CMD_CLUSTER_RECONNECT	0x25	/*P1021203*/

#define HVR_CTL_IOCTL_CMD_SETALIAS		0x31
#define HVR_CTL_IOCTL_CMD_LSALIAS		0x32	/*P1010119*/

/*P1010118 begin */
#define HVR_CTL_IOCTL_CMD_DEVCTL_BLOCKADE	0x41

#define HVR_CTL_IOCTL_CMD_PERF_START		0x51
#define HVR_CTL_IOCTL_CMD_PERF_GET		0x52
/*P1010118 end */

#define HVR_CTL_IOCTL_CMD_SETPARAM		0x61	/*P1010125*/
#define HVR_CTL_IOCTL_CMD_LSPARAM		0x62	/*P1010131*/

#define HVR_CTL_IOCTL_SINGLE_OPEN		0xff	/*P1010123*/

/* ミラー用ioctlコマンド 詳細エラー情報の最大長 */
#define HVR_MAX_DETAIL_ERRINFO		64


/* hvrrepliコマンド排他用のファイル定義 */
#define HVR_REPLIFILE \
	"/opt/hitachi/drivers/hvrd/sbin/hvrrepli"

/* hvrclusterコマンド排他用のファイル定義 */
#define HVR_CLUFILE \
	"/opt/hitachi/drivers/hvrd/sbin/hvrcluster"

/* ioctlで要求するhvrclusterコマンドのオペレーション種別 */	/*P1020719*/
/*HVR_CLU_ACTIVATEコマンドのタイプ */
#define TYPE_ACTIVATE		0x1	/* クラスタの活性化 */
#define TYPE_DEACTIVATE		0x2	/* クラスタの非活性化 */

/*P1010118 begin */
/* HVR_CLU_LISTコマンドのタイプ */
#define TYPE_CLU_LIST		0x1	/* クラスタを構成するホストの定義情報表示 */

/* HVR_CLU_STATUSコマンドのタイプ */
#define TYPE_CLU_STATUS		0x1	/* クラスタの状態表示 */
/*P1010118 end */

/* ioctlで要求するhvrvolコマンドのオペレーション種別 */	/*P1020719*/
/* HVR_VOLUME_SETALIASコマンドのタイプ */
#define TYPE_SET		0x1	/* エイリアスの設定 */
#define TYPE_SET_END		0x2	/* 全指定の通知完了 *//*P1020848*/
#define TYPE_SET_ERR		0x3	/* 通知済みの設定破棄 *//*P1020848*/
/*P1021323 delete */

/* HVR_VOLUME_LSALIASコマンドのタイプ */		/*P1010119*/
#define TYPE_VOL_INFO		0x1			/*P1010119*/
	/* ボリューム情報(model、serial番号)の取得 */	/*P1010119*/

/* ioctlで要求するhvrrepliコマンドのオペレーション種別 */	/*P1020719*/
/* HVR_REPLI_ENABLEコマンドのタイプ */
#define TYPE_ENABLE		0x1	/* 有効化 */
#define TYPE_DISABLE		0x2	/* 無効化 *//*P1010118*/
#define TYPE_ENABLE_FORCE	0x3	/* 強制有効化 */
//#define TYPE_FREE_BLK		0x4	/* 指定ブロックを解放 */
#define TYPE_RPLMNG_ALLOC	0x4	/* hvdevの管理領域用構造体確保 */

/* HVR_REPLI_SYNCコマンドのタイプ */
#define TYPE_SYNC_START		0x1	/* 同期コピー開始 */	 /*P1010123*/
#define TYPE_SYNC_CONT		0x2	/* 同期コピー継続開始 */ /*P1010123*/

/* HVR_REPLI_ADDコマンドのタイプ */				/*P1010118*/
#define TYPE_VOL_ADD		0x1	/* ボリューム追加 */
#define TYPE_VOL_REMOVE		0x2	/* ボリューム削除 */	/*P1010118*/
#define TYPE_VOL_REMOVE_DATA	0x3	/* vdev上の情報の削除 */
#define TYPE_VOL_ADD_DATA	0x4	/* vdev上の情報の追加 */

/* HVR_REPLI_ONLINEコマンドのタイプ */
#define TYPE_ONLINE		0x1	/* オンライン */
#define TYPE_ONLINE_FORCE	0x2	/* 強制オンライン */
#define TYPE_OFFLINE		0x3	/* オフライン */	/*P1010118*/
#define TYPE_ONLINE_LOCK_CHG	0x4	/* オンライン時にrpl_dev_lockのリーダーを変更 */
#define TYPE_OFFLINE_LOCK_CHG	0x5	/* オフライン時にrpl_dev_lockのリーダーを変更 */
#define TYPE_REFRESH_IOSEQ	0x6	/* IOシーケンス番号の同期 */	/*P1020726*/
#define TYPE_ONLINE_HAB		0x7	/* HAB経由オンライン */ /*P1021006*/
#define TYPE_RE_ONLINE		0x8	/* 再オンライン要求  */ /*P1021203*/
#define TYPE_SPLIT_CHK		0x9	/* splitチェック要求  */ /*P1021203*/

/* HVR_REPLI_MNGCHECKコマンドのタイプ */
//#define TYPE_RPLCHK		0x1	/* レプリケーション管理領域存在確認 */
//#define TYPE_RPLCHK_VOLGET	0x2	/* TYPE_RPLCHK+管理領域情報取得 */
//#define TYPE_RPLNOCHK_VOLGET	0x3	/* hvrmrmngコマンド用 */
//#define TYPE_RPLCHK_MATCH_CACHE	0x4	/* ボリューム上のレプリケーション管理領域と
//					 	 * メモリ上のレプリケーション管理領域
//					 	 * の内容が一致しているか確認する。
//					 	 */

/* P1010118 begin */
/* HVR_REPLI_STATUSコマンドのタイプ */
#define TYPE_STAT_RPL		0x1	/* hvrRのレプリケーション情報取得 */
#define TYPE_STAT_VOL		0x2	/* volXのレプリケーション情報取得 */
#define TYPE_STAT_VOL_IO	0x3	/* volXの管理領域からレプリケーション情報取得 */
#define TYPE_STAT_RPL_LIST	0x4	/* hvrRの一覧取得 */
#define TYPE_STAT_VOL_LIST	0x5	/* volXの一覧取得 */
/* P1010118 end */

/* HVR_REPLI_CREATEコマンドのタイプ */
#define TYPE_CREATE		0x1	/* レプリケーション用擬似デバイス作成 */
#define TYPE_DELETE		0x2	/* レプリケーション用擬似デバイス削除 *//*P1010118*/

/* HVR_REPLI_CONFIGコマンドのタイプ */
#define TYPE_CONFIG		0x1	/* レプリケーション用擬似デバイス構成 */
#define TYPE_UNCONFIG		0x2	/* レプリケーション用擬似デバイス構成削除 *//*P1010118*/
#define TYPE_RECONNECT_CONFIG	0x3	/* 再接続レプリケーション用擬似デバイス構成 *//*P1021203*/

/* HVR_REPLI_COMPAREコマンドのタイプ */
#define TYPE_CMP_START		0x1	/* 比較開始 */
#define TYPE_CMP_CONT		0x2	/* 比較継続開始 */

/* HVR_REPLI_DIRTYCLRコマンドのタイプ */
#define TYPE_DIRTY_CLEAR	0x1	/* dirtyレコード領域のクリア */

/* HVR_REPLI_STALEコマンドのタイプ */
#define TYPE_STALE		0x1	/* 同期化の解除 */

/* HVR_REPLI_CHANGEコマンドのタイプ */
#define TYPE_CHANGE		0x1	/* 動作制御オプションの変更 */

/* HVR_REPLI_MNGCHKコマンドのmng_type */
#define MNG_TYPE_MNG_TABLE	0x1	/* ミラーリングテーブルの取得 */
#define MNG_TYPE_DIRTY_RECORD	0x2	/* dirtyレコード領域の取得 */
#define MNG_TYPE_DIFF_BITMAP	0x3	/* 差分ビットマップ領域の取得 */

/*HVR_CLU_RECONNECTコマンドのタイプ */				/*P1021203*/
#define TYPE_RECONNECT_START	0x1	/* 再接続の開始要求 */	/*P1021203*/
#define TYPE_RECONNECT_END	0x2	/* 再接続の終了処理 */	/*P1021203*/

/* P1010118 begin */
/* HVR_REPLI_STATUSコマンドのactivity */
#define ST_OFFLINE		0x1	/* offline */
#define ST_ONLINE_PRIMARY	0x2	/* online-primary */
#define ST_ONLINE_SECONDARY	0x3	/* online-secondary */
#define ST_ONLINE_STANDBY	0x4	/* online-standby */
#define ST_ONLINE_DISABLE	0x5	/* online-disable */

/* HVR_REPLI_STATUSコマンドのreal_dev_status */
#define ST_DISABLE		0x0	/* 無効化 */
#define ST_FREE			0x1	/* 有効化 */
#define ST_SYNC			0x10	/* 同期が取れている */
#define ST_STALE		0x20	/* 同期が取れていない */
#define ST_SYNCING		0x40	/* 同期中である(ただし、使用不可) */

/* HVR_REPLI_STATUSコマンドのrpl_status */
#define ST_RSYNC	ST_SYNC		/* hvrRの同期が取れている */
#define ST_RSTALE	ST_STALE	/* hvrRの同期が取れていない */
#define ST_RSYNCING	ST_SYNCING	/* hvrRは同期中である */

#define ST_NOREPLI		0	/* レプリケーションに属していない */

/* ioctlで要求するhvrdevctlコマンドのオペレーション種別 */	/*P1020719*/
/* HVR_DEVCTL_BLOCKADEコマンドのタイプ */
#define TYPE_BLOCKADE		0x1	/* 擬似デバイスの閉塞要求 */
#define TYPE_UNBLOCKADE		0x2	/* 擬似デバイスの閉塞解除要求 */

/* HVR_DEVCTL_LISTコマンドのstatus */
#define ST_BLOCKADE		0x1
#define ST_UNBLOCKADE		0x2

/* P1010118 end */
/* ioctlで要求するhvrsetparamコマンドの種別 */		/*P1020719*/
#define TYPE_SETPARAM_VOL	0x1			/*P1010125*/
#define TYPE_SETPARAM_RPL	0x2			/*P1010125*/
#define TYPE_SETPARAM_VOL_RESET	0x3			/*P1010125*/
#define TYPE_SETPARAM_RPL_RESET	0x4			/*P1010125*/

/* ioctlで要求するhvrlsparamコマンドの種別 */		/*P1020719*/
#define TYPE_LSPARAM_VOL	0x1			/*P1010131*/
#define TYPE_LSPARAM_RPL	0x2			/*P1010131*/

/* HVR_REPLI_STATUSコマンドのioperm */
//#define ST_PERM			0x1	/* ユーザデータ領域へのI/O可 */
//#define ST_PROTECT		0x2	/* ユーザデータ領域へのI/O不可 */

//#define ST_NOREPLI		0	/* レプリケーションに属していない */

/* HVR_REPLI_COMPAREコマンドのcmp_func用マクロ定数 */
//#define HVR_CMP_STALE_REQ	0x1
	/* 差分検出時にstale状態に変更するか否かを指定するフラグ */
//#define HVR_CMP_ALL_CONTENTS	0x2
	/* 差分検出時に比較を継続するか否かを指定するフラグ */
//#define HVR_CMP_UPDATE_DIFF	0x4
	/* LUをstaleに変更する時に比較結果を差分ビットマップ領域に
	 * 反映するか否かを指定するフラグ
	 */

/* HVR_REPLI_SYNCコマンドのfunc用マクロ定数 */
#define HVR_SYNC_IN_OPE		0x1				/*P1021130*/
	/* 運用中同期を行うか否かを指定するフラグ */
#define HVR_SYNC_ALL_COPY	0x2
	/* 全面同期を行うか否かを指定するフラグ */

/* HVR_REPLI_CHANGEコマンドのflag用マクロ定数 */
//#define HVR_CHANGE_SELF_RECV		0x1
	/* 自己整合性回復機能の有効・無効を変更するか否かを指定するフラグ */
//#define HVR_CHANGE_SELF_RECV_SZ	0x2
	/* dirty部位を記録する上限値を変更するか否かを指定するフラグ */
//#define HVR_CHANGE_DIFF_SYNC		0x4
	/* 差分同期機能の有効・無効を変更するか否かを指定するフラグ */
//#define HVR_CHANGE_DIFF_THOLD	0x8
	/* 差分ビットマップ領域への記録を打ち切るまでの閾値を
	 * 変更するか否かを指定するフラグ
	 */
//#define HVR_CHANGE_AUTO_ONLINE	0x10
	/* 自動オンライン機能の有効・無効を変更するか否かを指定するフラグ */
//#define HVR_CHANGE_CFG_ON_REPLICA	0x20
        /* 複製先ミラー構成の有効・無効を変更するか否かを指定するフラグ */

/* HVR_REPLI_CHANGEコマンドのflagチェック用マスク */
//#define HVR_CHANGE_FLAG_CHECK_MASK		0xFFFFFFC0

/* HVR_REPLI_ENABLEコマンドのmng_typeに指定するマクロ定数 */
#define TYPE_MRMNG_NORMAL	0x0	/* 標準の管理領域 */
//#define TYPE_MRMNG_ROOTFS	0x1	/* rootfs用の管理領域 */

/* HVR_SETALIASコマンドで使用するボリュームの種類の定数 */
#define TYPE_VOL_INVALID	0x0 	/* 不正な値(あり得ない) */
#define TYPE_VOL_LOCAL		0x1	/* ローカルのボリューム */
#define TYPE_VOL_REMOTE		0x2	/* リモートのボリューム */

/* ioctl()の結果をカーネル空間とユーザ空間で
 * やり取りするための定数
 */
/* 共通エラーコード */
#define RC_SUCCESS              0
#define RC_ACCCTL_BUSY          1
#define RC_INVALID_TYPE         2
#define RC_NOSINGLEOPEN         3
#define RC_ENOENT               4
#define RC_ERROR                5
#define RC_EIO                  6
#define RC_ENOMEM               7
#define RC_BUSY                 8
#define RC_EXIST                9
#define RC_BADF                 10
#define RC_ACCCTL_RDWR		11
#define RC_OFFLINE		12
#define RC_EFAULT		13
#define RC_ENOENT_VOL           14
#define RC_ENOENT_RPL           15
#define RC_EINVAL		16
#define RC_PERF_BUSY_OF_MIRROR	17
#define RC_PERF_BUSY_OF_LU	18
#define RC_PERF_BUSY_PAIR_LU_OF_MIRROR	19
#define RC_NOT_BELONG_OF_MIRROR	20
#define RC_BLOCKADE_RPL		21		/*P1020711*/
#define RC_ACCCTL_RO_RDWR	22
#define RC_HAB_ONLINE_CONFLICT	23
#define RC_PART_ENOENT		24
#define RC_PART_SIZE		25
#define RC_PART_DIFFSIZE	26
#define RC_PART_INVAL		27
#define RC_MNG_TYPE		28
#define RC_MNG_OFFSET		29
#define RC_MNGAREA_UPDATE_PENDING	30
#define RC_SYNC_OR_CMP		31
#define RC_ROOTFS_SDM		32
#define RC_INVALID_MRMNG	33
#define RC_NOT_MATCH_CTLOPT	34
#define RC_ENOSUP		35
#define RC_NOVOL		36
#define RC_DSM_ERR		37
#define RC_INTERNAL		38
#define RC_VOL_TYPE		39
#define RC_PART_NUM		40
#define RC_TIMEDOUT             41
#define RC_ENOENT_HOST		42	/*P1010537*/
#define RC_ACTIVATION_ALREADY_ATTEMPT  43 /*P1010670*/
#define RC_ERESTARTSYS		44	/*P1020726*/
#define RC_HOST_DISCONNECT	45	/*P1020785*/
#define RC_EINTR		46	/*P1020936*/
#define RC_CLST_STATUS		47	/*クラスタがReady状態ではない*//*P1020970*/
#define RC_CONN_NOT_READY	48	/*connectionがReady状態ではない*//*P1020970*/
#define RC_PART_OFFSET		49	/* パーティションの開始オフセットが一致しない *//*P1020970*/
#define RC_SPLIT		50	/*スプリット状態*//*P1021203*/
#define RC_CLST_READY_S		51	/*クラスタがReady(S)状態*//*P1021427*/
#define RC_REPLI_BELONG_CGP	52	/*擬似デバイスが制御グループに登録されている*//*P1021566*/

/* レプリ用ioctlコマンドのエラーコード */
/* HVR_REPLI_ENABLEコマンドのエラーコード */
#define RC_ED_SIZE		0x100
#define RC_ED_ENABLE		0x101
#define RC_ED_DISABLE		0x102
#define RC_ED_REPLI		0x103
#define RC_ED_LGSIZE		0x104
#define RC_ED_VOL_LIMIT_EXCEED	0x105	/* 管理領域を作成できる空きスペースが無い *//*P1020970*/

/* HVR_REPLI_CONFIGコマンドのエラーコード *//*P1021521*/
#define RC_CONF_COMM_ECONNECT	0x100	/* 通信先と接続失敗 *//*P1021521*/

/* HVR_REPLI_SYNCコマンドのエラーコード */
#define RC_SYNC_COMPLETE	0x100
#define RC_SYNC_INPROGRESS	0x101
#define RC_SYNC_EUPDATE		0x102
#define RC_SYNC_EBUSY		0x103
#define RC_SYNC_STALE		0x104
#define RC_SYNC_COPY_DONE	0x105
#define RC_SYNC_CHANGED_CFG	0x106
#define RC_SYNC_INVALID_THROUGHPUT	0x107
#define RC_SYNC_INVALID_THROUGHPUT_RELATION	0x108
#define RC_SYNC_ONLINE_DISABLE	0x109	/*P1020810*/
#define RC_SYNC_READ_VOLNUM	0x10a	/*指定したhvrRのVOLが1つしか読み込めなかった*/	/*P1021475*/

/* HVR_REPLI_ADDコマンドのエラーコード */
#define RC_AR_DISABLE		0x100
#define RC_AR_REPLI		0x101
#define RC_AR_SIZE		0x102
#define RC_AR_VOLNUM		0x103
#define RC_AR_STALE		0x104
#define RC_AR_BUSY		0x105
#define RC_AR_EUPDATE		0x106
#define RC_AR_RMDEV_EUPDATE	0x107
#define RC_AR_OFFLINE		0x108
#define RC_AR_NOTSEC		0x109	/*P1010118*/
#define RC_AR_NOTFREE		0x110
#define RC_AR_READ_VOLNUM	0x111	/*指定したhvrRのVOLが1つしか読み込めなかった*/	/*P1021475*/

/* HVR_REPLI_ONLINEコマンドのエラーコード */
#define RC_ONLINE_EUPDATE	0x100
#define RC_ONLINE_ALREADY	0x101
#define RC_ONLINE_BUSY		0x102
#define RC_ONLINE_INTLK		0x103
#define RC_ONLINE_SUCC_SPLIT_STALE	0x104	/*P1020969*/
#define RC_ONLINE_SUCC_SRECV	0x105	/* 内部関数でのみ使用 */
#define RC_ONLINE_SUCC_RDIFF	0x106	/* 内部関数でのみ使用 */
#define RC_ONLINE_DISABLE	0x107
#define RC_CHK_ERPLCFG		0x108
#define RC_CHK_EOPTION		0x109
#define RC_CHK_ESTATUS		0x110
#define RC_ONLINE_SUCC_STALE	0x111	/* カーネル内関数でのみ使用 *//*P1010611*/
/*P1020810 begin*/
#define RC_ONLINE_SUCC_SPLIT_DISCONNECT	0x112	/* カーネル内関数でのみ使用 */ /*P1020969*/
						/* 強制オンラインで成功させるが
						 * staleにする方をon-disでオンラインにする
						 */
/*P1020810 end*/
#define RC_ONLINE_HOST_DISCONNECT	0x113	/* カーネル内関数でのみ使用 *//*P1020785*/
#define RC_OFFLINE_HOST_DISCONNECT	0x114	/* カーネル内関数でのみ使用 *//*P1020785*/
#define RC_ONLINE_SUCC_DIRTY_STALE	0x115	/* dirty有のためstaleにしてonline P1020969*/
#define RC_CHK_EPRI_SEQ_OLD 		0x116	/* プライマリ側が古い P1021040 *//*P1021056*/
#define RC_CHK_EPRI_STALE		0x117	/* プライマリ側の状態がstale P1021040 *//*P1021056*/
#define RC_CHK_ILLEGAL_DIRTY		0x118	/* stale側に有効なdirtyレコードが存在する (強制オプション無し) P1021156 */
#define RC_ONLINE_SUCC_STALE_ALL_UNMATCH	0x119	/* stale 全面不一致でオンラインに成功 P1021156*/
#define RC_ONLINE_SUCC_SPLIT_STALE_ALL_UNMATCH	0x11a	/* stale 全面不一致でオンラインに成功 管理情報更新あり P1021156*/
#define RC_ONLINE_SUCC_STALE_DISCONNECT	0x11b	/* ネットワーク障害でstaleにしてオンラインにする P1021156 */
#define RC_ONLINE_ERR_ONLINE	0x11c	/* ホスト再接続処理中の再オンラインでのオンライン失敗 *//*P1021225*//*P1021494*/
#define RC_ONLINE_SUCC_DIRTY_SYNC	0x11d	/* dirty有のためsyncにしてonline成功 P1021249*/
#define RC_ONLINE_SPLIT_BRAIN		0x11e	/* スプリットブレインで運用した可能性がある */ /*P1020895*/
#define RC_ONLINE_SUCC_SINGLE	0x11f	/* Ready(S)時に元sync状態のボリュームをオンラインに成功へ *//*P1021475*/
#define RC_ONLINE_SUCC_STALE_SINGLE	0x120	/* Ready(S)時に元stale状態のボリュームをオンラインに成功へ *//*P1021475*//*P1021488*/
#define RC_ONLINE_SUCC_SPLIT_BRAIN_STALE_ALL_UNMATCH	0x121	/* スプリットブレインでオンライン成功にする */ /*P1021475*//*P1021488*/
#define ONLINE_ENOTHOST_READY_E		0x123	/* Ready(E)の状態で-pに相手ホストを指定した */ /*P1021539*/
#define ONLINE_ENOTHOST_READY_S		0x124	/* Ready(S)の状態で-pに相手ホストを指定した */ /*P1021539*/

/* HVR_REPLI_MNGCHKコマンドのエラーコード */
//#define RC_CHK_DISABLE		0x100
//#define RC_CHK_MNGERR		0x101
//#define RC_CHK_NOT_MATCH_CACHE	0x102

/* HVR_REPLI_CREATEコマンドのエラーコード */
#define RC_CR_DISABLE		0x100
#define RC_CR_REPLI_VOL		0x101
#define RC_CR_REPLI_EXIST	0x102
#define RC_CR_ONLINE		0x103
#define RC_CR_REPLI_LIMIT	0x104
#define RC_CR_EUPDATE		0x105
#define RC_CR_DONT_MATCH_FCA 	0x106
#define RC_CR_SIZE 		0x107	/*P1020874*/
#define RC_CR_UNCFG_ERR 	0x108	/*P1020894*/

/* HVR_REPLI_UNCONFIGコマンドのエラーコード *//*P1021518*/
#define RC_UNCONF_NOT_OFFLINE	0x100	/* 指定したhvrRがオフライン状態ではないため失敗 *//*P1021518*/

/* HVR_REPLI_COMPAREコマンドのエラーコード */
//#define RC_CMP_COMPLETE		0x100
//#define RC_CMP_INPROGRESS	0x101
//#define RC_CMP_LUNUM		0x102
//#define RC_CMP_EBUSY		0x103
//#define RC_CMP_MSTALE		0x104
//#define RC_CMP_EUPDATE		0x105
//#define RC_CMP_DONE		0x106
//#define RC_CMP_CHANGE_TO_STALE	0x107
//#define RC_CMP_MSYNCING		0x108
//#define RC_CMP_INVALID_THROUGHPUT	0x109
//#define RC_CMP_INVALID_THROUGHPUT_RELATION	0x10a

/* HVR_REPLI_DIRTYCLRコマンドのエラーコード */
//#define RC_CLEAR_LUNUM		0x100
//#define RC_CLEAR_NO_SELF_RECV	0x101
//#define RC_CLEAR_BAD_MSTATUS	0x102
//#define RC_CLEAR_EUPDATE	0x103

/*P1020690 begin*/
/* HVR_REPLI_STALEコマンドのエラーコード */
#define RC_STALE_VOLNUM		0x100
#define RC_STALE_NOT_SYNC	0x101
#define RC_STALE_EUPDATE	0x102
#define RC_STALE_REMAIN_VOL	0x103
#define RC_STALE_NOT_ACTIVITY	0x104
#define RC_STALE_READ_VOLNUM	0x105	/*指定したhvrRのVOLが1つしか読み込めなかった*/	/*P1021475*/
/*P1020690 end*/

/* HVR_REPLI_CHANGEコマンドのエラーコード */
//#define RC_CH_ONLINE		0x100
//#define RC_CH_EUPDATE		0x101
//#define RC_CH_NOT_MATCH_CACHE	0x102
//#define RC_CH_AUTOON_OFF	0x103
//#define RC_CH_SUCC_AUTOON_OFF	0x104

/* HVR_CLU_ACTIVATEコマンドのエラーコード */
#define RC_CLU_AC_ACTIVATE	0x100
#define RC_CLU_ACT_ALLOW_READY_S	0x101	/* Ready(S)でクラスタ起動を許可する *//*P1021475*/
#define RC_CLU_ACT_NOT_ALLOW_READY_S	0x102	/* Ready(S)でクラスタ起動を許可しない *//*P1021475*/
#define RC_CLU_ACT_STAT_STOP		0x103	/* クラスタを構成しようとするホストのクラスタ状態がStop *//*P1021475*/
#define RC_CLU_ACT_STAT_NOT_STOP	0x104	/* クラスタを構成しようとするホストのクラスタ状態がStop以外 *//*P1021475*/
/*P1021436 delete*/

/*P1021203 begin*/
/* HVR_CLU_RECONNECTコマンドのエラーコード */
#define RC_CLU_RE_RECONERR	0x100
#define RC_CLU_RE_EBUSY		0x101
#define RC_CLU_RE_ESTATUS	0x102
#define RC_CLU_RE_EUPDATE	0x103
#define RC_CLU_RE_RECON		0x104
/*P1021203 end*/
#define RC_CLU_RE_ACTIVATING	0x105	/* acitvate中にreconnectを実行 *//*P1021258*/
#define RC_CLU_RE_SENDERR	0x106	/* 送信チェックでエラー *//*P1021261*/
#define RC_CLU_RE_RCVERR	0x107	/* 受信チェックでエラー *//*P1021261*/
#define RC_CLU_RE_NOACTIVATE	0x108	/* activateの構造体初期化が未実施 *//*P1021317*/

/*P1021473 begin*/
/* HVR_CLU_ACTIVATEコマンド、HVR_CLU_RECONNECTコマンドの共通エラーコード */
#define RC_CLU_COMM_ECONNECT	0x200
/*P1021473 end*/

/*P1021413 begin */
/* HVR_CLU_RECONNECTコマンドから呼び出されるreconfigのエラーコード */
/*  「デバイスの再構成の要求」への応答コード(respmng.result用) */
#define  RC_RECFG_RE_RDEV_ALREADY			0x100	/* 擬似デバイスが既に構成済み */
#define  RC_RECFG_RE_RDEV_CREATED_AND_UPDATED_IOSEQ	0x101	/* 擬似デバイスを作成し、
								 * 既存の擬似デバイスの(completed_ioseq)で、
								 * IOシーケンス番号(ioseq/completed_ioseq)を
								 * 更新した
								 */
#define  RC_RECFG_RE_RDEV_ERR_SPLITBRAIN		0x102	/* 既存の擬似デバイスのioseqから
								 * split-brainの可能性を検出
								 */
/*P1021413 end */

/*P1020848 begin*/
/* HVR_SET_ALIASコマンドのエラーコード */
#define RC_SET_CFG		0x100
#define RC_SET_OTHER_ALIAS	0x101
#define RC_SET_PARTITION	0x102
#define RC_SET_UPDATE		0x103
#define RC_SET_PART_COUNT	0x104
#define RC_SET_DEL_ERR		0x105
/* model,volume_id,partitionが全て同じ指定の行がある */
#define RC_SET_VOL_CONFLICT	0x106
/* aliasが同じ指定の行がある */
#define RC_SET_ALIAS_CONFLICT	0x107
/* partitionの値が不正である */			/*P1020869*/
#define RC_SET_PARTITION_INVALID	0x108	/*P1020869*/
/*P1021323 delete */
/*P1020848 end*/

/* HVR_DEVCTL_UNBLOCKADEコマンドのエラーコード *//*P1021193*/
#define RC_UNBLK_SUCC_DIRTY_STALE	0x100	/*P1021193*/

/*P1021150 begin*/
/* hvr_repli_online_checkがhvr_repli_online_mainに要求する
 * 差分情報更新要求用フラグ
 */
#define HVR_REQ_READ_BITMAP_OFF	0
#define HVR_REQ_READ_BITMAP_ON	1


#define HVR_UPDATE_DSM_MNG	0
#define HVR_UPDATE_DSM		1
#define HVR_UPDATE_MNG		2
/*P1021150 end*/

/*# ****************************************************************************
	構造体
*******************************************************************************/
/* ioctl()でユーザ空間とカーネル空間で
 * やり取りするための構造体
 */
/* HVR_CLU_ACTIVATE用ioctl構造体 */
struct hvr_clu_activate_arg_ent {
	int is_self_host;			/* 自ホストであるか */
	char host_name[HVR_MAX_HOSTNAME + 1]; 	/* ホスト名 *//*P0000095*/
	char ip_addr[HVR_MAX_IPADDR];		/* IPアドレス */
	char ha_mon_name[HVR_MAX_HA_MON_NAME + 1];				/*P1010118*/
						/* HA_MON_NAMEパラメータ値 */	/*P1010118*/
	int  udp_port;				/* データ通信用ポート番号 */	/*P1010118*/
	int  tcp_srcport;			/* 送信用TCPポート番号 */	/*P1010121*/
	int  tcp_dstport;			/* 受信用TCPポート番号 */	/*P1010121*/
};
struct hvr_clu_activate_arg {
	int type;				/* タイプ */
	int detail_errcode;			/* RC_ERROR時の詳細コード */
	int rc;					/* 実行結果 */
	int max_host_count;			/* hosts配列の要素数 */
	int valid_host_count;			/* hosts配列の先頭から何個
						 * 有効なホスト情報が格納されているか
						 */
	int cluster_activate_timeout;		/* cluster_activate_timeout設定値 */
	int cluster_deactivate_timeout;		/* cluster_deactivate_timeout設定値 */
	int cluster_reconnect_timeout;		/* cluster_reconnect_timeout設定値 */ /*P1021253*/
	int hab_online_tcp_timeout;		/* hab_online_tcp_timeout設定値 */	/*P1021083*/
	int hvr_max_async_copy_ios;		/* hvr_max_async_copy_ios設定値 */	/*P1021210*/
/*P1021475 delete*/
	struct hvr_clu_activate_arg_ent hosts[HVR_MAX_HOSTS];	/* ホストの定義 */
};

/*P1010118 begin */
/* HVR_CLU_DEACTIVATE用ioctl構造体 */
struct hvr_clu_deactivate_arg {
	int type;				/* タイプ */
	int detail_errcode;			/* RC_ERROR時の詳細コード */
	int rc;					/* 実行結果 */
};
/* HVR_CLU_STATUS用ioctl構造体 */
struct hvr_clu_status_arg_ent {
	char host_to[HVR_MAX_HOSTNAME + 1];	/* ホスト名(to) */
	int  stat;				/* 接続状態(connection) */
};
struct hvr_clu_status_arg_part {
	char host_from[HVR_MAX_HOSTNAME + 1];	/* ホスト名(from) */
	struct hvr_clu_status_arg_ent host[HVR_MAX_HOSTS];
};
struct hvr_clu_status_arg {
	int type;				/* タイプ */
	int detail_errcode;			/* RC_ERROR時の詳細コード */
	int rc;					/* 実行結果 */
	int clst_stat;				/* クラスタの状態 */
	int host_num;				/* クラスタを構成するホスト数 */
	struct hvr_clu_status_arg_part hostinfo[HVR_MAX_HOSTS];
						/* ホストの定義 */
};

/* HVR_CLU_LIST用ioctl構造体 */
struct hvr_clu_list_arg_conf {
	char host_name[HVR_MAX_HOSTNAME + 1];
	char ha_mon_name[HVR_MAX_HA_MON_NAME + 1];
	char ip_addr[HVR_MAX_IPADDR + 1];
	int  udp_port;						/*P1010121*/
	int  tcp_srcport;					/*P1010121*/
	int  tcp_dstport;					/*P1010121*/
};

struct hvr_clu_list_arg {
	int type;				/* タイプ */
	int detail_errcode;			/* RC_ERROR時の詳細コード */
	int rc;					/* 実行結果 */
	int host_num;				/* クラスタを構成するホスト数 */
	int cluster_activate_timeout;
				/* cluster_activate_timeoutパラメータ指定値 */
	int cluster_deactivate_timeout;
				/* cluster_deactivate_timeoutパラメータ指定値 */
	int cluster_reconnect_timeout;
				/* cluster_reconnect_timeoutパラメータ指定値 */
	int hab_online_tcp_timeout;				/*P1021083*/
				/* hab_online_tcp_timeoutパラメータ指定値 */	/*P1021083*/
	int hvr_max_async_copy_ios;				/*P1021210*/
				/* hvr_max_async_copy_iosパラメータ指定値 */	/*P1021210*/
	struct hvr_clu_list_arg_conf hostconf[HVR_MAX_HOSTS];
						/* ホストの定義 */
};
/*P1010118 end */
/*P1021203 begin */
struct hvr_clu_reconnect_arg {
	int type;				/* タイプ */
	int detail_errcode;			/* RC_ERROR時の詳細コード */
	int rc;					/* 実行結果 */
	int reader_host;			/* リーダーホストか否か 1:リーダー */
	char host_name[HVR_MAX_HOSTNAME + 1];	/* -mで指定されたホスト */
	int reconnect_rc;			/* reconnectオペレーションの実行結果
						 * type=TYPE_RECONNECT_END時にリーダーホストから
						 * 他ホストへ伝える実行結果を格納する
						 */
	int dsm_recovery_err;			/* reconnectでDSM回復エラーが発生したか
						 * 否かを示すフラグ
						 * 1の場合、通信は回復したがDSMの回復で
						 * エラーが発生したを意味する。
						 */			/*P1021516*/
	struct hvr_clu_activate_arg activate;	/* ホスト定義ファイルの解析結果 */
};
/*P1021203 end */

/* HVR_VOLUME_SETALIAS用ioctl構造体 */
struct hvr_vol_setalias_arg {
	int type;			/* タイプ */
	int detail_errcode;		/* RC_ERROR時の詳細コード */
	int rc;				/* 実行結果 */
	int device_type;		/* ローカルとリモートどちらのボリュームか */
	char devicename[HVR_MAX_VOLUME_DEVICENAME];	/* /dev/以下のボリュームの
							 * ファイル名(nvmeXnY)
							 */
	char model[HVR_MAX_MODELNANE];	/* ボリュームのモデル */
	char volume_id[HVR_MAX_VOLUME_ID + 1];	/* ボリュームID *//*P1010522*/
	char alias[HVR_MAX_ALIASNAME + 1];	/*P1010114*/
					/* ボリュームに定義するエイリアス */
	int partition;			/* パーティション番号 *//*P1010119*/
	int lineno;			/* 定義ファイルの指定位置 P1020875*/
	int err_lineno;			/* エラーになったlineno   P1020875*/
};
/* P1010119 begin */
/* HVR_CTL_IOCTL_CMD_LSALIAS用ioctl構造体 */
struct hvr_vol_lsalias_arg {
	int  type;				/* タイプ */
	char alias[HVR_MAX_ALIASNAME + 1];	/* ボリュームのエイリアス */
	char model[HVR_MAX_MODELNANE];		/* Model Number */
	char volume_id[HVR_MAX_VOLUME_ID + 1];	/* ボリュームID *//*P1010522*/
	int  partition;				/* パーティション番号 */
	int  detail_errcode;			/* RC_ERROR時の詳細コード */
	int  rc;				/* 実行結果 */
};
/* P1010119 end */

/* HVR_REPLI_ENABLE用ioctl構造体 */
struct hvr_repli_enable_arg {
	int type;		/* タイプ */
	int mng_type;		/* 管理領域の種類 */
	char host_name[HVR_MAX_HOSTNAME + 1];	/* ホスト名称 *//*P0000095*/
	char	alias_name[HVR_MAX_ALIASNAME + 1];	/*P1010114*/
				/* ボリュームのエイリアス */
	int detail_errcode;	/* RC_ERROR時の詳細コード */
	int rc;			/* 実行結果 */
};

/*P1010438 begin*/
struct hvr_repli_enable_vdev_arg {
	int vdev_id;		/* vdevのID */
};
/*P1010438 end*/

/*P1010123 begin */
/* HVR_REPLI_SYNC用ioctl構造体 */
struct hvr_repli_sync_arg {
	int type;		/* タイプ */

	char repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
				/* 同期を取るレプリケーション用擬似デバイスのデバイスファイル名 */
	
	int func;		/* HVR_CTL_IOCTL_CMD_REPLI_SYNCコマンド内で行う機能の有無を示すビット */
	unsigned long long diff_size; 
				/* TYPE_SYNC_START指定のioctl()を発行してからの差分の量(block数)の合計 */
	int blksize;		/* I/Oサイズ */
	int high_throughput;	/* 同期コピーIOのスループットの上限値 */
	int busy_throughput;	/* hvrRへユーザIOがあるときの同期コピーIOのスループットの上限値 */

	int sync_size;		/* 1回のioctl()でコピーしたサイズ(block数) */
	int rc;			/* 実行結果 */
	int detail_errcode;	/* RC_ERROR時の詳細コード */
	int retry_last;		/* RC_EIO時の最後のリトライであることをドライバへ通知するフラグ */	/*P1020928*/
};
/*P1010123 end */

/* HVR_REPLI_ADD用ioctl構造体 */
struct hvr_repli_add_arg {
	int type;		/* タイプ */
	char host_name[HVR_MAX_HOSTNAME + 1];			/*P0000095*/
				/* オンライン又はオフラインにするホスト名 */
	char alias_name[HVR_MAX_ALIASNAME + 1];			/*P1010114*/
				/* 追加または削除するボリュームのエイリアス */
	char repli_name[HVR_MAX_REPLI_DEVICENAME + 1];		/*P1010115*/
				/* 追加または削除対象となるレプリケーション用
				 * 擬似デバイスのデバイスファイル名
				 */
	int detail_errcode;	/* RC_ERROR時の詳細コード */
	int rc;			/* 実行結果 */
};

/* P1010118 delete */

/* HVR_REPLI_ONLINE用ioctl構造体 */
struct hvr_repli_online_arg {
	int type;		/* タイプ */
	char repli_name[HVR_MAX_REPLI_DEVICENAME + 1];		/*P1010115*/
				/* オンライン又はオフラインにするレプリケーション用擬似デバイスの
				 * デバイスファイル名
				 */
	char host_name[HVR_MAX_HOSTNAME + 1];			/*P0000095*/
				/* オンライン又はオフラインにするホスト名 */
	unsigned int old_ioseq;	/* 更新前のシーケンス番号	P1020726
				 * (typeがTYPE_REFRESH_IOSEQの場合のみ有効) */
	unsigned int new_ioseq;	/* 更新後のシーケンス番号	P1020726
				 * (typeがTYPE_REFRESH_IOSEQの場合のみ有効) */
	int detail_errcode;	/* RC_ERROR時の詳細コード */
	int rc;			/* 実行結果 */
};
/*P1021150 begin */
/* hvr_repli_online_check用構造体 */
struct hvr_repli_online_check_arg {
	struct	hvr_rplmng *mng_buf[HVR_RPL_MAX_DEV]; /* 管理領域 */
	int	succ_count;		/* 管理領域のReadに成功したvol数 */
	unsigned long long mng_lba[HVR_RPL_MAX_DEV];  /* 管理領域開始LBA */
	struct	hvr_dirty_record_area *dirty_record_area[HVR_RPL_MAX_DEV];
					/* dirty領域参照用のポインタ */
	int	dirty_succ_count;	/* dirty領域のReadに成功したvol数 */
	int	pri_id;
	int	is_disconn;		/* ノード切り離しフラグ */
	int	req_read_bitmap;	/* 差分ビットマップを管理領域から読み込むことを要求する */

	int	conv_dirty_id;		/* 差分ビットマップに変換するdirty領域のID
					 * 変換するdirty領域が存在しない場合は-1を指定する
					 */
	int	update_id;		/* 差分ビットマップを更新するhvdevのID */
	struct	hvr_rplmng *sorted_mng_view[HVR_RPL_MAX_DEV]; /*P1020895*/
					/* mng_buf[]をconfig_blk.host_vol_name[]順に参照するための配列 */
};
/*P1021150 end */

/*P1010123 begin */
/* HVR_REPLI_MNGCHK用ioctl構造体 */
struct hvr_repli_mngcheck_arg {
	int type;		/* タイプ */
	char devname[HVR_MAX_DEVNAME];
				/* レプリケーション用として使用可能な状態かを
				 * チェックするためのボリュームのエイリアス
				 */
	unsigned long buf;	/* 管理領域情報 */
	int bufsize;		/* bufの領域サイズ */
	int mng_type;		/* 管理領域から取得する内容の種類 */
	int detail_errcode;	/* RC_ERROR時の詳細コード */
	int rc;			/* 実行結果 */
};
/*P1010123 end */

/* HVR_REPLI_CREATE用ioctl構造体 */
/*P1020852 begin */
/* createオペレーション時のhost_namexとdevnamexの組み合わせは次の通り
 * レプリID0:host_name,devname0
 * レプリID1:host_name1,devname1
 * (レプリID0側をhost_name0にしていないのは、この構造体はdeleteオペレーションでも
 * 使用しており、createオペレーションの2ボリューム化でdeleteオペレーションの修正を
 * 発生させないため)
 */
/*P1020852 end */
struct hvr_repli_create_arg {
	int type;		/* タイプ */
	char host_name[HVR_MAX_HOSTNAME + 1];			/*P0000095*/
				/* レプリケーション用擬似デバイスを作成
				 * または削除するホスト名
				 */
	char host_name1[HVR_MAX_HOSTNAME + 1];	/*2台目のボリュームが存在するホスト名 P1020852*/
	char repli_name[HVR_MAX_REPLI_DEVICENAME + 1];		/*P1010107*/
				/* 作成または削除するレプリケーション用擬似デバイスの
				 * デバイスファイル名
				 */
	int vol_num;		/* 組み込むボリュームの数（1or2） */
	char devname0[HVR_MAX_ALIASNAME + 1];	/*P1010114*/
		/* レプリケーション用擬似デバイスにレプリID0として組み込むボリュームのエイリアス */
	char devname1[HVR_MAX_ALIASNAME + 1];	/*P1010114*/
		/* レプリケーション用擬似デバイスにレプリID1として組み込むボリュームのエイリアス */
	int next_valid;		/* リブート後にレプリの作成や削除の反映を行うか否か */
	int detail_errcode;	/* RC_ERROR時の詳細コード */
	int rc;			/* 実行結果 */
//	char detail_errinfo[HVR_MAX_DETAIL_ERRINFO];	/* 詳細エラー情報 */
};
/* HVR_REPLI_CONFIG用ioctl構造体 */
struct hvr_repli_config_arg {
	int type;		/* タイプ */
	char repli_name[HVR_MAX_REPLI_DEVICENAME + 1];		/*P1010118*/
				/* 構成を削除する擬似デバイス名   P1010118
				 * (unconfig時に使用)		  P1010118
				 */				/*P1010118*/
	int detail_errcode;	/* RC_ERROR時の詳細コード */
	int rc;			/* 実行結果 */
};

/* P1020690 begin */
/* HVR_REPLI_STALE用ioctl構造体 */
struct hvr_repli_stale_arg {
	int type;		/* タイプ */
	char repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
				/* 同期状態を解除する擬似デバイス名 */
	int detail_errcode;	/* RC_ERROR時の詳細コード */
	int rc;			/* 実行結果 */
};
/* P1020690 end */

/* P1010118 begin */
struct hvr_repli_devinfo {
	char devname[HVR_MAX_DEVNAME];
			/* hvrdが管理する疑似デバイス名、またはボリューム名 */
	char host_name[HVR_MAX_HOSTNAME + 1];
			/* hvrdが管理するボリュームが接続するホスト名 */
};
/* HVR_REPLI_DEVLIST用ioctl構造体 */
struct hvr_repli_devlist {
	int type;		/* タイプ */
	int dev_cnt;		/* hvrdが管理する疑似デバイス数、またはボリューム数 */
	struct hvr_repli_devinfo dev_list[HVR_MAX_VOL_DEV];	/*P1021345*/
	int detail_errcode;	/* RC_ERROR時の詳細コード */
	int rc;			/* 実行結果 */
};

struct hvr_repli_status_vol {
	char alias_name[HVR_MAX_ALIASNAME + 1];
				/* ボリュームのエイリアス名 */
	char host_name[HVR_MAX_HOSTNAME + 1];
				/* ボリュームが接続しているホスト名 */
	int rpl_id;		/* ボリュームのレプリID */
	int real_dev_status;	/* ボリュームの状態 */
};
struct hvr_repli_status_rpl {
	char host_name[HVR_MAX_HOSTNAME + 1];
			/* レプリケーション用擬似デバイスが接続しているホスト名 */
	int activity;	/* レプリケーション用擬似デバイスの活動状態 */
};
/* HVR_REPLI_STATUS用ioctl構造体 */
struct hvr_repli_status_arg {
	int type;		/* タイプ */
	char devname[HVR_MAX_DEVNAME];
				/* 状態を取得するレプリケーション用擬似デバイスまたはボリュームのエイリアス */
	char host_name[HVR_MAX_HOSTNAME + 1];
				/* 状態を取得するデバイスが接続するホスト */
	char repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
				/* レプリケーション用擬似デバイスのデバイス名 */
	struct hvr_repli_status_rpl rpl_info[HVR_MAX_HOSTS];
				/* レプリケーション用擬似デバイスの活動状態 */
	int rpl_status;		/* レプリケーション用擬似デバイスの同期化状態 */
	int blockade;		/* レプリケーション用擬似デバイスの閉塞状態 */
	struct hvr_repli_status_vol vol_info[HVR_MAX_HOSTS];
				/* ボリュームのレプリケーション情報 */
	int part_number;	/* 管理領域用パーティションのパーティション番号 */
	unsigned long long rpl_mng_offset;
				/* 管理領域のオフセット位置 */
	int vol_num;		/* ボリュームのレプリケーション情報の有効エントリ数（1or2） */
	unsigned long long capacity;
				/* レプリケーション用擬似デバイスの容量(block数) */
	int diff_size_valid;	/* diff_sizeメンバの有効・無効 */
	unsigned long long diff_size; /* 不一致部位の量(block数) */
	int self_recv;		/* 自己整合性回復機能の有効・無効 */
	int self_recv_sz;	/* dirty部位を記録する上限値(MB) */
	int diff_sync;		/* 差分同期機能の有効・無効 */
	int diff_thold;		/* 差分ビットマップ領域への記録を打ち切るまでの閾値 */
	int auto_online;	/* 自動オンライン機能の有効・無効 */
	int cfg_on_replica;	/* 複製先ミラー複製先ミラー構成機能の有効・無効 */
	int detail_errcode;	/* RC_ERROR時の詳細コード */
	int rc;			/* 実行結果 */
};

/* HVR_DEVCTL_BLOCKADE用ioctl構造体 */
struct hvr_devctl_blockade_arg {
	int  type;		/* タイプ */
	char rpl_name[HVR_MAX_REPLI_DEVICENAME + 1];
				/* 閉塞・閉塞解除する
				 * レプリケーション用擬似デバイス名
				 */
	int  detail_errcode;	/* RC_ERROR時の詳細コード */
	int  rc;		/* 実行結果 */
};
/* P1010118 end */

/*P1010123 begin */
/* HVR_SINGLE_OPEN用ioctl構造体 */
struct hvr_single_open_arg {
	int type;				/* タイプ (未使用) */
	char rplname[HVR_MAX_DEVNAME];		/* 排他open対象のデバイス名 */
	int rc;					/* 実行結果 */
};
/*P1010123 end */
/* P1010125 begin */
/* P1020951 begin */
struct hvr_setparam_update {
	int set;		/* パラメータ定義ファイルでパラメータを更新したことを意味する */
	int value;		/* パラメータ定義ファイルに指定された値 */
	int lineno;		/* 最後に更新されたパラメータ定義ファイルの行番号
				 * -R指定時は-1を格納する
				 */
};
/* P1020951 end */
/* HVR_CTL_IOCTL_CMD_SETPARAM用ioctl構造体 */
struct hvr_param_setparam_arg {
	int  type;		/* タイプ */
	char devname[HVR_MAX_DEVNAME + 1];
				/* パラメータを設定する
				 * ボリューム、または擬似デバイス名
				 */
/* P1020951 begin */
	struct hvr_setparam_update rpl_timeout;		/* rpl_timeout更新情報    */
	struct hvr_setparam_update vol_rd_rcount;	/* vol_rd_rcount更新情報  */
	struct hvr_setparam_update vol_rd_timeout;	/* vol_rd_timeout更新情報 */
	struct hvr_setparam_update vol_wr_rcount;	/* vol_wr_rcount更新情報  */
	struct hvr_setparam_update vol_wr_timeout;	/* vol_wr_timeout更新情報 */
/* P1020951 end */
	int  detail_errcode;	/* RC_ERROR時の詳細コード */
	int  rc;		/* 実行結果 */
};
/* P1010125 end */
/* P1010131 begin */
/* HVR_CTL_IOCTL_CMD_LSPARAM用ioctl構造体 */
struct hvr_param_lsparam_arg {
	int  type;		/* タイプ */
	char devname[HVR_MAX_DEVNAME + 1];
				/* パラメータを設定する
				 * ボリューム、または擬似デバイス名
				 */
	int vol_rd_rcount;	/* vol_rd_rcountパラメータ値 */
	int vol_rd_timeout;	/* vol_rd_timeoutパラメータ値 */
	int vol_wr_rcount;	/* vol_wr_rcountパラメータ値 */
	int vol_wr_timeout;	/* vol_wr_timeoutパラメータ値 */
	int rpl_timeout;	/* rpl_timeoutパラメータ値 */
	int detail_errcode;	/* RC_ERROR時の詳細コード */
	int rc;			/* 実行結果 */
};
/* P1010131 end */
/*P1020945 delete*/
struct hvr_rplmng *hvr_alloc_save_rplmng(void);		/*P1020785*/

#endif /* _HVR_IOCTL_H */
