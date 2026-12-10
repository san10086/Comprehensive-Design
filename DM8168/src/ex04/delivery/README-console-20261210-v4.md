# 控制台第四版源码交付

按确认回退“细线描边，辅以浅色包络”：实时、冻结和 WAV 查看恢复原有实色波形，移除新增包络轮廓缓存与相邻列刷新扩展。输入／输出成对底色与独立量程、L/R 配色、零线和弱网格、×N 显示倍率、二倍分档和延迟收缩、冻结锁定量程均保留。窗口和波形控件尺寸不变。PCM、播放、保存和完整输出 RMS 统计逻辑保持原样。

- 归档：`ex04-source-console-20261210-v4.tar.gz`（4,378,602 字节）
- SHA256：`670a3cf1f54ca6ea9a110717b21e5a4ca8e7ff47ae3fb41ee03a7e8721720edf`
- MD5：`5837ba124cfdaa793f17e7e561355fea`
- 包内 1641 个源码／资源文件及 `SOURCE_SHA256SUMS`，逐项匹配正式源码。不包含 SDK、构建产物、demo 回放入口、AGENTS.md 或登录凭据。历史第三版归档 SHA256 已复核，保持不变。

本机 Qt 5.15.3 实际应用链接完成，UI 25 项全部通过（本轮修改仅涉及波形绘制，核心与引擎客户端沿用第三版实现）；扫屏局部重绘与全量绘制逐像素一致，既有缓存上限检查通过。桌面结果不能代替板端资源数据。ARM Qt5.9.7／DSP 交叉构建、rootfs 安装和板端运行尚未执行。

由用户通过 Xftp 将归档、`.sha256` 和 `.md5` 三个文件上传到虚拟机 `/tmp`。以下命令由用户在虚拟机 Bash 中手动执行。

## 解压和校验

```sh
(
set -eu
cd /tmp
sha256sum -c ex04-source-console-20261210-v4.tar.gz.sha256
EX04_SOURCE=$(readlink -m /home/user/ex04)
[ "$EX04_SOURCE" = /home/user/ex04 ] || { echo 'Unexpected source target' >&2; exit 1; }
cd /home/user
rm -rf -- "$EX04_SOURCE"
mkdir -- "$EX04_SOURCE"
tar -xzf /tmp/ex04-source-console-20261210-v4.tar.gz -C "$EX04_SOURCE"
cd "$EX04_SOURCE"
sha256sum -c SOURCE_SHA256SUMS > /tmp/ex04-source-check.log
)
```

## 构建和安装

```sh
cd /home/user/ex04
EX04_FULL_RELEASE_DIR=build/release-console-20261210-v4 bash tools/rpe/build_full.sh
```

只有看到 `FULL_BUILD_OK` 后才继续。先停止板端音频并退出 GUI，然后在虚拟机执行：

```sh
cd /home/user/ex04
sudo make install BACKEND=rpe \
  RPE_RELEASE_DIR=/home/user/ex04/build/release-console-20261210-v4 \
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

均成功后，沿用既有显示环境，选择 `./run-qt5.sh --display hdmi` 或 `./run-qt5.sh --display vnc` 启动。分别复核定位、五种运动、运行中调参、两组量程、显示倍率、冻结／恢复、扫屏回绕及缺包、停止和双耳差值，构建／安装／运行／数值／试听按实际结果分别记录。
