# Recorder 原生采集适配方案：WASAPI / DXGI / WGC

> 状态：设计已批准；本次只交付文档和任务台账（D-01），未实施原生采集代码。
> 首个产品目标：当前 Windows / Qt 6.8 / MinGW 环境，不安装虚拟 DirectShow 采集设备，完成单显示器 + 系统声音 → H.264/AAC MP4。
> 执行与验收：[原生采集任务清单与验收](原生采集任务清单与验收.md)。历史：[P2/P3 台账](第二轮硬件适配任务清单-P2-P3.md)、[原修复计划](../plan.md)。

## 1. 路线与当前限制

采用 **P3 可靠性收尾 → WASAPI + DXGI Desktop Duplication → WGC → GPU 编码优化**。

首个验收配置：1080p、30fps、SDR、单显示器、一个系统音频端点。保留 DirectShow 摄像头/麦克风兼容路径；屏幕和系统音频不再默认依赖 `screen-capture-recorder` / `virtual-audio-capturer`。

首版走 CPU AVFrame 桥接，继续复用 H.264/AAC 编码器和 MP4 封装器。CPU 帧传输不等于 CPU 编码：NVENC 可接收经过转换的 CPU 帧。暂不纳入 HDR、多屏拼接、同时双音源混音、进程专属音频和零拷贝。

| 证据 | 已知事实 | 不可据此声称 |
|---|---|---|
| 历史构建/部署 | MinGW Release 曾成功编译部署 | 当前所有改动经过重新构建；真实录制成功 |
| DirectShow 日志 | `backend=dshow result=enumeration-failed fferr=-5 error=I/O error` | 操作系统不存在音频设备；设备成功枚举为空 |
| Session 源码 | 输入打开前调用 `startRecord()`；OpenEvent 仍返回 bool | 完整启动屏障和结构化失败已实现 |
| 停止链 | `requestStop()` 内 join；Scheduler 停止路径持锁等待 | 启动/停止竞争和所有回滚已安全 |
| Filter 源码 | 视频常用路径 `sendEncodeFrame()` 直接 enqueue；单音源路径也主要转发 | 已有完整 BGRA 转换和 WASAPI PCM 重采样 |
| 本地 MinGW 检查 | WASAPI/DXGI 主要头文件、导入库存在 | 最小程序已经编译运行并取得样本 |
| WGC 环境检查 | 缺实用 interop/projection；标准位置未发现可用 MSVC/SDK/匹配 Qt kit | 只改 preset 即可编译 WGC |

实际实现基于未提交工作树；不覆盖已有源码、不提交或推送 Git、不安装工具链。WGC 环境安装需要单独批准。

## 2. Source 边界与数据契约

### 2.1 职责分工

| 层 | 职责 | 不应承担 |
|---|---|---|
| Backend | 枚举、验证配置、创建 Source | 持有整条编码管线 |
| Source | 采集线程、COM/D3D 生命周期、原始帧、取消和故障事件 | 伪装成 FFmpeg URL 或压缩 packet |
| Scheduler | 配置快照、状态、session ID、UI 通知 | 持锁做设备 I/O 或 join |
| Session | 本次 source/pipeline 的准备、启动屏障、恢复、drain/abort | 把输入打开成功当作整体 Running |
| Filter/Converter | 格式转换、缩放、重采样、音量和必要的帧适配 | 依赖虚假的 Decoder/AVStream |
| Encoder/Muxer | 生产参数编码、流注册、包写入、尾包/尾部 | 长期借用已释放的 encoder context |

用小型 backend factory，不做动态插件系统。使用有类型的后端请求（例如 `std::variant`）；URL/format 只属于 DirectShow 请求。WASAPI 使用端点 ID，DXGI 使用显示器设备路径和解析后的拓扑，WGC 使用当前运行时目标。窗口句柄不能作为跨重启的永久设备 ID。

原生 Source 输出进入现有“解码后、过滤前”的 AVFrame 队列边界；DirectShow 仍通过 Demuxer → Decoder 到达同一边界。不向压缩 AVPacket 队列注入 PCM/BGRA。

### 2.2 格式与转换

新增 `media_format.h`：视频尺寸、pixel format、fps、time base、颜色信息；音频 sample rate、sample format、深拷贝 channel layout、time base。帧携带 session ID、source generation、公共时钟时间戳。

当前 `FFVFilter` / `FFAFilter` 的接口绑定 Decoder、codec context 和 AVStream；必须改为接受独立格式描述。**不能仅解除 Decoder 依赖，还必须实现并测试真实转换。**

- 视频：Source 交付 BGRA；在通用转换层用持久化 SwsContext 或实际启用的过滤图，完成 BGRA → YUV420P、缩放、必要的旋转/补边。按真实颜色信息设置转换，首版只验收 SDR。
- 音频：解析 WAVEFORMATEXTENSIBLE、valid bits、声道掩码；通用转换层使用持久化 SwrContext 规范化为首版 AAC 接受的 48kHz、stereo、FLTP。必须 drain 重采样残留并验证声道映射。
- 复用 `RecorderSyncQueue` 的音频分块能力，但不能继续无条件覆盖采集时间戳或维持另一份独立时钟。
- 现有 OpenGL 预览有格式/stride 假设，增加预览适配；预览停用或丢帧不得阻塞录制。

### 2.3 帧与队列所有权

项目已有 `FFBoundedQueue`：默认容量 30、`sendFinish()` 表示正常 EOF、`close()` 表示中止并清空；`start()` 不清旧数据。复用并测试这些能力，不重写平行队列体系。

实现前精确统一现有 move-ref/释放约定：成功入队后发送者不再访问帧内容；失败路径必须恰好释放一次。不能在现有队列已经消费帧的失败路径再次 free。

视频低延迟队列满时丢旧帧并计数；音频不得静默丢样本，积压超出明确上限则报告过载。队列容量换算为帧/样本时长后记录，所有等待可取消。迟到 session/generation 帧丢弃。

## 3. 统一时间轴与生命周期

### 3.1 公共时钟

采用 QPC 单调时钟，以会话起点换算相对时间；显式转换 QPC tick、WASAPI 100ns 和 FFmpeg time base。

- WASAPI 使用可靠设备时间戳和样本位置；timestamp error 有日志和回退策略。
- DXGI 映射画面更新时间，静态桌面按目标帧率重复最近画面；首帧等待有上限。
- 暂停只由统一时间轴扣除一次暂停时长，禁止 Source/Filter/Encoder 重复扣除。
- 设备恢复后 generation 更新，PTS 不回零。
- 静音包填零；健康端点无包时按样本位置补静音，真实包恢复后按时间区间裁齐，避免重复填入同一段样本。
- 故障导致的补静音/重复画面仅允许在有界恢复窗口内，必须标记恢复，不能无限掩盖采集失败。

### 3.2 两阶段启动

静态预检：选择、backend、参数、输出可创建。设备 I/O 不在 Scheduler 锁内执行。

异步 Preparing：打开 source → 得到格式/必要首帧 → 转换层 → 生产参数 encoder open → 注册本次预期流 → write header 成功 → Running。

复用真实首帧初始化编码器，但保留首帧用于后续编码。视频与音频分别报告 readiness；无声时根据已知音频格式建立静音时间线，不无限等待首个非静音包。整个准备过程可取消、有超时。移除 OpenEvent 对过早 `isRecording=true` 的依赖。

输出使用同目录独立临时文件、排他创建，并在成功 trailer/关闭后以不覆盖方式提交最终名称。检查文件名、目录权限、磁盘写错误；测试“目标已存在”和 TOCTOU 竞争。失败文件标注未完成，保留策略明确，不自动覆盖已有录制。

### 3.3 停止、失败与资源所有权

正常停止顺序：停止产帧 → source EOF → filter/resampler drain → encoder flush → packet EOF → mux trailer → 释放资源。

失败顺序：取消 → 唤醒所有等待 → abort 工作者 → 锁外 join → 按实际创建阶段释放。`requestStop()` 只发取消/唤醒，不自行 join。清理幂等，不让打开线程等待自身。

Scheduler 通过排队且带 session ID 的通知更新状态；接收者生命周期受控，过期通知不访问已析构 Session。停止过程中保持 Session 存活，绝不在锁外使用可能被另一线程释放的裸指针。

Muxer 深拷贝 codec parameters/time base，等待预期流时响应失败或取消；未写 header 不写 trailer。错误同时保留媒体角色、backend、设备、阶段和错误域（HRESULT/FFmpeg/应用），不能统一误归因于视频。

等待超时记录阻塞阶段，不强杀线程、不 detach 活跃工作者。FFmpeg 输入使用可取消机制并实测；不承诺无法取消的第三方驱动调用也必定在某秒内返回。

## 4. Windows 后端实现

### 4.1 WASAPI

枚举 active `eRender`，端点友好名与 `IMMDevice::GetId()` 分离。默认选项定义为“跟随默认多媒体输出”（`eMultimedia`），固定 ID 与默认跟随是不同配置。

采集线程内创建/使用/释放 COM 对象。共享模式 loopback：`IAudioClient`、`IAudioCaptureClient`、事件和 stop event；每次唤醒 drain 可用包。所有成功的 `GetBuffer()` 都配对 `ReleaseBuffer()`，复制完才释放系统缓冲。

`IMMNotificationClient` 只投递事件，不在通知回调里停止或重建。先实现设备丢失的有序失败，再加入 H-01 的有界恢复；固定 ID 不擅自切换另一端点，默认模式才跟随默认变化。建议恢复间隔 1/2/3 秒，总预算 10 秒，参数化并可被停止事件立即打断；用实际测试调整，不能当作已验证指标。

不依赖未证实的 FFmpeg `wasapi` input。文档存在、DLL 导入某库均不能证明输入设备可用。

### 4.2 DXGI Desktop Duplication

使用显示器设备路径、显示拓扑映射到 adapter LUID/output；adapter ordinal 和 HMONITOR 仅为当次枚举运行时信息。在输出所属 adapter 创建 D3D11 device。

循环：短超时 `AcquireNextFrame()` → 复制到复用 staging texture → 按 RowPitch map/copy → 解除 map → 配对 `ReleaseFrame()`。即使转换失败也必须释放 acquire 所有权。处理光标位置/形状、旋转和边界。

| 返回/事件 | 处理 |
|---|---|
| `DXGI_ERROR_WAIT_TIMEOUT` | 正常无更新，按输出节拍复用最近画面 |
| `DXGI_ERROR_ACCESS_LOST` | 释放 duplication，重新解析拓扑并重建 |
| device removed/reset | 重建 D3D device 及整个 source generation |
| 输入尺寸变化 | 重建采集/转换资源，输出仍固定为本次编码尺寸 |
| 锁屏/目标不可用 | 有界恢复并显示状态，耗尽后有序失败 |
| HDR/不支持颜色配置 | 明确不可用原因，不声称正确 SDR/HDR 转换 |

不同 GPU 的 CPU 桥接不要求直接共享 texture；记录捕获 LUID 和编码器信息。后续 GPU 编码路径才做严格设备互操作和同 adapter 策略。

### 4.3 WGC

WGC 在 WASAPI/DXGI 真实闭环后实施。显示器 Auto 默认已验证 DXGI；WGC 为兼容候选，窗口采集使用 WGC。运行时检查 API 可用性和目标有效性。

优先评估独立 MSVC/C++/WinRT DLL + 版本化 C ABI，保留 MinGW/Qt 主程序：

- DLL 内管理 WinRT apartment、GraphicsCaptureItem、free-threaded frame pool、FrameArrived、resize 和 device loss。
- 边界只传定长 POD、opaque handle、HRESULT、借用期明确的 BGRA buffer view。
- 不传 Qt/STL/AVFrame，不跨边界抛异常或跨 CRT 释放内存。
- stop 返回前注销回调并确认在途回调结束；主程序只从明确部署目录加载 DLL。
- frame pool 重建与 source generation 关联，过期 frame 不进入管线。

当前缺 MSVC/SDK；W-01 在安装获得授权并验证 bridge 前保持 blocked。不手写大批缺失 WinRT vtable 来绕过工具链问题。桥接失败后才另行评审完整 Qt MSVC 迁移及 FFmpeg ABI/部署验证。

fallback 只针对可降级的兼容故障，必须记录原因；访问拒绝、关闭目标或受保护内容不触发规避性质的替代采集。

## 5. 批次与发布门槛

| 批次 | 任务 | 退出条件 |
|---|---|---|
| 0：文档 | D-01 | 方案、24 项台账、旧进度纠正和链接校验 |
| 1：基础 | G-01、R-01～R-04、C-01～C-03、T-01 | 原生 API spike + 合成帧闭环 + 故障/取消自动化 |
| 2：实录 | A-01～A-02、V-01～V-02、I-01～I-03 | 无虚拟驱动的真实 MP4 和预览 |
| 3：稳定性 | H-01、T-02 | 失联恢复、长录和反复启停达标 |
| 后续：WGC | W-01～W-03 | 工具链、桥接、窗口/显示器及兼容策略通过 |
| 后续：性能 | E-01～E-02 | 隔离 probe、GPU texture 编码的性能/兼容证据 |

详细验收编号、状态与证据见任务台账。首版必须完整解码输出，检查 DTS、音画同步、正常退出与再次启动；不能用文件存在或 `_Exit(0)` 判通过。

当前不提供原生代码 build/run 命令，因为这些 target 尚未实现。实施 G-01 时交付真实 target、依赖和可运行命令，不添加不能配置的 MSVC preset。

## 6. 源码依据与 OBS 参考

本地关键入口：

- [Session](../recorder/capture_session.cpp)、[Scheduler](../recorder/capture_scheduler.cpp)、[OpenEvent](../event/ffopensourceevent.cpp)、[CloseEvent](../event/ffclosesourceevent.cpp)。
- [视频过滤](../filter/ffvfilter.cpp)、[音频过滤](../filter/ffafilter.cpp)、[同步队列](../queue/recordersyncqueue.cpp)、[有界队列](../queue/ffboundedqueue.h)。
- [Muxer](../muxer/ffmuxer.h)、[采集类型](../capture/capture_types.h)、[构建 preset](../CMakePresets.json)。

沿用前轮 OBS 研究记录的固定修订 `caaa0223401f2195128f9998265a0f66d84c9a02`，链接固定到该修订。本次文档交付未重新联网验证该修订的所有路径；正式实现时复核对应符号，不用移动的 master 充当不可变证据。

| 参考源码 | 借鉴范围 |
|---|---|
| [win-wasapi.cpp](https://github.com/obsproject/obs-studio/blob/caaa0223401f2195128f9998265a0f66d84c9a02/plugins/win-wasapi/win-wasapi.cpp) | 原生端点、loopback、采包、静音和重连 |
| [enum-wasapi.cpp](https://github.com/obsproject/obs-studio/blob/caaa0223401f2195128f9998265a0f66d84c9a02/plugins/win-wasapi/enum-wasapi.cpp) | ID 与显示名分离 |
| [duplicator-monitor-capture.c](https://github.com/obsproject/obs-studio/blob/caaa0223401f2195128f9998265a0f66d84c9a02/plugins/win-capture/duplicator-monitor-capture.c) | 显示器和后端策略 |
| [d3d11-duplicator.cpp](https://github.com/obsproject/obs-studio/blob/caaa0223401f2195128f9998265a0f66d84c9a02/libobs-d3d11/d3d11-duplicator.cpp) | duplication、帧所有权、重建 |
| [winrt-capture.cpp](https://github.com/obsproject/obs-studio/blob/caaa0223401f2195128f9998265a0f66d84c9a02/libobs-winrt/winrt-capture.cpp) | WGC、D3D11 frame pool、resize |
| [obs-nvenc.c](https://github.com/obsproject/obs-studio/blob/caaa0223401f2195128f9998265a0f66d84c9a02/plugins/obs-nvenc/obs-nvenc.c) | 能力注册/探测与实际编码区分 |

借鉴架构，不直接移植整套 OBS。不把模块化等同于所有插件进程隔离，不把代理提出的 WGC-first 建议当作 OBS 全局默认策略。若直接引入 OBS 源码，实施任务必须记录来源和许可证；既有 FFmpeg/x264 分发义务仍独立处理。
