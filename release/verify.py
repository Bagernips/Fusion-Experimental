"""Verify the two Fusion preview assets offline. Run with Python 3.11 or newer."""
from pathlib import Path
import hashlib
import sys
import zipfile

EXPECTED = {
    "Fusion-005-Source.zip": "604b92f62d759e96a0ff95fe8345d4cbb9c3207eecc9c9173d7122c7c303bf05",
    "Fusion-005-Windows.zip": "784af1e2432cfc15e2dd30bb68fefd70721b1606be3aedef64c5d90c0de8d56d",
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


def verify(folder, selected=None):
    external = (folder / "SHA256SUMS.txt").read_text(encoding="ascii")
    check(manifest(external) == EXPECTED, "External checksums differ from the candidate")
    shared = ("PlayFusion.cmd", "START.md", "profile.json", "quality936.json", "calibrate.py",
              "coverage_local.py", "graphics_setup.py", "launch.py", "localprep.py",
              "menu_setup.py", "opening.py", "scene.py", "startup.py")
    distributions = []
    for name, digest in EXPECTED.items():
        if selected and name != selected: continue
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
            check("README.md" in inner, "Missing package instructions")
            if "Windows" in name:
                for item in ("PlayFusion.cmd","Fusion.exe","FusionStageChecksum.dll","libwinpthread-1.dll",
                             *("assets/fonts/NotoSans-"+s+".ttf" for s in ("Regular","Italic","Bold","BoldItalic"))):
                    check(item in inner,"Missing Windows runtime file "+item)
                check("Build.cmd" not in inner,"Mixed packages")
            else:
                for item in ("Build.cmd","BUILDING.md","CMakeLists.txt","dependencies.json","tools/stage_local.py",
                             "tools/dependencies.py","tools/ffmpeg_pin.py","distribution/PlayFusion.cmd"):
                    check(item in inner,"Missing build input "+item)
                check(not {"Fusion.exe","PlayFusion.cmd"} & inner.keys(),"Mixed packages")
            if "Windows" in name:
                check(inner.get("Fusion.exe") == EXE, "Wrong executable")
                check(inner.get("FusionStageChecksum.dll") == "fe2873072444c974faeac976d8dbd99ab8c077074f8a3bec1fcbd74bb71c80d0", "Wrong checksum helper")
            prefix = "" if "Windows" in name else "distribution/"
            distributions.append([inner[prefix + p] for p in shared])
            check("LICENSES/xxHash/LICENSE" in inner, "Missing xxHash license")
            print("Verified", name, len(members), "files")



    if len(distributions) == 2:
        check(distributions[0] == distributions[1], "Different source and Windows launcher")
        print("Portable launcher matches across archives")


if __name__ == "__main__":
    import argparse
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", nargs="?", type=Path, default=Path(__file__).resolve().parent)
    parser.add_argument("--only", choices=("Source", "Windows"), help="Verify one ZIP and the checksum file")
    args=parser.parse_args()
    verify(args.directory, "Fusion-005-"+args.only+".zip" if args.only else None)
