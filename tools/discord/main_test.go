// SPDX-License-Identifier: GPL-3.0-or-later
package main

import (
	"encoding/binary"
	"encoding/json"
	"io"
	"net"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"sync"
	"testing"
	"time"
)

// A pretend Discord app: accepts the handshake, records each activity set.
type fakeDiscord struct {
	mu         sync.Mutex
	acts       []map[string]any
	hello      map[string]any
	refuseType bool // like an older Discord: no "Listening to"
}

func (f *fakeDiscord) serve(t *testing.T, l net.Listener) {
	for {
		c, err := l.Accept()
		if err != nil {
			return
		}
		go func(c net.Conn) {
			defer c.Close()
			for {
				var head [8]byte
				if _, err := io.ReadFull(c, head[:]); err != nil {
					return
				}
				op := binary.LittleEndian.Uint32(head[:4])
				body := make([]byte, binary.LittleEndian.Uint32(head[4:]))
				io.ReadFull(c, body)
				var m map[string]any
				json.Unmarshal(body, &m)
				send := func(v any) {
					b, _ := json.Marshal(v)
					out := make([]byte, 8+len(b))
					binary.LittleEndian.PutUint32(out, 1)
					binary.LittleEndian.PutUint32(out[4:], uint32(len(b)))
					copy(out[8:], b)
					c.Write(out)
				}
				switch op {
				case 0:
					f.mu.Lock()
					f.hello = m
					f.mu.Unlock()
					send(map[string]any{"cmd": "DISPATCH", "evt": "READY", "data": map[string]any{"v": 1}})
				case 1:
					args, _ := m["args"].(map[string]any)
					act, _ := args["activity"].(map[string]any)
					f.mu.Lock()
					if f.refuseType && act != nil && act["type"] != nil {
						f.mu.Unlock()
						send(map[string]any{"cmd": "SET_ACTIVITY", "evt": "ERROR", "nonce": m["nonce"],
							"data": map[string]any{"code": 4000, "message": "child \"type\" fails"}})
						continue
					}
					f.acts = append(f.acts, act)
					f.mu.Unlock()
					send(map[string]any{"cmd": "SET_ACTIVITY", "nonce": m["nonce"], "data": act})
				case 2:
					return
				}
			}
		}(c)
	}
}

func (f *fakeDiscord) last() (map[string]any, int) {
	f.mu.Lock()
	defer f.mu.Unlock()
	if len(f.acts) == 0 {
		return nil, 0
	}
	return f.acts[len(f.acts)-1], len(f.acts)
}

func TestLoop(t *testing.T) {
	dir := t.TempDir()
	l, err := net.Listen("unix", filepath.Join(dir, "discord-ipc-0"))
	if err != nil {
		t.Fatal(err)
	}
	defer l.Close()
	os.Setenv("SPARK_DISCORD_DIR", dir)
	fd := &fakeDiscord{}
	go fd.serve(t, l)

	var mu sync.Mutex
	answer := `{"ok":true,"enabled":true,"state":"browsing"}`
	spark := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Path != "/api/now-playing" {
			http.NotFound(w, r)
			return
		}
		mu.Lock()
		defer mu.Unlock()
		w.Write([]byte(answer))
	}))
	defer spark.Close()
	set := func(s string) { mu.Lock(); answer = s; mu.Unlock() }

	stop := make(chan struct{})
	done := make(chan struct{})
	go func() {
		run(Config{Mister: spark.URL, ClientID: "1234", BoxArt: true, Every: 50 * time.Millisecond}, stop)
		close(done)
	}()
	wait := func(what string, ok func(map[string]any) bool) map[string]any {
		deadline := time.Now().Add(3 * time.Second)
		for time.Now().Before(deadline) {
			if a, n := fd.last(); n > 0 && ok(a) {
				return a
			}
			time.Sleep(20 * time.Millisecond)
		}
		a, _ := fd.last()
		t.Fatalf("%s: last activity %v", what, a)
		return nil
	}

	wait("browsing", func(a map[string]any) bool { return a != nil && a["details"] == "Browsing games" })
	if fd.hello["client_id"] != "1234" {
		t.Fatalf("handshake %v", fd.hello)
	}

	set(`{"ok":true,"enabled":true,"state":"browsing","radio":{"station":"Rainwave · Video Game","song":"Green Greens","since":1765600050}}`)
	a := wait("radio", func(a map[string]any) bool { return a != nil && a["details"] == "Green Greens" })
	if a["state"] != "Rainwave · Video Game" || a["type"] != float64(2) {
		t.Errorf("radio activity %v", a)
	}
	set(`{"ok":true,"enabled":true,"state":"browsing","radio":{"station":"Groove Salad","song":"","since":1765600060}}`)
	a = wait("radio, no song", func(a map[string]any) bool { return a != nil && a["details"] == "Groove Salad" })
	if a["state"] != "Spark radio" {
		t.Errorf("radio without a song %v", a)
	}

	set(`{"ok":true,"enabled":true,"state":"playing","game":"Super Metroid","system":"Super Nintendo","system_id":"SNES",
	      "from_menu":false,"since":1765600000,"art":"https://example.com/sm.png","console":"https://example.com/SNES.png"}`)
	a = wait("playing", func(a map[string]any) bool { return a != nil && a["details"] == "Super Metroid" })
	if a["state"] != "Super Nintendo · Spark" {
		t.Errorf("state %v", a["state"])
	}
	as, _ := a["assets"].(map[string]any)
	if as["large_image"] != "https://example.com/sm.png" || as["small_image"] != "https://example.com/SNES.png" {
		t.Errorf("assets %v", as)
	}
	ts, _ := a["timestamps"].(map[string]any)
	if ts["start"] != float64(1765600000) {
		t.Errorf("timestamps %v", ts)
	}
	_, n := fd.last()
	time.Sleep(300 * time.Millisecond) // same answer: not sent again
	if _, n2 := fd.last(); n2 != n {
		t.Errorf("sent the same status again (%d -> %d)", n, n2)
	}

	set(`{"ok":true,"enabled":true,"state":"playing","game":"Super Nintendo","system":"Super Nintendo","system_id":"SNES",
	      "from_menu":true,"since":1765600100,"art":"","console":"https://example.com/SNES.png"}`)
	a = wait("from MiSTer's menu", func(a map[string]any) bool { return a != nil && a["state"] == "from MiSTer's menu" })
	if a["details"] != "Playing Super Nintendo" {
		t.Errorf("details %v", a["details"])
	}

	set(`{"ok":true,"enabled":false}`)
	wait("switched off: cleared", func(a map[string]any) bool { return a == nil })

	set(`{"ok":true,"enabled":true,"state":"playing","game":"Tetris","system":"Game Boy","since":5,"art":"","console":""}`)
	a = wait("no pictures", func(a map[string]any) bool { return a != nil && a["details"] == "Tetris" })
	as, _ = a["assets"].(map[string]any)
	if as["large_image"] != "mister" {
		t.Errorf("fallback picture %v", as)
	}

	spark.Close() // the MiSTer goes away: the status clears
	wait("MiSTer gone: cleared", func(a map[string]any) bool { return a == nil })
	close(stop)
	<-done
}

func TestConfig(t *testing.T) {
	dir := t.TempDir()
	ini := filepath.Join(dir, "x.ini")
	os.WriteFile(ini, []byte("# c\nmister = 10.0.0.60\nclient_id=999\nbox_art=off\n"), 0644)
	c, err := loadConfig([]string{"-config", ini})
	if err != nil {
		t.Fatal(err)
	}
	if c.Mister != "http://10.0.0.60" || c.ClientID != "999" || c.BoxArt {
		t.Errorf("%+v", c)
	}
	if _, err := loadConfig([]string{"-config", filepath.Join(dir, "none.ini")}); err == nil {
		t.Error("no settings: should say what's missing")
	}
	if clip("x") != "x " || len([]rune(clip(string(make([]rune, 300))))) != 128 {
		t.Error("clip")
	}
}

// A Discord that refuses "Listening to" gets the radio as "Playing".
func TestRadioWithoutType(t *testing.T) {
	dir := t.TempDir()
	l, err := net.Listen("unix", filepath.Join(dir, "discord-ipc-0"))
	if err != nil {
		t.Fatal(err)
	}
	defer l.Close()
	os.Setenv("SPARK_DISCORD_DIR", dir)
	fd := &fakeDiscord{refuseType: true}
	go fd.serve(t, l)
	spark := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Write([]byte(`{"ok":true,"enabled":true,"state":"browsing","radio":{"station":"Groove Salad","song":"A - B","since":5}}`))
	}))
	defer spark.Close()
	stop := make(chan struct{})
	done := make(chan struct{})
	go func() {
		run(Config{Mister: spark.URL, ClientID: "1234", BoxArt: true, Every: 50 * time.Millisecond}, stop)
		close(done)
	}()
	deadline := time.Now().Add(3 * time.Second)
	for time.Now().Before(deadline) {
		if a, n := fd.last(); n > 0 {
			if a["details"] != "A - B" || a["type"] != nil {
				t.Errorf("activity %v", a)
			}
			break
		}
		time.Sleep(20 * time.Millisecond)
	}
	if _, n := fd.last(); n == 0 {
		t.Fatal("nothing was set")
	}
	time.Sleep(300 * time.Millisecond) // not sent again and again
	if _, n := fd.last(); n != 1 {
		t.Errorf("sent %d times", n)
	}
	close(stop)
	<-done
}
