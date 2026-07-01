/* Copyright (C) 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */
/*P1020690 add file*/

#ifndef _HVR_HVR_SERVICE_H
#define _HVR_HVR_SERVICE_H

#ifdef __KERNEL__
#include <linux/cdev.h>
#include "hvr_replication_device.h"
#endif /*__KERNEL__*/

/* ユーザ・カーネル両方から参照可能 */

/* キャラクタデバイスへのフルパス */
#define HVR_DRVSVC_IFDEV_PATH			"/dev/hvrsvc"
/* キャラクタデバイスの親ディレクトリ */
#define HVR_DRVSVC_IFDEVNAME_FOR_LOOKUP		"/dev"
/* キャラクタデバイスのファイル名 */
#define HVR_DRVSVC_DEVICENAME			"hvrsvc"

typedef void (* hvr_mon_timeout_fn)(struct timer_list *rtimer);

/* hvr_daemon_reqの戻り値 */
#define HVR_DAEMON_NORMAL		(0)
#define HVR_DAEMON_EPARM		(-1)
#define HVR_DAEMON_NOTFOUND		(-2)

#define HVR_MON_NORMAL				1
#define HVR_MON_NOEXIST				2
#define HVR_MON_EPARAM				3
#define HVR_MON_NOTFOUND			4
#define HVR_MON_SYSERR				5
#define HVR_MON_CONFIGERR			6
#define HVR_MON_EPARAM_INVALID_HOST		7		/*P1021547*/

#define HVR_MON_PROB_OWN	10
#define HVR_MON_PROB_OPO	11
#define HVR_MON_PROB_EQU	12


/* HAモニタのホスト名の長さ(NULLを含まない) */
#define HVR_DAEMON_STR_HAMON_HOSTNAME_LEN	32
/* stale化する擬似デバイス名の長さ(NULLを含まない) */
#define HVR_DAEMON_STR_STALE_RPLNAME_LEN	16

/* アイキャッチ */
#define HVR_DRVSVC_EYECATCH		"HVRD"
/* read/writeデータサイズ */
#define HVR_DRVSVC_DATASIZE		512

/*  */
#define HVR_DRVSVC_TIMEOUT		HVR_MSEC_TO_HZ(30 * 1000);

/*P1020744 begin*/
/*eventの値*/
/*通信障害の推定部位(AZ1 or AZ2)の問い合わせ(read)*/
#define HVR_DRVSVC_REQ_CHECK_COM	0x0010
/*ホスト（レプリケーション先）のレプリケーション擬似デバイスのstale化を依頼(read)*/
#define HVR_DRVSVC_REQ_HVR_DEV_STALE	0x0020
/*ホスト（レプリケーション先）のリセット要求(read)*/
#define HVR_DRVSVC_REQ_HOST_RESET	0x0030
/*通信障害の推定部位(AZ1 or AZ2)の問い合わせの結果(write)*/
#define HVR_DRVSVC_RSP_CHECK_COM	0x0011
/*ホスト（レプリケーション先）のレプリケーション擬似デバイスのstale化を依頼した結果(write)*/
#define HVR_DRVSVC_RSP_HVR_DEV_STALE	0x0021
/*ホスト（レプリケーション先）のリセット要求の要求結果(write)*/
#define HVR_DRVSVC_RSP_HOST_RESET	0x0031
/*ホスト（レプリケーション先）のリセット要求の処理結果(write)*/
#define HVR_DRVSVC_RSP_HOST_RESET_RESULT	0x0041
/*P1020744 end*/


/* カーネルとデーモン同士の要求・結果構造体 */
/* 共通ヘッダ(64Byte) */
struct hvr_daemon_common_header {
	char eyecatch[4];	/* 「HVRD」固定 */
	int event;		/* 通信の種別 */
	int id;			/* 要求のID */
	char reserved[48];	/* リザーブ領域 */
	unsigned int data_len;	/* 通信データ長 */
};

/* 通信障害の推定部位(AZ1 or AZ2)の問い合わせ */
/* またはホスト（レプリケーション先）のリセット依頼のデータ構造(512byte)*/
struct hvr_daemon_request {
	struct hvr_daemon_common_header hdr;	/* 共通ヘッダ */
	char hamon_hostname[HVR_DAEMON_STR_HAMON_HOSTNAME_LEN];		/* ホスト（レプリケーション先）のHAモニタのホスト名 */
	char stale_rpl_device[HVR_DAEMON_STR_STALE_RPLNAME_LEN];	/* stale化する擬似デバイス名。stale化要求以外の場合は0 */
	char reserved[400];	/* リザーブ領域 */
};

/* 通信障害の推定部位(AZ1 or AZ2)の問い合わせの結果のデータ構造 */
struct hvr_daemon_response {
	struct hvr_daemon_common_header hdr;	/* 共通ヘッダ */
	int mon_result;		/* HAモニタの実行結果 */
	int result;		/* 障害が発生した系の判定結果/stale化要求の結果
				 * リセットの実行結果/リセットの処理結果
				 */
	int cmd_rc;		/* HVRDのstaleコマンドの実行結果。
				 * stale化要求以外の場合は0
				 */
	char reserved[436];	/* リザーブ領域 */
};


/* ユーザ空間のみ参照可能 */
#ifndef __KERNEL__

#endif /*__KERNEL__*/


/* カーネル空間のみ参照可能 */
#ifdef __KERNEL__


/*P1020744 del*/

struct hvr_daemon_req_comm;

/* HVRデーモンへの要求の結果受領時のコールバック関数 */
typedef void (*hvr_cb_fn)(struct hvr_daemon_req_comm *p, int result);


/* HVRDデーモン連動管理用構造体 */
struct hvr_hamon_if {
	wait_queue_head_t service_read_waitq;	/* HAモニタへの要求の発生を待機するWaitQueue */
	struct list_head hamon_request_q;		/* HAモニタへの要求Queue */
	struct list_head hamon_completion_q;		/* HAモニタへの要求の完了待ちQueue★処理中Queue */
	spinlock_t hamon_svc_lock;		/* HAモニタへの要求Queueとeventidのロック */
	unsigned int eventid;			/* イベントID */
};

/* ドライバ操作用キャラクタデバイスの管理用構造体 */
struct hvr_drv_service_chrdev {
	dev_t hvrsvc_devno;	/* /dev/hvrsvcのデバイス番号 */
	struct cdev chrdev;	/* /dev/hvrsvcのキャラクタデバイスの管理構造体 */
};

/* 要求キューへの登録関数(hvr_daemon_req())で使用する
 * カーネルからHVRデーモンへの要求管理構造体*/
/* 共通部 */
struct hvr_daemon_req_comm {
	int event;		/* 通信の種別 */
	int id;			/* 要求のID */
	hvr_cb_fn req_fn;	/* 結果受領時、callback関数ポインタ */
	struct list_head entry;	/* 要求キュー/処理中キューへの要求 */
	int rinf;		/* 要求の実行結果詳細を示す */
	int mon_result;		/* 要求の実行結果を示す */
	void* rcmnd_ptr;
	unsigned int ioseq;	/* IOシーケンス番号 *//*P1020847*/
	struct hvr_rpl_device *hrdev;	/* レプリケーションデバイス *//*P1020880*/
	char host_name[HVR_DAEMON_STR_HAMON_HOSTNAME_LEN+1];
				/* レプリケーション先サーバ名(HAモニタのserver名) */
	char repli_dev[HVR_DAEMON_STR_STALE_RPLNAME_LEN+1];
				/* 擬似デバイス名 */

	struct timer_list	req_timeout;	/* タイムアウト用のタイマー */
	struct work_struct	mon_req_callback_work;
				/* コールバック呼び出し用のwork */
};

/*-----------------------------------------------------*/
/* /dev/hvrsvcの各メソッド                             */
/*-----------------------------------------------------*/
int hvr_drvsvc_open(struct inode *inode, struct file *filep);
int hvr_drvsvc_release(struct inode *inode, struct file *filep);
ssize_t hvr_drvsvc_read(struct file *filep, char __user *ubuf, size_t len, loff_t *off);
ssize_t hvr_drvsvc_write(struct file *filep, const char __user *ubuf, size_t len, loff_t *off);
long hvr_drvsvc_ioctl(struct file *filep, unsigned int cmd, unsigned long arg);

/*----------------------------------------------------------------*/
/* ドライバ全体のコントロール用キャラクタデバイスの作成・削除関数 */
/*----------------------------------------------------------------*/
int hvr_create_drv_service_chdev(void);
void hvr_release_drv_service_chdev(void);

int hvr_init_hamon_if(void);

bool hvr_get_service_request(struct hvr_daemon_req_comm **comm);
void hvr_drvsvc_set_request(struct hvr_daemon_request *buff, struct hvr_daemon_req_comm *req);

struct hvr_daemon_req_comm *hvr_alloc_daemon_request(int atomic, int *allocated_size);		/*P1020746*/
void hvr_free_daemon_request(struct hvr_daemon_req_comm *comm);
int hvr_daemon_req(int req_code, hvr_cb_fn hvr_daemon_req_fn, struct hvr_daemon_req_comm *req_arg, int req_arg_sz);
void hvr_drvsvc_print_response(struct hvr_daemon_response *cmn);
struct hvr_daemon_req_comm *hvr_get_request_by_id(int eventid);
void hvr_mon_req_callback_work(struct work_struct *work);
int hvr_mon_delete_timer(struct hvr_daemon_req_comm *comm);

/*P1020732 begin*/
/*----------------------------------------------------------------*/
/* コールバック関数                                               */
/*----------------------------------------------------------------*/
void hvr_sec_io_timeout_check_com_cb(struct hvr_daemon_req_comm *p, int result);
void hvr_sec_mng_ioerr_dev_stale_cb(struct hvr_daemon_req_comm *p, int result);
/*P1020732 end*/

#endif /*__KERNEL__*/

#endif /* _HVR_HVR_SERVICE_H */

