/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1020690 add file */

const char copyright[] =
"Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511\n";

const char license[] =
"Licensed Material of Hitachi, Ltd.\n\
Reproduction, use, modification or disclosure otherwise than\n\
permitted in the License Agreement is strictly prohibited.\n";


#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>		/*! openシステムコール用 */
#include <sys/stat.h>		/*! openシステムコール用 */
#include <sys/types.h>		/*! openシステムコール用 */
#include <time.h>
#include <errno.h>
#include <unistd.h>
#include <dlfcn.h>
#include <hvr_service.h>
#include <pthread.h>
#include <HA_mon.h>						/*P1020778*/

/* HAモニタの共有オブジェクトのパス */
#define HVR_HAMON_LIB_PATH	"/opt/hitachi/HAmon/lib/hvrd_api/libHAmon64_hvrd.so"

/* HAモニタ関数のポインタ */
long (*mon_control_hvrd_fn)(unsigned char, struct mon_control_hvrd_parm *);

/* mon_control_hvrd_parm構造体の各メンバに格納する
   文字列の最大長(null文字を含まない) */
#define HVR_HOST_NAME_MAX	(MON_HVRD_HOST_NAME_MAX - 1)
						/* request.host */
#define HVR_REPLI_DEV_NAME_MAX	(MON_HVRD_REPLI_DEV_NAME_MAX -1)
						/* request.repli_dev */

/* mainとwriteスレッドの排他用 */
pthread_mutex_t write_mutex;
pthread_cond_t condition;
int write_thread_cancel;	/* writeスレッドを終わらせるときに1に設定する */

/* read/write用 */
int devfd;	/* /dev/hvsvcのファイルディスクリプタ */
char hvr_read_request[HVR_DRVSVC_DATASIZE + 1];
		/* readで読み込んだ要求 */
int mon_request_interval;
		/* 引数で指定されたAZ障害問い合わせ間隔 */

/* readしたデータを持つ構造体 */
struct hvr_read_req {
	struct hvr_daemon_request read_req;
	struct hvr_read_req *next;
};
struct hvr_read_req	*read_req_list;


/*P1021360 begin*/
/* 非同期で実行しているスレッドの管理構造体(現在stale化要求のみ) */
struct hvr_async_thread_t {
	int thread_num;				/* スレッド数 */
	pthread_mutex_t mutex;
	pthread_cond_t condition;
};
struct hvr_async_thread_t stale_req_thread;

/* stale要求を実施するスレッドで必要な引数 */
struct hvr_stale_thread_arg {
	unsigned char req;			/* 機能種別コード */
	struct mon_control_hvrd_parm send_hamon_param;
					/* HAモニタに渡すパラメータ */
	struct hvr_daemon_request req_ptr;	/* 転送されたデータ */
};
/*P1021360 end*/

//#define HVR_DAEMON_DEBUG
int debug_mon_control_hvrd_parm(
	unsigned char req,	/* 機能種別コード */
	struct mon_control_hvrd_parm *parm,
				/* mon_control_hvrd_parm構造体のアドレス */
	int mon_rc)		/* mon_control_hvrd()の戻り値 */
{
	
	
	/* 機能種別コードごとにwrite構造体への設定が必要なメンバを設定する */
	switch (req) {
	case MON_HVRD_NETWORK_CHECK:
		parm->request.network_check.result = MON_PROB_OWN;
		strncpy(parm->request.network_check.host,
			"EC2-1", HVR_HOST_NAME_MAX);
		break;
		
	case MON_HVRD_REQ_HOST_RESET:
		parm->request.req_host_reset.result = MON_RESET_SUCCESS;
		strncpy(parm->request.req_host_reset.host,
			"EC2-1", HVR_HOST_NAME_MAX);
		break;
		
	case MON_HVRD_HVR_DEV_STALE:
		parm->request.hvr_dev_stale.result = MON_STALE_SUCCESS;
		parm->request.hvr_dev_stale.cmd_rc = 0;
		strncpy(parm->request.hvr_dev_stale.host,
			"EC2-1", HVR_HOST_NAME_MAX);
		break;
		
	default:
		fprintf(stderr, 
			"Error occurred. errcode=%x,%d\n",
			 req, __LINE__);
		return (1);
		break;
	}
	
	return (0);
}

/*# ********************************************************************
機能種別コード(req)を標準出力に出力する関数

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
void hvr_dbg_print_request(
	unsigned char req)	/* 機能種別コード */
{
	switch (req) {
	case MON_HVRD_NETWORK_CHECK:
		printf("request: MON_HVRD_NETWORK_CHECK\n");
		break;
	case MON_HVRD_REQ_HOST_RESET:
		printf("request: MON_HVRD_REQ_HOST_RESET\n");
		break;
	case MON_HVRD_RESULT_HOST_RESET:
		printf("request: MON_HVRD_RESULT_HOST_RESET\n");
		break;
	case MON_HVRD_HVR_DEV_STALE:
		printf("request: MON_HVRD_HVR_DEV_STALE\n");
		break;
	default:
		printf("Unknown request type. req=%d\n", req);
		break;
	}
}

/*# ********************************************************************
HAモニタの処理結果を標準出力に出力する関数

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
void hvr_dbg_print_mon_control_hvrd_parm(
	unsigned char req,			/* 機能種別コード */
	struct mon_control_hvrd_parm *parm,
			/* mon_control_hvrd_parm構造体のアドレス */
	int mon_rc)	/* mon_control_hvrd()の戻り値 */
{
	/* 機能種別コードを出力 */
	hvr_dbg_print_request(req);
	
	/* mon_control_hvrd()の戻り値を出力 */
	printf("mon_control_hvrd() rc=%d\n", mon_rc);
	
	/* mon_control_hvrd_parm構造体の各メンバーを出力 */
	printf("=====print mon_control_hvrd_parm=====\n");
	printf("if_version:%d\n", parm->if_version);
	
	switch (req) {
	case MON_HVRD_NETWORK_CHECK:
		printf("network_check.result:%d\n", 
			parm->request.network_check.result);
		printf("network_check.reserved1:%s\n", 
			parm->request.network_check.reserved1);
		printf("network_check.host:%s\n", 
			parm->request.network_check.host);
		printf("network_check.reserved2:%s\n", 
			parm->request.network_check.reserved2);
		break;
	case MON_HVRD_REQ_HOST_RESET:
		printf("req_host_reset.result:%d\n", 
			parm->request.req_host_reset.result);
		printf("req_host_reset.reserved1:%s\n", 
			parm->request.req_host_reset.reserved1);
		printf("req_host_reset.host:%s\n", 
			parm->request.req_host_reset.host);
		printf("req_host_reset.reserved2:%s\n", 
			parm->request.req_host_reset.reserved2);
		break;
	case MON_HVRD_RESULT_HOST_RESET:
		printf("result_host_reset.result:%d\n", 
			parm->request.result_host_reset.result);
		printf("result_host_reset.reserved1:%s\n", 
			parm->request.result_host_reset.reserved1);
		printf("result_host_reset.host:%s\n", 
			parm->request.result_host_reset.host);
		printf("result_host_reset.reserved2:%s\n", 
			parm->request.result_host_reset.reserved2);
		break;
	case MON_HVRD_HVR_DEV_STALE:
		printf("hvr_dev_stale.result:%d\n", 
			parm->request.hvr_dev_stale.result);
		printf("hvr_dev_stale.cmd_rc:%d\n", 
			parm->request.hvr_dev_stale.cmd_rc);
		printf("hvr_dev_stale.host:%s\n", 
			parm->request.hvr_dev_stale.host);
		printf("hvr_dev_stale.reserved1:%s\n", 
			parm->request.hvr_dev_stale.reserved1);
		printf("hvr_dev_stale.repli_dev:%s\n", 
			parm->request.hvr_dev_stale.repli_dev);
		printf("hvr_dev_stale.reserved2:%s\n", 
			parm->request.hvr_dev_stale.reserved2);
		printf("hvr_dev_stale.reserved3:%s\n", 
			parm->request.hvr_dev_stale.reserved3);
		break;
	default:
		printf("Unknown request type req=%d\n", req);
		break;
	}
	printf("=====================================\n");
}
/*# ********************************************************************
HAモニタの処理結果をHVRDカーネルに書き込む関数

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
int hvr_write_mon_control_hvrd_parm(
	int fd,			/* /dev/hvrsrcのfd */
	unsigned char req,	/* 機能種別コード  */
	struct mon_control_hvrd_parm *parm,
				/* mon_control_hvrd_parm構造体のアドレス */
	struct hvr_daemon_request *req_ptr,
	int mon_result)
{
	char *buf;
	int rc;
	int sv_errno;
	struct hvr_daemon_response deamon_response;

	rc = 0;
	sv_errno = 0;
	buf = NULL;
	memset(&deamon_response, 0, sizeof(deamon_response));

	deamon_response.mon_result = mon_result;
	memcpy(&deamon_response.hdr, 
			&req_ptr->hdr,
			sizeof(struct hvr_daemon_common_header));
	/*P1020744 del*/

	/* 機能種別コードごとにwrite構造体への設定が必要なメンバを設定する */
	switch (req) {
	case MON_HVRD_NETWORK_CHECK:
		deamon_response.hdr.event = HVR_DRVSVC_RSP_CHECK_COM;	/*P1020744*/
		if (parm->request.network_check.result == MON_PROB_OWN) {
			deamon_response.result = HVR_MON_PROB_OWN;
		} else if (parm->request.network_check.result == MON_PROB_OPO) {
			deamon_response.result = HVR_MON_PROB_OPO;
		} else if (parm->request.network_check.result == MON_PROB_EQU) {
			deamon_response.result = HVR_MON_PROB_EQU;
		} else {
			deamon_response.result = NULL;
		}
		break;
		
	case MON_HVRD_REQ_HOST_RESET:
		deamon_response.hdr.event = HVR_DRVSVC_RSP_HOST_RESET;	/*P1020744*/
		deamon_response.result = parm->request.req_host_reset.result;
		break;
		
	case MON_HVRD_HVR_DEV_STALE:
		deamon_response.hdr.event = HVR_DRVSVC_RSP_HVR_DEV_STALE;/*P1020744*/
		deamon_response.result = parm->request.hvr_dev_stale.result;
		deamon_response.cmd_rc = parm->request.hvr_dev_stale.cmd_rc;
		break;
		
	default:
		fprintf(stderr, 
			"KALVxxxx-E hvr_daemon: Error occurred. errcode=%x,%d\n",
			 req, __LINE__);
		return (1);
		break;
	}
	buf = (char *)&deamon_response;

	rc = write(fd, buf, HVR_DRVSVC_DATASIZE);
	
	if (rc < 0) {
		sv_errno = errno;
		fprintf(stderr, 
			"KALVxxxx-E hvr_daemon: Internal error occurred. errcode=%d,%d,%d\n",
			rc, sv_errno,  __LINE__);
		return (1);
	}
	
	return (0);
}


void usage(void)
{
	/*usage表示のメッセージを標準エラー出力に出力する */
	fprintf(stderr, "KALVxxxx-I Usage: hvrhamonctl 30\n");
	return;
}

/*P1021360 begin*/
/*# ********************************************************************
HVRDデーモンのHAモニタにstale要求するスレッド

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
void* hvr_mon_stale_req_thread(
	void *arg)
{
	int mon_result;			/* mon_control_hvrd()の戻り値 */
	int rc;
	struct hvr_stale_thread_arg *stale_arg;


	stale_arg = (struct hvr_stale_thread_arg *)arg;

	/* stale化要求の場合 */
	mon_result = mon_control_hvrd_fn(stale_arg->req,
		&stale_arg->send_hamon_param);
	switch (mon_result) {
	case MON_NORMAL:
		/* 正常終了 */
		mon_result = HVR_MON_NORMAL;
		break;
	case MON_NOEXIST:
		/* HAモニタ本体が存在しない */
		mon_result = HVR_MON_NOEXIST;
		break;
	case MON_EPARAM:
		/* 引数の値が不当 */
		mon_result = HVR_MON_EPARAM;
		break;
	case MON_NOTFOUND:
		/* 引数の値が存在しない */
		mon_result = HVR_MON_NOTFOUND;
		break;
	case MON_SYSERR:
		/* mon_control_hvrd_fnで実行したsocket(),connect(),write(),read(),close()でエラー */
		mon_result = HVR_MON_SYSERR;
		break;
	case MON_CONFIGERR:
		/* エージェント構成ではない */
		mon_result = HVR_MON_CONFIGERR;
		break;
	default:
		/* 上記以外のエラー(ありえないエラー) */
		fprintf(stderr, 
			"KALVxxxx-E Cannot start hvr_daemon. errcode=%d\n",
			__LINE__);
		goto stale_err;
	}
	/* 実行結果の表示 */
//	hvr_dbg_print_mon_control_hvrd_parm(
//		req,
//		&send_hamon_param,
//		mon_result);

	/* HAモニタの実行結果をHVRDカーネルに通知 */
	rc = hvr_write_mon_control_hvrd_parm(
		devfd,
		stale_arg->req,
		&stale_arg->send_hamon_param,
		&stale_arg->req_ptr,
		mon_result);
	if (rc != 0) {
		/* カーネルへの通知ができなかった場合は
		 * 何もしない。カーネル側で
		 * HAモニタへの要求タイムアウトとなる */
		fprintf(stderr,
			"KALVxxxx-E Kernel module integration failed. errcode=%d\n", __LINE__);
	}

stale_err:
	/* スレッド生成前にメモリ確保した引数を解放 */
	free(stale_arg);

	/* 終了する前にstale化要求スレッド数をデクリメントし、
	 * スレッド数が0なら待機しているスレッドを解除する */
	pthread_mutex_lock(&stale_req_thread.mutex);
	stale_req_thread.thread_num--;
	if (stale_req_thread.thread_num <= 0) {
		pthread_cond_signal(&stale_req_thread.condition);
	}
	pthread_mutex_unlock(&stale_req_thread.mutex);

	return NULL;
}
/*P1021360 end*/

/*# ********************************************************************
HVRDデーモンのWRITEスレッド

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
void* hvr_mon_write_thread(
	void *arg)
{
	struct hvr_daemon_request *req_ptr;
	struct mon_control_hvrd_parm send_hamon_param;
					/* HAモニタに渡すパラメータ */
	struct mon_control_hvrd_parm send_hamon_param_last_time;
					/* 前回HAモニタに渡したパラメータ */
	unsigned char req;			/* 機能種別コード */
	struct timespec check_time;		/* 問い合わせ実施時刻 */
	struct timespec now_time;
	int mon_result;			/* mon_control_hvrd()の戻り値 */
	int mon_result_last_time;	/* 前回のmon_control_hvrd()の戻り値 */
	int network_check_first_flag;
	int rc;
	struct hvr_read_req *read_req_current;
	pthread_t thread;					/*P1021360*/
	struct hvr_stale_thread_arg *stale_arg;			/*P1021360*/


	memset(&check_time, 0, sizeof(struct timespec));
	memset(&stale_arg, 0, sizeof(struct hvr_stale_thread_arg));	/*P1021360*/
	write_thread_cancel = 0;
	network_check_first_flag = 0;
	stale_req_thread.thread_num = 0;			/*P1021360*/
	pthread_mutex_init(&stale_req_thread.mutex, NULL);	/*P1021360*/
	pthread_cond_init(&stale_req_thread.condition, NULL);	/*P1021360*/

	while(1){
		/* ロック確保 */
		pthread_mutex_lock(&write_mutex);
		
		/* リストが空、かつ終了要求が来ていない場合は待機 */
		while (read_req_list == NULL &&
		       write_thread_cancel == 0) {
		       	pthread_cond_wait(&condition, &write_mutex);
		}

		/* writeスレッドの終了要求の場合、スレッドを終わらせる */
		if (write_thread_cancel == 1){
			/* リスト内の要求をすべて解放する */
			if (read_req_list != NULL) {		/*P1020776*/
				while (read_req_list->next != NULL) {
					read_req_current = read_req_list;
					read_req_list = read_req_current->next;
					free(read_req_current);
				}
				free(read_req_list);		/*P1020776*/
			}					/*P1020776*/
			pthread_mutex_unlock(&write_mutex);
			pthread_exit(NULL);
		}
		
		/* リストから先頭の要求を取り出す */
		read_req_current = read_req_list;
		read_req_list = read_req_current->next;
		
		/* 要求取り出したのでロックは解除 */
		pthread_mutex_unlock(&write_mutex);

		req_ptr = &read_req_current->read_req;

		/* HAモニタに渡す構造体に値を設定する */
		memset(&send_hamon_param,
			0,
			sizeof(struct mon_control_hvrd_parm));
		send_hamon_param.if_version = 1;

		switch (req_ptr->hdr.event) {
		case HVR_DRVSVC_REQ_CHECK_COM:
			req = MON_HVRD_NETWORK_CHECK;
			strncpy(send_hamon_param.request.
					network_check.host,
				req_ptr->hamon_hostname,
				HVR_HOST_NAME_MAX);
			send_hamon_param.request.
				network_check.host[HVR_HOST_NAME_MAX] = '\0';
			break;

		case HVR_DRVSVC_REQ_HOST_RESET:
			req = MON_HVRD_REQ_HOST_RESET;
			strncpy(send_hamon_param.request.
					req_host_reset.host,
				req_ptr->hamon_hostname, 
				HVR_HOST_NAME_MAX);
			send_hamon_param.request.
				req_host_reset.host[HVR_HOST_NAME_MAX] = '\0';
			break;

		case HVR_DRVSVC_REQ_HVR_DEV_STALE:
			strncpy(send_hamon_param.request.
					hvr_dev_stale.host,
				req_ptr->hamon_hostname,
				HVR_HOST_NAME_MAX);
			send_hamon_param.request.
				hvr_dev_stale.host[HVR_HOST_NAME_MAX] = '\0';

			strncpy(send_hamon_param.request.
					hvr_dev_stale.repli_dev,
				req_ptr->stale_rpl_device,
				HVR_REPLI_DEV_NAME_MAX);
			send_hamon_param.request.hvr_dev_stale.
				repli_dev[HVR_REPLI_DEV_NAME_MAX] = '\0';
			req = MON_HVRD_HVR_DEV_STALE;
			break;

		default:
			/* writeスレッド呼び出し前にチェックしているため
			 * ここに入ることはない。
			 */
			fprintf(stderr,
				"KALVxxxx-E hvr_daemon: Internal error occurred. errcode=%d\n",
				__LINE__);
			free(read_req_current);
			continue;
		}

		/* HAモニタへの要求流量制御のため、現在時刻を取得 */
		clock_gettime(CLOCK_REALTIME, &now_time);

#ifdef HVR_DAEMON_DEBUG
		/* ★デバッグ用★ */
		debug_mon_control_hvrd_parm(req,
			&send_hamon_param, mon_result);

		/* 実行結果の表示 */
		hvr_dbg_print_mon_control_hvrd_parm(req,
			&send_hamon_param, mon_result);

		/* HAモニタの実行結果をHVRDカーネルに通知 */
		rc = hvr_write_mon_control_hvrd_parm(
			devfd,
			req,
			&send_hamon_param,
			req_ptr,
			HVR_MON_NORMAL);
#else
		/* HAモニタへ要求する */
		/* 障害AZ問い合わせの場合 */
		if (req == MON_HVRD_NETWORK_CHECK) {
			/* 初回問い合わせまたは、初回ではなく前回問い合わせから
			 * mon_request_intervalを超えている場合は
			 * HAモニタへ要求する */
			if ((network_check_first_flag == 0) ||
			    (network_check_first_flag == 1 &&
 			     (now_time.tv_sec > 
				check_time.tv_sec + mon_request_interval))){
				network_check_first_flag = 1;
				mon_result = mon_control_hvrd_fn(
					req,
					&send_hamon_param);
				/* 結果を保存 */
				switch (mon_result) {
				case MON_NORMAL:
					/* 正常終了 */
					mon_result = HVR_MON_NORMAL;
					mon_result_last_time = HVR_MON_NORMAL;
					break;
				case MON_NOEXIST:
					/* HAモニタ本体が存在しない */
					mon_result = HVR_MON_NOEXIST;
					mon_result_last_time = HVR_MON_NOEXIST;
					break;
				case MON_EPARAM:
					/* 引数の値が不当 */
					mon_result = HVR_MON_EPARAM;
					mon_result_last_time = HVR_MON_EPARAM;
					break;
				case MON_NOTFOUND:
					/* 引数の値が存在しない */
					mon_result = HVR_MON_NOTFOUND;
					mon_result_last_time = HVR_MON_NOTFOUND;
					break;
				case MON_SYSERR:
					/* mon_control_hvrd_fnで実行したsocket(),connect(),write(),read(),close()でエラー */
					mon_result = HVR_MON_SYSERR;
					mon_result_last_time = HVR_MON_SYSERR;
					break;
				case MON_CONFIGERR:
					/* エージェント構成ではない */
					mon_result = HVR_MON_CONFIGERR;
					mon_result_last_time = HVR_MON_CONFIGERR;
					break;
				case MON_EPARAM_INVALID_HOST:								/*P1021547*/
					/* 引数の構造体のメンバーの値が不当 */
					mon_result = HVR_MON_EPARAM_INVALID_HOST;				/*P1021547*/
					mon_result_last_time = HVR_MON_EPARAM_INVALID_HOST;		/*P1021547*/
					break;													/*P1021547*/
				default:
					/* 上記以外のエラー(ありえないエラー) */
					fprintf(stderr, 
						"KALVxxxx-E Cannot start hvr_daemon. errcode=%d,%d\n",
						mon_result, __LINE__);
					break;
				}
				/* HAモニタへ要求した時刻を取得 */
				clock_gettime(CLOCK_REALTIME, &check_time);
				/* 実行結果の表示 */
//				hvr_dbg_print_mon_control_hvrd_parm(
//					req,
//					&send_hamon_param,
//					mon_result);
				
				/* 取得した結果を保存しておく */
				memcpy(&send_hamon_param_last_time,
					&send_hamon_param,
					sizeof(struct mon_control_hvrd_parm));

				/* HAモニタの実行結果をHVRDカーネルに通知 */
				rc = hvr_write_mon_control_hvrd_parm(
					devfd,
					req,
					&send_hamon_param,
					req_ptr,
					mon_result);
				if (rc != 0) {
					/* カーネルへの通知ができなかった場合は
					 * 何もしない。カーネル側で
					 * HAモニタへの要求タイムアウトとなる */
					fprintf(stderr,
						"KALVxxxx-E Kernel module integration failed. errcode=%d\n", __LINE__);
				}
			} else {
				/* 前回問い合わせから
				 * mon_request_intervalを超えていない場合は
				 * 前回問い合わせで取得した結果を
				 * カーネルに返却する */
				rc = hvr_write_mon_control_hvrd_parm(
					devfd,
					req,
					&send_hamon_param_last_time,
					req_ptr,
					mon_result_last_time);
				if (rc != 0) {
					/* カーネルへの通知ができなかった場合は
					 * 何もしない。カーネル側で
					 * HAモニタへの要求タイムアウトとなる */
					fprintf(stderr,
						"KALVxxxx-E Kernel module integration failed. errcode=%d\n", __LINE__);
				}
			}
		} else {
			/* stale化要求の場合 */
			/* リセット要求の場合は、リセットサポート時に
			 * HAモニタへ要求をだすの判定が必要 */

/*P1021360 begin*/
			/* スレッド関数の引数を確保して設定 */
			stale_arg = malloc(sizeof(struct hvr_stale_thread_arg));
			if (stale_arg == NULL) {
				fprintf(stderr, 
					"KALVxxxx-E Cannot allocate memory. errcode=%d\n",
					__LINE__);
				free(read_req_current);
				continue;
			}
			stale_arg->req = req;
			memcpy(&stale_arg->send_hamon_param,
				&send_hamon_param,
				sizeof(struct mon_control_hvrd_parm));
			memcpy(&stale_arg->req_ptr,
				req_ptr,
				sizeof(struct hvr_daemon_request));

			/* スレッドを生成して、新規スレッドでstale化要求 */
			pthread_mutex_lock(&stale_req_thread.mutex);
			rc = pthread_create(&thread,
				NULL,
				&hvr_mon_stale_req_thread,
				stale_arg);
			if (rc != 0) {
				fprintf(stderr, 
					"KALVxxxx-E Cannot create thread. errcode=%d,%d\n",
					rc, __LINE__);
				pthread_mutex_unlock(&stale_req_thread.mutex);
				free(stale_arg);
				free(read_req_current);
				continue;
			}

			/* スレッド生成に成功したのでスレッド数を
			 * インクリメントして、スレッドをデタッチする */
			stale_req_thread.thread_num++;
			pthread_detach(thread);
			pthread_mutex_unlock(&stale_req_thread.mutex);
/*P1021360 end*/
		}
		/* 処理完了したので要求は解放する */
		free(read_req_current);
#endif
	}

/*P1021360 begin*/
	/* stale化要求スレッドが残っていれば終了するまで待機する */
	pthread_mutex_lock(&stale_req_thread.mutex);
	while (stale_req_thread.thread_num > 0) {
		pthread_cond_wait(&stale_req_thread.condition,
			&stale_req_thread.mutex);
	}
	pthread_mutex_unlock(&stale_req_thread.mutex);
/*P1021360 end*/

	return NULL;
}

/*# ********************************************************************
HVRDデーモンのmain関数

返り値
 
ロック
 必須条件:      無し
 確保解放:      無し
 確保のみ:      無し
 解放のみ:      無し

特記事項
 無し
***********************************************************************/
int main(
	int argc,		/* 引数の個数 */
	char *argv[])		/* 引数の配列 */
{
/*P1020745 begin*/
#if 0
	/* コマンドライン解析用変数 */
	extern int optind; 	/* getopt用   */
	extern int opterr; 	/* getopt用   */
	extern char *optarg;	/* getopt用   */
	char optchr;		/* getopt引数取得用 */
	int old_optind;		/* getopt用   */
	int old_opterr;		/* getopt用   */
	int syntax_err;		/* コマンド引数の構文エラー */
#endif
/*P1020745 end*/
	int rc;
	int sv_errno;
	ssize_t result_size;
	struct hvr_daemon_common_header *header_ptr;
	struct hvr_read_req *read_req_new;	/* 新たに取得した要求 */
	struct hvr_read_req *read_req_tail;	/* 最後に追加した要求 */

	/* ライブラリ動的ロード用変数 */
	void *handle;		/* 共有オブジェクトへのハンドラ */
	char *dl_err_msg;	/* dlerror()が返すエラーメッセージの
				   文字列のアドレス */

	pthread_t write_thread;

	read_req_list = NULL;
	result_size = 0;
	handle = NULL;
	dl_err_msg = NULL;
	mon_control_hvrd_fn = NULL;
	header_ptr = NULL;
	pthread_mutex_init(&write_mutex, NULL);
	pthread_cond_init(&condition, NULL);

#if 0
	/* optind, opterrを保存 */
	old_optind = optind;
	old_opterr = opterr;

	/* getopt()のメッセージを抑止する */
	opterr = 0;

	/* 引数の解析 */
	while ((optchr = getopt(argc, argv, "")) != -1) {
		syntax_err = 1;
		break;
	}

	/* optind, opterrを元に戻す */
	optind = old_optind;
	opterr = old_opterr;

	/* コマンドで許容された引数以外が与えられている場合は構文エラー */
	if (syntax_err != 0) {
		fprintf(stderr, 
			"Syntax error.\n");
		usage();
		return (1);
	}
#endif

	/* 引数のチェック */
	if (argc != 2) {
		fprintf(stderr, 
			"KALVxxxx-E hvr_daemon: Syntax error.\n");
		usage();
		return (1);
	} else {
		if (atoi(argv[1]) < 0) {
			fprintf(stderr,
				"KALVxxxx-E hvr_daemon: Syntax error.\n");
			usage();
			return (1);
		}
		mon_request_interval = atoi(argv[1]);
	}
	
	/* /dev/hvrsvcのopen */
	/* read/write可能でopenする */
	devfd = open(HVR_DRVSVC_IFDEV_PATH, O_RDWR);
	/* オープンに失敗した場合は、エラーメッセージを出力し、
	 * 返り値-１で本関数を終了する。
	 */
	if (devfd == -1) {
		sv_errno = errno;
		switch (sv_errno) {
		case ENOMEM:
			/*! メモリ不足 */
			fprintf(stderr, 
				"KALVxxxx-E Cannot allocate memory. errcode=%d,%d,%d\n",
				sv_errno, 0, __LINE__);
			break;
		default:
			/*! その他のエラー */
			fprintf(stderr, 
				"KALVxxxx-E Cannot start hvr_daemon. errcode=%d,%d\n",
				sv_errno, __LINE__);
			break;
		}
		return (1);
	}

#ifndef HVR_DAEMON_DEBUG
	/* 直後のdlopen()が失敗した場合にエラーメッセージを
	 * 確実に取得できるようにエラーメッセージを初期化する。*/
	dlerror();
	
	/* HAモニタライブラリの動的ロード */
	handle = dlopen(HVR_HAMON_LIB_PATH, RTLD_NOW);
	
	if (handle == NULL) {
		dl_err_msg = dlerror();
		fprintf(stderr, 
			"%s. errcode=%d\n", 
			dl_err_msg, __LINE__);
		close(devfd);
		return (1);
	}
	
	/* 直後のdlsym()が失敗した場合にエラーメッセージを
	 * 確実に取得できるようにエラーメッセージを初期化する。*/
	dlerror();
	
	/* mon_control_hvrd()のシンボルを取得 */
	mon_control_hvrd_fn = dlsym(handle, "mon_control_hvrd");
	
	if (mon_control_hvrd_fn == NULL) {
		dl_err_msg = dlerror();
		fprintf(stderr, 
			"%s. errcode=%d\n", 
			dl_err_msg, __LINE__);
		dlclose(handle);
		close(devfd);
		return (1);
	}
#endif

	/* write処理用スレッドを作成して起動する */
	rc = pthread_create(&write_thread,
			NULL,
			&hvr_mon_write_thread,
			NULL);
	if (rc < 0){
		fprintf(stderr, 
			"KALVxxxx-E hvr_daemon is down errcode=%d,%d\n",
			 rc,  __LINE__);
		dlclose(handle);
		close(devfd);
		return (1);
	}

	/* readを発行してHVRDカーネルからのHAモニタへの要求を待ち受ける */
	/* 応答を受けたらHAモニタ提供関数を呼び出す */
	while (1) {
		/* /dev/hvrsvcへreadを発行し要求を取り出す   */
		result_size = read(devfd,
				   &hvr_read_request[0],
				   HVR_DRVSVC_DATASIZE);
		
		if (result_size != HVR_DRVSVC_DATASIZE) {
			sv_errno = errno;
			/* メモリ確保失敗、
			 * シグナル割込み時はhvr_daemonを終了させる */
			fprintf(stderr, 
				"KALVxxxx-E hvr_daemon is down. errcode=%ld,%d,%d\n",
				result_size, sv_errno, __LINE__);
			rc = 1;
			goto err;
		}

		/* readしたデータの形式確認 */
		/* eyecatchが不正ならエラー */
		header_ptr =
			(struct hvr_daemon_common_header * )hvr_read_request;
		rc = strncmp(header_ptr->eyecatch,
			     HVR_DRVSVC_EYECATCH, 4);

		/* readデータのアイキャッチが不正の場合は内部エラー */
		if (rc != 0) {
			fprintf(stderr,
				"KALVxxxx-E hvr_daemon: Internal error occurred. errcode=%d\n",
				rc);
			continue;
		}

		/* HAモニタへの要求が不正の場合は内部エラー */
		if (header_ptr->event != HVR_DRVSVC_REQ_CHECK_COM  &&
		    header_ptr->event != HVR_DRVSVC_REQ_HOST_RESET &&
		    header_ptr->event != HVR_DRVSVC_REQ_HVR_DEV_STALE) {
			fprintf(stderr,
				"KALVxxxx-E hvr_daemon: Internal error occurred. errcode=%d\n",
				rc);
			continue;
		}
		
		/* 受けたreadをリスト追加するためにメモリ確保する */
		read_req_new = (struct hvr_read_req *)malloc(
				sizeof(struct hvr_read_req));
		if (read_req_new == NULL) {
			fprintf(stderr, 
				"KALVxxxx-E Cannot allocate memory. errcode=%d\n",
				__LINE__);
			continue;
		}
		
		/* 読み込んだ要求をリストにコピーする */
		memcpy(&read_req_new->read_req,
			hvr_read_request,
			sizeof(struct hvr_daemon_request));
		
		read_req_new->next = NULL;

		/* ロック取得 */
		pthread_mutex_lock(&write_mutex);
		
		/* リストの最後に追加 */
		if (read_req_list == NULL) {
			read_req_list = read_req_new;
		} else {
			read_req_tail = read_req_list;
			while (read_req_tail->next != NULL) {
				read_req_tail = read_req_tail->next;
			}
			read_req_tail->next = read_req_new;
		}
		
		/* writeスレッドに通知 */
		pthread_cond_signal(&condition);
		/* ロック解放 */
		pthread_mutex_unlock(&write_mutex);

	}
	/* writeスレッドを終わらせるためにwrite_thread_cancelをセットして
	 * writeスレッドを呼び出す */
	write_thread_cancel = 1;
	pthread_mutex_lock(&write_mutex);
	pthread_cond_signal(&condition);
	pthread_mutex_unlock(&write_mutex);		/*P1020764*/
	/* writeスレッド完了を待つ */
	pthread_join(write_thread, NULL);		/*P1020764*/
	/* スレッド間で使用していたリソースを解放する */
	pthread_mutex_destroy(&write_mutex);
	pthread_cond_destroy(&condition);

#ifndef HVR_DAEMON_DEBUG
	/* HAモニタライブラリのハンドラのクローズ */
	dlclose(handle);					/*P1021360*/
#endif

	/* /dev/hvrsvcのクローズ */
	close(devfd);
	return (0);

err:
	write_thread_cancel = 1;
	pthread_mutex_lock(&write_mutex);
	pthread_cond_signal(&condition);
	pthread_mutex_unlock(&write_mutex);		/*P1020764*/
	pthread_join(write_thread, NULL);		/*P1020764*/
	pthread_mutex_destroy(&write_mutex);
	pthread_cond_destroy(&condition);
#ifndef HVR_DAEMON_DEBUG
	dlclose(handle);					/*P1021360*/
#endif
	close(devfd);
	return (rc);

}
