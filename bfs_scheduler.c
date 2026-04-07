/*
 * BFS (Brain Fuck Scheduler) Implementation in C
 * 
 * This is a simplified user-space simulation of the BFS scheduling algorithm.
 * BFS uses virtual deadlines to determine which process to run next.
 * Key features:
 * - O(1) complexity
 * - Single runqueue
 * - Virtual deadline = max(vruntime, last_deadline) + priority_offset
 * - No red-black trees, uses simple linked lists
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAX_PROCESSES 64
#define TIME_SLICE 10  /* milliseconds */
#define PRIORITY_levels 10

/* Process states */
typedef enum {
    STATE_READY,
    STATE_RUNNING,
    STATE_BLOCKED,
    STATE_TERMINATED
} process_state_t;

/* Process control block */
typedef struct process {
    int pid;                    /* Process ID */
    char name[32];              /* Process name */
    int priority;               /* Priority (0-9, 0 is highest) */
    int nice;                   /* Nice value (-20 to 19) */
    unsigned long vruntime;     /* Virtual runtime */
    unsigned long deadline;     /* Virtual deadline */
    int remaining_burst;        /* Remaining CPU burst time */
    int total_burst;            /* Total CPU burst time */
    process_state_t state;      /* Current state */
    struct process *next;       /* Next in runqueue */
    struct process *prev;       /* Previous in runqueue */
} process_t;

/* Runqueue structure */
typedef struct {
    process_t *head;            /* Head of the runqueue */
    process_t *tail;            /* Tail of the runqueue */
    process_t *current;         /* Currently running process */
    int count;                  /* Number of processes in queue */
    unsigned long rq_clock;     /* Runqueue clock (simulated time) */
} runqueue_t;

/* Global runqueue */
static runqueue_t rq;

/* Calculate priority offset based on nice value */
static unsigned long calc_priority_offset(int nice)
{
    /* Map nice value (-20 to 19) to priority offset */
    /* Higher nice = lower priority = higher offset */
    int prio = nice + 20;  /* Now 0-39 */
    if (prio > 39) prio = 39;
    if (prio < 0) prio = 0;
    
    /* Scale to priority levels */
    return (prio * PRIORITY_levels) / 40;
}

/* Calculate virtual deadline for a process */
static unsigned long calc_deadline(process_t *p)
{
    unsigned long offset = calc_priority_offset(p->nice);
    
    /* Deadline = max(vruntime, last_deadline) + priority_offset + time_slice */
    unsigned long base = p->vruntime;
    if (p->deadline > base)
        base = p->deadline;
    
    return base + (offset * 100) + (TIME_SLICE * (PRIORITY_levels - p->priority));
}

/* Initialize the runqueue */
static void init_runqueue(void)
{
    rq.head = NULL;
    rq.tail = NULL;
    rq.current = NULL;
    rq.count = 0;
    rq.rq_clock = 0;
}

/* Create a new process */
static process_t* create_process(int pid, const char *name, int priority, 
                                  int nice, int burst_time)
{
    process_t *p = (process_t*)malloc(sizeof(process_t));
    if (!p) {
        fprintf(stderr, "Failed to allocate memory for process\n");
        return NULL;
    }
    
    p->pid = pid;
    strncpy(p->name, name, sizeof(p->name) - 1);
    p->name[sizeof(p->name) - 1] = '\0';
    p->priority = priority;
    p->nice = nice;
    p->vruntime = 0;
    p->deadline = 0;
    p->remaining_burst = burst_time;
    p->total_burst = burst_time;
    p->state = STATE_READY;
    p->next = NULL;
    p->prev = NULL;
    
    /* Calculate initial deadline */
    p->deadline = calc_deadline(p);
    
    return p;
}

/* Enqueue a process into the runqueue */
static void enqueue_process(process_t *p)
{
    if (!p) return;
    
    p->state = STATE_READY;
    p->next = NULL;
    p->prev = rq.tail;
    
    if (rq.tail) {
        rq.tail->next = p;
    } else {
        rq.head = p;
    }
    
    rq.tail = p;
    rq.count++;
    
    printf("[ENQUEUE] PID %d (%s) added to runqueue. Deadline: %lu\n", 
           p->pid, p->name, p->deadline);
}

/* Dequeue a process from the runqueue */
static process_t* dequeue_process(void)
{
    if (!rq.head) return NULL;
    
    process_t *p = rq.head;
    rq.head = p->next;
    
    if (rq.head) {
        rq.head->prev = NULL;
    } else {
        rq.tail = NULL;
    }
    
    p->next = NULL;
    p->prev = NULL;
    rq.count--;
    
    return p;
}

/* Find the process with the earliest deadline */
static process_t* find_earliest_deadline(void)
{
    if (!rq.head) return NULL;
    
    process_t *best = rq.head;
    process_t *curr = rq.head->next;
    
    while (curr) {
        if (curr->deadline < best->deadline) {
            best = curr;
        }
        curr = curr->next;
    }
    
    return best;
}

/* Remove a specific process from the runqueue */
static void remove_from_queue(process_t *p)
{
    if (!p) return;
    
    if (p->prev) {
        p->prev->next = p->next;
    } else {
        rq.head = p->next;
    }
    
    if (p->next) {
        p->next->prev = p->prev;
    } else {
        rq.tail = p->prev;
    }
    
    p->next = NULL;
    p->prev = NULL;
    rq.count--;
}

/* Schedule the next process using BFS algorithm */
static process_t* bfs_schedule(void)
{
    if (rq.count == 0) return NULL;
    
    /* BFS: Select process with earliest virtual deadline */
    process_t *next = find_earliest_deadline();
    
    if (!next) return NULL;
    
    /* Remove from queue and set as current */
    remove_from_queue(next);
    next->state = STATE_RUNNING;
    
    if (rq.current && rq.current != next) {
        /* Preempted process goes back to queue */
        enqueue_process(rq.current);
    }
    
    rq.current = next;
    
    printf("[SCHEDULE] PID %d (%s) selected. Deadline: %lu, vruntime: %lu\n",
           next->pid, next->name, next->deadline, next->vruntime);
    
    return next;
}

/* Update process accounting after running */
static void update_process_accounting(process_t *p, int exec_time)
{
    if (!p) return;
    
    /* Update virtual runtime */
    /* Lower priority (higher nice) processes get more vruntime increase */
    unsigned long weight = 1024 - (p->nice * 25);
    if (weight < 100) weight = 100;
    if (weight > 2000) weight = 2000;
    
    p->vruntime += (exec_time * 1024) / weight;
    p->remaining_burst -= exec_time;
    rq.rq_clock += exec_time;
    
    /* Recalculate deadline */
    p->deadline = calc_deadline(p);
}

/* Simulate running the scheduler */
static void run_scheduler(void)
{
    printf("\n=== Starting BFS Scheduler Simulation ===\n\n");
    
    int quantum = TIME_SLICE;
    int total_time = 0;
    
    while (rq.count > 0 || rq.current) {
        /* Select next process */
        if (!rq.current || rq.current->remaining_burst <= 0) {
            if (rq.current && rq.current->remaining_burst <= 0) {
                printf("[COMPLETE] PID %d (%s) finished execution\n",
                       rq.current->pid, rq.current->name);
                free(rq.current);
                rq.current = NULL;
            }
            
            rq.current = bfs_schedule();
            if (!rq.current) break;
        }
        
        /* Execute for one time slice or remaining burst, whichever is smaller */
        int exec_time = (rq.current->remaining_burst < quantum) ? 
                        rq.current->remaining_burst : quantum;
        
        printf("  Running PID %d for %d ms (remaining: %d ms)\n",
               rq.current->pid, exec_time, rq.current->remaining_burst);
        
        update_process_accounting(rq.current, exec_time);
        total_time += exec_time;
        
        /* If process still has work, put it back in queue */
        if (rq.current->remaining_burst > 0) {
            enqueue_process(rq.current);
            rq.current = NULL;
        }
    }
    
    printf("\n=== Scheduler Simulation Complete ===\n");
    printf("Total simulated time: %d ms\n", total_time);
}

/* Display runqueue status */
static void display_runqueue(void)
{
    printf("\n--- Runqueue Status ---\n");
    printf("Processes in queue: %d\n", rq.count);
    
    process_t *curr = rq.head;
    while (curr) {
        printf("  PID %d (%s): priority=%d, nice=%d, deadline=%lu, remaining=%d\n",
               curr->pid, curr->name, curr->priority, curr->nice, 
               curr->deadline, curr->remaining_burst);
        curr = curr->next;
    }
    printf("-----------------------\n\n");
}

int main(void)
{
    printf("BFS (Brain Fuck Scheduler) Simulation\n");
    printf("=====================================\n\n");
    
    /* Initialize runqueue */
    init_runqueue();
    
    /* Create some sample processes */
    process_t *p1 = create_process(1, "init", 5, 0, 50);
    process_t *p2 = create_process(2, "bash", 5, -5, 30);
    process_t *p3 = create_process(3, "firefox", 3, 5, 80);
    process_t *p4 = create_process(4, "gcc", 2, 10, 100);
    process_t *p5 = create_process(5, "vim", 6, -10, 20);
    
    if (!p1 || !p2 || !p3 || !p4 || !p5) {
        fprintf(stderr, "Failed to create processes\n");
        return 1;
    }
    
    /* Enqueue all processes */
    printf("Creating and enqueuing processes:\n");
    enqueue_process(p1);
    enqueue_process(p2);
    enqueue_process(p3);
    enqueue_process(p4);
    enqueue_process(p5);
    
    /* Display initial runqueue */
    display_runqueue();
    
    /* Run the scheduler */
    run_scheduler();
    
    /* Cleanup */
    if (rq.current) {
        free(rq.current);
        rq.current = NULL;
    }
    
    printf("\nScheduler terminated successfully.\n");
    
    return 0;
}
