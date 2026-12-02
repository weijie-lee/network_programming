# 第五课：sendfile、MSG_ZEROCOPY 与 io_uring

## 原理

普通 `send()` 把用户页拷进 skb 的线性区或分片，再在驱动里 DMA 到网卡。大文件多了一次从页缓存到 skb 的拷贝。`sendfile()` / `splice()` 让 skb 直接挂页缓存的页，DMA 从那一页取数据。`MSG_ZEROCOPY` 走类似的页挂接，但完成是异步的：数据发出后，内核通过错误队列把通知送回来，应用才能复用那块缓冲。通知没到就改缓冲，网上出去的就是脏数据。

这两条路径都还经过 TCP、qdisc 和驱动。它们省的是 CPU 拷贝，不省握手、拥塞控制和 `sk_buff` 元数据。小 RPC 用零拷贝常常更慢，因为页钉住和完成通知比拷贝 200 字节更贵。

`io_uring` 用一块用户和内核共享的提交队列 SQ、完成队列 CQ。`io_uring_enter` 可以一次提交多个 `send` / `recv`，完成后再收割。固定缓冲和注册文件能进一步少做映射。网络仍调用协议的 `sendmsg` / `recvmsg`，除非和零拷贝发送组合。它不是内核旁路。

DPDK 和 AF_XDP 才把报文从驱动队列直接交到用户态，不经过 `tcp_sendmsg()`。那时可靠传输要自己做，或者只跑 UDP。

## 调用链

```text
sendfile()
  do_sendfile()
    splice 页缓存页到套接字
      tcp_sendpage() / skb_append 页碎片
        页的引用计数代替 memcpy

send(MSG_ZEROCOPY)
  skb 挂用户页
  发送完成 -> 错误队列 MSG_ERRQUEUE
  应用 recvmsg(MSG_ERRQUEUE) 后才能复用缓冲

io_uring_enter()
  io_issue_sqe()
    io_send() / io_recv() -> proto->sendmsg/recvmsg
```

`sock_diag` 和 `ss` 仍能看到这些连接，因为套接字还在。看不到套接字，才说明流量没有走内核 TCP。

## 实验

```bash
man sendfile | col -bx | head -40
# 对比：
#   一个 100MB 文件用 read+send 与 sendfile 各传一次到本机丢弃端口
#   用 /usr/bin/time -v 看自愿上下文切换和墙上时间
python3 - << 'PY'
import os, socket, time
# 仅说明 MSG_ZEROCOPY 需要内核支持；失败则记录 errno
s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
try:
    s.setsockopt(socket.SOL_SOCKET, 60, 1)  # SO_ZEROCOPY == 60 on Linux
    print("SO_ZEROCOPY set")
except OSError as e:
    print("SO_ZEROCOPY", e)
PY
```

把两种传输的时间和 `nstat TcpExtTCPOrigDataSent` 记下来。次数应接近，CPU 时间才是零拷贝要比较的量。

## 工程拷问

1. 平均请求 500 字节。有人提议全部改成 `MSG_ZEROCOPY`。你用哪一个成本说明这可能变慢？
2. 服务已经用 `io_uring` 收 TCP，CPU 仍有 40% 在软中断。再换 io_uring 标志能去掉软中断吗？哪一条路径才不再分配 `sk_buff`？

## 修订
