// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "bridges/qmladdonbridge.h"

#include "services/discovery/addonmanager.h"
#include "services/discovery/addonparse.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QSet>

QmlAddonBridge::QmlAddonBridge(QObject *parent) : QObject(parent)
{
    auto &mgr = AddonManager::instance();
    connect(&mgr, &AddonManager::addonAdded, this, [this](const AddonManifest &){ emit changed(); });
    connect(&mgr, &AddonManager::addonError, this, [this](const QString &e){ emit error(e); });
    connect(&mgr, &AddonManager::trackerListUpdated, this, &QmlAddonBridge::changed);
    connect(&mgr, &AddonManager::addonsChanged, this, &QmlAddonBridge::changed);
    connect(&mgr, &AddonManager::addonError, this, [this](const QString &e) {
        if (!m_configuring.isEmpty()) setConfig(m_configuring, m_configReady, e);
    });
    connect(&mgr, &AddonManager::configurePage, this, [this](const QString &url, const QString &page) {
        if (url != m_configuring) return;
        if (page.isEmpty()) { setConfig(url, false, tr_("addon_cfg_none").arg(nameOf(url))); return; }
        emit openPage(QUrl(page));
    });
    connect(&mgr, &AddonManager::addonReplaced, this, [this](const QString &old, const QString &) {
        if (old == m_configuring) dropConfig();
    });
    // Back from the browser: the link is on the clipboard, or it is not.
    if (qGuiApp)
        connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState s) {
            if (s == Qt::ApplicationActive) readClipboard();
        });
}

void QmlAddonBridge::setConfig(const QString &url, bool ready, const QString &error)
{
    m_configuring = url;
    m_configuringName = url.isEmpty() ? QString() : nameOf(url);
    m_configReady = ready;
    m_configError = error;
    emit configChanged();
}

QString QmlAddonBridge::nameOf(const QString &url)
{
    for (const auto &a : AddonManager::instance().addons())
        if (a.url == url) return a.name;
    return {};
}

void QmlAddonBridge::configure(const QString &url)
{
    setConfig(url, false);
    AddonManager::instance().askConfigurePage(url);
}

// Only while an addon is being set up, and only a link of that addon's site.
void QmlAddonBridge::readClipboard()
{
    if (m_configuring.isEmpty()) return;
    const bool ready = AddonParse::isConfiguredLink(QGuiApplication::clipboard()->text(), m_configuring);
    if (ready != m_configReady) setConfig(m_configuring, ready);
}

void QmlAddonBridge::useCopiedLink() { pasteLink(m_configuring); }

void QmlAddonBridge::pasteLink(const QString &url)
{
    if (url.isEmpty()) return;
    setConfig(url, m_configReady && url == m_configuring);
    AddonManager::instance().replaceAddon(url, QGuiApplication::clipboard()->text());
}

void QmlAddonBridge::copyLink(const QString &url)
{
    QGuiApplication::clipboard()->setText(url + QStringLiteral("/manifest.json"));
}

void QmlAddonBridge::dropConfig() { setConfig({}, false); }

void QmlAddonBridge::showFirst(const QString &url)
{
    AddonManager::instance().moveAddonFirst(AddonManager::instance().addonIndex(url));
}

void QmlAddonBridge::switchOff(const QString &url)
{
    AddonManager::instance().setAddonEnabled(AddonManager::instance().addonIndex(url), false);
}

// What the suggestions say of it, translated. An addon's own description comes in
// the one language its author wrote, and is kept for those that are not suggested.
static QString descKeyOf(const AddonManifest &a, const QList<CuratedAddon> &curated)
{
    for (const auto &c : curated)
        if (!c.url.isEmpty() && c.url == a.url) return c.descKey;
    for (const auto &c : curated)
        if (!c.id.isEmpty() && c.id == a.id) return c.descKey;
    return {};
}

static QString noteKeyOf(const QString &id, const QList<ProviderPreset> &catalog)
{
    for (const auto &p : catalog)
        if (p.provider.id == id) return p.noteKey;
    return {};
}

QVariantList QmlAddonBridge::installed() const
{
    QVariantList out;
    const auto curated = AddonManager::curatedCatalog();
    const auto list = AddonManager::instance().addons();
    for (const auto &a : list) {
        QVariantMap m;
        m["name"] = a.name;
        m["descKey"] = descKeyOf(a, curated);
        m["description"] = a.description;
        m["url"] = a.url;
        m["types"] = a.types.join(", ");
        m["enabled"] = a.enabled;
        out << m;
    }
    return out;
}

QVariantList QmlAddonBridge::suggested() const
{
    QVariantList out;
    for (const auto &s : AddonManager::curatedCatalog()) {
        QVariantMap m;
        m[QStringLiteral("name")] = s.name;
        m[QStringLiteral("descKey")] = s.descKey;
        m[QStringLiteral("description")] = s.description;
        m[QStringLiteral("url")] = s.url;
        m[QStringLiteral("configureUrl")] = s.configureUrl;
        m[QStringLiteral("lang")] = s.lang;
        m[QStringLiteral("needsConfig")] = s.needsConfig;
        m[QStringLiteral("needsDebrid")] = s.needsDebrid;
        m[QStringLiteral("seedDefault")] = s.seedDefault;
        m[QStringLiteral("alwaysOn")] = s.alwaysOn;
        const bool installed = (!s.url.isEmpty() && isInstalled(s.url))
                               || (!s.id.isEmpty() && [&]() {
                                      for (const auto &a : AddonManager::instance().addons())
                                          if (a.id == s.id) return true;
                                      return false;
                                  }());
        m[QStringLiteral("installed")] = installed;
        out << m;
    }
    return out;
}

bool QmlAddonBridge::autoTrackers() const { return AddonManager::instance().autoTrackersEnabled(); }
void QmlAddonBridge::setAutoTrackers(bool on) { AddonManager::instance().setAutoTrackersEnabled(on); emit changed(); }
int QmlAddonBridge::trackerCount() const { return AddonManager::instance().trackerList().size(); }
bool QmlAddonBridge::torrentSearchEnabled() const { return AddonManager::instance().torrentSearchEnabled(); }
void QmlAddonBridge::setTorrentSearchEnabled(bool on) { AddonManager::instance().setTorrentSearchEnabled(on); emit changed(); }
QString QmlAddonBridge::torrentSearchUrl() const { return AddonManager::instance().torrentSearchUrl(); }
void QmlAddonBridge::setTorrentSearchUrl(const QString &url) { AddonManager::instance().setTorrentSearchUrl(url); emit changed(); }

void QmlAddonBridge::addAddon(const QString &url) { if (!url.isEmpty()) AddonManager::instance().addAddon(url); }
void QmlAddonBridge::removeAddon(int index) { AddonManager::instance().removeAddon(index); }
void QmlAddonBridge::setEnabled(int index, bool on) { AddonManager::instance().setAddonEnabled(index, on); }
void QmlAddonBridge::refreshTrackers() { AddonManager::instance().fetchTrackerList(); }

bool QmlAddonBridge::isInstalled(const QString &url) const
{
    QString want = url.trimmed();
    while (want.endsWith(QLatin1Char('/')))
        want.chop(1);
    static const QString manifest = QStringLiteral("/manifest.json");
    if (want.endsWith(manifest, Qt::CaseInsensitive))
        want.chop(manifest.size());
    while (want.endsWith(QLatin1Char('/')))
        want.chop(1);

    const auto list = AddonManager::instance().addons();
    for (const auto &a : list)
        if (a.url == want) return true;
    return false;
}

QVariantList QmlAddonBridge::searchProviders() const
{
    QVariantList out;
    const auto list = AddonManager::instance().searchProviders();
    const auto catalog = AddonManager::providerCatalog();
    for (int i = 0; i < list.size(); ++i) {
        const auto &p = list[i];
        QVariantMap m;
        m["index"] = i;
        m["name"] = p.name;
        m["region"] = p.region.isEmpty() ? QStringLiteral("global") : p.region;
        m["enabled"] = p.enabled;
        m["builtIn"] = p.builtIn;
        m["noteKey"] = noteKeyOf(p.id, catalog);
        m["url"] = p.urlTemplate;
        m["editable"] = p.urlTemplate.contains(QLatin1String("API_KEY"))
                        || p.urlTemplate.contains(QLatin1String("127.0.0.1"))
                        || p.region == QLatin1String("self");
        out << m;
    }
    return out;
}

QVariantList QmlAddonBridge::sourceCatalog() const
{
    QSet<QString> have;
    for (const auto &p : AddonManager::instance().searchProviders()) have.insert(p.id);

    QVariantList out;
    for (const auto &preset : AddonManager::providerCatalog()) {
        if (have.contains(preset.provider.id)) continue;
        QVariantMap m;
        m["id"] = preset.provider.id;
        m["name"] = preset.provider.name;
        m["region"] = preset.provider.region;
        m["noteKey"] = preset.noteKey;
        m["needsConfig"] = preset.needsConfig;
        out << m;
    }
    return out;
}

void QmlAddonBridge::setSearchProviderEnabled(int index, bool on)
{
    AddonManager::instance().setSearchProviderEnabled(index, on);
    emit changed();
}

void QmlAddonBridge::removeSearchProvider(int index)
{
    AddonManager::instance().removeSearchProvider(index);
    emit changed();
}

void QmlAddonBridge::addCatalogSource(const QString &id)
{
    for (const auto &preset : AddonManager::providerCatalog()) {
        if (preset.provider.id != id) continue;
        SearchProvider p = preset.provider;
        p.enabled = !preset.needsConfig;
        AddonManager::instance().addSearchProvider(p);
        emit changed();
        return;
    }
}

void QmlAddonBridge::updateSearchProviderUrl(int index, const QString &url)
{
    AddonManager::instance().setSearchProviderUrl(index, url);
    emit changed();
}
