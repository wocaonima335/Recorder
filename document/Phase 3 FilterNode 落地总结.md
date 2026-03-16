# Phase 3 FilterNode 落地总结

**文档日期**：2026-03-15  
**对应阶段**：Phase 3：把 filter 变成真正节点  
**对应蓝图**：`document/fftools 对照版重构蓝图.md`  
**对应任务包**：`document/第二轮收口任务包-Phase2-Phase3.md`

---

## 1. 这轮想解决什么

Phase 2 完成后，项目已经有了统一边队列协议，但 `filter` 仍然处在一种“类和线程都存在、协议也补了、却还没有完全成为主链真实节点”的过渡状态。

这一轮 Phase 3 的目标，是把下面两件事真正做实：

1. **让音频/视频 filter 成为录制 DAG 中真实存在的节点**
2. **继续清理旧控制旁路，让主控制链稳定收口到 `CaptureScheduler -> CaptureSession -> FFRecorder`**

这轮不是去做复杂滤镜效果，而是先把**节点位置、输入输出边、暂停控制、EOF/stop 传播**这些骨架问题打通。

---

## 2. 落地后的当前结构

### 2.1 控制层

当前控制入口已经收口为：

`QML / main.cpp -> CaptureScheduler -> CaptureSession -> FFRecorder`

对应代码入口：

- `main.cpp`
- `recorder/capture_scheduler.h`
- `recorder/capture_scheduler.cpp`
- `recorder/capture_session.h`
- `recorder/capture_session.cpp`
- `recorder/ffrecorder.h`
- `recorder/ffrecoder.cpp`

其中：

- `CaptureScheduler` 负责状态机、start/stop/pause/resume/source-change
- `CaptureSession` 负责“一次录制”的 create/start/requestStop/join/release
- `FFRecorder` 负责资源持有、filter 重绑、队列清理、采样器与 UI 属性桥接

### 2.2 视频主链

当前视频录制主链已经变为：

`Demuxer -> FFVPacketQueue -> FFVDecoderThread -> FFVDecoder -> FFVFrameQueue(解码帧) -> FFVFilterThread -> FFVFilter -> FFVFrameQueue(编码输入帧) -> FFVEncoderThread -> FFVEncoder -> FFVPacketQueue -> FFMuxerThread -> FFMuxer`

关键落点：

- `event/ffopensourceevent.cpp`
- `thread/ffvdecoderthread.cpp`
- `thread/ffvfilterthread.cpp`
- `filter/ffvfilter.cpp`
- `thread/ffvencoderthread.cpp`
- `thread/ffmuxerthread.cpp`

### 2.3 音频主链

当前音频录制主链已经变为：

`Demuxer -> FFAPacketQueue -> FFADecoderThread -> FFADecoder -> FFAFrameQueue(解码帧) -> FFAFilterThread -> FFAFilter -> FFAFrameQueue(编码输入帧) -> FFAEncoderThread -> FFAEncoder -> FFAPacketQueue -> FFMuxerThread -> FFMuxer`

关键落点：

- `event/ffopensourceevent.cpp`
- `thread/ffadecoderthread.cpp`
- `thread/ffafilterthread.cpp`
- `filter/ffafilter.cpp`
- `thread/ffaencoderthread.cpp`
- `thread/ffmuxerthread.cpp`

---

## 3. 本轮具体做了什么

## 3.1 把 filter 真正接回主链

### 视频侧

当前视频链不再让 decoder 直接把帧送给 encoder，而是显式经过：

- `FFVFilterThread`
- `FFVFilter`
- `vFilterEncoderFrmQueue`

对应接线点在：

- `event/ffopensourceevent.cpp`
  - `vFilterThread->init(...)`
  - `vFilter->init(...)`
  - `vEncoderThread->init(..., vFilterEncoderFrmQueue)`

这意味着视频 filter 已经不是“摆设类”，而是主链里的真实节点。

### 音频侧

当前音频链也不再让 decoder frame queue 直接成为 encoder 输入，而是显式经过：

- `FFAFilterThread`
- `FFAFilter`
- `aFilterEncoderFrmQueue`

对应接线点在：

- `event/ffopensourceevent.cpp`
  - `aFilter->initalize(...)`
  - `aFilterThread->init(...)`
  - `aEncoderThread->init(..., aFilterEncoderFrmQueue)`

这意味着音频 filter 节点已经被真正插入 DAG。

---

## 3.2 保持“先接图，再补滤镜效果”的策略

这轮 Phase 3 采用的是**最小可落地策略**：

- 视频 filter：**pass-through 真节点**
- 音频 filter：**单源转发真节点**

也就是说，这轮优先保证：

- 节点在主链上真实存在
- stop / EOF / pause / resume 可以穿过 filter 节点
- encoder 的输入边稳定落到 filter 输出边

而不是在这一轮强行完成：

- 双音频源混音
- 复杂视频滤镜图
- overlay / scale / amix 等完整滤镜效果链

这样做的好处是：

1. **先把结构改对**
2. **先把 stop/start/pause/resume 打稳**
3. **后续再补滤镜能力时，不需要再改主链拓扑**

---

## 3.3 把 pause / resume 真正下发到 filter 节点

在 Phase 3 之前，pause/resume 更偏向 encoder 线程行为。

这一轮之后：

- `FFVFilterThread` 支持 `onPauseChanged(...)`
- `FFAFilterThread` 支持 `onPauseChanged(...)`
- `FFRecorder::applyPauseState(...)` 统一把 pause/resume 广播到 filter 和 encoder
- `CaptureScheduler::pause()/resume()` 直接调用 `FFRecorder::applyPauseState(...)`

这带来的结构收益是：

- pause/resume 不再只影响编码器
- filter 节点也能感知暂停状态
- 主控制链进一步脱离旧事件包装器

---

## 3.4 清理旧控制旁路

这是本轮收口里非常关键的一部分。

### 之前的残留问题

虽然 `CaptureScheduler/CaptureSession` 已经建立，但仓库里仍保留了很多旧控制残留：

- `FFRecorder::startControlLoop()`
- `FFEventLoop`
- `FFEventQueue`
- `FFThreadPool`
- `FFPauseEvent`
- `FFSourceChangeEvent`
- `FFAudioSourceChangeEvent`
- `eventfactory*`
- `abstracteventfactory.h`
- `eventcategory.h`

这些内容会带来一个坏处：

> **新同学很难判断“当前真实主链”到底是哪条。**

### 本轮处理结果

本轮已经完成下面几项收口：

1. `CaptureScheduler` 不再依赖：
   - `FFPauseEvent`
   - `FFSourceChangeEvent`
   - `FFAudioSourceChangeEvent`

2. `CaptureSession` 不再依赖：
   - `FFEventQueue::clearQueue()`
   - `FFThreadPool::waitForIdle()`
   - “control loop 是否运行”的旧判断

3. `FFRecorder` 不再保留：
   - `startControlLoop()`
   - `isControlLoopRunning()`
   - `FFEventLoop`
   - `FFThreadPool`

4. 仓库级物理清理：
   - 删除 `event/ffeventloop.*`
   - 删除 `event/ffpauseevent.*`
   - 删除 `event/ffsourcechangeevent.*`
   - 删除 `event/ffaudiosourcechangeevent.*`
   - 删除 `queue/ffeventqueue.*`
   - 删除 `thread/ffthreadpool.*`
   - 删除 `event/eventfactory*`
   - 删除 `event/abstracteventfactory.h`
   - 删除 `event/eventcategory.h`
   - 删除 `main.cpp` 中 `event/eventfactorymanager.h` 的 dead include

### 当前保留的 event 文件

本轮之后，`event/` 目录只保留仍然参与主链的事件：

- `ffevent.*`
- `ffopensourceevent.*`
- `ffclosesourceevent.*`
- `ffprocessevent.*`

这意味着当前事件层已经收缩成：

- **source 级 open/close**
- **录制计时文本更新**

而不再承担主控制路由职责。

---

## 4. 为什么这一轮很重要

这一轮真正的价值，不只是“删了几组旧文件”。

它的意义在于：

### 4.1 当前项目终于更接近“控制面 / 数据面分离”

- 控制面：`CaptureScheduler -> CaptureSession -> FFRecorder`
- 数据面：`demux -> decode -> filter -> encode -> mux`

这比以前“控制和数据都混在事件系统里”清晰得多。

### 4.2 FilterNode 的位置终于固定下来

后续无论要做：

- 视频滤镜图
- 音频混音
- 音量调节
- overlay
- scale
- amix

都不需要再重做主链接线。

### 4.3 为后续同步层和 mux 收口继续铺路

Phase 2 已经把边协议打稳了；
Phase 3 现在把 filter 节点位置也打稳了；
这意味着后面要继续做：

- RecorderSyncQueue
- pre-mux / mux coordinator
- 完整 stop/drain/trailer

就有了稳定的主链基础。

---

## 5. 这轮之后项目的当前边界

这轮虽然把结构收了很多，但还没有完全结束 Phase 3 的所有深层目标。

当前边界如下：

### 已经做到的

- filter 成为主链真实节点
- pause/resume 直达 filter/encoder
- 控制旁路进一步收口
- 旧事件环和工厂簇被物理清理
- 录制主链回归保持通过

### 还没有做完的

- 视频 filter 还主要是 pass-through 节点
- 音频 filter 还主要是单源直通节点
- 双音频源混音还不是当前主链默认实现
- 更完整的 `FilterNode` 控制命令体系还可以继续内聚

---

## 6. 本轮验证结果

本轮继续沿现有自动化脚本做回归验证：

- `tools/run_record_flow_tests.ps1`

覆盖场景：

1. `start_wait5_stop`
2. `start_stop_start_stop`
3. `start_then_pause_resume_stop`

验证结果：

- 三个场景继续通过
- 说明这轮“删除旧旁路 + 保留当前主链”的操作没有伤到 stop/start/pause/resume 主链

---

## 7. 现在新同学应该怎么理解项目

如果要快速理解当前项目，不要再从“事件工厂”和“事件队列”切入。

当前最正确的理解方式是：

### 先看控制层

1. `main.cpp`
2. `recorder/capture_scheduler.*`
3. `recorder/capture_session.*`
4. `recorder/ffrecorder.*`

### 再看数据主链

1. `event/ffopensourceevent.cpp`
2. `queue/media_queue_common.h`
3. `queue/ffboundedqueue.h`
4. `thread/*decoderthread.cpp`
5. `thread/*filterthread.cpp`
6. `thread/*encoderthread.cpp`
7. `thread/ffmuxerthread.cpp`

### 最后看最近问题闭环

1. `document/屏幕预览与播放首帧冻结问题复盘.md`
2. `document/暂停恢复时间戳修复复盘.md`
3. `document/Phase 2 统一边队列协议落地总结.md`

---

## 8. 一句话总结

> **Phase 3 当前已经完成了“把 filter 接成真实节点 + 把旧控制旁路继续清空”的关键收口，项目主链现在更接近一个清晰的、以 `CaptureScheduler/CaptureSession` 驱动的录制 DAG。**

