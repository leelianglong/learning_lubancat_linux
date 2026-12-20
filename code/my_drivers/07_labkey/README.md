# 07_labkey — 按键中断驱动

实验编号：**实验 8**（阶段 2.5 中断）→ **实验 9**（阶段 2.6 poll / 异步通知）。2026-12-20 同步：当前代码含 `/dev/labkey`、等待队列和 fasync。阶段 3.1 的真实按键 input 改造尚未在 HEAD 实现，不要在本文档期待 inputN。

## 硬件

| 项 | 值 |
|---|---|
| 信号脚 | **GPIO1_B0**，全局编号 **40** |
| 40pin 针位 | 信号 = **36**，GND = **34** |
| 电气配置 | 内部上拉（`pcfg_pull_up`），按下接 GND → 下降沿 |
| 极性 | `GPIO_ACTIVE_LOW`（低电平 = 按下） |

> 原计划用 GPIO3_C2 / 114，实测该脚已被系统占用（`debug/gpio` 显示 `gpio-114 ( |disable ) out hi`），故改用 B0。

## 依赖

| 依赖 | 说明 |
|---|---|
| 内核树 | `~/lubancat/kernel`（当前 `4.19.232-labserdev`），`Makefile` 里 `KDIR ?= $(HOME)/lubancat/kernel` |
| 交叉编译器 | `aarch64-linux-gnu-` |
| 设备树 overlay | `code/dts/lab_key.dts`，节点名 `lab-key`，`compatible = "lubancat,lab-key"` |
| 板上运行环境 | `gcc`（板端原生，用于编测试程序） |

## 文件

| 文件 | 作用 |
|---|---|
| `labkey.c` | 驱动本体：platform device + GPIO 中断 + 消抖 + `press_count` + `/dev/labkey` poll/fasync |
| `test_poll.c` / `test_sigio.c` | 板上用原生 gcc 编的 poll/SIGIO 测试程序 |
| `test_input.c` | 读 `/dev/input/eventN` 的通用测试程序（供 08_inkey 虚拟 input 使用；不表示 labkey 已接 input） |
| `Makefile` | 外部模块编译入口 |
| `README.md` | 本文件 |

## 编译与加载

```bash
# WSL 里编译
make
modinfo labkey.ko | grep vermagic        # 必须与板上 uname -r 相同（当前为 4.19.232-labserdev SMP mod_unload aarch64）

# 传到板上（/tmp 是 tmpfs，不要放那）
scp labkey.ko cat@<板IP>:/home/cat/lab/

# 板上
sudo rmmod labkey 2>/dev/null
sudo dmesg -C
sudo insmod /home/cat/lab/labkey.ko
dmesg | tail -2                          # labkey lab-key: probe ok: gpio40 irq=N
```

## 运行时接口

| 接口 | 说明 |
|---|---|
| `/sys/devices/platform/lab-key/press_count` | 消抖后的按键次数（只读） |
| `/dev/labkey` | misc 字符设备（0666）：阻塞 read、poll、O_NONBLOCK→EAGAIN、SIGIO |
| `/proc/interrupts` 里的 `lab-key` 行 | 原始硬件中断次数（会比 `press_count` 大） |
| `/proc/device-tree/lab-key/` | 设备树节点（节点名是连字符，label 才是 `lab_key`） |

## 消抖策略（别再简化成单个 msleep）

当前实现是三代迭代后的版本：

1. `msleep(20)` 后采样 —— 过滤抖动
2. `300 ms` 锁定期 —— 挡极短间隔的重复边沿
3. **等“稳定松开”**（连续 50 ms 高电平）—— 挡杜邦线回弹造成的二次触碰

实测：只做第 1 步时，一次触碰会计 2 次；只做 1+2 时，点 5 次会记成 8 次。详见大纲 **2.5.9** 的三代对比表。

## 文档对应

| 主题 | 大纲章节 | 纪实文档 |
|---|---|---|
| 中断、dts、消抖、`press_count` | **2.5**（实验 8，2.5.1–2.5.10） | 大纲 2.5.9 有实测 |
| poll / 阻塞读 / `fasync` | **2.6**（实验 9，2.6.1–2.6.10） | 大纲 2.6.9 有实测 |
| overlay 上板流程 | 2.2.9「标准上板动作」 | 第十六章 |

## 修改时注意

- 改 `labkey.c` 后，**大纲 2.5.4 / 2.6.4 里的示例代码要同步**，否则会出现“文档说 20 ms、代码是 50 ms”这类不一致
- 换引脚时要同时改三处：`code/dts/lab_key.dts` 的 `key-gpios`、`rockchip,pins`，以及本文档的硬件表
