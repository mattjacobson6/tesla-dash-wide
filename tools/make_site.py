"""Assemble the GitHub Pages site: python tools/make_site.py SITE_DIR VERSION
  /               README.md rendered as the landing page (and docs/*.md next to it)
  /flash/         the web flasher (web/flash/) with release/*.bin and one ESP Web Tools manifest per firmware
Needs the `markdown` package (pip install markdown)."""
import json, pathlib, posixpath, re, shutil, sys
import markdown

REPO = "mattjacobson6/tesla-dash-wide"
root = pathlib.Path(__file__).resolve().parents[1]
site = pathlib.Path(sys.argv[1])
version = sys.argv[2] if len(sys.argv) > 2 else "dev"

PAGES = {"README.md": "index.html", "docs/advanced.md": "docs/advanced.html", "docs/protocol.md": "docs/protocol.html"}
TEMPLATE = """<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>{title}</title>
<style>
 body{{font:16px/1.6 system-ui,-apple-system,Segoe UI,sans-serif;max-width:880px;margin:2rem auto;padding:0 1rem;color:#1f2328}}
 img{{max-width:100%;height:auto}} table{{border-collapse:collapse;display:block;overflow-x:auto}}
 th,td{{border:1px solid #d0d7de;padding:.4rem .7rem;vertical-align:top}} th{{background:#f6f8fa}}
 code{{background:#f3f4f6;padding:.1em .3em;border-radius:4px;font-size:90%}}
 pre{{background:#f6f8fa;padding:1rem;overflow-x:auto;border-radius:6px}} pre code{{background:none;padding:0}}
 blockquote{{margin:1rem 0;padding:.2rem 1rem;border-left:4px solid #d0d7de;color:#57606a}}
 a{{color:#0969da}} h1,h2{{border-bottom:1px solid #d8dee4;padding-bottom:.3rem}}
 .top{{margin-bottom:1rem;font-size:.95rem}}
</style></head><body>
<div class="top"><a href="{home}">Home</a> &middot; <a href="{flash}">Flash your display</a> &middot; <a href="https://github.com/{repo}">GitHub</a></div>
{body}
</body></html>
"""


def fix_links(html, src_md):
    base = posixpath.dirname(src_md)

    def repl(m):
        attr, url = m.group(1), m.group(2)
        if re.match(r"^(https?:|mailto:|#|/)", url):
            return m.group(0)
        path, _, frag = url.partition("#")
        target = posixpath.normpath(posixpath.join(base, path))
        if target in PAGES:  # another rendered page: link to its html
            rel = posixpath.relpath(PAGES[target], posixpath.dirname(PAGES[src_md]) or ".")
            return f'{attr}="{rel}{"#" + frag if frag else ""}"'
        if target.startswith("docs/images/"):  # copied images keep their relative path
            return m.group(0)
        return f'{attr}="https://github.com/{REPO}/blob/main/{target}"'  # source files etc. live on GitHub

    return re.sub(r'(href|src)="([^"]+)"', repl, html)


site.mkdir(parents=True, exist_ok=True)
shutil.copytree(root / "web", site, dirs_exist_ok=True)
shutil.copytree(root / "docs" / "images", site / "docs" / "images", dirs_exist_ok=True)
for md_path, html_path in PAGES.items():
    text = (root / md_path).read_text(encoding="utf-8")
    body = markdown.markdown(text, extensions=["tables", "fenced_code", "sane_lists"])
    body = fix_links(body, md_path)
    depth = html_path.count("/")
    up = "../" * depth
    title = re.search(r"^#\s+(.+)$", text, re.M)
    out = site / html_path
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(TEMPLATE.format(title=title.group(1) if title else "tesla-dash-wide", body=body, repo=REPO,
                                   home=up + "index.html", flash=up + "flash/"), encoding="utf-8")

flash = site / "flash"
for variant, label in (("us", "US"), ("eu", "Euro"), ("dev", "Dev")):
    bin_name = f"tesla-dash-wide-{variant}.bin"
    shutil.copy(root / "release" / bin_name, flash / bin_name)
    manifest = {
        "name": f"tesla-dash-wide ({label})",
        "version": version,
        "new_install_prompt_erase": False,
        "builds": [{"chipFamily": "ESP32-S3", "parts": [{"path": bin_name, "offset": 0}]}],
    }
    (flash / f"manifest-{variant}.json").write_text(json.dumps(manifest, indent=2))
print("site written to", site)
