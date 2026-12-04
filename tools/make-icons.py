"""Regenerate the checked-in ER5 bitmap inputs using FFmpeg."""
from pathlib import Path
import subprocess

icons = Path(__file__).resolve().parents[1] / "assets/icons"
for size in (9, 12, 24, 32, 48):
    for source, target, scaler in (
        ("patisonic.png", "icon", "area"),
        ("patisonic-mask.png", "mask", "neighbor"),
    ):
        filters = f"scale={size}:{size}:flags={scaler},format=bgr24"
        subprocess.run(
            ["ffmpeg", "-v", "error", "-y", "-i", str(icons / source),
             "-vf", filters,
             "-frames:v", "1", str(icons / f"{target}{size}.bmp")],
            check=True,
        )
