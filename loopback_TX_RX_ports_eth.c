#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <rte_common.h>
#include <rte_eal.h>
#include <rte_ethdev.h>
#include <rte_mbuf.h>
#include <rte_ether.h>


#define RX_RING_SIZE 128
#define TX_RING_SIZE 128
#define NUM_MBUFS 8192
#define MBUF_CACHE_SIZE 250
#define BURST_SIZE 32

#define HEADER_OFFSET (sizeof(struct rte_ether_hdr) + sizeof(struct rte_ipv4_hdr) + sizeof(struct rte_udp_hdr))
#define IPv4(a, b, c, d) ((uint32_t)(((a & 0xff) << 24) | ((b & 0xff) << 16) | ((c & 0xff) << 8) | (d & 0xff)))

#include <rte_ether.h>
#include <rte_ip.h>
#include <rte_udp.h>

void send_dummy_packet(struct rte_mempool *mbuf_pool, uint16_t tx_port_id) 
{
    const char *msg = "hello PRASAD GD mrng#####";
    size_t msg_len = strlen(msg);

    struct rte_mbuf *mbuf = rte_pktmbuf_alloc(mbuf_pool);
    if (!mbuf) {
        printf("Failed to allocate mbuf\n");
        return;
    }
    // below pkt_size is ,payload size
    size_t pkt_size = sizeof(struct rte_ether_hdr) + sizeof(struct rte_ipv4_hdr) +
                      sizeof(struct rte_udp_hdr) + msg_len;

    char *pkt_data = rte_pktmbuf_append(mbuf, pkt_size);
    if (!pkt_data) {
        printf("Failed to append packet data\n");
        rte_pktmbuf_free(mbuf);
        return;
    }

    // Ethernet header contains des and src addresses
    struct rte_ether_hdr *eth_hdr = (struct rte_ether_hdr *)pkt_data;

    // Get actual MAC address of the destination (e.g., RX port)
    struct rte_ether_addr dst_mac;
    rte_eth_macaddr_get(0, &dst_mac);  // assuming RX is port 0

    // Get sender MAC (TX port)
    struct rte_ether_addr src_mac;
    rte_eth_macaddr_get(tx_port_id, &src_mac);

    eth_hdr->dst_addr = dst_mac;
    eth_hdr->src_addr = src_mac;
    eth_hdr->ether_type = rte_cpu_to_be_16(RTE_ETHER_TYPE_IPV4); //frame type

    // IPv4 header
    struct rte_ipv4_hdr *ip_hdr = (struct rte_ipv4_hdr *)(eth_hdr + 1);
    ip_hdr->version_ihl = (4 << 4) | (sizeof(struct rte_ipv4_hdr) / 4);
    ip_hdr->type_of_service = 0;
    ip_hdr->total_length = rte_cpu_to_be_16(sizeof(struct rte_ipv4_hdr) + sizeof(struct rte_udp_hdr) + msg_len);
    ip_hdr->packet_id = 0;
    ip_hdr->fragment_offset = 0;
    ip_hdr->time_to_live = 64;
    ip_hdr->next_proto_id = IPPROTO_UDP;
    ip_hdr->src_addr = rte_cpu_to_be_32(IPv4(169,254,238,171));
    ip_hdr->dst_addr = rte_cpu_to_be_32(IPv4(169,254,238,172));
    ip_hdr->hdr_checksum = 0;
    ip_hdr->hdr_checksum = rte_ipv4_cksum(ip_hdr);

    // UDP header
    struct rte_udp_hdr *udp_hdr = (struct rte_udp_hdr *)(ip_hdr + 1);
    udp_hdr->src_port = rte_cpu_to_be_16(1234);
    udp_hdr->dst_port = rte_cpu_to_be_16(5678);
    udp_hdr->dgram_len = rte_cpu_to_be_16(sizeof(struct rte_udp_hdr) + msg_len);
    udp_hdr->dgram_cksum = 0; // You can compute this with rte_udp_cksum if needed

    // Payload
    char *payload = (char *)(udp_hdr + 1);
    rte_memcpy(payload, msg, msg_len);

    // Send
    uint16_t nb_tx = rte_eth_tx_burst(tx_port_id, 0, &mbuf, 1);
    if (nb_tx < 1) {
        printf("TX failed\n");
        rte_pktmbuf_free(mbuf);
    } else {
        printf("Dummy packet sent to port %u: %s\n", tx_port_id, msg);
    }
}


int main(int argc, char *argv[]) 
{
    if (rte_eal_init(argc, argv) < 0)
        rte_exit(EXIT_FAILURE, "EAL init failed\n");

    struct rte_mempool *mbuf_pool = rte_pktmbuf_pool_create("MBUF_POOL", NUM_MBUFS,
        MBUF_CACHE_SIZE, 0, RTE_MBUF_DEFAULT_BUF_SIZE, rte_socket_id());
    if (mbuf_pool == NULL)
        rte_exit(EXIT_FAILURE, "Cannot create mbuf pool\n");

    uint16_t nb_ports = rte_eth_dev_count_avail();
    if (nb_ports < 2)
        rte_exit(EXIT_FAILURE, "At least 2 ports required\n");

    struct rte_eth_conf port_conf = {
        .rxmode = {.mq_mode = RTE_ETH_MQ_RX_NONE},
        .txmode = {.mq_mode = RTE_ETH_MQ_TX_NONE},
    };

    for (uint16_t port_id = 0; port_id < 2; port_id++) {
        int ret = rte_eth_dev_configure(port_id, 1, 1, &port_conf);
        if (ret < 0)
            rte_exit(EXIT_FAILURE, "Failed to configure port %u\n", port_id);

        ret = rte_eth_rx_queue_setup(port_id, 0, RX_RING_SIZE,
                                     rte_eth_dev_socket_id(port_id), NULL, mbuf_pool);
        if (ret < 0)
            rte_exit(EXIT_FAILURE, "Failed to setup RX queue for port %u\n", port_id);

        ret = rte_eth_tx_queue_setup(port_id, 0, TX_RING_SIZE,
                                     rte_eth_dev_socket_id(port_id), NULL);
        if (ret < 0)
            rte_exit(EXIT_FAILURE, "Failed to setup TX queue for port %u\n", port_id);

        ret = rte_eth_dev_start(port_id);
        if (ret < 0)
            rte_exit(EXIT_FAILURE, "Failed to start port %u\n", port_id);

        rte_eth_promiscuous_enable(port_id);
        printf("Port %u started and initialized in promiscuous mode\n", port_id);
    }

    printf("Sending packet from port 1 to port 0...\n");
while (1){

    send_dummy_packet(mbuf_pool, 1);  // Transmit on port 1

    usleep(100000); // Wait 100 ms

    struct rte_mbuf *bufs[BURST_SIZE];
    uint16_t nb_rx = rte_eth_rx_burst(0, 0, bufs, BURST_SIZE); // Receive on port 0

    if (nb_rx > 0) {
        for (uint16_t i = 0; i < nb_rx; i++) {
            struct rte_mbuf *m = bufs[i];

            if (m->pkt_len <= HEADER_OFFSET) {
                rte_pktmbuf_free(m);
                continue;
            }

            char *payload = rte_pktmbuf_mtod_offset(m, char *, HEADER_OFFSET);
            uint16_t payload_len = m->pkt_len - HEADER_OFFSET;

            printf("Received payload (%u bytes): ", payload_len);
            for (int j = 0; j < payload_len; j++) {
                char c = payload[j];
                if (c >= 32 && c <= 126)
                    printf("%c", c);
                else
                    printf(".");
            }
            printf("\n");

            rte_pktmbuf_free(m);
        }
    } else {
        printf("No packets received on port 0.\n");
    }
}

    return 0;
}
