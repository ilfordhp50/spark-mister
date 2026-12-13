// Spark Discord: shows the game you're playing on your MiSTer as your
// Discord status ("Playing MiSTer FPGA - Super Metroid").
//
// Discord only lets the Discord app on the same computer set a status, and
// the MiSTer can't run Discord, so this small program runs on your PC. Every
// few seconds it asks Spark (Settings > Network > Discord status must be on)
// what's playing, and passes it to the Discord app on this PC.
//
// Settings, in spark-discord.ini next to this program (or as -flags):
//
//	mister=10.0.0.60          the MiSTer's address (Settings > Upload page shows it)
//	client_id=123456789012    your Discord application's ID (its name is what shows after "Playing")
//	box_art=on                show the game's cover (from the public libretro collection)
//
// SPDX-License-Identifier: GPL-3.0-or-later
package main

import (
	"bufio"
	"encoding/json"
	"flag"
	"fmt"
	"log"
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"time"
)

// What Spark's /api/now-playing says.
type NowPlaying struct {
	OK       bool   `json:"ok"`
	Enabled  bool   `json:"enabled"`
	State    string `json:"state"` // "playing" or "browsing"
	Game     string `json:"game"`
	System   string `json:"system"`
	SystemID string `json:"system_id"`
	FromMenu bool   `json:"from_menu"`
	Since    int64  `json:"since"`
	Art      string `json:"art"`
	Console  string `json:"console"`
	Radio    *Radio `json:"radio"` // Spark's radio, while browsing
}

type Radio struct {
	Station string `json:"station"`
	Song    string `json:"song"`
	Since   int64  `json:"since"`
}

type Config struct {
	Mister   string
	ClientID string
	BoxArt   bool
	Every    time.Duration
}

func loadConfig(args []string) (Config, error) {
	c := Config{BoxArt: true, Every: 5 * time.Second}
	// The ini next to the program, then flags on top.
	exe, _ := os.Executable()
	ini := filepath.Join(filepath.Dir(exe), "spark-discord.ini")
	fs := flag.NewFlagSet("spark-discord", flag.ContinueOnError)
	iniPath := fs.String("config", ini, "settings file")
	mister := fs.String("mister", "", "the MiSTer's address, e.g. 10.0.0.60")
	client := fs.String("client_id", "", "your Discord application's ID")
	art := fs.String("box_art", "", "on or off")
	every := fs.Duration("every", 0, "how often to ask the MiSTer")
	if err := fs.Parse(args); err != nil {
		return c, err
	}
	if f, err := os.Open(*iniPath); err == nil {
		sc := bufio.NewScanner(f)
		for sc.Scan() {
			line := strings.TrimSpace(sc.Text())
			if line == "" || strings.HasPrefix(line, "#") || strings.HasPrefix(line, ";") {
				continue
			}
			k, v, ok := strings.Cut(line, "=")
			if !ok {
				continue
			}
			k, v = strings.TrimSpace(k), strings.TrimSpace(v)
			switch k {
			case "mister":
				c.Mister = v
			case "client_id":
				c.ClientID = v
			case "box_art":
				c.BoxArt = v != "off"
			}
		}
		f.Close()
	}
	if *mister != "" {
		c.Mister = *mister
	}
	if *client != "" {
		c.ClientID = *client
	}
	if *art != "" {
		c.BoxArt = *art != "off"
	}
	if *every > 0 {
		c.Every = *every
	}
	if _, err := os.Stat(*iniPath); err != nil && (c.Mister == "" || c.ClientID == "") {
		return c, fmt.Errorf("can't find %s. If you opened spark-discord.exe from inside the zip, extract the zip first (right-click, Extract All) and run it from the extracted folder", *iniPath)
	}
	if c.Mister == "" || c.ClientID == "" {
		return c, fmt.Errorf("set mister= and client_id= in %s (or -mister and -client_id)", *iniPath)
	}
	if !strings.Contains(c.Mister, "://") {
		c.Mister = "http://" + c.Mister
	}
	c.Mister = strings.TrimRight(c.Mister, "/")
	return c, nil
}

// The Discord activity for what Spark says (nil: clear the status).
func activityFor(n *NowPlaying, boxArt bool) map[string]any {
	if n == nil || !n.Enabled || n.State != "playing" {
		if n != nil && n.Enabled && n.State == "browsing" && n.Radio != nil && n.Radio.Station != "" {
			// "Listening to" rather than "Playing" (Discord's type 2), if this Discord allows it.
			a := map[string]any{
				"type":   2,
				"assets": map[string]any{"large_image": "mister", "large_text": "Spark radio"},
			}
			if n.Radio.Song != "" {
				a["details"] = clip(n.Radio.Song)
				a["state"] = clip(n.Radio.Station)
			} else {
				a["details"] = clip(n.Radio.Station)
				a["state"] = "Spark radio"
			}
			if n.Radio.Since > 0 {
				a["timestamps"] = map[string]any{"start": n.Radio.Since}
			}
			return a
		}
		if n != nil && n.Enabled && n.State == "browsing" {
			return map[string]any{
				"details": "Browsing games",
				"state":   "in Spark",
				"assets":  map[string]any{"large_image": "mister", "large_text": "MiSTer FPGA"},
			}
		}
		return nil
	}
	details := n.Game
	state := n.System
	if n.FromMenu {
		// Spark only knows the system, not the game.
		details = "Playing " + n.Game
		state = "from MiSTer's menu"
	} else if state != "" {
		state += " · Spark"
	} else {
		state = "Spark"
	}
	assets := map[string]any{}
	large := n.Console
	if boxArt && n.Art != "" {
		large = n.Art
	}
	if large != "" {
		assets["large_image"] = large
		assets["large_text"] = n.Game
		if n.System != "" && large != n.Console && n.Console != "" {
			assets["small_image"] = n.Console
			assets["small_text"] = n.System
		}
	} else {
		assets["large_image"] = "mister" // a picture named "mister" in your Discord application, if you added one
		assets["large_text"] = "MiSTer FPGA"
	}
	a := map[string]any{
		"details": clip(details),
		"state":   clip(state),
		"assets":  assets,
	}
	if n.Since > 0 {
		a["timestamps"] = map[string]any{"start": n.Since}
	}
	return a
}

// Discord takes 2-128 characters.
func clip(s string) string {
	r := []rune(s)
	if len(r) > 128 {
		r = append(r[:127], '…')
	}
	for len(r) < 2 {
		r = append(r, ' ')
	}
	return string(r)
}

func ask(client *http.Client, base string) (*NowPlaying, error) {
	resp, err := client.Get(base + "/api/now-playing")
	if err != nil {
		return nil, err
	}
	defer resp.Body.Close()
	if resp.StatusCode != 200 {
		return nil, fmt.Errorf("Spark answered %s (is it a Spark with the Discord status setting?)", resp.Status)
	}
	var n NowPlaying
	if err := json.NewDecoder(resp.Body).Decode(&n); err != nil {
		return nil, err
	}
	return &n, nil
}

func main() {
	log.SetFlags(log.Ltime)
	cfg, err := loadConfig(os.Args[1:])
	if err != nil {
		log.Println(err)
		pause()
		os.Exit(1)
	}
	log.Printf("Spark Discord: asking %s every %s", cfg.Mister, cfg.Every)
	run(cfg, nil)
}

// run loops until stop is closed (never, outside tests).
func run(cfg Config, stop <-chan struct{}) {
	client := &http.Client{Timeout: 4 * time.Second}
	var d *Discord
	lastKey := "-"
	lastMsg := ""
	noType := false         // this Discord refused "Listening to": send it as "Playing"
	say := func(m string) { // log only changes
		if m != lastMsg {
			log.Println(m)
			lastMsg = m
		}
	}
	for {
		n, err := ask(client, cfg.Mister)
		var act map[string]any
		switch {
		case err != nil:
			say("Can't reach Spark on the MiSTer: " + err.Error())
		case !n.Enabled:
			say("Spark's Discord status is off (Settings > Network > Discord status).")
		default:
			act = activityFor(n, cfg.BoxArt)
			if n.State == "playing" {
				say("Playing: " + n.Game + " (" + n.System + ")")
			} else if n.Radio != nil && n.Radio.Station != "" {
				say("Listening: " + n.Radio.Station)
			} else {
				say("Browsing in Spark.")
			}
		}
		if noType && act != nil {
			delete(act, "type")
		}
		key, _ := json.Marshal(act)
		if d == nil {
			if c, err := Connect(cfg.ClientID); err == nil {
				d = c
				lastKey = "-"
				say("Connected to Discord.")
			} else {
				say("Waiting for Discord (is it open on this PC?): " + err.Error())
			}
		}
		if d != nil && string(key) != lastKey {
			err := d.SetActivity(act)
			if err != nil && act != nil && act["type"] != nil && strings.Contains(err.Error(), "refused") {
				noType = true
				delete(act, "type")
				k, _ := json.Marshal(act)
				key = k
				err = d.SetActivity(act)
			}
			if err != nil {
				say("Lost Discord: " + err.Error())
				d.Close()
				d = nil
			} else {
				lastKey = string(key)
			}
		}
		select {
		case <-stop:
			if d != nil {
				d.Close()
			}
			return
		case <-time.After(cfg.Every):
		}
	}
}

func pause() {
	fmt.Println("Press Enter to close.")
	bufio.NewReader(os.Stdin).ReadString('\n')
}
