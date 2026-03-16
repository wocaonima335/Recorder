# 录制 stop 路径 drain-abort 双语义接口复盘

**记录日期**：2026-03-16  
**问题范围**：在 Phase 4 `RecorderSyncQueue` 与统一 EOF/drain 收口继续推进之后，把 `demuxer / decoder / encoder` 三层补成明确的 `graceful drain` 与 `abort` 双语义接口。  
**结论状态**：已完成接口补齐，已重新构建，已通过主录制链回归验证。

---

## 1. 这轮为什么要做

在前几轮修复里，录制主链已经逐步从“靠时序碰巧收尾”转向“按队列 EOF / drain 协议收尾”，但底层接口仍然存在一个明显缺口：

1. **正常停录** 和 **异常中止 / 初始化回滚** 还共用大量 `stop()` / `wakeAllThread()` 老接口；
2. 从调用点很难直接看出：
   - 这次是要“尽量把剩余数据排完再退出”；
   - 还是要“立刻打断、尽快解阻塞、允许丢尾部数据”；
3. 一旦后续继续重构 `CaptureSession`、`FFCloseSourceEvent`、`FilterNode` 或 `MuxerThread`，这类语义混叠会再次把 stop 路径拖回不稳定状态。

所以这轮的目标不是简单改名，而是把下层链路收口成两条明确语义：

- **`graceful drain`**：用于正常停录；
- **`abort`**：用于异常、重置、初始化失败回滚。

---

## 2. 这轮之前的核心歧义

这轮开始前，项目里已经部分引入了队列 finish / close 语义，但在 `demuxer / decoder / encoder` 三层仍然存在以下问题：

### 2.1 接口名字不能表达真实意图

很多地方仍然沿用：

- `stop()`
- `wakeAllThread()`

但这两个名字本身并不能回答最关键的问题：

- 是要给下游发送 **EOF / finish**，让线程把缓冲数据排干净？
- 还是要直接 `close(RequestedStop)`，只求线程尽快退出？

### 2.2 stop 收尾 owner 仍然容易越界

如果下层对象没有明确的双语义接口，上层很容易在 stop 路径里做错两类事情：

1. 把“通知结束”和“真正释放资源”混在一起；
2. 把 source 级关闭、encoder 排空、muxer trailer 收尾混在同一个节点里做。

这正是之前多轮 stop 卡死、文件尾部不完整、重复 stop/start 不稳定的根源之一。

### 2.3 第一次落地时还曾短暂把 stop 路径打挂

这轮第一次改造中，`graceful drain` 曾短暂引入一个副作用：

- stop 卡在 `FFCloseSourceEvent -> video demuxer drain`

这说明一个关键事实：

> `requestDrainStop()` 不能既承担“发出 drain 意图”，又同时承担“立刻走资源销毁路径”。

否则就很容易把 demux 线程还没自然退出、`av_read_frame()` 还没退出来时的状态打乱，最终表现为 stop 卡死。

---

## 3. 这轮最终收口的语义定义

### 3.1 `graceful drain`

用于**正常停录**，其含义是：

1. 上游停止继续生产新数据；
2. 队列向下游表达“到达流尾”，优先使用 `sendFinish()`；
3. 下游线程继续消费队列中已存在的数据；
4. encoder 在收到 EOF 后执行 `finish()`，把 codec 内部缓存包排空；
5. muxer 在音视频都完成后写 trailer，完成文件收尾。

这条路径追求的是：

- 时间线完整；
- 尾包不丢；
- 输出文件可正常播放；
- 正常 stop 不靠运气。

### 3.2 `abort`

用于**初始化失败、异常回滚、重置 teardown、用户强制中止类场景**，其含义是：

1. 立刻停止线程继续等待；
2. 相关队列执行 `close(MediaQueueCloseReason::RequestedStop)`；
3. 任何阻塞中的 `receive()` / `wait()` 尽快解开；
4. 不保证把 codec / mux 尾部数据全部排干净。

这条路径追求的是：

- 尽快解阻塞；
- 尽快回收；
- 不把异常 teardown 变成新的卡死点。

---

## 4. 本轮按层改了什么

## 4.1 Demuxer 层

相关文件：

- `demuxer/demuxer.h`
- `demuxer/demuxer.cpp`
- `thread/ffdemuxerthread.h`
- `thread/ffdemuxerthread.cpp`

核心改动：

1. `Demuxer` 增加显式接口：
   - `requestDrainStop()`
   - `requestAbort()`
2. `requestDrainStop()` 只负责：
   - 标记 `stopFlag`
   - 标记 `drainRequested`
   - 给音视频 packet queue 发送 `sendFinish()`
3. `requestAbort()` 只负责：
   - 标记 stop
   - 直接把相关 packet queue `close(RequestedStop)`
4. 真正的 `fmtCtx` 关闭仍在 `close()` 中执行，而不是在 `requestDrainStop()` 里抢先做。

这一点非常关键，因为它把：

- **“发出 drain 意图”**
- **“真正销毁 demux 资源”**

明确拆开了。

对应线程层：

- `FFDemuxerThread::requestDrainStop()` 透传到 `demuxer->requestDrainStop()`
- `FFDemuxerThread::requestAbort()` 透传到 `demuxer->requestAbort()`
- `wakeAllThread()` 退化为兼容入口，实际转到 `requestAbort()`

另外，这轮还顺手修了一个小细节：

- `thread/ffdemuxerthread.cpp` 里的 `peekStop()` 改成 `memory_order_acquire`

这不是主因修复，但让线程状态读取语义更规范。

## 4.2 Decoder 层

相关文件：

- `decoder/ffadecoder.h`
- `decoder/ffadecoder.cpp`
- `decoder/ffvdecoder.h`
- `decoder/ffvdecoder.cpp`
- `thread/ffadecoderthread.h`
- `thread/ffadecoderthread.cpp`
- `thread/ffvdecoderthread.h`
- `thread/ffvdecoderthread.cpp`

核心改动：

1. audio/video decoder 对象都增加：
   - `requestDrainStop()`
   - `requestAbort()`
2. decoder 线程层同样增加双语义接口；
3. `abort` 路径下，线程会主动关闭 packet queue，确保阻塞接收立刻退出；
4. `drain` 路径下，decoder 对象本身目前仍主要作为**语义标记接口**存在，真正的 drain 触发仍依赖：
   - 上游 packet queue `sendFinish()`
   - decoder 线程在收到 EOF 后调用 `decode(nullptr)`
   - 再向 frame queue 发 finish。

也就是说，这一层已经完成了**接口语义的对齐**，但它的 drain 本质仍然是：

> “以队列 EOF 为主导，而不是 decoder 对象内部主动冲刷。”

这是一个重要边界，需要如实记录。

## 4.3 Encoder 层

相关文件：

- `encoder/ffaencoder.h`
- `encoder/ffaencoder.cpp`
- `encoder/ffvencoder.h`
- `encoder/ffvencoder.cpp`
- `thread/ffaencoderthread.h`
- `thread/ffaencoderthread.cpp`
- `thread/ffvencoderthread.h`
- `thread/ffvencoderthread.cpp`

这是本轮最后补齐的一层。

在这轮之前，encoder 对象层其实只有比较明确的 `abort` 方向，还缺一个和 demuxer / decoder 对齐的显式 `requestDrainStop()`。

本轮补齐后：

1. audio/video encoder 对象都新增：
   - `requestDrainStop()`
   - `requestAbort()`
2. encoder 线程层的 `requestDrainStop()` 会继续把语义向 encoder 对象透传；
3. `requestAbort()` 则明确关闭输入 frame queue，并让 encoder packet queue 走 `RequestedStop` 关闭。

同样需要说明一个边界：

> 当前 encoder 对象层的 `requestDrainStop()` 主要也是语义标记接口；真正的 codec drain 依赖线程在收到 frame queue EOF 后调用 `finish()`。

这意味着：

- 接口层已经统一；
- 执行层已经稳定；
- 但 drain 仍然主要由**队列 EOF 驱动**，不是 encoder 对象自己“接到 requestDrainStop 就立刻冲刷”。

这在当前架构下是合理且稳定的。

---

## 5. Stop 路径 owner 是怎么重新清楚起来的

这轮改动不是孤立的，它建立在前面几轮已经做过的 owner 收口基础上。

当前路径可以概括为：

1. `FFRecorder::stopRecord()` 只冻结控制平面，不再直接把整条媒体链强杀；
2. `FFCloseSourceEvent` 负责 source 级关闭，并按 drain 语义逐层收口：
   - demuxer
   - decoder
   - filter
   - encoder
3. `CaptureSession` 负责 session 级 muxer finalization；
4. 初始化回滚 / reset teardown 仍然允许走 abort 语义。

其中比较关键的两个收口点分别是：

- `recorder/ffrecoder.cpp`
  - 明确打印：`[FFRecorder] pipeline drain delegated to CaptureSession`
- `recorder/capture_session.cpp`
  - 在 source 关闭完成后执行 `finalizeMuxer()`

这使得“谁负责关 source、谁负责 trailer、谁有权中止”边界更清楚了。

---

## 6. 本轮实现过程中最关键的经验

这轮最有价值的经验不是“又加了两个接口”，而是下面这条：

> **在 stop 路径里，`requestDrainStop()` 和 `close()` 绝不能混为一谈。**

更具体地说：

### 6.1 `requestDrainStop()` 应该是“发出意图”

它应该做的，是：

- 标记 drain；
- 给队列发 finish；
- 让线程自己走到自然退出点。

### 6.2 `close()` 应该是“善后释放资源”

它应该发生在：

- 线程已经 `wait()` 返回之后；
- 或者可以确认不会再有并发访问之后。

如果把这两件事混在一起，就很容易在：

- demux 仍在 `av_read_frame()`
- decoder 仍在 `receive_frame()`
- encoder 仍有内部缓存

的瞬间提前销毁资源，最终把 stop 路径打成新的死锁或僵死点。

---

## 7. 证据链

这轮不是只停留在接口设计层，而是经过了实际构建和脚本回归验证。

## 7.1 构建通过

本轮修改后，重新构建：

- `build_stopfix1312/appbandicam.exe`

结果：构建通过。

## 7.2 正常 stop 已经能完整走到 muxer finalize

关键日志来自：

- `build_stopfix1312/test-logs/start_wait5_stop.log:11366`
- `build_stopfix1312/test-logs/start_wait5_stop.log:11367`
- `build_stopfix1312/test-logs/start_wait5_stop.log:11503`
- `build_stopfix1312/test-logs/start_wait5_stop.log:11555`
- `build_stopfix1312/test-logs/start_wait5_stop.log:11560`

可以看到正常 stop 的完整收口顺序：

1. `FFCloseSourceEvent` 开始 close；
2. 先进入 `video demuxer drain`；
3. 再进入 `audio demuxer drain`；
4. 然后 `CaptureSession` 完成 `muxer finalized`；
5. 最后 `AutoTest quit`。

这条证据链说明：

- stop 不再卡在 demux drain；
- mux trailer 已经能稳定写完；
- 应用能正常退出。

## 7.3 重复 stop/start 仍然通过

关键日志来自：

- `build_stopfix1312/test-logs/start_stop_start_stop.log:7210`
- `build_stopfix1312/test-logs/start_stop_start_stop.log:18008`
- `build_stopfix1312/test-logs/start_stop_start_stop.log:18011`

说明：

- 两次 stop 都能回到 `Stopping -> Idle`
- 脚本最终能正常 `quit`

这说明本轮改动没有把“第二次 stop”这条历史脆弱链重新打坏。

## 7.4 pause/resume 场景未被误伤

关键日志来自：

- `build_stopfix1312/test-logs/start_then_pause_resume_stop.log:395`
- `build_stopfix1312/test-logs/start_then_pause_resume_stop.log:508`
- `build_stopfix1312/test-logs/start_then_pause_resume_stop.log:7220`

说明：

- pause 能进入 `Running -> Paused`
- resume 能回到 `Paused -> Running`
- 最终仍然正常退出

这说明本轮 stop 语义改造没有误伤 pause/resume 主链。

---

## 8. 验收结果

本轮使用：

- `tools/run_record_flow_tests.ps1`

重新验证三条主场景：

1. `start_wait5_stop`
2. `start_stop_start_stop`
3. `start_then_pause_resume_stop`

结果全部通过。

因此当前可以确认：

1. **正常停录** 已经具备明确的 drain 语义；
2. **异常 / 初始化回滚** 已经具备明确的 abort 语义；
3. 主录制链 stop/start 与 pause/resume 没有被这轮接口改造误伤。

---

## 9. 当前边界与未完成项

虽然这轮已经落地，但仍有几个边界需要明确：

### 9.1 decoder / encoder 对象层的 drain 目前仍偏“语义接口”

也就是说：

- `requestDrainStop()` 现在已经有了明确入口；
- 但真正驱动 drain 的仍是队列 EOF 和线程层 `finish()` / `decode(nullptr)`。

这并不是 bug，但意味着后续如果继续深推“节点化 stop 协议”，可以考虑让对象层也具备更实义的 drain 能力。

### 9.2 filter / muxer 层还没有完全对齐同一套双语义接口命名

当前：

- `demuxer / decoder / encoder` 三层已经明确；
- `filter / muxer` 仍有部分 `stop()` / `wakeAllThread()` 旧接口保留。

这不会阻止当前主链稳定运行，但如果要把整条链进一步统一，下一刀应该继续往 `filter / muxer` 方向推进。

### 9.3 当前仍有两条独立 warning 没在本轮处理

包括：

- `libx264` option parse warning
- `dshow` `rtbufsize` near full warning

这两条不属于本轮 drain/abort 双语义接口问题，但值得后续单独收口。

---

## 10. 一句话总结

这轮真正完成的不是“把 stop 改了几个名字”，而是：

> **把录制 stop 路径从“旧 stop/wake 混用”的隐式行为，收口成了 `graceful drain` 与 `abort` 两条可读、可验证、可继续演进的明确协议。**

这为后续继续统一 `filter / muxer` stop 协议，以及进一步稳定长录制、异常回滚和多轮 start/stop 行为，打下了更清晰的接口基础。
