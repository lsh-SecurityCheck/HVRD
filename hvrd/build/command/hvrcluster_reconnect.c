/* Copyright (C) 2024, 2026, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1021203 add file */

#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <errno.h>		/*! エラーコード用 */
#include <fcntl.h>		/*! openシステムコール用 */
#include <unistd.h>		/*! writeシステムコール用 */
#include <sys/file.h>		/*! flock用 */
#include <sys/ioctl.h>
#include <sys/stat.h>		/*! openシステムコール用 */
#include <sys/types.h>		/*! openシステムコール用 */
#include <nl_types.h>
#include <syslog.h>

#include "hvr_macros.h"
#include "hvr_cmd_common.h"
#include "hvr_cmd_msg.h"
#include "hvr_ioctl.h"

#define FILEID	HVR_FILEID_CLU_RECONNECT

void usage_reconnect(void);
int reconnect_main(char *m_name);				/*P1021243*/

/*# ********************************************************************
Usageを標準エラー出力に出力する

返り値
 無し

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

***********************************************************************/
void usage_reconnect(void)
{


	/* hvrclusterコマンドreconnectオペレーションの使用方法を
	 * Usage: hvrcluster -o reconnect -m host
	 */							/*P1021243*/
	fprintf(stderr, 
		"KALVxxxx-I Usage: hvrcluster -o reconnect -m host\n"
		);						/*P1021243*/
	return;
}

/*# ********************************************************************
reconnectオペレーション処理

返り値
  0 : 		正常終了(再接続成功)
  1 : 		正常終了(再接続一部成功)
  2 : 		異常終了(失敗)

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 hvrclusterコマンドのmain()より呼び出される
 reconnectに関連する引数のチェックと構成処理を呼び出す
**********************************************************************/
int clu_reconnect(
	int argc,		/*! i : 引数の数 */
	char *argv[])		/*! i : 引数の文字列のセット */
{
	extern int optind; 	/*! getopt用                 */
	extern int opterr; 	/*! getopt用                 */
	extern char *optarg;	/*! getopt用                 */
	int	old_opterr;	/*! getopt用                 */
	int	c;		/*! 引数解析用               */
	int	err_flag;	/*! 引数解析用               */
	int	flag;		/*! フラグの判定用           */ /*P1021243*/
	char	*m_name;	/*! host名		     */ /*P1021243*/
	int	rc;		/*! リターンコード格納用     */


	err_flag = 0;
	flag  = 0;						/*P1021243*/
	rc = 0;

	old_opterr = opterr;
	/* opterrに0を設定し、getopt()のメッセージを抑止する */
	opterr = 0;

	/* コマンドの引数解析 */
	while ((c = getopt(argc, argv, "o:m:")) != -1) {	/*P1021243*/
		switch (c) {
		case 'o':
			break;
/*P1021243 begin*/
		/* host名の取得 */
		case 'm':
			if ((flag & M_MASK) == M_MASK) {
				err_flag = 1;
			}
			m_name = optarg;
			flag |= M_MASK;
			break;
/*P1021243 end */
		default:
			err_flag = 1;
			break;
		}
	}

	opterr = old_opterr;

	/* シンタックスエラーなら終了 */
	if ((err_flag != 0) || (optind < argc)) {
		hvr_cmd_emsg(CMD_NAME_HVRCLUSTER,
			HVR_MSGID_CLUSTER_ESYNTAX,
			HVR_MSGSTR_CLUSTER_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_NO,
			LOG_ERR);
		usage_reconnect();
		return (2);
	}

/*P1021243 begin*/
	/* -m指定有無のチェック */
	if ((flag & M_MASK) == 0)  {
		/* 必須オペランドなし */
		hvr_cmd_emsg(CMD_NAME_HVRCLUSTER,
			HVR_MSGID_CLUSTER_ESYNTAX,
			HVR_MSGSTR_CLUSTER_ESYNTAX,
			HVR_CMD_MSG_PUT_STDERR,
			HVR_CMD_MSG_SYSLOG_PUT_NO,
			LOG_ERR);
		usage_reconnect();
		return (2);
	}

	/* ホスト名の形式が誤っている場合、メッセージを出力する */
	rc = hvr_check_host_format(m_name);
	if (rc != 0) {
		fprintf(stderr, 
			"KALVxxxx-E hvrcluster: Invalid host name.\n");
		return (2);
	}
/*P1021243 end */

	/* ホスト再接続を行う処理を呼び出す */
	rc = reconnect_main(m_name);				/*P1021243*/
	return (rc);
}

/*# ******************************************************************
reconnect オペレーションメイン関数

返り値
  0 :		正常終了(成功)
  1 :		正常終了(一部成功)
  2 :		異常終了

ロック
 必須条件:	無し
 確保解放:	hvrcluster
 確保のみ:	無し
 解放のみ:	無し

特記事項
 clu_reconnect()より呼び出される

**********************************************************************/
int reconnect_main(							/*P1021243*/
	char	*m_name)	/* i : host名                        */ /*P1021243*/
{
	int	i;
	int	rc;		/*! 関数のリターンコード格納用       */
	int	retcode;	/*! reconnectの返り値格納用          */
	int	sv_errno;	/*! errnoの格納用                    */
	int	clufd;		/*! hvrcluster用fd                   */
	int	devfd;		/*! /dev/hvrctl用fd                  */
	char	cmdexec_host_name[HVR_MAX_HOSTNAME + 1];
				/*! コマンド実行したホストのホスト名称 */
	int	valid_host_num;	/*! 有効ホスト定義数                 */
	int	host_found;	/*! ホスト名検索結果                 */ /*P1021324*/
	int	retries;
	char	err_string[HVR_CMD_ERRSTRBUFSZ];
				/*! エラーメッセージ可変文字編集バッファ */
	FILE	*hostfd;	/*! ホスト定義ファイルアクセス       */
	FILE	*volfd;		/*! ボリュームエイリアス定義ファイルアクセス */
	
	struct hvr_clu_activate_arg 	activate_arg;
	struct hvr_clu_reconnect_arg 	reconnect_arg;
	struct hvr_repli_config_arg	config_arg;
	struct hvr_repli_online_arg	re_online_arg;
/* P1021323 delete */
	
	rc = 0;
	retcode = 0;
	sv_errno = 0;
	valid_host_num = 0;
	retries = 0;

	memset(cmdexec_host_name, 0, sizeof(cmdexec_host_name));	/*P1021316*/

	memset(&activate_arg, 0, sizeof(struct hvr_clu_activate_arg));
	
	/* ioctl用の構造体メンバを初期化する */
	/*! パラメータ定義の有無を判断するため、-1で初期化している */
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		activate_arg.hosts[i].udp_port    = -1;
		activate_arg.hosts[i].tcp_srcport = -1;
		activate_arg.hosts[i].tcp_dstport = -1;
	}
	/*! ****************************************************/
	/* ホスト定義ファイルのopen処理                        */
	/*! ****************************************************/
	hostfd = hvr_open_hosts_conf_file(HVR_CLU_OPE_RECONNECT);
	if (hostfd == NULL) {
		goto err1;
	}
	/*! ****************************************************/
	/* ボリュームエイリアス定義ファイルのopen処理          */
	/*! ファイルが存在することを事前に確認しておく         */
	/*! 解析はsetaliasオペレーションで行う                 */
	/*! ****************************************************/
	volfd = hvr_open_vol_conf_file(CMD_NAME_HVRCLUSTER);
	if (volfd == NULL) {
		goto err2;
	}
	/* ボリュームエイリアス定義ファイルのclose */
	fclose(volfd);
	
	/*! ****************************************************/
	/* コマンドの同時実行抑止                              */
	/*! ****************************************************/
	/* コマンドのロックを確保する */
	/* hvrclusterコマンドはクラスター構成前に実行するため、
	 * 同時実行を抑止する
	 */
	clufd = open(HVR_CLUFILE, O_RDONLY);
	if (clufd == -1) {
		sv_errno = errno;
		switch (sv_errno) {
		case ENOMEM:
			/*! メモリ不足 */
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Cannot allocate memory. errcode=%d,%d,%d\n",
				sv_errno, 0, (FILEID + __LINE__));
			break;
		default:
			/*! その他 */
			snprintf(err_string, sizeof(err_string),
				"%d,%d,%d", sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n",
				err_string);
			break;
		}
		goto err2;
	}
	
	/* コマンドのロックができるまで待つ */
	rc = flock(clufd, LOCK_EX);
	
	/*! コマンドのロックを確保できなかった場合、異常終了する。 */
	if (rc != 0) {
		sv_errno = errno;
		switch (sv_errno) {
		case EINTR:
			/*! シグナル割り込みで中断 */
			break;
		case ENOLCK:
			/*! メモリ不足 */
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Cannot allocate memory. errcode=%d,%d,%d\n",
				sv_errno, 0, (FILEID + __LINE__));
			break;
		case EINVAL:
			/* 引数不正 */
			/*! 内部エラー */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d", sv_errno, (FILEID + __LINE__));
			
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Internal error occurred. errcode=%s\n",
				err_string);
			break;
		default:
			/*! その他 */
			snprintf(err_string, sizeof(err_string),
				"%d,%d,%d", sv_errno, __LINE__, FILEID);
			
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n",
				err_string);
			break;
		}
		goto err3;
	}
	
	/*! ******************************************************/
	/* ioctlコマンド発行準備                                 */
	/*! ******************************************************/
	/* /dev/hvrctlをオープンする */
	devfd = open(HVR_DRVCTL_IFDEV_PATH, O_RDONLY);
	
	/* オープンに失敗した場合は、エラーメッセージを出力し、
	 * 返り値2で本関数を終了する。
	 */
	if (devfd == -1) {
		sv_errno = errno;
		switch (sv_errno) {
		case ENOMEM:
			/*! メモリ不足 */
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Cannot allocate memory. errcode=%d,%d,%d\n",
				sv_errno, 0, (FILEID + __LINE__));
			break;
/*P1021358 begin*/
		case ENOENT:
			/*! /dev/hvrctlが存在しない */
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Hitachi Volume Replication Driver was not loaded.\n");
			break;
/*P1021358 end*/
		default:
			/*! その他のエラー */
			snprintf(err_string, sizeof(err_string),
				"%d,%d,%d", sv_errno, __LINE__, FILEID);
			
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n",
				err_string);
			break;
		}
		goto err3;
	}
	
	/*! ****************************************************/
	/* ホスト定義ファイル(hvrhosts.conf)の解析             */
	/*! ****************************************************/
	rc = hvr_parse_hosts_conf_file(hostfd, 
				       &activate_arg, 
				       HVR_CLU_OPE_RECONNECT);
	if (rc != 0) {
		goto err4;
	}
	
	/* ホスト定義ファイルの全ての定義解析が完了 */
	/* ホストごとに必須パラメータが指定されているか確認する */
	rc = hvr_check_required_param_in_hostdef(
			&activate_arg, 
			&valid_host_num);
	if (rc != 0) {
		/* 必須パラメータが指定されていない、
		 * または自ホストの情報が定義されていない場合は
		 * エラー終了する
		 */
		goto err4;
	}

/*P1021316 begin */
	/*! ****************************************************/
	/* コマンド実行したホストのホスト名称取得              */
	/*! ****************************************************/
	rc = hvr_cmd_gethostname(cmdexec_host_name, &activate_arg);
	if (rc != 0) {
		/* 自ホストが見つからない場合はエラー */
		fprintf(stderr,
		    "KALVxxxx-E hvrcluster: Self host not found in hvrhosts.conf.\n");
		goto err4;
	}
/*P1021316 end */

/*P1021324 begin */
	/*! ****************************************************/
	/* -mオプションで指定されたホスト名の妥当性チェック    */
	/*! ****************************************************/
	host_found = 0;
	for (i = 0; i < valid_host_num; i++) {
		if (strncmp(m_name,
		    activate_arg.hosts[i].host_name,
		    HVR_MAX_HOSTNAME) == 0) {
			host_found = 1;
			break;
		}
	}

	if (host_found == 0) {
		fprintf(stderr,
		    "KALVxxxx-E hvrcluster: Specified host is invalid.\n");
		goto err4;
	}
/*P1021324 end */

	/* ホスト定義ファイルの解析結果をreconnect_argに設定する */
	memset(&reconnect_arg, 0, sizeof(struct hvr_clu_reconnect_arg));
	reconnect_arg.type = TYPE_RECONNECT_START;
	strncpy(reconnect_arg.host_name, 			/*P1021243*/
		m_name, sizeof(reconnect_arg.host_name));	/*P1021243*/
	reconnect_arg.activate.max_host_count = HVR_MAX_HOSTS;
	reconnect_arg.activate.valid_host_count = valid_host_num;
	
	reconnect_arg.activate.cluster_activate_timeout = 
			activate_arg.cluster_activate_timeout;
	reconnect_arg.activate.cluster_deactivate_timeout = 
			activate_arg.cluster_deactivate_timeout;
	reconnect_arg.activate.cluster_reconnect_timeout = 	    /*P1021253*/
			activate_arg.cluster_reconnect_timeout;	    /*P1021253*/
	reconnect_arg.activate.hab_online_tcp_timeout = 
			activate_arg.hab_online_tcp_timeout;
	reconnect_arg.activate.hvr_max_async_copy_ios = 	    /*P1021357*/
			activate_arg.hvr_max_async_copy_ios;	    /*P1021357*/
	
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		memcpy(&reconnect_arg.activate.hosts[i],
		       &activate_arg.hosts[i],
		       sizeof(struct hvr_clu_activate_arg_ent));
	}
	
	/*! ****************************************************/
	/* ioctlでreconnectコマンド(type=start)を発行する      */
	/*! ****************************************************/
	/* ioctlを発行し、HVRのクラスタにホストを再接続する */
	rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_CLUSTER_RECONNECT,
		   &reconnect_arg);
	
	if (rc != 0) {
		sv_errno = errno;
		/* ioctl失敗で終了 */
		switch (sv_errno) {
		case EINVAL:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d", sv_errno, (FILEID + __LINE__));
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Internal error occurred. errcode=%s\n",
				err_string);
			break;
		default:
			/*! その他エラー */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d", sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n",
				err_string);
			break;
		}
		/*! reconnectのioctl()の失敗により再接続できなかったため、返り値2 */
		retcode = 2;
		goto err_reconnect;
	}
	
	if (reconnect_arg.rc != RC_SUCCESS) {
		switch (reconnect_arg.rc) {
		case RC_ACTIVATION_ALREADY_ATTEMPT:
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: A prior activation attempt has been recorded.\n");
			break;
		case RC_TIMEDOUT:
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Operation timed out.\n");
			break;
/*P1021427 begin */
		case RC_CLST_READY_S:
			/* クラスタがReady(S)状態のため、reconnect不可 */
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Cluster status is Ready(S).\n");
			break;
/*P1021427 end */
		case RC_ENOMEM:
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Cannot allocate memory. errcode=%d,%d,%d\n",
				reconnect_arg.rc, 0, (FILEID + __LINE__));
			break;
/*P1021243 begin */
		case RC_ENOENT_HOST:
			/* ホスト名不正 */
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Specified host is invalid.\n");
			break;
/*P1021243 end */
/*P1021258 begin */
		case RC_CLU_RE_ACTIVATING:
			/* activate中 */
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Activate is in progress.\n");
			break;
/*P1021258 end */
/*P1021317 begin*/
		case RC_CLU_RE_NOACTIVATE:
			/* activateが未実施、または構造体初期化まで実施できていない */
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Activate is not complete.\n");
			break;
/*P1021317 end*/
/*P1021307 begin */
		case RC_CLU_RE_RECONERR:
			/* ネットワークの回復失敗 */
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Network recovery failed.\n"); /*P1021349*/
			break;
/*P1021307 end */
/*P1021389 begin */
		case RC_CLU_RE_ESTATUS:
			/* スプリットブレイン状態の可能性を検知した */
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Can't reconnect the host. Split-brain is occurring.\n");
			break;
		case RC_CLU_RE_EUPDATE:
			/* 共有メモリの回復失敗 */
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Failed to ensure the consistency of the shared resource.\n");
			break;
		case RC_CLU_RE_EBUSY:
			/* 他プロセスが共有メモリを使用しているため、再接続に失敗した */
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Can't reconnect the host. Another process is accessing the shared resources.\n");
			break;
/*P1021473 begin*/
		case RC_CLU_COMM_ECONNECT:
			/* 通信先と接続ができなかった */
			fprintf(stderr,
				"KALVxxxx-E hvrcluster: Failed to connect to the remote host.\n");
			break;
/*P1021473 end*/
/*P1021389 end */
		default:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d", reconnect_arg.rc, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n" ,
				err_string);
			break;
		}
/*P1021516 begin*/
		if (reconnect_arg.dsm_recovery_err == 1) {
			/*! reconnectのioctl()でdsm回復失敗
			 *  通信状態は確立できているため、
			 *  ioctlのTYPE_RECONNECT_ENDを発行し
			 *  相手ホストに結果を伝える。
			 */
			retcode = 1;
		} else {
			/*! reconnectのioctl()の失敗により
			 * 再接続できなかったため、返り値2 
			 */
			retcode = 2;
		}
/*P1021516 end*/
		goto err_reconnect;
	}
	
	/*! ************************************************************/
	/* hvrclusterコマンドreconnectオペレーションで指定した         */
	/* ホスト名でコマンドを実行している場合、以下を行う            */
	/*! ************************************************************/
	if (strncmp(m_name, cmdexec_host_name,
		     HVR_MAX_HOSTNAME) == 0) {
/*P1021323 begin */
		/*! ****************************************************/
		/* ndevの作成に必要なので、再接続完了後、エイリアスの再定義 */
		/* を必ず行う                                           */
		/*! ****************************************************/
		rc = vol_setalias(0, NULL, CMD_NAME_HVRCLUSTER);
		
		if (rc != 0) {
			/* エラーメッセージはvol_setalias内では出力済み */
			/*! 一部成功のため、返り値1 */
			retcode = 1;
			goto err_reconnect;
		}
/*P1021323 end */
		
		/*! ****************************************************/
		/* エイリアスの再定義完了後、擬似デバイスを構成する    */
		/*! ****************************************************/
		memset(&config_arg, 0, sizeof(struct hvr_repli_config_arg));
		config_arg.type = TYPE_CONFIG;
		
		rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_REPLI_RECONNECT_CONFIG, &config_arg);
		if (rc != 0) {
			sv_errno = errno;
			/* ioctl失敗で終了 */
			switch (sv_errno) {
			case EINVAL:
				/*! 引数不正 */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d", sv_errno, (FILEID + __LINE__));
				fprintf(stderr, 
					"KALVxxxx-E hvrcluster: Internal error occurred. errcode=%s\n" ,
					err_string);
				break;
			default:
				/*! その他エラー */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d", sv_errno, __LINE__, FILEID);
				fprintf(stderr, 
					"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n" ,
					err_string);
				break;
			}
			/*! 一部成功のため、返り値1 */
			retcode = 1;
			goto err_reconnect;
		}
		
		if (config_arg.rc != RC_SUCCESS) {
			/* config失敗 */
			switch (config_arg.rc) {
			case RC_TIMEDOUT:
				fprintf(stderr,
					"KALVxxxx-E hvrcluster: Operation timed out.\n");
				break;
			case RC_CLST_STATUS:
				fprintf(stderr,
					"KALVxxxx-E hvrcluster: Cluster status is not ready.\n");
				break;
			case RC_CONN_NOT_READY:
				/* 接続がReady状態ではない */
				fprintf(stderr, 
					"KALVxxxx-E hvrcluster: Network connection is not ready.\n");
				break;
			case RC_ENOMEM:
				/* メモリ確保に失敗 */
				fprintf(stderr, 
					"KALVxxxx-E hvrcluster: Cannot allocate memory. errcode=%d,%d,%d\n",
					config_arg.rc, 0, (FILEID + __LINE__));
				break;
			case RC_EIO:
				/* 管理領域の読み込みに失敗 */
				fprintf(stderr, 
					"KALVxxxx-E hvrcluster: Could not update replication management area.\n");
				break;
			case RC_DSM_ERR:			/*P1021556*/
				/* 通信エラー発生 */
				fprintf(stderr,			/*P1021556*/
					"KALVxxxx-E hvrcluster: Failed due to control data communication error.\n");	/*P1021556*/
				break;				/*P1021556*/
/*P1021441 delete */
			/* 内部矛盾 */
			case RC_INVALID_TYPE:
/*P1021556 delete */
			case RC_ERROR:
			case RC_EINVAL:
			default:
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d", config_arg.rc, __LINE__, FILEID);
				fprintf(stderr, 
					"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n",
					err_string);
				break;
			}
			/*! 一部成功のため、返り値1 */
			retcode = 1;
			goto err_reconnect;
		}
		
		/*P1021221 delete*/
		/*! ****************************************************/
		/* ホスト再接続時の擬似デバイスへのパラメータ設定は    */
		/* パラメータ定義ファイルの値ではなく、リーダーホストに*/
		/* 接続している擬似デバイスのパラメータ値を設定するため*/
		/* ここでは実行しない(P1021221)                        */
		/*! ****************************************************/
	
		/*! ****************************************************/
		/* パラメータ設定後、擬似デバイスを再onlineする        */
		/*! ****************************************************/
		memset(&re_online_arg, 0, sizeof(struct hvr_repli_online_arg));
		re_online_arg.type = TYPE_RE_ONLINE;
		
		for (retries = 0; retries < HVR_ONLINE_BUSY_RETRY_MAX; retries++) {
			rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_REPLI_ONLINE,
				&re_online_arg);
				
			if (rc != 0 || re_online_arg.rc != RC_ONLINE_BUSY) {
				break;
			}
			/* 他ホストでonline実施中(busy)の場合がある。
			 * リトライにてその完了を待つ */
			sleep(HVR_ONLINE_BUSY_RETRY_INTERVAL);
		}
		
		if (rc != 0) {
			sv_errno = errno;
			/* ioctl失敗で終了 */
			switch (sv_errno) {
			case EINVAL:
				snprintf(err_string, sizeof(err_string),
					 "%d,%d", sv_errno, (FILEID + __LINE__));
				fprintf(stderr, 
					"KALVxxxx-E hvrcluster: Internal error occurred. errcode=%s\n",
					err_string);
				break;
			default:
				/*! その他エラー */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d", sv_errno, __LINE__, FILEID);
				fprintf(stderr, 
					"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n",
					err_string);
				break;
			}
			/*! 一部成功のため、返り値1 */
			retcode = 1;
			goto err_reconnect;
		}
		
		if (re_online_arg.rc != RC_SUCCESS) {
			/* 再online失敗 */
			switch (re_online_arg.rc) {
			case RC_CLST_STATUS:
				/* クラスタがReady状態ではない*/
				fprintf(stderr, 
					"KALVxxxx-E hvrcluster: Cluster status is not ready.\n");
				break;
			case RC_CONN_NOT_READY:
				/* 接続がReady状態ではない */
				fprintf(stderr, 
					"KALVxxxx-E hvrcluster: Network connection is not ready.\n");
				break;
			case RC_ENOMEM:
				/* メモリ確保に失敗 */
				fprintf(stderr, 
					"KALVxxxx-E hvrcluster: Cannot allocate memory. errcode=%d,%d,%d\n",
					re_online_arg.rc, 0, (FILEID + __LINE__));
				break;
/*P1021223 begin*/
			case RC_ENOENT_HOST:
				fprintf(stderr, 
					"KALVxxxx-E hvrcluster: Could not read reconnected host information.\n");
				break;
			case RC_ONLINE_HOST_DISCONNECT:
				fprintf(stderr, 
					"KALVxxxx-E hvrcluster: Host disconnected.\n");
				break;
/*P1021223 end*/
/*P1021225 begin*/
			case RC_ONLINE_ERR_ONLINE:				/*P1021494*/
				fprintf(stderr, 
					"KALVxxxx-E hvrcluster: Hosts reconnection failed because an inconsistency was detected between the hosts while online.\n"); /*P1021492*/
				break;
/*P1021225 end*/
			case RC_ONLINE_BUSY:
				/* オンライン処理が既に動作中(リトライで完了待機したがタイムアウト) */
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d", re_online_arg.rc, __LINE__, FILEID);
				fprintf(stderr,	
					"KALVxxxx-E hvrcluster: The operation timed out because another online is currently running.\n");
				break;
			/* 内部矛盾 */
			case RC_INVALID_TYPE:
			case RC_DSM_ERR:
			case RC_ERROR:
			case RC_EINVAL:
			default:
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d", re_online_arg.rc, __LINE__, FILEID);
				fprintf(stderr, 
					"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n",
					err_string);
				break;
			}
			/*! 一部成功のため、返り値1 */
			retcode = 1;
			goto err_reconnect;
		}
	}
	
err_reconnect:
/*P1021255 begin*/
	/* TYPE_RECONNECT_STARTに失敗した場合(retcode==2)は、
	 * TYPE_RECONNECT_ENDを呼び出さない。
	 * STARTが失敗している場合はTCP接続が不完全な状態のため、
	 * ENDを呼び出すとハングアップまたは相手ホストでカーネルパニックが
	 * 発生する可能性がある。
	 */
	if (retcode == 2) {
		goto err4;
	}
/*P1021255 end*/
	/* reconnectの完了を待ち合わせるioctlを発行する */
	/*! reconnectの実行結果を格納する               */
	memset(&reconnect_arg, 0, sizeof(struct hvr_clu_reconnect_arg));
	reconnect_arg.type = TYPE_RECONNECT_END;
	reconnect_arg.reconnect_rc = retcode;
	strncpy(reconnect_arg.host_name,
		m_name, sizeof(reconnect_arg.host_name));	/*P1021255*/

	/*! ****************************************************/
	/* ioctlでreconnectコマンド(type=end)を発行する        */
	/*! ****************************************************/
	/* ioctlを発行し、HVRのクラスタにホストを再接続する */
	rc = ioctl(devfd, HVR_CTL_IOCTL_CMD_CLUSTER_RECONNECT,
		   &reconnect_arg);
	
	if (rc != 0) {
		sv_errno = errno;
		/* ioctl失敗で終了 */
		switch (sv_errno) {
		case EINVAL:
			snprintf(err_string, sizeof(err_string),
				 "%d,%d", sv_errno, (FILEID + __LINE__));
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Internal error occurred. errcode=%s\n",
				err_string);
			break;
		default:
			/*! その他エラー */
			snprintf(err_string, sizeof(err_string),
				 "%d,%d,%d", sv_errno, __LINE__, FILEID);
			fprintf(stderr, 
				"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n",
				err_string);
			break;
		}
		/*! 一部成功のため、返り値1 */
		retcode = 1;
	} else {
		if (reconnect_arg.rc != RC_SUCCESS) {
			switch (reconnect_arg.rc) {
			case RC_TIMEDOUT:
				fprintf(stderr,
					"KALVxxxx-E hvrcluster: Operation timed out.\n");
				break;
			case RC_ENOMEM:
				fprintf(stderr, 
					"KALVxxxx-E hvrcluster: Cannot allocate memory. errcode=%d,%d,%d\n",
					reconnect_arg.rc, 0, (FILEID + __LINE__));
				break;
			default:
				snprintf(err_string, sizeof(err_string),
					 "%d,%d,%d", 
					 reconnect_arg.rc, __LINE__, FILEID);
				fprintf(stderr, 
					"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n" ,
					err_string);
				break;
			}
			/*! 一部成功のため、返り値1 */
			retcode = 1;
		} else {
			/* リーダーホストの場合
			 * reconnect_rcに格納した自ホストの結果をreconnectの結果とする。
			 * リーダーホスト以外の場合
			 * reconnectコマンド(type=end)から返されるリーダーホストの
			 * reconnectオペレーションの結果を自ホストのreconnectの結果とする。
			 */
			retcode = reconnect_arg.reconnect_rc;
		}
	}
	
	/* /dev/hvrctlのclose */
	close(devfd);
	
	/* hvrclusterコマンドファイルのclose */
	close(clufd);
	
	/* ホスト定義ファイルのclose */
	fclose(hostfd);
	
	/* reconnectの実行結果をメッセージで出力する */
	if (retcode == 0) {
		/* 正常終了 */
		fprintf(stderr, 
			"KALVxxxx-I hvrcluster: Hosts reconnection succeeded.\n");
	} else if (retcode == 1) {
		/* 一部正常終了 */
		fprintf(stderr, 
			"KALVxxxx-E hvrcluster: Host reconnected, but replication pseudo devices could not be recovered.\n");
	} else if (retcode == 2) {
		/* エラー終了 */
		fprintf(stderr, 
			"KALVxxxx-E hvrcluster: Hosts reconnection failed.\n");
	} else {
		snprintf(err_string, sizeof(err_string),
			 "%d,%d,%d", 
			 reconnect_arg.reconnect_rc, __LINE__, FILEID);
		fprintf(stderr, 
			"KALVxxxx-E hvrcluster: Error occurred. errcode=%s\n" ,
			err_string);
	}
	
	/* 終了 */
	return (retcode);
	
	/*! ******************************************************/
	/*  以下、エラー処理                                     */
	/*! reconnect type=START発行前のエラー処理               */
	/*! ******************************************************/
err4:
	/* /dev/hvrctlのclose */
	close(devfd);
err3:
	/* hvrclusterコマンドファイルのclose */
	close(clufd);
err2:
	/* ホスト定義ファイルのclose */
	fclose(hostfd);
err1:
	fprintf(stderr, 
		"KALVxxxx-E hvrcluster: Hosts reconnection failed.\n");

	return (2);
}
