# 建议实现路线

1. 新增 `RecorderSyncQueue`，作为共享同步模块，而不是额外线程
2. 音频 encoder 线程把 filter 输出帧送入 sync queue，由 sync queue 产出固定帧长音频帧与连续音频时间轴
3. 视频 encoder 线程从 sync queue 获取“当前音频时钟 + 视频放行判定”，超前过多则丢帧
4. mux 线程只负责首包基准归一、按时间戳交织、写 trailer，不再持有 `AdaptiveSync`
5. pause/resume 的时间连续性不再依赖 encoder 内 wall-clock 扣时，而是依赖 sync queue 的统一时钟

