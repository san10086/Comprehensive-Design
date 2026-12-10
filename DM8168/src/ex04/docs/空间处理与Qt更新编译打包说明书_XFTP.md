# 当前源码打包、构建与部署（Xftp）

2026-12-05：用户确认当前源码已通过验收。以下用于从当前源码重新构建；不再使用旧 sync、运动首版或诊断包覆盖现有源码。环境为 DM8168、TI EZSDK 5.05、RPE 1.00.00.12、ARM 2014.05、C674 CGT 7.3.1、Qt 5.9.7。

2026-12-10：删除倍速计算和 UI，将距离／房间控制合并到“单／双声源空间定位”。本轮使用新标签 `motion-values-20261211-v1`，必须配套重新构建 ARM／DSP／Qt；本机回归范围见 [前端验证记录](../frontend_arm/VALIDATION.md)，真实 SDK 构建、板端数值和试听仍待用户执行。第二版已合并确认后的 Qt 布局并移除标题中的组号；第三版合并输入／输出分组量程、输出显示倍率及冻结量程锁定；第四版按确认回退细线包络描边和浅色填充，恢复原有实线波形。默认窗口及 VNC 为 1120×724，波形控件尺寸保持不变。HDMI／VNC 继续使用既有统一启动入口。

2026-12-11：当前标签修复运动模式周期与朝向数值框的文字区域，保留第四版实色波形。修复仅涉及 Qt 参数框样式与回归；板端显示待重新构建后确认。

## 执行位置与前提

| 位置 | 路径与职责 |
|---|---|
| Windows 本机 | `D:\develop\repository\Comprehensive-Design\DM8168\src\ex04`；打包源码，用户用 Xftp 上传 |
| 虚拟机上传目录 | `/tmp`；存放源码归档及两份校验文件 |
| 虚拟机源码目录 | `/home/user/ex04`；每轮替换后校验、构建 |
| 虚拟机 EZSDK | `/home/user/ti-ezsdk_dm816x-evm_5_05_01_04`；原 SDK 不修改 |
| 虚拟机 ARM 工具链 | `/home/user/arm-2014.05`；RPE 与 Qt 使用配套工具链 |
| 虚拟机 ARM Qt | `/home/qt_arm/qt5.9.7_install`；须包含 ARM qmake 和 mkspec |
| 板端运行目录 | `/home/root/ex04_syslink_dsp/release`；运行、校验和保存结果 |

Windows 需要 Python3；虚拟机需要 Python3、Bash、Make 及已配置的 SDK／工具链；板端需要已有 Qt、中文字体、显示固件、`firmware_loader` 和声卡环境。具体组件路径以 `products.mak` 和构建脚本为准。以下虚拟机、板端命令均由用户手动执行，源码上传固定由用户通过 Xftp 完成。本文不要求助手登录虚拟机。

## 1. Windows 打包并手动上传

在当前源码根目录执行一次；重打包时更换标签，历史包和校验值不覆盖。

```powershell
Set-Location 'D:\develop\repository\Comprehensive-Design\DM8168\src\ex04'
python tools/rpe/package_source.py --tag motion-values-20261211-v1
```

在 `delivery/` 生成 `.tar.gz`、`.sha256`、`.md5`，包内带 `SOURCE_SHA256SUMS`。用户通过 Xftp 手动将三个文件上传到虚拟机 `/tmp`。包内不含 SDK、构建缓存、旧交付目录、视频、AGENTS.md 或登录凭据。

包内保留所需 HRIR 和短测试样本，不含本机 `tmp/audio` 大音频库；少量历史文本记录按打包脚本选取。原始音源应另行保管。新标签必须同时用于下文的归档名称和本轮 release 名称。

## 2. 虚拟机校验并替换源码

以下在虚拟机 Bash 中由用户手动执行。若使用新标签，同步修改包名。

```sh
(
set -eu
cd /tmp
sha256sum -c ex04-source-motion-values-20261211-v1.tar.gz.sha256
EX04_SOURCE=$(readlink -f /home/user/ex04)
[ "$EX04_SOURCE" = /home/user/ex04 ] || { echo 'Unexpected source target' >&2; exit 1; }
cd /home/user
rm -rf -- "$EX04_SOURCE"
mkdir -- "$EX04_SOURCE"
tar -xzf /tmp/ex04-source-motion-values-20261211-v1.tar.gz -C "$EX04_SOURCE"
cd "$EX04_SOURCE"
sha256sum -c SOURCE_SHA256SUMS > /tmp/ex04-source-check.log
)
```

必须先确认解析后的绝对目标为 `/home/user/ex04` 才删除；不保留旧源码副本。需要保留的运行日志或音频应在替换前单独保存到源码目录之外。

## 3. 成套构建 ARM、DSP 和 Qt

```sh
cd /home/user/ex04
EX04_FULL_RELEASE_DIR=build/release-motion-values-20261211-v1 bash tools/rpe/build_full.sh
```

脚本校验源码清单，使用已验证工具链，通过 EZSDK 顶层 `rpe_show-products`／`rpe` 构建隔离 RPE 副本，显式使用 ti816x-evm、ARM／DSP release 和 Bash；原 SDK 保持不变。随后构建 ARM Qt GUI、IPC peer 和引擎客户端测试程序，再生成成套运行包。

成功标志为 `FULL_BUILD_OK`。日志保存在 `logs/`，输出目录为 `build/release-motion-values-20261211-v1`，旁边带运行包及 SHA256／MD5。已有构建目录不会被脚本覆盖；失败后保留日志，处理原因再重新构建，不使用旧产物冒充本轮成功。

仅更换 `EX04_FULL_RELEASE_DIR` 不会改变脚本内部的 RPE／Qt 构建目录。需要从头重试时，先把唯一日志和结果保存到源码目录外，再按第 2 节从已校验归档重新替换 `/home/user/ex04`，避免残留目录触发拒绝覆盖。若修改了源码，应回到本机生成新标签的归档，而不是重解压旧包丢失修改。

默认 `make` 为保留的 SysLink 对照入口，不能代替本节 RPE／Qt 构建。

## 4. 安装到固定 rootfs

停止板端音频并退出 GUI后，由用户在虚拟机执行：

```sh
cd /home/user/ex04
sudo make install BACKEND=rpe \
  RPE_RELEASE_DIR=/home/user/ex04/build/release-motion-values-20261211-v1 \
  EXEC_DIR=/home/user/ti-ezsdk_dm816x-evm_5_05_01_04/filesystem/ezsdk-dm816x-evm-rootfs/home/root
```

安装器核对清单，目标为该 rootfs 内的 `home/root/ex04_syslink_dsp/release`。ARM、DSP、Qt、运行时 HRIR 和启动脚本需来自同一轮发布。

rootfs 安装不代表板端已收到文件。板端未挂载该 NFS rootfs 时，用户需另外手动传输本轮运行包及校验文件，在板端校验归档后解压到独立暂存目录，再将内容更新到固定运行目录，并保留已有日志和试听结果。

### 非 NFS 板端的手动更新

若板端已经使用上述 NFS rootfs，跳过本小节。否则，用户手动取出虚拟机中以下三个文件，并传到**板端 `/tmp`**；不要误用 Windows 生成的 `ex04-source-...` 源码包：

```text
/home/user/ex04/build/release-motion-values-20261211-v1.tar.gz
/home/user/ex04/build/release-motion-values-20261211-v1.tar.gz.sha256
/home/user/ex04/build/release-motion-values-20261211-v1.tar.gz.md5
```

停止 GUI 和全部音频任务，确认 DSP 已正常停止。在板端执行下面的独立子 shell；保留本轮暂存目录，不删除旧日志和音频：

```sh
(
set -eu
cd /tmp
EX04_ARCHIVE=release-motion-values-20261211-v1.tar.gz
if sha256sum /dev/null >/dev/null 2>&1; then
  sha256sum -c "$EX04_ARCHIVE.sha256"
elif busybox sha256sum /dev/null >/dev/null 2>&1; then
  busybox sha256sum -c "$EX04_ARCHIVE.sha256"
elif md5sum /dev/null >/dev/null 2>&1; then
  md5sum -c "$EX04_ARCHIVE.md5"
elif busybox md5sum /dev/null >/dev/null 2>&1; then
  busybox md5sum -c "$EX04_ARCHIVE.md5"
else
  echo 'No working checksum tool' >&2
  exit 1
fi
EX04_STAGE=$(mktemp -d /home/root/ex04-runtime.XXXXXX)
tar -xzf "/tmp/$EX04_ARCHIVE" -C "$EX04_STAGE"
cd "$EX04_STAGE"
sh checksums.sh check
EX04_RUNTIME_TARGET=/home/root/ex04_syslink_dsp/release
mkdir -p "$EX04_RUNTIME_TARGET"
cd "$EX04_RUNTIME_TARGET"
[ "$(pwd -P)" = /home/root/ex04_syslink_dsp/release ] || exit 1
cp -Rp "$EX04_STAGE/." "$EX04_RUNTIME_TARGET/"
sh checksums.sh check
echo "RUNTIME_UPDATED=$EX04_RUNTIME_TARGET STAGE=$EX04_STAGE"
)
```

运行包以内容根目录归档，内含程序、HRIR、脚本及清单。复制同名发布文件会覆盖旧版本，不相关的日志和用户 WAV 保留；复制或复核失败时停止启动，保留输出排查。板端需有足够空间容纳归档、暂存和运行文件。

## 5. 板端先校验，再加载 DSP

```sh
cd /home/root/ex04_syslink_dsp/release
sh checksums.sh check
./app_host_rpe --help
./app_host_rpe engine --check
```

每项成功后才继续。`checksums.sh` 支持 SHA256 及 MD5 回退，适配裁剪 shell；无需依赖 `command -v`。核对 `FULL_BUILD_INFO.json`、`source-manifest.json` 与本轮来源，文件不可见或清单不符时先完成运行包更新。

沿用验收时的 Qt、字体、显示固件和声卡配置。正常启动不自动修改混音器；P2 同侧采集、ARM 默认交换 L/R、P4 交叉输出，详见 [左右映射](new/P2_P4左右映射校正.md)。

启动 GUI：

```sh
/etc/init.d/matrix-gui-e stop
cd /home/root/ex04_syslink_dsp/release
./run-qt5.sh --display hdmi
```

上例为 HDMI；VNC 启动时将最后一条替换为 `./run-qt5.sh --display vnc`，然后在 Windows 运行 `tools/deploy/start-vnc.cmd`，详见 [连接说明](../tools/deploy/VNC_BRIDGE.md)。两种模式二选一，不自动同步 HDMI 与 VNC 画面；一次只启动一个业务 GUI。

GUI 默认全屏，可用 `./run-qt5.sh --display hdmi --windowed` 调试；显示参数必须放在应用参数之前。省略时沿用 `QT_QPA_PLATFORM`，未设置则默认 HDMI，显式参数优先。`./run-qt5.sh --help` 不启动 Qt，可用于确认板端已更新入口。VNC 模式检查插件和监听端口；不使用纯 TCP 短连接探测旧插件。

切换前在 GUI 停止音频，等待任务结束及 DSP 清理完成，点击“退出”，再用另一显示模式启动。只关闭 Windows 查看器不会结束板端 GUI 或音频；前台启动时，清理完成后也可在原终端按 Ctrl+C 退出。不要与 CLI 音频任务并发加载 DSP 或占用声卡。

## 6. CLI 与回归

运行前退出 GUI 音频任务。文件输入由用户准备，每次创建独立结果目录，失败日志和音频不覆盖。

```sh
cd /home/root/ex04_syslink_dsp/release
EX04_RESULTS=$(mktemp -d ./results.XXXXXX)
./run-rpe.sh file --input input.wav --output "$EX04_RESULTS/spatial.wav"   --algo spatial --elevation 0 --azimuth 90 > "$EX04_RESULTS/file.log" 2>&1
```

实时示例为 `./run-rpe.sh engine --mode 0 --seconds 30`，录音为 `./run-rpe.sh record --seconds 10 --output 新文件.wav`。完整选项使用 `./app_host_rpe --help`，运行中控制见 [引擎协议](../host/engine/PROTOCOL.md)。

离线纯 HRIR 参考校验使用 `tools/rpe/board-acceptance.sh`、`verify_offline.py`；2026-12-10 合并后的“单／双声源空间定位”包含距离与房间处理，使用 `board-room-acceptance.sh`、`room_acceptance.py` 验证。Qt 文件入口映射到 `room`／`room-dual`，实时使用模式 12／13；倍速功能已移除。本轮应配套重建 ARM、DSP 和 Qt，旧验收记录不能代替本轮验证。短参考音频用于数值比较，运动与方向效果另用长音频试听；本地 mock、构建、发布校验、安装和板端运行各按实际结果记录。

逐项操作、模式编号和动态控制见[使用手册](使用手册.md)；回归、音频保管及 Git 同步见[维护与测试](维护与测试.md)。
