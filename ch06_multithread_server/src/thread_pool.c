/*
 * thread_pool.c - Thread pool implementation
 *
 * Implements a bounded-queue thread pool with graceful shutdown.
 * Worker threads loop waiting on a condition variable, dequeue tasks,
 * and execute them outside the critical section.
 *
 * Compile: gcc -Wall -Wextra -g -c thread_pool.c -I../include -lpthread
 */

#include "thread_pool.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Worker thread function.
 *
 * Each worker loops forever:
 *   1. Lock the mutex
 *   2. Wait on not_empty while queue is empty and not shutting down
 *   3. On shutdown with empty queue, exit
 *   4. Dequeue a task
 *   5. Signal not_full (a submitter may be waiting)
 *   6. Unlock the mutex
 *   7. Execute the task (without holding the lock!)
 */
static void *worker_thread(void *arg)
{
    thread_pool_t *pool = (thread_pool_t *)arg;

    while (1) {
        pthread_mutex_lock(&pool->mutex);

        /* Wait for a task or shutdown signal */
        while (pool->queue_size == 0 && !pool->shutdown) {
            pthread_cond_wait(&pool->not_empty, &pool->mutex);
        }

        /* If shutting down and no remaining tasks, exit cleanly */
        if (pool->shutdown && pool->queue_size == 0) {
            pthread_mutex_unlock(&pool->mutex);
            break;
        }

        /* Dequeue a task from the head of the circular buffer */
        task_t task = pool->queue[pool->head];
        pool->head = (pool->head + 1) % pool->queue_capacity;
        pool->queue_size--;

        /* Signal any submitter blocked on a full queue */
        pthread_cond_signal(&pool->not_full);
        pthread_mutex_unlock(&pool->mutex);

        /* Execute the task outside the critical section */
        if (task.function) {
            task.function(task.arg);
        }
    }

    return NULL;
}

/*
 * Create a thread pool with the specified number of workers and queue capacity.
 */
thread_pool_t *thread_pool_create(int thread_count, int queue_capacity)
{
    if (thread_count <= 0 || queue_capacity <= 0) {
        fprintf(stderr, "thread_pool_create: invalid parameters\n");
        return NULL;
    }

    thread_pool_t *pool = calloc(1, sizeof(thread_pool_t));
    if (!pool) {
        perror("calloc (pool)");
        return NULL;
    }

    pool->thread_count = thread_count;
    pool->queue_capacity = queue_capacity;
    pool->queue_size = 0;
    pool->head = 0;
    pool->tail = 0;
    pool->shutdown = 0;

    /* Allocate thread array */
    pool->threads = calloc((size_t)thread_count, sizeof(pthread_t));
    if (!pool->threads) {
        perror("calloc (threads)");
        free(pool);
        return NULL;
    }

    /* Allocate task queue */
    pool->queue = calloc((size_t)queue_capacity, sizeof(task_t));
    if (!pool->queue) {
        perror("calloc (queue)");
        free(pool->threads);
        free(pool);
        return NULL;
    }

    /* Initialize synchronization primitives */
    if (pthread_mutex_init(&pool->mutex, NULL) != 0) {
        perror("pthread_mutex_init");
        free(pool->queue);
        free(pool->threads);
        free(pool);
        return NULL;
    }

    if (pthread_cond_init(&pool->not_empty, NULL) != 0) {
        perror("pthread_cond_init (not_empty)");
        pthread_mutex_destroy(&pool->mutex);
        free(pool->queue);
        free(pool->threads);
        free(pool);
        return NULL;
    }

    if (pthread_cond_init(&pool->not_full, NULL) != 0) {
        perror("pthread_cond_init (not_full)");
        pthread_cond_destroy(&pool->not_empty);
        pthread_mutex_destroy(&pool->mutex);
        free(pool->queue);
        free(pool->threads);
        free(pool);
        return NULL;
    }

    /* Spawn worker threads */
    for (int i = 0; i < thread_count; i++) {
        int ret = pthread_create(&pool->threads[i], NULL, worker_thread, pool);
        if (ret != 0) {
            fprintf(stderr, "pthread_create (worker %d): %s\n", i, strerror(ret));

            /* Shutdown already-created threads */
            pthread_mutex_lock(&pool->mutex);
            pool->shutdown = 1;
            pthread_cond_broadcast(&pool->not_empty);
            pthread_mutex_unlock(&pool->mutex);

            for (int j = 0; j < i; j++) {
                pthread_join(pool->threads[j], NULL);
            }

            pthread_cond_destroy(&pool->not_full);
            pthread_cond_destroy(&pool->not_empty);
            pthread_mutex_destroy(&pool->mutex);
            free(pool->queue);
            free(pool->threads);
            free(pool);
            return NULL;
        }
    }

    return pool;
}

/*
 * Submit a task to the thread pool.
 *
 * Blocks if the queue is full. Returns -1 if the pool is shutting down.
 */
int thread_pool_submit(thread_pool_t *pool, void (*function)(void *arg), void *arg)
{
    if (!pool || !function) {
        return -1;
    }

    pthread_mutex_lock(&pool->mutex);

    /* Block while the queue is full and not shutting down */
    while (pool->queue_size == pool->queue_capacity && !pool->shutdown) {
        pthread_cond_wait(&pool->not_full, &pool->mutex);
    }

    /* Reject if shutting down */
    if (pool->shutdown) {
        pthread_mutex_unlock(&pool->mutex);
        return -1;
    }

    /* Enqueue the task at the tail of the circular buffer */
    pool->queue[pool->tail].function = function;
    pool->queue[pool->tail].arg = arg;
    pool->tail = (pool->tail + 1) % pool->queue_capacity;
    pool->queue_size++;

    /* Signal one waiting worker */
    pthread_cond_signal(&pool->not_empty);
    pthread_mutex_unlock(&pool->mutex);

    return 0;
}

/*
 * Destroy the thread pool.
 *
 * Workers will finish executing any remaining queued tasks before exiting.
 */
void thread_pool_destroy(thread_pool_t *pool)
{
    if (!pool) {
        return;
    }

    /* Set the shutdown flag and wake all workers */
    pthread_mutex_lock(&pool->mutex);
    pool->shutdown = 1;
    pthread_cond_broadcast(&pool->not_empty);
    pthread_cond_broadcast(&pool->not_full);
    pthread_mutex_unlock(&pool->mutex);

    /* Wait for all worker threads to finish */
    for (int i = 0; i < pool->thread_count; i++) {
        pthread_join(pool->threads[i], NULL);
    }

    /* Free all resources */
    free(pool->threads);
    free(pool->queue);
    pthread_mutex_destroy(&pool->mutex);
    pthread_cond_destroy(&pool->not_empty);
    pthread_cond_destroy(&pool->not_full);
    free(pool);
}
