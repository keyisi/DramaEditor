//go:build windows

package main

import (
	"errors"
	"io"
	"syscall"
)

// errPipeDisabled is returned when the editor is reachable but the connection
// feature is switched off; the bridge maps it to MCP_DISABLED.
var errPipeDisabled = errors.New("mcp disabled")

type pipeConn struct {
	handle syscall.Handle
}

func dialPipe(name string) (*pipeConn, error) {
	path, err := syscall.UTF16PtrFromString(`\\.\pipe\` + name)
	if err != nil {
		return nil, err
	}
	handle, err := syscall.CreateFile(
		path,
		syscall.GENERIC_READ|syscall.GENERIC_WRITE,
		0,
		nil,
		syscall.OPEN_EXISTING,
		0,
		0,
	)
	if err != nil {
		// ERROR_FILE_NOT_FOUND: the app is not running.
		return nil, err
	}
	return &pipeConn{handle: handle}, nil
}

func (c *pipeConn) Read(buffer []byte) (int, error) {
	var read uint32
	if err := syscall.ReadFile(c.handle, buffer, &read, nil); err != nil {
		return 0, err
	}
	if read == 0 {
		return 0, io.EOF
	}
	return int(read), nil
}

func (c *pipeConn) Write(buffer []byte) (int, error) {
	var written uint32
	if err := syscall.WriteFile(c.handle, buffer, &written, nil); err != nil {
		return 0, err
	}
	return int(written), nil
}

func (c *pipeConn) Close() error {
	return syscall.CloseHandle(c.handle)
}
