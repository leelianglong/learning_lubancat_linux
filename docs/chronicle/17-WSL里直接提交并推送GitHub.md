[← 分章目录](00-导读.md) · [文档总导航](../README.md)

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

