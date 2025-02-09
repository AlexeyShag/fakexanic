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
        while (send_packet_from_rx_to_netdev(&fakexanic->ports[port]) == 1 && packet_cnt < MAX_PROCESS_PACKETS) {
            packet_cnt += 1;
        }
    }
}

static int worker_function(void *arg) {

    struct fakexanic* fakexanic = get_fakexanic();

    while (!kthread_should_stop()) {
        if (kthread_should_stop())
            break;
        
        spin_lock(&fakexanic->lock);
        tx_buffer_to_rx_buffer(fakexanic);
        rx_buffer_to_netdev(fakexanic);
        spin_unlock(&fakexanic->lock);

        usleep_range(3, 10); 
    }

    return 0;
}

#endif