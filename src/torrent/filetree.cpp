// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "torrent/filetree.h"

#include <QDir>
#include <QHash>

namespace {

// Indices into one flat vector, not pointers into nested lists: a pointer held
// across an append is a dangling read waiting for the container to grow.
struct Node {
    QString name;
    QString path;
    bool isDir = true;
    int fileIndex = -1;
    QList<int> children;
};

void emitRows(const QList<Node> &nodes, int self, int depth, QList<FileTreeRow> &out)
{
    for (int c : nodes.at(self).children) {
        const Node &n = nodes.at(c);
        out.append({ n.name, n.path, depth, n.isDir, n.fileIndex });
        if (n.isDir) emitRows(nodes, c, depth + 1, out);
    }
}

} // namespace

QList<FileTreeRow> buildFileTree(const QStringList &paths)
{
    QList<Node> nodes;
    nodes.append(Node{});                       // root
    QHash<QString, int> dirIndex;               // full dir path -> node

    for (int i = 0; i < paths.size(); ++i) {
        // libtorrent joins with the native separator: '\\' on Windows.
        // Trailing and doubled separators would otherwise mint a folder with an
        // empty name, and a leading one a nameless root above everything.
        const QStringList segs = QDir::fromNativeSeparators(paths.at(i))
                                     .split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (segs.isEmpty()) continue;

        int cur = 0;
        QString prefix;
        for (int s = 0; s < segs.size() - 1; ++s) {
            if (!prefix.isEmpty()) prefix += QLatin1Char('/');
            prefix += segs.at(s);
            auto it = dirIndex.constFind(prefix);
            if (it != dirIndex.cend()) {
                cur = it.value();
                continue;
            }
            nodes.append(Node{ segs.at(s), prefix, true, -1, {} });
            const int added = nodes.size() - 1;
            nodes[cur].children.append(added);
            dirIndex.insert(prefix, added);
            cur = added;
        }
        nodes.append(Node{ segs.last(), segs.join(QLatin1Char('/')), false, i, {} });
        nodes[cur].children.append(nodes.size() - 1);
    }

    QList<FileTreeRow> out;
    out.reserve(paths.size());
    emitRows(nodes, 0, 0, out);
    return out;
}

QList<FileTreeTotals> rollUpFileTree(const QList<FileTreeRow> &rows, const QList<FileTreeLeaf> &leaves)
{
    QList<FileTreeTotals> out(rows.size());
    QList<int> open;                            // the folders the current row sits in
    for (int i = 0; i < rows.size(); ++i) {
        const FileTreeRow &r = rows.at(i);
        while (open.size() > r.depth) open.removeLast();
        if (r.isDir) {
            open.append(i);
            continue;
        }
        if (r.fileIndex < 0 || r.fileIndex >= leaves.size()) continue;
        const FileTreeLeaf &leaf = leaves.at(r.fileIndex);
        const auto add = [&leaf](FileTreeTotals &t) {
            t.priority = t.files == 0 || t.priority == leaf.priority ? leaf.priority : -1;
            t.size += leaf.size;
            t.done += leaf.done;
            t.files += 1;
            t.wanted += leaf.priority > 0 ? 1 : 0;
        };
        add(out[i]);
        for (int f : open) add(out[f]);
    }
    return out;
}
