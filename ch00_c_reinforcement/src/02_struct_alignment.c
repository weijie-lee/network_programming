/*
 * 02_struct_alignment.c - Struct Memory Layout and Alignment
 *
 * Compilation:
 *   gcc -Wall -Wextra -g -o 02_struct_alignment 02_struct_alignment.c
 *
 * This file demonstrates how the C compiler lays out structs in memory,
 * including padding for alignment. Understanding struct layout is critical
 * for network programming because:
 *   - Protocol headers are structs (IP header, TCP header, etc.)
 *   - Sending structs over the network requires knowing exact byte layout
 *   - Packed structs are needed for wire format compatibility
 */

#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>   /* for offsetof() */
#include <string.h>
#include <stdint.h>

/* ========================================================================
 * Section 1: Simple Struct with Padding
 * ======================================================================== */

/*
 * The compiler inserts "padding" bytes to align each member to its
 * natural alignment boundary (usually sizeof(member)).
 *
 * Example layout (on typical 64-bit system):
 *   offset 0:  a (char, 1 byte)
 *   offset 1:  --- 3 bytes padding ---
 *   offset 4:  b (int, 4 bytes)
 *   offset 8:  c (char, 1 byte)
 *   offset 9:  --- 7 bytes padding ---
 *   offset 16: d (double, 8 bytes)
 *   offset 24: e (char, 1 byte)
 *   offset 25: --- 7 bytes padding (to align struct size to 8) ---
 *   Total: 32 bytes
 */
struct BadlyOrdered {
    char   a;    /* 1 byte */
    int    b;    /* 4 bytes */
    char   c;    /* 1 byte */
    double d;    /* 8 bytes */
    char   e;    /* 1 byte */
};

/*
 * By reordering members from largest to smallest, we minimize padding.
 *
 * Example layout:
 *   offset 0:  d (double, 8 bytes)
 *   offset 8:  b (int, 4 bytes)
 *   offset 12: a (char, 1 byte)
 *   offset 13: c (char, 1 byte)
 *   offset 14: e (char, 1 byte)
 *   offset 15: --- 1 byte padding (to align struct size to 8) ---
 *   Total: 16 bytes
 */
struct WellOrdered {
    double d;    /* 8 bytes */
    int    b;    /* 4 bytes */
    char   a;    /* 1 byte */
    char   c;    /* 1 byte */
    char   e;    /* 1 byte */
};

static void demo_padding(void)
{
    printf("=== Section 1: Struct Padding ===\n\n");

    printf("  Sum of member sizes:  1 + 4 + 1 + 8 + 1 = 15 bytes\n\n");

    printf("  struct BadlyOrdered (unoptimized order):\n");
    printf("    sizeof = %zu bytes\n", sizeof(struct BadlyOrdered));
    printf("    offsetof(a) = %zu\n", offsetof(struct BadlyOrdered, a));
    printf("    offsetof(b) = %zu\n", offsetof(struct BadlyOrdered, b));
    printf("    offsetof(c) = %zu\n", offsetof(struct BadlyOrdered, c));
    printf("    offsetof(d) = %zu\n", offsetof(struct BadlyOrdered, d));
    printf("    offsetof(e) = %zu\n", offsetof(struct BadlyOrdered, e));

    printf("\n  struct WellOrdered (optimized order):\n");
    printf("    sizeof = %zu bytes\n", sizeof(struct WellOrdered));
    printf("    offsetof(d) = %zu\n", offsetof(struct WellOrdered, d));
    printf("    offsetof(b) = %zu\n", offsetof(struct WellOrdered, b));
    printf("    offsetof(a) = %zu\n", offsetof(struct WellOrdered, a));
    printf("    offsetof(c) = %zu\n", offsetof(struct WellOrdered, c));
    printf("    offsetof(e) = %zu\n", offsetof(struct WellOrdered, e));

    printf("\n  Wasted bytes (BadlyOrdered): %zu\n",
           sizeof(struct BadlyOrdered) - 15);
    printf("  Wasted bytes (WellOrdered):  %zu\n\n",
           sizeof(struct WellOrdered) - 15);
}

/* ========================================================================
 * Section 2: Using offsetof() Macro
 * ======================================================================== */

struct NetworkHeader {
    uint8_t  version;    /* Protocol version */
    uint8_t  type;       /* Message type */
    uint16_t length;     /* Payload length */
    uint32_t sequence;   /* Sequence number */
    uint64_t timestamp;  /* Timestamp */
};

static void demo_offsetof(void)
{
    printf("=== Section 2: Using offsetof() Macro ===\n\n");

    /*
     * offsetof(type, member) returns the byte offset of a member
     * from the beginning of the struct. This is useful for:
     *   - Debugging memory layout
     *   - Computing addresses of members from a base pointer
     *   - Implementing container_of() macro (used in Linux kernel)
     */

    printf("  struct NetworkHeader layout:\n");
    printf("    offsetof(version)   = %zu  (size: %zu)\n",
           offsetof(struct NetworkHeader, version), sizeof(uint8_t));
    printf("    offsetof(type)      = %zu  (size: %zu)\n",
           offsetof(struct NetworkHeader, type), sizeof(uint8_t));
    printf("    offsetof(length)    = %zu  (size: %zu)\n",
           offsetof(struct NetworkHeader, length), sizeof(uint16_t));
    printf("    offsetof(sequence)  = %zu  (size: %zu)\n",
           offsetof(struct NetworkHeader, sequence), sizeof(uint32_t));
    printf("    offsetof(timestamp) = %zu  (size: %zu)\n",
           offsetof(struct NetworkHeader, timestamp), sizeof(uint64_t));
    printf("    Total sizeof        = %zu\n\n", sizeof(struct NetworkHeader));

    /*
     * container_of pattern: given a pointer to a member, find the
     * containing struct. This is heavily used in Linux kernel networking.
     */
    #define container_of(ptr, type, member) \
        ((type *)((char *)(ptr) - offsetof(type, member)))

    struct NetworkHeader hdr = {1, 2, 100, 42, 1234567890};
    uint32_t *seq_ptr = &hdr.sequence;

    struct NetworkHeader *hdr_ptr = container_of(seq_ptr,
                                                  struct NetworkHeader,
                                                  sequence);
    printf("  container_of demonstration:\n");
    printf("    &hdr      = %p\n", (void *)&hdr);
    printf("    seq_ptr   = %p\n", (void *)seq_ptr);
    printf("    recovered = %p  (matches &hdr!)\n", (void *)hdr_ptr);
    printf("    hdr_ptr->version = %u\n\n", hdr_ptr->version);
}

/* ========================================================================
 * Section 3: Packed Structs (No Padding)
 * ======================================================================== */

/* Normal struct with padding */
struct NormalStruct {
    char   a;
    int    b;
    char   c;
};

/* Packed struct: compiler removes all padding */
#pragma pack(push, 1)
struct PackedStruct {
    char   a;
    int    b;
    char   c;
};
#pragma pack(pop)

static void demo_packed_structs(void)
{
    printf("=== Section 3: Packed Structs (#pragma pack) ===\n\n");

    printf("  struct NormalStruct:\n");
    printf("    sizeof = %zu bytes\n", sizeof(struct NormalStruct));
    printf("    offsetof(a) = %zu\n", offsetof(struct NormalStruct, a));
    printf("    offsetof(b) = %zu\n", offsetof(struct NormalStruct, b));
    printf("    offsetof(c) = %zu\n", offsetof(struct NormalStruct, c));

    printf("\n  struct PackedStruct (#pragma pack(1)):\n");
    printf("    sizeof = %zu bytes\n", sizeof(struct PackedStruct));
    printf("    offsetof(a) = %zu\n", offsetof(struct PackedStruct, a));
    printf("    offsetof(b) = %zu\n", offsetof(struct PackedStruct, b));
    printf("    offsetof(c) = %zu\n", offsetof(struct PackedStruct, c));

    printf("\n  WARNING: Packed structs may cause unaligned access,\n");
    printf("  which is slow on x86 and may crash on ARM/MIPS.\n");
    printf("  Use packed structs only for wire format / protocol headers.\n\n");

    /*
     * Alternative: GCC attribute syntax
     *   struct __attribute__((packed)) MyStruct { ... };
     */
}

/* ========================================================================
 * Section 4: Nested Structs
 * ======================================================================== */

struct Address {
    uint32_t ip;
    uint16_t port;
};

struct Connection {
    uint32_t       id;
    struct Address src;
    struct Address dst;
    uint8_t        state;
};

static void demo_nested_structs(void)
{
    printf("=== Section 4: Nested Structs ===\n\n");

    printf("  struct Address:\n");
    printf("    sizeof = %zu\n", sizeof(struct Address));
    printf("    offsetof(ip)   = %zu\n", offsetof(struct Address, ip));
    printf("    offsetof(port) = %zu\n", offsetof(struct Address, port));

    printf("\n  struct Connection (contains nested Address):\n");
    printf("    sizeof = %zu\n", sizeof(struct Connection));
    printf("    offsetof(id)    = %zu\n", offsetof(struct Connection, id));
    printf("    offsetof(src)   = %zu\n", offsetof(struct Connection, src));
    printf("    offsetof(dst)   = %zu\n", offsetof(struct Connection, dst));
    printf("    offsetof(state) = %zu\n", offsetof(struct Connection, state));

    /* Access nested members */
    struct Connection conn = {
        .id    = 1,
        .src   = {.ip = 0xC0A80001, .port = 12345}, /* 192.168.0.1:12345 */
        .dst   = {.ip = 0x0A000001, .port = 80},     /* 10.0.0.1:80 */
        .state = 1
    };

    printf("\n  Connection #%u:\n", conn.id);
    printf("    src: 0x%08X:%u\n", conn.src.ip, conn.src.port);
    printf("    dst: 0x%08X:%u\n", conn.dst.ip, conn.dst.port);
    printf("    state: %u\n\n", conn.state);
}

/* ========================================================================
 * Section 5: Bit Fields
 * ======================================================================== */

/*
 * Bit fields allow packing multiple small values into a single word.
 * This is commonly used for protocol headers where specific bit
 * positions have defined meanings.
 *
 * Example: simplified TCP-like flags
 */
struct TcpFlags {
    unsigned int fin : 1;   /* 1 bit for FIN flag */
    unsigned int syn : 1;   /* 1 bit for SYN flag */
    unsigned int rst : 1;   /* 1 bit for RST flag */
    unsigned int psh : 1;   /* 1 bit for PSH flag */
    unsigned int ack : 1;   /* 1 bit for ACK flag */
    unsigned int urg : 1;   /* 1 bit for URG flag */
    unsigned int reserved : 2;  /* 2 bits reserved */
    unsigned int window : 16;   /* 16-bit window size */
};

static void demo_bit_fields(void)
{
    printf("=== Section 5: Bit Fields ===\n\n");

    struct TcpFlags flags = {0};
    printf("  sizeof(TcpFlags) = %zu bytes\n\n", sizeof(struct TcpFlags));

    /* Set SYN flag (connection initiation) */
    flags.syn = 1;
    flags.window = 65535;
    printf("  SYN packet: fin=%u syn=%u rst=%u psh=%u ack=%u urg=%u window=%u\n",
           flags.fin, flags.syn, flags.rst, flags.psh, flags.ack, flags.urg,
           flags.window);

    /* SYN-ACK response */
    flags.ack = 1;
    flags.window = 32768;
    printf("  SYN-ACK:    fin=%u syn=%u rst=%u psh=%u ack=%u urg=%u window=%u\n",
           flags.fin, flags.syn, flags.rst, flags.psh, flags.ack, flags.urg,
           flags.window);

    /* Data transfer */
    flags.syn = 0;
    flags.psh = 1;
    printf("  PSH-ACK:    fin=%u syn=%u rst=%u psh=%u ack=%u urg=%u window=%u\n",
           flags.fin, flags.syn, flags.rst, flags.psh, flags.ack, flags.urg,
           flags.window);

    printf("\n  WARNING: Bit fields have implementation-defined layout.\n");
    printf("  Do NOT use bit fields for actual network protocol parsing.\n");
    printf("  Use explicit bit masks instead (see 05_byte_operations.c).\n\n");
}

/* ========================================================================
 * Section 6: Print Memory Layout Byte by Byte
 * ======================================================================== */

static void dump_memory(const void *addr, size_t size, const char *label)
{
    const unsigned char *p = (const unsigned char *)addr;

    printf("  Memory dump of '%s' (%zu bytes):\n", label, size);
    printf("    Offset: ");
    for (size_t i = 0; i < size && i < 32; i++) {
        printf("%02zx ", i);
    }
    printf("\n    Bytes:  ");
    for (size_t i = 0; i < size && i < 32; i++) {
        printf("%02x ", p[i]);
    }
    if (size > 32) {
        printf("... (truncated)");
    }
    printf("\n");

    /* Show ASCII representation */
    printf("    ASCII:  ");
    for (size_t i = 0; i < size && i < 32; i++) {
        if (p[i] >= 32 && p[i] < 127)
            printf(" %c ", p[i]);
        else
            printf(" . ");
    }
    printf("\n");
}

static void demo_memory_dump(void)
{
    printf("=== Section 6: Print Memory Layout Byte by Byte ===\n\n");

    /* Dump a struct to see padding bytes */
    struct NormalStruct ns = { .a = 'A', .b = 0x12345678, .c = 'Z' };
    dump_memory(&ns, sizeof(ns), "NormalStruct {a='A', b=0x12345678, c='Z'}");
    printf("    Note: padding bytes between 'a' and 'b' contain garbage/zeros.\n");
    printf("    The int 0x12345678 appears in little-endian byte order.\n\n");

    struct PackedStruct ps = { .a = 'A', .b = 0x12345678, .c = 'Z' };
    dump_memory(&ps, sizeof(ps), "PackedStruct {a='A', b=0x12345678, c='Z'}");
    printf("    Note: no padding! 'b' immediately follows 'a'.\n\n");

    /* Dump different data types */
    int ival = 0xDEADBEEF;
    dump_memory(&ival, sizeof(ival), "int 0xDEADBEEF");
    printf("    Shows endianness of your system.\n\n");

    double dval = 3.14;
    dump_memory(&dval, sizeof(dval), "double 3.14");
    printf("    IEEE 754 double-precision representation.\n\n");
}

/* ========================================================================
 * Main: Run all demonstrations
 * ======================================================================== */
int main(void)
{
    printf("╔══════════════════════════════════════════════════════════════╗\n");
    printf("║          Chapter 0: Struct Alignment & Memory Layout       ║\n");
    printf("║          Network Programming Foundation                    ║\n");
    printf("╚══════════════════════════════════════════════════════════════╝\n\n");

    demo_padding();
    demo_offsetof();
    demo_packed_structs();
    demo_nested_structs();
    demo_bit_fields();
    demo_memory_dump();

    printf("=== All struct alignment demonstrations complete! ===\n");
    return 0;
}
