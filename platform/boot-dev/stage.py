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
parser.add_argument("--public-key", type=Path)
parser.add_argument("--vnc-password-file", type=Path)
parser.add_argument("--gst-plugins-dir", type=Path)
parser.add_argument("--gst-library-dir", type=Path)
parser.add_argument("--sample-video", type=Path)
args = parser.parse_args()
if bool(args.public_key) != bool(args.vnc_password_file):
    parser.error("provide both developer credentials or neither for a generic image")
if bool(args.gst_plugins_dir) != bool(args.gst_library_dir):
    parser.error("provide both additional GStreamer plugin and library directories")
DEBS = args.packages_dir.resolve()
stage = args.output.resolve()
if stage.exists():
    raise SystemExit(f"Stage already exists: {stage}")
root = stage / "rootfs"
boot = stage / "boot"
data = stage / "data"
root.mkdir(parents=True)
boot.mkdir()
data.mkdir()
shutil.copytree(HERE / "rootfs", root, dirs_exist_ok=True, symlinks=True)
shutil.copytree(HERE / "boot", boot, dirs_exist_ok=True, symlinks=True)

for directory in ("bin", "sbin", "usr/bin", "usr/sbin", "usr/lib/aarch64-linux-gnu", "proc", "sys", "dev",
                  "run", "tmp", "root", "home", "var/lib/fos", "var/lib/bluetooth", "var/lib/bluealsa", "var/log", "boot"):
    (root / directory).mkdir(parents=True, exist_ok=True)
for directory in ("settings", "media", "cache", "developer/.ssh", "dev/dropbear", "diagnostics"):
    (data / directory).mkdir(parents=True, exist_ok=True)
(root / "home/fosdev").symlink_to("/var/lib/fos/developer")
(root / "etc/dropbear").symlink_to("/var/lib/fos/dev/dropbear")
(root / "etc/localtime").symlink_to("/var/lib/fos/settings/localtime")
(root / "root/.ssh").mkdir(mode=0o700)
(root / "root/.ssh/authorized_keys").symlink_to("/var/lib/fos/dev/admin_authorized_keys")
(root / "lib").symlink_to("usr/lib")
(root / "var/run").symlink_to("../run")
(root / "tmp").chmod(0o1777)
(root / "root").chmod(0o700)

def destination(source: Path) -> Path:
    extra = DEBS / "extra"
    if source.is_relative_to(extra):
        return root / source.relative_to(extra)
    if args.gst_library_dir and source.is_relative_to(args.gst_library_dir.resolve()):
        return root / "usr/lib/aarch64-linux-gnu" / source.relative_to(args.gst_library_dir.resolve())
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
        paths = [str(extra_lib)]
        if args.gst_library_dir:
            paths.append(str(args.gst_library_dir.resolve()))
        env["LD_LIBRARY_PATH"] = ":".join(paths)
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
for tool, target in (("/usr/sbin/chronyd", "fos-chronyd"), ("/usr/sbin/blkid", "fos-blkid")):
    source = Path(tool)
    if source.exists():
        copy_elf(source, root / "usr/bin" / target)
for tool in ("wpa_supplicant", "wpa_cli", "iw"):
    source = Path("/usr/sbin") / tool
    if source.exists():
        copy_elf(source)

plugin_directory = Path("/usr/lib/aarch64-linux-gnu/gstreamer-1.0")
plugins = [
    "coreelements", "playback", "app", "typefindfunctions", "isomp4", "matroska", "avi", "libav",
    "videoconvertscale", "audioconvert", "audioresample", "volume", "audioparsers", "autodetect",
    "alsa", "wavparse", "videoparsersbad", "ogg", "vorbis", "flac", "opus", "mpg123", "video4linux2",
]
for name in plugins:
    plugin = plugin_directory / f"libgst{name}.so"
    if plugin.exists():
        copy_elf(plugin)
if args.gst_plugins_dir:
    for name in ("libgstv4l2codecs.so", "libgstvideoparsersbad.so", "libgstmpegtsdemux.so", "libgstkms.so"):
        source = args.gst_plugins_dir / name
        if source.exists():
            copy_elf(source.resolve(), root / plugin_directory.relative_to("/") / name, include_extra=True)
copy_elf(Path("/usr/lib/aarch64-linux-gnu/gstreamer1.0/gstreamer-1.0/gst-plugin-scanner"))

for name in ("libEGL.so.1", "libGLESv2.so.2", "libGL.so.1", "libgbm.so.1",
             "libEGL_mesa.so.0", "libGLX_mesa.so.0", "libdrm_vc4.so.1"):
    library = Path("/usr/lib/aarch64-linux-gnu") / name
    if library.exists():
        copy_elf(library)
gbm_driver = Path("/usr/lib/aarch64-linux-gnu/gbm/dri_gbm.so")
if gbm_driver.exists():
    copy_elf(gbm_driver)
for tool in ("/usr/bin/udevadm", "/usr/lib/systemd/systemd-udevd"):
    source = Path(tool)
    if source.exists():
        copy_elf(source)
for name in ("50-udev-default.rules", "60-input-id.rules", "60-persistent-input.rules", "80-drivers.rules"):
    source = Path("/usr/lib/udev/rules.d") / name
    if source.exists():
        copy_file(source)
for name in ("v3d_dri.so", "vc4_dri.so"):
    driver = Path("/usr/lib/aarch64-linux-gnu/dri") / name
    if driver.exists():
        copy_elf(driver)
for directory in ("/usr/share/glvnd/egl_vendor.d", "/usr/share/drirc.d", "/usr/share/alsa"):
    source = Path(directory)
    if source.exists():
        shutil.copytree(source, destination(source), dirs_exist_ok=True, symlinks=True)
for source in Path("/lib/firmware/brcm").glob("brcmfmac43455-sdio*"):
    if source.exists():
        copy_file(source)
for name in ("regulatory.db", "regulatory.db.p7s"):
    source = Path("/lib/firmware") / name
    if source.exists():
        copy_file(source)
bluetooth = root / "usr/lib/fos/bluetooth"
if Path("/usr/libexec/bluetooth/bluetoothd").exists():
    subprocess.run([str(REPO / "tools/collect-bluetooth.sh"), str(root)], check=True)
    for binary in sorted(bluetooth.iterdir()):
        if binary.suffix != ".conf":
            binary.chmod(0o755)
if Path("/usr/lib/aarch64-linux-gnu/gio/modules/libgiognutls.so").exists():
    subprocess.run([str(REPO / "tools/collect-streaming.sh"), str(root)], check=True)
for name in ("DejaVuSans.ttf", "DejaVuSans-Bold.ttf"):
    copy_file(Path("/usr/share/fonts/truetype/dejavu") / name)

kernel = subprocess.check_output(["uname", "-r"], text=True).strip()
modules = Path("/lib/modules") / kernel
shutil.copytree(modules, destination(modules), dirs_exist_ok=True, symlinks=True,
                ignore=shutil.ignore_patterns("build", "source"))
for name in ("kernel8.img", "start4.elf", "fixup4.dat", "bcm2711-rpi-4-b.dtb", "LICENCE.broadcom"):
    shutil.copy2(Path("/boot/firmware") / name, boot / name)
shutil.copytree("/boot/firmware/overlays", boot / "overlays", symlinks=True)

# The developer account has no usable password. SSH additionally disables password login.
unknown_password = secrets.token_urlsafe(48)
password_hash = subprocess.check_output(["openssl", "passwd", "-6", "-stdin"],
                                        input=unknown_password + "\n", text=True).strip()
(root / "etc/shadow").write_text(f"root:!:19000:0:99999:7:::\nfosdev:{password_hash}:19000:0:99999:7:::\n")
(root / "etc/shadow").chmod(0o600)
if args.public_key:
    key = args.public_key.read_text().strip()
    if not key.startswith("ssh-ed25519 ") or "\n" in key:
        raise RuntimeError("Invalid developer public key")
    keys = data / "developer/.ssh/authorized_keys"
    keys.write_text(key + "\n")
    keys.chmod(0o600)
    keys.parent.chmod(0o700)
    password_file = args.vnc_password_file.resolve()
    if not password_file.is_file() or password_file.stat().st_mode & 0o077 or password_file.stat().st_size != 8:
        raise RuntimeError("VNC password must be a private 8-byte regular file")
    shutil.copy2(password_file, data / "dev/vnc.pass")
    (data / "dev/vnc.pass").chmod(0o600)
    (data / "dev/enabled").touch(mode=0o600)
if args.sample_video:
    shutil.copy2(args.sample_video, data / "media/FOS-native-test.mp4")
(root / "etc/os-release").write_text('NAME="FOS TV"\nID=fos\nVERSION="0.6 boot candidate"\nVERSION_ID="0.6"\n')
print(f"FOS rootfs staged at {stage}; kernel {kernel}; {len(seen)} ELF dependency files")
