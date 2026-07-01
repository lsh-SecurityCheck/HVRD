/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/* P1010118 add file */

#ifndef _HVR_TRCANALY_H
#define _HVR_TRCANALY_H

#ifdef __KERNEL__
#include <linux/time.h>
#include <linux/time64.h>
#else
#include <time.h>
#endif

#define HVR_MSGSTR_TRCANALY_ESYNTAX \
	"KALVxxxx-E hvrtrcanaly: Syntax error.\n"
#define HVR_MSGSTR_TRCANALY_USAGE \
	"KALVxxxx-I Usage: hvrtrcanaly trace-file\n"
#define HVR_MSGSTR_TRCANALY_EOPEN \
	"KALVxxxx-E hvrtrcanaly: Cannot open trace-file.\n"
#define HVR_MSGSTR_TRCANALY_ENOTSUPPORT \
	"KALVxxxx-E hvrtrcanaly: Not supported trace file format.\n"
#define HVR_MSGSTR_TRCANALY_ENOMEM \
	"KALVxxxx-E hvrtrcanaly: Cannot allocate memory. errcode=%d,%d,%d\n"
#define HVR_MSGSTR_TRCANALY_EACCESS \
	"KALVxxxx-E hvrtrcanaly: An error occurred while accessing trace-file. errcode=%d,%d\n"

#define HVR_TRCANALY_HORIZONTAL_RULE \
"--------------------------------------------------------------------------------\n"

void usage(void);
int hvr_print_trace(int fd);
int hvr_print_dump(char *varname, void *buf, int size);
int hvr_print_timeval(struct timespec tv);

#endif /* _HVR_TRCANALY_H */
