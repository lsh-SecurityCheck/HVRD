/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/* P1010122 add file */

#ifndef _HVR_HAB_H
#define _HVR_HAB_H

#include <hvr_macros.h>


/* ユーザ/カーネル共通の宣言部 */
#define HVR_HAB_MAXCGPNUM		1024
	/* 制御グループの個数 */

#define HVR_HAB_CGPSTATBUF_SIZE	(HVR_HAB_MAXCGPNUM * sizeof("0000,st=XX,rwto=0000000000,dito=0000000000,cancel=y\n") + HVR_MAX_RPL_DEV * 15)
	/* 制御グループの状態一覧を取得するバッファのサイズ
	 * ={制御グループ数}*{パラメタの文字数}+
	 * {デバイス数}*{デバイス名のサイズ}
	 */
#define HVR_HAB_CGPSTATBUF_DEVNMOFF	(sizeof("0000,st=XX,rwto=0000000000,dito=0000000000,cancel=y") - 1)
	/* 制御グループの状態一覧の最大長。最後の-1は終端文字('\0')の分を
	 * 差し引いている。
	 */

#define HVR_HAB_CGPSTATBUF_DEVNMSZ	(HVR_MAX_RPL_DEV * 15)

#define HVR_HAB_IFDEVICENAME		"/dev/hsdlctl"
	/* HA Boosterのコマンド部とカーネル部のインタフェースとなる
	 * /dev/デバイスファイル
	 */
//#if HSDRVL_RHEL_VR >= HSDRVL_RHEL8_1
#define HVR_HAB_IFDEVICENAME_FOR_LOOKUP	"/dev"
	/* HA Boosterのコマンド部とカーネル部のインタフェースとなる
	 * /dev/デバイスファイル の親ディレクトリ
	 */
//#else
//#define HSDRVL_HAB_IFDEVICENAME_FOR_LOOKUP	HSDRVL_HAB_IFDEVICENAME
//#endif

#define HVR_HAB_RWTO_DEFAULT		250000
	/* rw化処理のタイムアウト時間のデフォルト値 */
#define HVR_HAB_RWTO_MAX		1200000
	/* rw化処理のタイムアウト時間の最大値 */
#define HVR_HAB_DITO_DEFAULT		10000
	/* disable化処理のタイムアウト時間のデフォルト値 */
#define HVR_HAB_DITO_MAX		1200000
	/* disable化処理のタイムアウト時間の最大値 */
#define HVR_HAB_RESET_WAIT_TO_HZ	(HVR_MSEC_TO_HZ(3000))
	/* NVMe Controller Resetの発行待ちおよび完了待ちの
	 * completionの待機時間(jiffies) */


#define HVR_HAB_NOUSE_IOCANCEL		0x00000000
#define HVR_HAB_USE_IOCANCEL		0x00000001
	/* I/O強制終了処理の使用可否を表すフラグ */

#ifdef __KERNEL__
/* カーネル部分固有の宣言部 */

#include <linux/cdev.h>
//#include <hsd_debug_lock.h>

typedef struct path			hvr_path;

#define HVR_INODE_LOCK(x)		inode_lock((x)->d_inode)
#define HVR_INODE_UNLOCK(x)		inode_unlock((x)->d_inode)
#define HVR_C_dentry(x)			x.dentry
#define HVR_PATH_LOOKUP(name, flag, path)	\
			kern_path((name), (flag), (path))
#define HVR_C_path_release(x) path_put(x)

#define HVR_HAB_CGPCNTLARRAY_EYECATCH	"hvr_cgpcntl_array"
#define HVR_HAB_CTLDEVNAME		"hsdlctl"

#define HVR_HAB_OP_REGDEV		1
#define HVR_HAB_OP_UNREGDEV		2
#define HVR_HAB_OP_CHDEV		3
#define HVR_HAB_OP_SETCGP		4

#define HVR_HAB_MSEC2HZ(msec)		((msec) * HZ / 1000)

/* 個々の制御グループを管理する構造体 */
struct hvr_cgpcntl {
	struct mutex cgpcntl_mutex;	/* 制御グループ操作用のmutex */	/*P1021013*/
//#ifdef HSDRVL_DEBUG_LOCK
//	struct hsdrvl_debug_lock_struct	cgpcntl_lock_debug;
//					/* ロックデバッグ用の領域。
//					 * cgpcntl_lockの直後に存在する
//					 * 必要がある。
//					 */
//#endif /* HSDRVL_DEBUG_LOCK */
	int acc_status;			/* 制御グループのアクセス制御状態 */
	unsigned char use_io_cancel_flag;/* disable状態に設定する場合に
					  * I/O強制終了処理を実行するか
					  * 否かを示すフラグ
					  */
	int disable_timeout;		/* disable状態に設定する場合のI/O
					 * 遮断処理のタイムアウト時間
					 */
	int rw_timeout;			/* rw化状態に設定する場合のonline
					 * 処理のタイムアウト時間
					 */
	struct list_head cgp_head;	/* 同一cgpidに属するhvr_rpl_device
					 * 構造体のチェイン(hvr_rpl_device
					 * 構造体cgp_listメンバでチェイン)
					 */
	struct list_head cgp_wait_head;	/* 制御グループのdisable化やonline
					 * 化時に処理未完了hvr_rpl_device
					 * 構造体のチェイン(hvr_rpl_device
					 * 構造体cgp_wait_listメンバでチェイン
					 */
	unsigned char cgpcntl_waiting_flag;
					/* HA Boosterのウェイト有無(Wake
					 * upの要否)。hvr_habchdev()関数で
					 * rw化やdisable化の完了をウェイト
					 * して待つ場合に設定する。
					 */
	struct completion cgpcntl_wait;	/* HA Boosterが制御グループの操作の
					 * 完了をウェイトするためのcompletion
					 * 構造体
					 */
	int acc_changed_rc;		/* アクセス制御状態の変更結果。
					 * hvr_habcgpcntl_tasklet()で本
					 * フィールドに設定し、待っている
					 * HA Boosterをウェイクアップする。
					 */
	struct timer_list cgpcntl_timer;/* disable処理やonline処理でタイム
					 * アウト監視を行うためのタイマー
					 * リスト
					 */
	struct work_struct cgpcntl_work;
					/* 制御グループのdisable処理や
					 * online処理の完了判定を行う
					 * ワーク
					 */
	int cgpcntl_inprg_accchg;	/* アクセス制御状態変更中を示すフラグ */
	atomic_t timeout_occurred;	/* タイマータイムアウト発生フラグ */	/*P1021013*/
	atomic_t can_log_accctl_io_error_disable;
					/* disableの時、ACCCTL_IO_ERRORの
					 * RASLOGの出力可否を表すフラグ
					 */
	atomic_t can_log_accctl_io_error_ro;
					/* roの時、ACCCTL_IO_ERRORの
					 * RASLOGの出力可否を表すフラグ
					 */
};

/* HA Boosterの制御グループの管理テーブルを一括管理する構造体 */
struct hvr_cgpcntl_array {
	char			eyecatch[32];	/* アイキャッチ */
	dev_t			chrdevno;	/* /dev/hsdlctlのデバイス番号 */
	struct cdev		chrcdev;	/* /dev/hsdlctlをカーネル内で
						 * キャラクタデバイスとして
						 * 管理するためのcdev構造体
						 */
	struct hvr_cgpcntl	hcgp[HVR_HAB_MAXCGPNUM];
						/* 制御グループ管理テーブル
						 * エントリ
						 */
};

/* HA Boosterに対するコマンドを構文解析した結果を格納する構造体 */
struct hvr_hsdlctl_cmdparam {
	char devname[HVR_MAX_DEVNAME];	/*! デバイス名 */
	int cgpid;			/*! 制御グループID */
	int status;			/*! アクセス制御状態 */
	int rw_timeout;			/*! rw化処理のタイムアウト時間 */
	int disable_timeout;		/*! disable化処理のタイムアウト時間 */
	int use_io_cancel;		/*! I/O強制終了処理の使用可否 */
	int nw_check_skip;		/*! rw_s要求時
					 *  実行系でのNWチェックをスキップする
					 */		/*P1021397*/
};

#else /* __KERNEL__ */
/* ユーザ部分固有の宣言部 */

//#include <fcntl.h>
//#include <unistd.h>
//#include <sys/types.h>
//#include <sys/stat.h>
//#include <syslog.h>
//#include <hsyslog.h>
//
//#define HSDRVL_HAB_MSGCATALOG		"habooster.mo"
//	/* メッセージカタログファイル名 */
//
//#define HSDRVL_HAB_MAX_DEVNAMLEN	64
//	/* デバイス名を格納するバッファのサイズ */
//
//#define HSDRVL_HAB_LOGMSGLEN		800
//	/* 拡張syslogに出力するバッファのサイズ */
//
//#define HSDRVL_HAB_CMDMAXLEN		80
//	/* /dev/hsdlctlに書き込むコマンド文字列の最大長 */
//
//#define HSDRVL_HAB_REGDEV_IDENT	"habregdev"
//#define HSDRVL_HAB_UNREGDEV_IDENT	"habunregdev"
//#define HSDRVL_HAB_CHDEV_IDENT	"habchdev"
//#define HSDRVL_HAB_LSDEV_IDENT	"hablsdev"
//#define HSDRVL_HAB_SETCGP_IDENT	"habsetcgp"
//#define HSDRVL_HAB_LSCGP_IDENT	"hablscgp"
//	/* 拡張syslog出力時のident */
//
//#define HSDRVL_HAB_HSYSLOG_PRI	LOG_USER | LOG_ERR
//	/* 拡張syslog出力時のログの優先度 */
//
//#define HSDRVL_HAB_UNREGDEV_OPTG	0x00000001
//#define HSDRVL_HAB_UNREGDEV_OPTERROR	0x80000000
//	/* habunregdevコマンドのオプション判別用フラグ */
//
/* 構造体宣言 */
//struct hsdrvl_hab_devaccctl {
//	int cgpid;
//	int status;
//	int rw_to;
//	int disable_to;
//	int use_io_cancel;
//};

/* プロトタイプ宣言 */
//extern int hsd_hab_getdevaccctl(const char*, struct hsdrvl_hab_devaccctl*);
//extern int hsd_hab_cmd_put_cmdline(int argc, char *argv[],
//	nl_catd hsd_cd);

/* 65バイト以上の長いデバイス名を64バイト(終端文字を含む)に
 * 切り詰めるインライン関数
 */
/*static inline void hsd_hab_truncdevname(char *dest, char *src) \
{ \
	int strl; \
\
	strl = strlen(src); \
	if (strl <= HSDRVL_HAB_MAX_DEVNAMLEN) { \
		strncpy(dest, src, strl); \
	} else { \
		snprintf(dest, HSDRVL_HAB_MAX_DEVNAMLEN, "%.30s...%s", \
		    src, src + strl - 30); \
	} \
}
*/
#endif /* __KERNEL__ */

#endif /* _HVR_HAB_H */
