/*
 * 01_pointer_basics.c - Pointer Fundamentals for Network Programming
 *
 * Compilation:
 *   gcc -Wall -Wextra -g -o 01_pointer_basics 01_pointer_basics.c
 *
 * This file demonstrates the essential pointer concepts that are critical
 * for network programming: address manipulation, pointer arithmetic,
 * void pointers (used heavily with socket buffers), and the relationship
 * between arrays and pointers.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* ========================================================================
 * Section 1: Pointer Declaration, Dereferencing, and Address-Of
 * ======================================================================== */
static void demo_pointer_basics(void)
{
    printf("=== Section 1: Pointer Declaration, Dereferencing, Address-Of ===\n\n");

    int   value = 42;
    int  *ptr   = &value;   /* & is the address-of operator */

    printf("  value        = %d\n", value);
    printf("  &value       = %p    (address of 'value' in memory)\n", (void *)&value);
    printf("  ptr          = %p    (pointer holds the address)\n", (void *)ptr);
    printf("  *ptr         = %d    (dereference: read the value at address)\n", *ptr);

    /* Modify the original variable through the pointer */
    *ptr = 100;
    printf("\n  After *ptr = 100:\n");
    printf("  value        = %d    (original variable changed!)\n", value);
    printf("  *ptr         = %d\n", *ptr);

    /* Multiple pointers can point to the same variable */
    int *ptr2 = &value;
    printf("\n  ptr2 also points to value:\n");
    printf("  ptr == ptr2  ? %s\n", (ptr == ptr2) ? "YES" : "NO");
    printf("  *ptr2        = %d\n\n", *ptr2);
}

/* ========================================================================
 * Section 2: Pointer Arithmetic
 * ======================================================================== */
static void demo_pointer_arithmetic(void)
{
    printf("=== Section 2: Pointer Arithmetic ===\n\n");

    /*
     * Key insight: pointer arithmetic is scaled by the size of the
     * pointed-to type. This is fundamental for iterating over buffers
     * in network programming.
     */

    /* Integer pointer arithmetic */
    int arr_int[] = {10, 20, 30, 40, 50};
    int *ip = arr_int;

    printf("  int array: sizeof(int) = %zu bytes\n", sizeof(int));
    for (int i = 0; i < 5; i++) {
        printf("    ip + %d = %p, *(ip + %d) = %d\n",
               i, (void *)(ip + i), i, *(ip + i));
    }

    /* Character pointer arithmetic */
    char arr_char[] = {'A', 'B', 'C', 'D', 'E'};
    char *cp = arr_char;

    printf("\n  char array: sizeof(char) = %zu byte\n", sizeof(char));
    for (int i = 0; i < 5; i++) {
        printf("    cp + %d = %p, *(cp + %d) = '%c'\n",
               i, (void *)(cp + i), i, *(cp + i));
    }

    /*
     * Notice: int* increments by 4 bytes (typically), char* by 1 byte.
     * The compiler automatically scales pointer arithmetic by sizeof(*ptr).
     */
    printf("\n  Address difference demonstration:\n");
    printf("    (ip+1) - ip in bytes: %td\n",
           (char *)(ip + 1) - (char *)ip);  /* Should be sizeof(int) */
    printf("    (cp+1) - cp in bytes: %td\n",
           (char *)(cp + 1) - (char *)cp);  /* Should be sizeof(char) = 1 */

    /* Pointer subtraction: distance between two elements */
    int *start = &arr_int[0];
    int *end   = &arr_int[4];
    printf("\n  Pointer subtraction (end - start): %td elements\n\n",
           end - start);
}

/* ========================================================================
 * Section 3: void* and Casting
 * ======================================================================== */
static void demo_void_pointer(void)
{
    printf("=== Section 3: void* and Casting ===\n\n");

    /*
     * void* is the "generic pointer" in C. It can hold any data pointer.
     * This is heavily used in network programming:
     *   - send()/recv() take void* buffers
     *   - malloc() returns void*
     *   - struct sockaddr* is cast to/from sockaddr_in*, sockaddr_in6*
     */

    int    ival = 42;
    double dval = 3.14;
    char   cval = 'X';

    void *generic;

    /* void* can point to any type without explicit cast in C */
    generic = &ival;
    printf("  void* -> int:    %d\n", *(int *)generic);

    generic = &dval;
    printf("  void* -> double: %.2f\n", *(double *)generic);

    generic = &cval;
    printf("  void* -> char:   '%c'\n", *(char *)generic);

    /*
     * IMPORTANT: You cannot dereference a void* directly.
     *   *generic = 10;   // ERROR: void* has no size information
     * You must cast it first.
     */

    /* Practical example: a generic print function */
    printf("\n  Practical: using void* to write a generic swap\n");
    int a = 10, b = 20;
    printf("    Before swap: a=%d, b=%d\n", a, b);

    /* Generic swap using memcpy and void* */
    char temp[sizeof(int)];
    memcpy(temp, &a,    sizeof(int));
    memcpy(&a,   &b,    sizeof(int));
    memcpy(&b,   temp,  sizeof(int));
    printf("    After swap:  a=%d, b=%d\n\n", a, b);
}

/* ========================================================================
 * Section 4: NULL Pointer Check
 * ======================================================================== */
static void demo_null_pointer(void)
{
    printf("=== Section 4: NULL Pointer Check ===\n\n");

    /*
     * NULL indicates "this pointer doesn't point to anything valid."
     * Always check pointers before dereferencing, especially:
     *   - Return values from malloc(), calloc()
     *   - Return values from socket functions
     *   - Parameters passed into your functions
     */

    int *ptr = NULL;

    printf("  ptr = %p (NULL)\n", (void *)ptr);
    printf("  ptr == NULL ? %s\n", (ptr == NULL) ? "YES" : "NO");

    /* Safe dereferencing pattern */
    if (ptr != NULL) {
        printf("  *ptr = %d\n", *ptr);
    } else {
        printf("  Cannot dereference NULL pointer (would crash!)\n");
    }

    /* Common pattern: allocate and check */
    ptr = malloc(sizeof(int));
    if (ptr == NULL) {
        fprintf(stderr, "  malloc failed!\n");
        return;
    }
    *ptr = 999;
    printf("  After malloc: *ptr = %d\n", *ptr);
    free(ptr);

    /*
     * Best practice: set pointer to NULL after free.
     * This prevents "dangling pointer" bugs.
     */
    ptr = NULL;
    printf("  After free:   ptr = %p (set to NULL)\n\n", (void *)ptr);
}

/* ========================================================================
 * Section 5: Pointer to Pointer
 * ======================================================================== */
static void allocate_buffer(char **buf, size_t size)
{
    /*
     * To modify a pointer in the caller, we need a pointer-to-pointer.
     * This pattern is common in C APIs (e.g., getline, strtol).
     */
    *buf = malloc(size);
    if (*buf != NULL) {
        memset(*buf, 0, size);
        snprintf(*buf, size, "Hello from allocated buffer!");
    }
}

static void demo_pointer_to_pointer(void)
{
    printf("=== Section 5: Pointer to Pointer ===\n\n");

    int   val = 42;
    int  *p   = &val;
    int **pp  = &p;

    printf("  val  = %d\n", val);
    printf("  *p   = %d    (one level of indirection)\n", *p);
    printf("  **pp = %d    (two levels of indirection)\n", **pp);
    printf("  &val = %p\n", (void *)&val);
    printf("  p    = %p    (points to val)\n", (void *)p);
    printf("  &p   = %p\n", (void *)&p);
    printf("  pp   = %p    (points to p)\n", (void *)pp);

    /* Modify val through pp */
    **pp = 99;
    printf("\n  After **pp = 99:  val = %d\n", val);

    /* Practical use: function that allocates memory for caller */
    printf("\n  Practical: allocating buffer via pointer-to-pointer:\n");
    char *buffer = NULL;
    allocate_buffer(&buffer, 64);
    if (buffer != NULL) {
        printf("    buffer = \"%s\"\n", buffer);
        free(buffer);
        buffer = NULL;
    }
    printf("\n");
}

/* ========================================================================
 * Section 6: Array Name Decay to Pointer
 * ======================================================================== */
static void print_array(int *arr, size_t len)
{
    /*
     * When an array is passed to a function, it "decays" to a pointer
     * to its first element. The function receives int*, not int[5].
     */
    printf("    Inside function: sizeof(arr) = %zu (pointer size!)\n",
           sizeof(arr));
    printf("    Elements: ");
    for (size_t i = 0; i < len; i++) {
        printf("%d ", arr[i]);  /* arr[i] is equivalent to *(arr + i) */
    }
    printf("\n");
}

static void demo_array_decay(void)
{
    printf("=== Section 6: Array Name Decay to Pointer ===\n\n");

    int arr[] = {10, 20, 30, 40, 50};

    /*
     * In most expressions, the array name "arr" decays to a pointer
     * to its first element: &arr[0]
     */
    printf("  arr            = %p\n", (void *)arr);
    printf("  &arr[0]        = %p    (same address!)\n", (void *)&arr[0]);

    /* These are equivalent ways to access elements */
    printf("\n  Equivalent access methods:\n");
    printf("    arr[2]       = %d\n", arr[2]);
    printf("    *(arr + 2)   = %d\n", *(arr + 2));
    printf("    2[arr]       = %d    (yes, this works! a[b] == *(a+b) == b[a])\n",
           2[arr]);

    /* Array decays when passed to function */
    printf("\n  Passing array to function:\n");
    print_array(arr, 5);
    printf("\n");
}

/* ========================================================================
 * Section 7: Pointer vs Array Differences (sizeof)
 * ======================================================================== */
static void demo_pointer_vs_array(void)
{
    printf("=== Section 7: Pointer vs Array Differences (sizeof) ===\n\n");

    /*
     * Although arrays decay to pointers in many contexts, they are
     * NOT the same thing. The key difference is sizeof.
     */

    int  arr[5] = {1, 2, 3, 4, 5};
    int *ptr     = arr;

    printf("  sizeof(arr) = %zu bytes  (entire array: 5 * %zu)\n",
           sizeof(arr), sizeof(int));
    printf("  sizeof(ptr) = %zu bytes  (just a pointer)\n", sizeof(ptr));

    /* This is how we compute array length - only works with actual arrays! */
    size_t arr_len = sizeof(arr) / sizeof(arr[0]);
    printf("  Array length = sizeof(arr)/sizeof(arr[0]) = %zu\n", arr_len);

    /*
     * WARNING: This does NOT work with pointers!
     * sizeof(ptr)/sizeof(ptr[0]) gives pointer_size/element_size,
     * which is meaningless.
     */
    printf("  sizeof(ptr)/sizeof(ptr[0]) = %zu  (WRONG! meaningless)\n",
           sizeof(ptr) / sizeof(ptr[0]));

    /* Another difference: array names are NOT assignable (not lvalues) */
    printf("\n  Other differences:\n");
    printf("    ptr can be reassigned (ptr++, ptr = ...) - it's a variable\n");
    printf("    arr cannot be reassigned (arr++ is a compile error) - it's not a variable\n");
    printf("    &arr gives a pointer to the ENTIRE array: int(*)[5]\n");
    printf("    &ptr gives a pointer to the pointer variable: int**\n");

    printf("\n  &arr  = %p  (pointer to array of 5 ints)\n", (void *)&arr);
    printf("  &ptr  = %p  (pointer to pointer variable)\n", (void *)&ptr);
    printf("  sizeof(*(&arr)) = %zu  (entire array)\n", sizeof(*(&arr)));
    printf("  sizeof(*(&ptr)) = %zu  (just a pointer)\n\n", sizeof(*(&ptr)));

    /* Practical tip for network programming */
    printf("  --- Network Programming Tip ---\n");
    printf("  When passing buffers to send()/recv(), always pass the size\n");
    printf("  explicitly. Never rely on sizeof() inside the function, because\n");
    printf("  the array will have decayed to a pointer by then.\n\n");
}

/* ========================================================================
 * Main: Run all demonstrations
 * ======================================================================== */
int main(void)
{
    printf("╔══════════════════════════════════════════════════════════════╗\n");
    printf("║          Chapter 0: Pointer Basics                         ║\n");
    printf("║          Network Programming Foundation                    ║\n");
    printf("╚══════════════════════════════════════════════════════════════╝\n\n");

    demo_pointer_basics();
    demo_pointer_arithmetic();
    demo_void_pointer();
    demo_null_pointer();
    demo_pointer_to_pointer();
    demo_array_decay();
    demo_pointer_vs_array();

    printf("=== All pointer demonstrations complete! ===\n");
    return 0;
}
