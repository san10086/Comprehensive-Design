# 单声源运动控制（EX04_MOTION_3D_FIXED_V1）

模式 14 `motion`，RPE 握手/配置版本 5；模式 8 已停用，`orbit` 不再接受。
输入 `(L+R)/2`，输出为双耳；复用干声、小房间、大厅及最终一次 PCM16 量化。

## 完整配置

```text
set-motion ROOM TYPE PERIOD_MS RADIUS EXTENT OFFSET NEAR FAR BEARING CW PAUSED RESTART ECCENTRICITY
```

- ROOM=0/1/2；TYPE=1圆周/2横穿/3径向/4固定40°斜圈/5面前竖直圆。
- PERIOD_MS=4000..60000，是完整往返/完整一圈的周期；横穿单程为其一半。
- 尺寸为相对距离十分位；RADIUS=10..80；EXTENT、OFFSET=10..70 且平方和≤6400。
- ECCENTRICITY=0..35，仅圆周生效；圆心沿轨迹后方偏移，随 BEARING 旋转。圆周还需 RADIUS−ECCENTRICITY≥10、RADIUS＋ECCENTRICITY≤80，保证包围头部且整圈距离在 1～8 内。旧 12 字段命令拒绝，不补默认字段。
- NEAR≥10、FAR≤80、FAR≥NEAR；BEARING=0..359；CW=1顺时针/0逆时针（仅圆周使用）。
- PAUSED=0运动/1冻结位置但继续声音；RESTART=0..2147483647，变化时回到轨迹起点，50 ms 位置过渡。
- TYPE=4/5 只使用周期、暂停、重新开始及房间；尺寸、偏心、朝向、顺逆时针字段规范化为默认值，不影响固定几何。斜圈半径2、前+40°后−40°、左右0°；面前竖圈 y=3、x=2sinθ、z=2cosθ，整圈 y>0；尺寸为相对单位。

控制仍使用 v1 Unix 数据报 envelope 和单个待确认配置，不增加音频 RPC。
块边界应用，返回 `applied_sequence`；Qt 最多每 100 ms 提交并只保留最新待发目标。
暂停、恢复、周期/尺寸/轨迹及房间修改均保留 FIR、反射与混响历史；切出/切入运动模式沿用模式切换重置。
丢块/xrun 的历史重置也重启轨迹相位；停止及离线补尾前冻结位置。

状态增加 `motion_type/period/radius/extent/offset/near/far/bearing/clockwise/paused/restart/eccentricity/phase`。
`motion_phase` 为当前完整周期内已处理的音频帧数；其他键分别带 `motion_` 前缀，
`motion_period` 单位 ms，尺寸单位十分位。Qt 显示处理相位，不表示已经从耳机播放。
位置修改的 50 ms 过渡及房间预设过渡纳入 `transition`；正常持续运动不令稳态统计永久失效。

CLI 选项：`--trajectory circle|line|radial|tilted40|front-circle`（也接受 1..5）、`--period-ms`、
`--radius-tenths`、`--eccentricity-tenths`、`--extent-tenths`、`--offset-tenths`、`--near-tenths`、`--far-tenths`、
`--bearing`、`--clockwise`、`--motion-paused`、`--restart`。file/audio 使用 `--algo motion`；
engine 使用 `--mode 14`。文件渲染的房间用 dry/small/hall，引擎用 0/1/2。

默认：圆周半径 2、偏心量 0、12 s/圈、前方起步、顺时针；横穿默认 x=±4/y=1.5，
Qt 选择横穿时周期 16 s；径向默认前方 1～6，周期 12 s。CLI 统一默认周期 12 s，
要复现横穿演示须显式设置 `--period-ms 16000`。

偏心圆在轨迹局部坐标使用 x=R sin(θ)、y=R cos(θ)−E，逆时针取负 θ，再按 BEARING 旋转。
方位根据相对头部的 atan2(x,y) 计算，距离取 sqrt(x²+y²)，不能直接把圆周相位当作方位。
E=0 保留原同心圆计算路径。运行中偏心量修改沿用 50 ms 位置过渡；暂停时冻结，恢复后再过渡。

## RPE v5 和资源

完整配置仍为 4204 字节，MotionConfig 48 字节。握手及 MotionBank 布局升级 v5，Qt/ARM/DSP 必须成套升级，旧版本握手拒绝。
初始化额外上传 245780 字节 RpeMotionBank（120×双耳×512 PCM16＋20字节头），
经 SharedRegion 2 非缓存区传递、DSP Cache_inv 和完整长度/版本/FNV 校验。
DSP 在 IALG 实例内保存逆序系数，ARM 会话缓存保留自然序系数；所有音频模式初始化时预加载，
因此实时切到运动也不读 HRIR 文件。每块仍只调用一次 RPE process。

原三条轨迹保留72个水平5°节点；新轨迹各24个圆周相位节点（15°间隔），ARM 初始化时按实际方位/仰角，从相邻仰角层及该层不等间距方位插值生成。不会把仰角直接加到方位上。
DSP 新轨迹按圆周相位索引各自的24节点库；旧轨迹仍按方位索引水平库。相邻节点对同一 FIR 历史计算并逐样本混合，跨整圈连续。
不同轨迹库切换及新轨迹重新开始时，冻结当前实际滤波器并做50 ms交叉淡化；打断淡化时从当前混合响应继续。暂停冻结位置与淡化进度，恢复后过渡，保留 FIR 和房间历史。
稳态仍为两组双耳 FIR，淡化期间增加一组双耳 FIR；没有逐块文件读取或大块内存分配。此法保留测量 HRIR 的双耳差异，
但不进行个体化、ITD 对齐或距离相关 HRTF。方向听感和过渡质量需板端耳机验收。

房间模块继续限制 128 KiB；含运动缓存的完整 RpeSpatial 实例改用 384 KiB 上限断言。
单独系数库240 KiB，比v4增加96 KiB；ARM 常驻库与初始化 SharedRegion 临时包也各增加96 KiB。使用现有 FIR 系数区保存淡化起点，不另加完整库。
本地 sizeof(RpeSpatial)=392528，低于原384 KiB上限393216；实际 TI 布局、堆分配和峰值性能仍须真实 SDK/板端验证。
不加入多普勒、传播延迟、任意三维轨迹、倾角调节、双源运动或头部跟踪。

三维轨迹与 HRIR 回归见 [test_motion3d.py](../../tests/rpe/test_motion3d.py)，成套构建入口为 [build_full.sh](../../tools/rpe/build_full.sh)。
