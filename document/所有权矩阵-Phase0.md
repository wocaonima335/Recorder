# 所有权矩阵（Phase 0）

**目的**：明确当前录制主链路里“谁创建、谁持有、谁停止、谁释放”，为 Phase 0 的止血修复提供唯一依据。

---

## 一级 owner

### `FFRecorder`

- 持有 `FFRecorderPrivate *d`
- 持有 `FFThreadPool *m_threadPool`
- 持有 `FFEventLoop *m_eventLoop`
- 第一轮重构后新增持有 `CaptureScheduler`

### `FFRecorderPrivate`

- 持有所有媒体节点对象
- 持有所有媒体队列对象
- 持有所有媒体线程对象
- 持有 `FFAudioSampler`
- 当前应视为录制主链路对象的唯一释放收口点

---

## 对象级 owner / borrower 对照

| 对象类别 | 典型对象 | 当前创建位置 | 当前真正 owner | 线程 / 事件是否可释放 | Phase 0 结论 |
| --- | --- | --- | --- | --- | --- |
| 音频 demuxer 线程 | `aDemuxerThread[i]` | `FFRecorder::initCoreComponents()` | `FFRecorderPrivate` | 否 | 线程对象只能管理自身线程生命周期 |
| 视频 demuxer 线程 | `vDemuxerThread[i]` | `FFRecorder::initCoreComponents()` | `FFRecorderPrivate` | 否 | 同上 |
| 音频 decoder 线程 | `aDecoderThread[i]` | `FFRecorder::initCoreComponents()` | `FFRecorderPrivate` | 否 | 同上 |
| 视频 decoder 线程 | `vDecoderThread[i]` | `FFRecorder::initCoreComponents()` | `FFRecorderPrivate` | 否 | 同上 |
| filter / encoder / muxer 线程 | `aFilterThread`、`vFilterThread`、`aEncoderThread`、`vEncoderThread`、`muxerThread` | `FFRecorder::initCoreComponents()` | `FFRecorderPrivate` | 否 | 线程对象不应接管业务节点释放 |
| demuxer | `aDemuxer[i]`、`vDemuxer[i]` | `FFRecorder::initCoreComponents()` | `FFRecorderPrivate` | 否 | 只允许被借用与关闭，不允许在线程析构中释放 |
| decoder | `aDecoder[i]`、`vDecoder[i]` | `FFRecorder::initCoreComponents()` | `FFRecorderPrivate` | 否 | 只允许被借用与关闭，不允许在线程析构中释放 |
| filter | `aFilter`、`vFilter` | `FFRecorder::initCoreComponents()` | `FFRecorderPrivate` | 否 | 事件层只允许调用兼容接口 |
| encoder | `aEncoder`、`vEncoder` | `FFRecorder::initCoreComponents()` | `FFRecorderPrivate` | 否 | 事件层只允许调用兼容接口 |
| muxer | `muxer` | `FFRecorder::initCoreComponents()` | `FFRecorderPrivate` | 否 | 统一由 owner 收尾 |
| packet queue | `aDecoderPktQueue[i]`、`vDecoderPktQueue[i]`、`aEncoderPktQueue`、`vEncoderPktQueue` | `FFRecorder::initCoreComponents()` | `FFRecorderPrivate` | 否 | 线程只能 wake / 读取，不能 delete |
| frame queue | `aDecoderFrmQueue[i]`、`vDecoderFrmQueue[i]`、`aFilterEncoderFrmQueue`、`vFilterEncoderFrmQueue` | `FFRecorder::initCoreComponents()` | `FFRecorderPrivate` | 否 | 统一由 owner 释放 |
| 音频采样器 | `audioSampler` | `FFRecorder::initCoreComponents()` | `FFRecorderPrivate` | 否 | stop 过程中允许控制，不允许越权释放 |
| 事件循环 | `FFEventLoop` | `FFRecorder::initCoreComponents()` | `FFRecorder` | 否 | 由 `FFRecorder` 统一停止与销毁 |
| 线程池 | `FFThreadPool` | `FFRecorder::initCoreComponents()` | `FFRecorder` | 否 | 由 `FFRecorder` 统一停止与销毁 |

---

## 当前已识别的所有权冲突

### 线程析构越权释放

- `thread/ffadecoderthread.cpp` 析构中释放了：
  - `aPktQueue`
  - `aDecoder`
- `thread/ffvdecoderthread.cpp` 析构中释放了：
  - `vPktQueue`
  - `vDecoder`
- `thread/ffdemuxerthread.cpp` 析构中释放了：
  - `demuxer`

这些对象同时也会被 `FFRecorderPrivate::~FFRecorderPrivate()` 释放，属于高风险双重释放点。

### 事件层越权控制

- `event/ffopensourceevent.cpp`
- `event/ffclosesourceevent.cpp`
- `event/ffpauseevent.cpp`

这些事件通过 `FFRecorder` getter 直接拿到线程、队列、demuxer、decoder、encoder、muxer，并执行 stop / wake / wait / close / clearQueue。

### UI 层越权控制

- `main.cpp` 直接构造事件
- `main.cpp` 直接 `evt->work()`
- `main.cpp` 直接拼接源切换与 stop 时序

---

## Phase 0 收口原则

- 线程类只负责自身线程生命周期，不负责业务对象释放
- `FFRecorderPrivate` 负责媒体资源最终释放
- `FFRecorder` 负责全局桥接对象的生命周期
- `FFEvent` 只借用上下文，不拥有上下文对象
- UI 入口只允许调用调度器，不允许再直达底层线程 / 事件实现
