package main

import (
	"encoding/binary"
	"errors"
	"io"
)

// Frame codec, byte-compatible with libs/ipc (little endian):
//
//	[0..3] uint32 type  1=request 2=response 3=event
//	[4..7] uint32 length
//	[8..]  UTF-8 JSON payload
//
// Keep this in sync with libs/ipc/include/drama/ipc/Frame.h; the integration
// test round-trips a frame produced by each side.

var errFrameTooLarge = errors.New("frame exceeds 1 MiB limit")

func (c *pipeConn) WriteFrame(frameType uint32, payload []byte) error {
	if len(payload) > maxMessageBytes {
		return errFrameTooLarge
	}
	header := make([]byte, 8)
	binary.LittleEndian.PutUint32(header[0:4], frameType)
	binary.LittleEndian.PutUint32(header[4:8], uint32(len(payload)))
	if _, err := c.Write(header); err != nil {
		return err
	}
	if len(payload) == 0 {
		return nil
	}
	_, err := c.Write(payload)
	return err
}

func (c *pipeConn) ReadFrame() (uint32, []byte, error) {
	header := make([]byte, 8)
	if _, err := io.ReadFull(c, header); err != nil {
		return 0, nil, err
	}
	frameType := binary.LittleEndian.Uint32(header[0:4])
	length := binary.LittleEndian.Uint32(header[4:8])
	if length > maxMessageBytes {
		return 0, nil, errFrameTooLarge
	}
	payload := make([]byte, length)
	if length > 0 {
		if _, err := io.ReadFull(c, payload); err != nil {
			return 0, nil, err
		}
	}
	return frameType, payload, nil
}
