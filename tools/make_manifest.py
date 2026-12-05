#!/usr/bin/env python3
"""Write the OTA manifest the panel reads (latest-<env>.json), or an ESP Web Tools manifest (--webtools).

OTA: {"version","url","sha256","notes","board"}  - the panel checks the SHA-256 before switching.
"""
import argparse, hashlib, json, sys

ap = argparse.ArgumentParser()
ap.add_argument("--version", required=True)
ap.add_argument("--env", required=True)
ap.add_argument("--repo", required=True)
ap.add_argument("--tag", required=True)
ap.add_argument("--bin")
ap.add_argument("--webtools", action="store_true")
a = ap.parse_args()

names = {"waveshare_7in": "Waveshare ESP32-S3 7in", "sunton_7in": "Sunton ESP32-S3 7in", "sunton_4in3": "Sunton ESP32-S3 4.3in"}
if a.webtools:
    json.dump({"name": "FusedCloud Touch Panel (%s)" % names.get(a.env, a.env), "version": a.version, "new_install_prompt_erase": True,
               "builds": [{"chipFamily": "ESP32-S3", "parts": [{"path": "full-%s.bin" % a.env, "offset": 0}]}]}, sys.stdout, indent=1)
else:
    data = open(a.bin, "rb").read()
    json.dump({"version": a.version, "board": a.env,
               "url": "https://github.com/%s/releases/download/%s/firmware-%s.bin" % (a.repo, a.tag, a.env),
               "sha256": hashlib.sha256(data).hexdigest(), "size": len(data),
               "notes": "See https://github.com/%s/releases/tag/%s" % (a.repo, a.tag)}, sys.stdout, indent=1)
