//go:build !windows

package main

import "errors"

var errPipeDisabled = errors.New("mcp disabled")

// The app IPC is a Windows named pipe for P0. The macOS port replaces this file
// with a unix socket implementation and its own credential check (spec section
// 5: "macOS 迁移复用领域、数据与 IPC 帧协议，独立落实 socket 凭据").
type pipeConn struct{}

func dialPipe(string) (*pipeConn, error) {
	return nil, errors.New("app IPC is only implemented on Windows for P0")
}

func (c *pipeConn) Read([]byte) (int, error)  { return 0, errors.New("unsupported") }
func (c *pipeConn) Write([]byte) (int, error) { return 0, errors.New("unsupported") }
func (c *pipeConn) Close() error              { return nil }
