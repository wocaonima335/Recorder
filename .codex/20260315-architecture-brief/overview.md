# 简报视角

建议从四个视角组织最终简报：

1. **项目总体分层**
   - UI / QML
   - 调度与会话
   - 媒体节点主链
   - 预览链

2. **一次录制是怎么跑起来的**
   - `main.cpp` 调 UI 信号
   - `CaptureScheduler` 建状态
   - `CaptureSession` 负责 open / stop / release
   - `FFOpenSourceEvent` / `FFCloseSourceEvent` 做源级启停

3. **最近几轮真正改了什么**
   - Phase 0/1：所有权、session/scheduler、主控制链
   - Phase 2：统一边队列协议
   - Phase 3：filter 真节点化、控制旁路清理
   - 问题闭环：首帧冻结、pause/resume 时间戳

4. **快速上手建议**
   - 先读哪些文档
   - 先看哪些代码文件
   - 调试时先从哪些日志与节点入手
