"""PlatformIO post-build script: merge bootloader + partition table + boot_app0 + app into ONE image and copy it to
release/<name>.bin. That single file is flashed at offset 0x0 (web flashers, esptool, ...)."""
import os
import subprocess
import sys

Import("env")  # noqa: F821  (provided by PlatformIO)


def merge(source, target, env):
    build = env.subst("$BUILD_DIR")
    app = os.path.join(build, env.subst("${PROGNAME}.bin"))
    images = []
    for offset, path in env.get("FLASH_EXTRA_IMAGES", []):
        images += [offset, env.subst(path)]
    images += [env.subst(env.BoardConfig().get("upload.offset_address", "0x10000")), app]
    variant = env.GetProjectOption("custom_variant", env.subst("$PIOENV"))
    out_dir = os.path.join(env.subst("$PROJECT_DIR"), "release")
    os.makedirs(out_dir, exist_ok=True)
    out = os.path.join(out_dir, "tesla-dash-wide-%s.bin" % variant)
    esptool = os.path.join(env.PioPlatform().get_package_dir("tool-esptoolpy") or "", "esptool.py")
    cmd = [env.subst("$PYTHONEXE"), esptool, "--chip", "esp32s3", "merge_bin", "-o", out,
           "--flash_mode", "qio", "--flash_freq", "80m", "--flash_size", "16MB"] + images
    print("Merging:", " ".join(cmd))
    if subprocess.call(cmd) != 0:
        sys.exit("merge_bin failed")
    print("Wrote", out)


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", merge)  # noqa: F821
