// SPDX-License-Identifier: GPL-3.0-or-later
package main

import (
	"io"
	"os"
	"strconv"
)

// On Windows the Discord app listens on a named pipe, opened like a file.
func dial(i int) (io.ReadWriteCloser, error) {
	return os.OpenFile(`\\.\pipe\discord-ipc-`+strconv.Itoa(i), os.O_RDWR, 0)
}
