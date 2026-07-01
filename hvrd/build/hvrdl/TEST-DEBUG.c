#include <linux/module.h>

#include "hvr_macros.h"

#include "hvr_cluster.h"
#include "hvr_connection.h"
#include "hvr_replication_device.h"
#include "hvr_dsm.h"

#include "TEST-DEBUG.h"

#define pr_stubs_err(fmt, args...) \
	pr_err("hvrdl: tstubs-%05d: " fmt, __LINE__, ## args)

/************* */
/* DEBUG PRINT */
/***************/
const char *conn_stat_to_str[] ={
	[HVR_CON_STAT_NONE] = "-",
	[HVR_CON_STAT_DISCONNECTED] = "Disconnected",
	[HVR_CON_STAT_CONNECTING] = "Connection",
	[HVR_CON_STAT_READY] = "Ready",
	[HVR_CON_STAT_ERROR] = "Error",
	[HVR_CON_STAT_UNKNOWN] = "Unknown",
};

const char *clst_stat_to_str[] ={
	[HVR_CLST_STAT_NONE] = "-",
	[HVR_CLST_STAT_STOP] = "Stop",
	[HVR_CLST_STAT_CONNECTING] = "Connecting",
	[HVR_CLST_STAT_READY] = "Ready",
	[HVR_CLST_STAT_READY_E] = "Ready(E)",
	[HVR_CLST_STAT_READY_S] = "Ready(S)",		/*P1021411*/
	[HVR_CLST_STAT_ERROR] = "Error",
};

static void DBG_print_conn(struct hvr_connection *conn, int idx)
{
	pr_stubs_err("   +conn[%d]| addr=%px\n", idx, conn);
	if (conn == NULL)
		return;
	pr_stubs_err("    conn[%d]| %s -> %s\n", idx, conn->l_host->hostname, conn->r_host->hostname);
	pr_stubs_err("    conn[%d]| hostname=%s\n", idx, conn->hostname);
	pr_stubs_err("    conn[%d]| stat=%s\n", idx, conn_stat_to_str[conn->stat]);
}


static void DBG_print_host(struct hvr_host *host, int idx)
{
	int i;
	pr_stubs_err(" +host[%d]| addr=%px\n", idx, host);
	if (host == NULL)
		return;
	pr_stubs_err("  host[%d]| hostname=%s\n", idx, host->hostname);
	pr_stubs_err("  host[%d]| l_port=%d;  \n", idx, host->local_port);
	pr_stubs_err("  host[%d]| connections ---\n", idx);
	for (i=0; i < 4; i++)
		DBG_print_conn(host->connections[i], i);
}


void DBG_print_cluster()
{
	int i;

	struct hvr_base *base;
	struct hvr_cluster *clst;

	base = hvr_get_hvr_base();
	clst = &base->cluster;
pr_stubs_err("===Current Cluster Configurations======================\n");
//	pr_stubs_err("+cluster| cls_stat=%s\n", clst_stat_to_str[clst->clst_stat]);
	for (i = 0; i < 4; i++) {
		DBG_print_host(clst->host[i], i);
	}
pr_stubs_err("===END Current Cluster Configurations==================\n");
}

void DBG_print_registered_vdevs(void)
{
	int i;
	unsigned long int irq;
	struct hvr_vol_device *vdev;
	pr_err("===hvr_vdev_regs======================\n");
	spin_lock_irqsave(&(hvr_dev_reg.reg_lock), irq);
	for (i = 0; i < HVR_MAX_VOL_DEV; i++) {
		if (hvr_dev_reg.hvr_vdev_regs[i] != NULL) {
			vdev = hvr_dev_reg.hvr_vdev_regs[i];
			pr_err("hvdev:idx:%d, dev_id=%d, type=%d, alias=%s devname=%s, model=%s serial=%s\n",
				i, vdev->dev_id, vdev->type, vdev->alias, vdev->devname, vdev->model_name, vdev->serial_number);
			pr_err("cont :bdev=%px, rq=%px\n", vdev->bdev, vdev->rq);
		}
	}
	spin_unlock_irqrestore(&(hvr_dev_reg.reg_lock), irq);
	pr_err("===hvr_vdev_regs end==================\n");
}

/******************/
/* For TCP packet */
/******************/

#define HVR_PKT_TYP_MAX   8
#define HVR_PKT_STYPE_MAX 9

const char *dbg_pkt_type2name[] = {
    [HVR_PKT_TYP_INVALID] = "INVALID",
    [HVR_PKT_TYP_CMD_CLUSTER] = "CMD_CLUSTER",
    [HVR_PKT_TYP_CMD_VOL] = "CMD_VOL",
    [HVR_PKT_TYP_CMD_RPL] = "CMD_RPL",
    [HVR_PKT_TYP_DSM] = "DSM",
    [HVR_PKT_TYP_LEADER_SELECT] = "LEADER_SELECT",
    [HVR_PKT_TYP_RPLMNG_IO] = "RPLMNG_IO",
    [HVR_PKT_TYP_CMD_PARAM] = "CMD_PARAM",
    [HVR_PKT_TYP_MAX] = "unknown"};

const char *dbg_pkt_stype2name[] = {
    [HVR_PKT_STYPE_W_LOCK] = "W_LOCK",
    [HVR_PKT_STYPE_W_LOCK_REQ_OTHER_HOST] = "W_LOCK_REQ_OTHER_HOST",
    [HVR_PKT_STYPE_UPDATE] = "UPDATE",
    [HVR_PKT_STYPE_UPDATE_LOCAL_OTHER_HOST] = "UPDATE_LOCAL_OTHER_HOST",
    [HVR_PKT_STYPE_UPDATE_STOP_OTHER_HOST] = "UPDATE_STOP_OTHER_HOST",
    [HVR_PKT_STYPE_UPDATE_GLOBAL_OTHER_HOST] = "UPDATE_GLOBAL_OTHER_HOST",
    [HVR_PKT_STYPE_W_UNLOCK] = "W_UNLOCK",
    [HVR_PKT_STYPE_W_UNLOCK_REQ_OTHER_HOST] = "W_UNLOCK_REQ_OTHER_HOST",
    [HVR_PKT_STYPE_MAX]= "unknown"};


#ifndef HVR_DEBUG_TCP_PRINT
void DBG_print_tcp_packet(char *packet_buffer_head, int recv_req_or_recv)
{
	return;
}
#else
void DBG_print_tcp_packet(char *packet_buffer_head, int recv_req_or_recv)
{
	struct hvr_tcp_pkt_cmn_hdr *packet = (struct hvr_tcp_pkt_cmn_hdr *)packet_buffer_head;
	struct hvr_tcp_pkt_spc_hdr *specific_pkt = (struct hvr_tcp_pkt_spc_hdr *)packet_buffer_head;
	struct hvr_dsm_packet *dsm;
	int type, stype;
	const char* prefix[] = {
		[DBG_TCP_SEND_REQ]      = "<-SEND_REQ",   /* 要求の送信 */
		[DBG_TCP_RECV_REQ]      = "->RECV_REQ",   /* 要求の受信 */
		[DBG_TCP_SEND_RESPONSE] = "<-SEND_RSP",   /* 結果の送信 */
		[DBG_TCP_RECV_RESPONSE] = "->RECV_RSP"    /* 結果の受信 */
	};


	type = hvr_pkt_type(packet->pkt_type);
	stype = hvr_pkt_subtype(packet->pkt_type);

	if(type >= HVR_PKT_TYP_MAX) {
		type = HVR_PKT_TYP_MAX;
	}
	if(stype >= HVR_PKT_STYPE_MAX) {
		stype = HVR_PKT_STYPE_MAX;
	}


	if (hvr_pkt_type(packet->pkt_type) ==  HVR_PKT_TYP_DSM) {
		dsm = (struct hvr_dsm_packet *)((char *)packet + HVR_TCP_PKT_HDR_SZ);

		if (recv_req_or_recv != DBG_TCP_SEND_REQ) {  /* SEND_REQの時、DSM関連の領域本体は離散領域(scatter-gather転送対応済) */
			pr_err("DBG:%s:type=0x%x:size=%d:seq=%d---DSM:%s:size=%d:type=%d:rdev=%d",
				prefix[recv_req_or_recv], 
				packet->pkt_type,
				specific_pkt->payload_size,
				packet->pkt_seqno,
				dbg_pkt_stype2name[stype],
				specific_pkt->payload_size,
				dsm->type, dsm->rdev_id);
			// print_hex_dump(KERN_ERR, "----raw: ", DUMP_PREFIX_ADDRESS, 16, 1, packet_buffer_head, 128, 1);
			if (dsm->eyecatch == 0) panic("DSM packet Eyecatch is invalid!!!");
		}
		else {
			pr_err("DBG:%s:type=0x%x:size=%d:seq=%d---DSM:%s:size=%d",
				prefix[recv_req_or_recv], 
				packet->pkt_type,
				specific_pkt->payload_size,
				packet->pkt_seqno,
				dbg_pkt_stype2name[stype],
				specific_pkt->payload_size);
		}
	}
	else {
		pr_err("DBG:%s:type=0x%x:size=%d:seq=%d",
			prefix[recv_req_or_recv], 
			packet->pkt_type,
			specific_pkt->payload_size,
			packet->pkt_seqno);
	}
}
#endif
