/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#ifndef _HVR_CMD_COMMON_H
#define _HVR_CMD_COMMON_H

#include <nl_types.h>
#include <stdarg.h>
#include "hvr_macros.h"
#include "hvr_nvme.h"
#include "hvr_ioctl.h"				/*P1010506*/
#include "hvr_clu_param.h"			/*P1010525*/

#ifdef __KERNEL__
#include <asm/bug.h>
void dummy(void) {
	BUILD_BUG_ON_MSG(1, "Do not include hvr_ioctl_kern.h from kernel!");
}
#endif

#define HVR_CATALOG  "hvrdl.mo"			/*P1010118*/
        /* メッセージカタログファイル名 */

/*! *********************************************************************/
/*! *** 内部エラーメッセージに出力する  *********************************/
/*! *** モジュールid の定義   *******************************************/
/*! *********************************************************************/
/*! ** モジュールidの形式 **						*/
/*! mmffnnnn  mm : 制御, ff : ファイルid, nnnn行番号			*/
/*!                行番号は__LINE__で求める				*/
/*!									*/
/*! 各モジュールの先頭では下記のように使用する。			*/
/*! #define hvr_fileid  HVR_FILEID_REPLI_MAIN				*/
/*!									*/
/*! char buff[32];							*/
/*! snprintf(buff,sizeof(buff),"%08d,%d",				*/
/*!             hvr_fileid + __LINE__,					*/
/*!             errno);							*/
/*!									*/

/*! mm=01 : コマンド共通のファイルid */
#define HVR_FILEID_CMD_COMMON   1010000    /* hvr_cmd_common.c	*/
#define HVR_FILEID_CMD_NVME_COMMON 1020000 /* hvr_nvme_common.c	*//*P1010119*/

/*! mm=02 : hvrrepli コマンドのファイルid */
#define HVR_FILEID_REPLI_MAIN     2010000  /* hvrrepli.c		*/
#define HVR_FILEID_REPLI_COMMON   2020000  /* hvrrepli_common.c		*/
#define HVR_FILEID_REPLI_ENABLE   2030000  /* hvrrepli_enable.c		*/
#define HVR_FILEID_REPLI_DISABLE  2040000  /* hvrrepli_disable.c	*/
#define HVR_FILEID_REPLI_CREATE   2050000  /* hvrrepli_create.c		*/
#define HVR_FILEID_REPLI_DELETE   2060000  /* hvrrepli_delete.c		*/
#define HVR_FILEID_REPLI_ADD      2070000  /* hvrrepli_add.c		*/
#define HVR_FILEID_REPLI_REMOVE   2080000  /* hvrrepli_remove.c		*/
#define HVR_FILEID_REPLI_ONLINE   2090000  /* hvrrepli_online.c		*/
#define HVR_FILEID_REPLI_OFFLINE  2100000  /* hvrrepli_offline.c	*/
#define HVR_FILEID_REPLI_SYNC     2110000  /* hvrrepli_sync.c		*/
#define HVR_FILEID_REPLI_LIST     2120000  /* hvrrepli_list.c		*/
#define HVR_FILEID_REPLI_COMPARE  2130000  /* hvrrepli_compare.c	*/
#define HVR_FILEID_REPLI_CONFIG   2140000  /* hvrrepli_config.c		*/
#define HVR_FILEID_REPLI_UNCONFIG 2150000  /* hvrrepli_unconfig.c	*/
#define HVR_FILEID_REPLI_STALE    2160000  /* hvrrepli_stale.c		*/
#define HVR_FILEID_REPLI_CHANGE   2170000  /* hvrrepli_change.c		*/

/*! mm=03 : hvrcluster コマンドのファイルid */
#define HVR_FILEID_CLU_MAIN       3010000  /* hvrcluster.c              */
#define HVR_FILEID_CLU_ACTIVATE   3020000  /* hvrcluster_activate.c     */
#define HVR_FILEID_CLU_DEACTIVATE 3030000  /* hvrcluster_deactivate.c   */
#define HVR_FILEID_CLU_STATUS     3040000  /* hvrcluster_status.c       */
#define HVR_FILEID_CLU_LIST       3050000  /* hvrcluster_list.c         *//*P1010118*/
#define HVR_FILEID_CLU_RECONNECT  3060000  /* hvrcluster_reconnect.c    *//*P1021203*/

/*! mm=04 : hvrvol コマンドのファイルid */                                /*P1010119*/
#define HVR_FILEID_VOL_MAIN       4010000  /* hvrvol.c                  *//*P1010119*/
#define HVR_FILEID_VOL_SETALIAS   4020000  /* hvrvol_setalias.c         *//*P1010119*/
#define HVR_FILEID_VOL_LSALIAS    4030000  /* hvrvol_lsalias.c          *//*P1010119*/

/*P1010118 begin */
/*! mm=05 : hvrdevctl コマンドのファイルid */
#define HVR_FILEID_DEVCTL_MAIN    5010000  /* hvrdevctl.c               */
#define HVR_FILEID_DEVCTL_BLK     5020000  /* hvrdevctl_blockade.c      */
#define HVR_FILEID_DEVCTL_UNBLK   5030000  /* hvrdevctl_unblockade.c    */
#define HVR_FILEID_DEVCTL_LIST    5040000  /* hvrdevctl_list.c          */

/*! mm=06 : hvrperf コマンドのファイルid */
#define HVR_FILEID_PERF           6010000  /* hvrperf.c                 */
/*P1010118 end */
/*! mm=07 : hvrlsdev コマンドのファイルid */                              /*P1010119*/
#define HVR_FILEID_LSDEV          7010000  /* hvrlsdev.c		*//*P1010119*/

/*! mm=07 : hvrsetparam コマンドのファイルid *//*P1010125*/
#define HVR_FILEID_SETPARAM       7010000  /* hvrsetparam.c             *//*P1010125*/

/*# ****************************************************************************
	変数宣言
*******************************************************************************/
/* ファイルパス */
/* hvrrepliコマンド排他用ファイルパス */
#define HVRL_REPLIFILE	"/opt/hitachi/drivers/hvrd/sbin/hvrrepli"

/* hvrvolコマンド排他用ファイルパス */				/*P1010119*/
#define HVR_VOLFILE	"/opt/hitachi/drivers/hvrd/sbin/hvrvol"	/*P1010119*/

/* hvrclusterコマンド排他用ファイルパス */
#define HVR_CLUSTERFILE		"/opt/hitachi/drivers/hvrd/sbin/hvrcluster"

/* hvrlsdevコマンド排他用ファイルパス */			 /*P1010119*/
#define HVR_LSDEVFILE  "/opt/hitachi/drivers/hvrd/sbin/hvrlsdev" /*P1010119*/

/* ボリュームエイリアス定義ファイルへのファイルパス */
#define HVR_VOLCONFFILE		"/etc/hvrvol.conf"

/* ホスト定義ファイルへのファイルパス */
#define HVR_HOSTSCONFFILE	"/etc/hvrhosts.conf"

/* hvr_cmd_msg,hvr_cmd_vmsg メッセージ出力用変数 */
#define HVR_CMD_MSG_PUT_STDOUT		1
	/* メッセージ出力先:stdout */
#define HVR_CMD_MSG_PUT_STDERR		2
	/* メッセージ出力先:stderr */
#define HVR_CMD_MSG_PUT_NONE		-1
	/* メッセージ出力なし */

/* hvr_cmd_msg,hvr_cmd_vmsg syslog出力用変数 */
#define HVR_CMD_MSG_SYSLOG_PUT_YES	1
	/* syslog出力あり */
#define HVR_CMD_MSG_SYSLOG_PUT_NO	0
	/* syslog出力なし */

/* hvr_cmd_msg,hvr_cmd_vmsg syslog_retry数変数 */
#define HVR_CMD_MSG_SYSLOG_RETRY_CNT	3
	/* syslogリトライ回数 */

/* hvr_cmd_vmsg syslog処理内sleep用変数 */
#define HVR_CMD_MSG_SLEEP_TIME		1
	/* sleep指定値(標準値1秒) */

/*P1020835 begin*/
/* syncオペレーションのioctl(TYPE_SYNC_CONT)のリトライ回数 */
#define HVR_CMD_SYNC_CONT_RETRY_CNT	3
/* syncオペレーションのioctl(TYPE_SYNC_CONT)リトライのインターバル */
#define HVR_CMD_SYNC_CONT_INTERVAL_TIME	1
/*P1020835 end*/

/* hvrsetparam、hvrlsparamコマンドの-dオプションで指定された
 * 文字列がdriverであるかを判定する際に使用する文字列
 */
#define	HVR_CMD_STR_DRIVER		"driver"

/* バッファー長 */
#define HVR_CMD_BUL_LEN			2048

/* エラーメッセージ用バッファサイズ */
#define HVR_CMD_ERRSTRBUFSZ		501

/* hvrrepli.cのmain()のoperation_list.operation_noの変数 */
#define HVR_REPLI_OPE_ENABLE		0
#define HVR_REPLI_OPE_DISABLE		1
#define HVR_REPLI_OPE_CREATE		2
#define HVR_REPLI_OPE_DELETE		3
#define HVR_REPLI_OPE_ADD		4
#define HVR_REPLI_OPE_REMOVE		5
#define HVR_REPLI_OPE_ONLINE		6
#define HVR_REPLI_OPE_OFFLINE		7
#define HVR_REPLI_OPE_SYNC		8
#define HVR_REPLI_OPE_LIST		9
#define HVR_REPLI_OPE_COMPARE		10
#define HVR_REPLI_OPE_CONFIG		11
#define HVR_REPLI_OPE_UNCONFIG		12
#define HVR_REPLI_OPE_STALE		13
#define HVR_REPLI_OPE_CHANGE		14

/* hvrcluster.cのmain()のoperation_list.operation_noの変数 */
#define HVR_CLU_OPE_ACTIVATE		0
#define HVR_CLU_OPE_DEACTIVATE		1
#define HVR_CLU_OPE_LIST		2	/*P1010118*/
#define HVR_CLU_OPE_STATUS		3	/*P1010118*/
#define HVR_CLU_OPE_RECONNECT		4	/*P1021203*/

/*P1010118 begin */
/* hvrdevctl.cのmain()のoperation_list.operation_noの変数 */
#define HVR_DEVCTL_OPE_BLK		0
#define HVR_DEVCTL_OPE_UNBLK		1
#define HVR_DEVCTL_OPE_LIST		2
/*P1010118 end */

/* hvrvol.cのmain()のoperation_list.operation_noの変数 */	/*P1010119*/
#define HVR_VOL_OPE_SETALIAS		0			/*P1010119*/
#define HVR_VOL_OPE_LSALIAS		1			/*P1010119*/

#define PREFIX_STR "hvr"
/* レプリケーション用擬似デバイスの接頭辞 */

#define PREFIX_LEN 3
/* レプリケーション用擬似デバイスの接頭辞の長さ */

#define ROOT_UID	0

/*P1010118 begin */
/* hvrcluster -o statusで使用するマクロ定数 */
#define CLUSTATUS_SIZE  12
#define CONNECT_SIZE    14
/*
 * hvrcluster -o statusオペレーション用マクロ
 * -Hが指定された際に1行目に表示される文字列
 */
#define H_CLU_STATUS		"cluster_status"
#define H_HOST_FROM		"host_from"
#define H_HOST_TO		"host_to"
#define H_CONNECTION		"connection"

#define HVR_STR_DISCONNECTED	"Disconnected"
#define HVR_STR_CONNECTING	"Connecting"
#define HVR_STR_STOP		"Stop"
#define HVR_STR_READY		"Ready"
#define HVR_STR_READY_E		"Ready(E)"
#define HVR_STR_READY_S		"Ready(S)"		/*P1021411*/
#define HVR_STR_ERROR		"Error"
#define HVR_STR_UNKNOWN		"Unknown"

/*
 * hvrcluster -o listオペレーション用マクロ
 * -Hが指定された際に1行目に表示される文字列
 */
#define HVR_STR_CLUSTER		"cluster"
#define HVR_STR_OPTIONS		"options"
#define HVR_MAX_PORT_NUM_LEN	5
#define H_HOST_NAME		"name"
#define H_HA_MON_NAME		"ha_mon_name"
#define H_IP_ADDR		"ip"
#define H_UDP_PORT		"udp_port"
#define H_TCP_SRCPORT		"tcp_srcport"
#define H_TCP_DSTPORT		"tcp_dstport"

/* hvrrepli -o listで使用するマクロ定数 */
#define STATUS_SIZE     9
#define ACT_SIZE        18
#define S_MAX_SIZE      STATUS_SIZE > ACT_SIZE ? STATUS_SIZE : ACT_SIZE

#define NA_SIZE		4	/* N/A表示時の文字列指定サイズ */
#define H_MAX_OPT_VALUE_LEN		7

/*P1010123 begin */
/* 同期、および比較の進捗で使用するマクロ定数 */
#define HVR_STR_DIFFERENCE		"difference"
#define HVR_VORBOSE_TILLE_LINE		"time       progress                    throughput"
#define HVR_REFRESH_PROGRESS_LINE	"                                                                                \r"

/* hvr_repli_cmd_print_progress_info()で改行要否を指定する際に使用するマクロ */
#define TYPE_INPROGRESS			0
#define TYPE_DONE			1
/*P1010123 end */

/*
 * listオペレーション用マクロ
 * -Hが指定された際に1行目に表示される文字列
 */
#define H_RPL_PDEV	"rpl_dev"
#define H_ACTIVITY	"activity"
#define H_RPL_ST	"rpl_status"
#define H_HOST		"host"
#define H_REAL_DEV	"real_dev"
#define H_REAL_DEV_ST	"real_dev_status"
#define H_GROUP_ID	"group_id"

#define HVR_STR_OFFLINE			"offline"
#define HVR_STR_ONLINE_PRIMARY		"online-primary"
#define HVR_STR_ONLINE_SECONDARY	"online-secondary"
#define HVR_STR_ONLINE_STANDBY		"online-standby"
#define HVR_STR_ONLINE_DISABLE		"online-disable"

#define HVR_STR_DISABLE			"disable"
#define HVR_STR_FREE			"free"
#define HVR_STR_SYNC			"sync"
#define HVR_STR_STALE			"stale"
#define HVR_STR_SYNCING			"syncing"

#define H_STR_HYPHEN			"-"
#define H_STR_COLON			":"
#define H_STR_ON			"on"
#define H_STR_OFF			"off"
#define H_STR_NA			"N/A"

/*P1010138 begin */
/* サポートしている動作制御オプション数 */
#define HVR_CONTROL_OPTION_NUM		1

/* listオペレーション用マクロ -Aが指定された際に使用するマクロ */
#define HVR_SENTENCE_DIFF_SYNC		"differential synchronization"
#define HVR_OPT_DIFF_SYNC		"diff_sync"

#define H_MAX_OPT_SENTENCE_LEN		32
#define H_MAX_OPT_VALUE_LEN		7
/*P1010138 end */

#define HVR_PUT_SPACE(arg1, arg2)					\
	for (arg1 = arg2; arg1 > 0; arg1--) {				\
		putchar(' ');						\
	}								\

#define HVR_CHECK_AND_STOP_VORBOSE(arg1, arg2)				\
	if ((arg1 & arg2) == arg2) {					\
		printf("\n");						\
	}								\

/*
 * hvrrepliコマンドlistオペレーション、
 * hvrclusterコマンドstatsuオペレーション用マクロ
 * オプション指定をマスクで管理する
 */
#define LL_MASK 0x01    /* -Lオプション判定 */
#define LM_MASK 0x02    /* -Mオプション判定 */
#define LR_MASK 0x04    /* -Rオプション判定 */
#define L_MASK  0x08    /* -lオプション判定 */
#define R_MASK  0x10    /* -rオプション判定 */
#define LH_MASK 0x20    /* -Hオプション判定 */
#define S_MASK  0x40    /* -sオプション判定 */
#define A_MASK  0x80    /* -aオプション判定 */
#define LA_MASK 0x100   /* -Aオプション判定 */
#define U_MASK  0x200   /* -uオプション判定 */
#define V_MASK  0x400   /* -vオプション判定 */
#define C_MASK	0x800	/* -cオプション判定 */
#define H_MASK	0x1000	/* -hオプション判定 */
#define B_MASK	0x2000	/* -bオプション判定 */
#define D_MASK	0x4000	/* -dオプション判定 */	/*P1020316*/
#define F_MASK	0x8000	/* -fオプション判定 */	/*P1020316*/
#define P_MASK	0x10000	/* -pオプション判定 */	/*P1020316*/
#define Y_MASK	0x20000	/* -yオプション判定 */	/*P1020316*/
#define M_MASK	0x40000	/* -mオプション判定 */	/*P1021243*/
/*P1010118 end */

/*
 * 実行可否を問うダイアログ関連
 */
#define HVR_REPLI_INPUTBUFSZ		10	/* ダイアログ応答用バッファの
						 * サイズ
						 */

/* コマンド名 */
#define CMD_NAME_HVRREPLI	"hvrrepli"	/* コマンド名:hvrrepli */
#define CMD_NAME_HVRCLUSTER	"hvrcluster"	/* コマンド名:hvrcluster */
#define CMD_NAME_HVRLSDEV	"hvrlsdev"	/* コマンド名:hvrlsdev *//*P1010119*/
#define CMD_NAME_HVRDEVCTL	"hvrdevctl"	/* コマンド名:hvrdevctl *//*P1010118*/
#define CMD_NAME_HVRVOL		"hvrvol"	/* コマンド名:hvrvol *//*P1010119*/
#define CMD_NAME_HVRSETPARAM	"hvrsetparam"	/* コマンド名:hvrsetparam *//*P1021203*/

#define HVR_CLU_PARAM_CLUSTER_ACT_TIMEOUT	"cluster_activate_timeout"
				/* cluster_activate_timeoutパラメーター */
#define HVR_CLU_PARAM_CLUSTER_DEACT_TIMEOUT	"cluster_deactivate_timeout"
				/* cluster_deactivate_timeoutパラメーター */
#define HVR_CLU_PARAM_CLUSTER_RECONNECT_TIMEOUT	"cluster_reconnect_timeout"     /*P1021253*/
				/* cluster_reconnect_timeoutパラメーター */
#define HVR_CLU_PARAM_HAB_ONLINE_TCP_TIMEOUT	"hab_online_tcp_timeout"	/*P1021083*/
				/* hab_online_tcp_timeoutパラメーター */	/*P1021083*/
#define HVR_CLU_PARAM_HVR_MAX_ASYNC_COPY_IOS	"hvr_max_async_copy_ios"	/*P1021210*/
				/* hvr_max_async_copy_iosパラメーター *//*P1021210*/
#define HVR_CLU_PARAM_IP	"ip"		/* ipパラメーター */
/*P1010118 begin */
#define HVR_CLU_PARAM_HA_MON_NAME "ha_mon_name"	   /* ha_mon_nameパラメーター */
#define HVR_CLU_PARAM_UDP_PORT    "udp_port"	   /* udp_portパラメーター *//*P1010121*/
#define HVR_CLU_PARAM_TCP_SRCPORT "tcp_srcport"    /* tcp_srcportパラメーター *//*P1010121*/
#define HVR_CLU_PARAM_TCP_DSTPORT "tcp_dstport"	   /* tcp_dstportパラメーター *//*P1010121*/

/* hvrcluster_activate.cで使用するparam_list.param_noの変数 */
#define HVR_CLU_PARAM_NO_CLUSTER_ACT_TIMEOUT	0
#define HVR_CLU_PARAM_NO_CLUSTER_DEACT_TIMEOUT	1
#define HVR_CLU_PARAM_NO_IP			2
#define HVR_CLU_PARAM_NO_UDP_PORT		3	/*P1010121*/
#define HVR_CLU_PARAM_NO_TCP_SRCPORT		4	/*P1010121*/
#define HVR_CLU_PARAM_NO_TCP_DSTPORT		5	/*P1010121*/
#define HVR_CLU_PARAM_NO_HA_MON_NAME		6	/*P1010121*/
#define HVR_CLU_PARAM_NO_HAB_ONLINE_TCP_TIMEOUT	7	/*P1021083*/
#define HVR_CLU_PARAM_NO_CLUSTER_RECONNECT_TIMEOUT	8	    /*P1021253*/
#define HVR_CLU_PARAM_NO_HVR_MAX_ASYNC_COPY_IOS	9	/*P1021210*/

/* ホスト定義ファイルに設定するパラメータ設定対象の種別 */
#define HVR_KIND_CLUSTER	1
#define HVR_KIND_HOST		2

/* 構文解析時のパラメータ値格納領域長 */
#define HVR_PARAMVAL_STR_LEN		2048
/* 構文解析時のパラメータ対象先格納領域長(ホスト名、または擬似デバイス名) */
#define HVR_PARAM_MAX_TARGET		36
/* パラメータ名の最大長 */
#define HVR_PARAM_MAX_NAME		32
/* 構文解析時の最大トークン数 */
#define HVR_TOKEN_NUM			20
/* 構文解析時のトークン長 */
#define HVR_TOKEN_LEN			32

/* トークン組み合わせ種別 */
#define HVR_PARAM_COMMENT_SENTENCE		1
#define HVR_PARAM_INT_VALUE_FOR_DRIVER		2
#define HVR_PARAM_DEC_VALUE_FOR_DRIVER		3
#define HVR_PARAM_INT_VALUE_FOR_DEVICE		4
#define HVR_PARAM_DEC_VALUE_FOR_DEVICE		5
#define HVR_PARAM_MINUS_INT_VALUE_FOR_DEVICE	6
#define HVR_PARAM_MINUS_INT_VALUE_FOR_DRIVER	7
#define HVR_PARAM_STR_VALUE_FOR_DRIVER		8
#define HVR_PARAM_INT_VALUE_FOR_HOST		9
#define HVR_PARAM_STR_VALUE_FOR_HOST		10
#define HVR_PARAM_STR_IPADDR_FOR_HOST		11

/* 構文解析時のトークン種別 */
#define HVR_TOKEN_EMPTY			0x00
#define HVR_TOKEN_DECIMAL		0x01
#define HVR_TOKEN_ALPHDEC		0x02
#define HVR_TOKEN_COLON			0x04
#define HVR_TOKEN_SLASH			0x08
#define HVR_TOKEN_PERIOD		0x10
#define HVR_TOKEN_MINUS			0x20
#define HVR_TOKEN_STRING		0x40

/* hvr_cmd_parse_paramのtypeに指定する呼び出し元種別 */
#define HVR_PARSE_TYPE_ACTIVATE		1
#define HVR_PARSE_TYPE_SETPARAM		2

struct hvr_param_token {
	char token[HVR_TOKEN_LEN];
	int  flag;
};

/* hvrdevctl_list.c */
#define HVR_DEVSTATUS_BLOCKADE		"blockade"
#define HVR_DEVSTATUS_UNBLOCKADE	"unblockade"
#define HVR_DEVSTATUS_LEN		11

#define H_DEVICE_NAME			"device-name"
#define H_DEVCTL_ST			"status"

/* hvrperf.c */
#define H_PERF_IOB	"I/O Block Size"
#define H_PERF_IOPS	"IOPS"
#define H_PERF_RESP	"Response(msec)"
#define H_PERF_READ	"Read"
#define H_PERF_WRITE	"Write"
#define H_PERF_AVG	"avg"
#define H_PERF_MAX	"max"
#define H_PERF_MIN	"min"

/*P1010118 end */
/*P1010119 begin */
/* hvrvol_lsalias.c、hvrlsdev.cで使用するヘッダー文字列 */
#define H_VOL_MODEL	"# model"
#define H_VOL_VOLUME_ID	"volume_id"
#define H_VOL_PARTITION	"partition"
#define H_VOL_ALIAS	"alias"
/*P1010119 end */

/*P1010123 begin */
/* syncオペレーション、-kオプション指定時のaddオペレーション、
 * compareオペレーション(いずれも-hオプション、-bオプション)で指定可能な
 * スループットの上限値の範囲を示すマクロ定数。
 * hsd_check_throughput()関数で用いられる。
 */
#define	HVR_MAX_HIGH_THROUGHPUT		10485760
	/* 指定可能なスループットの最大値(KB/sec) */
#define	HVR_MIN_HIGH_THROUGHPUT		102
	/* 指定可能なスループットの最小値(KB/sec) */

#define	HVR_MAX_BUSY_THROUGHPUT		10485760
	/* block層からのIOがあるときに指定可能なスループットの最大値(KB/sec) */
#define	HVR_MIN_BUSY_THROUGHPUT		0
	/* block層からのIOがあるときに指定可能なスループットの最小値(KB/sec) */

/* -hオプションと-bオプションを指定しなかった場合に、
 * sync_main()関数、add_main()関数、compare_main()関数の引数に指定する
 * マクロ定数。
 * hvr_mirror_sync_main()関数、hvr_mirror_compare_main()関数で用いられる。
 */
#define HVR_OMITTED_THROUGHPUT		-1
	/* スループットを指定しなかった場合のマクロ定数 */
/*P1010123 end */

/*P1010506 begin*/
/* hvr_validate_alias_consistency()の失敗理由定数 */
/* エイリアス名が重複している*/
#define HVR_RC_ALIAS_NAME_CONFLICT	1
/* model, serial, volume_idの組み合わせが重複している*/
#define HVR_RC_ALIAS_VOLUME_CONFLICT	2
/* 同じデバイスをパーティションとボリューム全体で登録しようとしている */
#define HVR_RC_ALIAS_INVAL_PART_CONBO	3
/*P1010506 end*/
/*P1010478 begin*/
/* 1ボリュームあたりの最大パーティション数を超過した */
#define HVR_RC_ALIAS_NUMPART_EXCEEDED	4
/*P1010478 end*/

/*P1021203 begin*/
#define HVR_ONLINE_BUSY_RETRY_MAX      10	/* 既にonline試行中の場合のリトライ回数 */ /*P1020862*/
#define HVR_ONLINE_BUSY_RETRY_INTERVAL 1	/* リトライのインターバル[秒]*/ /*P1020862*/
/*P1021203 end*/

/*# ****************************************************************************
	構造体宣言
*******************************************************************************/
/*! コマンドmain処理用構造体 */
struct hvr_cmd_operation {
	char	*op1;		/* -oで指定する文字列 */
	char	*op2;		/* 省略形 */
	int	operation_no;	/* オペレーション識別用 */
};

/*P1010118 begin */
/*! hvrclusterコマンドパラメータ管理構造体 */
struct hvr_clu_param_list {
	char	*name;		/* パラメータ名 */
	int	param_no;	/* パラメータ識別用 */
	int	kind;		/* パラメータ対象判別用 */
};

/* クタスタの状態を格納する構造体(hvrcluster -o status用) */
struct hvr_clu_status_list {
	char clu_status[CLUSTATUS_SIZE];
	char host_from[HVR_MAX_HOSTS][HVR_MAX_HOSTNAME + 1];
	char host_to[HVR_MAX_HOSTS][HVR_MAX_HOSTNAME + 1];
	char host_connect[HVR_MAX_HOSTS][CONNECT_SIZE];
	struct hvr_clu_status_list *next;
};
typedef struct hvr_clu_status_list clu_status_t;

/* hvrcluster -o status
 * 表示する情報の最大長を保存する
 */
typedef struct hvr_clu_st_max_len {
	int clu_status;		/* cluster_statusの最大文字列長 */
	int host_from;		/* 接続元ホスト名の最大文字列長 */
	int host_to;		/* 接続先ホスト名の最大文字列長 */
} stmax_len_t;

/* クラスタの状態を格納する構造体(hvrcluster -o list用) */
struct hvr_clu_conf_list {
	char host_name[HVR_MAX_HOSTNAME + 1];
	char ha_mon_name[HVR_MAX_HA_MON_NAME + 1];
	char ip_addr[HVR_MAX_IPADDR + 1];
	char udp_port[HVR_MAX_PORT_NUM_LEN + 1];	/*P1010121*/
	char tcp_srcport[HVR_MAX_PORT_NUM_LEN + 1];	/*P1010121*/
	char tcp_dstport[HVR_MAX_PORT_NUM_LEN + 1];	/*P1010121*/
	struct hvr_clu_conf_list *next;
};
typedef struct hvr_clu_conf_list clu_conf_t;

/* hvrcluster -o list
 * 表示する情報の最大長を保存する
 */
typedef struct hvr_clu_conf_max_len {
	int host_name;
	int ha_mon_name;
	int ip_addr;
	int udp_port;					/*P1010121*/
	int tcp_srcport;				/*P1010121*/
	int tcp_dstport;				/*P1020690*/
} cfmax_len_t;

/* 擬似デバイスを構成するVOLの情報を格納する構造体 */
struct hvr_rpl_dev_info {
	char host_name[HVR_MAX_HOSTNAME + 1];
	char activity[ACT_SIZE];
	char real_dev[HVR_MAX_ALIASNAME + 1];
	char real_status[STATUS_SIZE];
	int  group_id;
};

/* 擬似デバイスの情報取得用構造体 */
struct hvr_repli_pdev_list {
	char rpl_dev[HVR_MAX_REPLI_DEVICENAME + 1];
	char real_dev_key[HVR_MAX_ALIASNAME + 1];
	char host_name[HVR_MAX_HOSTNAME + 1];
	char activity[ACT_SIZE];
	char rpl_status[STATUS_SIZE];
	char real_dev[HVR_MAX_ALIASNAME + 1];
	char real_status[STATUS_SIZE];
	struct hvr_rpl_dev_info dev_info[HVR_MAX_HOSTS];
	int vol_index;
	unsigned long long capacity;
	int diff_size_valid;
	unsigned long long diff_size;
	char diff_sync[H_MAX_OPT_VALUE_LEN];
	char diff_thold[H_MAX_OPT_VALUE_LEN];
	char self_recv[H_MAX_OPT_VALUE_LEN];
	char self_recv_sz[H_MAX_OPT_VALUE_LEN];
	char auto_online[H_MAX_OPT_VALUE_LEN];
	char cfg_on_replica[H_MAX_OPT_VALUE_LEN];
	unsigned long long rpl_mng_offset;
	int part_number;
	struct hvr_repli_pdev_list *next;
	int vol_num;

};
typedef struct hvr_repli_pdev_list rpl_pdev_t;

/*
 * listオペレーション用
 * 表示する情報の最大長を保存する
 */
typedef struct hvr_repli_rmax_len {
	int real_dev;		/* エイリアス名の最大文字列長 */
	int host;		/* hostの最大文字列長 */
	int rpl_dev;		/* ボリュームが属する擬似デバイスの最大文字列長 */
} rmax_len_t;

typedef struct hvr_repli_pmax_len {
	int rpl_dev;		/* 擬似デバイス名の最大文字列長 */
	int activity;		/* 擬似デバイスのactivityの最大文字列長 */
	int rpl_status;		/* 擬似デバイスのstatusの最大文字列長 */
	int host;		/* 擬似デバイスのhostの最大文字列長 */
	int real_dev;		/* 擬似デバイスを構成するLUの最大文字列長 */
	int real_status;	/* 擬似デバイスを構成するLUのreal_dev_statusの最大文字列長 */
	int group_id;		/* group idの最大表示領域 */
} pmax_len_t;

/* 擬似デバイスの閉塞情報格納用構造体 */
struct hvr_devctl_rdev_list {
	char rpl_name[HVR_MAX_REPLI_DEVICENAME + 1];
	char blockade[HVR_DEVSTATUS_LEN + 1];
	struct hvr_devctl_rdev_list *next;
};
typedef struct hvr_devctl_rdev_list devctl_list_t;

typedef struct hvr_devctl_rmax_len {
	int rpl_name;
} devctl_maxlen_t;

/*P1010118 end */
/*P1010119 begin */
/* ボリューム情報情報格納用構造体(hvrlsdev、hvrvol -o lsaliasで使用) */
struct hvr_volume_list {
	char model[HVR_MAX_MODELNANE];		/* ボリュームのモデル */
	char volume_id[HVR_MAX_VOLUME_ID + 1];	/* ボリュームID *//*P1010522*/
	char partition[HVR_MAX_PARTITION_LEN + 1]; /* パーティション番号 */
	char alias[HVR_MAX_ALIASNAME + 1];	/* 定義されたエイリアス */
	struct hvr_volume_list *next;
};
typedef struct hvr_volume_list list_vol_t;

typedef struct hvr_vol_max_len {
	int alias;
	int model;
	int volume_id;
	int partition;
} vol_maxlen_t;
/*P1010119 end */

extern struct hvr_clu_param_list param_list[]; /*P1010525*/

/*# ****************************************************************************
	プロトタイプ宣言
*******************************************************************************/
/*P1010118 begin */
extern int hvr_cmd_msg(nl_catd	hvr_cd,
		int msg_set,
		int msg_num,
		char *def_msg,
		int dest,
		int log,
		char *ident,
		int opt,
		int facility,
		int msg_level,
		int retry,
		...);
extern int hvr_cmd_vmsg(nl_catd hvr_cd,
		int msg_set,
		int msg_num,
		char *def_msg,
		int dest,
		int log,
		char *ident,
		int opt,
		int facility,
		int msg_level,
		int retry,
		va_list ap,
		va_list ap2);
//extern int hvr_cmd_put_cmdline(int argc,
//		 char *argv[],
//		 nl_catd hvr_cd);
extern void hvr_cmd_emsg(
			 char *ident,
			 int msgno,
			 char *defmsg,
			 int dest,
			 int log,
			 int msg_level,
			 ...);
/*P1010118 end */
extern char *hvr_cmd_get_opname(int argc,
		 char *argv[],
		 char *valid_flag);
extern int hvr_repli_cmd_separate_host_alias(
		 char *lname_arg,
		 char *host_name,
		 char *alias_name);
extern int hvr_check_host_format(char *hostname);			/*P1010583*/
extern int hvr_check_repli_name(char *devname);
extern int hvr_check_alias_format(char *alias);
int hvr_validate_alias_consistency(					/*P1010506*/
			struct hvr_vol_setalias_arg *set_alias_arg,	/*P1010506*/
			struct hvr_vol_setalias_arg *set_alias_results,	/*P1010506*/
			int reg_vols);					/*P1010506*/
//extern int hvr_cmd_set_user_signal_to_ignore(void);
//extern int hvr_cmd_clear_user_signal_to_ignore(void);
/*P1010118 begin */
extern int hvr_cmd_alias_name_cmp(const void *array1, const void *array2);
/*P1021527 delete*/
extern int hvr_cmd_rplname_cmp(const void *array1, const void *array2);
extern int hvr_cmd_host_name_cmp(const void *array1, const void *array2);
extern int hvr_cmd_group_id_cmp(const void *array1, const void *array2);	/*P1021527*/
extern int hvr_cmd_hostto_name_cmp(const void *array1, const void *array2);
extern int hvr_cmd_hostfrom_name_cmp(const void *array1, const void *array2);
extern int hvr_cmd_clu_list_hostname_cmp(const void *array1, const void *array2);
extern int hvr_cmd_parse_param(int  type, const char *linebuf,
				char *targetname, char *paramname,
				long long  *paramval, char *paramval_str);
/*P1010118 end */
extern int hvr_cmd_volume_id_cmp(const void *array1,		/**P1010120*/
				 const void *array2);		/**P1010120*/


/*! hvrrepliコマンドmain処理用構造体用プロトタイプ宣言 */
extern int repli_enable(int argc, char *argv[]);
extern int repli_disable(int argc, char *argv[]);
extern int repli_create(int argc, char *argv[]);
extern int repli_delete(int argc, char *argv[]);
extern int repli_add(int argc, char *argv[]);
extern int repli_remove(int argc, char *argv[]);
extern int repli_online(int argc, char *argv[]);
extern int repli_offline(int argc, char *argv[]);
extern int repli_sync(int argc, char *argv[]);
extern int repli_list(int argc, char *argv[]);
extern int repli_config(int argc, char *argv[]);
extern int repli_unconfig(int argc, char *argv[]);
extern int repli_stale(int argc, char *argv[]);			/*P1021203*/

/*P1010118 begin */
/*! hvrdevctlコマンドmain処理用プロトタイプ宣言 */
extern int devctl_blockade(int argc, char *argv[]);
extern int devctl_unblockade(int argc, char *argv[]);
extern int devctl_list(int argc, char *argv[]);
/*P1010118 end */

/*! hvrclusterコマンドmain処理用構造体用プロトタイプ宣言 */
extern int clu_activate(int argc, char *argv[]);
extern int clu_deactivate(int argc, char *argv[]);
extern int clu_status(int argc, char *argv[]);	/*P1010118*/
extern int clu_list(int argc, char *argv[]);	/*P1010118*/
extern int clu_reconnect(int argc, char *argv[]);	/*P1021203*/

/*! hvrvolコマンドmain処理用プロトタイプ宣言 */			/*P1010119*/
extern int vol_setalias(int argc, char *argv[], char *cmdname);	/*P1010119*//*P1021203*/
extern int vol_lsalias(int argc, char *argv[]);			/*P1010119*/

extern int hvr_open_check_retry_count;


/*P1010123 begin */
extern int hvr_repli_cmd_print_difference(
			unsigned long long capacity,
			unsigned long long diff_size,
			int diff_size_valid, int space_num, int file);
extern int hvr_repli_cmd_print_progress_info(
			unsigned long long total_size,
			unsigned long long complete,
			struct timeval *start_time,
			struct timeval *cur_time, int *last_percent,
			unsigned long long *last_prog_time, int type);
extern int hvr_repli_cmd_conv_throughput(
			char *throughput_arg,
			int *throughput_kb_p);
extern int hvr_open_check_retry_controller(int *retry_count);
/*P1010123 end */
extern int hvr_indetify_volinfo(char *dev_filename,		/*P1010119*/
			struct hvr_identify_volinfo *vol,	/*P1010119*/
			char *cmdname);				/*P1010119*/

/*! hvrclusterコマンド共通関数のプロトタイプ宣言 */		/*P1010525*/
extern FILE *hvr_open_hosts_conf_file(int ope_type);		/*P1010525*/
extern int hvr_parse_hosts_conf_file(				/*P1010525*/
			FILE *conffd, 				/*P1010525*/
			struct hvr_clu_activate_arg *activate_arg,	/*P1010525*/
			int ope_type);				/*P1010525*/
extern int set_cluster_param(					/*P1010525*/
			struct hvr_clu_activate_arg *act_arg,	/*P1010525*/
			char *param_name,			/*P1010525*/
			long long paramval,			/*P1010525*/
			int lineno,				/*P1010525*/
			int ope_type);				/*P1010525*/
/*P1021203 begin*/
extern int hvr_is_self_host(char *ipv4addr);
extern int hvr_check_required_param_in_hostdef(
			struct hvr_clu_activate_arg *act_arg,
			int *valid_host_num);
extern int hvr_cmd_setparam(
			char *devname,
			char *paramname,
			long long paramval,
			struct hvr_param_setparam_arg *rdev_param_regs,
			int  lineno,
			char *cmd_name);
extern int hvr_cmd_setparam_update(
			struct hvr_param_setparam_arg *rdev_param_regs,
			int  devfd,
			char *cmd_name);
extern int hvr_cmd_purse_hvrparam_and_set_param(
			int devfd,
			char *cmd_name);
extern FILE *hvr_open_vol_conf_file(char *cmd_name);
extern int hvr_cmd_gethostname(char *host_name, struct hvr_clu_activate_arg *activate_arg);	/*P1021316*/
/*P1021203 end*/
#endif/* _HVR_CMD_COMMON_H */
