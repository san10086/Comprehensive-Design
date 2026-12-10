# 控制台第二版源码交付

已合并确认后的 Qt 布局，并将左上角和窗口标题改为“异构多核音频处理”。默认窗口及 VNC 为 1120×724，配置区增高 24 px，波形保持 1090×415；单行底栏、竖直差值条、通道标识居中和参数区排版均已合并。

- 归档：`ex04-source-console-20261210-v2.tar.gz`（4,374,570 字节）
- SHA256：`a3212c81f1d06115bf35c28b39831628e527b2fc9c9da2a8c28ded0a66374a38`
- MD5：`8ecf9881fc589441e8cd76f202ef7a34`
- 包内 1641 个源码／资源文件及 `SOURCE_SHA256SUMS`，全部与本轮正式源码逐项匹配。不包含 SDK、构建产物、demo 回放入口、AGENTS.md 或登录凭据。历史归档保持不变。

本机 Qt 5.15.3 实际应用链接完成，核心 17 项、UI 23 项、引擎客户端 15 项通过，共 55 项；ARM Qt5.9.7／DSP 交叉构建、rootfs 安装和板端运行尚未执行。

由用户通过 Xftp 将归档、`.sha256` 和 `.md5` 三个文件上传到虚拟机 `/tmp`。以下命令由用户在虚拟机 Bash 中手动执行。

## 解压和校验

```sh
(
set -eu
cd /tmp
sha256sum -c ex04-source-console-20261210-v2.tar.gz.sha256
EX04_SOURCE=$(readlink -m /home/user/ex04)
[ "$EX04_SOURCE" = /home/user/ex04 ] || { echo 'Unexpected source target' >&2; exit 1; }
cd /home/user
rm -rf -- "$EX04_SOURCE"
mkdir -- "$EX04_SOURCE"
tar -xzf /tmp/ex04-source-console-20261210-v2.tar.gz -C "$EX04_SOURCE"
cd "$EX04_SOURCE"
sha256sum -c SOURCE_SHA256SUMS > /tmp/ex04-source-check.log
)
```

## 构建和安装

```sh
cd /home/user/ex04
EX04_FULL_RELEASE_DIR=build/release-console-20261210-v2 bash tools/rpe/build_full.sh
```

只有看到 `FULL_BUILD_OK` 后才继续。先停止板端音频并退出 GUI，然后在虚拟机执行：

```sh
cd /home/user/ex04
sudo make install BACKEND=rpe \
  RPE_RELEASE_DIR=/home/user/ex04/build/release-console-20261210-v2 \
  EXEC_DIR=/home/user/ti-ezsdk_dm816x-evm_5_05_01_04/filesystem/ezsdk-dm816x-evm-rootfs/home/root
```

## 板端复核

rootfs 安装后先确认板端能看到本轮文件；未挂载该 NFS rootfs 时，按源码内 `docs/空间处理与Qt更新编译打包说明书_XFTP.md` 的非 NFS 步骤手动更新运行包。

```sh
cd /home/root/ex04_syslink_dsp/release
sh checksums.sh check
./app_host_rpe --help
./app_host_rpe engine --check
```

均成功后，沿用既有显示环境，选择 `./run-qt5.sh --display hdmi` 或 `./run-qt5.sh --display vnc` 启动。分别复核定位、五种运动、运行中调参、冻结、停止和双耳差值，构建／安装／运行／数值／试听按实际结果分别记录。
