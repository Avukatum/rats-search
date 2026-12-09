#include "librats/bittorrent/client.h"
#include "librats/bittorrent/peer_list.h"
#include "librats/core/socket.h"

#include <QtTest/QtTest>
#include <chrono>

using namespace librats;
using namespace librats::bittorrent;

namespace {
struct LocalSocket {
    socket_t fd;
    ~LocalSocket() { if (is_valid_socket(fd)) close_socket(fd); }
};
constexpr const char* kMagnet = "magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567";
}

class TestV19Tcp : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(init_socket_library()); }
    void cleanupTestCase() { cleanup_socket_library(); }

    void localPressureDoesNotPenalizePeer()
    {
        PeerList list;
        QVERIFY(list.add("127.0.0.1", 6881, PeerSource::Dht));
        auto now = PeerList::Clock::time_point{} + std::chrono::hours(24);
        for (unsigned i = 0; i < PeerList::kMaxFails + 2; ++i) {
            auto batch = list.connect_candidates(1, now);
            QCOMPARE(batch.size(), std::size_t(1));
            QVERIFY(batch.front().prefer_encrypted);
            list.on_connect_deferred(batch.front().ip, batch.front().port, now);
            QVERIFY(list.connect_candidates(1, now + std::chrono::seconds(1)).empty());
            now += std::chrono::seconds(2);
        }
        auto batch = list.connect_candidates(1, now);
        QCOMPARE(batch.size(), std::size_t(1));
        list.on_connect_failed(batch.front().ip, batch.front().port, now);
        QVERIFY(list.connect_candidates(1, now + std::chrono::seconds(119)).empty());
        QCOMPARE(list.connect_candidates(1, now + std::chrono::seconds(120)).size(), std::size_t(1));
    }

    void removedOwnerImmediatelyReclaimsPending()
    {
        LocalSocket server{create_tcp_server(0, 8, "127.0.0.1", AddressFamily::IPv4)};
        QVERIFY(is_valid_socket(server.fd));
        const int port = get_bound_port(server.fd);
        QVERIFY(port > 0);
        Client::Config cfg{};
        cfg.listen_port = 0;
        cfg.enable_incoming_utp = false;
        cfg.enable_outgoing_utp = false;
        cfg.out_enc_policy = EncPolicy::Disabled;
        cfg.connect_timeout = std::chrono::milliseconds(100);
        Client client(cfg);
        client.open();
        const auto handlers = client.reactor().diagnostic_handlers();
        auto* torrent = client.add_metadata_magnet(kMagnet, false);
        QVERIFY(torrent);
        const auto hash = torrent->info_hash();
        const auto oldToken = torrent->lifetime_token().lock();
        PeerList::Endpoint peer{"127.0.0.1", static_cast<std::uint16_t>(port), false, false};
        // Dial synchronously on the test-owned reactor, before any poll dispatch.
        client.connect_peer(*torrent, peer);
        QCOMPARE(client.num_pending_connects(), std::size_t(1));
        QCOMPARE(client.reactor().diagnostic_handlers(), handlers + 1);
        client.remove_torrent(hash);
        QCOMPARE(client.num_pending_connects(), std::size_t(0));
        QCOMPARE(client.reactor().diagnostic_handlers(), handlers);
        QVERIFY(!oldToken->load());
        auto* replacement = client.add_metadata_magnet(kMagnet, false);
        QVERIFY(replacement);
        QVERIFY(replacement->lifetime_token().lock() != oldToken);
        client.connect_peer(*replacement, peer);
        QCOMPARE(client.num_pending_connects(), std::size_t(1));
        // Let the new connect resolve, then pass the old attempt's deadline.
        for (int i = 0; i < 100 && client.num_pending_connects(); ++i)
            client.reactor().run_one(5);
        QCOMPARE(client.num_pending_connects(), std::size_t(0));
        QTest::qSleep(150);
        client.reactor().run_one(0);
        QCOMPARE(client.num_pending_connects(), std::size_t(0));
        QVERIFY(client.get_torrent(hash) == replacement);
        client.remove_torrent(hash);
        QCOMPARE(client.reactor().diagnostic_handlers(), handlers);
        client.stop();
        QCOMPARE(client.num_pending_connects(), std::size_t(0));
        QCOMPARE(client.reactor().diagnostic_handlers(), std::size_t(0));
    }

    void duplicateRegistrationPreservesOriginal()
    {
        LocalSocket server{create_tcp_server(0, 8, "127.0.0.1", AddressFamily::IPv4)};
        QVERIFY(is_valid_socket(server.fd));
        const int port = get_bound_port(server.fd);
        QVERIFY(port > 0);
        Reactor reactor;
        int original = 0, replacement = 0;
        QVERIFY(reactor.add(server.fd, PollIn, [&](std::uint32_t) { ++original; }));
        QVERIFY(!reactor.add(server.fd, PollIn, [&](std::uint32_t) { ++replacement; }));
        LocalSocket dial{tcp_connect_start("127.0.0.1", port)};
        QVERIFY(is_valid_socket(dial.fd));
        for (int i = 0; i < 100 && !original; ++i) reactor.run_one(5);
        QVERIFY(original > 0);
        QCOMPARE(replacement, 0);
        reactor.remove(server.fd);
        QCOMPARE(reactor.diagnostic_handlers(), std::size_t(0));
    }
};

QTEST_APPLESS_MAIN(TestV19Tcp)
#include "test_v19_tcp.moc"
