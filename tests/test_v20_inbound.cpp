#include "librats/bittorrent/inbound_diagnostics.h"
#include "librats/bittorrent/extensions.h"
#include <QtTest>
using namespace librats::bittorrent;
using namespace std::chrono;
class TestV20Inbound : public QObject {
    Q_OBJECT
private slots:
    void metadataHandshakePort() {
        const auto metadata = ext::encode_handshake(0,0);
        const std::string wire(metadata.begin(),metadata.end());
        QVERIFY(wire.find("1:p")==std::string::npos);
        auto parsed=ext::decode_handshake(librats::ByteView(metadata));
        QVERIFY(parsed.has_value());
        QCOMPARE(parsed->ut_metadata_id,ext::kUtMetadataLocalId);
        QCOMPARE(parsed->ut_pex_id,ext::kUtPexLocalId);
        const auto ordinary=ext::encode_handshake(0,50111);
        QVERIFY(std::string(ordinary.begin(),ordinary.end()).find("1:pi50111e")!=std::string::npos);
    }
    void closeAndWindow() {
        InboundWindow w;
        InboundHistory h;
        auto now=w.start;
        w.accept("127.0.0.1",false);
        w.accept("127.0.0.1",true);
        w.accept("127.0.0.2",false);
        QCOMPARE(w.ips.counts.size(),std::size_t(2));
        QCOMPARE(w.ips.repeats,std::uint64_t(1));
        QCOMPARE(w.rejected,std::uint64_t(1));
        w.close("unknown torrent",milliseconds(42));
        w.close("MSE handshake failed: MSE stream key names a torrent we do not have",milliseconds(700));
        w.close("handshake timeout",seconds(5));
        QCOMPARE(w.closes[InboundWindow::UnknownTorrent],std::uint64_t(1));
        QCOMPARE(w.closes[InboundWindow::MseUnknownKey],std::uint64_t(1));
        QCOMPARE(w.closes[InboundWindow::HandshakeTimeout],std::uint64_t(1));
        std::uint32_t flags=0;
        w.note(InboundWindow::DataTx,flags,16);
        w.note(InboundWindow::DataTxAccepted,flags,16);
        w.note(InboundWindow::DataTxAccepted,flags,24);
        QCOMPARE(w.bytesTxAccepted,std::uint64_t(40));
        QCOMPARE(w.eventPeers[InboundWindow::DataTxAccepted],std::uint64_t(1));
        auto report=w.report(now+seconds(60),h);
        QVERIFY(report.find("accepted=3 adopted=2 capRejected=1")!=std::string::npos);
        QCOMPARE(w.accepted,std::uint64_t(0));
        QCOMPARE(w.sessionIps.estimate(),std::uint64_t(2));
    }
    void historyAndCapacity() {
        InboundHistory h;
        InboundWindow w;
        auto now=w.start;
        InfoHash a{}; a[0]=1;
        h.remember(a,true,now);
        w.hash(a); w.classify(a,h,now+seconds(30));
        QCOMPARE(w.recent,std::uint64_t(1));
        QCOMPARE(w.recentVerified,std::uint64_t(1));
        QCOMPARE(w.recentAge[1],std::uint64_t(1));
        h.remember(a,false,now+hours(1));
        h.prune(now+hours(6));
        QCOMPARE(h.entries.size(),std::size_t(1));
        h.prune(now+hours(7));
        QCOMPARE(h.entries.size(),std::size_t(0));
        QCOMPARE(h.expired,std::uint64_t(1));
        for(std::size_t i=0;i<InboundWindow::capacity+1;++i)w.ips.add(std::to_string(i));
        QCOMPARE(w.ips.counts.size(),InboundWindow::capacity);
        QCOMPARE(w.ips.overflow,std::uint64_t(1));
        for(std::size_t i=0;i<10000;++i)w.sessionIps.add(std::to_string(i));
        QVERIFY(w.sessionIps.estimate()>9000 && w.sessionIps.estimate()<11000);
    }
};
QTEST_MAIN(TestV20Inbound)
#include "test_v20_inbound.moc"
