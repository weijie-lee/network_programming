# 第一课：包从网卡进入内核

范围停在 `ip_rcv()` 门口。三次握手、路由、conntrack 分别在后面的课。

## 原理

网卡收包的快路径是：驱动事先准备好 DMA 映射的页，网卡把帧写进接收环，再通知 CPU。协议处理在软中断里按预算完成。`sk_buff` 在这之后才诞生，它描述这块内存，快路径上并不把载荷再拷贝一份。

**接收环。** 驱动把一组页的总线地址填进 RX 描述符。网卡写完一帧，把描述符标成完成。Virtio-net 没有传统 PCIe 网卡的硬件环，Hypervisor 写 virtqueue 的 used ring，客机看到的仍是「完成的描述符 + 共享内存里的字节」。样例机上 RX 完成中断的名字是 `virtio2-input.0`（PCI `0000:00:03.0`，接口 `enp0s3`）。

**硬中断只登记。** 处理函数调用 `napi_schedule()`，把该队列的 `napi_struct` 挂到当前 CPU 的 `softnet_data.poll_list`，并置起 `NET_RX_SOFTIRQ`。NAPI 开始轮询后关掉这条队列的 RX 中断，避免一包一中断。

**软中断按预算 poll。** `net_rx_action()` 调用驱动的 `napi->poll()`。包数不超过 `net.core.netdev_budget`（样例是 300），时间不超过 `net.core.netdev_budget_usecs`（样例是 8000 微秒）。预算用尽而队列未空，记一次 time squeeze，NAPI 继续挂着，RX 中断先不打开。软中断占用过长时，后续工作落到 `ksoftirqd`。

**Native XDP 在 skb 诞生之前。** 驱动 poll 里对 `xdp_buff` 跑 `bpf_prog_run_xdp()`。`xdp_buff` 只有 `data`、`data_end`、`data_hard_start` 和接收队列。`XDP_DROP` 把页还回环，不分配 skb，也不走到 `ptype_all`，所以 `tcpdump` 看不到这些帧。`XDP_PASS` 才继续。

**skb 是元数据。** 快路径用 `build_skb()` / `napi_build_skb()` 包住已经填好的页。

```text
head          data              tail         end
 | headroom   | 帧字节           | tailroom   | skb_shared_info
```

`skb_reserve()` 把 `data` 和 `tail` 向后推，留出头房间。以太网头 14 字节再加 `NET_IP_ALIGN`（2），是为了让 IP 头 4 字节对齐。`skb_put()` 从 `tail` 向后增长有效数据，`skb_pull()` 从 `data` 向前吃掉已解析的头，`skb_push()` 从 `data` 向前补头。分页载荷在末尾 `skb_shared_info.frags[]`，长度在 `data_len`。`len` 是总长。`truesize` 是套接字内存记账，大于 `len`。

`eth_type_trans()` 根据目的 MAC 设置 `pkt_type`，`skb_pull()` 掉以太网头，把 EtherType 写入 `skb->protocol`。随后 `napi_gro_receive()` 尝试合并，合并不了就 `netif_receive_skb()`。

`__netif_receive_skb_core()` 的顺序：

1. 挂了 Generic XDP 时走 `do_xdp_generic()`。skb 已经存在，这是驱动不支持 Native XDP 时的退路。
2. ingress qdisc（TC ingress / clsact）。
3. `ptype_all`。`tcpdump` 和 `AF_PACKET` 在这里，看到的是 XDP 放行之后的帧。
4. `rx_handler`（网桥、OVS、macvlan，阶段四）。
5. 按 `skb->protocol` 查 `ptype_base`。IPv4 进入 `ip_rcv()`。

访问 `127.0.0.1` 或本机地址走 `lo` 的 `netif_rx()`，不经过这张网卡的 DMA 环。要看硬中断，流量必须从另一台主机、另一张网卡，或另一个 netns 打进来。

到 `ip_rcv()` 为止已经付过的成本：一次硬中断或 virtqueue kick、一次软中断、一次 skb 元数据分配。GRO 用合并减少后两笔的次数，代价是多等一点时间。Native `XDP_DROP` 省掉 skb 和 `netif_receive_skb()` 之后的全部工作；DMA 写入和硬中断已经发生。DPDK 的 PMD 连这次中断也去掉，用户态线程自己看描述符环。

## 调用链

```text
硬中断
  驱动 IRQ 或 virtio input vq 回调
    napi_schedule()
      ____napi_schedule()                 挂上 poll_list
      __raise_softirq_irqoff(NET_RX_SOFTIRQ)

NET_RX_SOFTIRQ
  net_rx_action()                         net/core/dev.c
    napi_poll()
      驱动 poll / virtnet_poll()          drivers/net/virtio_net.c
        bpf_prog_run_xdp(xdp_buff)        仅挂了 Native XDP 时
        XDP_PASS:
          build_skb() 或 napi_alloc_skb()
          eth_type_trans()
          napi_gro_receive()
            netif_receive_skb()
              __netif_receive_skb_core()
                do_xdp_generic()          仅 Generic XDP
                sch_handle_ingress()
                ptype_all                 tcpdump
                ptype_base -> ip_rcv()
```

`napi_struct` 挂在每条 RX 队列上，含 `poll` 和 `weight`。每 CPU 一份 `softnet_data`，含 `poll_list`。驱动 poll 跑在接到硬中断的那颗 CPU 上，所以 `/proc/interrupts` 和 `/proc/softirqs` 按 CPU 分列。

| 现象 | 内核对象 | 位置 |
| --- | --- | --- |
| input 中断增加 | MSI-X | 描述符完成 |
| `NET_RX` 增加 | `NET_RX_SOFTIRQ` | `net_rx_action()` |
| `softnet_stat` 第 3 列增加 | 预算用尽 | time squeeze |
| `tcpdump -i <数据口>` 打出帧 | `ptype_all` | `__netif_receive_skb_core()` |
| 中断在涨、tcpdump 为空 | 停在 Native XDP 或更早 | `bpf_prog_run_xdp()` |

进入 `ip_rcv()` 时，`skb_mac_header()` 仍指向以太网头，`skb->data` 已经在以太网头之后。

## 实验

管理口保持 SSH。只有一张网卡时用 veth，不要 down SSH 所在的网卡。

实验 A，两个计数器：

```bash
# 终端 1
grep -E 'virtio.*input|NET_RX' /proc/interrupts /proc/softirqs

sudo ip netns add lab
sudo ip link add veth-host type veth peer name veth-lab
sudo ip link set veth-lab netns lab
sudo ip addr add 10.200.0.1/24 dev veth-host
sudo ip link set veth-host up
sudo ip netns exec lab ip addr add 10.200.0.2/24 dev veth-lab
sudo ip netns exec lab ip link set veth-lab up
sudo ip netns exec lab python3 -c '
import socket
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
for i in range(20000):
    s.sendto(b"x"*64, ("10.200.0.1", 9))
'
```

veth 的硬中断列通常几乎不动，`NET_RX` 会涨。再到数据口上从外部打流量，才能看到 input 中断和 `NET_RX` 一起涨。记下两次差值。

实验 B：

```bash
sudo tcpdump -ni veth-host -e -vv -c 3 udp and port 9
cat /proc/net/softnet_stat
sysctl net.core.netdev_budget net.core.netdev_budget_usecs net.core.netdev_max_backlog
```

`softnet_stat` 每个 CPU 一行，前三列十六进制依次是处理包数、丢包数、time squeeze。2 万个小包通常挤不爆预算。这一课只确认列的含义，不改 sysctl。

实验 C：对抓到的十六进制标出 0–5 目的 MAC、6–11 源 MAC、12–13 EtherType、从第 14 字节开始的 IP 头。IHL 为 5 时 IP 头 20 字节，UDP 头紧随其后。进入 `ip_rcv()` 时 `skb->data` 指向第 14 字节，`skb_mac_header()` 指向第 0 字节。

## 工程拷问

1. 监控说这张网卡 pps 很高，`tcpdump -i <数据口>` 却几乎是空的。哪三个计数器能分开「Native XDP 已丢」「`net_rx_action` 预算用尽」「帧没进这张网卡的 RX 环」？
2. 同样丢掉一个不该进协议栈的包，为什么 Native XDP 里丢比变成 skb 再进 `ip_rcv()` 之后丢更便宜？列出到 `ip_rcv()` 为止已经付过和还没付的成本。DMA 写入算不算已经付过，单独写一句。

## 修订
