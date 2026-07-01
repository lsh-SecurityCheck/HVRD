/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1010350 add file*/

#ifndef _HVR_COMMON_SUBR_H
#define _HVR_COMMON_SUBR_H

/* デバッグ用定義 */
/* 本定数は開発およびテスト目的のみに使用し、
 * コメントアウトを外したままSIしてはならない */

/* ボリュームのモデル名のチェックを無効にする */
//#define HVR_DBG_DISABLE_MODEL_CHECK


/* 定数定義部 */

/* HVRDがサポートするボリュームのモデル名 */
/* HVR_SUPPORT_INDETIFY_MN_で始まる文字列はNVMe Admin Commandの
 * Identifyで取得した値との比較に使用する
 * HVR_SUPPORT_MODEL_で始まる文字列はボリューム定義ファイルの
 * model列の比較に使用する */ 
#define HVR_SUPPORT_INDETIFY_MN_1	"Amazon Elastic Block Store"
#define HVR_SUPPORT_MODEL_1		"Amazon_Elastic_Block_Store"


/* 関数プロトタイプ宣言 */
int hvr_cmn_volume_model_valid(char *model, int len);

#ifndef __KERNEL__				/*P1021203*/
int hvr_cmn_check_support_model(		/*P1021203*/
	char *model,	/* モデル名のアドレス *//*P1021203*/
	int len);	/* 文字列modelの長さ*/	/*P1021203*/
#endif						/*P1021203*/

#endif	/*_HVR_COMMON_SUBR_H*/
