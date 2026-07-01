/***********************************************************************

	HA Logger Kit for Linux:
	Copyright (C) 2007, 2011, Hitachi, Ltd.
	Author(s): Kenta Yamasaki <kenta.yamasaki.dg@hitachi.com>
	           Nobuyoshi Oohori <oohori-n@hitachisoft.jp>

	2007/07/02 first version release.
	2007/08/27 add _hraslogserv().
	2007/10/01 modify hraslogopt_st.
	2008/06/30 version 02-01 release.
	2008/12/12 version 02-02 release.
	2010/03/15 version 02-05 release.
	2011/08/31 version 03-00 release.

***********************************************************************/

#ifndef _HRASLOG_H
#define _HRASLOG_H


/***********************************************************************
	macro
***********************************************************************/
#define OPEN_RASLOG	0
#define CLOSE_RASLOG	1
#define GET_INFO	2


/***********************************************************************
	struct
***********************************************************************/
struct hraslogopt_st {
	int	func_code;
	int	ver;
	int	rev;
	int	rver;
	int	wver;
	char	reserved[12];
};


/***********************************************************************
	function prototype
***********************************************************************/
/* hraslog_link.c */
extern int _hraslogserv(struct hraslogopt_st *);
extern int _hraslog(const char *, const char *, unsigned int, const char *);
extern int _hraslogcheck(void);
extern int _hraslog_savenvram(void);

/* hraslog.c */
extern int __hraslog(const char *, const char *, unsigned int, const char *, void *);
extern int __hraslog_nvram_debug(int);


/***********************************************************************
	extern
***********************************************************************/
/* hraslog_link.c */
extern struct module *_hraslog_mod;
extern int (*_hraslog_symbol)(const char *, const char *, unsigned int, const char *, void *);

/* for Linux Tough Dump */
extern struct notifier_block *hraslog_die_notifier;


#endif /* ! _HRASLOG_H */
