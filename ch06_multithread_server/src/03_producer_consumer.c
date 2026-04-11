/*
 * 03_producer_consumer.c - Classic producer-consumer with bounded buffer
 *
 * Demonstrates:
 *   - Mutex + condition variable coordination
 *   - Multiple producers and multiple consumers
 *   - Proper while-loop condition check (handles spurious wakeup)
 *   - Clean shutdown mechanism
 *   - Circular buffer implementation
 *
 * Compile: gcc -Wall -Wextra -g -o 03_producer_consumer 03_producer_consumer.c -lpthread
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <stdint.h>

#define BUFFER_CAPACITY  8
#define NUM_PRODUCERS    3
#define NUM_CONSUMERS    3
#define ITEMS_PER_PRODUCER 20

/* Bounded buffer (circular queue) */
typedef struct {
    int      data[BUFFER_CAPACITY];
    int      head;           /* Index to dequeue from */
    int      tail;           /* Index to enqueue to */
    int      count;          /* Current number of items */

    pthread_mutex_t mutex;
    pthread_cond_t  not_full;    /* Signaled when buffer is no longer full */
    pthread_cond_t  not_empty;   /* Signaled when buffer is no longer empty */

    int      done_producing;     /* Flag: all producers finished */
} bounded_buffer_t;

static bounded_buffer_t g_buf;

/* Statistics for verification */
static int g_total_produced = 0;
static int g_total_consumed = 0;
static pthread_mutex_t g_stats_mutex = PTHREAD_MUTEX_INITIALIZER;

/*
 * Initialize the bounded buffer
 */
static void buffer_init(bounded_buffer_t *buf)
{
    memset(buf->data, 0, sizeof(buf->data));
    buf->head = 0;
    buf->tail = 0;
    buf->count = 0;
    buf->done_producing = 0;

    pthread_mutex_init(&buf->mutex, NULL);
    pthread_cond_init(&buf->not_full, NULL);
    pthread_cond_init(&buf->not_empty, NULL);
}

/*
 * Destroy the bounded buffer
 */
static void buffer_destroy(bounded_buffer_t *buf)
{
    pthread_mutex_destroy(&buf->mutex);
    pthread_cond_destroy(&buf->not_full);
    pthread_cond_destroy(&buf->not_empty);
}

/*
 * Producer thread function
 * Each producer produces ITEMS_PER_PRODUCER items.
 */
void *producer(void *arg)
{
    int id = (int)(intptr_t)arg;
    int produced = 0;

    for (int i = 0; i < ITEMS_PER_PRODUCER; i++) {
        int item = id * 1000 + i;  /* Unique item: producer_id * 1000 + sequence */

        pthread_mutex_lock(&g_buf.mutex);

        /*
         * Wait while buffer is full.
         * MUST use while (not if) to handle spurious wakeups and
         * the case where another producer fills the slot first.
         */
        while (g_buf.count == BUFFER_CAPACITY) {
            pthread_cond_wait(&g_buf.not_full, &g_buf.mutex);
        }

        /* Enqueue item into circular buffer */
        g_buf.data[g_buf.tail] = item;
        g_buf.tail = (g_buf.tail + 1) % BUFFER_CAPACITY;
        g_buf.count++;

        printf("[Producer %d] Produced item %d (buffer: %d/%d)\n",
               id, item, g_buf.count, BUFFER_CAPACITY);

        /* Signal one waiting consumer that buffer is no longer empty */
        pthread_cond_signal(&g_buf.not_empty);
        pthread_mutex_unlock(&g_buf.mutex);

        produced++;

        /* Simulate variable production time */
        usleep((unsigned)(rand() % 5000));
    }

    pthread_mutex_lock(&g_stats_mutex);
    g_total_produced += produced;
    pthread_mutex_unlock(&g_stats_mutex);

    printf("[Producer %d] Finished. Produced %d items.\n", id, produced);
    return NULL;
}

/*
 * Consumer thread function
 * Consumers run until all producers are done AND the buffer is empty.
 */
void *consumer(void *arg)
{
    int id = (int)(intptr_t)arg;
    int consumed = 0;

    while (1) {
        pthread_mutex_lock(&g_buf.mutex);

        /*
         * Wait while buffer is empty.
         * Also check if all producers are done - if so and buffer is empty, exit.
         * MUST use while loop for spurious wakeup safety.
         */
        while (g_buf.count == 0 && !g_buf.done_producing) {
            pthread_cond_wait(&g_buf.not_empty, &g_buf.mutex);
        }

        /* Check exit condition: producers done AND buffer empty */
        if (g_buf.count == 0 && g_buf.done_producing) {
            pthread_mutex_unlock(&g_buf.mutex);
            break;
        }

        /* Dequeue item from circular buffer */
        int item = g_buf.data[g_buf.head];
        g_buf.head = (g_buf.head + 1) % BUFFER_CAPACITY;
        g_buf.count--;

        printf("[Consumer %d] Consumed item %d (buffer: %d/%d)\n",
               id, item, g_buf.count, BUFFER_CAPACITY);

        /* Signal one waiting producer that buffer is no longer full */
        pthread_cond_signal(&g_buf.not_full);
        pthread_mutex_unlock(&g_buf.mutex);

        consumed++;

        /* Simulate variable consumption time */
        usleep((unsigned)(rand() % 8000));
    }

    pthread_mutex_lock(&g_stats_mutex);
    g_total_consumed += consumed;
    pthread_mutex_unlock(&g_stats_mutex);

    printf("[Consumer %d] Finished. Consumed %d items.\n", id, consumed);
    return NULL;
}

int main(void)
{
    printf("===== Producer-Consumer with Bounded Buffer =====\n");
    printf("Buffer capacity: %d, Producers: %d, Consumers: %d\n",
           BUFFER_CAPACITY, NUM_PRODUCERS, NUM_CONSUMERS);
    printf("Each producer produces %d items. Total expected: %d\n\n",
           ITEMS_PER_PRODUCER, NUM_PRODUCERS * ITEMS_PER_PRODUCER);

    srand((unsigned)time(NULL));
    buffer_init(&g_buf);

    pthread_t producers[NUM_PRODUCERS];
    pthread_t consumers[NUM_CONSUMERS];

    /* Start consumer threads first (they will block waiting for data) */
    for (int i = 0; i < NUM_CONSUMERS; i++) {
        int ret = pthread_create(&consumers[i], NULL, consumer,
                                 (void *)(intptr_t)i);
        if (ret != 0) {
            fprintf(stderr, "pthread_create (consumer %d): %s\n",
                    i, strerror(ret));
            exit(EXIT_FAILURE);
        }
    }

    /* Start producer threads */
    for (int i = 0; i < NUM_PRODUCERS; i++) {
        int ret = pthread_create(&producers[i], NULL, producer,
                                 (void *)(intptr_t)i);
        if (ret != 0) {
            fprintf(stderr, "pthread_create (producer %d): %s\n",
                    i, strerror(ret));
            exit(EXIT_FAILURE);
        }
    }

    /* Wait for all producers to finish */
    for (int i = 0; i < NUM_PRODUCERS; i++) {
        pthread_join(producers[i], NULL);
    }

    /* Signal consumers that production is done */
    pthread_mutex_lock(&g_buf.mutex);
    g_buf.done_producing = 1;
    /*
     * Use broadcast (not signal) because ALL waiting consumers need
     * to wake up and check the done_producing flag.
     */
    pthread_cond_broadcast(&g_buf.not_empty);
    pthread_mutex_unlock(&g_buf.mutex);

    /* Wait for all consumers to finish */
    for (int i = 0; i < NUM_CONSUMERS; i++) {
        pthread_join(consumers[i], NULL);
    }

    /* Report results */
    printf("\n===== Results =====\n");
    printf("Total produced: %d\n", g_total_produced);
    printf("Total consumed: %d\n", g_total_consumed);

    if (g_total_produced == g_total_consumed &&
        g_total_produced == NUM_PRODUCERS * ITEMS_PER_PRODUCER) {
        printf("SUCCESS: All items were produced and consumed correctly.\n");
    } else {
        printf("ERROR: Mismatch in produced/consumed counts!\n");
    }

    /* Cleanup */
    buffer_destroy(&g_buf);
    pthread_mutex_destroy(&g_stats_mutex);

    return 0;
}
