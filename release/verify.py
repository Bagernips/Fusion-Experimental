"""Verify the two Fusion preview assets offline. Run with Python 3.11 or newer."""
from pathlib import Path, PurePosixPath
import hashlib
import sys
import zipfile

EXPECTED = {
    "Fusion-005-Source.zip": "68a4e5057e808111fb38d651e6c61a89706369fbb5c6859cea26e8969e1c29b5",
    "Fusion-005-Windows.zip": "32e3030bd8f040e8cbbb69e4f70e037d1f859fce48cc40ca211d7d52b94bf55f",
}
EXE = "6c8225401f00c1dee07fdcd5218d46cdc0b28bd0381205544c0d58a96e59e3f1"
BLOCKED = {"_pipelinecache", "_savedata", "_tempdata", "_downloaddata", "hints", "private",
           "__pycache__", "local-plan.json", "launcher.lock", "last-coverage.json", "first-controller-coverage.json", "game.txt", "verified.json", "index.json", "observed.json", "measurements.json"}
SUFFIXES = (".kyhints", ".journal", ".warm", ".live", ".stages", ".csv", ".bin", ".pad",
            ".log", ".save", ".tail", ".mp4", ".jpg", ".mkv", ".mov", ".avi", ".webm", ".pyc", ".zip", ".pso", ".cache")


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def manifest(text):
    entries = {}
    for line in text.splitlines():
        digest, name = line.split("  ", 1)
        check(name not in entries, "Repeated manifest entry " + name)
        entries[name] = digest
    return entries


def verify(folder):
    external = (folder / "SHA256SUMS.txt").read_text(encoding="ascii")
    check(manifest(external) == EXPECTED, "External checksums differ from the candidate")
    shared = ("PlayFusion.cmd", "START.md", "profile.json", "quality936.json", "calibrate.py",
              "coverage_local.py", "graphics_setup.py", "launch.py", "localprep.py",
              "menu_setup.py", "opening.py", "scene.py", "startup.py")
    distributions = []
    for name, digest in EXPECTED.items():
        path = folder / name
        with path.open("rb") as f:
            check(hashlib.file_digest(f, "sha256").hexdigest() == digest, "Wrong SHA-256 for " + name)
        with zipfile.ZipFile(path) as z:
            members = z.namelist()
            check(len(members) == len({p.casefold() for p in members}), "Duplicate filename")
            for p in members:
                parts = p.casefold().split("/")
                check(parts[0] == "fusion" and not set(parts) & {"", ".", ".."}
                      and "\\" not in p and ":" not in p, "Unsafe archive path " + p)
                check(not set(parts) & BLOCKED and not p.lower().endswith(SUFFIXES)
                      and not any(x.startswith(("previous-", "incomplete-", "_pipelinecache", "_rebuild-backup"))
                                  for x in parts), "Unexpected local file " + p)
            inner = manifest(z.read("Fusion/SHA256SUMS.txt").decode("utf8"))
            check(set(members) == {"Fusion/" + k for k in inner} | {"Fusion/SHA256SUMS.txt"}, "Incomplete file list")
            for k, expected in inner.items():
                check(hashlib.sha256(z.read("Fusion/" + k)).hexdigest() == expected, "Changed file " + k)
            for k in ("LICENSE", "NOTICE.md", "LICENSES/Kyty-MIT.txt", "LICENSES/Supplemental-Notices.txt"):
                check(k in inner, "Missing notice " + k)
            if "Windows" in name:
                check(inner.get("Fusion.exe") == EXE, "Wrong executable")
                check(inner.get("FusionStageChecksum.dll") == "fe2873072444c974faeac976d8dbd99ab8c077074f8a3bec1fcbd74bb71c80d0", "Wrong checksum helper")
            prefix = "" if "Windows" in name else "distribution/"
            distributions.append([inner[prefix + p] for p in shared])
            check("LICENSES/xxHash/LICENSE" in inner, "Missing xxHash license")
            print("Verified", name, len(members), "files")


    check(distributions[0] == distributions[1], "Different source and Windows launcher")
    print("Portable launcher matches across archives")


if __name__ == "__main__":
    verify(Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent)
