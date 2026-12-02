# 第四课：发包路径与排队规则

## 原理

发送不是 `send()` 里直接写网卡寄存器。传输层把数据放进 skb，IP 层填头并做路由，二层层填 MAC，然后 skb 进入出口设备的排队规则（qdisc）。qdisc 决定何时、以什么顺序调用驱动的 `ndo_start_xmit()`。

默认 qdisc 在多数发行版上是 `fq_codel`（较老的系统可能是 `pfifo_fast`）。`pfifo_fast` 是三个优先带的 FIFO。`fq_codel` 按流排队，并在队列变长时丢队头附近的包，用来压低缓冲膨胀。`noqueue` 表示设备不排队，虚拟设备上常见。

线上看不到 qdisc 本身。能看到的是帧间距和丢包：队列堆积时，对端的包到达间隔变大；溢出时，`tc -s qdisc` 的 drop 增加，而 `/proc/net/dev` 的 TX dropped 或 qdisc dropped 增加，网卡计数器未必增加，因为帧还没交给硬件。

Socket：UDP `sendto()` 在 skb 进入 qdisc 或驱动之后就可以返回，返回值是应用提交的字节数，不表示网卡已经发出。发送缓冲满时，阻塞 socket 睡觉，非阻塞返回 `EAGAIN`。TCP 更早就会受 `sk_sndbuf` 限制，见阶段三。`SIOCOUTQ` 能看协议层还没确认或还没发出的数据，和 qdisc 积压不是同一个数。

驱动 `ndo_start_xmit()` 返回 `NETDEV_TX_OK` 表示收下，`NETDEV_TX_BUSY` 表示环满，qdisc 会停队列并稍后由 `NET_TX_SOFTIRQ` 再调度。发送完成由 TX 中断回收描述符，调用 `skb->destructor`（TCP 常用 `sock_wfree`）归还内存记账并唤醒等待的进程。

性能：qdisc 锁（一台设备一把 `qdisc_lock`，根 qdisc）在单队列网卡上是 pps 天花板之一。多队列网卡配合 XPS，把不同 CPU 的发送映射到不同 TX 队列，锁就按队列拆开。XDP 的 `XDP_TX` 从驱动接收路径直接把帧塞回发送环，不经过 qdisc，也不经过邻居和路由。DPDK 的 TX 同样是用户态线程填发送描述符，没有 qdisc，除非应用程序自己做调度。

## 调用链

```text
udp_sendmsg() / tcp_write_xmit()
  ip_queue_xmit() 或 ip_output()
    ip_finish_output2()             邻居封装
      __dev_queue_xmit()            net/core/dev.c
        __dev_xmit_skb()
          qdisc_enqueue()
          qdisc_run()
            sch_direct_xmit()
              dev_hard_start_xmit()
                ndo_start_xmit()    驱动把描述符交给硬件

TX 完成中断:
  驱动清理描述符
    napi_consume_skb() / dev_kfree_skb_any()
      skb->destructor()             例如 sock_wfree()
```

`struct net_device` 上有 `qdisc` 和 `_tx[]` 队列数组。每条队列有 `struct netdev_queue`，里面有状态位表示队列是否被停（`QUEUE_STATE_DRV_XOFF`）。`tc qdisc show dev <数据口>` 看到的 handle `0:` 或 `8001:` 需要用 `tc -s` 才有字节和 drop。

## 实验

```bash
tc qdisc show dev veth-host
tc -s qdisc show dev veth-host
# 换成一个很小的 FIFO，制造丢包。只改 veth，不动管理口。
sudo tc qdisc replace dev veth-host root pfifo limit 20
sudo ip netns exec lab python3 -c '
import socket
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 8*1024*1024)
for i in range(100000):
    s.sendto(b"y"*1200, ("10.200.0.2", 9))
'
tc -s qdisc show dev veth-host
```

记录 `Sent` 与 `dropped`。然后：

```bash
sudo tc qdisc replace dev veth-host root fq_codel
```

再用 `tcpdump -ni veth-host -e -c 1 udp` 看一帧，确认 qdisc 没有改以太网头。qdisc 改变的是发送时机和丢弃，不改帧格式。

看 TX 软中断是否增加：`awk '/NET_TX/' /proc/softirqs` 在实验前后各读一次。veth 的完成路径不一定产生 MSI-X，但 `NET_TX` 或 qdisc 统计仍会动。

## 工程拷问

1. 应用 `sendto()` 返回成功，对端没收到，`/proc/net/dev` 的 TX packets 几乎不涨，`tc -s qdisc` 的 dropped 在涨。包死在哪一层？下一步为什么不是先看网卡光模块？
2. 什么流量适合继续放在 `fq_codel` 后面，什么流量会想绕过 qdisc（XDP_TX 或 DPDK）？用「需要公平」和「需要每包时延上限」两个标准各举一种。

## 修订
