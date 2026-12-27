// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#ifndef STREAMSERVER_H
#define STREAMSERVER_H

#include <QHash>
#include <QObject>
#include <QString>

#include <memory>

class IEngine;
class MediaGuard;
class QTcpServer;

// Local HTTP server (127.0.0.1, ephemeral port) that streams a torrent file
// with byte-range support: `GET /stream/<infoHash>/<fileIndex>`. Serves bytes
// straight off disk as pieces complete (download-while-watch), prioritizing the
// requested window so seeks land fast. Feeds the embedded PlayerWindow.
class StreamServer : public QObject
{
    Q_OBJECT
public:
    StreamServer(IEngine *session, MediaGuard *guard, QObject *parent = nullptr);
    ~StreamServer();

    bool start();              // listen on 127.0.0.1 with an ephemeral port
    void stop();
    bool isRunning() const;
    quint16 port() const { return m_port; }
    // A player (ours, or one the user opened) has a file of this torrent open now.
    bool isReading(const QString &infoHash) const { return m_readers->value(infoHash.toLower()) > 0; }

private:
    void onNewConnection();

    IEngine *m_session;
    MediaGuard *m_guard;
    QTcpServer *m_server = nullptr;
    quint16 m_port = 0;
    // open readers by info-hash; shared with the connections, which can go after this
    std::shared_ptr<QHash<QString, int>> m_readers = std::make_shared<QHash<QString, int>>();
};

#endif
