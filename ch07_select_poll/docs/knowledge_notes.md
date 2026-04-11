# 第七章：I/O多路复用 - select & poll

## 1. 阻塞与非阻塞I/O

### 1.1 阻塞I/O的行为

在默认情况下，所有socket都是**阻塞的（blocking）**。这意味着：

- **`read()`/`recv()`**：如果接收缓冲区中没有数据，调用会**挂起（sleep）**当前进程/线程，直到有数据到达或连接关闭。
- **`write()`/`send()`**：如果发送缓冲区已满，调用会**挂起**当前进程/线程，直到缓冲区有足够空间。
- **`accept()`**：如果没有新的连接请求，调用会**挂起**直到有客户端连接。
- **`connect()`**：会阻塞直到TCP三次握手完成或超时。

```
阻塞模型示意：

进程调用 read() ──→ 内核无数据 ──→ 进程睡眠等待
                                         │
                                    数据到达
                                         │
                                    内核拷贝数据到用户空间
                                         │
                                    read() 返回
```

### 1.2 阻塞I/O对服务器的影响

在单线程服务器中，如果对一个客户端执行 `read()` 阻塞了，那么**所有其他客户端都无法被服务**。这就是为什么我们之前使用多进程/多线程模型——为每个客户端分配独立的执行流。

但多进程/多线程模型有其缺点：
- 进程/线程创建和上下文切换的**开销大**
- 每个线程都需要**独立的栈空间**（通常8MB）
- 大量线程时**调度效率下降**
- 线程间共享数据需要**同步机制**

### 1.3 非阻塞I/O的行为

将socket设置为非阻塞后：

- **`read()`**：如果没有数据，**立即返回-1**，并设置 `errno = EAGAIN` 或 `EWOULDBLOCK`。
- **`write()`**：如果缓冲区满，**立即返回-1**，同样设置 `EAGAIN`。
- **`accept()`**：如果没有待处理的连接，**立即返回-1**。
- **`connect()`**：立即返回-1，`errno = EINPROGRESS`，表示连接正在进行中。

```
非阻塞模型示意：

进程调用 read() ──→ 内核无数据 ──→ 立即返回 -1 (EAGAIN)
进程调用 read() ──→ 内核无数据 ──→ 立即返回 -1 (EAGAIN)
进程调用 read() ──→ 内核有数据 ──→ 拷贝数据 ──→ 返回数据长度
```

> **注意**：单纯的非阻塞I/O配合轮询（busy waiting）是**浪费CPU**的做法。正确的方式是与I/O多路复用结合使用。

---

## 2. fcntl设置非阻塞

### 2.1 fcntl函数

`fcntl()` 是 "file control" 的缩写，可以对文件描述符执行各种控制操作：

```c
#include <fcntl.h>

int fcntl(int fd, int cmd, ... /* arg */);
```

### 2.2 设置非阻塞的标准方法

```c
/* 获取当前flags */
int flags = fcntl(fd, F_GETFL, 0);
if (flags == -1) {
    perror("fcntl F_GETFL");
    return -1;
}

/* 添加O_NONBLOCK标志 */
if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) == -1) {
    perror("fcntl F_SETFL");
    return -1;
}
```

关键参数说明：

| 参数 | 说明 |
|------|------|
| `F_GETFL` | 获取文件描述符的当前状态标志（flags） |
| `F_SETFL` | 设置文件描述符的状态标志 |
| `O_NONBLOCK` | 非阻塞标志位 |

### 2.3 EAGAIN vs EWOULDBLOCK

```c
ssize_t n = read(fd, buf, sizeof(buf));
if (n == -1) {
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
        /* 没有数据可读，不是错误，稍后重试 */
    } else {
        /* 真正的错误 */
        perror("read");
    }
}
```

- 在Linux上，`EAGAIN` 和 `EWOULDBLOCK` 的值相同（都是11）
- POSIX标准允许它们是不同的值，所以**两个都要检查**以保证可移植性
- `EAGAIN` = "Try again"（资源暂时不可用）

### 2.4 恢复阻塞模式

```c
int flags = fcntl(fd, F_GETFL, 0);
fcntl(fd, F_SETFL, flags & ~O_NONBLOCK);  /* 清除O_NONBLOCK位 */
```

---

## 3. I/O多路复用核心思想

### 3.1 什么是I/O多路复用

I/O多路复用（I/O Multiplexing）是指**用一个进程/线程同时监控多个文件描述符**，当其中任何一个准备好进行I/O操作时，通知应用程序。

核心思想：
- **不为每个fd创建独立的进程/线程**
- **由内核帮我们监控**所有感兴趣的fd
- 当有fd就绪时，内核**通知**我们哪些fd可以操作
- 避免了**忙等待（busy waiting）**，节省CPU

```
I/O多路复用模型：

            ┌──── fd1 (client A)
            │
select/poll ├──── fd2 (client B)  ──→  返回就绪的fd集合
            │
            ├──── fd3 (client C)
            │
            └──── fd4 (listen socket)

一个线程就能处理所有连接！
```

### 3.2 事件驱动模型

I/O多路复用是**事件驱动（Event-Driven）**编程模型的基础：

1. **注册关注的事件**：告诉内核我们关心哪些fd的哪些事件（可读、可写等）
2. **等待事件发生**：调用 `select()`/`poll()` 阻塞等待
3. **处理就绪事件**：遍历就绪的fd，执行相应操作
4. **回到步骤2**

```
事件循环（Event Loop）：

while (1) {
    ready_fds = select/poll(all_fds);   // 阻塞等待
    for each fd in ready_fds {
        if (fd == listen_fd)
            accept_new_client();
        else
            handle_client_data(fd);
    }
}
```

### 3.3 与其他模型的对比

| 模型 | 并发方式 | 优点 | 缺点 |
|------|----------|------|------|
| 多进程 | fork() | 隔离性好 | 开销大，IPC复杂 |
| 多线程 | pthread | 共享内存 | 同步复杂，栈空间 |
| 非阻塞轮询 | busy wait | 简单 | **浪费CPU** |
| **I/O多路复用** | select/poll | 单线程高并发 | 编程复杂 |

---

## 4. select使用

### 4.1 select函数原型

```c
#include <sys/select.h>

int select(int nfds,
           fd_set *readfds,    /* 监控可读事件 */
           fd_set *writefds,   /* 监控可写事件 */
           fd_set *exceptfds,  /* 监控异常事件 */
           struct timeval *timeout);
```

### 4.2 fd_set操作宏

`fd_set` 本质上是一个**位图（bitmap）**，每个bit对应一个文件描述符：

```c
fd_set readfds;

FD_ZERO(&readfds);        /* 清空集合（所有位置0） */
FD_SET(fd, &readfds);     /* 将fd加入集合（对应位置1） */
FD_CLR(fd, &readfds);     /* 将fd从集合移除（对应位置0） */
FD_ISSET(fd, &readfds);   /* 检查fd是否在集合中（对应位是否为1） */
```

```
fd_set 位图示意（假设监控 fd=3 和 fd=5）：

bit:  0  1  2  3  4  5  6  7  ...  1023
      0  0  0  1  0  1  0  0  ...  0
              ↑     ↑
             fd3   fd5
```

### 4.3 nfds参数

`nfds` = 所有被监控的fd中**最大的那个值 + 1**。

```c
/* 例如监控 fd=3, fd=7, fd=12 */
int max_fd = 12;
select(max_fd + 1, &readfds, NULL, NULL, &timeout);
```

**为什么需要这个参数？** 因为内核需要知道扫描fd_set位图的范围，避免扫描全部1024位。

### 4.4 timeout参数

```c
struct timeval {
    long tv_sec;   /* 秒 */
    long tv_usec;  /* 微秒 */
};
```

| timeout值 | 行为 |
|-----------|------|
| `NULL` | 永远阻塞，直到有fd就绪 |
| `{0, 0}` | 立即返回（非阻塞轮询） |
| `{5, 0}` | 最多等待5秒 |

> **注意**：Linux会修改timeout结构体，将其更新为**剩余时间**。所以每次调用select前需要**重新设置timeout**。

### 4.5 返回值

| 返回值 | 含义 |
|--------|------|
| `> 0` | 就绪的fd总数 |
| `0` | 超时，没有fd就绪 |
| `-1` | 出错（检查errno），如果 `errno == EINTR` 表示被信号中断 |

### 4.6 完整使用示例

```c
fd_set master_set, read_set;
int max_fd = listen_fd;

FD_ZERO(&master_set);
FD_SET(listen_fd, &master_set);

while (1) {
    read_set = master_set;  /* 重要！每次都要复制 */
    
    struct timeval tv = {5, 0};  /* 每次都要重新设置 */
    
    int ready = select(max_fd + 1, &read_set, NULL, NULL, &tv);
    if (ready == -1) {
        if (errno == EINTR) continue;
        perror("select");
        break;
    }
    if (ready == 0) {
        printf("timeout\n");
        continue;
    }
    
    for (int fd = 0; fd <= max_fd; fd++) {
        if (!FD_ISSET(fd, &read_set)) continue;
        
        if (fd == listen_fd) {
            /* 新连接到达 */
            int client = accept(listen_fd, ...);
            FD_SET(client, &master_set);
            if (client > max_fd) max_fd = client;
        } else {
            /* 客户端数据到达 */
            char buf[1024];
            int n = read(fd, buf, sizeof(buf));
            if (n <= 0) {
                close(fd);
                FD_CLR(fd, &master_set);
            } else {
                write(fd, buf, n);  /* echo */
            }
        }
    }
}
```

---

## 5. select三大缺陷

### 5.1 缺陷一：fd_set大小限制（FD_SETSIZE = 1024）

```c
/* 在 <sys/select.h> 中定义 */
#define FD_SETSIZE 1024
```

- `fd_set` 是一个固定大小的位图，最多只能监控 **1024个fd**
- 如果 `fd >= 1024`，行为是**未定义的**（通常会导致栈溢出或内存越界）
- 虽然可以在编译时重定义 `FD_SETSIZE`，但这**不推荐**且不可移植

```
fd_set 的固定大小：

[bit0][bit1][bit2]...[bit1023]   ← 最多1024个
                                    无法扩展！
```

### 5.2 缺陷二：每次调用必须重建fd_set

`select()` 返回后，**会修改传入的fd_set**，只保留就绪的fd。因此：

```c
/* 错误的做法 */
FD_SET(fd1, &readfds);
FD_SET(fd2, &readfds);
while (1) {
    select(..., &readfds, ...);  /* readfds被修改了！ */
    /* 下一轮循环readfds中只有就绪的fd，其他的丢失了 */
}

/* 正确的做法 */
FD_SET(fd1, &master);
FD_SET(fd2, &master);
while (1) {
    fd_set tmp = master;         /* 每次都要复制！ */
    select(..., &tmp, ...);
}
```

这意味着：
- 需要维护一个**主集合（master set）**
- 每次调用前需要**拷贝**整个fd_set（128字节）
- 如果同时监控读、写、异常三个集合，需要拷贝三次

### 5.3 缺陷三：O(n)线性扫描

select返回后，只告诉你**有多少个fd就绪**，但不告诉你**是哪些fd**。因此：

```c
int ready = select(max_fd + 1, &read_set, ...);
/* ready = 2，但不知道是哪2个 */

/* 必须遍历所有fd来检查 */
for (int fd = 0; fd <= max_fd; fd++) {
    if (FD_ISSET(fd, &read_set)) {
        /* 这个fd就绪了 */
    }
}
```

如果监控了1000个fd但只有2个就绪，仍需遍历1000个fd → **O(n)复杂度**。

### 5.4 缺陷总结

| 缺陷 | 影响 | 后续改进 |
|------|------|----------|
| fd数量限制1024 | 无法支持大量连接 | poll去除了限制 |
| 每次重建fd_set | 额外的内存拷贝开销 | poll使用events/revents |
| O(n)线性扫描 | 连接数多时效率低 | epoll使用就绪链表 |

---

## 6. poll的改进

### 6.1 poll函数原型

```c
#include <poll.h>

int poll(struct pollfd *fds,   /* pollfd数组 */
         nfds_t nfds,          /* 数组元素个数 */
         int timeout);         /* 超时(毫秒) */
```

### 6.2 poll相对select的改进

| 方面 | select | poll |
|------|--------|------|
| fd数量限制 | FD_SETSIZE=1024 | **无限制**（取决于系统资源） |
| 数据结构 | 位图(fd_set) | **结构体数组**(pollfd) |
| 事件与结果 | 同一个fd_set | **分离**(events/revents) |
| 每次重建 | 必须拷贝fd_set | **不需要**，内核只修改revents |
| 接口清晰度 | 三个fd_set参数 | **一个数组**，更直观 |
| 扫描方式 | O(n)遍历到max_fd | O(n)遍历数组（**更紧凑**） |

### 6.3 poll的使用模式

```c
struct pollfd fds[MAX_CLIENTS + 1];
int nfds = 0;

/* 添加监听socket */
fds[0].fd = listen_fd;
fds[0].events = POLLIN;
nfds = 1;

while (1) {
    int ready = poll(fds, nfds, 5000);  /* 5秒超时 */
    
    if (ready == -1) {
        if (errno == EINTR) continue;
        perror("poll");
        break;
    }
    
    for (int i = 0; i < nfds; i++) {
        if (fds[i].revents == 0) continue;  /* 无事件 */
        
        if (fds[i].fd == listen_fd) {
            /* 新连接 */
            int client = accept(listen_fd, ...);
            fds[nfds].fd = client;
            fds[nfds].events = POLLIN;
            nfds++;
        } else {
            /* 客户端数据 */
            if (fds[i].revents & POLLIN) {
                /* 可读 */
            }
            if (fds[i].revents & (POLLERR | POLLHUP)) {
                /* 错误或断开 */
                close(fds[i].fd);
                /* 将最后一个元素移到这个位置 */
                fds[i] = fds[nfds - 1];
                nfds--;
                i--;
            }
        }
    }
}
```

### 6.4 poll仍未解决的问题

虽然poll改进了select的部分缺陷，但仍然存在：
- **O(n)扫描问题**：仍需遍历整个pollfd数组
- **每次调用都要将整个数组从用户空间拷贝到内核空间**
- 在连接数非常多时，性能仍然不理想

→ 这些问题由第八章的 **epoll** 彻底解决。

---

## 7. pollfd结构

### 7.1 结构体定义

```c
struct pollfd {
    int   fd;       /* 要监控的文件描述符 */
    short events;   /* 请求监控的事件（输入） */
    short revents;  /* 实际发生的事件（输出） */
};
```

**关键设计**：`events`（输入）和 `revents`（输出）分离，这样内核不需要修改用户传入的events字段。

### 7.2 事件标志

#### 输入事件（可以设置在events中）

| 事件 | 值 | 说明 |
|------|------|------|
| `POLLIN` | 0x001 | 有数据可读（包括新连接到达） |
| `POLLPRI` | 0x002 | 有紧急数据（OOB数据） |
| `POLLOUT` | 0x004 | 可以写入数据（不会阻塞） |
| `POLLRDNORM` | 0x040 | 普通数据可读（等同于POLLIN） |
| `POLLWRNORM` | 0x100 | 普通数据可写（等同于POLLOUT） |

#### 输出事件（仅在revents中出现，不能设置在events中）

| 事件 | 值 | 说明 |
|------|------|------|
| `POLLERR` | 0x008 | 发生错误 |
| `POLLHUP` | 0x010 | 对端挂断（连接关闭） |
| `POLLNVAL` | 0x020 | 无效的fd（fd未打开） |

### 7.3 事件检查示例

```c
/* 设置监控：关心可读和可写 */
fds[i].events = POLLIN | POLLOUT;

/* poll返回后检查 */
if (fds[i].revents & POLLIN) {
    /* 可读 */
    read(fds[i].fd, buf, sizeof(buf));
}

if (fds[i].revents & POLLOUT) {
    /* 可写 */
    write(fds[i].fd, data, len);
}

if (fds[i].revents & POLLERR) {
    /* 错误，需要关闭 */
    fprintf(stderr, "Error on fd %d\n", fds[i].fd);
    close(fds[i].fd);
    fds[i].fd = -1;  /* 标记为无效，poll会忽略fd=-1的条目 */
}

if (fds[i].revents & POLLHUP) {
    /* 对端关闭了连接 */
    close(fds[i].fd);
    fds[i].fd = -1;
}

if (fds[i].revents & POLLNVAL) {
    /* fd无效，可能已被关闭 */
    fprintf(stderr, "Invalid fd %d\n", fds[i].fd);
    fds[i].fd = -1;
}
```

### 7.4 fd = -1 的特殊含义

当 `pollfd.fd` 设置为 **-1** 时，poll会**忽略**这个条目（revents会被置为0）。这是一个方便的特性，允许我们"逻辑删除"数组中的元素而不需要移动其他元素。

```c
/* 删除一个客户端：方法1 - 设为-1 */
fds[i].fd = -1;  /* poll会忽略这个条目 */

/* 删除一个客户端：方法2 - 用最后一个覆盖 */
fds[i] = fds[nfds - 1];
nfds--;
```

---

## 8. 超时控制

### 8.1 select的超时

```c
struct timeval {
    long tv_sec;   /* 秒 */
    long tv_usec;  /* 微秒（百万分之一秒） */
};
```

| 用法 | 代码 | 行为 |
|------|------|------|
| 永远阻塞 | `select(..., NULL)` | 直到有fd就绪或被信号中断 |
| 非阻塞轮询 | `tv = {0, 0}` | 立即检查并返回 |
| 定时等待 | `tv = {3, 500000}` | 最多等待3.5秒 |

**重要注意事项**：
- Linux上select会**修改timeval结构体**为剩余时间
- 其他系统（如BSD）不修改
- **每次调用前必须重新初始化timeval**

```c
while (1) {
    struct timeval tv;
    tv.tv_sec = 5;     /* 每次循环都重新设置！ */
    tv.tv_usec = 0;
    
    int ret = select(max_fd + 1, &read_set, NULL, NULL, &tv);
    /* ... */
}
```

### 8.2 poll的超时

poll的超时参数更简单，是一个**毫秒值的整数**：

| 用法 | 值 | 行为 |
|------|------|------|
| 永远阻塞 | `-1` | 直到有fd就绪 |
| 非阻塞轮询 | `0` | 立即检查并返回 |
| 定时等待 | `5000` | 最多等待5000毫秒（5秒） |

```c
/* 永远等待 */
poll(fds, nfds, -1);

/* 立即返回 */
poll(fds, nfds, 0);

/* 等待3秒 */
poll(fds, nfds, 3000);
```

### 8.3 超时的典型应用场景

1. **心跳检测**：定期检查客户端是否还存活
```c
/* 每30秒检查一次 */
int ret = poll(fds, nfds, 30000);
if (ret == 0) {
    check_idle_clients();  /* 超时，检查空闲连接 */
}
```

2. **限时操作**：给客户端限定的响应时间
```c
/* 等待客户端在10秒内发送认证信息 */
struct timeval tv = {10, 0};
int ret = select(client_fd + 1, &readfds, NULL, NULL, &tv);
if (ret == 0) {
    printf("Authentication timeout\n");
    close(client_fd);
}
```

3. **定期任务**：结合事件处理执行周期性操作
```c
while (1) {
    int ret = poll(fds, nfds, 1000);  /* 每秒检查一次 */
    if (ret > 0) handle_events();
    periodic_cleanup();  /* 无论是否有事件，每秒执行清理 */
}
```

### 8.4 select vs poll超时精度对比

| 特性 | select | poll |
|------|--------|------|
| 精度 | 微秒级 (timeval) | 毫秒级 (int) |
| 参数类型 | 结构体指针 | 整数 |
| 是否被修改 | Linux上会修改 | 不会修改 |
| 表示永远阻塞 | NULL指针 | -1 |

---

## 总结

### select与poll的选择建议

| 场景 | 推荐 | 原因 |
|------|------|------|
| 连接数 < 1024 | select或poll均可 | 性能差异不大 |
| 连接数 > 1024 | **poll** | select有FD_SETSIZE限制 |
| 需要微秒级超时 | **select** | poll只支持毫秒 |
| 跨平台（含Windows） | **select** | Windows不支持poll |
| Linux专用高性能 | **epoll** | 下一章学习 |

### 学习路线

```
阻塞I/O → 非阻塞I/O → select → poll → epoll(下一章)
                                            ↓
单进程单客户端 → 多进程/多线程 → I/O多路复用 → 高性能服务器
```

> 本章的select和poll是理解I/O多路复用的基础。掌握它们的原理和缺陷后，才能真正理解epoll为什么那样设计。
