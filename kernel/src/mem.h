
#ifndef BROWSEOS_MEM_H
#define BROWSEOS_MEM_H

#include <stdint.h>
#include <stdbool.h>

bool mem_init(void);
bool mem_is_ready(void);

void *mem_alloc_pages(
    uint64_t pages,
    uint64_t *physical_address
);

void *mem_alloc_dma_pages(
    uint64_t pages,
    uint64_t max_address,
    uint64_t *physical_address
);

uint64_t mem_get_hhdm_offset(void);

bool mem_map_mmio(
    uint64_t physical_address,
    uint64_t size,
    uint64_t *virtual_address
);

#endif
