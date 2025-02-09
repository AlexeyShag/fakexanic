#ifndef FAKEXANIC_CTX
#define FAKEXANIC_CTX

#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/skbuff.h>
#include <linux/etherdevice.h>

#include "fakexanic-struct.h"

void setup_registers(struct fakexanic* fakexanic, void* registers) {
    uint32_t* reg_prt = ((uint32_t*)registers);
    int port_num;
    int64_t dev_date;

    reg_prt[REG_EXANIC_INDEX(REG_EXANIC_HW_ID)] = EXANIC_HW_X40;
    reg_prt[REG_EXANIC_INDEX(REG_EXANIC_FUNCTION_ID)] = EXANIC_FUNCTION_NIC;
    reg_prt[REG_EXANIC_INDEX(REG_EXANIC_CAPS)] = EXANIC_CAP_10G;
    reg_prt[REG_EXANIC_INDEX(REG_EXANIC_CLK_HZ)] = 1000000000; // 1 GHz

    reg_prt[REG_EXANIC_INDEX(REG_EXANIC_PCIE_IF_VER)] = 1;

    dev_date = 1735689600; // 2025-01-01
    memcpy(
        &reg_prt[REG_EXANIC_INDEX(REG_EXANIC_HW_REV_DATE)],
        (void*)(&dev_date), sizeof(dev_date)); 

    for (port_num = 0; port_num < fakexanic->num_ports; ++port_num) {
        reg_prt[REG_PORT_INDEX(port_num, REG_PORT_FLAGS)] 
            |= EXANIC_PORT_FLAG_LOOPBACK | EXANIC_PORT_FLAG_PROMISCUOUS;

        reg_prt[REG_PORT_INDEX(port_num, REG_PORT_STATUS)]
            |= EXANIC_PORT_STATUS_ENABLED;

        reg_prt[REG_PORT_INDEX(port_num, REG_PORT_ENABLED)] = 1;

        reg_prt[REG_PORT_INDEX(port_num, REG_PORT_SPEED)] = 10000; // 10'000 Mbs
    
        reg_prt[REG_PORT_INDEX(port_num, REG_PORT_TX_SUPPORTED_TYPES)] = EXANIC_TX_TYPE_RAW;

        reg_prt[REG_PORT_INDEX(port_num, REG_PORT_TX_REGION_SIZE)] = TX_REGION_USABLE_SIZE;
    }
}

struct fakexanic_ctx *fakexanic_alloc_ctx(struct fakexanic *fakexanic)
{
    struct fakexanic_ctx *ctx;
    uint32_t port_num = 0;

    ctx = kmalloc(sizeof(*ctx), GFP_KERNEL);
    if (ctx == NULL) {
        printk(KERN_ERR "cannot allocate context");
        return NULL;
    }

    ctx->fakexanic = fakexanic;
 
    ctx->registers = kzalloc(REGS_REGION_SIZE, GFP_KERNEL);
    if (ctx->registers == NULL) {
        printk(KERN_ERR "cannot allocate registars");
        kfree(ctx);
        return NULL;
    }
    setup_registers(ctx->fakexanic, ctx->registers);
    list_add_tail(&ctx->node, &fakexanic->ctxs);

    for (port_num = 0; port_num < NUM_PORTS; ++port_num) {
        ctx->ts_info[port_num].offset = (uint32_t)(-1);
    }
    return ctx;
}

void fakexanic_free_ctx (struct fakexanic_ctx* ctx) {
    list_del(&ctx->node);
    kfree(ctx->registers);
    kfree(ctx);
}


int fakexanic_alloc_tx_region(struct fakexanic_ctx *ctx, unsigned port_num,
                           size_t size, size_t *offset_ptr)
{
    struct fakexanic *fakexanic = ctx->fakexanic;
    struct fakexanic_port *port = &fakexanic->ports[port_num];
    size_t usable_start_page = port->tx_region_usable_offset >> PAGE_SHIFT;
    size_t usable_end_page = usable_start_page +
        (port->tx_region_usable_size >> PAGE_SHIFT);
    size_t num_pages = size >> PAGE_SHIFT;
    size_t page, p;

    /* Scan through the bitmap looking for a contiguous region of num_pages */
    for (page = usable_start_page; page + num_pages <= usable_end_page; page++)
    {
        for (p = page; p < page + num_pages; p++)
            if (test_bit(p, fakexanic->tx_region_bitmap))
                break;
        if (p >= page + num_pages)
            break;
    }

    if (page + num_pages > usable_end_page)
    {
        printk(KERN_ERR
            "%u: Failed to allocate TX region of size: 0x%05zx.\n",
            fakexanic->id, size);
        return -ENOMEM;
    }

    /* Mark the region as allocated to this fd */
    for (p = page; p < page + num_pages; p++)
    {
        set_bit(p, fakexanic->tx_region_bitmap);
    }

    printk(KERN_INFO
        "%u: Allocated TX region offset: 0x%08lx, size: 0x%05zx.\n",
        fakexanic->id, page * PAGE_SIZE, size);

    /* Return the allocated offset */
    *offset_ptr = page * PAGE_SIZE;
    return 0;
}

/**
 * Deallocate part of the TX region.
 *
 * Called with exanic mutex held.
 */
int fakexanic_free_tx_region(struct fakexanic_ctx *ctx, unsigned port_num,
                          size_t size, size_t offset)
{
    struct fakexanic *fakexanic = ctx->fakexanic;
    size_t start_page = offset >> PAGE_SHIFT;
    size_t end_page = start_page + (size >> PAGE_SHIFT);
    size_t p;

    /* Test whether the page was allocated to this fd, then free it */
    for (p = start_page; p < end_page; p++)
    {
        if (test_bit(p, fakexanic->tx_region_bitmap))
        {
            clear_bit(p, fakexanic->tx_region_bitmap);
        }
    }

    printk(KERN_INFO
        "%u: Freed TX region offset: 0x%08zx, size: 0x%05zx.\n",
        fakexanic->id, offset, size);

    return 0;
}

/**
 * Allocate a TX feedback slot.
 *
 * Called with the exanic mutex held.
 */
int fakexanic_alloc_tx_feedback(struct fakexanic_ctx *ctx, unsigned port_num,
                             unsigned *feedback_slot_ptr)
{
    struct fakexanic *fakexanic = ctx->fakexanic;
    unsigned slot;

    slot = find_first_zero_bit(fakexanic->tx_feedback_bitmap, EXANIC_TX_FEEDBACK_NUM_SLOTS);
    if (slot == EXANIC_TX_FEEDBACK_NUM_SLOTS)
    {
        printk(KERN_ERR
            "%u: Failed to allocate TX feedback slot.\n", fakexanic->id);
        return -ENOMEM;
    }

    set_bit(slot, fakexanic->tx_feedback_bitmap);

    printk(KERN_INFO
        "%u: Allocated TX feedback slot: %d\n", fakexanic->id, slot);

    *feedback_slot_ptr = slot;
    return 0;
}

/**
 * Deallocate a TX feedback slot.
 *
 * Called with the exanic mutex held.
 */
int fakexanic_free_tx_feedback(struct fakexanic_ctx *ctx, unsigned port_num,
                            unsigned feedback_slot)
{
    struct fakexanic *fakexanic = ctx->fakexanic;

    if (test_bit(feedback_slot, fakexanic->tx_feedback_bitmap))
    {
        clear_bit(feedback_slot, fakexanic->tx_feedback_bitmap);
    }

    printk(KERN_INFO
        "%u: Freed TX feedback slot: %d\n", fakexanic->id, feedback_slot);

    return 0;
}

#endif