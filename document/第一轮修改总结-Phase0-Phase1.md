# 第一轮修改总结（Phase 0 + Phase 1）

**统计日期**：2026-03-09  
**对应任务包**：`document/第一轮落地任务包-Phase0-Phase1.md`  
**对应上游清单**：`document/fftools 对照版可执行任务清单.md`  
**统计口径**：本文件统计“第一轮落地任务包”内已经实际落地的代码、文档、构建与回归辅助改动；同时把第一轮实施过程中为打通主链路而追加的稳定性补丁一并纳入。

---

## 1. 第一轮为什么要改

第一轮不是“大重写”，而是一次**止血 + 收口 + 建立可验证基线**的重构。

改动的根本原因有四类：

1. **控制入口分散**  
   `main.cpp`、`FFRecorder`、`FFOpenSourceEvent`、`FFCloseSourceEvent`、各类线程对象都在直接操纵录制流程，导致 start / stop / pause / 切源没有统一状态边界。

2. **所有权混乱**  
   线程对象、事件对象、上下文对象都在碰同一批资源，容易出现重复释放、越权关闭、停机时序混乱。

3. **stop/start 不稳定**  
   录制结束和重新开始之间缺乏统一会话边界，队列残留、线程退出不完整、stop 卡死、二次启动异常都容易出现。

4. **缺少可复现验证手段**  
   没有一条稳定的自动化最小回归链，很多问题只能靠手点复现，定位效率低、回归成本高。

所以第一轮的目标不是把整个架构一次性变成 fftools，而是先做到：

- 控制入口统一；
- 资源边界更清楚；
- start / stop / pause / resume 主链路能稳定闭环；
- 问题可以通过日志和脚本复现、验证、回归。

---

## 2. 第一轮改动总览

### 2.1 架构层面的核心变化

| 分类 | 代表文件 | 改了什么 | 为什么要改 |
| --- | --- | --- | --- |
| 调度中心 | `recorder/capture_scheduler.h`、`recorder/capture_scheduler.cpp` | 新增 `CaptureScheduler`，统一管理 `Idle / Preparing / Running / Paused / Stopping / Failed` 状态以及 start / stop / pause / resume / 切源入口 | 把录制控制从“散落在 UI、事件和底层对象里的命令”收口成一个可观察的状态机 |
| 会话边界 | `recorder/capture_session.h`、`recorder/capture_session.cpp` | 新增 `CaptureSession`，把“一次录制”的 create / start / requestStop / join / release 收口 | 给 stop/start 建立明确会话生命周期，避免 start 和 stop 跨轮互相踩踏 |
| UI 入口收口 | `main.cpp` | `startRecording()`、`stopRecording()`、`pauseRecording()`、`readyRecording()`、切源入口全部改为只调用 `CaptureScheduler` | 切断 `main.cpp` 直接拼接底层事件和资源操作的旧路径 |
| Recorder 职责收缩 | `recorder/ffrecorder.h`、`recorder/ffrecoder.cpp` | `FFRecorder` 新增 `captureScheduler()`，保留上下文/属性桥接职责，弱化“总控制器”角色 | 让 `FFRecorder` 更接近 UI / QML 桥接层，而不是继续承担全部流程编排 |

### 2.2 稳定性层面的核心变化
https://services.sheerid.com/verify/67c8c14f5f17a83b745e3f82/?verificationId=69aeb5a6840cf6445fc02e57
| 分类 | 代表文件 | 改了什么 | 为什么要改 |
| --- | --- | --- | --- |
| 所有权止血 | `thread/ffadecoderthread.cpp`、`thread/ffvdecoderthread.cpp`、`thread/ffdemuxerthread.cpp` | 线程析构函数不再 `delete` 非自己拥有的 queue / decoder / demuxer | 避免线程对象越权释放业务资源，降低双重释放风险 |
| stop 路径重排 | `event/ffclosesourceevent.cpp` | 显式整理音频/视频 stop 顺序，补日志、补队列清理、补线程 stop/wake/wait/close 顺序 | 让关闭路径从“靠清队列硬收尾”改为“先停线程，再收资源” |
| open/start 防抖 | `event/ffopensourceevent.h`、`event/ffopensourceevent.cpp` | 新增 `openAndStart()`，支持在 open 结束后按 `shouldStart()` / `isRecording()` 决定是否真正 start | 避免 stop 已经发起，但 open 线程完成后又把新一轮链路拉起来 |
| 队列/线程退出协议 | `thread/ffadecoderthread.cpp`、`thread/ffvdecoderthread.cpp`、`thread/ffaencoderthread.cpp`、`thread/ffvencoderthread.cpp` | decoder 线程从 wake-only 改为投递空包哨兵；encoder 线程显式识别空帧哨兵退出 | 让被阻塞线程能稳定退出，并为多轮 start/stop 建立统一的退出约定 |
| 队列残留清理 | `event/ffopensourceevent.cpp` | 在音频 `aFrmQueue[audioIndex]`、视频 `vFilterEncoderFrmQueue` 上补了 stop 后清理 | 修复“上一轮 stop 的哨兵残留到下一轮 start”导致编码线程提前退出的问题 |

### 2.3 验证与交付层面的核心变化

| 分类 | 代表文件 | 改了什么 | 为什么要改 |
| --- | --- | --- | --- |
| 自动化场景入口 | `main.cpp` | 新增 `runAutoScenario()`，支持通过环境变量运行自动测试场景 | 让录制流程可以脚本化触发，不再只能靠手工点击 |
| 回归脚本 | `tools/run_record_flow_tests.ps1` | 新增最小回归脚本，覆盖播放-结束、播放-结束-播放、播放-暂停-播放 | 把关键 stop/start 问题固化为可重复执行的验证入口 |
| 构建环境兜底 | `CMakeLists.txt` | 构建后自动复制当前编译器对应的 MinGW runtime DLL | 避免运行时误加载错误版本 DLL，降低“构建过了但程序起不来”的环境噪声 |
| 文档资产 | `document/*.md` | 新增蓝图、任务包、所有权矩阵、回归清单、哨兵规范等文档 | 把“为什么这么改、下一步怎么改、怎么验证”沉淀下来，避免后续重走同样的分析 |

---

## 3. 详细修改内容与原因

## 3.1 控制入口：从“到处都能发命令”改为“统一走 Scheduler”

### 修改内容

- 新增 `CaptureScheduler`
  - 统一维护录制状态；
  - 统一接管 start / stop / pause / resume；
  - 在未录制、Preparing、Stopping 等状态下拦截非法切源与重入操作。
- 新增 `CaptureSession`
  - 把一次录制的配置、open 线程、stop 请求、join / release 行为封装起来；
  - 把“开始打开源”和“停止关闭源”从 UI 和 Recorder 中剥出来。
- `main.cpp` 改造
  - UI 入口不再直接构造 event；
  - UI 入口不再直接 `evt->work()`；
  - UI 入口不再自己拼 start/stop 细节，而是统一调用 `captureScheduler()`。

### 修改原因

旧结构里，录制控制分散在多个层次：

- UI 层能直接发底层事件；
- `FFRecorder` 既是上下文，又是控制器；
- event 层又在直接操作线程和队列；
- start / stop 的边界不是由一个状态机定义，而是由多个函数隐式拼起来。

这会导致：

- 同一操作可能有多条入口；
- 不同入口的 stop/start 时序不一致；
- “正在打开时又 stop”“刚 stop 完又 start”“pause/resume 与切源交错”时很容易出错。

第一轮通过引入 `CaptureScheduler` 和 `CaptureSession`，先把**控制决策**和**资源操作**之间拉开一层明确边界。

---

## 3.2 所有权收口：线程对象不再越权释放业务资源

### 修改内容

- `FFADecoderThread::~FFADecoderThread()` 不再删除 `aPktQueue` / `aDecoder`
- `FFVDecoderThread::~FFVDecoderThread()` 不再删除 `vPktQueue` / `vDecoder`
- `FFDemuxerThread::~FFDemuxerThread()` 不再删除 `demuxer`
- 相关资源释放继续收口在 `FFRecorderPrivate` 析构与上层 owner 路径里

### 修改原因

这些对象的真实 owner 不是线程本身，而是录制上下文：

- 线程只是借用 queue / decoder / demuxer 工作；
- 真正创建它们的是 `FFRecorder::initCoreComponents()`；
- 最终收尾应由 owner 统一控制。

如果线程析构自己释放这些对象，就会出现典型问题：

- stop 时被上层 close 一次；
- 线程析构时又 delete 一次；
- 导致双重释放、悬空指针、退出崩溃。

所以第一轮先做了一个非常关键的止血动作：  
**线程只管理线程自己，不管理业务节点对象的所有权。**

---

## 3.3 stop/start 主链路：建立更保守的关闭顺序

### 修改内容

- `FFCloseSourceEvent` 重排关闭顺序：
  - 先 stop；
  - 再 wake；
  - 再 wait；
  - 再 close；
  - 再清理残留队列。
- 音频关闭时：
  - 先通知 `aFilterThread` 关闭对应音源；
  - 再关 encoder / decoder / demuxer；
  - 最后清 `aPktQueue` 和 `aFrmQueue`。
- 视频关闭时：
  - 显式先停 demuxer、decoder、encoder、muxer；
  - 补充 `vPktQueue` 和 `vFilterEncoderFrmQueue` 清理；
  - 补齐更细的日志。

### 修改原因

旧 stop 路径主要问题是：

- stop 顺序不稳定；
- 视频关闭路径存在“线程已不安全，但后续仍可能有残留数据”的窗口；
- 很多时候依赖 `clearQueue()` 硬清现场，而不是让线程按预期退出。

第一轮没有直接重写整个 stop 协议，而是先做了更保守的约束：

- 先阻止线程继续工作；
- 再明确唤醒阻塞；
- 再等待线程退出；
- 最后清理残留。

这一步的核心价值是：**把 stop 从“碰运气收尾”变成“尽量可解释的关闭过程”。**

---

## 3.4 open/start 防抖：防止 stop 已经开始时又把链路拉起

### 修改内容

- `FFOpenSourceEvent` 新增 `openAndStart(const std::function<bool()> &shouldStart = {})`
- `CaptureSession::start()` 调用 `openAndStart()`，把 `m_stopRequested` 传进去
- `FFOpenSourceEvent` 在 open 完成后新增两道保护：
  1. `shouldStart()` 返回 false 时，跳过 start
  2. `recoderContext->isRecording()` 为 false 时，跳过 start

### 修改原因

这类 bug 很隐蔽，但非常常见：

1. 用户点了开始；
2. open 线程还在初始化；
3. 用户马上又点了停止；
4. stop 已经在主线推进；
5. open 线程稍后完成，又把音视频线程重新 start 起来。

这会直接破坏 stop 的时序，典型表现就是：

- stop 卡住；
- 第二轮启动混乱；
- 队列里留下不属于当前轮次的数据。

所以第一轮把“open 完成后是否允许 start”显式化了，这是保证**会话边界一致**的关键补丁。

---

## 3.5 队列与哨兵：修复第二次 stop 卡死的根因

### 修改内容

- decoder 线程 `wakeAllThread()` 改为向包队列投递空包哨兵
- encoder 线程 `wakeAllThread()` 改为向帧队列投递空帧哨兵
- `run()` 中显式识别：
  - `dequeue() == nullptr`
  - `AVFrameTraits::isNull(frame)`
  - `NULLP` 空包
- `event/ffopensourceevent.cpp` 在复用前补充关键清理：
  - 音频 `aFrmQueue[audioIndex]->clearQueue()`
  - 视频 `vFilterEncoderFrmQueue->clearQueue()`（decoder stop 后、encoder stop 后各清一次）
- 新增 `document/队列哨兵使用规范.md`

### 修改原因

这是第一轮里最重要的一组稳定性修复。

已经定位到的问题链路是：

1. stop 时编码线程向输入帧队列投递空帧哨兵；
2. 下一次 start 如果没有清掉这个旧哨兵；
3. 新一轮编码线程启动后会立刻消费到旧哨兵并退出；
4. encoder 提前退出后，muxer 等不到完整流；
5. 第二次 stop 最终卡死。

也就是说，问题不是“第二次 stop 逻辑有 bug”，而是：

**上一轮 stop 的结束信号，污染了下一轮 start。**

因此第一轮做了两件事：

- 用更明确的哨兵消费逻辑，让线程退出语义更稳定；
- 在可复用队列上补 `clearQueue()`，确保旧轮次结束信号不会流入新轮次。

这组修改直接解决了“播放-结束-播放”里第二次 stop 卡死的主因。

---

## 3.6 队列与阻塞细节：补充 stop/wake 边界防御

### 修改内容

- `FFBoundedQueue::enqueueNull()` 去掉等待队列腾空的阻塞逻辑
- `FFVFilterThread::run()` 增加 `dequeue()` 返回空时的保护
- `FFAFilterThread::wakeAllThread()` 修正为同时唤醒系统音频队列与麦克风队列
- `FFVFrameQueue`、`FFBoundedQueue<AVFrame>`、`FFVDecoder`、`FFVEncoder` 增加关键调试日志

### 修改原因

这些改动看起来零散，但都是围绕一个核心问题：

**当系统进入 stop/wake 边界时，阻塞等待、空返回、残留数据必须可解释。**

典型收益包括：

- 避免 stop 时 `enqueueNull()` 因队列满而再卡一次；
- 避免滤镜线程在 wake 后拿到空返回却继续解引用；
- 避免某一路音频源被唤醒、另一路还卡在阻塞；
- 为后续日志追踪提供更高信噪比的证据点。

---

## 3.7 事件循环与线程池：给 stop 提供更安全的收尾路径

### 修改内容

- `FFEventLoop`
  - stop 时不再只靠 `wakeAllThread()`；
  - 改为投递一个 `FFEventLoopWakeEvent` 唤醒 `dequeue()`
  - 补充 start / stop / worker 进出日志
- `FFThreadPool`
  - 新增 `waitForIdle()`
  - 增加 `activeTasks` 统计与 `idleCond`
- `CaptureSession::requestStop()`
  - 在必要时等待 thread pool 空闲，再继续 close 音视频源
- `FFMuxerThread::sendCaptureProcessEvent()`
  - 改为直接执行 `FFCaptureProcessEvent::work()`，减少对异步事件循环的依赖

### 修改原因

第一轮的一个大方向，是尽量减少 stop 路径上“必须依赖事件循环仍然活着”的隐含前提。

因为旧模式里容易出现：

- 正在 stop；
- event loop 也在停；
- 但某个收尾动作还要往 event queue 里塞事件；
- 最后形成半活半死的时序状态。

所以第一轮不是彻底删除事件机制，而是先做两类降风险：

1. 让 event loop 的唤醒更可控；
2. 让关键收尾动作尽量少走异步中转。

---

## 3.8 FFRecorder 的收缩：保留桥接，弱化流程编排

### 修改内容

- `FFRecorder` 增加：
  - `CaptureScheduler &captureScheduler()`
  - `startControlLoop()`
  - `isControlLoopRunning() const`
- `startRecord()` 中：
  - 保留底层资源清理、滤镜重绑、统一起始时间、采样器启动等上下文工作；
  - 去掉之前直接启动事件循环的路径；
  - 加入更细日志。
- `stopRecord()` 中：
  - 先清 `m_isRecording`；
  - 控制 event loop 是否停止；
  - 收口音频采样器停机与 UI 状态回写。

### 修改原因

`FFRecorder` 不能在第一轮就完全消失，因为：

- QML / UI 还依赖它的属性与 getter；
- 现有 event / thread / queue 访问路径还没有全部重构完。

所以第一轮采取的是“收缩而不是硬删”：

- 保留兼容层；
- 让核心控制权转移给 scheduler/session；
- 让 `FFRecorder` 更像桥接上下文，而不是无边界的上帝对象。

这是典型的渐进式重构手法，能在不推翻现有接口的前提下，把系统往更清晰的分层推进。

---

## 3.9 自动化验证：把最关键的录制链路固化成脚本

### 修改内容

- `main.cpp`
  - 新增环境变量驱动的自动测试场景
  - 支持：
    - `start_wait5_stop`
    - `start_stop_start_stop`
    - `start_then_pause_resume_stop`
    - 以及若干页面切换/切源场景
- `tools/run_record_flow_tests.ps1`
  - 可自动启动程序；
  - 注入测试场景；
  - 等待退出；
  - 提取日志；
  - 校验关键状态转换。
- `build_stopfix1312/test-logs/`
  - 固化了本轮回归日志样本。

### 修改原因

如果没有最小自动回归入口，第一轮所有 stop/start 修复都会很脆弱：

- 一次改动修好了；
- 下一次又坏了；
- 但没人能稳定复现；
- 最后只能继续靠“感觉”调代码。

脚本化之后，至少这三条主链路已经变成可追踪问题：

- 播放 → 结束
- 播放 → 结束 → 播放
- 播放 → 暂停 → 播放

这对后续所有 Phase 2 以后更深层的改造都非常关键。

---

## 3.10 构建与运行环境修复：先消掉非业务噪声

### 修改内容

- `CMakeLists.txt` 增加 MinGW runtime DLL 自动复制与安装逻辑

### 修改原因

这类问题不属于业务逻辑，但会严重污染调试：

- 程序启动失败；
- DLL 版本不匹配；
- 看起来像代码崩溃，实际上是运行环境问题。

第一轮把这类环境噪声先压下去，目的是让后续 stop/start 调试更聚焦在真正的录制链路上。

---

## 3.11 文档资产：把“为什么改、怎么验、下一步干什么”写下来

### 本轮新增 / 更新文档

- `document/fftools 对照版重构蓝图.md`
- `document/fftools 对照版可执行任务清单.md`
- `document/第一轮落地任务包-Phase0-Phase1.md`
- `document/所有权矩阵-Phase0.md`
- `document/录制主链路回归清单-Phase0.md`
- `document/队列哨兵使用规范.md`

### 修改原因

第一轮之所以要写这么多文档，不是为了“补材料”，而是为了给后续阶段建立统一语境：

- 蓝图解决“最终想改成什么”
- 任务清单解决“怎么拆成可执行项”
- 第一轮任务包解决“这次到底做什么、不做什么”
- 所有权矩阵解决“谁拥有谁”
- 回归清单解决“以后每轮怎么验”
- 哨兵规范解决“stop/start 里队列结束信号怎么用”

也就是说，第一轮除了改代码，还在为后续重构**建立共同约束语言**。

---

## 4. 第一轮实际收益

截至目前，第一轮已经带来了这些直接收益：

### 4.1 入口更清楚

- `main.cpp` 不再直接编排底层录制细节；
- start / stop / pause / resume / 切源都先经过 scheduler；
- 状态变化可以通过日志直接看见。

### 4.2 stop/start 更可控

- 多轮 start/stop 有了更明确的会话边界；
- stop 后不会那么容易被“迟到的 open 完成回调”重新拉起；
- 队列残留哨兵问题已经被显式识别并收敛。

### 4.3 所有权更安全

- 线程对象不再越权释放共享资源；
- stop 路径中的资源关闭顺序更明确；
- 双重释放和悬空指针的风险下降。

### 4.4 问题更容易验证

- 已经有可复用的最小回归脚本；
- 日志中已有足够多的状态点可供继续追踪；
- 文档和任务分解已经补齐，后续不必每次都从零重新分析。

---

## 5. 第一轮重点修复的故障与对应改动

| 故障/风险 | 对应修改 | 原因 |
| --- | --- | --- |
| 线程析构双重释放 | `thread/ffadecoderthread.cpp`、`thread/ffvdecoderthread.cpp`、`thread/ffdemuxerthread.cpp` | 线程曾越权删除不属于自己的资源 |
| start/stop 重入混乱 | `recorder/capture_scheduler.*`、`recorder/capture_session.*` | 旧结构缺少统一状态机和会话边界 |
| stop 后被迟到 open 回调重新拉起 | `event/ffopensourceevent.*`、`recorder/capture_session.cpp` | open 完成后没有判断这轮录制是否已被 stop |
| 第二次 stop 卡死 | `event/ffopensourceevent.cpp`、`thread/ffaencoderthread.cpp`、`thread/ffvencoderthread.cpp`、`thread/ffadecoderthread.cpp`、`thread/ffvdecoderthread.cpp` | 上一轮 stop 的哨兵残留进入下一轮 start，导致 encoder 提前退出 |
| stop 收尾时序不清 | `event/ffclosesourceevent.cpp`、`thread/ffthreadpool.*` | 关闭过程没有统一的 stop/wake/wait/close 顺序，也缺少线程池空闲等待 |
| 无法稳定回归 | `main.cpp`、`tools/run_record_flow_tests.ps1` | 没有自动化场景入口与脚本化校验 |
| 构建环境干扰调试 | `CMakeLists.txt` | 运行时 DLL 版本不一致会把环境问题伪装成代码问题 |

---

## 6. 第一轮没有彻底解决，但已经开始收口的问题

第一轮不是终局，所以仍有一些问题只是“压住风险并建立入口”，还没有根治：

1. **统一队列 finish / EOF / closed 协议还没有完成**  
   目前仍有不少 stop 逻辑依赖 wake、哨兵、clearQueue 组合。

2. **filter / encoder / mux 的真正节点化还没完成**  
   现阶段只是先把 stop/start 主链路打通。

3. **事件循环仍在系统中存在，但已经开始被降级使用**  
   第一轮只是减少其在 stop 路径上的关键性，不是完全移除。

4. **自动化测试已能覆盖主流程，但进程级退出链还存在遗留问题**  
   当前已发现“日志已打印 `[AutoTest] quit`，但进程未退出”的问题，这属于第一轮后续验证阶段暴露出的新问题，尚未纳入本总结的已完成项。

---

### 补充说明（2026-03-09）

针对上面 4 项未完问题，已经开始进入第二轮收口：

- 处理方案与任务拆解见 `document/第二轮收口任务包-Phase2-Phase3.md`
- 本轮已先落地两项低风险补丁：
  - `CaptureScheduler` 进一步脱离 `EventFactoryManager` 和 `FFEventQueue`
  - 自动化测试退出链增加 `aboutToQuit` 收尾与强退兜底

## 7. 对后续阶段的意义

第一轮真正完成的不是“架构重构本身”，而是三件更重要的事情：

1. **把系统从不可控，推进到可控**
2. **把问题从难复现，推进到可复现**
3. **把改造从拍脑袋，推进到有蓝图、有任务包、有验证标准**

如果没有这第一轮，后面的队列协议统一、同步队列引入、filter 节点化、mux 职责下沉，都会直接落在一个边界混乱的系统上，风险会非常高。

所以第一轮的本质，是给后续真正的深层重构先铺一层**能站住人的地基**。

---

## 8. 建议作为后续工作的阅读顺序

如果后续继续推进重构，建议按下面顺序回看第一轮成果：

1. `document/第一轮落地任务包-Phase0-Phase1.md`
2. `document/所有权矩阵-Phase0.md`
3. `document/录制主链路回归清单-Phase0.md`
4. `document/队列哨兵使用规范.md`
5. `recorder/capture_scheduler.h`
6. `recorder/capture_session.h`
7. `event/ffopensourceevent.cpp`
8. `event/ffclosesourceevent.cpp`
9. `tools/run_record_flow_tests.ps1`

这样可以最快理解：

- 本轮到底改了什么；
- 为什么先这么改；
- 下一轮应该从哪里接着往下做。
