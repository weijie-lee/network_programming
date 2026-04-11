# Chapter 8: epoll 深入详解

## 1. epoll 核心 API

### 1.1 epoll_create / epoll_create1

```c
#include <sys/epoll.h>

int epoll_create(int size);      // size 参数已被忽略,但必须 > 0
int epoll_create1(int flags);    // flags 可以为 0 或 EPOLL_CLOEXEC
```

- 返回一个 epoll 实例的文件描述符（epfd）
- `epoll_create1(EPOLL_CLOEXEC)` 等价于创建后对 epfd 设置 `FD_CLOEXEC`，防止 exec 后泄漏
- 使用完毕后必须 `close(epfd)`

### 1.2 epoll_ctl

```c
int epoll_ctl(int epfd, int op, int fd, struct epoll_event *event);
```

操作类型（op）：
- `EPOLL_CTL_ADD` — 注册新的 fd 到 epoll 实例
- `EPOLL_CTL_MOD` — 修改已注册 fd 的监听事件
- `EPOLL_CTL_DEL` — 从 epoll 实例中删除 fd（event 参数可传 NULL）

### 1.3 epoll_wait

```c
int epoll_wait(int epfd, struct epoll_event *events, int maxevents, int timeout);
```

- `events`：用户分配的数组，内核将就绪事件填入其中
- `maxevents`：数组大小，必须 > 0
- `timeout`：-1 表示永久阻塞，0 表示立即返回，>0 表示等待的毫秒数
- 返回值：就绪事件数量，0 表示超时，-1 表示出错

### 1.4 epoll_event 结构体

```c
struct epoll_event {
    uint32_t     events;    // 事件掩码（EPOLLIN, EPOLLOUT, ...）
    epoll_data_t data;      // 用户数据
};

typedef union epoll_data {
    void    *ptr;    // 可指向自定义结构体（常用于关联连接上下文）
    int      fd;     // 直接存储文件描述符（简单场景常用）
    uint32_t u32;
    uint64_t u64;
} epoll_data_t;
```

**data 联合体的使用策略**：
- **fd 方式**：简单场景直接存 fd，回调时通过 `events[i].data.fd` 取回
- **ptr 方式**：复杂场景存指向自定义结构体的指针，结构体中可包含 fd、缓冲区、状态机等信息。注意内存管理，防止悬空指针。

---

## 2. epoll 相对 select/poll 的优势

| 特性 | select/poll | epoll |
|------|------------|-------|
| 事件通知复杂度 | O(n) — 每次调用需遍历全部 fd | O(1) — 内核直接返回就绪 fd 列表 |
| fd 数量限制 | select: FD_SETSIZE（通常1024）；poll: 无硬限制但性能线性下降 | 无实际限制（受系统资源约束） |
| fd 集合传递 | 每次调用需重新传入全部 fd 集合（用户态→内核态拷贝） | 注册一次即可，无需重复传递 |
| 内核实现 | 每次调用内核遍历所有 fd 检查状态 | 通过回调机制，fd 就绪时主动加入就绪链表 |
| 适用场景 | 连接数少且都很活跃 | 大量连接但活跃连接较少（典型的网络服务器场景） |

### 为什么 epoll 是 O(1)？

关键在于**事件驱动回调**机制：
1. `epoll_ctl(ADD)` 时，内核在对应 fd 的等待队列上注册一个回调函数
2. 当 fd 状态变化（如数据到达），设备驱动触发回调
3. 回调函数将该 fd 对应的 `epoll_event` 加入 **就绪链表**
4. `epoll_wait` 只需检查就绪链表是否为空，不为空则直接拷贝给用户

因此 `epoll_wait` 的时间复杂度只与**就绪事件数量**相关，而非总注册 fd 数量。

---

## 3. 红黑树与就绪链表 — 内核实现原理

### 3.1 红黑树（rbr）— 管理所有注册的 fd

```
epoll 实例（struct eventpoll）
    ├── rbr（红黑树）      —— 存储所有通过 epoll_ctl 注册的 fd
    └── rdllist（就绪链表） —— 存储当前就绪的 fd
```

- `epoll_ctl(ADD)`：在红黑树中插入新节点 → O(log n)
- `epoll_ctl(DEL)`：在红黑树中删除节点 → O(log n)
- `epoll_ctl(MOD)`：在红黑树中查找并修改 → O(log n)

选择红黑树的原因：
- 高效的查找、插入、删除（O(log n)）
- 避免重复添加（树中以 fd 为 key）
- 相比哈希表，内存使用更可预测

### 3.2 就绪链表（rdllist）— 收集就绪事件

- 当被监控的 fd 状态发生变化时，内核通过**回调函数（ep_poll_callback）**将对应的 `epitem` 添加到就绪链表
- `epoll_wait` 时：
  1. 检查就绪链表是否为空
  2. 不为空则将链表中的事件拷贝到用户空间
  3. 对于 LT 模式，如果 fd 仍然就绪，则重新放回就绪链表

### 3.3 为什么是 O(1)？

```
传统 select/poll:
  用户调用 → 内核遍历所有 fd → 检查每个 fd 状态 → 返回
  时间复杂度：O(总fd数)

epoll:
  fd就绪 → 回调自动加入就绪链表（异步）
  用户调用 epoll_wait → 直接取就绪链表 → 返回
  时间复杂度：O(就绪fd数)
```

---

## 4. LT 与 ET 的本质区别

### 4.1 Level Triggered（水平触发，默认模式）

**语义**：只要 fd 处于就绪状态，`epoll_wait` 就会持续通知。

```
时间轴：
  数据到达 → epoll_wait返回(EPOLLIN)
  读取部分数据，缓冲区仍有数据
  再次调用 epoll_wait → 仍然返回(EPOLLIN)  ← 重复通知！
  读取剩余数据，缓冲区为空
  再次调用 epoll_wait → 阻塞等待新数据
```

特点：
- 编程简单，不容易丢失数据
- 与 select/poll 行为一致
- 可以使用阻塞 I/O（但不推荐）
- 可能产生不必要的唤醒（busy notification）

### 4.2 Edge Triggered（边缘触发）

**语义**：只在 fd 状态**发生变化**时通知一次。

```
时间轴：
  数据到达 → epoll_wait返回(EPOLLIN)
  读取部分数据，缓冲区仍有数据
  再次调用 epoll_wait → 不会返回！  ← 只在状态变化时通知
  （缓冲区中剩余数据被"遗忘"，直到有新数据到达触发新的边缘）
```

特点：
- 减少事件通知次数，理论上更高效
- **必须配合非阻塞 I/O**
- 必须一次性处理完所有数据（循环读/写直到 EAGAIN）
- 编程复杂度高，容易出 bug

### 4.3 形象比喻

- **LT（水平触发）**：类似门铃——只要有人站在门口，门铃就一直响
- **ET（边缘触发）**：类似门铃——有人按一下门铃响一次，不开门门铃也不会再响

---

## 5. ET 必须配合非阻塞 I/O

### 5.1 为什么？

ET 模式下，由于事件只通知一次，必须在一次通知中**读取完所有可用数据**。这意味着需要在循环中反复调用 `read()`，直到返回 `EAGAIN`。

如果使用阻塞 I/O：
```c
// 危险！ET + 阻塞I/O
while (1) {
    n = read(fd, buf, sizeof(buf));  // 当缓冲区读空时，阻塞！
    if (n <= 0) break;
    // 处理数据...
}
// 永远不会执行到这里，因为最后一次 read 会阻塞
// 整个事件循环被挂起，所有其他连接无法处理
```

### 5.2 正确做法：非阻塞 I/O

```c
// 设置非阻塞
int flags = fcntl(fd, F_GETFL, 0);
fcntl(fd, F_SETFL, flags | O_NONBLOCK);

// ET 模式下正确的读取循环
while (1) {
    n = read(fd, buf, sizeof(buf));
    if (n == -1) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            break;  // 数据已全部读取完毕，安全退出循环
        }
        perror("read");
        break;
    }
    if (n == 0) {
        // 对端关闭连接
        close(fd);
        break;
    }
    // 处理读取到的 n 字节数据
}
```

---

## 6. ET 下循环读写到 EAGAIN

### 6.1 读取模式

```c
/* ET mode: must drain the entire receive buffer */
ssize_t total = 0;
while (1) {
    ssize_t n = read(fd, buf + total, buf_size - total);
    if (n > 0) {
        total += n;
        if (total >= buf_size) {
            // 缓冲区满，需要扩容或先处理已有数据
            break;
        }
    } else if (n == 0) {
        // 连接关闭
        handle_close(fd);
        return;
    } else { // n == -1
        if (errno == EAGAIN) {
            break;  // 所有数据已读完
        }
        if (errno == EINTR) {
            continue;  // 被信号中断，重试
        }
        perror("read");
        handle_error(fd);
        return;
    }
}
// 处理读到的 total 字节
```

### 6.2 写入模式

```c
/* ET mode: must attempt to send all data */
ssize_t sent = 0;
while (sent < data_len) {
    ssize_t n = write(fd, data + sent, data_len - sent);
    if (n > 0) {
        sent += n;
    } else if (n == -1) {
        if (errno == EAGAIN) {
            // 发送缓冲区满
            // 保存未发送数据，注册 EPOLLOUT 等待可写
            save_pending_data(fd, data + sent, data_len - sent);
            modify_epoll(epfd, fd, EPOLLIN | EPOLLOUT | EPOLLET);
            return;
        }
        if (errno == EINTR) {
            continue;
        }
        perror("write");
        handle_error(fd);
        return;
    }
}
// 全部发送完毕，如果之前注册了 EPOLLOUT，可以取消
```

### 6.3 处理部分读/写（Partial Read/Write）

在高并发场景下，部分读写是常态：
- **部分读**：缓冲区中的数据可能分多次 read 才能读完
- **部分写**：发送缓冲区可能不够，write 只发送了部分数据

处理策略：
1. 维护每连接的收发缓冲区
2. 读到 EAGAIN 后处理已读数据
3. 写不完时注册 EPOLLOUT，下次可写时继续发送
4. 发送完毕后取消 EPOLLOUT 注册，避免不必要的通知

---

## 7. 事件类型详解

### 7.1 EPOLLIN

**触发条件**：
- TCP 连接：对端发送数据，本端接收缓冲区有数据可读
- 监听套接字：有新的连接请求（可以调用 accept）
- 管道/FIFO：写端写入数据
- 对端发送 FIN（read 返回 0，表示连接关闭）

### 7.2 EPOLLOUT

**触发条件**：
- 发送缓冲区有可用空间，可以写入数据
- 连接建立完成（非阻塞 connect 成功后）

**注意**：通常不应该一直监听 EPOLLOUT，因为发送缓冲区大部分时间都是可写的，会导致频繁无意义的唤醒。正确做法是：只在需要发送数据且遇到 EAGAIN 时才注册 EPOLLOUT，发送完毕后立即取消。

### 7.3 EPOLLRDHUP（Linux 2.6.17+）

**触发条件**：
- 对端关闭连接（调用 close 或 shutdown(SHUT_WR)）
- 即检测到对端的半关闭（half-close）

**用途**：
- 比检查 `read() == 0` 更直接的方式检测对端断开
- 避免额外的 read 系统调用
- 使用时需要显式注册：`EPOLLIN | EPOLLRDHUP`

### 7.4 EPOLLHUP

**触发条件**：
- 连接被挂起（hang up）
- 管道的读端关闭后，写端收到 EPOLLHUP
- 不需要显式注册，始终会被报告

**注意**：收到 EPOLLHUP 时，该 fd 可能同时可读（缓冲区中有未读数据），应先读取再关闭。

### 7.5 EPOLLERR

**触发条件**：
- fd 上发生错误
- 不需要显式注册，始终会被报告
- 可通过 `getsockopt(fd, SOL_SOCKET, SO_ERROR, ...)` 获取具体错误码

**处理**：收到 EPOLLERR 后通常应关闭该 fd。同样，关闭前可尝试读取缓冲区中的数据。

### 7.6 事件组合场景

```
正常数据到达：         EPOLLIN
对端正常关闭：         EPOLLIN | EPOLLRDHUP（或仅 EPOLLIN + read返回0）
对端异常关闭（RST）：  EPOLLIN | EPOLLERR | EPOLLHUP
连接被拒绝：           EPOLLERR | EPOLLHUP
```

---

## 8. EPOLLONESHOT

### 8.1 问题场景

在多线程 epoll 服务器中：
```
线程A: epoll_wait 返回 fd=5 可读
线程A: 开始处理 fd=5 的数据
                                    线程B: epoll_wait 也返回 fd=5 可读（新数据到达）
                                    线程B: 也开始处理 fd=5 的数据
                                    ← 两个线程同时操作同一个 fd！数据竞争！
```

### 8.2 EPOLLONESHOT 的作用

**语义**：事件触发一次后，该 fd 自动被禁用（不再报告任何事件），直到使用 `epoll_ctl(MOD)` 重新设置。

```c
// 注册时
struct epoll_event ev;
ev.events = EPOLLIN | EPOLLET | EPOLLONESHOT;
ev.data.fd = client_fd;
epoll_ctl(epfd, EPOLL_CTL_ADD, client_fd, &ev);

// 某个线程处理完事件后，重新激活（re-arm）
ev.events = EPOLLIN | EPOLLET | EPOLLONESHOT;
ev.data.fd = client_fd;
epoll_ctl(epfd, EPOLL_CTL_MOD, client_fd, &ev);
```

### 8.3 工作流程

```
1. fd=5 注册 EPOLLIN | EPOLLONESHOT
2. 数据到达 → epoll_wait 返回 fd=5（仅一个线程获取）
3. fd=5 自动被禁用 → 后续 epoll_wait 不会返回 fd=5
4. 线程处理完毕 → epoll_ctl(MOD) 重新激活 fd=5
5. 新数据到达 → epoll_wait 再次返回 fd=5
```

### 8.4 注意事项

- EPOLLONESHOT 是**一次性的**，每次处理完必须重新设置
- 如果忘记 re-arm，该 fd 将永远沉默（常见 bug）
- 适用于多线程场景；单线程 epoll 不需要 EPOLLONESHOT
- re-arm 使用 `EPOLL_CTL_MOD`，不是 `EPOLL_CTL_ADD`

---

## 总结：epoll 最佳实践

1. **使用 `epoll_create1(EPOLL_CLOEXEC)`** 代替 `epoll_create`
2. **ET 模式必须配合非阻塞 I/O**，循环读/写直到 EAGAIN
3. **EPOLLOUT 按需注册**，避免 busy loop
4. **监听 EPOLLRDHUP** 及时检测对端断开
5. **处理 EPOLLERR 和 EPOLLHUP**，即使没有显式注册
6. **多线程场景使用 EPOLLONESHOT**，防止数据竞争
7. **per-connection 缓冲区**处理部分读/写
8. **EINTR 处理**：被信号中断时重试系统调用
