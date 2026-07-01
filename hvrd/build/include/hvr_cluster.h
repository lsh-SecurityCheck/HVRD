/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#ifndef __HVR_CLUSTER_H
#define __HVR_CLUSTER_H

#include <linux/socket.h>
#include <linux/types.h>
#include <linux/inet.h>

#include "hvr_macros.h"
#include "hvr_ioctl.h"		/*P1021203*/

/*P1010118 delete */

#define HVR_TCP_CONNECT_RETRY_MAX	   720	/*[回]*/	    /*P1021319*/
#define HVR_TCP_CONNECT_RETRY_INTERVAL_MS 5000	/*[ms]*/	    /*P1021319*/
		/* TCP kernel_connect()の接続試行最大リトライ回数とリトライ間隔 */
		/* ただし、各オペレーションのタイムアウト時間の                 */
		/* cluster[activate|deactivate|reconnect]_timeoutを優先判定  */

/* タイムアウトハンドラ */
typedef void (* hvr_tcp_resp_to_fn)(struct timer_list *rtimer);	/*P1010121*/

/* クラスタ */
struct hvr_cluster {
	int	executed_activate;
		/* activate実行済みフラグ			  P1010118
		 * ホスト定義ファイルを読み込んだら1を設定する    P1010118
		 * 本フラグはdeactivateしても0にしないこと        P1010118
		 */						/*P1010118*/
	int	cluster_activate_timeout;
		/* クラスタの活性化(hvrcluster -o activate)の
		 * 実行時に通信を確立できない場合に、
		 * クラスタ成立を失敗とするタイムアウト時間
		 */
	int	cluster_deactivate_timeout;
		/* クラスタの非活性化(hvrcluster -o deactivate)
		 * 実行時に通信の切断が完了しない場合に、
		 * 切断の処理を打ち切るタイムアウト時間
		 */
	int	cluster_reconnect_timeout;			    /*P1021253*/
		/* ホストの再接続(hvrcluster -o reconnect)
		 * 実行時に通信が確立しない場合に、
		 * クラスタ非成立とするタイムアウト時間
		 */
	int	hab_online_tcp_timeout;				/*P1021083*/
		/* HABのオンライン処理のTCP通信のタイムアウト時間	  P1021083
		 * ホスト設定定義ファイルのパラメータのため	  P1021083
		 * 本構造体のメンバとする			  P1021083
		 */						/*P1021083*/
	int	hvr_max_async_copy_ios;			/*P1021210*/
		/* syncコマンドの最大同時実行数を表すパラメータ。	  P1021210
		 * ホスト設定定義ファイルのパラメータのため	  P1021210
		 * 本構造体のメンバとする			  P1021210
		 */						/*P1021210*/
	struct hvr_host		*host[HVR_MAX_CONNECTION];
	wait_queue_head_t	activation_waitq;
	struct list_head	alias_list_head;		/*P1020848*/
	wait_queue_head_t	renew_recv_evt;			/*P1021261*/

	unsigned long		activate_start_jiffies;		/*P1021179*/
		/* activateオペレーションの開始時間(jiffies) */
	unsigned long		reconnect_start_jiffies;	/*P1021319*/
		/* reconnectオペレーションの開始時間(jiffies) */
	struct workqueue_struct *change_state_wq;	/*P1021398*/
	int	state_id;					/*P1021398*/
		/* ソケット(TCP_listen,TCP_in,TCP_out,UDP)の	  P1021398
		 *状態変更の要求番号				  P1021398
		 */						/*P1021398*/

};

/*P1020848 begin*/
/* setalias解析用構造体 */
struct hvr_vol_setalias_entry {
	int device_type;		/* ローカルとリモートどちらのボリュームか */
	char devicename[HVR_MAX_VOLUME_DEVICENAME];	/* /dev/以下のボリュームの
							 * ファイル名(nvmeXnY)
							 */
	char model[HVR_MAX_MODELNANE];	/* ボリュームのモデル */
	char volume_id[HVR_MAX_VOLUME_ID + 1];	/* ボリュームID */
	char alias[HVR_MAX_ALIASNAME + 1];
					/* ボリュームに定義するエイリアス */
	int partition;			/* パーティション番号 */
	int lineno;			/* 定義ファイルの指定位置 P1020875*/
	struct list_head alias_list;	/* 保存用リスト */
};
/*P1020848 end*/

/* ホスト */
struct hvr_host {
	char hostname[HVR_MAX_HOSTNAME + 1];			/*P0000095*/
	char ha_mon_name[HVR_MAX_HA_MON_NAME + 1];		/*P1010118*/
	int priority;	/* クラスタ内の優先度 */
	struct in_addr local_addr;
	u16 local_port;
	u16 tcp_srcport;	/* 送信用TCPポート番号 */	/*P1010121*/
	u16 tcp_dstport;	/* 受信用TCPポート番号 */	/*P1010121*/

	struct socket *sk_udp;	/* UDP通信用socket */		/*P1010121*/
	struct hvr_connection *connections[HVR_MAX_CONNECTION];

	struct socket *sk_tcp_lisnter;	/* TCP着信接続待ち受け用socket */	/*P1010121*/
	
	struct socket *sk_tcp_inc[HVR_MAX_CONNECTION];	/* TCP受信(dst)socket */	/*P1010121*/
	struct mutex sk_tcp_inc_mutex[HVR_MAX_CONNECTION];  /* TCP送信バッファ排他(sk_tcp_inc用) *//*P1020710*/
	struct socket *sk_tcp_out[HVR_MAX_CONNECTION];	/* TCP送信(src)socket */	/*P1010121*/
	struct mutex sk_tcp_out_mutex[HVR_MAX_CONNECTION];  /* TCP送信バッファ排他(sk_tcp_out用) *//*P1020710*/

	struct list_head ope_req_wait_list[HVR_MAX_CONNECTION];	/* 要求待ちオペレーションのリスト */
	struct list_head ope_res_wait_list[HVR_MAX_CONNECTION];	/* 結果の受信待ちオペレーションのリスト */

	struct timer_list	tcp_resp_timer;		/* TCP応答待ちタイマー本体 */		/*P1010121*/
	int			tcp_resp_status;	/* TCP応答待ちタイマーの状態 */		/*P1010121*/
	hvr_tcp_resp_to_fn	tcp_resp_to_fn;		/* TCP応答待ちタイムアウト時の呼び出し関数 */ /*P1010121*/
	int			tcp_resp_to_hz;		/* TCP応答待ちタイムアウト時間(Hz) */	/*P1010121*/

};
/*P1021203 begin*/
enum hvr_cluster_type {
	HVR_CLUSTER_ACT = 0,
	HVR_CLUSTER_RECONNECT = 1
};
/*P1021203 end*/

/* 関数プロトタイプ宣言 */
extern void hvr_host_disconnect(struct hvr_connection *conn);	/*P1020785*/
extern int hvr_host_check_disconnect(struct hvr_connection *conn);	/*P1020785*/
int hvr_cluster_ready_single(void);				/*P1021411*/
/*P1021203 begin*/
int hvr_tcp_send_reconnect(struct hvr_clu_reconnect_arg *karg);
/*P1021420 delete*/
int hvr_tcp_send_check(struct hvr_clu_reconnect_arg *karg);
int hvr_tcp_try_recv_wait(void);
int hvr_cluster_host_conn_init(struct hvr_clu_activate_arg *karg, enum hvr_cluster_type type);
int hvr_tcp_connect_check(struct hvr_clu_reconnect_arg *karg);
int hvr_cluster_set_conn_state_ready(struct hvr_clu_activate_arg *karg);
void hvr_tcp_try_timeout(struct timer_list *rtimer);
int hvr_cluseter_udp_send_queue_clear(void);
int hvr_cluseter_udp_recv_queue_clear(void);
/*P1021203 end*/
int hvr_cluster_tcp_reconnect(struct hvr_clu_reconnect_arg *karg);	/*P1021261*/
unsigned long hvr_cluster_ope_remaining_jiffies(			/*P1021319*/
	unsigned long start_jiffies, unsigned int  timeout_sec);	/*P1021319*/
unsigned long hvr_cluster_activate_remaining_jiffies(			/*P1021179*/
	const struct hvr_cluster *cluster);				/*P1021179*/
unsigned long hvr_cluster_reconnect_remaining_jiffies(			/*P1021319*/
	const struct hvr_cluster *cluster);				/*P1021319*/

#endif /* __HVR_CLUSTER_H */
