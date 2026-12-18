"""Validate the pinned Windows FFmpeg archive before configuring the project."""
from pathlib import Path
import hashlib, urllib.request, zipfile
root = Path(__file__).resolve().parents[1]
folder = root / "build" / "externals"
folder.mkdir(exist_ok=True, parents=True)
dst = folder / "9ac4cfd195f1-ffmpeg-windows-x64.zip"
url = "https://github.com/KytyPS5/ext-ffmpeg-core/releases/download/9ac4cfd195f1/ffmpeg-windows-x64.zip"
expected = "32839a244a418063f6fb4bbe55585bc66ea17a859b920cae0e3aa1eab9398c09"
if not dst.exists():
    with urllib.request.urlopen(url, timeout=90) as res:
        data = res.read(32 * 1024 * 1024)
    if hashlib.sha256(data).hexdigest() != expected:
        raise SystemExit("Unexpected FFmpeg download. Aborting.")
    with dst.open("xb") as f:
        f.write(data)
if hashlib.sha256(dst.read_bytes()).hexdigest() != expected:
    raise SystemExit("Existing FFmpeg archive failed verification.")
with zipfile.ZipFile(dst) as z:
    if z.testzip():
        raise SystemExit("FFmpeg archive failed CRC validation.")
print("FFmpeg Windows x64 archive verified.")
