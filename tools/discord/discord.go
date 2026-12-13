// SPDX-License-Identifier: GPL-3.0-or-later
package main

import (
	"encoding/binary"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"os"
	"strconv"
	"time"
)

// Discord's local "RPC" connection: frames of [op uint32][length uint32][JSON],
// little-endian, over a named pipe (Windows) or a Unix socket.
const (
	opHandshake = 0
	opFrame     = 1
	opClose     = 2
	opPing      = 3
	opPong      = 4
)

type Discord struct {
	conn  io.ReadWriteCloser
	nonce int
}

// Connect opens discord-ipc-0..9 and says hello with the application's ID.
func Connect(clientID string) (*Discord, error) {
	var last error = errors.New("no Discord found")
	for i := 0; i < 10; i++ {
		c, err := dial(i)
		if err != nil {
			last = err
			continue
		}
		d := &Discord{conn: c}
		if err := d.handshake(clientID); err != nil {
			c.Close()
			last = err
			continue
		}
		return d, nil
	}
	return nil, last
}

func (d *Discord) write(op uint32, v any) error {
	body, err := json.Marshal(v)
	if err != nil {
		return err
	}
	buf := make([]byte, 8+len(body))
	binary.LittleEndian.PutUint32(buf[0:], op)
	binary.LittleEndian.PutUint32(buf[4:], uint32(len(body)))
	copy(buf[8:], body)
	_, err = d.conn.Write(buf)
	return err
}

func (d *Discord) read() (uint32, map[string]any, error) {
	var head [8]byte
	if _, err := io.ReadFull(d.conn, head[:]); err != nil {
		return 0, nil, err
	}
	op := binary.LittleEndian.Uint32(head[0:])
	n := binary.LittleEndian.Uint32(head[4:])
	if n > 1<<20 {
		return 0, nil, errors.New("frame too big")
	}
	body := make([]byte, n)
	if _, err := io.ReadFull(d.conn, body); err != nil {
		return 0, nil, err
	}
	var m map[string]any
	_ = json.Unmarshal(body, &m)
	return op, m, nil
}

// The answer to our last frame, answering pings on the way.
func (d *Discord) reply() (map[string]any, error) {
	for {
		op, m, err := d.read()
		if err != nil {
			return nil, err
		}
		switch op {
		case opPing:
			if err := d.write(opPong, m); err != nil {
				return nil, err
			}
		case opClose:
			msg, _ := m["message"].(string)
			return nil, fmt.Errorf("Discord closed the connection: %s", msg)
		case opFrame:
			return m, nil
		}
	}
}

func (d *Discord) handshake(clientID string) error {
	if err := d.write(opHandshake, map[string]any{"v": 1, "client_id": clientID}); err != nil {
		return err
	}
	m, err := d.reply()
	if err != nil {
		return err
	}
	if evt, _ := m["evt"].(string); evt != "READY" {
		return fmt.Errorf("Discord didn't accept the application ID (%v)", m["evt"])
	}
	return nil
}

// SetActivity shows act as the status (nil clears it).
func (d *Discord) SetActivity(act map[string]any) error {
	d.nonce++
	args := map[string]any{"pid": os.Getpid()}
	if act != nil {
		args["activity"] = act
	} else {
		args["activity"] = nil
	}
	err := d.write(opFrame, map[string]any{
		"cmd":   "SET_ACTIVITY",
		"args":  args,
		"nonce": strconv.Itoa(d.nonce) + "-" + strconv.FormatInt(time.Now().UnixNano(), 36),
	})
	if err != nil {
		return err
	}
	m, err := d.reply()
	if err != nil {
		return err
	}
	if evt, _ := m["evt"].(string); evt == "ERROR" {
		data, _ := m["data"].(map[string]any)
		return fmt.Errorf("Discord refused the status: %v", data["message"])
	}
	return nil
}

func (d *Discord) Close() {
	_ = d.write(opClose, map[string]any{})
	d.conn.Close()
}
