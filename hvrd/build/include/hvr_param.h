/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/* P1010118 add file */

#ifndef _HVR_PARAM_H
#define _HVR_PARAM_H

/* パラメータ機能で扱うデバイスの種別 */
#define HVR_TYPE_VOL		1
#define HVR_TYPE_RPL		2

/* P1010125 begin */
#define HVR_DEVICE_PARAM_NUM	5	/* デバイス固有のパラメタ個数 */

/* パラメタ定義文を生成する際の一行の最大長 */
#define HVR_PARAMDEF_LEN	2048

/* hvr_param_attr.index */
#define HVR_PARAM_ID_RPL_TIMEOUT		0
#define HVR_PARAM_ID_VOL_RD_RCOUNT		1
#define HVR_PARAM_ID_VOL_RD_TIMEOUT		2
#define HVR_PARAM_ID_VOL_WR_RCOUNT		3
#define HVR_PARAM_ID_VOL_WR_TIMEOUT		4

/* hvr_param_attr.flags */
#define HVR_SETPARAM_UPDATE			0x1u
#define HVR_VOL_UPDATE				0x2u
#define HVR_RPL_UPDATE				0x4u
#define HVR_PARAM_USABLE			0x80000000u

/* hvr_param_attr.type */
#define HVR_PARAM_CHAR				0x01u
#define HVR_PARAM_SHORT				0x02u
#define HVR_PARAM_INT				0x04u
#define HVR_PARAM_LONG_LONG			0x08u
#define HVR_PARAM_UNSIGNED			0x10u
#define HVR_PARAM_INTEGER			0x20u
#define HVR_PARAM_DECIMAL			0x40u
#define HVR_PARAM_STRING			0x80u

/* hvr_param_attr.param_name */
#define HVR_PARAM_NAME_VOL_WR_TIMEOUT		"vol_wr_timeout"
#define HVR_PARAM_NAME_VOL_RD_TIMEOUT		"vol_rd_timeout"
#define HVR_PARAM_NAME_VOL_WR_RCOUNT		"vol_wr_rcount"
#define HVR_PARAM_NAME_VOL_RD_RCOUNT		"vol_rd_rcount"
#define HVR_PARAM_NAME_RPL_TIMEOUT		"rpl_timeout"

/* hvr_param_attr.デフォルト値 */
#define HVR_PARAM_DEF_RPL_TIMEOUT		600
#define HVR_PARAM_DEF_VOL_RD_TIMEOUT		600
#define HVR_PARAM_DEF_VOL_WR_TIMEOUT		600
#define HVR_PARAM_DEF_VOL_RD_RCOUNT		2
#define HVR_PARAM_DEF_VOL_WR_RCOUNT		2
/* P1010125 end */

/* 構成部ドライバ全体パラメータデフォルト値 */
#define HVR_PARAM_DEF_TRC_MAIN_INIT		160 * 1024
#define HVR_PARAM_DEF_TRC_MAIN_PER_RPL		16 * 1024
#define HVR_PARAM_DEF_TRC_IOERR_INIT		256 * 1024
#define HVR_PARAM_DEF_TRC_IOERR_PER_RPL		1024
#define HVR_PARAM_DEF_TRC_IO_PER_QD		1024
#define HVR_PARAM_DEF_TRC_INITMAIN_INIT		8192 * 1024
#define HVR_PARAM_DEF_TRC_INITIOERR_INIT	10240 * 1024

#define HVR_SETPARAM_UPDATE_ON			1	/*P1020951*/
#define HVR_SETPARAM_UPDATE_OFF			0	/*P1020951*/

/* 構成部ドライバ全体用構造体 */
struct hvr_drv_cfg {
	int	trc_main_init;			/* 主要処理面の初期サイズ(バイト) */
	int	trc_main_per_rpl;		/* 主要処理面のLU毎のサイズ(バイト) */
	int	trc_ioerr_init;			/* I/Oエラー面の初期サイズ(バイト) */
	int	trc_ioerr_per_rpl;		/* I/Oエラー面のLU毎のサイズ(バイト) */
	int	trc_io_per_qd;			/* I/O面のqueue_depth毎のバッファサイズ(バイト) */
	int	trc_initmain_init;		/* 主要初期処理面のサイズ(バイト) */
	int	trc_initioerr_init;		/* I/Oエラー初期処理面のサイズ(バイト) */
};

struct hvr_rdev_cfg_value {
/*P1020951 delete */
	int	s_tm_bm_io_to_ms;	/* ビットマップのIO完了のタイムアウト時間(ms) */
	int	s_tm_local_io_to_ms;	/* ローカルボリュームへのIO(管理領域含む)タイムアウト時間(ms) */

	int	inconsistent_policy;	/* レプリケーション擬似デバイスの整合性が
					 * 保証できない可能性を検出した時の動作の指定
					 */
	int	acc_status;		/* デバイスのアクセス制御状態 *//*P1010122*/
	unsigned long long sectors;	/*デバイスのセクタサイズ *//*P1010123*/
/*P1020951 delete */
};

/*P1010125 begin */
/* パラメータの属性 */
struct hvr_param_attr
{
	char param_name[HVR_PARAM_MAX_NAME];	/* パラメータ名 */
	long long	default_value_num;	/* デフォルト値 */
	int		index;			/* index */
	unsigned int	flag;			/* フラグ */
	unsigned char	type;			/* 型 */
	long long	step;			/* 値の刻み幅 */
	long long	min_range;		/* パラメータ値の最小値 */
	long long	max_range;		/* パラメータ値の最大値 */
};

extern const struct hvr_param_attr device_param_attr[HVR_DEVICE_PARAM_NUM];
/*P1010125 end */

/* inconsistent_policyに設定する値 */
#define HVR_INCONSISTENT_POLICY_BLOCKADE	1
	/* blockade。ボリューム間の整合性を保てない時にLUを閉塞する。 */
#define HVR_INCONSISTENT_POLICY_PANIC		2
	/* panic。ボリューム間の整合性を保てない時にパニックする。 */

#endif	/*_HVR_PARAM_H*/
