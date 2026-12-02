# 第四课：DPDK 的内核旁路

## 原理

内核路径的天花板在阶段一已经看见了：硬中断、软中断预算、skb 元数据、连接跟踪和 qdisc 锁。DPDK 把网卡从内核驱动上解绑，用 UIO 或 VFIO 把设备寄存器和 DMA 环映射进用户进程。进程里的 PMD（轮询模式驱动）自己看接收描述符，不再等中断。

大页（hugepage）用来减少 TLB 未命中。报文池 `rte_mempool` 预先分配 `rte_mbuf`，避免收包时去问内核要内存。`rte_mbuf` 类似一个更瘦的缓冲描述，数据在池里的块上。`rte_ring` 是无锁环形队列，用来在收包核和工作核之间交 mbuf。NUMA 不对时，mbuf 和网卡不在同一个 CPU 节点，交叉访问会吃掉轮询省下来的时间。

VFIO 需要 IOMMU。虚拟机里没有 IOMMU 时，只能在可丢弃的实验机上使用 no-IOMMU，并且只绑定数据口。管理口必须留在内核驱动里，否则 SSH 会随解绑消失。

没有第二张网卡时，用 AF_PACKET PMD 或 `--vdev net_tap0` 在 veth/tap 上跑同一个解析程序。这不是线速，但能把「mbuf 里如何读以太网头」学完。

DPDK 不提供 TCP。它给你帧的字节。UDP 回显是合理的第一程序。要可靠字节流，就要接用户态协议栈，下一课再比。

## 调用链

```text
内核驱动解绑
  vfio-pci / uio 接管 PCI 设备
应用
  rte_eal_init()               大页、核、设备
  rte_eth_rx_burst()           PMD 读描述符，取出 mbuf
  解析 ether / ipv4 / udp 头
  rte_eth_tx_burst()           把 mbuf 交回发送环
```

中断计数在绑定之后应停止为这张网卡增长。若 `/proc/interrupts` 还在涨，说明内核驱动仍在收包，旁路没有成立。

## 实验

先只做检查，不绑定设备：

```bash
cat /proc/meminfo | awk '/Huge/ {print}'
lspci -nn | awk '/Ethernet|Virtio network/ {print}'
# 写下数据口的 PCI 地址，并和 SSH 网卡的地址对比
# 两者相同就停止，不去 dpdk-devbind
```

虚拟机双网卡准备好之后，数据口才允许：

```bash
# sudo dpdk-devbind.py -b vfio-pci <数据口PCI>
# 实验结束必须绑回 virtio-pci 或内核驱动
```

AF_PACKET 替代（不夺驱动）用测试进程打开 veth，读一帧，打印目的 MAC 和 EtherType。这和 `rte_mbuf` 的 `data` 指针是同一类操作。

## 工程拷问

1. 绑定错了 SSH 网卡之后，你怎样从宿主机一侧恢复客户机的驱动？为什么实验前要把 PCI 地址写在纸上？
2. PMD 把一个核跑到 100% 但 pps 很低。你会先查 NUMA 和 mbuf 池，还是先加一条 iptables 规则？为什么后者已经不在路径上？

## 修订
