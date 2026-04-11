/*
 * 02_race_condition.c - Data race demonstration and mutex fix
 *
 * Demonstrates:
 *   - Multiple threads incrementing a shared counter WITHOUT mutex -> wrong result
 *   - Same operation WITH mutex -> correct result
 *   - Clearly shows the difference between unsafe and safe concurrent access
 *
 * Compile: gcc -Wall -Wextra -g -o 02_race_condition 02_race_condition.c -lpthread
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <stdint.h>

#define NUM_THREADS    4
#define INCREMENTS     1000000

/* ---- Unsafe version: no synchronization ---- */

static int g_unsafe_counter = 0;

void *unsafe_increment(void *arg)
{
    int id = (int)(intptr_t)arg;
    (void)id;

    for (int i = 0; i < INCREMENTS; i++) {
        /*
         * This is NOT atomic. It decomposes into:
         *   1. Load g_unsafe_counter from memory into register
         *   2. Add 1 to register
         *   3. Store register back to g_unsafe_counter
         * A context switch between any of these steps causes lost updates.
         */
        g_unsafe_counter++;
    }
    return NULL;
}

/* ---- Safe version: protected by mutex ---- */

static int g_safe_counter = 0;
static pthread_mutex_t g_mutex = PTHREAD_MUTEX_INITIALIZER;

void *safe_increment(void *arg)
{
    int id = (int)(intptr_t)arg;
    (void)id;

    for (int i = 0; i < INCREMENTS; i++) {
        pthread_mutex_lock(&g_mutex);
        g_safe_counter++;  /* Now atomic w.r.t. other threads holding the same mutex */
        pthread_mutex_unlock(&g_mutex);
    }
    return NULL;
}

/* ---- Optimized safe version: batch increments to reduce lock overhead ---- */

static int g_batch_counter = 0;
static pthread_mutex_t g_batch_mutex = PTHREAD_MUTEX_INITIALIZER;

#define BATCH_SIZE 1000

void *batch_increment(void *arg)
{
    int id = (int)(intptr_t)arg;
    (void)id;

    int local_count = 0;

    for (int i = 0; i < INCREMENTS; i++) {
        local_count++;
        if (local_count == BATCH_SIZE) {
            /* Accumulate locally, then flush to global under lock */
            pthread_mutex_lock(&g_batch_mutex);
            g_batch_counter += local_count;
            pthread_mutex_unlock(&g_batch_mutex);
            local_count = 0;
        }
    }

    /* Flush remaining */
    if (local_count > 0) {
        pthread_mutex_lock(&g_batch_mutex);
        g_batch_counter += local_count;
        pthread_mutex_unlock(&g_batch_mutex);
    }

    return NULL;
}

/*
 * Helper: run a test with the given thread function and return the counter value
 */
static void run_test(const char *label, void *(*func)(void *), int *counter_ptr)
{
    pthread_t threads[NUM_THREADS];

    printf("--- %s ---\n", label);
    printf("  %d threads x %d increments = expected %d\n",
           NUM_THREADS, INCREMENTS, NUM_THREADS * INCREMENTS);

    /* Create threads */
    for (int i = 0; i < NUM_THREADS; i++) {
        int ret = pthread_create(&threads[i], NULL, func, (void *)(intptr_t)i);
        if (ret != 0) {
            fprintf(stderr, "pthread_create: %s\n", strerror(ret));
            exit(EXIT_FAILURE);
        }
    }

    /* Join all threads */
    for (int i = 0; i < NUM_THREADS; i++) {
        int ret = pthread_join(threads[i], NULL);
        if (ret != 0) {
            fprintf(stderr, "pthread_join: %s\n", strerror(ret));
            exit(EXIT_FAILURE);
        }
    }

    int expected = NUM_THREADS * INCREMENTS;
    int actual = *counter_ptr;
    const char *status = (actual == expected) ? "CORRECT" : "WRONG (data race!)";

    printf("  Result: %d / %d  [%s]\n\n", actual, expected, status);
}

int main(void)
{
    printf("===== Race Condition Demonstration =====\n\n");

    /* Test 1: Without mutex (will likely produce wrong result) */
    run_test("Test 1: NO mutex (unsafe)", unsafe_increment, &g_unsafe_counter);

    /* Test 2: With mutex (always correct) */
    run_test("Test 2: WITH mutex (safe)", safe_increment, &g_safe_counter);

    /* Test 3: Batched mutex (correct and faster) */
    run_test("Test 3: WITH mutex + batching (safe & fast)", batch_increment, &g_batch_counter);

    /* Cleanup statically-initialized mutexes (optional but good practice) */
    pthread_mutex_destroy(&g_mutex);
    pthread_mutex_destroy(&g_batch_mutex);

    printf("===== Summary =====\n");
    printf("Without a mutex, concurrent increments lose updates due to\n");
    printf("read-modify-write races. A mutex serializes access and\n");
    printf("guarantees the correct result. Batching reduces lock overhead.\n");

    return 0;
}
