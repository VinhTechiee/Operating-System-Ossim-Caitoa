/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 */

/* Caitoa release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 */

//#ifdef MM_PAGING
/*
 * PAGING based Memory Management
 * Virtual memory module mm/mm-vm.c
 */

#include "common.h"
#include "mm.h"
#include <stdlib.h>
#include <stdio.h>
#include <pthread.h>
#include <string.h>

struct slab_struct *alloc_slab(struct krnl_t *krnl, int obj_size);

/*get_vma_by_num - get vm area by numID
 *@mm: memory region
 *@vmaid: ID vm area to alloc memory region
 *
 */
struct vm_area_struct *get_vma_by_num(struct mm_struct *mm, int vmaid)
{
  struct vm_area_struct *pvma = mm->mmap;

  if (mm->mmap == NULL)
    return NULL;

  pthread_mutex_lock(&mm->vmlock);
  pvma = mm->mmap;
  while (pvma != NULL)
  {
    if ((int)pvma->vm_id == vmaid)
    {
      pthread_mutex_unlock(&mm->vmlock);
      return pvma;
    }
    pvma = pvma->vm_next;
  }
  pthread_mutex_unlock(&mm->vmlock);

  return pvma;
}

int __mm_swap_page(struct pcb_t *caller, addr_t vicfpn , addr_t swpfpn)
{
    __swap_cp_page(caller->krnl->mram, vicfpn, caller->krnl->active_mswp, swpfpn);
    return 0;
}

/*get_vm_area_node - get vm area for a number of pages
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@incpgnum: number of page
 *@vmastart: vma end
 *@vmaend: vma end
 *
 */
struct vm_rg_struct *get_vm_area_node_at_brk(struct pcb_t *caller, int vmaid, addr_t size, addr_t alignedsz)
{
  struct vm_rg_struct * newrg;
  /* TODO retrive current vma to obtain newrg, current comment out due to compiler redundant warning*/
  //struct vm_area_struct *cur_vma = get_vma_by_num(caller->kernl->mm, vmaid);

  //newrg = malloc(sizeof(struct vm_rg_struct));

  /* TODO: update the newrg boundary
  // newrg->rg_start = ...
  // newrg->rg_end = ...
  */
  struct vm_area_struct *cur_vma = get_vma_by_num(caller->mm, vmaid);

  newrg = malloc(sizeof(struct vm_rg_struct));
  newrg->rg_start = cur_vma->sbrk;
  newrg->rg_end = newrg->rg_start + size;
  /* END TODO */

  return newrg;
}

/*validate_overlap_vm_area
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@vmastart: vma end
 *@vmaend: vma end
 *
 */
int validate_overlap_vm_area(struct pcb_t *caller, int vmaid, addr_t vmastart, addr_t vmaend)
{
  //struct vm_area_struct *vma = caller->mm->mmap;

  /* TODO validate the planned memory area is not overlapped */
  if (vmastart >= vmaend)
  {
    return -1;
  }

  struct vm_area_struct *vma = caller->mm->mmap;
  if (vma == NULL)
  {
    return -1;
  }

  /* TODO validate the planned memory area is not overlapped */

  struct vm_area_struct *cur_area = get_vma_by_num(caller->mm, vmaid);
  if (cur_area == NULL)
  {
    return -1;
  }

  while (vma != NULL)
  {
    if (vma != cur_area && OVERLAP(cur_area->vm_start, cur_area->vm_end, vma->vm_start, vma->vm_end))
    {
      return -1;
    }
    vma = vma->vm_next;
  }
  /* End TODO*/

  return 0;
}

/*inc_vma_limit - increase vm area limits to reserve space for new variable
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@inc_sz: increment size
 *
 */
int inc_vma_limit(struct pcb_t *caller, int vmaid, addr_t inc_sz)
{
  //struct vm_rg_struct * newrg = malloc(sizeof(struct vm_rg_struct));

  /* TOTO with new address scheme, the size need tobe aligned 
   *      the raw inc_sz maybe not fit pagesize
   */ 
  //addr_t inc_amt;

//  int incnumpage =  inc_amt / PAGING_PAGESZ;

  /* TODO Validate overlap of obtained region */
  //if (validate_overlap_vm_area(caller, vmaid, area->rg_start, area->rg_end) < 0)
  //  return -1; /*Overlap and failed allocation */

  /* TODO: Obtain the new vm area based on vmaid */
  //cur_vma->vm_end... 
  // inc_limit_ret...
  /* The obtained vm area (only)
   * now will be alloc real ram region */

//  if (vm_map_ram(caller, area->rg_start, area->rg_end, 
//                   old_end, incnumpage , newrg) < 0)
//    return -1; /* Map the memory to MEMRAM */

  struct vm_area_struct *cur_vma;
  struct vm_rg_struct mapped_rg;
  addr_t old_sbrk, new_sbrk;
  addr_t old_limit, new_limit;
  addr_t map_sz;
  int incpgnum;

  if (caller == NULL || caller->mm == NULL || inc_sz == 0)
    return -1;

  pthread_mutex_lock(&caller->mm->vmlock);

  cur_vma = get_vma_by_num(caller->mm, vmaid);
  if (cur_vma == NULL)
  {
    pthread_mutex_unlock(&caller->mm->vmlock);
    return -1;
  }

  old_sbrk = cur_vma->sbrk;
  new_sbrk = old_sbrk + inc_sz;
  old_limit = cur_vma->vm_end;

#ifdef MM64
  new_limit = PAGING64_PAGE_ALIGNSZ(new_sbrk);
  map_sz = new_limit - old_limit;
  incpgnum = map_sz / PAGING64_PAGESZ;
#else
  new_limit = PAGING_PAGE_ALIGNSZ(new_sbrk);
  map_sz = new_limit - old_limit;
  incpgnum = map_sz / PAGING_PAGESZ;
#endif

  if (new_limit < new_sbrk || new_limit < old_limit)
  {
    pthread_mutex_unlock(&caller->mm->vmlock);
    return -1;
  }

#ifdef MM64
  if (new_sbrk > PAGING64_USER_SPACE_END || new_limit > PAGING64_USER_SPACE_END)
  {
    pthread_mutex_unlock(&caller->mm->vmlock);
    return -1;
  }
#endif

  if (new_limit > old_limit)
  {
    if (validate_overlap_vm_area(caller, vmaid, old_limit, new_limit) < 0)
    {
      pthread_mutex_unlock(&caller->mm->vmlock);
      return -1;
    }

    if (vm_map_range(caller, cur_vma->vm_start, new_limit, old_limit, incpgnum, &mapped_rg) < 0)
    {
      pthread_mutex_unlock(&caller->mm->vmlock);
      return -1;
    }

    cur_vma->vm_end = new_limit;
  }

  cur_vma->sbrk = new_sbrk;

  if (new_sbrk < cur_vma->vm_end)
  {
    struct vm_rg_struct *rg = cur_vma->vm_freerg_list;
    while (rg != NULL && !(rg->rg_start == old_sbrk && rg->rg_start == rg->rg_end))
      rg = rg->rg_next;

    if (rg != NULL)
    {
      rg->rg_start = new_sbrk;
      rg->rg_end = cur_vma->vm_end;
    }
    else
    {
      struct vm_rg_struct *leftover = init_vm_rg(new_sbrk, cur_vma->vm_end);
      if (leftover == NULL)
      {
        pthread_mutex_unlock(&caller->mm->vmlock);
        return -1;
      }
      leftover->vmaid = vmaid;
      enlist_vm_rg_node(&cur_vma->vm_freerg_list, leftover);
    }
  }
  else
  {
    struct vm_rg_struct *rg = cur_vma->vm_freerg_list;
    if (rg == NULL)
    {
      rg = init_vm_rg(new_sbrk, new_sbrk);
      if (rg == NULL)
      {
        pthread_mutex_unlock(&caller->mm->vmlock);
        return -1;
      }
      rg->vmaid = vmaid;
      enlist_vm_rg_node(&cur_vma->vm_freerg_list, rg);
    }
    else if (rg->rg_start == rg->rg_end)
    {
      rg->rg_start = new_sbrk;
      rg->rg_end = new_sbrk;
    }
  }

  pthread_mutex_unlock(&caller->mm->vmlock);
  return 0;
}

/*find_victim_page - find victim page
 *@caller: caller
 *@pgn: return page number
 *
 */
int find_victim_page(struct mm_struct *mm, addr_t *retpgn)
{
  pthread_mutex_lock(&mm->vmlock);
  struct pgn_t *pg = mm->fifo_pgn;

  if (mm == NULL || retpgn == NULL || pg == NULL)
  {
    pthread_mutex_unlock(&mm->vmlock);
    return -1;
  }
  struct pgn_t *prev = NULL;
  while (pg->pg_next)
  {
    prev = pg;
    pg = pg->pg_next;
  }
  *retpgn = pg->pgn;
  if (prev == NULL)
    mm->fifo_pgn = NULL;
  else
    prev->pg_next = NULL;

  free(pg);
  pthread_mutex_unlock(&mm->vmlock);

  return 0;
}


int __kmalloc(struct pcb_t *caller, int rgid, addr_t size, addr_t *alloc_addr)
{
  int order = 0;
  while (((addr_t)PAGING64_PAGESZ << order) < size)
    order++;

  if (order > MAX_BUDDY_ORDER)
    return -1;

  addr_t fpn;
  if (MEMPHY_get_free_buddy(caller->krnl->mram, order, &fpn) != 0)
    return -1;

  addr_t vaddr = PAGING64_KERNEL_START + (fpn << PAGING64_ADDR_PT_SHIFT);
  *alloc_addr = vaddr;

  int num_pages = (1 << order);
  for (int i = 0; i < num_pages; i++)
  {
    pte_set_fpn(caller, PAGING64_PGN(vaddr) + i, fpn + i);
  }

  caller->mm->symrgtbl[rgid].rg_start = vaddr;
  caller->mm->symrgtbl[rgid].rg_end = vaddr + size;
  caller->mm->symrgtbl[rgid].mode_bit = KERNEL_MODE;

  return 0;
}

int __kmem_cache_pool_create(struct pcb_t *caller, uint32_t size, uint32_t align)
{
  struct kcache_pool_struct *pool = kmem_cache_create(size, align);
  if (!pool)
    return -1;

  struct slab_struct *slab = alloc_slab(caller->krnl, size);
  pool->empty = slab;

  pool->next = caller->mm->kcpooltbl;
  caller->mm->kcpooltbl = pool;

  return 0;
}

int __kmem_cache_alloc(struct pcb_t *caller, uint32_t rgid, addr_t *alloc_addr)
{
  struct kcache_pool_struct *pool = caller->mm->kcpooltbl;
  if (!pool) return -1;

  addr_t vaddr = kmem_cache_alloc(caller->krnl, pool);
  if (vaddr == (addr_t)-1)
    return -1;
  addr_t fpn = (vaddr - PAGING64_KERNEL_START) >> PAGING64_ADDR_PT_SHIFT;
  pte_set_fpn(caller, PAGING64_PGN(vaddr), fpn);

  *alloc_addr = vaddr;
  caller->mm->symrgtbl[rgid].rg_start = vaddr;
  caller->mm->symrgtbl[rgid].rg_end = vaddr + pool->obj_size;
  caller->mm->symrgtbl[rgid].mode_bit = KERNEL_MODE;

  return 0;
}

int __kmem_copy_from_user(struct pcb_t *caller, uint32_t source, uint32_t destination, uint32_t offset, uint32_t size)
{
  struct vm_rg_struct *src_rg = &caller->mm->symrgtbl[source];
  struct vm_rg_struct *dst_rg = &caller->mm->symrgtbl[destination];

  if (source >= PAGING_MAX_SYMTBL_SZ || destination >= PAGING_MAX_SYMTBL_SZ) return -1;
  if (src_rg->rg_start == 0 && src_rg->rg_end == 0) return -1;
  if (dst_rg->rg_start == 0 && dst_rg->rg_end == 0) return -1;

  if (src_rg->mode_bit != USER_MODE || dst_rg->mode_bit != KERNEL_MODE)
    return -1;

  for (uint32_t i = 0; i < size; i++)
  {
    BYTE data;
    if (pg_getval(caller->mm, src_rg->rg_start + i, &data, caller) != 0)
      return -1;
    if (pg_setval(caller->mm, dst_rg->rg_start + offset + i, data, caller) != 0)
      return -1;
  }
  return 0;
}

int __kmem_copy_to_user(struct pcb_t *caller, uint32_t source, uint32_t destination, uint32_t offset, uint32_t size)
{
  struct vm_rg_struct *src_rg = &caller->mm->symrgtbl[source];
  struct vm_rg_struct *dst_rg = &caller->mm->symrgtbl[destination];

  if (source >= PAGING_MAX_SYMTBL_SZ || destination >= PAGING_MAX_SYMTBL_SZ) return -1;
  if (src_rg->rg_start == 0 && src_rg->rg_end == 0) return -1;
  if (dst_rg->rg_start == 0 && dst_rg->rg_end == 0) return -1;

  if (src_rg->mode_bit != KERNEL_MODE || dst_rg->mode_bit != USER_MODE)
    return -1;

  for (uint32_t i = 0; i < size; i++)
  {
    BYTE data;
    if (pg_getval(caller->mm, src_rg->rg_start + i, &data, caller) != 0)
      return -1;
    if (pg_setval(caller->mm, dst_rg->rg_start + offset + i, data, caller) != 0)
      return -1;
  }
  return 0;
}

// #endif
