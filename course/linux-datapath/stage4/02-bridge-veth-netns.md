# 第二课：网桥、veth、网络命名空间和 TUN/TAP

## 原理

网络命名空间是一套独立的接口、地址、路由和 iptables。容器看起来像一台主机，是因为它有自己的 netns。veth 是一对接口，从一端进去的帧从另一端出来，常用来把容器 netns 接到宿主机。

Linux 网桥把多个接口组成一个二层域。帧进入桥接口时走 `rx_handler`，不立刻上 IP。网桥查 FDB（MAC 学习表）决定从哪个口转发，或者洪泛。桥上的 IP 地址属于桥设备本身，不属于被桥进去的物理口。

TUN 是三层设备：应用从字符设备读到的是 IP 包。TAP 是二层设备：读到的是以太网帧。VPN 和虚拟机常用 TAP。它们没有真实 DMA 环，发送路径是把 skb 排队给读字符设备的进程。

虚拟机数据口若是 virtio-net，帧的另一头是宿主机的 tap。这就是阶段一里「没有 PCIe 网卡也能看到协议栈」的原因。DPDK 在虚拟机里绑定 virtio 时，接管的是这张 virtio 设备，宿主机侧仍然是 tap 或 vhost。

XDP 可以挂在 veth 上。网桥的 `rx_handler` 在 Generic XDP 和 `ptype_all` 附近，Native XDP 仍在驱动 poll 里，早于网桥。所以同一帧「在桥上被转发」和「在 XDP 被丢弃」发生在不同的点。

## 调用链

```text
veth 发送
  veth_xmit()
    对端 netif_rx() 或 napi

网桥
  br_handle_frame()          作为 rx_handler
    br_fdb_update()
    br_forward() / br_pass_frame_up()  上送到桥设备的 IP

TAP
  tun_net_xmit()             设备发送队列
  字符设备 read()            应用取走帧
```

`ip netns exec <ns> ip addr` 看的是那个命名空间的接口，不是宿主机的。`nsenter --net` 同理。

## 实验

```bash
sudo ip netns add labns
sudo ip link add veth-h type veth peer name veth-n
sudo ip link set veth-n netns labns
sudo ip addr add 10.201.0.1/24 dev veth-h
sudo ip link set veth-h up
sudo ip netns exec labns ip addr add 10.201.0.2/24 dev veth-n
sudo ip netns exec labns ip link set veth-n up
sudo ip netns exec labns ping -c 1 10.201.0.1
ip neigh show dev veth-h
```

再创建一个桥，把 `veth-h` 加进去之前先记下它的地址。地址要挪到桥设备上，原来的接口不再拥有那条路由。做完把实验桥和 netns 删掉，避免影响后面的课。

## 工程拷问

1. 容器里能 ping 通网关，宿主机 `tcpdump -i 物理口` 却没有这些 ICMP。包更可能停在 veth、网桥还是 NAT？你按什么顺序抓三个接口？
2. 为什么不能把 SSH 所在的接口丢进一个没有地址的桥里再排查？写出发包到 `ip_output()` 之前路由查找会看到哪个设备。

## 修订
