# Phase 4 RecorderSyncQueue 长录制动态场景修复复盘

**记录日期**：2026-03-15  
**问题范围**：Phase 4 `RecorderSyncQueue` 接入后，“长录制 + 动态画面”专项验收最初失败，随后继续暴露 stop 收尾不稳定的问题。  
**结论状态**：已完成定位、已完成修复、已通过主链路回归与 60 秒长录制专项验收。

---

## 1. 本轮要解决什么

Phase 4 的目标不是再修一次“能不能录”，而是把录制链收口到：

1. **长录制时音视频时间轴仍然稳定**；
2. **动态画面确实进入采集、编码、预览和输出文件**；
3. **stop 路径不再靠偶然时序收尾，而是尽量遵循统一的 EOF/drain 协议**。

这轮真正需要打穿的，不是单点 bug，而是一条完整失败链：

- 专项脚本以为自己造了动态场景，但采集源没有看到；
- 改完造景之后，文件又出现 `moov atom not found`；
- 修完文件收尾后，又发现长录制里大部分视频帧被前置同步策略丢掉；
- 最后还要确认 stop/start、pause/resume 主链路没有被误伤。

---

## 2. 失败链分了哪几个阶段

### 2.1 第一阶段：专项脚本没有真正造出“被采集源看到的动态场景”

最早的专项脚本依赖外部全屏变色 overlay。

但从当时的失败产物可以看出，上游输入并没有发生有效变化：

- 失败产物：`build_stopfix1312/test-logs/phase4-long-record-20260315-060206`
- 指标：
  - `DemuxUnique = 1`
  - `EncoderUnique = 1`
  - `PreviewUnique = 1`
  - `FormatDuration = 13.098667`
  - `AudioDuration = 13.098667`
  - `VideoDuration = 12.366667`
  - `AvDurationDelta = 0.732`

这组数据说明：

1. 录制流程跑完了；
2. 输出文件也生成了；
3. 但“动态场景”实际上没有进入屏幕源；
4. 同时音视频时长仍然有明显偏差。

也就是说，这不是一个单纯的时间戳 bug，而是**验收场景本身也不可靠**。

### 2.2 第二阶段：把造景改成应用内动态场景之后，文件一度损坏

为了确保桌面内容一定变化，本轮改成让应用在录制期间**自己周期性挪窗**，而不是继续依赖外部 overlay。

这一阶段新增了自动化场景：

- `main.cpp` 新增 `phase4_long_record_dynamic_screen`
- `tools/run_phase4_long_record_dynamic.ps1` 改为直接驱动该场景

这样做之后，动态画面终于进入了采集链，但又立刻暴露出第二个问题：

- 某次中间产物出现 `moov atom not found`
- 原因不是脚本没等，而是 **muxer 被过早 close，trailer 没有稳定写完**

这一步说明：

> stop 路径里共享资源 `muxerThread/muxer` 的所有权不够清晰，source 级 close 正在越界处理 session 级收尾。

### 2.3 第三阶段：文件可写了，但长录制时只有很短的一段被真正写入

在把 stop 收尾修到“文件可写完”之后，仍然出现过一版关键失败样本：

- 失败产物：`build_stopfix1312/test-logs/phase4-long-record-20260315-083833`
- 指标：
  - `DemuxUnique = 78`
  - `EncoderUnique = 1`
  - `PreviewUnique = 10`
  - `FormatDuration = 0.533333`
  - `AudioDuration = 0.533333`
  - `VideoDuration = 0.233333`
  - `AvDurationDelta = 0.300`

这一版很关键，因为它说明：

1. 动态场景已经真的进入 demux 和 preview；
2. 但 encoder 输入没有持续变化；
3. mux 只在 stop 附近写出一小段；
4. 问题不再是“能不能写出文件”，而是“为什么大部分录制时间没有持续写包”。

---

## 3. 最终根因是什么

### 3.1 根因一：专项脚本原来的动态场景不可靠

这是最先被确认的一层。

只靠外部 overlay 变色，并不能保证当前 `screen-capture-recorder` 采集链一定看到变化。

所以本轮把验收脚本改成了**应用自己在桌面上制造可见变化**：

- 周期性切换位置和尺寸；
- 持续保留在桌面上；
- 与采集目标在同一真实桌面空间内。

这一步解决的是“验收场景不真实”的问题。

### 3.2 根因二：mux bootstrap 在等首个视频包时，把音频整条链堵死了

这是本轮真正把 Phase 4 打穿的核心根因。

修复前，`FFMuxerThread` 的启动逻辑本质上是：

1. `writeHeader()`；
2. 同步等待首个音频包；
3. 同步等待首个视频包；
4. 拿到双流首包后，才进入稳定 mux 循环。

问题在于：

- 当视频首包尚未到达时，音频编码线程已经在持续产包；
- `aEncoderPktQueue` 很快堆积；
- 音频编码线程反压卡住；
- `RecorderSyncQueue` 的音频时钟不再前进；
- 视频侧看到“音频时钟停在约 0.704s”，就开始持续判定视频超前并丢帧。

当时日志里最典型的证据是：

- `RecorderSyncQueue` 连续打印：
  - `candidateUs = 803999`
  - `audioClockUs = 704000`
  - `leadUs = 99999`
- 并且 `drop video frame count` 持续增长到数百帧。

这说明：

> 问题不是视频源没进来，而是 mux bootstrap 把音频先卡死，导致前置同步误以为视频长期超前，从而把视频持续丢掉。

### 3.3 根因三：stop 路径把 source 级关闭和 session 级收尾混在了一起

`FFCloseSourceEvent` 原来不仅“关 source”，还会隐式决定：

- encoder 是否已经收尾；
- packet queue 是否补发 finish；
- muxer 是否应该 wait / close。

这带来两个问题：

1. **共享资源 muxer 的收尾 owner 不单一**；
2. **音频、视频两个分支的 stop 顺序越来越不对称**。

这也是为什么某一阶段虽然文件能生成，但又会出现：

- `moov atom not found`
- 或者“只有 stop 附近一小段真正写进文件”的现象。

---

## 4. 这轮具体改了什么

### 4.1 把动态验收场景改成应用内可见造景

相关文件：

- `main.cpp:284`
- `tools/run_phase4_long_record_dynamic.ps1:120`

主要改动：

1. 新增 `phase4_long_record_dynamic_screen` 自动化场景；
2. 录制屏幕后，在应用内部用定时器周期性移动窗口；
3. 专项脚本不再依赖外部全屏 overlay，而是直接驱动这个场景。

结果：

- 桌面变化一定落在采集目标里；
- `DemuxHash`、`PreviewRenderHash`、`EncoderInputMd5` 能真实反映动态画面是否贯通。

### 4.2 给音频包队列补齐非阻塞读取能力

相关文件：

- `queue/ffapacketqueue.h:20`
- `queue/ffapacketqueue.cpp:27`

主要改动：

- 补齐 `FFAPacketQueue::tryReceive()` / `tryDequeue()`；
- 让 mux bootstrap 可以在“不阻塞等待视频”的同时，持续疏通音频 backlog。

### 4.3 重写 mux bootstrap：边等首视频包，边疏通音频 backlog

相关文件：

- `thread/ffmuxerthread.cpp:23`
- `thread/ffmuxerthread.cpp:136`
- `thread/ffmuxerthread.cpp:155`

主要改动：

1. 引入 `kBootstrapAudioPacketLimit`；
2. 在 `FFMuxerThread::run()` 早期阶段维护 `bootstrapAudioPackets`；
3. 首个视频包还没到时，用 `aPktQueue->tryReceive()` 持续搬运音频包，避免音频编码线程被队列反压卡住；
4. 拿到视频首包后，再把缓存的音频包按原有时间线继续交给 mux 主循环。

这是本轮最关键的一刀。

它直接解决了：

- 音频时钟早停；
- 视频被连续判定超前；
- 长录制只有 stop 附近一小段真正写出的现象。

### 4.4 保留 RecorderSyncQueue 前置同步，但补齐 video catch-up

相关文件：

- `queue/recordersyncqueue.h:84`
- `queue/recordersyncqueue.cpp:108`
- `queue/recordersyncqueue.cpp:203`

主要改动：

1. 继续保留 “sync 在 mux 之前” 的 Phase 4 设计；
2. 新增 `m_targetVideoLagUs`；
3. 当音频时钟已经更靠前时，允许视频 PTS 向音频时钟附近 catch-up，而不是始终按固定 nominal step 死推。

这一步的意义是：

- 避免视频因为到达速度与 nominal 30fps 不完全一致，就长期落后或长期超前；
- 让前置同步更接近“围绕音频时钟收敛”，而不是“按固定帧率硬顶”。

### 4.5 把 stop 收口成“分阶段 EOF/drain”，并把 mux 收尾提升到 session 级 owner

相关文件：

- `event/ffclosesourceevent.h:15`
- `event/ffclosesourceevent.cpp:25`
- `recorder/capture_session.h:31`
- `recorder/capture_session.cpp:119`

主要改动：

1. `FFCloseSourceEvent` 不再在 `close()` 中直接手搓音视频全部流程；
2. 拆成分阶段 helper：
   - `closeAudioSourceChain()`
   - `closeVideoSourceChain()`
   - `drainAudioEncoderPath()`
   - `drainVideoEncoderPath()`
   - `stopAudioInputPath()`
   - `stopVideoInputPath()`
3. 协议变成：
   - 先停 producer；
   - 再显式 `sendFinish()` 给下游 queue；
   - 再 `wait()` encoder drain；
   - 最后再收上游 decoder/demux；
4. `muxerThread` 的 wait/close 从 `FFCloseSourceEvent` 中移出，统一交给 `CaptureSession::finalizeMuxer()`。

这样做的核心收益是：

- `FFCloseSourceEvent` 只负责 per-source pipeline 收口；
- `CaptureSession` 负责 session 级共享资源收尾；
- stop owner 变单一，后续再追 stop bug 时不会再混 source 级与 session 级语义。

---

## 5. 本轮形成的统一 EOF/drain 协议

本轮没有把所有线程都彻底抽象成 `requestDrain()/requestAbort()` 两套接口，但已经把 stop 的主路径收到了比较清晰的协议：

### 5.1 正常 stop 的阶段顺序

1. **控制面冻结**
   - `FFRecorder::stopRecord()` 先禁止新录制输入、停 sampler、关闭 source flag；
2. **source 级收口**
   - `FFCloseSourceEvent` 对当前 source 的 filter/encoder/input path 做阶段式关闭；
3. **encoder path drain**
   - 通过显式 `sendFinish()` 让 encoder thread 自然 flush codec；
4. **session 级 mux drain**
   - `CaptureSession::finalizeMuxer()` 统一 wait + close muxer；
5. **回到 scheduler idle**
   - session release 后进入 `Idle`。

### 5.2 当前仍然保留的边界

本轮 stop 协议已经明显比之前稳定，但仍有两个 future work：

1. `wakeAllThread()` 目前仍然兼具 abort 语义；
2. demux/decoder 还没有完全抽出显式 `requestDrainStop()` / `requestAbort()` 两套接口。

也就是说，当前实现已经足够稳定地支撑 Phase 4 验收，但从架构纯度看，后续仍值得继续往“graceful drain vs abort close 明确分流”推进。

---

## 6. 验收与证据

### 6.1 主链路回归通过

验证命令：

- `powershell -ExecutionPolicy Bypass -File tools/run_record_flow_tests.ps1 -BuildDir build_stopfix1312 -ExeName appbandicam.exe`

结果：

1. `start_wait5_stop` 通过；
2. `start_stop_start_stop` 通过；
3. `start_then_pause_resume_stop` 通过。

这说明本轮对 stop 协议和 mux bootstrap 的调整，没有误伤：

- start/stop 主链路；
- 二次 stop；
- pause/resume。

### 6.2 12 秒 smoke 通过

通过产物：

- `build_stopfix1312/test-logs/phase4-long-record-20260315-084742`

关键指标：

- `FormatDuration = 12.100s`
- `AudioDuration = 12.075s`
- `VideoDuration = 12.067s`
- `AvDurationDelta = 0.008s`
- `DemuxUnique = 88`
- `EncoderUnique = 24`

这说明：

- 动态场景已经进入采集与编码；
- 音视频时间轴已经接近重合；
- smoke 场景不再只写出 stop 附近的一小段。

### 6.3 60 秒长录制动态场景通过

通过产物：

- `build_stopfix1312/test-logs/phase4-long-record-20260315-091653`

关键指标：

- `FormatDuration = 60.032s`
- `AudioDuration = 60.032s`
- `VideoDuration = 59.967s`
- `AvDurationDelta = 0.065s`
- `DemuxUnique = 148`
- `EncoderUnique = 111`
- `No monotonic warnings = 0`

这组数据是本轮最关键的验收结论：

1. **长录制已稳定落地**；
2. **动态画面确实贯通到 encoder 输入**；
3. **音视频时长差已压到 0.1 秒以内**；
4. **stop 后 trailer 正常写出，文件可被 ffprobe 正常读取**；
5. **没有再出现 monotonic DTS warning**。

---

## 7. 最终结论

这轮 Phase 4 的问题，最终不是一个单点 bug，而是一条多阶段失败链：

1. 专项脚本造景不可靠；
2. mux bootstrap 死等视频首包，反压卡住音频链；
3. 前置同步在音频时钟停住后持续丢视频；
4. stop 路径里 source 级 close 和 session 级 mux 收尾混在一起，导致收口时序脆弱。

对应地，这轮真正有效的修复也不是一行代码，而是一组配套收口：

- 让动态场景进入真实采集链；
- 让 mux bootstrap 不再阻塞音频；
- 让 RecorderSyncQueue 对视频时间轴做合理 catch-up；
- 让 `FFCloseSourceEvent` 和 `CaptureSession` 明确各自的 stop owner。

到这一轮结束时，Phase 4 已经满足“长录制 + 动态画面”验收要求。

---

## 8. 后续建议

如果下一步继续推进 Phase 4/Phase 5，最值得继续做的有两项：

1. **把 graceful drain 与 abort close 明确分流**
   - 给 demux/decoder/filter/encoder/muxer 各层补齐更明确的关闭语义；
2. **把 stop 协议继续抽象成单一控制器**
   - 例如 `PipelineDrainController` 或 `CloseSequence`，让 `CaptureSession::requestStop()` 不再直接拼装阶段逻辑。

但就当前仓库状态而言：

> Phase 4 的核心目标——`RecorderSyncQueue` 接入后，长录制动态场景稳定录制、稳定收尾、稳定验收——已经完成。
