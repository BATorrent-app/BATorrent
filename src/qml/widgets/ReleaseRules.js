// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// What makes a release healthy, and what its language is called, in one place
// for the release lists and the player's wait.
.pragma library

// Under this many seeds a release is no one's pick.
var FEW_SEEDS = 30

// The language itself, the way its speakers write it: "PT-BR" is "português".
function langName(tag) {
    var p = String(tag || "").split("-")
    if (p[0].length === 0) return ""
    // Qt names the country too for these: "español de España"
    var plain = { PT: "português", ES: "español", EN: "English" }[p[0].toUpperCase()]
    if (plain) return plain
    var n = Qt.locale(p[0].toLowerCase() + (p[1] ? "_" + p[1].toUpperCase() : "")).nativeLanguageName
    return n.length > 0 ? n : String(tag)
}

function fewSeeds(n) { return !(n >= FEW_SEEDS) }
