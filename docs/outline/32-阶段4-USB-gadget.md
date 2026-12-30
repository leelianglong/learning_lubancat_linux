[← 分章目录](00-导读与总纲.md) · [文档总导航](../README.md) · [实验复现总入口](../实验复现总入口.md)

### 阶段 4 · USB gadget：复用 rockchip gadget 启用 CDC ACM

> **状态（2026-12-30）**：学习者亲手完成 **CDC ACM 虚拟串口**这一段：在板载 `rockchip` gadget 中把已有 `functions/acm.gs6` 链接进 `configs/b.1`，重新绑定 UDC；PC 枚举出 COM8，板端 `/dev/ttyGS0` 与 PC COM8 完成双向收发验收。这是 USB gadget 的第一条可运行主线，不等同于 USB 方向全部完成：RNDIS 只有原有枚举、没有做网络连通测试；RNDIS 之外只新增并验证了 ACM，Mass Storage/UVC/UAC 等未验证；运行时清理恢复也尚未留证。
>
> 本轮使用的只读检查脚本在 [code/usb-gadget/usb_gadget_inspect.sh](../../code/usb-gadget/usb_gadget_inspect.sh)。

#### 4.11.1 起始硬件和内核配置

- 板卡 LubanCat-2N V3、RK3568，内核 `4.19.232-labserdev`。
- Type-C OTG 对应 UDC：`/sys/class/udc/fcc00000.dwc3`；
- `configfs` 已挂在 `/sys/kernel/config`；
- `.config`：`USB_CONFIGFS=y`、`USB_CONFIGFS_ACM=y`、`USB_CONFIGFS_RNDIS=y`、`USB_CONFIGFS_MASS_STORAGE=y`、`USB_DWC3_DUAL_ROLE=y` 等已启用；
- 板上已有厂商创建的 `/sys/kernel/config/usb_gadget/rockchip`，**并不是空系统**。第一轮只读检查得到：

```text
UDC: fcc00000.dwc3
state: not attached
function: rockchip
maximum_speed: high-speed
idVendor: 0x2207
idProduct: 0x0019
bcdUSB: 0x0200
bcdDevice: 0x0310
strings product: rk3xxx
strings manufacturer: rockchip
configs/b.1:
  f1 -> ../../../../usb_gadget/rockchip/functions/rndis.gs0
functions 中已声明：
  rndis.gs0、acm.gs6、mass_storage.0、uvc.gs6、uac1.gs0、uac2.gs0、ffs.ntb、ffs.adb
```

**重要区别：`functions/` 下存在某个目录，只表示这个 function 实例被声明；只有被 symlink 进某个 config 的 function 才会随该配置枚举。** 起始时 `b.1` 只链接 RNDIS，`acm.gs6` 没有启用。`lsmod` 看不到 libcomposite/dwc3 等不表示没驱动——这些配置是 built-in。

#### 4.11.2 先试图新建 `lab_acm`，发现 Rockchip 单实例限制

最初按通常 configfs 教学思路，想解绑厂商 gadget 后新建独立的 `lab_acm`。实际遇到两个问题：

1. `echo '' | sudo tee /sys/kernel/config/usb_gadget/rockchip/UDC` 后仍有 `UDC=fcc00000.dwc3`；后来用同一个 root shell 执行 `echo none > UDC` 得到 `write_rc=0`，立即读到 UDC 为空、`function` 为空、`state=not attached`。但随后又看到 `function=rockchip`，说明存在再次绑定 vendor gadget 的机制或操作时序，**具体重绑进程未在记录中确认**。没有把“短暂解绑成功”误写成“永久恢复原厂设置”。
2. 尝试 `sudo mkdir /sys/kernel/config/usb_gadget/lab_acm` 失败，dmesg：

   ```text
   sysfs: cannot create duplicate filename '/devices/virtual/android_usb/android0'
   ...
   gadgets_make -> device_create -> sysfs_warn_dup
   kobject_add_internal failed for android0 with -EEXIST
   ```

   这不是权限或名字问题。查看 vendor 内核 `drivers/usb/gadget/configfs.c`：`gadgets_make()` 每创建一个 configfs gadget 都调用 `android_device_create()`，固定创建全局设备 `android0`；删除 gadget 时 `gadgets_drop()` 才销毁它。因此 **Rockchip 这版 `CONFIG_USB_CONFIGFS_UEVENT` 实现不允许多个 gadget 实例同时存在**，原 `rockchip` 未删除时创建第二个必然失败。

该失败路径还用错误指针覆盖了 vendor 的全局 `android_device`；此时再删除原 gadget 有风险。因此停止新建实验，**断电重启**。重启后确认：configfs 下只有 `rockchip`，没有 `lab_acm`；插上 Type-C 数据线后 `UDC=fcc00000.dwc3`、`function=rockchip`、`state=configured`。这恢复了下一次实验所用的干净默认状态。

#### 4.11.3 复用原有 gadget：只加 ACM function

重启后的正确策略是复用唯一的 `rockchip`，不创建第二个 gadget。`functions/acm.gs6` 原本就存在但没链接，需要在 `configs/b.1` 建立新链接。

第一次使用相对目标：

```bash
sudo ln -s ../../../../usb_gadget/rockchip/functions/acm.gs6 \
            "$G/configs/b.1/acm.gs6"
```

失败：`ln: failed to create symbolic link ... No such file or directory`。原因是 `configfs_symlink()` 内的 `get_target()` 调用 `kern_path(symname,...)`，会按**当时的进程工作目录**解析目标；当时 cwd 是 `/home/cat`，不是链接所在目录。原 vendor `f1` 的相对目标是在合适 cwd 下创建的，不能照搬到任意 cwd。

改用绝对目标，成功：

```bash
G=/sys/kernel/config/usb_gadget/rockchip
sudo ln -s "$G/functions/acm.gs6" "$G/configs/b.1/acm.gs6"
echo "ln_exit=$?"        # 实测 ln_exit=0
sudo readlink -f "$G/configs/b.1/acm.gs6"
# /sys/kernel/config/usb_gadget/rockchip/functions/acm.gs6
```

成功后的 `configs/b.1` 同时有：

```text
acm.gs6 -> ../../../../usb_gadget/rockchip/functions/acm.gs6
f1      -> ../../../../usb_gadget/rockchip/functions/rndis.gs0
```

此时 UDC 仍 `configured`，`acm` 刚加入配置还未按新配置枚举。

#### 4.11.4 重新绑定与 PC 枚举

在同一个 root shell 里先写 `none` 解绑、再写回唯一 UDC 名重新绑定（保留返回码应是操作习惯）：

```bash
sudo sh -c '
G=/sys/kernel/config/usb_gadget/rockchip
echo none > "$G/UDC"
echo "unbind_rc=$?"
echo fcc00000.dwc3 > "$G/UDC"
echo "bind_rc=$?"
cat "$G/UDC"
'
```

实际 dmesg 记录了一次成功的重新枚举（2026-12-30）：

```text
[ 389.299753] android_work: sent uevent USB_STATE=DISCONNECTED
[ 389.446979] dwc3 fcc00000.dwc3: device reset
[ 389.447063] android_work: did not send uevent (0 0 (null))
[ 389.511638] android_work: sent uevent USB_STATE=CONNECTED
[ 389.518813] configfs-gadget gadget: high-speed config #1: b
[ 389.519323] android_work: sent uevent USB_STATE=CONFIGURED
```

重新绑定后板上：

```text
/sys/class/udc/fcc00000.dwc3/state = configured
rockchip/UDC = fcc00000.dwc3
/dev/ttyGS0  (crw-rw---- root dialout 239,0)
/sys/class/tty/ttyGS0 -> ../../devices/virtual/tty/ttyGS0
```

实际生成的是 `ttyGS0`，不是按 function 实例名猜的 `ttyGS6`；以 sysfs/设备节点为准。

Windows PC 的 `Get-PnpDevice` 同时显示：

```text
远程 NDIS 兼容设备    USB\VID_2207&PID_0019&MI_...
USB 串行设备 (COM8)   USB\VID_2207&PID_0019&MI_02\...
USB Composite Device USB\VID_2207&PID_0019\...
```

`Get-CimInstance Win32_SerialPort` 也列出 `COM8 USB 串行设备 USB\VID_2207&PID_0019&MI_02\...`。所以 ACM 已被 Windows 绑定为 COM8，并且 RNDIS 接口仍在。这里**只证明 RNDIS 仍枚举，没有做 ping/DHCP/吞吐等 RNDIS 数据面测试**。

#### 4.11.5 双向字节收发

板上先进入原始模式，关闭行规程回显和转换：

```bash
sudo stty -F /dev/ttyGS0 raw -echo 115200
```

- **PC → 板端（有原始字节证据）**：板端运行 `sudo timeout 20 head -c 13 /dev/ttyGS0 | od -An -tx1`，Windows PowerShell 打开 COM8 写入 ASCII `PC2BOARD-123\n`，实际：

  ```text
  50 43 32 42 4f 41 52 44 2d 31 32 33 0a
  ```

  正好13字节，解码为 `PC2BOARD-123` 加一个 `0A` 换行，无缺失/额外回车。

- **板端 → PC（学习者确认通过，原始严格输出未贴出）**：PC 开 COM8 等在 `ReadLine()`，板端 `printf 'BOARD2PC-123\n' | sudo tee /dev/ttyGS0`。第一次控制台显示首尾异常但可见字符串 `BOARD2PC-123`；随后改用 `BytesToRead`/十六进制脚本重验，学习者反馈“已经验收通过了”。记录没有把未贴出的 `RX_COUNT=13`/`RX_HEX=...`原文虚构为直接观测。

#### 4.11.6 为什么 USB 还设置“波特率”？

本次在 Windows 设置 `BaudRate=115200`，板上也 `stty ... 115200`，但 **115200 不是 USB 的实际比特时钟**：

| 层次 | 实际含义 |
|---|---|
| `high-speed config` / `maximum_speed: high-speed` | USB链路协商为High-Speed（理论480Mbps），这是USB速度 |
| CDC ACM的115200、8N1 | USB控制请求传递的虚拟 `line coding`：波特率、数据位、校验、停止位 |
| `/dev/ttyGS0` ↔ COM8的数据 | 经USB bulk端点按包传输，不经过UART移位寄存器，不按115200计时 |

仍填 `115200` 是为了兼容串口API/终端工具、两端配置一致减少疑惑；`f_acm` 会保存termios状态并在部分情况下向主机通知线路状态；某些主机程序/驱动可能用它做流控/缓冲/显示，所以按常规填一个值。对这里的USB虚拟串口，改别的波特率通常也能传同样字节，**没有实测“115200的真实UART波形”也没有吞吐基准**。DTR/RTS也是CDC虚拟控制状态，不是RS-232电平握手。

对我们“13字节完全一致”的验收，真正关键的是关闭行规程干扰的 `raw -echo`，而不是115200这个数字。`USB_STATE=CONFIGURED`只说明USB枚举/配置完成，也不等于验证了任何UART波特率时钟。

#### 4.11.7 验收与后续

- [x] configfs、UDC、既有 `rockchip` gadget及已启用function只读盘点；
- [x] 发现Rockchip vendor内核的android0单实例限制；失败后断电重启恢复默认；
- [x] 在已有gadget用绝对symlink链接`acm.gs6`成功；解释了相对路径因cwd导致ENOENT；
- [x] 重新绑定后Windows枚举出COM8，板端为`/dev/ttyGS0`；原RNDIS接口仍存在；
- [x] PC→板端13字节完全一致；板端→PC由学习者确认严格重验通过（原始十六进制输出未贴出）；
- [x] 记录并解释“USB虚拟串口为什么还填115200”；
- [ ] 没有编写/加载新的USB gadget内核驱动，也没有创建`lab_acm`；本次完成的是现有厂商gadget的configfs配置与实测；
- [ ] 未做RNDIS数据面、Mass Storage、UVC、UAC、不同USB速度/主机、长时间压测、吞吐或拔插稳定性；
- [x] **清理恢复已实测**（2026-12-30 21:02，重启后）：`ls /sys/kernel/config/usb_gadget` 只有`rockchip`；`sudo ls -l .../rockchip/configs/b.1`只剩原`f1 -> ../../../../usb_gadget/rockchip/functions/rndis.gs0`，本次添加的`acm.gs6`链接不存在；`rockchip/UDC=fcc00000.dwc3`、`state=configured`。说明本次ACM改动只在运行时configfs中，重启已恢复厂商默认RNDIS gadget；不需要手动删链接。

**收尾结论**：运行时的`acm.gs6`链接不持久；重启恢复原RNDIS-only状态。Windows上实验用的COM8在恢复后不再应视为存在（本记录没有再次查询PC）。RNDIS数据和其它gadget功能仍未验收。