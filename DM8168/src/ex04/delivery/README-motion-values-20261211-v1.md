# 运动参数数值框修复源码交付

修复“周期”“朝向”数值框空白或被裁切：ParameterSlider 包装的无按钮编辑框使用限定样式，移除普通整数框预留的增减按钮空间及内部编辑器的重复边距。默认周期 12 s、朝向 0°，范围、单位、滑块和键盘输入保持原逻辑。顶部运行时长框仍保留按钮。第四版波形和现有布局保持不变。

- 归档：`ex04-source-motion-values-20261211-v1.tar.gz`（4,380,066 字节）
- SHA256：`010836a90a214aca11312fc9406c98d1082cdba44c5aaeac68b6e910749d0c90`
- MD5：`47aedcadf146437320718bfb8c034384`
- 包内 1641 个源码／资源文件及 `SOURCE_SHA256SUMS`，逐项匹配正式源码；不含 SDK、构建产物、AGENTS.md 或登录凭据。历史第四版归档已校验，保持不变。

先在原样式上复现文字区域不足，再在本机 Qt 5.15.3 完成实际应用链接和 UI 26 项回归。覆盖 960×664／1120×724、五种轨迹、周期及朝向上下限、实际文字像素、滑块和键盘输入同步。核心与引擎客户端没有改动，本轮未重复运行这两组测试。ARM Qt5.9.7 交叉构建、rootfs 安装和板端显示仍待执行。

由用户通过 Xftp 将归档、`.sha256` 和 `.md5` 三个文件上传到虚拟机 `/tmp`。以下命令由用户在虚拟机 Bash 中手动执行。

## 解压和校验

```sh
(
set -eu
cd /tmp
sha256sum -c ex04-source-motion-values-20261211-v1.tar.gz.sha256
EX04_SOURCE=$(readlink -m /home/user/ex04)
[ "$EX04_SOURCE" = /home/user/ex04 ] || { echo 'Unexpected source target' >&2; exit 1; }
cd /home/user
rm -rf -- "$EX04_SOURCE"
mkdir -- "$EX04_SOURCE"
tar -xzf /tmp/ex04-source-motion-values-20261211-v1.tar.gz -C "$EX04_SOURCE"
cd "$EX04_SOURCE"
sha256sum -c SOURCE_SHA256SUMS > /tmp/ex04-source-check.log
)
```

## 构建和安装

```sh
cd /home/user/ex04
EX04_FULL_RELEASE_DIR=build/release-motion-values-20261211-v1 bash tools/rpe/build_full.sh
```

只有看到 `FULL_BUILD_OK` 后才继续。先停止板端音频并退出 GUI，然后在虚拟机执行：

```sh
cd /home/user/ex04
sudo make install BACKEND=rpe \
  RPE_RELEASE_DIR=/home/user/ex04/build/release-motion-values-20261211-v1 \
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

均成功后，沿用既有显示环境，选择 `./run-qt5.sh --display hdmi` 或 `./run-qt5.sh --display vnc` 启动。先检查周期 4／12／60 s、朝向 0／180／359° 的完整显示以及滑动和键盘输入，再复核定位、五种运动、运行中调参、冻结和双耳差值，构建／安装／运行／数值／试听按实际结果分别记录。
