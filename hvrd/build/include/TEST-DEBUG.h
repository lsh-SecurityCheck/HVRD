#pragma once

/* Debug print */
void DBG_print_cluster(void);
void DBG_print_registered_vdevs(void);


#define DBG_TCP_SEND_REQ       1  /* 要求送信 */
#define DBG_TCP_RECV_REQ       2  /* 要求受信 */
#define DBG_TCP_SEND_RESPONSE  3  /* 結果送信 */
#define DBG_TCP_RECV_RESPONSE  4  /* 結果受信 */
void DBG_print_tcp_packet(char *packet_buffer_head, int recv_req_or_recv);
