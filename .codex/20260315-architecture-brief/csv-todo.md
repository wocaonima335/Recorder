| id | task | owner | write_scope | read_scope | depends_on | verify | status | notes | evidence |
|---|---|---|---|---|---|---|---|---|---|
| BRIEF-A | 梳理控制层与生命周期 | main | NONE | `main.cpp`, `recorder/`, `event/ffopensourceevent.*`, `event/ffclosesourceevent.*` |  | 给出控制链摘要 | todo | 关注 scheduler/session/recorder 职责边界 |  |
| BRIEF-B | 梳理媒体主链与队列协议 | main | NONE | `queue/`, `thread/`, `demuxer/`, `decoder/`, `filter/`, `encoder/`, `muxer/` |  | 给出数据链摘要 | todo | 关注 Phase 2/3 当前真实主链 |  |
| BRIEF-C | 梳理近期改造与文档入口 | main | NONE | `document/`, `DOCUMENTATION_INDEX.md` |  | 给出改造总结与阅读顺序 | todo | 关注首帧冻结、时间戳、边队列、FilterNode |  |
