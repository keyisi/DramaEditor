// editor-mcp is the stdio sidecar that lets an MCP host drive DramaEditor.
//
// Process boundary (spec section 7):
//
//	host  --stdio, UTF-8 newline-delimited JSON-RPC-->  editor-mcp
//	editor-mcp  --named pipe, length-prefixed frames-->  DramaEditor.exe
//
// This process holds no authority: it cannot read or write a project by itself,
// it only forwards. The desktop app remains the single authority for project
// writes and approvals, which is why every failure mode here ends in
// APP_OFFLINE / MCP_DISABLED rather than a local fallback.
//
// stdout carries protocol messages only. All logging goes to stderr.
package main

import (
	"bufio"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"os"
)

const (
	protocolVersion = "2026-07-28"
	apiVersion      = 1
	maxMessageBytes = 1 << 20 // 1 MiB, per spec section 8

	frameRequest  = 1
	frameResponse = 2
	frameEvent    = 3
)

// errDisabled marks "the app is running but the connection feature is off", so
// that dispatch can answer MCP_DISABLED instead of APP_OFFLINE.
var errDisabled = errors.New("mcp disabled by app")

// rpcRequest is the subset of JSON-RPC we need to route a call. Everything else
// is forwarded verbatim so the app sees the exact client payload.
type rpcRequest struct {
	JSONRPC string          `json:"jsonrpc"`
	ID      json.RawMessage `json:"id,omitempty"`
	Method  string          `json:"method"`
	Params  json.RawMessage `json:"params,omitempty"`
}

type rpcError struct {
	Code    int            `json:"code"`
	Message string         `json:"message"`
	Data    map[string]any `json:"data,omitempty"`
}

type rpcResponse struct {
	JSONRPC string          `json:"jsonrpc"`
	ID      json.RawMessage `json:"id"`
	Result  any             `json:"result,omitempty"`
	Error   *rpcError       `json:"error,omitempty"`
}

func main() {
	var (
		profile = flag.String("profile", "", "paired public configuration id")
		pipe    = flag.String("pipe", "", "named pipe carrying app IPC (overrides --profile lookup)")
	)
	flag.Parse()

	if *pipe == "" {
		// The app generates the host configuration; the pipe name is derived
		// from the public configuration id until the pairing store lands.
		if *profile == "" {
			fmt.Fprintln(os.Stderr, "editor-mcp: --profile or --pipe is required")
			os.Exit(64)
		}
		*pipe = "drama-editor-" + *profile
	}

	bridge := &bridge{pipeName: *pipe}
	if err := bridge.serve(os.Stdin, os.Stdout); err != nil && !errors.Is(err, io.EOF) {
		fmt.Fprintf(os.Stderr, "editor-mcp: %v\n", err)
		os.Exit(70)
	}
}

type bridge struct {
	pipeName string
	conn     *pipeConn
}

func (b *bridge) serve(in io.Reader, out io.Writer) error {
	scanner := bufio.NewScanner(in)
	scanner.Buffer(make([]byte, 0, 64*1024), maxMessageBytes)
	writer := bufio.NewWriter(out)
	defer writer.Flush()

	for scanner.Scan() {
		line := scanner.Bytes()
		if len(line) == 0 {
			continue
		}
		var req rpcRequest
		if err := json.Unmarshal(line, &req); err != nil {
			writeMessage(writer, rpcResponse{
				JSONRPC: "2.0",
				Error:   &rpcError{Code: -32700, Message: "解析失败"},
			})
			continue
		}
		if req.JSONRPC != "2.0" {
			writeMessage(writer, rpcResponse{JSONRPC: "2.0", ID: req.ID,
				Error: &rpcError{Code: -32600, Message: "无效的 JSON-RPC 请求"}})
			continue
		}

		response := b.dispatch(req)
		if response != nil {
			writeMessage(writer, *response)
		}
	}
	return scanner.Err()
}

// dispatch answers the two protocol-level methods locally and forwards every
// tool call to the app. Notifications (no id) never produce a response.
func (b *bridge) dispatch(req rpcRequest) *rpcResponse {
	isNotification := len(req.ID) == 0

	switch req.Method {
	case "server/discover":
		return &rpcResponse{JSONRPC: "2.0", ID: req.ID, Result: map[string]any{
			"protocolVersion": protocolVersion,
			"serverInfo": map[string]any{
				"name":    "drama-editor",
				"version": "0.1.0",
			},
			"capabilities": map[string]any{
				"tools": map[string]any{"listChanged": false},
			},
		}}
	case "notifications/initialized":
		return nil
	case "tools/list", "tools/call":
		result, err := b.forward(req)
		if err != nil {
			if isNotification {
				return nil
			}
			code := "APP_OFFLINE"
			message := "编辑器未启动或未开启连接功能"
			if errors.Is(err, errDisabled) {
				code = "MCP_DISABLED"
				message = "连接功能在编辑器中已关闭"
			}
			return &rpcResponse{JSONRPC: "2.0", ID: req.ID, Error: &rpcError{
				Code:    -32000,
				Message: message,
				Data:    map[string]any{"code": code, "retryable": true},
			}}
		}
		return &rpcResponse{JSONRPC: "2.0", ID: req.ID, Result: result}
	default:
		if isNotification {
			return nil
		}
		return &rpcResponse{JSONRPC: "2.0", ID: req.ID, Error: &rpcError{
			Code: -32601, Message: "未知方法"}}
	}
}

// forward sends one request frame to the app and waits for the matching
// response frame. The app is the authority for authorization, approvals and the
// revision/transaction checks.
func (b *bridge) forward(req rpcRequest) (json.RawMessage, error) {
	if b.conn == nil {
		conn, err := dialPipe(b.pipeName)
		if err != nil {
			if errors.Is(err, errPipeDisabled) {
				return nil, errDisabled
			}
			return nil, err
		}
		b.conn = conn
	}

	payload, err := json.Marshal(req)
	if err != nil {
		return nil, err
	}
	if err := b.conn.WriteFrame(frameRequest, payload); err != nil {
		b.conn.Close()
		b.conn = nil
		return nil, err
	}
	frameType, body, err := b.conn.ReadFrame()
	if err != nil {
		b.conn.Close()
		b.conn = nil
		return nil, err
	}
	if frameType != frameResponse {
		return nil, fmt.Errorf("unexpected frame type %d", frameType)
	}
	return body, nil
}

func writeMessage(w *bufio.Writer, response rpcResponse) {
	encoded, err := json.Marshal(response)
	if err != nil {
		fmt.Fprintf(os.Stderr, "editor-mcp: marshal response: %v\n", err)
		return
	}
	w.Write(encoded)
	w.WriteByte('\n')
	w.Flush()
}
