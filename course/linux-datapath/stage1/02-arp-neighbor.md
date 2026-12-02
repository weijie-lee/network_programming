# 第二课：以太网、ARP 与邻居表

## 原理

同一条二层链路上，IP 要发出去，必须先知道下一跳的 MAC。IPv4 用 ARP（RFC 826）：请求是广播，应答是单播。内核把「下一跳 IP → 二层地址」收成一张邻居表，IPv4 和 IPv6 共用 `struct neighbour`，IPv4 的表对象是 `arp_tbl`。

邻居项的 NUD 状态就是一张小状态机：

| 状态 | 含义 |
| --- | --- |
| `NUD_NONE` | 还没有表项 |
| `NUD_INCOMPLETE` | 已发出请求，还没有应答 |
| `NUD_REACHABLE` | 最近确认过，可直接用来封装 |
| `NUD_STALE` | 超过可达时间，先用旧 MAC 发，同时准备再确认 |
| `NUD_DELAY` / `NUD_PROBE` | 有发包需求时延迟再探测、然后发单播请求 |
| `NUD_FAILED` | 重试耗尽 |
| `NUD_PERMANENT` | 管理员静态写入，不老化 |

`base_reachable_time` 默认约 30 秒，实际可达时间在它的 1/2 到 3/2 之间随机，避免整张表同时过期。`mcast_solicit` 控制组播/广播请求次数，`ucast_solicit` 控制单播再确认次数。失败后表项进入 `NUD_FAILED`，正在等它的 skb 从 `neigh->arp_queue` 丢掉。

线上报文：请求的以太网目的地址是 `ff:ff:ff:ff:ff:ff`，EtherType `0x0806`，opcode 1；应答 opcode 2，目的 MAC 是请求者。同一子网第一次 `ping` 之前必有一对 ARP。表项已是 `REACHABLE` 时再 ping，线上只有 ICMP。跨网段时，请求的目标 IP 是路由给出的网关，不是最终目的 IP。

Socket 侧没有「发 ARP」这个调用。`sendto()` 走到二层封装需要邻居时，若状态不是可发送，数据包挂到 `arp_queue`，系统调用可以已经返回成功（UDP）或继续等（TCP 在更上面的队列里）。`errno` 不是 `EHOSTUNREACH` 的即时返回，除非邻居解析最终失败且协议选择上报。UDP 默认把解析失败变成丢包，可用 `IP_RECVERR` 收到。

性能：每次广播 ARP 会打扰整个二层域。表项 `STALE` 仍允许先发包，是为了不让老化停住数据面。高并发短连接打向大量新目的 IP 时，`arp_queue` 和 `gc_thresh` 会成为丢包点。用户态协议栈（DPDK）要自己维护一张同样的邻居表，或者只做二层转发、根本不解析 ARP。XDP 若在驱动里 `XDP_TX` 改写 MAC，等于自己做了邻居决策，内核 `arp_tbl` 不参与。

## 调用链

```text
ip_finish_output2()                         net/ipv4/ip_output.c
  __ipv4_neigh_lookup_noref()
  命中且 NUD 可发送:
    neigh_output() -> neigh_hh_output() 或 dev_queue_xmit()
  未命中:
    __neigh_create()
    neigh_resolve_output()
      neigh_event_send()
        __neigh_event_send()              状态不够则入 arp_queue
          neigh_probe() / arp_solicit()
            arp_send()                    构造 ARP 请求并走发包路径

收包:
  arp_rcv()                               net/ipv4/arp.c
    arp_process()
      NUD 更新为 REACHABLE
      释放 arp_queue 里挂起的 skb
```

`struct neighbour` 的关键字段：`primary_key`（IPv4 下一跳）、`ha`（MAC）、`nud_state`、`timer`、`arp_queue`、`dev`。表是 `neigh_hash_table`，带自旋锁；高新建邻居速率时这把锁和 GC 会顶上 CPU。`/proc/net/stat/arp_cache` 能看到表项分配和销毁。

`ip neigh` 读的就是这张表。`REACHABLE` 变 `STALE` 不需要新的报文，只靠定时器。

## 实验

```bash
sudo ip netns add lab
sudo ip link add veth-host type veth peer name veth-lab
sudo ip link set veth-lab netns lab
sudo ip addr add 10.200.0.1/24 dev veth-host
sudo ip link set veth-host up
sudo ip netns exec lab ip addr add 10.200.0.2/24 dev veth-lab
sudo ip netns exec lab ip link set lo up
sudo ip netns exec lab ip link set veth-lab up

sudo ip neigh flush all
sudo tcpdump -ni veth-host -e arp or icmp -c 6 &
ping -c 1 -W 1 10.200.0.2
ip neigh show dev veth-host
sleep 40
ip neigh show dev veth-host
ping -c 1 -W 1 10.200.0.2
ip neigh show dev veth-host
```

第一轮应看到 ARP 请求/应答再加 ICMP。40 秒后表项应变为 `STALE`。第二次 ping 仍通，表项进入 `DELAY` 或重新 `REACHABLE`。抓包里第二次不一定再有广播请求；若出现，应是单播 ARP。

再做一个失败路径：把 lab 里的地址删掉，`ip neigh flush` 之后再 ping，表项应走向 `FAILED`。同时看 `nstat -az | grep -i Arp` 或 `IpOutNoRoutes` 一类计数有没有动。失败路径的丢包发生在邻居子系统，还没进到「对端 IP 协议栈」。

## 工程拷问

1. 网关 ARP 表项是 `STALE` 时，业务流量为什么往往不断，什么时候才会真正停？
2. 一个 XDP 程序在数据口上 `XDP_TX` 把目的 MAC 改成固定值。这张网卡的 `ip neigh` 还会被这些包更新吗？为什么？

## 修订
