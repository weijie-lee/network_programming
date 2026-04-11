# 第9章：Reactor模式与网络库设计

## 1. Reactor模式角色

### 1.1 概述

Reactor模式是一种事件驱动的并发模型，核心思想是：**将I/O事件的检测（等待）与事件的处理（分发）解耦**。它是高性能网络服务器的基石，被广泛应用于 Nginx、Redis、Netty、libevent、muduo 等项目中。

### 1.2 核心角色

```
┌─────────────────────────────────────────────────────┐
│                    Reactor 模式                      │
│                                                     │
│  ┌───────────┐    ┌──────────────┐    ┌──────────┐ │
│  │  Event     │───>│ Demultiplexer│───>│Dispatcher│ │
│  │  Loop      │    │  (epoll)     │    │          │ │
│  │  (主循环)  │    │  (事件检测)   │    │ (事件分发)│ │
│  └───────────┘    └──────────────┘    └────┬─────┘ │
│                                            │       │
│                    ┌───────────────────────┘       │
│                    ▼                               │
│  ┌──────────┐ ┌──────────┐ ┌──────────┐           │
│  │ Handler  │ │ Handler  │ │ Handler  │           │
│  │ (读回调) │ │ (写回调) │ │ (定时器) │           │
│  └──────────┘ └──────────┘ └──────────┘           │
└─────────────────────────────────────────────────────┘
```

#### Event Loop（事件循环）

- 整个Reactor的"发动机"，不断循环调用 `epoll_wait` 获取就绪事件
- 一个线程只运行一个 event loop，一个 event loop 只属于一个线程
- 循环体：`epoll_wait → 分发事件 → 执行回调 → 处理待执行任务`

#### Handler（事件处理器）

- 注册在某个fd上的回调函数集合
- 包括：read callback、write callback、close callback、error callback
- 由 Channel 对象封装，Channel 是 fd + callbacks 的组合

#### Demultiplexer（事件多路分离器）

- 即 `epoll`（Linux）、`kqueue`（macOS/BSD）、`IOCP`（Windows）
- 负责阻塞等待一组fd上的I/O事件
- `epoll_wait` 返回就绪的fd列表

#### Dispatcher（事件分发器）

- 根据 `epoll_wait` 返回的 revents，调用 Channel 对应的回调函数
- 如果 `revents & EPOLLIN` → 调用 read callback
- 如果 `revents & EPOLLOUT` → 调用 write callback
- 如果 `revents & (EPOLLHUP | EPOLLERR)` → 调用 close/error callback

---

## 2. 单Reactor单线程模型

### 2.1 架构

```
┌─────────────────────────────────────┐
│          单线程 Reactor              │
│                                     │
│  ┌─────────┐                       │
│  │  accept  │──> 新连接             │
│  └─────────┘                       │
│       │                            │
│  ┌────▼────┐                       │
│  │  Event   │  epoll_wait          │
│  │  Loop    │──> read/write/close  │
│  │         │──> 处理业务逻辑       │
│  └─────────┘                       │
│                                     │
│  所有操作在同一线程完成             │
└─────────────────────────────────────┘
```

### 2.2 特点

- **最简单的模型**：accept、I/O、业务逻辑全在一个线程
- **无线程安全问题**：不需要锁，不需要同步
- **适用场景**：Redis（大部分操作是内存操作，极快）
- **缺点**：无法利用多核CPU；如果某个回调阻塞，整个服务器停滞

### 2.3 伪代码

```c
while (running) {
    int n = epoll_wait(epfd, events, MAX_EVENTS, timeout);
    for (int i = 0; i < n; i++) {
        if (events[i].data.fd == listen_fd) {
            accept_new_connection();  // accept + 注册新fd
        } else {
            handle_io(events[i]);     // read/write + 业务处理
        }
    }
    process_pending_tasks();          // 处理其他待执行任务
}
```

### 2.4 关键要点

- 回调函数 **绝对不能阻塞**，否则所有连接都会受影响
- 业务逻辑必须是非阻塞、快速完成的
- 非常适合作为学习 Reactor 模式的入门模型

---

## 3. 单Reactor多线程模型

### 3.1 架构

```
┌──────────────────────────────────────────┐
│            单Reactor多线程               │
│                                          │
│  ┌─────────┐                            │
│  │  Reactor │  (主线程)                  │
│  │  Thread  │                            │
│  │         │  accept + I/O              │
│  └────┬────┘                            │
│       │ 分发任务                        │
│  ┌────▼──────────────────────┐          │
│  │     Worker Thread Pool     │          │
│  │  ┌──────┐ ┌──────┐ ┌────┐│          │
│  │  │  W1  │ │  W2  │ │ W3 ││          │
│  │  └──────┘ └──────┘ └────┘│          │
│  │  处理业务逻辑（decode,    │          │
│  │  compute, encode）        │          │
│  └───────────────────────────┘          │
└──────────────────────────────────────────┘
```

### 3.2 特点

- Reactor线程负责 accept + I/O（read/write）
- 业务逻辑分发到 worker 线程池处理
- **优点**：业务逻辑可以利用多核
- **缺点**：
  - Reactor线程仍然是单线程，高并发时可能成为瓶颈
  - 线程池与Reactor线程之间需要同步（任务队列 + 锁/eventfd通知）
  - worker线程完成后需要将结果"投递"回Reactor线程进行发送

### 3.3 线程间通信要点

```
Reactor线程                    Worker线程
    │                              │
    │──── 收到数据 ────>           │
    │     投递任务到队列            │
    │                    ──> 处理业务
    │                    <── 投递结果
    │<─── eventfd通知 ────         │
    │     发送响应数据             │
```

- 使用 **eventfd** 实现无锁唤醒
- 使用 **mutex + queue** 传递任务

---

## 4. 主从Reactor多线程模型

### 4.1 架构（Netty模型）

```
┌─────────────────────────────────────────────────┐
│              主从Reactor多线程                    │
│                                                  │
│  ┌─────────────┐                                │
│  │ Main Reactor│  (Boss线程)                    │
│  │   accept    │  只负责accept新连接            │
│  └──────┬──────┘                                │
│         │ round-robin 分发                      │
│  ┌──────▼──────────────────────────────┐        │
│  │        Sub Reactors (Worker线程)     │        │
│  │  ┌──────────┐ ┌──────────┐ ┌──────┐│        │
│  │  │Sub Reactor│ │Sub Reactor│ │ ...  ││        │
│  │  │  Thread 1 │ │  Thread 2 │ │      ││        │
│  │  │  epoll +  │ │  epoll +  │ │      ││        │
│  │  │  I/O处理  │ │  I/O处理  │ │      ││        │
│  │  └──────────┘ └──────────┘ └──────┘│        │
│  └─────────────────────────────────────┘        │
│                                                  │
│  每个Sub Reactor有自己的event loop              │
│  每个连接固定在一个Sub Reactor上                │
└─────────────────────────────────────────────────┘
```

### 4.2 特点

- **Main Reactor**（acceptor）：只处理新连接的 accept
- **Sub Reactor**（worker）：每个拥有独立的 event loop 和 epoll fd
- 新连接 round-robin 分配给各 Sub Reactor
- **一个连接的整个生命周期都在同一个 Sub Reactor 线程**
- **优点**：
  - 充分利用多核
  - 连接在单线程中处理，无需加锁
  - accept 不会成为瓶颈
- 这就是 **Netty** 的核心模型（BossGroup + WorkerGroup）

### 4.3 与多线程模型的对比

| 特性 | 单Reactor多线程 | 主从Reactor多线程 |
|------|-----------------|-------------------|
| accept | 主线程 | Main Reactor |
| I/O操作 | 主线程（单线程瓶颈） | Sub Reactors（多线程） |
| 业务逻辑 | Worker线程池 | Sub Reactor线程内 |
| 锁 | 需要（线程间传数据） | 几乎不需要 |
| 扩展性 | 一般 | 优秀 |

---

## 5. 事件驱动思维

### 5.1 核心原则

事件驱动编程的核心：**不要主动等待，而是注册回调，让事件来驱动执行流程**。

```
传统阻塞模型：                    事件驱动模型：
while(1) {                       register_callback(fd, on_read);
    read(fd, buf, len);          register_callback(timer, on_timeout);
    process(buf);                event_loop_run();  // 控制权交给框架
    write(fd, resp, len);
}                                void on_read(fd) {
                                     read(fd, buf);
                                     process(buf);
                                     send_async(fd, resp);
                                 }
```

### 5.2 Callback-Based Programming

- 所有操作都通过回调实现：`on_connection`、`on_message`、`on_close`
- 回调函数不能阻塞，不能做耗时操作
- 如果需要耗时操作，投递到线程池或使用异步I/O

### 5.3 Non-Blocking Everything

- 所有socket都设置 `O_NONBLOCK`
- `read()` 返回 `EAGAIN` 是正常的，不是错误
- `write()` 返回 `EAGAIN` 意味着内核缓冲区满，需要等 `EPOLLOUT`
- `connect()` 返回 `EINPROGRESS` 是非阻塞连接进行中
- `accept()` 返回 `EAGAIN` 是没有新连接了

### 5.4 状态机编程

事件驱动天然适合状态机：

```
enum conn_state {
    READING_HEADER,    // 正在读取头部
    READING_BODY,      // 正在读取消息体
    PROCESSING,        // 正在处理
    SENDING_RESPONSE,  // 正在发送响应
};

void on_message(conn) {
    switch (conn->state) {
        case READING_HEADER:
            if (try_parse_header(conn)) {
                conn->state = READING_BODY;
            }
            break;
        case READING_BODY:
            if (try_parse_body(conn)) {
                conn->state = PROCESSING;
                process_request(conn);
            }
            break;
        ...
    }
}
```

---

## 6. 定时器实现

### 6.1 三种主要实现方式

#### 方式一：最小堆（Min-Heap）

```
         [100ms]           ← 堆顶：最近到期的定时器
        /       \
    [200ms]   [300ms]
    /
[500ms]

特点：
- 插入/删除：O(log n)
- 获取最近到期：O(1)
- 实现简单，适合定时器数量不大的场景
- muduo、libevent 使用此方式
```

#### 方式二：时间轮（Time Wheel）

```
秒级时间轮（60格）：
┌──┬──┬──┬──┬──┬──┬──┬──┬──┐
│ 0│ 1│ 2│ 3│ 4│ ...│58│59│
└──┴──┴──┴──┴──┴──┴──┴──┴──┘
        ↑ 当前指针

每格挂一个链表，存放在该时刻到期的定时器
指针每秒前进一格，执行该格上的所有定时器

特点：
- 插入/删除/到期：O(1)
- 适合大量定时器（如心跳检测）
- Linux内核、Kafka、Netty 使用此方式
- 层级时间轮可处理更大范围的超时
```

#### 方式三：timerfd

```
- Linux特有，将定时器抽象为文件描述符
- 可以直接放入 epoll 监听
- 与 Reactor 模式完美结合
- 精度高（纳秒级）
```

### 6.2 与 epoll 的集成

```c
// 方式1：使用 epoll_wait 的 timeout 参数
int nearest_timeout = get_nearest_timer_timeout();
epoll_wait(epfd, events, max, nearest_timeout);
// 之后检查并执行已到期的定时器

// 方式2：使用 timerfd
int tfd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK);
// 将 tfd 加入 epoll，定时器到期时就像普通 fd 一样触发
```

---

## 7. signalfd - 信号转文件描述符

### 7.1 问题背景

传统信号处理的痛点：
- 信号处理函数（signal handler）在异步上下文执行，只能调用 async-signal-safe 函数
- 在 signal handler 中不能做复杂操作（不能 malloc、不能 printf）
- 与 event loop 结合困难

### 7.2 signalfd 解决方案

```c
#include <sys/signalfd.h>

sigset_t mask;
sigemptyset(&mask);
sigaddset(&mask, SIGINT);
sigaddset(&mask, SIGTERM);

// 阻塞这些信号（不走传统handler）
sigprocmask(SIG_BLOCK, &mask, NULL);

// 创建 signalfd
int sfd = signalfd(-1, &mask, SFD_NONBLOCK | SFD_CLOEXEC);

// 将 sfd 加入 epoll
// 当信号到达时，epoll_wait 返回，read(sfd) 获取信号信息
struct signalfd_siginfo info;
read(sfd, &info, sizeof(info));
printf("Received signal %d\n", info.ssi_signo);
```

### 7.3 优势

- 信号变成普通的文件描述符事件
- 在 event loop 中统一处理，无需 signal handler
- 可以做任意复杂的操作（因为是在正常上下文中）
- 与 Reactor 模式完美集成

---

## 8. eventfd - 线程间通知

### 8.1 概述

`eventfd` 是一个轻量级的线程间通知机制，比 pipe 更高效。

```c
#include <sys/eventfd.h>

int efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);

// 线程A：发送通知
uint64_t val = 1;
write(efd, &val, sizeof(val));   // 原子操作，将 val 加到内部计数器

// 线程B：接收通知（在 epoll_wait 之后）
uint64_t val;
read(efd, &val, sizeof(val));    // 读取并重置计数器为0
// val 是从上次读取以来所有写入的累加值
```

### 8.2 在 Reactor 中的应用

```
Worker线程完成任务后：
1. 将结果放入 Reactor 线程的任务队列（加锁）
2. write(eventfd, 1) 唤醒 Reactor 线程

Reactor线程的 epoll_wait 返回：
1. 检测到 eventfd 可读
2. read(eventfd) 消费通知
3. 从任务队列取出结果（加锁）
4. 执行对应的发送操作
```

### 8.3 对比 pipe

| 特性 | eventfd | pipe |
|------|---------|------|
| 文件描述符数 | 1个 | 2个（读端+写端） |
| 内核开销 | 更小（8字节计数器） | 更大（内核缓冲区） |
| 语义 | 累加计数器 | 字节流 |
| 适用场景 | 通知/唤醒 | 数据传输 |

---

## 9. timerfd - 定时器文件描述符

### 9.1 API

```c
#include <sys/timerfd.h>

// 创建
int tfd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);

// 设置定时
struct itimerspec ts;
ts.it_value.tv_sec = 5;      // 首次触发：5秒后
ts.it_value.tv_nsec = 0;
ts.it_interval.tv_sec = 1;   // 之后每1秒触发
ts.it_interval.tv_nsec = 0;
timerfd_settime(tfd, 0, &ts, NULL);

// 在 epoll 循环中
// 当定时器到期，tfd 变为可读
uint64_t expirations;
read(tfd, &expirations, sizeof(expirations));
// expirations = 自上次read以来到期的次数
```

### 9.2 与 epoll 集成

```c
struct epoll_event ev;
ev.events = EPOLLIN;
ev.data.fd = tfd;
epoll_ctl(epfd, EPOLL_CTL_ADD, tfd, &ev);

// 在主循环中，timerfd到期会触发 EPOLLIN 事件
// 统一用 epoll_wait 处理 I/O 和定时器，简洁优雅
```

### 9.3 优势

- 精度高：纳秒级
- 与 epoll/Reactor 完美集成：统一的事件处理方式
- 不需要 signal handler（对比 SIGALRM）
- 不需要额外的定时器管理数据结构（对比 min-heap/time-wheel）

---

## 10. 优雅关闭与半关闭

### 10.1 问题

直接 `close(fd)` 的问题：
- 输出缓冲区中可能还有数据没发完
- 对端可能还在发送数据
- TCP连接状态异常（RST 而不是正常的四次挥手）

### 10.2 半关闭（Half-Close）

```c
shutdown(fd, SHUT_WR);  // 关闭写端，发送 FIN
// 此时仍然可以接收对端的数据
// 等对端也关闭（read返回0），再 close(fd)
```

### 10.3 优雅关闭流程

```
                  应用层                    TCP层
                    │
     1. 用户调用 shutdown()
                    │
     2. 检查输出缓冲区
        ├─ 如果非空：等数据发完再 shutdown(SHUT_WR)
        └─ 如果为空：立即 shutdown(SHUT_WR)
                    │                    ──> FIN ──>
     3. 进入半关闭状态
        继续读取对端数据              <── data/FIN <──
                    │
     4. read() 返回 0（对端关闭）
                    │
     5. close(fd)
        释放资源
```

### 10.4 在 Reactor 中的实现

```c
void tcp_connection_shutdown(conn) {
    conn->state = DISCONNECTING;
    if (buffer_readable_bytes(&conn->output_buffer) == 0) {
        // 输出缓冲区为空，立即关闭写端
        shutdown(conn->fd, SHUT_WR);
    } else {
        // 等输出缓冲区写完后再关闭
        // write callback 中会检查状态并调用 shutdown
    }
}

void handle_write(conn) {
    // 写数据...
    if (buffer_readable_bytes(&conn->output_buffer) == 0) {
        disable_writing(conn->channel);
        if (conn->state == DISCONNECTING) {
            shutdown(conn->fd, SHUT_WR);  // 数据发完，现在关闭写端
        }
    }
}
```

### 10.5 服务器关闭流程

```
1. 停止 accept 新连接（关闭 listen_fd）
2. 对每个现有连接发起 shutdown
3. 等待所有连接关闭（设置超时）
4. 超时后强制 close 剩余连接
5. 释放所有资源
6. 退出 event loop
```

---

## 11. Buffer 设计

### 11.1 为什么需要 Buffer

- `read()` 可能一次读不到完整消息 → 需要 **input buffer** 积攒数据
- `write()` 可能一次写不完 → 需要 **output buffer** 缓存待发送数据
- 应用层不应关心底层 I/O 的碎片化

### 11.2 Buffer 结构

```
线性Buffer（muduo风格）：

+-------------------+------------------+------------------+
|  已读区域(废弃)   |   可读数据        |   可写空间        |
+-------------------+------------------+------------------+
0              read_index         write_index          capacity

buffer_readable_bytes = write_index - read_index
buffer_writable_bytes = capacity - write_index
```

### 11.3 核心操作

#### 追加数据（append）
```
写入 len 字节到 buffer：
1. 如果 writable_bytes >= len → 直接拷贝到 write_index 位置
2. 如果 writable_bytes < len 但 总空间够 → compact（整理）后拷贝
3. 如果总空间不够 → realloc 扩容后拷贝
```

#### 整理（compact）
```
将可读数据移动到buffer开头：
memmove(data, data + read_index, readable_bytes);
write_index = readable_bytes;
read_index = 0;

目的：回收已读区域的空间，避免频繁 realloc
```

#### 自动扩容（auto-grow）
```
新容量 = max(当前容量 * 2, 需要的容量)
data = realloc(data, 新容量);
```

### 11.4 高效读取：readv + 栈空间

```c
ssize_t buffer_read_fd(buffer, fd) {
    char extra_buf[65536];  // 64KB 栈空间

    struct iovec vec[2];
    vec[0].iov_base = buffer->data + buffer->write_index;
    vec[0].iov_len  = writable_bytes;
    vec[1].iov_base = extra_buf;
    vec[1].iov_len  = sizeof(extra_buf);

    ssize_t n = readv(fd, vec, 2);

    if (n <= writable_bytes) {
        buffer->write_index += n;
    } else {
        buffer->write_index = buffer->capacity;
        buffer_append(buffer, extra_buf, n - writable_bytes);
    }
    return n;
}
```

**技巧**：使用 `readv` 同时读入 buffer 剩余空间和栈上的临时空间。这样：
- 不需要预先分配很大的 buffer
- 一次 `readv` 就能读取大量数据
- 只在必要时才扩容 buffer

### 11.5 高水位与低水位

```
高水位回调（High Water Mark）：
- 当输出缓冲区超过阈值时触发
- 用途：流量控制，防止发送过快导致内存暴涨
- 例：output_buffer > 64MB 时暂停读取上游数据

低水位回调（Write Complete）：
- 当输出缓冲区全部写完时触发
- 用途：通知应用层可以继续发送数据
```

---

## 总结

### Reactor模式选型指南

| 应用场景 | 推荐模型 | 典型案例 |
|---------|---------|---------|
| 业务极快（纯内存操作） | 单Reactor单线程 | Redis |
| 业务有一定计算量 | 单Reactor多线程 | — |
| 高并发、高吞吐 | 主从Reactor多线程 | Netty, Nginx |

### 关键设计原则

1. **One Loop Per Thread**：每个线程一个 event loop，避免竞争
2. **Non-Blocking I/O**：所有 fd 都设为非阻塞
3. **Buffer Everything**：输入输出都经过 buffer
4. **回调不能阻塞**：耗时操作投递到线程池
5. **优雅关闭**：先 shutdown(SHUT_WR)，等对端关闭，再 close

### Linux 特殊文件描述符

| fd 类型 | 用途 | 头文件 |
|---------|------|--------|
| eventfd | 线程间通知/唤醒 | `<sys/eventfd.h>` |
| timerfd | 定时器 | `<sys/timerfd.h>` |
| signalfd | 信号处理 | `<sys/signalfd.h>` |

这三个 fd 都可以加入 epoll，实现 **统一的事件驱动编程模型**。
