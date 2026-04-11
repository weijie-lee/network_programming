# 第五章：多进程并发服务器

## 1. fork()本质与父子进程

### 1.1 fork()系统调用

`fork()` 是 Unix/Linux 中创建新进程的唯一方式（除了系统启动时的特殊情况）。调用一次，返回两次。

```c
#include <unistd.h>
pid_t fork(void);
```

### 1.2 返回值

| 返回值 | 含义 |
|--------|------|
| `> 0`  | 在**父进程**中返回，值为子进程的 PID |
| `== 0` | 在**子进程**中返回 |
| `< 0`  | fork 失败（进程数达上限、内存不足等） |

```c
pid_t pid = fork();
if (pid < 0) {
    perror("fork");         // 出错
} else if (pid == 0) {
    // 子进程代码
} else {
    // 父进程代码，pid 是子进程的 PID
}
```

### 1.3 Copy-on-Write (写时复制)

fork() 并**不会**立即复制父进程的整个地址空间。现代操作系统使用 **COW (Copy-on-Write)** 机制：

- fork() 后，父子进程共享相同的物理内存页面
- 内核将这些页面标记为**只读**
- 当任一进程尝试**写入**某个页面时，内核才会复制该页面
- 这大大减少了 fork() 的开销，特别是在子进程很快调用 `exec()` 的场景

```
fork() 之前:
  父进程: [代码段] [数据段] [堆] [栈]

fork() 之后 (COW):
  父进程: [代码段] [数据段(共享)] [堆(共享)] [栈(共享)]
  子进程: [代码段] [数据段(共享)] [堆(共享)] [栈(共享)]
                    ↑ 页面标记为只读

写入后:
  父进程: [代码段] [数据段(独立)] [堆(共享)] [栈(共享)]
  子进程: [代码段] [数据段(独立)] [堆(共享)] [栈(共享)]
                    ↑ 只有被修改的页面被复制
```

### 1.4 父子进程的内存空间

- 子进程获得父进程**数据段、堆、栈**的副本（逻辑上独立，物理上 COW）
- **代码段**通常共享（只读）
- 子进程中修改变量**不会**影响父进程，反之亦然
- 文件描述符表被复制，但底层的文件表项（file table entry）是共享的

### 1.5 相关 PID 函数

```c
#include <unistd.h>
pid_t getpid(void);   // 获取当前进程的 PID
pid_t getppid(void);  // 获取父进程的 PID
```

---

## 2. wait/waitpid — 回收子进程

### 2.1 wait()

```c
#include <sys/wait.h>
pid_t wait(int *status);
```

- **阻塞**等待任意一个子进程结束
- 返回终止子进程的 PID
- `status` 中保存子进程退出状态
- 如果没有子进程，返回 -1 并设置 `errno = ECHILD`

### 2.2 waitpid()

```c
pid_t waitpid(pid_t pid, int *status, int options);
```

更灵活的版本：

| `pid` 参数 | 含义 |
|------------|------|
| `> 0`     | 等待指定 PID 的子进程 |
| `== -1`   | 等待任意子进程（等同于 wait） |
| `== 0`    | 等待同一进程组中的任意子进程 |
| `< -1`    | 等待进程组 ID 为 `|pid|` 的任意子进程 |

| `options` | 含义 |
|-----------|------|
| `0`       | 阻塞等待 |
| `WNOHANG` | 非阻塞，如果没有子进程退出则立即返回 0 |

### 2.3 状态宏

```c
int status;
waitpid(pid, &status, 0);

if (WIFEXITED(status)) {
    // 子进程正常退出
    int exit_code = WEXITSTATUS(status);  // 获取退出码 (0~255)
}

if (WIFSIGNALED(status)) {
    // 子进程被信号终止
    int sig = WTERMSIG(status);  // 获取终止信号编号
}

if (WIFSTOPPED(status)) {
    // 子进程被暂停 (需要 WUNTRACED 选项)
    int sig = WSTOPSIG(status);
}
```

### 2.4 回收多个子进程的惯用写法

```c
// 非阻塞回收所有已退出的子进程
while (waitpid(-1, NULL, WNOHANG) > 0)
    ;
```

---

## 3. 僵尸进程与孤儿进程

### 3.1 僵尸进程 (Zombie Process)

**定义**：子进程已终止，但父进程尚未调用 `wait()/waitpid()` 来回收它。

```
子进程退出
    ↓
内核释放子进程的大部分资源（内存、打开的文件等）
    ↓
但保留：PID、退出状态、资源使用统计信息
    ↓
这些信息保存在进程表（process table）中
    ↓
状态标记为 Z (zombie) — "defunct"
    ↓
等待父进程调用 wait() 来获取这些信息
```

**为什么僵尸进程有害**：

1. **占用 PID**：系统 PID 数量有限（通常 32768 或 65536），大量僵尸进程会耗尽 PID
2. **占用进程表项**：内核为每个僵尸进程维护一个 `task_struct`
3. **无法用 kill 清除**：僵尸进程已经"死了"，`kill -9` 对它无效
4. **唯一清除方法**：父进程调用 `wait()`，或者终止父进程让 init 接管回收

在 `ps` 中的表现：
```
USER  PID  STAT COMMAND
root  1234  Z+  [my_program] <defunct>
```

### 3.2 孤儿进程 (Orphan Process)

**定义**：父进程先于子进程终止，子进程变成孤儿。

**处理机制**：
- 内核将孤儿进程的父进程重新设置为 **init 进程**（PID=1）或 **subreaper 进程**
- init 进程会周期性调用 `wait()` 回收孤儿子进程
- 因此，孤儿进程**不会**变成僵尸进程（最终会被 init 回收）

```
父进程退出
    ↓
子进程变为孤儿
    ↓
内核将子进程的 ppid 设为 1 (init)
    ↓
子进程继续运行
    ↓
子进程退出时，init 自动回收
```

### 3.3 对比

| 特性 | 僵尸进程 | 孤儿进程 |
|------|---------|---------|
| 谁先退出 | 子进程先退出 | 父进程先退出 |
| 子进程状态 | 已终止，等待回收 | 仍在运行 |
| 是否有害 | **是**，占用资源 | 否，init 会接管 |
| 解决方法 | 父进程调用 wait() | 自动被 init 收养 |

---

## 4. SIGCHLD 信号处理

### 4.1 SIGCHLD 信号

- 当子进程终止、被停止或从停止状态恢复时，内核向父进程发送 `SIGCHLD` 信号
- 默认行为：**忽略** (SIG_DFL 对 SIGCHLD 的默认处理是忽略)
- 可以注册信号处理函数来**异步**回收子进程，避免阻塞在 `wait()` 上

### 4.2 使用 sigaction 安装信号处理函数

```c
#include <signal.h>

void sigchld_handler(int sig) {
    (void)sig;
    int saved_errno = errno;  // 保存 errno，信号处理函数中可能被修改
    
    // 用循环+WNOHANG回收所有已退出的子进程
    while (waitpid(-1, NULL, WNOHANG) > 0)
        ;
    
    errno = saved_errno;  // 恢复 errno
}

// 安装处理函数
struct sigaction sa;
memset(&sa, 0, sizeof(sa));
sa.sa_handler = sigchld_handler;
sigemptyset(&sa.sa_mask);
sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;
sigaction(SIGCHLD, &sa, NULL);
```

### 4.3 关键标志位

| 标志 | 含义 |
|------|------|
| `SA_RESTART` | 被信号中断的系统调用自动重启，避免处理 `EINTR` |
| `SA_NOCLDSTOP` | 只在子进程**终止**时发送 SIGCHLD，子进程**停止**时不发送 |

### 4.4 为什么要用循环回收

```c
// 错误写法：只回收一个子进程
void bad_handler(int sig) {
    wait(NULL);  // 如果同时有多个子进程退出，只回收了一个！
}

// 正确写法：循环回收所有已退出的子进程
void good_handler(int sig) {
    while (waitpid(-1, NULL, WNOHANG) > 0)
        ;
}
```

**原因**：Unix 信号不排队。如果多个子进程几乎同时退出，可能只收到一个 SIGCHLD 信号。因此必须在处理函数中用循环来回收**所有**已退出的子进程。

### 4.5 EINTR 处理

如果没有设置 `SA_RESTART`，慢速系统调用（如 `accept()`）被信号中断时返回 -1 并设置 `errno = EINTR`：

```c
// 手动处理 EINTR
int connfd;
while ((connfd = accept(listenfd, NULL, NULL)) < 0) {
    if (errno == EINTR)
        continue;  // 被信号中断，重试
    perror("accept");
    break;
}
```

---

## 5. 进程间文件描述符继承

### 5.1 fd 表的复制

fork() 时，子进程获得父进程文件描述符表的**完整副本**：

```
fork() 之前:
  父进程 fd 表:
    fd 0 → stdin
    fd 1 → stdout
    fd 2 → stderr
    fd 3 → listenfd (监听套接字)
    fd 4 → connfd   (连接套接字)

fork() 之后:
  父进程 fd 表:                  子进程 fd 表:
    fd 0 → stdin                   fd 0 → stdin
    fd 1 → stdout                  fd 1 → stdout
    fd 2 → stderr                  fd 2 → stderr
    fd 3 → listenfd ──┐            fd 3 → listenfd ──┐
    fd 4 → connfd  ──┐│           fd 4 → connfd  ──┐│
                      ││                             ││
                      ↓↓                             ↓↓
              内核中的文件表项 (引用计数)
              listenfd: refcount = 2
              connfd:   refcount = 2
```

### 5.2 引用计数

- 内核为每个打开的文件/套接字维护一个**引用计数**
- fork() 后引用计数加 1
- `close()` 使引用计数减 1
- 只有引用计数降为 0 时，内核才真正关闭文件/套接字（对于 TCP 套接字，发送 FIN）

### 5.3 为什么父进程必须关闭 connfd

```c
pid_t pid = fork();
if (pid == 0) {
    // 子进程：处理客户端
    close(listenfd);  // 子进程不需要监听套接字
    handle_client(connfd);
    close(connfd);
    exit(0);
} else {
    // 父进程：继续监听
    close(connfd);    // 父进程必须关闭 connfd！
}
```

**如果父进程不关闭 connfd**：
1. connfd 的引用计数始终 >= 1
2. 即使子进程关闭了 connfd 并退出，内核也不会发送 FIN
3. 客户端永远不会收到连接关闭通知
4. 造成**文件描述符泄漏**，最终耗尽 fd 资源

### 5.4 close() vs shutdown()

| 函数 | 行为 |
|------|------|
| `close(fd)` | 引用计数减 1，计数为 0 时关闭 |
| `shutdown(fd, how)` | 立即关闭读/写/读写方向，不管引用计数 |

```c
shutdown(connfd, SHUT_WR);   // 关闭写方向（发送 FIN）
shutdown(connfd, SHUT_RD);   // 关闭读方向
shutdown(connfd, SHUT_RDWR); // 关闭读写方向
```

---

## 6. 多进程服务器资源开销

### 6.1 上下文切换成本

每次进程切换，CPU 需要：

1. **保存当前进程状态**：寄存器、程序计数器、栈指针
2. **刷新 TLB**（Translation Lookaside Buffer）：进程有独立的地址空间
3. **加载新进程状态**
4. **Cache 污染**：新进程的数据不在 CPU cache 中

典型开销：**几微秒到几十微秒**（与线程切换相比，线程切换通常快一个数量级）

### 6.2 内存开销

每个进程需要：
- **独立的页表**
- **内核栈**（通常 8KB）
- **task_struct** 结构体
- **用户空间栈**（默认 8MB，但通过 COW 和按需分配，实际占用较少）
- 各种内核数据结构

### 6.3 进程数量限制

```bash
# 查看系统最大进程数
cat /proc/sys/kernel/pid_max        # 通常 32768 或 4194304

# 查看用户最大进程数
ulimit -u

# 查看当前进程数
ps aux | wc -l
```

### 6.4 多进程 vs 多线程 vs IO多路复用

| 特性 | 多进程 | 多线程 | IO多路复用 |
|------|--------|--------|-----------|
| 内存开销 | 高 | 中 | 低 |
| 上下文切换 | 慢（TLB刷新） | 较快 | 无 |
| 编程复杂度 | 低（隔离性好） | 高（共享内存同步） | 高（状态机） |
| 稳定性 | 高（进程隔离） | 低（一个线程崩溃影响所有） | 中 |
| 并发数 | 低（数百） | 中（数千） | 高（数万） |
| 适用场景 | CPU密集、需要隔离 | IO密集、共享数据多 | 高并发连接 |

### 6.5 预fork (Prefork) 模型

为了减少 fork() 的运行时开销，可以预先创建一组子进程：

```c
// 伪代码
for (int i = 0; i < NUM_WORKERS; i++) {
    if (fork() == 0) {
        // 子进程：循环 accept() 和处理
        while (1) {
            connfd = accept(listenfd, ...);
            handle_client(connfd);
            close(connfd);
        }
    }
}
// 父进程等待
```

代表项目：**Apache HTTP Server (prefork MPM)**

---

## 7. exec 家族函数

### 7.1 概述

exec 系列函数用新程序**替换**当前进程的代码和数据。fork + exec 是 Unix 创建新程序的标准模式。

```c
#include <unistd.h>

// l = list (参数逐个列出)
int execl(const char *path, const char *arg, ... /* (char *)NULL */);

// v = vector (参数用数组)
int execv(const char *path, char *const argv[]);

// p = PATH (在 PATH 中搜索程序)
int execlp(const char *file, const char *arg, ... /* (char *)NULL */);
int execvp(const char *file, char *const argv[]);

// e = environment (指定环境变量)
int execle(const char *path, const char *arg, ... /* (char *)NULL, char *const envp[] */);
int execve(const char *path, char *const argv[], char *const envp[]);
```

### 7.2 命名规则

| 后缀 | 含义 | 示例 |
|------|------|------|
| `l` | 参数以列表形式传递 | `execl("/bin/ls", "ls", "-l", NULL)` |
| `v` | 参数以数组形式传递 | `execv("/bin/ls", argv)` |
| `p` | 在 PATH 中搜索可执行文件 | `execlp("ls", "ls", "-l", NULL)` |
| `e` | 传递自定义环境变量 | `execle("/bin/ls", "ls", NULL, envp)` |

### 7.3 exec 的关键特性

1. **成功时不返回**：exec 成功后，原来的代码不再执行
2. **只在失败时返回 -1**
3. **PID 不变**：exec 后进程的 PID 保持不变
4. **打开的文件描述符保留**（除非设置了 `FD_CLOEXEC`）
5. **信号处理函数被重置为默认**（因为原来的处理函数代码已被替换）

### 7.4 使用场景

```c
pid_t pid = fork();
if (pid == 0) {
    // 子进程：替换为新程序
    execl("/usr/bin/python3", "python3", "script.py", NULL);
    // 如果 execl 返回了，说明出错
    perror("execl");
    exit(1);
}
```

### 7.5 exec 与 fork 的典型组合

```
父进程 ──fork()──→ 子进程（父进程代码的副本）
                        │
                    exec("新程序")
                        │
                        ↓
                   子进程（运行新程序）
```

### 7.6 FD_CLOEXEC

```c
// 设置文件描述符在 exec 后自动关闭
int flags = fcntl(fd, F_GETFD);
fcntl(fd, F_SETFD, flags | FD_CLOEXEC);

// 或者在创建时直接设置 (Linux)
int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
int fd = accept4(listenfd, addr, addrlen, SOCK_CLOEXEC);
```

---

## 总结

多进程并发服务器的核心流程：

```
1. socket() → bind() → listen()
2. 安装 SIGCHLD 处理函数
3. 循环:
   a. accept() 新连接（处理 EINTR）
   b. fork() 创建子进程
   c. 子进程: close(listenfd), 处理客户端, exit()
   d. 父进程: close(connfd), 继续循环
4. SIGCHLD 处理函数: waitpid() 循环回收所有僵尸子进程
```

**优点**：编程简单、进程隔离性好、一个子进程崩溃不影响其他  
**缺点**：资源开销大、并发数有限、进程间通信复杂
