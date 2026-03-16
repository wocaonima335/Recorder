# Phase 2 统一边队列协议落地总结

**统计日期**：2026-03-14  
**对应蓝图**：`document/fftools 对照版重构蓝图.md`  
**对应任务清单**：`document/fftools 对照版可执行任务清单.md`  
**对应阶段**：Phase 2：建立统一边队列协议  
**统计口径**：本文件统计本轮已经实际落地的 Phase 2 代码改造、验证结果、结构收益与当前边界，不把尚未进入主链的理想目标误写成已完成。

---

## 1. 这一轮为什么要改

Phase 2 的核心目标不是“多写几个 queue 类”，而是把录制主链从：

- 空包 / 空帧哨兵；
- `wakeAllThread()`；
- `clearQueue()`；
- `nullptr` 退出；
- `stopFlag`/`m_stop` 混合判断；

这种**隐式结束协议**，推进到：

- `sendFinish()`；
- `receive() -> Eof`；
- `close(RequestedStop)`；
- `close(Error, code)`；
- 上游 finish、下游 finish、错误关闭彼此可区分；

这种**显式边协议**。

如果不做这一步，主链会长期存在以下问题：

1. **结束语义混叠**
   - 正常 EOF、强制 stop、错误中断、下游不再消费，都可能被表现成“空指针返回”。

2. **stop 仍然主要靠扫垃圾**
   - 很多线程不是按协议收尾，而是最后靠 `clearQueue()` 清理残留。

3. **mux 无法知道上游到底是自然完成还是被打断**
   - 会导致过早退出、首包阶段直接返回、写 trailer 时机不稳等问题。

4. **队列虽叫 bounded，但主路径并不真正受容量约束**
   - 这会把流量问题、积压问题和结束语义问题混在一起，后续很难继续做同步和背压改造。

因此，Phase 2 的本质是：  
**先给主链的每一条媒体边建立统一 contract，再继续做 Phase 3 / Phase 4。**

---

## 2. 这一轮实际解决了什么

### 2.1 建立了统一边协议基础

本轮新增了统一协议头文件：

- `queue/media_queue_common.h`

主要统一了三类概念：

1. **读结果**
   - `MediaQueueResult::Ok`
   - `MediaQueueResult::Eof`
   - `MediaQueueResult::Again`
   - `MediaQueueResult::Closed`
   - `MediaQueueResult::DownstreamFinished`
   - `MediaQueueResult::Error`

2. **关闭原因**
   - `MediaQueueCloseReason::RequestedStop`
   - `MediaQueueCloseReason::Error`
   - `MediaQueueCloseReason::DownstreamFinished`

3. **统一读取返回结构**
   - `MediaQueueReadResult<T>`

这一步的意义是：

- 以后线程从队列里读出来的，不再只是“有没有东西”；
- 而是可以明确知道“为什么现在读不到东西”。

### 2.2 把 `FFBoundedQueue` 从线程安全容器升级为协议底座

本轮对 `queue/ffboundedqueue.h` 做了底层升级，使它不再只是一个“线程安全容器”，而是真正承载边协议的底座。

重点变化有：

1. **新增状态机**
   - 区分 open / upstream finished / closed；
   - 区分正常 finish 和错误关闭。

2. **新增统一接口**
   - `receive()`
   - `sendFinish()`
   - `receiveFinish()`
   - `close(reason, errorCode)`

3. **修复“bounded 名不副实”**
   - 过去阻塞入队主路径不看 `m_maxSize`；
   - 现在主路径入队会真正遵守上限。

4. **修复 `tryEnqueue` 满队列泄漏**
   - 过去 `tryEnqueueFromSrc()` 在满水位时直接 `return false`，但不会释放已 move 的对象；
   - 本轮已修掉这一点。

也就是说，本轮不是只“加了几个状态码”，而是把 queue 的底层行为也真正拉回了统一协议。

### 2.3 四类媒体队列都接入了统一协议

本轮把以下四类主链媒体队列都接到了统一协议上：

- `FFAPacketQueue`
- `FFVPacketQueue`
- `FFAFrameQueue`
- `FFVFrameQueue`

同时采用的是**新增不替换**策略：

- 新协议接口加上去；
- 旧接口仍然保留；
- 现有主链逐步切换；
- 避免一轮内把所有调用点一起推倒。

这样做的好处是：

- 可以先让主链稳定迁移；
- 不会一口气把 Phase 3 / Phase 4 需要的旧接口也打碎；
- 有利于边做边回归。

---

## 3. 主链上哪些节点已经切到统一协议

### 3.1 Demux → Packet Queue

`demuxer/demuxer.cpp` 本轮做了两类关键改变：

1. **正常 EOF 改成显式 `sendFinish()`**
   - 过去主要依赖 `enqueueNull()`；
   - 现在 `AVERROR_EOF` 发生时，packet queue 会显式收到 finish。

2. **错误路径改成显式 `close(Error, ret)`**
   - 这样下游可以区分“正常没有更多数据”和“上游出错关闭”。

这一步让 demux 端第一次具备了真正可传播的结束语义。

### 3.2 Packet Queue → Decoder Thread

`thread/ffadecoderthread.cpp`、`thread/ffvdecoderthread.cpp` 已切到：

- `receive()`
- `MediaQueueResult::Eof`
- `MediaQueueResult::Closed/Error`

行为变化是：

1. 收到 `Eof`
   - 调 `decode(nullptr)` 做 decoder flush；
   - 再向下游 frame queue 显式发 finish。

2. 收到 `Closed/Error`
   - 不再假装这是正常 EOF；
   - 直接按被打断路径退出。

这使得 decoder 线程不再只能依赖：

- `pkt == nullptr`
- `NULLP`
- `m_stop`

三者混用来判断结束原因。

### 3.3 Frame Queue → Encoder Thread

`thread/ffaencoderthread.cpp`、`thread/ffvencoderthread.cpp` 已切到：

- `receive()`
- `MediaQueueResult::Eof`

行为变化是：

1. 收到 `Eof`
   - 显式 drain encoder；
   - 让 encoder 把内部剩余包吐完；
   - 然后向 packet queue 显式发 finish。

2. 收到 `Closed/Error`
   - 作为被强制打断路径退出；
   - 不再混同为自然结束。

这一步非常关键，因为它把“frame 阶段自然结束”和“stop 强退”第一次区分开了。

### 3.4 Packet Queue → Mux Thread

`thread/ffmuxerthread.cpp` 是本轮最关键的收口点之一。

因为在旧逻辑里，mux 线程：

- 只会等首个音频包和首个视频包；
- 如果任何一侧因队列被关停而返回 `nullptr`，就只能提前退出；
- 既无法判断是自然 finish，还是被强制 stop，还是错误关闭。

本轮改造后，mux 线程也改成了显式：

- `receive()`
- `Eof`
- `Closed/DownstreamFinished/Error`

这样 mux 线程就具备了更明确的行为：

1. 如果一侧自然 finish
   - 可以继续消费另一侧直到其也完成；

2. 如果一侧被强制关闭
   - 可以按 stop 语义尽快退出；

3. 如果首包阶段就碰到 finish/close
   - 行为也不再只能靠 `nullptr` 猜。

这一步是让整个主链真正具备“边协议”意味的关键。

---

## 4. 这轮顺手修掉的结构性问题

虽然本轮主题是队列协议，但也顺手收掉了几类会明显阻碍协议落地的问题。

### 4.1 `tryEnqueue` 满队列泄漏

旧实现里，`FFVPacketQueue::tryEnqueue()` 会：

1. 先分配 `FFPacket`
2. 再 `move` 走 `AVPacket`
3. 若底层队列已满，直接 `return false`
4. 但不会释放刚刚分配和 move 走的对象

这意味着一旦引入真正的“队列满”语义，泄漏会快速放大。  
本轮已经修正。

### 4.2 有界队列真正变成“有界”

旧 `FFBoundedQueue` 名义上是 bounded queue，但实际主入队路径不看容量。  
本轮后，容量限制终于进入主路径行为，而不再只是 `tryEnqueue` 的局部判断。

### 4.3 一部分主路径 `clearQueue()` 已降级

本轮并没有把所有 `clearQueue()` 一口气删除，而是做了更保守的收口：

- 主链上那些已经可由 `finish / close` 解释掉的 `clearQueue()` 被降级或移除；
- 仍保留必要的异常兜底。

这符合蓝图里 P2-T08 的原则：

> 主路径 stop 不再依赖 `clearQueue()`，但不急于把所有兜底逻辑一次性删空。

---

## 5. 这一轮完成了哪些 Phase 2 任务

按照 `document/fftools 对照版可执行任务清单.md` 的拆分，这轮实际完成情况更准确地说是：

### 已完成或主链核心完成

- **P2-T01：定义统一的队列返回值与 finish 协议**
  - 已完成

- **P2-T02：把 `FFBoundedQueue` 改成真正有界阻塞队列**
  - 已完成主路径核心部分

- **P2-T03：改造音视频 packet queue 协议**
  - 已完成

- **P2-T04：改造音视频 frame queue 协议**
  - 已完成

- **P2-T05：改造 demux 与 decoder 的收发协议**
  - 已完成主链核心部分

- **P2-T06：改造 filter、encoder、mux 的收发协议**
  - 已完成主链核心部分  
  - 其中 mux、encoder 已进入主链；filter 已补协议兼容，但不是当前 active 主链节点

- **P2-T08：清理主路径上的 `clearQueue()`**
  - 已完成“主路径收缩版”，不是彻底清零版

### 部分完成

- **P2-T07：增加队列水位、finish 和 close 的观测日志**
  - 已有一部分日志，但还不算完全按蓝图收口
  - 这项更适合作为 Phase 2 收口补丁继续完善

---

## 6. 这一轮没有做什么

为了保持主链稳定，这轮也明确**没有**做以下事情：

### 6.1 没有把 `FFEventQueue` 一起纳入统一协议

当前统一的是**媒体边队列**，不是控制面事件队列。  
这是有意收敛范围，而不是遗漏。

原因很简单：

- 这轮目标是先把录制数据面边协议立住；
- `FFEventQueue` 属于控制面；
- 如果这轮把控制面和数据面一起改，会显著扩大回归面。

### 6.2 没有把 filter thread 真正接回主链

本轮虽然给 `FFAFilterThread` / `FFVFilterThread` 补了协议兼容接口，  
但它们**不是当前主录制链的真实节点**。

真正把 filter 接回主链，是 Phase 3 的工作，不应在本轮混做。

### 6.3 没有一轮内删除全部旧接口

本轮刻意保留了：

- `enqueue()`
- `dequeue()`
- `enqueueNull()`
- `wakeAllThread()`
- `close()`

等旧接口的兼容层。

原因不是舍不得删，而是为了：

- 保证主链逐步迁移；
- 降低一次性大改的回归风险；
- 给后续 Phase 3 / Phase 4 留稳定过渡面。

---

## 7. 修复后的验证结果

### 7.1 构建通过

本轮代码已通过：

- `cmake --build build_stopfix1312 --target appbandicam -j 4`

### 7.2 主链回归通过

本轮重新运行：

- `powershell -ExecutionPolicy Bypass -File tools/run_record_flow_tests.ps1 -BuildDir build_stopfix1312 -ExeName appbandicam.exe`

结果三条主链回归全部通过：

1. `start_wait5_stop`
2. `start_stop_start_stop`
3. `start_then_pause_resume_stop`

### 7.3 这说明了什么

这说明本轮协议改造至少已经证明：

1. 主链没有因为引入 `finish / close(reason)` 而被打崩；
2. stop/start 主链仍然能闭环；
3. pause/resume 主链仍然能闭环；
4. mux thread 的新读取逻辑没有把现有录制流程提前掐死。

这也是为什么这轮可以认定为：

> **Phase 2 主链核心已经落地。**

---

## 8. 这一轮的结构收益

如果只看“脚本通过”，这轮改造的价值会被低估。  
它真正带来的结构收益有四个：

### 8.1 正常结束与强制中断第一次可区分

过去：

- finish、close、错误、清队列，很多时候全都表现成 `nullptr`

现在：

- `Eof`
- `Closed`
- `DownstreamFinished`
- `Error`

已经被拉开了。

### 8.2 mux 不再只会靠 `nullptr` 猜上游状态

这一步对后续引入：

- pre-mux queue
- mux ready 协调
- sync queue

都非常关键。

### 8.3 `clearQueue()` 的结构地位被显著削弱

它从“主收尾手段”，开始退回到“异常兜底手段”。

### 8.4 为 Phase 3 / Phase 4 铺平了接口基础

如果没有这轮统一协议，下一步想做：

- FilterNode 真节点化
- RecorderSyncQueue
- mux 前同步

都会继续踩在模糊的 stop / EOF / close 语义上，很难稳定推进。

---

## 9. 当前边界与未完成项

这轮要如实说明边界，不能把“主链核心完成”写成“Phase 2 已完全结束”。

### 9.1 当前边界

当前更准确的表述是：

> **Phase 2 主链核心落地完成，但不是全部理想目标都已做完。**

### 9.2 未完全收口的部分

主要还有三类：

1. **P2-T07 观测日志还可以继续整理**
   - 目前已有部分日志，但还没有形成更系统的队列观测规范。

2. **旧接口还处于兼容保留阶段**
   - 未来如果进一步推进，可以逐步减少 `enqueueNull()` 这类旧语义入口。

3. **filter thread 还不是当前主链节点**
   - 协议已补，但真正接入主链属于 Phase 3。

---

## 10. 对下一步的意义

这轮落地后，最顺的下一步就是：

### 路线 A：先做 Phase 2 收口补充

重点补：

- 更系统的队列观测日志；
- 进一步清理已不再必要的 `clearQueue()`；
- 把 Phase 2 的“兼容层接口”再收紧一轮。

### 路线 B：直接进入 Phase 3

也就是：

- 把 `FFAFilterThread` / `FFVFilterThread` 接成真正节点；
- 把当前“协议已就位、但 filter 未接主链”的状态继续往前推进。

如果从工程收益角度看，当前更推荐：

> **基于这轮稳定的主链协议，直接进入 Phase 3。**

因为 Phase 2 的主链基础已经具备，继续迟迟不接 FilterNode，反而会让兼容层停留过久。

