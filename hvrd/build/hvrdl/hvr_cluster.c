/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

#include <linux/module.h>
#include <linux/fs.h>
#include <linux/vmalloc.h>

#include "hvr_base.h"
#include "hvr_cluster.h"
#include "hvr_ioctl.h"
#include "hvr_control_kern.h"
#include "hvr_transport.h"
#include "hvr_trace_data.h"		/*P1010118*/
#include "hvr_trace.h"			/*P1010118*/
#include "hvr_timer.h"
#include "hvr_dsm.h"
#include "hvr_macros.h"			/*P1010580*/
#include "hvr_iodone.h"			/*P1020785*/

#include "libhvrdl.h"			/*P1021455*/
/*P1010580 delete */

/* 内部関数 */
int hvr_cluster_try_establish_all_hosts(		/*P1021475*/
	struct hvr_clu_activate_arg *karg,		/*P1021475*/
	int *is_connect);				/*P1021475*/

/*# ********************************************************************
IPv4アドレスを表す文字列が有効であるかを判定する関数

返り値
 1: 文字列srcは有効なIPv4アドレスである
 0: 文字列srcは無効なIPv4アドレスである。もしくは判定に失敗した。

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 IPv4の表記方法は何通りかあるが、本関数ではドット付き10進記法
 (例:「192.168.0.1」)のみを有効なIPv4アドレスとして判定する。
 2進数, 10進数, 16進数表記(例:「0xc0a80001」)は無効である。
***********************************************************************/
inline int hvr_is_ipv4_addr_valid(
	const char *src,	/* 有効なIPv4アドレスであるかを判定する文字列 */
	int srclen)		/* 文字列srcの最大長 */
{
	u8 tmp_dst[4];		/* 変換したIPアドレスを格納する一時変数 */
	int rc;			/* 関数の戻り値(判定結果) */

	rc = 0;
	/* 文字列が有効なIPv4アドレスであるかを
	 * in4_pton()でIPアドレスの変換に成功するか否かで判定している。
	 */
	rc = in4_pton(src, srclen, tmp_dst, -1, NULL);
	
	return (rc);
}


/*# ********************************************************************
ポート番号がHVRDで設定できるポート番号の範囲内であるかを判定する関数

返り値
 1: 引数portはHVRDで設定できるポート番号の範囲内
 0: 引数portはHVRDで設定できるポート番号の範囲外

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 指定可能なポート番号は0～65535					      P0000026
***********************************************************************/
inline int hvr_is_port_valid(
	int port)		/* 判定するポート番号 */	    /*P0000026*/
{
	int rc;			/* 関数の戻り値 */

	rc = 0;

	if ((port >= HVR_NETWORK_VALID_PORT_MIN) &&
		(port <= HVR_NETWORK_VALID_PORT_MAX)) {
		rc = 1;
	}

	return (rc);
}

/*# ********************************************************************
hvr_host構造体を確保する関数

返り値
 NULL以外: 確保したhvr_host構造体のアドレス
 NULL: hvr_host構造体の確保に失敗した

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 エラー時の独自トレースは呼び出し元で出力する。
***********************************************************************/
struct hvr_host *hvr_alloc_host(void)
{
	struct hvr_host *host;		/* 確保するhvr_host */

	host = kzalloc(sizeof(struct hvr_host), GFP_KERNEL);
	if (host == NULL) {
		return NULL;
	} else {
		return host;
	}
}

/*# ********************************************************************
hvr_host構造体を解放する関数

返り値
 なし

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 特に無し
***********************************************************************/
void hvr_free_host(
	struct hvr_host *host)		/* 解放するhvr_host */
{
	kfree(host);
}
void hvr_free_hosts(void)
{
	int i;				/* カウンタ */
	struct hvr_base *base;		/* base構造体 */

	base = hvr_get_hvr_base();
	
	for (i = 0; i < HVR_MAX_HOSTS; i++) {	/* todo:条件がMAX_HOSTで良いかは要確認。クラスタ内は4台（自ホスト含む）合ってそう */
		/* fixme:自ホストはkzallocで確保していないため無視*/
		if (i == 0) {
			continue;
		}
		/* 解放済みまたは未設定のホストは無視 */
		if (base->cluster.host[i] == NULL) {
			continue;	
		}
		hvr_free_host(base->cluster.host[i]);
		base->cluster.host[i] = NULL;
	}
}

/*# ********************************************************************
hvr_host構造体を初期化する関数

返り値
 0:       hvr_host構造体の初期化に成功した
 -EINVAL: hvr_host構造体の初期化に失敗した

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/
int hvr_init_host(
		struct hvr_host *host,	/* 初期化するhvr_host */
		char *hostname,		/* 確保するホストのホスト名 */
		int hostname_len,	/* ホスト名の長さ */
		char *ip_addr_str,	/* ホストのIPアドレスの文字列 */
		char *ha_mon_name,	/* ha_mon_nameの文字列*//*P1010121*//*P1020690*/
		int udp_port,		/* ホストのポート番号 *//*P0000026*//*P1010121*/
		int tcp_srcport,	/* 制御通信用ポート番号(送信元) */  /*P1010121*/
		int tcp_dstport)	/* 制御通信用ポート番号(送信先) */  /*P1010121*/
{
	int rc;
	int len;						/*P1010118*/
	int i;
	int retcode;
	struct hvr_t_ioctl_cluster_activate_init_host_ret	trc_data1;


	rc  = 0;
	len = 0;						/*P1010118*/
	retcode = 0;
	memset((void *)&trc_data1, 0, sizeof(trc_data1));

	/* ホスト名の長さを確認 */
	if (hostname_len > HVR_MAX_HOSTNAME) {
		trc_data1.line_num = __LINE__;
		trc_data1.rc = -EINVAL;
		strncpy(trc_data1.name, "hostname", 
			sizeof(trc_data1.name));
		trc_data1.val = hostname_len;
		retcode = -EINVAL;
		goto err;
	}
	memset(&host->hostname, 0, sizeof(host->hostname));	/*P0000095*/
	strncpy(host->hostname, hostname, hostname_len);

	/* udp_portポート番号が有効な範囲内であるかを確認*/	/*P1010121*/
	if (hvr_is_port_valid(udp_port) != 1) {			/*P1010121*/
		trc_data1.line_num = __LINE__;
		trc_data1.rc = -EINVAL;
		strncpy(trc_data1.name, "udp_port", 
			sizeof(trc_data1.name));
		trc_data1.val = udp_port;
		retcode = -EINVAL;
		goto err;
	}
/*P1010118 begin*/
	/* tcp_srcportポート番号が有効な範囲内であるかを確認*/	/*P1010121*/
	if (hvr_is_port_valid(tcp_srcport) != 1) {		/*P1010121*/
		trc_data1.line_num = __LINE__;
		trc_data1.rc = -EINVAL;
		strncpy(trc_data1.name, "tcp_srcport", 
			sizeof(trc_data1.name));
		trc_data1.val = tcp_srcport;
		retcode = -EINVAL;
		goto err;
	}
	/* tcp_dstportポート番号が有効な範囲内であるかを確認*/	/*P1010121*/
	if (hvr_is_port_valid(tcp_dstport) != 1) {		/*P1010121*/
		trc_data1.line_num = __LINE__;
		trc_data1.rc = -EINVAL;
		strncpy(trc_data1.name, "tcp_dstport", 
			sizeof(trc_data1.name));
		trc_data1.val = tcp_dstport;
		retcode = -EINVAL;
		goto err;
	}
/*P1010121 begin*/
/*P1020690 begin*/
	/* ha_mon_nameの長さを確認 */
	len = strlen(ha_mon_name);
	if (len > HVR_MAX_HA_MON_NAME) {
		trc_data1.line_num = __LINE__;
		trc_data1.rc = -EINVAL;
		strncpy(trc_data1.name, "ha_mon_name", 
			sizeof(trc_data1.name));
		trc_data1.val = ha_mon_name;
		retcode = -EINVAL;
		goto err;
	}
/*P1020690 end*/
/*P1010121 end*/
/*P1010118 end*/
	/* 変換元のIPアドレスが有効な範囲内であるかを確認 */
	if (hvr_is_ipv4_addr_valid(ip_addr_str, HVR_MAX_IPADDR) != 1) {
		trc_data1.line_num = __LINE__;
		trc_data1.rc = -EINVAL;
		strncpy(trc_data1.name, "ip_addr", 
			sizeof(trc_data1.name));
		trc_data1.val = 0;
		strncpy(trc_data1.val_str, ip_addr_str, 
			sizeof(trc_data1.val_str));
		retcode = -EINVAL;
		goto err;
	}

	/* 構造体の各メンバ設定 */
	rc = in4_pton(ip_addr_str, HVR_MAX_IPADDR,
		(u8 *)&host->local_addr.s_addr, -1, NULL);
	/* in4_pton()は成功したときに1, 失敗したときに0を返す */
	if (rc == 0) {
		trc_data1.line_num = __LINE__;
		trc_data1.rc = -EINVAL;
		strncpy(trc_data1.name, "ip_addr", 
			sizeof(trc_data1.name));
		trc_data1.val = 0;
		strncpy(trc_data1.val_str, ip_addr_str, 
			sizeof(trc_data1.val_str));
		retcode = -EINVAL;
		goto err;
	}
/*P1010118 begin*/
	/* udp_portの設定 */					/*P1010121*/
	host->local_port = htons((uint16_t)udp_port);		/*P1010121*/
	
	/* tcp_srcport、tcp_dstportの設定 */			/*P1010121*/
	host->tcp_srcport  = htons((uint16_t)tcp_srcport);	/*P1010121*/
	host->tcp_dstport = htons((uint16_t)tcp_dstport);	/*P1010121*/
	
/*P1020690 begin*/
	/* ha_mon_nameの設定 */
	memset(&host->ha_mon_name, 0, 				/*P1010121*/
		sizeof(host->ha_mon_name));			/*P1010121*/
	strncpy(host->ha_mon_name, ha_mon_name,			/*P1010121*/
		sizeof(host->ha_mon_name));			/*P1010121*/
/*P1020690 end*/
/*P1010118 end*/

	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		INIT_LIST_HEAD(&host->ope_req_wait_list[i]);
		INIT_LIST_HEAD(&host->ope_res_wait_list[i]);
		mutex_init(&host->sk_tcp_inc_mutex[i]);		/*P1020710*/
		mutex_init(&host->sk_tcp_out_mutex[i]);		/*P1020710*/
	}	

	return 0;
err:
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_IOCTL_CLUSTER_ACTIVATE_INIT_HOST_RET,
		&trc_data1, sizeof(trc_data1));

	return (retcode);

}

void hvr_uninit_host(struct hvr_host *host)
{
	memset(host, 0, sizeof(struct hvr_host));
}

/*# ********************************************************************
hvr_connection構造体を確保する関数

返り値
 NULL以外: 確保したhvr_connection構造体のアドレス
 NULL: hvr_connection構造体の確保に失敗した

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 エラー時の独自トレースは呼び出し元で出力する。
***********************************************************************/
struct hvr_connection *hvr_alloc_connection(void)
{
	struct hvr_connection *conn;	/* 確保するhvr_connection */
	
	conn = kzalloc(sizeof(struct hvr_connection), 	/*P1010617*/
			GFP_KERNEL);			/*P1010617*/
	if (conn == NULL) {
		return NULL;
	} else {
		/* reconnect_waitを初期化 P1021255 */
		init_completion(&conn->reconnect_wait);
		return conn;
	}
}

/*# ********************************************************************
hvr_connection構造体を解放する関数

返り値
 なし

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 特に無し
***********************************************************************/
void hvr_free_connection(
	struct hvr_connection *conn)	/* 解放するhvr_connection */
{
	kfree(conn);
}
void hvr_free_connections_for_host(
	struct hvr_host *host)		/* hvr_connectionを解放する対象のhost */
{
	int i;				/* カウンタ */

	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		if (host->connections[i] == NULL) {
			continue;
		}
		kfree(host->connections[i]);
		host->connections[i] = NULL;
	}
}
void hvr_free_connections_all(void)
{
	int i;				/* カウンタ */
	struct hvr_base *base;		/* base構造体 */

	base = hvr_get_hvr_base();
	
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (base->cluster.host[i] == NULL) {
			continue;
		}
		hvr_free_connections_for_host(base->cluster.host[i]);
	}
}


/*# ********************************************************************
hvr_connection構造体を初期化する関数

返り値
 0:       hvr_connection構造体の初期化に成功した
 -EINVAL: hvr_connection構造体の初期化に失敗した

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 本関数ではpeer_addr_inとmtuは初期化しない。
***********************************************************************/
int hvr_init_connection(
		struct hvr_connection *conn,
		struct hvr_host *host_local,	/* 自ホスト */
		struct hvr_host *host_remote)	/* 接続先ホスト */
{
	if (conn == NULL) {
		return (-EINVAL);
	}
	if ((host_local == NULL)  ||
		(host_remote == NULL) ||
		(host_local == host_remote)) {
		return (-EINVAL);
	}
	
	conn->peer_addr.s_addr = host_remote->local_addr.s_addr;
	conn->udp_peer_port = host_remote->local_port;		/*P1010121*/
	conn->tcp_dst_peer_port = host_remote->tcp_dstport;	/*P1010121*/
	conn->stat = HVR_CON_STAT_DISCONNECTED;
	
	conn->l_host = host_local;
	conn->r_host = host_remote;
	
	init_completion(&conn->tcp_try_wait);			/*P1021261*/
	init_completion(&conn->reconnect_wait);			/*P1021392*/
	
	return 0;
}

/*# ********************************************************************
IPアドレスの昇順にホストの優先度を
0(最高)～numhosts(最低)の範囲で設定する。

返り値
 0:	成功
 0以外:	失敗(配列にアドレス未設定の要素が含まれている)

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 引数hostsの配列の各要素の順番はIPアドレスの昇順と一致している必要はない。
***********************************************************************/
int hvr_set_hosts_priolity(
		struct hvr_host **hosts,	/* 構造体のアドレスの配列のアドレス */
		int numhosts)
{
	unsigned int non_alcd_min_addr;		/* 優先順位未割り当てのホストのうち、
						 * もっともIPアドレスが小さいホストを格納する
						 * 一時変数 */
	unsigned int alcd_max_addr;		/* 優先順位割り当て済みのホストのうち
						 * もっともIPアドレスが大きいホストのアドレス */
	unsigned int cur_prio;			/* 割り当て中の優先順位一時変数 */
	int i;
	int j;

	i = 0;
	j = 0;
	alcd_max_addr = 0;
	cur_prio = 0;

	/* 後で優先順位が設定できていることを確認するため
	 * 全ホストの優先度を未設定を意味する値(-1)で設定しておく */
	for (i = 0; i < numhosts; i++) {
		/* hostが設定されていない場合はエラー */
		if (hosts[i] == NULL) {
			return -EINVAL;
		}
		hosts[i]->priority = -1;
	}

	for (cur_prio = 0; cur_prio < numhosts; cur_prio++) {
		non_alcd_min_addr = UINT_MAX;
		j = 0;
		/* 優先順位が未割り当てのホストのうち、
		 * もっともIPアドレスが小さいホストを探索する */
		 for (i = 0; i < numhosts; i++) {
			if (hosts[i]->local_addr.s_addr < non_alcd_min_addr &&
			    hosts[i]->local_addr.s_addr > alcd_max_addr) {
				non_alcd_min_addr = hosts[i]->local_addr.s_addr;
				j = i;
			}
		}
		/* ホストへ優先順位を割り当てる */
		hosts[j]->priority = cur_prio;
		alcd_max_addr = hosts[j]->local_addr.s_addr;
	}

	/* 優先順位未設定のホストがある場合はエラー */
	for (i = 0; i < numhosts; i++) {
		if (hosts[i]->priority == -1) {
			return -EINVAL;
		}
	}

	return 0;
}

/*# ********************************************************************
クラスタ内の全ホストとの接続を行う。

返り値
 0: 成功
 0以外: 失敗

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/
int hvr_cluster_try_establish_all_hosts(
	struct hvr_clu_activate_arg *karg,	/* activateの引数 *//*P1021475*/
	int *is_connect)			/* リモートホストと接続したか否か *//*P1021475*/
{
	struct hvr_base *base;
	int i;
	int j;
	int rc;
	int line_num;

	char *payload;		/* パケットのペイロード部 */
	int payload_size;	/* ペイロードの大きさ */
	struct hvr_host *pl_hosts;
	struct hvr_connection *conn;
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;
	struct hvr_t_try_establish_all_hosts_enter trc_data1;	/*P1021475*/
	struct hvr_t_try_establish_all_hosts_ret   trc_data2;	/*P1021475*/


	karg->rc = 0;
	rc = 0;
	base = hvr_get_hvr_base();
/*P1021475 begin*/
	*is_connect = 0;
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));

	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_TRY_ESTABLISH_ALL_HOSTS_ENTER,
		&trc_data1, sizeof(trc_data1));
/*P1021475 end*/

	payload_size = sizeof(struct hvr_clu_activate_arg) +
			sizeof(struct hvr_host) * HVR_MAX_HOSTS;
	payload = (char *)vmalloc(payload_size);
/*P1010654 begin */
	if (payload == NULL) {
		/* メモリ領域確保に失敗 */
/*P1021475 begin*/
		trc_data2.line_num = __LINE__;
		trc_data2.rc = RC_ENOMEM;
		trc_data2.is_connect = *is_connect;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_TRY_ESTABLISH_ALL_HOSTS_RET,
			&trc_data2, sizeof(trc_data2));
/*P1021475 end*/
		return RC_ENOMEM;
	}
/*P1010654 end */
	
	memset(payload, 0, payload_size);

	pl_hosts = (struct hvr_host *)(payload + sizeof(struct hvr_clu_activate_arg));

	/* activateの引数で渡されたホスト情報をコピーする */
	memcpy(payload, karg, sizeof(struct hvr_clu_activate_arg));
	
	j = 0;
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (base->cluster.host[i] != NULL) {
			memcpy(pl_hosts + j, base->cluster.host[i], sizeof(struct hvr_host));
			j++;
		}
	}
	
	/* 各ホストとの接続を取得する */
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (base->cluster.host[i] == NULL) {
			continue;
		}
		if (base->cluster.host[i] != &base->self_host) {
			conn = hvr_get_connection_by_hosts(&base->self_host ,base->cluster.host[i]);
/*P1010448 begin*/
			if (conn == NULL) {
/*P1021475 begin*/
				/* リモートホストと接続不可 */
				*is_connect = 0;
				trc_data2.line_num = __LINE__;
				trc_data2.rc = RC_EINVAL;
				trc_data2.is_connect = *is_connect;
				hvr_global_trc(HVR_TRC_MAIN,
					HVR_T_TRY_ESTABLISH_ALL_HOSTS_RET,
					&trc_data2, sizeof(trc_data2));
/*P1021475 end*/
				vfree(payload);		/*P1010634*/
				return RC_EINVAL;
			}
/*P1021398 begin*/
			/* 接続先ホストとのTCP接続を確立させる */
			/* TCP 送信用ソケットの状態を「初期状態」から「接続待機中」に遷移する */
/*P1021398 begin*/
			rc = hvr_change_state(HVR_TCP_OUT,
					HVR_SOCK_STATE_CONNECTING,
					HVR_CHNAGE_STATE_MODE_WAIT,
					HVR_CLUSTER_TYPE_ACTIVATE,
					0,
					0,
					__func__,
					__LINE__);
/*P1021398 end*/
			if (rc != 0) {
/*P1021475 begin*/
				/* リモートホストと接続不可 */
				*is_connect = 0;
				trc_data2.line_num = __LINE__;
				trc_data2.rc = rc;
				trc_data2.is_connect = *is_connect;
				hvr_global_trc(HVR_TRC_MAIN,
					HVR_T_TRY_ESTABLISH_ALL_HOSTS_RET,
					&trc_data2, sizeof(trc_data2));
/*P1021475 end*/
				vfree(payload);		/*P1010634*/
/*P1020936 begin*/
				switch (rc) {
				case -EINVAL:
					return RC_EINVAL;
					break;
				case -EEXIST:
					return RC_EXIST;
					break;
				case -ERESTARTSYS:
					return RC_ERESTARTSYS;
					break;
				case -ETIMEDOUT:		/*P1021449*/
					return RC_TIMEDOUT;	/*P1021449*/
				default:
					return RC_ERROR;
					break;
				}
/*P1020936 end*/
			}
			
			/* TCP 送信用ソケットの状態を「接続待機中」から「通信中」に遷移する */
/*P1021398 begin*/
			rc = hvr_change_state(HVR_TCP_OUT,
					HVR_SOCK_STATE_CONNECTED,
					HVR_CHNAGE_STATE_MODE_WAIT,
					HVR_CLUSTER_TYPE_ACTIVATE,
					0,
					0,
					__func__,
					__LINE__);
/*P1021398 end*/
			if (rc != 0) {
/*P1021475 begin*/
				/* リモートホストと接続不可 */
				*is_connect = 0;
				trc_data2.line_num = __LINE__;
				trc_data2.rc = rc;
				trc_data2.is_connect = *is_connect;
				hvr_global_trc(HVR_TRC_MAIN,
					HVR_T_TRY_ESTABLISH_ALL_HOSTS_RET,
					&trc_data2, sizeof(trc_data2));
/*P1021475 end*/
				vfree(payload);		/*P1010634*/
/*P1020936 begin*/
				switch (rc) {
				case -EINVAL:
					return RC_EINVAL;
					break;
				case -ENOMEM:
					return RC_ENOMEM;
					break;
				case -EEXIST:
					return RC_EXIST;
					break;
				default:
					return RC_ERROR;
					break;
				}
/*P1020936 end*/
			}
/*P1010448 end*/
			ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_CLUSTER, HVR_PKT_STYPE_ACT, HVR_PKT_SSTYPE_CNT_DATA_EXCHG, HVR_PKT_TYPE_REQ);
			ope_mng = hvr_tcp_create_sendmng(conn, ope_type, payload, payload_size, hvr_tcp_send_operation_wait_callback);
			if (IS_ERR(ope_mng)) {
/*P1021475 begin*/
				*is_connect = 0;
				trc_data2.line_num = __LINE__;
				trc_data2.rc = RC_ENOMEM;
				trc_data2.is_connect = *is_connect;
				hvr_global_trc(HVR_TRC_MAIN,
					HVR_T_TRY_ESTABLISH_ALL_HOSTS_RET,
					&trc_data2, sizeof(trc_data2));
/*P1021475 end*/
				vfree(payload);		/*P1010634*/
				return RC_ENOMEM;
			}
			/* リモートホストと接続まで完了した */	/*P1021475*/
			*is_connect = 1;			/*P1021475*/
			
			ope_mng->ope_type = HVR_PKT_STYPE_ACT;
			ope_mng->timeout = jiffies_to_msecs(	    /*P1021179*/
				hvr_cluster_activate_remaining_jiffies(&base->cluster)) / 1000; /*P1021179*/

			rc = hvr_tcp_send_operation_wait_interruptible(ope_mng);	/*P1010448*/
			switch (rc) {
			case 0:
				if (ope_mng->result == 0) {
					/* リモート側でREADYにしているので
					 * ローカル側もREADYにする */
					hvr_set_activate_hosts(conn);
					rc = RC_SUCCESS;
/*P1021475 begin*/
				} else if (ope_mng->result == -ETIMEDOUT) {
					/* hvr_tcp_send_operation_wait_interruptibleの
					 * 返り値が-ETIMEDOUTの場合、通信不可
					 */
					rc = RC_TIMEDOUT;
					line_num = __LINE__;
				} else {
					/* hvr_nwk_ope_activateの結果を
					 * 呼び出し元へ返す。
					 */
					if (ope_mng->result == RC_CLU_ACT_STAT_STOP) {
						rc = RC_CLU_ACT_ALLOW_READY_S;
					} else if (ope_mng->result == RC_CLU_ACT_STAT_NOT_STOP) {
						rc = RC_CLU_ACT_NOT_ALLOW_READY_S;
					} else {
						rc = ope_mng->result;
					}
/*P1021475 end*/
					line_num = __LINE__;
				}
				break;
			case -ENOMEM:
				rc = RC_ENOMEM;
				line_num = __LINE__;
				break;
			case -ENOTCONN:				/*P1021473*/
				rc = RC_CLU_COMM_ECONNECT;	/*P1021473*/
				line_num = __LINE__;		/*P1021473*/
				break;				/*P1021473*/
			default:
				rc = RC_ERROR;
				line_num = __LINE__;
				break;
			}
/*P1021475 begin*/
			/* 接続結果をトレースに記録する */
			trc_data2.line_num = line_num;
			trc_data2.rc = rc;
			trc_data2.is_connect = *is_connect;
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_TRY_ESTABLISH_ALL_HOSTS_RET,
				&trc_data2, sizeof(trc_data2));
/*P1021475 end*/
			hvr_tcp_destroy_sendmng(ope_mng);
		}
		
		/* 1ホストでも接続確立に失敗した場合はエラー */
		if (rc != RC_SUCCESS) {
			karg->rc = rc;							/*P1010448*/
			break;
		}
	}
	
	return rc;

}


/*# ****************************************************************************
受信済パケットを受信パケットの処理待ちキューから取得する

返り値
 true:  処理待ちのパケットを取得した
 false: 処理待ちのパケットがない
ロック
 必須条件:      無し
 確保解放:      task_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
bool hvr_check_all_hosts_ready(int *rc)	/* 実行結果 */
{

	struct hvr_base *base;
	int i;
	int j;
	struct hvr_connection *conn;

	
	base = hvr_get_hvr_base();


	/* 各ホストとの接続を取得する */
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (base->cluster.host[i] == NULL) {
			continue;
		}
		for (j = 0; j < HVR_MAX_HOSTS; j++) {
			if (base->cluster.host[j] == NULL) {
				continue;
			}
			/* 同じホスト同士は比較しない */
			if (i == j){
				continue;
			}
			conn = hvr_get_connection_by_hosts(base->cluster.host[i], base->cluster.host[j]);
			if (conn == NULL) {
				*rc = -EINVAL;
				return false;
			}
			if (conn->stat != HVR_CON_STAT_READY) {
				*rc = 0;
				return false;
			}
		}
	}
	*rc = 1;
	return true;
}


/*# ********************************************************************
クラスタ内の全ホストからの接続が確立するまで待機する。

返り値
 0: 待機失敗
 1: 待機成功
 2: 待機失敗(シグナルによる中断)			P1021475

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/

int hvr_cluster_wait_for_conn_established_all_host(void)
{
	struct hvr_base *base;
	int res;
	int rc;
	base = hvr_get_hvr_base();

	res = 0;
	rc = wait_event_interruptible_timeout(
			base->cluster.activation_waitq,
			hvr_check_all_hosts_ready(&res),
			hvr_cluster_activate_remaining_jiffies(&base->cluster)); /*P1021179*/
/*P1021464 begin*/
	if (rc < 0) {
		/* 待機失敗 */
		/* シグナルによる中断(-ERESTARTSYS, -EINTR) */
		/* シグナルによる中断の場合、activateはエラー終了する */
		return 2;
	}
	if (rc == 0) {
/*P1021464 end*/
		/* 待機失敗 */
		/* rc=0はタイムアウト */
		return 0;
	}

	return 1;
}
/*P1020785 delete*/

/*P1020785 begin*/
/*# ********************************************************************
通信不可となったホストを切り離し状態にする

返り値
 無し

ロック
 必須条件:      base_lock
 確保解放:      dsm_cluster_lock, reg_lock, dsm_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
 通信ができない状態なので、w_lockは取らずにdsm_cluster_lockを取得して
 仮想共有メモリを更新する。
***********************************************************************/
void hvr_host_disconnect(struct hvr_connection *conn) {
	struct hvr_base *base;
	struct hvr_dsm_cluster	*dsm_cluster;

	unsigned long irq;
	int	i;
	struct hvr_rpl_device *hrdev;
	struct hvr_connection *conn_pair;					/*P1020943*/

	struct hvr_t_host_disconnect trc_data1;	/* ホスト切り離し記録および	P1021194
						 * 切り離し前時点の状態保存用トレース P1021194*/

	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;

/*P1021194 begin*/
	trc_data1.conn = conn;
	strncpy(trc_data1.r_hostname,
		conn->r_host->hostname,
		HVR_MAX_HOSTNAME);
	trc_data1.pre_conn_stat = conn->stat;
/*P1021194 end*/

	/* クラスタをREADY_Eにする */
	spin_lock_irqsave(&dsm_cluster->cluster_lock.dsm_cluster_lock, irq);
	trc_data1.pre_seqno = dsm_cluster->seqno;					/*P1021194*/
	trc_data1.pre_clst_stat_loc = dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].clst_stat;/*P1021194*/
	trc_data1.pre_clst_stat_glo = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat; /*P1021194*/
/*P1021586 begin*/
	if ((dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat == HVR_CLST_STAT_STOP) ||
	    (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat == HVR_CLST_STAT_READY_E)) {
		/* Stopまたは既にREADY(E)状態である。状態変更せず終了する
		   ここで、seqnoを書き換えると
		   再接続(reconnect)でsplit-brain状態と誤認する場合があり、
		   再接続失敗となってしまう   */
		trc_data1.label = 200;
		goto out_unlck_and_trc;
	}
/*P1021586 end*/

	dsm_cluster->seqno++;
	dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].clst_stat = HVR_CLST_STAT_READY_E;
	dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat = HVR_CLST_STAT_READY_E;
	spin_unlock_irqrestore(&dsm_cluster->cluster_lock.dsm_cluster_lock, irq);
	
	/* 指定されたホストの状態をERRORにする */
	conn->stat = HVR_CON_STAT_ERROR;
	
	conn_pair = hvr_get_connection_by_hosts(conn->r_host ,conn->l_host);	/*P1020943*/
/*P1020084 begin*/
	if (conn_pair != NULL) {
		trc_data1.pre_conn_pair_stat = conn_pair->stat;			/*P1021194*/
		conn_pair->stat = HVR_CON_STAT_UNKNOWN;				/*P1020943*/
	} else {
		/* ペアの接続が取得できなかった場合(通常あり得ない)は
		 * トレースを出力する */
		trc_data1.label = 10;
		trc_data1.already_disconnected = 0;		    /*P1021586*/
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_HOST_DISCONNECT,
			&trc_data1, sizeof(trc_data1));
	}
/*P1020084 end*/
	
	/* 自ホストがon-priの擬似デバイスを切り離し済みに設定する */		/*P1021399*/
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	for (i = 0; i < HVR_MAX_RPL_DEV; i++) {
		hrdev = hvr_dev_reg.hvr_rdev_regs[i];
		if (hrdev != NULL) {
			hrv_split_rpl_device(hrdev);
		}
	}
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);

	/* ホスト切り離しを独自トレースに記録する */				/*P1021194*/
	trc_data1.label = 100;							/*P1020084*/
	trc_data1.already_disconnected = 0;					/*P1021586*/
	hvr_global_trc(HVR_TRC_MAIN, 						/*P1021194*/
		HVR_T_HOST_DISCONNECT,						/*P1021194*/
		&trc_data1, sizeof(trc_data1));					/*P1021194*/

	/* 通信切断のエラーメッセージをsyslogに出力する */
	pr_err("KALVxxxx-E: hvrdl: network connection error. %s\n", conn->r_host->hostname);

	return;
/*P1021586 begin*/
out_unlck_and_trc:
	spin_unlock_irqrestore(&dsm_cluster->cluster_lock.dsm_cluster_lock, irq);

	/* ホスト切り離しが要求されたが、実行しなかったことを独自トレースに記録する */
	trc_data1.already_disconnected = 1;
	trc_data1.pre_conn_pair_stat = 0;
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_HOST_DISCONNECT,
		&trc_data1, sizeof(trc_data1));

	return;
/*P1021586 end*/
}

/*# ********************************************************************
ホストが切り離し状態かチェックする

返り値
 0：切り離されていない
 -1:切り離されている
 
ロック
 必須条件:      base_lock
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/
int hvr_host_check_disconnect(struct hvr_connection *conn) {

	if (conn->stat == HVR_CON_STAT_ERROR) {
		return(-1);
	}
	
	return(0);
}
/*P1020785 end*/
/*P1021411 begin*/
/*# ********************************************************************
クラスタをReady(S)状態にする

返り値
 無し

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 クラスタをReadyにできず1ノードで起動する際に使用する。
***********************************************************************/
int hvr_cluster_ready_single(void) {
	struct hvr_base *base;
	struct hvr_dsm_cluster	*dsm_cluster;
/*P1021433 delete*/
	struct hvr_t_ioctl_cluster_activate_ready_s_ret trc_data1;
					/* Ready(S)設定記録および
					 * Ready(S)設定前時点の状態保存用トレース
					 */
/*P1021433 delete*/
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
/*P1021433 delete*/
	
	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;
	
/*P1021433 delete*/
	/* ホスト間通信は確立できていないため、Ready(S)にする。
	 * dsm_lockでforce_lockを更新すると+10するため、
	 * dsm_lockは確保せず、直接更新する。
	 */							/*P1021433*/
	
	/* クラスタをREADY_Sにする */
	strncpy(trc_data1.hostname, base->self_host.hostname,
		HVR_MAX_HOSTNAME);
	trc_data1.pre_seqno = dsm_cluster->seqno;
	trc_data1.pre_clst_stat = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
	
	/* ローカル面、グローバル面を直接更新する */		/*P1021463*/
	dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].clst_stat  = HVR_CLST_STAT_READY_S;
	dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat = HVR_CLST_STAT_READY_S;
	dsm_cluster->cluster_lock.force_lock = 1;
	
	/* seqnoを+1更新する */					/*P1021463*/
	dsm_cluster->seqno++;					/*P1021463*/
/*P1021433 delete*/
	
	/* 独自トレースに記録する */
	trc_data1.line_num = __LINE__;
	trc_data1.rc = 0;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_IOCTL_CLUSTER_ACTIVATE_READY_S_RET,
		&trc_data1, sizeof(trc_data1));
	
	/* 通信切断のエラーメッセージをsyslogに出力する */
	pr_err("KALVxxxx-W: hvrdl: Cluster status has been activated with Ready(S). %s\n", 	/*P1021450*/
		base->self_host.hostname);							/*P1021450*/
	return (0);
}
/*P1021411 end*/
/*# ********************************************************************
クラスタのActivate関数

返り値
 0: 成功
 0以外: 失敗

ロック
 必須条件:      無し
 確保解放:      base_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/
int hvr_ioctl_cluster_activate(
	void __user * arg)			/* i  : ioctlの引数(ユーザ空間) */
{
	int rc;					/* 呼び出した関数の戻り値 */
/*P1021438 delete*/
	int i;					/* ループ用カウンタ */
	int j;					/* ループ用カウンタ */
	int host_idx;				/* ホスト参照用インデックス */
	int conn_idx;				/* 処理中の接続のインデックス */
	int is_connect;				/* クラスタのTCP接続が完了したかを示すフラグ*//*P1021475*/
	unsigned long save_irq;			/* IRQ */
	int self_host_found_num;		/* 自ホストが定義されている個数 */
	int other_host_num;			/* 他ホストが定義されている個数 */
	int connection_per_host;		/* 1ホスト辺りのコネクション数 */
	struct hvr_clu_activate_arg *uarg;	/* ユーザから渡されたコマンド引数のユーザ空間のアドレス */
	struct hvr_clu_activate_arg act_arg;	/* ユーザから渡されたコマンド引数 */
	struct hvr_base *base;			/* base構造体 */
	struct hvr_host *host_self;		/* 自ホストの情報 */
	struct hvr_host *host_tmp;		/* 確保したhvr_hostの一時格納用 */
	struct hvr_host *tmp_hosts[HVR_MAX_HOSTS]; /* 確保したhvr_hostの一時格納用 */
	struct hvr_connection *tmp_conn;	/* 確保した接続先の一時格納用 */
	struct hvr_connection *tmp_conns[HVR_MAX_HOSTS][HVR_MAX_CONNECTION]; /* 確保した接続先の一時格納用 */

/*P1010118 begin*/
	struct hvr_t_ioctl_cluster_activate_enter		trc_data1;
	struct hvr_t_ioctl_cluster_cpy_err			trc_data2;
	struct hvr_t_ioctl_cluster_activate_host_count_err	trc_data3;
	struct hvr_t_ioctl_cluster_activate_conn_count_err	trc_data4;
	struct hvr_t_ioctl_cluster_mem_alloc_err		trc_data5;
	struct hvr_t_ioctl_cluster_activate_init_host_err	trc_data6;
	struct hvr_t_ioctl_cluster_activate_init_conn_err	trc_data7;
	struct hvr_t_ioctl_cluster_cluster_stat_err		trc_data8;
	struct hvr_t_ioctl_cluster_activate_ret			trc_data9;
/*P1010118 end*/
	struct hvr_dsm_cluster	*dsm_cluster;


	rc = 0;
	save_irq = 0;
	self_host_found_num = 0;
	other_host_num = 0;
	connection_per_host = 0;
	is_connect = 0;						/*P1021475*/
	
	uarg = (struct hvr_clu_activate_arg *)arg;
	base = hvr_get_hvr_base();
	host_self = &base->self_host;
	dsm_cluster = &base->dsm_table->dsm_cluster;

/*P1010118 begin*/
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_ACTIVATE_ENTER,
		&trc_data1, sizeof(trc_data1));
/*P1010118 end*/

	rc = copy_from_user(&act_arg, uarg, sizeof(act_arg));
	if (rc != 0) {
/*P1010118 begin*/
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_CPY_ERR,
			&trc_data2, sizeof(trc_data2));
/*P1010118 end*/
		return (-EFAULT);
	}

/*P1010670 begin*/
	/* 01-01: activateオペレーションが過去に試された場合はエラー */
	/* 01-02以降: 本エラーは撤廃する */
	spin_lock_irqsave(&base->base_lock, save_irq);
	if (base->cluster_activation_attempted == 1) {
		act_arg.rc = RC_ACTIVATION_ALREADY_ATTEMPT;
		spin_unlock_irqrestore(&base->base_lock, save_irq);
		rc = copy_to_user(uarg, &act_arg, sizeof(act_arg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}		
	}
	base->cluster_activation_attempted = 1;
	/* タイムアウト処理のためactivateの開始時刻を記録 */
	base->cluster.activate_start_jiffies = jiffies;		    /*P1021179*/
	spin_unlock_irqrestore(&base->base_lock, save_irq);
/*P1010670 end*/

	/* ユーザから渡された構造体の有効なホスト数が不正な場合エラー */
	if ((act_arg.valid_host_count == 0) ||
		(act_arg.valid_host_count > act_arg.max_host_count)) {

/*P1010118 begin*/
		trc_data3.line_num = __LINE__;
		trc_data3.valid_host_count = act_arg.valid_host_count;
		trc_data3.max_host_count = act_arg.max_host_count;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_ACTIVATE_HOST_COUNT_ERR,
			&trc_data3, sizeof(trc_data3));
/*P1010118 end*/

		act_arg.rc  = RC_EINVAL;
		/* リターン情報の設定 */
		rc = copy_to_user(uarg, &act_arg, sizeof(act_arg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}

	/* 自ホストが定義されていない場合と複数定義されている場合はエラー */
	for (i = 0; i < act_arg.valid_host_count; i++) {
		if (act_arg.hosts[i].is_self_host == 1) {
			self_host_found_num++;
		}
	}
	if (self_host_found_num != 1) {
		act_arg.rc  = RC_EINVAL;

/*P1010118 begin*/
		/* トレース保存 */
		trc_data3.line_num = __LINE__;
		trc_data3.valid_host_count = act_arg.valid_host_count;
		trc_data3.max_host_count = act_arg.max_host_count;
		trc_data3.self_host_found_count = self_host_found_num;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_ACTIVATE_HOST_COUNT_ERR,
			&trc_data3, sizeof(trc_data3));
/*P1010118 end*/

		rc = copy_to_user(uarg, &act_arg, sizeof(act_arg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}

	/* クラスター内の最大ホスト数を超えている場合はエラー*/
	if (act_arg.valid_host_count > HVR_MAX_HOSTS) {
		act_arg.rc  = RC_EINVAL;
/*P1010118 begin*/
		/* トレース保存 */
		trc_data3.line_num = __LINE__;
		trc_data3.valid_host_count = act_arg.valid_host_count;
		trc_data3.max_host_count = act_arg.max_host_count;
		trc_data3.self_host_found_count = self_host_found_num;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_ACTIVATE_HOST_COUNT_ERR,
			&trc_data3, sizeof(trc_data3));
/*P1010118 end*/
		/* リターン情報の設定 */
		rc = copy_to_user(uarg, &act_arg, sizeof(act_arg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}

	other_host_num = act_arg.valid_host_count - self_host_found_num;
	connection_per_host = other_host_num;
	/* ホスト辺りのコネクションが最大数を超えている場合はエラー */
	if (connection_per_host > HVR_MAX_CONNECTION) {
		act_arg.rc  = RC_ERROR;
/*P1010118 begin*/
		/* トレース保存 */
		trc_data4.line_num = __LINE__;
		trc_data4.valid_host_count = act_arg.valid_host_count;
		trc_data4.max_host_count = act_arg.max_host_count;
		trc_data4.self_host_found_count = self_host_found_num;
		trc_data4.connection_per_host = connection_per_host;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_ACTIVATE_CONN_COUNT_ERR,
			&trc_data4, sizeof(trc_data4));
/*P1010118 end*/

		/* リターン情報の設定 */
		rc = copy_to_user(uarg, &act_arg, sizeof(act_arg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	
	/* activate実行フラグの設定 */
	/*! 本フラグはlistオペレーションで参照するため、
	 *  deactivateオペレーションを実行してもOFFにしない
	 */
	base->cluster.executed_activate = 1;
	
	/* クラスタ全体のパラメータを設定する */
	/*! 最大、最小の確認はコマンド側で実施する */
	if (act_arg.cluster_activate_timeout != 0) {
		base->cluster.cluster_activate_timeout =
			act_arg.cluster_activate_timeout;
	}
	if (act_arg.cluster_deactivate_timeout != 0) {
		base->cluster.cluster_deactivate_timeout = 
			act_arg.cluster_deactivate_timeout;
	}
	if (act_arg.cluster_reconnect_timeout != 0) {		    /*P1021253*/
		base->cluster.cluster_reconnect_timeout =	    /*P1021253*/
			act_arg.cluster_reconnect_timeout;	    /*P1021253*/
	}							    /*P1021253*/
/*P1021083 begin*/
	if (act_arg.hab_online_tcp_timeout != 0) {
		base->cluster.hab_online_tcp_timeout =
			act_arg.hab_online_tcp_timeout;
	}
/*P1021083 end*/
/*P1021210 begin*/
	if (act_arg.hvr_max_async_copy_ios != 0) {
		base->cluster.hvr_max_async_copy_ios =
			act_arg.hvr_max_async_copy_ios;
	}
/*P1021210 end*/

	/* setalias解析用リストの初期化 */			/*P1020848*/
	INIT_LIST_HEAD(&base->cluster.alias_list_head);		/*P1020848*/

	/* 自ホストのhost構造体を確保する */
	/* fixme:自ホストは暫定的にクラスタ内の0番目のホストとする */
	/* fixme: 自ホストもkmallocで確保するようにしたらここも修正する。 */
	tmp_hosts[0] = host_self;
	/* 自ノード以外のhost構造体を確保する */
	for (i = 0; i < other_host_num; i++) {
		host_tmp = hvr_alloc_host();
		if (host_tmp == NULL) {
			/* それまで確保した構造体をfreeしてエラー */
			hvr_free_hosts();
/*P1010118 begin*/
			trc_data5.line_num = __LINE__;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_MEM_ALLOC_ERR,
				&trc_data5, sizeof(trc_data5));
/*P1010118 end*/
			act_arg.rc  = RC_ENOMEM;
			/* リターン情報の設定 */
			rc = copy_to_user(uarg, 
				&act_arg, sizeof(act_arg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
		tmp_hosts[i + 1] = host_tmp;
	}

	host_idx = 1;
	/* 確保したhostを初期化する */
	for (i = 0; i < act_arg.valid_host_count; i++) { 
		if (act_arg.hosts[i].is_self_host == 1) {
			rc = hvr_init_host(
				tmp_hosts[0],
				act_arg.hosts[i].host_name,
				strlen(act_arg.hosts[i].host_name),
				act_arg.hosts[i].ip_addr,
				act_arg.hosts[i].ha_mon_name,	  /*P1010121*//*P1020690*/
				act_arg.hosts[i].udp_port,	  /*P1010121*/
				act_arg.hosts[i].tcp_srcport,	  /*P1010121*/
				act_arg.hosts[i].tcp_dstport); 	  /*P1010121*/
		} else {
			rc = hvr_init_host(
				tmp_hosts[host_idx],
				act_arg.hosts[i].host_name,
				strlen(act_arg.hosts[i].host_name),
				act_arg.hosts[i].ip_addr,
				act_arg.hosts[i].ha_mon_name,	  /*P1010121*//*P1020690*/
				act_arg.hosts[i].udp_port,	  /*P1010121*/
				act_arg.hosts[i].tcp_srcport,	  /*P1010121*/
				act_arg.hosts[i].tcp_dstport);	  /*P1010121*/
				host_idx++;
		}
		if (rc != 0) {
/*P1010118 begin*/
			trc_data6.line_num = __LINE__;
			strncpy(trc_data6.hostname, act_arg.hosts[i].host_name, HVR_MAX_HOSTNAME);
			trc_data6.hostname_len = strlen(act_arg.hosts[i].host_name);
			strncpy(trc_data6.ip_addr, act_arg.hosts[i].ip_addr, HVR_MAX_IPADDR);
			trc_data6.udp_port = act_arg.hosts[i].udp_port;		/*P1010121*/
			trc_data6.tcp_srcport = act_arg.hosts[i].tcp_srcport;	/*P1010121*/
			trc_data6.tcp_dstport = act_arg.hosts[i].tcp_dstport;	/*P1010121*/
/*P1020768 begin*/
			strncpy(trc_data6.ha_mon_name, act_arg.hosts[i].ha_mon_name, 
				HVR_MAX_HA_MON_NAME);
			trc_data6.ha_mon_name_len = 
				strlen(act_arg.hosts[i].ha_mon_name);
/*P1020768 end*/
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_IOCTL_CLUSTER_ACTIVATE_INIT_HOST_ERR,
				&trc_data6, sizeof(trc_data6));
/*P1010118 end*/
			/* それまで確保した構造体をfreeしてエラー */
			hvr_uninit_host(host_self);
			hvr_free_hosts();

			act_arg.rc  = RC_ERROR;
			/* リターン情報の設定 */
			rc = copy_to_user(uarg, 
				&act_arg, sizeof(act_arg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
	}
	
	/* IPアドレスを元に各ホストの優先順位を設定し、リーダとなるホストを決定する */
	rc = hvr_set_hosts_priolity(tmp_hosts, act_arg.valid_host_count);
	if (rc != 0) {
		/* それまで確保した構造体をfreeしてエラー */
		hvr_uninit_host(host_self);
		hvr_free_hosts();

		act_arg.rc  = RC_ERROR;
		/* リターン情報の設定 */
		rc = copy_to_user(uarg, 
			&act_arg, sizeof(act_arg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}		
	}
	
	/* 自ホストのhvr_connection構造体を確保する */
	/* fixme:自ホスト分は暫定的にクラスタ内の0番目のホストとする */
	/* fixme: 自ホスト分もkmallocで確保するようにしたらここも修正する。 */
	for (i = 0; i < act_arg.valid_host_count; i++) {
		for (j = 0; j < connection_per_host; j++) {
			tmp_conn = hvr_alloc_connection();
			if (tmp_conn == NULL) {
/*P1010118 begin*/
				trc_data5.line_num = __LINE__;
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_MEM_ALLOC_ERR,
					&trc_data5, sizeof(trc_data5));
/*P1010118 end*/
				hvr_free_connections_all();
				hvr_uninit_host(host_self);
				hvr_free_hosts();

				act_arg.rc  = RC_ENOMEM;
				/* リターン情報の設定 */
				rc = copy_to_user(uarg, 
					&act_arg, sizeof(act_arg));
				if (rc != 0) {
					return (-EFAULT);
				} else {
					return (0);
				}
			}
			tmp_conns[i][j] = tmp_conn;
		}
	}

	/* 確保したhvr_connection構造体を設定する */
	for (i = 0; i < act_arg.valid_host_count; i++) {
		conn_idx = 0;
		for (j = 0; j < act_arg.valid_host_count; j++) {
			if (i != j) {
				rc = hvr_init_connection(tmp_conns[i][conn_idx],
					tmp_hosts[i],
					tmp_hosts[j]);
				if (rc != 0) {
/*P1010118 begin*/
					trc_data7.line_num = __LINE__;
					trc_data7.rc = rc;
					trc_data7.conn = tmp_conns[i][conn_idx];
					trc_data7.host_local = tmp_hosts[i];
					trc_data7.host_remote = tmp_hosts[j];
					hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_ACTIVATE_INIT_CONN_ERR,
						&trc_data7, sizeof(trc_data7));
/*P1010118 end*/
					hvr_free_connections_all();
					hvr_uninit_host(host_self);
					hvr_free_hosts();

					act_arg.rc  = RC_ERROR;
					/* リターン情報の設定 */
					rc = copy_to_user(uarg, 
						&act_arg, 
						sizeof(act_arg));
					if (rc != 0) {
						return (-EFAULT);
					} else {
						return (0);
					}
				}
				conn_idx++;
			}
		}
	}
/*P1021317 begin*/
	/* 2026/3/18IR版ではreconnectオペレーションでhost,connect構造体の
	 * 設定が完了したことを前提として動作させているので、
	 * 構造体設定が終わったことをここで覚えておく */
	spin_lock_irqsave(&base->base_lock, save_irq);
	base->activate_setting_done = 1;
	spin_unlock_irqrestore(&base->base_lock, save_irq);
/*P1021317 end*/
	
	/* fixme:ここで判定しているのは遅い。(host_selfを書き換えてしまっているため。) */
	/* 自ホストをkmallocで取るように修正した後はここで問題無くなる */
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
/*P1020936 begin*/
		act_arg.rc  = RC_DSM_ERR;
		/* リターン情報の設定 */
		rc = copy_to_user(uarg, &act_arg, sizeof(act_arg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
/*P1020936 end*/
	}
	if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat
		== HVR_CLST_STAT_READY) {
/*P1010118 begin*/
		trc_data8.line_num = __LINE__;
		trc_data8.clst_stat = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
		trc_data8.rc = RC_CLU_AC_ACTIVATE;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_CLUSTER_STAT_ERR,
			&trc_data8, sizeof(trc_data8));
/*P1010118 end*/
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
		hvr_free_connections_all();
		hvr_uninit_host(host_self);
		hvr_free_hosts();

		act_arg.rc  = RC_CLU_AC_ACTIVATE;
		/* リターン情報の設定 */
		rc = copy_to_user(uarg, 
			&act_arg, sizeof(act_arg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

	spin_lock_irqsave(&base->base_lock, save_irq);
/*P1010118 begin*/
	/* host構造体を上書きする前に
	 * 確保済みのhost構造体の領域を解放する
	 */
	hvr_free_connections_all();
	hvr_free_hosts();
/*P1010118 end*/

	for (i = 0; i < act_arg.valid_host_count; i++) {
		base->cluster.host[i] = tmp_hosts[i];
		for (j = 0; j < connection_per_host; j++) {
			base->cluster.host[i]->connections[j] = tmp_conns[i][j];
			hvr_udp_init_connection(base->cluster.host[i]->connections[j]);
			hvr_tcp_init_connection(base->cluster.host[i]->connections[j]);	/*P1010121*/
		}
	}
	spin_unlock_irqrestore(&base->base_lock, save_irq);

	/* dsm_lock構造体にリーダーのホストを設定する */
	hvr_dsm_set_cluster_leader(&dsm_cluster->cluster_lock);
	for (i = 0; i < HVR_MAX_RPL_DEV; i++) {
		/* onlineになるまではクラスタのリーダー */
		hvr_dsm_set_cluster_leader(&base->dsm_table->dsm_rdev[i].rpl_dev_lock);
	}

	/* activation_waitq (全connetionの確立イベント待ち)の初期化 */
	init_waitqueue_head(&base->cluster.activation_waitq);

/*P1010118 begin*/
/*P1021398 begin*/
	/* UDP受信ワーカーを起動 */
	/* UDP受信ワーカーが停止状態であれば起動する */
	if (base->recv_th.state == HVR_THREAD_STOP) {
		rc = hvr_run_recv_worker(&base->recv_th);
		if (rc != 0) {
			if (rc == -ENOMEM) {				/*P1021473*/
				/* メモリ確保失敗 */			/*P1021473*/
				act_arg.rc  = RC_ENOMEM;		/*P1021473*/
			} else if (rc == -ENOTCONN) {			/*P1021473*/
				/* 通信先と接続失敗 */			/*P1021473*/
				act_arg.rc = RC_CLU_COMM_ECONNECT;	/*P1021473*/
			} else {					/*P1021473*/
				act_arg.rc  = RC_ERROR;			/*P1021473*/
			}
			
			/* リターン情報の設定 */
			rc = copy_to_user(uarg, 
				&act_arg, sizeof(act_arg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
	}

/*P1010118 end*/
	/* TCP接続待ち受けワーカーを起動 */
	if (base->tcp_listener_th.state == HVR_THREAD_STOP) {
		/* TCP listen用ソケットの状態を「接続待機中」へ遷移する */
		rc = hvr_change_state(HVR_TCP_LISTEN,
				HVR_SOCK_STATE_CONNECTING,
				HVR_CHNAGE_STATE_MODE_WAIT,
				HVR_CLUSTER_TYPE_ACTIVATE,
				0,
				0,
				__func__,
				__LINE__);
		if (rc != 0) {
			if (rc == -ENOMEM) {				/*P1021473*/
				/* メモリ確保失敗 */			/*P1021473*/
				act_arg.rc  = RC_ENOMEM;		/*P1021473*/
			} else if (rc == -ENOTCONN) {			/*P1021473*/
				/* 通信先と接続失敗 */			/*P1021473*/
				act_arg.rc = RC_CLU_COMM_ECONNECT;	/*P1021473*/
			} else {					/*P1021473*/
				act_arg.rc  = RC_ERROR;			/*P1021473*/
			}						/*P1021473*/
			/* リターン情報の設定 */
			rc = copy_to_user(uarg, 
				&act_arg, sizeof(act_arg));
			if (rc != 0) {
				return (-EFAULT);
			} else {
				return (0);
			}
		}
	}
/*P1021398 end*/

	/* クラスタ内の全ホストとのクラスタ成立を試みる */
	rc = hvr_cluster_try_establish_all_hosts(&act_arg, 	/*P1021475*/
						 &is_connect);	/*P1021475*/
	
	if (rc != 0) {
/*P1021458 begin*/
/*P1021475 begin*/
		/* 相手ホストと接続できない、
		 *   かつシグナル割り込みで中断していない、		*P1021259*
		 * または相手ホストからの応答がない、
		 * または相手ホストと接続できたがクラスタの状態がStopの場合、
		 * Ready(S)でクラスタを成立する。
		 */
		/*! メモリ不足はReady(S)にしない */			/*P1021540*/
		if ((rc != RC_ENOMEM) &&				/*P1021540*/
		    (((is_connect == 0) &&				/*P1021259*//*P1021540*/
		     (rc != RC_ERESTARTSYS)) ||				/*P1021259*/
		    (rc == RC_TIMEDOUT) ||
		    (rc == RC_CLU_ACT_ALLOW_READY_S))) {		/*P1021540*/
/*P1021475 end*/
/*P1021411 begin*/
			/* クラスタ不成立の結果をトレースに記録する */
/*P1021438 delete*/
			act_arg.rc = RC_CLST_READY_S;			/*P1021436*/
			memset((void *)&trc_data9, 0, sizeof(trc_data9));
			trc_data9.cmd = 0;
			trc_data9.arg_rc = act_arg.rc;
			trc_data9.type = act_arg.type;
			trc_data9.line_num = __LINE__;
			trc_data9.rc = rc;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_CLUSTER_ACTIVATE_RET,
				&trc_data9, sizeof(trc_data9));
			
			/* クラスタ不成立のため、Ready(S)でクラスタを構成する */
			hvr_cluster_ready_single();			/*P1021438*/
/*P1021438 delete*/
/*P1021411 end*/
		} else {
/*P1021475 begin*/
			/* 相手ホストのクラスタの状態はStop以外、
			 * またはリモートホストと接続できたが
			 * タイムアウト以外のエラーが発生した場合、
			 * クラスタは不成立としクラスタの状態は変更せずに終了する。
			 */
			act_arg.rc  = rc;
			memset((void *)&trc_data9, 0, sizeof(trc_data9));
			trc_data9.cmd = 0;
			trc_data9.arg_rc = act_arg.rc;
			trc_data9.type = act_arg.type;
			trc_data9.line_num = __LINE__;
			trc_data9.rc = rc;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_CLUSTER_ACTIVATE_RET,
				&trc_data9, sizeof(trc_data9));
/*P1021475 end*/
		}
/*P1021458 end*/
		/* リターン情報の設定 */
		rc = copy_to_user(uarg, 
			&act_arg, sizeof(act_arg));
		if (rc != 0) {
			return (-EFAULT);
		} else {
			return (0);
		}
	}

	wake_up_interruptible(&base->cluster.activation_waitq);

	/* クラスタ内の全ホストからクラスタ成立されるまで待機する */
	rc = hvr_cluster_wait_for_conn_established_all_host();
	
	/* クラスタ内の全ホストがReadyであればクラスタをreadyにする */
	if (rc == 1) { 
		/* 自分がクラスタのリーダーの場合、仮想共有メモリを更新する */
		if (dsm_cluster->cluster_lock.write_lock_owner ==
			&base->self_host) {
			/* cluster_lock(write) */
			rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
			if (rc != 0) {
/*P1020936 begin*/
				act_arg.rc  = RC_DSM_ERR;
				/* リターン情報の設定 */
				rc = copy_to_user(uarg, &act_arg, sizeof(act_arg));
				if (rc != 0) {
					return (-EFAULT);
				} else {
					return (0);
				}
/*P1020936 end*/
			}
/*P1020801 begin*/
			/* グローバル面をローカル面にコピーする */
			memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
				&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
				sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
			/* 自身のローカル面を更新する */
			dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].clst_stat =
					HVR_CLST_STAT_READY;
			for (i = 0; i < HVR_MAX_CONNECTION; i++) {
				if (host_self->connections[i] != NULL) {
					strncpy(dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].cluster_host_dsm[i].host_name,
						host_self->connections[i]->hostname,
						HVR_MAX_HOSTNAME);
					dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].cluster_host_dsm[i].peer_add =
						host_self->connections[i]->peer_addr;
					dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].cluster_host_dsm[i].stat =
						host_self->connections[i]->stat;
				}
			}
		
			/* updateする */
			dsm_cluster->seqno++;
			rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
			if (rc != 0) {
				hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
/*P1020936 begin*/
				act_arg.rc  = RC_DSM_ERR;
				/* リターン情報の設定 */
				rc = copy_to_user(uarg, &act_arg, sizeof(act_arg));
				if (rc != 0) {
					return (-EFAULT);
				} else {
					return (0);
				}
/*P1020936 end*/
			}
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		}
	}
	else {
		/* 接続確認できずタイムアウトまたはシグナル中断*/
/*P1021464 begin*/
		/* rcが0の場合、タイムアウトのため、Ready(S)で起動する*/
		if (rc == 0) {
			act_arg.rc = RC_CLST_READY_S;
			memset((void *)&trc_data9, 0, sizeof(trc_data9));
			trc_data9.cmd = 0;
			trc_data9.arg_rc = act_arg.rc;
			trc_data9.type = act_arg.type;
			trc_data9.line_num = __LINE__;
			trc_data9.rc = rc;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_IOCTL_CLUSTER_ACTIVATE_RET,
				&trc_data9, sizeof(trc_data9));
			
			/* クラスタ不成立のため、Ready(S)でクラスタを構成する */
			hvr_cluster_ready_single();
		} else {
			/* 接続確認できずシグナル中断*/
			act_arg.rc = RC_EINTR;
		}
/*P1021464 end*/
	}
	
	/* リターン情報の設定 */
	rc = copy_to_user(uarg, 
		&act_arg, sizeof(act_arg));
	if (rc != 0) {
		return (-EFAULT);
	}
/*P1010118 begin*/
	memset((void *)&trc_data9, 0, sizeof(trc_data9));
	trc_data9.cmd      = 0;
	trc_data9.arg_rc   = act_arg.rc;
	trc_data9.type     = act_arg.type;
	trc_data9.line_num = __LINE__;
	trc_data9.rc       = 0;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_ACTIVATE_RET,
		&trc_data9, sizeof(trc_data9));
/*P1010118 end*/

	return (0);
}
/*P1021258 begin*/
/*# ****************************************************************************
activate実行中の状態を設定する(cluster_activatingフラグをONにする)

返り値
 0: 成功
 0以外: 失敗

ロック
 必須条件:      無し
 確保解放:      base_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
 hvr_ioctl_cluster_activate()の前後でcluster_activatingフラグを操作する
*******************************************************************************/
void hvr_cluster_set_activating(void)						/*P1021494*/
{	
	unsigned long save_irq;			/* IRQ */
	struct hvr_base *base;			/* base構造体 */


	base = hvr_get_hvr_base();

	/* activate実行フラグをONにする */
	spin_lock_irqsave(&base->base_lock, save_irq);
	base->cluster_activating = 1;
	spin_unlock_irqrestore(&base->base_lock, save_irq);	
}

/*# ****************************************************************************
activate実行中の状態を解除する(cluster_activatingフラグをOFFにする)
	
返り値
 0: 成功
 0以外: 失敗

ロック
 必須条件:      無し
 確保解放:      base_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
 hvr_ioctl_cluster_activate()の前後でcluster_activatingフラグを操作する
*******************************************************************************/
void hvr_cluster_unset_activating(void)						/*P1021494*/
{
	unsigned long save_irq;			/* IRQ */
	struct hvr_base *base;			/* base構造体 */


	base = hvr_get_hvr_base();

	/* activate実行フラグをOFFにする */
	spin_lock_irqsave(&base->base_lock, save_irq);
	base->cluster_activating = 0;
	spin_unlock_irqrestore(&base->base_lock, save_irq);
}
/*P1021258 end*/
/*P1010118 begin*/
/*# ****************************************************************************
クラスタのstatus関数

返り値
 0: 成功
 0以外: 失敗

ロック
 必須条件:      無し
 確保解放:      base_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
********************************************************************************/
int hvr_cluster_status(
	struct hvr_clu_status_arg *karg)	/* i  : ioctlの引数(カーネル空間) */
{
	int rc;					/*! 呼び出した関数の戻り値 */
	int i;					/*! ループ用カウンタ */
	int j;					/*! ループ用カウンタ */
	int host_num;				/*! クラスタを構成するホスト数 */
	unsigned long save_irq;			/*! IRQ */
	struct hvr_base		*base;		/*! base構造体 */
	struct hvr_connection	*conn;		/*! connection構造体 */
	struct hvr_host		*host;		/*! host構造体 */
	struct hvr_dsm_cluster	*dsm_cluster;


	rc = 0;
	save_irq = 0;
	
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, save_irq);
	dsm_cluster = &base->dsm_table->dsm_cluster;
	spin_unlock_irqrestore(&base->base_lock, save_irq);
	
	/*ここでトレース記録*/
	
	/* cluster_lock(read) */
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		return (RC_DSM_ERR);		/*P1020936*/
	}
	
	/* クラスタの状態を取得する */
	karg->clst_stat = dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;
	
	/* クラスタが停止状態であれば情報を取得せず終了する */
	if ((dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat == HVR_CLST_STAT_STOP) ||
	    (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat == HVR_CLST_STAT_NONE)) {
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
		karg->rc = RC_SUCCESS;
		karg->host_num = 0;
		return (0);
	}
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);

	/* クラスタを構成するホスト数を取得する */
	spin_lock_irqsave(&base->base_lock, save_irq);
	host_num = 0;
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		if (base->cluster.host[i] != NULL) {
			host_num = host_num + 1;
		}
	}
	karg->host_num = host_num;
	
	/* ホスト間の接続状態を取得する */
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		host = base->cluster.host[i];
		if (host == NULL) {
			continue;
		}
		
		/* 接続情報を取得する */
		for (j = 0; j < HVR_MAX_CONNECTION; j++) {
			conn = host->connections[j];
			if (conn == NULL) {
				continue;
			}
			if (conn->l_host == NULL) {
				continue;
			}
			if (conn->r_host == NULL) {
				continue;
			}
			/* 接続元ホスト名を取得する */
			strncpy(karg->hostinfo[i].host_from,
				conn->l_host->hostname,
				HVR_MAX_HOSTNAME);
			
			/* 接続先ホスト名を取得する */
			strncpy(karg->hostinfo[i].host[j].host_to,
				conn->r_host->hostname,
				HVR_MAX_HOSTNAME);
			
			/* 接続間情報を取得する */
			karg->hostinfo[i].host[j].stat = conn->stat;
		}
	}
	spin_unlock_irqrestore(&base->base_lock, save_irq);

	return (0);
}
/*# ****************************************************************************
HVRクラスタ用ioctl関数のHVR_CTL_IOCTL_CMD_CLUSTER_STATUSコマンド処理

返り値
 0	正常終了
 -EFAULT	ioctl引数のコピー失敗

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること
*******************************************************************************/
int hvr_ioctl_cluster_status(
	void __user * arg) 	/* i/o  : ioctlへの引数	*/
{
	int	retcode;	/*! 本関数のリターンコード */
	int	line_num;	/*! エラー発生行 */
	int	rc;		/*! 本関数内から呼び出す関数の戻り値 */
	struct hvr_clu_status_arg	inarg;
				/*! ioctl関数引数格納領域 */

	struct hvr_t_ioctl_cluster_status_enter	trc_data1;
	struct hvr_t_ioctl_cluster_cpy_err	trc_data2;
	struct hvr_t_ioctl_cluster_type_err	trc_data3;
	struct hvr_t_ioctl_cluster_status_ret	trc_data4;

	retcode   = 0;
	line_num  = 0;

	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_STATUS_ENTER,
		&trc_data1, sizeof(trc_data1));

	/* ユーザ空間内の引数をカーネル空間にコピーする */
	rc = copy_from_user(&inarg, arg, sizeof(inarg));
	if (rc != 0) {
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_CPY_ERR,
			&trc_data2, sizeof(trc_data2));
		return (-EFAULT);
	}

	inarg.detail_errcode = 0;
	inarg.rc = 0;

	/*引数チェック*/
	switch (inarg.type) {
	case TYPE_CLU_STATUS:
		rc = hvr_cluster_status(&inarg);
		inarg.rc = rc;
		break;
	default:
		inarg.rc = RC_INVALID_TYPE;

		/* トレース保存 */
		trc_data3.line_num = __LINE__;
		trc_data3.rc = RC_INVALID_TYPE;
		trc_data3.type = inarg.type;
		trc_data3.vol_num = 0;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_TYPE_ERR,
			&trc_data3, sizeof(trc_data3));

		/* リターン情報の設定 */
		goto err_ucopy;
		break;
	}
	
	/* リターン情報の設定 */
	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_CPY_ERR,
			&trc_data2, sizeof(trc_data2));
		return (-EFAULT);
	}

	/* 正常終了時の独自トレースを出力する */
	memset((void *)&trc_data4, 0, sizeof(trc_data4));
	trc_data4.cmd      = 0;
	trc_data4.arg_rc   = inarg.rc;
	trc_data4.type     = inarg.type;
	trc_data4.line_num = line_num;
	trc_data4.rc       = 0;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_STATUS_RET,
		&trc_data4, sizeof(trc_data4));

	return (0);

err_ucopy:
	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
		return (-EFAULT);
	}
	return (0);
}
/*# ********************************************************************
クラスタのdeactivate関数

返り値
 0: 成功
 0以外: 失敗

ロック
 必須条件:      無し
 確保解放:      hvr_dev_reg,base_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/
int hvr_cluster_deactivate(
	struct hvr_clu_deactivate_arg *karg)
					/* i  : ioctlの引数(カーネル空間) */
{
	int rc;				/*! 呼び出した関数の戻り値 */
	int i;				/*! ループ用カウンタ */
	unsigned long save_irq;		/*! IRQ */
	struct hvr_rpl_device *hrdev;	/*! 擬似デバイス検索用 */
	struct hvr_base *base;		/*! base構造体 */
	struct hvr_dsm_cluster	*dsm_cluster;


	rc = 0;
	save_irq = 0;
	hrdev = NULL;
	base = hvr_get_hvr_base();

	/*ここでトレース記録*/

	/* 構成するクラスタ上で擬似デバイスが1つでも
	 * 構成されている場合、終了する
	 */
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), save_irq);
	for (i = 0; i < HVR_MAX_RPL_DEV; i++) {
		hrdev = hvr_dev_reg.hvr_rdev_regs[i];
		if (hrdev != NULL) {
			karg->rc = RC_EXIST;
			spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), save_irq);
			return (0);
		}
	}
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), save_irq);

	/* cluster_lock(read) */
	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		return (RC_DSM_ERR);		/*P1020936*/
	}
	/* クラスタの状態がStopであれば、何もせずに終了する */
	if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat == HVR_CLST_STAT_STOP) {
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		return (0);
	}
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
		&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
	/* クラスタの状態をStopにする。 */
	dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].clst_stat  = HVR_CLST_STAT_STOP;
	dsm_cluster->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		return (RC_DSM_ERR);		/*P1020936*/
	}
	hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);


	/* 受信ワーカーを停止 */
//	hvr_stop_recv_worker(&base->recv_th);

	/* 不要になった領域を解放する。 */
//	hvr_free_connections_all();
//	hvr_uninit_host(host_self);
//	hvr_free_hosts();

	return (0);
}

/*# ****************************************************************************
HVRクラスタ用ioctl関数のHVR_CTL_IOCTL_CMD_CLUSTER_DEACTIVATEコマンド処理

返り値
 0	正常終了
 -EFAULT	ioctl引数のコピー失敗

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること
*******************************************************************************/
int hvr_ioctl_cluster_deactivate(
	void __user * arg) 	/* i/o  : ioctlへの引数	*/
{
	int	retcode;	/*! 本関数のリターンコード */
	int	line_num;	/*! エラー発生行 */
	int	rc;		/*! 本関数内から呼び出す関数の戻り値 */
	struct hvr_clu_deactivate_arg	inarg;
				/*! ioctl関数引数格納領域 */

	struct hvr_t_ioctl_cluster_deactivate_enter	trc_data1;
	struct hvr_t_ioctl_cluster_cpy_err		trc_data2;
	struct hvr_t_ioctl_cluster_type_err		trc_data3;
	struct hvr_t_ioctl_cluster_deactivate_ret	trc_data4;

	retcode   = 0;
	line_num  = 0;

	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_DEACTIVATE_ENTER,
		&trc_data1, sizeof(trc_data1));

	/* ユーザ空間内の引数をカーネル空間にコピーする */
	rc = copy_from_user(&inarg, arg, sizeof(inarg));
	if (rc != 0) {
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_CPY_ERR,
			&trc_data2, sizeof(trc_data2));
		return (-EFAULT);
	}

	inarg.detail_errcode = 0;
	inarg.rc = 0;

	/*引数チェック*/
	switch (inarg.type) {
	case TYPE_DEACTIVATE:
		rc = hvr_cluster_deactivate(&inarg);
		inarg.rc = rc;
		break;
	default:
		inarg.rc = RC_INVALID_TYPE;
		
		/* トレース保存 */
		trc_data3.line_num = __LINE__;
		trc_data3.rc = RC_INVALID_TYPE;
		trc_data3.type = inarg.type;
		trc_data3.vol_num = 0;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_TYPE_ERR,
			&trc_data3, sizeof(trc_data3));

		/* リターン情報の設定 */
		goto err_ucopy;
		break;
	}
	
	/* リターン情報の設定 */
	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_CPY_ERR,
			&trc_data2, sizeof(trc_data2));
		return (-EFAULT);
	}

	/* 正常終了時の独自トレースを出力する */
	memset((void *)&trc_data4, 0, sizeof(trc_data4));
	trc_data4.cmd      = 0;
	trc_data4.arg_rc   = inarg.rc;
	trc_data4.type     = inarg.type;
	trc_data4.line_num = line_num;
	trc_data4.rc       = 0;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_DEACTIVATE_RET,
		&trc_data4, sizeof(trc_data4));

	return (0);

err_ucopy:
	/* エラー時のリターン情報の設定 */
	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
		return (-EFAULT);
	}
	return (0);
}
/*P1021203 begin*/
/*# ********************************************************************
TCP送信ソケットの再接続をする
返り値
 0: 成功
 0以外: 失敗

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/
int hvr_tcp_send_reconnect(
	struct hvr_clu_reconnect_arg *karg)
{
	int rc;
	struct hvr_base *base;				/* base構造体 *//*P1021262*/
	
	struct hvr_t_cluster_tcp_send_reconnect_err	trc_data1;	/*P1021262*/
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));		/*P1021262*/
	
	rc = 0;								/*P1021262*/
	base = hvr_get_hvr_base();					/*P1021262*/
	
/*P1021398 begin*/
	/* TCP送信用ソケットの状態が「接続待機中」または「通信中」の場合、
	 *「初期状態」に遷移する
	 */
	rc = hvr_change_state(HVR_TCP_OUT,
			HVR_SOCK_STATE_INIT,
			HVR_CHNAGE_STATE_MODE_WAIT,
			HVR_CLUSTER_TYPE_RECONNECT,
			0,
			0,
			__func__,
			__LINE__);
/*P1021398 end*/
	if (rc != 0) {
		/*失敗した場合は状態元に戻して
		  エラー終了 */
		/* トレース出力 */					/*P1021262*/
		trc_data1.label = 10;					/*P1021262*/
		trc_data1.line_num = __LINE__;				/*P1021262*/
		trc_data1.tcp_send_state =				/*P1021262*/
			base->tcp_send_state;				/*P1021262*/
		trc_data1.rc = rc;					/*P1021262*/
		hvr_global_trc(HVR_TRC_MAIN, 				/*P1021262*/
			HVR_T_CLUSTER_TCP_SEND_RECONNECT_ERR,		/*P1021262*/
			&trc_data1, sizeof(trc_data1));			/*P1021262*/
		return(RC_CLU_RE_RECONERR);
	}

/*P1021420 delete*/
	/* TCP送信用ソケットの状態を「初期状態」から「接続待機中」へ遷移する
	 */
/*P1021398 begin*/
	rc = hvr_change_state(HVR_TCP_OUT,
			HVR_SOCK_STATE_CONNECTING,
			HVR_CHNAGE_STATE_MODE_WAIT,
			HVR_CLUSTER_TYPE_RECONNECT,
			0,
			0,
			__func__,
			__LINE__);
/*P1021398 end*/
	if (rc != 0) {
		/*失敗した場合は状態元に戻して
		  エラー終了 */
		/* トレース出力 */					/*P1021262*/
		trc_data1.label = 20;					/*P1021262*/
		trc_data1.line_num = __LINE__;				/*P1021262*/
		trc_data1.tcp_send_state =				/*P1021262*/
			base->tcp_send_state;				/*P1021262*/
		trc_data1.rc = rc;					/*P1021262*/
		hvr_global_trc(HVR_TRC_MAIN, 				/*P1021262*/
			HVR_T_CLUSTER_TCP_SEND_RECONNECT_ERR,		/*P1021262*/
			&trc_data1, sizeof(trc_data1));			/*P1021262*/
		return(rc);						/*P1021449*/
	}

/*P1021398 begin*/
	/* TCP 送信用ソケットの状態を「接続待機中」から「通信中」に遷移する */
	rc = hvr_change_state(HVR_TCP_OUT,
			HVR_SOCK_STATE_CONNECTED,
			HVR_CHNAGE_STATE_MODE_WAIT,
			HVR_CLUSTER_TYPE_RECONNECT,
			0,
			0,
			__func__,
			__LINE__);
	if (rc != 0) {
		/*失敗した場合はエラー終了 */
		/* トレース出力 */
		trc_data1.label = 30;
		trc_data1.line_num = __LINE__;
		trc_data1.tcp_send_state =
			base->tcp_send_state;
		trc_data1.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_CLUSTER_TCP_SEND_RECONNECT_ERR,
			&trc_data1, sizeof(trc_data1));
		return(RC_CLU_RE_RECONERR);
	}
/*P1021398 end*/

	return(0);
}
/*P1021420 delete*/

/*# ********************************************************************
TCP送信、受信が正常かチェックして通信不可の場合は切断してから
再接続をする。
返り値
 0: 成功
 0以外: 失敗

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/
int hvr_cluster_tcp_reconnect(
	struct hvr_clu_reconnect_arg *karg)
{

	int		rc;
	unsigned long 	irq;				/*P1021312*/
	struct hvr_base *base;		/*! base構造体 */
	struct hvr_host		*host;
	struct hvr_t_tcp_reconnect_check_err	trc_data1;
	long ret;					/*P1021261*/
	
	rc = 0;
	ret = 1;					/*P1021261*/
	base = hvr_get_hvr_base();
	
/*P1021261 begin*/
	/* 自身が-m指定のホストの場合 */
	host = hvr_get_host_by_hostname(karg->host_name);
	if (hvr_host_is_self(host) == 1) {
		/* 送信ソケットの状態が「通信中」の場合は
		   送信を試みる */
		mutex_lock(&base->sock_state_mutex);		/*P1021398*/
		if (base->tcp_send_state == HVR_SOCK_STATE_CONNECTED) {
			mutex_unlock(&base->sock_state_mutex);	/*P1021398*/
			rc = hvr_tcp_send_check(karg);
			if (rc != 0 ) {
				rc = hvr_tcp_send_reconnect(karg);
				if (rc != 0 ) {
					trc_data1.label = 100;
					trc_data1.line_num = __LINE__;
					trc_data1.rc = rc;
					hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_TCP_RECONNECT_CHECK_ERR,
						&trc_data1, sizeof(trc_data1));
					return(rc);				/*P1021449*/
				}
				/* 再度送信 */
				spin_lock_irqsave(&base->base_lock, irq);	/*P1021312*/
				base->reconnecting_flag = HVR_RECONNECT_RECHECK;
				spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021312*/
				rc = hvr_tcp_send_check(karg);
				spin_lock_irqsave(&base->base_lock, irq);	/*P1021312*/
				base->reconnecting_flag = HVR_RECONNECTING;
				spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021312*/
				if (rc != 0 ) {
					trc_data1.label = 110;
					trc_data1.line_num = __LINE__;
					trc_data1.rc = rc;
					hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_TCP_RECONNECT_CHECK_ERR,
						&trc_data1, sizeof(trc_data1));
					return(rc);	/*P1021473*/
				}
			}
		} else {
			mutex_unlock(&base->sock_state_mutex);	/*P1021398*/
			/* 送信ソケットの状態が「通信中」ではない場合は
			  再作成する */
			rc = hvr_tcp_send_reconnect(karg);
			if (rc != 0 ) {
				trc_data1.label = 120;
				trc_data1.line_num = __LINE__;
				trc_data1.rc = rc;
				hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_TCP_RECONNECT_CHECK_ERR,
					&trc_data1, sizeof(trc_data1));
				return(rc);				/*P1021449*/
			}
			/* 再度送信 */
			spin_lock_irqsave(&base->base_lock, irq);	/*P1021312*/
			base->reconnecting_flag = HVR_RECONNECT_RECHECK;
			spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021312*/
			rc = hvr_tcp_send_check(karg);
			spin_lock_irqsave(&base->base_lock, irq);	/*P1021312*/
			base->reconnecting_flag = HVR_RECONNECTING;
			spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021312*/
			if (rc != 0 ) {
				trc_data1.label = 130;
				trc_data1.line_num = __LINE__;
				trc_data1.rc = rc;
				hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_TCP_RECONNECT_CHECK_ERR,
					&trc_data1, sizeof(trc_data1));
				return(rc);	/*P1021473*/
			}
		}
		
		/* 受信ソケットの状態が「通信中」の場合は
		   相手ホストからの通信チェックが送信されるのを待つ */
		mutex_lock(&base->sock_state_mutex);		/*P1021398*/
		if (base->tcp_recv_state == HVR_SOCK_STATE_CONNECTED) {
			mutex_unlock(&base->sock_state_mutex);	/*P1021398*/
			/* 受信を待つ */
			rc = hvr_tcp_try_recv_wait();
			if (rc == 0) {
				/* 通信正常 */
			} else if (rc == -ERESTARTSYS) {
				/* シグナルにより待機を中断された場合は
					   reconnectオペレーションを終了する */
				trc_data1.label = 140;
				trc_data1.line_num = __LINE__;
				trc_data1.rc = rc;
				hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_TCP_RECONNECT_CHECK_ERR,
					&trc_data1, sizeof(trc_data1));
					return(rc);			/*P1021449*/
			} else {
				/* 受信できなかったので、相手ホストから
				   connectが来て新しい受信ソケットが
				   生成されるのを待つ */
				ret = wait_event_interruptible_timeout(	/*P1021319*/
					base->cluster.renew_recv_evt,
					1,
					hvr_cluster_reconnect_remaining_jiffies(&base->cluster)); /*P1021319*/
				if (ret == 0 ) {
					trc_data1.label = 150;
					trc_data1.line_num = __LINE__;
					trc_data1.rc = rc;
					hvr_global_trc(HVR_TRC_MAIN, 
							HVR_T_TCP_RECONNECT_CHECK_ERR,
						&trc_data1, sizeof(trc_data1));
					ret = -ETIMEDOUT;		/*P1021449*/
					return(ret);			/*P1021449*/
/*P1021319 begin*/
				} else if (ret == -ERESTARTSYS) {
					trc_data1.label = 170;
					trc_data1.line_num = __LINE__;
					trc_data1.rc = ret;
					hvr_global_trc(HVR_TRC_MAIN, 
							HVR_T_TCP_RECONNECT_CHECK_ERR,
						&trc_data1, sizeof(trc_data1));
					return(ret);			/*P1021449*/
/*P1021319 end*/
				}
				/* 再度受信を待つ */
				rc = hvr_tcp_try_recv_wait();
				if (rc != 0) {
					trc_data1.label = 160;
						trc_data1.line_num = __LINE__;
					trc_data1.rc = rc;
					hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_TCP_RECONNECT_CHECK_ERR,
							&trc_data1, sizeof(trc_data1));
					return(rc);			/*P1021449*/
				}
			}
		} else {
			mutex_unlock(&base->sock_state_mutex);	/*P1021398*/
			/* 受信できなかったので、相手ホストから
			   connectが来て新しい受信ソケットが
			   生成されるのを待つ */
			ret = wait_event_interruptible_timeout(	    /*P1021319*/
				base->cluster.renew_recv_evt,
				1,
				hvr_cluster_reconnect_remaining_jiffies(&base->cluster)); /*P1021319*/
			if (ret == 0 || ret == -ERESTARTSYS) {	    /*P1021319*/
				trc_data1.label = 170;
				trc_data1.line_num = __LINE__;
				trc_data1.rc = ret;		    /*P1021319*/
				hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_TCP_RECONNECT_CHECK_ERR,
					&trc_data1, sizeof(trc_data1));
				if (ret == 0) {				/*P1021449*/
					ret = -ETIMEDOUT;		/*P1021449*/
				}					/*P1021449*/
				return(ret);				/*P1021449*/
			}
			/* 再度受信を待つ */
			rc = hvr_tcp_try_recv_wait();
			if (rc != 0) {
				trc_data1.label = 180;
				trc_data1.line_num = __LINE__;
				trc_data1.rc = rc;
				hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_TCP_RECONNECT_CHECK_ERR,
					&trc_data1, sizeof(trc_data1));
				return(rc);				/*P1021449*/
			}
		}
		
	} else {
		/* -m指定のホストではない場合 */
		/* 受信ソケットの状態が「通信中」の場合は
		   相手ホストからの通信チェックが送信されるのを待つ */
		mutex_lock(&base->sock_state_mutex);		/*P1021398*/
		if (base->tcp_recv_state == HVR_SOCK_STATE_CONNECTED) {
			mutex_unlock(&base->sock_state_mutex);	/*P1021398*/
			/* 受信を待つ */
			rc = hvr_tcp_try_recv_wait();
			if (rc == 0) {
				/* 通信正常 */
			} else if (rc == -ERESTARTSYS) {
				trc_data1.label = 190;
				trc_data1.line_num = __LINE__;
					trc_data1.rc = rc;
				hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_TCP_RECONNECT_CHECK_ERR,
					&trc_data1, sizeof(trc_data1));
				return(rc);				/*P1021449*/
			} else {
				/* 受信できなかったので、相手ホストから
				   connectが来て新しい受信ソケットが
				   生成されるのを待つ */
				ret = wait_event_interruptible_timeout(	/*P1021319*/
					base->cluster.renew_recv_evt,
					1,
					hvr_cluster_reconnect_remaining_jiffies(&base->cluster));	/*P1021319*/
				if (ret == 0 || ret == -ERESTARTSYS) { /*P1021319*/
					trc_data1.label = 200;
					trc_data1.line_num = __LINE__;
					trc_data1.rc = ret;	    /*P1021319*/
					hvr_global_trc(HVR_TRC_MAIN, 
							HVR_T_TCP_RECONNECT_CHECK_ERR,
						&trc_data1, sizeof(trc_data1));
					if (ret == 0) {			/*P1021449*/
						ret = -ETIMEDOUT;	/*P1021449*/
					}				/*P1021449*/
					return(ret);			/*P1021449*/
				}
				/* 再度受信を待つ */
				rc = hvr_tcp_try_recv_wait();
				if (rc != 0) {
					trc_data1.label = 210;
					trc_data1.line_num = __LINE__;
					trc_data1.rc = rc;
					hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_TCP_RECONNECT_CHECK_ERR,
						&trc_data1, sizeof(trc_data1));
					return(rc);			/*P1021449*/
				}
			}
		} else {
			mutex_unlock(&base->sock_state_mutex);	/*P1021398*/
			/* 相手ホストからconnectが来て新しい受信ソケットが
			   生成されるのを待つ */
			ret = wait_event_interruptible_timeout(	    /*P1021319*/
				base->cluster.renew_recv_evt,
				1,
				hvr_cluster_reconnect_remaining_jiffies(&base->cluster)); /*P1021319*/
			if (ret == 0 || ret == -ERESTARTSYS) {	    /*P1021319*/
				trc_data1.label = 220;
				trc_data1.line_num = __LINE__;
				trc_data1.rc = ret;		    /*P1021319*/
				hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_TCP_RECONNECT_CHECK_ERR,
					&trc_data1, sizeof(trc_data1));
				if (ret == 0) {				/*P1021449*/
					ret = -ETIMEDOUT;		/*P1021449*/
				}					/*P1021449*/
				return(ret);				/*P1021449*/
			}
			/* 再度受信を待つ */
			rc = hvr_tcp_try_recv_wait();
			if (rc != 0) {
				trc_data1.label = 230;
				trc_data1.line_num = __LINE__;
				trc_data1.rc = rc;
				hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_TCP_RECONNECT_CHECK_ERR,
					&trc_data1, sizeof(trc_data1));
				return(rc);				/*P1021449*/
			}
		}
		
		/* 送信ソケットの状態が「通信中」の場合は
		   送信を試みる */
		mutex_lock(&base->sock_state_mutex);		/*P1021398*/
		if (base->tcp_send_state == HVR_SOCK_STATE_CONNECTED) {
			mutex_unlock(&base->sock_state_mutex);	/*P1021398*/
			rc = hvr_tcp_send_check(karg);
			if (rc != 0 ) {
				rc = hvr_tcp_send_reconnect(karg);
				if (rc != 0 ) {
					trc_data1.label = 240;
					trc_data1.line_num = __LINE__;
					trc_data1.rc = rc;
					hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_TCP_RECONNECT_CHECK_ERR,
						&trc_data1, sizeof(trc_data1));
					return(rc);				/*P1021449*/
				}
				/* 再度送信 */
				spin_lock_irqsave(&base->base_lock, irq);	/*P1021312*/
				base->reconnecting_flag = HVR_RECONNECT_RECHECK;
				spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021312*/
				rc = hvr_tcp_send_check(karg);
				spin_lock_irqsave(&base->base_lock, irq);	/*P1021312*/
				base->reconnecting_flag = HVR_RECONNECTING;
				spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021312*/
				if (rc != 0 ) {
					trc_data1.label = 250;
					trc_data1.line_num = __LINE__;
					trc_data1.rc = rc;
					hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_TCP_RECONNECT_CHECK_ERR,
						&trc_data1, sizeof(trc_data1));
					return(rc);	/*P1021473*/
				}
			}
		} else {
			mutex_unlock(&base->sock_state_mutex);	/*P1021398*/
			/* 送信ソケットの状態が「通信中」ではない場合は
			  再作成する */
			rc = hvr_tcp_send_reconnect(karg);
			if (rc != 0 ) {
				trc_data1.label = 260;
				trc_data1.line_num = __LINE__;
				trc_data1.rc = rc;
				hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_TCP_RECONNECT_CHECK_ERR,
					&trc_data1, sizeof(trc_data1));
				return(rc);				/*P1021449*/
			}
			/* 再度送信 */
			spin_lock_irqsave(&base->base_lock, irq);	/*P1021312*/
			base->reconnecting_flag = HVR_RECONNECT_RECHECK;
			spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021312*/
			rc = hvr_tcp_send_check(karg);
			spin_lock_irqsave(&base->base_lock, irq);	/*P1021312*/
			base->reconnecting_flag = HVR_RECONNECTING;
			spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021312*/
			if (rc != 0 ) {
				trc_data1.label = 270;
				trc_data1.line_num = __LINE__;
				trc_data1.rc = rc;
				hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_TCP_RECONNECT_CHECK_ERR,
					&trc_data1, sizeof(trc_data1));
				return(rc);	/*P1021473*/
			}
		}
	}
/*P1021261 end*/
	
	return(rc);
}


/*# ********************************************************************
クラスタのreconnect関数

返り値
 0: 成功
 0以外: 失敗

ロック
 必須条件:      無し
 確保解放:      base_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/
int hvr_cluster_reconnect(
	struct hvr_clu_reconnect_arg *karg)
					/* i  : ioctlの引数(カーネル空間) */
{
	int		rc;
	int		i;					/*P1021557*/
/*P1021475 delete*/
	unsigned long	irq;
	struct hvr_base *base;		/*! base構造体 */
	struct hvr_host *host;
	struct hvr_connection *conn;				/*P1021557*/
	struct hvr_dsm_cluster	*dsm_cluster;

/*P1021262 begin*/
	struct hvr_t_ioctl_cluster_activating_err		trc_data1;
	struct hvr_t_cluster_host_conn_init_err			trc_data2;
	struct hvr_t_cluster_udp_to_init_ret			trc_data3;
	struct hvr_t_cluster_udp_queue_clear_err		trc_data4;
	struct hvr_t_cluster_udp_to_connected_err		trc_data5;
	struct hvr_t_cluster_tcp_listen_to_disconnected_err	trc_data6;
	struct hvr_t_cluster_tcp_listen_to_connected_err	trc_data7;
	struct hvr_t_cluster_tcp_connect_check_err		trc_data8;
	struct hvr_t_cluster_set_conn_state_ready_err		trc_data9;
	struct hvr_t_ioctl_cluster_no_host_err			trc_data10; /*P1021304*/
	struct hvr_t_ioctl_repli_cluster_stat_err		trc_data11;	/* クラスタ状態エラー用トレース *//*P1021427*/
	struct hvr_t_cluster_reconnect_dsm_err			trc_data12;	/* DSM関数エラー時用 *//*P1021461*//*P1021516*/
	
	rc = 0;
	karg->dsm_recovery_err = 0;				/*P1021516*/
/*P1021475 delete*/
	
	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	memset((void *)&trc_data3, 0, sizeof(trc_data3));
	memset((void *)&trc_data4, 0, sizeof(trc_data4));
	memset((void *)&trc_data5, 0, sizeof(trc_data5));
	memset((void *)&trc_data6, 0, sizeof(trc_data6));
	memset((void *)&trc_data7, 0, sizeof(trc_data7));
	memset((void *)&trc_data8, 0, sizeof(trc_data8));
	memset((void *)&trc_data9, 0, sizeof(trc_data9));
	memset((void *)&trc_data10, 0, sizeof(trc_data10));	 /*P1021304*/
	memset((void *)&trc_data11, 0, sizeof(trc_data11));	/*P1021427*/
	memset((void *)&trc_data12, 0, sizeof(trc_data12));	/*P1021461*/
/*P1021262 end*/
	
/*P1021557 begin*/
	/* reconnect実行フラグをonにする前にtcp_try_waitを再初期化 */
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		conn = base->self_host.connections[i];
		if ((conn != NULL) &&
		    (strncmp(conn->r_host->hostname, 
			     base->self_host.hostname,
			     HVR_MAX_HOSTNAME) != 0)) {
			reinit_completion(&conn->tcp_try_wait);
			break;
		}
	}
/*P1021557 end*/

	spin_lock_irqsave(&base->base_lock, irq);		/*P1021312*/
	base->reconnecting_flag = HVR_RECONNECTING;		/*P1021269*/
	spin_unlock_irqrestore(&base->base_lock, irq);		/*P1021312*/
/*P1021258 begin*/
	/* activate実行フラグがonならエラー終了する。*/
	if(base->cluster_activating == 1) {
		karg->rc = RC_CLU_RE_ACTIVATING;
		trc_data1.line_num = __LINE__;			/*P1021262*/
		trc_data1.rc = karg->rc;			/*P1021262*//*P1021396*/
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_IOCTL_CLUSTER_ACTIVATING_ERR,
			&trc_data1, sizeof(trc_data1));		/*P1021262*/
		spin_lock_irqsave(&base->base_lock, irq);	/*P1021312*/
		base->reconnecting_flag = HVR_RECCONECT_IDLE;	/*P1021269*/
		spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021312*/
		return(RC_CLU_RE_ACTIVATING);
	}
/*P1021258 end*/
/*P1021317 begin*/
	/* 2026/3/18IR版ではactivateオペレーションでhost,connect構造体の
	 * 設定が完了していない場合はエラーにする */
	spin_lock_irqsave(&base->base_lock, irq);
	if (base->activate_setting_done != 1) {
		base->reconnecting_flag = HVR_RECCONECT_IDLE;
		spin_unlock_irqrestore(&base->base_lock, irq);
		trc_data1.line_num = __LINE__;
		trc_data1.rc = RC_CLU_RE_NOACTIVATE;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_IOCTL_CLUSTER_ACTIVATING_ERR,
			&trc_data1, sizeof(trc_data1));
		karg->rc = RC_CLU_RE_NOACTIVATE;
		return(RC_CLU_RE_NOACTIVATE);
	}
	spin_unlock_irqrestore(&base->base_lock, irq);
/*P1021317 end*/

/*P1021475 delete */

#if 0								/*P1021294*/
	/* P1021294: 
	    hvr_cluster_host_conn_initは構造体が確保されている場合でも
	    不当に再確保をしてその後が通信動作不正となる不良あるため
	    仮対策として処理を無効化する。
	    03/18時点ではactivate実行済みがreconnectの動作前提であり、
	    構造体が確保されていないケースは存在しないため、処理を無効化 */
	/* 構造体が確保されていない場合は確保して初期設定を行う */
	rc = hvr_cluster_host_conn_init(&karg->activate, HVR_CLUSTER_RECONNECT);
	if (rc != 0 ) {
		karg->rc = rc;
		
		/* 独自トレース保存 */
		trc_data2.line_num = __LINE__;			/*P1021262*/
		trc_data2.rc = rc;				/*P1021262*/
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_HOST_CONN_INIT_ERR,
			&trc_data2, sizeof(trc_data2));		/*P1021262*/
		base->reconnecting_flag = HVR_RECCONECT_IDLE;	/*P1021269*/
		return(-ENOMEM);
	}
#endif								/*P1021294*/
	
	/* 受信ソケット、スレッド再作成待ち用イベント初期化 */	/*P1021261*/
	init_waitqueue_head(&base->cluster.renew_recv_evt);	/*P1021261*/
	/* TCP通信待ち残り時間初期化 */
	base->cluster.reconnect_start_jiffies = jiffies;	/*P1021261*//*P1021319*/

	/* UDPの状態変更 */
	/* UDP用ソケットの状態を「初期状態」に遷移する */
/*P1021398 begin*/
	rc = hvr_change_state(HVR_UDP,
			HVR_SOCK_STATE_INIT,
			HVR_CHNAGE_STATE_MODE_WAIT,
			0,
			0,
			0,
			__func__,
			__LINE__);
/*P1021398 end*/
	if (rc != 0) {
		karg->rc = rc;
		
		/* 独自トレース保存 */
		trc_data3.line_num = __LINE__;		/*P1021262*/
		trc_data3.udp_state =			/*P1021262*/
			base->udp_state;		/*P1021262*/
		trc_data3.rc = rc;			/*P1021262*/
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_UDP_TO_INIT_RET,
			&trc_data3, sizeof(trc_data3));	/*P1021262*/
		
		spin_lock_irqsave(&base->base_lock, irq);	/*P1021312*/
		base->reconnecting_flag = HVR_RECCONECT_IDLE;	/*P1021269*/
		spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021312*/
		
		if (rc == -ENOMEM) {				/*P1021473*/
			/* メモリ確保失敗 */			/*P1021473*/
			return(RC_ENOMEM);			/*P1021473*/
		} else if (rc == -ENOTCONN) {			/*P1021473*/
			/* 通信先と接続失敗 */			/*P1021473*/
			return(RC_CLU_COMM_ECONNECT);		/*P1021473*/
		} else {					/*P1021473*/
			return(RC_CLU_RE_RECONERR);		/*P1021473*/
		}						/*P1021473*/
	}
	
	/* UDP用ソケットの状態を「初期状態」から「通信中」に遷移する */
/*P1021398 begin*/
	rc = hvr_change_state(HVR_UDP,
			HVR_SOCK_STATE_CONNECTED,
			HVR_CHNAGE_STATE_MODE_WAIT,
			0,
			0,
			0,
			__func__,
			__LINE__);
/*P1021398 end*/
	if (rc != 0) {
		karg->rc = rc;
		
		/* 独自トレース保存 */
		trc_data5.line_num = __LINE__;
		trc_data5.udp_state =					/*P1021262*/
				base->udp_state;			/*P1021262*/
		trc_data5.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_UDP_TO_CONNECTED_ERR,
			&trc_data5, sizeof(trc_data5));
		
		spin_lock_irqsave(&base->base_lock, irq);	/*P1021312*/
		base->reconnecting_flag = HVR_RECCONECT_IDLE;	/*P1021269*/
		spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021312*/
		return(RC_CLU_RE_RECONERR);
	}
	
/*P1021398 begin*/
	/* TCP listen用ソケットの状態変更 */
	/* TCP listen用ソケットの状態を「初期状態」に遷移する */
	rc = hvr_change_state(HVR_TCP_LISTEN,
			HVR_SOCK_STATE_INIT,
			HVR_CHNAGE_STATE_MODE_WAIT,
			HVR_CLUSTER_TYPE_RECONNECT,
			0,
			0,
			__func__,
			__LINE__);
/*P1021398 end*/
	if (rc != 0) {
		karg->rc = rc;
		
		/* 独自トレース保存 */				/*P1021262*/
		trc_data6.line_num = __LINE__;			/*P1021262*/
		trc_data6.tcp_listen_state = 			/*P1021262*/
			base->tcp_listen_state;			/*P1021262*/
		hvr_global_trc(HVR_TRC_MAIN,			/*P1021262*/
			HVR_T_CLUSTER_TCP_LISTEN_TO_DISCONNECTED_ERR,/*P1021262*/
			&trc_data6, sizeof(trc_data6));		/*P1021262*/
		
		/* 状態戻してエラー終了 */
		spin_lock_irqsave(&base->base_lock, irq);	/*P1021312*/
		base->reconnecting_flag = HVR_RECCONECT_IDLE;	/*P1021269*/
		spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021312*/
		return(RC_CLU_RE_RECONERR);
	}
	
/*P1021398 begin*/
	/* TCP listen用ソケットの状態を「接続待機中」へ遷移する */
	rc = hvr_change_state(HVR_TCP_LISTEN,
			HVR_SOCK_STATE_CONNECTING,
			HVR_CHNAGE_STATE_MODE_WAIT,
			HVR_CLUSTER_TYPE_RECONNECT,
			0,
			0,
			__func__,
			__LINE__);
/*P1021398 end*/
	if (rc != 0) {
		/* 独自トレース保存 */
		trc_data7.line_num = __LINE__;
		trc_data7.tcp_listen_state = 			/*P1021262*/
			base->tcp_listen_state;			/*P1021262*/
		trc_data7.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_TCP_LISTEN_TO_CONNECTED_ERR,
			&trc_data7, sizeof(trc_data7));
		
		/* 初期状態の状態に戻してエラー終了 */
		spin_lock_irqsave(&base->base_lock, irq);	/*P1021312*/
		base->reconnecting_flag = HVR_RECCONECT_IDLE;	/*P1021269*/
		spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021312*/
		
		if (rc == -ENOMEM) {				/*P1021473*/
			/* メモリ確保失敗 */			/*P1021473*/
			return(RC_ENOMEM);			/*P1021473*/
		} else if (rc == -ENOTCONN) {			/*P1021473*/
			/* 通信先と接続失敗 */			/*P1021473*/
			return(RC_CLU_COMM_ECONNECT);		/*P1021473*/
		} else {					/*P1021473*/
			return(RC_CLU_RE_RECONERR);		/*P1021473*/
		}						/*P1021473*/
	}
	
/*P1021310 begin*/
	/* TCP送受信のチェックをして、接続不可の場合はソケットを作り直す */
	rc = hvr_cluster_tcp_reconnect(karg);
/*P1021442 delete*/

	if (rc != 0) {
		/* 独自トレース保存 */
		trc_data8.line_num = __LINE__;
		trc_data8.tcp_listen_state = 
			base->tcp_listen_state;
		trc_data8.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_TCP_CONNECT_CHECK_ERR,
			&trc_data8, sizeof(trc_data8));
/*P1021475 delete*/
		/* 初期状態の状態に戻してエラー終了 */
		spin_lock_irqsave(&base->base_lock, irq);
		base->reconnecting_flag = HVR_RECCONECT_IDLE;
		spin_unlock_irqrestore(&base->base_lock, irq);
/*P1021449 begin*/
		if (rc == -ETIMEDOUT) {
			rc = RC_TIMEDOUT;
		} else if (rc == -ENOMEM) {		/*P1021473*/
			rc = RC_ENOMEM;			/*P1021473*/
		} else if (rc == -ENOTCONN) {		/*P1021473*/
			rc = RC_CLU_COMM_ECONNECT;	/*P1021473*/
		} else if (rc == -ERESTARTSYS) {	/*P1021557*/
			rc = RC_ERESTARTSYS;		/*P1021557*/
		} else {
			/* 上記以外は全て以下のエラーコード
			 * を返すように暫定的に修正している。
			 * hvr_cluster_tcp_reconnect()の返り値を正確に返すよう
			 * 別途修正が必要。
			 */
			rc = RC_CLU_RE_RECONERR;
		}
		return (rc);
/*P1021449 end*/
	}
	/* 障害回復時のactivateでリモートホストの
	 * 稼動状況を確認するため、TCP listen用スレッドは
	 * 「接続待機中」を維持する。
	 */					/*P1021475*/
	
/*P1021310 end*/
	
	/* クラスタの状態をReadyに設定する */
	rc = hvr_cluster_set_conn_state_ready(&karg->activate);
	if (rc != 0 ) {
		/* 独自トレース保存 */
		trc_data9.line_num = __LINE__;				/*P1021262*/
		trc_data9.rc = rc;					/*P1021262*/
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_SET_CONN_STATE_READY_ERR,
			&trc_data9, sizeof(trc_data9));			/*P1021262*/
		spin_lock_irqsave(&base->base_lock, irq);	/*P1021312*/
		base->reconnecting_flag = HVR_RECCONECT_IDLE;	/*P1021269*/
		spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021312*/
		return(rc);
	}
	
	/* 自身がreconnectオペレーションで-mに指定しているホストの場合は
	 * 自身のローカル面を更新する
	 */
	host = hvr_get_host_by_hostname(karg->host_name);
/*P1021304 begin*/
	if (host == NULL) {
		/* 指定されたホストの定義がない */
		rc = RC_ENOENT_HOST;
		
		trc_data10.line_num = __LINE__;
		trc_data10.rc = rc;
		strncpy(trc_data10.host_name, karg->host_name, HVR_MAX_HOSTNAME);
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_IOCTL_CLUSTER_NO_HOST_ERR,
			&trc_data10, sizeof(trc_data10));
		spin_lock_irqsave(&base->base_lock, irq);	/*P1021312*/
		base->reconnecting_flag = HVR_RECCONECT_IDLE;
		spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021312*/
		return(rc);
	}
/*P1021304 end*/
	if (hvr_host_is_self(host) == 1) {
/*P1021516 delete*/
		/* -mオプションで指定されたホストからDMSクラスタの同期をとる *//*P1021368*/
		rc = hvr_reconnect_dsm_recovery(karg);
		if (rc != 0) {
			karg->dsm_recovery_err = 1;			/*P1021516*/
			spin_lock_irqsave(&base->base_lock, irq);	/*P1021312*/
			base->reconnecting_flag = HVR_RECCONECT_IDLE;	/*P1021309*/
			spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021312*/
			return(rc);
		}
/*P1021516 begin*/
		/* DSMの回復まで完了したのでクラスタの状態はReadyにする。
		 * 以降、reconnectの延長で動作する擬似デバイスの構成や
		 * 再オンラインでエラーが発生してもクラスタの状態はReadyを維持する。
		 */
		rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, 
				    HVR_W_LOCK_TIMEOUT);
		
		if (rc != 0) {
			karg->dsm_recovery_err = 1;
			
			/* トレース採取 */
			trc_data12.line_num = __LINE__;
			trc_data12.rc = rc;
			strncpy(trc_data12.host_name, 
				karg->host_name, 
				HVR_MAX_HOSTNAME);
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_CLUSTER_RECONNECT_DSM_ERR,
				&trc_data12, sizeof(trc_data12));
			
			rc = RC_CLU_RE_EBUSY;
			spin_lock_irqsave(&base->base_lock, irq);
			base->reconnecting_flag = HVR_RECCONECT_IDLE;
			spin_unlock_irqrestore(&base->base_lock, irq);
			return(rc);
		}
		
		/* グローバル面をローカル面にコピーする */
		memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
			&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
			sizeof(struct hvr_dsm_cluster_entry));
		
		/* 通信確立、DSMまで回復できたのでクラスタの状態をReadyにする */
		dsm_cluster->cluster[HVR_DSM_MEM_LOCAL].clst_stat =
				HVR_CLST_STAT_READY;
		
		dsm_cluster->seqno++;
		
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
		if (rc != 0) {
			/* ロック解放 */
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
			karg->dsm_recovery_err = 1;
			
			/* トレース採取 */
			trc_data12.line_num = __LINE__;
			trc_data12.rc = rc;
			strncpy(trc_data12.host_name, 
				karg->host_name, 
				HVR_MAX_HOSTNAME);
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_CLUSTER_RECONNECT_DSM_ERR,
				&trc_data12, sizeof(trc_data12));
			
			rc = RC_CLU_RE_EBUSY;
			spin_lock_irqsave(&base->base_lock, irq);
			base->reconnecting_flag = HVR_RECCONECT_IDLE;
			spin_unlock_irqrestore(&base->base_lock, irq);
			return(rc);
		}
		hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
/*P1021516 end*/
	}							/*P1021309*/
	
	spin_lock_irqsave(&base->base_lock, irq);	/*P1021312*/
	base->reconnecting_flag = HVR_RECCONECT_IDLE;	/*P1021269*/
	spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021312*/
	return(0);
}

/*# ********************************************************************
クラスタのreconnect_end関数

返り値
 0: 成功
 0以外: 失敗

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/
int hvr_cluster_reconnect_end(
	struct hvr_clu_reconnect_arg *karg)
					/* i  : ioctlの引数(カーネル空間) */
{
	struct hvr_base *base;		/*! base構造体 */
	struct hvr_connection *conn;	/*! connection構造体 */
	struct hvr_host *host_self;	/*! 自ホストの情報 */
	struct hvr_host		*host;
	struct hvr_dsm_cluster *dsm_cluster;
	
	struct hvr_tcp_sendmsg_mng *ope_mng;
	unsigned int ope_type;
	int retcode;			/*! 返り値 */
	int line_num;			/*! エラー発生行 */
	int i;				/*! ループ用カウンタ */
	int rc;
	
	struct hvr_t_ioctl_cluster_reconnect_end_ent	trc_data1;	/*P1021262*/
	struct hvr_t_ioctl_cluster_reconnect_end_err	trc_data2;	/*P1021262*/
	struct hvr_t_ioctl_cluster_reconnect_end_ret	trc_data3;	/*P1021262*/
	
	retcode = 0;
	karg->rc = RC_SUCCESS;
	
	base = hvr_get_hvr_base();
	host_self = &base->self_host;
	dsm_cluster = &base->dsm_table->dsm_cluster;
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));		/*P1021262*/
	memset((void *)&trc_data2, 0, sizeof(trc_data2));		/*P1021262*/
	memset((void *)&trc_data3, 0, sizeof(trc_data3));		/*P1021262*/
	
	
	trc_data1.line_num = __LINE__;					/*P1021262*/
	hvr_global_trc(HVR_TRC_MAIN,					/*P1021262*/
		HVR_T_IOCTL_CLUSTER_RECONNECT_END_ENT,			/*P1021262*/
		&trc_data1, sizeof(trc_data1));				/*P1021262*/
	
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		conn = host_self->connections[i];
		if ((conn != NULL) &&
		    (strncmp(conn->r_host->hostname, 
		    	     host_self->hostname,
		    	     HVR_MAX_HOSTNAME) != 0)) {
		    break;
		}
	}
	
	/* reconnectの状態を戻す */
	conn->tcp_try_status = HVR_TM_STS_INVALID;
	
	/* 自身が-m指定のホストの場合は、結果を相手ホストへ送付 */
	host = hvr_get_host_by_hostname(karg->host_name);
	if (hvr_host_is_self(host) == 1) {
		ope_type = hvr_build_ope_type(
				HVR_PKT_TYP_CMD_CLUSTER,
				HVR_PKT_STYPE_RECONNECT,
				HVR_PKT_SSTYPE_CNT_DATA_EXCHG,
				HVR_PKT_TYPE_REQ);
		ope_mng = hvr_tcp_create_sendmng(
				conn, ope_type, karg,
				sizeof(struct hvr_clu_reconnect_arg),
				hvr_tcp_send_operation_wait_callback);
		ope_mng->timeout = 				    /*P1021319*/
			jiffies_to_msecs(			    /*P1021319*/
				hvr_cluster_reconnect_remaining_jiffies(   /*P1021319*/
					&base->cluster)) / 1000;    /*P1021319*/

		if (IS_ERR(ope_mng)) {
			karg->rc = RC_ENOMEM;
			/* 独自トレース保存 */				/*P1021262*/
			trc_data2.label = 10;				/*P1021262*/
			trc_data2.line_num = __LINE__;			/*P1021262*/
			trc_data2.rc = karg->rc;			/*P1021262*/
			hvr_global_trc(HVR_TRC_MAIN,			/*P1021262*/
				HVR_T_IOCTL_CLUSTER_RECONNECT_END_ERR,	/*P1021262*/
				&trc_data2, sizeof(trc_data2));		/*P1021262*/
			return (RC_ENOMEM);
		}
		
		rc = hvr_tcp_send_operation_wait(ope_mng);
		switch (rc) {
		case 0:
			if (ope_mng->result == 0) {
				retcode = RC_SUCCESS;
			} else {
				retcode = RC_EIO;
				line_num = __LINE__;
			}
			break;
		case -ENOMEM:
			retcode = RC_ENOMEM;
			line_num = __LINE__;
			break;
		case -ENODEV:
			retcode  = RC_ENOENT_RPL;
			line_num = __LINE__;
			break;
		default:
			retcode = RC_ERROR;
			line_num = __LINE__;
			break;
		}
		hvr_tcp_destroy_sendmng(ope_mng);
		
		if (retcode != RC_SUCCESS) {
			karg->rc = retcode;				/*P102xxxx*/
			/* 独自トレース保存 */				/*P1021262*/
			trc_data2.label = 20;				/*P1021262*/
			trc_data2.line_num = __LINE__;			/*P1021262*/
			trc_data2.rc = karg->rc;			/*P1021262*/
			hvr_global_trc(HVR_TRC_MAIN,			/*P1021262*/
				HVR_T_IOCTL_CLUSTER_RECONNECT_END_ERR,	/*P1021262*/
				&trc_data2, sizeof(trc_data2));		/*P1021262*/
			return (karg->rc);
		}
	} else {
		/* -m指定のホストではない場合 */
		/* completion初期化 */
/*P1021392 delete*/
		conn->reconnect_rc = 0;
		
		/* -m指定のホストからコマンド結果の受け取り待機 */
		rc = wait_for_completion_interruptible_timeout(     /*P1021319*/
			&conn->reconnect_wait,			    /*P1021319*/
			hvr_cluster_reconnect_remaining_jiffies(&base->cluster));/*P1021319*/
		if (rc > 0) {					    /*P1021319*/
			karg->reconnect_rc = conn->reconnect_rc;
/*P1021319 begin*/
		} else if (rc == 0) {
			/* タイムアウト */
			karg->rc = RC_TIMEDOUT;
			/* 独自トレース保存 */
			trc_data2.label = 30;
			trc_data2.line_num = __LINE__;
			trc_data2.rc = karg->rc;
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_IOCTL_CLUSTER_RECONNECT_END_ERR,
				&trc_data2, sizeof(trc_data2));
			return (RC_TIMEDOUT);
/*P1021319 end*/
		} else if (rc == -ERESTARTSYS) {
			/* シグナルにより待機を中断された */
			retcode = RC_ERESTARTSYS;
			karg->rc = rc;
			/* 独自トレース保存 */				/*P1021262*/
			trc_data2.label = 40;				/*P1021262*//*P1021319*/
			trc_data2.line_num = __LINE__;			/*P1021262*/
			trc_data2.rc = karg->rc;			/*P1021262*/
			hvr_global_trc(HVR_TRC_MAIN,			/*P1021262*/
				HVR_T_IOCTL_CLUSTER_RECONNECT_END_ERR,	/*P1021262*/
				&trc_data2, sizeof(trc_data2));		/*P1021262*/
			return (RC_ERESTARTSYS);
		} else {
			/* その他(あり得ない) */
			retcode = RC_EINVAL;
			karg->rc = rc;
			/* 独自トレース保存 */				/*P1021262*/
			trc_data2.label = 50;				/*P1021262*//*P1021319*/
			trc_data2.line_num = __LINE__;			/*P1021262*/
			trc_data2.rc = karg->rc;			/*P1021262*/
			hvr_global_trc(HVR_TRC_MAIN,			/*P1021262*/
				HVR_T_IOCTL_CLUSTER_RECONNECT_END_ERR,	/*P1021262*/
				&trc_data2, sizeof(trc_data2));		/*P1021262*/
			return (RC_EINVAL);
		}
	}
	
	trc_data3.line_num = __LINE__;					/*P1021262*/
	hvr_global_trc(HVR_TRC_MAIN,					/*P1021262*/
		HVR_T_IOCTL_CLUSTER_RECONNECT_END_RET,			/*P1021262*/
		&trc_data3, sizeof(trc_data3));				/*P1021262*/
	return (0);
}

/*# ********************************************************************
HVRクラスタ用ioctl関数のHVR_CTL_IOCTL_CMD_CLUSTER_RECONNECTコマンド処理

返り値
 0	正常終了
 -EFAULT	ioctl引数のコピー失敗

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること
***********************************************************************/
int hvr_ioctl_cluster_reconnect(
	void __user * arg) 	/* i/o  : ioctlへの引数	*/
{
/*P1021234 delete */
/*P1021237 delete */
	int	rc;		/*! 本関数内から呼び出す関数の戻り値 */
	struct hvr_clu_reconnect_arg	inarg;
				/*! ioctl関数引数格納領域 */

	struct hvr_t_ioctl_cluster_reconnect_enter	trc_data1;
	struct hvr_t_ioctl_cluster_cpy_err		trc_data2;
	struct hvr_t_ioctl_cluster_type_err		trc_data3;
	struct hvr_t_ioctl_cluster_reconnect_ret	trc_data4;

/*P1021234 delete */
/*P1021237 delete */
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));	/*P1021235*/
	memset((void *)&trc_data2, 0, sizeof(trc_data2));	/*P1021235*/
	memset((void *)&trc_data3, 0, sizeof(trc_data3));	/*P1021235*/
	

	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_RECONNECT_ENTER,
		&trc_data1, sizeof(trc_data1));

	/* ユーザ空間内の引数をカーネル空間にコピーする */
	rc = copy_from_user(&inarg, arg, sizeof(inarg));
	if (rc != 0) {
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_CPY_ERR,
			&trc_data2, sizeof(trc_data2));
		return (-EFAULT);
	}

	inarg.detail_errcode = 0;
	inarg.rc = 0;

	/*引数チェック*/
	switch (inarg.type) {
	case TYPE_RECONNECT_START:
		rc = hvr_cluster_reconnect(&inarg);
		inarg.rc = rc;
		break;
	case TYPE_RECONNECT_END:
		rc = hvr_cluster_reconnect_end(&inarg);
		inarg.rc = rc;
		break;
	default:
		inarg.rc = RC_INVALID_TYPE;
		
		/* トレース保存 */
		trc_data3.line_num = __LINE__;
		trc_data3.rc = RC_INVALID_TYPE;
		trc_data3.type = inarg.type;
		trc_data3.vol_num = 0;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_TYPE_ERR,
			&trc_data3, sizeof(trc_data3));

		/* リターン情報の設定 */
		goto err_ucopy;
		break;
	}
	
	/* リターン情報の設定 */
	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_CPY_ERR,
			&trc_data2, sizeof(trc_data2));
		return (-EFAULT);
	}

	/* 正常終了時の独自トレースを出力する */
	memset((void *)&trc_data4, 0, sizeof(trc_data4));
	trc_data4.cmd      = 0;
	trc_data4.arg_rc   = inarg.rc;
	trc_data4.type     = inarg.type;
	trc_data4.line_num = __LINE__;		/*P1021237*/
	trc_data4.rc       = 0;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_RECONNECT_RET,
		&trc_data4, sizeof(trc_data4));

	return (0);

err_ucopy:
	/* エラー時のリターン情報の設定 */
	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
		return (-EFAULT);
	}
	return (0);
}
/*P1021203 end*/
/*# ****************************************************************************
クラスタの非公開パラメータのトレース出力関数

返り値
 なし

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
********************************************************************************/
static void hvr_cluster_limitparam_trc(
	struct hvr_clu_list_arg *karg)	/* i  : ioctlの引数(カーネル空間) */
{
	struct hvr_t_cluster_limited_param	trc_data1;
	
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	
	/* hab_online_tcp_timeoutパラメーター */
	strncpy(trc_data1.name,
		"hab_online_tcp_timeout",
		sizeof(trc_data1.name));
	trc_data1.val = karg->hab_online_tcp_timeout;
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_CLUSTER_LIMITED_PARAM,
		&trc_data1, sizeof(trc_data1));
/*P1021210 begin*/
	/* hvr_max_async_copy_iosパラメーター */
	strncpy(trc_data1.name,
		"hvr_max_async_copy_ios",
		sizeof(trc_data1.name));
	trc_data1.val = karg->hvr_max_async_copy_ios;
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_CLUSTER_LIMITED_PARAM,
		&trc_data1, sizeof(trc_data1));
/*P1021210 end*/
	return;
}
/*P1021083 end*/
/*# ****************************************************************************
クラスタのlist関数

返り値
 0:		成功

ロック
 必須条件:      無し
 確保解放:      base_lock
 確保のみ:      無し
 解放のみ:      無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること
********************************************************************************/
int hvr_cluster_list(
	struct hvr_clu_list_arg *karg)	/* i  : ioctlの引数(カーネル空間) */
{
	int 		rc;		/*! 呼び出した関数の戻り値      */
	int 		i;		/*! ループ用カウンタ            */
	int 		host_num;	/*! クラスタを構成するホスト数  */
	unsigned long 	save_irq;	/*! IRQ                         */
	struct hvr_base	*base;		/*! base構造体                  */
	struct hvr_host	*host;		/*! host構造体                  */
	u8		*addr;		/*! ipアドレス変換用            */
	
	
	rc = 0;
	
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, save_irq);
	
	/* activateオペレーションを一度も実行していない場合は
	 * エラー終了する
	 */
	if (base->cluster.executed_activate == 0) {
		spin_unlock_irqrestore(&base->base_lock, save_irq);
		return (RC_ENOSUP);			/*P1020936*/
	}
	/* クラスタを構成するホスト数を取得する */
	host_num = 0;
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		if (base->cluster.host[i] != NULL) {
			host_num = host_num + 1;
		}
	}
	karg->host_num = host_num;
	
	/* クラスタ全体の定義情報を取得する */
	karg->cluster_activate_timeout = 
		base->cluster.cluster_activate_timeout;
	karg->cluster_deactivate_timeout =
		base->cluster.cluster_deactivate_timeout;
	karg->cluster_reconnect_timeout =			/*P1021253*/
		base->cluster.cluster_reconnect_timeout;	/*P1021253*/
	karg->hab_online_tcp_timeout =				/*P1021083*/
		base->cluster.hab_online_tcp_timeout;		/*P1021083*/
	karg->hvr_max_async_copy_ios =				/*P1021210*/
		base->cluster.hvr_max_async_copy_ios;		/*P1021210*/
	/* ホストごとの定義情報を取得する */
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		
		host = base->cluster.host[i];
		if (host == NULL) {
			continue;
		}
		
		/* ホスト名を取得する */
		strncpy(karg->hostconf[i].host_name,
			host->hostname,
			HVR_MAX_HOSTNAME);
		
		/* ha_mon_nameを取得する */
		strncpy(karg->hostconf[i].ha_mon_name,	/*P1010121*//*P1020690*/
			host->ha_mon_name,		/*P1010121*//*P1020690*/
			HVR_MAX_HA_MON_NAME);		/*P1010121*//*P1020690*/
		
		/* IPv4アドレスを取得する */
		addr = (u8 *)&host->local_addr.s_addr;
		snprintf(karg->hostconf[i].ip_addr,
			sizeof(karg->hostconf[i].ip_addr),
			"%u.%u.%u.%u",
			addr[0], addr[1], addr[2], addr[3]);
		
/*P1010121 begin*/
		/* udp_portを取得する */
		karg->hostconf[i].udp_port = 
			(int)ntohs(host->local_port);
		/* tcp_srcport、tcp_dstportを取得する */
		karg->hostconf[i].tcp_srcport = 
			(int)ntohs(host->tcp_srcport);
		karg->hostconf[i].tcp_dstport = 
			(int)ntohs(host->tcp_dstport);
/*P1010121 end*/
	}
	
	/* 非公開パラメータはカーネル空間でトレースに値を出力する */	/*P1021083*/
	hvr_cluster_limitparam_trc(karg);			/*P1021083*/
	
	spin_unlock_irqrestore(&base->base_lock, save_irq);
	return (0);
}
/*# ****************************************************************************
HVRクラスタ用ioctl関数のHVR_CTL_IOCTL_CMD_CLUSTER_LISTコマンド処理

返り値
 0	正常終了
 -EFAULT	ioctl引数のコピー失敗

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 ioctlの実行結果は、arg->rcにより判定すること
*******************************************************************************/
int hvr_ioctl_cluster_list(
	void __user * arg) 	/* i/o  : ioctlへの引数	*/
{
	int	retcode;	/*! 本関数のリターンコード */
	int	line_num;	/*! エラー発生行 */
	int	rc;		/*! 本関数内から呼び出す関数の戻り値 */
	struct hvr_clu_list_arg	inarg;
				/*! ioctl関数引数格納領域 */

	struct hvr_t_ioctl_cluster_list_enter	trc_data1;
	struct hvr_t_ioctl_cluster_cpy_err	trc_data2;
	struct hvr_t_ioctl_cluster_type_err	trc_data3;
	struct hvr_t_ioctl_cluster_list_ret	trc_data4;


	retcode  = 0;
	line_num = 0;
	inarg.rc = 0;
	inarg.detail_errcode = 0;
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	memset((void *)&trc_data3, 0, sizeof(trc_data3));
	memset((void *)&trc_data4, 0, sizeof(trc_data4));
	
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_IOCTL_CLUSTER_LIST_ENTER,
		&trc_data1, sizeof(trc_data1));
	
	/* ユーザ空間内の引数をカーネル空間にコピーする */
	rc = copy_from_user(&inarg, arg, sizeof(inarg));
	if (rc != 0) {
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_IOCTL_CLUSTER_CPY_ERR,
			&trc_data2, sizeof(trc_data2));
		
		return (-EFAULT);
	}
	
	/*引数チェック*/
	switch (inarg.type) {
	case TYPE_CLU_LIST:
		rc = hvr_cluster_list(&inarg);
		inarg.rc = rc;
		break;
	default:
		inarg.rc = RC_INVALID_TYPE;
		
		/* トレース保存 */
		trc_data3.line_num = __LINE__;
		trc_data3.rc = RC_INVALID_TYPE;
		trc_data3.type = inarg.type;
		trc_data3.vol_num = 0;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_IOCTL_CLUSTER_TYPE_ERR,
			&trc_data3, sizeof(trc_data3));
		
		/* リターン情報の設定 */
		goto err_ucopy;
		break;
	}
	
	/* リターン情報の設定 */
	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_IOCTL_CLUSTER_CPY_ERR,
			&trc_data2, sizeof(trc_data2));
		return (-EFAULT);
	}
	
	/* 正常終了時の独自トレースを出力する */
	trc_data4.cmd      = 0;
	trc_data4.arg_rc   = inarg.rc;
	trc_data4.type     = inarg.type;
	trc_data4.line_num = line_num;
	trc_data4.rc       = 0;
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_IOCTL_CLUSTER_LIST_RET,
		&trc_data4, sizeof(trc_data4));
	
	return (0);
	
err_ucopy:
	rc = copy_to_user(arg, &inarg, sizeof(inarg));
	if (rc != 0) {
		return (-EFAULT);
	}
	return (0);
}
/*P1010118 end*/
/*P1021203 begin*/
/*# ********************************************************************
TCP接続が正常かどうかのチェックでの受信待ち
返り値
 0: 成功
 0以外: 失敗

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/
int hvr_tcp_try_recv_wait(void)
{
	int i;
	int rc;
	struct hvr_base *base;
	struct hvr_connection		*conn;
	struct hvr_host *host_self;	/*! 自ホストの情報 */
	long ret;						/*P1021261*/
	
	
	rc = 0;							/*P1021261*/
	base = hvr_get_hvr_base();
	host_self = &base->self_host;
	
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		conn = host_self->connections[i];
		if ((conn != NULL) &&
		    (strncmp(conn->r_host->hostname, 
		    	     host_self->hostname,
		    	     HVR_MAX_HOSTNAME) != 0)) {
		    break;
		}
	}

/*P1021261 begin*/
/*P1021442 delete*/
	ret = wait_for_completion_interruptible_timeout(    /*P1021319*/
		&conn->tcp_try_wait,			    /*P1021319*/
		hvr_cluster_reconnect_remaining_jiffies(&base->cluster)); /*P1021319*/
	if (ret == 0) {
		rc = -ETIMEDOUT;
	} else if (ret == -ERESTARTSYS) {
		rc = -ERESTARTSYS;
	} else if (ret >= 1) {
		rc = 0;
	}
/*P1021261 end*/
	
	return(rc);
}

#if 0
/*# ********************************************************************
TCP通信チェックのタイムアウト処理 

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	base_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 01-02(26/05/14時点)で本関数は使用していないが、
 将来的に使用する可能性があるため、無効化しておく。
***********************************************************************/
void hvr_tcp_try_timeout(struct timer_list *rtimer)
{
	int i;
	struct hvr_base *base;
	struct hvr_connection *conn;
	unsigned long irq;
	struct hvr_host *host_self;	/*! 自ホストの情報 */
	
	base = hvr_get_hvr_base();
	host_self = &base->self_host;
	
	spin_lock_irqsave(&base->base_lock, irq);
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		conn = host_self->connections[i];
		if ((conn != NULL) &&
		    (strncmp(conn->r_host->hostname, 
		    	     host_self->hostname,
		    	     HVR_MAX_HOSTNAME) == 0)) {
		    break;
		}
	}

	conn->tcp_try_status = HVR_TM_STS_FIRED;
	/* 受信待ちを起こす */
	complete(&conn->tcp_try_wait);
	
	spin_unlock_irqrestore(&base->base_lock, irq);
	return;
}
#endif
/*P1021310 delete*/

/*# ********************************************************************
TCP通信チェックのためのパケット送信

返り値
 0: 成功
 0以外: 失敗

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/
int hvr_tcp_send_check(struct hvr_clu_reconnect_arg *karg) {
	struct hvr_base *base;
	int i;
	int rc;
	int line_num;						/*P1021557*/

	struct hvr_connection *conn;
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;
	struct hvr_host			*host_self;
	unsigned long			deadline_jiffies;	/*P1021557*/
	struct hvr_t_tcp_send_check_err	trc_data1;		/*P1021557*/


	karg->rc = 0;
	rc = 0;
	line_num = 0;						/*P1021557*/
	base = hvr_get_hvr_base();
	host_self = &base->self_host;
	deadline_jiffies = jiffies +				/*P1021557*/
		hvr_cluster_reconnect_remaining_jiffies(&base->cluster);	/*P1021557*/
	memset((void *)&trc_data1, 0, sizeof(trc_data1));	/*P1021557*/
	
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		conn = host_self->connections[i];
		if ((conn != NULL) &&
		    (strncmp(conn->r_host->hostname, 
			     host_self->hostname,
			     HVR_MAX_HOSTNAME) != 0)) {
			break;
		}
	}
	ope_type = hvr_build_ope_type(
			HVR_PKT_TYP_CMD_CLUSTER,
			HVR_PKT_STYPE_TCP_TRY,
			HVR_PKT_SSTYPE_NONE,
			HVR_PKT_TYPE_REQ);
	ope_mng = hvr_tcp_create_sendmng(
			conn,
			ope_type,
			karg,
			sizeof(struct hvr_clu_reconnect_arg),
			hvr_tcp_send_operation_wait_callback);
	if (IS_ERR(ope_mng)) {
/*P1021557 begin*/
		trc_data1.line_num = __LINE__;
		trc_data1.rc = -ENOMEM;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_TCP_SEND_CHECK_ERR,
			&trc_data1, sizeof(trc_data1));
/*P1021557 end*/
		return -ENOMEM;			/*P1021473*/
	}
	ope_mng->timeout = HVR_TCP_RES_TIMEOUT_CHECK;		    /*P1021319*/

/*P1021557 begin*/
	/* 確認用TCP送信。
	 * 相手ホストがreconnect未実行ならタイムアウトまで5秒間隔でリトライ
	 */
	do {
		ope_mng->result = 0;
		rc = hvr_tcp_send_operation_wait_interruptible(ope_mng);
		if (rc == 0) {
			/* 相手ホストがreconnect未実行なら5秒待ってリトライ */
			if (ope_mng->result == -ENOEXEC) {
				/* タイムアウトならリトライ打切り */
				if (deadline_jiffies <= jiffies) {
					rc = -ETIMEDOUT;
					line_num = __LINE__;
					break;
				}

				rc = msleep_interruptible(
					HVR_TCP_CONNECT_RETRY_INTERVAL_MS);
				/* シグナルにより中断した場合はリトライ打切り */
				if (rc != 0) {
					rc = -ERESTARTSYS;
					line_num = __LINE__;
					break;
				}
			} else if (ope_mng->result != 0) {
				rc = -EIO;
				line_num = __LINE__;
			}
		} else {
			line_num = __LINE__;
		}
	} while (ope_mng->result == -ENOEXEC);
/*P1021557 end*/
	
	hvr_tcp_destroy_sendmng(ope_mng);
	
/*P1021557 begin*/
	if (rc != 0) {
		trc_data1.line_num = line_num;
		trc_data1.rc = rc;
		trc_data1.result = ope_mng->result;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_TCP_SEND_CHECK_ERR,
			&trc_data1, sizeof(trc_data1));
	}
/*P1021557 end*/
	
	return rc;
}

#if 0
/* P1021294 ★注意: 26/03/17時点で本関数は、正しく動作しないため無効化する
	将来的に、未作成の(host,connection構造体)を探し個別に作成をする動作をする。
	また、reconnectとactivateの両方から呼ばれれるケースに対応し処理共通化する。*/
/*# ****************************************************************************
host構造体とconnection構造体を確保、初期設定を行う

返り値
 0	正常終了
 0以外  異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
int hvr_cluster_host_conn_init(
	struct hvr_clu_activate_arg *karg,
	enum hvr_cluster_type type)
{
	int rc;					/* 呼び出した関数の戻り値 */
	int i;					/* ループ用カウンタ */
	int j;					/* ループ用カウンタ */
	int host_idx;				/* ホスト参照用インデックス */
	int found_null_host;			/* host構造体が確保されているかを示すインデックス */
	int conn_idx;				/* 処理中の接続のインデックス */
	int self_host_found_num;		/* 自ホストが定義されている個数 */
	int other_host_num;			/* 他ホストが定義されている個数 */
	int connection_per_host;		/* 1ホスト辺りのコネクション数 */
	unsigned long 	save_irq;
	struct hvr_base *base;			/* base構造体 */
	struct hvr_host *host_self;		/* 自ホストの情報 */
	struct hvr_host *host_tmp;		/* 確保したhvr_hostの一時格納用 */
	struct hvr_host *tmp_hosts[HVR_MAX_HOSTS]; /* 確保したhvr_hostの一時格納用 */
	struct hvr_connection *tmp_conn;	/* 確保した接続先の一時格納用 */
	struct hvr_connection *tmp_conns[HVR_MAX_HOSTS][HVR_MAX_CONNECTION]; /* 確保した接続先の一時格納用 */
	
	struct hvr_t_ioctl_cluster_host_conn_init_enter	trc_data1;
	struct hvr_t_ioctl_cluster_host_count_err	trc_data2;
	struct hvr_t_ioctl_cluster_conn_count_err	trc_data3;
	struct hvr_t_ioctl_cluster_mem_alloc_err	trc_data4;
	struct hvr_t_ioctl_cluster_init_host_err	trc_data5;
	struct hvr_t_ioctl_cluster_host_priority_err	trc_data6;
	struct hvr_t_ioctl_cluster_init_conn_err	trc_data7;
	
	rc = 0;
	found_null_host = 0;
	self_host_found_num = 0;
	other_host_num = 0;
	connection_per_host = 0;
	
	base = hvr_get_hvr_base();
	host_self = &base->self_host;
	
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN,
		HVR_T_IOCTL_CLUSTER_HOST_CONN_INIT_ENTER,
		&trc_data1, sizeof(trc_data1));
	
	/* host構造体、connection構造体が確保されていない場合は
	 * 構造体の確保、初期設定を行う */
	for(i = 0; i < HVR_MAX_HOSTS; i++) {
		if (base->cluster.host[i] == NULL) {
			found_null_host = 1;
			break;
		}
	}
	if (found_null_host == 1){
		/* ユーザから渡された構造体の有効なホスト数が不正な場合エラー */
		if ((karg->valid_host_count == 0) ||
			(karg->valid_host_count > karg->max_host_count)) {
			/* 独自トレース保存 */
			trc_data2.label = 10;
			trc_data2.line_num = __LINE__;
			trc_data2.valid_host_count = karg->valid_host_count;
			trc_data2.max_host_count = karg->max_host_count;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_HOST_COUNT_ERR,
				&trc_data2, sizeof(trc_data2));
			
			karg->rc = RC_EINVAL;
			return (RC_EINVAL);
		}
		
		/* 自ホストが定義されていない場合と複数定義されている場合はエラー */
		for (i = 0; i < karg->valid_host_count; i++) {
			if (karg->hosts[i].is_self_host == 1) {
				self_host_found_num++;
			}
		}
		if (self_host_found_num != 1) {
			/* 独自トレース保存 */
			trc_data2.label = 20;
			trc_data2.line_num = __LINE__;
			trc_data2.valid_host_count = karg->valid_host_count;
			trc_data2.max_host_count = karg->max_host_count;
			trc_data2.self_host_found_count = self_host_found_num;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_HOST_COUNT_ERR,
				&trc_data2, sizeof(trc_data2));
			
			karg->rc = RC_EINVAL;
			return (RC_EINVAL);
		}
		
		/* クラスター内の最大ホスト数を超えている場合はエラー*/
		if (karg->valid_host_count > HVR_MAX_HOSTS) {
			/* 独自トレース保存 */
			trc_data2.label = 30;
			trc_data2.line_num = __LINE__;
			trc_data2.valid_host_count = karg->valid_host_count;
			trc_data2.max_host_count = karg->max_host_count;
			trc_data2.self_host_found_count = self_host_found_num;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_HOST_COUNT_ERR,
				&trc_data2, sizeof(trc_data2));
			
			karg->rc = RC_EINVAL;
			return (RC_EINVAL);
		}
		
		other_host_num = karg->valid_host_count - self_host_found_num;
		connection_per_host = other_host_num;
		/* ホスト辺りのコネクションが最大数を超えている場合はエラー */
		if (connection_per_host > HVR_MAX_CONNECTION) {
			/* 独自トレース保存 */
			trc_data3.line_num = __LINE__;
			trc_data3.valid_host_count = karg->valid_host_count;
			trc_data3.max_host_count = karg->max_host_count;
			trc_data3.self_host_found_count = self_host_found_num;
			trc_data3.connection_per_host = connection_per_host;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_CONN_COUNT_ERR,
				&trc_data3, sizeof(trc_data3));
			
			karg->rc = RC_ERROR;
			return (RC_ERROR);
		}
		
		/* クラスタ全体のパラメータの設定 */
		/*! 最大、最小の確認はコマンド側で実施する */
		if (karg->cluster_activate_timeout != 0) {
			base->cluster.cluster_activate_timeout =
				karg->cluster_activate_timeout;
		}
		
		if (karg->cluster_deactivate_timeout != 0) {
			base->cluster.cluster_deactivate_timeout = 
				karg->cluster_deactivate_timeout;
		}

		if (karg->cluster_reconnect_timeout != 0) {	    /*P1021253*/
			base->cluster.cluster_reconnect_timeout =   /*P1021253*/
				karg->cluster_reconnect_timeout;    /*P1021253*/
		}						    /*P1021253*/
		
		if (karg->hab_online_tcp_timeout != 0) {
			base->cluster.hab_online_tcp_timeout =
				karg->hab_online_tcp_timeout;
		}
		
		/* setalias解析用リストの初期化 */
		INIT_LIST_HEAD(&base->cluster.alias_list_head);
		
		/* host構造体の確保 */
		/* fixme:自ホストは暫定的にクラスタ内の0番目のホストとする */
		/* fixme: 自ホストもkmallocで確保するようにしたらここも修正する。 */
		tmp_hosts[0] = host_self;
		for (i = 0; i < other_host_num; i++) {
			host_tmp = hvr_alloc_host();
			if (host_tmp == NULL) {
				/* それまで確保した構造体をfreeしてエラー */
				hvr_free_hosts();
				
				/* 独自トレース保存 */
				trc_data4.label = 10;
				trc_data4.line_num = __LINE__;
				hvr_global_trc(HVR_TRC_MAIN, HVR_T_IOCTL_CLUSTER_MEM_ALLOC_ERR,
					&trc_data4, sizeof(trc_data4));
				
				karg->rc  = RC_ENOMEM;
				return (RC_ENOMEM);
			}
			tmp_hosts[i + 1] = host_tmp;
		}
		
		host_idx = 1;
		/* host構造体の初期設定 */
		for (i = 0; i < karg->valid_host_count; i++) { 
			if (karg->hosts[i].is_self_host == 1) {
				rc = hvr_init_host(
					tmp_hosts[0],
					karg->hosts[i].host_name,
					strlen(karg->hosts[i].host_name),
					karg->hosts[i].ip_addr,
					karg->hosts[i].ha_mon_name,
					karg->hosts[i].udp_port,
					karg->hosts[i].tcp_srcport,
					karg->hosts[i].tcp_dstport);
			} else {
				rc = hvr_init_host(
					tmp_hosts[host_idx],
					karg->hosts[i].host_name,
					strlen(karg->hosts[i].host_name),
					karg->hosts[i].ip_addr,
					karg->hosts[i].ha_mon_name,
					karg->hosts[i].udp_port,
					karg->hosts[i].tcp_srcport,
					karg->hosts[i].tcp_dstport);
				host_idx++;
			}
			if (rc != 0) {
				/* それまで確保した構造体をfreeしてエラー */
				hvr_uninit_host(host_self);
				hvr_free_hosts();
				
				/* 独自トレース保存 */
				trc_data5.line_num = __LINE__;
				strncpy(trc_data5.hostname, karg->hosts[i].host_name, 
						HVR_MAX_HOSTNAME);
				trc_data5.hostname_len = 
					strlen(karg->hosts[i].host_name);
				strncpy(trc_data5.ip_addr, karg->hosts[i].ip_addr, 
						HVR_MAX_IPADDR);
				trc_data5.udp_port = karg->hosts[i].udp_port;
				trc_data5.tcp_srcport = karg->hosts[i].tcp_srcport;
				trc_data5.tcp_dstport = karg->hosts[i].tcp_dstport;
				strncpy(trc_data5.ha_mon_name, karg->hosts[i].ha_mon_name, 
						HVR_MAX_HA_MON_NAME);
				trc_data5.ha_mon_name_len = 
					strlen(karg->hosts[i].ha_mon_name);
				hvr_global_trc(HVR_TRC_MAIN,
					HVR_T_IOCTL_CLUSTER_INIT_HOST_ERR,
					&trc_data5, sizeof(trc_data5));
				
				karg->rc  = RC_ERROR;
				return (RC_ERROR);
			}
		}
		/* IPアドレスを元に各ホストの優先順位を設定し、
		 * リーダとなるホストを決定する */
		rc = hvr_set_hosts_priolity(tmp_hosts, karg->valid_host_count);
		if (rc != 0) {
			/* それまで確保した構造体をfreeしてエラー */
			hvr_uninit_host(host_self);
			hvr_free_hosts();
			
			/* 独自トレース保存 */
			trc_data6.line_num = __LINE__;
			hvr_global_trc(HVR_TRC_MAIN, 
					HVR_T_IOCTL_CLUSTER_HOST_PRIORITY_ERR,
					&trc_data6, sizeof(trc_data6));
			karg->rc  = RC_ERROR;
			return (RC_ERROR);
		}
		
		/* hvr_connection構造体の確保 */
		/* fixme:自ホスト分は暫定的にクラスタ内の0番目のホストとする */
		/* fixme: 自ホスト分もkmallocで確保するようにしたらここも修正する。 */
		for (i = 0; i < karg->valid_host_count; i++) {
			for (j = 0; j < connection_per_host; j++) {
				tmp_conn = hvr_alloc_connection();
				if (tmp_conn == NULL) {
					/* それまで確保した構造体をfreeしてエラー */
					hvr_free_connections_all();
					hvr_uninit_host(host_self);
					hvr_free_hosts();
					
					/* 独自トレース保存 */
					trc_data4.label = 20;
					trc_data4.line_num = __LINE__;
					hvr_global_trc(HVR_TRC_MAIN, 
							HVR_T_IOCTL_CLUSTER_MEM_ALLOC_ERR,
							&trc_data4, sizeof(trc_data4));
					
					karg->rc  = RC_ENOMEM;
					return (RC_ENOMEM);
				}
				tmp_conns[i][j] = tmp_conn;
			}
		}
		
		/* hvr_connection構造体の初期設定 */
		for (i = 0; i < karg->valid_host_count; i++) {
			conn_idx = 0;
			for (j = 0; j < karg->valid_host_count; j++) {
				if (i != j) {
					rc = hvr_init_connection(tmp_conns[i][conn_idx],
						tmp_hosts[i], tmp_hosts[j]);
					if (rc != 0) {
						/* それまで確保した構造体をfreeしてエラー */
						hvr_free_connections_all();
						hvr_uninit_host(host_self);
						hvr_free_hosts();
						
						/* 独自トレース保存 */
						trc_data7.line_num = __LINE__;
						trc_data7.rc = rc;
						trc_data7.conn = tmp_conns[i][conn_idx];
						trc_data7.host_local = tmp_hosts[i];
						trc_data7.host_remote = tmp_hosts[j];
						hvr_global_trc(HVR_TRC_MAIN,
							HVR_T_IOCTL_CLUSTER_INIT_CONN_ERR,
							&trc_data7, sizeof(trc_data7));
						
						karg->rc  = RC_ERROR;
						return (RC_ERROR);
					}
					conn_idx++;
				}
			}
		}
		
		spin_lock_irqsave(&base->base_lock, save_irq);
		/* host構造体を上書きする前に確保済みのhost構造体の領域を解放する */
		hvr_free_connections_all();
		hvr_free_hosts();
		
		for (i = 0; i < karg->valid_host_count; i++) {
			base->cluster.host[i] = tmp_hosts[i];
			for (j = 0; j < connection_per_host; j++) {
				base->cluster.host[i]->connections[j] = tmp_conns[i][j];
				hvr_udp_init_connection(base->cluster.host[i]->connections[j]);
				hvr_tcp_init_connection(base->cluster.host[i]->connections[j]);
			}
		}
		spin_unlock_irqrestore(&base->base_lock, save_irq);
	}
	return (0);
}
#endif


/*# ****************************************************************************
TCPでオペレーションを送信し、コネクションの状態をreadyにする

返り値
 0	正常終了
 0以外  異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
*******************************************************************************/
int hvr_cluster_set_conn_state_ready(
	struct hvr_clu_activate_arg *karg)
					/* i  : ioctlの引数(カーネル空間) */
{
	int i;
	int j;				/*P1021284*/
	int rc;
	char *payload;			/* パケットのペイロード部 */
	int payload_size;		/* ペイロードの大きさ */
	struct hvr_host *pl_hosts;	/*P1021284*/
	int line_num;
	struct hvr_base *base;
	struct hvr_connection *conn;
	struct hvr_tcp_sendmsg_mng 	*ope_mng;
	unsigned int			ope_type;
	
	struct hvr_t_cluster_set_conn_ready_err	trc_data1;
	
	karg->rc = 0;
	rc = 0;
	
	base = hvr_get_hvr_base();
	
	payload_size = sizeof(struct hvr_clu_activate_arg) +
			sizeof(struct hvr_host) * HVR_MAX_HOSTS;
	
	payload = (char *)vmalloc(payload_size);
	if (payload == NULL) {
		karg->rc  = RC_ENOMEM;
		
		/* 独自トレース保存 */
		trc_data1.label = 10;
		trc_data1.line_num = __LINE__;
		trc_data1.conn = NULL;
		trc_data1.payload = NULL;
		trc_data1.rc = karg->rc;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_SET_CONN_READY_ERR,
			&trc_data1, sizeof(trc_data1));
		return RC_ENOMEM;
	}
	
	memset(payload, 0, payload_size);
	
	pl_hosts = (struct hvr_host *)(payload + sizeof(struct hvr_clu_activate_arg));	/*P1021284*/
	
	/* activateまたはreconnectの引数で渡されたホスト情報をコピーする */
	memcpy(payload, karg, sizeof(struct hvr_clu_activate_arg));
	
/*P1021284 begin*/
	j = 0;
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (base->cluster.host[i] != NULL) {
			memcpy(pl_hosts + j, base->cluster.host[i], sizeof(struct hvr_host));
			j++;
		}
	}
/*P1021284 end*/
	
	/* 各ホストのコネクションの状態をreadyにする */
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (base->cluster.host[i] == NULL) {
			continue;
		}
		if (base->cluster.host[i] != &base->self_host) {
			conn = hvr_get_connection_by_hosts(&base->self_host, base->cluster.host[i]);
			if (conn == NULL) {
				karg->rc  = RC_EINVAL;
				vfree(payload);
				
				/* 独自トレース保存 */
				trc_data1.label = 20;
				trc_data1.line_num = __LINE__;
				trc_data1.conn = NULL;
				trc_data1.payload = payload;
				trc_data1.rc = karg->rc;
				hvr_global_trc(HVR_TRC_MAIN,
					HVR_T_CLUSTER_SET_CONN_READY_ERR,
					&trc_data1, sizeof(trc_data1));
				return RC_EINVAL;
			}
			hvr_set_activate_hosts(conn);
/*P1021311 begin*/
			conn = hvr_get_connection_by_hosts(base->cluster.host[i], &base->self_host);
			if (conn == NULL) {
				karg->rc  = RC_EINVAL;
				vfree(payload);
				
				/* 独自トレース保存 */
				trc_data1.label = 30;
				trc_data1.line_num = __LINE__;
				trc_data1.conn = NULL;
				trc_data1.payload = payload;
				trc_data1.rc = karg->rc;
				hvr_global_trc(HVR_TRC_MAIN,
					HVR_T_CLUSTER_SET_CONN_READY_ERR,
					&trc_data1, sizeof(trc_data1));
				return RC_EINVAL;
			}
			hvr_set_activate_hosts(conn);
/*P1021311 end*/
#if 0
			
			ope_type = hvr_build_ope_type(HVR_PKT_TYP_CMD_CLUSTER,
							HVR_PKT_STYPE_ACT,
							HVR_PKT_SSTYPE_CNT_DATA_EXCHG,
							HVR_PKT_TYPE_REQ);
			
			ope_mng = hvr_tcp_create_sendmng(conn, ope_type,
							payload, payload_size,
							hvr_tcp_send_operation_wait_callback);
			if (IS_ERR(ope_mng)) {
				karg->rc  = RC_ENOMEM;
				vfree(payload);
				
				/* 独自トレース保存 */
				trc_data1.label = 30;
				trc_data1.line_num = __LINE__;
				trc_data1.conn = (char *)conn;
				trc_data1.payload = payload;
				trc_data1.rc = karg->rc;
				hvr_global_trc(HVR_TRC_MAIN,
					HVR_T_CLUSTER_SET_CONN_READY_ERR,
					&trc_data1, sizeof(trc_data1));
				return RC_ENOMEM;
			}
			
			ope_mng->ope_type = HVR_PKT_STYPE_ACT;
			ope_mng->timeout = HVR_TCP_RES_TIME_ACTIVATE;

			rc = hvr_tcp_send_operation_wait_interruptible(ope_mng);
			switch (rc) {
			case 0:
				if (ope_mng->result == 0) {
					/* リモート側でREADYにしているので
					 * ローカル側もREADYにする */
					hvr_set_activate_hosts(conn);
					rc = RC_SUCCESS;
				} else {
					rc = RC_EIO;
					line_num = __LINE__;
				}
				break;
			case -ENOMEM:
				rc = RC_ENOMEM;
				line_num = __LINE__;
				break;
			default:
				rc = RC_ERROR;
				line_num = __LINE__;
				break;
			}
			hvr_tcp_destroy_sendmng(ope_mng);
		}
		
		/* 1ホストでも失敗した場合はエラー */
		if (rc != RC_SUCCESS) {
			karg->rc = rc;
			
			/* 独自トレース保存 */
			trc_data1.label = 40;
			trc_data1.line_num = __LINE__;
			trc_data1.conn = (char *)conn;
			trc_data1.payload = payload;
			trc_data1.rc = karg->rc;
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_CLUSTER_SET_CONN_READY_ERR,
				&trc_data1, sizeof(trc_data1));
			break;
#endif
		}
	}
	
	return rc;
}
/*# ********************************************************************
UDP送信キューをすべて取り出し、エラー応答する

返り値
 0: 成功
 0以外: 失敗

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/
int hvr_cluseter_udp_send_queue_clear(void)
{
	struct hvr_sendmsg_task *task;
	struct hvr_sendmsg_task *task_end;
	struct list_head work_list;
	struct hvr_base *base;
	struct hvr_rpl_cmnd	*rcmnd;
	struct hvr_rpl_device	*hrdev;
	unsigned long		irq;
	int rc;

	base = hvr_get_hvr_base();
	INIT_LIST_HEAD(&work_list);

	spin_lock_irqsave(&base->base_lock, irq);	/*P1021312*/
	list_for_each_entry_safe(task, task_end,
		 &base->send_wk.task_head, entry) {
		list_del_init(&task->entry);
		list_add_tail(&task->entry, &work_list);
	}
	spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021312*/

	list_for_each_entry_safe(task, task_end, &work_list, entry) {
		rcmnd = container_of(task, struct hvr_rpl_cmnd, sendmsg_task);
		hrdev = rcmnd->hrdev;
/*P1021455 begin*/
		if (task->task_type == HVR_RCMND_TYPE_IODONE) {
			/* タイマキャンセル用workqueueを起動する*/
			queue_work(base->workqueue, &rcmnd->timer_cancel_work);
			hvr_flush_work(&rcmnd->timer_cancel_work);
			spin_lock_irqsave(&rcmnd->cmnd_lock, irq);
			hvr_dec_rcmnd_refcount(rcmnd);	/* g:パケット③送信中) */
			spin_unlock_irqrestore(&rcmnd->cmnd_lock, irq);
		} else {
			spin_lock_irqsave(&hrdev->hrdev_lock, irq);
			spin_lock(&rcmnd->cmnd_lock);

			rcmnd->p_blk_status_remote = BLK_STS_IOERR;
			rc = hvr_p_sec_error_handle(rcmnd, hrdev);

			spin_lock(&rcmnd->cmnd_lock);
			spin_unlock(&hrdev->hrdev_lock);
			hvr_try_complete_req(hrdev, rcmnd,HVR_IODONE_TYPE_VOL_REMOTE, irq);
		}
/*P1021455 end*/
	}
	return 0;
}
/*# ********************************************************************
UDP受信キューをすべて取り出し、エラー応答する

返り値
 0: 成功
 0以外: 失敗

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/
int hvr_cluseter_udp_recv_queue_clear(void)
{
	struct hvr_recv_pkt_mng *task;
	struct hvr_recv_pkt_mng *task_end;
	struct hvr_base *base;
	struct list_head work_list;
	struct hvr_recv_pkt_mng *rxpkt;
	struct hvr_packet_cmn_hdr *hdr;
	struct page *pages;
	struct hvr_connection *conn;
	unsigned long irq;				/*P1021312*/

	base = hvr_get_hvr_base();
	INIT_LIST_HEAD(&work_list);

	spin_lock_irqsave(&base->base_lock, irq);	/*P1021312*/
	list_for_each_entry_safe(task, task_end,
		 &base->proc_recvpkt_wk.task_head, entry) {
		list_del_init(&task->entry);
		list_add_tail(&task->entry, &work_list);
	}
	spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021312*/

	list_for_each_entry_safe(task, task_end, &work_list, entry) {
		rxpkt = list_entry(&task->entry, struct hvr_recv_pkt_mng, entry);

		hdr = (struct hvr_packet_cmn_hdr *)rxpkt->buf_hdr;
		pages = rxpkt->pages;
		conn = rxpkt->conn;

		// パケットのコマンド種別に応じて、終了処理を実施する

	}
	return 0;
}

/*P1021203 end*/

/*P1021319 begin*/
/*# ********************************************************************
オペレーションのタイムアウトまでの残り時間(jiffies単位)を応答

返り値
 オペレーションの残り時間(>=1000ms)

ロック
 必須条件:      base_lock
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 本関数はタイムアウトまでの残り時間[jiffies]を返す。
 ただし、残り時間が1秒未満の場合は、最低保証時間として1秒をjiffies単位で返す。
***********************************************************************/
unsigned long hvr_cluster_ope_remaining_jiffies(
	unsigned long start_jiffies,
	unsigned int  timeout_sec)
{
	unsigned long deadline_jiffies;
	unsigned long remaining_jiffies;
	const unsigned long min_jiffies = msecs_to_jiffies(1000);


	deadline_jiffies = start_jiffies + 
		msecs_to_jiffies(timeout_sec * 1000);

	/* 既にタイムアウト時刻を過ぎていたら、最低保証時間で応答 */
	if (jiffies >= deadline_jiffies) {
		return min_jiffies;
	}
	remaining_jiffies = deadline_jiffies - jiffies;

	/* 残り時間を応答。ただし残り時間が少ない場合、最低保証の時間で応答 */
	return max_t(unsigned long, remaining_jiffies, min_jiffies);
}


/*# ********************************************************************
reconnectオペレーションのタイムアウトまでの残り時間を応答(jiffies)

返り値
 reconnectオペレーションの残り時間(>=1000ms)

ロック
 必須条件:      base_lock
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 本関数はreconnectの残り時間を返す。ただし、残り時間が1秒未満の場合は、
 最低保証時間として1秒固定で返す。
***********************************************************************/
unsigned long hvr_cluster_reconnect_remaining_jiffies(
	const struct hvr_cluster *cluster)
{
	return hvr_cluster_ope_remaining_jiffies(
		cluster->reconnect_start_jiffies,
		cluster->cluster_reconnect_timeout);
}
/*P1021319 end*/
/*P1021179 begin*/
/*# ********************************************************************
activateオペレーションのタイムアウトまでの残り時間を応答(jiffies)

返り値
 activateオペレーションの残り時間(>=1000ms)

ロック
 必須条件:      base_lock
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 本関数はactivateの残り時間を返す。ただし、残り時間が1秒未満の場合は、
 最低保証時間として1秒固定で返す。
***********************************************************************/
unsigned long hvr_cluster_activate_remaining_jiffies(
	const struct hvr_cluster *cluster)
{
	return hvr_cluster_ope_remaining_jiffies(
		cluster->activate_start_jiffies,
		cluster->cluster_activate_timeout);
}
/*P1021179 end*/
