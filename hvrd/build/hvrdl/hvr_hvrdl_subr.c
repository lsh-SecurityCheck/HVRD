/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#include <linux/blkdev.h>
#include <linux/list.h>
#include <linux/interrupt.h>
#include <linux/vmalloc.h>
#include <scsi/scsi.h>
#include <scsi/scsi_device.h>
#include <scsi/scsi_host.h>
#include <scsi/scsi_cmnd.h>
#include <scsi/scsi_transport.h>
#include <linux/pci.h>			/*P1021245*/
#include <linux/device.h>		/*P1021245*/

#include "hvr_ioctl.h" /*P1021136*/
#include "hvr_replication_device.h"
#include "hvr_connection.h"
#include "hvr_trace_data.h"
#include "hvr_trace.h"
#include "hvr_dsm.h"
#include "hvr_control_kern.h"		/*P1021388*/

struct hvr_dev_registry hvr_dev_reg;


/* PCI BDF名またはHost Bridge名の格納用一時バッファの大きさ *//*P1021245*/
#define HVR_PCI_NAME_LEN		32		      /*P1021245*/


/*P1021245 begin*/
/*# ****************************************************************************
シリアル番号(装置製番)から一致するhvr_dev_reg.hvr_ndev_regsの
hvr_nvme_device構造体の配列位置を求める

返り値
 -1：見つからなかった
上記以外 : 配列位置

ロック
 必須条件:	hvr_dev_registry.reg_lock
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項

*******************************************************************************/
int hvr_get_ndevid_by_serial(const char *serial_number)
{
	int			index;
	struct hvr_nvme_device*	hndev;


	/* hvr_vdev_regs[]のすべての要素に対して、
	 * シリアル番号が一致するhvr_nvme_device構造体の検索を繰り返す。
	 */
	for (index = 0; index < HVR_MAX_DEVICE; index++) {
		hndev = hvr_dev_reg.hvr_ndev_regs[index];

		if (hndev == NULL) {
			continue;
		}

		if (strncmp(hndev->serial_number, serial_number,
			HVR_MAX_VOLUME_ID) == 0) {
			/* 一致するhvr_nvme_device構造体が存在した */
			return index;
		}
	}
	
	return -1;
}
/*P1021245 end*/

/*# ********************************************************************
hvrdlが管理するhvr_vol_device構造体の中から、ボリュームIDとパーティション番号が一致する
ボリュームのhvr_vol_device構造体を検索する。
パーティション構成ではなく、デバイス全体で構成されたhvdevを取得する場合は、
第二引数partitionに「0以下」を指定する。

返り値
 NULL:		デバイス名とパーティションが一致するボリュームのhvr_vol_device構造体がない
 非NULL:	デバイス名とパーティションが一致するボリュームのhvr_vol_device構造体のアドレス

ロック
 必須条件:	hvr_dev_registry.reg_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
struct hvr_vol_device *hvr_get_vdev_by_vol_id_and_partition(	/*P1021242*/
	char *vol_id,  /* i : 検索するボリュームのボリュームID *//*P1021242*/
	int  partition)						/*P1021242*/
{
	int			index;
	struct hvr_vol_device	*hvdev;
	int			rc;


	rc = 0;

	/* hvr_vdev_regs[]のすべての要素に対して、
	 * デバイス名とパーティション番号が一致する
	 * hvr_vol_device構造体の検索を繰り返す。
	 */
	for (index = 0; index < HVR_MAX_VOL_DEV; index++) {
		hvdev = hvr_dev_reg.hvr_vdev_regs[index];

		if (hvdev == NULL) {
			continue;
		}

/*P1021242 begin*/
		/* partition と hvdev->partition の値は、
		 * 0超ならパーティションを示し、0以下ならデバイス全体を示す。
		 * パーティションの検索（partition > 0）の場合は、
		 * 異なるパーティション番号のhvdevは対象外。
		 */
		if ((partition > 0) && (partition != hvdev->partition)) {
			continue;
		}
		/* ボリューム全体の検索(partiton<=0)の場合は、
		 * パーティションとして定義されたhvdevは対象外。
		 */
		if ((partition <= 0) && (hvdev->partition > 0)) {
			continue;
		}
/*P1021242 end*/

		/* もし、引数devnameとhvr_vol_device構造体のvol_idが
		 * 一致する場合、
		 */
		rc = strncmp(hvdev->serial_number, vol_id, HVR_MAX_VOLUME_ID);
		if (rc == 0) {
			/* hvr_vol_device構造体のアドレスを
			 * リターンする。
			 */
			return (hvdev);
		}
	}


	/* 引数のデバイス名に一致するhvr_vol_device構造体が見つからなかった
	 * こと(NULL)をリターンする。
	 */
	return (NULL);
}

/*# ********************************************************************
hvrdlが管理するhvr_vol_device構造体の中から、デバイス名が一致する
ボリュームのhvr_vol_device構造体を検索する。

返り値
 NULL:		デバイス名が一致するボリュームのhvr_vol_device構造体がない
 非NULL:	デバイス名が一致するボリュームのhvr_vol_device構造体のアドレス

ロック
 必須条件:	hvr_dev_registry.reg_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
struct hvr_vol_device *hvr_get_vdev_by_vol_devname(
	char *devname)	/* i : 検索するボリュームのデバイス名("nvmeXn1") */
{
	int			index;
	struct hvr_vol_device	*hvdev;
	int			rc;


	rc = 0;

	/* hvr_vdev_regs[]のすべての要素に対して、
	 * デバイス名が一致するhvr_vol_device構造体の検索を繰り返す。
	 */
	for (index = 0; index < HVR_MAX_VOL_DEV; index++) {
		hvdev = hvr_dev_reg.hvr_vdev_regs[index];

		if (hvdev == NULL) {
			continue;
		}

		/* もし、引数devnameとhvr_vol_device構造体のdevnameが
		 * 一致する場合、
		 */
		rc = strncmp(hvdev->devname, devname, HVR_MAX_VOLUME_DEVICENAME);
		if (rc == 0) {
			/* hvr_vol_device構造体のアドレスを
			 * リターンする。
			 */
			return (hvdev);
		}
	}


	/* 引数のデバイス名に一致するhvr_vol_device構造体が見つからなかった
	 * こと(NULL)をリターンする。
	 */
	return (NULL);
}
/*# ********************************************************************
hvrdlが管理するhvr_rpl_device構造体の中から、デバイス名が一致する
レプリケーション用擬似デバイスのhvr_rpl_device構造体を検索する。

返り値
 NULL:		デバイス名が一致するレプリケーション用擬似デバイスの
		hvr_rpl_device構造体がない
 非NULL:	デバイス名が一致するレプリケーション用擬似デバイスの
		hvr_rpl_device構造体のアドレス

ロック
 必須条件:	hvr_dev_registry.reg_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
struct hvr_rpl_device *hvr_get_rdev_by_rpl_devname(
	char *devname)	/* i : 検索するレプリケーション用擬似デバイス名
			 *     ("/dev/"を除くデバイス名)
			 */
{
	int			index;
	struct hvr_rpl_device	*hrdev;
	int			rc;


	rc = 0;

	/* hvr_rdev_regs[]のすべての要素に対して、
	 * デバイス名が一致するhvr_rpl_device構造体の検索を繰り返す。
	 */
	for (index = 0; index < HVR_MAX_RPL_DEV; index++) {
		hrdev = hvr_dev_reg.hvr_rdev_regs[index];

		if (hrdev == NULL) {
			continue;
		}

		/* もし、引数devnameとhvr_rpl_device構造体のdevnameが
		 * 一致する場合、
		 */
		rc = strncmp(hrdev->devname, devname, HVR_MAX_REPLI_DEVICENAME);
		if (rc == 0) {
			/* hvr_rpl_device構造体のアドレスを
			 * リターンする。
			 */
			return (hrdev);
		}
	}

	/* 引数のデバイス名に一致するhvr_rpl_device構造体が見つからなかった
	 * こと(NULL)をリターンする。
	 */
	return (NULL);
}

/*# ****************************************************************************
ホスト名からhvr_host構造体を求める

返り値
 NULL:     hvr_host構造体が存在しない
 NULL以外：hvr_host構造体のアドレス

ロック
 必須条件:      base_lock
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項

*******************************************************************************/
struct hvr_host *hvr_get_host_by_hostname(const char *hostname)
{
	int				i;
	struct hvr_base			*base;
	struct hvr_host			*host;

	
	base = hvr_get_hvr_base();
	
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		if (base->cluster.host[i] != NULL) {
			host = base->cluster.host[i];
			if (strncmp(host->hostname, hostname,
				     HVR_MAX_HOSTNAME) == 0) {
				return host;
			}
		}
	}
	
	return NULL;
}

/*# ****************************************************************************
ホスト名からhvr_connection構造体を求める

返り値
 NULL:     hvr_connection構造体が存在しない
 NULL以外：hvr_connection構造体のアドレス

ロック
 必須条件:      base_lock
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項

*******************************************************************************/
struct hvr_connection *hvr_get_connection_by_hostname(
			const char *hostname) /* リモートホストのホスト名 */
{
	int				i, j;
	struct hvr_base			*base;
	struct hvr_connection		*conn;
	struct hvr_host			*host;
	struct hvr_host			*r_host;	/* リモートホスト */

	base = hvr_get_hvr_base();

	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		host = base->cluster.host[i];
		if (host != NULL) {
			for (j = 0; j < HVR_MAX_CONNECTION; j++) {
				conn = host->connections[j];
				if (conn != NULL) {
					r_host = conn->r_host;
				}
				if ((r_host != NULL) 
					&& (strncmp(r_host->hostname, hostname,
					HVR_MAX_HOSTNAME) == 0)) {
					return conn;
				}
			}
		}
	}
	
	return NULL;
}

/*P1010438 begin*/
/*# ****************************************************************************
host構造体から自ホストであるかを求める

返り値
 1: 自ホストである
 0: 自ホストではない

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
  「base->self_host」を参照するがbase_lockを確保しない(不要)。
*******************************************************************************/
int hvr_host_is_self(struct hvr_host *host)
{
	int rc;
	struct hvr_base *base;


	rc = 0;
	base = hvr_get_hvr_base();
	
	if (host == &base->self_host) {
		rc = 1;
	}
	return rc;
}

/*# ****************************************************************************
2ホスト構成における自ホストからもう一方の通信先ホストへのconnectionを取得
注意: 4ホスト構成対応時はこの関数は使えない(削除をする)
      将来の削除に備え原則この関数は使用せず、他のhvr_get_connection_*を使用すること


返り値
 NULL:     該当するhvr_connection構造体が存在しない
 NULL以外：hvr_connection構造体のアドレス

ロック
 必須条件:      base_lock
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
  「base->self_host」を参照するがbase_lockを確保しない(不要)。
*******************************************************************************/
struct hvr_connection *hvr_get_connection_to_remote_2host(void)
{
	int				i;
	struct hvr_connection		*conn;
	struct hvr_host			*host;
	struct hvr_base			*base;

	base = hvr_get_hvr_base();
	host = &base->self_host;

	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		conn = host->connections[i];
		if ((conn != NULL) && (conn->r_host != host)) {
			/* 2ホスト構成での通信経路は
			 * 自分から相手、相手から自分、自分から自分の3パターンのみ。
			 * 通信先(r_host)が自分ではないconnectionは
			 * 「自分から相手」への通信経路である。しかし、これは
			 * 3ホスト以上の構成では使えないロジックである。 */
			return conn;
		}
	}
	return NULL;
}
/*P1010438 end*/

/*# ****************************************************************************
hvr_vol_device構造体からそのボリュームが接続しているホストの
hvr_connection構造体を求める

返り値
 NULL:     hvr_connection構造体が存在しない
 NULL以外：hvr_connection構造体のアドレス

ロック
 必須条件:      base_lock
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項

*******************************************************************************/
struct hvr_connection *hvr_get_connection_by_hvdev(struct hvr_vol_device *hvdev)
{
	int				j;
	struct hvr_connection		*conn;
	struct hvr_host			*host;
	struct hvr_base			*base;


	/* 以下はpri,secの2ホスト限定の場合。3ホスト以上サポート時は全面改修が必要 */
	base = hvr_get_hvr_base();
	
	if (hvdev->type == HVR_VOL_TYPE_LOCAL) {
		host = &base->self_host;
		for (j = 0; j < HVR_MAX_CONNECTION; j++) {
			conn = host->connections[j];
			if ((conn != NULL) &&
			    (conn->l_host == host)) {		/*P0000010*/
					// pr_err("conn->hostname =%s\n",conn->hostname);
				return conn;
			}
		}
	}
	
	if (hvdev->type != HVR_VOL_TYPE_LOCAL) {
		host = &base->self_host;
		for (j = 0; j < HVR_MAX_CONNECTION; j++) {
			conn = host->connections[j];
			if ((conn != NULL) &&
			    (conn->r_host != host)) {		/*P0000010*/
					// pr_err("conn->r_host->hostname =%s\n",conn->r_host->hostname);
				return conn;
			}
		}
	}
	
	return NULL;
}

/*# ****************************************************************************
通信元ホストと通信先ホストのhvr_host構造体のペアから該当する
hvr_connection構造体のアドレスを返す

返り値
 NULL: 指定された通信元と通信先ホストを示すhvr_connection構造体が存在しない
 NULL以外：hvr_connection構造体のアドレス

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項

*******************************************************************************/
struct hvr_connection *hvr_get_connection_by_hosts(
	struct hvr_host *from,
	struct hvr_host *to)
{

	int i;
	struct hvr_connection *conn;

	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		conn = from->connections[i];
		if (conn == NULL) {
			continue;
		}
		if (conn->r_host == to) {
			return conn;
		}
	}
	return NULL;
}


struct hvr_connection *hvr_get_connection_by_src_addr(
 	struct hvr_host *desthost,
 	struct sockaddr_in *srcaddr_in,		/*P1010121*/
	int protocol)				/*P1010121*/
{
	struct hvr_connection *conn;	/* 宛先ホストと送信元ホストの接続*/
	int i;
	int rc;

	rc = 0;

	/* パケット内の送信元のIPアドレスからconnection(送信-受信ペア)を特定  */
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		conn = desthost->connections[i];
		if (conn == NULL) {
			continue;
		}
/*P1010121 begin*/
		if (protocol == IPPROTO_TCP) {
			rc = memcmp(&conn->r_host->local_addr, &srcaddr_in->sin_addr, sizeof(struct in_addr));
		} else if (protocol == IPPROTO_UDP) {
			rc = memcmp(&conn->peer_addr, &srcaddr_in->sin_addr, sizeof(struct in_addr));
		} else {
			return NULL;
		}
/*P1010121 end*/
		if ( rc == 0 ) {
			return conn;
		}
	}
	return NULL;
}

/*P1010121 begin*/
int hvr_get_connection_id(struct hvr_connection *conn)
{
	struct hvr_base *base;
	struct hvr_host *self;
	int i;

	base = hvr_get_hvr_base();
	self = &base->self_host;
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		if (self->connections[i] == conn) {
			return i;
		}
	}
	return -1;
}
/*P1010121 end*/

/*# ****************************************************************************
ホスト名から仮想共有メモリのhvr_dsm_rdev_each_host構造体の配列位置を求める

返り値
 -1：見つからなかった
上記以外 : 配列位置

ロック
 必須条件:     rpl_dev_lock(readまたはwrite)
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項

*******************************************************************************/
int hvr_get_dsm_host_by_hostname(const char *hostname, int rdev_id)
{
	int				i;
	struct hvr_base			*base;
	struct hvr_dsm_rdev		*dsm_rdev;

	
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[rdev_id];
	
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (strncmp(dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[i].hostname, 
			    hostname,
			    HVR_MAX_HOSTNAME) == 0) {
			return i;
		}
	}
	
	return -1;
}

/*# ****************************************************************************
仮想共有メモリからopen済みかを判定する

返り値
 0：openされていない
-1 : open済み

ロック
 必須条件:     rpl_dev_lock(readまたはwrite)
 確保解放:      rdev_lock					*P1020840*
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項

*******************************************************************************/
int hvr_check_dsm_open_count(struct hvr_rpl_device *hrdev)
{
	int				i;
	struct hvr_base			*base;
	struct hvr_dsm_rdev		*dsm_rdev;
	unsigned long			save_irq;		/*P1020840*/

	
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[i].open_count != 0) {
			return -1;
		}
	}
	
/*P1020840 begin*/
	/* open_countが0の場合でもclose処理が完了していない可能性がある。
	 * last_closeがクリアされていなかったらopen中とみなす */
	spin_lock_irqsave(&(hrdev->hrdev_lock), save_irq);
	if (hrdev->last_close != HVR_RPL_LAST_CLOSE_OFF) {
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq);
		return -1;
	}
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), save_irq);
/*P1020840 end*/
	return 0;
}


/*# ********************************************************************
レプリケーション管理領域のキャッシュを更新する

返り値
 無し

ロック
 必須条件:	hvdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
void hvr_update_rplmng_cache(
	struct hvr_vol_device *hvdev,	/* i  : rplmngを更新するhvdev */
	struct hvr_rplmng *rplmng)	/* i  : rplmngの更新内容 */
{
	struct hvr_rplmng	*rplmng_ptr;


	/* seqnoの大きい面をキャッシュにコピーする。 */
	rplmng_ptr = rplmng;
        if (HVR_SEQNO_LEFT_LARGE(rplmng_ptr[1].state_blk.seqno,
	    rplmng_ptr[0].state_blk.seqno) != 0) {		/*P1010042*/
		rplmng_ptr++;
	}

	memcpy(hvdev->rplmng, rplmng_ptr,
	    sizeof(struct hvr_rplmng));
}


/*# *******************************************************************
hvr_rpl_device構造体配下に指定したボリュームタイプのボリュームが
存在すればrpl_idを返却する

返り値
 0以上	:	指定したボリュームタイプのボリュームのrpl_id
 -1	:	指定したボリュームタイプのボリュームなし

ロック
 必須条件:	hrdev.hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
/*P0000004 begin */
int hvr_get_hvdev_rpl_id(
	struct hvr_rpl_device *hrdev,
	enum hvr_vol_type type)
{
	int i;
	struct hvr_vol_device *hvdev;

	  for (i = 0; i < HVR_RPL_MAX_DEV; i++) {
		hvdev = hrdev->hvdevs[i];			/*P1010676*/
		if (hvdev == NULL) {
			continue;
		}

		if (hvdev->type == type) {
			return i;
		}
	}

	/*存在しない*/
	return -1;
}
/*P0000004 end */

/*# *******************************************************************
レプリケーション擬似デバイスの配下の
指定した種類のhvr_vol_device構造体のアドレスを返却する

返り値
 NULL: レプリケーション擬似デバイスに指定した種類の
       hvr_vol_device構造体が存在しない
 NULL以外：hvr_vol_device構造体のアドレス

ロック
 必須条件:	hrdev.hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
struct hvr_vol_device *hvr_get_hvdev_by_type(
	struct hvr_rpl_device *hrdev,
	enum hvr_vol_type type)
{
	int rpl_id;

	rpl_id = hvr_get_hvdev_rpl_id(hrdev, type);

	if (rpl_id != -1) {
		return hrdev->hvdevs[rpl_id];			/*P1010676*/
	} else {
		return NULL;
	}
}


/*# *******************************************************************
hvr_rpl_device構造体配下に指定したローカルボリュームの
hvr_vol_device構造体のアドレスを返却する

返り値
 NULL: 指定したローカルボリュームのhvr_vol_device構造体が存在しない
 NULL以外：hvr_vol_device構造体のアドレス

ロック
 必須条件:	hrdev.hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
struct hvr_vol_device *hvr_get_local_hvdev(
	struct hvr_rpl_device *hrdev)
{
	return hvr_get_hvdev_by_type(hrdev, HVR_VOL_TYPE_LOCAL);
}

/*# *******************************************************************
hvr_rpl_device構造体配下に指定したリモートボリュームの
hvr_vol_device構造体のアドレスを返却する

返り値
 NULL: 指定したリモートボリュームのhvr_vol_device構造体が存在しない
 NULL以外：hvr_vol_device構造体のアドレス

ロック
 必須条件:	hrdev.hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
struct hvr_vol_device *hvr_get_remote_hvdev(
	struct hvr_rpl_device *hrdev)
{
	return hvr_get_hvdev_by_type(hrdev, HVR_VOL_TYPE_REMOTE);
}



/*# ********************************************************************
自己整合性回復機能のリソースを確保する。

返り値
 0:		成功
 -ENOMEM:	メモリ不足

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
int hvr_make_dirty_resource(
	struct hvr_rpl_device *hrdev)
{
	struct hvr_dirty_areas *dareas;
	struct list_head free_dirty_list;	/* 確保したhvr_dirty_mngのリスト */
	struct list_head static_dirty_list;	/* 確保したhvr_dirty_mngのリスト */

	int rc;
	int alloc_num;

	struct hvr_t_make_dirty_resource_exit trc_data1;

	rc = 0;

	hrdev->rinfo.dirty_record_count = HVR_DIRTY_RECORD_NUM;	/*P1020786*/
	
	alloc_num = hrdev->rinfo.dirty_record_count;

	/* 引数listを初期化する。 */
	INIT_LIST_HEAD(&free_dirty_list);
	INIT_LIST_HEAD(&static_dirty_list);


	rc = hvr_alloc_dirty_resource(hrdev, alloc_num, &dareas,
		&free_dirty_list, &static_dirty_list);
	if (rc != 0) {
		/* 独自トレースの主要処理面にエラーを出力する。 */
		trc_data1.hrdev = hrdev;
		trc_data1.label = 30;
		trc_data1.rc = -ENOMEM;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_MAKE_DIRTY_RESOURCE_EXIT,
			&trc_data1, sizeof(trc_data1));
		return (-ENOMEM);
	}

	hrdev->rinfo.dirty_areas = dareas;
	
	/* リストの全要素をrinfoのリストへ移動する */
	list_splice(&free_dirty_list, &hrdev->rinfo.free_dirty_head);
	list_splice(&static_dirty_list, &hrdev->rinfo.static_dirty_head);

	return 0;
}

/*# ********************************************************************
自己整合性回復機能のリソースを確保する。

返り値
 0:		成功
 -ENOMEM:	メモリ不足

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
int hvr_alloc_dirty_resource(
	struct hvr_rpl_device *hrdev,	/* i : 自己整合性回復機能のリソースを
					 *     確保するレプリケーション擬似
					 *     デバイスのhvr_rpl_device構造体
					 */
	int alloc_num,			/* i : hvr_dirty_mng構造体を
					 *     確保する個数
					 */
	struct hvr_dirty_areas **dareas,
					/*  o: 確保したhvr_dirty_areas構造体の
					 *     アドレスを格納する領域
					 */
	struct list_head *free_list,	/*  o: 確保したhvr_dirty_mng構造体の
					 *     freeチェーンを繋ぐ領域
					 */
	struct list_head *static_list)	/*  o: 確保したhvr_dirty_mng構造体の
					 *     staticチェーンを繋ぐ領域
					 */
{
	struct hvr_t_alloc_dirty_resource_exit	trc_data1;

	struct hvr_dirty_mng		*mng;
	int				alloc_size;
	int				i;


	/* 引数listを初期化する。 */
	INIT_LIST_HEAD(free_list);
	INIT_LIST_HEAD(static_list);

	/* hvr_dirty_areas構造体を確保する */
	alloc_size = sizeof(struct hvr_dirty_areas);
	*dareas = (struct hvr_dirty_areas *)kmalloc(alloc_size, GFP_KERNEL);

	/* もし、メモリ確保が失敗の場合、 */
	if (*dareas == NULL) {
		/* 独自トレースの主要処理面にエラーを出力する。 */
		trc_data1.hrdev = hrdev;
		trc_data1.label = 10;
		trc_data1.alloc_size = alloc_size;
		trc_data1.alloc_num = 0;
		trc_data1.rc = -ENOMEM;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_ALLOC_DIRTY_RESOURCE_EXIT,
			&trc_data1, sizeof(trc_data1));
		return (-ENOMEM);
	}

	/* hvr_dirty_mng構造体チェーンを確保する */

	/* 引数alloc_numの回数だけ繰り返す。 */
	for (i = 0; i < alloc_num; i++) {
		/* hvr_dirty_mng構造体を確保する。 */
		mng = hvr_alloc_dirty_mng(hrdev);

		/* もし、確保に失敗した場合、 */
		if (mng == NULL) {
			/* 独自トレースの主要処理面にエラーを出力する。 */
			trc_data1.hrdev = hrdev;
			trc_data1.label = 20;
			trc_data1.alloc_size = 0;
			trc_data1.alloc_num = alloc_num;
			trc_data1.rc = -ENOMEM;
			hvr_global_trc(HVR_TRC_MAIN,
			    HVR_T_ALLOC_DIRTY_RESOURCE_EXIT,
			    &trc_data1, sizeof(trc_data1));

			/* hvr_dirty_areas構造体および
			 * 引数listに繋がっているhvr_dirty_mng構造体を
			 * 解放する。
			 */
			hvr_free_dirty_resource(*dareas, static_list);

			/* メモリ不足のエラーをリターンする。 */
			return (-ENOMEM);
		}

		/* 引数listにhvr_dirty_mng構造体を追加する。 */
		list_add(&mng->static_dirty_list, static_list);
		list_add(&mng->free_dirty_list, free_list);
	}

	/* hvr_dirty_areas構造体の領域を0クリアする。 */
	memset(*dareas, 0, alloc_size);

	/* 成功をリターンする。 */
	return (0);
}


/*# ********************************************************************
hvr_dirty_mng構造体を確保する

返り値
 NULL:		確保失敗
 非NULL:	確保したhvr_dirty_mng構造体のアドレス

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
struct hvr_dirty_mng *hvr_alloc_dirty_mng(
	struct hvr_rpl_device *hrdev)	/* i : hvr_dirty_mng構造体を確保する
					 *     レプリケーション擬似デバイスの
					 *     hvr_rpl_device構造体
					 */
{
	struct hvr_t_alloc_dirty_mng_exit	trc_data1;
	struct hvr_dirty_mng			*mng;
	int					alloc_size;


	/* hvr_dirty_mng構造体のメモリを確保する。 */
	alloc_size = sizeof(struct hvr_dirty_mng);
	mng = (struct hvr_dirty_mng *)kmalloc(alloc_size, GFP_KERNEL);

	/* もし、メモリ確保が失敗の場合、 */
	if (mng == NULL) {
		/* 独自トレースの主要処理面にエラーを出力する。 */
		trc_data1.hrdev = hrdev;
		trc_data1.alloc_size = alloc_size;
		trc_data1.rc = -ENOMEM;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_ALLOC_DIRTY_MNG_EXIT,
		    &trc_data1, sizeof(trc_data1));

		return (NULL);
	}

	/* hvr_dirty_mng構造体の領域を0クリアする。 */
	memset(mng, 0, alloc_size);
	INIT_LIST_HEAD(&mng->free_dirty_list);
	INIT_LIST_HEAD(&mng->static_dirty_list);
	INIT_LIST_HEAD(&mng->dirty_lba_list);
	INIT_LIST_HEAD(&mng->dirty_lru_list);
	INIT_LIST_HEAD(&mng->dirty_rcmnd_head);

	/* hvr_dirty_mng構造体アドレスをリターンする。 */
	return (mng);
}

/*# ********************************************************************
自己整合性回復機能のリソースを解放する。

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
void hvr_free_dirty_resource(
	struct hvr_dirty_areas *cache,
					/* i : 解放するhvr_dirty_area
					 *     構造体
					 */
	struct list_head *list)		/* i : 解放するhvr_dirty_mng
					 *     構造体のチェーン
					 */
//	char **copy_iobuf,		/*  i: 解放するcopy_iobufのポインタ */
//	struct list_head *static_copy_page_list)
					/*  i: 解放するhsdrvl_copy_page
					 *     構造体のチェーン
					 */
{
	struct list_head		*list_ptr;
	struct hvr_dirty_mng		*mng;


	if (cache != NULL) {
		/* 引数cacheのhvr_dirty_areas構造体を解放する。 */
		kfree(cache);
	}
	/* 引数listのhvr_dirty_mng構造体に対して、１つずつ解放を繰り返す。 */
	while (! list_empty(list)) {
		/* hvr_dirty_mng構造体をチェーンから取り出す。 */
		list_ptr = list->next;
		list_del(list_ptr);

		/* hvr_dirty_mng構造体を解放する。 */
		mng = list_entry(list_ptr, struct hvr_dirty_mng,
		    static_dirty_list);

		kfree(mng);
	}


//	/* コピー用バッファを解放する。 */
//	hvr_free_copy_iobuf(copy_iobuf, static_copy_page_list);
}

/*# ********************************************************************
hvr_diff_bitmap_info構造体を確保する。

返り値
 NULL:		確保失敗
 非NULL:	確保したhvr_diff_bitmap_info構造体のアドレス

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
struct hvr_diff_bitmap_info *hvr_alloc_diff_bitmap_info(
	struct hvr_rpl_device *hrdev)	/* i : hvr_diff_bitmap_info構造体を
					 *     確保するレプリケーション擬似
					 *     デバイスのhvr_rpl_device構造体
					 */
{
	struct hvr_t_alloc_diff_bitmap_resource_exit	trc_data1;
	struct hvr_diff_bitmap_info	*bitmap_info;
	int				alloc_size;

	/* hvr_diff_bitmap_info構造体を確保する */
	alloc_size = sizeof(struct hvr_diff_bitmap_info);
	bitmap_info = (struct hvr_diff_bitmap_info *)vmalloc(alloc_size);

	/* もし、メモリ確保が失敗の場合、 */
	if (bitmap_info == NULL) {
		/* 独自トレースの主要処理面にエラーを出力する。 */
		trc_data1.hrdev = hrdev;
		trc_data1.alloc_size = alloc_size;
		trc_data1.rc = -ENOMEM;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_ALLOC_DIFF_BITMAP_INFO_EXIT,
			&trc_data1, sizeof(trc_data1));

		return (NULL);
	}

	/* hvr_diff_bitmap_info構造体の領域を0クリアする。 */
	memset(bitmap_info, 0, alloc_size);

	/* 成功をリターンする。 */
	return (bitmap_info);
}

/*# ********************************************************************
hvr_diff_bitmap_info構造体を解放する。

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
void hvr_free_diff_bitmap_info(
	struct hvr_diff_bitmap_info *bitmap_info)
				/* i : 解放するhvr_diff_bitmap_info構造体 */
{
	/* 引数bitmap_infoのhvr_diff_bitmap_info構造体を解放する。 */
	if (bitmap_info != NULL) {
		vfree(bitmap_info);
	}

	return;
}


/*P1020786 begin */
/*# ********************************************************************
dirty_mng構造体を初期化(LRU順のキューとLBA順のキューから外し、未使用の
キューに接続する)し、hrdev上のdirtyレコード領域をクリアする

返り値
 0:		成功

ロック
 必須条件:	hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
int hvr_init_dirty_area_and_mng(				/*P1020824*/
	struct hvr_rpl_device *hrdev)			/* i  : 対象となる
							 *	hrdev構造体 
							 */
{
	struct hvr_rinfo			*rinfo;
	struct list_head		*list_next;
	struct list_head		*list_next_next;
	struct list_head		*rcmnd_list_next;
	struct list_head		*rcmnd_list_next_next;
	struct hvr_dirty_mng		*dirty_mng_ptr;
	struct hvr_rpl_cmnd		*rcmnd;


	rinfo = &hrdev->rinfo;

	/* hrdev上のdirtyレコード領域をクリアする */		/*P1020828*/
	memset(rinfo->dirty_areas, 0, sizeof(struct hvr_dirty_areas));	/*P1020828*/

	/* 使用中のdirtyレコードを管理するキューの先頭から
	 * dirty_mng構造体をはずし、未使用キューに移動する。
	 */
	list_next = rinfo->dirty_lru_head.next;

	while (list_next != &rinfo->dirty_lru_head) {
		/* LRU順につながったキューからエントリを見つける */
		list_next_next = list_next->next;
		dirty_mng_ptr = list_entry(list_next,
		    struct hvr_dirty_mng, dirty_lru_list);

		rcmnd_list_next = dirty_mng_ptr->dirty_rcmnd_head.next;

		while (rcmnd_list_next != &dirty_mng_ptr->dirty_rcmnd_head) {
			/* ditry_mng構造体に接続されたrcmndを見つける */
			rcmnd_list_next_next = rcmnd_list_next->next;
			rcmnd = list_entry(rcmnd_list_next,
			    struct hvr_rpl_cmnd, dirty_rcmnd_list);

			/* rcmndをdirty_mng構造体のキューから外す */
			list_del_init(&rcmnd->dirty_rcmnd_list);

			rcmnd_list_next = rcmnd_list_next_next;
		}

		/* エントリをLRU順キュー、LBA順キューから外す */
		list_del_init(&dirty_mng_ptr->dirty_lru_list);
		list_del_init(&dirty_mng_ptr->dirty_lba_list);

		/* 未使用のdirty_mng構造体キューに接続する */
		list_add_tail(&dirty_mng_ptr->free_dirty_list,
			&rinfo->free_dirty_head);

		list_next = list_next_next;
	}

	return (0);
}
/*P1020786 end */

/*# ********************************************************************
ビットマップの１ビットが表す単位サイズを求める。

返り値
 ビットマップの１ビットが表す単位サイズ

ロック
 必須条件:	hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 LUの論理サイズを求めるため、mirror_cfg_value.sectorsおよび
 sdev->sector_sizeを参照するため、ミラー作成時など、
 mirror_cfg_value.sectorsおよびsdev->sector_sizeに値が設定される前に、
 本関数を使用しないこと。
 hrdevを作成している時は、hrdevのロックは不要。
***********************************************************************/
unsigned long hvr_get_bit_unit_size(
	struct hvr_rpl_device *hrdev)
{


	int			i;
	unsigned long long	vol_size;
	unsigned long long	max_bit_num;
	unsigned long long	bit_size;
	unsigned long long	edit_size;
	unsigned long		unit_size;
	unsigned long		bit_unit_size;
	unsigned long long	vol_per_bit_kb;	/* bit_size計算用の変数　*//*P1021187*/
	
	i = 7;
	bit_unit_size = 0;

	vol_size = (unsigned long long)(hrdev->rdev_cfg_value.sectors
		    * queue_logical_block_size(hrdev->queue));


	max_bit_num = (unsigned long long)HVR_BITMAP_MAX_BIT_NUM;
	/* 1ビット当たりの単位サイズ(KB)を計算 */
	vol_per_bit_kb = max_bit_num * 1024;	/*P1021187*/
	bit_size = vol_size / vol_per_bit_kb;	/*P1021187*/
	unit_size = 0;

	/* LUのサイズを総ビット数で割り余りがあったら
	 * bit_sizeを切り上げる。
	 */
	if ((vol_size % vol_per_bit_kb) != 0) {	/*P1021187*/
		bit_size++;
	}

	/* bit_sizeを2のべき乗に丸める */
	while (1) {
		unit_size = 1 << i;
		edit_size = bit_size >> (i + 1);
		if (edit_size == 0) {
			if (bit_size > unit_size) {
				unit_size = 1 << (i + 1);
			}
			break;
		}
		i++;
	}

	bit_unit_size = (unit_size * 1024);

	return (bit_unit_size);

}


/*# ********************************************************************
ビットマップの有効ビット数を求める。

返り値
 ビットマップの有効ビット数

ロック
 必須条件:	hrdev_lock, rpl_dev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本関数内ではbit_all_count(不一致部位を管理する総bit数)を参照するため、
 bit_all_countの値が設定される前に本関数を使用しないこと。
 hrdevを作成している時は、hrdevのロックは不要。
***********************************************************************/
unsigned long hvr_get_bit_limit_count(
	struct hvr_rpl_device *hrdev)
{


	unsigned long		bit_all_count;
	unsigned long		bit_limit_count;
	unsigned long		thold_value;
/*P1020734 begin*/
	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	unsigned long		irq;
/*P1020734 end*/


/*P1020734 begin*/
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
/*P1020734 end*/

	bit_limit_count = 0;
	bit_all_count = hrdev->rinfo.diff_bm_info->bit_all_count;
	thold_value = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].	/*P1020734*/
		control_opt.diff_thold;				/*P1020734*/

	/* ビットマップの有効ビット数を求める。 */
	bit_limit_count = (bit_all_count * thold_value) / 100;

	if (((bit_all_count * thold_value) % 100) != 0) {
		bit_limit_count++;
	}

	return (bit_limit_count);

}

/*# ********************************************************************
ビットマップの不一致部位を記録しているビット数を求める。

返り値
 不一致部位を記録しているビット数

ロック
 必須条件:	hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本関数内ではbit_all_count(不一致部位を管理する総bit数)を参照するため、
 bit_all_countの値が設定される前に本関数を使用しないこと。
 hrdevを作成している時は、hrdevのロックは不要。
***********************************************************************/
unsigned long hvr_get_pre_use_bit_count(	/*P1021040*/
	struct hvr_rpl_device *hrdev,
	struct hvr_diff_bitmap_area *bitmap)	/* ビットマップ */
{


	int	 i;
	int	 j;
	int	 rc;
	char	 judge_byte;
	char	 all_bit_on;
	char	 all_bit_off;
	unsigned long pre_use_bit_count;
	unsigned long long bit_max_num;
	unsigned long long byte;
	unsigned long long bit;
	unsigned char *bitmap_p;

	bitmap_p = (unsigned char *)bitmap;

	all_bit_on = 0xff;
	all_bit_off = 0x00;

	i = 0;
	j = 0;
	rc = 0;
	pre_use_bit_count = 0;

	bit_max_num = hrdev->rinfo.diff_bm_info->bit_all_count;

	byte = bit_max_num / 8;
	bit = bit_max_num % 8;


	/* 有効バイト数の回数だけ繰り返す。 */	
	for (i = 0; i < byte; i++) {
		rc = memcmp((bitmap_p + i), &all_bit_off, 1);
		if (rc == 0) {
			continue;
		}
		rc = memcmp((bitmap_p + i), &all_bit_on, 1);
		if (rc != 0) {
			memcpy(&judge_byte, (bitmap_p + i), 1);
			for (j = 0; j < 8; j++) {
				if (HVR_BITMAP_BIT_IS_ON(judge_byte,j)) {
					pre_use_bit_count++;
				}
			}
		} else {
			pre_use_bit_count = pre_use_bit_count + 8;
		}
	}

	/* 有効ビット数を8で割った余りの回数だけ繰り返す。 */
	if (bit > 0) {
		memcpy(&judge_byte, (bitmap_p + byte), 1);
		for (j = 0; j < bit; j++) {
			if (HVR_BITMAP_BIT_IS_ON(judge_byte,j)) {
				pre_use_bit_count++;
			}
		}
	}

	return (pre_use_bit_count);
}

/*P1021040 begin*/
/*# *********************************************************************
指定したdirtyレコードのバッファを差分ビットマップに変換し、
「管理領域①(最新)差分bitmap」を更新する。
dirtyレコードを走査し、各レコードのLBA/長さをビットマップ単位へ変換し、
対応する差分ビットマップ領域のビットをON（不一致）に設定する。
新規にONにしたビット数を集計し、呼び出し元へ出力引数で返す。

返り値
 ０    :	変換に成功した
 0以外:	変換に失敗した

ロック
 必須条件:	無し
 確保解放:	無し
 
特記事項
 無し（new_diff_bitは出力引数で返却）
***************************************************************************/
int hvr_convert_dirty_to_diff_bitmap(
	struct hvr_dirty_record_area		*dirty_iobuf,	/* dirtyレコードのバッファ */
	struct hvr_diff_bitmap_info		*bitinfo,	/* 変換先の差分ビットマップ */
	int *new_diff_bit_out					/* 変換で新規にONにしたbit数の出力 */
)
{
	unsigned long			dirty_lba;
	unsigned long			dirty_length;
	unsigned long long		start_bit_off;
	unsigned long long		end_bit_off;
	unsigned long long		start_byte_off;
	unsigned long long		cur_byte_off;
	unsigned long long		cur_bit_off;
	unsigned int			i;
	unsigned int			j;
	int				new_diff_bit = 0;

	/*
	 * 全dirtyレコードを順に処理。
	 * 各レコードは128KB単位で管理されているため、まずブロック(512B)単位へ変換する。
	 */
	for (i = 0; i < dirty_iobuf->record_num; i++) {
		dirty_lba = 0;
		dirty_length = 0;
		/* dirtyレコード内の開始位置(lba)をブロックLBAへ変換 */
		HVR_DIRTYLBA_CONV_TO_BLKLBA(
			dirty_iobuf->dirty_record[i].lba,
			dirty_lba);
		/* dirtyレコード内の長さ(length)をブロック長へ変換 */
		HVR_DIRTYLEN_CONV_TO_BLKLEN(
			dirty_iobuf->dirty_record[i].length,
			dirty_length);
		/*
		 * 変換したブロック範囲に対応する差分ビットマップ上のビット範囲を算出。
		 * dirtyのユニットサイズ(bit_unit_size)に基づき開始/終了ビットオフセットを求める。
		 */
		start_bit_off =
			HVR_LBA_CONV_TO_BITMAP_BIT_OFFSET(
			dirty_lba,
			bitinfo->bit_unit_size);
		end_bit_off =
			HVR_LBA_CONV_TO_BITMAP_BIT_OFFSET(
			(dirty_lba + dirty_length - 1),
			bitinfo->bit_unit_size);
		/* ビットオフセットからバイト/ビット位置を初期化 */
		start_byte_off = start_bit_off / BITS_PER_BYTE;    /*P1021168*/
		cur_byte_off = start_byte_off;
		cur_bit_off = start_bit_off % BITS_PER_BYTE;    /*P1021168*/
		/*
		 * 対象ビット範囲を1bitずつ走査し、未設定(0)であればON(1)にする。
		 * 新規にONにした場合のみ集計カウンタをインクリメントする。
		 */
		for (j = start_bit_off; j <= end_bit_off; j++) {
			if (HVR_BITMAP_BIT_IS_ON(
				bitinfo->diff_master.diff_bitmap_area[cur_byte_off],
				cur_bit_off) == 0) {
				HVR_BITMAP_BIT_SET_ON(
					bitinfo->diff_master.diff_bitmap_area[cur_byte_off],
					cur_bit_off);
				new_diff_bit++;
			}
			/* 8bit(1byte)境界を跨ぐ場合はバイトを進め、ビット位置をリセット */
			if ((j + 1) % 8 == 0) {
				cur_bit_off = 0;
				cur_byte_off++;
			} else {
				/* 同一バイト内ではビット位置のみをインクリメント */
				cur_bit_off++;
			}
		}
	}
	/* 集計結果を呼び出し元へ返却 */
	if (new_diff_bit_out != NULL) {
		*new_diff_bit_out = new_diff_bit;
	}
	return 0;
}

/*# ********************************************************************
管理領域分の差分ビットマップ数を算出する

返り値
 0	正常終了							*P1021147*
 -1	異常終了							*P1021147*

ロック
 必須条件:    hrdev_lock
 確保解放:    無し
 解放確保:    無し
 確保のみ:    無し
 解放のみ:    無し

特記事項

***********************************************************************/
int hvr_rplmng_bit_count(					/*P1021147*/
	struct hvr_rpl_device *hrdev,	/* i : レプリケーション擬似デバイスの
					 *     アドレス
					 */
	unsigned long *rplmng_bit_count_ptr)	/* o : 管理領域分のビット数 */	/*P1021147*/
{
	struct hvr_rinfo *rinfo;
	struct hvr_vol_device *src_device_ptr;	/*! コピー元hvr_vol_deviceアドレス */
	struct block_device *bdev_part;		/*! 管理領域を含むパーティションのbdev */
	unsigned long long mng_size;		/*! 管理領域を含むパーティションのサイズ */
	unsigned long rplmng_bit_count;		/*P1021096*/
	struct hvr_t_rplmng_bit_count_err trc_data;		/*P1021160*/


	rinfo = &hrdev->rinfo;
	rplmng_bit_count = 0;			/*P1021096*/

	// TODO: 毎回mng_sizeを計算するのは無駄なので、疑似デバイスが作成されたときに
	// 保持しておくのが良いかもしれない。
	src_device_ptr = hvr_get_local_hvdev(hrdev);
	if (src_device_ptr == NULL) {
		trc_data.hrdev = hrdev;						/*P1021160*/
		trc_data.hvdev = src_device_ptr;				/*P1021160*/
		trc_data.line_num = __LINE__;					/*P1021160*/
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_RPLMNG_BIT_COUNT_ERR,	/*P1021160*/
			&trc_data, sizeof(trc_data));				/*P1021160*/
		return (-1);					/*P1021147*/
	}

	bdev_part = hvr_search_lowest_sector_parttion_from_bdev(src_device_ptr->bdev);
	if (bdev_part == NULL) {
		trc_data.hrdev = hrdev;						/*P1021160*/
		trc_data.hvdev = src_device_ptr;				/*P1021160*/
		trc_data.line_num = __LINE__;					/*P1021160*/
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_RPLMNG_BIT_COUNT_ERR,	/*P1021160*/
			&trc_data, sizeof(trc_data));				/*P1021160*/
		return (-1);					/*P1021147*/
	}

	mng_size = bdev_nr_sectors(bdev_part) * HVR_BLKSIZE;

	if (rinfo->diff_bm_info->bit_unit_size <= mng_size){
		/* 差分ビットマップの単位サイズが
		 * 管理領域を含むパーティションのサイズ以下の場合
		 */
		rplmng_bit_count = mng_size / rinfo->diff_bm_info->bit_unit_size;	/*P1021096*/
	}

	*rplmng_bit_count_ptr = rplmng_bit_count;	/*P1021096*//*P1021147*/
	return (0);					/*P1021147*/
}

/*# ********************************************************************
差分bitmapの差分ビット数から差分量を求め、引数のarg_ptrに設定する。

返り値
 0	正常終了
 -1     異常終了

ロック
 必須条件:	hvdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 この関数を呼び出す前に、引数bitmapに差分情報が設定されている必要がある。
 また、差分同期機能が無効な状態(bit_unit_sizeの設定値が0など)で呼び出さ
 ないこと。
 引数のhvr_vol_deviceにはpri側のhvr_vol_device構造体を指定すること。
 hvr_rpl_deviceから求めるとpri側の判別が必要になるため、直接指定するように
 している。

 ディスク全体の場合、管理領域以外が全て不一致ならレプリケーション管理
 領域分を差分量に含める。全て不一致でない場合、レプリケーション管理領域分は
 差分量に含まない。
***********************************************************************/
int hvr_get_diff_size(
	struct hvr_vol_device *hvdev	,	/* i  : 差分を求めるrdev */
	unsigned char *bitmap,		/* i  : 差分量を求める差分bitmap */
	unsigned long diff_bit,		/* i  : 差分bitmap上の不一致のビット数 */
        struct hvr_repli_sync_arg *arg_ptr)	/* o  : 差分サイズ（block数）
						 * を格納する構造体ポインタ 
						 */	/*P1021136*/
{
	struct hvr_rinfo	*rinfo_ptr;
	struct hvr_diff_bitmap_info	*bitmap_info_ptr;
	int				blksize;
	unsigned long long		diff_size;
	unsigned long long		rpl_capacity;
	unsigned long long		bit_unit_size;
	unsigned long long		bit_all_count;
	unsigned long long		fragment;
	int				last_byte;
	int				last_bit;
	unsigned long long		diff_rplmng_size;
	unsigned long long		rplmng_offset_byte;
	unsigned long			rplmng_bit_count;
	unsigned long			rplmng_size;
	int				rplmng_byte;
	int				rplmng_bit;
	int				return_code; /*P1021136*/

	struct block_device *bdev_part;	/* 管理領域を含むパーティションのbdev */
	unsigned long long start_part_blk;/*! 管理領域を含むパーティションの開始セクタ(ブロック単位) *//*P1021141*/
	unsigned long long part_sectors; /*! 管理領域を含むパーティションのセクタ数(ブロック単位) *//*P1021141*/
	unsigned long long rplmng_end_byte;	/*! 管理領域の終端位置(byte) */
	unsigned long long rplmng_partial_size;	/*! 管理領域の終端での管理領域占めるサイズ(byte) */

	struct hvr_t_get_diff_size_exit trc_data1;	/*P1021136*/

	rinfo_ptr = &(hvdev->hrdev->rinfo);
	bitmap_info_ptr = rinfo_ptr->diff_bm_info;


	blksize = hvdev->hrdev->blksize;
	rpl_capacity = hvdev->hrdev->rdev_cfg_value.sectors * blksize;
	bit_unit_size = bitmap_info_ptr->bit_unit_size;
	bit_all_count = bitmap_info_ptr->bit_all_count;

	/* 各ローカル変数の初期化 */
	rplmng_bit_count = 0;	/*P1021112*/
	diff_rplmng_size = 0;	/*P1021112*/
	diff_size = 0;	/*P1021112*/
	return_code = 0; /*P1021136*/
	

	/* 管理領域を含んでいるパーティションのblock_deviceを取得する*/
	bdev_part = hvr_search_lowest_sector_parttion_from_bdev(hvdev->bdev);
	if (bdev_part == NULL) {
/*P1021136 begin*/
		return_code = -1;
		arg_ptr->diff_size = 0;
		trc_data1.hvdev = hvdev;
		trc_data1.diff_bit = diff_bit;
		trc_data1.diff_size = arg_ptr->diff_size;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_GET_DIFF_SIZE_EXIT,
			&trc_data1, sizeof(trc_data1));
		return return_code;
/*P1021136 end*/
	}

	/* 管理領域の開始セクタ(ブロック単位) */ /*P1021141*/
	start_part_blk = bdev_part->bd_start_sect;
	/* 管理領域を含むパーティションのセクタ数(ブロック単位) */ /*P1021141*/
	part_sectors = bdev_nr_sectors(bdev_part);
	
	/* 管理領域のパーティションの開始位置をバイト数に変換 */
	rplmng_offset_byte = start_part_blk * blksize;
	/* 管理領域のサイズ 管理領域のセクタ数からバイト数に変換 */
	rplmng_size = part_sectors * blksize;

	/* 管理領域の終端位置をバイト数 */
	rplmng_end_byte	= rplmng_offset_byte + rplmng_size;


	/* ディスク全体の場合、管理領域が差分ビットマップに含まれているので、
	 * 管理領域分の差分量を差し引く。
	 */
	if (hvdev->device_type == HVR_DEVICE_TYPE_VOLUME) {	/*P1021097*/

		/* 管理領域分のビット数を算出する。 */
		if (hvr_rplmng_bit_count(hvdev->hrdev, &rplmng_bit_count) != 0) {	/*P1021147*/
			return_code = -1;						/*P1021147*/
			arg_ptr->diff_size = 0;						/*P1021147*/
			trc_data1.hvdev = hvdev;					/*P1021147*/
			trc_data1.diff_bit = diff_bit;					/*P1021147*/
			trc_data1.diff_size = arg_ptr->diff_size;			/*P1021147*/
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_GET_DIFF_SIZE_EXIT,		/*P1021147*/
				&trc_data1, sizeof(trc_data1));				/*P1021147*/
			return return_code;						/*P1021147*/
		}									/*P1021147*/
		if (bit_all_count <= (diff_bit + rplmng_bit_count)) {
			/* 管理領域以外が全面不一致の場合は、
			 * レプリケーション用擬似デバイスの容量を返す。
			 */

			return_code = 0;						/*P1021159*/
			arg_ptr->diff_size = hvdev->hrdev->rdev_cfg_value.sectors;	/*P1021159*/
			trc_data1.hvdev = hvdev;					/*P1021159*/
			trc_data1.diff_bit = diff_bit;					/*P1021159*/
			trc_data1.diff_size = arg_ptr->diff_size;			/*P1021159*/
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_GET_DIFF_SIZE_EXIT,		/*P1021159*/
				&trc_data1, sizeof(trc_data1));				/*P1021159*/
			return return_code;						/*P1021159*/

		} else {
			/* 管理領域以外が全面不一致以外の場合は、
			 * 管理領域は差分量に含めない。
			 *			 
			 * 差分1ビットで管理している領域中に
			 * ユーザデータと管理領域が混在し、且つ、
			 * ユーザデータ部分に差分がある場合は、
			 * 管理領域部分も含めて差分とカウントされ
			 * ているため差分量より管理領域分を差し引く
			 * 必要がある。
			 */

			 /* 管理領域が差分ビットのユニットサイズより小さい場合
			  * 管理領域が入っているビットを求め、ビットが立っていた
			  * 場合、管理領域分を差し引く。
			  */
			if (bit_unit_size > rplmng_size) {
				/* 差分bitmap上の管理領域位置を求める。 */
				rplmng_byte =
				    (rplmng_offset_byte / bit_unit_size) / BITS_PER_BYTE;    /*P1021168*/
				rplmng_bit  =
				    (rplmng_offset_byte / bit_unit_size) % BITS_PER_BYTE;    /*P1021168*/

				/* 管理領域に対する差分ビットが
				 * 差分ありの場合、差し引き用
				 * 管理領域サイズを設定する。
				 */
				if (HVR_BITMAP_BIT_IS_ON(
				    bitmap[rplmng_byte], rplmng_bit) != 0) {
					diff_rplmng_size = rplmng_size
							/ blksize;
				}
			/* 管理領域の方が大きい場合は終端の個所のみチェックする。
			 * 終端にユーザデータと管理領域が混在している場合は、
			 * 終端の個所の差分を差し引く。
			 */
			} else { /*P1021162*/
				/* 境界ビット（終端）の処理 */
				rplmng_byte = 
					(rplmng_end_byte / bit_unit_size) / BITS_PER_BYTE;    /*P1021168*/
				rplmng_bit  = 
					(rplmng_end_byte / bit_unit_size) % BITS_PER_BYTE;    /*P1021168*/
				if (HVR_BITMAP_BIT_IS_ON(bitmap[rplmng_byte], rplmng_bit) != 0) {
					/* 境界ビット（終端）の管理領域サイズ
					 * 1ビットにおける管理領域のサイズを求める
					 */
					rplmng_partial_size = rplmng_end_byte % bit_unit_size;
					if (rplmng_partial_size == 0) {
						/* このビットは管理領域終端がビット境界にある
						 * ため、管理領域が含まれないビットなのでサイズを
						 * 0とする
						 */
						diff_rplmng_size = 0;
					} else {
						/* このビットには管理領域とユーザーデータが混在 
						 * しているため、管理領域分を差し引く
						 * 余り部分のサイズ(byte)を求める。	
						 */
						diff_rplmng_size = rplmng_partial_size / blksize;
					}
				}

			}
		}
	}

	/* レプリケーション用擬似デバイスの終端を考慮しない場合の差分量(block)を求める。 */
	diff_size = (diff_bit * bit_unit_size / blksize)
		  - diff_rplmng_size;

	/* レプリケーション用擬似デバイスの容量が差分bitmapの単位サイズの倍数でない場合、 */
	if ((rpl_capacity % bit_unit_size) > 0) {

		/* 差分bitmap上のレプリケーション用擬似デバイスの終端の位置を求める。 */
		last_byte = (bit_all_count - 1) / BITS_PER_BYTE;    /*P1021168*/
		last_bit  = (bit_all_count - 1) % BITS_PER_BYTE;    /*P1021168*/

		/* レプリケーション用擬似デバイスの終端部分に差分がある場合、 */
		if (HVR_BITMAP_BIT_IS_ON(
		    bitmap[last_byte], last_bit) != 0) {
			/* 差分bitmapの単位サイズに満たないhvrd終端の
			 * 半端部分のサイズ(byte)を求める。
			 */
			fragment = rpl_capacity % bit_unit_size;

			/* 半端部分の足しすぎを差分量から差し引く。 */
			diff_size -= (bit_unit_size - fragment)/blksize;
		}
	}
/*P1021136 begin*/
	arg_ptr->diff_size = diff_size;
	trc_data1.hvdev = hvdev;
	trc_data1.diff_bit = diff_bit;
	trc_data1.diff_size = arg_ptr->diff_size;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_GET_DIFF_SIZE_EXIT,
		&trc_data1, sizeof(trc_data1));
	/*正常時は初期の戻り値の0を返す*/
	return return_code;
/*P1021136 end*/
}
/*P1021040 end*/

/*# ********************************************************************
シーケンス番号の新旧を比較する（ラップアラウンド対応）

返り値
 正の整数:	leftの方が新しいシーケンス番号である
 0:		leftとrightは同じシーケンス番号である
 負の整数:	leftの方が古いシーケンス番号である

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
int hvr_ioseq_compare(unsigned int left, unsigned int right)
{
	unsigned int diff;
	if (left > right) {
		diff = left - right;
		if (diff > HVR_SEQ_CMP_WRAP_UINT_TH) {
			return -1;
		} 
		return 1;
	} else {
		diff = right - left;
		if (diff > HVR_SEQ_CMP_WRAP_UINT_TH) {
			return 1;
		} else if (diff == 0) {
			return 0;
		}
		return -1;
	}
}

/*# ********************************************************************
引数で指定されたrcmndのシーケンス番号の新旧を比較する

返り値
 なし

ロック
 必須条件:	rcmnd->cmnd_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
***********************************************************************/
int hvr_ioseq_compare_list(struct list_head *left, struct list_head *right)
{
	struct hvr_rpl_cmnd *l;
	struct hvr_rpl_cmnd *r;

	l = list_entry(left, struct hvr_rpl_cmnd, entry);
	r = list_entry(right, struct hvr_rpl_cmnd, entry);

	return hvr_ioseq_compare(l->ioseq, r->ioseq);
}


/*# ********************************************************************
リストへ要素を昇順にソートされた順番で挿入する

返り値
 なし

ロック
 必須条件:	第1引数の要素を保護するロック
		第2引数のリストを保護するロック
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
第3引数で指定する比較関数の戻り値は必ず以下の仕様にすること
　a. 第1引数が第2引数よりも小さい場合は負の値
　b. 第1引数が第2引数と同じ場合は0
　c. 第1引数が第2引数よりも大きい場合は正の値
***********************************************************************/
void hvr_list_add_sorted(
	struct list_head *new,	/* 挿入対象のリスト要素 */
	struct list_head *head,	/* 挿入先リスト
     				 * リストは昇順にソート済み
     				 * でなければならない */
	hvr_compare_fn cmp_fn) /* リストの比較関数 */
{
	struct list_head *list_it;	/* 現在参照している要素 */

	/* リストの先頭要素を取りだす */
	list_it = head->next;

	/* 末尾の要素との比較が完了するまでループする */
	while (list_it != head) {
		/* newの方が小さい場合、list_itの前に入れる */
		if (cmp_fn(new, list_it) < 0){
			list_add_tail(new, list_it);
			return;
		}
		/* リストの次の要素を取得する。
		 * list_itがリスト末尾の要素であった場合は、
		 * list_itの値はheadになる */
		list_it = list_it->next;
	}

	/* 挿入しようとしている要素より大きい要素はリスト内に存在しないため、
	 * リストの末尾に挿入する */
	list_add_tail(new, head);
}


/*# ********************************************************************
OSのハングタスク警告を回避しつつ、IO処理完了等の長時間の待機をするための関数

返り値
 なし

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 wait_for_completion(シグナル割り込み不許可で待機)を使用すると、
 長時間の待機の発生でOSのハングタスク警告(RHEL8:デフォルト120[s])となる。
 長時間の待機(目安60[s]超)が発生することに妥当性(例えばIO処理完待ち等)があり、
 かつシグナルによる割り込みでの待機中断も許容ができない処理でのみ
 本関数にて警告を回避する。
 その他は、wait_for_completionや
 wait_for_completion_interruptibleなどを使用すること
 (本関数を乱用して、妥当なOSの警告を無理に回避しないこと)
***********************************************************************/
void hvr_wait_for_completion(
	struct completion *event)	/* i : ウェイト対象のイベント */
{
	int	rc;
	/* イベントが完了するまで待つ
	 */
	while (1) {
		rc = wait_for_completion_interruptible(event);
		
		if (rc == 0) {
			break;
		}
	}
}
/*P1020732 begin*/
/*# ****************************************************************************
hvdev構造体アドレスからsecondary側のhvr_host構造体を求める

返り値
 NULL:     hvr_host構造体が存在しない
 NULL以外：hvr_host構造体のアドレス

ロック
 必須条件:      無し
 確保解放:      base_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項

*******************************************************************************/
struct hvr_host *hvr_get_sec_host(
	struct hvr_vol_device *hvdev,	/* i : secのhvr_vol_device構造体
					 *     アドレス
					 */
	enum hvr_vol_type type)
{
	int			i;
	unsigned long		irq;
	struct hvr_host		*host;
	struct hvr_base		*base;
	
	
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
	
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		if (base->cluster.host[i] != NULL) {
			host = base->cluster.host[i];
			/* priから呼び出された場合
			 * 実行ホストと異なるホスト名=secのホスト名
			 */
			if (type == HVR_VOL_TYPE_REMOTE) {
				if (strncmp(host->hostname, 
					    base->self_host.hostname,
					    HVR_MAX_HOSTNAME) != 0) {
					
					spin_unlock_irqrestore(&base->base_lock, irq);
					return host;
				}
			} else {
			/* secから呼び出された場合
			 * 実行ホストと同じホスト名=secのホスト名
			 */
				if (strncmp(host->hostname, 
					    base->self_host.hostname,
					    HVR_MAX_HOSTNAME) == 0) {
					
					spin_unlock_irqrestore(&base->base_lock, irq);
					return host;
				}
			}
		}
	}
	
	/* 見つからなかった場合はNULLを返す */
	spin_unlock_irqrestore(&base->base_lock, irq);
	return NULL;
}


/*# *******************************************************************
共有メモリのsecondary側のactivityをonline-disableに変更する

返り値
 0    ：成功
 0以外：失敗

ロック
 必須条件:	無し
 確保解放:	rpl_dev_lock、hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

**********************************************************************/
int hvr_sec_ioerr_activity_disable(
	struct hvr_rpl_device *hrdev,	/* i : secのactivityをonline-disableに
					 *     切り替えるhvr_rpl_device構造体
					 *     アドレス 
					 */
	enum hvr_vol_type type)
{
	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_vol_device	*vdev;
	struct hvr_host		*sec_host;
	unsigned long		irq_rdev;
	int			rc;
	int			dsm_host_id;
	struct hvr_t_ioerr_activity_disable trc_data1;
	
	
	/* rpl_dev_lock(write) */
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];

	/* ロック確保に失敗した場合、共有メモリを切り離し
	 * 自ホストのグローバル面だけを排他する
	 * 必ず成功するため、返り値は参照不要
	 */
	hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, 0);
	spin_lock_irqsave(&hrdev->hrdev_lock, irq_rdev);
	
	/* secのhvdev構造体を取得する */
	vdev = hvr_get_hvdev_by_type(hrdev, type);
	if (vdev == NULL) {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		
		trc_data1.label = 10;
		goto err;
	}
	
	/* sec側のhost構造体を特定する */
	sec_host = hvr_get_sec_host(vdev, type);
	if (sec_host == NULL) {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		
		trc_data1.label = 20;
		goto err;
	}
	
	/* sec側のホスト名を特定する */
	if (sec_host->hostname[0] == '\0') {		/*P1020761*/
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		
		trc_data1.label = 30;
		goto err;
	}
	
	/* secのホスト名に対応するdsm_host_idを求める */
	dsm_host_id = hvr_get_dsm_host_by_hostname(sec_host->hostname, hrdev->id);
	if (dsm_host_id == -1) {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		
		trc_data1.label = 40;
		goto err;
	}
	
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/
	
	/* secのactivityをon-disに変更する */
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rdev_each_host[dsm_host_id].activity
		= HVR_RPL_ACT_ONLINE_DISABLE;
	
	/* 共有メモリを更新する */
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		
		trc_data1.label = 50;
		goto err;
	}
	
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq_rdev);
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
	
	trc_data1.hrdev = hrdev;
	trc_data1.label = 100;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_IOERR_ACTIVITY_DISABLE,
		&trc_data1, sizeof(trc_data1));
	
	return 0;

err:
	trc_data1.hrdev = hrdev;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_IOERR_ACTIVITY_DISABLE,
		&trc_data1, sizeof(trc_data1));
	
	return -1;

}
/*P1020732 end*/
/*P1020945 begin*/
/*# ****************************************************************************
相手ホストが切り離されていた場合に				*P1020946*
hvdev構造体内に持つメモリ上の管理領域の情報を回復するため、	*P1020946*
退避領域を2ボリューム分確保する。				*P1020946*

返り値
 ポインタ:確保成功
 NULL:確保失敗

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
struct hvr_rplmng *hvr_alloc_save_rplmng()
{
	struct hvr_rplmng *rplmng;
	
	rplmng = NULL;
	rplmng = kmalloc(sizeof(struct hvr_rplmng) * HVR_RPL_MAX_DEV, GFP_KERNEL);
	
	return(rplmng);
}

/*# ****************************************************************************
相手ホストが切り離された場合のために、				*P1020946*
hvdev構造体内に持つメモリ上の管理領域のキャッシュ情報を		*P1020946*
事前に保存領域に退避する。					*P1020946*


返り値
 無し
 
ロック
 必須条件:	無し
 確保解放:	hvdev_lock, 
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
void hvr_save_rplmng_from_hvdev(
	struct	hvr_rplmng	*save_rpl_mng,	/* 保存先のrplmngのポインタ *//*P1020946*/
	struct	hvr_vol_device	*hvdev_ptr)	/* 保存対象のhvdev構造体のポインタ *//*P1020946*/
{
	unsigned long irq;
	
	/* メモリ上の管理領域の情報を保存する */
	if (hvdev_ptr != NULL) {
		spin_lock_irqsave(&hvdev_ptr->hvdev_lock, irq);		/*P1020912*/
		if (hvdev_ptr->rplmng != NULL) {
			memcpy(save_rpl_mng,
				hvdev_ptr->rplmng, 
				sizeof(struct hvr_rplmng));
		}
		spin_unlock_irqrestore(&hvdev_ptr->hvdev_lock, irq);	/*P1020912*/
	}
	return;
}

/*# ****************************************************************************
相手ホストが切り離された場合に状態を回復できるようにするため、	*P1020946*
対象のdsmのタイプ(cluster or rdev)とrdev_idを保存領域に記憶する。*P1020946*

返り値
 無し
 
ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
void hvr_save_dsm_block(
	int			dsm_type,	/* 保存対象のdsmのタイプ cluster or rdev *//*P1020946*/
	int			rdev_id,	/* 保存対象のdsmのrdev_id。保存するdsmの *P1020946*
						 * タイプがclusterの場合は0固定
						 */
	struct hvr_save_block	*save_block)	/* 保存対象を格納する構造体のポインタ *//*P1020946*/
{
	save_block->dsm_type = dsm_type;
	save_block->rdev_id = rdev_id;

	return;

}
/*P1020945 end*/

/*P1021245 begin*/
/*# ****************************************************************************
NVMe Controller Reset用sysfsインタフェースのフルパスを取得する

返り値
 0: 成功
 -ENOMEM: 失敗(メモリまたはバッファ領域不足)
 -EINVAL: 失敗(Host Bridgeが存在しない)
 -ENODEV: 失敗(NVMeクラスまたはNVMe Controllerが存在しない)
 
ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
int hvr_get_nvme_controller_reset_sysfs_path(
	struct pci_dev *pdev,		/* NVMe Controllerの
					 * 物理PCIデバイスのpci_dev */
	struct device *ctrl_dev,	/* NVMe Controllerの論理デバイスのdevice */
	char *buf,			/* NVMe Controllerのリセット用sysfsのパスの
					 *  格納用バッファ*/
	size_t buf_size)		/* NVMe Controllerのリセット用sysfsのパスの
					 * 格納用バッファの大きさ*/
{
	struct pci_bus *bus;		/* 現在参照しているPCIバス */

	char *pci_path;			/* NVMe ControllerへのPCIパス */
	char devname_buf[HVR_PCI_NAME_LEN];	/* 走査中のバスのPCI BDF名または
						 * Host Bridge名の格納用一時バッファ */
	char *path_tmp_buf;		/* PCIパス組み立て用の一時バッファ */
	const char *class_name;		/* PCIデバイスのクラス名("nvme") */
	const char *controller_name;	/* NVMe Controllerの名前("nvmeX")*/

	int len;
	int rc;

	struct hvr_t_get_nvme_controller_reset_sysfs_path trc_data1;

	rc = 0;
	len = 0;

	class_name = NULL;
	controller_name = NULL;

	memset(trc_data1.path, 0, 128);		/* (途中の場合含め)組み立てたsysfsパスの
						 * 先頭128文字 */
	trc_data1.label = 0;

	pci_path = kzalloc(PATH_MAX, GFP_KERNEL);
	if (pci_path == NULL) {
		trc_data1.label = 10;
		rc = -ENOMEM;
		goto out_exit;
	}
	path_tmp_buf = kzalloc(PATH_MAX, GFP_KERNEL);
	if (path_tmp_buf == NULL) {
		trc_data1.label = 20;
		rc = -ENOMEM;
		goto out_free_pci_path;
	}

	/* NVMe ControllerのPCI BDFを追加する */
	strscpy(pci_path, pci_name(pdev), PATH_MAX);

	/* PCIの階層において葉であるNVMe Controllerから根へ辿りながら
	 * NVMe Controllerの物理PCIデバイスまでのパスを組みたてる */
	/* PCIデバイスが接続されているバスを取得 */
	bus = pdev->bus;
	while (bus != NULL) {
		memset(devname_buf, 0, HVR_PCI_NAME_LEN);
		memset(path_tmp_buf, 0, PATH_MAX);

		/* busがRoot Busであるかを判定する */
		if (bus->self != NULL) {
			/* busはRoot Busではない(PCI to PCI Bridgeに接続されている) */
			/* PCI BDF名を取得*/
			snprintf(devname_buf, sizeof(devname_buf), "%s/", pci_name(bus->self));
		} else {
			/* busはRoot Busである */
			if (bus->bridge != NULL) {
				/* Host Bridgeの仮想デバイスの名前を取得 */
				snprintf(devname_buf, sizeof(devname_buf), "%s/", dev_name(bus->bridge));
			} else {
				/* Host Bridgeが存在しないのは通常あり得ないためエラーにする */
				trc_data1.label = 30;
				snprintf(trc_data1.path, 128, "%s", pci_path);
				rc = -EINVAL;
				goto out_free_all;
			}
		}

		/* 今回のループで取得したPCI BDF名または
		 * Host Bridgeの仮想デバイスの名前をパスの先頭に追加する */
		snprintf(path_tmp_buf, PATH_MAX, "%s%s", devname_buf, pci_path);
		/* PCIパスをコピーする */
		strscpy(pci_path, path_tmp_buf, PATH_MAX);

		bus = bus->parent;
	}

	/* クラス名("nvme")を取得 */
	if ((ctrl_dev->class != NULL) && (ctrl_dev->class->name != NULL)) {
		class_name = ctrl_dev->class->name;
	} else {
		trc_data1.label = 40;
		snprintf(trc_data1.path, 128, "%s", pci_path);
		rc = -ENODEV;
		goto out_free_all;
	}

	/* コントローラ名("nvmeX")を取得 */
	controller_name = dev_name(ctrl_dev);
	if (controller_name == NULL) {
		trc_data1.label = 50;
		snprintf(trc_data1.path, 128, "%s", pci_path);
		rc = -ENODEV;
		goto out_free_all;
	}

	/* Controller Reset用sysfsインタフェースのフルパスの組み立て */
	len = snprintf(buf, buf_size, "/sys/devices/%s/%s/%s/reset_controller", pci_path, class_name, controller_name);
	/* 組み立てようとしたフルパスの長さがバッファに収まったかを判定する */
	if (len >= buf_size) {
		trc_data1.label = 60;
		snprintf(trc_data1.path, 128, "%s", pci_path);
		rc = -ENOMEM;
		goto out_free_all;
	}

	/* 関数は成功で確定 */
	rc = 0;

	trc_data1.label = 100;
	snprintf(trc_data1.path, 128, "%s", pci_path);

out_free_all:
	kfree(path_tmp_buf);
out_free_pci_path:
	kfree(pci_path);
out_exit:
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_GET_NVME_CONTROLLER_RESET_SYSFS_PATH,
		&trc_data1, sizeof(trc_data1));
	return rc;
}


/*# ****************************************************************************
NVMeのNamespaceのデバイス(/dev/nvmeXnY)またはそのパーティションのデバイス(/dev/nvmeXnYpZ)の
block_device構造体から、NVMe Controllerのdevice構造体を取得する。


返り値
 NULL以外: NVMe Controllerの論理デバイスのdevice構造体のアドレス
 NULL: 失敗
 
ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
struct device *hvr_nvme_bdev_to_ctrl_dev(
	struct block_device *bdev)	/* NVMeデバイスのNamespaceまたはその
					 * パーティションのblock_device構造体*/
{
	struct gendisk *gd;		/* NVMe Namespaceのgendisk */
	struct device *ns_dev;		/* NVMe Namespaceのdevice */
	struct device *ctrl_dev;	/* NVMe Controllerの論理デバイスのdevice */
	struct pci_dev *pdev;		/* NVMe Controllerの
					 * 物理PCIデバイスのpci_dev */

	struct hvr_t_nvme_bdev_to_ctrl_dev trc_data1;

	trc_data1.label = 0;
	trc_data1.gd = NULL;
	trc_data1.nsdev = NULL;
	trc_data1.ctrldev = NULL;

	/* NVMe Namespaceのgendiskを取得*/
	gd = bdev->bd_disk;
	if (gd == NULL) {
		trc_data1.label = 10;
		goto err;
	}
	trc_data1.gd = (char *)gd;
	
	/* NVMe Namespaceのdevice構造体を取得 */
	ns_dev = disk_to_dev(bdev->bd_disk);
	if (ns_dev == NULL) {
		trc_data1.label = 20;
		goto err;
	}
	trc_data1.nsdev = (char *)ns_dev;
	
	/* NVMe Controller(論理デバイス)のdevice構造体を取得 */
	ctrl_dev = ns_dev->parent;
	/* ctrl_devがPCIデバイスのNVMe Controllerであるかを判定する */
	if (ctrl_dev == NULL) {
		/* ns_devの親が存在しない場合はNVMeデバイスではない */
		trc_data1.label = 30;
		goto err;
	}
	trc_data1.ctrldev = (char *)ctrl_dev;
	
	/* 以下関数でpdevが取得できる場合は、
	 * ctrl_devはPCIデバイスのNVMe Controllerである */
	pdev = hvr_nvme_ctrl_dev_to_pci_dev(ctrl_dev);
	if (pdev == NULL) {
		trc_data1.label = 40;
		goto err;
	}

	trc_data1.label = 100;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_NVME_BDEV_TO_CTRL_DEV,
		&trc_data1, sizeof(trc_data1));

	return ctrl_dev;

err:
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_NVME_BDEV_TO_CTRL_DEV,
		&trc_data1, sizeof(trc_data1));

	return NULL;

}

/*# ****************************************************************************
PCIe接続のNVMe Controllerのdevice構造体からNVMe Controllerのpci_dev構造体を取得する。

返り値
 NULL:     NVMe Controllerのpci_dev構造体の取得に失敗
 NULL以外: NVMe Controllerのpci_dev構造体のアドレス
 
ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
struct pci_dev *hvr_nvme_ctrl_dev_to_pci_dev(
	struct device *ctrl_dev)	/* NVMe Controllerの論理デバイスのdevice */
{
	struct device *pci_dev_device;	/* NVMe Controllerの
					 * 物理PCIデバイスのdevice */
	struct pci_dev *pdev;		/* NVMe Controllerの
					 * 物理PCIデバイスのpci_dev */

	struct hvr_t_nvme_ctrl_dev_to_pci_dev trc_data1;

	trc_data1.dev = NULL;
	trc_data1.bus = NULL;
	trc_data1.pdev = NULL;
	trc_data1.pdev_class = 0;
	trc_data1.label = 0;

	/* NVMe Controllerの論理デバイスから物理PCIデバイスを取得*/
	pci_dev_device = ctrl_dev->parent;
	/* 取得したデバイスが物理PCIのNVMe Controllerであるかを判定する */
	if (pci_dev_device == NULL) {
		/* 親が取得できていない場合はNVMe Controllerではない */
		trc_data1.label = 10;
		goto err;
	}
	trc_data1.dev = (char *)pci_dev_device;
	trc_data1.bus = (char *)pci_dev_device->bus;

	if (pci_dev_device->bus != &pci_bus_type){
		/* PCIデバイスではない */
		trc_data1.label = 20;
		goto err;
	}

	pdev = to_pci_dev(pci_dev_device);
	if (pdev == NULL) {
		/* pci_dev構造体のアドレスの取得に失敗 */
		trc_data1.label = 30;
		goto err;
	}
	trc_data1.pdev = (char *)pdev;
	trc_data1.pdev_class = pdev->class;

	if (pdev->class != PCI_CLASS_STORAGE_EXPRESS) {
		/* PCIデバイスがNVMe Controllerではない*/
		trc_data1.label = 40;
		goto err;
	}

	trc_data1.label = 100;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_NVME_CTRL_DEV_TO_PCI_DEV,
		&trc_data1, sizeof(trc_data1));

	return pdev;
	
err:
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_NVME_CTRL_DEV_TO_PCI_DEV,
		&trc_data1, sizeof(trc_data1));

	return NULL;
}



/*# ****************************************************************************
sysfsのインタフェースでNVMe Controller Resetを実行する

返り値
 0:	リセットに成功
 0以外:	リセットに失敗
 
ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
int hvr_execute_nvme_sysfs_ctrlreset(
	char *sysfspath)		/* NVMe Controller Resetを実行したいControllerの
					 * sysfsのreset_controllerまでのフルパス */
{
	struct subprocess_info *info;
	char *argv[4];			/* 実行するコマンドの引数 */
	int no_exec;			/* call_usermodehelper_exec()実行不可判定フラグ*/
	int ret;

	char *envp[1];

	char cmd[512];
	struct hvr_t_execute_nvme_sysfs_ctrlreset trc_data1;


	snprintf(cmd, sizeof(cmd), "echo 1 > %s", sysfspath);

	no_exec = 0;

	argv[0] = "/bin/sh";
	argv[1] = "-c";
	argv[2] = cmd;
	argv[3] = NULL;

	envp[0] = NULL;

	/* ユーザー空間でのプログラム実行に必要な構造体を確保する */
	info = call_usermodehelper_setup(argv[0], argv, envp, GFP_KERNEL, NULL, NULL, NULL);
	if (info == NULL) {
		trc_data1.label = 20;
		ret = -ENOMEM;
		goto out;
	}

	/* call_usermodehelper_exec()で任意のパスが実行可能であるかを判定する */
	ret = strncmp(info->path ,argv[0], strlen(argv[0]));
	if (ret != 0) {
		/* カーネルコンフィグCONFIG_STATIC_USERMODEHELPER_PATHが有効化されているため
		 * call_usermodehelper_exec()で任意のパスの実行不可
		 * なお、subprocess_infoのメモリを解放させるためこのケースでも
		 * call_usermodehelper_exec()を呼び出す */
		no_exec = 1;
	}

	/* ユーザー空間でNVMe Controllerのreset用sysfsへ書き込み、リセットが完了するまで待つ */
	ret = call_usermodehelper_exec(info, UMH_WAIT_PROC);
	if (ret != 0) {
		trc_data1.label = 30;
		goto out;
	}

	/* 任意のパスが実行不可な場合はcall_usermodehelper_exec()の
	 * 戻り値にかかわらずエラーとする */
	if (no_exec != 0) {
		trc_data1.label = 40;
		ret = -EBUSY;
		goto out;
	}
	
	trc_data1.label = 100;

out:
	snprintf(trc_data1.sysfspath, 128, "%s", sysfspath);
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_EXECUTE_NVME_SYSFS_CTRLRESET,
		&trc_data1, sizeof(trc_data1));
	return ret;
}


/*# ****************************************************************************
Controller Reset発行対象に対しリセットを発行する

返り値
 無し
 
ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
void hvr_nvme_ctrl_reset_work(
	struct work_struct *work)
{
	struct hvr_nvme_device *hndev;
	int rc;
	struct hvr_t_reset_nvme_ctrl trc_data1;


	hndev = container_of(work, struct hvr_nvme_device, perform_reset_work);

	trc_data1.label = 0;
	trc_data1.hndev = NULL;

	/* sysfsインタフェースでリセットを実行し、完了まで待機する */
	rc = hvr_execute_nvme_sysfs_ctrlreset(hndev->sysfspath);
	trc_data1.rc = rc;

	trc_data1.label = 100;
	trc_data1.hndev = (char *)hndev;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_RESET_NVME_CTRL,
		&trc_data1, sizeof(trc_data1));

	/* リセット完了までrequestの確保を待機していたIOの
	 * IO発行処理(もしくはリトライ処理)を再開する */
	complete_all(&hndev->reset_comp_wait);
}

/*# ****************************************************************************
リセット(NVMe Controller Reset)が可能になるまで待機してから
リセットを発行する関数

返り値
 無し
 
ロック
 必須条件:	無し
 確保解放:	hndev->hndev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
void hvr_prepare_and_queue_nvme_ctrl_reset_work(
	struct work_struct *work)
{
	struct hvr_nvme_device *hndev;
	int allocated;
	int inprogress_cgp_io;
	int i;
	unsigned long irq;
	struct hvr_base *base;

	struct hvr_t_prepare_and_queue_nvme_ctrl_reset_work trc_data1;


	base = hvr_get_hvr_base();
	hndev = container_of(work, struct hvr_nvme_device, prepare_reset_work);

	trc_data1.hndev = (char *)hndev;

	spin_lock_irqsave(&hndev->hndev_lock, irq);
	/* NVMeボリューム内のdisable要求を受けた擬似デバイスに
	 * 処理中IOが無い場合はリセットせずに完了する
	 */
	inprogress_cgp_io = 0;
	for (i = 0; i < HVR_MAX_PART_PER_DEV; i++) {
		if (hndev->hrdevs[i] != NULL) {
			spin_lock(&hndev->hrdevs[i]->hrdev_lock);
			if (hndev->disable_req_cgpid == hndev->hrdevs[i]->cgpid) {
				inprogress_cgp_io += hndev->hrdevs[i]->p_inprogress_io;
			}
			spin_unlock(&hndev->hrdevs[i]->hrdev_lock);
		}
	}
	if (inprogress_cgp_io <= 0) {
		hndev->disable_req_cgpid = 0;
		for (i = 0; i < HVR_MAX_PART_PER_DEV; i++) {
			if (hndev->hrdevs[i] != NULL) {
				spin_lock(&hndev->hrdevs[i]->hrdev_lock);
				hndev->hrdevs[i]->in_force_reset = 0;
				spin_unlock(&hndev->hrdevs[i]->hrdev_lock);
			}
		}
		/* 擬似デバイスIOが全く発行されていない状態で制御グループの
		 * disableを受けた場合、一時的にin_force_resetがセットされることで
		 * IOがリセット完了待ち状態になってしまう場合がある。
		 * このため、リセットは発行しないが、IOを再開させるため
		 * リセット完了を通知する */
		complete_all(&hndev->reset_comp_wait);
		spin_unlock_irqrestore(&hndev->hndev_lock, irq);
		return;
	}
	spin_unlock_irqrestore(&hndev->hndev_lock, irq);


	/* NVMeボリューム内に確保済みだがまだEBSのrequest queueに
	 * 発行していないrequestが無ければリセットが発行可能である
	 */
	allocated = 0;
	for (i = 0; i < HVR_MAX_PART_PER_DEV; i++) {
		if (hndev->hrdevs[i] != NULL) {
			spin_lock_irqsave(&hndev->hrdevs[i]->hrdev_lock, irq);
			allocated += hndev->hrdevs[i]->p_localreq_allocated;
			spin_unlock_irqrestore(&hndev->hrdevs[i]->hrdev_lock, irq);
		}
	}
	while (allocated != 0) {
		/* requestを確保したがrequest queueに投入されていない
		 * requestが存在するためリセット発行不可
		 * 全てのrequestがrequest queueに投入されるか、
		 * requestを投入せずにエラーで完了されるまでここで待機する
		 */
		hvr_wait_for_completion_nvme_reset(&hndev->reset_pre_wait, hndev);

		allocated = 0;
		for (i = 0; i < HVR_MAX_PART_PER_DEV; i++) {
			if (hndev->hrdevs[i] != NULL) {
				spin_lock_irqsave(&hndev->hrdevs[i]->hrdev_lock, irq);
				allocated += hndev->hrdevs[i]->p_localreq_allocated;
				spin_unlock_irqrestore(&hndev->hrdevs[i]->hrdev_lock, irq);
			}
		}
	}

	/* リセットの発行準備完了をトレースに出力する */
	trc_data1.label = 30;
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_PREPARE_AND_QUEUE_NVME_CTRL_RESET_WORK,
		&trc_data1, sizeof(trc_data1));

	/* リセットが発行可能のため発行する */
	queue_work(base->cgpcntl_wq, &hndev->perform_reset_work);

	/* リセットの完了を待機する */
	hvr_wait_for_completion_nvme_reset(&hndev->reset_comp_wait, hndev);

	/* リセットが完了もしくはタイムアウトしたため、
	 * リセット中フラグを解除する。
	 * これ以降、disableの対象ではない擬似デバイスは
	 * IO発行が可能になる */
	spin_lock_irqsave(&hndev->hndev_lock, irq);
	hndev->disable_req_cgpid = 0;
	for (i = 0; i < HVR_MAX_PART_PER_DEV; i++) {
		if (hndev->hrdevs[i] != NULL) {
			spin_lock(&hndev->hrdevs[i]->hrdev_lock);
			hndev->hrdevs[i]->in_force_reset = 0;
			spin_unlock(&hndev->hrdevs[i]->hrdev_lock);
		}
	}
	spin_unlock_irqrestore(&hndev->hndev_lock, irq);

	/* リセット完了をトレースに記録する */
	trc_data1.label = 100;
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_PREPARE_AND_QUEUE_NVME_CTRL_RESET_WORK,
		&trc_data1, sizeof(trc_data1));

}


/*# ****************************************************************************
request確保済みだが未発行のrequest数(p_localreq_allocated)をデクリメントする関数

返り値
 無し
 
ロック
 必須条件:	無し
 確保解放:	hrdev->hrdev_lock, hndev->hndev_lock(リセット中のみ)
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
void hvr_dec_p_localreq_allocated(
	struct hvr_rpl_device *hrdev)
{
	unsigned long irq;
	struct hvr_vol_device *hvdev;
	struct hvr_nvme_device *hndev;

	struct hvr_t_p_localreq_allocated trc_data1;

	if (hrdev == NULL) {
		return;
	}

	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	hrdev->p_localreq_allocated--;
	if (hrdev->p_localreq_allocated == 0) {
		if (hrdev->in_force_reset != 0) {
			/* reqeustを確保したが未発行のrequestが無いため
			 * リセット可能。リセットが発行可能待ち状態の
			 * 処理を起こすことでリセットを発行させる */
			spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

			hvdev = hvr_get_local_hvdev(hrdev);
			hndev = hvdev->hndev;
			spin_lock_irqsave(&hndev->hndev_lock, irq);
			complete(&hndev->reset_pre_wait);
			spin_unlock_irqrestore(&hndev->hndev_lock, irq);

			trc_data1.label = 100;
			trc_data1.hndev = (char *)hndev;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_P_LOCALREQ_ALLOCATED,
				&trc_data1, sizeof(trc_data1));
			return;
		}
	}
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
}


/*# ****************************************************************************
NVMe Controller Resetに関連する待機関数(タイムアウトなし)		P1021305

返り値
 無し
 
ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
void hvr_wait_for_completion_nvme_reset(
	struct completion *comp,
	struct hvr_nvme_device *hndev)
{
	hvr_wait_for_completion_nvme_reset_timeout(comp, hndev, 0);	/*P1021305*/
}

/*P1021305 begin*/
/*# ****************************************************************************
NVMe Controller Resetに関連する待機関数(タイムアウトあり)

返り値
 0以外: リセットもしくはリセット前の準備が完了した
 0:     タイムアウト時間を超過しても待機が完了しなかった
 
ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
unsigned long hvr_wait_for_completion_nvme_reset_timeout(
	struct completion *comp,
	struct hvr_nvme_device *hndev,
	unsigned long timeout)		/* タイムアウト時間(jiffies)
					 * 0の場合は無限リトライする */
{
	int count;
	unsigned long now;		/* 現在時刻(jiffies) */
	unsigned long remaining;	/* 0:タイムアウトまでに待機が完了しなかった
					 * 1以上:タイムアウトまでに待機完了 */
	unsigned long deadline;		/* タイムアウト指定ありの場合の
					 * リトライ打ち切り時刻(jiffies) */
	struct hvr_t_wait_for_completion_nvme_reset trc_data;


	remaining = 0;
	count = 0;
	trc_data.hndev = (char *)hndev;
	trc_data.comp = (char *)comp;

	deadline = jiffies + timeout;

	/* リセットもしくはリセット前の準備が完了するまでリトライする */
	while(1) {
		now = jiffies;

		/* リトライ打ち切り時刻までの残り時間に応じて待機する */
		if ((timeout == 0) ||
		    (time_before(now, deadline - HVR_HAB_RESET_WAIT_TO_HZ) != 0)) {
		    	/* 無限リトライ指定またはリトライ打ち切り時刻まで3秒以上ある */
			remaining = wait_for_completion_timeout(comp, HVR_HAB_RESET_WAIT_TO_HZ);
		} else if(time_before(now, deadline) != 0) {
			/* リトライ打ち切り時刻まで3秒以内 */
			remaining = wait_for_completion_timeout(comp, (deadline - now));
		} else {
			/* リトライ打ち切り時刻を超過した場合は待機しない */
			trc_data.label = 10;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_WAIT_FOR_COMPLETION_NVME_RESET,
				&trc_data, sizeof(trc_data));
			break;
		}

		trc_data.remaining = remaining;
		if (remaining != 0) {
			break;
		}
/*P1021305 end*/
		trc_data.count = count;
		if ((count < 10) || (count == 60)) {
			/* 10回リトライ(30秒)時点でもリセットが完了しない場合は
			 * 何らかの不良でリセット(またはリセットの準備)が
			 * 完了できない状況になっている可能性が高い。
			 * 独自トレースが埋もれてしまう事を防ぐために
			 * 60回リトライ時点を最後にトレースを出力しない */
			trc_data.label = 30;				/*P1021305*/
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_WAIT_FOR_COMPLETION_NVME_RESET,
				&trc_data, sizeof(trc_data));
		}
		count++;
	}
	/* 本関数はIOパスからも呼び出されるため、一律に独自トレースを出力すると
	 * 独自トレースが埋め尽くされれてしまう可能性がある。
	 * このため、正常完了時はIOパス以外の呼び出し元で独自トレースを出力する */
 
	 return remaining;						/*P1021305*/
}

/*P1021245 end*/

/*P1021130 begin*/
/*# ****************************************************************************
レプリケーション用擬似デバイスのblock層経由のI/Oを保留させる状態に設定する。

返り値
 無し
 
ロック
 必須条件:	hrdev_lock
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
void hvr_suspend_repli_blkio(
	struct hvr_rpl_device *hrdev)
{
	struct hvr_t_io_suspend_dup trc_data1;		/*P1021400*/


	hrdev->rinfo.io_suspend++;

/*P1021400 begin*/
	/* 1を超えた場合、トレース・syslogに出力して1に戻す */
	if (hrdev->rinfo.io_suspend > 1) {
		trc_data1.hrdev = hrdev;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IO_SUSPEND_DUP,
			&trc_data1, sizeof(trc_data1));
		pr_err("KALVxxxx-W: hvrdl: %s IO suspend duplicate.¥n",
			hrdev->devname);

		hrdev->rinfo.io_suspend = 1;
	}
/*P1021400 end*/
}

/*# ********************************************************************
hvr_suspend_repli_blkio()関数で設定した保留状態を解除する関数。
io_suspendをデクリメントし、0になった時に保留状態を解除する。

返り値
 0: 成功

ロック
 必須条件:	hrdev_lock
 確保解放:	無し	
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
void hvr_restart_repli_blkio(
	struct hvr_rpl_device *hrdev)
{
	struct hvr_t_restart_repli_blkio trc_data1;
	struct hvr_t_io_restart_dup trc_data2;			/*P1021400*/


	hrdev->rinfo.io_suspend--;

	trc_data1.hrdev = hrdev;
	trc_data2.hrdev = hrdev;				/*P1021400*/

/*P1021400 begin*/
	/* 負になった場合、トレース・syslogに出力して0に戻す */
	if (hrdev->rinfo.io_suspend < 0) {
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IO_RESTART_DUP,
			&trc_data2, sizeof(trc_data2));
		pr_err("KALVxxxx-W: hvrdl: %s IO restart duplicate.¥n",
			hrdev->devname);

		hrdev->rinfo.io_suspend = 0;
	}
/*P1021400 end*/

	if (hrdev->rinfo.io_suspend == 0) {
		hvr_repl_trc(hrdev, HVR_T_RESTART_REPLI_BLKIO,
			&trc_data1, sizeof(trc_data1));
		/* IO保留状態のときにqueue_rqで受領したrequestは
		 * Block層に滞留したままになる場合がある。
		 * 擬似デバイスのRequest Queueの
		 * ハードウェアディスパッチキューを非同期でキックすることで、
		 * これらのrequestを発行させる */
		blk_mq_run_hw_queues(hrdev->queue, true);
	}
}


/*P1021386 delete*/
/*P1021386 begin*/
/*# ****************************************************************************
SYNCコマンド排他用のwrite LBAリストから、指定したレプリケーション用擬似デバイスが接続されているエントリを削除する関数。
SYNC側にREAD待ちが存在する場合、wakupも行う。

返り値
 無し
ロック
 必須条件:	hrdev->hrdev_lock	*P1021405*
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し
特記事項
 無し
*******************************************************************************/

void hvr_write_lba_list_del(
	struct hvr_rpl_device *hrdev,
	struct hvr_rpl_cmnd *rcmnd)
{	
/*P1021405 delete*/
	bool rc;


	/* sync排他用write LBAリストに接続されている場合は、リストから切り離す */
	if (hrdev != NULL && 
	    !list_empty(&rcmnd->write_lba_entry)) {
/*P1021405 delete*/
		list_del_init(&rcmnd->write_lba_entry);
		if(!list_empty(&hrdev->rinfo.async_copy_ctx.read_wait_queue)) {
			/* SYNC側にREAD待ちが存在する場合、queue移動とwakupを行う */
			rc = hvr_check_noexist_overlap_rcmnd(hrdev);
			if (rc) {
				wake_up(&hrdev->rinfo.async_copy_ctx.wait_q);
			}
		}
/*P1021405 delete*/
	}
}
/*P1021386 end*/

/*P1021130 end*/
