"""Run offline on a POSIX host after tools/build-chiaki.sh has fetched Chiaki."""
import os
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / "playstation"
CHIAKI = ROOT / "build-chiaki/chiaki-ng/lib"


def run():
    if not (CHIAKI / "src/controller.c").is_file():
        raise SystemExit("Run tools/build-chiaki.sh first to fetch the pinned Chiaki sources.")
    sources = ["app_settings", "config", "console_store", "pair_store", "input_3ds",
               "zoom", "zoom_render"]
    for test in ("playstation_host_test", "playstation_session_test"):
        run_test(test, sources)


def run_test(test, sources):
    with tempfile.TemporaryDirectory(prefix="kasumi-playstation-") as tmp:
        exe = Path(tmp) / "test"
        subprocess.run([
            os.environ.get("CC", "cc"), "-std=c11", "-D_POSIX_C_SOURCE=200809L",
            '-DRP_ROOT="./"', "-I", APP / "include", "-I", CHIAKI / "include",
            "-I", ROOT / "include", "-I", ROOT / "tests/ps_mock",
            "-DN3DS_GPU_BILINEAR", ROOT / f"tests/{test}.c", APP / "source/ui_skin.c",
            *(APP / f"source/{name}.c" for name in sources),
            CHIAKI / "src/base64.c", CHIAKI / "src/controller.c", "-o", exe,
        ], check=True, cwd=tmp)
        subprocess.run([exe], check=True, cwd=tmp)


if __name__ == "__main__":
    run()
