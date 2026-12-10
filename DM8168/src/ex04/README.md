# DM8168 ARM／DSP 空间音频系统

本目录是小组仓库中的精简源码副本；维护源位于 `D:\develop\vscode\projects\ex04`。本机测试音频、实验记录和课程材料另行保管，不随本目录同步。

本项目在 DM8168 上实现音频采集、DSP 空间处理、播放及板端 Qt 操作界面。2026-12-05，用户确认本目录现有源码已通过验收；本文档按当前源码整理。重新构建后的产物仍需按部署流程校验，历史日志不代表新产物已经运行通过。

当前业务链路为 **Qt 5.9.7 → ARM 实时引擎 → RPE v5 → C674x DSP**。音频格式为 **44.1 kHz、双声道 PCM16**，常规处理块为 1024 帧。根目录默认 `make` 和 `run.sh` 保留作 SysLink 对照，完整业务构建使用 `tools/rpe/build_full.sh`。

## 从这里开始

| 要做什么 | 阅读入口 |
|---|---|
| 了解目录、模块、算法和实现边界 | [目录与当前实现](docs/目录与当前实现.md) |
| 从 Windows 打包，经过虚拟机构建并部署 | [打包与部署手册](docs/空间处理与Qt更新编译打包说明书_XFTP.md) |
| 操作 Qt、运行 CLI、选择输入音频 | [使用手册](docs/使用手册.md) |
| 修改、回归、保管音频及同步小组 Git | [维护与测试](docs/维护与测试.md) |
| 查看协议、专题实现和历史材料 | [完整文档索引](docs/README.md) |

2026-12-10：已移除倍速处理；距离与房间参数已合并到“单／双声源空间定位”。本轮修改仍需重新构建并完成板端验收。

## 当前功能

| 功能 | 当前行为 |
|---|---|
| 文件处理 | 读取 WAV，处理后保存、试听；支持直通、交换及空间算法 |
| 实时处理 | P2 采集 → DSP → P4 播放；运行中修改参数，独立控制及波形通道 |
| 独立录音 | 采集并保存 WAV，不加载 DSP；实时效果处理本身不写 WAV |
| 单／双声源空间定位 | 710 个测量方向，集成每源距离 1.0～8.0（相对单位）及干声／小房间／大厅 |
| 单源运动 | 圆周／偏心圆、横穿、径向往返、40°斜圈、面前竖圈 |
| Qt 波形和诊断 | 输入／输出 L/R 四轨、WAV 对比、暂停观察、日志和链路诊断 |

单源空间算法使用 `(L+R)/2`；双源算法使用输入左声道作为 A、右声道作为 B，输出左右始终表示左右耳。方向约定为前 0°、右 90°、后 180°、左 270°。静态方向须命中库中的有效方向；运动初始化时另行生成插值节点库。

## 目录概览

```text
ex04/
├─ host/             ARM 应用、ALSA/WAV、实时引擎、RPE 客户端
├─ dsp/              DSP codec、Q15 FIR、房间和运动算法
├─ shared/           ARM/DSP 共用协议、运动配置、HRIR 目录
├─ frontend_arm/     Qt GUI、IPC 示例进程、前端测试
├─ assets/hrir/      必需的 MIT KEMAR HRIR 原始数据和兼容样本
├─ tools/            打包、构建、发布、校验、部署和参考计算脚本
├─ tests/            RPE、空间算法、音频和前端接口测试
├─ docs/             使用／部署／维护说明、专题文档、历史证据
├─ makefile          SysLink 对照入口及 RPE 辅助目标
└─ products.mak      当前 EZSDK、工具链和组件路径
```

`build*/`、`logs/`、`delivery/` 等按构建或打包需要生成，并非每份源码目录都有。`tmp/audio` 含有需保管的音频，不能把整个 `tmp` 视作可随意删除的缓存；Git 忽略也不等于已有备份。

## 已部署板端的启动

下列命令由用户在板端执行，前提是已按部署手册安装成套产物，Qt、字体、显示和声卡环境就绪：

```sh
cd /home/root/ex04_syslink_dsp/release
sh checksums.sh check
./app_host_rpe engine --check
/etc/init.d/matrix-gui-e stop
./run-qt5.sh --display hdmi
```

远程操作时将最后一条替换为 `./run-qt5.sh --display vnc`，再按 [VNC 连接说明](tools/deploy/VNC_BRIDGE.md) 打开 Windows 查看器。两种模式二选一；切换前停止音频、等待 DSP 清理并退出 GUI。省略显示参数时兼容 `QT_QPA_PLATFORM`，未设置则默认 HDMI。

每一步成功后再执行下一步。GUI 和 CLI 音频任务不能并发占用声卡或加载 DSP。正常启动沿用系统混音器配置；当前板卡使用 P2 同侧采集、ARM 软件左右交换、P4 交叉输出，详见[使用手册](docs/使用手册.md)。

## 构建与交付约定

验证环境为 TI EZSDK 5.05、RPE 1.00.00.12、ARM 2014.05、C674 CGT 7.3.1、Qt 5.9.7。Windows 使用 `python tools/rpe/package_source.py --tag 新标签` 生成精简源码包；用户通过 Xftp 手动上传至虚拟机 `/tmp`，解压至 `/home/user/ex04` 后构建。

rootfs 安装目标固定，板端运行目录固定为 `/home/root/ex04_syslink_dsp/release`。源码替换前的路径检查、完整命令及产物校验均见[部署手册](docs/空间处理与Qt更新编译打包说明书_XFTP.md)，不要直接套用早期研究文档的旧包或旧固件命令。
