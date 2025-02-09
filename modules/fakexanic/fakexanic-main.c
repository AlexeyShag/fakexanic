#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/ethtool.h>
#include <linux/skbuff.h>
#include <linux/etherdevice.h>
#include <linux/kthread.h>

#include "fakexanic-dev.h"
#include "fakexanic-struct.h"
#include "fakexanic-worker.h"

#define DRV_NAME "fakexanic"
#define DRV_VERSION "0.0.1"

static struct task_struct *worker_thread;
static struct fakexanic *fakexanic;

// Start XMIT (Transmission) callback
static netdev_tx_t fakexanic_port_xmit(struct sk_buff *skb, struct net_device *dev) {
    int port_index = dev->ifindex - fakexanic->ports[0].netdev->ifindex;
    unsigned long flags;

    printk(KERN_DEBUG "%s: Packet looped back (size: %d) (type: %d) %d %d\n", 
        dev->name,
        skb->len, 
        skb->pkt_type,
        port_index, dev->ifindex);

    spin_lock_irqsave(&fakexanic->lock, flags);
    if (port_index < 0 || port_index >= NUM_PORTS) {
        dev_kfree_skb(skb);
        spin_unlock_irqrestore(&fakexanic->lock, flags); 
        return NETDEV_TX_OK;
    }

    // Inform the network stack of successful transmission
    dev->stats.tx_packets++;
    dev->stats.tx_bytes += skb->len;

    // Update RX stats
    dev->stats.rx_packets++;
    dev->stats.rx_bytes += skb->len;

    // spin_lock_irqsave(&fakexanic->lock, flags);
    write_packet_to_rx(&fakexanic->ports[port_index], skb->data, skb->len);
    printk(KERN_DEBUG "%s: Packet looped back (size: %d)\n", dev->name, skb->len);
    dev_kfree_skb(skb);
    spin_unlock_irqrestore(&fakexanic->lock, flags); 
    return NETDEV_TX_OK;
}

// Open callback
static int fakexanic_port_open(struct net_device *dev) {
    netif_start_queue(dev);
    printk(KERN_INFO "%s: Interface opened\n", dev->name);
    return 0;
}

// Stop callback
static int fakexanic_port_stop(struct net_device *dev) {
    netif_stop_queue(dev);
    printk(KERN_INFO "%s: Interface stopped\n", dev->name);
    return 0;
}

// Set up the network device operations
static const struct net_device_ops fakexanic_netdev_ops = {
    .ndo_open = fakexanic_port_open,
    .ndo_stop = fakexanic_port_stop,
    .ndo_start_xmit = fakexanic_port_xmit,
};

static void fakexanic_netdev_get_drvinfo(struct net_device *ndev,
                                      struct ethtool_drvinfo *info)
{
    strlcpy(info->driver, DRV_NAME, sizeof(info->driver));
    strlcpy(info->version, DRV_VERSION, sizeof(info->version));
}

enum {
    EXANIC_PFLAG_BYPASS_ONLY,
    EXANIC_PFLAG_MIRROR_RX,
    EXANIC_PFLAG_MIRROR_TX,
    EXANIC_PFLAG_BRIDGE,
    EXANIC_PFLAG_LEN
};

static const char exanic_priv_flags_str[EXANIC_PFLAG_LEN][ETH_GSTRING_LEN] = {
    "bypass_only",
    "mirror_rx",
    "mirror_tx",
    "bridging",
};

static void fakexanic_netdev_get_strings(struct net_device *ndev, u32 stringset,
                                      u8 *data)
{
    switch (stringset)
    {
    case ETH_SS_PRIV_FLAGS:
        memcpy(data, exanic_priv_flags_str, EXANIC_PFLAG_LEN * ETH_GSTRING_LEN);
        break;
    }
}

static int fakexanic_netdev_get_sset_count(struct net_device *ndev, int sset)
{
    switch (sset)
    {
    case ETH_SS_PRIV_FLAGS:
        return EXANIC_PFLAG_LEN;
    default:
        return -EINVAL;
    }
}

static u32 fakexanic_netdev_get_priv_flags(struct net_device *ndev)
{
    struct fakexanic_netdev_priv *priv = netdev_priv(ndev);
    u32 flags = 0;

    if (priv->bypass_only)
        flags |= (1 << EXANIC_PFLAG_BYPASS_ONLY);

    return flags;
}

static int fakexanic_netdev_set_priv_flags(struct net_device *ndev, u32 flags)
{
    struct fakexanic_netdev_priv *priv = netdev_priv(ndev);
    spinlock_t *lock = &priv->fakexanic->lock;
    bool bypass_only;
    int err = 0;

    spin_lock(lock);
  
    bypass_only = ((flags & (1 << EXANIC_PFLAG_BYPASS_ONLY)) != 0);

    if (bypass_only && !priv->bypass_only)
    {
        /* Bypass only mode on */
        if (ndev->flags & IFF_UP) 
        {
            netif_stop_queue(ndev);
        }
        priv->bypass_only = true;
        printk(KERN_INFO "bypass only mode on\n");
    }
    else if (!bypass_only && priv->bypass_only)
    {
        /* Bypass only mode off */
        if (ndev->flags & IFF_UP)
        {
            netif_start_queue(ndev);
        }
        priv->bypass_only = false;
        printk(KERN_INFO "bypass only mode off\n");
    }

    spin_unlock(lock);
    return err;
}

static struct ethtool_ops fakexanic_ethtool_ops = {
    .get_drvinfo            = fakexanic_netdev_get_drvinfo,
    .get_strings            = fakexanic_netdev_get_strings,
    .get_sset_count         = fakexanic_netdev_get_sset_count,
    .get_priv_flags         = fakexanic_netdev_get_priv_flags,
    .set_priv_flags         = fakexanic_netdev_set_priv_flags
};

// Initialization function for each net device
static void setup_net_device(struct net_device *dev, int port_index) {
    ether_setup(dev);  // Set up as an Ethernet device
    dev->netdev_ops = &fakexanic_netdev_ops;
    dev->ethtool_ops = &fakexanic_ethtool_ops;
    dev->flags |= IFF_NOARP;  // No ARP needed
    dev->features |= NETIF_F_HW_CSUM;  // Enable checksum offload
    dev->priv_flags |= IFF_TX_SKB_SHARING;
    snprintf(dev->name, IFNAMSIZ, "exanic0-%d", port_index);
}

struct fakexanic *get_fakexanic()
{
    return fakexanic;
}

// Module initialization
static int __init fakexanic_module_init(void) {
    int i, ret;
    phys_addr_t phys_addr;

    fakexanic = kzalloc(sizeof(struct fakexanic), GFP_KERNEL);
    if (!fakexanic) {
        printk(KERN_ERR "Failed to allocate fakexanic structure\n");
        return -ENOMEM;
    }

    // init chr device (/dev/exanic)
    fakexanic->misc_dev.name = "exanic0";
    fakexanic->misc_dev.fops = &fakexanic_fops;
    fakexanic->misc_dev.minor = MISC_DYNAMIC_MINOR;
    ret = misc_register(&fakexanic->misc_dev);
    if (ret)
    {
        printk(KERN_ERR "miscvirt_to_page(fakexanic->tx_feedback_virt)_register failed: %d\n", ret);
        goto cleanup_chardev;
    }

    printk(KERN_INFO "Finished probing %s (minor = %u):\n",
        fakexanic->misc_dev.name, fakexanic->misc_dev.minor);

    fakexanic->id = 0;
    fakexanic->num_ports = NUM_PORTS;

    fakexanic->tx_region_size = TX_REGION_SIZE; 
    fakexanic->tx_region_virt = kzalloc(fakexanic->tx_region_size, GFP_KERNEL);
    fakexanic->tx_feedback_virt = kzalloc(TX_FEEDBACK_REGION_SIZE, GFP_KERNEL);
    phys_addr = virt_to_phys(fakexanic->tx_feedback_virt);
    printk(KERN_INFO "Allocated tx feedback region virt: 0x%p, phys: 0x%pap",
        fakexanic->tx_feedback_virt, 
        &phys_addr);

    fakexanic->info_page = kzalloc(INFO_REGION_SIZE, GFP_KERNEL);
    
    spin_lock_init(&fakexanic->lock);

    for (i = 0; i < NUM_PORTS; i++) {
        struct fakexanic_netdev_priv* priv;
        struct net_device *dev;

        // Allocate a network device
        dev = alloc_etherdev(sizeof(struct fakexanic_netdev_priv));
        if (!dev) {
            printk(KERN_ERR "Failed to allocate net_device for port %d\n", i);
            ret = -ENOMEM;
            goto cleanup_all;
        }
        priv = netdev_priv(dev);
        priv->netdev = dev;
        priv->fakexanic = fakexanic;
        priv->fakexanic_port = &(fakexanic->ports[i]);
        priv->bypass_only = false;

        fakexanic->ports[i].netdev = dev;
        setup_net_device(dev, i);

        // Register the network device
        ret = register_netdev(dev);
        if (ret) {
            printk(KERN_ERR "Failed to register net_device for port %d\n", i);
            free_netdev(dev);
            goto cleanup_all;
        }

        fakexanic->ports[i].rx_region_virt_size = RX_REGION_SIZE;

        fakexanic->ports[i].rx_last_generation = 1;
        fakexanic->ports[i].rx_read_generation = 1;

        fakexanic->ports[i].rx_region_virt = kzalloc(RX_REGION_SIZE, GFP_KERNEL);
        if (!fakexanic->ports[i].rx_region_virt) {
            printk(KERN_INFO "Registered exanic port: %s\n", dev->name);
            goto cleanup_all;
        }

        fakexanic->ports[i].tx_region_usable_offset = i * TX_REGION_USABLE_SIZE;
        fakexanic->ports[i].tx_region_usable_size = TX_REGION_USABLE_SIZE;

        fakexanic->ports[i].rx_last_chunk_offset = 0;
        fakexanic->ports[i].rx_read_chunk_offset = 0;

        fakexanic->ports[i].info_page = fakexanic->info_page;
        printk(KERN_INFO "Registered exanic port: %s\n", dev->name);
    }
    
    INIT_LIST_HEAD(&fakexanic->ctxs);
    worker_thread = kthread_run(worker_function, NULL, "fakexanic_rx_tx_worker");
    if (IS_ERR(worker_thread)) {
        printk(KERN_ERR "Failed to create worker thread\n");
        goto cleanup_all;
    }

    return 0;

cleanup_all:
    while (i-- > 0) {
        if (fakexanic->ports[i].rx_region_virt) {
            kfree(fakexanic->ports[i].rx_region_virt);
        }
        unregister_netdev(fakexanic->ports[i].netdev);
        free_netdev(fakexanic->ports[i].netdev);
    }
    misc_deregister(&fakexanic->misc_dev);
    if (fakexanic->tx_region_virt) {
        kfree(fakexanic->tx_region_virt);
    }
    if (fakexanic->tx_feedback_virt) {
        kfree(fakexanic->tx_feedback_virt);
    }
    if (fakexanic->info_page) {
        kfree(fakexanic->info_page);
    }
cleanup_chardev:
    kfree(fakexanic);
    return ret;
}

// Module cleanup
static void __exit fakexanic_module_exit(void) {
    struct fakexanic_ctx *ctx, *tmp;
    int i;

    if (worker_thread) {
        kthread_stop(worker_thread);
    }

    for (i = 0; i < NUM_PORTS; i++) {
        if (fakexanic->ports[i].rx_region_virt) {
            kfree(fakexanic->ports[i].rx_region_virt);
        }
        unregister_netdev(fakexanic->ports[i].netdev);
        free_netdev(fakexanic->ports[i].netdev);
        printk(KERN_INFO "Unregistered exanic port: %s\n", fakexanic->ports[i].netdev->name);
    }
    misc_deregister(&fakexanic->misc_dev);
    if (fakexanic->tx_region_virt) {
        kfree(fakexanic->tx_region_virt);
    }
    if (fakexanic->info_page) {
        kfree(fakexanic->info_page);
    }
    if (fakexanic->tx_feedback_virt) {
        kfree(fakexanic->tx_feedback_virt);
    }
    
    list_for_each_entry_safe(ctx, tmp, &fakexanic->ctxs, node) {
        list_del(&ctx->node);
        kfree(ctx);
    }

    kfree(fakexanic);
}

module_init(fakexanic_module_init);
module_exit(fakexanic_module_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Your Name");
MODULE_DESCRIPTION("exanic Network Card with Linked Devices");
MODULE_VERSION("1.0");
