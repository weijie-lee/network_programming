/*
 * 04_string_operations.c - String Handling for Network Programming
 *
 * Compilation:
 *   gcc -Wall -Wextra -g -o 04_string_operations 04_string_operations.c
 *
 * This file demonstrates safe string handling in C. Proper string
 * management is critical for network programming because:
 *   - Protocol messages often contain text (HTTP, SMTP, etc.)
 *   - Buffer overflows in string handling are the #1 security vulnerability
 *   - Null termination issues cause crashes and data corruption
 *   - String parsing is needed for protocol implementation
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* ========================================================================
 * Helper: Print a buffer showing all bytes including null terminator
 * ======================================================================== */
static void print_buffer(const char *buf, size_t size, const char *label)
{
    printf("  %s (%zu bytes):\n", label, size);
    printf("    Content: \"");
    for (size_t i = 0; i < size; i++) {
        if (buf[i] == '\0')
            printf("\\0");
        else if (buf[i] >= 32 && buf[i] < 127)
            putchar(buf[i]);
        else
            printf("\\x%02x", (unsigned char)buf[i]);
    }
    printf("\"\n    Hex:     ");
    for (size_t i = 0; i < size; i++) {
        printf("%02x ", (unsigned char)buf[i]);
    }
    printf("\n");
}

/* ========================================================================
 * Section 1: strcpy vs strncpy vs snprintf
 * ======================================================================== */
static void demo_copy_functions(void)
{
    printf("=== Section 1: strcpy vs strncpy vs snprintf ===\n\n");

    char src[] = "Hello, Network World!";

    /* --- strcpy: simple but DANGEROUS --- */
    printf("  --- strcpy (unsafe, avoid in new code) ---\n");
    char dest1[50];
    strcpy(dest1, src);
    printf("    strcpy result: \"%s\"\n", dest1);
    printf("    DANGER: No bounds checking! If src > dest size, overflow!\n\n");

    /* --- strncpy: safer but has gotchas --- */
    printf("  --- strncpy (safer, but tricky) ---\n");

    /* Case A: destination large enough */
    char dest2[50];
    memset(dest2, 'X', sizeof(dest2));  /* Fill with X to show padding */
    strncpy(dest2, src, sizeof(dest2));
    printf("    Case A (dest large enough):\n");
    print_buffer(dest2, 30, "dest2");
    printf("    strncpy pads remaining bytes with '\\0' (wasteful for large buffers)\n\n");

    /* Case B: destination too small - NO null terminator! */
    char dest3[10];
    memset(dest3, 0, sizeof(dest3));
    strncpy(dest3, src, sizeof(dest3));
    printf("    Case B (dest too small, 10 bytes):\n");
    print_buffer(dest3, sizeof(dest3), "dest3");
    printf("    WARNING: No null terminator when src >= dest size!\n");
    printf("    Must manually add: dest3[sizeof(dest3)-1] = '\\0';\n\n");

    /* --- snprintf: RECOMMENDED approach --- */
    printf("  --- snprintf (RECOMMENDED) ---\n");

    /* Case A: dest large enough */
    char dest4[50];
    int written = snprintf(dest4, sizeof(dest4), "%s", src);
    printf("    Case A: snprintf returned %d, dest4=\"%s\"\n", written, dest4);

    /* Case B: dest too small - ALWAYS null-terminated! */
    char dest5[10];
    written = snprintf(dest5, sizeof(dest5), "%s", src);
    printf("    Case B (10 bytes): snprintf returned %d (would need %d+1 bytes)\n",
           written, written);
    printf("    dest5=\"%s\" (truncated but null-terminated!)\n", dest5);
    printf("    Truncation detected: written(%d) >= sizeof(dest5)(%zu)\n\n",
           written, sizeof(dest5));

    /* snprintf for formatted strings */
    char dest6[64];
    snprintf(dest6, sizeof(dest6), "Client %s:%d connected (fd=%d)",
             "192.168.1.100", 8080, 5);
    printf("    Formatted: \"%s\"\n\n", dest6);
}

/* ========================================================================
 * Section 2: Buffer Overflow Demonstration (Safe Version)
 * ======================================================================== */
static void demo_buffer_overflow(void)
{
    printf("=== Section 2: Buffer Overflow Awareness ===\n\n");

    /*
     * We demonstrate the CONCEPT of buffer overflow without actually
     * causing one. In real attacks, this is used to overwrite return
     * addresses on the stack.
     */

    /* Safe demonstration: show what would happen conceptually */
    printf("  Stack layout concept:\n");
    printf("    ┌────────────────┐ High address\n");
    printf("    │  return addr   │ <- attacker wants to overwrite this\n");
    printf("    ├────────────────┤\n");
    printf("    │  saved EBP     │\n");
    printf("    ├────────────────┤\n");
    printf("    │  buffer[8]     │ <- if we write past here, we corrupt above\n");
    printf("    │  buffer[0..7]  │\n");
    printf("    └────────────────┘ Low address\n\n");

    /* Safe version: always use bounded functions */
    char safe_buf[16];
    const char *user_input = "This is a very long input that would overflow a 16-byte buffer";

    printf("  Buffer size: %zu\n", sizeof(safe_buf));
    printf("  Input length: %zu\n", strlen(user_input));

    /* WRONG way (commented out):
     *   strcpy(safe_buf, user_input);  // OVERFLOW!
     */

    /* RIGHT way: */
    snprintf(safe_buf, sizeof(safe_buf), "%s", user_input);
    printf("  Safe copy result: \"%s\"\n", safe_buf);
    printf("  Truncated at %zu chars (buffer preserved!)\n\n", strlen(safe_buf));

    /* Defense mechanisms */
    printf("  Defenses against buffer overflow:\n");
    printf("    1. Use snprintf() instead of sprintf()/strcpy()\n");
    printf("    2. Use strncpy() with manual null termination\n");
    printf("    3. Always validate input length before copying\n");
    printf("    4. Compile with -fstack-protector-strong\n");
    printf("    5. Use AddressSanitizer: gcc -fsanitize=address\n\n");
}

/* ========================================================================
 * Section 3: String Comparison, Searching, Tokenizing
 * ======================================================================== */
static void demo_string_operations(void)
{
    printf("=== Section 3: Comparison, Searching, Tokenizing ===\n\n");

    /* --- String comparison --- */
    printf("  --- String Comparison ---\n");
    const char *s1 = "Hello";
    const char *s2 = "Hello";
    const char *s3 = "hello";
    const char *s4 = "Help";

    printf("    strcmp(\"%s\", \"%s\") = %d (equal)\n", s1, s2, strcmp(s1, s2));
    printf("    strcmp(\"%s\", \"%s\") = %d (case differs)\n", s1, s3, strcmp(s1, s3));
    printf("    strcmp(\"%s\", \"%s\") = %d (l < p, so negative)\n", s1, s4, strcmp(s1, s4));

    /* Case-insensitive comparison (POSIX, not standard C) */
    printf("    strcasecmp(\"%s\", \"%s\") = %d (case-insensitive)\n",
           s1, s3, strcasecmp(s1, s3));

    /* Compare only first N characters */
    printf("    strncmp(\"%s\", \"%s\", 3) = %d (first 3 chars: \"Hel\"==\"Hel\")\n\n",
           s1, s4, strncmp(s1, s4, 3));

    /* --- String searching --- */
    printf("  --- String Searching ---\n");
    const char *haystack = "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n";

    /* Find first occurrence of a character */
    char *p = strchr(haystack, ' ');
    if (p) {
        printf("    First space at offset %td: \"%.*s...\"\n",
               p - haystack, 20, p);
    }

    /* Find last occurrence of a character */
    p = strrchr(haystack, '\n');
    if (p) {
        printf("    Last newline at offset %td\n", p - haystack);
    }

    /* Find a substring */
    p = strstr(haystack, "Content-Type");
    if (p) {
        printf("    Found \"Content-Type\" at offset %td\n", p - haystack);
    }

    p = strstr(haystack, "Content-Length");
    printf("    Found \"Content-Length\"? %s\n\n", p ? "YES" : "NO");

    /* --- String tokenizing --- */
    printf("  --- String Tokenizing (strtok) ---\n");

    /*
     * WARNING: strtok modifies the original string and uses static state.
     * Use strtok_r (reentrant version) for thread-safe code.
     */
    char csv[] = "192.168.1.1,8080,TCP,ESTABLISHED";
    printf("    Original: \"%s\"\n", csv);
    printf("    Tokens (comma-delimited):\n");

    char *saveptr;
    char *token = strtok_r(csv, ",", &saveptr);
    int field = 0;
    const char *field_names[] = {"IP", "Port", "Protocol", "State"};

    while (token != NULL) {
        printf("      %s: \"%s\"\n",
               field < 4 ? field_names[field] : "???", token);
        token = strtok_r(NULL, ",", &saveptr);
        field++;
    }

    /* Note: original string is destroyed! */
    printf("    After strtok, original csv = \"%s\" (modified!)\n\n", csv);

    /* --- strlen --- */
    printf("  --- strlen ---\n");
    const char *msg = "Hello";
    printf("    strlen(\"%s\") = %zu (does NOT include null terminator)\n", msg, strlen(msg));
    printf("    sizeof(\"Hello\")  = %zu (includes null terminator, only for literals)\n\n",
           sizeof("Hello"));
}

/* ========================================================================
 * Section 4: Building a Safe String Copy Function
 * ======================================================================== */

/*
 * safe_strcpy: a robust string copy function suitable for network programming.
 *
 * Features:
 *   - Always null-terminates the destination
 *   - Returns the number of characters copied (not including '\0')
 *   - Returns -1 if truncation occurred
 *   - Handles NULL pointers gracefully
 *
 * This is similar to strlcpy() from BSD, which is not available on all systems.
 */
static int safe_strcpy(char *dst, size_t dst_size, const char *src)
{
    if (dst == NULL || dst_size == 0) {
        return -1;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return 0;
    }

    size_t src_len = strlen(src);
    size_t copy_len = (src_len < dst_size - 1) ? src_len : (dst_size - 1);

    memcpy(dst, src, copy_len);
    dst[copy_len] = '\0';

    /* Return -1 if truncated, otherwise return chars copied */
    return (src_len >= dst_size) ? -1 : (int)copy_len;
}

/*
 * safe_strcat: safely concatenate strings.
 */
static int safe_strcat(char *dst, size_t dst_size, const char *src)
{
    if (dst == NULL || dst_size == 0 || src == NULL) {
        return -1;
    }

    size_t dst_len = strlen(dst);
    if (dst_len >= dst_size - 1) {
        return -1;  /* No room */
    }

    size_t remaining = dst_size - dst_len - 1;
    size_t src_len = strlen(src);
    size_t copy_len = (src_len < remaining) ? src_len : remaining;

    memcpy(dst + dst_len, src, copy_len);
    dst[dst_len + copy_len] = '\0';

    return (src_len > remaining) ? -1 : (int)(dst_len + copy_len);
}

static void demo_safe_string_functions(void)
{
    printf("=== Section 4: Safe String Copy Function ===\n\n");

    char buf[20];
    int result;

    /* Test 1: Normal copy */
    result = safe_strcpy(buf, sizeof(buf), "Hello");
    printf("  Test 1 (normal): result=%d, buf=\"%s\"\n", result, buf);

    /* Test 2: Truncation */
    result = safe_strcpy(buf, sizeof(buf),
                         "This is a very long string that will be truncated");
    printf("  Test 2 (truncation): result=%d, buf=\"%s\"\n", result, buf);

    /* Test 3: NULL source */
    result = safe_strcpy(buf, sizeof(buf), NULL);
    printf("  Test 3 (NULL src): result=%d, buf=\"%s\"\n", result, buf);

    /* Test 4: Concatenation */
    safe_strcpy(buf, sizeof(buf), "Hello");
    result = safe_strcat(buf, sizeof(buf), ", World!");
    printf("  Test 4 (concat): result=%d, buf=\"%s\"\n", result, buf);

    /* Test 5: Concatenation with truncation */
    safe_strcpy(buf, sizeof(buf), "Hello, World!");
    result = safe_strcat(buf, sizeof(buf), " This will be truncated");
    printf("  Test 5 (concat trunc): result=%d, buf=\"%s\"\n", result, buf);

    /* Practical example: building an HTTP response line */
    printf("\n  Practical: Building an HTTP response line:\n");
    char response[64];
    safe_strcpy(response, sizeof(response), "HTTP/1.1 ");
    safe_strcat(response, sizeof(response), "200");
    safe_strcat(response, sizeof(response), " ");
    safe_strcat(response, sizeof(response), "OK");
    safe_strcat(response, sizeof(response), "\r\n");
    printf("    response = \"%s\"\n\n", response);
}

/* ========================================================================
 * Section 5: Common Pitfalls with Null Termination
 * ======================================================================== */
static void demo_null_termination_pitfalls(void)
{
    printf("=== Section 5: Null Termination Pitfalls ===\n\n");

    /* Pitfall 1: strncpy may not null-terminate */
    printf("  Pitfall 1: strncpy without null termination\n");
    char buf1[5];
    strncpy(buf1, "Hello, World!", sizeof(buf1));
    /* buf1 now contains {'H','e','l','l','o'} - NO null terminator! */
    /* printf("%s", buf1) would read past the buffer! */
    printf("    strncpy(buf1, \"Hello, World!\", 5) -> no null terminator!\n");
    buf1[sizeof(buf1) - 1] = '\0';  /* Always do this after strncpy */
    printf("    After manual fix: buf1=\"%s\"\n\n", buf1);

    /* Pitfall 2: Reading received network data as a string */
    printf("  Pitfall 2: Network data may not be null-terminated\n");
    char recv_buf[32];
    /* Simulate receiving data from a socket (recv doesn't add '\0') */
    const char network_data[] = {72, 101, 108, 108, 111};  /* "Hello" without \0 */
    size_t bytes_received = sizeof(network_data);
    memcpy(recv_buf, network_data, bytes_received);
    /* WRONG: printf("Received: %s\n", recv_buf); -- undefined behavior! */
    /* RIGHT: manually null-terminate */
    recv_buf[bytes_received] = '\0';
    printf("    After manually adding '\\0': recv_buf=\"%s\"\n\n", recv_buf);

    /* Pitfall 3: Off-by-one in buffer allocation */
    printf("  Pitfall 3: Off-by-one in buffer allocation\n");
    const char *name = "Hello";
    size_t name_len = strlen(name);
    /* WRONG: char *copy = malloc(name_len);  -- 1 byte short for '\0' */
    /* RIGHT: */
    char *copy = (char *)malloc(name_len + 1);  /* +1 for null terminator */
    if (copy) {
        memcpy(copy, name, name_len + 1);  /* Copy including the '\0' */
        printf("    Correct allocation: malloc(strlen+1) = %zu bytes\n", name_len + 1);
        printf("    copy = \"%s\"\n", copy);
        free(copy);
    }
    printf("\n");

    /* Pitfall 4: Embedded null bytes in binary data */
    printf("  Pitfall 4: Embedded nulls in binary data\n");
    char data[] = {'A', 'B', '\0', 'C', 'D'};
    printf("    strlen reports: %zu (stops at embedded null)\n", strlen(data));
    printf("    Actual data length: %zu bytes\n", sizeof(data));
    printf("    Lesson: For binary data, always track length separately.\n");
    printf("    Never use strlen() on data from recv()!\n\n");

    /* Summary of best practices */
    printf("  === String Safety Best Practices ===\n");
    printf("  1. Use snprintf() for all string formatting\n");
    printf("  2. Always null-terminate after strncpy()\n");
    printf("  3. Allocate strlen()+1 bytes for string copies\n");
    printf("  4. Track buffer sizes explicitly (don't rely on strlen for binary)\n");
    printf("  5. After recv(), always null-terminate before treating as string\n");
    printf("  6. Use strtok_r() instead of strtok() for thread safety\n\n");
}

/* ========================================================================
 * Main: Run all demonstrations
 * ======================================================================== */
int main(void)
{
    printf("╔══════════════════════════════════════════════════════════════╗\n");
    printf("║          Chapter 0: String Operations                      ║\n");
    printf("║          Network Programming Foundation                    ║\n");
    printf("╚══════════════════════════════════════════════════════════════╝\n\n");

    demo_copy_functions();
    demo_buffer_overflow();
    demo_string_operations();
    demo_safe_string_functions();
    demo_null_termination_pitfalls();

    printf("=== All string operation demonstrations complete! ===\n");
    return 0;
}
