# 环境与工具链

实验机：Ubuntu 24.04，内核保持发行版 6.x，内存至少 8GB，vCPU 至少 4。两张 Virtio-net。

| 网卡 | 角色 | 允许的操作 |
| --- | --- | --- |
| 网卡 A | SSH 与上网，内核驱动一直握着 | 抓包、读计数器 |
| 网卡 B | 数据面，Host-only 或 Internal | Native XDP；只有可丢弃的虚拟机才把这块 PCI 设备交给 VFIO |

QEMU 最小形态：管理口 `virtio-net-pci` + user netdev，主机端口转发到客户机 22；数据口另一块 `virtio-net-pci` + tap。VirtualBox / UTM：网卡 1 选 NAT，网卡 2 选 Host-only，驱动都选 virtio-net。进系统后执行：

```bash
ip -br link
readlink -f /sys/class/net/<nic>/device
```

把管理口的 PCI 地址写在这里：`________________`。以后任何 `dpdk-devbind` 或 `driverctl set-override` 都先核对此地址。

```bash
sudo apt update
sudo apt install -y build-essential clang llvm pkg-config libelf-dev libbpf-dev \
  linux-headers-$(uname -r) linux-tools-common linux-tools-$(uname -r) \
  iproute2 tcpdump ethtool bpftrace python3 python3-scapy dropwatch \
  libnuma-dev python3-pyelftools
```

`bpftool` 来自 `linux-tools-$(uname -r)`。DPDK 到阶段五再编译。

没有第二张物理网卡时，阶段一到四用 veth + network namespace。内核 6.12 上 `veth` 和 `virtio_net` 都能挂驱动模式 XDP。DPDK 的零硬件替代是 AF_PACKET PMD、`--vdev net_tap0`，或 virtio-user 对接 vhost-net。没有 IOMMU 的 VFIO no-IOMMU 模式只允许出现在可丢弃虚拟机，并且只绑定网卡 B。

验收：

```bash
uname -r
ip -br link
ethtool -i <数据口>
bpftool version
tcpdump --version
gcc --version
```

本仓库的实验程序：

```bash
cd course/linux-datapath/labs
make
```

## 修订
