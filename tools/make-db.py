#!/usr/bin/env python3
"""Turns a staged release (tools/package.sh's stage folder) into:
  OUT/assets/      the files to attach to the GitHub release (flat names)
  OUT/db/spark_db.json       MiSTer Downloader database (update_all reads it)
  OUT/db/spark_version.json  {"version", "notes"} for Spark's own update check

  tools/make-db.py STAGE VERSION FILES_URL OUT [--notes TEXT]
FILES_URL is where the assets will be, e.g.
  https://github.com/ilfordhp50/spark-mister/releases/download/v0.2.0
"""
import argparse
import hashlib
import json
import os
import shutil
import time

p = argparse.ArgumentParser()
p.add_argument("stage")
p.add_argument("version")
p.add_argument("files_url")
p.add_argument("out")
p.add_argument("--notes", default="")
a = p.parse_args()

assets = os.path.join(a.out, "assets")
db_dir = os.path.join(a.out, "db")
os.makedirs(assets, exist_ok=True)
os.makedirs(db_dir, exist_ok=True)

files, folders = {}, {}
for top in ("spark", "Scripts"):
    for dirpath, dirnames, filenames in os.walk(os.path.join(a.stage, top)):
        dirnames.sort()
        rel_dir = os.path.relpath(dirpath, a.stage)
        folders[rel_dir] = {}
        for name in sorted(filenames):
            path = os.path.join(dirpath, name)
            rel = os.path.join(rel_dir, name)
            flat = rel.replace("/", "--")
            shutil.copyfile(path, os.path.join(assets, flat))
            data = open(path, "rb").read()
            files[rel] = {
                "hash": hashlib.md5(data).hexdigest(),
                "size": len(data),
                "url": a.files_url.rstrip("/") + "/" + flat,
            }

db = {
    "db_id": "spark_mister",
    "timestamp": int(time.time()),
    "files": files,
    "folders": folders,
    "zips": {},
    "base_files_url": "",
    "default_options": {},
}
with open(os.path.join(db_dir, "spark_db.json"), "w") as f:
    json.dump(db, f, indent=1, sort_keys=True)
with open(os.path.join(db_dir, "spark_version.json"), "w") as f:
    json.dump({"version": a.version, "notes": a.notes}, f, indent=1)
print("%d files, version %s" % (len(files), a.version))
