# Releases and updates

## Publishing a new version

1. Change the version in `CMakeLists.txt` (`project(spark VERSION 0.2.0 ...)`).
2. Tag that commit and push the tag. The tag's message becomes the
   "what's new" text Spark shows:

   ```
   git tag -a v0.2.0 -m "Box art from GitHub, ScreenScraper, upload page and updates"
   git push origin v0.2.0
   ```

Or, without git, on GitHub's website: **Releases → Draft a new release**,
type the new tag (`v0.2.0`) and pick **main** as the target, give it a title,
and put the "what's new" text on the first line of the description. Then
**Publish release**. Leave the files out: GitHub adds them.

Either way, GitHub Actions then builds and tests Spark, and:

- makes the GitHub release (or fills in the one made on the website) with
  the zip, the Discord helper and every file of the zip on its own;
- writes `spark_db.json` (for update_all) and `spark_version.json` (for
  Spark's own check) to the `db` branch, replacing the previous ones.

The build stops if the tag and the version in `CMakeLists.txt` don't match.

## Getting updates on the MiSTer

- **From Spark:** Settings → Updates, press A. If there's a new version,
  press A again to see what's new, then Install. Every file is checked
  (md5) before anything is replaced; if one doesn't check out, Spark keeps
  the old version. Spark then restarts itself.
- **With update_all:** Settings → Update with update_all → On. That adds
  this to `/media/fat/downloader.ini`, and update_all installs new versions
  of Spark with everything else:

  ```
  [spark_mister]
  db_url = https://raw.githubusercontent.com/ilfordhp50/spark-mister/db/spark_db.json
  ```

## Uninstalling

Settings → Uninstall Spark removes `spark/` (with its settings and box art),
`Scripts/spark.sh`, `Scripts/spark_autostart.sh`, the start-at-boot line and
the downloader.ini section. Games, saves and other scripts stay.
