/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/* P1010118 add file */

#ifndef _HVR_TRACE_DATA_H
#define _HVR_TRACE_DATA_H

#include "hvr_raslog_buf.h"	/*P1010133*/

#ifndef __KERNEL__
#include <linux/limits.h>					/*P1021520*/
#endif

/* トレースIDの定義 */
/* defineの置換前の文字列は、トレースの構造体の名前を
 * 全て大文字に変換した文字列で定義すること。
 */

#define	HVR_T_DRVCTL_IOCTL_ENTER			0x0001
#define	HVR_T_DRVCTL_IOCTL_RET				0x0002

#define HVR_T_RQ_SETUP_AND_ISSUE_IO_ENTER		0x0011
#define HVR_T_COMPLETE_WRITE_RPL_CMND_ON_PRIMARY	0x0012
#define HVR_T_CLONE_REQ_AND_TRY_ISSUE			0x0013
#define HVR_T_CLONE_REQ_AND_TRY_ISSUE_ERR		0x0014
#define HVR_T_ISSUE_WRITE_LOCAL_WORK_ERR		0x0015	/*P1010548*/
#define HVR_T_SETUP_REQUEST_FOR_RETRY_ERR		0x0016	/*P1021000*/

#define HVR_T_SEND_REQUEST_INTERNAL			0x0021
#define HVR_T_VOL_WRITE_REMOTE				0x0022

#define HVR_T_IOCTL_REPLI_CPY_ERR		0x0031
#define HVR_T_IOCTL_REPLI_TYPE_ERR		0x0032
#define HVR_T_IOCTL_REPLI_NO_HOST_ERR		0x0033
#define HVR_T_IOCTL_REPLI_CLUSTER_STAT_ERR	0x0034
#define HVR_T_IOCTL_REPLI_NO_CONN_ERR		0x0035
#define HVR_T_IOCTL_REPLI_CONN_STAT_ERR		0x0036
#define HVR_T_IOCTL_REPLI_NOVDEV_ERR		0x0037
#define HVR_T_IOCTL_REPLI_NORDEV_ERR		0x0038
#define HVR_T_IOCTL_REPLI_RDEV_ACT_ERR		0x0038
#define HVR_T_IOCTL_REPLI_MEM_ALLOC_ERR		0x0039
#define HVR_T_IOCTL_REPLI_DSM_LOCK_ERR		0x003a
#define HVR_T_IOCTL_REPLI_MNG_RECV_ERR		0x003b		/*P1020905*/

#define HVR_T_IOCTL_REPLI_ENABLE_ENTER		0x0041
#define HVR_T_IOCTL_REPLI_ENABLE_RET		0x0042
#define HVR_T_IOCTL_REPLI_ENABLE_MAIN_ERR	0x0043
#define HVR_T_IOCTL_REPLI_ENABLE_REMOTE_ERR	0x0044
#define HVR_T_IOCTL_REPLI_ENABLE_ARG_ERR	0x0045		/*P1010495*/

#define HVR_T_IOCTL_REPLI_DISABLE_NO_RPLMNG	0x0046		/*P1021445*/

#define HVR_T_IOCTL_REPLI_CREATE_ENTER		0x0051
#define HVR_T_IOCTL_REPLI_CREATE_RET		0x0052
#define HVR_T_IOCTL_REPLI_CREATE_ERR		0x0053

#define HVR_T_IOCTL_REPLI_ADD_ENTER		0x0061
#define HVR_T_IOCTL_REPLI_ADD_MAIN_ERR		0x0062
#define HVR_T_IOCTL_REPLI_ADD_RET		0x0063

#define HVR_T_IOCTL_REPLI_ONLINE_ENTER		0x0071
#define HVR_T_IOCTL_REPLI_ONLINE_MAIN_ERR	0x0072
#define HVR_T_IOCTL_REPLI_ONLINE_RET		0x0073
#define HVR_T_IOCTL_REPLI_OFFLINE_MAIN_ERR	0x0074
#define HVR_T_REPLI_ONLINE_CHECK_ERR		0x0075		/*P1010476*/
#define HVR_T_REPLI_ONLINE_CONV_ERR		0x0076		/*P1021040*/
#define HVR_T_REPLI_ONLINE_CONV_DIRTY_TO_BITMAP_ENTER	0x0077	/*P1021040*/
#define HVR_T_REPLI_ONLINE_CONV_DIRTY_TO_BITMAP_RET	0x0078	/*P1021040*/
#define HVR_T_REPLI_ONLINE_CONV_DIRTY_TO_BITMAP_ERR	0x0079	/*P1021040*/
#define HVR_T_REPLI_SET_ALL_DATA_UNMATCH_ON_ERR		0x007a	/*P1021040*/

#define HVR_T_REPLI_REONLINE_RET		0x007b		/*P1021203*/
#define HVR_T_REPLI_REONLINE_ENTER		0x007c		/*P1021203*/
#define HVR_T_REPLI_REONLINE_MAIN_ERR		0x007d		/*P1021203*/
#define HVR_T_REPLI_REONLINE_WAIT		0x007e		/*P1021203*/
#define HVR_T_IOCTL_REPLI_REONLINE_MAIN_ERR	0x007f		/*P1021203*/

#define HVR_T_IOCTL_REPLI_LIST_ENTER		0x0081
#define HVR_T_IOCTL_REPLI_LIST_RET		0x0082
#define HVR_T_IOCTL_REPLI_LIST_ERR		0x0083

#define HVR_T_REPLI_ONLINE_TRY_DIRTY_SYNC	0x0084	/*P1021249*//*P1021333*/

#define HVR_T_IOCTL_REPLI_STATUS_ENTER		0x0091
#define HVR_T_IOCTL_REPLI_STATUS_RET		0x0092

#define HVR_T_IOCTL_REPLI_CONFIG_ENTER		0x00a1
#define HVR_T_IOCTL_REPLI_CONFIG_RET		0x00a2

#define HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_ENTER	0x00a3	/*P1021203*/
#define HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_RET		0x00a4	/*P1021203*/
#define HVR_T_IOCTL_REPLI_RECONNECT_CONFIG_ERR		0x00a5	/*P1021203*/

/*P1020690 begin*/
#define HVR_T_IOCTL_REPLI_STALE_ENTER		0x00b1
#define HVR_T_IOCTL_REPLI_STALE_RET		0x00b2
#define HVR_T_IOCTL_REPLI_STALE_ERR		0x00b3
#define HVR_T_REPLI_STALE_MNG_ERR		0x00b4
/*P1020690 end*/

#define HVR_T_REPLI_MNG_IOCTL_ERR_CREATE	0x00e0
#define HVR_T_REPLI_MNG_IOCTL_ERR_DELETE	0x00e1
#define HVR_T_REPLI_OFFLINE_MAIN_ERR		0x00e2
#define HVR_T_REPLI_MNG_IOCTL_ERR_ADD		0x00e3
#define HVR_T_REPLI_OFFLINE_MAIN_REMOVE		0x00e4
#define HVR_T_CHECK_VALID_RPLMNG_ERR		0x00e5
#define HVR_T_REPLI_REMOVE_MAIN_ERR		0x00e6
#define HVR_T_SEARCH_PAIR_HVDEV_TO_CONFIG_REPLI_ERR 0x00e7
#define HVR_CONFIG_RPL_DEVICE_ALL_NOLOCK_ERR	0x00e8
#define HVR_T_REPLI_UNCONFIG_MAIN_ERR		0x00e9
#define HVR_T_REPLI_DEVLIST			0x00ea
#define HVR_T_CONFIG_VDEV_ALL_ERR		0x00eb		/*P1010438*/
#define HVR_T_REPLI_OFFLINE_MAIN_VDEV_ERR		0x00ec 	/*P1020806*/
#define HVR_T_REPLI_OFFLINE_MAIN_VDEV_SUCC	0x00ed	/*P1020806*/

#define HVR_T_IOCTL_REPLI_NOMEM			0x00f0
#define HVR_T_IOCTL_REPLI_REPL			0x00f1
#define HVR_T_IOCTL_REPLI_CAPA			0x00f2
#define HVR_T_IOCTL_REPLI_PART_NOEXT		0x00f3
#define HVR_T_IOCTL_REPLI_IOERR			0x00f4
#define HVR_T_IOCTL_REPLI_DISABLED		0x00f5
#define HVR_T_IOCTL_REPLI_ONLINE_ALREADY	0x00f6
#define HVR_T_IOCTL_REPLI_RPLCNT		0x00f7
#define HVR_T_IOCTL_REPLI_ONLINE_ERROR		0x00f8		/*P1010563*/
#define HVR_T_IOCTL_REPLI_ERR			0x00f9
#define HVR_T_GET_CGPID_INFO_REMOTE_RET		0x00fa		/*P1021566*/
#define HVR_T_GET_CGPID_INFO_REMOTE_ERR		0x00fb		/*P1021566*/

#define HVR_T_IOCTL_CLUSTER_CPY_ERR		0x0101
#define HVR_T_IOCTL_CLUSTER_MEM_ALLOC_ERR	0x0102
#define HVR_T_IOCTL_CLUSTER_CLUSTER_STAT_ERR	0x0103
#define HVR_T_IOCTL_CLUSTER_TYPE_ERR		0x0104
#define HVR_T_IOCTL_CLUSTER_ACTIVATING_ERR	0x0105		/*P1021258*/
#define HVR_T_IOCTL_CLUSTER_NO_HOST_ERR		0x0106		/*P1021304*/

#define HVR_T_IOCTL_CLUSTER_ACTIVATE_ENTER	0x0111
#define HVR_T_IOCTL_CLUSTER_ACTIVATE_HOST_COUNT_ERR	0x0112
#define HVR_T_IOCTL_CLUSTER_ACTIVATE_CONN_COUNT_ERR	0x0113
#define HVR_T_IOCTL_CLUSTER_ACTIVATE_INIT_HOST_ERR	0x0114
#define HVR_T_IOCTL_CLUSTER_ACTIVATE_INIT_CONN_ERR	0x0115
#define HVR_T_IOCTL_CLUSTER_ACTIVATE_RET		0x0116
#define HVR_T_IOCTL_CLUSTER_ACTIVATE_INIT_HOST_RET	0x0117
#define HVR_T_IOCTL_CLUSTER_ACTIVATE_READY_S_RET	0x0118	/*P1021411*/
/*P1021433 delete*/

#define HVR_T_IOCTL_CLUSTER_DEACTIVATE_ENTER	0x0121
#define HVR_T_IOCTL_CLUSTER_DEACTIVATE_RET	0x0122

#define HVR_T_IOCTL_CLUSTER_STATUS_ENTER	0x0131
#define HVR_T_IOCTL_CLUSTER_STATUS_RET		0x0132

#define HVR_T_IOCTL_CLUSTER_LIST_ENTER		0x0141
#define HVR_T_IOCTL_CLUSTER_LIST_RET		0x0142
#define HVR_T_CLUSTER_LIMITED_PARAM		0x0143		/*P1021083*/

#define HVR_T_IOCTL_RPL_MNG_IO_TIMEOUT_ERR	0x0151		/*P1021194*/

#define HVR_T_IOCTL_CLUSTER_RECONNECT_ENTER	0x0152		/*P1021203*/
#define HVR_T_IOCTL_CLUSTER_HOST_CONN_INIT_ENTER	0x0153	/*P1021203*/
#define HVR_T_IOCTL_CLUSTER_HOST_COUNT_ERR	0x0154		/*P1021203*/
#define HVR_T_IOCTL_CLUSTER_CONN_COUNT_ERR	0x0155		/*P1021203*/
#define HVR_T_IOCTL_CLUSTER_INIT_HOST_ERR	0x0156		/*P1021203*/
#define HVR_T_IOCTL_CLUSTER_HOST_PRIORITY_ERR	0x0157		/*P1021203*/
#define HVR_T_IOCTL_CLUSTER_INIT_CONN_ERR	0x0158		/*P1021203*/
#define HVR_T_IOCTL_CLUSTER_RECONNECT_RET	0x0159		/*P1021203*/
#define HVR_T_IOCTL_CLUSTER_RECONNECT_END_ENT	0x015a		/*P1021262*/
#define HVR_T_IOCTL_CLUSTER_RECONNECT_END_ERR	0x015b		/*P1021262*/
#define HVR_T_IOCTL_CLUSTER_RECONNECT_END_RET	0x015c		/*P1021262*/

#define HVR_T_CLUSTER_HOST_CONN_INIT_ERR	0x0161		/*P1021203*/
#define HVR_T_CLUSTER_UDP_TO_INIT_ERR		0x0162		/*P1021203*//*P1021262*/
#define HVR_T_CLUSTER_UDP_TO_INIT_RET		0x0163		/*P1021203*/
#define HVR_T_CLUSTER_UDP_TO_CONNECTED_ENT	0x0164		/*P1021203*//*P1021262*/
#define HVR_T_CLUSTER_UDP_TO_CONNECTED_RET	0x0165		/*P1021203*//*P1021262*/
#define HVR_T_CLUSTER_UDP_TO_CONNECTED_ERR	0x0166		/*P1021203*/
#define HVR_T_TCP_LISTEN_SOCK_CONNECTED_ERR	0x0167		/*P1021203*/
#define HVR_T_CLUSTER_TCP_LISTEN_TO_CONNECTED_ERR	0x0168	/*P1021203*/
#define HVR_T_TCP_RECV_SOCK_CONNECTED_ERR	0x0169		/*P1021203*/
#define HVR_T_CLUSTER_UDP_QUEUE_CLEAR_ERR	0x016a		/*P1021203*//*P1021262*/
#define HVR_T_CLUSTER_TCP_LISTEN_TO_DISCONNECTED_ERR	0x016b	/*P1021203*//*P1021262*/
#define HVR_T_CLUSTER_TCP_SEND_CONNECTING_ERR	0x016c		/*P1021203*/
#define HVR_T_CLUSTER_TCP_SEND_CONNECTED_ERR	0x016d		/*P1021203*/
#define HVR_T_CLUSTER_SET_CONN_STATE_READY_ERR	0x016e		/*P1021203*/
#define HVR_T_CLUSTER_TCP_CONNECT_CHECK_ERR	0x016f		/*P1021262*/
#define HVR_T_TCP_RECONNECT_CHECK_ERR		0x0170		/*P1021261*/
#define HVR_T_CLUSTER_TCP_SEND_RECONNECT_ERR	0x0171		/*P1021262*/
#define HVR_T_CLUSTER_TCP_RECV_RECONNECT_ERR	0x0172		/*P1021262*/
#define HVR_T_CLUSTER_TCP_SEND_CONN_ERR		0x0173		/*P1021262*/
#define HVR_T_CLUSTER_RECONNECT_DSM_ERR		0x0174		/*P1021516*/
#define HVR_T_TCP_SEND_CHECK_ERR		0x0175		/*P1021557*/


/*P1010119 begin */
#define HVR_T_IOCTL_VOL_ENTER			0x0201
#define HVR_T_IOCTL_VOL_CPY_ERR			0x0202
#define HVR_T_IOCTL_VOL_TYPE_ERR		0x0203
#define HVR_T_IOCTL_VOL_RET			0x0204
#define HVR_T_IOCTL_VOL_ARG_TYPE_ERR		0x0204
#define HVR_T_IOCTL_VOL_CLUSTER_STAT_ERR	0x0205
#define HVR_T_IOCTL_VOL_NOVDEV_ERR		0x0206
#define HVR_T_IOCTL_VOL_MAIN_ERR		0x0207
/*P1010119 end */
#define HVR_T_IOCTL_VOL_SET_ERR			0x0208		/*P1020848*/
#define HVR_T_IOCTL_VOL_SET_DELETE		0x0209		/*P1020848*/
#define HVR_T_IOCTL_VOL_SET_DELETE_ERR		0x020a		/*P1020848*/
#define HVR_T_IOCTL_VOL_SET_UPDATE		0x020b		/*P1020848*/
#define HVR_T_IOCTL_VOL_SET_UPDATE_ERR		0x020c		/*P1020848*/
#define HVR_T_IOCTL_VOL_CONN_STAT_ERR		0x020d		/*P1020785*/

#define HVR_T_IOCTL_DEVCTL_BLOCKADE_ENTER	0x0301
#define HVR_T_IOCTL_DEVCTL_BLOCKADE_RET		0x0302
#define HVR_T_IOCTL_DEVCTL_CPY_ERR		0x0303
#define HVR_T_IOCTL_DEVCTL_TYPE_ERR		0x0304
#define HVR_T_IOCTL_DEVCTL_CLUSTER_STAT_ERR	0x0305
#define HVR_T_IOCTL_DEVCTL_NOVDEV_ERR		0x0306
#define HVR_T_IOCTL_DEVCTL_BLOCKADE_MAIN_ERR	0x0307
#define HVR_T_IOCTL_DEVCTL_UNBLOCKADE_MAIN_ERR	0x0308
#define HVR_T_DEVCTL_UNBLOCKADE_MAIN_ERR	0x0309		/*P1021193*/
#define HVR_T_DEVCTL_UNBLK_CONV_DIRTY_TO_BITMAP_ERR	0x030a	/*P1021193*/

#define HVR_T_SINGLE_OPEN_CPIN			0x0310
#define HVR_T_SINGLE_OPEN_CPOUT			0x0311
#define HVR_T_SINGLE_OPEN_ERR			0x0312

#define HVR_T_REPLI_MNG_IOCTL_RET		0x0321
#define HVR_T_IOCTL_REPLI_BITMAP_IO_ERR		0x0322
#define HVR_T_REPLI_SYNC_MAIN			0x0323
#define HVR_T_REPLI_SYNC_MAIN_ERR		0x0324
#define HVR_T_IOCTL_REPLI_SYNC_RET		0x0325
#define HVR_T_SEND_START_SYNC			0x0326
#define HVR_T_IOCTL_REPLI_USERDATA_IO_READ	0x0327
#define HVR_T_IOCTL_REPLI_USERDATA_IO_WRITE	0x0328
#define HVR_T_IOCTL_REPLI_USERDATA_ASYNC_COPY	0x0329	/*P1021210*/

#define HVR_T_VALIDITY_CHECK_DIRTY_DATA_EXIT	0x0390		/*P1021040*/

#define HVR_T_ALLOC_DIRTY_RESOURCE_EXIT		0x0401
#define HVR_T_ALLOC_DIRTY_MNG_EXIT		0x0402
#define HVR_T_DIRTY_MNG_RENEW_INTERR		0x0403
#define HVR_T_MAKE_DIRTY_RESOURCE_EXIT		0x0404

#define HVR_T_IOERR_ACTIVITY_DISABLE		0x0405	/*P1020732*/
#define HVR_T_BLOCKADE_RDEV_ERR			0x0406	/*P1020732*/
#define HVR_T_STALE_RDEV_ERR			0x0407	/*P1020732*/

#define HVR_T_GET_DIFF_SIZE_EXIT		0x0408 /*P1021136*/
#define HVR_T_RPLMNG_BIT_COUNT_ERR		0x0409	/*P1021160*/

#define HVR_T_ALLOC_DIFF_BITMAP_INFO_EXIT	0x0411
#define HVR_T_WRITE_DIFF_BITMAP_INTERR		0x0412
#define HVR_T_ALLOC_DIFF_BITMAP_RESOURCE_EXIT	0x0413

#define HVR_T_ADD_TIMER_INTERR			0x0421
#define HVR_T_ADD_TIMER				0x0422

#define HVR_T_DELETE_TIMER_INTERR		0x0431
#define HVR_T_DELETE_TIMER			0x0432

#define HVR_T_END_P_LOCAL_RQ			0x0442	/*P1021041*/
#define HVR_T_TRY_COMPLETE_REQ_ERR		0x0443  /*P1020910*/
#define HVR_T_RPL_MNG_ISSUE_IO_ERR		0x0444
#define HVR_T_SETUP_REQUEST_SINGLE_PAGE_ERR	0x0445
#define HVR_T_RPL_COMPLETE_INTERR		0x0446
#define HVR_T_RPL_COMPLETE			0x0447
#define HVR_T_END_S_LOCAL_RQ			0x0448
#define HVR_T_S_DECIDE_RETRY_TYPE_LOCAL_INTERR	0x0449
#define HVR_T_END_S_LOCAL_RPLMNG_RQ		0x044a	/*P1020732*/
#define HVR_T_IODONE_IO_FENCING_TERM		0x044b
#define HVR_T_DEC_P_INPROGRESS_IO		0x044c
#define HVR_T_DEC_S_INPROGRESS_WRIO		0x044d
#define HVR_T_REFRESH_RPL_DEV_IOSEQ		0x044e
#define HVR_T_TRY_COMPLETE_REQ			0x044f  /*P1020910*/

#define HVR_T_RESTART_REPLI_BLKIO		0x0450	/*P1021130*/
#define HVR_T_IO_SUSPEND_DUP			0x0451	/*P1021400*/
#define HVR_T_IO_RESTART_DUP			0x0452	/*P1021400*/
#define HVR_T_RPL_COMPLETE_HAB_DISABLE_ERR	0x0453	/*P1020803*/

#define HVR_T_DEC_RCMND_REFCOUNT_INTERR		0x0461

#define HVR_T_P_LOCAL_IO_TIMEOUT		0x0471		/*P1020951*/

#define HVR_T_P_SEC_IODONE_TIMEOUT		0x0473

#define HVR_T_S_TIMER_CANCEL_ENTER		0x0475
#define HVR_T_S_TIMER_CANCEL_RET		0x0476
#define HVR_T_S_LOCAL_IO_TIMEOUT		0x0477		/*P1021001*//*P1021023*/
#define HVR_T_S_BM_IO_TIMEOUT_ENTER		0x047a
#define HVR_T_S_BM_IO_TIMEOUT_RET		0x047b
#define HVR_T_S_BM_IO_TIMEOUT_ERR		0x047c
#define HVR_T_S_RPL_IODONE_TIMEOUT		0x047d		/*P1021001*/
#define HVR_T_RPL_MNG_IO_TIMEOUT		0x047e		/*P1021069*/
#define HVR_T_CANCEL_TM_AND_FREE_RPL_CMND_WORK_ENTER	0x0480
#define HVR_T_CANCEL_TM_AND_FREE_RPL_CMND_WORK_RET	0x0481
#define HVR_T_CANCEL_TM_AND_FREE_RPL_CMND_WORK_ERR	0x0482
#define HVR_T_IO_CANCELLATION_REPLI		0x0483
#define HVR_T_P_SEC_ERROR_HANDLE		0x0484
#define HVR_T_DECIDE_RETRY_TYPE_REMOTE		0x0485
#define HVR_T_DECIDE_RETRY_TYPE_LOCAL		0x0486		/*P1021001*/
#define HVR_T_FREE_RPL_CMND_WORK_INTERR	0x0487
#define HVR_T_CANCEL_TIMER_AND_FREE_RPL_CMND_WORK_ERR	0x0488
#define HVR_T_CANCEL_TM_AND_FREE_RPL_CMND_WORK_FORCE_ENTER	0x0489
#define HVR_T_CANCEL_TM_AND_FREE_RPL_CMND_WORK_FORCE_RET	0x048a

#define HVR_T_RECV_WDATA_SEG_ENTER	0x048b
#define HVR_T_RECV_WDATA_SEG_RET	0x048c
#define HVR_T_RECV_WDATA_SEG_ERR	0x048d
#define HVR_T_RECV_WDATA_SEG_STATUS_ERR	0x048e
#define HVR_T_RECV_WDATA_SEG_BM_ERR	0x048f

#define HVR_T_RECV_WDATA_CMPL_ENTER	0x0490
#define HVR_T_RECV_WDATA_CMPL_ERR	0x0491
#define HVR_T_RECV_WDATA_CMPL_RET	0x0492
#define HVR_T_RECV_MNGDATA_SEG_ENTER	0x0493
#define HVR_T_RECV_MNGDATA_SEG_ERR	0x0494
#define HVR_T_RECV_MNGDATA_SEG_RET	0x0495
#define HVR_T_RECV_MNGDATA_SEG_SEQ	0x0496

#define HVR_T_S_RECV_WDATA_SEG_WORK_INTERR	0x0495
#define HVR_T_S_RECV_WDATA_CMPL_WORK_INTERR	0x0496
#define HVR_T_S_RECV_MNGDATA_SEG_WORK_INTERR	0x0497

#define HVR_T_PROC_RPLMNG_UPD_DONE	0x0498	/*P1020732*/

#define HVR_T_S_PROCESS_RCMND_WORK	0x049a
#define HVR_T_S_PROCESS_RCMND_WORK_ERR	0x049b
#define HVR_T_INCONSISTENT_POLICY		0x04a1

#define HVR_T_RETRY_IO_LOCAL			0x04a2	/*P1021044*/
#define HVR_T_RETRY_IO_LOCAL_ERR		0x04a3	/*P1021044*/

#define HVR_T_UPDATE_MRMNG_WORK			0x04b0
#define HVR_T_P_SEC_IO_TIMEOUT_CHECK_COM_CB	0x04b1	/*P1020732*/
#define HVR_T_P_SEC_IO_TIMEOUT_DEV_STALE_CB	0x04b2	/*P1020732*/
#define HVR_T_HA_MON_REQ_CHECK_COM		0x04b3	/*P1020732*/
#define HVR_T_HA_MON_REQ_DEV_STALE		0x04b4	/*P1020732*/
#define HVR_T_READ_RPLMNG_AND_INIT_STALE	0x04b5	/*P1020732*/
#define HVR_T_RPLMNG_IOERROR_WORK		0x04b6	/*P1021064*/
#define HVR_T_BITMAP_UPD_SPLIT_WORK		0x04b7	/*P1021118*/


/* ネットワーク関係 */
#define HVR_T_RECV_WORKER_ERR			0x0500
#define HVR_T_PROC_RECVPKT_WORKER		0x0501
#define HVR_T_SENDMSG_WORK_ON			0x0502
#define HVR_T_RUN_TCP_LISTENER			0x0503
#define HVR_T_TCP_LISTENER_WORKER_ERR		0x0504
#define HVR_T_TCP_RECEIVER_WORKER		0x0505
#define HVR_T_TCP_RESP_RECEIVER_WORKER		0x0506
#define HVR_T_TCP_SENDER_WORK			0x0507
#define HVR_T_TCP_SENDOPE			0x0508
#define HVR_T_TCP_CREATE_RECV_THREAD		0x0509		/*P1010448*/
#define HVR_T_TCP_CONNECT_HOST			0x050a		/*P1010448*/
#define HVR_T_CLUSTER_SET_CONN_READY_ERR	0x050b		/*P1021203*//*P1021260*/
#define HVR_T_RECV_PKT_COUNT_UNDERFLOW		0x050c		/*P1021291*/
#define HVR_T_CLUSTER_CHANGE_STATE_SUCC		0x050d		/*P1021398*/
#define HVR_T_CLUSTER_CHANGE_STATE_ERR		0x050e		/*P1021398*/
#define HVR_T_CLUSTER_CHANGE_STATE_REQ		0x050f		/*P1021398*/

#define HVR_T_TCP_SEND_OPERATION_WAIT_CALLBACK_ERR	0x0510
#define HVR_T_TCP_RECV_INVALID_PKT_ERR		0x0511		/*P1020087*/

#define HVR_T_HOST_DISCONNECT			0x0520		/*P1021194*/

#define HVR_T_TRY_ESTABLISH_ALL_HOSTS_ENTER	0x0530		/*P1021475*/
#define HVR_T_TRY_ESTABLISH_ALL_HOSTS_RET	0x0531		/*P1021475*/

/*P1010122 begin */
/* cgp制御 */
#define HVR_T_HAB_INIT				0x0601

#define HVR_T_HABREG_NODEV			0x0611
#define HVR_T_HABREG_EBUSY			0x0612
#define HVR_T_HABREG_ALREADY			0x0613
#define HVR_T_HABREG_HAB_ONLINE			0x0614

#define HVR_T_HABUNREG_NODEV			0x0621
#define HVR_T_HABUNREG_NOTBELONG		0x0622
#define HVR_T_HABUNREG_ALREADY			0x0623
#define HVR_T_HABUNREG_HAB_ONLINE		0x0624

#define HVR_T_HABCH_ENTER			0x0631
#define HVR_T_HABCH_EXIT			0x0632
#define HVR_T_HABCH_WAIT			0x0633
#define HVR_T_HABCH_HOST_DISCONNECT		0x0634	/*P1021397*/

/*P1010122 end */

/*P1020726 begin */
#define HVR_T_HAB_TIMER				0x0641

#define HVR_T_HAB_WORK_WAKEUP			0x0651

#define HVR_T_HABSET_SUCC				0x0661

#define HVR_T_HAB_ONLINE_RET			0x0671
#define HVR_T_HAB_ONLINE_ENTER			0x0672
#define HVR_T_HAB_ONLINE_MAIN_ERR		0x0673

#define HVR_T_CHECK_HAB_ONLINE_INPROGRESS		0x0681
/*P1020726 end */

/*P1021245 HVR_T_HAB_DIRTY_CLEAR(0x0691) delete*/

/*P1021245 begin*/
#define HVR_T_NVME_CTRL_DEV_TO_PCI_DEV			0x06a1
#define HVR_T_NVME_BDEV_TO_CTRL_DEV			0x06a2
#define HVR_T_GET_NVME_CONTROLLER_RESET_SYSFS_PATH	0x06a3
#define HVR_T_EXECUTE_NVME_SYSFS_CTRLRESET		0x06a4
#define HVR_T_P_LOCALREQ_ALLOCATED			0x06a5
#define HVR_T_RESET_NVME_CTRL				0x06a6
#define HVR_T_PREPARE_AND_QUEUE_NVME_CTRL_RESET_WORK	0x06a7
#define HVR_T_WAIT_FOR_COMPLETION_NVME_RESET		0x06a8
#define HVR_T_RETRYOUT_LOCAL_RQ_WORK			0x06a9
/*P1021245 end*/

/*P1010125 begin */
#define HVR_T_IOCTL_SETPARAM_ENTER		0x0701
#define HVR_T_IOCTL_SETPARAM_RET		0x0702
#define HVR_T_IOCTL_SETPARAM_CPY_ERR		0x0703
#define HVR_T_IOCTL_SETPARAM_TYPE_ERR		0x0704
#define HVR_T_IOCTL_SETPARAM_CLUSTER_STAT_ERR	0x0705
#define HVR_T_IOCTL_SETPARAM_NODEV_ERR		0x0706
#define HVR_T_IOCTL_SETPARAM_MAIN_ERR		0x0707
#define HVR_T_IOCTL_SETPARAM_DSM_LOCK_ERR	0x0708
/*P1010125 end */
#define HVR_T_SETPARAM_RPL_MAIN_SUC		0x0709	/*P1020951*/
#define HVR_T_SETPARAM_RPL_MAIN_ERR		0x070a	/*P1020951*/

/*P1010131 begin */
#define HVR_T_IOCTL_LSPARAM_ENTER		0x0711
#define HVR_T_IOCTL_LSPARAM_RET			0x0712
#define HVR_T_IOCTL_LSPARAM_CPY_ERR		0x0713
#define HVR_T_IOCTL_LSPARAM_TYPE_ERR		0x0714
#define HVR_T_IOCTL_LSPARAM_CLUSTER_STAT_ERR	0x0715
#define HVR_T_IOCTL_LSPARAM_NODEV_ERR		0x0716
#define HVR_T_IOCTL_LSPARAM_MAIN_ERR		0x0717
#define HVR_T_IOCTL_LSPARAM_DSM_LOCK_ERR	0x0718
/*P1010131 end */
#define HVR_T_LSPARAM_RPL_MAIN_ERR		0x0719	/*P1020951*/
/*P1010133 begin */
/* hvr_raslog.c */
#define HVR_T_RASLOG_ERR			0x0801
#define HVR_T_FAILED_MODULE_INIT		0x0802
#define HVR_T_FAILED_MODULE_EXIT		0x0803
/*P1010133 end */

/* hvr_dsm.c */
#define HVR_T_DSM_LOG				0x0901
#define HVR_T_DSM_LOG_LOCK			0x0902
/*P1021203 begin*/
#define HVR_T_DSM_RECV_ENTER			0x0921
#define HVR_T_DSM_RECV_RET			0x0922
#define HVR_T_DSM_RECV_ERR			0x0923
#define HVR_T_DSM_RECV_CLUSTER_LOCK_CHK_RET	0x0924
#define HVR_T_DSM_RECV_RDEV_LOCK_CHK_RET	0x0925
#define HVR_T_DSM_RECV_RDEV_LOCK_CHK_ERR	0x0926
#define HVR_T_DSM_RECV_CLUSTER_META_DATA_CHK_RET	0x0927
#define HVR_T_DSM_RECV_CLUSTER_META_DATA_CHK_ERR	0x0928
#define HVR_T_DSM_RECV_RDEV_META_DATA_CHK_RET	0x0929
#define HVR_T_DSM_RECV_RDEV_META_DATA_CHK_ERR	0x092a
#define HVR_T_DSM_RECV_DATA_RET			0x092b
#define HVR_T_DSM_RECV_DATA_ERR			0x092c
#define HVR_T_RECONNECT_RECOVERY_DSM_RDEV_ERR	0x092d
/*P1021203 end*/
#define HVR_T_DSM_RECV_META_DATA_INIT_ERR	0x092e	/*P1021301*/
#define HVR_T_DSM_RECV_CLUSTER_STATE_CHK_RET	0x092f	/*P1021475*/

/* hvr_replication_device.c */
#define HVR_T_REG_VOL_DEVICE_ENTER		0x0a01
#define HVR_T_REG_VOL_DEVICE_RET		0x0a02
#define HVR_T_REG_VOL_DEVICE_ERR		0x0a03
#define HVR_T_CREATE_RPL_DEVICE_ENTER		0x0a11
#define HVR_T_CREATE_RPL_DEVICE_RET		0x0a12
#define HVR_T_CREATE_RPL_DEVICE_ERR		0x0a13
#define HVR_T_SET_VDEV_ENTER			0x0a21
#define HVR_T_SET_VDEV_RET			0x0a22
#define HVR_T_SET_VDEV_ERR			0x0a23
#define HVR_T_GET_ALIAS_CNT_FOR_VDEV		0x0a24
#define HVR_T_UNSET_VDEV_ENTER			0x0a31
#define HVR_T_UNSET_VDEV_RET			0x0a32
#define HVR_T_UNSET_VDEV_ERR			0x0a33
#define HVR_T_SET_RDEV_ENTER			0x0a41
#define HVR_T_SET_RDEV_RET			0x0a42
#define HVR_T_SET_RDEV_ERR			0x0a43
#define HVR_T_UNSET_RDEV_ENTER			0x0a51
#define HVR_T_UNSET_RDEV_RET			0x0a52
#define HVR_T_UNSET_RDEV_ERR			0x0a53
#define HVR_T_CONFIG_RPL_DEVICE_ENTER		0x0a61
#define HVR_T_CONFIG_RPL_DEVICE_RET		0x0a62
#define HVR_T_CONFIG_RPL_DEVICE_ERR		0x0a63
#define HVR_T_UNCONFIG_RPL_DEVICE_ENTER		0x0a71
#define HVR_T_UNCONFIG_RPL_DEVICE_RET		0x0a72
#define HVR_T_UNCONFIG_RPL_DEVICE_ERR		0x0a73
#define HVR_T_SEARCH_LOWEST_SECTOR_ENTER	0x0a81
#define HVR_T_SEARCH_LOWEST_SECTOR_RET		0x0a82
#define HVR_T_SEARCH_LOWEST_SECTOR_ERR		0x0a83
#define HVR_T_BLKDEV_GET_TIMEOUT_ERR		0x0a91		/*P1021520*/

/*P1020690 begin */
/* hvr_service_method.c */
#define HVR_T_MON_REQ_TIMEOUT_ENTER		0x0b01
#define HVR_T_MON_REQ_CALLBAKE_WORK_ENTER	0x0b11
#define HVR_T_DRVSVC_READ_ENTER			0x0b21
#define HVR_T_DRVSVC_READ_CPY_ERR		0x0b22
#define HVR_T_DRVSVC_READ_RET			0x0b23		/*P1020938*/
#define HVR_T_DRVSVC_WRITE_ENTER		0x0b31
#define HVR_T_DRVSVC_WRITE_CPY_ERR		0x0b32
#define HVR_T_DRVSVC_WRITE_RET			0x0b33		/*P1020938*/
#define HVR_T_ALLOC_DAEMON_REQ_ERR		0x0b41
#define HVR_T_DAEMON_REQ_ENTER			0x0b51
#define HVR_T_DAEMON_REQ_ERR			0x0b52
#define HVR_T_DAEMON_REQ_RET			0x0b53

/* hvr_service.c */
#define HVR_T_CREATE_SVC_CHDEV_ERR		0x0c01
/*P1020690 end */

/*P01020715 start */
#define HVR_T_RPL_DEV_QUEUE_RQ_ENT		0x0e01
#define HVR_T_RPL_DEV_QUEUE_RQ_INTERR		0x0e02
#define HVR_T_RPL_DEV_QUEUE_RQ_RET		0x0e03
#define HVR_T_RPL_DEV_QUEUE_RQ_START_REQ	0x0e04

#define HVR_T_CHECK_BITMAP_DIFF_THOLD_ERR	0x0e11		/*P1021040*/

#define HVR_T_PREP_RQ_IOERR			0x0f01
#define HVR_T_ALLOC_RPL_CMND_ERR		0x0f02
#define HVR_T_PREALLOC_RPL_CMND_ERR		0x0f03
/*P01020715 end */
#define HVR_T_CHECK_IOERR_BY_NODSM_ERR		0x0f04		/*P1021245*/
#define HVR_T_CHECK_STATUS_ERR			0x0f05		/*P1021245*/

/* hvr_nwk_operation.c */					/*P1021193*/
#define HVR_T_NWK_OPE_UNBLOCKADE		0x1001		/*P1021193*/
#define HVR_T_NWK_OPE_GET_CGPID_INFO		0x1002		/*P1021566*/

/*P1021203 begin*/
#define HVR_T_REPLI_REONLINE_EXEC_ENTER	0x1011			/*P1021494*/
#define HVR_T_REPLI_REONLINE_EXEC_RET	0x1012			/*P1021494*/
#define HVR_T_REPLI_REONLINE_EXEC_NO_HOST_ERR	0x1013		/*P1021494*/
#define HVR_T_REPLI_REONLINE_EXEC_NORDEV_ERR	0x1014		/*P1021494*/
#define HVR_T_REPLI_REONLINE_EXEC_NO_CONN_ERR	0x1015		/*P1021494*/
#define HVR_T_REPLI_REONLINE_EXEC_ERR		0x1016		/*P1021494*/
#define HVR_T_REPLI_REONLINE_EXEC_LOCK_CHG_ERR	0x1017		/*P1021494*/
#define HVR_T_REPLI_REONLINE_EXEC_NOMEM_ERR	0x1018		/*P1021494*/
#define HVR_T_REPLI_REONLINE_EXEC_NO_VOL_ERR	0x1019		/*P1021496*/	
/*P1021203 end*/

#define HVR_T_BUILD_REONLINE_DEVLIST_ERR	0x1003		/*P1021239*/

/* トレース構造体 */
/* トレース構造体は"hvr_t_"で始まる名前で定義すること */

/* hvr_control_method.c */
struct hvr_t_drvctl_ioctl_enter {
	struct file *filep;
	unsigned int cmd;
	unsigned long arg;
};

struct hvr_t_drvctl_ioctl_ret {
	struct file *filep;
	unsigned int cmd;
	unsigned long arg;
	int rc;
};

/* hvr_ioctl_repli.c */
/* hvrrepliコマンドの各オペレーション共通のエラー */
struct hvr_t_ioctl_repli_cpy_err {
	int	line_num;
	int	rc;
	int	cp_rc;
};

struct hvr_t_ioctl_repli_type_err {
	int	line_num;
	int	rc;
	int	type;
	int	vol_num;
	int	arg_rc;
};

struct hvr_t_ioctl_repli_no_host_err {
	int	line_num;
	int	rc;
	char	host_name[HVR_MAX_HOSTNAME + 1];
};

struct hvr_t_ioctl_repli_cluster_stat_err {
	int	line_num;
	int	rc;
	char	host_name[HVR_MAX_HOSTNAME + 1];
	int	clst_stat;
};

struct hvr_t_ioctl_repli_no_conn_err {
	int	line_num;
	int	rc;
	char	host_name[HVR_MAX_HOSTNAME + 1];
};

struct hvr_t_ioctl_repli_conn_stat_err {
	int	line_num;
	int	rc;
	char	host_name[HVR_MAX_HOSTNAME + 1];
	int	conn_stat;
};

struct hvr_t_ioctl_repli_novdev_err {
	int	line_num;
	int	rc;
	char	host_name[HVR_MAX_HOSTNAME + 1];
	char	hrdev_alias_name[HVR_MAX_ALIASNAME + 1];
};

struct hvr_t_ioctl_repli_nordev_err {
	int	line_num;
	int	rc;
	char	host_name[HVR_MAX_HOSTNAME + 1];
	char	hrdev_alias_name[HVR_MAX_ALIASNAME + 1];
	char	hrdev_repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
};

struct hvr_t_ioctl_repli_rdev_act_err {
	int	line_num;
	int	rc;
	char	host_name[HVR_MAX_HOSTNAME + 1];
	char	hrdev_alias_name[HVR_MAX_ALIASNAME + 1];
	char	hrdev_repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
	int	activity;
};

struct hvr_t_ioctl_repli_mem_alloc_err {
	int		line_num;
	unsigned int	alloc_size;
};

struct hvr_t_ioctl_repli_dsm_lock_err {
	int	line_num;
	int	rc;
	int	lock_rc;
};

struct hvr_t_ioctl_repli_mng_recv_err {			/*P1020905*/
	int	line_num;				/*P1020905*/
	int	rc;					/*P1020905*/
	struct hvr_vol_device	*hvdev0;		/*P1020905*/
	struct hvr_vol_device	*hvdev1;		/*P1020905*/
};							/*P1020905*/

/* hvrrepli enableオペレーション関連 */
struct hvr_t_ioctl_repli_enable_enter {
	int	line_num;
};

/*P1010495 begin*/
struct hvr_t_ioctl_repli_enable_arg_err {
	int	line_num;
	int	rc;
	int	arg_type;
	char	host_name_arg[HVR_MAX_HOSTNAME + 1];
	char	host_name_self[HVR_MAX_HOSTNAME + 1];	
	int	hvdev_type;
	char	hrdev_alias_name[HVR_MAX_ALIASNAME + 1];
};
/*P1010495 end*/

/*P1021445 begin */
struct hvr_t_ioctl_repli_disable_no_rplmng {
	struct hvr_vol_device	*hvdev;
	char	host_name[HVR_MAX_HOSTNAME + 1];
	char	hvdev_alias_name[HVR_MAX_ALIASNAME + 1];
	int	line_num;
	int	rc;
};
/*P1021445 end */

struct hvr_t_ioctl_repli_enable_main_err {
	int	line_num;
	int	rc;
	int	main_rc;
	int	arg_type;
	int	hvdev_type;
	char	host_name[HVR_MAX_HOSTNAME + 1];
	char	hrdev_alias_name[HVR_MAX_ALIASNAME + 1];
};

struct hvr_t_ioctl_repli_enable_remote_err {
	int	line_num;
	int	rc;
	int	remote_ope_rc;
	int	arg_type;
	int	hvdev_type;
	char	host_name[HVR_MAX_HOSTNAME + 1];
	char	hrdev_alias_name[HVR_MAX_ALIASNAME + 1];
};

struct hvr_t_ioctl_repli_enable_ret {
	int	line_num;
	int	rc;
};

/* hvrrepli createオペレーション関連 */
struct hvr_t_ioctl_repli_create_enter {
	int	line_num;
};

struct hvr_t_ioctl_repli_create_ret {
	int	line_num;
	int	cmd;
	int	type;
	int	arg_rc;
	int	rc;
	struct hvr_rpl_device	*hvrR;
	struct hvr_vol_device	*vol0;
	struct hvr_vol_device	*vol1;
};

struct hvr_t_ioctl_repli_create_err {
	int	line_num;
	int	cmd;
	int	type;
	int	arg_rc;
	int	rc;
	struct hvr_rpl_device	*hvrR;
	struct hvr_vol_device	*vol0;
	struct hvr_vol_device	*vol1;
};

/* hvrrepli addオペレーション関連 */
struct hvr_t_ioctl_repli_add_enter {
	int	line_num;
};

struct hvr_t_ioctl_repli_add_main_err {
	int	line_num;
	int	rc;
	int	main_rc;
	int	arg_type;
	int	hvdev_type;
	char	host_name[HVR_MAX_HOSTNAME + 1];
	char	hrdev_alias_name[HVR_MAX_ALIASNAME + 1];
};

struct hvr_t_ioctl_repli_add_ret {
	int	line_num;
	int	cmd;
	int	type;
	int	arg_rc;
	int	rc;
	struct hvr_rpl_device	*hvrR;
	struct hvr_vol_device	*vol;
};

/* hvrrepli onlineオペレーション関連 */
struct hvr_t_ioctl_repli_online_enter {
	int	line_num;
};

struct hvr_t_ioctl_repli_online_ret {
	int	line_num;
	int	rc;
};

struct hvr_t_ioctl_repli_online_main_err {
	int	line_num;
	int	rc;
	int	main_rc;
	int	arg_type;
	char	host_name[HVR_MAX_HOSTNAME + 1];
	char	hrdev_repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
};

/*P1010476 begin*/
struct hvr_t_repli_online_check_err {
	struct hvr_rpl_device	*hrdev;
	int	line_num;
	int	rc;
};
/*P1010476 end*/
/*P1021040 begin*/
struct hvr_t_repli_online_conv_err {
	struct hvr_rpl_device	*hrdev;
	int	line_num;
	int	rc;
};
struct hvr_t_repli_online_conv_dirty_to_bitmap_enter {
	int	line_num;
	struct hvr_rpl_device	*hrdev;
/*P1021151 delete*/
};
struct hvr_t_repli_online_conv_dirty_to_bitmap_ret {
	int	line_num;
	int	rc;
};
struct hvr_t_repli_online_conv_dirty_to_bitmap_err {
	int	line_num;
	int	rc;
	int	retcode;
};
struct hvr_t_repli_set_all_data_unmatch_on_err {
	int	line_num;
	int	rc;
};
/*P1021040 end*/

/*P1021203 begin*/
struct hvr_t_repli_reonline_ret {
	int	line_num;
	struct hvr_rpl_device *hrdev;
	char	hrdev_repli_name[HVR_MAX_DEVNAME];
	int	rc;
};

struct hvr_t_repli_reonline_enter {
	int	line_num;
};

struct hvr_t_repli_reonline_main_err {
	int	line_num;
	int	rc;
	int	main_rc;
	int	arg_type;
	char	host_name[HVR_MAX_HOSTNAME + 1];
	char	hrdev_repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
};

struct hvr_t_repli_reonline_wait {
	int	line_num;
};
/*P1021203 end*/

struct hvr_t_ioctl_repli_offline_main_err {
	int	line_num;
	int	rc;
	int	main_rc;
	int	arg_type;
	char	host_name[HVR_MAX_HOSTNAME + 1];
	char	hrdev_repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
};
/*P1021203 begin*/
struct hvr_t_ioctl_repli_reonline_main_err {
	int	line_num;
	int	rc;
	int	main_rc;
	int	arg_type;
	char	host_name[HVR_MAX_HOSTNAME + 1];
	char	hrdev_repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
};
/*P1021203 end*/
/* hvrrepli listオペレーション関連 */
struct hvr_t_ioctl_repli_list_enter {
	int	line_num;
};

struct hvr_t_ioctl_repli_list_ret {
	int	line_num;
	int	cmd;
	int	type;
	int	arg_rc;
	int	rc;
};

struct hvr_t_ioctl_repli_list_err {
	int	line_num;
	int	cmd;
	int	type;
	int	arg_rc;
	int	rc;
};

/* hvrrepli statusオペレーション関連 */
struct hvr_t_ioctl_repli_status_enter {
	int	line_num;
};

struct hvr_t_ioctl_repli_status_ret {
	int	line_num;
	int	cmd;
	int	type;
	int	arg_rc;
	int	rc;
};

/* hvrrepli configオペレーション関連 */
struct hvr_t_ioctl_repli_config_enter {
	int	line_num;
};

struct hvr_t_ioctl_repli_config_ret {
	int	line_num;
	int	cmd;
	int	type;
	int	arg_rc;
	int	rc;
};

/*P1021203 begin*/
/* hvrcluster -o reconnectのconfigオペレーション関連 */
struct hvr_t_ioctl_repli_reconnect_config_enter {
	int	line_num;
};

struct hvr_t_ioctl_repli_reconnect_config_ret {
	int	line_num;
	int	cmd;
	int	type;
	int	arg_rc;
	int	rc;
};

struct hvr_t_ioctl_repli_reconnect_config_err {
	int	line_num;
	int	rc;
};
/*P1021203 end*/

/*P1020690 begin*/
/* hvrrepli staleオペレーション関連 */
struct hvr_t_ioctl_repli_stale_enter {
	int line_num;
};

struct hvr_t_ioctl_repli_stale_ret {
	int line_num;	/*! エラー発生行 */
	int cmd;		/*! ioctlのコマンドID */
	int type;		/*! 引数構造体中のtype */
	int arg_rc;		/*! 引数構造体中のrc */
	int rc;		/*! ioctlのリターンコード */
	struct hvr_rpl_device	*hvrR;
	char repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
};

struct hvr_t_ioctl_repli_stale_err {
	int line_num;	/*! エラー発生行 */
	int cmd;		/*! ioctlのコマンドID */
	int type;		/*! 引数構造体中のtype */
	int arg_rc;		/*! 引数構造体中のrc */
	int rc;		/*! ioctlのリターンコード */
	struct hvr_rpl_device *hvrR;
	char repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
};

struct hvr_t_repli_stale_mng_err {
	int line_num;	/*! エラー発生行 */
	int rc;		/*! ioctlのリターンコード */
	struct hvr_rpl_device *hvrR;
	struct hvr_vol_device *stale_hvdev;
	struct hvr_vol_device *sync_hvdev;
	char repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
};
/*P1020690 end*/

/* hvr_cluster.c */
/* hvrclusterコマンド共通のトレース */
struct hvr_t_ioctl_cluster_cpy_err {
	int	line_num;
	int	rc;
	int	cp_rc;
};

struct hvr_t_ioctl_cluster_mem_alloc_err {
	int		label;
	int		line_num;
	unsigned int	alloc_size;
};

struct hvr_t_ioctl_cluster_cluster_stat_err {
	int	line_num;
	int	rc;
	char	host_name[HVR_MAX_HOSTNAME + 1];
	int	clst_stat;
};

struct hvr_t_ioctl_cluster_type_err {
	int	line_num;
	int	rc;
	int	type;
	int	vol_num;
	int	arg_rc;
};

/* P1021258 begin */
struct hvr_t_ioctl_cluster_activating_err {
	int	line_num;
	int	rc;
};
/* P1021258 end */

/* P1021203 begin*/
struct hvr_t_cluster_udp_to_init_err {	/*P1021262*/
	int	label;
	int	line_num;
	int	rc;
};

struct hvr_t_cluster_udp_to_init_ret {
	int	line_num;
	int	udp_state;		/*P1021262*/
	int	rc;
};

struct hvr_t_cluster_udp_to_connected_ent {	/*P1021262*/
	int	line_num;
	int	udp_state;
};

struct hvr_t_cluster_udp_to_connected_ret {	/*P1021262*/
	int	udp_state;
	int	rc;
};

struct hvr_t_cluster_udp_to_connected_err {
	int	line_num;
	int	udp_state;		/*P1021262*/
	int	rc;
};

struct hvr_t_tcp_listen_sock_connected_err {
	int	label;
	int	line_num;
	int	rc;
};

struct hvr_t_cluster_tcp_listen_to_connected_err {
	int	line_num;
	int	tcp_listen_state;		/*P1021262*/
	int	rc;
};

struct hvr_t_tcp_recv_sock_connected_err {
	int	label;
	int	rc;
	char	*sock;
	unsigned int ipaddr;
	unsigned short port;
	int conn_id;
};

struct hvr_t_cluster_udp_queue_clear_err {	/*P1021262*/
	int	label;				/*P1021262*/
	int	line_num;			/*P1021262*/
	int	udp_state;			/*P1021262*/
	int	rc;
};

struct  hvr_t_cluster_tcp_send_connecting_err {
	int	line_num;
	int	rc;
};

struct hvr_t_cluster_tcp_send_connected_err {
	int	line_num;
	int	rc;
};

struct hvr_t_cluster_set_conn_state_ready_err {
	int	line_num;
	int	rc;
};

/*P1021262 begin*/
struct hvr_t_cluster_tcp_connect_check_err {
	int	line_num;
	int	tcp_listen_state;
	int	rc;
};

struct hvr_t_cluster_tcp_send_reconnect_err {
	int	label;
	int	line_num;
	int	tcp_send_state;
	int	rc;
};

struct hvr_t_cluster_tcp_recv_reconnect_err {
	int	label;
	int	line_num;
	int	tcp_recv_state;
	int	rc;
};

struct hvr_t_cluster_tcp_send_conn_err {	/*P1021262*/
	int	line_num;			/*P1021262*/
	struct hvr_connection * conn;		/*P1021262*/
};						/*P1021262*/

struct hvr_t_cluster_tcp_listen_to_disconnected_err {
	int	line_num;
	int	tcp_listen_state;
	int	rc;
};
/*P1021262 end*/
/*P1021203 end*/
/*P1021261 start*/
struct hvr_t_tcp_reconnect_check_err {
	int	label;
	int	line_num;
	int	rc;
};
/*P1021261 end*/

/* hvrcluster activateオペレーション関連 */
struct hvr_t_ioctl_cluster_activate_enter {
	int	line_num;
};

struct hvr_t_ioctl_cluster_activate_host_count_err {
	int	line_num;
	int	valid_host_count;
	int	max_host_count;
	int	self_host_found_count;
};

struct hvr_t_ioctl_cluster_activate_conn_count_err {
	int	line_num;
	int	valid_host_count;
	int	max_host_count;
	int	self_host_found_count;
	int	connection_per_host;
};

struct hvr_t_ioctl_cluster_activate_init_host_err {
	int	line_num;
	char	hostname[HVR_MAX_HOSTNAME + 1];
	int hostname_len;
	char ip_addr[HVR_MAX_IPADDR + 1];
	int 	udp_port;				/*P1010121*/
	int 	tcp_srcport;				/*P1010121*/
	int 	tcp_dstport;				/*P1010121*/
	char	ha_mon_name[HVR_MAX_HA_MON_NAME + 1];	/*P1020768*/
	int	ha_mon_name_len;			/*P1020768*/
};

struct hvr_t_ioctl_cluster_activate_init_conn_err {
	int	line_num;
	int	rc;
	struct hvr_connection * conn;
	struct hvr_host * host_local;
	struct hvr_host * host_remote;
};

struct hvr_t_ioctl_cluster_activate_ret {
	int	line_num;
	int	cmd;
	int	type;
	int	arg_rc;
	int	rc;
};
struct hvr_t_ioctl_cluster_activate_init_host_ret {
	int	line_num;
	int	rc;
	char	name[HVR_PARAM_MAX_NAME + 1];
	int	val;
	char	val_str[HVR_MAX_IPADDR + 1];
};
/*P1021411 begin*/
struct hvr_t_ioctl_cluster_activate_ready_s_ret {
	char hostname[HVR_MAX_HOSTNAME + 1];
	int line_num;
	int rc;
	int pre_seqno;
	int pre_clst_stat;
};
/*P1021433 delete*/
/*P1021411 end*/

/* hvrcluster deactivateオペレーション関連 */
struct hvr_t_ioctl_cluster_deactivate_enter {
	int	line_num;
};

struct hvr_t_ioctl_cluster_deactivate_ret {
	int	line_num;
	int	cmd;
	int	type;
	int	arg_rc;
	int	rc;
};

/* hvrcluster statusオペレーション関連 */
struct hvr_t_ioctl_cluster_status_enter {
	int line_num;
};

struct hvr_t_ioctl_cluster_status_ret {
	int	line_num;
	int	cmd;
	int	type;
	int	arg_rc;
	int	rc;
};

/* hvrcluster listオペレーション関連 */
struct hvr_t_ioctl_cluster_list_enter {
	int line_num;
};

struct hvr_t_ioctl_cluster_list_ret {
	int	line_num;
	int	cmd;
	int	type;
	int	arg_rc;
	int	rc;
};
/*P1021203 begin*/
/* hvrcluster reconnectオペレーション関連 */
struct hvr_t_ioctl_cluster_reconnect_enter {
	int	line_num;
};

struct hvr_t_ioctl_cluster_host_conn_init_enter {
	int	line_num;
};

struct hvr_t_ioctl_cluster_host_count_err {
	int	label;
	int	line_num;
	int	valid_host_count;
	int	max_host_count;
	int	self_host_found_count;
};

struct hvr_t_ioctl_cluster_conn_count_err {
	int	line_num;
	int	valid_host_count;
	int	max_host_count;
	int	self_host_found_count;
	int	connection_per_host;
};

struct hvr_t_ioctl_cluster_init_host_err {
	int	line_num;
	char	hostname[HVR_MAX_HOSTNAME + 1];
	int hostname_len;
	char ip_addr[HVR_MAX_IPADDR + 1];
	int 	udp_port;
	int 	tcp_srcport;
	int 	tcp_dstport;
	char	ha_mon_name[HVR_MAX_HA_MON_NAME + 1];
	int	ha_mon_name_len;
};

struct hvr_t_ioctl_cluster_host_priority_err {
	int	line_num;
};

struct hvr_t_ioctl_cluster_init_conn_err {
	int	line_num;
	int	rc;
	struct hvr_connection * conn;
	struct hvr_host * host_local;
	struct hvr_host * host_remote;
};

struct hvr_t_ioctl_cluster_reconnect_ret {
	int	line_num;
	int	cmd;
	int	type;
	int	arg_rc;
	int	rc;
};

/*P1021262 begin*/
struct hvr_t_ioctl_cluster_reconnect_end_ent {
	int	line_num;
};

struct hvr_t_ioctl_cluster_reconnect_end_err {
	int	label;
	int	line_num;
	int	rc;
};

struct hvr_t_ioctl_cluster_reconnect_end_ret {
	int	line_num;
};
/*P1021262 end*/
/*P1021304 begin*/
struct hvr_t_ioctl_cluster_no_host_err {
	int	line_num;
	int	rc;
	char	host_name[HVR_MAX_HOSTNAME + 1];
};
/*P1021304 end*/

struct hvr_t_cluster_host_conn_init_err {
	int	line_num;
	int	rc;
};
/*P1021203 end*/
/*P1021516 begin*/
struct hvr_t_cluster_reconnect_dsm_err {
	int	line_num;
	int	rc;
	char	host_name[HVR_MAX_HOSTNAME + 1];
};
/*P1021516 end*/

/*P1021557 begin*/
struct hvr_t_tcp_send_check_err {
	int	line_num;
	int	rc;
	int	result;
};
/*P1021557 end*/

/*P1021083 begin*/
struct hvr_t_cluster_limited_param {
	char	name[HVR_PARAM_MAX_NAME + 1];
	int	val;
};
/*P1021083 end*/

/*P1021194 begin*/
struct hvr_t_ioctl_rpl_mng_io_timeout_err {
	int label;
	struct hvr_vol_device *hvdev;
	int hvdev_type;
	int rc;
};
/*P1021194 end*/

/* hvr_ioctl_vol.c */
struct hvr_t_ioctl_vol_enter {		/*P1010119*/
	int line_num;
};

struct hvr_t_ioctl_vol_cpy_err {	/*P1010119*/
	int	line_num;
	int	rc;
	int	cp_rc;
};

struct hvr_t_ioctl_vol_type_err {	/*P1010119*/
	int	line_num;
	int	rc;
	int	arg_rc;
	int	device_type;
};

struct hvr_t_ioctl_vol_ret {		/*P1010119*/
	int	line_num;
	int	cmd;
	int	type;
	int	arg_rc;
	int	rc;
};

/*P1010119 begin */
struct hvr_t_ioctl_vol_arg_type_err {
	int	line_num;
	int	rc;
	int	type;
};

struct hvr_t_ioctl_vol_cluster_stat_err {
	int	line_num;
	int	rc;
	int	clst_stat;
};

struct hvr_t_ioctl_vol_novdev_err {
	int	line_num;
	int	rc;
	char	hvdev_alias_name[HVR_MAX_ALIASNAME + 1];
};

struct hvr_t_ioctl_vol_main_err {
	int	line_num;
	int	rc;
	int	main_rc;
	int	arg_type;
	char	hvdev_alias_name[HVR_MAX_ALIASNAME + 1];
};
/*P1010119 end */
/*P1020848 begin*/
struct hvr_t_ioctl_vol_set_update{
	int line_num;
	int rc;
};

struct hvr_t_ioctl_vol_set_delete {
	int line_num;
	int rc;
	int vdev_id;
};
/*P1020848 end*/
/*P1020785 begin*/
struct hvr_t_ioctl_vol_conn_stat_err {
	int	line_num;
	int	rc;
	char	host_name[HVR_MAX_HOSTNAME + 1];
	int	conn_stat;
};
/*P1020785 end*/
/* hvr_ioctl_devctl.c */
struct hvr_t_ioctl_devctl_blockade_enter {
	int	line_num;
};

struct hvr_t_ioctl_devctl_blockade_ret {
	int	line_num;
	int	cmd;
	int	type;
	int	arg_rc;
	int	rc;
};

struct hvr_t_ioctl_devctl_cpy_err {
	int	line_num;
	int	rc;
	int	cp_rc;
};

struct hvr_t_ioctl_devctl_type_err {
	int	line_num;
	int	rc;
	int	type;
};

struct hvr_t_ioctl_devctl_cluster_stat_err {
	int	line_num;
	int	rc;
	int	clst_stat;
};

struct hvr_t_ioctl_devctl_novdev_err {
	int	line_num;
	int	rc;
	char	hrdev_repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
};

struct hvr_t_ioctl_devctl_blockade_main_err {
	int	line_num;
	int	rc;
	int	main_rc;
	int	arg_type;
	int	clst_stat;				/*P1021411*/
	char	hrdev_repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
};

struct hvr_t_ioctl_devctl_unblockade_main_err {
	int	line_num;
	int	rc;
	int	main_rc;
	int	arg_type;
	int	clst_stat;				/*P1021411*/
	char	hrdev_repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
};

/*P1021193 begin*/
struct hvr_t_devctl_unblockade_main_err {
	int	line_num;
	struct hvr_rpl_device	*hrdev;
	int	rc;
	int	self_blkd;
	int	dsm_blkd;
	int	activity;
	int	rpl_status;
	int	rpl_count;
};

struct hvr_t_devctl_unblk_conv_dirty_to_bitmap_err {
	int	line_num;
	struct hvr_rpl_device	*hrdev;
	int	rc;
	int	drec_num;
};
/*P1021193 end*/

/* hvr_dsm.c */
struct hvr_t_dsm_log {
	int	level;
	char	function[HVR_MAX_FUNCNAME];
	int	line_num;
	char	short_msg[HVR_MAX_SHORT_MSG];
};

struct hvr_t_dsm_log_lock {
	int	level;
	char	function[HVR_MAX_FUNCNAME];
	int	line_num;
	int	parent_type;
	int	parent_seqno;
	int	write_lock_id;
	int	current_log;
	int	write_lock;
	int	read_locks;
	int	preserved_write_lock;
	int	recv_count;
	char	short_msg[HVR_MAX_SHORT_MSG];
};

/*P1021203 begin*/
struct hvr_t_dsm_recv_enter {
	int	line_num;
};
struct hvr_t_dsm_recv_ret {
	int	rc;
	int	line_num;
};
struct hvr_t_dsm_recv_err {
	int	rc;
	int	line_num;
};
struct hvr_t_dsm_recv_cluster_lock_chk_ret {
	int	rc;
	int	line_num;
	int	self_cluster_force_lock;
	int	self_cluster_write_lock;
	int	self_cluster_read_locks;
	int	self_cluster_preserved_write_lock;
	int	other_cluster_force_lock;
	int	other_cluster_write_lock;
	int	other_cluster_read_locks;
	int	other_cluster_preserved_write_lock;
};
struct hvr_t_dsm_recv_rdev_lock_chk_ret {
	int	rc;
	int	line_num;
};
struct hvr_t_dsm_recv_rdev_lock_chk_err {
	int	rc;
	int	line_num;
	char	self_repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
	int	self_rdev_force_lock;
	int	self_rdev_write_lock;
	int	self_rdev_read_locks;
	int	self_rdev_preserved_write_lock;
	char	other_repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
	int	other_rdev_force_lock;
	int	other_rdev_write_lock;
	int	other_rdev_read_locks;
	int	other_rdev_preserved_write_lock;
};
struct hvr_t_dsm_recv_cluster_meta_data_chk_ret {
	int	rc;
	int	line_num;
};
struct hvr_t_dsm_recv_cluster_meta_data_chk_err {
	int	rc;
	int	line_num;
	int	self_cluster_force_lock;
	int	self_seqno;
	int	other_cluster_force_lock;
	int	other_seqno;
};
struct hvr_t_dsm_recv_rdev_meta_data_chk_ret {
	int	rc;
	int	line_num;
};
struct hvr_t_dsm_recv_rdev_meta_data_chk_err {
	int	rc;
	int	line_num;
	char	self_repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
	int	self_rdev_force_lock;
	int	self_rdev_rpl_split;
	int	self_seqno;
	int	self_rpl_count;
	char	other_repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
	int	other_rdev_force_lock;
	int	other_rdev_rpl_split;
	int	other_seqno;
	int	other_rpl_count;
};
struct hvr_t_dsm_recv_data_ret {
	int	rc;
	int	line_num;
};
struct hvr_t_dsm_recv_data_err {
	int	rc;
	int	line_num;
};
struct hvr_t_reconnect_recovery_dsm_rdev_err {
	int	rc;
	int	line_num;
	char	repli_name[HVR_MAX_REPLI_DEVICENAME + 1];	/*P1021278*/
};
/*P1021203 end*/
struct hvr_t_dsm_recv_meta_data_init_err {			/*P1021301*/
	int	rc;						/*P1021301*/
	int	line_num;					/*P1021301*/
	char	hostname[HVR_MAX_HOSTNAME + 1];			/*P1021301*/
};								/*P1021301*/
/*P1021475 begin*/
struct hvr_t_dsm_recv_cluster_state_chk_ret {
	int	rc;
	int	line_num;
	enum hvr_cluster_stat	self_clst_stat;
	enum hvr_cluster_stat	other_clst_stat;
};
/*P1021475 end*/
/* hvr_replication_device.c */
struct hvr_t_reg_vol_device_enter {
	int line_num;
};

struct hvr_t_reg_vol_device_ret {
	int line_num;
	struct hvr_vol_device *hvdev;
};

struct hvr_t_reg_vol_device_err {
	int line_num;
	int size;
	int rc;
	int partition;				/*P1010479*/
	char serial[HVR_MAX_VOLUME_ID + 1];			/*P1021245*/
	struct hvr_vol_device *hvdev;
};

struct hvr_t_create_rpl_device_enter {
	int line_num;
};

struct hvr_t_create_rpl_device_ret {
	int line_num;
	struct hvr_rpl_device *hrdev;
};

struct hvr_t_create_rpl_device_err {
	int line_num;
	int size;
	int rc;
	struct hvr_rpl_device *hrdev;
};

struct hvr_t_set_vdev_enter {
	int line_num;
	struct hvr_vol_device *hvdev;
	int type;
};

struct hvr_t_set_vdev_ret {
	int line_num;
	struct hvr_vol_device *hvdev;
	int vdev_id;
};

struct hvr_t_set_vdev_err {
	int line_num;
	int rc;
	struct hvr_vol_device *hvdev;
	int vdev_id;
};

/*P1010438 begin*/
struct hvr_t_get_alias_cnt_for_vdev {
	int	line_num;
	int	rc;
};

/*P1010438 end*/

struct hvr_t_unset_vdev_enter {
	int line_num;
	struct hvr_vol_device *hvdev;
	int type;
};

struct hvr_t_unset_vdev_ret {
	int line_num;
};

struct hvr_t_unset_vdev_err {
	int line_num;
	int rc;
};

struct hvr_t_set_rdev_enter {
	int line_num;
	struct hvr_rpl_device *hrdev;
	int rdev_id;
};

struct hvr_t_set_rdev_ret {
	int line_num;
	struct hvr_rpl_device *hrdev;
	int rdev_id;
};

struct hvr_t_set_rdev_err {
	int line_num;
	int rc;
	struct hvr_rpl_device *hrdev;
	struct hvr_dsm_rdev *dsm_rdev;
};

struct hvr_t_unset_rdev_enter {
	int line_num;
	struct hvr_rpl_device *hrdev;
};

struct hvr_t_unset_rdev_ret {
	int line_num;
};

struct hvr_t_unset_rdev_err {
	int line_num;
	int rc;
};

struct hvr_t_config_rpl_device_enter {
	int line_num;
	struct hvr_vol_device *hvdev1;
	struct hvr_vol_device *hvdev2;
};

struct hvr_t_config_rpl_device_ret {
	int line_num;
	struct hvr_rpl_device *hrdev;
	char rpl_dev_name[HVR_MAX_REPLI_DEVICENAME + 1];
};

struct hvr_t_config_rpl_device_err {
	int line_num;
	int rc;
};

struct hvr_t_unconfig_rpl_device_enter {
	int line_num;
	struct hvr_rpl_device *hrdev;
};

struct hvr_t_unconfig_rpl_device_ret {
	int line_num;
	int rc;
};

struct hvr_t_unconfig_rpl_device_err {
	int line_num;
	int rc;
};

struct hvr_t_search_lowest_sector_enter {
	int line_num;
};

struct hvr_t_search_lowest_sector_ret {
	int line_num;
	struct block_device *bdev_part;
};

struct hvr_t_search_lowest_sector_err {
	int line_num;
};

/*P1021520 begin */
struct hvr_t_blkdev_get_timeout_err {
	int line_num;
	char path[PATH_MAX];
	unsigned int timeout_ms;
	int rc;
};
/*P1021520 end */

/* hvr_replication_request.c */

struct hvr_t_rpl_dev_queue_rq_ret {
	int				line_num;		/*P1020911*/
	struct blk_mq_hw_ctx		*hw_ctx;
	struct blk_mq_queue_data	*qd;
	struct request_queue		*req_q;
	unsigned long			flag;			/*P1020911*/
	struct request			 *req;
	unsigned int			ioseq;			/*P1020911*/
	int				rq_direction;		/*P1020911*/
	unsigned long long		sector;			/*P1020911*/
	unsigned long			nr_sectors;		/*P1020911*/
	unsigned long			cmd_flags;		/*P1020911*/
	unsigned long			rq_flags;		/*P1020911*/
};

struct hvr_t_rpl_dev_queue_rq_interr {
	int				line_num;
	int				rc;			/*P1020911*/
	struct request_queue		*req_q;
	unsigned long			flag;
	struct request			*req;			/*P1020911*/
	int				rq_direction;		/*P1020911*/
	unsigned long long		sector;			/*P1020911*/
	unsigned long			nr_sectors;		/*P1020911*/
	unsigned long			cmd_flags;		/*P1020911*/
	unsigned long			rq_flags;		/*P1020911*/
};

/*P1021040 begin*/
struct hvr_t_check_bitmap_diff_thold_err {
	struct hvr_vol_device	*hvdev;
	struct hvr_rpl_device	*hrdev;
	int			line_num;
};
/*P1021040 end*/

struct hvr_t_alloc_rpl_cmnd_err {
	struct request *req;
	struct hvr_rpl_device *hrdev;
};

struct hvr_t_prep_rq_ioerr {
	int label;							/*P1020483*/
	struct hvr_rpl_device	*hrdev;
	unsigned char	self_blockade;				/*P1021244*/
	unsigned char	blockade;
	unsigned char	io_cancel;
	int	activity;
	unsigned long long	cmd_flags;
	int	open_count;
	int	direction;
	int	acc_status;
	int	rplmng_io_part;					/*P1020483*/
};

struct hvr_t_rq_setup_and_issue_io_enter {
	struct request *req;
};

struct hvr_t_issue_write_local_work_err {		/*P1010548*/
	int label;					/*P1010548*/
	struct hvr_rpl_device *hrdev;			/*P1010548*/
	struct hvr_rpl_cmnd *rpl_cmnd;			/*P1010548*/
	int rc;						/*P1010548*/
};							/*P1010548*/

struct hvr_t_complete_write_rpl_cmnd_on_primary {
	struct request *req;
};

/* hvr_udp_transport.c */
struct hvr_t_send_request_internal {
	
};

struct hvr_t_vol_write_remote {

};

struct hvr_t_s_recv_wdata_seg_work_interr {
	int line_num;
};

struct hvr_t_s_recv_wdata_cmpl_work_interr {
	int line_num;
};

struct hvr_t_s_recv_mngdata_seg_work_interr {
	int line_num;
};

/*P1020732 begin*/
struct hvr_t_proc_rplmng_upd_done {
	int label;
	int rc;
	int blk_status;
};
/*P1020732 end*/

struct hvr_t_s_process_rcmnd_work {			/*P1020656*/
	int label;
	struct hvr_rpl_cmnd *rpl_cmnd;
	unsigned int completed_ioseq;
	unsigned int  ioseq;
	int  rpl_complete_io;
	char rpl_name[HVR_MAX_REPLI_DEVICENAME + 1];
};

/*P1020656 begin */
struct hvr_t_s_process_rcmnd_work_err {
	int line_num;
	int rc;
};
/*P1020656 end */

struct hvr_t_recv_wdata_seg_enter {
/*P1020855 begin*/
	unsigned int ioseq;
	struct hvr_rpl_cmnd *pri_rcmnd;
	unsigned int nr_pkt;
	unsigned int pkt_seqno;
/*P1020855 end*/
};

struct hvr_t_recv_wdata_seg_ret {
	int line_num;
	int rc;
};

struct hvr_t_recv_wdata_seg_err {
	int line_num;
	int rc;
	int dev_id;
	int rpl_deleted;
	unsigned int h_ioseq;
	unsigned int rdev_ioseq;
	unsigned int pkt_seqno;			/*P1021032*/
	char rpl_name[HVR_MAX_REPLI_DEVICENAME + 1];
};

struct hvr_t_recv_wdata_seg_status_err {
	int line_num;
	int rc;
	int rpl_status;
	int activity;
	char rpl_name[HVR_MAX_REPLI_DEVICENAME + 1];
};

struct hvr_t_recv_wdata_seg_bm_err {
	int line_num;
	int rc;
	char rpl_name[HVR_MAX_REPLI_DEVICENAME + 1];
	int pkt_seqno;
	char bitmap[64 + 1];	/* 512bits -> 64bytes */
};

struct hvr_t_recv_wdata_cmpl_enter {
	int line_num;
};

struct hvr_t_recv_wdata_cmpl_ret {
	int line_num;
	int rc;
};

struct hvr_t_recv_wdata_cmpl_err {
	int line_num;
	int rc;
	int dev_id;
	int rpl_deleted;
	unsigned int h_ioseq;
	unsigned int rdev_ioseq;
	unsigned int rcmnd_ioseq;
	char rpl_name[HVR_MAX_REPLI_DEVICENAME + 1];
};

struct hvr_t_recv_mngdata_seg_enter {
	int line_num;
};

struct hvr_t_recv_mngdata_seg_ret {
	int line_num;
	int rc;
};

struct hvr_t_recv_mngdata_seg_err {
	int line_num;
	int rc;
	int dev_id;
	int rpl_deleted;
	unsigned int h_ioseq;
	unsigned int rdev_ioseq;
	unsigned int rcmnd_ioseq;
	unsigned int rplpmg_seqno;
	unsigned int completed_ioseq;
	char rpl_name[HVR_MAX_REPLI_DEVICENAME + 1];
};

struct hvr_t_recv_mngdata_seg_seq {
	int line_num;
	int type;
	unsigned int h_ioseq;				/*P1020732*/
	unsigned int rplpmg_seqno;
	unsigned int completed_ioseq;
	char rpl_name[HVR_MAX_REPLI_DEVICENAME + 1];
};

/* hvr_hvrdl_subr.c */
struct hvr_t_alloc_dirty_resource_exit {
	struct hvr_rpl_device *hrdev;
	unsigned char	label;
	int	alloc_size;
	int	alloc_num;
	int	rc;
};

struct hvr_t_alloc_dirty_mng_exit {
	struct hvr_rpl_device *hrdev;
	int	alloc_size;
	int	rc;
};

struct hvr_t_alloc_diff_bitmap_resource_exit {
	struct hvr_rpl_device *hrdev;
	int	alloc_size;
	int	rc;
};

struct hvr_t_dirty_mng_renew_interr {
	struct hvr_rpl_device	*hrdev;
	unsigned long long	start_lba;
	unsigned long long	end_lba;
};	

struct hvr_t_write_diff_bitmap_interr {
	struct hvr_rpl_device	*hrdev;
	int			label;
	unsigned long long	sector;
	unsigned long long	nr_sectors;
	int			cur_bit_off;
	int			cur_byte_off;
};

struct hvr_t_clone_req_and_try_issue_err {
	int label;
	struct hvr_rpl_device *hrdev;
	struct request *req;
	struct hvr_rpl_cmnd *rpl_cmnd;
	struct hvr_vol_device *hvdev;
	int rc;

};

struct hvr_t_clone_req_and_try_issue {
	struct hvr_rpl_device *hrdev;
	struct hvr_vol_device *hvdev;		/*P1020843*/
	struct hvr_rpl_cmnd *rpl_cmnd;
	struct request *req;			/*P1020843*/
	struct request *clone_req;		/*P1020843*/
};

struct hvr_t_setup_request_for_retry_err {
	int label;
	unsigned int ioseq;
	struct hvr_rpl_device *hrdev;
	struct request *req;
	struct hvr_rpl_cmnd *rcmnd;
	struct hvr_vol_device *hvdev;
	int rc;
};


/* hvr_rpl_timer.c */
struct hvr_t_add_timer_interr {
	int label;
	int arg_timer_type;
	struct hvr_rpl_cmnd *cmnd;
	int status;
	unsigned long long timer_fn;
};

struct hvr_t_add_timer {
	int label;
	int arg_timer_type;
	struct hvr_rpl_cmnd *cmnd;
	int status;
	unsigned long long timer_fn;
};

struct hvr_t_delete_timer_interr {
	int label;
	int arg_timer_type;
	struct hvr_rpl_cmnd *cmnd;
	int status;
	unsigned long long timer_fn;
};

struct hvr_t_delete_timer {
	int label;
	int arg_timer_type;
	struct hvr_rpl_cmnd *cmnd;
	int status;
	unsigned long long timer_fn;
};

struct hvr_t_s_timer_cancel_enter {
	int line_num;
};

struct hvr_t_s_timer_cancel_ret {
	int line_num;
};

/*P1021001 begin*/
struct hvr_t_s_local_io_timeout {
	int label;
	struct hvr_rpl_device	*hrdev;
	int			mrmng_update_done;
	struct hvr_rpl_cmnd	*rcmnd;
	int			type;
	int			rpl_id_local;
	unsigned int		ioseq;
	int			complete_io;
	struct request		*req_local;
};
/*P1021001 end*/

struct hvr_t_s_bm_io_timeout_enter {
	int line_num;
};

struct hvr_t_s_bm_io_timeout_ret {
	int line_num;
	unsigned int is_bm_full;	/*P1021032*/
	int s_tm_retry_bm_io_cur_count;	/*P1021032*/
	unsigned long current_time;	/*P1021032*/
	unsigned long retryout_time;	/*P1021032*/
};

struct hvr_t_s_bm_io_timeout_err {
	int line_num;
	int rpl_io_complete;
};

/*P1021001 begin*/
struct hvr_t_s_rpl_iodone_timeout {
	int label;
	struct hvr_rpl_device	*hrdev;
	struct hvr_rpl_cmnd	*rcmnd;
	unsigned int		ioseq;
	int			rpl_complete_io;
	struct request		*req_local;
	unsigned long		cmd_flags;
	int			req_op;
	unsigned char		retries;
	unsigned short		status;
};
/*P1021001 end*/

/*P1021069 begin*/
struct hvr_t_rpl_mng_io_timeout {
	int label;
	struct hvr_rpl_cmnd	*rcmnd;
	struct request		*req_local;
};
/*P1021069 end*/

struct hvr_t_cancel_tm_and_free_rpl_cmnd_work_enter {
	int line_num;
};

struct hvr_t_cancel_tm_and_free_rpl_cmnd_work_ret {
	int line_num;
	int pkt_count;		/*P1021250*/
	int ioseq;		/*P1021250*/
	int nr_pkts;		/*P1021250*/
	int pkt1_processed_cnt;	/*P1021250*/
};

struct hvr_t_cancel_tm_and_free_rpl_cmnd_work_err {
	int line_num;
	struct hvr_rpl_cmnd *rcmnd;
	int rcmnd_refcount;
};

struct hvr_t_cancel_tm_and_free_rpl_cmnd_work_force_enter {
	int line_num;
};

struct hvr_t_cancel_tm_and_free_rpl_cmnd_work_force_ret {
	int line_num;
};

struct hvr_t_end_p_local_rq {				/*P1021041*/
	int label;
	struct request *local_req;
	int blk_status;
	//blk_status_t blk_status;
	struct hvr_rpl_cmnd *rpl_cmnd;
	int rpl_id_local;
};

/*P1020910 begin*/
struct hvr_t_try_complete_req_err {
	/* hvr_t_try_complete_reqと定義を合わせること */
	struct hvr_rpl_cmnd *rcmnd;
	struct request *request;
	int arg_type;
	int req_refcnt;
	int rcmnd_refcnt;
	int issue0;
	int issue1;
	int complete0;
	int complete1;
	int canceled0;
	int canceled1;
	int pkt2_complete;
	int blk_sts;
	int blk_sts_l;
	int blk_sts_r;
	struct hvr_rpl_device *hrdev;
	unsigned int ioseq_no_use;
	unsigned int ioseq;
};

struct hvr_t_try_complete_req {
	/* hvr_t_try_complete_req_errと定義を合わせること */
	struct hvr_rpl_cmnd *rcmnd;
	struct request *request;
	int arg_type;
	int req_refcnt;
	int rcmnd_refcnt;
	int issue0;
	int issue1;
	int complete0;
	int complete1;
	int canceled0;
	int canceled1;
	int pkt2_complete;
	int blk_sts;
	int blk_sts_l;
	int blk_sts_r;
	struct hvr_rpl_device *hrdev;
	unsigned int ioseq_no_use;
	unsigned int ioseq;
};
/*P1020910 end*/

/*P1021130 begin*/
struct hvr_t_restart_repli_blkio {
	struct hvr_rpl_device *hrdev;
};
/*P1021130 end*/

/*P1021400 begin*/
struct hvr_t_io_suspend_dup {
	struct hvr_rpl_device *hrdev;
};

struct hvr_t_io_restart_dup {
	struct hvr_rpl_device *hrdev;
};
/*P1021400 end*/

struct hvr_t_dec_rcmnd_refcount_interr {
	int label;
	struct hvr_rpl_device *hrdev;
	struct hvr_rpl_cmnd *rcmnd;
};

struct hvr_t_inconsistent_policy {
	struct hvr_rpl_device *hrdev;
	int inconsistent_policy;
};

struct hvr_t_rpl_mng_issue_io_err {
	int label;
	struct hvr_rpl_device *hrdev;
	struct hvr_vol_device	*hvdev;
	unsigned long long lba;
	char *buffer;						/*P1020863*/
	unsigned int	buffer_size;
	int direct;
	struct request_queue *rq;
	struct request	*req;
	int ret;
};

struct hvr_t_setup_request_single_page_err {
	int label;
	struct hvr_vol_device	*hvdev;
	struct hvr_rpl_cmnd *rcmnd;
	unsigned long long lba;
	char *buffer;
	unsigned int	buffer_size;
	int direct;
	struct request	*req;
	struct bio	*bio;
	int ret;
};

struct hvr_t_rpl_complete {
	struct request *req;
	struct hvr_rpl_cmnd *rcmnd;
};

struct hvr_t_rpl_complete_interr {
	int label;
	struct request *req;
	struct hvr_rpl_cmnd *rcmnd;
	struct hvr_rpl_cmnd *prev_rcmnd;
	
};

/*P1020803 begin*/
struct hvr_t_rpl_complete_hab_disable_err {
	struct hvr_rpl_device *hrdev;
	struct request *req;
	struct hvr_rpl_cmnd *rcmnd;
	unsigned int ioseq;
	unsigned long long sector;
	unsigned long nr_sectors;
	int blk_status_rpl;
	int blk_status_loc;
	int blk_status_rem;
};
/*P1020803 end*/

struct hvr_t_s_decide_retry_type_local_interr {
	int label;
	struct hvr_rpl_device *hrdev;
	struct hvr_rpl_cmnd *rpl_cmnd;
	int s_tm_local_io_status;
	int retry_count;
	int max_retry_count;
};

struct hvr_t_end_s_local_rq {
	int label;
	struct request *local_req;
	int blk_status;
	//blk_status_t blk_status;
	struct hvr_rpl_cmnd *rpl_cmnd;
	int rpl_id_local;
	unsigned int completed_ioseq;
	int seq;
	int rpl_io_complete;
	int max_retry_count;
	int retry_count;
};

/*P1020732 begin*/
struct hvr_t_end_s_local_rplmng_rq {
	int label;
	char rpl_name[HVR_MAX_REPLI_DEVICENAME + 1];	/*P1020922*/
	struct hvr_rpl_device *hrdev;			/*P1020922*/
	struct request *local_req;
	int blk_status;
	struct hvr_rpl_cmnd *rpl_cmnd;
	int rpl_id_local;
	unsigned int completed_ioseq;
	int seq;
/*P1020922 delete*/
};
/*P1020732 end*/

struct hvr_t_p_sec_iodone_timeout {
	int label;
	int rc;					/*P1020732*/
/*P1021001 begin*/
	struct hvr_rpl_device	*hrdev;
	struct hvr_rpl_cmnd	*rcmnd;
	unsigned int		ioseq;
	int			p_pkt2_complete;
	int			p_io_cancel_flag_remote;
	struct request		*p_req_rpl;
	unsigned long		cmd_flags;
	int			req_op;
	unsigned char		retries;
	unsigned short		status;
/*P1021001 end*/
};

struct hvr_t_p_local_io_timeout {				/*P1020951*/
	int label;
/*P1021001 begin*/
	struct hvr_rpl_device	*hrdev;
	int			mrmng_update_done;
	struct hvr_rpl_cmnd	*rcmnd;
	int			type;
	int			rpl_id_local;
	unsigned int		ioseq;
	int			complete_io;
	struct request		*req_local;
/*P1021001 end*/
};

struct hvr_t_io_cancellation_repli {
	int label;
};

struct hvr_t_p_sec_error_handle {
	int line_num;
	struct hvr_rpl_cmnd *rcmnd;
	struct hvr_rpl_device *hrdev;
};

/*P1021001 begin*/
struct hvr_t_decide_retry_type_local {
	int			label;
	struct hvr_rpl_device	*hrdev;
	struct hvr_rpl_cmnd	*rcmnd;
	int			rpl_id_local;
	int			retry_io_count;
	int			max_retry_io_count;
	unsigned long long	retryout_time;
	struct request		*req_local;
	unsigned long		cmd_flags;
	int			req_op;
	unsigned char		retries;
	unsigned short		status;
	unsigned long long	jiffies;
};
/*P1021001 end*/

struct hvr_t_decide_retry_type_remote {
	int label;
/*P1021001 begin*/
	struct hvr_rpl_device *hrdev;
	unsigned char io_cancel;
	struct hvr_rpl_cmnd *rcmnd;
	int rpl_id_pair;
	unsigned long long retryout_time;
	unsigned long long jiffies;
/*P1021001 end*/
};

struct hvr_t_free_rpl_cmnd_work_interr {
	int label;
	struct hvr_rpl_cmnd *rcmnd;
	struct hvr_rpl_device *hrdev;
};

struct hvr_t_cancel_timer_and_free_rpl_cmnd_work_err {
	int line_num;
	struct hvr_rpl_cmnd *rcmnd;
	int rcmnd_refcount;
};

struct hvr_t_update_mrmng_work {
	int label;
	struct hvr_rpl_device *hrdev;
	struct hvl_rpl_cmnd *rcmnd;
};

/*P1020732 begin*/
struct hvr_t_p_sec_io_timeout_check_com_cb {
	int label;
	struct hvr_rpl_device *hrdev;
	struct hvr_rpl_cmnd *rcmnd;
	int result;
	int rinf;
};
struct hvr_t_p_sec_io_timeout_dev_stale_cb {
	int label;
	struct hvr_rpl_device *hrdev;
	int result;
	int rinf;
	int rc;
};
struct hvr_t_ha_mon_req_check_com {
	int label;
	int rc;
};
struct hvr_t_ha_mon_req_dev_stale {
	int label;
	int rc;
};

struct hvr_t_read_rplmng_and_init_stale {
	struct hvr_rpl_device *hrdev;
	int label;
	int rc;
};
/*P1020732 end*/

/*P1021118 begin*/
struct hvr_t_bitmap_upd_split_work {
	int label;
	struct hvr_rpl_device *hrdev;
	struct hvl_rpl_cmnd *rcmnd;
};
/*P1021118 end*/

struct hvr_t_recv_worker_err {
	int label;
	char *recvpkt;
	char *chdr;
	char *pages;
	int rxlen;
};

struct hvr_t_proc_recvpkt_worker {
	int label;
	char *hdr;
	char *pages;
	char *conn;
	char *fn;
	char pkt_type;

};

/*P1021291 begin*/
struct hvr_t_recv_pkt_count_underflow {
	int line_num;
	int pkt_count;
	struct hvr_rpl_device *hrdev;
	struct hvr_rpl_cmnd *rcmnd;
	unsigned int ioseq;
	int nr_pkts;
	int pkt1_processed_cnt;
	int loop_count;
};
/*P1021291 end*/

struct hvr_t_sendmsg_work_on {
	int label;
	char *task;
	char *task_fn;
	int th_status;
};

struct hvr_t_run_tcp_listener {
	int label;
	int bind_err;
	int task;
};

struct hvr_t_tcp_listener_worker_err {
	int label;
	int rc;
	char *scok;
/*P1021420 delete*/
};

struct hvr_t_tcp_receiver_worker {
	int label;
	int rc;
	int len;
	int reslen;
	int connid;			/*P1010658*/
};

struct hvr_t_tcp_resp_receiver_worker {
	int label;
	int rc;
	int len;
	int reslen;
	int connid;			/*P1010627*/
};

struct hvr_t_tcp_sender_work {
	int label;
	char *conn;
	int conn_id;
	int rc;
	int tcp_send_state;		/*P1021359*/
};

struct hvr_t_tcp_sendope {
	int label;
	int len;
	int reslen;
};

/*P1010448 begin*/
struct hvr_t_tcp_create_recv_thread {
	int label;
	char *conn;
	int conn_id;
};

struct hvr_t_tcp_connect_host {
	int label;
	char *conn;
	int conn_id;
	int rc;
};
/*P1010448 end*/
/*P1021203 begin*/
/*P1021260 delete*/

struct hvr_t_cluster_set_conn_ready_err {
	int line_num;
	int label;
	char *conn;
	char *payload;
	int rc;
};
/*P1021203 end*/

/*P1021398 begin*/
struct hvr_t_cluster_change_state_succ {
	int change_id;			/*P1021447*/
	int conn_kind;			/*P1021447*/
	int current_state;		/*P1021447*/
	int next;			/*P1021447*/
	int label;
	int line_num;
	int mode;
	int sock_state;
	int err_flag;
	int no_change_state_flag;
};

struct hvr_t_cluster_change_state_err {
	int change_id;			/*P1021447*/
	int conn_kind;			/*P1021447*/
	int current_state;		/*P1021447*/
	int next;			/*P1021447*/
	int label;
	int line_num;
	int mode;
	int sock_state;
	int err_flag;
	int no_change_state_flag;
	int retcode;
};

struct hvr_t_cluster_change_state_req {
	int label;			/*P1021420*/
	int change_id;			/*P1021447*/
	int conn_kind;			/*P1021447*/
	int current_state;		/*P1021447*/
	int next;			/*P1021447*/
	char function[HVR_MAX_FUNCNAME];
	int line_num;
	struct hvr_thread *th;
	struct socket *sock;
};

/*P1021398 end*/

/*P1020087 begin*/
struct hvr_t_tcp_recv_invalid_pkt_err {
	unsigned short pkt_type;
	unsigned int pkt_seqno;
};
/*P1020087 end*/

/*P1021194 begin*/
struct hvr_t_host_disconnect {
	int label;			/*P1020084*/
	struct hvr_connection *conn;
	int already_disconnected;	/*P1021586*/
	char r_hostname[HVR_MAX_HOSTNAME + 1];
	int pre_conn_stat;
	int pre_seqno;
	int pre_clst_stat_loc;
	int pre_clst_stat_glo;
	int pre_conn_pair_stat;
};
/*P1021194 end*/
/*P1021475 begin*/
struct hvr_t_try_establish_all_hosts_enter {
	int line_num;
};
struct hvr_t_try_establish_all_hosts_ret {
	int line_num;
	int rc;
	int is_connect;
};
/*P1021475 end*/

/*P1010122 begin */
/* hvr_hab_main.c */
struct hvr_t_hab_init {
	int			label;
	int			retcode;
};

struct hvr_t_habreg_nodev {
	char	devname[HVR_MAX_DEVNAME];
	int	cgpid;
};

struct hvr_t_habreg_ebusy {
	char	devname[HVR_MAX_DEVNAME];
	int	cgpid_specified;
	int	cgpid_already;
};

struct hvr_t_habreg_already {
	char	devname[HVR_MAX_DEVNAME];
	int	cgpid;
};

struct hvr_t_habreg_hab_online {
	char	devname[HVR_MAX_DEVNAME];
	int	cgpid;
};

struct hvr_t_habunreg_nodev {
	char	devname[HVR_MAX_DEVNAME];
	int	cgpid;
};

struct hvr_t_habunreg_notbelong {
	char	devname[HVR_MAX_DEVNAME];
	int	cgpid;
};

struct hvr_t_habunreg_already {
	char	devname[HVR_MAX_DEVNAME];
	int	cgpid;
};

struct hvr_t_habunreg_hab_online {
	char	devname[HVR_MAX_DEVNAME];
	int	cgpid;
};

struct hvr_t_habch_enter {
	int	cgpid;
	int	status_old;
	int	status_new;
};

struct hvr_t_habch_exit {
	int	cgpid;
	int	status_old;
	int	status_new;
	int	rc;
};

struct hvr_t_habch_wait {
	struct hvr_cgpcntl	*hcgp;
};
/*P1010122 end */
/*P1021397 begin */
struct hvr_t_habch_host_disconnect {
	int			line_num;
	struct hvr_cgpcntl	*hcgp;
	struct hvr_connection	*conn;
};
/*P1021397 end */

/*P1020726 begin */
struct hvr_t_hab_timer {
	struct hvr_cgpcntl	*hcgp;
	unsigned long	jiffies;
	unsigned char	cgpcntl_waiting_flag;
};

struct hvr_t_hab_work_wakeup {
	struct hvr_cgpcntl	*hcgp;
	int	acc_changed_rc;
};

struct hvr_t_habset_succ {
	int	rw_timeout;
	int	disable_timeout;
	int	use_io_cancel;
	int	cgpid;
};

struct hvr_t_hab_online_ret {
	int	line_num;
	struct hvr_rpl_device *hrdev;
	char	hrdev_repli_name[HVR_MAX_DEVNAME];
	int	rc;
};

struct hvr_t_hab_online_enter {
	int	line_num;
};

struct hvr_t_hab_online_main_err {
	int	line_num;
	int	rc;
	int	main_rc;
	int	arg_type;
	char	host_name[HVR_MAX_HOSTNAME + 1];
	char	hrdev_repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
};

struct hvr_t_check_hab_online_inprogress {
	struct hvr_cgpcntl	*hcgp;
	struct hvr_rpl_device	*hrdev;
};	
/*P1020726 end */

/*P1021245 delete*/

struct hvr_t_single_open_cpin {
	unsigned long	uarg;
	int	rc;
};

struct hvr_t_single_open_cpout {
	unsigned long	uarg;
	char		rplname[HVR_MAX_DEVNAME];
	int	rc;
	int	arg_rc;
};

struct hvr_t_single_open_err {
	unsigned long	uarg;
	char		rplname[HVR_MAX_DEVNAME];
	struct		hvr_rpl_device *hrdev;
	int		arg_rc;
	int		line_num;
};

struct hvr_t_repli_mng_ioctl_ret {
	int	line_num;	/*! エラー発生行 */
	int	cmd;		/*! ioctlのコマンドID */
	int	type;		/*! 引数構造体中のtype */
	int	arg_rc;		/*! 引数構造体中のrc */
	int	rc;		/*! ioctlのリターンコード */
	struct hvr_rpl_device	*hredv;
};

struct hvr_t_ioctl_repli_bitmap_io_err {
	int label;
	unsigned long long	io_cur_lba;
	char 			*iobuf_cur;
	int			io_size;
	int			rc_rpl_mng_io;
};

struct hvr_t_repli_sync_main {
	int	line_num;
	int	rc;
	struct hvr_rpl_device *hrdev;
};

struct hvr_t_repli_sync_main_err {
	int	line_num;
	int	rc;
	struct hvr_rpl_device *hrdev;
};

struct hvr_t_ioctl_repli_sync_ret {
	int	line_num;
	int	cmd;
	int	type;
	int	arg_rc;
	int	rc;
	struct hvr_rpl_device	*hrdev;
};

struct hvr_t_send_start_sync {
	int 	line_num;
	int	rc;
};

struct hvr_t_ioctl_repli_userdata_io_read {
	int	line_num;
	int	rc;
	int	blk_status;	/*P1021210*/
	unsigned long long	lba;	/*P1021210*/
};

struct hvr_t_ioctl_repli_userdata_io_write {
	int	line_num;
	int	rc;
	int	blk_status;	/*P1021210*/
	unsigned long long	lba;	/*P1021210*/
};
/*P1021210 begin */
struct hvr_t_ioctl_repli_userdata_async_copy {
	int	line_num;
	int	rc;
	unsigned long long	lba;
};
/*P1021210 end */

struct rpl_t_validity_check_dirty_data_exit {
	int	line_num;
	struct hvr_vol_device	*hvdev;
	unsigned short	record_num;
	unsigned long	record_lba;
	unsigned long	record_length;
};


/*P1010125 begin */
/* hvr_ioctl_param.c */
struct hvr_t_ioctl_setparam_enter {
	int	line_num;
};

struct hvr_t_ioctl_setparam_ret {
	int	line_num;
	int	cmd;
	int	type;
	int	arg_rc;
	int	rc;
};

struct hvr_t_ioctl_setparam_cpy_err {
	int	line_num;
	int	rc;
	int	cp_rc;
};

struct hvr_t_ioctl_setparam_type_err {
	int	line_num;
	int	rc;
	int	type;
};

struct hvr_t_ioctl_setparam_cluster_stat_err {
	int	line_num;
	int	rc;
	int	clst_stat;
};

struct hvr_t_ioctl_setparam_nodev_err {
	int	line_num;
	int	rc;
	char	devname[HVR_MAX_DEVNAME + 1];
};

struct hvr_t_ioctl_setparam_main_err {
	int	line_num;
	int	rc;
	int	main_rc;
	int	arg_type;
	char	devname[HVR_MAX_DEVNAME + 1];
	char	param_name[HVR_PARAM_MAX_NAME + 1];
};
struct hvr_t_ioctl_setparam_dsm_lock_err {
	int	line_num;
	int	rc;
	int	lock_rc;
};
/*P1010125 end */
/*P1020951 begin */
struct hvr_t_setparam_rpl_main_suc {
	int	line_num;
	int	rc;
	struct	hvr_rpl_device *hrdev;
	char	repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
};
struct hvr_t_setparam_rpl_main_err {
	int	line_num;
	int	rc;
	struct	hvr_rpl_device *hrdev;
	char	repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
};
/*P1020951 end */
/*P1010131 begin */
struct hvr_t_ioctl_lsparam_enter {
	int	line_num;
};

struct hvr_t_ioctl_lsparam_ret {
	int	line_num;
	int	cmd;
	int	type;
	int	arg_rc;
	int	rc;
};

struct hvr_t_ioctl_lsparam_cpy_err {
	int	line_num;
	int	rc;
	int	cp_rc;
};

struct hvr_t_ioctl_lsparam_type_err {
	int	line_num;
	int	rc;
	int	type;
};

struct hvr_t_ioctl_lsparam_cluster_stat_err {
	int	line_num;
	int	rc;
	int	clst_stat;
};

struct hvr_t_ioctl_lsparam_nodev_err {
	int	line_num;
	int	rc;
	char	devname[HVR_MAX_DEVNAME + 1];
};

struct hvr_t_ioctl_lsparam_main_err {
	int	line_num;
	int	rc;
	int	main_rc;
	int	arg_type;
	char	devname[HVR_MAX_DEVNAME + 1];
};

struct hvr_t_ioctl_lsparam_dsm_lock_err {
	int	line_num;
	int	rc;
	int	lock_rc;
};
/*P1020951 begin */
struct hvr_t_lsparam_rpl_main_err {
	int	line_num;
	int	rc;
	int	dsm_rc;
	struct	hvr_rpl_device *hrdev;
};
/*P1020951 end */

/*P1021044 begin*/
struct hvr_t_retry_io_local {
	int	label;
	struct	hvr_rpl_device *hrdev;
	struct request *req;
	struct hvr_rpl_cmnd *rcmnd;
	unsigned int ioseq;
};

struct hvr_t_retry_io_local_err {
	int	line_num;
	struct	hvr_rpl_device *hrdev;
	struct request *req;
	struct hvr_rpl_cmnd *rcmnd;
	unsigned int ioseq;
};
/*P1021044 end */

struct hvr_t_tcp_send_operation_wait_callback_err {
	struct hvr_tcp_sendmsg_mng *ope_mng;
	struct hvr_connection *conn;
	int	conn_id;
};

/*P1020690 begin */
/* hvr_service_method.c */
struct hvr_t_mon_req_timeout_enter {
	int	line_num;
};

struct hvr_t_mon_req_callbake_work_enter {
	int	line_num;
};

struct hvr_t_drvsvc_read_enter {
	int	line_num;
};

/*P1020938 begin*/
struct hvr_t_drvsvc_read_ret {
	int line_num;
	int event;
	int id;
	void* rcmnd_ptr;
	unsigned int ioseq;
	struct hvr_rpl_device *hrdev;
	char host_name[33];
	char repli_dev[17];

};
/*P1020938 end*/

struct hvr_t_drvsvc_read_cpy_err {
	int	line_num;
	int	rc;
	int	cp_rc;
};

struct hvr_t_drvsvc_write_enter {
	int	line_num;
};

/*P1020938 begin*/
struct hvr_t_drvsvc_write_ret {
	int line_num;
	int event;
	int id;
	int rinf;
	int mon_result;
	void* rcmnd_ptr;
	unsigned int ioseq;
	struct hvr_rpl_device *hrdev;
	char host_name[33];
	char repli_dev[17];

};
/*P1020938 end*/

struct hvr_t_drvsvc_write_cpy_err {
	int	line_num;
	int	rc;
	int	cp_rc;
};

struct hvr_t_alloc_daemon_req_err {
	int	line_num;
};

struct hvr_t_daemon_req_enter {
	int	line_num;
};

struct hvr_t_daemon_req_err {
	int	label;
	int	req_code;
};

struct hvr_t_daemon_req_ret {
	int	line_num;
};

/* hvr_service.c */
struct hvr_t_create_svc_chdev_err {
	int	line_num;
	int	rc;
};

/*P1020690 end */
/* ioctlのmain処理共通エラー */
struct hvr_t_ioctl_repli_nomem {
	struct hvr_rpl_device	*hrdev;
	struct hvr_vol_device	*hvdev;
	int			line_num;
	int 			rc;
};

struct hvr_t_ioctl_repli_repl {
	struct hvr_vol_device	*hvdev;
	int			line_num;
	int 			rc;
};

struct hvr_t_ioctl_repli_capa {
	struct hvr_vol_device	*hvdev;
	int			line_num;
	int 			rc;
	unsigned long long 	real_sectors;
	unsigned long long	partsize;
};

struct hvr_t_ioctl_repli_part_noext {
	struct hvr_vol_device	*hvdev;
	int			line_num;
	int 			rc;
};

struct hvr_t_ioctl_repli_ioerr {
	struct hvr_vol_device	*hvdev;
	int			line_num;
	int 			rc;
	int			io_rc;
};

struct hvr_t_ioctl_repli_disabled {
	struct hvr_vol_device	*hvdev;
	int			line_num;
	int 			rc;
	int 			repli_enable;
};

struct hvr_t_ioctl_repli_online_already {
	struct hvr_rpl_device *hrdev;
	int			rc;
};


struct hvr_t_ioctl_repli_rplcnt {
	struct hvr_rpl_device *hrdev;
	int			rc;
	int			rpl_count;
};

struct hvr_t_ioctl_repli_online_error {
	struct hvr_rpl_device *hrdev;
	int			line_num;
	int			rc;
};

struct hvr_t_ioctl_repli_err {
	struct hvr_vol_device	*hvdev;
	int			line_num;
	int 			rc;
};

struct hvr_t_repli_mng_ioctl_err_create {
	int	line_num;		/*! エラー発生行番号 */
	int	rc;
	struct hvr_vol_device *hvdev0;
	struct hvr_vol_device *hvdev1;
};

struct hvr_t_repli_mng_ioctl_err_delete {
	int	line_num;		/*! エラー発生行番号 */
	int	rc;
	struct hvr_rpl_device *hrdev;
	struct hvr_vol_device *hvdev;
};


struct hvr_t_repli_mng_ioctl_err_add {
	int	line_num;
	int	rc;
	struct hvr_rpl_device *hrdev;
	struct hvr_vol_device *hvdev;
};

struct hvr_t_repli_offline_main_err {
	int	line_num;		/*! エラー発生行番号 */
	int	rc;
	struct hvr_rpl_device *hrdev;

};

struct hvr_t_repli_remove_main_err {
	int	line_num;		/*! エラー発生行番号 */
	int	rc;
	struct hvr_rpl_device *hrdev;
	struct hvr_vol_device *hvdev;
};

struct hvr_t_repli_unconfig_main_err {
	int	line_num;
	int	rc;
	struct hvr_rpl_device *hrdev;
};

struct hvr_t_repli_devlist {
	int	line_num;
};

/*P1010438 begin*/
struct hvr_t_config_vdev_all_err {
	int	line_num;
	int	rc;
};

/*P1010438 end*/
/*P1020806 begin*/
/* 11/10IR限定処理用 */
struct hvr_t_repli_offline_main_vdev_err {
	int	line_num;		/*! エラー発生行番号 */
	int	rc;
	struct hvr_rpl_device *hrdev;
};

struct hvr_t_repli_offline_main_vdev_succ {
	int	line_num;		/*! エラー発生行番号 */
	int	rc;
	struct hvr_rpl_device *hrdev;
};
/*P1020806 end*/
/*P1021566 begin*/
struct hvr_t_get_cgpid_info_remote_ret {
	int	line_num;
	int	rc;
	int	cgpid;
	int	acc_status;
	char	rpl_name[HVR_MAX_REPLI_DEVICENAME + 1];
};
struct hvr_t_get_cgpid_info_remote_err {
	int	line_num;
	int	rc;
	char	rpl_name[HVR_MAX_REPLI_DEVICENAME + 1];
};
/*P1021566 end*/

struct hvr_t_search_pair_hvdev_to_config_repli_err {
	int	line_num;		/*! エラー発生行番号 */
	int	errrc;
	struct hvr_vol_device *hvdev;
};

struct hvr_config_rpl_device_all_nolock_err {
	int	line_num;		/*! エラー発生行番号 */
	int	errrc;
	struct hvr_vol_device *hvdev;
};

struct hvr_t_check_valid_rplmng_err {
	struct hvr_vol_device *hvdev;
	char identifier1[64];
	int mng_version;
	char version[12];
	int table_sector;
	char identifier2[64];
};

struct hvr_t_make_dirty_resource_exit {
	struct hvr_rpl_device *hrdev;
	int label;
	int rc;
};

/*P1020732 begin*/
struct hvr_t_ioerr_activity_disable {
	struct hvr_rpl_device *hrdev;
	int label;
};

struct hvr_t_blockade_rdev_err {
	struct hvr_rpl_device *hrdev;
	int label;
	int rc;
};
struct hvr_t_stale_rdev_err {
	struct hvr_rpl_device *hrdev;
	int label;
	int rc;
};
/*P1020732 end*/

/*P1021136 end*/
struct hvr_t_get_diff_size_exit {
	struct hvr_vol_device *hvdev;
	int diff_bit;
	int diff_size;
};
/*P1021136 end*/

struct hvr_t_rplmng_bit_count_err {				/*P1021160*/
	struct hvr_rpl_device *hrdev;				/*P1021160*/
	struct hvr_vol_device *hvdev;				/*P1021160*/
	int line_num;						/*P1021160*/
};								/*P1021160*/

struct hvr_t_prealloc_rpl_cmnd_err {
	char *rpl_cmnd_pool;
};

/*P1021245 begin*/
struct hvr_t_check_ioerr_by_nodsm_err {
	int label;
	struct hvr_rpl_device	*hrdev;
	int			write_direction;
	int			acc_status;
	int			self_blockade;
};

struct hvr_t_check_status_err {
	int label;
	struct hvr_rpl_device	*hrdev;
	int			acc_status;
	int			in_force_reset;
};
/*P1021245 end*/

/*P1020726 begin*/
struct hvr_t_iodone_io_fencing_term {
	int label;
	struct hvr_rpl_device *hrdev;
	int cgpid;
	unsigned char cgpcntl_work_req_flag;
	unsigned char io_fencing;
	unsigned char io_cancel;
	int p_inprogress_io;
	int s_inprogress_wrio;
};

struct hvr_t_dec_p_inprogress_io {
	struct hvr_rpl_device *hrdev;
	int p_inprogress_io;
	int io_fencing;
	int complete_blkio_wait_count;				/*P1021130*/
};

struct hvr_t_dec_s_inprogress_wrio {
	struct hvr_rpl_device *hrdev;
	int s_inprogress_wrio;
};

/*P1020855 begin*/
struct hvr_t_refresh_rpl_dev_ioseq {
	struct hvr_rpl_device *hrdev;
	int is_err;
	int is_sender;	/*IOシーケンス番号を送信する場合は1, IOシーケンスを更新する場合は0 */
	unsigned int before_rdev_ioseq;
	unsigned int before_completed_ioseq;
	unsigned int after_rdev_ioseq;
	unsigned int after_completed_ioseq;	
	unsigned int arg_old_ioseq;
	unsigned int arg_new_ioseq;
};
/*P1020855 end*/
/*P1020726 end*/

/*P1021064 begin*/
struct hvr_t_rplmng_ioerror_work {
	int label;
	struct hvr_rpl_device *hrdev;
	int rc;
	int activity;
};
/*P1021064 end*/

/*P1021239 begin*/
struct hvr_t_build_reonline_devlist_err {
	int	line_num;
	int	rc;
	int	lock_rc;
	int	rdev_idx;
};
/*P1021239 end*/

/*P1021203 begin*/
struct hvr_t_repli_reonline_exec_enter {					/*P1021494*/
	int	line_num;
};
struct hvr_t_repli_reonline_exec_ret {						/*P1021494*/
	int	line_num;
	int	rc;
};

struct hvr_t_repli_reonline_exec_no_host_err {					/*P1021494*/
	int	line_num;
	int	rc;
};

struct hvr_t_repli_reonline_exec_nordev_err {					/*P1021494*/
	int	line_num;
	int	rc;
	char	hrdev_repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
};

struct hvr_t_repli_reonline_exec_no_conn_err {					/*P1021494*/
	int	line_num;
	int	rc;
	char	host_name[HVR_MAX_HOSTNAME + 1];
};

struct hvr_t_repli_reonline_exec_err {						/*P1021494*/
	int	line_num;
	int	rc;
	int	main_rc;
	int	arg_type;
	char	host_name[HVR_MAX_HOSTNAME + 1];
	char	hrdev_repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
};

struct hvr_t_repli_reonline_exec_lock_chg_err {					/*P1021494*/
	int	line_num;
	int	rc;
	int	main_rc;
	int	arg_type;
	char	host_name[HVR_MAX_HOSTNAME + 1];
	char	hrdev_repli_name[HVR_MAX_REPLI_DEVICENAME + 1];
};

struct hvr_t_repli_reonline_exec_nomem_err {					/*P1021494*/
	int	line_num;
	int	rc;
};
/*P1021496 begin */
struct hvr_t_repli_reonline_exec_no_vol_err {
	int	line_num;
	int	rc;
	char	host_name[HVR_MAX_HOSTNAME + 1];
	char    hrdev_repli_name[HVR_MAX_REPLI_DEVICENAME + 1];			/*P1021605*/
};
/*P1021496 end*/

/*P1021203 end*/

/*P1010131 end */

/*P1021245 begin*/
struct hvr_t_nvme_ctrl_dev_to_pci_dev {
	int label;
	char *dev;
	char *bus;
	char *pdev;
	unsigned int pdev_class;
};

struct hvr_t_nvme_bdev_to_ctrl_dev {
	int label;
	char *gd;
	char *nsdev;
	char *ctrldev;
};

struct hvr_t_get_nvme_controller_reset_sysfs_path {
	int label;
	char path[128];
};

struct hvr_t_execute_nvme_sysfs_ctrlreset {
	int label;
	char sysfspath[128];
	int ret;
};

struct hvr_t_p_localreq_allocated {
	int label;
	char *hndev;
};

struct hvr_t_reset_nvme_ctrl {
	int label;
	char *hndev;
	int rc;
};

struct hvr_t_prepare_and_queue_nvme_ctrl_reset_work {
	int label;
	char *hndev;
};

struct hvr_t_wait_for_completion_nvme_reset {
	int label;			/*P1021305*/
	int count;
	unsigned long remaining;	/*P1021305*/
/*P1021305 delete*/
	char *hndev;
	char *comp;
};

struct hvr_t_retryout_local_rq_work {
	int label;
	struct hvr_rpl_device *hrdev;
	struct hvr_rpl_cmnd *rcmnd;
	struct request *req;
	struct request *req_rpl;
	unsigned int ioseq;
};
/*P1021245 end*/

/*P1021193 begin*/
struct hvr_t_nwk_ope_unblockade {
	int	line_num;
	struct hvr_rpl_device	*hrdev;
	int	rc;
	int	type;
	int	self_blkd;
	int	dsm_blkd;
	int	activity;
	int	rpl_status;
	int	rpl_count;
};
/*P1021193 end*/
/*P1021566 begin*/
struct hvr_t_nwk_ope_get_cgpid_info {
	int	line_num;
	int	rc;
	char	rpl_name[HVR_MAX_REPLI_DEVICENAME + 1];
	int	cgpid;
	int	acc_status;
};
/*P1021566 end*/

#endif	/*_HVR_TRACE_DATA_H*/
