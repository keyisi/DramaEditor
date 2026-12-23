module github.com/keyisi/drama-editor/apps/mcp-bridge

go 1.23

// Intentionally dependency-free for the scaffold.
//
// The planned implementation uses the official MCP Go SDK
// (github.com/modelcontextprotocol/go-sdk, pinned from v1.8.0) for protocol
// negotiation, stdio framing and schema validation. That dependency is added in
// the week-5/6 MCP slice together with go.sum; keeping go.mod empty now means
// `go build ./cmd/editor-mcp` works on a clean build machine with no module
// proxy access, which is what the CI staging build needs today.
