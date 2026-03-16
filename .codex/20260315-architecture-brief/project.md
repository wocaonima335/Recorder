# 项目范围

- 控制层：`recorder/`, `main.cpp`
- 事件与会话启动/关闭：`event/`
- 媒体边与队列协议：`queue/`
- 线程节点：`thread/`
- 节点实现：`demuxer/`, `decoder/`, `filter/`, `encoder/`, `muxer/`
- 预览链路：`opengl/`
- 历史总结与阶段文档：`document/`

# 当前重点问题

- 项目曾从“事件驱动 + 多线程拼接”逐步收口到“`CaptureScheduler -> CaptureSession -> FFRecorder` + 媒体节点 DAG”
- 需要向用户快速解释：
  - 现在的控制链和数据链分别是什么
  - 首帧冻结、暂停恢复时间戳、统一边队列协议、FilterNode 真节点化等改造分别落在哪里
  - 用户接手代码时应该先看哪些文件
