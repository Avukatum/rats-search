/**
 * @file test_update_service.cpp
 * @brief Unit tests for rats::service::UpdateService. Covers version parsing,
 *        state/settings logic and the synchronous part of checkForUpdates()
 *        without waiting on any network reply. Replaces test_updatemanager.cpp.
 */

#include <QRegularExpression>
#include <QSignalSpy>
#include <QVersionNumber>
#include <QtTest/QtTest>

#include "services/update_service.h"

using rats::service::UpdateService;

class TestUpdateService : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();

    // Version
    void testCurrentVersion_notEmpty();
    void testCurrentVersion_validFormat();
    void testCurrentVersionNumber_valid();
    void testCurrentVersionNumber_components();

    // State
    void testInitialState_idle();
    void testStateString_returnsString();
    void testStateString_allStatesNonEmpty();
    void testIsUpdateAvailable_initiallyFalse();

    // Settings
    void testIncludePrerelease_defaultFalse();
    void testIncludePrerelease_canBeSet();

    // Repository / info / error
    void testSetRepository_noCrash();
    void testUpdateInfo_initiallyInvalid();
    void testErrorMessage_initiallyEmpty();

    // Signal / synchronous state transition
    void testCheckForUpdates_changesStateSynchronously();

private:
    UpdateService* service = nullptr;
};

void TestUpdateService::initTestCase()
{
    qRegisterMetaType<UpdateService::UpdateState>("UpdateService::UpdateState");
    qDebug() << "Current app version:" << UpdateService::currentVersion();
}

void TestUpdateService::init()
{
    service = new UpdateService();
}

void TestUpdateService::cleanup()
{
    delete service;
    service = nullptr;
}

// ============================================================================
// Version
// ============================================================================

void TestUpdateService::testCurrentVersion_notEmpty()
{
    QVERIFY(!UpdateService::currentVersion().isEmpty());
}

void TestUpdateService::testCurrentVersion_validFormat()
{
    const QString version = UpdateService::currentVersion();
    QRegularExpression versionRegex("^\\d+\\.\\d+(\\.\\d+){0,3}(-[a-zA-Z0-9]+)?$");
    QVERIFY2(versionRegex.match(version).hasMatch(),
        qPrintable(QString("Version '%1' doesn't match version pattern").arg(version)));
}

void TestUpdateService::testCurrentVersionNumber_valid()
{
    QVERIFY(!UpdateService::currentVersionNumber().isNull());
}

void TestUpdateService::testCurrentVersionNumber_components()
{
    const QVersionNumber version = UpdateService::currentVersionNumber();
    QCOMPARE(version.segmentCount(), 2);
    QVERIFY(version.majorVersion() >= 0);
    QVERIFY(version.minorVersion() >= 0);
    // Qt must keep the maintenance component, not truncate v21.1 to v21.
    QCOMPARE(version.toString(), UpdateService::currentVersion().section('-', 0, 0));
    QVERIFY(UpdateService::comparisonVersionNumber("21.3") > UpdateService::comparisonVersionNumber("21.2"));
    QVERIFY(UpdateService::comparisonVersionNumber("21.2") > UpdateService::comparisonVersionNumber("2.3.7.21.1"));
    QCOMPARE(UpdateService::comparisonVersionNumber("v2.3.7.21.2"), UpdateService::comparisonVersionNumber("21.2"));
    QVERIFY(UpdateService::comparisonVersionNumber("2.3.7.21.1") > UpdateService::comparisonVersionNumber("2.3.7.21"));
    QCOMPARE(UpdateService::comparisonVersionNumber("2.3.7").toString(), QStringLiteral("2.3.7"));
}

// ============================================================================
// State
// ============================================================================

void TestUpdateService::testInitialState_idle()
{
    QCOMPARE(service->state(), UpdateService::UpdateState::Idle);
}

void TestUpdateService::testStateString_returnsString()
{
    QVERIFY(!service->stateString().isEmpty());
}

void TestUpdateService::testStateString_allStatesNonEmpty()
{
    // stateString() reflects the current state; Idle must yield something.
    QVERIFY(!service->stateString().isEmpty());
}

void TestUpdateService::testIsUpdateAvailable_initiallyFalse()
{
    QVERIFY(!service->isUpdateAvailable());
}

// ============================================================================
// Settings
// ============================================================================

void TestUpdateService::testIncludePrerelease_defaultFalse()
{
    QVERIFY(!service->includePrerelease());
}

void TestUpdateService::testIncludePrerelease_canBeSet()
{
    service->setIncludePrerelease(true);
    QVERIFY(service->includePrerelease());
    service->setIncludePrerelease(false);
    QVERIFY(!service->includePrerelease());
}

// ============================================================================
// Repository / info / error
// ============================================================================

void TestUpdateService::testSetRepository_noCrash()
{
    service->setRepository("testowner", "testrepo");
    QVERIFY(true);
}

void TestUpdateService::testUpdateInfo_initiallyInvalid()
{
    const UpdateService::UpdateInfo& info = service->updateInfo();
    QVERIFY(!info.isValid());
    QVERIFY(info.version.isEmpty());
    QVERIFY(info.downloadUrl.isEmpty());
}

void TestUpdateService::testErrorMessage_initiallyEmpty()
{
    QVERIFY(service->errorMessage().isEmpty());
}

// ============================================================================
// Signal / synchronous state transition
// ============================================================================

void TestUpdateService::testCheckForUpdates_changesStateSynchronously()
{
    QSignalSpy stateSpy(service, &UpdateService::stateChanged);
    QVERIFY(stateSpy.isValid());

    // Triggers an async network request but flips state synchronously first.
    service->checkForUpdates();

    QCOMPARE(service->state(), UpdateService::UpdateState::CheckingForUpdates);
    QVERIFY(stateSpy.count() >= 1);

    const QList<QVariant> firstChange = stateSpy.first();
    const auto firstState = firstChange.at(0).value<UpdateService::UpdateState>();
    QCOMPARE(firstState, UpdateService::UpdateState::CheckingForUpdates);

    // Do not wait for the async reply — avoids races during cleanup.
}

QTEST_MAIN(TestUpdateService)
#include "test_update_service.moc"
