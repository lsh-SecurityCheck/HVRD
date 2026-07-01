/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */
/* P1010125 add file */

#include "hvr_macros.h"
#include "hvr_param.h"

/*! パラメータ定義情報 */
const struct hvr_param_attr
	device_param_attr[HVR_DEVICE_PARAM_NUM] = 
{
	{HVR_PARAM_NAME_RPL_TIMEOUT,		/* パラメータ名 */
	  HVR_PARAM_DEF_RPL_TIMEOUT,		/* デフォルト値 */
	  HVR_PARAM_ID_RPL_TIMEOUT,		/* インデックス */
	  HVR_PARAM_USABLE  | HVR_SETPARAM_UPDATE | HVR_RPL_UPDATE,	/* flag */
	  HVR_PARAM_DECIMAL | HVR_PARAM_INT,	/* type */
	  1, 50, 1200				/* 設定単位、最小値、最大値 */
	},
	{HVR_PARAM_NAME_VOL_RD_RCOUNT,		/* パラメータ名 */
	  HVR_PARAM_DEF_VOL_RD_RCOUNT,		/* デフォルト値 */
	  HVR_PARAM_ID_VOL_RD_RCOUNT,		/* インデックス */
	  HVR_PARAM_USABLE  | HVR_SETPARAM_UPDATE | HVR_RPL_UPDATE,	/* flag */
	  HVR_PARAM_INTEGER | HVR_PARAM_INT,	/* type */
	  1, 0, 30				/* 設定単位、最小値、最大値 */
	},
	{HVR_PARAM_NAME_VOL_RD_TIMEOUT,		/* パラメータ名 */
	  HVR_PARAM_DEF_VOL_RD_TIMEOUT,		/* デフォルト値 */
	  HVR_PARAM_ID_VOL_RD_TIMEOUT,		/* インデックス */
	  HVR_PARAM_USABLE  | HVR_SETPARAM_UPDATE | HVR_RPL_UPDATE,	/* flag */
	  HVR_PARAM_DECIMAL | HVR_PARAM_INT,	/* type */
	  1, 300, 1200				/* 設定単位、最小値、最大値 */
	},
	{HVR_PARAM_NAME_VOL_WR_RCOUNT,		/* パラメータ名 */
	  HVR_PARAM_DEF_VOL_WR_RCOUNT,		/* デフォルト値 */
	  HVR_PARAM_ID_VOL_WR_RCOUNT,		/* インデックス */
	  HVR_PARAM_USABLE  | HVR_SETPARAM_UPDATE | HVR_RPL_UPDATE,	/* flag */
	  HVR_PARAM_INTEGER | HVR_PARAM_INT,	/* type */
	  1, 0, 30				/* 設定単位、最小値、最大値 */
	},
	{HVR_PARAM_NAME_VOL_WR_TIMEOUT,		/* パラメータ名 */
	  HVR_PARAM_DEF_VOL_WR_TIMEOUT,		/* デフォルト値 */
	  HVR_PARAM_ID_VOL_WR_TIMEOUT,		/* インデックス */
	  HVR_PARAM_USABLE  | HVR_SETPARAM_UPDATE | HVR_RPL_UPDATE,	/* flag */
	  HVR_PARAM_DECIMAL | HVR_PARAM_INT,	/* type */
	  1, 300, 1200				/* 設定単位、最小値、最大値 */
	}
};
