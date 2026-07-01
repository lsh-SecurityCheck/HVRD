/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#ifndef __HVR_TRANSPORT_H_
#define __HVR_TRANSPORT_H_

#include <linux/net.h>
#include <linux/inet.h>
#include <linux/socket.h>
#include <linux/udp.h>
#include <linux/ip.h>
#include <linux/blk-mq.h>

#include <linux/delay.h>

#include "hvr_base.h"
#include "hvr_replication_device.h"
#include "hvr_protocol.h"
#include "hvr_connection.h"
#include "hvr_cluster.h"

/****************************************************
 * UDP送受信
 * 
 * 
 ****************************************************/
/* セカンダリからプライマリ側へ受信ビットマップを送信する間隔(ms) */
#define HVR_SEND_RECV_BITMAP_INTERVAL	50

/* デフォルトの総受信バッファサイズ */
#define HVR_SOCK_RCVBUF_SIZE_DEFAULT 32*1024*1024   /* 32M(byte) */
#define HVR_SOCK_SNDBUF_SIZE_DEFAULT 32*1024*1024   /* 32M(byte) */ /*P0000111*/

/* ソケットのbind()の処理のリトライに関する定数 */
#define HVR_RETRY_BIND_SOCKET 10		/* 最大リトライ回数 */
#define HVR_RETRY_BIND_SOCKET_INTERVAL (1000)	/* bindのリトライ間隔(msec) */

/* パケット受信ハンドラ定義 */
typedef int (* hvr_recv_packet_fn)\
	(struct hvr_connection *conn,
	 struct hvr_packet_cmn_hdr *hdr);

	 /* パケット受信ハンドラ定義 */
typedef int (* hvr_proc_rxpkt_fn)\
	(struct hvr_packet_cmn_hdr *hdr,
	 struct page *pages);


/* パケット転送方向の定義 */
enum hvr_pkt_direction {
	HVR_PKT_DIRECTION_INVALID = 0,
	HVR_PKT_DIRECTION_BOTH,     /* Sec <-> Pri */
	HVR_PKT_DIRECTION_PRI_SEC,  /* Pri  -> Sec */
	HVR_PKT_DIRECTION_SEC_PRI,  /* Sec  -> Pri */
	HVR_PKT_DIRECTION_ANY       /* one  -> any */
}; 

/* Write要求送信の種類 */
enum hvr_send_request_type {
	HVR_SEND_REQUEST_ALL = 0,		/* Writeデータを全て送信 */
	HVR_SEND_REQUEST_NONRECIEVED_ONLY = 1	/* Writeデータのうちセカンダリが
						 * 受信出来ていないデータのみを送信
						 */
};

/* パケット受信ハンドラテーブル */
struct hvr_cmd_reciever_table {
	hvr_recv_packet_fn recv_fn;
	int is_extra_payload;  /* (e.g page data) */
	enum hvr_pkt_direction dir;
}; 
extern const struct hvr_cmd_reciever_table recv_fn_table[]; //to be deleted

/* パケット受信ハンドラテーブル */
struct hvr_proc_rxpkt_table {
	hvr_proc_rxpkt_fn proc_fn;
	int is_extra_payload;  /* (e.g page data) */
	unsigned char direction;	/* パケットの送信方向 */
}; 

/* ソケット生成およびバインド(リトライ有) */
struct socket *hvr_udp_socket_bind(struct hvr_host *host);
/* ソケット破棄およびシャットダウン */
void hvr_udp_socket_release(struct hvr_host *host);
int hvr_udp_init_connection(struct hvr_connection *connection);


/* UDP送信 */
int hvr_send(struct hvr_connection *connection,
		    unsigned char *sbuf, size_t size, int msg_flags);
/* write要求の送信 */
ssize_t hvr_send_request(struct hvr_rpl_cmnd *rcmnd);
ssize_t hvr_send_request_part(struct hvr_connection *connection,
			struct request *req, unsigned int ioseq, int dev_id, int flags);

int hvr_s_recv_wdata_cmpl_work(struct hvr_packet_cmn_hdr *cmn_hdr, struct page *pages);
int hvr_s_recv_wdata_seg_work(struct hvr_packet_cmn_hdr *cmn_hdr, struct page *pages);
int hvr_p_proc_wcmpl(struct hvr_packet_cmn_hdr *h, struct page *pages);
int hvr_p_proc_bm_recv(struct hvr_packet_cmn_hdr *h, 			/*P1021032*/
		       struct page *pages);				/*P1021032*/

int hvr_p_proc_rplmng_upd_done(struct hvr_packet_cmn_hdr *cmn_hdr, 	/*P1020732*/
			       struct page *pages);			/*P1020732*/
int hvr_s_recv_mngdata_seg_work(struct hvr_packet_cmn_hdr *cmn_hdr, 	/*P1020732*/
			        struct page *pages);			/*P1020732*/

void hvr_send_recv_bm(struct hvr_rpl_cmnd *cmnd);
int hvr_recv_wdata_seg(struct hvr_pkt_wdata_hdr *hdr, struct page *pages);
int hvr_recv_wdata_cmpl(struct hvr_pkt_io_cmpl_hdr *hdr, struct page *pages);
int hvr_recv_mngdata_seg(struct hvr_pkt_wdata_hdr *hdr, struct page *pages);
int hvr_recv_hdr_and_payload(struct hvr_host *host, struct hvr_recv_pkt_mng *rpkt);

int hvr_p_queue_rcmnd_task(struct hvr_rpl_cmnd *cmnd, int task_type);
void hvr_p_process_rcmnd_work(void *data, int task_type);		/*P1021590*/
int hvr_s_queue_rcmnd_task(struct hvr_rpl_cmnd *cmnd, int task_type);
void hvr_s_process_rcmnd_work(void *data, int task_type);		/*P1021590*/



/****************************************************
 * TCP送受信
 * 
 * 
 ****************************************************/
/*P1021203 begin*/
/* TCP listen用ソケット、送信用ソケットのcreate()の処理のリトライに関する定数 */
#define HVR_RETRY_CREATE_TCP_SOCKET 5		/* 最大リトライ回数 */
#define HVR_RETRY_CREATE_TCP_SOCKET_INTERVAL (100)	/* createのリトライ間隔(msec) */

/* TCP listen用ソケット、送信用ソケットのbind()の処理のリトライに関する定数 */
#define HVR_RETRY_BIND_TCP_SOCKET 5		/* 最大リトライ回数 */
#define HVR_RETRY_BIND_TCP_SOCKET_INTERVAL (500)	/* bindのリトライ間隔(msec) */
/*P1021203 end*/

/* TCP受信時の処理結果(結果を応答済みか否か) */
#define HVR_TCP_RECV_OPE_ALREADY_RESPONCE     0	   /* 要求結果を応答済み(応答用リソースは解放) */
#define HVR_TCP_RECV_OPE_NEED_KEEP_RECVMNG    1	   /* 処理後に応答(応答用のリソースを保持) */

/* TCP送受信後、送信データとして指定した領域の解放をする*/
#define HVR_TCP_SEND_ENABLE_AUTO_KFREE_PAYLOAD  1   /* 処理完了後にデータ領域も含めて解放 */
#define HVR_TCP_SEND_ENABLE_AUTO_VFREE_PAYLOAD  2   /* 処理完了後にデータ領域も含めて解放 */

/* TCPで要求するオペレーションの種別 */
#define HVR_TCP_REQ_ADD			1	/* addオペレーション */

/*P1010448 begin*/
/* TCP要求の状態 */
#define HVR_TCP_SENDMSG_ST_UNSENT	0	/* 要求未送信 */
#define HVR_TCP_SENDMSG_ST_WAIT_RESP	1	/* 結果受信待状態 */
#define HVR_TCP_SENDMSG_ST_RECVD	2	/* 結果受信済状態 */

/* 関数呼び出し時の割り込み許可フラグ */
#define HVR_UNINTERRUPTIBLE		0
#define HVR_INTERRUPTIBLE		1

/* TCPオペレーション要求失敗時の失敗理由 */
/* 0x01～0x7fまではHVRDの処理によるエラー、
 * 0x80～0xffまではカーネル関数のエラーによる失敗 */
#define HVR_TCP_SENDMSG_ERR_NONE		0x00	/* 正常 */
#define HVR_TCP_SENDMSG_ERR_INVALID_CONNID	0x01	/* 接続IDが不正 */
#define HVR_TCP_SENDMSG_ERR_NOSOCK		0x02	/* ソケットが存在しない */
#define HVR_TCP_SENDMSG_ERR_SENDMSG_SIZE_MISMATCH 0x03	/* kernel_sendmsg()で送信したデータサイズが
							 * パケットのサイズと一致しない */
#define HVR_TCP_SENDMSG_ERR_TIMEDOUT		0x04	/* 応答がタイムアウトした */
#define HVR_TCP_SENDMSG_ERR_CON_STAT_ERROR	0x05	/* 送信先ホストの状態がERROR P1020741 */
#define HVR_TCP_SENDMSG_ERR_KERNEL_SENDMSG	0x82	/* kernel_sendmsg()が失敗
							 * hvr_tcp_sendmsg_mng.error_detail
							 * メンバに戻り値が格納されている */
/*P1010448 end*/

 /* 送信をする要求本体と、それに対し要求先から応答された結果を格納する[送信側]*/
struct hvr_tcp_sendmsg_mng {
	struct list_head entry;
	struct work_struct work;	/* 処理待ちwork */
	struct hvr_connection *conn;	/* 送受信先のコネクション */
	void	*private;		/* 送信元が使用する管理情報へのポインタ */
	int status;			/* 要求の状態 */		/*P1010448*/
	int error;			/* 要求失敗時の失敗した処理 */	/*P1010448*/
	int error_detail;		/* 失敗した処理の詳細理由*/	/*P1010448*/

	/* 送信内容 */
	unsigned int seqno;		/* TCPパケットを一意に特定するシーケンス番号 */
	int	ope_type;		/* 本要求のオペレーション */
	struct hvr_tcp_pkt_cmn_hdr *hdr;/* 送信データのヘッダ(共通ヘッダ+個別ヘッダ) */
	void		*payload;	/* ペイロード */

	/* 送信時の各種設定*/
	unsigned long	timeout;	/* TCPの応答タイムアウト時間[s] */
	unsigned long	resp_timeout;	/* TCPの応答タイムアウト時刻(jiffies) */
	int  auto_free_payload;		/* ペイロード部分のメモリ領域の解放指示 */
	struct completion resp_done;	/* 応答待ちを行う場合に使用 */
	hvr_tcp_resp_fn	resp_fn;	/* 応答を受信した時に起動する関数のアドレス */

	/* 応答された結果 */
	int result;			/* オペレーションの実行結果(オペレーションのみ使用) */
	char *resp_packet_body;		/* 要求に対して相手ホストから応答されたパケット本文 */
	int   resp_packet_size;		/* 要求に対して相手ホストから応答されたパケット本文のサイズ */
};

/* 受信をした要求本体と、この要求に対して応答をする結果を格納する[受信側] */
struct hvr_tcp_recvmsg_mng {
	struct hvr_connection *conn;	/* 送受信先のコネクション */

	/* 受信したデータ*/
	char *rcvbuf;	/* パケットの受信バッファ(共通ヘッダ+個別ヘッダ+ペイロード) */

	/* 返信するデータ*/
	int result;		/* 処理の実行結果 */
	char *resp_payload;	/* 実行結果の追加情報(ペイロード部) */
	int resp_payload_size;	/* ペイロードのサイズ */

	/* 受信した要求を処理するための一時領域 */
	struct work_struct work;
};


/* TCP受信時の実行関数の定義 */
typedef int (* hvr_operation_fn)\
	(struct hvr_tcp_recvmsg_mng *respmng,
	 struct hvr_tcp_pkt_cmn_hdr *hdr);

/* TCP受信時の実行関数を登録するテーブルの定義 */
struct hvr_operation_table {
	hvr_operation_fn ope_fn;
}; 

int hvr_tcp_init_connection(struct hvr_connection *connection);	/*P1010121*/
struct socket *hvr_tcp_socket_bind(struct hvr_host *host, enum cluster_type type);	/*P1010121*//*P1021257*/
void hvr_tcp_socket_release(struct hvr_host *host);		/*P1010121*/

unsigned int hvr_build_ope_type(
		unsigned short type,
		unsigned short subtype,
		unsigned short subsubtype,
		unsigned short req_res);
int hvr_tcp_send_operation_wait(struct hvr_tcp_sendmsg_mng *ope_mng);
int hvr_tcp_send_operation_wait(struct hvr_tcp_sendmsg_mng *ope_mng);	/*P1010448*/
int hvr_tcp_send_operation_wait_interruptible(struct hvr_tcp_sendmsg_mng *ope_mng);	/*P1010448*/
int hvr_tcp_send_operation_nowait(struct hvr_tcp_sendmsg_mng *ope_mng);
int hvr_tcp_send_response(struct hvr_tcp_recvmsg_mng *resp_mng);
int hvr_tcp_sched_recv_process(struct hvr_connection *conn, struct hvr_tcp_pkt_spc_hdr *hdr);
char *hvr_tcp_recvmsg(struct socket *sock,int *recv_len);
void hvr_tcp_destroy_recvmng(struct hvr_tcp_recvmsg_mng *recvmng);
int hvr_tcp_sendope(struct socket *sock,
	struct mutex *sk_mutex,					    /*P1020710*/
	struct hvr_connection *conn, 
	struct hvr_tcp_sendmsg_mng *ope);
void hvr_tcp_send_operation_wait_callback(void *ptr);

struct hvr_tcp_sendmsg_mng *hvr_tcp_create_sendmng(
	struct hvr_connection *conn,
	unsigned int ope_type,
	void *payload,
	unsigned int payload_size,
	hvr_tcp_resp_fn resp_fn);
void hvr_tcp_destroy_sendmng(struct hvr_tcp_sendmsg_mng *sendmng);
void hvr_set_activate_hosts(struct hvr_connection *conn);

#endif /* __HVR_TRANSPORT_H_*/
