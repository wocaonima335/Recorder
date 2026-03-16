# 第二轮收口任务包（Phase 2 + Phase 3）

**任务日期**：2026-03-09  
**来源**：`document/第一轮修改总结-Phase0-Phase1.md` 第 6 节“第一轮没有彻底解决，但已经开始收口的问题”  
**目标**：把第一轮遗留的 4 类未完项，拆成第二轮可执行、可验证、可继续并行推进的收口任务；同时把本轮已经顺手落地的修复写清楚，避免重复分析。

---

## 1. 第二轮要解决什么

第一轮之后，剩余问题可以分成两类：

### 1.1 需要继续做架构收口的

1. **统一队列 finish / EOF / closed 协议**
2. **filter / encoder / mux 的真正节点化**
3. **事件循环继续降级，直到退出主录制控制路径**

### 1.2 可以直接落地修补的

4. **自动化测试进程级退出链遗留问题**

---

## 2. 本轮已经顺手处理的两项

在进入第二轮任务包之前，这一轮已经先落了两项“低风险高收益”补丁：

### 2.1 `CaptureScheduler` 进一步脱离事件工厂

已落地文件：

- `recorder/capture_scheduler.cpp`

已做内容：

- `pause()` / `resume()` 不再经由 `EventFactoryManager` 创建事件，而是直接构造 `FFPauseEvent` 并执行；
- `changeVideoSource()` 直接构造 `FFSourceChangeEvent`；
- `changeAudioSource()` 直接构造 `FFAudioSourceChangeEvent`；
- 去掉了 `capture_scheduler.cpp` 对 `EventFactoryManager` 和 `FFEventQueue` 的直接依赖。

这样做的目的很明确：

- 让 scheduler 继续成为真正的控制入口；
- 进一步把“控制命令”从事件循环里抽离；
- 为后续彻底把事件循环降到非关键路径做准备。

### 2.2 自动化测试退出链增加兜底

已落地文件：

- `main.cpp`

已做内容：

- 在 `aboutToQuit` 上增加统一收尾：
  - 清理 `PreviewBridge`
  - 调用 `FFRecorder::getInstance().captureScheduler().stop()`
- `app.exec()` 返回后显式调用 `FFRecorder::destoryInstance()`，把单例释放从“进程退出顺带结束”改为“主线程主动收口”
- 自动化场景的 `[AutoTest] quit` 后增加 1.5 秒兜底强退，避免事件循环未正常退出时测试进程一直挂住

这项处理的定位是：

- 它不是最终的“优雅退出架构”；
- 它是一个**自动测试优先**的稳定性补丁；
- 目的是先保证回归脚本不再被“日志已 quit、进程却不退出”卡死。

本轮已完成验证：

- `start_wait5_stop` 通过
- `start_stop_start_stop` 通过
- `start_then_pause_resume_stop` 通过

---

## 3. 第二轮任务拆解

## 3.1 Issue 1：统一队列 finish / EOF / closed 协议

### 现状

虽然第一轮已经把 stop/start 的主链路打通，但当前仍然同时存在：

- `wakeAllThread()`
- 空包 / 空帧哨兵
- `clearQueue()`
- `m_stop`

这些机制还没有被统一成一套清晰协议。

### 风险

- 同一条队列的“结束语义”仍然是混合的；
- 线程退出判断依赖多个条件组合，后续继续演化时很容易再出现竞态；
- `clearQueue()` 仍然承担一部分协议补洞作用，而不只是异常兜底。

### 第二轮任务

#### `P2-R01`：抽象统一队列结果类型

- 目标：定义统一的队列读写返回语义，例如：
  - `Ok`
  - `Eof`
  - `Closed`
  - `Again`
  - `Error`
- 建议落点：
  - `queue/media_queue_common.h`

#### `P2-R02`：统一 packet queue 协议

- 目标：先从 `FFAPacketQueue` / `FFVPacketQueue` 开始
- 建议文件：
  - `queue/ffapacketqueue.h`
  - `queue/ffapacketqueue.cpp`
  - `queue/ffvpacketqueue.h`
  - `queue/ffvpacketqueue.cpp`

#### `P2-R03`：统一 frame queue 协议

- 目标：再推进到 `FFAFrameQueue` / `FFVFrameQueue`
- 建议文件：
  - `queue/ffaframequeue.h`
  - `queue/ffaframequeue.cpp`
  - `queue/ffvframequeue.h`
  - `queue/ffvframequeue.cpp`

#### `P2-R04`：让 decoder / encoder 线程改用新协议退出

- 目标：把“空包 / 空帧 / nullptr / m_stop”混合退出逻辑逐步替换成统一判断
- 建议文件：
  - `thread/ffadecoderthread.cpp`
  - `thread/ffvdecoderthread.cpp`
  - `thread/ffaencoderthread.cpp`
  - `thread/ffvencoderthread.cpp`

#### `P2-R05`：把主链路中的 `clearQueue()` 从主协议降为异常兜底

- 目标：等协议跑通后，再回头精简 `event/ffopensourceevent.cpp`、`event/ffclosesourceevent.cpp` 中的“协议性清队列”

### 验收标准

- 主链路 stop 不再依赖“清队列才能停住”；
- 消费线程退出条件统一；
- 队列协议能区分“正常结束”和“强制关闭”；
- 第二次 start 不再依赖额外补丁式清理才能稳定工作。

---

## 3.2 Issue 2：filter / encoder / mux 的真正节点化

### 现状

当前 filter / encoder / mux 仍然更像“被拼在一起的一组实现对象”，而不是 fftools 风格的清晰节点：

- filter 线程存在，但节点边界还不够强；
- encoder / mux 仍有一些同步与控制职责混在一起；
- stop/start 是先打通了，但结构还没完全拉直。

### 风险

- 后续一旦继续做 pause/resume、切源、长时间录制，会重新暴露边界不清的问题；
- mux 侧依然承担了部分不该由它主导的同步决策；
- filter 还没有完全成为独立可推理的中间节点。

### 第二轮任务

#### `P3-R01`：冻结 FilterNode 路线

- 目标：明确第二轮继续沿“保留现有 filter thread，但把其节点职责补完整”的路线推进

#### `P3-R02`：把音频 filter thread 补成真正节点

- 建议文件：
  - `thread/ffafilterthread.cpp`
  - `filter/ffafilter.cpp`
  - `thread/ffaencoderthread.cpp`

#### `P3-R03`：把视频 filter thread 补成真正节点

- 建议文件：
  - `thread/ffvfilterthread.cpp`
  - `filter/ffvfilter.cpp`
  - `thread/ffvencoderthread.cpp`

#### `P3-R04`：收缩 mux 职责

- 目标：让 `FFMuxerThread` 更接近“合法包写出器”，而不是继续承担主要同步决策
- 建议文件：
  - `thread/ffmuxerthread.cpp`

### 验收标准

- filter 节点有明确输入 / 输出边界；
- encoder / mux 与 filter 的职责分界更清楚；
- pause/resume 与 stop/start 不再靠跨层补丁维持。

---

## 3.3 Issue 3：事件循环继续降级

### 当前状态

第一轮已经做到：

- 主录制控制不再通过 `main.cpp -> enqueue event` 方式发起；
- `FFMuxerThread::sendCaptureProcessEvent()` 已不再依赖事件队列；
- 本轮又把 `CaptureScheduler` 中的 pause/resume/切源改成了直接事件对象调用。

也就是说，事件循环已经不是主控制路径的核心部件了。

### 第二轮任务

#### `P2-E01`：盘点剩余依赖 `FFEventLoop` / `FFEventQueue` 的路径

- 目标：列出当前仍必须依赖事件队列的调用点

#### `P2-E02`：把剩余控制型事件继续改为直接调用

- 优先清理：
  - 控制命令
  - 状态上报
  - 非必要异步中转

#### `P2-E03`：明确 `FFEventLoop` 的保留边界

- 两种路线二选一：
  - 保留为非关键辅助机制；
  - 或在后续阶段彻底退出主录制系统。

### 验收标准

- 主录制控制链路不再依赖 event loop；
- stop 路径上不再存在“必须 event loop 还活着”的隐含前提；
- `FFEventLoop` 的保留理由和边界可以被清楚说明。

---

## 3.4 Issue 4：自动化测试退出链遗留问题

### 当前状态

本轮已经增加了自动测试退出兜底，但它的性质是：

- **先保证回归不再卡死**
- **再继续追退出链根因**

### 第二轮任务

#### `P2-Q01`：验证兜底是否消除脚本卡死

- 目标：重新运行：
  - `start_wait5_stop`
  - `start_stop_start_stop`
  - `start_then_pause_resume_stop`

#### `P2-Q02`：确认 `aboutToQuit -> app.exec return -> singleton release` 是否完整闭环

- 关键观察点：
  - `[App] aboutToQuit`
  - `[App] app.exec returned`
  - 进程是否在脚本超时前退出

#### `P2-Q03`：如果仍需强退，继续追真正阻塞点

- 优先排查：
  - QML engine 销毁期
  - OpenGL / preview 资源
  - 非 Qt 线程退出顺序
  - 退出阶段仍存活的全局对象

### 验收标准

- 自动测试脚本不再因为进程悬挂失败；
- 理想状态下，强退兜底永远不触发；
- 即使触发，也只限自动测试场景，不影响正常用户退出。

---

## 4. 第二轮建议优先级

### 优先级 A：先闭环验证问题

1. `P2-Q01` 自动化退出链复测
2. `P2-E01` 事件循环剩余依赖盘点
3. `P2-R01` 队列统一结果类型设计

### 优先级 B：先改最核心协议

4. `P2-R02` / `P2-R03` 队列协议统一
5. `P2-R04` decoder / encoder 线程退出协议改造
6. `P2-R05` 精简主链路 `clearQueue()`

### 优先级 C：再拉直中间节点

7. `P3-R02` 音频 filter 节点化
8. `P3-R03` 视频 filter 节点化
9. `P3-R04` mux 职责收缩

---

## 5. 第二轮完成定义

当以下条件满足时，可以认为“第一轮遗留问题已经被真正处理，而不是只被压住”：

- 队列结束语义统一，不再依赖混合 stop 机制；
- filter / encoder / mux 边界更接近节点模型；
- 主控制路径脱离事件循环；
- 自动化录制脚本能稳定退出，不再需要人工 kill；
- 第二轮之后，后续重构可以建立在“协议清楚、边界清楚、验证清楚”的基线上继续推进。
