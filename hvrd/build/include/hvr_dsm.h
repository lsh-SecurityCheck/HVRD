/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#ifndef _HVR_DSM_H
#define _HVR_DSM_H

#include <linux/workqueue.h>
#include <linux/spinlock.h>
#include <linux/wait.h>
#include <linux/list.h>
#include <linux/mempool.h>

#include "hvr_cluster.h"
#include "hvr_worker.h"
#include "hvr_macros.h"

/* 定数定義 */
#define HVR_DSM_MAX_NAME		(16)

#define HVR_DSM_OK			(0)
#define HVR_DSM_FAILED			(-1)

#define HVR_DSM_VERSION			1

#define HVR_DEV_ID_IN_UNUSE		0
#define HVR_DEV_ID_IN_USE		1

#define HVR_DSM_TM_STS_NONE	0	/* タイマー未開始 */
#define HVR_DSM_TM_STS_ACTIVE	1	/* タイマー監視中 */
#define HVR_DSM_TM_STS_FIRED	2	/* タイムアウト発生済 */
#define HVR_DSM_TM_STS_DEAD	3	/* タイマー終了 */

#define HVR_DSM_TM_SET_REQ	0x01	/* ロック発行元 */
#define HVR_DSM_TM_SET_MASTER	0x02	/* ロック制御ホスト */
#define HVR_DSM_TM_SET_OTHER	0x03	/* その他のホスト */

#define HVR_W_LOCK_LOG_COUNT	28	/* hvr_w_lock_statusの個数 */

#define HVR_W_LOCK_TIMEOUT_IO	5	/* IO用w_lockタイムアウト時間 *P1010450*/
#define HVR_W_LOCK_TIMEOUT	30	/* w_lockのタイムアウト時間 */
#define HVR_W_LOCK_BUFFER_TIME	2	/* w_lockのバッファ時間		  P1021083
					 * 内部処理のタイムアウト時間は	  P1021083
					 * 全体のタイムアウト時間より	  P1021083
					 * バッファ時間分短くする	  P1021083
					 */				/*P1021083*/
/* 「IO処理パスのstale化」でのw_lockのタイムアウト時間			  P1021122
 * w_lockの内部処理によるTCP応答待ちのタイムアウト時間は		  P1021122
 * dsm_w_lock()で指定した値-2秒となる。通信障害時に1秒で		  P1021122
 * タイムアウトし共有メモリの切り離しをさせるため3秒を指定する。	  P1021122*/
#define HVR_W_LOCK_STALE_IOPATH_TIMEOUT	(1 + HVR_W_LOCK_BUFFER_TIME)	/*P1021122*/
/* 「運用中同期」でのw_lockのタイムアウト時間も同様。			  P1021130
 * r_lockのタイムアウト時間は指定時間通りのため1秒を指定する。		  P1021130*/
#define HVR_W_LOCK_SYNC_IN_OPE_TIMEOUT	(1 + HVR_W_LOCK_BUFFER_TIME)	/*P1021130*/
#define HVR_R_LOCK_SYNC_IN_OPE_TIMEOUT	1				/*P1021130*/
#define HVR_R_LOCK_TIMEOUT	10	/* r_lockのタイムアウト時間 */

#define HVR_RPL_UNCONFIG	0
#define HVR_RPL_CONFIG		1

/*P1020913 bdgin*/
#define HVR_DSM_LOCK_ID_SEQ_MASK 0x0FFFFFFF 	/* lock_idシフト用下位28bit */
#define HVR_DSM_LOCK_ID_HOST_SHIFT 28		/* lock_idシフト用 */
/*P1020913 end*/

/* 共有メモリの面の定義 */
#define HVR_DSM_MEM_GLOBAL		0   /* グローバル面 */
#define HVR_DSM_MEM_ROLLBACK		1   /* ロールバック面 *//*P1020953*/
#define HVR_DSM_MEM_LOCAL		2   /* ローカル面 */	/*P1020953*/
#define HVR_DSM_MEM_NUM			3   /* 面数(3) */

/* write_lock確保・解放の要求結果 */
#define HVR_DSM_RC_INVALID               0   /* 不正 */
#define HVR_DSM_RC_W_LOCK_ALLOWED        1   /* ロック許可 */
#define HVR_DSM_RC_W_LOCK_NOT_ALLOWED    2   /* ロック不許可 */
#define HVR_DSM_RC_W_UNLOCK_ALLOWED      3   /* アンロック成功 */
#define HVR_DSM_RC_W_UNLOCK_NOT_ALLOWED  4   /* アンロック失敗 */

/* 共有メモリの種別(クラスタ/擬似デバイス) */
#define HVR_DSM_AREA_TYPE_NONE		0
#define HVR_DSM_AREA_TYPE_CLUSTER	1    /* クラスタ関連(hvr_dsm_cluster) */
#define HVR_DSM_AREA_TYPE_RDEV		2    /* 擬似デバイス関連(hvr_dsm_rdev) */

/*P1020906 begin*/
/* Configオペレーションの実行状態 */
#define HVR_CONFIG_OPE_NOT_EXEC     0    /* 実行中でない(未実行 or 完了) */
#define HVR_CONFIG_OPE_INPROGRESS   1    /* 実行中(他ホストは排他、完了待ち)*/
#define HVR_CONFIG_OPE_FAILED       2    /* 失敗 */
/*P1020906 end*/

enum hvr_w_lock_status {
	/* 上位ビット 01:実行ホスト、02:ロック制御ホスト、04:その他のホスト */
	HVR_W_LOCK_NONE = 0x0000,		/* write_lock未実施 */
	
	HVR_W_LOCK_REQ_SEND = 0x0101,		/* 実行ホスト：write_lock要求済み(1a) */
	HVR_W_LOCK_MASTER_REQ_RECV = 0x0202,	/* ロック制御ホスト：write_lock要求受け付け(1a) */

	HVR_W_LOCK_MASTER_REQ_SEND = 0x0203,	/* ロック制御ホスト：全ホストへwrite_lock要求送信(1b) */
	HVR_W_LOCK_OTHER_REQ_RECV = 0x0404,	/* 全ホスト：write_lock要求を受信(1b) */

	HVR_W_LOCK_OTHER_REQ_COMP_SEND = 0x0405,	/* 全ホスト：write_lock要求OKを送信(1c) */
	HVR_W_LOCK_MASTER_REQ_COMP_RECV = 0x0206,	/* ロック制御ホスト：全ホストからwrite_lock OKを受信(1c) */

	HVR_W_LOCK_MASTER_COMP_SEND = 0x0207,	/* ロック制御ホスト：write_lock要求完了送信(1d) */
	HVR_W_LOCK_REQ_COMP_RECV = 0x0108,	/* 実行ホスト：write_lock要求完了受信(1d) */

	HVR_UPDATE_REQ_SEND = 0x0109,		/* 実行ホスト：update要求済み(2a) */
	HVR_UPDATE_MASTER_REQ_RECV = 0x020a,	/* ロック制御ホスト：update要求受け付け(2a) */

	HVR_UPDATE_MASTER_LOCAL_SEND = 0x020b,	/* ロック制御ホスト：全ホストへロカール面更新要求送信(2b) */
	HVR_UPDATE_OTHER_LOCAL_RECV = 0x040c,	/* 全ホスト：ロカール面更新要求受信(2b) */

	HVR_UPDATE_OTHER_LOCAL_COMP_SEND = 0x040d,	/* 全ホスト：ロカール面更新完了送信(2c) */
	HVR_UPDATE_MASTER_LOCAL_COMP_RECV = 0x020e,	/* ロック制御ホスト：全ホストからロカール面更新完了を受信(2c) */

	HVR_UPDATE_MASTER_GLOBAL_SEND = 0x020f,	/* ロック制御ホスト：全ホストからGLOBAL面更新要求を送信(3a) */
	HVR_UPDATE_OTHER_GLOBAL_RECV = 0x0410,	/* 全ホスト：GLOBAL面更新要求を受信(3a) */

	HVR_UPDATE_OTHER_GLOBAL_COMP_SEND = 0x0411,	/* 全ホスト：GLOBAL面更新完了を送信(3b) */
	HVR_UPDATE_MASTER_GLOBAL_COMP_RECV = 0x0212,	/* ロック制御ホスト：全ホストからGLOBAL面更新完了を受信(3b) */

	HVR_UPDATE_MASTER_COMP_SEND = 0x0213,	/* ロック制御ホスト： update要求完了を送信(3c) */
	HVR_UPDATE_REQ_COMP_RECV = 0x0114,	/* 実行ホスト： update要求完了を受信(3c) */
	
	HVR_W_UNLOCK_REQ_SEND = 0x0115,		/* 実行ホスト：write_unlock要求(4a) */
	HVR_W_UNLOCK_MASTER_RECV = 0x0216,	/* ロック制御ホスト：write_unlock要求受信(4a) */
	
	HVR_W_UNLOCK_MASTER_REQ_SEND = 0x0217,	/* ロック制御ホスト：全ホストへwrite_unlock要求送信(4b) */
	HVR_W_UNLOCK_OTHER_REQ_RECV = 0x0418,	/* 全ホスト：write_unlock要求受信(4b) */
	
	HVR_W_UNLOCK_OTHER_REQ_COMP_SEND = 0x0419,	/* 全ホスト：write_unlock要求OK送信(4c) */
	HVR_W_UNLOCK_MASTER_REQ_COMP_RECV = 0x021a,	/* ロック制御ホスト：write_unlock要求OK受信(4c) */
	
	HVR_W_UNLOCK_MASTER_COMP_SEND = 0x021b,	/* ロック制御ホスト：write_unlock完了送信(4d) */
	HVR_W_UNLOCK_REQ_COMP_RECV = 0x011c,	/* 実行ホスト：write_unlock要求O完了受信(4d) */

	HVR_W_ABORTED = 0xffff,			/* タイムアウトした */

};
//上位bitホスト、下位ビット順番

/* タイムアウトハンドラ */
typedef void (* hvr_w_lock_to_fn)(struct timer_list *rtimer);

/* 各ホストの定義と接続状況 */
struct hvr_cluster_host_dsm {
	char host_name[HVR_MAX_HOSTNAME + 1];	/* ホスト名 */
	struct in_addr peer_add;		/* IP */
	enum hvr_conn_stat stat;		/* 接続状況 */
};

/* 認識済のボリュームの情報 */
struct hvr_vdev_dsm {
	int vdev_id;					/* 採番したvdev_id */
	char host_name[HVR_MAX_HOSTNAME + 1];		/* 接続しているホスト名 */
	char alias[HVR_MAX_ALIASNAME + 1];	/* エイリアス名 */
	char model_name[HVR_MAX_MODELNANE + 1];		/* モデル名(型番) *//*P1010438*/
	char serial_number[HVR_MAX_VOLUME_ID + 1];	/* シリアル番号(装置製番) *//*P1010522*/
	enum hvr_device_type device_type;	/* 本構造体で管理するデバイス種別 */
	int partition;				/* パーティション番号 */
	unsigned long long part_sec_start;	/* 本構造体で管理するパーティションの先頭セクタ */
	unsigned long long part_sec_size;	/* 本構造体で管理するパーティションサイズ*/
	int real_dev_status;			/* vdevのreal_dev_status */
	unsigned long long	rplmng_lba;	/* 管理領域のLBA */
	unsigned long long	vdev_real_sectors;	/* vdevのサイズ */
};

/* 各ホストでの擬似デバイス構成状況 */
struct hvr_cfg_rdev_dsm_each_host
{
	char host_name[HVR_MAX_HOSTNAME + 1];		/* ホスト名 */
	int rdev_cfg;					/* 1:構成済み 0:未構成 */
};

/* 構成済みの擬似デバイスの情報 */
struct hvr_cfg_rdev_dsm {
	int rdev_id;					/* 採番したrdev_id */
	char rpl_name[HVR_MAX_REPLI_DEVICENAME + 1];	/* 擬似デバイス名 */ /*P1021795*/
	struct hvr_cfg_rdev_dsm_each_host cfg_rdev_dsm_each_host[HVR_MAX_HOSTS]; /* 各ホストでの構成状況 */
};

/* クラスタ間で共有する情報の定義 */
struct hvr_dsm_cluster_entry {
	enum hvr_cluster_stat		clst_stat;	/* クラスタ全体のstatus */
	struct hvr_cluster_host_dsm	cluster_host_dsm[HVR_MAX_CONNECTION];	/* クラスタを構成するホストの情報 */
	struct hvr_vdev_dsm vdev_dsm[HVR_MAX_VOL_DEV];	/* クラスタで認識済のボリュームの情報 */
	struct hvr_cfg_rdev_dsm cfg_rdev_dsm[HVR_MAX_RPL_DEV];	/* 構成済みの擬似デバイスの情報 */
	
	int rdev_ids[HVR_MAX_RPL_DEV];	/* 割り当て済のrdev_idを記録する配列 */
	int current_rdev_id;		/* rdev構造体に割り当てた最新のrdev_id */
	int vdev_ids[HVR_MAX_VOL_DEV];	/* 認識済のボリューム(EBSまたはパーティション)のIDを記録する配列 */
	int current_vdev_id;		/* vdev構造体に割り当てた最新のvdev_id */
	int config_started;		/* configオペレーションの開始を示す    *//*P1010559*/
};


/* 各ホストでの擬似デバイスの状態 */
struct hvr_dsm_rdev_each_host
{
	char hostname[HVR_MAX_HOSTNAME + 1];	/* ホスト名 */
	int activity;				/* 各ホストでのactivity(online-*,offline) */
	int open_count;				/* 各ホストでのopenカウンタ */
};

/* 擬似デバイスを構成するボリュームの情報 */
struct hvr_rpl_host_vol_alias
{
	char host_name[HVR_MAX_HOSTNAME + 1];		/* ボリュームが接続されているホスト名 */
	char vol_id[HVR_MAX_VOLUME_ID + 1];		/* ボリュームID *//*P1010522*/
	int partition;					/* パーティション番号 */
	char alias[HVR_MAX_ALIASNAME + 1];		/* エイリアス名 */
};

/* rdev毎にホスト間で共有する情報の定義 */
struct hvr_dsm_rdev_entry
{
	char devname[HVR_MAX_REPLI_DEVICENAME + 1]; /* 擬似デバイス名 */ /*P1021795*/
	int rpl_status;				/* 擬似デバイスの状態(sync,stale) */
	struct hvr_rpl_host_vol_alias	rpl_host_vol_alias[HVR_RPL_MAX_DEV]; /* 擬似デバイスを構成するボリュームの情報 */
	int real_dev_status[HVR_RPL_MAX_DEV];	/* 擬似デバイスを構成するボリュームの状態 */
	int rpl_count;				/* 擬似デバイスの構成ボリューム数 */
	int single_open_flag;			/* 擬似デバイスが排他オープン中 */
	int online_inprogress;			/* 擬似デバイスのonline処理中 */
	int online_write_rx_stop;		/* online-force中の新規Write受付停止 */ /*P1021543*/
	int blockade;				/* 擬似デバイスの閉塞状態 P1010676*/
	struct hvr_dsm_rdev_each_host rdev_each_host[HVR_MAX_HOSTS]; /* 各ホストでの擬似デバイスの状態 */
	unsigned int rplmng_seqno;		/* 管理領域のシーケンス番号 P1020734*/
	int all_data_unmatch_flag;		/* 擬似デバイスが全面不一致であるか否か P1020734*/
/*P1020951 begin */
	int rpl_timeout;			/* rpl_timeoutパラメータ値    */
	int vol_rd_rcount;			/* vol_rd_rcountパラメータ値  */
	int vol_rd_timeout;			/* vol_rd_timeoutパラメータ値 */
	int vol_wr_rcount;			/* vol_wr_rcountパラメータ値  */
	int vol_wr_timeout;			/* vol_wr_timeoutパラメータ値 */
/*P1020951 end */
	struct hvr_rpl_control_opt control_opt;	/* 擬似デバイスの動作制御オプション P1020734*/
};

/* 共有メモリ領域を保護するワード */
struct hvr_dsm_lock_word {
	struct hvr_host *write_lock_owner;	/* writeロックの制御権を持つホスト */
	int read_locks;				/* このロックワードにて獲得中のread_lock数 */
	int write_lock;				/* このロックワードにて獲得中のwrite_lock数 */
	int preserved_write_lock;		/* write_lockを要求中のホストの有無
						 * 0:なし 1:あり
						 */
	int force_lock;				/* 強制モードで動作 */	/*P1010450*/
	int rpl_split;				/* 擬似デバイス切り離し済み */	/*P1010450*/

	spinlock_t dsm_lock;			/* この構造体のメンバを保護する排他ワード。(spinlock) */
	wait_queue_head_t write_waiters;	/* write_lockを獲得要求し待機中のプロセスのキュー */
	wait_queue_head_t read_waiters;		/* read_lockを獲得要求し待機中のプロセスのキュー */
	struct work_struct work_q;		/* 遅延獲得を指示されたときのプロセス起動用のworkqueue */
	unsigned int write_lock_id;		/* ロック制御ホストが採番をしたlock_id *//*P1020785*/
	int updated;				/* write_lock確保中かつ、updateによる
						 * グローバル面の更新指示がこのホストに到達した
						 * on(1)、off(0)
						 */
	struct timer_list write_lock_timeout;	/* write_lockの獲得期間を超過した場合に
						 * リカバリ処理を起動するためのタイマ
						 */
	int	recv_count;			/* 他ホストへの要求応答数 */
	int	self_lock_req;			/* writeロックの制御ホストと要求ホストが同じ
						 * 0:異なる 1:同じ
						 */
	int	dirty_read;			/* dirty read要求の場合on(1) */

	struct completion w_lock_done;		/* write_lock確保・解放待機 */
	struct hvr_tcp_recvmsg_mng *recvmng;	/* TCP受信結果の保存 */
	int w_lock_rc;				/* 直近のwrite_lock確保・解放の結果 */

	spinlock_t dsm_cluster_lock;	/* dirty用のclusterのグローバル面のみを保護する排他(spinlock) */
	spinlock_t dsm_rdev_lock;	/* dirty用のrdev_dsmのグローバル面のみを保護する排他(spinlock) */
	
	int			expired_time;	/* タイムアウト時間 P1020785 */
	
	struct list_head	lock_list_head; /* ロック取得時の情報用リストヘッド */	/*P1020785*/
	struct hvr_dsm_lock_info *acq_w_lock_info;	/* w_lockが取得できたlock_info P1020785*/
};

/*P1020785 begin*/
/* ロック取得時の情報用リスト構造体 lock_list_head*/
struct hvr_dsm_lock_info {
	struct hvr_dsm_lock_word	*lock;		/* 対象のlock_wordのポインタ */
	unsigned int			pid;		/* w_lock実行pid */
	unsigned int			lock_id;	/* 自身のlock_id */
	struct hvr_host			*req_host;	/* w_lock要求元のホスト P1020940*/
	struct timer_list		w_lock_timer;		/* タイマー本体 */
	hvr_w_lock_to_fn		w_lock_to_fn;		/* タイムアウト時の呼び出し関数 */
	int				w_lock_to_status;	/* タイマ設定済みか */
	enum		hvr_w_lock_status w_lock_status;			/* w_lockの進行状況 */
	int		w_lock_status_log[HVR_W_LOCK_LOG_COUNT];
	int		current_log;
	struct		list_head		lock_list;
};
/*P1020785 end*/

/* ロックの遅延獲得を要求した場合に要求元と遅延実行のプロセス間で情報を受け渡す構造体 */
struct hvr_dsm_lock_instance {
	struct hvr_dsm_lock_word *parent;	/* 確保を要求したロックワード */
	unsigned int lock_id;			/* 自身のlock_id */
	int timeout;
	int rc;					/* 獲得結果 */
	void *data;				/* その他の受け渡しデータ */

	void (*fn)(struct hvr_dsm_lock_instance *in);	 /*ロック獲得結果の通知 */
	struct work_struct work;
};

/* 分散共有メモリ領域(クラスタとレプリケーション用擬似デバイス共通定義)
 * クラスタ(hvr_dsm_cluster)と擬似デバイス(hvr_dsm_rdev)を
 * 関数の引数として渡す時などで処理共通化をするための構造体 
 * hvr_dsm_common/hvr_dsm_cluster/hvr_dsm_rdev でメンバ定義
 */
struct hvr_dsm_common {
	int type;			/* 構造体の種別rdevかclusterか */
	int seqno;			/* 分散共有メモリ領域のシーケンス番号 */
	struct hvr_dsm_lock_word lock;	/* ロックワード */
	/* ここまでのメンバは、
	 * hvr_dsm_common/hvr_dsm_cluster/hvr_dsm_rdevで共通の定義。
	 * 順序やサイズを合わせること
	 */
};

/* 分散共有メモリ領域(クラスタ関連) */
struct hvr_dsm_cluster {
	int type;			/* 種別:cluster(1)かrdev(2)か */
	int seqno;			/* 分散共有メモリ領域のシーケンス番号 */
	struct hvr_dsm_lock_word cluster_lock;	/* この構造体で定義される分散共有メモリ領域を、
						 * クラスタ間で排他保護(read/write lock)する
						 * 排他ワード
						 */
	/* ここまでのメンバは、
	 * hvr_dsm_common/hvr_dsm_cluster/hvr_dsm_rdevで共通の定義。
	 * 順序やサイズを合わせること
	 */
	struct hvr_dsm_cluster_entry	cluster[HVR_DSM_MEM_NUM];	
							/* 分散共有メモリ領域の本体 */
							/* 添え字0の領域: グローバル面
							 *  添え字1の領域: ロールバック面
							 *  添え字2の領域: ローカル面
							 */
};

/* 分散共有メモリ領域(レプリケーション用擬似デバイス関連) */
struct hvr_dsm_rdev {
	int type;			/* 種別 2(rdev) */
	int seqno;			/* 分散共有メモリ領域のシーケンス番号 */
	struct hvr_dsm_lock_word rpl_dev_lock;	/* この構造体で定義される分散共有メモリ領域を、
						 * クラスタ間で排他保護(read/write lock)する
						 * 排他ワード
						 */
	/* ここまでのメンバは、
	 * hvr_dsm_common/hvr_dsm_cluster/hvr_dsm_rdevで共通の定義。
	 * 順序やサイズを合わせること
	 */
	int rdev_id;			/* この構造体のid
					 * (hvr_dsm_table構造体内の
					 * rdev[HVR_RPL_DEV_MAX]配列の添え字
					 */
	char name[HVR_DSM_MAX_NAME+1];	/* この構造体で定義される分散共有メモリ領域の名称
					 * "rdev"+rdev_id(十進数3桁)
					 */
	struct hvr_dsm_rdev_entry rdev[HVR_DSM_MEM_NUM]; 
					 /* 共有メモリとする領域の本体 */
					 /* 添え字0の領域: グローバル面
					  * 添え字1の領域: ロールバック面
					  * 添え字2の領域: ローカル面
					  */

};

struct hvr_dsm_table {
	int version;				/* 構造体のバージョン
						 * 1:  VR:01-01
						 */
	int reconnect_mode;			/* 再接続モードで動作 */	/*P1021203*/
	wait_queue_head_t reconnect_waiters;	/* 再接続待機用のキュー */	/*P1021446*/
	struct hvr_dsm_cluster	dsm_cluster;	/* クラスタの情報のメモリ領域 */
	struct hvr_dsm_rdev	dsm_rdev[HVR_MAX_RPL_DEV];
						/* rdevの情報のメモリ領域 */
};

/* DSMライブラリのlock獲得・解放用の通信パケット本体の定義 */
struct hvr_dsm_packet{
	int eyecatch;
	int type;	/* メモリ領域の種別 0:cluster, 1:rdev */
	int rdev_id;	/* rdevの場合, 対象のrdev_id。clusterの場合,無効 */
	int lock_id;	/* このロックの固有番号(ロック制御ホストが採番したユニーク値) */
	int rc;		/* 処理要求に対する結果応答 (HVR_DSM_OKまたはNG) */
	int timeout;	/* writeロックの制限時間 */
	/* ここまでのメンバは hvr_dsm_packet_updateとhvr_dsm_packet間で合わせる */
	int eyecatch_tail;
};

/* DSMライブラリのメモリ同期(update)用の通信パケット本体の定義 */
struct hvr_dsm_packet_update{
	int eyecatch;
	int type;	/* メモリ領域の種別 0:cluster, 1:rdev */
	int rdev_id;	/* rdevの場合, 対象のrdev_id。clusterの場合,無効 */
	int lock_id;	/* このロックの固有番号(ロック制御ホストが採番したユニーク値) */
	int rc;		/* 処理要求に対する結果応答 (HVR_DSM_OKまたはNG)*/
	int timeout;	/* writeロックの制限時間 */
	/* ここまでのメンバは hvr_dsm_packet_update hvr_dsm_packet間で合わせる */

	/* hvr_dsm_update()で同期するデータの本体 */
	union{
		struct hvr_dsm_rdev_entry rdev;
		struct hvr_dsm_cluster_entry cluster;
	} body;
	int eyecatch_tail;
};

/*P1021203 begin*/
/* ホスト再接続時、DSMの擬似デバイス管理情報の回復要否を管理する構造体エントリ */
struct hvr_dsm_recv_rdev_result {
	int dsm_reg;				/* 1:両方のホストのDSMに定義が存在する
						 * 0:上記以外
						 */
	int recovery;				/* 1:回復必要、0:回復不要 */
	int recv_dsm_from_remote;		/* どちらのホストのDSM情報でDSMを回復するか
						 * 0:mオプションに指定したホスト
						 * 1:mオプションに指定していないホスト
						 */			/*P1021491*/
	int open_count[HVR_MAX_HOSTS];		/* 各ホストのopen_countの値 *//*P1021321*/
};
/* ホスト再接続時、DSMの擬似デバイス管理情報の回復要否を管理する構造体 */
struct hvr_dsm_recv_rdev_table {
	struct hvr_dsm_recv_rdev_result	recv_rdev[HVR_MAX_RPL_DEV];
};

/* ホスト再接続時、相手側ホストから取得するDSM(クラスタ管理情報)格納用構造体 */
struct hvr_dsm_recv_cluster_check {
	int seqno;
	struct hvr_dsm_lock_word cluster_lock;
	enum hvr_cluster_stat clst_stat; /* クラスタ全体のstatus *//*P1021475*/
	struct hvr_cluster_host_dsm	cluster_host_dsm[HVR_MAX_CONNECTION];
					/* クラスタを構成するホストの情報 */
	int rdev_ids[HVR_MAX_RPL_DEV];	/* 割り当て済のrdev_idを記録する配列 */
	int current_rdev_id;		/* rdev構造体に割り当てた最新のrdev_id */
	int vdev_ids[HVR_MAX_VOL_DEV];	/* 認識済のボリューム(EBSまたはパーティション)のIDを記録する配列 */
	int current_vdev_id;		/* vdev構造体に割り当てた最新のvdev_id */
	int config_started;		/* configオペレーションの開始を示す    */
};

/* ホスト再接続時、相手側ホストから取得するDSM(擬似デバイス管理情報)格納用構造体 */
struct hvr_dsm_recv_rdev_check {
	int seqno;
	struct hvr_dsm_lock_word rpl_dev_lock;
	char devname[HVR_MAX_REPLI_DEVICENAME + 1]; 
						/* 擬似デバイス名 */
	int rpl_status;				/* 擬似デバイスの状態(sync,stale) */
	struct hvr_rpl_host_vol_alias	rpl_host_vol_alias[HVR_RPL_MAX_DEV]; 
						/* 擬似デバイスを構成するボリュームの情報 */
	int rpl_count;				/* 擬似デバイスの構成ボリューム数 */
	struct hvr_dsm_rdev_each_host rdev_each_host[HVR_MAX_HOSTS]; 
						/* 各ホストでの擬似デバイスの状態 */
};

/* ホスト再接続時、相手側ホストから取得するDSM格納用構造体 */
struct hvr_dsm_recv_check_data {
	struct hvr_dsm_recv_cluster_check cluster_check;
	struct hvr_dsm_recv_rdev_check rdev_check[HVR_MAX_RPL_DEV];
};
/*P1021203 end*/
/*P1021293 begin*/
/* リモートへのreconnect_modeの設定要求の構造体 */
struct hvr_clu_update_reconnect_mode_arg {
	int	mode;
};
/* リモートへのDSMの情報取得要求の構造体 */
struct hvr_clu_reconnect_dsm_arg {
	unsigned int	buffer_size;
	unsigned int	read_size;
};
struct hvr_clu_reconnect_meta_init_arg {
	char hostname[HVR_MAX_HOSTNAME + 1];
	int  recovery[HVR_MAX_RPL_DEV];
	int  cluster_seqno;			/*P1021328*/
	int  rdev_seqno[HVR_MAX_RPL_DEV];	/*P1021328*/
};
struct hvr_reconnect_recovery_dsm_rdev_entry_arg {
	int  rdev_id;
};
/*P1021293 end*/

/* パケット受信時の処理の関数 */
int hvr_recv_dsm_w_lock(struct hvr_tcp_recvmsg_mng *recvmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_recv_dsm_w_lock_other_hosts(struct hvr_tcp_recvmsg_mng *recvmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_recv_dsm_update(struct hvr_tcp_recvmsg_mng *recvmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_recv_dsm_update_local_other_hosts(struct hvr_tcp_recvmsg_mng *recvmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_recv_dsm_update_stop_other_hosts(struct hvr_tcp_recvmsg_mng *recvmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_recv_dsm_update_global_other_hosts(struct hvr_tcp_recvmsg_mng *recvmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_recv_dsm_w_unlock(struct hvr_tcp_recvmsg_mng *recvmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_recv_dsm_w_unlock_other_hosts(struct hvr_tcp_recvmsg_mng *recvmng, struct hvr_tcp_pkt_cmn_hdr *hdr);

/* タイムアウト処理の関数 */
void hvr_w_lock_timeout(struct timer_list *);

/* 外部提供関数 */
int hvr_dsm_set_cluster_leader(struct hvr_dsm_lock_word *lock);
int hvr_dsm_set_rpl_dev_lock_host(struct hvr_dsm_rdev *dsm_rdev);
struct hvr_dsm_rdev *hvr_dsm_rdev_alloc(void);
void hvr_dsm_rdev_free(struct hvr_dsm_rdev *dsm_rdev);
int hvr_dsm_r_lock(struct hvr_dsm_lock_word *lock, int timeout, int signal);
int hvr_dsm_try_r_lock(struct hvr_dsm_lock_word *lock);
int hvr_dsm_r_lock_spin(struct hvr_dsm_lock_word *lock);  /*【新規の使用禁止】*/
int hvr_dsm_r_lock_spin_no_base_lock(struct hvr_dsm_lock_word *lock);  /*【新規の使用禁止】*//*P1021462*/
int hvr_dsm_r_unlock(struct hvr_dsm_lock_word *lock);
int hvr_dsm_w_lock_local(struct hvr_dsm_lock_word *lock, int expired_time, unsigned int in_reconnect);	/*P1021446*/
#define hvr_dsm_w_lock(lock, expired_time)	hvr_dsm_w_lock_local(lock, expired_time, 0)		/*P1021446*/
int hvr_dsm_wait_w_lock(struct hvr_dsm_lock_word *lock, int timeout, unsigned int lock_id); /*P1020785*/
int hvr_dsm_w_unlock(struct hvr_dsm_lock_word *lock);
int hvr_dsm_update(struct hvr_dsm_common *comm);
int hvr_reconnect_dsm_recovery(struct hvr_clu_reconnect_arg *karg);	/*P1021203*/
int hvr_reconnect_recovery_dsm_rdev_entry(int rdev_id);			/*P1021203*/
int hvr_setalias_update_ndev_reg(struct hvr_dsm_cluster_entry *cluster_entry);	/*P1021245*/
#endif //_HVR_DSM_H
