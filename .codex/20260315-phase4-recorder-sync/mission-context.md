# 任务背景

- 目标：执行 Phase 4，引入 `RecorderSyncQueue`。
- 依据文档：
  - `document/fftools 对照版可执行任务清单.md`
  - `document/fftools 对照版重构蓝图.md`
- 本轮目标：
  - 把主同步从 `FFMuxerThread` 前移
  - 以音频为 limiting stream
  - 引入固定音频帧长与时间基归一
  - 引入视频放行/丢帧策略
  - 把 pause/resume 的时间连续性集中到同步模块
- 交付要求：
  - 代码可编译
  - 现有主回归脚本继续通过
  - 最后给出本轮落地说明与边界

