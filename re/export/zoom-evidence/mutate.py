"""Run from the repository root after a Ninja build."""
import concurrent.futures
import runpy
import subprocess

# Reuse the spotting lane's out-of-tree compilation and test-failure check.
runner = runpy.run_path("re/export/fog-evidence/mutate.py")
run = runner["run"]
run.__globals__["FILTER"] = "[map-zoom]"
cases = [
    ("lose-centre", "camera.cpp", "col - spanX() / 2", "col - spanX()"),
    ("omit-extra-row", "camera.cpp", "maxScrollRow() - int(halfZoom_)", "maxScrollRow()"),
    ("miss-hit-offset", "hex_geometry.cpp", "cam.halfZoom() ? 4 : 0", "cam.halfZoom() ? 0 : 0"),
    ("wrong-unit-size", "unit_sprites.cpp", "HexGeometry::width(halfZoom_)", "HexGeometry::width(false)"),
    ("wrong-night-art", "tile_set.cpp", '"NHALF"', '"HALF"'),
    ("wrong-report-offset", "map_report_paint.cpp", "halfZoom ? 9 : 27", "halfZoom ? 27 : 27"),
    ("skip-press", "battle_screen.cpp", "if (hud_.buttonClicked(e, BattleHud::kZoomButtonIndex))", "if (false)"),
    ("ignore-key", "battle_screen.cpp", "case 'z': case 'Z':", "case 'q': case 'Q':"),
]
build = runner["BUILD"]
# The missing-file case reports the generated fixture path on stderr.
baseline = subprocess.run([str(build / "cwg2_tests"), "[map-zoom]", "-r", "compact"],
                          cwd=build, text=True, stderr=subprocess.PIPE)
if baseline.returncode:
    raise RuntimeError(baseline.stderr)
with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
    for result in pool.map(run, cases):
        print(result)
