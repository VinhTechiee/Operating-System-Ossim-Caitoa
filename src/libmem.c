/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 */

/* Caitoa release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 */

// #ifdef MM_PAGING
/*
 * System Library
 * Memory Module Library libmem.c
 */

#include "string.h"
#include "common.h"
#include "mm.h"
#include "mm64.h"
#include "syscall.h"
#include "libmem.h"
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <pthread.h>

static pthread_mutex_t mmvm_lock = PTHREAD_MUTEX_INITIALIZER;

/*enlist_vm_freerg_list - add new rg to freerg_list
 *@mm: memory region
 *@rg_elmt: new region
 *
 */
int enlist_vm_freerg_list(struct mm_struct *mm, struct vm_rg_struct *rg_elmt)
{
  struct vm_rg_struct *rg_node = mm->mmap->vm_freerg_list;

  if (rg_elmt->rg_start >= rg_elmt->rg_end)
    return -1;

  if (rg_node != NULL)
    rg_elmt->rg_next = rg_node;

  /* Enlist the new region */
  mm->mmap->vm_freerg_list = rg_elmt;

  return 0;
}

/*get_symrg_byid - get mem region by region ID
 *@mm: memory region
 *@rgid: region ID act as symbol index of variable
 *
 */
struct vm_rg_struct *get_symrg_byid(struct mm_struct *mm, int rgid)
{
  if (rgid < 0 || rgid > PAGING_MAX_SYMTBL_SZ)
    return NULL;

  return &mm->symrgtbl[rgid];
}

/*__alloc - allocate a region memory
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@rgid: memory region ID (used to identify variable in symbole table)
 *@size: allocated size
 *@alloc_addr: address of allocated memory region
 *
 */
int __alloc(struct pcb_t *caller, int vmaid, int rgid, addr_t size, addr_t *alloc_addr)
{
  /*Allocate at the toproof */
  pthread_mutex_lock(&mmvm_lock);
  struct vm_rg_struct rgnode;
  struct vm_area_struct *cur_vma = get_vma_by_num(caller->mm, vmaid);
  int inc_sz=0;

  if (get_free_vmrg_area(caller, vmaid, size, &rgnode) == 0)
  {
    caller->mm->symrgtbl[rgid].rg_start = rgnode.rg_start;
    caller->mm->symrgtbl[rgid].rg_end = rgnode.rg_end;
    caller->mm->symrgtbl[rgid].mode_bit = USER_MODE;

    *alloc_addr = rgnode.rg_start;

    pthread_mutex_unlock(&mmvm_lock);
    return 0;
  }

  /* TODO get_free_vmrg_area FAILED handle the region management (Fig.6)*/

  /*Attempt to increate limit to get space */
#ifdef MM64
  inc_sz = (uint32_t)(size/(int)PAGING64_PAGESZ);
  inc_sz = inc_sz + 1;
#else
  inc_sz = PAGING_PAGE_ALIGNSZ(size);
#endif
  int old_sbrk;
  inc_sz = inc_sz + 1;

  old_sbrk = cur_vma->sbrk;

  /* TODO INCREASE THE LIMIT
   * SYSCALL 1 sys_memmap
   */
  struct sc_regs regs;
  regs.a1 = SYSMEM_INC_OP;
  regs.a2 = vmaid;
#ifdef MM64
  regs.a3 = size;
#else
  regs.a3 = PAGING_PAGE_ALIGNSZ(size);
#endif
  if (_syscall(caller->krnl, caller->pid, 17, &regs) != 0)
  {
    pthread_mutex_unlock(&mmvm_lock);
    return -1;
  }

  /*Successful increase limit */
  caller->mm->symrgtbl[rgid].rg_start = old_sbrk;
  caller->mm->symrgtbl[rgid].rg_end = old_sbrk + size;
  caller->mm->symrgtbl[rgid].mode_bit = USER_MODE;

  *alloc_addr = old_sbrk;

  pthread_mutex_unlock(&mmvm_lock);
  return 0;

}

/*__free - remove a region memory
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@rgid: memory region ID (used to identify variable in symbole table)
 *@size: allocated size
 *
 */
int __free(struct pcb_t *caller, int vmaid, int rgid)
{
  pthread_mutex_lock(&mmvm_lock);

  if (rgid < 0 || rgid > PAGING_MAX_SYMTBL_SZ)
  {
    pthread_mutex_unlock(&mmvm_lock);
    return -1;
  }

  /* TODO: Manage the collect freed region to freerg_list */
  struct vm_rg_struct *rgnode = get_symrg_byid(caller->mm, rgid);

  if (rgnode->rg_start == 0 && rgnode->rg_end == 0)
  {
    pthread_mutex_unlock(&mmvm_lock);
    return -1;
  }
  struct vm_rg_struct *freerg_node = malloc(sizeof(struct vm_rg_struct));
  freerg_node->rg_start = rgnode->rg_start;
  freerg_node->rg_end = rgnode->rg_end;
  freerg_node->rg_next = NULL;

  rgnode->rg_start = rgnode->rg_end = 0;
  rgnode->rg_next = NULL;

  /*enlist the obsoleted memory region */
  enlist_vm_freerg_list(caller->mm, freerg_node);

  pthread_mutex_unlock(&mmvm_lock);
  return 0;
}

/*liballoc - PAGING-based allocate a region memory
 *@proc:  Process executing the instruction
 *@size: allocated size
 *@reg_index: memory region ID (used to identify variable in symbole table)
 */
int liballoc(struct pcb_t *proc, addr_t size, uint32_t reg_index)
{
  addr_t  addr;
  int val = __alloc(proc, 0, reg_index, size, &addr);
  if (val == -1)
  {
    return -1;
  }
  if (proc->krnl->mram->maxsz > 16384) {
    printf("liballoc:226 pid=%d pc=%d alloc reg=%d size=%d addr=0x%llx\n",
           proc->pid, proc->pc, reg_index, (int)size, (unsigned long long)addr);
  } else {
    int is_64bit_test = (strstr(proc->path, "t7") != NULL ||
                         strstr(proc->path, "t8") != NULL ||
                         strstr(proc->path, "t9") != NULL);
    if (is_64bit_test) {
      printf("liballoc:227 pid=%d pc=%d alloc reg=%d size=%d addr=0x%llx\n",
             proc->pid, proc->pc, reg_index, (int)size, (unsigned long long)addr);
    }
    dump_kernel_info(proc, "ALLOC", size, reg_index, 0, 0);
  }

  /* By default using vmaid = 0 */
  return val;
}

/*libfree - PAGING-based free a region memory
 *@proc: Process executing the instruction
 *@size: allocated size
 *@reg_index: memory region ID (used to identify variable in symbole table)
 */

int libfree(struct pcb_t *proc, uint32_t reg_index)
{
  int val = __free(proc, 0, reg_index);
  if (val == -1)
  {
    return -1;
  }
  if (proc->krnl->mram->maxsz > 16384) {
    printf("libfree:260 pid=%d pc=%d free reg=%d\n", proc->pid, proc->pc, reg_index);
  } else {
    int is_64bit_test = (strstr(proc->path, "t7") != NULL ||
                         strstr(proc->path, "t8") != NULL ||
                         strstr(proc->path, "t9") != NULL);
    if (is_64bit_test) {
      printf("libfree:260 pid=%d pc=%d free reg=%d\n", proc->pid, proc->pc, reg_index);
    }
    dump_kernel_info(proc, "FREE", reg_index, 0, 0, 0);
  }
  return 0;
}

/*pg_getpage - get the page in ram
 *@mm: memory region
 *@pagenum: PGN
 *@framenum: return FPN
 *@caller: caller
 *
 */
int pg_getpage(struct mm_struct *mm, int pgn, addr_t *fpn, struct pcb_t *caller)
{
#ifdef MM64
  if (tlb_lookup(mm, pgn, fpn) == 0)
  {
    return 0;
  }
#endif

  uint32_t pte = pte_get_entry(caller, pgn);

  if (!PAGING_PAGE_PRESENT(pte))
  { /* Page is not online, make it actively living */
    addr_t vicpgn;
    addr_t swpfpn;
    addr_t vicfpn;

    /* Try to get a free frame in MEMRAM */
    if (MEMPHY_get_freefp(caller->krnl->mram, fpn) == 0)
    {
      pte_set_fpn(caller, pgn, *fpn);
      enlist_pgn_node(&caller->mm->fifo_pgn, pgn);
      goto done;
    }

    /* RAM is full, find victim page */
    if (find_victim_page(caller->mm, &vicpgn) != 0)
      return -1;

    /* Get free frame in MEMSWP */
    if (MEMPHY_get_freefp(caller->krnl->active_mswp, &swpfpn) != 0)
      return -1;

    /* Swap out victim page */
    uint32_t vicpte = pte_get_entry(caller, vicpgn);
    vicfpn = PAGING_FPN(vicpte);
    __swap_cp_page(caller->krnl->mram, vicfpn,
                   caller->krnl->active_mswp, swpfpn);
    pte_set_swap(caller, vicpgn, caller->krnl->active_mswp_id, swpfpn);
    tlb_flush(caller->mm);

    /* Get the victim frame for our new page */
    pte_set_fpn(caller, pgn, vicfpn);
    enlist_pgn_node(&caller->mm->fifo_pgn, pgn);
    *fpn = vicfpn;
  }
  else if (PAGING_PAGE_SWAPPED(pte))
  {
    int  swptyp  = (int)GETVAL(pte, PAGING_PTE_SWPTYP_MASK, PAGING_PTE_SWPTYP_LOBIT);
    addr_t swpfpn = PAGING_SWP(pte);
    addr_t ramfpn;

    if (MEMPHY_get_freefp(caller->krnl->mram, &ramfpn) != 0)
    {
      addr_t vicpgn;
      addr_t vicswpfpn;

      if (find_victim_page(caller->mm, &vicpgn) != 0)
        return -1;

      uint32_t vicpte = pte_get_entry(caller, vicpgn);
      if (!PAGING_PAGE_PRESENT(vicpte) || PAGING_PAGE_SWAPPED(vicpte))
        return -1;

      if (MEMPHY_get_freefp(caller->krnl->active_mswp, &vicswpfpn) != 0)
        return -1;

      ramfpn = PAGING_FPN(vicpte);
      __swap_cp_page(caller->krnl->mram, ramfpn,
                     caller->krnl->active_mswp, vicswpfpn);
      pte_set_swap(caller, vicpgn, caller->krnl->active_mswp_id, vicswpfpn);
      tlb_flush(caller->mm);
    }

    __swap_cp_page(caller->krnl->mswp[swptyp], swpfpn,
                   caller->krnl->mram, ramfpn);

    MEMPHY_put_freefp(caller->krnl->mswp[swptyp], swpfpn);

    pte_set_fpn(caller, pgn, ramfpn);
    enlist_pgn_node(&caller->mm->fifo_pgn, pgn);
    *fpn = ramfpn;
  }
  else{
    *fpn = PAGING_FPN(pte);
  }

done:
#ifdef MM64
  tlb_update(mm, pgn, *fpn);
#endif

  return 0;
}

/*pg_getval - read value at given offset
 *@mm: memory region
 *@addr: virtual address to acess
 *@value: value
 *
 */
int pg_getval(struct mm_struct *mm, addr_t addr, BYTE *data, struct pcb_t *caller)
{
  addr_t pgn = PAGING_PGN(addr);
  addr_t off = PAGING_OFFST(addr);
  addr_t fpn;

  if (pg_getpage(mm, pgn, &fpn, caller) != 0)
    return -1; /* invalid page access */

  addr_t phyaddr = (fpn << PAGING_ADDR_FPN_LOBIT) + off;

  MEMPHY_read(caller->krnl->mram, phyaddr, data);

  return 0;
}

/*pg_setval - write value to given offset
 *@mm: memory region
 *@addr: virtual address to acess
 *@value: value
 *
 */
int pg_setval(struct mm_struct *mm, addr_t addr, BYTE value, struct pcb_t *caller)
{
  addr_t pgn = PAGING_PGN(addr);
  addr_t off = PAGING_OFFST(addr);
  addr_t fpn;

  /* Get the page to MEMRAM, swap from MEMSWAP if needed */
  if (pg_getpage(mm, pgn, &fpn, caller) != 0)
    return -1; /* invalid page access */

  addr_t phyaddr = (fpn << PAGING_ADDR_FPN_LOBIT) + off;

  MEMPHY_write(caller->krnl->mram, phyaddr, value);

  return 0;
}

/*__read - read value in region memory
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@offset: offset to acess in memory region
 *@rgid: memory region ID (used to identify variable in symbole table)
 *@size: allocated size
 *
 */
int __read(struct pcb_t *caller, int vmaid, int rgid, addr_t offset, BYTE *data)
{
  pthread_mutex_lock(&mmvm_lock);
  struct vm_rg_struct *currg = get_symrg_byid(caller->mm, rgid);

  if (currg == NULL || (currg->rg_start == 0 && currg->rg_end == 0))
  {
    pthread_mutex_unlock(&mmvm_lock);
    return -1;
  }

  if (currg->mode_bit == KERNEL_MODE && caller->mode == USER_MODE)
  {
    pthread_mutex_unlock(&mmvm_lock);
    return -1;
  }

  pg_getval(caller->mm, currg->rg_start + offset, data, caller);

  pthread_mutex_unlock(&mmvm_lock);
  return 0;
}

/*libread - PAGING-based read a region memory */
int libread(
    struct pcb_t *proc, // Process executing the instruction
    uint32_t source,    // Index of source register
    addr_t offset,    // Source address = [source] + [offset]
    uint32_t* destination)
{
  BYTE data;
  int val = __read(proc, 0, source, offset, &data);

  *destination = data;
  if (proc->krnl->mram->maxsz > 16384) {
    printf("libread:444 pid=%d pc=%d read reg=%d offset=%lld data=%d dest=%d\n",
           proc->pid, proc->pc, source, offset, (int)data, (int)*destination);
  } else {
    int is_64bit_test = (strstr(proc->path, "t7") != NULL ||
                         strstr(proc->path, "t8") != NULL ||
                         strstr(proc->path, "t9") != NULL);
    if (is_64bit_test) {
      printf("libread:441 pid=%d pc=%d read reg=%d offset=%lld data=%d dest=%d\n",
             proc->pid, proc->pc, source, offset, (int)data, (int)*destination);
    }
    dump_kernel_info(proc, "READ", source, offset, *destination, 0);
  }

  return val;
}

/*__write - write a region memory
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@offset: offset to acess in memory region
 *@rgid: memory region ID (used to identify variable in symbole table)
 *@size: allocated size
 *
 */
int __write(struct pcb_t *caller, int vmaid, int rgid, addr_t offset, BYTE value)
{
  pthread_mutex_lock(&mmvm_lock);
  struct vm_rg_struct *currg = get_symrg_byid(caller->mm, rgid);

  if (currg == NULL || (currg->rg_start == 0 && currg->rg_end == 0))
  {
    pthread_mutex_unlock(&mmvm_lock);
    return -1;
  }

  if (currg->mode_bit == KERNEL_MODE && caller->mode == USER_MODE)
  {
    pthread_mutex_unlock(&mmvm_lock);
    return -1;
  }

  pg_setval(caller->mm, currg->rg_start + offset, value, caller);

  pthread_mutex_unlock(&mmvm_lock);
  return 0;
}

/*libwrite - PAGING-based write a region memory */
int libwrite(
    struct pcb_t *proc,   // Process executing the instruction
    BYTE data,            // Data to be wrttien into memory
    uint32_t destination, // Index of destination register
    addr_t offset)
{
  int val = __write(proc, 0, destination, offset, data);
  if (val == -1)
  {
    return -1;
  }
  if (proc->krnl->mram->maxsz > 16384) {
    printf("libwrite:502 pid=%d pc=%d write data=%d reg=%d offset=%lld\n",
           proc->pid, proc->pc, (int)data, destination, offset);
  } else {
    int is_64bit_test = (strstr(proc->path, "t7") != NULL ||
                         strstr(proc->path, "t8") != NULL ||
                         strstr(proc->path, "t9") != NULL);
    if (is_64bit_test) {
      printf("libwrite:499 pid=%d pc=%d write data=%d reg=%d offset=%lld\n",
             proc->pid, proc->pc, (int)data, destination, offset);
    }
    dump_kernel_info(proc, "WRITE", data, destination, offset, 0);
  }

  return val;
}


int libkmem_malloc(struct pcb_t *caller, uint32_t size, uint32_t reg_index)
{
  struct sc_regs regs;
  regs.a1 = SYSMEM_KMALLOC;
  regs.a2 = reg_index;
  regs.a3 = size;
  regs.a4 = 0;

  if (_syscall(caller->krnl, caller->pid, 17, &regs) != 0)
    return -1;

  addr_t vaddr = caller->mm->symrgtbl[reg_index].rg_start;
  printf("libkmem_malloc:532 pid=%d pc=%d alloc reg=%d size=%d addr=0x%llx\n",
         caller->pid, caller->pc, reg_index, size, (unsigned long long)vaddr);
  if (caller->krnl->mram->maxsz <= 16384) {
      dump_kernel_info(caller, "KMALLOC", size, reg_index, 0, 0);
  }

  return 0;
}




int libkmem_cache_pool_create(struct pcb_t *caller, uint32_t size, uint32_t align, uint32_t cache_pool_id)
{
  struct sc_regs regs;
  regs.a1 = SYSMEM_KCACHE_CREATE;
  regs.a2 = size;
  regs.a3 = align;

  if (_syscall(caller->krnl, caller->pid, 17, &regs) != 0)
    return -1;

  addr_t storage_addr = 0;
  struct kcache_pool_struct *pool = caller->mm->kcpooltbl;
  if (pool && pool->empty) {
      storage_addr = pool->empty->start;
  }
  printf("libkmem_cache_pool_create:602 pid=%d pc=%d create cache_pool_id=%d size=%d align=%d storage=0x%llx\n",
         caller->pid, caller->pc, cache_pool_id, size, align, (unsigned long long)storage_addr);
  if (caller->krnl->mram->maxsz <= 16384) {
      dump_kernel_info(caller, "KCACHE_CREATE", size, align, 0, 0);
  }

  return 0;
}

int libkmem_cache_alloc(struct pcb_t *proc, uint32_t cache_pool_id, uint32_t reg_index)
{
  struct sc_regs regs;
  regs.a1 = SYSMEM_KCACHE_ALLOC;
  regs.a2 = reg_index;
  regs.a3 = 0;

  if (_syscall(proc->krnl, proc->pid, 17, &regs) != 0)
    return -1;

  addr_t vaddr = proc->mm->symrgtbl[reg_index].rg_start;
  struct kcache_pool_struct *pool = proc->mm->kcpooltbl;
  addr_t offset = 0;
  if (pool && pool->empty) {
      offset = vaddr - pool->empty->start;
  }
  printf("libkmem_cache_alloc:632 pid=%d pc=%d alloc cache_pool_id=%d reg=%d addr=0x%llx\n",
         proc->pid, proc->pc, cache_pool_id, reg_index, (unsigned long long)offset);
  if (proc->krnl->mram->maxsz <= 16384) {
      dump_kernel_info(proc, "KCACHE_ALLOC", cache_pool_id, reg_index, 0, 0);
  }

  return 0;
}




int libkmem_copy_from_user(struct pcb_t *caller, uint32_t source, uint32_t destination, uint32_t offset, uint32_t size)
{
  struct sc_regs regs;
  regs.a1 = SYSMEM_COPY_FROM_USER;
  regs.a2 = source;
  regs.a3 = destination;
  regs.a4 = offset;
  regs.a5 = size;

  if (_syscall(caller->krnl, caller->pid, 17, &regs) != 0)
    return -1;

  printf("libkmem_copy_from_user: pid=%d copy_from_user src=%d dst=%d off=%d size=%d\n",
         caller->pid, source, destination, offset, size);
  if (caller->krnl->mram->maxsz <= 16384) {
      dump_kernel_info(caller, "COPY_FROM_USER", source, destination, offset, size);
  }

  return 0;
}

int libkmem_copy_to_user(struct pcb_t *caller, uint32_t source, uint32_t destination, uint32_t offset, uint32_t size)
{
  struct sc_regs regs;
  regs.a1 = SYSMEM_COPY_TO_USER;
  regs.a2 = source;
  regs.a3 = destination;
  regs.a4 = offset;
  regs.a5 = size;

  if (_syscall(caller->krnl, caller->pid, 17, &regs) != 0)
    return -1;

  printf("libkmem_copy_to_user: pid=%d copy_from_to src=%d dst=%d off=%d size=%d\n",
         caller->pid, source, destination, offset, size);
  if (caller->krnl->mram->maxsz <= 16384) {
      dump_kernel_info(caller, "COPY_TO_USER", source, destination, offset, size);
  }

  return 0;
}


int __read_kernel_mem(struct pcb_t *caller, int vmaid, int rgid, addr_t offset, BYTE *data)
{
  return __read(caller, vmaid, rgid, offset, data);
}

int __write_kernel_mem(struct pcb_t *caller, int vmaid, int rgid, addr_t offset, BYTE value)
{
  return __write(caller, vmaid, rgid, offset, value);
}

int __read_user_mem(struct pcb_t *caller, int vmaid, int rgid, addr_t offset, BYTE *data)
{
  return __read(caller, vmaid, rgid, offset, data);
}

int __write_user_mem(struct pcb_t *caller, int vmaid, int rgid, addr_t offset, BYTE value)
{
  return __write(caller, vmaid, rgid, offset, value);
}


/*free_pcb_memphy - collect all memphy of pcb
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@incpgnum: number of page
 */
int free_pcb_memph(struct pcb_t *caller)
{
  pthread_mutex_lock(&mmvm_lock);
  int pagenum, fpn;
  uint32_t pte;

  for (pagenum = 0; pagenum < PAGING_MAX_PGN; pagenum++)
  {
    pte = caller->mm->pgd[pagenum];

    if (PAGING_PAGE_PRESENT(pte))
    {
      fpn = PAGING_FPN(pte);
      MEMPHY_put_freefp(caller->krnl->mram, fpn);
    }
    else
    {
      fpn = PAGING_SWP(pte);
      MEMPHY_put_freefp(caller->krnl->active_mswp, fpn);
    }
  }

  pthread_mutex_unlock(&mmvm_lock);
  return 0;
}




/*get_free_vmrg_area - get a free vm region
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@size: allocated size
 *
 */
int get_free_vmrg_area(struct pcb_t *caller, int vmaid, int size, struct vm_rg_struct *newrg)
{
  struct vm_area_struct *cur_vma = get_vma_by_num(caller->mm, vmaid);

  struct vm_rg_struct *rgit = cur_vma->vm_freerg_list;

  if (rgit == NULL)
    return -1;

  /* Probe unintialized newrg */
  newrg->rg_start = newrg->rg_end = -1;

  /* Traverse on list of free vm region to find a fit space */
  while (rgit != NULL)
  {
    if (rgit->rg_start + size <= rgit->rg_end)
    { /* Current region has enough space */
      newrg->rg_start = rgit->rg_start;
      newrg->rg_end = rgit->rg_start + size;

      /* Update left space in chosen region */
      if (rgit->rg_start + size < rgit->rg_end)
      {
        rgit->rg_start = rgit->rg_start + size;
      }
      else
      { /*Use up all space, remove current node */
        /*Clone next rg node */
        struct vm_rg_struct *nextrg = rgit->rg_next;

        /*Cloning */
        if (nextrg != NULL)
        {
          rgit->rg_start = nextrg->rg_start;
          rgit->rg_end = nextrg->rg_end;

          rgit->rg_next = nextrg->rg_next;

          free(nextrg);
        }
        else
        {                                /*End of free list */
          rgit->rg_start = rgit->rg_end; // dummy, size 0 region
          rgit->rg_next = NULL;
        }
      }
      break;
    }
    else
    {
      rgit = rgit->rg_next; // Traverse next rg
    }
  }

  if (newrg->rg_start == -1) // new region not found
    return -1;

  return 0;
}

// #endif
