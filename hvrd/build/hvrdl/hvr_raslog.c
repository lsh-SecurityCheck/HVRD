/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1010133 add file */

#include <linux/ctype.h>
#include <linux/string.h>
#include <linux/errno.h>
#include <linux/delay.h>
#include <linux/mm.h>
#include <linux/kernel.h>
#include <linux/jiffies.h>

#include <hraslog.h>

#include <scsi/scsi_cmnd.h>
#include <scsi/scsi.h>

#include "hvr_base.h"
#include "hvr_macros.h"
#include "hvr_replication_device.h"
#include "hvr_raslog.h"
#include "hvr_trace_data.h"
#include "hvr_trace.h"

#define HVR_MCOPY(offset, arg1, arg2)					\
	{								\
		next_offset = (offset) + (arg2);			\
		if (next_offset > HVR_DETAIL_AREA_SIZE) {		\
			memcpy(&(raslog_buf->detail_data[(offset)]),	\
			    (arg1),					\
			    HVR_DETAIL_AREA_SIZE - (offset));		\
									\
			offset = HVR_DETAIL_AREA_SIZE;			\
		} else {						\
			memcpy(&(raslog_buf->detail_data[(offset)]),	\
			       (arg1),					\
			       (arg2));					\
			offset = next_offset;				\
		}							\
	}								\

/*# *******************************************************************
RASLOGと独自トレースへログ情報を出力する

返り値
  0	 :	成功
 -EINVAL :	引数不正
 -EIO	 :	RASLOGモジュール内でバッファへの書き込みが失敗した
 -ENOENT :	RASLOGモジュールがロードされていない

ロック
 必須条件:	hvdev_lock
 確保解放:	raslog_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ロック・必須条件のhvdev_lockについては、当該関数内部で引数hvdevの
 hvdev_lockが必要なリソースをアクセスする場合に必須。
 それ以外は必須ではない。

**********************************************************************/
int hvr_raslog(
	unsigned int error_id,		/* i : エラーIDの通し番号
					 *    （KALDxxxxのxxxxの部分）
					 */
	struct hvr_vol_device *hvdev,	/* i : エラーが発生したVOLの
					 *     hvr_vol_device構造体
					 *     RPLでエラーが発生した場合は
					 *     NULLを指定する
					 */
	struct hvr_rpl_device *hrdev,	/* i : エラーが発生したRPLの
					 *     hvr_rpl_device構造体
					 *     VOLでエラーが発生した場合は
					 *     NULLを指定する
					 */
	void *arg,			/* i : ログの出力対象情報への
					 *     ポインタ
					 */
	void *option)			/* i : 追加情報へのポインタ
					 *     （オプション、未使用）
					 */
{
	int		rc;		/*! リターンコード 		*/
	int		i;		/*! ワークカウンタ 		*/
	unsigned int	detail_size;	/*! 詳細データサイズ		*/
	unsigned int	total_size;	/*! ログ情報全体のサイズ 	*/
	int		trace_type;	/*! 独自トレースの出力書式 	*/
	unsigned long	irqsave;
	struct hvr_base *base;		/* base構造体 */
	#define HVR_C_raslog_buf base->raslog_buf


	base = hvr_get_hvr_base();

	/* 各種作業領域の初期化を行う。 */
	rc          = 0;
	detail_size = 0;
	total_size  = 0;
	trace_type  = 0;

	spin_lock_irqsave(&base->raslog_lock, irqsave);

	/* ログ情報格納レコードを初期化する。 */
	(void)memset(&base->raslog_buf, 0, sizeof(struct hvr_t_raslog_df));

	switch (error_id) {
	case HVR_R_FAILED_MODULE_INIT:
	case HVR_R_FAILED_MODULE_EXIT:
		hvr_raslog_common_data(error_id, 
			&base->raslog_buf, NULL, NULL, arg);

		/* error_id毎に詳細データを格納する */
		detail_size = hvr_raslog_detail(error_id, 
			&base->raslog_buf, NULL, NULL, arg, 
			&trace_type);
		break;
	default:
		if (hvdev != NULL) {
			/* エラーが発生したのはVOL */
			/* RASLOG共通データ（エラーID、resource_name）をレコードに
			 * 格納するhvr_raslog_common_data関数を呼び出す。
			 */
			hvr_raslog_common_data(error_id,
				&base->raslog_buf, hvdev, NULL, arg);

			/* error_id毎に詳細データを格納する */
			detail_size = hvr_raslog_detail(error_id, 
				&base->raslog_buf, hvdev, NULL, arg , 
				&trace_type);
		} else if (hrdev != NULL) {
			/* エラーが発生したのはRPL */
			/* RASLOG共通データ（エラーID、resource_name）をレコードに
			 * 格納するhvr_raslog_common_data関数を呼び出す。
			 */
			hvr_raslog_common_data(error_id, 
				&base->raslog_buf, NULL, hrdev, arg);

			/* error_id毎に詳細データを格納する */
			detail_size = hvr_raslog_detail(error_id, 
				&base->raslog_buf, NULL, hrdev, arg, 
				&trace_type);
		} else {
			spin_unlock_irqrestore(&base->raslog_lock, irqsave);
			return (-EINVAL);
		}
		break;
	}
//	if (detail_size == 0 && error_id == HVR_R_DISK_BUSY) {
	if (detail_size == 0) {
		spin_unlock_irqrestore(&base->raslog_lock, irqsave);
		return (0);
	}

	/* _hraslog関数を発行する。
	 * _hraslog関数の返り値がHVR_RASLOG_FAILEDの場合、
	 * リトライすることでログ出力に成功する場合が有り得る。
	 * そこで、ログ出力のリトライは最大3回まで試みる。
	 */
	for (i = 0; i <= HVR_RASLOG_MAX_RETRY; i++) {
		rc = _hraslog(base->raslog_buf.error_id, 
			      base->raslog_buf.resource_name, 
			      detail_size,
			      base->raslog_buf.detail_data);
		
		if ((rc == HVR_RASLOG_SUCCESS) ||
		    (rc == HVR_RASLOG_NOT_LOADING)) {
			break;
		}
	}

	/* RASLOGで出力するログ情報のトータルサイズを算出する。 */
	total_size = (unsigned long)(&base->raslog_buf.detail_data[0]) - 
		     (unsigned long)(&base->raslog_buf) + detail_size;

	/* RASLOGと同じ情報を独自トレースのI/Oエラー面に情報を採取する */
	hvr_global_trc(HVR_TRC_IOERR, trace_type,
		       &base->raslog_buf, total_size);
	spin_unlock_irqrestore(&base->raslog_lock, irqsave);

	/* _hraslog関数の返り値がHVR_RASLOG_NOT_LOADINGの場合、
	 * RASLOGモジュールがローディングされていないため、
	 * -ENOENTで終了する。
	 */
	if (rc == HVR_RASLOG_NOT_LOADING) {
		return (-ENOENT);
	}
	/* _hraslog関数の返り値がHVR_RASLOG_FAILEDの場合、
	 * リトライしてもRASLOG出力に失敗したと判断し、-EIOで終了する。
	 */
	if (rc == HVR_RASLOG_FAILED) {
		return (-EIO);
	}
	return (0);
}

/*# *******************************************************************
共通データ（エラーID、resource_name）をRASLOG出力用レコードに格納する。

返り値
 無し

ロック
 必須条件:	hsdrvl_device.hdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ロック・必須条件のhdev_lockについては、当該関数内部で引数hdevのhdev_lockが
 必要なリソースをアクセスする場合に必須。それ以外は必須ではない。

**********************************************************************/
void hvr_raslog_common_data(
	unsigned int error_id,			/* i : エラーID */
	struct hvr_t_raslog_df *raslog_buf,	/* o : RASLOGレコード */
	struct hvr_vol_device *hvdev,		/* i : エラーが発生したVOLの
						 *     hvr_vol_device構造体
						 */
	struct hvr_rpl_device *hrdev,		/* i : エラーが発生したRPLの
						 *     hvr_rpl_device構造体
						 */
	void *arg)				/* i : ログの出力対象情報への
						 *     ポインタ
						 */

{
	char   error_id_buf[HVR_RASLOG_ID_LEN + 1];


	/* 共通データ（エラーID、resource_name）をレコードに格納する。
	 * エラーIDは通し番号（数値）を文字列に置き換えた上で
	 * RASLOGに渡す文字列のエラーID形式（KALV+通し番号）を生成し、
	 * レコードに格納する。
	 */
	memset(error_id_buf, 0, sizeof(error_id_buf));
	snprintf(error_id_buf, HVR_RASLOG_ID_LEN + 1,
	     "KALV%04d", error_id);

	memcpy(&(raslog_buf->error_id), error_id_buf,
	    HVR_RASLOG_ID_LEN);

	switch (error_id) {
	case HVR_R_FAILED_MODULE_INIT:
	case HVR_R_FAILED_MODULE_EXIT:
	/*@ モジュール初期化、クリーンアップ処理時は、HVR_RESOURCE_NAMEを
	 *  格納する。
	 */
		memcpy(&(raslog_buf->resource_name),
		    HVR_RESOURCE_NAME,
		    sizeof(HVR_RESOURCE_NAME));
		break;
	default:
	/*@ 上記以外の場合はエラーが発生したエイリアス、
	 *  または擬似デバイス名を格納する。
	 */
		if (hvdev != NULL) {
			memcpy(&(raslog_buf->resource_name),
			    hvdev->alias, 
			    sizeof(hvdev->alias));
		} else {
			memcpy(&(raslog_buf->resource_name),
			    hrdev->devname, 
			    sizeof(hvdev->devname));
		}
		break;
	}
	return;
}

/*# *******************************************************************
RASLOGで出力する詳細データの格納を行う。

返り値
 詳細データのサイズ

ロック
 必須条件:	hsdrvl_device.hdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 独自トレースのI/Oエラー面にRASLOGと同じ情報を出力する。
 ロック・必須条件のhdev_lockについては、当該関数内部で引数hdevのhdev_lockが
 必要なリソースをアクセスする場合に必須。それ以外は必須ではない。

**********************************************************************/
unsigned int hvr_raslog_detail(
	unsigned int error_id,			/* i : エラーID */
	struct hvr_t_raslog_df *raslog_buf,	/* o : RASLOGレコード */
	struct hvr_vol_device *hvdev,		/* i : エラーが発生したLUの
						 *     hvr_vol_device構造体
						 */
	struct hvr_rpl_device *hrdev,		/* i : エラーが発生したRPLの
						 *     hvr_rpl_device構造体
						 */
	void *arg,				/* i : ログの出力対象情報への
						 *     ポインタ
						 */
	int *trace_type)			/* o : 独自トレースの出力書式 */
{
	unsigned int	offset;			/*! 詳細データバッファのオフセット */
	unsigned long	jif;
	unsigned int	next_offset;		/*! HVR_MCOPY()が使用する変数 */


	next_offset = 0;
	jif = jiffies;

	/* オフセット領域の初期化 */
	offset = 0;

	/* 各error_id毎に必要な詳細データを取得する関数を呼び出す。 */
	switch (error_id) {
	case HVR_R_FAILED_MODULE_INIT:
	/* HVR_R_FAILED_MODULE_INITの場合 */
		/* label、rc情報取得 */
		offset = hvr_raslog_module_fail(
				raslog_buf, hvdev, hrdev, 
				(struct hvr_r_modinit *)arg, 
				offset);

		/* 独自トレースID指定 */
		*trace_type = HVR_T_FAILED_MODULE_INIT;
		break;
	case HVR_R_FAILED_MODULE_EXIT:
	/* HVR_R_FAILED_MODULE_EXITの場合 */
		/* label、rc情報取得 */
		offset = hvr_raslog_module_fail(
				raslog_buf, hvdev, hrdev, 
				(struct hvr_r_modinit *)arg, 
				offset);

		/* 独自トレースID指定 */
		*trace_type = HVR_T_FAILED_MODULE_EXIT;
		break;
	default:
	/* 上記以外の場合 */
		/* 独自トレースID指定 */
		*trace_type = HVR_T_RASLOG_ERR;
		break;
	}

	/* 詳細データのサイズを返り値に設定し、終了する。 */
	return(offset);
}

/***********************************************************************
モジュール初期化、クリーンアップ時の詳細データ格納処理

返り値
 詳細データ格納バッファのoffset

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
unsigned int hvr_raslog_module_fail(
	struct hvr_t_raslog_df *raslog_buf,	/* o : RASLOGレコード */
	struct hvr_vol_device	*hvdev,		/* i : RASLOG出力対象の
						 *     hvr_vol_device構造体
						 *     ポインタ
						 */
	struct hvr_rpl_device	*hrdev,		/* i : RASLOG出力対象の
						 *     hvr_rpl_device構造体
						 *     ポインタ
						 */
	struct hvr_r_modinit	*mod_ptr,	/* i : RASLOG出力情報を
						 *     格納した構造体の
						 *     ポインタ
						 */
	unsigned int	offset)			/* i : 詳細データ格納バッファ
						 *     のオフセット
						 */
{
	unsigned int	next_offset;


	next_offset = 0;

	/* offsetの値が512以上であれば、何もせずにreturnする。 */
	if (offset >= HVR_DETAIL_AREA_SIZE) {
		return(offset);
	}
	/* エラーIDがHVR_R_FAILED_MODULE_INIT、
	 * またはHVR_R_FAILED_MODULE_EXITの場合、
	 * 詳細データとして、labelとrcを格納する。
	 */

	HVR_MCOPY(offset, &(mod_ptr->rc), sizeof(mod_ptr->rc));

	if (offset == HVR_DETAIL_AREA_SIZE) {
		return(offset);
	}

	HVR_MCOPY(offset, &(mod_ptr->label), sizeof(mod_ptr->label));
	
	/* 詳細データバッファのオフセットを返り値に設定し、
	 * 終了する。
	 */

	return(offset);
}
