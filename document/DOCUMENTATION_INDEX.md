# Bandicam 全量文档索引

> 本索引用于统一归档 `document/` 目录下的规划文档、问题复盘、阶段任务包、规范清单、专题分析和交付资料。  
> 如果你想快速找到“某一轮改了什么、为什么改、如何验证”，建议先看“问题复盘”和“阶段落地”两个分区。

---

## 1. 快速入口

### 1.1 最近最值得优先阅读

1. `document/屏幕预览与播放首帧冻结问题复盘.md`
   - 屏幕预览首帧冻结、录制文件首帧冻结的根因、修复与验证闭环。

2. `document/暂停恢复时间戳修复复盘.md`
   - `pause / resume` 后音视频时间戳异常的根因、修复与输出文件验证闭环。

3. `document/第一轮修改总结-Phase0-Phase1.md`
   - 第一轮重构落地的整体修改内容、原因和阶段收益。

4. `document/Phase 2 统一边队列协议落地总结.md`
   - Phase 2 主链核心落地总结，聚焦统一边队列协议、finish/close 语义与回归结果。

5. `document/第二轮收口任务包-Phase2-Phase3.md`
   - 第二轮收口工作的任务清单和后续推进方向。

6. `document/Phase 3 FilterNode 落地总结.md`
   - Phase 3 当前轮次的结构收口总结，聚焦 FilterNode 真节点化与旧控制旁路清理。

7. `document/当前项目架构与近期修改简报.md`
   - 面向接手者的项目总览，快速解释当前架构、主链实现与最近几轮修改。

### 1.2 按角色选择阅读路径

- **如果你要先理解最近修了什么**
  - `document/屏幕预览与播放首帧冻结问题复盘.md`
  - `document/暂停恢复时间戳修复复盘.md`
  - `document/第一轮修改总结-Phase0-Phase1.md`
  - `document/Phase 2 统一边队列协议落地总结.md`
  - `document/Phase 3 FilterNode 落地总结.md`
  - `document/当前项目架构与近期修改简报.md`

- **如果你要继续推进录制主链路重构**
  - `document/fftools 对照版重构蓝图.md`
  - `document/fftools 对照版可执行任务清单.md`
  - `document/第一轮落地任务包-Phase0-Phase1.md`
  - `document/Phase 2 统一边队列协议落地总结.md`
  - `document/第二轮收口任务包-Phase2-Phase3.md`

- **如果你要回归或排查 stop/start 类问题**
  - `document/录制主链路回归清单-Phase0.md`
  - `document/队列哨兵使用规范.md`
  - `document/所有权矩阵-Phase0.md`

- **如果你要理解早期 muxer / FFmpeg 对标分析**
  - `document/ANALYSIS_REPORT.md`
  - `document/MUXER_OPTIMIZATION_ANALYSIS.md`
  - `document/MUXER_IMPLEMENTATION_GUIDE.md`
  - `document/MUXER_COMPARISON_SUMMARY.md`

---

## 2. 问题复盘

这一组文档是“单问题闭环复盘”，重点回答：

- 现象是什么
- 为什么容易误判
- 最终根因是什么
- 证据链如何闭环
- 代码如何修
- 修完怎么验

### 2.1 首帧冻结类

- `document/屏幕预览与播放首帧冻结问题复盘.md`
  - 归档了“屏幕预览首帧冻结”和“录制文件播放首帧冻结”的统一根因与修复过程。

### 2.2 暂停恢复时间戳类

- `document/暂停恢复时间戳修复复盘.md`
  - 归档了 `pause / resume` 后音频时间戳回退、`non monotonically increasing dts` 等问题的定位与修复。

---

## 3. 阶段落地与任务包

这一组文档描述“某一轮准备做什么”和“某一轮实际改了什么”。

### 3.1 任务包 / 计划

- `document/第一轮落地任务包-Phase0-Phase1.md`
  - 第一轮落地任务包，聚焦 Phase 0 + Phase 1。

- `document/第二轮收口任务包-Phase2-Phase3.md`
  - 第二轮收口任务包，聚焦 Phase 2 + Phase 3 的收口问题。

### 3.2 阶段总结

- `document/第一轮修改总结-Phase0-Phase1.md`
  - 第一轮已经落地的修改内容、修改原因、阶段收益与未完全解决的问题。

- `document/Phase 2 统一边队列协议落地总结.md`
  - Phase 2 主链核心改造成果、统一边协议语义、验证结果与当前边界。

- `document/Phase 3 FilterNode 落地总结.md`
  - Phase 3 当前轮次的 FilterNode 真节点化、控制旁路清理与回归结果总结。

- `document/当前项目架构与近期修改简报.md`
  - 面向接手者的项目总览，帮助快速理解当前控制链、媒体主链与最近几轮修改。

---

## 4. 重构蓝图与对标规划

这一组文档描述“为什么要按 FFmpeg / fftools 思路重构”和“如何拆成可执行清单”。

- `document/fftools 对照版重构蓝图.md`
  - 以 `fftools` 为参照的重构蓝图。

- `document/fftools 对照版可执行任务清单.md`
  - 在蓝图基础上拆解出的执行清单。

- `document/ANALYSIS_REPORT.md`
  - 复用模块对标 FFmpeg 官方实现的综合分析报告。

- `document/MUXER_OPTIMIZATION_ANALYSIS.md`
  - 复用优化的深度技术分析。

- `document/MUXER_OPTIMIZATION_EXECUTIVE_SUMMARY.md`
  - 复用优化的执行摘要。

- `document/MUXER_COMPARISON_SUMMARY.md`
  - Bandicam 与 FFmpeg 官方复用实现的对标总结。

- `document/MUXER_IMPLEMENTATION_GUIDE.md`
  - FFMuxer / FFMuxerThread 优化实现方案。

- `document/MUXER_QUICK_REFERENCE.md`
  - 复用优化快速参考卡。

- `document/ffmpeg_mux.c`
  - 参考用的 FFmpeg mux 相关源码材料。

---

## 5. 主链路规范与回归资料

这一组文档用于支撑 stop/start、会话边界、队列哨兵和阶段回归。

- `document/录制主链路回归清单-Phase0.md`
  - 录制主链路回归项清单。

- `document/所有权矩阵-Phase0.md`
  - 线程、队列、会话、上下文等对象的所有权矩阵。

- `document/队列哨兵使用规范.md`
  - 队列哨兵的投递、消费、清理规则。

---

## 6. 音频与可视化专题

### 6.1 FFplay / 音频机制分析

- `document/ffplay音频音量控制分析.md`
  - FFplay 音频音量调节与显示机制分析。

### 6.2 音频可视化专题

- `document/AUDIO_VISUALIZER_DOC_INDEX.md`
  - 音频可视化专题入口索引。

- `document/AUDIO_VISUALIZER_ARCHITECTURE.md`
  - 音频可视化系统设计文档。

- `document/AUDIO_VISUALIZER_IMPLEMENTATION.md`
  - `FFAudioSampler` 集成代码示例。

- `document/AUDIO_VISUALIZER_INTEGRATION_GUIDE.md`
  - 音频可视化完整实现指南。

- `document/AUDIO_VISUALIZER_QUICK_REFERENCE.md`
  - 音频可视化快速参考卡。

- `document/AUDIO_VISUALIZER_FINAL_SUMMARY.md`
  - 音频可视化实现最终总结。

- `document/DELIVERY_CHECKLIST.md`
  - 音频可视化交付清单。

- `document/TASK_COMPLETION_SUMMARY.md`
  - 音频可视化任务完成总结。

---

## 7. 交付与总览资料

- `document/PROJECT_COMPLETION_REPORT.md`
  - 早期复用模块优化分析完成报告。

- `document/README.md`
  - 文档目录附带的项目说明入口。

---

## 8. 建议维护规则

后续新增文档时，建议按下面规则归档：

1. **单问题闭环**  
   - 放到“问题复盘”分区  
   - 命名优先使用：`<问题名>复盘.md`

2. **阶段计划 / 阶段总结**  
   - 放到“阶段落地与任务包”分区  
   - 命名优先使用：`<轮次/阶段><任务包/总结>.md`

3. **架构方案 / 对标分析 / 快速参考**  
   - 放到“重构蓝图与对标规划”或对应专题分区

4. **规范、矩阵、回归清单**  
   - 放到“主链路规范与回归资料”分区

---

## 9. 当前最推荐的阅读顺序

如果你是第一次接手当前这条录制链路，建议按这个顺序读：

1. `document/屏幕预览与播放首帧冻结问题复盘.md`
2. `document/暂停恢复时间戳修复复盘.md`
3. `document/第一轮修改总结-Phase0-Phase1.md`
4. `document/Phase 2 统一边队列协议落地总结.md`
5. `document/Phase 3 FilterNode 落地总结.md`
6. `document/当前项目架构与近期修改简报.md`
7. `document/录制主链路回归清单-Phase0.md`
8. `document/队列哨兵使用规范.md`
9. `document/fftools 对照版重构蓝图.md`
10. `document/fftools 对照版可执行任务清单.md`

这样可以先建立：

- 最近问题是怎么修的；
- 当前主链路的风险点在哪里；
- 下一步继续重构时应该沿哪条路线推进。

## 10. 2026-03-15 新增归档
- `document/Phase 4 RecorderSyncQueue 长录制动态场景修复复盘.md`
  - 记录 Phase 4 在长录制动态场景下的失败链、根因、stop EOF/drain 协议收口与最终验收结果。
## 11. 2026-03-16 新增归档
- `document/录制 stop 路径 drain-abort 双语义接口复盘.md`
  - 记录 `demuxer / decoder / encoder` 三层如何补齐 `graceful drain` 与 `abort` 双语义接口、为什么第一次落地会短暂卡在 demux drain，以及最终如何重新打通 stop/start 与 pause/resume 回归。
