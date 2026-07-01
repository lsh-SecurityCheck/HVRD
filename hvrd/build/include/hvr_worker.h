/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#ifndef __HVR_WORKER_H_
#define __HVR_WORKER_H_

#include "hvr_protocol.h"
#include "hvr_ioctl.h"

#define HVR_MAX_THREAD_NAME (16 + 1)

struct hvr_base;
struct hvr_rpl_cmnd;	/*P1021291*/

enum hvr_thread_state {
	HVR_THREAD_STOP = 0,
	HVR_THREAD_INITIALIZING = 1,	/*P1021203*/
	HVR_THREAD_RUNNING = 2		/*P1021334*/
};

/*P1021257 begin*/
enum cluster_type {
	HVR_CLUSTER_TYPE_NONE = 0,	/*P1021398*/
	HVR_CLUSTER_TYPE_ACTIVATE = 1,	/*P1021398*/
	HVR_CLUSTER_TYPE_RECONNECT = 2	/*P1021398*//*P1021415*/
};
/*P1021257 end*/

/*P1021269 begin*/
#define HVR_RECCONECT_IDLE 0x0
#define HVR_RECONNECTING 0x1
#define HVR_RECONNECT_RECHECK 0x2
/*P1021269 end*/

struct hvr_thread {
	char name[HVR_MAX_THREAD_NAME];
	struct task_struct *task;
	struct hvr_host *host;
	struct hvr_host *host_peer;	/* 通信相手のホスト(TCP通信でのみ使用) *//*P1010121*/
	enum hvr_thread_state state;
	struct completion accept_ready;	/*P1021203*/
/*P1021475 delete*/
};

typedef void (*sendmsg_task_fn)(void *, int);			/*P1021590*/

typedef void (*hvr_tcp_resp_fn)(void *);

typedef int (*proc_rxpkt_fn)(struct hvr_packet_cmn_hdr *, struct page *);

struct hvr_worker_mng {
	spinlock_t task_lock;
	struct list_head task_head;
	wait_queue_head_t task_waitq;
	int nr_threads;
	struct hvr_thread *th;
};

/* 送信要求の状態 */
#define HVR_SENDMSG_TASK_STS_STOP	0	/* 停止中(初期状態)  */
#define HVR_SENDMSG_TASK_STS_RUN	1	/* 起動要求～起動中  */

/* 送信タスクの制御情報 */
struct hvr_sendmsg_task {
	struct list_head entry;
	int  task_type;			/* 起動するタスクの種類(=要求時の状態)*/
	sendmsg_task_fn task_fn;	/* 起動する処理関数 */
	int  status;                    /* 要求の状態  0:STOP, 1:RUN*/
	void *data;			/* 処理関数の引数 */
};

struct hvr_recv_pkt_mng {
	struct list_head entry;		/* 受信パケットの処理待ちキューへのチェイン */
	unsigned char *buf_hdr;		/* パケットのヘッダへのバッファ */
	struct page *pages;		/* 連続したページのpage構造体のアドレス */
	struct hvr_connection *conn;	/* 自ホストとパケットの送信元との接続 */
	size_t rxbytes;			/* 受信バイト数 */
};

/*P1021325 begin*/
/*P1021398 begin*/
enum conn_kind {
	HVR_TCP_IN = 1,
	HVR_TCP_OUT = 2,
	HVR_TCP_LISTEN = 3,
	HVR_UDP = 4
};

enum hvr_sock_state {
	HVR_SOCK_STATE_NONE = 0,
	HVR_SOCK_STATE_INIT = 1,
	HVR_SOCK_STATE_CONNECTING = 2,
	HVR_SOCK_STATE_CONNECTED = 3,
	HVR_SOCK_STATE_DISCONNECTED = 4
};
/*P1021203 end*/

#define HVR_CHNAGE_STATE_MODE_WAIT	0	/*状態遷移を同期で行う */
#define HVR_CHNAGE_STATE_MODE_NO_WAIT	1	/*状態遷移を非同期で行う */
/*P1021398 end*/
/*P1021325 end*/
/*P1021420 begin*/
#define HVR_CHNAGE_HOST_NOT_DISCONNECT	0	/*状態遷移後にホスト切り離し状態にしない */
#define HVR_CHNAGE_HOST_DISCONNECT	1	/*状態遷移後にホスト切り離し状態にする */
/*P1021420 end*/


#if 0
/*P1010121 begin */
struct hvr_ope_send_work {
	struct work_struct work;
	struct hvr_connection *conn;
	struct hvr_packet_operation_header hdr;	/*P1010123*/
	void *data;		/* ペイロード *//*P1010123*/
};
/*P1010121 end */
#endif

/*P1021398 begin*/
struct  hvr_change_state_info {
	int id;				/* 変更要求番号 */ /*P1021447*/
	struct work_struct wk;
	int	rc;			/* wq処理での戻り値 */
	enum conn_kind kind;		/* 変更対象の通信路の種別
					 * [tcp_in|tcp_out|tcp_listen|udp]
					 */
	enum hvr_sock_state current_state;	/* ソケットの状態変更前の状態 */
	enum hvr_sock_state next;	/* ソケットの状態変更後の状態 */
	struct hvr_connection *conn;
	int connid;
	struct socket *newsock;		/* accpetで生成されたTCP受信用ソケット */
	enum cluster_type type;		/* clusterのオペレーション種別 */
	int mode;			/* ワークキューの種類[sync|async] */
	int host_disconnect;		/* ホスト切り離し要求の有無 0:無 1:有*/
	const char *func;		/* 要求した関数 */
	int lineno;			/* 要求した関数の行数 */
	struct hvr_thread *recv_th;       	 /* 受信ワーカスレッドのポインタ */
	struct hvr_thread *tcp_listener_th;	/* TCP接続待ち受けスレッドのポインタ */
	struct hvr_thread *tcp_inc_th[HVR_MAX_CONNECTION];	/* 着信接続の送受信用スレッドのポインタ */
	struct hvr_thread *tcp_out_th[HVR_MAX_CONNECTION];	/* 発信接続の送受信用スレッドのポインタ */
	struct socket *sk_udp;			/* UDP通信用socketポインタ */
	struct socket *sk_tcp_lisnter;		/* TCP着信接続待ち受け用socketポインタ */
	struct socket *sk_tcp_inc[HVR_MAX_CONNECTION];	/* TCP受信(dst)socketポインタ*/
	struct socket *sk_tcp_out[HVR_MAX_CONNECTION];	/* TCP送信(src)socketポインタ*/
	struct completion work_wait;	/* 状態遷移の処理用wqの完了待ち *//*P1021420*/
	struct completion change_state_wait;	/* WAIT時の状態遷移の処理完了待ち *//*P1021420*/
};
/*P1021398 end*/
/*P1021435 begin*/
struct hvr_recv_reconnect_delayed {
	struct work_struct work;		/* TCP受信ソケットの再接続用ワーク */
	struct socket *newsock;			/* acceptで生成されたTCP受信用ソケット */
	unsigned int ipaddr;			/* トレース出力用 */
	unsigned short port;			/* トレース出力用 */
};
/*P1021435 end*/
void hvr_thread_init(struct hvr_thread *th, struct hvr_host *self,
		     const char *name);
int hvr_run_recv_worker(struct hvr_thread *th);
void hvr_stop_recv_worker(struct hvr_thread *th);

int hvr_sendmsg_worker(void *data);
int hvr_proc_recvpkt_worker(void *data);

int hvr_init_workers(struct hvr_worker_mng *wkmng, char *thname_prefix);
int hvr_run_workers(struct hvr_thread *ths, int count,
		    int (*threadfn)(void *data));
void hvr_stop_workers(struct hvr_worker_mng *wkmng, int count);

int hvr_sendmsg_work_on(struct hvr_sendmsg_task *task,
			int task_type,
			sendmsg_task_fn task_fn,
			void *data);

int hvr_tcp_listener_worker(void *data);
int hvr_tcp_receiver_worker(void *data);
void hvr_tcp_sender_work(struct work_struct *work);
int hvr_run_tcp_listener(struct hvr_thread *th, enum cluster_type type);/*1021257*/

int hvr_tcp_connect_host(struct hvr_change_state_info *change_state_info);	/*P1010448*//*1021266*/
int hvr_tcp_create_recv_thread(struct hvr_change_state_info *change_state_info);	/*P1010448*//*P1021398*/

void hvr_tcp_send_operation_wait_callback(void *ptr);

/*P1021203 begin*/
void hvr_udp_stop_worker(void);
void hvr_tcp_stop_worker(void);
void hvr_dissconnect_all(void);

int hvr_cluseter_udp_to_init_from_none(struct hvr_change_state_info *change_state_info);		/*P1021398*/
int hvr_cluseter_udp_to_connected_from_init(struct  hvr_change_state_info *change_state_info);		/*P1021398*/
int hvr_udp_to_init_from_connect(void);				/*P1021398*/
int hvr_tcp_listen_to_connected_from_init(struct hvr_change_state_info *change_state_info);	/*P1021261*//*P1021398*/
int hvr_tcp_recv_to_connected_from_init(struct socket *newsock);			/*P1021261*//*P1021398*/
int hvr_tcp_out_to_disconnect_from_connected(void);		/*P1021273*/
int hvr_tcp_inc_to_disconnect_from_connected(void);		/*P1021273*/
/*P1021266 delete*/
void hvr_tcp_inc_to_init_from_disconnect(struct hvr_thread *th, int connid);
void hvr_tcp_out_to_disconnect_from_connecting(void);
void hvr_tcp_out_to_init_from_disconnect(struct hvr_thread *th, int connid);
int hvr_tcp_listen_to_disconnect_from_connect(void);
/*P1021398 delete*/
int hvr_tcp_listen_to_init_from_disconnect(void);
int hvr_tcp_send_to_init(struct hvr_change_state_info *change_state_info);	/*P1021497*/
int hvr_tcp_recv_to_init(struct hvr_change_state_info *change_state_info);	/*P1021497*/
/*P1021203 end*/
void hvr_dec_recv_pkt_count(struct hvr_rpl_cmnd *rcmnd, int line, int loop_count);	/*P1021291*/
void hvr_tcp_out_to_init_from_connected(void);
void hvr_tcp_inc_to_init_from_connected(void);
/*P1021420 delete*/
int hvr_change_state(int kind, int next, int mode, int type, int host_disconnect, struct socket *newsock, const char *func, int lineno); /*P1021398*/
/*P1021420 begin*/
void hvr_change_udp_state(struct hvr_change_state_info *change_state_info);
void hvr_change_tcp_listen_state(struct hvr_change_state_info *change_state_info);
void hvr_change_tcp_in_state(struct hvr_change_state_info *change_state_info);
void hvr_change_tcp_out_state(struct hvr_change_state_info *change_state_info);
void hvr_change_state_worker(struct work_struct *work);
/*P1021420 end*/
#endif /* __HVR_WORKER_H_ */
