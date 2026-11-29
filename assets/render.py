#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Render settings-lock-screen.png, the Settings pane icon: a padlock with a
keyhole, on a 78 x 121 gray coverage mask in the style of the stock Settings
icons, lit from the top and mirrored in a fading reflection below. Drawing
uses ImageMagick's `magick`.

    python3 assets/render.py
    python3 assets/render.py --check
"""

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "tools"))
from settings_icon import ART_CENTRE, icon, main, supersampled  # noqa: E402

OUT = HERE / "settings-lock-screen.png"
BODY_W, BODY_H, BODY_R = 40, 28, 4  # the body and its corner radius
SHACKLE_R, SHACKLE_W = 12, 6  # outer radius and thickness of the shackle
SHACKLE_LEG = 6  # straight part of the shackle above the body
KEY_R = 4  # keyhole
CX = ART_CENTRE[0]
BODY_TOP = ART_CENTRE[1] - 3
ART_TOP = BODY_TOP - SHACKLE_LEG - SHACKLE_R
ART_BOTTOM = BODY_TOP + BODY_H


def shapes(k):
    """magick -draw arguments for the padlock, white on black."""
    left, right = (CX - BODY_W / 2) * k, (CX + BODY_W / 2) * k
    top, bottom = BODY_TOP * k, (BODY_TOP + BODY_H) * k
    arc_y = (BODY_TOP - SHACKLE_LEG) * k
    mid = SHACKLE_R - SHACKLE_W / 2  # radius of the shackle's centre line
    key_y = BODY_TOP + BODY_H * 0.42
    return [
        # The shackle: an arc and two legs down into the body.
        "-fill",
        "none",
        "-stroke",
        "white",
        "-strokewidth",
        str(SHACKLE_W * k),
        "-draw",
        f"arc {(CX - mid) * k},{arc_y - mid * k} {(CX + mid) * k},{arc_y + mid * k}"
        " 180,360",
        "-draw",
        f"line {(CX - mid) * k},{arc_y} {(CX - mid) * k},{top + k}",
        "-draw",
        f"line {(CX + mid) * k},{arc_y} {(CX + mid) * k},{top + k}",
        # The body, with the keyhole cut out.
        "-stroke",
        "none",
        "-fill",
        "white",
        "-draw",
        f"roundrectangle {left},{top} {right},{bottom} {BODY_R * k},{BODY_R * k}",
        "-fill",
        "black",
        "-draw",
        f"circle {CX * k},{key_y * k} {(CX + KEY_R) * k},{key_y * k}",
        "-draw",
        f"rectangle {(CX - 1.5) * k},{key_y * k} {(CX + 1.5) * k},"
        f"{(key_y + 9) * k}",
    ]


def render(out, work):
    icon(out, work, supersampled(work, shapes), ART_TOP, ART_BOTTOM)


if __name__ == "__main__":
    main(__doc__, {OUT: render})
