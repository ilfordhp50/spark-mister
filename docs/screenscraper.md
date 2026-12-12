# ScreenScraper box art

Spark gets box art from the libretro collection first. For games it doesn't
have (often arcade and Neo Geo), it can ask ScreenScraper
(www.screenscraper.fr), using your own free account.

## Your account

1. Make a free account at www.screenscraper.fr.
2. Start Spark once. It creates `spark/screenscraper.ini` on the SD card.
3. Put the card in a computer, open that file in a text editor and fill in:

   ```
   user=your username
   password=your password
   ```

4. Back in Spark: Settings → ScreenScraper, press A. It should show your
   username, and how many lookups you have left today.

The password stays on the SD card. Spark never writes it to its log.

## Spark's developer key

ScreenScraper also wants every program that uses it to have its own
developer key. Until Spark has one, the ScreenScraper row says
"Not available".

- **Asking for one:** on the ScreenScraper forum, in the section for
  developers ("Demande d'identifiants API" / API access), ask for a key for
  "Spark", a front end for MiSTer FPGA, with a link to this repository.
- **Once you have it:** add two repository secrets on GitHub
  (Settings → Secrets and variables → Actions): `SS_DEVID` and
  `SS_DEVPASSWORD`. Every build after that has the key built in.
- **To try a key before that:** add `devid=` and `devpassword=` lines to
  `spark/screenscraper.ini`.

## What Spark keeps on the card

- `spark/boxart/<system>/<game>.png`: the pictures, from either source.
- `spark/boxart/not-found.txt`: games the libretro collection doesn't have.
- `spark/boxart/screenscraper-not-found.txt`: games ScreenScraper didn't
  know either. Delete it to ask again.
