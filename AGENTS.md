# AGENTS.md — 开发约定与验证入口

面向在本仓库工作的编码代理（也适用于人）。规格书是唯一需求来源；本文件只说明"怎么做"，不重复"做什么"。

## 1. 开工前

1. 读 `docs/adr/` 里与本任务相关的决策，再读规格书对应章节（用章节号定位，不要整篇重传）。
2. 查已有实现：`libs/domain` 很可能已经有你要写的规则。**优先补用例，而不是另起一套逻辑**。
3. 新增依赖必须先写一条 ADR：版本、许可证、用途、验收结果。当前禁止引入 Qt 之外的 UI 框架、禁止在 `libs/domain` 引入任何第三方头文件。

## 2. 改动边界

- `libs/domain`：纯 C++20，不得 include Qt / SQLite / FFmpeg / `<windows.h>`。`headless-domain` 预设会替你把关。
- `libs/app_services`：只做事务、授权、修订、作业编排，不得解析媒体、不得碰 QML。
- `apps/editor`：Qt 适配层，可以把领域值转成 QML 值；不得在此实现剪辑规则。
- 任何涉及**帧舍入、锚点迁移、外部写入**的改动，必须在提交说明里写清失败语义与重试语义。

## 3. 验证入口

```bash
cmake --preset headless-domain && cmake --build --preset headless-domain
ctest --preset headless-domain --output-on-failure
```

- 领域/服务改动：必须新增或修改 `tests/domain` 或 `tests/integration` 用例。
- 时间相关改动：`tests/domain/test_time_math.cpp` 的表驱动用例是准入门槛，覆盖 23.976 / 29.97 / 59.94 与区间边界。
- UI 改动：手动跑 `win-dev` 预设，检查键盘焦点、双缩放（100% / 150%）与非 ASCII 路径。
- 无法运行构建时：在回报中明确写"未验证"，不要描述成"已通过"。

## 4. 报告格式

提交/回报只写：改动文件、验证命令与结果、阻塞项、待决事项。不贴整段日志，不贴绝对私有路径、客户素材或凭据。

## 5. 禁止事项

- 不自行安装软件、不发布安装包、不扩大权限、不修改真实项目数据。
- 不用 `system()` / 脚本 / SQL 字符串拼接处理外部输入；工具只接受句柄与预设。
- 不为了让测试变绿而放宽领域校验（尤其是 `checkInvariants`）。
