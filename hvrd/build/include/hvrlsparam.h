/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/* P1010131 add file */

#ifndef _HVR_HVRLSPARAM_H
#define _HVR_HVRLSPARAM_H

#include "hvr_param.h"

/* 拡張syslog出力時の発行元プログラム名 */
#define HVRL_LSPARAM_IDENT		"hvrlsparam"

/* パラメータ属性を標準出力へ出力するときのフォーマットを格納する配列の長さ
 */
#define PARAM_ATTR_FORMAT_SIZE		32

/* ヘッダ表示される文字列 */
#define H_PARAMETER			"parameter"
#define H_DEFAULT			"default"
#define H_RANGE				"range"
#define H_STEP				"step"

struct hvr_param_value_list {
	char devname[HVR_MAX_DEVNAME + 1];
	int  vol_rd_rcount;		/* vol_rd_rcount パラメータ値 */
	int  vol_rd_timeout;		/* vol_rd_timeoutパラメータ値 */
	int  vol_wr_rcount;		/* vol_wr_rcount パラメータ値 */
	int  vol_wr_timeout;		/* vol_wr_timeoutパラメータ値 */
	int  rpl_timeout;		/* rpl_timeoutパラメータ値 */
	struct hvr_param_value_list *next;
};
typedef struct hvr_param_value_list param_dev_t;

struct hvr_param_attr_list {
	char param_name[HVR_PARAM_MAX_NAME + 1];
	unsigned int	flag;		/* フラグ */
	char default_value[PARAM_ATTR_FORMAT_SIZE];
	char range[PARAM_ATTR_FORMAT_SIZE];
	char step[PARAM_ATTR_FORMAT_SIZE];
	struct hvr_param_attr_list *next;
};
typedef struct hvr_param_attr_list param_attr_t;

typedef struct hvr_param_ls_max_len {
	int param_name;		/* parameterの最大文字列長 */
	int default_value;	/* defaultの最大文字列長 */
	int range;		/* rangeの最大文字列長 */
} parammax_len_t;

#define HVR_CMD_COMMENT_VOL		"Volume"
#define HVR_CMD_COMMENT_RPL		"Replication"

/* 関数のプロトタイプ宣言 */
extern void hvrlsparam_usage(void);
extern int main(int argc, char *argv[]);
extern int hvrlsparam_argcheck(int argc, char *argv[], uint *flag, 	/*P1020316*/
			       char devname[], char paramname[], 
			       int *paramname_len);
extern int hvrlsparam_option_d(int flag, char *devname,				/*P1020316*/
			       char *paramname);
extern int hvrlsparam_option_null(int flag);						/*P1020316*/
extern int print_param_value(int flag, char *devname, 				/*P1020316*/
			     char *paramname);
//extern int print_param_vdev(int flag, char *devname, 
//			    char *paramname, param_dev_t *head_disk);
extern int print_param_rdev(int flag, char *devname, 
			    char *paramname, param_dev_t *head_disk);
extern int hvrlsparam_option_a(int flag, char *devname,	/*P1010505*//*P1020316*/
			       char *paramname);		/*P1010505*/
extern int print_param_attr(int flag, char *paramname,
			    int max_param_len, int max_default_len,
			    int max_range_len, param_attr_t *head_disk);
extern int print_attr(param_attr_t *cur_disk, int max_param_len,
		      int max_default_len, int max_range_len);
extern int param_dev_free(param_dev_t *head_disk);
extern int param_attr_free(param_attr_t *head_disk);

#endif /* _HVR_HVRLSPARAM_H */
