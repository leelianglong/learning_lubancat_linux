# envmon — LubanCat-2N WiFi 环境监测终端（阶段 5）

> 2026-12-19 在 LubanCat-2N V3 上实测通过：DHT11 采集 → SSD1306 显示 → ESP-01S 经 TCP 向 PC 发送一行 JSON；systemd 已 enable，重启后可自动恢复。

## 文件

| 文件 | 说明 |
|---|---|
| `envmon.c` | 主程序：读 DHT11、刷 OLED、AT 收发、JSON 上报 |
| `font8x16.h` | 8×16 ASCII 字库（从 Linux 4.19 `lib/fonts/font_8x16.c` 抽取 32–126） |
| `Makefile` | 交叉编译（默认 `aarch64-linux-gnu-gcc`） |
| `envmon.service` | systemd 单元（安装到 `/etc/systemd/system/`） |
| `envmon.modules.conf` | 开机加载模块名单（安装到 `/etc/modules-load.d/envmon.conf`） |
| `../../tools/envmon_recv.ps1` | Windows PowerShell 端 TCP 接收器 |

## 40pin 接线（三个硬件合并）

| 40pin | 功能 | 接到 |
|---|---|---|
| 1 | 3.3V | SSD1306 VCC |
| 3 | I2C3_SDA | SSD1306 SDA |
| 5 | I2C3_SCL | SSD1306 SCL |
| 6 | GND | ESP GND + ESP 独立 3.3V 电源 GND |
| 7 | GPIO3_B0 | DHT11 DATA |
| 8 | UART3_TX_M1 | ESP RXD |
| 10 | UART3_RX_M1 | ESP TXD |
| 17 | 3.3V | DHT11 VCC（若不用外部 3.3V；不能与外部 3.3V 同时接） |
| 9 | GND | SSD1306 GND |
| 14 | GND | DHT11 GND |
| 2、4 | 5V | 不接 |

- ESP 的 VCC 和 EN/CH_PD 都接**独立 3.3V**（≥300 mA）；RST 接 3.3V 或悬空；GPIO0/GPIO2 悬空。
- ESP 一定要和板子共地；不要用板子的 3.3V 排针给它供电（3.8 掉网事故见主线文档纪实第十八章）。
- DHT11 本次实际 VCC 由另一块 ST 板的 3.3V 供给，**它的 GND 必须与鲁班猫 GND 共地**；DHT 的 GND 接针 14、DATA 接针 7。
- OLED 模块丝印顺序不是统一的，按 VCC/GND/SDA/SCL 丝印找脚；SDA=针 3，SCL=针 5。
- 接线前断电。

## 内核 / overlay / 模块前提

- 内核：`uname -r` 必须是 `4.19.232-labserdev`（`SERIAL_DEV_BUS=y`、`SERIAL_DEV_CTRL_TTYPORT=y`）。
- 需要开启的 overlay：`lab_i2c3.dtbo`（I2C3）、`lab_dht11.dtbo`（DHT11）、`rk356x-lubancat-uart3-m1-overlay.dtbo` + `lab_esp.dtbo`（UART3/serdev）。
- 三个模块都在 `/lib/modules/4.19.232-labserdev/extra/`：`labdht11.ko`、`labssd.ko`、`labesp.ko`；`depmod -a 4.19.232-labserdev` 后 `modprobe` 能找到。
- 三个模块必须用当前内核树重编（`make clean && make`），`modinfo *.ko | grep vermagic` 应为 `4.19.232-labserdev ...`。
- 开机自动加载：`envmon.modules.conf` → `/etc/modules-load.d/envmon.conf`，内容为 `labdht11`、`labssd`、`labesp` 三行。
- SSD1306 的 i2c client 自 2026-12-19 起由设备树创建：`lab_i2c3.dtbo` 的 `&i2c3` 下有 `ssd1306@3c`（`compatible = "lubancat,labssd"`、`reg = <0x3c>`）。重启后 `labssd` 会自动 probe。`1.0.0-2` 的 unit 已删除运行时 `new_device` 回退；`labssd.c` 未改。
- DHT11 的 IIO 设备号可能不是 `iio:device1`——程序按 `name == "lab-dht11"` 扫描，不写死编号。

## 编译

```bash
cd ~/lubancat-repo/code/envmon
make
file envmon
```

必须显示 **ARM aarch64**。注意 `Makefile` 里是 `CC = aarch64-linux-gnu-gcc`，**不能写 `CC ?=`**：GNU make 自带 `CC=cc` 的默认值，`?=` 不会覆盖它，结果 WSL 用本机 gcc 编出 x86-64 的 ELF，在板子上会报 `/tmp/envmon: 1: /tmp/envmon:ELF: not found` 那一串乱码。

```bash
scp envmon cat@<板子IP>:/tmp/
sudo install -m 0755 /tmp/envmon /usr/local/bin/envmon
```

## 运行

```bash
envmon [--host 192.168.1.10] [--port 8080] [--interval 5] [--once] [--verbose]
```

- `--once`：采一次、刷 OLED、发一次后退出，成功返回 0；
- 不带 `--once`：按 `--interval` 循环，失败不退出；`seq` 只在 `SEND OK` 后加 1，失败重试会重用同一个号；
- 实测发送节拍约 6–7 秒（`sleep(5)` 加每次 AT 的耗时），不是精确 5 秒。

JSON 一行一条（`\n` 结尾）：

```json
{"ts":"2026-12-19T12:36:22","seq":1,"temp_c":19.8,"humi_pct":56.0}
```

OLED 四行（8×16 字库，16 列 × 4 行）：

```text
LABCAT ENVMON
T:19.8C H:56.0%
TIME:12:36:22
SENT:1
```

实现注意：

- `/dev/labssd` 的 fops 是 `.llseek = no_llseek`，`labssd_write` 又用 `*ppos`；写满 1024 字节后 `off == 1024`，下一次写会 `-EINVAL`。所以每帧都是 **open → write(1024) → close**，不能用 `lseek(fd,0)` 复位；
- OLED 帧缓冲：`fb[(y/8)*128 + x]`，bit `(y%8)` 对应页内行；画字用 8×16 font，每行 y=0/16/32/48；
- `/dev/labesp` 是 serdev misc 设备：非阻塞 open + `poll()` 等超时；`AT+CIPSTART` 等 `OK`（前面还会回 `CONNECT`）；`AT+CIPSEND=<len>` 等 `>` 后写数据，再等 `SEND OK`；最后 `AT+CIPCLOSE`；
- `len` 是 JSON 的实际字节数（含 `\n`），由 `snprintf` 返回值给出。

## PC 接收端（Windows PowerShell）

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File "\\wsl.localhost\Ubuntu-20.04\home\lilianglong\lubancat-repo\tools\envmon_recv.ps1"
```

- 监听 `0.0.0.0:8080`，每行加本地时间戳写入 `%USERPROFILE%\envmon-rx.log`，同时打印；
- 客户端断开后自动回 `AcceptTcpClient()`，等待下一次连接；
- 需要 Windows 防火墙放行 8080 入站。

## systemd 开机自启

```bash
sudo cp envmon.service /etc/systemd/system/envmon.service
sudo cp envmon.modules.conf /etc/modules-load.d/envmon.conf
sudo systemctl daemon-reload
sudo systemctl enable envmon.service
```

`envmon.service` 关键内容：

```ini
[Unit]
Description=LubanCat WiFi Environment Monitor
After=systemd-modules-load.service

[Service]
Type=simple
ExecStartPre=/sbin/modprobe labdht11
ExecStartPre=/sbin/modprobe labssd
ExecStartPre=/sbin/modprobe labesp
ExecStart=/usr/local/bin/envmon --host 192.168.1.10 --port 8080 --interval 5
Restart=always
RestartSec=3

[Install]
WantedBy=multi-user.target
```

重启后验收：

```bash
uname -r
lsmod | grep -E 'labdht11|labssd|labesp'
ls -l /dev/labssd /dev/labesp
systemctl is-enabled envmon.service
systemctl is-active envmon.service
journalctl -u envmon -b --no-pager -n 20
```

## `.deb` 打包与安装

最新已构建并安装（2026-12-19）：`build/envmon_1.0.0-2_arm64.deb`，148K，`Version: 1.0.0-2`、`Architecture: arm64`；unit 已去掉 `new_device`。v1 `1.0.0-1` 已作基线验收通过，当前正在做 v2 开机稳定性复验；详见 `docs/outline/31-阶段5-综合项目.md` 的 5.3。`postinst` 会 `systemctl restart envmon.service`，`seq` 会从 1 重新开始，这是预期。

### 包内文件

| 包内路径 | 说明 |
|---|---|
| `/usr/local/bin/envmon` | 主程序（0755，ARM aarch64） |
| `/etc/systemd/system/envmon.service` | systemd 单元 |
| `/etc/modules-load.d/envmon.conf` | 开机加载模块名单 |
| `/lib/modules/4.19.232-labserdev/extra/labssd.ko` | 三个内核模块（绑定 4.19.232-labserdev） |
| `/lib/modules/4.19.232-labserdev/extra/labdht11.ko` | 同上 |
| `/lib/modules/4.19.232-labserdev/extra/labesp.ko` | 同上 |
| `/usr/share/doc/envmon/README.md` | 本文件 |

### 在 WSL 里手工构建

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

### v1 安装（2026-12-19 傍晚：停止烤机后作基线验收）

```bash
scp build/envmon_1.0.0-1_arm64.deb cat@<板子IP>:/tmp/
sudo dpkg -i /tmp/envmon_1.0.0-1_arm64.deb
dpkg -l envmon
dpkg -L envmon
systemctl is-active envmon.service
journalctl -u envmon -n 10 --no-pager
```

`postinst` 会 `depmod` → `daemon-reload` → `enable` → `restart`；所以装完 `seq` 从 1 重新开始是正常的。随后再 `sudo reboot` 确认一次自启；重启后 `seq` 再次从 1 开始也正常。

**当前 1.0.0-1 包先不做卸载验收**：它没有 `prerm`/`postrm`，`systemctl restart ... || true` 还会掩盖启动失败。`dpkg -r` 不保证停掉正在运行的旧进程，生命周期脚本留待后续包版本补。

### 打包坑

1. `$PWD/build/...` 只有在**仓库根目录**才对。一旦 `cd` 到 `.../DEBIAN`，`$PWD/build` 就成 `DEBIAN/build`，`dpkg-deb` 会报 `unable to create '.../DEBIAN/build/...': No such file or directory`；`dpkg-deb --info build/...` 同样报 `No such file or directory`。用绝对路径最稳：`/home/lilianglong/lubancat-repo/build/envmon_1.0.0-1_arm64.deb`。
2. 输出 `.deb` 是 `$PKG` 的**同级**（`build/envmon_1.0.0-1_arm64.deb`），不要写进 `$PKG/DEBIAN/` 里面。
3. `Maintainer` 不要留 `<你的邮箱>` 占位符；改成真实邮箱后再打。`dpkg-deb --info ... | grep Maintainer` 核对。
4. 打包前确认：`file code/envmon/envmon` 是 `ARM aarch64`；三个 `.ko` 的 `modinfo vermagic` 都是 `4.19.232-labserdev ...`。
5. 包里的模块路径写死 `4.19.232-labserdev`，换内核要重编模块并重打包。

## 故障排查

| 现象 | 原因 / 处理 |
|---|---|
| `/tmp/envmon: 1: ... ELF: not found`、乱码 | 把 x86-64 二进制拷到了板子。`file envmon` 看架构；`CC = aarch64-linux-gnu-gcc` 后 `make clean && make` |
| 旧 v1/手动 `new_device` 首次报 `i2c write failed: -6 (want 26)` | `-ENXIO`=无 ACK。可 `delete_device` 后 `i2cdetect -y 3` 看到 `3c` 再 `new_device`；查供电/SDA SCL。v2 已不使用 `new_device` |
| `AT+CIPSEND=...` 回 `link is not valid` | 还没建 TCP：先 `AT+CIPSTATUS`、`AT+CIPMUX=0`、`AT+CIPSTART=...`，等 `CONNECT`/`OK` 再 CIPSEND |
| `AT+CIPSTART ... failed` | PC 接收端没在监听 / PC IP 变了 / ESP 掉 WiFi；`AT+CIFSR` 查 STAIP |
| `envmon: no IIO device named lab-dht11` | `labdht11` 没加载或 overlay 没生效；`lsmod`、`ls /sys/bus/iio/devices/*/name` |
| `envmon: open /dev/labssd` 失败 | 看 `lsmod | grep labssd`、`ls -l /dev/labssd`、`ls -l /sys/bus/i2c/devices/3-003c/driver`、`dmesg | grep -i labssd`。v2 靠设备树 client 自动 probe；若只在上电启动时偶发 `init sequence failed: -6`（`-ENXIO` 无 ACK），设备节点仍在但 driver 未绑定，可先 `i2cdetect -y 3` 确认 `3c` 应答，再 `echo 3-003c | sudo tee /sys/bus/i2c/drivers/labssd/bind` |
| 屏幕黑/花 | 先确认 `/dev/labssd` 在；字形方向错调 `fb_draw_text` 的位映射 |
| `invalid module format` | `.ko` 还是旧内核 vermagic；`make clean && make` 重编 |

## 实测状态（2026-12-19）

- `--once`：`envmon: T=19.8C H=57.0% seq=1 -> SENT`，退出码 0；PC 收到对应 JSON；OLED 四行显示正常。
- 循环：`seq` 1→11 全部 `SENT`，PC 收到（`seq` 4–11 的日志片段）。
- 断线重连：PC 接收端停掉后 `send payload failed` / `AT+CIPSTART ... failed`，程序不退出，`seq` 保持 3；接收端恢复后 `seq=4` 起重试成功，后续连续。
- 重启自启：`reboot` 后 `uname -r`=`4.19.232-labserdev`，三模块自动加载，`/dev/labssd`、`/dev/labesp` 自动出现，`envmon.service` enabled + active，journal 持续 `SENT`。
- 24h 烤机：第一次从 2026-12-19 12:36:22 CST 起，约 1.5 小时后在 seq=942 中断；第二次从 14:51:34 起（PID 5530、seq 从 1），journal 显示 PID 5530 最后一次成功为 16:51:11 的 seq=1143，2026-12-19 16:51:17 以 status=15/TERM 退出（用户 17:58 CST 回复已停止）；未满 24h，**两次都不计为通过**。
- `.deb`：已构建 `build/envmon_1.0.0-1_arm64.deb`（146K，2026-12-19 12:58）；**v1 已于 2026-12-19 18:01 安装，首次启动通过**：`envmon 1.0.0-1 arm64 install ok installed`，enabled+active，MainPID=11512、NRestarts=0，journal 从 seq=1 到 17，PC 日志实查 seq=1–26 连续。`reboot` 后复验通过：18:06:18 active（MainPID=535、NRestarts=0），journal seq=1→7、PC 日志实查 seq=1→17 连续；数据在登录提示前已上报，属正常的 systemd 自启。其后 SSD1306 设备树化通过：service disabled/inactive 下重启，`labssd 3-003c: probe ok`、`/dev/labssd` 与 driver 绑定自动出现，屏幕显示 probe 的黑白测试条纹。v2 已安装并 active，unit 不再含 `new_device`。19:03 那次开机自动 probe 曾偶发 `-ENXIO`（手动 bind 后恢复），20:07 再重启自动 probe 成功并恢复上报；开机稳定性/重试加固待完成，详见阶段 5 文档 5.3.4。