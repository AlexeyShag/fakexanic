#ifndef FAKEXANIC_TX_RX
#define FAKEXANIC_TX_RX

#include <exanic/fifo_if.h>

#include <linux/module.h>
#include <linux/kernel.h>

#define CACHE_ALIGN(x) (((x) + 63) & ~63)

inline void iowb(void)
{
#if defined(__amd64__)
    asm volatile ("sfence" ::: "memory");
#elif defined(__powerpc__)
    asm volatile ("eieio" ::: "memory");
#elif defined(__i386__)
#warning "NOTICE: 32-bit x86 system detected, performance may be degraded. Please contact support@exablaze.com for assistance."
    asm volatile ("sfence" ::: "memory");
#else
#error "This version of libexanic supports amd64 (x86_64) and powerpc platforms only; please contact support@exablaze.com for assistance."
#endif
}

char hex_output[1500 * 3 + 1]; // Each byte takes 3 chars ("XX ")

void print_hex_once(const char* msg, const unsigned char *data, size_t length) {
    char *ptr = hex_output;
    int i, offset = 0;

    for (i = 0; i < length; i++) {
        offset += scnprintf(ptr + offset, sizeof(hex_output) - offset, "%02X ", data[i]);
    }

    printk(KERN_DEBUG "%s |%s\n", msg, hex_output);
}


int write_packet_to_rx(struct fakexanic_port* port, char* packet, size_t len) {
    size_t offset;
    size_t chunk_len = 0;
    size_t generation;
    struct rx_chunk_info* chunk_info;
    size_t ts_nano = 0;
    struct exanic_info_page* info_page;
    size_t packet_offset;

    offset = port->rx_last_chunk_offset;
    generation = port->rx_last_generation;
    ts_nano = ktime_get_real_ns();
    
    info_page = (struct exanic_info_page *)(port->info_page);
    info_page->hw_time = ts_nano;

    packet_offset = 0;

    printk(KERN_DEBUG "write packet to rx  with len=%zu", len);
    // DEBUG
    // print_hex_once("print msg to rx", packet, len);
    while (packet_offset < len) {
        chunk_len = (len - packet_offset < 120) ? len - packet_offset : 120;
        memcpy(port->rx_region_virt + offset, packet + packet_offset, chunk_len);
        chunk_info = (struct rx_chunk_info*)(port->rx_region_virt + offset + 120);
        chunk_info->timestamp = (uint32_t)(ts_nano & 0x00000000ffffffffLL);
        chunk_info->frame_status = EXANIC_RX_FRAME_OK;
        chunk_info->length = (packet_offset + chunk_len == len) ? chunk_len : 0;
        chunk_info->matched_filter = 0;
        iowb();
        chunk_info->generation = generation;

        packet_offset += chunk_len;
        offset += 128;
        if (offset == port->rx_region_virt_size) {
            offset = 0;
            generation += 1;
        }
    }

    port->rx_last_chunk_offset = offset;
    port->rx_last_generation = generation;

    printk(KERN_DEBUG "Current ndev state offset: %zu, gen: %zu", port->rx_last_chunk_offset, port->rx_last_generation);
    return 0;
}

int can_read_chunk(struct fakexanic_port* port) {
    size_t offset = port->rx_read_chunk_offset;
    struct rx_chunk_info* chunk_info = (struct rx_chunk_info*)(port->rx_region_virt + offset + 120);
    if (chunk_info->generation == port->rx_read_generation) {
        return 1;
    }
    return 0;
}

int get_next_packet_size(struct fakexanic_port* port) {
    size_t offset = port->rx_read_chunk_offset;
    size_t chunk_len = 0;

    while (1) {
        struct rx_chunk_info* chunk_info = (struct rx_chunk_info*)(port->rx_region_virt + offset + 120);
        chunk_len += (chunk_info->length != 0) ? chunk_info->length : 120;
        if (chunk_info->length != 0) {
            break;
        }
        offset += 128;
        if (offset == port->rx_region_virt_size) {
            offset = 0;
        }
    }
    return chunk_len;
}

int get_packet_from_rx(struct fakexanic_port* port, char* data, size_t len) {
    size_t offset;
    size_t packet_offset;
    size_t chunk_size;

    offset = port->rx_read_chunk_offset;
    while (packet_offset < len) {
        struct rx_chunk_info* chunk_info = (struct rx_chunk_info*)(port->rx_region_virt + offset + 120);
        chunk_size = (chunk_info->length != 0) ? chunk_info->length : 120;
        memcpy(data + packet_offset, port->rx_region_virt + offset, chunk_size);
        packet_offset += chunk_size;
        offset += 128;        
        if (offset == port->rx_region_virt_size) {
            offset = 0;
            port->rx_read_generation += 1;
        }

        if (chunk_info->length != 0) {
            break;
        }
    }
    
    port->rx_read_chunk_offset = offset;
    if (packet_offset > len) {
        printk(KERN_ERR "Packet corrupted");
        return -1;
    }


    printk(KERN_DEBUG "Current state offset: %zu, gen: %zu", port->rx_read_chunk_offset, port->rx_read_generation);
    // DEBUG
    // print_hex_once("got msg from rx", data, len);
    return 0;
}

int send_packet_from_rx_to_netdev(struct fakexanic_port* port) {
    struct net_device *dev = port->netdev;
    struct fakexanic_netdev_priv *priv = netdev_priv(dev);
    struct sk_buff *skb;
    unsigned char *data;
    int pkt_len;

    if (!can_read_chunk(port) || priv->bypass_only) {
        return 0;
    }

    pkt_len = get_next_packet_size(port);
    printk(KERN_INFO "Found packet in rx ring size: %u", pkt_len);

    skb = alloc_skb(pkt_len + LL_RESERVED_SPACE(dev), GFP_KERNEL);

    skb_reserve(skb, LL_RESERVED_SPACE(dev)); // Reserve space for headers
    data = skb_put(skb, pkt_len); // Add payload to the buffer

    get_packet_from_rx(port, data, pkt_len);

    // Set up the socket buffer for transmission
    skb->dev = dev;
    skb->protocol = htons(ETH_P_LOOP);
    skb->pkt_type = PACKET_LOOPBACK;
    skb->priority = 0;

    // Transmit the packet
    if (netif_rx_ni(skb) < 0) {
        printk(KERN_ERR "Failed to send packet\n");
        kfree_skb(skb); // Free the skb in case of error
    } else {
        printk(KERN_INFO "Packet sent successfully\n");
    }

    return 1;
}

int send_packet_from_tx_to_rx(struct fakexanic* fakexanic, struct fakexanic_ctx* ctx, uint32_t port_num) {
    struct tx_chunk* tx_chunk;
    struct ctx_tx_port* tx_port;
    uint32_t tx_command; 
    char* tx_buffer;
    uint16_t feedback_slot_index;
    uint16_t feedback_id;
    int limit = 10;
    uint32_t* tx_last_time_reg;
    size_t ts_nano = 0;
    struct exanic_info_page* info_page;

    ts_nano = ktime_get_real_ns();
    info_page = (struct exanic_info_page *)(fakexanic->info_page);
    info_page->hw_time = ts_nano;

    tx_last_time_reg = &((uint32_t*)ctx->registers)[REG_PORT_INDEX(port_num, REG_PORT_TX_LAST_TIME)];

    tx_buffer = fakexanic->tx_region_virt;
    tx_port = &ctx->ts_info[port_num];
    tx_command = ((uint32_t*)ctx->registers)[REG_PORT_INDEX(port_num, REG_PORT_TX_COMMAND)];
    if (tx_command == tx_port->last_readed_offset || tx_command == (uint32_t)(-1)) {
        return 0;
    }
    
    do {
        if (tx_port->last_readed_offset == -1) {
            tx_port->last_readed_offset = tx_port->offset;
        } else {
            tx_port->last_readed_offset += tx_port->last_chunk_size;
        }

        if (tx_port->last_readed_offset + sizeof(tx_chunk) >= tx_port->offset + tx_port->size) {
            tx_port->last_readed_offset = tx_port->offset;
        } else if (*(uint64_t*)(tx_buffer + tx_port->last_readed_offset) == 0) {
            tx_port->last_readed_offset = tx_port->offset;
        }

        tx_chunk = (struct tx_chunk*)(tx_buffer + tx_port->last_readed_offset);
        tx_port->last_chunk_size = CACHE_ALIGN(tx_chunk->length + sizeof(tx_chunk));
        write_packet_to_rx(&fakexanic->ports[port_num], tx_chunk->payload, tx_chunk->length);
        feedback_id = tx_chunk->feedback_id;
        feedback_slot_index = tx_chunk->feedback_slot_index;
        memset(tx_buffer + tx_port->last_readed_offset, 0, tx_chunk->length + sizeof(tx_chunk));
        *tx_last_time_reg = ts_nano & (0x00000000ffffffffLL);
        iowb();
        if (feedback_slot_index & 0x8000) {
            ((uint16_t*)fakexanic->tx_feedback_virt)[(feedback_slot_index ^ 0x8000)] = feedback_id;
        }
        limit -= 1;
    } while(tx_command != tx_port->last_readed_offset && limit > 0);

    return 1;
}

#endif