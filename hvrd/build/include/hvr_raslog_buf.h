/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/*P1010133 add file */

#ifndef	_HVR_HVR_RASLOG_BUF_H
#define	_HVR_HVR_RASLOG_BUF_H

#include "hvr_macros.h"

struct hvr_t_raslog_df {
	unsigned char	error_id[HVR_RASLOG_ID_LEN];
	unsigned char	resource_name[HVR_RESOURCE_NAME_LEN];
	unsigned char	detail_data[HVR_DETAIL_AREA_SIZE];
};

#endif
