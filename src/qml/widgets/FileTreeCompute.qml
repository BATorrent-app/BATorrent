// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// The rows are a flat run and a folder owns everything after it until the
// depth comes back to its own, so a collapsed folder inside an
// already-collapsed one must not un-hide anything when it ends.
import QtQuick

QtObject {
    // rows: [{ depth, dir, path }] in tree order; collapsed: { path: true }.
    // Returns the indices of the rows left showing.
    function shownRows(rows, collapsed) {
        var out = []
        var hideFrom = -1
        for (var i = 0; i < rows.length; ++i) {
            var r = rows[i]
            if (hideFrom >= 0 && r.depth <= hideFrom) hideFrom = -1
            if (hideFrom >= 0) continue
            out.push(i)
            if (r.dir && collapsed[r.path] === true) hideFrom = r.depth
        }
        return out
    }

    // Every fileIndex at or under row r.
    function filesUnder(rows, r) {
        if (r < 0 || r >= rows.length) return []
        if (!rows[r].dir) return [rows[r].fileIndex]
        var out = [], d = rows[r].depth
        for (var i = r + 1; i < rows.length && rows[i].depth > d; ++i)
            if (!rows[i].dir) out.push(rows[i].fileIndex)
        return out
    }
}
