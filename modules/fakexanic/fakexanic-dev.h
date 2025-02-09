#ifndef FAKEXANIC_DEV
#define FAKEXANIC_DEV

#include <linux/version.h>
#include <linux/pci.h>
#include <linux/module.h>
#include <linux/kobject.h>
#include <linux/netdevice.h>
#include <linux/miscdevice.h>
#include <linux/etherdevice.h>
#include <linux/limits.h>
#include <linux/vmalloc.h>

#include <exanic/pcie_if.h>
#include <exanic/ioctl.h>

#include "fakexanic-struct.h"
#include "fakexanic-ctx.h"
#include "fakexanic.h"

/**
 * Handles /dev/exanic open().
 */
static int fakexanic_open(struct inode *inode, struct file *filp)
{
    struct fakexanic *fakexanic;
    struct fakexanic_ctx *ctx;

    fakexanic = get_fakexanic();
    if (fakexanic == NULL)
    {
        printk(KERN_ERR "Failed to locate exanic");
        return -ENODEV;
    }

    spin_lock(&fakexanic->lock);
    ctx = fakexanic_alloc_ctx(fakexanic);
    spin_unlock(&fakexanic->lock);
    if (ctx == NULL)
    {
        printk(KERN_ERR "%u: Failed to allocate fakexanic_ctx.\n", fakexanic->id);
        return -ENOMEM;
    }

    filp->private_data = ctx;
    return 0;
}

/**
 * Handles /dev/exanic close().
 */
static int fakexanic_release(struct inode *inode, struct file *filp)
{
    struct fakexanic_ctx *ctx = filp->private_data;
    struct fakexanic *fakexanic = ctx->fakexanic;

    spin_lock(&fakexanic->lock);
    fakexanic_free_ctx(ctx);
    spin_unlock(&fakexanic->lock);

    return 0;
}

/**
 * Maps the ExaNIC registers.
 */
static int fakexanic_map_registers(struct fakexanic *fakexanic, struct fakexanic_ctx *ctx, struct vm_area_struct *vma)
{
    int err;
    size_t map_size = vma->vm_end - vma->vm_start;

    /* Size check */
    if (map_size > REGS_REGION_SIZE)
    {
        printk(KERN_ERR
            "%u: Tried to map registers region with wrong size %lu "
            "(expected <=%zu).\n", fakexanic->id, vma->vm_end - vma->vm_start,
            REGS_REGION_SIZE);
        return -EINVAL;
    }

    /* Do the mapping */
    err = remap_pfn_range(vma, vma->vm_start,
            virt_to_phys(ctx->registers) >> PAGE_SHIFT, map_size,
            pgprot_noncached(vma->vm_page_prot));
    if (err)
    {
        printk(KERN_ERR
            "%u: remap_pfn_range failed for registers region.\n", fakexanic->id);
    }
    else
    {
        printk(KERN_INFO
            "%u: Mapped registers region at phys: 0x%pap, virt: 0x%p.\n",
            fakexanic->id, &ctx->registers, (void *)vma->vm_start);
    }

    return err;
}

static int fakexanic_map_info(struct fakexanic *fakexanic, struct vm_area_struct *vma)
{
    int err;
    size_t map_size = vma->vm_end - vma->vm_start;

    if (!fakexanic->info_page) /* no info page allocated (e.g. unsupported card) */
        return -EINVAL;

    if (vma->vm_flags & VM_WRITE)
        return -EACCES;

    if (map_size > (EXANIC_INFO_NUM_PAGES * PAGE_SIZE))
    {
        printk(KERN_ERR
            "%u: Tried to map info page with wrong size %zu "
            "(expected <=%u).\n", fakexanic->id, map_size, EXANIC_INFO_NUM_PAGES);
        return -EINVAL;
    }

    err = remap_pfn_range(vma, vma->vm_start,
            virt_to_phys(fakexanic->info_page) >> PAGE_SHIFT, map_size,
            pgprot_noncached(vma->vm_page_prot));
    if (err)
    {
        printk(KERN_ERR
            "%u: remap_pfn_range failed for info page.\n", fakexanic->id);
    }
    else
    {
        printk(KERN_INFO
            "%u: Mapped info page at virt: 0x%p, phys: 0x%p.\n", fakexanic->id,
            (void *)vma->vm_start, (void *)virt_to_phys(fakexanic->info_page));
    }

    return err;
}

static int fakexanic_map_tx_region(struct fakexanic *fakexanic, struct vm_area_struct *vma)
{
    int err;
    size_t map_size = vma->vm_end - vma->vm_start;

    /* Size check */
    if (map_size > fakexanic->tx_region_size)
    {
        printk(KERN_INFO
            "%u: Tried to map TX region with wrong size %zu "
            "(expected <=%zu).\n", fakexanic->id, map_size, fakexanic->tx_region_size);
        return -EINVAL;
    }

    /* Do the mapping */
    err = remap_pfn_range(vma, vma->vm_start,
            virt_to_phys(fakexanic->tx_region_virt) >> PAGE_SHIFT, map_size,
#if LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 29)
            pgprot_writecombine(vma->vm_page_prot)
#else
            pgprot_noncached(vma->vm_page_prot)
#endif
        );
    if (err)
    {
        printk(KERN_INFO
            "%u: remap_pfn_range failed for TX region.\n", fakexanic->id);
    }
    else
    {
        printk(KERN_INFO
            "%u: Mapped TX region at phys: 0x%pap, virt: 0x%p.\n", fakexanic->id,
            &fakexanic->tx_region_virt, (void *)vma->vm_start);
    }

    return err;
}

static int fakexanic_map_tx_feedback(struct fakexanic *fakexanic,
                                  struct vm_area_struct *vma)
{
    int err;
    size_t map_size = vma->vm_end - vma->vm_start;
    phys_addr_t phys_addr;

    /* Size check */
    if (map_size > (EXANIC_TX_FEEDBACK_NUM_PAGES * PAGE_SIZE))
    {
        printk(KERN_ERR
            "%u: Tried to map TX feedback region with wrong size %zu "
            "(expected <=%lu).\n", fakexanic->id, map_size,
            EXANIC_TX_FEEDBACK_NUM_PAGES * PAGE_SIZE);
        return -EINVAL;
    }

    err = remap_pfn_range(vma, vma->vm_start,
            virt_to_phys(fakexanic->tx_feedback_virt) >> PAGE_SHIFT, map_size,
            pgprot_noncached(vma->vm_page_prot));

    if (err)
    {
        printk(KERN_ERR
            "%u: remap_pfn_range failed for registers region.\n", fakexanic->id);
        return err;
    }

    phys_addr = virt_to_phys(fakexanic->tx_feedback_virt);
    printk(KERN_INFO
        "%u: Mapped TX feedback region at phys: 0x%pap, virt: 0x%p.\n",
        fakexanic->id, &phys_addr, (void *)vma->vm_start);

    return 0;
}

static int fakexanic_map_rx_region(struct fakexanic *fakexanic, struct vm_area_struct *vma,
                                unsigned port_num, unsigned buffer_num)
{
    int err;
    void *rx_region_virt;
    size_t off;
    size_t map_size = vma->vm_end - vma->vm_start;
    phys_addr_t phys_addr;

    if (buffer_num > 0)
    {
        printk(KERN_ERR "Tried to map RX region with buffer_num > 0, fakexanic  doesnt support now");
        return -EACCES;
    }
    else
    {
        rx_region_virt = fakexanic->ports[port_num].rx_region_virt;
    }

    /* RX region can only be mapped read-only */
    if (vma->vm_flags & VM_WRITE)
        return -EACCES;

    /* Port number check */
    if (port_num >= fakexanic->num_ports)
    {
        printk(KERN_INFO
            "%u: Tried to map RX region for unknown ports %u\n", fakexanic->id,
            port_num);
        return -EINVAL;
    }

    /* Check that RX region has been allocated */
    if (fakexanic->ports[port_num].rx_region_virt == NULL)
    {
        printk(KERN_INFO
            "%u: Tried to map RX region on disabled ports %u\n", fakexanic->id,
            port_num);
        return -EINVAL;
    }

    /* Do the mapping */
    for (off = 0; off < map_size; off += PAGE_SIZE)
    {
        err = vm_insert_page(vma, vma->vm_start + off,
                virt_to_page(rx_region_virt + off));
        if (err)
        {
            phys_addr = virt_to_phys(rx_region_virt + off);
            printk(KERN_ERR
                "%u: vm_insert_page failed for RX region "
                "at phys: 0x%pap, virt: 0x%p\n", fakexanic->id,
                &rx_region_virt, (void *)(vma->vm_start + off));
            return err;
        }
    }

    phys_addr = virt_to_phys(rx_region_virt);
    printk(KERN_INFO
        "%u: Mapped RX region at phys: 0x%pap, virt: 0x%p.\n", fakexanic->id,
        &phys_addr, (void *)vma->vm_start);

    return 0;
}

/**
 * Handles /dev/exanic mmap().
 */
static int fakexanic_mmap(struct file *filp, struct vm_area_struct *vma)
{
    struct fakexanic_ctx *ctx = filp->private_data;
    struct fakexanic *fakexanic = ctx->fakexanic;
    unsigned port_num, offset;
    int ret;

    spin_lock(&fakexanic->lock);

    if (vma->vm_pgoff == EXANIC_PGOFF_REGISTERS) {
        printk(KERN_INFO "Called mmap with pgoff = EXANIC_PGOFF_REGISTERS");
        ret = fakexanic_map_registers(fakexanic, ctx, vma);
    } else if (vma->vm_pgoff == EXANIC_PGOFF_INFO) {
        printk(KERN_INFO "Called mmap with pgoff = EXANIC_PGOFF_INFO");
        ret = fakexanic_map_info(fakexanic, vma);
    } else if (vma->vm_pgoff == EXANIC_PGOFF_FILTERS) {
        printk(KERN_ERR "Failed to mmap with pgoff = EXANIC_PGOFF_FILTERS");
        goto err_invalid_offset;
    } else if (vma->vm_pgoff == EXANIC_PGOFF_TX_REGION) {
        printk(KERN_INFO "Called mmap with pgoff = EXANIC_PGOFF_TX_REGION");
        ret = fakexanic_map_tx_region(fakexanic, vma);
    } else if (vma->vm_pgoff == EXANIC_PGOFF_TX_FEEDBACK) {
        printk(KERN_INFO "Called mmap with pgoff = EXANIC_PGOFF_TX_FEEDBACK");
        ret = fakexanic_map_tx_feedback(fakexanic, vma);
    } else if ((vma->vm_pgoff >= EXANIC_PGOFF_RX_REGION)
              && (vma->vm_pgoff < EXANIC_PGOFF_FILTER_REGION))
    {
        printk(KERN_INFO "Called mmap with pgoff = EXANIC_PGOFF_RX_REGION");
        port_num = (vma->vm_pgoff - EXANIC_PGOFF_RX_REGION)
                                        / EXANIC_RX_DMA_NUM_PAGES;
        offset   = (vma->vm_pgoff - EXANIC_PGOFF_RX_REGION)
                                        % EXANIC_RX_DMA_NUM_PAGES;

        if ((port_num >= fakexanic->num_ports) || (offset != 0))
            goto err_invalid_offset;

        ret = fakexanic_map_rx_region(fakexanic, vma, port_num, 0);
    }
    else if ((vma->vm_pgoff >= EXANIC_PGOFF_FILTER_REGION)
              && (vma->vm_pgoff < EXANIC_PGOFF_DEVKIT_REGS))
    {
        printk(KERN_ERR "Failed to mmap with pgoff = EXANIC_PGOFF_FILTER_REGION");
        goto err_invalid_offset;

    }
    else if (vma->vm_pgoff == EXANIC_PGOFF_DEVKIT_REGS)
    {
        printk(KERN_ERR "Failed to mmap with pgoff = EXANIC_PGOFF_DEVKIT_REGS");
        goto err_invalid_offset;
    }
    else if (vma->vm_pgoff == EXANIC_PGOFF_DEVKIT_MEM)
    {
        printk(KERN_ERR "Failed to mmap with pgoff = EXANIC_PGOFF_DEVKIT_MEM");
        goto err_invalid_offset;
    }
    else if (vma->vm_pgoff >= EXANIC_PGOFF_TX_REGION_EXT &&
             vma->vm_pgoff < EXANIC_PGOFF_RX_REGION_EXT)
    {
        printk(KERN_ERR "Failed to mmap with pgoff = EXANIC_PGOFF_TX_REGION_EXT");
        goto err_invalid_offset;
    }
    else if (vma->vm_pgoff >= EXANIC_PGOFF_RX_REGION_EXT &&
             vma->vm_pgoff < EXANIC_PGOFF_DEVKIT_REGS_EXT)
    {
        printk(KERN_ERR "Failed to mmap with pgoff = EXANIC_PGOFF_RX_REGION_EXT");
        goto err_invalid_offset;
    }
    else if (vma->vm_pgoff == EXANIC_PGOFF_DEVKIT_REGS_EXT)
    {
        printk(KERN_ERR "Failed to mmap with pgoff = EXANIC_PGOFF_DEVKIT_REGS_EXT");
        goto err_invalid_offset;
    }
    else if (vma->vm_pgoff == EXANIC_PGOFF_DEVKIT_MEM_EXT)
    {
        printk(KERN_ERR "Failed to mmap with pgoff = EXANIC_PGOFF_DEVKIT_MEM_EXT");
        goto err_invalid_offset;
    }
    else
    {
        goto err_invalid_offset;
    }

    spin_unlock(&fakexanic->lock);
    return ret;

err_invalid_offset:
    spin_unlock(&fakexanic->lock);
    printk(KERN_ERR
        "%u: Tried to map an unknown region at page offset %lu\n",
        fakexanic->id, vma->vm_pgoff);
    return -EINVAL;
}

/**
 * Handles /dev/exanic ioctl().
 */
static long fakexanic_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
    struct fakexanic_ctx *ctx = filp->private_data;
    struct fakexanic *fakexanic = ctx->fakexanic;
    int ret;

    if (_IOC_TYPE(cmd) != EXANICCTL_TYPE)
        return -ENOTTY;

    switch (cmd)
    {
        case EXANICCTL_TX_BUFFER_ALLOC:
            {
                struct exanicctl_tx_buffer_alloc ctl;

                if (copy_from_user(&ctl, (void *)arg, sizeof(ctl)) != 0)
                    return -EFAULT;

                if (ctl.port_number >= fakexanic->num_ports)
                    return -EINVAL;

                if ((ctl.size & ~PAGE_MASK))
                    return -EINVAL;

                if (ctx->ts_info[ctl.port_number].offset != (uint32_t)(-1)) {
                    printk(KERN_ERR "can allocate tx buffer twice for one handler");
                    return -EFAULT;
                }
                spin_lock(&fakexanic->lock);
                ret = fakexanic_alloc_tx_region(ctx, ctl.port_number, ctl.size,
                        &ctl.offset);

                ctx->ts_info[ctl.port_number].offset = ctl.offset;
                ctx->ts_info[ctl.port_number].size = ctl.size;
                ctx->ts_info[ctl.port_number].last_readed_offset = (uint32_t)(-1);
                ((uint32_t*)ctx->registers)[REG_PORT_INDEX(ctl.port_number, REG_PORT_TX_COMMAND)] = (uint32_t)(-1);
                spin_unlock(&fakexanic->lock);
                if (ret != 0)
                    return ret;

                if (copy_to_user((void *)arg, &ctl, sizeof(ctl)) != 0)
                    return -EFAULT;

                return 0;
            }

        case EXANICCTL_TX_BUFFER_FREE:
            {
                struct exanicctl_tx_buffer_free ctl;

                if (copy_from_user(&ctl, (void *)arg, sizeof(ctl)) != 0)
                    return -EFAULT;

                if (ctl.port_number >= fakexanic->num_ports)
                    return -EINVAL;

                if ((ctl.offset & ~PAGE_MASK) || (ctl.size & ~PAGE_MASK))
                    return -EINVAL;

                spin_lock(&fakexanic->lock);
                ret = fakexanic_free_tx_region(ctx, ctl.port_number, ctl.size,
                        ctl.offset);
                    
                ctx->ts_info[ctl.port_number].offset = (uint32_t)(-1);
                spin_unlock(&fakexanic->lock);
                return ret;
            }

        case EXANICCTL_TX_FEEDBACK_ALLOC:
            {
                struct exanicctl_tx_feedback_alloc ctl;

                if (copy_from_user(&ctl, (void *)arg, sizeof(ctl)) != 0)
                    return -EFAULT;

                if (ctl.port_number >= fakexanic->num_ports)
                    return -EINVAL;

                spin_lock(&fakexanic->lock);
                ret = fakexanic_alloc_tx_feedback(ctx, ctl.port_number,
                        &ctl.feedback_slot);
                spin_unlock(&fakexanic->lock);
                if (ret != 0)
                    return ret;

                if (copy_to_user((void *)arg, &ctl, sizeof(ctl)) != 0)
                    return -EFAULT;

                return 0;
            }

        case EXANICCTL_TX_FEEDBACK_FREE:
            {
                struct exanicctl_tx_feedback_free ctl;

                if (copy_from_user(&ctl, (void *)arg, sizeof(ctl)) != 0)
                    return -EFAULT;

                if (ctl.port_number >= fakexanic->num_ports ||
                        ctl.feedback_slot >= EXANIC_TX_FEEDBACK_NUM_SLOTS)
                    return -EINVAL;

                spin_lock(&fakexanic->lock);
                ret = fakexanic_free_tx_feedback(ctx, ctl.port_number,
                        ctl.feedback_slot);
                spin_unlock(&fakexanic->lock);
                return ret;
            }

        case EXANICCTL_INFO:
            {
                struct exanicctl_info ctl;
                int i;

                ctl.tx_buffer_size = fakexanic->tx_region_size;
                ctl.filters_size = fakexanic->filters_size;

                for (i = 0; i < 4; i++)
                {
                    if (fakexanic->ports[i].netdev == NULL)
                        ctl.if_index[i] = 0;
                    else
                        ctl.if_index[i] = fakexanic->ports[i].netdev->ifindex;
                }

                if (copy_to_user((void *)arg, &ctl, sizeof(ctl)) != 0)
                    return -EFAULT;

                return 0;
            }

        case EXANICCTL_INFO_EX:
            {
                struct exanicctl_info_ex ctl;
                int i;

                ctl.tx_buffer_size = fakexanic->tx_region_size;
                ctl.filters_size = fakexanic->filters_size;
                ctl.max_buffers = fakexanic->max_filter_buffers;

                for (i = 0; i < 4; i++)
                {
                    if (fakexanic->ports[i].netdev == NULL)
                        ctl.if_index[i] = 0;
                    else
                        ctl.if_index[i] = fakexanic->ports[i].netdev->ifindex;
                }

                if (copy_to_user((void *)arg, &ctl, sizeof(ctl)) != 0) {
                    printk(KERN_ERR "failed to copy");
                    return -EFAULT;
                }
                return 0;
            }

        case EXANICCTL_INFO_EX2:
            {
                struct exanicctl_info_ex2 ctl;
                int i;

                memset(&ctl, 0, sizeof(ctl));
                ctl.tx_buffer_size = fakexanic->tx_region_size;
                ctl.filters_size = fakexanic->filters_size;
                ctl.max_buffers = fakexanic->max_filter_buffers;
                ctl.num_ports = fakexanic->num_ports;

                BUG_ON(EXANIC_MAX_PORTS > ARRAY_SIZE(ctl.if_index));
                for (i = 0; i < 4; i++)
                {
                    if (fakexanic->ports[i].netdev == NULL)
                        ctl.if_index[i] = 0;
                    else
                        ctl.if_index[i] = fakexanic->ports[i].netdev->ifindex;
                }

                if (copy_to_user((void *)arg, &ctl, sizeof(ctl)) != 0)
                    return -EFAULT;

                return 0;
            }

        case EXANICCTL_RX_FILTER_ADD_IP:
            {
                printk(KERN_ERR "Failed to ioctl with cmd = EXANICCTL_RX_FILTER_ADD_IP");
                return -EFAULT;
            }
        case EXANICCTL_RX_FILTER_ADD_MAC:
            {
                printk(KERN_ERR "Failed to ioctl with cmd = EXANICCTL_RX_FILTER_ADD_MAC");
                return -EFAULT;
            }
        case EXANICCTL_RX_FILTER_REMOVE_IP:
            {
                printk(KERN_ERR "Failed to ioctl with cmd = EXANICCTL_RX_FILTER_REMOVE_IP");
                return -EFAULT;
            }
        case EXANICCTL_RX_FILTER_REMOVE_MAC:
            {
                printk(KERN_ERR "Failed to ioctl with cmd = EXANICCTL_RX_FILTER_REMOVE_MAC");
                return -EFAULT;
            }
        case EXANICCTL_RX_FILTER_BUFFER_ALLOC:
            {
                printk(KERN_ERR "Failed to ioctl with cmd = EXANICCTL_RX_FILTER_REMOVE_MAC");
                return -EFAULT;
            }
        case EXANICCTL_RX_FILTER_BUFFER_ALLOC_EX:
            {
                printk(KERN_ERR "Failed to ioctl with cmd = EXANICCTL_RX_FILTER_BUFFER_ALLOC_EX");
                return -EFAULT;
            }
        case EXANICCTL_RX_FILTER_BUFFER_FREE:
            {
                printk(KERN_ERR "Failed to ioctl with cmd = EXANICCTL_RX_FILTER_BUFFER_FREE");
                return -EFAULT;
            }
        case EXANICCTL_RX_HASH_CONFIGURE:
            {
                printk(KERN_ERR "Failed to ioctl with cmd = EXANICCTL_RX_HASH_CONFIGURE");
                return -EFAULT;
            }
        case EXANICCTL_DEVKIT_INFO:
            {
                struct exanicctl_devkit_info ctl;
                ctl.regs_size = 0;
                ctl.mem_size = 0;

                if (copy_to_user((void *)arg, &ctl, sizeof(ctl)) != 0)
                    return -EFAULT;

                return 0;
            }    
        case EXANICCTL_DEVKIT_INFO_EX:
            {
                struct exanicctl_devkit_info ctl;
                ctl.regs_size = 0;
                ctl.mem_size = 0;

                if (copy_to_user((void *)arg, &ctl, sizeof(ctl)) != 0)
                    return -EFAULT;

                return 0;
            }    
        case EXANICCTL_DEVICE_USAGE:
            {
                printk(KERN_ERR "Failed to ioctl with cmd = EXANICCTL_DEVICE_USAGE");
                return -EFAULT;
            }    

        default:
            return -ENOTTY;
    }
}

struct file_operations fakexanic_fops = {
    .owner          = THIS_MODULE,
    .open           = fakexanic_open,
    .release        = fakexanic_release,
    .mmap           = fakexanic_mmap,
    .unlocked_ioctl = fakexanic_ioctl,
};

#endif