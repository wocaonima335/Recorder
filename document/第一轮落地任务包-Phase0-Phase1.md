# 第一轮落地任务包（Phase 0 + Phase 1）

**任务包日期**：2026-03-08  
**来源文档**：`document/fftools 对照版可执行任务清单.md`  
**任务包目标**：先完成“止血 + 控制面收口”，在不重写底层媒体图的前提下，建立第一轮可落地、可验证、可继续演进的重构基线。

---

## 本轮纳入范围

### Phase 0：止血修复

- `P0-T01`：盘点录制主链路的所有权与释放路径
- `P0-T02`：移除线程类对业务对象的越权释放
- `P0-T03`：统一 `FFRecorderPrivate` 的释放顺序
- `P0-T04`：给 stop 路径加最小保护，削弱 `clearQueue()` 主作用
- `P0-T05`：建立 Phase 0 手工回归清单

### Phase 1：建立 `CaptureScheduler` / `CaptureSession`

- `P1-T01`：设计 `CaptureScheduler` 接口与状态枚举
- `P1-T02`：设计 `CaptureSession` 资源边界
- `P1-T03`：实现 `CaptureScheduler` 基础骨架
- `P1-T04`：实现 `CaptureSession` 基础骨架
- `P1-T05`：把 `main.cpp` 的录制控制入口切到调度器
- `P1-T06`：把 `FFRecorder` 收缩为 UI 桥接层
- `P1-T07`：为调度器加入基础日志和失败态升级

---

## 本轮明确不做

- 不重写 `queue` 协议，不引入统一 `finish/EOF/closed` 契约
- 不改 `filter -> encoder -> mux` 的收发协议
- 不重做 `RecorderSyncQueue`、`PreMuxQueue`、`MuxCoordinator`
- 不大规模删除 `FFRecorder` 现有 getter，只先收口控制入口
- 不一次性改写全部 `event/*.cpp` 的资源访问方式

---

## 落地顺序

### 第 1 步：先建立可验证基线

- 输出 `document/所有权矩阵-Phase0.md`
- 输出 `document/录制主链路回归清单-Phase0.md`
- 明确当前真正 owner、borrower、stop/close/delete 路径

### 第 2 步：先止血再抽象

- 去掉 `thread/` 中线程析构函数对队列、decoder、demuxer 的直接 `delete`
- 把对象释放收口到 `FFRecorderPrivate`
- 给 stop 路径增加更保守的控制保护，减少 UI 层和事件层直达底层

### 第 3 步：建立控制中心

- 新增 `CaptureScheduler`
- 新增 `CaptureSession`
- 先只建立“状态机 + 命令入口 + 会话生命周期骨架”

### 第 4 步：切断 UI 直连

- `main.cpp` 不再直接 `evt->work()`
- `main.cpp` 不再直接拼装完整录制启停流程
- 所有录制控制统一收口到 `CaptureScheduler`

### 第 5 步：把 `FFRecorder` 收缩为桥接层

- 保留 QML 属性与通知
- 保留底层 getter 作为第一轮兼容层
- 把控制职责迁移到 scheduler/session

---

## 本轮预计改动文件

### 文档

- `document/第一轮落地任务包-Phase0-Phase1.md`
- `document/所有权矩阵-Phase0.md`
- `document/录制主链路回归清单-Phase0.md`

### 线程止血

- `thread/ffadecoderthread.cpp`
- `thread/ffvdecoderthread.cpp`
- `thread/ffdemuxerthread.cpp`

### 录制控制面

- `recorder/ffrecorder.h`
- `recorder/ffrecoder.cpp`
- `recorder/ffrecorder_p.h`
- `recorder/ffrecoder_p.cpp`
- `recorder/capture_scheduler.h`
- `recorder/capture_scheduler.cpp`
- `recorder/capture_session.h`
- `recorder/capture_session.cpp`
- `recorder/CMakeLists.txt`

### UI 控制入口

- `main.cpp`

---

## 完成定义

- 线程析构函数不再释放非自身拥有的业务对象
- `FFRecorderPrivate` 仍然是当前第一轮的唯一资源释放收口点
- `CaptureScheduler` 成为录制控制唯一入口
- `main.cpp` 不再直接执行 `evt->work()` 或拼装完整启停链路
- `FFRecorder` 不再承担主要控制逻辑，而是作为 QML / UI 桥接层
- 文档、代码、最小构建验证三者一致

---

## 最小验收方式

- `main.cpp` 中录制控制函数只调用 scheduler
- 构建通过
- 连续执行以下回归时不出现明显双重释放或直接崩溃：
  - 重复 `start/stop`
  - 未录制时切换屏幕 / 摄像头
  - 录制中 `pause/resume`
  - 停止录制后再次开始
  - 退出应用前先 stop
