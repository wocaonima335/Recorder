# fftools 对照版可执行任务清单

**文档日期**：2026-03-08  
**对应蓝图**：`document/fftools 对照版重构蓝图.md`  
**文档目标**：把蓝图中的 Phase 0 ~ Phase 6 拆成可直接排期、分配、开工、验证的执行任务。  
**使用方式**：建议按任务 ID 顺序推进；若前置依赖为空，则该任务可独立启动；若多个任务共享同一前置依赖，可并行施工。

---

## Phase 0：止血修复

### P0-T01
- **任务ID**：P0-T01
- **任务标题**：盘点录制主链路的所有权与释放路径
- **目标**：梳理 `FFRecorderPrivate`、各线程类、demuxer/decoder/filter/encoder/muxer 的创建者、持有者、关闭者、析构者，形成一份单一 owner 清单，为后续去重释放做依据。
- **涉及文件/目录**：`recorder/`、`thread/`、`decoder/`、`demuxer/`、`encoder/`、`filter/`、`muxer/`
- **前置依赖**：无
- **最小验证方式**：产出一份所有权矩阵，能够逐项回答“谁 new、谁 stop、谁 close、谁 delete”；清单覆盖当前录制主链路所有核心对象。
- **风险点**：若盘点不全，后续去重释放会误删或漏删；如果把“临时使用者”误当 owner，可能引入新悬挂指针。
- **建议产出物**：`document/所有权矩阵-Phase0.md` 或蓝图附录补充页

### P0-T02
- **任务ID**：P0-T02
- **任务标题**：移除线程类对业务对象的越权释放
- **目标**：去掉 `FFADecoderThread`、`FFVDecoderThread`、`FFDemuxerThread` 等线程析构函数中对 queue / decoder / demuxer 的直接 `delete`，只保留线程自身生命周期管理。
- **涉及文件/目录**：`thread/ffadecoderthread.cpp`、`thread/ffvdecoderthread.cpp`、`thread/ffdemuxerthread.cpp`
- **前置依赖**：P0-T01
- **最小验证方式**：代码层面确认线程析构不再 delete 业务对象；编译通过；重复 start/stop 不出现明显双重释放。
- **风险点**：若 owner 迁移不完整，可能导致资源泄漏；若仍有隐式 close 依赖在线程析构里，可能暴露隐藏时序问题。
- **建议产出物**：线程析构职责收缩后的代码提交

### P0-T03
- **任务ID**：P0-T03
- **任务标题**：统一 `FFRecorderPrivate` 的释放顺序
- **目标**：把资源释放收口到 `FFRecorderPrivate` 或后续 `CaptureSession` 级别，明确“先停线程、再 close 节点、后释放队列和对象”的单一路径。
- **涉及文件/目录**：`recorder/ffrecoder_p.cpp`、`recorder/ffrecorder_p.h`
- **前置依赖**：P0-T01、P0-T02
- **最小验证方式**：析构逻辑符合统一顺序；销毁路径只有一条主路径；编译通过。
- **风险点**：释放顺序错误会触发在途线程访问已释放对象；若 close 次序不当，可能造成 stop 卡住。
- **建议产出物**：统一后的私有上下文析构实现

### P0-T04
- **任务ID**：P0-T04
- **任务标题**：给 stop 路径加最小保护，削弱 `clearQueue()` 主作用
- **目标**：在不重做整套 stop 协议前，先减少 `clearQueue()` 作为主收尾手段的使用范围，改成更保守的“阻止新数据进入 + 唤醒等待者 + 等待退出”策略。
- **涉及文件/目录**：`recorder/ffrecoder.cpp`、`event/ffopensourceevent.cpp`、`event/ffclosesourceevent.cpp`
- **前置依赖**：P0-T03
- **最小验证方式**：停止录制后不再大面积依赖清队列完成收尾； start/stop 回归不崩溃；尾段损坏概率下降。
- **风险点**：旧逻辑可能隐式依赖 `clearQueue()` 来解除阻塞；改动后可能暴露隐藏死锁。
- **建议产出物**：Phase 0 版 stop 防护补丁

### P0-T05
- **任务ID**：P0-T05
- **任务标题**：建立 Phase 0 手工回归清单
- **目标**：把“连续 start/stop、切源、暂停/恢复、退出应用”整理成一份固定回归步骤，用于每次止血改动后的快速验真。
- **涉及文件/目录**：`document/`
- **前置依赖**：P0-T04
- **最小验证方式**：形成固定用例清单；至少覆盖 5 类高风险操作；每项都有预期结果。
- **风险点**：如果没有固定回归步骤，后续每轮重构都可能反复回归同类问题。
- **建议产出物**：`document/录制主链路回归清单-Phase0.md`

---

## Phase 1：建立 `CaptureScheduler` / `CaptureSession`

### P1-T01
- **任务ID**：P1-T01
- **任务标题**：设计 `CaptureScheduler` 的接口与状态枚举
- **目标**：定义调度器对外命令接口、状态枚举、错误上报接口和与 UI 层的边界，明确它是唯一控制中心。
- **涉及文件/目录**：`recorder/`、`document/`
- **前置依赖**：P0-T05
- **最小验证方式**：接口草图和状态枚举可评审；能覆盖 start / stop / pause / resume / source switch / failure。
- **风险点**：若接口设计仍然泄露底层节点细节，后面会重新耦合；若状态过少，复杂流程仍会落回隐式布尔值。
- **建议产出物**：`recorder/capture_scheduler.h` 草案 + 状态图

### P1-T02
- **任务ID**：P1-T02
- **任务标题**：设计 `CaptureSession` 资源边界
- **目标**：定义“一次录制会话”拥有哪些资源、何时创建、何时销毁、和调度器之间如何交互。
- **涉及文件/目录**：`recorder/`、`thread/`、`queue/`
- **前置依赖**：P1-T01
- **最小验证方式**：会话类能列出完整资源清单；能回答“哪些属于会话、哪些属于调度器、哪些属于 UI”。
- **风险点**：若仍保留过多全局单例，会话边界会失效；若 session 过重，后面切源无法平滑迁移。
- **建议产出物**：`recorder/capture_session.h` 草案 + 资源清单

### P1-T03
- **任务ID**：P1-T03
- **任务标题**：实现 `CaptureScheduler` 基础骨架
- **目标**：落地调度器基础类，包含状态字段、命令入口、session 指针、日志入口和错误传播入口。
- **涉及文件/目录**：`recorder/capture_scheduler.h`、`recorder/capture_scheduler.cpp`
- **前置依赖**：P1-T01、P1-T02
- **最小验证方式**：代码可编译；调度器对象可创建；外部可以调用统一命令入口。
- **风险点**：若为了兼容旧逻辑暴露过多内部 getter，后面仍会被外部直接操作。
- **建议产出物**：可编译的 `CaptureScheduler` 骨架代码

### P1-T04
- **任务ID**：P1-T04
- **任务标题**：实现 `CaptureSession` 基础骨架
- **目标**：落地会话类，封装当前一次录制中需要的核心对象与生命周期方法：`create / start / requestStop / join / release`。
- **涉及文件/目录**：`recorder/capture_session.h`、`recorder/capture_session.cpp`
- **前置依赖**：P1-T02、P1-T03
- **最小验证方式**：代码可编译；会话类可被 scheduler 创建和释放；生命周期方法有明确桩实现。
- **风险点**：若会话构造时仍直接耦合 UI，对象边界会继续混乱。
- **建议产出物**：可编译的 `CaptureSession` 骨架代码

### P1-T05
- **任务ID**：P1-T05
- **任务标题**：把 `main.cpp` 的录制控制入口切到调度器
- **目标**：让 `startRecording()`、`stopRecording()`、`pauseRecording()`、`readyRecording()`、源切换入口只调用 `CaptureScheduler`，不再直接执行底层事件对象或资源操作。
- **涉及文件/目录**：`main.cpp`
- **前置依赖**：P1-T03、P1-T04
- **最小验证方式**：`main.cpp` 中不再直接 `evt->work()` 或直接操作媒体节点；控制入口统一走 scheduler。
- **风险点**：若旧入口和新入口并存，调用路径会双轨并行，反而更乱。
- **建议产出物**：迁移后的 `main.cpp` 控制桥接代码

### P1-T06
- **任务ID**：P1-T06
- **任务标题**：把 `FFRecorder` 收缩为 UI 桥接层
- **目标**：将 `FFRecorder` 从“控制器 + 资源池”收缩为“QML 属性桥接 / 兼容层”，避免它继续直接掌控底层生命周期。
- **涉及文件/目录**：`recorder/ffrecorder.h`、`recorder/ffrecoder.cpp`
- **前置依赖**：P1-T05
- **最小验证方式**：`FFRecorder` 主要负责属性、通知、桥接；新的生命周期主入口迁移到 scheduler/session。
- **风险点**：若缩得过快，现有 QML 属性更新会断；若缩得过慢，后续会留下双控制中心。
- **建议产出物**：收缩后的 `FFRecorder` 桥接实现

### P1-T07
- **任务ID**：P1-T07
- **任务标题**：为调度器加入基础日志和致命错误升级
- **目标**：让 scheduler 记录状态迁移、session 创建销毁、致命错误进入 `Failed` 状态，便于后续重构时定位问题。
- **涉及文件/目录**：`recorder/capture_scheduler.cpp`、`recorder/capture_session.cpp`
- **前置依赖**：P1-T03、P1-T04
- **最小验证方式**：触发 start / stop / error 时日志能输出状态变化；失败能进入统一错误路径。
- **风险点**：若日志粒度太粗，后面无法定位问题；若错误升级通道不统一，会继续分散处理异常。
- **建议产出物**：调度器日志规范与基础实现

---

## Phase 2：建立统一边队列协议

### P2-T01
- **任务ID**：P2-T01
- **任务标题**：定义统一的队列返回值与 finish 协议
- **目标**：设计 `MediaQueueResult`、`sendFinish()`、`receiveFinish()`、`close(error)` 等通用语义，作为所有 packet/frame queue 的共同 contract。
- **涉及文件/目录**：`queue/media_queue_common.h`
- **前置依赖**：P1-T07
- **最小验证方式**：形成一份可评审的通用接口头文件；能表达正常数据、EOF、EAGAIN、Closed、DownstreamFinished、Error。
- **风险点**：若接口设计不完整，后面会被各队列再次各自扩展，失去统一性。
- **建议产出物**：`queue/media_queue_common.h`

### P2-T02
- **任务ID**：P2-T02
- **任务标题**：把 `FFBoundedQueue` 改成真正有界阻塞队列
- **目标**：修复当前主入队路径不检查容量的问题，使其在满水位时真正阻塞或返回受控状态，而不是继续无限堆积。
- **涉及文件/目录**：`queue/ffboundedqueue.h`
- **前置依赖**：P2-T01
- **最小验证方式**：主入队路径遵循容量限制；队列满时行为明确；日志可观察队列水位变化。
- **风险点**：如果阻塞策略设计不当，可能把旧逻辑中的隐式“吞积压”问题转化为死锁或吞吐下降。
- **建议产出物**：新的有界队列实现

### P2-T03
- **任务ID**：P2-T03
- **任务标题**：改造音视频 packet queue 协议
- **目标**：让 `FFAPacketQueue`、`FFVPacketQueue` 支持 send finish / receive finish / EOF 返回语义，并保留必要的 serial/flush 能力。
- **涉及文件/目录**：`queue/ffapacketqueue.h`、`queue/ffapacketqueue.cpp`、`queue/ffvpacketqueue.h`、`queue/ffvpacketqueue.cpp`
- **前置依赖**：P2-T02
- **最小验证方式**：上游结束后 packet queue 能显式产生 finish；下游不再消费时，上游可感知。
- **风险点**：若 serial 与 finish 混用不清，seek/source switch 会与 stop 协议冲突。
- **建议产出物**：协议化的 packet queue 实现

### P2-T04
- **任务ID**：P2-T04
- **任务标题**：改造音视频 frame queue 协议
- **目标**：让 `FFAFrameQueue`、`FFVFrameQueue` 与 packet queue 一样支持统一 finish / EOF / closed 语义，形成完整上下游边协议。
- **涉及文件/目录**：`queue/ffaframequeue.h`、`queue/ffaframequeue.cpp`、`queue/ffvframequeue.h`、`queue/ffvframequeue.cpp`
- **前置依赖**：P2-T02
- **最小验证方式**：frame queue 能在 finish 后有明确的读写行为；与 packet queue 接口风格一致。
- **风险点**：若 frame ownership 和 finish 协议交织不清，容易在 EOF 时造成 AVFrame 泄漏。
- **建议产出物**：协议化的 frame queue 实现

### P2-T05
- **任务ID**：P2-T05
- **任务标题**：改造 demux 与 decoder 的收发协议
- **目标**：把 demux -> decoder、decoder -> filter/encoder 的数据传递改成基于新队列协议，不再依赖空包 + clearQueue + stopFlag 的隐式结束方式。
- **涉及文件/目录**：`demuxer/demuxer.cpp`、`thread/ffdemuxerthread.cpp`、`decoder/ffadecoder.cpp`、`decoder/ffvdecoder.cpp`、`thread/ffadecoderthread.cpp`、`thread/ffvdecoderthread.cpp`
- **前置依赖**：P2-T03、P2-T04
- **最小验证方式**：decoder 收到 finish/EOF 后能有明确 flush 或退出逻辑； demux 停止不再依赖全局清队列。
- **风险点**：历史上的 flush serial 机制可能与新 finish 机制冲突，需要仔细定义优先级。
- **建议产出物**：基于新协议的 demux/decoder 路径实现

### P2-T06
- **任务ID**：P2-T06
- **任务标题**：改造 filter、encoder、mux 的收发协议
- **目标**：让 filter / encoder / mux 同样通过统一队列协议处理 EOF、finish、closed，不再在 stop 阶段各自做隐式判断。
- **涉及文件/目录**：`thread/ffafilterthread.cpp`、`thread/ffvfilterthread.cpp`、`thread/ffaencoderthread.cpp`、`thread/ffvencoderthread.cpp`、`thread/ffmuxerthread.cpp`
- **前置依赖**：P2-T05
- **最小验证方式**：stop 时 encoder/mux 不再靠 `nullptr + wake + clearQueue` 组合完成收尾；日志能区分正常 finish 和错误关闭。
- **风险点**：如果 mux 仍按旧思路等待两个队列同时存在数据，可能在新 finish 协议下提前退出或迟迟不退。
- **建议产出物**：协议化的 filter/encoder/mux 路径实现

### P2-T07
- **任务ID**：P2-T07
- **任务标题**：增加队列水位、finish 和 close 的观测日志
- **目标**：为每类核心队列增加低噪声但可定位的日志：队列满、finish 发出、receive finish、生效 close、错误关闭等。
- **涉及文件/目录**：`queue/`、`thread/`、`recorder/`
- **前置依赖**：P2-T06
- **最小验证方式**：运行 start / stop / pause / source switch 时，日志能看出关键边状态变化。
- **风险点**：日志过多会淹没真正错误；日志过少则无法支撑后续同步与 stop 重构。
- **建议产出物**：队列观测日志规范 + 实现

### P2-T08
- **任务ID**：P2-T08
- **任务标题**：完成 Phase 2 协议回归并清理主路径上的 `clearQueue()`
- **目标**：回归验证新队列协议生效后，把录制主路径上不再必要的 `clearQueue()` 清理或降级为异常兜底逻辑。
- **涉及文件/目录**：`queue/`、`thread/`、`event/`、`recorder/`
- **前置依赖**：P2-T07
- **最小验证方式**：主路径 stop 不再依赖 `clearQueue()`；连续 start/stop 可回归；尾段损坏概率下降。
- **风险点**：清理过早会暴露旧节点没有正确 finish 的问题；清理过晚则达不到 Phase 2 的结构目标。
- **建议产出物**：Phase 2 回归记录 + 主路径清理补丁

---

## Phase 3：把 filter 变成真正节点

### P3-T01
- **任务ID**：P3-T01
- **任务标题**：确认 FilterNode 路线并冻结设计边界
- **目标**：正式确定是“保留 `FFAFilterThread/FFVFilterThread` 并接成真节点”，还是“折叠成单一 FilterNode”；推荐路线 A，并冻结边界，避免边做边摇摆。
- **涉及文件/目录**：`filter/`、`thread/`、`document/`
- **前置依赖**：P2-T08
- **最小验证方式**：形成一份路线决策说明；说明保留/删除依据、节点职责、输入输出边界。
- **风险点**：若路线不冻结，Phase 3 之后的同步和 mux 改造会反复返工。
- **建议产出物**：`document/FilterNode 路线决策.md`

### P3-T02
- **任务ID**：P3-T02
- **任务标题**：接通 `FFAFilterThread` 成为真实音频节点
- **目标**：让音频 filter 线程真正成为调度图中的消费/生产节点，而不是当前这种“存在类和状态、但不是明确节点”的半接线状态。
- **涉及文件/目录**：`thread/ffafilterthread.cpp`、`filter/ffafilter.cpp`、`recorder/`
- **前置依赖**：P3-T01
- **最小验证方式**：音频 filter 有明确输入边和输出边； start/stop/EOF 路径清晰；日志中能观察到音频 filter 生命周期。
- **风险点**：当前音频混音与采样逻辑可能耦合在旧路径中，接通后会暴露时间戳和 ownership 问题。
- **建议产出物**：接通后的音频 filter 节点实现

### P3-T03
- **任务ID**：P3-T03
- **任务标题**：接通 `FFVFilterThread` 成为真实视频节点
- **目标**：让视频 filter 线程成为真实节点，并处理当前 `FFVFilter::initFilter()` 形同空转的问题。
- **涉及文件/目录**：`thread/ffvfilterthread.cpp`、`filter/ffvfilter.cpp`、`recorder/`
- **前置依赖**：P3-T01
- **最小验证方式**：视频 filter 有明确输入输出；预览与编码路径边界清晰；日志中能观察视频 filter 生命周期。
- **风险点**：视频预览和编码可能共享同一帧路径，接通后容易暴露复制与性能问题。
- **建议产出物**：接通后的视频 filter 节点实现

### P3-T04
- **任务ID**：P3-T04
- **任务标题**：清理旧 filter 直连旁路
- **目标**：删除或封存旧的“绕过 filter 直接进 encoder/mux”的旁路逻辑，避免后续继续出现双路径。
- **涉及文件/目录**：`thread/`、`filter/`、`recorder/`、`event/`
- **前置依赖**：P3-T02、P3-T03
- **最小验证方式**：录制主链路只存在一套 filter 路径；没有新旧两套路同时在线。
- **风险点**：旁路删得过快可能导致部分源切换或预览功能短暂失效，需要分步验证。
- **建议产出物**：filter 主路径唯一化补丁

---

### P3-T05
- **任务ID**：P3-T05
- **任务标题**：把 Filter 控制命令接入调度器
- **目标**：让 pause、resume、volume、source-change 等控制命令不再直接打进 thread，而是统一经 `CaptureScheduler` 下发到 FilterNode。
- **涉及文件/目录**：`event/`、`recorder/`、`filter/`、`thread/`
- **前置依赖**：`P3-T03`、`P3-T04`
- **最小验证方式**：pause/resume 只通过 scheduler 生效；调音量时不需要直接访问 filter thread 实例；旧入口不再形成双写路径。
- **风险点**：旧事件入口若不清理，会形成“双入口控制”；UI 若仍能绕过 scheduler 直接改底层对象，后续状态机会再次失效。
- **建议产出物**：`event/control_command.*`、`document/filter 控制命令路由表.md`

---

## Phase 4：引入 `RecorderSyncQueue`

### P4-T01
- **任务ID**：P4-T01
- **任务标题**：设计 `RecorderSyncQueue` 数据结构与放行规则
- **目标**：定义 limiting stream、最大缓存时长、音频固定帧长、视频放行条件、暂停后时间连续性等基础规则。
- **涉及文件/目录**：`queue/`、`document/`
- **前置依赖**：P3-T04
- **最小验证方式**：形成一份接口与规则设计文档；能够清楚描述何时放行音频、何时丢视频。
- **风险点**：如果规则设计过于贴近 `ffplay` 播放器模型，会把录制器带偏；如果过于理想化，又无法落地到当前链路。
- **建议产出物**：`queue/recorder_sync_queue.h` 草案 + 设计说明

### P4-T02
- **任务ID**：P4-T02
- **任务标题**：实现音频固定帧长与时间基归一
- **目标**：在同步队列中统一音频输出帧长和 time base，消除当前音频时间分片和编码输入颗粒度不稳定的问题。
- **涉及文件/目录**：`queue/recorder_sync_queue.cpp`、`thread/ffaencoderthread.cpp`、`filter/ffafilter.cpp`
- **前置依赖**：P4-T01
- **最小验证方式**：音频进入 encoder 前已具备稳定帧长；暂停/恢复后音频时间连续。
- **风险点**：如果固定帧长与现有编码器帧尺寸不匹配，可能导致额外拷贝或丢样。
- **建议产出物**：支持固定音频帧长的同步队列实现

### P4-T03
- **任务ID**：P4-T03
- **任务标题**：实现视频放行 / 丢帧策略
- **目标**：以音频为 limiting stream，在视频过快或积压过深时采取有控制的放行或丢帧，而不是让 mux 末端再做启发式补救。
- **涉及文件/目录**：`queue/recorder_sync_queue.cpp`、`thread/ffvencoderthread.cpp`
- **前置依赖**：P4-T01
- **最小验证方式**：视频积压时队列长度可控；长时间录制后不同步问题下降。
- **风险点**：策略过激会造成明显掉帧；策略过弱则仍会累积延迟。
- **建议产出物**：视频限流/丢帧策略实现

### P4-T04
- **任务ID**：P4-T04
- **任务标题**：接入 pause / resume 的统一时间连续性处理
- **目标**：把暂停/恢复对时间线的影响集中到同步模块，避免 filter、encoder、mux 各自扣除 pause 时间。
- **涉及文件/目录**：`queue/recorder_sync_queue.cpp`、`thread/ffaencoderthread.cpp`、`thread/ffvencoderthread.cpp`、`filter/ffafilter.cpp`
- **前置依赖**：P4-T02、P4-T03
- **最小验证方式**：暂停/恢复后录制文件时间连续；音视频不会出现明显跳时。
- **风险点**：旧 pause 逻辑与新同步逻辑叠加时，可能导致重复扣时。
- **建议产出物**：统一 pause/resume 时间处理补丁

### P4-T05
- **任务ID**：P4-T05
- **任务标题**：用同步队列替换 mux 主同步逻辑
- **目标**：移除或降级 `FFMuxerThread` 中以 `AdaptiveSync` 为主的末端同步逻辑，使 mux 只承担合法化和写出职责。
- **涉及文件/目录**：`thread/ffmuxerthread.cpp`、`queue/recorder_sync_queue.cpp`
- **前置依赖**：P4-T04
- **最小验证方式**：mux 不再主导音视频选择策略；同步主逻辑前移到 `RecorderSyncQueue`。
- **风险点**：如果同步队列接入不完整，移除 mux 启发式后会短暂放大不同步问题。
- **建议产出物**：简化后的 mux 同步逻辑

---

## Phase 5：引入 `PreMuxQueue + MuxCoordinator`

### P5-T01
- **任务ID**：P5-T01
- **任务标题**：设计 stream ready 协议与 `MuxCoordinator`
- **目标**：定义 encoder 打开后如何上报 stream ready、何时认为 mux 可以写 header、何时允许启动 mux thread。
- **涉及文件/目录**：`muxer/`、`encoder/`、`document/`
- **前置依赖**：P4-T05
- **最小验证方式**：形成一份 ready 协议说明；明确 audio/video stream ready 的上报时机和 header 条件。
- **风险点**：若 ready 判定太早，header 仍可能写在参数未稳定时；若判定太晚，会拖长启动时延。
- **建议产出物**：`muxer/mux_coordinator.h` 草案 + ready 协议说明

### P5-T02
- **任务ID**：P5-T02
- **任务标题**：实现 `PreMuxQueue`
- **目标**：为 mux 启动前的首包建立临时缓冲，避免首包早于 header 或在 mux 未 ready 时丢失。
- **涉及文件/目录**：`queue/pre_mux_queue.h`、`queue/pre_mux_queue.cpp`
- **前置依赖**：P5-T01
- **最小验证方式**：mux 未 ready 时首包进入 pre-mux queue； ready 后可按顺序 flush。
- **风险点**：预缓存队列若无边界，会把旧问题转移到新位置；若 flush 顺序错误，会引入首秒乱序。
- **建议产出物**：可工作的 `PreMuxQueue`

### P5-T03
- **任务ID**：P5-T03
- **任务标题**：实现 delayed mux start 与 header 时机控制
- **目标**：让 muxer 在所有必要流 ready 后统一写 header，再启动真正的 mux thread。
- **涉及文件/目录**：`muxer/mux_coordinator.cpp`、`thread/ffmuxerthread.cpp`、`muxer/ffmuxer.cpp`
- **前置依赖**：P5-T01、P5-T02
- **最小验证方式**：录制启动时 header 先于真实写包； mux thread 只在 ready 后启动。
- **风险点**：旧代码可能假设 mux thread 早已运行，接入 delayed start 后需补齐等待条件。
- **建议产出物**：delayed mux start 实现

### P5-T04
- **任务ID**：P5-T04
- **任务标题**：接通 encoder ready 事件并 flush pre-mux queue
- **目标**：把 audio/video encoder 参数稳定后的 ready 信号接入协调器，在 ready 后把 pre-mux queue 中的数据顺序 flush 给 mux。
- **涉及文件/目录**：`thread/ffaencoderthread.cpp`、`thread/ffvencoderthread.cpp`、`muxer/mux_coordinator.cpp`
- **前置依赖**：P5-T03
- **最小验证方式**：encoder ready 能被协调器感知；首包不会丢； flush 顺序正确。
- **风险点**：音视频 ready 先后不一致时，容易出现单流先冲刷导致另一流首秒缺失。
- **建议产出物**：encoder-ready 到 mux-ready 的联动实现

### P5-T05
- **任务ID**：P5-T05
- **任务标题**：完成首秒录制专项回归
- **目标**：把“开始录制前 3 秒和后 3 秒”的首秒行为单独验证，重点关注首包、header、首秒音视频同步和首秒日志。
- **涉及文件/目录**：`document/`、`build/`（运行验证）
- **前置依赖**：P5-T04
- **最小验证方式**：首秒录制文件可播放；无明显乱序；首秒音画同步稳定。
- **风险点**：如果不单独验证首秒，pre-mux queue 和 delayed start 的收益难以客观确认。
- **建议产出物**：`document/首秒录制专项回归报告.md`

---

## Phase 6：重做 stop / close / drain

### P6-T01
- **任务ID**：P6-T01
- **任务标题**：设计 stop / drain / finalize 状态流
- **目标**：把 stop 从“单个动作”重构为显式流程，定义每个阶段的进入条件、完成条件和超时策略。
- **涉及文件/目录**：`recorder/`、`document/`
- **前置依赖**：P5-T05
- **最小验证方式**：产出 stop 状态流图；能明确说明哪个节点在什么时机 send finish、flush、join、finalize。
- **风险点**：若 stop 流仍然靠隐式标志驱动，后续 drain 与 trailer 会继续混乱。
- **建议产出物**：`document/停止与收尾状态流.md`

### P6-T02
- **任务ID**：P6-T02
- **任务标题**：实现 source finish 与 decoder flush 传播
- **目标**：让 source 停止时通过统一 finish 协议通知 downstream，并让 decoder 显式 flush，而不是依赖空包和清队列兜底。
- **涉及文件/目录**：`demuxer/`、`thread/ffdemuxerthread.cpp`、`decoder/`、`recorder/`
- **前置依赖**：P6-T01
- **最小验证方式**：stop 时 decoder 能收到明确 finish / flush；日志中能看见传播链。
- **风险点**：旧 serial flush 逻辑可能与 stop flush 重叠，需要处理优先级。
- **建议产出物**：显式 source->decoder stop 传播实现

### P6-T03
- **任务ID**：P6-T03
- **任务标题**：实现 encoder flush 与 mux EOF 传播
- **目标**：在 filter / sync queue 停止后，让 encoder 完成 flush，再由 mux 通过 EOF 感知所有流结束。
- **涉及文件/目录**：`thread/ffaencoderthread.cpp`、`thread/ffvencoderthread.cpp`、`thread/ffmuxerthread.cpp`
- **前置依赖**：P6-T02
- **最小验证方式**：stop 后 encoder 进入 flush； mux 能收到所有流 EOF 并自然退出主循环。
- **风险点**：若 mux 仍依赖双路同时存在数据，EOF 传播后可能出现单边等待。
- **建议产出物**：encoder->mux 收尾传播实现

### P6-T04
- **任务ID**：P6-T04
- **任务标题**：实现 trailer 写出与 finalize 收口
- **目标**：确保 trailer 只在 in-flight 数据 drain 完后写出，并把写 trailer、join、release 串成统一 finalize 阶段。
- **涉及文件/目录**：`muxer/ffmuxer.cpp`、`thread/ffmuxerthread.cpp`、`recorder/capture_session.cpp`
- **前置依赖**：P6-T03
- **最小验证方式**：stop 后 trailer 可稳定写出；尾段文件可正常播放； finalize 顺序可从日志验证。
- **风险点**：若 trailer 时机过早，会丢尾包；过晚则可能 hang 在 finalize 阶段。
- **建议产出物**：finalize 阶段实现

### P6-T05
- **任务ID**：P6-T05
- **任务标题**：建立统一错误停机路径
- **目标**：把节点级错误统一升级到 scheduler/session 的错误停机入口，避免不同节点各自 stop 一半系统。
- **涉及文件/目录**：`recorder/capture_scheduler.cpp`、`recorder/capture_session.cpp`、`thread/`、`queue/`
- **前置依赖**：P6-T04
- **最小验证方式**：模拟任一关键节点报错后，系统能进入统一失败收口；不会残留半死不活线程。
- **风险点**：如果错误升级链不统一，会出现一部分节点退出、一部分节点继续跑的脏状态。
- **建议产出物**：统一错误停机实现

### P6-T06
- **任务ID**：P6-T06
- **任务标题**：完成停机时延与尾段完整性回归
- **目标**：测量 stop 到 release 的耗时，验证尾段无破损、无缺音、无花屏，并形成最终收尾验收记录。
- **涉及文件/目录**：`document/`、`build/`（运行验证）
- **前置依赖**：P6-T05
- **最小验证方式**：至少验证正常 stop、pause 后 stop、切源后 stop、错误 stop 四类场景；产出耗时和结果记录。
- **风险点**：若没有最终回归，stop 重构效果无法量化，也很难判断是否真正稳定。
- **建议产出物**：`document/停止与尾段完整性回归报告.md`

---

## QA：独立验收任务

### QA-01
- **任务ID**：QA-01
- **任务标题**：稳定性压测用例落地
- **目标**：把“连续 start/stop 100 次不崩溃”“切源无双重释放”等蓝图目标变成可重复执行的压测清单。
- **涉及文件/目录**：`document/`、`recorder/`、`thread/`、`queue/`
- **前置依赖**：`P6-T06`
- **最小验证方式**：至少跑 1 轮手工或脚本化 start/stop 压测；记录崩溃数、失败数、异常日志。
- **风险点**：没有压测脚本时，很难证明“看似稳定”真的稳定。
- **建议产出物**：`document/录制稳定性压测清单.md`、可选压测脚本草案

### QA-02
- **任务ID**：QA-02
- **任务标题**：长时间音视频同步验收
- **目标**：验证 10 分钟录制内音视频漂移是否控制在蓝图目标范围内。
- **涉及文件/目录**：`document/`、`queue/`、`muxer/`、`encoder/`
- **前置依赖**：`P6-T06`
- **最小验证方式**：录制固定场景 10 分钟；对比音视频事件点、日志时间差或媒体分析结果。
- **风险点**：若没有统一的验收样本和测法，同步问题很容易争论不清。
- **建议产出物**：`document/音视频同步验收方案.md`、标准测试场景说明

### QA-03
- **任务ID**：QA-03
- **任务标题**：背压与队列水位验收
- **目标**：验证视频积压不会无限增长，且超阈值时存在明确丢帧/限流行为。
- **涉及文件/目录**：`queue/`、`document/`、`recorder/`
- **前置依赖**：`P4-T05`、`P6-T06`
- **最小验证方式**：人为制造慢消费场景；观察队列长度、丢帧数、延迟是否受控。
- **风险点**：若水位指标不可观测，背压是否生效将无法确认。
- **建议产出物**：`document/背压验收清单.md`、队列水位日志样例

### QA-04
- **任务ID**：QA-04
- **任务标题**：stop 路径与所有权审计
- **目标**：验证 stop、异常 stop、source switch 三条高风险路径都满足“owner 唯一、路径可追踪、资源可回收”。
- **涉及文件/目录**：`recorder/`、`thread/`、`queue/`、`document/`
- **前置依赖**：`P0-T05`、`P6-T06`
- **最小验证方式**：列出资源 owner 清单；列出 stop 路径序列图；对照代码核查是否仍存在重复释放点。
- **风险点**：若缺少最终审计，历史隐患可能在重构后仍残留。
- **建议产出物**：`document/资源所有权审计表.md`、`document/stop 路径审计表.md`

### QA-05
- **任务ID**：QA-05
- **任务标题**：文档与任务完成定义收口
- **目标**：把各 Phase 的完成标准、依赖关系、验证记录统一沉淀，确保后续多人协作不会失焦。
- **涉及文件/目录**：`document/`
- **前置依赖**：`QA-01`、`QA-02`、`QA-03`、`QA-04`
- **最小验证方式**：每个阶段都能看到“已完成 / 阻塞 / 待处理”；每项任务都有验证记录和风险回填。
- **风险点**：若只有代码无任务闭环，后续阶段容易重复返工。
- **建议产出物**：`document/fftools 对照版任务推进表.md`、`document/阶段验收记录.md`

---

## 建议并行策略

### 可优先并行

- `P0-T01` 与现状日志/回归清单准备可并行
- `P1-T01` 与 `P1-T02` 可以并行设计
- `P2-T03` 与 `P2-T04` 在 `P2-T02` 完成后可并行
- `P3-T02` 与 `P3-T03` 在 `P3-T01` 冻结路线后可并行

### 不建议并行

- `P0-T02` / `P0-T03` 不建议并行修改同一释放路径
- `P4-T05` 必须在 `P4-T02 ~ P4-T04` 全部完成后执行
- `P5-T03` / `P5-T04` 与 `P6` 系列不建议交叉推进

---

## 关键里程碑

### 里程碑 M1：不再崩溃

完成条件：

- `P0-T01 ~ P0-T05` 全部完成
- 连续 start/stop 基本稳定

### 里程碑 M2：控制面统一

完成条件：

- `P1-T01 ~ P1-T07` 全部完成
- UI 不再直接控制媒体节点

### 里程碑 M3：队列协议统一

完成条件：

- `P2-T01 ~ P2-T08` 全部完成
- stop 主路径不再依赖 `clearQueue()`

### 里程碑 M4：同步与 mux 启动正确

完成条件：

- `P4-T01 ~ P4-T05`、`P5-T01 ~ P5-T05` 完成
- 首秒和长时间录制都稳定

### 里程碑 M5：生产级收尾

完成条件：

- `P6-T01 ~ P6-T06` 完成
- trailer、尾段、错误停机、停机耗时全部可验真
