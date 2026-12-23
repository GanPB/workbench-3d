"""Builds the Tool Guide window demos from frames captured offscreen.

`guide_capture` (dev-only, built in the tests block) renders the real panels
and writes build/guide_frames/<demo>/frame_*.png; this script turns each folder
into resources/guide/<demo>.gif. Run it after the capture:

    ./build/guide_capture
    python3 resources/guide/assemble_guide_gifs.py
"""
import glob
import os

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
FRAMES = os.path.join(ROOT, "build", "guide_frames")


def main():
    if not os.path.isdir(FRAMES):
        raise SystemExit("no frames: run ./build/guide_capture first")
    for demo in sorted(os.listdir(FRAMES)):
        folder = os.path.join(FRAMES, demo)
        files = sorted(glob.glob(os.path.join(folder, "frame_*.png")))
        if not files:
            continue
        images = [Image.open(path).convert("RGB") for path in files]
        out = os.path.join(HERE, demo + ".gif")
        images[0].save(out, save_all=True, append_images=images[1:], duration=90,
                       loop=0, optimize=True)
        print("wrote", demo, len(files), "frames")


if __name__ == "__main__":
    main()
