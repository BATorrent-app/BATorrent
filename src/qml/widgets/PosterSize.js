// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// The library grid's poster sizes: small (the one it always had), medium and
// large. On a wide screen the small one fit twelve to a row, which a tester
// found too small; the setting and Ctrl+wheel on the grid pick between them.
.pragma library

var widths = [178, 210, 246]
var aspect = 237 / 178      // poster height over width
var metaHeight = 49         // title and status line under the poster

function clampSize(size) {
    var s = Math.round(Number(size))
    if (isNaN(s)) return 0
    return Math.max(0, Math.min(widths.length - 1, s))
}

function cardWidth(size) { return widths[clampSize(size)] }
function posterHeight(size) { return Math.round(cardWidth(size) * aspect) }
function cardHeight(size) { return posterHeight(size) + metaHeight }

// Ctrl+wheel: one notch up is one size bigger, down is smaller.
function stepped(size, wheelDeltaY) {
    if (wheelDeltaY === 0) return clampSize(size)
    return clampSize(clampSize(size) + (wheelDeltaY > 0 ? 1 : -1))
}
