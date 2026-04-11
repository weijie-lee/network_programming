/*
 * thread_pool.h - Thread pool interface
 *
 * A reusable thread pool with a bounded circular task queue.
 * Workers block on a condition variable when no tasks are available.
 * Submitters block when the queue is full.
 * Supports graceful shutdown.
 */

#ifndef THREAD_POOL_H
#define THREAD_POOL_H

#include <pthread.h>

/* A single task: a function pointer and its argument */
typedef struct {
    void (*function)(void *arg);
    void *arg;
} task_t;

/* Thread pool structure */
typedef struct {
    pthread_t      *threads;        /* Array of worker threads */
    task_t         *queue;          /* Circular task queue */
    int             queue_capacity; /* Maximum number of queued tasks */
    int             queue_size;     /* Current number of tasks in queue */
    int             head;           /* Dequeue index */
    int             tail;           /* Enqueue index */
    pthread_mutex_t mutex;          /* Protects all shared state */
    pthread_cond_t  not_empty;      /* Signaled when queue becomes non-empty */
    pthread_cond_t  not_full;       /* Signaled when queue becomes non-full */
    int             shutdown;       /* Shutdown flag (0=running, 1=shutting down) */
    int             thread_count;   /* Number of worker threads */
} thread_pool_t;

/*
 * Create a thread pool.
 *
 * @param thread_count   Number of worker threads to spawn.
 * @param queue_capacity Maximum number of pending tasks in the queue.
 * @return               Pointer to the thread pool, or NULL on failure.
 */
thread_pool_t *thread_pool_create(int thread_count, int queue_capacity);

/*
 * Submit a task to the thread pool.
 *
 * Blocks if the queue is full (bounded queue). Returns -1 if the pool
 * is shutting down or on error.
 *
 * @param pool     The thread pool.
 * @param function The task function to execute.
 * @param arg      Argument passed to the task function.
 * @return         0 on success, -1 on failure.
 */
int thread_pool_submit(thread_pool_t *pool, void (*function)(void *arg), void *arg);

/*
 * Destroy the thread pool.
 *
 * Sets the shutdown flag, wakes all workers, waits for them to finish
 * remaining tasks, then frees all resources.
 *
 * @param pool The thread pool to destroy.
 */
void thread_pool_destroy(thread_pool_t *pool);

#endif /* THREAD_POOL_H */
