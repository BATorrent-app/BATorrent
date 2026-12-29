// SPDX-License-Identifier: MIT
// Isolated decoder: frames through a shared-memory slot, bytes fed to the child
// over the socket, a real MediaHost driving an IsolatedMediaPlayer, and a
// hostile child that must not get the UI to misbehave.

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLocalSocket>
#include <QMediaPlayer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <QVideoFrameFormat>
#include <QVideoSink>
#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>
#include <random>

#include "bridges/isolatedmediaplayer.h"
#include "httptestserver.h"
#include "ipc/ipcprotocol.h"
#include "ipc/mediafeed.h"
#include "ipc/mediaframe.h"
#include "ipc/mediahost.h"
#include "ipc/remotesource.h"
#include "ipc/sharedsegment.h"

using namespace media;

namespace {

QCoreApplication &app()
{
    static QCoreApplication *a = [] {
        QCoreApplication *inst = &httptest::ensureApp();
        // Homebrew Qt ships no ffmpeg backend; the dev build keeps one here.
        const QString dev = QStringLiteral(BAT_SOURCE_DIR "/dev-qt-plugins");
        if (QDir(dev).exists()) QCoreApplication::addLibraryPath(dev);
        return inst;
    }();
    return *a;
}

bool pumpUntil(const std::function<bool()> &done, int timeoutMs)
{
    QElapsedTimer t;
    t.start();
    while (!done() && t.elapsed() < timeoutMs)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return done();
}

QVideoFrame patternFrame(QVideoFrameFormat::PixelFormat pf, int w, int h)
{
    QVideoFrame f(QVideoFrameFormat(QSize(w, h), pf));
    REQUIRE(f.map(QVideoFrame::WriteOnly));
    for (int p = 0; p < f.planeCount(); ++p)
        for (int i = 0; i < f.mappedBytes(p); ++i) f.bits(p)[i] = uchar((i * 7 + p * 31) & 0xFF);
    f.unmap();
    return f;
}

// A 64x48, 25 fps, 2 s raw video: decodable by ffmpeg without any codec, and
// small enough to write by hand.
QString writeY4m(const QTemporaryDir &dir)
{
    const int w = 64, h = 48, frames = 50;
    QFile f(dir.filePath(QStringLiteral("clip.y4m")));
    REQUIRE(f.open(QIODevice::WriteOnly));
    f.write("YUV4MPEG2 W64 H48 F25:1 Ip A1:1 C420jpeg\n");
    for (int n = 0; n < frames; ++n) {
        f.write("FRAME\n");
        f.write(QByteArray(w * h, char(16 + (n * 4) % 200)));
        f.write(QByteArray(w * h / 2, char(128)));
    }
    return f.fileName();
}

// What the UI sent a fake child: method names with their args, in order.
struct Inbox {
    QByteArray buf;
    QList<QPair<QString, QByteArray>> requests;
    bool hello = false;
    void drain(QLocalSocket *s)
    {
        buf.append(s->readAll());
        ipc::drainFrames(buf, [this](ipc::Kind k, const QByteArray &p) {
            if (k != ipc::Kind::Request) return;
            QDataStream in(p);
            in.setVersion(ipc::kStreamVersion);
            quint32 id; QString method; QByteArray args;
            in >> id >> method >> args;
            requests.append({ method, args });
        });
    }
    int count(const QString &m) const
    {
        int n = 0;
        for (const auto &r : requests) n += r.first == m;
        return n;
    }
};

void sendEvent(QLocalSocket *s, const QString &name, const QByteArray &args)
{
    ipc::writeFrame(s, ipc::Kind::Event, encode(name, args));
    s->flush();
}

} // namespace

// -----------------------------------------------------------------------------
//  UNIT: the slot
// -----------------------------------------------------------------------------

TEST_CASE("a frame survives the trip through a slot", "[unit][media]")
{
    for (auto pf : { QVideoFrameFormat::Format_NV12, QVideoFrameFormat::Format_YUV420P,
                     QVideoFrameFormat::Format_BGRA8888 }) {
        QVideoFrame src = patternFrame(pf, 64, 48);
        src.setStartTime(40000);
        REQUIRE(src.map(QVideoFrame::ReadOnly));
        QByteArray slot(int(packedSize(src)), '\0');
        FrameHeader hdr;
        REQUIRE(pack(src, reinterpret_cast<uchar *>(slot.data()), slot.size(), hdr));

        QVideoFrame out = unpack(hdr, reinterpret_cast<const uchar *>(slot.constData()), slot.size());
        REQUIRE(out.isValid());
        CHECK(out.size() == QSize(64, 48));
        CHECK(out.pixelFormat() == pf);
        CHECK(out.startTime() == 40000);
        REQUIRE(out.map(QVideoFrame::ReadOnly));
        for (int p = 0; p < src.planeCount(); ++p) {
            const int rowBytes = std::min(src.bytesPerLine(p), out.bytesPerLine(p));
            const int rows = src.mappedBytes(p) / src.bytesPerLine(p);
            for (int r = 0; r < rows; ++r)
                CHECK(std::memcmp(src.bits(p) + r * src.bytesPerLine(p),
                                  out.bits(p) + r * out.bytesPerLine(p), size_t(rowBytes)) == 0);
        }
        out.unmap();
        src.unmap();
    }
}

TEST_CASE("pack refuses a slot too small for the frame", "[unit][media]")
{
    QVideoFrame src = patternFrame(QVideoFrameFormat::Format_NV12, 64, 48);
    REQUIRE(src.map(QVideoFrame::ReadOnly));
    QByteArray slot(int(packedSize(src)) - 1, '\0');
    FrameHeader hdr;
    CHECK_FALSE(pack(src, reinterpret_cast<uchar *>(slot.data()), slot.size(), hdr));
    src.unmap();
}

TEST_CASE("unpack treats the child's header as hostile", "[unit][media][security]")
{
    QVideoFrame src = patternFrame(QVideoFrameFormat::Format_NV12, 64, 48);
    REQUIRE(src.map(QVideoFrame::ReadOnly));
    QByteArray slot(int(packedSize(src)), '\0');
    FrameHeader good;
    REQUIRE(pack(src, reinterpret_cast<uchar *>(slot.data()), slot.size(), good));
    src.unmap();
    const auto *base = reinterpret_cast<const uchar *>(slot.constData());
    auto refused = [&](const FrameHeader &h) { return !unpack(h, base, slot.size()).isValid(); };

    REQUIRE_FALSE(refused(good));

    FrameHeader h = good;
    h.pixelFormat = int(QVideoFrameFormat::Format_Jpeg);  CHECK(refused(h));
    h = good; h.pixelFormat = 9999;                        CHECK(refused(h));
    h = good; h.width = 0;                                 CHECK(refused(h));
    h = good; h.height = kMaxDimension + 1;                CHECK(refused(h));
    h = good; h.planeCount = 0;                            CHECK(refused(h));
    h = good; h.planeCount = kMaxPlanes + 1;               CHECK(refused(h));
    h = good; h.planeCount = 1;                            CHECK(refused(h));   // NV12 has two
    h = good; h.planes[1].offset = slot.size();            CHECK(refused(h));
    h = good; h.planes[1].offset = -64;                    CHECK(refused(h));
    h = good; h.planes[0].bytes = std::numeric_limits<qint64>::max(); CHECK(refused(h));
    h = good; h.planes[0].stride = 0;                      CHECK(refused(h));
    h = good; h.planes[0].bytes = good.planes[0].bytes / 2; CHECK(refused(h));   // rows don't fit
    h = good; h.width = 4096; h.height = 4096;             CHECK(refused(h));    // bigger than its planes
    CHECK_FALSE(unpack(good, nullptr, slot.size()).isValid());
    CHECK_FALSE(unpack(good, base, 0).isValid());
}

// A frame whose luma is black (16) outside `picture` and lit inside it.
static QVideoFrame barredFrame(QVideoFrameFormat::PixelFormat pf, int w, int h, const QRect &picture)
{
    QVideoFrame f(QVideoFrameFormat(QSize(w, h), pf));
    REQUIRE(f.map(QVideoFrame::WriteOnly));
    const bool wide = pf == QVideoFrameFormat::Format_P010;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int v = picture.contains(x, y) ? 40 + (x * 3 + y) % 180 : 16;
            uchar *p = f.bits(0) + y * f.bytesPerLine(0) + x * (wide ? 2 : 1);
            if (wide) { p[0] = 0; p[1] = uchar(v); } else { p[0] = uchar(v); }
        }
    for (int p = 1; p < f.planeCount(); ++p) std::memset(f.bits(p), 0x80, size_t(f.mappedBytes(p)));
    f.unmap();
    return f;
}

// An ultrawide tester saw bars on all four sides: a 2.39:1 film in a 16:9
// file, fitted by its frame. The picture inside is found from its brightness.
TEST_CASE("the picture is found inside black bars baked into a frame", "[unit][media]")
{
    const QRect letterbox(0, 6, 64, 36);
    CHECK(pictureBox(barredFrame(QVideoFrameFormat::Format_NV12, 64, 48, letterbox)) == letterbox);
    CHECK(pictureBox(barredFrame(QVideoFrameFormat::Format_YUV420P, 64, 48, letterbox)) == letterbox);
    CHECK(pictureBox(barredFrame(QVideoFrameFormat::Format_P010, 64, 48, letterbox)) == letterbox);

    const QRect pillarbox(8, 0, 48, 48);
    CHECK(pictureBox(barredFrame(QVideoFrameFormat::Format_NV12, 64, 48, pillarbox)) == pillarbox);

    const QRect whole(0, 0, 64, 48);
    CHECK(pictureBox(barredFrame(QVideoFrameFormat::Format_NV12, 64, 48, whole)) == whole);

    // a lit speck in the bar (a channel logo) does not make the bar picture
    QVideoFrame speck = barredFrame(QVideoFrameFormat::Format_NV12, 640, 480, QRect(0, 60, 640, 360));
    REQUIRE(speck.map(QVideoFrame::ReadWrite));
    speck.bits(0)[10 * speck.bytesPerLine(0) + 300] = 235;
    speck.unmap();
    CHECK(pictureBox(speck) == QRect(0, 60, 640, 360));

    CHECK(pictureBox(barredFrame(QVideoFrameFormat::Format_NV12, 64, 48, QRect())).isEmpty());   // all black
    CHECK(pictureBox(patternFrame(QVideoFrameFormat::Format_BGRA8888, 64, 48)).isEmpty());        // not read
}

// -----------------------------------------------------------------------------
//  UNIT: RemoteSource, the child's only way to read a video
// -----------------------------------------------------------------------------

namespace {
// Answers a RemoteSource's requests from `file`, on the main thread, the way
// the socket would. Readers run on a worker thread like ffmpeg's demuxer.
struct Responder {
    RemoteSource *src;
    QByteArray file;
    std::atomic<int> asked{0};
    void hook()
    {
        QObject::connect(src, &RemoteSource::readRequested, src, [this](quint32 id, qint64 off, qint32 len) {
            ++asked;
            src->deliver(id, off, file.mid(int(off), len));
        }, Qt::QueuedConnection);
    }
};

QByteArray readOnWorker(RemoteSource *src, qint64 at, qint64 n)
{
    QByteArray out;
    std::atomic<bool> done{false};
    QThread *t = QThread::create([&] {
        src->seek(at);
        out = src->read(n);
        done = true;
    });
    t->start();
    pumpUntil([&] { return done.load(); }, 5000);
    t->wait();
    delete t;
    return out;
}
}

TEST_CASE("RemoteSource reads the UI's bytes from any thread", "[unit][media]")
{
    app();
    const QByteArray file = httptest::makePayload(3 * 1024 * 1024 + 123);
    RemoteSource src(file.size());
    Responder r{ &src, file };
    r.hook();

    CHECK(readOnWorker(&src, 0, 4096) == file.left(4096));
    CHECK(readOnWorker(&src, 2 * 1024 * 1024 + 5, 1000) == file.mid(2 * 1024 * 1024 + 5, 1000));
    const int before = r.asked;
    CHECK(readOnWorker(&src, 100, 50) == file.mid(100, 50));   // served from cache
    CHECK(r.asked == before);
    CHECK(readOnWorker(&src, file.size() - 10, 100) == file.right(10));
    CHECK(readOnWorker(&src, file.size(), 100).isEmpty());     // EOF
}

// One frame of a heavy 4K film can pass 7 MB, and ffmpeg reads it in one go:
// asked for whole, it was over the feed's limit and refused, and nothing played.
TEST_CASE("RemoteSource reads a frame larger than one request may be", "[unit][media]")
{
    app();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QByteArray body = httptest::makePayload(10 * 1024 * 1024);
    QFile f(dir.filePath(QStringLiteral("big.bin")));
    REQUIRE(f.open(QIODevice::WriteOnly));
    REQUIRE(f.write(body) == body.size());
    f.close();

    MediaFeed feed(QUrl::fromLocalFile(f.fileName()));
    RemoteSource src(body.size(), 5000);
    QObject::connect(&src, &RemoteSource::readRequested, &feed, &MediaFeed::request, Qt::QueuedConnection);
    QObject::connect(&feed, &MediaFeed::data, &src, &RemoteSource::deliver);
    QObject::connect(&feed, &MediaFeed::refused, &src, &RemoteSource::fail);
    feed.start();

    QByteArray got;
    std::atomic<bool> done{ false };
    QThread *reader = QThread::create([&] {
        while (got.size() < body.size()) {
            QByteArray part(body.size() - got.size(), '\0');
            const qint64 n = src.read(part.data(), part.size());
            if (n <= 0) break;
            got += part.left(n);
        }
        done = true;
    });
    reader->start();
    pumpUntil([&] { return done.load(); }, 8000);
    src.abort();
    reader->wait();
    delete reader;
    CHECK(got.size() == body.size());
    CHECK(got == body);
}

TEST_CASE("RemoteSource ignores answers it never asked for", "[unit][media][security]")
{
    app();
    RemoteSource src(1000, 300);
    src.deliver(1, 0, QByteArray(10, 'x'));        // no such request
    QByteArray got = "untouched";
    QThread *t = QThread::create([&] { got = src.read(10); });
    QSignalSpy asked(&src, &RemoteSource::readRequested);
    t->start();
    REQUIRE(pumpUntil([&] { return asked.count() == 1; }, 2000));
    const quint32 id = asked.first().at(0).toUInt();
    src.deliver(id, 7, QByteArray(10, 'x'));       // wrong offset
    src.deliver(id, 0, QByteArray(5000, 'x'));     // longer than asked and than the file
    t->wait();
    delete t;
    CHECK(got.isEmpty());                          // timed out: nothing bogus was taken
}

TEST_CASE("aborting a RemoteSource frees a blocked reader at once", "[unit][media]")
{
    app();
    RemoteSource src(1000, 60000);
    std::atomic<bool> done{false};
    QThread *t = QThread::create([&] { src.read(10); done = true; });
    t->start();
    QThread::msleep(100);
    REQUIRE_FALSE(done.load());
    src.abort();
    REQUIRE(t->wait(2000));
    delete t;
    CHECK(done.load());
}

// -----------------------------------------------------------------------------
//  UNIT: MediaFeed, the UI answering the child
// -----------------------------------------------------------------------------

TEST_CASE("MediaFeed serves a file and refuses what is out of bounds", "[unit][media][security]")
{
    app();
    QTemporaryDir dir;
    const QByteArray body = httptest::makePayload(200000);
    QFile f(dir.filePath("v.mkv"));
    REQUIRE(f.open(QIODevice::WriteOnly));
    f.write(body);
    f.close();

    MediaFeed feed(QUrl::fromLocalFile(f.fileName()));
    QSignalSpy ready(&feed, &MediaFeed::ready), data(&feed, &MediaFeed::data), refused(&feed, &MediaFeed::refused);
    feed.start();
    REQUIRE(ready.count() == 1);
    CHECK(ready.first().at(0).toLongLong() == body.size());

    feed.request(1, 1000, 500);
    REQUIRE(data.count() == 1);
    CHECK(data.first().at(2).toByteArray() == body.mid(1000, 500));
    feed.request(2, body.size() - 10, 500);
    CHECK(data.last().at(2).toByteArray() == body.right(10));     // clipped to the file

    feed.request(3, -1, 10);
    feed.request(4, body.size(), 10);
    feed.request(5, 0, 0);
    feed.request(6, 0, MediaFeed::kMaxRequest + 1);
    CHECK(refused.count() == 4);
}

TEST_CASE("MediaFeed only talks to the local stream server", "[unit][media][security]")
{
    app();
    for (const char *u : { "http://example.com/stream/x/0", "https://127.0.0.1/stream/x/0", "ftp://127.0.0.1/x" }) {
        MediaFeed feed{ QUrl(QString::fromLatin1(u)) };
        QSignalSpy failed(&feed, &MediaFeed::failed);
        feed.start();
        CHECK(failed.count() == 1);
    }
}

TEST_CASE("MediaFeed streams ranges over HTTP and follows a seek", "[integration][media]")
{
    app();
    const QByteArray body = httptest::makePayload(6 * 1024 * 1024);
    httptest::RangeServer server(body);
    REQUIRE(server.listen(QHostAddress::LocalHost));
    MediaFeed feed(server.url());
    QSignalSpy ready(&feed, &MediaFeed::ready), data(&feed, &MediaFeed::data);
    feed.start();
    REQUIRE(pumpUntil([&] { return ready.count() == 1; }, 5000));
    CHECK(ready.first().at(0).toLongLong() == body.size());

    feed.request(1, 0, 256 * 1024);
    REQUIRE(pumpUntil([&] { return data.count() == 1; }, 5000));
    const QByteArray first = data.first().at(2).toByteArray();
    CHECK(first == body.left(first.size()));

    feed.request(2, 5 * 1024 * 1024, 100 * 1024);   // far ahead: a new range request
    REQUIRE(pumpUntil([&] { return data.count() == 2; }, 5000));
    CHECK(data.last().at(1).toLongLong() == 5 * 1024 * 1024);
    const QByteArray far = data.last().at(2).toByteArray();
    CHECK(far == body.mid(5 * 1024 * 1024, far.size()));
}

TEST_CASE("MediaFeed keeps a sequential reader fed past its read-ahead window", "[unit][media]")
{
    app();
    const QByteArray body = httptest::makePayload(40 * 1024 * 1024);
    httptest::RangeServer server(body);
    REQUIRE(server.listen(QHostAddress::LocalHost));
    MediaFeed feed(server.url());
    QSignalSpy ready(&feed, &MediaFeed::ready);
    feed.start();
    REQUIRE(pumpUntil([&] { return ready.count() == 1; }, 5000));

    // The way a demuxer reads: each request starts where the last answer ended.
    QByteArray got;
    QObject::connect(&feed, &MediaFeed::data, [&](quint32, qint64 offset, const QByteArray &bytes) {
        CHECK(offset == got.size());
        got += bytes;
    });
    quint32 id = 1;
    while (got.size() < body.size()) {
        const int before = got.size();
        feed.request(id++, got.size(), 1024 * 1024);
        if (!pumpUntil([&] { return got.size() > before; }, 5000)) break;
    }
    CHECK(got.size() == body.size());
    CHECK(got == body);
}

// Skipping forward landed 1.2 MB past a full window: the feed waited for those
// bytes with no room to take them, and the picture froze for good.
TEST_CASE("MediaFeed answers a skip that lands just past its full window", "[unit][media]")
{
    app();
    constexpr int kMb = 1024 * 1024;
    const QByteArray body = httptest::makePayload(40 * kMb);
    httptest::RangeServer server(body);
    REQUIRE(server.listen(QHostAddress::LocalHost));

    // inside the window's last bytes, just past it, and at the reach of a wait
    for (const int skip : { 16 * kMb - 10 * 1024, 16 * kMb, 16 * kMb + 1185695, 20 * kMb - 1 }) {
        INFO("skip to " << skip);
        MediaFeed feed(server.url());
        QSignalSpy ready(&feed, &MediaFeed::ready), data(&feed, &MediaFeed::data);
        feed.start();
        REQUIRE(pumpUntil([&] { return ready.count() == 1; }, 5000));
        feed.request(1, 0, 64 * 1024);
        REQUIRE(pumpUntil([&] { return data.count() == 1; }, 5000));
        pumpUntil([] { return false; }, 700);   // the window fills while the film plays

        feed.request(2, skip, kMb);
        REQUIRE(pumpUntil([&] { return data.count() == 2; }, 4000));
        CHECK(data.at(1).at(1).toLongLong() == skip);
        const QByteArray got = data.at(1).at(2).toByteArray();
        CHECK(got == body.mid(skip, got.size()));
    }
}

// Whatever the order of skips, every one is answered with the right bytes.
TEST_CASE("MediaFeed never leaves a skip unanswered", "[unit][media]")
{
    app();
    const QByteArray body = httptest::makePayload(48 * 1024 * 1024);
    httptest::RangeServer server(body);
    REQUIRE(server.listen(QHostAddress::LocalHost));
    MediaFeed feed(server.url());
    QSignalSpy ready(&feed, &MediaFeed::ready), data(&feed, &MediaFeed::data);
    feed.start();
    REQUIRE(pumpUntil([&] { return ready.count() == 1; }, 5000));

    std::minstd_rand rng(5);
    qint64 at = 0;
    for (quint32 id = 1; id <= 60; ++id) {
        // mostly forward by up to 24 MB, as someone skipping does, sometimes back
        const qint64 jump = qint64(rng() % (24 * 1024 * 1024));
        at = id % 4 == 0 ? std::max<qint64>(0, at - jump) : (at + jump) % (body.size() - 1024);
        INFO("request " << id << " at " << at);
        data.clear();
        feed.request(id, at, 1024 * 1024);
        REQUIRE(pumpUntil([&] { return data.count() == 1; }, 4000));
        const QByteArray got = data.at(0).at(2).toByteArray();
        REQUIRE(data.at(0).at(1).toLongLong() == at);
        REQUIRE(got == body.mid(at, got.size()));
        if (id % 5 == 0) pumpUntil([] { return false; }, 150);
    }
}

TEST_CASE("MediaFeed refuses bytes from a server that ignored the range", "[unit][media][security]")
{
    app();
    const QByteArray body = httptest::makePayload(1024 * 1024);
    httptest::RangeServer server(body);
    server.ignoreRanges = true;
    REQUIRE(server.listen(QHostAddress::LocalHost));
    MediaFeed feed(server.url());
    QSignalSpy ready(&feed, &MediaFeed::ready), data(&feed, &MediaFeed::data), refused(&feed, &MediaFeed::refused);
    feed.start();
    REQUIRE(pumpUntil([&] { return ready.count() == 1; }, 5000));
    feed.request(1, 500000, 1000);
    REQUIRE(pumpUntil([&] { return refused.count() == 1; }, 5000));
    CHECK(data.isEmpty());   // byte 0 offered as byte 500000 would be a lie

    feed.request(2, 0, 1000);   // from the start a plain 200 is the truth
    REQUIRE(pumpUntil([&] { return data.count() == 1; }, 5000));
    CHECK(data.first().at(2).toByteArray() == body.left(1000));
}

// -----------------------------------------------------------------------------
//  INTEGRATION: a real host decoding bytes it never reads itself
// -----------------------------------------------------------------------------

TEST_CASE("an isolated player shows frames decoded from bytes it fed",
          "[integration][slow][media]")
{
    app();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString clip = writeY4m(dir);

    IsolatedMediaPlayer player;
    QVideoSink sink;
    int frames = 0;
    QObject::connect(&sink, &QVideoSink::videoFrameChanged, [&](const QVideoFrame &f) {
        if (f.isValid()) ++frames;
    });
    player.setVideoOutput(&sink);
    const QString name = player.listenWithoutChild();
    REQUIRE_FALSE(name.isEmpty());
    auto host = std::make_unique<MediaHost>(name);
    REQUIRE(host->start());
    player.setSource(QUrl::fromLocalFile(clip));
    player.play();

    pumpUntil([&] { return frames >= 5 || player.error() != QMediaPlayer::NoError; }, 8000);
    if (frames == 0 && player.error() != QMediaPlayer::NoError)
        SKIP("no Qt multimedia backend that reads y4m here: " << player.errorString().toStdString());
    REQUIRE(frames >= 5);
    CHECK(sink.videoFrame().size() == QSize(64, 48));
    CHECK(player.hasVideo());
    CHECK(player.duration() > 0);

    SECTION("pause and seek round-trip") {
        player.pause();
        REQUIRE(pumpUntil([&] { return player.playbackState() == QMediaPlayer::PausedState; }, 3000));
        player.setPosition(1000);
        CHECK(pumpUntil([&] { return std::abs(player.position() - 1000) < 200; }, 3000));
    }

    SECTION("a decoder that dies leaves an error, not a crash") {
        QSignalSpy crashed(&player, &IsolatedMediaPlayer::decoderCrashed);
        host.reset();
        REQUIRE(pumpUntil([&] { return crashed.count() == 1; }, 3000));
        CHECK(player.error() == QMediaPlayer::ResourceError);
        CHECK(player.mediaStatus() == QMediaPlayer::InvalidMedia);
    }
}

// The bars a release bakes in are left out of what the player sizes to fit.
TEST_CASE("an isolated player reports where the picture sits inside baked bars",
          "[integration][slow][media]")
{
    app();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    // 64x48 with 6 black rows above and below: a wide film in a 4:3 frame
    QFile f(dir.filePath(QStringLiteral("bars.y4m")));
    REQUIRE(f.open(QIODevice::WriteOnly));
    f.write("YUV4MPEG2 W64 H48 F25:1 Ip A1:1 C420jpeg\n");
    for (int n = 0; n < 50; ++n) {
        f.write("FRAME\n");
        QByteArray luma(64 * 48, char(16));
        for (int y = 6; y < 42; ++y)
            for (int x = 0; x < 64; ++x) luma[y * 64 + x] = char(60 + (x + y + n) % 150);
        f.write(luma);
        f.write(QByteArray(64 * 48 / 2, char(128)));
    }
    f.close();

    IsolatedMediaPlayer player;
    player.setPictureEveryMs(0);
    QVideoSink sink;
    player.setVideoOutput(&sink);
    const QString name = player.listenWithoutChild();
    REQUIRE_FALSE(name.isEmpty());
    auto host = std::make_unique<MediaHost>(name);
    REQUIRE(host->start());
    CHECK(player.pictureRect() == QRectF(0, 0, 1, 1));
    player.setSource(QUrl::fromLocalFile(f.fileName()));
    player.play();

    const QRectF want(0, 6.0 / 48, 1, 36.0 / 48);
    auto near = [&] {
        const QRectF r = player.pictureRect();
        return std::abs(r.top() - want.top()) < 0.01 && std::abs(r.bottom() - want.bottom()) < 0.01
               && r.left() == 0 && r.right() == 1;
    };
    pumpUntil([&] { return near() || player.error() != QMediaPlayer::NoError; }, 8000);
    if (!sink.videoFrame().isValid() && player.error() != QMediaPlayer::NoError)
        SKIP("no Qt multimedia backend that reads y4m here: " << player.errorString().toStdString());
    CHECK(near());

    // another file starts from the whole frame again
    player.setSource(QUrl(QStringLiteral("file:///other.mkv")));
    CHECK(player.pictureRect() == QRectF(0, 0, 1, 1));
}

// Found driving a stream: its size is learned asynchronously, so "play" (and
// a resume seek) left before "open" and the child dropped them on the floor.
TEST_CASE("play and seek asked before a stream opens still reach the child", "[integration][media]")
{
    app();
    httptest::RangeServer server(httptest::makePayload(1024 * 1024));
    REQUIRE(server.listen(QHostAddress::LocalHost));
    IsolatedMediaPlayer player;
    const QString name = player.listenWithoutChild();
    QLocalSocket child;
    child.connectToServer(name);
    REQUIRE(child.waitForConnected(3000));
    ipc::writeFrame(&child, ipc::Kind::Hello, {});
    child.flush();
    Inbox inbox;
    QObject::connect(&child, &QLocalSocket::readyRead, [&] { inbox.drain(&child); });

    player.setSource(server.url());
    player.setPosition(5000);
    player.play();
    REQUIRE(pumpUntil([&] { return inbox.count("play") == 1; }, 5000));

    QStringList order;
    for (const auto &r : inbox.requests)
        if (r.first == "open" || r.first == "seek" || r.first == "play") order << r.first;
    CHECK(order == QStringList{ "open", "seek", "play" });
}

// -----------------------------------------------------------------------------
//  SECURITY: a child that has been taken over
// -----------------------------------------------------------------------------

TEST_CASE("a hostile child cannot push the UI out of bounds", "[integration][media][security]")
{
    app();
    QTemporaryDir dir;
    const QByteArray body = httptest::makePayload(100000);
    QFile f(dir.filePath("v.mkv"));
    REQUIRE(f.open(QIODevice::WriteOnly));
    f.write(body);
    f.close();

    IsolatedMediaPlayer player;
    QVideoSink sink;
    player.setVideoOutput(&sink);
    const QString name = player.listenWithoutChild();
    QLocalSocket evil;
    evil.connectToServer(name);
    REQUIRE(evil.waitForConnected(3000));
    ipc::writeFrame(&evil, ipc::Kind::Hello, {});
    evil.flush();
    Inbox inbox;
    QObject::connect(&evil, &QLocalSocket::readyRead, [&] { inbox.drain(&evil); });

    player.setSource(QUrl::fromLocalFile(f.fileName()));
    REQUIRE(pumpUntil([&] { return inbox.count("open") == 1; }, 3000));

    // Reads the child has no business making.
    sendEvent(&evil, "read", encode(qint32(1), quint32(1), qint64(-5), qint32(100)));
    sendEvent(&evil, "read", encode(qint32(1), quint32(2), qint64(body.size()), qint32(100)));
    sendEvent(&evil, "read", encode(qint32(1), quint32(3), qint64(0), qint32(100 * 1024 * 1024)));
    sendEvent(&evil, "read", encode(qint32(99), quint32(4), qint64(0), qint32(100)));   // stale source
    sendEvent(&evil, "read", encode(qint32(1), quint32(5), qint64(10), qint32(20)));    // fine
    // A ring big enough to pin the machine's memory, and a nonsense one.
    sendEvent(&evil, "needRing", encode(qint64(1) << 40));
    sendEvent(&evil, "needRing", encode(qint64(-1)));

    State s;
    s.playbackState = 77; s.mediaStatus = -5; s.error = 1234;
    s.duration = -1; s.position = -9; s.playbackRate = 1e9;
    s.errorString = QString(100000, QLatin1Char('x'));
    sendEvent(&evil, "state", encode(s));
    Tracks t;
    for (int i = 0; i < 500; ++i) t.audio.append({ 99999, QString(10000, QLatin1Char('t')) });
    t.activeAudio = 400;
    sendEvent(&evil, "tracks", encode(t));
    FrameHeader hdr;
    hdr.slot = 99; hdr.pixelFormat = int(QVideoFrameFormat::Format_NV12); hdr.width = 64; hdr.height = 48;
    sendEvent(&evil, "frame", encode(qint32(1), hdr));                                  // no ring at all
    sendEvent(&evil, "sub", encode(QString(1000000, QLatin1Char('s'))));
    sendEvent(&evil, "nonsense", QByteArray(64, '\xff'));
    ipc::writeFrame(&evil, ipc::Kind::Event, QByteArray("\xff\xff\xff\xff garbage", 13));
    evil.flush();

    REQUIRE(pumpUntil([&] { return inbox.count("data") + inbox.count("dataError") >= 4; }, 3000));
    QCoreApplication::processEvents(QEventLoop::AllEvents, 100);

    CHECK(inbox.count("data") == 1);                  // only the honest read
    CHECK(inbox.count("dataError") == 3);
    CHECK(inbox.count("ring") == 0);
    for (const auto &r : inbox.requests) {
        if (r.first != "data") continue;
        QDataStream in(r.second);
        in.setVersion(ipc::kStreamVersion);
        qint32 gen; quint32 id; qint64 offset; QByteArray bytes;
        in >> gen >> id >> offset >> bytes;
        CHECK(id == 5);
        CHECK(bytes == body.mid(10, 20));
    }
    CHECK(player.playbackState() <= int(QMediaPlayer::PausedState));
    CHECK(player.mediaStatus() == int(QMediaPlayer::NoMedia));
    CHECK(player.errorString().size() <= 4096);
    CHECK(player.duration() == 0);
    CHECK(player.playbackRate() == 1.0);
    CHECK(player.audioTracks().size() == 64);
    CHECK(player.activeAudioTrack() == -1);
    CHECK(sink.subtitleText().size() <= 4096);
    CHECK_FALSE(sink.videoFrame().isValid());
}

// A tester's films played sound over a black screen: the video's frames never
// reached the window. Sound moving on with no picture now gets a decoder that
// decodes in software, and if that shows nothing either, the player says so.
TEST_CASE("sound with no picture tries software decoding, then says so", "[integration][media]")
{
    app();
    IsolatedMediaPlayer player;
    player.setNoPictureAfterMs(300);
    const QString name = player.listenWithoutChild();
    QLocalSocket child;
    child.connectToServer(name);
    REQUIRE(child.waitForConnected(3000));
    ipc::writeFrame(&child, ipc::Kind::Hello, {});
    child.flush();
    QSignalSpy software(&player, &IsolatedMediaPlayer::softwareDecodingStarted);
    QSignalSpy noPicture(&player, &IsolatedMediaPlayer::noPictureChanged);

    // the child plays a file with video; the clock runs and no frame comes
    auto playFor = [&](qint64 from, int steps) {
        for (int i = 0; i < steps; ++i) {
            media::State s;
            s.playbackState = QMediaPlayer::PlayingState;
            s.mediaStatus = QMediaPlayer::BufferedMedia;
            s.hasVideo = true;
            s.duration = 600000;
            s.position = from + i * 100;
            sendEvent(&child, "state", encode(s));
            pumpUntil([] { return false; }, 60);
        }
    };
    playFor(0, 12);
    REQUIRE(software.count() == 1);
    CHECK(player.softwareDecoding());
    CHECK_FALSE(player.noPicture());

    playFor(5000, 12);
    REQUIRE(noPicture.count() == 1);
    CHECK(player.noPicture());

    // a file with no video, or another file, is not "no picture"
    player.setSource(QUrl(QStringLiteral("file:///other.mkv")));
    CHECK_FALSE(player.noPicture());
    CHECK_FALSE(player.softwareDecoding());
}

// With a game using the GPU, most frames of a film were lost on the way back
// from the hardware decoder and the picture stuttered.
TEST_CASE("a decoder losing many frames is replaced by software decoding", "[integration][media]")
{
    app();
    IsolatedMediaPlayer player;
    QVideoSink sink;
    player.setVideoOutput(&sink);
    const QString name = player.listenWithoutChild();
    QTemporaryDir dir;
    player.setSource(QUrl::fromLocalFile(writeY4m(dir)));
    QLocalSocket child;
    child.connectToServer(name);
    REQUIRE(child.waitForConnected(3000));
    ipc::writeFrame(&child, ipc::Kind::Hello, {});
    child.flush();
    QSignalSpy software(&player, &IsolatedMediaPlayer::softwareDecodingStarted);
    Inbox inbox;
    auto settle = [&] { pumpUntil([&] { inbox.drain(&child); return false; }, 60); };

    // the generation the UI gave this file, and a frame of the size it plays
    REQUIRE(pumpUntil([&] { inbox.drain(&child); return inbox.count("open") == 1; }, 3000));
    qint32 gen = 0;
    for (const auto &r : inbox.requests)
        if (r.first == QLatin1String("open")) { QDataStream in(r.second); in.setVersion(ipc::kStreamVersion); in >> gen; }

    std::unique_ptr<SharedSegment> ring;   // only grows: the 4K frame's fits the next
    qint32 ringGen = 0;
    qint64 bytes = 0;
    auto showFrame = [&](int w, int h) {
        QVideoFrame f = patternFrame(QVideoFrameFormat::Format_NV12, w, h);
        REQUIRE(f.map(QVideoFrame::ReadOnly));
        if (!ring) {
            sendEvent(&child, "needRing", encode(packedSize(f)));
            REQUIRE(pumpUntil([&] { inbox.drain(&child); return inbox.count("ring") == 1; }, 3000));
            QString token;
            for (const auto &r : inbox.requests)
                if (r.first == QLatin1String("ring")) { QDataStream in(r.second); in.setVersion(ipc::kStreamVersion); in >> ringGen >> bytes >> token; }
            ring = SharedSegment::openWritable(token);
            REQUIRE(ring);
        }
        FrameHeader hdr;
        REQUIRE(pack(f, ring->data(), bytes, hdr));
        f.unmap();
        hdr.slot = 0;
        sendEvent(&child, "frame", encode(ringGen, hdr));
        REQUIRE(pumpUntil([&] { inbox.drain(&child); return sink.videoFrame().size() == QSize(w, h); }, 3000));
    };
    auto state = [&](int playback) {
        media::State s;
        s.playbackState = playback;
        s.mediaStatus = QMediaPlayer::BufferedMedia;
        s.hasVideo = true;
        s.duration = 600000;
        sendEvent(&child, "state", encode(s));
        settle();
    };
    auto pace = [&](qint32 g, qint32 sent, qint32 dropped) {
        sendEvent(&child, "pace", encode(g, sent, dropped));
        settle();
    };

    // 4K stays on the hardware decoder: software can be slower there
    showFrame(3840, 2160);
    state(QMediaPlayer::PlayingState);
    pace(gen, 40, 80);
    CHECK(software.count() == 0);

    showFrame(1440, 1080);
    pace(gen, 110, 10);        // a hiccup
    pace(gen, 118, 0);
    pace(gen - 1, 40, 80);     // about another file
    pace(gen, -5, 80);         // nonsense
    state(QMediaPlayer::PausedState);
    pace(gen, 40, 80);
    CHECK(software.count() == 0);
    CHECK_FALSE(player.softwareDecoding());

    state(QMediaPlayer::PlayingState);
    pace(gen, 18, 62);
    REQUIRE(software.count() == 1);
    CHECK(player.softwareDecoding());
    pace(gen, 18, 62);         // already in software: not again
    CHECK(software.count() == 1);
}

// A tester's screen went dark in the middle of a film: nothing asked the
// system to keep it on while a video played.
TEST_CASE("a playing video keeps the screen on and nothing else does", "[integration][media]")
{
    app();
    IsolatedMediaPlayer player;
    const QString name = player.listenWithoutChild();
    QLocalSocket child;
    child.connectToServer(name);
    REQUIRE(child.waitForConnected(3000));
    ipc::writeFrame(&child, ipc::Kind::Hello, {});
    child.flush();

    auto state = [&](int playback, bool video) {
        media::State s;
        s.playbackState = playback;
        s.mediaStatus = QMediaPlayer::BufferedMedia;
        s.hasVideo = video;
        s.duration = 600000;
        sendEvent(&child, "state", encode(s));
    };

    CHECK_FALSE(player.holdsScreen());
    state(QMediaPlayer::PlayingState, true);
    REQUIRE(pumpUntil([&] { return player.holdsScreen(); }, 3000));

    state(QMediaPlayer::PausedState, true);
    REQUIRE(pumpUntil([&] { return !player.holdsScreen(); }, 3000));

    state(QMediaPlayer::PlayingState, true);
    REQUIRE(pumpUntil([&] { return player.holdsScreen(); }, 3000));
    state(QMediaPlayer::PlayingState, false);   // music alone lets the screen sleep
    REQUIRE(pumpUntil([&] { return !player.holdsScreen(); }, 3000));

    state(QMediaPlayer::PlayingState, true);
    REQUIRE(pumpUntil([&] { return player.holdsScreen(); }, 3000));
    child.abort();                              // a decoder that dies lets go too
    CHECK(pumpUntil([&] { return !player.holdsScreen(); }, 3000));
}
