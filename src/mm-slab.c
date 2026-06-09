#include "mm.h"
#include "mm64.h"
#include <stdlib.h>
#include <string.h>

struct kcache_pool_struct *kmem_cache_create(int obj_size, int align) {
    struct kcache_pool_struct *pool = malloc(sizeof(struct kcache_pool_struct));
    if (!pool) return NULL;
    pool->obj_size = obj_size;
    pool->align = align;
    pool->full = NULL;
    pool->partial = NULL;
    pool->empty = NULL;
    pool->next = NULL;
    return pool;
}

struct slab_struct *alloc_slab(struct krnl_t *krnl, int obj_size) {
    addr_t fpn;
    if (MEMPHY_get_free_buddy(krnl->mram, 0, &fpn) != 0) return NULL;
    
    struct slab_struct *slab = malloc(sizeof(struct slab_struct));
    if (!slab) return NULL;
    slab->start = PAGING64_KERNEL_START + (fpn << PAGING64_ADDR_PT_SHIFT);
    slab->num_objs = PAGING64_PAGESZ / obj_size;
    slab->free_objs = slab->num_objs;
    slab->bitmap = calloc(DIV_ROUND_UP(slab->num_objs, 8), 1);
    slab->next = NULL;
    return slab;
}

addr_t kmem_cache_alloc(struct krnl_t *krnl, struct kcache_pool_struct *pool) {
    struct slab_struct *slab = NULL;
    struct slab_struct **prev = &pool->partial;
    
    if (pool->partial) {
        slab = pool->partial;
    } else if (pool->empty) {
        slab = pool->empty;
        pool->empty = slab->next;
        slab->next = pool->partial;
        pool->partial = slab;
    } else {
        slab = alloc_slab(krnl, pool->obj_size);
        if (!slab) return (addr_t)-1;
        slab->next = pool->partial;
        pool->partial = slab;
    }
    
    int i;
    for (i = 0; i < slab->num_objs; i++) {
        if (!(slab->bitmap[i/8] & (1 << (i%8)))) {
            slab->bitmap[i/8] |= (1 << (i%8));
            slab->free_objs--;
            
            if (slab->free_objs == 0) {
                *prev = slab->next;
                slab->next = pool->full;
                pool->full = slab;
            }
            
            return slab->start + (i * pool->obj_size);
        }
    }
    return (addr_t)-1;
}

int kmem_cache_free(struct krnl_t *krnl, struct kcache_pool_struct *pool, addr_t addr) {
    struct slab_struct *slab = NULL;
    struct slab_struct **list[] = {&pool->full, &pool->partial, NULL};
    int list_idx = 0;
    
    while (list[list_idx]) {
        struct slab_struct **prev = list[list_idx];
        slab = *prev;
        while (slab) {
            if (addr >= slab->start && addr < slab->start + PAGING64_PAGESZ) {
                int obj_idx = (addr - slab->start) / pool->obj_size;
                slab->bitmap[obj_idx/8] &= ~(1 << (obj_idx%8));
                slab->free_objs++;
                
                // Move slab between lists if needed
                if (slab->free_objs == slab->num_objs) {
                    // Full/Partial -> Empty
                    *prev = slab->next;
                    slab->next = pool->empty;
                    pool->empty = slab;
                } else if (slab->free_objs == 1 && list_idx == 0) {
                    // Full -> Partial
                    *prev = slab->next;
                    slab->next = pool->partial;
                    pool->partial = slab;
                }
                return 0;
            }
            prev = &slab->next;
            slab = *prev;
        }
        list_idx++;
    }
    return -1;
}
