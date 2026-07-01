/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */

#ifndef _HVR_NETWORK_OPERATION_H
#define _HVR_NETWORK_OPERATION_H


/* オペレーション実行関数*/
int hvr_nwk_ope_activate(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_nwk_ope_reconnect(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);	/*P1021203*/
int hvr_nwk_ope_reconnect_tcp_try(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr); /*P1021203*/
int hvr_nwk_ope_reconnect_mode_update(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr); /*P1021203*/
int hvr_nwk_ope_reconnect_dsm_read(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr); /*P1021203*/
int hvr_nwk_ope_reconnect_dsm_meta_init(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr); /*P1021203*/
int hvr_nwk_ope_reconnect_dsm_rdev_recovery(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr); /*P1021203*/
int hvr_nwk_ope_enable(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_nwk_ope_enable_vdev_create(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);	/*P1010438*/
int hvr_nwk_ope_add(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_nwk_ope_create(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_nwk_ope_config_single(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_nwk_ope_config_update_rplmng_cache(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);       /*P1010569*/
int hvr_nwk_ope_config_vdev_create(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);	/*P1010438*/
int hvr_nwk_ope_unconfig_single(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_nwk_ope_online(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_nwk_ope_offline(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_nwk_ope_sync(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_nwk_ope_mng_read(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_nwk_ope_mng_write(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_nwk_ope_mng_clear(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);	/*P1020808*/
int hvr_nwk_ope_setparam(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);

int hvr_nwk_ope_remove(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_nwk_ope_blockade(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);
int hvr_nwk_ope_unblockade(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);	/*P1021193*/

int hvr_nwk_ope_setalias(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);		/*P1020848*/

int hvr_nwk_ope_get_vdev_info(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);	/*P1010560*/
int hvr_nwk_ope_update_rdev_info(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);	/*P1020726*/
int hvr_nwk_ope_get_cgpid_info(struct hvr_tcp_recvmsg_mng *respmng, struct hvr_tcp_pkt_cmn_hdr *hdr);	/*P1021566*/
#endif /* _HVR_NETWORK_OPERATION_H */
