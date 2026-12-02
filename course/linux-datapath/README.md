# Linux 网络数据面：从 RFC 到 XDP / DPDK

这是一套可直接修改的课程正文，不是大纲。按文件编号阅读。学习时直接改正文；每次改动在该课文末「修订」加一行：日期、改了哪一节、原因。

默认起点：C 为主，Python/Go 只用来造流；Ubuntu 24.04、内核 6.x、有 root 的虚拟机；懂 Socket 和三次握手；内核源码、XDP、DPDK 从零开始。观察样例来自一台 Linux 6.12 的 Virtio 虚拟机（`enp0s3`，单 RX/TX 队列，`net.core.netdev_budget=300`）。你的实验机网卡名会不同，课文里的 `<数据口>` 换成网卡 B。

## 怎么用

1. 先做 [环境准备](00-environment.md)。管理口只用于 SSH，数据口和 veth 才拿来做实验。
2. 每课都按四段读完并动手：原理、调用链、实验、工程拷问。五维视角（RFC、线上报文、Socket、内核、性能/旁路）写在原理和调用链里，不单独拆成五份笔记。
3. 阶段验收是门槛。验收题的抓包、`nstat`、代码跑通之后，再把结论写回该课「修订」。
4. 后面的课已经写完，可以预习。预习时在文首加 `> 预习批注：`，不要把没做过的实验写成已验证结论。

## 目录

| 阶段 | 课文 | 验收 |
| --- | --- | --- |
| 一、收发包基石 | [DMA / NAPI / skb](stage1/01-dma-napi-skb.md)、[ARP 与邻居](stage1/02-arp-neighbor.md)、[IPv4 路由与 MTU](stage1/03-ipv4-route-mtu.md)、[发包与 Qdisc](stage1/04-tx-qdisc.md) | [阶段一验收](stage1/05-assessment.md) |
| 二、TCP 生命周期 | [握手与状态机](stage2/01-handshake-state.md)、[挥手、TIME_WAIT、RST](stage2/02-teardown-timewait-rst.md)、[半连接与全连接队列](stage2/03-accept-queue.md)、[四个定时器](stage2/04-timers.md) | [阶段二验收](stage2/05-assessment.md) |
| 三、可靠传输与 I/O | [序号、窗口、流控](stage3/01-seq-window-flow.md)、[拥塞控制](stage3/02-congestion.md)、[RTO、SACK、Nagle](stage3/03-rto-sack-nagle.md)、[缓冲区与 epoll](stage3/04-buffer-epoll.md)、[零拷贝与 io_uring](stage3/05-zerocopy-iouring.md) | [阶段三验收](stage3/06-assessment.md) |
| 四、虚拟网络与排障 | [Netfilter 与 conntrack](stage4/01-netfilter-conntrack.md)、[Bridge、veth、netns、TUN](stage4/02-bridge-veth-netns.md)、[丢包定位与 sysctl](stage4/03-drops-sysctl.md) | [阶段四验收](stage4/04-assessment.md) |
| 五、可编程数据面 | [eBPF 观测](stage5/01-ebpf-observe.md)、[sockops 与 TC](stage5/02-sockops-tc.md)、[XDP 与 AF_XDP](stage5/03-xdp-afxdp.md)、[DPDK 架构](stage5/04-dpdk.md)、[用户态协议栈](stage5/05-userspace-stacks.md) | [阶段五验收](stage5/06-assessment.md) |

可编译的最小实验在 [labs](labs/)。

子页面在 [web/network_stack](web/network_stack/index.html)。生成数据：

```bash
python3 course/linux-datapath/web/build_course.py
```

把它部署到论文站静态根下的 `network_stack/`，并在首页导航加上 [这段链接](web/HOME-NAV-SNIPPET.txt)，地址就是 `http://39.107.60.135:8000/network_stack/`。正文改完后要重新运行生成脚本，浏览器才会看到新课文。

## 修订

- 2026-12-02：初稿，覆盖五个阶段的全部课文与验收。
- 2026-12-02：增加 `web/network_stack` 子页面，版式对齐论文站的 `/quant/`。
