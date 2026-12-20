"""Assemble the web flasher: python tools/make_site.py SITE_DIR VERSION
Copies web/ into SITE_DIR (landing page at /, flasher at /flash/) and puts release/*.bin plus one ESP Web Tools
manifest per firmware next to the flasher page."""
import json, pathlib, shutil, sys

root = pathlib.Path(__file__).resolve().parents[1]
site = pathlib.Path(sys.argv[1])
version = sys.argv[2] if len(sys.argv) > 2 else "dev"
site.mkdir(parents=True, exist_ok=True)
shutil.copytree(root / "web", site, dirs_exist_ok=True)
flash = site / "flash"
for variant, title in (("us", "US"), ("eu", "Euro"), ("dev", "Dev")):
    bin_name = f"tesla-dash-wide-{variant}.bin"
    shutil.copy(root / "release" / bin_name, flash / bin_name)
    manifest = {
        "name": f"tesla-dash-wide ({title})",
        "version": version,
        "new_install_prompt_erase": False,
        "builds": [{"chipFamily": "ESP32-S3", "parts": [{"path": bin_name, "offset": 0}]}],
    }
    (flash / f"manifest-{variant}.json").write_text(json.dumps(manifest, indent=2))
print("site written to", site)
