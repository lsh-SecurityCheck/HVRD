/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

#ifndef _HVR_CLU_PARAM_H
#define _HVR_CLU_PARAM_H

/* cluster_activate_timeout.デフォルト値、最小値、最大値 */
#define HVR_CLU_DEF_CLUSTER_ACTIVATE_TIMEOUT	300
#define HVR_CLU_MIN_CLUSTER_ACTIVATE_TIMEOUT	60
#define HVR_CLU_MAX_CLUSTER_ACTIVATE_TIMEOUT	3600

/* cluster_deactivate_timeout.デフォルト値、最小値、最大値 */
#define HVR_CLU_DEF_CLUSTER_DEACTIVATE_TIMEOUT	300
#define HVR_CLU_MIN_CLUSTER_DEACTIVATE_TIMEOUT	60
#define HVR_CLU_MAX_CLUSTER_DEACTIVATE_TIMEOUT	3600

/* cluster_reconnect_timeout.デフォルト値、最小値、最大値 */
#define HVR_CLU_DEF_CLUSTER_RECONNECT_TIMEOUT	300                 /*P1021253*/
#define HVR_CLU_MIN_CLUSTER_RECONNECT_TIMEOUT	60                  /*P1021253*/
#define HVR_CLU_MAX_CLUSTER_RECONNECT_TIMEOUT	3600                /*P1021253*/

/* hab_online_tcp_timeout.デフォルト値、最小値、最大値 */	/*P1021083*/
#define HVR_CLU_DEF_HAB_ONLINE_TCP_TIMEOUT	3	/*P1021083*/
#define HVR_CLU_MIN_HAB_ONLINE_TCP_TIMEOUT	1	/*P1021083*/
#define HVR_CLU_MAX_HAB_ONLINE_TCP_TIMEOUT	60	/*P1021083*/

/* hvr_max_async_copy_ios.デフォルト値、最小値、最大値 */	/*P1021210*/
#define HVR_CLU_DEF_HVR_MAX_ASYNC_COPY_IOS	4       /*P1021210*/
#define HVR_CLU_MIN_HVR_MAX_ASYNC_COPY_IOS	1       /*P1021210*/
#define HVR_CLU_MAX_HVR_MAX_ASYNC_COPY_IOS	32      /*P1021210*/

#endif	/*_HVR_CLU_PARAM_H*/
