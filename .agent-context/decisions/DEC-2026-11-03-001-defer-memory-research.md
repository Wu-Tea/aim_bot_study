# 暂停内存方案探索，继续以视觉方案为主

- Status: accepted
- Date: 2026-11-03
- Confirmed by: 用户明确要求记录并暂停
- Related sessions: session-log.md / sync-20261103-001
- Related files: ../handoff.md
- Supersedes: 无正式决定；结束本次内存方案研究请求
- Superseded by: 无

## Context

用户在讨论音频 fusion 提示后，要求查找 COD16/早期 Warzone 透视公开材料并解释内存读取。已在线查看公开源码和说明，未运行外挂、加载驱动或读取游戏进程。本轮没有把这些能力接入项目。

## Decision

暂停内存读取、透视及 UAV 逆向方向，继续以现有视觉方案为主。没有用户新的明确请求，不恢复相关样本搜索、实现或集成。

## Reasons

用户认为目前视觉方案已经很强大，暂时无需探索内存方案。这是范围与优先级决定，不是宣称内存方案不可行，也不是一次新的实机验收。

## Rejected alternatives

当前继续深入逆向、搭建内存读取通路或把内部人物数据接入项目。

## Evidence

用户： “mark一下吧，我感觉还是算了。目前的视觉方案就已经很强大了，暂时不用探索内存方案”。

## Consequences

只记录决定，不修改代码、配置、构建或部署。音频 fusion 提示保留为独立讨论，不把本次记录请求解释为音频实施授权。

## Review triggers

用户以后明确要求重新评估内存方案时再讨论；发现视觉局限本身不构成自动恢复授权。
