/*
 * 05_byte_operations.c - Byte-Level and Bitwise Operations
 *
 * Compilation:
 *   gcc -Wall -Wextra -g -o 05_byte_operations 05_byte_operations.c
 *
 * This file demonstrates byte and bit manipulation, which is essential
 * for network programming because:
 *   - Network protocols use specific bit layouts in headers
 *   - Byte order (endianness) conversion is constantly needed
 *   - Flag fields use individual bits (e.g., TCP flags)
 *   - File permissions, socket options use bitmasks
 *   - Efficient set membership testing with bit arrays
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* ========================================================================
 * Helper: Print a value in binary
 * ======================================================================== */
static void print_binary(uint32_t value, int bits, const char *label)
{
    printf("  %-20s = 0x%0*X = ", label, (bits + 3) / 4, value);
    for (int i = bits - 1; i >= 0; i--) {
        printf("%c", (value >> i) & 1 ? '1' : '0');
        if (i % 4 == 0 && i > 0) printf("_");
    }
    printf(" (decimal %u)\n", value);
}

/* ========================================================================
 * Section 1: memcpy, memset, memcmp
 * ======================================================================== */
static void demo_mem_functions(void)
{
    printf("=== Section 1: memcpy, memset, memcmp ===\n\n");

    /* --- memset: fill memory with a byte value --- */
    printf("  --- memset ---\n");
    char buffer[16];

    memset(buffer, 0, sizeof(buffer));      /* Zero out */
    printf("    After memset(buf, 0, 16):   all zeros\n");

    memset(buffer, 'A', 10);                /* Fill with 'A' */
    buffer[10] = '\0';
    printf("    After memset(buf, 'A', 10): \"%s\"\n", buffer);

    memset(buffer, 0xFF, sizeof(buffer));   /* Fill with 0xFF */
    printf("    After memset(buf, 0xFF, 16): ");
    for (int i = 0; i < 16; i++) printf("%02X ", (unsigned char)buffer[i]);
    printf("\n\n");

    /*
     * WARNING: memset sets each BYTE to the value, not each int/word.
     * memset(arr, 1, sizeof(arr)) does NOT set each int to 1!
     */
    int arr[4];
    memset(arr, 0, sizeof(arr));   /* Correct: zero out */
    printf("    memset(int_arr, 0, 16):  %d %d %d %d (correct zeros)\n",
           arr[0], arr[1], arr[2], arr[3]);

    memset(arr, 1, sizeof(arr));
    printf("    memset(int_arr, 1, 16):  0x%08X (NOT 1! Each byte is 0x01)\n\n",
           arr[0]);

    /* --- memcpy: copy raw bytes --- */
    printf("  --- memcpy ---\n");
    char src[] = "Hello, World!";
    char dst[32];
    memcpy(dst, src, strlen(src) + 1);  /* +1 for null terminator */
    printf("    memcpy result: \"%s\"\n", dst);

    /* Copy with known size (no overlap allowed!) */
    uint32_t src_val = 0xDEADBEEF;
    uint32_t dst_val;
    memcpy(&dst_val, &src_val, sizeof(uint32_t));
    printf("    memcpy uint32: 0x%08X\n", dst_val);

    /* For overlapping regions, use memmove */
    char overlap[] = "ABCDEFGHIJ";
    printf("    Before memmove: \"%s\"\n", overlap);
    memmove(overlap + 2, overlap, 5);  /* Overlapping! */
    printf("    After memmove(buf+2, buf, 5): \"%s\"\n\n", overlap);

    /* --- memcmp: compare raw bytes --- */
    printf("  --- memcmp ---\n");
    char a[] = {0x01, 0x02, 0x03, 0x04};
    char b[] = {0x01, 0x02, 0x03, 0x04};
    char c[] = {0x01, 0x02, 0x03, 0x05};

    printf("    memcmp(a, b, 4) = %d (equal)\n", memcmp(a, b, 4));
    printf("    memcmp(a, c, 4) = %d (a < c at byte 3)\n", memcmp(a, c, 4));
    printf("    memcmp(c, a, 4) = %d (c > a at byte 3)\n\n", memcmp(c, a, 4));
}

/* ========================================================================
 * Section 2: Copying Structs with memcpy
 * ======================================================================== */

struct PacketHeader {
    uint8_t  version;
    uint8_t  type;
    uint16_t length;
    uint32_t seq_num;
};

static void demo_struct_memcpy(void)
{
    printf("=== Section 2: Copying Structs with memcpy ===\n\n");

    /* Create a header */
    struct PacketHeader original = {
        .version = 1,
        .type    = 0x0A,
        .length  = 1024,
        .seq_num = 42
    };

    /* Method 1: Direct assignment (compiler handles it) */
    struct PacketHeader copy1 = original;
    printf("  Method 1 (assignment): ver=%u type=0x%02X len=%u seq=%u\n",
           copy1.version, copy1.type, copy1.length, copy1.seq_num);

    /* Method 2: memcpy (useful when working with raw buffers) */
    struct PacketHeader copy2;
    memcpy(&copy2, &original, sizeof(struct PacketHeader));
    printf("  Method 2 (memcpy):     ver=%u type=0x%02X len=%u seq=%u\n",
           copy2.version, copy2.type, copy2.length, copy2.seq_num);

    /*
     * Practical use case: extracting a header from a network buffer.
     * When you recv() data, it arrives as raw bytes. You copy them
     * into a struct to interpret the fields.
     */
    printf("\n  Practical: Extracting header from raw buffer\n");
    uint8_t raw_buffer[8];
    memcpy(raw_buffer, &original, sizeof(raw_buffer));

    printf("    Raw bytes: ");
    for (size_t i = 0; i < sizeof(raw_buffer); i++)
        printf("%02X ", raw_buffer[i]);
    printf("\n");

    struct PacketHeader parsed;
    memcpy(&parsed, raw_buffer, sizeof(parsed));
    printf("    Parsed: ver=%u type=0x%02X len=%u seq=%u\n\n",
           parsed.version, parsed.type, parsed.length, parsed.seq_num);

    /* Compare two structs with memcmp */
    printf("  Comparing structs with memcmp:\n");
    printf("    original == copy1 ? %s\n",
           memcmp(&original, &copy1, sizeof(original)) == 0 ? "YES" : "NO");
    copy1.seq_num = 999;
    printf("    After modifying copy1.seq_num:\n");
    printf("    original == copy1 ? %s\n\n",
           memcmp(&original, &copy1, sizeof(original)) == 0 ? "YES" : "NO");
}

/* ========================================================================
 * Section 3: Bitwise Operations - AND, OR, XOR, NOT, Shifts
 * ======================================================================== */
static void demo_bitwise_ops(void)
{
    printf("=== Section 3: Bitwise Operations ===\n\n");

    uint8_t a = 0b11001010;  /* 0xCA = 202 */
    uint8_t b = 0b10110101;  /* 0xB5 = 181 */

    print_binary(a, 8, "a");
    print_binary(b, 8, "b");
    printf("\n");

    /* AND: both bits must be 1 */
    print_binary(a & b, 8, "a & b  (AND)");
    printf("    Use: masking/extracting specific bits\n\n");

    /* OR: either bit can be 1 */
    print_binary(a | b, 8, "a | b  (OR)");
    printf("    Use: setting/enabling specific bits\n\n");

    /* XOR: bits must differ */
    print_binary(a ^ b, 8, "a ^ b  (XOR)");
    printf("    Use: toggling bits, simple checksums\n\n");

    /* NOT: invert all bits */
    print_binary((uint8_t)~a, 8, "~a     (NOT)");
    printf("    Use: creating inverse masks\n\n");

    /* Left shift: multiply by powers of 2 */
    uint8_t val = 0x01;
    print_binary(val, 8, "val");
    print_binary(val << 1, 8, "val << 1");
    print_binary(val << 4, 8, "val << 4");
    printf("    Use: positioning bits, fast multiplication\n\n");

    /* Right shift: divide by powers of 2 */
    val = 0x80;
    print_binary(val, 8, "val");
    print_binary(val >> 1, 8, "val >> 1");
    print_binary(val >> 4, 8, "val >> 4");
    printf("    Use: extracting high bits, fast division\n\n");
}

/* ========================================================================
 * Section 4: Flag Manipulation with Bitmasks
 * ======================================================================== */

/* Define flags as powers of 2 (each occupies one bit) */
#define FLAG_READABLE    (1U << 0)   /* Bit 0: 0x01 */
#define FLAG_WRITABLE    (1U << 1)   /* Bit 1: 0x02 */
#define FLAG_EXECUTABLE  (1U << 2)   /* Bit 2: 0x04 */
#define FLAG_HIDDEN      (1U << 3)   /* Bit 3: 0x08 */
#define FLAG_SYSTEM      (1U << 4)   /* Bit 4: 0x10 */
#define FLAG_ARCHIVE     (1U << 5)   /* Bit 5: 0x20 */

static void print_flags(uint32_t flags)
{
    printf("    flags = 0x%02X = ", flags);
    printf("[%s%s%s%s%s%s]",
           (flags & FLAG_READABLE)   ? "R" : "-",
           (flags & FLAG_WRITABLE)   ? "W" : "-",
           (flags & FLAG_EXECUTABLE) ? "X" : "-",
           (flags & FLAG_HIDDEN)     ? "H" : "-",
           (flags & FLAG_SYSTEM)     ? "S" : "-",
           (flags & FLAG_ARCHIVE)    ? "A" : "-");
    printf("\n");
}

static void demo_flag_manipulation(void)
{
    printf("=== Section 4: Flag Manipulation with Bitmasks ===\n\n");

    uint32_t flags = 0;

    /* Set flags using OR */
    printf("  Setting flags:\n");
    flags |= FLAG_READABLE;
    flags |= FLAG_WRITABLE;
    print_flags(flags);

    flags |= FLAG_EXECUTABLE | FLAG_ARCHIVE;  /* Set multiple at once */
    print_flags(flags);

    /* Check flags using AND */
    printf("\n  Checking flags:\n");
    printf("    Is readable?   %s\n",
           (flags & FLAG_READABLE) ? "YES" : "NO");
    printf("    Is hidden?     %s\n",
           (flags & FLAG_HIDDEN)  ? "YES" : "NO");
    printf("    Is RW?         %s\n",
           (flags & (FLAG_READABLE | FLAG_WRITABLE)) ==
           (FLAG_READABLE | FLAG_WRITABLE) ? "YES" : "NO");

    /* Clear flags using AND with inverted mask */
    printf("\n  Clearing WRITABLE flag:\n");
    flags &= ~FLAG_WRITABLE;
    print_flags(flags);

    /* Toggle flags using XOR */
    printf("\n  Toggling HIDDEN flag (was off -> on):\n");
    flags ^= FLAG_HIDDEN;
    print_flags(flags);

    printf("  Toggling HIDDEN flag again (was on -> off):\n");
    flags ^= FLAG_HIDDEN;
    print_flags(flags);

    printf("\n");
}

/* ========================================================================
 * Section 5: Setting/Clearing/Toggling Individual Bits
 * ======================================================================== */
static void demo_individual_bits(void)
{
    printf("=== Section 5: Setting/Clearing/Toggling Individual Bits ===\n\n");

    uint8_t reg = 0x00;

    /*
     * Three fundamental bit operations, parameterized by bit position:
     *
     * SET bit n:    value |=  (1U << n)
     * CLEAR bit n:  value &= ~(1U << n)
     * TOGGLE bit n: value ^=  (1U << n)
     * TEST bit n:   (value >> n) & 1
     */

    /* Macros for readability */
    #define BIT_SET(val, n)    ((val) |=  (1U << (n)))
    #define BIT_CLEAR(val, n)  ((val) &= ~(1U << (n)))
    #define BIT_TOGGLE(val, n) ((val) ^=  (1U << (n)))
    #define BIT_TEST(val, n)   (((val) >> (n)) & 1U)

    printf("  Starting: ");
    print_binary(reg, 8, "reg");

    BIT_SET(reg, 0);
    BIT_SET(reg, 3);
    BIT_SET(reg, 7);
    printf("  After SET bits 0, 3, 7: ");
    print_binary(reg, 8, "reg");

    BIT_CLEAR(reg, 3);
    printf("  After CLEAR bit 3:      ");
    print_binary(reg, 8, "reg");

    BIT_TOGGLE(reg, 4);
    printf("  After TOGGLE bit 4:     ");
    print_binary(reg, 8, "reg");

    BIT_TOGGLE(reg, 4);
    printf("  After TOGGLE bit 4 again:");
    print_binary(reg, 8, "reg");

    printf("\n  Testing individual bits of 0x%02X:\n", reg);
    for (int i = 7; i >= 0; i--) {
        printf("    Bit %d = %u\n", i, BIT_TEST(reg, i));
    }
    printf("\n");

    /* Extract a multi-bit field */
    printf("  Extracting a bit field:\n");
    uint16_t packet_flags = 0xA5C3;
    print_binary(packet_flags, 16, "packet_flags");

    /* Extract bits [11:8] (4-bit field) */
    uint8_t field = (packet_flags >> 8) & 0x0F;
    printf("  Bits [11:8] = ");
    print_binary(field, 4, "field");
    printf("\n");
}

/* ========================================================================
 * Section 6: Unix File Permissions (Practical Example)
 * ======================================================================== */

/* Unix permission bits (standard octal representation) */
#define PERM_OTHER_EXEC   (1U << 0)  /* 001 */
#define PERM_OTHER_WRITE  (1U << 1)  /* 002 */
#define PERM_OTHER_READ   (1U << 2)  /* 004 */
#define PERM_GROUP_EXEC   (1U << 3)  /* 010 */
#define PERM_GROUP_WRITE  (1U << 4)  /* 020 */
#define PERM_GROUP_READ   (1U << 5)  /* 040 */
#define PERM_OWNER_EXEC   (1U << 6)  /* 100 */
#define PERM_OWNER_WRITE  (1U << 7)  /* 200 */
#define PERM_OWNER_READ   (1U << 8)  /* 400 */

static void print_permissions(uint16_t perm)
{
    /* Print in ls -l style: rwxrwxrwx */
    printf("    %c%c%c%c%c%c%c%c%c (octal: %03o)\n",
           (perm & PERM_OWNER_READ)  ? 'r' : '-',
           (perm & PERM_OWNER_WRITE) ? 'w' : '-',
           (perm & PERM_OWNER_EXEC)  ? 'x' : '-',
           (perm & PERM_GROUP_READ)  ? 'r' : '-',
           (perm & PERM_GROUP_WRITE) ? 'w' : '-',
           (perm & PERM_GROUP_EXEC)  ? 'x' : '-',
           (perm & PERM_OTHER_READ)  ? 'r' : '-',
           (perm & PERM_OTHER_WRITE) ? 'w' : '-',
           (perm & PERM_OTHER_EXEC)  ? 'x' : '-',
           perm);
}

static void demo_unix_permissions(void)
{
    printf("=== Section 6: Unix File Permissions (Practical Example) ===\n\n");

    printf("  Permission bit layout:\n");
    printf("    Bit: 8  7  6  5  4  3  2  1  0\n");
    printf("         r  w  x  r  w  x  r  w  x\n");
    printf("         ─owner─  ─group─  ─other─\n\n");

    /* Create common permission sets */
    printf("  Common permission sets:\n");

    /* 755 = rwxr-xr-x (typical for executables/directories) */
    uint16_t perm_755 = PERM_OWNER_READ | PERM_OWNER_WRITE | PERM_OWNER_EXEC |
                         PERM_GROUP_READ | PERM_GROUP_EXEC |
                         PERM_OTHER_READ | PERM_OTHER_EXEC;
    printf("  755: ");
    print_permissions(perm_755);

    /* 644 = rw-r--r-- (typical for regular files) */
    uint16_t perm_644 = PERM_OWNER_READ | PERM_OWNER_WRITE |
                         PERM_GROUP_READ |
                         PERM_OTHER_READ;
    printf("  644: ");
    print_permissions(perm_644);

    /* 600 = rw------- (private files, e.g., SSH keys) */
    uint16_t perm_600 = PERM_OWNER_READ | PERM_OWNER_WRITE;
    printf("  600: ");
    print_permissions(perm_600);

    /* Permission checking */
    printf("\n  Permission checks on 755:\n");
    printf("    Owner can write? %s\n",
           (perm_755 & PERM_OWNER_WRITE) ? "YES" : "NO");
    printf("    Group can write? %s\n",
           (perm_755 & PERM_GROUP_WRITE) ? "YES" : "NO");
    printf("    Other can exec?  %s\n",
           (perm_755 & PERM_OTHER_EXEC)  ? "YES" : "NO");

    /* Modify permissions */
    printf("\n  Modifying permissions:\n");
    printf("  Starting with 644: ");
    print_permissions(perm_644);

    /* Add execute for owner (chmod u+x) */
    perm_644 |= PERM_OWNER_EXEC;
    printf("  After u+x (add owner exec): ");
    print_permissions(perm_644);

    /* Remove read for others (chmod o-r) */
    perm_644 &= ~PERM_OTHER_READ;
    printf("  After o-r (remove other read): ");
    print_permissions(perm_644);

    /* Set exact permissions (chmod 750) */
    uint16_t perm_750 = 0750;  /* Octal literal in C */
    printf("  Set to 750: ");
    print_permissions(perm_750);

    /* Umask demonstration */
    printf("\n  Umask concept:\n");
    uint16_t default_file = 0666;
    uint16_t umask_val    = 0022;
    uint16_t actual       = default_file & ~umask_val;
    printf("    default (0666) & ~umask(0022) = ");
    print_permissions(actual);
    printf("    This is why new files are typically 644!\n\n");
}

/* ========================================================================
 * Main: Run all demonstrations
 * ======================================================================== */
int main(void)
{
    printf("╔══════════════════════════════════════════════════════════════╗\n");
    printf("║          Chapter 0: Byte & Bit Operations                  ║\n");
    printf("║          Network Programming Foundation                    ║\n");
    printf("╚══════════════════════════════════════════════════════════════╝\n\n");

    demo_mem_functions();
    demo_struct_memcpy();
    demo_bitwise_ops();
    demo_flag_manipulation();
    demo_individual_bits();
    demo_unix_permissions();

    printf("=== All byte operation demonstrations complete! ===\n");
    return 0;
}
