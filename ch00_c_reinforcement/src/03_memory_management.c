/*
 * 03_memory_management.c - Dynamic Memory Management
 *
 * Compilation:
 *   gcc -Wall -Wextra -g -o 03_memory_management 03_memory_management.c
 *
 * For memory leak detection with Valgrind:
 *   valgrind --leak-check=full ./03_memory_management
 *
 * This file demonstrates dynamic memory management in C, which is essential
 * for network programming where you need to:
 *   - Allocate buffers for incoming/outgoing data
 *   - Manage connection pools
 *   - Build dynamic data structures (queues, hash tables)
 *   - Handle variable-length protocol messages
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* ========================================================================
 * Section 1: malloc/calloc/realloc Usage
 * ======================================================================== */
static void demo_allocation_functions(void)
{
    printf("=== Section 1: malloc / calloc / realloc ===\n\n");

    /* --- malloc: allocate uninitialized memory --- */
    printf("  --- malloc ---\n");
    int *arr_m = (int *)malloc(5 * sizeof(int));
    if (arr_m == NULL) {
        fprintf(stderr, "  malloc failed!\n");
        return;
    }
    printf("  malloc(5 * sizeof(int)) = %zu bytes allocated\n", 5 * sizeof(int));
    printf("  WARNING: memory is UNINITIALIZED, may contain garbage:\n    ");
    for (int i = 0; i < 5; i++) {
        printf("[%d]=%d ", i, arr_m[i]);
    }
    printf("\n");

    /* Initialize after malloc */
    for (int i = 0; i < 5; i++)
        arr_m[i] = (i + 1) * 10;
    printf("  After manual init:\n    ");
    for (int i = 0; i < 5; i++)
        printf("[%d]=%d ", i, arr_m[i]);
    printf("\n\n");
    free(arr_m);
    arr_m = NULL;  /* Best practice: NULL after free */

    /* --- calloc: allocate and zero-initialize memory --- */
    printf("  --- calloc ---\n");
    int *arr_c = (int *)calloc(5, sizeof(int));
    if (arr_c == NULL) {
        fprintf(stderr, "  calloc failed!\n");
        return;
    }
    printf("  calloc(5, sizeof(int)) = %zu bytes, zero-initialized:\n    ",
           5 * sizeof(int));
    for (int i = 0; i < 5; i++)
        printf("[%d]=%d ", i, arr_c[i]);
    printf("  (all zeros!)\n\n");

    /* --- realloc: resize existing allocation --- */
    printf("  --- realloc ---\n");
    printf("  Starting with 5 ints from calloc.\n");
    for (int i = 0; i < 5; i++)
        arr_c[i] = (i + 1) * 100;

    printf("  Before realloc:\n    ");
    for (int i = 0; i < 5; i++)
        printf("[%d]=%d ", i, arr_c[i]);
    printf("\n");

    /*
     * IMPORTANT: realloc may return a DIFFERENT pointer!
     * Always use a temporary variable. If realloc fails, it returns NULL
     * but does NOT free the original memory.
     */
    int *tmp = (int *)realloc(arr_c, 10 * sizeof(int));
    if (tmp == NULL) {
        fprintf(stderr, "  realloc failed! Original memory still valid.\n");
        free(arr_c);
        return;
    }
    arr_c = tmp;  /* Update to new (possibly different) address */

    printf("  After realloc to 10 ints:\n    ");
    for (int i = 0; i < 10; i++)
        printf("[%d]=%d ", i, arr_c[i]);
    printf("\n");
    printf("  Note: first 5 values preserved, new elements are uninitialized.\n\n");

    free(arr_c);
    arr_c = NULL;
}

/* ========================================================================
 * Section 2: Proper Free Patterns
 * ======================================================================== */

/* A struct that owns dynamically allocated memory */
struct Message {
    char     *data;      /* dynamically allocated payload */
    size_t    data_len;
    char     *sender;    /* dynamically allocated string */
};

/* Proper constructor */
static struct Message *message_create(const char *sender, const char *data)
{
    struct Message *msg = (struct Message *)malloc(sizeof(struct Message));
    if (msg == NULL) return NULL;

    msg->data_len = strlen(data);

    msg->data = (char *)malloc(msg->data_len + 1);
    if (msg->data == NULL) {
        free(msg);
        return NULL;
    }
    memcpy(msg->data, data, msg->data_len + 1);

    msg->sender = (char *)malloc(strlen(sender) + 1);
    if (msg->sender == NULL) {
        free(msg->data);
        free(msg);
        return NULL;
    }
    strcpy(msg->sender, sender);

    return msg;
}

/* Proper destructor: free in reverse order of allocation */
static void message_destroy(struct Message *msg)
{
    if (msg == NULL) return;   /* Safe to call with NULL */
    free(msg->sender);
    msg->sender = NULL;
    free(msg->data);
    msg->data = NULL;
    free(msg);
    /* Note: can't set msg=NULL here (we'd need Message**) */
}

static void demo_free_patterns(void)
{
    printf("=== Section 2: Proper Free Patterns ===\n\n");

    /* Pattern 1: Simple allocation/free */
    printf("  Pattern 1: Simple alloc/free\n");
    char *buf = (char *)malloc(256);
    if (buf) {
        snprintf(buf, 256, "Hello, Network World!");
        printf("    buf = \"%s\"\n", buf);
        free(buf);
        buf = NULL;  /* Prevent dangling pointer */
        printf("    buf freed and set to NULL\n\n");
    }

    /* Pattern 2: Struct with owned pointers */
    printf("  Pattern 2: Struct with owned pointers (constructor/destructor)\n");
    struct Message *msg = message_create("server", "Welcome to the chat!");
    if (msg) {
        printf("    msg->sender = \"%s\"\n", msg->sender);
        printf("    msg->data   = \"%s\" (len=%zu)\n", msg->data, msg->data_len);
        message_destroy(msg);
        msg = NULL;
        printf("    Message destroyed.\n\n");
    }

    /* Pattern 3: Array of dynamically allocated strings */
    printf("  Pattern 3: Array of dynamically allocated strings\n");
    int count = 5;
    char **names = (char **)malloc((size_t)count * sizeof(char *));
    if (names) {
        for (int i = 0; i < count; i++) {
            names[i] = (char *)malloc(32);
            if (names[i]) {
                snprintf(names[i], 32, "client_%d", i);
                printf("    names[%d] = \"%s\"\n", i, names[i]);
            }
        }
        printf("    Freeing in reverse order...\n");
        /* Free each string, then the array of pointers */
        for (int i = count - 1; i >= 0; i--) {
            free(names[i]);
            names[i] = NULL;
        }
        free(names);
        names = NULL;
        printf("    All freed.\n\n");
    }
}

/* ========================================================================
 * Section 3: Common Memory Errors (Explained, Not Executed)
 * ======================================================================== */
static void demo_common_errors(void)
{
    printf("=== Section 3: Common Memory Errors (Educational) ===\n\n");

    /*
     * ERROR 1: Use after free (dangling pointer)
     * -------------------------------------------
     *   int *p = malloc(sizeof(int));
     *   *p = 42;
     *   free(p);
     *   printf("%d\n", *p);   // UNDEFINED BEHAVIOR!
     *                          // May print 42, may crash, may print garbage
     *   FIX: Set p = NULL after free, and check before use.
     */
    printf("  Error 1: Use after free\n");
    printf("    Accessing freed memory is undefined behavior.\n");
    printf("    Fix: set pointer to NULL after free.\n\n");

    /*
     * ERROR 2: Double free
     * ---------------------
     *   int *p = malloc(sizeof(int));
     *   free(p);
     *   free(p);   // UNDEFINED BEHAVIOR! May corrupt heap
     *   FIX: Set p = NULL after free. free(NULL) is safe.
     */
    printf("  Error 2: Double free\n");
    printf("    Freeing the same memory twice corrupts the heap.\n");
    printf("    Fix: set pointer to NULL after free (free(NULL) is safe).\n\n");

    /*
     * ERROR 3: Memory leak
     * ---------------------
     *   void leak_example(void) {
     *       int *p = malloc(sizeof(int));
     *       // ... forgot to free(p) before returning!
     *   }
     *   FIX: Every malloc must have a matching free.
     *   Use Valgrind to detect leaks.
     */
    printf("  Error 3: Memory leak\n");
    printf("    Forgetting to free allocated memory.\n");
    printf("    Fix: every malloc needs a matching free. Use Valgrind.\n\n");

    /*
     * ERROR 4: Buffer overflow
     * -------------------------
     *   char *buf = malloc(10);
     *   strcpy(buf, "This is way too long for the buffer");
     *   // Writes past allocated memory, corrupts heap!
     *   FIX: Use strncpy/snprintf and always track buffer sizes.
     */
    printf("  Error 4: Buffer overflow\n");
    printf("    Writing past the end of allocated memory.\n");
    printf("    Fix: use strncpy/snprintf, track buffer sizes.\n\n");

    /*
     * ERROR 5: Freeing stack memory
     * ------------------------------
     *   int x = 42;
     *   free(&x);   // UNDEFINED BEHAVIOR! Can only free heap memory
     *   FIX: Only free what was returned by malloc/calloc/realloc.
     */
    printf("  Error 5: Freeing stack memory\n");
    printf("    Only free memory from malloc/calloc/realloc.\n\n");

    /*
     * ERROR 6: realloc with original pointer
     * ----------------------------------------
     *   int *p = malloc(10 * sizeof(int));
     *   p = realloc(p, 20 * sizeof(int));  // BUG!
     *   // If realloc fails, p is NULL and original memory is leaked!
     *   FIX: Always use a temporary variable.
     */
    printf("  Error 6: Losing original pointer on realloc failure\n");
    printf("    Always use: tmp = realloc(p, newsize); if (tmp) p = tmp;\n\n");
}

/* ========================================================================
 * Section 4: Memory Leak Detection Concept
 * ======================================================================== */

/*
 * A simple allocation tracker. In real code, you'd use Valgrind,
 * AddressSanitizer (-fsanitize=address), or a custom allocator.
 */
struct AllocRecord {
    void   *ptr;
    size_t  size;
    int     line;
    int     freed;
};

#define MAX_ALLOCS 100
static struct AllocRecord alloc_log[MAX_ALLOCS];
static int alloc_count = 0;

static void *tracked_malloc(size_t size, int line)
{
    void *p = malloc(size);
    if (p && alloc_count < MAX_ALLOCS) {
        alloc_log[alloc_count].ptr   = p;
        alloc_log[alloc_count].size  = size;
        alloc_log[alloc_count].line  = line;
        alloc_log[alloc_count].freed = 0;
        alloc_count++;
    }
    return p;
}

static void tracked_free(void *ptr, int line)
{
    (void)line;  /* suppress unused warning */
    for (int i = 0; i < alloc_count; i++) {
        if (alloc_log[i].ptr == ptr && !alloc_log[i].freed) {
            alloc_log[i].freed = 1;
            free(ptr);
            return;
        }
    }
    fprintf(stderr, "  WARNING: freeing untracked pointer %p at line %d!\n",
            ptr, line);
    free(ptr);
}

static void check_leaks(void)
{
    int leak_count = 0;
    size_t leak_bytes = 0;

    for (int i = 0; i < alloc_count; i++) {
        if (!alloc_log[i].freed) {
            printf("    LEAK: %zu bytes at %p (allocated at line %d)\n",
                   alloc_log[i].size, alloc_log[i].ptr, alloc_log[i].line);
            leak_count++;
            leak_bytes += alloc_log[i].size;
            /* Actually free to prevent real leak in our demo */
            free(alloc_log[i].ptr);
        }
    }

    if (leak_count == 0) {
        printf("    No leaks detected!\n");
    } else {
        printf("    Total: %d leak(s), %zu bytes\n", leak_count, leak_bytes);
    }
}

/* Macros to automatically capture line numbers */
#define TMALLOC(size) tracked_malloc(size, __LINE__)
#define TFREE(ptr)    tracked_free(ptr, __LINE__)

static void demo_leak_detection(void)
{
    printf("=== Section 4: Memory Leak Detection Concept ===\n\n");

    /* Reset tracker */
    alloc_count = 0;
    memset(alloc_log, 0, sizeof(alloc_log));

    /* Allocate some memory */
    char *a = (char *)TMALLOC(100);
    char *b = (char *)TMALLOC(200);
    char *c = (char *)TMALLOC(300);

    printf("  Allocated: a=%p (100B), b=%p (200B), c=%p (300B)\n",
           (void *)a, (void *)b, (void *)c);

    /* Free only 'a' and 'c', intentionally "leak" 'b' */
    TFREE(a);
    TFREE(c);
    printf("  Freed: a and c (intentionally leaking b)\n\n");

    /* Check for leaks */
    printf("  Leak check results:\n");
    check_leaks();

    printf("\n  In practice, use:\n");
    printf("    valgrind --leak-check=full ./program\n");
    printf("    gcc -fsanitize=address -g ./program.c\n\n");
}

/* ========================================================================
 * Section 5: Simple Dynamic Array (Vector)
 * ======================================================================== */

/*
 * A growable dynamic array, similar to std::vector in C++.
 * This is a fundamental data structure for network programming:
 *   - Receive buffer that grows as data arrives
 *   - Connection list that grows/shrinks
 *   - Message queue
 */
struct DynArray {
    int    *data;      /* Pointer to heap-allocated array */
    size_t  size;      /* Number of elements currently stored */
    size_t  capacity;  /* Total allocated slots */
};

static int dynarray_init(struct DynArray *da, size_t initial_cap)
{
    da->data = (int *)malloc(initial_cap * sizeof(int));
    if (da->data == NULL) return -1;
    da->size     = 0;
    da->capacity = initial_cap;
    return 0;
}

static int dynarray_push(struct DynArray *da, int value)
{
    /* Grow if full: double the capacity (amortized O(1) push) */
    if (da->size >= da->capacity) {
        size_t new_cap = da->capacity * 2;
        int *tmp = (int *)realloc(da->data, new_cap * sizeof(int));
        if (tmp == NULL) return -1;
        da->data     = tmp;
        da->capacity = new_cap;
        printf("    [DynArray] Grew capacity: %zu -> %zu\n",
               da->capacity / 2, new_cap);
    }
    da->data[da->size++] = value;
    return 0;
}

static int dynarray_pop(struct DynArray *da, int *out_value)
{
    if (da->size == 0) return -1;
    *out_value = da->data[--da->size];
    return 0;
}

static int dynarray_get(const struct DynArray *da, size_t index, int *out_value)
{
    if (index >= da->size) return -1;
    *out_value = da->data[index];
    return 0;
}

static void dynarray_print(const struct DynArray *da)
{
    printf("    [size=%zu, cap=%zu] ", da->size, da->capacity);
    for (size_t i = 0; i < da->size; i++) {
        printf("%d ", da->data[i]);
    }
    printf("\n");
}

static void dynarray_destroy(struct DynArray *da)
{
    free(da->data);
    da->data     = NULL;
    da->size     = 0;
    da->capacity = 0;
}

static void demo_dynamic_array(void)
{
    printf("=== Section 5: Simple Dynamic Array (Vector) ===\n\n");

    struct DynArray arr;
    if (dynarray_init(&arr, 4) != 0) {
        fprintf(stderr, "  Failed to init dynamic array\n");
        return;
    }

    printf("  Initial state:\n");
    dynarray_print(&arr);

    /* Push elements, observe growth */
    printf("\n  Pushing 10 elements:\n");
    for (int i = 1; i <= 10; i++) {
        dynarray_push(&arr, i * 10);
    }
    printf("  After pushing:\n");
    dynarray_print(&arr);

    /* Random access */
    int val;
    if (dynarray_get(&arr, 3, &val) == 0) {
        printf("\n  arr[3] = %d\n", val);
    }

    /* Pop elements */
    printf("\n  Popping 3 elements:\n");
    for (int i = 0; i < 3; i++) {
        if (dynarray_pop(&arr, &val) == 0) {
            printf("    popped: %d\n", val);
        }
    }
    printf("  After popping:\n");
    dynarray_print(&arr);

    /* Bounds check */
    printf("\n  Bounds check: arr[100] = ");
    if (dynarray_get(&arr, 100, &val) != 0) {
        printf("ERROR (index out of bounds, handled safely)\n");
    }

    /* Cleanup */
    dynarray_destroy(&arr);
    printf("\n  Dynamic array destroyed.\n\n");
}

/* ========================================================================
 * Main: Run all demonstrations
 * ======================================================================== */
int main(void)
{
    printf("╔══════════════════════════════════════════════════════════════╗\n");
    printf("║          Chapter 0: Memory Management                      ║\n");
    printf("║          Network Programming Foundation                    ║\n");
    printf("╚══════════════════════════════════════════════════════════════╝\n\n");

    demo_allocation_functions();
    demo_free_patterns();
    demo_common_errors();
    demo_leak_detection();
    demo_dynamic_array();

    printf("=== All memory management demonstrations complete! ===\n");
    return 0;
}
