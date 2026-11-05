// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// Where the video output goes when the file has black bars baked in (a
// 2.39:1 film in a 16:9 frame). Fit and fill size the picture, not the frame:
// the output grows past the window by the bars' size and is centred on the
// picture, so an ultrawide screen shows the film edge to edge and nothing of
// the picture is cut. "Fill" on the frame instead cut the picture itself.
.pragma library

// mode: "fit" or "fill"; win: the window's size; frame: the video's size;
// pic: the picture inside the frame, 0..1. Null when there is nothing to do.
function placeOverBars(mode, winW, winH, frameW, frameH, pic) {
    if (mode !== "fit" && mode !== "fill") return null
    if (!(winW > 0 && winH > 0 && frameW > 0 && frameH > 0) || !pic) return null
    if (!(pic.width > 0 && pic.height > 0)) return null
    if (pic.width >= 1 && pic.height >= 1) return null
    var sx = winW / (pic.width * frameW)
    var sy = winH / (pic.height * frameH)
    var s = mode === "fill" ? Math.max(sx, sy) : Math.min(sx, sy)
    var w = frameW * s, h = frameH * s
    return {
        x: winW / 2 - (pic.x + pic.width / 2) * w,
        y: winH / 2 - (pic.y + pic.height / 2) * h,
        width: w,
        height: h
    }
}
