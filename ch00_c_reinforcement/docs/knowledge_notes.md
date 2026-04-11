# 第 0 章　C 语言补强 —— 网络编程必备部分

> 本章目标：把网络编程中高频使用的 C 语言特性吃透，为后续 Socket 编程打下坚实基础。

---

## 1. 指针与地址的本质

### 概念讲解

指针是 C 语言的灵魂。**指针变量存储的是内存地址**，而不是数据本身。在 32 位系统中指针占 4 字节，64 位系统中占 8 字节。

内存可以看作一个巨大的字节数组，每个字节都有唯一的地址。指针就是这个"数组"的下标。

- `&` 取地址运算符：获取变量的内存地址
- `*` 解引用运算符：通过地址访问该地址处的值
- 指针算术：`int *p; p+1` 不是地址加 1，而是加 `sizeof(int)` 个字节

### 关键规则

- 指针必须初始化后才能使用，未初始化的指针（野指针）是致命错误
- `void *` 是通用指针类型，可以指向任何类型，但不能直接解引用，需要先强制转换
- `NULL`（即 `(void *)0`）表示空指针，解引用 NULL 会导致段错误
- 指针的指针（`int **pp`）在网络编程中常用于函数内修改指针本身

### ⚠️ 常见陷阱

> **野指针**：声明指针但不初始化，直接使用会导致未定义行为。始终初始化为 NULL 或有效地址。
>
> **悬挂指针**：`free(p)` 后 `p` 仍然保存着原来的地址，但该地址已失效。解决方案：`free(p); p = NULL;`
>
> **指针算术越界**：`p + n` 超过数组边界是未定义行为。

### 代码示例

```c
#include <stdio.h>

int main(void)
{
    int x = 42;
    int *p = &x;         /* p points to x */

    printf("Value: %d\n", *p);           /* Dereference: 42 */
    printf("Address: %p\n", (void *)p);  /* Print address */

    /* Pointer arithmetic */
    int arr[] = {10, 20, 30};
    int *q = arr;
    printf("%d %d %d\n", *q, *(q+1), *(q+2));  /* 10 20 30 */

    /* Pointer to pointer */
    int **pp = &p;
    printf("**pp = %d\n", **pp);  /* 42 */

    return 0;
}
```

---

## 2. 指针与数组的关系

### 概念讲解

在大多数表达式中，数组名会**退化（decay）**为指向首元素的指针。但数组名本身并不是指针：

- `sizeof(arr)` 返回整个数组的大小，而 `sizeof(p)` 只返回指针的大小（4 或 8 字节）
- `&arr` 的类型是"指向整个数组的指针"，`&arr + 1` 跳过整个数组

### 关键规则

- `arr[i]` 等价于 `*(arr + i)`，也等价于 `*(i + arr)` 即 `i[arr]`（虽然不推荐这样写）
- 数组作为函数参数时**总是退化为指针**，`void f(int arr[])` 和 `void f(int *arr)` 完全等价
- 二维数组 `int a[3][4]` 在内存中是连续的 12 个 int，`a[i][j]` 等价于 `*(*(a+i)+j)`

### ⚠️ 常见陷阱

> **sizeof 陷阱**：函数参数中的"数组"实际是指针，`sizeof` 返回指针大小而非数组大小。
>
> ```c
> void f(int arr[100]) {
>     /* sizeof(arr) == 8, NOT 400! */
> }
> ```

### 代码示例

```c
#include <stdio.h>

void print_size(int arr[])
{
    /* arr decayed to pointer, sizeof gives pointer size */
    printf("In function: sizeof(arr) = %zu\n", sizeof(arr));  /* 8 on x86_64 */
}

int main(void)
{
    int arr[] = {1, 2, 3, 4, 5};
    printf("In main: sizeof(arr) = %zu\n", sizeof(arr));  /* 20 = 5*4 */
    print_size(arr);

    /* Pointer arithmetic traversal */
    int *p = arr;
    for (int i = 0; i < 5; i++) {
        printf("arr[%d] = %d, *(p+%d) = %d\n", i, arr[i], i, *(p + i));
    }
    return 0;
}
```

---

## 3. 结构体与内存布局

### 概念讲解

结构体（`struct`）是 C 语言中将不同类型数据组合在一起的方式。在网络编程中，结构体用于定义协议头、连接状态等。

结构体成员在内存中按声明顺序排列，但编译器会插入**填充字节（padding）**以满足对齐要求。

### 关键规则

- 结构体成员通过 `.` 访问（值类型）或 `->` 访问（指针类型）
- 结构体赋值是**逐字节拷贝**（浅拷贝），如果成员有指针，两个结构体将共享同一块堆内存
- `struct sockaddr_in` 是网络编程中最常用的结构体之一

### ⚠️ 常见陷阱

> **浅拷贝陷阱**：结构体赋值只复制成员值。如果成员是指针，拷贝后两个结构体指向同一块内存，释放一个后另一个变成悬挂指针。

### 代码示例

```c
#include <stdio.h>
#include <stddef.h>

struct packet_header {
    uint8_t  version;    /* offset 0, size 1 */
    uint8_t  type;       /* offset 1, size 1 */
    uint16_t length;     /* offset 2, size 2 (aligned to 2-byte boundary) */
    uint32_t seq_num;    /* offset 4, size 4 (aligned to 4-byte boundary) */
};
/* Total size: 8 bytes, no padding needed here */

int main(void)
{
    struct packet_header hdr = {
        .version = 1,
        .type    = 0x02,
        .length  = 128,
        .seq_num = 1001
    };

    printf("Size: %zu\n", sizeof(hdr));
    printf("version offset: %zu\n", offsetof(struct packet_header, version));
    printf("seq_num offset: %zu\n", offsetof(struct packet_header, seq_num));
    return 0;
}
```

---

## 4. sizeof 与字节对齐

### 概念讲解

CPU 访问对齐的内存地址效率更高。编译器会在结构体成员之间、末尾插入填充字节，确保每个成员的地址满足其**自然对齐**要求（即成员地址是其大小的整数倍）。

对齐规则：
- 每个成员的偏移量必须是 `min(成员大小, 最大对齐值)` 的倍数
- 结构体总大小必须是最大成员大小的倍数

### 关键规则

- 合理安排成员顺序可以减少 padding，节省内存
- `#pragma pack(1)` 可以取消对齐（在网络协议头中常用），但可能降低性能
- `offsetof(type, member)` 宏返回成员在结构体中的偏移量
- 网络协议头通常需要 `__attribute__((packed))` 或 `#pragma pack` 确保精确布局

### ⚠️ 常见陷阱

> **成员顺序影响大小**：
> ```c
> struct bad  { char a; int b; char c; };  /* 12 bytes (padding!) */
> struct good { int b; char a; char c; };  /* 8 bytes */
> ```
> 将大的成员放前面，小的放后面，可以减少填充。

### 代码示例

```c
#include <stdio.h>
#include <stddef.h>

struct padded {
    char   a;   /* 1 byte + 3 padding */
    int    b;   /* 4 bytes */
    char   c;   /* 1 byte + 3 padding */
};  /* Total: 12 bytes */

#pragma pack(push, 1)
struct packed {
    char   a;   /* 1 byte, no padding */
    int    b;   /* 4 bytes */
    char   c;   /* 1 byte */
};  /* Total: 6 bytes */
#pragma pack(pop)

int main(void)
{
    printf("padded: %zu bytes\n", sizeof(struct padded));  /* 12 */
    printf("packed: %zu bytes\n", sizeof(struct packed));  /* 6 */

    printf("padded.b offset: %zu\n", offsetof(struct padded, b));  /* 4 */
    printf("packed.b offset: %zu\n", offsetof(struct packed, b));  /* 1 */
    return 0;
}
```

---

## 5. 动态内存 malloc/free 与常见内存错误

### 概念讲解

C 语言的内存分为：
- **栈（Stack）**：函数局部变量，自动分配和释放，大小有限（通常 8MB）
- **堆（Heap）**：通过 `malloc/calloc/realloc` 手动分配，需要 `free` 手动释放
- **数据段**：全局变量和静态变量
- **代码段**：程序指令

网络编程中大量使用动态内存：缓冲区、连接对象、消息队列等。

### 关键规则

- `malloc(n)` 分配 n 字节，返回 `void *`，**不初始化**内容（随机值）
- `calloc(count, size)` 分配并**清零**
- `realloc(ptr, new_size)` 扩容/缩容，可能移动内存块（旧指针失效）
- 每个 `malloc` 必须对应一个 `free`，且只能 `free` 一次
- `free(NULL)` 是安全的（no-op）

### ⚠️ 常见内存错误

> 1. **内存泄漏**：`malloc` 后忘记 `free`，程序长期运行会耗尽内存（服务器致命！）
> 2. **Double free**：同一指针 `free` 两次，导致堆损坏
> 3. **Use-after-free**：`free` 后继续使用指针
> 4. **缓冲区溢出**：写入超过 `malloc` 分配的大小
> 5. **realloc 陷阱**：`p = realloc(p, new_size)` 如果失败返回 NULL，原来的 p 就丢失了！
>
> 安全写法：
> ```c
> void *tmp = realloc(p, new_size);
> if (tmp == NULL) { /* handle error, p is still valid */ }
> else { p = tmp; }
> ```

### 代码示例

```c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Safe wrapper for malloc */
void *safe_malloc(size_t size)
{
    void *p = malloc(size);
    if (!p) {
        fprintf(stderr, "malloc(%zu) failed\n", size);
        exit(EXIT_FAILURE);
    }
    return p;
}

int main(void)
{
    /* Dynamic buffer for network data */
    size_t buf_size = 1024;
    char *buf = safe_malloc(buf_size);
    memset(buf, 0, buf_size);

    /* Simulate receiving data, need to grow buffer */
    size_t new_size = 4096;
    char *tmp = realloc(buf, new_size);
    if (!tmp) {
        free(buf);  /* Original still valid on realloc failure */
        return 1;
    }
    buf = tmp;
    buf_size = new_size;

    /* Use buffer... */
    snprintf(buf, buf_size, "Hello, Network!");

    free(buf);
    buf = NULL;  /* Prevent use-after-free */
    return 0;
}
```

---

## 6. 字符串处理

### 概念讲解

C 语言没有原生字符串类型，字符串就是以 `'\0'`（null 终止符）结尾的字符数组。网络编程中经常需要处理协议文本（如 HTTP 头）、日志消息等。

### 关键规则

- 字符串函数在 `<string.h>` 中
- `strlen()` 返回不包含 `'\0'` 的长度，但存储需要 `strlen + 1` 字节
- `snprintf()` 是最安全的格式化字符串函数，永远不会溢出

### ⚠️ 常见陷阱

> **strcpy 溢出**：`strcpy(dst, src)` 不检查 dst 大小，src 过长会溢出。
>
> **strncpy 不保证 null 终止**：如果 src 长度 ≥ n，`strncpy(dst, src, n)` 不会添加 `'\0'`！
> 安全写法：
> ```c
> strncpy(dst, src, sizeof(dst) - 1);
> dst[sizeof(dst) - 1] = '\0';
> ```
>
> **最佳实践：统一使用 `snprintf`**：
> ```c
> snprintf(dst, sizeof(dst), "%s", src);  /* Safe, always null-terminated */
> ```

### 代码示例

```c
#include <stdio.h>
#include <string.h>

int main(void)
{
    char buf[16];

    /* DANGEROUS: strcpy with long source */
    /* strcpy(buf, "This string is way too long for buf"); -- OVERFLOW! */

    /* TRICKY: strncpy may not null-terminate */
    strncpy(buf, "Hello, World!!!", sizeof(buf));
    /* buf may NOT be null-terminated if source >= 16 chars! */
    buf[sizeof(buf) - 1] = '\0';  /* Manual fix */

    /* SAFE: snprintf always null-terminates and respects size */
    snprintf(buf, sizeof(buf), "%s %s", "Hello", "World");
    printf("buf = '%s' (len=%zu)\n", buf, strlen(buf));  /* "Hello World" truncated to 15 chars */

    return 0;
}
```

---

## 7. 字节操作

### 概念讲解

网络编程中大量使用字节级操作：清零结构体、拷贝二进制数据、比较内存块等。这些操作不关心数据类型，按字节处理。

### 关键规则

- `memset(ptr, value, n)` — 将 n 个字节设为 value（通常用于清零：`memset(&addr, 0, sizeof(addr))`）
- `memcpy(dst, src, n)` — 拷贝 n 字节，**src 和 dst 不能重叠**
- `memmove(dst, src, n)` — 拷贝 n 字节，**允许重叠**（更安全但略慢）
- `memcmp(a, b, n)` — 比较 n 字节，返回 0 表示相同

### ⚠️ 常见陷阱

> **memcpy 重叠**：如果 src 和 dst 区域重叠，memcpy 行为未定义。移动缓冲区数据（如环形缓冲区压缩）必须用 `memmove`。
>
> **memset 只适合设为 0 或 0xFF**：`memset(arr, 1, sizeof(arr))` 不是把每个 int 设为 1，而是把每个字节设为 0x01，int 值会变成 0x01010101。

### 代码示例

```c
#include <stdio.h>
#include <string.h>
#include <netinet/in.h>

int main(void)
{
    /* Zero out a sockaddr_in structure (standard practice) */
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(8080);

    /* Copy binary data */
    char src[] = {0x48, 0x65, 0x6c, 0x6c, 0x6f};  /* "Hello" */
    char dst[5];
    memcpy(dst, src, sizeof(src));

    /* Compare memory blocks */
    if (memcmp(src, dst, sizeof(src)) == 0) {
        printf("Memory blocks are identical\n");
    }

    /* memmove for overlapping regions */
    char buf[] = "ABCDEFGH";
    memmove(buf + 2, buf, 6);  /* Safe even though regions overlap */
    printf("After memmove: %s\n", buf);  /* "ABABCDEF" + trailing chars */

    return 0;
}
```

---

## 8. 位运算

### 概念讲解

位运算在网络编程中非常重要：IP 地址/子网掩码计算、协议标志位解析、socket 选项设置等都大量使用。

| 运算符 | 含义 | 用途 |
|--------|------|------|
| `&` | 按位与 | 掩码提取、清除位 |
| `\|` | 按位或 | 设置位、合并标志 |
| `^` | 按位异或 | 翻转位 |
| `~` | 按位取反 | 生成掩码 |
| `<<` | 左移 | 乘以 2 的幂 |
| `>>` | 右移 | 除以 2 的幂 |

### 关键规则

- **设置位**：`flags |= FLAG_X`
- **清除位**：`flags &= ~FLAG_X`
- **检查位**：`if (flags & FLAG_X)`
- **翻转位**：`flags ^= FLAG_X`
- 网络编程中 `fcntl(fd, F_SETFL, flags | O_NONBLOCK)` 就是典型的位操作

### 代码示例

```c
#include <stdio.h>

/* Permission flags, similar to Unix file permissions */
#define PERM_READ    (1 << 0)   /* 0x01 */
#define PERM_WRITE   (1 << 1)   /* 0x02 */
#define PERM_EXEC    (1 << 2)   /* 0x04 */
#define PERM_ADMIN   (1 << 3)   /* 0x08 */

void print_perms(unsigned int flags)
{
    printf("Perms: %s%s%s%s\n",
           (flags & PERM_READ)  ? "R" : "-",
           (flags & PERM_WRITE) ? "W" : "-",
           (flags & PERM_EXEC)  ? "X" : "-",
           (flags & PERM_ADMIN) ? "A" : "-");
}

int main(void)
{
    unsigned int perms = 0;

    perms |= PERM_READ;                /* Set read */
    perms |= PERM_WRITE;               /* Set write */
    print_perms(perms);                 /* RW-- */

    perms |= PERM_EXEC | PERM_ADMIN;   /* Set multiple */
    print_perms(perms);                 /* RWXA */

    perms &= ~PERM_ADMIN;              /* Clear admin */
    print_perms(perms);                 /* RWX- */

    /* Subnet mask example */
    unsigned int mask = ~0u << (32 - 24);  /* /24 = 0xFFFFFF00 */
    printf("Subnet mask /24: 0x%08X\n", mask);

    return 0;
}
```

---

## 9. 函数指针

### 概念讲解

函数指针允许将函数作为参数传递，实现**回调机制**和**多态**。在网络编程中，事件驱动框架（如 Reactor 模式）大量使用函数指针作为事件回调。

### 关键规则

- 函数指针声明：`返回类型 (*指针名)(参数类型列表)`
- `typedef` 简化声明：`typedef void (*event_handler_t)(int fd, int events);`
- 函数名本身就是函数指针（`add == &add` 为真）
- `qsort` 是标准库中使用回调的经典例子

### 代码示例

```c
#include <stdio.h>
#include <stdlib.h>

/* Callback type for event handling (similar to network event loops) */
typedef void (*event_callback_t)(int fd, void *user_data);

void on_read(int fd, void *user_data)
{
    printf("Data ready on fd %d, user_data=%p\n", fd, user_data);
}

void on_close(int fd, void *user_data)
{
    (void)user_data;
    printf("Connection closed on fd %d\n", fd);
}

/* Dispatch table pattern */
struct event_handler {
    const char       *name;
    event_callback_t  callback;
};

int main(void)
{
    /* Array of function pointers (dispatch table) */
    struct event_handler handlers[] = {
        {"read",  on_read},
        {"close", on_close},
    };

    /* Simulate event dispatch */
    handlers[0].callback(5, NULL);   /* "Data ready on fd 5" */
    handlers[1].callback(5, NULL);   /* "Connection closed on fd 5" */

    /* qsort with comparator */
    int arr[] = {42, 7, 13, 99, 1};
    qsort(arr, 5, sizeof(int), 
          (int (*)(const void *, const void *))  /* Cast not ideal, see below */
          /* Better: write a proper comparator */
          NULL);
    /* Proper comparator: */
    /* int cmp(const void *a, const void *b) { return *(int*)a - *(int*)b; } */

    return 0;
}
```

---

## 10. 头文件与多文件编译

### 概念讲解

实际工程中代码分布在多个 `.c` 文件（编译单元）中，通过 `.h` 头文件共享声明。每个 `.c` 文件独立编译为 `.o` 目标文件，最后链接成可执行文件。

### 关键规则

- **头文件守卫**（Header Guard）防止重复包含：
  ```c
  #ifndef MY_HEADER_H
  #define MY_HEADER_H
  /* declarations */
  #endif
  ```
- `extern` 声明变量/函数存在于其他编译单元
- `static` 限制函数/变量的作用域为当前文件（内部链接）
- 头文件只放**声明**，不放**定义**（定义放在 `.c` 文件中）
- 编译流程：预处理(.c→.i) → 编译(.i→.s) → 汇编(.s→.o) → 链接(.o→可执行文件)

### ⚠️ 常见陷阱

> **头文件中定义函数/变量**会导致多重定义链接错误。
> 例外：`static inline` 函数和 `static const` 变量可以放在头文件中。

### 文件组织示例

```
project/
├── include/
│   └── protocol.h     /* struct and function declarations */
├── src/
│   ├── protocol.c     /* function implementations */
│   ├── server.c       /* main server */
│   └── client.c       /* main client */
└── Makefile
```

---

## 11. Makefile 入门

### 概念讲解

`make` 是 C 项目的标准构建工具。Makefile 定义了**目标（target）**、**依赖（dependencies）**和**命令（recipe）**的规则。

### 关键规则

```makefile
target: dependencies
	command          # 必须用 TAB 缩进，不能用空格！
```

常用变量和自动变量：
- `CC = gcc` — 编译器
- `CFLAGS = -Wall -Wextra -g` — 编译选项
- `$@` — 目标文件名
- `$<` — 第一个依赖
- `$^` — 所有依赖
- `.PHONY: clean` — 声明伪目标

### 示例 Makefile

```makefile
CC       = gcc
CFLAGS   = -Wall -Wextra -g -std=c11
LDFLAGS  = 

SRCDIR   = src
BINDIR   = bin
INCDIR   = include

SRCS     = $(wildcard $(SRCDIR)/*.c)
OBJS     = $(SRCS:.c=.o)

TARGET   = $(BINDIR)/server

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJS) | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

$(SRCDIR)/%.o: $(SRCDIR)/%.c
	$(CC) $(CFLAGS) -I$(INCDIR) -c -o $@ $<

$(BINDIR):
	mkdir -p $(BINDIR)

clean:
	rm -f $(SRCDIR)/*.o
	rm -rf $(BINDIR)
```

### ⚠️ 常见陷阱

> **TAB vs 空格**：Makefile 中命令行必须用 TAB 开头，用空格会报错 `missing separator`。
>
> **忘记 .PHONY**：如果目录下恰好有个叫 `clean` 的文件，`make clean` 会认为已经是最新的而不执行。

---

## 12. errno 与错误处理惯用法

### 概念讲解

Linux 系统调用和库函数通过返回值指示成功/失败，失败时设置全局变量 `errno` 为具体错误码。网络编程中正确的错误处理至关重要。

### 关键规则

- **先检查返回值，再检查 errno**（errno 只在函数失败时有意义）
- `perror("msg")` — 打印 "msg: 错误描述"
- `strerror(errno)` — 返回错误描述字符串
- `errno` 在多线程中是线程局部的（thread-local），线程安全
- 调用其他函数之前保存 errno，因为可能被覆盖

### 网络编程中关键的 errno 值

| errno | 含义 | 场景 |
|-------|------|------|
| `EAGAIN` / `EWOULDBLOCK` | 资源暂时不可用 | 非阻塞 I/O 无数据可读 |
| `EINTR` | 系统调用被信号中断 | accept/read/write 被 SIGCHLD 等中断 |
| `ECONNREFUSED` | 连接被拒绝 | 对端未监听 |
| `ECONNRESET` | 连接被对端重置 | 对端进程崩溃 |
| `EPIPE` | 管道断裂 | 写入已关闭的连接 |
| `EADDRINUSE` | 地址已被使用 | bind 端口被占用 |

### goto 清理模式

```c
int do_work(void)
{
    int ret = -1;
    int fd = -1;
    char *buf = NULL;

    fd = open("/tmp/test", O_RDONLY);
    if (fd < 0) {
        perror("open");
        goto cleanup;
    }

    buf = malloc(4096);
    if (!buf) {
        perror("malloc");
        goto cleanup;
    }

    /* ... do work ... */
    ret = 0;  /* Success */

cleanup:
    free(buf);           /* free(NULL) is safe */
    if (fd >= 0) close(fd);
    return ret;
}
```

---

## 13. gcc 常用参数与 gdb 基本调试命令

### gcc 常用参数

| 参数 | 含义 |
|------|------|
| `-Wall` | 开启大部分警告 |
| `-Wextra` | 开启额外警告 |
| `-Werror` | 将警告视为错误 |
| `-g` | 生成调试信息（gdb 必需） |
| `-O0` | 不优化（调试用） |
| `-O2` | 常用优化级别（发布用） |
| `-std=c11` | 使用 C11 标准 |
| `-D_GNU_SOURCE` | 启用 GNU 扩展（epoll 等需要） |
| `-I./include` | 添加头文件搜索路径 |
| `-lpthread` | 链接 pthread 库 |
| `-lm` | 链接数学库 |

推荐开发编译命令：
```bash
gcc -Wall -Wextra -g -std=c11 -o server server.c
```

### gdb 基本命令

| 命令 | 缩写 | 功能 |
|------|------|------|
| `break main` | `b main` | 在 main 设断点 |
| `break file.c:42` | `b file.c:42` | 在第42行设断点 |
| `run` | `r` | 开始运行 |
| `run arg1 arg2` | | 带参数运行 |
| `next` | `n` | 单步执行（跳过函数） |
| `step` | `s` | 单步进入函数 |
| `continue` | `c` | 继续到下一个断点 |
| `print var` | `p var` | 打印变量值 |
| `print *ptr` | `p *ptr` | 打印指针指向的值 |
| `print arr[0]@10` | | 打印数组前10个元素 |
| `backtrace` | `bt` | 打印调用栈 |
| `info locals` | | 打印所有局部变量 |
| `watch var` | | 监视变量，变化时暂停 |
| `list` | `l` | 显示源代码 |
| `quit` | `q` | 退出 gdb |

### gdb 调试网络程序技巧

```bash
# Attach to running process
gdb -p $(pidof my_server)

# Handle signals (prevent gdb from stopping on SIGPIPE)
(gdb) handle SIGPIPE nostop noprint

# Follow child process after fork
(gdb) set follow-fork-mode child

# Debug multi-threaded program
(gdb) info threads
(gdb) thread 2
(gdb) bt
```

### ⚠️ 常见陷阱

> **优化影响调试**：`-O2` 优化后，变量可能被优化掉，gdb 中看到 `<optimized out>`。调试时务必用 `-O0 -g`。
>
> **忘记 -g**：不加 `-g` 编译，gdb 中没有源码行信息，只能看汇编。

---

## 本章总结

本章覆盖了网络编程所需的全部 C 语言基础：

| 知识点 | 网络编程中的应用 |
|--------|-----------------|
| 指针 | `sockaddr` 类型转换、缓冲区操作 |
| 结构体与对齐 | 协议头定义、`sockaddr_in` |
| 动态内存 | 连接对象、收发缓冲区 |
| 字符串处理 | HTTP 头解析、日志 |
| 字节操作 | `memset` 清零结构体、`memcpy` 拷贝数据 |
| 位运算 | socket 选项、IP/子网掩码、epoll 事件标志 |
| 函数指针 | 事件回调、Reactor 模式 |
| 多文件编译 | 工程化项目组织 |
| Makefile | 自动化构建 |
| errno | 系统调用错误处理 |
| gcc/gdb | 编译调试 |

掌握这些基础后，就可以自信地进入第 1 章网络基础理论的学习了！
