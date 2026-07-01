/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/* P1010118 add file */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/reiserfs_fs.h>
#include <linux/pagemap.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/vmalloc.h>
#include <linux/namei.h>
#include <asm/uaccess.h>

#include "hvr_base.h"
#include "hvr_trace.h"
#include "hvr_trace_def.h"
#include "hvr_trace_data.h"
#include "hvr_replication_device.h"
#include "hvr_param.h"
#include "hvr_macros.h"

#define HVR_MSG_TRC_ENOMEM	"KALDXXXX-E hvrdl: Cannot allocate memory. errcode=%d,%d\n"
//#define HVR_ROUND_UP(x,y)	( ( (x) + (y) - 1U ) & ~( (y) - 1U ) )

int hvr_trc_inited;

int hvr_trc_main_init;
int hvr_trc_main_per_rpl;
int hvr_trc_ioerr_init; 
int hvr_trc_ioerr_per_rpl; 
int hvr_trc_initmain_init; 
int hvr_trc_initioerr_init;
int hvr_trc_io_per_qd; 

struct file *hvr_trc_fd;

/* キャラクタデバイス/dev/hvrtrcに対応するメソッド */
static struct file_operations hvr_trc_fops = {
	.owner		= THIS_MODULE,
	.open		= hvr_trc_open,
	.release	= hvr_trc_release,
	.read		= hvr_trc_read,
	.write		= hvr_trc_write,
	.unlocked_ioctl	= NULL,
};

/* キャラクタデバイスを管理する構造体(hvr_trc_chrdev) */

static struct hvr_trace_chrdev *hvr_trc_chrdev;

/*# *******************************************************************
独自トレースバッファの初期化(I/O面以外)

返り値
  0	 :	成功
 -ENOMEM :	メモリ不足
 -EEXIST :	既に初期化済み
 -errno	 :	本関数で使用している関数の返り値

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
int hvr_init_trc(void)
{
	int	rc = 0;
	struct hvr_base *hvr_base;	/* base構造体 */


	hvr_base = hvr_get_hvr_base();

	/* 既に初期化済みであれば-EEXISTをリターンする */
	if (hvr_trc_inited == 1) {
		return (-EEXIST);
	}

	/* Todo:パラメータ定義を実装するまでは
	 * ここで強制的にパラメータを上書きしている
	 */
	hvr_base->drv_cfg_value.trc_main_init = 
		HVR_PARAM_DEF_TRC_MAIN_INIT;
	hvr_base->drv_cfg_value.trc_main_per_rpl = 
		HVR_PARAM_DEF_TRC_MAIN_PER_RPL;
	hvr_base->drv_cfg_value.trc_ioerr_init = 
		HVR_PARAM_DEF_TRC_IOERR_INIT;
	hvr_base->drv_cfg_value.trc_ioerr_per_rpl = 
		HVR_PARAM_DEF_TRC_IOERR_PER_RPL;
	hvr_base->drv_cfg_value.trc_io_per_qd = 
		HVR_PARAM_DEF_TRC_IO_PER_QD;
	hvr_base->drv_cfg_value.trc_initmain_init = 
		HVR_PARAM_DEF_TRC_INITMAIN_INIT;
	hvr_base->drv_cfg_value.trc_initioerr_init = 
		HVR_PARAM_DEF_TRC_INITIOERR_INIT;

	/* ローディング時のパラメータの値を保存する */
	hvr_trc_main_init = hvr_base->drv_cfg_value.trc_main_init;
	hvr_trc_main_per_rpl = hvr_base->drv_cfg_value.trc_main_per_rpl;
	hvr_trc_ioerr_init = hvr_base->drv_cfg_value.trc_ioerr_init;
	hvr_trc_ioerr_per_rpl = hvr_base->drv_cfg_value.trc_ioerr_per_rpl;
	hvr_trc_initmain_init = hvr_base->drv_cfg_value.trc_initmain_init;
	hvr_trc_initioerr_init = hvr_base->drv_cfg_value.trc_initioerr_init;
	hvr_trc_io_per_qd = hvr_base->drv_cfg_value.trc_io_per_qd;

	hvr_trc_fd = NULL;

	/* 主要面のロック変数を初期化する。*/
	spin_lock_init(&hvr_base->trc_main_head_lock);

	/* 主要面のサイズを設定する。 */
	hvr_base->trc_main_head.trcbuf_size = 
		HVR_ROUND_UP(hvr_trc_main_init, PAGE_SIZE);
	hvr_base->trc_main_head.trcbuf_logical_size = 
		hvr_trc_main_init; 

	/* 主要面の領域を確保する。 */
	hvr_base->trc_main_head.trcbuf_addr = 
		(unsigned char *)vmalloc(hvr_base->trc_main_head.trcbuf_size);

	if (hvr_base->trc_main_head.trcbuf_addr == NULL) {
		PRK_ERR(HVR_MSG_TRC_ENOMEM, 10,
			hvr_base->trc_main_head.trcbuf_size);
		rc = -ENOMEM;
		goto error1;
	}

	memset((void *)hvr_base->trc_main_head.trcbuf_addr, 
		0, hvr_base->trc_main_head.trcbuf_size); 

	hvr_base->trc_main_head.kind = HVR_TRC_MAIN;

	/* 主要初期面のサイズを設定する。 */
	hvr_base->trc_main_init_head.trcbuf_size = 
		HVR_ROUND_UP(hvr_trc_initmain_init, PAGE_SIZE);
	hvr_base->trc_main_init_head.trcbuf_logical_size = 
		hvr_trc_initmain_init;

	/* 主要初期面の領域を確保する。 */
	hvr_base->trc_main_init_head.trcbuf_addr = 
	    (unsigned char *)vmalloc(hvr_base->trc_main_init_head.trcbuf_size);

	if (hvr_base->trc_main_init_head.trcbuf_addr == NULL) {
		PRK_ERR(HVR_MSG_TRC_ENOMEM, 20,
			hvr_base->trc_main_init_head.trcbuf_size);
		rc = -ENOMEM;
		goto error2;
	}

	memset((void *)hvr_base->trc_main_init_head.trcbuf_addr, 
		0, hvr_base->trc_main_init_head.trcbuf_size); 

	hvr_base->trc_main_init_head.kind = HVR_TRC_MAIN_INIT;

	/* I/Oエラー面のロック変数を初期化する。*/
	spin_lock_init(&hvr_base->trc_ioerr_head_lock);	

	/* I/Oエラー面のサイズを設定する。 */
	hvr_base->trc_ioerr_head.trcbuf_size = 
		HVR_ROUND_UP(hvr_trc_ioerr_init, PAGE_SIZE);
	hvr_base->trc_ioerr_head.trcbuf_logical_size = 
		hvr_trc_ioerr_init;

	/* I/Oエラー面の領域を確保する。 */
	hvr_base->trc_ioerr_head.trcbuf_addr = 
		(unsigned char *)vmalloc(hvr_base->trc_ioerr_head.trcbuf_size);

	if (hvr_base->trc_ioerr_head.trcbuf_addr == NULL) {
		PRK_ERR(HVR_MSG_TRC_ENOMEM, 30,
			hvr_base->trc_ioerr_head.trcbuf_size);
		rc = -ENOMEM;
		goto error3;
	}

	memset((void *)hvr_base->trc_ioerr_head.trcbuf_addr, 
		0, hvr_base->trc_ioerr_head.trcbuf_size); 

	hvr_base->trc_ioerr_head.kind = HVR_TRC_IOERR;

	/* I/Oエラー初期面トレース用のLUあたりの拡張サイズを取得する。 */
	hvr_base->trc_ioerr_init_head.trcbuf_size = 
		HVR_ROUND_UP(hvr_trc_initioerr_init, PAGE_SIZE);
	hvr_base->trc_ioerr_init_head.trcbuf_logical_size = 
		hvr_trc_initioerr_init;

	/* I/Oエラー初期面の領域を確保する。 */
	hvr_base->trc_ioerr_init_head.trcbuf_addr = 
	   (unsigned char *)vmalloc(hvr_base->trc_ioerr_init_head.trcbuf_size);

	if (hvr_base->trc_ioerr_init_head.trcbuf_addr == NULL) {
		PRK_ERR(HVR_MSG_TRC_ENOMEM, 40,
			hvr_base->trc_ioerr_init_head.trcbuf_size);
		rc = -ENOMEM;
		goto error4;
	}

	memset((void *)hvr_base->trc_ioerr_init_head.trcbuf_addr, 
		0, hvr_base->trc_ioerr_init_head.trcbuf_size); 

	hvr_base->trc_ioerr_init_head.kind = HVR_TRC_IOERR_INIT;

	hvr_base->trc_main_init_head.record_size =
		sizeof(union hvr_trc_record); 
	hvr_base->trc_ioerr_init_head.record_size = 
		sizeof(union hvr_trc_record); 
	hvr_base->trc_main_head.record_size = 
		sizeof(union hvr_trc_record); 
	hvr_base->trc_ioerr_head.record_size = 
		sizeof(union hvr_trc_record); 

	/* 独自トレース用キャラクタデバイスファイルの作成関数を呼び出す */
	rc = hvr_create_trace_chdev();

	/* もしキャラクタデバイスファイルの作成に失敗したら
	 * リターン値として返り値を設定しエラー処理を実行する
	 */
	if (rc != 0) {
		goto error5;
	}

	/*! この時点で独自トレース用キャラクタデバイスファイル経由での
	 * トレースデータ取得が可能となる 
	 */

	/* 初期化完了済みにする */
	hvr_trc_inited = 1;

	/*! この時点でトレース採取が可能になる */

	/* 成功をリターンする */
	return (0);

	/*! 以降エラー時の後処理 */
error5:
	/* I/Oエラー初期面の領域をvfree関数で解放する */
	vfree((void *)hvr_base->trc_ioerr_init_head.trcbuf_addr);
	hvr_base->trc_ioerr_init_head.trcbuf_addr = NULL;
	hvr_base->trc_ioerr_init_head.trcbuf_size = 0;
error4:
	/* I/Oエラー面の領域をvfree関数で解放する */
	vfree((void *)hvr_base->trc_ioerr_head.trcbuf_addr);
	hvr_base->trc_ioerr_head.trcbuf_addr = NULL;
	hvr_base->trc_ioerr_head.trcbuf_size = 0;
error3:
	/* 主要初期処理面の領域をvfree関数で解放する */
	vfree((void *)hvr_base->trc_main_init_head.trcbuf_addr);
	hvr_base->trc_main_init_head.trcbuf_addr = NULL;
	hvr_base->trc_main_init_head.trcbuf_size = 0;
error2:
	/* 主要処理面の領域をvfree関数で解放する */
	vfree((void *)hvr_base->trc_main_head.trcbuf_addr);
	hvr_base->trc_main_head.trcbuf_addr = NULL;
	hvr_base->trc_main_head.trcbuf_size = 0;
error1:
	/* 設定されているリターン値をリターンする */
	return (rc);
}

/*# *******************************************************************
独自トレースバッファのI/O面初期化

返り値
  0	 :	成功
 -ENOMEM :	メモリ不足
 -EEXIST :	既に初期化済み

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 レプリケーション用擬似デバイスを構成する度に呼出す。
 hrdevをhbaseにチェインする前に呼出すのでロックの必要はない

***********************************************************************/
int hvr_init_trc_io(
	struct hvr_rpl_device *hrdev)	/* i : I/O面を作成する対象となる
					 *     hvr_rpl_device構造体 
					 */
{
	int	qdepth;


	/* もしhvr_rpl_device構造体のI/O面が初期化されていたら
	 * (hrdevのtrc_iobufメンバのtrcbuf_addrがNULLでなかったら)
	 * -EEXISTをリターンする
	 */
	if (hrdev->trc_io_header.trcbuf_addr != NULL) {
		return (-EEXIST);
	}

	qdepth = HVR_MAX_HW_QUEUES;	/*Todo: queue_depthのパラメータの値に従うようにする */

	hrdev->trc_io_header.record_size = sizeof(union hvr_trc_record);

	/* I/O面のサイズはqueue_depthに比例してサイズを
	 * 大きくするが、上限を64KBとする。
	 * I/O面のサイズがPAGE_SIZEで割り切れる値でなければ
	 * PAGE_SIZEに切り上げてvmalloc関数で領域を確保する。
	 * (IPFではページサイズが16Kバイトであるため)
	 */
	hrdev->trc_io_header.trcbuf_size = 
		HVR_ROUND_UP(hvr_trc_io_per_qd * 
				min(qdepth, HVR_LIMIT_TRC_QDEPTH),
				PAGE_SIZE);
	
	hrdev->trc_io_header.trcbuf_addr =
		(unsigned char *)vmalloc(hrdev->trc_io_header.trcbuf_size);

	/* もし領域確保に失敗したら-ENOMEMをリターンする */
	if (hrdev->trc_io_header.trcbuf_addr == NULL) {
		hrdev->trc_io_header.trcbuf_size = 0;
		return (-ENOMEM);
	}

	memset((void *)hrdev->trc_io_header.trcbuf_addr, 
		0, hrdev->trc_io_header.trcbuf_size); 

	hrdev->trc_io_header.kind = HVR_TRC_IO;

	return (0);
}

/*# *******************************************************************
独自トレースバッファの終了処理(I/O面以外)

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	hvr_baseのtrc_main_head_lockとtrc_ioerr_head_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
void hvr_term_trc(void)
{
	struct hvr_base *hvr_base;		/* base構造体 */
	unsigned char *freeaddr = NULL;
	unsigned char *freeaddr_init = NULL;
	unsigned long	intr_flg;


	hvr_base = hvr_get_hvr_base();

	/* 初期化完了済みのフラグをOFFにして未初期化状態にする */
	hvr_trc_inited = 0;

	/* 独自トレース用キャラクタデバイスファイルの削除関数を呼出す */
	hvr_remove_trace_chdev();

	/* I/Oエラー面のロックをかける */
	spin_lock_irqsave(&hvr_base->trc_ioerr_head_lock, intr_flg);

	/* I/Oエラー初期面を削除したことを示すためにI/Oエラー初期面の
	 * トレースヘッダ(ioerr_init_head)を0初期化する 
	 */
	freeaddr_init = hvr_base->trc_ioerr_init_head.trcbuf_addr;
	memset((void *)&hvr_base->trc_ioerr_init_head, 
		0, sizeof(hvr_base->trc_ioerr_init_head));

	/* I/Oエラー面を削除したことを示すためにI/Oエラー面の
	 * トレースヘッダ(ioerr_head)を0初期化する 
	 */
	freeaddr = hvr_base->trc_ioerr_head.trcbuf_addr;
	memset((void *)&hvr_base->trc_ioerr_head, 
		0, sizeof(hvr_base->trc_ioerr_head));

	/* I/Oエラー面のロックを外す */
	spin_unlock_irqrestore(&hvr_base->trc_ioerr_head_lock, 
		intr_flg);

	/* I/Oエラー初期面をvfree関数で解放する */
	if (freeaddr_init != NULL) {
		vfree((void *)freeaddr_init);
	}

	/* I/Oエラー面をvfree関数で解放する */
	if (freeaddr != NULL) {
		vfree((void *)freeaddr);
	}

	/* 主要処理面のロックをかける */
	spin_lock_irqsave(&hvr_base->trc_main_head_lock, 
		intr_flg);

	/* 主要初期処理面を削除したことを示すために主要処理面の
	 * トレースヘッダ(main_init_head)を0初期化する 
	 */
	freeaddr_init = hvr_base->trc_main_init_head.trcbuf_addr;
	memset((void *)&hvr_base->trc_main_init_head, 
		0, sizeof(hvr_base->trc_main_init_head));

	/* 主要処理面を削除したことを示すために主要処理面の
	 * トレースヘッダ(main_head)を0初期化する 
	 */
	freeaddr = hvr_base->trc_main_head.trcbuf_addr;
	memset((void *)&hvr_base->trc_main_head, 
		0, sizeof(hvr_base->trc_main_head));

	/* 主要処理面のロックを外す */
	spin_unlock_irqrestore(&hvr_base->trc_main_head_lock, 
		intr_flg);

	/* 主要初期処理面をvfree関数で解放する */
	if (freeaddr_init != NULL) {
		vfree((void *)freeaddr_init);
	}

	/* 主要処理面をvfree関数で解放する */
	if (freeaddr != NULL) {
		vfree((void *)freeaddr);
	}

	return;
}

/*# *******************************************************************
独自トレースバッファのI/O面終了処理

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 hvr_unconfig_rpl_device関数によって擬似デバイス削除毎に呼出される。

**********************************************************************/
void hvr_term_trc_io(
	struct hvr_rpl_device *hrdev)	/* i : I/O面を終了する対象となる
					 *     hvr_rpl_device構造体 
					 */
{
	unsigned char *freeaddr;


	freeaddr = NULL;
	
	/* I/O面を削除したことを示すためにhrdevの
	 * I/O面のトレースヘッダ(trc_iobuf)を0初期化する 
	 */
	freeaddr = hrdev->trc_io_header.trcbuf_addr;
	memset((void *)&hrdev->trc_io_header, 
		0, sizeof(hrdev->trc_io_header));

	/* hrdevのI/O面をvfree関数で解放する */
	if (freeaddr != NULL) {
		vfree((void *)freeaddr);
	}

	return;
}

#if 0
/*# *******************************************************************
独自トレースバッファの拡張 (I/O面以外)

返り値
  0	 :	成功
 -ENOMEM :	メモリ不足

ロック
 必須条件:	無し
 確保解放:	hbaseのbase.lock,trc_main_head_lock,trc_ioerr_head_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 LU検出毎に呼出す。
 本文中の「物理トレースバッファサイズ」は実際に割り当てている領域のサイズを示し、
「論理トレースバッファサイズ」は現在のLU数に比例した必須サイズを示す。

***********************************************************************/
int hvr_trc_extend(void)
{
	int		i;
	int		trcsize;
	int		cur_trcsize;
	unsigned char 	*trcaddr;
	unsigned char 	*freeaddr = NULL;
	int		first_cpsize;
	unsigned long	intr_flg;
	int		lu_count;

	struct trc_work 
	{
		struct hvr_trc_header *hth;
		int size_per_lu;
		spinlock_t *htl;
	} tw[HVR_TRCBUF_TYPE_NUM] = {
	   {&hvr_base.trc_main_head, 		/* 主要面のヘッダ */
	    hvr_trc_main_per_rpl,		/* 主要面の拡張サイズ */
	    &hvr_base.trc_main_head_lock},	/* 主要面のロック */

	   {&hvr_base.trc_ioerr_head, 		/* I/Oエラー面 */
	    hvr_trc_ioerr_per_rpl,		/* I/Oエラー面の拡張サイズ */
	    &hvr_base.trc_ioerr_head_lock},	/* I/Oエラー面のロック*/

	};


	/* ロックをかけLU数を取得する */
	spin_lock(&hvr_base.base_lock);
	lu_count = hvr_base.detect_lu_count;

	/* LU数取得のためのロックを外す */
	spin_unlock(&hvr_base.base_lock);

	/* トレースバッファの拡張を各面(主要,主要初期,
	 * I/Oエラー,I/Oエラー初期面)毎に行う 
	 */
	for (i = 0; i < HVR_TRCBUF_TYPE_NUM; i++) {
		/* 面のロックをかけ以下の領域拡張処理を行う */
		spin_lock_irqsave(tw[i].htl, intr_flg);

		/* LU数512以上の場合、I/Oエラー面のLUあたりの拡張サイズを
		 * 半分にする
		 */
		if (tw[i].hth->kind == HVR_TRC_IOERR &&
		    lu_count >= 512) {
			tw[i].size_per_lu = tw[i].size_per_lu / 2;
		}

		/* もし論理トレースバッファサイズ+LUあたりの拡張サイズが
		 * 物理トレースバッファサイズ以内であれば
		 * 領域を拡張する必要はないので以下の処理を行う
		 */
		if ((tw[i].hth->trcbuf_logical_size + tw[i].size_per_lu)
		    <= tw[i].hth->trcbuf_size) {
			/*@ 論理トレースバッファサイズに
		 	 * LUあたりの拡張サイズを加算する
		 	 */
			tw[i].hth->trcbuf_logical_size += tw[i].size_per_lu;

			/*@ 面のロックを外して次の面の拡張処理を行う */
			spin_unlock_irqrestore(tw[i].htl, intr_flg);
			continue;
		}

		/* 現在の物理トレースバッファサイズを覚えておく */
		cur_trcsize = tw[i].hth->trcbuf_size;

		/* vmalloc関数を呼出すため、
		 * 面の(割込み禁止)ロックを外す 
		 */
		spin_unlock_irqrestore(tw[i].htl, intr_flg);

		/* 論理トレースバッファサイズ+LUあたりの拡張サイズの
		 * 値を16Kバイトに切り上げて領域を確保し0クリアする
		 */
		trcsize = HVR_ROUND_UP((tw[i].hth->trcbuf_logical_size + 
				tw[i].size_per_lu),PAGE_SIZE);

		trcaddr = (unsigned char *)vmalloc(trcsize);

		/* もし領域確保に失敗した時は-ENOMEMをリターンする */
		if (trcaddr == NULL) {
			return (-ENOMEM);
		}

		/* 面のロックをかける */
		spin_lock_irqsave(tw[i].htl, intr_flg);

		/* 物理トレースバッファサイズが先に更新されていたら、
		 * 既に別スレッドによって領域が拡張されているので、
		 * 以下の後処理を行ってから領域拡張処理をやり直す
		 */
		if (cur_trcsize != tw[i].hth->trcbuf_size) {
			/*@ 面をロックを外す */
			spin_unlock_irqrestore(tw[i].htl, intr_flg);

			/*@ 確保した領域を解放する */
			vfree((void *)trcaddr);

			/*@ 領域拡張処理をやり直す */
			i--;
			continue;
		}

		memset((void *)trcaddr, 0, trcsize);

		/* もし古いトレースバッファが存在すれば
		 * 現在のトレースバッファの内容を新たに確保した
		 * 領域にコピーする。
		 */
		if (tw[i].hth->trcbuf_addr != NULL) {

			/* 現在のトレースバッファの中で一番古いレコード
			 * の位置からバッファ終端までをコピーする
			 */
			first_cpsize = tw[i].hth->trcbuf_size - 
					tw[i].hth->off.trcbuf_offset;
			memcpy((void *)trcaddr, 
				(void *)(tw[i].hth->trcbuf_addr + 
				tw[i].hth->off.trcbuf_offset), 
				first_cpsize);

		 	/* 現在のトレースバッファの先頭から
			 * 一番古いレコードの 直前の位置までを
			 * 続けてコピーする
			 */
			memcpy((void *)(trcaddr + first_cpsize),
				(void *)tw[i].hth->trcbuf_addr,
				tw[i].hth->off.trcbuf_offset);

			/* トレースオフセット位置を新たに
			 * 割り当てた領域に合わせて補正する
			 */
			tw[i].hth->off.trcbuf_offset = 
				tw[i].hth->trcbuf_size;
		}

		/* トレースバッファアドレスに
		 * 新たに確保した領域のアドレスを設定する
		 */
		freeaddr = tw[i].hth->trcbuf_addr;
		tw[i].hth->trcbuf_addr = trcaddr;

		/* 物理トレースバッファサイズに
		 * 領域確保(vmalloc)時に指定したサイズを設定する
		 */
		tw[i].hth->trcbuf_size = trcsize;

		/* 論理トレースバッファサイズに
		 * LUあたりの拡張サイズを加算する
		 */
		tw[i].hth->trcbuf_logical_size += tw[i].size_per_lu;

		/* 面のロックを外す */
		spin_unlock_irqrestore(tw[i].htl, intr_flg);

		/* もし領域を拡張した場合は古い領域を解放する */
		if (freeaddr != NULL) {
			vfree((void *)freeaddr);
		}
	}

	return (0);
}

/*# *******************************************************************
独自トレースバッファの縮小 (I/O面以外)

返り値
 0 :		成功

ロック
 必須条件:	無し
 確保解放:	hvr_base構造体のbase_lock,main_head_lock,ioerr_head_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 LU削除毎に呼出す。
 本関数は論理トレースバッファサイズフィールドの値の縮小のみである。

***********************************************************************/
int hvr_trc_reduce(void)
{
	unsigned long	intr_flg;
	int lu_count;


	/* ロックをかけLU数を取得する */
	spin_lock(&hvr_base->base_lock);
	lu_count = hvr_base.detect_lu_count;

	spin_lock_irqsave(&hvr_base.trc_main_head_lock, intr_flg);
	/* 主要面の論理トレースバッファサイズから
	 * LUあたりの拡張サイズを減算する
	 */
	hvr_base.trc_main_head.trcbuf_logical_size
		-= hvr_trc_main_per_rpl;

	spin_unlock_irqrestore(&hvr_base.trc_main_head_lock, intr_flg);

	spin_lock_irqsave(&hvr_base.trc_ioerr_head_lock, intr_flg);
	/* I/Oエラー面の論理トレースバッファサイズから
	 * LUあたりの拡張サイズを減算する 
	 * なお、LU数512以上の場合LUあたりの拡張サイズを半分にする
	 */
	if (lu_count >= 512) {
		hvr_base.trc_ioerr_head.trcbuf_logical_size
			-= hvr_trc_ioerr_per_rpl / 2;
	} else {
		hvr_base.trc_ioerr_head.trcbuf_logical_size
			-= hvr_trc_ioerr_per_rpl;
	}

	spin_unlock_irqrestore(&hvr_base.trc_ioerr_head_lock, intr_flg);
	/* LU数取得のためのロックを外す */
	spin_unlock(&hvr_base.base_lock);

	return (0);
}
#endif	//if 0

/*# ****************************************************************************
独自トレース領域の初期処理面、主要処理面、またはI/Oエラー面に
トレースデータを格納する

返り値
  0	 :	成功
 -ENOENT :	トレース面が未初期化である
 -EINVAL :	不正な面を指定している

ロック
 必須条件:	無し
 確保解放:	hvr_base.main_head_lock,
 		hvr_base.ioerr_head_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*******************************************************************************/
int hvr_global_trc(
	int	kind,		/* i : トレースデータの格納先となるトレース面の
				 *     種別
				 */
	int	id,		/* i : トレースデータの種別を表すトレースID */
	void	*buf,		/* i : トレース面に格納するトレースデータの
				 *     バッファアドレス
			 	 */
	unsigned int	size)	/* i : トレース面に格納するトレースデータの
				 *     サイズ
				 */
{
	struct hvr_base *hvr_base;		/* base構造体 */

	register unsigned int	trc_data_size;	/*! トレースレコードの総サイズ
						 */
	register unsigned int	trc_free_size;	/*! 初期処理面の残領域サイズ */
	register unsigned int	trc_rec_cnt;	/*! 格納するトレースレコード数
						 */
 	register struct hvr_trc_header	*trc_head;
						/*! トレースを格納する面の
						 *  ヘッダへのポインタ
						 */
 	register union hvr_trc_record	*cur_addr;
						/*! 次のトレースレコードを
						 *  格納するアドレス
						 */
	struct timespec64	tv;		/*! 時刻採取用(マイクロ秒) */
	register spinlock_t	*lock;		/*! ロック変数用 */
	register unsigned long	irqsave;	/*! 割り込み状態フラグ */
	register unsigned char	*ubuf;		/*! 格納するトレースデータの
						 *  バッファアドレス
						 */
	register int offset;			/*! 面の先頭アドレスからの
						 *  オフセット
						 */
	register unsigned int	copy_size;	/*! トレースレコードにコピー
						 *  するサイズ
						 */
	register int		record_size;	/*! トレースレコードのサイズ */
	register int		trcbuf_size;	/*! トレース面の物理サイズ */
	register unsigned char *trcbuf_addr;	/*! トレース面のアドレス */
	register unsigned short	following_id;	/*! 継続トレースレコードの
						 *  イベント識別子
						 */
#ifdef HVRDL_DEBUG_MODE
	/*! デバッグ用コードここから */

	register int		i, j;		/*! ループカウンタ */
	unsigned char	dbuf[1024];		/*! デバッグ出力用バッファ */
	unsigned char   dbuf2[12];		/*! デバッグ出力用バッファ */

	/*! デバッグ用コードここまで */
#endif /*! HVRDL_DEBUG_MODE */


	hvr_base = hvr_get_hvr_base();

	ktime_get_real_ts64(&tv);

	ubuf = (unsigned char *)buf;

	/* 主要初期処理面やI/Oエラー初期処理面が未初期化の場合は
	 * エラーでリターンする
	 */
	if (hvr_trc_inited != 1) {
		return (-ENOENT);
	}

	/* もし格納するトレースデータのサイズが格納できる最大サイズより
	 * 大きい場合はサイズを切り詰める
	 */
	if (size > HVR_MAX_TRC_SIZE) {
		size = HVR_MAX_TRC_SIZE;
	}

#ifdef HVRDL_DEBUG_MODE
	/*! デバッグ用コード ここから */
	if (hvr_base.drv_cfg_value.dbg_disp_trace == 1) {
		switch (kind) {
		case HVR_TRC_MAIN:
			snprintf(dbuf, sizeof(dbuf),
				"TRC_MAIN: id=%04x: sec=%ld, usec=%ld\n",
				id, tv.tv_sec, HVR_NSEC_TO_USEC(tv.tv_nsec));
			break;
		case HVR_TRC_IOERR:
			snprintf(dbuf, sizeof(dbuf),
				"TRC_IOERR: id=%04x: sec=%ld, usec=%ld\n",
				id, tv.tv_sec, HVR_NSEC_TO_USEC(tv.tv_nsec));
			break;
		default:
			snprintf(dbuf, sizeof(dbuf),
				"TRC_DEFAULT: kind=%d, id=%04x: sec=%ld, usec=%ld\n",
				kind, id, tv.tv_sec, HVR_NSEC_TO_USEC(tv.tv_nsec));
			break;
		}

		for (i = 0, j = 0 ; i < size; i++, j++) {
			if (j % 16 == 0) {
				snprintf(dbuf2, sizeof(dbuf2), "%08x :", j);
				strncat(dbuf, dbuf2, sizeof(dbuf) - strlen(dbuf) - 1);
			}
			if (i % 4 == 0) {
				snprintf(dbuf2, sizeof(dbuf2), " %02x", ubuf[i]);
			} else {
				snprintf(dbuf2, sizeof(dbuf2), "%02x", ubuf[i]);
			}

			strncat(dbuf, dbuf2, sizeof(dbuf) - strlen(dbuf) - 1);

			if (i % 16  == 15) {
				strncat(dbuf, "\n", sizeof(dbuf) - strlen(dbuf) - 1);
			}
		}

		if (j % 16 == 0) {
			printk(KERN_ERR "%s\n", dbuf);
		} else {
			printk(KERN_ERR "%s\n\n", dbuf);
		}
	}
	/*! デバッグ用コード ここまで */
#endif /*! HVR_DEBUG_MODE */

	/* 格納するトレースデータのサイズ(size)から、格納するトレースレコードの
	 * 数を算出する
 	 */
	if (size <= HVR_TOP_TRC_SIZE) {
		trc_rec_cnt = 1;
	} else {
		trc_rec_cnt = 1 + (size - HVR_TOP_TRC_SIZE + 
		    HVR_FOLLOWING_TRC_SIZE - 1) / HVR_FOLLOWING_TRC_SIZE;
	}

	/* トレースの格納先を決定する */
	switch (kind) {
	/*@ HVR_TRC_MAIN(主要処理面) の場合 */
	case HVR_TRC_MAIN:
		/*@ 主要処理面をロックする(main_head_lock) */
		lock = &hvr_base->trc_main_head_lock;
		spin_lock_irqsave(lock, irqsave);

		/*! 初期主要処理面と主要処理面のレコードサイズは固定長である */
		record_size = HVR_TRC_REC_SIZE;

		/*@ もし主要初期処理面の終端までトレースが書き込まれていなければ
		 *  (主要初期処理面のトレースヘッダにあるfilled_init_trcフラグが
		 *  立っていなければ)以下を実行する
		 */
		if (hvr_base->trc_main_init_head.filled_init_trc != 1) {
			/*@ もし格納するトレースレコード全てを主要初期処理面の
			 *  残領域に格納できる場合は主要初期処理面を格納先
			 *  にする
			 */
		 	trc_data_size = trc_rec_cnt * record_size;

			trcbuf_size = hvr_base->trc_main_init_head.trcbuf_size;
			offset = hvr_base->trc_main_init_head.off.trcbuf_offset;
			trc_free_size = trcbuf_size - offset;

		  	if (trc_data_size < trc_free_size) {
				trc_head = &hvr_base->trc_main_init_head;
			/*@ もし格納するトレースレコード全てを主要初期処理面の
			 *  残領域に格納できない場合は主要処理面を格納先にする
			 */
			/*@ 格納するトレースレコードのサイズと
			 *  主要初期処理面の残領域のサイズが等しい場合は
			 *  主要初期処理面を格納先とし、
			 *  主要初期処理面に残領域がないことを示す
			 *  フラグ(主要初期処理面のトレースヘッダの
			 *  filled_init_trcフラグ)を立てる
			 */
			} else if (trc_data_size == trc_free_size) {
				trc_head = &hvr_base->trc_main_init_head;
				hvr_base->trc_main_init_head.filled_init_trc = 1;
		  	} else {
			/*@ もし格納するトレースレコード全てを主要初期処理面の
			 *  残領域に格納できない場合は主要処理面を格納先にする
			 */
				trc_head = &hvr_base->trc_main_head;
				trcbuf_size = trc_head->trcbuf_size;
				offset = trc_head->off.trcbuf_offset;

				/*@ 主要初期処理面に残領域がないことを示すフラグ
				 * (主要初期処理面のトレースヘッダの
				 * filled_init_trcフラグ)を立てる
				 */
				hvr_base->trc_main_init_head.filled_init_trc = 1;
			}
		} else {
		/*@ もし主要初期処理面の終端までトレースが書き込まれていれば
		 *  格納先を主要処理面にする
		 */
			trc_head = &hvr_base->trc_main_head;
			trcbuf_size = trc_head->trcbuf_size;
			offset = trc_head->off.trcbuf_offset;
		}
		/*@ 分岐処理を抜ける */
		break;
	/*@ HVR_TRC_IOERR(I/Oエラー面) の場合 */
	case HVR_TRC_IOERR:
		/*@ I/Oエラー面をロックする(ioerr_head_lock) */
		lock = &(hvr_base->trc_ioerr_head_lock);
		spin_lock_irqsave(lock, irqsave);

		/*! I/Oエラー初期処理面とI/Oエラー面のレコードサイズは固定長
		 *  である
		 */
		record_size = HVR_TRC_REC_SIZE;

		/*@ もしI/Oエラー面の終端までトレースが書き込まれていなければ
		 *  (I/Oエラー初期処理面のトレースヘッダにあるfilled_init_trc
		 *  フラグが立っていなければ)以下を実行する
		 */
		if (hvr_base->trc_ioerr_init_head.filled_init_trc != 1) {

			/*@ もし格納するトレースレコード全てをI/Oエラー初期処理
			 *  面の残領域に格納できる場合はI/Oエラー初期処理面を
			 *  格納先とする
			 */

		 	trc_data_size = trc_rec_cnt * record_size;

			trcbuf_size = hvr_base->trc_ioerr_init_head.trcbuf_size;
			offset = hvr_base->trc_ioerr_init_head.off.trcbuf_offset;
			trc_free_size = trcbuf_size - offset;

		  	if (trc_data_size < trc_free_size) {
				trc_head = &hvr_base->trc_ioerr_init_head;
			/*@ 格納するトレースレコードのサイズと
			 *  主要初期処理面の残領域のサイズが等しい場合は
			 *  主要初期処理面を格納先とし、
			 *  主要初期処理面に残領域がないことを示す
			 *  フラグ(主要初期処理面のトレースヘッダの
			 *  filled_init_trcフラグ)を立てる
			 */
			} else if (trc_data_size == trc_free_size) {
				trc_head = &hvr_base->trc_ioerr_init_head;
				hvr_base->trc_ioerr_init_head.filled_init_trc
				    = 1;
			} else {
			/*@ もし格納するトレースレコード全てをI/Oエラー初期処理
			 *  面の残領域に格納できない場合はI/Oエラー面を
			 *  格納先とする
			 */
				trc_head = &hvr_base->trc_ioerr_head;
				trcbuf_size = trc_head->trcbuf_size;
				offset = trc_head->off.trcbuf_offset;
				/*@ I/Oエラー初期処理面に残領域がないことを示す
				 *  フラグ(I/Oエラー初期処理面のトレースヘッダ
				 *  のfilled_init_trcフラグ)を立てる
				 */
				hvr_base->trc_ioerr_init_head.filled_init_trc
				    = 1;
			}
		} else {
		/*@ もしI/Oエラー初期処理面の終端までトレースが書き込まれて
		 *  いれば格納先をI/Oエラー面にする
		 */
			trc_head = &hvr_base->trc_ioerr_head;
			trcbuf_size = trc_head->trcbuf_size;
			offset = trc_head->off.trcbuf_offset;
		}
		/*@ 分岐処理を抜ける */
		break;
	/*@ 面の指定が不正な場合 */
	default:
		/*@ エラー（-EINVAL）でリターンする */
		return (-EINVAL);
	}

	trcbuf_addr = trc_head->trcbuf_addr;

	/*@ トレース面が未初期化の場合はエラーでリターンする */
	if (trcbuf_addr == NULL) {
		/*@ トレースデータの格納先をアンロックする */
		spin_unlock_irqrestore(lock, irqsave);

		return (-ENOENT);
	}

	/*@ トレース面のカレントオフセットを更新する */
	cur_addr = (union hvr_trc_record *)(trcbuf_addr + offset);
	trc_head->off.trcbuf_offset = 
	    (offset + record_size * trc_rec_cnt) % trcbuf_size;

	cur_addr->te.sec = tv.tv_sec;
	cur_addr->te.usec = HVR_NSEC_TO_USEC(tv.tv_nsec);
	cur_addr->te.id = (unsigned short)id;

	/*@ もしトレースデータが先頭トレースレコードに全て格納できる場合は
	 *  先頭トレースレコードのみトレース面に格納する
	 */
	if (size <= HVR_TOP_TRC_SIZE) {
		if (size > 0) {
			memcpy(cur_addr->te.data, ubuf, size);
		}
	} else {
	/*@ トレースデータが先頭トレースレコードに全て格納できない場合は
	 *  継続トレースレコードとしてトレース面に格納する
	 */
	  	/*@ 先頭トレースレコードをトレース面に格納する */
		memcpy(cur_addr->te.data, ubuf, HVR_TOP_TRC_SIZE);

		ubuf += HVR_TOP_TRC_SIZE;
		size -= HVR_TOP_TRC_SIZE;

		following_id = (unsigned short)(id | HVR_TRC_FOLLOWING_FLAG);

		/*@ 継続トレースレコードをトレース面に格納する */
		do {
			offset = (offset + record_size) %
			    trcbuf_size;
			cur_addr = (union hvr_trc_record *)
			    (trcbuf_addr + offset);

			cur_addr->fe.id = following_id;

			if (size <= HVR_FOLLOWING_TRC_SIZE) {
				copy_size = size;
			} else {
				copy_size = HVR_FOLLOWING_TRC_SIZE;
			}
			memcpy(cur_addr->fe.data, ubuf, copy_size);
			ubuf += copy_size;
			size -= copy_size;

		} while (size > 0);
	}

	/*@ トレースデータの格納先をアンロックする */
	spin_unlock_irqrestore(lock, irqsave);

	/* 成功(0)をリターンする */
	return (0);
}


/*# ****************************************************************************
独自トレース領域のI/O面にトレースデータを格納する

返り値
 0 :		成功

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 カレントオフセットの更新にatomicオペレーションを使用する

*******************************************************************************/
int hvr_repl_trc(
	struct hvr_rpl_device	*hrdev,	/* i : トレースデータを格納するI/O面を
					 *     選択するために用いる
					 */
	int			id,	/* i : トレースデータの種別を表す
					 *     トレースID
					 */
	void			*buf,	/* i : I/O面に格納するトレースデータの
					 *     バッファアドレス
					 */
	unsigned int		size)	/* i : I/O面に格納するトレースデータの
					 *     サイズ
					 */
{
	register struct hvr_trc_header *trc_head;
						/*! トレースを格納するI/O面
						 *  のヘッダへのポインタ
						 */
	register unsigned int trc_rec_cnt;	/*! 格納するトレースレコード数
						 */
 	register union hvr_trc_record	*cur_addr;
						/*! 次のトレースレコードを
						 *  格納するアドレス
						 */
	struct timespec64	tv;		/*! 時刻採取用(マイクロ秒) */
	register unsigned int	copy_size;	/*! トレースレコードにコピー
						 *  するサイズ
						 */
	register int		record_size;	/*! トレースレコードのサイズ */
	register int		trc_size;	/*! 格納するトレースレコードの
						 *  総サイズ
						 */
	register int		trcbuf_size;	/*! I/O面の物理サイズ */
	register unsigned char *trcbuf_addr;	/*! I/O面のアドレス */
	register unsigned short	following_id;	/*! 継続トレースレコードの
						 *  イベント識別子
						 */
	register unsigned char	*ubuf;		/*! 格納するトレースデータの
						 *  バッファアドレス
						 */
	register __s32 offset;			/*! 面の先頭アドレスからの
						 *  オフセット
						 */
	register __s32 new_offset;		/*! トレースレコード格納後の
						 *  オフセット
						 */
#ifdef HVRDL_DEBUG_MODE
	/*! デバッグ用コードここから */

	register int	i, j;			/*! ループカウンタ */ 
	unsigned char	dbuf[1024];		/*! デバッグ出力用バッファ */
	unsigned char   dbuf2[12];		/*! デバッグ出力用バッファ */
						
	/*! デバッグ用コードここまで */
#endif /*! HVRDL_DEBUG_MODE */


	ktime_get_real_ts64(&tv);

	ubuf = (unsigned char *)buf;

	/* もし格納するトレースデータのサイズが格納できる最大サイズより
	 * 大きい場合はサイズを切り詰める
	 */
	if (size > HVR_MAX_TRC_SIZE) {
		size = HVR_MAX_TRC_SIZE;
	}

#ifdef HVRDL_DEBUG_MODE
	/*! デバッグ用コードここから */
	if (hvr_base.drv_cfg_value.dbg_disp_trace == 1) {
		snprintf(dbuf, sizeof(dbuf),
			 "TRC_IO: hrdev=%p, id=%04x: sec=%ld, usec=%ld\n",
			hrdev, id, tv.tv_sec, HVR_NSEC_TO_USEC(tv.tv_nsec));

		for(i = 0, j = 0 ; i < size; i++, j++ ) {
			if (j % 16 == 0) {
				snprintf(dbuf2, sizeof(dbuf2), "%08x :", j);
				strncat(dbuf, dbuf2, sizeof(dbuf) - strlen(dbuf) - 1);
			}
			if (i % 4 == 0) {
				snprintf(dbuf2, sizeof(dbuf2), " %02x", ubuf[i]);
			} else {
				snprintf(dbuf2, sizeof(dbuf2), "%02x", ubuf[i]);
			}

			strncat(dbuf, dbuf2, sizeof(dbuf) - strlen(dbuf) - 1);

			if (i % 16  == 15) {
				strncat(dbuf, "\n", sizeof(dbuf) - strlen(dbuf) - 1);
			}
		}
		if (j % 16 == 0) {
			printk(KERN_ERR "%s\n", dbuf);
		} else {
			printk(KERN_ERR "%s\n\n", dbuf);
		}
	}
	/*! デバッグ用コードここまで */
#endif /*! HVRDL_DEBUG_MODE */

	/* 独自トレース情報の格納先を決定する */
	trc_head = &hrdev->trc_io_header;

	record_size = HVR_TRC_REC_SIZE;
	trcbuf_size = trc_head->trcbuf_size;
	trcbuf_addr = trc_head->trcbuf_addr;

	/* 格納するトレースデータのサイズ(size)から、格納するトレースレコードの
	 * 数を算出する
	 */
	if (size <= HVR_TOP_TRC_SIZE) {
		trc_rec_cnt = 1;
	} else {
		trc_rec_cnt = 1 + (size - HVR_TOP_TRC_SIZE + 
		    HVR_FOLLOWING_TRC_SIZE - 1) / HVR_FOLLOWING_TRC_SIZE;
	}

	trc_size = record_size * trc_rec_cnt;

	/* トレースデータをI/O面に格納する */
	/*@ カレントオフセット(次に格納する位置）をatomicオペレーションで
	 * 更新する
	 */
	/*! cmpxchgは、第一引数ptr(ポインタ)が指す値と第二引数oの値を比較し、
	 *  もし同じだった場合は、ptrが指す領域を第三引数nで更新する。
	 *  更新に成功した場合の返り値は、ptrがnで更新する前に指していた
	 *  値である。従って、返り値とoが等しければ更新が成功したことがわかる。
	 */
	do {
		offset = atomic_read(&trc_head->off.trcbuf_offset_at);
		new_offset = (offset + trc_size) % trcbuf_size;
	} while (cmpxchg((__s32 *)&trc_head->off.trcbuf_offset_at, offset, new_offset)
	    != offset);
	cur_addr = (union hvr_trc_record *)(trcbuf_addr + offset);

	cur_addr->te.sec = tv.tv_sec;
	cur_addr->te.usec = HVR_NSEC_TO_USEC(tv.tv_nsec);
	cur_addr->te.id = (unsigned short)id;

	/*@ もしトレースデータが先頭トレースレコードに全て格納できる場合は
	 * 先頭トレースレコードのみI/O面に格納する
	 */
	if (size <= HVR_TOP_TRC_SIZE) {
		if (size > 0) {
			memcpy(cur_addr->te.data, ubuf, size);
		}
	} else {
	/*@ トレースデータが先頭トレースレコードに全て格納できない場合は
	 * 継続トレースレコードとしてI/O面に格納する
	 */
		/*@ 先頭トレースレコードをI/O面に格納する */
		memcpy(cur_addr->te.data, ubuf, HVR_TOP_TRC_SIZE);

		ubuf += HVR_TOP_TRC_SIZE;
		size -= HVR_TOP_TRC_SIZE;

		following_id = (unsigned short)(id | HVR_TRC_FOLLOWING_FLAG);

		/*@ 継続トレースレコードをI/O面に格納する */
		do {
			offset = (offset + record_size) % trcbuf_size;
			cur_addr = (union hvr_trc_record *)
			    (trcbuf_addr + offset);

			cur_addr->fe.id = following_id;	

			if (size <= HVR_FOLLOWING_TRC_SIZE) {
				copy_size = size;
			} else {
				copy_size = HVR_FOLLOWING_TRC_SIZE;
			}
			memcpy(cur_addr->fe.data, ubuf, copy_size);
			ubuf += copy_size;
			size -= copy_size;

		} while (size > 0);
	}

	/* 成功(0)をリターンする */
	return (0);
}

/*# ***************************************************************************
独自トレースの採取元である/dev/hvrtrcを作成する

返り値
  0	 :	成功
 -ENOMEM :	エラー。作成に十分なメモリ容量が存在しなかった。

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 hvr_init_module関数内で呼び出される。

******************************************************************************/
int hvr_create_trace_chdev(void)
{
	int rc;				/* 呼出関数のリターンコード */
	int retcode;			/* 本関数のリターンコード */
	struct path path;		/* /dev/のpath構造体 */
	struct dentry *dentry;		/* /dev/hvrtrcのディレクトリエントリ */
	struct user_namespace *user_ns;	/* ユーザー名前空間 */


	retcode = 0;
	rc = 0;
	dentry = NULL;
	user_ns = NULL;

	/* キャラクタデバイス管理用構造体のメモリを確保する */
	hvr_trc_chrdev = (struct hvr_trace_chrdev *)vmalloc(
		sizeof(struct hvr_trace_chrdev));
	if (hvr_trc_chrdev == NULL) {
		/* 確保に失敗したら、独自トレースにその旨出力する */
		//hvr_global_trc();
		retcode = -ENOMEM;
		goto error1;
	}
	/* 構造体をゼロクリアする */
	memset(hvr_trc_chrdev, 0, sizeof(struct hvr_trace_chrdev));

	/* /dev/hvrtrcのデバイス番号をカーネルに登録する */
	rc = alloc_chrdev_region(&hvr_trc_chrdev->hvrtrc_devno, 0, 1,
		HVR_TRC_DEVICENAME);
	if (rc != 0) {
		/* Todo:登録に失敗した事をトレース採取 */
		//hvr_global_trc();
		pr_err("failed: alloc_chrdev_region() rc = %d,%d\n", 
			rc, __LINE__);
		retcode = -ENOMEM;
		goto error2;
	}

	/* /dev/hvrtrcをキャラクタデバイスとして登録するための
	 * cdev構造体を初期化し、カーネルにcdev構造体を登録する
	 */
	cdev_init(&hvr_trc_chrdev->chrdev, &hvr_trc_fops);
	hvr_trc_chrdev->chrdev.owner = THIS_MODULE;
	rc = cdev_add(&hvr_trc_chrdev->chrdev, hvr_trc_chrdev->hvrtrc_devno, 1);
	if (rc != 0) {
		/* Todo:登録に失敗した事をトレース採取 */
		//hvr_global_trc();
		pr_err("failed: cdev_add() rc = %d,%d\n", 
			rc, __LINE__);
		retcode = rc;
		goto error3;
	}

	/* /dev/のpath構造体を取得する */
	memset(&path, 0, sizeof(path));
	rc = kern_path(HVR_TRC_IFDEVNAME_FOR_LOOKUP,
		LOOKUP_DIRECTORY, &path);
	if (rc != 0) {
		/* Todo:取得に失敗した事をトレース採取 */
		//hvr_global_trc();
		pr_err("failed: kern_path() rc = %d,%d\n", 
			rc, __LINE__);
		retcode = rc;
		goto error3;
	}

	/* lookup_one_len(),vfs_mknod()の実行中はinodeを
	 * 排他(Reader/Writerセマフォのwriteロック)する
	 */
	inode_lock(path.dentry->d_inode);

	/* /dev/hvrtrcのディレクトリエントリ構造体を得る */
	dentry = lookup_one_len(HVR_TRC_DEVICENAME, path.dentry,
		strlen(HVR_TRC_DEVICENAME));
	rc = PTR_ERR(dentry);
	if (IS_ERR(dentry)) {
		/* Todo:ディレクトリエントリの取得に失敗した事をトレース採取 */
		//hvr_global_trc();
		pr_err("failed: lookup_one_len() rc = %d,%d\n", 
			rc, __LINE__);
		retcode = rc;
		goto error4;
	}

	user_ns = mnt_user_ns(path.mnt);
	/* /dev/hvrtrcを作成する */
	rc = vfs_mknod(user_ns, path.dentry->d_inode, dentry,
		S_IFCHR|S_IRUSR|S_IWUSR|S_IRGRP|S_IROTH,
		hvr_trc_chrdev->hvrtrc_devno);

	/* /dev/hvrtrcのディレクトリエントリ参照数を下げる */
	dput(dentry);
	/* inode.i_mutexをアンロックする */
	inode_unlock(path.dentry->d_inode);
	/* /dev/hvrtrcのパス参照数を下げる */
	path_put(&path);
	/* dput(), inode_unlock(), path_put()は値を返さない。
	 * また、vfs_mknod()の成否にかかわらず呼び出しが必要なため、
	 * vfs_mknod()の成否判定より先に呼び出す。
	 */
	if (rc != 0) {
		/* /dev/hvrtrcの作成に失敗したら、独自トレースに
		 * その旨出力する
		 */
		//hvr_global_trc();
		pr_err("failed: vfs_mknod() rc = %d,%d\n", 
			rc, __LINE__);
		retcode = rc;
		goto error3;
	}

	return (0);

error4:
	/* inode.i_mutexをアンロックする */
	inode_unlock(path.dentry->d_inode);
error3:
	/* cdev構造体を削除する */
	cdev_del(&hvr_trc_chrdev->chrdev);
	/* /dev/hvrtrcのデバイス番号をカーネルから削除する */
	unregister_chrdev_region(hvr_trc_chrdev->hvrtrc_devno, 1);
error2:
	vfree(hvr_trc_chrdev);
error1:
	return (retcode);
}

/*# ***************************************************************************
独自トレースの採取元である/dev/hvrtrcを削除する

返り値
 0 :		成功

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

******************************************************************************/
void hvr_remove_trace_chdev(void)
{
	int rc;				/* 呼出関数のリターンコード */
	struct path path;		/* /dev/のpath構造体 */
	struct dentry *dentry;		/* /dev/hvrtrcのディレクトリエントリ */
	struct user_namespace *user_ns;	/* ユーザー名前空間 */


	rc = 0;
	memset(&path, 0, sizeof(path));

	/* /dev/のpath構造体を取得する */
	rc = kern_path(HVR_TRC_IFDEVNAME_FOR_LOOKUP,
		LOOKUP_DIRECTORY, &path);
	if (rc != 0) {
		/* 構造体の取得に失敗したら、以後の処理は出来ないので
		 * そのまま放置してreturnする
		 */
		pr_err("failed: kern_path() rc = %d,%d\n", 
			rc, __LINE__);
		return;
	}

	/* lookup_one_len(),vfs_unlink()の実行中はinodeを
	 * 排他(Reader/Writerセマフォのwriteロック)する
	 */
	inode_lock(path.dentry->d_inode);

	/* /dev/hvrtrcのディレクトリエントリ構造体を得る */
	dentry = lookup_one_len(HVR_TRC_DEVICENAME, path.dentry,
		strlen(HVR_TRC_DEVICENAME));
	rc = PTR_ERR(dentry);
	if (IS_ERR(dentry)) {
		/* inode.i_mutexをアンロックする */
		inode_unlock(path.dentry->d_inode);
		pr_err("failed: lookup_one_len() rc = %d,%d\n", 
			rc, __LINE__);
		/* 構造体の取得に失敗したら、以後の処理は出来ないので
		 * そのまま放置してreturnする
		 */
		return;
	}

	user_ns = mnt_user_ns(path.mnt);
	/* /dev/hvrtrcを削除する */
	vfs_unlink(user_ns, path.dentry->d_inode, dentry, NULL);

	/* /dev/hvrtrcのディレクトリエントリ参照数を下げる */
	dput(dentry);
	/* inode.i_mutexをアンロックする */
	inode_unlock(path.dentry->d_inode);
	/* /dev/のパス参照数を下げる */
	path_put(&path);

	/* cdev構造体を削除する */
	cdev_del(&hvr_trc_chrdev->chrdev);
	/* /dev/hvrtrcのデバイス番号をカーネルから削除する */
	unregister_chrdev_region(hvr_trc_chrdev->hvrtrc_devno, 1);
	vfree(hvr_trc_chrdev);

	return;
}
