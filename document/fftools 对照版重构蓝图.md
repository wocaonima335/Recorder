# fftools 对照版重构蓝图

**文档日期**：2026-03-08  
**适用范围**：`d:\Qtprogram\bandicam` 当前录制主链路  
**对照范围**：`E:\Bandicam\FFmpeg-master\FFmpeg-master\fftools` 中的 `ffmpeg.c`、`ffmpeg_sched.*`、`thread_queue.*`、`sync_queue.*`、`ffmpeg_demux.c`、`ffmpeg_dec.c`、`ffmpeg_filter.c`、`ffmpeg_enc.c`、`ffmpeg_mux*.c`  
**文档目标**：把前期分析收束成一份可落地、可排期、可验收的重构蓝图，指导项目从“事件驱动拼线程”演进为“调度器驱动的录制 DAG 流水线”。

---

## 1. 背景与结论

当前项目已经具备屏幕、摄像头、系统音频、麦克风采集和基础预览/录制能力，但主问题不在“某个编码参数不够好”，而在于整体工程结构已经偏离可维护区间：

1. **控制面和数据面混在一起**  
   `main.cpp`、`FFRecorder`、`FFOpenSourceEvent`、`FFCloseSourceEvent`、各线程对象都在直接操纵生命周期，导致开始、暂停、切源、停止之间的边界不清晰。

2. **所有权边界不清晰**  
   线程对象和 `FFRecorderPrivate` 同时释放业务对象，已经具备典型的双重释放和悬挂指针风险。

3. **停止与收尾语义不完整**  
   当前大量依赖 `clearQueue()`、`wakeAllThread()`、`stop()` 组合来“粗暴结束”，而不是通过 EOF、flush、drain、join 的明确协议做收尾。

4. **时间戳职责分散**  
   filter、encoder、mux 三层都在写或修正时间，导致音视频漂移、暂停后时间跳变、尾段不同步等问题反复出现。

5. **队列虽多，但缺协议**  
   现有队列更像“线程安全容器”，还不是“有界、可终止、可背压、可传播错误”的生产级边队列。

经过对 `fftools` 的对照分析，最终结论是：

> **本项目不应继续沿着“全局事件队列 + 多个业务线程 + 局部补丁”的方向演进，而应升级为“以 `CaptureSession/CaptureScheduler` 为中心的 DAG 录制流水线：边级有界队列负责数据传递，前置同步模块负责 A/V 放行，pre-mux queue 负责延迟启动，EOF/flush 明确沿边传播，mux 只负责合法化和写出”。**

---

## 2. 为什么要对照 `fftools`

这里重点不是“照抄 FFmpeg 代码”，而是借鉴 `fftools` 的**工程组织方式**。

`fftools` 的关键启发有六个：

### 2.1 单一调度中心掌握全拓扑

FFmpeg CLI 中，真正掌握全图状态的是 `Scheduler`，而不是某个 demuxer、decoder 或 muxer 线程。  
它统一负责：

- 节点注册
- 边连接
- 启动顺序
- 终止传播
- backpressure
- mux 就绪时机
- 全局完成条件

对本项目的含义是：

- `FFRecorder` 不能再继续作为“全局资源仓库 + 业务入口 + 生命周期控制器 + UI 状态对象”的混合体
- 应拆出显式的 `CaptureScheduler` 与 `CaptureSession`

### 2.2 数据面只走边级队列

`fftools` 中 packet/frame 的流动是：

`demux -> decoder -> filter -> encoder -> mux`

每一条边都有自己的队列和明确的发送/接收协议，而不是所有节点都挤在一条全局事件总线上。

对本项目的含义是：

- `FFEventQueue` 只能保留为控制面或 UI 面事件通道
- 录制数据面必须改成 packet/frame 级的专属边队列

### 2.3 finish / EOF / flush 是协议，不是约定俗成

`ThreadQueue` 明确区分：

- 发送端结束
- 接收端结束
- 正常数据
- EOF
- EAGAIN
- 错误

而不是用“空指针 + 清队列 + stopFlag”混合表达。

对本项目的含义是：

- `clearQueue()` 不能再承担主要收尾职责
- 必须引入真正的 `send_finish()` / `receive_finish()` / `EOF` 语义

### 2.4 同步应前移为独立模块

`sync_queue` 的核心思想不是“写文件前再选一下音频还是视频”，而是：

- 定义 limiting stream
- 比较各流 head/tail 时间
- 在 mux 前决定哪些帧允许放行

对本项目的含义是：

- 当前 `FFMuxerThread` 中的 `AdaptiveSync` 只能算末端补救
- 录制器需要一个 mux 前同步模块，而不是让 mux 成为同步算法主场

### 2.5 mux 延迟启动是必要设计，不是优化项

FFmpeg 会等待：

- 输出流 ready
- 编码器参数稳定
- header 可写
- 必要时 SDP 写完

之后才真正启动 mux 线程。

对本项目的含义是：

- `startRecord()` 后立即起 muxer thread 的方式不稳
- 应引入 pre-mux queue 和 mux ready 协调器

### 2.6 trailer 写出属于收尾最后阶段

`fftools` 的终止顺序本质上是：

1. 请求终止
2. EOF 沿边传播
3. 各节点 flush / drain
4. join 各线程
5. 写 trailer
6. 统一释放

对本项目的含义是：

- stop 不能再等价于“停线程 + 清队列”
- stop 必须变成一个可传播、可等待、可验收的完整流程

---

## 3. 当前项目与 `fftools` 的核心差距

下表给出对照版差距清单。

| 维度 | 当前 Bandicam | fftools 参考做法 | 差距判断 |
| --- | --- | --- | --- |
| 控制中心 | `main.cpp` + `FFRecorder` + 各事件对象共同控制 | `Scheduler` 单点掌握全图 | 控制面分裂 |
| 数据传递 | 事件总线 + 若干队列混用 | 边级 packet/frame queue | 数据面边界不清 |
| 队列语义 | 有队列，无完整 finish 协议 | `ThreadQueue` 有 send/recv finish | 停止语义缺失 |
| 同步策略 | mux 末端启发式补救 | mux 前 `sync_queue` 限流 | 同步位置错误 |
| mux 启动 | 直接启动 | 所有流 ready 后延迟启动 | 首包/首秒竞态高 |
| 停止流程 | `stop + wake + clearQueue` | terminate + EOF + drain + trailer | 收尾粗暴 |
| 时间戳职责 | filter / encoder / mux 多头处理 | 各层职责更清晰 | 漂移根因之一 |
| 资源所有权 | 线程与上下文重复 delete | 业务对象 owner 明确 | 高风险崩溃点 |

---

## 4. 当前项目需要优先修正的结构性问题

### 4.1 事件系统不应再承担数据面调度

当前问题：

- `FFEventLoop` 从 `FFEventQueue` 取事件
- 再把事件投递给 `FFThreadPool`
- 生命周期操作在不同事件里并发发生

这种模式适合轻量控制消息，不适合管理录制图中的重资源节点。

应对策略：

- 保留控制事件，但它们只向 `CaptureScheduler` 发命令
- 不再直接 stop/wait/close demuxer、decoder、encoder、muxer

### 4.2 `FFRecorder` 需要从“单体控制器”拆成“会话 + 调度”

建议拆分为：

- `CaptureScheduler`
  - 负责状态机
  - 负责命令处理
  - 负责启动/停止/切源编排
  - 负责监控和故障升级

- `CaptureSession`
  - 代表一次录制会话
  - 独占所有业务节点、队列和线程
  - 生命周期为 `create -> run -> stop -> release`

- `RecorderViewModel`
  - 继续服务于 QML 的属性通知
  - 不再直接持有底层媒体对象

### 4.3 队列需要升级为“边协议”

当前 `FFBoundedQueue` 更像一个线程安全容器，应升级成统一 contract：

```cpp
enum class QueueResult {
    Ok,
    Eof,
    Again,
    Closed,
    DownstreamFinished,
    Error,
};
```

每条边至少具备：

- `send(item)`
- `sendFinish()`
- `receive(item)`
- `receiveFinish()`
- `close(error)`

其中：

- `sendFinish()` 表示“上游没有更多数据了”
- `receiveFinish()` 表示“下游已经不再消费了”
- `close(error)` 表示“当前边因错误关闭”

### 4.4 同步模块应独立于 mux

建议在 encoder 前或 mux 前引入一个简化版 `RecorderSyncQueue`：

- 输入：已归一时间基的音频帧、视频帧
- 输出：允许进入 encoder / mux 的帧
- 目标：以音频为 limiting stream，控制视频放行/丢帧

第一阶段不需要照搬 `sync_queue` 的全部能力，但至少需要：

- limiting stream 概念
- 最大缓存时长
- 固定音频帧长
- 视频过快时的丢帧策略
- 暂停/恢复后的时间连续性

### 4.5 mux 需要增加 ready 协调和 pre-mux queue

建议新增 `MuxCoordinator`：

- 编码器打开后上报 stream ready
- 所有必要流 ready 后：
  - 初始化 muxer
  - 写 header
  - flush pre-mux queue
  - 启动 mux 线程

这样可以避免：

- 首包早于 header
- 音视频流参数还未稳定就开始写
- 首秒录制异常

### 4.6 时间戳职责必须重新分层

建议新分层如下：

#### Demux 层

- 只负责输入侧时间基保留或最小修正
- 不产生“录制壁钟时间”

#### Decode 层

- 不再创造输出 PTS
- 只保留解码后的原始时序信息

#### Filter / Sync 层

- 统一完成：
  - 采样率/帧率归一
  - 输出时基选择
  - pause/resume 扣除
  - 同步放行

#### Encode 层

- 使用上游统一后的时间戳
- 不再发明第二套壁钟

#### Mux 层

- 只做：
  - time_base rescale
  - 单调性保护
  - trailer 写出

---

## 5. 目标架构蓝图

建议的目标架构如下：

```text
UI / QML
   |
   v
RecorderViewModel
   |
   v
CaptureScheduler
   |
   +--> CaptureSession
           |
           +--> SourceController
           |      +--> ScreenSource
           |      +--> CameraSource
           |      +--> SystemAudioSource
           |      +--> MicSource
           |
           +--> DemuxNode(s)
           +--> DecodeNode(s)
           +--> FilterNode(s)
           +--> RecorderSyncQueue
           +--> EncodeNode(s)
           +--> PreMuxQueue
           +--> MuxCoordinator
           +--> MuxNode
           |
           +--> Metrics / State / ErrorReporter
```

### 5.1 角色划分

#### `CaptureScheduler`

职责：

- 接收控制命令：start / stop / pause / resume / source switch
- 持有当前 `CaptureSession`
- 管理外部状态机
- 处理致命错误升级
- 汇总指标并通知 UI

不负责：

- 直接处理 packet/frame
- 直接 delete 业务节点

#### `CaptureSession`

职责：

- 拥有本次录制的完整图
- 拥有本次录制的全部资源
- 创建节点与边
- 启动所有 worker
- 执行 stop/drain/release

#### `MediaNode`

建议抽象统一节点接口：

```cpp
class MediaNode {
public:
    virtual ~MediaNode() = default;
    virtual bool start() = 0;
    virtual void requestStop() = 0;
    virtual void join() = 0;
    virtual const char* name() const = 0;
};
```

可落地子类：

- `DemuxNode`
- `DecodeNode`
- `FilterNode`
- `EncodeNode`
- `MuxNode`

#### `MediaQueue`

职责：

- 负责边级数据传递
- 提供背压
- 提供 finish 协议
- 提供错误关闭

#### `RecorderSyncQueue`

职责：

- 负责 A/V 放行与节流
- 统一 pause/resume 后的连续性
- 为 encoder/mux 提供稳定的输出节拍

#### `MuxCoordinator`

职责：

- 收集 stream ready 事件
- 统一 header 时机
- 控制 pre-mux queue flush
- 启动真正的 mux thread

---

## 6. 建议状态机

建议为 `CaptureScheduler` 建立显式状态机：

```text
Idle
  -> Preparing
  -> Starting
  -> Running
  -> Paused
  -> Stopping
  -> Draining
  -> Finalizing
  -> Closed
  -> Failed
```

### 状态说明

- `Idle`：无活动会话
- `Preparing`：创建 session、节点、队列、连接图
- `Starting`：启动消费者节点，等待 ready
- `Running`：正常录制
- `Paused`：暂停录制，但保持会话
- `Stopping`：接受到停止请求，开始发 stop/finish
- `Draining`：等待在途数据消费完
- `Finalizing`：写 trailer、释放输出资源
- `Closed`：正常结束
- `Failed`：异常终止

### 状态转换约束

1. `Running -> Starting` 禁止逆转
2. `Stopping` 开始后禁止新 source switch
3. `Paused` 不允许重建图，只允许恢复或停止
4. `Failed` 必须走统一 release

---

## 7. 分阶段落地计划

以下计划按“先止血，再改形，再升级协议”排序。

### Phase 0：止血修复

**目标**：先解决最容易崩溃的问题，为后续重构扫清地雷。

#### 任务

1. 清理线程析构中的越权释放
2. 明确每类对象的单一 owner
3. 停止把 `clearQueue()` 作为主收尾手段
4. 给现有 stop 流程加最小保护

#### 交付物

- 所有权清单
- 无双重释放的基础代码

#### 验收

- 连续 start/stop 不出现崩溃
- 切源后不出现明显 double free / use-after-free

---

### Phase 1：建立 `CaptureScheduler` / `CaptureSession`

**目标**：先把控制中心立起来。

#### 任务

1. 新建 `CaptureScheduler`
2. 新建 `CaptureSession`
3. `main.cpp` 不再直接执行底层事件对象
4. `FFRecorder` 收缩为 UI 适配层或桥接层

#### 建议新增文件

- `recorder/capture_scheduler.h`
- `recorder/capture_scheduler.cpp`
- `recorder/capture_session.h`
- `recorder/capture_session.cpp`

#### 验收

- start/stop/pause/resume 都通过统一入口
- 不再由 UI 层直接操纵底层节点对象

---

### Phase 2：建立统一边队列协议

**目标**：把“线程安全容器”升级为“生产级媒体边协议”。

#### 任务

1. 设计 `MediaQueueResult`
2. 为 packet/frame queue 增加 `sendFinish/receiveFinish`
3. 建立 EOF 和 error 传播
4. 真正启用有界阻塞语义

#### 建议新增/调整文件

- `queue/media_queue_common.h`
- `queue/ffboundedqueue.h`
- `queue/ffapacketqueue.*`
- `queue/ffvpacketqueue.*`
- `queue/ffaframequeue.*`
- `queue/ffvframequeue.*`

#### 验收

- stop 时不依赖大面积 `clearQueue()`
- 上下游均可感知 finish
- 视频积压时能体现真实背压

---

### Phase 3：把 filter 变成真正节点

**目标**：消除“filter 半接线”状态。

#### 两种路线

**路线 A：保留 filter thread，做成真节点**  
适合后续要做混音、叠加、缩放、音量控制。

**路线 B：删除 filter thread，把逻辑折叠到单一 FilterNode**  
适合尽快做瘦身。

#### 推荐

本项目推荐 **路线 A**，因为已经存在：

- 多音频源
- 预览
- 视频源切换
- 音量控制潜力

#### 验收

- `FFAFilterThread/FFVFilterThread` 要么明确参与图，要么彻底退出图
- 不再存在“有类、有状态、没接线”的中间态

---

### Phase 4：引入 `RecorderSyncQueue`

**目标**：把主同步从 mux 前移。

#### 第一阶段简化能力

1. 音频为 limiting stream
2. 支持固定音频帧长
3. 视频过快时允许丢帧
4. 支持 pause/resume 后的连续时间线
5. 支持最大缓存时长

#### 可暂不做的复杂能力

- overflow heartbeat 的完整机制
- 任意多流 DAG 同步
- subtitle heartbeat 之类特殊路径

#### 建议新增文件

- `queue/recorder_sync_queue.h`
- `queue/recorder_sync_queue.cpp`

#### 验收

- 10 分钟录制内音视频漂移稳定
- 暂停/恢复后时间连续
- 视频卡顿时不再把音频拖爆缓存

---

### Phase 5：引入 `PreMuxQueue + MuxCoordinator`

**目标**：解决首秒异常和 mux ready 竞态。

#### 任务

1. 建立每路输出流 ready 上报机制
2. 新建 pre-mux queue
3. 所有必要流 ready 后统一写 header
4. flush pre-mux queue 后再启动 mux thread

#### 建议新增文件

- `muxer/mux_coordinator.h`
- `muxer/mux_coordinator.cpp`
- `queue/pre_mux_queue.h`
- `queue/pre_mux_queue.cpp`

#### 验收

- 首包不早于 header
- 开始录制首秒不乱序
- 首秒音视频同步明显改善

---

### Phase 6：重做 stop / close / drain

**目标**：建立生产级收尾流程。

#### 目标流程

```text
request_stop
  -> source send finish
  -> decoder flush
  -> filter / sync queue drain
  -> encoder flush
  -> mux receive EOF
  -> write trailer
  -> join threads
  -> release resources
```

#### 关键原则

1. stop 是流程，不是动作
2. trailer 写出晚于 drain 完成
3. release 晚于 join 完成
4. 错误中断也必须走统一收口

#### 验收

- 输出文件尾段不损坏
- trailer 稳定写出
- stop 延迟可测量、可观察

---

## 8. 对现有目录的建议落地方式

为了尽量减少大拆目录成本，建议第一阶段沿用现有目录并增量增加：

```text
recorder/
  capture_scheduler.h/.cpp
  capture_session.h/.cpp
  recorder_state.h

queue/
  media_queue_common.h
  recorder_sync_queue.h/.cpp
  pre_mux_queue.h/.cpp

thread/
  media_node_thread.h/.cpp

muxer/
  mux_coordinator.h/.cpp

event/
  control_command.h/.cpp
```

这样做的优点：

- 对现有模块侵入更低
- 可以分阶段替换
- 便于在旧实现和新实现之间并行迁移

---

## 9. 迁移策略

为了避免一次性大改，建议采用“双轨迁移”：

### Step 1

先引入 `CaptureScheduler`，但底层仍调用旧节点。

### Step 2

替换 stop/close 路径，让新调度器接管生命周期。

### Step 3

逐条边替换旧队列为新协议队列。

### Step 4

引入 `RecorderSyncQueue`，移除 mux 主同步逻辑。

### Step 5

加入 pre-mux queue，改造 mux 启动顺序。

### Step 6

删除不再使用的旧事件直控逻辑。

---

## 10. 风险与控制措施

### 风险 1：重构周期过长

**应对**：

- 采用分阶段迁移
- 每阶段都有可验收结果
- 优先先止血，再优化

### 风险 2：音视频时间策略改动后短期回归

**应对**：

- 每阶段保留日志与指标
- 先让 mux 不再“主导同步”
- 再逐步前移时间责任

### 风险 3：旧 UI 调用路径与新控制面冲突

**应对**：

- 强制 UI 只走 `CaptureScheduler`
- 禁止 UI 直接接触媒体节点对象

### 风险 4：暂停/恢复回归复杂

**应对**：

- 明确 pause 仅影响 scheduler 状态和时间扣除
- 不在多个线程里各自维护独立 pause 语义

---

## 11. 验收标准

### 11.1 稳定性

- 连续 start/stop 100 次不崩溃
- source switch 不出现双重释放
- 停止后文件可正常播放

### 11.2 同步

- 连续录制 10 分钟内音视频漂移不超过 1 帧
- 暂停/恢复后不会出现明显跳时
- 尾段音画不分离

### 11.3 时延与背压

- 视频积压时不会无限增长
- 队列水位可观测
- 超过阈值时有明确丢帧或限流策略

### 11.4 工程质量

- 所有权清单明确
- 所有 stop 路径可追踪
- 每条边都有 finish 协议

---

## 12. 本蓝图不建议机械照搬的 `fftools` 设计

### 12.1 不建议直接照搬 `ffplay` 的播放器时钟模型

原因：

- `ffplay` 的目标是“展示”
- 录制器的目标是“稳定采集与封装”

可以借鉴：

- `serial` 失效判断
- pause/resume 时钟冻结与恢复

不建议直接搬：

- `get_master_clock()`
- `compute_target_delay()`
- `video_refresh()` 那套播放器调度

### 12.2 不建议第一阶段就做通用多流 DAG

原因：

- 项目当前只有录制器主链路
- 先把两路实时流做稳更重要

第一阶段建议固化为：

```text
capture -> demux -> decode -> filter -> sync -> encode -> mux
```

等主链路稳定后，再考虑更通用的图。

### 12.3 不建议第一阶段完整复制 `overflow_heartbeat`

原因：

- 实现复杂
- 当前收益不如先把基本协议立起来

建议先做：

- 缓冲窗口
- limiting stream
- 音频固定帧长
- 视频限流/丢帧

---

## 13. 建议的实施顺序总结

### 必做

1. Phase 0：所有权止血
2. Phase 1：`CaptureScheduler/CaptureSession`
3. Phase 2：边队列协议
4. Phase 6：stop/drain/trailer 重做

### 强烈推荐

5. Phase 4：`RecorderSyncQueue`
6. Phase 5：`PreMuxQueue + MuxCoordinator`

### 视资源决定

7. Phase 3：filter 体系深度重构

---

## 14. 一句话版本

**Bandicam 的正确演进方向，不是继续在现有事件系统上打补丁，而是对照 `fftools` 把录制链路重构为“调度器驱动的 DAG 流水线”：控制面统一、数据面分边、队列有协议、同步前移、mux 延迟启动、stop 有 drain、trailer 最后写出。**

