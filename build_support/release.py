"""Build, test and package Malevolent Mucs for the system this runs on.

release.py test      get the dependencies, build, and run the quick tests
release.py v0.1.0    the same, then make and check the packages in build/releases

See docs/releasing.md.
"""

import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
DEPS = ROOT / "cmake/deps"
NAME = "Malevolent Mucs"
MAC = sys.platform == "darwin"
PRESET = "mac-arm64" if MAC else "win-x64"
BUILD = ROOT / "build" / PRESET

# docs/macos.md and docs/windows.md say why.
FFMPEG_OPTIONS = """--disable-gpl --disable-nonfree --enable-shared --disable-static --disable-network
    --disable-programs --disable-doc --disable-avdevice --disable-avfilter --disable-postproc
    --disable-swscale --disable-encoders --disable-muxers --disable-filters --disable-hwaccels
    --disable-autodetect --disable-debug""".split()


def run(*args, timeout=3600, **kwargs):
    print("+", *args, flush=True)
    subprocess.run(args, check=True, timeout=timeout, **kwargs)


def download(path, url, digest):
    run("curl", "-fsSL", "--retry", "3", "-o", path, url)
    if hashlib.sha256(path.read_bytes()).hexdigest() != digest:
        raise ValueError(f"Checksum mismatch for {path.name}")
    return path


def check_tag(tag):
    number = r"(?:0|[1-9][0-9]*)"
    if not re.fullmatch(rf"v{number}\.{number}\.{number}(?:-[0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*)?", tag):
        raise ValueError("Expected a version tag such as v0.2.0 or v0.2.0-beta.1")
    for filename, pattern in [(".cz.toml", r'^version *= *"([^"]+)"'),
                              ("CMakeLists.txt", r'^set\(MM_VERSION "([^"]+)"\)')]:
        values = re.findall(pattern, (ROOT / filename).read_text(encoding="utf-8"), re.M)
        if values != [tag[1:]]:
            raise ValueError(f"{filename} has version {values}, which does not match {tag}")


def use_visual_studio():
    """Work as in an "x64 Native Tools" prompt of Visual Studio 2022."""
    programs = os.environ["ProgramFiles(x86)"]
    found = subprocess.check_output(
        [f"{programs}/Microsoft Visual Studio/Installer/vswhere.exe", "-latest", "-products", "*",
         "-version", "[17.0,18.0)", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"],
        text=True).strip()
    if not found:
        raise ValueError("Visual Studio 2022's C++ tools were not found")
    output = subprocess.check_output(
        f'cmd /s /c ""{found}\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul && set"', text=True)
    os.environ.update(line.split("=", 1) for line in output.splitlines() if "=" in line[1:])
    tools = Path(found) / "Common7/IDE/CommonExtensions/Microsoft/CMake"
    os.environ["PATH"] += f"{os.pathsep}{tools / 'CMake/bin'}{os.pathsep}{tools / 'Ninja'}"


def get_dependencies(work):
    """Fill cmake/deps from cmake/deps/lock.json. Folders that exist are kept."""
    lock = json.loads((DEPS / "lock.json").read_text(encoding="utf-8"))["dependencies"]
    for name in ["eigen", "demucs_cpp", "juce"]:
        if not (DEPS / name).exists():
            source = work / name
            git = ["git", "-c", "core.autocrlf=false", "-C", source]
            run("git", "init", "-q", source)
            run(*git, "fetch", "-q", "--depth", "1", lock[name]["url"], lock[name]["commit"])
            run(*git, "checkout", "-q", "FETCH_HEAD")
            shutil.copytree(source, DEPS / name, ignore=shutil.ignore_patterns(".git"))
    target = DEPS / ("ffmpeg-macos" if MAC else "ffmpeg")
    if not target.exists():
        build_ffmpeg(work, lock["ffmpeg"], target)


def build_ffmpeg(work, lock, target):
    archive = download(work / "ffmpeg.tar.xz", lock["url"], lock["sha256"])
    with tarfile.open(archive) as bundle:
        bundle.extractall(work, filter="data")
    source = work / "ffmpeg-7.1"
    jobs = f"-j{os.cpu_count()}"
    if MAC:
        # Relative to the source, because configure takes no spaces in paths.
        run("./configure", "--prefix=out", "--install-name-dir=@rpath", *FFMPEG_OPTIONS,
            "--enable-zlib", "--enable-bzlib", "--extra-cflags=-mmacosx-version-min=14.0",
            "--extra-ldflags=-mmacosx-version-min=14.0", cwd=source, stdout=subprocess.DEVNULL)
        run("make", jobs, cwd=source, stdout=subprocess.DEVNULL)
        run("make", "install", cwd=source, stdout=subprocess.DEVNULL)
    else:
        # GitHub's Windows machines have MSYS2. Visual Studio's folder comes first,
        # because MSYS2 has another program called link.
        msys = Path("C:/msys64/usr/bin")
        if not (msys / "bash.exe").exists():
            raise ValueError("Building FFmpeg needs MSYS2 in C:/msys64 (docs/windows.md)")
        env = dict(os.environ)
        env["PATH"] = os.pathsep.join([str(Path(shutil.which("cl")).parent), str(msys), env["PATH"]])
        bash = [msys / "bash.exe", "-c"]
        run(*bash, "pacman -S --noconfirm --needed make diffutils", env=env)
        run(*bash, "./configure --prefix=out --toolchain=msvc --arch=x86_64 --target-os=win64 "
            + " ".join(FFMPEG_OPTIONS) + " --disable-decoder=vvc --disable-x86asm",
            cwd=source, env=env, stdout=subprocess.DEVNULL)
        run(*bash, f"make {jobs} && make install", cwd=source, env=env, stdout=subprocess.DEVNULL)
    finished = work / "ffmpeg"
    for folder in ["lib", "include"] + ([] if MAC else ["bin"]):
        shutil.copytree(source / "out" / folder, finished / folder, symlinks=True)
    for library in (finished / "bin").glob("*.lib"):  # FFmpeg puts them beside the DLLs
        library.replace(finished / "lib" / library.name)
    for licence in ["COPYING.LGPLv2.1", "COPYING.LGPLv3"]:
        shutil.copy2(source / licence, finished)
    shutil.copytree(finished, target, symlinks=True)


def build(source_url):
    options = [f"-DMM_SOURCE_URL={source_url}"]
    if MAC:
        options.append(f"-DMM_SIGN_IDENTITY={os.environ.get('MM_SIGN_IDENTITY', '-')}")
    else:
        # A BLAS library that happens to be installed must not end up in the app.
        options.append("-DMM_ENABLE_BLAS=OFF")
    run("cmake", "--preset", PRESET, "--fresh", *options, cwd=ROOT)
    run("cmake", "--build", "--preset", PRESET, "--parallel", str(os.cpu_count()), cwd=ROOT)
    run("ctest", "--preset", PRESET, "--no-tests=error", cwd=ROOT)


def smoke_test(app, work, version):
    """Run the packaged app and its worker, from a folder outside the source."""
    app = app.resolve()
    programs = app / "Contents/MacOS" if MAC else app
    suffix = "" if MAC else ".exe"
    before = sorted(app.rglob("*"))
    report = work / "self-test.json"
    report.unlink(missing_ok=True)
    try:
        run(programs / (NAME + suffix), "--self-test", report, cwd=work, timeout=120)
    finally:
        if report.exists():
            print(report.read_text(encoding="utf-8"), flush=True)
    result = json.loads(report.read_text(encoding="utf-8"))
    if result["version"] != version or not result["steps"] or not all(s["passed"] for s in result["steps"]):
        raise ValueError(result)
    request = json.dumps(dict(v=1, type="start", job="smoke", input="missing.f32", frames=1, rate=44100,
                              model="balanced", revision="r1", mode=4, threads=1, shiftFrames=0),
                         separators=(",", ":"))  # the worker takes no spaces
    answer = subprocess.run([programs / ("mm-worker" + suffix), "--protocol", "1", "--work", work, "--model-root", work],
                            input=request + "\n", capture_output=True, text=True, cwd=work, timeout=60)
    print(answer.stdout, answer.stderr, flush=True)
    if '"INPUT_INVALID"' not in answer.stdout:  # it understood, and found no recording
        raise ValueError("The packaged worker did not answer")
    if sorted(app.rglob("*")) != before:
        raise ValueError("The app changed its own folder")


def mac_package(payload, work, prefix, version):
    output = work / f"{prefix}-macOS-arm64.dmg"
    (payload / "Applications").symlink_to("/Applications")
    # hdiutil's own estimate can be too small, so leave room for the file system.
    used = sum(p.stat().st_size for p in payload.rglob("*") if p.is_file() and not p.is_symlink())
    run("hdiutil", "create", "-volname", NAME, "-srcfolder", payload,
        "-size", f"{used // 2**20 + 64}m", "-format", "UDZO", output)
    mount = work / "mounted"
    run("hdiutil", "attach", "-readonly", "-nobrowse", "-mountpoint", mount, output)
    try:
        app = mount / f"{NAME}.app"
        run("codesign", "--verify", "--deep", "--strict", app)
        if any(p.is_symlink() for p in app.rglob("*")):
            raise ValueError("MG Launcher takes no links inside the app")
        smoke_test(app, work, version)
    finally:
        run("hdiutil", "detach", mount)
    return [output]


def windows_package(payload, work, prefix, version, source_url):
    tools = work / "inno"
    with zipfile.ZipFile(download(
            work / "inno.zip",
            "https://api.nuget.org/v3-flatcontainer/tools.innosetup/6.4.3/tools.innosetup.6.4.3.nupkg",
            "9d67a2b1155ca5bc825475ceb907aa357c5feb42e474cfd5347eddeef5ad92a5")) as archive:
        archive.extractall(tools)
    setup = work / f"{prefix}-Windows-x64-Setup.exe"
    run(tools / "tools/ISCC.exe", "/Qp", f"/DAppVersion={version}", f"/DNumericVersion={version.split('-')[0]}",
        f"/DSourceUrl={source_url}", f"/DPayload={payload}", f"/O{work}", f"/F{setup.stem}",
        ROOT / "build_support/windows.iss")
    installed = work / "installed"
    # Without an administrator, test the other choice that the installer offers.
    import ctypes
    import winreg
    admin = ctypes.windll.shell32.IsUserAnAdmin()
    try:
        winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE if admin else winreg.HKEY_CURRENT_USER,
                       r"Software\Microsoft\Windows\CurrentVersion\Uninstall\org.malevolentmucs.app_is1").Close()
        raise ValueError("Uninstall Malevolent Mucs first: testing the installer would replace it")
    except FileNotFoundError:
        pass
    run(setup, "/ALLUSERS" if admin else "/CURRENTUSER", "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", f"/DIR={installed}", timeout=300)
    try:
        smoke_test(installed, work, version)
    finally:
        run(installed / "unins000.exe", "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", timeout=300)
    # MG Launcher's package is made from this one: the programs are at the top of the zip.
    portable = work / f"{prefix}-Windows-x64-Portable"
    shutil.make_archive(str(portable), "zip", payload)
    unpacked = work / "unpacked"
    shutil.unpack_archive(f"{portable}.zip", unpacked)
    smoke_test(unpacked, work, version)
    return [setup, Path(f"{portable}.zip")]


def main(work, ref):
    if ref != "test":
        check_tag(ref)
    source_url = "https://github.com/MalevolentGods/MalevolentMucs"
    if ref != "test":
        source_url += f"/tree/{ref}"
    if not MAC:
        use_visual_studio()
    get_dependencies(work)
    build(source_url)
    if ref == "test":
        return
    payload = work / "payload"
    run("cmake", "--install", BUILD, "--component", "app", "--prefix", payload)
    prefix = f"MalevolentMucs-{ref}"
    if MAC:
        packages = mac_package(payload, work, prefix, ref[1:])
    else:
        packages = windows_package(payload, work, prefix, ref[1:], source_url)
    destination = ROOT / "build/releases"
    destination.mkdir(parents=True, exist_ok=True)
    for package in packages:
        shutil.copy2(package, destination)
        print(destination / package.name)


if __name__ == "__main__":
    if sys.platform not in ("darwin", "win32") or len(sys.argv) != 2:
        sys.exit(__doc__)
    # Files of a program that has just ended can still be locked on Windows.
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        main(Path(tmp).resolve(), sys.argv[1])
