/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdint.h>
#include <dirent.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <errno.h>
#include <linux/nvme_ioctl.h>

#include "hvr_cmd_common.h"
#include "hvr_ioctl.h"
#include "hvr_nvme.h"

#define FILEID  HVR_FILEID_CMD_NVME_COMMON	/*P1010119*/

/*# ****************************************************************************
NVMeデバイスに対しIdentifyコマンドを発行して、装置名称と装置製番を取得する関数

返り値
 0	正常終了
 非0	異常終了

ロック
 必須条件:	無し
 確保解放:	無し
 確保のみ:	無し
 解放のみ:	無し
 
特記事項
 無し
*******************************************************************************/
int hvr_indetify_volinfo(
	char *dev_filename,			/* i  : NVMeデバイスのブロックデバイスの
						 *	ファイル名(例:nvmeXnY)
						 */
	struct hvr_identify_volinfo *vol, 	/* o  : 取得したボリュームの情報 *//*P1010119*/
	char *cmdname)				/* i  : 本関数を呼び出したコマンド名 *//*P1010119*/
{
	int rc;					/* 本関数の戻り値 */
	int i;					/* ループ用変数 */
	int fd;					/* NVMeデバイスのブロックデバイスの
						 * ファイルディスクリプタ
						 */
	int sv_errno;				/* エラーメッセージに出力するerrnoの格納用 */
	struct hvr_nvme_identify *buf_identify;	/* Identifyコマンドの応答を格納するバッファ */
	struct nvme_admin_cmd cmd;		/* NVMeコントローラに発行するAdmin Command */
	char nvme_device_filepath[PATH_MAX];	/* nvmeデバイスへのフルパス(例:/dev/nvme0n1) */
	char buf[HVR_NVME_IDENTIFY_DATA_SIZE];	/* Identifyコマンドの応答を格納するバッファ */

	rc = 0;
	i = 0;
	fd = 0;
	buf_identify = NULL;
	sv_errno = 0;

	memset(&cmd, 0, sizeof(struct nvme_admin_cmd));
	memset(buf, 0, sizeof(buf));
	memset(nvme_device_filepath, 0, sizeof(nvme_device_filepath));
	
	/* /dev/nvmeXnYのフルパスを組み立てる */
	snprintf(nvme_device_filepath, sizeof(nvme_device_filepath),
		 "%s%s",HVR_VOLUME_PARENT_DIR, dev_filename);

	fd = open(nvme_device_filepath, O_RDONLY);
	if (fd < 0) {
		sv_errno = errno;
		switch (sv_errno) {
		case ENOMEM:
			/* メモリ不足 */
			fprintf(stderr,				/*P1010119*/
				"KALVxxxx-E %s: Cannot allocate memory. errcode=%d,%d,%d\n", /*P1010119*/
				cmdname, sv_errno, 0,		/*P1010119*/
				(FILEID + __LINE__));		/*P1010119*/
			break;
		default:
			/*! オープンできない(IOエラー） */
			fprintf(stderr,				/*P1010119*/
				"KALVxxxx-E %s: I/O error occurred.\n",	/*P1010119*/
				cmdname); 			/*P1010119*/
			break;
		}
		rc = 1;
		return (rc);
	}

	/* ioctl()で発行するIdentifyコマンドの組み立て */
	cmd.opcode = HVR_NVME_ADMIN_CMD_IDENTIFY;	/* Identify */
	cmd.nsid = 1;					/* Namespace ID  */
	cmd.addr = (uint64_t)buf;			/* Identifyの応答を格納するバッファのアドレス */
	cmd.data_len = sizeof(buf);			/* バッファのサイズ */
	cmd.cdw10 = HVR_NVME_IDENTIFY_CHS_CONTROLLER;	/* Controllerに関する情報を取得する */

	/* HVRDではhvrdlへのioctl()の成否判定を戻り値が0であるか否かで判定しているが、
	 * 本箇所については、Linux標準のNVMeドライバに対してioctl()を発行するため、
	 * 成功時のioctl()の戻り値は0または正の値である。
	 * このため、戻り値が負の場合に限り失敗であると判定する。
	 */
	rc = ioctl(fd, NVME_IOCTL_ADMIN_CMD, &cmd);
	if (rc < 0) {
		/* ioctl失敗で終了 */
		sv_errno = errno;
		switch (sv_errno) {
		case ENOMEM:
			/* メモリ不足 */
			fprintf(stderr,					/*P1010119*/
				"KALVxxxx-E %s: Cannot allocate memory. errcode=%d,%d,%d\n", /*P1010119*/
				cmdname, sv_errno, 0,			/*P1010119*/
				(FILEID + __LINE__));			/*P1010119*/
			break;
		default:
			/* オープンできない(IOエラー） */
			fprintf(stderr,					/*P1010119*/
				"KALVxxxx-E %s: I/O error occurred.\n",	/*P1010119*/
				cmdname); 				/*P1010119*/
			break;
		}
		rc = 1;
		close(fd);
		return (rc);
	}

	buf_identify = (struct hvr_nvme_identify *)buf;
	snprintf(vol->devicename, sizeof(vol->devicename), "%s", dev_filename);
	strncpy(vol->model_number, buf_identify->model_number, HVR_NVME_MN_LEN);
	strncpy(vol->serial_number, buf_identify->serial_number, HVR_NVME_SN_LEN);


	/* 取得した装置名と装置製番のスペースを_に置換する
	 * 装置製番についてはFSでは置換することを記載していないが、
	 * 置換しないとスペースを含む装置製番で問題が起きる
	 * (例:RV3000のESXiの仮想NVMeコントローラ)ため置換する。
	 * ただし、装置名と装置製番それぞれの末尾から
	 * スペース以外が見つかるまでの間はスペースをヌル文字に置換する。
	 */
	/*P0000023 begin*/
	for (i = HVR_NVME_MN_LEN - 1; i >= 0; i--) {
		if (vol->model_number[i] == ' ') {
			vol->model_number[i] = '\0';
		} else {
			break;
		}
	}
	for (i = HVR_NVME_SN_LEN - 1; i >= 0; i--) {
		if (vol->serial_number[i] == ' ') {
			vol->serial_number[i] = '\0';
		} else {
			break;
		}
	}
	/*P0000023 end*/
	for (i = 0; i < HVR_NVME_MN_LEN; i++) {
		if (vol->model_number[i] == ' ') {
			vol->model_number[i] = '_';
		}
	}
	for (i = 0; i < HVR_NVME_SN_LEN; i++) {
		if (vol->serial_number[i] == ' ') {
			vol->serial_number[i] = '_';
		}
	}

	close(fd);

	return (0);
}