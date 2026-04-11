/*
 * 07_errno_error_handling.c - Error Handling for Network Programming
 *
 * Compilation:
 *   gcc -Wall -Wextra -g -o 07_errno_error_handling 07_errno_error_handling.c
 *
 * This file demonstrates robust error handling patterns in C, which is
 * absolutely critical for network programming because:
 *   - System calls fail frequently (connections refused, timeouts, etc.)
 *   - Network conditions are unpredictable
 *   - Proper error handling prevents resource leaks (fd leaks, memory leaks)
 *   - Good error messages are essential for debugging production servers
 */

#define _GNU_SOURCE    /* For some errno constants */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <stdarg.h>
#include <time.h>

/* ========================================================================
 * Section 1: errno Usage After System Calls
 * ======================================================================== */
static void demo_errno_basics(void)
{
    printf("=== Section 1: errno Basics ===\n\n");

    /*
     * errno is a thread-local variable set by system calls and some
     * library functions when they fail. Key rules:
     *
     * 1. errno is ONLY meaningful immediately after a function that
     *    sets it returns an error indication (usually -1 or NULL).
     * 2. Successful calls do NOT reset errno to 0.
     * 3. Always check the return value FIRST, then check errno.
     * 4. errno can be changed by ANY subsequent system call.
     *    Save it immediately if you need it later.
     */

    printf("  Rule: Check return value first, then errno.\n\n");

    /* Example 1: Opening a file that doesn't exist */
    errno = 0;  /* Explicitly clear (optional, but good for demo) */
    int fd = open("/nonexistent/file/path", O_RDONLY);
    if (fd == -1) {
        int saved_errno = errno;  /* Save immediately! */
        printf("  open() failed:\n");
        printf("    Return value: %d\n", fd);
        printf("    errno value:  %d\n", saved_errno);
        printf("    errno name:   ENOENT (%d)\n", ENOENT);
        printf("    Match:        %s\n\n",
               saved_errno == ENOENT ? "YES" : "NO");
    }

    /* Example 2: Writing to a read-only file descriptor */
    fd = open("/dev/null", O_RDONLY);
    if (fd != -1) {
        ssize_t ret = write(fd, "test", 4);
        if (ret == -1) {
            printf("  write() to read-only fd failed:\n");
            printf("    errno = %d (%s)\n", errno, strerror(errno));
        }
        close(fd);
    }

    /* Example 3: Common errno values in network programming */
    printf("\n  Common errno values for network programming:\n");
    printf("    EACCES      (%2d): Permission denied\n", EACCES);
    printf("    EAGAIN      (%2d): Try again (non-blocking I/O)\n", EAGAIN);
    printf("    ECONNREFUSED(%2d): Connection refused\n", ECONNREFUSED);
    printf("    ECONNRESET  (%2d): Connection reset by peer\n", ECONNRESET);
    printf("    EINTR       (%2d): Interrupted system call\n", EINTR);
    printf("    EINVAL      (%2d): Invalid argument\n", EINVAL);
    printf("    EMFILE      (%2d): Too many open files\n", EMFILE);
    printf("    ENOMEM      (%2d): Out of memory\n", ENOMEM);
    printf("    EPIPE       (%2d): Broken pipe\n", EPIPE);
    printf("    ETIMEDOUT   (%2d): Connection timed out\n\n", ETIMEDOUT);
}

/* ========================================================================
 * Section 2: perror and strerror
 * ======================================================================== */
static void demo_perror_strerror(void)
{
    printf("=== Section 2: perror() and strerror() ===\n\n");

    /*
     * perror(prefix): prints "prefix: error description\n" to stderr
     * strerror(errnum): returns the error string for a given errno value
     *
     * strerror_r(): thread-safe version (use in multi-threaded servers)
     */

    /* Force an error to demonstrate */
    int fd = open("/no/such/file", O_RDONLY);
    if (fd == -1) {
        int saved_errno = errno;

        /* Method 1: perror - prints to stderr */
        printf("  Method 1: perror()\n");
        printf("    Output goes to stderr: ");
        fflush(stdout);  /* Flush stdout before stderr output */
        perror("open(\"/no/such/file\")");

        /* Method 2: strerror - returns string */
        printf("  Method 2: strerror()\n");
        printf("    strerror(%d) = \"%s\"\n", saved_errno,
               strerror(saved_errno));

        /* Method 3: strerror_r - thread-safe */
        printf("  Method 3: strerror_r() [thread-safe]\n");
        char errbuf[256];
        /*
         * Note: there are two versions of strerror_r:
         *   XSI (POSIX): returns int
         *   GNU: returns char*
         * _GNU_SOURCE gives us the GNU version.
         */
        char *errstr = strerror_r(saved_errno, errbuf, sizeof(errbuf));
        printf("    strerror_r(%d) = \"%s\"\n", saved_errno, errstr);

        /* Method 4: Custom formatted error message */
        printf("  Method 4: Custom formatted message\n");
        fprintf(stderr, "    [ERROR] Failed to open file: %s (errno=%d)\n",
                strerror(saved_errno), saved_errno);
    }
    printf("\n");
}

/* ========================================================================
 * Section 3: Wrapper Functions for System Calls
 * ======================================================================== */

/*
 * Wrapper functions encapsulate error handling and retry logic,
 * keeping the main code clean. This is a common pattern in
 * network programming libraries (e.g., Stevens' unp.h).
 */

/* Log levels for our error reporting */
typedef enum {
    LOG_DEBUG,
    LOG_INFO,
    LOG_WARN,
    LOG_ERROR,
    LOG_FATAL
} log_level_t;

static const char *log_level_str(log_level_t level)
{
    static const char *names[] = {"DEBUG", "INFO", "WARN", "ERROR", "FATAL"};
    return (level <= LOG_FATAL) ? names[level] : "UNKNOWN";
}

/* Logging function (simplified; real code would write to file/syslog) */
static void log_msg(log_level_t level, const char *fmt, ...)
{
    /* Get current time */
    time_t now = time(NULL);
    struct tm tm_buf;
    localtime_r(&now, &tm_buf);
    char timebuf[32];
    strftime(timebuf, sizeof(timebuf), "%H:%M:%S", &tm_buf);

    fprintf(stderr, "    [%s][%-5s] ", timebuf, log_level_str(level));

    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);

    fprintf(stderr, "\n");
}

/* Wrapper: open() with error logging */
static int safe_open(const char *path, int flags, mode_t mode)
{
    int fd;
    do {
        fd = open(path, flags, mode);
    } while (fd == -1 && errno == EINTR);  /* Retry on interrupt */

    if (fd == -1) {
        log_msg(LOG_ERROR, "open(\"%s\"): %s", path, strerror(errno));
    }
    return fd;
}

/* Wrapper: close() with error logging */
static int safe_close(int fd)
{
    if (fd < 0) return 0;  /* Already closed or invalid */

    int ret;
    do {
        ret = close(fd);
    } while (ret == -1 && errno == EINTR);

    if (ret == -1) {
        log_msg(LOG_WARN, "close(fd=%d): %s", fd, strerror(errno));
    }
    return ret;
}

/* Wrapper: write() that handles partial writes */
static ssize_t write_all(int fd, const void *buf, size_t count)
{
    const char *ptr = (const char *)buf;
    size_t remaining = count;

    while (remaining > 0) {
        ssize_t written = write(fd, ptr, remaining);
        if (written == -1) {
            if (errno == EINTR) continue;      /* Retry on interrupt */
            if (errno == EAGAIN) continue;     /* Retry on would-block */
            log_msg(LOG_ERROR, "write(fd=%d): %s", fd, strerror(errno));
            return -1;
        }
        ptr       += written;
        remaining -= (size_t)written;
    }
    return (ssize_t)count;
}

/* Wrapper: read() that handles interrupts */
static ssize_t safe_read(int fd, void *buf, size_t count)
{
    ssize_t n;
    do {
        n = read(fd, buf, count);
    } while (n == -1 && errno == EINTR);

    if (n == -1) {
        log_msg(LOG_ERROR, "read(fd=%d): %s", fd, strerror(errno));
    }
    return n;
}

/* Wrapper: malloc() that logs on failure */
static void *safe_malloc(size_t size)
{
    void *ptr = malloc(size);
    if (ptr == NULL && size > 0) {
        log_msg(LOG_FATAL, "malloc(%zu): %s", size, strerror(errno));
    }
    return ptr;
}

static void demo_wrapper_functions(void)
{
    printf("=== Section 3: Wrapper Functions ===\n\n");

    printf("  Demonstrating safe wrapper functions:\n\n");

    /* Test safe_open with valid file */
    printf("  Opening /dev/null:\n");
    int fd = safe_open("/dev/null", O_WRONLY, 0);
    if (fd != -1) {
        printf("    Success: fd = %d\n", fd);

        /* Write using write_all */
        const char *msg = "test data";
        ssize_t ret = write_all(fd, msg, strlen(msg));
        printf("    write_all returned: %zd\n", ret);

        safe_close(fd);
        printf("    File closed.\n\n");
    }

    /* Test safe_open with invalid file */
    printf("  Opening non-existent file:\n");
    fd = safe_open("/nonexistent/path/file.txt", O_RDONLY, 0);
    if (fd == -1) {
        printf("    Failed as expected (error logged above).\n\n");
    }

    /* Test safe_read from a pipe */
    printf("  Testing safe_read from /dev/null:\n");
    fd = safe_open("/dev/null", O_RDONLY, 0);
    if (fd != -1) {
        char buf[64];
        ssize_t n = safe_read(fd, buf, sizeof(buf));
        printf("    Read %zd bytes (0 = EOF from /dev/null)\n", n);
        safe_close(fd);
    }

    /* Test safe_malloc */
    printf("\n  Testing safe_malloc:\n");
    char *ptr = (char *)safe_malloc(1024);
    if (ptr) {
        printf("    Allocated 1024 bytes successfully.\n");
        free(ptr);
    }
    printf("\n");
}

/* ========================================================================
 * Section 4: Goto-Based Cleanup Pattern
 * ======================================================================== */

/*
 * The goto-based cleanup pattern is THE standard way to handle errors
 * with multiple resource acquisitions in C. It's used extensively in
 * the Linux kernel and network programming.
 *
 * The pattern:
 *   1. Acquire resources in order
 *   2. On error, goto the appropriate cleanup label
 *   3. Cleanup labels are in REVERSE order of acquisition
 *   4. Each label frees its resource, then falls through to the next
 */

/* Simulated "connection setup" with multiple resources */
static int setup_connection(const char *config_path)
{
    int ret = -1;  /* Default: failure */
    int config_fd = -1;
    char *buffer = NULL;
    char *hostname = NULL;
    int server_fd = -1;

    printf("    Step 1: Opening config file...\n");
    config_fd = open(config_path, O_RDONLY);
    if (config_fd == -1) {
        log_msg(LOG_ERROR, "Failed to open config: %s", strerror(errno));
        goto cleanup;  /* Nothing to clean up yet */
    }
    printf("    Step 1: OK (fd=%d)\n", config_fd);

    printf("    Step 2: Allocating buffer...\n");
    buffer = (char *)malloc(4096);
    if (buffer == NULL) {
        log_msg(LOG_ERROR, "Failed to allocate buffer");
        goto cleanup_config;  /* Must close config_fd */
    }
    printf("    Step 2: OK\n");

    printf("    Step 3: Allocating hostname...\n");
    hostname = strdup("example.com");
    if (hostname == NULL) {
        log_msg(LOG_ERROR, "Failed to allocate hostname");
        goto cleanup_buffer;  /* Must free buffer and close config_fd */
    }
    printf("    Step 3: OK (hostname=%s)\n", hostname);

    printf("    Step 4: Creating server socket...\n");
    /*
     * Simulate socket creation that might fail.
     * In real code: server_fd = socket(AF_INET, SOCK_STREAM, 0);
     */
    server_fd = open("/dev/null", O_RDWR);  /* Simulate with /dev/null */
    if (server_fd == -1) {
        log_msg(LOG_ERROR, "Failed to create socket: %s", strerror(errno));
        goto cleanup_hostname;  /* Must free hostname, buffer, close config */
    }
    printf("    Step 4: OK (fd=%d)\n", server_fd);

    /* All resources acquired successfully! */
    printf("    All resources acquired. Doing work...\n");
    ret = 0;  /* Success! */

    /*
     * Cleanup in REVERSE order. Each label frees one resource,
     * then falls through to the next. This is elegant and correct.
     */
    /* On success, we also clean up (close config, etc.) */
    close(server_fd);
cleanup_hostname:
    free(hostname);
cleanup_buffer:
    free(buffer);
cleanup_config:
    close(config_fd);
cleanup:
    return ret;
}

static void demo_goto_cleanup(void)
{
    printf("=== Section 4: Goto-Based Cleanup Pattern ===\n\n");

    printf("  --- Test 1: All resources available ---\n");
    /* Create a temporary config file */
    const char *tmpfile = "/tmp/test_config_07.tmp";
    int tfd = open(tmpfile, O_CREAT | O_WRONLY, 0644);
    if (tfd != -1) {
        write(tfd, "config=test\n", 12);
        close(tfd);
    }

    int result = setup_connection(tmpfile);
    printf("    Result: %s\n\n", result == 0 ? "SUCCESS" : "FAILURE");

    /* Clean up temp file */
    unlink(tmpfile);

    printf("  --- Test 2: Config file doesn't exist ---\n");
    result = setup_connection("/nonexistent/config.txt");
    printf("    Result: %s\n\n", result == 0 ? "SUCCESS" : "FAILURE");

    /*
     * The goto pattern advantages:
     * 1. Each resource is freed exactly once
     * 2. No deeply nested if-else chains
     * 3. The cleanup path is clear and readable
     * 4. Adding a new resource only requires one new label
     *
     * Alternative: Use a single cleanup label with NULL checks
     */
    printf("  Alternative: Single cleanup with NULL checks:\n");
    printf("    cleanup:\n");
    printf("      if (server_fd != -1) close(server_fd);\n");
    printf("      free(hostname);  /* free(NULL) is safe */\n");
    printf("      free(buffer);    /* free(NULL) is safe */\n");
    printf("      if (config_fd != -1) close(config_fd);\n");
    printf("      return ret;\n\n");
}

/* ========================================================================
 * Section 5: Error Handling Best Practices for Network Programming
 * ======================================================================== */

/*
 * Demonstrate a realistic error handling pattern for a network server
 * initialization sequence.
 */

/* Error codes for our application */
typedef enum {
    APP_OK         =  0,
    APP_ERR_CONFIG = -1,
    APP_ERR_SOCKET = -2,
    APP_ERR_BIND   = -3,
    APP_ERR_LISTEN = -4,
    APP_ERR_MEMORY = -5,
} app_error_t;

static const char *app_strerror(app_error_t err)
{
    switch (err) {
        case APP_OK:         return "Success";
        case APP_ERR_CONFIG: return "Configuration error";
        case APP_ERR_SOCKET: return "Socket creation failed";
        case APP_ERR_BIND:   return "Bind failed";
        case APP_ERR_LISTEN: return "Listen failed";
        case APP_ERR_MEMORY: return "Memory allocation failed";
    }
    return "Unknown error";
}

/* Demonstrate errno-specific handling for network operations */
static void demo_network_error_patterns(void)
{
    printf("  --- Handling Specific errno Values ---\n\n");

    printf("  Pattern: Retry on transient errors\n");
    printf("    while (1) {\n");
    printf("        ssize_t n = recv(fd, buf, sizeof(buf), 0);\n");
    printf("        if (n > 0) {\n");
    printf("            process_data(buf, n);\n");
    printf("        } else if (n == 0) {\n");
    printf("            // Peer closed connection\n");
    printf("            break;\n");
    printf("        } else { // n == -1\n");
    printf("            if (errno == EINTR)  continue; // Signal interrupted\n");
    printf("            if (errno == EAGAIN) continue; // Non-blocking, no data yet\n");
    printf("            // Real error\n");
    printf("            log_error(\"recv: %%s\", strerror(errno));\n");
    printf("            break;\n");
    printf("        }\n");
    printf("    }\n\n");

    printf("  Pattern: Handle EADDRINUSE on bind()\n");
    printf("    if (bind(fd, addr, addrlen) == -1) {\n");
    printf("        if (errno == EADDRINUSE) {\n");
    printf("            // Set SO_REUSEADDR and retry, or use different port\n");
    printf("            setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));\n");
    printf("            bind(fd, addr, addrlen); // retry\n");
    printf("        }\n");
    printf("    }\n\n");
}

static void demo_best_practices(void)
{
    printf("=== Section 5: Error Handling Best Practices ===\n\n");

    /* Custom application error codes */
    printf("  --- Application Error Codes ---\n\n");
    printf("  Define your own error codes for application-level errors:\n");
    for (int i = 0; i >= -5; i--) {
        printf("    %2d: %s\n", i, app_strerror((app_error_t)i));
    }
    printf("\n");

    /* Network-specific error patterns */
    demo_network_error_patterns();

    /* Best practices summary */
    printf("  === Error Handling Best Practices Summary ===\n\n");

    printf("  1. ALWAYS check return values of system calls\n");
    printf("     Bad:  write(fd, buf, len);\n");
    printf("     Good: if (write(fd, buf, len) == -1) { handle error }\n\n");

    printf("  2. Save errno immediately after the failed call\n");
    printf("     Bad:  if (connect(...) == -1) {\n");
    printf("              log(\"error\");  // This may change errno!\n");
    printf("              if (errno == ECONNREFUSED) ...\n");
    printf("           }\n");
    printf("     Good: if (connect(...) == -1) {\n");
    printf("              int saved = errno;\n");
    printf("              log(\"error: %%s\", strerror(saved));\n");
    printf("              if (saved == ECONNREFUSED) ...\n");
    printf("           }\n\n");

    printf("  3. Handle EINTR (interrupted system call)\n");
    printf("     Wrap blocking calls in do...while(errno==EINTR)\n\n");

    printf("  4. Handle partial writes\n");
    printf("     write() may write fewer bytes than requested.\n");
    printf("     Loop until all bytes are written (see write_all above).\n\n");

    printf("  5. Use goto-based cleanup for multi-resource functions\n");
    printf("     Prevents resource leaks on error paths.\n\n");

    printf("  6. Log errors with context\n");
    printf("     Include: function name, arguments, errno, strerror.\n");
    printf("     Bad:  \"Error occurred\"\n");
    printf("     Good: \"connect(192.168.1.1:8080): Connection refused (errno=111)\"\n\n");

    printf("  7. Distinguish fatal vs recoverable errors\n");
    printf("     EAGAIN/EINTR: retry (transient)\n");
    printf("     ECONNRESET:   close connection, accept new ones\n");
    printf("     EMFILE:       fatal for accept(), need more fd limit\n");
    printf("     ENOMEM:       usually fatal\n\n");

    printf("  8. Use wrapper functions to reduce boilerplate\n");
    printf("     Encapsulate retry logic and error logging.\n\n");

    printf("  9. Initialize all file descriptors to -1, pointers to NULL\n");
    printf("     Makes cleanup code safe: free(NULL) is ok, close(-1) is not.\n\n");

    printf("  10. Test error paths!\n");
    printf("      Use fault injection, LD_PRELOAD, or Chaos Monkey.\n\n");
}

/* ========================================================================
 * Main: Run all demonstrations
 * ======================================================================== */
int main(void)
{
    printf("╔══════════════════════════════════════════════════════════════╗\n");
    printf("║          Chapter 0: errno & Error Handling                 ║\n");
    printf("║          Network Programming Foundation                    ║\n");
    printf("╚══════════════════════════════════════════════════════════════╝\n\n");

    demo_errno_basics();
    demo_perror_strerror();
    demo_wrapper_functions();
    demo_goto_cleanup();
    demo_best_practices();

    printf("=== All error handling demonstrations complete! ===\n");
    return 0;
}
