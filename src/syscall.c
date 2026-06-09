/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 */

/* Caitoa release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 */

#include "syscall.h"
#include "common.h"
#include "queue.h"

#define __SYSCALL(nr, sym) extern int __##sym(struct krnl_t*, uint32_t,struct sc_regs*);
#include "syscalltbl.lst"
#undef  __SYSCALL

/*
 * The sys_call_table[] is used for system calls, but to know the system
 * call address.
 */
#define __SYSCALL(nr, sym) #nr "-" #sym,
const char* sys_call_table[] = {
#include "syscalltbl.lst"
};
#undef  __SYSCALL
const int syscall_table_size = sizeof(sys_call_table)/sizeof(char*);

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

int __sys_ni_syscall(struct krnl_t *krnl, struct sc_regs *regs)
{
	(void)krnl;
	(void)regs;

	return -1;
}

#define __SYSCALL(nr, sym) case nr: return __##sym(krnl,pid,regs);
int _syscall(struct krnl_t *krnl, uint32_t pid, uint32_t nr, struct sc_regs* regs)
{
	struct pcb_t *caller;

	if (krnl == NULL || regs == NULL)
		return -1;

	caller = find_running_proc(krnl, pid);
	if (caller == NULL || caller->mode != KERNEL_MODE)
		return -1;

	switch (nr) {
	#include "syscalltbl.lst"
	default: return __sys_ni_syscall(krnl, regs);
	}
};

