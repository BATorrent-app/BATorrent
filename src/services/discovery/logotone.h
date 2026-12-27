// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#pragma once

class QImage;

namespace LogoTone {

// True when nearly all of a logo is black or dark grey, so it would vanish on
// the app's dark art and has to be drawn light. Drawing it light flattens it to
// a white shape, so a logo with colour or shine of its own is never dark.
// Alpha weights each pixel: the transparent box around the lettering says nothing.
bool isDark(const QImage &logo);

} // namespace LogoTone
