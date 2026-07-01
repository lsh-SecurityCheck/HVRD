/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

#include <linux/net.h>
#include <linux/inet.h>
#include <linux/socket.h>
#include <linux/udp.h>
#include <linux/ip.h>
#include <linux/build_bug.h>

#include <linux/delay.h>
#include <linux/uio.h>

#include "hvr_base.h"
#include "hvr_protocol.h"
#include "hvr_connection.h"
#include "hvr_cluster.h"
#include "hvr_transport.h"
#include "hvr_timer.h"
#include "hvr_worker.h"
#include "hvr_trace.h"
#include "hvr_transport.h"



#define pr_transp_err(fmt, args...) \
	pr_err("hvrdl: transp-%05d: " fmt, __LINE__, ## args)

/* ヘッダのサイズが正しい事を確認する */
/* 共通ヘッダ(16バイト) */
static_assert(sizeof(struct hvr_packet_cmn_hdr) == 16);


/******************************************************************************/
/* Socket 生成/破棄 */
/******************************************************************************/
/*# ****************************************************************************
ソケットの生成およびバインド(リトライ無)

返り値
 生成したsocketアドレス: 正常終了
 errnoのアドレス:	 異常終了

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
*******************************************************************************/
struct socket *hvr_udp_try_socket_bind_once(struct hvr_host *host)
{
	int rc;
	struct sockaddr_in addr;
	struct socket *socket = NULL;

	rc = sock_create_kern(&init_net, AF_INET, SOCK_DGRAM,
				IPPROTO_UDP, &socket);
	if (rc != 0) {
		pr_transp_err("Failed to create socket. rc=%d\n", rc);
		return ERR_PTR(rc);
	}

	/* 受信バッファサイズの変更 */
	lock_sock(socket->sk);
	socket->sk->sk_rcvbuf = HVR_SOCK_RCVBUF_SIZE_DEFAULT;
	socket->sk->sk_sndbuf = HVR_SOCK_SNDBUF_SIZE_DEFAULT;	    /*P0000111*/
	release_sock(socket->sk);

	addr.sin_family = AF_INET;
	addr.sin_addr = host->local_addr;
	addr.sin_port = host->local_port;
	rc = kernel_bind(socket, 
			(struct sockaddr *)&addr,
			sizeof(addr));
	if (rc != 0) {
		pr_transp_err("Failed to bind socket. rc=%d\n", rc);
		goto err;
	}

	host->sk_udp = socket;					/*P1010121*/
	return socket;

err:
	if (socket != NULL) {
		kernel_sock_shutdown(socket, SHUT_RDWR);
		sock_release(socket);
		host->sk_udp = NULL;				/*P1010121*/
	}
	return ERR_PTR(rc);
}

/*# ****************************************************************************
ソケットの生成およびバインド(リトライ有)

返り値
 生成したsocketアドレス: 正常終了
 errnoのアドレス:	 異常終了

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

実行環境
 プロセスのみ

特記事項
 無し
*******************************************************************************/
struct socket *hvr_udp_socket_bind(struct hvr_host *host)
{
	struct socket *sk;
	int retry = 0;

	for (retry = 0; retry < HVR_RETRY_BIND_SOCKET; retry++) {
		sk = hvr_udp_try_socket_bind_once(host);
		if (IS_ERR(sk) == 0) {
			return sk;
		}
		pr_transp_err("Failed to bind socket. Retry=%d. \n", retry);
		msleep(HVR_RETRY_BIND_SOCKET_INTERVAL);		/*P1020051*/
	}

	pr_transp_err("Bind socket retry-out.\n");
	return ERR_PTR(-ENOTCONN);
}

/*# ****************************************************************************
ソケットのバインド破棄およびシャットダウン

返り値
 無し

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
*******************************************************************************/
void hvr_udp_socket_release(struct hvr_host *host)
{
	struct socket *sk = host->sk_udp;			/*P1010121*/
	if (sk == NULL) {
		return;
	}
	kernel_sock_shutdown(sk, SHUT_RDWR);
	sock_release(sk);
	host->sk_udp = NULL;					/*P1010121*/
}


/******************************************************************************/
/* connection(host間接続) 初期化 */
/******************************************************************************/
/*# ****************************************************************************
MTUチェック [Ph0未サポート、固定値9001で応答]

返り値
 HVR_EXPECTED_MTU(9001)固定

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
*******************************************************************************/
int hvr_udp_probe_mtu(struct hvr_connection *connection)
{
	if (connection != NULL) {
		return HVR_EXPECTED_MTU;
	}
	return HVR_EXPECTED_MTU; /* FIXME */
}

/*# ****************************************************************************
UDP用hvr_connection構造体の初期化

返り値
 0:		正常終了

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
*******************************************************************************/
int hvr_udp_init_connection(struct hvr_connection *connection)
{
	struct sockaddr_in *addr_in = &connection->udp_peer_addr_in;	/*P1010121*/
	addr_in->sin_family = AF_INET;
	addr_in->sin_addr = connection->peer_addr;
	addr_in->sin_port = connection->udp_peer_port;			/*P1010121*/

	connection->mtu = hvr_udp_probe_mtu(connection);

	return 0;
}

/******************************************************************************/
/* UDP Data送信 */
/******************************************************************************/

/*# ****************************************************************************
UDPパケットの送信関数（単一バッファ領域限定）

返り値
  0より大きい:	送信バイト数
  0未満:	sock_sendmsgのエラー
  -ENOTSOCK:	ソケットが存在しない
　
ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
　本関数ではバッファ領域が複数分かれているパケット(例:Writeデータの送信パケット等)の
　送信に使用することはできない。
*******************************************************************************/
int hvr_send(
	struct hvr_connection *connection,	/* 送信先ホストとのconnection */
	unsigned char *sbuf,			/* 送信対象となる領域の開始アドレス */
	size_t size,				/* 送信サイズ(バイト) */
	int msg_flags)				/* sock_sendmsg()に指定するフラグ */
{
	struct socket *socket;

	struct msghdr msg = {
		.msg_flags = msg_flags | MSG_NOSIGNAL,
		.msg_name = &connection->udp_peer_addr_in,	/*P1010121*/
		.msg_namelen = sizeof(struct sockaddr_in)
	};
	struct kvec iov = {
		.iov_base = sbuf,
		.iov_len = size
	};
	int len;
	/*P0000052,P0000096 delete*/

	socket = connection->l_host->sk_udp;			/*P1010121*/
	if (socket == NULL ) {
		pr_transp_err("No socket.\n");
		return -ENOTSOCK;
	}

	/*P0000052,P0000096 delete*/
	iov_iter_kvec(&msg.msg_iter, WRITE, &iov, 1, size);	/*P0000052,P0000096*/
	len = sock_sendmsg(socket, &msg);
	if (len <= 0) {
		pr_transp_err("Failed to sendmsg. rc=%d\n", len);
		return len;
	}

	return len;
}


/******************************************************************************/
/* UDP Data受信 */
/******************************************************************************/
/*# ****************************************************************************
引数で与えられたバッファへUDPパケットを受信する関数

返り値
  0より大きい:	受信バイト数
  0未満:	sock_recvmsgのエラー
  -ENOTSOCK:	受信先ソケットが存在しない
　-EBADR:	パケットの送信元がホスト定義に存在しない

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
　無し
*******************************************************************************/
int hvr_recv_hdr_and_payload(
	struct hvr_host *host,			/* UDPパケット送信元のhost */
	struct hvr_recv_pkt_mng *rpkt)		/* 受信パケット管理用構造体 */
{
	int len;
	struct hvr_connection *conn;
	struct socket *socket;
	struct sockaddr_in sin;

	struct msghdr msg = {
		.msg_flags = 0,
		.msg_name = &sin
	};

	struct kvec iov[2] = {0};

	/* 「共通ヘッダと個別ヘッダ」と「ペイロード部」の
	 * 受信バッファを設定する。
	 */
	iov[0].iov_base = rpkt->buf_hdr;
	iov[0].iov_len = HVR_HEADER_SZ;
	iov[1].iov_base = kmap_local_page(rpkt->pages);
	iov[1].iov_len = HVR_PKT_DATA_MAX_SIZE;

	len = 0;

	/* 受信に使用するソケットを取得 */
	socket = host->sk_udp;				/*P1010121*/
	/* ソケットが存在しない場合はエラー */
	if (socket == NULL) {
		pr_transp_err("No socket.\n");
		kunmap_local(iov[1].iov_base);
		return -ENOTSOCK;
	}

	/* 受信処理 */
	iov_iter_kvec(&msg.msg_iter, READ, &iov[0], 2, HVR_RECV_SZ);
	len = sock_recvmsg(socket, &msg, msg.msg_flags);

	/* 何も受信できなかった場合は速やかにreturn */
	if (len <= 0) {
		pr_transp_err("No recieve data or error. len=%d\n", len);
		kunmap_local(iov[1].iov_base);
		return len;
	}
	rpkt->rxbytes = len;

	/* 送信元ホストを特定する */
	conn = hvr_get_connection_by_src_addr(host,	/*P1010121*/
					&sin,		/*P1010121*/
					IPPROTO_UDP);	/*P1010121*/
	/* 未知ホストから受信した場合はエラーを返却 */
	if (conn == NULL) {
		pr_transp_err("Recieve invalid data from unknown host.");
		kunmap_local(iov[1].iov_base);
		return -EBADR;
	}

	rpkt->conn = conn;
	kunmap_local(iov[1].iov_base);

	return len;
}
