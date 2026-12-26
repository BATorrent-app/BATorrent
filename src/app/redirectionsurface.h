// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#ifndef BATORRENT_REDIRECTIONSURFACE_H
#define BATORRENT_REDIRECTIONSURFACE_H

#include <QByteArray>
#include <QString>
#include <QtGlobal>

// QT_QPA_DISABLE_REDIRECTION_SURFACE takes away the surface GDI paints on, for
// every window created while it is set. Only Direct3D windows still show
// anything: a QMessageBox or a software-rendered window comes up blank.
namespace RedirectionSurface {

inline constexpr char kEnv[] = "QT_QPA_DISABLE_REDIRECTION_SURFACE";

// `api`: the graphicsApi preference, empty for Qt's default (Direct3D).
inline bool canDisableFor(const QString &api)
{
    return api != QLatin1String("opengl") && api != QLatin1String("software");
}

// Hold one while a widget dialog opens. Qt reads the variable per window.
class KeepForDialog
{
public:
    KeepForDialog() : m_wasSet(qEnvironmentVariableIsSet(kEnv)), m_value(qgetenv(kEnv))
    {
        qunsetenv(kEnv);
    }
    ~KeepForDialog()
    {
        if (m_wasSet) qputenv(kEnv, m_value);
    }
    Q_DISABLE_COPY_MOVE(KeepForDialog)

private:
    bool m_wasSet;
    QByteArray m_value;
};

} // namespace RedirectionSurface

#endif
