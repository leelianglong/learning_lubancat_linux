[← 分章目录](00-导读与总纲.md) · [文档总导航](../README.md)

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
