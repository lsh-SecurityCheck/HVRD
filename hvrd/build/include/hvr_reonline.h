/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1021203 add file */

#ifndef _HVR_REONLINE_H
#define _HVR_REONLINE_H

#include <linux/mutex.h>
#include <linux/list.h>
#include <linux/completion.h>

struct hvr_repli_reconnect_online {
	struct mutex reonline_mutex;	/* 再オンライン用のmutex */
	struct list_head reonline_head;	/* 再オンライン対象のhvr_rpl_device
					 * 構造体のチェイン(hvr_rpl_device)
					 * 構造体reonline_listを使用してチェイン
					 */
	struct list_head reonline_wait_head;	/* 再オンライン対象の処理未完了
						 * hvr_rpl_device構造体のチェイン
					 	 * (hvr_rpl_device構造体
					 	 * reonline_wait_listを使用して
						 * チェイン
					 	 */
	struct completion reonline_wait; 	/* 再オンラインの完了を
						 * 待つためのcompletion構造体
						 */
	int reonline_rc;	/* 再オンラインの実行結果 */
/*P1021241 begin*/
	int reonline_inprogress;	/* 再オンライン処理中フラグ
					 * 0: 処理中でない
					 * 1: 処理中
					 */
/*P1021241 end*/
	char host_name[HVR_MAX_HOSTNAME + 1];	/* 再オンラインの
						 * on-priホスト名
						 */
};

#endif /* _HVR_REONLINE_H */
