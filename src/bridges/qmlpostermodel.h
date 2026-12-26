// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#ifndef QMLPOSTERMODEL_H
#define QMLPOSTERMODEL_H

#include "bridges/bridgecommon.h"

#include <QStringList>

class QmlPosterModel : public QAbstractListModel
{
    Q_OBJECT
public:
    // The built-in category a file type belongs to (Compressed, Apps, Music,
    // Images, Documents, Torrent), by extension; empty when none fits.
    static QString categoryForExtension(const QString &extension);
    enum Roles {
        NameRole = Qt::UserRole + 1,
        StateKeyRole,
        InfoHashRole,
        ProgressRole,
        PosterPathRole,
        MetaTitleRole,
        StateStringRole,
        StateDetailRole,
        StateDetailShortRole,
        DownSpeedRole,
        UpSpeedRole,
        SizeRole,
        CategoryRole,
        NumPeersRole,
        DownRateRole,
        UpRateRole,
        SizeBytesRole,
        NumSeedsRole,       // classic-view power columns
        RatioRole,
        AvailabilityRole,
        EtaRole,
        DownloadedRole,     // formatted total_wanted_done ("107 MB of 6.4 GB" cards)
        PlayableRole,       // a video torrent with no .exe → offer in-tile Play
        YearRole,           // TMDB release year (0 if unknown): poster subtitle
        GenresRole,         // top genres, ", "-joined (empty if unknown)
        QueuePosRole,       // 1-based position among queued torrents (0 if not queued)
        // The preset category a torrent falls into on its own ("Movies",
        // "Series", "Games", "Apps", or empty when unknown). The manual
        // category still wins where the user set one; this is what makes the
        // filter useful before anyone has tagged anything by hand.
        AutoCategoryRole,
        // Uppercase extension of the biggest file ("ISO", "MKV", "ZIP"), for the
        // typographic cover a torrent with no artwork gets. Empty while a magnet
        // still has no file list.
        FileKindRole,
        // What the library groups a series by (see LibraryGroups). The TMDB id
        // when the resolver knows the show, the parsed show name otherwise; both
        // empty for anything that is not an episode or a pack of one.
        ShowTmdbRole,
        ShowKeyRole,
        ShowTitleRole,
        SeasonRole,
        EpisodeRole,
        // A film's TMDB collection, which the library also groups by: 0 and
        // empty for anything else (a show's episodes group as the show).
        CollectionIdRole,
        CollectionNameRole
    };

    explicit QmlPosterModel(IEngine *session, MetadataResolver *resolver,
                            QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

public slots:
    void refresh();                         // periodic tick: volatile roles only
    void refreshFull();                     // explicit edits: all roles
    void removeRow(int index);              // index-aware delete (no full reset)
    void posterResolved(const QString &hash); // one row's poster/title only
    void moveRow(int from, int to);

private:
    // Brings the rows to the session's list. True when anything moved.
    bool syncRows();
    QStringList sessionHashes() const;
    void emitRows(bool fullRoles);          // dataChanged over the whole list
    IEngine *m_session;
    MetadataResolver *m_resolver;
    // Which torrent each row stood for when the views were last told. A row
    // reads its data by position, so when the session's list shifts under it
    // (a torrent added before the direct downloads, a queue move, a removal
    // the engine reports before its next snapshot) this is how the shift is
    // noticed and announced. Without it the cards kept another row's name and
    // cover: the tick only resends the live roles.
    QStringList m_rowHashes;
    // PlayableRole needs the file list, and filesAt() is a blocking sync_call
    // into the libtorrent thread. Asking once per row per refresh froze the UI
    // for seconds whenever that thread was busy (peer crypto saturates it). The
    // file list is fixed once metadata lands, so answer from here after the
    // first look. Keyed by info-hash, not row: rows move.
    mutable QHash<QString, bool> m_playableCache;
    // Same reason as above: the file list costs a blocking hop into the
    // libtorrent thread, and it stops changing once metadata lands.
    mutable QHash<QString, QString> m_fileKindCache;
    // The show a torrent belongs to costs a NameParser pass, and the library
    // asks for it on every regroup. It only changes with the name (a magnet's
    // hint gives way to the real name) or with the resolver's answer, which
    // posterResolved() drops from here.
    struct ShowInfo {
        QString forName;
        int tmdbId = 0;
        QString key;
        QString title;
        int season = -1;
        int episode = -1;
        int collectionId = 0;
        QString collectionName;
    };
    ShowInfo showInfo(const QString &hash, const QString &name) const;
    mutable QHash<QString, ShowInfo> m_showCache;
};
class QmlTorrentFilterProxy : public QSortFilterProxyModel
{
    Q_OBJECT
public:
    explicit QmlTorrentFilterProxy(QObject *parent = nullptr);

    Q_INVOKABLE void setFilterState(const QString &state);
    Q_INVOKABLE void setCategoryFilter(const QString &category);
    Q_INVOKABLE void setSearchText(const QString &text);
    Q_INVOKABLE void setSortColumn(const QString &column, bool ascending);
    Q_INVOKABLE void clearSort();
    Q_INVOKABLE int mapToSource(int proxyRow) const;
    Q_INVOKABLE int mapFromSource(int sourceRow) const;
    // { category -> how many torrents fall under it }, counted with the same
    // rule the filter uses, so the number in the menu and the list it opens
    // cannot disagree. Ignores the category filter itself; every other active
    // filter still applies, because the menu sits inside them.
    Q_INVOKABLE QVariantMap categoryCounts() const;

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;
    // Manual where the user set one, otherwise what the torrent is. One
    // definition: counting it a second way is how a menu starts lying.
    QString effectiveCategory(const QModelIndex &idx) const;
    bool lessThan(const QModelIndex &l, const QModelIndex &r) const override;

private:
    QString m_filterState = QStringLiteral("all");
    QString m_categoryFilter;
    QString m_searchText;
    QString m_sortColumn;
};

#endif // QMLPOSTERMODEL_H
