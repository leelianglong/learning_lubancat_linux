# 鲁班猫2N (LubanCat-2N) 开发板实战操作与排错全记录

本文档完整总结了在配置鲁班猫2N（Debian 10 XFCE桌面版）过程中，从硬件连接、网络调试、远程控制到系统备份的完整流程，并详细记录了历史报错与解决方案。

> 2026-11 起补充了**云主机编译环境**与**驱动模块上板流程**（第八～十二章），以及**内核符号查看**与**Docker 命令解释**（第十三～十四章）；2026-12 补**WSL2 本地编译环境**（第十五章，从装系统到编出第一个 `.ko`）与**设备树/overlay 上板踩坑**（第十六章，阶段 2）。本文档只记"实际操作与踩坑"，学习路线与完整可复现 Runbook 见同目录《鲁班猫2N-Linux驱动开发学习大纲.md》，两边不重复。

## 目录

- [一、 硬件连接与串口调试 (初期踩坑)](#一-硬件连接与串口调试-初期踩坑)
- [二、 网络连接与驱动排错 (核心难点)](#二-网络连接与驱动排错-核心难点)
- [三、 SSH 远程登录与文件传输](#三-ssh-远程登录与文件传输)
- [四、 VNC 与图形桌面配置](#四-vnc-与图形桌面配置)
- [五、 硬件信息与系统底层查询](#五-硬件信息与系统底层查询)
- [六、 TF卡挂载与系统备份排错](#六-tf卡挂载与系统备份排错)
- [七、 常用系统维护命令备忘](#七-常用系统维护命令备忘)
- [八、 云主机开发环境](#八-云主机开发环境)
- [九、 云上内核编译环境](#九-云上内核编译环境)
- [十、 模块编译与上板](#十-模块编译与上板)
- [十一、 远程通道与断线处理](#十一-远程通道与断线处理)
- [十二、 代码同步与提交仓库](#十二-代码同步与提交仓库)
- [十三、 内核符号与定义查看](#十三-内核符号与定义查看)
- [十四、 Docker 命令解释](#十四-docker-命令解释)
- [十五、 WSL2 本地编译环境（从零到第一个 .ko）](#十五-wsl2-本地编译环境从零到第一个-ko)
- [十六、 设备树与 overlay 上板（阶段 2）](#十六-设备树与-overlay-上板阶段-2)

---

## 一、 硬件连接与串口调试 (初期踩坑)

### 1. 串口模块排查 (CH340)
*   **现象**：环回测试（短接TX/RX）在SSCOM收不到字符，TX灯不闪。接开发板无启动日志。
*   **结论**：CH340模块可能存在兼容性问题或损坏，但这不影响后续网络连接。
*   **串口参数**：鲁班猫默认波特率为特殊的 **`1500000`**（非115200），数据位8，停止位1，无校验，**流控必须设为 None**。

### 2. 串口乱码与死锁救援
*   **现象**：在高波特率下，MobaXterm串口出现乱码后，`Ctrl+C` 和回车全部失效。
*   **解决**：直接盲打 **`reset`** 并回车，强制重置终端状态。若无效，盲打 `stty sane`。
*   **用户权限报错**：普通用户执行 `ping baidu.com` 报错 `ping: socket: Operation not permitted`。
*   **解决**：执行 `sudo ping baidu.com`，或永久赋予权限 `sudo setcap cap_net_raw+ep $(which ping)`。

---

## 二、 网络连接与驱动排错 (核心难点)

### 1. 有线网络 (以太网)
*   **硬件**：网线插入板载千兆网口（HanRun Hy91130A）。系统识别为 `eth0`。
*   **初期故障**：`ip addr` 显示 `eth0` 为 `UP,LOWER_UP` 但只有 IPv6，无 IPv4 地址，导致 `apt update` 报错 `Temporary failure resolving`。
*   **解决**：通过 `sudo dhclient eth0` 或 `nmtui` 重新请求 DHCP，成功获取 IP `192.168.1.18`。此时 `route -n` 显示默认网关为 `192.168.1.1`。
*   **⚠️ IP 是 DHCP 给的，会变**：2026-12 实测同一块板、同一个路由器，地址已经变成 **`192.168.1.8`**（Windows PC 是 `192.168.1.10`）。所以任何命令里都不要写死 IP——每次先 `ip addr show eth0` 确认，或去路由器 DHCP 租约表查。写成旧地址的症状就是 `scp` / `ssh` 一直 `Connection timed out`，很容易误判成"板子挂了"。
*   **注意**：如果 `ping 114.114.114.114` 通但 `ping baidu.com` 不通，需执行 `echo "nameserver 114.114.114.114" | sudo tee /etc/resolv.conf` 修复 DNS。

### 2. USB RNDIS 直连 (Windows 11 兼容性排错)
*   **现象**：通过 Type-C 线连接 OTG，SSH 频繁断开，报错 `Host does not exist`。电脑端 RNDIS 网卡显示 `169.254.x.x` 自动配置 IP。
*   **排查**：确认电脑端为 Win11，设备管理器能看到 `Remote NDIS based Internet Sharing Device`，但系统自带驱动不稳定。
*   **解决**：在设备管理器中，右键该设备 -> 更新驱动 -> 浏览电脑 -> **“让我从列表选取”** -> 选择“网络适配器” -> 厂商选 `Microsoft`，型号选 **`远程 NDIS 兼容设备`**。更换后连接稳定。
*   **网段**：电脑端手动配置 `192.168.7.1`，开发板默认 IP 为 `192.168.7.2`。

---

## 三、 SSH 远程登录与文件传输

### 1. SSH 连接与左侧文件树
*   **使用 IP**：在 MobaXterm 中，**必须使用 IP 地址（如 `192.168.1.18`，2026-12 实测为 `192.168.1.8`）连接**，不要用主机名 `lubancat`。用主机名会导致 SFTP 解析失败，左侧不显示文件树目录。
*   **连接参数**：用户名 `cat`，密码 `temppwd`。
*   **文件树优势**：连接成功后左侧自动显示 SFTP 目录，可直接拖拽上传/下载文件，双击可直接用自带编辑器修改代码。

---

## 四、 VNC 与图形桌面配置

### 1. x11vnc 安装与启动
* **报错**：安装报错 `E: Unable to locate package x11vnc`。原因是软件源需要更新或未包含。
* **启动命令**：
    ```bash
    export DISPLAY=:0
    # 必须用 -forever 代替 -once -loop，否则客户端断开后服务会无限死循环重启
    x11vnc -auth guess -forever -noxdamage -repeat -rfbauth /home/cat/.vnc/passwd -rfbport 5900 -shared
    ```

- **生成密码**：`x11vnc -storepasswd 你的密码 /home/cat/.vnc/passwd`

### 2. 系统环境确认

- 通过 `ls /usr/share/xsessions/` 看到 `xfce.desktop`，且 `dpkg -l | grep -i xfce` 输出大量组件，确认系统为**桌面版**而非纯终端版。
- 在 SSH 中 `echo $XDG_CURRENT_DESKTOP` 为空是正常的，因为 SSH 不加载图形环境变量。

------

## 五、 硬件信息与系统底层查询

### 1. 核心硬件信息

- **CPU**：`cat /proc/cpuinfo` 显示 4核 Cortex-A55 (`CPU part : 0xd05`)。
- **系统**：`cat /etc/os-release` 显示 Debian 10 (buster)。
- **内核**：`cat /proc/version` 显示 Linux 4.19.232，由野火官方编译。
- **硬件型号**：`Hardware : EmbedFire LubanCat-2N-V3`。

### 2. 存储与文件系统

- `cat /proc/partitions`：确认 `mmcblk0` 为 7.3G eMMC，分为 p1(引导), p2(内核), p3(根目录)。
- `df -h`：根目录剩余 3.7G，空间健康。
- `cat /proc/filesystems`：带 `nodev` 为虚拟文件系统，不带的如 `ext4`, `vfat` 为真实磁盘文件系统。

### 3. sysfs 硬件控制 (LED 测试)

- 查看设备：`ls /sys/class/leds/` (包含 fan0, fan1, mmc0::, sys_led)。

- **控制原理**：写入文件即控制硬件。由于 `>` 重定向由当前 Shell 执行，普通用户无权限，必须加上 `sudo sh -c` 包裹。

  ```bash
  sudo sh -c 'echo 1 > /sys/class/leds/sys_led/brightness'   # 点亮
  sudo sh -c 'echo heartbeat > /sys/class/leds/sys_led/trigger' # 恢复心跳闪烁
  ```

------

## 六、 TF卡挂载与系统备份排错

### 1. TF 卡识别

- **未识别**：插卡后 `lsblk` 无 `mmcblk1`，且 `dmesg -w` 无输出。原因为**未插紧**。

- **识别成功**：插紧后日志显示 `mmcblk1: ... 29.1 GiB`，且包含一个 FAT32 分区 `mmcblk1p1`。

- **挂载命令**：

  ```bash
  sudo mkdir -p /mnt/tfcard
  sudo mount /dev/mmcblk1p1 /mnt/tfcard
  ```

### 2. 系统备份工具报错与解决

- **野火官方工具报错**：`检测到不是SD卡启动系统，无法备份eMMC！`

- **原因**：官方工具为了防止读取正在运行的系统导致崩溃，要求必须从 TF 卡启动系统后，才能备份 eMMC。

- **替代备份方案**：

  - **方案 A (打包备份)**：直接打包根目录文件，体积小，绕过 4GB 限制。

    ```bash
    sudo tar -czvf /mnt/tfcard/system_backup.tar.gz --exclude=/proc --exclude=/sys --exclude=/dev --exclude=/mnt --exclude=/tmp /
    ```

  - **方案 B (DD 全盘克隆)**：**注意 FAT32 不支持大于 4GB 文件**。需先将 TF 卡格式化为 `ext4` 才能进行全盘镜像克隆。

    ```bash
    sudo umount /mnt/tfcard
    sudo mkfs.ext4 /dev/mmcblk1p1
    sudo mount /dev/mmcblk1p1 /mnt/tfcard
    sudo dd if=/dev/mmcblk0 of=/mnt/tfcard/emmc_backup.img bs=4M status=progress
    ```

  - **方案 C (电脑端工具)**：使用瑞芯微 `RKDevTool`，进入 Loader 模式，通过“高级功能 -> 读取”直接克隆底层固件到电脑硬盘。

------

## 七、 常用系统维护命令备忘

```bash
# 退出 root 用户回到 cat 用户
exit

# 清理孤儿软件包
sudo apt autoremove

# 查看 CPU 运行频率
sudo cat /sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_cur_freq
```

---

## 八、 云主机开发环境

### 1. 为什么从"板子本机"迁到云主机

| 项 | 结论 |
|---|---|
| 本机条件 | Windows 11，无 Ubuntu 虚拟机 |
| 已有资源 | 阿里云 ECS（Ubuntu，root 登录，2 vCPU / 1.6 GiB / 40G 盘） |
| 最终方案 | **云上交叉编译 + VS Code Remote-SSH 编辑 + Docker 容器内的 gcc 9**；板子只负责加载验证 |
| 保留的板端操作 | 串口（第一章）、SSH/SFTP（第三章）、VNC（第四章）、TF 卡备份（第六章）仍按原样用于板上 |

### 2. VS Code Remote-SSH：连的是"主机"，不是"目录"

- 换目录：`Ctrl+K Ctrl+O`（File → Open Folder），输入远端绝对路径即可，新窗口复用同一条 SSH 连接，不重装 server。
- 同时看两个项目：`File → Add Folder to Workspace…` → `File → Save Workspace As…` 存成 `*.code-workspace`，以后一键打开。
- 终端默认 `cwd` 等于工作区根目录——工作区指错了，`make` 就会报 `No makefile found`。

**踩坑（目录双层嵌套）**：一开始打开了 `/root/usercode`，结果 Explorer 显示 `usercode → ZLToolKit/ZLToolKit`，要翻两层才能写代码。修法不是删文件，而是**把工作区指到内层仓库根**（单窗口 `Ctrl+K Ctrl+O`，或多根里 `Add Folder` 后右键移除旧的根）。副作用：`/root/usercode/.vscode` 里的设置不再生效。

### 3. 登录身份：SSH 不必须 root，但我们这里就是 root

- 实测提示符 `root@iZ7xv8840gbh80ttanp6zmZ`，家目录 `/root`，工程在 `/root/usercode/lubancat-driver`。
- `sshd` 由 root 启动，但登录身份由 `User`/密钥决定；普通用户 + `sudo` 完全够用。
- **忘了 root 密码**：用 Workbench 一键连接（Admin 用户）进去 `sudo passwd root` 即可，**立即生效、不用重启**。控制台的"重置实例密码"和"绑定密钥对"都要求重启，会打断编译，能不用就不用。
- 我这里的密码是nudt_victor3L
- ⚠️ `/root/.config` 是 **VS Code 远端的配置目录**（里面有 `Code/`），备份内核配置时千万别往 `/root/` 里拷 `.config`，会撞名报错，也别误删。

### 4. 目录组织与清理

```
/root/usercode/lubancat-driver/
├── kernel/            # 内核源码 + 构建树（.config / Module.symvers 在此）
├── linux_driver/      # 野火官方例程（01_helloworld …）
├── my_drivers/        # 自己写的驱动（01_mychar …）
└── lubancat_rk_code_storage/   # 例程仓库本体，取出 linux_driver 后可删
```

- `linux_driver` 必须与 `kernel` **同级**：例程 Makefile 里写死 `KERNEL_DIR=../../kernel/`。
- 空目录用 `rmdir`（非空会报错，自带安全阀）；`rm -rf` 只在确认后使用。
- **危险写法**：`cd /root/usercode && rm -rf lubancat-driver` 会把整个工程根删掉。删之前先 `pwd`、`ls`，用相对名删。
- 备份内核配置到独立目录，别混在 `/root` 根下：

```bash
mkdir -p /root/lubancat-backup
cp kernel/.config  /root/lubancat-backup/kernel-config-4.19.232
cp kernel/Module.symvers /root/lubancat-backup/
```

### 5. 备选：临时升配 2C4G（最终未采用）

当时评估过"按量付费临时升配"，操作要点记录下来备用：

- 先做云盘快照 → 停止实例时勾选 **「节省停机模式」**（保留公网 IP、停计费）→ 更改配置选 `ecs.u1-c1m2.large` 或 `ecs.c7.large` → 启动；
- **不要选 t6/t5 突发型**：CPU 积分耗尽会限频，编内核反而更慢；
- 按量付费同一实例两次变配间隔 ≥ 5 分钟；包年包月降配受限，"升了再降"只对按量划算；
- 变配必然重启，正在跑的编译会被杀——顺序必须是"先升配再编"。

最终没升配，改用 **swap + 链接参数** 解决（见第九章第 4 节），成本为零。

---

## 九、 云上内核编译环境

### 1. 宿主机直接编的三个坑（全部踩过）

| # | 现象 | 原因 | 结论 |
|---|---|---|---|
| 1 | `/usr/bin/env: 'python': No such file or directory` + `init/Kconfig:17: syntax error` | Ubuntu 22.04+ 只有 `python3`，没有 `python` 别名 | `apt install python-is-python3` |
| 2 | `error, forbidden warning: list.h:63` / `[-Wdangling-pointer=]` | 宿主机是 Ubuntu 24.04，交叉 gcc ≥12 的新分析把 4.19 的合法写法误报；内核"警告即错误" | 宿主机编不动 |
| 3 | 后面链接又 OOM | 见第 4 节 | — |

**决策**：新建 `ubuntu:20.04` 容器（gcc 9.4），把 `/root/usercode` 挂进去编。理由：gcc 9 没有那个分析、环境可复现、不污染宿主机。

### 2. 容器怎么起、怎么用

```bash
docker run -dit --name kbuild -v /root/usercode:/work -w /work ubuntu:20.04 bash
docker exec -it kbuild bash -c "sed -i 's@//.*archive.ubuntu.com@//mirrors.aliyun.com@g' /etc/apt/sources.list"
docker exec -it kbuild bash -c "apt update && apt install -y build-essential bc bison flex libssl-dev libelf-dev libncurses-dev device-tree-compiler u-boot-tools gcc-aarch64-linux-gnu python3 python-is-python3"
```

- **必须 `-dit` 常驻**，不能用 `docker run -it --rm`：`-it` 一断 SSH 容器就退出，`--rm` 还会把编译产物一起删掉。
- 容器里的 `-j1` 编译、产物直接落在宿主机 `/root/usercode/...`（挂载），不用拷。
- 容器不会开机自启，机器重启后要 `docker start kbuild`。

### 3. 长任务必须后台化（两次血的教训）

`docker exec -it ... make` 里的 make **挂在 SSH 会话下**，Workbench 标签页断开/超时会 SIGHUP 掉它，日志就停在某一行的 `.o` 上。两次都断在编译中途。

正确姿势：

```bash
docker exec -d kbuild bash -lc 'cd /work/lubancat-driver/kernel && make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j1 > build.log 2>&1'

# 随时查（断了也不影响）
docker exec kbuild tail -3 /work/lubancat-driver/kernel/build.log
```

`-d` 与终端彻底解耦，这是 1.6G 小机器上唯一可靠的方式。

### 4. 链接 vmlinux 被 OOM 杀（本次最大坑）

**现象**：

```
scripts/link-vmlinux.sh: line 101: 29175 Killed   ${LD} ... -r -o ${1} ...
make: *** [Makefile:1174: vmlinux] Error 137
ls: cannot access 'arch/arm64/boot/Image': No such file or directory
```

**排查证据**：

```bash
dmesg -T | grep -iE 'killed process|oom' | tail -3
# oom-kill:constraint=CONSTRAINT_NONE,... global_oom
# Out of memory: Killed process 27775 (aarch64-linux-g) total-vm:1260864kB, anon-rss:1179564kB

cat /proc/sys/vm/swappiness      # → 0   ← 元凶
swapon --show                    # → 6G，USED 0B  ← swap 形同虚设
grep CONFIG_DEBUG_INFO .config   # → y   ← 加剧
```

**根因**：阿里云镜像默认 `vm.swappiness=0`，内核几乎不换出匿名页；`ld` 要 1.18G 匿名内存，物理只有 1.6G，于是"有 6G 空闲 swap 却被 OOM 杀"。

**解决（三步，实测通过）**：

```bash
# ① 让内核愿意用 swap
sysctl -w vm.swappiness=100
printf 'vm.swappiness=100\n' > /etc/sysctl.d/zzz-swap.conf

# ② 让 ld 少吃内存
docker exec -d kbuild bash -lc 'cd /work/lubancat-driver/kernel && make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j1 KBUILD_LDFLAGS="--no-keep-memory --reduce-memory-overheads" > build.log 2>&1'

# ③ 还不行：换 lld（内存约减半）或临时升配
docker exec -it kbuild apt install -y lld
docker exec -d kbuild bash -lc '... make ... LD=ld.lld > build.log 2>&1'
```

成功时 `free -h` 会看到 `Swap used` 从 0 涨到约 130Mi，随后出现 `LD [M] xxx.ko`（模块链接），说明 `vmlinux` 已过。

**经验**：`-j1` 只保护**编译期**；**链接期是独立的内存峰值**，小内存机器必须靠 swap 或 `lld`。另外 `CONFIG_DEBUG_INFO=y` 让 `ld` 峰值从 ~600M 涨到 1.18G，长期在这台机器上迭代可考虑关掉（会触发一次全量重编）。

### 5. 编完的验收结果（2026-11-15）

```bash
$ ls -lh arch/arm64/boot/Image Module.symvers
-rwxr-xr-x 1 root root  25M  arch/arm64/boot/Image
-rw-r--r-- 1 root root 698K  Module.symvers

$ make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- kernelrelease
4.19.232
$ grep -c Error build.log
0
```

`kernelrelease` 与板端 `uname -r` 一致是**模块能否 insmod 的前提**。收尾时 `cp` 一份 `.config` / `Module.symvers` 到 `/root/lubancat-backup/`。

### 6. 空间回收的命令梯度

```bash
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- clean   # 删产物，留 .config
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- mrproper # 连 .config/Module.symvers 一起删
git clean -dxf                                            # 回到刚 clone 的状态，最快
```

⚠️ 编成功后**不要随手 `mrproper`**，否则要重新 `defconfig` + 全量重编。

---

## 十、 模块编译与上板

> 实验设计、可运行脚本、预期值与实测数据见大纲 **步骤 1.3a**；本节只记操作流程与踩坑。

### 1. 命令流水线

```bash
# 云上（容器内）编模块
docker exec -it kbuild bash -lc 'cd /work/lubancat-driver/my_drivers/01_mychar && make'

# 宿主机可见（挂载）
ls -lh /root/usercode/lubancat-driver/my_drivers/01_mychar/mychar.ko

# 板子主动来云上拉（板子在 NAT 后，云推不进去）
scp root@<云公网IP>:/root/usercode/lubancat-driver/my_drivers/01_mychar/mychar.ko /tmp/

# 板上
sudo dmesg -C
sudo insmod /tmp/mychar.ko
dmesg | tail -3
sudo rmmod mychar          # 卸载用模块名，不带 .ko
```

### 2. 实测结果（`mychar` 字符设备）

```text
$ modinfo mychar.ko | grep -E 'license|vermagic'
license:        GPL
vermagic:       4.19.232 SMP mod_unload aarch64     # 无 preempt → 板端 CONFIG_PREEMPT_NONE

$ sudo insmod mychar.ko
mychar: major=236 minor=0 ready
$ ls -l /dev/mychar
crw------- 1 root root 236, 0            # udev 自动建节点

$ echo "hello lubancat" | sudo tee /dev/mychar
mychar: open
hello lubancat
mychar: write 15 bytes
mychar: release

$ sudo rmmod mychar
mychar: exit
```

### 3. 操作层面的坑

| 现象 | 原因 | 处理 |
|---|---|---|
| `modpost: missing MODULE_LICENSE()` + `module license 'unspecified' taints kernel` | 源码写了 `MODULE_LICENSE("GPL")` 但**编辑器里没保存**（标签页有圆点），make 没重编 | 看编译输出有没有 `CC .../xxx.o`；`grep -n MODULE_LICENSE xxx.c` 确认磁盘内容；`make clean && make` |
| `rmmod: ERROR: Module xxx is not currently loaded` | 本来就没装 / 已卸载 / 板子重启过 | `lsmod \| grep xxx` 确认，直接 `insmod` |
| `Disabling lock debugging due to kernel taint` | 加载过 license 缺失的模块，**taint 是粘性的** | 修好 license 并 `reboot` 板子才彻底干净；不影响功能 |
| `insmod: invalid module format` | vermagic 与板端内核不一致 | 对比 `modinfo \| grep vermagic` 与 `uname -r`；必要时用板端 `/boot/config-4.19.232` 覆盖云上 `.config` 重编 |

> `loading out-of-tree module taints kernel` 是**正常现象**（外部模块必然带 `O` 标记），不是错误。

### 4. 阶段 1.3（`race_demo`）操作错误清单

按类别记录"当时怎么错的、正确怎么做"。实验设计与会跑通的命令见大纲 **步骤 1.3a**，此处只记踩坑。

> **格式约定**：每个阶段结束后在本章追加一节（1.2 → 第 3 节，1.3 → 第 4 节，1.4 → 第 5 节……），统一用「现象 / 根因 / 正确做法」三列；只记**实际踩到的**与**高风险未踩**的，正确步骤不在此重复（避免与大纲冲突）。

**A. 命名与日志（最容易带偏排查方向）**

| 现象 | 根因 | 正确做法 |
|---|---|---|
| `ls /dev/racedev` 不存在、`grep racedev /proc/devices` 无输出，一度怀疑驱动没注册 | 代码里 `DEV_NAME` 实际是 **`race_dev`**（带下划线），与文档/命令里的 `racedev` 不一致 | 以代码为准反查：`ls /sys/class/`、`cat /sys/class/*/dev`、`grep race_dev /proc/devices` |
| `dmesg` 打印 `racedev: ready`，但设备叫 `race_dev` | `pr_info("racedev: ...")` **写死**名字，不随 `DEV_NAME` 变化 | 日志一律 `pr_info("%s: ...", DEV_NAME, ...)` |
| `rmmod race_dev` → `Module race_dev is not currently loaded` | 把**设备名**当**模块名** | `rmmod` 用 `lsmod` 第一列（模块名 `race_demo`） |

**B. 权限（sudo）**

| 现象 | 根因 | 正确做法 |
|---|---|---|
| `rmmod race_demo.ko` → `Operation not permitted`（EPERM） | **没加 `sudo`**；注意 EPERM 不是"被占用"（那是 EBUSY） | `sudo rmmod race_demo` |
| `./race_test.sh` 满屏 `/dev/race_dev: Permission denied`，四项计数全 0、耗时 90ms 无意义 | 以 `cat` 用户跑；节点是 `crw-------`；脚本开头写 sysfs 的 `reset` 也需要 root | `sudo /tmp/race_test.sh 10 100`（脚本已加 root 自检） |
| 之前 `chmod 666` 过的节点，重编重载后又不能写 | `insmod` 时 devtmpfs/udev **重建节点**，权限回到 0600 | 每次重载后 `chmod 666`，或加 udev 规则 `KERNEL=="race_dev", MODE="0666"` |

**C. 命令参数形式**

| 现象 | 根因 | 正确做法 |
|---|---|---|
| `rmmod race_demo.ko` 报错里出现 `could not remove module race_demo.ko` | `rmmod` 只接受**模块名**；libkmod 虽会剥后缀，但报错措辞误导 | `rmmod race_demo`（无路径、无 `.ko`） |
| 差点直接粘贴含占位符的命令 `sudo mknod /dev/race_dev c <major> 0` | `<major>` 是占位符，shell 会把它当**重定向符**，生成名为 `major` 的文件 | 先 `cat /sys/class/race_dev/race_dev/dev` 取真实号（如 `236:0`），再把数字写进命令 |

**D. 机器与路径混淆**

| 现象 | 根因 | 正确做法 |
|---|---|---|
| Windows 上 `scp root@8.148.180.123:/tmp/race_test.sh .` 报 `No such file or directory` | 脚本在**板子**的 `/tmp`，而 `8.148.180.123` 是**云主机**；两台机器的 `/tmp` 互不相干 | 看清 `user@host:path` 的 host 是哪台：板子拉云、Windows 拉云或直连板子 |
| 脚本只存在于板子 `/tmp`，重启即丢、也进不了 Git | 图省事在板子上 `cat > /tmp/xxx.sh` | 脚本放 `my_drivers/02_race/`，随代码同步；板子只做临时拷贝 |

**E. 实验操作风险（未踩，但要知道）**

| 风险 | 后果 | 正确做法 |
|---|---|---|
| 注释锁时把整段（读、`udelay`、写）都注释掉 | 计数器恒为 0，看不到"丢更新" | **只注释 `lock`/`unlock` 两行**，保留中间三行 |
| 只注释 `lock` 不注释 `unlock` | 对未持有的锁 unlock，`rmmod` 报 `mutex_destroy() ... busy` 甚至卡死 | 两行**成对**处理 |
| 改完源码没重编 / 重编了没重传 `.ko` | 行为完全没变，误以为"锁没作用" | 编译输出必须出现 `CC race_demo.o`；`md5sum` 对比云上/板上 |
| 重载后主设备号变了 | 旧 `/dev` 节点失效 | `cat /sys/class/race_dev/race_dev/dev` 核对，变了就删节点重建 |
| 卸载时报 `Module is in use` | 残留测试子进程开着 `/dev` | `pkill -f race_test` + `fuser -v /dev/race_dev` 后再 `rmmod` |

---

### 5. 阶段 1.4（`sys_led` 定时器）错误清单

> 现象 / 根因 / 正确做法。可运行代码与实验设计见大纲 **步骤 1.4a**。

**A. 变量作用域（静默失效，最耗时）**

| 现象 | 根因 | 正确做法 |
|---|---|---|
| ioctl 返回成功、`period` 属性却仍是 1000，速率恒 1Hz | ioctl 里声明了局部 `unsigned long period_ms`，**遮蔽全局同名变量**，赋值只写到局部 | 局部只声明 `flags, period`；或编译时加 `KCFLAGS="-Wshadow"`，它会直接报 `declaration of 'period_ms' shadows a global declaration` |
| 同上，但这次是 `period_ms` 只被**读**、从未被**写** | ioctl 的 `else` 分支只写了 `period = period_ms; mod_timer(...)`，漏了 `period_ms = ms;` | 每个"设置"接口都要有"回读"点（如 `period` 属性），设完立刻 `cat` 校验 |

**B. 构建与部署（"改了没生效"的三大来源）**

| 现象 | 根因 | 正确做法 |
|---|---|---|
| 改完代码行为不变 | 加载的是旧 `.ko`（没重编 / `scp` 没覆盖 / `insmod` 报 `File exists` 被忽略） | ① 编译输出必须有 `CC sys_led.o`；② `md5sum` 对比云上与板上；③ **在 `pr_info` 里加版本标记**（如 `ready v2`），`dmesg` 见到 v2 才算新代码生效 |
| `cat /sys/module/sys_led/srcversion` 报 No such file | `srcversion` 只在 `CONFIG_MODVERSIONS=y` 的内核存在；本板 vermagic 无 `modversions` 字段 | 改用 `md5sum` 或版本标记法；别把"字段不存在"当成"模块没加载" |

**C. 观察手段缺失（导致反复误判）**

| 现象 | 根因 | 正确做法 |
|---|---|---|
| 只有 `tick` 一个观测量，分不清"参数没进驱动"还是"进了没用上" | 缺少参数回读接口 | 每个可调参数配一个只读 sysfs 属性（`period`），与设定值对照 |
| `tick` 在 `ledctl 0` 后不归零，误以为没生效 | `tick` 是只增计数器，`del_timer_sync` 只停止后续触发 | 判据看**增量**（3 秒 +0），不是绝对值；要归零得额外实现 reset |

**D. 崩溃级后果（漏 `del_timer_sync`）**

| 现象 | 根因 | 正确做法 |
|---|---|---|
| `rmmod` 后 SSH 立即断开，`ping` 都 `无法访问目标主机`，必须断电重启 | 模块代码页已释放，定时器仍在软中断上下文执行 `sys_led_timer_fn` → `Fatal exception in interrupt` → **panic**（不是普通 oops，内核无法只杀进程） | `del_timer_sync()` 放 `exit` 第一行；任何"定时器/工作队列/中断 + 卸载"都要用对应的 `*_sync` / `cancel_*` |
| 崩溃现场没留下日志 | panic 时 SSH 必然断，`dmesg` 也随重启清空 | **这类实验必须挂串口控制台**（1500000 8N1，流控 None），串口会完整打印 oops 与 panic 文本 |

**E. 板端存储：`/tmp` 是 tmpfs**

| 现象 | 根因 | 正确做法 |
|---|---|---|
| 重启后 `/tmp` 下的 `.ko`、`race_test.sh`、`ledctl.c`、`ledctl` 全没了 | `df -h` 可见 `/tmp` 挂的是 `tmpfs 982M`（内存盘），掉电即清空 | **源码/脚本/测试程序放云上 `my_drivers/<实验>/` 并入 Git**；`/tmp` 只放可再生的编译产物；需长期留在板上的放 `/home/cat/` |

---

## 十一、 远程通道与断线处理

### 1. 五种入口的定位

| 入口 | 是否要密码 | 断线后果 | 适用场景 |
|---|---|---|---|
| **MobaXterm + 公网 IP** | 要（root 密码或密钥） | 前台进程被杀，`-d` 的后台任务不受影响 | 日常首选，可多开、有 SFTP 面板 |
| **Workbench 一键连接**（Admin） | 不要（阿里云代填） | 会话结束，`docker exec -it` 的进程被杀 | 快速登录、`sudo passwd root` |
| **Workbench 密码登录** | 要 | 同上 | 一键连接失败时 |
| **救援登录**（原 VNC 带外控制台） | 要**系统 root 密码** + 6 位控制台密码 | 不影响其他会话 | sshd 都起不来的极端情况 |
| **云助手「发送命令」** | 不要 | 与登录无关 | 机器卡死/连不上时抓状态、杀进程、启动容器 |

### 2. 阿里云 Cloud Shell 别当成自己的服务器

排查时曾把命令跑在了 Cloud Shell 里，得到一堆误导数据（`Mem 2.0Gi`、无 docker、`up 0 min`、`/root` 无权限）。**辨别方法**：

```bash
hostname                 # Alicloud → 是 Cloud Shell；iZ7xv8840... → 是你的 ECS
```

### 3. 断线应急顺序

1. 先重连 MobaXterm（`R` 重启会话）；
2. 连不上就用**云助手发送命令**（不走 sshd）：

```bash
ps -eo pid,pcpu,etime,args | grep -E '[c]c1|[m]ake' | head -6
tail -3 /root/usercode/lubancat-driver/kernel/build.log
docker ps -a
free -h
```

3. 判断：`make` 已死 → `docker start kbuild` 后用 `-d` 重跑（`.o` 会复用，不从头编）；`make` 活着 → 等；
4. 加分项：给 SSH 配 keepalive（MobaXterm 会话设置 15s；服务端 `ClientAliveInterval 30`），减少莫名断开。

---

## 十二、 代码同步与提交仓库

> 2026-12-06 起，主流程已改为 **在 WSL 里直接提交推送**，见 **第十七章**。本章保留为备选方案（只能在 Windows 上操作、或人不在本机时用）。

- **编辑只在云上**（VS Code Remote-SSH）；**仓库在 Windows**（`github.com/leelianglong/learning_lubancat_linux`）；**推送在 Windows 做**——因为阿里云到 GitHub 不稳（实测 `clone` 会卡死）。
- 每次同步代码一条命令：

```powershell
cd D:\AI\deepseek\lubancat
New-Item -ItemType Directory -Force -Path .\code | Out-Null
scp -r root@<云公网IP>:/root/usercode/lubancat-driver/my_drivers .\code\
git add code/ ; git commit -m "feat(driver): <改了什么>" ; git push
```

- 坑 1：**先建 `.\code` 再 scp**，否则 `scp` 把 `code` 当成文件名。
- 坑 2：`scp -r` 会连带 `.ko/.o` 下来，靠 `.gitignore` 挡（`*.ko *.o *.a *.mod *.mod.c *.cmd *.dtbo .tmp_versions/ Module.symvers modules.order`，`kernel/` 整目录忽略）。提交前可预览：`git add -n code/`、`git check-ignore -v <文件>`。
- 坑 3：Windows 上跑 `.ps1` 报"未对文件进行数字签名" → 用 `pwsh -NoProfile -ExecutionPolicy Bypass -File xxx.ps1`，或干脆只跑 `scp`（外部程序不受执行策略限制）。
- 反向（Windows 改动上云）：`scp .\code\my_drivers\01_mychar\mychar.c root@<云IP>:/root/usercode/lubancat-driver/my_drivers/01_mychar/`。
- 纪律：**同一文件不要两边同时改**，以云上为唯一编辑地。

---

## 十三、 内核符号与定义查看

查 `struct cdev`、`cdev_add()` 这类定义，最终选的是**文本搜索**（ripgrep），比配 IntelliSense 快、也不吃内存。

### 1. 先装 ripgrep，再注意两个坑

```bash
apt install -y ripgrep          # root 用户，不用 sudo
cd /root/usercode/lubancat-driver
rg -n "struct cdev \{" kernel/include
# kernel/include/linux/cdev.h:11:struct cdev {
```

| 坑 | 现象 | 处理 |
|---|---|---|
| **路径层级错** | `rg: kernel/include: No such file` | 当时人在 `my_drivers/` 下，`kernel/` 在上一级；先 `cd` 到 `lubancat-driver` 根，或写 `../kernel/include` |
| **`{` 没转义** | 报正则语法错 | 写 `"struct cdev \{"`，或直接搜 `"struct cdev"` |

### 2. 查内核符号的五个固定套路

```bash
cd /root/usercode/lubancat-driver

# ① 结构体/联合体定义
rg -n "struct file_operations \{" kernel/include/linux/fs.h

# ② 函数声明（头文件里）
rg -n "\bcdev_init\(" kernel/include

# ③ 函数实现（.c 里）
rg -n "^void cdev_init|^int cdev_add|^void cdev_del" kernel/fs/char_dev.c

# ④ 宏定义（很多"函数"其实是宏）
rg -n "define copy_to_user|define timer_setup|define module_param" kernel/include

# ⑤ 谁导出了这个符号 / 谁在用它
rg -n "EXPORT_SYMBOL.*cdev_add" kernel
rg -n "class_create" kernel/include/linux/device.h kernel/drivers/base/class.c
```

### 3. 常用定义速查（可直接复制）

```bash
rg -n "struct cdev \{" -A6  kernel/include/linux/cdev.h
rg -n "^void cdev_init|^int cdev_add" -A20 kernel/fs/char_dev.c
rg -n "struct class \{" -A8   kernel/include/linux/device.h
rg -n "struct device \{" -A12 kernel/include/linux/device.h
rg -n "define class_create|__class_create" kernel/include/linux/device.h
rg -n "^struct device \*device_create" -A12 kernel/drivers/base/core.c
rg -n "define copy_to_user" -A8 kernel/include/linux/uaccess.h
rg -n "define timer_setup|define mod_timer" kernel/include/linux/timer.h
rg -n "define module_param\b" -A6 kernel/include/linux/moduleparam.h
```

看完整定义也可以直接用行号打开：

```bash
less +11 kernel/include/linux/cdev.h
# struct cdev { struct kobject kobj; struct module *owner;
#               const struct file_operations *ops; struct list_head list;
#               dev_t dev; unsigned int count; } __randomize_layout;
```

### 4. 给常用目录加个快捷函数（写进 `~/.bashrc`）

```bash
ks() {
	rg -n -C2 "$1" \
		/root/usercode/lubancat-driver/kernel/include \
		/root/usercode/lubancat-driver/kernel/kernel \
		/root/usercode/lubancat-driver/kernel/fs \
		/root/usercode/lubancat-driver/kernel/drivers/base \
		/root/usercode/lubancat-driver/kernel/drivers/misc 2>/dev/null | head -40
}
```

```bash
source ~/.bashrc
ks "struct cdev \{"
ks "cdev_add"
```

### 5. VS Code 里搜索（不用装系统 rg）

`Ctrl+Shift+F` 用的是 VS Code 自带的 ripgrep，与系统 `rg` 无关。提效三招：

| 场景 | 做法 |
|---|---|
| 只搜头文件 | `files to include` 填 `kernel/include/**` |
| 排除文档噪音 | `files to exclude` 填 `Documentation/**,*.rst` |
| 搜含 `{` 的结构体 | 关掉搜索框右侧的 `.*` 正则开关，直接搜 `struct cdev {` |

### 6. 备选：VS Code C/C++ 智能感知（F12 跳转）

如果想让 `F12` 直接跳定义，需要三件事（**扩展必须装在远端**：扩展面板里点「Install in SSH: aliyun-dev」）：

1. 工作区同时包含 `kernel/` 与 `my_drivers/`（`Add Folder to Workspace…`，存成 `.code-workspace`）；
2. 在**工作区根**放 `.vscode/c_cpp_properties.json`；
3. 确认 `kernel/include/generated/autoconf.h` 存在（编过内核就有）。

```json
{
  "configurations": [{
    "name": "LubanCat Kernel 4.19.232 (arm64)",
    "includePath": [
      "${workspaceFolder}/kernel/include",
      "${workspaceFolder}/kernel/include/uapi",
      "${workspaceFolder}/kernel/arch/arm64/include",
      "${workspaceFolder}/kernel/arch/arm64/include/uapi",
      "${workspaceFolder}/kernel/include/generated",
      "${workspaceFolder}/kernel/include/generated/uapi",
      "${workspaceFolder}/kernel/arch/arm64/include/generated"
    ],
    "defines": ["__KERNEL__", "MODULE", "CONFIG_ARM64=1"],
    "forcedInclude": ["${workspaceFolder}/kernel/include/generated/autoconf.h"],
    "cStandard": "gnu89",
    "intelliSenseMode": "linux-gcc-arm64",
    "browse": {
      "path": ["${workspaceFolder}/kernel/include", "${workspaceFolder}/kernel/arch/arm64/include"],
      "limitSymbolsToIncludedHeaders": true
    }
  }],
  "version": 4
}
```

三个关键项：`arch/arm64/include`（放 `asm/*`）、`defines: __KERNEL__`（否则走错 `#ifdef` 分支）、`forcedInclude: autoconf.h`（否则 `CONFIG_*` 全报未定义）。

小内存机器（本机 1.6G）加两条减负：

```json
"C_Cpp.errorSquiggles": "disabled"
```

并**不要**点 "C/C++: Rescan Workspace"（会把内核几万文件全解析，内存吃紧）。

> 备选索引方案：`apt install universal-ctags` 后在 `kernel/` 里 `ctags -R --languages=C,Asm .`，生成 `tags`，配 `Ctags Support` 扩展；不依赖编译参数，最省内存。
> WSL 场景下同样这套配置，另见**第十五章第 10 节**（Remote-WSL 打开方式、inotify 上限、`\\wsl$` 为什么不能用）。

---

## 十四、 Docker 命令解释

以实际最常用的一条为例：

```bash
docker exec -it kbuild bash -lc 'cd /work/lubancat-driver/my_drivers/02_race && make'
```

### 1. 分层结构

```text
你（MobaXterm / VS Code 终端，root@云主机）
 └─ docker exec -it kbuild bash -lc '…'              ← 进入容器命名空间，新起一个进程
     └─ cd /work/lubancat-driver/my_drivers/02_race && make
         └─ make -C ../../kernel M=/work/... modules ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
             └─ aarch64-linux-gnu-gcc … → race_demo.ko
```

### 2. 逐段解释

| 片段 | 含义 | 备注 |
|---|---|---|
| `docker` | 客户端，经 `/var/run/docker.sock` 与 dockerd 通信 | 需 root 或 docker 组权限 |
| `exec` | 在**已存在且正在运行**的容器里执行命令 | 对比 `docker run`：那是新建容器 |
| `-i` | 保持 STDIN 打开 | 否则交互式命令立即退出 |
| `-t` | 分配伪终端 | 输出重定向到文件时**去掉**，否则混入 `\r` |
| `kbuild` | 容器名 | 容器被删/停止会分别报 `No such container` / `is not running` |
| `bash` | 容器里的 shell | `ubuntu:20.04` 自带 |
| `-l` | 登录式 shell，读 `/etc/profile`、`~/.profile` | 影响 `PATH`；有的镜像会打印 MOTD |
| `-c '…'` | 把整串当命令执行 | **单引号**保证变量由容器内 bash 解释 |
| `cd … && make` | 进目录成功才编译 | 目录写错时不会在错误目录里乱编 |

### 3. `/work` 与 `/root/usercode` 是同一份文件

容器启动时挂载（详见第九章第 2 节）：

```bash
docker run -dit --name kbuild -v /root/usercode:/work -w /work ubuntu:20.04 bash
```

| 宿主机 | 容器内 | 同一文件？ |
|---|---|---|
| `/root/usercode/lubancat-driver/my_drivers/02_race` | `/work/lubancat-driver/my_drivers/02_race` | ✅ 同一个 inode |

所以 `.ko` 编完**直接出现在宿主机**，不需要 `docker cp`。

### 4. 等价写法

```bash
# 用 -w 指定工作目录，省掉 cd
docker exec -it -w /work/lubancat-driver/my_drivers/02_race kbuild make

# 不需要登录 shell
docker exec -it kbuild bash -c 'cd /work/... && make'

# 短命令不必 -it
docker exec kbuild ls /work/lubancat-driver/my_drivers

# 长任务用 -d（后台，与终端解耦；终端断开不会杀 make）
docker exec -d kbuild bash -c 'cd /work/.../02_race && make > build.log 2>&1'
```

### 5. 退出码与常见报错

`docker exec` 会**原样返回**容器内命令的退出码：

```bash
docker exec -it kbuild bash -lc 'cd /work/... && make' && echo "编译成功"
```

| 报错 | 原因 | 处理 |
|---|---|---|
| `No such container: kbuild` | 容器被删 | 重新 `docker run -dit --name kbuild …` |
| `Container kbuild is not running` | 关机重启后容器停了 | `docker start kbuild` |
| `bash: cd: /work/...: No such file` | 目录名错（`my_driver` 少个 s 之类） | `docker exec kbuild ls /work/lubancat-driver/my_drivers` 核对 |
| `make: *** No rule to make target 'modules'` | 目录里没 Makefile，或 `KERNEL_DIR` 指错 | 查 `pwd` 与 Makefile |
| `the input device is not a TTY` | 非终端环境用了 `-t` | 去掉 `-t` |

### 6. 引号坑

```bash
# ✅ 单引号：$PWD 由容器内 bash 展开
docker exec -it kbuild bash -lc 'cd /work/... && make KERNEL_DIR=$PWD/../../kernel'

# ❌ 双引号：$PWD 会被宿主机先展开，路径变错
docker exec -it kbuild bash -lc "cd /work/... && make KERNEL_DIR=$PWD/../../kernel"
```

### 7. 一句话记住

> `docker exec` = "进到已经在跑的那个环境里做一件事"；`-it` 是"像开终端一样做"，`-d` 是"丢后台做"；`/work` 是宿主机 `/root/usercode` 的镜像路径。

---

## 十五、 WSL2 本地编译环境（从零到第一个 .ko）

> 本章是**备选方案**。主线仍是云主机 + Docker（第八～九章），WSL 只在"云主机不可用 / 想完全本地 / 断网"时用。
> 整章按 **Ubuntu 20.04 + gcc 9.4** 写，因为 4.19 内核在 gcc ≥ 12 下会因 `-Wdangling-pointer` 直接翻车（第九章第 1 节踩过两次）。

### 1. 先算清楚取舍

| 维度 | 阿里云 ECS 2C / 1.6G（现用） | WSL2 本地（8 核 / 8G） |
|---|---|---|
| 费用 | 按量计费 | 0 |
| 首次搭环境 | 30–60 min（含 Docker 容器） | 30–45 min |
| 全量编内核 | 要靠 `swappiness` + `KBUILD_LDFLAGS` 才不 OOM，40–60 min | 内存够，20–40 min |
| 只编模块 | 秒级 | 秒级 |
| **产物到板子** | 板子直接 `scp` 拉 | **WSL 主动推**（`scp hello.ko cat@板IP:/tmp/`），NAT 只挡入站 |
| 断网可用 | 否 | 是 |
| 数据位置 | 云上 | 本机 |

**结论**：日常用云；WSL 用来"离线兜底 + 本地快编"。它唯一的结构性短板是产物传输（见第 6.6 节的四种解法）。

### 2. 安装 WSL2（Windows 侧，管理员 PowerShell）

```powershell
wsl --install -d Ubuntu-20.04
wsl --set-default-version 2
wsl -l -v                       # 确认 VERSION 列是 2
```

**为什么锁 20.04**：它自带 gcc 9.4，正好匹配 4.19 内核的编译要求。装 22.04/24.04 会拿到 gcc 11/13，典型症状是 `error, forbidden warning` + `-Wdangling-pointer`（第九章第 1 节）。

#### 安装最后会停下来等你输入（不是卡住）

`wsl --install` 自动下载、注册完成后，会自己启动一次新发行版做首次配置：

```text
Provisioning the new WSL instance Ubuntu-20.04
This might take a while...
Create a default Unix user account: ▊          ← 光标停在这里，等你输入
```

这一步**必须人工输入**，之后还有两次密码：

| 提示 | 你要做的 | 注意 |
|---|---|---|
| `Create a default Unix user account:` | 输入 Linux 用户名，回车 | 全小写、不要空格/中文/数字开头，例如 `lilianglong`、`cat` |
| `New password:` | 输入密码，回车 | **屏幕完全不显示**（连 `*` 都没有），不是卡住 |
| `Retype new password:` | 再输一遍 | 两次不一致会重新来 |

成功后会出现 `passwd: password updated successfully` 和提示符，形如：

```text
lilianglong@LAPTOP-V7S5NF0M:/mnt/c/Windows/system32$
```

⚠️ **注意看提示符里的路径**：如果是从"管理员 PowerShell（`C:\Windows\system32`）"里启动的，WSL 会**继承 Windows 的当前目录**，于是落在 `/mnt/c/Windows/system32` 而不是 `~`。后果很实际——接下来所有 `make`、`git clone` 都会落在 `/mnt/c` 上，正好撞上第 6.1 节那个"不要在 Windows 盘编译"的坑。

第一件事永远是：

```bash
cd ~ && pwd        # 期望 /home/<你的用户名>
```

想让它以后直接从 home 启动，可以在 Windows Terminal 的 Ubuntu 配置里把 `startingDirectory` 设为 `~`。

**怎么进 WSL（四个入口，任选一个）**

| 入口 | 操作 | 备注 |
|---|---|---|
| **① PowerShell 里敲 `wsl`**（最省事） | 任意 PowerShell / CMD 窗口执行 `wsl` | 进的是**默认发行版**（`wsl -l -v` 里带 `*` 的那个）；`exit` 或 `Ctrl+D` 退回 Windows |
| ② 开始菜单 | 搜 **Ubuntu 20.04 LTS** | 装完一般会有这个磁贴/条目 |
| ③ Windows Terminal | 标题栏旁下拉箭头 → `Ubuntu-20.04` | Win11 默认装了 Windows Terminal |
| ④ VS Code | 左下绿色 `><` → Connect to WSL | 见本章第 10 节 |

找不到入口时，直接用 `wsl.exe -d Ubuntu-20.04` 也一定能进。

**怎么判断"我现在在哪儿"**：

```text
PS C:\Windows\system32>              ← Windows（PowerShell）
lilianglong@LAPTOP-XXXX:~$           ← Linux（WSL）
```

后者才是能跑 `apt`、`make`、`gcc` 的地方。**`wsl --shutdown` / `wsl -l -v` 只能在 `PS>` 提示符下跑，`whoami` / `df` 只能在 `$` 提示符下跑**——这是最容易来回搞混的一点。

**但"装完了"和"配置完了"是两件事**：如果这个窗口被关掉、或按了 `Ctrl+C`，发行版可能已经注册却**没有默认用户**。此时终端里敲 `wsl` 会直接以 `root` 身份进来。用一条命令判断：

```powershell
wsl -l -v                                   # ① 发行版在不在、VERSION 是不是 2
wsl -d Ubuntu-20.04 -e whoami               # ② 当前默认用户是谁
wsl -d Ubuntu-20.04 -e cat /etc/os-release  # ③ 确认是 20.04
```

| `whoami` 输出 | 含义 | 下一步 |
|---|---|---|
| `lilianglong`（你的名字） | 用户已建好 | 直接进第 3 节跑 `wsl-setup.sh` |
| `root` | 用户没建成 | 按下面三步补 |

补建默认用户（`root` 身份下执行）：

```bash
adduser lilianglong                 # 会交互式问密码（这次会显示两次输入提示）
usermod -aG sudo lilianglong        # 加进 sudo 组
```

再让 WSL 默认用这个用户：

```bash
sudo tee /etc/wsl.conf >/dev/null <<'EOF'
[user]
default=lilianglong
EOF
```

```powershell
wsl --terminate Ubuntu-20.04        # 必须重启发行版才生效
wsl -d Ubuntu-20.04 -e whoami       # 再查，应输出 lilianglong
```

> 误按 `Ctrl+C` 或提前关窗口都会造成这种"只有 root"的状态，不影响使用，只是所有命令都得带 `sudo` 或一直是 root，不推荐。

**装完先验三件事**：

⚠️ **`wsl` 是 Windows 命令**，只能在 PowerShell / CMD 里跑；在 Ubuntu 终端里敲会得到 `wsl: command not found`——这不是装坏了。

```powershell
# Windows PowerShell 里
wsl -l -v                        # 状态 Running/Stopped，VERSION 必须是 2
```

```bash
# Ubuntu 终端里（判断是否 WSL2 用内核版本，不用 wsl 命令）
whoami                            # 就是你刚才建的用户，不是 root
cat /etc/os-release | head -2      # Ubuntu 20.04.x LTS（当前实测 20.04.6）
uname -r                           # 含 microsoft-standard-WSL2 / 5.x 即 WSL2
                                   # 若形如 4.4.0-19041-Microsoft 则是 WSL1
gcc --version | head -1            # 9.4.0 —— 这是能用 4.19 的关键
df -h ~                            # 内核树 + 产物要 10–15G
```

若 `VERSION` 显示 1：`wsl --set-version Ubuntu-20.04 2`（转换要几分钟）。

#### 把发行版从 C 盘搬到 D 盘（可选，但建议做）

**先澄清一个常见误解**：WSL 的磁盘是一个**动态增长**的 `ext4.vhdx`，默认**上限 1TB**，实际只占你真正用掉的量——本项目的内核树 8.2G + 编译产物 ≈ **15–20G**。所以**不需要预先"划"250G**，也没有"分配容量"这一步；要做的只是**把这个 vhdx 挪到 D 盘**。

默认位置：

```text
C:\Users\<你>\AppData\Local\Packages\CanonicalGroupLimited.Ubuntu20.04onWindows_79rhkp1fndgsc\LocalState\ext4.vhdx
```

**WSL 3.0.5 自带 `--move`（本项目实测 `wsl --help` 里有 `--manage` + `--move`）**：

```powershell
wsl --shutdown                                   # 先全停，避免文件占用
mkdir D:\WSL                                     # 目标目录先建好
wsl --manage Ubuntu-20.04 --move D:\WSL\Ubuntu-20.04
wsl -l -v                                        # 发行版还在，VERSION 仍是 2
Get-ChildItem D:\WSL -Recurse -Filter ext4.vhdx | Select-Object FullName, @{n='GB';e={[math]::Round($_.Length/1GB,2)}}
```

执行完当前 WSL 会话会退出，重新打开即可，**数据、用户、已装的包都保留**。（本项目实跑输出就是一句 `操作成功完成。`）

搬完必查三条：

```powershell
wsl -l -v                                                    # 发行版还在、VERSION=2
Get-ChildItem D:\WSL -Recurse -Filter ext4.vhdx | Select-Object FullName
Get-PSDrive C | Select-Object @{n='FreeGB';e={[math]::Round($_.Free/1GB,1)}}   # C 盘应腾出对应空间
```

```bash
whoami                          # 应仍是 lilianglong；若变 root 见下面的 wsl.conf 补救
pwd                             # /home/lilianglong
df -h /                         # ⚠️ 显示约 1.0T 是 vhdx 的"虚拟容量"，不是占用
                                #    看 Used 那一列（通常 1–2G），这才是真占用
```

| 注意 | 说明 |
|---|---|
| 目标盘必须是 **NTFS 本地盘** | 网络盘 / FAT32 / exFAT 不支持 |
| 迁移前别跑编译 | `wsl --shutdown` 会直接中断 |
| 建议放 SSD | 机械盘上 `make -j8` 会慢到怀疑人生 |
| 搬家不是"扩容" | C 盘省出来的是**实际占用**那部分 |

**兜底方案（老版本没有 `--manage` 时）**：

```powershell
wsl --shutdown
mkdir D:\WSL\backup
wsl --export Ubuntu-20.04 D:\WSL\backup\ubuntu2004.tar
wsl --unregister Ubuntu-20.04
wsl --import Ubuntu-20.04 D:\WSL\Ubuntu-20.04 D:\WSL\backup\ubuntu2004.tar --version 2
```

⚠️ `--import` 之后**默认用户会变回 root**。补救：`wsl -d Ubuntu-20.04 -u root` 进去写 `/etc/wsl.conf`（见下面"补建默认用户"那节），或迁移前就写好该文件（`--export` 会带上它）。

内存与 CPU 上限写在 `C:\Users\<你的用户名>\.wslconfig`（这个配置文件留在 C 盘没问题，和 vhdx 位置无关）：

```ini
[wsl2]
memory=8GB
processors=8
swap=4GB
```

改完必须 `wsl --shutdown` 再启动才生效。

### 3. 一次性环境脚本 `wsl-setup.sh`

放 WSL 的 `~/` 下，`bash wsl-setup.sh`。幂等，可重复跑：

```bash
#!/usr/bin/env bash
# WSL2 + Ubuntu 20.04：准备 4.19 内核的外部模块编译环境
# 用法：bash wsl-setup.sh
set -euo pipefail

info() { printf '\n\033[1;32m==> %s\033[0m\n' "$*"; }
die()  { printf '\n\033[1;31m[FAIL] %s\033[0m\n' "$*" >&2; exit 1; }

# 1) 版本检查：4.19 只能用 gcc 9
[ -r /etc/os-release ] || die "无法识别发行版"
. /etc/os-release
info "发行版：$PRETTY_NAME"
case "$VERSION_ID" in
  20.04) ;;
  22.04|24.04) echo "[WARN] $VERSION_ID 的 gcc >= 11，编 4.19 大概率报 -Wdangling-pointer，建议改用 20.04" ;;
  *) echo "[WARN] 未验证的版本：$VERSION_ID" ;;
esac

# 2) 不能在 Windows 盘上编译
case "$PWD" in
  /mnt/*) die "当前目录在 Windows 盘（$PWD）。源码请放 WSL 自己的 ext4 目录，例如 ~/lubancat" ;;
esac

# 3) 依赖
info "安装依赖（约 200 MB，5–10 分钟）"
sudo apt-get update
sudo apt-get install -y --no-install-recommends \
  build-essential git bc bison flex libssl-dev libelf-dev libncurses-dev \
  device-tree-compiler u-boot-tools rsync cpio kmod file \
  gcc-aarch64-linux-gnu python3 python-is-python3

# 4) 自检
info "自检"
for t in make gcc bc bison flex dtc rsync cpio file; do
  command -v "$t" >/dev/null 2>&1 || die "缺少命令：$t"
done
for t in aarch64-linux-gnu-gcc python; do
  command -v "$t" >/dev/null 2>&1 || die "缺少命令：$t（python 需要 python-is-python3）"
done

printf 'gcc        : %s\n' "$(gcc --version | head -1)"
printf 'cross gcc  : %s\n' "$(aarch64-linux-gnu-gcc --version | head -1)"
printf 'dtc        : %s\n' "$(dtc --version 2>&1 | head -1)"
printf 'python     : %s\n' "$(python --version 2>&1)"
printf 'CPU 核数   : %s\n' "$(nproc)"
printf '内存       : %s\n' "$(free -h | awk '/^Mem:/{print $2}')"
printf '磁盘剩余   : %s\n' "$(df -h "$HOME" | awk 'NR==2{print $4}')"

info "环境就绪。下一步：第 4 节 clone 内核源码"
```

### 4. 内核源码与准备

**源码事实**（2026-12-05 云上实测）：

| 项 | 值 |
|---|---|
| 仓库 | `https://github.com/LubanCat/kernel.git` |
| 分支 | `stable-4.19-rk356x`（HEAD `cc8a78b54`） |
| 云上工作树体积 | **8.2 G**（其中 `.git` 244 M，编译产物约 6.7 G，含 **12,930 个** `.o`/`.cmd`） |

所以**不要整包拷 8.2 G**，用 `git archive` 导一份"干净源码"——只含仓库里被跟踪的文件，没有 `.git`、没有编译产物：

```bash
# 云上执行（实测 42 秒生成，产物 241 MB）
cd /root/usercode/lubancat-driver
git -C kernel archive --format=tar.gz --prefix=kernel/ -o /root/kernel-src.tgz stable-4.19-rk356x
ls -lh /root/kernel-src.tgz          # -rw-r--r-- 241M
```

```bash
# WSL 里执行
mkdir -p ~/lubancat && cd ~/lubancat
scp root@8.148.180.123:/root/kernel-src.tgz .
tar -xzf kernel-src.tgz              # --prefix=kernel/ 会解出 kernel/ 目录
du -sh kernel                        # 约 1.3 G
ls kernel/arch/arm64/configs/lubancat2_defconfig    # 确认是这块板的 BSP
```

> 备选：WSL 能顺畅访问 GitHub 时可以直接 clone（`.git` 是浅克隆 244 M + 工作树 1.3 G ≈ 1.5 G，国内经常断）：
> `git clone --depth 1 -b stable-4.19-rk356x https://github.com/LubanCat/kernel.git kernel`
>
> 注意：`git archive` 出的包**不含**云上的 `.config` 和 `Module.symvers`，所以下面必须自己跑一次 `defconfig`；好处是干净、体积只有 241 M。

配置与编译：

```bash
# ① 生成 .config（干净源码必须做；用 git archive 的包就属于这种）
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- lubancat2_defconfig

# ② 只要编模块 → 快路径，3–5 分钟
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- modules_prepare

# ③ 还要 Image / dtb → 完整路径，20–40 分钟
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j"$(nproc)" Image dtbs modules
```

验收三条，缺一不可：

```bash
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- kernelrelease   # 必须输出 4.19.232
ls -l arch/arm64/boot/Image                                      # 存在（约 25M）
ls -l Module.symvers 2>/dev/null || echo "没有 Module.symvers（走 modules_prepare 的正常现象，见下）"
```

> **实测记录（2026-12-05，WSL2 Ubuntu 20.04 / gcc 9.4）**：`modules_prepare` 跑完最后一行是 `HOSTCC scripts/extract-cert`，紧接着 `make ... kernelrelease` 输出 **`4.19.232`**——这一步过了，就说明交叉工具链、`.config`、架构头文件全部就位，可以编模块了。

> **`modules_prepare` 不生成 `Module.symvers`**，之后编外部模块会出现
> `WARNING: Symbol version dump ./Module.symvers is missing; modules will have no dependencies and modversions.`
> 本板内核 `CONFIG_MODVERSIONS` 是 **off**（第十一章实测），不校验 CRC，所以这条警告**可以忽略**。要彻底消掉就跑第 ③ 步。

### 5. 第一个模块：`hello.ko`

目录结构：

```text
~/lubancat/hello/
├── hello.c
├── Makefile
└── build-ko.sh     （可选，见下）
```

`hello.c`：

```c
#include <linux/module.h>
#include <linux/kernel.h>

static int __init hello_init(void)
{
	pr_info("hello: loaded, vermagic matching is the key\n");
	return 0;
}

static void __exit hello_exit(void)
{
	pr_info("hello: unloaded\n");
}

module_init(hello_init);
module_exit(hello_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("lubancat");
MODULE_DESCRIPTION("first out-of-tree module");
```

`Makefile`（**注意：缩进必须是 Tab**）：

```make
obj-m += hello.o

KDIR          ?= $(HOME)/lubancat/kernel
ARCH          ?= arm64
CROSS_COMPILE ?= aarch64-linux-gnu-

all:
	$(MAKE) -C $(KDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) M=$(CURDIR) modules

clean:
	$(MAKE) -C $(KDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) M=$(CURDIR) clean
```

`build-ko.sh`（在模块目录里跑，省得每次敲长命令）：

```bash
#!/usr/bin/env bash
# 用法：bash build-ko.sh
set -euo pipefail

KDIR="${KDIR:-$HOME/lubancat/kernel}"
ARCH=arm64
CROSS=aarch64-linux-gnu-

[ -f "$KDIR/Makefile" ] || { echo "KDIR 不对：$KDIR"; exit 1; }
[ -f Makefile ]         || { echo "当前目录没有模块 Makefile"; exit 1; }

echo "KDIR = $KDIR"
make -C "$KDIR" ARCH=$ARCH CROSS_COMPILE=$CROSS M="$PWD" modules

echo
echo "=== 产物 ==="
ls -l ./*.ko
echo
echo "=== vermagic（必须与板上 uname -r 一致）==="
for k in ./*.ko; do
	printf '%s : ' "$k"
	modinfo "$k" | awk -F': *' '/^vermagic/{print $2}'
done
```

编译并核对：

```bash
cd ~/lubancat/hello
bash build-ko.sh
# 期望最后打印：hello.ko : 4.19.232 SMP mod_unload aarch64
```

> **实测通过（2026-12-05）**：WSL 里 `make` 输出 `CC [M] hello.o` → `MODPOST 1 modules` → `LD [M] hello.ko`，`modinfo` 的 vermagic 是 `4.19.232 SMP mod_unload aarch64`；`scp` 到板上后 `sudo insmod` 打印 `hello: loaded`、`sudo rmmod` 打印 `hello: unloaded`。**至此"WSL 编 → 推板 → insmod"整条链路打通**，阶段 1 的所有实验都可以在本地闭环。

### 6. WSL 特有的坑（按踩到的概率排序）

#### 6.1 在 `/mnt/c` 下编译

症状：编译奇慢（跨 DrvFs 每次 IO 都走 9P 协议）、`make: *** missing separator`、可执行位丢失、Git 报大量文件被改。

对策：**源码一律放 `~/`（ext4）**，需要给 Windows 看时用 `explorer.exe .` 打开目录，或拷一份到 `/mnt/c`。

#### 6.2 CRLF 换行

Windows 编辑器（记事本、未配置的 VS Code）保存的 `.sh` / `Makefile` / `.c` 会带 `\r`：

```console
$ ./build-ko.sh
bash: ./build-ko.sh: /usr/bin/env: bad interpreter: No such file or directory
$ make
Makefile:2: *** missing separator.  Stop.
```

对策：

```bash
sed -i 's/\r$//' build-ko.sh Makefile *.c      # 就地转 LF
file build-ko.sh | grep -q CRLF && echo 还有 CRLF

# 预防：Git 不做自动转换
git config --global core.autocrlf input
```

VS Code 连 WSL 时把文件编码设为 LF（`.vscode/settings.json` 里 `"files.eol": "\n"`）。

#### 6.3 内存不够，链接 `vmlinux` 被 OOM 杀

症状与云上一模一样：

```text
scripts/link-vmlinux.sh: line 101: ... Killed
make: *** [Makefile:1174: vmlinux] Error 137
```

对策（按顺序）：

```bash
# ① 降并行度
make ... -j4

# ② 加大 .wslconfig 的 memory（改完 wsl --shutdown）

# ③ 复刻云上的两招
sudo sysctl -w vm.swappiness=100
make ... KBUILD_LDFLAGS="--no-keep-memory --reduce-memory-overheads"
```

只编模块的话根本不会走到链接，不用管这条。

#### 6.4 WSL 的虚拟磁盘只增不减

`ext4.vhdx` 删了文件也不会自动缩小。内核树 + 产物约 **10–15 GB**，删源码后用：

```powershell
wsl --shutdown
diskpart
# diskpart> select vdisk file="C:\Users\<你>\AppData\Local\Packages\CanonicalGroupLimited.Ubuntu20.04onWindows_79rhkp1fndgsc\LocalState\ext4.vhdx"
# diskpart> compact vdisk
```

路径里的包名随发行版不同，`Get-ChildItem $env:LOCALAPPDATA\Packages -Filter *Ubuntu*` 先确认。

#### 6.5 时钟漂移

睡眠唤醒后 `make` 会报 `warning: Clock skew detected. Your build may be incomplete.`。

```bash
sudo hwclock -s          # 从 RTC 同步；不行就 wsl --shutdown 重启
```

#### 6.6 产物怎么到板子：四条路线（Windows 与板子同局域网时最简单）

WSL2 是 NAT：**板子主动连不进来**，但**出站不受影响**——所以 WSL 可以直接 `scp` 推给板子。按成本排序：

| 路线 | 命令 | 评价 |
|---|---|---|
| **① WSL 直推板子**（首选） | WSL 里 `scp hello.ko cat@192.168.1.x:/tmp/` | 一条命令，最快；NAT 只挡入站 |
| **② 经 Windows 中转** | WSL `cp` 到 `/mnt/c/…` → PowerShell `scp .\hello.ko cat@192.168.1.x:/tmp/` | Windows 自带 `scp.exe`（`C:\Windows\System32\OpenSSH\`），不用装任何东西 |
| ③ 云主机中转（兜底） | WSL → 云 → 板子 | 依赖云在线；云有公网 IP 时最稳 |
| ④ U 盘 / `explorer.exe .` | 拖文件 | 永远可行，最土 |

先验证 ① 通不通：

```bash
# WSL 里
ip route | head -3
ping -c 2 192.168.1.x
nc -vz 192.168.1.x 22                 # 或 ssh -o BatchMode=yes cat@192.168.1.x true
```

不通再退到 ②。

**WSL → Windows 的三种搬法**：

```bash
cp hello.ko /mnt/c/Users/<你的用户名>/Desktop/    # 直接写 Windows 盘（KB 级文件，速度无所谓）
explorer.exe .                                    # 用资源管理器打开当前 WSL 目录
```

Windows 端也可以在资源管理器地址栏直接输入：`\\wsl$\Ubuntu-20.04\home\<用户>\lubancat\hello\`。

**Windows → 板子**（PowerShell，OpenSSH 客户端是系统自带的）：

```powershell
scp .\hello.ko cat@192.168.1.x:/tmp/
# 图形界面：WinSCP / MobaXterm（本项目已用 MobaXterm 登板）
```

> ⚠️ **高频坑**：新版 OpenSSH（9.x）的 `scp` 默认走 SFTP 协议，老版 Debian 10 若没装 `openssh-sftp-server`，会报
> `subsystem request failed`。两种解法：板子上 `sudo apt install openssh-sftp-server`，或命令加 `-O` 强制旧协议：`scp -O hello.ko cat@192.168.1.x:/tmp/`。

> 传完核对一遍，别拿半截文件去 `insmod`：
>
> ```bash
> sha256sum hello.ko            # WSL 或 Windows 侧
> sha256sum /tmp/hello.ko       # 板上
> ```

#### 6.7 别把 WSL 里的 `localhost:22` 当成板子

Windows 自带的 OpenSSH Server 或 Docker Desktop 可能占着 22 端口。WSL 里起 sshd 要换端口（`/etc/ssh/sshd_config` 改 `Port 2222`），否则 `ssh localhost` 连到的是 Windows。

### 7. 常见报错对照表

| 报错 | 根因 | 处理 |
|---|---|---|
| `/usr/bin/env: 'python': No such file` | 4.19 的脚本写死 `python` | `sudo apt install python-is-python3` |
| `error, forbidden warning: list.h:63` / `-Wdangling-pointer` | gcc ≥ 12 对 4.19 的合法写法误报，而内核"警告即错误" | 换 Ubuntu 20.04（gcc 9.4），或 `make gcc-9` 指定 |
| `init/Kconfig:17: syntax error` | 同上，缺 `python` 时 kconfig 解析异常 | 先解决 `python` |
| `fatal error: openssl/ssl.h` | 缺 libssl | `sudo apt install libssl-dev` |
| `fatal error: gelf.h` | 缺 libelf | `sudo apt install libelf-dev` |
| `fatal error: curses.h` | 缺 ncurses | `sudo apt install libncurses-dev` |
| `make: *** No rule to make target 'lubancat2_defconfig'` | 源码不是这块板的 BSP，或分支不对 | `git branch -a`；本板该文件在 `arch/arm64/configs/` |
| `ERROR: Kernel configuration is invalid` | 没先 `defconfig`，或 `.config` 被清 | 重跑 `lubancat2_defconfig` |
| `Killed` + `Error 137` | 链接阶段 OOM | 见 6.3 |
| `modpost: missing MODULE_LICENSE()` | 源码没保存 / 真没写 `MODULE_LICENSE` | 保存后 `make clean && make`；确认日志里有 `CC [M] hello.o` |
| `insmod: ERROR: could not insert module: Invalid module format` | **vermagic 不匹配**（内核版本或 config 不同） | `modinfo hello.ko \| grep vermagic` 对比板上 `uname -r` |
| `insmod: ERROR: could not insert module: Unknown symbol in module` | 依赖的模块没先加载，或符号没 `EXPORT_SYMBOL` | `dmesg \| tail` 看是哪个符号；先 `insmod` 依赖 |
| `bash: ./x.sh: /usr/bin/env: bad interpreter` | CRLF | 见 6.2 |
| `Makefile:2: *** missing separator` | 用了空格缩进（必须 Tab），或 CRLF | 见 6.2 |
| `rmmod: ERROR: Module xxx is not currently loaded` | `rmmod` 只接模块名，不接 `.ko` 路径 | `sudo rmmod hello` |
| `Operation not permitted`（rmmod） | 没加 `sudo` | `sudo rmmod hello` |
| `warning: Clock skew detected` | WSL 睡眠后时间跳变 | 见 6.5 |

### 8. 从零到 `.ko` 的完整时序（照着抄）

```bash
# ① Windows PowerShell（管理员）
wsl --install -d Ubuntu-20.04 && wsl --set-default-version 2

# ② WSL 内
bash wsl-setup.sh                                   # 装依赖 + 自检
mkdir -p ~/lubancat && cd ~/lubancat
git clone -b stable-4.19-rk356x <云上仓库地址> kernel  # 或 tar 包解压
cd kernel
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- lubancat2_defconfig
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- modules_prepare
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- kernelrelease     # 4.19.232

# ③ 写模块
mkdir -p ~/lubancat/hello && cd ~/lubancat/hello
#（写入 hello.c、Makefile）
bash build-ko.sh                                    # 产出 hello.ko
modinfo hello.ko | grep vermagic                    # 4.19.232 SMP mod_unload aarch64

# ④ 上板（WSL 直推；推不动就拷到 Windows 再推）
scp hello.ko cat@192.168.1.x:/tmp/
sha256sum hello.ko                                  # 记下，板上核对
# 板上：
#   sha256sum /tmp/hello.ko
#   sudo insmod /tmp/hello.ko
#   dmesg | tail -3        → hello: loaded ...
#   sudo rmmod hello
#   dmesg | tail -3        → hello: unloaded
```

### 9. 与云主机的对照（什么时候切回云）

| 事项 | 云主机 + Docker | WSL2 |
|---|---|---|
| `Image` 产物 | `arch/arm64/boot/Image`（25M，实测） | 同左 |
| 内核 release | 4.19.232 | 4.19.232（必须一致） |
| 产物到板子 | 板子直接 `scp` 拉 | WSL 主动推（`scp hello.ko cat@板IP:/tmp/`） |
| 断点续编 | 容器常驻（`-dit`） | WSL 常驻，直接续 |
| 出事影响 | 云主机磁盘满（第九章第 6 节） | Windows C 盘被 VHDX 吃掉 |

**经验**：只要产物还要上板，云主机那条路就少一个环节；WSL 更适合"写代码 + 编模块 + 本地反复试"的热循环。

### 10. 用 VS Code 看 WSL 里的内核代码

**能，而且这是 WSL 方案最舒服的部分**：编辑器界面留在 Windows，文件读写、编译、语言服务全在 WSL 里跑，打开近 10 万文件（本项目源码实测 **96,638 个文件 / 6,101 个目录 / 8.2G**）的内核树几乎瞬间完成。

#### 10.1 装什么

| 装在哪 | 扩展 | 说明 |
|---|---|---|
| **Windows 侧** | **WSL**（`ms-vscode-remote.remote-wsl`） | 必需项，只装这一个 |
| **WSL 侧**（远程） | C/C++（`ms-vscode.cpptools`），或 clangd | 扩展面板里点 "Install in WSL: Ubuntu-20.04" |

⚠️ C/C++ 扩展装在 Windows 侧**对 WSL 文件不生效**——Remote 场景下扩展必须装在远端，和第十三章第 6 节云主机那条一模一样。

**怎么确认装对了**（踩过，按按钮文字判断最快）：

| 扩展面板里的按钮 | 含义 | 该做什么 |
|---|---|---|
| **Install in WSL: Ubuntu-20.04** | 还没装到 WSL | 点它 |
| `Install`（没有 WSL 字样） | 只会装到 Windows 侧 | 别点，改点上面那个 |
| `Disable` + 上面另有一行 "Install in WSL" | 已经装到 Windows 侧了 | **必须再点一次 "Install in WSL"** |
| `Disable`，且分组在 "WSL: Ubuntu-20.04" 下 | ✅ 已装到 WSL | 不用动了 |

命令行验证（比看按钮可靠）：

```bash
code --list-extensions | grep -i cpp     # 必须出现 ms-vscode.cpptools
```

> **装之前搜不到 `C/C++: Select IntelliSense Configuration` 是正常现象**：这个命令由扩展注册，扩展不在当前窗口就没有。2026-12-05 实际卡在这里——命令面板搜不到，误以为是 VS Code 版本问题，其实是扩展只装在 Windows 侧。装好后 `Developer: Reload Window` 一次即可。

#### 10.2 三种打开方式

```bash
# ① 最常用：WSL 终端里
cd ~/lubancat && code .
```

> ⚠️ **必须开 `~/lubancat`，不能开 `~/lubancat/kernel`**：`c_cpp_properties.json` 里的路径是 `${workspaceFolder}/kernel/include`，工作区一旦定在 `kernel/` 里，它就变成 `kernel/kernel/include`，全部失效，F12 直接不动。

② VS Code 左下角的绿色 `><` → "Connect to WSL" → Open Folder
③ `Ctrl+Shift+P` → `WSL: Connect to WSL`

若提示 `code: command not found`（Windows 的 PATH 没被继承）：

```bash
export PATH="$PATH:/mnt/c/Users/<你的用户名>/AppData/Local/Programs/Microsoft VS Code/bin"
```

#### 10.3 千万不要用 `\\wsl$\...` 打开工作区

`\\wsl$` 能看文件，但代价很大：

| 问题 | 后果 |
|---|---|
| 走 9P 协议 | 打开内核树要几分钟，全文搜索极慢 |
| 扩展跑在 Windows 侧 | 没有 `aarch64-linux-gnu-gcc`、没有 `make`，编译任务直接废 |
| 权限与符号链接 | Git 大量误报"文件被修改"，`ln -s` 失效 |
| 换行 | Windows 编辑器容易写出 CRLF（第 6.2 节的坑） |

`\\wsl$` 只适合"临时把某个文件拖出来"。

#### 10.4 推荐布局与多根工作区

```text
/home/<你>/lubancat/
├── kernel/            ← 内核源码
└── my_drivers/        ← 自己写的驱动
```

VS Code 里 `File → Add Folder to Workspace` 把两个都加进去，`Save Workspace As…` 存成 `lubancat.code-workspace`。这样 F12 从驱动跳到内核头文件不用切窗口。

#### 10.5 C/C++ 配置直接沿用第十三章第 6 节那份

那份 `c_cpp_properties.json` 的 `includePath` 前缀是 `${workspaceFolder}/kernel/...`，只要 WSL 里保持"`kernel/` 与 `my_drivers/` 同级"，**原样可用**。三个关键项别漏：`arch/arm64/include`、`defines: __KERNEL__`、`forcedInclude: autoconf.h`（`kernel/include/generated/autoconf.h` 存在的前提是编过一次内核）。

> **只有一份 configuration 时，不需要执行 `C/C++: Select IntelliSense Configuration`**。那个命令是用来在多份配置间切换的；只写了一份，扩展默认就用它。2026-12-05 实测：装好扩展 + 建好这份文件 + `Reload Window`，F12 直接可用，全程没点过那个命令。

#### 10.6 必调的两个性能项

> 这两项是"开着 VS Code 不误报"的最低要求；**WSL 的内存/CPU 上限、以及怎么不让它把 Windows 拖卡，见 10.10**。

**（1）inotify 上限**——最容易踩的一个。内核树约 **9.7 万**文件，WSL 默认 watch 数不够（常见 8192/65536），VS Code 会弹：

```text
ENOSPC: System limit for number of file watchers reached
```

```bash
sudo tee /etc/sysctl.d/99-vscode.conf >/dev/null <<'EOF'
fs.inotify.max_user_watches=524288
fs.inotify.max_user_instances=8192
EOF
sudo sysctl --system
```

> 参考值：本项目云主机实测只有 **12047**（`sysctl fs.inotify.max_user_watches`），在云上开整棵内核树同样会撞这个限制。

**（2）排除构建产物**——否则搜索会被 `.o`、`.cmd` 淹没，`Ctrl+Shift+F` 一条 `struct cdev` 能翻出几百条噪声。

#### 10.7 一份可直接用的 `.vscode/settings.json`

放在**工作区根**（`~/lubancat/.vscode/settings.json`）。这是**唯一一份**：10.10 讲的资源策略已经合并进来，不要再另存一份。

```json
{
  "files.eol": "\n",
  "files.trimTrailingWhitespace": true,
  "files.insertFinalNewline": true,

  "C_Cpp.intelliSenseEngine": "Tag Parser",
  "C_Cpp.intelliSenseCacheSize": 0,
  "C_Cpp.errorSquiggles": "disabled",
  "C_Cpp.hover": "disabled",

  "files.watcherExclude": {
    "**/kernel/**": true,
    "**/kernel-src.tgz": true,
    "**/*.o": true,
    "**/*.cmd": true,
    "**/.tmp_versions": true,
    "**/.git/objects/**": true
  },
  "search.exclude": {
    "**/Documentation": true,
    "**/*.o": true,
    "**/*.ko": true,
    "**/*.cmd": true,
    "**/*.mod": true,
    "**/*.mod.c": true,
    "**/.tmp_versions": true,
    "**/modules.order": true,
    "**/Module.symvers": true,
    "**/*.dtb": true,
    "**/*.dtbo": true,
    "**/kernel-src.tgz": true,
    "**/.git": true
  },
  "editor.largeFileOptimizations": true
}
```

两个 `C_Cpp` 开头的键是**为省内存**特意加的，理由见 **10.10 第 ② 条**：`Tag Parser` 不建持久索引，`intelliSenseCacheSize: 0` 关掉 `.vscode/ipch` 缓存。代价是 F12 精度下降，换来的是 Windows 侧不被索引吃掉内存。

#### 10.8 F12 跳转的现实预期

4.19 的内核树里**没有** `scripts/clang-tools/gen_compile_commands.py`（本项目云上源码实测，该目录不存在），所以拿不到 `compile_commands.json`。三条现实路线：

| 方案 | 效果 | 代价 |
|---|---|---|
| `c_cpp_properties.json`（10.5） | 头文件、结构体、宏都能跳 | 少数重载函数跳不准 |
| `universal-ctags` | 最省内存，按符号跳 | 不解析宏内部；要生成一个巨型 `tags` 文件 |
| `bear -- make` + clangd | 最准，能全局搜符号 | 要先全量编一遍；clangd 常驻 1–2 GB |

**默认只走第一条**（`c_cpp_properties.json` + Tag Parser），后两条是"以后确实需要更强跳转时"的升级路线，代价与 10.10 的取舍表一致——**现在不建任何索引**。

**验收（2026-12-05 实测通过）**：

打开 `kernel/fs/char_dev.c`，`Ctrl`+点击 `cdev_init` → 跳到 `kernel/include/linux/cdev.h`；`#include <linux/module.h>` 无红色波浪线。**出现这个结果就说明 Tag Parser 在正常工作，不必再去折腾索引。**

⚠️ 配套 `settings.json`（10.7）里关掉了 `C_Cpp.hover` 与 `C_Cpp.autocomplete`：悬停不显示函数签名、输入时不弹补全。**这是为省内存故意关的，不是坏了**；想临时看签名就 `F12` 跳过去。

> 真需要 ctags 时（例如在 4 核小机器上只想按符号跳）：
>
> ```bash
> sudo apt install universal-ctags
> cd ~/lubancat/kernel && ctags -R --languages=C,Asm --exclude=Documentation .
> ```
>
> 代价：生成几百万行的 `tags`；还要在 `settings.json` 里补 `"files.watcherExclude": {"**/tags": true}`，否则每次重建 tags 都会触发一轮全树重扫。

#### 10.9 和"云上 Remote-SSH"的关系

同一套用法，只是 Host 不同，两边可以并存：

| | Remote-SSH（云） | Remote-WSL（本机） |
|---|---|---|
| 连接对象 | `root@8.148.180.123` | 本地 WSL 发行版 |
| 依赖网络 | 要 | 不要 |
| 打开大目录 | 看带宽 | 几乎瞬间 |
| 扩展装在 | "Install in SSH: aliyun-dev" | "Install in WSL: Ubuntu-20.04" |
| 产物到板子 | 板子自己来拉 | WSL 主动推（6.6 节） |

> 一句话：**看代码用 Remote-WSL 最舒服，编译产物要上板时 WSL 直接 `scp` 推，云主机只在"人不在家 / 板子不在同一局域网"时才必需。**

#### 10.10 资源分配：别让 WSL 把 Windows 拖卡

**本机事实（2026-12-05 实测）**：

| 项 | 值 |
|---|---|
| CPU | Intel Core Ultra 5 125H，**18 逻辑核**（4P+8E+2LPE） |
| 内存 | **16 GB**（由 `Commit Limit` 19.16 GB ≈ 16 GB + 3 GB 页面文件推算；WMI 被拒时这是可行的旁路） |
| 磁盘 | C: 300 G 剩 **146 G**；D: 623.6 G 剩 **613 G**（vhdx 已搬 D 盘） |
| WSL | 3.0.5.0，**`.wslconfig` 不存在 = 全默认** |
| 当时占用 | `Code.exe` 合计 447 MB；`VmmemWSL` 会随编译和使用一直涨 |

默认配置的问题很具体：**WSL 能用多少就用多少，且用完不还**——`VmmemWSL` 涨到 6–8 GB 后即使闲置也不撒手，Windows 侧只剩 5 GB 以下可用，VS Code、浏览器一起就卡。所以这台机器必须显式限死。

**① `.wslconfig`（`C:\Users\lilianglong\.wslconfig`）**

```ini
[wsl2]
memory=6GB
processors=8
swap=4GB

[experimental]
autoMemoryReclaim=gradual
sparseVhd=true
```

按物理内存选：

| 物理内存 | `memory=` | `processors=` |
|---|---|---|
| 16 GB（本机） | **6GB** | 8 |
| 32 GB | 10GB | 8 |
| 64 GB | 12GB | 10 |

三项原则：

- **`processors` 别给满 18**，留 10 个给 Windows。编模块是几秒的事，8 核足够；编内核时用 `-j6` 而不是 `-j18`。
- **`memory` 不超过物理内存的 60%**，Windows 侧还要跑 VS Code、浏览器、杀软。
- **`autoMemoryReclaim=gradual` 是关键**：WSL 闲置后主动把缓存还给 Windows，否则 `VmmemWSL` 只涨不降。
- 不同小版本认的段不一样：若 `wsl --version` 较新而这两行不生效，把它们从 `[experimental]` 挪到 `[wsl2]` 段。

改完**必须** `wsl --shutdown`（VS Code 的 WSL 连接会断开，重新打开即可）。

**② VS Code：三个"符号源"一个都不开**

“不要把过程符号加进 VS Code”落地就是这三样，全部放弃：

| 符号来源 | 产物 | 策略 |
|---|---|---|
| C/C++ 的 IntelliSense 浏览库 + 预编译缓存 | `.vscode/ipch/`（能长到几 GB，持续重写磁盘） | 改 **Tag Parser** + `intelliSenseCacheSize: 0` |
| clangd 的后台索引 | 常驻内存 1–2 GB | **不装 clangd**（理由见 10.8） |
| ctags 的 `tags` 文件 | 一个巨型索引文件 | **不跑 `ctags -R`** |

`~/lubancat/.vscode/settings.json` 的**完整内容见 10.7**（本节结论已合并进那一份，不再另存）。四条解释：

1. **`"C_Cpp.intelliSenseEngine": "Tag Parser"`** —— cpptools 的旧“模糊”引擎，**不建持久索引、不吃内存**，F12 与跳头文件仍可用，精度不如完整 IntelliSense。这是"要流畅"必须付的代价。
2. **`"C_Cpp.intelliSenseCacheSize": 0`** —— 关掉 `.vscode/ipch`，这就是最典型的"过程符号"。顺手清掉已有的：`rm -rf ~/lubancat/.vscode/ipch`。
3. **`files.watcherExclude` 排除整个 `kernel/`** —— 内核树只读不改，没必要监听 9.6 万个文件；这条对流畅度提升最明显（省掉 inotify 与 9P 的 IO）。代价是改内核源码不会自动刷新。
4. **`search.exclude` 只排产物和 `Documentation/`**，别把整个 `kernel/` 排掉，否则 `Ctrl+Shift+F` 搜不到代码。

**③ 不建索引也能读得舒服**

| 想做什么 | 快捷键 | 说明 |
|---|---|---|
| 按文件名跳 | `Ctrl+P` | 最快，日常比符号跳更常用 |
| 当前文件的符号 | `Ctrl+Shift+O` | Tag Parser 提供，即时、轻量 |
| 全文搜 | `Ctrl+Shift+F` | VS Code 自带 ripgrep，按需扫、不常驻 |
| 跳到定义 | `F12` | Tag Parser 版；不准时退化为全文搜函数名 |

**④ Windows 侧两件小事**

- **Defender 排除 `D:\wsl`**：安全中心 → 病毒和威胁防护 → 排除项 → 添加文件夹。vhdx 被实时扫描时，WSL 里每次编译 IO 都多绕一圈。
- **不用就 `wsl --shutdown`**：关 VS Code 窗口**不会**回收 WSL 内存，`VmmemWSL` 还在。

**⑤ 验收数字**

```bash
# WSL 里
free -h            # total ≈ 设的 memory（6GB 时约 5.7Gi）
nproc              # 应等于 processors（8）
code --status      # 看扩展宿主/渲染进程内存
```

Windows 任务管理器：`VmmemWSL` 应在 1–2 GB 上下浮动且闲置会降，`Code.exe` 合计 400–700 MB。超出太多就是 `.wslconfig` 没生效（复查是否忘了 `wsl --shutdown`）。

---

## 十六、 设备树与 overlay 上板（阶段 2）

> 时间：2026-12-05。目标是大纲 **2.2.12 的实验 2/3**（新建一个节点、把 i2c3 的 `status` 改 `okay`）。
> 环境：板端 4.19.232，`/boot` 是独立分区 `mmcblk0p2`（124 M，剩 76 M），overlay 由 **U-Boot** 在启动时应用。
> 格式沿用第十章：**只记实际踩到的与高风险未踩的**，正确步骤不在此重复——机制见大纲 2.2.9，命令见大纲 2.2.12。

### 1. 最贵的一次误判：configfs 在这块板上根本不存在 【踩过】

```console
$ sudo mkdir -p /sys/kernel/config/device-tree/overlays/lab
mkdir: cannot create directory '/sys/kernel/config/device-tree': Operation not permitted
```

排查按实际顺序走了三步：

1. **先怀疑权限** → `sudo -i` 进去再试，仍然 EPERM。注意措辞是 `Operation not permitted` 而不是 `Permission denied`，加 sudo 也没用，这已经不像权限问题了；
2. **再怀疑配置项** → `/boot/config-4.19.232` 里 `CONFIG_OF_OVERLAY=y`、`CONFIG_CONFIGFS_FS=y`，两个都开着，看起来"该有的都有"；
3. **最后翻源码** → 云上 `kernel/drivers/of/Makefile` 里只有 `obj-$(CONFIG_OF_OVERLAY) += overlay.o`，`ls drivers/of/` 里**没有 `configfs.c`**。

**根因**：`/sys/kernel/config/device-tree/` 这套运行时接口是 **v4.20** 才进主线的。4.19 的 `CONFIG_OF_OVERLAY=y` 只代表内核"能应用"overlay（U-Boot 阶段或 `of_overlay_fdt_apply()`），**不代表**存在这个用户态入口。

三条比结论更值钱的教训：

- **"配置项 =y" ≠ "接口存在"**。配置只说明代码编进去了，说明不了它在哪个文件系统里挂了什么入口。
- 判断某个 sysfs/configfs 路径该不该存在，最快的办法是去源码 `ls` 对应目录，比翻 Kconfig、翻文档快一个数量级。
- `EPERM` 与 `EACCES` 要分清：`Permission denied` 是权限；`Operation not permitted` 常常是**内核根本不支持这个操作**。

**正确做法**：全部改 uEnv 路线（大纲 2.2.9 第 2 种）。代价是每轮一次 `reboot`，约 30 秒。

### 2. uEnv 的两个高危操作（一次就能毁掉启动） 【未踩·高危】

| 操作 | 后果 | 正确做法 |
|---|---|---|
| `echo 'dtoverlay=…' \| sudo tee /boot/uEnv/uEnvLubanCat2N-V3.txt`（**漏了 `-a`**） | `tee` 会把整个 uEnv **截断成这一行**，`bootargs` 等启动参数全丢，大概率开不了机 | 必带 `-a`；改前 `cp …{,.bak}`；改完 `cat` 从头看一遍 |
| `sudo sed -i 's\|^dtoverlay=/dtb/overlay/lab_hello.dtbo\|#&\|' …` 少一个字符 | `sed` **静默不替换**（找不到就不改，不报错），重启后依旧生效，人会误以为"注释没用/overlay 卸不掉" | 改完必须复查：`grep -vE '^[[:space:]]*#' … \| grep dtoverlay`，为空才算真注释掉 |
| 文件末尾没有换行就用 `>>` 追加 | `dtoverlay=…` 粘到上一行末尾，变成一条无效的混合行 | `tail -3` 看行边界；必要时先 `printf '\n' >>` 再追加 |

**铁律**：改 uEnv 前 `cp` 一份 `.bak`；一次只改一行；改完 `cat` 校对。这条文件是启动路径上唯一"改错就开不了机"的东西。

### 3. 路径写错不会报错，只是"没生效" 【未踩·高危】

| 写法 | 实际结果 |
|---|---|
| `dtoverlay=/boot/dtb/overlay/x.dtbo` | 被拼成 `/boot/boot/dtb/…`，**找不到文件**（uEnv 里的路径相对 `/boot` 分区根） |
| `dtoverlay=/dtb/overlay/x.dtbo` | ✅ 正确 |
| `.dtbo` 只放在 `/tmp` | U-Boot 阶段还没有 Linux 的 `/tmp`，读不到 |
| 行首带 `#` | 被当注释，静默不生效 |

判据只有一条：重启后 `ls /proc/device-tree/<你的节点名>`，有就是生效了。

### 4. `/proc/device-tree` 的三次误读 【踩过】

| 看到的 | 当时以为 | 真相 |
|---|---|---|
| `ls /proc/device-tree/lab_hello` 打出 `compatible greeting magic-number name status` | "这不是我要的节点，好像出问题了" | `ls` 列出的是**属性名**，不是子节点。这些词就是属性，正好证明节点在 |
| `cat …/greeting` 输出和下一个提示符粘在同一行 | "属性值后面有怪字符" | 字符串属性**不带结尾换行**，`cat` 后跟一个 `echo` 就正常 |
| `hexdump -C …/magic-number` 显示 `00 00 12 34` | "我写的是 0x1234，怎么不对" | 数值属性是**大端**存储，`00 00 12 34` 就是 `0x1234` |

> 这三条判据的完整说明在大纲 **2.2.12 实验 2** 的"三条经验"，此处只在"为什么会误读"这一层记录，不重复方法。

### 5. `dtc` 的两个"没输出" 【踩过】

| 命令 | 现象 | 根因 |
|---|---|---|
| `dtc -I dtb -o dts merge.dtb` | 屏幕空白，目录里却多出一个名叫 **`dts`** 的文件 | 小写 `-o` 是**输出文件名**，`-O` 才是输出格式，大小写敏感 |
| `dtc -I dtb -O dts merge.dtb 2>/dev/null` | 什么都没有，以为命令正常执行 | 真正的 `FATAL ERROR: Unable to parse input tree` 在 **stderr**，被 `2>/dev/null` 吞掉了 |
| `dtc -I dts -O dtb v3.dts` | `Error: …v3.dts:9.1-9 syntax error` | 真实板级 dts 第一行就是 `#include`，而 **dtc 不做 C 预处理**，得先 `cpp` 一遍（等价于 `make dtbs`） |

一句话：**调试期永远先别重定向**，让 stderr 打出来再决定要不要屏蔽。

### 6. 板上没有 `dtc` / `fdtget` 【踩过】

```console
$ fdtget -l /boot/rk-kernel.dtb /
-sh: fdtget: command not found
```

`dtc` / `fdtget` / `fdtdump` 都属 **`device-tree-compiler`**（不是 `u-boot-tools`），板上默认没装；`Debian 10` 已 EOL，`apt` 常报 404。稳妥办法是下 buster 的 arm64 单包（整个包 246 KB，只依赖 `libc6 (>= 2.17)`），装法见大纲 **2.2.8 路线 B**。

> 顺带一条：`hexdump` 在 `bsdmainutils` 包里，精简系统可能没有；`od -An -tx1` 是 coreutils 自带、一定有的替代。

### 7. 两个 overlay 并存时的一次虚惊 【踩过】

现象：实验 3 加上 `lab_i2c3` 之后，`/proc/device-tree/lab_hello` **还在**，一度以为"新的覆盖了旧的"或者"上一个坏了"。

真相：uEnv 里多行 `dtoverlay=` 是**按行序依次 `fdt apply`**，各自新建/修改自己的节点，**互不覆盖、可以并存**。判据是 `grep -vE '^[[:space:]]*#' … | grep dtoverlay` 看有几行、`/proc/device-tree` 里各自的目录是否都在。

顺序语义（后面的能引用前面新建的 label，反之不行）见大纲 **2.2.9 "多个 dtoverlay 的语义"**。

### 8. 改坏了怎么救（应急预案） 【未踩·高危，但必须背下来】

症状：`sudo reboot` 之后 SSH 上不去、`ping` 也不通。

1. **接串口**：`1500000 8N1，流控 None`（第一章那套参数），看是卡在 U-Boot 还是内核；
2. 能进 shell → `sudo cp /boot/uEnv/uEnvLubanCat2N-V3.txt.bak /boot/uEnv/uEnvLubanCat2N-V3.txt`，或只 `sed` 注释掉最近加的那一行，再 `reboot`；
3. 进不去 shell → 在 U-Boot 阶段停住，改 `bootargs` 或换一份 dtb 启动；
4. **全程不要动主 dtb**（`/boot/dtb/rk3568-lubancat-2n-v3.dtb`），这是最后一道保险。

### 9. 这一阶段的时间实际花在哪

1. **configfs 误判**（最久）——方向错了，后面所有尝试都是白费；
2. `/proc/device-tree` 的三次误读——每次都要重新怀疑"overlay 是不是没生效"；
3. `dtc -o` / `-O` 大小写——一个字母，排查半小时；
4. **重启节奏**——每轮 30 秒，且必须真的重启（`cat /proc/uptime` 应只有几十秒），否则验证的是旧树。

> 结论：阶段 2 的难点不在语法，而在**验证手段**。语法错了 dtc 会骂你；生效与否只能靠重启 + `/proc/device-tree` 两点确认。所以大纲 2.2.9 才补了 `fdtoverlay` 主机侧离线验证——把"每改一次就重启"降级成"确认无误后再重启一次"。

---

## 十七、 在 WSL 里直接提交并推送 GitHub

> 2026-12-06 打通。本章是**当前主流程**；第十二章那套"云上编辑 + Windows 推送"降为备选（人在别处、或只想在 Windows 上操作时用）。

### 1. 最终形态

```
Windows
 └─ Watt Toolkit（GitHub 加速：改 hosts 指向 127.0.0.1，自己在 443 上做本地反代）
      │
      └─ WSL（镜像网络模式，与 Windows 共享 localhost）
           ├─ ~/lubancat-repo/           ← git 仓库（clone 自 GitHub），只在这里改代码
           │    └─ code/my_drivers/0X_xxx/
           └─ ~/lubancat/kernel/         ← 内核源码树，只当 KDIR 用，永不进 git
```

三条纪律：

1. 代码只在 `~/lubancat-repo` 里改；`~/lubancat/kernel` 是编译依赖，不碰；
2. **提交和推送都在 WSL 里做**；**Windows 那份（`D:\AI\deepseek\lubancat`）只是浏览副本，不要求最新**——要看最新就在 WSL 里看，或在 Windows 上 `git pull` 一次。**绝不要在 Windows 副本上改文档/代码再指望它进库**：两侧会各写一份、然后分叉；
3. 网络完全依赖 Windows 上的 Watt Toolkit —— **它没开或加速没启用，WSL 立刻连不上**。

### 2. 坑一：`git clone` 报 `Connection refused`【踩过】

现象：

```text
$ git clone https://github.com/leelianglong/learning_lubancat_linux.git lubancat-repo
fatal: unable to access '...': Failed to connect to github.com port 443: Connection refused
```

诊断三连（在 WSL 里）：

```bash
getent hosts github.com          # → 127.0.0.1
curl -v -m 8 https://github.com  # → Trying 127.0.0.1:443 ... Connection refused
```

根因：**Watt Toolkit 把 GitHub 域名写进 Windows 的 hosts，指向 `127.0.0.1`**，再由它自己在 443 上做本地反向代理转发。而 WSL2 默认 NAT 模式下，`127.0.0.1` 是 **WSL 自己**，不是 Windows —— 于是 git 去连 WSL 本机的 443，那里没有服务。

判据：**`Connection refused` 而不是 `timeout`，几乎一定是解析到了本机**。先用 `getent hosts` 看一眼，不要一上来就怀疑防火墙。

顺便确认 Windows 侧确实有那把证书/那些 hosts 规则：

```powershell
Select-String "$env:WINDIR\System32\drivers\etc\hosts" -Pattern 'github'
# 会看到一大堆 127.0.0.1 github.com / api.github.com / raw.githubusercontent.com ...
```

> ⚠️ **不要为了 WSL 去删 Windows 的 hosts**：那些行是 Watt Toolkit 的加速机制，删了 Windows 那边也一起失效。要改的是 WSL 的网络模式。

### 3. 解法：打开 WSL 的镜像网络模式

编辑 `C:\Users\lilianglong\.wslconfig`（没有就新建）：

```ini
[wsl2]
memory=6GB
processors=8
swap=4GB
networkingMode=mirrored
dnsTunneling=true
autoProxy=true

[experimental]
autoMemoryReclaim=gradual
sparseVhd=true
```

| 参数 | 作用 |
|---|---|
| `networkingMode=mirrored` | WSL 与 Windows 共享网络栈，**localhost 互通**，这是关键 |
| `dnsTunneling=true` | DNS 走 Windows 解析器，因此能读到 hosts 里的 `127.0.0.1`，与镜像模式配合 |
| `autoProxy=true` | 若以后改用系统代理，WSL 自动继承 |
| `memory/processors` | 限住 `VmmemWSL`，16 GB 机器给 6 GB / 8 核（见纪实第十章 10.10） |

要求：**WSL ≥ 2.0.0 且 Windows 11 22H2 以上**。本机实测 `WSL 3.0.5.0 / Windows 10.0.26200`，满足。

改完**必须**完整重启：

```powershell
wsl --shutdown
```

重开 WSL 后验证：

```bash
ip route | head -3                 # 默认路由不再是 172.24.96.1，而是物理网卡
getent hosts github.com            # 仍是 127.0.0.1 —— 这是对的
curl -I -m 8 https://github.com    # 能握手；此时若报证书错误见下一节
```

### 4. 坑二：`SSL certificate problem: unable to get local issuer certificate`【踩过】

现象：

```text
curl: (60) SSL certificate problem: unable to get local issuer certificate
```

根因：本地反代用的是 **Watt Toolkit 自签的 CA**，它装进了 Windows 证书库，但 WSL 不认。

那把 CA 的指纹信息（用于确认没找错）：

| 项 | 值 |
|---|---|
| Subject | `C=CN, O=BeyondDimension, OU=Technical Department, CN=SteamTools Certificate` |
| 类型 | 自签根证书（在 `LocalMachine\Root`） |
| Thumbprint | `E450DD4DAEAE9CDD847CE6F121EAD57433C3D6E8` |
| 有效期至 | 2027-04-30 |

**① 从 Windows 导出成 PEM**（不需要手动操作证书管理器，一条命令）：

```powershell
$c = Get-ChildItem Cert:\LocalMachine\Root | Where-Object { $_.Subject -match 'SteamTools Certificate' } | Select-Object -First 1
$pem = "-----BEGIN CERTIFICATE-----`n" + [Convert]::ToBase64String($c.RawData, 'InsertLineBreaks') + "`n-----END CERTIFICATE-----`n"
[System.IO.File]::WriteAllText("C:\Users\lilianglong\watt-ca.crt", $pem, [System.Text.Encoding]::ASCII)
```

**② 先单独验证这把证书能解决问题**（WSL 里）：

```bash
curl --cacert /mnt/c/Users/lilianglong/watt-ca.crt -I -m 8 https://github.com
```

返回 `HTTP/2 200` 才继续；仍报 60 说明代理用的不是这把证书，用 `openssl s_client -connect 127.0.0.1:443 -servername github.com` 看真实 issuer。

**③ 装进系统信任库**：

```bash
sudo cp /mnt/c/Users/lilianglong/watt-ca.crt /usr/local/share/ca-certificates/watt-steamtools.crt
sudo update-ca-certificates          # 应打印 "1 added"
curl -I -m 8 https://github.com      # 现在应直接 200
```

两个细节：

- **后缀必须是 `.crt`**，`update-ca-certificates` 只扫这个后缀；内容仍是 PEM；
- 这把 CA 会在 **2027-04-30 过期**，Watt Toolkit 若换了新证书，症状会重现，按本节重做一次即可。

### 5. 坑三：HTTPS 推送不能用账号密码【踩过】

现象：

```text
remote: Invalid username or token. Password authentication is not supported for Git operations.
fatal: Authentication failed for 'https://github.com/leelianglong/learning_lubancat_linux.git/'
```

GitHub 早已禁止 HTTPS 密码认证，必须用 **PAT（Personal Access Token）**。两个最容易错的细节：

1. **用户名填账号名 `leelianglong`，不是邮箱**（填邮箱会直接被判无效）；
2. **密码栏粘贴 PAT**，输入时不回显。

创建 PAT：<https://github.com/settings/tokens> → Generate new token (classic) → 勾 **`repo`** → 生成后立刻复制（`ghp_` 开头，页面刷新即不可见）。也可用 Fine-grained token：只选 `learning_lubancat_linux` 仓库，权限 `Contents: Read and write`。

配置凭据缓存后推送：

```bash
git config --global credential.helper store      # 存到 ~/.git-credentials
cd ~/lubancat-repo && git push
# Username: leelianglong
# Password: <粘贴 PAT>
chmod 600 ~/.git-credentials                     # 明文文件，收紧权限
```

成功输出形如：

```text
To https://github.com/leelianglong/learning_lubancat_linux.git
   394fe85..a1b2c3d  main -> main
```

> 不要图省事把 token 写进 remote URL（`https://ghp_xxx@github.com/...`），它会留在 shell 历史和 `.git/config` 里。

### 6. 日常流程（固定五步）

```bash
# ① 开工前先拉（两边仓库都动过时尤其重要）
cd ~/lubancat-repo && git pull --rebase

# ② 改代码（只在 code/my_drivers/0X_xxx 下）

# ③ 编译验证
cd code/my_drivers/05_labdev && make
modinfo labdev.ko | grep vermagic        # 4.19.232 SMP mod_unload aarch64

# ④ 提交前先看要提交什么，确认没把产物带进去
cd ~/lubancat-repo && git status

# ⑤ 提交并推送
git add code/my_drivers/05_labdev/
git commit -m "feat(05_labdev): <改了什么>"
git push
```

首次在新环境 clone 时的一次性配置：

```bash
git config --global user.name  "lilianglong"
git config --global user.email "lilianglong@nudt.edu.cn"
git config --global core.autocrlf false
git config --global init.defaultBranch main
git config --global credential.helper store
```

### 7. 换机器 / 重装时的自检清单

按顺序过，任何一步不过就别往下走：

- [ ] Watt Toolkit 在 Windows 上运行，且 **GitHub 加速已启用**
- [ ] `wsl --version` ≥ 2.0.0，Windows ≥ 11 22H2
- [ ] `~/.wslconfig` 里有 `networkingMode=mirrored`，且**已经 `wsl --shutdown` 过一次**
- [ ] `getent hosts github.com` 返回 `127.0.0.1`（镜像模式生效的标志）
- [ ] `curl -I https://github.com` 返回 `HTTP/2 200`（证书已装）
- [ ] `git config --global --get credential.helper` 返回 `store`
- [ ] `git push` 不再问密码

### 8. 速查表

| 现象 | 根因 | 处理 |
|---|---|---|
| `Connection refused`（连 127.0.0.1:443） | WSL 用了 NAT，`127.0.0.1` 不是 Windows | `.wslconfig` 开 `networkingMode=mirrored` + `wsl --shutdown` |
| `SSL certificate problem` | 自签 CA 未装进 WSL | 导出 `SteamTools Certificate` → `update-ca-certificates` |
| `Invalid username or token` | 用了密码；或用户名填了邮箱 | 用 PAT；用户名填 `leelianglong` |
| `remote: Support for password authentication was removed` | 同上 | 同上 |
| 突然又连不上 | Watt Toolkit 被关掉 / 加速停用 | 重新打开并确认加速状态 |
| `/etc/resolv.conf` 指向 `10.255.255.254` | WSL 的 DNS 隧道，正常 | 不用改；镜像模式下它会读 Windows hosts |
| `git push` 卡住无响应 | 代理没在跑，TCP 半开 | Ctrl+C，检查 Watt Toolkit，再 `curl -I` 验证 |

### 9. 回退方案（镜像模式不可用时）

删掉 `networkingMode=mirrored` 回到 NAT，然后让 **WSL 自己解析**，绕开 Watt Toolkit：

```bash
sudo tee /etc/wsl.conf >/dev/null <<'EOF'
[network]
generateResolvConf = false
EOF

sudo rm -f /etc/resolv.conf
sudo tee /etc/resolv.conf >/dev/null <<'EOF'
nameserver 223.5.5.5
nameserver 8.8.8.8
EOF
```

`wsl --shutdown` 后重开，`getent hosts github.com` 应返回真实 IP。这条路**放弃 Watt Toolkit**，能不能连上看你的网络；连不上就再退到 SSH over 443：

```
# ~/.ssh/config
Host github.com
  HostName ssh.github.com
  Port 443
  User git
```

```bash
ssh -T git@github.com                                     # 出现 Hi leelianglong! 即通
git remote set-url origin git@github.com:leelianglong/learning_lubancat_linux.git
```


---

## 十八、 ESP-01S 从 40pin 的 3.3V 取电，把整个板子拖掉网（3.8）【踩过】

- **日期**：2026-12-17
- **阶段**：3.8 UART + ESP-01S，用户态回环已经通过，第一次接 ESP。
- **结论**：ESP-01S 不能从板子的 40pin 3.3V 排针取电；要独立 3.3V 电源，并且只共地。

### 1. 当时的接线

| ESP-01S 引脚 | 接到 |
|---|---|
| VCC | 40pin 针 1（3.3V） |
| EN / CH_PD | 40pin 针 17（3.3V） |
| GND | 40pin 针 6（GND） |
| TXD | 40pin 针 10（UART3_RX_M1） |
| RXD | 40pin 针 8（UART3_TX_M1） |

在接 ESP 之前，UART3_M1 启用、`/dev/ttyS3` 出现、8↔10 回环收到数据都已经验证通过。

### 2. 现象

接好线后 **SSH 立即断开**。SSH 连不上，改用本地/串口终端进去看：

```console
$ ip a
2: eth0: <NO-CARRIER,BROADCAST,MULTICAST,UP> mtu 1500 ... state DOWN ...
3: eth1: <NO-CARRIER,BROADCAST,MULTICAST,UP> ...
4: eth2: <NO-CARRIER,BROADCAST,MULTICAST,UP> ...
5: eth3: <NO-CARRIER,BROADCAST,MULTICAST,UP> ...
6: usb0: <NO-CARRIER,BROADCAST,MULTICAST,UP> ...
```

eth0~eth3、usb0 **全是 `NO-CARRIER`**，也没有 IPv4。能进 shell 说明系统还活着，但以太网物理链路掉了——不是 DHCP 租约过期，也不是 IP 变了。

### 3. 恢复

把 ESP-01S 的 **VCC 和 GND 从板子上断开**，给开发板重新上电，SSH 立刻恢复。

### 4. 根因

ESP-01S 的 VCC 接的是板子 40pin 的 3.3V 排针。ESP-01S 上电启动、特别是 WiFi 发射时峰值电流可达 300 mA 以上，**40pin 的 3.3V 排针不是拿来给 WiFi 模块供电的**：电流一大，3.3V 轨被拉低，轻则 PHY 掉 link（本次现象），重则 SoC 复位。EN 接针 17 虽然只是一个高电平输入，但也应该和 VCC 用同一路独立电源——不要把 ESP 的电源/使能脚接到板子的 3.3V 排针上。

> 这次没有用万用表测到电压跌落的具体数值；“接上就断网、只断开 ESP 的 VCC/GND 并重启板子就恢复”的对照已经足够说明问题。

### 5. 正确做法

- ESP-01S 用**独立 3.3V 电源**（≥300 mA，500 mA 更稳）：可调稳压源、5V + AMS1117-3.3 模块，或确认带载能力的 3.3V 电源；
- ESP 的 **VCC 和 EN/CH_PD 都接这路独立 3.3V**；RST 接 3.3V 或悬空；
- **GND 仍然要共地**：独立电源 GND ↔ ESP GND ↔ 40pin 针 6 GND；
- TX/RX 照旧交叉：ESP TX → 针 10（板 RX）；ESP RX → 针 8（板 TX）；
- 40pin 针 1 / 针 17 的 3.3V 在这套接线里**不要再用**；
- 上电前先量一下独立 3.3V 空载约 3.3V；接上 ESP 后若电压明显跌到 3.0V 以下，就是电源带不动，ESP 会重启、AT 无响应。

### 6. 教训

40pin 的 3.3V 只适合给上拉、几 mA 的小传感器（SSD1306、DHT11 这类）供电；**WiFi、蜂鸣器、电机类负载一律独立供电 + 共地**。另外，下次遇到 SSH 突然断、`ip a` 全部 `NO-CARRIER`，先怀疑“供电被拖垮/板子复位”，不要先在 DHCP 和 ssh 配置上绕圈。
