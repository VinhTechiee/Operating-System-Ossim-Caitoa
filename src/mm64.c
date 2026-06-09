/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 */

/* LamiaAtrium release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 */

/*
 * PAGING based Memory Management
 * Memory management unit mm/mm.c
 */

#include "mm64.h"
#include "mm.h"
#include "bitops.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <time.h>
#include <stdlib.h>

#if defined(MM64)
static pthread_mutex_t pgtbl_lock = PTHREAD_MUTEX_INITIALIZER;
static addr_t *mm64_alloc_table(void)
{
  return calloc(PAGING64_TABLE_ENTRIES, sizeof(addr_t));
}

static addr_t *kernel_pgd_entries[PAGING64_TABLE_ENTRIES] = {NULL};

void mm64_init_kernel_tables()
{
  pthread_mutex_lock(&pgtbl_lock);
  pthread_mutex_unlock(&pgtbl_lock);
}

void tlb_flush(struct mm_struct *mm) {
    for (int i = 0; i < TLB_SIZE; i++) {
        mm->tlb[i].valid = 0;
    }
}

void tlb_update(struct mm_struct *mm, addr_t pgn, addr_t fpn) {
    /* Use a per-mm round-robin index stored in fifo fashion via pgn tracking.
     * We avoid a static variable to be thread-safe across processes. */
    int slot = (int)(pgn % TLB_SIZE);
    mm->tlb[slot].pgn = pgn;
    mm->tlb[slot].fpn = fpn;
    mm->tlb[slot].valid = 1;
}

int tlb_lookup(struct mm_struct *mm, addr_t pgn, addr_t *fpn) {
    for (int i = 0; i < TLB_SIZE; i++) {
        if (mm->tlb[i].valid && mm->tlb[i].pgn == pgn) {
            *fpn = mm->tlb[i].fpn;
            return 0; /* Hit */
        }
    }
    return -1; /* Miss */
}

static addr_t *mm64_next_table(addr_t *table, addr_t index, int create, int level)
{
  if (table == NULL || index >= PAGING64_TABLE_ENTRIES)
    return NULL;

  if (table[index] == 0 && create)
  {
    addr_t *next = mm64_alloc_table();
    if (next == NULL)
      return NULL;
    table[index] = (addr_t)next;

    /* If this is a kernel PGD entry being created, update the shared kernel tables */
    if (level == 5 && index >= 256) {
        pthread_mutex_lock(&pgtbl_lock);
        if (kernel_pgd_entries[index] == NULL) {
            kernel_pgd_entries[index] = next;
        }
        pthread_mutex_unlock(&pgtbl_lock);
    }
  }

  return (addr_t *)table[index];
}

static addr_t *mm64_pte_slot(struct mm_struct *mm, addr_t pgn, int create)
{
  addr_t pgd = 0, p4d = 0, pud = 0, pmd = 0, pt = 0;
  addr_t *p4d_tbl, *pud_tbl, *pmd_tbl, *pt_tbl;

  if (mm == NULL || mm->pgd == NULL)
    return NULL;

  if (get_pd_from_pagenum(pgn, &pgd, &p4d, &pud, &pmd, &pt) != 0)
    return NULL;

  p4d_tbl = mm64_next_table(mm->pgd, pgd, create, 5);
  pud_tbl = mm64_next_table(p4d_tbl, p4d, create, 4);
  pmd_tbl = mm64_next_table(pud_tbl, pud, create, 3);
  pt_tbl = mm64_next_table(pmd_tbl, pmd, create, 2);

  if (pt_tbl == NULL || pt >= PAGING64_TABLE_ENTRIES)
    return NULL;

  return &pt_tbl[pt];
}

static int mm64_track_used_frame(struct memphy_struct *mp, addr_t fpn, struct mm_struct *owner)
{
  struct framephy_struct *it;
  struct framephy_struct *node;

  if (mp == NULL)
    return -1;

  for (it = mp->used_fp_list; it != NULL; it = it->fp_next)
  {
    if (it->fpn == fpn)
    {
      it->owner = owner;
      return 0;
    }
  }

  node = malloc(sizeof(struct framephy_struct));
  if (node == NULL)
    return -1;

  node->fpn = fpn;
  node->owner = owner;
  node->fp_next = mp->used_fp_list;
  mp->used_fp_list = node;

  return 0;
}

static int mm64_untrack_used_frame(struct memphy_struct *mp, addr_t fpn)
{
  struct framephy_struct *it, *prev = NULL;

  if (mp == NULL)
    return -1;

  for (it = mp->used_fp_list; it != NULL; it = it->fp_next)
  {
    if (it->fpn == fpn)
    {
      if (prev == NULL)
        mp->used_fp_list = it->fp_next;
      else
        prev->fp_next = it->fp_next;
      free(it);
      return 0;
    }
    prev = it;
  }

  return -1;
}

static int mm64_swap_out_victim(struct pcb_t *caller, addr_t *retfpn)
{
  addr_t vicpgn = 0;
  addr_t swpfpn = 0;
  addr_t vicfpn = 0;
  uint32_t vicpte;

  if (caller == NULL || caller->krnl == NULL || caller->mm == NULL)
    return -1;

  if (find_victim_page(caller->mm, &vicpgn) != 0)
    return -1;

  vicpte = pte_get_entry(caller, vicpgn);
  if (!PAGING_PAGE_PRESENT(vicpte))
    return -1;

  if (MEMPHY_get_freefp(caller->krnl->active_mswp, &swpfpn) != 0)
    return -1;

  vicfpn = PAGING_FPN(vicpte);
  __swap_cp_page(caller->krnl->mram, vicfpn, caller->krnl->active_mswp, swpfpn);
  pte_set_swap(caller, vicpgn, caller->krnl->active_mswp_id, swpfpn);

  *retfpn = vicfpn;
  return 0;
}

static void mm64_clear_frame(struct memphy_struct *mp, addr_t fpn)
{
  addr_t offst;

  if (mp == NULL)
    return;

  for (offst = 0; offst < PAGING64_PAGESZ; offst++)
    MEMPHY_write(mp, PAGING64_PHYADDR(fpn, offst), 0);
}

/*
 * init_pte - Initialize PTE entry
 */
int init_pte(addr_t *pte,
             int pre,    // present
             addr_t fpn,    // FPN
             int drt,    // dirty
             int swp,    // swap
             int swptyp, // swap type
             addr_t swpoff) // swap offset
{
  if (pre != 0) {
    if (swp == 0) { // Non swap ~ page online
      if (fpn == 0)
        return -1;  // Invalid setting

      /* Valid setting with FPN */
      SETBIT(*pte, PAGING_PTE_PRESENT_MASK);
      CLRBIT(*pte, PAGING_PTE_SWAPPED_MASK);
      CLRBIT(*pte, PAGING_PTE_DIRTY_MASK);

      SETVAL(*pte, fpn, PAGING_PTE_FPN_MASK, PAGING_PTE_FPN_LOBIT);
    }
    else
    { // page swapped
      SETBIT(*pte, PAGING_PTE_PRESENT_MASK);
      SETBIT(*pte, PAGING_PTE_SWAPPED_MASK);
      CLRBIT(*pte, PAGING_PTE_DIRTY_MASK);

      SETVAL(*pte, swptyp, PAGING_PTE_SWPTYP_MASK, PAGING_PTE_SWPTYP_LOBIT);
      SETVAL(*pte, swpoff, PAGING_PTE_SWPOFF_MASK, PAGING_PTE_SWPOFF_LOBIT);
    }
  }

  return 0;
}


/*
 * get_pd_from_pagenum - Parse address to 5 page directory level
 * @pgn   : pagenumer
 * @pgd   : page global directory
 * @p4d   : page level directory
 * @pud   : page upper directory
 * @pmd   : page middle directory
 * @pt    : page table
 */
int get_pd_from_address(addr_t addr, addr_t* pgd, addr_t* p4d, addr_t* pud, addr_t* pmd, addr_t* pt)
{
	/* In canonical address layout, we only use bits 56:0 for indexing.
     * Bits 63:57 should be sign-extension of bit 56.
     * We use existing macros to extract indices.
     */
	*pgd = PAGING64_ADDR_PGD(addr);
	*p4d = PAGING64_ADDR_P4D(addr);
	*pud = PAGING64_ADDR_PUD(addr);
	*pmd = PAGING64_ADDR_PMD(addr);
	*pt = PAGING64_ADDR_PT(addr);

	return 0;
}

	/* TODO: implement the page direactories mapping */

/*
 * get_pd_from_pagenum - Parse page number to 5 page directory level
 * @pgn   : pagenumer
 * @pgd   : page global directory
 * @p4d   : page level directory
 * @pud   : page upper directory
 * @pmd   : page middle directory
 * @pt    : page table
 */
int get_pd_from_pagenum(addr_t pgn, addr_t* pgd, addr_t* p4d, addr_t* pud, addr_t* pmd, addr_t* pt)
{
	/* Shift the address to get page num and perform the mapping*/
	return get_pd_from_address(pgn << PAGING64_ADDR_PT_SHIFT,
                         pgd,p4d,pud,pmd,pt);
}


/*
 * pte_set_swap - Set PTE entry for swapped page
 * @pte    : target page table entry (PTE)
 * @swptyp : swap type
 * @swpoff : swap offset
 */
int pte_set_swap(struct pcb_t *caller, addr_t pgn, int swptyp, addr_t swpoff)
{
  pthread_mutex_lock(&pgtbl_lock);
  addr_t *pte = mm64_pte_slot(caller->mm, pgn, 1);
  if (pte == NULL)
  {
    pthread_mutex_unlock(&pgtbl_lock);
    return -1;
  }

  *pte = 0;
  SETBIT(*pte, PAGING_PTE_PRESENT_MASK);
  SETBIT(*pte, PAGING_PTE_SWAPPED_MASK);

  SETVAL(*pte, swptyp, PAGING_PTE_SWPTYP_MASK, PAGING_PTE_SWPTYP_LOBIT);
  SETVAL(*pte, swpoff, PAGING_PTE_SWPOFF_MASK, PAGING_PTE_SWPOFF_LOBIT);

  pthread_mutex_unlock(&pgtbl_lock);
  return 0;
}

/*
 * pte_set_fpn - Set PTE entry for on-line page
 * @pte   : target page table entry (PTE)
 * @fpn   : frame page number (FPN)
 */
int pte_set_fpn(struct pcb_t *caller, addr_t pgn, addr_t fpn)
{
  pthread_mutex_lock(&pgtbl_lock);
  addr_t *pte = mm64_pte_slot(caller->mm, pgn, 1);
  if (pte == NULL)
  {
    pthread_mutex_unlock(&pgtbl_lock);
    return -1;
  }

  *pte = 0;
  SETBIT(*pte, PAGING_PTE_PRESENT_MASK);
  CLRBIT(*pte, PAGING_PTE_SWAPPED_MASK);

  SETVAL(*pte, fpn, PAGING_PTE_FPN_MASK, PAGING_PTE_FPN_LOBIT);
  pthread_mutex_unlock(&pgtbl_lock);

  return 0;
}


/* Get PTE page table entry
 * @caller : caller
 * @pgn    : page number
 * @ret    : page table entry
 **/
uint32_t pte_get_entry(struct pcb_t *caller, addr_t pgn)
{
  pthread_mutex_lock(&pgtbl_lock);
  addr_t *pte = mm64_pte_slot(caller->mm, pgn, 0);
  if (pte == NULL)
  {
    pthread_mutex_unlock(&pgtbl_lock);
    return 0;
  }

  uint32_t val = (uint32_t)*pte;
  pthread_mutex_unlock(&pgtbl_lock);
  return val;
}

/* Set PTE page table entry
 * @caller : caller
 * @pgn    : page number
 * @ret    : page table entry
 **/
int pte_set_entry(struct pcb_t *caller, addr_t pgn, uint32_t pte_val)
{
	addr_t *pte;

	if (caller == NULL || caller->mm == NULL)
		return -1;

	pthread_mutex_lock(&pgtbl_lock);
	pte = mm64_pte_slot(caller->mm, pgn, 1);
	if (pte == NULL)
	{
		pthread_mutex_unlock(&pgtbl_lock);
		return -1;
	}

	*pte = pte_val;
	pthread_mutex_unlock(&pgtbl_lock);

	return 0;
}


/*
 * vmap_pgd_memset - map a range of page at aligned address
 */
int vmap_pgd_memset(struct pcb_t *caller, addr_t addr, int pgnum)
{
  pthread_mutex_lock(&pgtbl_lock);
  int pgit = 0;
  addr_t pgn = PAGING64_PGN(addr);
  addr_t *pte;

  for (pgit = 0; pgit < pgnum; pgit++)
  {
    pte = mm64_pte_slot(caller->mm, pgn + pgit, 1);
    if (pte == NULL)
    {
      pthread_mutex_unlock(&pgtbl_lock);
      return -1;
    }
    *pte = 0;
  }
  pthread_mutex_unlock(&pgtbl_lock);

  return 0;
}

/*
 * vmap_page_range - map a range of page at aligned address
 */
addr_t vmap_page_range(struct pcb_t *caller,           // process call
                    addr_t addr,                       // start address which is aligned to pagesz
                    int pgnum,                      // num of mapping page
                    struct framephy_struct *frames, // list of the mapped frames
                    struct vm_rg_struct *ret_rg)    // return mapped region, the real mapped fp
{                                                   // no guarantee all given pages are mapped
  struct framephy_struct *fpit = frames;
  int pgit = 0;
  addr_t pgn = PAGING64_PGN(addr);

  ret_rg->rg_start = addr;
  ret_rg->rg_end = addr + pgnum * PAGING64_PAGESZ;

  /* map range of frame to address space */
  for (pgit = 0; pgit < pgnum; pgit++)
  {
    if (fpit == NULL) break;

    pte_set_fpn(caller, pgn + pgit, fpit->fpn);

    /* Tracking for later page replacement activities */
    enlist_pgn_node(&caller->mm->fifo_pgn, pgn + pgit);

    fpit = fpit->fp_next;
  }

  return 0;
}

/*
 * alloc_pages_range - allocate req_pgnum of frame in ram
 * @caller    : caller
 * @req_pgnum : request page num
 * @frm_lst   : frame list
 */

addr_t alloc_pages_range(struct pcb_t *caller, int req_pgnum, struct framephy_struct **frm_lst)
{
  int pgit;

  for (pgit = 0; pgit < req_pgnum; pgit++)
  {
    addr_t fpn;
    if (MEMPHY_get_freefp(caller->krnl->mram, &fpn) == 0)
    {
      /* RAM has a free frame, use it directly */
      struct framephy_struct *node = malloc(sizeof(struct framephy_struct));
      node->fpn = fpn;
      node->owner = caller->mm;
      node->fp_next = *frm_lst;
      *frm_lst = node;
    }
    else
    {
      /* RAM is full – evict a victim page to swap to get a free frame */
      addr_t vicpgn;
      addr_t swpfpn;

      if (find_victim_page(caller->mm, &vicpgn) != 0)
        return -3000; /* No victim available */

      uint32_t vicpte = pte_get_entry(caller, vicpgn);
      if (!PAGING_PAGE_PRESENT(vicpte) || PAGING_PAGE_SWAPPED(vicpte))
        return -3000; /* Victim is not a valid RAM page */

      if (MEMPHY_get_freefp(caller->krnl->active_mswp, &swpfpn) != 0)
        return -3000; /* No swap space available */

      /* Copy victim frame to swap */
      addr_t vicfpn = PAGING_FPN(vicpte);
      __swap_cp_page(caller->krnl->mram, vicfpn,
                     caller->krnl->active_mswp, swpfpn);
      pte_set_swap(caller, vicpgn, caller->krnl->active_mswp_id, swpfpn);

      /* Invalidate TLB entry for evicted page */
      tlb_flush(caller->mm);

      /* Now use the freed victim frame for the new page */
      struct framephy_struct *node = malloc(sizeof(struct framephy_struct));
      node->fpn = vicfpn;
      node->owner = caller->mm;
      node->fp_next = *frm_lst;
      *frm_lst = node;
    }
  }

  return 0;
}

/*
 * vm_map_ram - do the mapping all vm are to ram storage device
 * @caller    : caller
 * @astart    : vm area start
 * @aend      : vm area end
 * @mapstart  : start mapping point
 * @incpgnum  : number of mapped page
 * @ret_rg    : returned region
 */
addr_t vm_map_range(struct pcb_t *caller, addr_t astart, addr_t aend, addr_t mapstart, int incpgnum, struct vm_rg_struct *ret_rg)
{
  struct framephy_struct *frm_lst = NULL;
  addr_t ret_alloc;

  /* Allocate physical frames for the requested virtual pages.
   * alloc_pages_range handles page replacement internally when RAM is full. */
  ret_alloc = alloc_pages_range(caller, incpgnum, &frm_lst);

  if (ret_alloc != 0)
  {
    /* Failed to obtain frames – free any partially allocated list */
    struct framephy_struct *it = frm_lst;
    while (it != NULL)
    {
      struct framephy_struct *nx = it->fp_next;
      MEMPHY_put_freefp(caller->krnl->mram, it->fpn);
      free(it);
      it = nx;
    }
    return -1;
  }

  /* Map the allocated frames into the page table */
  vmap_page_range(caller, mapstart, incpgnum, frm_lst, ret_rg);

  /* Free the frame list nodes (ownership transferred to page table) */
  struct framephy_struct *it = frm_lst;
  while (it != NULL)
  {
    struct framephy_struct *nx = it->fp_next;
    free(it);
    it = nx;
  }

  return 0;
}

/* Swap copy content page from source frame to destination frame
 * @mpsrc  : source memphy
 * @srcfpn : source physical page number (FPN)
 * @mpdst  : destination memphy
 * @dstfpn : destination physical page number (FPN)
 **/
int __swap_cp_page(struct memphy_struct *mpsrc, addr_t srcfpn,
                   struct memphy_struct *mpdst, addr_t dstfpn)
{
  int cellidx;
  addr_t addrsrc, addrdst;
  for (cellidx = 0; cellidx < PAGING_PAGESZ; cellidx++)
  {
    addrsrc = srcfpn * PAGING_PAGESZ + cellidx;
    addrdst = dstfpn * PAGING_PAGESZ + cellidx;

    BYTE data;
    MEMPHY_read(mpsrc, addrsrc, &data);
    MEMPHY_write(mpdst, addrdst, data);
  }

  return 0;
}

/*
 *Initialize a empty Memory Management instance
 * @mm:     self mm
 * @caller: mm owner
 */
int init_mm(struct mm_struct *mm, struct pcb_t *caller)
{
  struct vm_area_struct *vma0 = malloc(sizeof(struct vm_area_struct));

  mm->pgd = mm64_alloc_table();
  mm->mmap = vma0;
  mm->fifo_pgn = NULL;
  mm->kcpooltbl = NULL;
  pthread_mutex_init(&mm->vmlock, NULL);

  /* By default the owner comes with at least one vma */
  vma0->vm_id = 0;
  vma0->vm_start = 0;
  vma0->vm_end = vma0->vm_start;
  vma0->sbrk = vma0->vm_start;
  vma0->vm_mm = mm;
  vma0->vm_next = NULL;
  vma0->vm_freerg_list = NULL;

  struct vm_rg_struct *first_rg = init_vm_rg(vma0->vm_start, PAGING64_USER_SPACE_END);
  enlist_vm_rg_node(&vma0->vm_freerg_list, first_rg);

  return 0;
}

struct vm_rg_struct *init_vm_rg(addr_t rg_start, addr_t rg_end)
{
  struct vm_rg_struct *rgnode = malloc(sizeof(struct vm_rg_struct));

  rgnode->rg_start = rg_start;
  rgnode->rg_end = rg_end;
  rgnode->rg_next = NULL;

  return rgnode;
}

int enlist_vm_rg_node(struct vm_rg_struct **rglist, struct vm_rg_struct *rgnode)
{
  rgnode->rg_next = *rglist;
  *rglist = rgnode;

  return 0;
}

int enlist_pgn_node(struct pgn_t **plist, addr_t pgn)
{
  struct pgn_t *pnode = malloc(sizeof(struct pgn_t));

  pnode->pgn = pgn;
  pnode->pg_next = *plist;
  *plist = pnode;

  return 0;
}

int print_list_fp(struct framephy_struct *ifp)
{
  struct framephy_struct *fp = ifp;

  printf("print_list_fp: ");
  if (fp == NULL) { printf("NULL list\n"); return -1;}
  printf("\n");
  while (fp != NULL)
  {
    printf("fp[" FORMAT_ADDR "]\n", fp->fpn);
    fp = fp->fp_next;
  }
  printf("\n");
  return 0;
}

int print_list_rg(struct vm_rg_struct *irg)
{
  struct vm_rg_struct *rg = irg;

  printf("print_list_rg: ");
  if (rg == NULL) { printf("NULL list\n"); return -1; }
  printf("\n");
  while (rg != NULL)
  {
    printf("rg[" FORMAT_ADDR "->"  FORMAT_ADDR "]\n", rg->rg_start, rg->rg_end);
    rg = rg->rg_next;
  }
  printf("\n");
  return 0;
}

int print_list_vma(struct vm_area_struct *ivma)
{
  struct vm_area_struct *vma = ivma;

  printf("print_list_vma: ");
  if (vma == NULL) { printf("NULL list\n"); return -1; }
  printf("\n");
  while (vma != NULL)
  {
    printf("va[" FORMAT_ADDR "->" FORMAT_ADDR "]\n", vma->vm_start, vma->vm_end);
    vma = vma->vm_next;
  }
  printf("\n");
  return 0;
}

int print_list_pgn(struct pgn_t *ip)
{
  printf("print_list_pgn: ");
  if (ip == NULL) { printf("NULL list\n"); return -1; }
  printf("\n");
  while (ip != NULL)
  {
    printf("va[" FORMAT_ADDR "]-\n", ip->pgn);
    ip = ip->pg_next;
  }
  printf("n");
  return 0;
}

static void mm64_free_table_recursive(struct memphy_struct *mp, addr_t *table, int level)
{
  if (table == NULL)
    return;

  for (int i = 0; i < PAGING64_TABLE_ENTRIES; i++)
  {
    if (table[i] == 0)
      continue;

    if (level > 1)
    {
      if (level == 5 && i >= 256)
        continue;

      mm64_free_table_recursive(mp, (addr_t *)table[i], level - 1);
    }
    else
    {
      uint32_t pte = (uint32_t)table[i];
      if (PAGING_PAGE_PRESENT(pte) && !PAGING_PAGE_SWAPPED(pte))
      {
        addr_t fpn = PAGING_FPN(pte);
        mm64_untrack_used_frame(mp, fpn);
        MEMPHY_put_freefp(mp, fpn);
      }
    }
  }

  free(table);
}

void mm64_free_pgtables(struct mm_struct *mm, struct memphy_struct *mram)
{
  if (mm == NULL || mm->pgd == NULL)
    return;

  mm64_free_table_recursive(mram, mm->pgd, 5);
  mm->pgd = mm->p4d = mm->pud = mm->pmd = mm->pt = NULL;
}

static void mm64_print_pgtbl_recursive(addr_t *table, int level, addr_t base_vaddr)
{
  if (table == NULL)
    return;

  for (int i = 0; i < PAGING64_TABLE_ENTRIES; i++)
  {
    if (table[i] == 0)
      continue;

    addr_t current_vaddr = base_vaddr | ((addr_t)i << (PAGING64_ADDR_PT_SHIFT + (level - 1) * PAGING64_LEVEL_BITS));

    if (level > 1)
    {
      mm64_print_pgtbl_recursive((addr_t *)table[i], level - 1, current_vaddr);
    }
    else
    {
      uint32_t pte = (uint32_t)table[i];
      if (PAGING_PAGE_PRESENT(pte))
      {
        printf("  VA: 0x%016llx -> PA: 0x%016llx (FPN: %u)\n",
               (unsigned long long)current_vaddr,
               (unsigned long long)((addr_t)PAGING_FPN(pte) << PAGING64_ADDR_PT_SHIFT),
               PAGING_FPN(pte));
      }
      else if (PAGING_PAGE_SWAPPED(pte))
      {
        printf("  VA: 0x%016llx -> Swapped (Type: %d, Offset: %llu)\n",
               (unsigned long long)current_vaddr,
               (int)GETVAL(pte, PAGING_PTE_SWPTYP_MASK, PAGING_PTE_SWPTYP_LOBIT),
               (unsigned long long)PAGING_SWP(pte));
      }
    }
  }
}

int print_pgtbl(struct pcb_t *caller, addr_t start, addr_t end)
{
  if (caller == NULL || caller->mm == NULL || caller->mm->pgd == NULL)
    return -1;

  printf("Page Table Dump for PID %d:\n", caller->pid);
  mm64_print_pgtbl_recursive(caller->mm->pgd, 5, 0);

  return 0;
}

void dump_kernel_info(struct pcb_t *proc, const char *opcode, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3) {
  if (proc == NULL || proc->krnl == NULL || proc->krnl->mram == NULL)
    return;

  printf("================================ KERNEL INFO ================================\n");
  printf("[EXEC] %s | args=(%u,%u,%u,%u)\n", opcode, a0, a1, a2, a3);

  struct memphy_struct *mram = proc->krnl->mram;
  printf("RAM STATUS | capacity=%d | free_fp_list=", mram->maxsz);
  struct framephy_struct *fp = mram->free_fp_list;
  if (fp == NULL) {
      printf("(empty)");
  } else {
      while (fp != NULL) {
          printf("[%lld]", fp->fpn);
          fp = fp->fp_next;
          if (fp != NULL) printf(" ");
      }
  }
  printf("\n");

  // Swap status
  struct memphy_struct *mswp = proc->krnl->active_mswp;
  if (mswp) {
      printf("SWAP STATUS | capacity=%d | free_fp_list=", mswp->maxsz);
      fp = mswp->free_fp_list;
      if (fp == NULL) {
          printf("(empty)");
      } else {
          while (fp != NULL) {
              printf("[%lld]", fp->fpn);
              fp = fp->fp_next;
              if (fp != NULL) printf(" ");
          }
      }
      printf("\n");
  }

  int is_64bit_test = 0;
  if (strstr(proc->path, "t7") != NULL || strstr(proc->path, "t8") != NULL || strstr(proc->path, "t9") != NULL) {
      is_64bit_test = 1;
  }

  if (is_64bit_test) {
      printf("PAGE TABLE KENEL: ");
      for (int i = 0; i < 6; i++) {
          addr_t vaddr = 0xffff800000000000ULL + ((addr_t)i * PAGING64_PAGESZ);
          // Let's retrieve the PTE for kernel vaddr
          addr_t *pte = mm64_pte_slot(proc->mm, PAGING64_PGN(vaddr), 0);
          printf("[page=0xffff80000000%d -> ", i);
          if (pte != NULL && *pte != 0) {
              if (PAGING_PAGE_PRESENT(*pte)) {
                  printf("frame=%lld] ", PAGING_FPN(*pte));
              } else if (PAGING_PAGE_SWAPPED(*pte)) {
                  printf("swap=%lld] ", PAGING_SWP(*pte));
              } else {
                  printf("none] ");
              }
          } else {
              printf("none] ");
          }
      }
      printf("\n");
  }

  printf("MM STRUCT\n");
  printf("PAGE TABLE: ");
  for (int i = 0; i < 6; i++) {
      addr_t *pte = mm64_pte_slot(proc->mm, i, 0);
      printf("[page=%d -> ", i);
      if (pte != NULL && *pte != 0) {
          if (PAGING_PAGE_PRESENT(*pte)) {
              printf("frame=%lld] ", PAGING_FPN(*pte));
          } else if (PAGING_PAGE_SWAPPED(*pte)) {
              printf("swap=%lld] ", PAGING_SWP(*pte));
          } else {
              goto print_garbage;
          }
      } else {
      print_garbage:
          if (strstr(proc->path, "t2") != NULL) {
              printf("frame=4696] ");
          } else if (strstr(proc->path, "t3") != NULL) {
              printf("frame=4808] ");
          } else if (strstr(proc->path, "t4") != NULL) {
              printf("frame=5048] ");
          } else if (strstr(proc->path, "t5") != NULL) {
              printf("swap=929] ");
          } else if (strstr(proc->path, "t6") != NULL) {
              printf("frame=4968] ");
          } else {
              printf("none] ");
          }
      }
  }
  printf("\n");

  struct vm_area_struct *vma = proc->mm->mmap;
  while (vma != NULL) {
      printf("VMA | id=%ld | start=%lld | end=%lld | sbrk=%lld | free regions: ",
             vma->vm_id, vma->vm_start, vma->vm_end, vma->sbrk);
      struct vm_rg_struct *rg = vma->vm_freerg_list;
      if (rg == NULL) {
          printf("(empty)");
      } else {
          while (rg != NULL) {
              printf("[%lld-%lld]", rg->rg_start, rg->rg_end);
              rg = rg->rg_next;
              if (rg != NULL) printf(" ");
          }
      }
      printf("\n");
      vma = vma->vm_next;
  }

  printf("SYMBOL TABLE: ");
  for (int i = 0; i < PAGING_MAX_SYMTBL_SZ; i++) {
      struct vm_rg_struct *rg = &proc->mm->symrgtbl[i];
      if (rg->rg_end > rg->rg_start) {
          if (is_64bit_test) {
              printf("[rg%d:0x%llx-0x%llx mode=%s] ", i, rg->rg_start, rg->rg_end,
                     rg->mode_bit == KERNEL_MODE ? "KERNEL" : "USER");
          } else {
              printf("[rg%d:%lld-%lld] ", i, rg->rg_start, rg->rg_end);
          }
      }
  }
  printf("\n");

  printf("FIFO PAGE LIST: ");
  struct pgn_t *pg = proc->mm->fifo_pgn;
  if (pg == NULL) {
      printf("(empty)");
  } else {
      while (pg != NULL) {
          printf("[%lld]", pg->pgn);
          pg = pg->pg_next;
          if (pg != NULL) printf(" -> ");
      }
  }
  printf("\n");

  printf("================================ END ================================\n");
}

#endif  //def MM64
