[← 分章目录](00-导读与总纲.md) · [文档总导航](../README.md) · [实验复现总入口](../实验复现总入口.md)

### 阶段 4 · 网络设备驱动：最小软件 `labnet` net_device

> **状态（2026-12-30）**：学习者亲手编写、编译并在板上完成最小软件网络设备 `labnet0`。最终版本实现 `net_device` 注册、open/stop、发送入口、回送 RX；模拟对端完成 ARP Reply 和 IPv4 ICMP Echo Reply，`ping -c 3` 三发三收、`ping_exit=0`。这验证了 Linux `net_device_ops`/skb/ARP/ICMP 主路径，**不是硬件 NIC 驱动**，未做 NAPI、DMA/descriptor ring、中断、硬件 checksum offload 或吞吐测试。
>
> 源码：[labnet.c](../../code/my_drivers/14_labnet/labnet.c)、[Makefile](../../code/my_drivers/14_labnet/Makefile)。

#### 4.12.1 目标与内核 API

网络设备是字符设备、块设备之外的经典驱动大类。本实验通过软件设备自己构造 L2 帧/改包，建立对下面路径的直觉：

```text
ip link up -> ndo_open -> netif_start_queue/netif_carrier_on
ping -> ARP -> ndo_start_xmit(skb) -> 修改/构造回包 -> netif_rx -> 内核RX
```

关键对象/API：

- `alloc_netdev(0, "labnet%d", NET_NAME_ENUM, ether_setup)`、`register_netdev()`、`unregister_netdev()`、`free_netdev()`；
- `struct net_device_ops`：`ndo_open`、`ndo_stop`、`ndo_start_xmit`；
- `netif_start_queue()`/`netif_stop_queue()`、`netif_carrier_on()`/`netif_carrier_off()`；
- `skb->data` 指向以太网头；`eth_type_trans()` 去掉 L2 头并返回协议；`netif_rx()` 把 skb 交给内核接收路径；
- skb 交给 `netif_rx()` 后所有权归协议栈，不能再 `dev_kfree_skb()`；正常 `NETDEV_TX_OK` 返回表示驱动已经接管/消费发送 skb。

`labnet` 没有真实物理装置，所以 `/sys/class/net/labnet0/device` 没有输出、`state UNKNOWN` 是正常的；它注册在软件设备路径，不是漏了硬件绑定。

#### 4.12.2 里程碑一：只注册，发送入口故意丢弃

第一版只做 `alloc_netdev/register_netdev`，`ndo_open` 调用 `netif_start_queue` 和 `netif_carrier_on`。`ndo_start_xmit` 只把 `dev->stats.tx_dropped++` 后 `dev_kfree_skb(skb)`，返回 `NETDEV_TX_OK`。

实际加载输出：

```text
labnet: registered labnet0 mac 7a:60:da:68:c8:40
labnet: labnet0 up
7: labnet0: <BROADCAST,MULTICAST,UP,LOWER_UP> mtu 1500
   qdisc pfifo_fast state UNKNOWN ... qlen 1000
   link/ether 7a:60:da:68:c8:40
```

接口刚 up 后 IPv6 自动发送的组播/邻居报文已进入驱动；`ip -s link` 显示 RX packets=0、TX packets=0、TX dropped=74，`tx_dropped` 实际增长。普通用户 `ping` 曾报 `ping: socket: Operation not permitted`，这个尝试不能算发送证据；`sudo ping -c 2 -W 1 -I labnet0 192.0.2.1` 后：

```text
2 packets transmitted, 0 received, 100% packet loss, time 5ms
tx_dropped: 74 -> 86
TX packets 0, TX dropped 86
RX packets 0
ip neigh show dev labnet0 -> 192.0.2.1  INCOMPLETE
```

`ping` 因当前 `start_xmit` 故意丢弃而未收到回复；`tx_dropped` 增长、邻居 INCOMPLETE 证明发送路径确实进入驱动。这里用 `sudo` 是因为普通用户无 raw ping socket 权限，不是驱动错误。

#### 4.12.3 里程碑二：把发出的 skb 回送 RX

下一步在 `start_xmit`：

- 若 `skb->ip_summed == CHECKSUM_PARTIAL`，先 `skb_checksum_help(skb)` 完成软件校验和；
- `tx_packets/tx_bytes` 计数；
- `skb->dev=dev`，`skb->protocol=eth_type_trans(skb,dev)`；
- 调 `netif_rx(skb)`，返回 DROP 时增加 `rx_dropped`，否则增加 RX计数；不再释放 skb。

实测一次 `sudo ping` 前后统计：

```text
ip -s link show dev labnet0
TX: bytes 3284 packets 26 errors 0 dropped 0
RX: bytes 3284 packets 26 errors 0 dropped 0
rx_packets=26 tx_packets=26 rx_dropped=0
ip neigh show -> 192.0.2.1 FAILED
```

发送的 skb 被协议栈收到形成 RX，字节/包数相等且无丢弃。`ping` 仍100%丢包是预期：回送的是本机发出去的请求，并没有伪造远端回复。之前先后读到的 `tx_packets=17、rx_packets=20` 是接口刚 up 时 IPv6 自动流量仍在变化、两次读取非同一时刻，不能当最终一致性读数。`ip neigh FAILED` 是 ARP 无应答、重试耗尽。

#### 4.12.4 里程碑三：最小 ARP Reply

在 `start_xmit` 中识别 Ethernet+ARP、opcode request、IPv4 over Ethernet 且地址长度为6/4的帧；保存原请求的 sender MAC/IP 与 target IP，将帧改写：

- 以太网源改为模拟对端 `02:00:00:00:00:01`，目的改为原 sender MAC；
- ARP opcode 改为 `ARPOP_REPLY`；
- sender MAC/IP = 模拟对端 MAC / 原 target IP，target MAC/IP = 原 sender。

再用 `netif_rx` 送回。实际：

```text
ip neigh show dev labnet0
192.0.2.1 lladdr 02:00:00:00:00:01 REACHABLE

TX bytes 3396 packets 26 ... dropped 0
RX bytes 3396 packets 26 ... dropped 0
sudo ping -c 2 ... -> 2 transmitted, 0 received, 100% packet loss
```

邻居从 `INCOMPLETE/FAILED` 到 `REACHABLE` 且显示我们定义的假MAC，说明ARP Reply结构与接收路径已被 ARP 层接受。`ping` 仍失败是因为下一阶段尚未把 ICMP Echo Request 转成 Echo Reply。

#### 4.12.5 里程碑四：ICMP Echo Reply，让 ping 成功

最终在 ARP 分支后对未分片的简单 IPv4 ICMP Echo Request 做最小修改：

1. 检查长度、`version==4`、`ihl>=5`、`protocol==IPPROTO_ICMP`；
2. 只处理没有分片偏移/MF 的包；`ICMP_ECHO(8)`、code=0 才转换；
3. 交换 IP `saddr/daddr`；Ethernet 源换为假对端 MAC、目的换回原发送方 MAC；
4. 清零并重算 IPv4 header checksum：`ip_fast_csum((const void *)iph, iph->ihl)`；
5. ICMP type 改 `ICMP_ECHOREPLY(0)`，`code=0`，清零 checksum 后：
   `icmp->checksum = csum_fold(csum_partial(icmp, icmp_len, 0));`
   其中 `icmp_len = ntohs(iph->tot_len) - iph->ihl*4`，覆盖整个ICMP消息；
6. 设置 `skb->ip_summed=CHECKSUM_NONE`、`skb->csum=0` 后交回RX。

**中途编译错误**：第一次加 ICMP 代码使用 `IP_MF`/`IP_OFFSET`，编译器报 `IP_MF undeclared`。这两个宏在 kernel 内部 `<net/ip.h>`，不是 `<linux/ip.h>`；补 `#include <net/ip.h>` 后编译通过（仍归功于学习者实际编译验证，本记录不伪称助手编译过）。

最终实际 ping（`sudo ping -c 3 -W 1 -I labnet0 192.0.2.1`）：

```text
64 bytes from 192.0.2.1: icmp_seq=1 ttl=64 time=0.251 ms
64 bytes from 192.0.2.1: icmp_seq=2 ttl=64 time=0.263 ms
64 bytes from 192.0.2.1: icmp_seq=3 ttl=64 time=0.279 ms
3 packets transmitted, 3 received, 0% packet loss, time 36ms
rtt min/avg/max/mdev = 0.251/0.264/0.279/0.017 ms
ping_exit=0

ip -s link show dev labnet0:
TX: bytes 5622 packets 46 errors 0 dropped 0
RX: bytes 5622 packets 46 errors 0 dropped 0
```

`ttl=64`、ICMP序号响应、IPv4/ICMP校验和被内核接受，证明最小模拟对端可让用户态 ping 走完“发出→ARP→ICMP回复→RX→ping接收”。此 RTT 是纯软件本机路径的测量，不是硬件网络/吞吐基准。

最后的 `ip neigh show dev labnet0` 在该次命令输出中为空；但同一轮 `ping` 三发三收，已经证明邻居解析确实发生过（上一阶段也实际看到过REACHABLE）。可能是邻居条目在命令读取前因老化/GC被移除；这个瞬时显示缺失不影响本阶段验收，也不把它描述成稳定的REACHABLE证据。

#### 4.12.6 收尾实测

学习者执行 `sudo ip link set dev labnet0 down; sudo rmmod labnet`：

```text
rmmod_exit=0
ip link show labnet0 -> Device "labnet0" does not exist.
lsmod | grep labnet -> labnet unloaded
dmesg:
labnet: labnet0 down
labnet: unregistered
```

卸载正常，无oops。加载期间MAC每次随机改变（历次 `7a:60:da:68:c8:40`、`b2:ab:00:5a:c5:b1`、`f2:0b:67:bd:e3:12`、`52:af:b4:f5:80:ae`、`8e:85:aa:64:9f:70`），说明使用了 `eth_hw_addr_random()`，不能把某次MAC写死。

最终源码 SHA-256：`32105c12e2a360f91f7b9aec83e4b8b249ef166235b1ab1a8e875ca92490ad84`（`labnet.c`）；`Makefile` 的 SHA-256：`c6b3d003f53112ad43ae8971a6344abf472a12e2354e64acd660cf94fafa3384`。前期三个里程碑由学习者自行提交：`bd7082d 最小 labnet 软件网络设备驱动`、`09c7783 设备收发计数已经一样不丢包了`、`1cbfe6a 实现最小arp应答器`；最终ICMP版经本人编译上板验证后入库。

#### 4.12.7 验收与边界

- [x] `alloc_netdev/register_netdev` 注册 `labnet0`，随机MAC，`ip link` 可见，无硬件父设备/state UNKNOWN属正常；
- [x] open/stop，`netif_start_queue`/carrier，`tx_dropped` 确认 `ndo_start_xmit` 被调用；
- [x] 发送 skb 经 `netif_rx` 回到RX，TX/RX计数与字节一致、无丢弃；
- [x] 模拟ARP Reply使 `192.0.2.1` 邻居从失败变 `REACHABLE` 且假MAC正确；
- [x] 模拟ICMP Echo Reply后 `ping -c3` 三发三收、0%丢包、exit0，TX/RX各46包5622字节无错；
- [x] down/rmmod 返回0，接口消失、无oops；
- [ ] 只实现 IPv4 over Ethernet 的小包 ARP/未分片 ICMP Echo；不处理VLAN、分片、IPv6 ND/ICMPv6、TCP/UDP等其他协议；不保证其它协议可用；
- [ ] 不是实际网络硬件驱动：没有 PCI/MAC/PHY、MMIO、DMA环、NAPI轮询、真实中断、硬件checksum offload、ethtool或吞吐/丢包压力测试；
- [ ] 没有测试多个实例、USB/真实以太网并发、netns、热插拔等；只使用 `labnet0` 软件接口，未修改真实网口；
- [ ] `time≈0.25ms` 是用户态ping看到的本机模拟路径round-trip，绝不代表实际网卡性能。

[返回阶段4](30-阶段4-进阶与调试.md)