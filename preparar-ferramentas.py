"""Instala as dependências locais do build Windows a partir dos pacotes oficiais."""

import hashlib
from pathlib import Path
import shutil
import tempfile
import urllib.request
import zipfile


ENGINE = Path(__file__).resolve().parent / "ps2-native-recomp"
LLVM = "llvm-mingw-20260908-ucrt-x86_64"
PACKAGES = [
    (
        f"https://github.com/mstorsjo/llvm-mingw/releases/download/20260908/{LLVM}.zip",
        "1bcf74d06b724aeecaa6412ca85f5b26fb1da770e7cdcefa9263c9c5c3ad34b6",
        LLVM + "/", "tools/toolchain/" + LLVM, "bin/clang++.exe",
    ),
    (
        "https://github.com/ninja-build/ninja/releases/download/v1.13.2/ninja-win.zip",
        "07fc8261b42b20e71d1720b39068c2e14ffcee6396b76fb7a795fb460b78dc65",
        "", "tools/ninja", "ninja.exe",
    ),
    (
        "https://github.com/gfx-rs/wgpu-native/releases/download/v29.0.1.1/wgpu-windows-x86_64-gnu-release.zip",
        "d471e3614733c1d4ddd61bfd19868356477d0d37bf531bf8c6cb64a7f579bd2a",
        "", "third_party/wgpu-native", "lib/libwgpu_native.a",
    ),
    (
        "https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-devel-2.32.10-mingw.zip",
        "f15cff5fca62ec9381a016ef1d42a95c638cd72d2f226ba5781c76fe43dbd1ac",
        "SDL2-2.32.10/x86_64-w64-mingw32/", "third_party/sdl2", "lib/libSDL2.a",
    ),
]


def install(url, sha256, prefix, folder, probe):
    target = ENGINE / folder
    if (target / probe).is_file():
        return
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=target.parent) as tmp:
        stage = Path(tmp) / "files"
        archive = ENGINE / "downloads" / url.rsplit("/", 1)[1]
        if not archive.is_file():
            archive = Path(tmp) / "package.zip"
            print(f"Baixando {url.rsplit('/', 1)[1]}", flush=True)
            with urllib.request.urlopen(url, timeout=90) as src, archive.open("wb") as out:
                shutil.copyfileobj(src, out)
        with archive.open("rb") as src:
            if hashlib.file_digest(src, "sha256").hexdigest() != sha256:
                raise ValueError(f"SHA-256 incorreto para {archive.name}")
        with zipfile.ZipFile(archive) as package:
            for member in package.infolist():
                if member.is_dir() or not member.filename.startswith(prefix):
                    continue
                path = (stage / member.filename[len(prefix):]).resolve()
                if not path.is_relative_to(stage):
                    raise ValueError(member.filename)
                path.parent.mkdir(parents=True, exist_ok=True)
                with package.open(member) as src, path.open("wb") as out:
                    shutil.copyfileobj(src, out)
        if not (stage / probe).is_file():
            raise ValueError(f"Arquivo ausente no pacote: {probe}")
        if target.exists():
            shutil.copytree(stage, target, dirs_exist_ok=True)
        else:
            stage.rename(target)


def replace_once(path, old, new):
    data = path.read_bytes()
    if new in data:
        return
    if data.count(old) != 1:
        raise ValueError(f"Revisão incompatível: {path.name}")
    stage = path.with_suffix(".tekken.tmp")
    stage.write_bytes(data.replace(old, new))
    stage.replace(path)


def prepare_vulkan():
    # The pinned renderer builds its mipmap pipeline in parallel with the base shaders.
    # Join that worker before handing the GPU to the game, while retaining parallel startup.
    source = ENGINE / "runtime/src/gs/gpu/gpu.cpp"
    replace_once(source, b'std::atoi(scale)), 1u, 4u)', b'std::atoi(scale)), 1u, 6u)')
    nl = b"\r\n" if b"\r\n" in source.read_bytes() else b"\n"
    limits = b"    wgpuAdapterGetLimits(adapter, &supported);"
    replace_once(source, limits, nl.join([
        limits,
        b'    const int requested_scale = std::clamp(std::atoi(os::env("PS2_SCALE").c_str()), 1, 6);',
        b'    const auto scratch_bytes = (8ull << 20) * requested_scale * requested_scale;',
        b'    if (requested_scale > 4 && (supported.maxStorageBufferBindingSize < scratch_bytes || supported.maxBufferSize < scratch_bytes)) {',
        b'        std::fprintf(stderr, "[gpu] %dx requires a %llu MiB storage buffer on this adapter\\n", requested_scale, scratch_bytes >> 20);',
        b'        return give_up();',
        b'    }',
    ]))
    window = ENGINE / "host/window.cpp"
    replace_once(window, b'env("PS2_SCALE").c_str()), 1, 4)', b'env("PS2_SCALE").c_str()), 1, 6)')
    original = source.read_bytes()
    newline = b"\r\n" if b"\r\n" in original else b"\n"
    anchor = newline.join([b"    release_module();", b"    ensure_capacity();"])
    patched = newline.join([
        b"#ifndef __EMSCRIPTEN__",
        b"    if (g_raster_mip_thread && g_raster_mip_thread->joinable()) {",
        b"        g_raster_mip_thread->join();",
        b"        g_raster_mip_ready.store(true, std::memory_order_release);",
        b'        std::fprintf(stderr, "[gpu] mipmap pipeline ready before gameplay\\n");',
        b"    }",
        b"#endif", anchor,
    ])
    if patched not in original:
        if original.count(anchor) != 1:
            raise ValueError("Revisão do renderer incompatível com o preparo dos shaders.")
        stage = source.with_suffix(".tekken.tmp")
        stage.write_bytes(original.replace(anchor, patched))
        stage.replace(source)

    # Portable render-state keys from Tekken 5. The driver builds its own pipelines.
    keys = """0000f802 00087835 00007002 0000f002 0040f059 00007035 00087a35
    0000fa02 0000f202 00187213 00087235 0001fa02 0003fa02 00097a35 00037a35
    00197a13 00137a13 00097c35 00037c35 00087035 00187013 00107013 00407002
    00407059 00187a13""".split()
    folder = ENGINE / "games/tekken5/hw"
    folder.mkdir(parents=True, exist_ok=True)
    path = folder / "pipelines.txt"
    existing = path.read_text(encoding="ascii").splitlines() if path.exists() else []
    missing = [key for key in keys if key not in existing]
    if missing:
        stage = path.with_suffix(".tmp")
        stage.write_text("\n".join(existing + missing) + "\n", encoding="ascii")
        stage.replace(path)


BUNDLED_MODES_PATCH = None


BUNDLED_TEMPORAL_PATCH = None
BUNDLED_TEMPORAL_FILES = None
BUNDLED_FSR41_FILES = None


def parse_patch(text):
    result = {}
    for section in text.split("--- a/")[1:]:
        name, _, hunks = section.split("\n", 2)
        changes = []
        for hunk in hunks.split("@@ -")[1:]:
            lines = hunk.split("\n", 1)[1].splitlines(keepends=True)
            before = "".join(line[1:] for line in lines if line[0] in " -").encode()
            after = "".join(line[1:] for line in lines if line[0] in " +").encode()
            changes.append((before, after))
        result.setdefault(name, []).extend(changes)
    return result


def prepare_modes():
    directory = ENGINE.parent / "patches"
    base = parse_patch(BUNDLED_MODES_PATCH or (directory / "tekken5-modes.patch").read_text(encoding="utf-8"))
    temporal = parse_patch(BUNDLED_TEMPORAL_PATCH or (directory / "tekken5-fsr31.patch").read_text(encoding="utf-8"))
    for name in dict.fromkeys([*base, *temporal]):
        path = ENGINE / name
        data = path.read_bytes() if path.exists() else b""
        newline = b"\r\n" if b"\r\n" in data else b"\n"
        updated = data.replace(b"\r\n", b"\n")
        # Both patches may touch the same context. Normalize the outer layer in memory
        # so fresh installations, previous builds and retries all accept the same patches.
        for before, after in reversed(temporal.get(name, [])):
            if after and updated.count(after) == 1:
                updated = updated.replace(after, before, 1)
        for before, after in base.get(name, []) + temporal.get(name, []):
            if after and after in updated:
                continue
            if before and updated.count(before) == 1:
                updated = updated.replace(before, after, 1)
            elif not before and not updated:
                updated = after
            else:
                raise ValueError(f"Revisão incompatível com os patches do Tekken 5: {name}")
        updated = updated.replace(b"\n", newline)
        if updated != data:
            with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as temp:
                temp.write(updated)
            Path(temp.name).replace(path)

    for name, files in (("fsr31", BUNDLED_TEMPORAL_FILES), ("fsr41", BUNDLED_FSR41_FILES)):
        if not files:
            continue
        import base64
        folder = directory / name
        folder.mkdir(parents=True, exist_ok=True)
        for filename, encoded in files.items():
            content = base64.b64decode(encoded, validate=True)
            target = folder / filename
            if not target.is_file() or target.read_bytes() != content:
                with tempfile.NamedTemporaryFile(dir=folder, delete=False) as temp:
                    temp.write(content)
                Path(temp.name).replace(target)


if __name__ == "__main__":
    for package in PACKAGES:
        install(*package)
    prepare_modes()
    prepare_vulkan()
