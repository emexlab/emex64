/*
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Copyright (C) 2026 emexlab
 *
 * This file is part of emex64.
 *
 * emex64 is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * emex64 is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with emex64. If not, see <https://www.gnu.org/licenses/>.
 */

#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/select.h>
#include <EmexFoundation/EmexFoundation.h>
#include <EmexToolchain/ETVirtualMachine/E64Machine.h>
#include <EmexToolchain/ETVirtualMachine/device/board/udc.h>
#include <EmexToolchain/ETVirtualMachine/device/internal/controller/E64IC.h>

#define UDC_DEFAULT_SOCK_PATH "/tmp/emex64-udc.sock"

static void udc_update_irq(emex64_udc_t *u)
{
    SInt32 level = (u->irq_stat & u->irq_mask) != 0;
    if(level)
    {
        E64ICRaiseInterrupt(u->machine->interruptController, EMEX64_IRQ_UDC);
    }
    else
    {
        E64ICClearInterrupt(u->machine->interruptController, EMEX64_IRQ_UDC);
    }
}

static void udc_send_wire(emex64_udc_t *u,
                          UInt32 type,
                          UInt32 seq,
                          UInt8 ep,
                          UInt8 status,
                          const void *payload,
                          UInt32 length)
{
    if(u->sock_fd < 0)
    {
        return;
    }

    udc_wire_hdr_t hdr = {
        .type = type,
        .seq = seq,
        .ep = ep,
        .status = status,
        .flags = 0,
        .length = length,
    };

    (void)write(u->sock_fd, &hdr, sizeof(hdr));
    if(length > 0 && payload != NULL)
    {
        (void)write(u->sock_fd, payload, length);
    }
}

static bool udc_dma_read(emex64_udc_t *u,
                         UInt64 gpa,
                         void *dst,
                         UInt32 len)
{
    if(u->ram == NULL || gpa >= u->ram_size || (UInt64)len > u->ram_size - gpa)
    {
        return false;
    }

    memcpy(dst, u->ram + gpa, len);
    return true;
}

static bool udc_dma_write(emex64_udc_t *u,
                          UInt64 gpa,
                          const void *src,
                          UInt32 len)
{
    if(u->ram == NULL || gpa >= u->ram_size || (UInt64)len > u->ram_size - gpa)
    {
        return false;
    }

    memcpy(u->ram + gpa, src, len);
    return true;
}

static void udc_complete_ep(emex64_udc_t *u,
                            UInt32 idx)
{
    emex64_udc_ep_t *ep = &u->ep[idx];
    UInt8 ep_addr = (idx == 0) ? 0x00 : ((ep->ctrl & UDC_EP_DIR_IN) ? (UInt8)(0x80 | idx) : (UInt8)idx);

    if(ep->ctrl & UDC_EP_STALL)
    {
        ep->ctrl &= ~(UDC_EP_START | UDC_EP_STALL);
        ep->host_waiting = false;
        udc_send_wire(u, UDC_WIRE_COMPLETE, ep->pending_seq, ep_addr, UDC_WIRE_STAT_STALL, NULL, 0);
        u->irq_stat |= (idx == 0) ? UDC_IRQ_EP0_DONE : UDC_IRQ_EP_IN_DONE;
        udc_update_irq(u);
        return;
    }

    if(!(ep->ctrl & UDC_EP_START))
    {
        return;
    }

    if(ep->ctrl & UDC_EP_DIR_IN)
    {
        if(!ep->host_waiting)
        {
            return;
        }

        UInt32 xfer = (UInt32)ep->len;
        if(xfer > UDC_MAX_PACKET_BUF)
        {
            xfer = UDC_MAX_PACKET_BUF;
        }

        if(xfer > 0 && !udc_dma_read(u, ep->dma, u->tx_buf, xfer))
        {
            ep->ctrl &= ~UDC_EP_START;
            ep->host_waiting = false;
            udc_send_wire(u, UDC_WIRE_COMPLETE, ep->pending_seq, ep_addr, UDC_WIRE_STAT_STALL, NULL, 0);
            return;
        }

        ep->ctrl &= ~UDC_EP_START;
        ep->host_waiting = false;
        udc_send_wire(u, UDC_WIRE_COMPLETE, ep->pending_seq, ep_addr, UDC_WIRE_STAT_ACK, u->tx_buf, xfer);
        u->irq_stat |= (idx == 0) ? UDC_IRQ_EP0_DONE : UDC_IRQ_EP_IN_DONE;
        udc_update_irq(u);
    }
    else
    {
        if(!ep->rx_ready)
        {
            return;
        }

        UInt32 xfer = (UInt32)ep->len < ep->rx_len ? (UInt32)ep->len : ep->rx_len;
        if(xfer > 0 && !udc_dma_write(u, ep->dma, ep->rx_buf, xfer))
        {
            ep->ctrl &= ~UDC_EP_START;
            ep->rx_ready = false;
            udc_send_wire(u, UDC_WIRE_COMPLETE, ep->pending_seq, ep_addr, UDC_WIRE_STAT_STALL, NULL, 0);
            return;
        }

        ep->len = xfer;
        ep->rx_ready = false;
        ep->ctrl &= ~UDC_EP_START;
        if(idx != 0)
        {
            ep->host_waiting = false;
            udc_send_wire(u, UDC_WIRE_COMPLETE, ep->pending_seq, ep_addr, UDC_WIRE_STAT_ACK, NULL, 0);
        }

        u->irq_stat |= (idx == 0) ? UDC_IRQ_EP0_DONE : UDC_IRQ_EP_OUT_DONE;
        udc_update_irq(u);
    }
}

void emex64_udc_receive_wire(emex64_udc_t *u,
                             const udc_wire_hdr_t *hdr,
                             const UInt8 *payload)
{
    pthread_mutex_lock(&u->mutex);

    switch(hdr->type)
    {
        case UDC_WIRE_BUS_RESET:
            u->dev_addr = 0;
            for(UInt32 i = 0; i < UDC_EP_COUNT; i++)
            {
                u->ep[i].ctrl &= ~UDC_EP_START;
                u->ep[i].rx_ready = false;
                u->ep[i].host_waiting = false;
            }
            u->irq_stat |= UDC_IRQ_BUS_RESET;
            udc_update_irq(u);
            break;
        case UDC_WIRE_SETUP:
        {
            if(hdr->length >= 8 && payload != NULL)
            {
                for(UInt32 i = 1; i < UDC_EP_COUNT; i++)
                {
                    emex64_udc_ep_t *ep = &u->ep[i];

                    if(ep->host_waiting)
                    {
                        ep->host_waiting = false;
                        ep->pending_seq = 0;
                    }
                }
                memcpy(&u->setup_pkt, payload, 8);
                u->ep[0].pending_seq = hdr->seq;
                u->ep[0].host_waiting = true;
                UInt32 data_len = hdr->length - 8;
                if(data_len > 0 && data_len <= UDC_MAX_PACKET_BUF)
                {
                    memcpy(u->ep[0].rx_buf, payload + 8, data_len);
                    u->ep[0].rx_len = data_len;
                    u->ep[0].rx_ready = true;
                }
                else
                {
                    u->ep[0].rx_len = 0;
                    u->ep[0].rx_ready = false;
                }
                u->irq_stat |= UDC_IRQ_SETUP_PKT;
                udc_update_irq(u);
            }
            break;
        }
        case UDC_WIRE_BULK_OUT:
        {
            UInt32 idx = hdr->ep & 0x0F;
            if(idx >= 1 && idx < UDC_EP_COUNT && hdr->length <= UDC_MAX_PACKET_BUF)
            {
                if(hdr->length > 0 && payload != NULL)
                {
                    memcpy(u->ep[idx].rx_buf, payload, hdr->length);
                }
                u->ep[idx].rx_len = hdr->length;
                u->ep[idx].rx_ready = true;
                u->ep[idx].pending_seq = hdr->seq;
                udc_complete_ep(u, idx);
            }
            break;
        }
        case UDC_WIRE_BULK_IN:
        {
            UInt32 idx = hdr->ep & 0x0F;
            if(idx >= 1 && idx < UDC_EP_COUNT)
            {
                emex64_udc_ep_t *ep = &u->ep[idx];
                ep->host_waiting = false;
                ep->pending_seq = 0;
                if(!(ep->ctrl & UDC_EP_START) || !(ep->ctrl & UDC_EP_DIR_IN))
                {
                    udc_send_wire(u, UDC_WIRE_COMPLETE, hdr->seq, hdr->ep, UDC_WIRE_STAT_NAK, NULL, 0);
                    break;
                }
                ep->pending_seq = hdr->seq;
                ep->host_waiting = true;
                udc_complete_ep(u, idx);
            }
            break;
        }
        case UDC_WIRE_CANCEL:
        {
            UInt32 idx = hdr->ep & 0x0F;
            if(idx >= 1 && idx < UDC_EP_COUNT && (hdr->ep & 0x80))
            {
                emex64_udc_ep_t *ep = &u->ep[idx];
                if(ep->host_waiting && ep->pending_seq == hdr->seq)
                {
                    ep->host_waiting = false;
                    ep->pending_seq = 0;
                    udc_send_wire(u, UDC_WIRE_COMPLETE, hdr->seq, hdr->ep, UDC_WIRE_STAT_NAK, NULL, 0);
                }
            }
            break;
        }
        default:
            break;
    }

    pthread_mutex_unlock(&u->mutex);
}

static bool udc_read_exact(int fd,
                           void *buf,
                           size_t len)
{
    UInt8 *p = (UInt8 *)buf;
    size_t got = 0;
    while(got < len)
    {
        SInt64 n = read(fd, p + got, len - got);
        if(n <= 0)
        {
            return false;
        }
        got += (size_t)n;
    }
    return true;
}

static int udc_open_socket(void)
{
    const char *path = getenv("EMEX64_UDC_SOCK");
    if(path == NULL || path[0] == '\0')
    {
        path = UDC_DEFAULT_SOCK_PATH;
    }

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if(fd < 0)
    {
        return -1;
    }

    struct sockaddr_un addr = { 0 };
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, path, sizeof(addr.sun_path) - 1);

    if(connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0)
    {
        close(fd);
        return -1;
    }

    return fd;
}

static void udc_connect_socket(emex64_udc_t *u)
{
    int fd = udc_open_socket();
    if(fd >= 0)
    {
        u->sock_fd = fd;
    }
}

static void *udc_io_thread(void *arg)
{
    emex64_udc_t *u = (emex64_udc_t *)arg;
    static UInt8 payload[UDC_MAX_PACKET_BUF + 8];

    while(atomic_load(&u->running))
    {
        pthread_mutex_lock(&u->mutex);
        int fd = u->sock_fd;
        pthread_mutex_unlock(&u->mutex);

        if(fd < 0)
        {
            int new_fd = udc_open_socket();
            if(new_fd >= 0)
            {
                pthread_mutex_lock(&u->mutex);
                if(u->sock_fd < 0 && atomic_load(&u->running))
                {
                    u->sock_fd = new_fd;
                    if(u->ctrl & UDC_CTRL_RUN)
                    {
                        udc_send_wire(u, UDC_WIRE_ATTACH, 0, 0, 0, NULL, 0);
                    }
                    new_fd = -1;
                }
                pthread_mutex_unlock(&u->mutex);

                if(new_fd >= 0)
                {
                    close(new_fd);
                }
            }
            else
            {
                usleep(50000);
            }
            continue;
        }

        fd_set fds;
        struct timeval tv;
        FD_ZERO(&fds);
        FD_SET(fd, &fds);
        tv.tv_sec = 0;
        tv.tv_usec = 100000;

        SInt32 ready = select(fd + 1, &fds, NULL, NULL, &tv);
        if(ready <= 0)
        {
            continue;
        }

        udc_wire_hdr_t hdr;
        if(!udc_read_exact(fd, &hdr, sizeof(hdr)) ||
           hdr.length > sizeof(payload) ||
           (hdr.length > 0 && !udc_read_exact(fd, payload, hdr.length)))
        {
            pthread_mutex_lock(&u->mutex);
            if(u->sock_fd == fd)
            {
                close(u->sock_fd);
                u->sock_fd = -1;
            }
            pthread_mutex_unlock(&u->mutex);
            continue;
        }

        emex64_udc_receive_wire(u, &hdr, hdr.length > 0 ? payload : NULL);
    }

    return NULL;
}

static inline void emex64_udc_start(emex64_udc_t *u)
{
    if(u->running)
    {
        return;
    }

    udc_connect_socket(u);
    atomic_store(&u->running, true);
    pthread_create(&u->thread, NULL, udc_io_thread, u);
}

static inline void emex64_udc_stop(emex64_udc_t *u)
{
    if(!u->running)
    {
        return;
    }

    atomic_store(&u->running, false);
    pthread_join(u->thread, NULL);
    if(u->sock_fd >= 0)
    {
        close(u->sock_fd);
        u->sock_fd = -1;
    }
}

emex64_udc_t *emex64_udc_alloc(E64MachineRef machine,
                               UInt64 mmio_base)
{
    emex64_udc_t *u = calloc(1, sizeof(emex64_udc_t));
    if(u == NULL)
    {
        return NULL;
    }

    u->ram = E64MemoryMapPhysical(machine->memory, 0, 1, false);
    u->ram_size = E64MemoryGetSize(machine->memory);
    if(u->ram == NULL)
    {
        free(u);
        return NULL;
    }

    EFAUTOREL E64MMIORegionRef UDCRegion = E64MMIORegionCreate(kEFAllocatorDefault, mmio_base, EMEX64_UDC_SIZE, u, emex64_udc_read, emex64_udc_write, NULL);
    if(UDCRegion == NULL || !E64MMIOBusRegisterRegion(machine->mmioBus, UDCRegion))
    {
        free(u);
        return NULL;
    }

    u->machine = machine;
    u->sock_fd = -1;

    pthread_mutex_init(&u->mutex, NULL);
    atomic_store(&u->running, false);
    emex64_udc_start(u);

    return u;
}

void emex64_udc_reset(emex64_udc_t *u)
{
    if(u == NULL)
    {
        return;
    }

    pthread_mutex_lock(&u->mutex);

    bool was_attached = (u->ctrl & UDC_CTRL_RUN) != 0;
    u->ctrl = 0;
    u->status = 0;
    u->irq_stat = 0;
    u->irq_mask = 0;
    u->dev_addr = 0;
    u->setup_pkt = 0;
    memset(u->ep, 0, sizeof(u->ep));

    if(was_attached)
    {
        udc_send_wire(u, UDC_WIRE_DETACH, 0, 0, 0, NULL, 0);
    }

    udc_update_irq(u);
    pthread_mutex_unlock(&u->mutex);
}

void emex64_udc_dealloc(emex64_udc_t *u)
{
    if(u == NULL)
    {
        return;
    }

    emex64_udc_stop(u);
    pthread_mutex_destroy(&u->mutex);
    free(u);
}

UInt64 emex64_udc_read(E64CoreRef core,
                       void *device,
                       UInt64 offset,
                       EFSize size)
{
    emex64_udc_t *u = (emex64_udc_t *)device;

    pthread_mutex_lock(&u->mutex);
    UInt64 result = 0;

    switch(offset)
    {
        case UDC_REG_CTRL:
            result = u->ctrl;
            break;
        case UDC_REG_STATUS:
            result = u->status;
            break;
        case UDC_REG_IRQ_STAT:
            result = u->irq_stat;
            break;
        case UDC_REG_IRQ_MASK:
            result = u->irq_mask;
            break;
        case UDC_REG_DEV_ADDR:
            result = u->dev_addr;
            break;
        case UDC_REG_SETUP:
            result = u->setup_pkt;
            break;
        case UDC_REG_EP0_CTRL:
            result = u->ep[0].ctrl;
            break;
        case UDC_REG_EP0_DMA:
            result = u->ep[0].dma;
            break;
        case UDC_REG_EP0_LEN:
            result = u->ep[0].len;
            break;
        case UDC_REG_EP0_STAT:
            result = u->ep[0].stat;
            break;
        default:
            if(offset >= UDC_EP_BASE(1) && offset < UDC_EP_BASE(UDC_EP_COUNT))
            {
                UInt32 idx = (UInt32)((offset - 0x80) / 0x20);
                UInt64 reg = (offset - 0x80) % 0x20;
                switch(reg)
                {
                    case 0x00:
                        result = u->ep[idx].ctrl;
                        break;
                    case 0x08:
                        result = u->ep[idx].dma;
                        break;
                    case 0x10:
                        result = u->ep[idx].len;
                        break;
                    case 0x18:
                        result = u->ep[idx].stat;
                        break;
                    default:
                        break;
                }
            }
            break;
    }

    pthread_mutex_unlock(&u->mutex);
    return result;
}

void emex64_udc_write(E64CoreRef core,
                      void *device,
                      UInt64 offset,
                      UInt64 value,
                      EFSize size)
{
    emex64_udc_t *u = (emex64_udc_t *)device;

    pthread_mutex_lock(&u->mutex);

    switch(offset)
    {
        case UDC_REG_CTRL:
        {
            UInt64 prev = u->ctrl;
            if(value & UDC_CTRL_SOFT_RESET)
            {
                if(prev & UDC_CTRL_RUN)
                {
                    udc_send_wire(u, UDC_WIRE_DETACH, 0, 0, 0, NULL, 0);
                }
                u->ctrl = 0;
                u->status = 0;
                u->irq_stat = 0;
                u->dev_addr = 0;
                memset(u->ep, 0, sizeof(u->ep));
                udc_update_irq(u);
                break;
            }
            u->ctrl = value;
            if(!(prev & UDC_CTRL_RUN) && (value & UDC_CTRL_RUN))
            {
                u->status = UDC_STAT_ATTACHED | UDC_STAT_SPEED_HIGH;
                udc_send_wire(u, UDC_WIRE_ATTACH, 0, 0, 0, NULL, 0);
            }
            else if((prev & UDC_CTRL_RUN) && !(value & UDC_CTRL_RUN))
            {
                u->status = 0;
                udc_send_wire(u, UDC_WIRE_DETACH, 0, 0, 0, NULL, 0);
            }
            break;
        }
        case UDC_REG_IRQ_STAT:
            u->irq_stat &= ~value;
            udc_update_irq(u);
            break;
        case UDC_REG_IRQ_MASK:
            u->irq_mask = value;
            udc_update_irq(u);
            break;
        case UDC_REG_DEV_ADDR:
            u->dev_addr = value & 0x7F;
            break;
        case UDC_REG_EP0_CTRL:
            u->ep[0].ctrl = value;
            udc_complete_ep(u, 0);
            break;
        case UDC_REG_EP0_DMA:
            u->ep[0].dma = value;
            break;
        case UDC_REG_EP0_LEN:
            u->ep[0].len = value;
            break;
        default:
            if(offset >= UDC_EP_BASE(1) && offset < UDC_EP_BASE(UDC_EP_COUNT))
            {
                UInt32 idx = (UInt32)((offset - 0x80) / 0x20);
                UInt64 reg = (offset - 0x80) % 0x20;
                switch(reg)
                {
                    case 0x00:
                        u->ep[idx].ctrl = value;
                        udc_complete_ep(u, idx);
                        break;
                    case 0x08:
                        u->ep[idx].dma = value;
                        break;
                    case 0x10:
                        u->ep[idx].len = value;
                        break;
                    default:
                        break;
                }
            }
            break;
    }

    pthread_mutex_unlock(&u->mutex);
}
