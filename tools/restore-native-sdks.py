#!/usr/bin/env python3
"""Restore pinned upstream NativePC dependencies; no game or console SDK data."""
import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile
import urllib.request
import zipfile

ROOT = Path(__file__).resolve().parents[1]
PACKAGES = (
    ("microsoft.direct3d.directstorage", "1.3.0",
     "DirectStorage-1.3.0/directstorage.1.3.0.nupkg",
     "DirectStorage-1.3.0/sdk",
     "8ab6c1082537565388b79050d94fdd7f5f437cd0f1d909e7b19f786042b97177"),
    ("microsoft.direct3d.d3d12", "1.620.2",
     "DirectX12-1.620.2/microsoft.direct3d.d3d12.1.620.2.nupkg",
     "DirectX12-1.620.2/agility-sdk",
     "70489669c2bbeaf318b62d72b0ac3e753d521387bfc848c9763791c4e920bfcc"),
)


def sha256(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def check_package(path, expected):
    if not path.is_file() or sha256(path) != expected:
        raise RuntimeError(f"Missing package or SHA-256 mismatch: {path}")


def verify_submodules():
    status = subprocess.check_output(
        ["git", "submodule", "status"], cwd=ROOT, text=True
    )
    lines = status.splitlines()
    if len(lines) != 7 or any(not line.startswith(" ") for line in lines):
        raise RuntimeError("Submodules missing or at different revisions:\n" + status)
    print(status, end="")


def restore_package(package, verify_only):
    name, version, archive, destination, expected = package
    archive, destination = ROOT / archive, ROOT / destination
    if not archive.exists() and not verify_only:
        archive.parent.mkdir(parents=True, exist_ok=True)
        url = f"https://api.nuget.org/v3-flatcontainer/{name}/{version}/{name}.{version}.nupkg"
        with tempfile.TemporaryDirectory(dir=archive.parent) as temp:
            download = Path(temp) / "download.nupkg"
            with urllib.request.urlopen(url, timeout=120) as source, download.open("wb") as target:
                shutil.copyfileobj(source, target)
            check_package(download, expected)
            download.rename(archive)
    check_package(archive, expected)
    print(f"SHA-256 OK: {name} {version}")
    if verify_only:
        return
    if destination.exists():
        print(f"Existing extraction left unchanged: {destination}")
        return
    with tempfile.TemporaryDirectory(dir=destination.parent) as temp:
        extracted = Path(temp) / "sdk"
        extracted.mkdir()
        with zipfile.ZipFile(archive) as package_zip:
            for info in package_zip.infolist():
                target = (extracted / info.filename).resolve()
                if not target.is_relative_to(extracted.resolve()):
                    raise RuntimeError(f"Unsafe archive entry: {info.filename}")
            package_zip.extractall(extracted)
        extracted.rename(destination)
    print(f"Extracted: {destination}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--verify-only", action="store_true", help="Check top-level pins and existing archive hashes; no downloads")
    parser.add_argument("--accept-sdk-licenses", action="store_true", help="Confirm review and acceptance of the vendor SDK terms linked in README.md")
    args = parser.parse_args()
    if not args.verify_only and not args.accept_sdk_licenses:
        parser.error("Review README.md and vendor terms, then pass --accept-sdk-licenses.")
    if not args.verify_only:
        subprocess.run(["git", "submodule", "update", "--init", "--recursive"], cwd=ROOT, check=True)
    verify_submodules()
    for package in PACKAGES:
        restore_package(package, args.verify_only)


if __name__ == "__main__":
    main()
