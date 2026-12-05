"""Take a complete, hash-checked working-tree snapshot for an isolated diagnostic."""
import datetime, hashlib, json, pathlib, shutil, subprocess

ROOT = pathlib.Path(r"C:\Games\GTA6.Xbox.v1.0.2.1")
LIVE = ROOT / "Project-Asteria" / "Vice-Tay"
OLD = ROOT / "Project-Asteria" / "NativePC" / "uncapped-pacing-20261128-111553"
WORK = ROOT / "Project-Asteria" / "NativePC" / "gpu-work-20261128-115141"
GIT = r"C:\Program Files\Git\cmd\git.exe"

def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()

def save(name, value):
    (WORK / name).write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")

def git(*args):
    return subprocess.check_output([GIT, "-C", str(LIVE), *args])

WORK.mkdir(exist_ok=False)
status = {"started_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
          "live": str(LIVE), "work": str(WORK), "ok": False}
save("prepare-status.json", status)
try:
    paths = sorted(set(p for p in git("ls-files", "-z", "--cached", "--others", "--exclude-standard", "--", ".").decode().split("\0") if p))
    manifest = {}
    for rel in paths:
        source = LIVE / rel
        if not source.is_file():
            continue
        if source.is_symlink() or ".." in pathlib.PurePosixPath(rel).parts:
            raise RuntimeError("Unexpected source path: " + rel)
        target = WORK / "source" / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        before = sha(source)
        shutil.copy2(source, target)
        if sha(target) != before or sha(source) != before:
            raise RuntimeError("Source changed during snapshot: " + rel)
        manifest[rel] = before
    for rel, before in manifest.items():
        if sha(LIVE / rel) != before:
            raise RuntimeError("Source changed while snapshot was taken: " + rel)
    save("source-manifest.json", manifest)
    (WORK / "git-status-before.txt").write_bytes(git("status", "--short"))
    (WORK / "git-head.txt").write_bytes(git("rev-parse", "HEAD"))
    save("installed-before.json", {str(p): sha(p) for p in [ROOT / "ViceTay.exe", ROOT / "GTA6_PC.exe", ROOT / "Project-Asteria" / "out" / "ViceTay.exe"]})
    for name in ["build-tests.py", "build-test.cmd", "capture-candidate.py"]:
        shutil.copy2(OLD / name, WORK / name)
    runner = WORK / "build-tests.py"
    text = runner.read_text(encoding="utf-8")
    text = text.replace('"test-loading-pacing"', '"test-gpu-work"')
    text = text.replace('"victory-hle",*common,"--lib","loading_pace::tests"', '"victory-gpu",*common,"--lib","host::work_times::tests"')
    text = text.replace('"test-frame-pacing"', '"test-card-order"')
    text = text.replace('"frame::tests"', '"host::card_steps::tests"')
    runner.write_text(text, encoding="utf-8")
    (WORK / "target").mkdir()
    result = subprocess.run([r"C:\Windows\System32\robocopy.exe", str(OLD / "target" / "diag"), str(WORK / "target" / "diag"),
                             "/E", "/COPY:DAT", "/DCOPY:DAT", "/R:1", "/W:1", "/NFL", "/NDL", "/NP", "/XJ", "/LOG:" + str(WORK / "cache-seed.log")],
                            capture_output=True, text=True)
    status["cache_copy_exit"] = result.returncode
    if result.returncode >= 8:
        raise RuntimeError("Diagnostic cache copy failed: " + str(result.returncode))
    status.update(ok=True, source_files=len(manifest), cache_method="physical copy; no hardlinks")
except Exception as exc:
    status["error"] = str(exc)
    raise
finally:
    status["finished_utc"] = datetime.datetime.now(datetime.timezone.utc).isoformat()
    save("prepare-status.json", status)
    print(json.dumps(status, indent=2))
