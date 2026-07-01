/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1010350 add file*/

#ifdef __KERNEL__
#else
#include <string.h>
#include <stdlib.h>	/*P1020716*/
#endif

#include "hvr_common_subr.h"
#include "hvr_macros.h"

/*# ********************************************************************
ボリュームのmodelがHVRDで有効なサポートするボリュームの
文字列であるかを判定する関数

返り値
 1: 文字列modelはHVRDでサポートするモデル名である。
 0: 文字列modelはHVRDでサポートしないモデル名である。

特記事項
 デバッグ用にボリュームのモデル名のチェックを無効にする場合は
 hvrvol -o setaliasを実行する「ターミナル/シェル上」で
 setaliasを実行する前に「export HVR_DBG_DISABLE_MODEL_CHECK=」を
 実行すること。
***********************************************************************/
#ifndef __KERNEL__	/*P1020716*/
int hvr_cmn_check_support_model(
	char *model,	/* モデル名のアドレス */
	int len)	/* 文字列modelの長さ*/
{
/*P1020716 begin*/
	const char *env;
	int rc;
	
	env = getenv("HVR_DBG_DISABLE_MODEL_CHECK");
	
	if (env == NULL) {
		/* モデル名が最大長を超過している場合はエラー */
		if (len > HVR_MAX_MODELNANE) {
			return 0;
		}
		rc = strncmp(model, HVR_SUPPORT_MODEL_1, len);
		if (rc != 0) {
			return 0;
		}
		return 1;
	} else {
		return 1;
	}
/*P1020716 end*/
}
#endif
