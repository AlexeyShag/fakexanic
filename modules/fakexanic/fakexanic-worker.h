#ifndef FAKEXANIC_WORKER
#define FAKEXANIC_WORKER

#include <linux/module.h>
#include <linux/kthread.h>
#include <linux/wait.h>
#include <linux/sched.h>
#include <linux/delay.h>

#include "fakexanic-struct.h"
#include "fakexanic-tx-rx.h"

#define MAX_PROCESS_PACKETS 10
#define FIFO_SIZE 1024 * 1024

typedef struct {
    struct sk_buff *skb;
    int port_id;
} packet_info_t;


DEFINE_KFIFO(packet_fifo, packet_info_t, FIFO_SIZE);

static void sent_net_packet_to_worker(struct sk_buff *skb, int port_id) {
    packet_info_t pkt_info = { .skb = skb_get(skb), .port_id = port_id };
    if (!kfifo_put(&packet_fifo, pkt_info)) {
        pr_warn("Packet FIFO is full, dropping packet from port %d\n", port_id);
    }
}

void ndev_to_rx_buffer(struct fakexanic* fakexanic) {
    packet_info_t pkt_info;
    int packet_cnt;
    int ret;

    packet_cnt = 0;
    while (packet_cnt < MAX_PROCESS_PACKETS) {
        ret = kfifo_get(&packet_fifo, &pkt_info);
        if (!ret) {
            break;
        }

        write_packet_to_rx(&fakexanic->ports[pkt_info.port_id], pkt_info.skb->data, pkt_info.skb->len);
        dev_kfree_skb(pkt_info.skb);
        packet_cnt += 1;
    }
}

void tx_buffer_to_rx_buffer(struct fakexanic* fakexanic) {
    int port;
    int packet_cnt;
    struct fakexanic_ctx *ctx, *tmp;

    list_for_each_entry_safe(ctx, tmp, &fakexanic->ctxs, node) {
        for (port = 0; port < fakexanic->num_ports; port += 1) {
            packet_cnt = 0;
            while (send_packet_from_tx_to_rx(fakexanic, ctx, port) == 1 && packet_cnt < MAX_PROCESS_PACKETS) {
                packet_cnt += 1;
            }
        }
    }
}

void rx_buffer_to_netdev(struct fakexanic* fakexanic) {
    int port;
    for (port = 0; port < fakexanic->num_ports; port += 1) {
        int packet_cnt = 0;
        while (send_packet_from_rx_to_netdev(&fakexanic->ports[port]) == 1) {
            packet_cnt += 1;
        }
    }
}

static int worker_function(void *arg) {
    unsigned long flags;
    struct fakexanic* fakexanic = get_fakexanic();

    while (!kthread_should_stop()) {
        if (kthread_should_stop())
            break;
        
        spin_lock_irqsave(&fakexanic->lock_light, flags);
        ndev_to_rx_buffer(fakexanic);
        spin_unlock_irqrestore(&fakexanic->lock_light, flags);
        spin_lock(&fakexanic->lock);
        tx_buffer_to_rx_buffer(fakexanic);
        spin_unlock(&fakexanic->lock);

        rx_buffer_to_netdev(fakexanic);

        usleep_range(3, 10); 
    }

    printk(KERN_INFO "worker stopped");
    return 0;
}

#endif