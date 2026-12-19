[← 分章目录](00-导读.md) · [文档总导航](../README.md)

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

