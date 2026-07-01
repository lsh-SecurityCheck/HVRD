/***************************************************************************SCI*
** @ All Rights Reserved. Copyright (C) 1994, 2003, Hitachi, Ltd. P-1618-211  **
** @ All Rights Reserved. Copyright (C) 2001, 2007, Hitachi, Ltd. P-1B2C-E111 **
** @ All Rights Reserved. Copyright (C) 2001, 2003, Hitachi, Ltd. P-1M2C-1111 **
** @ All Rights Reserved. Copyright (C) 2004, 2008, Hitachi, Ltd. P-9V2C-E111 **
** @ All Rights Reserved. Copyright (C) 2018, Hitachi, Ltd. P-832C-E111		  **
** @ All Rights Reserved. Copyright (C) 2018, Hitachi, Ltd. P-832C-E112		  **
** @ All Rights Reserved. Copyright (C) 2020, 2022, Hitachi, Ltd. P-852C-E111 **
** @ All Rights Reserved. Copyright (C) 2020, 2022, Hitachi, Ltd. P-852C-E112 **
** @ All Rights Reserved. Copyright (C) 2025, Hitachi, Ltd. P-872C-E111		  **
** @ All Rights Reserved. Copyright (C) 2025, Hitachi, Ltd. P-872C-E112		  **
** name		=  HA_mon.h														  **
** func		=  ＨＡモニタの提供ヘッダファイル								  **
**               (1)ＨＡモニタ提供関数のリターンコードの定義				  **
**               (2)ＨＡモニタ提供関数のプロトタイプ宣言					  **
** date		=  93/05/31	by  高橋  康弘										  **
*******************************************************************************/

#ifndef	MON_HA_MON_H					/*	ヘッダファイルの				  */
#define	MON_HA_MON_H					/*	２重定義チェック				  */

/** リターンコードの定義  *****************************************************/
#define	MON_NORMAL			0			/* 正常								  */
#define		MON_STS_ONLINE		1		/*   オンライン起動					  */
#define		MON_STS_STANDBY		2		/*   スタンバイ起動					  */
#define		MON_STS_TERMINATE	3		/*   スタンバイ終了					  */
#define		MON_STS_HOTSTANDBY	4		/*   ホットスタンバイ再開始			  */
#define		MON_STS_INTRABORT	5		/*   当要求/報告の処理中にmon_abort	  */
										/*   要求が割り込みました。処理を	  */
										/*   中断します。				#10628*/
#define		MON_STS_STANDBY2	6		/*   スタンバイ起動		  R3_017200002*/
										/*   (実行サーバレス)	  R3_017200002*/
#define		MON_STS_STANDBY3	7		/*   スタンバイ起動		  R3_017200002*/
										/*   (ﾓﾆﾀﾓｰﾄﾞ実行ｻｰﾊﾞﾚｽ)  R3_017200002*/
			/** HVRD用の結果詳細値の定義************************* R3_018000006*/
#define		MON_PROB_OWN				128	/*ﾚﾌﾟﾘ元の通信障害	  R3_018000006*/
#define		MON_PROB_OPO				129	/*ﾚﾌﾟﾘ先の通信障害	  R3_018000006*/
#define		MON_PROB_EQU				130	/*ﾚﾌﾟﾘ元/先差異なし	  R3_018000006*/

#define		MON_RESET_SUCCESS			138	/*ﾘｾｯﾄ要求成功  	  R3_018000006*/
#define		MON_RESET_CONNECTION_FAIL	139	/*ﾘｾｯﾄ要求失敗。	  R3_018000006*/
											/*HAﾓﾆﾀ処理中に通信ｴﾗｰ			  */
#define		MON_RESET_REQUEST_FAIL		140	/*ﾘｾｯﾄ要求失敗。  	  R3_018000006*/
											/*要求不正		 	 			  */
											
#define		MON_RESULT_COMPLETE 		148	/*ﾘｾｯﾄ完了済		  R3_018000006*/
#define		MON_RESULT_PROCESSING		149	/*ﾘｾｯﾄ実行中	  	  R3_018000006*/
#define		MON_RESULT_CONNECTION_FAIL  150	/*ﾘｾｯﾄ失敗			  R3_018000006*/
											/*HAﾓﾆﾀ処理中に通信ｴﾗｰ			  */
#define		MON_RESULT_REQUEST_FAIL     151	/*ﾘｾｯﾄ失敗		      R3_018000006*/
											/*要求不正					  	  */
#define		MON_RESULT_TIME_OUT      	152 /*ﾘｾｯﾄ失敗		  	  R3_018000006*/
											/*HAﾓﾆﾀ処理中に通信ﾀｲﾑｱｳﾄ		  */
												
#define		MON_STALE_SUCCESS   		158	/*stale化に成功	 	  R3_018000006*/
#define		MON_STALE_HVRD_FAIL 		159	/*stale化に失敗		  R3_018000006*/
											/*HVRD側で失敗					  */
#define		MON_STALE_HAMON_FAIL		160	/*stale化に失敗	  	  R3_018000006*/
											/*HAﾓﾆﾀ側で失敗					  */
			/******************************************************************/
			
#define	MON_NOEXIST			1			/* モニタが存在しない				  */
#define		MON_ER_IDINVL		1		/*   共有メモリ存在せず。			  */
#define		MON_ER_MHEAD		2		/*   共有メモリがモニタのでない。	  */
#define		MON_ER_NOEXEC		3		/*   モニタが動作していない。		  */

#define	MON_EPARAM			2			/* 引数の値が不当な数値である。		  */
#define		MON_ER_PIDINVL		1		/*   ptlpidがプロセスID番号の範囲を	  */
										/*   超えている。					  */
#define		MON_ER_SVIDINVL		2		/*   指定したサーバIDが存在しない。	  */
#define		MON_ER_STRSIZ		3		/*   pathの文字列長が関数内のﾊﾞｯﾌｧ	  */
										/*   ｻｲｽﾞを超えている。				  */
#define		MON_ER_SEQINVL		4		/*   ｼｰｹﾝｽｴﾗｰ 関数発行順序不正。#10628*/
#define		MON_ER_SVDUPL		5		/*   同一名のｻｰﾊﾞを起動しようとした。 */
										/*   二重起動しようとした。		#10628*/
#define		MON_ER_NOSUPPORT	6		/*   未サポートの要求を受けた AX#15003*/
#define		MON_ER_ENTRYFULL	7		/*    空き要素無し			　R6#18002*/
#define		MON_ER_INDEX		8		/*  　ｲﾝﾃﾞｯｸｽﾘｽﾄ中、１つ以上のR6#18002*/
										/*    要素でｼｰｹﾝｽｴﾗｰ発生	  R6#18002*/
#define		MON_ER_ARGINVL		9		/*   引数で指定された値が不正 R6#18002*/

#define	MON_SERVSTOP		3			/* サーバ停止要求。再起動不可。 #10628*/
										/* 主な要因はHAﾓﾆﾀのユーザ定義ミス。  */

#define	MON_EXECRETRY		4			/* サーバ再起動要求。			#10628*/
										/* 主な要因はペアサーバが終了中が	  */
										/* あげられる。						  */

#define	MON_SYSERR			5			/* システムの異常。				#10628*/
										/* システムコールのエラー時には		  */
										/* 詳細ｺｰﾄﾞinfにerrnoの値が入る。	  */
										/* 当エラーコードでリターンした場合	  */
										/* サーバは再起動を試みる事。		  */
#define	MON_TERMCMD_ERR		61			/* HAモニタ予約			  AX#012202004*/

#define	MON_NOT_RECV		6			/* まだHAﾓﾆﾀから受信してない  R6#18002*/

#define	MON_SWAPCHK_OK		0			/* 計画切替連絡済みを意味する。	#10628*/
#define	MON_SWAPCHK_NG		-1			/* 計画切替連絡はしていない。	#10628*/


/** HVRD用のリターンコードの定義**********************************R3_018000006*/
#define MON_NOTFOUND			128		/* 引数に指定したﾎｽﾄ名のﾓﾆﾀがない     */
										/* 						  R3_018000006*/
#define MON_CONFIGERR			129		/* ｴｰｼﾞｪﾝﾄ構成ではない	  R3_018000006*/
#define MON_EPARAM_NOSUPPORT  	130		/* ﾘｸｴｽﾄｺｰﾄﾞ誤りまたは
										/* ﾘｸｴｽﾄｺｰﾄﾞ未ｻﾎﾟｰﾄ		  R3_018000006*/
#define MON_EPARAM_INVALID_HOST	131		/* 引数の構造体のメンバーの値が不当   */
										/*						  R3_018000006*/
										
/****************以下のリターンコードは今後なくなる。**************************/
#define		MON_ER_NOFILE		4		/* 制御ファイルが存在しない。		  */
#define		MON_ER_FSIZE		5		/* 制御ファイルサイズが違う。		  */
#define		MON_ER_FHEAD		6		/* 制御ファイルヘッダが異なる。		  */

#define	MON_ACCESS			8			/* accessシステムコールでエラー		  */
#define	MON_OPEN			9			/* openシステムコールでエラー		  */
#define	MON_SHMAT			10			/* shmatシステムコールエラー		  */
#define	MON_SHMDT			11			/* shmdtシステムコールエラー		  */
#define	MON_SOCKET			12			/* socketシステムコールエラー		  */
#define	MON_CONNECT			13			/* connectシステムコールエラー		  */
#define	MON_WRITE			14			/* writeシステムコールエラー		  */
#define	MON_READ			15			/* readシステムコールエラー			  */
#define	MON_INVGROUP		16			/* ＨＡモニタとグループIDが違う		  */
/******************************************************************************/

/** マクロ定数の定義  *********************************************************/
#define	MON_OWNPID			-1			/* 提供関数内でプロセスIDをｇｅｔする */
#define	MON_NAMESZ			1001		/* ネームバッファサイズ			#10769*/

/** mon_controlの要求定義 ********************************************AX#15003*/
#define	MON_STANDBY_END		0x0e		/* 待ち状態サーバの停止要求	  AX#15003*/
#define	MON_STANDBY_END_FROMONL	0x10	/* 実行系からの待機停止	  R3_016800003*/
										/*							  AX#15003*/
/** mon_control用パラメータ定義  *************************************AX#15003*/
struct	mon_parm{						/*							  AX#15003*/
	union{								/*							  AX#15003*/
		/* MON_CONTROL_STANDBY_END要求のときに使用するパラメタ		  AX#15003*/
		struct	sby_end{				/*							  AX#15003*/
			char		name[MON_NAMESZ];					/*		  AX#15003*/
										/* サーバホームディレクトリ	  AX#15003*/
										/* のパスを指定する			  AX#15003*/
			char		resv2[7];		/*							  AX#15003*/
			int			inf;			/* エラー詳細値格納エリア	  AX#15003*/
			char		resv3[524];		/*							  AX#15003*/
		} sbyend_req;					/*							  AX#15003*/
	}mtext;								/*							  AX#15003*/
};										/*							  AX#15003*/

/** mon_connect, mon_standby構造体の共通部分 *************************R6#18002*/
#define	MON_NONBLOCK_EYECATHER_SIZE	(4)	/* アイキャッチャーのサイズ	  R6#18002*/
#define MON_NONBLOCK_EYECATHER	"#HA#"	/* アイキャッチャー			  R6#18002*/
struct	mon_nonblock_inf	{			/*                            R6#18002*/
	char	eye_catcher[4];				/* アイキャッチャー			  R6#18002*/
	int		fds;						/* 送受信用fds                R6#18002*/
	char	status;						/* ステータス                 R6#18002*/
	char	case_inf;					/* 拡張ステータス情報		  R6#18002*/
	char	recv_inf;					/* 拡張ステータス情報2		  R6#18002*/
	char	syscall;					/* 拡張ステータス情報3		  R6#18002*/
	long	ptlpid;						/* 監視pidの待避			  R6#18002*/
	char	reserve[32];				/* 拡張用                     R6#18002*/
};										/*                            R6#18002*/

/** mon_connect構造体 ************************************************R6#18002*/
struct		mon_connect_param	{		/*                            R6#18002*/
	struct	mon_nonblock_inf	systeminf;/* HAモニタ内部情報		  R6#18002*/
	long	id;							/* サーバ識別子		          R6#18002*/
	long	rc;							/* リターン値		          R6#18002*/
	int		inf;						/* 詳細値					  R6#18002*/
	char	name[MON_NAMESZ];			/* サーバ名称へのポインタ     R6#18002*/
	char	reserve1[3];				/* 予備						  R6#18002*/
};										/*                            R6#18002*/

/** mon_standby構造体 ************************************************R6#18002*/
struct		mon_standby_param	{		/*                            R6#18002*/
	struct	mon_nonblock_inf	systeminf;/* HAモニタ内部情報		  R6#18002*/
	long	id;							/* サーバ識別子				  R6#18002*/
	long	rc;							/* リターン値				  R6#18002*/
	int		inf;						/* 詳細値					  R6#18002*/
	char	reserve1[4];				/* 予備						  R6#18002*/
};										/*                            R6#18002*/
/** mon_connect、mon_standby構造体中のステータスの定義                R6#18002*/
#define MONMONL_STATUS_CHECK	'C'		/* CHECK応答受信待ち		  R6#18002*/
#define MONMONL_STATUS_CONNECT	'N'		/* CONNECT応答受信待ち		  R6#18002*/
#define MONMONL_STATUS_STANDBY	'S'		/* STANDBY応答受信待ち		  R6#18002*/
#define MONMONL_STATUS_RECVEND	(0x00)	/* 応答受信完了(初期状態)	  R6#18002*/

/** 待機停止要求時の実行サーバ停止種別の定義						  AX#1AV02*/
#define	MON_NORMALEND			'N'		/*	実行サーバ正常停止		  AX#1AV02*/
#define	MON_PLANEND				'P'		/*	実行サーバ計画停止		  AX#1AV02*/

/** サーバの状態取得要求 *****************************************R6#013000026*/
#define	MONMONL_APIVER_00		(0x00)	/* APIの要求ﾊﾞｰｼﾞｮﾝ		  R6#013000026*/
										/*						  R6#013000026*/
/** mon_control_hvrd用のマクロ定数の定義 ******:******************R3_018000006*/
#define	MON_HVRD_HOST_NAME_MAX			33/* ﾚﾌﾟﾘ先の名称の					  */
										  /* null文字含む最大長	  R3_018000006*/
#define	MON_HVRD_REPLI_DEV_NAME_MAX		33/* ﾚﾌﾟﾘ用疑似ﾃﾞﾊﾞｲｽ名称の			  */
										  /* null文字含む最大長   R3_018000006*/

/** mon_control_hvrd用の要求定義 *********************************R3_018000006*/
#define	MON_HVRD_NETWORK_CHECK			0x11/*AZ切り離しまたはAZ系切替判定機能*/
											/*					  R3_018000006*/
#define	MON_HVRD_REQ_HOST_RESET			0x12/*ﾚﾌﾟﾘ先ﾘｾｯﾄ要求機能  R3_018000006*/
#define	MON_HVRD_RESULT_HOST_RESET		0x13/*ﾚﾌﾟﾘ先ﾘｾｯﾄ要求の結果取得機能	  */
											/* 					  R3_018000006*/
#define	MON_HVRD_HVR_DEV_STALE			0x14/*ﾚﾌﾟﾘ先疑似ﾃﾞﾊﾞｲｽのstale変更機能 */
											/*					  R3_018000006*/

/** mon_control_hvrd用のパラメータ *******************************R3_018000006*/
/*API発行側が64ビットを考慮して、32ビットでも64ビットでも問題ない R3_018000006*/
/*メンバしかいれない（long、ポインタ要注意）					  R3_018000006*/
struct	mon_control_hvrd_parm{			/*						  R3_018000006*/
	int if_version;						/*HVRDとのｲﾝﾀ-ﾌｪｰｽﾊﾞｰｼﾞｮﾝ R3_018000006*/
	union{								/*						  R3_018000006*/
		/* MONPRC_HVRD_NETWORK_CHECK要求のときに使用するパラメタ  R3_018000006*/
		struct hvrd_network_check{		/*						  R3_018000006*/
			int  result;				/*実行結果を格納する	  R3_018000006*/
			char reserved1[4];			/*						  R3_018000006*/
			char host[33];				/*通信状況を比較するﾚﾌﾟﾘ先の名称	  */
										/*						  R3_018000006*/
			char reserved2[87];			/*拡張用				  R3_018000006*/
		}network_check;					/*						  R3_018000006*/
		/* MONPRC_HVRD_REQ_HOST_RESET要求のときに使用するパラメタ R3_018000006*/
		struct hvrd_req_host_reset{		/*						  R3_018000006*/
			int  result;				/*実行結果を格納する	  R3_018000006*/
			char reserved1[4];			/*						  R3_018000006*/
			char host[33];				/*ﾘｾｯﾄするﾚﾌﾟﾘ先の名称	  R3_018000006*/
			char reserved2[87];			/*拡張用				  R3_018000006*/
		}req_host_reset;				/*						  R3_018000006*/
		/* MONPRC_HVRD_RESULT_HOST_RESET要求のときに使用するパラメタ		  */
		/*														  R3_018000006*/
		struct hvrd_result_host_reset{	/*						  R3_018000006*/
			int result;					/*実行結果を格納する	  R3_018000006*/
			char reserved1[4];			/*						  R3_018000006*/
			char host[33];				/*ﾘｾｯﾄ結果を取得するﾚﾌﾟﾘ先の名称	  */
										/*						  R3_018000006*/
			char reserved2[87];			/*拡張用				  R3_018000006*/
		}result_host_reset;				/*						  R3_018000006*/
		/* MONRPC_HVRD_HVR_DEV_STALE要求のときに使用するパラメタ  R3_018000006*/
		struct hvrd_hvr_dev_stale{		/*						  R3_018000006*/
			int  result;				/*実行結果を格納する	  R3_018000006*/
			int  cmd_rc;				/*staleｺﾏﾝﾄﾞのﾘﾀｰﾝ値	  R3_018000006*/
			char host[33];				/*staleにするﾚﾌﾟﾘ先の名称 R3_018000006*/
			char reserved1[7];			/*						  R3_018000006*/
			char repli_dev[33];			/*staleにするﾚﾌﾟﾘ疑似ﾃﾞﾊﾞｲｽの名称	  */
										/*						  R3_018000006*/
			char reserved2[7];			/*						  R3_018000006*/
			char reserved3[40];			/*拡張用				  R3_018000006*/
		}hvr_dev_stale;					/*						  R3_018000006*/
	}request;							/*						  R3_018000006*/
};										/*						  R3_018000006*/
										

/** 関数の定義  ***************************************************************/
extern	long mon_connect();				/* ＨＡモニタと接続する。			  */
extern	long mon_standby();				/* 待機完了を報告する。				  */
extern	long mon_complete();			/* 実行起動完了を報告する。			  */
extern	long mon_abort();				/* 異常終了を報告する。				  */
extern	long mon_normalend();			/* 正常終了を報告する。				  */
extern	long mon_planend();				/* 計画停止を報告する。				  */
extern	long mon_runstamp();			/* 正常稼働中を報告する。			  */
extern	long mon_patrols();				/* 監視開始を要求する。				  */
extern	long mon_patrole();				/* 監視終了を要求する。				  */
extern	long mon_swapent();				/* 計画切替連絡情報の登録をする。	  */
extern	long mon_swapchk();				/* ＨＡモニタからの連絡か確認する。	  */
extern	long mon_retryover();			/* 再起動限界を報告する。	  R6#18017*/
extern	long mon_control();				/* ＨＡモニタに各種要求をする AX#15003*/
extern	long mon_connect_send();		/* 非ブロック版mon_connect()  R6#18002*/
extern	long mon_connect_recv_multi();	/* mon_connect_send()受信用   R6#18002*/
extern	long mon_standby_send();		/* 非ブロック版mon_standby()  R6#18002*/
extern	long mon_standby_recv_multi();	/* mon_standby_send()受信用   R6#18002*/
extern	long mon_ends();				/* 待機停止通知を要求する。   AX#1AV02*/
extern  long mon_control_hvrd(unsigned char, struct mon_control_hvrd_parm *);
										/* HVRD用関数			  R3_018000006*/
#endif
										/*  end of HA_mon.h					  */
