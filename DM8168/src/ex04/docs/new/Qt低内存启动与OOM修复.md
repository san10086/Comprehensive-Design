# Qt Linux 低内存音频启动

2026-12-05：用户确认当前源码已通过验收。Linux 音频进程使用 `EX04_POSIX_SPAWN_V1`；部署按 [当前操作说明书](../空间处理与Qt更新编译打包说明书_XFTP.md) 成套更新。

## 当前行为

`frontend_arm/app/AudioProcess.*` 使用 `posix_spawn` 配合 `POSIX_SPAWN_USEVFORK` 启动音频任务，降低低内存 ARM 板上创建子进程的压力。路径与参数独立传入 argv；固定 shell 脚本只处理工作目录，不将业务参数解释为 shell 代码。

启动器保留标准输出／错误日志、停止信号和退出状态。`PipelineRunner` 继续管理固件启动、音频运行、协作停止和固件卸载；非 Linux 平台保留 QProcess 实现。

Qt 波形使用有界缓存和小尺寸扫屏图，避免旧全屏位图带来的额外内存。显示暂停不停止音频；进程退出仍按实际状态清理。

修复前用户确认的内核 OOM 记录保留在 原始证据（本机维护源：`docs/evidence/qt-oom-2026-12-04/README.md`，未随仓库附带）。该记录反映故障发生时的版本，不再作为当前待修复事项；不改写原始日志。
