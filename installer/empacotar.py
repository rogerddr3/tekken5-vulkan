"""Build the updater archive and refresh the offline toolchain payload."""
import base64
import hashlib
import urllib.request
import shutil
import sys
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

root = Path(__file__).resolve().parents[1]
work = Path(sys.argv[1])
dist = root / "dist"
files = ["Tekken5Launcher.exe", "Compilar-Tekken5.ps1", "preparar-ferramentas.py",
         "entradas-tekken5.txt", "Preparar-Projeto.ps1"]
patch = (root / "patches/tekken5-modes.patch").read_text(encoding="utf-8")
camera = (root / "CameraLauncher.py").read_text(encoding="utf-8").rstrip()
for name in files[1:]:
    data = (root / name).read_text(encoding="utf-8-sig")
    if name == "preparar-ferramentas.py":
        marker = "BUNDLED_MODES_PATCH = None"
        assert data.count(marker) == 1
        data = data.replace(marker, "BUNDLED_MODES_PATCH = " + repr(patch))
        temporal = (root / "patches/tekken5-fsr31.patch").read_text(encoding="utf-8")
        assets = {p.name: base64.b64encode(p.read_bytes()).decode("ascii")
                  for p in sorted((root / "patches/fsr31").iterdir()) if p.is_file()}
        data = data.replace("BUNDLED_TEMPORAL_PATCH = None", "BUNDLED_TEMPORAL_PATCH = " + repr(temporal))
        data = data.replace("BUNDLED_TEMPORAL_FILES = None", "BUNDLED_TEMPORAL_FILES = " + repr(assets))
        native_dir = root / "patches/fsr41"
        signed = {
            "amd_fidelityfx_loader_vk.dll": "38a56a01fb3565c0757d9f5c1e4e69de4b65e5f2e5769b323b200dc1f142bab9",
            "amd_fidelityfx_upscaler_vk.dll": "4a7e895af6e0b615d40a84d59eb8c2b1054ad91cdd0c739567940270d51bdab7",
        }
        native = {}
        for filename in [*signed, "tekken_fsr41.dll", "tekken_fsr41.json", "LICENSE-AMD.md", "THIRD-PARTY-AMD.md"]:
            path = native_dir / filename
            if filename in signed and not path.is_file():
                url = "https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/v2.4.0/Kits/FidelityFX/signedbin/" + filename
                with urllib.request.urlopen(url, timeout=120) as response:
                    binary = response.read()
            else:
                binary = path.read_bytes()
            if filename in signed and hashlib.sha256(binary).hexdigest() != signed[filename]:
                raise ValueError("Unexpected AMD SDK 2.4.0 binary: " + filename)
            native[filename] = base64.b64encode(binary).decode("ascii")
        data = data.replace("BUNDLED_FSR41_FILES = None", "BUNDLED_FSR41_FILES = " + repr(native))
    elif name == "Compilar-Tekken5.ps1":
        marker = "    Run python @((Join-Path $PSScriptRoot 'CameraLauncher.py'), '--root', $PSScriptRoot, '--source-only')"
        assert data.count(marker) == 1
        data = data.replace(marker, "    @'\n" + camera + "\n'@ | python - --root $PSScriptRoot --source-only\n"
                            "    if ($LASTEXITCODE) { throw 'Falha ao preparar a camera.' }")
    (work / name).write_text(data, encoding="utf-8-sig" if name.endswith(".ps1") else "utf-8")
with ZipFile(dist / "Tekken5Vulkan-Windows-x64.zip", "w", ZIP_DEFLATED) as z:
    for name in files:
        z.write(work / name, name)
with ZipFile(work / "base.zip") as old, ZipFile(work / "payload.zip", "w", ZIP_DEFLATED) as new:
    for item in old.infolist():
        if item.filename not in files and item.filename != "CameraLauncher.py":
            with old.open(item) as src, new.open(item, "w") as dst:
                shutil.copyfileobj(src, dst, 1024 * 1024)
    for name in files:
        new.write(work / name, name)
    new.write(root / "CameraLauncher.py", "CameraLauncher.py")
