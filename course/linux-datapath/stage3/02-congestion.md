# 第二课：拥塞控制状态机，CUBIC 与 BBR

## 原理

流量控制只看接收方缓冲。拥塞控制看路径。Linux 把拥塞状态收成 `tcp_ca_state`：`Open`、`Disorder`、`CWR`、`Recovery`、`Loss`。

`Open` 是正常发送。出现乱序或重复 ACK 进入 `Disorder`。显式拥塞通知（ECE/CWR）进入 `CWR`，窗口按比例收缩。快速重传期间是 `Recovery`，用 SACK 把洞补上，离开时不一定把窗口打回 1。超时则进入 `Loss`，拥塞窗口重置到初始量级，慢启动重新爬。

传统 AIMD（Reno/CUBIC 的丢包反应）把丢包当成拥塞信号。CUBIC 用距离上次丢包的时间做三次函数，让窗口增长和 RTT 脱钩，适合大带宽时延积。慢启动仍然按 ACK 指数增长，直到 `ssthresh`。

BBR 不把丢包当唯一信号。它估计瓶颈带宽和最小 RTT，按带宽时延积去 pacing 发送，尽量把队列保持在浅处。丢包仍会发生，但窗口反应和 CUBIC 不同。BBR 需要较准的时间戳和 pacing，公平性与 CUBIC 共存时要单独评估。

算法挂在 `tcp_congestion_ops`：`ssthresh`、`cong_avoid`、`set_state`、`undo_cwnd`。当前算法看 `net.ipv4.tcp_congestion_control`，套接字可用 `TCP_CONGESTION` 覆盖。

线上：CUBIC 丢包后吞吐呈锯齿；BBR 更平，RTT 更接近最小 RTT。`ss -tin` 的 `cwnd`、`ssthresh`、`bbr` 字段能对上状态。

## 调用链

```text
tcp_fastretrans_alert()             决定 Disorder / Recovery / Loss
  icsk_ca_ops->set_state()
  icsk_ca_ops->ssthresh()
tcp_cong_avoid()
  tcp_reno_cong_avoid() 或 bictcp_cong_avoid() 或 bbr_main()
```

实现分别在 `net/ipv4/tcp_cubic.c` 和 `net/ipv4/tcp_bbr.c`。pacing 用 `tcp_output` 里的时间间隔，不是 qdisc 的 `fq` 也能工作，但 `fq` 能把 pacing 做得更准。

## 实验

```bash
sysctl net.ipv4.tcp_congestion_control
ss -tin | head
# 本机回环 RTT 极小，看不出锯齿。要在数据口两侧、有缓冲区的路径上做：
# iperf3 -c <对端> -t 10
# 同时 ss -tin dst <对端>
```

记录 `cwnd` 是否随时间上升。在回环上 CUBIC 会很快顶到接收窗口，这时限制来自流量控制，不是拥塞。把这个区别写进笔记，避免用 `lo` 的 cwnd 解释广域网。

## 工程拷问

1. 丢包率 0.1%，RTT 80ms，吞吐远低于带宽。换 BBR 之前你要先确认什么？队列在网卡、qdisc 还是接收窗口？
2. 同一台机器上 CUBIC 和 BBR 互抢一条瓶颈。为什么「BBR 更先进所以全部换成 BBR」不是一个自动正确的变更？

## 修订
