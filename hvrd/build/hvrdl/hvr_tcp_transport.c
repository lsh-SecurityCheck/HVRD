/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

#include <linux/net.h>
#include <linux/inet.h>
#include <linux/socket.h>
#include <linux/udp.h>
#include <linux/ip.h>
#include <linux/blk-mq.h>
#include <linux/build_bug.h>

#include <linux/delay.h>
#include <linux/uio.h>

#include "hvr_base.h"
#include "hvr_protocol.h"
#include "hvr_connection.h"
#include "hvr_cluster.h"
#include "hvr_replication_device.h"
#include "hvr_transport.h"
#include "hvr_ioctl.h"
#include "hvr_control_kern.h"
#include "hvr_timer.h"
#include "hvr_worker.h"
#include "hvr_trace_data.h"
#include "hvr_trace.h"
#include "hvr_transport.h"
#include "hvr_iodone.h"
#include "hvr_dsm.h"
#include "hvr_network_operation.h"

#include "libhvrdl.h"

#define pr_transp_err(fmt, args...) \
	pr_err("hvrdl: transp-%05d: " fmt, __LINE__, ## args)



/*# ****************************************************************************
受信したTCPパケットのHVRD共通ヘッダの妥当性を検証する関数

返り値
 0:		妥当なHVRDのTCPパケットである
 0以外:		妥当なHVRDのTCPパケットではない

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
　無し
*******************************************************************************/
int hvr_tcp_validate_hdr(struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	if (hdr->hvr_magic != HVR_PACKET_MAGIC ||
	    hdr->ver != HVR_PACKET_VER) {
		return -EINVAL;
	}
	return 0;
}

/*# ****************************************************************************
受信パケットのヘッダの内容を元に
応答パケットのヘッダを設定する関数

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
void hvr_tcp_build_resp_hdr(struct hvr_tcp_pkt_spc_hdr *hdr, struct hvr_tcp_recvmsg_mng *resp_mng) {
	struct hvr_tcp_pkt_spc_hdr *recvhdr;
	
	recvhdr = (struct hvr_tcp_pkt_spc_hdr *)resp_mng->rcvbuf;

	hdr->cmn.cluster_id = recvhdr->cmn.cluster_id;
	hdr->cmn.hvr_magic = HVR_PACKET_MAGIC;
	hdr->cmn.pkt_seqno = recvhdr->cmn.pkt_seqno;
	hdr->cmn.pkt_type = hvr_build_ope_type(
		hvr_pkt_type(recvhdr->cmn.pkt_type),
		hvr_pkt_subtype(recvhdr->cmn.pkt_type),
		hvr_pkt_subsubtype(recvhdr->cmn.pkt_type),
		HVR_PKT_TYPE_RES);
	hdr->cmn.ver = HVR_PACKET_VER;
	hdr->payload_size = resp_mng->resp_payload_size;
	hdr->ope_result = resp_mng->result;
}



/*P1010121 begin*/
/******************************************************************************/
/* Socket(TCP) 生成/破棄 */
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
struct socket *hvr_tcp_try_socket_bind_once(
	struct hvr_host *host,			/*P1021257*/
	enum cluster_type type)			/*P1021257*/
{
	int rc;
	struct sockaddr_in addr;
	struct socket *socket = NULL;

	rc = sock_create_kern(&init_net, AF_INET, SOCK_STREAM,
				IPPROTO_TCP, &socket);
	if (rc != 0) {
		pr_transp_err("Failed to create socket. rc=%d\n", rc);
		return ERR_PTR(rc);
	}
/*P1021257 begin*/
	socket->sk->sk_reuse = SK_FORCE_REUSE; 
/*P1021257 begin*/
	addr.sin_family = AF_INET;
	addr.sin_addr = host->local_addr;
	addr.sin_port = host->tcp_dstport;
	rc = kernel_bind(socket, 
			(struct sockaddr *)&addr,
			sizeof(addr));
	if (rc != 0) {
		pr_transp_err("Failed to bind tcp socket. rc=%d\n", rc);
		goto err;
	}

	rc = kernel_listen(socket, 128);
	if (rc != 0) {
		pr_transp_err("Failed to listen tcp socket. rc=%d\n", rc);
		goto err;
	}

	host->sk_tcp_lisnter = socket;


	return socket;

err:
	if (socket != NULL) {
		kernel_sock_shutdown(socket, SHUT_RDWR);
		sock_release(socket);
		host->sk_tcp_lisnter = NULL;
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
struct socket *hvr_tcp_socket_bind(
	struct hvr_host *host, 		/*P1021257*/
	enum cluster_type type)		/*P1021257*/
{
	struct socket *sk;
	int retry = 0;

	for (retry = 0; retry < HVR_RETRY_BIND_SOCKET; retry++) {
		sk = hvr_tcp_try_socket_bind_once(host, type);	/*P1021257*/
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
void hvr_tcp_socket_release(struct hvr_host *host)
{
	struct socket *sk = host->sk_tcp_lisnter;
	if (sk == NULL) {
		return;
	}
	kernel_sock_shutdown(sk, SHUT_RDWR);
	sock_release(sk);
	host->sk_tcp_lisnter = NULL;
}

/*# ****************************************************************************
TCP用hvr_connection構造体の初期化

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
int hvr_tcp_init_connection(struct hvr_connection *connection)
{
	struct sockaddr_in *addr_in = &connection->tcp_dst_peer_addr_in;
	addr_in->sin_family = AF_INET;
	addr_in->sin_addr = connection->peer_addr;
	addr_in->sin_port = connection->tcp_dst_peer_port;

	/* 本関数では、tcp接続時の接続元を示すメンバ(tcp_inc_peer_add_in)は
	 * 設定せず、accpet()した直後のタイミングで設定する
	*/

	return 0;
}
/*P1010121 end*/

/******************************************************************************/
/* TCP送信 */
/******************************************************************************/
/*# ****************************************************************************
TCPの応答を送信する関数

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
int hvr_tcp_send_response(struct hvr_tcp_recvmsg_mng *resp_mng)
{
	struct hvr_base *base;
	char *buffer;
	struct hvr_tcp_pkt_spc_hdr *hdr;
	int reslen;	/* 残送信バイト数 */
	int len;	/* 送信バイト数 */
	int connid;
	struct socket *sock;
	struct mutex  *sk_mutex;	/*P1020710*/
	struct kvec iov[2] = {0};
	int iov_num;
	struct msghdr msg = {
		.msg_flags = MSG_NOSIGNAL,
		.msg_name = &resp_mng->conn->tcp_src_peer_addr_in,
		.msg_namelen = sizeof(struct sockaddr_in)
	};

	base = hvr_get_hvr_base();				/*P1021354*/
	mutex_lock(&base->sock_state_mutex);			/*P1021354*//*P1021398*/
	if (base->tcp_recv_state != HVR_SOCK_STATE_CONNECTED) {	/*P1021354*/
		mutex_unlock(&base->sock_state_mutex);		/*P1021354*//*P1021398*/
		return 0;					/*P1021354*/
	}							/*P1021354*/
	buffer = vzalloc(HVR_TCP_PKT_HDR_SZ + PAGE_SIZE);
	if (buffer == NULL) {
		mutex_unlock(&base->sock_state_mutex);		/*P1021354*//*P1021398*/
		return -ENOMEM;
	}

	hdr = (struct hvr_tcp_pkt_spc_hdr *)buffer;

	/* ヘッダの作成 */
	hvr_tcp_build_resp_hdr(hdr, resp_mng);

	connid = hvr_get_connection_id(resp_mng->conn);
	if (connid < 0) {
		mutex_unlock(&base->sock_state_mutex);		/*P1021354*//*P1021398*/
		vfree(buffer);		/*P1010647*/
		return -EINVAL;
	}

/*P1021354 delete*/
	sock = base->self_host.sk_tcp_inc[connid];
	sk_mutex = &base->self_host.sk_tcp_inc_mutex[connid];	    /*P1020710*/

	/* ヘッダ設定 */
	iov_num = 1;
	iov[0].iov_base = buffer;
	iov[0].iov_len = HVR_TCP_PKT_HDR_SZ;
	reslen = iov[0].iov_len;
	/* ペイロード部分の指定がある場合、追加で設定する */
	if(resp_mng->resp_payload_size != 0) {
		iov_num = 2;
		iov[1].iov_base = resp_mng->resp_payload;
		iov[1].iov_len = resp_mng->resp_payload_size;
		reslen += iov[1].iov_len;
	}

	mutex_lock(sk_mutex);					    /*P1020710*/
	len = kernel_sendmsg(sock, &msg, iov, iov_num, reslen);
	mutex_unlock(sk_mutex);					    /*P1020710*/
	if (len <= 0) {
		pr_err("connection closed or err %d\n", len);
	}

	/* ★★デバッグ表示目的でmemcpyする */
	memcpy((char *)buffer+HVR_TCP_PKT_HDR_SZ, resp_mng->resp_payload,
		min_t(size_t, PAGE_SIZE, resp_mng->resp_payload_size));
	DBG_print_tcp_packet(buffer, DBG_TCP_SEND_RESPONSE);

	mutex_unlock(&base->sock_state_mutex);		/*P1021354*//*P1021398*/
	vfree(buffer);
	return 0;

}

/*# ****************************************************************************
TCP通信パケットの受信処理

返り値
 アドレス: 受信したパケット本体のアドレス				P1010627
 NULL: TCP接続が切断済							P1010627
 ERR_PTR(-EINVAL): 受信したパケットのヘッダの形式が不正			P1010627
 ERR_PTR(-ENOMEM): パケット受信用のバッファ領域を確保できなかった	P1010627

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

実行環境
 プロセスのみ

特記事項
 なし
*******************************************************************************/
char *hvr_tcp_recvmsg(
	struct socket *sock,
	int *recv_len)   /* out: 受信をしたパケットのサイズ */
{
	int rc;
	int packet_size;
	int len;
	char *buffer;
	struct hvr_tcp_pkt_spc_hdr header;
	struct msghdr msg;
	struct sockaddr_in sin;
	struct kvec iov = {};
	struct hvr_t_tcp_receiver_worker trc_data1;


	rc = 0;
	*recv_len = 0;
	msg.msg_name = &sin;

	/* ヘッダのみを先読み受信 */
	msg.msg_flags = MSG_WAITALL | MSG_PEEK;
	iov.iov_base = &header;
	iov.iov_len = HVR_TCP_PKT_HDR_SZ;
	iov_iter_kvec(&msg.msg_iter, READ, &iov, 1, iov.iov_len);

	len = sock_recvmsg(sock, &msg, msg.msg_flags);
/*P1010627 begin*/
	if (len < 0) {
		/* ソケットの受信エラー */
		trc_data1.label = 110;
		rc = len;
		goto err_trc;
	} else if (len == 0){
		/* ソケットが正常に切断された */
		trc_data1.label = 120;
		rc = 0;			/*P1020686*/
		goto err_trc;
	}
/*P1010627 end*/

	/* HVRDヘッダの妥当性を検証する */
	rc = hvr_tcp_validate_hdr(&header.cmn);
	if (rc != 0) {
		trc_data1.label = 120;
		rc = -EINVAL;
		goto err_trc;
	}

	/* パケット全体を再受信 */
	packet_size = HVR_TCP_PKT_HDR_SZ + header.payload_size;
	buffer = vzalloc(packet_size);
	if (buffer == NULL) {
		trc_data1.label = 130;
		rc = -ENOMEM;
		goto err_trc;
	}

	msg.msg_flags = MSG_WAITALL;
	iov.iov_base = buffer;
	iov.iov_len = packet_size;
	iov_iter_kvec(&msg.msg_iter, READ, &iov, 1, iov.iov_len);

	len = sock_recvmsg(sock, &msg, msg.msg_flags);
/*P1010627 begin*/
	if (len < 0) {
		/* ソケットの受信エラー */
		trc_data1.label = 140;
		rc = len;
		vfree(buffer);		/*P1010648*/
		goto err_trc;
	} else if (len == 0) {
		/* ソケットが正常に切断された */
		trc_data1.label = 150;
		rc = 0;			/*P1020686*/
		goto err_trc;
	}
/*P1010627 end*/
	
	*recv_len = 0;
	return buffer;

err_trc:
	trc_data1.rc = rc;
	trc_data1.len = len;
	hvr_global_trc(HVR_TRC_MAIN,
		       HVR_T_TCP_RECEIVER_WORKER,
		       &trc_data1, sizeof(trc_data1));
	
	return ERR_PTR(rc);					/*P1010627*/
}

/*# ****************************************************************************
TCP通信のパケット送信処理

返り値
  0: 正常終了
 -1: 送信失敗

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
int hvr_tcp_sendope(
	struct socket *sock,
	struct mutex *sk_mutex,					    /*P1020710*/
	struct hvr_connection *conn, 
	struct hvr_tcp_sendmsg_mng *ope)
{
	int reslen;	/* 残送信バイト数 */
	int len;	/* 送信バイト数 */

	struct msghdr msg = {
		.msg_flags = MSG_NOSIGNAL,
		.msg_name = &conn->tcp_dst_peer_addr_in,
		.msg_namelen = sizeof(struct sockaddr_in)
	};
	struct kvec iov[2] = {0};

	struct hvr_t_tcp_sendope trc_data;

	/* ヘッダ設定 */
	iov[0].iov_base = ope->hdr;
	iov[0].iov_len = HVR_TCP_PKT_HDR_SZ;
	iov[1].iov_base = ope->payload;
	iov[1].iov_len = ((struct hvr_tcp_pkt_spc_hdr *)ope->hdr)->payload_size;

	len = 0;
	reslen = iov[0].iov_len + iov[1].iov_len;

	mutex_lock(sk_mutex);					    /*P1020710*/
	len = kernel_sendmsg(sock, &msg, iov, 2, reslen);
	mutex_unlock(sk_mutex);					    /*P1020710*/
	if (len <= 0) {
		trc_data.label = 10;
		trc_data.len = len;
		trc_data.reslen = reslen;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_TCP_SENDOPE,
			&trc_data, sizeof(trc_data));
		pr_err("connection closed or err %d\n", len);
		ope->error = HVR_TCP_SENDMSG_ERR_KERNEL_SENDMSG;	/*P1010448*/
		ope->error_detail = len;				/*P1010448*/
		return len;						/*P1010448*/
	}
	reslen -= len;
	if(reslen < 0) {
		trc_data.label = 20;
		trc_data.len = len;
		trc_data.reslen = reslen;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_TCP_SENDOPE,
			&trc_data, sizeof(trc_data));
		pr_err("Tcp sendmsg bytes err %d %d\n", len, reslen);
		ope->error = HVR_TCP_SENDMSG_ERR_SENDMSG_SIZE_MISMATCH;	/*P1010448*/
		ope->error_detail = reslen;				/*P1010448*/
		return len;						/*P1010448*/
	}
	
	if(reslen != 0) {
		trc_data.label = 30;
		trc_data.len = len;
		trc_data.reslen = reslen;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_TCP_SENDOPE,
			&trc_data, sizeof(trc_data));
		ope->error = HVR_TCP_SENDMSG_ERR_SENDMSG_SIZE_MISMATCH;	/*P1010448*/
		ope->error_detail = reslen;				/*P1010448*/
		return len;						/*P1010448*/
	}
	DBG_print_tcp_packet((char *)ope->hdr, DBG_TCP_SEND_REQ);

	return 0;
}


/*# ****************************************************************************
TCP応答時のコールバック関数

返り値
  無し

ロック
 必須条件:      無し
 確保解放:      base_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
void hvr_tcp_send_operation_wait_callback(
	void *ptr)
{
	struct hvr_tcp_sendmsg_mng *sendmng;


	/* 応答待ちしているプロセスを起床 */
	sendmng = (struct hvr_tcp_sendmsg_mng *)ptr;
	complete(&sendmng->resp_done);
}
