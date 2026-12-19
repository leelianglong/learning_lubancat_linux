# 鲁班猫2N (LubanCat-2N) Linux 驱动开发学习大纲与详细步骤

> 适用板卡：野火 LubanCat-2N **V3**（RK3568，板卡编号 EBF410076V3，已由 `ls -l /boot/rk-kernel.dtb` 确认）
> 当前系统：Debian 10 (buster) + Linux 4.19.232（见本目录《鲁班猫2N (LubanCat-2N) 开发板实战操作与排错全记录.md》）
> 编写日期：2026-11-10
> 配套记录：[鲁班猫2N (LubanCat-2N) 开发板实战操作与排错全记录.md](鲁班猫2N%20(LubanCat-2N)%20开发板实战操作与排错全记录.md)

## 目录

- [一、定位：从"会用板子"到"能写驱动"](#一定位从会用板子到能写驱动)
- [二、事实对齐与硬件清单](#二事实对齐与硬件清单)
- [三、总纲：六阶段 20 周路线](#三总纲六阶段-20-周路线)
- [四、阶段详细步骤](#四阶段详细步骤)
  - [阶段 0 环境与工具链（第 1 周）](#阶段-0-环境与工具链第-1-周)
  - [阶段 1 内核模块与字符设备（第 2–4 周）](#阶段-1-内核模块与字符设备第-24-周)
  - [阶段 2 设备模型 / 设备树 / 中断（第 5–7 周）](#阶段-2-设备模型--设备树--中断第-57-周)
  - [阶段 3 子系统速通（第 8–13 周）](#阶段-3-子系统速通第-813-周)
  - [阶段 4 进阶与调试（第 14–17 周）](#阶段-4-进阶与调试第-1417-周)
  - [阶段 5 综合项目（第 18–20 周）](#阶段-5-综合项目第-1820-周)
- [五、每周节奏与里程碑](#五每周节奏与里程碑)
- [六、十条工程习惯](#六十条工程习惯)
- [七、坑位速查表](#七坑位速查表)
- [八、参考资料](#八参考资料)
- [九、与现有纪实文档的衔接](#九与现有纪实文档的衔接)
- [十、附录：三端文件传输](#十附录三端文件传输)
- [十一、会话进展与待办](#十一会话进展与待办)
- [十二、内核编译环境从零重建（照着做即可）](#十二内核编译环境从零重建照着做即可)

---

## 一、定位：从"会用板子"到"能写驱动"

你现在已经完成的部分（串口 1500000 调试、DHCP/DNS 排错、RNDIS、SSH/SCP、VNC、TF 卡与 eMMC 备份、sysfs 点灯）正好是驱动开发的**全部前置技能**。缺的只有三块：

1. **内核编程能力**：没有 libc、没有浮点、不能睡眠的地方不能睡、内存靠 kmalloc —— 与此前的用户态编程是两套规矩。
2. **设备模型与设备树**：Linux 3.x 之后"硬件描述"与"驱动实现"彻底分离，不会写 dts 就写不了驱动。
3. **子系统接口**：内核不允许你"自己发明一套文件接口"，输入、I2C、SPI、PWM、IIO、RTC 都要走既有框架。

**毕业标准（可验收）**：不看教程，从零完成一个"设备树 overlay + platform 驱动 + 中断 + 某子系统接口 + sysfs 属性 + 用户态测试程序"的外设驱动，并能用 ftrace/kprobe 定位一次真实的运行时 bug。

---

## 二、事实对齐与硬件清单

| # | 项目 | 确认方法 | 本项目结论 |
|---|---|---|---|
| 1 | 主芯片 | `cat /proc/device-tree/compatible` | `rockchip,rk3568`（4×Cortex-A55 @2.0GHz，Mali-G52，带 NPU） |
| 2 | 当前内核 | `uname -a` | `4.19.232`（Debian 10 镜像），另有 6.1.99 镜像可选 |
| 3 | 板卡设备树 | `ls -l /boot/rk-kernel.dtb` | **已确认**：`rk-kernel.dtb -> dtb/rk3568-lubancat-2n-v3.dtb`（V3 版本） |
| 4 | 引导配置 | `ls -l /boot/uEnv/uEnv.txt` | **已确认**：`uEnv.txt -> uEnvLubanCat2N-V3.txt`（官方对照表写的是 `uEnvLubanCat2-V3.txt`，以板上实际文件名为准） |
| 5 | 存储余量 | `df -h /`、`df -h /boot` | 根分区 7.0G 用了 3.1G，剩 **3.7G**；`/boot` 是独立分区（mmcblk0p2）仅 124M，剩 76M —— 都放不下内核源码，源码与编译放 PC；`/boot` 只放 dtb/overlay 这类小文件 |
| 6 | 编译工具 | `aarch64-linux-gnu-gcc -v` | 板端已有**本地** gcc 8.3.0（Debian 8.3.0-6）；PC 端才是交叉编译器（同名 `aarch64-linux-gnu-gcc`，容易混淆） |

**路线选择（重要）**：以 **4.19.232 为主线**。理由：野火官方《嵌入式 Linux 驱动开发实战指南》全书、例程源码、你手上的镜像三者版本一致，`lubancat2_defconfig` 与 `stable-4.19-rk356x` 分支严格对应，踩坑最少。6.1.99（`lbc-develop-6.1` + `lubancat_linux_rk356x_defconfig`）作为阶段 4 的可选修项，用于练习 API 差异。

### 硬件清单（已确认，直接决定实验对象）

| 模块 | 接口 | 关键约束 | 落在哪一阶段 |
|---|---|---|---|
| DHT11 / DHT22 湿度传感器 | **单总线私有协议**（不是 I2C，也不是 SPI） | 3.3V；数据线要 4.7k–10k 上拉到 3.3V；DHT11 间隔 ≥1s、DHT22 ≥2s；时序是 μs 级 | 阶段 3.7 时序协议驱动 |
| SSD1306 OLED（0.96"） | **I2C**（4pin：VCC/GND/SCL/SDA）；若是 7pin 则为 SPI | 3.3V；地址 `0x3C`（少数是 `0x3D`）；只写不读 | 阶段 3.2 I2C 子系统 |
| ESP-01S（ESP8266，AT 固件） | **UART 3.3V TTL** | **必须独立 3.3V/≥300mA 供电**（板子 3.3V 排针常常带不动）；`CH_PD` 拉高；默认 115200 8N1，上电头几百毫秒吐 74880 波特率乱码属正常 | 阶段 3.8 UART + serdev |

这三件正好覆盖三条完全不同的外设通路：**I2C（有子系统可套）→ 单总线（无子系统，纯时序）→ UART（有 TTY/serdev 框架）**，比原计划的"I2C 温湿度"教学价值更高。原计划里的 PWM 蜂鸣器用板载 LED 与 `/sys/class/pwm` 替代即可。

---

## 三、总纲：六阶段 20 周路线

| 阶段 | 周次 | 主题 | 对应野火教材 | 交付物（验收物） |
|---|---|---|---|---|
| 0 | 1 | 环境、工具链、内核源码、模块编译闭环 | 驱动书 1 章 | `hello.ko` 在板上跑通；内核可编译 |
| 1 | 2–4 | 内核模块、字符设备、并发、定时器 | 驱动书 2–5、11–12 章 | LED/按键字符设备 + 互斥锁 + 定时器 |
| 2 | 5–7 | 设备模型、platform 总线、设备树、overlay、中断、阻塞/poll | 驱动书 6–10 章 + 框架 1–4 章 | 中断按键驱动（dts 描述 + poll 上报） |
| 3 | 8–13 | 子系统：input、I2C(SSD1306)、单总线(DHT)、UART(ESP-01S)、PWM、IIO/ADC、RTC、sysfs/debugfs、电源管理 | 框架 1–16 章 | 4 个可跑通的驱动 + 用户态程序 |
| 4 | 14–17 | DMA/IOMMU、DRM/帧缓冲、块设备、USB、网络、SMP、内核调试 | 进阶 1–10 章 | 一次 bug 定位报告 + 1 个进阶驱动 |
| 5 | 18–20 | 综合项目：多子系统联动 + overlay 打包 + 服务化 | 全篇串联 | 可交付的驱动仓库 + deb 包 |

节奏建议：每周 6–8 小时（工作日 3 次 × 1.5h + 周末 3h）。**每个阶段必须有可运行的 .ko 产出，禁止只看不写。**

---

## 四、阶段详细步骤

### 阶段 0 环境与工具链（第 1 周）

**目标**：PC 上能编译内核与模块，板子上能 `insmod` 一个自己写的模块。

#### 步骤 0.0 先选路线：板端本地编译 vs PC 交叉编译

| | 方案 A：板端本地编译（先跑） | 方案 B：PC 交叉编译（必配） |
|---|---|---|
| 前提 | `sudo apt install linux-headers-4.19.232`（装完 `/lib/modules/$(uname -r)/build` 存在） | Ubuntu 虚拟机 + 交叉工具链 + 内核源码（源码约 2G，编译产物约 3G） |
| 能力 | 只能编**模块**，不能编 dts / 内核 | 编内核、编 dtb 与 overlay、读全部内核源码 |
| 优点 | 零配置，改完 `make` 直接 `insmod`，适合阶段 1 全部实验 | 阶段 2 起（设备树、overlay）**必须用** |
| 缺点 | 板子 4 核，编大模块慢；根分区只剩 3.7G，放不下源码 | 要配环境，`.ko` 需 `scp` 传过去 |

**建议**：今天先用方案 A 拿下一血（`hello.ko`），本周内把方案 B 的虚拟机建好，阶段 2 起全程用 B。

方案 A 的三条命令（本板 gcc 8.3.0 已就绪）：

```bash
sudo apt update
sudo apt install -y linux-headers-4.19.232 make gcc
ls /lib/modules/$(uname -r)/build/Makefile     # 有输出即成功
```

> 若野火源里没有这个包名，先 `apt-cache search linux-headers` 看实际名字；再不行就从野火网盘取 `linux-headers-4.19.232_*.deb` 手动 `dpkg -i`。
> 补充：`aarch64-linux-gnu-gcc -v` 在**板子上**看到的是本地编译器；vermagic 里不含编译器版本，所以用 gcc 8.3 给 4.19.232 编模块没问题，前提是 headers 与内核严格对应。

#### 步骤 0.1 准备编译环境（0.5 天）

三条路，按"已有资源"排序：

| 方案 | 适用 | 优点 | 代价 |
|---|---|---|---|
| **A. 阿里云服务器（已有，首选）** | 你有 Ubuntu 云主机 | 不占本地资源，可长期挂机跑编译；能编内核、dtb、dtbo、模块 | 只能编译不能上板测试；需把产物传回板子 |
| B. **WSL2**（`wsl --install -d Ubuntu-20.04`） | 想在本机快速迭代 / 云主机不可用时兜底 | 不花云费；8 核编内核 20–40 分钟；**和板子同局域网时可直接 `scp` 推给板子** | 占本地磁盘 10–20G；WSL2 是 NAT，板子连不进来（只能 WSL 主动推） |
| C. VirtualBox / VMware | 习惯图形化 | 环境隔离 | 最慢，磁盘 ≥ 60G |

> WSL 的完整脚本（装系统 → 依赖 → 内核准备 → 第一个 `.ko`，含 17 条报错对照与 7 个 WSL 专有坑）见同目录纪实文档 **第十五章**。**锁 Ubuntu 20.04（gcc 9.4）**：22.04/24.04 的 gcc 11/13 编 4.19 会撞 `-Wdangling-pointer`。

**关键：Ubuntu 版本要配 gcc。** 4.19 内核在老编译器上最稳：Ubuntu 20.04（gcc 9）可用；**22.04 的 gcc 11 编 4.19 容易撞 `-Werror` 与头文件问题**。若云主机是 22.04，不要用 `apt` 的交叉编译器，直接用野火自带工具链（自包含，见下）。

```bash
# 依赖（云/WSL/VM 通用）
sudo apt update
sudo apt install -y build-essential git bc bison flex libssl-dev libelf-dev \
    libncurses-dev device-tree-compiler u-boot-tools rsync cpio kmod unzip

# 野火工具链（推荐，避开发行版 gcc 版本差异；注意前缀是 aarch64-linux-gnu-）
git clone https://github.com/LubanCat/gcc-linaro-6.3.1-2017.05-x86_64_aarch64-linux-gnu.git ~/toolchain
export PATH=$HOME/toolchain/bin:$PATH
aarch64-linux-gnu-gcc -v          # 确认能跑
```

> 云主机资源下限：磁盘 ≥ 20G、内存 ≥ 2G（`-j2` 编译）；1G 内存会 OOM，先加 swap：
> ```bash
> sudo fallocate -l 4G /swapfile && sudo chmod 600 /swapfile && sudo mkswap /swapfile && sudo swapon /swapfile
> ```
> 阿里云直连 GitHub 可能很慢：例程用 gitee 镜像（`https://gitee.com/LubanCat/lubancat_rk_code_storage`）；内核只有 GitHub 源，用 `git clone --depth 1` 并在失败时重试，或在本地下 zip 再上传。

#### 步骤 0.2 获取内核源码与例程（0.5 天）

```bash
mkdir -p ~/lubancat-driver && cd ~/lubancat-driver

# 内核：4.19.232 对应 stable-4.19-rk356x 分支
git clone -b stable-4.19-rk356x --depth 1 https://github.com/LubanCat/kernel.git

# 官方例程（驱动书配套代码在 linux_driver/ 下）
git clone --depth 1 https://github.com/LubanCat/lubancat_rk_code_storage.git
# 国内网络可用镜像：https://gitee.com/LubanCat/lubancat_rk_code_storage
```

把例程放到 `kernel/` 同级目录（例程 Makefile 里默认 `KERNEL_DIR=../../kernel/`）：

```bash
mv lubancat_rk_code_storage/linux_driver ~/lubancat-driver/linux_driver
ls ~/lubancat-driver        # 应看到 kernel/ 和 linux_driver/
```

#### 步骤 0.3 完整编译一次内核（1 天，只为验证环境）

```bash
cd ~/lubancat-driver/kernel
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- lubancat2_defconfig
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j$(nproc)
```

成功标志：生成 `arch/arm64/boot/Image`、`arch/arm64/boot/dts/rockchip/rk3568-lubancat-2n-v3.dtb`（你的板子是 V3）。
**本次不烧写**——编译内核的目的只是为模块提供构建树（`Module.symvers` + 头文件）。

#### 步骤 0.4 第一个模块（0.5 天）

```bash
cd ~/lubancat-driver/linux_driver/01_helloworld
make
modinfo helloworld.ko        # 记下 vermagic 字段
scp helloworld.ko cat@192.168.1.8:/home/cat/
```

板端：

```bash
sudo dmesg -C              # 清空日志，便于观察
sudo insmod helloworld.ko
dmesg | tail -5
lsmod | grep hello
sudo rmmod helloworld
```

**验收**：模块加载/卸载各打印一条日志，`lsmod` 能看到，`rmmod` 后 `/sys/module/helloworld` 消失。

> 备选路径（不想装 PC 工具链时）：板端 `sudo apt install linux-headers-4.19.232`，然后 `make -C /lib/modules/$(uname -r)/build M=$PWD modules`。省事，但**大项目仍建议交叉编译**（板子只有 4 核且根分区仅剩 3.7G）。

#### 步骤 0.5 云编译产物怎么上板（阿里云方案的核心）

云上只负责"产出二进制"，共三种同步方式，按需选：

| 方式 | 做法 | 适用 |
|---|---|---|
| **板子主动拉（推荐）** | 板子能上外网，云主机有公网 IP：在**板端**执行 `scp 用户名@云IP:~/lubancat-driver/kernel/arch/arm64/boot/dts/rockchip/overlay/xxx.dtbo /tmp/` | 云主机固定公网 IP 时最省事 |
| 云 → 本机 → 板子 | MobaXterm 的 SFTP 面板两段拖拽（云上 `scp` 到你 PC，再由 PC 传板子） | 云主机没开 SSH 或只有内网 |
| Git 中转 | 云上 commit 到私有仓库，板子 `git pull`；`.ko` 不建议进 Git，用 `.gitignore` 排除 | 想要版本留痕 |

配套习惯：

```bash
# 云上只编你需要的目标，别每次都 make 全量
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j2 dtbs
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- M=~/lubancat-driver/linux_driver/01_helloworld modules

# 产物清单（一次打包带走）
cd ~/lubancat-driver && tar -czf out-$(date +%m%d).tgz \
    kernel/arch/arm64/boot/dts/rockchip/overlay/*.dtbo \
    linux_driver/*/*.ko
```

> 云上**不能**做的事：烧写镜像、串口抓 log、看 `/proc/device-tree`。所以"编"在云上、"验"一定在板上——每次上板都要 `dmesg -C` 后重新加载，确认 vermagic 与 `uname -r` 一致。

---

### 阶段 1 内核模块与字符设备（第 2–4 周）

**目标**：理解"模块生命周期 → 字符设备 → 并发保护 → 定时器"这条主线，写出第一个真正能用的驱动。

#### 步骤 1.1 模块机制（3 天）

- `module_init/module_exit`、`__init/__exit`、`MODULE_LICENSE("GPL")`、`MODULE_AUTHOR`
- 打印：`pr_info/pr_err`、`printk(KERN_INFO ...)`，对照 `dmesg -w` 与 `/proc/sys/kernel/printk` 等级
- 参数：`module_param(n, int, 0644)` → `/sys/module/xxx/parameters/`
- 符号导出：`EXPORT_SYMBOL_GPL` 的用途与风险（A 模块给 B 模块用）

#### 步骤 1.2 字符设备骨架（1 周）

按顺序实现，每步都能跑：

1. 申请设备号：`alloc_chrdev_region()` / `MKDEV()`、`MAJOR/MINOR`
2. 注册 `cdev`：`cdev_init()` + `cdev_add()`；卸载时 `cdev_del()` + `unregister_chrdev_region()`
3. `file_operations`：`.open/.release/.read/.write/.unlocked_ioctl`（4.19 只有 `unlocked_ioctl`，没有 `.ioctl`）
4. 用户态数据交换：`copy_to_user/copy_from_user`（返回"未拷贝字节数"，务必判错）
5. 自动建节点：`class_create()` + `device_create()`（依赖 `systemd-udevd`），或手写 `mknod`（**原理、"是否必须"、替代方案见步骤 1.2a；用户态能看到哪些属性见 1.2b**）
6. 权限：`/etc/udev/rules.d/99-lubancat.rules` 里 `KERNEL=="mychar", MODE="0666"`

**Makefile 模板（通用，后续所有实验复用）**：

```makefile
KERNEL_DIR ?= ../../kernel
ARCH ?= arm64
CROSS_COMPILE ?= aarch64-linux-gnu-
obj-m := mychar.o

all:
	$(MAKE) -C $(KERNEL_DIR) M=$(CURDIR) modules \
	        ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE)
clean:
	$(MAKE) -C $(KERNEL_DIR) M=$(CURDIR) clean
```

#### 步骤 1.2a 设备模型三层：cdev / class+device / devtmpfs+udev（原理）

字符设备"能用"和"好用"是三件事叠起来的（以 `mychar` 为例）：

| 层 | 负责什么 | 代码位置 |
|---|---|---|
| ① 内核路由 | `open("/dev/mychar")` 能否找到你的 `fops` | `alloc_chrdev_region()` + `cdev_add()` |
| ② 设备模型 / sysfs | 设备在 `/sys` 有入口、能挂属性、能上报事件 | `class_create()` + `device_create()` |
| ③ `/dev` 节点 | 节点文件的创建与权限 | devtmpfs（内核建节点）+ udev（定权限、跑规则） |

**`class_create()` 做了什么**

在 `/sys/class/` 下建一个"类"目录（`/sys/class/mychar/`）。"类"是**功能分类**，与物理拓扑无关——对照 `/sys/class/net`、`/sys/class/tty`、`/sys/class/leds` 就明白了。

```c
/* 4.19：owner + 名字；注意 6.4 之后签名变为 class_create(name) */
my_class = class_create(THIS_MODULE, DEV_NAME);
if (IS_ERR(my_class)) {              /* 返回 ERR_PTR，必须这样判错 */
	ret = PTR_ERR(my_class);
	goto err_class;
}
```

**`device_create()` 做了什么**

在类下注册一个具体设备，一次产生三样东西：

1. sysfs 目录 `/sys/class/mychar/mychar/`，自动带 `dev`（内容 `236:0`）、`uevent`、`subsystem`、`power/`；
2. 向用户态发 `KOBJ_ADD` 的 uevent；
3. devtmpfs 建出 `/dev/mychar`，默认权限 `crw-------`（所以 `echo` 要 `sudo tee`）。

```c
my_device = device_create(my_class, NULL, devno, NULL, DEV_NAME);
/*                         类    父设备  设备号 私有数据 节点名 */
```

**`class_create()` 是必须的吗？**

| 目标 | 必须？ | 替代方案 |
|---|---|---|
| 驱动能被 `open/read/write`（功能可用） | ❌ **不必**，`cdev_add()` 已够 | `sudo mknod /dev/mychar c <major> 0` |
| `/dev` 节点自动出现、权限可管 | ✅ | `misc_register()` 内部替你建 |
| 能挂 sysfs 属性（如 `stats`） | ✅ 要拿到 `struct device *` | `debugfs` / `/proc` |
| 能向 udev 上报热插拔事件 | ✅ | 无 |

自己验证"功能层面不必须"：把 `class_create`/`device_create` 两段注释掉，`insmod` 后手动建节点，读写照样工作：

```bash
sudo insmod mychar.ko
sudo mknod /dev/mychar c 236 0     # major 取 dmesg 里打印的值
sudo chmod 666 /dev/mychar
echo hi > /dev/mychar              # 可用
```

但代价明确：`alloc_chrdev_region()` 是**动态分配**，主设备号每次启动可能变（236 → 240），`mknod` 无法固化；没有 `/sys` 入口，属性无处安放；重启后权限丢失。

**更省事的替代：`misc_register()`**（单设备够用，主设备号固定 10，自动出现在 `/sys/class/misc/` 与 `/dev/`）：

```c
static struct miscdevice my_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name  = "mychar",
	.fops  = &my_fops,
};
misc_register(&my_misc);           /* 卸载用 misc_deregister() */
```

**创建与销毁必须对称**

```
创建：alloc_chrdev_region → cdev_add → class_create → device_create
销毁：device_destroy → class_destroy → cdev_del → unregister_chrdev_region
```

错误回退用 `goto err_xxx` 逐级回滚（见 `mychar.c` 的 `err_device / err_class / err_cdev`）。

#### 步骤 1.2b 字符设备的用户态接口地图

一个字符设备在用户态能看到的入口：

| 路径 | 谁创建 | 内容 | 可写 |
|---|---|---|---|
| `/dev/mychar` | devtmpfs + udev | 设备节点 `crw------- 236,0` | 用 read/write/ioctl |
| `/sys/class/mychar/mychar/` | `class_create`+`device_create` | **你的属性**（`stats`）+ 标准属性 | 取决于属性 mode |
| `/sys/devices/virtual/mychar/mychar/` | 同上（**真身**） | 与上一行同一个目录，`/sys/class/...` 只是软链 | 同上 |
| `/sys/dev/char/236:0` | driver core | 按设备号反查设备的软链 | 只读 |
| `/sys/module/mychar/` | 模块加载器 | `parameters/`、`refcnt`、`sections/`、`taint` | `parameters` 可写 |
| `/proc/devices` | 内核 | 字符设备主设备号注册表 | 只读 |

**sysfs 是"同一批设备的不同视角"**，本体都在 `/sys/devices` 下：

```text
/sys/
├── devices/virtual/mychar/mychar/     ← 真身 kobject
│   ├── dev            "236:0"
│   ├── uevent         （可 echo add 重发事件）
│   ├── subsystem -> ../../../../class/mychar
│   ├── power/         control  runtime_status  autosuspend_delay_ms  wakeup
│   └── stats          你自己加的属性
├── class/mychar/mychar -> ../../devices/virtual/mychar/mychar    （软链）
├── dev/char/236:0 -> ../../../devices/virtual/mychar/mychar      （软链）
├── module/mychar/{parameters,refcnt,taint,sections,...}
└── kernel/debug/                      （debugfs，需 mount -t debugfs）
```

**`device_create()` 之后天然就有的标准属性**：`dev`（设备号）、`uevent`（可写，触发 udev 重处理）、`subsystem`（软链）、`driver`（平台设备有）、`power/*`（运行时电源管理）、`modalias`（有驱动时）。

**能自己挂的 7 类属性**

| 想暴露什么 | API | 出现位置 |
|---|---|---|
| 设备级属性（每设备一份） | `DEVICE_ATTR_RO/RW/WO` + `device_create_file()`；或多设备用 `dev_groups` | `/sys/class/<cls>/<dev>/xxx` |
| 类级属性（同类共享） | `CLASS_ATTR_*` + `class_create_file()` | `/sys/class/<cls>/xxx` |
| 驱动级属性 | `DRIVER_ATTR_*` + `driver_create_file()` | `/sys/bus/.../drivers/<drv>/xxx` |
| 模块参数 | `module_param()` | `/sys/module/<mod>/parameters/xxx` |
| 调试接口 | `debugfs_create_file/dir()` | `/sys/kernel/debug/<drv>/xxx` |
| 老式 proc 接口 | `proc_create()` | `/proc/<name>`（新代码不推荐） |
| 非文件接口 | `ioctl` / `mmap` / `poll` / `fasync` | 走 `/dev/<node>` |

**各子系统惯例**：

+ input → `/sys/class/input/` + `/dev/input/eventX`；
+ IIO → `/sys/bus/iio/devices/iio:deviceX/`；
+ hwmon → `/sys/class/hwmon/hwmonX/`；
+ LED → `/sys/class/leds/<name>/`；
+ RTC → `/sys/class/rtc/rtc0/` + `/dev/rtc0`；
+ PWM → `/sys/class/pwm/pwmchipX/pwmY/`；
+ TTY → `/sys/class/tty/ttyS3/`；
+ GPIO → `/dev/gpiochipX` + `/sys/bus/gpio/`。

**设计原则**

| 内容 | 放哪 | 理由 |
|---|---|---|
| 配置项、状态计数（`stats`、`period_ms`） | sysfs | 一值一文件、纯文本、可脚本化 |
| 二进制数据、复杂事务（刷屏、读采样块） | ioctl / read / write | sysfs 不适合大块与二进制 |
| 调试信息（寄存器 dump、内部快照） | debugfs | 不承诺 ABI 稳定 |
| 模块级开关 | `module_param` | 加载时即可配 |

三条铁律：**一个文件只表达一个值**；**读不应有副作用**；**属性名一旦发布就不要改**（用户态脚本会依赖）。

**在板上自查（可直接跑）**

```bash
ls -l /sys/class/mychar/mychar/                       # dev power stats subsystem uevent
ls -i /sys/class/mychar/mychar/stats /sys/devices/virtual/mychar/mychar/stats   # 同一个 inode
ls -l /sys/dev/char/236:0                             # 按设备号反查
ls /sys/module/mychar/ ; cat /sys/module/mychar/refcnt
grep mychar /proc/devices
udevadm info -q all -n /dev/mychar                    # 属性与 udev 规则的来源
echo add | sudo tee /sys/class/mychar/mychar/uevent   # 手动重发事件
```

#### 步骤 1.3 并发与竞争（3 天）

同一驱动里分别用三种方式保护共享变量，然后用两个终端并发读写作对比（**可直接跑的四计数器示例与四个实验见步骤 1.3a**）：

- 原子变量 `atomic_t`（计数器）
- 互斥锁 `mutex`（可睡眠上下文，最常用）
- 自旋锁 `spinlock`（中断上下文 / 极短临界区）
- 补充概念：信号量、`completion`、RCU（读多写少）、内存屏障与 `READ_ONCE/WRITE_ONCE`

**铁律**：中断上下文不能睡眠 → 不能 `mutex_lock`、不能 `kmalloc(GFP_KERNEL)`、不能 `copy_to_user`。

#### 步骤 1.3a 示例：四个计数器对比（race_demo）——亲眼看到"丢更新"

**目标**：同一个驱动里放四个计数器，分别用 **无保护 / 原子变量 / 互斥锁 / 自旋锁**，跑同一组并发压力，用数据证明"竞态"不是理论。

**目录**：`my_drivers/02_race/race_demo.c`（与 `01_mychar` 同级）

> **执行顺序（勿跳步）**：① 写 `race_demo.c` 与 `Makefile` → ② 云上容器 `make` → ③ `scp` 到板子 `/tmp/` → ④ `insmod` → ⑤ 核对节点名与权限（`/dev/<DEV_NAME>`、`crw-------` 需 `sudo`）→ ⑥ 跑实验 1–3（实验 4 可选）→ ⑦ `rmmod` 验证无 oops。
> 本文档只给"跑得通"的路径与实验数据；**错误命令、排查过程、踩坑现象**见同目录《鲁班猫2N (LubanCat-2N) 开发板实战操作与排错全记录.md》**第十章**。

```c
// SPDX-License-Identifier: GPL-2.0
#include <linux/init.h>
#include <linux/module.h>
#include <linux/cdev.h>
#include <linux/fs.h>
#include <linux/device.h>
#include <linux/uaccess.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/atomic.h>
#include <linux/delay.h>

#define DEV_NAME "racedev"
#define WIN_US   50            /* 人为放大竞态窗口（微秒），否则很难观测到 */

static dev_t          devno;
static struct cdev    cdev;
static struct class  *cls;
static struct device *dev;

/* 四个计数器，分别演示四种"保护"方式 */
static unsigned long cnt_plain;                       /* 无保护 */
static atomic_t      cnt_atomic = ATOMIC_INIT(0);     /* 原子变量 */
static unsigned long cnt_mutex;                       /* 受 m_lock 保护 */
static unsigned long cnt_spin;                        /* 受 s_lock 保护 */

static DEFINE_MUTEX(m_lock);
static DEFINE_SPINLOCK(s_lock);

static ssize_t demo_write(struct file *f, const char __user *ub,
			  size_t n, loff_t *ppos)
{
	unsigned long tmp;

	/* ① 无保护：读-改-写 三步不是原子的，中间可被抢走 */
	tmp = cnt_plain;
	udelay(WIN_US);                 /* 放大窗口：模拟"耗时的计算" */
	cnt_plain = tmp + 1;

	/* ② 原子变量：一条指令完成，不会被拆开 */
	atomic_inc(&cnt_atomic);

	/* ③ 互斥锁：临界区可睡眠（这里用 udelay 只为对比，实际可 msleep） */
	mutex_lock(&m_lock);
	tmp = cnt_mutex;
	udelay(WIN_US);
	cnt_mutex = tmp + 1;
	mutex_unlock(&m_lock);

	/* ④ 自旋锁：临界区不可睡眠，只适合极短操作 */
	spin_lock(&s_lock);
	tmp = cnt_spin;
	udelay(WIN_US);                 /* 自旋锁内只能 udelay，绝不能 msleep */
	cnt_spin = tmp + 1;
	spin_unlock(&s_lock);

	return n;
}

static const struct file_operations demo_fops = {
	.owner = THIS_MODULE,
	.write = demo_write,
};

/* /sys/class/racedev/racedev/stats —— 读四个计数 */
static ssize_t stats_show(struct device *d, struct device_attribute *a, char *buf)
{
	return sprintf(buf, "plain=%lu\natomic=%d\nmutex=%lu\nspin=%lu\n",
		       cnt_plain, atomic_read(&cnt_atomic), cnt_mutex, cnt_spin);
}
static DEVICE_ATTR_RO(stats);

/* /sys/class/racedev/racedev/reset —— 清零（写任意内容即可） */
static ssize_t reset_store(struct device *d, struct device_attribute *a,
			   const char *buf, size_t n)
{
	cnt_plain = 0;
	atomic_set(&cnt_atomic, 0);
	mutex_lock(&m_lock); cnt_mutex = 0; mutex_unlock(&m_lock);
	spin_lock(&s_lock);  cnt_spin  = 0; spin_unlock(&s_lock);
	return n;
}
static DEVICE_ATTR_WO(reset);

static int __init racedev_init(void)
{
	int ret;

	ret = alloc_chrdev_region(&devno, 0, 1, DEV_NAME);
	if (ret)
		return ret;

	cdev_init(&cdev, &demo_fops);
	cdev.owner = THIS_MODULE;
	ret = cdev_add(&cdev, devno, 1);
	if (ret)
		goto err_cdev;

	cls = class_create(THIS_MODULE, DEV_NAME);
	if (IS_ERR(cls)) {
		ret = PTR_ERR(cls);
		goto err_class;
	}

	dev = device_create(cls, NULL, devno, NULL, DEV_NAME);
	if (IS_ERR(dev)) {
		ret = PTR_ERR(dev);
		goto err_dev;
	}

	device_create_file(dev, &dev_attr_stats);
	device_create_file(dev, &dev_attr_reset);

	pr_info("%s: ready, major=%d\n", DEV_NAME, MAJOR(devno));
	return 0;

err_dev:
	class_destroy(cls);
err_class:
	cdev_del(&cdev);
err_cdev:
	unregister_chrdev_region(devno, 1);
	return ret;
}

static void __exit racedev_exit(void)
{
	device_remove_file(dev, &dev_attr_reset);
	device_remove_file(dev, &dev_attr_stats);
	device_destroy(cls, devno);
	class_destroy(cls);
	cdev_del(&cdev);
	unregister_chrdev_region(devno, 1);
	pr_info("racedev: exit\n");
}

module_init(racedev_init);
module_exit(racedev_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("LubanCat concurrency demo: plain/atomic/mutex/spinlock");
```

**Makefile**（与 `01_mychar` 同款，只改 `obj-m`）：

```makefile
obj-m := race_demo.o
KERNEL_DIR ?= ../../kernel
ARCH ?= arm64
CROSS_COMPILE ?= aarch64-linux-gnu-

all:
	$(MAKE) -C $(KERNEL_DIR) M=$(CURDIR) modules ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE)
clean:
	$(MAKE) -C $(KERNEL_DIR) M=$(CURDIR) clean
```

> 文件名 `race_demo.c` → 产物 `race_demo.ko`；`DEV_NAME` 是 `racedev` → 节点 `/dev/racedev`、属性 `/sys/class/racedev/racedev/`。
>
> ⚠️ **三个名字别混**：
>
> **文件** `race_demo.ko`（`insmod` 用路径）、
>
> **模块名** `race_demo`（`rmmod`/`lsmod` 用）、
>
> **设备名** `racedev`（`/dev`、`/sys`、`/proc/devices` 用）。
>
> 一旦改了 `DEV_NAME`，后三者全跟着变；`pr_info` 里不要写死名字（用 `%s", DEV_NAME`），否则日志与实际设备名对不上，排查会被带偏。踩坑经过见纪实文档第十章第 4 节 A 组。

**编译与加载**

```bash
# 云上（容器内）
docker exec -it kbuild bash -lc 'cd /work/lubancat-driver/my_drivers/02_race && make'

# 板子上
scp root@<云公网IP>:/root/usercode/lubancat-driver/my_drivers/02_race/race_demo.ko /tmp/
sudo dmesg -C
sudo insmod /tmp/race_demo.ko
dmesg | tail -2                                  # racedev: ready, major=xxx
ls -l /dev/racedev
sudo chmod 666 /dev/racedev                      # 方便普通用户跑测试
cat /sys/class/racedev/racedev/stats             # 四项全 0
```

> **源码与脚本同目录**：`my_drivers/02_race/` 下应有四个文件——`race_demo.c`、`Makefile`、`race_test.sh`、`race_loop.sh`（云上路径 `/root/usercode/lubancat-driver/my_drivers/02_race/`）。脚本**不要只放在板子的 `/tmp`**：重启会清空，也没法进 Git 仓库。取到板上：
>
> ```bash
> scp root@8.148.180.123:/root/usercode/lubancat-driver/my_drivers/02_race/race_test.sh /tmp/
> scp root@8.148.180.123:/root/usercode/lubancat-driver/my_drivers/02_race/race_loop.sh /tmp/
> chmod +x /tmp/race_test.sh /tmp/race_loop.sh
> ```
>
> 反过来，板子上临时写的脚本要回传到云上留底（板子能连云主机）：
>
> ```bash
> scp /tmp/race_test.sh /tmp/race_loop.sh root@<云公网IP>:/root/usercode/lubancat-driver/my_drivers/02_race/
> ```

**测试脚本** `race_test.sh`（放板上，`chmod +x`）

```bash
#!/bin/bash
# 用法：sudo ./race_test.sh [进程数] [每进程次数]
DEV=/dev/racedev
STATS=/sys/class/racedev/racedev/stats
RESET=/sys/class/racedev/racedev/reset
P=${1:-10}
N=${2:-100}
TOTAL=$((P * N))

[ "$(id -u)" -ne 0 ] && { echo "请用 sudo 运行：sudo $0 $*"; exit 1; }

echo 1 > $RESET
echo "并发 $P 进程 × $N 次 = $TOTAL 次写入"

start=$(date +%s%N)
for i in $(seq $P); do
	( for j in $(seq $N); do echo x > $DEV; done ) &
done
wait
end=$(date +%s%N)

echo "--- stats ---"
cat $STATS
echo "--- 期望：四个计数器都应等于 $TOTAL ---"
echo "耗时 $(( (end - start) / 1000000 )) ms"
```

**`race_test.sh` 逐行注解**（改脚本前先对照这张表）

① 头部与三个路径

| 行 | 含义 | 易错点 |
|---|---|---|
| `#!/bin/bash` | 执行 `./race_test.sh` 时内核看这两个字节，改用 `/bin/bash` 解释，**而不是**当前 shell | 写成 `sh race_test.sh` 时它被当注释忽略，`/bin/sh` 在 Debian 上是 `dash`，行为可能与预期不同 |
| `# 用法：...` | 注释，`[进程数]` 的方括号表示可省略 | — |
| `DEV=/dev/racedev` | 字符设备节点，对应源码 `DEV_NAME` | **`=` 两边不能有空格**，否则 bash 把 `DEV` 当命令执行 → `DEV: command not found` |
| `STATS=/sys/class/racedev/racedev/stats` | 三段式：`<class>/<device>/<attribute>`。class 名来自 `class_create(THIS_MODULE, DEV_NAME)`，device 名来自 `device_create(..., DEV_NAME)`，属性名来自 `DEVICE_ATTR_RO(stats)` | 两个 `racedev` 是**同一个字符串出现两次**（类名、设备名），不是笔误 |
| `RESET=/sys/class/racedev/racedev/reset` | 同上是 `DEVICE_ATTR_WO(reset)`，只写不读 | `cat $RESET` 必然失败（`EIO` / `Permission denied`），这是 write-only 属性，不是故障 |

② 参数与总量

| 行 | 含义 | 易错点 |
|---|---|---|
| `P=${1:-10}` | 取第 1 个参数；未设置或为空时用 `10` | `:-` 连"传了空串"也替换，`${1-10}` 只在未设置时替换，两者不同 |
| `N=${2:-100}` | 取第 2 个参数，默认 `100` | 参数是字符串，后面靠算术上下文自动转数字 |
| `TOTAL=$((P * N))` | 算术展开，算出总写入次数（1000） | `$(( ))` 是算术，`$( )` 是命令替换，别混；`(( ))` 里变量名不加 `$` 也行 |

③ root 自检

| 行 | 含义 | 易错点 |
|---|---|---|
| `[ "$(id -u)" -ne 0 ] && { echo ...; exit 1; }` | `id -u` 取 uid（root=0），`-ne` 数值不等比较；非 root 就打印提示并 `exit 1`。`$0` 是脚本路径，`$*` 回显原参数，方便用户直接复制提示里的命令 | ① 引号必须加：`id -u` 万一空输出，`[ -ne 0 ]` 会报 `unary operator expected`；② `{` 后要有空格、`}` 前要有 `;`；③ root 运行时这个 `&&` 整体返回 1，脚本没写 `set -e` 才不受影响 |

④ 清零（起跑前）

| 行 | 含义 | 易错点 |
|---|---|---|
| `echo 1 > $RESET` | 往 `reset` 写一个字符，触发 store 回调把四个计数器清 0。写的内容无所谓，`1` 只是习惯 | 必须放在起跑前：计数器是**累计**的，不清零时绝对值没有意义（同 1.4 的 `tick`） |
| `echo "并发 $P 进程 × $N 次 = $TOTAL 次写入"` | 把本次参数打进日志，便于和 `stats` 对上 | — |

⑤ 计时 + 并发

| 行 | 含义 | 易错点 |
|---|---|---|
| `start=$(date +%s%N)` | epoch 纳秒。`%s` 秒 + `%N` 纳秒部分（GNU coreutils 扩展） | busybox 的 `date` 不认 `%N`，会原样输出字母 `N`，后面算术就废了。自检：`date +%s%N` 应输出 19 位数字 |
| `for i in $(seq $P); do` | `seq 10` 输出 `1..10` 十行，被拆成 10 个词，循环 10 次 | `$(seq ...)` **故意不加引号**：加了会变成单个词 `"1 2 3 …"`，只循环一次。变量 `i` 的值没用到，只当计数器 |
| `( for j in $(seq $N); do echo x > $DEV; done ) &` | 子 shell + 后台：P 个进程同时存在，各自独立写设备，才可能真正并发（多核同时进内核） | ① 去掉圆括号写成 `for j ...; do echo x > $DEV & done`，`&` 只作用于单条 `echo`，会瞬间 fork 出 P×N 个进程，测到的是进程创建开销而不是驱动窗口；② `echo x > $DEV` 每次是 **open + write + close** 三个动作，`WIN_US=50` 的 `udelay` 就在驱动的 `write()` 里，所以一次迭代 ≈ 一次完整往返；③ 写 `x` 而非空串，`echo` 带换行实际写 2 字节，驱动不关心内容 |
| `done` ×2 | 结束内层、外层循环 | — |
| `wait` | 等**所有**后台子进程结束 | 漏掉就会在写还没跑完时读 `stats`，数值必然偏小、计时也不准。`wait $!` 只等最后一个，这里必须是 `wait` |

⑥ 收尾与判读

| 行 | 含义 | 易错点 |
|---|---|---|
| `end=$(date +%s%N)` | 同上，取结束时刻 | — |
| `cat $STATS` | 触发 show 回调，一次输出四个计数器 | 因为前面 `wait` 了，此刻无并发写，读到的是稳定终值 |
| `echo "--- 期望：四个计数器都应等于 $TOTAL ---"` | 提示判读标准 | 三个有锁的必须**恰好** 1000，`plain` 小于 1000 才说明竞态被复现 |
| `echo "耗时 $(( (end - start) / 1000000 )) ms"` | 纳秒差 ÷ 10⁶ = 毫秒（整数除法） | 1000 次写入约 100 ms → 单次约 100 µs 量级 |

**三个必须核对的点**（踩过，记录在纪实文档第十章第 4 节）

1. **三个路径必须和 `DEV_NAME` 完全一致**。本大纲的源码用 `racedev`；若板上源码还是早期写的 `race_dev`，要么改源码重编，要么把这三行改成 `race_dev`（`/dev/race_dev`、`/sys/class/race_dev/race_dev/`）。误配的症状是：`echo 1 > $RESET` 报 `No such file or directory`，`echo x > $DEV` 全部失败，**四个计数器都是 0**——这不是"没复现竞态"，是路径错了。
2. **必须 `sudo`**。`/dev` 节点每次 `insmod` 后重建为 `crw-------`，`/sys` 的 `reset` 也只有 root 可写。不加 sudo 的现象是 1000 次全 `Permission denied`、计数器 0。
3. **脚本只负责压测，不管装载**。`insmod` / `rmmod` 都手动做，因为每次重载都要重新核对节点名和权限。

**循环脚本** `race_loop.sh`（连跑 5 轮，看方差）

```bash
#!/bin/bash
# 用法：sudo ./race_loop.sh [轮数]
ROUNDS=${1:-5}

for k in $(seq $ROUNDS); do
	echo "== 第 $k 轮 =="
	sudo /tmp/race_test.sh 10 100 | grep -E 'plain|atomic|mutex|spin'
done
```

> `race_loop.sh` 三个要点：`ROUNDS=${1:-5}` 同 `P/N` 的默认值写法；`sudo /tmp/race_test.sh 10 100` 里**路径和参数都是写死的**，脚本换了位置要同步改；`grep -E 'plain|atomic|mutex|spin'` 只留四行数据，把标题和耗时行滤掉，方便观察方差（想看耗时就去掉 `| grep`）。
> 若 `seq` 不存在（极简 busybox），把 `$(seq $ROUNDS)` 换成 `1 2 3 4 5`，或 `for ((k=1;k<=ROUNDS;k++))`。
> 一行版（不建文件也能跑）：`for k in 1 2 3 4 5; do echo "== 第 $k 轮 =="; sudo /tmp/race_test.sh 10 100 | grep -E 'plain|atomic|mutex|spin'; done`

**实测环境**（本文所有实测数据均来自这套环境，便于复现对照）：

| 项 | 值 |
|---|---|
| 板卡 | LubanCat-2N **V3**（RK3568，4×Cortex-A55 @2.0GHz） |
| 系统 / 内核 | Debian 10 (buster) / **4.19.232**（`CONFIG_PREEMPT_NONE`，vermagic 无 `preempt`） |
| 驱动编译 | Docker `ubuntu:20.04` 内 gcc 9.4，`WIN_US=50`，`-j1` |
| 测试参数 | 10 进程 × 100 次写入（共 1000 次），连跑 5 轮 |
| 测试时间 | 2026-11-22 下午 |
| 观察方式 | `cat /sys/class/racedev/racedev/stats`，脚本自动 `reset` 后统计 |

**实验 1：并发压力，看谁丢更新**

> **运行前提**：测试脚本必须 `sudo`（写 `/dev` 节点、以及脚本开头往 sysfs 写 `reset` 都需要 root）；每次重新 `insmod` 后节点权限会重置为 `crw-------`。不加 sudo 的具体现象与排查见纪实文档第十章第 4 节 B 组。

```bash
chmod +x /tmp/race_test.sh /tmp/race_loop.sh
sudo /tmp/race_test.sh 10 100
```

预期（4 核 Cortex-A55，`WIN_US=50`）：

| 计数器 | 预期值 | 典型实测 | 结论 |
|---|---|---|---|
| `plain` | **< 1000** | **767**（2026-11-22 实测，10×100，总耗时 107 ms） | 读-改-写被交错，**丢更新 233 次≈23%** |
| `atomic` | 1000 | 1000（实测精确） | 原子加，精确 |
| `mutex` | 1000 | 1000（实测精确） | 互斥，精确 |
| `spin` | 1000 | 1000（实测精确） | 自旋锁，精确 |

> 丢 20%–30% 属典型：窗口 50µs、10 进程抢 4 核，只有"两个 CPU 同时在窗口内"时才丢。把 `WIN_US` 调大到 200，`plain` 通常掉到 500 以下。

为什么 `plain` 会少：

```text
CPU0: tmp = cnt_plain (100) ──────┐
CPU1: tmp = cnt_plain (100) ───┐  │
CPU0: cnt_plain = 101          │  │   ← 两次 +1 只落了一次
CPU1: cnt_plain = 101          │  │
```

**实验 2：连跑 5 次，看"稳定性"**

```bash
sudo /tmp/race_loop.sh 5

# 等价的一行版（不建脚本文件也能跑）
for k in $(seq 5); do echo "== 第 $k 轮 =="; sudo /tmp/race_test.sh 10 100 | grep -E 'plain|atomic|mutex|spin'; done
```

| 计数器 | 5 轮表现 | 实测（2026-11-22，10 进程 ×100 次） |
|---|---|---|
| `plain` | 每轮都不同，且**永远 < 1000** | 712 / 713 / 721 / 735 / 778（跨度 66，丢失率 22%–29%） |
| `atomic` / `mutex` / `spin` | 每轮**恰好 1000**，零波动 | 1000 ×5，完全一致 |

> 结论：竞态不是"必然丢"，而是**概率性丢**——只有两个 CPU 恰好同时在窗口内才丢一次。这正是竞态难查的根源：它能"跑通"大部分时间，只在压力大时偶发出错。有锁的三个计数器方差为 0，说明锁把"不确定"变成了"确定"。

这就是"竞态"的工程定义：**结果依赖执行时序**。

**实验 3：破坏—观察—修复**

- 把 ③ 的 `mutex_lock/unlock` 注释掉（保留 `udelay`）→ 重编重载 → 再跑：`mutex` 也开始小于 1000（证明锁真在起作用）；
- 同样注释 ④ 的 `spin_lock/unlock` → `spin` 也开始丢；
- 恢复代码 → `make` → 重新 `insmod` → 数值回到 1000。

> ⚠️ 只注释 `lock` 不注释 `unlock`（或反过来）会在 `rmmod` 时报 `mutex_destroy() ... busy` 甚至卡死；必须**成对**处理，中间三行（读、`udelay`、写）保留，否则计数器不增长、看不到"丢更新"。
> ⚠️ 重编后 `/dev/racedev` 会被 devtmpfs 重建为 `crw-------`，必须 `sudo` 跑测试脚本（脚本里的 `reset` 也写 `/sys`，同样需要 root）。

实测对照（2026-11-22，10 进程 ×100 次，5 轮）：

| 计数器 | 有锁 | 去掉 mutex 后 | 说明 |
|---|---|---|---|
| `plain` | 712–778 | 708–743 | 本来无保护，一直丢 |
| `atomic` | 1000 ×5 | 1000 ×5 | 原子操作不依赖锁 |
| `mutex` | **1000 ×5** | **690–732** | 掉到与 `plain` 同水平 → 锁确实在起作用 |
| `spin` | 1000 ×5 | 1000 ×5 | 未改动，仍精确 → 变化只来自被去掉的那把锁 |

`mutex` 与 `plain` 的分布几乎重合（丢失率均约 27%），这是"两条路径都变成裸读-改-写"的有力旁证。

恢复 mutex 后实测（同日）：`plain` 726–763，`atomic`/`mutex`/`spin` 均 1000 ×5 —— **有锁 → 去锁 → 恢复**三段闭环成立。

| 阶段 | `plain` | `atomic` | `mutex` | `spin` |
|---|---|---|---|---|
| 有锁 | 712–778 | 1000 | **1000** | 1000 |
| 去掉 mutex | 708–743 | 1000 | **690–732** | 1000 |
| 恢复 mutex | 726–763 | 1000 | **1000** | 1000 |

**实验 4（可选）：故意在自旋锁里睡眠**

把 ④ 改成：

```c
spin_lock(&s_lock);
tmp = cnt_spin;
msleep(10);              /* ← 故意犯错 */
cnt_spin = tmp + 1;
spin_unlock(&s_lock);
```

加载后随便写一次设备，`dmesg` 会出现：

```text
BUG: sleeping function called from invalid context at kernel/locking/mutex.c:...
in_atomic(): 1, irqs_disabled(): 0, non_block: 0, pid: ..., name: sh
Call Trace: ...
```

看到 `in_atomic(): 1` 就说明"在不该睡的地方睡了"。做完把 `msleep` 改回 `udelay`、重编重载。

⚠️ 这一步会给内核打 taint（`cat /proc/sys/kernel/tainted` 非 0），不影响功能，但别在生产板上玩。

**四种原语怎么选**

| 原语 | 能睡眠 | 典型场景 | 代价 |
|---|---|---|---|
| `atomic_inc` / `atomic_read` | ❌ | 计数器、标志位（单变量） | 极低 |
| `mutex_lock` | ✅ | 临界区里有 `copy_to_user`、`kmalloc(GFP_KERNEL)`、`msleep` | 中（有睡眠/唤醒） |
| `spin_lock` | ❌ | 中断上下文、极短临界区（几行赋值） | 忙等 |
| `spin_lock_irqsave` | ❌ | 同一数据也会被中断处理函数访问 | 同上，另关本 CPU 中断 |
| `semaphore` | ✅ | 需要"计数"语义（多个持有者） | 同 mutex |
| `completion` | ✅ | 等"某事件发生"，不保护数据 | 轻 |
| RCU | ❌ 读者不阻塞 | 读多写少（链表遍历、路由表） | 需 copy-update |

选择顺序：**能用原子变量就别用锁** → 需要睡眠用 mutex → 中断里只能 spinlock（且必须 `_irqsave`）→ 只是等事件用 completion → 读极多写极少用 RCU。

**验收清单**

- [ ] `stats` 四个计数器都能读
- [ ] `plain` 明显 < 总数，且每轮波动
- [ ] `atomic` / `mutex` / `spin` 每轮**恰好**等于总数
- [ ] 注释掉任一把锁，对应计数器立刻开始丢更新
- [ ] （可选）自旋锁里 `msleep` 触发 `BUG: sleeping function called from invalid context`
- [ ] `rmmod` 后无 oops，`/dev/racedev` 消失

**思考题**

1. 把 `WIN_US` 设成 0 再跑 100 次，`plain` 还会丢吗？为什么（4 核对齐、编译器优化、指令乱序）？
2. 若中断处理函数也改 `cnt_spin`，为什么必须 `spin_lock_irqsave` 而不是 `spin_lock`？
3. `atomic_inc` 能保证"两个变量同时更新"的一致性吗？（不能——需要锁或 `cmpxchg` 循环）

#### 步骤 1.4 定时器与内核线程（3 天）

- `timer_setup(&t, cb, 0)` + `mod_timer()` / `del_timer_sync()`（4.19 已废弃 `init_timer`+`setup_timer`）
- `jiffies` 与 `msecs_to_jiffies()`；回调在软中断上下文，不能睡眠
- 需要睡眠的周期任务用 `kthread_run()`；任务卸载用工作队列 `schedule_work()`

**验收物**：`sys_led` 驱动 —— `/dev/sys_led` 支持 `write` 开关灯、`read` 回读状态、`ioctl` 设置闪烁频率（定时器实现），全程互斥锁保护，`rmmod` 无 oops。

#### 步骤 1.4a 示例：定时器 + ioctl 的 `sys_led`（可跑）

**目录**：`my_drivers/03_sys_led/`，含 `sys_led.c`、`Makefile`、`ledctl.c`（用户态测试程序）

**对外接口**

| 接口 | 用法 | 说明 |
|---|---|---|
| `/dev/sys_led` write | `echo 1 > /dev/sys_led` | 开/关灯（`kstrtobool_from_user` 解析） |
| `/dev/sys_led` read | `cat /dev/sys_led` | 回读 `"1\n"`/`"0\n"` |
| ioctl `SYS_LED_SET_PERIOD` | `ledctl 200` | 设闪烁周期（ms），`0` = 停止 |
| `/sys/class/sys_led/sys_led/tick` | `cat` | 定时器累计触发次数（只读） |
| `/sys/class/sys_led/sys_led/period` | `cat` | **当前生效周期（只读回读点，排查必备）** |

**关键实现要点**（完整代码见仓库 `my_drivers/03_sys_led/sys_led.c`）

① 锁必须用 `spinlock`，不能用 `mutex`（回调在软中断上下文）：

```c
static DEFINE_SPINLOCK(s_lock);
static bool          led_on;
static unsigned long tick;
static unsigned long period_ms = DEFAULT_MS;
```

② 回调：先更新状态并**在锁内取当前周期**，再续期：

```c
static void sys_led_timer_fn(struct timer_list *t)
{
	unsigned long flags, period;

	spin_lock_irqsave(&s_lock, flags);
	led_on = !led_on;
	tick++;
	period = period_ms;                  /* 必须在锁内读 */
	spin_unlock_irqrestore(&s_lock, flags);

	mod_timer(&my_timer, jiffies + msecs_to_jiffies(period));  /* 用变量，不能写死常量 */
}
```

③ ioctl：**校验 → 停或改 → 重新武装**，且必须真的写入全局变量：

```c
	case SYS_LED_SET_PERIOD:
		if (copy_from_user(&ms, (int __user *)arg, sizeof(ms)))
			return -EFAULT;
		if (ms != 0 && ms < MIN_MS)
			return -EINVAL;

		if (ms == 0) {
			del_timer_sync(&my_timer);
			return 0;
		}

		spin_lock_irqsave(&s_lock, flags);
		period_ms = ms;                  /* ← 少这一行就会"设置成功但不生效" */
		period = period_ms;
		spin_unlock_irqrestore(&s_lock, flags);

		mod_timer(&my_timer, jiffies + msecs_to_jiffies(period));
		return 0;
```

④ `read` 不能在持锁时 `copy_to_user`（可能睡眠）：

```c
	spin_lock_irqsave(&s_lock, flags);
	on = led_on;                         /* 锁内只取值 */
	spin_unlock_irqrestore(&s_lock, flags);

	buf[0] = on ? '1' : '0';
	buf[1] = '\n';
	if (copy_to_user(ub, buf, 2))        /* 放锁后再拷贝 */
		return -EFAULT;
	*ppos += 2;
	return 2;
```

⑤ 卸载：`del_timer_sync()` 必须是第一行，否则 `rmmod` 后内核崩溃（实测为 panic 级，见纪实第十章第 5 节 D 组）：

```c
static void __exit sys_led_exit(void)
{
	del_timer_sync(&my_timer);           /* ← 第一行 */
	device_remove_file(dev, &dev_attr_period);
	device_remove_file(dev, &dev_attr_tick);
	device_destroy(cls, devno);
	class_destroy(cls);
	cdev_del(&cdev);
	unregister_chrdev_region(devno, 1);
	pr_info("%s: exit\n", DEV_NAME);
}
```

**用户态测试程序 `ledctl.c`**（板子上 `gcc -o ledctl ledctl.c`）

```c
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>

#define SYS_LED_MAGIC       'L'
#define SYS_LED_SET_PERIOD  _IOW(SYS_LED_MAGIC, 1, int)

int main(int argc, char **argv)
{
	int fd, ms;

	if (argc != 2) {
		fprintf(stderr, "usage: %s <period_ms>  (0 = stop)\n", argv[0]);
		return 1;
	}
	ms = atoi(argv[1]);

	fd = open("/dev/sys_led", O_RDWR);
	if (fd < 0) { perror("open"); return 1; }

	if (ioctl(fd, SYS_LED_SET_PERIOD, &ms) < 0) {
		perror("ioctl");
		close(fd);
		return 1;
	}
	printf("period set to %d ms\n", ms);
	close(fd);
	return 0;
}
```

**执行顺序（勿跳步）**

1. 云上容器 `make` → 产出 `sys_led.ko`；
2. `scp` 到板子 `/tmp/`（`/tmp` 是 tmpfs，重启即清空，源码不要只放板子）；
3. `insmod` → 核对 `/sys/class/sys_led/sys_led/dev` 与 `/dev/sys_led`；
4. 板上传 `ledctl.c` 并 `gcc` 编译；
5. 跑实验 1–3；
6. `rmmod` 验证无 oops。

```bash
# 云上
docker exec -it kbuild bash -lc 'cd /work/lubancat-driver/my_drivers/03_sys_led && make'

# 板上
scp root@<云公网IP>:/root/usercode/lubancat-driver/my_drivers/03_sys_led/{sys_led.ko,ledctl.c} /tmp/
gcc -o /tmp/ledctl /tmp/ledctl.c
sudo dmesg -C
sudo insmod /tmp/sys_led.ko
dmesg | tail -2                                  # sys_led: ready ...
cat /sys/class/sys_led/sys_led/period            # 1000
```

**实验 1：周期生效性（最关键，必须用 `period` 回读确认）**

```bash
for ms in 100 200 500 1000; do
	sudo /tmp/ledctl $ms
	p=$(cat /sys/class/sys_led/sys_led/period)
	a=$(cat /sys/class/sys_led/sys_led/tick); sleep 10
	b=$(cat /sys/class/sys_led/sys_led/tick)
	echo "设定 ${ms}ms → period=${p} → 10 秒 $((b-a)) 次（理论 $((10000/ms))）"
done
```

| 设定 | `period` 应显示 | 10 秒理论次数 | 实测 |
|---|---|---|---|
| 100 ms | 100 | ≈100 | （待补） |
| 200 ms | 200 | ≈50 | **3 秒 +15（精确，2026-11-22）** |
| 500 ms | 500 | ≈20 | （待补） |
| 1000 ms | 1000 | ≈10 | 10 秒 +10（实测） |

判读三条：`period` 必须等于设定值；次数接近理论值（允许 ±1 的相位误差）；`period` 没变说明参数没进驱动。

**实验 2：停止与恢复**

```bash
sudo /tmp/ledctl 0
a=$(cat /sys/class/sys_led/sys_led/tick); sleep 3
b=$(cat /sys/class/sys_led/sys_led/tick)
echo "停止后 3 秒 +$((b-a))（应为 0）"

sudo /tmp/ledctl 200
a=$(cat /sys/class/sys_led/sys_led/tick); sleep 3
b=$(cat /sys/class/sys_led/sys_led/tick)
echo "恢复 200ms 后 3 秒 +$((b-a))（应 ≈15）"
```

> 注意：`tick` 是**只增不减**的累计值，`ledctl 0` 只让它**停止增长**，不会归零。

**实验 3：漏掉 `del_timer_sync` 的后果（危险，建议接串口做）**

1. 注释 `sys_led_exit()` 里的 `del_timer_sync(&my_timer);`；
2. 重编、`insmod`、`ledctl 100`（周期短，回调几乎总在跑）、`sleep 2`、`rmmod`；
3. 观察：串口/`dmesg` 出现 `Unable to handle kernel paging request` → `Call trace: sys_led_timer_fn` → **`Kernel panic - not syncing: Fatal exception in interrupt`**；
4. 外部表现：**SSH 立即断开、板子失联、需断电重启**（本项目实测如此）；
5. 恢复代码 → 重编重载 → 确认 `rmmod` 干净。

⚠️ 这个实验会**整机崩溃**，且 SSH 断线会丢失现场。**必须在串口控制台（1500000 8N1）下做**，否则你只能看到"断了"，拿不到 oops 文本。

**验收清单**

- [ ] `tick` 按设定周期增长（四档可验）
- [ ] `period` 回读与设定一致
- [ ] `write`/`read` 值一致
- [ ] `ledctl 0` 后 `tick` 停止增长
- [ ] `rmmod` 后 `/dev/sys_led`、`/sys/class/sys_led` 消失，`dmesg` 无 oops
- [ ] （实验 3）观察到 panic 级后果，并已恢复代码

> 本节的排错过程（变量遮蔽、旧 `.ko`、只读未写、panic）见纪实文档第十章第 5 节；**不要**在这里重复踩一遍。

---

### 阶段 2 设备模型 / 设备树 / 中断（第 5–7 周）

**目标**：把"硬编码"驱动重构成"设备树描述 + platform 驱动"，并接上中断。这是**分水岭**，从这里开始才叫 Linux 驱动开发。

#### 步骤 2.1 设备模型（3 天）

- 总线 / 设备 / 驱动三者的匹配过程；`kobject`、`kset`、`sysfs` 自动生成
- 属性文件：`DEVICE_ATTR_RW()` / `attribute_group`，`/sys/...` 下读写即调回调
- 设备号与 `/dev` 的对应关系（`cat /proc/devices`）

#### 步骤 2.2 设备树：概念、语法、在本板验证（1 周）

##### 2.2.1 先解决"为什么要有它"

- 2011 年之前，ARM 每块板子在内核里都有一份 C 文件（`arch/arm/mach-*/board-*.c`），用代码 `platform_device_register()` 写死"我有哪些外设、寄存器地址是多少、中断号是几"。结果一块板几百行 C，内核里堆了几千个板级文件，改一行就要重编整个 arch。
- 2011 年 Linus 在 ARM 峰会上公开吐槽这件事，此后 ARM 统一要求：**硬件描述从 C 代码搬出去，变成数据**，由 bootloader 在启动时交给内核。
- 分工一句话：**代码描述"怎么做"（driver），数据描述"有什么、接在哪"（device tree）**。同一份 `Image` + 不同 `.dtb` = 不同板子。
- 为什么上一阶段不需要它：`mychar` 是纯软件设备，没有任何硬件参数。一旦驱动要碰 GPIO、寄存器地址、中断号，这些数字**必须**来自设备树，否则驱动就绑死在一块板子上。

**机制与配置分离：一句"驱动是类，dts 是对象"**

这是设备树真正的价值所在，也是判断"该改哪边"的依据：

| 层 | 内容 | 变化频率 |
|---|---|---|
| **`.ko`（驱动）** | "怎么操作这类设备"：取 GPIO、注册中断、消抖、读写寄存器 | 低，一类设备一份 |
| **`.dts`/`.dtbo`（描述）** | "这块板上的这个实例长什么样"：哪个引脚、什么极性、什么地址、几个节点 | 高，换板/换接法就变 |

几个本课程里已经验证过的例子：

- **换引脚**（2.5：`GPIO3_C2` → `GPIO1_B0`）：只改 dts 三处（`key-gpios` 的 bank/pin、`rockchip,pins` 的 `RK_PB0`、pinctrl 组），`labkey.c` 一行没动。
- **加实例**（2.3 实验 6）：一份 `labdev` 驱动 + dts 里两个节点 → 两个 `/dev/labdevN`、两份独立数据。实例数由 dts 决定。
- **改极性**（2.4/2.5）：`GPIO_ACTIVE_LOW` ↔ `HIGH` 只改 dts；只要驱动用逻辑值（`gpiod_get_value` 已把 ACTIVE_LOW 取反），行为自动跟着变。

**"改什么 → 动哪里"对照表**：

| 变化 | 动 dts | 动驱动 | 说明 |
|---|---|---|---|
| 换引脚、换 bank | ✅ | ❌ | 属性里的 `<&gpioX n>` 与 `rockchip,pins` 两处要对齐 |
| 换 I2C 从机地址 | ✅ | ❌ | `reg = <0x3c>` |
| 改极性（ACTIVE_HIGH/LOW） | ✅ | ❌ | 前提是驱动用逻辑值，而非写死 0/1 |
| 加第二个同类实例 | ✅ | ❌ | 同一 `compatible`，多节点 = 多实例 |
| 调整消抖时长 | ✅（若写成属性） | 需驱动支持该属性 | 例：`debounce-ms = <50>;` + `of_property_read_u32()` |
| 换同协议的芯片型号（寄存器不同） | ✅（compatible 变） | ✅（加 `.data` 分支） | 一个 ko 覆盖多个版本，见下 |
| 换接口类型（GPIO → I2C） | ✅ | ✅ 整个重写 | 机制不同，不可能靠改 dts 通吃 |

**三个"ko 完全不动"不成立的边界**：

1. **同类设备的变种**——寄存器布局不同时，靠 `of_device_id.data` 分支，仍是同一个 ko：

   ```c
   static const struct of_device_id foo_match[] = {
       { .compatible = "vendor,foo-v1", .data = &foo_v1_ops },
       { .compatible = "vendor,foo-v2", .data = &foo_v2_ops },
       { }
   };
   ```

2. **行为差异要靠属性参数化**——把"整机差异"（极性、消抖时长、通道数）写进 dts，驱动读属性；写死在驱动里的数字，换板就要重编。
3. **换"类"必须换驱动**——按键是 GPIO 中断类、SSD1306 是 I2C 类、DHT11 是单总线类，机制不同。

> 还有一类设备**不靠 dts 描述**：PCI、USB 这类可自枚举总线，插上就能发现，驱动靠 vendor/product ID 匹配。设备树管的是"不可探测"的片上外设与板级连线——这正是它存在的理由。


##### 2.2.2 四种文件与一条编译链

| 文件 | 是什么 | 谁产生 | 说明 |
|---|---|---|---|
| `.dts` | Device Tree Source，板级描述（文本） | 人写 | 一棵完整树的"入口" |
| `.dtsi` | 被 `#include` 的公共片段（SoC 级、板级共性） | 人写 | 不单独编译，纯文本包含 |
| `.dtb` | Device Tree Blob，`dtc` 编出的二进制 FDT | 编译器 | 给 bootloader 用，板上就是它 |
| `.dtbo` | Device Tree Overlay Blob，补丁 | 编译器 | 启动时或运行时叠加到 dtb 上 |

- 正编：`dtc -I dts -O dtb -o x.dtb x.dts`（`make dtbs` 已封装）
- 反编：`dtc -I dtb -O dts -o x.dts x.dtb`，**板上没有源码也能还原成文本**
- 关键认知：dtb 里全是二进制（属性名是字符串表、值是原始字节），**用编辑器改不了**，必须改 dts 重编。

本板这条链（文件名已 ls 确认）：

```text
rk3568.dtsi                        ← SoC 级：所有控制器节点，绝大多数默认 disabled
   └─ #include → rk3568-lubancat-2n-v2.dts    ← 板级 v2：把用到的控制器改 okay，加板载器件
        └─ #include → rk3568-lubancat-2n-v3.dts ← V3 只有几十行差异
             └─ dtc → rk3568-lubancat-2n-v3.dtb → 板上 /boot/dtb/
```

##### 2.2.3 从 dtb 到 probe：内核里发生的 5 步

1. BootROM → U-Boot/SPL 把 `Image`、`.dtb`、`initrd` 读进内存，跳转时按 arm64 约定 **`x0` = dtb 的物理地址**。
2. 内核 `setup_arch()` → `unflatten_device_tree()` 把线性 FDT 展开成内存树：每个节点一个 `struct device_node`，每条属性一个 `struct property`。
3. `of_platform_default_populate()` 遍历根节点下的子节点，凡是有 `compatible` 的，创建 `struct platform_device`（设备名形如 `fe660000.serial`）。
4. 挂到 platform 总线，与所有 `platform_driver` 的 `of_match_table` 逐条比对 `compatible` 字符串。
5. 命中 → 调 `probe(struct platform_device *pdev)`，`pdev->dev.of_node` 就是那个节点，后续 `of_*` / `devm_*` 全从它取参数。

两个直接推论（决定了后面所有排错思路）：

- **驱动不"读文件"，它在内存树里查。** dtb 里没有这个节点 → `probe` 根本不调用，而且**不报任何错**，`dmesg` 干干净净。这就是绝大多数"驱动没反应"的真正原因。
- 节点名 `uart2` 只是给人看的标签，**匹配只认 `compatible`**。

##### 2.2.3a 除了 dts，设备还能从哪来（四种来源，别混）

2.2.3 讲的是"dts 节点 → `platform_device`"这一条路。但内核里**设备有四种来源**——读到后面会发现"有的实验没写 dts 也能跑"，原因就在这里。分清这张表，才不会把"没写 dts"误当成"不需要 dts"。

**dts 描述的是"硬件事实"**：从软件里推不出来、且硬编码就会绑死一块板的东西。

| 硬件事实 | 例子 | 不写进 dts 的后果 |
|---|---|---|
| 寄存器基址/长度 | `reg = <0x0 0xfe660000 0x0 0x100>` | 换块板全错 |
| 中断号与触发方式 | `interrupts = <GIC_SPI 118 IRQ_TYPE_LEVEL_HIGH>` | 中断永远不来 |
| GPIO 引脚 + 电气属性 | `gpios = <&gpio1 1 GPIO_ACTIVE_HIGH>` | 引脚号硬编码，板子一改就废 |
| **I2C 从机地址** | `reg = <0x3c>` | 不知道该跟谁说话 |
| SPI 片选 | 子节点 `reg = <0>` | 同一总线多设备会打架 |
| 时钟/电源域依赖 | `clocks = <&cru SCLK_UART2>` | probe 拿不到时钟（`-EPROBE_DEFER`） |

**四条创建设备的路径**：

| 设备从哪来 | 谁创建 | 要 dts 吗 | 本项目哪次用过 |
|---|---|---|---|
| **dts 节点 → `platform_device`** | 开机 `of_platform_default_populate()` 遍历树 | **要** | 2.x 全部：`labdrv`、`labdev`、`labkey`、`lab_gpio` |
| **dts 子节点 → `i2c_client` / `spi_device`** | 总线子系统按父节点遍历创建 | **要**（父总线本身也要 dts 打开） | 3.2.7 的 A 路径：`&i2c3 { oled@3c { … } }` |
| **sysfs 注入 → `i2c_client`** | `echo labssd 0x3c > /sys/bus/i2c/devices/i2c-3/new_device` | **不要**（但父总线仍要靠 dts 打开） | 3.2.7 的 B 路径（本次实测走这条） |
| **纯代码创建** | 驱动自己 `alloc` 一个设备对象 | **不要** | 3.1.11 的虚拟 input 设备（`input_allocate_device()`）、各种 `misc` 设备 |

**为什么第二章的实验全都必须 dts**

因为 2.x 的对象**全是硬件事实**：GPIO 引脚、中断号、pinctrl 复用、regulator。写死在 C 里就等于把驱动绑死在一块板上——这正是 2.2.1 讲的"2011 年之前 ARM 的困境"。所以 2.x 的中心任务就是**把硬件描述搬进数据**，不写 dts 这个实验根本做不了。

**为什么第三章可以先绕开**

因为 3.x 的中心任务换了：**练子系统框架，不练板级接线**。

- 3.1.11 的 `08_inkey`：虚拟 input 设备，**没有任何硬件事实**（无寄存器、无引脚、无中断），`input_allocate_device()` 就够。用它把"能力位 / report / sync / evdev 交付"这些**与硬件无关**的契约先验证干净；
- 3.2 的 `new_device`：把"从机地址"这个硬件事实从 dts **挪到了命令行参数**——**事实没有消失，只是换了入口**。

但注意：3.1 主线（`lab-key` 节点加 `linux,code`）和 3.2.7 的 A 路径（`oled@3c` 节点）**仍然是 dts**。绕开的只有"纯软件验证"和"临时调驱动"这两步。

**绕开的代价**（所以它只能用于学习和调试）：

| 绕开的做法 | 代价 |
|---|---|
| 虚拟 input 设备 | 终究要接真实按键；真按键仍要 dts（键码 `linux,code` 属板级约定） |
| `new_device` 实例化 | **重启后设备消失**、没有 udev 自动加载、换板要手动敲命令；不能作为产品形态 |
| 代码里写死参数 | 换一块板就要改代码、重编，正是设备树要消灭的做法 |

**一个类比**：`new_device` 和 2.2.9 讲的 **configfs overlay** 是同一类东西——**运行时的"硬件事实注入入口"**。区别只在 4.19 是否提供：i2c 的 `new_device` **有**，device tree 的 configfs **没有**（v4.20 才加），所以一个能免重启、一个只能改 uEnv 重启。

**一句话**：**dts 管"有什么、在哪"，驱动管"怎么用"。** 硬件事实最终必须由 dts 或等价机制提供；而"设备对象"可以由 dts、sysfs 或代码创建。2.x 练前者（必须 dts），3.x 练后者（可以先绕开），最后都要回到 dts。
##### 2.2.4 语法骨架（最小可用，带注释）

```dts
/dts-v1/;                            /* 必须是最前面（注释除外）的声明 */
/memreserve/ 0x10000000 0x100000;    /* 可选：保留内存，告诉内核别用 */

#include "rk3568.dtsi"               /* C 预处理器的文本包含，不是"继承" */
#include <dt-bindings/gpio/gpio.h>   /* 只为拿 GPIO_ACTIVE_HIGH 这类宏 */

/ {                                  /* 根节点，整棵树只有一个 */
	model = "EmbedFire LubanCat-2N-V3";                      /* 人能读的型号 */
	compatible = "embedfire,lubancat-2n-v3", "rockchip,rk3568"; /* 机器匹配，从具体到通用 */
	#address-cells = <2>;            /* 子节点 reg 里"地址"占几个 32 位 cell */
	#size-cells = <2>;               /* 子节点 reg 里"长度"占几个 32 位 cell */

	chosen {                         /* 不是硬件节点，专门用来给内核传参 */
		bootargs = "console=ttyFIQ0 root=/dev/mmcblk0p6 rw";
	};

	memory@0 {
		device_type = "memory";
		reg = <0x0 0x0 0x0 0xf0000000>;   /* 起始 0x0_00000000，长度 0x0_f0000000 */
	};

	aliases {                        /* 稳定别名，/dev 编号依赖它 */
		serial2 = &uart2;
	};

	uart2: serial@fe660000 {         /* "uart2:" 是 label，供 &uart2 引用 */
		compatible = "rockchip,rk3568-uart", "snps,dw-apb-uart";
		reg = <0x0 0xfe660000 0x0 0x100>;
		interrupts = <GIC_SPI 118 IRQ_TYPE_LEVEL_HIGH>;
		clocks = <&cru SCLK_UART2>, <&cru PCLK_UART2>;
		clock-names = "baudclk", "apb_pclk";
		status = "okay";
	};
};
```

六种属性值，必须能一眼分清：

| 写法 | 类型 | C 侧读法 | 例子 |
|---|---|---|---|
| `prop;` | 空值（bool true） | `of_property_read_bool()` | `gpio-controller;` |
| `prop = <1 2 3>;` | 32 位 cell 数组 | `of_property_read_u32_array()` | `#gpio-cells = <2>;` |
| `prop = <0x0 0xfe660000>;` | 64 位值（两 cell 拼成） | `of_property_read_u64()` | `reg` 的地址段 |
| `prop = "a", "b";` | 字符串 / 字符串列表 | `of_property_read_string()` | `compatible`、`clock-names` |
| `prop = [00 11 22];` | 字节数组 | `of_property_read_u8_array()` | MAC 地址 |
| `prop = <&other 1 2>, "x";` | 混合（phandle + 参数 + 字符串） | 分段取 | `gpios`、`dmas` |

##### 2.2.4a 三个开头行：`/dts-v1/`、`/plugin/`、`#include`

写 dts 时最容易照抄而不理解的就是这几行。它们管三件不同的事：

| 行 | 谁需要 | 作用 | 漏了会怎样 |
|---|---|---|---|
| `/dts-v1/;` | **所有** dts（主树、overlay、dtsi 都算） | 声明语法版本 v1 | 语法错误，`dtc` 直接编不过 |
| `/plugin/;` | **只有 overlay** | 允许引用外部 label，生成 `__fixups__` / `__local_fixups__` | `ERROR (phandle_references): Reference to non-existent node or label "gpio1"` |
| `#include <dt-bindings/...>` | **用了宏才需要** | 引入 `GPIO_ACTIVE_LOW`、`RK_PC2` 这类宏 | 宏名被当成普通标识符，`dtc` 报未知 |

**一句话区分**：`/dts-v1/;` 说的是"文件格式"，`/plugin/;` 说的是"文件性质（补丁）"。

**`/ { }` 就是根节点**。一个文件里可以出现多次（厂商 dts 常分段写），它们**合并到同一个根**；根节点没有名字，`/` 是它的特殊写法。

**`#include` 的头文件从哪来**——它不在你的工程目录里，在内核树里，靠 cpp 的 `-I` 找到：

| 写法 | 搜索范围 |
|---|---|
| `#include <dt-bindings/gpio/gpio.h>`（尖括号） | **只**搜 `-I` 指定的目录 |
| `#include "rk3568.dtsi"`（双引号） | 先搜当前文件所在目录，再搜 `-I` |

所以编译 overlay 时 cpp 必须带上：

```bash
cpp -nostdinc \
    -I ~/lubancat/kernel/include \
    -I ~/lubancat/kernel/arch/arm64/include \
    -undef -D__DTS__ -x assembler-with-cpp \
    -o /tmp/lab_key.pre.dts lab_key.dts
```

- `-I`：加一条搜索路径，`<dt-bindings/gpio/gpio.h>` 才能解析成 `~/lubancat/kernel/include/dt-bindings/gpio/gpio.h`
- `-nostdinc`：**禁用** `/usr/include` 等系统目录，避免误匹配宿主机上同名/不同版本的头

**两段式编译**（`dtc` 没有预处理器，看到 `#include` 只会报语法错）：

```text
lab_key.dts ──cpp（-I 内核 include）──► /tmp/lab_key.pre.dts ──dtc -@──► lab_key.dtbo
                    ↑ 展开 #include 与宏                ↑ 只认纯 dts 语法
```

**用宏还是写数字**：两者等价，但没有 include 时只能写数字。

| 用宏（推荐） | 写数字 | 数字含义 |
|---|---|---|
| `<&gpio3 18 GPIO_ACTIVE_LOW>` | `<&gpio3 18 1>` | `GPIO_ACTIVE_LOW` = 1 |
| `<3 RK_PC2 RK_FUNC_GPIO &pcfg_pull_up>` | `<3 18 0 &pcfg_pull_up>` | `RK_PC2` = 18、`RK_FUNC_GPIO` = 0 |

写数字的好处是 dts 里没有 `#include`，`dtc` 一条命令就能编（`lab_hello.dts` 就是这种）；代价是过两周自己都看不懂那个 `1` 和 `0`。**建议用宏**——内核对 dts 的通用做法，且不受内核版本细节影响。

> 注意 `&pcfg_pull_up` **不是宏，是 label**，指向 `rk3568.dtsi` 里的节点，靠主 dtb 的符号表解析，**不需要 include**。真正需要 include 的只有 `RK_*`、`GPIO_ACTIVE_*` 这类宏。

**验证 include 到底从哪读的**（排查“头文件找不到”最直接）：

```bash
cpp -nostdinc -I ~/lubancat/kernel/include -I ~/lubancat/kernel/arch/arm64/include \
    -undef -D__DTS__ -x assembler-with-cpp -H -o /dev/null lab_key.dts 2>&1 | head
# 会逐行打印每个被 include 的文件路径

cpp -nostdinc -I ~/lubancat/kernel/include -M lab_key.dts    # 另一种：列依赖清单
```

##### 2.2.5 六个必须吃透的概念

**(1) `compatible` —— 匹配的唯一钥匙。**
`"embedfire,lubancat-2n-v3", "rockchip,rk3568"` 从左到右**由具体到通用**。驱动写 `.compatible = "rockchip,rk3568-uart"` 能匹配到 uart2 的第二段。字符串必须**逐字符相同**（大小写、逗号、连字符错一个都不行），写错不报错，只是永远不 probe。

**(2) `reg` + `#address-cells`/`#size-cells` —— 最反直觉的一组。**

**先答"`reg` 是什么"：名字来自 register，指设备在父总线地址空间里占用的一段窗口，每一项是 `(首地址, 长度)`。** 它是驱动拿到物理地址的唯一来源：内核用 `of_address_to_resource()` 把 `reg` 翻译成 `struct resource`，驱动再 `devm_ioremap_resource()` + `readl/writel` 访问。

`reg` 里"地址"的含义**随父总线而变**（最容易被忽略的一点）：

| 父节点 | `reg` 里的"地址"指什么 | 本板例子 |
|---|---|---|
| 根 `/`（内存映射总线） | 物理地址 | `uart2`：`<0x0 0xfe660000 0x0 0x100>` |
| `i2c5` | I2C 从机地址（7 位） | `xl9535@21`：`<0x21>` |
| `spi*` | 片选号（chip select） | SPI 从设备通常写 `<0>` |
| `cpus` | MPIDR（CPU 核编号） | `cpu@100`：`<0x0 0x100>` |

所以严格说法是"**我在父总线上的地址**"，不是"物理地址"。

一个设备可以有**多个窗口**，用 `reg-names` 命名（下面两例都是本板 `rk3568.dtsi` 实测）：

```dts
vop: vop@fe040000 {
	reg = <0x0 0xfe040000 0x0 0x3000>, <0x0 0xfe044000 0x0 0x1000>;
	reg-names = "regs", "gamma_lut";
};

pcie2x1: pcie@fe260000 {
	reg = <0x3 0xc0000000 0x0 0x400000>,      /* 64 位地址：0x3_00000000 以上 */
	      <0x0 0xfe260000 0x0 0x10000>;
	reg-names = "pcie-dbi", "pcie-apb";
};
```

驱动侧两种取法：

```c
res  = platform_get_resource(pdev, IORESOURCE_MEM, 0);                    /* 按序号 */
base = devm_ioremap_resource(&pdev->dev, res);

res  = platform_get_resource_byname(pdev, IORESOURCE_MEM, "gamma_lut");   /* 按名字 */
```

**别和 `ranges` 混淆**：`reg` 说"我自己在哪"；`ranges` 是父节点的**地址翻译表**（子总线地址 → 父总线地址），上面 PCIe 节点里那一长串数字就是它。

**再答"怎么切分"：**

- `reg` 怎么切分，由**父节点**的 `#address-cells`（地址占几个 cell）和 `#size-cells`（长度占几个 cell）决定。
- 本板根节点是 `<2 2>`，所以 `reg = <0x0 0xfe660000 0x0 0x100>` 里的 4 个数按 **2 个地址 cell + 2 个长度 cell** 切：地址 = 前两格拼成 `0x00000000_fe660000`（= `0xfe660000`），长度 = 后两格拼成 `0x100`。
- 若父节点写成 `<1 1>`，同样 4 个数会被解释成**两个设备**的 reg，地址全错、`ioremap` 到错误区域。
- 规则：改任何带 `reg` 的节点前，先看它父节点这两个属性。

**`<0x0 0xfe660000 0x0 0x100>` 逐格拆开（回答"哪个才是地址"）**

| 位置 | 值 | 角色 |
|---|---|---|
| 第 1 格 | `0x0` | 地址的**高 32 位**（单独拿出来没有意义） |
| 第 2 格 | `0xfe660000` | 地址的**低 32 位** |
| 第 3 格 | `0x0` | 长度的**高 32 位** |
| 第 4 格 | `0x100` | 长度的**低 32 位** |

拼法是**大端拼接**（高位在前）：`地址 = (0x0 << 32) | 0xfe660000 = 0xfe660000`，`长度 = (0x0 << 32) | 0x100 = 0x100`。所以"地址"不是某一个数，而是**前两个 cell 合起来**的值；第一个 `0x0` 既不是地址、也不是长度、更不是编号，只是地址的高半部分。

为什么不能只写一个数：父节点规定地址占 2 格（SoC 用 64 位寻址约定），即使高位全 0 也必须写满，否则后面的长度会错位。

**三步判定"哪个是地址"**：

1. 看父节点 `#address-cells` → 前 N 个 cell 是地址，其余是长度；
2. 看**节点名**：`serial@fe660000` 的 `@` 后面必须等于地址（低位部分），dtc 会校验（`unit_address_vs_reg` 警告）；
3. 看板上字节：`hexdump -C /proc/device-tree/serial@fe660000/reg` → `00 00 00 00 | fe 66 00 00 | 00 00 00 00 | 00 00 01 00`，**前 8 字节地址、后 8 字节长度**。

**对照一个高位不为 0 的例子**（本板 `pcie2x1`）：`reg = <0x3 0xc0000000 0x0 0x400000>` → 地址 `0x3_c0000000`（约 15 GB，超过 4 GB，两个 cell 都省不掉），长度 `0x400000`（4 MB）。

驱动里最终看到的是：`res->start == 0xfe660000`、`resource_size(res) == 0x100`。

> 说明：`<2 2>` 是口语，指的是**两个属性**，不是一个节点里的两个值：
> `#address-cells = <2>;` 和 `#size-cells = <2>;`。属性名带 `#`，在 shell 里要么加引号，要么保证 `#` 不在词首。

**这两个值在哪看（三处，任选其一即可互证）：**

| 位置 | 命令 / 出处 | 期望 |
|---|---|---|
| 源码 | `grep -n '#address-cells' kernel/arch/arm64/boot/dts/rockchip/rk3568.dtsi` | **第 22 行** `#address-cells = <2>;`、**第 23 行** `#size-cells = <2>;`（在 `/ {` 根节点里） |
| 板上（内存树） | `hexdump -C /proc/device-tree/#address-cells` | `00000000  00 00 00 02`（大端 4 字节 = 2） |
| dtb 文件（不需要板子） | `fdtget rk3568-lubancat-2n-v3.dtb / '#address-cells'` | 打印 `2`（十进制） |

**三条实测反例，能彻底钉住"由父节点决定"这条规则**（都在 `rk3568.dtsi` 里，已核对）：

| 节点 | 它自己的 `#address-cells`/`#size-cells` | 于是它的子节点 `reg` 长这样 |
|---|---|---|
| `/`（根，:22） | `<2 2>` | `uart2` 的 `reg = <0x0 0xfe660000 0x0 0x100>`（4 个数 = 2 地址 + 2 长度） |
| `cpus`（:66） | `<2 0>` | `cpu@0` 的 `reg = <0x0 0x0>`（2 个数，只有地址、没有长度） |
| `i2c5`（:2970 附近） | `<1 0>` | 挂上去的 I2C 设备 `xl9535@21` 只写 `reg = <0x21>`（地址 1 个 cell，无长度） |

其中 `i2c5` 是最好的例子：**它自己的 `reg` 是 4 个数（被根节点的 `<2 2>` 切开），而它的子节点只写 1 个数（被它自己的 `<1 0>` 切开）**。同一个数字规则，作用对象永远只有"直接子节点"。

字节换算（调试 dtb 时有用）：每个 cell = 4 字节，一条 `reg` 项 = `(#address-cells + #size-cells) × 4` 字节。本板 uart2 就是 `(2+2)×4 = 16` 字节。

**`#size-cells = <0>` 到底是什么意思**

- 字面：子节点 `reg` 里的"长度"字段占 **0 个 cell** —— 即 `reg` 只写地址、不写长度。**不是**"地址从 0 开始"，也**不是**"这个节点没有 reg"。
- 适用场景：**不是内存窗口的东西**。CPU 核、I2C/SPI 从设备、挂在 I2C 控制器下的传感器——它们只有"编号"，没有"寄存器块大小"。
- 本板 `cpus`（`rk3568.dtsi` 第 66–67 行）就是 `<2 0>`，于是子节点是"纯地址"：

```dts
cpus {
	#address-cells = <2>;
	#size-cells = <0>;

	cpu0: cpu@0   { reg = <0x0 0x0>;   };   /* 2 个数 = 只有一个地址 */
	cpu1: cpu@100 { reg = <0x0 0x100>; };
	cpu2: cpu@200 { reg = <0x0 0x200>; };
};
```

这里的"地址"其实是 ARM 的 **MPIDR**（Affinity 值 `0x0/0x100/0x200/0x300`），不是物理地址——CPU 核没有"起始地址 + 长度"这种概念，所以长度字段被定义为 0 格。节点名 `cpu@100` 的单元地址恰好等于 `reg` 的地址部分。

- 对比 `i2c5` 的 `<1 0>`：`xl9535@21 { reg = <0x21>; }`，1 个数 = 7 位 I2C 从机地址，同样没有长度。
- 合法用法：`#size-cells = <0>` 时可以在一条 `reg` 里连写多个地址，每个占 `#address-cells` 个 cell，例如 `reg = <0x0 0x0 0x0 0x100>` = 两个 CPU。因为长度字段为空，不存在"分不清边界"的问题。
- 写错会怎样：父节点写 `<0>` 却给了 4 个数 → `dtc` 报 `reg_format` 警告；内核按"2 个数一个设备"解析，多出来的 2 个数会被当成第二个设备的地址。
- 驱动侧后果（本机内核源码 `drivers/of/address.c`）：`of_address_to_resource()` 里 `r->end = taddr + size - 1;`——`size = 0` 时得到 `end = start - 1`，是一个**零长度资源**。所以对这类节点调 `platform_get_resource()` 拿不到可 `ioremap()` 的窗口；它们本来也不该被 ioremap。
- 板上自证：

```bash
hexdump -C /proc/device-tree/cpus/#size-cells      # 00 00 00 00  → 0
hexdump -C /proc/device-tree/cpus/cpu@100/reg      # 8 字节：00 00 00 00 00 00 01 00 → 0x0 0x100
```

**(3) `status` —— 板级差异的总开关。**
SoC dtsi 里控制器默认 `status = "disabled"`，板级 dts 只把用到的改成 `"okay"`。取值：`"okay"`/`"ok"`（启用）、`"disabled"`（不创建 platform_device）、`"reserved"`（存在但驱动别碰）。
本板实例：`rk3568-lubancat-2n-v2.dts` 第 944 行 `&i2c5 { status = "okay"; };`；而 `i2c3` 板级没打开，所以要用 40pin 的 I2C3 必须靠 overlay 补 `status`。

**(4) label 与 `&label` —— 打补丁的语法。**
- `uart2: serial@fe660000 { }` 里 `uart2` 是 label，**编译后消失**，变成一个数字 `phandle`。
- 板级写 `&uart2 { status = "okay"; };` = "找到那个节点，把这几个属性合并进去"。
- 和 `#include` 的区别：`#include` 是文本拼接（顺序敏感、可能重复定义），`&label` 是结构化改属性。两者配合使用：`#include` 引骨架，`&label` 做增量。

**顶层出现三种写法，看第一个字符就能分辨：**

| 写法 | 开头是什么 | 含义 |
|---|---|---|
| `/ { … };` | `/` = **路径** | 打开**根节点**（路径 `/` 只能是根） |
| `&uart2 { … };` | `&` = **label 引用** | 打开已被命名的节点 |
| `my_led { … };` / `my_led@0 { … };` | 裸名字 | 在当前父节点下**新建**（或合并同名子节点） |

**"重开"没有语法标记，它是 dtc 的合并语义**：解析时按**路径**查树，路径已存在就复用（合并），不存在就创建。所以同一个 `/ { }` 写在文件第一行是"创建根"，写在 `#include` 之后就是"重开根"——**语法完全一样，区别只在树里有没有它**。

dtc 合并规则（已在云上用 dtc 1.4.7 实测）：

| 情况 | 结果 |
|---|---|
| 同路径节点出现多次 | 合并成**一个**节点 |
| 同一节点里同名属性 | **后写的覆盖**（不报错） |
| 出现新名字的子节点 | 追加 |
| 同名字节点 | 递归合并 |

实测用例与结果：

```dts
/dts-v1/;
/ { model = "A"; a = <1>; };
/ { model = "B"; b = <2>; };
```

反编译后只有一个根，`model = "B"`、`a`、`b` 都在——**两个 `/ {}` 合并，后写的 model 赢**。同理 `&uart2 { status = "okay"; }` 能覆盖 dtsi 里的 `disabled`，顶层裸名字 `my_led { … }` 会被追加到根下。板级 dts 之所以能"只写差异"，全靠这套覆盖语义。

反过来，**`&label` 写错是硬错误**（不是静默失败）：

```console
$ dtc -I dts -O dtb -o t.dtb t.dts
Error: t.dts:2.14-29 Label or path nosuchlabel not found
FATAL ERROR: Syntax error parsing input tree
$ echo $?
1
```

这条对比很重要：`&label` 打错 → 编译直接失败；`target-path = "/xxx"` 写错 → 编译通过、运行时静默不生效。**能用 `&label` 就别用 `target-path`。**

⚠️ **一个必须记住的例外**：上面这个"报错"只发生在普通 dts（不带 `-@`）里。**overlay 用 `-@` 编译时，未定义的 label 引用不报错**，而是被写进 `__fixups__`，等加载时再由主 dtb 的 `__symbols__` 解析——所以 overlay 里 label 打错的后果是**加载时失败**（`Failed to find symbol`），不是编译失败：

```bash
fdtdump x.dtbo | grep -A3 __fixups__     # 看哪些 label 被留到加载时解析
```

**(5) phandle —— 指向另一个节点的编号。**

**它是什么**：phandle（pointer handle）是一个 32 位整数，**在整棵树里唯一标识一个节点**。它不是内存地址、也不是指针，只是"节点编号"——内核拿到编号，能在树里查到对应节点。

**dts 里的 label 就是它的别名**：

```dts
gpio1: gpio@fe740000 { ... };          /* 源码里叫 label */

my_led {
	led-gpios = <&gpio1 1 GPIO_ACTIVE_HIGH>;   /* 源码里写 &label */
};
```

dtc 编译时做两件事：给 `gpio1` 节点补一条 `phandle = <0x0f>`（编号由 dtc 分配、全树唯一），再把 `<&gpio1 ...>` 换成 `<0x0f ...>`。**label 本身在 dtb 里就消失了**——除非编译时带 `-@`，那时它会额外记进 `__symbols__`（label → 路径 的对照表），专门留给 overlay 解析用。

所以反编译看到 `interrupt-parent = <0x01>;` 或一串 `<0x0f>`，都是**正常现象**，不是"树坏了"。

**内核怎么用它**：

| API | 用途 |
|---|---|
| `of_parse_phandle(np, "led-gpios", 0)` | 从属性里取出 phandle，转成 `struct device_node *` |
| `of_find_node_by_phandle(id)` | 直接拿编号查节点 |
| `devm_gpiod_get()` / `devm_clk_get()` | 内部就是走上面两条 |

**和 overlay 的关系**：这正是 `__fixups__` 存在的原因——dtc 单独编 dtbo 时，`&gpio1` 指向的节点不在本棵树里，编不出 phandle，只能留个"洞"，等 `fdt_overlay_apply()` 用主 dtb 的 `__symbols__` 填上（见 2.2.9 ②③）。

**一个自查**：`fdtdump base.dtb | grep -i phandle` 若出现**同一个编号两次**，说明树被手工改坏了（`fdtput` 直接改 dtb 很容易造成这种后果）。

**(6) 节点名 vs label vs 路径 —— 三个不同的东西。**

| 形态 | 例子 | 用在哪 |
|---|---|---|
| 节点名（含单元地址） | `serial@fe660000` | `/proc/device-tree/` 下的目录名、`target-path` |
| label | `uart2` | dts 源码里，`&uart2` |
| 完整路径 | `/serial@fe660000` | `target-path`、`of_find_node_by_path()` |

⚠️ 本板的控制器**直接挂在根节点下，没有 `soc {}` 包装层**（RK 4.19 的 dtsi 风格），所以路径是 `/serial@fe660000` 而不是 `/soc/serial@fe660000`。抄别的平台例子时这一层最容易多写。

##### 2.2.6 本板相关路径与"只编设备树"

**所有 dts/dtsi/dtbo 都在一个目录里**（内核源码树，实测 143 个 `.dtsi`、146 个 `.dtbo` 的同级）：

```bash
# 云上（内核源码根为 /root/usercode/lubancat-driver/kernel）
K=kernel
cd $K/arch/arm64/boot/dts/rockchip          # ← 设备树的家

# 本板三兄弟：V3 只是 V2 的增量
ls -1 rk3568-lubancat-2n*                   # .dts 源码 + .dtb 编译产物同目录
rk3568-lubancat-2n.dts        rk3568-lubancat-2n.dtb
rk3568-lubancat-2n-v2.dts     rk3568-lubancat-2n-v2.dtb
rk3568-lubancat-2n-v3.dts     rk3568-lubancat-2n-v3.dtb      ← 本板实际用的

# SoC 骨架与引脚表
rk3568.dtsi                  # 3625 行，见 2.2.7b
rk3568-pinctrl.dtsi          # 引脚复用表，被 rk3568.dtsi 最后一行 include
rk3568-lubancat-dsi.dtsi     # 板级公共片段（被 v2 include）
rk3568-dram-default-timing.dtsi

# overlay 源文件与产物（40pin 外设几乎全靠它）
overlay/*.dts   →   overlay/*.dtbo
```

| 位置 | 放什么 | 谁生成 |
|---|---|---|
| `arch/arm64/boot/dts/rockchip/*.dts` | 板级源码 | 人写 |
| `arch/arm64/boot/dts/rockchip/*.dtsi` | SoC 骨架、引脚表、公共片段 | 人写（Rockchip） |
| `arch/arm64/boot/dts/rockchip/*.dtb` | 编译产物 | `make dtbs` |
| `arch/arm64/boot/dts/rockchip/overlay/` | overlay 源码 `.dts` + 产物 `.dtbo` | 人写 + `make dtbs` |
| `arch/arm64/boot/dts/rockchip/Makefile` | 登记哪些 dtb 要编（`rk3568-lubancat-2n-v3.dtb` 在 153–155 行） | — |
| `include/dt-bindings/` | `#include <dt-bindings/...>` 引用的**宏头文件**（内核源码根下，不在 dts 目录） | Rockchip/内核 |
| 板上 `/boot/dtb/` | 实际生效的 `.dtb`（`rk-kernel.dtb` 软链指向其中一个） | 厂商镜像 |
| 板上 `/boot/dtb/overlay/` | 实际生效的 `.dtbo` | 手动拷贝 |
| 板上 `/proc/device-tree` | 运行中的树（内存，不是文件） | 内核 |

> 找不到就搜：`find kernel/arch/arm64/boot/dts -name '*lubancat-2n-v3*'`。
> `#include <dt-bindings/...>` 里的尖括号路径是相对**内核源码根**的 `include/` 目录，不是相对 dts 目录——这也是这些宏文件不在 `dts/` 下的原因。

只编设备树（比编内核快一个数量级）：

```bash
cd kernel
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- lubancat2_defconfig
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j4 dtbs
```

**`dtc` 是 host 工具，不是板子上的工具**

| 问题 | 答案 |
|---|---|
| 在哪运行 | **编译主机**（x86_64 Linux，本项目的 Docker 容器）。和交叉编译器一样，是"在 PC 上生成给板子用的文件" |
| 与架构有关吗 | **无关**。dtb 只描述硬件，不含任何 CPU 指令，x86 上编出的 dtb 直接给 aarch64 板子用 |
| 板子上要它吗 | 只在**反编译看树**时有用（`dtb → dts`）；编 dts 在板上做没意义（没有源码树） |
| Windows 上 | 没有原生支持，用 WSL 或不装——本项目流程不需要 |

真实项目里**不手敲 dtc**，`make dtbs` 内部是两步（`scripts/Makefile.lib:305`）：

```make
cmd_dtc = ... $(CPP) $(dtc_cpp_flags) -x assembler-with-cpp -o $(dtc-tmp) $< ; \
	$(DTC) -O dtb -o $@ -b 0 $(addprefix -i,$(dir $<) $(DTC_INCLUDE)) $(DTC_FLAGS) ...
```

即：**先 cpp 预处理（展开 `#include`/宏）→ 再用内核自带的 `scripts/dtc/dtc` 编 dtb**。两个实际细节：
- 内核自带 dtc 版本是 **1.4.6**，系统 apt 装的是 **1.5.0**——两者语法支持略有差异，出问题时可以互换排查；
- overlay 走的是 `cmd_dtco`，比 dtb 多一个 **`-@`** 参数（生成 `__symbols__`/`__fixups__`）。手敲漏了 `-@`，编出的 dtbo 加载时会失败。

**手敲 `dtc -I dts -O dtb` 为什么编不了真实 dts**

因为 **dtc 自己不做 C 预处理**。`rk3568-lubancat-2n-v3.dts` 第 9 行是 `#include "…v2.dts"`，直接编就报：

```console
$ dtc -I dts -O dtb -o /tmp/v3.dtb rk3568-lubancat-2n-v3.dts
Error: rk3568-lubancat-2n-v3.dts:9.1-9 syntax error
FATAL ERROR: Unable to parse input tree
```

所以要手编，必须先 cpp 一遍（等价于内核的做法）：

```bash
cpp -nostdinc -I kernel/scripts/dtc/include-prefixes -undef -D__DTS__ \
    -x assembler-with-cpp -o /tmp/v3.pre.dts rk3568-lubancat-2n-v3.dts
dtc -I dts -O dtb -o /tmp/v3.dtb /tmp/v3.pre.dts
```

`scripts/dtc/include-prefixes/` 就是内核给 cpp 准备的搜索目录（里面是指向 `include/dt-bindings` 等的软链），这也是 `#include <dt-bindings/...>` 能找到的原因。

**`-I`/`-O` 的四种常用组合**

| 组合 | 用途 | 典型场景 |
|---|---|---|
| `-I dts -O dtb` | 编译 | `make dtbs`（内部） |
| `-I dtb -O dts` | **反编译** | 板子上没有源码，把 dtb 还原成文本 |
| `-I fs -O dts` | 读运行中的树 | `dtc -I fs -O dts /proc/device-tree` |
| `-I dts -O dts` | 规范化/格式化 | 检查 include 展开后的真实内容 |

> 结论：**改 dts 走 `make dtbs`，看 dtb 用手敲 dtc**。前者负责预处理与 -@，后者只做格式转换。

##### 2.2.7 拿本板三层 dts 走一遍（真实内容）

**V3 板级 dts 全文结构**（`rk3568-lubancat-2n-v3.dts`，只有几十行，其余全靠 include）：

```dts
/dts-v1/;
#include "rk3568-lubancat-2n-v2.dts"          /* 把 v2 整棵树搬进来 */

/ {
	model = "EmbedFire LubanCat-2N-V3";
	compatible = "embedfire,lubancat-2n-v3", "rockchip,rk3568";
};

&sata_power {                                  /* 改已有节点：SATA 电源脚 */
	gpio = <&gpio0 RK_PD3 GPIO_ACTIVE_HIGH>;
	pinctrl-names = "default";
	pinctrl-0 = <&sata_pwr_en>;                /* 引用下面新加的 pin 组 */
};

&pinctrl {                                     /* 往 pinctrl 节点里新增子节点 */
	sata {
		sata_pwr_en: sata-pwr-en {
			rockchip,pins = <0 RK_PD3 RK_FUNC_GPIO &pcfg_pull_none>;
		};
	};
};
```

注意：**`compatible` 是 `embedfire,lubancat-2n-v3`，第二段才是 `rockchip,rk3568`**。驱动若写 `"rockchip,rk3568"` 会匹配第二段（通用），写 `"embedfire,lubancat-2n-v3"` 只匹配这块板（专用）。

**v2 的头部**（`rk3568-lubancat-2n-v2.dts`）：

```dts
/dts-v1/;
#include <dt-bindings/gpio/gpio.h>
#include <dt-bindings/pwm/pwm.h>
#include <dt-bindings/pinctrl/rockchip.h>
...
#include "rk3568.dtsi"                          /* SoC 骨架 */
#include "rk3568-lubancat-dsi.dtsi"             /* 板级公共片段 */
```

**SoC 骨架**（`rk3568.dtsi` 根节点 + uart2）：

```dts
/ {
	compatible = "rockchip,rk3568";
	interrupt-parent = <&gic>;                  /* 全树默认中断控制器 */
	#address-cells = <2>;
	#size-cells = <2>;

	uart2: serial@fe660000 {
		compatible = "rockchip,rk3568-uart", "snps,dw-apb-uart";
		reg = <0x0 0xfe660000 0x0 0x100>;
		interrupts = <GIC_SPI 118 IRQ_TYPE_LEVEL_HIGH>;
		clocks = <&cru SCLK_UART2>, <&cru PCLK_UART2>;
		clock-names = "baudclk", "apb_pclk";
		reg-shift = <2>;
		reg-io-width = <4>;
		dmas = <&dmac0 4>, <&dmac0 5>;
		pinctrl-names = "default";
		...
	};
};
```

逐属性解读 uart2（这张表就是"设备树怎么变成驱动参数"的索引）：

| 属性 | 值 | 含义 | 驱动侧 API |
|---|---|---|---|
| `compatible` | `rockchip,rk3568-uart` | 匹配 8250 系列驱动 | `of_match_table` |
| `reg` | `0x0 0xfe660000 0x0 0x100` | 寄存器基址 `0xfe660000`，长 `0x100` | `platform_get_resource()` + `devm_ioremap_resource()` |
| `interrupts` | `GIC_SPI 118 IRQ_TYPE_LEVEL_HIGH` | GIC 共享外设中断 118，电平高有效 | `platform_get_irq(pdev, 0)` |
| `clocks` / `clock-names` | 两个时钟句柄 | 波特率时钟 + 总线时钟 | `devm_clk_get(dev, "baudclk")` |
| `reg-shift` / `reg-io-width` | 2 / 4 | 寄存器步长 4 字节、位宽 32 位 | 8250 驱动内部使用 |
| `dmas` | `&dmac0 4`、`&dmac0 5` | DMA 通道 4/5 | `dma_request_slave_channel()` |

**为什么 V3 的 dts 只有几十行**：V3 与 V2 硬件差异极小（只改了 SATA 电源脚、型号字符串），差异用 `&label` 增量描述。这正是设备树分层的意义——**改硬件只写差异，不复制整棵树**。

##### 2.2.7a 本板 `rk3568-lubancat-2n-v3.dts` 逐块解读（全文 46 行）

`wc -l` 实测 **46 行**，去头去尾只有 5 个块。这就是一块真实量产板"板级 dts 该有多薄"的范例。

| 块 | 行 | 作用 |
|---|---|---|
| 文件头 | 1–9 | 版权 + `/dts-v1/` + `#include` 把 v2 整棵树搬进来 |
| 根节点 | 11–14 | 只改 `model` 和 `compatible`（板型标识） |
| `&sata_power` | 16–20 | 把 SATA 电源使能脚从 GPIO0_A6 改到 **GPIO0_D3** |
| `&i2c0` | 22–32 | 新增外部 RTC 芯片 **HYM8563**（地址 0x51） |
| `&rk809` | 34–38 | 声明"不用 PMIC 内部的 RTC" |
| `&pinctrl` | 40–46 | 把 `sata_pwr_en` 引脚组改指 GPIO0_D3 |

**1) `/dts-v1/;` + `#include "…v2.dts"`（7–9 行）**

```dts
 /dts-v1/;
#include "rk3568-lubancat-2n-v2.dts"
```

- `/dts-v1/;` 必须是第一条语句（注释除外），声明 FDT 格式版本。
- `#include` 是 **C 预处理器的文本包含**：v2 的全文在这里展开，所以 v3 里能直接用 v2 定义过的 label。**包含的是 `.dts`（不是 `.dtsi`）也没问题**，预处理不区分扩展名。
- 注意第 7 行 ` /dts-v1/;` 前面有个空格（原文件如此），dtc 不介意；但团队规范应该删掉。

**2) 重开根节点 `/ { … };`（11–14 行）**

```dts
/ {
	model = "EmbedFire LubanCat-2N-V3";
	compatible = "embedfire,lubancat-2n-v3", "rockchip,rk3568";
};
```

`/` 是**路径**，不是"新根"。dtc 会把它和 include 进来的 `/` 合并：`model`/`compatible` 属性被覆盖，v2 的其余属性和全部子节点保留。这就是"同一路径再打开一次"== 合并。

`compatible` 两个字符串是**覆盖**而不是追加——v2 写的 `"embedfire,lubancat-2n-v2", "rockchip,rk3568"` 被整条替换。所以驱动写 `"embedfire,lubancat-2n-v2"` 在 V3 板上**匹配不上**。

**3) `&sata_power { … }`（16–20 行）—— 覆盖已有属性**

```dts
&sata_power {
	gpio = <&gpio0 RK_PD3 GPIO_ACTIVE_HIGH>;
	pinctrl-names = "default";
	pinctrl-0 = <&sata_pwr_en>;
};
```

`sata_power` 这个 label 定义在 **`rk3568-lubancat-2n-v2.dts:167`**（`regulator-fixed` 节点），v2 里它的 `gpio` 是 `<&gpio0 RK_PA6 …>`。v3 把 `gpio` 覆盖成 `RK_PD3`——**这就是 V3 的硬件改版点**。

配套的引脚组也要改（40–46 行）：

```dts
&pinctrl {
	sata {
		sata_pwr_en: sata-pwr-en {
			rockchip,pins = <0 RK_PD3 RK_FUNC_GPIO &pcfg_pull_none>;
		};
	};
};
```

v2 同一位置（`v2:1437`）写的是 `<0 RK_PA6 RK_FUNC_GPIO &pcfg_pull_none>`。两处**节点路径完全相同**（`/pinctrl/sata/sata-pwr-en`），属性名也相同（`rockchip,pins`），所以**后者整体覆盖前者**。

⚠️ 这里有个容易误解的点：合并看的是**节点路径**，不是 label。label 只是 v3 又写了一遍（同名），删掉 v3 里的 `sata_pwr_en:` 前缀也一样能覆盖。

**4) `&i2c0 { hym8563: hym8563@51 { … } }`（22–32 行）—— 新增子节点**

```dts
&i2c0 {
	hym8563: hym8563@51 {
		compatible = "haoyu,hym8563";
		status = "okay";
		reg = <0x51>;
		#clock-cells = <0>;
		clock-frequency = <32768>;
		clock-output-names = "hym8563";
		rtc-irq-gpio = <&gpio0 RK_PA6 IRQ_TYPE_EDGE_FALLING>;
	};
};
```

- `i2c0` 在 `rk3568.dtsi:919`，`#address-cells = <1>; #size-cells = <0>` → 子节点 `reg = <0x51>` 就是 1 个 cell 的 I2C 从地址。
- `status` 在 v2 已是 `okay`（`v2:549`），这里重复写是"就地自洽"，无副作用。
- `#clock-cells = <0>` + `clock-output-names`：HYM8563 不只是 RTC，它还把 32.768 kHz 时钟输出给 SoC，所以它同时是个**时钟源**，别处可以写 `clocks = <&hym8563>`。
- `rtc-irq-gpio` 是**厂商自定义属性**（不是标准属性），驱动里用 `of_get_named_gpio(np, "rtc-irq-gpio", 0)` 取。认出"自定义属性"的办法：属性名里的前缀不是标准前缀（标准的有 `gpios`、`interrupts`），且在内核 `Documentation/devicetree/bindings/` 里搜不到。

**5) `&rk809 { rk809_rtc: rtc { status = "disabled"; }; }`（34–38 行）—— 一个"写了但不生效"的例子**

意图很清楚：板上有外部 HYM8563，就别用 PMIC RK809 内部的 RTC，避免两个 `/dev/rtcN` 抢 rtc0。

但按这套 4.19 内核的源码看，**它并不生效**：

- `drivers/mfd/rk808.c:1303` 中 RK809 复用 `rk817s[]` 这套 MFD cell，其中 rtc 那一项是 `{ .name = "rk808-rtc", ... }`，**没有 `.of_compatible`**；
- `drivers/mfd/mfd-core.c:188` 只有在 `cell->of_compatible` 非空时才会去父节点下找子节点、把 `pdev->dev.of_node` 挂上去 → 这里挂不上，`status` 无人读；
- `drivers/rtc/rtc-rk808.c:513` 只按 **`.name = "rk808-rtc"`** 匹配 platform 设备，没有 `of_match_table`。

所以这块更像"声明意图"而非"生效开关"。**板上实测验证**：

```bash
ls -l /dev/rtc*            # 出现两个 rtcN 说明 PMIC RTC 仍被注册
dmesg | grep -i 'rk808\|hym8563'
```

这条正好印证一句工程经验：**设备树里写了什么，不等于驱动认什么；最终以驱动源码的匹配/取值逻辑为准。**

##### 2.2.7b `rk3568.dtsi` 结构地图（3625 行怎么读）

**规模（全部实测）**

| 指标 | 数值 | 说明 |
|---|---|---|
| 行数 | **3625** | 单文件就是一个 SoC 的完整硬件目录 |
| 顶层节点 | **215** | `grep -cP '^\t[^\t{}]+\{'` 统计，控制器全部平铺在根下 |
| `status = "disabled"` | **157** | SoC 骨架的默认态度：先全关，等板级来开 |
| `status = "okay"` | **3** | 只有 `power-controller`(:1001)、`dmc`(:2353)、`wdt`(:2997)——任何板子都必须有 |
| `interrupts` | 105 条 | 中断号全部来自 `<dt-bindings/interrupt-controller/arm-gic.h>` 的宏 |
| `clocks` | 156 条 | 时钟全部是 `<&cru XXX>` 形式的 phandle 引用 |
| `#*-cells` | 191 个 | `#clock-cells`/`#gpio-cells`/`#phy-cells`/`#io-channel-cells`… |
| `#include` | 12 个 | 第 6–15 行是 `<dt-bindings/...>`，第 16 行 `"rk3568-dram-default-timing.dtsi"`，第 **3625** 行 `"rk3568-pinctrl.dtsi"` |

> **157 : 3** 这个比例就是"SoC 骨架 + 板级裁剪"最直接的证据：dtsi 说"我能提供 215 个节点"，板级 dts 说"这块板要其中哪几个"。

**结构地图**（按行号分段，方便按需跳读）

| 行段 | 内容 | 代表节点 |
|---|---|---|
| 1–24 | 版权 + 12 个 `#include` + 根节点属性 | `compatible = "rockchip,rk3568"`、`interrupt-parent = <&gic>`、`<2 2>` |
| 25–123 | `aliases`（设备编号别名）、`cpus`（4×A55，`reg` = MPIDR） | `cpus` `<2 0>`、`cpu0: cpu@0` |
| 124–218 | OPP 表（频率-电压档位 + PVTM 调压参数） | `cpu0_opp_table`、`opp-408000000` |
| 219–330 | 固件、显示子系统、MPP、`psci` | `firmware`、`psci` |
| 332–424 | `reserved-memory`（DRM logo 等预留区）、suspend、thermal | `drm-logo@0` |
| 425–517 | 外部时钟源（gmac clkin、i2s mclkin、mpll、xin24m/xin32k） | `xin24m`、`mpll` |
| 518–630 | SATA ×3、USB3 OTG/HOST、**GIC 中断控制器** | `gic: interrupt-controller@fd400000` |
| 630–950 | EHCI/OHCI、一堆 syscon（grf/pmugrf/pipegrf…）、pmucru、**cru** | `grf`、`cru: clock-controller@fdd20000` |
| 950–1240 | PMU 电源域、pvtm、NPU、GPU（各带 OPP 表） | `power-controller`、`pd_npu@RK3568_PD_NPU` |
| 1240–1760 | 视频/图像：vdpu、jpeg、vepu、iep、rkvenc、rkvdec、csi/isp/rkcif、gmac | `rkvdec`、`rkisp` |
| 1760–2140 | 显示（vop/dsi/hdmi/edp）、nocp（总线互联）、qos | `vop: vop@fe040000` |
| 2140–2280 | 更多 qos、`sdmmc2`、`dmc`（DDR 控制器） | `qos_gpu`、`dmc` |
| 2280–2680 | PCIe ×3、sdmmc0/1、sfc、sdhci、nandc、crypto、rng、otp | `pcie2x1` |
| 2680–2850 | 音频：i2s×4、pdm、vad、spdif、audpwm、数字 codec | `i2s0_8ch` |
| 2846–3200 | dmac、can×3、i2c1–5、rktimer、wdt、spi0–3、uart1–9 | `i2c5`、`uart2` |
| 3190–3350 | pwm4–15、tsadc、saradc | `pwm8`、`saradc` |
| 3362–3550 | mailbox、combphy×3、video-phy、csi2-dphy、usb2phy、pcie30phy | `combphy0_us`、`usb2phy0` |
| 3550–3625 | **`pinctrl` 容器 + gpio0–4**，文件最后一行 include 引脚表 | `pinctrl`、`gpio0..gpio4` |

**这份文件里出现的全部语法构造**

1. **`label: node@unit-addr`**：215 个顶层节点几乎都带 label（`uart2:`），目的是让板级 dts / overlay 用 `&uart2` 定位。
2. **两种 `#include`**：`<dt-bindings/...>` 只为取宏（`GIC_SPI`、`RK_PA0`、`RK_FUNC_GPIO`、`CLK_*`、`RK3568_PD_*`）；`"xxx.dtsi"` 是真拼树。**pinctrl 的 include 必须放在文件末尾**，因为 `&pinctrl { }` 里要改的 `pinctrl: pinctrl {}` 必须先存在。
3. **宏作属性值**：`interrupts = <GIC_SPI 118 IRQ_TYPE_LEVEL_HIGH>;` 预处理后是 `<0 118 4>`——所以 dts 里看到的"符号"在 dtb 里全是数字。
4. **phandle 带参数**：`clocks = <&cru SCLK_UART2>`、`phys = <&combphy2_psq PHY_TYPE_PCIE>`；跟几个参数由被引用节点的 `#clock-cells` / `#phy-cells` 决定。
5. **`/bits/ 64`**：OPP 里 `opp-hz = /bits/ 64 <408000000>;` 显式声明 64 位，避免"两 cell 还是两值"的歧义。
6. **一个节点多个窗口**：`gic` 的 `reg` 有 GICD + GICR 两段；`vop` 有 `regs` + `gamma_lut` 两段（配 `reg-names`）。
7. **`ranges;` 空值**：= 1:1 映射，出现在 `gic`、`pinctrl`、`reserved-memory` 这类自带地址空间的容器上。
8. **不占地址的虚拟节点**：`csi2_dphy0: csi2-dphy0 {}`、`dmc {}` 没有 `@地址`，只用来被别的节点引用。
9. **容器节点**：`pmu` 用 `"syscon", "simple-mfd"`，子节点 `power-controller` 才是真正的驱动绑定对象。

**三个必须读懂的节点**

① `gic`（中断控制器）——它定义了"别人怎么写中断"：

```dts
gic: interrupt-controller@fd400000 {
	compatible = "arm,gic-v3";
	#interrupt-cells = <3>;          /* 别处 interrupts 必须写 3 个数 */
	#address-cells = <2>; #size-cells = <2>;
	ranges;                          /* 1:1 映射 */
	interrupt-controller;            /* 空属性 = bool true */
	reg = <0x0 0xfd400000 0 0x10000>,  /* GICD */
	      <0x0 0xfd460000 0 0xc0000>;  /* GICR */
	interrupts = <GIC_PPI 9 IRQ_TYPE_LEVEL_HIGH>;
};
```

`interrupts = <GIC_SPI 118 IRQ_TYPE_LEVEL_HIGH>` 里的 3 个数，就是这里的 `#interrupt-cells = <3>` 规定的；`GIC_SPI` 这种宏只是给 0/1 起的名字。

② `cru`（时钟/复位控制器）——全树 156 处 `clocks` 都指到这里：

```dts
cru: clock-controller@fdd20000 {
	compatible = "rockchip,rk3568-cru";
	reg = <0x0 0xfdd20000 0x0 0x1000>;
	rockchip,grf = <&grf>;
	#clock-cells = <1>;      /* <&cru CLK_XXX> 要多给 1 个数 */
	#reset-cells = <1>;
	assigned-clocks = <&cru PLL_GPLL>, ...;
	assigned-clock-rates = <1188000000>, ...;   /* 与上一行一一对应 */
	assigned-clock-parents = <&cru PLL_GPLL>, ...;
};
```

`assigned-*` 三个数组**按顺序一一对应**，是"启动时把时钟直接配成这个频率/这个父源"的声明式写法，比代码里 `clk_set_rate()` 干净。

③ `pinctrl`（引脚复用）—— 引脚编号体系的总入口：

```dts
pinctrl: pinctrl {
	compatible = "rockchip,rk3568-pinctrl";
	#address-cells = <2>; #size-cells = <2>;
	ranges;
	gpio1: gpio@fe740000 {
		gpio-controller;
		#gpio-cells = <2>;             /* <&gpio1 1 FLAG> 要 2 个数 */
		gpio-ranges = <&pinctrl 0 32 32>;  /* 本 bank 0 号脚 = 全局第 32 号 */
		interrupt-controller;
		#interrupt-cells = <2>;        /* GPIO 中断只要 2 个数 */
	};
};
```

具体每个引脚的复用功能在 `rk3568-pinctrl.dtsi` 里：`<bank pin func &pcfg_pull_xxx>`，例如 `<1 RK_PA1 5 &pcfg_pull_none>` = GPIO1_A1 选功能 5、不上下拉。

**读这份文件的标准动作**

1. `grep -nP '^\t[^\t{}]+\{'` 拿到 215 个顶层节点（对照上面的分段表）；
2. 定位目标外设，抄下它的 `reg` 与 `interrupts`；
3. 看它 `clocks` 要哪几路——**这些时钟必须由板级 dts 打开**，否则 probe 拿不到会返回 `-EPROBE_DEFER`；
4. 看 `status`：`disabled` 的才需要 overlay，`okay`/缺省的可直接用。

##### 2.2.8 在板子上"看"设备树（没有源码也能读）

```bash
# 1. 当前生效的是哪个板
cat /proc/device-tree/model
cat /proc/device-tree/compatible | tr '\0' '\n'    # 字符串以 \0 分隔，直接 cat 会粘成一行

# 2. 树的形状：节点=目录，属性=文件
ls /proc/device-tree | head
ls /proc/device-tree/serial@fe660000
cat /proc/device-tree/serial@fe660000/status

# 3. 二进制属性（reg 之类）要看十六进制
hexdump -C /proc/device-tree/serial@fe660000/reg
od -An -tx1 /proc/device-tree/serial@fe660000/reg   # hexdump 没装时的替代，od 一定有

# 4. 整棵树反编译成可读文本（dtc / fdtget 都在 device-tree-compiler 包里）
dtc -I fs -O dts /proc/device-tree > /tmp/live.dts
dtc -I dtb -O dts /boot/dtb/rk3568-lubancat-2n-v3.dtb > /tmp/from_dtb.dts

# 5. 单条属性取值（按大端自动解码，比 hexdump 省事）
fdtget -t x /boot/dtb/rk3568-lubancat-2n-v3.dtb /serial@fe660000 reg
```

> **工具来源与缺失处理**（已实测）：`fdtget` / `dtc` / `fdtdump` 都在 **`device-tree-compiler`** 包里（不是 `u-boot-tools`），板上默认可能没装 → `sudo apt install device-tree-compiler`。`hexdump` 在 **`bsdmainutils`** 包里，精简系统经常没有（本项目的 Ubuntu 20.04 编译容器里就没有），替代：`od -An -tx1`（coreutils 自带、一定有）或 `busybox hexdump -C`。先用 `command -v hexdump fdtget dtc` 自检。
> `fdtget` 只能读 **dtb 文件**，读不了 `/proc/device-tree`（那是内核导出的目录树，不是 blob）；想看运行中的树，单条属性用 `cat`/`od`，整棵用 `dtc -I fs`。

> `/proc/device-tree` 是 `/sys/firmware/devicetree/base` 的软链，两处是同一棵**内存里的**树（内核启动时从 dtb 展开的那棵），不是文件系统里的 dtb。所以"改 dtb 文件"和"/proc 里看到的"之间隔着一次重启。

**板上装 `device-tree-compiler`（Debian 10 已 EOL，apt 可能已失效）**

板端实测：`hexdump` 有（`bsdmainutils`），`fdtget`/`dtc`/`fdtdump` 没有（都属 `device-tree-compiler`）。四条路线按成本排序：

路线 A —— 先试 apt：

```bash
sudo apt update
apt-cache policy device-tree-compiler        # 有候选版本才继续；没有就走 B
sudo apt install -y device-tree-compiler
```

路线 B —— apt 报 `404`/`Release file expired` 时最稳：直接下 buster 的 arm64 单包。**它只依赖 `libc6 (>= 2.17)`**（板上 glibc 2.28，满足），不用额外装库：

```bash
cd /tmp
wget http://archive.debian.org/debian/pool/main/d/device-tree-compiler/device-tree-compiler_1.4.7-4_arm64.deb
sudo dpkg -i device-tree-compiler_1.4.7-4_arm64.deb
command -v dtc fdtget fdtdump                # 三个都应出现
```

路线 C —— 想让 apt 长期可用，把源换成 Debian 归档站并关掉过期检查（**改源前先备份**）：

```bash
sudo cp /etc/apt/sources.list /etc/apt/sources.list.bak
sudo tee /etc/apt/sources.list >/dev/null <<'EOF'
deb http://archive.debian.org/debian buster main contrib non-free
deb http://archive.debian.org/debian-security buster/updates main contrib non-free
EOF
echo 'Acquire::Check-Valid-Until "false";' | sudo tee /etc/apt/apt.conf.d/99no-check-valid-until
sudo apt update && sudo apt install -y device-tree-compiler
```

路线 D —— 完全不装也能完成 2.2 的验收：单条属性用 `cat`（字符串）+ `hexdump -C`（数值）；整树反编译把 **dtb 文件**拉到云上做（云上容器已有 `dtc`，宿主 `/root/usercode` 挂到容器 `/work`）：

```bash
# 板上（板子主动拉/推，云主机不主动连板）
scp /boot/dtb/rk3568-lubancat-2n-v3.dtb root@8.148.180.123:/root/usercode/
# 云上
docker exec kbuild bash -c "dtc -I dtb -O dts /work/rk3568-lubancat-2n-v3.dtb > /work/live.dts"
```

> 装好后的验收（一行）：`fdtget -t x /boot/dtb/rk3568-lubancat-2n-v3.dtb / '#address-cells'` → 应输出 `2`。
> `dpkg -i` 之后如果 `dpkg -l device-tree-compiler` 显示 `ii`，说明装好了；整个包 246 KB，`/boot` 只有 76 MB 剩余也不受影响（装在 `/usr`）。

**顺带装 `i2c-tools`（阶段 3.2 的 `i2cdetect` 要用，现在先备好）**

`i2cdetect` / `i2cget` / `i2cset` 都在 **`i2c-tools`** 包里，Debian 10 默认没装。装法与 dtc 完全同套路——**优先单包下载**，因为 buster 已 EOL，`apt` 多半 404：

```bash
# 路线 A：先试 apt（成功就到此为止）
sudo apt update && sudo apt install -y i2c-tools
command -v i2cdetect i2cdump i2cget i2cset          # 四个都应出现

# 路线 B：apt 报 404 / Release file expired 时，直接下 buster 的 arm64 单包
cd /tmp
curl -s http://archive.debian.org/debian/pool/main/i/i2c-tools/ | grep -o 'i2c-tools_[^"]*_arm64\.deb' | tail -1
#   ↑ 先用这行确认实际文件名（版本号会变），再照抄进下面那条 wget
wget http://archive.debian.org/debian/pool/main/i/i2c-tools/i2c-tools_4.1-1_arm64.deb
sudo dpkg -i i2c-tools_4.1-1_arm64.deb
```

> 验收：`i2cdetect -l` 列出的控制器编号应与 `ls /dev/i2c-*` 一致（本板实验 3 之后是 `i2c-0 / i2c-1 / i2c-3 / i2c-6`）。
> 只依赖 libc，不需要额外装库；装不上也不阻塞阶段 2——它是阶段 3.2 扫 SSD1306 地址时才要用的。

**一次看清所有总线是开是关（阶段 3 会反复用）**

```bash
# 1. 先确认节点名：-l 只列"子节点名"，不列属性；本板控制器都平铺在根下
fdtget -l /boot/rk-kernel.dtb / | grep -E 'i2c@|spi@|serial@'

# 2. 批量看状态（一条命令给出"要不要写 overlay"的判据）
for n in $(fdtget -l /boot/rk-kernel.dtb / | grep -E 'i2c@|spi@|serial@'); do
	printf '%-16s %s\n' "$n" "$(fdtget /boot/rk-kernel.dtb /$n status 2>/dev/null || echo none)"
done
```

判读规则：

| 输出 | 含义 | 该怎么办 |
|---|---|---|
| `okay` | 已启用 | 直接用，`/dev/i2c-N`、`/dev/ttySN` 应已存在 |
| `disabled` | 被显式关掉（SoC dtsi 的默认值） | 写 overlay 补 `status = "okay"`；I2C3 就属于这种 |
| `none` | 节点**没写** `status` 属性 | 内核视为**启用**，不要再去补 |

> `status` 缺失 ≠ 关闭。内核里 `__of_device_is_available()`（`drivers/of/base.c:613`）的逻辑是：`status == NULL → return true`；只有显式写了非 `"okay"`/`"ok"` 的值才算关。

**本板预期结果**（已从 dtsi/板级 dts 核对）：`i2c@fe5c0000`（i2c3）→ `disabled`；`i2c@fe5e0000`（i2c5）→ `okay`；`serial@fe660000`（uart2，调试串口）→ `okay`。

##### 2.2.9 overlay：语法、生效、机制

**术语：overlay 在中文语境里怎么叫**

| 说法 | 用在哪 |
|---|---|
| **overlay（保留英文）** | 内核社区、代码注释、邮件列表；搜资料也用这个词 |
| 叠加层 / 覆盖层 | 中文教材与文档里的直译 |
| 设备树补丁 / dtbo 补丁 | 国内驱动团队口语常用，强调"打补丁"的语义 |

本书约定：正文写 overlay（首次出现标注"叠加层"），但**文件名、命令、日志一律用英文 `overlay` / `dtbo`**——你需要在 `uEnv.txt`、内核源码、Rockchip 文档、GitHub 之间来回搜，中文译名反而搜不到东西。

> 别和另外两个同名概念混淆：Docker 的 `overlayfs`（联合文件系统）、网络的 `overlay network`（VXLAN 之类）。它们共用 overlay 这个词，与设备树无关。


**为什么优先用 overlay**：主 dts 改错可能**不开机**（只能接串口救砖）；overlay 出错最多"没生效"，板子照样起来。所以本书所有实验一律走 overlay。

**机制：overlay 是"只写差异"的树，靠 libfdt 合进去**

理解了这一步，后面所有报错都能定位到具体阶段。

**① 概念：dtbo 不是一棵树，而是一组补丁**

主 dtb 是完整树；overlay 只描述"相对主树要改什么"，每个 `fragment` 就是一条补丁：

| 写法 | 含义 | 典型用途 |
|---|---|---|
| `target = <&i2c5>;` | 按 **label** 定位已有节点 | 改 `status`、往控制器下挂子节点 |
| `target-path = "/";` | 按**绝对路径**定位 | 在根下新建节点（不依赖主树有符号表） |
| `__overlay__ { ... }` | 固定名字，里面才是"要合进去的内容" | 新增节点/属性、覆盖属性值 |

所以 overlay 源文件里**看不到完整硬件描述**，只有差异——这也是它安全的原因：合并只在内存里发生，主 dtb 文件一个字节都不改。

**overlay 里的两个"根"，别搞混**

```dts
/ {                                  ← ① overlay 自己的根：里面只放 fragment@N
	fragment@0 {
		target-path = "/";           ← ② 主树的根：决定"往哪合并"
		__overlay__ {
			lab_key { ... };         ← ③ 最终挂到主树根下的节点
		};
	};
};
```

| 位置 | 是谁的根 | 作用 |
|---|---|---|
| ① 最外层 `/ { }` | **overlay 这个 blob 的根** | 只是个"装补丁的盒子"，不含硬件描述 |
| ② `target-path = "/"` | **主 dtb 的根** | 决定合并落点 |
| ③ `__overlay__ { }` 里的内容 | — | 真正被合并进去的节点/属性 |

**这条最容易犯的错**：想把 `i2c3` 打开，却写成

```dts
fragment@1 {
	target-path = "/";          /* ✗ 落点是主树根 */
	__overlay__ {
		status = "okay";         /* ✗ 于是在根节点上加了个 status */
	};
};
```

编译能过、合并也不报错，但 **i2c3 一点变化都没有**。正确写法是 `target = <&i2c3>;`（按 label 定位），然后 `__overlay__ { status = "okay"; };`。

**② 编译期：dtc 把跨文件引用变成"待填的洞"**

overlay 里写 `&gpio1`、`&pinctrl`、`&pcfg_pull_none`，这些 label **定义在主 dts 里**，dtc 单独编 dtbo 时拿不到它们的 phandle，于是留下三种"洞"：

| 段 | 内容 | 谁来填 |
|---|---|---|
| `__fixups__` | "某处要填 label `gpio1` 的 phandle" | 应用时查主 dtb 的 `__symbols__` |
| `__local_fixups__` | overlay **内部**节点互引（如 `&lab_gpio_pin`） | 应用时按新分配的 phandle 修正 |
| `__symbols__`（主 dtb 里） | label → 节点路径 的对照表 | 由主 dtb 编译时的 `-@` 生成 |

**这就是"主 dtb 要有 `__symbols__`"的由来**：没有它，`__fixups__` 里的 label 无法解析，合并直接失败。判据一条命令：

```bash
fdtget base.dtb /__symbols__ gpio1     # 输出 /gpio@fe740000 才有符号表
```

所以 4.19 内核构建 dtb 时是否带 `-@`，决定了你能不能写 `target = <&label>`；不带就只能退回 `target-path` + 数值 phandle。

**③ 应用期：`fdt_overlay_apply()` 的五步**

合并发生在 **FDT（扁平设备树）层面**，不是源码层面，所以不需要重新编译主 dts：

1. **校验**：确认 dtbo 带 `/plugin/` 标记、`__fixups__` 格式合法；
2. **分配 phandle**：给 overlay 新增的节点分配主树里没用过的 phandle 值；
3. **解析 fixups**：拿 `__symbols__` 把 label 换成真 phandle —— 找不到就是 `FDT_ERR_NOTFOUND`，`fdtoverlay` 报的 `node label 'xxx' not found` 就出自这一步；
4. **定位并合并**：按 `target`/`target-path` 找到父节点；**同名节点递归合并属性，不存在则新建**；`target` 解析失败就是 `FDT_ERR_NOTFOUND` 的另一种；
5. **修正局部引用 + 回写**：按新 phandle 修正 `__local_fixups__`，重算结构块大小。

一句话：**overlay 的"生效"不是解释执行，而是一次性把内存里的 FDT 改写掉**。

**④ 生效点：三个时机，本板只有第一个**

| 时机 | 机制 | 本板（4.19.232） |
|---|---|---|
| **U-Boot 启动阶段** | 启动脚本读 `/boot/uEnv/uEnv.txt` 的 `dtoverlay=`，对内存里的 dtb 执行 `fdt apply` | ✅ **唯一可用** |
| 内核启动时 | `CONFIG_OF_OVERLAY` + 镜像内嵌 dtbo（FIT/append） | ⚠️ 需要重做启动镜像 |
| 运行时 | `configfs`：`/sys/kernel/config/device-tree/overlays/` | ❌ 4.19 的 `drivers/of/` 没有 `configfs.c`（v4.20 才加入） |

所以本板调 overlay 的节奏天然是"改 → 放 `/boot/dtb/overlay/` → 改 uEnv → 重启"。想避开重启，用主机侧 `fdtoverlay` 离线合并验证（2.2.12 实验 0）。

**⑤ 能做什么、不能做什么**

| 能做 | 不能做（或要绕） |
|---|---|
| 新增节点、新增属性 | **删除节点**：用 `status = "disabled"` 代替（节点还在，只是不参与 probe） |
| 覆盖已有属性值（`status`、`phandle` 引用） | **改节点名**：改名等于"新增一个节点"，旧节点仍在 |
| 给已有节点加子节点 | **改节点路径**：路径由父链决定，overlay 只能往已知父节点下加 |
| 同名节点递归合并多个属性 | 想"整体替换"某个节点：做不到，只能逐属性覆盖 |

> **递归合并既是能力也是坑**：两个 overlay 都往 `/lab_gpio` 里加属性时，结果会是并集；如果你以为后加载的会覆盖前面整个节点，就会得到意外的属性残留。

**⑥ 为什么 overlay 的错误常常"静默"**

合并发生在 **U-Boot 阶段**，报错只进 U-Boot 串口日志；等内核起来再 `dmesg` 是看不到的。表现出来就是"我明明加了节点，`/proc/device-tree` 里却没有"，而且内核一句抱怨都没有。

三个阶段的错误分别表现为：

| 阶段 | 出错表现 | 排查手段 |
|---|---|---|
| 编译期（dtc） | 明确报错，`exit=1` | 看 stderr，别重定向 |
| 合并期（fdt apply） | **静默**，节点不出现 | 串口看 U-Boot 日志；或主机上 `fdtoverlay` 复现 |
| 生效期（内核解析） | 节点在，但驱动不 probe | 看 `status`、`compatible`、`/sys/bus/platform/devices/` |

这条表就是"为什么调 overlay 要先离线合并"的答案：**把合并期的静默错误，提前到编译期暴露**。


**全景：一次 overlay 从源文件到生效，走哪几步**

overlay 的工作流里有**两条线**，最常见的一个误解是把它们混成一条——以为 `merged.dtb` 要传到板上。实际是：

```text
线 A：必须路径（决定能否生效）

  ~/lubancat-repo/code/dts/lab_gpio.dts        ← 只写"差异"，不进内核树
          │ make（cpp 预处理 + dtc 编译）
          ▼
     lab_gpio.dtbo                              ← 几十 KB 的补丁
          │ scp
          ▼
  板上 /boot/dtb/overlay/lab_gpio.dtbo
          │ uEnv 加一行 dtoverlay=/dtb/overlay/lab_gpio.dtbo
          │ reboot
          ▼
  U-Boot：读 uEnv → 把 dtbo 合并进内存中的 dtb → 启动内核
          ▼
  内核看到合并后的树 → /proc/device-tree/lab_gpio
```

```text
线 B：可选路径（只是"预演"，为了少重启）

  板上 /boot/dtb/rk3568-lubancat-2n-v3.dtb
          │ scp 一份副本（板上原文件不动）
          ▼
     PC 上的 base.dtb
          │ fdtoverlay -i base.dtb -o merged.dtb lab_gpio.dtbo
          ▼
     merged.dtb   ← 只在 PC 上 dtc 反编译检查，不上板
```

| 步骤 | 在哪做 | 产物 | 要传到板上吗 |
|---|---|---|---|
| 写 overlay 源 | PC：`code/dts/*.dts` | `.dts` | ❌ |
| 编译 | PC：`make` | `.dtbo` | ✅ 这个才是要传的 |
| 离线合并验证 | PC：`fdtoverlay` | `merged.dtb` | ❌ 只用于检查 |
| 放到板上 | 板上：`/boot/dtb/overlay/` | — | — |
| 登记到启动配置 | 板上：`uEnv.txt` 的 `dtoverlay=` | — | — |
| 真正合并 | **U-Boot，开机时，在内存里** | 内存中的 FDT | — |

**三件"其实没有发生"的事**

| 容易误解 | 实际情况 |
|---|---|
| "我改了主 dts" | ❌ `rk3568-lubancat-2n-v3.dts` 一个字节都没动 |
| "板上的 dtb 被替换了" | ❌ `/boot/dtb/rk3568-lubancat-2n-v3.dtb` 没变；U-Boot 每次启动在**内存里**合并 |
| "merged.dtb 传到板上了" | ❌ 它只在 PC 上做验证，板子根本不需要它 |

> **一句话**：你只负责两件事——**写差异（dtbo）** 和 **告诉 U-Boot 加载它（uEnv）**。合并是开机那一刻在内存里发生的；`fdtoverlay` 只是你在 PC 上把那次合并"预演"一遍，好把 label 找不到这类错误提前暴露。

**标准上板动作（每次都是这五步，照抄）**

| 步 | 在哪 | 命令 | 忘了会怎样 |
|---|---|---|---|
| ① 传 | PC | `scp lab_key.dtbo cat@192.168.1.8:/tmp/` | 板上没有文件，后面 `cp` 报错 |
| ② 放 | 板上 | `sudo cp /tmp/lab_key.dtbo /boot/dtb/overlay/` | **静默失败**：uEnv 有行、文件不在，overlay 不生效 |
| ③ 登记 | 板上 | 改 uEnv 的 `dtoverlay=` 行（先备份） | 文件在、没人加载 |
| ④ 核对 | 板上 | 三条 `ls` / `grep` 都要有输出 | 带病重启，30 秒白等 |
| ⑤ 重启 | 板上 | `sudo reboot` | 改了不生效 |

```bash
# ① PC 上
scp lab_key.dtbo cat@192.168.1.8:/tmp/

# ② 板上：必须先放文件，再改 uEnv
sudo cp /tmp/lab_key.dtbo /boot/dtb/overlay/

# ③ 板上：备份 + 注释旧实验 + 追加新行
sudo cp /boot/uEnv/uEnvLubanCat2N-V3.txt{,.bak.$(date +%m%d-%H%M)}
sudo sed -i 's|^dtoverlay=.*lab_gpio\.dtbo|#&|' /boot/uEnv/uEnvLubanCat2N-V3.txt
echo 'dtoverlay=/dtb/overlay/lab_key.dtbo' | sudo tee -a /boot/uEnv/uEnvLubanCat2N-V3.txt

# ④ 核对：三条都必须有输出
ls -l /boot/dtb/overlay/lab_key.dtbo
grep -n 'lab_key' /boot/uEnv/uEnvLubanCat2N-V3.txt
grep '^dtoverlay=' /boot/uEnv/uEnvLubanCat2N-V3.txt | sort | uniq -c

# ⑤ 重启
sudo reboot
```

**三个必须记住的点**：

1. **`cp` 没有回显 ≠ 成功**。`sudo cp` 成功时什么都不打印，失败时可能被前面的输出淹没。所以第 ④ 步的 `ls -l` 不是可选项——**它是唯一能确认文件到位的方式**。
2. **顺序：先放文件，再改 uEnv**。反了的话，U-Boot 读到一行指向不存在文件的 `dtoverlay=`，**不报错、静默跳过**，表现就是"节点没出现，dmesg 干净"。
3. **`/tmp` 是 tmpfs，重启即清**。`.dtbo` 最终必须落在 `/boot/dtb/overlay/`（磁盘），否则下次开机就没了。同理 `.ko` 也别放 `/tmp`，建议 `/home/cat/lab/`。

**为什么 overlay 源文件放在仓库里，而不是内核树里**

| 目录 | 内容 | 理由 |
|---|---|---|
| `kernel/arch/arm64/boot/dts/rockchip/` | 主 dts、dtsi | 内核源码；改了会被 `git pull` 覆盖，编错还可能导致不开机 |
| `code/dts/`（仓库） | 自己的 overlay 源文件 | 进 git、可回滚、与内核树解耦；换内核版本时补丁还在 |

**最小可用的 overlay 模板**（放 `overlay/` 下，并在该目录 `Makefile` 的 `dtbo-$(CONFIG_CPU_RK3568) += \` 列表里登记文件名，否则 `make dtbs` 不会编它）：

```dts
/dts-v1/;
/plugin/;                            /* 声明"这是补丁，不是完整树" */

#include <dt-bindings/gpio/gpio.h>

/ {
	fragment@0 {                     /* fragment 只是容器，编号可以随便起 */
		target-path = "/";           /* 挂到根节点下（新建节点用这个） */
		__overlay__ {                /* 固定名字，dtc 靠它识别"要合并的内容" */
			my_led {
				compatible = "lubancat,my-gpio-led";
				led-gpios = <&gpio1 1 GPIO_ACTIVE_HIGH>;   /* GPIO1_A1 */
				status = "okay";
			};
		};
	};
};
```

**本板真实 overlay 逐段读**（`overlay/rk3568-lubancat-2n-xl9535-overlay.dts` 节选，一个文件同时演示三种 fragment）：

```dts
/dts-v1/;
/plugin/;
#include <dt-bindings/gpio/gpio.h>
#include <dt-bindings/pinctrl/rockchip.h>

/ {
	compatible = "rockchip,rk3568";

	fragment@0 {
		target = <&i2c5>;                  /* ① 改已有节点：用 label 定位 */
		__overlay__ {
			status = "okay";
			#address-cells = <1>;          /* 下面挂 I2C 设备：地址 1 cell、长度 0 cell */
			#size-cells = <0>;
			xl9535: xl9535@21 {
				compatible = "nxp,pca9535";
				reg = <0x21>;              /* I2C 从机地址 0x21 */
				gpio-controller;
				#gpio-cells = <2>;         /* 它当 GPIO 控制器，引用时要 2 个参数 */
				interrupt-parent = <&gpio3>;
				interrupts = <RK_PB0 IRQ_TYPE_LEVEL_LOW>;
				interrupt-controller;
				#interrupt-cells = <2>;
			};
		};
	};

	fragment@1 {
		target-path = "/";                 /* ② 新建节点：用绝对路径 */
		__overlay__ {
			Keys {
				compatible = "gpio-keys";
				Key0 {
					label = "KEY_0";
					linux,code = <KEY_0>;
					gpios = <&xl9535 3 GPIO_ACTIVE_LOW>;   /* 引用 fragment@0 里新建的 label */
				};
			};
		};
	};

	fragment@3 {
		target = <&pinctrl>;               /* ③ 往已有容器里加引脚定义 */
		__overlay__ {
			xl9535 {
				pinctrl_xl9535: pinctrl_xl9535 {
					rockchip,pins = <3 RK_PB0 RK_FUNC_GPIO &pcfg_pull_up>;
				};
			};
		};
	};
};
```

**`target` 与 `target-path` 必须分清**：

| 写法 | 含义 | 用在 |
|---|---|---|
| `target = <&label>;` | 引用树里**已存在**的节点 | 改已有节点（最安全，路径写错会编译报错） |
| `target-path = "/serial@fe660000";` | 用绝对路径定位 | 目标节点没有 label 时 |
| `target-path = "/";` | 根节点 | **新建**节点 |

⚠️ 本板控制器直接挂在根下，所以是 `/serial@fe660000`，**没有 `/soc/` 这一层**。抄别的平台例子时这一层最容易多写；`target-path` 写错不会报错，只是**静默不生效**。

**跨 fragment 引用**（上面 `gpios = <&xl9535 3 ...>`）：`xl9535` 是 fragment@0 里新建的 label，dtc 会把它记入 `__fixups__`，应用 overlay 时由内核重定位。所以 dtbo 里看到的是数字，正常。

**三种生效方式**（⚠️ 第 3 种在本板不可用，原因见下）：

1. **换主设备树（少用）**：把新 `.dtb` 拷到板上替换 `/boot/dtb/rk3568-lubancat-2n-v3.dtb`（`/boot/rk-kernel.dtb` 软链指向它），重启。切换用相对路径：`cd /boot && sudo ln -sf dtb/xxx.dtb rk-kernel.dtb`。
2. **U-Boot 启动时叠 overlay（本板唯一可用的标准方式）**：编出 `.dtbo` → 拷到 `/boot/dtb/overlay/` → 在 `/boot/uEnv/uEnvLubanCat2N-V3.txt` 加一行 `dtoverlay=/dtb/overlay/你的.dtbo`（**行首不要有 `#`**）→ `sudo reboot`。
3. ~~运行时 configfs~~ —— **本板 4.19 内核没有这个接口**：

```bash
# 板上实测（2026-12-05）
$ sudo mkdir -p /sys/kernel/config/device-tree/overlays/lab
mkdir: cannot create directory '/sys/kernel/config/device-tree': Operation not permitted
```

`CONFIG_OF_OVERLAY=y`、`CONFIG_CONFIGFS_FS=y` 都开了也没用——**4.19 的 `drivers/of/` 里根本没有 `configfs.c`**（云上源码实测：`obj-$(CONFIG_OF_OVERLAY) += overlay.o`，没有 configfs 目标）。这个 `/sys/kernel/config/device-tree/overlays/` 接口是 **v4.20 才加的**，所以本板只能走第 2 种。

> 代价要说清楚：**每改一次 overlay 都要重启一次**（约 30 秒）。所以流程是"云上/WSL 编 → scp 到 `/boot/dtb/overlay/` → 改 uEnv 一行 → reboot → 验证"。改坏了就删掉那一行再重启，不要动主 dtb。

**为什么 dts 要重启、而 `.c` 不用（这条边界必须分清）**

| 改什么 | 要重启吗 | 为什么 |
|---|---|---|
| `.c`（`probe` 逻辑、sysfs 属性、错误路径） | ❌ **不用** | `rmmod` 再 `insmod` 就会重新走一遍"匹配 → probe"，秒级 |
| 加/改/删 dts 节点，或改 `status` | ✅ **要** | 见下面三条原因 |

三条原因，缺一不可：

1. **4.19 里 overlay 只有两个应用点**：U-Boot 启动时的 `fdt apply`（uEnv 的 `dtoverlay=`），或内核代码主动调 `of_overlay_fdt_apply()`。**没有用户态入口**——configfs 那套是 v4.20 才加的（本板 `mkdir` 报 EPERM 就是这个）。
2. **`platform_device` 是开机时一次性创建的**：`of_platform_default_populate()` 遍历设备树，把带 `compatible` 的节点变成 device（2.2.3 第 3 步）。节点晚出现，没有第二次机会补建 device。
3. 所以"重启"的本质是**把整条启动链重跑一遍**：展开树 → 建 device → 匹配 `compatible` → `probe`。

两个直接推论：

- **dts 一次写全，调试全都放 C 里**。实验 6 就是范本：两个节点一次写进 `lab_dev.dts`，一次重启拿到 `lab-dev0`/`lab-dev1`，之后无论怎么改驱动都不再重启。
- **重启会清 `/tmp`（tmpfs）**，所以顺序必须是"重启验证节点 → 再 `scp` `.ko` → `insmod`"。先把 `.ko` 推过去再重启，等于白推。

> 想省这次重启的"邪路"：写个内核模块在内存里构造 overlay FDT 再调 `of_overlay_fdt_apply()`，模拟 configfs。两个问题——4.19 里这个符号是否 `EXPORT_SYMBOL` 得先查（没导出外部模块就调不到）；第 2 条原因仍然绕不过去。**投入产出比极低，不建议；每轮 30 秒重启反而最省事。**

**U-Boot 侧到底发生了什么（解析 `dtoverlay=` 这行）**

真正把 overlay 叠上去的不是内核，是 **U-Boot**：

```text
U-Boot 读 /boot/boot.scr（由 boot.cmd 编出来，FAT/ext4 都能读）
  → 脚本 source 了 /boot/uEnv/uEnv.txt（软链到 uEnvLubanCat2N-V3.txt），逐行解析成环境变量
  → 把 dtb 装入内存（fdt addr），再 fdt resize 腾出追加空间
  → 对每个 dtoverlay=/dtb/overlay/x.dtbo：load 进内存 → fdt apply 合并
  → booti 启动内核，按 arm64 约定 x0 = 合并后 dtb 的物理地址
```

三条由此推出来的硬规则：

| 规则 | 原因 |
|---|---|
| 路径写 `/dtb/overlay/x.dtbo`，**不带 `/boot`** | uEnv 里的路径相对 **`/boot` 分区的根**，不是系统根 `/`。写成 `dtoverlay=/boot/dtb/overlay/x.dtbo` 会被拼成 `/boot/boot/dtb/...`，找不到文件 |
| `.dtbo` 必须在 `/boot` 下，不能只放 `/tmp` | U-Boot 跑在 Linux 之前，只认它能读的那个分区；`/tmp` 是 tmpfs，那时根本不存在 |
| `target = <&label>` 要求主 dtb 带 `__symbols__` | 这张符号表就是给 `fdt apply` 用的；没有它在 U-Boot 阶段解析不出 label |

**多个 `dtoverlay=` 的语义**（板上现在同时开了两个，必须知道顺序规则）

- 一行一个，**按文件里出现的先后顺序依次 `fdt apply`**，后应用的覆盖先应用的（同名属性后者赢）；
- 后面的 overlay **可以引用前面 overlay 新建的 label**——`fdt apply` 会把新节点的 phandle 写回符号表，所以实验 2 的 `lab_hello` 与实验 3 的 `lab_i2c3` 能并存；
- 反过来不行：前一个引用后一个才出现的 label，加载时报 `Failed to find symbol`；
- 数量没有明确硬上限，但每次 apply 都吃 FDT 空间，`fdt resize` 给的余量不够时 apply 会失败——堆到十几个 dtbo 就该怀疑是空间问题。

**调语法不重启：`fdtoverlay` 离线合并验证**

`fdtoverlay`（`device-tree-compiler` 包自带）在**主机上**把 dtbo 合进 dtb，再用 `dtc` 反编译看结果——不碰板子、不重启，是"每改一次 30 秒重启"的克星：

```bash
# 0. 先自检工具在不在（不在说明 dtc 包太老，装新版 device-tree-compiler）
command -v fdtoverlay dtc

# 1. 从板上拉一份 base dtb 留底（只需一次）
scp cat@192.168.1.8:/boot/dtb/rk3568-lubancat-2n-v3.dtb .

# 2. 合并：任何 target/label 解析不了，这一步就直接报错
fdtoverlay -i rk3568-lubancat-2n-v3.dtb -o /tmp/merged.dtb lab_hello.dtbo lab_i2c3.dtbo
# 多个 dtbo 按顺序连写在后面，语义与 uEnv 里多行 dtoverlay 完全一致

# 3. 看合并结果（只看自己那一段）
dtc -I dtb -O dts /tmp/merged.dtb 2>/dev/null | sed -n '/lab_hello/,/};/p'
dtc -I dtb -O dts /tmp/merged.dtb 2>/dev/null | grep -A3 'i2c@fe5c0000' | head -8
```

报什么就知道错在哪：

| `fdtoverlay` 报错 | 含义 |
|---|---|
| `Failed to find symbol xxx` | `target = <&xxx>` 的 label 在 base dtb 里不存在或拼错（**别等上板才发现**） |
| `ERROR: ... expects a /plugin/` | dtbo 不是 `/plugin/` 编的（源文件漏 `/plugin/;`，或编时漏 `-@`） |
| `FDT_ERR_NOSPACE` / `Couldn't apply tree` | base dtb 预留空间不够，用 `-p 4096` 加余量再试（不同 dtc 版本参数略有差异，`fdtoverlay -h` 确认） |

> 分工一句话：**`fdtoverlay` 管"语法与合并对不对"，uEnv 管"开机真的生效"**。前者秒级、可反复；后者一轮一次重启，只在语法确认无误后做一次。

**本板可用的 overlay 清单**（`kernel/arch/arm64/boot/dts/rockchip/overlay/`，注意前缀是 `rk356x-`，官方文档里简写成 `lubancat-*`）：

| 用途 | 文件 |
|---|---|
| 40pin I2C3 | `rk356x-lubancat-i2c3-m0-overlay.dtbo`（另有 `-m1`、`-rtc`、`-40pin-test-tca9535` 变体） |
| 40pin I2C5 | `rk356x-lubancat-i2c5-m0-overlay.dtbo`（主 dts 已 `okay`，一般不用） |
| 40pin SPI3 | `rk356x-lubancat-spi3-m1-overlay.dtbo`（CS 用 GPIO 时 `-gpio-cs`） |
| 40pin UART | `rk356x-lubancat-uart3-m0/m1-overlay.dtbo`、`uart4-m1` |
| 40pin PWM | `rk356x-lubancat-pwm8-m0-overlay.dtbo` 等 14 个（`pwm3-ir`、`pwm7-ir`、`pwm9-m0`、`pwm10~15`） |
| 2N 专属 | `rk3568-lubancat-2n-csi0-sc530ai`、`-csi1-sc530ai`、`-xl9535` |

**验证**：`cat /proc/device-tree/my_led/compatible`（等价 `/sys/firmware/devicetree/base/my_led/compatible`）。

##### 2.2.10 驱动侧：从节点里取资源（五件套）

```c
static const struct of_device_id my_led_of_match[] = {
	{ .compatible = "lubancat,my-gpio-led" },   /* 必须与 dts 逐字符一致 */
	{ }
};
MODULE_DEVICE_TABLE(of, my_led_of_match);

static int my_led_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct gpio_desc *led;
	u32 period;
	int irq;

	/* 1. 读自定义属性，按类型各用各的函数 */
	if (of_property_read_u32(dev->of_node, "period-ms", &period))
		period = 1000;                        /* 属性缺失时的默认值，别忘 */

	/* 2. 取 GPIO（新 API，标签就是 dts 里 "-gpios" 的前缀） */
	led = devm_gpiod_get(dev, "led", GPIOD_OUT_LOW);

	/* 3. 取中断号 */
	irq = platform_get_irq(pdev, 0);

	/* 4. 取寄存器资源 */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	base = devm_ioremap_resource(dev, res);
	...
}
```

| API | 取什么 | 失败返回 |
|---|---|---|
| `of_property_read_u32(np, "x", &v)` | 单个 32 位属性 | 负数，属性不存在 |
| `of_property_read_bool(np, "x")` | 布尔属性 | `false` |
| `of_property_read_string(np, "x", &s)` | 字符串 | 负数 |
| `devm_gpiod_get(dev, "led", flags)` | `led-gpios` 里的 GPIO | `ERR_PTR()`，用 `IS_ERR()` 判 |
| `platform_get_irq(pdev, 0)` | `interrupts` 第 0 项 | 负数 |
| `of_get_child_by_name(np, "x")` | 子节点 | `NULL`，**用完要 `of_node_put()`** |

> `devm_*` 系列会自动释放，`probe` 失败或 `remove` 时不用手写 `free`；但 `of_find_node_by_*` 拿到的节点**不归 devm 管**，必须 `of_node_put()`，否则节点引用计数泄漏。

##### 2.2.11 十五个高频错误（自查表）

| 现象 | 最可能的原因 |
|---|---|
| 改了 dts，板上毫无变化 | ① 编的不是板子在用的 dtb（`ls -l /boot/rk-kernel.dtb`）② 只 `make dtbs` 没拷到 `/boot/dtb/` ③ 没重启 |
| 驱动 `insmod` 成功但 `probe` 不执行 | `compatible` 拼写不一致；或节点 `status = "disabled"`；或根本没创建 platform_device（见下条） |
| `/sys/bus/platform/devices/` 里没有该设备 | dtb 里节点不存在 / `status` 不是 okay / `compatible` 缺失 |
| 地址读写全 0 或一读就死机 | `#address-cells`/`#size-cells` 与父节点不一致，`reg` 被切错 |
| overlay 加了 `dtoverlay=` 仍无效 | 行首有 `#`；路径漏了 `/dtb` 前缀（必须是 `/dtb/overlay/xxx.dtbo`，**不带 `/boot`**）；`.dtbo` 没在 overlay 的 `Makefile` 里登记，压根没编出来 |
| configfs 加载报 `Invalid argument`（**只和 ≥v4.20 的内核有关；本板没这个接口，直接看下一行**） | dtbo 不是 `/plugin/` 编出来的；或 `target` 引用的 label 在当前 dtb 里不存在 |
| `dtc` 警告 `reg_format`：`invalid length (16 bytes) (#address-cells == 2, #size-cells == 1)` | **根节点没写 `#address-cells`/`#size-cells`**，dtc 退回规范默认 `<2 1>`，于是 4 个数的 `reg` 被判成"应为 12 字节"。补上 `<2 2>` 即消失（实验 0 亲手撞过一次） |
| `dtc` **完全没输出**、`exit=1` | 把 `dtb` 当 `dts` 喂进去了：`dtc -I dts merge.dtb`（应为 `-I dtb -O dts`）。真正的报错 `FATAL ERROR: Unable to parse input tree` 在 **stderr**，被 `2>/dev/null` 吞掉，于是屏幕上什么都不剩。调试时先别重定向 |
| `mkdir: cannot create directory '/sys/kernel/config/device-tree': Operation not permitted`（加了 `sudo` 也一样） | **4.19 内核没有 configfs overlay 接口**：`drivers/of/` 里只有 `overlay.o`，没有 `configfs.c`（v4.20 才加入）。`CONFIG_OF_OVERLAY=y` 只代表内核能"应用"overlay，不代表有这个运行时入口 | 改用 uEnv：dtbo 放 `/boot/dtb/overlay/` → `uEnv.txt` 加 `dtoverlay=` → `reboot`（每轮一次重启） |
| `dtc` 警告 `unit_address_vs_reg` | 节点名 `@` 后的单元地址与 `reg` 首地址不一致；能编过，但说明节点写错了 |
| 反编译看到 `<0x01>` 一堆数字 | 正常，phandle；不是"树坏了" |
| 属性名写成 `#address_cells` | dtc 不报错、内核不认，纯下划线属性名几乎都是错的 |
| 用 `fdtput` 直接改板上 dtb | 破坏 FDT 校验/结构，可能不开机；改 dtb 必须"改 dts 重编" |
| `/proc/device-tree` 里目录名 `soc` 找不到 | 本板没有 soc 包装层，控制器直接挂根下 |
| 改完 `/boot` 没备份 | `/boot` 只有 124M，坏了没处回滚。动手前 `sudo cp /boot/rk-kernel.dtb{,.bak}`、`sudo cp /boot/uEnv/uEnvLubanCat2N-V3.txt{,.bak}` |

##### 2.2.12 动手实验手册（六个递进实验 0–5，从零到 overlay 生效）

> 本节只给"跑对"的命令与判据；**操作层面的踩坑**（configfs 在本板根本不存在、uEnv 的 `tee`/`sed` 高危操作、`/proc/device-tree` 三次误读、`dtc` 的静默坑、改坏 uEnv 怎么救）见纪实文档**第十六章**。

**安全边界（先记住这四条）**

1. **只玩 overlay，绝不碰主 dtb**：`/boot/dtb/rk3568-lubancat-2n-v3.dtb` 一个字都不改。只往 `/boot/dtb/overlay/` 放 `.dtbo`，再在 uEnv 里加/注释一行 `dtoverlay=`。overlay 出错最多"没生效"；主 dtb 不动就不会"不开机"。
2. 每个实验前 `sudo dmesg -C`，实验后 `dmesg | tail -20` 看有没有 `of_overlay` 相关报错。
3. 所有产物先放板上 `/tmp`（tmpfs，重启自动清），但 **`.dtbo` 最终必须进 `/boot/dtb/overlay/`**——U-Boot 阶段还没有 Linux 的 `/tmp`，读不到。
4. 改 uEnv 之前先 `cp /boot/uEnv/uEnvLubanCat2N-V3.txt{,.bak}`，并确认 `/boot` 还有空间（只剩 76M；单个 dtbo 只有几 KB，不是瓶颈）。

**源文件放哪（先定规矩，否则后面路径全乱）**

overlay 的 `.dts` **只在主机上写**（WSL 或云），板子上没有源码环境。三个位置：

| 位置 | 适合 | 代价 |
|---|---|---|
| **`~/lubancat/dts/`**（本手册用这个） | 自己实验的 overlay | 编译要手敲 `-@` / `cpp -I`，用不了 `make dtbs` |
| `kernel/arch/arm64/boot/dts/rockchip/overlay/` | 要跟内核一起 `make dtbs` 的正式 overlay | 必须登记进该目录 `Makefile` 的 `dtbo-$(CONFIG_CPU_RK3568) +=` 列表，否则不会被编译；还污染只读内核树 |
| 板上 `/tmp` | 只放 `.dtbo` 产物 | **源码别放**：tmpfs，重启即清 |

先建好，后面所有实验都在这个目录里执行：

```bash
mkdir -p ~/lubancat/dts/scratch
cd ~/lubancat/dts
```

约定：`.dts` 源码留在 `dts/`（可进 Git）；`.dtbo`、反编译出来的 `board.dts` 这类生成物丢 `dts/scratch/`（不进 Git，随时可重建）。

两种编译方式（分清哪个需要 cpp）：

```bash
# ① 不含 #include：一条命令
dtc -@ -I dts -O dtb -o lab_hello.dtbo lab_hello.dts

# ② 含 #include <dt-bindings/...>（如 GPIO 宏）：先 cpp 再 dtc
K=~/lubancat/kernel
cpp -nostdinc -I $K/scripts/dtc/include-prefixes -undef -D__DTS__ \
    -x assembler-with-cpp -o /tmp/lab_gpio.pre.dts lab_gpio.dts
dtc -@ -I dts -O dtb -o lab_gpio.dtbo /tmp/lab_gpio.pre.dts
```

`dts/` 下放个 Makefile 省得每次敲（只覆盖无宏那一类）：

```makefile
KERNEL ?= ../kernel
OBJS   := lab_hello.dtbo lab_i2c3.dtbo

all: $(OBJS)
%.dtbo: %.dts
	dtc -@ -I dts -O dtb -o $@ $<
clean:
	rm -f $(OBJS)
```

> `-@` 不能省：它才让 dtc 生成 `__symbols__` / `__fixups__`，overlay 才有办法按 label 定位。

**实验 0：云上沙盘——亲眼看见"合并"（10 分钟，零风险）**

不需要板子，只用 dtc 验证四条规则（同路径合并、同名属性覆盖、新建子节点、label 写错报错）。

```bash
cd ~/lubancat/dts          # 目录已在"源文件放哪"里建好
cat > merge.dts <<'EOF'
/dts-v1/;
/ {
	#address-cells = <2>;          /* 不写这两行的话，dtc 会退回规范默认 <2 1> */
	#size-cells = <2>;             /* 于是 4 个数的 reg 被判成 16 字节 ≠ (2+1)*4，报 reg_format 警告 */
	model = "A";
	uart2: serial@fe660000 { status = "disabled"; reg = <0x0 0xfe660000 0x0 0x100>; };
};
&uart2 { status = "okay"; };
/ { my_led { compatible = "lubancat,my-gpio-led"; }; };
EOF

dtc -I dts -O dtb -o merge.dtb merge.dts
dtc -I dtb -O dts merge.dtb 2>/dev/null      # 把警告吞掉，只看结果
```

> **这一步本身就带一课**：省略根节点的 `#address-cells`/`#size-cells` 时，dtc 不会报错，而是用 **Devicetree 规范的默认值 `<2 1>`**，然后对 `reg` 报一串 `Warning (reg_format): property has invalid length (16 bytes) (#address-cells == 2, #size-cells == 1)`。这条警告正是"父节点的 cells 决定 reg 怎么切"的现场证明——用 `<2 2>` 重编，警告立刻消失。

验收：反编译结果里**只有一个 `/`**，`serial@fe660000` 的 `status` 是 `okay`，`my_led` 存在。再故意写错 `&nosuchlabel { }`，确认 dtc 直接报 `Label or path ... not found`。

**实验 1：设备树考古——把板上真实硬件问清楚（20 分钟，只读）**

```bash
cat /proc/device-tree/model
ls /proc/device-tree | wc -l                      # 子节点数量
fdtget -l /boot/rk-kernel.dtb / | grep -cE 'i2c@|spi@|serial@'
fdtget /boot/rk-kernel.dtb /i2c@fe5c0000 status   # i2c3
fdtget /boot/rk-kernel.dtb /i2c@fe5e0000 status   # i2c5
hexdump -C /proc/device-tree/serial@fe660000/reg
```

验收：能填出这张表（`okay` / `disabled` / 不存在 三种答案）。

| 外设 | 节点路径 | status |
|---|---|---|
| uart2（调试串口） | `/serial@fe660000` | ? |
| i2c3（40pin） | `/i2c@fe5c0000` | ? |
| i2c5（40pin） | `/i2c@fe5e0000` | ? |

**实验 2：第一个 overlay——新建一个节点（30 分钟）**

先确认两件事，它们决定后面用哪套写法：

```bash
# ① 确认 uEnv 与 /boot 空间（本板只能走 uEnv；configfs 在 4.19 不可用，见 2.2.9）
ls -l /boot/rk-kernel.dtb /boot/uEnv/uEnv.txt
grep -vE '^[[:space:]]*#' /boot/uEnv/uEnvLubanCat2N-V3.txt | grep dtoverlay || echo "当前没有启用任何 overlay"
df -h /boot

# ② 主 dtb 里有没有 __symbols__（决定能否用 target = <&label>）
fdtget -l /boot/rk-kernel.dtb / | grep __symbols__ && echo 有符号表 || echo 没有符号表
```

- **有 `__symbols__`** → overlay 里可以用 `target = <&i2c3>;`（推荐；但注意：overlay 用 `-@` 编译时 label 打错**不会**变成编译错误，而是留到加载时报 `Failed to find symbol`，见 2.2.5 第 (4) 条的例外）
- **没有** → 只能 `target-path = "/i2c@fe5c0000";`（写错是静默失败）

> **本板实测结论（2026-12-05）**：`grep -c '__symbols__' board.dts` → **1**，即 `rk3568-lubancat-2n-v3.dtb` **带符号表**（厂商是用 `-@` 编的）。所以**本书所有 overlay 一律用 `target = <&label>`**，路径写法只在 label 不存在时当兜底。
> 同一棵树上拿到的两个关键值：`i2c@fe5c0000` 的 `status = "disabled"`（phandle `0x1fc`），`i2c@fe5e0000` 的 `status = "okay"` 且 `clock-frequency = <0x186a0>`（=100 kHz）。

新建节点的 overlay（`lab_hello.dts`，无 `#include`，可以直接用 dtc）：

```dts
/dts-v1/;
/plugin/;

/ {
	fragment@0 {
		target-path = "/";
		__overlay__ {
			lab_hello {
				compatible = "lubancat,lab-hello";
				greeting = "hello,dts";
				magic-number = <0x1234>;
				status = "okay";
			};
		};
	};
};
```

编译（注意 **`-@`**，overlay 必须带，否则没有 `__fixups__`）：

```bash
cd ~/lubancat/dts
dtc -@ -I dts -O dtb -o lab_hello.dtbo lab_hello.dts
```

上板加载（**本板没有 configfs 接口，只能"放 dtbo + 改 uEnv + 重启"**）：

```bash
# 板上
sudo cp /boot/uEnv/uEnvLubanCat2N-V3.txt{,.bak}          # 先备份，出错好回滚
sudo mkdir -p /boot/dtb/overlay
sudo cp /tmp/lab_hello.dtbo /boot/dtb/overlay/
echo 'dtoverlay=/dtb/overlay/lab_hello.dtbo' | sudo tee -a /boot/uEnv/uEnvLubanCat2N-V3.txt
sudo reboot

# 重启后验证
ls /proc/device-tree/lab_hello                       # 应出现
cat /proc/device-tree/lab_hello/greeting; echo       # hello,dts
hexdump -C /proc/device-tree/lab_hello/magic-number  # 00 00 12 34（大端）
dmesg | grep -iE 'overlay|fdt' | tail -5
```

撤销（每次改 overlay 都要重启一轮，约 30 秒）：

```bash
sudo sed -i 's|^dtoverlay=/dtb/overlay/lab_hello.dtbo|#&|' /boot/uEnv/uEnvLubanCat2N-V3.txt
sudo reboot
# 重启后：ls /proc/device-tree/lab_hello   → No such file or directory
```

验收：重启后 `/proc/device-tree/lab_hello` 存在；注释掉那行再重启后消失。**如果重启后连不上板子**，接串口进系统改回 `.bak`，或把 dtbo 删掉。

> **实测通过（2026-12-05，走 uEnv 路线）**：
> ```console
> $ ls /proc/device-tree/lab_hello
> compatible  greeting  magic-number  name  status     ← 列的是属性名，不是文件
> $ cat /proc/device-tree/lab_hello/greeting; echo
> hello,dts
> $ hexdump -C /proc/device-tree/lab_hello/magic-number
> 00000000  00 00 12 34                                       |...4|
> ```
> 三条经验：① `ls` 设备树节点列的是**属性名**（第一次很容易误以为"没查到"）；② 字符串属性**不带换行**，`cat` 后面要跟 `echo`；③ `0x1234` 在 dtb 里是**大端** `00 00 12 34`，用 `hexdump -C` 才看得对。

**实验 3：改 `status`——把 i2c3 打开（30 分钟）**

```dts
/dts-v1/;
/plugin/;

&i2c3 {
	status = "okay";
};
```

> 若实验 2 查出主 dtb **没有 `__symbols__`**，这一句会加载失败，改成路径写法：
>
> ```dts
> /dts-v1/;
> /plugin/;
> / {
> 	fragment@0 {
> 		target-path = "/i2c@fe5c0000";
> 		__overlay__ { status = "okay"; };
> 	};
> };
> ```

编译（没有 `#include`，不用 cpp）：

```bash
cd ~/lubancat/dts
dtc -@ -I dts -O dtb -o lab_i2c3.dtbo lab_i2c3.dts
```

加载后观察（同样是"改 uEnv + 重启"）：

```bash
# 板上
sudo cp /tmp/lab_i2c3.dtbo /boot/dtb/overlay/
echo 'dtoverlay=/dtb/overlay/lab_i2c3.dtbo' | sudo tee -a /boot/uEnv/uEnvLubanCat2N-V3.txt
sudo reboot

# 重启后
cat /proc/device-tree/i2c@fe5c0000/status      # okay
ls /dev/i2c-*                                  # 多出 i2c-3 说明驱动 probe 成功
sudo modprobe i2c-dev 2>/dev/null; ls /dev/i2c-*   # 若没有 i2c-3，多半是这个模块没加载

# 撤销
sudo sed -i 's|^dtoverlay=/dtb/overlay/lab_i2c3.dtbo|#&|' /boot/uEnv/uEnvLubanCat2N-V3.txt
sudo reboot
cat /proc/device-tree/i2c@fe5c0000/status      # 变回 disabled
```

> ⚠️ 打开 i2c3 会让 i2c 驱动 `probe` 并应用 `pinctrl-0 = <&i2c3m0_xfer>`，**那组引脚会被切到 I2C 功能**。40pin 上这些脚默认空闲，风险很低；但如果这些脚正被别的外设用，那个外设会先失效——卸载 overlay 或重启即恢复。

验收：`status` 能在 `disabled` ↔ `okay` 之间来回切，且 `/dev/i2c-3` 随之出现/消失。这是"**设备树决定设备存在性，而不是驱动决定**"最直观的一次演示。

> **实测通过（2026-12-05）**：
> ```console
> $ cat /proc/device-tree/i2c@fe5c0000/status; echo
> okay
> $ ls /dev/i2c-*
> /dev/i2c-0  /dev/i2c-1  /dev/i2c-3  /dev/i2c-6      ← i2c-3 出现了
> $ ls /proc/device-tree/lab_hello                     ← 两个 overlay 并存，互不影响
> compatible  greeting  magic-number  name  status
> ```
> 板端实测 IP 为 `192.168.1.8`（Windows 侧 `192.168.1.10`），板子 4 核 / 1963 MB / 根分区 47%。

**实验 4：带 GPIO / pinctrl 的节点（40 分钟，需要 cpp）**

一旦 overlay 里要写 `GPIO_ACTIVE_HIGH`、`RK_PA1` 这类宏，就必须先过 cpp（dtc 不做预处理）：

```dts
/dts-v1/;
/plugin/;

#include <dt-bindings/gpio/gpio.h>
#include <dt-bindings/pinctrl/rockchip.h>

/ {
	fragment@0 {
		target-path = "/";
		__overlay__ {
			lab_gpio {
				compatible = "lubancat,lab-gpio";
				led-gpios = <&gpio1 1 GPIO_ACTIVE_HIGH>;   /* GPIO1_A1 */
				pinctrl-names = "default";
				pinctrl-0 = <&lab_gpio_pin>;
				status = "okay";
			};
		};
	};

	fragment@1 {
		target = <&pinctrl>;
		__overlay__ {
			lab_gpio_pins {
				lab_gpio_pin: lab-gpio-pin {
					rockchip,pins = <1 RK_PA1 RK_FUNC_GPIO &pcfg_pull_none>;
				};
			};
		};
	};
};
```

> `&pcfg_pull_none`、`&gpio1`、`&pinctrl` 这些 label 在 overlay 源文件里**没有定义**——靠 `-@` 编成 `__fixups__`，加载时用主 dtb 的 `__symbols__` 解析。

```bash
cd ~/lubancat/dts
K=~/lubancat/kernel
cpp -nostdinc -I $K/scripts/dtc/include-prefixes -undef -D__DTS__ \
    -x assembler-with-cpp -o /tmp/lab_gpio.pre.dts lab_gpio.dts
dtc -@ -I dts -O dtb -o lab_gpio.dtbo /tmp/lab_gpio.pre.dts
```

**本板实测（2026-12-12）**：主 dtb **带符号表**，方案 A 可用，不必退回数值 phandle。

```text
$ fdtget /boot/dtb/rk3568-lubancat-2n-v3.dtb /__symbols__ pcfg_pull_none
/pinctrl/pcfg-pull-none

$ ls /proc/device-tree/pinctrl/ | grep pcfg
pcfg-pull-down  pcfg-pull-none  pcfg-pull-none-smt  pcfg-pull-up ...
```

判据两条：`fdtget ... /__symbols__ <label>` 能返回路径（不是 `FDT_ERR_NOTFOUND`），且 `/proc/device-tree/pinctrl/` 下能看到 `pcfg-*` 节点。

> `ls /proc/device-tree/pinctrl/` 列出的 `acodec`、`bt1120`、`cam`、`can0`、`emmc`、`eth0`… 是**按外设分组的引脚定义**（每个组下才是 `rockchip,pins`），不是 pcfg 节点；pcfg 在字母序靠后，用 `grep pcfg` 单独看。

验收：`hexdump -C /proc/device-tree/lab_gpio/led-gpios` 是 3 个数（phandle + 1 + 1）。

> 注意：**没有驱动时 `pinctrl-0` 不会真正生效**——pinctrl 是驱动 `probe` 时调用 `devm_pinctrl_get()`（或 `devm_gpiod_get()`）才被应用的。所以这一步只能验证"描述写对了"，**引脚复用要到步骤 2.4 写真正取 GPIO 的驱动时才发生**。实验 5/6 的 `labdrv`/`labdev` 只读属性、不碰 GPIO，不会触发引脚切换。

**实验 5：写一个 platform 驱动和它配对（1–2 小时，接上步骤 2.3）**

驱动骨架（`labdrv.c`）：

```c
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>

static int lab_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	const char *s;
	u32 magic;

	if (!of_property_read_string(dev->of_node, "greeting", &s))
		dev_info(dev, "greeting = %s\n", s);
	if (!of_property_read_u32(dev->of_node, "magic-number", &magic))
		dev_info(dev, "magic = 0x%x\n", magic);

	dev_info(dev, "probe ok, node = %pOF\n", dev->of_node);
	return 0;
}

static int lab_remove(struct platform_device *pdev)
{
	dev_info(&pdev->dev, "removed\n");
	return 0;
}

static const struct of_device_id lab_of_match[] = {
	{ .compatible = "lubancat,lab-hello" },
	{ }
};
MODULE_DEVICE_TABLE(of, lab_of_match);

static struct platform_driver lab_driver = {
	.probe  = lab_probe,
	.remove = lab_remove,
	.driver = {
		.name = "lab-hello",
		.of_match_table = lab_of_match,
	},
};
module_platform_driver(lab_driver);

MODULE_LICENSE("GPL");
```

> 两个版本差异藏在这里，别自作聪明改掉：4.19 的 `platform_driver.remove` 返回 **`int`**（6.11 之后才改成 `void`），写成 `void lab_remove(...)` 会报 `initialization of 'int (*)(struct platform_device *)' from incompatible pointer type`；`dev_info` 里的 **`%pOF`** 是打印设备树节点**完整路径**的专用格式符，这里应输出 `/lab_hello`（`np->name` 只给节点名，排查时不够用）。

**目录与 Makefile**（云上 `my_drivers/04_labdrv/`，或 WSL `~/lubancat/labdrv/`）

```makefile
obj-m += labdrv.o
KDIR ?= $(HOME)/lubancat/kernel
ARCH ?= arm64
CROSS_COMPILE ?= aarch64-linux-gnu-

all:
	$(MAKE) -C $(KDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) M=$(CURDIR) modules
clean:
	$(MAKE) -C $(KDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) M=$(CURDIR) clean
```

> ⚠️ 两条命令前的缩进必须是**真 TAB**，不是空格，否则报 `missing separator`。从网页复制最常踩这个，`sed -i 's/^    /\t/' Makefile` 可救。云上容器里 `KDIR` 要改成 `/work/lubancat-driver/kernel`。

**编译与上板（三步）**

```bash
# ① 编（WSL 或云上容器）
make
modinfo labdrv.ko | grep vermagic        # 必须是 4.19.232 SMP mod_unload aarch64

# ② 推到板子
scp labdrv.ko cat@192.168.1.8:/tmp/

# ③ 板上加载
sudo dmesg -C
sudo insmod /tmp/labdrv.ko
dmesg | tail -4
```

**期望 `dmesg`（三行，前缀是"驱动名 设备名"）**

```text
lab-hello lab_hello: greeting = hello,dts
lab-hello lab_hello: magic = 0x1234
lab-hello lab_hello: probe ok, node = /lab_hello
```

再确认"内核建了 device、驱动也挂上了"，然后卸载：

```bash
ls /sys/bus/platform/devices/ | grep lab_hello     # 应出现 lab_hello
ls -l /sys/bus/platform/devices/lab_hello/driver   # 软链指向 lab-hello
sudo rmmod labdrv
dmesg | tail -1                                    # lab-hello lab_hello: removed
```

**负向实验：亲手造出"probe 不来"的三种原因**（各改一处 + 一次重启）

| # | 改动 | 预期现象 | 原因 |
|---|---|---|---|
| ① | 驱动里 `compatible` 改成 `"lubancat,lab-hell"`（少个 o）重编 | `dmesg` 只剩 `taints kernel`，**无任何 probe 输出** | 字符串匹配，一个字符都不行 |
| ② | overlay 里加 `status = "disabled";` 重启 | 同上，且 `/sys/bus/platform/devices/lab_hello` 消失 | `disabled` 不创建 platform_device |
| ③ | 注释 uEnv 那行 `dtoverlay=` 重启 | 同上，`/proc/device-tree/lab_hello` 也不存在 | 驱动在、设备不在 → 不 probe |

> 三种现象**看起来完全一样**（都是安静地不 probe），这就是设备树最难查的地方：内核不报错。判据只能逐层倒退——**树里有节点但没有 platform_device → `status` 的问题；连节点都没有 → overlay 没生效；两者都有但驱动不 probe → `compatible` 的问题**。
>
> 做完记得全部还原（源码改回、`status` 改回 `okay`、uEnv 行取消注释）再重启一次。

**这一步是整章的分水岭**：到这里"设备树描述 → `platform_device` → 驱动 `probe`"这条链已经完整走通一遍。从 2.3 起，同一套骨架开始真正做事——取 GPIO、注册中断、暴露字符设备，而不只是打印。

**通关后可做（可选）：写进 uEnv，让 overlay 每次开机生效**

```bash
sudo cp /boot/uEnv/uEnvLubanCat2N-V3.txt{,.bak}
sudo cp /tmp/lab_hello.dtbo /boot/dtb/overlay/
echo 'dtoverlay=/dtb/overlay/lab_hello.dtbo' | sudo tee -a /boot/uEnv/uEnvLubanCat2N-V3.txt
sudo reboot
# 重启后
ls /proc/device-tree/lab_hello && df -h /boot
```

> 出问题怎么回滚：串口或 SSH 进系统，`sudo cp /boot/uEnv/uEnvLubanCat2N-V3.txt.bak /boot/uEnv/uEnvLubanCat2N-V3.txt` 再重启；如果进不去系统，接串口在 U-Boot 阶段改。

**全部做完怎么收干净（多 overlay 会被反复应用）**

`/boot/dtb/overlay/` 里的 `.dtbo` 和 uEnv 里的 `dtoverlay=` 行是**每次开机都重新应用**的：只删 dtbo 不注释 uEnv，就会出现"那一行指向不存在的文件"；只注释 uEnv 不删 dtbo，磁盘上会越堆越多。所以收摊必须两件事一起做，**且先注释、后删文件**：

```bash
# ① 先注释所有 lab 用的 dtoverlay 行（别把厂商原有的也注释掉）
sudo sed -i 's|^dtoverlay=/dtb/overlay/lab_|#&|' /boot/uEnv/uEnvLubanCat2N-V3.txt
grep -vE '^[[:space:]]*#' /boot/uEnv/uEnvLubanCat2N-V3.txt | grep dtoverlay || echo "已无启用项"

# ② 再删自己放的 dtbo
sudo rm -f /boot/dtb/overlay/lab_*.dtbo
sudo reboot

# ③ 重启后三样都应为空/复原
ls /proc/device-tree/lab_hello 2>&1 | head -1     # No such file or directory
ls /dev/i2c-*                                     # 回到 /dev/i2c-0 /dev/i2c-1 /dev/i2c-6
df -h /boot                                       # 空间仍应宽松（单个 dtbo 只有几 KB）
```

> 顺序反了会怎样：uEnv 那行还在、文件已删，U-Boot 在 `fdt apply` 阶段找不到文件，轻则报错跳过，重则卡在启动阶段——**这正是"先注释、后删文件"的原因**。

**失败对照表（实验 2–5 通用）**

| 现象 | 原因 |
|---|---|
| 重启后节点不出现，`dmesg` 里 `Failed to find symbol` | dtbo 编译时漏了 `-@`（没生成 `__fixups__`）；或 `target = <&label>` 的 label 不在主 dtb 的 `__symbols__` 里 |
| 重启后节点不出现，但 `dmesg` 干净 | uEnv 那行被注释/写错（必须是 `/dtb/overlay/xxx.dtbo`，**不带 `/boot`**）；dtbo 没真放进 `/boot/dtb/overlay/`；`/boot` 是另一份（`ls -l /boot/rk-kernel.dtb` 复查） |
| 节点出现了但内容不对 | `target-path` 写错层级（本板没有 `/soc` 层）；fragment 里漏了 `__overlay__` |
| 驱动 `insmod` 成功但 `probe` 不跑 | `compatible` 差一个字符 / 节点 `status` 不是 okay / 节点不存在（三者之一，现象完全一样） |
| `of_property_read_u32` 返回负值 | 属性名拼错，或属性在别的节点上（`dev->of_node` 不是你以为的那个） |
| 注释 uEnv 行重启后节点还在 | 注释命令没匹配上（`grep dtoverlay` 复查）；或这个节点来自主 dtb，不是 overlay |

##### 2.2.13 本步骤验收（全过才进 2.3）

- [ ] 能说出 `reg = <0x0 0xfe660000 0x0 0x100>` 四个数各是什么，依据是哪个属性
- [ ] 能解释 V3 的 dts 为什么只有几十行
- [ ] 能从 `/proc/device-tree` 找到 uart2 的 `reg` 与 `interrupts`，并 `hexdump` 出来
- [ ] 能反编译板上的 dtb 并确认 40pin I2C3 当前 `status`：`fdtget /boot/rk-kernel.dtb /i2c@fe5c0000 status` → 预期 `disabled`；对照 `fdtget /boot/rk-kernel.dtb /i2c@fe5e0000 status` → 预期 `okay`（i2c3 节点在 `rk3568.dtsi:2944`，默认 disabled；i2c5 被 v2 板级 dts 打开了）。⚠️ 若 `lab_i2c3` 的 `dtoverlay=` 行还开着，这里必然读到 `okay`——先按 2.2.12"收摊"注释掉那行再验，否则会误判成"改 dts 没生效"
- [ ] 手写一个 overlay（**新建**一个节点 + 把某个 `disabled` 控制器改 `okay`），编出 dtbo
- [ ] 把该 dtbo 放进 `/boot/dtb/overlay/`、uEnv 加一行 `dtoverlay=` 后重启，`/proc/device-tree/` 里看得到；注释该行再重启，节点消失（本板无 configfs 接口，见 2.2.9）
- [ ] 能解释为什么写 `/dtb/overlay/x.dtbo` 而不是 `/boot/dtb/overlay/x.dtbo`（uEnv 路径相对 `/boot` 分区根，见 2.2.9"U-Boot 侧"）
- [ ] 会用 `fdtoverlay` 在主机上离线合并并反编译检查，不必每改一次都重启
- [ ] 能列出 overlay 出错时的三种"静默失败"（label 不存在、`status` 没写、`Makefile` 没登记）

##### 2.2.14 驱动开发的标准闭环：dts → dtbo → uEnv → reboot → ko → insmod

到这里 2.2 的所有机制都见过了；把“一个新平台驱动从写 dts 到上板”的固定流程收成一条，后面 2.3～3.8 照抄即可。

```text
1. dts 源码         code/dts/xxx.dts
2. 编译成 dtbo      cpp（若有 #include）→ dtc -@ -I dts -O dtb
3. 拷进 /boot/dtb/overlay/
4. uEnv 加一行      dtoverlay=/dtb/overlay/xxx.dtbo     ← 路径相对 /boot，不带 /boot
5. reboot           让 U-Boot 在开机时把 overlay 叠上去
6. 编译驱动         make（KDIR=~/lubancat/kernel, ARCH=arm64, CROSS_COMPILE=aarch64-linux-gnu-）
7. scp 到板上       /tmp/xxx.ko
8. insmod           dmesg 看 probe
```

**四个必记的细节**

| # | 细节 | 为什么 |
|---|---|---|
| 1 | **第 5 步 reboot 之后才能 `scp` `.ko`**；`reboot` 会清 `/tmp` | `/tmp` 是 tmpfs，重启即清；正确顺序是“重启验证节点 → 再 scp `.ko` → insmod” |
| 2 | uEnv 里写 **`/dtb/overlay/xxx.dtbo`**，**不带 `/boot`** | uEnv 的路径相对 `/boot` 分区根 |
| 3 | 那行 **不能以 `#` 开头**；改前 `cp uEnv{,.bak}` | `#` 就是注释；改坏会开不了机 |
| 4 | **只有改 dts 才要重启；之后改 `.c` 不用** | 节点已在树里；`rmmod` → 重编 → `scp` → `insmod` 即可（秒级） |

**并不是每个实验都走这条流程**

| 场景 | 走法 |
|---|---|
| 平台驱动（`labdrv`、`labdev`、`labkey`、`lab_gpio`、`lab-dht11`） | **overlay + 重启** |
| 虚拟 input（`08_inkey`） | **不用**，代码创建 |
| I2C 从设备调试（`labssd`） | 可不用 dts：`echo labssd 0x3c > /sys/bus/i2c/devices/i2c-3/new_device` |
| SPI 回环（`spidev`） | 要 overlay 开 SPI3，但不用自己写驱动 |

判断依据还是 2.2.3a：**设备必须有“硬件事实”的来源（dts / sysfs 注入 / 代码创建）**。

**上板前先做一次离线预检**（省掉一半重启）：

```bash
fdtoverlay -i ~/lubancat/rk-kernel.dtb -o /tmp/merged.dtb xxx.dtbo
```

报 `Failed to find symbol` 就是 label 拼错了，别带着它上板。

**每轮固定验证**

```bash
# 重启后
ls /proc/device-tree/<节点名>              # 节点在不在
grep -o '<兼容串>' /proc/device-tree/<节点名>/compatible
sudo insmod /tmp/xxx.ko
dmesg | tail -5                             # probe ok / 报错
```

一句话：**“编译 dtbo → 放 overlay 目录 → 改 uEnv → 重启验证节点 → 编译 ko → scp → insmod”**——最容易错的是“先 scp 还是先重启”和“路径带不带 `/boot`”。
#### 步骤 2.3 platform 驱动（4 天）

**目标**：实验 5 的 `labdrv` 只是"打印完就结束"，本节把它变成**真能用的驱动**——`probe` 里注册 `/dev` 节点、暴露 sysfs 属性、用 `devm_*` 管资源、支持同一 `compatible` 的多个节点。

**与 2.2 的分工**：2.2 解决"节点 → `platform_device` → `probe` 这条链通不通"；2.3 解决"`probe` 里怎么写才不出错、出错后怎么定位、多实例怎么互不干扰"。匹配表与取资源的五件套见 **2.2.10**，本节不重复。

##### 2.3.1 本节交付物

| # | 产物 | 判据 |
|---|---|---|
| 1 | `labdev.ko` | `/dev/labdev0` 可读，内容来自 dts 的 `greeting`/`magic-number` |
| 2 | 两个 sysfs 属性 | `/sys/devices/platform/lab-dev0/greeting`、`.../magic` |
| 3 | 一份双节点 overlay | 同一 `compatible` 两个节点 → `/dev/labdev0` 与 `/dev/labdev1` 并存 |
| 4 | 三条负向实验记录 | `-EPROBE_DEFER`、probe 中途失败、misc 名字冲突（2.3.7） |

##### 2.3.2 probe 到底什么时候被调用

复习 2.2.3 的链，这里只强调**三个必须同时成立的条件**，缺一个就安静地不 probe：

1. 驱动已注册（`insmod` 成功，`lsmod` 能看到）
2. 设备节点存在且 `status` 不是 `disabled`（`/sys/bus/platform/devices/lab-dev0` 能看到）
3. `compatible` 与 `of_match_table` **逐字节**相等

第 2 条最容易被忽略：节点在 `/proc/device-tree/` 里存在 ≠ 内核建了 `platform_device`。`status = "disabled"` 的节点被 `of_platform_default_populate()` 直接跳过，`/sys/bus/platform/devices/` 下不会有条目。

**`-EPROBE_DEFER` 的语义**：`probe` 返回它，不代表失败，而是"我的依赖还没就绪，请稍后再试"。典型场景是驱动 A 要用驱动 B 注册的时钟/GPIO/regulator，而 B 还没 `probe`。内核会把设备挂到 deferred 链表，等其它设备 `probe` 完再重试（最多若干轮）。

```bash
# 看有哪些设备在等依赖（CONFIG_DEBUG_FS 打开时）
sudo cat /sys/kernel/debug/devices_deferred
```

> **别拿 `-ENODEV` 当 defer 用**：`-ENODEV` 是"这台机器上就没有这个设备"，内核不会再试，你的驱动永远不 probe。判断标准很简单——换个启动顺序可能就好了 → 用 `-EPROBE_DEFER`；确实不该匹配 → 用 `-ENODEV`。

##### 2.3.3 完整代码：`labdev.c`

```c
// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/slab.h>
#include <linux/idr.h>
#include <linux/uaccess.h>

#define LABDEV_NAME_LEN 16

struct labdev {
	struct miscdevice mdev;
	char name[LABDEV_NAME_LEN];
	const char *greeting;
	u32 magic;
	int id;
};

static DEFINE_IDA(labdev_ida);

static ssize_t labdev_read(struct file *fp, char __user *buf,
			   size_t len, loff_t *off)
{
	struct labdev *lab = container_of(fp->private_data, struct labdev, mdev);
	char kbuf[128];
	int n;

	n = scnprintf(kbuf, sizeof(kbuf), "greeting=%s magic=0x%x\n",
		      lab->greeting, lab->magic);
	return simple_read_from_buffer(buf, len, off, kbuf, n);
}

static const struct file_operations labdev_fops = {
	.owner  = THIS_MODULE,
	.read   = labdev_read,
	.llseek = no_llseek,
};

static ssize_t greeting_show(struct device *dev,
			     struct device_attribute *attr, char *buf)
{
	struct labdev *lab = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE, "%s\n", lab->greeting);
}
static DEVICE_ATTR_RO(greeting);

static ssize_t magic_show(struct device *dev,
			  struct device_attribute *attr, char *buf)
{
	struct labdev *lab = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE, "0x%x\n", lab->magic);
}
static DEVICE_ATTR_RO(magic);

static struct attribute *labdev_attrs[] = {
	&dev_attr_greeting.attr,
	&dev_attr_magic.attr,
	NULL,
};
static const struct attribute_group labdev_group = {
	.attrs = labdev_attrs,
};

static int labdev_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct labdev *lab;
	int ret;

	lab = devm_kzalloc(dev, sizeof(*lab), GFP_KERNEL);
	if (!lab)
		return -ENOMEM;

	/* 属性缺失时给默认值，不要直接 return —— 一份 dts 少写一行就整机不 probe 是很难查的故障 */
	if (of_property_read_string(dev->of_node, "greeting", &lab->greeting))
		lab->greeting = "default-greeting";
	if (of_property_read_u32(dev->of_node, "magic-number", &lab->magic))
		lab->magic = 0;

	lab->id = ida_simple_get(&labdev_ida, 0, 0, GFP_KERNEL);
	if (lab->id < 0)
		return lab->id;

	snprintf(lab->name, sizeof(lab->name), "labdev%d", lab->id);

	lab->mdev.minor = MISC_DYNAMIC_MINOR;
	lab->mdev.name  = lab->name;
	lab->mdev.fops  = &labdev_fops;
	lab->mdev.mode  = 0666;          /* 省掉每次 insmod 后 chmod 的麻烦 */

	platform_set_drvdata(pdev, lab);  /* 必须在建 sysfs 属性之前 */

	ret = misc_register(&lab->mdev);
	if (ret) {
		dev_err(dev, "misc_register failed: %d\n", ret);
		goto err_ida;
	}

	ret = devm_device_add_group(dev, &labdev_group);
	if (ret) {
		dev_err(dev, "add sysfs group failed: %d\n", ret);
		goto err_misc;
	}

	dev_info(dev, "probe ok: node=%pOF id=%d dev=/dev/%s\n",
		 dev->of_node, lab->id, lab->name);
	return 0;

err_misc:
	misc_deregister(&lab->mdev);
err_ida:
	ida_simple_remove(&labdev_ida, lab->id);
	return ret;
}

static int labdev_remove(struct platform_device *pdev)
{
	struct labdev *lab = platform_get_drvdata(pdev);

	misc_deregister(&lab->mdev);
	ida_simple_remove(&labdev_ida, lab->id);
	dev_info(&pdev->dev, "removed: id=%d\n", lab->id);
	return 0;
}

static const struct of_device_id labdev_of_match[] = {
	{ .compatible = "lubancat,lab-dev" },
	{ }
};
MODULE_DEVICE_TABLE(of, labdev_of_match);

static struct platform_driver labdev_driver = {
	.probe  = labdev_probe,
	.remove = labdev_remove,
	.driver = {
		.name           = "labdev",
		.of_match_table = labdev_of_match,
	},
};
module_platform_driver(labdev_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("platform driver demo: misc device + sysfs attributes");
```

**几个不能改的细节**

| 位置 | 为什么 |
|---|---|
| `remove` 返回 `int` | 4.19 的 `platform_driver.remove` 是 `int (*)(struct platform_device *)`；写成 `void` 会报 `incompatible pointer type`（6.11 之后才改 `void`） |
| `devm_kzalloc` 而不是 `kzalloc` | 用 devm 后 `remove`/失败路径都不用写 `kfree`，也天然避免"忘释放" |
| `ida_simple_get` 分配 id | 同一 `compatible` 多节点时，`/dev` 名字必须唯一；用节点名当设备名会在无 `reg` 的节点上撞车 |
| `platform_set_drvdata` 早于 `devm_device_add_group` | `show()` 里 `dev_get_drvdata()` 要能取到；顺序反了会拿到 `NULL` 直接 oops |
| `misc_register` 失败走 `goto err_ida` | 此时 id 已经占用，不还回去会造成 id 泄漏，反复 `insmod` 后 id 一直涨 |

##### 2.3.4 `devm_*` 与错误路径

| 资源 | 申请的 API | 释放 |
|---|---|---|
| 内存 | `devm_kzalloc(dev, ...)` | 自动 |
| 映射 | `devm_ioremap_resource(dev, res)` | 自动 |
| GPIO | `devm_gpiod_get(dev, "led", ...)` | 自动 |
| 中断 | `devm_request_irq(dev, ...)` | 自动 |
| 时钟 | `devm_clk_get(dev, NULL)` | 自动 |
| sysfs 组 | `devm_device_add_group(dev, ...)` | 自动 |
| **misc/字符设备** | `misc_register()` / `cdev_add()` | **不自动**，手动 `misc_deregister` |
| **设备树节点引用** | `of_find_node_by_*()` | **不自动**，`of_node_put()` |

> **devm 的释放时机**：`probe` 返回非 0，或 `remove` 返回之后，内核按**申请的反序**统一释放。所以 `remove()` 里只写"必须手动收尾"的那几样（misc、ida），别再去 `kfree` devm 分配的东西——那会导致 double free。

失败路径有两种写法，4.19 上推荐前者：

```c
/* 推荐：devm + goto 只处理非 devm 资源，层级清楚 */
ret = misc_register(&lab->mdev);
if (ret)
	goto err_ida;
```

##### 2.3.5 sysfs 属性的三条规约

1. **`show()` 返回的是"写进缓冲区的字节数"**，用 `scnprintf(buf, PAGE_SIZE, ...)`；返回 `-EINVAL` 之类会被 `cat` 直接报错。
2. **不要在 `show()` 里 `msleep`、等锁、等硬件**：sysfs 读是同步的，卡住会连带卡住 `udev` 和 `systemd`。要耗时就在 `probe` 里预取、在 `show` 里只做格式化。
3. **属性只读就用 `DEVICE_ATTR_RO`**：它会生成 `dev_attr_xxx`，读写自己实现 `DEVICE_ATTR_RW`，别手写 `struct device_attribute`——字段写错在 4.19 上是编译期报错，但 `show`/`store` 颠倒会静默跑飞。

##### 2.3.6 实验 6：把 `labdrv` 升级成 `labdev`（分三步，别一次写完）

**第 1 步：只加 misc 设备**——在实验 5 的 `labdrv.c` 上加 `mdev` 字段与 `labdev_read()`，`probe` 里 `misc_register`，`remove` 里 `misc_deregister`。上板 `cat /dev/labdev0` 能看到 `greeting=... magic=0x...` 就算过。

**第 2 步：加两个 sysfs 属性**——`devm_device_add_group` + `DEVICE_ATTR_RO`。先 `insmod` 后 `ls /sys/devices/platform/lab-dev0/`，能看到 `greeting`/`magic` 两个文件。

**第 3 步：加第二个节点**，验证多实例隔离。overlay 写法与实验 2 一致（`/plugin/` + `fragment` + `target-path`），加两个节点：

```dts
/dts-v1/;
/plugin/;

/ {
	fragment@0 {
		target-path = "/";

		__overlay__ {
			lab_dev0: lab-dev0 {
				compatible = "lubancat,lab-dev";
				greeting = "hello from node0";
				magic-number = <0x1234>;
				status = "okay";
			};

			lab_dev1: lab-dev1 {
				compatible = "lubancat,lab-dev";
				greeting = "hello from node1";
				magic-number = <0x5678>;
				status = "okay";
			};
		};
	};
};
```

> 两个节点都用 `lubancat,lab-dev` 匹配同一个驱动，但 `greeting`/`magic-number` 不同。**这就是设备树的核心价值**：一份驱动代码，靠 dts 描述出多个实例，不用改一行 C。

编 dtbo、放 `/boot/dtb/overlay/`、uEnv 加 `dtoverlay=`、重启的完整流程见 **2.2.12 实验 2**，不重复。

**实测（2026-12-05，一次通过）**

```console
$ ls /proc/device-tree/ | grep lab-dev
lab-dev0
lab-dev1

$ sudo insmod /tmp/labdev.ko
[  452.010777] labdev lab-dev1: probe ok: node=/lab-dev1 id=0 dev=/dev/labdev0
[  452.011906] labdev lab-dev0: probe ok: node=/lab-dev0 id=1 dev=/dev/labdev1

$ cat /dev/labdev0
greeting=hello from node1 magic=0x5678
$ cat /dev/labdev1
greeting=hello from node0 magic=0x1234

$ cat /sys/devices/platform/lab-dev0/magic     # 0x1234
$ cat /sys/devices/platform/lab-dev1/magic     # 0x5678

$ sudo rmmod labdev
[  541.596508] labdev lab-dev0: removed: id=1
[  541.596797] labdev lab-dev1: removed: id=0
```

**注意 `/dev` 编号和节点名是错开的**：`/dev/labdev0` 属于节点 `lab-dev1`，`/dev/labdev1` 属于 `lab-dev0`。这不是数据串了，原因有两条：

1. `id` 来自 `ida_simple_get()`，分配的是**"第几个被 probe"**，不是节点名里的数字；
2. driver core 遍历 platform 设备、匹配 `compatible` 的顺序**不保证**等于 dts 里的书写顺序；这次 `lab-dev1` 先被 probe，于是拿到 `id=0`。**重启一次顺序可能反过来。**

所以判据要分清：

| 看什么 | 索引依据 | 稳不稳 |
|---|---|---|
| `/sys/devices/platform/lab-devN/` | **节点名** | 稳，永远是节点自己的属性 |
| `/dev/labdevN` | `ida` 分配顺序（probe 顺序） | **不稳**，别在脚本里写死 |

要让 `/dev` 编号稳定，两种正规做法：

```c
/* ① aliases + of_alias_get_id()：内核惯用法（/dev/ttyS3、/dev/i2c-3 都这么稳住的）
 *    dts: aliases { lab0 = &lab_dev0; lab1 = &lab_dev1; };
 */
lab->id = of_alias_get_id(dev->of_node, "lab");
if (lab->id < 0)
	lab->id = ida_simple_get(&labdev_ida, 0, 0, GFP_KERNEL);

/* ② 给节点写 reg，用 reg 当 id
 *    dts: lab-dev0 { reg = <0>; };
 */
if (of_property_read_u32(dev->of_node, "reg", &lab->id))
	lab->id = ida_simple_get(&labdev_ida, 0, 0, GFP_KERNEL);
```

> 三个验收点全过即算通过：两个 `/dev/labdevN` 都有内容、两个 `/sys/.../lab-devN/` 各带 `greeting`/`magic`、两个 `magic` 分别是 `0x1234` / `0x5678`（**数据隔离**）。`rmmod` 后两行 `removed: id=` 对应两个实例，`ida` 也被还回去了。

##### 2.3.7 负向实验（三条，各 5 分钟）

| # | 改法 | 预期现象 | 说明 |
|---|---|---|---|
| ① | `probe` 开头加 `return -EPROBE_DEFER;` | `insmod` **仍然返回 0**（defer 不是失败），但 `/dev/labdevN` 不建；`dmesg` 反复出现 defer；`/sys/kernel/debug/devices_deferred` 里能看到 `lab-dev0`/`lab-dev1` | defer 是"依赖还没就绪，稍后再试"，不是报错；删掉这行重编即恢复 |
| ② | `misc_register` 成功后插 `ret = -EINVAL; goto err_misc;` | `insmod` 返回错误；`/dev/labdevN` 与 sysfs 属性都不存在；**连续 `insmod` 多次，id 始终从 0 开始**（没泄漏） | 验证回滚链 `err_misc` → `misc_deregister` → `err_ida` → `ida_simple_remove`。**必须走 `goto`**，对照实验见下方 |
| ③ | 把 `lab->mdev.name` 写死成 `"labdev0"`，加载两个节点 | 第二个实例 `misc_register` 失败，`dmesg` 报 `-EBUSY` | 名字必须唯一，这就是用 `ida` 的原因 |

> **② 的对照实验（5 分钟，很值得做）**：把上面那行改成裸 `return -EINVAL;`（**不走 `goto`**），其余不变。因为 `devm` 只回收自己管的东西（`devm_kzalloc`、`devm_device_add_group`），而 `misc_register` 和 `ida_simple_get` **不归 devm 管**，于是：
>
> - 第一次 `insmod` 失败，但 `/dev/labdev0` **仍然留在 `/dev` 里**；
> - 再 `insmod` 一次，`ida` 给出 `id=1`，`dmesg` 里 id 一路涨；
> - 删掉 `/dev/labdev0` 也没用——注册表里还挂着它。
>
> 这就是"`goto` 回滚链不是装饰"的实证：**devm 管不到的东西，必须自己还**。改回 `goto` 版本后反复 `insmod`/`rmmod` 五次，id 应始终从 0 开始。

##### 2.3.8 常见报错对照

| 现象 | 原因 | 处理 |
|---|---|---|
| `misc_register failed: -16` | `/dev` 名字重复（`-EBUSY`） | 用 `ida` 分配 id，或检查是否有残留模块 |
| `cat /dev/labdev0` 报 `Operation not permitted` | 设备节点权限 | `mdev.mode = 0666`，或写 udev 规则 |
| `show()` 里 `dev_get_drvdata()` 返回 `NULL` | 忘了 `platform_set_drvdata` 或顺序颠倒 | 见 2.3.3 表格最后一行 |
| `insmod` 成功但 `/dev` 里没有节点 | `misc_register` 被跳过（提前 `return`） | `dmesg` 看 `labdev` 前缀的日志 |
| `rmmod` 报 `Resource temporarily unavailable` | 设备还被打开着（`cat` 没退出） | 先 `lsof /dev/labdev0`，关掉再卸 |
| `probe` 里 `dev_err` 打了但看不出是哪个节点 | 用了裸 `pr_err` | 一律 `dev_err(dev, ...)`，前缀自带设备名 |

##### 2.3.9 本步骤验收（全过才进 2.4）

- [ ] `insmod` 后 `dmesg` 出现 `probe ok: node=/lab-dev0 id=0 dev=/dev/labdev0`
- [ ] `cat /dev/labdev0` 输出 `greeting=hello from node0 magic=0x1234`
- [ ] `cat /sys/devices/platform/lab-dev0/greeting` 与 `.../magic` 各返回一行
- [ ] 两个节点同时加载，`/dev/labdev0`、`/dev/labdev1` 并存，各自读出的 `greeting` 不同
- [ ] `rmmod` 后 `/dev` 节点消失、`ida` 归零（再 `insmod` 仍是 `id=0`）
- [ ] 三条负向实验都复现过，能解释每个现象的成因
- [ ] 能口述"probe 不执行的三种原因"以及怎么逐层倒退定位

##### 2.3.10 与下一步的衔接

2.4 起给这个驱动接上真实硬件：`devm_gpiod_get()` 取 LED 引脚、`pinctrl` 配复用、中断处理按键。届时的 `labdev` 骨架**不用重写**，只在 `probe` 里加资源申请、在 `remove` 里确认 devm 已覆盖——这正是本节把"资源管理"拎出来单练的原因。

#### 步骤 2.4 pinctrl 与 GPIO（3 天）

**目标**：让驱动第一次**真的改变引脚电平**。2.3 的 `labdev` 只会打印和注册 `/dev`；本节把设备树里的 `led-gpios` 变成一根会亮灭的针脚，并搞清"复用"和"电平"是两件不同的事。

**与前后步骤的分工**：2.3 解决"驱动怎么活得久、出错怎么查"；2.4 解决"引脚怎么被正确接管"；2.5 在这个基础上加中断（按键）。

##### 2.4.1 本节交付物

| # | 产物 | 判据 |
|---|---|---|
| 1 | 一份带 pinctrl 的 overlay | `dtc` 编过；`/proc/device-tree/lab-led/` 里有 `pinctrl-0`、`led-gpios` |
| 2 | 驱动 `labled.ko` | `probe` 后 `/sys/devices/platform/lab-led/led` 可读写，写 1 灯亮、写 0 灯灭 |
| 3 | 三条调试命令的输出截图 | `debug/gpio`、`pinmux-pins`、`pinconf-pins` |
| 4 | 四个负向实验记录 | 见 2.4.8 |

##### 2.4.2 先分清三个子系统（概念不混，报错才好查）

| 子系统 | 管什么 | dts 里体现 | 内核 API |
|---|---|---|---|
| **pinctrl** | 引脚**复用**（这根针当 GPIO 还是当 UART_TX）、上下拉、驱动强度 | `pinctrl-names` / `pinctrl-0` / `rockchip,pins` | `pinctrl_select_state()`（多数情况不用手写） |
| **GPIO** | 方向（输入/输出）、电平（0/1） | `led-gpios = <&gpio1 1 GPIO_ACTIVE_HIGH>` | `gpiod_get_value()` / `gpiod_set_value()` |
| **GPIO 控制器** | 一组寄存器，把上面两件事落到硬件 | `gpio1: gpio@fe740000` | 驱动不需要直接碰 |

一句话：**pinctrl 决定"这根针是什么功能"，GPIO 决定"这个功能下输出什么电平"**。所以只写 `gpiod_set_value()` 而不配 pinctrl，针脚可能根本不在 GPIO 功能上，写了也白写——这正是本节的坑。

##### 2.4.3 dts：pinctrl 状态怎么写

```dts
/dts-v1/;
/plugin/;

#include <dt-bindings/gpio/gpio.h>
#include <dt-bindings/pinctrl/rockchip.h>

/ {
	fragment@0 {
		target-path = "/";

		__overlay__ {
			lab_led: lab-led {
				compatible = "lubancat,lab-led";
				led-gpios = <&gpio1 1 GPIO_ACTIVE_HIGH>;   /* GPIO1_A1 */
				pinctrl-names = "default";
				pinctrl-0 = <&lab_led_pin>;
				status = "okay";
			};
		};
	};

	fragment@1 {
		target = <&pinctrl>;

		__overlay__ {
			lab_led_pins: lab-led-pins {
				lab_led_pin: lab-led-pin {
					rockchip,pins = <1 RK_PA1 RK_FUNC_GPIO &pcfg_pull_none>;
				};
			};
		};
	};
};
```

**两个最容易放错位置的地方**

| 内容 | 必须放在 | 放错的后果 |
|---|---|---|
| `lab_led_pin` 引脚组（`rockchip,pins`） | `&pinctrl { }` 里 | 放根节点下，内核不认，复用不生效 |
| `lab_led` 设备节点（`compatible`） | **根节点 `/` 下** | 放进 `&pinctrl { }` 里，它变成 pinctrl 的子节点；pinctrl 不是 `simple-bus`，**不会创建 platform_device，`probe` 永远不执行** |

判据：

```bash
# 设备节点放对了吗：应该在根下，不在 pinctrl 下
ls /proc/device-tree/ | grep lab_led            # 有 → 对
ls /proc/device-tree/pinctrl/ | grep lab_led    # 有 → 放错了层

# 有没有真的建出 platform_device
ls /sys/bus/platform/devices/ | grep lab_led
```

**还有一行不能漏**：`pinctrl-names = "default";`。只写 `pinctrl-0` 而没有 `pinctrl-names`，内核按名字找不到状态会**直接跳过**，复用不生效，且不报错——症状和"驱动没 probe"很像，很难查（见 2.4.5）。

**`rockchip,pins` 那四个数是什么**：

| 位置 | 含义 | 本例 |
|---|---|---|
| 1 | bank 号（0–4） | `1` = GPIO1 |
| 2 | 组内引脚号（`RK_PA0`…`RK_PD7`） | `RK_PA1` = A 组第 1 脚 |
| 3 | 复用功能 | `RK_FUNC_GPIO` = 当普通 GPIO |
| 4 | 电气属性（上下拉/驱动强度） | `&pcfg_pull_none` = 不上下拉 |

**三个必须注意的点**：

1. **`pinctrl-names = "default"` 不能省**。内核只在状态名匹配时才应用，没有这行，`pinctrl-0` 就是死数据。
2. **`pinctrl-0` 是 phandle 列表**，可以写多个 pin group：`pinctrl-0 = <&led_pin &btn_pin>;`。
3. **`target = <&pinctrl>` 依赖主 dtb 的 `__symbols__`**（见 2.2.9 ②）。若主 dtb 没符号表，改成 `target-path = "/pinctrl"`，并把 `&pcfg_pull_none` 换成数值 phandle。

**这些定义哪些已经存在、哪些要你自己写**（最容易搞混的一点）

设备树是分层的：`rk3568.dtsi`（SoC）→ `rk3568-lubancat-2n-v2.dts`（板级）→ `...-v3.dts`（V3 差异）。所以"写 pinctrl"并不是让你从零写一整块，而是**往已有容器里加一个新引脚组**。

| 内容 | 在哪 | 要不要写 |
|---|---|---|
| `pinctrl: pinctrl { }` 控制器节点 | `rk3568.dtsi` | ❌ 已有 |
| `pcfg_pull_none` / `pcfg_pull_up` 等电气属性节点 | `rk3568.dtsi` | ❌ 已有，直接 `&` 引用 |
| 各引脚的复用功能编号（`RK_FUNC_GPIO` 等） | `rk3568-pinctrl.dtsi` | ❌ 已有 |
| 板载外设的引脚组（uart、i2c、`sata_pwr_en`…） | `rk3568-lubancat-2n-v2.dts` 的 `&pinctrl` 块 | ❌ 已有，**别重复定义** |
| **`lab_led_pin` 引脚组** | 不存在 | ✅ **自己写** |
| **`lab_led` 设备节点** | 不存在 | ✅ **自己写** |

换句话说，你新增的只有这两个节点，其余全是"引用现成的"：

```dts
&pinctrl {                          /* 容器已存在，只是往里加子节点 */
	lab_led_pin: lab-led-pin {      /* ← 新增：引脚组 */
		rockchip,pins = <1 RK_PA1 RK_FUNC_GPIO &pcfg_pull_none>;
	};
};

lab_led {                           /* ← 新增：设备节点 */
	compatible = "lubancat,lab-led";
	led-gpios = <&gpio1 1 GPIO_ACTIVE_HIGH>;
	pinctrl-0 = <&lab_led_pin>;     /* 引用上面新加的组 */
};
```

**确认哪些已存在**（源码 + 板上双查）：

```bash
# ① pcfg_pull_none 的定义位置
grep -rn "pcfg_pull_none:" arch/arm64/boot/dts/rockchip/rk3568.dtsi | head

# ② 板级 dts 里已有的 &pinctrl 块（会看到 sata_pwr_en 之类）
grep -n "&pinctrl" arch/arm64/boot/dts/rockchip/rk3568-lubancat-2n-v3.dts

# ③ 板上：pcfg 节点在树里以 /pinctrl/pcfg-pull-none 形式存在
ls /proc/device-tree/pinctrl/ | head -20

# ④ 它是否进了符号表（overlay 能用 &pcfg_pull_none 的前提）
fdtget /boot/dtb/rk3568-lubancat-2n-v3.dtb /__symbols__ pcfg_pull_none
```

**两个必须注意的点**：

1. **不要动 v2 / v3 的主 dts**。里面那些 `&pinctrl { sata_pwr_en { ... } }` 是板厂写的，改错就是不开机；自己的东西一律放 overlay（见 2.2.9 的安全边界）。
2. **label 不能重名**。`lab_led_pin` 若与树里已有 label 冲突，`dtc` 直接报 `duplicate label`；自己写的统一用 `lab_` 前缀，一眼可辨。

> **v2 与 v3 的覆盖关系**：`v3.dts` 先 `#include "rk3568-lubancat-2n-v2.dts"`，再覆盖几处引脚（2.2.7a 逐行解读过）。所以查"某个脚现在被谁用"时**以 v3 为准，同时看 v2 有没有被覆盖**——两个文件对同一节点路径各写一次时，后加载的 v3 生效。

**电气属性怎么选（本板实测可用的 pcfg 节点）**

`ls /proc/device-tree/pinctrl/ | grep pcfg` 在板上跑出来的就是全部可用项：

| 节点 | 含义 | 典型用途 |
|---|---|---|
| `pcfg-pull-none` | 不上下拉 | **推挽输出**：LED、片选、使能脚 |
| `pcfg-pull-up` | 上拉 | **输入/按键**：默认高，按下接地 |
| `pcfg-pull-none-smt` | 不上下拉 + 施密特触发 | 缓慢变化的信号抗抖（按键、光耦） |
| `pcfg-pull-none-drv-level-1/2/3` | 不上下拉 + 驱动强度档位 | 高速/长线：SPI、I2C 长线、时钟 |
| `pcfg-pull-up-drv-level-1/2` | 上拉 + 驱动强度 | 开漏总线补强上拉 |
| `pcfg-output-low-pull-down` | 输出低 + 下拉 | 需要"默认低 + 弱下拉"的使能脚 |

三条经验：

1. **本板没有独立的 `pcfg_pull_down`**（只有 `output-low-pull-down`）。需要下拉时自己定义一个，在 overlay 的 `&pinctrl` fragment 里加：

   ```dts
   lab_pcfg_pull_down: lab-pcfg-pull-down {
       bias-pull-down;
   };
   ```

   然后 `rockchip,pins = <1 RK_PA1 RK_FUNC_GPIO &lab_pcfg_pull_down>;`。

2. **`drv-level` 不是越高越好**：档位越高边沿越陡、功耗和 EMI 越大，短线 I2C/SPI 用 `pull-none` 足够；只有走线长、上拉导致爬升慢时才升档。

3. **按场景对照**：LED（输出）用 `pcfg_pull_none`；按键（输入）用 `pcfg_pull_up` 或 `pcfg_pull_none_smt`（后者需外部上拉）；I2C 用 `pcfg_pull_none`（总线自带外部上拉）。

##### 2.4.4 驱动：gpiod 五件套

```c
// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/gpio/consumer.h>

struct labled {
	struct gpio_desc *led;
};

static ssize_t led_show(struct device *dev, struct device_attribute *attr,
			char *buf)
{
	struct labled *p = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE, "%d\n", gpiod_get_value(p->led));
}

static ssize_t led_store(struct device *dev, struct device_attribute *attr,
			 const char *buf, size_t count)
{
	struct labled *p = dev_get_drvdata(dev);
	unsigned long v;
	int ret;

	ret = kstrtoul(buf, 10, &v);
	if (ret)
		return ret;

	gpiod_set_value(p->led, v ? 1 : 0);
	return count;
}
static DEVICE_ATTR_RW(led);

static struct attribute *labled_attrs[] = {
	&dev_attr_led.attr,
	NULL,
};
static const struct attribute_group labled_group = {
	.attrs = labled_attrs,
};

static int labled_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct labled *p;
	int ret;

	p = devm_kzalloc(dev, sizeof(*p), GFP_KERNEL);
	if (!p)
		return -ENOMEM;

	/* "led" 对应 dts 里的 led-gpios；GPIOD_OUT_LOW = 设为输出且初始低 */
	p->led = devm_gpiod_get(dev, "led", GPIOD_OUT_LOW);
	if (IS_ERR(p->led)) {
		ret = PTR_ERR(p->led);
		dev_err(dev, "get led gpio failed: %d\n", ret);
		return ret;
	}

	platform_set_drvdata(pdev, p);

	ret = devm_device_add_group(dev, &labled_group);
	if (ret) {
		dev_err(dev, "add sysfs group failed: %d\n", ret);
		return ret;
	}

	dev_info(dev, "probe ok: gpio%d value=%d\n",
		 desc_to_gpio(p->led), gpiod_get_value(p->led));
	return 0;
}

static int labled_remove(struct platform_device *pdev)
{
	struct labled *p = platform_get_drvdata(pdev);

	gpiod_set_value(p->led, 0);      /* 卸载时别把灯留在亮的状态 */
	dev_info(&pdev->dev, "removed, led off\n");
	return 0;
}

static const struct of_device_id labled_of_match[] = {
	{ .compatible = "lubancat,lab-led" },
	{ }
};
MODULE_DEVICE_TABLE(of, labled_of_match);

static struct platform_driver labled_driver = {
	.probe  = labled_probe,
	.remove = labled_remove,
	.driver = {
		.name           = "labled",
		.of_match_table = labled_of_match,
	},
};
module_platform_driver(labled_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("platform driver demo: gpio from device tree");
```

**新旧 API 对照**（内核里老代码还在用右边，别跟着抄）：

| 新（推荐） | 旧（遗留） | 说明 |
|---|---|---|
| `devm_gpiod_get(dev, "led", ...)` | `of_get_named_gpio()` + `gpio_request()` | 新 API 直接用 `struct gpio_desc *` |
| `gpiod_set_value(desc, 1)` | `gpio_set_value(33, 1)` | 旧 API 用全局整数编号，编号一变就崩 |
| `gpiod_get_value(desc)` | `gpio_get_value(33)` | |
| `gpiod_direction_output()` | `gpio_direction_output()` | 通常在 get 时用 `GPIOD_OUT_LOW` 一次搞定 |

> **`desc_to_gpio()` 只用于打印**。业务逻辑里别把 `gpio_desc` 转成整数再用旧 API，那就白白放弃了新 API 的类型安全。

##### 2.4.5 pinctrl 到底是谁应用的（关键认知）

你**不需要**在驱动里写 `devm_pinctrl_get()`——**驱动核心在 `probe` 之前就自动绑定了**：

```text
driver_probe_device()
  └─ pinctrl_bind_pins(dev)        ← 这一步读 dts 的 pinctrl-names/pinctrl-0
       └─ 找到 "default" 状态 → pinctrl_select_state()
            └─ 写 RK 的 PMU/GRF 寄存器，把这根针切成 GPIO 功能 + 设置上下拉
  └─ really_probe() → 你的 labled_probe()
```

所以顺序是：**复用先配好 → 你的 `probe` 才被调用**。这也解释了为什么 `pinctrl-names` 写错时，`probe` 里一切正常但针脚没反应。

什么时候才需要手动 `pinctrl`：需要在**运行时切换状态**（如休眠低功耗 `sleep` 状态、不同工作模式的引脚组）时：

```c
struct pinctrl *pc = devm_pinctrl_get(dev);
struct pinctrl_state *st = pinctrl_lookup_state(pc, "sleep");
pinctrl_select_state(pc, st);
```

##### 2.4.6 GPIO 编号与引脚换算

```
全局编号 = bank × 32 + group × 8 + pin
```

| 引脚 | 计算 | 编号 |
|---|---|---|
| `GPIO1_A1` | 1×32 + 0×8 + 1 | **33** |
| `GPIO3_C2` | 3×32 + 2×8 + 2 | 114 |
| `GPIO0_B0` | 0×32 + 1×8 + 0 | 8 |

**但请尽量别用整数编号**：`gpiod` API 里编号只是调试信息，写死编号的驱动换个板子就废。真正要写编号的场景只有两个——老的 sysfs 接口 `/sys/class/gpio/export`（4.19 还在，已弃用）和示波器/万用表对照丝印。

##### 2.4.7 实验 7：一根 GPIO 点亮 LED（1–2 小时）

**接线**：找一个 40pin 上空闲的 GPIO（示例用 `GPIO1_A1`），串一个 1 kΩ 电阻接 LED 到 GND。**先按 V3 丝印确认这个脚没被板载外设占用**，不确定就先用万用表量一下电平。

**步骤**：

```bash
# ① 编 overlay（cpp + dtc，见 2.2.12 实验 4）
# ② 离线验证合并
fdtoverlay -i base.dtb -o merged.dtb lab_led.dtbo
# ③ 上板
scp lab_led.dtbo cat@192.168.1.8:/tmp/
# 板上：
sudo cp /boot/uEnv/uEnvLubanCat2N-V3.txt{,.bak.led}
sudo cp /tmp/lab_led.dtbo /boot/dtb/overlay/
echo 'dtoverlay=/dtb/overlay/lab_led.dtbo' | sudo tee -a /boot/uEnv/uEnvLubanCat2N-V3.txt
sudo reboot
```

重启后：

```bash
# ④ 节点进树了
ls /proc/device-tree/lab-led/

# ⑤ 加载驱动
sudo dmesg -C
sudo insmod /tmp/labled.ko
dmesg | tail -3
# 期望：lab-led lab-led: probe ok: gpio33 value=0

# ⑥ 点灯
echo 1 | sudo tee /sys/devices/platform/lab-led/led
echo 0 | sudo tee /sys/devices/platform/lab-led/led
cat /sys/devices/platform/lab-led/led        # 回读当前电平
```

**验收动作**：写 1 时 LED 亮、写 0 时灭，`cat` 回读与之一致。

> **写 1 灯不亮怎么判断（2026-12-12 实测）**：先看电平有没有真的翻转，别看灯。
>
> ```bash
> echo 1 | sudo tee /sys/devices/platform/lab_gpio/led
> sudo cat /sys/kernel/debug/gpio | grep gpio-33
> # gpio-33  (          |led                 ) out hi   ← 变成 out hi 就说明软件成功
> ```
>
> 显示 `out hi` 但灯不亮 → **那根针上没接负载**，不是驱动问题。板子上周期闪烁的灯属于内核 LED 子系统（`/sys/class/leds/`），与这个 GPIO 无关，也不要去抢（`gpiod_get` 会返回 `-EBUSY`）。
>
> 要物理验证只有两条：接一颗 LED（1 kΩ 串到 GND），或用万用表量——写 1 应 3.3 V、写 0 应 0 V。

##### 2.4.8 负向实验（四种"引脚不听话"，各 10 分钟）

| # | 改法 | 预期现象 | 根因 |
|---|---|---|---|
| ① | dts 里删掉 `pinctrl-names` / `pinctrl-0` | `probe` 成功、`gpiod_set_value` 不报错，但 **LED 毫无反应** | 复用没配，针脚可能还在别的功能上；`pinmux-pins` 显示的不是 gpio |
| ② | 把 `pinctrl-names` 改成 `"defualt"`（拼错） | 同上，且**没有任何报错** | 状态名不匹配，内核找不到状态就跳过 |
| ③ | 用一个已被占用的脚（如板载 UART 的 TX） | `probe` 失败，`dmesg` 打印 `get led gpio failed: -16` | `-EBUSY`：GPIO 已被别的驱动 request |
| ④ | `led-gpios` 改成 `leds-gpios`（属性名错） | `probe` 失败，打印 `get led gpio failed: -2` | `-ENOENT`：找不到属性；`devm_gpiod_get(dev,"led",...)` 只认 `led-gpios` |

> ① 和 ② 是最难查的两类：**驱动不报错、硬件没反应**。判据只有 `debug/pinctrl/*/pinmux-pins` 里那一行的功能名是什么，所以调试顺序永远是"先看复用，再看电平"。

##### 2.4.9 调试三件套

```bash
# ① 谁占了哪个 GPIO（最常用）
sudo cat /sys/kernel/debug/gpio
#   gpio-33  (led                 ) out lo    ← 你的灯
#   gpio-33  (                    ) in  hi    ← 没被 request 的脚

# ② 引脚复用状态（判断 pinctrl 有没有生效）
sudo cat /sys/kernel/debug/pinctrl/*/pinmux-pins | grep -i 'gpio1-1'
#   pin 33 (gpio1-1): UNCLAIMED                        ← 没人用，复用未配
#   pin 33 (gpio1-1): GPIO 33 lab-led                  ← 已被驱动声明，功能是 gpio

# ③ 电气属性（上下拉、驱动强度）
sudo cat /sys/kernel/debug/pinctrl/*/pinconf-pins | grep -i 'pin 33'
```

> ⚠️ **本板实测（2026-12-12）**：`/sys/kernel/debug/pinctrl/` **目录不存在**（`cat .../pinmux-pins` 报 `No such file or directory`）——这版 4.19 的 rockchip pinctrl 没注册 debugfs 节点。所以第 ② 条在本板用不了，判断"复用是否生效"改用两条替代：
>
> 1. `debug/gpio` 里该脚出现、且方向/电平随写入变化（`out lo` ⇄ `out hi`）；
> 2. 万用表量针脚实际电压（3.3 V / 0 V）。
>
> `debug/gpio` 本身是正常的，第 ① 条照旧可用。

装了 libgpiod 还可以 `gpioinfo`，输出更友好：

```bash
sudo apt install gpiod && sudo gpioinfo | grep -A1 33
```

##### 2.4.10 常见报错对照

| 现象 | 原因 | 处理 |
|---|---|---|
| `get led gpio failed: -2` | dts 里没有 `led-gpios`，或属性名前缀与 `devm_gpiod_get` 的 `"led"` 不匹配 | 属性必须叫 `<name>-gpios` |
| `get led gpio failed: -16` | 引脚已被其它驱动占用 | `debug/gpio` 看占用者；换脚或禁用冲突外设 |
| `get led gpio failed: -517` | GPIO 控制器还没 probe 完 | 返回 `-EPROBE_DEFER` 即可，内核会重试 |
| `probe` 成功但灯不亮 | 复用没配 / 状态名拼错 / 极性反了 | 查 `pinmux-pins`；`GPIO_ACTIVE_HIGH` 改 `_LOW` 试 |
| 写 1 灯灭、写 0 灯亮 | `GPIO_ACTIVE_LOW` 的语义：`gpiod_set_value(1)` 会拉低 | 这是**正确行为**，不是 bug |
| `pinmux-pins` 里显示 `UNCLAIMED` | 驱动没 request 这根 GPIO | 检查 `devm_gpiod_get` 是否真的执行到 |
| `cat /sys/.../led` 报 `Permission denied` | 属性默认 0644，写需要 root | 用 `sudo tee` |

##### 2.4.11 本步骤验收（全过才进 2.5）

- [ ] overlay 里 `pinctrl-names` + `pinctrl-0` 齐全，`/proc/device-tree/lab-led/pinctrl-0` 存在
- [ ] `insmod` 后 `dmesg` 打印 `probe ok: gpio33 value=0`
- [ ] `echo 1 > .../led` 灯亮，`echo 0` 灯灭，`cat .../led` 回读一致
- [ ] `debug/gpio` 里能看到 `gpio-33 (led)` 被占用
- [ ] `pinmux-pins` 里 `pin 33` 显示为 gpio 功能且被 `lab-led` 声明（不再是 UNCLAIMED）
- [ ] 四个负向实验都能复现，并能说出各自的判据
- [ ] 能解释"pinctrl 由 driver core 在 probe 前自动应用"，以及为什么删掉 `pinctrl-names` 不会报错

##### 2.4.12 与下一步的衔接

2.5 把同一根针从**输出**改成**输入 + 中断**：dts 里加 `interrupts`、驱动里 `devm_request_irq`，按键按下时触发。2.4 建立的"先看复用、再看电平"的排查顺序会一直用到阶段 3 的 I2C/SPI。

#### 步骤 2.5 中断（4 天）

> **实验 8 开始：2026-12-12**（中断与按键。完成后在 2.5.9 补实测输出与结束日期。）

**目标**：把 2.4 那根"只会输出"的针，换成**输入 + 中断**——按键按下时 CPU 主动被叫醒，而不是靠轮询。这是驱动从"能控制"到"能响应"的分界。

**与前后步骤的分工**：2.4 解决"引脚怎么被正确接管"；2.5 解决"硬件事件怎么变成内核事件"；2.6 在此基础上加 `poll`/`fasync`，让用户态能阻塞等待按键。

##### 2.5.1 本节交付物

| # | 产物 | 判据 |
|---|---|---|
| 1 | 一份带按键节点的 overlay | `/proc/device-tree/lab-key/` 可见，含 `key-gpios`、`pinctrl-0` |
| 2 | 驱动 `labkey.ko` | `probe` 打印 `gpio114 irq=N`；`/proc/interrupts` 出现 `lab-key` 一行 |
| 3 | 按键计数 | 每按一次 `press_count` +1，`dmesg` 有一行 `key pressed` |
| 4 | 一个观察实验记录 | 长按只计一次（边沿触发 + ONESHOT 的效果） |

##### 2.5.2 四个必须先分清的概念

| 概念 | 含义 | 本节的取值 |
|---|---|---|
| **触发方式** | 什么电信号算"一次中断" | `IRQF_TRIGGER_FALLING`（按下从 1→0） |
| **上半部（hardirq）** | 中断上下文，不能睡眠、要极快返回 | 这里直接传 `NULL`，全部放线程 |
| **下半部（threaded）** | 内核线程上下文，**可以 `msleep`** | `labkey_thread()` 里做消抖 + 计数 |
| **`IRQF_ONESHOT`** | 线程执行期间保持中断屏蔽，防止重入 | 与 threaded handler 搭配使用 |

> 为什么本节用 **threaded irq 而不是定时器消抖**：`devm_request_threaded_irq(dev, irq, NULL, thread_fn, ...)` 把整个处理放到内核线程，里面可以直接 `msleep(20)` 等抖动过去，比"硬中断里 `mod_timer` + 定时器回调"少一半代码。1.4 的 `sys_led` 演示过定时器写法，两种都行。

##### 2.5.3 dts：按键节点 + 上拉

```dts
/dts-v1/;
/plugin/;

#include <dt-bindings/gpio/gpio.h>
#include <dt-bindings/pinctrl/rockchip.h>

/ {
	fragment@0 {
		target-path = "/";

		__overlay__ {
			lab_key: lab-key {
				compatible = "lubancat,lab-key";
				key-gpios = <&gpio3 18 GPIO_ACTIVE_LOW>;   /* GPIO3_C2 = 114 */
				pinctrl-names = "default";
				pinctrl-0 = <&lab_key_pin>;
				status = "okay";
			};
		};
	};

	fragment@1 {
		target = <&pinctrl>;

		__overlay__ {
			lab_key_pins: lab-key-pins {
				lab_key_pin: lab-key-pin {
					rockchip,pins = <3 RK_PC2 RK_FUNC_GPIO &pcfg_pull_up>;
				};
			};
		};
	};
};
```

**三个设计点**：

1. **`pcfg_pull_up`**：按键另一端接 GND，平时靠内部上拉拉高；按下变低 → 产生**下降沿**。
2. **`GPIO_ACTIVE_LOW`**：告诉内核"低电平表示按下"，`gpiod_get_value()` 返回 1 表示按下，语义更清楚。
3. **没有写 `interrupts`**：中断号由驱动里 `gpiod_to_irq()` 从 GPIO 推出。写 `interrupts = <18 IRQ_TYPE_EDGE_FALLING>` 也可以，但要保证 bank/pin 与 `key-gpios` 完全一致，写错就是"不触发、不报错"，不值得多一处出错点。

##### 2.5.4 驱动：`labkey.c`

```c
// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/gpio/consumer.h>
#include <linux/interrupt.h>
#include <linux/delay.h>
#include <linux/jiffies.h>

#define LABKEY_DEBOUNCE_MS 20      /* 采样前的等待；实测 20 ms 即可，抖动靠下面的锁定期与稳定松开兜底 */
#define LABKEY_LOCKOUT_MS  300     /* 两次有效按键之间的最小间隔 */
#define LABKEY_RELEASE_MS  50      /* 连续多久高电平才算"真的松开" */

struct labkey {
	struct device *dev;
	struct gpio_desc *key;
	int irq;
	atomic_t press_count;
	unsigned long last_press;      /* jiffies：上一次有效按键的时刻 */
};

static ssize_t press_count_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct labkey *k = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE, "%d\n", atomic_read(&k->press_count));
}
static DEVICE_ATTR_RO(press_count);

static struct attribute *labkey_attrs[] = {
	&dev_attr_press_count.attr,
	NULL,
};
static const struct attribute_group labkey_group = {
	.attrs = labkey_attrs,
};

/* 线程化下半部：可以睡眠，所以能直接 msleep 消抖 */
static irqreturn_t labkey_thread(int irq, void *data)
{
	struct labkey *k = data;
	int i, stable_release = 0;

	/* ① 先等抖动过去 */
	msleep(LABKEY_DEBOUNCE_MS);

	/* ② gpiod_get_value 返回逻辑值（ACTIVE_LOW 已取反）：1 = 按下、0 = 松开。
	 *    为 0 说明刚才只是抖动，直接返回。
	 */
	if (!gpiod_get_value(k->key))
		return IRQ_HANDLED;

	/* ③ 锁定期：抑制极短间隔的重复边沿 */
	if (time_before(jiffies, k->last_press + msecs_to_jiffies(LABKEY_LOCKOUT_MS)))
		return IRQ_HANDLED;
	k->last_press = jiffies;

	atomic_inc(&k->press_count);
	dev_info(k->dev, "key pressed, count=%d\n",
		 atomic_read(k->press_count));

	/* ④ 等"稳定松开"：连续 LABKEY_RELEASE_MS 都是逻辑 0（松开）才算一次按键结束。
	 *    线材回弹造成的二次触碰会晚到几百毫秒，只有这样才能把它归入同一次。
	 *    最多等 4 秒，避免卡死线程。
	 */
	for (i = 0; i < 400; i++) {
		if (!gpiod_get_value(k->key))
			stable_release++;
		else
			stable_release = 0;     /* 又按下去了，重新计时 */

		if (stable_release * 10 >= LABKEY_RELEASE_MS)
			break;
		msleep(10);
	}

	return IRQ_HANDLED;
}

static int labkey_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct labkey *k;
	int ret;

	k = devm_kzalloc(dev, sizeof(*k), GFP_KERNEL);
	if (!k)
		return -ENOMEM;

	k->dev = dev;
	atomic_set(&k->press_count, 0);

	k->key = devm_gpiod_get(dev, "key", GPIOD_IN);
	if (IS_ERR(k->key)) {
		ret = PTR_ERR(k->key);
		dev_err(dev, "get key gpio failed: %d\n", ret);
		return ret;
	}

	k->irq = gpiod_to_irq(k->key);
	if (k->irq < 0) {
		dev_err(dev, "gpiod_to_irq failed: %d\n", k->irq);
		return k->irq;
	}

	platform_set_drvdata(pdev, k);

	/* 上半部传 NULL，处理全部放线程；ONESHOT 防止线程执行期间重入 */
	ret = devm_request_threaded_irq(dev, k->irq, NULL, labkey_thread,
					IRQF_TRIGGER_FALLING | IRQF_ONESHOT,
					"lab-key", k);
	if (ret) {
		dev_err(dev, "request_threaded_irq failed: %d\n", ret);
		return ret;
	}

	ret = devm_device_add_group(dev, &labkey_group);
	if (ret)
		return ret;

	dev_info(dev, "probe ok: gpio%d irq=%d\n",
		 desc_to_gpio(k->key), k->irq);
	return 0;
}

static int labkey_remove(struct platform_device *pdev)
{
	struct labkey *k = platform_get_drvdata(pdev);

	dev_info(&pdev->dev, "removed, total=%d\n",
		 atomic_read(&k->press_count));
	return 0;
}

static const struct of_device_id labkey_of_match[] = {
	{ .compatible = "lubancat,lab-key" },
	{ }
};
MODULE_DEVICE_TABLE(of, labkey_of_match);

static struct platform_driver labkey_driver = {
	.probe  = labkey_probe,
	.remove = labkey_remove,
	.driver = {
		.name           = "labkey",
		.of_match_table = labkey_of_match,
	},
};
module_platform_driver(labkey_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("platform driver demo: gpio key with threaded irq");
```

**几个不能改的细节**：

| 位置 | 为什么 |
|---|---|
| 上半部传 `NULL` | `devm_request_threaded_irq` 允许 hardirq 为 NULL，全部逻辑进线程，最省心 |
| `IRQF_ONESHOT` | 线程执行期间屏蔽该中断线，避免按住时反复入队 |
| `msleep` 而不是 `mdelay` | 线程上下文可以睡眠；`mdelay` 是忙等，会把 CPU 占死 |
| **`gpiod_get_value()` 返回逻辑值** | `GPIO_ACTIVE_LOW` 会被**取反**：**按下 = 1，松开 = 0**。写反了会"偶尔工作"——抖动时偶尔采到反向电平，`cat` 看起来正常，一接 `poll` 就暴露（实测踩过） |
| **③ 300 ms 锁定期** | `IRQF_ONESHOT` 只挡“线程执行期间”的重入，挡不住线程返回后才到的边沿 |
| **④ 等“稳定松开”** | 线材回弹造成的二次触碰会晚到 0.4–0.9 秒，只有“连续高电平 50 ms”才能把它归入同一次按键 |

> **这段代码是最终版（v3）**，不是一次写成的。为什么从“只 `msleep(20)`”逐步演进到“三层防线”，见 **2.5.9** 的三代对比表——那一节记录了每一版实测错在哪里（一次触碰计 2 次、5 次点击计成 8 次）。

##### 2.5.5 实验 8：接线与上板（2026-12-12）

**接线**（用一个轻触按键，一端 GPIO3_C2、一端 GND）：

```text
GPIO3_C2 ──── 按键 ──── GND
```

不需要外部上拉电阻——dts 里的 `pcfg_pull_up` 已经打开内部上拉。

**步骤**：

```bash
# ① 编 overlay（带 #include，走 cpp）
cd ~/lubancat-repo/code/dts
cp lab_gpio.dts lab_key.dts        # 再按 2.5.3 改内容
make lab_key.dtbo

# ② 离线验证
scp cat@192.168.1.8:/boot/dtb/rk3568-lubancat-2n-v3.dtb ./base.dtb   # 首次才需要
fdtoverlay -i base.dtb -o merged.dtb lab_key.dtbo
dtc -I dtb -O dts merged.dtb | grep -A6 'lab_key {'

# ③ 上板
scp lab_key.dtbo cat@192.168.1.8:/tmp/
```

板上：

```bash
sudo cp /boot/uEnv/uEnvLubanCat2N-V3.txt{,.bak.key}
sudo cp /tmp/lab_key.dtbo /boot/dtb/overlay/
sudo sed -i 's|^dtoverlay=.*lab_gpio\.dtbo|#&|' /boot/uEnv/uEnvLubanCat2N-V3.txt
echo 'dtoverlay=/dtb/overlay/lab_key.dtbo' | sudo tee -a /boot/uEnv/uEnvLubanCat2N-V3.txt
grep '^dtoverlay=' /boot/uEnv/uEnvLubanCat2N-V3.txt | sort | uniq -c
sudo reboot
```

**编译并加载驱动**：

```bash
cd ~/lubancat-repo/code/my_drivers/07_labkey
make
modinfo labkey.ko | grep vermagic
scp labkey.ko cat@192.168.1.8:/tmp/

# 板上
sudo dmesg -C
sudo insmod /tmp/labkey.ko
dmesg | tail -2
```

**期望**：

```text
labkey lab_key: probe ok: gpio114 irq=57
```

##### 2.5.6 验证（三条）

```bash
# ① 中断注册成功（最硬的证据）
cat /proc/interrupts | grep lab-key
#   57:     0    0    0    0  gpio1 18 Edge   lab-key      ← 计数随按键增长

# ② 按一次键，计数 +1
cat /sys/devices/platform/lab-key/press_count

# ③ 看内核日志
dmesg | tail -3
#   labkey lab_key: key pressed, count=1
```

> **关键观察**：`/proc/interrupts` 的计数是**硬件中断次数**，`press_count` 是**消抖后认定的按键次数**。两者可能不一致——快速抖动时前者会多、后者被 `msleep(20)` 滤掉一部分，这正是消抖在起作用。

##### 2.5.7 三个观察实验（不写代码，各 3 分钟）

| # | 操作 | 预期 | 说明 |
|---|---|---|---|
| ① | 按住不放 3 秒 | `press_count` 只 +1 | 下降沿只在按下那一刻产生一次；`ONESHOT` 也阻止重入 |
| ② | 快速连按 10 次 | `/proc/interrupts` 的计数 ≥ `press_count` | 抖动被 20 ms 延迟采样滤掉 |
| ③ | 把 `msleep(20)` 注释掉重编 | 一次按键可能 +2～+3 | 亲眼看到"为什么必须消抖" |

##### 2.5.8 常见报错

| 现象 | 原因 | 处理 |
|---|---|---|
| `get key gpio failed: -2` | dts 里没有 `key-gpios` | 属性名必须是 `<name>-gpios` |
| `get key gpio failed: -16` | 该 GPIO 已被其它驱动占用 | 换一个脚，或看 `/sys/kernel/debug/gpio` 谁占了 |
| `gpiod_to_irq failed: -6` | 这个 GPIO 控制器不支持中断 | 换到支持中断的 bank（RK3568 的 GPIO0–4 都支持，一般是别的原因） |
| `request_threaded_irq failed: -22` | 缺 `IRQF_ONESHOT` 或 flags 非法 | 检查 flags 组合 |
| `/proc/interrupts` 里没有 `lab-key` | 中断没注册成功 | 看 `dmesg` 的 `request_threaded_irq failed` |
| 按键没反应，但中断计数在涨 | 极性/上拉配置不对 | 确认 `pcfg_pull_up` + `GPIO_ACTIVE_LOW` |
| 计数乱跳 | 没有消抖 | 确认 `msleep` 真的执行了 |

##### 2.5.9 验收（全过才进 2.6）

> **实验 8 实测（2026-12-12，开始与完成同一天）**。引脚改用 **GPIO1_B0（40，第 36 针）**——原计划的 GPIO3_C2 被系统占用（`debug/gpio` 显示 `gpio-114 ( |disable ) out hi`）。

**节点与中断注册**：

```console
$ ls /proc/device-tree/lab-key/
compatible  key-gpios  name  pinctrl-0  pinctrl-names  status

$ hexdump -C /proc/device-tree/lab-key/key-gpios
00000000  00 00 00 fb 00 00 00 08  00 00 00 01              |............|
#           phandle   8 = B0        1 = ACTIVE_LOW

$ dmesg | tail -1
labkey lab-key: probe ok: gpio40 irq=199

$ cat /proc/interrupts | grep lab-key
199:        205          0          0          0     gpio1   8 Edge      lab-key
```

**三组计数（同一份驱动，三代消抖逻辑）**：

| 版本 | 消抖策略 | 操作 | 中断增量 | 计数增量 | 结论 |
|---|---|---|---|---|---|
| v1 | `msleep(20)` | 碰一下 | 2 | **+2** | 不足：两次边沿相隔 53 ms，都在 20 ms 之后 |
| v2 | `msleep(50)` + 200 ms 锁定期 | 连点 5 次 | +73 | **+8** | 仍不准：杜邦线每次触碰会回弹 0.38–0.87 s |
| **v3** | `msleep(20)` + 300 ms 锁定期 + **等稳定松开（连续 50 ms 高）** | 碰一下 | 2 | **+1** | ✅ 准 |
| v3 | 同上 | 长按 3 秒 | +27 | **+1** | ✅ 一个“按下→松开”周期只算一次 |

**关键经验**：写 `msleep(20)` 只解决“抖动后立刻松开”的情况；**线材回弹造成的二次触碰会晚到几百毫秒**，必须靠“等稳定松开”把它归入同一次按键。`IRQF_ONESHOT` 只保证线程执行期间不重入，管不了线程返回之后才到的边沿。

**⚠️ 2026-12-12 晚修正**：上面 v1–v3 的实测是在**极性写反**的代码上做的——当时判断写的是"0 = 按下"，而 `gpiod_get_value()` 在 `GPIO_ACTIVE_LOW` 下返回逻辑值（**1 = 按下**）。因为抖动能偶尔采到反向电平，计数"看起来正常"，直到 2.6 接上 `poll` 才暴露（`poll` 永远超时）。
>
> 修正极性后重新验证：**插入即计数、按住 3 秒仍只 +1**，结论不变（见 2.6.9）。教训：**错的东西也能"偶尔工作"，只有换一种验证方式才能发现。**

另外：手拿杜邦线点排针的抖动比机械按键脏得多——一次触碰可产生 100+ 次硬件中断。**能用硬件解决（插紧、换短线、加 100 nF 电容）就不要靠软件硬扛**。

- [x] `/proc/device-tree/lab-key/` 存在，`key-gpios`、`pinctrl-0` 都在
- [x] `insmod` 后打印 `probe ok: gpio40 irq=199`
- [x] `/proc/interrupts` 出现 `lab-key` 一行，按一次键计数 +1
- [x] `press_count` 与实际按键次数一致（v3 之后）
- [x] 按住 3 秒只 +1（边沿触发 + ONESHOT + 稳定松开）
- [x] 复现过“一次按键多次计数”（v1 的 20 ms 版、v2 的 5 次点成 8 次）
- [x] 能解释 `/proc/interrupts` 计数与 `press_count` 为什么不同

##### 2.5.10 与下一步的衔接

2.6 在同一份按键驱动上加 `poll`/`fasync`：把 `press_count` 的变化变成 `EPOLLIN` 事件，让用户态不用轮询 `cat`，而是阻塞在 `poll()` 上——那时 `dmesg` 里的一次 `key pressed`，就对应用户态一次 `read()` 返回。

#### 步骤 2.6 阻塞 / poll / 异步通知（3 天）

> **实验 9 开始：2026-12-12**（把按键变成"用户态可阻塞等待的事件"。）

**目标**：2.5 的按键已经能产生中断、能计数，但用户态只能靠 `cat` 轮询 sysfs。本节把按键做成字符设备，让用户态能 **阻塞读**、能 **`poll()` 等待**、能 **收到信号**——这是"驱动向应用通知事件"的三种标准姿势，也是 input 子系统之前必须理解的底层机制。

**与 2.5 的关系**：`labkey` 的 GPIO、中断、消抖、计数**全部保留**，本节只是在它上面加一个字符设备接口。改完的驱动同时具备两套入口：sysfs（查计数）和 `/dev`（等事件）。

##### 2.6.1 本节交付物

| # | 产物 | 判据 |
|---|---|---|
| 1 | `/dev/labkey` 字符设备 | `ls -l /dev/labkey` 存在 |
| 2 | 阻塞读 | `cat /dev/labkey` 会**卡住**，按键后打印一行 |
| 3 | `poll` 支持 | 自写测试程序 `poll()` 阻塞，按下立刻返回 |
| 4 | 异步通知 | `fcntl` 设 `FASYNC` 后，按键触发 `SIGIO` |
| 5 | 一个 20 行左右的 C 测试程序 | 见 2.6.5 |

##### 2.6.2 四种"等事件"的方式，先分清

| 方式 | 用户态写法 | CPU 开销 | 实时性 | 本驱动支持 |
|---|---|---|---|---|
| **轮询** | `while(1) read()` + `sleep` | 高（空转或定时唤醒） | 差（取决于间隔） | 一直可以（读 sysfs） |
| **阻塞读** | `read()` 不返回直到有数据 | 极低（进程睡眠） | 好 | ✅ `O_RDONLY` 打开时默认阻塞 |
| **poll/select** | `poll()` 同时等多个 fd | 极低 | 好 | ✅ 本节实现 |
| **异步信号** | `fcntl(F_SETOWN)` + `FASYNC`，处理 `SIGIO` | 极低 | 最好（事件驱动） | ✅ 本节实现 |

> 真实应用里 `poll` 最常用（能同时等键盘、串口、socket）；信号方式在"驱动主动通知"场景更自然；阻塞读最简单但只能等一个设备。

##### 2.6.3 核心机制：等待队列

驱动侧的套路只有四步：

```c
/* 1. 定义队列（在设备结构里） */
wait_queue_head_t wq;

/* 2. 初始化（probe 里） */
init_waitqueue_head(&k->wq);

/* 3. 有事件时唤醒（中断线程里） */
atomic_inc(&k->event_seq);
wake_up_interruptible(&k->wq);

/* 4. 没事件时睡在这条队列上（read 里） */
wait_event_interruptible(k->wq, 条件为真);
```

**两个必须理解的细节**：

1. **`wait_event_interruptible` 的第二个参数是"条件"**，不是一个"标志位"。内核会在睡眠前后各检查一次，避免"检查完条件、还没睡下去时事件来了"这个竞态（唤醒丢失）。
2. **要区分"事件序号"而不是布尔量**。如果只用一个 `bool has_event`，用户连续按键 3 次、应用只读一次，就会丢 2 次。用递增的 `event_seq` + 已读 `read_seq`，才能保证"每按一次至少读到一次"。

```c
/* 驱动里维护两个序号 */
atomic_t event_seq;   /* 每按一次 +1 */
atomic_t read_seq;    /* 用户读到第几次 */

/* 有事件 = 序号不相等 */
atomic_read(&k->event_seq) != atomic_read(&k->read_seq)
```

##### 2.6.4 驱动改造：在 `labkey` 上加字符设备

**① 结构体与头文件**

```c
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/wait.h>
#include <linux/poll.h>
#include <linux/signal.h>

struct labkey {
	struct device *dev;
	struct gpio_desc *key;
	int irq;
	atomic_t press_count;
	unsigned long last_press;

	/* 2.6 新增 */
	struct miscdevice mdev;
	wait_queue_head_t wq;
	atomic_t event_seq;
	atomic_t read_seq;
	struct fasync_struct *fasync;
};
```

**② open / read / poll / fasync / release**

```c
#define LABKEY_POLL_TIMEOUT_NOTE 0	/* 仅占位，避免忘记 poll 的语义 */

static int labkey_open(struct inode *inode, struct file *fp)
{
	struct labkey *k = container_of(fp->private_data, struct labkey, mdev);

	/* 打开时把"已读序号"对齐到当前事件，避免立刻返回旧事件 */
	atomic_set(&k->read_seq, atomic_read(&k->event_seq));
	return 0;
}

static bool labkey_has_event(struct labkey *k)
{
	return atomic_read(&k->event_seq) != atomic_read(&k->read_seq);
}

static ssize_t labkey_read(struct file *fp, char __user *buf,
			   size_t len, loff_t *off)
{
	struct labkey *k = container_of(fp->private_data, struct labkey, mdev);
	char out[32];
	unsigned int seq;
	int n;

	if (len < 2)
		return -EINVAL;

	/* 非阻塞：没事件立刻返回 EAGAIN */
	if (fp->f_flags & O_NONBLOCK) {
		if (!labkey_has_event(k))
			return -EAGAIN;
	} else {
		/* 阻塞：睡在等待队列上，条件由内核在唤醒前后各查一次 */
		if (wait_event_interruptible(k->wq, labkey_has_event(k)))
			return -ERESTARTSYS;   /* 被信号打断 */
	}

	seq = atomic_read(&k->event_seq);
	atomic_set(&k->read_seq, seq);

	n = scnprintf(out, sizeof(out), "count=%u\n", seq);
	if ((size_t)n > len)
		n = len;
	if (copy_to_user(buf, out, n))
		return -EFAULT;

	return n;
}

static __poll_t labkey_poll(struct file *fp, poll_table *wait)
{
	struct labkey *k = container_of(fp->private_data, struct labkey, mdev);
	__poll_t mask = 0;

	poll_wait(fp, &k->wq, wait);

	if (labkey_has_event(k))
		mask |= EPOLLIN | EPOLLRDNORM;

	return mask;
}

static int labkey_fasync(int fd, struct file *fp, int on)
{
	struct labkey *k = container_of(fp->private_data, struct labkey, mdev);

	return fasync_helper(fd, fp, on, &k->fasync);
}

static int labkey_release(struct inode *inode, struct file *fp)
{
	return labkey_fasync(-1, fp, 0);   /* 清理 fasync 链表，别漏 */
}

static const struct file_operations labkey_fops = {
	.owner   = THIS_MODULE,
	.open    = labkey_open,
	.read    = labkey_read,
	.poll    = labkey_poll,
	.fasync  = labkey_fasync,
	.release = labkey_release,
	.llseek  = no_llseek,
};
```

**③ 中断线程里"发通知"**

在 2.5 的 `labkey_thread()` **计数之后、等"稳定松开"之前**加三行——**按下就发布事件**，不要等松手（实测：放在等松开之后，`poll` 要等你拔线才返回，很容易被误判成"驱动没工作"）：

```c
	atomic_inc(&k->press_count);
	dev_info(k->dev, "key pressed, count=%d\n",
		 atomic_read(&k->press_count));

	/* 2.6 新增：通知所有等待者 */
	atomic_inc(&k->event_seq);
	wake_up_interruptible(&k->wq);          /* 叫醒 read/poll */
	kill_fasync(&k->fasync, SIGIO, POLL_IN); /* 通知 FASYNC 用户 */
```

**④ probe / remove**

```c
	/* probe 里 */
	init_waitqueue_head(&k->wq);
	atomic_set(&k->event_seq, 0);
	atomic_set(&k->read_seq, 0);

	k->mdev.minor = MISC_DYNAMIC_MINOR;
	k->mdev.name  = "labkey";
	k->mdev.fops  = &labkey_fops;
	k->mdev.mode  = 0666;

	ret = misc_register(&k->mdev);
	if (ret) {
		dev_err(dev, "misc_register failed: %d\n", ret);
		return ret;
	}

	/* remove / probe 失败路径里 */
	misc_deregister(&k->mdev);
```

> `misc_register` 要在 `devm_device_add_group` **之前或之后**都行，但失败时要 `misc_deregister`，别漏。

##### 2.6.5 用户态测试程序（板端 `gcc` 直接编）

**① `poll` 版（推荐先测这个）**

```c
/* test_poll.c — 阻塞在 poll 上，按一次键打印一行 */
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <poll.h>

int main(void)
{
	int fd = open("/dev/labkey", O_RDONLY);
	struct pollfd pfd = { .fd = fd, .events = POLLIN };
	char buf[32];

	if (fd < 0) { perror("open"); return 1; }

	for (;;) {
		int ret = poll(&pfd, 1, 5000);      /* 5 秒超时 */

		if (ret < 0) { perror("poll"); break; }
		if (ret == 0) { printf("[timeout] 5 秒无事件\n"); continue; }

		int n = read(fd, buf, sizeof(buf) - 1);
		if (n > 0) { buf[n] = 0; printf("[event] %s", buf); }
	}
	close(fd);
	return 0;
}
```

**② 信号版（验证 `fasync`）**

```c
/* test_sigio.c — 收到 SIGIO 才去读 */
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>

static int fd;

static void on_sigio(int sig)
{
	char buf[32];
	int n = read(fd, buf, sizeof(buf) - 1);

	if (n > 0) { buf[n] = 0; printf("[SIGIO] %s", buf); }
}

int main(void)
{
	fd = open("/dev/labkey", O_RDONLY);
	if (fd < 0) { perror("open"); return 1; }

	signal(SIGIO, on_sigio);
	fcntl(fd, F_SETOWN, getpid());            /* 信号发给本进程 */
	int flags = fcntl(fd, F_GETFL);
	fcntl(fd, F_SETFL, flags | O_ASYNC);      /* 打开异步通知 */

	printf("waiting SIGIO...\n");
	for (;;) pause();
}
```

板端编译：

```bash
gcc -O2 -o test_poll  test_poll.c
gcc -O2 -o test_sigio test_sigio.c
```

##### 2.6.6 实验 9：编译、上板、测试（2026-12-12）

**① 改驱动、编译**

```bash
cd ~/lubancat-repo/code/my_drivers/07_labkey
make
scp labkey.ko cat@192.168.1.8:/home/cat/lab/
```

**② 板上重载**

```bash
sudo rmmod labkey 2>/dev/null
sudo dmesg -C
sudo insmod /home/cat/lab/labkey.ko
dmesg | tail -2
ls -l /dev/labkey
```

期望：`probe ok: gpio40 irq=N`，且 `/dev/labkey` 存在、权限 `crw-rw-rw-`。

**③ 三个测试**

```bash
# 测试 1：阻塞读（会卡住，按一次键才返回一行，Ctrl+C 退出）
sudo cat /dev/labkey

# 测试 2：poll（另开一个终端，按一次键打印一行）
./test_poll

# 测试 3：异步信号
./test_sigio
```

**④ 非阻塞行为**

```bash
# 无按键时立刻返回 EAGAIN（不会卡住）
python3 - <<'EOF'
import os, errno
fd = os.open("/dev/labkey", os.O_RDONLY | os.O_NONBLOCK)
try:
    os.read(fd, 32)
except OSError as e:
    print("errno:", errno.errorcode[e.errno])   # 期望 EAGAIN
EOF
```

##### 2.6.7 四个观察实验

| # | 操作 | 预期 | 说明 |
|---|---|---|---|
| ① | 打开 `test_poll` 后不按键 | 每 5 秒打印 `[timeout]` | 超时正确返回，CPU 不空转 |
| ② | 按住键 3 秒 | 只打印一行 | 2.5 的消抖逻辑仍然生效 |
| ③ | 不打开任何进程，连按 5 次，再 `cat /dev/labkey` | 只读到**当前** `count=N`，不是 5 行 | `open` 时把 `read_seq` 对齐到当前事件——**事件不排队**，这是本实现的语义选择 |
| ④ | `test_sigio` 里按 Ctrl+C，再 `ps` | 进程退出、无残留 | `release` 里 `fasync(-1, ...)` 清理正确 |

> ③ 是设计取舍：本驱动只保证"有新事件能叫醒你"，不保证"每个事件都排队送达"。真实设备（如 input 子系统）会用环形缓冲区保存每个事件；要做到那样，得在结构里加 `kfifo`。

##### 2.6.8 常见报错

| 现象 | 原因 | 处理 |
|---|---|---|
| `cat /dev/labkey` 立刻返回、不阻塞 | `read` 里没写 `wait_event_interruptible` | 检查阻塞分支 |
| `poll` 永远超时，但按键有 `dmesg` | 中断线程里忘了 `wake_up_interruptible` | 补上，且要在 `event_seq++` 之后 |
| `poll` 立刻返回但不按键 | `open` 里没对齐 `read_seq` | 按 2.6.4 ② 的 `open` 实现 |
| `read` 返回 `-EAGAIN` 但你以为是 bug | 用了 `O_NONBLOCK` 且无事件 | 正常行为 |
| 程序收到 SIGIO 但 `read` 返回 `-EAGAIN` | 信号到达时事件已被别的 fd 读走 | 单进程单 fd 场景不会出现；多进程要加锁 |
| `misc_register failed: -16` | `/dev/labkey` 名字被占 | 确认没有残留模块 |
| 卸载后 `dmesg` 报 `BUG: ... fasync` | `release` 里漏了 `fasync(-1, ...)` | 按 2.6.4 ② 补 |

##### 2.6.9 验收（全过算阶段 2 结束）

> **实验 9 实测（2026-12-12，开始与完成同一天）**。三条路径全部通过：

```text
$ ls -l /dev/labkey
crw-rw-rw- 1 root root 10, 60 ... /dev/labkey

$ cat /dev/labkey            # 阻塞读：插入杜邦线打印一行
count=1
count=2

$ ./test_poll                # poll：插入瞬间返回，未插入时 5 秒超时
[timeout] 5 秒无事件
[timeout] 5 秒无事件
[event] count=1
[timeout] 5 秒无事件
[event] count=2

$ ./test_signal              # SIGIO：插入瞬间收到信号
waiting SIGIO... (插拔杜邦线，Ctrl+C 退出)
[SIGIO] count=4
[SIGIO] count=5

$ python3 -c '...O_NONBLOCK 读...'
errno: EAGAIN
```

**这轮踩到的两个坑**（比顺利跑通更有价值）：

| 坑 | 现象 | 根因 |
|---|---|---|
| **极性反了** | `cat` 能打印（看似正常），`poll` 永远超时；偶尔在"松动瞬间"冒出一次事件 | 代码写的是"0 = 按下"，但 `gpiod_get_value()` 返回**逻辑值**（ACTIVE_LOW 取反），实际 **1 = 按下**。抖动能偶尔采到反向电平，所以错的东西也会"偶尔工作" |
| **通知时机** | 插入后无事件，要等拔出（松手）才打印 | `wake_up`/`kill_fasync` 放在"等稳定松开"之后；改为**计数后立刻通知**，事件才与"按下"对齐 |

- [x] `/dev/labkey` 存在，`cat` 会阻塞，插入后打印 `count=N`
- [x] `test_poll` 能阻塞等待，插入瞬间返回，无事件时 5 秒超时
- [x] `test_signal` 收到 `SIGIO` 后读出一行
- [x] `O_NONBLOCK` 下无事件时返回 `EAGAIN`
- [x] 按住 3 秒只产生一次事件（2.5 的消抖仍有效）
- [x] 能说清 `wait_event_interruptible` 的条件参数为什么能避免"唤醒丢失"
- [x] 能说清 `event_seq` / `read_seq` 两个序号的作用
- [x] 知道**两个进程同时读会抢事件**（`event_seq`/`read_seq` 是设备级，不是 per-fd）——这正是 input 子系统要解决的

##### 2.6.10 与阶段 3 的衔接

到这里，"中断 → 消抖 → 等待队列 → poll/信号"这条链就走完了。阶段 3 的 **3.1 input 子系统** 本质上是把这套东西标准化：内核帮你做 `event_seq` 排队（`kfifo`）、帮你做 `poll`、把事件按 `EV_KEY`/`EV_SYN` 编码，用户态用 `evtest` 就能看。**先自己实现一遍，再看 input 子系统，才知道它替你做了什么。**

---

### 阶段 3 子系统速通（第 8–13 周）

**原则**：不追求深挖每个子系统，而是**每个都跑通一个最小可用驱动**。顺序建议按"由简到繁"。

#### 3.1 input 子系统（3 天）

> **实验 10 开始：2026-12-12**（把按键交给 input 子系统，用户态用 `evtest` 就能看到。）

**目标**：2.6 里我们自己实现了"等待队列 + `poll` + 事件序号"，那是**手搓版的事件通知**。本节把同样的按键改用内核的 **input 子系统**——它替你做了 `kfifo` 排队、`poll`、标准事件编码、多进程各自一份队列。做完之后你会看清"框架到底替你做了什么"。

**与 2.6 的关系**：`labkey.c` 的 GPIO、中断、消抖、`/dev/labkey` **全部保留**，再加一个 input 设备。同一个按键、同一份驱动，同时提供两种接口——正好对比。

##### 3.1.0 先建立整体认知：input 干了什么、怎么验证

**它替你做三件事**——这三件事，正是"没有 input 子系统时每个输入设备都要重复解决的问题"。

**第一件，统一事件模型。** 不管键盘、鼠标、触摸屏还是板上一颗按键，内核都用同一个三元组描述事件：`type` 说"哪一类"（按键/相对位移/绝对坐标），`code` 说"具体哪一个"，`value` 说"值多少"（按下 1、抬起 0）。并且规定一帧必须以 `SYN_REPORT` 收尾，作为"这一批交付完毕"的边界。于是用户态不需要懂你的硬件，只需要懂 `(type, code, value)`。

**第二件，统一用户态入口。** 驱动只要 `input_register_device()` 一次，内核自动生成 `/dev/input/eventN`；`evdev` 这一层负责多客户端（多个进程同时读、各自拿到完整事件）、阻塞/非阻塞、时间戳、事件缓冲。这些你不用再写一遍——2.6 的 `labkey` 自己 `misc_register` 出一个 `/dev/labkey` 并把读、poll、fasync 全手搓了一遍，正是两者的本质差别。

**第三件，统一能力声明与键码语义。** 驱动必须显式声明"能产生哪类事件、哪些键"（能力位）。`KEY_A`、`KEY_ENTER` 这些编号是全系统一致的；桌面环境、`libinput`、`udev` 靠能力位判断"这是什么设备、该怎么处理"。设备声明了 `EV_KEY`，内核甚至会自动挂一个 `kbd` handler 把它当键盘。

> 一句话：**input 是"输入设备的通用接口"——驱动只负责把物理事件翻译成标准三元组并上报，其余全归框架。**

**一条按键事件的完整路径**

```text
你的驱动                      input core                   handlers           用户态
────────────────────────────────────────────────────────────────────────────────────
input_report_key(dev,KEY_A,1)
      │  进入 input_event()  │
      ├──────────────────────▶ 查能力位(keybit)：没声明就丢弃
      │                       分发 handle → 每个 handler 一份
      │                            ├──▶ evdev   → 写进 /dev/input/eventN 缓冲 ──▶ read()
      │                            ├──▶ kbd     → 键盘映射（TTY）
      │                            └──▶ 厂商私有（本板有 dmcfreq）
input_sync(dev)               ← 产生 EV_SYN，evdev 才真正交付
```

两个必须记住的点：

- **能力位是契约**：`input_report_key()` 先查 `keybit`，没声明的键**静默丢弃**，不报错、不打日志；
- **`input_sync()` 是提交**：事件先落缓冲，`SYN_REPORT` 到了才交付给用户态。

**它不负责什么**（边界同样重要）

- 不读硬件：GPIO、中断、消抖、电平极性全是你的驱动的事；
- 不定义语义：`KEY_A` 代表字母 A 还是某个快捷键，由上层决定；
- 不保证编号稳定：`inputN` 来自 input 的 ida，`eventN` 来自 evdev 自己的 ida，两者**独立、都会变**（实测遇到过 `input5 ↔ event3`）；
- 不做设备发现：设备树有节点、驱动 `probe` 过，才轮到它。

**验证要分五层**（从内核内部往外，任何一层不通都表现为"没反应"，分层才能定位）

| 层 | 看什么 | 命令/位置 | 这一层能证明什么 | 不通说明什么 |
|---|---|---|---|---|
| 1 注册层 | 设备进内核了吗 | `lsmod`、`dmesg \| tail`、`ls /dev/input/` | `input: <name> as .../inputN` 出现 | 驱动没 probe 或注册失败 |
| 2 能力层 | 它宣称能做什么 | `/proc/bus/input/devices` 的 `B: EV=`/`B: KEY=`、`capabilities/*`、`evtest` 头部 | 能力位与代码声明逐位对得上 | 少一位 → 用户态永远收不到，且不报错 |
| 3 事件层 | 报的是什么 | `evtest` + 另一终端触发 | `code`/`value` 正确、每条后跟 `SYN_REPORT` | 计数涨而事件无 → 交付边界（sync）问题 |
| 4 字节层 | 用户态拿到的线格式 | `hexdump -C /dev/input/eventN` | 24 字节：时间戳16 + type2 + code2 + value4 | 解析错/字节序错 |
| 5 生命周期层 | 卸载后干不干净 | `rmmod` 后 `ls /dev/input/`、`grep -c 名字`、`dmesg` | 节点消失、计数归 0、无 oops | 泄漏、叠加、野指针 |

> 这套"五层验证法"不止用于 input：3.2 的 I2C、3.3 的 SPI、3.4 的 PWM 都能套同一个框架——**注册层 → 能力/配置层 → 数据层 → 字节层 → 生命周期层**。

**四个观察实验各自拆的是哪一层**（详见 3.1.12）

| 实验 | 破坏点 | 首层失败位置 | 判据 |
|---|---|---|---|
| ① 去 `input_sync` | 交付边界 | 第 3 层 | 计数涨、事件为零 |
| ② 去 `input_set_capability` | 能力约定 | 第 2 层 | `B: EV=1`、`B: KEY=` 整行消失、`evtest` 只剩 `EV_SYN` |
| ③ 去 `input_unregister_device` | 生命周期 | 第 5 层 | `rmmod` 后计数仍 1、叠加到 2/3、读 `/proc` 即 Oops |
| ④ 改 `KEY_ENTER` | 语义选择 | 第 3 层（能力层正常） | `code 28`，`Supported events` 不变 |

所以那四个实验不是四个技巧，而是在**逐个拆掉"注册、能力、交付、释放"四份契约**。

**验收清单**（每项独立可判）

- [ ] `dmesg` 有 `input: <name> as /devices/.../inputN`
- [ ] `/dev/input/` 出现新的 `eventN`
- [ ] `B: EV=`/`B: KEY=` 与代码里声明的能力位**逐位**对得上
- [ ] `evtest` 的 `Supported events` 与能力位一致
- [ ] 触发后 `code`/`value` 正确，且每条后跟 `SYN_REPORT`
- [ ] `hexdump` 的字节能与 `evtest` 的解读互相印证
- [ ] `rmmod` 后节点消失、计数归 0、无 oops
- [ ] 连续 `insmod`/`rmmod` 三次，设备数只在 0 与 1 之间，不叠加
##### 3.1.1 本节交付物

| # | 产物 | 判据 |
|---|---|---|
| 1 | dts 加 `linux,code` | `/proc/device-tree/lab-key/linux,code` 可读 |
| 2 | 驱动注册 input 设备 | `dmesg` 出现 `input: lab-key as /devices/.../input/inputN` |
| 3 | `evtest` 能看到事件 | 按下打印 `KEY_ENTER` value 1，松手 value 0 |
| 4 | 多进程各拿一份 | 两个 `evtest` 同时开，按键时**两个都能看到** |

##### 3.1.2 input 子系统替你做完了什么（对比 2.6）

| 能力 | 2.6 自己实现 | input 子系统 |
|---|---|---|
| 事件排队 | ❌ 没有（`event_seq`/`read_seq` 只能"有新事件"，不排队） | ✅ 每个 fd 一个 `kfifo` |
| 多进程 | ❌ 互相抢（设备级计数器） | ✅ 各拿一份完整事件流 |
| `poll`/阻塞 | ✅ 手写 `wait_queue` + `poll` | ✅ 框架实现 |
| 事件编码 | ❌ 自己定格式（`count=N`） | ✅ 标准 `struct input_event`（type/code/value/时间戳） |
| 设备节点 | 自己 `misc_register` | ✅ `/dev/input/eventN` 自动创建 |
| 键码语义 | ❌ 无 | ✅ `KEY_ENTER`、`KEY_VOLUMEUP`… 全系统统一 |

一句话：**2.6 是"能跑"，input 是"通用"**。系统里所有键盘、触摸屏、遥控器都走这套，桌面环境（X/Wayland/libinput）只认它。

##### 3.1.3 四个基本概念

| 概念 | 含义 | 例子 |
|---|---|---|
| `struct input_dev` | 一个输入设备对象 | 你的按键 |
| **能力位**（capability） | 这个设备能报哪类事件 | `set_bit(EV_KEY, ...)`、`set_bit(KEY_ENTER, ...)` |
| **事件** | `(type, code, value)` 三元组 | `(EV_KEY, KEY_ENTER, 1)` = 按下 |
| **`EV_SYN`** | "这一批事件到此结束"的分隔符 | 每次 `input_report_key()` 后必须 `input_sync()` |

`type` 常见值：`EV_KEY`（按键）、`EV_REL`（相对位移，鼠标）、`EV_ABS`（绝对坐标，触摸屏）、`EV_SYN`（同步）。

**`input_sync()` 为什么不能省**：内核会把你 report 的多个事件攒在同一个包里，只有 `SYN_REPORT` 才让用户态"看到整包"。漏了它，事件会一直压着，`evtest` 什么都不打印。

##### 3.1.4 dts：加一个键码属性

只需要在现有节点里加一行（键码宏来自 `<dt-bindings/input/input.h>`）：

```dts
#include <dt-bindings/input/input.h>

/ {
	fragment@0 {
		target-path = "/";
		__overlay__ {
			lab_key: lab-key {
				compatible = "lubancat,lab-key";
				key-gpios = <&gpio1 8 GPIO_ACTIVE_LOW>;
				pinctrl-names = "default";
				pinctrl-0 = <&lab_key_pin>;
				linux,code = <KEY_ENTER>;      /* ← 新增：上报哪个键 */
				status = "okay";
			};
		};
	};
	...
};
```

> 为什么用 `linux,code` 而不是自定义属性名：这是 **gpio-keys** 约定的标准属性，`Documentation/devicetree/bindings/input/gpio-keys.txt` 里写着。跟着约定走，将来把驱动换成内核自带的 `gpio-keys` 也能直接用。

##### 3.1.5 驱动改造：在 `labkey` 上加 input 设备

**① 头文件与结构体**

```c
#include <linux/input.h>

struct labkey {
	...
	struct input_dev *input;     /* 新增 */
	u32 keycode;                 /* 新增 */
};
```

**② probe 里注册 input 设备**（放在 `misc_register` 之后）

```c
	/* 读键码，缺省用 KEY_ENTER */
	if (of_property_read_u32(dev->of_node, "linux,code", &k->keycode))
		k->keycode = KEY_ENTER;

	k->input = devm_input_allocate_device(dev);
	if (!k->input)
		return -ENOMEM;

	k->input->name    = "lab-key";
	k->input->phys    = "labkey/input0";
	k->input->dev.parent = dev;

	/* 声明能力：能报 EV_KEY，具体键码是 k->keycode */
	input_set_capability(k->input, EV_KEY, k->keycode);

	ret = input_register_device(k->input);
	if (ret) {
		dev_err(dev, "input_register_device failed: %d\n", ret);
		return ret;
	}
```

**③ 中断线程里上报事件**

在 2.6 的 `atomic_inc(&k->event_seq)` 附近，加"按下"和"松开"两次上报：

```c
	atomic_inc(&k->press_count);
	dev_info(k->dev, "key pressed, count=%d\n",
		 atomic_read(&k->press_count));

	/* 按下：报 1 并同步 */
	input_report_key(k->input, k->keycode, 1);
	input_sync(k->input);

	/* 2.6 的通知（/dev/labkey 那套，保留） */
	atomic_inc(&k->event_seq);
	wake_up_interruptible(&k->wq);
	kill_fasync(&k->fasync, SIGIO, POLL_IN);

	/* 等稳定松开 */
	for (i = 0; i < 400; i++) {
		if (!gpiod_get_value(k->key))
			stable_release++;
		else
			stable_release = 0;
		if (stable_release * 10 >= LABKEY_RELEASE_MS)
			break;
		msleep(10);
	}

	/* 松开：报 0 并同步 */
	input_report_key(k->input, k->keycode, 0);
	input_sync(k->input);
```

**为什么松开也要报**：input 的事件模型是"状态变化"，按下报 1、松开报 0，用户态才知道按键结束了。只报 1 不报 0，`evtest` 会显示一直按着。

> `devm_input_allocate_device()` 申请的设备，卸载时由 devres 自动 `input_unregister_device`，不用手写。

##### 3.1.6 实验 10：编译、上板、验证（2026-12-12）

**① 改 dts、编 dtbo、上板**（按 2.2.9「标准上板动作」五步）

```bash
cd ~/lubancat-repo/code/dts
make lab_key.dtbo
fdtoverlay -i base.dtb -o merged.dtb lab_key.dtbo
dtc -I dtb -O dts merged.dtb | grep -A6 'lab-key {'
# 期望多出一行：linux,code = <0x1c>;    （KEY_ENTER = 28 = 0x1c）
```

**② 编驱动、上板**

```bash
cd ~/lubancat-repo/code/my_drivers/07_labkey
make
scp labkey.ko cat@192.168.1.8:/home/cat/lab/
```

板上：

```bash
sudo rmmod labkey 2>/dev/null
sudo dmesg -C
sudo insmod /home/cat/lab/labkey.ko
dmesg | grep -Ei 'probe ok|input'
```

期望两行：

```text
labkey lab-key: probe ok: gpio40 irq=199 dev=/dev/labkey
input: lab-key as /devices/platform/lab-key/input/input3
```

**③ 找设备节点**

```bash
cat /proc/bus/input/devices | grep -A4 'lab-key'
# 或
grep -l 'lab-key' /sys/class/input/event*/device/name 2>/dev/null
```

**④ 用 evtest 看事件**

```bash
sudo apt install -y evtest        # 板上有网才装；装不上就用下面的 test_input
sudo evtest /dev/input/event3     # 换成上一步查到的编号
```

按一次键，应看到：

```text
Event: time 1234.567890, type 1 (EV_KEY), code 28 (KEY_ENTER), value 1
Event: time 1234.567890, -------------- SYN_REPORT ------------
Event: time 1234.612345, type 1 (EV_KEY), code 28 (KEY_ENTER), value 0
Event: time 1234.612345, -------------- SYN_REPORT ------------
```

**⑤ 没有 evtest 时用自写程序**（源码放仓库 `07_labkey/test_input.c`）

```c
/* test_input.c — 读 /dev/input/eventX，打印 type/code/value */
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <linux/input.h>

int main(int argc, char **argv)
{
	struct input_event ev;
	int fd = open(argv[1], O_RDONLY);

	if (fd < 0) { perror("open"); return 1; }

	for (;;) {
		if (read(fd, &ev, sizeof(ev)) != sizeof(ev)) { perror("read"); break; }
		printf("type=%u code=%u value=%d\n", ev.type, ev.code, ev.value);
	}
	return 0;
}
```

```bash
gcc -O2 -o test_input test_input.c
sudo ./test_input /dev/input/event3
```

期望：

```text
type=1 code=28 value=1
type=0 code=0 value=0
type=1 code=28 value=0
type=0 code=0 value=0
```

（`type=0` 就是 `EV_SYN`，`value=0` 是 `SYN_REPORT`）

##### 3.1.7 三个观察实验（重点在第一个）

**① 两个进程同时 `evtest`（对比 2.6）**

开两个终端，各跑一次 `sudo evtest /dev/input/event3`，然后按键：

- **两个终端都能看到完整事件** ✅
- 还记得 2.6 吗？两个进程读 `/dev/labkey` 会**互相抢**——因为那里只有设备级 `event_seq`

**这就是 input 子系统的核心价值**：每个打开的 fd 有自己的 `kfifo`，事件被复制给所有订阅者。桌面环境（X、Wayland、libinput）能同时"看"键盘，靠的就是这个。

**② 只报按下不报松开**

注释掉松开那句 `input_report_key(..., 0)`，再按一次：`evtest` 会显示按下后**一直没松开**。说明事件是"状态变化"，不是"通知"。

**③ 漏 `input_sync()`**

注释掉两处 `input_sync()`，`evtest` **什么都不打印**——事件被压在缓冲里，没有 `SYN_REPORT` 不会递送。

##### 3.1.8 常见报错

| 现象 | 原因 | 处理 |
|---|---|---|
| `dmesg` 没有 `input: lab-key as ...` | `input_register_device()` 失败 | 看 `input_register_device failed: N` 的返回值 |
| `evtest` 里看不到设备 | 打开的设备节点不对 | `cat /proc/bus/input/devices` 对照名字 |
| 按键无任何事件 | 漏 `input_sync()`；或键码没 `set_capability` | 两处都检查 |
| `input_set_capability` 后仍报"不支持该键" | 只设了 `EV_KEY` 但没设具体键码 | `input_set_capability(dev, EV_KEY, keycode)` 一句到位 |
| 按下有事件、松开没有 | 松开分支没写 `input_report_key(..., 0)` | 补上 |
| 两个进程只有一个收到 | 用的是 `/dev/labkey` 而不是 `/dev/input/eventN` | input 才有多队列 |

##### 3.1.9 验收（全过才进 3.2）

> 完成后在这里补：`dmesg` 的 input 行、`evtest` 的两次事件、双进程截图。

- [ ] `/proc/device-tree/lab-key/linux,code` 存在（值为 28）
- [ ] `dmesg` 出现 `input: lab-key as /devices/.../input/inputN`
- [ ] `evtest` 按一次键看到 `value 1` 与 `value 0` 两条，各带 `SYN_REPORT`
- [ ] 两个进程同时 `evtest`，**都能**看到事件
- [ ] 注释 `input_sync()` 后能复现"什么也不打印"
- [ ] 能说清 input 子系统相比 2.6 手写版多做了哪三件事

##### 3.1.10 与下一步的衔接

3.2 开始碰 I2C：SSD1306 屏。届时 dts 里会用 `reg = <0x3c>` 描述从机地址，驱动用 `i2c_driver` + `of_match_table` 匹配——和本节"一份驱动 + dts 描述实例"是同一套思路，只是总线从 GPIO 换成了 I2C。

##### 3.1.11 附录：零硬件验证——`08_inkey` 虚拟按键（2026-12-13）

> 主线（3.1.4–3.1.6）要改 dts、重启、还要接按键。**只想先确认"input 框架在本板通不通"**时用这个：虚拟按键，**不碰 dts、不重启**，改代码只换 `.ko`。两条路的 input API 完全一样，差别只在事件从哪来——`gpiod_get_value()` 换成了一次 sysfs 写入。

**代码**（`code/my_drivers/08_inkey/inkey.c`）

```c
// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/input.h>
#include <linux/device.h>
#include <linux/kernel.h>

static struct input_dev *inkey_dev;
static unsigned long press_count;

/* 写 1 = 按下，写 0 = 抬起 */
static ssize_t press_store(struct device *dev, struct device_attribute *attr,
			   const char *buf, size_t n)
{
	unsigned long val;
	int ret;

	ret = kstrtoul(buf, 0, &val);
	if (ret)
		return ret;

	input_report_key(inkey_dev, KEY_A, val ? 1 : 0);
	input_sync(inkey_dev);		/* 必须：sync 之后事件才交付给 evdev */
	press_count++;
	return n;
}
static DEVICE_ATTR_WO(press);

static ssize_t count_show(struct device *dev, struct device_attribute *attr,
			  char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%lu\n", press_count);
}
static DEVICE_ATTR_RO(count);

static int __init inkey_init(void)
{
	int ret;

	inkey_dev = input_allocate_device();
	if (!inkey_dev)
		return -ENOMEM;

	inkey_dev->name = "lubancat-inkey";
	inkey_dev->phys = "lubancat/input/inkey0";
	inkey_dev->id.bustype = BUS_VIRTUAL;	/* /proc 里显示 Bus=0006 */
	inkey_dev->id.vendor  = 0x1d6b;
	inkey_dev->id.product = 0x0001;
	inkey_dev->id.version = 0x0100;

	/* 能力声明：没声明的事件类型，input core 会直接丢掉 */
	input_set_capability(inkey_dev, EV_KEY, KEY_A);
	input_set_capability(inkey_dev, EV_KEY, KEY_ENTER);

	ret = input_register_device(inkey_dev);
	if (ret) {
		pr_err("inkey: input_register_device failed: %d\n", ret);
		input_free_device(inkey_dev);
		return ret;
	}

	ret = device_create_file(&inkey_dev->dev, &dev_attr_press);
	if (ret)
		goto err_unreg;
	ret = device_create_file(&inkey_dev->dev, &dev_attr_count);
	if (ret)
		goto err_press;

	pr_info("inkey: registered '%s', now find /dev/input/eventX\n",
		inkey_dev->name);
	return 0;

err_press:
	device_remove_file(&inkey_dev->dev, &dev_attr_press);
err_unreg:
	input_unregister_device(inkey_dev);	/* 内部会 free */
	return ret;
}

static void __exit inkey_exit(void)
{
	device_remove_file(&inkey_dev->dev, &dev_attr_count);
	device_remove_file(&inkey_dev->dev, &dev_attr_press);
	input_unregister_device(inkey_dev);
	pr_info("inkey: unregistered\n");
}

module_init(inkey_init);
module_exit(inkey_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("input subsystem demo: virtual key device");
```

三个不可省：

| 位置 | 少了会怎样 |
|---|---|
| `input_set_capability()` | 事件被 core 静默丢弃，`evtest` 一条都看不到，**且不报错** |
| `input_sync()` | 事件留在缓冲，不交付给 evdev |
| exit 里 `input_unregister_device()` | 节点残留，再读它即 oops |

**编译与上板**

```bash
cd ~/lubancat-repo/code/my_drivers/08_inkey
make
modinfo inkey.ko | grep vermagic        # 4.19.232 SMP mod_unload aarch64
scp inkey.ko cat@192.168.1.8:/tmp/
```

```bash
# 板上
sudo dmesg -C
sudo insmod /tmp/inkey.ko
dmesg | tail -3
cat /proc/bus/input/devices | grep -A5 'lubancat-inkey'
```

`Sysfs=…/input/input3` 里的号是 **inputN**（`press`/`count` 挂这里），`Handlers=event3` 里的号是 **eventN**（`evtest` 读这里）——两者不一定相同，别硬套。

**触发**

```bash
# 终端 A
sudo evtest /dev/input/event3
```

```bash
# 终端 B（把 input3 换成你的号）
echo 1 | sudo tee /sys/class/input/input3/press
echo 0 | sudo tee /sys/class/input/input3/press
```

**`evtest` 装不上时的三条路**（本板 Debian 10 已 EOL，`apt` 常 404）

```bash
sudo apt install -y evtest                                   # ①
# ② archive 单包：先看目录里实际的 arm64 文件名，再 wget + dpkg
curl -s http://archive.debian.org/debian/pool/main/e/evtest/ | grep -o 'evtest_[^"]*_arm64\.deb' | tail -1
# ③ 什么都不装也能验：
sudo hexdump -C /dev/input/event3
```

**一帧事件就是 24 字节**（`struct input_event`，4.19 / 64 位）

| 偏移 | 长度 | 字段 | 本驱动取值 |
|---|---|---|---|
| 0 | 16 | `timeval time`（秒 + 微秒） | 内核填 |
| 16 | 2 | `__u16 type` | `1` = `EV_KEY`；`0` = `EV_SYN` |
| 18 | 2 | `__u16 code` | `30` = `KEY_A`（`0x1e`） |
| 20 | 4 | `__s32 value` | `1` 按下 / `0` 抬起 |

```text
<16 字节时间戳> 01 00 1e 00 01 00 00 00    ← EV_KEY, KEY_A, 按下
<16 字节时间戳> 00 00 00 00 00 00 00 00    ← EV_SYN（input_sync 产生）
```

**实测（2026-12-13，本板 `input3` / `event3`）**

```console
$ sudo insmod /tmp/inkey.ko
[  309.426391] input: lubancat-inkey as /devices/virtual/input/input3
[  309.426736] inkey: registered 'lubancat-inkey', now find /dev/input/eventX

$ sudo evtest /dev/input/event3
Input device ID: bus 0x6 vendor 0x1d6b product 0x1 version 0x100
Input device name: "lubancat-inkey"
Supported events:
  Event type 0 (EV_SYN)
  Event type 1 (EV_KEY)
    Event code 28 (KEY_ENTER)
    Event code 30 (KEY_A)

Event: time 1797120069.382790, type 1 (EV_KEY), code 30 (KEY_A), value 1
Event: time 1797120069.382790, -------------- SYN_REPORT ------------
Event: time 1797120070.480821, type 1 (EV_KEY), code 30 (KEY_A), value 0
Event: time 1797120070.480821, -------------- SYN_REPORT ------------

$ sudo rmmod inkey
[  759.730754] inkey: unregistered
```

四条读数：

1. `bus 0x6` 就是 `BUS_VIRTUAL`，`vendor/product/version` 与代码一字不差；
2. 能力表里**只有** `EV_SYN`、`EV_KEY`、`KEY_ENTER`、`KEY_A`——正是那两行 `input_set_capability()` 的结果，多一个都没有；
3. **同一对事件时间戳完全相同**（`1797120069.382790` 出现两次），因为 report 与 sync 出自**同一次 sysfs 写入**，中间没有别的系统调用；
4. 按下到抬起间隔 **1.098 s**，与脚本里的 `sleep 1` 吻合，说明没有缓冲积压。

**什么时候回到主线**

- 手边没按键、只想验证框架通不通 → 用本附录，5 分钟；
- 要让真实按键被桌面环境（X / Wayland / `libinput`）识别 → 回 3.1.4–3.1.6 的 `labkey` + `linux,code` 路线，那才是把硬件交出去的正解。
##### 3.1.12 四个观察实验：把 input 的契约逐个拆掉（各 3–5 分钟）

> 全部在 `08_inkey`（3.1.11 的虚拟按键）上做：**不碰 dts、不用重启**，只有 ③ 会留下僵尸设备、收尾必须 `reboot`。每轮固定六步，**一次只改一处**——两个变量叠在一起，现象就说不清是谁造成的。

```bash
# WSL
cd ~/lubancat-repo/code/my_drivers/08_inkey
git restore inkey.c            # 每轮从干净版开始（已提交过，不需要 .bak）
# ……改一处……
make 2>&1 | tail -3            # 必须有 LD [M] …/inkey.ko
scp inkey.ko cat@192.168.1.13:/tmp/    # IP 以实际为准，DHCP 会变
```

```bash
# 板上
sudo rmmod inkey
sudo insmod /tmp/inkey.ko
```

**取号：两条命令，别互推。** `inputN` 与 `eventN` 来自两套独立计数器，实测出现过 `input5 ↔ event3`。

```bash
IN=$(ls /sys/class/input/ | grep '^input' | while read i; do
        [ "$(cat /sys/class/input/$i/name 2>/dev/null)" = "lubancat-inkey" ] && echo "$i"
     done | tail -1)
EV=$(grep -A7 -i 'name="lubancat-inkey"' /proc/bus/input/devices |
     tr ' ' '\n' | grep -E '^event[0-9]+$' | head -1)
echo "IN=$IN  EV=$EV"
```

> ⚠️ 别用 `sed 's/.*Handlers=\(event[0-9]*\)/\1/'` 取号：**`Handlers=` 后面不止 `eventN`**。本板实测是 `H: Handlers=kbd event3 dmcfreq`——`kbd` 是键盘 handler（因为设备声明了 `EV_KEY`）、`dmcfreq` 是 Rockchip 私有 handler，`event3` 既不在行首也不紧跟 `=`。必须按 token 匹配。

##### ① 注释 `input_sync()` —— 有计数、无事件

```c
	input_report_key(inkey_dev, KEY_A, val ? 1 : 0);
	// input_sync(inkey_dev);		/* ← 注释 */
	press_count++;
```

| 观察 | 结果 |
|---|---|
| `evtest /dev/input/$EV` | **一条事件都不打印** |
| `cat /sys/class/input/$IN/count` | 仍随每次 `press` **+1** |
| `hexdump -C /dev/input/$EV` | 同样不刷（读的是同一个 evdev 缓冲） |

**为什么**：`input_report_key()` 只把事件放进客户端的 pending 缓冲，evdev 收到 `EV_SYN + SYN_REPORT` 才把它交付给 userspace。没有 sync，事件永远不落地——而驱动代码本身**执行得好好的**（计数在涨）。

##### ② 注释两行 `input_set_capability()` —— 能力表塌成只剩 `EV_SYN`

```c
	// input_set_capability(inkey_dev, EV_KEY, KEY_A);
	// input_set_capability(inkey_dev, EV_KEY, KEY_ENTER);
```

四处证据（都在 `/proc` 和 `evtest` 里，不需要打印日志）：

```text
$ cat /proc/bus/input/devices | grep -A7 lubancat-inkey
N: Name="lubancat-inkey"
S: Sysfs=/devices/virtual/input/input5
H: Handlers=kbd event3 dmcfreq
B: PROP=0
B: EV=1                 ← 只剩 bit0（EV_SYN）；正常态是 3（EV_SYN|EV_KEY）
（B: KEY= 那一行整行消失）
```

| 观察 | 正常态 | ② 之后 |
|---|---|---|
| `B: EV=` | `3` | **`1`** |
| `B: KEY=` | `50000000`（bit28 + bit30） | **整行消失** |
| `evtest` 的 `Supported events` | `EV_SYN` + `EV_KEY` + 两个 code | **只剩 `EV_SYN`** |
| `count` | 递增 | **仍递增**（代码在跑） |
| `capabilities/key` | 一串十六进制 | **空**（全零时内核不打任何字符） |

**为什么**：`input_handle_event()` 里有 `is_event_supported(code, dev->keybit, KEY_MAX)` 判断，没声明就 `return`——**不报错、不打日志**。所以用户态看到的是"设备好好的，就是没反应"。

> `B: KEY=50000000` 值得记：`0x50000000` = bit30(`KEY_A`,0x1e) + bit28(`KEY_ENTER`,0x1c)，正好是声明的两个键。它和"整行消失"形成对照，比读文档直观。

##### ③ 注释 `input_unregister_device()` —— 残留 → 叠加 → 读 `/proc` 即 Oops

```c
static void __exit inkey_exit(void)
{
	device_remove_file(&inkey_dev->dev, &dev_attr_count);
	device_remove_file(&inkey_dev->dev, &dev_attr_press);
	// input_unregister_device(inkey_dev);	/* ← 注释 */
	pr_info("inkey: unregistered\n");
}
```

三级递进（**实测**）：

| 步 | 操作 | `grep -c lubancat-inkey` | 说明 |
|---|---|---|---|
| 1 | `rmmod` | **1**（正常版是 0） | 设备没消失 |
| 2 | `insmod` | **2** | 僵尸 + 新实例 |
| 3 | 再 `rmmod`/`insmod` 两次 | **3** | 线性叠加 |
| 4 | `cat /proc/bus/input/devices` | — | **Oops** |

```text
Internal error: Oops: 96000007 [#1] SMP
Process cat (pid: 6661, stack limit = 0x00000000dc5d0bcb)
Code: d2800004 2a0403e6 eb0400ff 54000060 (38646845)
```

`96000007`：data abort（EL1），`DFSC=0x07` = translation fault level 3 —— 读了一个已释放/未映射的地址。

**为什么不是单纯"泄漏"**：`input_dev->name` / `->phys` 指向的是**模块的 `.rodata`**：

```c
inkey_dev->name = "lubancat-inkey";          /* 字符串在模块里 */
inkey_dev->phys = "lubancat/input/inkey0";   /* 同上 */
```

`rmmod` 之后模块内存已释放，而这些指针还挂在 input core 的设备链表上 → 任何读取方（`/proc/bus/input/devices`、`sysfs`、udev）一碰就踩空。所以 ③ 的结论是：**漏掉反注册 = 设备残留 + 野指针，读取即崩**，不只是"资源泄漏"。

**清理**：`input_dev` 已无主，`rmmod` 收不回来，**只能 `reboot`**。

> 原计划的 ③′（把 `input_unregister_device` 提到 `device_remove_file` 之前，必崩）**没有做**——③ 已经能稳定崩，没必要再叠一次风险；而且那类崩溃要接串口才看得到现场。

##### ④ 上报改成 `KEY_ENTER` —— `code 28`

```c
	input_report_key(inkey_dev, KEY_ENTER, val ? 1 : 0);   /* 原来是 KEY_A */
```

```text
Event: time ..., type 1 (EV_KEY), code 28 (KEY_ENTER), value 1
Event: time ..., -------------- SYN_REPORT ------------
Event: time ..., type 1 (EV_KEY), code 28 (KEY_ENTER), value 0
Event: time ..., -------------- SYN_REPORT ------------
```

注意：`evtest` 的**能力表不变**（`KEY_A`、`KEY_ENTER` 都还声明着），变的只是事件行里的 `code`。

**为什么要做这一步**：报什么键完全由驱动决定，与硬件无关。把 ④ 和 ② 串起来还能做一次追加实验——**保留 `KEY_ENTER` 上报，同时注释掉 `input_set_capability(..., KEY_ENTER)`**，立刻退化成 ② 的现象。这就闭环了一句话：**能力位声明了什么，才能报什么。**

##### 收尾与恢复

```bash
# WSL
cd ~/lubancat-repo/code/my_drivers/08_inkey
git restore inkey.c
git status --short                    # 应为空
make && scp inkey.ko cat@192.168.1.13:/tmp/
```

```bash
# 板上（③ 跑过就必须重启）
sudo reboot
# 起来后
sudo insmod /tmp/inkey.ko
cat /proc/bus/input/devices | grep -c lubancat-inkey   # 1
sudo rmmod inkey
cat /proc/bus/input/devices | grep -c lubancat-inkey   # 0（正常版能反注册）
```

##### 四个实验一页总结

| # | 破坏什么 | 看到什么 | 记住什么 |
|---|---|---|---|
| ① | `input_sync()` | 有计数、无事件 | 事件要 `SYN` 才交付 |
| ② | `input_set_capability()` | `B: EV=1`、`B: KEY=` 消失、无事件、不报错 | 能力位是契约 |
| ③ | `input_unregister_device()` | 残留 → 叠加 → 读 `/proc` 即 Oops | 反注册即释放；`name`/`phys` 是模块内指针 |
| ④ | 上报的键码 | `code 28 (KEY_ENTER)` | 报什么键由驱动决定 |
#### 3.2 I2C 子系统（1.5 周）

##### 3.2.0 整体认知：I2C 的五层验证法

input 那套"从内到外"的顺序，在 I2C 上照样成立，只是每层看的东西变了：

| 层 | input 里看什么 | I2C 里看什么 | 命令 |
|---|---|---|---|
| 注册层 | `input: xxx as .../inputN` | 控制器 probe、`/dev/i2c-N` 出现 | `ls /dev/i2c-*`、`i2cdetect -l`、`dmesg` |
| 配置层 | `B: EV=` / `B: KEY=` | 总线频率、引脚复用、上拉 | `cat /sys/bus/i2c/devices/i2c-3/name`、`i2cdetect -l` |
| **数据层** | `evtest` 的事件 | **从机是否应答（ACK）** | `i2cdetect -y 3` |
| **字节层** | 24 字节记录 | **控制字节 + 命令/数据是否写进去** | `i2cset -y 3 0x3c 0x00 0xae` |
| 生命周期层 | `rmmod` 后节点消失 | client 解绑、总线释放、无 oops | `delete_device`、`rmmod` |

I2C 和 input 最大的不同在**数据层与字节层**：总线是"共享的一条线"，所以要先证明"这根线上有你那台设备"（ACK），再证明"你说的话它听懂了"（写控制字生效）。**`i2cdetect` 只证明前者，不证明后者**——这是新手最常混的一步。

##### 3.2.1 本节交付物

| # | 产物 | 判据 |
|---|---|---|
| 1 | I2C3 使能 | `cat /proc/device-tree/i2c@fe5c0000/status` → `okay`；`/dev/i2c-3` 存在 |
| 2 | 设备被扫到 | `i2cdetect -y 3` 在 `0x3c` 出 `3c` |
| 3 | 能写控制字 | `i2cset -y 3 0x3c 0x00 0xae` 返回 0 |
| 4 | 自写 `i2c_driver` | `probe ok`、屏幕出图案、`rmmod` 干净 |

##### 3.2.2 协议要点：三个必须搞对的细节

**① 地址是 7 位。** dts 里写 `reg = <0x3c>`，内核 `client->addr` 也是 `0x3c`；读写位由 `i2c_transfer()` 内部拼。写成 `0x78`（8 位写法）会直接 `-ENXIO`。

**② SSD1306 的控制字节。** 它不是"寄存器设备"：每次传输的第一个字节是**控制字节**——`0x00` 表示"后面跟命令"，`0x40` 表示"后面跟显示数据"。所以"发一条命令"实际是写两个字节 `00 AE`。

**③ `i2c_transfer()` 返回的是消息条数，不是字节数。** 这是最容易看错的地方：

```c
struct i2c_msg msg = { .addr = client->addr, .flags = 0, .len = n, .buf = buf };
ret = i2c_transfer(client->adapter, &msg, 1);   /* 成功返回 1，不是 n */
/* 等价于 */
ret = i2c_master_send(client, buf, n);           /* 成功返回 n */
```

"先写寄存器地址再读数据"必须**两条消息**（第二条带 `I2C_M_RD`），靠 repeated start 串起来——这就是 `i2c_smbus_read_byte_data()` 帮你封掉的动作。SSD1306 是只写设备，本节用不到读。

##### 3.2.3 引脚与接线

**官方引脚表**（[野火 I2C 通讯 §3.1](https://doc.embedfire.com/linux/rk356x/quick_start/zh/latest/quick_start/40pin/i2c/i2c.html)，40pin 的 I2C 位置在 LubanCat 系列里是固定的）：

| 信号 | 40pin 物理针号 |
|---|---|
| I2C3-SCL | **5** |
| I2C3-SDA | **3** |
| I2C5-SCL | 28 |
| I2C5-SDA | 27 |

**内核侧对得上**：`i2c3m0_xfer` 用的是 `GPIO1_A1`（SCL）/ `GPIO1_A0`（SDA）（`rk3568-pinctrl.dtsi:783`），即 m0 组。

**SSD1306（4 线 I2C 版）接线**：

| OLED 引脚 | 40pin 针号 | 功能 |
|---|---|---|
| VCC | **1** | 3.3V |
| GND | **6** | GND |
| SCL | **5** | I2C3-SCL |
| SDA | **3** | I2C3-SDA |

四条注意：

1. **断电接线**，接好再上电；
2. **VCC 用 3.3V（针 1），不要用 5V（针 2/4）**——模块上拉会把 SDA/SCL 拉到 5V，而 RK3568 的 IO 是 3.3V 域；
3. 模块一般**自带 4.7 kΩ 上拉**，不用外加；
4. 杜邦线 **< 15 cm**，长了容易 `-EREMOTEIO`。

##### 3.2.4 前置：把 I2C3 打开（实测 2026-12-13）

SoC 的 dtsi 里 I2C3 默认 `disabled`，要靠 overlay 打开。本板用的是最小 overlay（只有一行 `status`）：

```dts
/dts-v1/;
/plugin/;

&i2c3 {
	status = "okay";
};
```

```bash
# 编 + 放 + 改 uEnv（路径不带 /boot！）
dtc -@ -I dts -O dtb -o lab_i2c3.dtbo lab_i2c3.dts
sudo cp lab_i2c3.dtbo /boot/dtb/overlay/
echo 'dtoverlay=/dtb/overlay/lab_i2c3.dtbo' | sudo tee -a /boot/uEnv/uEnvLubanCat2N-V3.txt
sudo reboot
```

实测输出：

```console
$ cat /proc/device-tree/i2c@fe5c0000/status; echo
okay
$ ls /dev/i2c-*
/dev/i2c-0  /dev/i2c-1  /dev/i2c-3  /dev/i2c-6
$ i2cdetect -l
i2c-3   unknown         rk3x-i2c                                N/A
i2c-1   unknown         rk3x-i2c                                N/A
i2c-6   unknown         DesignWare HDMI                         N/A
i2c-0   unknown         rk3x-i2c                                N/A
```

> ⚠️ **收摊会把它关掉**：本板 uEnv 里那条 `dtoverlay=…lab_i2c3.dtbo` 一旦被注释，`status` 立刻回 `disabled`、`/dev/i2c-3` 消失。做 3.2 期间别动它。

##### 3.2.5 五层验证（实测 2026-12-13）

```console
$ sudo i2cdetect -y 3
     0  1  2  3  4  5  6  7  8  9  a  b  c  d  e  f
30: -- -- -- -- -- -- -- -- -- -- -- -- 3c -- -- --
```

**`3c` 只说明"设备会应答"**，接下来验证能写：

```bash
sudo i2cset -y 3 0x3c 0x00 0xae && echo "命令写入 OK"    # 控制字节 0x00 + 关显示
sudo i2cset -y 3 0x3c 0x00 0xaf && echo "命令写入 OK"    # 开显示
sudo i2cset -y 3 0x3c 0x40 0xff && echo "数据写入 OK"    # 控制字节 0x40 + 像素字节
```

实测三条都返回 0。**注意判据是退出码而不是屏幕**：没发完整初始化序列（电荷泵没开）时屏幕不会变，属正常。

**`UU` 的含义（重要）**：当内核驱动占用了该地址时，`i2cdetect` 打印 **`UU`**（in Use）并**跳过探测**，不会显示 `3c`：

```text
30: -- -- -- -- -- -- -- -- -- -- -- -- UU -- -- --     ← 驱动已绑定
```

所以判据是：

| 显示 | 含义 |
|---|---|
| `3c` | 有设备应答，**无驱动**占用 |
| **`UU`** | 地址被**内核驱动**占用（驱动确实挂上了） |
| `--` | 无人应答 |

`i2cdetect` 需要 `sudo`（`/dev/i2c-3` 是 `crw-------`）。

> 别用 `i2cget` 读 SSD1306：它是只写设备，读会 `-ENXIO`，属设备特性而非接线错。

##### 3.2.6 内核自带驱动：4.19 的真相（更正旧版说法）

早先本节写的是"先跑 `CONFIG_AUXDISPLAY` + `CONFIG_SSD1306`，出现 `/dev/ssd1306-0`"。**这在 4.19.232 上不成立**，实测核对如下：

| 检查 | 结果 |
|---|---|
| `ls drivers/auxdisplay/` | `arm-charlcd cfag12864b charlcd hd44780 ht16k33 img-ascii-lcd ks0108 panel` —— **没有 `ssd1306.c`** |
| `grep 'config SSD1306' drivers/auxdisplay/Kconfig` | 无 |
| 树内真正支持 I2C OLED 的 | `drivers/video/fbdev/ssd1307fb.c`，`compatible = "solomon,ssd1306fb-i2c"`（:525），出来是 **`/dev/fbX`**（framebuffer） |
| 本板配置 | `CONFIG_FB=y`，但 **`# CONFIG_FB_SSD1307 is not set`** |

结论：**本板没有可用的内核 OLED 驱动**，要么重编内核打开 `CONFIG_FB_SSD1307`（不值得），要么自己写——走 3.2.7。

（另外 `drivers/staging/fbtft/fb_ssd1306.c` 是**SPI** 版，不能驱动 I2C 屏。）

##### 3.2.7 自写 `i2c_driver`：完整代码

目录 `code/my_drivers/09_labssd/`。

```c
// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/of.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/delay.h>

#define LABSSD_FB_SIZE	(128 * 8)	/* 128x64 单色，8 页 */

/* SSD1306 控制字节：0x00 后跟命令，0x40 后跟显示数据 */
#define SSD_CTRL_CMD	0x00
#define SSD_CTRL_DATA	0x40

struct labssd {
	struct i2c_client	*client;
	struct miscdevice	mdev;
	struct mutex		lock;
	u8			fb[LABSSD_FB_SIZE];
};

static int ssd_send(struct labssd *ssd, u8 ctrl, const u8 *buf, int len)
{
	u8 tmp[1 + 128];
	int chunk, ret;

	mutex_lock(&ssd->lock);
	while (len > 0) {
		chunk = min(len, 128);
		tmp[0] = ctrl;
		memcpy(tmp + 1, buf, chunk);
		ret = i2c_master_send(ssd->client, tmp, chunk + 1);
		if (ret != chunk + 1) {
			mutex_unlock(&ssd->lock);
			dev_err(&ssd->client->dev,
				"i2c write failed: %d (want %d)\n", ret, chunk + 1);
			return ret < 0 ? ret : -EIO;
		}
		buf += chunk;
		len -= chunk;
	}
	mutex_unlock(&ssd->lock);
	return 0;
}

static int ssd_cmd(struct labssd *ssd, const u8 *cmd, int len)
{
	return ssd_send(ssd, SSD_CTRL_CMD, cmd, len);
}

/* 水平寻址模式下，一次写满 8 页 */
static int ssd_flush(struct labssd *ssd)
{
	static const u8 window[] = {
		0x21, 0x00, 0x7f,	/* 列 0..127 */
		0x22, 0x00, 0x07,	/* 页 0..7   */
	};
	int ret;

	ret = ssd_cmd(ssd, window, sizeof(window));
	if (ret)
		return ret;
	return ssd_send(ssd, SSD_CTRL_DATA, ssd->fb, sizeof(ssd->fb));
}

/* 缺 0x8D,0x14（电荷泵）就会全黑——最常见的坑 */
static const u8 ssd_init_seq[] = {
	0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40,
	0x8D, 0x14, 0x20, 0x00, 0xA1, 0xC8, 0xDA, 0x12,
	0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF,
};

static ssize_t labssd_write(struct file *f, const char __user *ubuf,
			    size_t len, loff_t *ppos)
{
	struct labssd *ssd = container_of(f->private_data, struct labssd, mdev);
	loff_t off = *ppos;
	size_t n;
	int ret;

	if (off < 0 || off >= (loff_t)sizeof(ssd->fb))
		return -EINVAL;
	n = min_t(size_t, len, sizeof(ssd->fb) - (size_t)off);

	mutex_lock(&ssd->lock);
	if (copy_from_user(ssd->fb + off, ubuf, n)) {
		mutex_unlock(&ssd->lock);
		return -EFAULT;
	}
	mutex_unlock(&ssd->lock);

	*ppos = off + n;
	ret = ssd_flush(ssd);
	return ret ? ret : (ssize_t)n;
}

static const struct file_operations labssd_fops = {
	.owner  = THIS_MODULE,
	.write  = labssd_write,
	.llseek = no_llseek,
};

static int labssd_probe(struct i2c_client *client, const struct i2c_device_id *id)
{
	struct labssd *ssd;
	int ret, i;

	if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C))
		return -ENODEV;

	ssd = devm_kzalloc(&client->dev, sizeof(*ssd), GFP_KERNEL);
	if (!ssd)
		return -ENOMEM;
	ssd->client = client;
	mutex_init(&ssd->lock);

	ret = ssd_cmd(ssd, ssd_init_seq, sizeof(ssd_init_seq));
	if (ret) {
		dev_err(&client->dev, "init sequence failed: %d\n", ret);
		return ret;
	}

	/* 可见测试图案：黑白相间横条纹，证明 probe 真写进去了 */
	for (i = 0; i < 8; i++)
		memset(ssd->fb + i * 128, (i & 1) ? 0x55 : 0xaa, 128);
	ret = ssd_flush(ssd);
	if (ret)
		return ret;

	ssd->mdev.minor = MISC_DYNAMIC_MINOR;
	ssd->mdev.name  = "labssd";
	ssd->mdev.fops  = &labssd_fops;
	ssd->mdev.mode  = 0666;
	ret = misc_register(&ssd->mdev);
	if (ret) {
		dev_err(&client->dev, "misc_register failed: %d\n", ret);
		return ret;
	}

	i2c_set_clientdata(client, ssd);
	dev_info(&client->dev, "probe ok: addr=0x%02x, /dev/labssd ready\n",
		 client->addr);
	return 0;
}

static int labssd_remove(struct i2c_client *client)
{
	struct labssd *ssd = i2c_get_clientdata(client);

	misc_deregister(&ssd->mdev);
	dev_info(&client->dev, "removed\n");
	return 0;
}

static const struct of_device_id labssd_of_match[] = {
	{ .compatible = "lubancat,labssd" },
	{ }
};
MODULE_DEVICE_TABLE(of, labssd_of_match);

/* 有这张表，/sys/.../new_device 才能按名字实例化（免重启调试） */
static const struct i2c_device_id labssd_id[] = {
	{ "labssd", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, labssd_id);

static struct i2c_driver labssd_driver = {
	.driver = {
		.name		= "labssd",
		.of_match_table	= labssd_of_match,
	},
	.probe		= labssd_probe,
	.remove		= labssd_remove,	/* 4.19 返回 int */
	.id_table	= labssd_id,
};
module_i2c_driver(labssd_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("I2C SSD1306 demo: init sequence + framebuffer write");
```

**Makefile**（`@@` → TAB）：

```makefile
obj-m += labssd.o
KDIR          ?= $(HOME)/lubancat/kernel
ARCH          ?= arm64
CROSS_COMPILE ?= aarch64-linux-gnu-

all:
@@$(MAKE) -C $(KDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) M=$(CURDIR) modules
clean:
@@$(MAKE) -C $(KDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) M=$(CURDIR) clean
```

**两条实例化路径**

| 路径 | 做法 | 要不要重启 | 适用 |
|---|---|---|---|
| **B `new_device`**（调驱动首选） | `echo labssd 0x3c \| sudo tee /sys/bus/i2c/devices/i2c-3/new_device` | **不用** | 改驱动反复试 |
| A overlay 节点 | dts 里 `oled@3c { compatible = "lubancat,labssd"; reg = <0x3c>; }` → reboot | 要 | 定稿、随系统启动 |

**实测（2026-12-13，B 路径）**：

```console
$ sudo insmod /tmp/labssd.ko
$ echo labssd 0x3c | sudo tee /sys/bus/i2c/devices/i2c-3/new_device
labssd 0x3c

$ dmesg | tail -3
[ 1741.049050] labssd 3-003c: probe ok: addr=0x3c, /dev/labssd ready
[ 1741.050098] i2c i2c-3: new_device: Instantiated device labssd at 0x3c

$ ls -l /dev/labssd
crw-rw-rw- 1 root root 10, 54 ... /dev/labssd

$ sudo dd if=/dev/urandom of=/dev/labssd bs=1024 count=1
1024 bytes copied, dd rc=0                  ← 屏幕从条纹变随机噪点
```

**收尾（实测）**：

```console
$ echo 0x3c | sudo tee /sys/bus/i2c/devices/i2c-3/delete_device
[ 2206.988721] labssd 3-003c: removed
$ sudo i2cdetect -y 3
30: -- -- -- -- -- -- -- -- -- -- -- -- 3c -- -- --   ← UU 变回 3c
$ sudo rmmod labssd
$ ls /sys/bus/i2c/devices/ | grep 3-003c                ← 空
```

**`UU` ↔ `3c` 的切换就是"驱动绑定/解绑"最直观的可视化**，比看 sysfs 软链还快。

##### 3.2.8 四个观察实验（2026-12-13 实测，全部不用重启）

四个实验都在 `09_labssd` 上做，靠 `rmmod`/`insmod` + `new_device` 切换，**不用动 dts、不用重启**。它们分别拆掉“初始化、寻址、地址、匹配”四份契约。

**先记三道闸门**——这轮最大的教训就出在这里：

```text
① 源码改了吗？    git diff --stat 有删除行
② 真的重编了吗？  make 输出里有 CC [M] xxx.o        ← 只看 MODULEPOST/LD 不算
③ 二进制变了吗？  md5sum 与上一版不同
```

任一条断掉，板上都不会有变化。**实测踩过**：`git restore` 把改动冲掉后，`make` 只打印 `MODPOST`/`LD [M]`，`md5sum` 一个字节没变，白测了一轮。

每轮固定：

```bash
# WSL
cd ~/lubancat-repo/code/my_drivers/09_labssd
git restore labssd.c          # 回基线（只在这一步用它）
# ……改一处……
touch labssd.c && make 2>&1 | grep -E 'CC \[M\]|LD \[M\]'
md5sum labssd.ko
scp labssd.ko cat@192.168.1.13:/tmp/
```

```bash
# 板上：重载脚本（含自动清屏）
cat > /tmp/reload_labssd.sh <<'EOF'
#!/bin/bash
echo 0x3c | sudo tee /sys/bus/i2c/devices/i2c-3/delete_device >/dev/null 2>&1
sudo rmmod labssd 2>/dev/null
sudo dmesg -C
sudo insmod /tmp/labssd.ko || exit 1
echo labssd 0x3c | sudo tee /sys/bus/i2c/devices/i2c-3/new_device >/dev/null
dmesg | tail -3
sudo dd if=/dev/zero of=/dev/labssd bs=1024 count=1 2>/dev/null
EOF
chmod +x /tmp/reload_labssd.sh
```

##### ① 删掉电荷泵 `0x8D, 0x14` —— 通信全成功、屏幕全黑

```c
static const u8 ssd_init_seq[] = {
	0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40,
	/* 0x8D, 0x14,   ← 注释掉（电荷泵） */
	0x20, 0x00, 0xA1, 0xC8, 0xDA, 0x12,
	0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF,
};
```

实测：

| 检查 | 结果 |
|---|---|
| `dmesg` | `probe ok`、**零报错** |
| `/dev/labssd` | `crw-rw-rw- 10, 54` 正常 |
| `dd bs=1024` | `rc=0`，1024 字节写入 |
| **屏幕** | **全黑，写噪点也不变** |

**为什么**：SSD1306 的 I2C 接口由 VDD（3.3V）供电，所以总线照常 ACK、寄存器照常写；但 OLED 面板需要 7.5V，由**电荷泵**从 VDD 升压。泵不开 → 面板无驱动电压 → GDDRAM 里写什么都没用。

**这是“协议成功 ≠ 功能成功”的标准样本**：所有返回值都正常，内核不报任何错，只有肉眼能发现。

##### ② 寻址模式改成页模式 `0x20, 0x02` —— 只有顶部一条在变

```c
	0x20, 0x02,   /* 0x00=水平寻址，0x02=页寻址 */
```

| 模式 | 写完 128 字节后 | `0x21`/`0x22` 窗口命令 |
|---|---|---|
| 水平 `0x00` | 列回卷 + **自动换页** | 有效 |
| 页 `0x02` | 列回卷、**页指针不动** | **无效**（该模式不定义） |

所以 `ssd_flush()` 里那 1024 字节在页模式下**反复覆盖第 0 页**，屏幕只有最上面 8 行会变。

**实测时踩到一个混淆点**：第一次看到“第一行横线、下面全是随机黑白点”，以为是页模式写坏了——其实是**上一轮 `dd` 留下的 GDDRAM 内容**。OLED 显存**不掉电就不清**（只有被覆盖才变），页模式又不碰页 1–7，所以旧噪点全留着。

干净做法：**先在水平模式下写全 0 清屏**，再切页模式，然后：

| 操作 | 水平模式 | 页模式 |
|---|---|---|
| `dd bs=128`（一页） | 更新页 0 | 更新页 0 |
| `dd bs=1024`（八页） | **八页全变** | **只有页 0 变** ← 关键证据 |

##### ③ 用 8 位地址 `0x78` 实例化 —— `-ENXIO`

不用改代码，只改 `new_device` 传的地址：

```bash
echo labssd 0x78 | sudo tee /sys/bus/i2c/devices/i2c-3/new_device
```

实测：

```text
labssd 3-0078: i2c write failed: -6 (want 26)
labssd 3-0078: init sequence failed: -6
i2c i2c-3: new_device: Instantiated device labssd at 0x78
```

| 信息 | 含义 |
|---|---|
| `-6` | `-ENXIO`：从机无应答（NAK） |
| `want 26` | **1 控制字节 + 25 条初始化命令**（`ssd_init_seq` 正好 25 字节）——协议层自检，说明代码没错，是对端没人 |
| 仍然 `Instantiated` | client 建成了，但 `probe` 失败——又一次“设备在、驱动没起来” |

**为什么**：I2C 地址是 7 位。`0x3c` 左移一位才是总线上的 `0x78`；把 `0x78` 当 7 位地址用，就去访问另一台不存在的设备了。

##### ④ 匹配规则：`id_table` 与 `of_match_table` 的“逗号后半段”兜底

**这条实验一开始设计错了，值得完整记录**。

最初的想法是“删掉 `labssd_id[]` → `new_device` 就不该匹配”。实测却**照样 probe ok**。读源码才明白，`i2c_core` 在 `of_node` 为 NULL 时会走一个兜底：

```c
static const struct of_device_id*
i2c_of_match_device_sysfs(const struct of_device_id *matches, struct i2c_client *client)
{
	for (; matches->compatible[0]; matches++) {
		if (sysfs_streq(client->name, matches->compatible))
			return matches;

		name = strchr(matches->compatible, ',');   /* ★ 取逗号后面那半段 */
		if (!name) name = matches->compatible; else name++;

		if (sysfs_streq(client->name, name))        /* ★ 拿它和 client->name 比 */
			return matches;
	}
	return NULL;
}
```

所以 `compatible = "lubancat,labssd"` 的**后半段就是 `labssd`**，和 `new_device` 传的名字一模一样 → 即便没有 `id_table`，`of_match_table` 也能把它匹配上。

**改成两步式对照（这样才能单变量）**：

| 步骤 | `compatible` | `id_table` | 名字 | 实测结果 | 说明 |
|---|---|---|---|---|---|
| 基线 | `lubancat,labssd` | 有 | `labssd` | probe ok | 兜底（后半段）也能匹配 |
| ④-1 | **`lubancat,labssd-x`** | 有 | `labssd` | **probe ok** | 全串、后半段都不等 → **只剩 `id_table` 能匹配** |
| ④-2 | `lubancat,labssd-x` | **删掉** | `labssd` | **不 probe** | 两套规则都落空 |

④-2 的实测输出（只有一行，没有 `probe ok`）：

```text
[ 3684.757753] i2c i2c-3: new_device: Instantiated device labssd at 0x3c
```

再确认：

```bash
ls /sys/bus/i2c/devices/ | grep 3-003c      # 3-003c 存在（设备建了）
ls -l /sys/bus/i2c/devices/3-003c/driver    # No such file（没有驱动绑定）
ls /dev/labssd                              # 不存在（probe 没跑）
```

**要点**：

- `of_match_table` 管 dts 来的设备，**但它的“逗号后半段”也对 sysfs 实例化的设备生效**；
- `id_table` 管 `new_device`/`i2c_board_info` 这类按名字实例化的设备；
- 两者有一个能对上就绑上，**都落空才静默不绑**——不报错、不打日志。

> 这也是为什么 dts 里 `compatible` 建议写成 `"vendor,device"`：后半段能直接对上驱动名，兼容老式匹配。

##### 四个实验一页总结

| # | 破坏点 | 现象 | 首层失败位置 |
|---|---|---|---|
| ① | 电荷泵（初始化序列） | **通信全成功、屏幕全黑** | 功能层（不是协议层） |
| ② | 寻址模式与窗口命令不配套 | 只有顶部 8 行在变 | 数据层（像素落错位置） |
| ③ | 7 位地址写成 8 位 | `-ENXIO`，probe 失败 | 数据层（无 ACK） |
| ④-1/④-2 | `id_table` | 设备在、驱动不认，**不报错** | 注册层（driver 没绑上） |

三个本轮新增的经验：

1. **`make` 没报错 ≠ 重编了**：只有 `MODPOST`+`LD` 说明用的是旧 `.o`，必须看到 `CC [M]`；
2. **`md5sum` 是“源码真变了”的硬证据**：两版 md5 相同就别往下测；
3. **GDDRAM 有状态**：OLED 显存不掉电不清，测“局部刷新”前必须先清屏，否则会把旧内容误判成新写入。
##### 3.2.9 常见报错

| 现象 | 根因 | 处理 |
|---|---|---|
| `i2cdetect -y 3` 全 `--` | 接线/供电/上拉/地址 | 先量 SCL/SDA 是否 3.3V 空闲高电平 |
| `3c` 变 `UU` | 驱动占用了地址 | 正常；要扫先 `delete_device` |
| `Permission denied` | `/dev/i2c-3` 是 `crw-------` | `sudo` |
| probe 报 `-ENXIO` | 地址错（写成 0x78）、设备没接 | dts 写 `0x3c` |
| `i2c write failed: -5`（`-EIO`） | 从机 NAK：时序/上拉/线长 | 降频、短线、查供电 |
| `probe ok` 但全黑 | 电荷泵/`0xAF` 缺失 | 对照 init 序列 |
| `new_device` 报 `Invalid argument` | `id_table` 缺名字，或地址已被占 | 检查 `labssd_id[]`，先 `delete_device` |
| `rmmod` 后 `i2cdetect` 卡住 | 驱动没释放总线 | 查 `ssd_send` 错误路径是否漏 `mutex_unlock` |

##### 3.2.10 验收（全过才进 3.3）

- [ ] 能解释"7 位地址"与"控制字节 `0x00`/`0x40`"
- [ ] 能说出 `i2c_transfer` 返回**消息条数**、`i2c_master_send` 返回**字节数**
- [ ] `i2cdetect -y 3` 扫到 `3c`；驱动绑定后变 `UU`
- [ ] `i2cset` 三条写入均返回 0
- [ ] 自写驱动 `probe ok`，屏幕出条纹；写 1024 字节变噪点
- [ ] `delete_device` + `rmmod` 后 `3-003c` 消失、`i2cdetect` 回 `3c`、无 oops
- [ ] 能说出为什么本板**不能**用内核自带驱动（`CONFIG_FB_SSD1307 is not set`）

##### 3.2.11 与 3.3 的衔接

3.3 的 SPI 与本节的差别只有三点：**没有地址（靠片选）**、**全双工（读同时能写）**、**没有 ACK**。所以五层验证法照用，只是"数据层"从"扫地址"变成"读 JEDEC ID / 读设备 ID"——那是一个比 ACK 更强的存在性证明。
##### 3.2.12 内核态与用户态的分工：驱动提供能力，用户态提供意图

前面 `labssd` 在 `probe` 里直接画了黑白条纹——那是**教学手段**（为了让你一眼看出"probe 真写进去了"），不是产品写法。真实业务里 `probe` 只做三件事：发初始化序列、清屏、**注册接口**；"屏幕上显示什么"由用户态决定。

**一、用户态不能"调用内核函数"**

内核态与用户态是两个地址空间、两个特权级。所谓"驱动提供接口"，指的是驱动把功能注册成**一组文件操作**（`open/read/write/ioctl/mmap`）或**一个子系统节点**，用户态通过系统调用去碰它——不存在"用户态直接调 `ssd_flush()`"这回事。

**二、内核态该做什么、不该做什么**

| 内核态**该**做 | 内核态**不该**做 |
|---|---|
| I2C/SPI 时序、寄存器读写 | 决定"屏幕上显示什么内容" |
| 上电初始化（电荷泵、对比度、寻址模式） | 字体渲染、界面布局、动画 |
| 并发与同步（多进程同时写） | 业务策略（显示温度还是时间、刷新频率） |
| 电源管理（suspend 关屏、resume 恢复） | 文件解析、网络协议、日志格式 |
| 把硬件抽象成**稳定、通用**的接口 | 只有自己测试程序才懂的私有协议 |

一句话：**驱动负责"让硬件能用"，用户态负责"用硬件做什么"。**

**三、用户态"调用"的五种形态**

| 形态 | 例子 | 适合 |
|---|---|---|
| **字符设备**（`write`/`ioctl`/`mmap`） | `/dev/labssd`、`/dev/fb0` | 有数据流、需要高性能拷贝 |
| **sysfs 属性** | `/sys/class/leds/xxx/brightness` | 开关、单值配置、状态回读 |
| **framebuffer / DRM** | `/dev/fb0`、DRM plane | 显示——**SSD1306 的正解** |
| **input 子系统** | `/dev/input/eventX` | 按键、触摸、鼠标 |
| **IIO / hwmon** | `/sys/bus/iio/devices/…` | 传感器、ADC |

**选型顺序**：能用现成子系统就别自造字符设备。接进框架后 `evtest`、`libinput`、`fbi`、Qt、LVGL、udev 全都能直接用；自造的 `/dev/xxx` 只有自己的程序认。

**四、回到 `labssd`：教学 vs 产品**

我们那条 `write` 路径其实**已经是"接口"**（用户态 `dd` 就能改屏幕），它的问题只是"私有"——只有知道 1024 字节布局的人能用，而不是"接口设计错"。

产品形态应当是**注册 framebuffer**，用户态拿到 `/dev/fb1`：

```bash
dd if=/dev/zero of=/dev/fb1 bs=1024 count=8        # 清屏
python3 -c "open('/dev/fb1','wb').write(bytes(1024))"
fbi -d /dev/fb1 logo.png                            # 或现成工具
```

内核里 `ssd1307fb.c` 就是按这个做的（出来是 `/dev/fbX`），所以任何能写 fb 的程序都能用它。

**五、本项目走过的一条分层演进线**

| 阶段 | 驱动形态 | 用户态怎么用 | 成熟度 |
|---|---|---|---|
| 1.x `mychar` | 自造字符设备 | 自己的 `echo`/`cat` | 学习用，接口私有 |
| 2.x `labkey` | dts + platform driver + `/dev/labkey` | 自己的测试程序 | 描述与实现已分离 |
| 3.1 `labkey` + input | 加 `input_dev` | `evtest`、`libinput` 直接用 | **接入标准框架** |
| 3.2 `labssd` | i2c_driver + misc + `write` | `dd` 写像素 | 有接口，但仍私有 |
| 产品级 | framebuffer / DRM | `fbi`、Qt、LVGL、PIL | **接口标准化** |

每一步都在把业务往外推、把硬件抽象做得更通用。

**六、为什么业务不能放内核（不只是"规矩"，是工程代价）**

1. **崩溃半径**：内核态一个空指针 = 整机 panic；用户态一个异常 = 只死一个进程。把显示/协议逻辑放内核，等于把业务 bug 升格成系统级故障；
2. **调试成本**：用户态能 `gdb`、打日志、热更新；内核态要串口、要 `crash`，改一行就重编重载；
3. **迭代速度**：字体、界面、协议天天改，内核模块每次都要 `make` + `scp` + `rmmod/insmod`，还会带 taint；
4. **可组合性**：用户态可用任何语言与库；内核里只有 C，没有 libc、没有浮点、不能随便睡眠。

**七、例外：确实必须放在内核里的少数场景**

| 场景 | 为什么 |
|---|---|
| 开机 logo / splash | 用户态还没起来 |
| panic / oops 时显示错误码 | 用户态已经挂了 |
| 看门狗/异常状态指示 | 同上 |
| μs 级时序输出 | 用户态调度抖动太大 |

除这几类，"显示什么、什么时候显示"一律归用户态。

**一句话**：**驱动提供能力（能写像素、能读键、能开关），用户态提供意图（写什么、何时写）。** 接口不是函数调用，而是文件操作或子系统注册；能用标准子系统就不要自造 `/dev/xxx`。
#### 3.3 SPI 子系统（1 周）

手头没有 SPI Flash / SPI OLED，所以本节用 **MOSI↔MISO 回环**验证——**零外设**、零接线风险，五层框架与 3.2 完全一致。

##### 3.3.0 整体认知：SPI 与 I2C 的差别

| | I2C | SPI |
|---|---|---|
| 信号线 | SDA + SCL（2 根） | MOSI + MISO + SCLK + CS（4 根） |
| 选设备 | 7 位地址（软件寻址） | 片选线（硬件选通） |
| 应答 | 每字节 **ACK** | **没有 ACK** |
| 双工 | 半双工 | **全双工**（发的同时就在收） |
| 速率 | 100 kHz – 1 MHz | 数 MHz – 数十 MHz |
| 数据层判据 | `i2cdetect` 扫到地址 | **回环**、或读 JEDEC ID（`0x9F`） |

> SPI **没有“扫描”命令**——因为没有 ACK，也就没有“你在不在”的问答。要证明从设备存在，只能发一个它一定会回的请求（读 ID），或者像本节这样自己做回环。

##### 3.3.1 本节交付物

| # | 产物 | 判据 |
|---|---|---|
| 1 | SPI3 使能 | `/dev/spidev3.0`、`/sys/class/spi_master/spi3` |
| 2 | 回环线 | 40pin 针 19(MOSI) ↔ 针 21(MISO) |
| 3 | `spi_loop.c` | 长度×图案 78 例 + 速度 6 档 + 模式 4 种全过 |
| 4 | 反例 | 拔掉短接线后立刻大量 `first mismatch` |

##### 3.3.2 协议要点：四个必须搞对的细节

**① 四条线。** `SCLK` 时钟、`MOSI`（主出从入）、`MISO`（主入从出）、`CS` 片选（**低有效**）。一次传输由主设备拉低 CS 开始、拉高结束。

**② 模式（CPOL/CPHA）共 4 种**，由从设备手册决定：

| mode | CPOL | CPHA | 采样边沿 |
|---|---|---|---|
| 0 | 0 | 0 | 第一个边沿（上升） |
| 1 | 0 | 1 | 第二个边沿（下降） |
| 2 | 1 | 0 | 第一个边沿（下降） |
| 3 | 1 | 1 | 第二个边沿（上升） |

**回环时 4 种模式都能通过**（发和收用同一套时序）；换成真从设备，模式错一个就收不到数据。

**③ 全双工。** 发一个字节的同时就在收一个字节——这也是回环能成立的原因：`tx` 和 `rx` 必须给同样长度的缓冲。

**④ 两条路：**

| 路径 | 谁匹配 | 本实验 |
|---|---|---|
| `spidev`（用户态） | 设备树节点 `compatible = "rockchip,spidev"` | ✅ 用这条 |
| `spi_driver`（内核态） | 自己写的 `spi_driver` | 3.3.8 做了骨架，未实测 |

##### 3.3.3 引脚与接线

**官方 40pin 引脚关系**（[野火 SPI 章 §4.1](https://doc.embedfire.com/linux/rk356x/quick_start/zh/latest/quick_start/40pin/spi/spi.html)）：

| SPI 信号 | 40pin 物理针号 |
|---|---|
| **MOSI** | **19** |
| **MISO** | **21** |
| SCLK | 23 |
| CS0 | 24 |
| CS1 | 26 |

**内核侧确认**：`spi3m1_pins` = `GPIO4_C2`(CLK)、`GPIO4_C3`(MOSI)、`GPIO4_C5`(MISO)，`spi3m1_cs0` = `GPIO4_C6`（`rk3568-pinctrl.dtsi`）。

**回环接线**：

```text
40pin 针 19 (MOSI)  ──── 杜邦线 ────  40pin 针 21 (MISO)
```

- **断电接线**，接好再上电；
- 只短这两根，不碰 3.3V / GND；
- CLK(23)、CS0(24) 不用接任何东西。

##### 3.3.4 启用 SPI3（一次重启）

overlay `rk356x-lubancat-spi3-m1-overlay.dtbo` 已随镜像在 `/boot/dtb/overlay/` 下；它做的事：

```dts
&spi3 { status = "okay"; pinctrl-0 = <&spi3m1_cs0 &spi3m1_pins>; ... 
	spi_dev@0 { compatible = "rockchip,spidev"; reg = <0>; spi-max-frequency = <24000000>; };
};
```

**`CONFIG_SPI_SPIDEV=y`**（lubancat2_defconfig 第 438 行），且 Rockchip 的 `spidev.c` of_match 里有 `"rockchip,spidev"`，所以节点挂在 `spidev` 驱动上。

```bash
echo 'dtoverlay=/dtb/overlay/rk356x-lubancat-spi3-m1-overlay.dtbo' | sudo tee -a /boot/uEnv/uEnvLubanCat2N-V3.txt
sudo reboot
```

> **不要**同时启用 `...-spi3-m1-gpio-cs-overlay.dtbo`（它多占 CS1，官方说两者不能同时开）。本板 uEnv 第 16/88/89/90 行分别是 `i2c5-m0-disable`、`lab_key`、`lab_i2c3`、`spi3-m1`——**引脚不冲突**（按键 36、I2C3 是 3/5、SPI3 是 19/21/23/24）。

实测：

```console
$ ls /dev/spidev*
/dev/spidev3.0
$ ls /sys/class/spi_master/
spi3
$ cat /proc/device-tree/spi@fe640000/status; echo
okay
```

##### 3.3.5 回环程序与实测（2026-12-16）

源码在仓库 `code/my_drivers/10_spi/spi_loop.c`（本机 `~/lubancat-repo/code/my_drivers/10_spi/`），板上 `gcc` 编译：

```bash
gcc -O2 -Wall -o spi_loop spi_loop.c
sudo ./spi_loop /dev/spidev3.0
```

```c
// SPDX-License-Identifier: GPL-2.0
// SPI 回环自测：短接 40pin 19(MOSI) 与 21(MISO)，写什么就该读回什么
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/spi/spidev.h>

static int pass_cnt, fail_cnt;

static void fill_pattern(uint8_t *tx, size_t len, int kind)
{
	uint32_t s = 0x12345678;
	size_t i;

	for (i = 0; i < len; i++) {
		switch (kind) {
		case 0: tx[i] = 0x00; break;            /* 全 0 */
		case 1: tx[i] = 0xFF; break;            /* 全 1 */
		case 2: tx[i] = 0x55; break;            /* 0101 */
		case 3: tx[i] = 0xAA; break;            /* 1010 */
		case 4: tx[i] = (uint8_t)i; break;      /* 递增 */
		default:                                /* 伪随机 */
			s ^= s << 13; s ^= s >> 17; s ^= s << 5;
			tx[i] = (uint8_t)s;
		}
	}
}

static const char *kind_name(int k)
{
	static const char *n[] = { "0x00", "0xFF", "0x55", "0xAA", "inc", "rand" };
	return k < 6 ? n[k] : "?";
}

static void hexdump(const char *tag, const uint8_t *p, size_t n)
{
	size_t i;
	printf("    %-3s:", tag);
	for (i = 0; i < n && i < 16; i++)
		printf(" %02x", p[i]);
	printf("\n");
}

static int spi_setup(int fd, uint32_t mode, uint8_t bits, uint32_t speed)
{
	if (ioctl(fd, SPI_IOC_WR_MODE32, &mode) < 0) { perror("W_MODE32"); return -1; }
	if (ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bits) < 0) { perror("W_BITS"); return -1; }
	if (ioctl(fd, SPI_IOC_WR_MAX_SPEED_HZ, &speed) < 0) { perror("W_SPEED"); return -1; }
	return 0;
}

static int spi_xfer(int fd, const uint8_t *tx, uint8_t *rx, size_t len, uint32_t speed)
{
	struct spi_ioc_transfer tr;

	memset(&tr, 0, sizeof(tr));
	tr.tx_buf        = (unsigned long)tx;
	tr.rx_buf        = (unsigned long)rx;
	tr.len           = (uint32_t)len;
	tr.speed_hz      = speed;
	tr.bits_per_word = 8;
	tr.cs_change     = 0;
	return ioctl(fd, SPI_IOC_MESSAGE(1), &tr);
}

static int one_case(int fd, size_t len, int kind, uint32_t speed)
{
	static uint8_t tx[8192], rx[8192];
	size_t i;
	int ret;

	memset(tx, 0, sizeof(tx));
	memset(rx, 0, sizeof(rx));
	fill_pattern(tx, len, kind);

	ret = spi_xfer(fd, tx, rx, len, speed);
	if (ret < 0) {
		printf("FAIL len=%-4zu pat=%-4s transfer error ret=%d\n",
		       len, kind_name(kind), ret);
		fail_cnt++;
		return -1;
	}

	for (i = 0; i < len; i++) {
		if (tx[i] != rx[i]) {
			printf("FAIL len=%-4zu pat=%-4s speed=%-9u first mismatch @%zu: tx=%02x rx=%02x\n",
			       len, kind_name(kind), speed, i, tx[i], rx[i]);
			hexdump("tx", tx, len);
			hexdump("rx", rx, len);
			fail_cnt++;
			return -1;
		}
	}

	pass_cnt++;
	return 0;
}

int main(int argc, char **argv)
{
	const char *dev;
	uint32_t mode = 0, speed = 1000000;
	uint8_t bits = 8;
	static const size_t lens[] = { 1, 2, 3, 7, 8, 16, 31, 64, 100, 256, 512, 1024, 4096 };
	static const uint32_t speeds[] = { 500000, 1000000, 5000000, 10000000, 20000000, 24000000 };
	int fd, k, m;
	size_t li;

	if (argc < 2) {
		fprintf(stderr, "usage: %s <spi-dev> [mode] [speed_hz]\n", argv[0]);
		return 1;
	}
	dev = argv[1];
	if (argc >= 3)
		mode = (uint32_t)strtoul(argv[2], NULL, 0);
	if (argc >= 4)
		speed = (uint32_t)strtoul(argv[3], NULL, 0);

	fd = open(dev, O_RDWR);
	if (fd < 0) {
		perror("open");
		return 1;
	}

	if (spi_setup(fd, mode, bits, speed) < 0) {
		close(fd);
		return 1;
	}

	printf("device : %s\n", dev);
	printf("mode   : 0x%x\n", mode);
	printf("bits   : %u\n", bits);
	printf("speed  : %u Hz\n", speed);
	printf("---------------- pin19(MOSI) <-> pin21(MISO) ----------------\n");

	/* 1) 各种长度 × 各种图案 */
	for (li = 0; li < sizeof(lens) / sizeof(lens[0]); li++)
		for (k = 0; k < 6; k++)
			one_case(fd, lens[li], k, speed);

	printf("---- patterns: %d pass, %d fail ----\n", pass_cnt, fail_cnt);

	/* 2) 速度扫描（长度 64，0x55 图案） */
	{
		int p0 = pass_cnt, f0 = fail_cnt;
		for (li = 0; li < sizeof(speeds) / sizeof(speeds[0]); li++) {
			int r = one_case(fd, 64, 2, speeds[li]);
			printf("speed %-9u Hz : %s\n", speeds[li], r == 0 ? "OK" : "FAIL");
		}
		printf("---- speed sweep: %d pass, %d fail ----\n",
		       pass_cnt - p0, fail_cnt - f0);
	}

	/* 3) 模式扫描（0..3，1MHz） */
	{
		int p0 = pass_cnt, f0 = fail_cnt;
		for (m = 0; m < 4; m++) {
			if (spi_setup(fd, (uint32_t)m, 8, speed) < 0) {
				printf("mode %d : setup failed\n", m);
				fail_cnt++;
				continue;
			}
			int r = one_case(fd, 64, 2, speed);
			printf("mode %d : %s\n", m, r == 0 ? "OK" : "FAIL");
		}
		spi_setup(fd, mode, bits, speed);
		printf("---- mode sweep: %d pass, %d fail ----\n",
		       pass_cnt - p0, fail_cnt - f0);
	}

	close(fd);

	printf("================ %s (pass=%d fail=%d) ================\n",
	       fail_cnt ? "FAILED" : "ALL PASS", pass_cnt, fail_cnt);
	return fail_cnt ? 1 : 0;
}

```

实测：

```console
$ sudo ./spi_loop /dev/spidev3.0
device : /dev/spidev3.0
mode   : 0x0
bits   : 8
speed  : 1000000 Hz
---------------- pin19(MOSI) <-> pin21(MISO) ----------------
---- patterns: 78 pass, 0 fail ----
speed 500000    Hz : OK
speed 1000000   Hz : OK
speed 5000000   Hz : OK
speed 10000000  Hz : OK
speed 20000000  Hz : OK
speed 24000000  Hz : OK
---- speed sweep: 6 pass, 0 fail ----
mode 0 : OK
mode 1 : OK
mode 2 : OK
mode 3 : OK
---- mode sweep: 4 pass, 0 fail ----
================ ALL PASS (pass=88 fail=0) ================
```

**78 = 13 种长度 × 6 种图案**：长度 1/2/3/7/8/16/31/64/100/256/512/1024/4096，图案 0x00/0xFF/0x55/0xAA/递增/伪随机——逐字节比对，不是“全 0 全 1 碰巧对上”。

几个读数：

- **24 MHz 也全过**：40pin + 杜邦线这种非正式连接下回环无错，说明时序余量足够；
- 但**回环比真实从设备宽容**：没有建立/保持时间要求，24 MHz 过不代表接真实器件也能跑 24 MHz；
- **模式 0–3 全过**只说明“主设备自己收发自洽”，不能推断从设备的模式。

##### 3.3.6 五层验证（实测）

| 层 | 检查 | 结果 |
|---|---|---|
| 1 注册层 | `ls /dev/spidev*`、`ls /sys/class/spi_master/` | `/dev/spidev3.0`、`spi3` |
| 2 配置层 | `status`、`spi-max-frequency`、ioctl 设置 mode/bits/speed | `okay`；上限 24 MHz |
| 3 数据层 | 回环 `tx == rx` | 88/88 |
| 4 字节层 | 失败时 `hexdump` 对照；`spi_ioc_transfer` 的 tx/rx/len | 见 3.3.7 反例 |
| 5 生命周期层 | 注释 uEnv 的 spi3 行 → 重启 | `/dev/spidev3.0` 消失 |

##### 3.3.7 观察实验

| # | 操作 | 期望 | 记住什么 |
|---|---|---|---|
| ① | 断电拔掉 19–21 短接线，重跑 | 大量 `first mismatch`，`rx` 为 `0xFF`/`0x00`/随机 | 读回值真的来自回环，不是缓冲残留 |
| ② | `./spi_loop /dev/spidev3.0 0 50000000` | 看 `W_SPEED` 是否 `EINVAL`（超 DT 上限） | 上限由 `spi-max-frequency` 决定 |
| ③ | 只写 1 字节、只读 1 字节、写 4096 | 全过 | `len` 的边界 |
| ④ | `bits_per_word = 16`（需改程序） | 看是否支持 | 位宽不是随便设的，由从设备决定 |

**① 的实测（2026-12-16，拔掉短接线后）**

```console
$ sudo ./spi_loop /dev/spidev3.0
FAIL len=1    pat=0xFF speed=1000000   first mismatch @0: tx=ff rx=00
FAIL len=1    pat=0x55 speed=1000000   first mismatch @0: tx=55 rx=00
FAIL len=1    pat=0xAA speed=1000000   first mismatch @0: tx=aa rx=fb
FAIL len=1    pat=inc  speed=1000000   first mismatch @0: tx=00 rx=be
FAIL len=1    pat=rand speed=1000000   first mismatch @0: tx=a5 rx=ff
FAIL len=2    pat=0x00 speed=1000000   first mismatch @0: tx=00 rx=ff
...
```

两个细节：

- `rx` 在 `00` / `ff` / `fb` / `be` 之间**乱跳**——MISO 悬空时读到的是浮空电平，每次采样都不一样；
- **`len=1 pat=0x00` 那一项竟然“通过”了**（浮空恰好读到 0x00）。这就是为什么自测要 **13 种长度 × 6 种图案**：单一图案（尤其全 0）会产生**假 PASS**。
##### 3.3.8 内核侧 `spi_driver`（后续，未实测）

本节用的是 `spidev`（用户态），还没写内核模块。若要像 `labssd` 那样写 `spi_driver`，步骤是：

1. overlay 里把子节点 `compatible` 改成 `"lubancat,labspi"`（不再用 `rockchip,spidev`），重启；
2. 写 `spi_driver`：`probe(struct spi_device *spi)` 里用 `spi_sync(spi, &msg)` 或 `spi_write()/spi_read()` 做回环；
3. `remove` 清理。

关键 API：

```c
struct spi_transfer xfer = { .tx_buf = tx, .rx_buf = rx, .len = len };
struct spi_message msg;
spi_message_init(&msg);
spi_message_add_tail(&xfer, &msg);
ret = spi_sync(spi, &msg);      /* 同步；带锁，可睡眠 */
```

> 用户态 `spidev` 与内核 `spi_driver` 不能同时绑定同一个节点——要用内核驱动就把 overlay 的 `compatible` 换成自己的。

##### 3.3.9 常见报错

| 现象 | 根因 | 处理 |
|---|---|---|
| `/dev/spidev3.0` 不出现 | overlay 没启用 / `spi3` 没 okay | `ls /boot/dtb/overlay/`、`grep dtoverlay uEnv`、`cat status` |
| 打开了 `spidev` 但 `open` 失败 | 权限 | `sudo`，或查节点权限 |
| 回环结果全 `0xFF` / 大量 mismatch | 短接线没接好、接错针 | 19↔21；断电重接 |
| `W_SPEED` 报 `EINVAL` | 超过 `spi-max-frequency` | 降到 24 MHz 以内 |
| `open` 报 `EBUSY` | 另一个进程占着设备 | `lsof` / 关掉 |
| 改了代码但行为没变 | 没重编 / 没重传 | 见 3.2.8 的“三道闸门”（gcc 直接编，没有 make 跳过问题） |

##### 3.3.10 验收

- [ ] `ls /dev/spidev3.0` 存在
- [ ] `cat /proc/device-tree/spi@fe640000/status` → `okay`
- [ ] 回环 `ALL PASS (pass=88 fail=0)`
- [ ] 拔线后出现 mismatch（反例成立）
- [ ] 说得清：为什么 SPI 没有“扫描”，为什么回环 4 种模式都过、真从设备不行
- [ ] 知道 40pin 的 SPI 是 19/21/23/24/26 五根

##### 3.3.11 与 3.4 的衔接

3.4 PWM 的“数据层”判据不再是回环，而是**占空比 → 平均电压**（万用表）或 `/sys/class/pwm/pwmchipX/pwmY/` 的属性回读；五层框架照用。
#### 3.4 PWM 子系统（3 天）

`devm_pwm_get()` → `pwm_apply_state()`（period/duty/极性）。
40pin 用 `rk356x-lubancat-pwm8-m0-overlay.dtbo` 等；背光调光最直观。
验收：`/sys/class/pwm/pwmchipX/` 能看到通道，用户态可调占空比。

#### 3.5 IIO 与 ADC（1 周）

RK3568 片上 SARADC；`iio_dev` + `iio_chan_spec` + `iio_info`，数据经 `/sys/bus/iio/devices/iio:deviceX/in_voltage*_raw` 暴露。
验收：用可调电阻或 3.3V 分压，读数与实际电压误差 < 5%。

#### 3.6 RTC / sysfs / debugfs / 电源管理（各 2–3 天）

- RTC：`rtc_class_ops`（`read_time/set_time`），板载 RTC + 电池掉电保持
- sysfs：把驱动参数做成 `attribute_group`，避免"只能改代码重启"
- debugfs：`/sys/kernel/debug/<drv>/` 暴露调试计数、寄存器 dump
- 电源管理：`.suspend/.resume` 回调、`runtime_pm`、`dev_pm_ops`（VNC 挂起/唤醒场景可验证）

#### 3.7 单总线时序驱动：DHT11 / DHT22（1 周）

本次器材：**DHT11（蓝色网格、3 针模块）**，数据脚接 **40pin 针 7（GPIO3_B0，全局 104）**，输出走 **IIO**。这一节是全篇唯一“**没有任何子系统可套**”的驱动——只有一根线，靠“拉多久、等多久、高电平持续多少微秒”说话。

##### 3.7.0 整体认知：五层验证法换一种呈现

| 层 | 在 I2C/SPI 上 | 在本节 DHT11 上 |
|---|---|---|
| 注册层 | `/dev/i2c-3`、`/dev/spidev3.0` | `/sys/bus/iio/devices/iio:deviceN/name` = `lab-dht11` |
| 配置层 | 地址/模式/速度 | dts：`gpios` 三个 cell、`pinctrl` 的 `pcfg_pull_up` |
| 数据层 | ACK / 回环 | `in_temp_input`、`in_humidityrelative_input` 两个读数 |
| 字节层 | 24 字节事件 / 控制字节 | `dmesg` 里 `raw: 3d 00 13 00 50` + 校验和 |
| 生命周期层 | client 解绑、rmmod | `rmmod` → `removed`、`iio:device1` 消失 |

**这次没有“现成驱动”可借**

| 检查 | 结果 |
|---|---|
| `grep CONFIG_DHT11 /boot/config-4.19.232` | **`# CONFIG_DHT11 is not set`**（主线 `drivers/iio/humidity/dht11.c` 没编） |
| 其它 dht 模块 | `lsmod | grep -i dht` 空 |
| `CONFIG_IIO` | `=y`（可用，所以输出走 IIO） |

所以只能自写。树里还有一份野火自带的 `drivers/ebf_module/dht11/`（`compatible = "fire,temphum_dht11"`），但同样没加载。

##### 3.7.1 交付物

| # | 产物 | 判据 |
|---|---|---|
| 1 | overlay `lab_dht11.dtbo` | `/proc/device-tree/lab-dht11` 存在，`gpios` 3 个 cell |
| 2 | 驱动 `labdht11.ko` | `dmesg`：`probe ok: DHT11 on GPIO3_B0 (global 104)` |
| 3 | IIO 设备 | `iio:device1` 的 `name` = `lab-dht11` |
| 4 | 读数 | `in_temp_input` / `in_humidityrelative_input` 合理（毫°C / 毫%） |

##### 3.7.2 时序：一个 bit 长什么样（DHT11）

```text
主机拉低 ≥18ms → 释放（上拉恢复高）
  → 传感器应答：低 80us + 高 80us
  → 40 bit：每 bit = 50us 低 + 高电平
       高 26–28us  → 0
       高 70us     → 1
  → 结束：拉低 50us 后释放
```

**40 bit = 5 字节**（DHT11 格式）：

| 字节 | 含义 | 实测 `3d 00 13 00 50` |
|---|---|---|
| `buf[0]` | 湿度整数 | 0x3D = **61** % |
| `buf[1]` | 湿度小数（0–9） | 0 |
| `buf[2]` | 温度整数 | 0x13 = **19** °C |
| `buf[3]` | 温度小数（0–9） | 0 |
| `buf[4]` | 校验和 = 前四字节之和低 8 位 | 0x3D+0x13 = **0x50** ✓ |

**DHT11 与 DHT22 的字节格式不同**（这是最容易栽的坑）：

| | 湿度 2 字节 | 温度 2 字节 | 单位 |
|---|---|---|---|
| **DHT11** | `buf[0]` 整数 + `buf[1]` 小数 | `buf[2]` 整数 + `buf[3]` 小数 | 1 °C / 1 %RH（小数位 0–9） |
| DHT22/AM2302 | 16 位大端 `buf[0]<<8 \| buf[1]` | 16 位大端（bit15 为符号） | 0.1 °C / 0.1 %RH |

IIO 的单位是**千分之一**：`*1000` 给整数位、`*100` 给小数位：

```c
d->humi = (u32)buf[0] * 1000 + (u32)buf[1] * 100;   /* 62.0% → 62000 */
d->temp = (u32)buf[2] * 1000 + (u32)buf[3] * 100;   /* 19.2°C → 19200 */
```

##### 3.7.3 引脚与接线

| DHT11（3 针） | 40pin |
|---|---|
| VCC | **针 1**（3.3V） |
| DATA | **针 7**（GPIO3_B0，全局 104） |
| GND | **针 6**（GND） |

- 3 针模块一般自带 4.7k–10k 上拉（背面 `103`/`472`）；没有就让 overlay 的内部上拉顶上（本 overlay 用 `pcfg_pull_up`）；
- **先断电接线**；
- GPIO3_B0 的复用组只有 `bt1120_d6`（func 2）和 `eth1_refclko25m`（func 3），板级 dts 没有引用，`debug/gpio` 里也空闲。

##### 3.7.4 overlay：`code/dts/lab_dht11.dts`

```dts
/dts-v1/;
/plugin/;

#include <dt-bindings/gpio/gpio.h>
#include <dt-bindings/pinctrl/rockchip.h>

/ {
	fragment@0 {
		target-path = "/";
		__overlay__ {
			lab_dht11: lab-dht11 {
				compatible = "lubancat,lab-dht11";
				status = "okay";
				gpios = <&gpio3 RK_PB0 GPIO_ACTIVE_HIGH>;	/* 40pin 针 7 */
				pinctrl-names = "default";
				pinctrl-0 = <&lab_dht11_pin>;
			};
		};
	};

	fragment@1 {
		target = <&pinctrl>;
		__overlay__ {
			lab_dht11 {
				lab_dht11_pin: lab-dht11-pin {
					/* GPIO3_B0 = 40pin 针 7；GPIO 功能 + 内部上拉 */
					rockchip,pins = <3 RK_PB0 RK_FUNC_GPIO &pcfg_pull_up>;
				};
			};
		};
	};
};
```

编译（有 `#include`，先 cpp）：

```bash
cd ~/lubancat-repo/code/dts
K=~/lubancat/kernel
cpp -nostdinc -I $K/scripts/dtc/include-prefixes -undef -D__DTS__ \
    -x assembler-with-cpp -o /tmp/lab_dht11.pre.dts lab_dht11.dts
dtc -@ -I dts -O dtb -o lab_dht11.dtbo /tmp/lab_dht11.pre.dts
```

上板：`scp` 到 `/tmp` → `sudo cp` 到 `/boot/dtb/overlay/` → uEnv 加 `dtoverlay=/dtb/overlay/lab_dht11.dtbo` → `reboot`。

实测合并结果（`fdtoverlay` 离线）：

```text
lab-dht11 {
	phandle = <0x323>;
	pinctrl-0 = <0x322>;
	pinctrl-names = "default";
	gpios = <0x8f 0x08 0x00>;      ← gpio3 phandle、pin 8、flag 0
	status = "okay";
	compatible = "lubancat,lab-dht11";
};
```

##### 3.7.5 驱动源码：`code/my_drivers/11_labdht/labdht11.c`

```c
// SPDX-License-Identifier: GPL-2.0
/*
 * DHT11 单总线温湿度传感器：platform + gpiod + IIO
 * dts: compatible = "lubancat,lab-dht11"; gpios = <&gpio3 RK_PB0 GPIO_ACTIVE_HIGH>;
 * 读数: /sys/bus/iio/devices/iio:deviceN/in_temp_input         (m°C)
 *       /sys/bus/iio/devices/iio:deviceN/in_humidityrelative_input (m%RH)
 */
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/gpio/consumer.h>
#include <linux/delay.h>
#include <linux/ktime.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/iio/iio.h>

#define DHT11_INTERVAL_NS	1000000000LL	/* DHT11 两次采样至少间隔 1s */
#define DHT11_BIT_1_US		40		/* 高电平 > 40us 判为 1 */

struct dht11 {
	struct device		*dev;
	struct gpio_desc	*data;
	struct mutex		lock;
	ktime_t			last;
	u32			temp;		/* 毫摄氏度 */
	u32			humi;		/* 毫百分比 */
	bool			valid;
};

/* 等电平到 level；超时返回 -ETIMEDOUT */
static int dht11_wait_level(struct dht11 *d, int level, u32 timeout_us)
{
	ktime_t start = ktime_get();

	while (gpiod_get_value(d->data) != level) {
		if (ktime_to_us(ktime_sub(ktime_get(), start)) > timeout_us)
			return -ETIMEDOUT;
	}
	return 0;
}

/* 读一次：返回 0 成功，buf 为 5 字节原始数据（已校验） */
static int dht11_read_once(struct dht11 *d, u8 *buf)
{
	unsigned long flags;
	u32 dur;
	int i, ret = -ETIMEDOUT;

	memset(buf, 0, 5);

	/* 主机发起：拉低 >= 18ms 后释放 */
	gpiod_direction_output(d->data, 0);
	msleep(20);

	local_irq_save(flags);
	gpiod_direction_input(d->data);

	/* 传感器应答：低 80us + 高 80us，然后进入第 0 bit 的 50us 低 */
	if (dht11_wait_level(d, 0, 300))
		goto out;
	if (dht11_wait_level(d, 1, 300))
		goto out;
	if (dht11_wait_level(d, 0, 300))
		goto out;

	for (i = 0; i < 40; i++) {
		ktime_t t0;

		/* 当前在 50us 低，等它变高 */
		if (dht11_wait_level(d, 1, 200))
			goto out;

		t0 = ktime_get();
		while (gpiod_get_value(d->data) == 1) {
			if (ktime_to_us(ktime_sub(ktime_get(), t0)) > 200)
				goto out;
		}
		dur = ktime_to_us(ktime_sub(ktime_get(), t0));
		if (dur > DHT11_BIT_1_US)
			buf[i / 8] |= BIT(7 - (i % 8));
	}
	ret = 0;

out:
	local_irq_restore(flags);
	if (ret)
		return ret;

	if ((u8)(buf[0] + buf[1] + buf[2] + buf[3]) != buf[4]) {
		dev_err(d->dev, "checksum fail: %02x %02x %02x %02x %02x\n",
			buf[0], buf[1], buf[2], buf[3], buf[4]);
		return -EIO;
	}

	/* DHT11：buf[1]/buf[3] 恒为 0；按 DHT22 的 0.1 单位解析也能兼容 */
	d->humi = (u32)buf[0] * 1000 + (u32)buf[1] * 100;
	d->temp = (u32)buf[2] * 1000 + (u32)buf[3] * 100;
	dev_info(d->dev, "raw: %02x %02x %02x %02x %02x\n",
		 buf[0], buf[1], buf[2], buf[3], buf[4]);
	return 0;
}

static int dht11_update(struct dht11 *d)
{
	u8 buf[5];
	s64 wait_ns;
	int ret;

	mutex_lock(&d->lock);

	/* 距上次采样不足 1s 时先等够（DHT11 硬性要求） */
	if (ktime_after(d->last, 0) || d->valid) {
		wait_ns = DHT11_INTERVAL_NS -
			  ktime_to_ns(ktime_sub(ktime_get(), d->last));
		if (wait_ns > 0)
			msleep(DIV_ROUND_UP(wait_ns, 1000000));
	}

	ret = dht11_read_once(d, buf);
	d->last = ktime_get();
	if (!ret)
		d->valid = true;

	mutex_unlock(&d->lock);
	return ret;
}

static int dht11_read_raw(struct iio_dev *indio_dev,
			  struct iio_chan_spec const *chan,
			  int *val, int *val2, long mask)
{
	struct dht11 *d = iio_priv(indio_dev);
	int ret;

	if (mask != IIO_CHAN_INFO_PROCESSED)
		return -EINVAL;

	ret = dht11_update(d);
	if (ret)
		return ret;

	switch (chan->type) {
	case IIO_TEMP:
		*val = d->temp;
		break;
	case IIO_HUMIDITYRELATIVE:
		*val = d->humi;
		break;
	default:
		return -EINVAL;
	}
	*val2 = 0;
	return IIO_VAL_INT;
}

static const struct iio_chan_spec dht11_channels[] = {
	{
		.type = IIO_TEMP,
		.info_mask_separate = BIT(IIO_CHAN_INFO_PROCESSED),
	},
	{
		.type = IIO_HUMIDITYRELATIVE,
		.info_mask_separate = BIT(IIO_CHAN_INFO_PROCESSED),
	},
};

static const struct iio_info dht11_iio_info = {
	.read_raw = dht11_read_raw,
};

static int dht11_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct iio_dev *indio_dev;
	struct dht11 *d;
	int ret;

	indio_dev = devm_iio_device_alloc(dev, sizeof(*d));
	if (!indio_dev)
		return -ENOMEM;

	d = iio_priv(indio_dev);
	d->dev = dev;
	mutex_init(&d->lock);

	d->data = devm_gpiod_get(dev, NULL, GPIOD_IN);
	if (IS_ERR(d->data)) {
		dev_err(dev, "get gpio failed: %ld\n", PTR_ERR(d->data));
		return PTR_ERR(d->data);
	}

	indio_dev->name = "lab-dht11";
	indio_dev->modes = INDIO_DIRECT_MODE;
	indio_dev->info = &dht11_iio_info;
	indio_dev->channels = dht11_channels;
	indio_dev->num_channels = ARRAY_SIZE(dht11_channels);

	ret = devm_iio_device_register(dev, indio_dev);
	if (ret) {
		dev_err(dev, "iio register failed: %d\n", ret);
		return ret;
	}

	dev_info(dev, "probe ok: DHT11 on GPIO3_B0 (global 104)\n");
	return 0;
}

static int dht11_remove(struct platform_device *pdev)
{
	dev_info(&pdev->dev, "removed\n");
	return 0;
}

static const struct of_device_id dht11_of_match[] = {
	{ .compatible = "lubancat,lab-dht11" },
	{ }
};
MODULE_DEVICE_TABLE(of, dht11_of_match);

static struct platform_driver dht11_driver = {
	.probe	= dht11_probe,
	.remove	= dht11_remove,
	.driver	= {
		.name		= "lab-dht11",
		.of_match_table	= dht11_of_match,
	},
};
module_platform_driver(dht11_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("DHT11 single-wire humidity/temperature sensor (IIO)");

```

几个不可省的细节：

| 位置 | 为什么 |
|---|---|
| `gpiod_direction_output(d->data, 0); msleep(20);` | 主机发起信号，DHT11 要求 ≥18ms |
| `local_irq_save(flags)` … `local_irq_restore` | 40 个 bit 都在 μs 级，中断一插就会把“高电平持续多久”测歪；临界区里只用 `ktime_get()` + `gpiod_get_value()`，不能睡 |
| `ktime_to_us(ktime_sub(ktime_get(), t0))` | 用时间戳量脉宽，而不是数循环次数（循环次数随编译器优化变） |
| 阈值 **40us** | 0 的高电平 26–28us、1 是 70us，40 正好居中 |
| 校验和 | 前 4 字节之和低 8 位 = 第 5 字节；失败返回 `-EIO` |
| 1s 间隔 | DHT11 两次采样之间必须 ≥1s，驱动用 `ktime` 记上次时间并 `msleep` 等够 |
| 毫单位 | IIO 的 `PROCESSED` 用 m°C / m%RH：`buf[0]*1000 + buf[1]*100` |
| `dev_info("removed")` | 没有它，`rmmod` 后 dmesg 里看不出卸载路径跑没跑 |

> 编译时踩过一次：`.driver_module = THIS_MODULE` 在**这棵 4.19 树**里会报 `struct iio_info has no member named 'driver_module'`（较新内核才加），删掉即可。

##### 3.7.6 实测（2026-12-16）

```console
$ sudo insmod /tmp/labdht11.ko
[  132.476224] lab-dht11 lab-dht11: probe ok: DHT11 on GPIO3_B0 (global 104)

$ for d in /sys/bus/iio/devices/iio:device*; do echo "$d : $(cat $d/name)"; done
/sys/bus/iio/devices/iio:device0 : fe720000.saradc
/sys/bus/iio/devices/iio:device1 : lab-dht11

$ cat /sys/bus/iio/devices/iio:device1/in_temp_input
19000
$ cat /sys/bus/iio/devices/iio:device1/in_humidityrelative_input
61000

$ dmesg | tail -5
[ 1900.360278] lab-dht11 lab-dht11: raw: 3d 00 13 00 50
[ 1877.868532] lab-dht11 lab-dht11: removed
[ 1890.045864] lab-dht11 lab-dht11: probe ok: DHT11 on GPIO3_B0 (global 104)
```

- `19000` = 19.000 °C；`61000` = 61.000 %RH；
- `raw: 3d 00 13 00 50` → 61 %、19 °C、校验 `0x3D+0x13=0x50` ✓；
- 多次读取有时是 `3e 00 13 00 51`（62 %），属传感器 1% 的分辨率波动。

**换算踩过两次坑（都记下来）**：

| 现象 | 原因 |
|---|---|
| 读到 `51220` / `156160` | 按 DHT22 的 16 位大端拼（`(b0<<8|b1)*10`），而 DHT11 是“整数+小数”两字节 |
| 读到 `1900000` / `6200000` | 加了外层 `*100`：`(buf[0]*1000 + buf[1]) * 100` 多乘了 100；应只给小数位 `*100` |

**用范围也能判错**：DHT11 温度上限 50 °C、湿度上限 90 %RH——读到 51220（51.22°C）说明解析一定不对。

##### 3.7.7 观察实验

| # | 操作 | 期望 | 记住什么 |
|---|---|---|---|
| ① | 拔掉 DATA 线后再读 | 读返回 `-ETIMEDOUT`/`-EIO`，无新数值 | 超时路径生效 |
| ② | 连续快速 `cat` 两次 | 第二次会等够 1 s（或读同值） | 传感器最小间隔 1 s |
| ③ | 把公式改成 DHT22 的 `(b0<<8\|b1)*10` | 数值跑到 5 万以上、超量程 | 字节格式随型号 |
| ④ | 注释 `local_irq_save` 再读 20 次 | 偶发 `checksum fail` | 中断会打断 μs 级时序 |
| ⑤ | `dmesg -n 1` 后再 `cat` | 输出不再与 `raw:` 混行 | `printk` 走控制台、与 stdout 抢屏 |

##### 3.7.8 常见报错

| 现象 | 根因 | 处理 |
|---|---|---|
| `CONFIG_DHT11 is not set` | 内核没编自带驱动 | 自写（本节） |
| `get gpio failed: -16` | overlay 没生效 / 引脚被占用 | `ls /proc/device-tree/lab-dht11` |
| 读返回 `-ETIMEDOUT` | DATA 接线松、没上拉、没供电 | 量 DATA 空闲是否 3.3V；对齐针 7 |
| `checksum fail: xx xx xx xx xx` | 时序抖动或线太长 | 缩短杜邦线；多读几次；去观察实验 ④ 复现 |
| 读数大 100 倍 | 公式多了外层 `*100` | 见 3.7.2 |
| 读数超量程（>90 %RH / >50 °C） | 按 DHT22 格式解析了 DHT11 | 见 3.7.2 |
| `rmmod: Operation not permitted` | 没加 `sudo` | `sudo rmmod labdht11` |
| `rmmod: Module labdht11 is not currently loaded` | 已经卸过 / 没装 | `lsmod \| grep labdht11` |
| `rmmod` 后 dmesg 没 `removed` | `remove()` 里没有 `dev_info` | 加一行（本节已加） |
| `cat` 与 dmesg 混行 | `printk` 写控制台 | `sudo dmesg -n 1` 或把 `raw` 改成 `dev_dbg` |

##### 3.7.9 验收

- [ ] `/proc/device-tree/lab-dht11` 存在，`gpios = <&gpio3 RK_PB0 ...>`
- [ ] `probe ok: DHT11 on GPIO3_B0 (global 104)`
- [ ] `iio:device1` 的 `name` = `lab-dht11`，另有 `in_temp_input`、`in_humidityrelative_input`
- [ ] 读数落量程内（0–50 °C、20–90 %RH）
- [ ] `raw:` 五字节校验和成立
- [ ] `rmmod` 后 `removed`、`iio:device1` 消失
- [ ] 能解释 DHT11 与 DHT22 字节格式的差别，以及两次换算错误各错在哪

##### 3.7.10 与 3.8 的衔接

3.8 的 UART/ESP-01S 又回到“有子系统”——TTY + serdev；而这一节的价值在于：**没有任何框架兜底时，你靠的是什么**——时间戳、临界区、协议状态机、校验和。这四样在后面写任何“非标准协议”时都用得上。
#### 3.8 UART 与 ESP-01S（1 周）

分两段：先用户态打通，再进内核。**2026-12-17：UART3_M1 启用与回环已实测通过；第一次接 ESP-01S 时用板载 3.3V 给它供电，把板子拖掉网（见纪实第十八章），改用独立 3.3V 后继续。AT 握手、ATE0、AT+GMR 已通（AT 1.7.4.0，见 3.8.2）；WiFi 已连（STAIP 192.168.1.15），TCP 发送也通过（PC 收到 `RECV: hello from esp01s`）。用户态段 2026-12-17 全部通过；内核 serdev 段 2026-12-19 全部通过（见 3.8.6–3.8.10）。**

##### 3.8.0 先把引脚方案定对：选 `uart3-m1`，不是 `uart3-m0`

40pin 的串口在物理引脚 8/10，是 **UART3_M1**：

| 板端角色 | 40pin | SoC 引脚 | GPIO 号 | pinctrl 组 |
|---|---|---|---|---|
| UART3_TX | 8 | GPIO3_B7 | 111 | `uart3m1_xfer` |
| UART3_RX | 10 | GPIO3_C0 | 112 | `uart3m1_xfer` |
| GND | 6（9/14/20/25/30/34/39 也是 GND） | — | — | — |

**别选 `rk356x-lubancat-uart3-m0-overlay.dtbo`**：`uart3m0_xfer` 用的是 GPIO1_A0/A1（针 3/5），正是 3.2 已经给了 SSD1306 的 I2C3_M0（`lab_i2c3.dtbo`），针 3/5 会打架。`rk356x-lubancat-uart3-m1-overlay.dtbo` 把 `&uart3` 的 `pinctrl-0` 换成 `uart3m1_xfer` 并置 `status = "okay"`。

- `&uart3` = `serial@fe670000`（`rockchip,rk3568-uart` + `snps,dw-apb-uart`，中断 GIC_SPI 119，时钟 `SCLK_UART3` / `PCLK_UART3`）；`aliases` 里 `serial3 = &uart3` → `/dev/ttyS3`。调试串口是另一个口（`ttyFIQ0`/uart2），不影响。
- 目前 40pin 占用：3/5=I2C3、7=DHT11、19–26=SPI3、36=按键，都不碰 8/10。
- **内核配置事实**：`~/lubancat/kernel/.config` 是 `# CONFIG_SERIAL_DEV_BUS is not set`。所以“写 serdev 驱动”那一步之前，必须先改配置重编内核并更新板上的内核/模块（或另选纯 tty 路线）；这不挡用户态 AT 实验。

##### 3.8.1 实测：启用 UART3_M1 → `/dev/ttyS3` → 回环（2026-12-17）

启用（加完要重启一次；板子 uEnv 原本 31–36 行的 uart overlay 全是 `#` 注释）：

```bash
sudo cp -a /boot/uEnv/uEnvLubanCat2N-V3.txt /boot/uEnv/uEnvLubanCat2N-V3.txt.bak-uart
echo 'dtoverlay=/dtb/overlay/rk356x-lubancat-uart3-m1-overlay.dtbo' | sudo tee -a /boot/uEnv/uEnvLubanCat2N-V3.txt
grep -v '^#' /boot/uEnv/uEnvLubanCat2N-V3.txt | grep -i uart   # 只应出现刚加的那一行
sync
sudo reboot
```

重启后的实测输出：

```console
$ ls -l /dev/ttyS3
crw-rw---- 1 root dialout 4, 67 Dec 17 20:57 /dev/ttyS3
$ cat /proc/device-tree/serial@fe670000/status; echo
okay
$ readlink -f /sys/class/tty/ttyS3/device
/sys/devices/platform/fe670000.serial
$ dmesg | grep -iE 'ttyS3|fe670000' | tail -5
[    0.408086] fe670000.serial: ttyS3 at MMIO 0xfe670000 (irq = 75, base_baud = 1500000) is a 16550A
```

回环（短接 40pin 针 8 ↔ 针 10，先不接 ESP）：

```bash
sudo stty -F /dev/ttyS3 115200 cs8 -cstopb -parenb -crtscts raw -echo
sudo stty -F /dev/ttyS3 | head -1        # speed 115200 baud

# 终端 A（读）
sudo timeout 20 cat /dev/ttyS3 | hexdump -C
# 终端 B（写）
printf 'loop-uart3\r\n' | sudo tee /dev/ttyS3 > /dev/null
```

终端 A 收到 `loop-uart3` 原样回显（实测确认收到），`timeout` 20 秒后退出是正常的。期望字节：`6c 6f 6f 70 2d 75 61 72 74 33 0d 0a`。回环通过说明 **overlay/pinctrl/UART 驱动/tty/termios** 这条链全对。

##### 3.8.2 接 ESP-01S 与 AT 握手（2026-12-17）

ESP-01S 改用**独立 3.3V**供电：VCC 和 EN/CH_PD 都接独立 3.3V，GND 与板子 40pin 针 6 共地；ESP TX → 针 10，ESP RX → 针 8。板子 40pin 的 3.3V（针 1/17）不再给 ESP 用。之前用板载 3.3V 供电的掉网经过见纪实第十八章。

AT 握手实测（ESP 默认回显打开）：

```console
$ sudo timeout 60 cat /dev/ttyS3 | hexdump -C
00000000  41 54 0d 0a 0d 0a 4f 4b  0d 0a                    |AT....OK..|
0000000a
```

`41 54 0d 0a` 是 ESP 回显的 `AT\r\n`，后面 `0d 0a 4f 4b 0d 0a` 是它回的 `\r\nOK\r\n`。

> **不是 ESP 回得慢**：`hexdump -C`（`xxd`、`od` 也一样）要凑够 16 字节或等到 EOF 才输出。AT 的回应只有 10 字节，所以会一直压着，直到 `timeout 60` 把 cat 结束（整整 60 秒）才一下子显示出来。想看实时回应，用
> `sudo timeout 60 cat -v /dev/ttyS3`（`\r` 会显示成 `^M`，数据一到就打印）；大段数据、留档再用 `hexdump -C`。

关回显、读固件版本（实测，2026-12-17）：

```console
$ sudo timeout 120 cat -v /dev/ttyS3
^M
OK^M
AT version:1.7.4.0(Jul  8 2020 15:53:04)^M
SDK version:3.0.5-dev(52383f9)^M
compile time:Aug 28 2020 14:37:33^M
OK^M
```

- 第一行 `^M` + `OK^M` 是 `ATE0` 的返回，之后回显已关（看不到 `AT+GMR` 命令本身）；
- 固件：**AT version 1.7.4.0 / SDK version 3.0.5-dev**；这个版本的 `AT+GMR` 只打印 AT/SDK/compile time 三行，没有 `Bin version` 行；
- `cat -v` 把 `\r` 显示成 `^M`，所以 `OK^M` 不是乱码，是正常的 CR。

**WiFi 联网实测（2026-12-17）**：

```text
AT+CWJAP="<2.4G SSID>","<密码>"
WIFI CONNECTED
WIFI GOT IP

OK

AT+CIFSR
+CIFSR:STAIP,"192.168.1.15"
+CIFSR:STAMAC,"8c:aa:b5:cf:30:08"

OK
```

- 上面是 `cat -v` 的原文去掉 `^M` 后的样子（SSID/密码不记入文档）；
- ESP8266 走 `AT+CWMODE=1`（Station），连的是 **2.4GHz** 热点；`AT+CWJAP` 可能要十几秒，必须等到 `WIFI GOT IP` 才算真正拿到地址；
- 实测 ESP-01S 的 STAIP = **192.168.1.15**，STAMAC = **8c:aa:b5:cf:30:08**，和板子/PC 同一个 `192.168.1.0/24` 局域网。

##### 3.8.3 TCP 发送实测（2026-12-17）

PC（Windows，地址 `192.168.1.10`）先开 8080 端口监听：

```powershell
$listener = [System.Net.Sockets.TcpListener]::new([System.Net.IPAddress]::Any, 8080)
$listener.Start()
"listening on 0.0.0.0:8080 ..."
$client = $listener.AcceptTcpClient()
$reader = [System.IO.StreamReader]::new($client.GetStream())
"client: $($client.Client.RemoteEndPoint)"
"RECV: " + $reader.ReadLine()
```

第一次运行 Windows 防火墙会弹窗，需要允许专用网络；如果被拦了，用管理员 PowerShell 补一条规则：

```powershell
New-NetFirewallRule -DisplayName "ESP-01S TCP 8080" -Direction Inbound -Protocol TCP -LocalPort 8080 -Action Allow
```

板子终端 A（实时看）：`sudo timeout 180 cat -v /dev/ttyS3`。终端 B：

```bash
printf 'AT+CIPMUX=0\r\n' | sudo tee /dev/ttyS3 > /dev/null
printf 'AT+CIPSTART="TCP","192.168.1.10",8080\r\n' | sudo tee /dev/ttyS3 > /dev/null
```

`AT+CIPMUX=0` 是单连接；`AT+CIPSTART` 应返回 `CONNECT`、`OK`（IP/端口按你 PC 的实际值填）。

```bash
printf 'AT+CIPSEND=19\r\n' | sudo tee /dev/ttyS3 > /dev/null
# 等终端 A 出现 ">" 提示符，再发下面这 19 个字节
printf 'hello from esp01s\r\n' | sudo tee /dev/ttyS3 > /dev/null
```

`19` 必须等于实际发送的字节数：`hello from esp01s` 17 字节 + `\r\n` 2 字节 = 19；可用 `printf 'hello from esp01s\r\n' | wc -c` 核对。终端 A 会看到 `Recv 19 bytes`、`SEND OK`；PC 的 PowerShell 窗口打印（实测）：

```text
listening on 0.0.0.0:8080 ...
client: 192.168.1.15:14846
RECV: hello from esp01s
```

PC 上的 `client` 是 ESP-01S 的 STAIP 和它的临时源端口。最后关闭连接：

```bash
printf 'AT+CIPCLOSE\r\n' | sudo tee /dev/ttyS3 > /dev/null
```

**用户态段到这里全部通过**：overlay → `/dev/ttyS3` → 回环 → AT → WiFi → TCP。

##### 3.8.4 常见报错

| 现象 | 根因 | 处理 |
|---|---|---|
| `/dev/ttyS3` 不存在 | overlay 没启用，或错用了 `uart3-m0` | 用 `uart3-m1`；过滤 uEnv 的有效 dtoverlay 行只应有一行 uart；重启 |
| 回环无数据 | 没短接 8↔10 / 没做 `stty` / `cat` 没开 | 确认针号；`stty` 再发；同一时间只留一个 `cat` |
| 一接 ESP 就 SSH 断、`ip a` 全 NO-CARRIER | ESP 的 VCC 接了板子 3.3V，把 3.3V 轨拖垮 | 改独立 3.3V（≥300 mA）+ 共地；EN 也接这路（纪实第十八章） |
| ESP 反复 `ready` / AT 没回应 | 电源带不动、TX/RX 没交叉、EN 没拉高 | 量 3.3V；查 EN；ESP TX→针 10，ESP RX→针 8 |
| AT 回 `ERROR` | 不是大写、没以 `\r\n` 结尾、固件不支持 | 用大写 + `\r\n`；`AT+GMR` 看固件（本板 AT 1.7.4） |
| `hexdump -C` 半天不显示 | 它等凑满 16 字节或 EOF 才输出 | 实时看用 `cat -v`；`hexdump` 只用于最后留档 |
| `AT+CIPSTART` 超时 / ERROR | PC 监听没开、Windows 防火墙、IP 不对 | 管理员加 8080 入站规则；`ipconfig` 确认 PC 是 192.168.1.10 |
| `AT+CIPSEND` 后 `SEND FAIL` | 长度和实际字节数不一致 | `wc -c` 数准：`hello from esp01s\r\n` = 19 |

##### 3.8.5 验收（用户态，2026-12-17 已全部通过）

- [x] `ls -l /dev/ttyS3` → `crw-rw---- 1 root dialout 4, 67`
- [x] `status` → `okay`；dmesg → `fe670000.serial: ttyS3 at MMIO 0xfe670000 (irq = 75, base_baud = 1500000) is a 16550A`
- [x] 短接 8↔10 回环收到 `loop-uart3`
- [x] `AT` → `OK`；`AT+GMR` → AT version 1.7.4.0 / SDK version 3.0.5-dev
- [x] `AT+CWMODE=1` + `AT+CWJAP="<2.4G SSID>","<密码>"` → `WIFI CONNECTED` / `WIFI GOT IP` / `OK`；`AT+CIFSR` → STAIP `192.168.1.15`
- [x] `AT+CIPSTART="TCP","192.168.1.10",8080` → CONNECT；`AT+CIPSEND=19` 发 `hello from esp01s\r\n`，PC 收到 `RECV: hello from esp01s`
- [x] 能解释：本板为什么选 `uart3-m1` 而不是 `uart3-m0`；为什么 ESP-01S 不能用板子 3.3V 排针供电；`hexdump` 为什么“慢”
- [x] 知道 40pin UART3 是针 8（TX）/ 10（RX），GND 是 6 号针

##### 3.8.6 内核段 serdev：从 tty 到 serdev（2026-12-19 实测完成）

**内核视角**：TTY 子系统分层（`tty_driver` / `tty_port` / 线路规程）、`serdev` 总线如何把一路 UART 交给设备驱动（蓝牙、GPS 都是这么接的）。用户态走的是 tty；serdev 这条路的底层 **还是同一个 8250 控制器驱动**，只是换了一种上层用法。

- 8250 控制器驱动（`8250_dw`）：管寄存器、中断、FIFO、波特率——本板本来就有，不写。
- tty 路（3.8.1–3.8.5）：`/dev/ttyS3`，用户态 `stty`/`read`/`write` 自己解析 AT。
- serdev 路（本节）：`&uart3` 下挂一个带 `compatible` 的子节点，内核里的 serdev 客户端驱动 `labesp` 绑上去。它用 `serdev_device_open()` / `set_baudrate()` / `write()` 和 `receive_buf` 回调直接收发；**绑定时 8250 改注册 serdev 设备，`/dev/ttyS3` 不再出现**。

**前置条件（2026-12-17 确认）**：`.config` 里 `# CONFIG_SERIAL_DEV_BUS is not set`，`/sys/bus/serial` 也不存在。4.19 的 `serial_core.c` 已经会调用 `tty_port_register_device_attr_serdev()`，只差把 `CONFIG_SERIAL_DEV_BUS=y` + `CONFIG_SERIAL_DEV_CTRL_TTYPORT=y` 编进去（必须 `=y`：Kconfig 里 TTYPORT 依赖 `SERIAL_DEV_BUS != m`）——这需要重编内核，不是 insmod 一个模块能解决的。

##### 3.8.7 编新内核并替换（2026-12-19 实测）

**WSL：改配置、编新版本**

```bash
cd ~/lubancat/kernel
cp .config .config.pre-serdev
./scripts/config --enable SERIAL_DEV_BUS
./scripts/config --enable SERIAL_DEV_CTRL_TTYPORT
./scripts/config --set-str LOCALVERSION "-labserdev"
./scripts/config --disable LOCALVERSION_AUTO
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- olddefconfig
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- prepare        # ← 关键：刷新 auto.conf
grep -E 'SERIAL_DEV_BUS|SERIAL_DEV_CTRL_TTYPORT|^CONFIG_LOCALVERSION' .config
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- kernelrelease  # → 4.19.232-labserdev
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j4 Image modules
```

成功产物（实测）：`arch/arm64/boot/Image` 25M、`Module.symvers` 699K、`vmlinux` 374M；新内核 banner：`Linux version 4.19.232-labserdev (lilianglong@LAPTOP-V7S5NF0M) (gcc version 9.4.0 (Ubuntu 9.4.0-1ubuntu1~20.04.2), GNU ld (GNU Binutils for Ubuntu) 2.34) #25 SMP Sat Dec 19 07:27:15 CST 2026`。

**踩过的两个坑**

1. `make olddefconfig` 后直接 `make kernelrelease` 仍输出 `4.19.232`：`scripts/setlocalversion` 读的是 `include/config/auto.conf`，这个文件还是 12-05 的旧值（`CONFIG_LOCALVERSION=""`）。先 `make ... prepare`（或直接开始 `make Image modules`，构建开头会自动 syncconfig）就会变成 `4.19.232-labserdev`。
2. **`/boot/initrd` 这个无后缀软链优先级比 `initrd-${uname_r}` 高**：实测板上 `ls -lh /boot` 只有 `Image-4.19.232`（没有无后缀 `Image`）——所以改 `uname_r` 能选到 `Image-<新>`；但 `/boot/initrd -> initrd.img-4.19.232` 存在，boot.cmd 先试 `/initrd`，**只改 uname_r 仍会加载旧的 4.19.232 initrd**。改成带版本名的 initrd：`/boot/initrd-4.19.232 -> initrd.img-4.19.232`、`/boot/initrd-4.19.232-labserdev -> initrd.img-4.19.232-labserdev`，再删掉 `/boot/initrd`，这样 `uname_r` 一次切两个文件，回滚也只改一行。

**板端：备份 → 装 Image/模块 → 新 initrd → 切 uname_r**（实测顺序）

先备份（放 `/root/kernel-backup-4.19.232`；`/root` 是 700，`ls` 要 `sudo`）：

```bash
sudo mkdir -p /root/kernel-backup-4.19.232
sudo cp -a /boot/Image-4.19.232 /boot/initrd.img-4.19.232 /boot/boot.cmd /boot/boot.scr /boot/rk-kernel.dtb /boot/initrd /boot/uEnv /root/kernel-backup-4.19.232/
sudo cp -a /boot/dtb/overlay /root/kernel-backup-4.19.232/overlay
sudo tar -C /lib/modules -czf /root/kernel-backup-4.19.232/modules-4.19.232.tar.gz 4.19.232
```

WSL 里 `modules_install` 到暂存目录并打包（不能直接装到 WSL 的 /lib/modules）：

```bash
cd ~/lubancat/kernel
rm -rf /tmp/modstage && mkdir -p /tmp/modstage
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- INSTALL_MOD_PATH=/tmp/modstage modules_install
du -sh /tmp/modstage/lib/modules/4.19.232-labserdev    # 221M
tar -C /tmp/modstage/lib/modules -czf /tmp/modules-4.19.232-labserdev.tar.gz 4.19.232-labserdev
scp arch/arm64/boot/Image cat@<板子IP>:/tmp/Image-4.19.232-labserdev
scp /tmp/modules-4.19.232-labserdev.tar.gz cat@<板子IP>:/tmp/
```

板端：

```bash
sudo cp /tmp/Image-4.19.232-labserdev /boot/Image-4.19.232-labserdev
sudo tar -xzf /tmp/modules-4.19.232-labserdev.tar.gz -C /lib/modules/
sudo depmod -a 4.19.232-labserdev

sudo update-initramfs -c -k 4.19.232-labserdev
# W: Couldn't identify type of root file system for fsck hook  ← 警告，不是失败
# 它还会自动把 /boot/initrd 重新指向新的 initrd.img-...，所以必须接着改回带版本名的方案：
sudo ln -sfn initrd.img-4.19.232-labserdev /boot/initrd-4.19.232-labserdev
sudo ln -sfn initrd.img-4.19.232 /boot/initrd-4.19.232
sudo rm /boot/initrd

sudo sed -i 's/^uname_r=.*/uname_r=4.19.232-labserdev/' /boot/uEnv/uEnvLubanCat2N-V3.txt
grep -n '^uname_r=' /boot/uEnv/uEnvLubanCat2N-V3.txt
sync
sudo reboot
```

实测 `/boot` 结果：

```text
-rwxrwxr-x ... 25M Apr 28  2026 Image-4.19.232
-rwxr-xr-x ... 25M Dec 19 07:53 Image-4.19.232-labserdev
-rw-r--r-- ... 6.2M Feb 14  2019 initrd.img-4.19.232
-rw-r--r-- ... 6.8M Dec 19 07:55 initrd.img-4.19.232-labserdev
lrwxrwxrwx ... initrd-4.19.232 -> initrd.img-4.19.232
lrwxrwxrwx ... initrd-4.19.232-labserdev -> initrd.img-4.19.232-labserdev
```

`lsinitramfs /boot/initrd.img-4.19.232-labserdev | grep 'lib/modules/4.19.232-labserdev'` 能看到 `usr/lib/modules/4.19.232-labserdev/...`（Debian /lib→usr/lib）。

**重启后验收（还没加 serdev 子节点时）**：

```text
$ uname -r
4.19.232-labserdev
$ zcat /proc/config.gz | grep -E 'SERIAL_DEV_BUS|SERIAL_DEV_CTRL_TTYPORT'
CONFIG_SERIAL_DEV_BUS=y
CONFIG_SERIAL_DEV_CTRL_TTYPORT=y
$ ls -l /dev/ttyS3
crw-rw---- 1 root dialout 4, 67 ...
$ ls -ld /sys/bus/serial
drwxr-xr-x 4 root root 0 ...
$ dmesg | grep -iE 'ttyS3|fe670000'
[    0.425086] fe670000.serial: ttyS3 at MMIO 0xfe670000 (irq = 75, base_baud = 1500000) is a 16550A
```

**回滚**：SSH/串口能登录时，只需 `sudo sed -i 's/^uname_r=.*/uname_r=4.19.232/' /boot/uEnv/uEnvLubanCat2N-V3.txt && sync && sudo reboot`。旧 `Image-4.19.232`、`initrd-4.19.232`、`/lib/modules/4.19.232` 都没动过。

##### 3.8.8 lab_esp 子节点与 labesp 驱动

**设备树子节点 overlay**（`code/dts/lab_esp.dts`；只加子节点，vendor 的 uart3-m1 overlay 继续开）：

```dts
/dts-v1/;
/plugin/;

/ {
	compatible = "rockchip,rk3568";

	fragment@0 {
		target = <&uart3>;

		__overlay__ {
			lab_esp {
				compatible = "lubancat,labesp";
			};
		};
	};
};
```

`code/dts/Makefile` 的 `PLAIN` 列表加上了 `lab_esp.dts`。编译和离线预检：

```bash
cd ~/lubancat-repo/code/dts
dtc -@ -I dts -O dtb -o lab_esp.dtbo lab_esp.dts
fdtoverlay -i ~/lubancat/rk-kernel.dtb -o /tmp/merged-esp.dtb /tmp/u3m1.dtbo lab_esp.dtbo && echo MERGE_OK
fdtget /tmp/merged-esp.dtb /serial@fe670000 status              # okay
fdtget /tmp/merged-esp.dtb /serial@fe670000/lab_esp compatible  # lubancat,labesp
fdtget /tmp/merged-esp.dtb /serial@fe670000 pinctrl-0           # 740
```

`740` = `0x2e4` 是 `uart3m1-xfer` 的 phandle（反编译确认其 `rockchip,pins = <3 RK_PC0 4 ...>, <3 RK_PB7 4 ...>`）。`fdtget` 的 node 和 property 必须分成两个参数，写成 `/serial@fe670000/status` 会报 `must have an even number of arguments`。

上板（`lab_esp.dtbo` 放到 `/boot/dtb/overlay/`；uEnv 追加一行、在 vendor uart3-m1 之后）并重启后实测：

```text
$ ls -l /dev/ttyS3
ls: cannot access '/dev/ttyS3': No such file or directory      ← 正常：serdev 接管
$ cat /proc/device-tree/serial@fe670000/lab_esp/compatible; echo
lubancat,labesp
$ ls /sys/bus/serial/devices/
serial0  serial0-0
$ ls /sys/bus/serial/drivers/
（空：还没 insmod labesp）
dmesg:
[    0.424654] fe670000.serial: ttyS3 at MMIO 0xfe670000 (irq = 75, base_baud = 1500000) is a 16550A
[    0.424824] serial serial0: tty port ttyS3 registered
```

**完整驱动 `code/my_drivers/12_labesp/labesp.c`**（5.7K；用新内核树 `make` 实测零警告）：

```c
// SPDX-License-Identifier: GPL-2.0
/*
 * labesp - serdev client demo for ESP-01S (UART3 on LubanCat-2N)
 *
 * 设备树子节点：compatible = "lubancat,labesp"
 * 导出 /dev/labesp：write 送 AT 指令，read 收 ESP 的响应（原始字节流）
 */
#include <linux/module.h>
#include <linux/serdev.h>
#include <linux/of.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/kfifo.h>
#include <linux/wait.h>
#include <linux/jiffies.h>

#define LABESP_NAME		"labesp"
#define LABESP_BAUD		115200
#define LABESP_FIFO_SIZE	4096
#define LABESP_WRITE_MAX	256
#define LABESP_TX_TIMEOUT	msecs_to_jiffies(1000)

struct labesp {
	struct serdev_device	*serdev;
	struct miscdevice	mdev;
	struct kfifo		rx;
	spinlock_t		rx_lock;	/* 保护 kfifo 的写端 */
	wait_queue_head_t	rq;		/* 有数据时唤醒 read */
	struct mutex		read_lock;	/* 一次只允许一个 read */
	struct mutex		write_lock;	/* 串行化用户 write */
	unsigned int		baud;		/* 实际设置到的波特率 */
};

/* serdev 的接收回调：字节流，可能不带 \0、也不保证一条一条来；可以睡眠 */
static int labesp_receive_buf(struct serdev_device *serdev,
			      const unsigned char *data, size_t count)
{
	struct labesp *lab = serdev_device_get_drvdata(serdev);
	unsigned long flags;
	unsigned int copied;

	spin_lock_irqsave(&lab->rx_lock, flags);
	copied = kfifo_in(&lab->rx, data, count);
	spin_unlock_irqrestore(&lab->rx_lock, flags);

	if (copied)
		wake_up_interruptible(&lab->rq);

	return copied;
}

static const struct serdev_device_ops labesp_ops = {
	.receive_buf  = labesp_receive_buf,
	.write_wakeup = serdev_device_write_wakeup,
};

static ssize_t labesp_read(struct file *f, char __user *ubuf,
			   size_t count, loff_t *ppos)
{
	struct labesp *lab = container_of(f->private_data, struct labesp, mdev);
	unsigned int copied = 0;
	int ret;

	if (!count)
		return 0;
	if (count > LABESP_FIFO_SIZE)
		count = LABESP_FIFO_SIZE;

	if (mutex_lock_interruptible(&lab->read_lock))
		return -ERESTARTSYS;

	if (kfifo_is_empty(&lab->rx)) {
		if (f->f_flags & O_NONBLOCK) {
			mutex_unlock(&lab->read_lock);
			return -EAGAIN;
		}
		ret = wait_event_interruptible(lab->rq,
					       !kfifo_is_empty(&lab->rx));
		if (ret) {
			mutex_unlock(&lab->read_lock);
			return ret;
		}
	}

	ret = kfifo_to_user(&lab->rx, ubuf, count, &copied);
	mutex_unlock(&lab->read_lock);
	if (ret)
		return ret;
	return copied;
}

static ssize_t labesp_write(struct file *f, const char __user *ubuf,
			    size_t count, loff_t *ppos)
{
	struct labesp *lab = container_of(f->private_data, struct labesp, mdev);
	unsigned char kbuf[LABESP_WRITE_MAX];
	size_t n;
	int ret;

	if (!count)
		return 0;

	n = min(count, (size_t)sizeof(kbuf));
	if (copy_from_user(kbuf, ubuf, n))
		return -EFAULT;

	if (mutex_lock_interruptible(&lab->write_lock))
		return -ERESTARTSYS;

	/* 必须设 .write_wakeup：serdev_device_write() 带超时时会检查它 */
	ret = serdev_device_write(lab->serdev, kbuf, n, LABESP_TX_TIMEOUT);
	mutex_unlock(&lab->write_lock);
	if (ret < 0) {
		dev_err(&lab->serdev->dev, "serdev_device_write failed: %d\n", ret);
		return ret;
	}
	return n;
}

static const struct file_operations labesp_fops = {
	.owner  = THIS_MODULE,
	.read   = labesp_read,
	.write  = labesp_write,
	.llseek = no_llseek,
};

static int labesp_probe(struct serdev_device *serdev)
{
	struct device *dev = &serdev->dev;
	struct labesp *lab;
	int ret;

	lab = devm_kzalloc(dev, sizeof(*lab), GFP_KERNEL);
	if (!lab)
		return -ENOMEM;

	lab->serdev = serdev;
	spin_lock_init(&lab->rx_lock);
	mutex_init(&lab->read_lock);
	mutex_init(&lab->write_lock);
	init_waitqueue_head(&lab->rq);

	ret = kfifo_alloc(&lab->rx, LABESP_FIFO_SIZE, GFP_KERNEL);
	if (ret) {
		dev_err(dev, "kfifo_alloc failed: %d\n", ret);
		return ret;
	}

	/* 先准备好回调和私有数据，再 open：open 之后就可能收到字节 */
	serdev_device_set_drvdata(serdev, lab);
	serdev_device_set_client_ops(serdev, &labesp_ops);

	ret = serdev_device_open(serdev);
	if (ret) {
		dev_err(dev, "serdev_device_open failed: %d\n", ret);
		goto err_free_fifo;
	}

	/* 4.19 的 ttyport_open() 默认打开 CRTSCTS；本接线没接 RTS/CTS */
	serdev_device_set_flow_control(serdev, false);
	lab->baud = serdev_device_set_baudrate(serdev, LABESP_BAUD);
	if (lab->baud != LABESP_BAUD)
		dev_warn(dev, "set baudrate %u, wanted %u\n",
			 lab->baud, LABESP_BAUD);

	lab->mdev.minor = MISC_DYNAMIC_MINOR;
	lab->mdev.name  = LABESP_NAME;
	lab->mdev.fops  = &labesp_fops;
	lab->mdev.mode  = 0666;

	ret = misc_register(&lab->mdev);
	if (ret) {
		dev_err(dev, "misc_register failed: %d\n", ret);
		goto err_close;
	}

	dev_info(dev, "labesp probe ok: baud=%u, /dev/%s ready\n",
		 lab->baud, LABESP_NAME);
	return 0;

err_close:
	serdev_device_close(serdev);
err_free_fifo:
	kfifo_free(&lab->rx);
	return ret;
}

static void labesp_remove(struct serdev_device *serdev)
{
	struct labesp *lab = serdev_device_get_drvdata(serdev);

	misc_deregister(&lab->mdev);
	serdev_device_close(serdev);
	kfifo_free(&lab->rx);
	dev_info(&serdev->dev, "labesp removed\n");
}

static const struct of_device_id labesp_of_match[] = {
	{ .compatible = "lubancat,labesp" },
	{ }
};
MODULE_DEVICE_TABLE(of, labesp_of_match);

static struct serdev_device_driver labesp_driver = {
	.driver = {
		.name		= LABESP_NAME,
		.of_match_table	= labesp_of_match,
	},
	.probe	= labesp_probe,
	.remove	= labesp_remove,
};
module_serdev_device_driver(labesp_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("serdev client demo: ESP-01S AT over UART3 (LubanCat-2N)");
```

`12_labesp/Makefile` 与 09_labssd 的模板相同（`obj-m += labesp.o`，`KDIR ?= $(HOME)/lubancat/kernel`，`ARCH=arm64`，`CROSS_COMPILE=aarch64-linux-gnu-`，`M=$(CURDIR)`）。编译后 `modinfo labesp.ko`：`license: GPL`，`vermagic: 4.19.232-labserdev SMP mod_unload aarch64`。

**实测 1：probe 与节点**

```text
$ sudo insmod /tmp/labesp.ko
$ dmesg | tail -15
[ 3465.731294] labesp: loading out-of-tree module taints kernel.
[ 3465.734116] of_dma_request_slave_channel: dma-names property of node '/serial@fe670000' missing or empty
[ 3465.734248] ttyS3 - failed to request DMA, use interrupt mode
[ 3465.735944] labesp serial0-0: labesp probe ok: baud=115200, /dev/labesp ready
$ ls -l /dev/labesp
crw-rw-rw- 1 root root 10, 54 ...
$ ls -l /sys/bus/serial/drivers/labesp/
lrwxrwxrwx ... serial0-0 -> ../../../../devices/platform/fe670000.serial/serial0/serial0-0
```

`dma-names missing` / `failed to request DMA, use interrupt mode` 是 8250 首次 open 时尝试 DMA 失败后自动回退中断模式（设备树没给 `dma-names`），**不是 probe 失败**；115200 的 AT 小数据量用中断模式足够。`taints kernel` 是外部模块的正常提示。

**实测 2：/dev/labesp 收 AT**

```text
$ sudo timeout 20 cat -v /dev/labesp
AT^M
^M
OK^M

$ sudo timeout 20 cat -v /dev/labesp
AT+GMR^M
AT version:1.7.4.0(Jul  8 2020 15:53:04)^M
SDK version:3.0.5-dev(52383f9)^M
compile time:Aug 28 2020 14:37:33^M
OK^M
```

写 `/dev/labesp` 的命令与 tty 路一样，只是不再需要 `stty`——波特率/8N1/无流控在 probe 里设好。

**实测 3：生命周期**

```text
$ sudo rmmod labesp
[ 3704.251712] labesp serial0-0: labesp removed
$ ls -l /dev/labesp        → No such file or directory
$ ls -l /sys/bus/serial/drivers/   → 空（labesp 目录消失）
$ ls -l /dev/ttyS3         → 仍 No such file（lab_esp 子节点还在）
$ sudo insmod /tmp/labesp.ko
[ 3763.849656] labesp serial0-0: labesp probe ok: baud=115200, /dev/labesp ready
$ ls -l /dev/labesp        → crw-rw-rw- 1 root root 10, 54
```

**注意点**

- `rmmod` 前先停掉读 `/dev/labesp` 的进程（`cat`），否则模块被占用报 `in use`；本驱动 remove 顺序是 `misc_deregister → serdev_device_close → kfifo_free`。
- 要回到用户态 `/dev/ttyS3`：注释掉 uEnv 里 `dtoverlay=/dtb/overlay/lab_esp.dtbo` 那一行 → `sync` → `reboot`；**不用换回旧内核**（`SERIAL_DEV_BUS` 开着但无子节点时，8250 照常注册 ttyS3）。
- 重新做 3.1–3.7 的外部模块（labssd/labdht11 等）要按新内核重编；旧 `.ko` 的 vermagic 是 4.19.232，新内核下 `insmod` 会 `invalid module format`。

##### 3.8.9 serdev 段常见报错

| 现象 | 根因 / 处理 |
|---|---|
| `olddefconfig` 后 `kernelrelease` 还是旧值 | `auto.conf` 未刷新；先 `make ... prepare` 或直接 build 触发 syncconfig |
| `/dev/ttyS3` 还在、`/sys/bus/serial` 不存在 | 新内核没真正跑起来（`uname -r` 不对）/ overlay 的子节点没生效 |
| 加了 `lab_esp` 后 `/dev/ttyS3` 消失 | 正常；serdev 接管了该口 |
| `/sys/bus/serial/devices/` 没设备 | 子节点没被识别：查 `/proc/device-tree/serial@fe670000/lab_esp/compatible`、uEnv 是否启用 `lab_esp.dtbo`、`uname -r` |
| `insmod` 成功但 `probe` 没运行 | 查 `/sys/bus/serial/drivers/`、`lsmod`；OF compatible 必须逐字是 `lubancat,labesp` |
| AT 完全没响应 | 先看 probe 里 `baud=` 是否 115200；**`serdev_device_set_flow_control(serdev, false)` 是否漏了**（ttyport_open 默认 CRTSCTS）；再查独立 3.3V 与 TX/RX |
| `serdev_device_write` 返回 `-EINVAL` | `serdev_device_ops` 没设 `.write_wakeup = serdev_device_write_wakeup` |
| `write` 返回 `-ETIMEDOUT` | 对端没响应/流控/线断；检查 flow control 与接线 |
| `rmmod` 报 `in use` | 还有 `cat /dev/labesp` 阻塞读；先 Ctrl-C 结束 |
| dmesg 里有 `failed to request DMA, use interrupt mode` | 无 `dma-names`，8250 正常回退中断模式；115200 的 AT 不受影响 |
| 想彻底回旧内核 | 改 uEnv `uname_r=4.19.232`（`/boot/initrd-4.19.232` 已备好）→ `sync` → `reboot` |

##### 3.8.10 serdev 段验收

- [x] `uname -r` = `4.19.232-labserdev`；`/proc/config.gz` 显示 `SERIAL_DEV_BUS=y`、`SERIAL_DEV_CTRL_TTYPORT=y`
- [x] 新内核下（无子节点）`/dev/ttyS3` 仍在
- [x] `lab_esp.dts` 合并后 `status=okay`、`lab_esp/compatible=lubancat,labesp`、`pinctrl-0=0x2e4`
- [x] 挂子节点重启后 `/dev/ttyS3` 消失；`/sys/bus/serial/devices/` 出现 `serial0`、`serial0-0`
- [x] `insmod labesp.ko` → `labesp probe ok: baud=115200, /dev/labesp ready`；`/dev/labesp` 为 `10,54`
- [x] `AT` → OK；`AT+GMR` → AT 1.7.4.0 / SDK 3.0.5-dev
- [x] `rmmod` → `labesp removed`，`/dev/labesp` 消失；再次 `insmod` 能重新 probe
- [x] 说得清 tty 路（`/dev/ttyS3`）和 serdev 路（`/dev/labesp`）的区别与切换方法

**阶段验收**：四个可跑通的驱动（input 按键 / I2C-SSD1306 / 单总线 DHT / serdev-ESP01S）+ 一个统一用户态程序：**采集温湿度 → 刷 OLED → 经 ESP-01S 上报一行 JSON**。

---

### 阶段 4 进阶与调试（第 14–17 周）

按兴趣选 3–4 个方向，**每个方向都要产出一段可运行的代码或一份分析报告**：

| 方向 | 关键点 | 本板抓手 |
|---|---|---|
| DMA / IOMMU | `dma_alloc_coherent`、`dma_map_single`、cache 一致性、`of_dma_configure` | RK3568 有 IOMMU；先跑通"内存到内存"的 DMA 传输 |
| 帧缓冲 / DRM | `fb_info` 与 DRM 的关系，VOP 显示通路，`drm_simple_display_pipe` | HDMI 或 MIPI 屏显示一块色块 |
| 块设备 | `gendisk`、`blk-mq`、`submit_bio`、分区表 | 写一个 64MB 内存盘，`mkfs.ext4` + `mount` 成功 |
| USB | gadget（ConfigFS：U 盘/串口/网卡）、host 驱动枚举 | 板子通过 Type-C 变成一个 U 盘给 Windows |
| 网络 | `net_device`、NAPI、PHY、DSA/交换机；PCIe 网卡驱动 | 2N 的 2×2.5G 口（独立网卡芯片，挂载方式以原理图为准）值得单独研究 |
| SMP 与并发 | `per_cpu`、内存屏障、中断亲和（`/proc/irq/*/smp_affinity`） | 4 核跑并发压力测试对比 |
| 内核调试 | `ftrace`/`function_graph`、`kprobe`、`dynamic_debug`、`KASAN`、`kgdb`、oops 栈解读 | 见下方"调试工具箱" |

**调试工具箱（必须练熟）**：

```bash
# 动态调试：不重编内核就能打开某个模块的 pr_debug
echo 'module mychar +p' | sudo tee /sys/kernel/debug/dynamic_debug/control

# 函数跟踪：谁调用了我的 probe
sudo mount -t debugfs none /sys/kernel/debug    # 若未挂载
cd /sys/kernel/debug/tracing
echo function_graph | sudo tee current_tracer
echo mychar_probe | sudo tee set_ftrace_filter
echo 1 | sudo tee tracing_on ; cat trace

# 内核探针：不改代码观察函数参数
echo 'p:mychar_probe my_probe fd=%di' | sudo tee /sys/kernel/debug/tracing/kprobe_events

# oops 现场：看 Call trace 与 PC 值，用 arm64 的 addr2line
aarch64-linux-gnu-addr2line -e vmlinux -f 0xffff0000xxxxxxxx
```

**阶段验收**：写一份《一个真实 bug 的定位报告》——现象、复现步骤、用了什么工具、根因、修复、回归验证。

---

### 阶段 5 综合项目（第 18–20 周）

**项目 A（推荐，直接用你手上的三件硬件）——WiFi 环境监测终端**

- 硬件：DHT11/DHT22（单总线）+ SSD1306（I2C）+ ESP-01S（UART）+ 板载 LED/按键
- 驱动：
  - `dht`：platform + gpiod + 时序，经 IIO 暴露 `in_temp_input` / `in_humidityrelative_input`
  - `esp`：serdev 字符设备，透传 AT 指令
  - `ssd1306`：I2C 字符设备（或直接用内核 auxdisplay 驱动）
  - 一个平台驱动统一调参：`sample_ms`、`report_interval`、`alarm_threshold`
- 用户态：采集 → 刷 OLED（温湿度 + 时间）→ 拼 JSON → 经 ESP-01S `AT+CIPSEND` 发到 PC（`nc -l 8080` 验证），systemd 开机自启
- 工程化：Makefile、`.deb` 打包、README + 接线图 + overlay/dts 补丁、连续跑 24h 不崩
- 加分（接阶段 4 的"网络"方向）：把 ESP-01S 做成真正的 `net_device`，或用 PPP over UART 让板子走 WiFi 上网

**项目 B——USB gadget 复合设备**：板子同时呈现为 U 盘 + CDC 串口 + RNDIS 网卡（ConfigFS 配置，正好呼应你排错过的 RNDIS 故事）。

**项目 C——块设备驱动 + 文件系统**：自写 `gendisk`，`mkfs.ext4` 后挂载，读写大文件测吞吐。

**交付清单**：代码仓库（按 `01_xxx/` 分目录，含 Makefile）、每个实验一段"现象-原因-解决"记录（**直接并入本目录的纪实文档**）、overlay 与 dts 补丁、可编译的 `.ko` 与 deb 包。

#### 5.1 实测（2026-12-19）：WiFi 环境监测终端 MVP 全部打通

**结论**：DHT11 → 四行 OLED → ESP-01S → TCP JSON → PC，systemd 开机自启，已在新内核下实测通过。代码在 `code/envmon/`（`envmon.c`、`font8x16.h`、`Makefile`、`README.md`、`envmon.service`、`envmon.modules.conf`）与 `tools/envmon_recv.ps1`。本节的实测命令与输出为当天真实数据。

##### 5.1.1 接线（最终合并版）与电源

| 40pin | 功能 | 接到 |
|---|---|---|
| 1 | 3.3V | SSD1306 VCC |
| 3 | I2C3_SDA | SSD1306 SDA |
| 5 | I2C3_SCL | SSD1306 SCL |
| 6 | GND | ESP GND + ESP 独立 3.3V 电源 GND |
| 7 | GPIO3_B0 | DHT11 DATA |
| 8 | UART3_TX_M1 | ESP RXD |
| 10 | UART3_RX_M1 | ESP TXD |
| 17 | 3.3V | DHT11 VCC（**本次实际由另一块 ST 板的 3.3V 供电**；两路 3.3V 不能同时接） |
| 9 | GND | SSD1306 GND |
| 14 | GND | DHT11 GND |
| 2、4 | 5V | 不接 |

- ESP 的 VCC 和 EN 都接**独立 3.3V**，GND 与板子针 6 共地；EN 不要接板子 3.3V 排针（之前板子掉网事故见纪实第十八章）；
- DHT11 用外接 ST 板 3.3V 时，ST 板 GND 必须与鲁班猫 GND 共地；DHT 的 GND 同时接到板子针 14；
- 7（DHT 数据）、3/5（I2C3）、8/10（UART3）互不冲突；`lab_i2c3`、`lab_dht11`、`uart3-m1`、`lab_esp` 的 overlay 都开。

##### 5.1.2 Block 0：新内核下恢复三个设备

新内核把旧 `4.19.232` 的外部模块 vesmagic 作废，`labssd.ko`、`labdht11.ko` 必须在新内核树下 `make clean && make` 重编；`labesp.ko` 已在 3.8 编好。然后 scp 到板端 `/tmp`：

```bash
sudo insmod /tmp/labesp.ko
sudo insmod /tmp/labssd.ko
echo labssd 0x3c | sudo tee /sys/bus/i2c/devices/i2c-3/new_device
sudo insmod /tmp/labdht11.ko
```

实测 dmesg：

```text
labesp serial0-0: labesp probe ok: baud=115200, /dev/labesp ready
labssd 3-003c: probe ok: addr=0x3c, /dev/labssd ready
lab-dht11 lab-dht11: probe ok: DHT11 on GPIO3_B0 (global 104)
```

- `/dev/labssd` = `10, 53`；`/dev/labesp` = `10, 54`；
- `iio:device1` 的 `name = lab-dht11`，读数 `in_temp_input = 19000`、`in_humidityrelative_input = 59000`（之后在 55–59%RH 间波动，温度 19.8 左右）；
- **踩坑**：第一次 `new_device` 报 `labssd 3-003c: i2c write failed: -6 (want 26)` / `init sequence failed: -6`；`-6` = `-ENXIO` → I2C 地址无 ACK，不是驱动逻辑错。先 `echo 0x3c | sudo tee /sys/bus/i2c/devices/i2c-3/delete_device`，`sudo i2cdetect -y 3` 扫到 `3c`，再 `echo labssd 0x3c | sudo tee .../new_device` 就 probe ok 了。之前不要先怀疑驱动，先查 OLED 的 VCC/GND/SDA/SCL 与供电。

##### 5.1.3 统一用户态程序 `envmon`

- 文件：`code/envmon/envmon.c`，约 380 行；`font8x16.h` 是从内核 `lib/fonts/font_8x16.c` 抽取 ASCII 32–126 的 8×16 字库（95 个 glyph，1520 字节，GPL-2.0）。
- 参数：`envmon [--host 192.168.1.10] [--port 8080] [--interval 5] [--once] [--verbose]`；默认 host=192.168.1.10、port=8080、interval=5。
- **DHT 查找**：扫描 `/sys/bus/iio/devices/iio:device*/name`，按 `name == "lab-dht11"` 找，**不写死 iio:device1**；读两个 sysfs 的毫值，显示/JSON 时除以 1000 与 100（19000→19.0）。
- **OLED**：
  - 128×64、1024 字节；`fb[(y/8)*128 + x]`，bit `(y%8)` 是页内行；
  - 每帧四行（y=0/16/32/48，8×16 字体，16 列 × 4 行）：
    `LABCAT ENVMON` / `T:19.8C H:56.0%` / `TIME:12:36:22` / `SENT:1`；
  - **必须每次 open→write(1024)→close**：`labssd` 的 fops `.llseek = no_llseek` 且 `labssd_write` 用 `*ppos`，写完 1024 后 `*ppos=1024`，同一 fd 再写会 `-EINVAL`；**不要用 `lseek(fd,0)`**（no_llseek 会 `-ESPIPE`）。第一版计划的 lseek 复位是错的，已按实际驱动改。
  - 8×16 font 的 bit7 是左边，页面字节 bit0 是最上面一行；实测文字方向正常（若换模块方向不同要改 `fb_draw_text` 的位映射）。
- **AT**（通过 `/dev/labesp`，serdev）：`AT` → `ATE0` → `AT+CIPCLOSE`（无连接会 ERROR，忽略）→ `AT+CIPMUX=0`；每条数据 `AT+CIPSTART="TCP","192.168.1.10",8080`（等 `CONNECT`/`OK`）→ `AT+CIPSEND=<len>`（等 `>`）→ 写 JSON → 等 `SEND OK` → `AT+CIPCLOSE`。非阻塞 open + `poll()` 超时（2s/5s）。`len` 用 `snprintf` 返回值（含末尾 `\n`）。
- **JSON**（一行一条，`\n` 结尾）：
  ```json
  {"ts":"2026-12-19T12:37:00","seq":7,"temp_c":19.8,"humi_pct":56.0}
  ```
  `seq` 只在 `SEND OK` 后加 1，失败不消耗号，下一轮复用同一 seq 重试。
- **失败行为**：`send_report()` 失败返回 -1，主循环只打印 `SEND ERR` 继续下一轮；下一次 `AT+CIPCLOSE` + `CIPSTART` 重连。`--once` 则返回非 0。
- **Makefile 坑**：`CC ?= aarch64-linux-gnu-gcc` 会被 GNU make 内建的 `CC=cc` 抢先（`?=` 不覆盖），结果在 WSL 编出 x86-64 ELF，板上报 `/tmp/envmon: 1: /tmp/envmon:ELF: not found`、乱码。必须写 `CC = aarch64-linux-gnu-gcc`，`make clean && make`，`file envmon` 看到 `ARM aarch64` 才对。

##### 5.1.4 Block 2 实测：`--once`

```console
$ sudo /tmp/envmon --host 192.168.1.10 --port 8080 --once
envmon: T=19.8C H=57.0% seq=1 -> SENT
$ echo $?
0
```

PC 端 `envmon_recv.ps1` 日志多出对应 JSON 一行；OLED 四行显示正常（已确认字形方向正确）。

##### 5.1.5 Block 3 实测：主循环与断线重连

`sudo timeout 70 /tmp/envmon --host 192.168.1.10 --port 8080 --interval 5`：

- 终端 `seq` 1→11 全部 `SENT`；PC 日志最后 `seq` 4→11 连续（之前 `seq` 1–3 在更早的日志行里）；
- 相邻时间约 6–7 秒（代码是每次发送完再 `sleep(5)`，再加 AT 耗时；不是精确 5 秒）；
- 温湿度 19.8°C、58→57%RH。

断线重连（PC 接收端 Ctrl+C 停 15–20 秒）：

```text
envmon: T=19.0C H=59.0% seq=3 -> SENT
envmon: send payload failed
envmon: T=19.0C H=59.0% seq=3 -> SEND ERR
envmon: AT+CIPSTART 192.168.1.10:8080 failed
envmon: T=19.0C H=59.0% seq=3 -> SEND ERR
envmon: AT+CIPSTART ... failed
envmon: T=19.0C H=59.0% seq=3 -> SEND ERR
envmon: T=19.0C H=58.0% seq=4 -> SENT
...
envmon: T=19.4C H=59.0% seq=14 -> SENT
```

PC 恢复监听后从 `seq=4` 起重连续上（日志到 `seq=15`）。程序未退出，`seq` 继续。

##### 5.1.6 Block 4 实测：systemd 开机自启

安装：

```bash
sudo install -m 0755 /tmp/envmon /usr/local/bin/envmon
sudo mkdir -p /lib/modules/4.19.232-labserdev/extra
sudo cp /tmp/labdht11.ko /tmp/labssd.ko /tmp/labesp.ko /lib/modules/4.19.232-labserdev/extra/
sudo depmod -a 4.19.232-labserdev
printf '%s\n' labdht11 labssd labesp | sudo tee /etc/modules-load.d/envmon.conf
# envmon.service 见 code/envmon/envmon.service（systemd unit），拷到 /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now envmon.service
```

`envmon.service` 要点：`After=systemd-modules-load.service`；`ExecStartPre` 先 modprobe 三个模块；再 `[ -d /sys/bus/i2c/devices/3-003c ] || echo labssd 0x3c > /sys/bus/i2c/devices/i2c-3/new_device`；`ExecStart=/usr/local/bin/envmon --host 192.168.1.10 --port 8080 --interval 5`；`Restart=always`；`RestartSec=3`；`WantedBy=multi-user.target`。

`sudo reboot` 后实测：

```console
$ uname -r
4.19.232-labserdev
$ lsmod | grep -E 'labdht11|labssd|labesp'
labesp                 16384  1
labssd                 16384  0
labdht11               16384  0
$ ls -l /dev/labssd /dev/labesp
crw-rw-rw- 1 root root 10, 54 ... /dev/labesp
crw-rw-rw- 1 root root 10, 53 ... /dev/labssd
$ systemctl is-enabled envmon.service
enabled
$ systemctl is-active envmon.service
active
```

`systemctl status` 显示 `Active: active (running) since Sat 2026-12-19 12:36:22 CST`、四个 ExecStartPre 全部 `SUCCESS`、Main PID=558；journal：

```text
Dec 19 12:37:00 lubancat envmon[558]: envmon: T=19.8C H=56.0% seq=7 -> SENT
...
Dec 19 12:38:59 lubancat envmon[558]: envmon: T=19.8C H=55.0% seq=26 -> SENT
```

PC 接收端在板子重启后自动继续收到 JSON。**Block 4 通过**。

##### 5.1.7 验收状态（截至 2026-12-19 12:40）

- [x] Block 0：新内核下 `labssd`/`labdht11`/`labesp` 恢复；DHT 19000/59000
- [x] Block 1：PC 持续接收端 + 手工 67 字节 JSON 冒烟
- [x] Block 2：`envmon --once` → `T=19.8C H=57.0% seq=1 -> SENT`，退出码 0，OLED 正常
- [x] Block 3：循环 `seq` 连续；断线重连后不退出、继续
- [x] Block 4：`reboot` 后 modules-load、`/dev/labssd`、`/dev/labesp`、`envmon.service` enabled + active，PC 持续收到 JSON
- [x] README + `envmon.service` + `tools/envmon_recv.ps1` 已入库
- [x] `.deb` 已构建：`build/envmon_1.0.0-1_arm64.deb`（146K，`Package: envmon`、`Version: 1.0.0-1`、`Architecture: arm64`、`Maintainer: lilianglong <lilianglong@nudt.edu.cn>`）；安装待 24h 烤机结束后验证
- [ ] 24h 烤机验收：从 2026-12-19 12:36:22 CST 起；次日检查 `journalctl`、`seq` 连续性、`NRestarts`

##### 5.1.8 `.deb` 打包与安装（2026-12-19 构建完成，安装待烤机结束）

WSL 里已构建出 `build/envmon_1.0.0-1_arm64.deb`（146K；2026-12-19 12:58 重建）。下面是从 README 同步过来的完整流程：

已构建（2026-12-19）：`build/envmon_1.0.0-1_arm64.deb`，146K，`Package: envmon`、`Version: 1.0.0-1`、`Architecture: arm64`、`Maintainer: lilianglong <lilianglong@nudt.edu.cn>`。**先只构建、不安装**：`postinst` 会 `systemctl restart envmon.service`，`seq` 会从 1 重新开始；要等 24h 烤机结束再 `dpkg -i`。

**包内文件**

| 包内路径 | 说明 |
|---|---|
| `/usr/local/bin/envmon` | 主程序（0755，ARM aarch64） |
| `/etc/systemd/system/envmon.service` | systemd 单元 |
| `/etc/modules-load.d/envmon.conf` | 开机加载模块名单 |
| `/lib/modules/4.19.232-labserdev/extra/labssd.ko` | 三个内核模块（绑定 4.19.232-labserdev） |
| `/lib/modules/4.19.232-labserdev/extra/labdht11.ko` | 同上 |
| `/lib/modules/4.19.232-labserdev/extra/labesp.ko` | 同上 |
| `/usr/share/doc/envmon/README.md` | 本文件 |

**在 WSL 里手工构建**

**必须在仓库根目录执行**：

```bash
cd ~/lubancat-repo
PKG=$PWD/build/envmon_1.0.0-1_arm64
rm -rf "$PKG"
mkdir -p "$PKG/DEBIAN" "$PKG/usr/local/bin" \
         "$PKG/etc/systemd/system" "$PKG/etc/modules-load.d" \
         "$PKG/lib/modules/4.19.232-labserdev/extra" "$PKG/usr/share/doc/envmon"

install -m 0755 code/envmon/envmon "$PKG/usr/local/bin/envmon"
install -m 0644 code/envmon/envmon.service "$PKG/etc/systemd/system/envmon.service"
install -m 0644 code/envmon/envmon.modules.conf "$PKG/etc/modules-load.d/envmon.conf"
install -m 0644 code/envmon/README.md "$PKG/usr/share/doc/envmon/README.md"
install -m 0644 code/my_drivers/09_labssd/labssd.ko "$PKG/lib/modules/4.19.232-labserdev/extra/"
install -m 0644 code/my_drivers/11_labdht/labdht11.ko "$PKG/lib/modules/4.19.232-labserdev/extra/"
install -m 0644 code/my_drivers/12_labesp/labesp.ko "$PKG/lib/modules/4.19.232-labserdev/extra/"
```

`$PKG/DEBIAN/control`：

```text
Package: envmon
Version: 1.0.0-1
Architecture: arm64
Maintainer: lilianglong <lilianglong@nudt.edu.cn>
Section: utils
Priority: optional
Depends: libc6 (>= 2.17)
Installed-Size: 1024
Description: LubanCat-2N WiFi environment monitor
 Reads DHT11 via IIO, shows values on SSD1306,
 sends one JSON line per sample to a PC over ESP-01S.
```

`$PKG/DEBIAN/postinst`（`chmod 0755`）：

```sh
#!/bin/sh
set -e
case "$1" in
  configure)
    depmod -a 4.19.232-labserdev >/dev/null 2>&1 || true
    if [ -d /run/systemd/system ]; then
      systemctl daemon-reload || true
      systemctl enable envmon.service >/dev/null 2>&1 || true
      systemctl restart envmon.service || true
    fi
    ;;
esac
exit 0
```

构建并检查：

```bash
chmod 0755 "$PKG/DEBIAN/postinst"
dpkg-deb --build --root-owner-group "$PKG" "$PWD/build/envmon_1.0.0-1_arm64.deb"
dpkg-deb --info "$PWD/build/envmon_1.0.0-1_arm64.deb" | head -30
dpkg-deb --contents "$PWD/build/envmon_1.0.0-1_arm64.deb" | head -40
```

**安装（24h 烤机结束后）**

```bash
scp build/envmon_1.0.0-1_arm64.deb cat@<板子IP>:/tmp/
sudo dpkg -i /tmp/envmon_1.0.0-1_arm64.deb
dpkg -l envmon
dpkg -L envmon
systemctl is-active envmon.service
journalctl -u envmon -n 10 --no-pager
```

`postinst` 会 `depmod` → `daemon-reload` → `enable` → `restart`；所以装完 `seq` 从 1 重新开始是正常的。随后再 `sudo reboot` 确认一次自启。卸载：

```bash
sudo systemctl disable --now envmon.service
sudo dpkg -r envmon
```

**打包坑**

1. `$PWD/build/...` 只有在**仓库根目录**才对。一旦 `cd` 到 `.../DEBIAN`，`$PWD/build` 就成 `DEBIAN/build`，`dpkg-deb` 会报 `unable to create '.../DEBIAN/build/...': No such file or directory`；`dpkg-deb --info build/...` 同样报 `No such file or directory`。用绝对路径最稳：`/home/lilianglong/lubancat-repo/build/envmon_1.0.0-1_arm64.deb`。
2. 输出 `.deb` 是 `$PKG` 的**同级**（`build/envmon_1.0.0-1_arm64.deb`），不要写进 `$PKG/DEBIAN/` 里面。
3. `Maintainer` 不要留 `<你的邮箱>` 占位符；改成真实邮箱后再打。`dpkg-deb --info ... | grep Maintainer` 核对。
4. 打包前确认：`file code/envmon/envmon` 是 `ARM aarch64`；三个 `.ko` 的 `modinfo vermagic` 都是 `4.19.232-labserdev ...`。
5. 包里的模块路径写死 `4.19.232-labserdev`，换内核要重编模块并重打包。

---

## 五、每周节奏与里程碑

| 周 | 内容 | 周末必达里程碑 |
|---|---|---|
| 1 | 环境、源码、`hello.ko` | 板上 insmod/rmmod 成功，内核能编译 |
| 2 | 字符设备骨架 | `/dev/mychar` 可读写 |
| 3 | 并发保护、定时器 | LED 可闪烁，并发测试不崩 |
| 4 | 复习 + 重构 | 驱动改用 devm_*，rmmod 无泄漏 |
| 5 | 设备模型、sysfs 属性 | 驱动参数可从 /sys 修改 |
| 6 | 设备树 + overlay | 自写 overlay 生效，`/proc/device-tree` 可见 |
| 7 | platform + 中断 + poll | 按键中断驱动，poll 唤醒成功 |
| 8–9 | input + I2C（SSD1306） | `evtest` 与 `i2cdetect` 双通过，屏能刷字 |
| 10–11 | 单总线 DHT + UART/ESP-01S | DHT 读数合理；`AT` 返回 `OK` |
| 12–13 | IIO/ADC + RTC + 电源管理 | ADC 读数准确，RTC 掉电走时 |
| 14–15 | DMA / 块设备 / USB | 任选两个跑通 |
| 16–17 | 调试工具 + bug 报告 | 能用 ftrace 解释一次调用链 |
| 18–20 | 综合项目 + 打包 | 上电自启的完整演示 |

---

## 六、十条工程习惯

1. **每次 `insmod` 前先 `dmesg -C`**，让日志只包含本次加载的信息。
2. **模块与内核严格同源**：`modinfo xxx.ko | grep vermagic` 必须与板端 `uname -r` 一致；不一致就重编，**不要用 `--force`**。
3. **能 overlay 就不改主 dts**：主 dts 一旦改错可能导致不开机，overlay 错误最多是"没生效"。
4. **改 `/boot` 前先备份**：`sudo cp /boot/rk-kernel.dtb{,.bak}`，`sudo cp /boot/uEnv/uEnvLubanCat2N-V3.txt{,.bak}`。
5. **实验系统与生产系统分离**：TF 卡启动一套系统做实验，eMMC 那套保持干净（你已有的 TF 卡启动 + tar/dd 备份经验正好用上）。
6. **驱动不放内核源码树里**：用外部模块（`obj-m` + `M=`），内核树保持只读，方便 `git pull`。
7. **每个实验独立 git 仓库或分支**，commit message 写清"现象/改动/验证"。
8. **错误码要有意义**：`-ENODEV`（没找到设备）、`-EBUSY`（资源被占）、`-EINVAL`（参数错）、`-EFAULT`（用户指针错），不要一律 `-1`。
9. **`remove()` 里必须对称释放**：`devm_*` 能省掉 80% 的清理 bug。
10. **写文档**：每个驱动产出"接线 + dts 片段 + 加载命令 + 现象"三件套，直接进纪实文档。

---

## 七、坑位速查表

| 现象 | 常见原因 | 处理 |
|---|---|---|
| `insmod: invalid module format` | vermagic 不匹配（内核版本/配置/编译器不同） | 用同源 SDK 与同一 `.config` 重编；对比 `modinfo` 与 `uname -r` |
| `insmod: Unknown symbol in module` | 依赖模块未加载 / 符号未导出 | `modprobe` 按依赖加载；检查 `EXPORT_SYMBOL` |
| 加载成功但没有 `/dev/xxx` | 未 `class_create/device_create`，或 udev 未运行 | `systemctl status systemd-udevd`；手动 `mknod` 验证 |
| `dmesg` 里看不到 `pr_info` | printk 等级高于 console 等级 | `echo 8 > /proc/sys/kernel/printk`，或改用 `pr_err` |
| 改了 dts 没变化 | 改的不是 `rk-kernel.dtb` 指向的文件；没重编 dtb；overlay 未在 uEnv 启用 | `ls -l /boot/rk-kernel.dtb`（本板应为 `dtb/rk3568-lubancat-2n-v3.dtb`）；确认 `uEnvLubanCat2N-V3.txt` 行首无 `#` |
| `gpiod_get` 返回 `-EBUSY` | 引脚已被其他功能占用（pinctrl 冲突） | 查 `/sys/kernel/debug/pinctrl/*/pinmux-pins`，换引脚或关掉冲突外设 |
| I2C 读返回 `-ENXIO` / `-EREMOTEIO` | 地址错、设备未上电、overlay 没开、上拉缺失 | `i2cdetect -y N` 扫地址；万用表量电平 |
| 中断一直不进 | 触发方式错、引脚复用没配对、dts 没给 `interrupts` | `cat /proc/interrupts` 看计数；确认 `interrupt-parent` |
| 内核 oops / 挂死 | 空指针、越界、在中断里睡眠 | 读 Call trace；检查 `mutex_lock`/`kmalloc(GFP_KERNEL)` 是否在中断上下文 |
| 串口没反应 | 波特率不是 1500000、流控没关 | 见纪实文档第一章：`1500000-8-N-1`，流控 None |
| 板子编译不动 | 根分区只剩 3.7G | 全部改到 PC 交叉编译，产物 scp 过去 |
| `modpost: missing MODULE_LICENSE() in xxx.o` + 加载时 `module license 'unspecified' taints kernel` | 源码里**没写** `MODULE_LICENSE("GPL")`，或写了但**没保存**（VS Code 标签页有圆点）；旧 `.o` 缓存里没有 license 段 | `grep -n MODULE_LICENSE xxx.c` 确认磁盘内容 → `make clean && make` → `modinfo xxx.ko \| grep -i license` 必须输出 `license: GPL`（**实测踩过：编辑器里看着有、磁盘上没有**） |
| 改了代码但行为没变、`modinfo` 缺字段 | 编译其实没发生：文件未保存 / 时间戳未变 / 编的是别的目录 | 编译日志里**必须出现** `CC .../xxx.o`（只有 `CC xxx.mod.o` 就是没重编）；`make clean && make`；用 `md5sum` 对比云上与板上的 `.ko` |
| `rmmod: ERROR: Module xxx is not currently loaded` | 本来就没装 / 已卸载 / 板子重启过 | `lsmod \| grep xxx` 确认；`insmod` 用**文件路径**（带 `.ko`），`rmmod` 用**模块名**（不带 `.ko`） |
| `Disabling lock debugging due to kernel taint` | 之前加载过 license 缺失的模块，taint 标记**粘性**，本次开机不会消失 | 修好 license 后 `sudo reboot` 板子才彻底干净；不影响驱动功能 |
| `rmmod` 后几秒内核 oops / `BUG: scheduling while atomic` | 定时器没停就卸载，回调还在访问已释放内存 | `mychar_exit()` **第一行**必须是 `del_timer_sync(&my_timer)` |

---

### 7.2 设备树命令速查（dts / dtbo / fdtoverlay）

> 本章前面是“坑位”，这里补一份命令清单——设备树相关的命令散落在 2.2.6、2.2.9、2.2.12 各处，集中放一份便于随时翻。

#### 编译与反编译

| 命令 | 作用 |
|---|---|
| `cpp -nostdinc -I <kernel>/include -I <kernel>/arch/arm64/include -undef -D__DTS__ -x assembler-with-cpp -o x.pre.dts x.dts` | 预处理：展开 `#include` 与宏 |
| `dtc -@ -I dts -O dtb -o x.dtbo x.pre.dts` | 编译成 dtb / dtbo |
| `dtc -I dtb -O dts x.dtbo` | 反编译成文本（输出到 stdout） |
| `dtc -I dtb -O dts x.dtbo -o x.dts` | 反编译并写文件 |
| `dtc -I dtb -O dts x.dtb > /dev/null` | 只做语法校验，看有无 Warning/Error |

**overlay 的完整编译链**（两段式，`dtc` 没有预处理器）：

```bash
cpp -nostdinc -I ~/lubancat/kernel/include \
    -I ~/lubancat/kernel/arch/arm64/include \
    -undef -D__DTS__ -x assembler-with-cpp \
    -o /tmp/lab_key.pre.dts lab_key.dts
dtc -@ -I dts -O dtb -o lab_key.dtbo /tmp/lab_key.pre.dts
```

#### 合并（离线验证）

| 命令 | 作用 |
|---|---|
| `fdtoverlay -i base.dtb -o merged.dtb x.dtbo` | 把 dtbo 合并进 base |
| `fdtoverlay -i base.dtb -o merged.dtb a.dtbo b.dtbo` | 按顺序合并多个（语义同 uEnv 多行 `dtoverlay=`） |
| `fdtoverlay -i base.dtb -o /dev/null x.dtbo` | 只验证能否合并成功，不留产物 |

**成功时没有任何输出**；失败打印 `Failed to apply ... FDT_ERR_xxx`。

#### 查询（fdtget）

| 命令 | 作用 |
|---|---|
| `fdtget base.dtb /__symbols__ gpio1` | 查 label 是否在符号表（查不到 = 主 dtb 没 `-@`） |
| `fdtget base.dtb /lab-key compatible` | 读字符串属性 |
| `fdtget -t x base.dtb /lab-key key-gpios` | 按十六进制读数值属性 |
| `fdtget -l base.dtb /pinctrl` | **列出子节点名** |
| `fdtget -p base.dtb /lab-key` | **列出属性名** |
| `fdtget -t x base.dtb /gpio@fe740000 phandle` | 读节点 phandle 数值 |

> 数值属性不加 `-t x` 会被当字符串读，出现乱码——读 `reg`/`phandle`/`gpios` 一律加 `-t x`。

#### 板上查看

| 命令 | 作用 |
|---|---|
| `ls /proc/device-tree/` | 根节点下的子节点（目录=节点，文件=属性） |
| `ls /proc/device-tree/lab-key/` | 某节点的属性列表 |
| `cat /proc/device-tree/lab-key/compatible; echo` | 读字符串（**补 `echo`** 才有换行） |
| `hexdump -C /proc/device-tree/lab-key/key-gpios` | 读数值属性（大端；12 字节 = 3 个 cell） |
| `ls /proc/device-tree/pinctrl/ \| grep pcfg` | 看有哪些电气属性节点可用 |
| `sudo cat /sys/kernel/debug/gpio` | **谁占了哪个 GPIO**（括号里就是占用者） |

> 板上**没有** `dtc` / `fdtget`（野火镜像实测），要看详细内容得把 `.dtb` 拷到 PC 反编译。

#### 内核侧构建

| 命令 | 作用 |
|---|---|
| `make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- dtbs` | 编全部 dtb |
| `make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- rockchip/rk3568-lubancat-2n-v3.dtb` | 只编一个 |
| `make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- M=$PWD modules` | 编外部模块（不触发内核重编） |

#### 五个常用组合

**① 看 dtbo 里有什么**

```bash
dtc -I dtb -O dts lab_key.dtbo | head -40
```

重点看尾部有没有 `__fixups__`——有它才说明跨文件 label 被记录下来了。

**② 验证 overlay 能否合并**

```bash
fdtoverlay -i base.dtb -o /dev/null lab_key.dtbo && echo OK
```

**③ 看合并后的结果**

```bash
fdtoverlay -i base.dtb -o merged.dtb lab_key.dtbo
dtc -I dtb -O dts merged.dtb | grep -A8 'lab-key {'
```

**④ 对比“合并前 vs 合并后”**

```bash
dtc -I dtb -O dts base.dtb   > /tmp/base.dts
dtc -I dtb -O dts merged.dtb > /tmp/merged.dts
diff -u /tmp/base.dts /tmp/merged.dts
```

这个 diff 就是 overlay 实际改了什么，比在板上翻 `/proc/device-tree` 高效得多。

**⑤ 确认主 dtb 支持 label 引用**

```bash
fdtget base.dtb /__symbols__ gpio1
fdtget base.dtb /__symbols__ pinctrl
fdtget base.dtb /__symbols__ pcfg_pull_none
```

三条都有路径输出，`target = <&xxx>` 才可用。

#### 参数速查

| 参数 | 命令 | 含义 |
|---|---|---|
| `-I dts` / `-I dtb` | dtc | 输入格式 |
| `-O dtb` / `-O dts` | dtc | 输出格式 |
| `-@` | dtc | 产物里保留 `__symbols__`（供后续 overlay 引用） |
| `-o <file>` | dtc / fdtoverlay | 输出文件 |
| `-i <base>` | fdtoverlay | 基础 dtb |
| `-t x` | fdtget | 按十六进制读 |
| `-l` / `-p` | fdtget | 列子节点 / 列属性 |
| `-nostdinc` | cpp | 禁用系统头，避免误匹配宿主机同名头 |
| `-undef` | cpp | 不预定义编译器内置宏 |
| `-D__DTS__` | cpp | 内核 dts Makefile 的标准宏 |

#### 五个坑

| 坑 | 现象 | 原因 |
|---|---|---|
| 直接 `dtc` 编带 `#include` 的源文件 | `syntax error` | dtc 没有预处理器，必须先过 cpp |
| `dtc` 不带 `-@` | 后续 overlay 报 `node label not found` | 产物没有 `__symbols__` |
| `dtc` 不带 `-o` | 输出刷屏 | 默认写到 stdout |
| 拿 `/boot/rk-kernel.dtb` 当 base 做 `fdtoverlay` | 失败或结果异常 | 那是软链接；先 `scp` 实体 `dtb/rk3568-lubancat-2n-v3.dtb` |
| 用 `fdtput` 直接改板上 dtb | 可能不开机 | 破坏 FDT 结构；改 dtb 必须改 dts 重编 |

## 八、参考资料

**野火官方（与本书版本严格对应，优先看）**

- 《嵌入式 Linux 驱动开发实战指南——基于 LubanCat-RK 系列板卡》：<https://doc.embedfire.com/linux/rk356x/driver/zh/latest/index.html>
- 快速使用手册（含 40pin 引脚图、GPIO/I2C/SPI/PWM/ADC 各章）：<https://doc.embedfire.com/linux/rk356x/quick_start/zh/latest/index.html>
- 镜像构建与部署（内核编译、dtb、overlay、deb 包）：<https://doc.embedfire.com/linux/rk356x/build_and_deploy/zh/latest/building_image/building_kernel/building_kernel.html>
- 配置文件 & 设备树 & 设备树插件：<https://doc.embedfire.com/linux/rk356x/quick_start/zh/latest/quick_start/device_tree/device_tree.html>
- 配套例程源码：<https://github.com/LubanCat/lubancat_rk_code_storage>（镜像：<https://gitee.com/LubanCat/lubancat_rk_code_storage>）
- 内核源码：<https://github.com/LubanCat/kernel>（4.19 用 `stable-4.19-rk356x`，6.1 用 `lbc-develop-6.1`）

**书籍与课程**

- 宋宝华《Linux 设备驱动开发详解：基于最新的 Linux 4.0 内核》——中文体系最完整，与 4.19 基本对得上
- 《Linux Device Drivers, 3rd》（LDD3，免费 PDF）——经典但基于 2.6，读"思想"不读代码
- Bootlin 免费培训材料（`bootlin.com/docs/`）——内核与驱动专题最权威的公开课
- 内核文档：`kernel/Documentation/` 本机就有，`Documentation/devicetree/bindings/` 是 dts 属性的最终权威

**硬件参考**

- RK3568 TRM（技术参考手册）：查寄存器、时钟、pinctrl 复用表必用
- LubanCat-2N 原理图（野火资料包）：确认 40pin 每根脚接到哪个 GPIO/I2C/SPI
- 40pin 引脚对照图：<https://doc.embedfire.com/linux/rk356x/quick_start/zh/latest/quick_start/40pin/40pin.html>

---

## 九、与现有纪实文档的衔接

本大纲是"学"的部分，纪实文档是"做"的部分，建议这样合并维护：

1. 每个实验完成后，在纪实文档追加一节：`### 阶段X-Y 实验名`，内容为"接线 + dts 片段 + 命令 + 现象 + 坑"。
2. 纪实文档已记录的 `1500000` 串口参数、`eth0` DHCP、RNDIS 驱动替换、`x11vnc -forever`、sysfs 点灯、TF 卡备份，全部作为**驱动开发的环境前提**，无需重复记录。
3. 遇到新坑先加"坑位速查表"，再补详细过程——查表解决快，看过程学得深。

---

## 十、附录：三端文件传输

### 10.1 先把方向搞对（决定用哪种方法）

```
   Windows（写代码）  ──①上传/直连──▶  阿里云 Ubuntu（编译）
                                            │
                                            │ ②板子主动拉（唯一可行方向）
                                            ▼
                                    LubanCat-2N（验证）
```

板子在家庭/实验室 NAT 后面，没有公网 IP，**云主机无法主动推文件给板子**（除非架 frp 反向隧道）。所以"云 → 板"只有一个方向：**板子用 `scp` 去云上拉**。

### 10.2 Windows → 云：三种方式

| 方式 | 操作 | 适合 | 备注 |
|---|---|---|---|
| **VS Code Remote-SSH（推荐）** | 装 VS Code + 扩展 `Remote - SSH` → `F1` → `Remote-SSH: Connect to Host` → `user@云IP` → 打开 `/home/user/lubancat-driver` | 长期开发 | **代码本体就在云上**，保存即生效，内置终端直接 `make`，等于"在 Windows 上写、在云上编"，没有上传动作 |
| WinSCP / MobaXterm SFTP | 左侧本地、右侧云，拖拽 | 偶尔传几个文件 | 你已有 MobaXterm，连板子那套界面同样能连云 |
| 命令行 `scp`（Win10/11 自带） | `scp -r .\01_hello\ user@云IP:~/lubancat-driver/linux_driver/` | 脚本化、批量 | PowerShell 里直接用，反斜杠路径即可 |

推荐 `~/.ssh/config` 免登录（Windows 上放在 `C:\Users\<你>\.ssh\config`）：

```
Host cloud
    HostName 47.x.x.x
    User ubuntu
    IdentityFile ~/.ssh/id_ed25519
```

之后 `ssh cloud`、`scp xxx cloud:~/` 都免输密码。

### 10.3 云 → 板：板子主动拉

一次性配置（在**板子**上）：

```bash
ssh-keygen -t ed25519 -N '' -f ~/.ssh/id_ed25519      # 无密码密钥
ssh-copy-id -i ~/.ssh/id_ed25519.pub ubuntu@<云公网IP>  # 输一次密码，之后免密
```

云上放一个打包脚本 `~/deploy.sh`：

```bash
#!/bin/bash
set -e
cd ~/lubancat-driver
make -C kernel ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j2 dtbs
make -C linux_driver/01_hello ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- || true
tar -czf out.tgz kernel/arch/arm64/boot/dts/rockchip/overlay/*.dtbo linux_driver/*/*.ko 2>/dev/null || true
sha256sum out.tgz
```

板子上一条命令取回并校验：

```bash
scp ubuntu@<云公网IP>:~/lubancat-driver/out.tgz /tmp/ && \
  sha256sum /tmp/out.tgz && \
  tar -xzf /tmp/out.tgz -C /tmp && ls /tmp/linux_driver
```

### 10.4 三端各放什么

| 内容 | 放哪 | 是否进 Git |
|---|---|---|
| 驱动源码 `.c`、`Makefile`、`.dts`/overlay 源文件 | 云上工作目录（Windows 通过 VS Code 远程编辑） | ✅ |
| 内核源码 `kernel/` | 只放云上，绝不进你的仓库 | ❌（用 `.gitignore`） |
| 编译产物 `.ko`、`.dtbo`、`Image` | 云上 → 打包 → 板子 `/tmp` | ❌ |
| 上板验证记录、dmesg 片段 | 板子 `/tmp` → 拷回 Windows → 写进纪实文档 | ✅（文档，不是产物） |

### 10.5 三个必踩的坑

1. **CRLF**：Windows 上编辑的 `.sh`、`Makefile` 带 Windows 换行，拿到 Linux 上会报 `\r: command not found` / `missing separator`。VS Code 里设 `"files.eol": "\n"`，仓库加 `.gitattributes`：
   ```
   * text=auto eol=lf
   *.sh text eol=lf
   ```
   已经错了的用 `sed -i 's/\r$//' file.sh` 或 `dos2unix` 修。
2. **把 `.ko` 提交进 Git**：Linux 二进制会撑爆仓库，`.gitignore` 里加 `*.ko *.o *.mod *.mod.c *.dtbo out.tgz`。
3. **安全组与登录**：阿里云只需放行 22 端口；务必禁用 root 密码登录、改用密钥 + 普通用户 + `sudo`；`scp` 目标目录不存在会直接失败（先 `ssh cloud 'mkdir -p ~/lubancat-driver/linux_driver'`）。

### 10.6 云上代码 → Windows 仓库 → GitHub（实际在用的流程）

代码只在云上写（VS Code Remote-SSH），仓库在 Windows（`github.com/leelianglong/learning_lubancat_linux`），云主机到 GitHub 网络不稳，所以**推送统一在 Windows 做**。每次改完代码，三条命令：

```powershell
cd D:\AI\deepseek\lubancat
New-Item -ItemType Directory -Force -Path .\code | Out-Null
scp -r root@<云公网IP>:/root/usercode/lubancat-driver/my_drivers .\code\
git add code/ ; git commit -m "feat(driver): <改了什么>" ; git push
```

要点：

- **先建 `.\code` 再 scp**，否则 `scp` 会把 `code` 当成文件名；
- `scp -r` 会把 `.ko/.o` 一起拉下来，仓库根目录的 `.gitignore` 已挡住（`*.ko *.o *.a *.mod *.mod.c *.cmd *.dtbo .tmp_versions/ Module.symvers modules.order`），`kernel/` 也整目录忽略；
- 想确认只会提交源码：`git add -n code/`（演练，不落地）与 `git check-ignore -v <文件>`；
- 反向（Windows 改的上云）：`scp .\code\my_drivers\01_mychar\mychar.c root@<云IP>:/root/usercode/lubancat-driver/my_drivers/01_mychar/`；
- **同一文件不要两边同时改**，以云上为唯一编辑地；
- Windows 若报“未对文件进行数字签名”，用 `pwsh -NoProfile -ExecutionPolicy Bypass -File <脚本>` 绕过执行策略，或改用上面那条 `scp`（外部程序不受策略限制）。

---

## 十一、会话进展与待办

> 记录时间：2026-11-10 23:45（Asia/Shanghai），**2026-12-05 同步更新**。本节是活文档：完成一项就勾掉，新确认的事实补进 11.1，新决策补进 11.2。

### 11.1 实测输出存档（原始摘录，均可复现）

```text
$ uname -a
Linux lubancat 4.19.232 #23 SMP Mon Apr 27 06:05:07 UTC 2026 aarch64 GNU/Linux

$ cat /proc/device-tree/compatible
embedfire,lubancat-2n-v3rockchip,rk3568      # 两串之间是 NUL，cat 不显示，非笔误

$ ls -l /boot/rk-kernel.dtb
lrwxrwxrwx 1 root root 29 Feb 14  2019 /boot/rk-kernel.dtb -> dtb/rk3568-lubancat-2n-v3.dtb

$ ls -l /boot/uEnv/uEnv.txt
lrwxrwxrwx 1 root root 21 Feb 14  2019 /boot/uEnv/uEnv.txt -> uEnvLubanCat2N-V3.txt

$ df -h
/dev/mmcblk0p3  7.0G  3.1G  3.7G  46% /
/dev/mmcblk0p2  124M   43M   76M  37% /boot
/dev/mmcblk1p1   30G  1.2G   28G   4% /media/usb0    # TF 卡；df 中无 /mnt/tfcard，关系待确认

$ ls -lh /mnt/tfcard/system_backup.tar.gz
-rwxr-xr-x 1 root root 1.2G Nov 10 23:09 /mnt/tfcard/system_backup.tar.gz

$ aarch64-linux-gnu-gcc -v | tail -2
gcc version 8.3.0 (Debian 8.3.0-6)           # 板端本地编译器，不是交叉编译器

$ sudo ls /boot/dtb/overlay/
（无回显 —— 可能是空目录，也可能路径不存在，待用 ls -la 区分）
```

2026-11-15：`mychar` 上板实测的原始输出（`vermagic: 4.19.232 SMP mod_unload aarch64`、`major=236`、udev 自动建节点、写 15 字节读回一致、`rmmod` 干净退出）见**纪实文档第十章第 2 节**，此处不再重复。

### 11.2 决策记录（为什么这么定）

| # | 决策 | 理由 |
|---|---|---|
| 1 | 主线用 **4.19.232**（`stable-4.19-rk356x` + `lubancat2_defconfig`） | 教材、例程、镜像三者版本一致；6.1.99 留到阶段 4 做 API 差异练习 |
| 2 | 编译主机用 **阿里云 Ubuntu**，不用 WSL2/虚拟机 | 已有资源；编译不需要硬件；不占本地磁盘 |
| 3 | 编辑方式用 **VS Code Remote-SSH**，代码常驻云上 | 省掉"上传"环节；保存即编译，避免三端不同步 |
| 4 | 产物上板一律 **板子 `scp` 主动拉** | 板子在 NAT 后无公网 IP，云无法推入（除非 frp） |
| 5 | 阶段 3 实验对象换成 **SSD1306 / DHT / ESP-01S** | 你手上就这三件；正好覆盖 I2C、单总线、UART 三条通路 |
| 6 | 项目 A 重定义为 **WiFi 环境监测终端**（DHT 采集 → OLED 显示 → ESP-01S 上报） | 一件硬件不浪费，且串起全部子系统 |
| 7 | overlay 目录为空时，**云上 `make dtbs` 产出后 scp**，不改主 dts | 主 dts 改错会导致不开机；overlay 失败最多"没生效" |
| 8 | 内核编译放进 **Docker `ubuntu:20.04`**（gcc 9.4），不在宿主机直接编 | 宿主机交叉 gcc ≥12 会把 4.19 的合法链表写法报 `-Wdangling-pointer`，且内核"警告即错误"；gcc 9 无此分析，环境也可复现 |
| 9 | 容器用 **`-dit` 常驻 + `docker exec`**，不用 `-it --rm` | `-it` 一断线容器就退，`--rm` 还会连编译产物一起删 |
| 10 | 内核只编一次，日常只 `make`（模块）和 `make dtbs` | 外部模块 `obj-m` 不触发内核重编，改 dts 只需编 dtb |
| 11 | ~~overlay 调语法一律先用 configfs 加载~~ **（2026-12-05 废除）**：改为 **`fdtoverlay` 离线验证 → uEnv 上板** | 原方案在本板不可执行：4.19 的 `drivers/of/` 只有 `overlay.o`，没有 `configfs.c`（v4.20 才有）。`fdtoverlay` 在主机上合并 + `dtc` 反编译，同样不用重启就能看结果 |
| 12 | 文档与命令里的 overlay/dtb 一律写**全前缀**（`rk356x-lubancat-*`、`rk3568-lubancat-2n-*`） | 官方文档简写成 `lubancat-i2c3-m0-overlay`，`ls overlay/` 里根本找不到；已按仓库真实文件名核对过 |

### 11.3 待办清单（按优先级，未完成）

> 2026-12-05 同步：实验 2（`lab_hello` 上板）、实验 3（`i2c3` 改 `okay`）完成后重排。**下一条要动的是 2.3**。

**仍未完成**

- [ ] **备份校验（唯一有真实风险的项）**：`findmnt -T /mnt/tfcard` + `tar -tzf` 条目统计；要求 `media=0` 且 `boot>0`，否则重做备份
- [ ] **40pin 总线状态**：`ls /dev/i2c-* /dev/spidev* /dev/ttyS*` —— I2C3 已由实验 3 出现在 `/dev/i2c-3`，SPI3、UART 还没核过
- [ ] 板端 `sudo apt install linux-headers-4.19.232`，`ls /lib/modules/$(uname -r)/build/Makefile` 通过
- [ ] 板端 `dtc -I dtb -O dts /boot/dtb/rk3568-lubancat-2n-v3.dtb` 反编译**主 dtb** 存档：overlay 侧已确认 I2C3 变 `okay`，但主 dtb 的原始 `status` 值得留底（2.2.8）
- [x] **SSD1306 接线 + `i2cdetect -y 3` 扫到 `3c`**（2026-12-13）：40pin 针 1=3.3V、6=GND、5=SCL、3=SDA；扫描出 `3c`，`i2cset` 三条写入均返回 0；自写 `labssd` 驱动 `probe ok`、屏幕出条纹与噪点，`delete_device`+`rmmod` 后回 `3c` 且无 oops
- [x] **实验 8（2.5 中断）完成**（2026-12-12）：节点 `lab-key`（GPIO1_B0 / 40）+ `labkey.ko`（threaded irq + `IRQF_ONESHOT` + 20 ms 消抖 + 300 ms 锁定期 + 等稳定松开）；单次按键中断 +2、计数 +1；长按 3 秒中断 +27、计数 +1。**消抖迭代三代才稳定**（详见 2.5.9）
- [x] **实验 9（2.6 poll/异步通知）完成**（2026-12-12）：`/dev/labkey` 上线，阻塞读、`poll` 5 秒超时、`SIGIO`、`O_NONBLOCK → EAGAIN` 四条路径全通；踩坑：**极性写反**（ACTIVE_LOW 下 1 = 按下）导致 `poll` 永不触发、**通知时机**放在等松开之后导致事件延迟到拔线（详见 2.6.9）
- [ ] **实验 10（3.1 input 子系统）进行中**：开始日期 **2026-12-12**，`lab-key` 加 `linux,code`，驱动加 `input_dev`（`input_report_key` + `input_sync`），用 `evtest` 验证
- [x] ~~2.4 负向实验（四条）~~ **跳过**（2026-12-12 决定：软件链路已验证，负向实验留作复习）
- [ ] 实验 6：按 2.3.6 把 `labdrv` 升级成 `labdev`（misc 设备 + 两个 sysfs 属性 + 双节点多实例）

**已完成**（留档，便于回看时间线）

- [x] **overlay 目录定性**（2026-12-05，实验 2 间接证实）：`lab_hello.dtbo` 放进 `/boot/dtb/overlay/` 后 uEnv 引用即生效，说明目录存在且 U-Boot 可读
- [x] **uEnv 内容核对**（2026-12-05，实验 2/3）：两次改写 `uEnvLubanCat2N-V3.txt` 的 `dtoverlay=` 行并重启生效，路径规则（不带 `/boot`）已验证
- [x] 云主机：源码已 clone（`stable-4.19-rk356x` + 例程）；依赖与工具链改为在 Docker `ubuntu:20.04` 容器内安装（见第十二节）
- [x] **内核编译成功**（2026-11-15）：`Image` 25M、`Module.symvers` 698K、`kernelrelease=4.19.232`、`grep -c Error`=0
- [x] **`hello.ko` 在板上 `insmod` 成功**（2026-11-15，`dmesg` 输出 `Hello World Module Init`；阶段 0 毕业）
- [x] **字符设备 `/dev/mychar` 跑通**（2026-11-15）：`major=236`，udev 自动建节点，写 15 字节读出一致，`rmmod` 干净退出
- [x] **阶段 1.3 并发实验完成**（2026-11-22）：`race_demo` 四计数器对比，plain 712–778 波动、atomic/mutex/spin 恒 1000；去锁后 mutex 690–732，恢复后回 1000（三段闭环）
- [x] **WSL2 本地编译环境打通**（2026-12-05）：Ubuntu 20.04（gcc 9.4）+ `gcc-aarch64-linux-gnu`；`git archive` 取干净源码 241 MB；`modules_prepare` 后 `kernelrelease=4.19.232`；自编 `hello.ko` 上板 `insmod/rmmod` 正常。发行版已迁到 `D:\wsl\ubuntu-20.04`（vhdx 1.27 G）
- [x] **第一个 overlay 上板生效**（2026-12-05，实验 2）：`lab_hello.dtbo` 走 uEnv → 重启 → `/proc/device-tree/lab_hello` 可见，`greeting`/`magic-number` 读回一致。**configfs 路线证实不可用**（4.19 无 `drivers/of/configfs.c`），全流程改为 uEnv
- [x] **改 status 的 overlay**（2026-12-05，实验 3）：`i2c3` 从 `disabled` 改为 `okay`，重启后 `status` 读到 `okay`、`/dev/i2c-3` 出现，且与 `lab_hello` 两个 overlay 并存
- [x] **实验 4 通过**（2026-12-05，全程离线、未重启）：`lab_gpio.dtbo` 经 `cpp` + `dtc -@` 编出；`fdtoverlay` 合并**零报错**（`&gpio1`、`&pinctrl`、`&pcfg_pull_none` 三个 fixup 全部解析）；合并结果 `led-gpios = <0xfb 0x01 0x00>`（3 个 cell）、`pinctrl-0 = <0x322>` 与 `lab-gpio-pin` 的 `phandle = <0x322>` 一致、`rockchip,pins = <1 1 0 0x146>`
- [x] **实验 5 通过**（2026-12-05）：`labdrv.ko` 上板 `probe` 打印 `greeting = hello,dts` / `magic = 0x1234` / `probe ok, node = /lab_hello`，`rmmod` 打印 `removed`。**阶段 2.2 实验 0–5 全部走通**
- [x] **实验 6 通过**（2026-12-05，阶段 2.3 收尾）：`labdev` 一份驱动认领两个节点，`lab-dev0`/`lab-dev1` 都 probe 成功，两个 `/dev/labdevN` 与两个 `/sys/devices/platform/lab-devN/` 齐备，`magic` 分别 `0x1234`/`0x5678`（数据隔离）。**实测发现 `/dev` 编号与节点名错位**（`ida` 按 probe 顺序分配，`lab-dev1` 先 probe 拿到 id=0），已在 2.3.6 记录成因与 `of_alias_get_id`/`reg` 两种稳定化写法
- [x] **实验 7（`labled`）软件链路通过**（2026-12-12，阶段 2.4）：`lab_gpio` 节点上板（`led-gpios = <0xfb 0x01 0x00>`、`pinctrl-0 = <0x322>`、`rockchip,pins = <1 1 0 ...>`）；`labled.ko` probe 打印 `gpio=33 value=0`；`echo 1/0` 后 `debug/gpio` 从 `out lo` → `out hi` → `out lo`，**电平双向翻转**。物理侧未验证（针上无负载，写 1 不会亮）。另实测本板 **没有** `/sys/kernel/debug/pinctrl/`，`pinmux-pins` 不可用

### 11.4 进展日志

| 日期 | 进展 |
|---|---|
| 2026-11-10 | 确认板卡为 2N-V3；梳理事实与决策；写出本文档第一版 |
| 2026-11-15 白天 | 云主机建 `/root/usercode/lubancat-driver`，clone 内核与例程；宿主机编译因 `python` 缺失和 `-Wdangling-pointer` 失败，改用 Docker `ubuntu:20.04`（gcc 9.4）方案 |
| 2026-11-15 夜间 | 链接 `vmlinux` 连续两次 OOM（根因：`vm.swappiness=0` + `ld` 要 1.18G 峰值）；设 `swappiness=100` + `KBUILD_LDFLAGS="--no-keep-memory --reduce-memory-overheads"` 后编过：`Image` 25M、`Module.symvers` 698K、`kernelrelease` 4.19.232、`Error`=0 |
| 2026-11-15 深夜 | **阶段 0 毕业**：云上编出 `helloworld.ko`，板端 `sudo insmod` 打印 `Hello World Module Init`，`taints kernel` 属预期 |
| 2026-11-15 夜 | **阶段 1.2 完成**：`/dev/mychar` 字符设备跑通（`major=236`、udev 自动建节点、写读一致、`rmmod` 无 oops）；踩坑：源码未保存导致 `.ko` 缺 `MODULE_LICENSE` |
| 2026-11-22 下午 | **阶段 1.3 完成**：`02_race` 四计数器实验。有锁时 atomic/mutex/spin 恒 1000、plain 712–778；注释 mutex 后其掉到 690–732（与 plain 同分布）；恢复后回到 1000。踩坑：设备名 `race_dev` 与模块名 `race_demo` 混淆、`pr_info` 写死名字、重编后 `/dev` 节点权限重置需 sudo、忘加 sudo 导致 EACCES |
| 2026-11-26 | **阶段 1.4 完成**：`sys_led` 定时器驱动（`tick`/`period` 两个回读属性 + ioctl 设周期 + `ledctl` 用户态）。200 ms 三秒 **+15 精确**、1000 ms 十秒 +10；漏 `del_timer_sync` 的实验导致 **panic**（SSH 断、只能断电），确认崩溃类实验必须接串口。踩坑：局部变量遮蔽全局、`ioctl` 只读未写 `period_ms`、旧 `.ko` 复跑（靠 `ready v2` 标记证伪）。同时**补写阶段 2.2 设备树全章**、`race_test.sh` 逐行注解，并核实 overlay 真实文件名为 `rk356x-` 前缀 |
| 2026-12-05 | **WSL2 本地链路打通**：装 Ubuntu 20.04（gcc 9.4）→ 发行版迁 `D:\wsl\ubuntu-20.04`（vhdx 1.27 G）→ 云上 `git archive` 出 241 MB 干净源码 → `lubancat2_defconfig` + `modules_prepare` → `kernelrelease=4.19.232` → 自编 `hello.ko` 上板 `insmod/rmmod` 正常。踩坑：`wsl --install` 的用户名/密码提示要人工输入（**密码不回显**）、首次启动继承 Windows 的 `/mnt/c/...` 当前目录、`wsl` 是 Windows 命令不能在 Linux 里跑 |
| 2026-12-05 | 同步补写纪实文档**第十五章**（WSL 从零到第一个 `.ko`：两个脚本、7 个 WSL 坑、17 条报错对照）与**第 10 节**（VS Code Remote-WSL 看内核代码） |
| 2026-12-05 | **大纲全篇审计与纠错**：清掉 6 处 configfs 残留（安全边界、实验 5 验收、失败对照表、2.2.13 验收、决策 11、11.5 入口）；补 U-Boot 侧 `fdt apply` 机制与多 overlay 顺序语义、`fdtoverlay` 离线验证、实验 5 的 Makefile/上板/三种负向实验、`i2c-tools` 装法、多 overlay 收尾；旧 IP `192.168.1.18` 改 `192.168.1.8` |
| 2026-12-05 | **大纲进度同步 + 2.3 展开**：11.3 按实验 2/3 结果重排，11.5 三个入口改为 2.3 → 40pin 接线 → 备份校验，11.6 更正云主机内存为 2 GiB；2.3 由 5 条要点扩为完整章节（`labdev` 完整代码、`devm` 错误路径、sysfs 规约、双节点多实例、三条负向实验、验收清单） |
| 2026-12-12 | **阶段 2.4 打通**：`lab_gpio` overlay 上板（离线 `fdtoverlay` 先验过，phandle `0xfb`/`0x322` 全部解析）；`labled.ko` 用 `devm_gpiod_get("led")` 拿到 gpio33，`echo 1/0` 使 `debug/gpio` 在 `out lo`/`out hi` 间翻转。踩坑：① 写 1 灯不亮——针上没负载，板载闪烁灯属 LED 子系统；② `/sys/kernel/debug/pinctrl/` 在本板不存在，`pinmux-pins` 不可用，改用 `debug/gpio` + 万用表 |
| 2026-12-12 | **阶段 2.5 打通（中断）**：`lab-key` 节点（GPIO1_B0/40，原 GPIO3_C2 被 `disable` 占用）+ `labkey.ko`（threaded irq，上半部 NULL、`IRQF_ONESHOT`）。消抖迭代三代：20 ms 版一次触碰计 2 次（两沿相隔 53 ms）→ 50 ms + 200 ms 锁定期仍把 5 次点成 8 次（杜邦线回弹 0.38–0.87 s）→ **20 ms + 300 ms 锁定期 + 等稳定松开**后单次 +1、长按 3 秒 +1。经验：`ONESHOT` 只管线程内重入，回弹造成的二次触碰必须靠“稳定松开”归并 |
| 2026-12-12 | **阶段 2.6 打通（poll/异步通知）**：`labkey` 加 misc 设备 `/dev/labkey` + 等待队列 + `event_seq/read_seq` + `fasync`。阻塞读、`poll`、`SIGIO`、`O_NONBLOCK→EAGAIN` 全部验证。踩两个坑：① **极性反了**——`gpiod_get_value()` 返回逻辑值，ACTIVE_LOW 下 1 = 按下，写成 0 = 按下导致 `poll` 永不触发（`cat` 却能"偶尔工作"，因为抖动会采到反向电平）；② **通知放在等松开之后**，事件要等拔线才发布，改为"计数后立刻通知" |
| 2026-12-05 晚 | **阶段 2.2 收官**：实验 4 `lab_gpio` 用 `fdtoverlay` 离线合并一次通过（三个 fixup 全解析，`led-gpios` 3 cell、`pinctrl-0` 与 `lab-gpio-pin` phandle 互指），**没有为此重启一次**；实验 5 `labdrv` 上板 `probe` 打印 `greeting`/`magic`/`probe ok, node = /lab_hello`，`rmmod` 干净。踩坑：`lab_gpio.dts` 未创建时 `cpp` 报"文件不存在 + `-x` 无效"两条互相牵连的信息；`$K` 变量在新终端里为空导致 `-I` 指错 |
| 2026-12-05 深夜 | **阶段 2.3 实验 6 完成**：`labdev`（misc 设备 + 两个 sysfs 属性 + `devm_*` + `ida`）一次编译通过，`lab-dev0`/`lab-dev1` 双节点同时 probe，`/dev/labdevN` 与 `/sys/devices/platform/lab-devN/` 都在，两个 `magic` 各是 `0x1234`/`0x5678`。**发现并记录 `/dev` 编号与节点名错位**：`ida_simple_get` 分配的是 probe 顺序，与 dts 书写顺序无关（本次 `lab-dev1` 先 probe → `id=0`），已写进 2.3.6 并给出用 `of_alias_get_id()` 或 `reg` 稳定的做法。操作坑：`/tmp` 是 tmpfs，**先 scp 再重启就白推**——正确顺序是"重启验节点 → 再 scp .ko → insmod" |

| 2026-12-13 | **3.1 附录验证（ 8_inkey 虚拟按键）**：input_allocate_device + input_set_capability(EV_KEY, KEY_A/KEY_ENTER) + input_report_key + input_sync，加载后 input3/event3 自动出现；evtest 显示 us 0x6（BUS_VIRTUAL）与能力表恰好 4 项，触发得到 KEY_A 的 1/0 各跟一条 SYN_REPORT，同一对时间戳相同（同一次 sysfs 写入），mmod 后节点消失、无 oops。走这条路是因为它**不需要 dts、不需要重启**，可先把框架验证干净；真实按键仍走 3.1.4–3.1.6 |

| 2026-12-13 | **3.1.12 四个观察实验做完**：① 去 `input_sync` → 有计数无事件；② 去 `input_set_capability` → `B: EV=1`、`B: KEY=` 整行消失、`capabilities/key` 为空；③ 去 `input_unregister_device` → `rmmod` 后设备残留、实例叠加到 3 个，**读 `/proc/bus/input/devices` 直接 Oops 96000007（`Process cat`）**，因 `name`/`phys` 指向已释放的模块 `.rodata`，只能 `reboot` 清；④ 上报改 `KEY_ENTER` → `code 28`。附带实测：`input5 ↔ event3`（两套 ida 独立）、`H: Handlers=kbd event3 dmcfreq`（取号必须按 token 匹配，`eventN` 不紧跟 `=`）、`B: KEY=50000000` = KEY_ENTER+KEY_A |

| 2026-12-13 | **阶段 3.2 打通（I2C + SSD1306）**：I2C3 经 lab_i2c3.dtbo 使能（status=okay、/dev/i2c-3）；官方引脚表 SCL=针5、SDA=针3，内核侧 i2c3m0_xfer=GPIO1_A1/A0；i2cdetect -y 3 扫到 3c，i2cset 三条控制字写入返回 0。**更正旧说法**：4.19 的 drivers/auxdisplay/ 无 ssd1306.c，本板 CONFIG_FB_SSD1307 is not set，内核无可用 OLED 驱动。自写  9_labssd（i2c_driver + id_table + miscdevice + 初始化序列 + 水平寻址整屏刷新），用 **
ew_device 免重启实例化**跑通：probe ok、/dev/labssd(10,54)、dd 1024 字节后屏幕变噪点；驱动绑定时 i2cdetect 显示 **UU**，delete_device 后回 3c |

| 2026-12-13 | **3.2.8 四个观察实验完成**：① 去电荷泵 → `probe ok` 但全黑（通信成功≠功能成功）；② 页模式 → 只有顶部 8 行更新，且发现 GDDRAM 不掉电不清，旧噪点会误判；③ 用 `0x78` 8 位地址实例化 → `-ENXIO`，日志 `want 26`=1 控制字节+25 命令；④ **匹配规则更正**——删 `id_table` 仍能 probe，因为 `i2c_of_match_device_sysfs()` 会拿 `compatible` 逗号后半段兜底；改为两步对照（`compatible=lubancat,labssd-x`+有 id_table → probe ok；再删 id_table → 不 probe）。踩坑：`git restore` 冲掉改动后 `make` 只跑 MODPOST/LD、md5 不变，白测一轮 |

| 2026-12-16 | **阶段 3.3 打通（SPI 回环）**：启用 `rk356x-lubancat-spi3-m1-overlay` → `/dev/spidev3.0`、`spi_master/spi3`、`status=okay`；40pin 针 19(MOSI)↔21(MISO) 回环；`code/my_drivers/10_spi/spi_loop.c` 78 例（13 长度 × 6 图案）+ 6 档速度（0.5–24 MHz）+ 4 种模式全过（pass=88 fail=0）。要点：SPI 无 ACK 故没有“扫描”；回环 4 模式全过是因为自发自收自洽，真从设备必须按手册选模式；24 MHz 在杜邦线上也过，但回环比真实器件宽容 |

| 2026-12-16 | **阶段 3.7 打通（DHT11）**：40pin 针 7 = GPIO3_B0（全局 104）；`lab_dht11.dtbo` + `labdht11.ko`（platform + gpiod + IIO）。实测 `probe ok`、`iio:device1` name=`lab-dht11`、`in_temp_input=19000`（19.000°C）、`in_humidityrelative_input=61000`（61.000%RH），`raw: 3d 00 13 00 50` 校验成立。踩坑：① 无 `CONFIG_DHT11`，只能自写；② `.driver_module` 在 4.19 的 `iio_info` 里不存在；③ 换算连错两次——先按 DHT22 的 16 位格式算出 51220/156160，后又在外面多乘 100 算出 1900000/6200000，最终 `buf[0]*1000 + buf[1]*100`；④ `rmmod` 没加 sudo 报 EPERM；⑤ `remove()` 没打日志时 dmesg 看不到 removed；⑥ `dev_info("raw")` 会把 dmesg 混进 `cat` 的 stdout |

| 2026-12-17 | **阶段 3.8 用户态段打通（UART3_M1 + ESP-01S）**：uEnv 追加 `rk356x-lubancat-uart3-m1-overlay.dtbo` → `/dev/ttyS3`（4,67）、`status=okay`、dmesg `ttyS3 at MMIO 0xfe670000 (irq=75, base_baud=1500000) is a 16550A`；8↔10 回环收到 `loop-uart3`。ESP-01S 改用独立 3.3V + 共地：AT 1.7.4.0 / SDK 3.0.5-dev；STAIP 192.168.1.15、STAMAC 8c:aa:b5:cf:30:08；PC 192.168.1.10:8080 收到 `RECV: hello from esp01s`（client: 192.168.1.15:14846）。踩坑：① 板载 3.3V 给 ESP 供电 → SSH 断、全 NO-CARRIER，改独立 3.3V 恢复（纪实第十八章）；② `hexdump -C` 不足 16 字节不输出，误以为 AT 慢，改 `cat -v`；③ `uart3-m0` 与 I2C3 冲突，必须 m1；④ `CONFIG_SERIAL_DEV_BUS` 未编入内核，serdev 段未做 |

| 2026-12-19 | **阶段 3.8 内核 serdev 段打通（UART3 + ESP-01S + labesp）**：重编内核开 `SERIAL_DEV_BUS=y`、`SERIAL_DEV_CTRL_TTYPORT=y`，`LOCALVERSION=-labserdev` → `4.19.232-labserdev`；新 `Image-4.19.232-labserdev`（25M）、新模块 `/lib/modules/4.19.232-labserdev`（221M）、新 initrd（6.8M）。坑：无后缀 `/boot/initrd` 优先于 `initrd-${uname_r}`，改成带版本名软链并删 `/boot/initrd`，只改 uEnv `uname_r` 即可切换与回滚；`olddefconfig` 后 `auto.conf` 未刷新 → `kernelrelease` 还是旧值，须 `make prepare`；`update-initramfs` 会自动改 `/boot/initrd` 且报 fsck 警告（无害）。`lab_esp.dtbo` 只给 `&uart3` 加子节点 `compatible="lubancat,labesp"` → `/dev/ttyS3` 消失，`/sys/bus/serial/devices/serial0-0` 出现；`labesp.ko`（`serdev_device_driver` + misc `/dev/labesp` + kfifo `receive_buf` + `serdev_device_write`）probe ok baud=115200、AT→OK、AT+GMR→AT 1.7.4.0 / SDK 3.0.5-dev；`rmmod`→removed、重 `insmod` 可再 probe。注意：ttyport 默认 CRTSCTS 必须 `serdev_device_set_flow_control(serdev, false)`；不设 `.write_wakeup` 则 `serdev_device_write` 返回 `-EINVAL`；dmesg `failed to request DMA, use interrupt mode` 是正常回退 |

| 2026-12-19 下午 | **阶段 5 综合项目 MVP 全部打通**：DHT11→4 行 OLED→ESP-01S→TCP JSON→PC，`envmon --once` 退出码 0（19.8°C/57.0%RH）、循环 seq 1→11 连续、PC 停止 15–20 秒后程序不退出且恢复后 seq=4 继续到 15、`reboot` 后 systemd 自启并自动重载 labdht11/labssd/labesp，12:36:22 起已连续 seq 26。坑：`CC ?=` 不覆盖 make 内置 CC=cc → 编出 x86-64，板上报 `ELF: not found` 乱码，改 `CC = aarch64-linux-gnu-gcc`；`labssd` 首次 new_device `-6 ENXIO`，delete_device → i2cdetect 见 3c → new_device 即 ok；`labssd .llseek=no_llseek` 必须每帧 open→write(1024)→close，不能 lseek 复位；实际节拍 6–7 s（发送完再 sleep 5）。代码 `code/envmon/`、`tools/envmon_recv.ps1`；24h 烤机进行中，`.deb` 待做 |

### 11.5 下次继续的三个入口

1. **进 2.3 platform 驱动**：在实验 5 的 `labdrv` 骨架上继续做"真能用的驱动"——`probe` 里 `misc_register` 出 `/dev/labdev0`、`devm_device_add_group` 暴露 `greeting`/`magic`，再用双节点 overlay 验证多实例（代码与三步走见 2.3.3–2.3.6）；
2. **40pin 接线核对**：按 V3 丝印确认 I2C3/SPI3 的排针位置，接上 SSD1306 后 `i2cdetect -y 3` 扫到 `3c`（阶段 3 的 3.2 节要用）；
3. **备份校验（唯一有真实风险的项）**：`findmnt -T /mnt/tfcard` + `tar -tzf` 条目统计，`media=0` 且 `boot>0` 才算合格，否则重做备份。

### 11.6 尚缺的信息

- 云主机：Ubuntu **24.04.4 LTS**、2 vCPU / **2 GiB** / 40 GB 系统盘、root 登录，公网 IP `8.148.180.123`（板子主动来拉产物）。**2 GiB 是硬瓶颈**：宿主机直接全量编译必 OOM，只能走 Docker + swap（第十二节）；日常编译建议放本机 WSL。
- 本机：Intel Core Ultra 5 125H（18 逻辑核）/ 16 GB 内存 / WSL2 Ubuntu 20.04（发行版在 `D:\wsl\ubuntu-20.04`），已能独立编 `.ko` 并上板（纪实文档第十五章）。
- 40pin 接线：总线侧已定（I2C5 主 dts 已 `okay`、I2C3 需 overlay、SPI3 走 `-m1`），但具体排针编号要按 V3 丝印图核一遍；
- TF 卡上 `/mnt/tfcard` 与 `/media/usb0` 是否为同一挂载点。

---

## 十二、内核编译环境从零重建（照着做即可）

> 目的：假设半年后完全忘了当初怎么编，只看本节也能把 4.19.232 内核编出来。
> 实际环境：阿里云 ECS，Ubuntu，root 登录，2 vCPU / 1.6 GiB 内存 / 40G 系统盘（剩 16G）。
> 宿主机 Ubuntu 版本未记录，但从 `-Wdangling-pointer` 可判定其默认交叉 gcc ≥ 12。

### 12.1 最短路径（复制粘贴即可，约 8 条）

```bash
# ① 6G swap + 调高 swappiness —— 1.6G 内存编内核的必需项，缺一不可
fallocate -l 6G /swapfile && chmod 600 /swapfile && mkswap /swapfile && swapon /swapfile
grep -q '/swapfile' /etc/fstab || echo '/swapfile none swap sw 0 0' >> /etc/fstab
printf 'vm.swappiness=100\n' > /etc/sysctl.d/zzz-swap.conf && sysctl -w vm.swappiness=100
free -h | grep -i swap; cat /proc/sys/vm/swappiness    # 期望 6.0Gi 与 100

# ② Docker
apt update && apt install -y docker.io && docker --version

# ③ 工程目录与源码（已存在可跳过）
mkdir -p /root/usercode/lubancat-driver && cd /root/usercode/lubancat-driver
git clone -b stable-4.19-rk356x --depth 1 https://github.com/LubanCat/kernel.git
git clone --depth 1 https://gitee.com/LubanCat/lubancat_rk_code_storage.git
mv lubancat_rk_code_storage/linux_driver . && rm -rf lubancat_rk_code_storage
ls    # 期望：kernel  linux_driver

# ④ 起常驻容器（gcc 9.4，绕开宿主机新 gcc 的误报）
docker run -dit --name kbuild -v /root/usercode:/work -w /work ubuntu:20.04 bash
docker ps | grep kbuild

# ⑤ 容器内装依赖（先换阿里云 apt 源）
docker exec -it kbuild bash -c "sed -i 's@//.*archive.ubuntu.com@//mirrors.aliyun.com@g; s@//security.ubuntu.com@//mirrors.aliyun.com@g' /etc/apt/sources.list && apt update && apt install -y build-essential git bc bison flex libssl-dev libelf-dev libncurses-dev device-tree-compiler u-boot-tools rsync cpio kmod gcc-aarch64-linux-gnu python3 python-is-python3"

# ⑥ 确认工具链是 9.4.0（关键，见 12.6）
docker exec -it kbuild bash -c 'aarch64-linux-gnu-gcc -v | tail -1'

# ⑦ 清残留 + 生成配置（顺序不能反）
docker exec -it kbuild bash -c 'cd /work/lubancat-driver/kernel && make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- mrproper && make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- lubancat2_defconfig'

# ⑧ 编译（-j1 最稳；链接 vmlinux 是独立内存峰值，见 12.6）
docker exec -d kbuild bash -lc 'cd /work/lubancat-driver/kernel && make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j1 KBUILD_LDFLAGS="--no-keep-memory --reduce-memory-overheads" > build.log 2>&1'

# 看进度（-d 已与终端解耦，断线不影响）
docker exec kbuild tail -3 /work/lubancat-driver/kernel/build.log
docker exec kbuild free -h

# ⑨ 验证
docker exec -it kbuild bash -c 'cd /work/lubancat-driver/kernel && ls -lh arch/arm64/boot/Image Module.symvers arch/arm64/boot/dts/rockchip/rk3568-lubancat-2n-v3.dtb && make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- kernelrelease && grep -c Error build.log'

# ⑩ 备份命脉文件
cd /root/usercode/lubancat-driver/kernel
cp .config .config.bak && cp Module.symvers Module.symvers.bak
```

生成的东西直接在宿主机 `/root/usercode/lubancat-driver/kernel/` 下（容器是挂载，不用拷贝）。

### 12.2 为什么这么选（决策背景）

| 选择 | 备选方案 | 为什么落到现在这个方案 |
|---|---|---|
| 用 **Docker `ubuntu:20.04`** 编 | ① 宿主机直接编 ② 野火 gcc-6.3.1 工具链 | ① 宿主机交叉 gcc ≥12 会报 `-Wdangling-pointer=`（4.19 里把局部变量地址挂链表的写法是合法的），内核又"警告即错误"，直接编不过；② 野火工具链最配套但要走 GitHub，这台机器网络不稳。容器里 gcc 9.4 没有该分析，一次成功 |
| 容器 **`-dit` 常驻** | `docker run -it --rm` | `-it` 一断 SSH 容器就退出，`--rm` 还会把已编译的产物一起删掉，白跑一小时 |
| **`-j2`** | `-j4` / `-j1` | 只有 2 vCPU；内存 1.6G 靠 swap 顶，`-j4` 更容易 OOM |
| **6G swap** | 4G / 不开 swap | 链接 `vmlinux` 时峰值 2–4G，没有 swap 必被 OOM kill |
| 源码 **`--depth 1`** | 完整 clone | 省 1G 多空间；代价是 `kernelrelease` 可能带 `+`，见 12.5 |

### 12.3 目录结构与各目录职责

```
/root/usercode/lubancat-driver/
├── kernel/            # 内核源码 + 构建树（.config / Module.symvers / Image / dtb 都在这里）
│   ├── .config                 # 编模块的配置依据（必须与板端一致）
│   ├── Module.symvers          # 外部模块链接用的符号表
│   ├── arch/arm64/boot/Image   # 内核镜像（本项目不烧写，只为产生产物）
│   └── arch/arm64/boot/dts/rockchip/rk3568-lubancat-2n-v3.dtb
└── linux_driver/      # 野火驱动教程例程（01_helloworld 等）
    └── 01_helloworld/          # Makefile 里 KERNEL_DIR=../../kernel/
```

`linux_driver` 必须与 `kernel` 同级，否则例程 Makefile 找不到内核。

### 12.4 依赖清单（每个包为什么装）

| 包 | 作用 |
|---|---|
| `build-essential` | gcc / make / libc 头文件（编 host 工具用） |
| `gcc-aarch64-linux-gnu` | **交叉编译器**，产出 aarch64 目标文件（容器内是 9.4.0） |
| `bc` | 内核算时间常量（`kernel/time`） |
| `bison flex` | 生成 kconfig 解析器、dtc 词法分析 |
| `libssl-dev` | 内核模块签名 / 部分加密代码 |
| `libelf-dev` | `objtool` 与部分 ELF 处理 |
| `libncurses-dev` | `make menuconfig` 界面 |
| `device-tree-compiler` | 单独编 dts/dtsi 时用（`dtc`） |
| `u-boot-tools` | `mkimage`，改 `boot.scr` 时用 |
| `rsync` / `cpio` / `kmod` | 打包 initramfs、装模块 |
| `python3` + `python-is-python3` | 内核脚本调用 `python`（Ubuntu 22.04+ 默认没有这个别名） |

### 12.5 编完必须通过的验证

| 检查 | 命令 | 期望 |
|---|---|---|
| 镜像生成 | `ls -lh arch/arm64/boot/Image` | 有文件（实测 25MB，带 DEBUG_INFO） |
| 符号表生成 | `ls -lh Module.symvers` | 有文件 |
| 设备树生成 | `ls arch/arm64/boot/dts/rockchip/rk3568-lubancat-2n-v3.dtb` | 存在 |
| **版本号一致** | `make ... kernelrelease` | **必须正好是 `4.19.232`** |
| 关键配置 | `grep -E '^CONFIG_(SMP\|PREEMPT\|MODVERSIONS\|MODULE_UNLOAD)' .config` | 记下来，与板端对比 |
| 无错误 | `grep -c "Error" build.log` | `0`（warning 可忽略） |

**版本号不对怎么办**：若 `kernelrelease` 输出成 `4.19.232+` 或 `4.19.232-dirty`，说明 `--depth 1` + 树不干净触发了 scm 版本号，模块的 vermagic 会不一致，板上 `insmod` 报 `invalid module format`。处理：

```bash
grep CONFIG_LOCALVERSION .config                 # 应为 ""（空）
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- LOCALVERSION= kernelrelease
```

### 12.6 本次真实踩过的坑（都已解决）

| 现象 | 原因 | 解决 |
|---|---|---|
| `/usr/bin/env: 'python': No such file or directory` + `init/Kconfig:17: syntax error` | Ubuntu 22.04+ 只有 `python3`，没有 `python` 别名；Kconfig 里 `$(shell python ...)` 取到空串 | `apt install python-is-python3`（容器里已包含在 12.1 第 ⑤ 步） |
| `error, forbidden warning:list.h:63` / `warning: ... [-Wdangling-pointer=]` | gcc ≥12 的新分析把 4.19 的合法写法误报，内核把警告当错误 | 换 gcc 9（容器方案）；应急可 `KCFLAGS="-w"` 或 `-Wno-dangling-pointer` |
| 容器跑一半消失，产物也没了 | 用了 `docker run -it --rm`，SSH 断开触发退出 + 自动删除 | 改 `-dit` 常驻，`docker exec` 进入 |
| 编译"看起来成功"但实际有错 | `make ... \| tee build.log` 的退出码是 `tee` 的，永远是 0 | 用 `grep -c Error build.log` 判断，或先 `set -o pipefail` |
| `scripts/link-vmlinux.sh: line 101: ... Killed` + `make: *** [Makefile:1174: vmlinux] Error 137` | 链接 `vmlinux` 时 `ld` 要 **1.18G 匿名内存**，1.6G 机器扛不住；`137 = 128+9`，即 SIGKILL（OOM killer） | 加 `KBUILD_LDFLAGS="--no-keep-memory --reduce-memory-overheads"` 重跑（只重做链接，1–3 分钟）；仍不行则在容器里 `apt install -y lld` 并 `make ... LD=ld.lld`（内存约减半） |
| `Swap` 显示 6G 空闲，进程却被 OOM 杀 | 阿里云镜像默认 **`vm.swappiness=0`**，内核几乎不换出匿名页，swap 形同虚设 | `sysctl -w vm.swappiness=100` 并写入 `/etc/sysctl.d/zzz-swap.conf`；改完重跑，`free -h` 的 `Swap used` 才会涨起来（实测涨到 130Mi 就过了） |

### 12.7 日常迭代：不需要重编内核

| 要改什么 | 命令 | 耗时 |
|---|---|---|
| 驱动 `.c`（外部模块） | `cd linux_driver/01_helloworld && make` | 2–10 秒 |
| dts / dtsi / overlay | `docker exec -it kbuild bash -lc 'cd /work/lubancat-driver/kernel && make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- dtbs'` | 10–40 秒 |
| `.config`（menuconfig） | 重跑 `make ... -j2`（增量） | 1–10 分钟 |
| 内核源码/头文件 | 重跑 `make ... -j2`（增量） | 视改动 |
| 更新内核分支 | 重跑全量 | 35–60 分钟 |

容器复用（不用重建）：

```bash
docker start kbuild
docker exec -it kbuild bash
docker stop kbuild        # 用完可停，数据都在挂载目录里
```

⚠️ **成功后不要再 `mrproper`**：它会删掉 `.config` 和 `Module.symvers`，等于把整棵树废掉。另外 `--depth 1` 的树里也别指望 `git log` 能查到历史，需要时 `git fetch --unshallow`。

### 12.8 空间不够时的回收顺序

```bash
# 1) 只删编译产物，保留 .config
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- clean

# 2) 彻底清（连 .config / Module.symvers 一起删，之后要重新 defconfig）
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- mrproper

# 3) 回到刚 clone 的状态（不依赖 make，最快）
git clean -dxf

# 4) 容器侧
docker system df
docker rm -f kbuild && docker image prune -f
```

一般 `clean` 能回收 2–3G；`--depth 1` 的干净源码约 1.2–1.5G。

### 12.9 与板端的兼容性（决定 `.ko` 能不能 insmod）

云上产物要能加载到板子上，必须满足：

1. `kernelrelease` == 板端 `uname -r`（`4.19.232`）；
2. `.config` 中影响 vermagic 的项一致：`CONFIG_SMP`、`CONFIG_PREEMPT`、`CONFIG_MODVERSIONS`、`CONFIG_MODULE_UNLOAD`；
3. 如果用 `CONFIG_MODVERSIONS=y`，还需要 `Module.symvers` 与板端内核同源。

核对方法（板上取配置）：

```bash
# 板子上
ls /boot/config-*                                   # 通常有 config-4.19.232
scp cat@192.168.1.8:/boot/config-4.19.232 /root/   # 在云上执行

# 云上
diff <(sort /root/config-4.19.232) <(sort /root/usercode/lubancat-driver/kernel/.config) | head -30
```

如果差异落在上面那四个 `CONFIG_*` 上：

```bash
cp /root/config-4.19.232 /root/usercode/lubancat-driver/kernel/.config
cd /root/usercode/lubancat-driver/kernel
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- olddefconfig
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j2
```

### 12.10 一页速查（打印贴在屏幕边）

```bash
# 开机后恢复环境
docker start kbuild || docker run -dit --name kbuild -v /root/usercode:/work -w /work ubuntu:20.04 bash

# 编模块
cd /root/usercode/lubancat-driver/linux_driver/01_helloworld && make
modinfo helloworld.ko | grep vermagic

# 编设备树
docker exec -it kbuild bash -lc 'cd /work/lubancat-driver/kernel && make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- dtbs'

# 看编译进度 / 内存
docker exec -it kbuild tail -3 /work/lubancat-driver/kernel/build.log
docker exec -it kbuild free -h

# 触发重编内核（只有改配置/改内核源码/更新分支时才需要）
docker exec -it kbuild bash -lc 'cd /work/lubancat-driver/kernel && make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j2 2>&1 | tee build.log'
```

### 12.11 内核树本地 git 化（只看 diff / 一键还原，不推 GitHub）

**为什么单独给内核树建仓**：内核目录是从 `kernel-src.tgz` 解压的快照，**没有 `.git`**，所以 `git diff` / `git checkout -- <文件>` 都用不了。改坏一个 dts 只能整个从 tar 里重取。给它建一个**纯本地仓**，这两个能力就有了。

**三条边界，先划清**：

1. **不建 remote、不 push**——内核 1.3 GB 源码 + 构建产物，GitHub 根本收不下（单仓 1 GB、单文件 100 MB），而且这是上游代码，没有推的意义；
2. **和 `lubancat-repo` 是两个独立仓**——后者的 `.gitignore` 里有 `kernel/`，永远收不到内核树；
3. **`.git` 只是本机的“撤销键”**，删掉它对内核本身毫无影响。

#### 步骤

**① 确认空间和 git 版本**

```bash
df -h ~                    # 至少留 2 GB：.git 大约 300–600 MB
git --version              # 2.25 就够用（Ubuntu 20.04 默认版本）
```

**② 进内核树初始化**

```bash
cd ~/lubancat/kernel
git init
git branch -m main         # 统一分支名，2.28+ 可直接 git init -b main
```

> `git init -b main` 需要 git ≥ 2.28；2.25 用上面两步等价。本机实测 2.25，无需升级——`diff`、`checkout`、`stash` 在 2.25 上都完整可用。

**③ 排除构建产物（关键，先做再 add）**

用 `.git/info/exclude` 而不是 `.gitignore`——**不会在源码树里多出一个文件**，内核目录看起来仍和上游一致：

```bash
cat > .git/info/exclude <<'EOF'
# 编译产物
*.o
*.ko
*.a
*.cmd
*.mod
*.mod.c
*.symvers
*.order
*.dtb
*.dtbo
*.log
vmlinux
vmlinux.o
System.map
built-in.a
.tmp_versions/
*.tmp
*.rej
*.orig

# 配置与生成目录
.config
.config.old
.version
include/config/
include/generated/
arch/*/include/generated/

# 索引类（如果跑过 tags/cscope）
tags
TAGS
cscope.out
GTAGS
GRTAGS
GPATH
EOF
```

| 排除项 | 为什么 |
|---|---|
| `*.o` `*.ko` `*.cmd` `built-in.a` | 编译一次就产生几万个，进仓会让初始提交从 2 分钟变成十几分钟 |
| `vmlinux` `System.map` | 单个文件就几十 MB |
| `include/generated/` `arch/*/include/generated/` | `autoconf.h` 等编译时生成，随 `.config` 变化 |
| `.config` | 本机配置，换 defconfig 就变，不算是“源码改动” |
| `tags` `cscope.out` | 你 2.2 里生成的那个 1 GB `tags`，绝对不能进仓 |

**④ 首次提交**

```bash
git add -A
git commit -m "baseline: kernel-src.tgz 原始快照（4.19.232）"
```

预期：

| 项 | 值 |
|---|---|
| 耗时 | 1–3 分钟（约 7 万个文件） |
| `.git` 体积 | 300–600 MB |
| 提交后 `git status` | `nothing to commit, working tree clean` |

**⑤ 验证**

```bash
git status                       # 干净
git log --oneline                # 一条 baseline
git count-objects -vH            # size-pack 看实际占用
du -sh .git
```

#### 日常怎么用（三条命令）

```bash
# ① 我改了哪些内核文件
git status --short

# ② 具体改了什么（最常用）
git diff
git diff arch/arm64/boot/dts/rockchip/rk3568-lubancat-2n-v3.dts

# ③ 改坏了，恢复到 baseline
git checkout -- arch/arm64/boot/dts/rockchip/rk3568-lubancat-2n-v3.dts

# 想临时收起来又不想丢：stash
git stash            # 收起改动
git stash pop        # 拿回来
```

> 如果在内核树里做了**多次**实验性修改，可以额外提交几个“检查点”：
>
> ```bash
> git add -A && git commit -m "wip: 试了把 sata_pwr_en 改成 GPIO0_D3"
> git checkout <commit> -- <文件>     # 回到某个检查点的版本
> ```
>
> 这些提交只在本机，不影响 `lubancat-repo`，也不会被推走。

#### 三个坑

| 坑 | 后果 | 避免 |
|---|---|---|
| 先 `git add -A` 再写 exclude | 产物进了初始提交，`.git` 直接上 GB | **顺序固定：init → 写 exclude → add** |
| 编译后又 `git add -A` 提交 | 同上，且 `git status` 里冒出上万个 `??` | 提交前先 `git status --short \| wc -l`，数量异常就检查 exclude |
| VS Code 监听 `.git` | `.git/objects` 几万个文件，`inotify` 上限被打爆、编辑器卡顿 | 工作区设置加 `"files.watcherExclude": {"**/.git/**": true}` |

#### 和 `lubancat-repo` 的分工

| 仓库 | 位置 | 内容 | 远端 |
|---|---|---|---|
| `lubancat-repo` | `~/lubancat-repo` | 自己的驱动、overlay、文档 | **GitHub**（要 push） |
| 内核仓（本节） | `~/lubancat/kernel` | 上游内核 + 你本地的临时改动 | **无**（纯本地） |

两个仓互不可见：在 `~/lubancat/kernel` 里 `git status` 只关乎内核，在 `~/lubancat-repo` 里 `git status` 只关乎你的代码。

