#!/usr/bin/env python3
"""Assemble the experimental ARM64 FOS rootfs from verified Pi development files."""
from pathlib import Path
import argparse
import os
import re
import secrets
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]

parser = argparse.ArgumentParser()
parser.add_argument("output", type=Path)
parser.add_argument("--packages-dir", type=Path, default=Path("/dev/shm/fos-boot-debs"))
parser.add_argument("--shell-binary", type=Path, default=REPO / "fos-shell")
parser.add_argument("--remote-binary", type=Path, default=REPO / "fos-remote-server")
parser.add_argument("--public-key", type=Path, required=True)
parser.add_argument("--vnc-password-file", type=Path, required=True)
parser.add_argument("--sample-video", type=Path)
args = parser.parse_args()
DEBS = args.packages_dir.resolve()
stage = args.output.resolve()
if stage.exists():
    raise SystemExit(f"Stage already exists: {stage}")
root = stage / "rootfs"
boot = stage / "boot"
root.mkdir(parents=True)
boot.mkdir()
shutil.copytree(HERE / "rootfs", root, dirs_exist_ok=True)
shutil.copytree(HERE / "boot", boot, dirs_exist_ok=True)

for directory in ("bin", "sbin", "usr/bin", "usr/sbin", "usr/lib/aarch64-linux-gnu", "proc", "sys", "dev",
                  "run", "tmp", "root", "home/fosdev/.ssh", "var/lib/fos/media", "var/lib/fos/settings",
                  "var/cache/fos", "etc/dropbear", "var/log"):
    (root / directory).mkdir(parents=True, exist_ok=True)
(root / "lib").symlink_to("usr/lib")
(root / "var/run").symlink_to("../run")
(root / "tmp").chmod(0o1777)
(root / "root").chmod(0o700)

def destination(source: Path) -> Path:
    extra = DEBS / "extra"
    if source.is_relative_to(extra):
        return root / source.relative_to(extra)
    return root / source.relative_to("/")

def copy_file(source: Path, target: Path | None = None):
    source = Path(os.path.normpath(source))
    target = target or destination(source)
    if target.exists() or target.is_symlink():
        return
    target.parent.mkdir(parents=True, exist_ok=True)
    if source.is_symlink():
        link = os.readlink(source)
        if Path(link).is_absolute():
            resolved = Path(link)
        else:
            resolved = source.parent / link
        target.symlink_to(link)
        copy_file(resolved)
    elif source.is_file():
        shutil.copy2(source, target)
    else:
        raise FileNotFoundError(source)

seen = set()
extra_lib = DEBS / "extra/usr/lib/aarch64-linux-gnu"

def copy_elf(source: Path, target: Path | None = None, include_extra=False):
    source = Path(source)
    copy_file(source, target)
    real = source.resolve()
    if real in seen:
        return
    seen.add(real)
    env = os.environ.copy()
    if include_extra:
        env["LD_LIBRARY_PATH"] = str(extra_lib)
    result = subprocess.run(["ldd", str(source)], text=True, capture_output=True, env=env)
    if result.returncode != 0 and "statically linked" not in result.stdout and "not a dynamic executable" not in result.stderr:
        raise RuntimeError(f"ldd failed for {source}: {result.stderr}")
    for line in result.stdout.splitlines():
        if "not found" in line:
            raise RuntimeError(f"{source}: {line}")
        match = re.search(r"=>\s+(/\S+)", line) or re.match(r"\s*(/\S+)\s+\(", line)
        if match:
            dependency = Path(match.group(1))
            copy_elf(dependency, include_extra=include_extra)

busybox = DEBS / "busybox/usr/bin/busybox"
shutil.copy2(busybox, root / "bin/busybox")
applets = subprocess.check_output([str(busybox), "--list"], text=True).splitlines()
for applet in applets:
    if applet != "busybox":
        target = root / "bin" / applet
        if not target.exists() and not target.is_symlink():
            target.symlink_to("busybox")
(root / "sbin/init").symlink_to("/bin/busybox")
(root / "sbin/modprobe").symlink_to("/usr/bin/kmod")

copy_elf(args.shell_binary.resolve(), root / "usr/bin/fos-shell")
copy_elf(args.remote_binary.resolve(), root / "usr/bin/fos-remote-server")
copy_elf(DEBS / "dropbear/usr/sbin/dropbear", root / "usr/sbin/dropbear", include_extra=True)
copy_elf(Path("/usr/bin/kmod"), root / "usr/bin/kmod")

plugin_directory = Path("/usr/lib/aarch64-linux-gnu/gstreamer-1.0")
plugins = [
    "coreelements", "playback", "app", "typefindfunctions", "isomp4", "matroska", "avi", "libav",
    "videoconvertscale", "audioconvert", "audioresample", "volume", "audioparsers", "autodetect",
    "alsa", "wavparse", "videoparsersbad", "ogg", "vorbis", "flac", "opus", "mpg123",
]
for name in plugins:
    plugin = plugin_directory / f"libgst{name}.so"
    if plugin.exists():
        copy_elf(plugin)
copy_elf(Path("/usr/lib/aarch64-linux-gnu/gstreamer1.0/gstreamer-1.0/gst-plugin-scanner"))

for name in ("libEGL.so.1", "libGLESv2.so.2", "libGL.so.1", "libgbm.so.1",
             "libEGL_mesa.so.0", "libGLX_mesa.so.0", "libdrm_vc4.so.1"):
    library = Path("/usr/lib/aarch64-linux-gnu") / name
    if library.exists():
        copy_elf(library)
for name in ("v3d_dri.so", "vc4_dri.so"):
    driver = Path("/usr/lib/aarch64-linux-gnu/dri") / name
    if driver.exists():
        copy_elf(driver)
for directory in ("/usr/share/glvnd/egl_vendor.d", "/usr/share/drirc.d", "/usr/share/alsa"):
    source = Path(directory)
    if source.exists():
        shutil.copytree(source, destination(source), dirs_exist_ok=True, symlinks=True)
for name in ("DejaVuSans.ttf", "DejaVuSans-Bold.ttf"):
    copy_file(Path("/usr/share/fonts/truetype/dejavu") / name)

kernel = subprocess.check_output(["uname", "-r"], text=True).strip()
modules = Path("/lib/modules") / kernel
shutil.copytree(modules, destination(modules), dirs_exist_ok=True, symlinks=True,
                ignore=shutil.ignore_patterns("build", "source"))
for name in ("kernel8.img", "start4.elf", "fixup4.dat", "bcm2711-rpi-4-b.dtb", "LICENCE.broadcom"):
    shutil.copy2(Path("/boot/firmware") / name, boot / name)
shutil.copytree("/boot/firmware/overlays", boot / "overlays", symlinks=True)

key = args.public_key.read_text().strip()
if not key.startswith("ssh-ed25519 ") or "\n" in key:
    raise RuntimeError("Invalid developer public key")
keys = root / "home/fosdev/.ssh/authorized_keys"
keys.write_text(key + "\n")
keys.chmod(0o600)
keys.parent.chmod(0o700)
# The developer account has no usable password. SSH additionally disables password login.
unknown_password = secrets.token_urlsafe(48)
password_hash = subprocess.check_output(["openssl", "passwd", "-6", "-stdin"],
                                        input=unknown_password + "\n", text=True).strip()
(root / "etc/shadow").write_text(f"root:!:19000:0:99999:7:::\nfosdev:{password_hash}:19000:0:99999:7:::\n")
(root / "etc/shadow").chmod(0o600)
password_file = args.vnc_password_file.resolve()
if not password_file.is_file() or password_file.stat().st_mode & 0o077:
    raise RuntimeError("VNC password file must be a private regular file")
shutil.copy2(password_file, root / "var/lib/fos/vnc.pass")
(root / "var/lib/fos/vnc.pass").chmod(0o600)
if args.sample_video:
    shutil.copy2(args.sample_video, root / "var/lib/fos/media/FOS-native-test.mp4")
(root / "etc/os-release").write_text('NAME="FOS TV"\nID=fos\nVERSION="0.3 dev boot"\nVERSION_ID="0.3"\n')
print(f"FOS rootfs staged at {stage}; kernel {kernel}; {len(seen)} ELF dependency files")
