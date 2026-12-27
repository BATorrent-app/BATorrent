// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#ifndef QMLADDONBRIDGE_H
#define QMLADDONBRIDGE_H

#include "bridges/bridgecommon.h"

#include <QUrl>

class QmlAddonBridge : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList installed READ installed NOTIFY changed)
    Q_PROPERTY(QVariantList suggested READ suggested NOTIFY changed)
    // An addon being set up on its own page: its link here, "" when none is.
    Q_PROPERTY(QString configuring READ configuring NOTIFY configChanged)
    Q_PROPERTY(QString configuringName READ configuringName NOTIFY configChanged)
    // The clipboard holds a new link of that addon, ready to be used.
    Q_PROPERTY(bool configReady READ configReady NOTIFY configChanged)
    Q_PROPERTY(QString configError READ configError NOTIFY configChanged)
    Q_PROPERTY(bool autoTrackers READ autoTrackers WRITE setAutoTrackers NOTIFY changed)
    Q_PROPERTY(int trackerCount READ trackerCount NOTIFY changed)
    Q_PROPERTY(bool torrentSearchEnabled READ torrentSearchEnabled WRITE setTorrentSearchEnabled NOTIFY changed)
    Q_PROPERTY(QString torrentSearchUrl READ torrentSearchUrl WRITE setTorrentSearchUrl NOTIFY changed)
    // The multi-source JSON search providers + the curated localized catalog.
    Q_PROPERTY(QVariantList searchProviders READ searchProviders NOTIFY changed)
    Q_PROPERTY(QVariantList sourceCatalog READ sourceCatalog NOTIFY changed)
public:
    explicit QmlAddonBridge(QObject *parent = nullptr);

    QVariantList installed() const;
    QVariantList suggested() const;
    bool autoTrackers() const;
    void setAutoTrackers(bool on);
    int trackerCount() const;
    bool torrentSearchEnabled() const;
    void setTorrentSearchEnabled(bool on);
    QString torrentSearchUrl() const;
    void setTorrentSearchUrl(const QString &url);

    Q_INVOKABLE void addAddon(const QString &url);
    Q_INVOKABLE void removeAddon(int index);
    Q_INVOKABLE void setEnabled(int index, bool on);
    QString configuring() const { return m_configuring; }
    QString configuringName() const { return m_configuringName; }
    bool configReady() const { return m_configReady; }
    QString configError() const { return m_configError; }
    // The same for any addon: open its page, then take the link it gives.
    Q_INVOKABLE void configure(const QString &url);
    Q_INVOKABLE void useCopiedLink();
    Q_INVOKABLE void pasteLink(const QString &url);   // whatever link is on the clipboard, for this addon
    Q_INVOKABLE void copyLink(const QString &url);
    Q_INVOKABLE void dropConfig();
    Q_INVOKABLE void showFirst(const QString &url);
    Q_INVOKABLE void switchOff(const QString &url);
    void readClipboard();
    Q_INVOKABLE void refreshTrackers();
    Q_INVOKABLE bool isInstalled(const QString &url) const;

    // Search-provider management (the JSON torrent sources, incl. localized ones).
    QVariantList searchProviders() const;   // [{name, region, enabled, builtIn, note, editable}]
    QVariantList sourceCatalog() const;     // curated presets not yet installed, grouped by region
    Q_INVOKABLE void setSearchProviderEnabled(int index, bool on);
    Q_INVOKABLE void removeSearchProvider(int index);
    Q_INVOKABLE void addCatalogSource(const QString &id);   // install a preset by its id
    Q_INVOKABLE void updateSearchProviderUrl(int index, const QString &url);   // edit a self-host URL

signals:
    void changed();
    void error(const QString &message);
    void configChanged();
    void openPage(const QUrl &page);   // opened in the browser

private:
    void setConfig(const QString &url, bool ready, const QString &error = {});
    static QString nameOf(const QString &url);
    QString m_configuring, m_configuringName, m_configError;
    bool m_configReady = false;
};

#endif // QMLADDONBRIDGE_H
