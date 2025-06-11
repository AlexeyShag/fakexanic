#ifndef FAKEXANIC_STRUCT
#define FAKEXANIC_STRUCT

#include <linux/spinlock.h>

#define NUM_PORTS 4  // Number of virtual net devices
#define BUFFER_SIZE 2048  // Size of RX and TX buffers

#define TX_REGION_USABLE_SIZE (EXANIC_TX_REGION_MAX_NUM_PAGES * PAGE_SIZE / NUM_PORTS)
#define RX_REGION_SIZE (EXANIC_RX_DMA_NUM_PAGES * PAGE_SIZE)

#define TX_REGION_SIZE (TX_REGION_USABLE_SIZE * NUM_PORTS)

#define TX_FEEDBACK_REGION_SIZE (EXANIC_TX_FEEDBACK_NUM_PAGES * PAGE_SIZE)

#define REGS_REGION_SIZE (EXANIC_REGS_NUM_PAGES * PAGE_SIZE)

#define INFO_REGION_SIZE (EXANIC_INFO_NUM_PAGES * PAGE_SIZE)

struct fakexanic_port {
    struct net_device *netdev;
    size_t rx_region_virt_size;
    char* rx_region_virt;

    void* info_page; // same ptr as in fakexanic

    size_t tx_region_usable_offset;
    size_t tx_region_usable_size;

    size_t rx_last_chunk_id;
    size_t rx_last_chunk_offset;
    size_t rx_last_generation;
    
    size_t rx_read_chunk_offset;
    size_t rx_read_generation;
};

struct fakexanic {
    struct miscdevice misc_dev;
    struct fakexanic_port ports[NUM_PORTS];

    spinlock_t lock;
    spinlock_t lock_light;

    short num_ports;
    short id;

    char* info_page;

    size_t tx_region_size;
    char * tx_region_virt;
    char* tx_feedback_virt;

    unsigned long tx_region_bitmap[
        BITS_TO_LONGS(EXANIC_TX_REGION_MAX_NUM_PAGES)];
    unsigned long tx_feedback_bitmap[
        BITS_TO_LONGS(EXANIC_TX_FEEDBACK_NUM_SLOTS)];

    size_t filters_size;
    unsigned int max_filters_size;

    unsigned int max_filter_buffers;

    struct list_head ctxs;
};

struct fakexanic_netdev_priv {
    struct net_device *netdev;
    struct fakexanic* fakexanic;
    struct fakexanic_port* fakexanic_port;

    bool bypass_only;
};

struct ctx_tx_port {
    uint32_t offset;
    uint32_t size; 
    uint32_t last_readed_offset;
    uint32_t last_chunk_size;
};

struct fakexanic_ctx {
    struct fakexanic* fakexanic;
    struct list_head node;

    void* registers;

    struct ctx_tx_port ts_info [NUM_PORTS];
};

#endif