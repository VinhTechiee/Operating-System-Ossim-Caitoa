/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 */

/* Caitoa release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 */

#include "common.h"
#include "os-mm.h"
#include "syscall.h"
#include "libmem.h"
#include "queue.h"
#include <stdlib.h>

#include "mm.h"

static struct pcb_t *find_running_proc(struct krnl_t *krnl, uint32_t pid)
{
	if (krnl == NULL || krnl->running_list == NULL)
		return NULL;

	for (int i = 0; i < krnl->running_list->size; i++) {
		struct pcb_t *proc = krnl->running_list->proc[i];
		if (proc != NULL && proc->pid == pid)
			return proc;
	}

	return NULL;
}

int __sys_memmap(struct krnl_t *krnl, uint32_t pid, struct sc_regs* regs)
{
   int memop = regs->a1;
   BYTE value;
    struct pcb_t *caller = find_running_proc(krnl, pid);

    if (caller == NULL)
        return -1;

   /*
    * @bksysnet: Please note in the dual spacing design
    *            syscall implementations are in kernel space.
    */

   /* TODO: Traverse proclist to terminate the proc
    *       stcmp to check the process match proc_name
    */
//	struct queue_t *running_list = krnl->running_list;

    /* TODO Maching and marking the process */
    /* user process are not allowed to access directly pcb in kernel space of syscall */
    //....
	
   switch (memop) {
   case SYSMEM_MAP_OP:
            /* Reserved process case*/
			vmap_pgd_memset(caller, regs->a2, regs->a3);
            break;
   case SYSMEM_INC_OP:
            inc_vma_limit(caller, regs->a2, regs->a3);
            break;
   case SYSMEM_SWP_OP:
            __mm_swap_page(caller, regs->a2, regs->a3);
            break;
   case SYSMEM_IO_READ:
            MEMPHY_read(caller->krnl->mram, regs->a2, &value);
            regs->a3 = value;
            break;
   case SYSMEM_IO_WRITE:
            MEMPHY_write(caller->krnl->mram, regs->a2, regs->a3);
            break;
   case SYSMEM_KMALLOC:
            __kmalloc(caller, regs->a2, regs->a3, (addr_t*)&regs->a4);
            break;
   case SYSMEM_KCACHE_CREATE:
            __kmem_cache_pool_create(caller, regs->a2, regs->a3);
            break;
   case SYSMEM_KCACHE_ALLOC:
            __kmem_cache_alloc(caller, regs->a2, (addr_t*)&regs->a3);
            break;
   case SYSMEM_COPY_FROM_USER:
            __kmem_copy_from_user(caller, regs->a2, regs->a3, regs->a4, regs->a5);
            break;
   case SYSMEM_COPY_TO_USER:
            __kmem_copy_to_user(caller, regs->a2, regs->a3, regs->a4, regs->a5);
            break;
   default:
            printf("Memop code: %d\n", memop);
            break;
   }
   
   return 0;
}


