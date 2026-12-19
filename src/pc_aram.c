/* pc_aram.c - GC's 16MB auxiliary RAM, replaced with a malloc'd buffer */
#include "pc_platform.h"

static u8* aram_base = NULL;
static u32 aram_alloc_ptr = 0;

/* Which 64 KB pieces of ARAM the game has written: developer builds log it (platform/3ds/game/memlog_3ds.c). */
#define ARAM_CHUNK_SHIFT 16
static u8 aram_written[PC_ARAM_SIZE >> ARAM_CHUNK_SHIFT];

u32 ARInit(u32* stack_idx_addr, u32 length) {
    (void)stack_idx_addr; (void)length;
    if (!aram_base) {
        aram_base = (u8*)malloc(PC_ARAM_SIZE);
        if (aram_base) {
            memset(aram_base, 0, PC_ARAM_SIZE);
        }
        aram_alloc_ptr = 0;
    }
    return 0; /* offset-based, base is always 0 */
}

u8* pc_aram_get_base(void) { return aram_base; }

/* Bytes of ARAM, in 64 KB pieces, that the game has written so far. */
u32 pc_aram_written_bytes(void) {
    u32 chunks = 0;
    for (u32 c = 0; c < (u32)sizeof(aram_written); c++) {
        chunks += aram_written[c];
    }
    return chunks << ARAM_CHUNK_SHIFT;
}

/* How far ARAlloc has handed out ARAM (it never takes any back). */
u32 pc_aram_alloc_cursor(void) { return aram_alloc_ptr; }

u32 ARGetBaseAddress(void) { return 0; }
u32 ARGetSize(void) { return PC_ARAM_SIZE; }

u32 ARAlloc(u32 size) {
    u32 aligned_size = (size + 31) & ~31; /* 32-byte align */
    if (aram_alloc_ptr + aligned_size > PC_ARAM_SIZE) {
        fprintf(stderr, "[PC/ARAM] Out of ARAM! Requested %lu, used %lu/%u\n",
                size, aram_alloc_ptr, PC_ARAM_SIZE);
        return 0;
    }
    u32 addr = aram_alloc_ptr;
    aram_alloc_ptr += aligned_size;
    return addr;
}

void ARFree(u32* addr) {
    (void)addr; /* bump allocator, no-op */
}

/* type 0 = MRAM→ARAM, type 1 = ARAM→MRAM. params are always (type, mram, aram). */
void ARStartDMA(u32 type, u32 mram_addr, u32 aram_addr, u32 length) {
    if (!aram_base) return;

    /* some code passes (aram_base + offset) instead of just the offset */
    u32 base = (u32)(uintptr_t)aram_base;
    if (aram_addr >= base && aram_addr < base + PC_ARAM_SIZE) {
        aram_addr -= base;
    }

    if (length > PC_ARAM_SIZE || aram_addr > PC_ARAM_SIZE - length) {
        /* OOB read: zero-fill dest so caller doesn't get garbage (cap 1MB) */
        if (type == 1 && mram_addr != 0 && length > 0 && length <= 0x100000) {
            memset((void*)(uintptr_t)mram_addr, 0, length);
        }
        return;
    }

    if (type == 0) {
        for (u32 c = aram_addr >> ARAM_CHUNK_SHIFT; length != 0 && c <= (aram_addr + length - 1) >> ARAM_CHUNK_SHIFT; c++) {
            aram_written[c] = 1;
        }
        memcpy(aram_base + aram_addr, (void*)(uintptr_t)mram_addr, length);
    } else {
        memcpy((void*)(uintptr_t)mram_addr, aram_base + aram_addr, length);
    }
}

u32 ARGetInternalSize(void) { return PC_ARAM_SIZE; }
BOOL ARCheckInit(void) { return aram_base != NULL; }

/* ARQ - synchronous wrapper around ARStartDMA.
 * ARQPostRequest's source/dest order differs from ARStartDMA's, so we remap. */
void ARQInit(void) {}
void ARQPostRequest(void* req, u32 owner, u32 type, u32 prio,
                    u32 source, u32 dest, u32 length, void* callback) {
    if (type == 0) {
        ARStartDMA(type, source, dest, length); /* source=mram, dest=aram */
    } else {
        ARStartDMA(type, dest, source, length); /* source=aram, dest=mram — swapped */
    }
    if (callback) ((void (*)(u32))callback)((u32)(uintptr_t)req);
}

void ARQFlushQueue(void) {}
