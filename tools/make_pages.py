#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Make the Stride site (after X0X's make_pages.py):

  index.html                  what Stride is, and the ways in: try, install, manual, download, source
  emu/                        Stride in the browser (build/emu, from web/emu/build.sh)
  install/index.html          the web installer (web/stride_installer.html, with fm1pkg.js, fm1ota.js
                              and the package's metadata inlined; Chrome or Edge, Web MIDI)
  manual/index.html           the manual (tools/manual_html.py, from docs/MANUAL.md)
  firmware/stride-VERSION.fwsc  the package the installer writes; also the download
  source/stride-VERSION-src.tar.gz  the complete source of that package (GPL-3.0)

  tools/make_pages.py build/stride-0.1.fwsc 0.1 OUT_DIR

The package must be a release build (./build.sh --release X.Y): its identity, FM-1_9XXYYZZ with
XX = 50 + the major version, is what the installer checks the download against."""
import html
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

SRC = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SRC / "web"))
from make_site import product_of, strip_module  # noqa: E402  (Felucca's: the package format)

LANDING = """<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Stride for the FM-1</title>
<meta name="description" content="Stride is a Move-style groovebox firmware for the M-VAVE FM-1: clips and scenes, a drum rack, a poly synth, steps and capture.">
<style>
:root { --ground: #f4f5f6; --ink: #1c1f23; --muted: #5b626a; --rule: #d9dde1; --accent: #a35a08; --card: #fff; color-scheme: light; }
@media (prefers-color-scheme: dark) {
  :root { --ground: #131518; --ink: #e6e8eb; --muted: #9aa1a9; --rule: #2d3137; --accent: #f0a043; --card: #1a1d21; color-scheme: dark; }
}
body { background: var(--ground); color: var(--ink); margin: 0; padding-inline: 16px; padding-block: 48px 64px;
       font: 400 17px/1.6 "Barlow", "Helvetica Neue", Arial, sans-serif; }
main { max-width: 40rem; margin: 0 auto; }
h1 { font: 700 2.6rem/1.1 "Barlow Semi Condensed", "Barlow", sans-serif; margin: 0 0 .4rem; }
.lede { color: var(--muted); margin: 0 0 1.6rem; }
.status { border: 1px solid var(--rule); background: var(--card); border-radius: 8px; padding: 12px 16px; margin: 0 0 2rem; }
.ways { display: grid; gap: 12px; margin: 0 0 2rem; }
.ways a { display: block; text-decoration: none; color: var(--ink); background: var(--card); border: 1px solid var(--rule);
          border-radius: 10px; padding: 14px 18px; }
.ways a:hover, .ways a:focus-visible { border-color: var(--accent); }
.ways strong { font: 600 1.25rem "Barlow Semi Condensed", "Barlow", sans-serif; color: var(--accent); display: block; }
.ways span { color: var(--muted); font-size: .95rem; }
p.small { color: var(--muted); font-size: .9rem; }
a { color: var(--accent); }
</style>
</head>
<body>
<main>
<h1>Stride</h1>
<p class="lede">A groovebox for the M-VAVE FM-1 that works the way Ableton Move does: four tracks of clips and
scenes, a 16-pad drum rack, a poly synth, step sequencing, recording and Capture.</p>
<div class="status">Version __VERSION__, a first beta: tested in the simulator and the browser, not yet on an FM-1.
Install it at your own risk.</div>
<div class="ways">
  <a href="emu/"><strong>Try it in the browser</strong><span>The same code as the FM-1, with sound. Play it with a mouse, a touch screen or the keyboard.</span></a>
  <a href="install/"><strong>Install v__VERSION__</strong><span>Connect your FM-1 by USB and install from Chrome or Edge.</span></a>
  <a href="manual/"><strong>Manual</strong><span>Getting started, then every control.</span></a>
  <a href="firmware/__PKG__"><strong>Download __PKG__</strong><span>For the command-line installer: <code>python3 tools/fm1_install.py __PKG__</code></span></a>
  <a href="source/__SRCPKG__"><strong>Source</strong><span>GPL-3.0. A fork of X0X by Charles Vestal, on Felucca by Hügelton Instruments.</span></a>
</div>
<p class="small">Stride is not made by or affiliated with Ableton. Ableton and Move are trademarks of Ableton AG;
M-VAVE and FM-1 are trademarks of their owners.</p>
</main>
</body>
</html>
"""


def main(pkg, version, out):
    pkg, out = Path(pkg), Path(out)
    raw = pkg.read_bytes()
    product = product_of(raw)
    if not re.fullmatch(r"FM-1_9\d{6}", product):
        raise SystemExit(f"{pkg}: identity {product!r}: make a release build (./build.sh --release X.Y)")
    if b"FELUCCA-LOADER-1" not in raw:
        raise SystemExit(f"{pkg}: no update loader in it")
    tag = re.sub(r"[^A-Za-z0-9.-]", "-", version)
    name, srcname = f"stride-{tag}.fwsc", f"stride-{tag}-src.tar.gz"
    if out.exists():
        shutil.rmtree(out)
    for d in ("install", "manual", "firmware", "source"):
        (out / d).mkdir(parents=True)
    shutil.copy(pkg, out / "firmware" / name)
    # the source of exactly this tree (GPL-3.0: the corresponding source goes beside the binary)
    subprocess.run(["git", "-C", str(SRC), "archive", "--format=tar.gz", f"--prefix=stride-{tag}/",
                    "-o", str(out / "source" / srcname), "HEAD"], check=True)
    page = (SRC / "web" / "stride_installer.html").read_text(encoding="utf-8")
    lib = strip_module((SRC / "web" / "fm1pkg.js").read_text(encoding="utf-8")) + "\n" + \
        strip_module((SRC / "web" / "fm1ota.js").read_text(encoding="utf-8"))
    meta = json.dumps({"version": version, "product": product, "pkg": "../firmware/" + name})
    for mark in ("/*LIB*/", "/*META*/"):
        if page.count(mark) != 1:
            raise SystemExit(f"stride_installer.html must contain {mark} once")
    page = page.replace("/*LIB*/", lib).replace("/*META*/", meta).replace('href="../source/"', f'href="../source/{srcname}"')
    (out / "install" / "index.html").write_text(page, encoding="utf-8")
    subprocess.run([sys.executable, str(SRC / "tools" / "manual_html.py"), str(SRC / "docs" / "MANUAL.md"),
                    str(out / "manual" / "index.html")], check=True, capture_output=True)
    (out / "index.html").write_text(LANDING.replace("__VERSION__", html.escape(version)).replace("__PKG__", name)
                                    .replace("__SRCPKG__", srcname), encoding="utf-8")
    emu = SRC / "build" / "emu"
    if not (emu / "stride.wasm").exists():
        raise SystemExit("no build/emu/stride.wasm: run web/emu/build.sh (needs Emscripten)")
    shutil.copytree(emu, out / "emu")
    (out / ".nojekyll").write_text("")
    print(f"site: {out}: index.html, emu/, install/ ({product}), manual/, firmware/{name} ({len(raw)} B), source/{srcname}")


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*sys.argv[1:4])
