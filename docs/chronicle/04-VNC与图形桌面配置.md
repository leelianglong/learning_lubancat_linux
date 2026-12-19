[← 分章目录](00-导读.md) · [文档总导航](../README.md)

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

