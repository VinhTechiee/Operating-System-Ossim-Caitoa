/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 */

/* LamiaAtrium release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 */

#include "queue.h"
#include "sched.h"
#include <pthread.h>
#include "mm64.h"

#include <stdlib.h>
#include <stdio.h>
static struct queue_t ready_queue;
static struct queue_t run_queue;
static pthread_mutex_t queue_lock;

static struct queue_t running_list;
#ifdef MLQ_SCHED
static struct queue_t mlq_ready_queue[MAX_PRIO];
static int slot[MAX_PRIO];

static void reset_mlq_slot(void)
{
	int i;

	for (i = 0; i < MAX_PRIO; i++)
		slot[i] = MAX_PRIO - i;
}

static int get_mlq_prio(struct pcb_t *proc)
{
	if (proc->prio >= MAX_PRIO)
		return MAX_PRIO - 1;

	return proc->prio;
}
#endif

int queue_empty(void) {
#ifdef MLQ_SCHED
	unsigned long prio;
	for (prio = 0; prio < MAX_PRIO; prio++)
		if(!empty(&mlq_ready_queue[prio]))
			return -1;
#endif
	return (empty(&ready_queue) && empty(&run_queue));
}

void init_scheduler(void) {
#ifdef MLQ_SCHED
    int i ;

	for (i = 0; i < MAX_PRIO; i ++) {
		mlq_ready_queue[i].size = 0;
	}
	reset_mlq_slot();
#endif
	ready_queue.size = 0;
	run_queue.size = 0;
	running_list.size = 0;
	pthread_mutex_init(&queue_lock, NULL);
}

#ifdef MLQ_SCHED
/*
 *  Stateful design for routine calling
 *  based on the priority and our MLQ policy
 *  We implement stateful here using transition technique
 *  State representation   prio = 0 .. MAX_PRIO, curr_slot = 0..(MAX_PRIO - prio)
 */
struct pcb_t * get_mlq_proc(void) {
	struct pcb_t * proc = NULL;
	int prio;
	int has_proc;

	while (1) {
		has_proc = 0;
		for (prio = 0; prio < MAX_PRIO; prio++) {
			pthread_mutex_lock(&queue_lock);
			if (!empty(&mlq_ready_queue[prio])) {
				has_proc = 1;
			}

			if (slot[prio] > 0 && !empty(&mlq_ready_queue[prio])) {
				proc = dequeue(&mlq_ready_queue[prio]);
				slot[prio]--;
				if (proc != NULL) {
					enqueue(&running_list, proc);
				}
				pthread_mutex_unlock(&queue_lock);
				return proc;
			}
			pthread_mutex_unlock(&queue_lock);
		}

		if (!has_proc)
			break;

		pthread_mutex_lock(&queue_lock);
		reset_mlq_slot();
		pthread_mutex_unlock(&queue_lock);
	}

	return NULL;
}

void put_mlq_proc(struct pcb_t * proc) {
	int prio = get_mlq_prio(proc);

	proc->krnl->ready_queue = &ready_queue;
	proc->krnl->mlq_ready_queue = mlq_ready_queue;
	proc->krnl->running_list = &running_list;

	pthread_mutex_lock(&queue_lock);
	purgequeue(&running_list, proc);
	enqueue(&mlq_ready_queue[prio], proc);
	pthread_mutex_unlock(&queue_lock);
}

void finish_proc(struct pcb_t * proc) {
	pthread_mutex_lock(&queue_lock);
	purgequeue(&running_list, proc);
	pthread_mutex_unlock(&queue_lock);
}

void add_mlq_proc(struct pcb_t * proc) {
	int prio = get_mlq_prio(proc);

	proc->krnl->ready_queue = &ready_queue;
	proc->krnl->mlq_ready_queue = mlq_ready_queue;
	proc->krnl->running_list = &running_list;

	pthread_mutex_lock(&queue_lock);
	enqueue(&mlq_ready_queue[prio], proc);
	pthread_mutex_unlock(&queue_lock);
}

struct pcb_t * get_proc(void) {
	return get_mlq_proc();
}

void put_proc(struct pcb_t * proc) {
	return put_mlq_proc(proc);
}

void add_proc(struct pcb_t * proc) {
	return add_mlq_proc(proc);
}
#else
struct pcb_t * get_proc(void) {
	struct pcb_t * proc = NULL;

	pthread_mutex_lock(&queue_lock);
	if (!empty(&ready_queue))
		proc = dequeue(&ready_queue);
	else if (!empty(&run_queue))
		proc = dequeue(&run_queue);

	if (proc != NULL)
		enqueue(&running_list, proc);

	pthread_mutex_unlock(&queue_lock);

	return proc;
}

void put_proc(struct pcb_t * proc) {
	proc->krnl->ready_queue = &ready_queue;
	proc->krnl->running_list = &running_list;

	pthread_mutex_lock(&queue_lock);
	purgequeue(&running_list, proc);
	enqueue(&run_queue, proc);
	pthread_mutex_unlock(&queue_lock);
}

void finish_proc(struct pcb_t * proc) {
	pthread_mutex_lock(&queue_lock);
	purgequeue(&running_list, proc);
	pthread_mutex_unlock(&queue_lock);
}

void add_proc(struct pcb_t * proc) {
	proc->krnl->ready_queue = &ready_queue;
	proc->krnl->running_list = &running_list;

	pthread_mutex_lock(&queue_lock);
	enqueue(&ready_queue, proc);
	pthread_mutex_unlock(&queue_lock);
}
#endif

struct pcb_t * get_pcb_by_pid(uint32_t pid) {
	int i;
	pthread_mutex_lock(&queue_lock);

	for (i = 0; i < running_list.size; i++) {
		if (running_list.proc[i]->pid == pid) {
			pthread_mutex_unlock(&queue_lock);
			return running_list.proc[i];
		}
	}

	for (i = 0; i < ready_queue.size; i++) {
		if (ready_queue.proc[i]->pid == pid) {
			pthread_mutex_unlock(&queue_lock);
			return ready_queue.proc[i];
		}
	}

#ifdef MLQ_SCHED
	int prio;
	for (prio = 0; prio < MAX_PRIO; prio++) {
		for (i = 0; i < mlq_ready_queue[prio].size; i++) {
			if (mlq_ready_queue[prio].proc[i]->pid == pid) {
				pthread_mutex_unlock(&queue_lock);
				return mlq_ready_queue[prio].proc[i];
			}
		}
	}
#endif

	pthread_mutex_unlock(&queue_lock);
	return NULL;
}

void free_pcb(struct pcb_t *proc) {
	if (proc == NULL) return;

	if (proc->code) {
		if (proc->code->text) free(proc->code->text);
		free(proc->code);
	}

	if (proc->page_table) free(proc->page_table);

#ifdef MM_PAGING
	if (proc->mm) {
#ifdef MM64
		mm64_free_pgtables(proc->mm, proc->krnl->mram);
#else
		if (proc->mm->pgd) free(proc->mm->pgd);
#endif
		struct vm_area_struct *vma = proc->mm->mmap;
		while (vma) {
			struct vm_area_struct *next_vma = vma->vm_next;
			struct vm_rg_struct *rg = vma->vm_freerg_list;
			while (rg) {
				struct vm_rg_struct *next_rg = rg->rg_next;
				free(rg);
				rg = next_rg;
			}
			free(vma);
			vma = next_vma;
		}

		struct pgn_t *pgn = proc->mm->fifo_pgn;
		while (pgn) {
			struct pgn_t *next_pgn = pgn->pg_next;
			free(pgn);
			pgn = next_pgn;
		}

		free(proc->mm);
	}
#endif
	free(proc);
}


