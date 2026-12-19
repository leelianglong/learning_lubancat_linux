[← 分章目录](00-导读.md) · [文档总导航](../README.md)

## 十九、 24h 烤机在 seq=942 停住：PC 接收端 ReadLine 等 EOF 卡死、199 个连接堆在 CloseWait【踩过】

- **日期**：2026-12-19
- **场景**：阶段 5 `envmon` 已 systemd 自启（12:36:22 CST 起），24h 烤机进行约一个半小时后 OLED 显示 `SEND ERR`。

### 1. 表面现象

- PC 的 `%USERPROFILE%\envmon-rx.log` 最后一行停在 **13:54:01，`seq=742`**，`LastWriteTime=13:54:01`；
- 板端 `systemctl is-active envmon.service` = `active`，`NRestarts=0`，`ActiveEnterTimestamp` 仍是 12:36:22（**服务没重启、板子没重启**；`uptime` 1:59）；
- `journalctl -u envmon -b` 每 9–10 秒出现一对：

  ```text
  envmon: AT+CIPSTART 192.168.1.10:8080 failed
  envmon: T=19.8C H=56.0% seq=942 -> SEND ERR
  ```

  14:37:57 时 `grep -c 'SEND ERR'` 为 146。`seq` 只在 `SEND OK` 后加 1，**942 说明这个进程从 12:36 起已经成功发了 942 条**——不是“只到 742”。

### 2. 一度怀疑的方向（都用数据排除了）

- **板子死机/服务挂了**：`active`，`NRestarts=0`，而且日志还在每 9–10 秒增长；板子进程在正常重试，不是卡死。
- **PC 网络断了/IP 变了**：`ipconfig` 的 WLAN IPv4 仍是 `192.168.1.10`。
- **PC 接收端没了**：`Get-NetTCPConnection -LocalPort 8080 -State Listen` 仍有 `0.0.0.0:8080 LISTEN`。
- **ESP 掉 WiFi**：不是第一嫌疑——`AT+CIPSTART` 的失败形式是“连接 PC 失败”，而 PC 的监听还在。

### 3. 真正的证据：CloseWait 199

```text
PS> Get-NetTCPConnection -LocalPort 8080 -State Listen
    0.0.0.0  8080  0.0.0.0  0  Listen

PS> Get-NetTCPConnection -LocalPort 8080 | Group-Object State | Select Name,Count
CloseWait     199
Established   1
Listen        1
```

`CloseWait 199` 的含义是：**内核已经为这些连接完成了握手、数据也收进了 socket 缓冲，但用户态程序从没 `accept`/关闭它们**。监听还在、但 PowerShell 再也没有回到 `AcceptTcpClient()`。

### 4. 根因

`tools/envmon_recv.ps1` 原来每个连接里是：

```powershell
while ($null -ne ($line = $reader.ReadLine())) { ...写日志... }
```

要等对端关闭连接（EOF）才跳出循环、回到 `AcceptTcpClient()`。13:54:01 的 `seq=742` 这条连接在 Windows 看来一直没收到 FIN（半开连接），于是 **PowerShell 卡在它的 `ReadLine()` 里**，不再 accept。

但 `TcpListener` 的 8080 还在内核层监听。ESP 之后开的连接都被 Windows 内核接收进 backlog，JSON 也进入 socket 接收缓冲；ESP 仍能收到 `SEND OK`，所以板端 `seq` 从 742 一路涨到 942。每条连接随后被 ESP 关闭、而 PowerShell 没 accept，便堆成 `CloseWait`。约 200 条后 backlog 满，新连接在 SYN 阶段就失败 → `AT+CIPSTART` 返回 ERROR → `seq` 冻在 942。

**一句话**：`seq` 还在涨不代表 PC 日志在更新——数据可能躺在内核接收缓冲里，而用户态接收进程卡在上一条连接的 `ReadLine()` 上。

### 5. 修复

`tools/envmon_recv.ps1` 改成“一行一连接”：

- accept 后设置 `$client.ReceiveTimeout = 10000`（10 秒）；
- **只调用一次 `$reader.ReadLine()`**，读到一行就写日志；
- `finally` 里立刻 `Dispose()`/`Close()` 并回 `AcceptTcpClient()`，不再等 EOF。

`envmon` 本来就是每个 TCP 连接只发一行 JSON 然后 `AT+CIPCLOSE`，这个协议匹配“一行一连接”。即使对端不发数据，10 秒超时也会抛异常、关闭连接后再 accept，不会永久卡死。

### 6. 恢复与教训

- 旧 PowerShell 窗口 `Ctrl+C`（或关窗）→ 确认 `Get-NetTCPConnection -LocalPort 8080 -State Listen` 为空 → 用新脚本重新运行；
- 板上 `envmon` 不用重启：下一轮它自己重试 `CIPSTART`，下一条成功应是 `seq=943`；
- 这次 24h 连续记录在故障起就中断了，**修好后要重新计时**（`seq` 已到 942 的计数只能作为“中断前成功了多少条”的证据）；
- 服务端接收器**绝不能靠“对端先关连接”才回去 accept**：必须有读超时 / 一行一连接。

### 7. 恢复记录（2026-12-19 14:51 CST）

关闭旧 PowerShell 窗口后，`Get-NetTCPConnection -LocalPort 8080 -State Listen` 抛 `ObjectNotFound`（等价“没有监听”，正常预期）。用改好的脚本重新启动接收端后，**板上的 envmon 不用重启就自动恢复**：`seq` 从 943 继续到 967（14:51:25 `seq=966 -> SENT`、14:51:31 `seq=967 -> SENT`）。

为了使第二次 24h 烤机有干净的起点，14:51:34 `sudo systemctl restart envmon.service`：旧主进程 558 终止（status=15/TERM），新主进程 PID **5530**，14:51:35 `seq=1 -> SENT`、14:51:42 `seq=2 -> SENT`。**第二次 24h 起点 = 2026-12-19 14:51:34 CST，待 2026-12-20 14:51:34 CST 之后验收。**
