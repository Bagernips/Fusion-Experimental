"""Stage the portable launcher against local build products. Never import runtime data."""
import hashlib, json, re, shutil, subprocess
from pathlib import Path

root = Path(__file__).resolve().parents[1]
src = root / "distribution"
out = root / "build"
helper = out / "FusionStageChecksum.dll"

def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()

def pin(name, pattern, value):
    data, n = re.subn(pattern, lambda m: m[1] + value.encode("ascii") + m[2], (src / name).read_bytes())
    if n != 1:
        raise ValueError("Invalid template " + name)
    (out / name).write_bytes(data)

if any((out / p).exists() for p in ("_PipelineCache", "_SaveData", "game.txt", "launcher.lock")):
    raise SystemExit("Use a fresh build directory. User files found.")

# Use the static xxHash target already linked into the emulator.
libs = list((out / "3rdparty" / "xxHash").rglob("xxhash.lib"))
if len(libs) == 1:
    subprocess.run(["lld-link", "/nologo", "/machine:x64", "/dll", "/opt:ref", "/noimplib",
                    "/export:XXH3_64bits", "/out:" + str(helper), str(libs[0]),
                    "msvcrt.lib", "vcruntime.lib", "ucrt.lib", "kernel32.lib"], check=True)
elif libs or not helper.is_file() or digest(helper) != "fe2873072444c974faeac976d8dbd99ab8c077074f8a3bec1fcbd74bb71c80d0":
    raise SystemExit("Expected a single static xxhash.lib in build/3rdparty/xxHash.")

for name in ("PlayFusion.cmd", "quality936.json", "START.md", "calibrate.py", "coverage_local.py",
             "graphics_setup.py", "menu_setup.py", "opening.py", "scene.py"):
    shutil.copyfile(src / name, out / name)
cfg = json.loads((src / "profile.json").read_bytes())
for name in cfg["files"]:
    cfg["files"][name] = digest(out / name)
(out / "profile.json").write_bytes(json.dumps(cfg, indent=2).encode())
pin("startup.py", rb"(?m)^(EXE=')[0-9a-f]{64}(')", cfg["files"]["Fusion.exe"])
pin("launch.py", rb"(?m)^(PROFILE=')[0-9a-f]{64}(')", digest(out / "profile.json"))
pin("localprep.py", rb"(sha\(path\)==')[0-9a-f]{64}(')", digest(helper))
