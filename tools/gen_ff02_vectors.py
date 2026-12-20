"""Convert FF02 test vectors (JSON, e.g. screenmate-ff02-v1.json from the ScreenMate HUD repository) into a C table
used by the on-device decoder self-test (dev build). Output is gitignored: gen/ff02_vectors.inc.

Usage: python tools/gen_ff02_vectors.py path/to/screenmate-ff02-v1.json
"""
import json, pathlib, sys
if len(sys.argv) != 2:
    sys.exit(__doc__)
cases = json.loads(pathlib.Path(sys.argv[1]).read_text())["cases"]
BITS = ["speedKph", "batteryPercent", "ratedRangeKm", "speedLimitKph", "gear", "turnLeft", "turnRight",
        "turnLeftLit", "turnRightLit", "blindLeft", "blindRight", "braking", "autosteerActive", "power",
        "speedUnit", "distanceUnit"]
out = []
for c in cases:
    e = c.get("expected", {})
    has = sum(1 << i for i, k in enumerate(BITS) if k in e)
    g = lambda k, d=0: e.get(k, d)
    out.append('{"%s","%s",%s,0x%x,%s,%d,%d,%d,\'%s\',%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s}' % (
        c["name"], c["packetHex"], "true" if c.get("expectChange") else "false", has,
        repr(float(g("speedKph"))), g("batteryPercent"), g("ratedRangeKm"), g("speedLimitKph"), g("gear", " ") or " ",
        *["true" if g(k, False) else "false" for k in ("turnLeft", "turnRight", "turnLeftLit", "turnRightLit",
                                                       "blindLeft", "blindRight", "braking", "autosteerActive")],
        repr(float(g("power"))), "true" if g("speedUnit") == "kmh" else "false", "true" if g("distanceUnit") == "km" else "false"))
gen = pathlib.Path(__file__).resolve().parents[1] / "gen"
gen.mkdir(exist_ok=True)
(gen / "ff02_vectors.inc").write_text(",\n".join(out) + "\n")
print(len(out), "vectors")
