[← 分章目录](00-导读.md) · [文档总导航](../README.md)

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

