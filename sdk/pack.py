"""python sdk\\pack.py: zips build\\release, with a list of its files so the launcher can update from the same zip"""
import hashlib
import json
import os
import re
import zipfile

FROM, TO, INSTALLED = r"build\release", "NMRiH2 Unchained.zip", "files/installed.json"

with open(r"core\needs.h", encoding="utf-8") as f:
    version = re.search(r'kUnchained = L"([\d.]+)"', f.read())[1]
files = {}
for folder, _, names in os.walk(FROM):
    for name in names:
        full = os.path.join(folder, name)
        with open(full, "rb") as f:
            files[os.path.relpath(full, FROM).replace("\\", "/")] = f.read()
hashes = {p: hashlib.sha256(b).hexdigest() for p, b in sorted(files.items())}
files[INSTALLED] = json.dumps({"version": version, "files": hashes}, indent=1).encode()
with zipfile.ZipFile(TO, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for p, b in sorted(files.items()):
        z.writestr(zipfile.ZipInfo(p), b, zipfile.ZIP_DEFLATED)
