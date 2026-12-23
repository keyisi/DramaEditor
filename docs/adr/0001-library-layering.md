# ADR 0001 · 库分层与依赖方向

- 状态：已接受（2026-11-30）
- 关联：规格 §5、§11

## 决策

依赖方向被 CMake target 强制，不允许反向：

```
domain  ←  storage_sqlite
        ←  media
        ←  ipc
        ←  app_services  ←  apps/editor
```

`libs/domain` 只依赖 C++ 标准库。它同时被 `headless-domain` 预设以 `-Werror` 编译，因此任何 `<windows.h>`、`QObject`、`sqlite3.h` 的泄漏都会立刻失败。

## 理由

1. 领域层是唯一被三个入口（UI / 导入 / MCP）共享的部分，保持无依赖才能保证它们行为一致。
2. macOS 迁移时（规格 §5）只需重写适配层，领域、数据与 IPC 帧协议原样复用。
3. 单测不需要 Qt、不需要数据库、不需要 GPU，CI 上秒级反馈。

## 后果

- 需要平台能力的逻辑（路径、句柄、密钥、GPU）只能写在 `apps/` 或 `libs/*` 的适配实现里，通过接口注入。
- 领域层不能打日志、不能读时钟、不能分配线程；这些都由 `app_services` 承担。

## 待办

- 规格 §5 要求"CMake target 强制依赖方向"：目前靠 target_link_libraries 保证；补一个 CI 脚本扫描 `#include <Q` 出现在 `libs/domain` 的情况会更快报错。
