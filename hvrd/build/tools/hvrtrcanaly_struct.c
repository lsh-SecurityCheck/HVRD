/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#include "hvr_base.h"
#include "hvr_connection.h"

#include "hvrtrcanaly_struct.h"
#include "hvrtrcanaly.h"

int hvr_print_hvr_base(void *p_arg)
{
	struct hvr_base	*p;
	unsigned char 	version[HVR_VERS_LEN + 1];
	int		i;

	p = p_arg;
	if (p == NULL) {
		return (0);
	}
	printf("-- hvr_base print start --\n");
	/* base_lock */
	hvr_print_dump("base_lock", &p->base_lock, 
			sizeof(p->base_lock));
	printf("\n");
	
	/* majorno */
	printf("majorno = %d(0x%x)\n", 
		p->majorno, p->majorno);
	
	/* recv_th */
	hvr_print_hvr_thread(&(p->recv_th));
	
	/* tcp_listener_th */
	hvr_print_hvr_thread(&(p->tcp_listener_th));
	
	/* tcp_inc_th[HVR_MAX_CONNECTION] */
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		printf("tcp_inc_th[%d] = %p\n", i, p->tcp_inc_th[i]);
	}
	
	/* tcp_out_th[HVR_MAX_CONNECTION] */
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		printf("tcp_out_th[%d] = %p\n", i, p->tcp_out_th[i]);
	}
	
	/* self_host */
	printf("self_host = %p\n", 
		p->self_host);
	hvr_print_hvr_host(&(p->self_host));
	
	/* cluster */
	printf("cluster = %p\n", 
		p->cluster);
	hvr_print_hvr_cluster(&(p->cluster));
	
	/* tcp_ope_seq */
	printf("tcp_ope_seq = %u(0x%x)\n", 
		p->tcp_ope_seq, p->tcp_ope_seq);
	
	/* workqueue */
	hvr_print_dump("workqueue", 
			&p->workqueue, 
			sizeof(p->workqueue));
	printf("\n");
	
	/* drv_cfg_value */
	hvr_print_hvr_drv_cfg(&(p->drv_cfg_value));
	
	/* trc_main_head */
	hvr_print_dump("trc_main_head", 
			&p->trc_main_head, 
			sizeof(p->trc_main_head));
	printf("\n");
	
	/* trc_main_init_head */
	hvr_print_dump("trc_main_init_head", 
			&p->trc_main_init_head, 
			sizeof(p->trc_main_init_head));
	printf("\n");
	
	/* trc_ioerr_head */
	hvr_print_dump("trc_ioerr_head", 
			&p->trc_ioerr_head, 
			sizeof(p->trc_ioerr_head));
	printf("\n");
	
	/* trc_ioerr_init_head */
	hvr_print_dump("trc_ioerr_init_head", 
			&p->trc_ioerr_init_head, 
			sizeof(p->trc_ioerr_init_head));
	printf("\n");
	
	/* trc_main_head_lock */
	hvr_print_dump("trc_main_head_lock", 
			&p->trc_main_head_lock, 
			sizeof(p->trc_main_head_lock));
	printf("\n");
	
	/* trc_ioerr_head_lock */
	hvr_print_dump("trc_ioerr_head_lock", 
			&p->trc_ioerr_head_lock, 
			sizeof(p->trc_ioerr_head_lock));
	printf("\n");
	
	/* send_wk */
	hvr_print_dump("send_wk", 
			&p->send_wk, 
			sizeof(p->send_wk));
	printf("\n");
	
	/* proc_recvpkt_wk */
	hvr_print_dump("proc_recvpkt_wk", 
			&p->proc_recvpkt_wk, 
			sizeof(p->proc_recvpkt_wk));
	printf("\n");
	
	/* rpl_cmnd_cache */
	printf("rpl_cmnd_cache = %p\n", 
		p->rpl_cmnd_cache);
	
	/* rpl_cmnd_pool */
	hvr_print_dump("rpl_cmnd_pool", 
			&p->rpl_cmnd_pool, 
			sizeof(p->rpl_cmnd_pool));
	printf("\n");

	/* page_pool */
	hvr_print_dump("page_pool", 
			&p->page_pool, 
			sizeof(p->page_pool));
	printf("\n");

	/* recv_pkt_mng_cache */
	printf("recv_pkt_mng_cache = %p\n", 
		p->recv_pkt_mng_cache);
	
	/* recv_pkt_mng_pool */
	hvr_print_dump("recv_pkt_mng_pool", 
			&p->recv_pkt_mng_pool, 
			sizeof(p->recv_pkt_mng_pool));
	printf("\n");
	
	/* recv_pkt_hdr_cache */
	printf("recv_pkt_hdr_cache = %p\n",
		 p->recv_pkt_hdr_cache);
	
	/* recv_pkt_hdr_pool */
	hvr_print_dump("recv_pkt_hdr_pool", 
			&p->recv_pkt_hdr_pool, 
			sizeof(p->recv_pkt_hdr_pool));
	printf("\n");
	
	/* hcgp_array */
	printf("hcgp_array = %p\n", p->hcgp_array);
	
	/* raslog_lock */
	hvr_print_dump("raslog_lock", 
			&p->raslog_lock, 
			sizeof(p->raslog_lock));
	printf("\n");

	/* raslog_buf */
	hvr_print_dump("raslog_buf", 
			&p->raslog_buf, 
			sizeof(p->raslog_buf));
	printf("\n");
	
	/* hvr_dsm_table */
	printf("dsm_table = %p\n", p->dsm_table);
	return (0);
}

int hvr_print_hvr_cluster(void *p_arg)
{
	struct hvr_cluster *p;
	int i;
	
	p = p_arg;
	if (p == NULL) {
		return (0);
	}
	
//	printf("-- hvr_cluster print start --\n");
//	/* clst_stat */
//	printf("clst_stat = %d(0x%x)\n", 
//		p->clst_stat, 
//		p->clst_stat);
	
	/* executed_activate */
	printf("executed_activate = %d(0x%x)\n", 
		p->executed_activate, 
		p->executed_activate);
	
	/* host */
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		printf("host[%d] = %p\n", i, p->host[i]);
	}
	
	/* activation_waitq */
	hvr_print_dump("activation_waitq", 
			&p->activation_waitq, 
			sizeof(p->activation_waitq));
	printf("\n");
	return (0);
}

int hvr_print_hvr_thread(void *p_arg)
{
	struct hvr_thread *p;

	p = p_arg;
	if (p == NULL) {
		return (0);
	}
	
	printf("-- hvr_thread print start --\n");
	/* name */
	printf("name = %s\n", p->name);
	
	/* task */
	printf("task = %p\n", p->task);
	
	/* host */
	printf("host = %p\n", p->host);

	/* host_peer */
	printf("host_peer = %p\n", p->host_peer);
	
	/* state */
	printf("state = %d(0x%x)\n",
		p->state, p->state);
	
	return (0);
}

int hvr_print_hvr_host(void *p_arg)
{
	struct hvr_host *p;
	char ipv4_str[INET_ADDRSTRLEN];	/* IPアドレス出力用のバッファ*/
	int i;

	p = p_arg;
	i = 0;
	if (p == NULL) {
		return (0);
	}
	printf("-- hvr_host print start --\n");
	/* hostname */
	printf("hostname = %s\n", p->hostname);

	/* ha_mon_name */
	printf("ha_mon_name = %s\n", p->ha_mon_name);

	/* priority */
	printf("priority = %d(0x%x)\n", p->priority, p->priority);

	/* local_addr */
	inet_ntop(AF_INET, &p->local_addr, ipv4_str, INET_ADDRSTRLEN);
	printf("local_addr = %s\n", ipv4_str);
	hvr_print_dump("local_addr", 
			&p->local_addr, 
			sizeof(p->local_addr));
	printf("\n");

	/* local_port */
	printf("local_port = %u(0x%x)\n", 
		ntohs(p->local_port), ntohs(p->local_port));

	/* tcp_srcport */
	printf("tcp_srcport = %u(0x%x)\n", 
		ntohs(p->tcp_srcport), ntohs(p->tcp_srcport));

	/* tcp_dstport */
	printf("tcp_dstport = %u(0x%x)\n", 
		ntohs(p->tcp_dstport), ntohs(p->tcp_dstport));

	/* sk_udp */
	printf("sk_udp = %p\n", p->sk_udp);

	/* connections */
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		printf("p->connections[%d] = %p\n", i, p->connections[i]);
	}

	/* sk_tcp_lisnter */
	printf("sk_tcp_lisnter = %p\n", p->sk_tcp_lisnter);

	/* sk_tcp_inc */
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		printf("sk_tcp_inc[%d] = %p\n",
			i, p->sk_tcp_inc[i]);
	}

	/* sk_tcp_out */
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		printf("sk_tcp_out[%d] = %p\n",
			i, p->sk_tcp_out[i]);
	}

	/* ope_req_wait_list */
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		hvr_print_dump("ope_req_wait_list", 
				&p->ope_req_wait_list, 
				sizeof(p->ope_req_wait_list));
		printf("\n");
	}

	/* ope_res_wait_list */
	for (i = 0; i < HVR_MAX_CONNECTION; i++) {
		hvr_print_dump("ope_res_wait_list", 
				&p->ope_res_wait_list, 
				sizeof(p->ope_res_wait_list));
		printf("\n");
	}

	/* tcp_resp_timer */
	hvr_print_dump("tcp_resp_timer", 
			&p->tcp_resp_timer, 
			sizeof(p->tcp_resp_timer));
	printf("\n");

	/* tcp_resp_status */
	printf("tcp_resp_status = %d(0x%x)\n",
		p->tcp_resp_status,
		 p->tcp_resp_status);

	/* tcp_resp_to_fn */
	hvr_print_dump("tcp_resp_to_fn", 
			&p->tcp_resp_to_fn, 
			sizeof(p->tcp_resp_to_fn));
	printf("\n");

	/* tcp_resp_to_hz */
	printf("tcp_resp_to_hz = %d(0x%x)\n",
		p->tcp_resp_to_hz, p->tcp_resp_to_hz);
	
	return (0);
}

int hvr_print_hvr_connection(void *p_arg)
{
	struct hvr_connection *p;
	int i;
	char ipv4_str[INET_ADDRSTRLEN];	/* IPアドレス出力用のバッファ*/

	p = p_arg;
	i = 0;
	if (p == NULL) {
		return (0);
	}
	
	printf("-- hvr_connection print start --\n");
	/* hostname */
	printf("hostname = %s\n", p->hostname);

	/* peer_addr */
	inet_ntop(AF_INET, &p->peer_addr, ipv4_str, INET_ADDRSTRLEN);
	printf("peer_addr = %s\n", ipv4_str);
	hvr_print_dump("peer_addr", 
			&p->peer_addr, 
			sizeof(p->peer_addr));
	printf("\n");

	/* udp_peer_port */
	printf("udp_peer_port = %u(0x%x)\n", ntohs(p->udp_peer_port), 
		ntohs(p->udp_peer_port));

	/* udp_peer_addr_in */
	hvr_print_dump("udp_peer_addr_in", 
			&p->udp_peer_addr_in, 
			sizeof(p->udp_peer_addr_in));
	printf("\n");
	hvr_print_in_addr(&p->udp_peer_addr_in);

	/* tcp_src_peer_addr_in */
	hvr_print_dump("tcp_src_peer_addr_in", 
			&p->tcp_src_peer_addr_in, 
			sizeof(p->tcp_src_peer_addr_in));
	printf("\n");
	hvr_print_in_addr(&p->tcp_src_peer_addr_in);

	/* tcp_dst_peer_port */
	printf("tcp_dst_peer_port = %u(0x%x)\n", 
		ntohs(p->tcp_dst_peer_port), 
		ntohs(p->tcp_dst_peer_port));

	/* tcp_dst_peer_addr_in */
	hvr_print_dump("tcp_dst_peer_addr_in", 
			&p->tcp_dst_peer_addr_in, 
			sizeof(p->tcp_dst_peer_addr_in));
	printf("\n");
	hvr_print_in_addr(&p->tcp_dst_peer_addr_in);

	/* timeout_work */
	hvr_print_dump("timeout_work", 
			&p->timeout_work, 
			sizeof(p->timeout_work));
	printf("\n");
	
	/* cluster_id */
	printf("cluster_id = %u(0x%x)\n", 
		p->cluster_id, p->cluster_id);

	/* stat */
	printf("stat = %d(0x%x)\n", p->stat, p->stat);

	/* mtu */
	printf("mtu = %d(0x%x)\n", p->mtu, p->mtu);

	/* l_host */
	printf("l_host = %p\n", p->l_host);

	/* r_host */
	printf("r_host = %p\n", p->r_host);

	return (0);
}

int hvr_print_hvr_drv_cfg(void *p_arg)
{
	struct hvr_drv_cfg *p;

	p = p_arg;
	if (p == NULL) {
		return (0);
	}
	
	printf("-- hvr_drv_cfg print start --\n");
	
	/* trc_main_init */
	printf("trc_main_init = %d\n", p->trc_main_init);

	/* trc_main_per_rpl */
	printf("trc_main_per_rpl = %d\n", 
		p->trc_main_per_rpl);

	/* trc_ioerr_init */
	printf("trc_ioerr_init = %d\n", 
		p->trc_ioerr_init);

	/* trc_ioerr_per_rpl */
	printf("trc_ioerr_per_rpl = %d\n", 
		p->trc_ioerr_per_rpl);

	/* trc_io_per_qd */
	printf("trc_io_per_qd = %d\n", 
		p->trc_io_per_qd);

	/* trc_initmain_init */
	printf("trc_initmain_init = %d\n", 
		p->trc_initmain_init);

	/* trc_initioerr_init */
	printf("trc_initioerr_init = %d\n", 
		p->trc_initioerr_init);

	return (0);
}

int hvr_print_in_addr(struct sockaddr_in *p) {
	char ipv4_str[INET_ADDRSTRLEN];	/* IPアドレス出力用のバッファ*/

	printf("-- sockaddr_in print start --\n");
	inet_ntop(AF_INET, &p->sin_addr, ipv4_str, INET_ADDRSTRLEN);
	printf("sin_addr = %s\n", ipv4_str);

	printf("sin_port = %u(0x%x)\n", ntohs(p->sin_port), 
		ntohs(p->sin_port));
}


/*! hvrtrcnaly.cは、カーネルヘッダを参照できないため
 *  hvrdlの構造体のサイズを知ることができない。
 *  よって、カーネルヘッダを参照する本ソースに
 *  hvrdlの構造体のサイズを返す関数を定義する。
 */
int hvr_get_hvr_base_size(void)
{
	return (sizeof(struct hvr_base));
}

int hvr_get_hvr_host_size(void)
{
	return (sizeof(struct hvr_host));
}


int hvr_get_hvr_cluster_size(void)
{
	return (sizeof(struct hvr_cluster));
}

int hvr_get_hvr_connection_size(void)
{
	return (sizeof(struct hvr_connection));
}
