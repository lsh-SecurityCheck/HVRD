/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/* P1010118 add file */

#ifndef _HVR_TRCRPT_H
#define _HVR_TRCRPT_H

#define THIS_COMMAND    "hvrtrcrpt"
	/* 本コマンドの名前 */
#define HVR_CHRDEV_TRC_ABPATH  "/dev/hvrtrc"
	/* 独自トレース採取用/devファイルの絶対パス */
#define HVR_TRCRPT_MSG_MAX   256
	/* エラーメッセージ用バッファのサイズ */

#define HVR_MSGSTR_TRCRPT_EPERMSION \
	"KALVxxxx-E hvrtrcrpt: Permission denied.\n"
#define HVR_MSGSTR_TRCRPT_ESYNTAX \
	"KALVxxxx-E hvrtrcrpt: Syntax error.\n"
#define HVR_MSGSTR_TRCRPT_USAGE \
	"KALVxxxx-I Usage: hvrtrcrpt trace-file\n"
#define HVR_MSGSTR_TRCRPT_ECHRDEVOPEN \
	"KALVxxxx-E hvrtrcrpt: Cannot open '/dev/hvrtrc'.\n"
#define HVR_MSGSTR_TRCRPT_ETRCOPEN \
	"KALVxxxx-E hvrtrcrpt: Cannot create trace-file.\n"
#define HVR_MSGSTR_TRCRPT_ENOMEM \
	"KALVxxxx-E hvrtrcrpt: Cannot allocate memory. errcode=%d,%ld,%d\n"
#define HVR_MSGSTR_TRCRPT_ECHRDEVACCESS \
	"KALVxxxx-E hvrtrcrpt: An error occurred while accessing '/dev/hvrtrc'. errcode=%d,%d\n"
#define HVR_MSGSTR_TRCRPT_ETRCACCESS \
	"KALVxxxx-E hvrtrcrpt: An error occurred while accessing trace-file. errcode=%d,%d\n"
#define HVR_MSGSTR_TRCRPT_EEXIST \
	"KALVxxxx-E hvrtrcrpt: trace-file already exists.\n"

void usage(void);
	/* 本コマンドの使用方法を表示する */

#endif /*! _HVR_TRCRPT_H */
