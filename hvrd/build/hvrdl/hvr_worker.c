/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

#include <linux/kthread.h>

#include "hvr_protocol.h"
#include "hvr_transport.h"
#include "hvr_base.h"
#include "hvr_trace.h"
#include "hvr_trace_data.h"
#include "hvr_timer.h"

#include "libhvrdl.h"				/*P1021340*/

#define pr_woker_err(fmt, args...) \
	pr_err("hvrdl: worker-%05d: " fmt, __LINE__, ## args)

#define HVR_RECV_PKT_WORKER_THRESHOLD 8		/*P1021250*/

/*# ****************************************************************************
HVRスレッド初期化処理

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
void hvr_thread_init(
	struct hvr_thread *th,
	struct hvr_host *self,
	const char *name)
{
	strncpy(th->name, name, HVR_MAX_THREAD_NAME);
	th->name[HVR_MAX_THREAD_NAME - 1] = '\0';
	th->host = self;
}

/*# ****************************************************************************
CPU数分のワーカーを確保し初期設定する

返り値
 1以上:   確保したスレッドの個数
 -ENOMEM: 確保失敗。

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 base構造体の初期化中に実行するため、base_lockは不要
*******************************************************************************/
int hvr_init_workers(
	struct hvr_worker_mng *wkmng,	/* ワーカーの管理用構造体のアドレス */
	char *thname_prefix)		/* スレッドの名前の先頭部分 */
{
	int i;
	int cpu;
	struct hvr_thread *th;

	/* 全CPU分のスレッドのメモリ領域を確保*/
	wkmng->th = kmalloc(
		sizeof(struct hvr_thread) * nr_cpu_ids, GFP_KERNEL);
	if (wkmng->th == NULL) {
		pr_woker_err("Failed to memory allocation.\n");
		return -ENOMEM;
	}

	init_waitqueue_head(&wkmng->task_waitq);
	INIT_LIST_HEAD(&wkmng->task_head);
	spin_lock_init(&wkmng->task_lock);

	/* 全CPU分のスレッドの情報を初期設定*/
	i = 0;
	for_each_possible_cpu(cpu) {
		th = &wkmng->th[i];
		snprintf(th->name, HVR_MAX_THREAD_NAME, "%s%03d", thname_prefix, i);
		th->name[HVR_MAX_THREAD_NAME - 1] = '\0';
		th->host = NULL;
		i++;
	}
	return i;
}

/*# ****************************************************************************
処理用ワーカーを全CPU分起動

返り値
 1以上:   確保したスレッドの個数
 -ENOMEM: 確保失敗。

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
  base構造体のリソース初期化中のため、baseロックは不要
*******************************************************************************/
int hvr_run_workers(
	struct hvr_thread *ths,
	int count,		
	int (*threadfn)(void *data))
{
	struct hvr_thread *th;
	int cpu;
	int i;

	i = 0;
	for_each_possible_cpu(cpu) {
		th = &ths[i];
		
		/* スレッド生成*/
		th->task = kthread_create(threadfn, th, th->name);
		if (IS_ERR(th->task)) {	/*P1021479*/
			pr_woker_err("kthread_create failed.");
			return -EINVAL;
		}
		/* cpuにバインド */
		// kthread_bind(th->task, cpu);
		i++;
	}

	/* スレッド起動 */
	for (i = 0; i < count; i++) {
		th = &ths[i];
		th->state = HVR_THREAD_RUNNING;
		wake_up_process(th->task);
	}
	return 0;
}

/*# ****************************************************************************
ワーカーを全停止する

返り値
 なし

ロック
 必須条件:      無し
 確保解放:      base_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
void hvr_stop_workers(
	struct hvr_worker_mng *wkmng,	/* ワーカー管理用構造体のアドレス */
	int count)			/* 確保済みのワーカーの個数 */
{
	struct hvr_base *base;
	int i;
	unsigned long irq;
	wait_queue_head_t *waitq;

	base = hvr_get_hvr_base();

	spin_lock_irqsave(&base->base_lock, irq);
	/* スレッドを停止状態に設定(新規のタスク受付を停止) */
	for (i = 0; i < count; i++) {
		if (wkmng->th[i].state == HVR_THREAD_RUNNING) {
			wkmng->th[i].state = HVR_THREAD_STOP;
		}
	}
	/* 排他内でwait_queueを事前に取得 */
	waitq = &wkmng->task_waitq;
	spin_unlock_irqrestore(&base->base_lock, irq);
	
	/* スレッドの停止を要求 */
	for (i = 0; i < count; i++) {
		kthread_stop(wkmng->th[i].task);
	}

	/* イベント待機中の全スレッドを起床(してプロセスを終了させる) */
	wake_up_all(waitq);

	return;
}

/*P1021291 begin*/
/*# ****************************************************************************
パケット受信カウンタを減算する関数

この関数は、パケット受信カウンタを減算する。カウンタが0以下になる場合は、
アンダーフローとしてトレースログに記録する。

@rcmnd: 減算対象のrcmnd構造体へのポインタ。トレースログ出力用。
@line: 呼び出し元の行番号。トレースログ出力用。
@loop_count: 呼び出し元のループ内での呼び出し回数。トレースログ出力用。

返り値
 なし

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
void hvr_dec_recv_pkt_count(struct hvr_rpl_cmnd *rcmnd, int line, int loop_count)
{
	struct hvr_base *base;
	int current_val;
	struct hvr_t_recv_pkt_count_underflow trc_data;


	base = hvr_get_hvr_base();
	do {
		current_val = atomic_read(&base->hvr_recv_pkt_count);
		if (current_val <= 0) {
			/* アンダーフロー検出 */
			memset(&trc_data, 0, sizeof(trc_data));
			trc_data.line_num = line;
			trc_data.pkt_count = current_val;
			trc_data.loop_count = loop_count;
			trc_data.rcmnd = rcmnd;
			if (rcmnd != NULL) {
				trc_data.hrdev = rcmnd->hrdev;
				trc_data.ioseq = rcmnd->ioseq;
				trc_data.nr_pkts = rcmnd->nr_pkts;
				trc_data.pkt1_processed_cnt = rcmnd->pkt1_processed_cnt;
			}
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_RECV_PKT_COUNT_UNDERFLOW,
                		&trc_data, sizeof(trc_data));
			return;
		}
	} while (!atomic_try_cmpxchg(&base->hvr_recv_pkt_count, 
			&current_val, current_val - 1));
	return;
}

/******************************************************************************/
/* パケット受信ワーカー */
/******************************************************************************/
/*P1021250 begin*/
static void hvr_proc_recvpkt_exec(struct hvr_recv_pkt_mng *rxpkt)
{
	struct hvr_packet_cmn_hdr *hdr;
	struct page *pages;
	struct hvr_connection *conn;
	proc_rxpkt_fn proc_rxpkt_fn;
	struct hvr_base *base;
	struct hvr_t_proc_recvpkt_worker trc_data1;

	base = hvr_get_hvr_base();

	if (rxpkt == NULL) {
		return;
	}
	hdr = (struct hvr_packet_cmn_hdr *)rxpkt->buf_hdr;
	pages = rxpkt->pages;
	conn = rxpkt->conn;

	/* パケットのコマンド種別に応じて、対応するパケット処理ハンドラを起動
	 */
	if (hdr->pkt_type == HVR_PKT_PRI_SEC_WDATA) {
		proc_rxpkt_fn = hvr_s_recv_wdata_seg_work;
	} else if (hdr->pkt_type == HVR_PKT_SEC_PRI_WR_CMPL) {
		proc_rxpkt_fn = hvr_p_proc_wcmpl;
	} else if (hdr->pkt_type == HVR_PKT_SEC_PRI_UP_MNG_DONE) {	/*P1020732*/
		/* sec→pri 管理領域更新writeの結果を受信 */		/*P1020732*/
		proc_rxpkt_fn = hvr_p_proc_rplmng_upd_done;		/*P1020732*/
	} else if (hdr->pkt_type == HVR_PKT_PRI_SEC_IOCMPL) {
		proc_rxpkt_fn = hvr_s_recv_wdata_cmpl_work;
	} else if (hdr->pkt_type == HVR_PKT_PRI_ALL_UPD_MNG_REQ) {	/*P1020732*/
		proc_rxpkt_fn = hvr_s_recv_mngdata_seg_work;		/*P1020732*/
	} else if (hdr->pkt_type == HVR_PKT_SEC_PRI_BM) {		/*P1021032*/
		/* sec→pri 受信ビットマップを受信 */			/*P1021032*/
		proc_rxpkt_fn = hvr_p_proc_bm_recv;			/*P1021032*/
	} else {
		proc_rxpkt_fn = NULL;
	}
	
	
	/* 関数アドレスを取得できなかった場合はそのパケットを処理しない */
	if (proc_rxpkt_fn == NULL) {
		trc_data1.label = 10;
		trc_data1.hdr = (char *)hdr;
		trc_data1.pages = (char *)pages;
		trc_data1.conn = (char *)conn;
		trc_data1.fn = NULL;
		trc_data1.pkt_type = hdr->pkt_type;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_PROC_RECVPKT_WORKER,
			&trc_data1, sizeof(trc_data1));
/*P1010509 begin*/
		if (hdr != NULL) {
			mempool_free(hdr, &base->recv_pkt_hdr_pool);
			hdr = NULL;
		}
/*P1010509 end*/
		if (pages != NULL) {
			mempool_free(pages, &base->page_pool);
			pages = NULL;
		}
		mempool_free(rxpkt, &base->recv_pkt_mng_pool);
		rxpkt = NULL;
		return;
	}

	proc_rxpkt_fn(hdr, pages);
	/* 受信パケットのヘッダが後から必要になることは無いため解放する */
/*P1010509 begin*/
	if (hdr != NULL) {
		mempool_free(hdr, &base->recv_pkt_hdr_pool);
		hdr = NULL;
	}
/*P1010509 end*/
	/* 受信パケットの管理用構造体は必要無いためfreeする*/
	mempool_free(rxpkt, &base->recv_pkt_mng_pool);

	return;
}
/*P1021250 end*/
/*# ****************************************************************************
 パケット受信用ワーカー

返り値
 0:	正常終了

ロック
 必須条件:      無し
 確保解放:      task_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
int hvr_recv_worker(void *data)
{
	struct hvr_thread *th;		/* 本スレッドの管理構造体 */
	struct hvr_base *base;

	struct hvr_recv_pkt_mng *recvpkt; /* 受信したパケットを管理する構造体 */
	struct hvr_packet_cmn_hdr *chdr;	/*　受信したパケットのヘッダ */
	struct page *pages;	/* Writeデータの受信用ページ群(4KB * 2ページ) */
	int rxlen;	/* 受信バイト数 */

	unsigned long irq;

	struct hvr_t_recv_worker_err trc_data1;	/* トレース */

	th = data;
	base = hvr_get_hvr_base();

	while ((th->state) == HVR_THREAD_RUNNING && !kthread_should_stop()) {
		/* 受信パケットの管理用構造体のメモリを確保する */
		recvpkt = mempool_alloc(&base->recv_pkt_mng_pool, GFP_NOIO);
		if (recvpkt == NULL) {
			trc_data1.label = 10;
			trc_data1.recvpkt = NULL;
			trc_data1.chdr = NULL;
			trc_data1.pages = NULL;
			trc_data1.rxlen = 0;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_RECV_WORKER_ERR,
				&trc_data1, sizeof(trc_data1));
			continue;
		}
		/* 共通ヘッダと個別ヘッダのメモリを確保する。 */
		chdr = mempool_alloc(&base->recv_pkt_hdr_pool, GFP_NOIO);
		if (chdr == NULL) {
			trc_data1.label = 20;
			trc_data1.recvpkt = (char *)recvpkt;
			trc_data1.chdr = NULL;
			trc_data1.pages = NULL;
			trc_data1.rxlen = 0;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_RECV_WORKER_ERR,
				&trc_data1, sizeof(trc_data1));
			mempool_free(recvpkt, &base->recv_pkt_mng_pool);
			continue;
		}
		recvpkt->buf_hdr = (unsigned char*)chdr;
		
		/* 共通ヘッダの直後のpageを確保する */
		pages = mempool_alloc(&base->page_pool, GFP_NOIO);
		if (pages == NULL) {
			trc_data1.label = 30;
			trc_data1.recvpkt = (char *)recvpkt;
			trc_data1.chdr = (char *)chdr;
			trc_data1.pages = NULL;
			trc_data1.rxlen = 0;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_RECV_WORKER_ERR,
				&trc_data1, sizeof(trc_data1));
			mempool_free(chdr, &base->recv_pkt_hdr_pool);
			mempool_free(recvpkt, &base->recv_pkt_mng_pool);
			continue;
		}

		recvpkt->pages = pages;
		
		/* パケットを受信する */
		rxlen = hvr_recv_hdr_and_payload(th->host, recvpkt);
		/* 受信したバイト数をチェックする。
		 * 01-01において、正常なパケットの構造は以下の2種類のみ。
		 *   1. 「共通ヘッダ+個別ヘッダ」と
		 *      ペイロード(書き込み/読み込みデータ)を含む場合
		 *   2.「共通ヘッダ+個別ヘッダ」のみの場合
		 * 受信バイト数が負の場合および上記2種類のパケットで
		 * あり得ない値の場合はエラーにする。
		 */
		if (rxlen > HVR_HEADER_SZ && rxlen <= HVR_RECV_SZ) {
			/* 「共通ヘッダ+個別ヘッダ」と
			 * ペイロード部を含むパケットの場合は何もしない
			 */
		} else if (rxlen == HVR_HEADER_SZ) {
			/* 「共通ヘッダ+個別ヘッダ」のみのパケット */
			/* ペイロード部は使用していないため解放する */
			mempool_free(pages, &base->page_pool);
			recvpkt->pages = NULL;
		} else {
			/* 受信エラーまたは受信バイト数が不正な場合は
			 * 次のパケットを受信する
			 */
			if (rxlen <= 0) {
				pr_err("Socket Error: rxlen=%d.\n", rxlen);
			} else {
				pr_err("Broken Packet size: rxlen=%d\n", rxlen);
			}
			trc_data1.label = 40;
			trc_data1.recvpkt = (char *)recvpkt;
			trc_data1.chdr = (char *)chdr;
			trc_data1.pages = (char *)pages;
			trc_data1.rxlen = rxlen;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_RECV_WORKER_ERR,
				&trc_data1, sizeof(trc_data1));

			mempool_free(pages, &base->page_pool);
			mempool_free(chdr, &base->recv_pkt_hdr_pool);
			recvpkt->pages = NULL;
			recvpkt->buf_hdr = NULL;
			mempool_free(recvpkt, &base->recv_pkt_mng_pool);
			recvpkt = NULL;
			continue;
		}
/*P1021250 begin*/
		if (chdr->pkt_type == HVR_PKT_PRI_SEC_WDATA) {
			atomic_inc(&base->hvr_recv_pkt_count);
		}
		/* 処理中のpkt①の数が8以下 かつ			  P1021607
		 * 管理領域更新要求以外ならこのスレッドで処理する */	/*P1021607*/
		if(atomic_read(&base->hvr_recv_pkt_count) <=		/*P1021607*/
			HVR_RECV_PKT_WORKER_THRESHOLD &&		/*P1021607*/
		   chdr->pkt_type != HVR_PKT_PRI_ALL_UPD_MNG_REQ) {	/*P1021607*/
			hvr_proc_recvpkt_exec(recvpkt);
			continue;
		}
/*P1021250 end*/
		/* 受信パケットを処理待ちのキューの最後尾に追加する */
		INIT_LIST_HEAD(&recvpkt->entry);
		spin_lock_irqsave(&base->proc_recvpkt_wk.task_lock, irq);
		list_add_tail(&recvpkt->entry, &base->proc_recvpkt_wk.task_head);
		spin_unlock_irqrestore(&base->proc_recvpkt_wk.task_lock, irq);

		/* パケット処理ワーカーを一つ起床する*/
		wake_up_interruptible(&base->proc_recvpkt_wk.task_waitq);
	}
	return 0;
}

/*# ****************************************************************************
 受信ワーカーを起動する

返り値
 0:	  正常終了
 -EINVAL: スレッドの生成に失敗した。

ロック
 必須条件:      無し
 確保解放:      mutex_lock,base_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
int hvr_run_recv_worker(
	struct hvr_thread *th)
{
	struct hvr_base *base;		/*P1021203*/
	int	rc;			/*P1021398*/
	
	base = hvr_get_hvr_base();	/*P1021203*/
	
/*P1021398 begin*/
	hvr_thread_init(&base->recv_th, &base->self_host, "hvrdrecv");
	
	/* UDP用ソケットの状態を「初期状態」へ遷移する */	/*P1021203*/
	rc = hvr_change_state(HVR_UDP,
			HVR_SOCK_STATE_INIT,
			HVR_CHNAGE_STATE_MODE_WAIT,
			0,
			0,
			0,
			__func__,
			__LINE__);
	if (rc != 0) {
		return rc;
	}
	
	/* UDP用ソケットの状態を「通信中」へ遷移する */		/*P1021203*/
	rc = hvr_change_state(HVR_UDP,
			HVR_SOCK_STATE_CONNECTED,
			HVR_CHNAGE_STATE_MODE_WAIT,
			0,
			0,
			0,
			__func__,
			__LINE__);
	return rc;
/*P1021398 end*/
}

/*# ****************************************************************************
 受信ワーカーを停止する

返り値
 無し

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
void hvr_stop_recv_worker(
	struct hvr_thread *th)
{
/*P1021231 begin*/
	struct socket *sk;

	sk = th->host->sk_udp;
	if (th->host != NULL) {
		kernel_sock_shutdown(sk, SHUT_RDWR);
		if (th->state == HVR_THREAD_RUNNING) {
			th->state = HVR_THREAD_STOP;
			kthread_stop(th->task);
		}
		sock_release(sk);
		th->host->sk_udp = NULL;
	}
/*P1021231 end*/
	return;
}

/******************************************************************************/
/* 受信パケット処理用ワーカー */
/******************************************************************************/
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
bool hvr_get_rxpkt(
	struct hvr_recv_pkt_mng **rxpkt)	/* リストから取り出した
						 * 受信パケット管理用構造体のアドレス
						 */
{

	struct hvr_base *base;
	struct list_head *ent;
	struct hvr_worker_mng *wk;	/* 受信用ワーカー管理用構造体 */
	unsigned long irq;

	base = hvr_get_hvr_base();
	wk = &base->proc_recvpkt_wk;

	spin_lock_irqsave(&wk->task_lock, irq);
	if (list_empty(&wk->task_head)) {
		/* パケット処理待ちリストに無い場合は
		 * 何もしない
		*/
		spin_unlock_irqrestore(&wk->task_lock, irq);
		*rxpkt = NULL;
		return false;
	}

	/* 要求をリストから取り外す */
	ent = wk->task_head.next;
	list_del_init(ent);
	spin_unlock_irqrestore(&wk->task_lock, irq);

	*rxpkt = list_entry(ent, struct hvr_recv_pkt_mng, entry);
	return true;
}


/*# ****************************************************************************
受信したパケットを処理するスレッド(プロセス環境)

返り値
 なし
ロック
 必須条件:      無し
 確保解放:      task_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
int hvr_proc_recvpkt_worker(
	void *data)
{
	struct hvr_thread *th;	/* 受信パケット処理スレッド */
	struct hvr_base *base;
	
	struct hvr_recv_pkt_mng *rxpkt;	/* 受信パケットの管理用構造体*/
	

	th = data;
	rxpkt = NULL;

	base = hvr_get_hvr_base();

	while ((th->state) == HVR_THREAD_RUNNING && !kthread_should_stop()) {
		wait_event_interruptible_exclusive(	/*P1021250*/
		    base->proc_recvpkt_wk.task_waitq,
		    hvr_get_rxpkt(&rxpkt) || (th->state) == HVR_THREAD_STOP);

		hvr_proc_recvpkt_exec(rxpkt);	/*P1021250*/
	}

	return 0;
}

/******************************************************************************/
/* パケット送信処理用ワーカー */
/******************************************************************************/


/*# ****************************************************************************
引数で指定したネットワーク送信処理の、プロセスコンテキストでの実行を要求
本関数は指定した送信処理の実行完了を待機しない。

返り値
 0: 成功
 -EINVAL: スレッドが停止状態で起動を要請できない
 -ENOMEM: 既に要求がキューイングされており、登録できない。
          かつ待機中リスト(busy)に登録するためのメモリ資源を確保できない
ロック
 必須条件:      無し
 確保解放:      base_lock, send_wk.task_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
  スレッド起動(hvr_run_sendmsg_workers)を正常終了していなければならない
*******************************************************************************/
int hvr_sendmsg_work_on(
		struct hvr_sendmsg_task *task, /* 起動要求するタスクを示す構造体*/ 
		int task_type,    	       /* 起動時の処理の種別(= キューに投入した時のrcmndの状態) */
		sendmsg_task_fn task_fn,       /* 起動する処理 */
		void *data)                    /* 起動する処理に渡す引数アドレス*/
{
	unsigned long irq;
	unsigned long irq_base;
	struct hvr_base *base;
	struct hvr_t_sendmsg_work_on trc_data1;
	struct hvr_rpl_cmnd *rcmnd;
	struct hvr_sendmsg_task *busy_task;

/*P1021189 delete*/

	base = hvr_get_hvr_base();

	spin_lock_irqsave(&base->base_lock, irq_base);
	if (base->send_wk.th[0].state == HVR_THREAD_STOP) {
		trc_data1.label = 10;
		trc_data1.task = (char *)task;
		trc_data1.task_fn = (char *)task_fn;
		trc_data1.th_status = base->send_wk.th[0].state;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_SENDMSG_WORK_ON,
			&trc_data1, sizeof(trc_data1));
		/* 処理起動用のスレッドを起動していなければエラー*/
		pr_woker_err("Failed to wake up sendmsg task.");
		spin_unlock_irqrestore(&base->base_lock, irq_base);
		return -EINVAL;
	}

	/* 要求をキューイングする */
	spin_lock_irqsave(&base->send_wk.task_lock, irq);
	if ((list_empty(&task->entry) == 0) || 
	    (task->status == HVR_SENDMSG_TASK_STS_RUN)) {
		/* 既にリストに登録済みの処理がある */
/*P1021189 begin*/
		busy_task = kmalloc(sizeof(struct hvr_sendmsg_task), GFP_ATOMIC);
		if (busy_task == NULL) {
			spin_unlock_irqrestore(&base->send_wk.task_lock, irq);
			spin_unlock_irqrestore(&base->base_lock, irq_base);
			return -ENOMEM;			
		}
/*P1021189 end*/
		busy_task->task_fn   = task_fn;
		busy_task->data      = data;
		busy_task->task_type = task_type;
		busy_task->status    = 0;  /* 未使用 */
		INIT_LIST_HEAD(&busy_task->entry);
		rcmnd = container_of(task, struct hvr_rpl_cmnd, sendmsg_task);
		/* 要求待ちに登録する(先行する登録済み処理の完了時に再開させる) */
		list_add_tail(&busy_task->entry, &rcmnd->sendmsg_busy_head);
		spin_unlock_irqrestore(&base->send_wk.task_lock, irq);
		spin_unlock_irqrestore(&base->base_lock, irq_base);
		return 0;
	}
	task->task_fn   = task_fn;
	task->data      = data;
	task->task_type = task_type;
	task->status    = HVR_SENDMSG_TASK_STS_RUN;
	list_add_tail(&task->entry, &base->send_wk.task_head);
	spin_unlock_irqrestore(&base->send_wk.task_lock, irq);
	spin_unlock_irqrestore(&base->base_lock, irq_base);

	/* 要求実行スレッドをひとつ起床 */
	wake_up(&base->send_wk.task_waitq);

/*P1021189 delete*/
	return 0;
}

/*P0000109 begin*/
/*# ****************************************************************************
ネットワーク送信タスクを実行キューから取得する
実行するタスクがある場合は、引数に設定する

返り値
 true:  実行するタスクを取得した
 false: 実行すべきタスクがない
ロック
 必須条件:      無し
 確保解放:      base_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
bool hvr_get_send_task(struct hvr_sendmsg_task **task)
{
	unsigned long irq;
	struct hvr_base *base;
	struct list_head *ent;


	base = hvr_get_hvr_base();

	spin_lock_irqsave(&base->send_wk.task_lock, irq);
	if (list_empty(&base->send_wk.task_head)) {
		spin_unlock_irqrestore(&base->send_wk.task_lock, irq);
		*task = NULL;
		return false;
	}

	/* 要求をリストから取り外す */
	ent = base->send_wk.task_head.next;
	list_del_init(ent);
	spin_unlock_irqrestore(&base->send_wk.task_lock, irq);

	*task = list_entry(ent, struct hvr_sendmsg_task, entry);
	return true;
}
/*P0000109 end*/

/*# ****************************************************************************
ネットワーク送信タスクを実行するスレッド本体(プロセス環境)

返り値
 なし
ロック
 必須条件:      無し
 確保解放:      base_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
int hvr_sendmsg_worker(void *data)
{
	struct hvr_thread *th = data;
	struct hvr_base *base;
	struct hvr_sendmsg_task *task;
	struct hvr_sendmsg_task *busy_task;
	struct hvr_sendmsg_task backup_task;			/*P1021590*/
	struct hvr_rpl_cmnd *rcmnd;
	unsigned long irq;


	base = hvr_get_hvr_base();


	while ((th->state) == HVR_THREAD_RUNNING && !kthread_should_stop()) {
		/* タスクの要求を待機する。要求されたタスクが有る場合と
		   スレッドの停止が要求された場合に(スレッドを終了するために)起床する
		   また、IO要求がない場合の長期待機がOSからハングアップとして
		   検知されるのを防ぐため、タスクがなくとも
		   定期的(10s)にタイムアウトして起床する */
		task = NULL;
		wait_event_interruptible_exclusive(base->send_wk.task_waitq,	    /*P0000109*//*P1021250*/
			hvr_get_send_task(&task) || 		    /*P0000109*/
			  (th->state) == HVR_THREAD_STOP);	    /*P0000109*/
		if (task == NULL) {				    /*P0000109*/
			continue;
		}

/*P1021590 begin*/
		/* rcmndに登録待ちの要求があれば、taskを上書きして登録する。
		 * task_fnでrcmndを解放することがある(Secのstale化応答)ため
		 * 登録待ちのtaskを登録後にtask_fnを実行する必要がある。
		 * そのためtaskを上書きする前にtask_fnの実行に必要な情報を
		 * バックアップする
		 */
		backup_task.task_fn   = task->task_fn;
		backup_task.task_type = task->task_type;
		backup_task.data      = task->data;
		/* 以下メンバはtask_fnには必要ないが最終statusを保管しておき
		 * task_fn実行後にtaskに設定する */
		backup_task.status    = HVR_SENDMSG_TASK_STS_STOP;
/*P1021590 end*/

		spin_lock_irqsave(&base->send_wk.task_lock, irq);
		/* 登録待ちの要求あれば、末尾に登録する */
		rcmnd = container_of(task, struct hvr_rpl_cmnd, sendmsg_task);
		if (list_empty(&rcmnd->sendmsg_busy_head) == 0) {
			busy_task = list_entry(rcmnd->sendmsg_busy_head.next,
				struct hvr_sendmsg_task, entry);
			/* 登録待ちだった要求を登録 */
			task->task_fn   = busy_task->task_fn;
			task->task_type = busy_task->task_type;
			task->data      = busy_task->data;
			/* 最終status保管用変数を更新 */		/*P1021590*/
			backup_task.status = HVR_SENDMSG_TASK_STS_RUN;	/*P1021590*/
			list_add_tail(&task->entry, &base->send_wk.task_head);
			list_del_init(&busy_task->entry);
			kfree(busy_task);
		}
		spin_unlock_irqrestore(&base->send_wk.task_lock, irq);

/*P1021590 begin*/
		/* バックアップした要求を起動 */
		backup_task.task_fn(backup_task.data, backup_task.task_type);

		task->status = backup_task.status;

		/* 登録待ちだった要求を登録していればもう一度処理 */
		if (backup_task.status == HVR_SENDMSG_TASK_STS_RUN) {
			wake_up(&base->send_wk.task_waitq);
		}
/*P1021590 end*/
	}
	return 0;
}

/*P1010121 begin*/
/******************************************************************************/
/* TCP接続待ち受けワーカー */
/******************************************************************************/

/*# ****************************************************************************
  TCP接続待ち受けワーカーの起動

返り値
 0: 成功
 -EINVAL: ソケットのbindまたはkthreadの作成に失敗
ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
int hvr_run_tcp_listener(
	struct hvr_thread *th,		/*P1021257*/
	enum cluster_type type)		/*P1021257*/
{
	struct hvr_base *base;		/*P1021203*/
	
	struct hvr_t_run_tcp_listener trc_data;
	
	base = hvr_get_hvr_base();	/*P1021203*/
	
/*P1021302 delete*/

/*P1021475 delete*/
	
	th->host->sk_tcp_lisnter = hvr_tcp_socket_bind(th->host, type);
	if (IS_ERR(th->host->sk_tcp_lisnter)) {
		trc_data.label = 10;				/*P1021473*/
		trc_data.bind_err = PTR_ERR(th->host->sk_tcp_lisnter);
		trc_data.task = 0;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_RUN_TCP_LISTENER,
			&trc_data, sizeof(trc_data));
/*P1021302 delete*/
		return PTR_ERR(th->host->sk_tcp_lisnter);	/*P1021473*/
	}

	th->task = kthread_create(hvr_tcp_listener_worker, th, th->name);
	if (IS_ERR(th->task)) {					/*P1021473*/
		trc_data.label = 20;				/*P1021473*/
		trc_data.bind_err = 0;
		trc_data.task = PTR_ERR(th->task);		/*P1021473*/
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_RUN_TCP_LISTENER,
			&trc_data, sizeof(trc_data));
/*P1021302 delete*/
		return PTR_ERR(th->task);	/*P1021473*/
	}
	/* 状態を「接続待機中」にする */				/*P1021398*/
	base->tcp_listen_state = HVR_SOCK_STATE_CONNECTING;		/*P1021398*/
	
	th->state = HVR_THREAD_RUNNING;
	wake_up_process(th->task);
	
/*P1021302 delete*/
	return 0;
}

/*# ****************************************************************************
TCP接続待ち受けワーカーの停止

返り値
  無し
ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
void hvr_stop_tcp_listener(struct hvr_thread *th)
{
	if (th->host != NULL) {
		hvr_tcp_socket_release(th->host);
	}
	if (th->state == HVR_THREAD_RUNNING) {
		th->state = HVR_THREAD_STOP;
		kthread_stop(th->task);
	}
	return;
}

/*# ****************************************************************************
TCP接続待ち受け用ワーカー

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
int hvr_tcp_listener_worker(void *data)
{
	struct hvr_base *base;

	struct hvr_thread *th;		/* tcp待ち受けスレッドの管理構造体*/
	struct hvr_thread *tmpth;	/* tcp接続確立後のrecvmsg専用スレッドの
					 * 管理用構造体
					 */
	struct socket *newsock;		/* TCP接続の接続元との通信用socket */
	struct sockaddr_in newsock_in;	/* TCP接続の接続元のアドレス */
	int rc;
/*P1021366 delete*/
/*P1021420 delete*/
	int err_flag;					/*P1021420*/


	struct hvr_t_tcp_listener_worker_err trc_data1;

	base = hvr_get_hvr_base();
	th = data;
	err_flag = 0;					/*P1021420*/

/*P1021398 begin*/
	while ((th->state) == HVR_THREAD_RUNNING && !kthread_should_stop()) {
		newsock = NULL;
		tmpth = NULL;
		/* TCPクライアントの接続を待ち受ける */
		rc = kernel_accept(th->host->sk_tcp_lisnter, &newsock, 0);
		if (rc < 0) {
			trc_data1.label = 10;
			trc_data1.rc = rc;
			trc_data1.scok = (char *)newsock;
/*P1021420 delete*/
			hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_TCP_LISTENER_WORKER_ERR,
			&trc_data1, sizeof(trc_data1));
		}
		/* kernel_accept()が失敗した場合はnewsockはNULLになる*/
		/* 独自トレースへ記録済みのためここでは記録しない */
		if (newsock != NULL) {
			/* TCP listen用ソケットの状態を
			 *「接続待機中」から「通信中」へ遷移する
			 */
/*P1021420 begin*/
			/* NO_WAIT指定なのでリターンコードはチェックしない */
			hvr_change_state(HVR_TCP_LISTEN,
				HVR_SOCK_STATE_CONNECTED,
				HVR_CHNAGE_STATE_MODE_NO_WAIT,
				0,
				0,
				0,
				__func__,
				__LINE__);
/*P1021420 end*/
			
			memset(&newsock_in, 0, sizeof(struct sockaddr_in));
			/* 接続元のアドレスを取得する */
			rc = newsock->ops->getname(newsock,
					(struct sockaddr *)&newsock_in,
					1);

			if (rc >= 0) {
/*P1021420 begin*/
/*P1021475 begin*/
				/* 障害回復時、片方のホストから実行するactivateの場合、
				 * TCP受信用ソケット、スレッドは作り直す必要がある。
				 * また、reconnectの場合も受信ソケット、スレッドを作り直す
				 * 必要があるため、「初期状態」に戻す 
				 */
				rc = hvr_change_state(HVR_TCP_IN,
					HVR_SOCK_STATE_INIT,
					HVR_CHNAGE_STATE_MODE_WAIT,
					0,
					0,
					newsock,
					__func__,
					__LINE__);
				if (rc != 0) {
					trc_data1.label = 12;
					trc_data1.rc = rc;
					trc_data1.scok = (char *)newsock;
					hvr_global_trc(HVR_TRC_MAIN, 
						HVR_T_TCP_LISTENER_WORKER_ERR,
						&trc_data1, sizeof(trc_data1));
					sock_release(newsock);
					newsock = NULL;
					err_flag = 1;
				}
/*P1021475 end*/
				/* TCP 受信ソケットの状態を
				 *「初期状態」から「通信中」へ遷移する
				 */
				if (err_flag == 0) {
					rc = hvr_change_state(HVR_TCP_IN,
						HVR_SOCK_STATE_CONNECTED,
						HVR_CHNAGE_STATE_MODE_WAIT,
						0,			/*P1021475*/
						0,
						newsock,
						__func__,
						__LINE__);
					if (rc != 0) {
						trc_data1.label = 14;
						trc_data1.rc = rc;
						trc_data1.scok = (char *)newsock;
						hvr_global_trc(HVR_TRC_MAIN, 
							HVR_T_TCP_LISTENER_WORKER_ERR,
							&trc_data1, sizeof(trc_data1));
						sock_release(newsock);
						newsock = NULL;
					}
				}
/*P1021420 end*/
				/* 東京リージョン1ホストクラスタ構成機能では
				 * クラスタをactivateする時に相手ホストの
				 * HVRDの稼働状況を確認するため、
				 * TCP listen用ソケットは「通信中」を維持する。
				 */						/*P1021475*/
/*P1021475 detele*/
			} else {
				/* 接続相手の特定に失敗した場合は 
				 * ソケットを解放する。
				 */
				trc_data1.label = 20;
				trc_data1.rc = rc;
				trc_data1.scok = (char *)newsock;
/*P1021420 delete*/
				hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_TCP_LISTENER_WORKER_ERR,
				&trc_data1, sizeof(trc_data1));
				sock_release(newsock);
				newsock = NULL;
				continue;
			}
		}
	}
/*P1021398 end*/
/*P1021437 begin*/
	/* kthread_stopにより停止されるのを待つ */
	while(true) {
		set_current_state(TASK_INTERRUPTIBLE);
		if (kthread_should_stop()) {
			break;
		}
		schedule();
	}
	set_current_state(TASK_RUNNING); 
/*P1021437 end*/
	return 0;
}
/*P1021260 delete */

/*# ****************************************************************************
TCP通信の要求パケットの受信スレッド本体

返り値
  0: 正常停止
  -EINVAL: 指示された通信路ペアが不正

ロック
 必須条件:      無し
 確保解放:      base_lock					*P1020785*
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

実行環境
 プロセスのみ

特記事項
 なし
*******************************************************************************/
int hvr_tcp_receiver_worker(
	void *data)
{
	struct hvr_base *base;
	struct hvr_thread *th;
	struct hvr_connection *conn;	/* connection */
	struct socket *sock;
	int connid;			/* 接続ID*/
	char *buffer;			/* 受信バッファ */
	int len;			/* 受信したバイト数 */
	int rc;
	struct hvr_t_tcp_receiver_worker trc_data1;
/*P1021420 delete*/
	int host_disconnect;				/*P1021420*/

	rc = 0;
	th = data;
	base = hvr_get_hvr_base();
	host_disconnect = HVR_CHNAGE_HOST_NOT_DISCONNECT;	/*P1021420*/

	conn = hvr_get_connection_by_hosts(th->host, th->host_peer);
	connid = hvr_get_connection_id(conn);
	if (connid < 0) {
		trc_data1.label = 10;
		trc_data1.rc = connid;
		trc_data1.len = 0;
		trc_data1.reslen = 0;
		trc_data1.connid = connid;		/*P1010658*/
		hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_TCP_RECEIVER_WORKER,
		&trc_data1, sizeof(trc_data1));
		return -EINVAL;
	}
	sock = th->host->sk_tcp_inc[connid];

	while ((th->state) == HVR_THREAD_RUNNING && !kthread_should_stop()) {
		buffer = hvr_tcp_recvmsg(sock, &len);
/*P1021325 delete*/
/*P1010658 begin*/
		if (buffer == NULL) {			/*P1010627*/
			/* 接続が切断された場合はソケットを解放し、
			 * スレッドを終了する */
			trc_data1.label = 20;
			trc_data1.rc = 0;
			trc_data1.len = 0;
			trc_data1.reslen = 0;
			trc_data1.connid = connid;
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_TCP_RECEIVER_WORKER,
				&trc_data1, sizeof(trc_data1));

/*P1021420 begin*/
			if (base->reconnecting_flag != HVR_RECONNECTING &&
			    base->reconnecting_flag != HVR_RECONNECT_RECHECK) {
				host_disconnect = HVR_CHNAGE_HOST_DISCONNECT;
			}
			hvr_change_state(HVR_TCP_IN,
				HVR_SOCK_STATE_INIT,
				HVR_CHNAGE_STATE_MODE_NO_WAIT,
				0,
				host_disconnect,
				0,
				__func__,
				__LINE__);
/*P1021420 end*/

/*P1021325 delete*/
			break;
		} else if (IS_ERR(buffer) != 0) {
			trc_data1.label = 30;
			trc_data1.rc = PTR_ERR(buffer);
			trc_data1.len = len;
			trc_data1.reslen = 0;
			trc_data1.connid = connid;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_TCP_RECEIVER_WORKER,
				&trc_data1, sizeof(trc_data1));
/*P1021420 begin*/
			if (base->reconnecting_flag != HVR_RECONNECTING &&
			    base->reconnecting_flag != HVR_RECONNECT_RECHECK) {
				host_disconnect = HVR_CHNAGE_HOST_DISCONNECT;
			}
			hvr_change_state(HVR_TCP_IN,
				HVR_SOCK_STATE_INIT,
				HVR_CHNAGE_STATE_MODE_NO_WAIT,
				0,
				host_disconnect,
				0,
				__func__,
				__LINE__);
			break;
/*P1021420 end*/
		}
/*P1010658 end*/

		DBG_print_tcp_packet(buffer, DBG_TCP_RECV_REQ);

		/* オペレーション毎の処理の実行をスケジュール */
		rc = hvr_tcp_sched_recv_process(conn, 
			(struct hvr_tcp_pkt_spc_hdr *)buffer); 
		if (rc != 0) {
			pr_err("Error: Could not invoke recv process.");
		}
		
	}
/*P1021437 begin*/
	/* kthread_stopにより停止されるのを待つ */
	while(true) {
		set_current_state(TASK_INTERRUPTIBLE);
		if (kthread_should_stop()) {
			break;
		}
		schedule();
	}
	set_current_state(TASK_RUNNING); 
/*P1021437 end*/
	return 0;
}


/*# ****************************************************************************
TCP通信の結果応答パケットの受信スレッド本体

返り値
  0: 正常停止
  -EINVAL: 指示された通信路ペアが不正

ロック
 必須条件:      無し
 確保解放:      base_lock					*P1020785*
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

実行環境
 プロセスのみ

特記事項
 なし
*******************************************************************************/
int hvr_tcp_resp_receiver_worker(
	void *data)
{
	int connid;			/* 接続ID*/
	char *buffer;			/* 受信バッファ */
	int len;			/* 受信したバイト数 */
	int rc;
	int i;
	unsigned long irq;
	struct hvr_base *base;
	struct hvr_thread *th;
	struct hvr_connection *conn;
	struct socket *sock;
	struct hvr_tcp_pkt_spc_hdr *spchdr;
	struct hvr_tcp_sendmsg_mng *ope_mng_found;
	struct hvr_tcp_sendmsg_mng *ope_mng_wk;
	struct hvr_tcp_sendmsg_mng *ope_mng_end;
	struct hvr_t_tcp_resp_receiver_worker trc_data1;
/*P1021420 delete*/
	int host_disconnect;				/*P1021420*/


	rc = 0;
	th = data;
	base = hvr_get_hvr_base();					/*P1021337*/
	host_disconnect = HVR_CHNAGE_HOST_NOT_DISCONNECT;		/*P1021420*/

	conn = hvr_get_connection_by_hosts(th->host, th->host_peer);
	connid = hvr_get_connection_id(conn);
	if (connid < 0) {
		trc_data1.label = 10;
		trc_data1.rc = connid;
		trc_data1.len = len;
		trc_data1.reslen = 0;
		trc_data1.connid = connid;				/*P1010627*/
		hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_TCP_RESP_RECEIVER_WORKER,
		&trc_data1, sizeof(trc_data1));
		return 0;
	}
	sock = th->host->sk_tcp_out[connid];
	
	while ((th->state) == HVR_THREAD_RUNNING && !kthread_should_stop()) {
		buffer = hvr_tcp_recvmsg(sock, &len);
/*P1021325 delete*/
		if (buffer == NULL) {
/*P1010627 begin*/
			/* 接続が切断された場合はソケットを解放し、
			 * スレッドを終了する */
			trc_data1.label = 20;
			trc_data1.rc = 0;
			trc_data1.len = len;
			trc_data1.reslen = 0;
			trc_data1.connid = connid;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_TCP_RESP_RECEIVER_WORKER,
				&trc_data1, sizeof(trc_data1));
			
/*P1021420 begin*/
			if (base->reconnecting_flag != HVR_RECONNECTING &&
			    base->reconnecting_flag != HVR_RECONNECT_RECHECK) {
				host_disconnect = HVR_CHNAGE_HOST_DISCONNECT;
			}
			hvr_change_state(HVR_TCP_OUT,
				HVR_SOCK_STATE_INIT,
				HVR_CHNAGE_STATE_MODE_NO_WAIT,
				0,
				host_disconnect,
				0,
				__func__,
				__LINE__);
/*P1021420 end*/
/*P1021325 delete*/
			
			break;
		} else if (IS_ERR(buffer) != 0) {
			trc_data1.label = 30;
			trc_data1.rc = PTR_ERR(buffer);
			trc_data1.len = len;
			trc_data1.reslen = 0;
			trc_data1.connid = connid;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_TCP_RESP_RECEIVER_WORKER,
				&trc_data1, sizeof(trc_data1));
/*P1021420 begin*/
			if (base->reconnecting_flag != HVR_RECONNECTING &&
			    base->reconnecting_flag != HVR_RECONNECT_RECHECK) {
				host_disconnect = HVR_CHNAGE_HOST_DISCONNECT;
			}
			hvr_change_state(HVR_TCP_OUT,
				HVR_SOCK_STATE_INIT,
				HVR_CHNAGE_STATE_MODE_NO_WAIT,
				0,
				host_disconnect,
				0,
				__func__,
				__LINE__);
			break;
/*P1021420 end*/
		}
/*P1010627 end*/
		DBG_print_tcp_packet(buffer, DBG_TCP_RECV_RESPONSE);
		spchdr = (struct hvr_tcp_pkt_spc_hdr *)buffer;

		/* seqnoが一致するope_mngを探索する */
		ope_mng_found = NULL;

		spin_lock_irqsave(&base->base_lock, irq);
		for (i = 0; i < HVR_MAX_CONNECTION; i++){
			list_for_each_entry_safe(ope_mng_wk, ope_mng_end,
					 &base->self_host.ope_res_wait_list[i], entry) {
				if (ope_mng_wk->seqno == spchdr->cmn.pkt_seqno) {
					ope_mng_found = ope_mng_wk;
					list_del_init(&ope_mng_wk->entry);
					break;
				}
			}
		}
		spin_unlock_irqrestore(&base->base_lock, irq);

		if (ope_mng_found == NULL) {
			continue;
		}

		ope_mng_found->status = HVR_TCP_SENDMSG_ST_RECVD;	/*P1010448*/

		/* オペレーションの結果を設定 */
		ope_mng_found->result = spchdr->ope_result;
		ope_mng_found->resp_packet_body = buffer;
		ope_mng_found->resp_packet_size = spchdr->payload_size;

		/* コールバック関数を起動する */
		if (ope_mng_found->resp_fn != NULL) {
			ope_mng_found->resp_fn(ope_mng_found);
		}
		else {
			hvr_tcp_destroy_sendmng(ope_mng_found);
		}

	}
/*P1021437 begin*/
	/* kthread_stopにより停止されるのを待つ */
	while(true) {
		set_current_state(TASK_INTERRUPTIBLE);
		if (kthread_should_stop()) {
			break;
		}
		schedule();
	}
	set_current_state(TASK_RUNNING); 
/*P1021437 end*/
	return 0;
}

/*P1010448 begin*/
/*# ****************************************************************************
TCP通信の応答パケットの受信スレッドを作成する

返り値
  0: 正常
  -EINVAL: 指示された通信路ペアが不正
  -ENOMEM: メモリ不足によりkthreadの作成に失敗
  -EEXIST: 受信スレッドが既に存在する

ロック
 必須条件:      無し
 確保解放:      mutex_lock,base_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

実行環境
 プロセスのみ

特記事項
 なし
*******************************************************************************/
int hvr_tcp_create_recv_thread(
	struct  hvr_change_state_info *change_state_info)	/*P1021398*/
{
	struct hvr_base *base;
	struct hvr_connection *conn;				/*P1021398*/
	int conn_id;

	struct hvr_thread *tmpth;

	struct hvr_t_tcp_create_recv_thread trc_data1;

	base = hvr_get_hvr_base();
	
/*P1021398 delete*/
	conn = change_state_info->conn;				/*P1021398*/
	conn_id = hvr_get_connection_id(conn);
	if (conn_id < 0) {
		trc_data1.label = 10;
		trc_data1.conn = (char *)conn;
		trc_data1.conn_id = conn_id;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_TCP_CREATE_RECV_THREAD,
			&trc_data1, sizeof(trc_data1));
/*P1021398 delete*/
		return -EINVAL;
	}

	/* 受信用のスレッドのメモリ領域を確保する */
	tmpth = kmalloc(sizeof(struct hvr_thread), GFP_KERNEL);
	if (tmpth == NULL) {
		trc_data1.label = 20;
		trc_data1.conn = (char *)conn;
		trc_data1.conn_id = conn_id;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_TCP_CREATE_RECV_THREAD,
			&trc_data1, sizeof(trc_data1));
		//kernel_sock_shutdown(sock, SHUT_RDWR);
		//sock_release(sock);
		//base->self_host.sk_tcp_out[conn_id] = NULL;
/*P1021398 delete*/
		return -ENOMEM;
	}

	/* 受信用スレッドが作成済の場合はエラー */
	if (base->tcp_out_th[conn_id] != NULL) {
		trc_data1.label = 30;
		trc_data1.conn = (char *)conn;
		trc_data1.conn_id = conn_id;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_TCP_CREATE_RECV_THREAD,
			&trc_data1, sizeof(trc_data1));
		//kernel_sock_shutdown(sock, SHUT_RDWR);
		//sock_release(sock);
		//base->self_host.sk_tcp_out[conn_id] = NULL;
		kfree(tmpth);
/*P1021398 delete*/
		return -EEXIST;
	}
	base->tcp_out_th[conn_id] = tmpth;

	hvr_thread_init(tmpth, &base->self_host, "hvr_resp_receiver");
	tmpth->host_peer = conn->r_host;
	tmpth->task =
	    kthread_create(hvr_tcp_resp_receiver_worker, tmpth, tmpth->name);
	if (IS_ERR(tmpth->task)) {										/*P1021443*/
		trc_data1.label = 40;
		trc_data1.conn = (char *)conn;
		trc_data1.conn_id = conn_id;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_TCP_CREATE_RECV_THREAD,
			&trc_data1, sizeof(trc_data1));
		pr_woker_err("kthread_create failed.\n");
		kfree(tmpth);		/*P1010650*/
/*P1021398 delete*/
		return -EINVAL;
	}
	INIT_WORK(&base->self_host.connections[conn_id]->timeout_work, hvr_tcp_resp_timeout_work);

	tmpth->state = HVR_THREAD_RUNNING;
	wake_up_process(tmpth->task);
	
/*P1021203 begin*/
/*P1021398 delete*/
	/* TCP 送信用ソケットの状態を「通信中」へ遷移する */
	base->tcp_send_state = HVR_SOCK_STATE_CONNECTED;
	
/*P1021398 delete*/
/*P1021203 end*/
	
	return 0;
}

/*# ****************************************************************************
他ホストにTCP接続する

返り値
  0: 正常
  -EINVAL: 指示された通信路ペアが不正
  -ENOMEM: メモリ不足によりkthreadの作成に失敗
  -EEXIST: 受信スレッドが既に存在する

ロック
 必須条件:      無し
 確保解放:      mutex_lock,base_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

実行環境
 プロセスのみ

特記事項
 なし
*******************************************************************************/
int hvr_tcp_connect_host(
	struct  hvr_change_state_info *change_state_info)	/*P1021398*/
{
	struct hvr_base *base;
	struct hvr_connection *conn;				/*P1021398*/
	int conn_id;
	struct socket *sock;
	struct sockaddr_in addr;	/* bind()するアドレス */
	int rc;
	int retry;			/* リトライする回数 *//*P1021266*/
	int connect_rc;			/*kernel_connect()の戻り値*/

	unsigned int connect_retry_interval_ms;	/*connectのリトライ間隔[ms]*/ /*P1021319*/
					/* 宛先ホストへのconnect()に失敗してから
					 * リトライするまでの間隔[jiffies] */
	int connect_max_retry;		/* 宛先ホストへのconnect()のリトライ回数 */
	int connect_retries;		/* 現在のリトライ回数 */
	unsigned long deadline_jiffies;	/* タイムアウト時刻[jiffies] *//*P1021319*/
	bool is_timeout;		/* タイムアウト発生のフラグ */	/*P1021319*/

	unsigned long sleep_remaining; 		/* msleep_interruptible()が返った
						 * 時点の残りのスリープ時間[ms] */

	struct hvr_t_tcp_connect_host trc_data1;

	long timeout_jiffies;		/* ソケットの送信タイムアウト値[jiffies] */ /*P1021517*/
	long long timeout_secs;		/* ソケットの送信タイムアウト値[secs] */ /*P1021517*/

	base = hvr_get_hvr_base();				    /*P1021319*/
	conn = change_state_info->conn;				/*P1021398*/
	/* connect()が失敗してからconnect()を再試行するまでの
	 * 待ち時間と最大試行回数を設定する。
	 */
	connect_retry_interval_ms = HVR_TCP_CONNECT_RETRY_INTERVAL_MS;/*P1021319*//*P1021179*/
	connect_max_retry = HVR_TCP_CONNECT_RETRY_MAX;	            /*P1021179*/
	connect_retries = 0;

	timeout_jiffies = 0;						/*P1021517*/
	timeout_secs = 0;						/*P1021517*/

/*P1021319 begin*/
	/* 処理開始時刻とタイムアウト時刻 */
	if (change_state_info->type == HVR_CLUSTER_TYPE_RECONNECT) {
		deadline_jiffies = jiffies +
			hvr_cluster_reconnect_remaining_jiffies(&base->cluster);
	} else {
		deadline_jiffies = jiffies +			    /*P1021179*/
			hvr_cluster_activate_remaining_jiffies(&base->cluster); /*P1021179*/
	}
	is_timeout = false;
/*P1021319 end*/

	rc = 0;
	retry = 0;	/*P1021266*/
	connect_rc = 0;


/*P1021398 delete*/
	
	conn_id = hvr_get_connection_id(conn);
	if (conn_id < 0) {
		trc_data1.label = 10;
		trc_data1.conn = (char *)conn;
		trc_data1.conn_id = conn_id;
		trc_data1.rc = 0;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_TCP_CONNECT_HOST,
			&trc_data1, sizeof(trc_data1));
/*P1021398 delete*/
		return -EINVAL;
	}

	sock = base->self_host.sk_tcp_out[conn_id];

	if (sock != NULL) {
		trc_data1.label = 20;
		trc_data1.conn = (char *)conn;
		trc_data1.conn_id = conn_id;
		trc_data1.rc = 0;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_TCP_CONNECT_HOST,
			&trc_data1, sizeof(trc_data1));
/*P1021398 delete*/
		return -EEXIST;
	}

/* P1021266 begin*/
	if (change_state_info->type == HVR_CLUSTER_TYPE_RECONNECT) {	/*P1021398*/  /*P1021476*/
		for (retry = 0; retry < HVR_RETRY_CREATE_TCP_SOCKET; retry++) {
			rc = sock_create_kern(&init_net, AF_INET, SOCK_STREAM,
				IPPROTO_TCP, &sock);
			if (rc == 0) {
				break;
			}
			msleep(HVR_RETRY_CREATE_TCP_SOCKET_INTERVAL);	/*P1020051*/
		}
	} else {	/*P1021398*/ /*P1021476*/
		rc = sock_create_kern(&init_net, AF_INET, SOCK_STREAM,
					IPPROTO_TCP, &sock);
	}
/* P1021266 end*/
	if (rc != 0) {
		trc_data1.label = 30;
		trc_data1.conn = (char *)conn;
		trc_data1.conn_id = conn_id;
		trc_data1.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_TCP_CONNECT_HOST,
			&trc_data1, sizeof(trc_data1));
/*P1021398 delete*/
		return -EINVAL;
	}

	/* bind処理 */
	addr.sin_family = AF_INET;
	addr.sin_addr = base->self_host.local_addr;
	addr.sin_port = base->self_host.tcp_srcport;
/* P1021266 begin*/
	sock->sk->sk_reuse = SK_FORCE_REUSE;
	if (change_state_info->type == HVR_CLUSTER_TYPE_RECONNECT) {	/*P1021398*/  /*P1021476*/
		/* TCP 送信用ソケットをバインド可能にするオプションを設定する */
//		sock->sk->sk_reuse = SK_FORCE_REUSE;
		
		for (retry = 0; retry < HVR_RETRY_BIND_TCP_SOCKET; retry++) {
			rc = kernel_bind(sock, (struct sockaddr *)&addr, sizeof(addr));
			if (rc == 0) {
				break;
			}
			msleep(HVR_RETRY_BIND_TCP_SOCKET_INTERVAL);	/*P1020051*/
		}
	} else {	/*P1021398*/ /*P1021476*/
		rc = kernel_bind(sock,
				(struct sockaddr *)&addr,
				sizeof(addr));
	}
/* P1021266 end*/
	if (rc != 0) {
		trc_data1.label = 40;
		trc_data1.conn = (char *)conn;
		trc_data1.conn_id = conn_id;
		trc_data1.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_TCP_CONNECT_HOST,
			&trc_data1, sizeof(trc_data1));
		if (sock != NULL) {
			kernel_sock_shutdown(sock, SHUT_RDWR);
			sock_release(sock);
			sock = NULL;				/*P1021266*/
/*P1021398 delete*/
		}
		return -EINVAL;					/*P1021477*/
	}

	base->self_host.sk_tcp_out[conn_id] = sock;

	sleep_remaining = 0;

	/* connect()のリトライ回数の上限に到達するまでリトライする */
	while (connect_retries <= connect_max_retry) {
/*P1021398 delete*/
		/* TCP 送信用ソケットの状態を「接続待機中」にする */
		base->tcp_send_state = HVR_SOCK_STATE_CONNECTING;
/*P1021398 delete*/
/*P1021517 begin*/
		/* すでにタイムアウト時間を超過していた場合は独自トレースを採取し
		 *タイムアウトで終了する
		 */
		timeout_jiffies = (long)(deadline_jiffies - jiffies);
		if (timeout_jiffies <= 0) {
			trc_data1.label = 45;
			trc_data1.conn = (char *)conn;
			trc_data1.conn_id = conn_id;
			trc_data1.rc = rc;
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_TCP_CONNECT_HOST,
				&trc_data1, sizeof(trc_data1));

			is_timeout = true;
			connect_rc = -ETIMEDOUT;
			break;
		}
		/* ソケットの送信タイムアウト値を求める */
		timeout_secs = jiffies_to_msecs(timeout_jiffies) / 1000;
		/* 1秒未満の場合は1秒設定する */
		if (timeout_secs == 0) {
			timeout_secs = 1;
		}
		/* ソケットの送信タイムアウト値を設定し、kernel_connectが
		 * 指定時間でタイムアウトできるようにする
		 */
		sock_set_sndtimeo(sock->sk, timeout_secs);
/*P1021517 end*/
		
		/* 接続先ホストにconnect()で接続する*/
		rc = kernel_connect(sock,
				(struct sockaddr *)&conn->tcp_dst_peer_addr_in,
				sizeof(conn->tcp_dst_peer_addr_in),
				0);
		connect_rc = rc;
		/* 接続に失敗したら独自トレースを採取する */
		if (rc != 0) {
			trc_data1.label = 50;
			trc_data1.conn = (char *)conn;
			trc_data1.conn_id = conn_id;
			trc_data1.rc = rc;
			hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_TCP_CONNECT_HOST,
				&trc_data1, sizeof(trc_data1));
		}

		/* Todo: -ETIMEOUTの場合は、TCPタイムアウトするまで
		 * connect()が返ってこない(通常数十秒～数分)
		 * -ECONNREFUSEDは通常すぐ(数ms～1秒程度)connect()が
		 * 返ってくるため、リトライでの待ち方を場合分けしたい。
		 */
		if (connect_rc == 0) {
			/* connect()に成功 */
			break;
		} else if (connect_rc == -ERESTARTSYS) {
			/* シグナルにより中断した場合はリトライしない */
			break;
/*P1021319 begin*/
		} else {
			/* その他のエラーは、タイムアウトまではリトライを試みる */
			if (deadline_jiffies <= jiffies) {
				/* タイムアウト超過ならリトライしない*/
				is_timeout = true;
				connect_rc = -ETIMEDOUT;	/*P1021449*/
				break;
			}
			sleep_remaining = msleep_interruptible(connect_retry_interval_ms);
			if (sleep_remaining != 0) {
				/* シグナルで中断された場合はリトライしない */
				break;
/*P1021319 end*/
			}
			connect_retries++;
		}
	}
	/* ソケットの送信タイムアウト値を初期状態に戻す */	/*P1021517*/
	sock_set_sndtimeo(sock->sk, 0);				/*P1021517*/

	/* シグナルによる強制中断またはリトライアウトした場合は
	 * ソケットを解放する */
	if ((connect_rc == -ERESTARTSYS) || 
	    (sleep_remaining != 0) ||
	    (connect_retries >= connect_max_retry) ||		    /*P1021319*/
	    (is_timeout == true)) {				    /*P1021319*/
		kernel_sock_shutdown(sock, SHUT_RDWR);
		sock_release(sock);
		base->self_host.sk_tcp_out[conn_id] = NULL;
	}

	trc_data1.label = 100;
	trc_data1.conn = (char *)conn;
	trc_data1.conn_id = conn_id;
	trc_data1.rc = rc;
	hvr_global_trc(HVR_TRC_MAIN, 
		HVR_T_TCP_CONNECT_HOST,
		&trc_data1, sizeof(trc_data1));

	/* msleep_interruptible()がシグナルにより中断された場合は
	 * kernel_connect()がシグナルにより中断された場合の戻り値と同じ
	 * -ERESTARTSYSを返す。それ以外の場合はkernel_connect()の戻り値を返す */
	if (sleep_remaining != 0) {
		rc = -ERESTARTSYS;
	} else {
		rc = connect_rc;
	}

/*P1021398 delete*/
	return rc;
}
/*P1010448 end*/

/*# ****************************************************************************
TCP通信のパケット送信ワーカー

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
void hvr_tcp_sender_work(struct work_struct *work)
{
	struct hvr_base *base;
	struct hvr_tcp_sendmsg_mng *ope_mng_wk;
	struct hvr_connection *conn;
	struct socket *sock;
	struct mutex *sk_mutex;					    /*P1020710*/
	int conn_id;
	int rc;
	unsigned long	interval_time;
	struct timer_list	*timer;
	unsigned long		timeout;
	void			*fn;

	unsigned long irq;
	struct hvr_t_tcp_sender_work trc_data1;

	base = hvr_get_hvr_base();

	ope_mng_wk = container_of(work, struct hvr_tcp_sendmsg_mng, work);
/*P1021398 delete*/
	if (base->tcp_send_state != HVR_SOCK_STATE_CONNECTED) {	/*P1021359*/
		trc_data1.label = 30;				/*P1021359*/
		trc_data1.rc = 0;				/*P1021359*/
		trc_data1.tcp_send_state = base->tcp_send_state;/*P1021359*/
		hvr_global_trc(HVR_TRC_MAIN, 			/*P1021359*/
			HVR_T_TCP_SENDER_WORK,			/*P1021359*/
			&trc_data1, sizeof(trc_data1));		/*P1021359*/
/*P1021398 delete*/
		return;						/*P1021359*/
	}							/*P1021359*/

	/* 送信待ちリストから取り出す*/
	spin_lock_irqsave(&base->base_lock, irq);
/*P1010448 begin*/
	list_del(&ope_mng_wk->entry);

	conn = ope_mng_wk->conn;
	conn_id = hvr_get_connection_id(conn);
	if (conn_id < 0) {
		trc_data1.label = 10;
		trc_data1.conn = (char *)conn;
		trc_data1.conn_id = conn_id;
		trc_data1.rc = 0;
		trc_data1.tcp_send_state = base->tcp_send_state;	/*P1021359*/
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_TCP_SENDER_WORK,
			&trc_data1, sizeof(trc_data1));
		spin_unlock_irqrestore(&base->base_lock, irq);
		ope_mng_wk->error = HVR_TCP_SENDMSG_ERR_INVALID_CONNID;
		complete(&ope_mng_wk->resp_done);
/*P1021398 delete*/
		return;
	}

	sock = base->self_host.sk_tcp_out[conn_id];
	sk_mutex = &base->self_host.sk_tcp_out_mutex[conn_id];	    /*P1020710*/
	/* ソケットが存在しない場合はエラー */
	if (sock == NULL) {
		trc_data1.label = 20;
		trc_data1.conn = (char *)conn;
		trc_data1.conn_id = conn_id;
		trc_data1.rc = 0;
		trc_data1.tcp_send_state = base->tcp_send_state;	/*P1021359*/
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_TCP_SENDER_WORK,
			&trc_data1, sizeof(trc_data1));
		spin_unlock_irqrestore(&base->base_lock, irq);
		ope_mng_wk->error = HVR_TCP_SENDMSG_ERR_NOSOCK;
		complete(&ope_mng_wk->resp_done);
/*P1021398 delete*/
		return;
	}
/*P1010448 end*/

	/* タイマのタイムアウト時刻より先に応答待ちタイムアウト時刻を計算する */	/*P1021083*/
	ope_mng_wk->resp_timeout = jiffies + HVR_SEC_TO_HZ(ope_mng_wk->timeout);	/*P1010665*//*P1021083*/

	/* 送信応答待ちタイマを起動する(固定値100ms間隔) */	/*P1021083*/
	if (base->self_host.tcp_resp_status != HVR_TM_STS_ACTIVE) {
		interval_time = HVR_MSEC_TO_HZ(HVR_TCP_RES_TIME_MS);	/*P1021083*/
		base->self_host.tcp_resp_to_fn = hvr_tcp_resp_timeout;
		base->self_host.tcp_resp_status = HVR_TM_STS_ACTIVE;
		
		timer = &base->self_host.tcp_resp_timer;
		timeout = jiffies + interval_time;
		fn = base->self_host.tcp_resp_to_fn;
	
		timer_setup(timer, fn, 0);
		timer->expires = timeout;
		mod_timer(timer, timeout);
	}

	/* 送信待ちリストから取り出して応答待ちリストに追加する */			/*P1010448*/
	list_add_tail(&ope_mng_wk->entry, &base->self_host.ope_res_wait_list[conn_id]);	/*P1010448*/

	spin_unlock_irqrestore(&base->base_lock, irq);

	/* パケット送信処理 */
	rc = hvr_tcp_sendope(sock, sk_mutex, conn, ope_mng_wk);	    /*P1020710*/
	if (rc != 0) {
		trc_data1.label = 90;
		trc_data1.conn = (char *)conn;
		trc_data1.conn_id = conn_id;
		trc_data1.rc = rc;
		trc_data1.tcp_send_state = base->tcp_send_state;	/*P1021359*/
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_TCP_SENDER_WORK,
			&trc_data1, sizeof(trc_data1));
		pr_err("hvr_tcp_sender_work error rc=%d.\n", rc);
		/* FIXME: 01-01ではソケットをクローズしない              */
		/*       クローズするためには受信スレッド等の停止が必要    */
		/*       再接続をサポートするときにcloseをする           */
		// kernel_sock_shutdown(sock, SHUT_RDWR);
		// sock_release(sock);
		// sock = NULL;
		// base->self_host.sk_tcp_out[conn_id] = NULL;
		complete(&ope_mng_wk->resp_done);					/*P1010448*/
/*P1021398 delete*/
		return;
	}

	spin_lock_irqsave(&base->base_lock, irq);					/*P1010448*/
	/* 要求受信待ち状態にする */							/*P1010448*/
	ope_mng_wk->status = HVR_TCP_SENDMSG_ST_WAIT_RESP;				/*P1010448*/
	spin_unlock_irqrestore(&base->base_lock, irq);					/*P1010448*/
/*P1010448 delete*/
/*P1021398 delete*/
	return;
}
/*P1010121 end*/
/*P1021398 begin*/
/*# ****************************************************************************
UDP用ソケットの状態変更処理の本体

返り値
 無し

ロック
 必須条件:      無し
 確保解放:      mutex_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
void hvr_change_udp_state(struct hvr_change_state_info *change_state_info)	/*P1021420*/
{
	int rc;
	int err_flag;
	int no_change_state_flag;
	struct hvr_base *base;
	enum hvr_sock_state current_state;
	enum hvr_sock_state next;
	
	struct hvr_t_cluster_change_state_succ	trc_data1;
	struct hvr_t_cluster_change_state_err	trc_data2;
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	
	rc = 0;
	err_flag = 0;
	no_change_state_flag = 0;
	
	base = hvr_get_hvr_base();
	
	/* 確保したスレッド、ソケットの実体のいずれかが、
	 * base構造体のものと一致していない場合はエラー */
	if (change_state_info->recv_th != &base->recv_th ||
	    change_state_info->sk_udp != base->self_host.sk_udp){
		err_flag = 1;
		trc_data2.label = 10;
		trc_data2.line_num = __LINE__;
/*P1021453 begin*/
		trc_data2.change_id = change_state_info->id;
		trc_data2.conn_kind = change_state_info->kind;
		trc_data2.mode = change_state_info->mode;
		trc_data2.current_state = base->udp_state;
		trc_data2.next = change_state_info->next;
		trc_data2.err_flag = err_flag;
		trc_data2.no_change_state_flag = no_change_state_flag;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_CHANGE_STATE_ERR,
			&trc_data2, sizeof(trc_data2));

		change_state_info->rc = -EINVAL;
		return;
/*P1021453 end*/
	}
	
	mutex_lock(&base->sock_state_mutex);
	
	/* UDP用ソケット遷移前の状態 */
	current_state = base->udp_state;
	
	/* UDP用ソケット遷移後の状態 */
	next = change_state_info->next;
	
	switch(current_state) {
	case HVR_SOCK_STATE_NONE:
		/* 遷移先の状態が「未設定」の場合 */
		if(next == HVR_SOCK_STATE_NONE){
			/* なにもしない */
			no_change_state_flag = 1;
			trc_data1.label = 10;
			trc_data1.line_num = __LINE__;
		/* 遷移先の状態が「初期状態」の場合 */
		} else if(next == HVR_SOCK_STATE_INIT){
			rc = hvr_cluseter_udp_to_init_from_none(change_state_info);
			if (rc == 0) {
				trc_data1.label = 20;
				trc_data1.line_num = __LINE__;
			} else {
				err_flag = 1;
				trc_data2.label = 20;
				trc_data2.line_num = __LINE__;
			}
		/* 遷移先の状態が「通信中」の場合 */
		} else if(next == HVR_SOCK_STATE_CONNECTED){
			rc = hvr_cluseter_udp_to_init_from_none(change_state_info);
			if (rc == 0) {
				trc_data1.label = 30;
				trc_data1.line_num = __LINE__;
			} else {
				err_flag = 1;
				trc_data2.label = 30;
				trc_data2.line_num = __LINE__;
				break;
			}
			rc = hvr_cluseter_udp_to_connected_from_init(change_state_info);
			if (rc == 0) {
				trc_data1.label = 40;
				trc_data1.line_num = __LINE__;
			} else {
				err_flag = 1;
				trc_data2.label = 40;
				trc_data2.line_num = __LINE__;
			}
		/* 遷移先の状態が上記以外(ありえない)の場合 */
		} else {
			err_flag = 1;
			trc_data2.label = 50;
			trc_data2.line_num = __LINE__;
		}
		break;
	case HVR_SOCK_STATE_INIT:
		/* 遷移先の状態が「未設定」の場合 */
		if(next == HVR_SOCK_STATE_NONE){
			/* ありえない */
			err_flag = 1;
			trc_data2.label = 60;
			trc_data2.line_num = __LINE__;
		/* 遷移先の状態が「初期状態」の場合 */
		} else if(next == HVR_SOCK_STATE_INIT){
			/* なにもしない */
			no_change_state_flag = 1;
			trc_data1.label = 50;
			trc_data1.line_num = __LINE__;
		/* 遷移先の状態が「通信中」の場合 */
		} else if(next == HVR_SOCK_STATE_CONNECTED){
			rc = hvr_cluseter_udp_to_connected_from_init(change_state_info);
			if (rc == 0) {
				trc_data1.label = 60;
				trc_data1.line_num = __LINE__;
			} else {
				err_flag = 1;
				trc_data2.label = 70;
				trc_data2.line_num = __LINE__;
			}
		/* 遷移先の状態が上記以外(ありえない)の場合 */
		} else {
			err_flag = 1;
			trc_data2.label = 80;
			trc_data2.line_num = __LINE__;
		}
		break;
	case HVR_SOCK_STATE_CONNECTED:
		/* 遷移先の状態が「未設定」の場合 */
		if(next == HVR_SOCK_STATE_NONE){
			/* ありえない */
			err_flag = 1;
			trc_data2.label = 90;
			trc_data2.line_num = __LINE__;
		/* 遷移先の状態が「通信中」の場合 */
		} else if(next == HVR_SOCK_STATE_CONNECTED){
			/* なにもしない */
			no_change_state_flag = 1;
			trc_data1.label = 70;
			trc_data1.line_num = __LINE__;
		/* 遷移先の状態が「初期状態(=切断状態)」の場合 */
		} else if(next == HVR_SOCK_STATE_INIT){
			rc = hvr_udp_to_init_from_connect();
			if (rc == 0) {
				trc_data1.label = 80;
				trc_data1.line_num = __LINE__;
			} else {
				err_flag = 1;
				trc_data2.label = 100;
				trc_data2.line_num = __LINE__;
			}
		/* 遷移先の状態が上記以外(ありえない)の場合 */
		} else {
			err_flag = 1;
			trc_data2.label = 110;
			trc_data2.line_num = __LINE__;
		}
		break;
	default:
		err_flag = 1;
		trc_data2.label = 120;
		trc_data2.line_num = __LINE__;
		break;
	}
	
	/* UDP用ソケットの状態遷移に成功した場合 */
	if (err_flag == 0) {
		/*独自トレース保存*/
		trc_data1.change_id = change_state_info->id;	    /*P1021447*/
		trc_data1.conn_kind = change_state_info->kind;	    /*P1021447*/
		trc_data1.mode = change_state_info->mode;
		trc_data1.current_state = current_state;
		trc_data1.next = next;
		trc_data1.err_flag = err_flag;
		trc_data1.no_change_state_flag = no_change_state_flag;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_CHANGE_STATE_SUCC,
			&trc_data1, sizeof(trc_data1));
	/* UDP用ソケットの状態遷移に失敗した場合 */
	} else {
		/*独自トレース保存*/
		trc_data2.change_id = change_state_info->id;	    /*P1021447*/
		trc_data2.conn_kind = change_state_info->kind;	    /*P1021447*/
		trc_data2.mode = change_state_info->mode;
		trc_data2.current_state = current_state;
		trc_data2.next = next;
		trc_data2.err_flag = err_flag;
		trc_data2.no_change_state_flag = no_change_state_flag;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_CHANGE_STATE_ERR,
			&trc_data2, sizeof(trc_data2));
		
		change_state_info->rc = rc;
	}
	
/*P1021420 delete*/
	mutex_unlock(&base->sock_state_mutex);
}

/*# ****************************************************************************
TCP listen用ソケットの状態変更処理の本体

返り値
 無し

ロック
 必須条件:      無し
 確保解放:      mutex_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
void hvr_change_tcp_listen_state(struct hvr_change_state_info *change_state_info)	/*P1021420*/
{
	int rc;
	int err_flag;
	int no_change_state_flag;
	struct hvr_base *base;
	enum hvr_sock_state current_state;
	enum hvr_sock_state next;
	
	struct hvr_t_cluster_change_state_succ	trc_data1;
	struct hvr_t_cluster_change_state_err	trc_data2;
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	
	rc = 0;
	err_flag = 0;
	no_change_state_flag = 0;
	
	base = hvr_get_hvr_base();
	
	/* 確保したスレッド、ソケットの実体のいずれかが、
	 * base構造体のものと一致していない場合はエラー */
	if (change_state_info->tcp_listener_th != &base->tcp_listener_th ||
	    change_state_info->sk_tcp_lisnter != base->self_host.sk_tcp_lisnter){
		err_flag = 1;
		trc_data2.label = 130;
		trc_data2.line_num = __LINE__;
/*P1021453 begin*/
		trc_data2.change_id = change_state_info->id;
		trc_data2.conn_kind = change_state_info->kind;
		trc_data2.mode = change_state_info->mode;
		trc_data2.current_state = base->tcp_listen_state;
		trc_data2.next = change_state_info->next;
		trc_data2.err_flag = err_flag;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_CHANGE_STATE_ERR,
			&trc_data2, sizeof(trc_data2));

		change_state_info->rc = -EINVAL;
		return;
/*P1021453 end*/
	}
	
	mutex_lock(&base->sock_state_mutex);
	
	/* TCP listen用ソケット遷移前の状態 */
	current_state = base->tcp_listen_state;
	
	/* TCP listen用ソケット遷移後の状態 */
	next = change_state_info->next;
	
	switch(current_state) {
	case HVR_SOCK_STATE_INIT:
		/* 遷移先の状態が「初期状態」の場合 */
		if(next == HVR_SOCK_STATE_INIT){
			/* 何もしない */
			no_change_state_flag = 1;
			trc_data1.label = 90;
			trc_data1.line_num = __LINE__;
		/* 遷移先の状態が「接続待機中」の場合 */
		} else if(next == HVR_SOCK_STATE_CONNECTING){
			rc = hvr_tcp_listen_to_connected_from_init(change_state_info);
			if (rc == 0) {
				trc_data1.label = 100;
				trc_data1.line_num = __LINE__;
			} else {
				err_flag = 1;
				trc_data2.label = 140;
				trc_data2.line_num = __LINE__;
			}
		/* 遷移先の状態が「通信中」の場合 */
		} else if(next == HVR_SOCK_STATE_CONNECTED){
			err_flag = 1;				/*P1021444*/
			trc_data2.label = 110;			/*P1021444*/
			trc_data2.line_num = __LINE__;		/*P1021444*/
#if 0
		/* 遷移先の状態が「切断状態」の場合 */
		} else if(next == HVR_SOCK_STATE_DISCONNECTED){
			/* ありえない*/
			err_flag = 1;
#endif
		/* 遷移先の状態が上記以外(ありえない)の場合 */
		} else {
			err_flag = 1;
			trc_data2.label = 150;
			trc_data2.line_num = __LINE__;
		}
		break;
	case HVR_SOCK_STATE_CONNECTING:
		/* 遷移先の状態が「初期状態」の場合 */
		if(next == HVR_SOCK_STATE_INIT){
			rc = hvr_tcp_listen_to_disconnect_from_connect();
			if (rc == 0) {
				trc_data1.label = 120;
				trc_data1.line_num = __LINE__;
			} else {
				err_flag = 1;
				trc_data2.label = 160;
				trc_data2.line_num = __LINE__;
				break;
			}
			rc = hvr_tcp_listen_to_init_from_disconnect();
			if (rc == 0) {
				trc_data1.label = 130;
				trc_data1.line_num = __LINE__;
			} else {
				err_flag = 1;
				trc_data2.label = 170;
				trc_data2.line_num = __LINE__;
			}
		/* 遷移先の状態が「接続待機中」の場合 */
		} else if(next == HVR_SOCK_STATE_CONNECTING){
			/* 何もしない */
			no_change_state_flag = 1;
			trc_data1.label = 140;
			trc_data1.line_num = __LINE__;
		/* 遷移先の状態が「通信中」の場合 */
		} else if(next == HVR_SOCK_STATE_CONNECTED){
			base->tcp_listen_state = HVR_SOCK_STATE_CONNECTED;
			trc_data1.label = 150;
			trc_data1.line_num = __LINE__;
#if 0
		/* 遷移先の状態が「切断状態」の場合 */
		} else if(next == HVR_SOCK_STATE_DISCONNECTED){
			rc = hvr_tcp_listen_to_disconnect_from_connect();
			if (rc != 0 ) {
				err_flag = 1;
			}
#endif
		/* 遷移先の状態が上記以外(ありえない)の場合 */
		} else {
			err_flag = 1;
			trc_data2.label = 180;
			trc_data2.line_num = __LINE__;
		}
		break;
	case HVR_SOCK_STATE_CONNECTED:
		/* 遷移先の状態が「初期状態」の場合 */
		if(next == HVR_SOCK_STATE_INIT){
			rc = hvr_tcp_listen_to_disconnect_from_connect();
			if (rc == 0) {
				trc_data1.label = 160;
				trc_data1.line_num = __LINE__;
			} else {
				err_flag = 1;
				trc_data2.label = 190;
				trc_data2.line_num = __LINE__;
				break;
			}
			rc = hvr_tcp_listen_to_init_from_disconnect();
			if (rc == 0) {
				trc_data1.label = 170;
				trc_data1.line_num = __LINE__;
			} else {
				err_flag = 1;
				trc_data2.label = 200;
				trc_data2.line_num = __LINE__;
			}
		
		/* 遷移先の状態が「通信中」場合の */
		} else if(next == HVR_SOCK_STATE_CONNECTED){
			/* 何もしない */
			no_change_state_flag = 1;
			trc_data1.label = 180;
			trc_data1.line_num = __LINE__;
#if 0
		/* 遷移先の状態が「切断状態」の場合 */
		} else if(next == HVR_SOCK_STATE_DISCONNECTED){
			rc = hvr_tcp_listen_to_disconnect_from_connect();
			if (rc != 0 ) {
				err_flag = 1;
			}
#endif
		/* 遷移先の状態が上記以外(ありえない)の場合 */
		} else {
			err_flag = 1;
			trc_data2.label = 210;
			trc_data2.line_num = __LINE__;
		}
		break;
#if 0
	case HVR_SOCK_STATE_DISCONNECTED:
		/* 遷移先の状態が「通信中」の場合 *//
		if(next == HVR_SOCK_STATE_INIT){
			rc = hvr_tcp_listen_to_init_from_disconnect();
			//
			err_flag = 1;
		/* 遷移先の状態が「切断状態」の場合 */
		} else if(next == HVR_SOCK_STATE_DISCONNECTED){
			/* 何もしない */
			no_change_state_flag = 1;
		/* 遷移先の状態が「初期状態」の場合 */
		} else if(next == HVR_SOCK_STATE_INIT){
			rc = hvr_tcp_listen_to_init_from_disconnect();
		/* 遷移先の状態が上記以外(ありえない)の場合 */
		} else {
			err_flag = 1;
		}
		break;
#endif
	default:
		err_flag = 1;
		trc_data2.label = 220;
		trc_data2.line_num = __LINE__;
		break;
	}
	
	/* TCP listen用ソケットの状態遷移に成功した場合 */
	if (err_flag == 0) {
		/*独自トレース保存*/
		trc_data1.change_id = change_state_info->id;	    /*P1021447*/
		trc_data1.conn_kind = change_state_info->kind;	    /*P1021447*/
		trc_data1.mode = change_state_info->mode;
		trc_data1.current_state = current_state;
		trc_data1.next = next;
		trc_data1.err_flag = err_flag;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_CHANGE_STATE_SUCC,
			&trc_data1, sizeof(trc_data1));
	/* TCP listen用ソケットの状態遷移に失敗した場合 */
	} else {
		trc_data2.change_id = change_state_info->id;	    /*P1021447*/
		trc_data2.conn_kind = change_state_info->kind;	    /*P1021447*/
		trc_data2.mode = change_state_info->mode;
		trc_data2.current_state = current_state;
		trc_data2.next = next;
		trc_data2.err_flag = err_flag;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_CHANGE_STATE_ERR,
			&trc_data2, sizeof(trc_data2));
		
		change_state_info->rc = rc;
	}
	
/*P1021420 delete*/
	mutex_unlock(&base->sock_state_mutex);
}
/*# ****************************************************************************
TCP受信用ソケットの状態変更処理の本体

返り値
 無し

ロック
 必須条件:      無し
 確保解放:      mutex_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
void hvr_change_tcp_in_state(struct hvr_change_state_info *change_state_info)	/*P1021420*/
{
	int rc;
	int err_flag;
	int no_change_state_flag;
	struct hvr_base *base;
	int connid;
	enum hvr_sock_state current_state;
	enum hvr_sock_state next;
	
	struct hvr_t_cluster_change_state_succ	trc_data1;
	struct hvr_t_cluster_change_state_err	trc_data2;
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	
	rc = 0;
	err_flag = 0;
	no_change_state_flag = 0;
	
	base = hvr_get_hvr_base();
	
	/* 確保したスレッド、ソケットの実体のいずれかが、
	 * base構造体のものと一致していない場合はエラー */
	connid = change_state_info->connid;
	if (change_state_info->tcp_inc_th[connid] != base->tcp_inc_th[connid] ||
	    change_state_info->sk_tcp_inc[connid] != base->self_host.sk_tcp_inc[connid]){
		err_flag = 1;
		trc_data2.label = 230;
		trc_data2.line_num = __LINE__;
/*P1021453 begin*/
		trc_data2.change_id = change_state_info->id;
		trc_data2.conn_kind = change_state_info->kind;
		trc_data2.mode = change_state_info->mode;
		trc_data2.current_state = base->tcp_recv_state;
		trc_data2.next = change_state_info->next;
		trc_data2.err_flag = err_flag;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_CHANGE_STATE_ERR,
			&trc_data2, sizeof(trc_data2));

		change_state_info->rc = -EINVAL;
		return;
/*P1021453 end*/
	}
	
	mutex_lock(&base->sock_state_mutex);
	
	/* TCP 受信用ソケット遷移前の状態 */
	current_state = base->tcp_recv_state;
	
	/* TCP 受信用ソケット遷移後の状態 */
	next = change_state_info->next;
	
	switch(current_state) {
	case HVR_SOCK_STATE_INIT:
		/* 遷移先の状態が「初期状態」の場合 */
		if(next == HVR_SOCK_STATE_INIT){
			/* 何もしない */
			no_change_state_flag = 1;
			trc_data1.label = 190;
			trc_data1.line_num = __LINE__;
		/* 遷移先の状態が「通信中」の場合 */
		} else if(next == HVR_SOCK_STATE_CONNECTED){
			rc = hvr_tcp_recv_to_connected_from_init(change_state_info->newsock);
			if (rc == 0) {
				trc_data1.label = 200;
				trc_data1.line_num = __LINE__;
			} else {
				err_flag = 1;
				trc_data2.label = 240;
				trc_data2.line_num = __LINE__;
			}
#if 0
		/* 遷移先の状態が「切断状態」の場合 */
		} else if(next == HVR_SOCK_STATE_DISCONNECTED){
			/* ありえない */
			err_flag = 1;
#endif
		/* 遷移先の状態が上記以外(ありえない)の場合 */
		} else {
			err_flag = 1;
			trc_data2.label = 250;
			trc_data2.line_num = __LINE__;
		}
		break;
	case HVR_SOCK_STATE_CONNECTED:
		/* 遷移先の状態が「初期状態」の場合 */
		if(next == HVR_SOCK_STATE_INIT){
			//rc = hvr_change_tcp_in_state_init();
			rc = hvr_tcp_recv_to_init(change_state_info);	/*P1021497*/
			if (rc == 0) {
				trc_data1.label = 210;
				trc_data1.line_num = __LINE__;
			} else {
				err_flag = 1;
				trc_data2.label = 260;
				trc_data2.line_num = __LINE__;
			}
		/* 遷移先の状態が「通信中」の場合 */
		} else if(next == HVR_SOCK_STATE_CONNECTED){
			/* 何もしない */
			no_change_state_flag = 1;
			trc_data1.label = 220;
			trc_data1.line_num = __LINE__;
/*P1021500 delete*/
#if 0
		/* 遷移先の状態が「切断状態」の場合 */
		} else if(next == HVR_SOCK_STATE_DISCONNECTED){
			/* 現時点では誰も要求することはない */
			hvr_tcp_inc_to_disconnect_from_connected();
			err_flag = 1;
#endif
		/* 遷移先の状態が上記以外(ありえない)の場合 */
		} else {
			err_flag = 1;
			trc_data2.label = 270;
			trc_data2.line_num = __LINE__;
		}
		break;
#if 0
	case HVR_SOCK_STATE_DISCONNECTED:
		/* 遷移先の状態が「切断状態」の場合 */
		if(next == HVR_SOCK_STATE_DISCONNECTED){
			/* 何もしない */
		/* 遷移先の状態が「初期状態」の場合 */
		} else if(next == HVR_SOCK_STATE_INIT){
			/* 現時点ではmutex_lockをかけてから
			 * 「通信中」→「切断状態」→「初期状態」までを
			 * mutex_lockを外さずに行うため、ここでは何もしない */
			hvr_tcp_inc_to_init_from_disconnect(th, i);
		/*遷移先の状態が上記以外(ありえない)の場合 */
		} else {
			err_flag = 1;
		}
		break;
#endif
	default:
		err_flag = 1;
		trc_data2.label = 280;
		trc_data2.line_num = __LINE__;
		break;
	}
	
	/* TCP受信用ソケットの状態遷移に成功した場合 */
	if (err_flag == 0) {
		/*独自トレース保存*/
		trc_data1.change_id = change_state_info->id;	    /*P1021447*/
		trc_data1.conn_kind = change_state_info->kind;	    /*P1021447*/
		trc_data1.mode = change_state_info->mode;
		trc_data1.current_state = current_state;
		trc_data1.next = next;
		trc_data1.err_flag = err_flag;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_CHANGE_STATE_SUCC,
			&trc_data1, sizeof(trc_data1));
	/* TCP受信用ソケットの状態遷移に失敗した場合 */
	} else {
		/*独自トレース保存*/
		trc_data2.change_id = change_state_info->id;	    /*P1021447*/
		trc_data2.conn_kind = change_state_info->kind;	    /*P1021447*/
		trc_data2.mode = change_state_info->mode;
		trc_data2.current_state = current_state;
		trc_data2.next = next;
		trc_data2.err_flag = err_flag;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_CHANGE_STATE_ERR,
			&trc_data2, sizeof(trc_data2));
		
		change_state_info->rc = rc;
	}
	
/*P1021420 delete*/
	mutex_unlock(&base->sock_state_mutex);
}
/*# ****************************************************************************
TCP送信用ソケットの状態変更処理の本体

返り値
 無し
 

ロック
 必須条件:      無し
 確保解放:      mutex_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
void hvr_change_tcp_out_state(struct hvr_change_state_info *change_state_info)	/*P1021420*/
{
	int rc;
	int err_flag;
	int no_change_state_flag;
	struct hvr_base *base;
	int connid;
	enum hvr_sock_state current_state;
	enum hvr_sock_state next;
	
	struct hvr_t_cluster_change_state_succ	trc_data1;
	struct hvr_t_cluster_change_state_err	trc_data2;
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	
	rc = 0;
	err_flag = 0;
	no_change_state_flag = 0;
	
	base = hvr_get_hvr_base();
	
	/* 確保したスレッド、ソケットの実体のいずれかが、
	 * base構造体のものと一致していない場合はエラー */
	connid = change_state_info->connid;
	if (change_state_info->tcp_out_th[connid] != base->tcp_out_th[connid] ||
	    change_state_info->sk_tcp_out[connid] != base->self_host.sk_tcp_out[connid]){
		err_flag = 1;
		trc_data2.label = 290;
		trc_data2.line_num = __LINE__;
/*P1021453 begin*/
		trc_data2.change_id = change_state_info->id;
		trc_data2.conn_kind = change_state_info->kind;
		trc_data2.mode = change_state_info->mode;
		trc_data2.current_state = base->tcp_send_state;
		trc_data2.next = change_state_info->next;
		trc_data2.err_flag = err_flag;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_CHANGE_STATE_ERR,
			&trc_data2, sizeof(trc_data2));

		change_state_info->rc = -EINVAL;
		return;
/*P1021453 end*/
	}
	
	mutex_lock(&base->sock_state_mutex);
	
	/* TCP 送信用ソケット遷移前の状態 */
	current_state = base->tcp_send_state;
	
	/* TCP 送信用ソケット遷移後の状態 */
	next = change_state_info->next;
	
	switch(current_state) {
	case HVR_SOCK_STATE_INIT:
		/* 遷移先の状態が「初期状態」の場合 */
		if(next == HVR_SOCK_STATE_INIT){
			/* 何もしない */
			no_change_state_flag = 1;
			trc_data1.label = 220;
			trc_data1.line_num = __LINE__;
		/* 遷移先の状態が「接続待機中」の場合 */
		} else if(next == HVR_SOCK_STATE_CONNECTING){
			rc = hvr_tcp_connect_host(change_state_info);
			if (rc == 0) {
				trc_data1.label = 230;
				trc_data1.line_num = __LINE__;
			} else {
/*P1021449 delete*/
				err_flag = 1;
				trc_data2.label = 300;
				trc_data2.retcode = rc;
				trc_data2.line_num = __LINE__;
			}
		/* 遷移先の状態が「通信中」の場合 */
		} else if(next == HVR_SOCK_STATE_CONNECTED){
			rc = hvr_tcp_connect_host(change_state_info);
			if (rc == 0) {
				trc_data1.label = 240;
				trc_data1.line_num = __LINE__;
			} else {
/*P1021449 delete*/
				err_flag = 1;
				trc_data2.label = 310;
				trc_data2.retcode = rc;
				trc_data2.line_num = __LINE__;
				break;
			}
			rc = hvr_tcp_create_recv_thread(change_state_info);
			if (rc == 0) {
				trc_data1.label = 250;
				trc_data1.line_num = __LINE__;
			} else {
				switch (rc) {
				case -EINVAL:
					rc = RC_EINVAL;
					break;
				case -ENOMEM:
					rc = RC_ENOMEM;
					break;
				case -EEXIST:
					rc = RC_EXIST;
					break;
				default:
					rc = RC_ERROR;
					break;
				}
				
				err_flag = 1;
				trc_data2.label = 320;
				trc_data2.retcode = rc;
				trc_data2.line_num = __LINE__;
			}
#if 0
		/* 遷移先の状態が「切断状態」の場合 */
		} else if(next == HVR_SOCK_STATE_DISCONNECTED){
			/* ありえない */
			err_flag = 1;
#endif
		/*遷移先の状態が上記以外(ありえない)の場合 */
		} else {
			err_flag = 1;
			trc_data2.label = 330;
			trc_data2.line_num = __LINE__;
		}
		break;
	case HVR_SOCK_STATE_CONNECTING:
		/* 遷移先の状態が「初期状態」の場合 */
		if(next == HVR_SOCK_STATE_INIT){
			rc = hvr_tcp_send_to_init(change_state_info);	/*P1021497*/
			if (rc == 0) {
				trc_data1.label = 260;
				trc_data1.line_num = __LINE__;
			} else {
				err_flag = 1;
				trc_data2.label = 340;
				trc_data2.line_num = __LINE__;
			}
		/* 遷移先の状態が「接続待機中」の場合 */
		} else if(next == HVR_SOCK_STATE_CONNECTING){
			/* 何もしない */
			no_change_state_flag = 1;
			trc_data1.label = 270;
			trc_data1.line_num = __LINE__;
		/* 遷移先の状態が「通信中」の場合 */
		} else if(next == HVR_SOCK_STATE_CONNECTED){
			rc = hvr_tcp_create_recv_thread(change_state_info);
			if (rc == 0) {
				trc_data1.label = 280;
				trc_data1.line_num = __LINE__;
			} else {
				switch (rc) {
				case -EINVAL:
					rc = RC_EINVAL;
					break;
				case -ENOMEM:
					rc = RC_ENOMEM;
					break;
				case -EEXIST:
					rc = RC_EXIST;
					break;
				default:
					rc = RC_ERROR;
					break;
				}
				
				err_flag = 1;
				trc_data2.label = 350;
				trc_data2.retcode = rc;
				trc_data2.line_num = __LINE__;
			}
#if 0
		/* 遷移先の状態が「切断状態」の場合 */
		} else if(next == HVR_SOCK_STATE_DISCONNECTED){
			/* ありえない */
			err_flag = 1;
#endif
		/* 遷移先の状態が上記以外(ありえない)場合 */
		} else {
			err_flag = 1;
			trc_data2.label = 360;
			trc_data2.line_num = __LINE__;
		}
		break;
	case HVR_SOCK_STATE_CONNECTED:
		/* 遷移先の状態が「初期状態」の場合 */
		if(next == HVR_SOCK_STATE_INIT){
			rc = hvr_tcp_send_to_init(change_state_info);	/*P1021497*/
			if (rc == 0) {
				trc_data1.label = 290;
				trc_data1.line_num = __LINE__;
			} else {
				err_flag = 1;
				trc_data2.label = 370;
				trc_data2.line_num = __LINE__;
			}
		/* 遷移先の状態が「接続待機中」の場合 */
		} else if(next == HVR_SOCK_STATE_CONNECTING){
			/* ありえない */
			err_flag = 1;
			trc_data2.label = 380;
			trc_data2.line_num = __LINE__;
		/* 遷移先の状態が「通信中」の場合 */
		} else if(next == HVR_SOCK_STATE_CONNECTED){
			/* 何もしない */
			no_change_state_flag = 1;
			trc_data1.label = 300;
			trc_data1.line_num = __LINE__;
#if 0
		/* 遷移先の状態が「切断状態」場合 */
		} else if(next == HVR_SOCK_STATE_DISCONNECTED){
			/* 現時点ではmutex_lockをかけてから、
			 *「通信中」→「切断状態」→「初期状態」までを
			 * mutex_lockを外さずに行うため、ここでは何もしない */
			hvr_tcp_out_to_disconnect_from_connected();
#endif
		/* 遷移先の状態が上記以外(ありえない)場合 */
		} else {
			err_flag = 1;
			trc_data2.label = 390;
			trc_data2.line_num = __LINE__;
		}
		break;
#if 0
	case HVR_SOCK_STATE_DISCONNECTED:
		/* 遷移先の状態が「切断状態」の場合 */
		if(next == HVR_SOCK_STATE_DISCONNECTED){
			/* 何もしない */
			no_change_state_flag = 1;
		/* 遷移先の状態が「初期状態」の場合 */
		} else if(next == HVR_SOCK_STATE_INIT){
			/* 現時点ではmutex_lockをかけてから、
			 *「通信中」→「切断状態」→「初期状態」までを
			 * mutex_lockを外さずに行うため、ここでは何もしない */
			//ワークキューに積むときに設定、アドレスチェック
		//	if(th != NULL){
				hvr_tcp_out_to_init_from_disconnect(th, i);//引数
		//	}
		/* 遷移先の状態が上記以外(ありえない)の場合 */
		} else {
			err_flag = 1;
		}
		break;
#endif
	default:
		err_flag = 1;
		trc_data2.label = 400;
		trc_data2.line_num = __LINE__;
		break;
	}
	
	/* TCP送信用ソケットの状態遷移に成功した場合 */
	if (err_flag == 0) {
		/*独自トレース保存*/
		trc_data1.change_id = change_state_info->id;	    /*P1021447*/
		trc_data1.conn_kind = change_state_info->kind;	    /*P1021447*/
		trc_data1.mode = change_state_info->mode;
		trc_data1.current_state = current_state;
		trc_data1.next = next;
		trc_data1.err_flag = err_flag;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_CHANGE_STATE_SUCC,
			&trc_data1, sizeof(trc_data1));
	/* TCP送信用ソケットの状態遷移に失敗した場合 */
	} else {
		/*独自トレース保存*/
		trc_data2.change_id = change_state_info->id;	    /*P1021447*/
		trc_data2.conn_kind = change_state_info->kind;	    /*P1021447*/
		trc_data2.mode = change_state_info->mode;
		trc_data2.current_state = current_state;
		trc_data2.next = next;
		trc_data2.err_flag = err_flag;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_CHANGE_STATE_ERR,
			&trc_data2, sizeof(trc_data2));
		
		change_state_info->rc = rc;
	}
	
/*P1021420 delete*/
	mutex_unlock(&base->sock_state_mutex);
}

/*P1021420 begin*/
/*# ****************************************************************************
ソケット(TCP_listen,TCP_in,TCP_out,UDP)の状態変更処理用ワーカー

返り値
  0: 正常
  0以外: 異常
 
ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
void hvr_change_state_worker(struct work_struct *work)
{
	int	rc;
	struct hvr_base			*base;
	struct hvr_change_state_info	*change_state_info;
	struct hvr_t_cluster_change_state_req	trc_data_req;
	
	
	rc = 0;
	change_state_info = container_of(work, struct hvr_change_state_info, wk);
	memset((void *)&trc_data_req, 0, sizeof(trc_data_req));

	base = hvr_get_hvr_base();
	
	mutex_lock(&base->sock_state_mutex);
	/* ソケットの状態変更を要求したことを示す独自トレース出力 */
	trc_data_req.label = 10;
	trc_data_req.change_id = change_state_info->id;	/* ソケットの状態変更要求番号 */
	strncpy(trc_data_req.function, change_state_info->func, /* 要求した関数 */
			sizeof(trc_data_req.function));
	trc_data_req.line_num = change_state_info->lineno;	/* 要求した関数の行数 */
	trc_data_req.current_state = base->tcp_send_state;	/* ソケットの状態変更前の状態 */
	trc_data_req.next = change_state_info->next;		/* ソケットの状態変更後の状態 */
	trc_data_req.conn_kind = change_state_info->kind;	/* 変更対象の通信路の種別 */
	
	/* 今この瞬間の変更対象のthreadのアドレス */
	trc_data_req.th = change_state_info->tcp_out_th[change_state_info->connid];
	/* 今この瞬間の変更対象のソケットのアドレス */
	trc_data_req.sock = change_state_info->sk_tcp_out[change_state_info->connid];
	
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_CLUSTER_CHANGE_STATE_REQ,
			&trc_data_req, sizeof(trc_data_req));
	mutex_unlock(&base->sock_state_mutex);

	/* NO_WAITモードの場合はそれぞれの処理を行う 
	 * WAITモードの場合は処理順の待ち合わせのためにwqを起動しているので
	 * completeした後にスケジュール元からそれぞれの処理を行う */
	if (change_state_info->mode == HVR_CHNAGE_STATE_MODE_NO_WAIT){
		/* UDP用ソケットの場合 */
		if(change_state_info->kind == HVR_UDP){
			hvr_change_udp_state(change_state_info);
		/* TCP listen用ソケットの場合 */
		} else if(change_state_info->kind == HVR_TCP_LISTEN){
			hvr_change_tcp_listen_state(change_state_info);
		/* TCP 受信用ソケットの場合 */
		} else if(change_state_info->kind == HVR_TCP_IN){
			hvr_change_tcp_in_state(change_state_info);
		/* TCP 送信用ソケットの場合 */
		} else if(change_state_info->kind == HVR_TCP_OUT){
			hvr_change_tcp_out_state(change_state_info);
		/* 上記以外の場合はエラー */
		} else {
			/* NO_WAIT指定のためスケジュールもとで
			 * エラー判定できないのでトレースだけ出す */
			trc_data_req.label = 20;
			hvr_global_trc(HVR_TRC_MAIN, HVR_T_CLUSTER_CHANGE_STATE_REQ,
				&trc_data_req, sizeof(trc_data_req));
		}
	} else {
		complete(&change_state_info->work_wait);
		wait_for_completion_interruptible(&change_state_info->change_state_wait); /*P1021456*/
	}
	
	kfree(change_state_info);

}
/*P1021420 end*/

/*# ****************************************************************************
ソケット(TCP_listen,TCP_in,TCP_out,UDP)の状態変更を要求する

返り値
  0: 正常
  0以外: 異常
 
ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
int hvr_change_state(
	int kind,		/* 変更対象の種別  [tcp_in|tcp_out|tcp_listen|udp]*/
	int next,		/* 遷移先のソケットの状態 */
	int mode,		/* 状態遷移の同期、非同期 */
	int type,		/* TCP_OUTの場合の呼び出し処理activate or reconnect */
	int host_disconnect,	/* ホスト切り離し要求の有無 0:無 1:有*/
	struct socket *newsock,	/* 新たに割り当てた受信ソケット */
	const char *func,	/* 要求元の関数名 */
	int lineno)		/* 要求元の関数の行数 */
{
	int i;
	int rc;
	unsigned long irq;
	int	connid;
	struct hvr_base *base;
	struct hvr_change_state_info *change_state_info;
	
	
	rc = 0;
	
	base = hvr_get_hvr_base();
	
	change_state_info = kmalloc(sizeof(struct hvr_change_state_info), GFP_KERNEL);
	if(change_state_info == NULL){
		return(-ENOMEM);
	}
	memset(change_state_info, 0, sizeof(struct hvr_change_state_info));
	
	/* 状態遷移用構造体に情報をセット */
	change_state_info->kind = kind;
/*P1021420 delete*/
	change_state_info->next = next;
	change_state_info->mode = mode;
	change_state_info->type = type;
	change_state_info->host_disconnect = host_disconnect;
	change_state_info->newsock = newsock;
	change_state_info->func = func;
	change_state_info->lineno = lineno;
	
	spin_lock_irqsave(&base->base_lock, irq);
	
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		if (base->cluster.host[i] == NULL) {
			continue;
		}
		if (base->cluster.host[i] != &base->self_host) {
			change_state_info->conn = hvr_get_connection_by_hosts(
				&base->self_host ,base->cluster.host[i]);
/*P1020084 begin*/
			/* 接続が取得できなかった場合(通常あり得ない)はエラー */
			if (change_state_info->conn == NULL) {
				spin_unlock_irqrestore(&base->base_lock, irq);
				kfree(change_state_info);
				return (-EINVAL);
			}
/*P1020084 end*/
			change_state_info->connid = i;
			break;
		}
	}
	
	connid = change_state_info->connid;
	change_state_info->recv_th = &base->recv_th;
	change_state_info->tcp_listener_th = &base->tcp_listener_th;
	change_state_info->tcp_inc_th[connid] = base->tcp_inc_th[connid];
	change_state_info->tcp_out_th[connid] = base->tcp_out_th[connid];

	
	change_state_info->sk_udp = base->self_host.sk_udp;
	change_state_info->sk_tcp_lisnter = base->self_host.sk_tcp_lisnter;
	change_state_info->sk_tcp_inc[connid] = base->self_host.sk_tcp_inc[connid];
	change_state_info->sk_tcp_out[connid] = base->self_host.sk_tcp_out[connid];
	
	/* ソケットの状態変更要求番号を更新 */
	base->cluster.state_id++; 
	change_state_info->id = base->cluster.state_id;		    /*P1021447*/
	
/*P1021420 delete*/
	spin_unlock_irqrestore(&base->base_lock, irq);
	
/*P1021420 begin*/
	/* 状態変更処理用wqをスケジュールする 
	 * WAITモードの場合でも、処理順を守るためにwqをスケジュールし、
	 * wq完了を待ち合わせてから動作させる */
	if (change_state_info->mode == HVR_CHNAGE_STATE_MODE_WAIT){
		init_completion(&change_state_info->change_state_wait);
		init_completion(&change_state_info->work_wait);
	}
	INIT_WORK(&change_state_info->wk, hvr_change_state_worker);
	queue_work(base->cluster.change_state_wq, &change_state_info->wk);
	
	if (change_state_info->mode == HVR_CHNAGE_STATE_MODE_WAIT){
		/* ワークキューの完了を待ち合わせ */
		rc = wait_for_completion_killable(&change_state_info->work_wait); /*P1021456*/
		if (rc != 0) {					/*P1021456*/
			change_state_info->rc = rc;		/*P1021456*/
			complete(&change_state_info->change_state_wait); /*P1021456*/
			return (-ERESTARTSYS);			/*P1021456*/
		}						/*P1021456*/
		
		/* UDP用ソケットの場合 */
		if(change_state_info->kind == HVR_UDP){
			hvr_change_udp_state(change_state_info);
		/* TCP listen用ソケットの場合 */
		} else if(change_state_info->kind == HVR_TCP_LISTEN){
			hvr_change_tcp_listen_state(change_state_info);
		/* TCP 受信用ソケットの場合 */
		} else if(change_state_info->kind == HVR_TCP_IN){
			hvr_change_tcp_in_state(change_state_info);
		/* TCP 送信用ソケットの場合 */
		} else if(change_state_info->kind == HVR_TCP_OUT){
			hvr_change_tcp_out_state(change_state_info);
		/* 上記以外の場合はエラー */
		} else {
			change_state_info->rc = -EINVAL;
		}
		rc = change_state_info->rc;
		/* 次のNO_WAITが先に動作しないように待っている処理を起こす */
		complete(&change_state_info->change_state_wait);
	}
/*P1021420 end*/
	return rc;
}
/*P1021398 end*/

/*# ****************************************************************************
TCP listen用ソケットの通信中→切断状態への状態遷移

返り値
 無し

ロック
 必須条件:      mutex_lock					*P1021299*
 確保解放:      base_lock
 解放確保:      mutex_lock					*P1021299*
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
int hvr_tcp_listen_to_disconnect_from_connect(void)
{
	struct hvr_base *base;
	struct hvr_thread *th;
	struct socket *sock;
	int rc;

	base = hvr_get_hvr_base();

/*P1021299 delete*/
	/* TCP listen用スレッドを取得する */
	th = &base->tcp_listener_th;

	if (th != NULL){
		/* TCP listen用ソケットを取得する */
		sock = th->host->sk_tcp_lisnter;

		if (sock != NULL) {
			/* TCP listen用ソケット停止する */
/*P1021299 delete*/
			kernel_sock_shutdown(sock, SHUT_RDWR);	/*P1021364*/
/*P1021299 delete*/
		}

		/* TCP listen用待ち受けスレッドの状態を停止に変更 */
		th->state = HVR_THREAD_STOP;
		/* TCP listen用待ち受けスレッドを停止する */
/*P1021299 delete*/
/*P1021398 begin */
			rc = kthread_stop(th->task);
			if (rc != 0) {
				return rc;
			}
/*P1021299 delete*/
	}							    /*P1021280*/
	/* TCP listen用ソケットの状態を切断状態に変更 */
	base->tcp_listen_state = HVR_SOCK_STATE_DISCONNECTED;
/*P1021398 end */
	return(0);
}

/*# ****************************************************************************
TCP listen用ソケットの切断状態→初期状態への状態遷移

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
int hvr_tcp_listen_to_init_from_disconnect(void)
{
	struct hvr_base *base;
	struct socket *sock;
	struct hvr_thread *th;
	unsigned long irq;

	base = hvr_get_hvr_base();

/*P1021398 delete*/
	
	spin_lock_irqsave(&base->base_lock, irq);
/*P1021313 delete*/

	/* TCP listen用スレッドを取得する */
	th = &base->tcp_listener_th;
	if (th != NULL){
		/* TCP listen用ソケットを取得する */
		sock = th->host->sk_tcp_lisnter;
		if (sock != NULL) {
			/* TCP listen用ソケット開放する */
			spin_unlock_irqrestore(&base->base_lock, irq);
			sock_release(sock);
			/* TCP listen用ソケットのポインタをNULLクリアにする */	/*P1021255*/
			th->host->sk_tcp_lisnter = NULL;			/*P1021255*/
			spin_lock_irqsave(&base->base_lock, irq);   /*P1021274*/
		}
/*P1021398 begin*/
/*P1021475 delete*/
	}
	spin_unlock_irqrestore(&base->base_lock, irq);
/*P1021398 end*/

	/* TCP listen用ソケットの状態を初期状態に変更 */			/*P1021313*/
	base->tcp_listen_state = HVR_SOCK_STATE_INIT;				/*P1021313*/

	return 0;
/*P1021398 delete*/
}


/*# ****************************************************************************
TCP受信用ソケットの通信中→切断状態への状態遷移

返り値
 0			正常
 0以外		切断対象ソケットに対する関連タスク(スレッド)のexit code

ロック
 必須条件:      無し
 確保解放:      base_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
int hvr_tcp_inc_to_disconnect_from_connected(void)
{
	struct hvr_base *base;
	struct hvr_thread *th;
	struct socket *sock;
	unsigned long irq;
	int i;
	int rc;

	base = hvr_get_hvr_base();

/*P1021325 delete*/
	spin_lock_irqsave(&base->base_lock, irq);
	if (base->tcp_recv_state != HVR_SOCK_STATE_CONNECTED) {	    /*P1021347*/
		spin_unlock_irqrestore(&base->base_lock, irq);	    /*P1021347*/
		return 0;					    /*P1021347*/
	}							    /*P1021347*/
/*P1021313 delete*/
	
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		/* TCP受信スレッドを取得する */
		th = base->tcp_inc_th[i];
		if (th == NULL){
			continue;
		}
/*P1021325 begin*/
		if (base->tcp_recv_state == HVR_SOCK_STATE_DISCONNECTED || 
		   th->state == HVR_THREAD_STOP) {
			continue;
		}
/*P1021325 end*/
		/* TCP受信用ソケットを取得する */
		sock = th->host->sk_tcp_inc[i];

		if (sock != NULL) {			/*P1021263*/
			/* TCP受信用ソケット停止する */
			spin_unlock_irqrestore(&base->base_lock, irq);
			kernel_sock_shutdown(sock, SHUT_RDWR);	/*P1021364*/
			spin_lock_irqsave(&base->base_lock, irq);   /*P1021274*/
		}					/*P1021263*/
		/* TCP受信用スレッドの状態を停止に変更 */
		th->state = HVR_THREAD_STOP;
		spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021264*/
		/* TCP受信用スレッドを停止する */
/*P1021325 delete*/
		/* kthread_stopはスリープ可能なので、spinlock外で呼ぶ */	/*P1021264*/
		rc = kthread_stop(th->task);
		if (rc != 0) {
			return rc;
		}
/*P1021325 delete*/
		spin_lock_irqsave(&base->base_lock, irq);	/*P1021264*/
	}
	spin_unlock_irqrestore(&base->base_lock, irq);		/*P1021398*/
	
	/* TCP 受信用ソケットの状態を切断状態に変更 */		/*P1021313*/
	base->tcp_recv_state = HVR_SOCK_STATE_DISCONNECTED;	/*P1021313*/


/*P1021325 delete*/
	
	return(0);
}

/*# ****************************************************************************
TCP受信用ソケットの切断状態→初期状態への状態遷移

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
void hvr_tcp_inc_to_init_from_disconnect(struct hvr_thread *th, int connid)
{
	struct hvr_base *base;
	/*P1021268 delete*/
	unsigned long irq;

	base = hvr_get_hvr_base();

/*P1021325 begin*/
	if (base->tcp_recv_state != HVR_SOCK_STATE_DISCONNECTED) {
		return;
	}
/*P1021325 end*/
	spin_lock_irqsave(&base->base_lock, irq);
/*P1021313 delete*/
	
	if (th->host->sk_tcp_inc[connid] != NULL) {	/*P1021263*/
		/* TCP受信用ソケットを開放する */
		spin_unlock_irqrestore(&base->base_lock, irq);	    /*P1021274*/
		sock_release(th->host->sk_tcp_inc[connid]);
		spin_lock_irqsave(&base->base_lock, irq);
		th->host->sk_tcp_inc[connid] = NULL;	/*P1021268*/
	}						/*P1021263*/

	/* TCP 受信スレッドを開放する */
	kfree(th);

	base->tcp_inc_th[connid] = NULL;
	
	spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021398*/
	
	/* TCP受信用ソケットの状態を初期状態に変更 */	/*P1021313*/
	base->tcp_recv_state = HVR_SOCK_STATE_INIT;	/*P1021313*/


/*P1021325 delete*/

}
/*# ****************************************************************************
TCP 送信用ソケットの切断状態への状態遷移

返り値
 無し

ロック
 必須条件:      mutex_lock
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
int hvr_tcp_recv_to_init(					/*P1021497*/
	struct hvr_change_state_info *change_state_info)	/*P1021497*/
{
	struct hvr_base *base;
/*P1021325 delete*/
	struct hvr_thread *th;			/*P1021325*/
	int i;					/*P1021325*/
	unsigned long irq;			/*P1021497*/
	struct hvr_connection *conn;		/*P1021497*/

	irq = 0;				/*P1021497*/
	conn = NULL;				/*P1021497*/
	base = hvr_get_hvr_base();

/*P1021398 delete*/
/*P1021356 delete*/

	if (base->tcp_recv_state == HVR_SOCK_STATE_CONNECTED) {	/*P1021356*/
/*P1021325 begin*/
/*P1021356 delete*/
		hvr_tcp_inc_to_disconnect_from_connected();
		/* hvr_tcp_inc_to_disconnect_from_connectedのリターンコードに関わらず
		 * tcp通信制御情報は初期化が必要なため、戻り値参照不要。 P1021480
		 */
		th = NULL;												/*P1021374*/
		for (i = 0; i < HVR_MAX_CONNECTION; i++) {
			/* TCP受信スレッドを取得する */
			th = base->tcp_inc_th[i];
			if (th != NULL){
				break;
			}
		}
/*P1021374 begin*/
		/* th(作成済みスレッド)の数はr01-02においては最大1つを想定している。 */
		/* そのため、for(i)の中でのth開放ではなく、本パスによる開放としている。 */
		if (th != NULL) {
			/* hvr_tcp_inc_to_init_from_disconnectで
			 * 受信スレッドを開放するので先に
			 * connを取得しておく
			 */					/*P1021497*/
			conn = hvr_get_connection_by_hosts(	/*P1021497*/
					th->host, 		/*P1021497*/
					th->host_peer);		/*P1021497*/
			hvr_tcp_inc_to_init_from_disconnect(th, i);
/*P1021497 begin*/
			/* TCP通信失敗で呼び出された場合はclusterを切断する */
			if ((conn != NULL) &&
			    (change_state_info->host_disconnect == 1)) {
				spin_lock_irqsave(&base->base_lock, irq);
				hvr_host_disconnect(conn);
				spin_unlock_irqrestore(&base->base_lock, irq);
			}
/*P1021497 end*/
		}
		else {
			return -EINVAL;
		}
/*P1021374 end*/
/*P1021356 delete*/
/*P1021325 end*/
	}
/*P1021398 delete*/
	return 0;
}
/*# ****************************************************************************
TCP送信用ソケットの通信中→切断状態への状態遷移

返り値
 無し

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
int hvr_tcp_out_to_init_from_connecting(void)
{
	struct hvr_base *base;
	struct socket *sock;
	int i;

	base = hvr_get_hvr_base();

/*P1021313 delete*/
	
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		/* TCP送信用ソケットを取得する */
		sock = base->self_host.sk_tcp_out[i];

		if (sock == NULL){
			continue;
		}
		/* TCP送信用ソケット停止する */
		kernel_sock_shutdown(sock, SHUT_RDWR);			/*P1021364*/
		
		/* TCP送信用ソケットを開放する */
		sock_release(sock);
		sock = NULL;
	}
	
/*P1021398 delete*/
	/* TCP送信用ソケットの状態を初期状態に変更 */			/*P1021313*/
	base->tcp_send_state = HVR_SOCK_STATE_INIT;			/*P1021313*/
/*P1021398 delete*/

	return 0;
}

/*# ****************************************************************************
TCP送信用ソケットの通信中→切断状態への状態遷移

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
int hvr_tcp_out_to_disconnect_from_connected(void)
{
	struct hvr_base *base;
	struct hvr_thread *th;
	struct socket *sock;
	unsigned long irq;
	struct list_head req_work_list;
	struct list_head res_work_list;
	struct hvr_tcp_sendmsg_mng *ope_mng;
	struct hvr_tcp_sendmsg_mng *ope_mng_end;
	int i;
	int rc;

	base = hvr_get_hvr_base();
	INIT_LIST_HEAD(&req_work_list);
	INIT_LIST_HEAD(&res_work_list);

/*P1021325 delete*/
/*P1021313 delete*/
	base = hvr_get_hvr_base();				/*P1021355*/
	if (base->tcp_send_state != HVR_SOCK_STATE_CONNECTED) {	/*P1021355*/
		return 0;					/*P1021355*/
	}							/*P1021355*/

	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		/* TCP送信の応答待ち受け用スレッドを取得する */
		th = base->tcp_out_th[i];
		if (th == NULL){
			continue;
		}
/*P1021325 begin*/
		if (base->tcp_send_state == HVR_SOCK_STATE_DISCONNECTED ||
		    th->state == HVR_THREAD_STOP) {
			continue;
		}
/*P1021325 end*/
		/* TCP送信用ソケットを取得する */
		sock = th->host->sk_tcp_out[i];

		if (sock != NULL) {				/*P1021263*/
			/* TCP送信用ソケット停止する */
			kernel_sock_shutdown(sock, SHUT_RDWR);	/*P1021364*/
		}						/*P1021263*/

		/* TCP送信の応答待ち受け用スレッドの状態を停止に変更 */
		th->state = HVR_THREAD_STOP;
		/* TCP送信の応答待ち受け用スレッドを停止する */
/*P1021325 delete*/
		rc = kthread_stop(th->task);
		if (rc != 0) {
			return rc;
		}
/*P1021325 delete*/

		spin_lock_irqsave(&base->base_lock, irq);		/*P1021320*/
		/* 要求待ちリスト内全ての要求に対してコールバック関数を呼びだし、
		 * リストから削除する。 */
		list_for_each_entry_safe(ope_mng, ope_mng_end,
			 &base->self_host.ope_req_wait_list[i], entry) {
			list_del_init(&ope_mng->entry);
			list_add_tail(&ope_mng->entry, &req_work_list);
		}
		spin_unlock_irqrestore(&base->base_lock, irq);		/*P1021320*/

		list_for_each_entry_safe(ope_mng, ope_mng_end,
			&req_work_list, entry) {
			/* オペレーションの結果を設定 */
			ope_mng->result = -ECONNRESET;
			ope_mng->resp_packet_body = NULL;
			ope_mng->resp_packet_size = 0;

			/* コールバック関数を起動する */
			if (ope_mng->resp_fn != NULL) {
				ope_mng->resp_fn(ope_mng);
			} else {
				hvr_tcp_destroy_sendmng(ope_mng);
			}
		}

		/* 送信用workqueueを空にする */				/*P1021340*/
		flush_workqueue(base->sendctrl_wq);			/*P1021340*/
		
		/* TCPの応答待ちタイマーを削除 */			/*P1021320*/
		del_timer_sync(&base->self_host.tcp_resp_timer);	/*P1021320*/
		spin_lock_irqsave(&base->base_lock, irq);		/*P1021320*/
		base->self_host.tcp_resp_status = HVR_TM_STS_DEAD;	/*P1021320*/
		spin_unlock_irqrestore(&base->base_lock, irq);		/*P1021340*/
		
		/* TCPの応答監視用タイマー用のworkqueueを空にする */	/*P1021340*/
		hvr_flush_work(&base->self_host.connections[i]->timeout_work);	/*P1021340*/
		spin_lock_irqsave(&base->base_lock, irq);		/*P1021340*/

		/* 応答待ちリスト内全ての要求に対してコールバック関数を呼びだし、
		 * リストから削除する。 */
		list_for_each_entry_safe(ope_mng, ope_mng_end,
			 &base->self_host.ope_res_wait_list[i], entry) {
			list_del_init(&ope_mng->entry);
			list_add_tail(&ope_mng->entry, &res_work_list);
		}
		spin_unlock_irqrestore(&base->base_lock, irq);		/*P1021320*/

		list_for_each_entry_safe(ope_mng, ope_mng_end,
			&res_work_list, entry) {
			/* オペレーションの結果を設定 */
			ope_mng->result = -ECONNRESET;
			ope_mng->resp_packet_body = NULL;
			ope_mng->resp_packet_size = 0;

			/* コールバック関数を起動する */
			if (ope_mng->resp_fn != NULL) {
				ope_mng->resp_fn(ope_mng);
			} else {
				hvr_tcp_destroy_sendmng(ope_mng);
			}
		}
	}
	
/*P1021398 delete*/
	/* TCP送信用ソケットの状態を切断状態に変更 */		/*P1021313*/
	base->tcp_send_state = HVR_SOCK_STATE_DISCONNECTED;	/*P1021313*/
/*P1021398 delete*/
	
/*P1021325 delete*/
	
	return 0;
}

/*# ****************************************************************************
TCP送信用ソケットの切断状態→初期状態への状態遷移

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
void hvr_tcp_out_to_init_from_disconnect(struct hvr_thread *th, int connid)
{
	struct hvr_base *base;
	/*P1021268 delete*/
	unsigned long irq;

	base = hvr_get_hvr_base();

/*P1021325 begin*/
	if (base->tcp_send_state == HVR_SOCK_STATE_INIT) {
		return;
	}
/*P1021325 end*/
	spin_lock_irqsave(&base->base_lock, irq);
/*P1021313 delete*/

	if (th->host->sk_tcp_out[connid] != NULL) {	/*P1021263*/
		/* TCP送信用ソケットを開放する */
		spin_unlock_irqrestore(&base->base_lock, irq);      /*P1021274*/
		sock_release(th->host->sk_tcp_out[connid]);
		spin_lock_irqsave(&base->base_lock, irq);
		th->host->sk_tcp_out[connid] = NULL;	/*P1021268*/
	}						/*P1021263*/

	/* TCP送信の応答待ち受け用スレッドを開放する */
	kfree(th);

	base->tcp_out_th[connid] = NULL;
	
	spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021398*/
	
	/* TCP送信用ソケットの状態を初期状態に変更 */	/*P1021313*/
	base->tcp_send_state = HVR_SOCK_STATE_INIT;	/*P1021313*/
	
/*P1021398 delete*/

/*P1021325 delete*/

}
/*# ****************************************************************************
TCP 送信用ソケットの切断状態への状態遷移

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
int hvr_tcp_send_to_init(					/*P1021497*/
	struct hvr_change_state_info *change_state_info)	/*P1021497*/
{
	struct hvr_base *base;
	int rc;
	struct hvr_thread *th;				/*P1021325*/
	int i;						/*P1021325*/
	unsigned long irq;				/*P1021497*/
	struct hvr_connection *conn;			/*P1021497*/

	irq = 0;					/*P1021497*/
	conn = NULL;					/*P1021497*/
	base = hvr_get_hvr_base();

/*P1021398 begin*/
	if (base->tcp_send_state == HVR_SOCK_STATE_CONNECTING){ /*P1021339*/
		rc = hvr_tcp_out_to_init_from_connecting();
		if (rc != 0) {
			return rc;
		}
	} else if (base->tcp_send_state == HVR_SOCK_STATE_CONNECTED) { /*P1021339*/
/*P1021325 begin*/
		hvr_tcp_out_to_disconnect_from_connected();
		th = NULL;												/*P1021374*/
		for (i = 0; i < HVR_MAX_CONNECTION; i++) {
			/* TCP受信スレッドを取得する */
			th = base->tcp_out_th[i];
			if (th != NULL){
				break;
			}
		}
/*P1021374 begin*/
		/* th(作成済みスレッド)の数はr01-02においては最大1つを想定している。 */
		/* そのため、for(i)の中でのth開放ではなく、本パスによる開放としている。 */
		if (th != NULL) {
			/* hvr_tcp_out_to_init_from_disconnectで
			 * 送信スレッドを開放するので先に
			 * connを取得しておく
			 */					/*P1021497*/
			conn = hvr_get_connection_by_hosts(	/*P1021497*/
					th->host, 		/*P1021497*/
					th->host_peer);		/*P1021497*/
			hvr_tcp_out_to_init_from_disconnect(th, i);
/*P1021497 begin*/
			/* TCP通信失敗で呼び出された場合はclusterを切断する */
			if ((conn != NULL) &&
			    (change_state_info->host_disconnect == 1)) {
				spin_lock_irqsave(&base->base_lock, irq);
				hvr_host_disconnect(conn);
				spin_unlock_irqrestore(&base->base_lock, irq);
			}
/*P1021497 end*/
		}
		else {
			return -EINVAL;
		}
/*P1021374 end*/
/*P1021325 end*/
	}
/*P1021398 end*/
	return 0;
}

/*# ****************************************************************************
UDP用ソケットの状態を「初期状態」にする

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
int hvr_cluseter_udp_to_init_from_none(
	struct  hvr_change_state_info *change_state_info)	/*P1021398*/
{
	int rc;
	unsigned long irq;
	struct hvr_base *base;
	struct hvr_thread *th;					/*P1021398*/
	struct hvr_t_cluster_udp_to_init_err	trc_data1;	/*P1021262*/
	
	base = hvr_get_hvr_base();
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	
	th = change_state_info->recv_th;			/*P1021398*/
	
/*P1021398 delete*/
	
	hvr_thread_init(&base->recv_th, &base->self_host, "hvrdrecv");
	
/*P1021398 delete*/
	
	/* UDP用ソケットを作成、バインドする */
	th->host->sk_udp = hvr_udp_socket_bind(th->host);
	if (IS_ERR(th->host->sk_udp)) {
		rc = PTR_ERR(th->host->sk_udp);
		
		/* 独自トレース */
		trc_data1.label = 10;
		trc_data1.line_num = __LINE__;
		trc_data1.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_CLUSTER_UDP_TO_INIT_ERR,	/*P1021262*/
			&trc_data1, sizeof(trc_data1));
		
		/* hvr_udp_socket_bind()内ではエラーの場合、
		 * UDP用ソケットは停止、解放するため
		 * ここではUDP用ソケットを停止、解放しない
		 */
/*P1021398 delete*/
		return rc;
	}
	
	/* UDP受信スレッドが作成されていない場合は作成する */
	if (th->task == NULL) {
		th->task = kthread_create(hvr_recv_worker, th, th->name);
		if (IS_ERR(th->task)) {
			rc = PTR_ERR(th->task);
			
			/* 独自トレース保存 */
			trc_data1.label = 20;
			trc_data1.line_num = __LINE__;
			trc_data1.rc = rc;
			hvr_global_trc(HVR_TRC_MAIN,
				HVR_T_CLUSTER_UDP_TO_INIT_ERR,	/*P1021262*/
				&trc_data1, sizeof(trc_data1));
			
			if (th->host->sk_udp != NULL) {
				/* UDP用ソケットを停止する */
				kernel_sock_shutdown(th->host->sk_udp, SHUT_RDWR);
				
				/* UDP用ソケットを解放する */
				sock_release(th->host->sk_udp);
				
				/* UDP用ソケットのポインタをNULLクリアにする */
				th->host->sk_udp = NULL;
			}
/*P1021398 delete*/
			return rc;
		}
	}
	
	/* UDP受信ソケットの状態を「初期状態」へ遷移する */
	base->udp_state = HVR_SOCK_STATE_INIT;
	
	/* UDP受信スレッドの状態を「初期化中状態」へ遷移する */
	spin_lock_irqsave(&base->base_lock, irq);	/*P1021398*/
	th->state = HVR_THREAD_INITIALIZING;
	spin_unlock_irqrestore(&base->base_lock, irq);	/*P1021398*/
	
	return 0;
}

/*# ****************************************************************************
UDP用ソケットの状態を「通信中」にする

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
int hvr_cluseter_udp_to_connected_from_init(
	struct  hvr_change_state_info *change_state_info)	/*P1021398*/
{
	struct hvr_base *base;
	struct hvr_thread *th;						/*P1021398*/
	struct hvr_t_cluster_udp_to_connected_ent	trc_data1;	/*P1021262*/
	struct hvr_t_cluster_udp_to_connected_ret	trc_data2;	/*P1021262*/
	
	base = hvr_get_hvr_base();
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset((void *)&trc_data2, 0, sizeof(trc_data2));
	
	trc_data1.line_num = __LINE__;
	trc_data1.udp_state = HVR_SOCK_STATE_INIT;
	hvr_global_trc(HVR_TRC_MAIN,
		       HVR_T_CLUSTER_UDP_TO_CONNECTED_ENT,		/*P1021262*/
		       &trc_data1, 
		       sizeof(trc_data1));
	
/*P1021398 begin*/
	base = hvr_get_hvr_base();
	
	/* UDP受信スレッドを起動する */
	th = change_state_info->recv_th;			/*P1021398*/
	th->state = HVR_THREAD_RUNNING;
	wake_up_process(th->task);
	
	/* UDP用ソケットの状態を「通信中」へ遷移する */
	base->udp_state = HVR_SOCK_STATE_CONNECTED;
	
/*P1021398 end*/
	
	trc_data1.line_num = __LINE__;
	trc_data1.udp_state = HVR_SOCK_STATE_CONNECTED;
	hvr_global_trc(HVR_TRC_MAIN,
		       HVR_T_CLUSTER_UDP_TO_CONNECTED_RET,		/*P1021262*/
		       &trc_data2, 
		       sizeof(trc_data2));
	
	return 0;
}
/*P1021398 begin*/
/*# ****************************************************************************
UDP用ソケットの通信中→初期状態(=切断状態)への状態遷移

返り値
 無し

ロック
 必須条件:      無し
 確保解放:      無し
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
int hvr_udp_to_init_from_connect(void)
{
	int rc;
	struct hvr_base *base;
	
	struct hvr_t_cluster_udp_queue_clear_err trc_data1;
	
	rc = 0;
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	
	base = hvr_get_hvr_base();
	/* 送信キュー内の要求をすべて取り出し、エラーで要求元に返す */
	rc = hvr_cluseter_udp_send_queue_clear();
	if (rc != 0 ) {
		/* 独自トレース保存 */
		trc_data1.label = 10;
		trc_data1.line_num = __LINE__;
		trc_data1.udp_state =
			base->udp_state;
		trc_data1.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_UDP_QUEUE_CLEAR_ERR,
			&trc_data1, sizeof(trc_data1));
		return rc;
	}
	
	/* 受信キュー内の要求をすべて取り出し、エラーで要求元に返す */
	rc = hvr_cluseter_udp_recv_queue_clear();
	if (rc != 0 ) {
		/* 独自トレース保存 */
		trc_data1.label = 20;
		trc_data1.line_num = __LINE__;
		trc_data1.udp_state =
			base->udp_state;
		trc_data1.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN,
			HVR_T_CLUSTER_UDP_QUEUE_CLEAR_ERR,
			&trc_data1, sizeof(trc_data1));
		return rc;
	}
	
	/* UDP用ソケットの状態を「初期状態」へ遷移する */
	base->udp_state = HVR_SOCK_STATE_INIT;
	
	return 0;
}
/*P1021398 end*/
/*# ****************************************************************************
TCP listen用ソケットの状態を「通信中」にする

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
int hvr_tcp_listen_to_connected_from_init(
	struct  hvr_change_state_info *change_state_info)	/*P1021398*/
{
	int rc;				/*! 呼び出した関数の戻り値 */
	struct hvr_base *base;		/*! base構造体 */
	struct hvr_host *host_self;	/*! 自ホストの情報 */
	struct socket *socket;
	int retry;
	struct hvr_thread *th;					/*P1021398*/

	struct hvr_t_tcp_listen_sock_connected_err	trc_data1;
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	
	socket = NULL;
	retry = 0;
	
	base = hvr_get_hvr_base();
	th = change_state_info->tcp_listener_th;	/*P1021398*/
	host_self = &base->self_host;
	
/*P1021398 delete*/
	
/*P1021257 begin*/
	hvr_thread_init(th, host_self, "hvrdlistener");
	
	/* TCP listen用待ち受けスレッドを起動する */
	rc = hvr_run_tcp_listener(&base->tcp_listener_th, change_state_info->type);
	if (rc != 0) {
		/* 独自トレース保存 */
		trc_data1.label = 10;
		trc_data1.line_num = __LINE__;
		trc_data1.rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, 
			HVR_T_TCP_LISTEN_SOCK_CONNECTED_ERR,
			&trc_data1, sizeof(trc_data1));
		
/*P1021398 delete*/
		return rc;	/*P1021473*/
	}
	
/*P1021398 delete*/
/*P1021310 delete*/
	
	return(0);
}
/*P1021257 end*/

/*# ****************************************************************************
TCP 受信用ソケットの状態を「通信中」にする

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
int hvr_tcp_recv_to_connected_from_init(struct socket *newsock)	/*P1021261*//*P1021398*/
					/* i  : ioctlの引数(カーネル空間) */
{
	int rc;				/*! 呼び出した関数の戻り値 */
	int i;				/*! ループ用カウンタ */
	struct hvr_base *base;		/*! base構造体 */
	struct hvr_host *host_self;	/*! 自ホストの情報 */
	struct sockaddr_in addr;	/*! TCP接続の接続元のアドレス */
	struct hvr_thread *tmpth;	/*! tcp接続確立後のrecvmsg専用スレッドの
					 * 管理用構造体
					 */
	int conn_id;
	struct hvr_connection *conn;	/* TCP接続の接続元とのconnection */
	unsigned long irq;
	
	struct hvr_t_tcp_recv_sock_connected_err	trc_data1;
/*P1021468 delete*/

	conn_id = -1;										/*P1021468*/
	rc = 0;												/*P1021468*/
	tmpth = NULL;
	
	base = hvr_get_hvr_base();
	host_self = &base->self_host;
	
	memset((void *)&trc_data1, 0, sizeof(trc_data1));
	memset(&addr, 0, sizeof(struct sockaddr_in));
	
/*P1021398 delete*/
	
	/* TCP接続の接続元とのconnection */
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		conn = host_self->connections[i];
		if ((conn != NULL) &&
		    (strncmp(conn->r_host->hostname, 
		    	     host_self->hostname,
		    	     HVR_MAX_HOSTNAME) != 0)) {
		    break;
		}
	}
	
/*P1021257 begin*/
	if (conn ==NULL) {
		/* ホスト定義に存在しないIPアドレスから
		 * 接続を受けた場合は接続を閉じる
		 */
		trc_data1.label = 10;
		trc_data1.rc = rc;
		trc_data1.sock = (char *)newsock;				/*P1021468*/
		trc_data1.ipaddr = addr.sin_addr.s_addr;
		trc_data1.port = addr.sin_port;
		trc_data1.conn_id = conn_id;
		hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_TCP_RECV_SOCK_CONNECTED_ERR,
				&trc_data1, sizeof(trc_data1));
		goto err;
	}
	
	conn->tcp_src_peer_addr_in.sin_family = addr.sin_family;
	conn->tcp_src_peer_addr_in.sin_addr = addr.sin_addr;
	conn->tcp_src_peer_addr_in.sin_port = addr.sin_port;
	
	conn_id = hvr_get_connection_id(conn);
	if (conn_id < 0) {
		trc_data1.label = 20;
		trc_data1.rc = rc;
		trc_data1.sock = (char *)newsock;				/*P1021468*/
		trc_data1.ipaddr = addr.sin_addr.s_addr;
		trc_data1.port = addr.sin_port;
		trc_data1.conn_id = conn_id;
		hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_TCP_RECV_SOCK_CONNECTED_ERR,
				&trc_data1, sizeof(trc_data1));
		goto err;
	}
/*P1021257 end*/
	
	base->self_host.sk_tcp_inc[conn_id] = newsock;	/*P1021398*/
	
	/* TCP 受信用スレッドの領域を確保する */
	tmpth = kmalloc(sizeof(struct hvr_thread), GFP_KERNEL);
	if (tmpth == NULL) {
		/* 独自トレース保存 */
		trc_data1.label = 30;
		trc_data1.rc = rc;
		trc_data1.sock = (char *)newsock;				/*P1021468*/
		trc_data1.ipaddr = addr.sin_addr.s_addr;
		trc_data1.port = addr.sin_port;
		trc_data1.conn_id = conn_id;
		hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_TCP_RECV_SOCK_CONNECTED_ERR,
				&trc_data1, sizeof(trc_data1));
		goto err;
	}
	
	/* TCP 受信用スレッドがすでに存在する場合はエラー */
	if (base->tcp_inc_th[conn_id] != NULL) {
		/* 独自トレース保存 */
		trc_data1.label = 40;
		trc_data1.rc = rc;
		trc_data1.sock = (char *)newsock;				/*P1021468*/
		trc_data1.ipaddr = addr.sin_addr.s_addr;
		trc_data1.port = addr.sin_port;
		trc_data1.conn_id = conn_id;
		hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_TCP_RECV_SOCK_CONNECTED_ERR,
				&trc_data1, sizeof(trc_data1));
		
		kfree(tmpth);
		goto err;
	}
	
	spin_lock_irqsave(&base->base_lock, irq);
	
	base->tcp_inc_th[conn_id] = tmpth;
	
	hvr_thread_init(tmpth, &base->self_host, "hvr_cmd_receiver");
	
	spin_unlock_irqrestore(&base->base_lock, irq);
	
	tmpth->host_peer = conn->r_host;
	
	/* TCP 受信用スレッドを起動する */
	tmpth->task = kthread_create(hvr_tcp_receiver_worker, tmpth, tmpth->name);
	if (IS_ERR(tmpth->task)) {										/*P1021443*/
		/* 独自トレース保存 */
		trc_data1.label = 50;
		trc_data1.rc = rc;
		trc_data1.sock = (char *)newsock;				/*P1021468*/
		trc_data1.ipaddr = addr.sin_addr.s_addr;
		trc_data1.port = addr.sin_port;
		trc_data1.conn_id = conn_id;
		hvr_global_trc(HVR_TRC_MAIN, 
				HVR_T_TCP_RECV_SOCK_CONNECTED_ERR,
				&trc_data1, sizeof(trc_data1));
		kfree(tmpth);
		goto err;
	}
	
	tmpth->state = HVR_THREAD_RUNNING;
	wake_up_process(tmpth->task);	/*P1021255*/
/*P1021398 delete*/
	
	/* TCP 受信用ソケットの状態を「通信中」へ遷移する */
	base->tcp_recv_state = HVR_SOCK_STATE_CONNECTED;
	
/*P1021398 delete*/
	
	return (0);
err:
/*P1021468 begin*/
	if (conn_id < 0) {
		;	/* conn_idに関連する異常処理なし */
	}
	else {
		spin_lock_irqsave(&base->base_lock, irq);
		/* TCP 受信用スレッドの領域のポインタをNULLクリアにする */
		base->tcp_inc_th[conn_id] = NULL;
		/* TCP 受信用ソケットのポインタをNULLクリアにする */
		base->self_host.sk_tcp_inc[conn_id] = NULL;
		spin_unlock_irqrestore(&base->base_lock, irq);

		/* newsock自体は、change_state_info管理側にて初期化することを期待し、ここでは初期化しない。*/
	}
/*P1021468 end*/
/*P1021398 delete*/
	return -EINVAL;
}

/*P1021420 delete*/
