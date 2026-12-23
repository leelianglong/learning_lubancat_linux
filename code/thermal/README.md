# thermal 目录：CPU 调频与热管理观测脚本

这里保存 2026-12-23 在 LubanCat-2N V3（RK3568，`4.19.232-labserdev`）上实际使用的两个 Bash 脚本。

| 文件 | 用途 |
|---|---|
| `thermal_inventory.sh` | 一次性只读检查 CPU 调频、温度区、trip 点、cooling device 的名称、范围和当前状态 |
| `thermal_sample.sh` | 在指定时长内周期读取温度、CPU 频率、governor、cooling 状态和 loadavg，打印可保存的时间序列 |

两个脚本都不向 `/sys`、`/proc` 写数据，也不修改 governor、频率、温度阈值或服务状态；它们只负责观测。CPU 负载由外部单独启动（本次实验用 `taskset` + `yes` + `timeout`），不在采样脚本内部。数据文件由运行命令里的 `tee` 写入，例如：

```bash
cd /home/cat/lab/thermal
./thermal_inventory.sh | tee inventory.txt
./thermal_sample.sh 30 | tee idle-30s.txt
```

注意区别：

- `thermal_inventory.sh` **不接收时长参数，只打印一次**。`./thermal_inventory.sh 30` 中的 `30` 会被忽略，不会采样 30 秒。
- `thermal_sample.sh` 的第一个参数是总采样秒数（默认 30），第二个参数是间隔秒数（默认 1）。它才会循环采样。

## `thermal_inventory.sh` 逐行说明

源文件的逻辑行如下（空行只用于排版）：

- **第 1 行** `#!/usr/bin/env bash`：指定用环境中的 Bash 解释本脚本。
- **第 2–3 行**：注释，说明这是只读清单，不改动 governor、trip 点、频率、电源或服务。
- **第 5 行** `set -u`：启用“未定义变量报错”。例如误把 `${1##*/...}` 写错会立即提示；它没有 `set -e`，因此某次读取失败不会让整份报告中止。
- **第 7–10 行** `section()`：定义输出分节标题的函数。`printf '\n===== %s =====\n' "$*"` 中，`\n` 是换行，`%s` 填入所有参数（`$*`），把 system/cpufreq 等区段分开。
- **第 12–16 行** `show_file()`：定义“标签: 值”的输出函数。第 14 行 `${1##*/}` 取路径最后一个 `/` 后的文件名作为标签；第 15 行 `cat "$1" 2>&1` 读取并同时显示错误，失败时用 `||` 补一句 `(unreadable or missing)`，避免一个不可读属性中断检查。
- **第 18 行**：打印 `system` 节标题。
- **第 19 行**：`date -Is` 输出带时区的 ISO 时间。
- **第 20 行**：`uname -r` 输出正在运行的内核版本，应与板端模块/构建树版本一致。
- **第 21 行**：读取 `/sys/devices/system/cpu/online`，确认哪些 CPU 在线（本板为 `0-3`）。
- **第 22 行**：读取 `/proc/loadavg`，记录运行队列/平均负载参考，不是瞬时 CPU 利用率。
- **第 23 行**：读取 `envmon` 的 systemd 状态，记录背景服务是否 active；`|| true` 防止 inactive 时脚本返回非零影响 `tee` 流程。
- **第 25 行**：打印 `cpufreq policies` 标题。
- **第 26 行** `for p in .../cpufreq/policy*`：遍历每个 cpufreq policy。本板只有一个 `policy0` 管理在线 CPU 0–3，不预设一定每核一个 policy。
- **第 27 行** `[ -d "$p" ] || continue`：若通配符没匹配到真实目录（例如某内核无 cpufreq），跳过该伪路径，不再尝试读它。
- **第 28 行**：打印当前 policy 目录名。
- **第 29–31 行**：枚举策略属性名：`scaling_driver`、`scaling_governor`、`scaling_available_governors`、`scaling_available_frequencies`、`scaling_min_freq`、`scaling_max_freq`、`scaling_cur_freq`。反斜杠只是 Bash 续行，不产生输出。
- **第 32 行**：用 `show_file` 打印 `$p/$f` 的值。当前驱动是 `cpufreq-dt`，governor 是 `ondemand`，可用频率为 408000～1992000 kHz 共九档，`scaling_cur_freq` 是采样瞬间当前频率。
- **第 33–34 行**：结束内层属性循环与外层 policy 循环。
- **第 36 行**：打印 `thermal zones` 标题。
- **第 37 行**：遍历 `/sys/class/thermal/thermal_zone*` 温度区。
- **第 38 行**：只处理真实存在的目录，防通配符无匹配。
- **第 39 行**：打印该温度区路径。
- **第 40 行**：读取 `type`，本板有 `soc-thermal` 和 `gpu-thermal`。
- **第 41 行**：读取 `temp`，单位是毫摄氏度（如 `45555` 表示 45.555 °C）。
- **第 43 行**：用通配 `trip_point_*_type` 找该温度区实际存在的 trip；不假设每个区都有三个 trip。
- **第 44 行**：只处理匹配到的真实文件，`gpu-thermal` 没有 trip 文件就跳过。
- **第 45–46 行**：从文件名提取编号。以 `.../trip_point_0_type` 为例，`${tf##*/trip_point_}` 去掉路径及前缀得到 `0_type`，再 `${index%_type}` 去掉 `_type` 得到 `0`。
- **第 47–48 行**：打印 `trip_point_<编号>_type` 并读取该 trip 的类型，例如 `passive` 或 `critical`。
- **第 49–50 行**：打印并读取同编号的 `trip_point_<编号>_temp`，单位同样为毫摄氏度；`soc-thermal` 本次为 75000/85000（两个 passive）、115000（critical）。
- **第 51–52 行**：结束 trip 循环与温度区循环。
- **第 54 行**：打印 `cooling devices` 标题。
- **第 55 行**：遍历 `/sys/class/thermal/cooling_device*`，这是热框架的降温执行部件。
- **第 56 行**：仅处理真实存在的 cooling 目录。
- **第 57 行**：打印 cooling device 路径。
- **第 58–59 行**：读取并显示 `type`、`max_state`、`cur_state`。`max_state` 是该设备支持的最高状态编号，不代表当前正在最大降温；`cur_state=0` 表示当前没有进入该冷却状态。本板有 `thermal-cpufreq-0`（max 7）和 `thermal-devfreq-0`（max 5），空闲与本次负载时均为 0。
- **第 60–61 行**：结束属性循环与 cooling 循环。

## `thermal_sample.sh` 逐行说明

- **第 1 行** `#!/usr/bin/env bash`：用 Bash 执行。
- **第 2 行**：注释和用法。用 `./thermal_sample.sh [seconds] [interval_seconds]`，不带参数默认采样 30 秒、间隔 1 秒。
- **第 3 行** `set -u`：未定义变量视为错误；同样不是 `set -e`，单次读文件失败不一定中断时间序列。
- **第 5–6 行** `duration="${1:-30}"`、`interval="${2:-1}"`：取位置参数；没有传时使用默认值。这里第一个位置参数是总时长，不是采样行数。
- **第 8–12 行**：参数校验。`[[ ... =~ ^[0-9]+$ ]]` 要求两个参数都只含十进制数字；`(( duration < 1 || interval < 1 ))` 排除 0；不合法则向 stderr 打印 usage 并 `exit 2`。`!` 把正则结果取反，`||` 是 shell 的“或者”。
- **第 14 行**：打印表头九列：本地时间、开机秒数、SOC 毫摄氏度、GPU 毫摄氏度、CPU kHz、governor、CPU cooling 当前状态、devfreq cooling 当前状态、1 分钟 loadavg。表头只打印一次。
- **第 16 行** `end=$((SECONDS + duration))`：`SECONDS` 是 Bash 自动递增的整数秒计数器；把“当前秒数+采样总时长”保存为结束时刻。
- **第 17 行** `while (( SECONDS < end ))`：当前时间小于结束时刻时继续循环，实现定时采样。
- **第 18 行**：`printf` 格式串有九个 `%s`，末尾 `\` 把多行合并成一条命令；输出一行空格分隔的九个值。
- **第 19 行**：`$(date -Is)` 取带时区的当前墙钟时间，是测试者对齐日志的时间依据。
- **第 20 行**：`cut -d' ' -f1 /proc/uptime` 取 uptime 第一列，单位秒；对比复位前后或采样是否连续时有用。本脚本中 uptime_s 与 timestamp 组合可识别时间跳变。
- **第 21 行**：读 `thermal_zone0/temp`，本板是 SOC 温度 m°C。
- **第 22 行**：读 `thermal_zone1/temp`，本板是 GPU 温度 m°C。
- **第 23 行**：读 `policy0/scaling_cur_freq`，单位 kHz。本板当前频率会随 ondemand 跳变，不能只看一个值推断热降频。
- **第 24 行**：读 `policy0/scaling_governor`，每行记录 governor，方便确认实验中没被改动。本板为 `ondemand`。
- **第 25 行**：读 `cooling_device0/cur_state`，本板是 `thermal-cpufreq-0` 的状态；0 表示尚未因热进入降频冷却。
- **第 26 行**：读 `cooling_device1/cur_state`，本板是 `thermal-devfreq-0` 的状态；0 表示未进入该状态。
- **第 27 行**：`cut -d' ' -f1 /proc/loadavg` 取第一列，即 1 分钟平均负载（已含运行与本轮采样开销，是带衰减的 EWMA，不是瞬时 CPU 百分比）。
- **第 28 行**：`sleep "$interval"` 等待下一个间隔。它按参数等待，实际采样周期还会加上读取九个文件、命令替换和 printf 的时间，所以常见行间隔约 1.03～1.06 秒而不是精确 1.000 秒；总循环按墙钟秒数结束。
- **第 29 行**：循环结束。脚本只负责输出，不自己写报告文件；使用 `| tee 文件名` 同时显示并保存。

## 读数要点

- 温度 `m°C` → °C 要除以 1000；频率 `kHz` → MHz 除以 1000。频率档位、温度和 cooling 状态要结合看。
- `ondemand` 在低负载也会因短暂后台活动升频，本板空闲基线曾在 1.104～1.992 GHz 间波动且 cooling 为 0；所以“频率高”本身不等于“热降频”。热降频要看温度接近 trip 后 cooling 状态是否变为非 0、可用频率是否被限。
- `cooling_device*.cur_state=0` 是“未进入热 mitigation 状态”；它不表示 CPU 当前频率低，也不表示 governor 没在调频。
- 本次实验用外部命令制造 CPU 负载，单核 `taskset -c 0 yes`、四核每核一个 `yes` 并用 `timeout` 限制，采样脚本本身不制造负载。