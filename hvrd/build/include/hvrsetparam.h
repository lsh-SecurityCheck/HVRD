/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/* P1010125 add file */

#ifndef _HVR_HVRSETPARAM_H
#define _HVR_HVRSETPARAM_H

#include "hvr_param.h"

/* 拡張syslog関連 */
#define HVR_SETPARAM_IDENT	"hvrsetparam"	/* 拡張syslog出力時の
						 * 発行元プログラム名
						 */

/*
 * 実行可否を問うダイアログ関連
 */
#define HVR_SETPARAM_INPUTBUFSZ	80	/* ダイアログ応答用バッファのサイズ */

/*
 * パラメタ定義ファイル関連
 */
/* パラメータ定義ファイルへのファイルパス */
#define HVR_PARAMCONFFILE	"/etc/hvrparam.conf"

/* パラメタ定義ファイルの最大サイズ */
#define HVR_SETPARAM_CONFFSIZE	(1024 * 1024 * 10)

/* 確保するトークンの数 */
#define HVR_TOKEN_NUM	20

/* 関数のプロトタイプ宣言 */
extern void usage(void);
/*P1021203 delete*/
int setparam_reset_main(char *devname, int devfd);
#endif /* _HVR_HVRSETPARAM_H */
