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
#include "hvr_dsm.h"
#include "hvr_network_operation.h"
#include "hvr_ioctl.h"
#include "hvr_control_kern.h"
#include "hvr_trace_data.h"


#define pr_transp_err(fmt, args...) \
	pr_err("hvrdl: transp-%05d: " fmt, __LINE__, ## args)


/*　TCPパケットのヘッダの「パケットの種別」毎の
 *　起動関数を定義したテーブル
 */

/*P1020087 begin*/
 /* 「パケットの種別」の中分類のテーブルの管理用構造体 */
struct hvr_operation_type_dispatch {
	const struct hvr_operation_table *subtype_tbl;	/* 中分類テーブルへのポインタ */
	unsigned int max_subtypes;			/* subtype_tblの要素数 */
};
/*P1020087 end*/

/* 「パケットの種別」の中分類に対応するテーブル群 */
static const struct hvr_operation_table hvr_ope_fn_clu_tbl[HVR_OPE_FN_CLU_TBL_SZ] = {		/*P1020087*/
	[HVR_PKT_STYPE_ACT] = {hvr_nwk_ope_activate},
	[HVR_PKT_STYPE_DEACT] = {hvr_nwk_ope_activate},
	[HVR_PKT_STYPE_RECONNECT] = {hvr_nwk_ope_reconnect},		/*P1021203*/
	[HVR_PKT_STYPE_TCP_TRY] = {hvr_nwk_ope_reconnect_tcp_try},	/*P1021203*/
	[HVR_PKT_STYPE_RECONNECT_MODE_UPDATE] = {hvr_nwk_ope_reconnect_mode_update},		/*P1021203*/
	[HVR_PKT_STYPE_RECONNECT_DSM_READ]  = {hvr_nwk_ope_reconnect_dsm_read},			/*P1021203*/
	[HVR_PKT_STYPE_RECONNECT_META_INIT] = {hvr_nwk_ope_reconnect_dsm_meta_init},		/*P1021203*/
	[HVR_PKT_STYPE_RECONNECT_DSM_RDEV_RECV] = {hvr_nwk_ope_reconnect_dsm_rdev_recovery},	/*P1021203*/
};

static const struct hvr_operation_table hvr_ope_fn_vol_tbl[HVR_OPE_FN_VOL_TBL_SZ] = {		/*P1020087*/
	[HVR_PKT_STYPE_SETALIAS] = {hvr_nwk_ope_setalias},		/*P1020848*/
	[HVR_PKT_STYPE_LSALIAS] = {NULL},
};

static const struct hvr_operation_table hvr_ope_fn_rpl_tbl[HVR_OPE_FN_RPL_TBL_SZ] = {		/*P1020087*/
	[HVR_PKT_STYPE_ENABLE] = {hvr_nwk_ope_enable},
	[HVR_PKT_STYPE_ENABLE_VDEV_CREATE] = {hvr_nwk_ope_enable_vdev_create},	/*P1010438*/
	[HVR_PKT_STYPE_DISABLE] = {hvr_nwk_ope_enable},
	[HVR_PKT_STYPE_ADD] = {hvr_nwk_ope_add},
	[HVR_PKT_STYPE_CREATE] = {hvr_nwk_ope_create},
	[HVR_PKT_STYPE_CONFIG] = {hvr_nwk_ope_config_single},
	[HVR_PKT_STYPE_CONFIG_UPDATE_RPLMNG_CACHE] = {hvr_nwk_ope_config_update_rplmng_cache},	/*P1010569*/
	[HVR_PKT_STYPE_CONFIG_VDEV_CREATE] = {hvr_nwk_ope_config_vdev_create},	/*P1010438*/
	[HVR_PKT_STYPE_UNCONFIG] = {hvr_nwk_ope_unconfig_single},
	[HVR_PKT_STYPE_ONLINE] = {hvr_nwk_ope_online},
	[HVR_PKT_STYPE_OFFLINE] = {hvr_nwk_ope_offline},
	[HVR_PKT_STYPE_SYNC] = {hvr_nwk_ope_sync},
	[HVR_PKT_STYPE_GET_VDEV_INFO] = {hvr_nwk_ope_get_vdev_info},	/*P1010560*/
};

static const struct hvr_operation_table hvr_ope_fn_dsm_tbl[HVR_OPE_FN_DSM_TBL_SZ] = {		/*P1020087*/
	[HVR_PKT_STYPE_W_LOCK] = {hvr_recv_dsm_w_lock},
	[HVR_PKT_STYPE_W_LOCK_REQ_OTHER_HOST] = {hvr_recv_dsm_w_lock_other_hosts},
	[HVR_PKT_STYPE_UPDATE] = {hvr_recv_dsm_update},
	[HVR_PKT_STYPE_UPDATE_LOCAL_OTHER_HOST] = {hvr_recv_dsm_update_local_other_hosts},
	[HVR_PKT_STYPE_UPDATE_STOP_OTHER_HOST] = {hvr_recv_dsm_update_stop_other_hosts},
	[HVR_PKT_STYPE_UPDATE_GLOBAL_OTHER_HOST] = {hvr_recv_dsm_update_global_other_hosts},
	[HVR_PKT_STYPE_W_UNLOCK] = {hvr_recv_dsm_w_unlock},
	[HVR_PKT_STYPE_W_UNLOCK_REQ_OTHER_HOST] = {hvr_recv_dsm_w_unlock_other_hosts},
};

static const struct hvr_operation_table hvr_ope_fn_ls_tbl[HVR_OPE_FN_LS_TBL_SZ] = {		/*P1020087*/
	[HVR_PKT_STYPE_NONE] = {NULL},
};

static const struct hvr_operation_table hvr_ope_fn_mngio_tbl[HVR_OPE_FN_MNGIO_TBL_SZ] = {	/*P1020087*/
	[HVR_PKT_STYPE_READ] = {hvr_nwk_ope_mng_read},
	[HVR_PKT_STYPE_WRITE] = {hvr_nwk_ope_mng_write},
	[HVR_PKT_STYPE_CLEAR] = {hvr_nwk_ope_mng_clear},
};

static const struct hvr_operation_table hvr_ope_fn_param_tbl[HVR_OPE_FN_PARAM_TBL_SZ] = {	/*P1020087*/
	[HVR_PKT_STYPE_SETPARAM] = {hvr_nwk_ope_setparam},
};

static const struct hvr_operation_table hvr_ope_fn_devctl_tbl[HVR_OPE_FN_DEVCTL_TBL_SZ] = {	/*P1020087*/
	[HVR_PKT_STYPE_BLOCKADE] = {hvr_nwk_ope_blockade},
	[HVR_PKT_STYPE_UNBLOCKADE] = {hvr_nwk_ope_unblockade},
};
/*P1021566 begin*/
	static const struct hvr_operation_table hvr_ope_fn_common_tbl[HVR_OPE_FN_COMMON_TBL_SZ] = {
	[HVR_PKT_STYPE_GET_CGPID_INFO] = {hvr_nwk_ope_get_cgpid_info},
};
/*P1021566 end*/

/*P1020087 begin*/
/* 「パケットの種別」の大分類に対応するテーブル群 */
static const struct hvr_operation_type_dispatch hvr_dispatch_tbl[HVR_OPE_FN_TYP_TBL_SZ] = {
	[HVR_PKT_TYP_CMD_CLUSTER] = {
		.subtype_tbl  = hvr_ope_fn_clu_tbl,
		.max_subtypes = HVR_OPE_FN_CLU_TBL_SZ
	},
	[HVR_PKT_TYP_CMD_VOL] = {
		.subtype_tbl  = hvr_ope_fn_vol_tbl,
		.max_subtypes = HVR_OPE_FN_VOL_TBL_SZ
	},
	[HVR_PKT_TYP_CMD_RPL] = {
		.subtype_tbl  = hvr_ope_fn_rpl_tbl,
		.max_subtypes = HVR_OPE_FN_RPL_TBL_SZ
	},
	[HVR_PKT_TYP_DSM] = {
		.subtype_tbl  = hvr_ope_fn_dsm_tbl,
		.max_subtypes = HVR_OPE_FN_DSM_TBL_SZ
	},
	[HVR_PKT_TYP_LEADER_SELECT] = {
		.subtype_tbl  = hvr_ope_fn_ls_tbl,
		.max_subtypes = HVR_OPE_FN_LS_TBL_SZ
	},
	[HVR_PKT_TYP_RPLMNG_IO] = {
		.subtype_tbl  = hvr_ope_fn_mngio_tbl,
		.max_subtypes = HVR_OPE_FN_MNGIO_TBL_SZ
	},
	[HVR_PKT_TYP_CMD_PARAM] = {
		.subtype_tbl  = hvr_ope_fn_param_tbl,
		.max_subtypes = HVR_OPE_FN_PARAM_TBL_SZ
	},
	[HVR_PKT_TYP_CMD_DEVCTL] = {
		.subtype_tbl  = hvr_ope_fn_devctl_tbl,
		.max_subtypes = HVR_OPE_FN_DEVCTL_TBL_SZ
	},
	[HVR_PKT_TYP_CMD_COMMON] = {				/*P1021566*/
		.subtype_tbl  = hvr_ope_fn_common_tbl,		/*P1021566*/
		.max_subtypes = HVR_OPE_FN_COMMON_TBL_SZ	/*P1021566*/
	},
};
/*P1020087 end*/

/*# ****************************************************************************
 * パケットのヘッダの組み立て関数 /
 *******************************************************************************/
void hvr_tcp_build_cmn_hdr(struct hvr_tcp_pkt_cmn_hdr *h, unsigned int clid, unsigned int ope_type, unsigned int seqno) {
	struct hvr_base *base;
	base = hvr_get_hvr_base();

	h->hvr_magic = HVR_PACKET_MAGIC;
	h->cluster_id = clid;
	h->ver = HVR_PACKET_VER;
	h->pkt_type = ope_type;
	h->pkt_seqno = seqno;
}

unsigned int hvr_build_ope_type(
		unsigned short type,
		unsigned short subtype,
		unsigned short subsubtype,
		unsigned short req_res)
{
	unsigned int ope_type;
	ope_type = 0;
	ope_type |= (type << HVR_PKT_TYPE_BITS);
	ope_type |= (subtype << HVR_PKT_SUBTYPE_BITS);
	ope_type |= (subsubtype << HVR_PKT_SUBSUBTYPE_BITS);
	ope_type |= (req_res << HVR_PKT_REQ_RES_BITS);
	return ope_type;
}

/*# ****************************************************************************
 * 送信側のオペレーション関数 /
 *******************************************************************************/

/* オペレーション(TCP通信)専用のシーケンス番号を採番する */
unsigned int hvr_tcp_opeseq_inc(void)
{
	struct hvr_base *base;
	unsigned int ope_seq;
	unsigned int irq;

	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
	base->tcp_ope_seq++;
	ope_seq = base->tcp_ope_seq;
	spin_unlock_irqrestore(&base->base_lock, irq);

	return ope_seq;
}

/*# ********************************************************************
TCP送信用の構造体を作成

返り値
 アドレス: 正常(hvr_tcp_sendmsg_mng構造体のアドレス)
  PTR_ERR(-ENOMEM): 失敗(メモリ不足)

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
struct hvr_tcp_sendmsg_mng *hvr_tcp_create_sendmng(
	struct hvr_connection *conn,	/* connection */
	unsigned int ope_type,		/* オペレーションの種類*/
	void *payload,			/* パケットのペイロード部のアドレス */
	unsigned int payload_size,	/* ペイロードの大きさ */
	hvr_tcp_resp_fn resp_fn)	/* オペレーションの応答受信時に起動する関数 */
{
	struct hvr_base *base;
	struct hvr_tcp_sendmsg_mng *opmng;
	struct hvr_tcp_pkt_spc_hdr *spchdr;


	base = hvr_get_hvr_base();

	opmng = kzalloc(sizeof(struct hvr_tcp_sendmsg_mng), GFP_KERNEL);
	if (opmng == NULL) {
		return ERR_PTR(-ENOMEM);
	}

	/* 送信要求リストまたは受信要求リストに登録する要素を初期化する*/
	INIT_LIST_HEAD(&opmng->entry);
	/* シーケンス番号を採番する */
	opmng->seqno = hvr_tcp_opeseq_inc();
	opmng->resp_fn = resp_fn;

	opmng->hdr = vzalloc(sizeof(struct hvr_tcp_pkt_spc_hdr));
	if (opmng->hdr == NULL) {
		kfree(opmng);
		return ERR_PTR(-ENOMEM);
	}
	spchdr = (struct hvr_tcp_pkt_spc_hdr *)opmng->hdr;

	/* 共通ヘッダを設定する */
	hvr_tcp_build_cmn_hdr((struct hvr_tcp_pkt_cmn_hdr *)opmng->hdr, 0, ope_type, opmng->seqno);

	/* 個別ヘッダの設定 */
	spchdr->payload_size = payload_size;

	/* ペイロードの設定 */
	opmng->payload = payload;

	/* コネクションの保存 */
	opmng->conn = conn;
	
	/* タイムアウト値を設定 */
	opmng->timeout = HVR_TCP_RES_TIMEOUT;

/*P1010448 begin*/
	/* completionの初期化 */
	init_completion(&opmng->resp_done);

	opmng->status = HVR_TCP_SENDMSG_ST_UNSENT;

	opmng->error = HVR_TCP_SENDMSG_ERR_NONE;
	opmng->error_detail = 0;
/*P1010448 end*/

	return opmng;
}

/*# ********************************************************************
TCP送信用の構造体を解放

返り値
 なし

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
void hvr_tcp_destroy_sendmng(struct hvr_tcp_sendmsg_mng *sendmng)
{
	if (sendmng->resp_packet_body != NULL) {
		vfree(sendmng->resp_packet_body);
	}
	if (sendmng->payload != NULL) {
		switch (sendmng->auto_free_payload) {
		case HVR_TCP_SEND_ENABLE_AUTO_KFREE_PAYLOAD:
			kfree(sendmng->payload);
			break;
		case HVR_TCP_SEND_ENABLE_AUTO_VFREE_PAYLOAD:
			vfree(sendmng->payload);
			break;
		default:
			break;
		}
	}
	vfree(sendmng->hdr);
	kfree(sendmng);
}

int hvr_tcp_send_operation_nowait(struct hvr_tcp_sendmsg_mng *ope_mng)
{
	struct hvr_base *base;
	struct hvr_host *self_host;
	int conn_id;
	unsigned int irq;
	int	rc;							/*P1020785*/

	base = hvr_get_hvr_base();
	mutex_lock(&base->sock_state_mutex);			/*P1021359*//*P1021398*/
	/* TCP送信ソケットの状態が接続でない場合は		 *P1021359*
	 * 送信せずにエラーにする */				/*P1021359*/
	if (base->tcp_send_state != HVR_SOCK_STATE_CONNECTED) {	/*P1021359*/
		mutex_unlock(&base->sock_state_mutex);		/*P1021359*//*P1021398*/
		return -ENOTCONN;				/*P1021359*/
	}							/*P1021359*/
	self_host = &base->self_host;
	conn_id = hvr_get_connection_id(ope_mng->conn);
	if (conn_id < 0) {
		ope_mng->error = HVR_TCP_SENDMSG_ERR_INVALID_CONNID;	/*P1010448*/
		ope_mng->error_detail = 0;				/*P1010448*/
		mutex_unlock(&base->sock_state_mutex);		/*P1021359*//*P1021398*/
		return -EINVAL;
	}
	
/*P1020741 begin*/
	/* 送信しようとしているホストの状態がERRORの場合は、
	 * 送信せずにエラーにする */
	spin_lock_irqsave(&base->base_lock, irq);
	if (base->reconnecting_flag != HVR_RECONNECT_RECHECK) {	/*P102161*/
		rc = hvr_host_check_disconnect(ope_mng->conn);			/*P1020785*/
		if(rc != 0) {							/*P1020785*/
			spin_unlock_irqrestore(&base->base_lock, irq);
			ope_mng->error = HVR_TCP_SENDMSG_ERR_CON_STAT_ERROR;
			ope_mng->error_detail = 0;
			mutex_unlock(&base->sock_state_mutex);		/*P1021359*//*P1021398*/
			return -ENOTCONN;				/*P1021081*/
		}
	}					/*P102161*/
/*P1021359 delete*/
/*P1020741 end*/

	/* 送信待ちキューに挿入 */
/*P1021359 delete*/
	list_add_tail(&ope_mng->entry, &self_host->ope_req_wait_list[conn_id]);
	INIT_WORK(&ope_mng->work, hvr_tcp_sender_work);
	/* TCP送信ワークキューを起動*/
	queue_work(base->sendctrl_wq, &ope_mng->work);		    /*P1010696*/
	spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021359*/
	mutex_unlock(&base->sock_state_mutex);		/*P1021359*//*P1021398*/
	return 0;
}


/*P1010448 begin*/
/*# ********************************************************************
オペレーションをTCPで送信し、相手ホストから応答が返るまで待機する関数

返り値
 0:       a. 相手ホストから応答を受信した
          b. 時間内に相手ホストから応答を受信できなかった
 -ENOENT: ソケットが存在しない
 -EIO:	  パケットの送信に失敗した（全データを送信できなかった）
 -EINVAL: 自ホストから通信相手ホストへの通信を表すhvr_connection構造体が見つからなかった
 -ERESTARTSYS: シグナルにより完了待機を強制中断した

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 プロセスコンテキストでのみ実行可能
 本関数の戻り値が0以外の場合はope_mng->resultの値を参照してはならない。
 本関数の戻り値が0の場合でも、ope_mng->resultの値が-ETIMEDOUTの場合は
 タイムアウトにより応答を受信出来ていない。
 (本来関数の戻り値を0で返すのは相手ホストから応答を受信出来た場合のみであるべきだが、
 01-01では、応答待ちのタイムアウト発生時に本関数の戻り値が0かつope_mng->resultが
 -ETIMEDOUTであることを前提とした関数が多数あるため、この仕様にする。
 01-02以降では応答を受信出来た場合のみ本関数の戻り値を0にするように修正予定)
 
***********************************************************************/
int hvr_tcp_send_operation_wait_internal(
	struct hvr_tcp_sendmsg_mng *ope_mng,
	int interruptible)			/* シグナルによる待機処理の強制中断を
						 * 許可するかを表すフラグ */
{
	int rc;

	rc  = hvr_tcp_send_operation_nowait(ope_mng);
	if (rc != 0) {
		return rc;
	}

	if (interruptible == HVR_INTERRUPTIBLE) {
		rc = wait_for_completion_interruptible(&ope_mng->resp_done);
	} else {
		wait_for_completion(&ope_mng->resp_done);
		rc = 0;
	}

	if (rc == 0) {
		switch (ope_mng->error) {
		/* 応答受信に成功、またはタイムアウト */
		case HVR_TCP_SENDMSG_ERR_NONE:
		case HVR_TCP_SENDMSG_ERR_TIMEDOUT:
			break;
		/* 通信相手ホストとのhvr_connection構造体が存在しない */
		case HVR_TCP_SENDMSG_ERR_INVALID_CONNID:
			return -EINVAL;
		/* ソケットが存在しない */
		case HVR_TCP_SENDMSG_ERR_NOSOCK:
			return -ENOENT;
		/* パケットの全バイトを送信できなかった */
		case HVR_TCP_SENDMSG_ERR_SENDMSG_SIZE_MISMATCH:
		case HVR_TCP_SENDMSG_ERR_KERNEL_SENDMSG:
			return -EIO;
		/* 不明なエラー(通常あり得ない) */
		default:
			return -EINVAL;
		}
	} else if (rc == -ERESTARTSYS) {
		/* シグナルにより待機を中断された */
		return -ERESTARTSYS;
	} else {
		/* その他(あり得ない)*/
		return -EINVAL;
	}
	
	/* 応答受信に成功、またはタイムアウト */
	return 0;
}

/*# ********************************************************************
オペレーションをTCPで送信し、相手ホストから応答が返るまで待機する関数
(シグナルによる待機処理の強制中断は禁止)

返り値
 hvr_tcp_send_operation_wait_internalの返り値と同じ

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 プロセスコンテキストでのみ実行可能
***********************************************************************/
int hvr_tcp_send_operation_wait(struct hvr_tcp_sendmsg_mng *ope_mng)
{
	return hvr_tcp_send_operation_wait_internal(ope_mng, HVR_UNINTERRUPTIBLE);
}

/*# ********************************************************************
オペレーションをTCPで送信し、相手ホストから応答が返るまで待機する関数
(シグナルによる待機処理の強制中断は許可)

返り値
 hvr_tcp_send_operation_wait_internalの返り値と同じ

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 プロセスコンテキストでのみ実行可能
***********************************************************************/
int hvr_tcp_send_operation_wait_interruptible(struct hvr_tcp_sendmsg_mng *ope_mng)
{
	return hvr_tcp_send_operation_wait_internal(ope_mng, HVR_INTERRUPTIBLE);
}
/*P1010448 end*/

/*# ****************************************************************************
 * 受信側のオペレーション関数 /
 *******************************************************************************/

/*P1020087 begin*/
/*# ********************************************************************
受信したTCPパケットを処理する関数を取得する

返り値
 NULL以外:	パケットの種類に対応する処理関数のアドレス
 NULL:		失敗(パケットの種類が不正)
ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
inline hvr_operation_fn hvr_lookup_operation_fn(
	unsigned int type,
	unsigned int subtype)
{
	const struct hvr_operation_type_dispatch *disp;
	hvr_operation_fn fn;

	/* パケットの種類(大分類)の境界チェック */
	if (type >= HVR_OPE_FN_TYP_TBL_SZ) {
		return NULL;
	}

	/* パケットの種類(大分類)に対応する
	 * 関数テーブルの管理用構造体の配列を取得 */
	disp = &hvr_dispatch_tbl[type];
	if (disp == NULL) {
		return NULL;
	}

	/* パケットの種類(中分類)の境界チェック */
	if (subtype >= disp->max_subtypes) {
		return NULL;
	}

	fn = disp->subtype_tbl[subtype].ope_fn;

	return fn;
}
/*P1020087 end*/

/*# ********************************************************************
TCPで要求された処理を起動するスレッド本体

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
static void hvr_tcp_sched_recv_work(struct work_struct *work){
	struct hvr_tcp_recvmsg_mng *recvmng;
	struct hvr_tcp_pkt_spc_hdr *hdr;
	unsigned int pkt_type;						/*P1020087*/
	unsigned int pkt_subtype;					/*P1020087*/
	hvr_operation_fn fn;
	struct hvr_t_tcp_recv_invalid_pkt_err trc_data1;		/*P1020087*/
	int rc;


	recvmng = container_of(work, struct hvr_tcp_recvmsg_mng, work);
	hdr = (struct hvr_tcp_pkt_spc_hdr *)recvmng->rcvbuf;

/*P1020087 begin*/
	pkt_type = hvr_pkt_type(hdr->cmn.pkt_type);
	pkt_subtype = hvr_pkt_subtype(hdr->cmn.pkt_type);

	fn = hvr_lookup_operation_fn(pkt_type, pkt_subtype);
	if (fn == NULL) {
		/* 不正な種類のパケット受信のためトレース出力 */
		trc_data1.pkt_type = hdr->cmn.pkt_type;
		trc_data1.pkt_seqno = hdr->cmn.pkt_seqno;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_TCP_RECV_INVALID_PKT_ERR,
			&trc_data1, sizeof(trc_data1));
		hvr_tcp_destroy_recvmng(recvmng);
		return;
	}
/*P1020087 end*/

	rc = fn(recvmng,
		(struct hvr_tcp_pkt_cmn_hdr *)recvmng->rcvbuf);
	if (rc != HVR_TCP_RECV_OPE_NEED_KEEP_RECVMNG) {
		/* 結果応答まで完了をしている場合は資源解放*/
		hvr_tcp_destroy_recvmng(recvmng);
	}
}

/*# ********************************************************************
TCPで受信したパケットの要求に対応をした、受信後の処理をスケジュールする

返り値
 o: 成功
 -ENOMEM: メモリ不足

ロック
 必須条件:	無し
 確保解放:	
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
int hvr_tcp_sched_recv_process(
	struct hvr_connection *conn, 
	struct hvr_tcp_pkt_spc_hdr *hdr)
{
	struct hvr_tcp_recvmsg_mng *recvmng;


	recvmng = kmalloc(sizeof(struct hvr_tcp_recvmsg_mng), GFP_KERNEL);
	if (recvmng == NULL) {
		return -ENOMEM;
}

	recvmng->conn = conn;
	recvmng->rcvbuf = (char *)hdr;

	INIT_WORK(&recvmng->work, hvr_tcp_sched_recv_work);
	schedule_work(&recvmng->work);

	return 0;
}

/*# ********************************************************************
TCPで受信した要求を破棄(メモリ解放)

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 
***********************************************************************/
void hvr_tcp_destroy_recvmng(struct hvr_tcp_recvmsg_mng *recvmng) 
{
	vfree(recvmng->rcvbuf);
	kfree(recvmng);
}

/*# ****************************************************************************
 * オペレーション関数が使用するライブラリ関数 /
 *******************************************************************************/

void hvr_set_activate_hosts(struct hvr_connection *conn) {
	conn->stat = HVR_CON_STAT_READY;
}


/*# ****************************************************************************
hvr_host構造体で表されるホストの定義が一致しているかを判定する

返り値
  1: ホストaとホストbは一致
  0: ホストaとホストbは不一致

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
　無し
*******************************************************************************/
int hvr_compare_host(struct hvr_host *a, struct hvr_host *b) {
	/* 比較結果の格納用変数群
	 * 一致の場合は0、不一致の場合は0以外 */
	int rc_hmn;
	int rc_hn;
	int rc_la;
	int rc_lp;
	int rc_tdp;
	int rc_tsp;

	int rc;

	rc_hmn = strncmp(a->ha_mon_name, b->ha_mon_name, HVR_MAX_HA_MON_NAME);
	rc_hn = strncmp(a->hostname, b->hostname, HVR_MAX_HOSTNAME);
	rc_la = a->local_addr.s_addr != b->local_addr.s_addr;
	rc_lp = a->local_port != b->local_port;
	rc_tdp = a->tcp_dstport != b->tcp_dstport;
	rc_tsp = a->tcp_srcport != b->tcp_srcport;

	/* 一つでも不一致の項目があればホスト不一致で返す*/
	rc = rc_hmn || rc_hn || rc_la || rc_lp || rc_tdp || rc_tsp;
	if (rc != 0) {
		return 0;
	}

	/* ホストは同一 */
	return 1;
}

/*# ****************************************************************************
引数hostsで与えられたホスト定義群が自ホストの定義群とすべて一致しているかを判定する

返り値
  0: hostsと自ホストの定義群はすべて一致
  -EINVAL: 不一致

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
　無し
*******************************************************************************/
int hvr_compare_hosts(
        int numhosts,                   /* hostsの要素数 */
        struct hvr_host *hosts)         /* 「hvr_host構造体のアドレスの配列」のアドレス */
{
	struct hvr_base *base;
	int numlchosts;

	int i;
	int j;
	int rc;

	i = 0;
	numlchosts = 0;

	base = hvr_get_hvr_base();
	
        /* 自ホストで管理しているホストの数をカウントする */
	for(i = 0; i < HVR_MAX_HOSTS; i++) {
		if (base->cluster.host[i] != NULL) {
			numlchosts++;
		}
	}

	/* 定義されているホストの数が一致しない場合はエラー */
	if (numlchosts != numhosts) {
		return -EINVAL;
	}

	for (i = 0; i < HVR_MAX_HOSTS; i++) {		
		if (base->cluster.host[i] == NULL) {
			continue;
		}
		for (j = 0; j < numhosts; j++) {
			rc = hvr_compare_host(base->cluster.host[i], &hosts[j]);
			/* 一致するホストが見つかった */
			if (rc == 1) {
				break;
			}
		}
		/* 一致するホストが見つからなかった場合はエラー */
		if (j == numhosts) {
			return -EINVAL;
		}
	}

	return 0;
}

/*P10200686 delete */

/*# ****************************************************************************
 * ネットワーク経由で実行するオペレーションの関数定義 /
 *******************************************************************************/


/*# ****************************************************************************
ネットワーク経由のactivate処理オペレーションの実行

返り値
 0:		正常終了
 -ENODEV:	異常終了：指定された擬似デバイスが存在しない
 RC_DSM_ERR:	異常終了：cluster_lock確保に失敗した			P1021475
 RC_CLU_ACT_STAT_STOP:異常終了：ホストはactivate実行中ではなく		P1021475
 				クラスタの状態はStop			P1021475
 RC_CLU_ACT_STAT_NOT_STOP:異常終了：ホストはactivate実行中ではなく	P1021475
 				    クラスタの状態はStop以外		P1021475
 
ロック
 必須条件:	無し
 確保解放:	reg_lock、hrdev_lock、base_lock、cluster_lock	P1021475
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_nwk_ope_activate(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	struct hvr_base *base;
	int rc;
	struct hvr_clu_activate_arg	*arg;
	struct hvr_host			*hosts;
	struct hvr_connection		*conn;
	struct hvr_connection		*conn_opp;
	struct hvr_dsm_cluster		*dsm_cluster;		/*P1021475*/
	unsigned long 			save_irq;		/*! IRQ *//*P1021475*/
	
	
	base = hvr_get_hvr_base();

	/* ペイロードの先頭アドレスを取得する */
	arg = (struct hvr_clu_activate_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);

	/*オペレーション送信元ホスト上のhvr_host構造体の配列のアドレスを取得する。*/
	hosts = (struct hvr_host *)(arg + 1);
	
	conn = respmng->conn;

	rc = 0;
	switch (arg->type) {
	case TYPE_ACTIVATE:					/*P1021474*/
/*P1021493 delete*/
		break;
	default:
		/* typeがactivate以外は引数不正 */		/*P1021493*/
		rc = RC_INVALID_TYPE;
		goto err_activate;				/*P1021493*/
		break;
	}

	rc = hvr_compare_hosts(arg->valid_host_count, hosts);
	if (rc != 0) {
		goto err_activate;
	}
/*P1021475 begin*/
	spin_lock_irqsave(&base->base_lock, save_irq);
	
	if (base->cluster_activating == 1) {
		/* パケットを受信(相手ホストもactivate実行中)し、
		 * かつ自ホストもactivate実行中の場合、
		 * 自ホストのクラスタの状態にReadyを設定し、
		 * 相手ホストにもReadyでクラスタ成立可能を返す。
		 */
		spin_unlock_irqrestore(&base->base_lock, save_irq);
		
		conn_opp = hvr_get_connection_by_hosts(conn->r_host, conn->l_host);
/*P1020084 begin*/
		/* 通信相手ホストの接続が取得できなかった場合(通常あり得ない)はエラー */
		if (conn_opp == NULL) {
			rc = RC_ERROR;
			goto err_activate;
		}
/*P1020084 end*/
		hvr_set_activate_hosts(conn_opp);
		rc = 0;
	} else {
		/* このパケットを受け取った自ホストがactivate実行中ではない場合、
		 * このパケットを受け取った自ホストのクラスタの状態を確認する。
		 */
		dsm_cluster = &base->dsm_table->dsm_cluster;
		spin_unlock_irqrestore(&base->base_lock, save_irq);
		
		/* パケットを受け取れていることから、一度はクラスタが成立したか
		 * またはReady(S)で単独起動したと考えられる。
		 * いずれの場合もDSMの初期化は完了しているため、DSMを参照し判断する。
		 */
		rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, HVR_R_LOCK_TIMEOUT, 0);
		if (rc != 0) {
			/*  dsmロックが確保できない */
			/*! 自ホストでロック確保が競合した場合、
			 *  本来あり得ない状態が発生している。
			 *  そのため、activateはエラー終了させる。
			 *  (クラスタの状態は変更しない)
			 */
			rc = RC_DSM_ERR;
			goto err_activate;
		}
		
		if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat == HVR_CLST_STAT_STOP) {
			/* 自ホストはactivate実行中ではなく、
			 * かつ自ホストのクラスタの状態がStopの場合、
			 * Ready(S)でクラスタ成立可能を返す。
			 */
			rc = RC_CLU_ACT_STAT_STOP;
		} else {
			/* 自ホストのクラスタはactivate実行中ではなく、
			 * かつ自ホストのクラスタの状態がStop以外の場合、
			 * ローカルホストのクラスタの状態は
			 * Ready(S)でのクラスタ成立不可を返す。
			 */
			rc = RC_CLU_ACT_STAT_NOT_STOP;
		}
		hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
	}
/*P1021475 end*/

err_activate:
	/* 実行結果を格納する */
	respmng->result = rc;
	respmng->resp_payload_size = 0;
	respmng->resp_payload = NULL;
	
	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	
	wake_up_interruptible(&base->cluster.activation_waitq);
	return 0;
}

/*P1021203 begin*/
/*# ****************************************************************************
reconnectオペレーションでのTCP通信チェック

返り値
 0:		正常終了
 
ロック
 必須条件:	無し
 確保解放:	reg_lock、hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_nwk_ope_reconnect_tcp_try(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int i;
	struct hvr_base *base;
	struct hvr_connection		*conn;
	struct hvr_host *host_self;	/*! 自ホストの情報 */
	unsigned long	irq;					/*P1021557*/

	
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

	/* 実行結果を格納する */
/*P1021557 begin*/
	spin_lock_irqsave(&base->base_lock, irq);
	if (base->reconnecting_flag == HVR_RECONNECTING ||
	    base->reconnecting_flag == HVR_RECONNECT_RECHECK) {
		/* reconnect実行中 */
		respmng->result = 0;
	} else {
		/* reconnect未実行 */
		respmng->result = -ENOEXEC;
	}
	spin_unlock_irqrestore(&base->base_lock, irq);
/*P1021557 end*/

	respmng->resp_payload_size = 0;
	respmng->resp_payload = NULL;
	
	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	
/*P1021261 begin*/
	/* reconnect実行中の場合、受信待ちを起こす */		/*P1021557*/
	if (respmng->result == 0) {				/*P1021557*/
		complete(&conn->tcp_try_wait);			/*P1021557*/
	}							/*P1021557*/
/*P1021442 delete*/
/*P1021261 end*/

	return 0;
}
/*# ****************************************************************************
reconnectオペレーションでDSMの状態を再接続中に切り替える

返り値
 0:		正常終了
 
ロック
 必須条件:	無し
 確保解放:	base_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_nwk_ope_reconnect_mode_update(
	struct hvr_tcp_recvmsg_mng *respmng, 
	struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	struct hvr_base *base;
	struct hvr_clu_update_reconnect_mode_arg *arg;
	unsigned long	irq;
	
	
	arg = (struct hvr_clu_update_reconnect_mode_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);
	
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
	base->dsm_table->reconnect_mode = arg->mode;
	spin_unlock_irqrestore(&base->base_lock, irq);
/*P1021446 begin*/
	if (arg->mode == 0) {
		wake_up_all(&base->dsm_table->reconnect_waiters);
	}
/*P1021446 end*/

	/* 実行結果を格納する */
	respmng->result = 0;
	respmng->resp_payload_size = 0;
	respmng->resp_payload = NULL;
	
	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	
	return 0;
}
/*# ****************************************************************************
reconnectオペレーションでDSMの情報を読み込んで要求元へ返す

返り値
 0:		正常終了
 
ロック
 必須条件:	無し
 確保解放:	base_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_nwk_ope_reconnect_dsm_read(
	struct hvr_tcp_recvmsg_mng *respmng, 
	struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int i;
	int j;
	unsigned long	irq;
	char *buffer;
	struct hvr_base *base;
	struct hvr_clu_reconnect_dsm_arg *arg;
	struct hvr_dsm_recv_check_data *arg_buf;
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_dsm_rdev	*dsm_rdev;
	
	
	arg = (struct hvr_clu_reconnect_dsm_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);
	
	/* 要求されたReadのサイズ分の領域を確保 */
	buffer = vmalloc(arg->buffer_size);
	if (buffer == NULL) {
		respmng->result = -ENOMEM;
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
	}
	memset(buffer, 0, arg->buffer_size);
	arg_buf = (struct hvr_dsm_recv_check_data *)buffer;
	
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
	
	/* DSM(クラスタ管理情報)をコピーする */
	dsm_cluster = &base->dsm_table->dsm_cluster;
	arg_buf->cluster_check.seqno = dsm_cluster->seqno;
	memcpy(&arg_buf->cluster_check.cluster_lock, 
		&dsm_cluster->cluster_lock,
		sizeof(struct hvr_dsm_lock_word));
	
	arg_buf->cluster_check.clst_stat = 				/*P1021475*/
		dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].clst_stat;	/*P1021475*/
	
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		strncpy(arg_buf->cluster_check.cluster_host_dsm[i].host_name,
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].cluster_host_dsm[i].host_name,
			HVR_MAX_HOSTNAME);
		
		arg_buf->cluster_check.cluster_host_dsm[i].peer_add = 
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].cluster_host_dsm[i].peer_add;
	}
	
	for (i = 0; i < HVR_MAX_RPL_DEV; i++) {
		arg_buf->cluster_check.rdev_ids[i] = 
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].rdev_ids[i];
	}
	
	for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
		arg_buf->cluster_check.vdev_ids[i] = 
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_ids[i];
	}
	
	arg_buf->cluster_check.current_rdev_id = 
		dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].current_rdev_id;
	arg_buf->cluster_check.current_vdev_id = 
		dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].current_vdev_id;
	arg_buf->cluster_check.config_started = 
		dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].config_started;
	
	/* DSM(擬似デバイス情報)をコピーする */
	for (i = 0; i < HVR_MAX_RPL_DEV; i++) {
		dsm_rdev = &base->dsm_table->dsm_rdev[i];
		arg_buf->rdev_check[i].seqno = dsm_rdev->seqno;
		
		memcpy(&arg_buf->rdev_check[i].rpl_dev_lock, 
			&dsm_rdev->rpl_dev_lock,
			sizeof(struct hvr_dsm_lock_word));
		
		strncpy(arg_buf->rdev_check[i].devname, 
			dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].devname, 
			HVR_MAX_REPLI_DEVICENAME);
		
		for (j = 0; j < HVR_RPL_MAX_DEV; j++) {
			memcpy(&arg_buf->rdev_check[i].rpl_host_vol_alias[j], 
				&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_host_vol_alias[j],
				sizeof(struct hvr_rpl_host_vol_alias));
		}
		
		for (j = 0; j < HVR_MAX_HOSTS; j++) {
			memcpy(&arg_buf->rdev_check[i].rdev_each_host[j], 
				&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[j],
				sizeof(struct hvr_dsm_rdev_each_host));
		}
		
		arg_buf->rdev_check[i].rpl_status = 
			dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status;
		
		arg_buf->rdev_check[i].rpl_count = 
			dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count;
	}
	
	spin_unlock_irqrestore(&base->base_lock, irq);
	

	/* 実行結果を格納する */
	respmng->result = 0;
	respmng->resp_payload_size = arg->buffer_size;
	respmng->resp_payload = buffer;
	
	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	vfree(buffer);
	return 0;
}
/*# ****************************************************************************
reconnectオペレーションでDSMのメタデータを初期化する

返り値
 0:		正常終了
 
ロック
 必須条件:	無し
 確保解放:	base_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_nwk_ope_reconnect_dsm_meta_init(
	struct hvr_tcp_recvmsg_mng *respmng, 
	struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int i;
	unsigned long	irq;
	struct hvr_base 	*base;
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_dsm_rdev	*dsm_rdev;
	struct hvr_host 	*host;
	struct hvr_clu_reconnect_meta_init_arg *arg;
	
	
	arg = (struct hvr_clu_reconnect_meta_init_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);
	
	base = hvr_get_hvr_base();
	spin_lock_irqsave(&base->base_lock, irq);
	
/*P1021301 begin*/
	/* reconnectのmオプションに指定したホスト名から
	 * host構造体を取得する
	 */
	host = hvr_get_host_by_hostname(arg->hostname);
	if (host == NULL) {
		/* 指定したホストのホスト構造体が特定できない */
		spin_unlock_irqrestore(&base->base_lock, irq);
		respmng->result = RC_ENOENT_HOST;
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
	}
/*P1021301 end*/
	
	dsm_cluster = &base->dsm_table->dsm_cluster;
	
	dsm_cluster->cluster_lock.write_lock_owner = host;
	dsm_cluster->cluster_lock.force_lock = 0;
	dsm_cluster->cluster_lock.rpl_split = 0;
	dsm_cluster->cluster_lock.updated = 0;
	dsm_cluster->cluster_lock.recv_count = 0;
	dsm_cluster->cluster_lock.self_lock_req = 0;
	dsm_cluster->cluster_lock.dirty_read = 0;
	dsm_cluster->cluster_lock.w_lock_rc = 0;
	dsm_cluster->cluster_lock.expired_time = 0;
	dsm_cluster->seqno = arg->cluster_seqno;			/*P1021328*/
	
	/* host1側のDSM(擬似デバイス管理情報)のロックワードを初期化する */
	for (i = 0; i < HVR_MAX_RPL_DEV; i++) {
		dsm_rdev = &base->dsm_table->dsm_rdev[i];
		
		if (arg->recovery[i] == 1) {
			/* host1側のrpl_dev_lockのメタデータをリセットする */
			dsm_rdev->rpl_dev_lock.write_lock_owner = host;
			dsm_rdev->rpl_dev_lock.force_lock = 0;
			dsm_rdev->rpl_dev_lock.rpl_split = 0;
			dsm_rdev->rpl_dev_lock.updated = 0;
			dsm_rdev->rpl_dev_lock.recv_count = 0;
			dsm_rdev->rpl_dev_lock.self_lock_req = 0;
			dsm_rdev->rpl_dev_lock.dirty_read = 0;
			dsm_rdev->rpl_dev_lock.w_lock_rc = 0;
			dsm_rdev->rpl_dev_lock.expired_time = 0;
			dsm_rdev->seqno = arg->rdev_seqno[i];		/*P1021328*/
		}
	}
	spin_unlock_irqrestore(&base->base_lock, irq);

	/* 実行結果を格納する */
	respmng->result = 0;
	respmng->resp_payload_size = 0;
	respmng->resp_payload = NULL;
	
	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	
	return 0;
}
/*# ****************************************************************************
reconnectオペレーションでリモートホストのDSM(擬似デバイス管理情報)を更新する

返り値
 0:		正常終了
 非0	:	異常終了：DSMの更新に失敗した
 
ロック
 必須条件:	無し
 確保解放:	rpl_dev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_nwk_ope_reconnect_dsm_rdev_recovery(
	struct hvr_tcp_recvmsg_mng *respmng, 
	struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	struct hvr_reconnect_recovery_dsm_rdev_entry_arg *arg;
	
	
	arg = (struct hvr_reconnect_recovery_dsm_rdev_entry_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);
	rc = hvr_reconnect_recovery_dsm_rdev_entry(arg->rdev_id);
	
	/* 実行結果を格納する */
	respmng->result = rc;
	respmng->resp_payload_size = 0;
	respmng->resp_payload = NULL;
	
	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	
	return 0;
}
/*P1021203 end*/

/* [要求元] enableオペレーション実行/
   [要求先→要求元]オペレーション実行返信 */
int hvr_nwk_ope_enable(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	struct hvr_repli_enable_arg	*arg;
	struct hvr_vol_device		*hvdev;	/* 有効化するボリューム */
	
	/* 要求内容(引数)を取得する */
	arg = (struct hvr_repli_enable_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);

	/* 指定されたエイリアス名からhvdev構造体を取得する */
	hvdev = hvr_get_vdev_by_alias(arg->alias_name);
/*P0000029 begin */
	if (hvdev == NULL) {
		respmng->result = RC_ENOENT_VOL;		/*P1020936*/
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
	}
/*P0000029 end */

	/* 処理(このホストで実行する処理を起動) */
	// rc = hvr_enable_main(arg, &result);
/*P1010118 begin */
	arg->rc = RC_SUCCESS;
	
	switch (arg->type) {
	case TYPE_ENABLE:
	case TYPE_ENABLE_FORCE:
		rc = hvr_repli_enable_main(hvdev, arg, 0, HVR_FROM_NO_DELETE);
		break;
	case TYPE_DISABLE:
		rc = hvr_repli_disable_main(hvdev, arg);
		break;
	case TYPE_RPLMNG_ALLOC:
		rc = hvr_repli_rplmng_alloc(hvdev);
		if (rc != 0) {
			arg->rc = rc;
		} else {
			arg->rc = RC_SUCCESS;
		}
		break;
	default:
		rc = RC_INVALID_TYPE;
	}
	/* 実行結果を格納する */
	/*! enable、disableの場合、正常、エラーはarg->rcで判断する */
	respmng->result = arg->rc; /* 結果 */
/*P1010118 end */
	respmng->resp_payload_size = 0;   /* 結果詳細無 */		/*P0000009*/
	respmng->resp_payload = NULL;					/*P0000009*/

	/* ホストが接続が切れた場合はコマンド実行側のみを回復する仕様のため、
	 * 使用しない先頭の管理領域のバックアップを解放する。 
	 */
	if( hvdev->save_part_rplmng != NULL){
		kfree( hvdev->save_part_rplmng);
		hvdev->save_part_rplmng = NULL;
	}
	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	return 0;
}

/*P1010438 begin*/ 
/*# ********************************************************************
enableオペレーション時のvdev作成処理

返り値
 0  成功

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
int hvr_nwk_ope_enable_vdev_create(
	struct hvr_tcp_recvmsg_mng *respmng,
	struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	struct hvr_repli_enable_vdev_arg	*vdev_arg;
	struct hvr_base			*base;
	struct hvr_dsm_cluster		*dsm_cluster;
	struct hvr_vol_device		*hvdev;
	struct hvr_blkdev_timeout_ctrl	timeout_ctrl;	/* ブロックデバイス取得タイムアウト適応制御 *//*P1021520*/
	
	
	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;

	/* 要求内容(引数)を取得する */
	vdev_arg = (struct hvr_repli_enable_vdev_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);

	/* cluster_lock(write) */
	rc = hvr_dsm_w_lock(&dsm_cluster->cluster_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		goto err;
	}
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_cluster->cluster[HVR_DSM_MEM_LOCAL], 
		&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_cluster_entry));
/*P1020801 end*/
	
	/* タイムアウト制御を初期化 */
	timeout_ctrl.timeout_count = 0;				/*P1021520*/
	timeout_ctrl.current_timeout_ms = HVR_BLKDEV_GET_LONG_TIMEOUT_MS;	/*P1021520*/
	hvdev = hvr_vdev_create(vdev_arg->vdev_id, &timeout_ctrl);	/*P1021520*/

	if (hvdev != NULL) {
		/* updateする */
		dsm_cluster->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_cluster);
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
			goto err;
		}
	}
	hvr_dsm_w_unlock(&dsm_cluster->cluster_lock);
		
err:
	/* 実行結果を格納する */
	respmng->result = rc;     /* 結果 */
	respmng->resp_payload_size = 0;   /* 結果詳細無 */
	respmng->resp_payload = NULL;

	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	return 0;
}
/*P1010438 end*/ 

/* [要求元] addオペレーション実行/
   [要求先→要求元]オペレーション実行返信 */
int hvr_nwk_ope_add(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	struct hvr_repli_add_arg	*arg;
	struct hvr_vol_device		*hvdev;		/* 追加するボリューム */
	struct hvr_rpl_device		*hrdev;		/* 追加される擬似デバイス */
	char				*iobuf_ptr;	/* I/Oバッファアドレス */
	unsigned int			iobuf_size;	/* I/Oバッファサイズ */


	/* 要求内容(引数)を取得する */
	arg = (struct hvr_repli_add_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);

	/* 指定されたエイリアス名からhvdev構造体を取得する */
	hvdev = hvr_get_vdev_by_alias(arg->alias_name);
	if (hvdev == NULL) {
		respmng->result = RC_ENOENT_VOL;		/*P1020936*/
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
	}

	/* 指定された擬似デバイス名からhrdev構造体を取得する */
	hrdev = hvr_get_rdev_by_rpl_devname(arg->repli_name);
	if (hrdev == NULL) {
		respmng->result = RC_ENOENT_RPL;		/*P1020936*/
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
	}

	/* I/Oバッファ割り当て */
	iobuf_size = (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM);
	iobuf_ptr = (char *)kmalloc(iobuf_size, GFP_KERNEL);

	if (iobuf_ptr == NULL) {
		respmng->result = RC_ENOMEM;			/*P1020936*/
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
	}
	memset(iobuf_ptr, 0, iobuf_size);

	/* 処理(このホストで実行する処理を起動) */
	switch (arg->type) {
	case TYPE_VOL_ADD:
		rc = hvr_repli_add_main(arg,
				hrdev, hvdev, iobuf_ptr);
		break;
	case TYPE_VOL_REMOVE:
		rc = hvr_repli_remove_main(arg,
			hrdev, hvdev, iobuf_ptr);
		break;
	case TYPE_VOL_REMOVE_DATA:
		/* removeにより不要となる情報を削除 */
		rc = hvr_ioctl_add_remove_self_data_set(
			hrdev,
			hvdev,
			TYPE_VOL_REMOVE_DATA);
		arg->rc = rc;
		break;
	case TYPE_VOL_ADD_DATA:
		/* addにより必要となる情報を追加 */
		rc = hvr_ioctl_add_remove_self_data_set(
			hrdev,
			hvdev,
			TYPE_VOL_ADD_DATA);
		arg->rc = rc;
		break;
	default:
		respmng->result = RC_EINVAL;			/*P1020936*/
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
	}

	/* 実行結果を格納する */
	respmng->result = arg->rc;
	respmng->resp_payload_size = 0; 
	respmng->resp_payload = NULL;

	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	kfree(iobuf_ptr);
	return 0;
}

/* [要求元] create実行/
   [要求先→要求元]オペレーション実行返信 */
int hvr_nwk_ope_create(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	struct hvr_repli_create_arg	*arg;
	struct hvr_vol_device		*hvdev1;	/* 指定されたhvdev1 */
	struct hvr_vol_device		*hvdev2;	/* 指定されたhvdev2 */
	char			*iobuf_ptr;		/* I/Oバッファアドレス */
	int			iobuf_size;		/* I/Oバッファサイズ */
	
	rc = 0;
	
	/* 要求内容(引数)を取得する */
	arg = (struct hvr_repli_create_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);
	
	/* 指定されたエイリアス名からhvdev構造体を取得する */
	hvdev1 = hvr_get_vdev_by_alias(arg->devname0);
	if (hvdev1 == NULL) {
		respmng->result = RC_ENOENT_VOL;		/*P1020877*/
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
	}
	
	if (arg->devname1[0] != '\0') {
		hvdev2 = hvr_get_vdev_by_alias(arg->devname1);
/*P1020852 begin*/
		if (hvdev2 == NULL) {
			respmng->result = RC_ENOENT_VOL;	/*P1020877*/
			respmng->resp_payload_size = 0;
			respmng->resp_payload = NULL;
			hvr_tcp_send_response(respmng);
			return 0;
		}
/*P1020852 end*/
	} else {
		hvdev2 = NULL;
	}

	/* I/Oバッファ割り当て */
	iobuf_size = (sizeof(struct hvr_rplmng) * HVR_MNGAREA_NUM)
			 * HVR_RPL_MAX_DEV;
	iobuf_ptr = (char *)kmalloc(iobuf_size, GFP_KERNEL);
	if (iobuf_ptr == NULL) {
		respmng->result = RC_ENOMEM;			/*P1020877*/
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
	}
	memset(iobuf_ptr, 0, iobuf_size);

	/* レプリケーション擬似デバイスを作成する */
/*P1020852 begin*/
	if (arg->vol_num == 2) {
		rc = hvr_repli_create_main_2vol(arg, iobuf_ptr, hvdev1, hvdev2);
	} else if (arg->vol_num == 1) {
		rc = hvr_repli_create_main(arg, iobuf_ptr, hvdev1, hvdev2);
	} else {
		rc = RC_ERROR;					/*P1020877*/
	}
/*P1020852 end*/
	if (rc != 0) {
		pr_transp_err("call hvr_nwk_ope_config_single: rpl create err\n");
	}

	kfree(iobuf_ptr);
	/* 実行結果を格納する */
	respmng->result = rc;     /* 結果 */
	respmng->resp_payload_size = 0;   /* 結果詳細無 */
	respmng->resp_payload = NULL;

	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	return 0;
}

/*P1010438 begin*/ 
/*# ********************************************************************
configオペレーション時のvdev作成処理

返り値
 0  成功

ロック
 必須条件:	無し
 確保解放:	hvr_dev_reg.reg_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
int hvr_nwk_ope_config_vdev_create(
	struct hvr_tcp_recvmsg_mng *respmng,
	struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	struct hvr_repli_config_vdev_create_arg	*arg;		/*P1021314*/

	/* 要求内容(引数)を取得する */
	arg = (struct hvr_repli_config_vdev_create_arg *)	/*P1021314*/
	    ((char *)hdr + HVR_TCP_PKT_HDR_SZ);			/*P1021314*/

	rc = hvr_config_vdev_all(arg->is_reconnect);

	/* 実行結果を格納する */
	respmng->result = rc;     /* 結果 */
	respmng->resp_payload_size = 0;   /* 結果詳細無 */
	respmng->resp_payload = NULL;

	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	return 0;
}
/*P1010438 end*/ 

/*P1010569 begin */
/*# ********************************************************************
configオペレーションによるhvdev->rplmng上の管理領域のキャッシュ情報の
作成/更新要求を処理する

返り値
 0  成功

ロック
 必須条件:	無し
 確保解放:	hvr_dev_reg.reg_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
int hvr_nwk_ope_config_update_rplmng_cache(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	struct hvr_vol_device	*hvdev;
	struct hvr_repli_config_update_rplmng_cache_arg	*arg;

	rc = 0;

	/* 要求内容(引数)を取得する */
	arg = (struct hvr_repli_config_update_rplmng_cache_arg *)
			((char *)hdr + HVR_TCP_PKT_HDR_SZ);
	hvdev = hvr_get_vdev_by_id(arg->hvdev_id);

	if (hvdev == NULL) {
		rc = RC_ENOENT_VOL;
		goto err;
	}

	if (hvdev->rplmng == NULL) {
		rc = hvr_repli_rplmng_alloc(hvdev);
		if (rc != 0) {
			goto err;
		}
	}

	memcpy(hvdev->rplmng, &arg->rplmng, sizeof(struct hvr_rplmng));

err:
	/* 実行結果を格納する */
	respmng->result = rc;     /* 結果 */
	respmng->resp_payload_size = 0;   /* 結果詳細無 */
	respmng->resp_payload = NULL;

	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	return 0;
}
/*P1010569 end */

/*P1021413 begin */
/*# ********************************************************************
[要求元] config_single実行/
[要求先→要求元]オペレーション実行返信 

返り値
 0  成功

ロック
 必須条件:	無し
 確保解放:	hvr_dev_reg.reg_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 本関数は要求元ホストに「respmng->result」で以下を応答する。

 0	:成功(擬似デバイスを新規構成した。または作成済み)  
	[config/create共通]
 RC_RECFG_RE_RDEV_ALREADY
	:成功で、擬似デバイスが既に構成済み
	[reconnectのみ]
 RC_RECFG_RE_RDEV_CREATED_AND_UPDATED_IOSEQ
	:成功で、擬似デバイスを作成し、既存の擬似デバイスの(completed_ioseq)で、
	IOシーケンス番号(ioseq/completed_ioseq)を更新した
	[reconnectのみ]
 RC_RECFG_RE_RDEV_ERR_SPLITBRAIN
	:エラー、既存の擬似デバイスのioseqからsplit-brainの可能性を検出
	[reconnectのみ]
 -errno :エラー、hvr_repli_rplmng_allocでkmallocに失敗した場合
 	[config/reconnect/create共通]
 -1     :エラー、hvr_alloc_rpl_device関数でhrdevの割り当てに失敗
	[config/reconnect/create共通]

***********************************************************************/
/*P1021413 end */
int hvr_nwk_ope_config_single(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	struct hvr_repli_config_single_arg	*arg;
	struct hvr_vol_device		*hvdev1;	/* config対象hvdev1 */
	struct hvr_vol_device		*hvdev2;	/* config対象hvdev2 */
	struct hvr_rpl_device		*hrdev;		/* configした擬似デバイス */
	unsigned long			irq;		/* 割り込みフラグ *//*P1021329*/
	
	rc = 0;
	
	/* 要求内容(引数)を取得する */
	arg = (struct hvr_repli_config_single_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);

/*P1021203 begin*/
	/* 既に擬似デバイスが構成済みの場合はスキップする
	 * 再接続時の動作:
	 * - 相手ホストで既に構成済み → スキップして正常終了
	 * - 相手ホストで未構成 → 構成を実行
	 * 補足:
	 * - OS停止からの再接続 → 未構成のため構成実行
	 * - ネットワーク障害からの再接続 → 構成済みのためスキップ
	 */
	hrdev = hvr_get_rdev_by_rpl_devname(arg->rpl_name);
/*P1021413 begin */
	/* config/createから呼び出された場合は作成前なのでhrdevは必ずNULLになる */
	if (hrdev != NULL && arg->is_reconnect == 1) {
		if (hrdev->ioseq == arg->ioseq &&
		    hrdev->completed_ioseq == arg->completed_ioseq) {
			/* 相手ホストの補正後のIOシーケンス番号と一致しているため、
			 * スプリットブレインの可能性がある
			 */
			respmng->result = RC_RECFG_RE_RDEV_ERR_SPLITBRAIN;
		} else {
			/* 構築済みのためスキップ(reconnect用の戻り値を返す)*/
			respmng->result = RC_RECFG_RE_RDEV_ALREADY;
		}
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
	}
/*P1021413 end */
/*P1021203 end*/

	/* 指定されたエイリアス名からhvdev構造体を取得する */
/*P1010560 begin*/
	if (arg->alias1[0] != '\0') {
		hvdev1 = hvr_get_vdev_by_alias(arg->alias1);
	} else {
		hvdev1 = NULL;
	}
/*P1010560 end*/

/*P1010560 delete*/
	
	if (arg->alias2[0] != '\0') {
		hvdev2 = hvr_get_vdev_by_alias(arg->alias2);
	} else {
		hvdev2 = NULL;
	}
	
	/* 管理領域の情報をhvdev内にコピーする */
	if (hvdev1 != NULL) {
		if (hvdev1->rplmng == NULL) {
			rc = hvr_repli_rplmng_alloc(hvdev1);
			if (rc != 0) {
				goto err;
			}
		}
		
		memcpy(hvdev1->rplmng,
		       &arg->rplmng1,
		       sizeof(struct hvr_rplmng));
	}
	if (hvdev2 != NULL) {
		if (hvdev2->rplmng == NULL) {
			rc = hvr_repli_rplmng_alloc(hvdev2);
			if (rc != 0) {
				goto err;
			}
		}
		
		memcpy(hvdev2->rplmng,
		       &arg->rplmng2,
		       sizeof(struct hvr_rplmng));
	}

	/* レプリケーション擬似デバイスを構成する
	 * 再接続時はDSM更新をスキップする
	 */
	hrdev = hvr_alloc_rpl_device(arg->rpl_name,
					hvdev1, hvdev2,
					arg->rdev_id,
					arg->is_reconnect);	/*P1021203*/

	if (hrdev == NULL) {
		rc = -1;
		pr_transp_err("call hvr_nwk_ope_config_single: rpl create err\n");
	}

/*P1021329 begin */
	/* 再接続時は要求元ホストのIOシーケンス番号でhrdevを初期化する */
	if (hrdev != NULL && arg->is_reconnect == 1) {
		spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
		hrdev->ioseq = arg->ioseq;
		hrdev->completed_ioseq = arg->completed_ioseq;
		spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
	}
/*P1021329 end */

err:
/*P1021391 begin */
	if (rc == 0 && arg->is_reconnect == 1) {	/*P1021413*/
		/* 再接続で構成した場合は、IOシーケンス番号の同期が必要であることを通知する */	/*P1021413*/
		respmng->result = RC_RECFG_RE_RDEV_CREATED_AND_UPDATED_IOSEQ;		/*P1021413*/
	} else {
		/* 実行結果を格納する */
		respmng->result = rc;
	}
/*P1021391 end */
	respmng->resp_payload_size = 0;   /* 結果詳細無 */		/*P0000009*/
	respmng->resp_payload = NULL;					/*P0000009*/

	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	return 0;
}

/*P1010118 begin*/
/*# ****************************************************************************
リモート側のレプリケーション用擬似デバイスを削除する

返り値
 0			正常終了
 -ENODEV		異常終了：指定された擬似デバイスが存在しない
 
ロック
 必須条件:	無し
 確保解放:	reg_lock、hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_nwk_ope_unconfig_single(
	struct hvr_tcp_recvmsg_mng *respmng, 
	struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	unsigned long		irq;
	struct hvr_rpl_device	*hrdev;
				/*! 削除する擬似デバイスのhrdevアドレス*/
	struct hvr_repli_unconfig_single_arg	*arg;
	struct hvr_base			*base;
	struct hvr_dsm_rdev		*dsm_rdev;
	int				rc;
	
	
	/* 要求内容(引数)を取得する */
	arg = (struct hvr_repli_unconfig_single_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);
	
	/* 指定された擬似デバイス名からhrdev構造体を取得する */
	hrdev = hvr_get_rdev_by_rpl_devname(arg->rpl_name);
	if (hrdev == NULL) {
		pr_transp_err("call hvr_nwk_ope_unconfig_single: ENODEV\n");
		respmng->result = RC_ENOENT_RPL;	/*P1020936*/
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
	}
	
	/* 擬似デバイスのロック確保 */
	spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
	/* rpl_dev_lock(read) */
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
	
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
/*P1020936 begin*/
		respmng->result = RC_DSM_ERR;
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
/*P1020936 end*/
	}
	
	/* 擬似デバイスがopenされていたらエラー終了する */
	rc = hvr_check_dsm_open_count(hrdev);
	hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
	if (rc != 0) {
		pr_transp_err("call hvr_nwk_ope_unconfig_single: EBUSY\n");
		respmng->result = RC_BUSY;		/*P1020936*/
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
	}
	
	/* レプリケーション擬似デバイスを削除する */
	rc = hvr_unconfig_rpl_device(hrdev);
	if (rc != 0) {
		respmng->result = rc;			/*P1020936*/
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
	}
	
	/* 実行結果を格納する */
	respmng->result = 0;      /* 結果 */
	respmng->resp_payload_size = 0;   /* 結果詳細無 */
	respmng->resp_payload = NULL;

	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	return 0;
}
/*P1010118 end*/


/* [要求元] onlineオペレーション実行/
   [要求先→要求元]オペレーション実行返信 */
int hvr_nwk_ope_online(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	struct hvr_repli_online_arg	*arg;
	struct hvr_rpl_device		*hrdev;		/* onlineする擬似デバイス */
	unsigned long		irq;
	struct hvr_base *base;			/* base構造体 */

	rc = 0;						/*P1010563*/

	/* 要求内容(引数)を取得する */
	arg = (struct hvr_repli_online_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);
	
	/* 指定されたデバイス名からhrdev構造体を取得する */
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	hrdev = hvr_get_rdev_by_rpl_devname(arg->repli_name);
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
	if (hrdev == NULL) {
		rc = RC_ENOENT_RPL;			/*P1020936*//*P1020970*/
		arg->rc = RC_ENOENT_RPL;		/*P1020970*/
		pr_transp_err("call hvr_nwk_ope_online: rpl nodev\n");
		goto err_online;
	}

	base = hvr_get_hvr_base();
	switch (arg->type) {
	case TYPE_ONLINE:
	case TYPE_ONLINE_FORCE:
	case TYPE_RE_ONLINE:
		rc = hvr_repli_online_main(hrdev, arg);
		break;
	case TYPE_ONLINE_LOCK_CHG:
		rc = hvr_dsm_set_rpl_dev_lock_host(&base->dsm_table->dsm_rdev[hrdev->id]);
		if (rc != 0) {
			arg->rc = RC_DSM_ERR;
		}
		break;
	case TYPE_OFFLINE_LOCK_CHG:
		hvr_dsm_set_cluster_leader(&base->dsm_table->dsm_rdev[hrdev->id].rpl_dev_lock);
		break;
	case TYPE_REFRESH_IOSEQ:				/*P1020726*/
		rc = hvr_refresh_rpl_dev_ioseq(hrdev, arg);	/*P1020726*/
		break;						/*P1020726*/
	default:
		respmng->result = RC_EINVAL;			/*P1020936*/
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
	}

err_online:
	/* 実行結果を格納する */
/*P1010563 begin*/
	respmng->result = RC_SUCCESS;
	if (rc != 0) {
		respmng->result = rc;
	} else if (arg->rc != RC_SUCCESS &&
		   arg->rc != RC_ONLINE_SUCC_SPLIT_STALE &&	/*P1010614*//*P1020969*/
		   arg->rc != RC_ONLINE_SUCC_DIRTY_STALE) {	/*P1020969*/
		respmng->result = arg->rc;
	}
/*P1010563 end*/
	respmng->resp_payload_size = 0;   /* 結果詳細無 */			/*P0000009*/
	respmng->resp_payload = NULL;					/*P0000009*/

	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	return 0;
}



/*P1010118 begin */
/*# ****************************************************************************
リモート側hvrrepli -o offlineオペレーションの実行

返り値
 0			正常終了
 -ENODEV		異常終了：指定された擬似デバイスが存在しない
 
ロック
 必須条件:	無し
 確保解放:	reg_lock、hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_nwk_ope_offline(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	struct hvr_repli_remote_online_arg	*arg;
	struct hvr_rpl_device			*hrdev;		/* offlineする擬似デバイス */
	unsigned long				irq;
	
	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	int			dsm_host_id;

	
	/* 要求内容(引数)を取得する */
	arg = (struct hvr_repli_remote_online_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);
	
	/* 指定されたrpl_device_idからhrdev構造体を取得する */
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	hrdev = hvr_dev_reg.hvr_rdev_regs[arg->rpl_device_id];
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
	
	if (hrdev == NULL) {
		rc = -ENODEV;
		pr_transp_err("call hvr_nwk_ope_offline: rpl nodev\n");
		goto err_offline;
	}
	/* レプリケーション擬似デバイスをoffline状態にする */
	/* rpl_dev_lock(write) */
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];
	
	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		rc = -EBUSY;
		goto err_offline;
	}
	dsm_host_id = hvr_get_dsm_host_by_hostname(base->self_host.hostname, hrdev->id);
	if (dsm_host_id == -1) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		rc = -EFAULT;
		goto err_offline;
	}
/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/

	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rdev_each_host[dsm_host_id].activity = HVR_RPL_ACT_OFFLINE;

	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		rc = -EIO;
		goto err_offline;
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
	
	rc = 0;

err_offline:
	/* 実行結果を格納する */
	respmng->result = rc;     /* 結果 */
	respmng->resp_payload_size = 0;   /* 結果詳細無 */
	respmng->resp_payload = NULL;

	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	return 0;
}

/*P1010123 begin*/
/*# ****************************************************************************
ネットワーク経由で受領したhvrrepli -o syncオペレーションの実行

返り値
 0:		正常終了
 -ENODEV:	異常終了：指定された擬似デバイスが存在しない
 
ロック
 必須条件:	無し
 確保解放:	reg_lock、hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_nwk_ope_sync(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	struct hvr_repli_sync_arg	*arg;
	struct hvr_rpl_device		*hrdev;
	unsigned long			irq;
	
	/* 要求内容(引数)を取得する */
	arg = (struct hvr_repli_sync_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);

	/* 指定された擬似デバイス名からhrdev構造体を取得する */
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	hrdev = hvr_get_rdev_by_rpl_devname(arg->repli_name);
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);

	if (hrdev == NULL) {
		rc = RC_ENOENT_RPL;			/*P1020936*/
		pr_transp_err("call hvr_nwk_ope_sync: rpl nodev\n");
		goto err_sync;
	}

	rc = 0;
	switch (arg->type) {
	case TYPE_SYNC_START:
		/* FALLTHROUGH */
	case TYPE_SYNC_CONT:
		break;
	default:
		rc = RC_INVALID_TYPE;
		break;
	}

	rc = hvr_repli_sync_main(arg, hrdev);

err_sync:
	/* 実行結果を格納する */
	respmng->result = rc;
	respmng->resp_payload_size = sizeof(struct hvr_repli_sync_arg);
	respmng->resp_payload = (char *)arg;
	
	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	return 0;
}
/*P1010123 end*/

/*P1010560 begin*/
/*# ****************************************************************************
リモート側のボリュームの情報を取得する

返り値
 0			正常終了
 -ENODEV		異常終了：指定されたデバイスが存在しない
 
ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_nwk_ope_get_vdev_info(
	struct hvr_tcp_recvmsg_mng *respmng, 
	struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	struct hvr_vol_device		*hvdev;
	struct hvr_repli_get_vdev_info_arg	*arg;
	int				rc;
	
	/* 要求内容(引数)を取得する */
	arg = (struct hvr_repli_get_vdev_info_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);
	
	/* 指定されたserial_numberからhvdev構造体を取得する */
	hvdev = hvr_get_vdev_by_vol_id_and_partition(arg->serial_number, arg->partition); /*P1021242*/
	if (hvdev == NULL) {
		pr_transp_err("call hvr_nwk_ope_get_vdev_info: ENODEV\n");
		respmng->result = -ENODEV;
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
	}
	
	if (arg->partition > 0) {
		rc = hvr_search_start_sector_parttion_from_bdev(
				hvdev->bdev, 
				arg->partition,
				&(arg->part_sec_start),
				&(arg->part_sec_size));
		if (rc != 0) {
			pr_transp_err("call hvr_nwk_ope_get_vdev_info: ENODEV\n");
			respmng->result = -ENODEV;
			respmng->resp_payload_size = 0;
			respmng->resp_payload = NULL;
			hvr_tcp_send_response(respmng);
			return 0;
		}
	} else {
		arg->capacity = get_capacity(hvdev->rq->disk);
	}
	
	memcpy(&arg->queue_limits, &hvdev->rq->limits, sizeof(struct queue_limits));

	/* 実行結果を格納する */
	respmng->result = 0;      /* 結果 */
	respmng->resp_payload_size = sizeof(struct hvr_repli_get_vdev_info_arg);
	respmng->resp_payload = (char *)arg;

	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	return 0;
}
/*P1010560 end*/
/*P1021566 begin*/
/*# ****************************************************************************
リモート側の擬似デバイスの制御グループ、アクセス制御情報を取得する。

返り値
 0			正常終了
 -ENODEV		異常終了：指定されたデバイスが存在しない
 
ロック
 必須条件:	無し
 確保解放:	hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_nwk_ope_get_cgpid_info(
	struct hvr_tcp_recvmsg_mng *respmng, 
	struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	unsigned long	irq;
	struct hvr_rpl_device			*hrdev;
	struct hvr_repli_get_cgpid_info_arg	*arg;
	struct hvr_t_nwk_ope_get_cgpid_info	trc_data1;
	
	
	memset(&trc_data1, 0, sizeof(trc_data1));
	/* 要求内容(引数)を取得する */
	arg = (struct hvr_repli_get_cgpid_info_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);
	
	strncpy(trc_data1.rpl_name, arg->rpl_name, 
		HVR_MAX_REPLI_DEVICENAME);
	
	/* 指定された擬似デバイス名からhrdev構造体を取得する */
	hrdev = hvr_get_rdev_by_rpl_devname(arg->rpl_name);
	if (hrdev == NULL) {
		trc_data1.line_num = __LINE__;
		trc_data1.rc = -ENODEV;
		hvr_global_trc(HVR_TRC_MAIN, 
		    HVR_T_NWK_OPE_GET_CGPID_INFO,
		    &trc_data1, sizeof(trc_data1));
		
		respmng->result = -ENODEV;
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
	}
	
	/* 擬似デバイスのロックを確保 */
	spin_lock_irqsave(&(hrdev->hrdev_lock), irq);
	
	/* 擬似デバイスの制御グループを取得 */
	arg->cgpid = hrdev->cgpid;
	
	/* 擬似デバイスが制御グループに属している場合、アクセス制御状態を取得 */
	if ((arg->cgpid >= 0) && (arg->cgpid < HVR_HAB_MAXCGPNUM)) {
		arg->acc_status = hrdev->rdev_cfg_value.acc_status;
	} else {
		/*! 制御グループに属していない場合は不当参照を防ぐため、-1を設定 */
		arg->acc_status = -1;
	}
	
	/* 擬似デバイスのロックを解放 */
	spin_unlock_irqrestore(&(hrdev->hrdev_lock), irq);
	
	trc_data1.line_num = __LINE__;
	trc_data1.rc = 0;
	trc_data1.cgpid = arg->cgpid;
	trc_data1.acc_status = arg->acc_status;
	hvr_global_trc(HVR_TRC_MAIN, 
	    HVR_T_NWK_OPE_GET_CGPID_INFO,
	    &trc_data1, sizeof(trc_data1));
	
	/* 実行結果を格納する */
	respmng->result = 0;      /* 結果 */
	respmng->resp_payload_size = sizeof(struct hvr_repli_get_cgpid_info_arg);
	respmng->resp_payload = (char *)arg;
	
	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	return 0;
}
/*P1021566 end*/


/* [要求元] 管理領域read実行/
   [要求先→要求元]オペレーション実行返信 */
int hvr_nwk_ope_mng_read(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	struct hvr_rpl_mng_transport	*arg;
	struct hvr_vol_device		*hvdev;	/* 有効化するボリューム */
	char *buffer;						/*P0000018*/
	
	/* 要求内容(引数)を取得する */
	arg = (struct hvr_rpl_mng_transport *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);

	/* 要求されたReadのサイズ分の領域を確保 */
	buffer = kmalloc(arg->buffer_size, GFP_KERNEL);		/*P0000018*/
	if (buffer == NULL) {					/*P0000018*/
		respmng->result = -ENOMEM;				/*P0000018*/
		respmng->resp_payload_size = 0;				/*P0000018*/
		respmng->resp_payload = NULL;				/*P0000018*/
		hvr_tcp_send_response(respmng);		/*P0000018*/
		return 0;					/*P0000018*/
	}							/*P0000018*/

	/* 指定されたエイリアス名からhsdrvl_device構造体を取得する */
	hvdev = hvr_get_vdev_by_alias(arg->alias);
/*P0000029 begin */
	if (hvdev == NULL) {
		respmng->result = -ENODEV;
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
	}
/*P0000029 end */

	/* リモートの管理領域読込は5sで打ち切る */		/*P1021069*/
	rc = hvr_rpl_mng_make_and_send_request_timeout(		/*P1021069*/
			hvdev,
			arg->lba,
			buffer,					/*P0000018*/
			arg->buffer_size,
			DMA_FROM_DEVICE,			/*P1021069*/
			HVR_SEC_IO_END_TO_MS);			/*P1021069*/

	/* 実行結果を格納する */
	respmng->result = rc;     /* 結果 */
	if (rc == 0) {						/*P0000018*/
		respmng->resp_payload_size = arg->buffer_size;		/*P0000018*/
		respmng->resp_payload = buffer;			/*P0000018*/
	} else {						/*P0000018*/
		respmng->resp_payload_size = 0;				/*P0000018*/
		respmng->resp_payload = NULL;				/*P0000018*/
	}							/*P0000018*/

	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);

	kfree(buffer);						/*P0000018*/
	return 0;
}

/* [要求元] 管理領域write実行/
   [要求先→要求元]オペレーション実行返信 */
int hvr_nwk_ope_mng_write(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	struct hvr_rpl_mng_transport	*arg;
	struct hvr_vol_device		*hvdev;	/* 有効化するボリューム */
	char *buffer;						/*P1020808*/
	
	/* 要求内容(引数)を取得する */
	arg = (struct hvr_rpl_mng_transport *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);
	
	/* 指定されたエイリアス名からhsdrvl_device構造体を取得する */
	hvdev = hvr_get_vdev_by_alias(arg->alias);
/*P0000029 begin */
	if (hvdev == NULL) {
		respmng->result = -ENODEV;
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
	}
/*P0000029 end */

/*P1020808 begin*/
	/* writeするサイズ分の領域を確保 */
	buffer = kmalloc(arg->buffer_size, GFP_KERNEL);
	if (buffer == NULL) {	
		respmng->result = -ENOMEM;
		respmng->resp_payload_size = 0;
		respmng->resp_payload = NULL;
		hvr_tcp_send_response(respmng);
		return 0;
	}
	memcpy(buffer, (char *)&arg->buffer, arg->buffer_size);
/*P1020808 end*/
	
	/* 処理(このホストで実行する処理を起動) */
	rc = hvr_rpl_mng_make_and_send_request(
			hvdev,
			arg->lba,
			buffer,					/*P1020808*/
			arg->buffer_size,
			DMA_TO_DEVICE);
	
	/* 実行結果を格納する */
	respmng->result = rc;     /* 結果 */
	respmng->resp_payload_size = 0;   /* 結果詳細無 */			/*P0000009*/
	respmng->resp_payload = NULL;					/*P0000009*/

	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	kfree(buffer);						/*P1020808*/
	return 0;
}

/*P1020808 begin*/
/*# ****************************************************************************
管理領域クリア要求の実行

返り値
 0:		正常終了
 -ENODEV:	異常終了：指定された擬似デバイスが存在しない
 
ロック
 必須条件:	無し
 確保解放:	reg_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_nwk_ope_mng_clear(
	struct hvr_tcp_recvmsg_mng *respmng,
	struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	struct hvr_rpl_mng_clear	*arg;
	struct hvr_vol_device		*hvdev;
	unsigned int 			clear_size; 
	char				*clear_buffer;
	unsigned long long		clear_lba;
	unsigned long long		clear_lba_last;
	
	
	/* 要求内容(引数)を取得する */
	arg = (struct hvr_rpl_mng_clear *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);
	
	/* 指定されたエイリアス名からhsdrvl_device構造体を取得する */
	hvdev = hvr_get_vdev_by_alias(arg->alias);
	if (hvdev == NULL) {
		rc = -ENODEV;
		goto err;
	}
	
	/* 指定された領域をクリアする */
	rc = hvr_clear_rplmng_area(hvdev, arg->clear_area, arg->lba);
	if (rc != 0) {
		rc = -EIO;
		goto err;
	}

err:
	/* 実行結果を格納する */
	respmng->result = rc;     /* 結果 */
	respmng->resp_payload_size = 0;   /* 結果詳細無 */
	respmng->resp_payload = NULL;

	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	return 0;
}
/*P1020808 end*/

/*# ****************************************************************************
リモートホストへのhvrsetparamオペレーションの実行

返り値
 0:		正常終了
 -ENODEV:	異常終了：指定された擬似デバイスが存在しない
 
ロック
 必須条件:	無し
 確保解放:	reg_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_nwk_ope_setparam(
	struct hvr_tcp_recvmsg_mng *respmng, 
	struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	struct hvr_param_setparam_arg	*arg;
	struct hvr_rpl_device		*hrdev;
	unsigned long			irq;
	char rpl_name[HVR_MAX_REPLI_DEVICENAME + 1];
	
	
	/* 要求内容(引数)を取得する */
	arg = (struct hvr_param_setparam_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);
	strncpy(rpl_name, arg->devname, HVR_MAX_REPLI_DEVICENAME);
	
	/* 指定された擬似デバイス名からhrdev構造体を取得する */
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	hrdev = hvr_get_rdev_by_rpl_devname(rpl_name);
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
	
	if (hrdev == NULL) {
		arg->rc = RC_ENOENT_RPL;		/*P1020936*/
		pr_transp_err("call hvr_nwk_ope_setparam: rpl nodev\n");
		goto err_setparam;
	}
	
	/* レプリケーション擬似デバイスの閉塞状態を変更する */
	rc = 0;
	switch (arg->type) {
	case TYPE_SETPARAM_RPL:
	case TYPE_SETPARAM_RPL_RESET:
		rc = hvr_setparam_rpl_main(hrdev, arg);
		break;
	default:
		arg->rc = RC_INVALID_TYPE;		/*P1020936*/
		break;
	}

err_setparam:
	/* 実行結果を格納する */
	respmng->result = arg->rc;			/*P1020936*/
	respmng->resp_payload_size = 0;
	respmng->resp_payload = NULL;
	
	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	return 0;
}




/*# ****************************************************************************
リモート側hvrrepli -o removeオペレーションの実行

返り値
 0			正常終了
 -ENODEV		異常終了：指定された擬似デバイス、VOLが存在しない
 
ロック
 必須条件:	無し
 確保解放:	reg_lock、hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_nwk_ope_remove(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int id;
	int rc;
	struct hvr_repli_remote_remove_arg	*arg;
	struct hvr_rpl_device			*hrdev;	/* removeする擬似デバイス */
	struct hvr_vol_device			*hvdev;	/* remove対象ボリューム   */
	unsigned long				irq;
	
	struct hvr_base		*base;
	struct hvr_dsm_rdev	*dsm_rdev;
	int			dsm_host_id;

	
	/* 要求内容(引数)を取得する */
	arg = (struct hvr_repli_remote_remove_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);
	
	/* 指定されたrpl_device_idからhrdev構造体を取得する */
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	hrdev = hvr_dev_reg.hvr_rdev_regs[arg->rpl_device_id];
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
	
	if (hrdev == NULL) {
		rc = -ENODEV;
		pr_transp_err("call hvr_nwk_ope_remove: rpl nodev\n");
		goto err_remove;
	}
	
	/* rpl_dev_lock(write) */
	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];

	rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
	if (rc != 0) {
		rc = -EBUSY;
		goto err_remove1;
	}
	dsm_host_id = hvr_get_dsm_host_by_hostname(base->self_host.hostname, hrdev->id);
	if (dsm_host_id == -1) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		rc = -EFAULT;
		goto err_remove1;
	}

	spin_lock_irqsave(&hrdev->hrdev_lock, irq);

	/* 除去するVOLが接続しているホスト上の
	 * 擬似デバイスがSECONDARY以外ならエラー
	 */
	if (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rdev_each_host[dsm_host_id].activity 	/*P1020800*/
			!= HVR_RPL_ACT_ONLINE_SECONDARY) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		rc = -ENODEV;
		pr_transp_err("call hvr_nwk_ope_remove: hvrR is not secondary.\n");
		goto err_remove;
	}

	/* レプリケーション用擬似デバイスの構造体内変数の更新 */
	rc = strncmp(arg->alias, hrdev->hvdevs[0]->alias, HVR_MAX_ALIASNAME);	/*P1010676*/
	if (rc == 0) {
		id = 0;
	} else {
		rc = strncmp(arg->alias, hrdev->hvdevs[1]->alias, HVR_MAX_ALIASNAME);	/*P1010676*/
		if (rc == 0) {
			id = 1;
		} else {
			/* 指定された擬似デバイスに属していないならエラー */
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
			rc = -ENODEV;
			pr_transp_err("call hvr_nwk_ope_remove: vol nodev\n");
			goto err_remove;
		}
	}

	hvdev = hrdev->hvdevs[id];				/*P1010676*/

/*P1020801 begin*/
	/* グローバル面をローカル面にコピーする */
	memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
		&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
		sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/

	/* レプリケーション擬似デバイスをoffline状態にする */
	/* hvrRの構造体内変数の更新 */
	hrdev->hvdevs[id] = NULL;				/*P1010676*/
//	hrdev->rinfo.activity = HVR_RPL_ACT_OFFLINE;
//	hrdev->rinfo.rpl_count = hrdev->rinfo.rpl_count - 1;
//	hrdev->rinfo.real_dev_status[id] = HVR_RPL_VOLSTATE_NONE;
//	hrdev->rinfo.all_data_unmatch_flag = HVR_RPL_UNMATCH_OFF; /*P1020734*/
	
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].all_data_unmatch_flag	/*P1020734*/
		= HVR_RPL_UNMATCH_OFF;				/*P1020734*/
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rdev_each_host[dsm_host_id].activity
		= HVR_RPL_ACT_OFFLINE;
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_count
		= dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].rpl_count - 1;
	dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].real_dev_status[id]
		= HVR_RPL_VOLSTATE_NONE;

	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

	/* localを更新しているのでupdateする */
	dsm_rdev->seqno++;
	rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
	if (rc != 0) {
		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
		rc = -EIO;
		goto err_remove1;
	}
	hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

	/* 除去するボリューム(EBS)の構造体内変数の更新 */
	hvdev->hrdev = NULL;

	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);	/*P1021245*/
	/* NVMeデバイスの構造体内変数の更新 */			/*P1021245*/
	hvr_unset_hrdev_from_hndev(hrdev, hvdev->hndev);	/*P1021245*/
	spin_lock_irqsave(&hrdev->hrdev_lock, irq);		/*P1021245*/

	rc = 0;

err_remove:
	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
err_remove1:
	/* 実行結果を格納する */
	respmng->result = rc;     /* 結果 */
	respmng->resp_payload_size = 0;   /* 結果詳細無 */
	respmng->resp_payload = NULL;

	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	return 0;
}


/*# ****************************************************************************
リモートホストへのhvrdevctl -o blockadeオペレーションの実行

返り値
 0:		正常終了
 -ENODEV:	異常終了：指定された擬似デバイスが存在しない
 
ロック
 必須条件:	無し
 確保解放:	reg_lock、hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_nwk_ope_blockade(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	struct hvr_devctl_blockade_arg	*arg;
	struct hvr_rpl_device		*hrdev;
	unsigned long			irq;
	struct hvr_base			*base;		/*P1010676*/
	struct hvr_dsm_rdev		*dsm_rdev;	/*P1010676*/
	
	/* 要求内容(引数)を取得する */
	arg = (struct hvr_devctl_blockade_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);
	
	/* 指定された擬似デバイス名からhrdev構造体を取得する */
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	hrdev = hvr_get_rdev_by_rpl_devname(arg->rpl_name);
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
	
	if (hrdev == NULL) {
		rc = -ENODEV;
		pr_transp_err("call hvr_nwk_ope_blockade: rpl nodev\n");
		goto err_blockade;
	}
	
	/* hrdev_lockロックを確保する */
//	spin_lock_irqsave(&hrdev->hrdev_lock, irq);
	
	/* レプリケーション擬似デバイスの閉塞状態を変更する */
	rc = 0;
	switch (arg->type) {
	case TYPE_BLOCKADE:
		break;
	default:
		rc = RC_INVALID_TYPE;
		break;
	}
	
/*P1010676 begin*/
	if (rc == 0) {
		/* rpl_dev_lock(write) */
		base = hvr_get_hvr_base();
		dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];

		rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
		if (rc != 0) {
			rc = -EBUSY;
			goto err_blockade;
		}
/*P1020801 begin*/
		/* グローバル面をローカル面にコピーする */
		memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
			&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
			sizeof(struct hvr_dsm_rdev_entry));
/*P1020801 end*/

		/* 指定された擬似デバイスの閉塞状態を変更する */
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].blockade = HVR_RPL_BLOCKADE;	/*P1021193*/

		/* localを更新しているのでupdateする */
		dsm_rdev->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
		if (rc != 0) {
			/* エラー終了 */
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
			rc = -EIO;
			goto err_blockade;
		}

		spin_lock_irqsave(&hrdev->hrdev_lock, irq);	/*P1021193*/
		hrdev->self_blockade = HVR_RPL_BLOCKADE; 	/*P1021193*/
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);	/*P1021193*/

		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
	}
/*P1010676 end */
	/* hrdev_lockロックを解放する */
//	spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

err_blockade:
	/* 実行結果を格納する */
	respmng->result = rc;
	respmng->resp_payload_size = 0;
	respmng->resp_payload = NULL;
	
	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	return 0;
}

/*P1021193 begin*/
/*# ****************************************************************************
リモートホストへのhvrdevctl -o unblockadeオペレーションの実行

返り値
 0:		正常終了
 -ENODEV:	異常終了：指定された擬似デバイスが存在しない
 -EBUSY:	異常終了：DSMのロック確保に失敗した
 -EIO:		異常終了：DSMや管理領域の更新・参照に失敗した
 
ロック
 必須条件:	無し
 確保解放:	reg_lock、hrdev_lock、rpl_dev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_nwk_ope_unblockade(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	int succ_rc;
	struct hvr_devctl_blockade_arg	*arg;
	struct hvr_rpl_device		*hrdev;
	unsigned long			irq;
	struct hvr_base			*base;
	struct hvr_dsm_rdev		*dsm_rdev;
	int				dsm_host_id;
	struct hvr_t_nwk_ope_unblockade	trc_data1;


	memset(&trc_data1, 0, sizeof(trc_data1));
	trc_data1.line_num = __LINE__;
	succ_rc = 0;

	/* 要求内容(引数)を取得する */
	arg = (struct hvr_devctl_blockade_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);

	/* 指定された擬似デバイス名からhrdev構造体を取得する */
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	hrdev = hvr_get_rdev_by_rpl_devname(arg->rpl_name);
	trc_data1.hrdev = hrdev;
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);

	if (hrdev == NULL) {
		trc_data1.line_num = __LINE__;
		rc = -ENODEV;
		goto err_unblockade;
	}

	/* レプリケーション擬似デバイスの閉塞状態を変更する */
	rc = 0;
	trc_data1.type = arg->type;
	switch (arg->type) {
	case TYPE_UNBLOCKADE:
		break;
	default:
		trc_data1.line_num = __LINE__;
		rc = -EINVAL;
		goto err_unblockade;
	}

	base = hvr_get_hvr_base();
	dsm_rdev = &base->dsm_table->dsm_rdev[hrdev->id];

	/* rpl_dev_lock(read) */
	rc = hvr_dsm_r_lock(&dsm_rdev->rpl_dev_lock, HVR_R_LOCK_TIMEOUT, 0);
	if (rc != 0) {
		trc_data1.line_num = __LINE__;
		rc = -EBUSY;
		goto err_unblockade;
	}

	spin_lock_irqsave(&hrdev->hrdev_lock, irq);

	trc_data1.self_blkd = hrdev->self_blockade;
	trc_data1.dsm_blkd = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade;

	/* 閉塞状態であれば閉塞解除処理を実施する */
	if ((hrdev->self_blockade == HVR_RPL_BLOCKADE) ||
	    (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].blockade == HVR_RPL_BLOCKADE)) {

		/* dsm_host_idを取得 */
		dsm_host_id = hvr_get_dsm_host_by_hostname(
			base->self_host.hostname, hrdev->id);
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

		if (dsm_host_id == -1) {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
			trc_data1.line_num = __LINE__;
			rc = -EBUSY;
			goto err_unblockade;
		}

		trc_data1.activity = dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].
			rdev_each_host[dsm_host_id].activity;
		trc_data1.rpl_status = 
			dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status;
		trc_data1.rpl_count = 
			dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count;

		/* on-Priかつsync状態かつ2vol構成であれば
		 * dirtyレコードを差分bmに変換し、stale化する
		 */
		if ((dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].
			rdev_each_host[dsm_host_id].activity
				== HVR_RPL_ACT_ONLINE_PRIMARY) &&
		    (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_status
			== HVR_RPL_STATE_SYNC)                 &&
		    (dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL].rpl_count == 2)) {

			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);

			/* dirtyレコードを差分bmに変換 */
			rc = hvr_devctl_unblk_conv_dirty_to_bitmap(hrdev, 0);	/*P1021400*/
			if (rc == RC_UNBLK_SUCC_DIRTY_STALE) {
				/* dirtyが有ってstale化したことを
				 * 成功時の終了コードに保持しておく
				 */
				succ_rc = RC_UNBLK_SUCC_DIRTY_STALE;
			} else if (rc != 0) {
				trc_data1.line_num = __LINE__;
				rc = -EIO;
				goto err_unblockade;
			}

		} else {
			hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
		}

		/* rpl_dev_lock(write) */
		rc = hvr_dsm_w_lock(&dsm_rdev->rpl_dev_lock, HVR_W_LOCK_TIMEOUT);
		if (rc != 0) {
			trc_data1.line_num = __LINE__;
			rc = -EBUSY;
			goto err_unblockade;
		}
		/* グローバル面をローカル面にコピーする */
		memcpy(&dsm_rdev->rdev[HVR_DSM_MEM_LOCAL], 
			&dsm_rdev->rdev[HVR_DSM_MEM_GLOBAL], 
			sizeof(struct hvr_dsm_rdev_entry));

		/* 指定された擬似デバイスの閉塞状態を変更する */
		dsm_rdev->rdev[HVR_DSM_MEM_LOCAL].blockade = HVR_RPL_UNBLOCKADE;

		/* localを更新しているのでupdateする */
		dsm_rdev->seqno++;
		rc = hvr_dsm_update((struct hvr_dsm_common *)dsm_rdev);
		if (rc != 0) {
			hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);
			trc_data1.line_num = __LINE__;
			rc = -EIO;
			goto err_unblockade;
		}

		spin_lock_irqsave(&hrdev->hrdev_lock, irq);
		hrdev->self_blockade = HVR_RPL_UNBLOCKADE;
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);

		hvr_dsm_w_unlock(&dsm_rdev->rpl_dev_lock);

		/* 成功。dirtyが有ってstale化したパスもあるため
		 * 保持している成功時の終了コードをrcに設定
		 */
		rc = succ_rc;
	} else {
		spin_unlock_irqrestore(&hrdev->hrdev_lock, irq);
		hvr_dsm_r_unlock(&dsm_rdev->rpl_dev_lock);
	}

err_unblockade:
	/* 実行結果を格納する */
	respmng->result = rc;
	respmng->resp_payload_size = 0;
	respmng->resp_payload = NULL;

	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);

	/* トレースを出力 */
	trc_data1.rc = rc;
	hvr_global_trc(HVR_TRC_MAIN, 
	    HVR_T_NWK_OPE_UNBLOCKADE,
	    &trc_data1, sizeof(trc_data1));
	return 0;
}
/*P1021193 end*/

/*P1020848 begin*/ 
/*# ****************************************************************************
setaliasでリモートホストでのhvdev構造体の情報更新、削除

返り値
 0:		正常終了
 -ENODEV:	異常終了：指定された擬似デバイスが存在しない
 
ロック
 必須条件:	無し
 確保解放:	reg_lock、hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_nwk_ope_setalias(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr)
{
	int rc;
	int i;
	unsigned long	irq;
	struct hvr_base		*base;
	struct hvr_dsm_cluster	*dsm_cluster;
	struct hvr_vol_device	*hvdev;
	
	/* cluster_lock(read) */
	base = hvr_get_hvr_base();
	dsm_cluster = &base->dsm_table->dsm_cluster;
	rc = hvr_dsm_r_lock(&dsm_cluster->cluster_lock, 
			    HVR_R_LOCK_TIMEOUT, 0);
	
	if (rc != 0) {
		rc = RC_DSM_ERR;				/*P1020936*/
		goto err_setalias;
	}

	/* hvdev構造体の情報がDSMの定義と一致するかチェック */
	
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
		if (hvr_dev_reg.hvr_vdev_regs[i] == NULL) {
			continue;
		}
		
		hvdev = hvr_dev_reg.hvr_vdev_regs[i];
		
		/* DSM定義の対象のvdev_idが使用されていない場合、
		   hvdev構造体も削除する */
		if (dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_ids[i]
			== HVR_DEV_ID_IN_UNUSE) {
			
			if (hvdev->rplmng != NULL) {
				kfree(hvdev->rplmng);
			}
			hvr_dev_reg.hvr_vdev_regs[i] = NULL;
			kfree(hvdev);
			continue;
		}

/*P1020899 begin*/
		/* DSMで使用されている場合でも、model_name,volume_id,partitionの
		 * いずれかの定義が変更されている場合はhvdevを削除する。*/
		if ((strncmp(hvdev->model_name,
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[i].model_name,
			HVR_MAX_MODELNANE) != 0) ||
		    (strncmp(hvdev->serial_number,
			dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[i].serial_number,
			HVR_MAX_VOLUME_ID) != 0) ||
		    hvdev->partition != dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[i].partition) {
			if (hvdev->rplmng != NULL) {
				kfree(hvdev->rplmng);
			}
			hvr_dev_reg.hvr_vdev_regs[i] = NULL;
			kfree(hvdev);
			continue;
		}
/*P1020899 end*/

		/* DSMで使用されている場合は、alias名が変更されている
		   可能性があるので、DSMの情報でhvdevを更新する */
		if (strncmp(hvdev->alias,
			    dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[i].alias,
			    HVR_MAX_ALIASNAME) != 0) {
			
			strncpy(hvdev->alias,
				dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL].vdev_dsm[i].alias,
				HVR_MAX_ALIASNAME);
			hvdev->alias[HVR_MAX_ALIASNAME] = '\0';
		}
	}

/*P1021245 begin*/
	/* 更新済みのDSMの情報からhndevの一覧を更新 */
	rc = hvr_setalias_update_ndev_reg(
		&dsm_cluster->cluster[HVR_DSM_MEM_GLOBAL]);
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
	hvr_dsm_r_unlock(&dsm_cluster->cluster_lock);
	if (rc != 0) {
		goto err_setalias;
	}
/*P1021245 end*/
	
err_setalias:
	/* 実行結果を格納する */
	respmng->result = rc;
	respmng->resp_payload_size = 0;
	respmng->resp_payload = NULL;
	
	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	return 0;
}
/*P1020848 end*/ 

/*P1021203 begin*/
/*# ****************************************************************************
reconnectオペレーション実行時にリーダーホストからコマンド結果を受け取る

返り値
 0:		正常終了
 -ENODEV:	異常終了：指定された擬似デバイスが存在しない
 
ロック
 必須条件:	無し
 確保解放:	reg_lock、hrdev_lock
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 なし
*******************************************************************************/
int hvr_nwk_ope_reconnect(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr)
{
/*P1021366 delete*/
	struct hvr_clu_reconnect_arg	*arg;
	struct hvr_connection		*conn;
	int rc;
	
/*P1021366 delete*/
	conn = respmng->conn;
	
	rc = 0;

	/* ペイロードの先頭アドレスを取得する */
	arg = (struct hvr_clu_reconnect_arg *)((char *)hdr + HVR_TCP_PKT_HDR_SZ);

	if (arg->reader_host == 1) {
		rc = RC_EINVAL;
	} else {
		/* コマンド実行結果をコピー */
		conn->reconnect_rc = arg->reconnect_rc;

		/* 待ちを解除 */
		complete(&conn->reconnect_wait);
	} 
	
	/* 実行結果を格納する */
	respmng->result = rc;
	respmng->resp_payload_size = 0;
	respmng->resp_payload = NULL;
	
	/* 実行結果を要求元へ返答 */
	hvr_tcp_send_response(respmng);
	
	return 0;
}
/*P1021203 end*/
