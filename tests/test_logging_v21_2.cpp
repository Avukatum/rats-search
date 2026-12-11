#include "librats/util/logger.h"
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest/QtTest>

class TestLogging : public QObject {
    Q_OBJECT
private slots:
    void detailGateAndFlush() {
        auto& logger = librats::Logger::getInstance();
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("test.log");
        logger.set_console_logging_enabled(false);
        logger.set_log_level(librats::LogLevel::INFO);
        logger.set_log_file_path(path.toStdString());
        logger.set_log_rotation_size(1024 * 1024);
        logger.set_log_retention_count(2);
        logger.set_file_logging_enabled(true);
        logger.set_buffered_file_logging(true);
        logger.set_metadata_detail_enabled(false);
        int formatted = 0;
        LOG_META_DETAIL("test", "hidden " << ++formatted);
        QCOMPARE(formatted, 0);
        LOG_INFO("test", "ordinary");
        logger.set_metadata_detail_enabled(true);
        LOG_META_DETAIL("test", "detail " << ++formatted);
        QCOMPARE(formatted, 1);
        LOG_WARN("test", "warning");
        logger.flush();
        logger.set_file_logging_enabled(false);
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        QVERIFY(bytes.contains("ordinary"));
        QVERIFY(bytes.contains("detail 1"));
        QVERIFY(bytes.contains("warning"));
        QVERIFY(!bytes.contains("hidden"));
        file.close();
        logger.set_log_rotation_size(1);
        logger.set_file_logging_enabled(true);
        LOG_INFO("test", "after rotation");
        logger.set_file_logging_enabled(false);
        QVERIFY(QFile::exists(path + ".1"));
        QFile current(path);
        QVERIFY(current.open(QIODevice::ReadOnly));
        QVERIFY(current.readAll().contains("after rotation"));
        logger.set_buffered_file_logging(false);
    }
    void rotationFailureAndRecovery() {
        auto& logger = librats::Logger::getInstance();
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("rotation.log");
        logger.set_console_logging_enabled(false);
        logger.set_log_rotation_size(1);
        logger.set_log_retention_count(2);
        logger.set_log_file_path(path.toStdString());
        QVERIFY(QDir().mkdir(path + ".1"));
        logger.set_file_logging_enabled(true);
        logger.set_buffered_file_logging(true);
        LOG_INFO("test", "before-block");
        LOG_INFO("test", "during-block");
        logger.flush();
        QFile current(path);
        QVERIFY(current.open(QIODevice::ReadOnly));
        const auto blocked = current.readAll();
        current.close();
        QVERIFY(blocked.contains("before-block"));
        QVERIFY(blocked.contains("during-block"));
        QVERIFY(blocked.contains("Log rotation deferred"));
        QVERIFY(QFileInfo(path + ".1").isDir());
        QVERIFY(QDir().rmdir(path + ".1"));
        QTest::qSleep(5100);
        LOG_INFO("test", "after-recovery");
        logger.set_file_logging_enabled(false);
        logger.set_buffered_file_logging(false);
        QFile archived(path + ".1");
        QVERIFY(archived.open(QIODevice::ReadOnly));
        QVERIFY(archived.readAll().contains("during-block"));
        QVERIFY(current.open(QIODevice::ReadOnly));
        const auto recovered = current.readAll();
        QVERIFY(recovered.contains("Log rotation recovered"));
        QVERIFY(recovered.contains("after-recovery"));
    }
};
QTEST_APPLESS_MAIN(TestLogging)
#include "test_logging_v21_2.moc"
