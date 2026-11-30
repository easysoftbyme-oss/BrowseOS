
#include "mem.h"
#include <limine.h>

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define PAGE_SIZE       4096ULL
#define PAGE_MASK       (~(PAGE_SIZE - 1ULL))

#define PTE_PRESENT     (1ULL << 0)
#define PTE_WRITABLE    (1ULL << 1)
#define PTE_PWT         (1ULL << 3)
#define PTE_PCD         (1ULL << 4)
#define PTE_HUGE        (1ULL << 7)

#define PHYS_MASK       0x000FFFFFFFFFF000ULL
#define MAX_PHYS_ADDR   0x000FFFFFFFFFFFFFULL

#define MMIO_BASE       0xFFFFC00000000000ULL
#define MMIO_LIMIT      0xFFFFC10000000000ULL

__attribute__((used, section(".limine_requests")))
static volatile struct limine_hhdm_request hhdm_request = {
    .id = LIMINE_HHDM_REQUEST_ID,
    .revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_request = {
    .id = LIMINE_MEMMAP_REQUEST_ID,
    .revision = 0
};

static bool initialized = false;

static uint64_t hhdm_offset = 0;

static uint64_t current_entry = 0;
static uint64_t current_offset = 0;

static uint64_t next_mmio_virtual = MMIO_BASE;

/* -------------------------------------------------- */
/* CPU register access                                */
/* -------------------------------------------------- */

static uint64_t read_cr3(void) {
    uint64_t value;

    __asm__ volatile (
        "mov %%cr3, %0"
        : "=r"(value)
    );

    return value;
}

static uint64_t read_cr4(void) {
    uint64_t value;

    __asm__ volatile (
        "mov %%cr4, %0"
        : "=r"(value)
    );

    return value;
}

/* -------------------------------------------------- */
/* Physical to HHDM                                   */
/* -------------------------------------------------- */

static void *physical_to_virtual(uint64_t physical) {
    if (physical > UINT64_MAX - hhdm_offset)
        return NULL;

    return (void *)(uintptr_t)(hhdm_offset + physical);
}

/* -------------------------------------------------- */
/* Memory clearing                                    */
/* -------------------------------------------------- */

static void clear_pages(void *memory, uint64_t pages) {
    if (!memory || pages == 0)
        return;

    uint8_t *bytes = memory;

    uint64_t size = pages * PAGE_SIZE;

    for (uint64_t i = 0; i < size; i++)
        bytes[i] = 0;
}

/* -------------------------------------------------- */
/* Initialize memory manager                          */
/* -------------------------------------------------- */

bool mem_init(void) {
    initialized = false;

    if (hhdm_request.response == NULL)
        return false;

    if (memmap_request.response == NULL)
        return false;

    if (memmap_request.response->entries == NULL ||
        memmap_request.response->entry_count == 0)
        return false;

    hhdm_offset = hhdm_request.response->offset;

    current_entry = 0;
    current_offset = 0;

    next_mmio_virtual = MMIO_BASE;

    initialized = true;

    return true;
}

bool mem_is_ready(void) {
    return initialized;
}

uint64_t mem_get_hhdm_offset(void) {
    if (!initialized)
        return 0;

    return hhdm_offset;
}

/* -------------------------------------------------- */
/* General physical page allocator                    */
/* -------------------------------------------------- */

static void *allocate_pages_bounded(
    uint64_t pages,
    uint64_t max_address,
    uint64_t *physical_address
) {
    if (physical_address)
        *physical_address = 0;

    if (!initialized || pages == 0)
        return NULL;

    if (pages > UINT64_MAX / PAGE_SIZE)
        return NULL;

    uint64_t allocation_size = pages * PAGE_SIZE;

    struct limine_memmap_response *map =
        memmap_request.response;

    while (current_entry < map->entry_count) {
        struct limine_memmap_entry *entry =
            map->entries[current_entry];

        if (entry->type != LIMINE_MEMMAP_USABLE) {
            current_entry++;
            current_offset = 0;
            continue;
        }

        if (entry->base > UINT64_MAX - entry->length) {
            current_entry++;
            current_offset = 0;
            continue;
        }

        uint64_t region_end =
            entry->base + entry->length;

        if (current_offset > entry->length) {
            current_entry++;
            current_offset = 0;
            continue;
        }

        if (entry->base > UINT64_MAX - current_offset) {
            current_entry++;
            current_offset = 0;
            continue;
        }

        uint64_t candidate =
            entry->base + current_offset;

        if (candidate > UINT64_MAX - (PAGE_SIZE - 1)) {
            current_entry++;
            current_offset = 0;
            continue;
        }

        candidate =
            (candidate + PAGE_SIZE - 1) & PAGE_MASK;

        if (candidate > region_end ||
            allocation_size > region_end - candidate) {
            current_entry++;
            current_offset = 0;
            continue;
        }

        /*
         * Physical address sınırını kontrol et.
         */
        if (candidate > max_address ||
            allocation_size - 1 > max_address - candidate) {
            current_entry++;
            current_offset = 0;
            continue;
        }

        if (candidate > UINT64_MAX - allocation_size) {
            current_entry++;
            current_offset = 0;
            continue;
        }

        current_offset =
            candidate + allocation_size - entry->base;

        void *virtual = physical_to_virtual(candidate);

        if (virtual == NULL)
            return NULL;

        if (physical_address)
            *physical_address = candidate;

        return virtual;
    }

    return NULL;
}

/* -------------------------------------------------- */
/* Allocate normal pages                              */
/* -------------------------------------------------- */

void *mem_alloc_pages(
    uint64_t pages,
    uint64_t *physical_address
) {
    return allocate_pages_bounded(
        pages,
        MAX_PHYS_ADDR,
        physical_address
    );
}

/* -------------------------------------------------- */
/* Allocate DMA pages                                 */
/* -------------------------------------------------- */

void *mem_alloc_dma_pages(
    uint64_t pages,
    uint64_t max_address,
    uint64_t *physical_address
) {
    if (physical_address)
        *physical_address = 0;

    if (!initialized || pages == 0)
        return NULL;

    if (max_address > MAX_PHYS_ADDR)
        max_address = MAX_PHYS_ADDR;

    void *memory = allocate_pages_bounded(
        pages,
        max_address,
        physical_address
    );

    if (memory == NULL)
        return NULL;

    /*
     * DMA belleği kullanılmadan önce sıfırlanır.
     */
    clear_pages(memory, pages);

    return memory;
}

/* -------------------------------------------------- */
/* Allocate one page-table page                       */
/* -------------------------------------------------- */

static uint64_t allocate_table(void) {
    uint64_t physical = 0;

    void *virtual = mem_alloc_pages(1, &physical);

    if (virtual == NULL)
        return 0;

    if ((physical & (PAGE_SIZE - 1)) != 0)
        return 0;

    if (physical > PHYS_MASK)
        return 0;

    clear_pages(virtual, 1);

    return physical;
}

/* -------------------------------------------------- */
/* Get a page-table pointer                           */
/* -------------------------------------------------- */

static uint64_t *table_pointer(uint64_t physical) {
    return (uint64_t *)physical_to_virtual(physical);
}

/* -------------------------------------------------- */
/* Get or create a lower-level page table             */
/* -------------------------------------------------- */

static uint64_t *get_next_table(
    uint64_t *table,
    uint16_t index
) {
    if (table == NULL)
        return NULL;

    uint64_t entry = table[index];

    if (entry & PTE_PRESENT) {
        if (entry & PTE_HUGE)
            return NULL;

        return table_pointer(entry & PHYS_MASK);
    }

    uint64_t physical = allocate_table();

    if (physical == 0)
        return NULL;

    table[index] =
        physical |
        PTE_PRESENT |
        PTE_WRITABLE;

    return table_pointer(physical);
}

/* -------------------------------------------------- */
/* Map MMIO                                           */
/* -------------------------------------------------- */

bool mem_map_mmio(
    uint64_t physical_address,
    uint64_t size,
    uint64_t *virtual_address
) {
    if (virtual_address)
        *virtual_address = 0;

    if (!initialized || size == 0)
        return false;

    /*
     * Five-level paging desteklenmiyor.
     */
    if (read_cr4() & (1ULL << 12))
        return false;

    if (physical_address > UINT64_MAX - size)
        return false;

    uint64_t physical_start =
        physical_address & PAGE_MASK;

    uint64_t offset =
        physical_address - physical_start;

    if (size > UINT64_MAX - offset)
        return false;

    uint64_t total_size = size + offset;

    if (total_size > UINT64_MAX - (PAGE_SIZE - 1))
        return false;

    uint64_t mapped_size =
        (total_size + PAGE_SIZE - 1) & PAGE_MASK;

    if (mapped_size == 0)
        return false;

    if (physical_start > PHYS_MASK)
        return false;

    if (mapped_size - PAGE_SIZE >
        PHYS_MASK - physical_start)
        return false;

    if (next_mmio_virtual > MMIO_LIMIT ||
        mapped_size > MMIO_LIMIT - next_mmio_virtual)
        return false;

    uint64_t virtual_start = next_mmio_virtual;

    uint64_t root_physical =
        read_cr3() & PHYS_MASK;

    uint64_t *pml4 = table_pointer(root_physical);

    if (pml4 == NULL)
        return false;

    uint64_t pages = mapped_size / PAGE_SIZE;

    /*
     * Pre-check all target page-table paths.
     */
    for (uint64_t i = 0; i < pages; i++) {
        uint64_t virtual =
            virtual_start + i * PAGE_SIZE;

        uint64_t pml4_index = (virtual >> 39) & 0x1FF;
        uint64_t pdpt_index = (virtual >> 30) & 0x1FF;
        uint64_t pd_index = (virtual >> 21) & 0x1FF;
        uint64_t pt_index = (virtual >> 12) & 0x1FF;

        uint64_t *pdpt =
            get_next_table(pml4, (uint16_t)pml4_index);

        if (pdpt == NULL)
            return false;

        uint64_t *pd =
            get_next_table(pdpt, (uint16_t)pdpt_index);

        if (pd == NULL)
            return false;

        uint64_t *pt =
            get_next_table(pd, (uint16_t)pd_index);

        if (pt == NULL)
            return false;

        if (pt[pt_index] & PTE_PRESENT)
            return false;
    }

    /*
     * Install leaf entries.
     */
    for (uint64_t i = 0; i < pages; i++) {
        uint64_t virtual =
            virtual_start + i * PAGE_SIZE;

        uint64_t physical =
            physical_start + i * PAGE_SIZE;

        uint64_t pml4_index = (virtual >> 39) & 0x1FF;
        uint64_t pdpt_index = (virtual >> 30) & 0x1FF;
        uint64_t pd_index = (virtual >> 21) & 0x1FF;
        uint64_t pt_index = (virtual >> 12) & 0x1FF;

        uint64_t *pdpt =
            table_pointer(pml4[pml4_index] & PHYS_MASK);

        if (pdpt == NULL)
            return false;

        uint64_t *pd =
            table_pointer(pdpt[pdpt_index] & PHYS_MASK);

        if (pd == NULL)
            return false;

        uint64_t *pt =
            table_pointer(pd[pd_index] & PHYS_MASK);

        if (pt == NULL)
            return false;

        pt[pt_index] =
            physical |
            PTE_PRESENT |
            PTE_WRITABLE |
            PTE_PCD |
            PTE_PWT;
    }

    /*
     * Flush TLB translations.
     */
    for (uint64_t i = 0; i < pages; i++) {
        uint64_t virtual =
            virtual_start + i * PAGE_SIZE;

        __asm__ volatile (
            "invlpg (%0)"
            :
            : "r"((void *)(uintptr_t)virtual)
            : "memory"
        );
    }

    next_mmio_virtual += mapped_size;

    if (virtual_address)
        *virtual_address = virtual_start + offset;

    return true;
}
