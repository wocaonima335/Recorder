# 主要范围

- `queue/`：新增 `RecorderSyncQueue`
- `recorder/`：在对象图中持有同步模块
- `thread/ffaencoderthread.*`：音频固定帧长与时间归一接入
- `thread/ffvencoderthread.*`：视频放行/丢帧与统一时间线接入
- `thread/ffmuxerthread.*`：移除/降级末端主同步逻辑
- `event/ffopensourceevent.cpp`：更新接线

# 设计约束

- 尽量最小侵入，不重写整条录制链
- 不回退当前已稳定的 Phase 2/3 结果
- 优先让同步逻辑“能工作、可验证”，再考虑更复杂的 future work

