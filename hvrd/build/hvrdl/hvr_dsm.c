/* Copyright (C) 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

#include <linux/module.h>
#include <linux/vmalloc.h>

#include "hvr_base.h"
#include "hvr_transport.h"
#include "hvr_timer.h"
#include "hvr_dsm.h"
#include "hvr_ioctl.h" /*P1021203*/
#include "hvr_trace_data.h"
#include "hvr_trace.h"


/* 内部定数 */
#define HVR_DSM_W_LOCK_OTHER_REQ	0	/*ロック制御ホスト以外のlock要求*/
#define HVR_DSM_W_LOCK_SELF_REQ		1       /*ロック制御ホスト自身のlock要求*/

/*P1021289 delete*/

/* 内部関数 */
int hvr_dsm_try_r_lock_local(struct hvr_dsm_lock_word *lock); /*P1021462*/
int hvr_dsm_try_w_lock(struct hvr_dsm_lock_word *lock, int preserve_ctrl, unsigned int lock_id); /*P1020785*/
int hvr_dsm_w_lock_issue_send(struct hvr_dsm_lock_word *lock,	/*P1010450*/
		struct hvr_tcp_recvmsg_mng *recvmng, int self_req,
		unsigned int lock_id);		/*P1020785*/
void hvr_dsm_w_lock_issue(struct work_struct *work);
int hvr_dsm_update_local_tcp_other_host(
	struct hvr_dsm_common *common,
	struct hvr_dsm_packet *packet,
	unsigned int lock_id);					/*P1020940*/
void hvr_recv_dsm_update_cluster(
	struct hvr_dsm_cluster *dsm_cluster,
	struct hvr_dsm_cluster_entry *etnry);
void hvr_recv_dsm_update_rdev(
	struct hvr_dsm_rdev *dsm_rdev,
	struct hvr_dsm_rdev_entry *entry);
int hvr_recv_dsm_w_unlock_tcp_other_host(
		struct hvr_dsm_lock_word *lock,
		unsigned int lock_id);				/*P1020940*/
int hvr_dsm_w_unlock_issue(struct hvr_dsm_lock_word *lock,	/*P1021409*/
		unsigned int lock_id);				/*P1020940*/

void hvr_dsm_w_lock_callback_on_master(void *ptr);	// 1c受信:ロック制御ホスト
void hvr_dsm_w_lock_callback(void *ptr);  		// 1d受信:要求元
void hvr_dsm_update_local_callback(void *ptr);		// 2c受信:ロック制御ホスト
void hvr_dsm_update_global_callback(void *ptr);		// 3b受信:ロック制御ホスト
void hvr_dsm_update_callback(void *ptr);  		// 3c受信:要求元
void hvr_dsm_w_unlock_callback_on_master(void *ptr);	// 4c受信:ロック制御ホスト
void hvr_dsm_w_unlock_callback(void *ptr);  		// 4d受信:要求元

/*P1021275 begin*/
bool hvr_dsm_check_reconnect_mode(void);	/*P1021446*/
int hvr_dsm_change_reconnect_mode(
	struct hvr_dsm_table *dsm_table, int mode);
int hvr_dsm_read_dsm_from_other_host(
	struct hvr_dsm_table *dsm_table);
int hvr_dsm_recovery_cluster_state_check(		/*P1021475*/
	struct hvr_dsm_table *self_dsm_table,		/*P1021475*/
	struct hvr_dsm_table *other_dsm_table);		/*P1021475*/
int hvr_dsm_recovery_cluster_lock_check(
	struct hvr_dsm_table *self_dsm_table,
	struct hvr_dsm_table *other_dsm_table);
int hvr_dsm_recovery_rdev_lock_check(
	struct hvr_dsm_table *self_dsm_table,
	struct hvr_dsm_table *other_dsm_table);
int hvr_dsm_recovery_cluster_meta_data_check(
	struct hvr_dsm_table *self_dsm_table,
	struct hvr_dsm_table *other_dsm_table);
int hvr_dsm_recovery_rdev_meta_data_check(
	struct hvr_dsm_table *self_dsm_table,
	struct hvr_dsm_table *other_dsm_table,
	struct hvr_dsm_recv_rdev_table *recv_table,	/*P1021285*/
	char *hostname);				/*P1021285*/
int hvr_dsm_recovery_meta_data_init(
	struct hvr_dsm_table *self_dsm_table,
	struct hvr_dsm_table *other_dsm_table,
	struct hvr_dsm_recv_rdev_table *recv_table,	/*P1021301*/
	char *hostname);				/*P1021301*/
int hvr_send_and_wait_reconnect_recovery_dsm_rdev_entry(
	int rdev_id);
/*P1021275 end*/
/*# *******************************************************************
/ DSMトレース,デバッグ用表示関連
***********************************************************************/

#define HVR_DSM_TRC_PRINT_DISABLE  0   	/* トレース表示無効 */
#define HVR_DSM_TRC_LEVEL_CRITICAL 1	/* 論理エラー */
#define HVR_DSM_TRC_LEVEL_ERR      2	/* 異常パス   */
#define HVR_DSM_TRC_LEVEL_WARN     3	/* リカバリ可能な異常パス */
#define HVR_DSM_TRC_LEVEL_DEBUG    4	/* 正常パス   */

/* トレース採取時(HVR_DSM_TRACEマクロ)で、printkも同時に実施するレベルの設定 */
static int hvr_dbg_dsm_print_level = HVR_DSM_TRC_LEVEL_CRITICAL;    /*P1020937*/

/*# ********************************************************************
ロック関連のデバッグ用情報をコンソールに表示 (DSMライブラリ専用)

返り値
 無し

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

コンテキスト
 プロセス・割り込み
***********************************************************************/
static void hvr_dsm_debug_print(
	int level,
	struct hvr_dsm_lock_word *lock,
	const char *function, int line,
	const char *short_msg)
{
	struct hvr_dsm_common *parent;
	const char *level_str[] = {
		[HVR_DSM_TRC_LEVEL_CRITICAL] = "CRT",
		[HVR_DSM_TRC_LEVEL_ERR]  = "ERR",
		[HVR_DSM_TRC_LEVEL_WARN] = "wrn",
		[HVR_DSM_TRC_LEVEL_DEBUG]= "dbg"
	};

	if (lock == NULL){
		pr_err("hvrdl:dsm:%s:%04d-%s,[%s]\n",
			level_str[level], line, function, short_msg);
		return;
	}

	parent = container_of(lock, struct hvr_dsm_common, lock);
	pr_err(
		"hvrdl:dsm:%s:%04d:0x%px"
		"{type=%d,seq=%02d}"
		"{w_lck_id=%d,w_lck=%d,"
		 "r_lcks=%d,prsv_w_lcks=%d,rcv_cnt=%d}%s[%s]",
		level_str[level], line, lock,
		parent->type, parent->seqno,
		lock->write_lock_id, 				/*P1020785*/
		lock->write_lock, lock->read_locks,
		lock->preserved_write_lock,
		lock->recv_count, function, short_msg);

}

/*# ********************************************************************
独自トレースを採取する(DSMライブラリ専用)
また「hvr_dbg_dsm_print_level」の設定レベル以上(値が小さい)のlevelの場合は
printkも実行する

返り値
 無し

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

コンテキスト
 プロセス・割り込み
***********************************************************************/
static void hvr_dsm_trace(
	int level,
	struct hvr_dsm_lock_word *lock,
	const char *function,
	int line,
	const char *short_msg)
{
	struct hvr_dsm_common *parent;
	struct hvr_t_dsm_log		trc_data1;
	struct hvr_t_dsm_log_lock	trc_data2;


	parent = NULL;
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));

	/*  独自トレース採取 */
	if(level <= HVR_DSM_TRC_LEVEL_WARN) {
		/*  lockがNULLの場合はトレース発行箇所情報を採取する */
		if (lock == NULL) {
			// hvr_global_trc(HVR_TRC_MAIN, HVR_T_DSM_LOG, buf, sizeof(buf));
			trc_data1.level = level;
			strncpy(trc_data1.function, function, 
				sizeof(trc_data1.function));
			trc_data1.line_num = line;
			strncpy(trc_data1.short_msg, short_msg, 
				sizeof(trc_data1.short_msg));
			
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_DSM_LOG,
				&trc_data1, sizeof(trc_data1));
		}
		else {
		/*  lockが非NULLの場合はトレース発行箇所とロックの詳細情報を採取する */
			// hvr_global_trc(HVR_TRC_MAIN, HVR_T_DSM_LOG, buf, sizeof(buf));
			parent = container_of(lock, struct hvr_dsm_common, lock);
			trc_data2.level = level;
			strncpy(trc_data2.function, function, 
				sizeof(trc_data2.function));
			trc_data2.line_num = line;
			
			trc_data2.parent_type   = parent->type;
			trc_data2.parent_seqno  = parent->seqno;
			trc_data2.write_lock_id = lock->write_lock_id;
/*P1020785 begin*/
			if (lock->acq_w_lock_info != NULL) {
				trc_data2.current_log   = lock->acq_w_lock_info->current_log;
			}
/*P1020785 end*/
			trc_data2.write_lock    = lock->write_lock;
			trc_data2.read_locks    = lock->read_locks;
			trc_data2.preserved_write_lock = lock->preserved_write_lock;
			trc_data2.recv_count    = lock->recv_count;
			strncpy(trc_data2.short_msg, short_msg, 
				sizeof(trc_data2.short_msg));
			
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_DSM_LOG_LOCK,
				&trc_data2, sizeof(trc_data2));
		}
	}
	
	/* printk出力(デバッグ用)*/
	if(level <= hvr_dbg_dsm_print_level) {
		hvr_dsm_debug_print(level, lock, function, line, short_msg);
	}
}

#define HVR_DSM_TRACE(level, lock, msg)\
	hvr_dsm_trace(level, lock, __func__, __LINE__, msg)

/*# *******************************************************************
/ TCP通信(DSM固有処理)関連
***********************************************************************/

#define HVR_DSM_PACKET_TYPE_W_LOCK 0
#define HVR_DSM_PACKET_TYPE_UPDATE 1

/*# ********************************************************************
メモリ同期の各種命令をTCPで送信するために、
第一引数のパケット本体にデータを格納する

返り値
 0:      成功
 XX

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 ★パケットを送信し、レスポンスがあるかタイムアウトとなるまで待機をする

コンテキスト
 プロセス・割り込み
***********************************************************************/
static void hvr_dsm_tcp_prep_send(
	struct hvr_dsm_packet *packet,
	struct hvr_dsm_lock_word *lock,
	int packet_type,
	int lock_id)						/*P1020785*/
{
	struct hvr_dsm_common		*common;
	struct hvr_dsm_rdev		*rdev;
	struct hvr_dsm_cluster		*cluster;
	struct hvr_dsm_packet_update	*packet_update;


	common = container_of(lock, struct hvr_dsm_common, lock);

	packet->eyecatch = 0xdeadbeaf;
	packet->eyecatch_tail = 0xdeadbeaf;
	packet->lock_id = lock_id;  				/*P1020785*/
	packet->timeout = lock->expired_time;			/*P1020785*/
	packet->type = common->type;
	if (common->type == HVR_DSM_AREA_TYPE_RDEV) {
		/* rdevの共有領域ならrdev_idをセット */
		rdev = ((struct hvr_dsm_rdev *)common);
		packet->rdev_id = rdev->rdev_id;

		if (packet_type == HVR_DSM_PACKET_TYPE_UPDATE) {
			/* update()による送信の場合 */
			/* ローカル面のデータも含めて送信 */
			packet->eyecatch_tail = 0;
			packet_update = (struct hvr_dsm_packet_update *)packet;
			memcpy(&packet_update->body.rdev, 
				&(rdev->rdev[HVR_DSM_MEM_LOCAL]),
				sizeof(struct hvr_dsm_rdev_entry));
			packet_update->eyecatch_tail = 0xdeadbeaf;
		}
	}
	else { /* HVR_DSM_AREA_CLUSTER */
		/* クラスタ全体の共有領域ならrdev_idを無効(-1)にセット */
		packet->rdev_id = -1;
		cluster = ((struct hvr_dsm_cluster *)common);

		if (packet_type == HVR_DSM_PACKET_TYPE_UPDATE) {
			/* update()による送信の場合 */
			/* ローカル面のデータも含めて送信 */
			packet->eyecatch_tail = 0;
			packet_update = (struct hvr_dsm_packet_update *)packet;
			memcpy(&packet_update->body.cluster,
				&(cluster->cluster[HVR_DSM_MEM_LOCAL]),
				sizeof(struct hvr_dsm_cluster_entry));
			packet_update->eyecatch_tail = 0xdeadbeaf;
		}
	}
}

/*# ********************************************************************
メモリ同期の各種命令をTCPで送信し、相手ホストからの結果応答を待機する
共通処理部

返り値
 0:      成功
 XX:     送信失敗

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
★パケットを送信し、レスポンスがあるかタイムアウト(10s)となるまで待機をする

コンテキスト
 fn=NULL(応答待機ありの場合)       :  プロセスのみ
 fn=関数アドレス(応答待機無しの場合):  プロセス・割り込み
***********************************************************************/
static int hvr_dsm_tcp_send_internal(
	struct hvr_dsm_lock_word *lock,
	hvr_tcp_resp_fn fn,
	struct hvr_connection *conn,
	int type,
	int stype,
	int lock_id)						/*P1020785*/
{
	int 	rc;
	unsigned int			ope_type;
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	struct hvr_dsm_packet		*packet;
	int 				packet_type;
	size_t				packet_size;


	switch(stype) {
	case HVR_PKT_STYPE_UPDATE:
	case HVR_PKT_STYPE_UPDATE_LOCAL_OTHER_HOST:
		/* メモリ同期対象のデータ本体部を付与 */
		packet_size = sizeof(struct hvr_dsm_packet_update);
		packet_type = HVR_DSM_PACKET_TYPE_UPDATE;
		break;
	case HVR_PKT_STYPE_UPDATE_GLOBAL_OTHER_HOST:
	case HVR_PKT_STYPE_UPDATE_STOP_OTHER_HOST:
	default:
		packet_size = sizeof(struct hvr_dsm_packet);
		packet_type = HVR_DSM_PACKET_TYPE_W_LOCK;
		break;
	}

	packet = kmalloc(packet_size, GFP_KERNEL);
	if (packet == NULL){
		return -ENOMEM;
	}
	hvr_dsm_tcp_prep_send(packet, lock, packet_type, lock_id);	/*P1020785*/

	ope_type = hvr_build_ope_type(
		type, stype, 
		HVR_PKT_SSTYPE_CNT_DATA_EXCHG, 
		HVR_PKT_TYPE_REQ);
	ope_mng = hvr_tcp_create_sendmng(
		conn, ope_type, 
		packet, packet_size, 
		NULL);
		/* 応答時のコールバック関数は一旦NULLで設定 */
		/* 後続処理で正しいアドレスを上書き       */
	if (IS_ERR(ope_mng)) {
		kfree(packet);
		return -ENOMEM;
	}
	ope_mng->auto_free_payload = HVR_TCP_SEND_ENABLE_AUTO_KFREE_PAYLOAD;
	ope_mng->private = (void *)lock;
/*P1021083 begin*/
	/* lockにロック確保全体のタイムアウト時間が指定されていない場合、
	 * またはデフォルト+バッファ時間より長い場合、デフォルトでタイムアウト
	 * それ以外の場合はロック確保全体のタイムアウト時間より
	 * バッファ時間分短くタイムアウト(最小1秒)
	 */
	if ((lock->expired_time == 0) ||
	    (lock->expired_time >
	    	HVR_TCP_RES_TIMEOUT_DSM + HVR_W_LOCK_BUFFER_TIME)) {
		ope_mng->timeout = HVR_TCP_RES_TIMEOUT_DSM;		/*P1010450*/
	} else {
		if (lock->expired_time - HVR_W_LOCK_BUFFER_TIME < 1) {
			ope_mng->timeout = 1;
		} else {
			ope_mng->timeout =
				lock->expired_time - HVR_W_LOCK_BUFFER_TIME;
		}
	}
/*P1021083 end*/
	
	if(fn != NULL) {
		/* 応答時コールバック関数設定済であれば非同期実行(応答を待機しない) */
		ope_mng->resp_fn = fn;
		rc = hvr_tcp_send_operation_nowait(ope_mng);	
	}
	else {
		/* 応答時コールバック関数がNULL指示であれば同期実行(応答待機) */
		ope_mng->resp_fn = hvr_tcp_send_operation_wait_callback;
		rc = hvr_tcp_send_operation_wait(ope_mng);

		if (rc == 0 && ope_mng->result != 0) {
			rc = ope_mng->result;
		}
		hvr_tcp_destroy_sendmng(ope_mng);
	}
	
	return(rc);
}

/*# ********************************************************************
メモリ同期の各種命令をTCPで送信し、相手ホストからの結果応答を待機する

返り値
 0:      成功
 XX

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 ★パケットを送信し、レスポンスがあるかタイムアウトとなるまで待機をする

コンテキスト
 プロセスのみ
***********************************************************************/
static int hvr_dsm_tcp_send_wait(
	struct hvr_dsm_lock_word *lock, 
	struct hvr_connection *conn,
	int type,
	int stype,
	int lock_id)						/*P1020785*/
{
	int 	rc;


	rc = hvr_dsm_tcp_send_internal(
		lock, NULL, conn, type, stype, lock_id);	/*P1020785*/
	
	return(rc);
}

/*# ********************************************************************
メモリ同期の各種命令をTCPで送信する(相手ホストからの回答を待たずリターンする)

返り値
 0:      成功
 XX

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし

コンテキスト
 プロセス・割り込み
***********************************************************************/
static int hvr_dsm_tcp_send_nowait(
	struct hvr_dsm_lock_word *lock, 
	hvr_tcp_resp_fn fn,
	struct hvr_connection *conn,
	int type,
	int stype,
	int lock_id)						/*P1020785*/
{
	int 	rc;


	rc = hvr_dsm_tcp_send_internal(
		lock, fn, conn, type, stype, lock_id);		/*P1020785*/

	return(rc);
}

/*# ********************************************************************
受信パケット内のDSMライブラリの個別領域を
DSMのパケット形式(hvr_dsm_packet構造体)にキャストする

返り値
 アドレス:      hvr_dsm_packet構造体へのアドレス

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
************************************************************************/
static inline struct hvr_dsm_packet *hvr_dsm_get_packet_from_recvmng(
	struct hvr_tcp_recvmsg_mng *recvmng)
{
	return (struct hvr_dsm_packet *)
		((char *)recvmng->rcvbuf + HVR_TCP_PKT_HDR_SZ);
}

/*# ********************************************************************
応答データのoperation_mng構造体からDSM固有領域のアドレスを
DSM個別のパケット形式(hvr_dsm_packet構造体)にキャストする

返り値
 アドレス:      hvr_dsm_packet構造体へのアドレス

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
************************************************************************/
static inline struct hvr_dsm_packet *hvr_dsm_get_packet_from_sendmng(
	struct hvr_tcp_sendmsg_mng *ope_mng)
{
	return (struct hvr_dsm_packet *)
		((char *)ope_mng->resp_packet_body + HVR_TCP_PKT_HDR_SZ);
}


/*# ********************************************************************
受信パケットから共有メモリ領域を取得する

返り値
 有効アドレス:	 共有メモリを示すアドレス
 NULL:		異常(パケット内のtypeまたはrdev_idが不正/無効)

ロック
 必須条件:      無し
 確保解放:      base_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
************************************************************************/
static inline struct hvr_dsm_common *hvr_dsm_get_mem_area(
	struct hvr_dsm_packet *dsm_pkt)
{
	struct hvr_dsm_common *res;
	struct hvr_base *base;
	unsigned long irq;


	base = hvr_get_hvr_base();

	spin_lock_irqsave(&base->base_lock, irq);
	switch(dsm_pkt->type) {
	case HVR_DSM_AREA_TYPE_CLUSTER:
		res = (struct hvr_dsm_common *)&base->dsm_table->dsm_cluster;
		break;
	case HVR_DSM_AREA_TYPE_RDEV:
		/* rdev_idが有効範囲内であるか*/
		if ((0 <= dsm_pkt->rdev_id) &&
		    (dsm_pkt->rdev_id < HVR_MAX_RPL_DEV)) {
			res = (struct hvr_dsm_common *)
				&base->dsm_table->dsm_rdev[dsm_pkt->rdev_id];
		}
		else {
			res = NULL;  /* 異常 */
		}
		break;
	default:
		res = NULL;   /* 異常 */
	}
	spin_unlock_irqrestore(&base->base_lock, irq);

	return res;
}

/*# ********************************************************************
受信パケットからロックワードを取得する

返り値
 有効アドレス:	 共有メモリを示すアドレス
 NULL:		異常(パケット内のtypeまたはrdev_idが不正/無効)

ロック
 必須条件:      無し
 確保解放:      base_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
************************************************************************/
static inline struct hvr_dsm_lock_word *hvr_dsm_get_lock_word_by_packet(
	struct hvr_dsm_packet *dsm_pkt)
{
	struct hvr_dsm_common *common;


	common = hvr_dsm_get_mem_area(dsm_pkt);
	if (common == NULL) {
		return NULL;
	}
	return &common->lock;
}

/*P1020940 begin*/
/*# ********************************************************************
DSM処理中リストに指定したlock_idの要求が存在するかチェックする

返り値
 0：リストに存在する
 -1:リストに存在しない

ロック
 必須条件:      dsm_lock
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
struct hvr_dsm_lock_info *hvr_dsm_lock_list_check(
	struct hvr_dsm_lock_word *lock,
	unsigned int lock_id)
{
	struct hvr_dsm_lock_info	*lock_info;
	int	found;

	found = 0;
	list_for_each_entry(
			lock_info,
			&lock->lock_list_head,
			lock_list) {
		if (lock_info->lock_id == lock_id) {
			found = 1;
			break;
		}
	}
	
	if (found == 0) {
		return NULL;
	}
	return lock_info;
}
/*P1020940 end*/
/*# ********************************************************************
w_lock_status(どこまで進んでいるのか)に状態をを設定する

返り値
 0：設定成功							*P1020940*
 -1：タイムアウトして完了済み					*P1020940*
 
ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
************************************************************************/
static int hvr_dsm_set_log(					/*P1020940*/
	struct hvr_dsm_lock_word *lock,
	int state,
	unsigned int lock_id)					/*P1020785*//*P1020940*/
{
	struct hvr_dsm_lock_info	*lock_info;		/*P1020940*/

	
	lock_info = hvr_dsm_lock_list_check(lock, lock_id);	/*P1020940*/
	if (lock_info == NULL) {				/*P1020940*/
		return -1;					/*P1020940*/
	}							/*P1020940*/

	lock_info->current_log++;				/*P1020940*/
        if (lock_info->current_log >= HVR_W_LOCK_LOG_COUNT) {	/*P1010544*//*P1020940*/
		lock_info->current_log = 0;			/*P1010544*//*P1020940*/
	}							/*P1010544*/
        lock_info->w_lock_status_log[lock_info->current_log] = state;	/*P1020940*/
 
	return 0;						/*P1020940*/
}

/*# ****************************************************************************
クラスタのリーダーホストを検索して、lock_wordに設定する

返り値
 0 :成功

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項

*******************************************************************************/
int hvr_dsm_set_cluster_leader(struct hvr_dsm_lock_word *lock)
{
	int			i;
	int			min_priority;
	struct hvr_host		*min_host;
	struct hvr_base		*base;

	
	min_priority = INT_MAX;
	min_host = NULL;
	base = hvr_get_hvr_base();

	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		if (base->cluster.host[i] != NULL) {
			if (base->cluster.host[i]->priority < min_priority) {
				min_priority = base->cluster.host[i]->priority;
				min_host = base->cluster.host[i];
			}
		}
	}
	
	lock->write_lock_owner = min_host;
	
	return 0;
}

/*# ****************************************************************************
rpl_dev_lockのロック制御ホストを決定してlock_wordに設定する

返り値
 0 :成功

ロック
 必須条件:      無し
 確保解放:      rpl_dev_lock(read)
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項

*******************************************************************************/
int hvr_dsm_set_rpl_dev_lock_host(struct hvr_dsm_rdev *dsm_rdev)
{
	int			i;
	int			rc;
	struct hvr_host		*host;

	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		return -1;
	}
	
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[i].activity ==
			HVR_RPL_ACT_ONLINE_PRIMARY) {
			host = hvr_get_host_by_hostname(
				dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[i].hostname);
			dsm_rdev->rpl_dev_lock.write_lock_owner = host;
			break;
		}
	}
	
	/* primaryのホストがない場合(offlineの場合)は、クラスタのリーダーを設定する */
	if (i >= HVR_MAX_HOSTS) {
		hvr_dsm_set_cluster_leader(&dsm_rdev->rpl_dev_lock);
	}

	hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);

	return 0;
}

/*# ********************************************************************
エラーでcallbackが呼ばれたときの後処理

返り値


ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
void hvr_dsm_callback_err(struct hvr_dsm_lock_word *lock, 
			  struct hvr_tcp_sendmsg_mng *sendmng,
			  int self_lock_req)			/*P1020914*/
{
	struct hvr_tcp_recvmsg_mng	*recvmng;

	
	/* 自分自身が要求元の場合は、応答待ちプロセスを起床する */
	if (self_lock_req == 1) {				/*P1020914*/
		lock->w_lock_rc = sendmng->result;
		complete(&lock->w_lock_done);
		hvr_tcp_destroy_sendmng(sendmng);
		return;
	}

	/* 結果を要求元に送信する */
	recvmng = lock->recvmng;
	if (recvmng != NULL) {
		recvmng->resp_payload_size = 0;
		recvmng->resp_payload = NULL;
		recvmng->result = sendmng->result;
		hvr_tcp_send_response(recvmng);
		hvr_tcp_destroy_recvmng(recvmng);
	}
	hvr_tcp_destroy_sendmng(sendmng);
	
	return;
}

/*P1010450 begin*/
/*# ********************************************************************
2ホスト構成で相手が切り離されているかチェックする

返り値
 0:      切り離されていない
 -1:	 切り離されている

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_dsm_check_split_stat(struct hvr_dsm_lock_word *lock)
{
	int			i;
	int			host_split;
	unsigned long		save_irq;
	struct hvr_base		*base;
	struct hvr_dsm_common	*dsm_common;
	
	
	host_split = 0;
	base = hvr_get_hvr_base();
	
	dsm_common = container_of(lock, struct hvr_dsm_common, lock);

	spin_lock_irqsave(&base->base_lock, save_irq);		/*P1020741*/
	/* 相手ホストが切り離されているかチェックする */
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (base->self_host.connections[i] != NULL) {
			if(strncmp(base->self_host.hostname,
			   base->self_host.connections[i]->hostname,
			   HVR_MAX_HOSTNAME + 1) != 0) {
				if (base->self_host.connections[i]->stat ==
					HVR_CON_STAT_ERROR) {
					host_split = 1;
					}
			}
		}
	}
	spin_unlock_irqrestore(&base->base_lock, save_irq);	/*P1020741*/
	
	switch (dsm_common->type) {
	case HVR_DSM_AREA_TYPE_CLUSTER:
		/* クラスタロックの場合はホストが切り離されているかで判定 */
		if (host_split != 0) {
			return(-1);
		}
		break;
	case HVR_DSM_AREA_TYPE_RDEV:
		/* デバイスロックの場合はホストまたは擬似デバイスが
		 * 切り離されているかで判定 */
		spin_lock_irqsave(&lock->dsm_lock, save_irq);
		if (host_split != 0 ||
		    lock->rpl_split != 0) {
			spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
			return(-1);
		}
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		break;
	default:
		/* エラー処理 */
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, lock, "check-invalid-type");
		return(-EINVAL);
	}
	
	return (0);
}
/*P1010450 end*/
/*P1020785 begin*/
/*# ********************************************************************
ロールバック面をGLOBAL面の内容に更新する

返り値
lock_id

ロック
 必須条件:      dsm_lock
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
void hvr_dsm_update_rollback_form_global(struct hvr_dsm_lock_word *lock)
{
	struct hvr_dsm_common		*comm;
	struct hvr_dsm_cluster		*dsm_cluster;
	struct hvr_dsm_rdev		*dsm_rdev;
	
	
	comm = container_of(lock, struct hvr_dsm_common, lock);
	switch (comm->type) {
	case HVR_DSM_AREA_TYPE_CLUSTER: 
		dsm_cluster = (struct hvr_dsm_cluster *)comm;
		spin_lock(&lock->dsm_cluster_lock);
		memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_ROLLBACK], 
			&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
			sizeof(struct hvr_dsm_cluster_entry));
		spin_unlock(&lock->dsm_cluster_lock);
		break;
	case HVR_DSM_AREA_TYPE_RDEV:
		dsm_rdev = (struct hvr_dsm_rdev *)comm;
		spin_lock(&lock->dsm_rdev_lock);
		memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_ROLLBACK], 
			&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
			sizeof(struct hvr_dsm_rdev_entry));
		spin_unlock(&lock->dsm_rdev_lock);
		break;
	default:
		/* ありえない */
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-update-err");
		return;
	}
}

/*P1020785 end*/
/*P1020913 begin*/
/*# ********************************************************************
lock_idを採番する

返り値
 lock_id

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
unsigned int  hvr_get_new_lock_id(struct hvr_dsm_lock_word *lock){
        unsigned int new_id;
	int 	priority;
	struct hvr_base		*base;


	base = hvr_get_hvr_base();

	new_id = (lock->write_lock_id + 1) & HVR_DSM_LOCK_ID_SEQ_MASK;
	
	priority = base->self_host.priority;
	new_id |= (priority & 0xF) << HVR_DSM_LOCK_ID_HOST_SHIFT;
        lock->write_lock_id = new_id;
        return new_id;
}
/*P1020913 end*/
/*P1020918 begin*/
/*# ********************************************************************
w_lockのタイマークリアとlock_info構造体の解放を実施する
(エラー終了するときの後処理用)

返り値
 無し

ロック
 必須条件:      無し
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
void  hvr_dsm_timer_del_and_lock_info_free(
	struct hvr_dsm_lock_word *lock,				/*P1020940*/
	unsigned int lock_id)					/*P1020940*/
{
	unsigned long save_irq;
	struct hvr_dsm_lock_info	*lock_info;		/*P1020940*/


	spin_lock_irqsave(&lock->dsm_lock, save_irq);		/*P1020940*/
	lock_info = hvr_dsm_lock_list_check(lock, lock_id);	/*P1020940*/

	if (lock_info == NULL) {				/*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq); /*P1020940*/
		return;
	}
	
	/* タイマ起動中の場合はタイマ削除する */
	if (lock_info->w_lock_to_status == HVR_DSM_TM_STS_ACTIVE) {
		lock_info->w_lock_to_status = HVR_DSM_TM_STS_DEAD;
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		del_timer_sync(&lock_info->w_lock_timer);
		spin_lock_irqsave(&lock->dsm_lock, save_irq);
		
		lock_info = hvr_dsm_lock_list_check(lock, lock_id);	/*P1020940*/
		if (lock_info == NULL) {			/*P1020940*/
			spin_unlock_irqrestore(&lock->dsm_lock, save_irq); /*P1020940*/
			return;					/*P1020940*/
		}						/*P1020940*/
	}
	
	list_del_init(&lock_info->lock_list);
	kfree(lock_info);
	lock->acq_w_lock_info = NULL;
	
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);

}
/*P1020918 end*/
/*# ********************************************************************
外部提供関数
***********************************************************************/

/*# ********************************************************************
rdev用の共有メモリ領域を確保する

返り値
 NULL:		確保失敗
 非NULL:	確保したhvr_dsm_rdev構造体のアドレス

ロック
 必須条件:      cluster_lock(write_lock)
 確保解放:      base_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
struct hvr_dsm_rdev *hvr_dsm_rdev_alloc(void)
{
	int i;
	struct hvr_base *base;
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_dsm_cluster_entry	*cluster_local;
	unsigned long irq;
	
	
	base = hvr_get_hvr_base();
	
	spin_lock_irqsave(&base->base_lock, irq);
	cluster_local = &base->dsm_table->dsm_cluster.cluster[HVR_DSM_MEM_LOCAL];
	
	/* 最後に割り当てたところから最終エントリまで探す */
	for (i = cluster_local->current_rdev_id; i < HVR_MAX_RPL_DEV; i++) {
		dsm_rdev = &base->dsm_table->dsm_rdev[i];
		if (cluster_local->rdev_ids[i] == HVR_DEV_ID_IN_UNUSE) {
			cluster_local->rdev_ids[i] = HVR_DEV_ID_IN_USE;
			cluster_local->current_rdev_id = i;
			dsm_rdev->rdev_id = i;
			spin_unlock_irqrestore(&base->base_lock, irq);
			return(dsm_rdev);
		}
	}
	
	/* 再利用する場合は、先頭からcurrent_rdev_idまで探す */
	for (i = 0; i < cluster_local->current_rdev_id; i++) {
		dsm_rdev = &base->dsm_table->dsm_rdev[i];
		if (cluster_local->rdev_ids[i] == HVR_DEV_ID_IN_UNUSE) {
			cluster_local->rdev_ids[i] = HVR_DEV_ID_IN_USE;
			cluster_local->current_rdev_id = i;
			dsm_rdev->rdev_id = i;
			spin_unlock_irqrestore(&base->base_lock, irq);
			return(dsm_rdev);
		}
	}

	spin_unlock_irqrestore(&base->base_lock, irq);
	return NULL;
}


/*# ********************************************************************
rdev用の共有メモリ領域を解放する

返り値

ロック
 必須条件:      cluster_lock(write_lock)
 確保解放:      base_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
void hvr_dsm_rdev_free(struct hvr_dsm_rdev *dsm_rdev)

{
	struct hvr_base *base;
	struct hvr_dsm_cluster_entry	*cluster_local;
	unsigned long irq;

	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
	cluster_local = &base->dsm_table->dsm_cluster.cluster[HVR_DSM_MEM_LOCAL];
	
	/* 未使用状態にする */
	cluster_local->rdev_ids[dsm_rdev->rdev_id] = HVR_DEV_ID_IN_UNUSE;
	memset(&cluster_local->cfg_rdev_dsm[dsm_rdev->rdev_id], 
		0,
		sizeof(struct hvr_cfg_rdev_dsm));
	/* 最新のrdev_idよりも小さい場合は、
	   current_rdev_idを更新して、再利用するときの検索範囲を狭める */
	if (dsm_rdev->rdev_id < cluster_local->current_rdev_id) {
		cluster_local->current_rdev_id = dsm_rdev->rdev_id;
	}
	spin_unlock_irqrestore(&base->base_lock, irq);
}


/*# ********************************************************************
readロックを獲得する(wait型)

返り値
 0:      成功
 -ETIMEDOUT:   失敗

ロック
 必須条件:      無し
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_dsm_r_lock(struct hvr_dsm_lock_word *lock, int timeout, int signal)
{
	int	rc;
/*P1021203 begin*/
	struct hvr_base *base;


	base = hvr_get_hvr_base();
/*P1021446 begin*/
	/* ホスト再接続によるDSMリカバリ処理中は完了を待つ*/
	if (signal == 0) {
		rc = wait_event_timeout(base->dsm_table->reconnect_waiters, 
			        hvr_dsm_check_reconnect_mode(),
			        msecs_to_jiffies(timeout * 1000));	/*P1020977*/
	} else {
		rc = wait_event_interruptible_timeout(base->dsm_table->reconnect_waiters, 
			        hvr_dsm_check_reconnect_mode(),
			        msecs_to_jiffies(timeout * 1000));	/*P1020977*/
	}
	/* タイムアウトまたはシグナルが来た場合はエラー */
	if (rc == 0) {
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "rlock-timeout");
		return(-ETIMEDOUT);
	}
	else if (rc < 0) {
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "rlock-sig-intrpt");
		return(-ETIMEDOUT);
	}
/*P1021446 end*/
/*P1021203 end*/

	/* read_lock獲得する */
	rc = hvr_dsm_try_r_lock_local(lock);		/*P1021462*/
	
	/* 獲得できれば終了 */
	if (rc == 0) {
		return(0);
	}
	
	/* 指定された時間を上限に待機する */
	if (signal == 0) {
		rc = wait_event_timeout(lock->read_waiters, 
				        hvr_dsm_try_r_lock_local(lock) == 0,	/*P1021462*/
				        msecs_to_jiffies(timeout * 1000));	/*P1020977*/
	} else {
		rc = wait_event_interruptible_timeout(lock->read_waiters, 
				        hvr_dsm_try_r_lock_local(lock) == 0,	/*P1021462*/
				        msecs_to_jiffies(timeout * 1000));	/*P1020977*/
	}
	
	/* タイムアウトまたはシグナルが来た場合はエラー */
	if (rc == 0) {
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "rlock-timeout");
		return(-ETIMEDOUT);
	}
	else if (rc < 0) {
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "rlock-sig-intrpt");
		return(-ETIMEDOUT);
	}
	
	return(0);

}

/*# ********************************************************************
readロックを獲得する(try型)

返り値
 0:        成功
 -EBUSY:   失敗

ロック
 必須条件:      無し
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_dsm_try_r_lock(struct hvr_dsm_lock_word *lock)
{
	bool rc;		/*P1021446*/


	/* 再接続によるDSMリカバリ処理中は-EBUSY応答する*/
	rc = hvr_dsm_check_reconnect_mode(); 
	if (rc == 0) {
		return -EBUSY;
	}
	return hvr_dsm_try_r_lock_local(lock);	/*P1021462*/
}
/*P1021462 begin*/
/*# ********************************************************************
readロックを獲得する(try型)

返り値
 0:        成功
 -EBUSY:   失敗

ロック
 必須条件:      無し
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項 内部でのみ使用 reconnect_modeチェック無し
***********************************************************************/
int hvr_dsm_try_r_lock_local(struct hvr_dsm_lock_word *lock)
{
	unsigned long save_irq;
/*P1021462 end*/

	save_irq = 0;

	spin_lock_irqsave(&lock->dsm_lock, save_irq);
	
	/* write_lockが取得またはwrite_lock待ちされている場合はエラーにする */
	if ((lock->write_lock != 0) || (lock->preserved_write_lock != 0)) {
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_WARN, lock, "try-rlock-failed");
	    return -EBUSY;
	}
	
	/* read_lock獲得にする */
	lock->read_locks++;
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
	
	return(0);
}

/*# ********************************************************************
【新規の使用禁止】readロックを獲得する(ビジーループによるリトライにて獲得を試みる)

返り値
 0:        成功
 -EBUSY:   失敗

ロック
 必須条件:      無し
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
 本関数は01-02以降では抹消する。この関数を新規に使わないこと。
 割込み禁止内でhvr_dsm_r_lock(wait有)を使えない箇所で、止む無き場合に使用をする。
 hvr_dsm_r_lock()またはhvr_dsm_try_r_lock()を使うこと。
 本関数は0.1秒x100回のロック獲得のリトライを行う。(10秒間cpuがビジーになる)
 ***********************************************************************/
int hvr_dsm_r_lock_spin(struct hvr_dsm_lock_word *lock)
{
	int retries;
	int rc;


	retries = 0;
	while (retries < 100) {/*P1020847*/
		/* 暫定対応; 割込み禁止内でr_lock(wait有)を使えないため、
		   try_r_lockをビジーループリトライして使う。(max 10秒)
		 */
		rc = hvr_dsm_try_r_lock(lock);
		if (rc == 0) {
			return 0;
		}
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_WARN, lock, "rlock-atomic-rty");
		retries++;
		mdelay(100);/*P1020847*/
	}
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "rlock-atomic-failed");
	return -EBUSY;
}
/*P1021462 begin*/
/*# ********************************************************************
【新規の使用禁止】readロックを獲得する(ビジーループによるリトライにて獲得を試みる)

返り値
 0:        成功
 -EBUSY:   失敗

ロック
 必須条件:      base_lock
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
 本関数は01-02以降では抹消する。この関数を新規に使わないこと。
 割込み禁止内でhvr_dsm_r_lock(wait有)を使えない箇所で、止む無き場合に使用をする。
 hvr_dsm_r_lock()またはhvr_dsm_try_r_lock()を使うこと。
 本関数は0.1秒x100回のロック獲得のリトライを行う。(10秒間cpuがビジーになる)
 ***********************************************************************/
int hvr_dsm_r_lock_spin_no_base_lock(struct hvr_dsm_lock_word *lock)
{
	int retries;
	int rc;
	struct hvr_base *base;


	base = hvr_get_hvr_base();

	retries = 0;
	while (retries < 100) {/*P1020847*/
		/* 暫定対応; 割込み禁止内でr_lock(wait有)を使えないため、
		   try_r_lockをビジーループリトライして使う。(max 10秒)
		 */
		if (base->dsm_table->reconnect_mode == 0) {
			 rc = hvr_dsm_try_r_lock_local(lock);
			if (rc == 0) {
				return 0;
			}
		}
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_WARN, lock, "rlock-atomic-rty");
		retries++;
		mdelay(100);/*P1020847*/
	}
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "rlock-atomic-failed");
	return -EBUSY;
}
/*P1021462 end*/

/*# ********************************************************************
write_lock中であっても参照を許可する

返り値
 なし

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_dsm_dirty_r_lock(struct hvr_dsm_lock_word *lock)
{
	int dsm_type;
	unsigned long save_irq;
	struct hvr_dsm_common *common;
	
	
	save_irq = 0;
	/* clusterとrdev_dsmのどちらのロックか判定 */
	common = container_of(lock, struct hvr_dsm_common, lock);
	dsm_type = common->type;
	
	spin_lock_irqsave(&lock->dsm_lock, save_irq);
	switch (dsm_type) {
	case HVR_DSM_AREA_TYPE_CLUSTER: 
		/* cluster_lockの場合 */
		spin_lock(&lock->dsm_cluster_lock);
		break;
	
	case HVR_DSM_AREA_TYPE_RDEV: 
		/* rpl_dev_lockの場合 */
		spin_lock(&lock->dsm_rdev_lock);
		break;
		
	default:
		/* エラー処理 */
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		return(-EINVAL);
	}
	
	/* dirty read要求であることをセット */
	lock->dirty_read = 1;
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
	
	return(0);
}


/*# ********************************************************************
readロックを解放する

返り値
 0:        成功
 

ロック
 必須条件:      無し
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_dsm_r_unlock(struct hvr_dsm_lock_word *lock)
{
	int dsm_type;
	unsigned long save_irq;
	struct hvr_dsm_common *com;


	save_irq = 0;
	com = container_of(lock, struct hvr_dsm_common, lock);
	dsm_type = com->type;
	spin_lock_irqsave(&lock->dsm_lock, save_irq);
	
	/* dirty read要求のunlockの場合は、
	   dirty用に排他したグローバル面のロックを解放 */
	if (lock->dirty_read == 1) {
		lock->dirty_read = 0;
		dsm_type = com->type;

		switch (dsm_type) {
		case HVR_DSM_AREA_TYPE_CLUSTER: 
			/* cluster_lockの場合 */
			spin_unlock(&lock->dsm_cluster_lock);
			break;
		
		case HVR_DSM_AREA_TYPE_RDEV: 
			/* rpl_dev_lockの場合 */
			spin_unlock(&lock->dsm_rdev_lock);
			break;
		
		default:
			/* エラー処理 */
			spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
			HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL,
				lock, "r-unlock-internal-fail");
			return(-EINVAL);
		}
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
	} else {
		/* read_lockを解放する */
		lock->read_locks--;
	
		/* write_lock待ちをwakeupする */
		/* write_lock待ちがいない場合は、read_lock待ちをすべて起こす。*/
		if (lock->preserved_write_lock != 0) {
			spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
			wake_up(&lock->write_waiters);
		} else {
			spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
			wake_up_all(&lock->read_waiters);
		}
	}
	
	return(0);
}


/*P1010450 begin*/
/*# ********************************************************************
自ホスト内だけでwriteロックを獲得する(相手ホストが切り離されている)

返り値
 0:      成功
 XX

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_dsm_w_lock_force(struct hvr_dsm_lock_word *lock, int expired_time, unsigned int lock_id)	/*P1020785*/
{
	int	rc;
	unsigned long save_irq;
/*P1020785 begin*/
	struct hvr_dsm_lock_info	*lock_info;
/*P1020785 end*/
	int	trc_level;					/*P1020916*/


	lock_info = NULL;					/*P1020917*/
/*P1020785 begin*/
	spin_lock_irqsave(&lock->dsm_lock, save_irq);
/*P1020916 begin*/
	if (lock->force_lock == 0) {
		/* 初回はトレースレベルをERR*/
		trc_level = HVR_DSM_TRC_LEVEL_ERR;
	} else {
		/* 2回目以降はDEBUG*/
		trc_level = HVR_DSM_TRC_LEVEL_DEBUG;
	}
/*P1020916 end*/
	
	lock_info = hvr_dsm_lock_list_check(lock, lock_id);	/*P1020940*/
	
/*P1020917 begin*/
	if (lock_info == NULL) {				/*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, lock, "w-lock-force-err");
		return -EINVAL;
	}
/*P1020917 end*/
	
	HVR_DSM_TRACE(trc_level, lock, "w_lck-force-begin");	/*P1020916*/
	
/*P1020785 end*/
	hvr_dsm_set_log(lock, HVR_W_LOCK_REQ_SEND, lock_id);	/*P1020785*//*P1020940*/
	
	if (lock->acq_w_lock_info != lock_info) {		/*P1020916*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
		/* 自身の状態をwrite_lock状態にする */
		rc = hvr_dsm_wait_w_lock(lock, expired_time, lock_id);	/*P1020785*/
		if (rc != 0) {
			HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, lock, "w-lock-req-err");
			return -ETIMEDOUT;
		}
/*P1020940 begin*/
		spin_lock_irqsave(&lock->dsm_lock, save_irq);
		lock_info = hvr_dsm_lock_list_check(lock, lock_id);
		if (lock_info == NULL) {
			spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
			HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, lock, "w-lock-force-err");
			return -ETIMEDOUT;
		}
/*P1020940 end*/
	}							/*P1020916*/
	
	lock->self_lock_req = HVR_DSM_W_LOCK_SELF_REQ;
	lock->recv_count = 0;
	lock->force_lock = 1;	/* 以降強制モードでロック処理を行う */
	
	hvr_dsm_set_log(lock, HVR_W_LOCK_OTHER_REQ_COMP_SEND, lock_id);	/*P1020785*//*P1020940*/

	HVR_DSM_TRACE(trc_level, lock, "w_lck-force-success");		/*P1020916*/
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
	
	return 0;

}
/*P1010450 end*/

/*# ********************************************************************
writeロックを獲得する

返り値
 0:      成功
 XX

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
　・expired_timeに0が指定されている場合は、自ホストのみでロック続行する
　・TCP応答待ちやwait_eventのタイムアウト時間はexpired_timeの指定-2秒
　　としているため、expired_timeに0としない場合は3以上を指定すること
  ・P1021446
    呼び出し元はhvr_dsm_w_lockを使用すること。本APIを直に呼ぶのはDSM内部のみ。
    外部から呼び出された場合はホスト再接のDSMリカバリ処理完了を待つ。
    DSMリカバリ処理から呼び出すときのみin_reconnectが1。
***********************************************************************/
int hvr_dsm_w_lock_local(struct hvr_dsm_lock_word *lock, int expired_time, unsigned int in_reconnect)	/*P1021446*/
{
	int	rc;
	struct hvr_base *base;
	struct hvr_host *self_host;
	struct hvr_connection *conn;
	int type;
	int stype;
	unsigned long		save_irq;
	struct hvr_dsm_lock_info	*lock_info;		/*P1020785*/
	unsigned long long		set_timeout;		/*P1020785*/
	unsigned int lock_id;	/*P1021092*/
	int	send_rc;					/*P1021371*/

	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-lock-begin");
	save_irq = 0;
	base = hvr_get_hvr_base();
	self_host = &base->self_host;


/*P1021446 begin*/
	/*外部から呼び出された場合はホスト再接のDSMリカバリ処理完リカバリ */
	/*DSMリカバリ処理から呼び出すときのみin_reconnectが1*/
	if (in_reconnect == 0) {
		rc = wait_event_timeout(base->dsm_table->reconnect_waiters, 
		        hvr_dsm_check_reconnect_mode(),
		        msecs_to_jiffies(expired_time * 1000));	/*P1020977*/
		if (rc <= 0) {
			HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "rlock-sig-intrpt");
			return(-ETIMEDOUT);
		}
	}
/*P1021446 end*/
/*P1020785 begin*/
	lock_info = kmalloc(sizeof(struct hvr_dsm_lock_info), GFP_KERNEL);
	if (lock_info == NULL) {
		return (-ENOMEM);
	}
	memset(lock_info, 0, sizeof(struct hvr_dsm_lock_info));

	/* 指定された時間でタイマセットする */
	/* expired_timeが0の場合は固定値30sとする */
	if (expired_time == 0) {
		set_timeout = jiffies + HVR_SEC_TO_HZ(HVR_W_LOCK_TIMEOUT);
	} else {
		set_timeout = jiffies + HVR_SEC_TO_HZ(expired_time);
	}
	spin_lock_irqsave(&lock->dsm_lock, save_irq);
	lock_info->lock = lock;
	lock_id = hvr_get_new_lock_id(lock);	/*P1021092*/
	lock_info->lock_id = lock_id;		/*P1020913*//*P1021092*/
	lock_info->pid = current->pid;
	/* 要求元となるホストのポインタを保存 */		/*P1010450*/
	lock_info->req_host = self_host;			/*P1010450*/
	
	/* 処理中のlock_wordはリストへ追加する */
	list_add_tail(&lock_info->lock_list,
			&lock->lock_list_head);

	lock_info->w_lock_to_fn = hvr_w_lock_timeout;
	lock_info->w_lock_to_status = HVR_DSM_TM_STS_ACTIVE;
	
	timer_setup(&lock_info->w_lock_timer, lock_info->w_lock_to_fn, 0);
	lock_info->w_lock_timer.expires = set_timeout;
	mod_timer(&lock_info->w_lock_timer, set_timeout);
/*P1020785 end*/

/*P1010450 begin*/
	/* 自ホストのみでロック処理を継続するかチェックする */
//	spin_lock_irqsave(&lock->dsm_lock, save_irq);
	if (expired_time == 0 ||
	    lock->force_lock != 0) {
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		rc = hvr_dsm_w_lock_force(lock, expired_time, lock_id);	/*P1020785*//*P1021092*/
/*P1020785 begin*/
		if (rc != 0) {
			hvr_dsm_timer_del_and_lock_info_free(
				lock, lock_id);	/*P1020918*//*P1020940*//*P1021092*/
		}
/*P1020785 end*/
		return rc;
	}
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);

	/* 強制モードではないが、すでに相手が切り離されている場合は
	 * 自ホストのみで継続する*/
	rc = hvr_dsm_check_split_stat(lock);
	if (rc != 0) {
		rc = hvr_dsm_w_lock_force(lock, expired_time, lock_id);	/*P1020785*//*P1021092*/
/*P1020785 begin*/
		if (rc != 0) {
			hvr_dsm_timer_del_and_lock_info_free(
				lock, lock_id);	/*P1020918*//*P1020940*//*P1021092*/
		}
/*P1020785 end*/
		return rc;
	}
/*P1010450 end*/

	spin_lock_irqsave(&lock->dsm_lock, save_irq);			/*P1020940*/
	hvr_dsm_set_log(lock, HVR_W_LOCK_REQ_SEND, lock_id);	/*P1020785*//*P1020940*//*P1021092*/

	lock->expired_time = expired_time;			/*P1020785*/
	
	/* 自分がロック制御ホストの場合はwrite_lock確保処理を呼び出す */
	if (lock->write_lock_owner == self_host) {
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		rc = hvr_dsm_w_lock_issue_send(lock, NULL, HVR_DSM_W_LOCK_SELF_REQ,
			lock_id);			/*P1020785*//*P1021092*/
		if (rc != 0) {					/*P1010450*/
/*P1020785 begin*/
			hvr_dsm_timer_del_and_lock_info_free(
				lock, lock_id);	/*P1020918*//*P1020940*//*P1021092*/
/*P1020785 end*/
			HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-failed");
			return rc;				/*P1010450*/
		}						/*P1010450*/
		spin_lock_irqsave(&lock->dsm_lock, save_irq);		/*P1020940*/
		hvr_dsm_set_log(lock, HVR_W_LOCK_REQ_COMP_RECV, lock_id);	/*P1020785*//*P1020940*//*P1021092*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
		init_completion(&lock->w_lock_done);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "wlock-req-other-wait");
		wait_for_completion(&lock->w_lock_done);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "wlock-req-other-wait-done");

		spin_lock_irqsave(&lock->dsm_lock, save_irq);		/*P1021371*/
		rc = lock->w_lock_rc;					/*P1021371*/
/*P1021402 begin*/
		/* エラーかつ、強制モードで動作しない場合は
		 * ロックカウントをデクリメントして、
		 * 待機中のロック要求をwakeupする */
		if (rc != 0 &&
		    lock->force_lock != 1) {
			if (lock->write_lock != 0) {
				lock->write_lock--;
			}
			if (lock->preserved_write_lock != 0) {
				wake_up(&lock->write_waiters);
			} else {
				wake_up_all(&lock->read_waiters);
			}
		}
/*P1021402 end*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq); 	/*P1021371*/
		return rc;						/*P1021371*/
	}
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);

	/* 自分がロック制御ホストでない場合は、
	   TCPでロック制御ホストにwrite_lock確保依頼をする */
	conn = hvr_get_connection_by_hosts(
		self_host,
		lock->write_lock_owner);
	if (conn == NULL) {
/*P1020785 begin*/
		hvr_dsm_timer_del_and_lock_info_free(
			lock, lock_id);	/*P1020918*//*P1020940*//*P1021092*/
/*P1020785 end*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, lock, "wlock-req-master-fail");
		return -EINVAL;
	}

	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "wlock-req-master-wait");
	type = HVR_PKT_TYP_DSM;
	stype = HVR_PKT_STYPE_W_LOCK;
	rc = hvr_dsm_tcp_send_wait(lock,
			conn,
			type,
			stype,
			lock_id);			/*P1020785*//*P1021092*/
	if(rc == 0  /* && lock->w_lock_rc == HVR_DSM_RC_W_LOCK_ALLOWED */) {
	/* FIXME: Workaround ★★他のホストで成功したか否かの結果をどこにも設定していない
	          (今のTCP通信ライブラリとの処理構造上、設定できるタイミングが存在しない)
	          上記判定は「送信できていればOK」とだけ判定している */
		/* ロック要求が成功している */
		spin_lock_irqsave(&lock->dsm_lock, save_irq);		/*P1020940*/
		hvr_dsm_set_log(lock, HVR_W_LOCK_REQ_COMP_RECV, lock_id);	/*P1020785*//*P1020940*//*P1021092*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-lock-success");
		return 0;
	}
	if (rc != 0) {
		send_rc = rc;					/*P1021371*/
		/* エラー処理 */
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-failed");
/*P1020741 begin*/
		/* 相手が切り離されているかチェックし、切り離されている場合は
		 * 自ホストのみで継続する*/
		rc = hvr_dsm_check_split_stat(lock);
		if (rc != 0) {
			rc = hvr_dsm_w_lock_force(lock, expired_time, lock_id);	/*P1020785*//*P1021092*/
/*P1020785 begin*/
			if (rc != 0) {
				hvr_dsm_timer_del_and_lock_info_free(
					lock, lock_id);	/*P1020918*//*P1020940*//*P1021092*/
			}
/*P1020785 end*/
			return rc;
		}
/*P1020741 end*/
/*P1020785 begin*/
		hvr_dsm_timer_del_and_lock_info_free(
			lock, lock_id);	/*P1020918*//*P1020940*//*P1021092*/
/*P1020785 end*/
		return send_rc;					/*P1021371*/
	}
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-req-failed");

	return -EBUSY;
}


/*# ********************************************************************
writeロックを獲得する(wait型)

返り値
 0:        成功
 -ETIMEOUT: 失敗

ロック
 必須条件:      無し
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
 hvr_dsm_w_lock()内で使用するため、外部からコールしてはならない
***********************************************************************/
int hvr_dsm_wait_w_lock(struct hvr_dsm_lock_word *lock, int timeout, unsigned int lock_id) /*P1020785*/
{
	int rc;
	unsigned long irq;
/*P1020785 begin*/
	struct hvr_dsm_lock_info	*lock_info;
/*P1020785 end*/

	
	lock_info = NULL;					/*P1020917*/
	/* write_lock獲得を試みる */
	rc = hvr_dsm_try_w_lock(lock, 1, lock_id);		/*P1020785*/
	
/*P1020785 begin*/
	spin_lock_irqsave(&lock->dsm_lock, irq);
	lock_info = hvr_dsm_lock_list_check(lock, lock_id);	/*P1020940*/
/*P1020785 end*/
/*P1020917 begin*/
	if (lock_info == NULL) {				/*P1020982*//*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, irq);	/*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-timeout"); /*P1020940*/
		return(-ETIMEDOUT);				/*P1020940*/
	}
	if (lock_info->w_lock_to_status == HVR_DSM_TM_STS_FIRED) { /*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, irq);	/*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-timeout"); /*P1020940*/
		return(-ETIMEDOUT);				/*P1020940*/
	}							/*P1020940*/
/*P1020917 end*/
	/* 獲得できない場合は待つ */
	if (rc != 0) {
/*P1020785 begin*/
		spin_unlock_irqrestore(&lock->dsm_lock, irq);	/*P1020940*/
		wait_event(lock->write_waiters, 		/*P1021580*/
			hvr_dsm_try_w_lock(lock, 2, lock_id) >= 0);
		/* タイムアウトしている場合は、エラー終了する */
		spin_lock_irqsave(&lock->dsm_lock, irq);
/*P1020940 begin*/
		lock_info = hvr_dsm_lock_list_check(lock, lock_id);
		if (lock_info == NULL) {
			spin_unlock_irqrestore(&lock->dsm_lock, irq);
			HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-timeout");
			return(-ETIMEDOUT);
		}
/*P1020940 end*/
		if (lock_info->w_lock_to_status == HVR_DSM_TM_STS_FIRED) {
/*P1020785 end*/
			lock->preserved_write_lock--;
			spin_unlock_irqrestore(&lock->dsm_lock, irq);
			HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-timeout");
			return(-ETIMEDOUT);
		}
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_WARN, lock, "w-lock-rty-recoverd");
	}
	
/*P1020785 begin*/
	/* 獲得できたエントリをロックワードに保存 */
	lock->acq_w_lock_info = lock_info;
	spin_unlock_irqrestore(&lock->dsm_lock, irq);
/*P1020785 end*/

	return(0);
}

/*P1010450 begin*/
/*# ********************************************************************
自ホスト内だけでupdateする(相手ホストが切り離されている)

返り値
 0:      成功
負の値：失敗

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_dsm_update_force(struct hvr_dsm_common *com)
{
	int  dsm_type;
	struct hvr_dsm_lock_word *lock;
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_dsm_rdev	*dsm_rdev;
	unsigned long		save_irq;


	lock = &com->lock;
/*P1020940 begin*/
	spin_lock_irqsave(&lock->dsm_lock, save_irq);
	if (lock->acq_w_lock_info->w_lock_to_status == HVR_DSM_TM_STS_FIRED) {
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		return -1;
	}
/*P1020940 end*/
	
	dsm_type = com->type;
	/* 強制的にupdateするので、seqnoは10あげておく*/
	com->seqno = com->seqno + 10;
	switch (dsm_type) {
	case HVR_DSM_AREA_TYPE_CLUSTER: 
		dsm_cluster = (struct hvr_dsm_cluster *)com;
		
		spin_lock(&lock->dsm_cluster_lock);
		/* グローバル面をロールバック面に退避 */
		memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_ROLLBACK], 
		       &dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
		       sizeof(struct hvr_dsm_cluster_entry));
		
		/* ローカル面からグローバル面への反映を実行する。*/
		memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
			&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
			sizeof(struct hvr_dsm_cluster_entry));
		spin_unlock(&lock->dsm_cluster_lock);

		break;
	
	case HVR_DSM_AREA_TYPE_RDEV:
		dsm_rdev = (struct hvr_dsm_rdev *)com;
		
		spin_lock(&lock->dsm_rdev_lock);
		/* グローバル面をロールバック面に退避 */
		memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_ROLLBACK], 
		       &dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		       sizeof(struct hvr_dsm_rdev_entry));
		
		/* ローカル面からグローバル面への反映を実行する。*/
		memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
			&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
			sizeof(struct hvr_dsm_rdev_entry));
		spin_unlock(&lock->dsm_rdev_lock);

		break;
		
	default:
		/* エラー処理 */
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, lock, "update-invalid-type");
		return(-EINVAL);	
	}
	
	lock->force_lock = 1;	/* 以降強制モードでロック処理を行う */

	hvr_dsm_set_log(lock,
			HVR_UPDATE_REQ_COMP_RECV,
			lock->acq_w_lock_info->lock_id);	/*P1020785*//*P1020940*/
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
	return(0);
}
/*P1010450 end*/

/*# ********************************************************************
【write_lock実行ホスト】共有メモリ領域の更新をロック制御ホストへ要求する

返り値
 0:      成功
 XX

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_dsm_update(struct hvr_dsm_common *com)
{
	int  rc;
	int  dsm_type;
	struct hvr_dsm_lock_word *lock;
	struct hvr_dsm_cluster	*dsm_cluster;	
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_dsm_packet   *packet;
	struct hvr_connection	*conn;
	struct hvr_base		*base;
	struct hvr_host		*self_host;
	unsigned long		save_irq;			/*P1010450*/


	packet = kmalloc(sizeof(struct hvr_dsm_packet), GFP_KERNEL);
	if (packet == NULL){
		return -ENOMEM;
	}

	lock = &com->lock;
	dsm_type = com->type;
	switch (dsm_type) {
	case HVR_DSM_AREA_TYPE_CLUSTER: 
		dsm_cluster = (struct hvr_dsm_cluster *)com;
		break;
	
	case HVR_DSM_AREA_TYPE_RDEV:
		dsm_rdev = (struct hvr_dsm_rdev *)com;
		break;
		
	default:
		/* エラー処理 */
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, lock, "update-invalid-type");
		kfree(packet);		/*P1010636*/
		return(-EINVAL);	
	}
	
	spin_lock_irqsave(&lock->dsm_lock, save_irq);		/*P1020940*/
	if (lock->acq_w_lock_info->w_lock_to_status == HVR_DSM_TM_STS_FIRED) { /*P1020785*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
		kfree(packet);		/*P1010636*/
		return(-EINVAL);
	}
	hvr_dsm_set_log(lock,
			HVR_UPDATE_REQ_SEND,
			lock->acq_w_lock_info->lock_id); /*P1020785*//*P1020940*/
	
/*P1010450 begin*/
	/* 自ホストのみでロック処理を継続するかチェックする */
	if (lock->force_lock != 0) {
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		rc = hvr_dsm_update_force(com);
		kfree(packet);		/*P1010636*/
		return rc;
	}
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);

	/* 強制モードではないが、すでに相手が切り離されている場合は
	 * 自ホストのみで継続する*/
	rc = hvr_dsm_check_split_stat(lock);
	if (rc != 0) {
		rc = hvr_dsm_update_force(com);
		kfree(packet);		/*P1010636*/
		return rc;
	}
/*P1010450 end*/

	/* 自分がロック制御ホストの場合は、他ホストへの更新要求処理を呼び出す */
	base = hvr_get_hvr_base();
	self_host = &base->self_host;
	if (lock->write_lock_owner == self_host) {
		
		/* 他のホストへ更新要求をする */
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "update-req-other-wait");
		init_completion(&lock->w_lock_done);
		rc = hvr_dsm_update_local_tcp_other_host(
			com,
			packet,
			lock->acq_w_lock_info->lock_id);	/*P1020940*/
		
		if (rc != 0) {					/*P1020940*/
			lock->w_lock_rc = rc;			/*P1020940*/
		} else {					/*P1020940*/
			wait_for_completion(&lock->w_lock_done);
		}						/*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "update-req-done");

		kfree(packet);
		hvr_dsm_update_rollback_form_global(lock);		/*P1020785*/
		return(lock->w_lock_rc);
	}
	
	/* 自分がロック制御ホストでない場合は、
	   TCPでロック制御ホストに共有メモリ領域を更新を依頼する */
	conn = hvr_get_connection_by_hosts(
		&base->self_host,
		lock->write_lock_owner);
	if (conn == NULL) {
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, lock, "update-req-other-failed");
		kfree(packet);		/*P1010636*/
		return -EINVAL;
	}

	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "update-req-master-wait");
	rc = hvr_dsm_tcp_send_wait(lock,
		conn,
		HVR_PKT_TYP_DSM,
		HVR_PKT_STYPE_UPDATE,
		lock->acq_w_lock_info->lock_id);		/*P1020785*/
	if (rc != 0) {
		/* エラー処理 */
		if (rc == ETIMEDOUT) {				/*P1020919*/
			rc = hvr_dsm_update_force(com);		/*P1020919*/
		}						/*P1020919*/
	}
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "update-req-master-done");
	kfree(packet);
	hvr_dsm_update_rollback_form_global(lock);		/*P1020785*/
	return(rc);
}


/*P1010450 begin*/
/*# ********************************************************************
自ホスト内だけでunlockする(相手ホストが切り離されている)

返り値
 0:        成功
 

ロック
 必須条件:      無し
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_dsm_w_unlock_force(struct hvr_dsm_lock_word *lock,
			unsigned int lock_id)			/*P1020940*/
{
	unsigned long save_irq;
	int rc;							/*P1021409*/


	spin_lock_irqsave(&lock->dsm_lock, save_irq);		/*P1020940*/
	hvr_dsm_set_log(lock, HVR_W_UNLOCK_REQ_SEND, lock_id); /*P1020785*//*P1020940*/

	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
/*P1021409 begin*/
	rc = hvr_dsm_w_unlock_issue(lock, lock_id);		/*P1020940*//*P1021409*/
	spin_lock_irqsave(&lock->dsm_lock, save_irq);
	if (rc == 0) {
		if (lock->write_lock != 0) {
			lock->write_lock--;
		}
	}
/*P1021409 end*/
	lock->force_lock = 1;	/* 以降強制モードでロック処理を行う */
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);

	return(0);
}
/*P1010450 end*/

/*# ********************************************************************
【write_lock実行ホスト】writeロックを解放する

返り値
 0:        成功
 

ロック
 必須条件:      無し
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_dsm_w_unlock(struct hvr_dsm_lock_word *lock)
{
	struct hvr_base *base;
	struct hvr_host *self_host;
	struct hvr_connection *conn;
	unsigned long irq;
	int type;
	int stype;
	int rc;
	unsigned long		save_irq;			/*P1010450*/


	/* 自分がロック制御ホストの場合は直接unlock処理を呼び出す */
	base = hvr_get_hvr_base();
	self_host = &base->self_host;
	
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-unlock-begin");
	spin_lock_irqsave(&lock->dsm_lock, save_irq);
	hvr_dsm_set_log(lock, HVR_W_UNLOCK_REQ_SEND, lock->acq_w_lock_info->lock_id); /*P1020785*//*P1020940*/

/*P1010450 begin*/
	/* 自ホストのみでロック処理を継続するかチェックする */
	if (lock->force_lock != 0) {
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		rc = hvr_dsm_w_unlock_force(lock, lock->acq_w_lock_info->lock_id); /*P1020940*/
		return rc;
	}
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);

	/* 強制モードではないが、すでに相手が切り離されている場合は
	 * 自ホストのみで継続する*/
	rc = hvr_dsm_check_split_stat(lock);
	if (rc != 0) {
		rc = hvr_dsm_w_unlock_force(lock, lock->acq_w_lock_info->lock_id); /*P1020940*/
		return rc;
	}
/*P1010450 end*/

	if (lock->self_lock_req == HVR_DSM_W_LOCK_SELF_REQ) {
		init_completion(&lock->w_lock_done);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-unlock-other-wait");
		rc = hvr_recv_dsm_w_unlock_tcp_other_host(
			lock,
			lock->acq_w_lock_info->lock_id);		/*P1020940*/
		if (rc != 0) {
			/* エラー処理 */
		}
		wait_for_completion(&lock->w_lock_done);
/*P1021409 begin*/
		spin_lock_irqsave(&lock->dsm_lock, irq);
		if (lock->w_lock_rc == 0 && lock->write_lock != 0) {
			lock->write_lock--;
		}
/*P1021409 end*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-unlock-other-done");
	} else {
		/* 自分がロック制御ホストでない場合は、
		   TCPでロック制御ホストにunlockを依頼する */
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-unlock-master-wait");
		conn = hvr_get_connection_by_hosts(
			&base->self_host,
			lock->write_lock_owner);
		if (conn == NULL) {
			HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, lock, "w-unlock-master-failed");
			return -EINVAL;
		}

		type = HVR_PKT_TYP_DSM;
		stype = HVR_PKT_STYPE_W_UNLOCK;
		rc = hvr_dsm_tcp_send_wait(lock,
					conn,
					type,
					stype,
					lock->acq_w_lock_info->lock_id);	/*P1020785*/
		if (rc != 0) {
			/* エラー処理 */
		}
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-unlock-master-done");
		spin_lock_irqsave(&lock->dsm_lock, irq);	/*P1021409*/
	}
	
	/* 実行ホストwrite_lockのタイマー解除 */
	// del_timer_sync(&lock->w_lock_timer);
	
/*P1021409 delete*/
	if (lock->preserved_write_lock != 0) { 
/*P1021409 delete*/
		wake_up(&lock->write_waiters);
	} else {
/*P1021409 delete*/
		wake_up_all(&lock->read_waiters);
	}
	spin_unlock_irqrestore(&lock->dsm_lock, irq);	/*P1021409*/
	
	return(0);
}


/***********************************************************************
 受信ハンドラ(内部関数)
***********************************************************************/

/*# ********************************************************************
【(1aの受信)要求元→ロック制御ホスト】hvr_dsm_w_lock要求受け付け処理

返り値
 0:        成功
 

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_recv_dsm_w_lock(
	struct hvr_tcp_recvmsg_mng *recvmng, 
	struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	struct hvr_dsm_lock_word *lock;
	struct hvr_dsm_packet *pkt;
	struct hvr_dsm_lock_instance *instance;

	unsigned long		save_irq;			/*P1020785*/
	struct hvr_dsm_lock_info	*lock_info;		/*P1020785*/
	unsigned long long		set_timeout;		/*P1020785*/
	int rc;							/*P1021371*/


	/* 要求内容(引数)を取得する */
	pkt = hvr_dsm_get_packet_from_recvmng(recvmng);
	lock = hvr_dsm_get_lock_word_by_packet(pkt);

	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-lock-recv");
	
/*P1021371 begin*/
	/* 相手が切り離されているかチェックする */
	rc = hvr_dsm_check_split_stat(lock);
	if (rc != 0) {
		/* 切り離されている場合は、w_lock不可で応答する */
		recvmng->resp_payload_size = sizeof(struct hvr_dsm_packet);
		recvmng->resp_payload = (char *)pkt;
		pkt->rc = -ENOTCONN;
		recvmng->result = -ENOTCONN;
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-recv-err");
		rc = hvr_tcp_send_response(recvmng);
		spin_lock_irqsave(&lock->dsm_lock, save_irq);
		hvr_dsm_set_log(lock, HVR_W_LOCK_MASTER_REQ_RECV, pkt->lock_id);
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-lock-recv-end");
		return (-ENOTCONN);
	}
/*P1021371 end*/
/*P1020785 begin*/
	lock_info = kmalloc(sizeof(struct hvr_dsm_lock_info), GFP_KERNEL);
	if (lock_info == NULL) {
		return (-ENOMEM);
	}
	memset(lock_info, 0, sizeof(struct hvr_dsm_lock_info));

	/* 指定された時間でタイマセットする */
	/* expired_timeが0の場合は固定値30sとする */
	if (pkt->timeout == 0) {
		set_timeout = jiffies + HVR_SEC_TO_HZ(HVR_W_LOCK_TIMEOUT);
	} else {
		set_timeout = jiffies + HVR_SEC_TO_HZ(pkt->timeout);
	}
	spin_lock_irqsave(&lock->dsm_lock, save_irq);
	lock_info->lock = lock;
	lock_info->lock_id = pkt->lock_id;
	lock_info->pid = current->pid;
	
	/* 処理中のlock_wordはリストへ追加する */
	list_add_tail(&lock_info->lock_list,
			&lock->lock_list_head);

	lock_info->w_lock_to_fn = hvr_w_lock_timeout;
	lock_info->w_lock_to_status = HVR_DSM_TM_STS_ACTIVE;
	
	timer_setup(&lock_info->w_lock_timer, lock_info->w_lock_to_fn, 0);
	lock_info->w_lock_timer.expires = set_timeout;
	mod_timer(&lock_info->w_lock_timer, set_timeout);
	
	hvr_dsm_set_log(lock, HVR_W_LOCK_MASTER_REQ_RECV, lock_info->lock_id);	/*P1020940*/
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);		/*P1020940*/
/*P1020785 end*/

	instance = kmalloc(sizeof(struct hvr_dsm_lock_instance), GFP_KERNEL);
/*P1020702 begin */
	if (instance == NULL) {
/*P1020785 begin*/
		hvr_dsm_timer_del_and_lock_info_free(
			lock, pkt->lock_id);	/*P1020918*//*P1020940*//*P1021092*/
/*P1020785 end*/
		return (-ENOMEM);
	}
/*P1020702 end */
	instance->parent = lock;
	instance->data = (void *)recvmng;
	instance->lock_id = pkt->lock_id;			/*P1020785*/

	/* 他のホストへのロック確保要求を起動する */
	INIT_WORK(&instance->work, hvr_dsm_w_lock_issue);
	schedule_work(&instance->work);

	/* recvmngはhvr_dsm_w_lock_callback_on_masterで使用し解放する */
	return HVR_TCP_RECV_OPE_NEED_KEEP_RECVMNG;
}


/*# ********************************************************************
全ホストへロック要求の送信

返り値
 0:      成功
 -ETIMEOUT: 失敗

ロック
 必須条件:      無し
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_dsm_w_lock_issue_send(					/*P1010450*/
	struct hvr_dsm_lock_word *lock,
	struct hvr_tcp_recvmsg_mng *recvmng,
	int self_req,
	unsigned int lock_id)					/*P1020785*/
{
	int rc;
	int timeout;
	int i;
	struct hvr_connection *conn;
	int type;
	int stype;
	struct hvr_base *base;
	unsigned long save_irq;
	struct hvr_dsm_lock_info	*lock_info;		/*P1020940*/

	save_irq = 0;
	base = hvr_get_hvr_base();
	
/*P1021083 begin*/
	/* lockにロック確保全体のタイムアウト時間が指定されていない場合、
	 * またはデフォルト+バッファ時間より長い場合、デフォルトでタイムアウト
	 * それ以外の場合はロック確保全体のタイムアウト時間より
	 * バッファ時間分短くタイムアウト(最小1秒)
	 */
	if ((lock->expired_time == 0) ||
	    (lock->expired_time >
	    	HVR_TCP_RES_TIMEOUT_DSM + HVR_W_LOCK_BUFFER_TIME)) {
		timeout = HVR_SEC_TO_HZ(HVR_TCP_RES_TIMEOUT_DSM);	 /*P1010450*/
	} else {
		if (lock->expired_time - HVR_W_LOCK_BUFFER_TIME < 1) {
			timeout = HVR_SEC_TO_HZ(1);
		} else {
			timeout = HVR_SEC_TO_HZ(
				lock->expired_time - HVR_W_LOCK_BUFFER_TIME);
		}
	}
/*P1021083 end*/
	
	/* 自身の状態をwrite_lock状態にする */
	rc = hvr_dsm_wait_w_lock(lock, timeout, lock_id);	/*P1020785*/
	if (rc != 0) {
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, lock, "w-lock-req-err");
		return(-ETIMEDOUT);				/*P1010450*/
	}
	/* ロック要求を他のホストから受けている場合は、応答先の情報を保管 */
	lock->recvmng = recvmng;
	
	spin_lock_irqsave(&lock->dsm_lock, save_irq);
/*P1020940 begin*/
	lock_info = hvr_dsm_lock_list_check(lock, lock_id);
	if (lock_info == NULL) {
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-req-err");
		return(-ETIMEDOUT);
	}
/*P1020940 end*/
	lock->self_lock_req = self_req;
	lock->recv_count = 0;
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);

	/* write_lockを確保出来る場合は、他ホストへwrite_lock確保を送信する */
	/* コールバック関数として、hvr_dsm_w_lock_other_host_callbackを指定する */
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if ((base->cluster.host[i] != &base->self_host) &&
		    (base->cluster.host[i] != NULL)) {
			conn = hvr_get_connection_by_hosts(
				&base->self_host,
				base->cluster.host[i]);
			if (conn == NULL) {
				continue;
			}

			type = HVR_PKT_TYP_DSM;
			stype = HVR_PKT_STYPE_W_LOCK_REQ_OTHER_HOST;
			rc = hvr_dsm_tcp_send_nowait(lock,
					hvr_dsm_w_lock_callback_on_master,
					conn, type, stype,
					lock_id);		/*P1020785*//*P1020913*/
			if (rc != 0) {
				/* エラー処理 */
				HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, lock, "w-lock-req-err");
			}
			else {
				spin_lock_irqsave(&lock->dsm_lock, save_irq);
				lock->recv_count++;
				spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
			}
		}
	}

	spin_lock_irqsave(&lock->dsm_lock, save_irq);		/*P1020940*/
	hvr_dsm_set_log(lock, HVR_W_LOCK_MASTER_REQ_SEND, lock_id); /*P1020785*//*P1020940*/
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
	
	return 0;						/*P1010450*/
}

/*# ********************************************************************
【ロック制御ホスト】ロック制御ホストから全ホストへロック要求の送信

返り値
 0:      成功
 -ETIMEOUT: 失敗

ロック
 必須条件:      無し
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
void hvr_dsm_w_lock_issue(struct work_struct *work)
{
	struct hvr_dsm_lock_word *lock;
	struct hvr_dsm_lock_instance *instance;
	int rc;							/*P1010450*/
/*P1020785 begin*/
	unsigned long			save_irq;
	struct hvr_dsm_lock_info	*lock_info;
/*P1020785 end*/


	/*P1010663 delete */

	instance = container_of(work, struct hvr_dsm_lock_instance, work);
	lock = instance->parent;
	lock_info = NULL;					/*P1020917*/

/*P1020785 begin*/
	spin_lock_irqsave(&lock->dsm_lock, save_irq);
	lock_info = hvr_dsm_lock_list_check(lock, instance->lock_id);	/*P1020940*/
/*P1020785 end*/
/*P1020917 begin*/
	if (lock_info == NULL) {				/*P1020982*//*P1020940*/
		/* すでにリストにない場合はタイムアウトして削除された後に
		 * workqueueが起動した場合なので、何もせずに終了する */
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-aborted-err");
		return;
	}
/*P1020917 end*/

	if (lock_info->w_lock_to_status == HVR_DSM_TM_STS_FIRED) { /*P1020785*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-aborted-err");
		return;//FIXME
	}

	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
	/* 実際に全ホストへロック要求の送信する処理の呼び出し */
	rc = hvr_dsm_w_lock_issue_send(lock, 		/*P1010450*/
		(struct hvr_tcp_recvmsg_mng *)instance->data, 
		HVR_DSM_W_LOCK_OTHER_REQ,
		instance->lock_id);				/*P1020785*/
	
	if (rc != 0) {						/*P1010450*/
		/* 01-01:write_lockできなかった場合は、		 *P1010450*
		 * 要求元はTCPがタイムアウトするまで待つ */	/*P1010450*/
	}							/*P1010450*/

	kfree(instance);
}


/*# ********************************************************************
【全ホスト】hvr_dsm_w_lock要求受け付け処理(1b)
  write_lockが即時確保できなかった場合の遅延処理

返り値
 0:        成功
 

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
void hvr_recv_dsm_w_lock_other_hosts_delay(struct work_struct *wk)
{
	struct hvr_dsm_lock_instance *lock_instance;
/*P1020785 begin*/
	unsigned long			save_irq;
	struct hvr_dsm_lock_info	*lock_info;
/*P1020785 end*/

	
	lock_instance = container_of(wk, struct hvr_dsm_lock_instance, work);
	lock_info = NULL;					/*P1020917*/

/*P1020785 begin*/
	spin_lock_irqsave(&lock_instance->parent->dsm_lock, save_irq);
	lock_info = hvr_dsm_lock_list_check(			/*P1020940*/
			lock_instance->parent,			/*P1020940*/
			lock_instance->lock_id);		/*P1020940*/
/*P1020785 end*/
/*P1020917 begin*/
	if (lock_info == NULL) {				/*P1020982*//*P1020940*/
		/* すでにリストにない場合はタイムアウトして削除された後に
		 * workqueueが起動した場合なので、領域解放して終了する */
		spin_unlock_irqrestore(&lock_instance->parent->dsm_lock, save_irq); /*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock_instance->parent, "w-lock-aborted-err");
		kfree(lock_instance);
		return;
	}
/*P1020917 end*/

	if (lock_info->w_lock_to_status == HVR_DSM_TM_STS_FIRED) { /*P1020785*/
		spin_unlock_irqrestore(&lock_instance->parent->dsm_lock, save_irq); /*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock_instance->parent, "w-lock-aborted-err"); /*P1020917*/
		kfree(lock_instance);						  /*P1020917*/
		return;
	}
	
	spin_unlock_irqrestore(&lock_instance->parent->dsm_lock, save_irq); /*P1020940*/
	lock_instance->rc = hvr_dsm_wait_w_lock(
		lock_instance->parent,
		lock_instance->timeout,
		lock_instance->lock_id);			/*P1020785*/
	lock_instance->fn(lock_instance);

	kfree(lock_instance);
}

/*# ********************************************************************
【全ホスト】hvr_dsm_w_lock要求受け付け処理(1b)
write_lockが即時確保できなかった場合のロック制御ホストへのレスポンス処理

返り値
 0:        成功
 

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
void hvr_recv_dsm_w_lock_other_hosts_delay_cmpl(
	struct hvr_dsm_lock_instance *instance)
{
	struct hvr_tcp_recvmsg_mng *recvmng;
	struct hvr_dsm_packet *pkt;
/*P1020785 begin*/
	unsigned long			save_irq;
	struct hvr_dsm_lock_word	*lock;
	struct hvr_dsm_lock_info	*lock_info;
/*P1020785 end*/
	unsigned int lock_id;					/*P1020940*/
	
	recvmng = (struct hvr_tcp_recvmsg_mng *)instance->data;
	pkt = (struct hvr_dsm_packet *)recvmng->resp_payload;
	lock_info = NULL;					/*P1020917*/
	
	/* 結果をロック制御ホストへ応答する */
	pkt->rc = instance->rc;
	recvmng->result = instance->rc;
	lock = instance->parent;			/*P1020785*/
	lock_id = instance->lock_id;				/*P1020940*/

	hvr_tcp_send_response(recvmng);
	hvr_tcp_destroy_recvmng(recvmng);

	spin_lock_irqsave(&lock->dsm_lock, save_irq);
	hvr_dsm_set_log(lock,
			HVR_W_LOCK_OTHER_REQ_COMP_SEND,
			lock_id);			/*P1020785*//*P1020940*/
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
}


/*# ********************************************************************
hvr_dsm_w_lock要求受け付け処理(1b)

返り値
 0:        成功
 

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_recv_dsm_w_lock_other_hosts(
	struct hvr_tcp_recvmsg_mng *recvmng, 
	struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	struct hvr_dsm_lock_word *lock;
	struct hvr_dsm_packet *pkt;
	struct hvr_dsm_lock_instance *lock_instance;
	struct hvr_base *base;					/*P1020940*/

/*P1020785 begin*/
	struct hvr_dsm_lock_info	*lock_info;
	unsigned long long		set_timeout;
	unsigned long			save_irq;
/*P1020785 end*/
	
	/* 要求内容(引数)を取得する */
	pkt = hvr_dsm_get_packet_from_recvmng(recvmng);
	lock = hvr_dsm_get_lock_word_by_packet(pkt);
	base = hvr_get_hvr_base();				/*P1020940*/

	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-lock-recv");

/*P1021371 begin*/
	/* 相手が切り離されているかチェックする */
	rc = hvr_dsm_check_split_stat(lock);
	if (rc != 0) {
		/* 切り離されている場合は、w_lock不可で応答する */
		recvmng->resp_payload_size = sizeof(struct hvr_dsm_packet);
		recvmng->resp_payload = (char *)pkt;
		pkt->rc = -ENOTCONN;
		recvmng->result = -ENOTCONN;
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-recv-err");
		rc = hvr_tcp_send_response(recvmng);
		spin_lock_irqsave(&lock->dsm_lock, save_irq);
		hvr_dsm_set_log(lock, HVR_W_LOCK_OTHER_REQ_RECV, pkt->lock_id);
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-lock-recv-end");
		return (-ENOTCONN);
	}
/*P1021371 end*/
/*P1020785 begin*/
	/* 対象のhvr_dsm_lock_infoを探す */
	lock_info = NULL;
	spin_lock_irqsave(&lock->dsm_lock, save_irq);
	lock_info = hvr_dsm_lock_list_check(lock, pkt->lock_id);	/*P1020940*/

	/* lock_infoを確保していなかったら確保してリストに追加、タイマーをセット */
	if (lock_info == NULL) {					/*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		lock_info = kmalloc(sizeof(struct hvr_dsm_lock_info), GFP_KERNEL);
		if (lock_info == NULL) {
			return (-ENOMEM);
		}
		memset(lock_info, 0, sizeof(struct hvr_dsm_lock_info)); /*P1020903*/
	
		spin_lock_irqsave(&lock->dsm_lock, save_irq);
		
		/* 指定された時間でタイマセットする */
		/* expired_timeが0の場合は固定値30sとする */
		if (pkt->timeout == 0) {
			set_timeout = jiffies + HVR_SEC_TO_HZ(HVR_W_LOCK_TIMEOUT);
		} else {
			set_timeout = jiffies + HVR_SEC_TO_HZ(pkt->timeout);
		}
		lock_info->lock = lock;
		lock_info->pid = current->pid;
	
		/* 処理中のlock_wordはリストへ追加する */
		list_add_tail(&lock_info->lock_list,
				&lock->lock_list_head);

		lock_info->w_lock_to_fn = hvr_w_lock_timeout;
		lock_info->w_lock_to_status = HVR_DSM_TM_STS_ACTIVE;
		lock_info->lock_id = pkt->lock_id;
	
		timer_setup(&lock_info->w_lock_timer, lock_info->w_lock_to_fn, 0);
		lock_info->w_lock_timer.expires = set_timeout;
		mod_timer(&lock_info->w_lock_timer, set_timeout);
	} 
/*P1020785 end*/

	if (lock_info->w_lock_to_status == HVR_DSM_TM_STS_FIRED) { /*P1020785*/
/*P1020785 begin*/
		/* 自身が要求元の場合は領域を解放 */		/*P1020940*/
		if (lock_info->req_host == &base->self_host) {	/*P1020940*/
			list_del_init(&lock_info->lock_list);
			kfree(lock_info);
			lock->acq_w_lock_info = NULL;
		}						/*P1020940*/
/*P1020785 end*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020785*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-aborted");
		return(-EFAULT);
	}
	hvr_dsm_set_log(lock, HVR_W_LOCK_OTHER_REQ_RECV, pkt->lock_id);	/*P1020785*//*P1020940*/
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020785*//*P1020940*/
	
	/* 自ホストを即write_lock状態にできるか試す */
	rc = hvr_dsm_try_w_lock(lock, 0, pkt->lock_id);	/*P1020785*//*P1021092*/
	recvmng->resp_payload_size = sizeof(struct hvr_dsm_packet);
	recvmng->resp_payload = (char *)pkt;
	if (rc == 0) {
		/* 即時成功した場合*/
/*P1020785 begin*/
		/* 獲得できたエントリをロックワードに保存 */
		spin_lock_irqsave(&lock->dsm_lock, save_irq);
/*P1020940 begin*/
		lock_info = hvr_dsm_lock_list_check(lock, pkt->lock_id);
		/* タイムアウトしていたら終了 */
		if (lock_info == NULL) {
			spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
			HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-aborted");
			return(-ETIMEDOUT);
		} else if (lock_info->w_lock_to_status == HVR_DSM_TM_STS_FIRED) {
			if (lock_info->req_host == &base->self_host) {	/*P1020940*/
				list_del_init(&lock_info->lock_list);
				kfree(lock_info);
				lock->acq_w_lock_info = NULL;
			}						/*P1020940*/
			spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
			HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-aborted");
			return(-ETIMEDOUT);
		}
/*P1020940 end*/
		lock->acq_w_lock_info = lock_info;
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
/*P1020785 end*/
		/* 結果をロック制御ホストへ応答する */
		pkt->rc = rc;
		recvmng->result = rc;
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-lock-resp");
		hvr_tcp_send_response(recvmng);
		spin_lock_irqsave(&lock->dsm_lock, save_irq);		/*P1020940*/
		hvr_dsm_set_log(lock, HVR_W_LOCK_OTHER_REQ_COMP_SEND, pkt->lock_id);	/*P1020785*//*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-lock-resp-end");
	}
	else {  /* 即時確保できなければ遅延実行する。
		また,ロック制御ホストへのレスポンス(2b)もこの結果の後に実行*/
		lock_instance = kmalloc(
			sizeof(struct hvr_dsm_lock_instance), GFP_KERNEL);
/*P1020703 begin */
		if (lock_instance == NULL) {
/*P1020785 begin*/
			hvr_dsm_timer_del_and_lock_info_free(
					lock, pkt->lock_id);	/*P1020918*//*P1020940*/
/*P1020785 end*/
			return (-ENOMEM);
		}
/*P1020703 end */
		lock_instance->parent = lock;
		lock_instance->timeout = pkt->timeout;
		lock_instance->fn = hvr_recv_dsm_w_lock_other_hosts_delay_cmpl;
		lock_instance->rc = 0;
		lock_instance->data = (void *)recvmng;
		lock_instance->lock_id = pkt->lock_id;		/*P1020913*//*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-lock-resp-delayed");
		INIT_WORK(&lock_instance->work,
			hvr_recv_dsm_w_lock_other_hosts_delay);
		schedule_work(&lock_instance->work);
		/* recvmngはhvr_recv_dsm_w_lock_other_hosts_delay_cmplで使用し、解放 */
		return HVR_TCP_RECV_OPE_NEED_KEEP_RECVMNG;
	}
	return (0);
}

/*# ********************************************************************
writeロックを獲得する(try型)

返り値
 0:        成功
 1:	失敗(内部エラー waitを解除する)				*P1020785*
 2：	失敗(タイムアウト waitを解除する)			*P1020785*
 -EBUSY:   失敗

ロック
 必須条件:      無し
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
 hvr_dsm_w_lock()内で使用するため、外部からコールしてはならない
 第二引数はロックの予約状態(lock->preserved_write_lock)を制御する。
     0: preserved_write_lockを変更しない
     1: ロック取得できない場合に、preserved_write_lockをインクリメントし
        待機状態をセットする。
        (ロック獲得待機に入る初回にのみ使用する)
     2: ロック取得できたときに、preserved_write_lockをデクリメントし
        待機状態を解除する
        (ロック獲得待機に入った後の、再度の獲得確認の時に使用する)
***********************************************************************/
int hvr_dsm_try_w_lock(struct hvr_dsm_lock_word *lock, int preserve_ctrl, unsigned int lock_id)
{
	unsigned long save_irq;
/*P1020785 begin*/
	struct hvr_dsm_lock_info	*lock_info;
/*P1020785 end*/

	save_irq = 0;
	spin_lock_irqsave(&lock->dsm_lock, save_irq);
	
/*P1020785 begin*/
	lock_info = hvr_dsm_lock_list_check(lock, lock_id);	/*P1020940*/
	/* 対象のものがリストに積まれていなかったらエラー */
	if (lock_info == NULL) {				/*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-try-lock-err");
		return 1;
	}
	
	if (lock_info->w_lock_to_status == HVR_DSM_TM_STS_FIRED) {
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-try-lock-err");
		return 2;
	}
/*P1020785 end*/
	
	/* read_lock,write_lockのどちらかが取得されている場合はエラーにする */
	if (preserve_ctrl == 2) {
		if ((lock->write_lock != 0) ||
		    (lock->read_locks != 0)) {
			spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
			HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_WARN, lock, "w-try-lock-to");
			return -EBUSY;
		}
	} else {
		if ((lock->write_lock != 0) || (lock->read_locks != 0) || 
		    (lock->preserved_write_lock >= 1)) {
			if (preserve_ctrl == 1) {
				lock->preserved_write_lock++;
			}
			spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
			HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_WARN, lock, "w-try-lock-to");
			return -EBUSY;
		}
	}

	if (preserve_ctrl == 2) {
		/* 以前、待ち状態をセット(+1)済。
		   待ち状態を解除する */
		lock->preserved_write_lock--;
	}
	/* write_lock獲得にする */
	lock->write_lock++;
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
	
	return(0);
}


/*# ********************************************************************
【ロック制御ホスト】他ホストへのwrite_lock確保要求に対するコールバック(1c)

返り値
 0:      成功
 -ETIMEOUT: 失敗

ロック
 必須条件:      無し
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
void hvr_dsm_w_lock_callback_on_master(void *ptr)
{
	int rc;
	unsigned long save_irq;
	struct hvr_dsm_lock_word	*lock;
	struct hvr_dsm_packet		*pkt;
	struct hvr_tcp_sendmsg_mng    *sendmng;
	struct hvr_tcp_recvmsg_mng		*recvmng;
	int				expired_time;	/*P1010450*/
	struct hvr_dsm_lock_info	*lock_info;	/*P1020940*/
	unsigned int lock_id;				/*P1020940*/


	save_irq = 0;
	/* 応答された内容を取得する */
	sendmng = ptr;
	
	if (sendmng->result != 0) {
/*P1010450 begin*/
		/* TCPがタイムアウトした場合は
		 * 自ホストのみでロック処理を実施する */
		/* タイムアウト以外のエラーの場合はエラー終了する *//*P1021371*/
		lock = (struct hvr_dsm_lock_word *)sendmng->private;
		expired_time = HVR_W_LOCK_TIMEOUT;
		if (lock->self_lock_req == 1) {		/*P1020940*/
			if (sendmng->result == -ETIMEDOUT) {		/*P1021371*/
				rc = hvr_dsm_w_lock_force(
					lock,
					expired_time,
					lock->acq_w_lock_info->lock_id); /*P1020785*//*P1020940*/
				sendmng->result = rc;
			} else {					/*P1020940*//*P1021371*/
/*P1021371 begin*/
				/* ロック制御ホストからのw_lock要求の場合、
				 * TCPのタイムアウト以外のエラー
				 * (相手ホストからw_lock拒否など)のときは、
				 * タイマ,lock_infoを設定済みのため
				 * 削除する。 */
				hvr_dsm_timer_del_and_lock_info_free(
					lock,
					lock->acq_w_lock_info->lock_id);
			}
/*P1021371 end*/
		}					/*P1020940*/
/*P1010450 end*/
		hvr_dsm_callback_err((struct hvr_dsm_lock_word *)sendmng->private,
					sendmng,
					lock->self_lock_req);		/*P1020914*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-callback-err");
		return;
	}
	
	pkt = hvr_dsm_get_packet_from_sendmng(ptr);
	lock = hvr_dsm_get_lock_word_by_packet(pkt);
	recvmng = lock->recvmng;

	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-lock-callback");

	spin_lock_irqsave(&lock->dsm_lock, save_irq);
	lock_id = pkt->lock_id;					   /*P1020940*/
	lock_info = hvr_dsm_lock_list_check(lock, lock_id);        /*P1020940*/
	if (lock_info == NULL) {				   /*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq); /*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-callback-aborted"); /*P1020940*/
		hvr_tcp_destroy_sendmng(sendmng);		   /*P1020940*/
		return;						   /*P1020940*/
	} else if (lock_info->w_lock_to_status == HVR_DSM_TM_STS_FIRED) { /*P1020785*//*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq); /*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-callback-aborted");
		hvr_tcp_destroy_sendmng(sendmng);
		return;
	}
	
	/* 戻ってきたホスト数をカウントする */
	lock->recv_count--;
	
	/* 応答が成功、かつ他のホストからの応答待ちの場合は終了する */
	if ((pkt->rc == 0) &&
	    (lock->recv_count > 0)) {
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-lock-callback-count");
		hvr_tcp_destroy_sendmng(sendmng);
		return;
	}
	
	/* 失敗の場合、応答数によって後処理をする */
	if (pkt->rc != 0) {
		/* ★4ホストの場合はリーダー選出等やる */

		/* 2ホスト構成の場合はエラーで終了する */
		rc = pkt->rc;
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);

		/* 応答待ちプロセスを起床する */
		complete(&lock->w_lock_done);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-lock-callback-success");
		hvr_tcp_destroy_sendmng(sendmng);
		return;
	}
		
	hvr_dsm_set_log(lock, HVR_W_LOCK_MASTER_REQ_COMP_RECV, lock_id); /*P1020785*//*P1020940*/
	
	/* 全ホストからの応答が揃ったら
	   lock->recv_countは次の要求用に0クリアしておく */
	lock->recv_count = 0;
	
//	/* 全てのホストから成功が返ってきていればロックIDを設定する */
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);

	/* 自分自身が要求元の場合は、応答待ちプロセスを起床する */
	if (lock->self_lock_req == 1) {
		complete(&lock->w_lock_done);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-lock-callback-success");
		hvr_tcp_destroy_sendmng(sendmng);
		return;
	}
	/* w_lock結果を要求元に送信する */
	recvmng->resp_payload_size = sizeof(struct hvr_dsm_packet);
	recvmng->resp_payload = (char *)pkt;
	pkt->rc = 0;
	recvmng->result = 0;
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-lock-callback-send");
	rc = hvr_tcp_send_response(recvmng);
	hvr_tcp_destroy_recvmng(recvmng);
	hvr_tcp_destroy_sendmng(sendmng);
	spin_lock_irqsave(&lock->dsm_lock, save_irq);		/*P1020940*/
	hvr_dsm_set_log(lock, HVR_W_LOCK_OTHER_REQ_COMP_SEND, lock_id);	/*P1020785*//*P1020940*/
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-lock-callback-end");

	return;
}


/*# ********************************************************************
ロック要求元ホストから、ロック制御ホストへのメモリ同期要求の受信
その後、ロック制御ホストから全ホストへローカル面の更新を要求

返り値
 0:      成功
 XX

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_recv_dsm_update(
	struct hvr_tcp_recvmsg_mng *recvmng, 
	struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	struct hvr_dsm_common *dsm_common;
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_dsm_lock_word *lock;
	struct hvr_dsm_packet    *packet;
	struct hvr_dsm_packet_update 	*packet_update;
	int	rc;
	struct hvr_dsm_lock_info	*lock_info;		/*P1020940*/
	unsigned long irq;					/*P1020940*/

	
	/* 要求内容(引数)を取得する */
	packet = hvr_dsm_get_packet_from_recvmng(recvmng);
	packet_update = (struct hvr_dsm_packet_update *)packet;
	dsm_common = hvr_dsm_get_mem_area(packet);
	if (dsm_common == NULL){
		/* エラー処理 */
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, NULL, "update-recv-invalid");
		return(-EINVAL);		
	}
	lock = &dsm_common->lock;

	spin_lock_irqsave(&lock->dsm_lock, irq);		/*P1020940*/
	lock_info = hvr_dsm_lock_list_check(lock, packet->lock_id);	/*P1020940*/
	if (lock_info == NULL) {				/*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, irq);	/*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "update-recv-aborted"); /*P1020940*/
		return(-ETIMEDOUT);				/*P1020940*/
	} else if (lock->acq_w_lock_info->w_lock_to_status
			== HVR_DSM_TM_STS_FIRED) {		/*P1020785*//*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, irq);	/*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "update-recv-aborted");
		return(-EFAULT);
	}
	hvr_dsm_set_log(lock, HVR_UPDATE_MASTER_REQ_RECV, packet->lock_id); /*P1020785*//*P1020940*/

	/* 受信したデータを自身のローカル面に反映する */
	switch (dsm_common->type) {
	case HVR_DSM_AREA_TYPE_CLUSTER: 
		dsm_cluster = (struct hvr_dsm_cluster *)dsm_common;
		hvr_recv_dsm_update_cluster(dsm_cluster, &packet_update->body.cluster);
		break;
	
	case HVR_DSM_AREA_TYPE_RDEV:
		dsm_rdev = (struct hvr_dsm_rdev *)dsm_common;
		hvr_recv_dsm_update_rdev(dsm_rdev, &packet_update->body.rdev);
		break;
		
	default:
		spin_unlock_irqrestore(&lock->dsm_lock, irq);	/*P1020940*/
		/* エラー処理 */
		return(-EINVAL);
	}

	/* 要求元への応答のため退避 */
	lock->recvmng = recvmng;
	spin_unlock_irqrestore(&lock->dsm_lock, irq);		/*P1020940*/

	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "update-recv-send");
	/* 各ホストに対してデータ本体を送信して更新要求をする */
	rc = hvr_dsm_update_local_tcp_other_host(
		dsm_common,
		packet,
		packet->lock_id); 				/*P1020940*/
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "update-recv-end");
	
	/* recvmngはhvr_dsm_update_global_callbackはで使用し、解放する */
	return HVR_TCP_RECV_OPE_NEED_KEEP_RECVMNG;
}

/*# ********************************************************************
サブルーチン: 共有メモリ領域(ローカル面)を更新する(クラスタ)

返り値
 0:      成功
 XX

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
void hvr_recv_dsm_update_cluster(
		struct hvr_dsm_cluster *dsm_cluster,
		struct hvr_dsm_cluster_entry *entry)
{
	struct hvr_dsm_lock_word *lock;

	
	lock = &dsm_cluster->cluster_lock;
	spin_lock(&lock->dsm_cluster_lock);
	/* グローバル面をロールバック面に退避 */
	memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_ROLLBACK], 
	       &dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
	       sizeof(struct hvr_dsm_cluster_entry));
	/* 受信したデータで自身のローカル面を更新 */
	memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
	       entry, 
	       sizeof(struct hvr_dsm_cluster_entry));
	spin_unlock(&lock->dsm_cluster_lock);
	
	return;
}

/*# ********************************************************************
サブルーチン: 共有メモリ領域(ローカル面)を更新する(rpl_dev)

返り値
 0:      成功
 XX

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
void hvr_recv_dsm_update_rdev(
	struct hvr_dsm_rdev *dsm_rdev,
	struct hvr_dsm_rdev_entry *entry)
{
	struct hvr_dsm_lock_word *lock;


	lock = &dsm_rdev->rpl_dev_lock;
	spin_lock(&lock->dsm_rdev_lock);
	/* 受信したデータで自身のローカル面更新 */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_ROLLBACK], 
	       &dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
	       sizeof(struct hvr_dsm_rdev_entry));
	/* 受信したデータで自身のローカル面更新 */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
	       entry, 
	       sizeof(struct hvr_dsm_rdev_entry));
	spin_unlock(&lock->dsm_rdev_lock);
	
	return;

}

/*# ********************************************************************
ロック制御ホストから各ホストに対してローカル面を送信する

返り値
 0:      成功
 XX

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_dsm_update_local_tcp_other_host(
	struct hvr_dsm_common *comm,
	struct hvr_dsm_packet *pkt,
	unsigned int lock_id)					/*P1020940*/
{
	struct hvr_base *base;
	struct hvr_connection *conn;
	struct hvr_dsm_lock_word *lock;
	int rc = 0;
	unsigned long irq;					/*P1020940*/
	struct hvr_dsm_lock_info	*lock_info;		/*P1020940*/

	base = hvr_get_hvr_base();

	lock = &comm->lock;
	
	spin_lock_irqsave(&lock->dsm_lock, irq);		/*P1020940*/
	lock_info = hvr_dsm_lock_list_check(lock, lock_id);	/*P1020940*/
	if (lock_info == NULL) {				/*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, irq);	/*P1020940*/
		return(-EFAULT);
	} else if (lock_info->w_lock_to_status
			== HVR_DSM_TM_STS_FIRED) {		/*P1020785*//*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, irq);	/*P1020940*/
		return(-EFAULT);
	}

	lock->recv_count = 0;
	spin_unlock_irqrestore(&lock->dsm_lock, irq);		/*P1020940*/
	
	/* コールバックとしてhvr_recv_dsm_update_local_callbackを指定 */
	for (int i = 0; i < HVR_MAX_HOSTS; i++) {
		if ((base->cluster.host[i] != &base->self_host) &&
		    (base->cluster.host[i] != NULL)) {
			conn = hvr_get_connection_by_hosts(
				&base->self_host,
				base->cluster.host[i]);
			if (conn == NULL) {
				continue;
			}

			rc = hvr_dsm_tcp_send_nowait(&comm->lock,
					hvr_dsm_update_local_callback,
					conn,
					HVR_PKT_TYP_DSM,
					HVR_PKT_STYPE_UPDATE_LOCAL_OTHER_HOST,
					lock_id);	/*P1020785*//*P1020940*/
			if (rc != 0) {
				/* エラー処理 */
			}
			else {
				lock->recv_count++;
			}
		}
		
	}
	
	spin_lock_irqsave(&lock->dsm_lock, irq);		/*P1020940*/
	hvr_dsm_set_log(lock, HVR_UPDATE_MASTER_LOCAL_SEND, pkt->lock_id); /*P1020785*//*P1020940*/
	spin_unlock_irqrestore(&lock->dsm_lock, irq);		/*P1020940*/

	return(rc);

}

/*# ********************************************************************
全ホスト: ロック制御ホストから送信されたローカル面を受信する

返り値
 0:        成功
 

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_recv_dsm_update_local_other_hosts(
	struct hvr_tcp_recvmsg_mng *recvmng, 
	struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int	rc = 0;
	struct hvr_dsm_packet		*packet;
	struct hvr_dsm_packet_update	*packet_update;
	struct hvr_dsm_common	*comm;
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_dsm_lock_word *lock;
	unsigned long irq;					/*P1020940*/
	struct hvr_dsm_lock_info	*lock_info;		/*P1020940*/
	
	
	/* 要求内容を取得する */
	packet = hvr_dsm_get_packet_from_recvmng(recvmng);
	packet_update = (struct hvr_dsm_packet_update *)packet;
	comm = hvr_dsm_get_mem_area(packet);
	if (comm == NULL){
		/* 不当なパケットである。パケットを無視する */
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, NULL, "update-l-recv-invalid");
		return 0;
	}
	lock = &comm->lock;
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "update-l-recv");

	spin_lock_irqsave(&lock->dsm_lock, irq);		/*P1020940*/
	lock_info = hvr_dsm_lock_list_check(lock, packet->lock_id);	/*P1020940*/
	if (lock_info == NULL) {				/*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, irq);	/*P1020940*/
		return(-EFAULT);				/*P1020940*/
	} else if (lock_info->w_lock_to_status			/*P1020940*/
			== HVR_DSM_TM_STS_FIRED) {		/*P1020785*//*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, irq);	/*P1020940*/
		return(-EFAULT);
	}
	hvr_dsm_set_log(lock, HVR_UPDATE_OTHER_LOCAL_RECV, packet->lock_id); /*P1020785*//*P1020940*/

	/* 受信したデータを自身のローカル面に反映し、
	   グルーバル面をロールバック面にコピーして退避する*/
	switch (comm->type) {
	case HVR_DSM_AREA_TYPE_CLUSTER: 
		dsm_cluster = (struct hvr_dsm_cluster *)comm;
		hvr_recv_dsm_update_cluster(dsm_cluster, &packet_update->body.cluster);

		spin_lock(&lock->dsm_cluster_lock);
		memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
			&packet_update->body.cluster, 
			sizeof(struct hvr_dsm_cluster_entry));
		spin_unlock(&lock->dsm_cluster_lock);
		break;
	
	case HVR_DSM_AREA_TYPE_RDEV:
		dsm_rdev = (struct hvr_dsm_rdev *)comm;
		hvr_recv_dsm_update_rdev(dsm_rdev, &packet_update->body.rdev);

		spin_lock(&lock->dsm_rdev_lock);
		memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
			&packet_update->body.rdev, 
			sizeof(struct hvr_dsm_rdev_entry));
		spin_unlock(&lock->dsm_rdev_lock);
		break;
		
	default:
		/* エラー処理 */
		spin_unlock_irqrestore(&lock->dsm_lock, irq);	/*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, lock, "update-l-recv-invalid");
		return(-EINVAL);
	}
	
	spin_unlock_irqrestore(&lock->dsm_lock, irq);		/*P1020940*/
	
	/* 受信したパケット本体を、返信用に使いまわす */
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "update-l-recv-rsp");
	packet->rc = rc;
	recvmng->result = rc;
	/* 成否をロック制御ホストへ送信する */
	recvmng->resp_payload = (char *)packet;
	recvmng->resp_payload_size = sizeof(struct hvr_dsm_packet);
	hvr_tcp_send_response(recvmng);
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "update-l-recv-end");

	spin_lock_irqsave(&lock->dsm_lock, irq);		/*P1020940*/
	hvr_dsm_set_log(lock, HVR_UPDATE_OTHER_LOCAL_COMP_SEND, packet->lock_id); /*P1020785*//*P1020940*/
	spin_unlock_irqrestore(&lock->dsm_lock, irq);		/*P1020940*/
	
	return(rc);
}



/*# ********************************************************************
【ロック制御ホスト】hvr_recv_dsm_updateでの他ホストへの更新要求と
データ本体送信に対するコールバック(2c)

返り値
 0:      成功
 -ETIMEOUT: 失敗

ロック
 必須条件:      無し
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
void hvr_dsm_update_local_callback(void *ptr)
{
	int rc;
	int type;
	int stype;
	unsigned long save_irq;
	struct hvr_dsm_lock_word	*lock;
	struct hvr_dsm_packet		*packet;
	struct hvr_base			*base;
	struct hvr_connection		*conn;
	struct hvr_tcp_sendmsg_mng	*sendmng;
	struct hvr_dsm_common		*comm;
	struct hvr_dsm_lock_info	*lock_info;		/*P1020940*/


	rc = 0;
	save_irq = 0;
	sendmng = (struct hvr_tcp_sendmsg_mng *)ptr;

	if (sendmng->result != 0) {
/*P1010450 begin*/
		/* TCPがタイムアウトした場合は
		 * 自ホストのみでロック処理を実施する */
		lock = (struct hvr_dsm_lock_word *)sendmng->private;	/*P1010694*/
		comm = container_of(lock, struct hvr_dsm_common, lock);	/*P1010694*/
		if (lock->self_lock_req == 1) {				/*P1020940*/
			rc = hvr_dsm_update_force(comm);
			sendmng->result = rc;
		}
/*P1010450 ned*/
		hvr_dsm_callback_err((struct hvr_dsm_lock_word *)sendmng->private,
					sendmng,
					lock->self_lock_req);		/*P1020914*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "update-l-callback-err");
		return;
	}

	/* 要求内容を取得する */
	packet = hvr_dsm_get_packet_from_sendmng(ptr);
	lock = hvr_dsm_get_lock_word_by_packet(packet);

	spin_lock_irqsave(&lock->dsm_lock, save_irq);		/*P1020940*/
	lock_info = hvr_dsm_lock_list_check(lock, packet->lock_id);	/*P1020940*/
	if (lock_info == NULL) {				/*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
		hvr_tcp_destroy_sendmng(sendmng);		/*P1020940*/
		return;						/*P1020940*/
	} else if (lock_info->w_lock_to_status == HVR_DSM_TM_STS_FIRED) { /*P1020785*//*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
		hvr_tcp_destroy_sendmng(sendmng);		/*P1020940*/
		return;
	}

	lock->recv_count--;
	/* 応答が成功、かつ他のホストからの応答待ちの場合は終了する */
	if ((packet->rc == 0) &&
	    (lock->recv_count > 0)) {
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "update-l-callback-count");
		hvr_tcp_destroy_sendmng(sendmng);
		return;
	}
	
	/* 失敗の場合、応答数によって後処理をする */
	if (packet->rc != 0) {
		/* 4ホストの場合はエラーになっているホスト数に応じた処理をする */



		/* 2ホスト構成の場合はエラーが返ってきたらエラーにして終了。*/
		rc = packet->rc;
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "update-l-callback-res-err");
		hvr_tcp_destroy_sendmng(sendmng);
		return;
	}
		
	/* 全ホストからの応答が揃ったら
	   lock->recv_countは次の要求用に0クリアしておく */
	lock->recv_count = 0;

	hvr_dsm_set_log(lock, HVR_UPDATE_MASTER_LOCAL_COMP_RECV, packet->lock_id); /*P1020785*//*P1020940*/

	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);

	base = hvr_get_hvr_base();

	/* 全て成功であれば、各ホストへのグローバル面への反映指示を送信する。
	   (hvr_recv_dsm_update_global_callbackを指定する。) */
	for (int i = 0; i < HVR_MAX_HOSTS; i++) {
		if ((base->cluster.host[i] != &base->self_host) &&
		    (base->cluster.host[i] != NULL)) {
			conn = hvr_get_connection_by_hosts(
				&base->self_host,
				base->cluster.host[i]);
			if (conn == NULL) {
				continue;
			}

			type = HVR_PKT_TYP_DSM;
			stype = HVR_PKT_STYPE_UPDATE_GLOBAL_OTHER_HOST;
			rc = hvr_dsm_tcp_send_nowait(lock,
					hvr_dsm_update_global_callback,
					conn,
					type,
					stype,
					lock->acq_w_lock_info->lock_id);	/*P1020785*/
			if (rc != 0) {
				/* エラー処理 */
				HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "update-l-callback-send-fail");
			}
			else {
				lock->recv_count++;	
			}
		}
	}
	
	spin_lock_irqsave(&lock->dsm_lock, save_irq);		/*P1020940*/
	hvr_dsm_set_log(lock, HVR_UPDATE_MASTER_GLOBAL_SEND, packet->lock_id); /*P1020785*//*P1020940*/
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "update-l-callback-end");
	hvr_tcp_destroy_sendmng(sendmng);

	return;
}


/*# ********************************************************************
各ホストでのupdate失敗による中止要求に対する処理

返り値
 0:        成功
 

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_recv_dsm_update_stop_other_hosts(
	struct hvr_tcp_recvmsg_mng *recvmng, 
	struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	
	
	rc = 0;
	
	/* update失敗した場合の処理を行う */
	/* update完了を待っているスレッドを起こすなど */
	
	
	
	/* 成否をロック制御ホストへ送信する */
	recvmng->result = 0;
	recvmng->resp_payload_size = 0;
	recvmng->resp_payload = NULL;
	hvr_tcp_send_response(recvmng);
	
	return(rc);
}



/*# ********************************************************************
各ホストでのグローバル面への反映指示の受信(3a)

返り値
 0:        成功
 

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_recv_dsm_update_global_other_hosts(
	struct hvr_tcp_recvmsg_mng *recvmng, 
	struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	struct hvr_base		*base;
	struct hvr_dsm_packet   *packet;
	struct hvr_dsm_common   *comm;
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_dsm_lock_word	*lock;
	unsigned long irq;					/*P1020940*/
	struct hvr_dsm_lock_info	*lock_info;		/*P1020940*/
	
	
	rc = 0;
	
	/* 要求内容を取得する */
	packet = hvr_dsm_get_packet_from_recvmng(recvmng);
	comm = hvr_dsm_get_mem_area(packet);
	if (comm == NULL){
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, NULL, "update-g-recv-invalid");
		return -EINVAL;
	}
	lock = &comm->lock;

	spin_lock_irqsave(&lock->dsm_lock, irq);		/*P1020940*/
	lock_info = hvr_dsm_lock_list_check(lock, packet->lock_id);	/*P1020940*/
	if (lock_info == NULL) {				/*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, irq);	/*P1020940*/
		return(-EFAULT);				/*P1020940*/
	} else if (lock->acq_w_lock_info->w_lock_to_status
			== HVR_DSM_TM_STS_FIRED) {		/*P1020785*//*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, irq);	/*P1020940*/
		return(-EFAULT);
	}
	hvr_dsm_set_log(lock, HVR_UPDATE_OTHER_GLOBAL_RECV, packet->lock_id); /*P1020785*//*P1020940*/

	base = hvr_get_hvr_base();

	/* ローカル面からグローバル面への反映を実行する。*/
	switch (comm->type) {
	case HVR_DSM_AREA_TYPE_CLUSTER: 
		dsm_cluster = &base->dsm_table->dsm_cluster;
		spin_lock(&lock->dsm_cluster_lock);
		memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
			&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
			sizeof(struct hvr_dsm_cluster_entry));
		spin_unlock(&lock->dsm_cluster_lock);
		break;
	
	case HVR_DSM_AREA_TYPE_RDEV:
		dsm_rdev = &base->dsm_table->dsm_rdev[packet->rdev_id];
		spin_lock(&lock->dsm_rdev_lock);
		memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
			&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
			sizeof(struct hvr_dsm_rdev_entry));
		spin_unlock(&lock->dsm_rdev_lock);
		break;
		
	default:
		/* エラー処理 */
		spin_unlock_irqrestore(&lock->dsm_lock, irq);	/*P1020940*/
		return(-EINVAL);
	}
	spin_unlock_irqrestore(&lock->dsm_lock, irq);		/*P1020940*/
	
	/* 成否をロック制御ホストへ送信する */
	recvmng->resp_payload_size = sizeof(struct hvr_dsm_packet);
	recvmng->resp_payload = (char *)packet;
	packet->rc = 0;
	recvmng->result = 0;
	hvr_tcp_send_response(recvmng);
	
	spin_lock_irqsave(&lock->dsm_lock, irq);		/*P1020940*/
	hvr_dsm_set_log(lock, HVR_UPDATE_OTHER_GLOBAL_COMP_SEND, packet->lock_id); /*P1020785*//*P1020940*/
	spin_unlock_irqrestore(&lock->dsm_lock, irq);		/*P1020940*/
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, NULL, "update-g-recv-end");

	return(rc);
}


/*# ********************************************************************
【ロック制御ホスト】他ホストへのグローバル面更新要求に対するコールバック(3b)

返り値
 0:      成功

ロック
 必須条件:      無し
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
void hvr_dsm_update_global_callback(void *ptr)
{
	int dsm_type;
	unsigned long save_irq;
	struct hvr_base *base;
	struct hvr_dsm_packet	*packet;
	struct hvr_dsm_common	*comm;
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_tcp_recvmsg_mng *recvmng;
	struct hvr_tcp_sendmsg_mng *sendmng;
	struct hvr_dsm_lock_word	*lock;
	int	rc;		/*P1010450*/
	struct hvr_dsm_lock_info	*lock_info;		/*P1020940*/
	unsigned int lock_id;					/*P1020940*/


	save_irq = 0;
	/* 要求内容を取得する */
	sendmng = (struct hvr_tcp_sendmsg_mng *)ptr;
	
	if (sendmng->result != 0) {
/*P1010450 begin*/
		/* TCPがタイムアウトした場合は
		 * 自ホストのみでロック処理を実施する */
		lock = (struct hvr_dsm_lock_word *)sendmng->private;	/*P1010694*/
		comm = container_of(lock, struct hvr_dsm_common, lock);	/*P1010694*/
		if (lock->self_lock_req == 1) {				/*P1020940*/
			rc = hvr_dsm_update_force(comm);
			sendmng->result = rc;
		}							/*P1020940*/
/*P1010450 end*/
		hvr_dsm_callback_err((struct hvr_dsm_lock_word *)sendmng->private,
					sendmng,
					lock->self_lock_req);		/*P1020914*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "update-g-callback-err");
		return;
	}

	packet = hvr_dsm_get_packet_from_sendmng(sendmng);
	comm = hvr_dsm_get_mem_area(packet);
	if (comm == NULL) {
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, NULL, "update-g-callback-invalid");
		hvr_tcp_destroy_sendmng(sendmng);
		return;
	}
	lock = &comm->lock;
	recvmng = lock->recvmng;

	spin_lock_irqsave(&lock->dsm_lock, save_irq);		/*P1020940*/
	lock_info = hvr_dsm_lock_list_check(lock, packet->lock_id);	/*P1020940*/
	if (lock_info == NULL) {				/*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, NULL, "update-g-callback-aborted"); /*P1020940*/
		hvr_tcp_destroy_sendmng(sendmng);		/*P1020940*/
		return;
	} else if (lock->acq_w_lock_info->w_lock_to_status
			== HVR_DSM_TM_STS_FIRED) {		/*P1020785*//*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, NULL, "update-g-callback-aborted");
		hvr_tcp_destroy_sendmng(sendmng);
		return;
	}

	/* 戻ってきたホスト数をカウントする */
	lock->recv_count--;
	
	/* 応答が成功、かつ他のホストからの応答待ちの場合は終了する */
	if ((packet->rc == 0) &&
	    (lock->recv_count > 0)) {
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, NULL, "update-g-callback-count");
		hvr_tcp_destroy_sendmng(sendmng);
		return;
	}
	
	dsm_type = comm->type;
	/* 失敗の場合、応答数によって後処理をする */
	if (packet->rc != 0) {
		/* ★4ホストの場合はエラーになっているホスト数に応じた処理をする */



		/* 2ホスト構成でエラーが返ってきた場合 */
		/* ★cluster_lockの場合は、相手の状態をdownにして成功 */
		if (dsm_type == HVR_DSM_AREA_TYPE_CLUSTER) {
			
		}
		
		/* ★rpl_dev_lock場合は、activityを確認して、
		  online-*であれば対象の擬似デバイスをonline-disableにして成功 */
		if (dsm_type == HVR_DSM_AREA_TYPE_RDEV) {
			
		}
	}
		
	/* 全ホストからの応答が揃ったら
	   lock->recv_countは次の要求用に0クリアしておく */
	lock->recv_count = 0;

	hvr_dsm_set_log(lock, HVR_UPDATE_MASTER_GLOBAL_COMP_RECV, packet->lock_id); /*P1020785*//*P1020940*/

	/* 全て成功であれば、自身のグローバル面への反映をする。*/
	/* 要求内容(引数)を取得する */
	base = hvr_get_hvr_base();

	/* 自身のローカル面からグローバル面への反映を実行する。*/
	switch (dsm_type) {
	case HVR_DSM_AREA_TYPE_CLUSTER: 
		dsm_cluster = &base->dsm_table->dsm_cluster;
		spin_lock(&lock->dsm_cluster_lock);
		memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
			&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
			sizeof(struct hvr_dsm_cluster_entry));
		spin_unlock(&lock->dsm_cluster_lock);
		break;
	
	case HVR_DSM_AREA_TYPE_RDEV:
		dsm_rdev = &base->dsm_table->dsm_rdev[packet->rdev_id];
		spin_lock(&lock->dsm_rdev_lock);
		memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
			&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
			sizeof(struct hvr_dsm_rdev_entry));
		spin_unlock(&lock->dsm_rdev_lock);
		break;
		
	default:
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		/* エラー処理 */
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, NULL, "update-g-callback-invalid");
		hvr_tcp_destroy_sendmng(sendmng);
		return;
	}

	/* 自分自身が要求元の場合は、応答待ちプロセスを起床する */
	if (lock->self_lock_req == 1) {
		/* 自分自身が要求元の場合は、そもそもtcpで要求は受けずに
		　 直接関数コールによりバイパスしているので、tcpでの結果応答はせず。
		   update()で待機中のプロセスだけ起床する*/
		lock->w_lock_rc = 0;  /* 成功 */
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		complete(&lock->w_lock_done);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, NULL, "update-g-callback-end");
		hvr_tcp_destroy_sendmng(sendmng);
		return;
	}

	hvr_dsm_update_rollback_form_global(lock);		/*P1020785*/
	lock_id = packet->lock_id;				/*P1020940*/

	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
	/* update成否を要求元へ送信する */
	recvmng->resp_payload_size = sizeof(struct hvr_dsm_packet);
	recvmng->resp_payload = (char *)packet;
	packet->rc = 0;
	recvmng->result = 0;
	hvr_tcp_send_response(recvmng);
	hvr_tcp_destroy_recvmng(recvmng);
	hvr_tcp_destroy_sendmng(sendmng);

	spin_lock_irqsave(&lock->dsm_lock, save_irq);		/*P1020940*/
	hvr_dsm_set_log(lock, HVR_UPDATE_MASTER_COMP_SEND, lock_id); /*P1020785*//*P1020940*/
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);	/*P1020940*/
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, NULL, "update-g-callback-end");

	return;
}

/*# ********************************************************************
【write_lock実行ホスト】hvr_dsm_update要求に対するコールバック(3c)

返り値
 0:      成功

ロック
 必須条件:      無し
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
void hvr_dsm_update_callback(void *ptr)
{
	struct hvr_dsm_packet *pkt;
	struct hvr_dsm_common *comm;
	struct hvr_tcp_sendmsg_mng *sendmng;
	struct hvr_dsm_lock_word *lock;					/*P1020785*/
	struct hvr_dsm_lock_info	*lock_info;		/*P1020940*/
	unsigned long irq;					/*P1020940*/

	sendmng = (struct hvr_tcp_sendmsg_mng *)ptr;
	pkt = hvr_dsm_get_packet_from_sendmng(sendmng);
	comm = hvr_dsm_get_mem_area(pkt);
	if( comm == NULL ){
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_CRITICAL, NULL, "update-callback-invalid");
		hvr_tcp_destroy_sendmng(sendmng);
		return;
	}

	lock = &comm->lock;						/*P1020785*/
	spin_lock_irqsave(&lock->dsm_lock, irq);		/*P1020940*/
	lock_info = hvr_dsm_lock_list_check(lock, pkt->lock_id);	/*P1020940*/
	if (lock_info == NULL) {				/*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, irq);	/*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, &comm->lock, "update-callback-aborted"); /*P1020940*/
		hvr_tcp_destroy_sendmng(sendmng);		/*P1020940*/
		return;						/*P1020940*/
	} else if (lock->acq_w_lock_info->w_lock_to_status ==
			HVR_DSM_TM_STS_FIRED) {			/*P1020785*//*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, irq);	/*P1020940*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, &comm->lock, "update-callback-aborted");
		hvr_tcp_destroy_sendmng(sendmng);
		return;
	}
	hvr_dsm_set_log(lock, HVR_UPDATE_REQ_COMP_RECV, pkt->lock_id); /*P1020785*//*P1020940*/
	spin_unlock_irqrestore(&lock->dsm_lock, irq);		/*P1020940*/

	/* 待機中のプロセスへの結果応答を作成する */
	comm->lock.w_lock_rc = pkt->rc;

	   /* 待機中のプロセスを起床 */
	hvr_tcp_send_operation_wait_callback(ptr);
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, &comm->lock, "update-callback-end");
	hvr_tcp_destroy_sendmng(sendmng);
	
	return;
}

/*# ********************************************************************
write_lockを解除する

返り値

ロック
 必須条件:      無し
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_dsm_w_unlock_issue(struct hvr_dsm_lock_word *lock,
				unsigned int lock_id)		/*P1020940*/
{
	unsigned long save_irq;
	struct hvr_dsm_lock_info	*lock_info;		/*P1020785*/

	save_irq = 0;
	lock_info = NULL;					/*P1020917*/
	spin_lock_irqsave(&lock->dsm_lock, save_irq);
	
/*P1020785 begin*/
	lock_info = hvr_dsm_lock_list_check(lock, lock_id);	/*P1020940*/
	if (lock_info != NULL) {				/*P1020913*//*P1020940*/
		lock_info = lock->acq_w_lock_info;
		/* タイマ起動中の場合はタイマ削除する */
		if (lock_info->w_lock_to_status == HVR_DSM_TM_STS_ACTIVE) {
			lock_info->w_lock_to_status = HVR_DSM_TM_STS_DEAD;
			spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
			del_timer_sync(&lock_info->w_lock_timer);
			spin_lock_irqsave(&lock->dsm_lock, save_irq);

/*P1020940 begin*/
			lock_info = hvr_dsm_lock_list_check(lock, lock_id);
			if (lock_info == NULL) {
				lock->self_lock_req = HVR_DSM_W_LOCK_OTHER_REQ;
				spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
				return -1;	/*P1021409*/
			}
/*P1020940 end*/
		}
		list_del_init(&lock_info->lock_list);
		kfree(lock_info);
		lock->acq_w_lock_info = NULL;
	}
/*P1020913 end*/
/*P1020785 end*/
/*P1021409 delete*/
	lock->self_lock_req = HVR_DSM_W_LOCK_OTHER_REQ;
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
	return 0;	/*P1021409*/
}

/*# ********************************************************************
ロック制御ホストから各ホストに対してunlockを送信する

返り値
 0:      成功
 XX

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_recv_dsm_w_unlock_tcp_other_host(
		struct hvr_dsm_lock_word *lock,
		unsigned int lock_id)				/*P1020940*/
{
	struct hvr_base *base;
	struct hvr_connection *conn;
	int type;
	int stype;
	int rc;
	unsigned long irq;					/*P1020940*/


	/* 各ホストに対して各ホストへ対象のロックの解除を要求する */
	base = hvr_get_hvr_base();
	for (int i = 0; i < HVR_MAX_HOSTS; i++) {
		if ((base->cluster.host[i] != &base->self_host) &&
		    (base->cluster.host[i] != NULL)) {
			conn = hvr_get_connection_by_hosts(
				&base->self_host,
				base->cluster.host[i]);
			if (conn == NULL) {
				continue;
			}

			type = HVR_PKT_TYP_DSM;
			stype = HVR_PKT_STYPE_W_UNLOCK_REQ_OTHER_HOST;
			rc = hvr_dsm_tcp_send_nowait(lock,
					hvr_dsm_w_unlock_callback_on_master,
					conn,
					type,
					stype,
					lock_id);		/*P1020785*//*P1020940*/
			if (rc != 0) {
				/* エラー処理 */
				HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "update-callback-aborted");
			}
			else {
				lock->recv_count++;
			}
		}
	}
	spin_lock_irqsave(&lock->dsm_lock, irq);		/*P1020940*/
	hvr_dsm_set_log(lock, HVR_W_UNLOCK_MASTER_REQ_SEND, lock_id); /*P1020785*//*P1020940*/
	spin_unlock_irqrestore(&lock->dsm_lock, irq);		/*P1020940*/

	return(rc);
}


/*# ********************************************************************
【ロック制御ホスト】writeロックを解放する(4a)

返り値
 0:      成功
 XX

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_recv_dsm_w_unlock(
		struct hvr_tcp_recvmsg_mng *recvmng,
		struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	struct hvr_dsm_lock_word *lock;
	struct hvr_dsm_packet *packet;
/*P1020785 begin*/
	unsigned long save_irq;
	struct hvr_dsm_lock_info	*lock_info;
/*P1020785 end*/

	packet = hvr_dsm_get_packet_from_recvmng(recvmng);
	lock = hvr_dsm_get_lock_word_by_packet(packet);

	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-unlock-recv");

	/* 要求元への応答のため退避 */
	lock->recvmng = recvmng;
/*P1020785 begin*/
	lock_info = NULL;
	spin_lock_irqsave(&lock->dsm_lock, save_irq);
	lock_info = hvr_dsm_lock_list_check(lock, packet->lock_id);	/*P1020940*/

	/* すでに解放済みの場合は何もしない */
	if (lock_info == NULL) {					/*P1020982*//*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-unlock-recv-aborted");
		return(-EFAULT);
	}
	
	hvr_dsm_set_log(lock, HVR_W_UNLOCK_MASTER_RECV, packet->lock_id); /*P1020940*/

	if (lock_info->w_lock_to_status == HVR_DSM_TM_STS_FIRED) {
		/* カウンタを0に戻し、処理中リストから削除して領域を解放 */
		if (lock->write_lock != 0) {
			lock->write_lock--;
		}
		list_del_init(&lock_info->lock_list);
		kfree(lock_info);
		lock->acq_w_lock_info = NULL;
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
/*P1020785 end*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-unlock-recv-aborted");
		return(-EFAULT);
	}
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);		/*P1020785*/

	/* 各ホストに対して各ホストへ対象のロックの解除を要求する */
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-unlock-recv-send");
	rc = hvr_recv_dsm_w_unlock_tcp_other_host(lock, packet->lock_id); /*P1020940*/
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-unlock-recv-end");

	/* recvmngはhvr_dsm_w_unlock_callback_on_masterまで使用し、解放する */
	return HVR_TCP_RECV_OPE_NEED_KEEP_RECVMNG;
}


/*# ********************************************************************
hvr_recv_dsm_w_unlockからのwrite_unlock受信(4b)

返り値
 0:        成功
 

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
int hvr_recv_dsm_w_unlock_other_hosts(
			struct hvr_tcp_recvmsg_mng *recvmng,
			struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	struct hvr_dsm_lock_word *lock;
	struct hvr_dsm_packet *pkt;
/*P1020785 begin*/
	unsigned long save_irq;
	struct hvr_dsm_lock_info	*lock_info;
/*P1020785 end*/
	int rc;					/*P1021409*/
	

	pkt = hvr_dsm_get_packet_from_recvmng(recvmng);
	lock = hvr_dsm_get_lock_word_by_packet(pkt);

	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-unlock-recv-other");
/*P1020785 begin*/
	spin_lock_irqsave(&lock->dsm_lock, save_irq);
	lock_info = hvr_dsm_lock_list_check(lock, pkt->lock_id);	/*P1020940*/
	
	/* すでに解放済みの場合は何もしない */
	if (lock_info == NULL) {					/*P1020982*//*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-unlock-recv-aborted");
		return(-EFAULT);
	}
	
	if (lock_info->w_lock_to_status == HVR_DSM_TM_STS_FIRED) {
		/* カウンタを0に戻し、処理中リストから削除して領域を解放 */
		if (lock->write_lock != 0) {
			lock->write_lock--;
/*P1021222 begin*/
			if (lock->preserved_write_lock != 0) { 
				wake_up(&lock->write_waiters);
			} else {
				wake_up_all(&lock->read_waiters);
			}
/*P1021222 end*/

		}
		list_del_init(&lock_info->lock_list);
		kfree(lock_info);
		lock->acq_w_lock_info = NULL;
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
/*P1020785 end*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-unlock-recv-aborted");
		return(-EFAULT);
	}
	
	hvr_dsm_set_log(lock, HVR_W_UNLOCK_OTHER_REQ_RECV, pkt->lock_id); /*P1020785*//*P1020940*/
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);		/*P1020785*/

	/*自ホストのwrite_lockを解放し、ロック制御ホストへ応答する。*/
/*P1021409 begin*/
	rc = hvr_dsm_w_unlock_issue(lock, pkt->lock_id);		/*P1020940*/
	spin_lock_irqsave(&lock->dsm_lock, save_irq);
	if (rc == 0) {
		/* write_lockを解除する */
		if (lock->write_lock != 0) {
			lock->write_lock--;
		}
	}
/*P1021222 begin*/
	if (lock->preserved_write_lock != 0) { 
		wake_up(&lock->write_waiters);
	} else {
		wake_up_all(&lock->read_waiters);
	}
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
/*P1021222 end*/
/*P1021409 end*/

	recvmng->resp_payload_size = sizeof(struct hvr_dsm_packet);
	recvmng->resp_payload = (char *)pkt;
	pkt->rc = 0;
	recvmng->result = 0;
	hvr_tcp_send_response(recvmng);
//	hvr_dsm_set_log(lock->acq_w_lock_info, HVR_W_UNLOCK_OTHER_REQ_COMP_SEND); /*P1020785*/
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-unlock-recv-send-resp");
	
	return HVR_TCP_RECV_OPE_ALREADY_RESPONCE;
}



/*# ********************************************************************
【ロック制御ホスト】hvr_recv_dsm_w_unlockでの他ホストへのunlock要求
に対して、各ホストからの処理結果を受領する。

返り値
 0:      成功
 -ETIMEOUT: 失敗

ロック
 必須条件:      無し
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
void hvr_dsm_w_unlock_callback_on_master(void *ptr)
{
	int rc;
	int self_lock_req;
	unsigned long save_irq;
	struct hvr_dsm_lock_word	*lock;
	struct hvr_dsm_packet		*packet;
	struct hvr_tcp_recvmsg_mng	*recvmng;
	struct hvr_tcp_sendmsg_mng	*sendmng;
	struct hvr_base			*base;
/*P1020785 begin*/
	struct hvr_dsm_lock_info	*lock_info;
/*P1020785 end*/
	int unlock_rc;					/*P1021409*/


	save_irq = 0;
	/* 要求内容を取得する */
	sendmng = (struct hvr_tcp_sendmsg_mng *)ptr;
	
	if (sendmng->result != 0) {
/*P1010450 begin*/
		/* TCPがタイムアウトした場合は
		 * 自ホストのみでロック処理を実施する */
		lock = (struct hvr_dsm_lock_word *)sendmng->private;
		self_lock_req = lock->self_lock_req;			/*P1020914*/
		if (lock->self_lock_req == 1) {				/*P1020940*/
			rc = hvr_dsm_w_unlock_force(
				lock,
				lock->acq_w_lock_info->lock_id); 	/*P1020940*/
			sendmng->result = rc;
		}							/*P1020940*/
		hvr_dsm_callback_err(lock, sendmng, self_lock_req);	/*P1020914*/
/*P1010450 end*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-unlock-m-callback-err");
		return;
	}
	
	packet = hvr_dsm_get_packet_from_sendmng(sendmng);
	lock = hvr_dsm_get_lock_word_by_packet(packet);
	recvmng = lock->recvmng;

/*P1020785 begin*/
	spin_lock_irqsave(&lock->dsm_lock, save_irq);
	lock_info = hvr_dsm_lock_list_check(lock, packet->lock_id);	/*P1020940*/
	
	/* すでに解放済みの場合は何もしない */
	if (lock_info == NULL) {					/*P1020982*//*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-unlock-m-callback-err");
		return;
	}
	
	if (lock_info->w_lock_to_status == HVR_DSM_TM_STS_FIRED) {
		/* カウンタを0に戻し、処理中リストから削除して領域を解放 */
		if (lock->write_lock != 0) {
			lock->write_lock--;
		}
		list_del_init(&lock_info->lock_list);
		kfree(lock_info);
		lock->acq_w_lock_info = NULL;
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
/*P1020785 end*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-unlock-m-callback-aborted");
		return;
	}

	/* 戻ってきたホスト数をカウントする */
	lock->recv_count--;

	/* 応答が成功、かつ他のホストからの応答待ちの場合は終了する */
	if ((packet->rc == 0) &&
	    (lock->recv_count > 0)) {
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock,
			"w-unlock-m-callback-recv-count");
		hvr_tcp_destroy_sendmng(sendmng);
		return;
	}

	/* FIXME: 2ホスト構成でしか正しく処理できない。
	   3ホスト構成以上の場合、他のホストの応答(packet->rc)も記憶すること */
	rc = packet->rc;
	/* 失敗の場合、応答数によって後処理をする */
	if (packet->rc != 0) {
		/* ★4ホストの場合はエラーになっているホスト数に応じた処理をする */



		/* 2ホスト構成の場合はエラーが返ってきた場合は、相手を切り離す */
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-unlock-m-callback-err");
		hvr_tcp_destroy_sendmng(sendmng);
		return;
	}
		
	/* lock->recv_countは次の要求用に0クリアしておく */
	lock->recv_count = 0;
	
	hvr_dsm_set_log(lock, HVR_W_UNLOCK_MASTER_REQ_COMP_RECV, packet->lock_id); /*P1020785*//*P1020940*/
	self_lock_req = lock->self_lock_req;
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
	
	/* 全ホストからの応答が揃ったら、ロックを解除しロック要求元へ応答をする*/
	unlock_rc = hvr_dsm_w_unlock_issue(lock, packet->lock_id);		/*P1020940*//*P1021409*/
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-unlock-m-send-unlck-req");

	base = hvr_get_hvr_base();
	/* 自分自身が要求元の場合は、応答待ちプロセスを起床する */
	if (self_lock_req == HVR_DSM_W_LOCK_SELF_REQ) {
/*P1021409 begin*/
		spin_lock_irqsave(&lock->dsm_lock, save_irq);
		lock->w_lock_rc = unlock_rc; 	/*P1021409*/
		complete(&lock->w_lock_done);
		spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
/*P1021409 end*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-unlock-m-callback-success");
		hvr_tcp_destroy_sendmng(sendmng);
		return;
	}
	
	/* ロック制御ホストのwrite_lockのタイマー解除 */
	// del_timer_sync(&lock->w_lock_timer);
	
	/* 成否をロック要求元ホストへ送信する */
	recvmng->resp_payload_size = sizeof(struct hvr_dsm_packet);
	recvmng->resp_payload = (char *)packet;
	packet->rc = rc;
	recvmng->result = rc;
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-unlock-m-send-resp");
	hvr_tcp_send_response(recvmng);
	hvr_tcp_destroy_recvmng(recvmng);
	hvr_tcp_destroy_sendmng(sendmng);
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-unlock-m-send-success");	
//	hvr_dsm_set_log(lock->acq_w_lock_info, HVR_W_UNLOCK_MASTER_COMP_SEND); /*P1020785*/

	/* 待機中のロック要求をwakeupする */
	spin_lock_irqsave(&lock->dsm_lock, save_irq);
/*P1021409 begin*/
	if (unlock_rc == 0) {
		/* write_lockを解除する */
		if (lock->write_lock != 0) {
			lock->write_lock--;
		}
	}
	if (lock->preserved_write_lock != 0) { 
		wake_up(&lock->write_waiters);
	} else {
		wake_up_all(&lock->read_waiters);
	}
	spin_unlock_irqrestore(&lock->dsm_lock, save_irq);
/*P1021409 end*/

	return;
}


/*# ********************************************************************
【write_lock実行ホスト】hvr_dsm_w_unlock要求に対するコールバック(4d)

返り値
 0:      成功

ロック
 必須条件:      無し
 確保解放:      dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
***********************************************************************/
void hvr_dsm_w_unlock_callback(void *ptr)
{
	struct hvr_dsm_lock_word  *lock;
	struct hvr_dsm_packet *pkt;
	struct hvr_tcp_sendmsg_mng *sendmng;
	unsigned long irq;
/*P1020785 begin*/
	struct hvr_dsm_lock_info	*lock_info;
/*P1020785 end*/


	sendmng = (struct hvr_tcp_sendmsg_mng *)ptr;
	pkt = hvr_dsm_get_packet_from_sendmng(sendmng);
	lock = hvr_dsm_get_lock_word_by_packet(pkt);

	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_DEBUG, lock, "w-unlock-callback");
/*P1020785 begin*/
	spin_lock_irqsave(&lock->dsm_lock, irq);
	lock_info = hvr_dsm_lock_list_check(lock, pkt->lock_id);	/*P1020940*/

	/* すでに解放済みの場合は何もしない */
	if (lock_info == NULL) {					/*P1020982*//*P1020940*/
		spin_unlock_irqrestore(&lock->dsm_lock, irq);
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-unlock-callback-aborted");
		return;
	}
	
	hvr_dsm_set_log(lock, HVR_W_UNLOCK_MASTER_RECV, pkt->lock_id); /*P1020940*/

	if (lock_info->w_lock_to_status == HVR_DSM_TM_STS_FIRED) {
		/* カウンタを0に戻し、処理中リストから削除して領域を解放 */
		if (lock->write_lock != 0) {
			lock->write_lock--;
		}
		list_del_init(&lock_info->lock_list);
		kfree(lock_info);
		lock->acq_w_lock_info = NULL;
		spin_unlock_irqrestore(&lock->dsm_lock, irq);
/*P1020785 end*/
		HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-unlock-callback-aborted");
		hvr_tcp_destroy_sendmng(sendmng);
		return;
	}

	hvr_dsm_set_log(lock, HVR_W_UNLOCK_REQ_COMP_RECV, pkt->lock_id); /*P1020785*//*P1020940*/

	/* 成功失敗を判定 */
	/* hvr_dsm_unlock()で完了を待機中のプロセスを起床させる。*/
	/* write_lock待ちをwakeupする */
	/* write_lock待ちがいない場合は、read_lock待ちをすべて起こす。*/
	if (lock->preserved_write_lock != 0) { 
		spin_unlock_irqrestore(&lock->dsm_lock, irq);
		wake_up(&lock->write_waiters);
	} else {
		spin_unlock_irqrestore(&lock->dsm_lock, irq);
		wake_up_all(&lock->read_waiters);
	}

	hvr_tcp_destroy_sendmng(sendmng);
	return;
}


/*# ********************************************************************
  タイムアウト/ロールバック関連
***********************************************************************/
/*# ********************************************************************
write_lockのタイムアウト処理

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	base_lock, dsm_lock, dsm_cluster_lock, reg_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
void hvr_w_lock_timeout(struct timer_list *rtimer)
{
	struct hvr_dsm_lock_word  *lock;
/*P1020785 begin*/
	struct hvr_dsm_lock_info  *lock_info;
	unsigned long irq_1;
	unsigned long irq_2;
	struct hvr_base *base;
	struct hvr_connection *conn;
	struct hvr_dsm_common		*comm;
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_dsm_rdev	*dsm_rdev;
/*P1020785 end*/


	/* タイムアウトが発生したlock_wordを取得する */
	lock_info = from_timer(lock_info, rtimer, w_lock_timer);	/*P1020785*/
	lock = lock_info->lock;						/*P1020915*/
	HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-timeout");
	
/*P1020785 begin*/
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq_1);
	spin_lock_irqsave(&lock->dsm_lock, irq_2);
	
	/* unlockまで進んでタイマ解除処理まで動いていたら終了する */
	if (lock_info->w_lock_to_status == HVR_DSM_TM_STS_DEAD) {
		spin_unlock_irqrestore(&lock->dsm_lock, irq_2);
		spin_unlock_irqrestore(&base->base_lock, irq_1);
		return;
	}
	
	lock_info->w_lock_to_status = HVR_DSM_TM_STS_FIRED;
	
	/* update中であった場合は、メモリの状態を元に戻す */
	if ((lock_info->w_lock_status_log[lock_info->current_log] & 0xFF) > 0x0a &&
	    (lock_info->w_lock_status_log[lock_info->current_log] & 0xFF) < 0x15) {
		/* ロールバック面からLOCAL,GLOBAL面に戻す */
		comm = container_of(lock, struct hvr_dsm_common, lock);	/*P1010694*/
		switch (comm->type) {
		case HVR_DSM_AREA_TYPE_CLUSTER: 
			dsm_cluster = (struct hvr_dsm_cluster *)comm;
			spin_lock(&lock->dsm_cluster_lock);
			memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
				&dsm_cluster->cluster[HVR_DSM_MEM_ROLLBACK], 
				sizeof(struct hvr_dsm_cluster_entry));
			memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
				&dsm_cluster->cluster[HVR_DSM_MEM_ROLLBACK], 
				sizeof(struct hvr_dsm_cluster_entry));
			spin_unlock(&lock->dsm_cluster_lock);
			break;
		case HVR_DSM_AREA_TYPE_RDEV:
			dsm_rdev = (struct hvr_dsm_rdev *)comm;
			spin_lock(&lock->dsm_rdev_lock);
			memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
				&dsm_rdev->rdev[HVR_DSM_MEM_ROLLBACK], 
				sizeof(struct hvr_dsm_rdev_entry));
			memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
				&dsm_rdev->rdev[HVR_DSM_MEM_ROLLBACK], 
				sizeof(struct hvr_dsm_rdev_entry));
			spin_unlock(&lock->dsm_rdev_lock);
			break;
		default:
			/* ありえない */
			spin_unlock_irqrestore(&lock->dsm_lock, irq_2);
			spin_unlock_irqrestore(&base->base_lock, irq_1);
			HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-timeout");
			return;
		}
	    	
	}
	
	hvr_dsm_set_log(lock, HVR_W_ABORTED, lock_info->lock_id);	/*P1020940*/

	/* ロックが取得できなかったので、カウンタを0に戻し、
	 * 以降自身のみでロックができるようにする */
	if (lock->write_lock != 0) {
		lock->write_lock--;
	}
	
	spin_unlock_irqrestore(&lock->dsm_lock, irq_2);		/*P1021460*/
	
	/* 再接続中は切り離しをしない */
	if (base->dsm_table->reconnect_mode != 1) {		/*P1021336*/
		/* 相手ホストを切り離す */
		conn = hvr_get_connection_to_remote_2host();
		if (conn == NULL) {
			/* 該当するconnがない場合は内部エラー */
			spin_unlock_irqrestore(&base->base_lock, irq_1);
			HVR_DSM_TRACE(HVR_DSM_TRC_LEVEL_ERR, lock, "w-lock-timeout");
			return;
		}
		
		hvr_host_disconnect(conn);
	}							/*P1021336*/
	
	/* 処理中リストからlock_infoの削除、lock_infoの解放はunlock時にやる*/
	/* 自ホストが要求元ではない場合は
	 * unlock要求が来ないことがあるのでここで解放する */
	spin_lock_irqsave(&lock->dsm_lock, irq_2);
	if (lock_info->req_host != &base->self_host) {		/*P1020940*/
		/* 処理中リストから削除して領域を解放 */
		list_del_init(&lock_info->lock_list);
		kfree(lock_info);
		lock->acq_w_lock_info = NULL;
	}
	
/*P1021460 begin*/
	/* ロック制御ホストが要求元の場合は、応答待ちプロセスを起床する */
	if (lock->self_lock_req == HVR_DSM_W_LOCK_SELF_REQ) {		/*P1020940*/
		lock->w_lock_rc = -ETIMEDOUT;
		complete(&lock->w_lock_done);
	}
	
	/* 待機中のロック要求をwakeupする */
	if (lock->preserved_write_lock != 0) { 
		spin_unlock_irqrestore(&lock->dsm_lock, irq_2);
		wake_up(&lock->write_waiters);
	} else {
		spin_unlock_irqrestore(&lock->dsm_lock, irq_2);
		wake_up_all(&lock->read_waiters);
	}
/*P1021460 end*/
	
	spin_unlock_irqrestore(&base->base_lock, irq_1);
	
/*P1020785 end*/
}

/*P1021446*/
/*# ********************************************************************
ホスト再接続のDSMリカバリ処理中のモードを確認する
返り値
 true:     DSMリカバリ処理中ではない
 false:    DSMリカバリ処理中である
ロック
 必須条件:	無し
 確保解放:	base_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し
***********************************************************************/
bool hvr_dsm_check_reconnect_mode(void)
{
	struct hvr_base *base;
	unsigned long save_irq;


	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, save_irq);
	if (base->dsm_table->reconnect_mode != 0) {
		spin_unlock_irqrestore(&base->base_lock, save_irq);
		return false;
	}
	spin_unlock_irqrestore(&base->base_lock, save_irq);
	return true;
}


/*P1021203 begin*/
/*# ********************************************************************
DSMの再接続モードを有効・無効に切り替える

返り値
 なし

ロック
 必須条件:	mutex
 確保解放:	base_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
int hvr_dsm_change_reconnect_mode(
	struct hvr_dsm_table *dsm_table,
	int mode)
{
	int rc;
	int i;
	int save_reconnect_mode;
	int rc_is_err;
	unsigned long save_irq;
	unsigned int  ope_type;
	struct hvr_base *base;
	struct hvr_host *host;
	struct hvr_connection *conn;
	struct hvr_tcp_sendmsg_mng *ope_mng;
	struct hvr_clu_update_reconnect_mode_arg reconnect_mode_arg;
	
	
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, save_irq);
	
	save_reconnect_mode = dsm_table->reconnect_mode;
	dsm_table->reconnect_mode = mode;
	host = &base->self_host;
	
	spin_unlock_irqrestore(&base->base_lock, save_irq);
	
	/********************************************************************/
	/* 別ホストにも送信をして別ホスト上のreconnect_modeも変更する       */
	/********************************************************************/
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		conn = host->connections[i];
		if ((conn != NULL) && 
		    (strncmp(conn->r_host->hostname,
			host->hostname,
			HVR_MAX_HOSTNAME) != 0)) {
			break;
		}
	}
	reconnect_mode_arg.mode = mode;
	
	ope_type = hvr_build_ope_type(
			HVR_PKT_TYP_CMD_CLUSTER,
			HVR_PKT_STYPE_RECONNECT_MODE_UPDATE,
			HVR_PKT_SSTYPE_NONE,
			HVR_PKT_TYPE_REQ);
	ope_mng = hvr_tcp_create_sendmng(
			conn, 
			ope_type, 
			&reconnect_mode_arg,
			sizeof(struct hvr_clu_update_reconnect_mode_arg),
			hvr_tcp_send_operation_wait_callback);
	
	if (IS_ERR(ope_mng)) {
		/* TCP通信が失敗した場合、自ホストのreconnect_modeを戻す */
		spin_lock_irqsave(&base->base_lock, save_irq);
		dsm_table->reconnect_mode = save_reconnect_mode;
		spin_unlock_irqrestore(&base->base_lock, save_irq);
		return (RC_ENOMEM);
	}
	
	rc_is_err = hvr_tcp_send_operation_wait(ope_mng);
	switch (rc_is_err) {
	case 0:
		if (ope_mng->result == 0) {
			rc = 0;
		} else {
			rc = RC_EIO;
		}
		break;
	case -ENOMEM:
		rc  = RC_ENOMEM;
		break;
	default:
		rc  = RC_ERROR;
		break;
	}
	hvr_tcp_destroy_sendmng(ope_mng);

	if (rc != 0) {
		/* TCP通信が失敗した場合、自ホストのreconnect_modeを戻す */
		spin_lock_irqsave(&base->base_lock, save_irq);
		dsm_table->reconnect_mode = save_reconnect_mode;
		spin_unlock_irqrestore(&base->base_lock, save_irq);
	}
	return (rc);
}
/*# ********************************************************************
相手側ホストのDSM情報を取得する

返り値
 0
 非0

ロック
 必須条件:	mutex
 確保解放:	base_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
int hvr_dsm_read_dsm_from_other_host(
	struct hvr_dsm_table *dsm_table)
{
	int rc;
	int i;
	int j;
	int rc_is_err;
	unsigned long irq;
	unsigned int  ope_type;
	char *buf;
	struct hvr_base *base;
	struct hvr_host *host;
	struct hvr_connection *conn;
	struct hvr_tcp_sendmsg_mng *ope_mng;
	struct hvr_clu_reconnect_dsm_arg dsm_read_arg;
	struct hvr_dsm_recv_check_data *check_buf;
	
	
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
	host = &base->self_host;
	spin_unlock_irqrestore(&base->base_lock, irq);
	
	/********************************************************************/
	/* 相手ホストからDSM情報を読み込みに行く                            */
	/********************************************************************/
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		conn = host->connections[i];
		if ((conn != NULL) && 
		    (strncmp(conn->r_host->hostname,
			host->hostname,
			HVR_MAX_HOSTNAME) != 0)) {
			break;
		}
	}
	
	dsm_read_arg.buffer_size  = sizeof(struct hvr_dsm_recv_check_data);
	ope_type = hvr_build_ope_type(
			HVR_PKT_TYP_CMD_CLUSTER,
			HVR_PKT_STYPE_RECONNECT_DSM_READ,
			HVR_PKT_SSTYPE_NONE,
			HVR_PKT_TYPE_REQ);
	
	ope_mng = hvr_tcp_create_sendmng(
			conn, 
			ope_type, 
			&dsm_read_arg,
			sizeof(struct hvr_clu_reconnect_dsm_arg),
			hvr_tcp_send_operation_wait_callback);
	
	if (IS_ERR(ope_mng)) {
		/* TCP通信が失敗した場合 */
		return (RC_ENOMEM);
	}
	
	rc_is_err = hvr_tcp_send_operation_wait(ope_mng);
	switch (rc_is_err) {
	case 0:
		if (ope_mng->result == 0) {
			rc = 0;
		} else {
			rc = RC_EIO;
		}
		break;
	case -ENOMEM:
		rc  = RC_ENOMEM;
		break;
	default:
		rc  = RC_ERROR;
		break;
	}
	if (ope_mng->result != 0) {
		rc = RC_EIO;
	} else {
		if (ope_mng->resp_packet_body != NULL) {
			buf = (char *)ope_mng->resp_packet_body + HVR_TCP_PKT_HDR_SZ;
			check_buf = (struct hvr_dsm_recv_check_data *)buf;
			
			dsm_table->dsm_cluster.seqno = check_buf->cluster_check.seqno;
			memcpy(&dsm_table->dsm_cluster.cluster_lock,
				&check_buf->cluster_check.cluster_lock, 
				sizeof(struct hvr_dsm_lock_word));
			
			dsm_table->dsm_cluster.cluster[HVR_DSM_MEM_GLOBAL].clst_stat =	/*P1021475*/
				check_buf->cluster_check.clst_stat;			/*P1021475*/
			
			for (i = 0; i < HVR_MAX_CONNECTION; i++) {
				strncpy(dsm_table->dsm_cluster.cluster[HVR_DSM_MEM_GLOBAL].cluster_host_dsm[i].host_name,
					check_buf->cluster_check.cluster_host_dsm[i].host_name,
					HVR_MAX_HOSTNAME);
				
				dsm_table->dsm_cluster.cluster[HVR_DSM_MEM_GLOBAL].cluster_host_dsm[i].peer_add =
					check_buf->cluster_check.cluster_host_dsm[i].peer_add;
			}
			for (i = 0; i < HVR_MAX_RPL_DEV; i++) {
				dsm_table->dsm_cluster.cluster[HVR_DSM_MEM_GLOBAL].rdev_ids[i] = 
					check_buf->cluster_check.rdev_ids[i];
			}
			for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
				dsm_table->dsm_cluster.cluster[HVR_DSM_MEM_GLOBAL].vdev_ids[i] = 
					check_buf->cluster_check.vdev_ids[i];
			}
			dsm_table->dsm_cluster.cluster[HVR_DSM_MEM_GLOBAL].current_rdev_id = 
				check_buf->cluster_check.current_rdev_id;
			dsm_table->dsm_cluster.cluster[HVR_DSM_MEM_GLOBAL].current_vdev_id = 
				check_buf->cluster_check.current_vdev_id;
			dsm_table->dsm_cluster.cluster[HVR_DSM_MEM_GLOBAL].config_started = 
				check_buf->cluster_check.config_started;
			
			/* DSM(擬似デバイス情報)をコピーする */
			for (i = 0; i < HVR_MAX_RPL_DEV; i++) {
				dsm_table->dsm_rdev[i].seqno = check_buf->rdev_check[i].seqno;
				
				memcpy(&dsm_table->dsm_rdev[i].rpl_dev_lock,
					&check_buf->rdev_check[i].rpl_dev_lock,
					sizeof(struct hvr_dsm_lock_word));
				
				strncpy(dsm_table->dsm_rdev[i].rdev[HVR_DSM_MEM_GLOBAL].devname, 
					check_buf->rdev_check[i].devname, 
					HVR_MAX_REPLI_DEVICENAME);
				
				for (j = 0; j < HVR_RPL_MAX_DEV; j++) {
					memcpy(&dsm_table->dsm_rdev[i].rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[j],
						&check_buf->rdev_check[i].rpl_host_vol_alias[j], 
						sizeof(struct hvr_rpl_host_vol_alias));
				}
				for (j = 0; j < HVR_MAX_HOSTS; j++) {
					memcpy(&dsm_table->dsm_rdev[i].rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[j],
						&check_buf->rdev_check[i].rdev_each_host[j],
						sizeof(struct hvr_dsm_rdev_each_host));
				}
				
				dsm_table->dsm_rdev[i].rdev[HVR_DSM_MEM_GLOBAL].rpl_status
					= check_buf->rdev_check[i].rpl_status;
				
				dsm_table->dsm_rdev[i].rdev[HVR_DSM_MEM_GLOBAL].rpl_count
					= check_buf->rdev_check[i].rpl_count;
			}
		}
	}
	hvr_tcp_destroy_sendmng(ope_mng);
	
	return (rc);
}
/*P1021475 begin*/
/*# ********************************************************************
再接続可能かホストの状態をチェックする

返り値
 0 : 再接続可能
 RC_CLU_RE_ESTATUS : 再接続不可

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
int hvr_dsm_recovery_cluster_state_check(
	struct hvr_dsm_table *self_dsm_table,
	struct hvr_dsm_table *other_dsm_table)
{
	int rc;
	struct hvr_dsm_cluster	*self_dsm_cluster;
	struct hvr_dsm_cluster	*other_dsm_cluster;
	struct hvr_t_dsm_recv_cluster_state_chk_ret	trc_data1;
	
	
	rc = 0;
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	self_dsm_cluster  = &self_dsm_table->dsm_cluster;
	other_dsm_cluster = &other_dsm_table->dsm_cluster;
	
	/* mオプションに指定したホストと再接続するホストの
	 * 両方のクラスタの状態がReady(S)の場合、再接続エラーを返す 
	 */
	if ((self_dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat == 
		HVR_CLST_STAT_READY_S) &&
	    (other_dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat == 
	    	HVR_CLST_STAT_READY_S)) {
		rc = RC_CLU_RE_ESTATUS;
		trc_data1.rc = RC_CLU_RE_ESTATUS;
		trc_data1.line_num = __LINE__;
	} else {
		rc = 0;
		trc_data1.rc = 0;
		trc_data1.line_num = __LINE__;
	}
	/* 自ホスト clusterの情報を独自トレースで採取する*/
	trc_data1.self_clst_stat = 
		self_dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
	
	/* 相手ホスト clusterの情報を独自トレースで採取する*/
	trc_data1.other_clst_stat = 
		other_dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
	
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_DSM_RECV_CLUSTER_STATE_CHK_RET,
		&trc_data1, sizeof(trc_data1));
	
	return (rc);
}
/*P1021475 end*/
/*# ********************************************************************
他にDSM(クラスタ管理情報)を参照、更新していないかチェックする

返り値
 0  :      参照更新していない
 非0:      参照更新している

ロック
 必須条件:	mutex
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
int hvr_dsm_recovery_cluster_lock_check(
	struct hvr_dsm_table *self_dsm_table,
	struct hvr_dsm_table *other_dsm_table)
{
	int rc;
	struct hvr_dsm_cluster	*self_dsm_cluster;
	struct hvr_dsm_cluster	*other_dsm_cluster;
	struct hvr_t_dsm_recv_cluster_lock_chk_ret	trc_data1;
	
	
	rc = 0;
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
/*P1021270 delete*/
	self_dsm_cluster  = &self_dsm_table->dsm_cluster;
	other_dsm_cluster = &other_dsm_table->dsm_cluster;
	
	/* 他操作でlockが確保されていたら再接続エラーを返す */
	if ((self_dsm_cluster->cluster_lock.write_lock != 0) ||
	    (self_dsm_cluster->cluster_lock.read_locks != 0) ||
	    (self_dsm_cluster->cluster_lock.preserved_write_lock != 0)) {
		rc = RC_CLU_RE_EBUSY;
		trc_data1.rc = RC_CLU_RE_EBUSY;
		trc_data1.line_num = __LINE__;
		goto err;
	}
	
	/* 相手ホストが他操作でdsm_lockが確保されていたら再接続エラーを返す */
	if ((other_dsm_cluster->cluster_lock.write_lock != 0) ||
	    (other_dsm_cluster->cluster_lock.read_locks != 0) ||
	    (other_dsm_cluster->cluster_lock.preserved_write_lock != 0)) {
		rc = RC_CLU_RE_EBUSY;
		trc_data1.rc = RC_CLU_RE_EBUSY;
		trc_data1.line_num = __LINE__;
		goto err;
	}
	
	trc_data1.rc = 0;
	trc_data1.line_num = __LINE__;
	
err:
	/* 自ホスト clusterの情報を独自トレースで採取する*/
	trc_data1.self_cluster_force_lock = self_dsm_cluster->cluster_lock.force_lock;
	trc_data1.self_cluster_write_lock = self_dsm_cluster->cluster_lock.write_lock;
	trc_data1.self_cluster_read_locks = self_dsm_cluster->cluster_lock.read_locks;
	trc_data1.self_cluster_preserved_write_lock = 
		self_dsm_cluster->cluster_lock.preserved_write_lock;
	
	/* 相手ホスト clusterの情報を独自トレースで採取する*/
	trc_data1.other_cluster_force_lock = other_dsm_cluster->cluster_lock.force_lock;
	trc_data1.other_cluster_write_lock = other_dsm_cluster->cluster_lock.write_lock;
	trc_data1.other_cluster_read_locks = other_dsm_cluster->cluster_lock.read_locks;
	trc_data1.other_cluster_preserved_write_lock = 
		other_dsm_cluster->cluster_lock.preserved_write_lock;
	
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_DSM_RECV_CLUSTER_LOCK_CHK_RET,
		&trc_data1, sizeof(trc_data1));
	
	return (rc);
}
/*# ********************************************************************
他にDSM(擬似デバイス管理情報)を参照、更新していないかチェックする

返り値
 0  :      参照更新していない
 非0:      参照更新している

ロック
 必須条件:	mutex
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
int hvr_dsm_recovery_rdev_lock_check(
	struct hvr_dsm_table *self_dsm_table,
	struct hvr_dsm_table *other_dsm_table)
{
	int i;
	struct hvr_dsm_rdev	*self_dsm_rdev;
	struct hvr_dsm_rdev	*other_dsm_rdev;
	struct hvr_t_dsm_recv_rdev_lock_chk_ret	trc_data1;
	struct hvr_t_dsm_recv_rdev_lock_chk_err	trc_data2;
	
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	
	for (i = 0; i < HVR_MAX_RPL_DEV; i++) {
		self_dsm_rdev  = &self_dsm_table->dsm_rdev[i];
		other_dsm_rdev = &other_dsm_table->dsm_rdev[i];
		
		/* 他操作でlockが確保されていたら再接続エラーを返す */
		if ((self_dsm_rdev->rpl_dev_lock.write_lock != 0) ||
		    (self_dsm_rdev->rpl_dev_lock.read_locks != 0) ||
		    (self_dsm_rdev->rpl_dev_lock.preserved_write_lock != 0)) {
			trc_data2.line_num = __LINE__;
			goto err;
		}
		
		if ((other_dsm_rdev->rpl_dev_lock.write_lock != 0) ||
		    (other_dsm_rdev->rpl_dev_lock.read_locks != 0) ||
		    (other_dsm_rdev->rpl_dev_lock.preserved_write_lock != 0)) {
			trc_data2.line_num = __LINE__;
			goto err;
		}
	}
	
	/* 誰も使用していないことが確認できた */
	trc_data1.rc = 0;
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_DSM_RECV_RDEV_LOCK_CHK_RET,
		&trc_data1, sizeof(trc_data1));
	
	return (0);
	
err:
	/*! 以下、エラー処理 */
	trc_data2.rc = RC_CLU_RE_EBUSY;
	
	/* 自ホスト rdevの情報を独自トレースで採取する*/
	trc_data2.self_rdev_force_lock = self_dsm_rdev->rpl_dev_lock.force_lock;
	trc_data2.self_rdev_write_lock = self_dsm_rdev->rpl_dev_lock.write_lock;
	trc_data2.self_rdev_read_locks = self_dsm_rdev->rpl_dev_lock.read_locks;
	trc_data2.self_rdev_preserved_write_lock = 
		self_dsm_rdev->rpl_dev_lock.preserved_write_lock;
	strncpy(trc_data2.self_repli_name, 
		self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].devname, 
		HVR_MAX_REPLI_DEVICENAME);
	
	/* 相手ホスト rdevの情報を独自トレースで採取する*/
	trc_data2.other_rdev_force_lock = other_dsm_rdev->rpl_dev_lock.force_lock;
	trc_data2.other_rdev_write_lock = other_dsm_rdev->rpl_dev_lock.write_lock;
	trc_data2.other_rdev_read_locks = other_dsm_rdev->rpl_dev_lock.read_locks;
	trc_data2.other_rdev_preserved_write_lock = 
		other_dsm_rdev->rpl_dev_lock.preserved_write_lock;
	strncpy(trc_data2.other_repli_name, 
		other_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].devname, 
		HVR_MAX_REPLI_DEVICENAME);
	
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_DSM_RECV_RDEV_LOCK_CHK_ERR,
		&trc_data2, sizeof(trc_data2));
	
	return (RC_CLU_RE_EBUSY);
}
/*# ********************************************************************
DSM(クラスタ管理情報)の整合性チェック

返り値
 0  :      再接続できる
 非0:      再接続できない

ロック
 必須条件:	mutex
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
int hvr_dsm_recovery_cluster_meta_data_check(
	struct hvr_dsm_table *self_dsm_table,
	struct hvr_dsm_table *other_dsm_table)
{
	int i;
	int rc;
	struct hvr_dsm_cluster	*self_dsm_cluster;
	struct hvr_dsm_cluster	*other_dsm_cluster;
	struct hvr_t_dsm_recv_cluster_meta_data_chk_ret trc_data1;
	struct hvr_t_dsm_recv_cluster_meta_data_chk_err trc_data2;
	
	
	rc = 0;
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	self_dsm_cluster  = &self_dsm_table->dsm_cluster;
	other_dsm_cluster = &other_dsm_table->dsm_cluster;
	
	/* host1：mオプションに指定されたホスト
	 * host2：相手側ホスト
	 */
	/* 両ホストのseqnoが0の場合、
	 * 両ホストが再起動直後の状態のため、
	 * DSMの回復は不要、再接続は成功にする。
	 */
	if ((self_dsm_cluster->seqno == 0) && (other_dsm_cluster->seqno == 0)) {
		trc_data1.rc = RC_SUCCESS;
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_DSM_RECV_CLUSTER_META_DATA_CHK_RET,
			&trc_data1, sizeof(trc_data1));
		return (RC_SUCCESS);
	} else {
		/* host2のseqnoだけが0の場合、
		 * 相手ホストのDSMには何も情報が設定されていないため、
		 * host1のDSM情報で回復、再接続は成功にする。
		 */
		if (other_dsm_cluster->seqno == 0) {
			trc_data1.rc = RC_SUCCESS;
			trc_data1.line_num = __LINE__;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_DSM_RECV_CLUSTER_META_DATA_CHK_RET,
				&trc_data1, sizeof(trc_data1));
			return (RC_SUCCESS);
		}
	}
	
	/* クラスタを構成するホスト名、IPアドレスが異なれば再接続は失敗で終了する */
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {		/*P1021267*/
		rc = strncmp(self_dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].cluster_host_dsm[i].host_name,
			     other_dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].cluster_host_dsm[i].host_name,
			     HVR_MAX_HOSTNAME);
		if (rc != 0) {
			trc_data2.line_num = __LINE__;
			goto err;
		}
		rc = memcmp(&self_dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].cluster_host_dsm[i].peer_add,
			    &other_dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].cluster_host_dsm[i].peer_add,
			    sizeof(struct in_addr));
		if (rc != 0) {
			trc_data2.line_num = __LINE__;
			goto err;
		}
	}
	
	/* host1だけ強制モードの場合 */
	if ((self_dsm_cluster->cluster_lock.force_lock  == 1) &&
	    (other_dsm_cluster->cluster_lock.force_lock == 0)) {
		/* seqnoが host1 < host2 の場合、
		 * host1の方が情報が古いため、再接続は失敗で終了する。
		 */
		if (self_dsm_cluster->seqno < other_dsm_cluster->seqno) {
			trc_data2.line_num = __LINE__;
			goto err;
		}
	}
	
	/* host2だけ強制モードの場合 */
	if ((self_dsm_cluster->cluster_lock.force_lock  == 0) &&
	    (other_dsm_cluster->cluster_lock.force_lock == 1)) {
		/* seqnoが host1 < host2 の場合、
		 * host1の方が情報が古いため、再接続は失敗で終了する。
		 */
		if (self_dsm_cluster->seqno < other_dsm_cluster->seqno) {
			trc_data2.line_num = __LINE__;
			goto err;
		}
	}
	
	trc_data1.rc = 0;
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_DSM_RECV_CLUSTER_META_DATA_CHK_RET,
		&trc_data1, sizeof(trc_data1));
	
	return (0);
	
err:
	/*! 以下、エラー処理 */
	trc_data2.rc = RC_CLU_RE_ESTATUS;
	
	/* 自ホスト clusterの情報を独自トレースで採取する*/
	trc_data2.self_cluster_force_lock = self_dsm_cluster->cluster_lock.force_lock;
	trc_data2.self_seqno = self_dsm_cluster->seqno;
	
	/* 相手ホスト clusterの情報を独自トレースで採取する*/
	trc_data2.other_cluster_force_lock = other_dsm_cluster->cluster_lock.force_lock;
	trc_data2.other_seqno = other_dsm_cluster->seqno;

	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_DSM_RECV_CLUSTER_META_DATA_CHK_ERR,
		&trc_data2, sizeof(trc_data2));
	
	return (RC_CLU_RE_ESTATUS);
}
/*# ********************************************************************
DSM(擬似デバイス管理情報)の整合性チェック

返り値
 0  :      再接続できる
 非0:      再接続できない

ロック
 必須条件:	mutex
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 引数であるDSMの擬似デバイス管理情報回復管理情報(recv_table)内のメンバ、
 回復要否フラグ(recovery)が"1:回復必要"の場合のみ、回復対象ホスト情報(host_id)を
 参照可能。("0:回復不要"の場合、回復対象ホスト情報は不定値。)
***********************************************************************/
int hvr_dsm_recovery_rdev_meta_data_check(
	struct hvr_dsm_table *self_dsm_table,
	struct hvr_dsm_table *other_dsm_table,
	struct hvr_dsm_recv_rdev_table *recv_table,		/*P1021285*/
	char *hostname)						/*P1021285*/
{
	int i;
	int j;
	int rc;
	int rdev_id;
	int self_host_id;					/*P1021285*/
	int other_host_id;					/*P1021285*/
	struct hvr_rpl_device 	*hrdev;
	struct hvr_dsm_rdev	*self_dsm_rdev;
	struct hvr_dsm_rdev	*other_dsm_rdev;
	struct hvr_dsm_recv_rdev_result	*recv_arg;
	struct hvr_t_dsm_recv_rdev_meta_data_chk_ret trc_data1;
	struct hvr_t_dsm_recv_rdev_meta_data_chk_err trc_data2;
	
	
	rc = 0;
	self_host_id = 0;					/*P1021285*/
	other_host_id = 0;					/*P1021285*/
	hrdev = NULL;
	self_dsm_rdev = NULL;
	other_dsm_rdev = NULL;
	recv_arg = NULL;
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	
	/* host1：mオプションに指定されたホスト
	 * host2：相手側ホスト
	 */
	
	for (i = 0; i < HVR_MAX_RPL_DEV; i++) {
		self_dsm_rdev  = &self_dsm_table->dsm_rdev[i];
		other_dsm_rdev = &other_dsm_table->dsm_rdev[i];
		recv_arg = &recv_table->recv_rdev[i];

/*P1021428 begin*/
		rdev_id = self_dsm_rdev->rdev_id;
		hrdev = hvr_get_rdev_by_id(rdev_id);
		/* hrdev構造体(デバイス構成有)のデバイスのopen_countを取得し退避 */
		if (hrdev != NULL) {
			/* mオプションに指定されたhostのidを求める */		   /*P1021285*/
			self_host_id = hvr_get_dsm_host_by_hostname(		/*P1021285*/
						hostname, rdev_id);		/*P1021285*/
			other_host_id = 1 - self_host_id;			/*P1021285*/
			recv_arg->open_count[self_host_id] = self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[self_host_id].open_count;
			recv_arg->open_count[other_host_id] = other_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[other_host_id].open_count;
		}
/*P1021428 end*/
		if ((self_dsm_rdev->seqno == 0) &&
		    (other_dsm_rdev->seqno == 0)) {
			/* seqnoが両ホスト0の場合 */
			/* 両ホストに定義なし、回復不要を設定する */
			recv_arg->dsm_reg = 0;
			recv_arg->recovery = 0;
			recv_arg->recv_dsm_from_remote = -1;	/*P1021491*/
			continue;
		}
		if ((self_dsm_rdev->seqno != 0) &&
		    (other_dsm_rdev->seqno == 0)) {
			/* host2のseqnoが0の場合 */
			/* 両ホストに定義なし、host1から回復要を設定する */
			recv_arg->dsm_reg = 0;
			recv_arg->recovery = 1;
			recv_arg->recv_dsm_from_remote = 0;	/*P1021491*/
			continue;
		}
		/* host1側で構成(=hrdev構造体が存在する)している
		 * 擬似デバイスのDSMの整合性をチェックする 
		 */
		
		if (hrdev != NULL) {
			/* 両ホストの擬似デバイスが切り離し済みの場合、再接続は失敗で終了する。 */
			if ((self_dsm_rdev->rpl_dev_lock.rpl_split  == 1) &&
			    (other_dsm_rdev->rpl_dev_lock.rpl_split == 1)) {
				trc_data2.line_num = __LINE__;
				goto err;
			}
			
			/* 同じrdev_idに登録されている擬似デバイス名が異なる場合、
			 * 再接続は失敗で終了する。 
			 */
			rc =strncmp(self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].devname,
				    other_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].devname,
				    HVR_MAX_REPLI_DEVICENAME);
			
			if (rc != 0) {
				trc_data2.line_num = __LINE__;
				goto err;
			}
			
			/* hrdevの擬似デバイス名とDSMに登録されている擬似デバイス名が
			 * 異なる場合、再接続は失敗で終了する。 
			 */
			rc = strncmp(self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].devname,
				     hrdev->devname, 
				     HVR_MAX_REPLI_DEVICENAME);
			
			if (rc != 0) {
				trc_data2.line_num = __LINE__;
				goto err;
			}
			
			/* 同じrdev_idに登録されている擬似デバイス名のボリューム数が
			 * 異なる場合、再接続は失敗で終了する。 
			 */
			if (self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count !=
			    other_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count) {
				trc_data2.line_num = __LINE__;
				goto err;
			}
			
			/* 擬似デバイスを構成するボリューム情報が異なる場合、
			 * 再接続は失敗で終了する。 
			 */
			for (j = 0; j < HVR_RPL_MAX_DEV; j++) {
				rc = memcmp(&self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[j],
					    &other_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[j],
					    sizeof(struct hvr_rpl_host_vol_alias));
				if (rc != 0) {
					trc_data2.line_num = __LINE__;
					goto err;
				}
			}
			
			/* 両ホストに定義あり、回復要を設定する */
			recv_arg->dsm_reg  = 1;
			recv_arg->recovery = 1;
			
			/* recv_dsm_from_remoteに設定する値と意味は以下の通り。
			 *  0 : 擬似デバイスのDSM情報はmオプションに指定した
			 *      ホストのDSM情報で回復する。
			 *  1 : 擬似デバイスのDSM情報はmオプションに指定していない
			 *      ホストのDSM情報で回復する。
			 * -1 : 擬似デバイスのDSM情報は回復しない。
			 */					/*P1021491*/
/*P1021308 begin*/
			/* 擬似デバイスの構成VOL数が1の場合、on-priのホストからDSMを回復する。 */
			if (self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count == 1) {
				if ((self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[0].activity == 
					HVR_RPL_ACT_ONLINE_PRIMARY) &&
				    (other_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[0].activity == 
				    	HVR_RPL_ACT_ONLINE_PRIMARY)) {
					
					/* on-priのホスト名がhost1と等しい */
					if (strncmp(self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[0].hostname,
						    hostname, HVR_MAX_HOSTNAME) == 0) {
						/* mオプションに指定したホストの
						 * DSM情報で回復する 
						 */					/*P1021491*/
						recv_arg->recv_dsm_from_remote = 0;	/*P1021491*/
					} else {
						/* mオプションに指定していない
						 * ホストのDSM情報で回復する 
						 */					/*P1021491*/
						recv_arg->recv_dsm_from_remote = 1;	/*P1021491*/
					}
				} else if ((self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[1].activity == 
						HVR_RPL_ACT_ONLINE_PRIMARY) &&
					   (other_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[1].activity == 
						HVR_RPL_ACT_ONLINE_PRIMARY)) {
					
					/* on-priのホスト名がhost1と等しい */
					if (strncmp(self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[1].hostname,
						    hostname, HVR_MAX_HOSTNAME) == 0) {
						/* mオプションに指定したホストの
						 * DSM情報で回復する 
						 */					/*P1021491*/
						recv_arg->recv_dsm_from_remote = 0;	/*P1021491*/
					} else {
						/* mオプションに指定していない
						 * ホストのDSM情報で回復する 
						 */					/*P1021491*/
						recv_arg->recv_dsm_from_remote = 1;	/*P1021491*/
					}
				} else {
					/* offlineの時はmオプションに指定したホストの
					 * DSM情報で回復する 
					 */						/*P1021491*/
					recv_arg->recv_dsm_from_remote = 0;		/*P1021491*/
				}
			}
/*P1021308 end*/
			/* 擬似デバイスの構成VOL数が2の場合、on-priのホストを特定し
			 * 再接続可能か判定する。
			 */
			if (self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count == 2) {
/*P1021491 begin*/
				if ((self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[self_host_id].activity == 
					HVR_RPL_ACT_OFFLINE) &&
				    (self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[other_host_id].activity == 
					HVR_RPL_ACT_OFFLINE) &&
				    (other_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[self_host_id].activity == 
					HVR_RPL_ACT_OFFLINE) &&
				    (other_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[other_host_id].activity == 
					HVR_RPL_ACT_OFFLINE)) {
					/* 擬似デバイスがofflineの場合
					 * mオプションに指定したホストのホストのDSM情報で回復する 
					 */
					recv_arg->recv_dsm_from_remote = 0;
				}
/*P1021491 end*/
				if (self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[self_host_id].activity == /*P1021285*/
					HVR_RPL_ACT_ONLINE_PRIMARY) {
					
					/* host1のDSM：host1がon-pri
					 * host2のDSM：host1がon-pri
					 */
					if (other_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[self_host_id].activity == /*P1021285*/
						HVR_RPL_ACT_ONLINE_PRIMARY) {
						
						/* DSMはhost1がon-priを示しているが、host2がhost1を切り離している。 */
						if (other_dsm_rdev->rpl_dev_lock.rpl_split == 1) {
							/* 状態不正のため、再接続不可 */
							trc_data2.line_num = __LINE__;
							goto err;
						} else {
							/* mオプションに指定したホストの
							 * ホストのDSM情報で回復する 
							 */					/*P1021491*/
							recv_arg->recv_dsm_from_remote = 0;	/*P1021491*/
						}
					}
					/* host1のDSM：host1がon-pri
					 * host2のDSM：host1はoffline
					 */
					if (other_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[self_host_id].activity == /*P1021285*/
						HVR_RPL_ACT_OFFLINE) {
						
						/* DSMはhost1がon-priを示しているが、host2がhost1を切り離している。 */
						if (other_dsm_rdev->rpl_dev_lock.rpl_split == 1) {
							/* 状態不正のため、再接続不可 */
							trc_data2.line_num = __LINE__;
							goto err;
						} else {
							/* mオプションに指定したホストの
							 * ホストのDSM情報で回復する 
							 */					/*P1021491*/
							recv_arg->recv_dsm_from_remote = 0;	/*P1021491*/
						}
					}
					
					/* host1のDSM：host1がon-pri
					 * host2のDSM：host2がon-pri
					 * seqnoはhost1 > host2
					 */
					if ((other_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[other_host_id].activity == /*P1021285*/
						HVR_RPL_ACT_ONLINE_PRIMARY) &&
					    (self_dsm_rdev->seqno > other_dsm_rdev->seqno)) {
						
						/* DSMはhost1がon-priを示しているが、host2がhost1を切り離している。 */
						if (other_dsm_rdev->rpl_dev_lock.rpl_split == 1) {
							/* 状態不正のため、再接続不可 */
							trc_data2.line_num = __LINE__;
							goto err;
						} else {
							/* mオプションに指定したホストの
							 * ホストのDSM情報で回復する 
							 */					/*P1021491*/
							recv_arg->recv_dsm_from_remote = 0;	/*P1021491*/
						}
					}
				}
				/* host1のDSM：host2がon-pri
				 * host2のDSM：host2がon-pri
				 */
				if ((self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[other_host_id].activity == 	/*P1021285*/
					HVR_RPL_ACT_ONLINE_PRIMARY) &&
				    (other_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[other_host_id].activity == /*P1021285*/
					HVR_RPL_ACT_ONLINE_PRIMARY)) {
					
					/* DSMはhost2がon-priを示しているが、host1がhost2を切り離している。 */
					if (self_dsm_rdev->rpl_dev_lock.force_lock == 1) {
						/* 状態不正のため、再接続不可 */
						trc_data2.line_num = __LINE__;
						goto err;
					}
					if (self_dsm_rdev->rpl_dev_lock.rpl_split == 1) {
						/* 状態不正のため、再接続不可 */
						trc_data2.line_num = __LINE__;
						goto err;
					}
					/* mオプションに指定していない
					 * ホストのDSM情報で回復する 
					 */					/*P1021491*/
					recv_arg->recv_dsm_from_remote = 1;	/*P1021491*/
				}
				
				/* host1のDSM：host1がon-pri
				 * host2のDSM：host2がon-pri
				 */
				if ((self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[self_host_id].activity == 	/*P1021285*/
					HVR_RPL_ACT_ONLINE_PRIMARY) &&
				    (other_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[other_host_id].activity == /*P1021285*/
				    	HVR_RPL_ACT_ONLINE_PRIMARY)) {
					
					/* seqnoがhost1 > host2以外は再接続は失敗で終了する */
					if (self_dsm_rdev->seqno <= other_dsm_rdev->seqno) {
						trc_data2.line_num = __LINE__;
						goto err;
					} else {
						/* mオプションに指定したホストの
						 * DSM情報で回復する 
						 */					/*P1021491*/
						recv_arg->recv_dsm_from_remote = 0;	/*P1021491*/
					}
				}
				
				/* host1のDSM：host2がon-pri
				 * host2のDSM：host1がon-pri
				 */
				if ((self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[other_host_id].activity == 	/*P1021285*/
					HVR_RPL_ACT_ONLINE_PRIMARY) &&
				    (other_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[self_host_id].activity == 	/*P1021285*/
					HVR_RPL_ACT_ONLINE_PRIMARY)) {
					/* お互いが「相手がon-pri」を示している。*/
					/* on-priを特定できないため、再接続は失敗で終了する */
					trc_data2.line_num = __LINE__;
					goto err;
				}
				
				/* host1のDSM：host2がon-pri
				 * host2のDSM：offline
				 */
				if ((self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[other_host_id].activity == 	/*P1021285*/
					HVR_RPL_ACT_ONLINE_PRIMARY) &&
				    (other_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[self_host_id].activity == 	/*P1021285*/
					HVR_RPL_ACT_OFFLINE) &&
				    (other_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[other_host_id].activity == /*P1021285*/
					HVR_RPL_ACT_OFFLINE)) {
					/* on-priを特定できないため、再接続は失敗で終了する */
					trc_data2.line_num = __LINE__;
					goto err;
				}
			}
		}
	}
	
	trc_data1.rc = 0;
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_DSM_RECV_RDEV_META_DATA_CHK_RET,
		&trc_data1, sizeof(trc_data1));
	
	return (0);
	
err:
	/*! 以下、エラー処理 */
	trc_data2.rc = RC_CLU_RE_ESTATUS;
	
	/* 自ホスト rdevの情報を独自トレースで採取する*/
	trc_data2.self_rdev_force_lock = self_dsm_rdev->rpl_dev_lock.force_lock;
	trc_data2.self_rdev_rpl_split = self_dsm_rdev->rpl_dev_lock.rpl_split;
	trc_data2.self_seqno = self_dsm_rdev->seqno;
	strncpy(trc_data2.self_repli_name, 
		self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].devname, 
		HVR_MAX_REPLI_DEVICENAME);
	trc_data2.self_rpl_count = self_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count;
	
	/* 相手ホスト rdevの情報を独自トレースで採取する*/
	trc_data2.other_rdev_force_lock = other_dsm_rdev->rpl_dev_lock.force_lock;
	trc_data2.other_rdev_rpl_split = other_dsm_rdev->rpl_dev_lock.rpl_split;
	trc_data2.other_seqno = other_dsm_rdev->seqno;
	strncpy(trc_data2.other_repli_name, 
		other_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].devname, 
		HVR_MAX_REPLI_DEVICENAME);
	trc_data2.other_rpl_count = other_dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count;
	
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_DSM_RECV_RDEV_META_DATA_CHK_ERR,
		&trc_data2, sizeof(trc_data2));
	
	return (RC_CLU_RE_ESTATUS);
}
/*# ********************************************************************
DSMのメタデータを初期値で回復する

返り値
 0  :      再接続できる
 非0:      再接続できない

ロック
 必須条件:	mutex
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
int hvr_dsm_recovery_meta_data_init(
	struct hvr_dsm_table *self_dsm_table,
	struct hvr_dsm_table *other_dsm_table,
	struct hvr_dsm_recv_rdev_table *recv_table,		/*P1021301*/
	char *hostname)						/*P1021301*/
{
	int i;
	int rc;
	int rc_is_err;
	unsigned long irq;
	unsigned int  ope_type;
	struct hvr_base *base;
	struct hvr_host *host;
	struct hvr_host *owner_host;				/*P1021301*/
	struct hvr_connection *conn;
	struct hvr_tcp_sendmsg_mng *ope_mng;
	struct hvr_dsm_cluster	*self_dsm_cluster;
	struct hvr_dsm_cluster	*other_dsm_cluster;
	struct hvr_dsm_rdev	*self_dsm_rdev;
	struct hvr_dsm_rdev	*other_dsm_rdev;
	struct hvr_dsm_recv_rdev_result	*recv_arg;
	struct hvr_clu_reconnect_meta_init_arg	*meta_init_arg;
	struct hvr_t_dsm_recv_meta_data_init_err trc_data1;	/*P1021301*/
	
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));	/*P1021301*/
	meta_init_arg = kzalloc(sizeof(struct hvr_clu_reconnect_meta_init_arg), GFP_KERNEL);
	if (meta_init_arg == NULL) {
		return (RC_ENOMEM);
	}
	
	self_dsm_cluster  = &self_dsm_table->dsm_cluster;
	other_dsm_cluster = &other_dsm_table->dsm_cluster;
	self_dsm_rdev  = NULL;
	other_dsm_rdev = NULL;
	recv_arg = NULL;
	
	/* host1：mオプションに指定されたホスト
	 * host2：相手側ホスト
	 */
	/* host1側のDSM(クラスタ管理情報)のロックワードを初期化する */
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
	host = &base->self_host;
	
/*P1021301 begin*/
	owner_host = hvr_get_host_by_hostname(hostname);
	if (owner_host == NULL) {
		/* 指定したホストのホスト構造体が特定できない */
		spin_unlock_irqrestore(&base->base_lock, irq);
		kfree(meta_init_arg);
		
		trc_data1.rc = RC_ENOENT_HOST;
		trc_data1.line_num = __LINE__;
		strncpy(trc_data1.hostname, hostname,
			HVR_MAX_HOSTNAME);
		
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_DSM_RECV_META_DATA_INIT_ERR,
			&trc_data1, sizeof(trc_data1));
		return (RC_ENOENT_HOST);
	}
	
	self_dsm_cluster->cluster_lock.write_lock_owner = owner_host;
/*P1021301 end*/
	spin_unlock_irqrestore(&base->base_lock, irq);
	
	self_dsm_cluster->cluster_lock.force_lock = 0;
	self_dsm_cluster->cluster_lock.rpl_split = 0;
	self_dsm_cluster->cluster_lock.updated = 0;
	self_dsm_cluster->cluster_lock.recv_count = 0;
	self_dsm_cluster->cluster_lock.self_lock_req = 0;
	self_dsm_cluster->cluster_lock.dirty_read = 0;
	self_dsm_cluster->cluster_lock.w_lock_rc = 0;
	self_dsm_cluster->cluster_lock.expired_time = 0;
	
	meta_init_arg->cluster_seqno = self_dsm_cluster->seqno;		/*P1021328*/
	
	/* host1側のDSM(擬似デバイス管理情報)のロックワードを初期化する */
	spin_lock_irqsave(&base->base_lock, irq);
/*P1021301 delete*/
	
	for (i = 0; i < HVR_MAX_RPL_DEV; i++) {
		self_dsm_rdev = &self_dsm_table->dsm_rdev[i];
		recv_arg = &recv_table->recv_rdev[i];
		
		if (recv_arg->recovery == 1) {
			/* host1側のrpl_dev_lockのメタデータをリセットする */
			self_dsm_rdev->rpl_dev_lock.write_lock_owner = owner_host;	/*P1021301*/
			self_dsm_rdev->rpl_dev_lock.force_lock = 0;
			self_dsm_rdev->rpl_dev_lock.rpl_split = 0;
			self_dsm_rdev->rpl_dev_lock.updated = 0;
			self_dsm_rdev->rpl_dev_lock.recv_count = 0;
			self_dsm_rdev->rpl_dev_lock.self_lock_req = 0;
			self_dsm_rdev->rpl_dev_lock.dirty_read = 0;
			self_dsm_rdev->rpl_dev_lock.w_lock_rc = 0;
			self_dsm_rdev->rpl_dev_lock.expired_time = 0;
			
			meta_init_arg->recovery[i] = 1;
			meta_init_arg->rdev_seqno[i] = self_dsm_rdev->seqno;	/*P1021328*/
		}
	}
	spin_unlock_irqrestore(&base->base_lock, irq);
	/********************************************************************/
	/* 別ホストにも送信をして別ホスト上のメタデータを初期化する         */
	/********************************************************************/
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		conn = host->connections[i];
		if ((conn != NULL) && 
		    (strncmp(conn->r_host->hostname,
			host->hostname,
			HVR_MAX_HOSTNAME) != 0)) {
			break;
		}
	}
	
	strncpy(meta_init_arg->hostname, 			/*P1021301*/
		hostname, HVR_MAX_HOSTNAME);			/*P1021301*/
	ope_type = hvr_build_ope_type(
			HVR_PKT_TYP_CMD_CLUSTER,
			HVR_PKT_STYPE_RECONNECT_META_INIT,
			HVR_PKT_SSTYPE_NONE,
			HVR_PKT_TYPE_REQ);
	ope_mng = hvr_tcp_create_sendmng(
			conn, 
			ope_type, 
			meta_init_arg,
			sizeof(struct hvr_clu_reconnect_meta_init_arg),
			hvr_tcp_send_operation_wait_callback);
	
	if (IS_ERR(ope_mng)) {
		kfree(meta_init_arg);
		return (RC_ENOMEM);
	}
	
	rc_is_err = hvr_tcp_send_operation_wait(ope_mng);
	switch (rc_is_err) {
	case 0:
		if (ope_mng->result == 0) {
			rc = 0;
		} else {
			rc = RC_EIO;
		}
		break;
	case -ENOMEM:
		rc  = RC_ENOMEM;
		break;
	default:
		rc  = RC_ERROR;
		break;
	}
	hvr_tcp_destroy_sendmng(ope_mng);
	kfree(meta_init_arg);
	return (rc);
}
/*# ********************************************************************
指定されたrdev_idの擬似デバイスのDSMを更新する。

返り値
 0:		正常終了
 非0:		DSMの更新に失敗した

ロック
 必須条件:	無し
 確保解放:	rpl_dev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
int hvr_reconnect_recovery_dsm_rdev_entry(
	int rdev_id)
{
	int rc;
	struct hvr_base 	*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_t_reconnect_recovery_dsm_rdev_err	trc_data1;
	
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));		/*P1021278*/
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[rdev_id];
	
	rc = hvr_dsm_w_lock_local(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT, 1);	/*P1021446*/
	if (rc != 0) {
		rc = RC_DSM_ERR;
		trc_data1.line_num = __LINE__;
		trc_data1.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_RECONNECT_RECOVERY_DSM_RDEV_ERR,
			&trc_data1, sizeof(trc_data1));
		return (rc);
	}
	
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
	
	dsm_rdev->seqno++;
	
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		strncpy(trc_data1.repli_name, 				/*P1021278*/
			dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].devname, 	/*P1021278*/
			HVR_MAX_REPLI_DEVICENAME);			/*P1021278*/
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		rc = RC_DSM_ERR;
		trc_data1.line_num = __LINE__;
		trc_data1.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_RECONNECT_RECOVERY_DSM_RDEV_ERR,
			&trc_data1, sizeof(trc_data1));
		return (rc);
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
	
	/* データの回復 */
	return (0);
}
/*# ********************************************************************
指定されたrdev_idの擬似デバイスのDSMを更新する。

返り値
 0  :      再接続できる
 非0:      再接続できない

ロック
 必須条件:	無し
 確保解放:	base_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本関数はホスト再接続で呼び出される。
 reconnectオペレーションのmオプションに指定したホストから更新要求
 パケットを送信し相手側ホストのDSMを更新する。
***********************************************************************/
int hvr_send_and_wait_reconnect_recovery_dsm_rdev_entry(
	int rdev_id)
{
	int rc;
	int i;
	int rc_is_err;
	unsigned long save_irq;
	unsigned int  ope_type;
	struct hvr_base *base;
	struct hvr_host *host;
	struct hvr_connection *conn;
	struct hvr_tcp_sendmsg_mng *ope_mng;
	struct hvr_reconnect_recovery_dsm_rdev_entry_arg recovery_arg;
	
	
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, save_irq);
	host = &base->self_host;
	spin_unlock_irqrestore(&base->base_lock, save_irq);
	
	/********************************************************************/
	/* 別ホストに送信をして別ホスト上のDSM(擬似デバイス情報)を更新する  */
	/********************************************************************/
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		conn = host->connections[i];
		if ((conn != NULL) && 
		    (strncmp(conn->r_host->hostname,
			host->hostname,
			HVR_MAX_HOSTNAME) != 0)) {
			break;
		}
	}
	recovery_arg.rdev_id = rdev_id;
	
	ope_type = hvr_build_ope_type(
			HVR_PKT_TYP_CMD_CLUSTER,
			HVR_PKT_STYPE_RECONNECT_DSM_RDEV_RECV,
			HVR_PKT_SSTYPE_NONE,
			HVR_PKT_TYPE_REQ);
	ope_mng = hvr_tcp_create_sendmng(
			conn, 
			ope_type, 
			&recovery_arg,
			sizeof(struct hvr_reconnect_recovery_dsm_rdev_entry_arg),
			hvr_tcp_send_operation_wait_callback);
	
	if (IS_ERR(ope_mng)) {
		return (RC_ENOMEM);
	}
	
	rc_is_err = hvr_tcp_send_operation_wait(ope_mng);
	switch (rc_is_err) {
	case 0:
		if (ope_mng->result == 0) {
			rc = 0;
		} else {
			rc = RC_EIO;
		}
		break;
	case -ENOMEM:
		rc  = RC_ENOMEM;
		break;
	default:
		rc  = RC_ERROR;
		break;
	}
	hvr_tcp_destroy_sendmng(ope_mng);
	return (rc);
}
/*# ********************************************************************
ホスト再接続時のDSMの整合性とデータ回復処理

返り値
 0  :      成功(再接続継続可能)
 非0:      失敗(再接続継続不可)

ロック
 必須条件:	無し
 確保解放:	mutex、
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本関数はhvrcluster -o reconnectオペレーション実行時に呼び出される。
 mオプションに指定したホスト上でDSMを回復する。
***********************************************************************/
int hvr_reconnect_dsm_recovery(
	struct hvr_clu_reconnect_arg *karg)
{
	int rc;
	int rdev_id;
	int i;							/*P1021336*/
	int mode_rc;						/*P1021387*/
	unsigned long irq;
	struct hvr_base *base;
	struct hvr_dsm_table 		*self_dsm_table;
	struct hvr_dsm_table 		*other_dsm_table;
	struct hvr_dsm_cluster 		*dsm_cluster;
	struct hvr_dsm_rdev 		*dsm_rdev;
	struct hvr_dsm_recv_rdev_table	*recv_table;
	struct hvr_t_dsm_recv_enter 	trc_data1;
	struct hvr_t_dsm_recv_ret	trc_data2;
	struct hvr_t_dsm_recv_err	trc_data3;
	struct hvr_t_dsm_recv_err	trc_data4;		/*P1021387*/
	
	
	rc = 0;
	self_dsm_table = NULL;
	other_dsm_table = NULL;
	dsm_cluster = NULL;
	dsm_rdev = NULL;
	recv_table = NULL;
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	memset((void *)&trc_data3, 0, sizeof(trc_data3));
	memset((void *)&trc_data4, 0, sizeof(trc_data4));	/*P1021387*/
	
	/* DSM回復処理の開始を独自トレースに記録する */
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_DSM_RECV_ENTER,
		&trc_data1, sizeof(trc_data1));
	
	/* 相手側ホストのDSM情報読み込み領域を確保する */
	other_dsm_table = vmalloc(sizeof(struct hvr_dsm_table));
	if (other_dsm_table == NULL) {
		rc = RC_ENOMEM;
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		goto err1;
	}
	memset((void *)other_dsm_table, 0, sizeof(struct hvr_dsm_table));
	
	/* データ回復用の構造体領域を確保する */
	recv_table = vmalloc(sizeof(struct hvr_dsm_recv_rdev_table));
	if (recv_table == NULL) {
		rc = RC_ENOMEM;
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		goto err1;
	}
	memset((void *)recv_table, 0, sizeof(struct hvr_dsm_recv_rdev_table));
	
	/* mutexロックを確保する */
	
	/* mオプションに指定されたホストのDSM情報を読み込み領域にコピーする */
	/* host1側のDSM(クラスタ管理情報)のロックワードを初期化する */
	base = hvr_get_hvr_base();				/*P1021265*/
	spin_lock_irqsave(&base->base_lock, irq);
	self_dsm_table = base->dsm_table;
	spin_unlock_irqrestore(&base->base_lock, irq);
	
	/* 相手側ホストのDSM情報を読み込み領域にコピーする */
	/* 読み込みエラーになったら再接続失敗で返る */
	rc = hvr_dsm_read_dsm_from_other_host(other_dsm_table);
	if (rc != 0) {
		rc = RC_EIO;
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		goto err1;
	}
	
/*P1021475 begin*/
	/* 自ホスト、相手ホストのクラスタの状態をチェックする */
	rc = hvr_dsm_recovery_cluster_state_check(
			self_dsm_table, 
			other_dsm_table);
	if (rc != 0) {
		rc = RC_CLU_RE_ESTATUS;
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		goto err1;
	}
/*P1021475 end*/
	
	/* 自ホスト、相手ホストのDSMを再接続状態に切り替える */
	rc = hvr_dsm_change_reconnect_mode(base->dsm_table, 1);
	if (rc != 0) {
		rc = RC_EIO;
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		goto err1;
	}
	
	/* 他がDSM(クラスタ管理情報)を
	 * 参照、更新していないかチェックする 
	 */
	/* P1021336:26/3/25 IR版暫定処理なので正式修正すること。
	 * 相手ホストでw_lock取得している可能性があるので
	 * unlockされるまで60s(3s×20回)待つ。 */
	for (i = 0; i < 20; i++) {				/*P1021336*/
		rc = hvr_dsm_recovery_cluster_lock_check(
			self_dsm_table, 
			other_dsm_table);
		if (rc == 0) {					/*P1021336*/
			break;					/*P1021336*/
		}						/*P1021336*/
		msleep(3000);					/*P1021336*/
		rc = hvr_dsm_read_dsm_from_other_host(other_dsm_table); /*P1021336*/
	}							/*P1021336*/
	
	if (rc != 0) {
		rc = RC_CLU_RE_EBUSY;
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		goto err2;
	}
	/* 他がDSM(擬似デバイス管理情報)を
	 * 参照、更新していないかチェックする 
	 */
	/* P1021336:26/3/25 IR版暫定処理なので正式修正すること。
	 * 相手ホストでw_lock取得している可能性があるので
	 * unlockされるまで60s(3s×20回)待つ。 */
	for (i = 0; i < 20; i++) {				/*P1021336*/
		rc = hvr_dsm_recovery_rdev_lock_check(
			self_dsm_table, 
			other_dsm_table);
		if (rc == 0) {					/*P1021336*/
			break;					/*P1021336*/
		}						/*P1021336*/
		msleep(3000);					/*P1021336*/
		rc = hvr_dsm_read_dsm_from_other_host(other_dsm_table); /*P1021336*/
	}							/*P1021336*/
	
	if (rc != 0) {
		rc = RC_CLU_RE_EBUSY;
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		goto err2;
	}
	/* DSM(クラスタ管理情報)の整合性チェックを行う */
	rc = hvr_dsm_recovery_cluster_meta_data_check(
			self_dsm_table, 
			other_dsm_table);
	
	if (rc != 0) {
		rc = RC_CLU_RE_ESTATUS;
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		goto err2;
	}
	
	/* DSM(擬似デバイス管理情報)の整合性チェックを行う */
	rc = hvr_dsm_recovery_rdev_meta_data_check(
			self_dsm_table, 
			other_dsm_table,
			recv_table,
			karg->host_name);			/*P1021285*/
	
	if (rc != 0) {
		rc = RC_CLU_RE_ESTATUS;
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		goto err2;
	}
	
	/* DSMのメタデータを初期化する */
	rc = hvr_dsm_recovery_meta_data_init(
			self_dsm_table, 
			other_dsm_table,
			recv_table,				/*P1021301*/
			karg->host_name);			/*P1021301*/
	
	if (rc != 0) {
		rc = RC_CLU_RE_EUPDATE;
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		goto err2;
	}
/*P1021446 delete*/	
	/* DSM(クラスタ管理情報)を更新する */
	dsm_cluster = &self_dsm_table->dsm_cluster;
	rc = hvr_dsm_w_lock_local(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT, 1);	/*P1021446*/
	if (rc != 0) {
		rc = RC_DSM_ERR;
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		goto err1;				/*P1021282*/
	}
	/* ここまで更新してきたローカル面をグローバル面に反映する */
	dsm_cluster->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		rc = RC_DSM_ERR;
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		goto err1;				/*P1021282*/
	}
	hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
	
	/* DSM(擬似デバイス管理情報)を更新する */
	for (rdev_id = 0; rdev_id < HVR_MAX_RPL_DEV; rdev_id++) {
		dsm_rdev = &self_dsm_table->dsm_rdev[rdev_id];
		
		/* 回復が必要な擬似デバイス情報だけを更新する */
		if (recv_table->recv_rdev[rdev_id].recovery == 1) {
			if (recv_table->recv_rdev[rdev_id].recv_dsm_from_remote == 0) {	/*P1021491*/
				rc = hvr_reconnect_recovery_dsm_rdev_entry(rdev_id);
			} else {
				rc = hvr_send_and_wait_reconnect_recovery_dsm_rdev_entry(rdev_id);
			}
/*P1021306 begin*/
			if (rc != 0) {
				rc = RC_CLU_RE_EUPDATE;
				trc_data3.line_num = __LINE__;
				trc_data3.rc = rc;
				goto err1;			/*P1021282*/
			}
/*P1021306 end*/
		}
	}
/*P1021321 begin*/
	/* DSM(疑似デバイス管理情報)のopen_countを更新する */
	for (rdev_id = 0; rdev_id < HVR_MAX_RPL_DEV; rdev_id++) {
		dsm_rdev = &self_dsm_table->dsm_rdev[rdev_id];
		if ((dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[0].open_count !=
		     recv_table->recv_rdev[rdev_id].open_count[0]) ||
		    (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[1].open_count !=
		     recv_table->recv_rdev[rdev_id].open_count[1])) {
			dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[0].open_count = 
				recv_table->recv_rdev[rdev_id].open_count[0];
			dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[1].open_count = 
				recv_table->recv_rdev[rdev_id].open_count[1];
			rc = hvr_reconnect_recovery_dsm_rdev_entry(rdev_id);
			if (rc != 0) {
				rc = RC_CLU_RE_EUPDATE;
				trc_data3.line_num = __LINE__;
				trc_data3.rc = rc;
				goto err1;
			}
		}
	}
/*P1021321 end*/
	/* mutexロックを解放する */

/*P1021446 begin*/
	/* DSMの状態の再接続モードを解除する */
	rc = hvr_dsm_change_reconnect_mode(base->dsm_table, 0);
/*P1021282 begin*/
	if (rc != 0) {
		rc = RC_EIO;
		trc_data3.line_num = __LINE__;
		trc_data3.rc = rc;
		/* 再接続モード解除失敗のケース
		 * エラー処理で再度解除を試みる
		 */
		goto err2;
	}
/*P1021282 end*/
	wake_up_all(&base->dsm_table->reconnect_waiters);	/*P1021446*/
/*P1021446 end*/
	/* DSM回復処理の終了を独自トレースに記録する */
	trc_data2.line_num = __LINE__;
	trc_data2.rc = 0;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_DSM_RECV_RET,
		&trc_data2, sizeof(trc_data2));
	
	/* 確保済み領域を解放する */
	if (recv_table != NULL) {
		vfree(recv_table);
	}
	if (other_dsm_table != NULL) {
		vfree(other_dsm_table);
	}
	return (0);

err2:
	/* 再接続モードを無効に戻す */
	mode_rc = hvr_dsm_change_reconnect_mode(base->dsm_table, 0);	/*P1021387*/
/*P1021387 begin*/
	if (mode_rc != 0) {
		/* 再接続モードを無効に戻せなかった場合、
		 * トレースに記録し、再接続失敗で処理は継続する。
		 */
/*P1021446 begin*/
		spin_lock_irqsave(&base->base_lock, irq);
		base->dsm_table->reconnect_mode = 0;
		spin_unlock_irqrestore(&base->base_lock, irq);
/*P1021446 end*/
		trc_data4.line_num = __LINE__;
		trc_data4.rc = mode_rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_DSM_RECV_ERR,
			&trc_data4, sizeof(trc_data4));
	}
/*P1021387 end*/
	wake_up_all(&base->dsm_table->reconnect_waiters);	/*P1021446*/
err1:
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_DSM_RECV_ERR,
		&trc_data3, sizeof(trc_data3));
	
	/* mutexロックを解放する */
	
	/* 確保済み領域を解放する */
	if (recv_table != NULL) {
		vfree(recv_table);
	}
	if (other_dsm_table != NULL) {
		vfree(other_dsm_table);
	}
	return (rc);
}
/*P1021203 end*/
