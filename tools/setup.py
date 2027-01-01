"""Fetch and verify build dependencies. Re-running does nothing when all is in place."""
import concurrent.futures as cf, hashlib, json, os, pathlib, re, shutil, subprocess, sys, tempfile, threading, time
import urllib.parse, urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent
TP, TOOLS = ROOT / "third_party", ROOT / ".tools"
DL = TOOLS / "downloads"
QT_BASE = pathlib.Path(os.environ.get("WB_QT_ROOT", "C:/Qt"))
QT = QT_BASE / "6.12.1" / "msvc2022_64"
TAR = r"C:\Windows\System32\tar.exe"
UN7Z_LOCK = threading.Lock()
QT_URL = "https://download.qt.io/online/qtsdkrepository/windows_x86/desktop/qt6_6121/qt6_6121_msvc2022_64/"
QT_VER = "6.12.1-0-202611180427"
QT_SUFFIX = "-Windows-Windows_11_24H2-MSVC2022-Windows-Windows_11_24H2-X86_64.7z"
QT_PKGS = {"qtbase": "qt.qt6.6121.win64_msvc2022_64", "qtdeclarative": "qt.qt6.6121.win64_msvc2022_64",
           "qtsvg": "qt.qt6.6121.win64_msvc2022_64", "qttools": "qt.qt6.6121.win64_msvc2022_64",
           "qtshadertools": "qt.qt6.6121.addons.qtshadertools.win64_msvc2022_64",
           "qtimageformats": "qt.qt6.6121.addons.qtimageformats.win64_msvc2022_64"}
PDFIUM = ("https://github.com/bblanchon/pdfium-binaries/releases/download/chromium%2F8230/pdfium-win-x64.tgz",
          "87e9e231c61305fb571cd18e2fa19f9d95a2f3604bd2214a82153da9bfaebdfa")
INNO = ("https://github.com/jrsoftware/issrc/releases/download/is-7_1_1/innosetup-7.1.1-x64.exe",
        "8a5a6711c3766a6e5fb74f280ba0e3551e719ce94538d901fdbd1f8f9920b3f0")
CLIPPER = "21ebba05db8894f0c7217ad35ea518080f324946"   # 2.0.1
EARCUT = "90269656e5fddf8facd511d8bd6e77cbf2e492e7"    # 3.2.5
EMOJI = "1ffb34c752ecf5d402f04cfb4b392c77f57c54bc"


def log(*a): print(*a, flush=True)

def fetch(url, tries=4):
    headers = {"User-Agent": "setup"}
    token = os.environ.get("GITHUB_TOKEN")
    if token and urllib.parse.urlparse(url).hostname == "api.github.com":
        headers["Authorization"] = f"Bearer {token}"
        headers["Accept"] = "application/vnd.github+json"
    for n in range(tries):
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers=headers), timeout=60) as r:
                return r.read()
        except Exception:
            if n == tries - 1: raise
            time.sleep(1 + 2 * n)

def digest(path, algo):
    h = hashlib.new(algo)
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""): h.update(b)
    return h.hexdigest()

def download(url, path, algo, want):
    if path.exists() and digest(path, algo) == want: return path
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(path.suffix + ".part")
    subprocess.run([r"C:\Windows\System32\curl.exe", "-sSfL", "--retry", "4", "-o", str(tmp), url], check=True)
    got = digest(tmp, algo)
    if got != want:
        tmp.unlink(); raise SystemExit(f"checksum mismatch for {url}: {got}")
    tmp.replace(path); return path

def untar(archive, dest, strip=0):
    dest.mkdir(parents=True, exist_ok=True)
    cmd = [TAR, "-xf", str(archive), "-C", str(dest)] + ([f"--strip-components={strip}"] if strip else [])
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError(f"tar failed on {archive.name}: {r.stderr[-400:]}")

def _find_7z():
    found = shutil.which("7z")
    if found: return found
    std = pathlib.Path(r"C:\Program Files\7-Zip\7z.exe")
    return str(std) if std.exists() else None

def un7z(archive, dest):
    dest.mkdir(parents=True, exist_ok=True)
    with UN7Z_LOCK:
        sevenzip = _find_7z()
        if sevenzip:
            r = subprocess.run([sevenzip, "x", "-y", "-aoa", f"-o{dest}", str(archive)], capture_output=True, text=True)
            if r.returncode == 0:
                return "7z"
            log("  7z failed, falling back:", r.stderr[-400:] or r.stdout[-400:])
        try: untar(archive, dest); return "tar"
        except RuntimeError as e:
            log("  tar could not read it, using py7zr:", e)
        env = TOOLS / "py7zr-env"
        py = env / "Scripts" / "python.exe"
        ready = env / ".wb-py7zr-ready"
        if not py.exists():
            subprocess.run([sys.executable, "-m", "venv", str(env)], check=True)
        if not ready.exists():
            subprocess.run([str(py), "-m", "pip", "install", "-q", "py7zr"], check=True)
            ready.write_text("ok", encoding="utf-8")
        subprocess.run([str(py), "-I", "-c", "import sys,py7zr;py7zr.SevenZipFile(sys.argv[1]).extractall(sys.argv[2])",
                        str(archive), str(dest)], check=True)
        return "py7zr"

def stamp(d, text): (d / ".wb-stamp").write_text(text, encoding="utf-8")
def stamped(d, text):
    f = d / ".wb-stamp"
    return f.exists() and f.read_text(encoding="utf-8") == text

def qt_part(name):
    marker = QT / f".wb-{name}"
    if marker.exists() and marker.read_text() == QT_VER: return f"{name}: present"
    url = f"{QT_URL}{QT_PKGS[name]}/{QT_VER}{name}{QT_SUFFIX}"
    sha = fetch(url + ".sha1").decode().split()[0]
    arc = download(url, DL / f"{name}.7z", "sha1", sha)
    how = un7z(arc, QT)   # these archives start at bin/, lib/ and so on
    marker.write_text(QT_VER); arc.unlink()
    return f"{name}: installed with {how}"

def qt_conf():
    f = QT / "bin" / "qt.conf"
    if not f.exists(): f.write_text("[Paths]\nPrefix=..\n")
    return "qt.conf: ok"

def pdfium():
    d = TP / "pdfium"
    if stamped(d, PDFIUM[1]): return "pdfium: present"
    arc = download(PDFIUM[0], DL / "pdfium.tgz", "sha256", PDFIUM[1])
    if d.exists(): shutil.rmtree(d)
    untar(arc, d); stamp(d, PDFIUM[1]); arc.unlink(); return "pdfium: installed"

def github(name, repo, commit, probe):
    d = TP / name
    if stamped(d, commit): return f"{name}: present"
    arc = DL / f"{name}.tar.gz"; arc.parent.mkdir(parents=True, exist_ok=True)
    arc.write_bytes(fetch(f"https://codeload.github.com/{repo}/tar.gz/{commit}"))
    if d.exists(): shutil.rmtree(d)
    untar(arc, d, 1)
    if not (d / probe).exists(): raise SystemExit(f"{name}: {probe} not found")
    stamp(d, commit); arc.unlink(); return f"{name}: installed"

def emoji():
    d = TP / "emoji"
    if stamped(d, EMOJI): return "emoji: present"
    tree = json.loads(fetch(f"https://api.github.com/repos/microsoft/fluentui-emoji/git/trees/{EMOJI}?recursive=1"))
    if tree.get("truncated"): raise SystemExit("emoji: file list is incomplete")
    files = {}
    for e in tree["tree"]:
        p = e["path"]
        m = re.fullmatch(r"assets/([^/]+)/(?:Default/)?Flat/[^/]+\.svg", p)
        if m: files[p] = d / m[1] / "flat.svg"
        m = re.fullmatch(r"assets/([^/]+)/metadata\.json", p)
        if m: files[p] = d / m[1] / "metadata.json"
    sha = {e["path"]: e["sha"] for e in tree["tree"]}
    files["LICENSE"] = d / "LICENSE"
    def one(item):
        p, out = item
        def ok(b): return hashlib.sha1(b"blob %d\0" % len(b) + b).hexdigest() == sha[p]
        if out.exists() and ok(out.read_bytes()): return
        b = fetch(f"https://raw.githubusercontent.com/microsoft/fluentui-emoji/{EMOJI}/" + urllib.parse.quote(p))
        if not ok(b): raise SystemExit("emoji: checksum mismatch " + p)
        out.parent.mkdir(parents=True, exist_ok=True); out.write_bytes(b)
    with cf.ThreadPoolExecutor(32) as ex: list(ex.map(one, files.items()))
    stamp(d, EMOJI)
    return f"emoji: {sum(1 for v in files.values() if v.name == 'flat.svg')} pictures"

def inno():
    d = TOOLS / "inno"
    if stamped(d, INNO[1]) and (d / "ISCC.exe").exists(): return "inno: present"
    exe = download(INNO[0], DL / "innosetup.exe", "sha256", INNO[1])
    r = subprocess.run([str(exe), "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/CURRENTUSER", "/PORTABLE=1",
                        f"/DIR={d}"], timeout=180)
    if not (d / "ISCC.exe").exists(): return f"inno: NOT INSTALLED (code {r.returncode})"
    stamp(d, INNO[1]); exe.unlink(); return "inno: installed"

def main():
    t = time.time(); DL.mkdir(parents=True, exist_ok=True)
    jobs = [lambda n=n: qt_part(n) for n in QT_PKGS] + [pdfium, emoji, inno,
        lambda: github("clipper2", "AngusJohnson/Clipper2", CLIPPER, "CPP/Clipper2Lib/include/clipper2/clipper.h"),
        lambda: github("earcut", "mapbox/earcut.hpp", EARCUT, "include/mapbox/earcut.hpp")]
    bad = 0
    with cf.ThreadPoolExecutor(len(jobs)) as ex:
        for f in cf.as_completed([ex.submit(j) for j in jobs]):
            try: log(f.result())
            except BaseException as e: bad += 1; log("FAILED:", e)
    if not bad: log(qt_conf())
    log(f"done in {time.time() - t:.0f} s, {bad} problems"); return 1 if bad else 0

if __name__ == "__main__": sys.exit(main())
