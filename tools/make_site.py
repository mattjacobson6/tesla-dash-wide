"""Assemble the web flasher: python tools/make_site.py SITE_DIR VERSION
Copies web/ and release/*.bin into SITE_DIR and writes one ESP Web Tools manifest per firmware."""
import json, pathlib, shutil, sys

root = pathlib.Path(__file__).resolve().parents[1]
site = pathlib.Path(sys.argv[1])
version = sys.argv[2] if len(sys.argv) > 2 else "dev"
site.mkdir(parents=True, exist_ok=True)
for f in (root / "web").iterdir():
    shutil.copy(f, site / f.name)
for variant, title in (("us", "US"), ("eu", "Euro"), ("dev", "Dev")):
    bin_name = f"tesla-dash-wide-{variant}.bin"
    shutil.copy(root / "release" / bin_name, site / bin_name)
    manifest = {
        "name": f"tesla-dash-wide ({title})",
        "version": version,
        "new_install_prompt_erase": False,
        "builds": [{"chipFamily": "ESP32-S3", "parts": [{"path": bin_name, "offset": 0}]}],
    }
    (site / f"manifest-{variant}.json").write_text(json.dumps(manifest, indent=2))
print("site written to", site)
