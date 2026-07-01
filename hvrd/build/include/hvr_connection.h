/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#ifndef _HVR_CONNECTION_H
#define _HVR_CONNECTION_H

#include <linux/socket.h>
#include <linux/types.h>

/*P1010118 delete */
/* タイムアウトハンドラ */
typedef void (* hvr_tcp_try_to_fn)(struct timer_list *rtimer);	/*P1021203*/

/* 自ホスト(l_host)と接続先ホスト(peer)との
 * 接続を示す
 */
struct hvr_connection {
	char hostname[HVR_MAX_HOSTNAME + 1];			/*P0000095*/
	struct in_addr peer_addr;	/* 接続先ホストのアドレス(TCP/UDP共用) */

	/* UDP通信用 */
	u16 udp_peer_port;		/* 接続先ホストのUDPポート番号 */
	struct sockaddr_in udp_peer_addr_in;

/*P1010121 begin */
	/* TCP着信接続用 */
	struct sockaddr_in tcp_src_peer_addr_in;	/* 自ホストのソケットへ
							 * 接続してきたホストのアドレス
							 */

	/* TCP発信接続用 */
	u16 tcp_dst_peer_port;		/* 自ホストから接続確立した接続の
					 * 接続先ホストのTCPポート番号
					 */
	struct sockaddr_in tcp_dst_peer_addr_in;/* 自ホストから接続確立した接続の
						 * 接続先ホストのアドレス
						 */
	struct work_struct	timeout_work;		/* TCP応答待ちタイムアウト処理用work */	/*P1010121*/

/*P1010121 end */
	unsigned int cluster_id;	/* クラスタID */
	enum hvr_conn_stat stat;	/* 接続状態(connection) */

	int mtu;

	struct hvr_host *l_host;   /* 自ホスト */
	struct hvr_host *r_host;   /* 相手ホスト */

/*P1021203 begin*/
	int reconnect_rc;		/* reconnectオペレーションの実行結果
					 * type=TYPE_RECONNECT_END時にリーダーホストから
					 * 他ホストへ伝える実行結果を格納する
					 */
	struct completion reconnect_wait; /* reconnectオペレーションで他ホストが
					  * リーダーホストからのコマンド実行結果の受け取り
					  * 待機用のcompletion構造体
					  */
	struct completion tcp_try_wait;   /* TCP通信チェックの受信待ち */
	
	struct timer_list	tcp_try_timer;	/* TCP接続チェックタイマー本体 */
	int			tcp_try_status;	/* TCP接続チェックタイマーの状態 */
	hvr_tcp_try_to_fn	tcp_try_to_fn;	/* TCP接続チェックタイムアウト時の呼び出し関数 */
/*P1021203 end*/
};

#endif /* _HVR_CONNECTION_H */
