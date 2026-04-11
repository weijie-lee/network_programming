/*
 * 06_function_pointer.c - Function Pointers and Callbacks
 *
 * Compilation:
 *   gcc -Wall -Wextra -g -o 06_function_pointer 06_function_pointer.c
 *
 * This file demonstrates function pointers in C, which are heavily used
 * in network programming for:
 *   - Callback-based event handling (epoll, libevent, libuv)
 *   - Protocol handler dispatch tables
 *   - Custom comparators for sorting connections
 *   - Plugin/extension architectures
 *   - Signal handlers
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* ========================================================================
 * Section 1: Basic Function Pointer Syntax
 * ======================================================================== */

/* Some functions with the same signature: int func(int, int) */
static int add(int a, int b)      { return a + b; }
static int subtract(int a, int b) { return a - b; }
static int multiply(int a, int b) { return a * b; }
static int divide_safe(int a, int b)
{
    if (b == 0) {
        fprintf(stderr, "  [divide] Division by zero!\n");
        return 0;
    }
    return a / b;
}

static void demo_basic_syntax(void)
{
    printf("=== Section 1: Basic Function Pointer Syntax ===\n\n");

    /*
     * A function pointer declaration:
     *   return_type (*pointer_name)(param_types...)
     *
     * The parentheses around *pointer_name are essential!
     * Without them: int *fp(int, int) declares a function returning int*
     */

    /* Declare and assign a function pointer */
    int (*fp)(int, int);

    fp = add;
    printf("  fp = add:      fp(10, 3) = %d\n", fp(10, 3));

    fp = subtract;
    printf("  fp = subtract: fp(10, 3) = %d\n", fp(10, 3));

    fp = multiply;
    printf("  fp = multiply: fp(10, 3) = %d\n", fp(10, 3));

    fp = divide_safe;
    printf("  fp = divide:   fp(10, 3) = %d\n", fp(10, 3));

    /*
     * Note: both &add and add are valid. The function name
     * automatically decays to a function pointer (like arrays).
     * Similarly, (*fp)(10,3) and fp(10,3) are both valid for calling.
     */
    printf("\n  Equivalences:\n");
    printf("    add == &add ? %s\n",
           (void (*)(void))(uintptr_t)add == (void (*)(void))(uintptr_t)&add ? "YES" : "NO");
    printf("    fp(10,3) == (*fp)(10,3) == %d\n\n", (*fp)(10, 3));
}

/* ========================================================================
 * Section 2: typedef for Function Pointers
 * ======================================================================== */

/*
 * typedef makes function pointer types much more readable.
 * Without typedef: int (*)(int, int)   -- hard to read
 * With typedef:    binary_op_t         -- self-documenting
 */
typedef int (*binary_op_t)(int, int);

/* Now we can use binary_op_t as a regular type */
static int apply_operation(binary_op_t op, int a, int b)
{
    if (op == NULL) {
        fprintf(stderr, "  [apply_operation] NULL function pointer!\n");
        return 0;
    }
    return op(a, b);
}

/* typedef for a void callback */
typedef void (*log_callback_t)(const char *message);

static void log_to_stdout(const char *message)
{
    printf("    [STDOUT] %s\n", message);
}

static void log_to_stderr(const char *message)
{
    fprintf(stderr, "    [STDERR] %s\n", message);
}

static void demo_typedef(void)
{
    printf("=== Section 2: typedef for Function Pointers ===\n\n");

    /* Use the typedef'd type */
    binary_op_t operations[] = {add, subtract, multiply, divide_safe};
    const char *op_names[]   = {"add", "subtract", "multiply", "divide"};

    printf("  Using typedef'd binary_op_t:\n");
    for (int i = 0; i < 4; i++) {
        printf("    apply_operation(%s, 20, 5) = %d\n",
               op_names[i], apply_operation(operations[i], 20, 5));
    }

    /* Configurable logging */
    printf("\n  Configurable logger:\n");
    log_callback_t logger = log_to_stdout;
    logger("This goes to stdout");

    logger = log_to_stderr;
    logger("This goes to stderr");

    printf("\n");
}

/* ========================================================================
 * Section 3: Callback Pattern
 * ======================================================================== */

/*
 * A callback is a function pointer passed to another function to be
 * called later. This is the foundation of event-driven programming
 * used in network servers.
 */

/* Event types for our simple event system */
typedef enum {
    EVENT_DATA_RECEIVED,
    EVENT_CONNECTION_CLOSED,
    EVENT_TIMEOUT,
    EVENT_ERROR
} event_type_t;

static const char *event_name(event_type_t type)
{
    switch (type) {
        case EVENT_DATA_RECEIVED:     return "DATA_RECEIVED";
        case EVENT_CONNECTION_CLOSED: return "CONNECTION_CLOSED";
        case EVENT_TIMEOUT:           return "TIMEOUT";
        case EVENT_ERROR:             return "ERROR";
    }
    return "UNKNOWN";
}

/* Callback type: called when an event occurs */
typedef void (*event_callback_t)(event_type_t type, void *data, void *user_ctx);

/* Simulate processing with a callback */
static void process_events(event_callback_t callback, void *user_ctx)
{
    /* Simulate some events occurring */
    char msg1[] = "Hello from client";
    callback(EVENT_DATA_RECEIVED, msg1, user_ctx);

    callback(EVENT_TIMEOUT, NULL, user_ctx);

    int error_code = -1;
    callback(EVENT_ERROR, &error_code, user_ctx);

    callback(EVENT_CONNECTION_CLOSED, NULL, user_ctx);
}

/* User-defined callback implementation */
static void my_event_handler(event_type_t type, void *data, void *user_ctx)
{
    int *event_count = (int *)user_ctx;
    (*event_count)++;

    printf("    Event #%d: %s", *event_count, event_name(type));

    switch (type) {
        case EVENT_DATA_RECEIVED:
            printf(" - data: \"%s\"", (char *)data);
            break;
        case EVENT_ERROR:
            printf(" - code: %d", *(int *)data);
            break;
        default:
            break;
    }
    printf("\n");
}

static void demo_callback_pattern(void)
{
    printf("=== Section 3: Callback Pattern ===\n\n");

    /*
     * The callback pattern decouples the event producer from the consumer.
     * The event loop doesn't know what the callback does; it just calls it.
     * This is exactly how epoll-based servers work.
     */

    int event_count = 0;
    printf("  Processing events with callback:\n");
    process_events(my_event_handler, &event_count);
    printf("  Total events processed: %d\n\n", event_count);
}

/* ========================================================================
 * Section 4: qsort with Custom Comparator
 * ======================================================================== */

/* A connection record */
struct Connection {
    int    fd;
    char   ip[16];
    int    port;
    size_t bytes_sent;
};

/* Comparator: sort by file descriptor */
static int cmp_by_fd(const void *a, const void *b)
{
    const struct Connection *ca = (const struct Connection *)a;
    const struct Connection *cb = (const struct Connection *)b;
    return (ca->fd > cb->fd) - (ca->fd < cb->fd);  /* Safe int comparison */
}

/* Comparator: sort by bytes sent (descending) */
static int cmp_by_bytes_desc(const void *a, const void *b)
{
    const struct Connection *ca = (const struct Connection *)a;
    const struct Connection *cb = (const struct Connection *)b;
    /* Reversed comparison for descending order */
    return (cb->bytes_sent > ca->bytes_sent) - (cb->bytes_sent < ca->bytes_sent);
}

/* Comparator: sort by IP address (string comparison) */
static int cmp_by_ip(const void *a, const void *b)
{
    const struct Connection *ca = (const struct Connection *)a;
    const struct Connection *cb = (const struct Connection *)b;
    return strcmp(ca->ip, cb->ip);
}

static void print_connections(const struct Connection *conns, size_t n,
                               const char *label)
{
    printf("  %s:\n", label);
    printf("    %-4s %-16s %-6s %s\n", "FD", "IP", "Port", "BytesSent");
    for (size_t i = 0; i < n; i++) {
        printf("    %-4d %-16s %-6d %zu\n",
               conns[i].fd, conns[i].ip, conns[i].port, conns[i].bytes_sent);
    }
    printf("\n");
}

static void demo_qsort(void)
{
    printf("=== Section 4: qsort with Custom Comparator ===\n\n");

    /*
     * qsort() uses a function pointer for the comparison function.
     * Signature: void qsort(void *base, size_t nmemb, size_t size,
     *                        int (*compar)(const void *, const void *))
     */

    struct Connection conns[] = {
        {5,  "192.168.1.100", 8080, 1024},
        {3,  "10.0.0.50",     9090, 4096},
        {8,  "172.16.0.1",    3000, 512},
        {1,  "192.168.1.1",   80,   8192},
        {12, "10.0.0.1",      443,  2048},
    };
    size_t n = sizeof(conns) / sizeof(conns[0]);

    print_connections(conns, n, "Original order");

    /* Sort by file descriptor */
    qsort(conns, n, sizeof(conns[0]), cmp_by_fd);
    print_connections(conns, n, "Sorted by FD (ascending)");

    /* Sort by bytes sent (descending) */
    qsort(conns, n, sizeof(conns[0]), cmp_by_bytes_desc);
    print_connections(conns, n, "Sorted by bytes sent (descending)");

    /* Sort by IP */
    qsort(conns, n, sizeof(conns[0]), cmp_by_ip);
    print_connections(conns, n, "Sorted by IP (lexicographic)");
}

/* ========================================================================
 * Section 5: Array of Function Pointers (Command Dispatch Table)
 * ======================================================================== */

/*
 * A dispatch table maps command names to handler functions.
 * This pattern is used in network servers for handling different
 * protocol commands (e.g., HTTP methods, FTP commands, Redis commands).
 */

typedef int (*command_handler_t)(const char *args);

struct CommandEntry {
    const char        *name;
    command_handler_t  handler;
    const char        *description;
};

/* Command handlers */
static int cmd_help(const char *args)
{
    (void)args;
    printf("    Available commands: HELP, PING, ECHO, QUIT, STAT\n");
    return 0;
}

static int cmd_ping(const char *args)
{
    (void)args;
    printf("    PONG\n");
    return 0;
}

static int cmd_echo(const char *args)
{
    printf("    %s\n", args ? args : "(empty)");
    return 0;
}

static int cmd_quit(const char *args)
{
    (void)args;
    printf("    Goodbye!\n");
    return 1;  /* Signal to exit */
}

static int cmd_stat(const char *args)
{
    (void)args;
    printf("    Connections: 42, Uptime: 3600s, Memory: 128MB\n");
    return 0;
}

/* The dispatch table */
static const struct CommandEntry command_table[] = {
    {"HELP", cmd_help, "Show available commands"},
    {"PING", cmd_ping, "Test connectivity"},
    {"ECHO", cmd_echo, "Echo back the arguments"},
    {"QUIT", cmd_quit, "Close the connection"},
    {"STAT", cmd_stat, "Show server statistics"},
    {NULL,   NULL,     NULL}  /* Sentinel: marks end of table */
};

static int dispatch_command(const char *cmd_name, const char *args)
{
    for (int i = 0; command_table[i].name != NULL; i++) {
        if (strcmp(cmd_name, command_table[i].name) == 0) {
            return command_table[i].handler(args);
        }
    }
    printf("    Unknown command: %s\n", cmd_name);
    return -1;
}

static void demo_dispatch_table(void)
{
    printf("=== Section 5: Command Dispatch Table ===\n\n");

    /* Print the dispatch table */
    printf("  Command table:\n");
    for (int i = 0; command_table[i].name != NULL; i++) {
        printf("    %-6s - %s (handler at %p)\n",
               command_table[i].name,
               command_table[i].description,
               (void *)(uintptr_t)command_table[i].handler);
    }

    /* Simulate incoming commands */
    printf("\n  Simulating command processing:\n");
    const char *commands[][2] = {
        {"PING", NULL},
        {"ECHO", "Hello, Server!"},
        {"STAT", NULL},
        {"HELP", NULL},
        {"INVALID", NULL},
        {"QUIT", NULL},
    };

    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++) {
        printf("  > %s %s\n", commands[i][0],
               commands[i][1] ? commands[i][1] : "");
        int ret = dispatch_command(commands[i][0], commands[i][1]);
        if (ret == 1) break;  /* QUIT received */
    }
    printf("\n");
}

/* ========================================================================
 * Section 6: Simple Event Handler Pattern
 * ======================================================================== */

/*
 * This demonstrates a more complete event handler system, similar to
 * what you'd see in a network event loop (simplified epoll pattern).
 */

#define MAX_HANDLERS 16

typedef enum {
    EV_READ,
    EV_WRITE,
    EV_CLOSE,
    EV_TIMER,
    EV_TYPE_COUNT   /* Must be last: gives us the count of event types */
} ev_type_t;

static const char *ev_type_name(ev_type_t type)
{
    static const char *names[] = {"READ", "WRITE", "CLOSE", "TIMER"};
    if (type < EV_TYPE_COUNT) return names[type];
    return "UNKNOWN";
}

/* Event data passed to handlers */
struct Event {
    ev_type_t type;
    int       fd;
    void     *data;
    size_t    data_len;
};

/* Handler function signature */
typedef void (*ev_handler_t)(const struct Event *ev, void *ctx);

/* Event handler registry */
struct EventLoop {
    struct {
        ev_handler_t  handler;
        void         *ctx;
    } handlers[EV_TYPE_COUNT][MAX_HANDLERS];
    int handler_count[EV_TYPE_COUNT];
};

static void eventloop_init(struct EventLoop *loop)
{
    memset(loop, 0, sizeof(*loop));
}

static int eventloop_register(struct EventLoop *loop, ev_type_t type,
                               ev_handler_t handler, void *ctx)
{
    if (type >= EV_TYPE_COUNT) return -1;
    int idx = loop->handler_count[type];
    if (idx >= MAX_HANDLERS) return -1;

    loop->handlers[type][idx].handler = handler;
    loop->handlers[type][idx].ctx     = ctx;
    loop->handler_count[type]++;
    return 0;
}

static void eventloop_dispatch(struct EventLoop *loop, const struct Event *ev)
{
    if (ev->type >= EV_TYPE_COUNT) return;

    int count = loop->handler_count[ev->type];
    for (int i = 0; i < count; i++) {
        loop->handlers[ev->type][i].handler(
            ev, loop->handlers[ev->type][i].ctx);
    }
}

/* Example handlers */
static void on_read_log(const struct Event *ev, void *ctx)
{
    int *counter = (int *)ctx;
    (*counter)++;
    printf("    [Logger] READ on fd %d, %zu bytes (total reads: %d)\n",
           ev->fd, ev->data_len, *counter);
}

static void on_read_process(const struct Event *ev, void *ctx)
{
    (void)ctx;
    printf("    [Processor] Processing data from fd %d: \"%.*s\"\n",
           ev->fd, (int)ev->data_len, (char *)ev->data);
}

static void on_close(const struct Event *ev, void *ctx)
{
    (void)ctx;
    printf("    [Cleanup] Connection fd %d closed.\n", ev->fd);
}

static void on_timer(const struct Event *ev, void *ctx)
{
    (void)ev;
    int *ticks = (int *)ctx;
    (*ticks)++;
    printf("    [Timer] Tick #%d\n", *ticks);
}

static void demo_event_handler(void)
{
    printf("=== Section 6: Simple Event Handler Pattern ===\n\n");

    struct EventLoop loop;
    eventloop_init(&loop);

    int read_count = 0;
    int timer_ticks = 0;

    /* Register multiple handlers for READ events */
    eventloop_register(&loop, EV_READ, on_read_log, &read_count);
    eventloop_register(&loop, EV_READ, on_read_process, NULL);

    /* Register handlers for other events */
    eventloop_register(&loop, EV_CLOSE, on_close, NULL);
    eventloop_register(&loop, EV_TIMER, on_timer, &timer_ticks);

    printf("  Registered handlers:\n");
    for (int t = 0; t < EV_TYPE_COUNT; t++) {
        printf("    %s: %d handler(s)\n",
               ev_type_name((ev_type_t)t), loop.handler_count[t]);
    }

    /* Simulate events */
    printf("\n  Dispatching events:\n\n");

    char data1[] = "GET / HTTP/1.1";
    struct Event ev1 = {EV_READ, 5, data1, strlen(data1)};
    printf("  Event: READ on fd 5\n");
    eventloop_dispatch(&loop, &ev1);

    printf("\n");
    struct Event ev2 = {EV_TIMER, -1, NULL, 0};
    printf("  Event: TIMER\n");
    eventloop_dispatch(&loop, &ev2);

    printf("\n");
    char data2[] = "POST /api/data";
    struct Event ev3 = {EV_READ, 8, data2, strlen(data2)};
    printf("  Event: READ on fd 8\n");
    eventloop_dispatch(&loop, &ev3);

    printf("\n");
    struct Event ev4 = {EV_CLOSE, 5, NULL, 0};
    printf("  Event: CLOSE on fd 5\n");
    eventloop_dispatch(&loop, &ev4);

    printf("\n  Summary: %d reads processed, %d timer ticks\n\n",
           read_count, timer_ticks);
}

/* ========================================================================
 * Main: Run all demonstrations
 * ======================================================================== */
int main(void)
{
    printf("╔══════════════════════════════════════════════════════════════╗\n");
    printf("║          Chapter 0: Function Pointers & Callbacks          ║\n");
    printf("║          Network Programming Foundation                    ║\n");
    printf("╚══════════════════════════════════════════════════════════════╝\n\n");

    demo_basic_syntax();
    demo_typedef();
    demo_callback_pattern();
    demo_qsort();
    demo_dispatch_table();
    demo_event_handler();

    printf("=== All function pointer demonstrations complete! ===\n");
    return 0;
}
