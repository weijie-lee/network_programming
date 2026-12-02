# 第三课：IPv4 接收、路由、分片与 MTU

## 原理

IPv4 头（RFC 791）里这一课用到的字段：版本与 IHL、总长度、标识、DF/MF、片偏移、TTL、协议号、头校验和、源/目的地址。TTL 每经过一台转发减 1，到 0 丢弃并可能回 ICMP Time Exceeded。DF 置位表示路径上不允许再分片。

接收侧 `ip_rcv()` 做版本、长度、头校验和检查，然后 Netfilter `PRE_ROUTING`。通过后 `ip_rcv_finish()` 做路由查找。查找结果只有几类：

- 目的是本机：`ip_local_deliver()`，按协议号交给 TCP/UDP/ICMP。
- 目的不是本机且允许转发：`ip_forward()`，TTL 减 1，再走 `POST_ROUTING` 和发包。
- 没有路由：丢弃，计数进 `IpInNoRoutes` 或相关 ICMP。

FIB 是前缀树，不是「一张线性路由表扫描」。`fib_lookup()` 在策略规则（`ip rule`，表 `local` / `main` / 自定义）里选一张表，再做最长前缀匹配。`local` 表装本机地址，所以 ping 自己的地址不会从网卡出去。

分片：发送端或路径上的路由器把大于下一跳 MTU 的数据报拆开，片偏移以 8 字节为单位。重组在目的主机的 `ip_local_deliver()` 之前完成（`ip_defrag()`）。分片只靠标识 + 源 + 目的 + 协议配对，没有端口，因为传输层头通常只在第一片。丢一片，整份数据报重组失败。

MTU 与 MSS 不是同一个数。MTU 是二层能承载的 IP 包最大长度，以太网常见 1500。IPv4 头 20、TCP 头 20 时，MSS 通常 1460。路径 MTU 发现（RFC 1191）靠 DF + ICMP Fragmentation Needed。Linux 默认 `ip_no_pmtu_disc=0`，也就是做 PMTUD。ICMP 被中间设备吃掉时，DF 包永远发不出去，表现是「小包通、大包不通」。这就是经典 PMTU 黑洞。

Socket：`IP_MTU_DISCOVER` 控制 DF。`IP_PMTUDISC_DO` 置 DF，`IP_PMTUDISC_DONT` 允许本地分片。TCP MSS 在握手选项里宣布，内核按出接口 MTU 计算，应用用 `TCP_MAXSEG` 只能再减小。UDP 超过 MTU 且允许分片时，`sendto()` 仍返回完整长度，线上是多帧；对端若收不齐，应用什么都得不到。

性能：分片和重组要额外 skb、定时器和核间状态，数据面应避免。隧道把有效 MTU 再吃掉一层头（VXLAN 常见把内部 MSS 降到 1370 附近）。XDP/DPDK 若自己转发 IP，必须自己处理 TTL、校验和和「DF 且超 MTU 就丢或发 ICMP」，否则会制造黑洞。

## 调用链

```text
ip_rcv()
  ip_rcv_core()                 基本合法性
  NF_INET_PRE_ROUTING
  ip_rcv_finish()
    ip_route_input_noref()
      fib_lookup()
    dst_input()
      本机: ip_local_deliver()
              ip_defrag()      需要重组时
              NF_INET_LOCAL_IN
              ip_local_deliver_finish()  -> tcp_v4_rcv / udp_rcv / icmp_rcv
      转发: ip_forward()
              TTL--
              NF_INET_FORWARD
              ip_output()

发送过大且 DF:
  ip_finish_output()
    ip_fragment() / icmp_send(ICMP_FRAG_NEEDED) 视 PMTUD 策略
```

`struct rtable` / `struct dst_entry` 挂在 skb 的目的地上，里面有出口设备和 MTU。`ip route get <ip>` 就是一次和发包类似的查找，它不会发报文。

## 实验

```bash
ip route
ip route get 1.1.1.1
ip route get 10.200.0.2
cat /proc/sys/net/ipv4/ip_forward
cat /proc/sys/net/ipv4/ip_no_pmtu_disc
```

用实验网（veth MTU 先保持 1500）：

```bash
sudo ip link set veth-host mtu 1500
sudo ip netns exec lab ip link set veth-lab mtu 1500
sudo tcpdump -ni veth-host 'icmp or udp' -c 8 &
ping -c 1 -s 1472 -M do 10.200.0.2    # 1472+8+20=1500，应成功
ping -c 1 -s 1473 -M do 10.200.0.2    # 应得到本地 Frag needed
ping -c 1 -s 2000 -M dont 10.200.0.2  # 允许本地分片，tcpdump 里应看到两片
```

`-s` 是 ICMP 载荷。1472 是以太网 MTU 下不分片的上限。把 veth MTU 改成 1000 再重复 `-M do` 的 1472，确认失败来自本机 MTU 而不是对端。

看计数：

```bash
nstat -az | awk '/IpInReceives|IpFrag|FragFails|IpInHdrErrors|IpOutNoRoutes/'
```

## 工程拷问

1. 客户端到服务器三次握手成功，一小段 HTTP 也成功，一旦响应体超过约 1400 字节就卡住。握手报文为什么不受影响？你要在哪一端抓哪一种 ICMP，才能证明是 PMTU 黑洞而不是 TCP 窗口？
2. `ip route get` 显示走 `eth0`，但 `tcpdump -i eth0` 看不到这个连接。在本课范围内，下一个该查的表是哪一张？

## 修订
