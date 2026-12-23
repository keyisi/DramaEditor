# apps/mcp-bridge — editor-mcp

stdio 侧车进程。MCP 宿主启动它，它把 `tools/list` / `tools/call` 原样转发给正在运行的 `DramaEditor.exe`。

```
宿主 --stdio/JSON-RPC--> editor-mcp --命名管道/帧--> DramaEditor.exe
```

## 现在实现到什么程度

- ✅ UTF-8 行分隔 JSON-RPC 读写，stdout 只输出协议消息，日志走 stderr
- ✅ `server/discover` 本地应答（`2026-07-28`）
- ✅ `tools/list` / `tools/call` 转发，帧协议与 `libs/ipc` 字节兼容
- ✅ 应用不可达时返回 `APP_OFFLINE` / `MCP_DISABLED`
- ⬜ 官方 MCP Go SDK 接入（协议协商、schema 校验、双代兼容）
- ⬜ 配对凭据校验、授权范围传递、批准回传
- ⬜ `notifications/progress` 节流透传

## 构建

```bash
cd apps/mcp-bridge
go build -trimpath -o ../../out/build/win-dev/bin/editor-mcp.exe ./cmd/editor-mcp
```

根 `CMakeLists.txt` 已通过 `EDITOR_BUILD_MCP` 把它挂成自定义目标；没有 Go 的机器会跳过并给出警告，不影响主程序。

用户侧永远不需要装 Go：`editor-mcp.exe` 随应用一起打包、一起签名。

## 宿主配置（由应用生成）

```json
{
  "command": "C:\\Program Files\\DramaEditor\\editor-mcp.exe",
  "args": ["--profile", "<已配对的公开配置 ID>"]
}
```

配置里的 ID 是**公开**标识，不是凭据。凭据存 OS 密钥库，只在应用侧校验；桥进程与日志里都不出现密钥。

## 边界

桥不持有任何写入权限。它能做的只有转发——项目写入、授权与批准的权威始终是桌面进程。这也是为什么这里的每个失败路径都返回 `APP_OFFLINE` / `MCP_DISABLED`，而不是本地兜底。
