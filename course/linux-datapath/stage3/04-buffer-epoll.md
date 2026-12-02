# 第四课：套接字缓冲与 epoll

## 原理

阻塞 `read()` / `write()` 在数据或缓冲不满足时睡在 `sk_wq`。一个线程一个连接时这样很直接。连接数上来之后，线程不能跟着涨，于是用一个线程等很多套接字。`epoll` 做的是：兴趣列表加就绪列表。

`epoll_create` 得到一个 `struct eventpoll`。`epoll_ctl(ADD)` 把套接字挂进红黑树 `rbr`，并在套接字的等待队列上登记 `ep_poll_callback`。数据到达或发送缓冲腾出时，协议层唤醒等待队列，回调把该 epitem 放进就绪链表 `rdllist`。`epoll_wait` 只扫这条链表，不扫全部连接。

水平触发（默认）：只要套接字仍然可读/可写，它就会留在或回到就绪链表。边沿触发：只在状态变化时通知一次。ET 下必须把缓冲区读到 `EAGAIN`，否则剩下的数据不会再次叫醒你。`EPOLLEXCLUSIVE` 用来避免多个等待者被同一次事件同时叫醒。

`epoll_wait` 返回的是「曾经就绪」。在你 `read` 之前数据可能被别的线程读走，所以 `EAGAIN` 仍然要处理。监听套接字可读表示全连接队列非空，应该循环 `accept` 直到 `EAGAIN`。

`io_uring` 把「提交读请求」和「收割完成」挪到共享队列，阶段的下一课再拆。epoll 仍然是多数服务的默认模型。它没有减少每次 `read()` 的拷贝，只减少了「为不可读的连接付出的系统调用」。

## 调用链

```text
epoll_ctl
  ep_insert()
    红黑树 rbr 插入
    套接字 wait queue 上注册 ep_poll_callback

协议层收到数据
  sk_data_ready() / sock_def_readable()
    ep_poll_callback()
      链入 rdllist，唤醒 epoll 的 wq

epoll_wait
  ep_poll()
    从 rdllist 取出事件
    水平触发且仍满足条件则重新入队
```

`struct eventpoll` 的锁把就绪链表和红黑树分开保护。回调跑在软中断或进程上下文里，里面只做入队，不做 `read()`。

## 实验

仓库里的 `ch08_epoll` 已经有 LT/ET 回显。在实验机上：

```bash
make -C ch08_epoll
# 对照 src/01 与 src/02 的注释，用两个 nc 连接，一次写多行
# ET 服务若只 read 一次就返回 epoll_wait，第二行会停在缓冲里
```

再用 `ss -tan` 确认连接仍在，而应用没有继续读。这就是 ET 漏读，不是内核把数据丢了。

## 工程拷问

1. 10 万空闲连接，CPU 主要花在 `epoll_wait` 返回 0。问题在红黑树还是在超时时间设得太短？
2. 什么时候继续用 epoll 调接收缓冲和线程数就够，什么时候单机 pps 已经不该再在 `sk_buff` 路径上加连接？给出你切到 XDP 或 DPDK 的一条量化标准，而不是口号。

## 修订
