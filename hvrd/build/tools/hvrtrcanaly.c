/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


const char copyright[] =
"Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511\n";

const char license[] =
"Licensed Material of Hitachi, Ltd.\n\
Reproduction, use, modification or disclosure otherwise than\n\
permitted in the License Agreement is strictly prohibited.\n";


#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>

#include "hvr_macros.h"
#include "hvr_trace.h"
#include "hvrtrcanaly.h"
#include "hvrtrcanaly_struct.h"
#include "hvrtrcanaly_record.h"
#include "hvr_trace_common.h"
#include "hvr_trace_def.h"


/*# ****************************************************************************
独自トレース解析コマンドの使用方法を標準エラー出力に出力する

返り値
 無し
 
ロック
 必須条件: 無し
 確保解放: 無し
 確保のみ: 無し
 解放のみ: 無し
 
特記事項
 無し

*******************************************************************************/
void usage(void)
{
	/* 独自トレース採取コマンドの使用方法を
	 * 標準エラー出力に出力する(メッセージカタログ使用) */
	fprintf(stderr, HVR_MSGSTR_TRCANALY_USAGE);
}


/*# ****************************************************************************
独自トレース採取コマンドで採取した独自トレースファイルを解析し、
解析結果をテキスト形式で標準出力へ出力する

返り値
 0: 	正常終了
 1:	異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 コマンド引数
 	trace_file:	解析するトレースファイルを指定する。
 			指定できるファイルは、独自トレース採取コマンドで採取した
 			トレースファイルに限る。

 本コマンドは非公開コマンドである

*******************************************************************************/
int main(
	int	argc,			/* i : 実行時に指定された引数の数   */
	char	*argv[])		/* i : 実行時に指定された引数の配列 */
{
	int	trc_fd;			/*! トレースファイル用ファイル記述子 */
	char 	*trace_file;		/*! トレースファイルの名前 */
	unsigned char 	*buf;		/*! トレースファイルの内容を格納する
					 *  バッファ
					 */
	unsigned char	*buf_ptr;	/*! トレースファイルの内容を指し示す
					 * ポインタ
					 */
	struct hvr_trc_info	trc_info;
					/*! 独自トレース全体の管理情報バッファ
					 */
	int	read_size; 		/*! トレースファイルから読み込んだ
					 *  バイト数
					 */
	int	i, j;			/*! ループカウンタ */
	unsigned int	k;		/*! ループカウンタ */
	int	rc;			/*! リターンコード */
	int	repl_idx;		/* レプリケーション擬似デバイス用カウンタ */
	
	unsigned char *hbase;
	unsigned char *hhost;
	unsigned char *hconnection;
	int	hbase_size;		/*! hvr_base構造体のサイズ */
	int	hhost_size;		/*! hvr_host構造体のサイズ */
	int	hconnection_size;	/*! hvr_connection構造体のサイズ */
	int	alloc_size;		/*! 独自トレース解析用バッファのサイズ */ 
	char	ver_buf[HVR_VERS_LEN];	/*! hvrdlのバージョン */
//	char	s1, s2;			/*! hvrdlのバージョン(限定コード) */
//	unsigned char	*pbuf;
//	unsigned char	*dbuf;
//	unsigned char	*bbuf;
//	unsigned char	*dmbuf;

	/*! コマンドラインオプションの解析はph2以降 */

	/*! 本コマンドは一般ユーザ権限でも実行可能 */

	/* もし引数が１つではなかった場合は以下を実行する */
	if (argc != 2) {
		/*@ エラーメッセージを標準エラー出力へ出力する */
		fprintf(stderr, HVR_MSGSTR_TRCANALY_ESYNTAX);

 		/*@ 本コマンドの使用方法を標準エラー出力に出力する */
		usage();

		/*@ エラー（1）で異常終了する */
		return (1);
	}


	/* トレースファイル名を取得する。 */
	trace_file = argv[1];


	/* 解析するトレースファイル(trace_file)をopenする */
	trc_fd = open(trace_file, O_RDONLY);

	/* もしopenエラーが発生した場合は以下を実行する */
	if (trc_fd < 0) {
		/*@ エラーメッセージを標準エラー出力へ出力する */
		fprintf(stderr, HVR_MSGSTR_TRCANALY_EOPEN);

		/*@  エラー（1）で異常終了する */
		return (1);
	}

	/* 独自トレース全体の管理情報の内容を出力する */
	/*@ 独自トレース全体の管理情報の内容をtrace_fileから読み込む */
	read_size = read(trc_fd, &trc_info, HVR_TRC_INFO_SIZE);

	/*@ もし読み込みエラーが発生した場合は以下を実行する */
	if(read_size == -1) {
		/*@ エラーメッセージを標準エラー出力へ出力する */
		fprintf(stderr, HVR_MSGSTR_TRCANALY_EACCESS,
			errno, __LINE__);

		close(trc_fd);
		return (1);
	} else if (read_size != HVR_TRC_INFO_SIZE) {
		/*@ エラーメッセージを標準エラー出力へ出力する */
		fprintf(stderr, HVR_MSGSTR_TRCANALY_ENOTSUPPORT);

		/*@ エラー(1)で異常終了する */
		close(trc_fd);	
		return (1);
	}

	/*@ もしtrace_fileがhsdtrcrptコマンドの出力したファイルでない場合
	 *  (hsdtrcrptコマンドで出力したファイルかどうかはファイルの先頭8バイト
	 *  がhvrdlのバージョン表記でない場合)
	 */
	/* 本hvrdlのバージョン(文字列)を設定する */
	memset(ver_buf, 0, sizeof(ver_buf));
#if 0
	s1 = '\0';
	s2 = '\0';
	if ((HVR_S1 == 0) && (HVR_S2 == 0)) {
		snprintf(ver_buf, HVR_VERS_LEN + 1, "%02d-%02d", 
		    HVR_VV, HVR_RR);
	} else {
		if ((HVR_S1 == 0) && (HVR_S2 != 0)) {
	    	/* 限定コードが0で修正版がある場合、限定コードに/を設定する */
	  		s1 = '/';
	  		s2 = HVR_S2 + 'A' -1;
	  	} else {
	    	/* それ以外の場合はアルファベットを設定する */
	    		if (HVR_S1 != 0) {
	      			s1 = HVR_S1 + 'A' -1;
	    		}
	    		if (HVR_S2 != 0) {
	      			s2 = HVR_S2 + 'A' -1;
			}
	  	}
	  	snprintf(ver_buf, HVR_VERS_LEN + 1, "%02d-%02d-%c%c", 
		    HVR_VV, HVR_RR, s1, s2);
        }
#endif

	strncpy(ver_buf, HVR_VERSION, sizeof(ver_buf));


	/* トレースファイルを採取したhvrdlのバージョンと
	 * 本hvrdlのバージョンを比較する
	 */
	rc = strncmp(trc_info.version, ver_buf, HVR_VERS_LEN);
	if (rc != 0) {
		/*@ エラーメッセージを標準エラー出力へ出力する */
		fprintf(stderr, HVR_MSGSTR_TRCANALY_ENOTSUPPORT);

		/*@ エラー(1)で異常終了する */
		close(trc_fd);	
		return (1);
	}
	printf("hvrdl version: %s\n", trc_info.version);

	/*@ 独自トレース全体の管理情報の内容を出力する */
	printf(HVR_TRCANALY_HORIZONTAL_RULE);
	printf("trc_info(size = %zu(0x%zx)):\n", sizeof(trc_info), sizeof(trc_info));
	printf("trc_info.version		= %s\n", trc_info.version);
	printf("trc_info.trc_size		= %zu(0x%zx)\n",
	    trc_info.trc_size, trc_info.trc_size);
	printf("trc_info.trc_io			= %u(0x%x)\n",
	    trc_info.trc_io, trc_info.trc_io);
	printf("trc_info.hvr_info_size		= %u(0x%x)\n",
	    trc_info.hvr_info_size, trc_info.hvr_info_size);


	/* 各構造体のサイズを取得する。 */
	hbase_size = hvr_get_hvr_base_size();
	hhost_size = hvr_get_hvr_host_size();
	hconnection_size = hvr_get_hvr_connection_size();


	/* 独自トレースを読み込むバッファを確保する。 */

	/*@ 確保するバッファのサイズを求める。 */
	alloc_size = trc_info.hvr_info_size;

//	if (alloc_size < lu_info_size + ltrtbl_size) {
//		alloc_size = lu_info_size + ltrtbl_size;
//	}
//	if (alloc_size < hcmnd_size) {
//		alloc_size = hcmnd_size;
//	}

	/*@ 採取するサイズが多少不一致でもトレース表示できるよう、
	 *  1024バイト余分にバッファ領域を確保する
	 */
	alloc_size += 1024;

	/*@ 個数がデバイス数に依存しないhvrdlの構造体を
	 *  格納する領域を確保する
	 */
	buf = (unsigned char *)malloc(alloc_size);

	/*@ もし領域を確保できなかった場合はエラーメッセージを
	 *  出力してエラー(1)で異常終了する
	 */
	if (buf == NULL) {
		fprintf(stderr, HVR_MSGSTR_TRCANALY_ENOMEM,
			errno, alloc_size, __LINE__);

		close(trc_fd);	
		return (1);
	}		

	/* デバイス数に個数が依存しないhvrdの構造体の内容を出力する */
	/*@ trace_fileからデバイス数に個数が依存しないhvrdの
	 *  全構造体のサイズ分を読み込み、トレース表示用バッファへ格納する
	 */
	read_size = read(trc_fd, buf, trc_info.hvr_info_size);
	if ((unsigned int)read_size != trc_info.hvr_info_size) {
		/*@ エラーメッセージを出力する */
		fprintf(stderr, HVR_MSGSTR_TRCANALY_EACCESS,
			errno, __LINE__);

		/*@  エラー（1）で異常終了する */
		close(trc_fd);	
		free(buf);
		return (1);
	}
	buf_ptr = buf;

	/*@ hvr_base構造体の内容を出力する */
	printf(HVR_TRCANALY_HORIZONTAL_RULE);
	printf("hvr_base (size = %d(0x%x)):\n", 
		hbase_size, hbase_size);
	hbase = buf_ptr;
	hvr_print_hvr_base(hbase);
	buf_ptr += hbase_size;

	/* クラスタ内の各hvr_host構造体とそのhvr_hostに
	 * 関連するhvr_connection構造体の内容を出力する
	 */
	printf(HVR_TRCANALY_HORIZONTAL_RULE);
	printf("hhost_size (size = %d(0x%x)):\n", 
		hhost_size, hhost_size);
	printf("hconnection_size (size = %d(0x%x)):\n", 
		hconnection_size, hconnection_size);

	/* host[0],connections[0],...,connections[3],
	 * host[1],connections[0],...,connections[3],
	 * ...
	 * host[3],connections[0],...,connections[3],
	 */
	for (i = 0; i < HVR_MAX_HOSTS; i++) {
		hhost = buf_ptr;
		hvr_print_hvr_host(hhost);
		buf_ptr += hhost_size;
		for (j = 0; j < HVR_MAX_CONNECTION; j++) {
			hconnection = buf_ptr;
			hvr_print_hvr_connection(hconnection);
			buf_ptr += hconnection_size;
		}
	}
	
	/* トレース面の内容を出力する */
	/*@ 初期主要処理面の内容を出力する */
	hvr_print_trace(trc_fd);

	/*@ 主要処理面の内容を出力する */
	hvr_print_trace(trc_fd);

	/*@ 初期I/Oエラー面の内容を出力する */
	hvr_print_trace(trc_fd);

	/*@ I/Oエラー面の内容を出力する */
	hvr_print_trace(trc_fd);

	/*@ 全レプリケーション擬似デバイスに関連する
	 *  独自トレースを出力する
	 */
	repl_idx = 0;
	for (k = 0; k < trc_info.trc_io; k++) {
		printf(HVR_TRCANALY_HORIZONTAL_RULE);
		printf("rpl[%d]\n", repl_idx);
		repl_idx++;
		printf(HVR_TRCANALY_HORIZONTAL_RULE);
		/*@ I/O面の内容を出力する */
		hvr_print_trace(trc_fd);
	}

	free(buf);

	/* 正常終了値 0をリターンする */
	return 0;
}


/*#*****************************************************************************
トレース面の内容をテキスト形式で標準出力に出力する

返り値
 0:		成功
 -EINVAL: 	トレースファイルを読み込めなかった
 -ENOMEM: 	トレース面の内容を表示するのに十分なメモリ領域が存在しなかった
 
ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し

特記事項
 無し

*******************************************************************************/
int hvr_print_trace(
	int	fd)	/* i : トレースファイルのファイル記述子	 */
{
	struct hvr_trc_header	trc_head;	/*! トレース面ヘッダ */
	union hvr_trc_record	*trc_record;	/*! トレースレコード */
	int record_size;		/*! トレースレコードのバイト数
					 */
	int trcbuf_size;		/*! トレース面領域のバイト数 */
	int offset;			/*! トレース面領域の先頭からの
					 *   オフセット
					 */
	unsigned char *trcbuf; 		/*! トレース面の出力用バッファ */
	unsigned char trcdata[HVR_MAX_TRC_SIZE];
					/*! トレースデータのバッファ */
	int trcdata_id;			/*! トレースID */
	int trcdata_size;		/*! トレースデータのバイト数 */
	int trcdata_sec;		/*! トレースデータ採取時刻(秒) */
	int trcdata_usec;		/*! トレースデータ採取時刻(マイクロ秒)
					 */
	time_t sec;			/*! カレンダー時刻への変換用変数(秒) */
	struct tm *date;		/*! カレンダー時刻の格納変数 */
	int rc;				/*! リターンコード */
	int disp_record;		/*! トレースレコード表示可否フラグ */


	trcdata_sec  = 0;
	trcdata_usec = 0;

	/*@ トレースファイルからトレースヘッダの内容を読み込む */
	rc = read(fd, &trc_head, sizeof(struct hvr_trc_header));

	/*@ もし読み込めなかった場合はエラー(-EINVAL)でリターンする */
	if (rc != sizeof(struct hvr_trc_header)) {
		return (-EINVAL);
	}

	/*@ 読み込んだ内容を出力する */
	printf(HVR_TRCANALY_HORIZONTAL_RULE);

	/*@ トレース面の名前を表示する */
	switch (trc_head.kind) {
	case HVR_TRC_MAIN_INIT:
		printf("HVR_TRC_MAIN_INIT");
		break;
	case HVR_TRC_MAIN:
		printf("HVR_TRC_MAIN");
		break;
	case HVR_TRC_IOERR_INIT:
		printf("HVR_TRC_IOERR_INIT");
		break;
	case HVR_TRC_IOERR:
		printf("HVR_TRC_IOERR");
		break;
	case HVR_TRC_IO:
		printf("HVR_TRC_IO");
		break;
	default:
		/*! 面の指定が不正であった場合は、
		 *  面の格納先を示す値を即値で表示する
		 */
		printf("HVR_DEFAULT (kind = %d(0x%x)",
		    trc_head.kind, trc_head.kind);
	}

	trcbuf_size = trc_head.trcbuf_size;
	printf(" (size = %d(0x%x)):\n", 
		trcbuf_size, trcbuf_size);

	record_size = trc_head.record_size;
	printf("record_size = %d(0x%x)\n", 
		record_size, record_size);
	printf("trcbuf_addr = %p\n", 
		trc_head.trcbuf_addr);
	printf("trcbuf_offset = %d(0x%x)\n", 
		trc_head.off.trcbuf_offset,
		trc_head.off.trcbuf_offset);
	printf("trcbuf_size = %d\n", trcbuf_size);
	printf("trcbuf_logical_size = %d\n", 
		trc_head.trcbuf_logical_size);
	printf("filled_init_trc = %d\n", 
		trc_head.filled_init_trc);

	/*@ トレース面が採取できていない場合は0リターンする */
	if (trcbuf_size == 0) {
		return (0);
	}

	/*@ トレース面のサイズ分の領域を確保する */
	trcbuf = (unsigned char *)malloc(trcbuf_size);

	/*@ もしトレース面のサイズ分の領域を確保できなかったら
	 *  エラー(-ENOMEM)でリターンする。
	 */
	if (trcbuf == NULL) {
		fprintf(stderr, HVR_MSGSTR_TRCANALY_ENOMEM, 
			errno, trcbuf_size, __LINE__);

		return (-ENOMEM);
	}
	/*@ トレースファイルからトレース面のサイズ分を読み込み
	 *  確保した領域に格納する
	 */
	rc = read(fd, trcbuf, trcbuf_size);

	/*@ もし読み込めなかった場合はエラー(-EINVAL)でリターンする */
	if (rc != trcbuf_size) {
		free(trcbuf);
		close(fd);
		return (-EINVAL);
	}

	/*@ トレース解析の開始点（オフセット）をカレントオフセット
	 *　(面上で最も古いレコードが格納されている場所）とする
	 */
	offset = trc_head.off.trcbuf_offset;
	trc_record = (union hvr_trc_record *)(trcbuf + offset);


	/*@ カレントオフセットから先頭トレースレコードまでの
	 *  継続トレースレコードと空レコード(id=0x0000)を読み飛ばす
	 */
	while ((trc_record->fe.id == HVR_T_EMPTY) ||
	      ((trc_record->fe.id & HVR_TRC_FOLLOWING_FLAG) == 
		    HVR_TRC_FOLLOWING_FLAG)) {
		offset = (offset + record_size) % trcbuf_size;
		trc_record = (union hvr_trc_record *)(trcbuf + offset);
		/*@ トレース面を一周した場合は0リターンする */
		if (offset == trc_head.off.trcbuf_offset) {
			free(trcbuf);
			return (0);
		} 
	}

	trcdata_id = 0;
	trcdata_size = 0;
	disp_record = 0;

	/*@ トレース面の全てのトレースレコードを出力する */
	while (1) { 
		/*@ 次に読むレコードが先頭トレースレコード、あるいは
		 *  次に読むレコードのオフセットがカレントオフセット
		 *  と等しい場合
		 */
		if (((trc_record->te.id & HVR_TRC_FOLLOWING_FLAG) == 
		    HVR_T_EMPTY) || (offset == trc_head.off.trcbuf_offset)) {
			/*@ 先頭トレースレコードを読み込んでいる場合 */
			if (disp_record == 1) {
			 	sec = (time_t)trcdata_sec;
 				date = localtime(&sec);

				/*@ カレンダー時刻に変換できなかった場合 */
				if (date == NULL) {
					printf("%d.%06d(the calender time cannot represent)  ", 
						trcdata_sec, trcdata_usec);
				} else {
					/*@ 時刻を表示する  */
					printf("%04d-%02d-%02d %02d:%02d:%02d.%06d  ",
						date->tm_year + 1900, date->tm_mon + 1,
						date->tm_mday, date->tm_hour,
						date->tm_min, date->tm_sec,
						trcdata_usec);
				}

				/*@ 独自トレース構造体を各メンバごとに
				 *  表示する
				 */
				hvr_print_record(trcdata_id,
						 trcdata,
						 trcdata_size);

				/*@ 読み込んだトレースデータの通算バイト数が
				 *  最大トレースデータのバイト数以上の場合は
				 *  「INCOMPLETE_TRACE_DATA  」をテキスト出力
				 *  した後にトレースデータを16進出力する
				 */
				if (trcdata_size >= HVR_MAX_TRC_SIZE) {
					hvr_print_dump("INCOMPLETE_TRACE_DATA  ",
					    trcdata, HVR_MAX_TRC_SIZE);

				}
				printf("\n");

				/*@ 次のレコードのトレースIDが0x0000または
				 *  カレントオフセットまで読み込んだ場合は
				 *  トレースデータの表示を終了する
				 */
				if (trc_record->te.id == HVR_T_EMPTY ||
				    (offset == trc_head.off.trcbuf_offset)) {
					break;
				}
				trcdata_size = 0;
			} else {
				/*@ 空レコードの場合はトレースデータの表示を
				 *  終了する(ありえない条件)
				 */
				if (trc_record->te.id == HVR_T_EMPTY) {
					break;
				}
		
			}
			/*@ 先頭トレースレコードの内容を読み込む */
			trcdata_id = trc_record->te.id;
			trcdata_sec = trc_record->te.sec;
			trcdata_usec = trc_record->te.usec;
			memcpy(trcdata, trc_record->te.data,
				HVR_TOP_TRC_SIZE);
			trcdata_size += HVR_TOP_TRC_SIZE;
			disp_record = 1;
		} else {
			/*@ 継続トレースレコードを読み込む */
			memcpy(trcdata + trcdata_size, trc_record->fe.data,
			    HVR_FOLLOWING_TRC_SIZE);
			trcdata_size += HVR_FOLLOWING_TRC_SIZE;
		}
		/*@ オフセットをレコードサイズ分更新する */
		offset = (offset + record_size) % trcbuf_size;
		trc_record = (union hvr_trc_record *)(trcbuf + offset);
	}
	/*@ トレース表示の終わりを示す横罫線を表示する */
	printf(HVR_TRCANALY_HORIZONTAL_RULE);

	
	/*@ 本関数で確保した領域を解放する */
	free(trcbuf);

	/*@ 成功(0)をリターンする */
	return (0);
}

/*# ****************************************************************************
変数vernameの内容buf(sizeバイト)を16進表示する。

返り値
 0:	成功 
 
ロック
 必須条件: 無し
 確保解放: 無し
 確保のみ: 無し
 解放のみ: 無し
 
特記事項
 無し

*******************************************************************************/
int hvr_print_dump(
	char *varname, 
	void *buf, 
	int size)
{
	int		i;
	unsigned char	*cbuf;


	cbuf = (unsigned char *)buf;
	printf("%s =", varname);

	for (i = 0 ; i < size; i++) {
		if (i % 4 == 0) { 
			printf(" %02x", cbuf[i]);
		} else {
			printf("%02x", cbuf[i]);
		}
	}
	printf("  ");

	return (0);
}

/*# ****************************************************************************
timespec変数を時刻形式で表示する。

返り値
 0:     成功
 -1:    失敗

ロック
 必須条件: 無し
 確保解放: 無し
 確保のみ: 無し
 解放のみ: 無し

特記事項
 無し

*******************************************************************************/
int hvr_print_timeval(
	struct timespec tv)
{
	char	time_str[25];
	time_t	tm;
	struct	tm *local_tm;

	tm = tv.tv_sec;

	local_tm = localtime(&tm);
	if (local_tm == NULL) {
		printf("%ld.%06ld(the calender time cannot represent)\n",
			tv.tv_sec, tv.tv_nsec);
		return (-1);
	}
	strftime(time_str, sizeof(time_str), "%Y/%m/%d %H:%M:%S", local_tm);
	printf("%s\n", time_str);

	return 0;
}
