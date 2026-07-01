/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

#ifndef __HVR_NVME_H
#define __HVR_NVME_H

#include "hvr_macros.h"

/* NVMe Identify関連 */
/* NVMe Admin CommandのIdentifyのopcode */
#define HVR_NVME_ADMIN_CMD_IDENTIFY		0x06
/* NVMe Admin CommandのIdentifyのCHSの指定 */
#define HVR_NVME_IDENTIFY_CHS_NAMESPACE		0x00
#define HVR_NVME_IDENTIFY_CHS_CONTROLLER	0x01
/* Identifyコマンドの応答のデータサイズ */
#define HVR_NVME_IDENTIFY_DATA_SIZE		4096

/* NVMeデバイスのSerial NumberとModel Number */
#define HVR_NVME_SN_LEN			20
#define HVR_NVME_MN_LEN			40

/* Identifyの応答の先頭からSerial Numberまでのオフセット */
#define HVR_NVME_IDENTIFY_OFFSET_SN	4
/* Identifyの応答のModel Numberの終端から全応答の終端までのサイズ */
#define HVR_NVME_IDENTIFY_REMANING_SIZE	(HVR_NVME_IDENTIFY_DATA_SIZE \
				- HVR_NVME_IDENTIFY_OFFSET_SN \
				- HVR_NVME_SN_LEN \
				- HVR_NVME_MN_LEN)

/* Identifyコマンド(CHS=0x1(Controller))の応答 */
struct hvr_nvme_identify {
	char	_hvr_reserved_1[HVR_NVME_IDENTIFY_OFFSET_SN];
	char	serial_number[HVR_NVME_SN_LEN];
	char	model_number[HVR_NVME_MN_LEN];
	char	_hvr_reserved_2[HVR_NVME_IDENTIFY_REMANING_SIZE];
};

/* Identifyで取得したボリュームの情報の格納用構造体 */
struct hvr_identify_volinfo {
	char	devicename[HVR_MAX_VOLUME_DEVICENAME];	/* /dev/以下のボリュームの
							 * ファイル名(nvmeXnY)
							 */
	char	model_number[HVR_NVME_MN_LEN];		/* Model Number */
	char	serial_number[HVR_NVME_SN_LEN + 1];	/* Serial Number *//*P1010522*/
	char	alias_name[HVR_MAX_ALIASNAME + 1];	/* ボリュームのエイリアス名 P1010114*/
};

#endif /* __HVR_NVME_H */
