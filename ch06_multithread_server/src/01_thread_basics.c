/*
 * 01_thread_basics.c - Thread creation, argument passing, joining, and shared globals
 *
 * Demonstrates:
 *   - Creating threads with pthread_create
 *   - Passing arguments by value (cast to void*) and by pointer (malloc)
 *   - Joining threads and retrieving return values
 *   - Threads sharing global variables
 *   - Thread IDs
 *
 * Compile: gcc -Wall -Wextra -g -o 01_thread_basics 01_thread_basics.c -lpthread
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <stdint.h>
#include <unistd.h>

/* Shared global variable - all threads can read/write this */
int g_shared_counter = 0;

/*
 * Thread function: receives argument by value (integer cast to void*)
 * This avoids lifetime/race issues with pointer-based passing.
 */
void *thread_by_value(void *arg)
{
    int id = (int)(intptr_t)arg;
    printf("[Thread %d] TID=%lu, started (arg passed by value)\n",
           id, (unsigned long)pthread_self());

    /* Modify the shared global to demonstrate sharing */
    g_shared_counter += 1;

    /* Return a value (cast int to void*) */
    return (void *)(intptr_t)(id * 10);
}

/*
 * Thread function: receives argument by pointer (heap-allocated)
 * The thread is responsible for freeing the memory.
 */
void *thread_by_pointer(void *arg)
{
    int *p_id = (int *)arg;
    int id = *p_id;
    free(p_id);  /* Thread owns this memory, free it here */

    printf("[Thread %d] TID=%lu, started (arg passed by pointer/malloc)\n",
           id, (unsigned long)pthread_self());

    g_shared_counter += 1;

    /* Allocate a return value on the heap (caller will free) */
    int *result = malloc(sizeof(int));
    if (!result) {
        perror("malloc");
        return NULL;
    }
    *result = id * 100;
    return (void *)result;
}

/*
 * Thread function: demonstrates thread self-identification
 */
void *thread_show_id(void *arg)
{
    (void)arg;
    pthread_t self = pthread_self();
    printf("[ID Demo] My thread ID: %lu\n", (unsigned long)self);
    return NULL;
}

int main(void)
{
    printf("===== Thread Basics Demo =====\n\n");
    printf("Main thread TID: %lu, PID: %d\n\n",
           (unsigned long)pthread_self(), getpid());

    /* --------------------------------------------------
     * Part 1: Pass arguments by value (cast int to void*)
     * -------------------------------------------------- */
    printf("--- Part 1: Argument passing by value ---\n");
    #define NUM_BY_VALUE 3
    pthread_t val_threads[NUM_BY_VALUE];

    for (int i = 0; i < NUM_BY_VALUE; i++) {
        int ret = pthread_create(&val_threads[i], NULL, thread_by_value,
                                 (void *)(intptr_t)i);
        if (ret != 0) {
            fprintf(stderr, "pthread_create: %s\n", strerror(ret));
            exit(EXIT_FAILURE);
        }
    }

    /* Join and retrieve return values */
    for (int i = 0; i < NUM_BY_VALUE; i++) {
        void *retval;
        int ret = pthread_join(val_threads[i], &retval);
        if (ret != 0) {
            fprintf(stderr, "pthread_join: %s\n", strerror(ret));
            exit(EXIT_FAILURE);
        }
        printf("  Joined thread %d, return value: %ld\n",
               i, (long)(intptr_t)retval);
    }

    /* --------------------------------------------------
     * Part 2: Pass arguments by pointer (heap-allocated)
     * -------------------------------------------------- */
    printf("\n--- Part 2: Argument passing by pointer (malloc) ---\n");
    #define NUM_BY_PTR 3
    pthread_t ptr_threads[NUM_BY_PTR];

    for (int i = 0; i < NUM_BY_PTR; i++) {
        int *arg = malloc(sizeof(int));
        if (!arg) {
            perror("malloc");
            exit(EXIT_FAILURE);
        }
        *arg = i + 10;
        int ret = pthread_create(&ptr_threads[i], NULL, thread_by_pointer, arg);
        if (ret != 0) {
            fprintf(stderr, "pthread_create: %s\n", strerror(ret));
            free(arg);
            exit(EXIT_FAILURE);
        }
    }

    /* Join and retrieve heap-allocated return values */
    for (int i = 0; i < NUM_BY_PTR; i++) {
        void *retval;
        int ret = pthread_join(ptr_threads[i], &retval);
        if (ret != 0) {
            fprintf(stderr, "pthread_join: %s\n", strerror(ret));
            exit(EXIT_FAILURE);
        }
        if (retval) {
            int *result = (int *)retval;
            printf("  Joined thread %d, return value: %d\n", i + 10, *result);
            free(result);  /* Free the heap-allocated return value */
        }
    }

    /* --------------------------------------------------
     * Part 3: Shared global variable demonstration
     * -------------------------------------------------- */
    printf("\n--- Part 3: Shared global variable ---\n");
    printf("g_shared_counter = %d (expected %d, from %d + %d threads)\n",
           g_shared_counter, NUM_BY_VALUE + NUM_BY_PTR,
           NUM_BY_VALUE, NUM_BY_PTR);
    printf("Note: This works here because threads ran sequentially in practice,\n"
           "      but concurrent access without a mutex is UNSAFE!\n");

    /* --------------------------------------------------
     * Part 4: Thread ID comparison
     * -------------------------------------------------- */
    printf("\n--- Part 4: Thread IDs ---\n");
    pthread_t id_thread1, id_thread2;

    pthread_create(&id_thread1, NULL, thread_show_id, NULL);
    pthread_create(&id_thread2, NULL, thread_show_id, NULL);

    printf("[Main] Thread 1 ID: %lu\n", (unsigned long)id_thread1);
    printf("[Main] Thread 2 ID: %lu\n", (unsigned long)id_thread2);

    /* Use pthread_equal for portable comparison */
    if (pthread_equal(id_thread1, id_thread2)) {
        printf("[Main] Thread IDs are equal (unexpected!)\n");
    } else {
        printf("[Main] Thread IDs are different (expected)\n");
    }

    pthread_join(id_thread1, NULL);
    pthread_join(id_thread2, NULL);

    printf("\n===== All threads completed =====\n");
    return 0;
}
