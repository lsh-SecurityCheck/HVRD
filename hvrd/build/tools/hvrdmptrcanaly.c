
/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


/* hvr_print_trace()を読み込む*/
#define main __main_disabled
#include "hvrtrcanaly.c"
#undef main


#define HVR_MSGSTR_DMPTRCANALY_ESYNTAX \
	"KALVxxxx-E hvrdmptrcanaly: Syntax error.\n"
#define HVR_MSGSTR_DMPTRCANALY_USAGE \
	"KALVxxxx-I Usage: hvrdmptrcanaly trace-file\n"
#define HVR_MSGSTR_DMPTRCANALY_EOPEN \
	"KALVxxxx-E hvrdmptrcanaly: Cannot open trace-file.\n"

/*# ****************************************************************************
OSダンプより抽出をした独自トレース部分のみのバイナリデータを
テキストに変換し標準出力する

返り値
 0: 	正常終了
 1:	異常終了

特記事項
 本コマンドは非公開かつパッケージrpmに含まれないコマンドである
 本コマンドは、hvrdmptrcrptコマンドでOSのパニック時のダンプから抽出をしたデータ
 のみに対応する。(hvrtrcrptコマンドの出力とは形式が異なる。)
  
*******************************************************************************/
int main(int argc, char	*argv[])
{
	char 	*trace_file;		/*! トレースファイルの名前 */
        int	trc_fd;			/*! トレースファイル用ファイル記述子 */
	int	i;
	int	rc;


	if (argc != 2) {
		fprintf(stderr, HVR_MSGSTR_DMPTRCANALY_ESYNTAX);
		fprintf(stderr, HVR_MSGSTR_TRCANALY_USAGE);
		return (1);
	}

	trace_file = argv[1];
	trc_fd = open(trace_file, O_RDONLY);
	if (trc_fd < 0) {
		fprintf(stderr, HVR_MSGSTR_DMPTRCANALY_EOPEN);
		return (1);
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

	/*@ レプリケーション擬似デバイスのIO面を出力　*/
	for (i=0; ;i++) {
		printf(HVR_TRCANALY_HORIZONTAL_RULE);
		printf("rpl[%d]\n", i);
		printf(HVR_TRCANALY_HORIZONTAL_RULE);
		/*@ I/O面の内容を出力する */
		rc = hvr_print_trace(trc_fd);
		if (rc != 0) {
                        /* ファイルを読み切ったら終了 */
			break;
		}
	}
        return 0;
}


