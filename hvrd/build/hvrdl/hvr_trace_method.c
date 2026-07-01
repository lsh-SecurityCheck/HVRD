/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/* P1010118 add file */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/pagemap.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/vmalloc.h>
#include <asm/uaccess.h>

#include "hvr_base.h"
#include "hvr_trace.h"
#include "hvr_trace_data.h"
#include "hvr_replication_device.h"
#include "hvr_connection.h"

extern struct file *hvr_trc_fd;

/*# ********************************************************************
/dev/hvrtrcのオープン処理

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

***********************************************************************/
int hvr_trc_open(
	struct inode *inode,	/* i : /dev/hvrtrcのinode */
	struct file *filep)	/* i : /dev/hvrtrcのfilep */
{


	/* 何も処理せずに成功を返す */
	return (0);
}

/*# ********************************************************************
/dev/hvrtrcのクローズ処理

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

***********************************************************************/
int hvr_trc_release(
	struct inode *inode,	/* i : /dev/hvrtrcのinode */
	struct file *filep)	/* i : /dev/hvrtrcのfilep */
{


	/* 何も処理せずに成功を返す */
	return (0);
}

/*# ********************************************************************
/dev/hvrtrcのread処理
/dev/hvrtrcの内容を読み出す

返り値
  0または正の数: ubufに格納した独自トレースの合計サイズ
 -EFAULT :	 ubufの領域からサイズ分のメモリ領域が読み出しアクセス不可である
 -EINVAL :	 ubufの領域サイズ(len)が32未満
 -EINVAL :	 ubufの残領域を超えるサイズの独自トレースを格納しようとした
 -ENOENT :	 読み出し対象のhdevが存在しない

ロック
 必須条件:	無し
 確保解放:	hvr_base->base_lock
 		hvr_base.trc_main_head_lock
 		hvr_base.trc_ioerr_head_lock
 		hvr_dev_reg.reg_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 独自トレース全体のサイズ取得時のサイズと独自トレース読み出し時の全体サイズには
 差異がある可能性がある。

 /dev/hvrtrcからは以下に示す内容が読み出せる

 +------------------------------------------------------------+
 | 独自トレース全体の管理情報 : 32バイト                      |
 +============================================================+
 | hvr_base構造体          : 1個                              |
 +------------------------------------------------------------+
 | hvr_connection構造体    : 1個                              |
 +------------------------------------------------------------+
 | hvr_host構造体1個とhvr_connection構造体のペア   : 4個      |
 +============================================================+
 | 主要初期処理面のトレースヘッダ : 32バイト                  |
 +------------------------------------------------------------+
 | 主要初期処理面 : hvr_trc_header.trcbuf_sizeバイト          |
 +============================================================+
 | 主要処理面のトレースヘッダ    : 32バイト                   |
 +------------------------------------------------------------+
 | 主要処理面 :                                               |
 |  (hvr_drv_cfg.trc_main_init +                              |
 |  hvr_drv_cfg.trc_main_per_rpl *                            |
 |  (構成された擬似デバイス数)) バイト                        |
 +============================================================+
 | I/Oエラー初期処理面のトレースヘッダ : 32バイト             |
 +------------------------------------------------------------+
 | I/Oエラー初期処理面 :                                      |
 |  hvr_drv_cfg.trc_initioerr_init バイト                     |
 +============================================================+
 | I/Oエラー面 のトレースヘッダ : 32バイト                    |
 +------------------------------------------------------------+
 | I/Oエラー面 :                                              |
 |  (hvr_drv_cfg.trc_ioerr_init +                             |
 |  hvr_drv_cfg.trc_ioerr_per_rpl *                           |
 |  (構成された擬似デバイス数)) バイト                        |
 +============================================================+
 | 擬似デバイス 1のI/O面のトレースヘッダ : 32バイト           |
 +------------------------------------------------------------+
 | 擬似デバイス 1のI/O面 : hvr_trc_header.trcbuf_sizeバイト   |
 +============================================================+
 | 擬似デバイス NのI/O面のトレースヘッダ : 32バイト           |
 +------------------------------------------------------------+
 | 擬似デバイス NのI/O面 : hvr_trc_header.trcbuf_sizeバイト   |
 +------------------------------------------------------------+

***********************************************************************/
ssize_t hvr_trc_read(
	struct file *filep,	/* i : /dev/hvrtrcのfilep */
	char __user *ubuf,	/* o : 書き込み先のユーザバッファの
				 *     先頭アドレス
				 */
	size_t len,		/* i : ユーザバッファの大きさ */
	loff_t *off)		/* io: ユーザバッファの書き込み開始地点の
				 *     オフセット
				 */
{
	char __user *ubuf_top_addr;	/*! ubufの先頭アドレス */
	size_t trc_size;		/*! 独自トレース全体のサイズ */
	int hvr_info_size;		/*! hvrdの管理情報のサイズ */
	struct hvr_base	*hvr_base;	/* base構造体 */
	struct hvr_rpl_device *hrdev;	/* hvr_rpl_device構造体 */

	unsigned char		*kbuff;	/*! トレースの一時格納領域 */
	int			koff;	/*! トレースの一時領域の
					 *  オフセット
					 */

	/*以下コピー変数管理用ポインタここまで*/
	struct hvr_base	*base_r;	/* base構造体 */
	struct hvr_host *host_r;	/* hvr_host(他ホスト用) */
	struct hvr_connection *connection_r;
					/* hvr_connection(他ホスト用) */
	/*コピー変数管理用ポインタここまで*/

	unsigned long		copy_size;	/* ユーザ領域にコピーするサイズ */
	int			trc_io_size;	/*! I/O面のサイズ */

	struct hvr_trc_info	trc_info;	/*! 独自トレース全体の管理情報 */
	unsigned long int irqsave;
	unsigned long int irqsave2;
	int rc;
	int index;
	int i;
	int j;

	int rpl_device_cnt = 0;		/* 擬似デバイスの数 Todo: ここで数をカウントしているのはおかしいが、
					 * 独自トレースの動作確認が完了するまでここでカウントし、後で直す。
					 * hvr_dev_registry->rdev_cntのカウントが機能するようにするべき。
					 */


	hvr_base = hvr_get_hvr_base();

	trc_size = 0;
	hvr_info_size = 0;
	*off = 0;
	index = 0;
	i = 0;
	j = 0;

	/* これより前のwriteメソッド(hvr_trc_write)側で記録した
	 * ファイルディスクリプタと同一でなければhvrtrcrptからの
	 * 要求でないためエラー(HVR_TRCRPT_FD_UNMATCH)でリターンする
	 */
	if (filep != hvr_trc_fd) {
		hvr_trc_fd = NULL;
		return (-HVR_TRCRPT_FD_UNMATCH);
	}

	/* 正常/異常終了のreturnをする箇所で場合に応じて
	 * NULLクリアすべきだが、箇所が多いので
	 * あらかじめ一律でNULLクリアしておく。
	 */
	hvr_trc_fd = NULL;

	if (ubuf == NULL) {
		return (-EFAULT);
	}

	/* もしlenが32未満ならばエラー(-EINVAL)でリターンする */
	if (len < HVR_TRC_INFO_SIZE) {
		return (-EINVAL);
	} else if (len == HVR_TRC_INFO_SIZE) {
	/* もしlenが32ならば独自トレース全体のサイズを加算する */
		/* 独自トレース全体の管理情報のサイズは32バイトである */
		trc_size += HVR_TRC_INFO_SIZE;

		/* hvrdの管理情報のサイズを加算する */

		/*@ hvr_base構造体のサイズを加算する */
		hvr_info_size += sizeof(struct hvr_base);

		/* 自ホストのhvr_connectionのサイズを加算する。 */
		hvr_info_size += sizeof(struct hvr_connection) * 
				 HVR_MAX_CONNECTION;

		/* 自ホスト以外のhvr_hostとhvr_connectionのサイズを加算する。 */
		hvr_info_size += sizeof(struct hvr_host) * HVR_MAX_HOSTS +
				 sizeof(struct hvr_connection) * 
				 HVR_MAX_HOSTS * HVR_MAX_CONNECTION;

		/*! トレース面はレプリケーション擬似デバイス数の増加により
		 *  拡張されるが、減少により縮小しない。
		 *  そのため、現状のレプリケーション擬似デバイス数に
		 *  比例した面のサイズではないことがある。
		 *  従って、トレースヘッダ内の面サイズ
		 *  (実際に割り当てているトレース面サイズ)を取得する
		 */
		/*@ 主要処理面をロック
		 * （hvr_base.trc_main_head_lock）する
		 */
		spin_lock_irqsave(&hvr_base->trc_main_head_lock, 
				  irqsave);
		/*@ 主要初期処理面のサイズ（実際に割り当てているトレース面
		 *  サイズ)を加算する
		 */
		trc_size += hvr_base->trc_main_init_head.trcbuf_size;

		/*@ 主要処理面のサイズ（実際に割り当てている
		 *  トレース面サイズ)を加算する
		 */
		trc_size += hvr_base->trc_main_head.trcbuf_size;

		/*@ 主要処理面をアンロック
		 * （hvr_base->trc_main_head_lock）する
		 */
		spin_unlock_irqrestore(&hvr_base->trc_main_head_lock,
				       irqsave);

		/*! 主要初期処理面と主要処理面のヘッダのサイズを加算する */
		trc_size += sizeof(struct hvr_trc_header) * 2;

		/*@ I/Oエラー面をロック
		 * （hvr_base->trc_ioerr_head_lock）する
		 */
		spin_lock_irqsave(&hvr_base->trc_ioerr_head_lock, 
				  irqsave);

		/*@ I/Oエラー初期処理面のサイズ（実際に割り当てている
		 *  トレース面サイズ）を加算する
		 */
		trc_size += hvr_base->trc_ioerr_init_head.trcbuf_size;

		/*@ I/Oエラー面のサイズ（実際に割り当てている
		 *  トレース面サイズ）を加算する
		 */
		trc_size += hvr_base->trc_ioerr_head.trcbuf_size;

		/*@ I/Oエラー面をアンロック
		 * （hvr_base->trc_ioerr_head_lock）する
		 */
		spin_unlock_irqrestore(&hvr_base->trc_ioerr_head_lock, 
				       irqsave);
		/*! I/Oエラー初期処理面とI/Oエラー面の
		 *  ヘッダのサイズを加算する
		 */
		trc_size += sizeof(struct hvr_trc_header) * 2;

		/*@ 全レプリケーション擬似デバイスに関連する
		 *  独自トレースのサイズを加算する
		 */

		/*@ 検出した擬似デバイスのリスト
		 *  (hvr_dev_reg.hvr_rdev_regs)を
		 *  ロック(hvr_dev_reg.reg_lock)する
		 */
		spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irqsave);
		for (index = 0; index < HVR_MAX_RPL_DEV; index++) {
			hrdev = hvr_dev_reg.hvr_rdev_regs[index];
			if (hrdev == NULL) {
				continue;
			}

			rpl_device_cnt++;	//Todo 削除予定。詳細は本変数の定義を参照。

			/* hrdev_lock確保 */
			spin_lock_irqsave(&(hrdev->hrdev_lock), irqsave2);
			
			//★ここにrpl_device関係のサイズ加算処理を追加する。
			

			/*@ I/O面のサイズを加算する */
			trc_size += sizeof(struct hvr_trc_header);
			trc_size += hrdev->trc_io_header.trcbuf_size;

			spin_unlock_irqrestore(&(hrdev->hrdev_lock), 
						irqsave2);
		}
		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irqsave);

		/* hvr_rpl_device構造体のサイズを加算する */
		trc_size += sizeof(struct hvr_rpl_device) *
		    rpl_device_cnt;

		/*@ gendisk構造体のサイズを加算する */
		trc_size += sizeof(struct gendisk) *
		    rpl_device_cnt;

		/*@ 独自トレース全体の管理情報の内容を
		 *  ubufにコピーする
		 */
		memset(&trc_info, 0, HVR_TRC_INFO_SIZE);

		strncpy(trc_info.version, HVR_VERSION,
		    sizeof(trc_info.version));

		trc_info.trc_size = trc_size;
		trc_info.trc_io = rpl_device_cnt;
		trc_info.hvr_info_size = hvr_info_size;

		rc = copy_to_user(ubuf, &trc_info, 
				  HVR_TRC_INFO_SIZE);
		if (rc != 0) {
			return (-EFAULT);
		}
		*off += HVR_TRC_INFO_SIZE;
		/* この後、トレース本体取得のために再度呼び出されるため、
		 * 関数先頭で一律NULLクリアをしたfdを再設定
		 */
		hvr_trc_fd = filep;
	} else {
		/* lenが32より大きければ、ubufにトレースデータをコピーする */
		/* read()の第3引数に2GB-4KB以上を指定しても、OSの処理により
		 * ドライバ側に渡る値(len)は2GB-4KBにされてしまうため、
		 * lenが32より大きい場合(ubufにトレースデータのコピーを
		 * 要求された時)はコマンド側のread()の呼び出し時に1/4にしている。
		 * そのため、ここで4倍にして戻している。
		 */
		len *= 4;

		/*! 以降、コピーするトレースデータのサイズがubufの残領域の
		 *  サイズを超えた場合はエラー(-EINVAL)でリターンする。
		 */
		/*  hvrdlの管理情報の内容をubufにコピーする */
		/*! 独自トレース全体の管理情報は最後に読み出して
		 *  ubufの先頭32バイトに格納するため、ここでは先頭
		 *  32バイト分空けている
		 */
		ubuf_top_addr = ubuf;
		ubuf += HVR_TRC_INFO_SIZE;

		/*本製品の管理情報のコピー*/

		/* hvr_base構造体のコピー用領域を確保 */
		base_r = (struct hvr_base *)vmalloc(
			sizeof(struct hvr_base));
		if (base_r == NULL) {
			return (-ENOMEM);
		}

		/* hvr_base構造体をロック(hvr_base->base_lock)する */
		spin_lock_irqsave(&hvr_base->base_lock, irqsave);

		/* hvr_base構造体の内容を一時領域にコピーする */
		memcpy(base_r, hvr_base, sizeof(struct hvr_base));

		spin_unlock_irqrestore(&hvr_base->base_lock, irqsave);

		/*! **********************************************/
		/*@ hvr_base構造体を一時領域からubufにコピーする */
		/*! **********************************************/
		copy_size = sizeof(struct hvr_base);
		if (len < copy_size) {
			vfree(base_r);
			return (-EINVAL);
		}
		rc = copy_to_user(ubuf, base_r, copy_size);
		if (rc != 0) {
			vfree(base_r);
			return (-EFAULT);
		}
		vfree(base_r);

		ubuf += copy_size;
		len  -= copy_size;
		hvr_info_size += copy_size;

		/* 自ホスト以外のhvr_hostとhvr_connectionを
		 * 格納する領域を確保する。
		 */
		/* 常に最大領域を確保する*/
		copy_size = sizeof(struct hvr_host) * HVR_MAX_HOSTS +
			sizeof(struct hvr_connection) * HVR_MAX_HOSTS * 
			HVR_MAX_CONNECTION;

		kbuff = (unsigned char *)vzalloc(copy_size);
		if (kbuff == NULL) {
			return (-ENOMEM);
		}
		koff = 0;

		/* hvr_base構造体をロック(hvr_base->base_lock)する */
		spin_lock_irqsave(&hvr_base->base_lock, irqsave);

		/* kbuffの構造(構造体の実体が無い場合は0埋め)
		 * host[0],connections[0],...,connections[3],
		 * host[1],connections[0],...,connections[3],
		 * ...
		 * host[3],connections[0],...,connections[3],
		 */

		/*! **************************************************/
		/*@ hvr_host、hvr_connection構造体をubufにコピーする */
		/*! **************************************************/
		for (i = 0; i < HVR_MAX_HOSTS; i++) {
			host_r = hvr_base->cluster.host[i];
			if (host_r == NULL) {
				koff += sizeof(struct hvr_host) + 
					sizeof(struct hvr_connection) * 
					HVR_MAX_CONNECTION;
				continue;
			}
			memcpy(kbuff + koff, host_r, sizeof(struct hvr_host));
			koff += sizeof(struct hvr_host);

			for (j = 0; j < HVR_MAX_CONNECTION; j++) {
				connection_r = 
					hvr_base->cluster.host[i]->connections[j];
				if (connection_r == NULL) {
					koff += sizeof(struct hvr_connection);
					continue;
				}
				memcpy(kbuff + koff, connection_r, 
					sizeof(struct hvr_connection));
				koff += sizeof(struct hvr_connection);
			}
		}
		spin_unlock_irqrestore(&hvr_base->base_lock, irqsave);

		if (len < copy_size) {
			vfree(kbuff);
			return (-EINVAL);
		}
		rc = copy_to_user(ubuf, kbuff, copy_size);
		if (rc != 0) {
			vfree(kbuff);
			return (-EFAULT);
		}
		vfree(kbuff);

		ubuf += copy_size;
		len  -= copy_size;
		hvr_info_size += copy_size;
		trc_size += hvr_info_size;

		/*主要初期処理面ヘッダ～I/Oエラー面のコピー */

		/*! 割り込み禁止ロック期間中は、スリープする可能性がある関数は
		 *  呼び出してはならない。
		 */
		/*! 1. 割り込み禁止ロックを確保して面サイズを取得する
		 *  2. その面サイズと同サイズのワーク領域を確保する
		 *  3. ワーク領域に面の内容をコピーする
		 *  4. ロックを解除する
		 *  5. ワーク領域からユーザバッファにコピーする
		 *  とするのが、最もデータに矛盾の起こらない方法である。
		 *  だが、割り込み禁止ロック中にカーネル空間のワーク領域は
		 *  確保できず、この方式は実現できない。
		 *  よって、敢えてロックを取得せず、面の内容を直接
		 *  ユーザバッファにコピーしている
		 */

		/*! **************************************************/
		/*@ 主要初期処理面をubufにコピーする                 */
		/*! **************************************************/
		/*! 主要初期処理面のヘッダをubufにコピーする */
		copy_size = sizeof(struct hvr_trc_header);
		if (len < copy_size) {
			return (-EINVAL);
		}
		rc = copy_to_user(ubuf, &hvr_base->trc_main_init_head,
		    sizeof(struct hvr_trc_header));
		if (rc != 0) {
			return (-EFAULT);
		}
		ubuf += copy_size;
		len  -= copy_size;
		trc_size += copy_size;

		/*! 主要初期処理面をubufにコピーする */
		copy_size = hvr_base->trc_main_init_head.trcbuf_size;
		if (len < copy_size) {
			return (-EINVAL);
		}
		rc = copy_to_user(ubuf, 
		    (void *)hvr_base->trc_main_init_head.trcbuf_addr, 
		     copy_size);
		if (rc != 0) {
			return (-EFAULT);
		}
		ubuf += copy_size;
		len  -= copy_size;
		trc_size += copy_size;

		/*! **************************************************/
		/*@ 主要処理面をubufにコピーする                     */
		/*! **************************************************/
		/*! 主要処理面のヘッダをubufにコピーする */
		copy_size = sizeof(struct hvr_trc_header);
		if (len < copy_size) {
			return (-EINVAL);
		}
		rc = copy_to_user(ubuf, &hvr_base->trc_main_head,
		    sizeof(struct hvr_trc_header));
		if (rc != 0) {
			return (-EFAULT);
		}
		ubuf += copy_size;
		len  -= copy_size;
		trc_size += copy_size;

		/*! 主要処理面をubufにコピーする */
		copy_size = hvr_base->trc_main_head.trcbuf_size;
		if (len < copy_size) {
			return (-EINVAL);
		}
		rc = copy_to_user(ubuf, 
		    (void *)hvr_base->trc_main_head.trcbuf_addr, 
		     copy_size);
		if (rc != 0) {
			return (-EFAULT);
		}
		ubuf += copy_size;
		len  -= copy_size;
		trc_size += copy_size;

		/*! **************************************************/
		/*@ I/Oエラー初期処理面をubufにコピーする            */
		/*! **************************************************/
		/*! I/Oエラー初期処理面のヘッダをubufにコピーする */
		copy_size = sizeof(struct hvr_trc_header);
		if (len < copy_size) {
			return (-EINVAL);
		}
		rc = copy_to_user(ubuf, &hvr_base->trc_ioerr_init_head,
				  copy_size);
		if (rc != 0) {
			return (-EFAULT);
		}
		ubuf += copy_size;
		len  -= copy_size;
		trc_size += copy_size;

		/*! I/Oエラー初期処理面をubufにコピーする */
		copy_size = hvr_base->trc_ioerr_init_head.trcbuf_size;
		if (len < copy_size) {
			return (-EINVAL);
		}
		rc = copy_to_user(ubuf, 
		    (void *)hvr_base->trc_ioerr_init_head.trcbuf_addr,
		    copy_size);
		if (rc != 0) {
			return (-EFAULT);
		}
		ubuf += copy_size;
		len  -= copy_size;
		trc_size += copy_size;

		/*! **************************************************/
		/*@ I/Oエラー面をubufにコピーする                    */
		/*! **************************************************/
		/*! I/Oエラー面のヘッダをubufにコピーする */
		copy_size = sizeof(struct hvr_trc_header);
		if (len < copy_size) {
			return (-EINVAL);
		}
		rc = copy_to_user(ubuf, &hvr_base->trc_ioerr_head, 
				  copy_size);
		if (rc != 0) {
			return (-EFAULT);
		}
		ubuf += copy_size;
		len  -= copy_size;
		trc_size += copy_size;

		/*! I/Oエラー面をubufにコピーする */
		copy_size = hvr_base->trc_ioerr_head.trcbuf_size;
		if (len < copy_size) {
			return (-EINVAL);
		}
		rc = copy_to_user(ubuf, 
		    (void *)hvr_base->trc_ioerr_head.trcbuf_addr,
		    copy_size);
		if (rc != 0) {
			return (-EFAULT);
		}
		ubuf += copy_size;
		len  -= copy_size;
		trc_size += copy_size;

		/*! **************************************************/
		/* 擬似デバイスのI/O面をubufにコピーする             */
		/*! **************************************************/
		spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irqsave);
		for (index = 0; index < HVR_MAX_RPL_DEV; index++) {
			hrdev = hvr_dev_reg.hvr_rdev_regs[index];
			if (hrdev == NULL) {
				continue;
			}

			rpl_device_cnt++;	//Todo 削除予定。詳細は本変数の定義を参照。

			/*@ I/O面のサイズを加算する */
			/* hrdev_lock確保 */
			spin_lock_irqsave(&(hrdev->hrdev_lock), irqsave2);
			trc_io_size = hrdev->trc_io_header.trcbuf_size;
			spin_unlock_irqrestore(&(hrdev->hrdev_lock), irqsave2);

			copy_size = trc_io_size + sizeof(struct hvr_trc_header);

			spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irqsave);

			kbuff = (unsigned char *)vmalloc(HVR_ROUND_UP(copy_size, 8LL));
			if (kbuff == NULL) {
				return (-ENOMEM);
			}

			koff = 0;

			spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irqsave);
			hrdev = hvr_dev_reg.hvr_rdev_regs[index];
			if (hrdev == NULL) {
				continue;
			}
			spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irqsave);

			spin_lock_irqsave(&(hrdev->hrdev_lock), irqsave2);

			/*@ I/O面をkbuffにコピーする */
			/*! I/O面のサイズは、hsd_init_trc_io関数で
			 *  固定値に設定され、以降変更されない。
			 */
			memcpy(kbuff + koff, &hrdev->trc_io_header,
			       sizeof(struct hvr_trc_header));
			koff += sizeof(struct hvr_trc_header);

			memcpy(kbuff + koff, 
			       (void *)hrdev->trc_io_header.trcbuf_addr,
			       hrdev->trc_io_header.trcbuf_size);
			koff += hrdev->trc_io_header.trcbuf_size;

			spin_unlock_irqrestore(&(hrdev->hrdev_lock), irqsave2);

			/*@ kbuffの内容をbuffにコピーする */

			if (len < koff) {
				vfree(kbuff);
				return (-EINVAL);
			}
			rc = copy_to_user(ubuf, kbuff, koff);
			if (rc != 0) {
				vfree(kbuff);
				return (-EFAULT);
			}
			ubuf += koff;
			len  -= koff;
			trc_size += koff;

			/*@ 領域kbuffを解放する */
			vfree(kbuff);
			spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irqsave);
		}

		spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irqsave);

		/*独自トレース全体を管理する情報のコピー */

		/*! ****************************************************/
		/*@ 独自トレース全体の管理情報の内容をubufにコピーする */
		/*! ****************************************************/
		memset(&trc_info, 0, HVR_TRC_INFO_SIZE);
		strncpy(trc_info.version, HVR_VERSION,
			sizeof(trc_info.version));

		trc_info.trc_size = trc_size + HVR_TRC_INFO_SIZE;
		trc_info.trc_io = rpl_device_cnt;
		trc_info.hvr_info_size = hvr_info_size;

		rc = copy_to_user(ubuf_top_addr, &trc_info,
		    HVR_TRC_INFO_SIZE);
		if (rc != 0) {
			return (-EFAULT);
		}
		*off = trc_info.trc_size;
	}

	/* ubufに格納したデータの合計サイズをリターンする */
	return (*off);
}

/*# ********************************************************************
/dev/hvrtrcのwrite処理

返り値
 -EINVAL :	失敗

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
ssize_t hvr_trc_write(
	struct file *filep,	/* i : /dev/hvrtrcのfilep */
	const char __user *ubuf,/* i : 読み込み元のユーザバッファの
				 *     先頭アドレス
				 */
	size_t len,		/* i : ユーザバッファの大きさ */
	loff_t *off)		/* io: ユーザバッファの読み込み開始地点の
				 *     オフセット
				 */
{
	int		rc;
	char		msg[HVR_TRCRPT_START_MSG_SIZE];


	/* 書き込まれた文字数が期待する文字数かチェックする */
	if (len != HVR_TRCRPT_START_MSG_SIZE){
		/* hvrtrcrptからのwriteではないのでエラーリターンする */
		return (-EINVAL);
	}

	rc = copy_from_user(msg, ubuf, 
			    HVR_TRCRPT_START_MSG_SIZE);
	if (rc != 0) {
		return (-EFAULT);
	}

	rc = strncmp(msg, HVR_TRCRPT_START_MSG, 
		     HVR_TRCRPT_START_MSG_SIZE);
	/* 文字列が一致しない場合、hvrtrcrptからの
	 * writeではないのでエラーリターンする
	 */
	if (rc != 0) {
		return (-EINVAL);
	}

	/* hvrtrcrptからの要求なので、グローバル変数に格納する
	 * (後でreadメソッド(hvr_trc_read)で使用する)
	 */
	hvr_trc_fd = filep;

	return (0);
}
