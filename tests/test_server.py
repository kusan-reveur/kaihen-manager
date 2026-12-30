# SPDX-License-Identifier: GPL-2.0-only
"""Answers like GitHub's releases API, for test.sh.

  make-release OFFICIAL_ZIP VERSION OUT_FOLDER
      Copies an official kaiHEN zip, marked as one that can be reloaded into,
      with the given version.
  serve FOLDER [PORT]
      Serves the folder's kaiHEN-VERSION.zip files as the releases of any
      repository. When it has folders, those in OWNER/NAME are that
      repository's, and no other repository exists. A release was published
      when its zip was last changed, and VERSION.pre marks a prerelease.
      kaiHEN-VERSION-VARIANT.zip belongs to VERSION too, kaihen_1_0_0.zip is the
      zip of 1.0.0, and VERSION.also names one more file of its release.
      TAG.release names all files of the release TAG, one on each line, whatever
      their names are. A repository with such a file has no other releases.
      VERSION.nro is kaihen-manager.nro in the
      release VERSION, with a wrong digest beside VERSION.bad. vVERSION.sdout.zip and
      vVERSION.sdout-ounce.zip are Ultrahand's files of the release vVERSION, and
      VERSION.sphaira.zip is Sphaira's of VERSION.
      OWNER/NAME/main/catalog.json is there as raw.githubusercontent.com has it.
"""
import datetime
import hashlib
import http.server
import json
import pathlib
import re
import shutil
import sys
import zipfile

SYSTEM = "sdcard/kaihen/system.json"
API = re.compile(r"/repos/([^/]+)/([^/]+)/releases(/latest|\?per_page=\d+)")
NRO = re.compile(r"v?([0-9][0-9.]*)\.nro")
KNOWN = re.compile(r"(v?[0-9][0-9.]*)\.((?:sdout(?:-ounce)?|sphaira)\.zip)")
ZIP = re.compile(r"kaiHEN-([0-9][0-9a-z.]*)(-.*)?\.zip")
# As the zip of kaiHEN 1.0.0 is named.
OTHER_ZIP = re.compile(r"kaihen_([0-9]+(?:_[0-9]+)*)\.zip")


def make_release(official, version, out):
    out = pathlib.Path(out)
    out.mkdir(parents=True, exist_ok=True)
    target = out / f"kaiHEN-{version}.zip"
    with zipfile.ZipFile(official) as source, \
            zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as result:
        for entry in source.infolist():
            data = source.read(entry)
            if entry.filename == SYSTEM:
                system = json.loads(data)
                system = {"version": version, "hen_reload": 1, "components": system["components"]}
                data = json.dumps(system, indent=2).encode() + b"\n"
            result.writestr(entry, data)
    print(target, target.stat().st_size)


class Handler(http.server.BaseHTTPRequestHandler):
    folder = None

    def asset(self, path):
        name = path.relative_to(self.folder).as_posix()
        data = path.read_bytes()
        if path.with_suffix(".bad").exists():
            data += b"other"
        known = KNOWN.fullmatch(path.name)
        return {
            "name": known[2] if known else
                    "kaihen-manager.nro" if path.suffix == ".nro" else path.name,
            "size": path.stat().st_size,
            "digest": "sha256:" + hashlib.sha256(data).hexdigest(),
            "browser_download_url": f"http://{self.headers['Host']}/redirect/{name}",
        }

    def releases(self, owner, name):
        """The oldest first, so that the app has to sort them. None without the repository."""
        folder = self.folder
        if any(path.is_dir() for path in folder.iterdir()):
            folder = folder / owner / name
            if not folder.is_dir():
                return None
        tags = {path.stem: [folder / name for name in path.read_text().splitlines()]
                for path in folder.glob("*.release")}
        for path in [] if tags else sorted(folder.glob("*"), reverse=True):
            match = ZIP.fullmatch(path.name) or KNOWN.fullmatch(path.name)
            if match:
                tags.setdefault(match[1], []).append(path)
            elif match := OTHER_ZIP.fullmatch(path.name):
                tags.setdefault(match[1].replace("_", "."), []).append(path)
            elif path.suffix == ".nro":
                tags[path.stem] = [path]
        result = []
        for tag, paths in tags.items():
            published = datetime.datetime.fromtimestamp(
                max(path.stat().st_mtime for path in paths), datetime.timezone.utc)
            also = folder / f"{tag}.also"
            if also.exists():
                paths = paths + [folder / also.read_text().strip()]
            other = {"name": f"libkaihen-{tag}.pkg.tar.zst", "size": 5, "digest": None,
                     "browser_download_url": f"http://{self.headers['Host']}/none"}
            result.append({
                "tag_name": tag, "prerelease": (folder / f"{tag}.pre").exists(),
                "body": notes.read_text() if (notes := folder / f"{tag}.notes").exists() else None,
                "published_at": published.strftime("%Y-%m-%dT%H:%M:%SZ"),
                "assets": [other] + [self.asset(path) for path in paths]})
        return sorted(result, key=lambda release: release["published_at"])

    def answer(self, value):
        body = json.dumps(value).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        api = API.fullmatch(self.path)
        if api:
            releases = self.releases(api[1], api[2])
            if releases is not None and api[3] != "/latest":
                return self.answer(releases)
            releases = [r for r in releases or [] if not r["prerelease"]]
            return self.answer(releases[-1]) if releases else self.send_error(404)
        if self.path.startswith("/redirect/"):
            # GitHub redirects its downloads too.
            self.send_response(302)
            self.send_header("Location",
                             f"http://{self.headers['Host']}/{self.path[len('/redirect/'):]}")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return None
        path = self.folder / self.path[1:]
        if ".." in path.parts or not path.is_file() or \
                not (path.suffix in (".zip", ".nso") or NRO.fullmatch(path.name) or
                     path.name == "catalog.json" or
                     KNOWN.fullmatch(path.name)):
            return self.send_error(404)
        self.send_response(200)
        self.send_header("Content-Type", "application/zip")
        self.send_header("Content-Length", str(path.stat().st_size))
        self.end_headers()
        with path.open("rb") as file:
            shutil.copyfileobj(file, self.wfile, 0x40000)
        return None


if len(sys.argv) == 5 and sys.argv[1] == "make-release":
    make_release(*sys.argv[2:])
elif len(sys.argv) in (3, 4) and sys.argv[1] == "serve":
    Handler.folder = pathlib.Path(sys.argv[2])
    port = int(sys.argv[3]) if len(sys.argv) == 4 else 8099
    print(f"Serving {Handler.folder} on port {port}", flush=True)
    http.server.ThreadingHTTPServer(("", port), Handler).serve_forever()
else:
    sys.exit(__doc__)
