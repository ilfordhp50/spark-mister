//go:build !windows

// SPDX-License-Identifier: GPL-3.0-or-later
package main

import (
	"io"
	"net"
	"os"
	"path/filepath"
	"strconv"
)

// On Linux and macOS the Discord app listens on a Unix socket in the
// runtime or temporary folder (SPARK_DISCORD_DIR overrides it, for tests).
func dial(i int) (io.ReadWriteCloser, error) {
	name := "discord-ipc-" + strconv.Itoa(i)
	dirs := []string{os.Getenv("SPARK_DISCORD_DIR"), os.Getenv("XDG_RUNTIME_DIR"), os.Getenv("TMPDIR"), os.Getenv("TMP"),
		os.Getenv("TEMP"), "/tmp"}
	var last error
	for _, d := range dirs {
		if d == "" {
			continue
		}
		c, err := net.Dial("unix", filepath.Join(d, name))
		if err == nil {
			return c, nil
		}
		last = err
	}
	return nil, last
}
