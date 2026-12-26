// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#ifndef QMLI18NBRIDGE_H
#define QMLI18NBRIDGE_H

#include "bridges/bridgecommon.h"

#include <QDateTime>

class QmlI18nBridge : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int language READ language WRITE setLanguage NOTIFY languageChanged)
    // the same language as a code ("pt") and a locale ("pt_BR"), so QML keeps no table of its own
    Q_PROPERTY(QString code READ code NOTIFY languageChanged)
    Q_PROPERTY(QString localeName READ localeName NOTIFY languageChanged)
public:
    explicit QmlI18nBridge(QObject *parent = nullptr) : QObject(parent) {}
    Q_INVOKABLE QString t(const QString &key) const { return tr_(key); }
    // A day in the app's language ("28 set. 2026"). Qt.formatDate in QML uses
    // the system's locale, so a Portuguese UI showed "28 Sep 2026".
    Q_INVOKABLE QString date(qint64 secsSinceEpoch) const {
        return Translator::instance().locale().toString(
            QDateTime::fromSecsSinceEpoch(secsSinceEpoch).date(), QStringLiteral("d MMM yyyy"));
    }
    int language() const { return static_cast<int>(Translator::instance().language()); }
    QString code() const { return Translator::instance().code(); }
    QString localeName() const { return Translator::instance().locale().name(); }
    // the code of language index i, for settings that store an index (contentLanguage)
    Q_INVOKABLE QString codeOf(int i) const {
        return i >= 0 && i < Translator::kLanguageCount
            ? Translator::codeOf(static_cast<Translator::Language>(i)) : code();
    }
    Q_INVOKABLE void setLanguage(int lang) {
        const Translator::Language l = Translator::fromIndex(lang);
        if (l == Translator::instance().language()) return;
        Translator::instance().setLanguage(l);
        QSettings().setValue("language", static_cast<int>(l));
        emit languageChanged();
    }
signals:
    void languageChanged();
};

#endif // QMLI18NBRIDGE_H
