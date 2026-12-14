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

#include <pthread.h>
#include <string.h>
#include <EmexFoundation/EmexFoundation.h>
#include <EmexToolchain/ETVirtualMachine/E64Machine.h>
#include <EmexToolchain/ETVirtualMachine/device/internal/controller/E64IC.h>
#include <EmexToolchain/ETVirtualMachine/device/internal/controller/mem.h>
#include <EmexToolchain/ETVirtualMachine/device/board/controller/power.h>
#include <EmexToolchain/ETVirtualMachine/device/board/rtc.h>
#include <EmexToolchain/ETVirtualMachine/device/internal/cpuid.h>
#include <EmexToolchain/ETVirtualMachine/device/internal/timer.h>
#include <EmexToolchain/ETVirtualMachine/device/internal/E64SysCfg.h>
#include <EmexToolchain/ETVirtualMachine/device/board/uart.h>
#include <EmexToolchain/ETVirtualMachine/device/board/controller/8042.h>
#include <EmexToolchain/ETVirtualMachine/device/board/display.h>

static void __E64MachineDeinit(EFObjectRef machineRef)
{
    __E64Machine machine = (__E64Machine)machineRef;

    if(machine->net != NULL)
    {
        emex64_net_dealloc(machine->net);
    }
    if(machine->sb16 != NULL)
    {
        emex64_sb16_dealloc(machine->sb16);
    }

    for(UInt8 i = 0; i < machine->coreCount; i++)
    {
        EFReleaseTry(machine->cores[i]);
    }
    pthread_mutex_destroy(&machine->mmioLock);
    pthread_mutex_destroy(&machine->resetLock);
    pthread_cond_destroy(&machine->resetCond);
    EFReleaseTry(machine->persistentStore);
    EFReleaseTry(machine->memory);
    EFReleaseTry(machine->mmioBus);
    EFReleaseTry(machine->interruptController);
    EFReleaseTry(machine->systemConfiguration);
    EFReleaseTry(machine->llbFlash);
    if(machine->timer != NULL)
    {
        emex64_timer_dealloc(machine->timer);
    }
    if(machine->uart != NULL)
    {
        emex64_uart_dealloc(machine->uart);
    }
    emex64_display_stop(machine->display);
    if(machine->gpu != NULL)
    {
        emex64_gpu_dealloc(machine->gpu);
    }
    if(machine->display != NULL)
    {
        emex64_display_dealloc(machine->display);
    }
    if(machine->emex8042 != NULL)
    {
        emex64_8042_dealloc(machine->emex8042);
    }
    if(machine->nvram != NULL)
    {
        emex64_nvram_dealloc(machine->nvram);
    }

    if(machine->sata != NULL)
    {
        emex64_sata_dealloc(machine->sata);
    }
    if(machine->nvme != NULL)
    {
        emex64_nvme_dealloc(machine->nvme);
    }
    if(machine->usb != NULL)
    {
        emex64_usb_dealloc(machine->usb);
    }
    if(machine->pcie != NULL)
    {
        emex64_pcie_dealloc(machine->pcie);
    }
    if(machine->udc != NULL)
    {
        emex64_udc_dealloc(machine->udc);
    }
}

static EFClassDefinitionV4 E64MachineClass = {
    .header = {
        .version = 4,
        .typeID = kEFTypeIDNone,
        .name = EFSTR_FILESCOPE("E64Machine"),
    },
    .init = NULL,
    .deinit = __E64MachineDeinit,
    .equal = NULL,
    .hash = NULL,
    .copyDescription = NULL,
    .copyDebugDescription = NULL,
};

static void E64MachineRegisterClass(void)
{
    EFClassRegister(&E64MachineClass);
}

EFTypeID E64MachineGetTypeID(void)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, E64MachineRegisterClass);
    return E64MachineClass.header.typeID;
}

static void __E64MachineWakeCore(void *context,
                                 UInt8 core)
{
    __E64Machine machine = (__E64Machine)context;
    if(core < machine->coreCount)
    {
        __E64CoreKick((__E64Core)machine->cores[core]);
    }
}

E64MachineRef E64MachineCreate(EFAllocatorRef allocatorRef)
{
    return E64MachineCreateWithOptions(allocatorRef, E64MachineOptionsDefault);
}

E64MachineRef E64MachineCreateWithOptions(EFAllocatorRef allocatorRef,
                                          E64MachineOptions options)
{
    EFAUTOREL __E64Machine machine = (__E64Machine)EFObjectCreate(allocatorRef, E64MachineGetTypeID(), (EFIndex)sizeof(struct __E64Machine));
    if(machine == NULL)
    {
        return NULL;
    }

    if(options.persistentStore != NULL)
    {
        machine->persistentStore = EFRetain(options.persistentStore);
        if(machine->persistentStore == NULL)
        {
            goto create_persistent_store;
        }
    }
    else
create_persistent_store:
    {
        machine->persistentStore = ETPersistentStoreCreateInMemory(allocatorRef);
        if(machine->persistentStore == NULL)
        {
            return NULL;
        }
    }

    machine->ecid = options.ecid;

    if(options.host != NULL)
    {
        machine->embedded = true;
        machine->host = *options.host;
    }

    machine->memory = E64MemoryCreate(allocatorRef, options.memoryLength);
    if(machine->memory == NULL)
    {
        return NULL;
    }

    machine->mmioBus = E64MMIOBusCreate(allocatorRef);
    if(machine->mmioBus == NULL)
    {
        return NULL;
    }

    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&machine->mmioLock, &attr);
    pthread_mutexattr_destroy(&attr);
    pthread_mutex_init(&machine->resetLock, NULL);
    pthread_cond_init(&machine->resetCond, NULL);

    UInt8 cores = options.coreCount == 0 ? 1 : options.coreCount;
    if(cores > E64_MACHINE_MAX_CORES)
    {
        cores = E64_MACHINE_MAX_CORES;
    }

    machine->coreCount = 0;
    for(UInt8 index = 0; index < cores; index++)
    {
        machine->cores[index] = __E64CoreCreateWithID(allocatorRef, (E64MachineRef)machine, index);
        if(machine->cores[index] == NULL)
        {
            return NULL;
        }
        machine->coreCount++;
    }

    machine->interruptController = E64ICCreate(allocatorRef);
    if(machine->interruptController == NULL || !E64ICRegisterOnMMIOBus(machine->interruptController, machine->mmioBus))
    {
        return NULL;
    }
    E64ICSetWakeHandler(machine->interruptController, __E64MachineWakeCore, machine);

    machine->timer = emex64_timer_alloc(machine);
    if(machine->timer == NULL)
    {
        return NULL;
    }

    machine->uart = emex64_uart_alloc(machine);
    if(machine->uart == NULL)
    {
        return NULL;
    }

    machine->emex8042 = emex64_8042_alloc(machine, options.keyboardPeripheralMode == kE64PeripheralMode8042, options.mousePeripheralMode == kE64PeripheralMode8042);
    if(machine->emex8042 == NULL)
    {
        return NULL;
    }

    machine->display = emex64_display_alloc(machine, options.displayOptions.enabled, options.displayOptions.width, options.displayOptions.height);
    if(machine->display == NULL)
    {
        return NULL;
    }

    machine->pcie = emex64_pcie_alloc((E64MachineRef)machine);
    if(machine->pcie == NULL)
    {
        return NULL;
    }

    machine->sata = emex64_sata_alloc(machine->pcie, 1);
    if(machine->sata == NULL)
    {
        return NULL;
    }

    for(UInt8 i = 0; i < options.sataDiskCount && i < E64_MACHINE_MAX_SATA_DISKS; i++)
    {
        if(!emex64_sata_attach_disk(machine->sata, i, options.sataDisks[i].path, options.sataDisks[i].readOnly))
        {
            return NULL;
        }
    }

    machine->usb = emex64_usb_alloc(machine->pcie, 2);
    if(machine->usb == NULL)
    {
        return NULL;
    }

    machine->udc = emex64_udc_alloc((E64MachineRef)machine, EMEX64_UDC_BASE);
    if(machine->udc == NULL)
    {
        return NULL;
    }

    for(UInt8 i = 0; i < options.usbDiskCount && i < E64_MACHINE_MAX_USB_DISKS; i++)
    {
        emex64_usb_device_t *disk = emex64_usb_msc_alloc(options.usbDisks[i].path, options.usbDisks[i].readOnly, i);
        if(disk == NULL)
        {
            return NULL;
        }
        if(!emex64_usb_attach(machine->usb, i, disk))
        {
            disk->ops->free(disk);
            return NULL;
        }
    }

    if(options.displayOptions.enabled)
    {
        machine->gpu = emex64_gpu_alloc(machine->pcie, 3, machine->display);
        if(machine->gpu == NULL)
        {
            return NULL;
        }
    }

    if(options.nvmeDiskCount > 0)
    {
        machine->nvme = emex64_nvme_alloc(machine->pcie, 6);
        if(machine->nvme == NULL)
        {
            return NULL;
        }

        for(UInt8 i = 0; i < options.nvmeDiskCount && i < E64_MACHINE_MAX_NVME_DISKS; i++)
        {
            if(!emex64_nvme_attach_nand(machine->nvme, options.nvmeDisks[i].path, options.nvmeDisks[i].readOnly))
            {
                return NULL;
            }
        }
    }

    if(options.networkOptions.enabled)
    {
        machine->net = emex64_net_alloc(machine->pcie, 4, &options);
        if(machine->net == NULL)
        {
            return NULL;
        }
    }

    if(options.soundOptions.enabled)
    {
        machine->sb16 = emex64_sb16_alloc(machine->pcie, 5, &options);
        if(machine->sb16 == NULL)
        {
            return NULL;
        }
    }

    EFAUTOREL E64MMIORegionRef CPUIDRegion = E64MMIORegionCreate(allocatorRef, EMEX64_CPUID_BASE, EMEX64_CPUID_SIZE, NULL, emex64_cpuid_read, NULL, NULL);
    if(CPUIDRegion == NULL || !E64MMIOBusRegisterRegion(machine->mmioBus, CPUIDRegion))
    {
        return NULL;
    }

    EFAUTOREL E64MMIORegionRef RTCMMIORegion = E64MMIORegionCreate(allocatorRef, EMEX64_RTC_BASE, EMEX64_RTC_SIZE, NULL, emex64_rtc_read, NULL, NULL);
    if(RTCMMIORegion == NULL || !E64MMIOBusRegisterRegion(machine->mmioBus, RTCMMIORegion))
    {
        return NULL;
    }

    machine->nvram = emex64_nvram_alloc(machine->persistentStore);
    if(machine->nvram == NULL)
    {
        return NULL;
    }

    EFAUTOREL E64MMIORegionRef NVRAMRegion = E64MMIORegionCreate(allocatorRef, EMEX64_NVRAM_BASE, EMEX64_NVRAM_SIZE, machine->nvram, emex64_nvram_read, emex64_nvram_write, NULL);
    if(NVRAMRegion == NULL || !E64MMIOBusRegisterRegion(machine->mmioBus, NVRAMRegion))
    {
        return NULL;
    }

    EFAUTOREL E64MMIORegionRef MCRegion = E64MMIORegionCreate(allocatorRef, EMEX64_MC_BASE, EMEX64_MC_SIZE, NULL, emex64_mc_read, emex64_mc_write, NULL);
    if(MCRegion == NULL || !E64MMIOBusRegisterRegion(machine->mmioBus, MCRegion))
    {
        return NULL;
    }

    EFAUTOREL E64MMIORegionRef PlatformRegion = E64MMIORegionCreate(allocatorRef, EMEX64_PLATFORM_BASE, EMEX64_PLATFORM_SIZE, NULL, emex64_platform_read, emex64_platform_write, NULL);
    if(PlatformRegion == NULL || !E64MMIOBusRegisterRegion(machine->mmioBus, PlatformRegion))
    {
        return NULL;
    }

    machine->systemConfiguration = E64SysCfgCreate(allocatorRef, machine->persistentStore);
    EFAUTOREL E64MMIORegionRef systemConfigurationMmioRegion = E64SysCfgCopyMMIORegion(allocatorRef, machine->systemConfiguration);
    if(!E64MMIOBusRegisterRegion(machine->mmioBus, systemConfigurationMmioRegion))
    {
        return NULL;
    }

    machine->llbFlash = E64LLBFCreate(allocatorRef, machine->persistentStore);

    void *sram = E64MemoryMapPhysical(machine->memory, 0x40000, 0x3C0000, true);
    if(sram == NULL || !E64LLBFSetDMARange(machine->llbFlash, sram, 0x40000, 0x3C0000))
    {
        fprintf(stderr, "emex64vm: LLBF SRAM mapping failed\n");
        return NULL;
    }

    EFAUTOREL E64MMIORegionRef llbfMMIORegion = E64LLBFCopyMMIORegion(allocatorRef, machine->llbFlash);
    if(!E64MMIOBusRegisterRegion(machine->mmioBus, llbfMMIORegion))
    {
        return NULL;
    }

    return (E64MachineRef)EFAUTOTRANSFER(machine);
}

void __E64MachineResetHardware(__E64Machine machine)
{
    /* resetting devices */
    emex64_net_reset(machine->net);
    emex64_sb16_reset(machine->sb16);
    emex64_pcie_reset(machine->pcie);
    emex64_timer_reset(machine->timer);
    emex64_uart_reset(machine->uart);
    emex64_8042_reset(machine->emex8042);
    emex64_sata_reset(machine->sata);
    emex64_nvme_reset(machine->nvme);
    emex64_usb_reset(machine->usb);
    emex64_gpu_reset(machine->gpu);
    emex64_udc_reset(machine->udc);

    /* resetting memory */
    __E64MMIOBusReset(machine->mmioBus);
    __E64MemoryReset(machine->memory);

    /* resetting all cores */
    for(UInt8 i = 0; i < machine->coreCount; i++)
    {
        __E64CoreResetForPowerOn((__E64Core)machine->cores[i]);
    }

    if(machine->host.reset != NULL)
    {
        machine->host.reset(machine->host.context);
    }
}

UInt8 E64MachineGetMaxCoreCount(void)
{
    return E64_MACHINE_MAX_CORES;
}

UInt8 E64MachineGetCoreCount(E64MachineRef machineRef)
{
    __E64Machine machine = (__E64Machine)machineRef;
    return machine != NULL ? machine->coreCount : 0;
}

E64CoreRef E64MachineGetCore(E64MachineRef machineRef)
{
    __E64Machine machine = (__E64Machine)machineRef;
    return machine != NULL ? machine->cores[0] : NULL;
}

E64CoreRef E64MachineGetCoreWithIdentifier(E64MachineRef machineRef,
                                           UInt8 identifier)
{
    __E64Machine machine = (__E64Machine)machineRef;
    if(machine == NULL || machine->coreCount <= identifier)
    {
        return NULL;
    }
    return machine->cores[identifier];
}

E64MemoryRef E64MachineGetMemory(E64MachineRef machineRef)
{
    __E64Machine machine = (__E64Machine)machineRef;
    return machine != NULL ? machine->memory : NULL;
}

E64MMIOBusRef E64MachineGetMMIOBus(E64MachineRef machineRef)
{
    __E64Machine machine = (__E64Machine)machineRef;
    return machine != NULL ? machine->mmioBus : NULL;
}

E64ICRef E64MachineGetIC(E64MachineRef machineRef)
{
    __E64Machine machine = (__E64Machine)machineRef;
    return machine != NULL ? machine->interruptController : NULL;
}

E64Exception E64MachineExecute(E64MachineRef machineRef)
{
    EFAUTOREL E64MachineRef retainedMachineRef = EFRetainTry(machineRef);
    if(retainedMachineRef == NULL)
    {
        goto fail;
    }

    __E64Machine machine = (__E64Machine)retainedMachineRef;
    if(machine != NULL && machine->cores[0] != NULL)
    {
        return E64CoreExecute(machine->cores[0]);
    }

fail:
    return kE64ExceptionBadInstruction;
}

void E64MachineTerminate(E64MachineRef machineRef)
{
    __E64Machine machine = (__E64Machine)machineRef;
    if(machine != NULL && machine->cores[0] != NULL)
    {
        E64CoreTerminate(machine->cores[0]);
    }
}

void E64MachineSendUARTInput(E64MachineRef machineRef,
                             const UInt8 *bytes,
                             EFSize length)
{
    __E64Machine machine = (__E64Machine)machineRef;
    if(machine == NULL || machine->uart == NULL)
    {
        return;
    }
    for(EFSize i = 0; i < length; i++)
    {
        emex64_uart_receive(machine->uart, bytes[i]);
    }
}

void E64MachineSendKey(E64MachineRef machineRef,
                       kEmexKeyPhys key,
                       Boolean down)
{
    __E64Machine machine = (__E64Machine)machineRef;
    if(machine == NULL || machine->emex8042 == NULL)
    {
        return;
    }
    if(down)
    {
        emex64_8042_send_keyboard_make(machine->emex8042, key);
    }
    else
    {
        emex64_8042_send_keyboard_break(machine->emex8042, key);
    }
}

void E64MachineSendMouse(E64MachineRef machineRef,
                         SInt32 dx,
                         SInt32 dy,
                         UInt8 buttons)
{
    __E64Machine machine = (__E64Machine)machineRef;
    if(machine == NULL || machine->emex8042 == NULL)
    {
        return;
    }

    dy = -dy;

    UInt8 packets = 0;
    do
    {
        SInt32 px = dx > 127 ? 127 : (dx < -127 ? -127 : dx);
        SInt32 py = dy > 127 ? 127 : (dy < -127 ? -127 : dy);
        UInt8 status = 0x08 | (buttons & 0x07);
        if(px < 0)
        {
            status |= 0x10;
        }
        if(py < 0)
        {
            status |= 0x20;
        }
        emex64_8042_send_mouse(machine->emex8042, status);
        emex64_8042_send_mouse(machine->emex8042, (UInt8)(SInt8)px);
        emex64_8042_send_mouse(machine->emex8042, (UInt8)(SInt8)py);
        dx -= px;
        dy -= py;
    }
    while((dx != 0 || dy != 0) && ++packets < 8);
}

SInt32 E64MachinePlugUSBDisk(E64MachineRef machineRef,
                             const char *path,
                             Boolean readOnly)
{
    __E64Machine machine = (__E64Machine)machineRef;
    if(machine == NULL || machine->usb == NULL || path == NULL)
    {
        return -1;
    }

    static UInt8 serial = E64_MACHINE_MAX_USB_DISKS;
    emex64_usb_device_t *disk = emex64_usb_msc_alloc(path, readOnly, serial++);
    if(disk == NULL)
    {
        return -1;
    }
    SInt32 port = emex64_usb_plug(machine->usb, disk);
    if(port < 0 && disk->ops->free != NULL)
    {
        disk->ops->free(disk);
    }
    return port;
}

Boolean E64MachineUnplugUSBDisk(E64MachineRef machineRef,
                                UInt8 port)
{
    __E64Machine machine = (__E64Machine)machineRef;
    if(machine == NULL || machine->usb == NULL)
    {
        return false;
    }
    return emex64_usb_unplug(machine->usb, port);
}

Boolean E64MachineGetDisplayFrame(E64MachineRef machineRef,
                                  E64DisplayFrame *frame)
{
    __E64Machine machine = (__E64Machine)machineRef;
    if(machine == NULL || machine->gpu == NULL || frame == NULL)
    {
        return false;
    }

    emex64_gpu_frame_t f;
    f.palette_gen = frame->paletteGeneration;
    emex64_gpu_get_frame(machine->gpu, &f);
    frame->active = f.active;
    frame->pixels = f.pixels;
    frame->width = f.width;
    frame->height = f.height;
    frame->stride = f.stride;
    frame->format = f.format;
    frame->dirtyTop = f.dirty_top;
    frame->dirtyBottom = f.dirty_bottom;
    if(f.palette_gen != frame->paletteGeneration)
    {
        memcpy(frame->palette, f.palette, sizeof(frame->palette));
        frame->paletteGeneration = f.palette_gen;
    }

    return true;
}

void E64MachineSendUDCWire(E64MachineRef machineRef,
                           const udc_wire_hdr_t *hdr,
                           const UInt8 *payload)
{
    __E64Machine machine = (__E64Machine)machineRef;
    if(machine == NULL || machine->udc == NULL || hdr == NULL)
    {
        return;
    }
    emex64_udc_receive_wire(machine->udc, hdr, payload);
}
