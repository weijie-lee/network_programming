# 第10章 高级主题 - 知识笔记

## 目录

1. [SIGPIPE屏蔽](#1-sigpipe屏蔽)
2. [SO_REUSEADDR与TIME_WAIT](#2-so_reuseaddr与time_wait)
3. [SO_REUSEPORT与惊群](#3-so_reuseport与惊群)
4. [SO_KEEPALIVE与应用层心跳](#4-so_keepalive与应用层心跳)
5. [TCP_NODELAY与Nagle算法](#5-tcp_nodelay与nagle算法)
6. [SO_LINGER](#6-so_linger)
7. [收发缓冲区调整](#7-收发缓冲区调整)
8. [超时控制](#8-超时控制)
9. [getsockopt/setsockopt](#9-getsockoptsetsockopt)
10. [getsockname/getpeername](#10-getsocknamegetpeername)
11. [readv/writev](#11-readvwritev)
12. [sendfile零拷贝](#12-sendfile零拷贝)
13. [getaddrinfo](#13-getaddrinfo)

---

## 1. SIGPIPE屏蔽

### 问题产生的原因

当进程向一个**已经关闭的socket**（对端已经关闭了读端）写入数据时，内核会向该进程发送`SIGPIPE`信号。该信号的默认行为是**终止进程**，这在服务器程序中是致命的——一个客户端的异常断开不应该导致整个服务器崩溃。

**触发流程：**

```
1. 客户端关闭连接（发送FIN）
2. 服务器第一次write → 对端回复RST
3. 服务器第二次write → 内核发送SIGPIPE给进程
   （第一次write可能成功返回，因为数据已经写入发送缓冲区）
```

> **关键理解：** 第一次write往往不会触发SIGPIPE，因为此时TCP连接处于CLOSE_WAIT状态，数据可以写入发送缓冲区。当对端回复RST后，第二次write才会触发SIGPIPE。

### 解决方案

**方案一：全局忽略SIGPIPE信号**

```c
signal(SIGPIPE, SIG_IGN);
```

简单直接，适合绝大多数网络服务器。忽略后，write()会返回-1，errno设置为`EPIPE`，程序可以正常处理错误。

**方案二：使用sigaction设置处理函数**

```c
struct sigaction sa;
sa.sa_handler = SIG_IGN;
sa.sa_flags = 0;
sigemptyset(&sa.sa_mask);
sigaction(SIGPIPE, &sa, NULL);
```

sigaction比signal更加可靠，行为在所有UNIX系统上一致。

**方案三：使用MSG_NOSIGNAL标志**

```c
send(fd, buf, len, MSG_NOSIGNAL);
```

仅对当前这次send调用生效，不影响其他地方。适合库代码，不想改变全局信号行为。

### 最佳实践

- 服务器启动时，在main函数最前面就调用`signal(SIGPIPE, SIG_IGN)`
- 每次write/send后检查返回值，如果返回-1且errno为EPIPE，说明对端已关闭
- 库代码中使用MSG_NOSIGNAL，避免影响调用者的信号设置

---

## 2. SO_REUSEADDR与TIME_WAIT

### TIME_WAIT存在的原因

TCP连接关闭后，**主动关闭方**会进入TIME_WAIT状态，持续**2MSL**（Maximum Segment Lifetime，通常为60秒）。

**TIME_WAIT存在的两个核心理由：**

1. **确保最后一个ACK到达对端：** 如果主动关闭方发出的最后一个ACK丢失，被动关闭方会重传FIN，此时主动关闭方需要在TIME_WAIT状态下能够重新发送ACK。如果已经关闭了，会发送RST，导致对端认为连接异常终止。

2. **防止延迟的旧数据包干扰新连接：** 如果立即复用相同的四元组（源IP、源端口、目标IP、目标端口）建立新连接，网络中延迟的旧数据包可能被新连接误收。2MSL的等待确保旧数据包在网络中消亡。

```
主动关闭方                  被动关闭方
   |                           |
   |--- FIN --->               |  (FIN_WAIT_1)
   |          <--- ACK -----   |  (CLOSE_WAIT)
   |          <--- FIN -----   |
   |--- ACK --->               |  (LAST_ACK → CLOSED)
   |                           |
   | [TIME_WAIT: 2MSL等待]     |
   |                           |
   | → CLOSED                  |
```

### SO_REUSEADDR的作用

服务器重启时，如果之前的连接还处于TIME_WAIT状态，bind()会失败并返回`EADDRINUSE`。SO_REUSEADDR允许bind一个处于TIME_WAIT状态的地址。

```c
int opt = 1;
setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
```

**SO_REUSEADDR的具体语义：**

- 允许bind到一个处于TIME_WAIT状态的本地地址
- 允许多个socket bind到相同端口，只要IP地址不同（如0.0.0.0和192.168.1.1）
- **不允许**两个socket bind到完全相同的IP+端口（除非用SO_REUSEPORT）

### 最佳实践

- **所有TCP服务器**在bind之前都应该设置SO_REUSEADDR
- 这是标准做法，几乎没有不设置的理由
- 注意：SO_REUSEADDR不会影响安全性，它只是允许在TIME_WAIT期间重新绑定

---

## 3. SO_REUSEPORT与惊群

### 惊群问题（Thundering Herd）

传统模型中，多个进程/线程同时在同一个监听socket上调用accept()。当新连接到来时，内核会唤醒**所有**等待的进程/线程，但只有一个能成功accept，其余的被白白唤醒，浪费CPU资源。

```
新连接到来 → 唤醒所有N个worker → 只有1个成功accept
                                → 其余N-1个白白唤醒（惊群）
```

> 注意：Linux 2.6之后的accept()本身已经解决了惊群（只唤醒一个），但epoll_wait()在多进程共享同一个epoll fd时仍然存在惊群问题。

### SO_REUSEPORT解决方案

Linux 3.9引入了SO_REUSEPORT选项，允许**多个socket绑定到完全相同的IP和端口**，内核在它们之间做负载均衡。

```c
int opt = 1;
setsockopt(sockfd, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt));
```

**工作原理：**

```
客户端连接
    ↓
[内核负载均衡器]
    ↓          ↓          ↓
 Worker 1   Worker 2   Worker 3
 (独立socket) (独立socket) (独立socket)
```

**优点：**
- 每个worker有独立的监听socket和独立的accept队列
- 内核根据四元组的hash值分配连接，天然负载均衡
- 完全避免惊群问题
- 每个worker有独立的epoll实例，无锁竞争

**SO_REUSEPORT vs SO_REUSEADDR：**

| 特性 | SO_REUSEADDR | SO_REUSEPORT |
|------|-------------|-------------|
| 允许绑定TIME_WAIT地址 | ✅ | ✅ |
| 允许多socket绑定相同地址 | ❌（需要不同IP） | ✅ |
| 内核负载均衡 | ❌ | ✅ |
| 解决惊群 | ❌ | ✅ |

---

## 4. SO_KEEPALIVE与应用层心跳

### TCP Keepalive机制

TCP的keepalive是一种**探测对端是否存活**的机制。当连接空闲一段时间后，开启keepalive的一端会发送探测报文。

```c
int opt = 1;
setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &opt, sizeof(opt));

/* Linux特有参数 */
int idle = 60;     /* 空闲60秒后开始探测 */
int intvl = 10;    /* 每10秒探测一次 */
int cnt = 3;       /* 探测3次无响应则断开 */
setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &intvl, sizeof(intvl));
setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &cnt, sizeof(cnt));
```

**三个关键参数：**

| 参数 | 默认值 | 说明 |
|------|--------|------|
| TCP_KEEPIDLE | 7200秒（2小时） | 连接空闲多久后开始发送探测 |
| TCP_KEEPINTVL | 75秒 | 探测间隔 |
| TCP_KEEPCNT | 9 | 最大探测次数 |

默认配置下，需要**2小时 + 75×9 = 7200+675 = 7875秒（约2小时11分钟）**才能发现死连接，这对大多数应用来说太慢了。

### 为什么需要应用层心跳

**TCP Keepalive的局限：**

1. **默认时间太长：** 2小时才开始探测，不适合需要快速感知断线的场景
2. **只能检测网络层连通性：** 如果对端进程死锁或假死，TCP层可能仍然正常回复ACK，但应用已经无法处理业务
3. **中间设备干扰：** NAT网关、防火墙可能代替目标回复keepalive探测，掩盖真实的连接状态
4. **不够灵活：** 无法携带业务信息（如最后一次处理的消息ID）

**应用层心跳的优势：**

```
客户端                    服务器
   |                        |
   |--- HEARTBEAT(seq=1) -->|  每5秒发一次
   |<-- HEARTBEAT_ACK(1) ---|
   |                        |
   |--- HEARTBEAT(seq=2) -->|
   |<-- HEARTBEAT_ACK(2) ---|
   |                        |
   |--- HEARTBEAT(seq=3) -->|  如果3次无响应
   |       (无响应)          |  → 判定断线，关闭连接
   |--- HEARTBEAT(seq=4) -->|
   |       (无响应)          |
   |--- HEARTBEAT(seq=5) -->|
   |       (无响应)          |
   | [断线处理]              |
```

- **快速检测：** 可以设置5秒间隔，15秒内发现断线
- **端到端验证：** 心跳需要应用层处理并回复，可以验证进程是否存活
- **携带信息：** 可以在心跳中附带负载信息、时间戳等
- **双向检测：** 双方都可以发送心跳

### 最佳实践

- 同时启用TCP Keepalive和应用层心跳作为双重保障
- TCP Keepalive参数调小（如idle=60, intvl=10, cnt=3）
- 应用层心跳间隔根据业务需求设定，通常5-30秒

---

## 5. TCP_NODELAY与Nagle算法

### Nagle算法的工作原理

Nagle算法（RFC 896）的目标是减少网络上的小包数量（避免"silly window syndrome"）。

**规则：** 如果有已发送但未被确认的数据，则缓冲新的小数据，等到以下条件之一满足时才发送：
1. 收到之前数据的ACK
2. 缓冲区积累到MSS（Maximum Segment Size）大小

```
没有Nagle：
  write("H") → [发送 "H"]
  write("e") → [发送 "e"]
  write("l") → [发送 "l"]
  write("l") → [发送 "l"]
  write("o") → [发送 "o"]
  → 5个TCP段

有Nagle：
  write("H") → [发送 "H"]  (没有未确认数据，立即发送)
  write("e") → [缓冲]       (等待"H"的ACK)
  write("l") → [缓冲]
  write("l") → [缓冲]
  write("o") → [缓冲]
  收到ACK    → [发送 "ello"]
  → 2个TCP段
```

### Nagle与Delayed ACK的交互问题

Delayed ACK是TCP的另一个优化：接收方不立即回复ACK，而是等待最多200ms，希望能搭载在反向数据中一起发送。

**灾难性交互：**

```
发送方(Nagle开启)              接收方(Delayed ACK)
  write(header)  → [发送]
                                收到header → [等待200ms再ACK]
  write(body)    → [缓冲]
                                ... 等待 ...
                   (等待ACK)    ... 等待 ...
                                [200ms超时，发送ACK]
                 → [发送body]
```

这导致每次请求额外增加200ms延迟！这就是为什么在write-write-read模式下，Nagle+DelayedACK会导致严重延迟。

### TCP_NODELAY

```c
int flag = 1;
setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));
```

设置TCP_NODELAY后，**禁用Nagle算法**，每次write都会立即发送。

### 何时禁用Nagle（设置TCP_NODELAY）

| 场景 | 建议 |
|------|------|
| 交互式应用（SSH、游戏） | 禁用Nagle（设TCP_NODELAY） |
| 实时通信（聊天、信令） | 禁用Nagle |
| 批量数据传输（文件传输） | 保持Nagle（默认） |
| HTTP服务器 | 通常禁用Nagle |
| 数据库协议 | 通常禁用Nagle |

### 替代方案

与其禁用Nagle，更好的做法是**合并小写入**：

```c
/* 不好的做法：两次小write */
write(fd, header, header_len);
write(fd, body, body_len);

/* 好的做法：用writev一次发送 */
struct iovec iov[2];
iov[0].iov_base = header;
iov[0].iov_len = header_len;
iov[1].iov_base = body;
iov[1].iov_len = body_len;
writev(fd, iov, 2);
```

writev既避免了多次系统调用，又不需要禁用Nagle算法。

---

## 6. SO_LINGER

### 基本概念

SO_LINGER控制close()的行为，决定是否等待发送缓冲区中的数据发送完毕。

```c
struct linger lg;
lg.l_onoff = 1;     /* 启用linger */
lg.l_linger = 5;    /* 超时5秒 */
setsockopt(fd, SOL_SOCKET, SO_LINGER, &lg, sizeof(lg));
```

### 三种行为

**情况一：l_onoff = 0（默认）**
- close()立即返回
- 内核继续在后台发送缓冲区中的数据
- 正常的四次挥手过程

```
close() → 立即返回
           内核后台: 发送剩余数据 → FIN → 四次挥手
```

**情况二：l_onoff = 1, l_linger > 0**
- close()阻塞，等待数据发送完毕或超时
- 如果在l_linger秒内数据发送完毕 → 正常关闭
- 如果超时 → 发送RST强制关闭，丢弃未发送的数据

```
close() → [阻塞等待，最多l_linger秒]
           数据发送完毕 → 正常FIN关闭 → close返回0
           或
           超时 → RST强制关闭 → close返回-1, errno=EWOULDBLOCK
```

**情况三：l_onoff = 1, l_linger = 0（硬关闭/Hard Close）**
- close()立即返回
- 丢弃发送缓冲区中所有数据
- 发送RST给对端（不经过四次挥手）
- **不会进入TIME_WAIT状态**

```
close() → 立即返回
           发送RST → 连接立即终止
           不经过TIME_WAIT
```

### 使用场景

| 场景 | 推荐设置 |
|------|---------|
| 正常服务器 | 默认（不设linger） |
| 需要避免TIME_WAIT | l_onoff=1, l_linger=0 |
| 需要确保数据发送完毕 | l_onoff=1, l_linger>0 |
| 异常连接的快速清理 | l_onoff=1, l_linger=0 |

> **警告：** l_linger=0的硬关闭会导致对端收到RST，可能丢失数据。除非确实需要，否则不要使用。

---

## 7. 收发缓冲区调整

### SO_SNDBUF和SO_RCVBUF

每个TCP socket都有**发送缓冲区**和**接收缓冲区**，它们的大小直接影响网络吞吐量。

```c
int sndbuf = 256 * 1024;  /* 256KB */
int rcvbuf = 256 * 1024;  /* 256KB */
setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));
setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));

/* 读取实际值（内核会翻倍） */
socklen_t len = sizeof(sndbuf);
getsockopt(fd, SOL_SOCKET, SO_SNDBUF, &sndbuf, &len);
printf("Actual SO_SNDBUF: %d\n", sndbuf);  /* 可能是512KB */
```

> **重要：** Linux内核会将设置的值翻倍（额外空间用于内核的元数据管理），所以getsockopt返回的值通常是setsockopt设置值的两倍。

### 缓冲区大小与BDP

**BDP（Bandwidth-Delay Product，带宽延迟积）** 决定了需要多大的缓冲区才能充分利用链路：

```
BDP = 带宽 × RTT

例：100Mbps链路，RTT = 100ms
BDP = 100Mbps × 0.1s = 10Mbit = 1.25MB
```

缓冲区应该至少等于BDP才能充分利用带宽。

### Linux自动调优

Linux内核支持**TCP缓冲区自动调优**：

```
/proc/sys/net/ipv4/tcp_wmem  → 发送缓冲区 (min, default, max)
/proc/sys/net/ipv4/tcp_rmem  → 接收缓冲区 (min, default, max)
/proc/sys/net/core/wmem_max  → 发送缓冲区绝对上限
/proc/sys/net/core/rmem_max  → 接收缓冲区绝对上限
```

**注意：** 一旦程序调用setsockopt设置了SO_RCVBUF，内核的**自动调优**就会对该socket**禁用**。所以除非你确实知道需要多大的缓冲区，否则不要手动设置，让内核自动调整。

### 最佳实践

- 大多数情况下，让内核自动调优
- 如果需要手动设置，在connect/listen之前设置
- 高延迟高带宽网络（如跨洲链路）可能需要增大缓冲区
- 大量长连接时，缩小缓冲区可以节省内存

---

## 8. 超时控制

### SO_SNDTIMEO和SO_RCVTIMEO

为socket的发送和接收操作设置超时时间：

```c
struct timeval tv;
tv.tv_sec = 5;
tv.tv_usec = 0;

/* 接收超时 */
setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

/* 发送超时 */
setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
```

超时后，read()/recv()返回-1，errno设置为`EAGAIN`或`EWOULDBLOCK`。

**影响的操作：**
- SO_RCVTIMEO：影响 read, recv, recvfrom, recvmsg, **accept**
- SO_SNDTIMEO：影响 write, send, sendto, sendmsg, **connect**

### connect超时

connect的超时特别常用，因为默认的connect超时可能长达75秒或更长：

```c
/* 方法一：SO_SNDTIMEO */
struct timeval tv = {3, 0};  /* 3秒超时 */
setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
if (connect(fd, ...) < 0 && errno == EINPROGRESS) {
    /* 超时 */
}

/* 方法二：非阻塞connect + select */
fcntl(fd, F_SETFL, O_NONBLOCK);
connect(fd, ...);  /* 立即返回 EINPROGRESS */
fd_set wset;
FD_ZERO(&wset);
FD_SET(fd, &wset);
struct timeval tv = {3, 0};
if (select(fd + 1, NULL, &wset, NULL, &tv) > 0) {
    int err;
    socklen_t len = sizeof(err);
    getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
    if (err == 0) { /* 连接成功 */ }
}

/* 方法三：alarm/setitimer */
alarm(3);  /* 3秒后发送SIGALRM */
connect(fd, ...);  /* SIGALRM中断connect，返回EINTR */
alarm(0);  /* 取消定时器 */
```

### 各种超时方式比较

| 方式 | 优点 | 缺点 |
|------|------|------|
| SO_SNDTIMEO/SO_RCVTIMEO | 简单直接 | 粒度受限于timeval |
| select/poll/epoll超时 | 灵活，可同时等待多个fd | 代码稍复杂 |
| alarm/setitimer | 适用于任何阻塞调用 | 信号不安全，影响全局 |
| 非阻塞+事件循环 | 最灵活，性能最好 | 代码复杂度最高 |

---

## 9. getsockopt/setsockopt

### 函数原型

```c
#include <sys/socket.h>

int getsockopt(int sockfd, int level, int optname,
               void *optval, socklen_t *optlen);
int setsockopt(int sockfd, int level, int optname,
               const void *optval, socklen_t optlen);
```

### 层级（level）

| level | 说明 | 常用选项 |
|-------|------|---------|
| SOL_SOCKET | 通用socket选项 | SO_REUSEADDR, SO_KEEPALIVE, SO_LINGER, SO_SNDBUF, SO_RCVBUF |
| IPPROTO_TCP | TCP特有选项 | TCP_NODELAY, TCP_KEEPIDLE, TCP_KEEPINTVL, TCP_KEEPCNT |
| IPPROTO_IP | IP层选项 | IP_TTL, IP_TOS, IP_MULTICAST_TTL |
| IPPROTO_IPV6 | IPv6选项 | IPV6_V6ONLY |

### 常用选项类型

```c
/* int类型（布尔值，0或1） */
int opt = 1;
setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

/* int类型（具体数值） */
int bufsize = 65536;
setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &bufsize, sizeof(bufsize));

/* struct timeval */
struct timeval tv = {5, 0};
setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

/* struct linger */
struct linger lg = {1, 5};
setsockopt(fd, SOL_SOCKET, SO_LINGER, &lg, sizeof(lg));
```

### 注意事项

- setsockopt应该在bind/listen/connect之前调用（部分选项）
- getsockopt的optlen参数是**值-结果**参数，调用前需初始化
- 某些选项是**只读**的（如SO_TYPE, SO_ERROR）
- SO_ERROR是特殊的：getsockopt读取后会自动清除错误

---

## 10. getsockname/getpeername

### 函数原型

```c
#include <sys/socket.h>

int getsockname(int sockfd, struct sockaddr *addr, socklen_t *addrlen);
int getpeername(int sockfd, struct sockaddr *addr, socklen_t *addrlen);
```

### 用途

**getsockname** - 获取socket的本地地址：
- 当bind到0.0.0.0:0时，获取内核分配的实际端口号
- connect之后，获取本地使用的IP和端口
- 在多网卡机器上，确定连接从哪个接口出去

**getpeername** - 获取socket的对端地址：
- accept之后已经知道对端地址（accept的第二个参数），但如果某个函数只拿到fd，可以用getpeername获取
- 日志记录中使用

### 使用示例

```c
struct sockaddr_in local_addr;
socklen_t addr_len = sizeof(local_addr);

/* 获取本地地址 */
getsockname(fd, (struct sockaddr *)&local_addr, &addr_len);
printf("Local: %s:%d\n",
       inet_ntoa(local_addr.sin_addr),
       ntohs(local_addr.sin_port));

/* 获取对端地址 */
struct sockaddr_in peer_addr;
addr_len = sizeof(peer_addr);
getpeername(fd, (struct sockaddr *)&peer_addr, &addr_len);
printf("Peer: %s:%d\n",
       inet_ntoa(peer_addr.sin_addr),
       ntohs(peer_addr.sin_port));
```

---

## 11. readv/writev

### 散布/聚集I/O（Scatter/Gather I/O）

readv和writev允许在**一次系统调用**中读写多个不连续的缓冲区。

```c
#include <sys/uio.h>

ssize_t readv(int fd, const struct iovec *iov, int iovcnt);
ssize_t writev(int fd, const struct iovec *iov, int iovcnt);

struct iovec {
    void  *iov_base;  /* 缓冲区起始地址 */
    size_t iov_len;   /* 缓冲区长度 */
};
```

### 优势

1. **原子性：** 一次系统调用完成，避免多次write之间数据交错（在UDP中特别重要）
2. **减少系统调用：** 一次writev代替多次write，减少用户态-内核态切换
3. **避免数据拷贝：** 不需要先把多个缓冲区拼接到一个大缓冲区
4. **与Nagle友好：** 数据在一次调用中提交，避免Nagle+DelayedACK的延迟问题

### 典型使用场景

```c
/* 场景：发送"协议头 + 数据体"，不需要额外的拷贝 */
struct header hdr = { .type = MSG_DATA, .length = data_len };
struct iovec iov[2];
iov[0].iov_base = &hdr;
iov[0].iov_len = sizeof(hdr);
iov[1].iov_base = data;
iov[1].iov_len = data_len;
writev(fd, iov, 2);

/* 接收端：分别读到header和body */
struct header recv_hdr;
char recv_data[4096];
struct iovec riov[2];
riov[0].iov_base = &recv_hdr;
riov[0].iov_len = sizeof(recv_hdr);
riov[1].iov_base = recv_data;
riov[1].iov_len = sizeof(recv_data);
readv(fd, riov, 2);
```

### 注意事项

- readv/writev的返回值是实际读写的**总字节数**
- 可能出现短读/短写（特别是在socket上），需要处理
- iov_len的总和不能超过ssize_t的最大值
- Linux限制iovcnt最大为1024（IOV_MAX或UIO_MAXIOV）

---

## 12. sendfile零拷贝

### 传统文件发送的问题

```
传统方式（4次拷贝，4次上下文切换）：
  read(file_fd, buf, len)   →  磁盘 → 内核缓冲区 → 用户缓冲区
  write(sock_fd, buf, len)  →  用户缓冲区 → 内核socket缓冲区 → 网卡

  磁盘 → [DMA拷贝] → 内核页缓存
  内核页缓存 → [CPU拷贝] → 用户空间buf
  用户空间buf → [CPU拷贝] → socket发送缓冲区
  socket发送缓冲区 → [DMA拷贝] → 网卡
```

### sendfile零拷贝

```c
#include <sys/sendfile.h>

ssize_t sendfile(int out_fd, int in_fd, off_t *offset, size_t count);
```

```
sendfile方式（2次拷贝，2次上下文切换）：
  sendfile(sock_fd, file_fd, &offset, len)

  磁盘 → [DMA拷贝] → 内核页缓存
  内核页缓存 → [CPU拷贝] → socket发送缓冲区
  socket发送缓冲区 → [DMA拷贝] → 网卡

  （如果网卡支持scatter-gather DMA，可以进一步优化为只有DMA拷贝）
```

**优势：**
- 数据不经过用户空间，减少了2次CPU拷贝
- 减少了上下文切换（1次系统调用而非2次）
- 非常适合静态文件服务（Nginx就大量使用sendfile）

### 使用限制

- `in_fd`必须是支持mmap的文件描述符（普通文件、块设备），不能是socket
- `out_fd`在Linux 2.6.33之前必须是socket，之后可以是任意文件
- 不能对数据做任何处理（如压缩、加密），因为数据不经过用户空间
- offset不能超过文件大小

### 典型应用

```c
/* 静态文件服务器核心代码 */
struct stat st;
fstat(file_fd, &st);

/* 发送HTTP头 */
char header[1024];
int hlen = snprintf(header, sizeof(header),
    "HTTP/1.1 200 OK\r\n"
    "Content-Length: %ld\r\n"
    "Content-Type: text/html\r\n"
    "\r\n", st.st_size);
write(client_fd, header, hlen);

/* 用sendfile发送文件内容 */
off_t offset = 0;
sendfile(client_fd, file_fd, &offset, st.st_size);
```

---

## 13. getaddrinfo

### 为什么需要getaddrinfo

传统的`gethostbyname()`存在以下问题：
- 不支持IPv6
- 不是线程安全的（返回静态缓冲区）
- 不能同时解析服务名（如"http"→80）

`getaddrinfo()`是POSIX标准推荐的**协议无关**的地址解析函数，同时支持IPv4和IPv6。

### 函数原型

```c
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>

int getaddrinfo(const char *node,        /* 主机名或IP地址字符串 */
                const char *service,     /* 服务名或端口号字符串 */
                const struct addrinfo *hints,  /* 过滤条件 */
                struct addrinfo **res);  /* 结果链表 */

void freeaddrinfo(struct addrinfo *res);
const char *gai_strerror(int errcode);

struct addrinfo {
    int              ai_flags;      /* AI_PASSIVE, AI_CANONNAME, ... */
    int              ai_family;     /* AF_INET, AF_INET6, AF_UNSPEC */
    int              ai_socktype;   /* SOCK_STREAM, SOCK_DGRAM */
    int              ai_protocol;   /* IPPROTO_TCP, IPPROTO_UDP */
    socklen_t        ai_addrlen;    /* sizeof(struct sockaddr_in/in6) */
    struct sockaddr *ai_addr;       /* 地址（可直接用于connect/bind） */
    char            *ai_canonname;  /* 规范主机名 */
    struct addrinfo *ai_next;       /* 链表中下一个结果 */
};
```

### 使用模式

**客户端连接：**

```c
struct addrinfo hints, *res, *p;
memset(&hints, 0, sizeof(hints));
hints.ai_family = AF_UNSPEC;      /* IPv4 or IPv6 */
hints.ai_socktype = SOCK_STREAM;  /* TCP */

int rv = getaddrinfo("www.example.com", "80", &hints, &res);
if (rv != 0) {
    fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(rv));
    exit(1);
}

/* 遍历结果，尝试连接 */
int sockfd;
for (p = res; p != NULL; p = p->ai_next) {
    sockfd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
    if (sockfd < 0) continue;
    if (connect(sockfd, p->ai_addr, p->ai_addrlen) == 0) break;
    close(sockfd);
}
freeaddrinfo(res);
```

**服务器绑定：**

```c
struct addrinfo hints, *res;
memset(&hints, 0, sizeof(hints));
hints.ai_family = AF_UNSPEC;
hints.ai_socktype = SOCK_STREAM;
hints.ai_flags = AI_PASSIVE;  /* 用于bind，返回通配地址 */

getaddrinfo(NULL, "8080", &hints, &res);
/* res->ai_addr 将是 0.0.0.0:8080 或 [::]:8080 */

int sockfd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
bind(sockfd, res->ai_addr, res->ai_addrlen);
freeaddrinfo(res);
```

### hints字段说明

| 字段 | 说明 |
|------|------|
| ai_family = AF_UNSPEC | 返回IPv4和IPv6地址 |
| ai_family = AF_INET | 只返回IPv4 |
| ai_family = AF_INET6 | 只返回IPv6 |
| ai_socktype = SOCK_STREAM | TCP |
| ai_socktype = SOCK_DGRAM | UDP |
| ai_flags = AI_PASSIVE | 用于服务器bind（node为NULL时返回通配地址） |
| ai_flags = AI_CANONNAME | 返回规范主机名 |
| ai_flags = AI_NUMERICHOST | node必须是数字地址，不做DNS查询 |

### getaddrinfo vs gethostbyname

| 特性 | getaddrinfo | gethostbyname |
|------|------------|---------------|
| IPv6支持 | ✅ | ❌ |
| 线程安全 | ✅ | ❌（需用gethostbyname_r） |
| 协议无关 | ✅ | ❌ |
| 服务名解析 | ✅ | ❌ |
| 标准 | POSIX | 已废弃 |

---

## 总结

本章涵盖了网络编程中的各种高级技巧和优化手段。这些知识在开发高性能、高可靠性的网络服务时至关重要：

- **信号处理（SIGPIPE）：** 服务器的基本防护
- **Socket选项：** 精细控制TCP行为
- **心跳机制：** 检测死连接
- **零拷贝（sendfile）：** 高性能文件传输
- **地址解析（getaddrinfo）：** 现代化的协议无关编程

掌握这些高级主题，意味着从"能写网络程序"进阶到"能写好网络程序"。
