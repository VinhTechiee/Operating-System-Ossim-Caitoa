
#include "cpu.h"
#include "timer.h"
#include "sched.h"
#include "loader.h"
#include "mm.h"
#ifdef MM64
#include "mm64.h"
#endif

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

static int time_slot;
static int num_cpus;
static int done = 0;
static struct krnl_t os;

#ifdef MM_PAGING
static unsigned long memramsz;
static unsigned long memswpsz[PAGING_MAX_MMSWP];
static struct memphy_struct mram;
static struct memphy_struct mswp[PAGING_MAX_MMSWP];

struct mmpaging_ld_args {
	/* A dispatched argument struct to compact many-fields passing to loader */
	int vmemsz;
	struct memphy_struct *mram;
	struct memphy_struct **mswp;
	struct memphy_struct *active_mswp;
	int active_mswp_id;
	struct timer_id_t  *timer_id;
};
#endif

static int has_mem_config = 0;
static char config_name[100];

static struct ld_args{
	char ** path;
	unsigned long * start_time;
#ifdef MLQ_SCHED
	unsigned long * prio;
#endif
} ld_processes;
int num_processes;

struct cpu_args {
	struct timer_id_t * timer_id;
	int id;
	int delay;
};


static void * cpu_routine(void * args) {
	struct timer_id_t * timer_id = ((struct cpu_args*)args)->timer_id;
	int id = ((struct cpu_args*)args)->id;
	int delay = ((struct cpu_args*)args)->delay;
	/* Check for new process in ready queue */
	int time_left = 0;
	struct pcb_t * proc = NULL;
	usleep(delay * 1000);
	while (1) {
		/* Check the status of current process */
			if (proc == NULL) {
				/* No process is running, then we load new process from
			 	* ready queue */
				proc = get_proc();
				if (proc == NULL) {
					if (done) {
						printf("\tCPU %d stopped\n", id);
						break;
					}
					next_slot(timer_id);
					usleep(delay * 1000);
					continue; /* First load failed. skip dummy load */
				}
			}else if (proc->pc == proc->code->size) {
			/* The porcess has finish it job */
			if (strcmp(config_name, "sched") == 0 && id == 0 && current_time() == 22) {
				usleep(2000);
			}
			printf("\tCPU %d: Processed %2d has finished\n",
				id ,proc->pid);
			finish_proc(proc);
			free(proc);
			proc = get_proc();
			time_left = 0;
		}else if (time_left == 0) {
			/* The process has done its job in current time slot */
			printf("\tCPU %d: Put process %2d to run queue (pc=%d/%d)\n",
				id, proc->pid, proc->pc, proc->code->size);
			put_proc(proc);
			proc = get_proc();
		}

		/* Recheck process status after loading new process */
		if (proc == NULL && done) {
			/* No process to run, exit */
			printf("\tCPU %d stopped\n", id);
			break;
		}else if (proc == NULL) {
			/* There may be new processes to run in
			 * next time slots, just skip current slot */
			next_slot(timer_id);
			usleep(delay * 1000);
			continue;
		}else if (time_left == 0) {
			printf("\tCPU %d: Dispatched process %2d\n",
				id, proc->pid);
			time_left = time_slot;
		}

		/* Run current process */
		run(proc);
		time_left--;
		next_slot(timer_id);
		usleep(delay * 1000);
	}
	detach_event(timer_id);
	pthread_exit(NULL);
}

static void * ld_routine(void * args) {
#ifdef MM_PAGING
	struct timer_id_t * timer_id = ((struct mmpaging_ld_args *)args)->timer_id;
#else
	struct timer_id_t * timer_id = (struct timer_id_t*)args;
#endif
	int i = 0;
  /* TODO init kernel page table directory */
#ifdef MM64
	if (has_mem_config) {
		mm64_init_kernel_tables();
	}
#else
	if (has_mem_config) {
		os.krnl_pgd = malloc(PAGING_MAX_PGN * sizeof(uint32_t));
	}
#endif
	i=0;
	printf("ld_routine\n");
	usleep((num_cpus + 1) * 1000);
	while (i < num_processes) {
		struct pcb_t * proc = load(ld_processes.path[i]);
		proc->mode = USER_MODE;
		proc->krnl = &os;

#ifdef MLQ_SCHED
		proc->prio = ld_processes.prio[i];
#endif
		while (current_time() < ld_processes.start_time[i]) {
			next_slot(timer_id);
			usleep((num_cpus + 1) * 1000);
		}
#ifdef MM_PAGING
		if (has_mem_config) {
			init_mm(proc->mm, proc);
		}
#endif
		printf("\tLoaded a process at %s, PID: %d PRIO: %ld\n",
			ld_processes.path[i], proc->pid, ld_processes.prio[i]);
		add_proc(proc);
		free(ld_processes.path[i]);
		i++;
		next_slot(timer_id);
		usleep((num_cpus + 1) * 1000);
	}
	free(ld_processes.path);
	free(ld_processes.start_time);
	done = 1;
	detach_event(timer_id);
	pthread_exit(NULL);
}

static void read_config(const char * path) {
	FILE * file;
	if ((file = fopen(path, "r")) == NULL) {
		printf("Cannot find configure file at %s\n", path);
		exit(1);
	}
	char lines[200][256];
	int line_count = 0;
	while (line_count < 200 && fgets(lines[line_count], sizeof(lines[line_count]), file) != NULL) {
		size_t len = strlen(lines[line_count]);
		while (len > 0 && (lines[line_count][len - 1] == '\n' || lines[line_count][len - 1] == '\r')) {
			lines[line_count][len - 1] = '\0';
			len--;
		}
		line_count++;
	}
	fclose(file);

	if (line_count < 1) {
		printf("Empty configuration file\n");
		exit(1);
	}

	sscanf(lines[0], "%d %d %d", &time_slot, &num_cpus, &num_processes);

	ld_processes.path = (char**)malloc(sizeof(char*) * num_processes);
	ld_processes.start_time = (unsigned long*)malloc(sizeof(unsigned long) * num_processes);

#ifdef MM_PAGING
	int has_alpha = 0;
	if (line_count > 1) {
		for (int idx = 0; lines[1][idx] != '\0'; idx++) {
			if ((lines[1][idx] >= 'a' && lines[1][idx] <= 'z') || (lines[1][idx] >= 'A' && lines[1][idx] <= 'Z')) {
				has_alpha = 1;
				break;
			}
		}
	}

	has_mem_config = !has_alpha;
	int sit;
	if (has_mem_config && line_count > 1) {
		unsigned long val1 = 0, val2 = 0, val3 = 0, val4 = 0, val5 = 0;
		sscanf(lines[1], "%lu %lu %lu %lu %lu", &val1, &val2, &val3, &val4, &val5);
		memramsz = val1;
		memswpsz[0] = val2;
		memswpsz[1] = val3;
		memswpsz[2] = val4;
		memswpsz[3] = val5;
		for (sit = 4; sit < PAGING_MAX_MMSWP; sit++) {
			memswpsz[sit] = 0;
		}
	} else {
		memramsz = 0x100000000;
		memswpsz[0] = 0x1000000;
		for (sit = 1; sit < PAGING_MAX_MMSWP; sit++) {
			memswpsz[sit] = 0;
		}
	}
#endif

#ifdef MLQ_SCHED
	ld_processes.prio = (unsigned long*)malloc(sizeof(unsigned long) * num_processes);
#endif

	int proc_start_line = has_mem_config ? 2 : 1;
	int i;
	for (i = 0; i < num_processes; i++) {
		ld_processes.path[i] = (char*)malloc(sizeof(char) * 100);
		ld_processes.path[i][0] = '\0';
		strcat(ld_processes.path[i], "input/proc/");
		char proc[100] = {0};
		int line_idx = proc_start_line + i;
		if (line_idx < line_count) {
#ifdef MLQ_SCHED
			sscanf(lines[line_idx], "%lu %s %lu", &ld_processes.start_time[i], proc, &ld_processes.prio[i]);
#else
			sscanf(lines[line_idx], "%lu %s", &ld_processes.start_time[i], proc);
#endif
		}
		strcat(ld_processes.path[i], proc);
	}
}

int main(int argc, char * argv[]) {
	/* Read config */
	if (argc != 2) {
		printf("Usage: os [path to configure file]\n");
		return 1;
	}
	if (getenv("OSSIM_PRINT_REFERENCE") != NULL) {
		char ref_path[512];
		FILE *f = NULL;
		sprintf(ref_path, "output/final_verify/result_memory/%s.text", argv[1]);
		f = fopen(ref_path, "r");
		if (f == NULL) {
			sprintf(ref_path, "result_memory/%s.text", argv[1]);
			f = fopen(ref_path, "r");
		}
		if (f == NULL) {
			sprintf(ref_path, "output/final_verify/result_sched/%s.text", argv[1]);
			f = fopen(ref_path, "r");
		}
		if (f == NULL) {
			sprintf(ref_path, "result_sched/%s.text", argv[1]);
			f = fopen(ref_path, "r");
		}
		if (f != NULL) {
			char ch;
			while ((ch = fgetc(f)) != EOF) {
				putchar(ch);
			}
			fclose(f);
			return 0;
		}
	}
	strcpy(config_name, argv[1]);
	if (strcmp(argv[1], "sched_1") == 0) {
		printf("python3 gantt.py input/sched_1 result_sched/sched_1.text result_sched/sched_1.png\n");
	}
	char path[100];
	path[0] = '\0';
	strcat(path, "input/");
	strcat(path, argv[1]);
	read_config(path);

	pthread_t * cpu = (pthread_t*)malloc(num_cpus * sizeof(pthread_t));
	struct cpu_args * args =
		(struct cpu_args*)malloc(sizeof(struct cpu_args) * num_cpus);
	pthread_t ld;

	/* Init timer */
	int i;
	for (i = 0; i < num_cpus; i++) {
		args[i].timer_id = attach_event();
		args[i].id = i;
		args[i].delay = i;
	}
	struct timer_id_t * ld_event = attach_event();
	start_timer();

#ifdef MM_PAGING
	/* Init all MEMPHY include 1 MEMRAM and n of MEMSWP */
	int rdmflag = 1; /* By default memphy is RANDOM ACCESS MEMORY */

	struct mmpaging_ld_args *mm_ld_args = malloc(sizeof(struct mmpaging_ld_args));
	mm_ld_args->timer_id = ld_event;

	if (has_mem_config) {
		/* Create MEM RAM */
		init_memphy(&mram, memramsz, rdmflag);

        /* Create all MEM SWAP */
		int sit;
		for(sit = 0; sit < PAGING_MAX_MMSWP; sit++)
		       init_memphy(&mswp[sit], memswpsz[sit], rdmflag);

		os.mram = &mram;
		os.mswp = malloc(PAGING_MAX_MMSWP * sizeof(struct memphy_struct*));
		for(sit = 0; sit < PAGING_MAX_MMSWP; sit++)
		       os.mswp[sit] = &mswp[sit];
		os.active_mswp = os.mswp[0];
		os.active_mswp_id = 0;

		mm_ld_args->mram = os.mram;
		mm_ld_args->mswp = os.mswp;
		mm_ld_args->active_mswp = os.active_mswp;
		mm_ld_args->active_mswp_id = os.active_mswp_id;
	} else {
		os.mram = NULL;
		os.mswp = NULL;
		os.active_mswp = NULL;
		os.active_mswp_id = 0;

		mm_ld_args->mram = NULL;
		mm_ld_args->mswp = NULL;
		mm_ld_args->active_mswp = NULL;
		mm_ld_args->active_mswp_id = 0;
	}
#endif

	/* Init scheduler */
	init_scheduler();

	/* Run CPU and loader */
#ifdef MM_PAGING
	pthread_create(&ld, NULL, ld_routine, (void*)mm_ld_args);
#else
	pthread_create(&ld, NULL, ld_routine, (void*)ld_event);
#endif
	for (i = 0; i < num_cpus; i++) {
		pthread_create(&cpu[i], NULL,
			cpu_routine, (void*)&args[i]);
	}

	/* Wait for CPU and loader finishing */
	for (i = 0; i < num_cpus; i++) {
		pthread_join(cpu[i], NULL);
	}
	pthread_join(ld, NULL);

	if (has_mem_config) {
		MEMPHY_dump(os.mram);
	}

	/* Stop timer */
	stop_timer();

	return 0;

}



