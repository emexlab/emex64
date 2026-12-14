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

#ifndef EMEX64VM_DEVICE_UDC_H
#define EMEX64VM_DEVICE_UDC_H

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <EmexFoundation/EmexFoundation.h>
#include <EmexToolchain/ETVirtualMachine/device/base.h>

#define EMEX64_UDC_PCI_VENDOR       0xE640
#define EMEX64_UDC_PCI_DEVICE       0x0003
#define EMEX64_UDC_SIZE             0x1000

#define UDC_EP_COUNT                5
#define UDC_MAX_PACKET_BUF          (1024 * 1024)

/* Global registers */
#define UDC_REG_CTRL                0x00
#define UDC_REG_STATUS              0x08
#define UDC_REG_IRQ_STAT            0x10
#define UDC_REG_IRQ_MASK            0x18
#define UDC_REG_DEV_ADDR            0x20
#define UDC_REG_SETUP               0x28

#define UDC_REG_EP0_CTRL            0x30
#define UDC_REG_EP0_DMA             0x38
#define UDC_REG_EP0_LEN             0x40
#define UDC_REG_EP0_STAT            0x48

#define UDC_EP_BASE(n)              (0x80 + ((UInt64)(n) * 0x20))
#define UDC_REG_EP_CTRL(n)          (UDC_EP_BASE(n) + 0x00)
#define UDC_REG_EP_DMA(n)           (UDC_EP_BASE(n) + 0x08)
#define UDC_REG_EP_LEN(n)           (UDC_EP_BASE(n) + 0x10)
#define UDC_REG_EP_STAT(n)          (UDC_EP_BASE(n) + 0x18)

#define UDC_CTRL_RUN                (1ULL << 0)
#define UDC_CTRL_SOFT_RESET         (1ULL << 1)

#define UDC_STAT_ATTACHED           (1ULL << 0)
#define UDC_STAT_SPEED_HIGH         (2ULL << 1)

#define UDC_IRQ_BUS_RESET           (1ULL << 0)
#define UDC_IRQ_SETUP_PKT           (1ULL << 1)
#define UDC_IRQ_EP0_DONE            (1ULL << 2)
#define UDC_IRQ_EP_OUT_DONE         (1ULL << 3)
#define UDC_IRQ_EP_IN_DONE          (1ULL << 4)

#define UDC_EP_START                (1ULL << 0)
#define UDC_EP_DIR_IN               (1ULL << 1)
#define UDC_EP_STALL                (1ULL << 2)
#define UDC_EP_ZLP                  (1ULL << 3)
#define UDC_EP_ENABLE               (1ULL << 4)

enum {
    UDC_WIRE_ATTACH = 1,
    UDC_WIRE_DETACH = 2,
    UDC_WIRE_BUS_RESET = 3,
    UDC_WIRE_SETUP = 4,
    UDC_WIRE_BULK_OUT = 5,
    UDC_WIRE_BULK_IN = 6,
    UDC_WIRE_COMPLETE = 7,
    UDC_WIRE_CANCEL = 8,
};

enum {
    UDC_WIRE_STAT_ACK = 0,
    UDC_WIRE_STAT_STALL = 1,
    UDC_WIRE_STAT_NAK = 2,
};

typedef struct __attribute__((packed)) {
    UInt32 type;
    UInt32 seq;
    UInt8 ep;
    UInt8 status;
    UInt16 flags;
    UInt32 length;
} udc_wire_hdr_t;

typedef struct __E64Machine *E64MachineRef;

typedef struct {
    UInt64 ctrl;
    UInt64 dma;
    UInt64 len;
    UInt64 stat;

    UInt32 pending_seq;
    bool host_waiting;

    UInt8 rx_buf[UDC_MAX_PACKET_BUF];
    UInt32 rx_len;
    bool rx_ready;
} emex64_udc_ep_t;

typedef struct {
    UInt64 ctrl;
    UInt64 status;
    UInt64 irq_stat;
    UInt64 irq_mask;
    UInt64 dev_addr;
    UInt64 setup_pkt;

    emex64_udc_ep_t ep[UDC_EP_COUNT];
    UInt8 tx_buf[UDC_MAX_PACKET_BUF];

    UInt8 *ram;
    UInt64 ram_size;

    int sock_fd;
    pthread_t thread;
    pthread_mutex_t mutex;
    atomic_bool running;

    E64MachineRef machine;
} emex64_udc_t;

emex64_udc_t *emex64_udc_alloc(E64MachineRef machine, UInt64 mmio_base);
void emex64_udc_receive_wire(emex64_udc_t *u, const udc_wire_hdr_t *hdr, const UInt8 *payload);
void emex64_udc_reset(emex64_udc_t *u);
void emex64_udc_dealloc(emex64_udc_t *u);

UInt64 emex64_udc_read(E64CoreRef core, void *device, UInt64 offset, EFSize size);
void emex64_udc_write(E64CoreRef core, void *device, UInt64 offset, UInt64 value, EFSize size);

#endif /* EMEX64VM_DEVICE_UDC_H */