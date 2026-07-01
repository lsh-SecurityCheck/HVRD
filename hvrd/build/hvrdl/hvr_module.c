/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#include <linux/module.h>
#include <hraslog.h>			/*P1010133*/
#include <linux/types.h>

#include "hvr_base.h"
#include "hvr_replication_device.h"
#include "hvr_worker.h"
#include "hvr_ioctl.h"
#include "hvr_control_kern.h"
#include "hvr_trace.h"			/*P1010118*/
#include "hvr_raslog.h"			/*P1010133*/
#include "hvr_dsm.h"			/*P1010137*/
#include "hvr_clu_param.h"
#include "hvr_service.h"

#include "libhvrdl.h"

struct hraslogopt_st	hvr_raslogopt;	/*P1010133*/

/*# ********************************************************************
hvr_base構造体アドレス取得関数

返り値
 hvr_base構造体アドレス

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し

***********************************************************************/
struct hvr_base *hvr_get_hvr_base(void)
{
	static struct hvr_base hvr_base;


	return &hvr_base;
}

/*# ********************************************************************
hvr_base構造体の初期化処理

返り値
  0:		初期化に成功した
 -1:		初期化に失敗した

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し

***********************************************************************/
int hvr_init_hvr_base(void)
{
	struct hvr_base *base;


	base = hvr_get_hvr_base();
	
	/* バージョン情報を設定する */
	strncpy(base->version, HVR_VERSION, HVR_VERS_LEN);
	
	/* クラスタ全体のパラメータのデフォルト値を設定する */
	base->cluster.cluster_activate_timeout = 
		HVR_CLU_DEF_CLUSTER_ACTIVATE_TIMEOUT;
	base->cluster.cluster_deactivate_timeout = 
		HVR_CLU_DEF_CLUSTER_DEACTIVATE_TIMEOUT;
	base->cluster.cluster_reconnect_timeout =		    /*P1021253*/
		HVR_CLU_DEF_CLUSTER_RECONNECT_TIMEOUT;		    /*P1021253*/
	base->cluster.hab_online_tcp_timeout =			/*P1021083*/
		HVR_CLU_DEF_HAB_ONLINE_TCP_TIMEOUT;		/*P1021083*/
	base->cluster.hvr_max_async_copy_ios =			/*P1021210*/
		HVR_CLU_DEF_HVR_MAX_ASYNC_COPY_IOS;		/*P1021210*/
	/* クラスタ活性化を「未実行」の状態に初期化 */			/*P1010670*/
	base->cluster_activation_attempted = 0;			    /*P1010670*/
	/* クラスタのactivate中フラグを初期化 */			/*P1021258*/
	base->cluster_activating = 0;				/*P1021258*/
	base->activate_setting_done = 0;			/*P1021317*/

	spin_lock_init(&base->base_lock);
	base->workqueue = hvr_alloc_workqueue(
		"hvrsend_wq", WQ_HIGHPRI, 0);
	if (base->workqueue == NULL) {
		pr_err("hvrdl: Failed to alloc workqueue.\n");
		return -1;
	}
	/*P1010696 begin*/
	base->sendctrl_wq = hvr_alloc_workqueue(
		"hvrsendctl_wq", WQ_HIGHPRI, 1);
	if (base->sendctrl_wq == NULL) {
		pr_err("hvrdl: Failed to alloc workqueue.\n");
		return -1;
	}
	/*P1010696 end*/
	/*P1021398 begin*/
	/* 状態遷移用のwqはFIFOで処理し、一つしか動作できないように指定する P1021420*/
	base->cluster.change_state_wq = hvr_alloc_workqueue(
		"change_state_wq", WQ_UNBOUND | __WQ_ORDERED | __WQ_ORDERED_EXPLICIT, 1);	/*P1021420*/
	if (base->cluster.change_state_wq == NULL) {
		pr_err("hvrdl: Failed to alloc workqueue.\n");
		return -1;
	}
	/*P1021398 end*/

/*P1021203 begin*/
	/* 各ソケットの状態を初期化 */
	base->udp_state = HVR_SOCK_STATE_NONE;
	base->tcp_listen_state = HVR_SOCK_STATE_INIT;
	base->tcp_recv_state = HVR_SOCK_STATE_INIT;
	base->tcp_send_state = HVR_SOCK_STATE_INIT;
/*P1021203 end*/

/*P1021279 begin*/
	mutex_init(&base->sock_state_mutex);		/*P1021398*/
/*P1021279 end*/


	atomic_set(&base->hvr_recv_pkt_count, 0);	/*P1021250*/
	return 0;
}

/*----------------------------------------------------------------------------*/
/* ドライバ全体で共有するmemopoolの構成 */
/*----------------------------------------------------------------------------*/
void hvr_destroy_mempool_drv(void)
{
	struct hvr_base *base;


	base = hvr_get_hvr_base();

	mempool_exit(&base->page_pool);
	mempool_exit(&base->recv_pkt_hdr_pool);
	kmem_cache_destroy(base->recv_pkt_hdr_cache);

	mempool_exit(&base->recv_pkt_mng_pool);
	kmem_cache_destroy(base->recv_pkt_mng_cache);

	mempool_exit(&base->rpl_cmnd_pool);
	kmem_cache_destroy(base->rpl_cmnd_cache);
	base->rpl_cmnd_cache   = NULL;
}

int hvr_create_mempool_drv(void)
{
	int rc;
	struct hvr_base *base;


	base = hvr_get_hvr_base();

	/* hvr_rpl_cmnd構造体用のキャッシュを確保する */
	base->rpl_cmnd_cache = kmem_cache_create(
		"hvr_rpl_cmnd", sizeof(struct hvr_rpl_cmnd), 0, 0, NULL);
	if (base->rpl_cmnd_cache == NULL) {
		goto error_exit;
	}
	/* hvr_rpl_cmnd構造体用のmempoolを作成する */
	rc = mempool_init_slab_pool(&base->rpl_cmnd_pool,
		HVR_MEMPOOL_MIN_NUM_RCMND,
		base->rpl_cmnd_cache);
	if (rc) {
		goto error_exit;
	}

	/* hvr_recv_pkt_mng用造体用のキャッシュを確保する */
	base->recv_pkt_mng_cache = kmem_cache_create(
		"recv_pkt_mng_cache", sizeof(struct hvr_recv_pkt_mng), 0, 0, NULL);
	if (base->rpl_cmnd_cache == NULL) {
		goto error_exit;
	}
	/* hvr_recv_pkt_mng用造体用のmempoolを作成する */
	rc = mempool_init_slab_pool(&base->recv_pkt_mng_pool,
		HVR_MEMPOOL_MIN_NUM_RX_PKT_MNG,
		base->recv_pkt_mng_cache);
	if (rc) {
		goto error_exit;
	}

	/* 受信パケットの共通+個別ヘッダ用のキャッシュを確保する */
	base->recv_pkt_hdr_cache = kmem_cache_create(
		"recv_pkt_hdr_cache", HVR_HEADER_SZ, 0, 0, NULL);
	if (base->recv_pkt_hdr_cache == NULL) {
		goto error_exit;
	}
	/* 受信パケットの共通+個別ヘッダ用のmempoolを作成する */
	rc = mempool_init_slab_pool(&base->recv_pkt_hdr_pool,
		HVR_MEMPOOL_MIN_NUM_RX_PKT_HDR,
		base->recv_pkt_hdr_cache);
	if (rc) {
		goto error_exit;
	}

	/* パケットのペイロード部受信用ページプールを確保する */
	rc = mempool_init_page_pool(&base->page_pool, 
		HVR_MEMPOOL_MIN_NUM_PAIRPAGES,
		HVR_MEMPOOL_NUM_PAGES_ORDER);
	if (rc != 0) {
		goto error_exit;
	}

	return 0;

error_exit:
	mempool_exit(&base->page_pool);
	return -ENOMEM;
}

/*P1010137 begin */
/*# ********************************************************************
hvr_dsm_table構造体を確保する関数

返り値
 NULL以外 :	確保したhvr_dsm_table構造体のアドレス
 NULL	  :	hvr_dsm_table構造体の確保に失敗した

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し

***********************************************************************/
struct hvr_dsm_table *hvr_alloc_dsm_table(void)
{
	struct hvr_dsm_table *dsm_table;	/* 確保するhvr_alloc_dsm_table */


	dsm_table = kzalloc(sizeof(struct hvr_dsm_table), GFP_KERNEL);
	if (dsm_table == NULL) {
		pr_err("kzalloc failed!\n");
		return NULL;
	} else {
		return dsm_table;
	}
}

/*# ********************************************************************
hvr_dsm_table構造体を解放する関数

返り値
 無し

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し

***********************************************************************/
void hvr_free_dsm_table(
	struct hvr_dsm_table *dsm_table)	/* 解放するhvr_dsm_table */
{


	kfree(dsm_table);
}

/*# ********************************************************************
hvr_dsm_table構造体を初期化する関数

返り値
  0	 :	hvr_dsm_table構造体の初期化に成功した
 -EINVAL :	hvr_dsm_table構造体の初期化に失敗した

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し

***********************************************************************/
void hvr_init_dsm_table(
		struct hvr_dsm_table *dsm_table)	/* 初期化するhvr_host */
{
	int i;


	memset(dsm_table, 0, sizeof(struct hvr_dsm_table));

	/* hvr_dsm_tableのversion設定 */
	dsm_table->version = HVR_DSM_VERSION;

	/* hvr_dsm_rdev構造体の設定 */
	for (i = 0; i < HVR_MAX_RPL_DEV; i++) {
		dsm_table->dsm_rdev[i].rdev_id = i;
		dsm_table->dsm_rdev[i].type = HVR_DSM_AREA_TYPE_RDEV;
		init_waitqueue_head(&dsm_table->dsm_rdev[i].rpl_dev_lock.write_waiters);
		init_waitqueue_head(&dsm_table->dsm_rdev[i].rpl_dev_lock.read_waiters);
		spin_lock_init(&dsm_table->dsm_rdev[i].rpl_dev_lock.dsm_lock);		/*P1020902*/
		spin_lock_init(&dsm_table->dsm_rdev[i].rpl_dev_lock.dsm_rdev_lock);	/*P1020902*/
		spin_lock_init(&dsm_table->dsm_rdev[i].rpl_dev_lock.dsm_cluster_lock);	/*P1020902*/
		INIT_LIST_HEAD(&dsm_table->dsm_rdev[i].rpl_dev_lock.lock_list_head);	/*P1020785*/
	}
	
	/* hvr_dsm_cluster構造体の設定 */
	dsm_table->dsm_cluster.type = HVR_DSM_AREA_TYPE_CLUSTER;
/*P1010474 begin*/
	/* クラスタの状態をstopに初期値の設定をする */
	/* (共有メモリ領域だが、この時点ではクラスタ成立前で通信不可で
	 * あるためwrite_lock()やupdate()は使わずに初期値の設定をする。)
	 */
	for (i = 0; i < HVR_DSM_MEM_NUM; i++) {
		dsm_table->dsm_cluster.cluster[i].clst_stat = HVR_CLST_STAT_STOP;
	}
/*P1010474 end */
	init_waitqueue_head(&dsm_table->reconnect_waiters);	/*P1021446*/
	init_waitqueue_head(&dsm_table->dsm_cluster.cluster_lock.write_waiters);
	init_waitqueue_head(&dsm_table->dsm_cluster.cluster_lock.read_waiters);
	spin_lock_init(&dsm_table->dsm_cluster.cluster_lock.dsm_lock);
	spin_lock_init(&dsm_table->dsm_cluster.cluster_lock.dsm_rdev_lock);
	spin_lock_init(&dsm_table->dsm_cluster.cluster_lock.dsm_cluster_lock);
	INIT_LIST_HEAD(&dsm_table->dsm_cluster.cluster_lock.lock_list_head);	/*P1020785*/
}
/*P1010137 end */

void hvr_init_hvr_self_host(struct hvr_host *self)
{

}

void hvr_destroy_hvr_base(void)
{
	struct hvr_base *base;


	base = hvr_get_hvr_base();
	hvr_destroy_workqueue(base->workqueue);
	hvr_destroy_workqueue(base->sendctrl_wq);		    /*P1010696*/
	hvr_destroy_workqueue(base->cluster.change_state_wq);	/*P1021398*/

	return;
}

/*# ********************************************************************
hvr_rplmng構造体の定義が妥当(サイズミス、メンバのオフセットミスがないこと)かを
確認する。

返り値
 無し

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し

***********************************************************************/
static void DBG_hvr_chk_hvrmng_defs(void)
{
	struct hvr_rplmng mng;
	int all, header, config, state;
	uintptr_t base_addr;
	int version, mng_version, header_rsv2;
	int seqno, all_data_unmatch_flag, state_rsv2;
	int control_opt, host_vol_name, config_rsv;


	/* サイズのチェック */
	all    = sizeof(struct hvr_rplmng);            /* 1616b */
	header = sizeof(struct hvr_rplmng_header);     /*  512b */
	config = sizeof(struct hvr_rplmng_config);     /*  592b */
	state  = sizeof(struct hvr_rplmng_state);      /*  512b */

	if((all    != 1536) ||
	   (header != 512 ) ||
	   (config != 512 ) ||
	   (state  != 512 )) {
		pr_err("Definitions of Replication Management Area Size are invalid. "
			"All=%d, header=%d, config=%d, state=%d\n", all, header, config, state);
		panic("Should be check definitions of rplmng structures.");
	}

	/* 主要メンバのオフセットのチェック */
	base_addr = (uintptr_t)&mng;

	/*  header-blk */
	mng_version = (uintptr_t)(&mng.header_blk.mng_version) - base_addr; 
	version     = (uintptr_t)(&mng.header_blk.version) - base_addr;
	header_rsv2 = (uintptr_t)(&mng.header_blk.reserve2[0])- base_addr;

	/*  config-blk */
	host_vol_name = (uintptr_t)(&mng.config_blk.host_vol_name[0]) - base_addr; 
	control_opt   = (uintptr_t)(&mng.config_blk.control_opt) - base_addr;
	config_rsv    = (uintptr_t)(&mng.config_blk.reserve) - base_addr;

	/*  state-blk */
	seqno                 = (uintptr_t)(&mng.state_blk.seqno) - base_addr; 
	all_data_unmatch_flag = (uintptr_t)(&mng.state_blk.all_data_unmatch_flag) - base_addr;
	state_rsv2            = (uintptr_t)(&mng.state_blk.reserve2[0]) - base_addr;
	
	if((mng_version    != 64)    ||
	   (version        != 68 )   ||
	   (header_rsv2    != 320 )  ||
	   (host_vol_name  != 544)   ||
	   (control_opt    != 944 )  ||
	   (config_rsv     != 1004 ) ||
	   (seqno          != 1024 ) ||
	   (all_data_unmatch_flag  != 1068 ) ||
	   (state_rsv2     != 1072 )) {
		pr_err("Definitions of Replication Management Area content offsets are invalid. "
			"mng_version=%d, version=%d, rsv2=%d, "
			"host_vol_name=%d, control_opt=%d, rsv=%d, "
			"seqno=%d, all_dataunmatc=%d, rsv2=%d\n",
			mng_version, version, header_rsv2,
			host_vol_name, control_opt, config_rsv,
			seqno, all_data_unmatch_flag, state_rsv2);
		panic("Should be check definitions of rplmng structures.");
	}
}

/*# ********************************************************************
hvrdのモジュール初期化処理

返り値
  0	 :	成功
 -1:		初期化失敗

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し

***********************************************************************/
int hvr_module_init(void)
{
	int rc;
	struct hvr_base *base;
	struct hvr_dsm_table *dsm_table;	/* P1010137 */
/* P1010133 begin */
	int label;
	struct hvr_r_modinit raslog1;


	/* デバッグ用
	 * hvr_rplmng構造体の妥当性チェック
	 */
	DBG_hvr_chk_hvrmng_defs();
	
	/* RASLOGモジュールがロードされていることを確認するために
	 * _hraslogcheck関数を発行する 
	 */
	rc = _hraslogcheck();

	/* もし、ロードされていなければモジュール初期化失敗の
	 * エラーメッセージをコンソールに出力して-EINVALリターンする。
	 * (RASLOGがロードされていないのでコンソールにのみ出力する)
	 */
	if (rc != 0) {
		label = 10;
		pr_err("KALV1000-E hvrdl: Failed to load hvrdl module. errcode=%d,%d\n",
			label, rc);
		return (-1);
	}

	/* RASLOGモジュールアンロード防止のために
	 * _hraslogserv関数を発行する
	 */
	hvr_raslogopt.func_code = OPEN_RASLOG;
	rc = _hraslogserv(&hvr_raslogopt);
	if (rc != 0) {
		label = 20;
		pr_err("KALV1000-E hvrdl: Failed to load hvrdl module. errcode=%d,%d\n",
			label, rc);
		return (-1);
	}
/* P1010133 end */

	rc = hvr_init_hvr_base();
	if ( rc != 0 ) {
		label = 30;					/*P1010133*/
		goto error1;					/*P1010133*/
	}
	base = hvr_get_hvr_base();

	rc = hvr_create_mempool_drv();
	if ( rc != 0 ) {
		label = 40;					/*P1010133*/
		goto error1;					/*P1010133*/
	}

	/* 送信用ワーカースレッド初期設定-起動 */
	/* base初期設定中のため、base_lock無で設定・参照する */
	base->send_wk.nr_threads = hvr_init_workers(&base->send_wk, "hvrsend");
	if (base->send_wk.nr_threads < 0) {
		pr_err("Failed to init send workers.\n");
		label = 45;					/*P1010133*/
		rc = base->send_wk.nr_threads;			/*P1010133*/
		goto error1;					/*P1010133*/
	}
	rc = hvr_run_workers(base->send_wk.th, base->send_wk.nr_threads, hvr_sendmsg_worker);
	if (rc < 0) {
		pr_err("Failed to run send workers.\n");
		label = 50;					/*P1010133*/
		goto error1;					/*P1010133*/
	}

	/* 受信済パケットの処理用ワーカを初期化 */
	base->proc_recvpkt_wk.nr_threads = hvr_init_workers(&base->proc_recvpkt_wk, "hvrprocrecvpkt");
	if (base->proc_recvpkt_wk.nr_threads < 0) {
		pr_err("Failed to init send workers.\n");
		label = 60;					/*P1010133*/
		rc = base->proc_recvpkt_wk.nr_threads;		/*P1010133*/
		goto error1;					/*P1010133*/
	}
	rc = hvr_run_workers(base->proc_recvpkt_wk.th, base->proc_recvpkt_wk.nr_threads, hvr_proc_recvpkt_worker);
	if (rc < 0) {
		pr_err("Failed to run send workers.\n");
		label = 70;					/*P1010133*/
		goto error1;					/*P1010133*/
	}

	hvr_init_dev_registry();
	rc = hvr_register_rpl_dev_major();
	if ( rc != 0 ) {
		label = 80;					/*P1010133*/
		goto error1;					/*P1010133*/
	}

/*P1010137 begin */
	/* 仮想共有メモリ領域を確保 */
	dsm_table = hvr_alloc_dsm_table();
	if (dsm_table == NULL) {
		label = 90;
		goto error1;
	}
	base->dsm_table = dsm_table;
	hvr_init_dsm_table(dsm_table);
/*P1010137 end */

	hvr_create_drv_control_chdev();
	hvr_habinit();						/*P1010122*/
	hvr_init_trc();						/*P1010118*/
	hvr_init_hamon_if();					/*P1020690*/
	spin_lock_init(&base->raslog_lock);			/*P1010133*/
	mutex_init(&base->reonline.reonline_mutex);		/*P1021203*/
	base->reonline.reonline_inprogress = 0;			/*P1021241*/

	return 0;

/*P1010133 begin */
error1:
	/* FAILED_MODULE_INITメッセージをRASLOGに出力する */
	raslog1.label = label;
	raslog1.rc = rc;
	hvr_raslog(HVR_R_FAILED_MODULE_INIT,
		   NULL, NULL, &raslog1, NULL);
	
	return (-1);
/*P1010133 end */
}

/*# ********************************************************************
hvrdのモジュール終了処理

返り値
  無し

ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し

***********************************************************************/
void hvr_module_exit(void)
{
	struct hvr_base *base;
	unsigned long irq;

	struct hvr_thread *th;
	struct hvr_thread *send_th;
	struct hvr_thread *procrxpkt_th;
	int nr_send_th;
	int nr_procrxpkt_th;
	int rc;							/*P1010133*/
	int label;						/*P1010133*/


	base = hvr_get_hvr_base();

	spin_lock_irqsave(&base->base_lock, irq);
	th = &base->recv_th;
	nr_send_th = base->send_wk.nr_threads;
	send_th = base->send_wk.th;
	nr_procrxpkt_th = base->proc_recvpkt_wk.nr_threads;
	procrxpkt_th = base->proc_recvpkt_wk.th;

	spin_unlock_irqrestore(&base->base_lock, irq);

	/* 送信用ワーカスレッド全停止 */
	hvr_stop_workers(&base->send_wk, nr_send_th);

	hvr_stop_workers(&base->proc_recvpkt_wk, nr_procrxpkt_th);

	hvr_stop_recv_worker(th);

	hvr_release_drv_service_chdev();			/*P1020773*/
	hvr_habterm();						/*P1010122*/
	hvr_release_drv_control_chdev();

	hvr_free_dsm_table(base->dsm_table);			/*P1010137*/
	hvr_unregister_rpl_dev_major();

	hvr_destroy_mempool_drv();
	hvr_destroy_hvr_base();

/*P1010133 begin */
	/* RASLOGモジュール関数使用の終了通知 */
	hvr_raslogopt.func_code = CLOSE_RASLOG;
	rc = _hraslogserv(&hvr_raslogopt);
	if (rc != 0) {
		/*@ モジュール終了失敗のエラーメッセージを
		 * コンソールに出力する 
		 */
		label = 10;
		pr_err("KALV1002-E hvrdl: Failed to unload hvrdl module. errcode=%d,%d\n",
			label, rc);
	}
/*P1010133 end */

	return;
}

MODULE_LICENSE(HVR_MOD_LICENSE);
MODULE_VERSION(HVR_MOD_VERSION);
MODULE_DESCRIPTION(HVR_MOD_DESCRIPTION);
MODULE_AUTHOR(HVR_MOD_AUTHOR);

module_init(hvr_module_init);
module_exit(hvr_module_exit);
