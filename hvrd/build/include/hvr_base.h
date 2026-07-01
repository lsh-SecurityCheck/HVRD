/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#ifndef _HVR_BASE_H
#define _HVR_BASE_H

#include <linux/workqueue.h>
#include <linux/spinlock.h>
#include <linux/wait.h>
#include <linux/list.h>
#include <linux/mempool.h>

#include "hvr_cluster.h"
#include "hvr_worker.h"
#include "hvr_param.h"		/*P1010118*/
#include "hvr_trace_def.h"	/*P1010118*/
#include "hvr_raslog_buf.h"	/*P1010133*/
#include "hvr_service.h"
#include "hvr_reonline.h"					/*P1021203*/

struct hvr_base {
	char version[HVR_VERS_LEN];	/* hvrdのバージョン */
	spinlock_t base_lock;
	int majorno;

	struct hvr_thread recv_th;        /* 受信ワーカスレッド */
	struct hvr_thread tcp_listener_th;			/* TCP接続待ち受けスレッド */
	struct hvr_thread *tcp_inc_th[HVR_MAX_CONNECTION];	/* 着信接続の送受信用スレッド *//*P1010121*/
	struct hvr_thread *tcp_out_th[HVR_MAX_CONNECTION];	/* 発信接続の送受信用スレッド *//*P1010121*/
	struct hvr_host self_host;            /* ホスト(自分自身) */
	struct hvr_cluster cluster;           /* クラスタ */
	int cluster_activation_attempted;     /* クラスタの活性化が試みられたことを示すフラグ */ /*P1010670*/

	unsigned int tcp_ope_seq;		/* オペレーションのシーケンス番号 */ 

	struct workqueue_struct *workqueue;	/* workqueue */
	struct workqueue_struct *sendctrl_wq;	/* TCP送信用workqueue *//*P1010696*/
	struct workqueue_struct *cgpcntl_wq;	/* アクセス制御用workqueue *//*P1020747*/

/*P1010118 begin */
	struct hvr_drv_cfg drv_cfg_value;	/* ドライバ全体のパラメタ */

	struct hvr_trc_header trc_main_head;		/* 独自トレースの主要面のヘッダ */
	struct hvr_trc_header trc_main_init_head;	/* 独自トレースの主要初期処理面のヘッダ */
	struct hvr_trc_header trc_ioerr_head;	/* 独自トレースのI/Oエラー面のヘッダ */
	struct hvr_trc_header trc_ioerr_init_head;	/* 独自トレースのI/Oエラー初期処理面のヘッダ */

	spinlock_t trc_main_head_lock;		/* trc_main_head,trc_main_init_headのロック */
	spinlock_t trc_ioerr_head_lock;		/* trc_ioerr_head,trc_ioerr_init_headのロック */
/*P1010118 end */
	int reconnecting_flag;			/* reconnectコマンド実行中であることを示すフラグ	*P1021269*
						 * ioctlでTYPE_RECONNECT_STARTを受けた後の処理を	*P1021269*
						 * 実行中の間HVR_RECONNECTINGになる			*P1021269*
						 */
/*P1021398 begin*/
	struct mutex sock_state_mutex;		/* ソケット(TCP_listen,TCP_in,TCP_out,UDP)の状態遷移用のmutex
						 * ソケット状態を遷移するときはbase_lockの確保・解放は不要
						 */
/*P1021398 end*/
/*P1021203 begin*/
	enum hvr_sock_state udp_state;		/* UDPソケットの状態 */
	enum hvr_sock_state tcp_listen_state;	/* TCP listenソケットの状態 */
	enum hvr_sock_state tcp_recv_state;	/* TCP 受信ソケットの状態 */
	enum hvr_sock_state tcp_send_state;	/* TCP 送信ソケットの状態 */
/*P1021203 end*/
	
	struct hvr_worker_mng send_wk;		/* パケット送信用ワーカー */
	struct hvr_worker_mng proc_recvpkt_wk;	/* 受信パケット処理用ワーカー */

	struct hvr_hamon_if *hamon_if;		/* HVRDデーモンとの連動管理構造体 */

	struct kmem_cache *rpl_cmnd_cache;	/* hvr_rpl_cmnd用のkmemcache */
	mempool_t rpl_cmnd_pool;		/* hvr_rpl_cmnd用のmempool */
	mempool_t page_pool;			/* パケットのペイロード部用のメモリプール */
	struct kmem_cache *recv_pkt_mng_cache;	/* hvr_recv_pkt_mng用のkmemcache */
	mempool_t recv_pkt_mng_pool;		/* hvr_recv_pkt_mng用のmempool */
	struct kmem_cache *recv_pkt_hdr_cache;	/* 受信パケットの共通+個別ヘッダ用のkmemcache */
	mempool_t recv_pkt_hdr_pool;		/* 受信パケットの共通+個別ヘッダ用のmempool */
	
	struct hvr_cgpcntl_array *hcgp_array;	/* 制御グループの制御用のhvr_cgpcntl_array構造体へのポインタ *//*P1010122*/
	spinlock_t raslog_lock;			/* raslog_bufのロック *//*P1010133*/
	struct hvr_t_raslog_df raslog_buf;	/*P1010133*/
	
	struct hvr_dsm_table	*dsm_table;	/* 分散共有メモリ領域のポインタ *//*P1010XXX*/

	struct hvr_repli_reconnect_online reonline;	/* 再オンラインの管理用構造体 *//*P1021203*/
	int cluster_activating;			/* activate中フラグ 1実行中、0未実行 *//*P102155*/
/*P1021442 delete*/
	atomic_t hvr_recv_pkt_count;		/* 受信パケット数 *//*P1021250*/
	int activate_setting_done;		/* activateでの構造体初期化完フラグ 1完了済み、0未実行 *//*P1021317*/

};

/*P1021420 delete*/
struct hvr_base *hvr_get_hvr_base(void);

/*-----------------------------------------------------*/
/* 構造体探索 */
/*-----------------------------------------------------*/
struct hvr_connection *hvr_get_connection_by_hostname(const char *hostname);
struct hvr_host *hvr_get_host_by_hostname(const char *hostname);
/*-----------------------------------------------------*/
/* 自ホストの判定 */
/*-----------------------------------------------------*/
int hvr_host_is_self(struct hvr_host *host);			    /*P1010438*/

#define PRK_ERR(fmt, arg...) {\
	printk(KERN_ERR fmt, ## arg);\
}

/* For TEST DEBUG */
#include "TEST-DEBUG.h"

#endif //_HVR_BASE_H
