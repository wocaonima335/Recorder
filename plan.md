# Recorder 硬件适配修复计划

> 基线：`local/buildable-63007a2` / `63007a2ba9fdce3a00a14d3fb7993ad68a8f9276`
> 目标：从“绑定开发机 DirectShow 设备名的录制原型”演进为“可发现、可选择、可预检、可诊断的 Windows 录制程序”。
> 本文中的“完成”均指代码、构建和验收通过；不将历史构建产物或旧测试日志视为当前机器验证。

## 当前计划入口与历史范围

后续开发以 [原生采集适配方案](document/原生采集适配方案-WASAPI-DXGI-WGC.md) 和 [任务清单与验收](document/原生采集任务清单与验收.md) 为准：先完成 P3 生命周期/转换/时钟前置工作，再打通 WASAPI + DXGI，之后才接 WGC。

本文第 1–后续章节保留为最初 P0–P4 设计记录，**其中“当前”描述属于当时基线，不是最新实现状态**。P0 编码器候选顺序与 P1 音频桥接已有修改，P2/P3 仍是部分实现；最新证据见 [P2/P3 纠正台账](document/第二轮硬件适配任务清单-P2-P3.md)。

关键修正：

- DirectShow `enumeration-failed fferr=-5` 是枚举失败，不证明操作系统没有设备。
- 原生 WASAPI/DXGI/WGC 不是替换 FFmpeg URL；必须引入原始帧 Source，补齐当前转发型 Filter 的实际格式转换。
- 编码器/首帧/header readiness 属于异步 Preparing，不可能仅靠静态预检全部完成。
- WGC 本地工具链尚未落实；保留 MinGW，先验证 WASAPI/DXGI，WGC 独立桥接需要单独环境门槛。
- 本次只交付新方案和台账，未实现上述原生采集或取得新的录制成功证据。

## 1. 原始结论与阻塞点（历史基线）

当时工程已存在以下媒体处理主链结构（不代表当前机器已成功录制）：

```mermaid
flowchart LR
    QML[QML 控制] --> Bridge[QmlBridge]
    Bridge --> Scheduler[CaptureScheduler]
    Scheduler --> Session[CaptureSession]
    Session --> Open[FFOpenSourceEvent]
    Open --> Demux[Demuxer]
    Demux --> Decode[Decoder]
    Decode --> Filter[Filter]
    Filter --> Encode[Encoder]
    Encode --> Mux[Muxer]
```

但输入端和编码器策略仍处于原型状态。

| 发现 | 当前事实 | 影响 |
|---|---|---|
| 屏幕采集源固定 | `video=screen-capture-recorder` | 没安装第三方 DirectShow filter 时无法录屏 |
| 系统音频源固定 | `audio=virtual-audio-capturer` | 没安装虚拟音频采集器时启动失败；当前机器日志已复现 |
| 摄像头/麦克风固定 | `Integrated Camera`、特定 Realtek 中文名 | 换机器、换语言、换设备后失效 |
| 音频 UI 未接通 | QML 发出音频选择信号，但 `main.cpp` 未连接到 Scheduler | 点击系统音频/麦克风不保证改变真实采集配置 |
| 枚举逻辑名实不符 | `PrintDshowDevices()` 使用 `gdigrab` 枚举窗口 | 没有可用于设备选择的 DirectShow 设备列表 |
| 硬编策略回归 | 当前顺序为 `libx264 → NVENC → AMF → QSV` | 只要软件编码可用，就不会尝试 RTX 5060 Ti 的 NVENC |
| 失败信息不足 | 打开失败只记录日志，Session 回调只返回 `bool` | UI 无法说明缺少哪个设备或如何修复 |
| 录制状态过早置位 | 打开设备前已调用 `FFRecorder::startRecord()` | 设备打开失败后可能出现“看似录制中”的错误状态 |

当前机器已验证：Windows 可以检测到 Realtek/NVIDIA 音频硬件与 RTX 5060 Ti，但 DirectShow 枚举没有发现项目所要求的 `screen-capture-recorder` 与 `virtual-audio-capturer`。因此 P0/P1 可立即开发和验证；P2/P3 解决机器绑定与错误可见性；P4 才移除第三方采集 filter 依赖。

## 2. 优先级与依赖

```mermaid
flowchart TD
    P0[P0 编码策略与诊断] --> P2[P2 设备枚举与配置模型]
    P1[P1 音频 UI 桥接] --> P2
    P2 --> P3[P3 预检与结构化失败]
    P3 --> P4A[P4-A WASAPI 系统音频]
    P3 --> P4B[P4-B WGC 屏幕采集]
```

| 优先级 | 主题 | 交付价值 | 前置条件 |
|---|---|---|---|
| P0 | 硬件编码优先与诊断 | 让可用 NVIDIA/AMD/Intel 硬编真正被尝试，并记录实际结果 | 无 |
| P1 | 音频源 UI 桥接 | 修复已有 UI 与后端脱节 | 无 |
| P2 | 真实设备枚举与配置模型 | 去除开发机设备名绑定 | P0/P1 可并行完成 |
| P3 | 预检与错误传播 | 失败可理解、可恢复，不残留半启动管线 | P2 |
| P4-A | WASAPI loopback | 系统音频不再依赖虚拟 DirectShow 音频设备 | P2、P3 |
| P4-B | WGC 屏幕采集 | 屏幕录制不再依赖 `screen-capture-recorder` | P2、P3 |

P0 与 P1 是小范围、低拓扑风险修复，应先独立提交、独立回归。P2/P3 是输入层重构，必须先稳定接口再进入 P4；不要把 WASAPI、WGC、设备模型和错误重构混在同一轮修改中。

## 3. P0：恢复硬件编码优先并补齐可观测性

### 目标

恢复并验证以下编码候选策略：

```text
h264_nvenc → h264_amf → h264_qsv → libx264
```

当前机器优先目标是让 RTX 5060 Ti 使用 `h264_nvenc`；若真实生产参数打开失败，必须继续回退而不是错误地保持“已选择 NVENC”状态。

### 修改范围

| 文件 | 修改内容 |
|---|---|
| `encoder/ffvencoder.h` | 定义 `VideoEncoderSelection`，保存最终选中编码器及候选失败原因；提供只读访问器 |
| `encoder/ffvencoder.cpp` | 改为硬件优先；使用真实宽高、帧率、像素格式、码率和候选专用字典逐一尝试 `avcodec_open2()` |
| `thread/ffvencoderthread.cpp` | 成功初始化后将不可变编码选择结果通知 Recorder |
| `recorder/ffrecorder.h` | 添加 QML 只读属性：`selectedVideoEncoder`、`selectedVideoEncoderIsHardware`、`selectedVideoEncoderDetail` |
| `recorder/ffrecoder.cpp` | 在 Qt 主线程更新属性并发出通知；写入结构化选择日志 |
| `main.cpp` | 扩展自动化场景或日志断言入口 |
| `tools/run_record_flow_tests.ps1` | 增加编码选择日志校验 |

### 实施步骤

1. 在 `FFVEncoder` 中定义候选描述：FFmpeg 名称、展示名称、硬件标志、后端类别。
2. 将候选列表固定为 NVENC、AMF、QSV、libx264。
3. 将生产编码参数的构造抽为公共 helper，避免当前“1280×720 临时 probe”和实际编码配置分叉。
4. 对每个候选创建独立 `AVCodecContext` 和 `AVDictionary`，用实际参数调用 `avcodec_open2()`。
5. 只有真实 `avcodec_open2()` 成功后才提交 `codecCtx` 和 `VideoEncoderSelection`。
6. 每个失败候选记录：名称、FFmpeg 错误码、`av_strerror()` 文本和失败阶段。
7. 从 `std::thread` 通过 `QMetaObject::invokeMethod(..., Qt::QueuedConnection)` 更新 QML 绑定对象，禁止在编码线程直接修改 QML 可见状态。
8. 日志要求包含一次明确记录：候选顺序、逐项失败原因和最终 winner。

### 验收标准

- 静态检查中不存在软件编码排在 NVENC 前面的候选列表。
- 可用 NVENC 的机器上，日志显示：
  ```text
  [VEnc] selected encoder h264_nvenc hardware=true
  ```
- 无硬编环境中，程序明确记录 NVENC/AMF/QSV 的失败原因，最终选择 `libx264`。
- 某候选仅能通过默认 probe、但无法通过真实分辨率或字典参数时，必须继续回退或返回准确失败。
- QML 和日志显示的是**实际选择结果**，而不是预期策略名称。
- 每个录制 session 仅发布一次最终编码器选择结果。

### 风险与回滚

- P0 会改变性能和画质路径：原本默认 CPU `libx264` 的机器可能开始使用 GPU。
- 若 NVENC 实际生产配置失败，必须可自动回退 `libx264`；不能因为恢复硬编优先导致完全无法录制。
- 回滚边界仅限候选顺序与可观测性，不回滚 P2/P3 的输入层设计。

## 4. P1：接通系统音频与麦克风 UI 控制

### 目标

让现有 QML 按钮真正修改下一次录制的音频源配置，并让 UI 反映 Scheduler 接受后的权威状态。

### 当前断点

```mermaid
sequenceDiagram
    participant UI as OptionsArea.qml
    participant Main as Main.qml
    participant Bridge as QmlBridge
    participant Scheduler as CaptureScheduler

    UI->>Main: systemAudioClicked / microphoneClicked
    Main->>Main: openSystemAudio / openMicrophone
    Note over Main,Bridge: 当前缺少连接
    Bridge-->>Scheduler: changeAudioSource(bool)
```

### 修改范围

| 文件 | 修改内容 |
|---|---|
| `main.cpp` | 在 `QmlBridge` 增加 `onOpenSystemAudio()` 与 `onOpenMicrophone()`；连接 QML 信号到两个槽 |
| `recorder/capture_scheduler.{h,cpp}` | 保持 `changeAudioSource(bool)` 为唯一变更入口；提供当前选择的只读查询或通知 |
| `recorder/ffrecorder.{h,cpp}` | 向 QML 暴露权威音频源状态，例如 `useSystemAudio` |
| `qml/Main.qml` | 将音频选择作为请求发送，不保留独立的最终状态来源 |
| `qml/OptionsArea.qml` | 绑定后端确认的状态；收到拒绝时恢复视觉选中状态 |
| `tools/run_record_flow_tests.ps1` | 增加系统音频和麦克风场景日志断言 |

### 实施步骤

1. 添加 `QmlBridge` 音频槽：
   - 系统音频调用 `changeAudioSource(true)`。
   - 麦克风调用 `changeAudioSource(false)`。
2. 将 `CaptureScheduler` 成功接收的源选择同步给 QML 可见对象。
3. QML 不应在点击瞬间永久修改本地状态；后端拒绝（Preparing、Stopping、录制中）时恢复原选择。
4. 日志增加有效配置输出：
   ```text
   audioSource=system|microphone
   audioDevice=<selected-id-or-url>
   ```
5. 将当前全局音频电平表定义为“当前录制输入/混音电平”；如果未来要分别显示每个源，再单独设计多 sampler，不在 P1 偷换概念。

### 验收标准

- 选择系统音频后，新 session 日志明确显示 `audioSource=system`。
- 选择麦克风后，新 session 日志明确显示 `audioSource=microphone`。
- 录制期间请求切换时，后端拒绝且 UI 不发生错误切换。
- 停止后切换、再次录制时，下一 session 使用新选择。
- 添加 `start_system_audio_then_stop` 与 `start_microphone_then_stop` 自动化场景；即使设备不存在，也要断言请求已正确传递到配置与预检阶段。

## 5. P2：建立真实设备枚举和可配置采集模型

### 目标

移除以下开发机绑定常量作为运行时权威配置：

```cpp
video=Integrated Camera
video=screen-capture-recorder
audio=virtual-audio-capturer
audio=麦克风阵列 (Realtek(R) Audio)
```

用可枚举的设备模型和稳定 ID 替代显示名称、中文本地化名称和硬编码 URL。

### 设计边界

```mermaid
flowchart LR
    UI[QML 设备选择] --> Model[CaptureDevice 模型]
    Model --> Config[CaptureConfig]
    Config --> Backend[ICaptureBackend]
    Backend --> Request[InputRequest]
    Request --> Demux[Demuxer]
```

`Demuxer` 只负责打开已经解析好的输入请求，不再同时承担设备发现、后端选择和调试输出。

### 修改范围

| 文件 | 修改内容 |
|---|---|
| 新增 `capture/capture_types.h` | 定义 `CaptureBackend`、`CaptureDevice`、`VideoCaptureConfig`、`AudioCaptureConfig`、`InputRequest` |
| 新增 `capture/capture_backend.h` | 定义 `ICaptureBackend::enumerate()`、`validate()`、`makeInputRequest()` |
| 新增 `capture/dshow_capture_backend.{h,cpp}` | 使用真实 `dshow` 枚举并生成 DirectShow 输入请求 |
| 新增 `capture/CMakeLists.txt` | 构建捕获后端模块 |
| `recorder/capture_session.{h,cpp}` | 接收解析后的设备和后端配置，不再由 bool 映射到全局 URL |
| `recorder/capture_scheduler.{h,cpp}` | 管理选中设备 ID、后端、刷新与配置生成 |
| `recorder/ffrecorder_p.h` | 删除或废弃设备 URL 全局常量 |
| `demuxer/demuxer.{h,cpp}` | 删除热路径 `PrintDshowDevices()` 调用；接收 `InputRequest` |
| `qml/OptionsArea.qml`、`qml/settingpage.qml` | 增加设备刷新、设备选择、不可用状态显示 |

### 实施步骤

1. 定义设备结构：
   - `id`：后端可打开的稳定 ID / 输入名。
   - `displayName`：仅用于 UI。
   - `backend`、`kind`、`isDefault`、`available`、`error`。
2. 使用：
   ```cpp
   av_find_input_format("dshow")
   avdevice_list_input_sources(...)
   ```
   枚举真实 DirectShow 输入；深拷贝 `AVDeviceInfoList` 内容后立即释放。
3. 不再使用 `gdigrab` 的 `list_windows` 结果充当设备枚举；窗口枚举如需保留，改为独立且明确命名的诊断功能。
4. 将 raw URL 的生成压缩到 DirectShow backend：QML 和通用 `CaptureConfig` 只保存设备 ID，不能拼接 `audio=` 或 `video=`。
5. 首版可向 QML 暴露 `QVariantList`，后续设备热插拔需要时升级为 `QAbstractListModel`。
6. 屏幕 DirectShow filter 仍明确显示为外部依赖：检测到才可选，缺失时标记不可用；P2 不静默降级至其他采集后端。
7. 设备选择的持久化只保存稳定 ID；显示名称不得作为唯一匹配键。

### 验收标准

- 有多个摄像头/麦克风的机器上，刷新能得到每个设备的独立 ID 与显示名。
- 选择任意枚举设备后，实际传入 FFmpeg 的输入来自选择结果，而非编译期常量。
- 已选设备断开后显示不可用状态，并阻止开始录制。
- 未安装 `screen-capture-recorder` 时，屏幕 DirectShow 项显示具体缺失原因。
- `Demuxer::initDemuxer()` 不再无条件输出 gdigrab 窗口枚举日志。
- 连续刷新、打开、关闭不泄漏 `AVDeviceInfoList`、格式上下文，也不永久改变 FFmpeg 全局 log level。

## 6. P3：录前预检、结构化失败与可恢复状态

### 目标

将“`Error: I/O error`”变为可操作的错误，例如：

```text
系统音频不可用：未找到 DirectShow 设备 “virtual-audio-capturer”。
请改选可用设备，或启用 WASAPI 系统音频后端。
```

### 修改范围

| 文件 | 修改内容 |
|---|---|
| 新增 `capture/capture_result.h` | 定义 `CaptureStartResult`、`CaptureError`、错误阶段和修复建议 key |
| `demuxer/demuxer.{h,cpp}` | 返回 FFmpeg 错误码、错误文本、未消费选项和输入上下文 |
| `event/ffopensourceevent.{h,cpp}` | 将 `bool` 初始化结果改为结构化结果并聚合音视频失败 |
| `recorder/capture_session.{h,cpp}` | 回调传递 `CaptureStartResult`，失败时执行统一清理 |
| `recorder/capture_scheduler.{h,cpp}` | 保存结构化错误，决定 `Failed` / `Idle` 转换 |
| `recorder/ffrecorder.{h,cpp}` | 暴露状态、最后错误、是否可以开始录制 |
| `qml/Main.qml`、`qml/RecordButton.qml`、`qml/OptionsArea.qml` | 显示 Preparing、Failed、错误说明和重试入口 |
| `muxer/ffmuxer.{h,cpp}` | 输出目标与 header 写入失败的结构化结果 |

### 启动顺序调整

当前顺序存在问题：

```text
FFRecorder::startRecord()
→ 清队列 / 启 sampler / 置录制标志
→ 后台打开设备
→ 才发现设备不存在
```

目标顺序：

```mermaid
sequenceDiagram
    participant Scheduler
    participant Session
    participant Backend
    participant Recorder

    Scheduler->>Session: start(config)
    Session->>Backend: validate(config)
    Backend-->>Session: device / format / output / encoder preflight
    alt 预检失败
        Session-->>Scheduler: CaptureStartResult(error)
        Scheduler-->>Scheduler: Failed + 错误通知
    else 预检成功
        Session->>Recorder: startRecord()
        Session-->>Scheduler: CaptureStartResult(success)
        Scheduler-->>Scheduler: Running
    end
```

### 实施步骤

1. 定义错误字段：
   - `stage`：配置、设备枚举、输入格式、输入打开、流信息、解码、编码、muxer、输出 header、线程启动。
   - `role`：屏幕、摄像头、系统音频、麦克风、视频编码器、muxer。
   - `backend`、设备 ID、设备显示名。
   - FFmpeg 错误码与 `av_strerror()` 文本。
   - 用户消息、修复建议 key、是否可重试。
2. 所有输入/编码/mux 初始化函数不再只 `qDebug` 后返回 `false`；必须携带失败上下文。
3. 在调用 `FFRecorder::startRecord()` 前完成可行的预检：设备存在、后端可用、输出目录可写、输入格式可用、输入流类型匹配、编码器生产参数可打开。
4. 对无法完全前置的失败，执行统一 rollback：停止 sampler、清除录制标志、关闭已打开输入、停止线程、终止 muxer、清队列。
5. QML 以后端状态为准：Preparing 显示准备中，Failed 显示明确错误，成功落盘后才显示完成。
6. 输出路径也在预检中验证。`E:\Qt\Video\output.mp4` 不应被静默覆盖；唯一文件名策略可在此阶段并入。

### 验收标准

- 缺少系统音频设备时，不进入 `Running`，`isRecording == false`，并显示设备缺失说明。
- 缺少屏幕 DirectShow filter 时，错误必须指出 filter / 后端不可用，而非通用 `session open failed`。
- 输出目录不可写时，源线程尚未启动即失败，错误包含目标路径。
- 视频成功、音频失败或反向失败时，已启动的一侧会完整关闭，无卡死 worker。
- 用户修复配置后可从 `Failed → Preparing → Running` 重试。
- 自动化测试增加无设备、无效输出和编码器不可用场景，并断言无 Running、无残留录制标志、进程可退出。

## 7. P4-A：以 WASAPI loopback 替换虚拟系统音频设备

### 目标

使系统音频录制不再依赖：

```text
dshow + audio=virtual-audio-capturer
```

而是直接捕获用户选择的 Windows 输出端点，支持默认播放设备或明确指定端点。

### 实施路径

1. 在 P2 的 `ICaptureBackend` 下新增 `WasapiCaptureBackend`。
2. 用 MMDevice API 枚举 render endpoint：默认多媒体端点、可选指定端点、端点名称和稳定 ID。
3. 实施前先运行时验证当前 FFmpeg 是否提供：
   ```cpp
   av_find_input_format("wasapi")
   ```
   若 FFmpeg 输入后端不可用，P3 错误必须说明“部署的 FFmpeg 不包含 WASAPI”，不能伪装为设备丢失。
4. 若 FFmpeg WASAPI 输入满足需要，则 backend 生成 loopback 输入请求；否则实现原生 WASAPI producer 并把 PCM 帧接入现有音频解码/重采样边界。
5. 定义默认端点变化策略：
   - 用户选择“默认设备”：设备切换时按策略重连或可恢复失败。
   - 用户选择指定 ID：断连时提示重新选择，不暗中切到别的设备。
6. 验证采样率、声道布局和现有 `RecorderSyncQueue` 的时间戳契约。

### 验收标准

- 未安装 `virtual-audio-capturer` 时，系统音频依然可以录制。
- 默认输出端点与显式选择端点都可工作。
- 输出设备切换有确定且可见的行为。
- 动态录制测试中 A/V 时长差仍满足既有阈值。
- 麦克风输入保持独立可用，不因 loopback 引入回归。

## 8. P4-B：以 Windows Graphics Capture 替换屏幕 DirectShow filter

### 目标

使屏幕录制不再依赖：

```text
video=screen-capture-recorder
```

### 架构约束

WGC 返回 D3D11 图像帧，不是 FFmpeg demux packet。因此不能把 WGC 简化成把 `config.format` 改为一个字符串。

推荐首阶段数据流：

```mermaid
flowchart LR
    WGC[WGC Screen Producer] --> Frames[AVFrame / vDecoderFrmQueue]
    Frames --> Filter[FFVFilterThread]
    Filter --> Encoder[FFVEncoderThread]
    Encoder --> Mux[FFMuxerThread]
```

WGC 屏幕路径应绕过：

```text
Demuxer → FFDemuxerThread → FFVDecoder
```

但保留现有 filter、preview、encoder、同步队列和 mux 下游契约。

### 修改范围

| 文件 | 修改内容 |
|---|---|
| 新增 `capture/wgc_screen_capture_producer.{h,cpp}` | 选择 monitor/window、创建 D3D11/WGC session、产出并时间戳化帧 |
| `capture/capture_backend.{h,cpp}` | 增加 WGC backend 类型与能力检测 |
| `recorder/ffrecorder_p.h` | 去除“每个视频源都必有 Demuxer+Decoder”的假设 |
| `event/ffopensourceevent.{h,cpp}` | 按 backend 分支启动 DirectShow 或 WGC |
| `event/ffclosesourceevent.cpp` | WGC producer 的 stop、drain、EOF 和资源释放 |
| `recorder/capture_session.cpp` | backend 生命周期归属与 stop/join 顺序 |
| `thread/wincomscope.h` | 仅在实测需要时补充 WinRT apartment 初始化 |
| `qml/OptionsArea.qml`、设置页面 | monitor/window 选择、权限/可用性、fallback 状态 |
| `CMakeLists.txt`、`CMakePresets.json` | 添加所需 Windows/D3D 依赖；验证 MinGW 可行性，必要时新增 MSVC preset |

### 实施策略

1. **先验证工具链**：当前是 MinGW preset。WGC/C++ WinRT 投影、Windows SDK 头和链接兼容性必须在写完整功能前验证；必要时将 WGC backend 限定为 MSVC 构建。
2. **先做 monitor capture**：窗口选择、HDR、多显示器 DPI、区域裁剪延后，避免一次引入所有边界。
3. **先做兼容 CPU bridge**：将 D3D11 texture 受控 readback/转换为 CPU `AVFrame` 并注入现有 filter 前。这不是零拷贝，但风险较低。
4. **后续再做 GPU frame 直通**：只有在性能测量证明需要时，才迁移为 D3D11 hardware frame → NVENC 的零拷贝链。
5. 定义分辨率/DPI 变化、monitor disconnect、权限拒绝、pause/resume 和多次 start/stop 的资源生命周期。

### 验收标准

- 未安装 `screen-capture-recorder` 时，WGC 屏幕录制可运行。
- 用户至少可以选择目标显示器。
- 画面变化时，输入、编码、预览哈希持续变化，无首帧冻结。
- 没有 non-monotonic DTS 警告；音视频同步满足现有动态测试阈值。
- 重复启动、停止、暂停、恢复不会泄漏 D3D11/WinRT/COM 对象或残留线程。
- 显示器断连、DPI/尺寸改变按既定策略提示并可恢复。

## 9. 测试与发布门槛

### 现有测试资产

| 位置 | 作用 | 需要扩展的方向 |
|---|---|---|
| `tools/run_record_flow_tests.ps1` | start/stop、restart、pause/resume 生命周期 | 增加音频切换、无设备、预检失败、编码选择检查 |
| `tools/run_phase4_long_record_dynamic.ps1` | 真实动态屏幕录制、文件、时长、A/V 差、hash、DTS 检查 | 增加 WGC backend 场景；缺少关键探测值时必须失败而非跳过 |
| `main.cpp` 的 `BANDICAM_AUTOTEST_SCENARIO` | GUI 自动化场景驱动 | 添加系统音频、麦克风、预检失败、编码器回退场景 |

### 每阶段最小验证

```powershell
# 配置与编译
cmake --preset windows-mingw-release
cmake --build --preset windows-mingw-release

# 部署
powershell -NoProfile -ExecutionPolicy Bypass `
  -File .\tools\deploy-local.ps1

# 现有生命周期回归
.\tools\run_record_flow_tests.ps1 `
  -BuildDir build\windows-mingw-release `
  -ExeName appbandicam.exe
```

P4 的真实设备测试必须在记录设备、驱动版本、GPU、输出端点、显示器配置和 FFmpeg 构建信息的机器矩阵上执行。不能只以开发机一次成功为“通用硬件适配已完成”的证据。

### 发布门槛

1. P0/P1：可独立发布内部测试构建；日志必须能报告编码器与选中音频源。
2. P2/P3：至少三台非开发环境机器完成设备发现、选择、失败提示和短录制。
3. P4-A：无虚拟音频驱动的干净 Windows 机器完成系统音频录制。
4. P4-B：无 `screen-capture-recorder` 的干净 Windows 机器完成 WGC 屏幕录制。
5. 发布包必须包含 Qt/QML、FFmpeg、MinGW runtime 与许可清单；继续核对当前 GPL FFmpeg / x264 / x265 构建的分发义务。

## 10. 推荐执行顺序

```text
第 1 轮：P0 + P1
  - 恢复 NVENC/AMF/QSV 优先级。
  - 让日志和 QML 显示实际选中的编码器。
  - 接通系统音频/麦克风 UI。

第 2 轮：P2
  - 引入设备与后端模型。
  - 实现真实 DirectShow 设备刷新和选择。
  - 去除硬编码开发机设备名。

第 3 轮：P3
  - 设备、输出、编码器预检。
  - 结构化错误、回滚和 QML 可恢复状态。

第 4 轮：P4-A
  - WASAPI loopback 系统音频。

第 5 轮：P4-B
  - WGC monitor capture。
  - 评估 CPU bridge，再决定是否做 GPU 零拷贝。
```

最终验收标准不是“程序能启动”或“有一条旧机器日志”，而是：用户在没有开发者指导的 Windows 机器上能看见真实设备、选择设备、理解失败原因，并产出可播放、音画同步的录制文件。
