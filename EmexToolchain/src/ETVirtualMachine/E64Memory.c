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

#include <stdio.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include <assert.h>
#include <EmexFoundation/EmexFoundation.h>
#include <EmexToolchain/Support/diagnostic/log.h>
#include <EmexToolchain/Support/likely.h>
#include <EmexToolchain/ETVirtualMachine/E64Memory.h>
#include <EmexToolchain/ETVirtualMachine/E64Core.h>
#include <EmexToolchain/ETVirtualMachine/E64Machine.h>
#include <EmexToolchain/ETVirtualMachine/E64MMIOBus.h>
#include <EmexToolchain/ETVirtualMachine/device/internal/controller/apic.h>

#define EMEX64_MASK_ROM_SIZE 0x00040000ULL

static inline Boolean emex64_mask_rom_overlaps(UInt64 addr,
                                               UInt64 len)
{
    if(len == 0)
    {
        return false;
    }
    return addr < EMEX64_MASK_ROM_SIZE;
}

static inline Boolean emex64_phys_range_valid(E64Memory memory,
                                              UInt64 addr,
                                              UInt64 len)
{
    UInt64 addr_end = addr + len;
    if(addr > addr_end || memory->memory_size < addr_end)
    {
        return false;
    }
    if(!memory->dram_enabled && addr_end > EMEX64_DRAM_BASE)
    {
        return false;
    }
    return true;
}

static void emex64_ktext_clear(emex64_ktext_store_t *store)
{
    for(UInt64 i = 0; store->index != NULL && i < store->pages; i++)
    {
        free(store->index[i]);
    }
    free(store->index);
    for(UInt32 i = 0; i < EMEX64_KTEXT_SLABS; i++)
    {
        free(store->slab[i]);
        store->slab[i] = NULL;
    }
    store->index = NULL;
    store->pages = 0;
    store->base = 0;
    store->count = 0;
}

static void __E64MemoryDeinit(E64MemoryRef memoryRef)
{
    E64Memory memory = (E64Memory)memoryRef;
    if(memory->memory != MAP_FAILED && memory->memory != NULL)
    {
        munmap(memory->memory, memory->memory_size);
    }
    emex64_ktext_clear(&memory->snoop.text);
    pthread_mutex_destroy(&memory->snoop.text.lock);
    free(memory->snoop.flags);
    free(memory->snoop.gen);
    if(memory->image != NULL)
    {
        EFRelease(memory->image);
    }
}

static EFClassDefinitionV4 E64MemoryClass = {
    .header = {
        .version = 4,
        .typeID = kEFTypeIDNone,
        .name = EFSTR_FILESCOPE("E64Memory"),
    },
    .init = NULL,
    .deinit = __E64MemoryDeinit,
    .equal = NULL,
    .hash = NULL,
    .copyDescription = NULL,
    .copyDebugDescription = NULL,
};

typedef struct emex64_mmu_entry_lookup {
    Boolean fail;
    UInt64 *pte;
} emex64_mmu_entry_lookup_t;

static inline Boolean emex64_traps_enabled(E64CoreRef core)
{
    return (core->cr_state.crstat & E64_CRSTAT_TRAPS) != 0;
}

static inline void emex64_memory_fault(E64CoreRef core,
                                       E64Exception exception,
                                       UInt64 addr,
                                       E64MemoryActionType actionType)
{
    if(core->cr_state.crexc.exception == kE64ExceptionNone)
    {
        core->cr_state.crexc.exception = exception;
    }
    if(!core->trap.fault_valid)
    {
        core->trap.fault_valid = true;
        core->trap.fault_addr = addr;
        core->trap.fault_access = actionType == kE64MemoryActionTypeWrite ? E64_ACCESS_WRITE : actionType == kE64MemoryActionTypeExecute ? E64_ACCESS_EXECUTE : E64_ACCESS_READ;
    }
}

static void E64MemoryRegisterClass(void)
{
    EFClassRegister(&E64MemoryClass);
}

EFTypeID E64MemoryGetTypeID(void)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, E64MemoryRegisterClass);
    return E64MemoryClass.header.typeID;
}

E64MemoryRef E64MemoryCreate(EFAllocatorRef allocatorRef,
                             UInt64 size)
{
    EFAUTOREL E64Memory memory = EFObjectCreate(allocatorRef, E64MemoryGetTypeID(), (EFIndex)sizeof(struct E64Memory));
    if(memory == NULL)
    {
        return NULL;
    }

    UInt64 dram_size = EMEX64_PAGE_ROUND_UP(size);
    if(dram_size < size || dram_size > UINT64_MAX - EMEX64_DRAM_BASE)
    {
        return NULL;
    }

    memory->dram_enabled = false;
    memory->memory_size = EMEX64_DRAM_BASE + dram_size;
    memory->memory = mmap(NULL, memory->memory_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if(memory->memory == MAP_FAILED)
    {
        return NULL;
    }

    pthread_mutex_init(&memory->snoop.text.lock, NULL);
    memory->snoop.chunks = memory->memory_size >> EMEX64_CHUNK_SHIFT;
    memory->snoop.scan_lo = UINT64_MAX;
    memory->snoop.scan_hi = 0;
    memory->snoop.flags = calloc(memory->snoop.chunks, sizeof(UInt8));
    memory->snoop.gen = calloc(memory->snoop.chunks, sizeof(UInt32));
    if(memory->snoop.flags == NULL || memory->snoop.gen == NULL)
    {
        return NULL;
    }

    return (E64MemoryRef)EFAUTOTRANSFER(memory);
}

void E64MemoryLockKTRR(E64MemoryRef memoryRef)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    if(memory == NULL)
    {
        return;
    }

    emex64_ktext_store_t *text = &memory->snoop.text;
    UInt64 pages = (memory->ktrr_size + EMEX64_PAGE_MASK) >> 13;
    if(EMEX64_KTEXT_SHARED && !memory->ktrr_locked && pages != 0 && pages <= 65536 && (memory->ktrr_base & EMEX64_PAGE_MASK) == 0)
    {
        pthread_mutex_lock(&text->lock);
        if(text->index == NULL)
        {
            text->index = calloc(pages, sizeof(UInt32 *));
            if(text->index != NULL)
            {
                text->base = memory->ktrr_base;
                text->count = 0;
                __atomic_store_n(&text->pages, pages, __ATOMIC_RELEASE);
            }
        }
        pthread_mutex_unlock(&text->lock);
    }

    memory->ktrr_locked = true;
    memory->snoop.ktrr_locked = true;
}

Boolean E64MemoryIsKTRRLocked(E64MemoryRef memoryRef)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    if(memory == NULL)
    {
        return false;
    }

    return memory->ktrr_locked;
}

static inline Boolean emex64_ktrr_overlaps(E64Memory memory,
                                           UInt64 addr,
                                           UInt64 len)
{
    if(memory->ktrr_size == 0 || len == 0)
    {
        return false;
    }
    UInt64 end = memory->ktrr_base + memory->ktrr_size;
    return addr < end && addr + len > memory->ktrr_base;
}

UInt64 E64MemoryGetKTRRBase(E64MemoryRef memoryRef)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    if(memory == NULL)
    {
        return 0;
    }

    return memory->ktrr_base;
}

Boolean E64MemorySetKTRRBase(E64MemoryRef memoryRef,
                             UInt64 base)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    if(memory == NULL || memory->ktrr_locked)
    {
        return false;
    }

    memory->ktrr_base = base;
    memory->snoop.ktrr_base = base;
    __atomic_fetch_add(&memory->snoop.map_seq, 1, __ATOMIC_ACQ_REL);
    return true;
}

UInt64 E64MemoryGetKTRRSize(E64MemoryRef memoryRef)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    if(memory == NULL)
    {
        return 0;
    }

    return memory->ktrr_size;
}

Boolean E64MemorySetKTRRSize(E64MemoryRef memoryRef,
                             UInt64 size)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    if(memory == NULL || memory->ktrr_locked)
    {
        return false;
    }

    memory->ktrr_size = size;
    memory->snoop.ktrr_size = size;
    __atomic_fetch_add(&memory->snoop.map_seq, 1, __ATOMIC_ACQ_REL);
    return true;
}

UInt64 E64MemoryGetSize(E64MemoryRef memoryRef)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    if(memory == NULL)
    {
        return 0;
    }

    return memory->memory_size;
}

Boolean E64MemoryAccessIsWithinBounds(E64MemoryRef memoryRef,
                                      UInt64 address,
                                      UInt64 size)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    if(memory == NULL)
    {
        return false;
    }

    return emex64_phys_range_valid(memory, address, size);
}

static inline emex64_mmu_entry_lookup_t emex64_mmu_lookup_pte(E64Memory memory,
                                                              E64CoreRef core,
                                                              UInt64 pt_addr,
                                                              UInt16 idx,
                                                              UInt8 what,
                                                              UInt32 *gen)
{
    /*
     * bounds check pt_addr and check if it
     * can be even a table.
     */
    pt_addr = EMEX64_PAGE_ROUND_DOWN(pt_addr);
    if(unlikely(!emex64_phys_range_valid(memory, pt_addr, EMEX64_PAGE_SIZE) ||
                !EMEX64_IN_PHYS_MEMORY(pt_addr, EMEX64_PAGE_SIZE, memory->memory, memory->memory_size)))
    {
        return (emex64_mmu_entry_lookup_t){ .fail = true, .pte = NULL };
    }

    /* now access the table and check its entry too */
    UInt64 *pt = (UInt64*)&memory->memory[pt_addr];
    UInt64 *pte = &pt[idx];

    UInt64 entry_pa = pt_addr + (UInt64)idx * sizeof(UInt64);
    emex64_snoop_mark(&memory->snoop, entry_pa, what);
    if(gen != NULL)
    {
        *gen = __atomic_load_n(&memory->snoop.gen[entry_pa >> EMEX64_CHUNK_SHIFT], __ATOMIC_ACQUIRE);
    }

    if(unlikely(!((*pte & EMEX64_MEMORY_MMU_MASK_FLAGS) & kE64MMUPTPresent)))
    {
        return (emex64_mmu_entry_lookup_t){ .fail = true, .pte = NULL };
    }

    return (emex64_mmu_entry_lookup_t){ .fail = false, .pte = pte };
}

static inline Boolean emex64_mmu_access_ptd(E64Memory memory,
                                            E64CoreRef core,
                                            UInt64 pt_addr,
                                            UInt16 pxd_idx,
                                            UInt64 *oaddr,
                                            UInt64 **pte_out,
                                            UInt32 *gen_out)
{
    emex64_mmu_entry_lookup_t lookup = emex64_mmu_lookup_pte(memory, core, pt_addr, pxd_idx, EMEX64_CHUNK_PAGE_TABLE, gen_out);
    if(unlikely(lookup.fail))
    {
        return false;
    }
    *pte_out = lookup.pte;

    UInt64 pfn = (*(lookup.pte) & EMEX64_MEMORY_MMU_MASK_PFN) >> 8;
    UInt64 physaddr = EMEX64_PAGE_ROUND_DOWN(pfn << 13);
    if(unlikely(!emex64_phys_range_valid(memory, physaddr, EMEX64_PAGE_SIZE) || !EMEX64_IN_PHYS_MEMORY(physaddr, EMEX64_PAGE_SIZE, memory->memory, memory->memory_size)))
    {
        return false;
    }

    *oaddr = physaddr;

    return true;
}

static inline Boolean emex64_mmu_access_pte(E64Memory memory,
                                            E64CoreRef core,
                                            UInt64 pt_addr,
                                            UInt16 pxd_idx,
                                            E64MemoryActionType actionType,
                                            UInt64 *oaddr,
                                            UInt64 **pte_out,
                                            UInt32 *gen_out,
                                            Boolean *mmio_access)
{
    emex64_mmu_entry_lookup_t lookup = emex64_mmu_lookup_pte(memory, core, pt_addr, pxd_idx, EMEX64_CHUNK_PTE, gen_out);
    if(unlikely(lookup.fail))
    {
        return false;
    }
    *pte_out = lookup.pte;

    UInt8 checkflg = actionType;

    /*
     * if CREL is user then we need to add user
     * check too, otherwise the user program will
     * be able to access kernel memory.
     */
    if(core->cr_state.crel.level < kE64ElevationLevelKernel)
    {
        checkflg |= kE64MMUPTUser;
    }

    /* initial flag check */
    UInt64 mmu_flags = (*(lookup.pte) & EMEX64_MEMORY_MMU_MASK_FLAGS);
    if(unlikely((mmu_flags & checkflg) != checkflg))
    {
        return false;
    }

    UInt64 pfn = (*(lookup.pte) & EMEX64_MEMORY_MMU_MASK_PFN) >> 8;
    UInt64 physaddr = EMEX64_PAGE_ROUND_DOWN(pfn << 13);
    if(mmu_flags & kE64MMUPTMMIO)
    {
        if(unlikely(physaddr >> 53) || unlikely(actionType == kE64MemoryActionTypeExecute))
        {
            return false;
        }

        if(mmio_access != NULL)
        {
            *mmio_access = (mmu_flags & kE64MMUPTMMIO);
        }
    }
    else if(unlikely(!emex64_phys_range_valid(memory, physaddr, EMEX64_PAGE_SIZE) ||
                     !EMEX64_IN_PHYS_MEMORY(physaddr, EMEX64_PAGE_SIZE, memory->memory, memory->memory_size)))
    {
        return false;
    }

    switch(actionType)
    {
        case kE64MemoryActionTypeWrite:
            mmu_flags |= kE64MMUPTDirty;
            /* fallthrough */
        case kE64MemoryActionTypeRead:
        case kE64MemoryActionTypeExecute:
            mmu_flags |= kE64MMUPTAccessed;
            UInt64 entry_addr = pt_addr + (UInt64)pxd_idx * sizeof(UInt64);
            if(likely(!emex64_mask_rom_overlaps(entry_addr, sizeof(UInt64)) && !emex64_ktrr_overlaps(memory, entry_addr, sizeof(UInt64))))
            {
                *(lookup.pte) = (*(lookup.pte) & ~EMEX64_MEMORY_MMU_MASK_FLAGS) | mmu_flags;
            }
    }

    *oaddr = physaddr;

    return true;
}

static inline Boolean emex64_mmu_translate(E64Memory memory,
                                           E64CoreRef core,
                                           UInt64 vaddr,
                                           E64MemoryActionType actionType,
                                           UInt64 *paddr)
{
    emex64_tlb_entry_t *hit = emex64_tlb_lookup(&core->tlb, &memory->snoop, vaddr);
    if(likely(hit != NULL))
    {
        UInt8 checkflg = actionType;
        if(core->cr_state.crel.level < kE64ElevationLevelKernel)
        {
            checkflg |= kE64MMUPTUser;
        }
        if(likely((hit->flags & checkflg) == checkflg &&
                  (actionType != kE64MemoryActionTypeWrite || (hit->flags & kE64MMUPTDirty))))
        {
            *paddr = hit->ppage + (vaddr & 0x1FFF);
            return true;
        }
    }

    /*
     * getting page global directory from physical frame number
     * stored in the 5th level (yk the control register x3).
     */
    UInt64 pgd_addr = core->cr_state.crptb.pgd_addr;
    UInt64 epoch = __atomic_load_n(&memory->snoop.tlb_epoch, __ATOMIC_ACQUIRE);

    /* still unknown page directory addresses */
    UInt64 pud_addr, pmd_addr, pte_addr, phys_page_base_addr;
    UInt64 *used[4];
    UInt32 pte_gen = 0;
    Boolean mmio_access = false;

    /* now access each table */
    if(!emex64_mmu_access_ptd(memory, core, pgd_addr, ((vaddr >> 43) & 0x3FF), &pud_addr, &used[0], NULL) ||
       !emex64_mmu_access_ptd(memory, core, pud_addr, ((vaddr >> 33) & 0x3FF), &pmd_addr, &used[1], NULL) ||
       !emex64_mmu_access_ptd(memory, core, pmd_addr, ((vaddr >> 23) & 0x3FF), &pte_addr, &used[2], NULL) ||
       !emex64_mmu_access_pte(memory, core, pte_addr, ((vaddr >> 13) & 0x3FF), actionType, &phys_page_base_addr, &used[3], &pte_gen, &mmio_access))
    {
        return false;
    }

    /*
     * a device's page is in MMIO: the TLB keeps that address too, as
     * a hit gives back what it keeps (without it, every access after
     * the first to a device page would go to RAM)
     */
    if(mmio_access)
    {
        phys_page_base_addr += EMEX64_MMIO_BASE;
    }
    *paddr = phys_page_base_addr + (vaddr & 0x1FFF); /* 13bit offset (addressing within a page) */

    UInt64 vpn = vaddr >> 13;
    emex64_tlb_entry_t *e = emex64_tlb_slot(&core->tlb, vpn, core->tlb.asid);
    e->vpn = vpn;
    e->ppage = phys_page_base_addr;
    e->epoch = epoch;
    e->pte_chunk = (UInt64)((UInt8 *)used[3] - memory->memory) >> EMEX64_CHUNK_SHIFT;
    e->pte_gen = pte_gen;
    e->asid = core->tlb.asid;
    e->flags = (UInt8)(*used[3] & EMEX64_MEMORY_MMU_MASK_FLAGS);
    e->valid = true;

    return true;
}

struct emex64_snoop *E64MemoryGetSnoop(E64MemoryRef memoryRef)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    return memory != NULL ? &memory->snoop : NULL;
}

UInt8 *E64MemoryGetRAM(E64MemoryRef memoryRef)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    return memory != NULL ? memory->memory : NULL;
}

EF_HIDDEN Boolean __E64MemoryCoreTranslate(E64MemoryRef memoryRef,
                                           E64CoreRef core,
                                           UInt64 vaddr,
                                           E64MemoryActionType actionType,
                                           UInt64 *paddr)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    if(memory == NULL || (vaddr >> 53))
    {
        return false;
    }
    if(!core->cr_state.crptb.enabled || core->in_interrupt)
    {
        *paddr = vaddr;
        return emex64_phys_range_valid(memory, vaddr, 1);
    }
    return emex64_mmu_translate(memory, core, vaddr, actionType, paddr);
}

void *E64MemoryMapPhysical(E64MemoryRef memoryRef,
                           UInt64 paddr,
                           UInt64 len,
                           Boolean forWrite)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    if(memory == NULL || len == 0)
    {
        return NULL;
    }

    if(paddr >= memory->memory_size || len > memory->memory_size - paddr)
    {
        return NULL;
    }

    if(forWrite && (emex64_mask_rom_overlaps(paddr, len) || emex64_ktrr_overlaps(memory, paddr, len)))
    {
        return NULL;
    }

    if(!emex64_phys_range_valid(memory, paddr, len))
    {
        return NULL;
    }

    if(forWrite)
    {
        emex64_snoop_write(&memory->snoop, paddr, len);
    }

    return memory->memory + paddr;
}

Boolean E64MemoryLoadMaskROMImage(E64MemoryRef memoryRef,
                                  EFFileRef fileRef)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    if(memory == NULL)
    {
        return false;
    }

    EFAUTOREL EFFileHandleRef fileHandle = EFFileCopyFileHandle(EFGetAllocator(memoryRef), fileRef);
    if(fileHandle == NULL)
    {
        diag_fatal(NULL, "failed to dup file descriptor from file\n");
        return false;
    }

    EFIndex imageLength = EFFileHandleGetLength(fileHandle);
    if(imageLength < 0 || (UInt64)imageLength > memory->memory_size || (UInt64)imageLength > EMEX64_MASK_ROM_SIZE)
    {
        diag_error(NULL, "firmware image is too large");
        return false;
    }

    /*
     * overmap the memory with the file in a dirty way tehe ^^
     * meaning that when ever the vm writes to this memory
     * it will become writable as the OS then copies the memory
     * to a writable page, this is much faster than copying it
     * our selves.
     */
    SInt32 fileDescriptor = EFFileHandleGetFileDescriptor(fileHandle);
    EFAUTOREL EFMappingRef mapping = EFMappingCreate(EFGetAllocator(memoryRef), memory->memory, (EFSize)imageLength, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED, fileDescriptor, 0);
    if(mapping == NULL)
    {
        diag_error(NULL, "mapping firmware image failed");
        return false;
    }
    EFMappingDisableUnmap(mapping);

    if(memory->image != fileRef)
    {
        if(memory->image != NULL)
        {
            EFRelease(memory->image);
        }
        memory->image = (EFFileRef)EFRetain(fileRef);
    }
    return true;
}

EF_HIDDEN void __E64MemoryReset(E64MemoryRef memoryRef)
{
    E64Memory memory = (E64Memory)memoryRef;
    if(memory == NULL)
    {
        return;
    }

    memory->dram_enabled = false;
    memory->dram_locked = false;
    memory->dram_ctrl = 0;
    memory->dram_status = 0;
    memory->dram_timing = 0;
    memory->dram_pattern = 0;
    memory->dram_eye = 0;

    if(mmap(memory->memory, memory->memory_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED)
    {
        memset(memory->memory, 0, memory->memory_size);
    }
    if(memory->image != NULL)
    {
        E64MemoryLoadMaskROMImage(memoryRef, memory->image);
    }

    memory->ktrr_base = 0;
    memory->ktrr_size = 0;
    memory->ktrr_locked = false;
    memory->snoop.ktrr_base = 0;
    memory->snoop.ktrr_size = 0;
    memory->snoop.ktrr_locked = false;
    emex64_ktext_clear(&memory->snoop.text);

    memset(memory->snoop.flags, 0, memory->snoop.chunks);
    for(UInt64 c = 0; c < memory->snoop.chunks; c++)
    {
        memory->snoop.gen[c]++;
    }
    memory->snoop.tlb_epoch++;
    memory->snoop.code_seq++;
    memory->snoop.map_seq++;
    memory->snoop.ktext_seq++;
    memory->snoop.scan_lo = UINT64_MAX;
    memory->snoop.scan_hi = 0;
}

Boolean E64MemoryAction(E64MemoryRef memoryRef,
                        UInt64 addr, EFSize size,
                        UInt64 *value,
                        E64MemoryActionType actionType)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    if(memory == NULL)
    {
        return false;
    }

    if(addr >> 53)
    {
        return false;
    }

    if(unlikely(!E64MemoryAccessIsWithinBounds(memoryRef, addr, size)))
    {
        return false;
    }

    UInt8 *mem_ptr = memory->memory + addr;

    switch(actionType)
    {
        case kE64MemoryActionTypeExecute:
        case kE64MemoryActionTypeRead:
            switch(size)
            {
                case 1:
                    *value = *(UInt8 *)mem_ptr;
                    break;
                case 2:
                {
                    UInt16 tmp;
                    memcpy(&tmp, mem_ptr, 2);
                    *value = TO_HOST16(tmp);
                    break;
                }
                case 4:
                {
                    UInt32 tmp;
                    memcpy(&tmp, mem_ptr, 4);
                    *value = TO_HOST32(tmp);
                    break;
                }
                case 8:
                {
                    UInt64 tmp;
                    memcpy(&tmp, mem_ptr, 8);
                    *value = TO_HOST64(tmp);
                    break;
                }
                default:
                    return false;
            }
            return true;
        case kE64MemoryActionTypeWrite:
            if(unlikely(emex64_mask_rom_overlaps(addr, size) || emex64_ktrr_overlaps(memory, addr, size)))
            {
                return false;
            }
            switch(size)
            {
                case 1:
                    *(UInt8 *)mem_ptr = (UInt8)*value;
                    break;
                case 2:
                {
                    UInt16 tmp = (UInt16)*value;
                    tmp = TO_HOST16(tmp);
                    memcpy(mem_ptr, &tmp, 2);
                    break;
                }
                case 4:
                {
                    UInt32 tmp = (UInt32)*value;
                    tmp = TO_HOST32(tmp);
                    memcpy(mem_ptr, &tmp, 4);
                    break;
                }
                case 8:
                {
                    UInt64 tmp = (UInt64)*value;
                    tmp = TO_HOST64(tmp);
                    memcpy(mem_ptr, &tmp, 8);
                    break;
                }
                default:
                    return false;
            }
            emex64_snoop_write(&memory->snoop, addr, size);
            return true;
        default:
            return false;
    }
}

EF_HIDDEN void __E64MemoryCoreAction(E64MemoryRef memoryRef,
                                     E64CoreRef core,
                                     UInt64 addr,
                                     EFSize size,
                                     UInt64 *value,
                                     E64MemoryActionType actionType)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    if(memory == NULL || unlikely(emex64_instruction_faulted(core)))
    {
        return;
    }

    /*
     * find out if paging is enabled, if not write vaddr to paddr,
     * because that means paddr is vaddr because virtual addressing
     * is already off.
     *
     * we read it as if it was a 5th level entry, but its just a
     * control register.. for simplicity we do that hahaha.
     */
    UInt64 vaddr = addr;
    if(core->cr_state.crptb.enabled && !core->in_interrupt)
    {
        if(!emex64_mmu_translate(memory, core, addr, actionType, &addr))
        {
            emex64_memory_fault(core, kE64ExceptionPageFault, vaddr, actionType);
            return;
        }
    }
    else
    {
        goto rw_fastpath;
    }

    UInt64 page_end = (vaddr & ~EMEX64_PAGE_MASK) + EMEX64_PAGE_SIZE;
    EFSize lo_size = (EFSize)(page_end - vaddr);

    if(lo_size < size)
    {
        addr = vaddr;
        EFSize hi_size = size - lo_size;
        UInt64 hi_shift = lo_size * 8;
        UInt64 lo_val, hi_val, lo_mask;

        switch(actionType)
        {
            case kE64MemoryActionTypeExecute:
            case kE64MemoryActionTypeRead:
                lo_val = 0;
                hi_val = 0;
                __E64MemoryCoreAction(memoryRef, core, addr, lo_size, &lo_val, actionType);
                __E64MemoryCoreAction(memoryRef, core, page_end, hi_size, &hi_val, actionType);
                if(unlikely(emex64_instruction_faulted(core) && emex64_traps_enabled(core)))
                {
                    return;
                }
                *value = lo_val | (hi_val << hi_shift);
                return;
            case kE64MemoryActionTypeWrite:
                lo_mask = (lo_size == 8) ? ~0ULL : (1ULL << hi_shift) - 1;
                lo_val = *value & lo_mask;
                hi_val = *value >> hi_shift;
                __E64MemoryCoreAction(memoryRef, core, addr, lo_size, &lo_val, actionType);
                __E64MemoryCoreAction(memoryRef, core, page_end, hi_size, &hi_val, actionType);
                return;
        }
        return;
    }
    else
rw_fastpath:
    {
        /*
         * MMIO starts at 0x0020000000000000 while the physical
         * maximum memory size is 0x001FFFFFFFFFFFFF, that is so
         * MMIO doesnt sit in middle of the memory, which is better
         * for page memory management on the OS side and faster cuz
         * we don't have to look it up in MMIO on every memory
         * access.
         */
        if(addr >> 53)
        {
            if(unlikely(addr >> 54))
            {
                emex64_memory_fault(core, kE64ExceptionBadAccess, addr, actionType);
                return;
            }

            /*
             * MMIO shall never be accessed when
             * the access is not aligned to a quad word boundary, as
             * the decoder later in actual emex64 hardware would explode
             * in size otherwise. MMIO busses are complex!
             */
            if(unlikely(!EMEX64_IS_ALIGNED_64(addr) || size != 8))
            {
                emex64_memory_fault(core, kE64ExceptionBadAccess, addr, actionType);
                return;
            }

            if(addr >= EMEX64_APIC_BASE && addr < EMEX64_APIC_BASE + EMEX64_APIC_SIZE)
            {
                switch(actionType)
                {
                    case kE64MemoryActionTypeRead:
                        *value = emex64_lapic_read(core, addr - EMEX64_APIC_BASE);
                        return;
                    case kE64MemoryActionTypeWrite:
                        emex64_lapic_write(core, addr - EMEX64_APIC_BASE, *value);
                        return;
                    default:
                        emex64_memory_fault(core, kE64ExceptionBadAccess, addr, actionType);
                        return;
                }
            }

            __E64Machine machine = (__E64Machine)core->machine;
            if(addr == EMEX64_TIMER_BASE + TIMER_REG_COUNT && actionType == kE64MemoryActionTypeRead &&
               likely(machine->timer != NULL) && likely(emex64_timer_read_count(machine->timer, value)))
            {
                return;
            }

            pthread_mutex_lock(&machine->mmioLock);
            E64MMIORegionRef mmio_region = E64MMIOBusGetRegionForAddress(machine->mmioBus, addr);
            void *device = E64MMIORegionGetDevice(mmio_region);
            if(likely(mmio_region != NULL))
            {
                UInt64 offset = addr - E64MMIORegionGetBaseAddress(mmio_region);
                switch(actionType)
                {
                    case kE64MemoryActionTypeRead:
                        E64MMIOReadFn read = E64MMIORegionGetReadFunction(mmio_region);
                        *value = read(core, device, offset, size);
                        break;
                    case kE64MemoryActionTypeWrite:
                        E64MMIOWriteFn write = E64MMIORegionGetWriteFunction(mmio_region);
                        if(write != NULL)
                        {
                            write(core, device, offset, *value, size);
                        }
                        break;
                    default:
                        emex64_memory_fault(core, kE64ExceptionBadAccess, addr, actionType);
                        break;
                }
                pthread_mutex_unlock(&machine->mmioLock);
                return;
            }
            pthread_mutex_unlock(&machine->mmioLock);

            emex64_memory_fault(core, kE64ExceptionBadAccess, addr, actionType);
            return;
        }

        if(unlikely(!E64MemoryAccessIsWithinBounds(memoryRef, addr, size)))
        {
            emex64_memory_fault(core, kE64ExceptionBadAccess, addr, actionType);
            return;
        }

        UInt8 *mem_ptr = memory->memory + addr;
        switch(actionType)
        {
            case kE64MemoryActionTypeExecute:
            case kE64MemoryActionTypeRead:
                switch(size)
                {
                    case 1:
                        *value = *(UInt8 *)mem_ptr;
                        break;
                    case 2:
                    {
                        UInt16 tmp;
                        memcpy(&tmp, mem_ptr, 2);
                        *value = TO_HOST16(tmp);
                        break;
                    }
                    case 4:
                    {
                        UInt32 tmp;
                        memcpy(&tmp, mem_ptr, 4);
                        *value = TO_HOST32(tmp);
                        break;
                    }
                    case 8:
                    {
                        UInt64 tmp;
                        memcpy(&tmp, mem_ptr, 8);
                        *value = TO_HOST64(tmp);
                        break;
                    }
                    default:
                    {
                        UInt64 tmp = 0;
                        for(EFSize i = 0; i < size; i++)
                        {
                            tmp |= (UInt64)mem_ptr[i] << (i * 8);
                        }
                        *value = tmp;
                        break;
                    }
                }
                return;
            case kE64MemoryActionTypeWrite:
                if(unlikely(emex64_mask_rom_overlaps(addr, size)))
                {
                    emex64_memory_fault(core, kE64ExceptionBadAccess, addr, actionType);
                    return;
                }
                if(unlikely(emex64_ktrr_overlaps(memory, addr, size)))
                {
                    emex64_memory_fault(core, kE64ExceptionKTRRViolation, addr, actionType);
                    return;
                }
                switch(size)
                {
                    case 1:
                        *(UInt8 *)mem_ptr = (UInt8)*value;
                        break;
                    case 2:
                    {
                        UInt16 tmp = (UInt16)*value;
                        tmp = TO_HOST16(tmp);
                        memcpy(mem_ptr, &tmp, 2);
                        break;
                    }
                    case 4:
                    {
                        UInt32 tmp = (UInt32)*value;
                        tmp = TO_HOST32(tmp);
                        memcpy(mem_ptr, &tmp, 4);
                        break;
                    }
                    case 8:
                    {
                        UInt64 tmp = (UInt64)*value;
                        tmp = TO_HOST64(tmp);
                        memcpy(mem_ptr, &tmp, 8);
                        break;
                    }
                    default:
                    {
                        UInt64 tmp = *value;
                        for(EFSize i = 0; i < size; i++)
                        {
                            mem_ptr[i] = (UInt8)(tmp >> (i * 8));
                        }
                        break;
                    }
                }
                emex64_snoop_write(&memory->snoop, addr, size);
                return;
        }
    }
}

EF_HIDDEN Boolean __E64MemoryCoreCopyIn(E64MemoryRef memoryRef,
                                        E64CoreRef core,
                                        UInt8 *dst,
                                        UInt64 addr,
                                        EFSize len,
                                        E64MemoryActionType actionType)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    if(memory == NULL)
    {
        return false;
    }

    /* do not allow other actions than rx */
    assert(actionType != kE64MemoryActionTypeWrite);

    if(unlikely(emex64_instruction_faulted(core)))
    {
        return false;
    }

    /* there will never be a buffer copy out on the MMIO regions */
    if(unlikely((addr >> 53) || ((addr + len - 1) >> 53)))
    {
        emex64_memory_fault(core, kE64ExceptionBadAccess, addr, actionType);
        return false;
    }

    Boolean paging = core->cr_state.crptb.enabled && !core->in_interrupt;

    /* walking the MMU once per page */
    while(len > 0)
    {
        UInt64 paddr = addr;
        EFSize chunk = len;

        if(paging)
        {
            if(unlikely(!emex64_mmu_translate(memory, core, addr, actionType, &paddr)))
            {
                emex64_memory_fault(core, kE64ExceptionPageFault, addr, actionType);
                return false;
            }

            EFSize page_left = (EFSize)(EMEX64_PAGE_SIZE - (addr & EMEX64_PAGE_MASK));
            if(chunk > page_left)
            {
                chunk = page_left;
            }
        }

        if(unlikely(!E64MemoryAccessIsWithinBounds(memoryRef, paddr, chunk)))
        {
            emex64_memory_fault(core, kE64ExceptionBadAccess, addr, actionType);
            return false;
        }

        /* a locked KTRR region is the only code kernel may execute */
        if(actionType == kE64MemoryActionTypeExecute && memory->ktrr_locked &&
           core->cr_state.crel.level >= kE64ElevationLevelKernel &&
           (paddr < memory->ktrr_base || paddr + chunk > memory->ktrr_base + memory->ktrr_size))
        {
            emex64_memory_fault(core, kE64ExceptionKTRRViolation, addr, actionType);
            return false;
        }

        memcpy(dst, &memory->memory[paddr], chunk);

        dst += chunk;
        addr += chunk;
        len -= chunk;
    }

    return true;
}

EF_HIDDEN Boolean __E64MemoryCoreCopyOut(E64MemoryRef memoryRef,
                                         E64CoreRef core,
                                         UInt64 addr,
                                         const UInt8 *src,
                                         EFSize len)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    if(memory == NULL || len < 0)
    {
        return false;
    }
    if(len == 0)
    {
        return true;
    }

    if(unlikely(emex64_instruction_faulted(core)))
    {
        return false;
    }

    UInt64 last = addr + (UInt64)len - 1;
    if(unlikely(last < addr || (last >> 53)))
    {
        emex64_memory_fault(core, kE64ExceptionBadAccess, addr, kE64MemoryActionTypeWrite);
        return false;
    }

    Boolean paging = core->cr_state.crptb.enabled && !core->in_interrupt;

    while(len > 0)
    {
        UInt64 paddr = addr;
        EFSize chunk = len;

        if(paging)
        {
            if(unlikely(!emex64_mmu_translate(memory, core, addr, kE64MemoryActionTypeWrite, &paddr)))
            {
                emex64_memory_fault(core, kE64ExceptionPageFault, addr, kE64MemoryActionTypeWrite);
                return false;
            }

            EFSize page_left = (EFSize)(EMEX64_PAGE_SIZE - (addr & EMEX64_PAGE_MASK));
            if(chunk > page_left)
            {
                chunk = page_left;
            }
        }

        if(unlikely(!E64MemoryAccessIsWithinBounds(memoryRef, paddr, chunk)) ||
           unlikely(emex64_mask_rom_overlaps(paddr, chunk)))
        {
            emex64_memory_fault(core, kE64ExceptionBadAccess, addr, kE64MemoryActionTypeWrite);
            return false;
        }

        if(unlikely(emex64_ktrr_overlaps(memory, paddr, chunk)))
        {
            emex64_memory_fault(core, kE64ExceptionKTRRViolation, addr, kE64MemoryActionTypeWrite);
            return false;
        }

        memcpy(&memory->memory[paddr], src, chunk);
        emex64_snoop_write(&memory->snoop, paddr, chunk);

        src += chunk;
        addr += chunk;
        len -= chunk;
    }

    return true;
}

EF_HIDDEN Boolean __E64MemoryCoreProbe(E64MemoryRef memoryRef,
                                       E64CoreRef core,
                                       UInt64 addr,
                                       UInt64 len,
                                       E64MemoryActionType actionType)
{
    E64Memory memory = (E64Memory)memoryRef;
    if(memory == NULL || core == NULL || len == 0 || !core->cr_state.crptb.enabled || core->in_interrupt)
    {
        return true;
    }

    /* ranges that are no memory are told so by the access it self */
    UInt64 last = addr + len - 1;
    if(last < addr || (last >> 53))
    {
        return true;
    }

    UInt64 at = addr;
    for(;;)
    {
        UInt64 paddr;
        if(!emex64_mmu_translate(memory, core, at, actionType, &paddr))
        {
            emex64_memory_fault(core, kE64ExceptionPageFault, at, actionType);
            return false;
        }
        if((at | EMEX64_PAGE_MASK) >= last)
        {
            return true;
        }
        at = (at | EMEX64_PAGE_MASK) + 1;
    }
}

EF_HIDDEN Boolean __E64MemoryCoreWatchPage(E64MemoryRef memoryRef,
                                           E64CoreRef core,
                                           UInt64 vaddr,
                                           UInt64 *pte,
                                           UInt64 *root)
{
    static const UInt8 shift[4] = { 43, 33, 23, 13 };
    E64Memory memory = (E64Memory)memoryRef;
    if(memory == NULL || core == NULL || (vaddr >> 53))
    {
        return false;
    }

    UInt64 table = core->cr_state.crptb.pgd_addr;
    UInt64 entry = 0;
    for(int level = 0; level < 4; level++)
    {
        table = EMEX64_PAGE_ROUND_DOWN(table);
        if(!emex64_phys_range_valid(memory, table, EMEX64_PAGE_SIZE) ||
           !EMEX64_IN_PHYS_MEMORY(table, EMEX64_PAGE_SIZE, memory->memory, memory->memory_size))
        {
            return false;
        }

        UInt64 entry_pa = table + ((vaddr >> shift[level]) & 0x3FF) * sizeof(UInt64);
        emex64_snoop_mark(&memory->snoop, entry_pa, EMEX64_CHUNK_KTEXT);
        entry = ((UInt64 *)(memory->memory + table))[(vaddr >> shift[level]) & 0x3FF];
        if(level == 0 && root != NULL)
        {
            *root = entry & (EMEX64_MEMORY_MMU_MASK_PFN | kE64MMUPTPresent);
        }
        if(!(entry & kE64MMUPTPresent))
        {
            return false;
        }
        table = ((entry & EMEX64_MEMORY_MMU_MASK_PFN) >> 8) << 13;
    }

    *pte = entry;
    return true;
}

EF_HIDDEN void *__E64MemoryCoreMap(E64MemoryRef memoryRef,
                                   E64CoreRef core,
                                   UInt64 addr,
                                   EFSize size,
                                   E64MemoryActionType actionType)
{
    E64Memory memory = (E64Memory)memoryRef;
    if(memory == NULL || core == NULL || size == 0)
    {
        return NULL;
    }

    UInt64 last_addr = addr + (UInt64)size - 1;
    if(last_addr < addr)
    {
        return NULL;
    }

    if((addr >> 53) || (last_addr >> 53))
    {
        return NULL;
    }

    /* paging disabled */
    if(!core->cr_state.crptb.enabled || core->in_interrupt)
    {
        if(!E64MemoryAccessIsWithinBounds(memoryRef, addr, size))
        {
            return NULL;
        }

        if(actionType == kE64MemoryActionTypeWrite)
        {
            if(emex64_mask_rom_overlaps(addr, size) || emex64_ktrr_overlaps(memory, addr, size))
            {
                return NULL;
            }
            emex64_snoop_write(&memory->snoop, addr, size);
        }

        return memory->memory + addr;
    }

    /* paging enabled */
    UInt64 vaddr = addr;
    UInt64 remaining = size;
    UInt64 consumed = 0;

    UInt64 first_paddr = 0;

    while(remaining > 0)
    {
        UInt64 paddr;
        if(!emex64_mmu_translate(memory, core, vaddr, actionType, &paddr))
        {
            return NULL;
        }

        UInt64 page_left = EMEX64_PAGE_SIZE - (vaddr & EMEX64_PAGE_MASK);
        UInt64 chunk = remaining;
        if(chunk > page_left)
        {
            chunk = page_left;
        }

        if(!E64MemoryAccessIsWithinBounds(memoryRef, paddr, chunk))
        {
            return NULL;
        }

        if(actionType == kE64MemoryActionTypeWrite)
        {
            if(emex64_mask_rom_overlaps(paddr, chunk) || emex64_ktrr_overlaps(memory, paddr, chunk))
            {
                return NULL;
            }
            emex64_snoop_write(&memory->snoop, paddr, chunk);
        }

        if(consumed == 0)
        {
            first_paddr = paddr;
        }
        else
        {
            UInt64 expected_paddr = first_paddr + consumed;
            if(paddr != expected_paddr)
            {
                return NULL;
            }
        }

        vaddr += chunk;
        consumed += chunk;
        remaining -= chunk;
    }

    return memory->memory + first_paddr;
}

void E64MemorySetDRAMEnabled(E64MemoryRef memoryRef,
                             Boolean enabled)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    if(memory == NULL)
    {
        return;
    }
    memory->dram_enabled = enabled;
    __atomic_fetch_add(&memory->snoop.tlb_epoch, 1, __ATOMIC_ACQ_REL);
    __atomic_fetch_add(&memory->snoop.map_seq, 1, __ATOMIC_ACQ_REL);
}

Boolean E64MemoryIsDRAMEnabled(E64MemoryRef memoryRef)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    return memory != NULL ? memory->dram_enabled : false;
}

UInt64 E64MemoryGetDRAMSize(E64MemoryRef memoryRef)
{
    E64Memory memory = (E64MemoryRef)memoryRef;
    if(memory == NULL || memory->memory_size <= EMEX64_DRAM_BASE)
    {
        return 0;
    }
    return memory->memory_size - EMEX64_DRAM_BASE;
}
