/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

/* P1010118 add file */

#ifndef _HVR_TRCANALY_STRUCT_H
#define _HVR_TRCANALY_STRUCT_H

int hvr_print_hvr_base(void *p_arg);
int hvr_print_hvr_cluster(void *p_arg);
int hvr_print_hvr_thread(void *p_arg);
int hvr_print_hvr_host(void *p_arg);
int hvr_print_hvr_connection(void *p_arg);
int hvr_print_hvr_drv_cfg(void *p_arg);
int hvr_print_in_addr(struct sockaddr_in *p);

int hvr_get_hvr_base_size(void);
int hvr_get_hvr_host_size(void);
int hvr_get_hvr_cluster_size(void);
int hvr_get_hvr_connection_size(void);

int printf (__const char *__restrict __format, ...);

#endif /* _SDRVL_TRCANALY_STRUCT_H */
