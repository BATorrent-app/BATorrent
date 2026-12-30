// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#pragma once

#include <QString>
#include <QVariantList>

// Pure title-search finish: sort TMDB + IGDB works by how well the name matches
// and how many people know the title ("known"), then de-dupe. DiscoveryService
// stays fetch + emit.
namespace DiscoverySearch {

// `more` are further pages, ranked with the first: between two equals, the one
// from the earlier page leads.
QVariantList rankAndMerge(const QString &query, const QVariantList &works,
                          const QList<QVariantList> &more = {});

} // namespace DiscoverySearch
