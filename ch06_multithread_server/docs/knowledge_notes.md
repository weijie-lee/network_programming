# 第六章：多线程并发服务器

## 1. pthread_create/join/detach — 线程生命周期

### 1.1 线程创建：pthread_create

```c
#include <pthread.h>

int pthread_create(pthread_t *thread, const pthread_attr_t *attr,
                   void *(*start_routine)(void *), void *arg);
```

- **thread**：输出参数，成功后存放新线程的线程 ID（`pthread_t` 类型）。
- **attr**：线程属性，传 `NULL` 使用默认属性（可连接、默认栈大小等）。
- **start_routine**：线程入口函数，签名为 `void *func(void *arg)`。
- **arg**：传给入口函数的参数，通常是 `void *` 指针。
- **返回值**：成功返回 0；失败返回错误码（**不设置 errno**，直接返回错误号）。

#### 参数传递技巧

```c
/* 方法一：值传递（适用于整数等小数据） */
/* 将整数强转为 void*，避免传指针导致的生命周期问题 */
pthread_create(&tid, NULL, func, (void *)(intptr_t)i);

/* 方法二：堆分配（适用于复杂数据结构） */
int *arg = malloc(sizeof(int));
*arg = i;
pthread_create(&tid, NULL, func, arg);
/* 线程内部 free(arg) */
```

### 1.2 线程等待：pthread_join

```c
int pthread_join(pthread_t thread, void **retval);
```

- 阻塞调用线程，等待目标线程终止。
- `retval`：如果非 NULL，接收目标线程的返回值（`start_routine` 的返回值或 `pthread_exit` 的参数）。
- 只能对**可连接（joinable）**的线程调用，且每个线程只能被 join 一次。
- 类似于进程中的 `waitpid()`。

### 1.3 线程分离：pthread_detach

```c
int pthread_detach(pthread_t thread);
```

- 将线程标记为**分离状态**，线程终止后资源自动回收，无需 join。
- 已分离的线程不能再被 join。
- 线程也可以在入口函数开头自行分离：`pthread_detach(pthread_self());`

### 1.4 线程终止方式

| 方式 | 说明 |
|------|------|
| `return` 从入口函数返回 | 最常见，返回值可被 `pthread_join` 获取 |
| `pthread_exit(void *retval)` | 显式终止，类似 `exit()` 但只终止当前线程 |
| 被其他线程 `pthread_cancel()` | 取消请求，需要线程到达取消点 |
| 进程 `exit()` 或主线程返回 | 所有线程随之终止 |

### 1.5 线程 ID

```c
pthread_t pthread_self(void);  /* 获取当前线程ID */
int pthread_equal(pthread_t t1, pthread_t t2);  /* 比较线程ID */
```

- `pthread_t` 在 Linux 下通常是 `unsigned long`，但 POSIX 标准不保证其类型。
- 必须用 `pthread_equal()` 比较，不要直接用 `==`。

### 1.6 线程属性

```c
pthread_attr_t attr;
pthread_attr_init(&attr);
pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);  /* 创建即分离 */
pthread_attr_setstacksize(&attr, 1024 * 1024);  /* 设置栈大小 */
pthread_create(&tid, &attr, func, arg);
pthread_attr_destroy(&attr);
```

---

## 2. 线程与进程内存共享差异

### 2.1 共享与私有

| 内存区域 | 进程间 | 线程间 |
|----------|--------|--------|
| 代码段（.text） | 独立（COW） | **共享** |
| 全局/静态变量（.data/.bss） | 独立 | **共享** |
| 堆（heap） | 独立 | **共享** |
| 栈（stack） | 独立 | **私有**（每个线程独立栈） |
| 文件描述符表 | 独立（fork后共享但各自拷贝） | **共享** |
| 信号处理 | 独立 | **共享**（信号掩码线程私有） |
| errno | 独立 | **私有**（线程局部存储） |

### 2.2 关键含义

- **共享堆和全局变量**意味着线程间通信非常方便——直接读写同一块内存即可。
- 但也带来**数据竞争**问题：多个线程同时读写同一变量可能导致未定义行为。
- **私有栈**意味着局部变量天然是线程安全的。
- **共享文件描述符**：一个线程 close(fd) 会影响所有线程。

### 2.3 为什么选择多线程而非多进程？

| 维度 | 多进程 | 多线程 |
|------|--------|--------|
| 创建开销 | 大（复制页表等） | 小（共享地址空间） |
| 通信方式 | 管道/共享内存/消息队列 | 直接访问共享变量 |
| 健壮性 | 高（一个进程崩溃不影响其他） | 低（一个线程崩溃整个进程崩溃） |
| 调试难度 | 中 | 高（竞态条件难以复现） |

---

## 3. 线程安全与数据竞争

### 3.1 数据竞争（Data Race）

当两个或多个线程**同时访问**同一内存位置，且**至少一个是写操作**，并且**没有同步机制**保护时，就发生了数据竞争。

```c
/* 经典的数据竞争示例 */
int counter = 0;  /* 全局变量 */

void *increment(void *arg) {
    for (int i = 0; i < 1000000; i++) {
        counter++;  /* 非原子操作！ */
        /* 实际分解为：
         * 1. 读取 counter 到寄存器
         * 2. 寄存器 +1
         * 3. 写回 counter
         * 线程可能在任意步骤间被切换 */
    }
    return NULL;
}
```

### 3.2 临界区（Critical Section）

访问共享资源的代码片段称为临界区。解决数据竞争的核心原则：**同一时刻只有一个线程执行临界区代码**。

### 3.3 常见线程安全问题

1. **读-改-写（Read-Modify-Write）**：如 `counter++`
2. **检查-操作（Check-Then-Act）**：先检查条件再操作，条件可能在检查后改变
3. **不变量破坏**：链表插入时，中间状态被其他线程观察到

---

## 4. pthread_mutex — 互斥锁

### 4.1 基本 API

```c
#include <pthread.h>

/* 静态初始化 */
pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;

/* 动态初始化与销毁 */
int pthread_mutex_init(pthread_mutex_t *mutex, const pthread_mutexattr_t *attr);
int pthread_mutex_destroy(pthread_mutex_t *mutex);

/* 加锁 / 解锁 */
int pthread_mutex_lock(pthread_mutex_t *mutex);    /* 阻塞加锁 */
int pthread_mutex_trylock(pthread_mutex_t *mutex);  /* 非阻塞尝试加锁 */
int pthread_mutex_unlock(pthread_mutex_t *mutex);
```

### 4.2 使用模式

```c
pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;

void *safe_increment(void *arg) {
    for (int i = 0; i < 1000000; i++) {
        pthread_mutex_lock(&mutex);    /* 进入临界区 */
        counter++;                      /* 安全操作 */
        pthread_mutex_unlock(&mutex);  /* 离开临界区 */
    }
    return NULL;
}
```

### 4.3 死锁预防

死锁产生的四个必要条件：互斥、持有并等待、不可抢占、循环等待。

预防策略：
- **固定加锁顺序**：所有线程按同一顺序获取多个锁
- **尝试加锁**：使用 `pthread_mutex_trylock()`，失败则释放已持有的锁
- **避免嵌套锁**：尽量减少同时持有多个锁

### 4.4 锁的粒度

- **粗粒度锁**：一个大锁保护所有共享数据，简单但并发度低
- **细粒度锁**：每个数据结构一把锁，并发度高但复杂度高
- 实践中需要权衡：先用粗粒度锁，profile 后再细化

---

## 5. pthread_cond — 条件变量

### 5.1 为什么需要条件变量？

互斥锁解决"互斥访问"，但不解决"等待某个条件成立"。如果用轮询（busy-waiting）检查条件，浪费 CPU：

```c
/* 错误做法：忙等 */
while (1) {
    pthread_mutex_lock(&mutex);
    if (condition_met) {
        /* 操作 */
        pthread_mutex_unlock(&mutex);
        break;
    }
    pthread_mutex_unlock(&mutex);
    /* 持续循环浪费 CPU */
}
```

条件变量允许线程**高效等待**某个条件成立。

### 5.2 基本 API

```c
/* 静态初始化 */
pthread_cond_t cond = PTHREAD_COND_INITIALIZER;

/* 动态初始化与销毁 */
int pthread_cond_init(pthread_cond_t *cond, const pthread_condattr_t *attr);
int pthread_cond_destroy(pthread_cond_t *cond);

/* 等待（必须已持有 mutex） */
int pthread_cond_wait(pthread_cond_t *cond, pthread_mutex_t *mutex);

/* 通知 */
int pthread_cond_signal(pthread_cond_t *cond);     /* 唤醒至少一个等待线程 */
int pthread_cond_broadcast(pthread_cond_t *cond);  /* 唤醒所有等待线程 */
```

### 5.3 pthread_cond_wait 的三步原子操作

`pthread_cond_wait(&cond, &mutex)` 原子地执行：
1. **释放** mutex
2. **阻塞**当前线程，等待 cond 被通知
3. 被唤醒后，**重新获取** mutex

这三步是原子的，不会出现"释放锁后、阻塞前"被其他线程插入的情况。

### 5.4 虚假唤醒与 while 循环模式

```c
/* 正确模式：while 循环检查条件 */
pthread_mutex_lock(&mutex);
while (!condition_met) {  /* 必须用 while，不能用 if */
    pthread_cond_wait(&cond, &mutex);
}
/* 条件确实满足，执行操作 */
pthread_mutex_unlock(&mutex);
```

为什么用 `while` 而不是 `if`？
1. **虚假唤醒（Spurious Wakeup）**：POSIX 允许 `pthread_cond_wait` 在没有收到 signal/broadcast 的情况下返回。
2. **多个等待者竞争**：`broadcast` 唤醒所有线程，但只有一个能获取资源。
3. **条件可能在唤醒后再次不满足**：被唤醒到获取锁之间，其他线程可能改变了条件。

### 5.5 生产者-消费者模式

```c
#define BUFFER_SIZE 10

int buffer[BUFFER_SIZE];
int count = 0;
pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t not_full = PTHREAD_COND_INITIALIZER;
pthread_cond_t not_empty = PTHREAD_COND_INITIALIZER;

void producer(int item) {
    pthread_mutex_lock(&mutex);
    while (count == BUFFER_SIZE) {
        pthread_cond_wait(&not_full, &mutex);  /* 缓冲区满，等待 */
    }
    buffer[count++] = item;
    pthread_cond_signal(&not_empty);  /* 通知消费者 */
    pthread_mutex_unlock(&mutex);
}

int consumer(void) {
    pthread_mutex_lock(&mutex);
    while (count == 0) {
        pthread_cond_wait(&not_empty, &mutex);  /* 缓冲区空，等待 */
    }
    int item = buffer[--count];
    pthread_cond_signal(&not_full);  /* 通知生产者 */
    pthread_mutex_unlock(&mutex);
    return item;
}
```

---

## 6. 可重入函数

### 6.1 什么是可重入函数？

一个函数如果可以被**多个线程同时安全调用**，或在**信号处理函数中安全调用**，就是可重入的。

可重入函数的特征：
- 不使用全局或静态变量（或对其进行互斥保护）
- 不调用不可重入的函数
- 不使用 `malloc`/`free`（这些函数内部有全局状态）
- 不修改自身代码

### 6.2 常见不可重入函数及 _r 替代版本

| 不可重入 | 可重入替代 | 原因 |
|----------|------------|------|
| `strtok()` | `strtok_r()` | 使用内部静态指针 |
| `gethostbyname()` | `gethostbyname_r()` | 返回静态缓冲区 |
| `ctime()` | `ctime_r()` | 返回静态缓冲区 |
| `localtime()` | `localtime_r()` | 返回静态结构体指针 |
| `rand()` | `rand_r()` | 内部静态状态 |
| `readdir()` | `readdir_r()`（已废弃） | 返回静态缓冲区 |
| `inet_ntoa()` | `inet_ntop()` | 返回静态缓冲区 |

### 6.3 线程局部存储（Thread-Local Storage）

```c
/* 方法一：__thread 关键字（GCC 扩展 / C11 _Thread_local） */
__thread int tls_var = 0;  /* 每个线程有独立副本 */

/* 方法二：POSIX pthread_key API */
pthread_key_t key;
pthread_key_create(&key, free);  /* 创建 key，指定析构函数 */
pthread_setspecific(key, value);  /* 设置当前线程的值 */
void *val = pthread_getspecific(key);  /* 获取当前线程的值 */
pthread_key_delete(key);  /* 删除 key */

/* 方法三：C11 标准 */
_Thread_local int tls_var = 0;
```

---

## 7. 线程池思想与实现

### 7.1 为什么需要线程池？

**问题**：每来一个连接就创建一个线程（thread-per-connection）的缺点：
1. 线程创建/销毁有开销（用户态到内核态切换、分配栈空间）
2. 大量线程导致调度开销增大
3. 每个线程默认栈 8MB，1000 个线程就需要 8GB 内存
4. 无法控制并发数量

**解决方案**：预先创建固定数量的工作线程，通过任务队列分发工作。

### 7.2 线程池架构

```
                    ┌──────────────┐
                    │  Task Queue  │
 Submit Task ──────>│  [T1][T2][T3]│
                    └──────┬───────┘
                           │
              ┌────────────┼────────────┐
              ▼            ▼            ▼
        ┌──────────┐ ┌──────────┐ ┌──────────┐
        │ Worker 1 │ │ Worker 2 │ │ Worker 3 │
        │ (thread) │ │ (thread) │ │ (thread) │
        └──────────┘ └──────────┘ └──────────┘
```

### 7.3 核心数据结构

```c
/* 任务 */
typedef struct {
    void (*function)(void *arg);  /* 任务函数 */
    void *arg;                     /* 参数 */
} task_t;

/* 线程池 */
typedef struct {
    pthread_t *threads;      /* 工作线程数组 */
    task_t *queue;           /* 任务队列（环形缓冲区） */
    int queue_capacity;      /* 队列容量 */
    int queue_size;          /* 当前队列中的任务数 */
    int head;                /* 队列头（取任务） */
    int tail;                /* 队列尾（放任务） */
    pthread_mutex_t mutex;   /* 互斥锁 */
    pthread_cond_t not_empty;/* 队列非空条件 */
    pthread_cond_t not_full; /* 队列未满条件 */
    int shutdown;            /* 关闭标志 */
    int thread_count;        /* 线程数量 */
} thread_pool_t;
```

### 7.4 工作线程逻辑

```c
void *worker(void *arg) {
    thread_pool_t *pool = (thread_pool_t *)arg;
    while (1) {
        pthread_mutex_lock(&pool->mutex);
        
        /* 等待任务或关闭信号 */
        while (pool->queue_size == 0 && !pool->shutdown) {
            pthread_cond_wait(&pool->not_empty, &pool->mutex);
        }
        
        if (pool->shutdown && pool->queue_size == 0) {
            pthread_mutex_unlock(&pool->mutex);
            pthread_exit(NULL);
        }
        
        /* 从队列取出任务 */
        task_t task = pool->queue[pool->head];
        pool->head = (pool->head + 1) % pool->queue_capacity;
        pool->queue_size--;
        
        pthread_cond_signal(&pool->not_full);
        pthread_mutex_unlock(&pool->mutex);
        
        /* 执行任务（不持有锁） */
        task.function(task.arg);
    }
}
```

### 7.5 提交任务逻辑

```c
int thread_pool_submit(thread_pool_t *pool, void (*function)(void *), void *arg) {
    pthread_mutex_lock(&pool->mutex);
    
    /* 队列满则等待 */
    while (pool->queue_size == pool->queue_capacity && !pool->shutdown) {
        pthread_cond_wait(&pool->not_full, &pool->mutex);
    }
    
    if (pool->shutdown) {
        pthread_mutex_unlock(&pool->mutex);
        return -1;
    }
    
    /* 添加任务 */
    pool->queue[pool->tail].function = function;
    pool->queue[pool->tail].arg = arg;
    pool->tail = (pool->tail + 1) % pool->queue_capacity;
    pool->queue_size++;
    
    pthread_cond_signal(&pool->not_empty);
    pthread_mutex_unlock(&pool->mutex);
    return 0;
}
```

### 7.6 优雅关闭

```c
void thread_pool_destroy(thread_pool_t *pool) {
    pthread_mutex_lock(&pool->mutex);
    pool->shutdown = 1;
    pthread_cond_broadcast(&pool->not_empty);  /* 唤醒所有等待的工作线程 */
    pthread_cond_broadcast(&pool->not_full);   /* 唤醒提交任务时等待的线程 */
    pthread_mutex_unlock(&pool->mutex);
    
    for (int i = 0; i < pool->thread_count; i++) {
        pthread_join(pool->threads[i], NULL);
    }
    
    /* 释放资源 */
    free(pool->threads);
    free(pool->queue);
    pthread_mutex_destroy(&pool->mutex);
    pthread_cond_destroy(&pool->not_empty);
    pthread_cond_destroy(&pool->not_full);
    free(pool);
}
```

---

## 8. 多线程下的 errno

### 8.1 传统 errno 的问题

在单线程程序中，`errno` 是一个全局变量。但在多线程环境下，如果两个线程同时调用系统函数失败，它们会互相覆盖对方的 `errno`。

### 8.2 线程安全的 errno

POSIX 要求 `errno` 是**线程局部的**。在现代 Linux/glibc 中，`errno` 实际上是一个宏，展开为线程局部存储：

```c
/* glibc 内部实现 */
#define errno (*__errno_location())
/* __errno_location() 返回当前线程的 errno 存储地址 */
```

因此每个线程有自己的 `errno` 副本，不存在竞争。

### 8.3 __thread 关键字

GCC 提供 `__thread` 存储类说明符，用于声明线程局部变量：

```c
__thread int my_errno = 0;
```

- 每个线程有独立的 `my_errno` 副本
- 初始值在线程创建时设定
- 性能接近普通全局变量（通过 TLS 段实现）
- C11 标准化为 `_Thread_local`，GCC/Clang 也支持 `thread_local`（需 `<threads.h>`）

### 8.4 pthread 函数不使用 errno

值得注意的是，POSIX 线程函数（`pthread_*`）**不设置 errno**，而是直接返回错误码：

```c
int ret = pthread_create(&tid, NULL, func, NULL);
if (ret != 0) {
    fprintf(stderr, "pthread_create: %s\n", strerror(ret));
    /* 不要用 perror()，因为 errno 未被设置 */
}
```

---

## 总结：多线程服务器设计要点

1. **使用线程池**而非每连接一线程，控制资源消耗
2. **最小化临界区**：持锁时间越短越好，不要在锁内做 I/O
3. **使用 RAII 风格**（在 C 中用 cleanup handler 或 goto cleanup）确保锁被释放
4. **优先使用可重入函数**（`_r` 版本）
5. **注意线程取消安全**：使用 `pthread_cleanup_push/pop` 保护资源
6. **合理选择锁粒度**：从粗到细，profile 指导优化
7. **条件变量必须配合 while 循环**使用
8. **优雅关闭**：设置标志位 + broadcast，join 所有线程
