# 第三课：全链路丢包与 sysctl

## 原理

丢包要按包已经走到的位置读计数器，而不是先改 sysctl。

| 位置 | 计数 | 含义 |
| --- | --- | --- |
| DMA 环满 | `ethtool -S` 的 rx_dropped、rx_missed | 驱动来不及把描述符补回去 |
| 软中断预算 | `softnet_stat` 第 3 列 time_squeeze | `netdev_budget` 用尽 |
| 协议栈积压 | `softnet_stat` 第 2 列，或 `netdev_max_backlog` | RPS/backlog 队列满 |
| qdisc | `tc -s qdisc` dropped | 还没交给驱动 |
| 监听队列 | `ListenOverflows` | 全连接队列满 |
| conntrack | `nf_conntrack_count` 接近 max | 新流建项失败 |
| 邻居 | `ip neigh` 的 FAILED | 没有 MAC |

`netdev_budget` 和 `netdev_budget_usecs` 限制的是一次 `net_rx_action` 的工作量。调大能减少 time_squeeze，但会拉长软中断，推迟其他进程。`netdev_max_backlog` 是非 NAPI 积压队列长度。`tcp_rmem` / `tcp_wmem` 只影响已经进了套接字的连接，救不了环满。

`dropwatch` 和 `perf` 可以看 `kfree_skb` 的调用点，用来确认是 qdisc、conntrack 还是路由丢的。没有这些工具时，上面的计数器已经够把层次分开。

sysctl 是源码里的全局变量。改之前写下当前值和你期望移动的那个计数器。计数器不动，就把参数改回去。

## 调用链

```text
驱动环满                 发生在 napi poll 取包之前
net_rx_action 预算用尽    发生在还有描述符但时间/包数到顶
enqueue_to_backlog 失败   netdev_max_backlog
NF_DROP                  nf_hook_slow 返回丢弃
tcp_conn_request 丢弃     全连接或半连接队列
```

`/proc/net/softnet_stat` 每个 CPU 一行，十六进制。第 1 列是处理包数，第 2 列是丢包，第 3 列是 time squeeze。

## 实验

```bash
cat /proc/net/softnet_stat
sysctl net.core.netdev_budget net.core.netdev_budget_usecs net.core.netdev_max_backlog
nstat -az | awk '/ListenOverflows|TCPTimeouts|TCPLoss/'
ethtool -S <数据口> 2>/dev/null | awk '/drop|miss|error/ {print}' | head
```

选一个非零计数，写出它属于表里的哪一行。不要为了制造丢包去扫公网。veth 上的 qdisc 实验已经在阶段一做过，可以把当时的 `tc -s` 输出贴回来对照。

## 工程拷问

1. time_squeeze 持续增加，`ethtool` 的 rx_missed 也增加。只把 `netdev_budget` 调到 1000 能让环不再满吗？两件事谁先发生？
2. 给出你改 `tcp_rmem` 之前必须已经排除的三个计数器。

## 修订
