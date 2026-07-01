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
#include <stddef.h>
#include <string.h>
#include <limits.h>
#include <sys/resource.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <nl_types.h>


#include "hvrtrcrpt.h"
#include "hvr_trace.h"
#include "hvr_trace_def.h"

/*# ****************************************************************************
独自トレース採取コマンドの使用方法を標準エラー出力に出力する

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
	 * 標準エラー出力に出力する(メッセージカタログは使用しない)
	 */
	fprintf(stderr, HVR_MSGSTR_TRCRPT_USAGE);
}

/*# ****************************************************************************
/dev/hvrtrcから独自トレース情報を取り出し、引数で指定したファイルに
バイナリ形式で出力する

返り値
 0:	正常終了
 1:	異常終了
 
ロック
 必須条件: 無し
 確保解放: 無し
 確保のみ: 無し
 解放のみ: 無し
 
特記事項
 コマンドの引数
	trace-file: 独自トレース情報を出力するファイル名を指定する

 本コマンドは非公開コマンドである

*******************************************************************************/
int main(
	int	argc,		/* i : 実行時に指定された引数の数 */
	char	*argv[])	/* i : 実行時に指定された引数の配列 */
{
	uid_t	uid;			/*! ユーザID */
	int	chrdev_trc_fd;		/*! /dev/hvrtrc用の
					 *  ファイル記述子
					 */
	char 	trace_file[PATH_MAX];	/*! トレースファイルの名前 */
	int	trc_fd;			/*! トレースファイル用ファイル記述子 */
	unsigned char 	*buf;		/*! トレースファイルの内容を格納する
					 *  バッファ
					 */
	ssize_t	size;			/*! トレースファイルの内容のサイズ  */
	ssize_t	read_size;		/*! /dev/hvrtrcから読み出した
					 *  サイズ
					 */
	unsigned char	trc_info_buf[HVR_TRC_INFO_SIZE];
					/*! 独自トレース全体の管理情報バッファ
					 */
	ssize_t	rc;			/*! リターンコード */
	struct rlimit	rlim = {RLIM_INFINITY, RLIM_INFINITY};
					/*! リソース制限（無制限） */

	/*! 標準エラー出力への出力はメッセージカタログを使用せずに行う。 */
	/* もしroot権限を持たないユーザが本コマンドを実行した場合は
	 * 以下を実行する
	 */
	uid = getuid();
	if (uid != 0) {
		/*@ エラーメッセージを標準エラー出力へ出力する */
		fprintf(stderr, HVR_MSGSTR_TRCRPT_EPERMSION);

		/*@ エラー（1）で異常終了する */
		return (1);
	}

	/*! 領域確保の制限を抑制する */
	setrlimit(RLIMIT_DATA, &rlim);

	/* もし引数が１つではなかった場合は以下を実行する */
	if (argc != 2) {
		/*@ エラーメッセージを標準エラー出力へ出力する */
		fprintf(stderr, HVR_MSGSTR_TRCRPT_ESYNTAX);

 		/*@ 本コマンドの使用方法を標準エラー出力に出力する */
		usage();

		/*@ エラー（1）で異常終了する */
		return (1);
	}

	/* 独自トレースの/devファイル(/dev/hvrtrc)をopenする */
	chrdev_trc_fd = open(HVR_CHRDEV_TRC_ABPATH, O_RDWR);

	/* もしopenエラーが発生した場合はエラーメッセージを出力して異常終了する
	 */
	if (chrdev_trc_fd == -1) {
		/*@ エラーメッセージを標準エラー出力へ出力する */
		fprintf(stderr, HVR_MSGSTR_TRCRPT_ECHRDEVOPEN);

		/*@ エラー（1）で異常終了する */
		return (1);
	}

	/* /dev/hvrtrcへhvrtrcrptの開始通知の文字列を書き込む */
	rc = write(chrdev_trc_fd, HVR_TRCRPT_START_MSG, 
		   HVR_TRCRPT_START_MSG_SIZE);
	if (rc < 0) {
		fprintf(stderr, HVR_MSGSTR_TRCRPT_ECHRDEVACCESS,
			errno, __LINE__);

		close(chrdev_trc_fd);
		return (1);
	}

	/* /dev/hvrtrcから独自トレース情報を読み出す */
	/*@ 独自トレース全体の管理情報(/dev/hvrtrcの先頭32バイト)から
	 *  独自トレース全体のサイズを取得する
	 */
	rc = read(chrdev_trc_fd, trc_info_buf,
		  HVR_TRC_INFO_SIZE);
	if (rc < 0) {
		fprintf(stderr, HVR_MSGSTR_TRCRPT_ECHRDEVACCESS,
			errno, __LINE__);

		close(chrdev_trc_fd);
		return (1);
	}
	memcpy(&size,
	       trc_info_buf + offsetof(struct hvr_trc_info,trc_size),
	       sizeof(size_t));
	
	/*@ 独自トレース全体のサイズ（バイト数）取得時と
	 *  独自トレース採取時の全体のサイズ（バイト数）では差異がある可能性が
	 *  あるため、1.2倍の領域を確保する
	 */
	size = (ssize_t)(size * 1.2);

	/*@ 独自トレース情報の格納領域を確保する */
	buf = (unsigned char *)malloc(sizeof(unsigned char) * size);


	/*@ もし独自トレース情報の格納領域が確保できなかった場合
	 *  は以下を実行する
	 */
	if (buf == NULL) {
		/*@ エラーメッセージを標準エラー出力へ出力する */
		fprintf(stderr, HVR_MSGSTR_TRCRPT_ENOMEM,
			errno, size, __LINE__);
	
		/*@ エラー（1）で異常終了する */
		close(chrdev_trc_fd);
		return (1);
	}

	/*@ 独自トレース情報を読み込み、格納領域に格納する */
	/*! 読み込み時はhvr_trc_read関数内の処理が実行される */
	/* read()の第3引数に2GB-4KB以上を指定しても、OSの処理により
	 * ドライバ側に渡る値は2GB-4KBにされてしまうため、値を1/4にして
	 * ドライバ側で4倍にする。
	 * 最大で3バイト少なくなるが必要量の1.2倍の領域を確保しているため
	 * 不足することはない。
	 */
	rc = read(chrdev_trc_fd, buf, (ssize_t)(size / 4));
	/* もし読み込みに失敗した場合はエラーメッセージを出力して異常終了する */
	if (rc < 0) {
		fprintf(stderr, HVR_MSGSTR_TRCRPT_ECHRDEVACCESS,
			errno, __LINE__);
		
		close(chrdev_trc_fd);
		return (1);
	}
	read_size = rc;

	strncpy(trace_file, argv[1], PATH_MAX);

	/* 引数で指定されたファイル(trace-file)をopenする */
	trc_fd = open(trace_file, O_WRONLY | O_CREAT | O_EXCL, 
		      HVR_TRC_FILE_MODE);

	/* もしopenエラーが発生した場合は以下を実行する */
	if (trc_fd == -1) {
		/* ファイルが既に存在する場合は、以下を実行する */
		if (errno == EEXIST) {
			fprintf(stderr, HVR_MSGSTR_TRCRPT_EEXIST);
		
			close(chrdev_trc_fd);
			return (1);
		}
		/* 上記以外のopenエラーの場合は以下を実行する */
		fprintf(stderr, HVR_MSGSTR_TRCRPT_ETRCOPEN);
		
		close(chrdev_trc_fd);
		return (1);
	}

	/* 読み出した独自トレース情報をtrace-fileに出力する */
	while (read_size > 0) {
		rc = write(trc_fd, buf, read_size);

		/* もし出力に失敗した場合はエラーメッセージを出力して
		 * 異常終了する
		 */
		if (rc == -1) {
			fprintf(stderr, HVR_MSGSTR_TRCRPT_ETRCACCESS,
				errno, __LINE__);
			
			close(chrdev_trc_fd);
			close(trc_fd);
			return (1);
		}
		read_size -= rc;
		buf += rc;
	}

	/* 各種解放処理を行う */
	close(chrdev_trc_fd);
	close(trc_fd);

	/* 正常終了値 0をリターンする */
	return (0);
}
