# Linux 驱动类型精学规划（LubanCat-2N V3 · RK3568）

> 编写日期：2026-12-28。适用当前内核 `4.19.232-labserdev`、LubanCat-2N V3，以及“不新增硬件、没有示波器/逻辑分析仪、实验以亲手写代码为主”的条件。
> 学习进度和复现命令仍以[实验复现总入口](实验复现总入口.md)为准；本文是**学什么类型、每类选哪个代表、按什么顺序精学**的路线图。

## 一、先确定分类：没有一个固定的“总共 N 种”

Linux 驱动不能像“文件只有几种”那样列出一个封闭总数。内核 `drivers/` 下有几十个目录，而且分类维度不同，一个真实驱动往往同时属于几类。例如本项目的 `labkey` 同时涉及：

- platform 总线/设备树；
- 字符设备/misc 字符接口；
- GPIO、中断；
- input 子系统。

建议按两个维度看：

1. **用户接口大类**：字符设备、块设备、网络设备。这是最经典的三大类。
2. **设备模型与子系统**：platform、I2C、SPI、USB、input、IIO、DRM、RTC、watchdog 等。它们决定设备如何被描述、绑定、管理和向内核提供能力。

对于嵌入式驱动学习，下面 10 类作为“每类至少精学一个”的主干；DMA、时钟、regulator、电源管理等作为进阶基础设施，不要求一开始每种都写一个驱动。

## 二、主干学习地图：每种类型精学一个

| 类型 | “精学一个”的代表 | 要掌握的核心 | 本项目当前基础 |
|---|---|---|---|
| 字符设备 / misc | `01_mychar`，或 `07_labkey` 的旧 `/dev/labkey` | `file_operations`、`open/read/write/ioctl`、`copy_to/from_user`、阻塞/poll/fasync、资源清理 | 项目已有历史可复现代码；适合亲手重做或精读 |
| platform / 设备树 / GPIO / 中断 | `05_labdev` 双实例，或 `07_labkey` | `of_match_table`、probe/remove、devm、GPIO、IRQ、sysfs、pinctrl | `labkey` 真实按键部分已亲手走通 |
| input 子系统 | `07_labkey` 真实按键 → input | `input_dev`、能力位、`input_report_key()`、`input_sync()`、evdev、双边沿消抖状态机 | **2026-12-28 已亲手完成并记录** |
| I2C client 驱动 | `09_labssd` 驱动 SSD1306 | `i2c_driver`、设备树从机地址、`i2c_master_send`/transfer、有限重试、锁 | 已有完整项目实现和硬件；适合按步骤重学 |
| SPI client 驱动 | 新写 `struct spi_driver` | 设备树匹配、`spi_setup`、`spi_write_then_read`/`spi_sync`、模式/字长/速率、错误路径 | 过去只做 `spidev` 用户态回环；内核 SPI client 是当前空缺 |
| IIO 子系统 | `11_labdht` 升级为带触发/缓冲的 IIO 驱动 | `iio_dev`、通道、`read_raw`、trigger、buffer、时间戳、用户态连续读取 | 已有 DHT11 基本读数；buffer 尚未做，当前驱动未开启 `CONFIG_IIO_TRIGGERED_BUFFER` |
| 块设备驱动 | `13_labram` B2 | blk-mq、`request_queue`、`gendisk`、bio/bvec、请求完成、flush、并发与错误路径 | 已有 B1/B2 代码和 ftrace 记录；可作为阶段4精学对象 |
| 网络设备驱动 | 新写最小软件 `net_device`，再对照板载以太网驱动 | `alloc_netdev`、`register_netdevice`、`ndo_*`、skb、NAPI、ethtool | 2026-12-30 已亲手完成最小软件`labnet`：TX回送RX、ARP/ICMP模拟、ping三发三收、卸载清理；NAPI/硬件NIC/ethtool/性能未做 |
| USB gadget / 复合设备 | Type-C OTG 接现有 PC：ACM、RNDIS、文件型 Mass Storage | UDC、configfs、端点、composite、断开重连 | 2026-12-30 已亲手完成现有`rockchip` gadget + CDC ACM 配置、重新绑定及 COM8↔`/dev/ttyGS0`双向收发；数据面等其他功能未验 |
| DRM/KMS 或 V4L2 | DRM/KMS 小实验或 V4L2 驱动 | DRM dumb buffer/atomic、framebuffer、DMA-buf；或 V4L2 视频节点 | 内核有 DRM/GPU；V4L2 需要摄像头模块，无新硬件时先选 DRM/无头渲染 |

## 三、每类“精学”的合格标准

不是照着代码编译一次就算完成。每个代表驱动至少要求：

1. 能解释一条完整路径：用户态调用 → 子系统核心 → 驱动 → 硬件寄存器/内存；
2. 能独立写出注册、probe、资源获取、错误回滚、remove；
3. 自己改一个功能并验证，例如加 ioctl、加缓冲、异步通知或双边沿状态机；
4. 验证异常路径和解绑，卸载后不残留节点、不 oops；
5. 留下实测记录，并能说清“为什么这样设计”。

## 四、推荐学习顺序

已有源码是参考实现，不等于学习者已经精读过。顺序按“先设备模型和总线，再数据路径，最后复杂子系统”递进。

### 第一批：巩固设备模型和总线

1. 复盘字符设备、platform、input。`labkey` 已亲手完成，可补看 `01_mychar` 的字符接口基础。
2. **SPI 内核 client 驱动**：从 spidev 用户态上升到 `spi_driver`，用已有 SPI3 MOSI↔MISO 回环线即可，不需要新硬件；前提是回环线仍在。
3. **DHT11 的 IIO triggered buffer**：完全用现有 DHT11，练触发、缓冲、时间戳和用户态连续采集；需要重编内核打开相关配置。

### 第二批：块设备和网络设备

4. **`labram` blk-mq 精学**：正常读写→ flush→错误/并发→ftrace定位；这是阶段4已有的基础。
5. **最小 `net_device` 驱动**：先做软件回环，理解 skb 和发送路径，再对照板载以太网的真实驱动。不要断开当前 SSH 使用的管理接口。

### 第三批：USB gadget 与显示

6. **USB gadget**：现有 Type-C OTG 连现有 PC，做 CDC ACM、RNDIS 或文件型 Mass Storage；用文件做存储后端，不能拿整块 eMMC 或根分区测试。
7. **DRM/KMS 或 GPU 离屏渲染**。有现成显示器可试 HDMI；没有显示器时先做无头渲染/DRM 学习，不把“无显示器”算失败，也不为了验证就购买新硬件。

### 第四批：管理类与底层基础设施

8. **RTC 或 watchdog provider**：RTC 需要备用电池才能验证掉电保持；watchdog 可读现有 `dw_wdt` 源码，并尝试写虚拟 provider。不要抢占真实 `dw_wdt` 硬件，之前完成的是 watchdog 用户态接口实验，不等于写了 provider。
9. **DMAengine/IOMMU、clk/regulator、workqueue/timer、pinctrl provider、IRQchip 等**作为进阶支撑知识。按项目需要选学，不必为每一种目录强行造一个驱动。
10. 配置稳定后补阶段5的 **24 小时烤机**；它不是新的驱动类型，是尚未通过的系统可靠性验收。

## 五、当前硬件下暂时不列入定量验收的项

- **PWM**：板和内核有 PWM 能力，但无示波器/逻辑分析仪时，LED 亮度只能定性，不能证明频率、占空比、波形正确；保留为以后有仪器再做。
- **RTC**：2026-12-28 实物检查未看到备用纽扣电池，**缺备用电池，完整实验暂缓**；没有电池不能算掉电保持通过，上电时接口预研不算完成。
- **ADC**：内置 SARADC 驱动存在，但需要先确认可用通道、量程和已知安全输入源；不能只读一个未知引脚就宣称测量正确。
- **纯观察型调频实验**：CPU 热管理/调频基线已经完成；学习者明确不做纯观察的 governor 对比，不再排入下一步。
- 摄像头、MIPI 屏、WiFi 网卡、Mini-PCIe、4G 等需要另加模块/外设，不视为“不新增硬件”范围内可选。

## 六、下一步的选择

综合“总体规划缺口、现有硬件、没有新仪器、追求亲手代码”的条件：

- DebugFS 调试题已于 2026-12-28 在 `labkey` 上亲手完成并记录在 `outline/23` 3.6.1；其间还发现并修复了松手回跳锁定期缺陷。它不是总线类型，而是贯穿子系统的调试技能，已作为热身完成。
- RTC 因未看到备用纽扣电池，完整掉电保持验收暂缓。
- USB gadget 的 CDC ACM 最小实验已于 2026-12-30 亲手完成并记录在 `outline/32` 4.11；它复用了唯一的厂商 `rockchip` gadget，RNDIS数据面、其它gadget功能尚未验收；重启后已确认恢复原厂RNDIS-only默认（清理通过）。
- 阶段 4 最小软件网络设备 `labnet` 已于 2026-12-30 亲手完成并记录在 `outline/33` 4.12；它是IPv4 ARP/未分片ICMP的软件模拟，NAPI/硬件NIC/ethtool/吞吐等尚未做。
- 下一项尚未选定。SPI 内核 client 驱动仍是候选，前提是现有 SPI3 MOSI↔MISO 回环线仍在；如果回环线不在可做 `labdht11` 的 IIO buffer。

不要为一次实验同时加入多种新机制。每项都按“先确认当前基线 → 一次只改一个变量 → 看结果 → 再决定下一步”的节奏推进。