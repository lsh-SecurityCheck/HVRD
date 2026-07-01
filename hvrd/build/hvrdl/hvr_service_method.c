/* Copyright (C) 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */
/*P1020690 add file*/

#include <linux/module.h>
#include <linux/fs.h>


#include "hvr_macros.h"
#include "hvr_replication_device.h"
#include "hvr_ioctl.h"
#include "hvr_service.h"
#include "hvr_trace_data.h"
#include "hvr_trace.h"
#include "hvr_timer.h"

/*# ********************************************************************
HAモニタへの問い合わせのタイムアウト処理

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
void hvr_mon_req_timeout(struct timer_list *rtimer)
{
	struct hvr_daemon_req_comm	*comm;
	struct hvr_daemon_req_comm	*get_comm;
	struct hvr_base *base;
	
	struct hvr_t_mon_req_timeout_enter	trc_data1;
	
	base = hvr_get_hvr_base();

	/* トレース保存 */
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_MON_REQ_TIMEOUT_ENTER,
		&trc_data1, sizeof(trc_data1));
	
	/* タイムアウトが発生したcommを取得する */
	comm = from_timer(comm, rtimer, req_timeout);

	/* 処理中キューから対象となる要求IDの要求を取り出す
	   要求を取り出すときに処理中キューからは削除済み */
	get_comm = hvr_get_request_by_id(comm->id);

	/* 処理中キューに対象となる要求がない場合は、
	   先にwrite完了を受けて削除されているため、何もしない */
	if (get_comm == NULL) {
		return;
	}
	
	/* 処理中キューに対象の要求があった場合は
	   エラーコードにタイムアウトを設定してコールバック関数を呼ぶ */
	comm->mon_result = ETIMEDOUT;
	queue_work(base->workqueue, &comm->mon_req_callback_work);
}

/*# ********************************************************************
HAモニタへの要求完了(タイムアウトも含む)時に
hvr_damon_req呼び出し時に指定したコールバック関数を呼び出すworkqueue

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
void hvr_mon_req_callback_work(struct work_struct *work)
{
	struct hvr_daemon_req_comm	*get_comm;
	struct hvr_daemon_req_comm	*comm;
	
	struct hvr_t_mon_req_callbake_work_enter	trc_data1;
	
	/* トレース保存 */
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_MON_REQ_CALLBAKE_WORK_ENTER,
		&trc_data1, sizeof(trc_data1));
	
	comm = container_of(
		work,
		struct hvr_daemon_req_comm,
		mon_req_callback_work);
	
	/* コールバック関数を呼びだす */
	comm->req_fn(comm, comm->mon_result);
	
	return;
}

/*P1020777 delete*/

/*# ********************************************************************
HAモニタへの問い合わせタイムアウト用のタイマー削除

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
int hvr_mon_delete_timer(struct hvr_daemon_req_comm *comm)
{
	struct timer_list	*timer;
	int			status;
	int			rc;
	
/*P1020777 begin*/
	timer = &comm->req_timeout;
	
	/* タイマを削除する */
	rc = del_timer_sync(timer);
/*P1020777 end*/
	
	return rc;

}

/*P1020777 delete*/

/*# ********************************************************************
/dev/hvrsvcのオープン処理

返り値
 0:		成功

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
int hvr_drvsvc_open(
	struct inode *inode,	/* i : /dev/hvrsvcのinode */
	struct file *filep)	/* i : /dev/hvrsvcのfilep */
{
	/* 何も処理せずに成功を返す */
	return (0);
}

/*# ********************************************************************
/dev/hvrsvcのクローズ処理

返り値
 0:		成功

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
int hvr_drvsvc_release(
	struct inode *inode,	/* i : /dev/hvrsvcのinode */
	struct file *filep)	/* i : /dev/hvrsvcのfilep */
{
	/* 何も処理せずに成功を返す */
	return (0);
}

/*# ********************************************************************
/dev/hvrsvcのread処理

返り値
 -EINVAL:	失敗

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
ssize_t hvr_drvsvc_read(
	struct file *filep,	/* i : /dev/hvrsvcのfilep */
	char __user *ubuf,	/* o : 書き込み先のユーザバッファの
				 *     先頭アドレス
				 */
	size_t len,		/* i : ユーザバッファの大きさ */
	loff_t *off)		/* io: ユーザバッファの書き込み開始地点の
				 *     オフセット
			 	 */
{
	struct hvr_base *base;		/* base構造体 */
	struct hvr_daemon_req_comm *comm;/* 要求 */

	struct hvr_daemon_request *buffer;
	
	int rc;
	
	struct hvr_t_drvsvc_read_enter		trc_data1;
	struct hvr_t_drvsvc_read_cpy_err	trc_data2;
	struct hvr_t_drvsvc_read_ret		trc_data3;	/*P1020938*/
	/* トレース保存 */
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_DRVSVC_READ_ENTER,
		&trc_data1, sizeof(trc_data1));
	
	base = hvr_get_hvr_base();	

	/* 転送データの領域を確保する */
	buffer = (struct hvr_daemon_request *)kzalloc(HVR_DRVSVC_DATASIZE, GFP_KERNEL);

	/* HAモニタへの要求の発生を待つ */
	rc = wait_event_interruptible(
		base->hamon_if->service_read_waitq,
		hvr_get_service_request(&comm));
	/* シグナルが入った場合はリターンする */
	if (comm == NULL) {
		kfree(buffer);
		return 0;
	}

	/* デーモンに転送する要求を設定する */
	hvr_drvsvc_set_request(buffer, comm);

	rc = copy_to_user(ubuf, buffer, HVR_DRVSVC_DATASIZE);
	if (rc != 0) {
		kfree(buffer);
		
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_DRVSVC_READ_CPY_ERR,
			&trc_data2, sizeof(trc_data2));
		return (-EFAULT);
	}
	*off = HVR_DRVSVC_DATASIZE;

/*P1020938 begin*/
	trc_data3.line_num = __LINE__;
	trc_data3.event = comm->event;
	trc_data3.id = comm->id;
	trc_data3.rcmnd_ptr = comm->rcmnd_ptr;
	trc_data3.ioseq = comm->ioseq;
	trc_data3.hrdev = comm->hrdev;
	strncpy(trc_data3.host_name,
		comm->host_name,
		HVR_DAEMON_STR_HAMON_HOSTNAME_LEN);
	strncpy(trc_data3.repli_dev,
		comm->repli_dev,
		HVR_DAEMON_STR_STALE_RPLNAME_LEN);
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_DRVSVC_READ_RET,
		&trc_data3, sizeof(trc_data3));
/*P1020938 end*/

	kfree(buffer);

	return *off;
}

/*# ********************************************************************
/dev/hvrsvcのwrite処理

返り値
 -EINVAL:	失敗

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
ssize_t hvr_drvsvc_write(
	struct file *filep,	/* i : /dev/hvrsvcのfilep */
	const char __user *ubuf,/* i : 読み込み元のユーザバッファの
				 *     先頭アドレス
				 */
	size_t len,		/* i : ユーザバッファの大きさ */
	loff_t *off)		/* io: ユーザバッファの読み込み開始地点の
				 *     オフセット
				 */
{
	struct hvr_base *base;		/* base構造体 */

	struct hvr_daemon_response *buffer;
	struct hvr_daemon_req_comm *comm;

	int rc;
	
	struct hvr_t_drvsvc_write_enter		trc_data1;
	struct hvr_t_drvsvc_write_cpy_err	trc_data2;
	struct hvr_t_drvsvc_write_ret		trc_data3;	/*P1020938*/

	/* トレース保存 */
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_DRVSVC_WRITE_ENTER,
		&trc_data1, sizeof(trc_data1));

	base = hvr_get_hvr_base();

	/* 転送データの領域を確保する */
	buffer = (struct hvr_daemon_response *)kzalloc(HVR_DRVSVC_DATASIZE, GFP_KERNEL);

	rc = copy_from_user(buffer, ubuf, HVR_DRVSVC_DATASIZE);
	if (rc != 0) {
		kfree(buffer);
		
		/* トレース保存 */
		trc_data2.line_num = __LINE__;
		trc_data2.rc = -EFAULT;
		trc_data2.cp_rc = rc;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_DRVSVC_WRITE_CPY_ERR,
			&trc_data2, sizeof(trc_data2));
		return (-EFAULT);
	}

//	debug_hvr_drvsvc_print_response(buffer);

	/* 処理中キューから対象となる要求IDの要求を取り出す 
	   要求を取り出すときに処理中キューからは削除済み */
	comm = hvr_get_request_by_id(buffer->hdr.id);

	if (comm == NULL) {
		/* 処理中キューに要求がない場合は
		   タイムアウトが先に動作して削除されているため、
		   ここでは何もせず終了する。 */
		/* 何かメッセージは出したほうがいい */
		kfree(buffer);
		return 0;
	}

	/* タイマをキャンセルする */
	hvr_mon_delete_timer(comm);

	/* HAモニタからの結果を格納して、
	   取り出した要求に指定されたコールバック関数を呼び出す */
	comm->mon_result = buffer->mon_result;
	comm->rinf = buffer->result;

/*P1020938 begin*/
	trc_data3.line_num = __LINE__;
	trc_data3.event = comm->event;
	trc_data3.id = comm->id;
	trc_data3.rinf = comm->rinf;
	trc_data3.mon_result = comm->mon_result;
	trc_data3.rcmnd_ptr = comm->rcmnd_ptr;
	trc_data3.ioseq = comm->ioseq;
	trc_data3.hrdev = comm->hrdev;
	strncpy(trc_data3.host_name,
		comm->host_name,
		HVR_DAEMON_STR_HAMON_HOSTNAME_LEN);
	strncpy(trc_data3.repli_dev,
		comm->repli_dev,
		HVR_DAEMON_STR_STALE_RPLNAME_LEN);
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_DRVSVC_WRITE_RET,
		&trc_data3, sizeof(trc_data3));
/*P1020938 end*/

	queue_work(base->workqueue, &comm->mon_req_callback_work);
	
	kfree(buffer);

	return 0;

}


void debug_hvr_drvsvc_print_response(
	struct hvr_daemon_response *cmn)
{
	/* 共通メンバの表示 */
	pr_err("===print daemon response===\n");
	pr_err("eyecatch: %.4s\n", cmn->hdr.eyecatch);
	pr_err("event: 0x%x\n", cmn->hdr.event);
	pr_err("id: %d\n", cmn->hdr.id);
	pr_err("data_len: %d\n", cmn->hdr.data_len);

	switch (cmn->hdr.event) {
	case HVR_DRVSVC_REQ_CHECK_COM:
		pr_err("event(str): REQ_CHECK_COM\n");
		pr_err("result: %d", cmn->result);
		break;
	case HVR_DRVSVC_REQ_HOST_RESET:
		pr_err("event(str): REQ_HOST_RESET\n");
		pr_err("result: %d", cmn->result);
		break;
	case HVR_DRVSVC_REQ_HVR_DEV_STALE:
		pr_err("event(str): REQ_HVR_DEV_STALE\n");
		pr_err("result: %d", cmn->result);
		pr_err("cmd_rc: %d", cmn->cmd_rc);
		break;
	default:
		break;
	}
	pr_err("===========================\n\n");
}


/*# ****************************************************************************
カーネルとデーモンでやり取りを行うデータ構造体の共通ヘッダを設定する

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
void hvr_drvsvc_set_request_common_hdr(
	struct hvr_daemon_common_header *hdr,
	struct hvr_daemon_req_comm *req) {
	
	strncpy(hdr->eyecatch, HVR_DRVSVC_EYECATCH, sizeof(hdr->eyecatch));
	hdr->event = req->event;				/*P1020744*/
	/*P1020744 del*/

	hdr->id = req->id;
	hdr->data_len = HVR_DRVSVC_DATASIZE;
}

/*# ****************************************************************************
カーネルとデーモンでやり取りを行うデータ構造体に、
要求種別に応じたデータを設定する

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
void hvr_drvsvc_set_request(
	struct hvr_daemon_request *buff,
	struct hvr_daemon_req_comm *req) {

	hvr_drvsvc_set_request_common_hdr(&buff->hdr, req);

	switch (req->event) {
	case HVR_DRVSVC_REQ_CHECK_COM:
	case HVR_DRVSVC_REQ_HOST_RESET:
		/* 障害問い合わせ、またはリセット要求の場合は
		   レプリケーション先のHAモニタの系の名称を設定する */
		strncpy(buff->hamon_hostname,
			req->host_name,
			HVR_DAEMON_STR_HAMON_HOSTNAME_LEN);
		/* 上記以外は確保時に初期化済み */
		break;
	case HVR_DRVSVC_REQ_HVR_DEV_STALE:
		/* stale化要求の場合は
		   レプリケーション先のHAモニタの系の名称、
		   staleにするレプリケーション擬似デバイス名を設定する */
		strncpy(buff->hamon_hostname,
			req->host_name,
			HVR_DAEMON_STR_HAMON_HOSTNAME_LEN);
		strncpy(buff->stale_rpl_device,
			req->repli_dev,
			HVR_DAEMON_STR_STALE_RPLNAME_LEN);
		/* 上記以外は確保時に初期化済み */
		break;
	default:
		break;
	}
}


/*# ****************************************************************************
イベントIDを採番して返す関数

返り値
 0以上: 採番されたイベントID
ロック
 必須条件:      無し
 確保解放:      hamon_svc_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
unsigned int hvr_get_service_eventid(struct hvr_hamon_if *hamon_if)
{
	unsigned int eventid;
	unsigned long irq;

	spin_lock_irqsave(&hamon_if->hamon_svc_lock, irq);
	hamon_if->eventid++;
	eventid = hamon_if->eventid;
	spin_unlock_irqrestore(&hamon_if->hamon_svc_lock, irq);

	return eventid;
}


/*# ****************************************************************************
要求キューからHAモニタへの要求を取りだす関数

返り値
 true:  要求を取得した
 false: 未処理の要求が無い
ロック
 必須条件:      無し
 確保解放:      hamon_svc_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
bool hvr_get_service_request(
	struct hvr_daemon_req_comm **comm)	/* リストから取り出した要求のアドレス */
{
	struct hvr_base *base;		/* base構造体 */
	struct hvr_hamon_if *hamon_if;
	struct list_head *ent;

	unsigned long irq;

	base = hvr_get_hvr_base();
	hamon_if = base->hamon_if;

	spin_lock_irqsave(&hamon_if->hamon_svc_lock, irq);
	if (list_empty(&hamon_if->hamon_request_q)) {
		/* 処理待ちリストに無い場合は何もしない */
		spin_unlock_irqrestore(&hamon_if->hamon_svc_lock, irq);
		*comm = NULL;
		return false;
	}

	/* 対象の要求を「要求キュー」から取り出し、「処理中キュー」に追加する */
	ent = hamon_if->hamon_request_q.next;
	list_del_init(ent);
	list_add_tail(ent, &hamon_if->hamon_completion_q);
	spin_unlock_irqrestore(&hamon_if->hamon_svc_lock, irq);

	*comm = list_entry(ent, struct hvr_daemon_req_comm, entry);
	return true;
}


/*# ****************************************************************************
要求IDをキーにして処理中キューから指定された要求IDの要求を取りだす

返り値
 NULL:  指定された要求IDの要求がない
 NULL以外: 指定された要求IDの要求
ロック
 必須条件:      無し
 確保解放:      hamon_svc_lock
 解放確保:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 なし
*******************************************************************************/
struct hvr_daemon_req_comm *hvr_get_request_by_id(int eventid)
{
	struct hvr_base *base;		/* base構造体 */
	struct hvr_hamon_if *hamon_if;
	struct list_head *ent;

	unsigned long irq;

	struct hvr_daemon_req_comm *comm;

	base = hvr_get_hvr_base();
	hamon_if = base->hamon_if;

	spin_lock_irqsave(&hamon_if->hamon_svc_lock, irq);
/*P1020838 delete*/

	/* 処理中キューから指定されたeventidの要求を取り出す */
	list_for_each_entry(comm, &hamon_if->hamon_completion_q, entry) {
		if (comm->id == eventid) {
			/* 処理中キューから削除する */
			list_del_init(&comm->entry);
			spin_unlock_irqrestore(&hamon_if->hamon_svc_lock, irq);
			return comm;
		}
	}
/*P1020838 begin*/
	/* 要求待ちキューから指定されたeventidの要求を取り出す */
	list_for_each_entry(comm, &hamon_if->hamon_request_q, entry) {
		if (comm->id == eventid) {
			/* 要求待ちキューから削除する */
			list_del_init(&comm->entry);
			spin_unlock_irqrestore(&hamon_if->hamon_svc_lock, irq);
			return comm;
		}
	}
/*P1020838 end*/

	spin_unlock_irqrestore(&hamon_if->hamon_svc_lock, irq);
	return NULL;
}


/*# ********************************************************************
カーネルからHVRデーモンへの要求用構造体を確保する

返り値
 NULL以外:	要求コードに対応した構造体のアドレス
 NULL:		要求コードに対応した構造体の確保に失敗した

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
struct hvr_daemon_req_comm *hvr_alloc_daemon_request(
	int atomic, int *allocated_size)			/*P1020746*/
{
	struct hvr_daemon_req_comm *comm;
	
	struct hvr_t_alloc_daemon_req_err	trc_data1;
	
	if (atomic == 0) {
		comm = (struct hvr_daemon_req_comm *)kmalloc(
			HVR_DRVSVC_DATASIZE, GFP_KERNEL);
	} else {
		comm = (struct hvr_daemon_req_comm *)kmalloc(
			HVR_DRVSVC_DATASIZE, GFP_ATOMIC);
	}

	if (comm == NULL) {
		*allocated_size = 0;
		
		/* トレース保存 */
		trc_data1.line_num = __LINE__;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_ALLOC_DAEMON_REQ_ERR,
			&trc_data1, sizeof(trc_data1));
		return NULL;
	}
	*allocated_size = HVR_DRVSVC_DATASIZE;
	
	return comm;
}

/*# ********************************************************************
カーネルからHVRデーモンへの要求用構造体hvr_daemon_req_commの削除

返り値
 なし

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し
***********************************************************************/
void hvr_free_daemon_request(struct hvr_daemon_req_comm *comm)
{
	kfree(comm);
}

/*# ********************************************************************
カーネルからHVRデーモンへの要求を登録し、
HVRデーモンのread()をwake_up()する

返り値
 HVR_DAEMON_NORMAL:	要求コードに指定した要求が成功
 HVR_DAEMON_EPARM:	要求コードに指定した要求が失敗
 HVR_DAEMON_NOTFOUND:	要求コードに対応した構造体が存在しない

ロック
 必須条件:	無し
 確保解放:	無し
 解放確保:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 引数req_argに指定する構造体の領域の確保は本関数を呼び出す前に確保すること。
 また、引数hvr_daemon_req_fnで指定したコールバック関数を呼び出すまでは
 領域を解放してはならない。
***********************************************************************/
int hvr_daemon_req(
	int req_code,				/* 要求コード*/
	hvr_cb_fn hvr_daemon_req_fn,		/* 要求の結果受領時に呼び出す
						 * コールバック関数のアドレス */
	struct hvr_daemon_req_comm *req_arg,	/* 要求コードに対応した構造体のアドレス */
	int req_arg_sz)				/* req_argのサイズ */
{
	struct hvr_base *base;		/* base構造体 */
	struct hvr_hamon_if *hamon_if;

	unsigned long irq;

	struct timer_list	*timer;
	unsigned long		timeout;
	void			*fn;
	int			status;
	
	struct hvr_t_daemon_req_enter	trc_data1;
	struct hvr_t_daemon_req_err	trc_data2;
	struct hvr_t_daemon_req_ret	trc_data3;

	base = hvr_get_hvr_base();
	hamon_if = base->hamon_if;

	/* トレース保存 */
	trc_data1.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_DAEMON_REQ_ENTER,
		&trc_data1, sizeof(trc_data1));
	
	/* req_codeの値が範囲外の場合はエラー */
	if (req_code != HVR_DRVSVC_REQ_CHECK_COM      &&	/*P1020744*/
	    req_code != HVR_DRVSVC_REQ_HOST_RESET     &&	/*P1020744*/
	    req_code != HVR_DRVSVC_REQ_HVR_DEV_STALE) {		/*P1020744*/
	    	/* トレース保存 */
	    	trc_data2.label = 10;
	    	trc_data2.req_code = req_code;
	    	hvr_global_trc(HVR_TRC_MAIN, HVR_T_DAEMON_REQ_ERR,
	    		&trc_data2, sizeof(trc_data2));
		return HVR_DAEMON_EPARM;
	}
	/* コールバック関数がNULLの場合はエラー */
	if (hvr_daemon_req_fn == NULL) {
		/* トレース保存 */
		trc_data2.label = 20;
		trc_data2.req_code = req_code;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_DAEMON_REQ_ERR,
			&trc_data2, sizeof(trc_data2));
		return HVR_DAEMON_EPARM;
	}
	/* req_argがNULLの場合はエラー */
	if (req_arg == NULL) {
		/* トレース保存 */
		trc_data2.label = 30;
		trc_data2.req_code = req_code;
		hvr_global_trc(HVR_TRC_MAIN, HVR_T_DAEMON_REQ_ERR,
			&trc_data2, sizeof(trc_data2));
		return HVR_DAEMON_EPARM;
	}
	/* Todo: ここに要求コードに対応する構造体のサイズと
	 * req_arg_szが一致しているかのエラー判定処理が必要 */

	/* コールバック関数呼び出し用のworkqueue初期化 */
	INIT_WORK(&req_arg->mon_req_callback_work, &hvr_mon_req_callback_work);

	/* 要求に引数で与えられた情報を設定する */
	req_arg->event = req_code;
	req_arg->id = hvr_get_service_eventid(hamon_if);
	req_arg->req_fn = hvr_daemon_req_fn;

	/* 要求キューに追加する */
	spin_lock_irqsave(&hamon_if->hamon_svc_lock, irq);
	list_add_tail(&req_arg->entry, &hamon_if->hamon_request_q);
	spin_unlock_irqrestore(&hamon_if->hamon_svc_lock, irq);

	/* タイマ起動 */
	timeout = jiffies + HVR_DRVSVC_TIMEOUT;
	timer_setup(&req_arg->req_timeout, hvr_mon_req_timeout, 0);
	req_arg->req_timeout.expires = timeout;
	mod_timer(&req_arg->req_timeout, timeout);

	/* 要求を待機しているプロセスを起床する */
	wake_up_interruptible(&hamon_if->service_read_waitq);

	/* トレース保存 */
	trc_data3.line_num = __LINE__;
	hvr_global_trc(HVR_TRC_MAIN, HVR_T_DAEMON_REQ_RET,
		&trc_data1, sizeof(trc_data1));

	return HVR_DAEMON_NORMAL;
}
