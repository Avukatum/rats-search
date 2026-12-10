#include <QJsonObject>
#include "settingsdialog.h"
#include "app/application.h"
#include "app/config_store.h"
#include "app/search_history_store.h"
#include "app/translation_manager.h"
#include "autostartmanager.h"
#include "common/logging.h"
#include "common/crawler_limits.h"
#include "common/naming_regex.h"
#include "rest/api_router.h"
#include "services/database_backup.h"
#include "services/database_sync_service.h"
#include <QApplication>

#include <QApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QScrollArea>
#include <QSettings>
#include <QStyle>
#include <QVBoxLayout>

SettingsDialog::SettingsDialog(rats::app::Application* app, QWidget* parent)
    : QDialog(parent), app_(app), dataDirectory_(app ? app->options().dataDirectory : QString())
{
    setWindowTitle(tr("Settings"));
    setMinimumSize(600, 550);
    resize(650, 620);

    setupUi();
    loadSettings();
}

SettingsDialog::~SettingsDialog() = default;

void SettingsDialog::setupUi()
{
    QVBoxLayout* dialogLayout = new QVBoxLayout(this);
    dialogLayout->setSpacing(12);
    dialogLayout->setContentsMargins(16, 16, 16, 16);

    // Title
    QLabel* titleLabel = new QLabel(tr("Rats Search Settings"));
    titleLabel->setObjectName("headerLabel");
    dialogLayout->addWidget(titleLabel);

    // Tab widget
    tabWidget_ = new QTabWidget(this);
    tabWidget_->addTab(createGeneralTab(), tr("⚙️ General"));
    tabWidget_->addTab(createNetworkTab(), tr("🌐 Network"));
    tabWidget_->addTab(createIndexerTab(), tr("🕷️ Indexer"));
    tabWidget_->addTab(createFiltersTab(), tr("🔍 Filters"));
    tabWidget_->addTab(createStorageTab(), tr("💾 Storage"));
    tabWidget_->addTab(createBackupTab(), tr("Database backup"));
    dialogLayout->addWidget(tabWidget_, 1);

    // Buttons
    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    dialogLayout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::accepted, this, &SettingsDialog::onAccepted);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

// =============================================================================
// Helper: wrap any content widget in a QScrollArea
// =============================================================================
QWidget* SettingsDialog::wrapInScrollArea(QWidget* content)
{
    QScrollArea* scrollArea = new QScrollArea();
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setWidget(content);

    QWidget* wrapper = new QWidget();
    QVBoxLayout* wrapperLayout = new QVBoxLayout(wrapper);
    wrapperLayout->setContentsMargins(0, 0, 0, 0);
    wrapperLayout->addWidget(scrollArea);

    // Prevent scroll-wheel from changing spinboxes/combos/sliders
    // when user just scrolls the page
    installScrollGuard(content);

    return wrapper;
}

// =============================================================================
// Helper: install event filter on all scrollable input widgets
// =============================================================================
void SettingsDialog::installScrollGuard(QWidget* container)
{
    // Find all QSpinBox, QComboBox, QSlider children
    const auto spinBoxes = container->findChildren<QSpinBox*>();
    for (auto* w : spinBoxes) {
        w->setFocusPolicy(Qt::StrongFocus);
        w->installEventFilter(this);
    }
    const auto comboBoxes = container->findChildren<QComboBox*>();
    for (auto* w : comboBoxes) {
        w->setFocusPolicy(Qt::StrongFocus);
        w->installEventFilter(this);
    }
    const auto sliders = container->findChildren<QSlider*>();
    for (auto* w : sliders) {
        w->setFocusPolicy(Qt::StrongFocus);
        w->installEventFilter(this);
    }
}

// =============================================================================
// Event filter: block wheel events on unfocused input widgets
// =============================================================================
bool SettingsDialog::eventFilter(QObject* obj, QEvent* event)
{
    if (event->type() == QEvent::Wheel) {
        auto* widget = qobject_cast<QWidget*>(obj);
        if (widget && !widget->hasFocus()) {
            // Forward the wheel event to the parent scroll area instead
            event->ignore();
            return true;
        }
    }
    return QDialog::eventFilter(obj, event);
}

// =============================================================================
// Tab: General
// =============================================================================
QWidget* SettingsDialog::createGeneralTab()
{
    QWidget* tab = new QWidget();
    QVBoxLayout* tabLayout = new QVBoxLayout(tab);
    tabLayout->setSpacing(16);
    tabLayout->setContentsMargins(12, 12, 12, 12);

    // --- Appearance ---
    QGroupBox* appearanceGroup = new QGroupBox(tr("Appearance"));
    QFormLayout* appearanceLayout = new QFormLayout(appearanceGroup);
    appearanceLayout->setSpacing(10);

    languageCombo_ = new QComboBox();
    for (const auto& lang : rats::app::TranslationManager::instance().availableLanguages())
        languageCombo_->addItem(lang.flagEmoji + QStringLiteral(" ") + lang.nativeName, lang.code);
    appearanceLayout->addRow(tr("Language:"), languageCombo_);

    darkModeCheck_ = new QCheckBox(tr("Dark mode"));
    appearanceLayout->addRow(darkModeCheck_);

    // An empty family means the theme's own font stack, which picks a sensible
    // font on every platform — so that, not a concrete family, is the default.
    fontFamilyCombo_ = new QComboBox();
    fontFamilyCombo_->addItem(tr("Default"), QString());
    for (const QString& family : QFontDatabase::families()) {
        if (!QFontDatabase::isPrivateFamily(family)) {
            fontFamilyCombo_->addItem(family, family);
        }
    }
    fontFamilyCombo_->setToolTip(tr("Font used throughout the interface"));
    appearanceLayout->addRow(tr("Font:"), fontFamilyCombo_);

    fontScaleSpin_ = new QSpinBox();
    fontScaleSpin_->setRange(rats::app::ConfigStore::kMinUiFontScale, rats::app::ConfigStore::kMaxUiFontScale);
    fontScaleSpin_->setSingleStep(10);
    fontScaleSpin_->setSuffix(QStringLiteral("%"));
    fontScaleSpin_->setToolTip(tr("Size of the interface text relative to the default"));
    appearanceLayout->addRow(tr("Font size:"), fontScaleSpin_);

    tabLayout->addWidget(appearanceGroup);

    // --- Startup & Tray ---
    QGroupBox* startupGroup = new QGroupBox(tr("Startup && System Tray"));
    QFormLayout* startupLayout = new QFormLayout(startupGroup);
    startupLayout->setSpacing(10);

    autoStartCheck_ = new QCheckBox(tr("Start with system (autostart)"));
    autoStartCheck_->setToolTip(tr("Automatically start Rats Search when you log in to your computer"));
    startupLayout->addRow(autoStartCheck_);

    startMinimizedCheck_ = new QCheckBox(tr("Start minimized"));
    startupLayout->addRow(startMinimizedCheck_);

    minimizeToTrayCheck_ = new QCheckBox(tr("Hide to tray on minimize"));
    startupLayout->addRow(minimizeToTrayCheck_);

    closeToTrayCheck_ = new QCheckBox(tr("Hide to tray on close"));
    startupLayout->addRow(closeToTrayCheck_);

    confirmExitCheck_ = new QCheckBox(tr("Ask for confirmation before exiting"));
    startupLayout->addRow(confirmExitCheck_);

    // When autostart is enabled, suggest starting minimized
    connect(autoStartCheck_, &QCheckBox::toggled, this, [this](bool checked) {
        if (checked && !startMinimizedCheck_->isChecked()) {
            startMinimizedCheck_->setChecked(true);
        }
    });

    tabLayout->addWidget(startupGroup);

    // --- Search ---
    QGroupBox* searchGroup = new QGroupBox(tr("Search"));
    QFormLayout* searchLayout = new QFormLayout(searchGroup);
    searchLayout->setSpacing(10);

    safeSearchCheck_ = new QCheckBox(tr("Without 18+ content"));
    safeSearchCheck_->setToolTip(tr("Safe search: hide adult content"));
    searchLayout->addRow(safeSearchCheck_);
    searchTransliterationCheck_ = new QCheckBox(tr("Also search by transliteration"));
    searchLayout->addRow(searchTransliterationCheck_);

    searchHistoryCheck_ = new QCheckBox(tr("Remember search history"));
    searchHistoryCheck_->setToolTip(
        tr("Store recent search queries and offer them in the search field. Turning this off stops new queries from "
           "being recorded; already stored ones are kept until you clear them."));
    searchLayout->addRow(searchHistoryCheck_);

    clearSearchHistoryButton_ = new QPushButton(tr("Clear search history"));
    // Neutral, like the other in-place actions on this page: the accent is for
    // the dialog's own accept button, not for a side action.
    clearSearchHistoryButton_->setObjectName("secondaryButton");
    // Clearing is immediate and independent of Save — it is an action, not a
    // setting, and there is nothing to roll back on Cancel.
    connect(clearSearchHistoryButton_, &QPushButton::clicked, this, [this]() {
        if (!app_ || !app_->searchHistory())
            return;
        app_->searchHistory()->clear();
        updateSearchHistoryButton();
    });
    searchLayout->addRow(clearSearchHistoryButton_);

    tabLayout->addWidget(searchGroup);

    // --- Updates ---
    QGroupBox* updatesGroup = new QGroupBox(tr("Updates"));
    QFormLayout* updatesLayout = new QFormLayout(updatesGroup);

    checkUpdatesCheck_ = new QCheckBox(tr("Check for updates on startup"));
    updatesLayout->addRow(checkUpdatesCheck_);

    tabLayout->addWidget(updatesGroup);

    tabLayout->addStretch();
    return wrapInScrollArea(tab);
}

// =============================================================================
// Tab: Network
// =============================================================================
QWidget* SettingsDialog::createNetworkTab()
{
    QWidget* tab = new QWidget();
    QVBoxLayout* tabLayout = new QVBoxLayout(tab);
    tabLayout->setSpacing(16);
    tabLayout->setContentsMargins(12, 12, 12, 12);

    // --- Ports ---
    QGroupBox* portsGroup = new QGroupBox(tr("Ports"));
    QFormLayout* portsLayout = new QFormLayout(portsGroup);
    portsLayout->setSpacing(10);

    p2pPortSpin_ = new QSpinBox();
    p2pPortSpin_->setRange(1024, 65535);
    portsLayout->addRow(tr("P2P Port:"), p2pPortSpin_);

    dhtPortSpin_ = new QSpinBox();
    dhtPortSpin_->setRange(1024, 65535);
    portsLayout->addRow(tr("DHT Port:"), dhtPortSpin_);

    httpPortSpin_ = new QSpinBox();
    httpPortSpin_->setRange(1024, 65535);
    portsLayout->addRow(tr("HTTP API Port:"), httpPortSpin_);

    QLabel* portsHint = new QLabel(tr("* Changing ports requires restart"));
    portsHint->setObjectName("hintLabel");
    portsLayout->addRow(portsHint);

    tabLayout->addWidget(portsGroup);

    // --- P2P Network ---
    QGroupBox* p2pGroup = new QGroupBox(tr("P2P Network"));
    QFormLayout* p2pLayout = new QFormLayout(p2pGroup);
    p2pLayout->setSpacing(10);

    ratsP2pCheck_ = new QCheckBox(tr("Connect to Rats Search P2P network"));
    ratsP2pCheck_->setToolTip(tr("Requires restart. Disable remote search, peer exchange and replication while keeping BitTorrent DHT active."));
    p2pLayout->addRow(ratsP2pCheck_);
    p2pConnectionsSpin_ = new QSpinBox();
    p2pConnectionsSpin_->setRange(10, 1000);
    p2pConnectionsSpin_->setToolTip(tr("Maximum number of P2P connections"));
    p2pLayout->addRow(tr("Max connections:"), p2pConnectionsSpin_);

    p2pReplicationCheck_ = new QCheckBox(tr("Enable P2P replication (client)"));
    p2pReplicationCheck_->setToolTip(tr("Replicate database from other peers"));
    p2pLayout->addRow(p2pReplicationCheck_);

    p2pReplicationServerCheck_ = new QCheckBox(tr("Enable P2P replication server"));
    p2pReplicationServerCheck_->setToolTip(tr("Serve database to other peers"));
    p2pLayout->addRow(p2pReplicationServerCheck_);

    peerFeedCheck_ = new QCheckBox(tr("Receive peer feed"));
    p2pLayout->addRow(peerFeedCheck_);
    peerAnnouncementsCheck_ = new QCheckBox(tr("Import incoming torrent announcements"));
    p2pLayout->addRow(peerAnnouncementsCheck_);

    databaseSharingCheck_ = new QCheckBox(tr("Let peers download my whole database"));
    databaseSharingCheck_->setToolTip(
        tr("Answer a peer's request for a full copy of your index. Producing one exports the "
           "whole database and uploads it, which can take a long time and a lot of bandwidth. "
           "Turning this off also hides you from other users' peer lists."));
    p2pLayout->addRow(databaseSharingCheck_);

    tabLayout->addWidget(p2pGroup);

    // --- REST API ---
    QGroupBox* apiGroup = new QGroupBox(tr("REST API"));
    QFormLayout* apiLayout = new QFormLayout(apiGroup);

    restApiCheck_ = new QCheckBox(tr("Enable REST API server"));
    apiLayout->addRow(restApiCheck_);

    tabLayout->addWidget(apiGroup);

    tabLayout->addStretch();
    return wrapInScrollArea(tab);
}

// =============================================================================
// Tab: Indexer
// =============================================================================
QWidget* SettingsDialog::createIndexerTab()
{
    QWidget* tab = new QWidget();
    QVBoxLayout* tabLayout = new QVBoxLayout(tab);
    tabLayout->setSpacing(16);
    tabLayout->setContentsMargins(12, 12, 12, 12);

    // --- DHT Indexer ---
    QGroupBox* indexerGroup = new QGroupBox(tr("DHT Indexer"));
    QFormLayout* indexerLayout = new QFormLayout(indexerGroup);
    indexerLayout->setSpacing(10);

    indexerCheck_ = new QCheckBox(tr("Enable DHT indexer"));
    indexerCheck_->setToolTip(tr("Crawl the DHT network for new torrents"));
    indexerLayout->addRow(indexerCheck_);

    announceDiscoveryCheck_ = new QCheckBox(tr("Passive discovery (announce_peer)"));
    announceDiscoveryCheck_->setToolTip(tr("Discover hashes from incoming announce_peer messages"));
    getPeersDiscoveryCheck_ = new QCheckBox(tr("Passive discovery (get_peers)"));
    getPeersDiscoveryCheck_->setToolTip(tr("Experimental: discover hashes from incoming get_peers queries; the sender is not assumed to be a peer"));
    bep51Check_ = new QCheckBox(tr("Active discovery (BEP 51)"));
    bep51Check_->setToolTip(tr("Request info-hash samples from DHT nodes independently of passive discovery"));
    auto* discoveryOptions = new QWidget(indexerGroup);
    auto* discoveryLayout = new QVBoxLayout(discoveryOptions);
    discoveryLayout->setContentsMargins(20, 0, 0, 0);
    discoveryLayout->setSpacing(indexerLayout->spacing());
    indexerLayout->addRow(discoveryOptions);
    for (auto* check : {announceDiscoveryCheck_, getPeersDiscoveryCheck_, bep51Check_}) {
        discoveryLayout->addWidget(check);
        check->setEnabled(indexerCheck_->isChecked());
        connect(indexerCheck_, &QCheckBox::toggled, check, &QCheckBox::setEnabled);
    }
    bep33Check_ = new QCheckBox(tr("Enable BEP 33 statistics"));
    bep33Check_->setToolTip(tr("Estimate seeders and leechers through DHT when opening torrent details or checking via API"));
    indexerLayout->addRow(bep33Check_);

    trackersCheck_ = new QCheckBox(tr("Enable tracker checking"));
    trackersCheck_->setToolTip(tr("Check trackers for seeders/leechers info"));
    indexerLayout->addRow(trackersCheck_);
    trackerInfoCheck_ = new QCheckBox(tr("Enable descriptions and covers"));
    indexerLayout->addRow(trackerInfoCheck_);

    tabLayout->addWidget(indexerGroup);

    // --- Spider Performance ---
    QGroupBox* perfGroup = new QGroupBox(tr("Spider Performance"));
    QFormLayout* perfLayout = new QFormLayout(perfGroup);
    perfLayout->setSpacing(10);

    walkIntervalSpin_ = new QSpinBox();
    walkIntervalSpin_->setRange(1, 500);
    walkIntervalSpin_->setToolTip(tr("Interval between DHT walks (lower = faster, more CPU)"));
    perfLayout->addRow(tr("Walk interval:"), walkIntervalSpin_);

    metadataGetPeersTimeoutSpin_ = new QSpinBox();
    metadataGetPeersTimeoutSpin_->setRange(rats::common::kMinMetadataTimeoutSecs, rats::common::kMaxMetadataTimeoutSecs);
    metadataGetPeersTimeoutSpin_->setToolTip(tr("Total metadata deadline for incoming get_peers, including peer search and connection. Default: 10 seconds."));
    perfLayout->addRow(tr("get_peers timeout (seconds):"), metadataGetPeersTimeoutSpin_);

    metadataAnnounceSampleTimeoutSpin_ = new QSpinBox();
    metadataAnnounceSampleTimeoutSpin_->setRange(rats::common::kMinMetadataTimeoutSecs, rats::common::kMaxMetadataTimeoutSecs);
    metadataAnnounceSampleTimeoutSpin_->setToolTip(tr("Total metadata deadline for announce_peer and BEP51. Default: 20 seconds."));
    perfLayout->addRow(tr("announce_peer / BEP51 timeout (seconds):"), metadataAnnounceSampleTimeoutSpin_);

    metadataConcurrencySpin_ = new QSpinBox();
    metadataConcurrencySpin_->setRange(rats::common::kMinMetadataConcurrency, rats::common::kMaxMetadataConcurrency);
    metadataConcurrencySpin_->setToolTip(tr("Maximum simultaneous indexer metadata operations across all discovery sources. Default: 10. Higher values increase network load."));
    perfLayout->addRow(tr("Parallel metadata operations:"), metadataConcurrencySpin_);

    metadataQueueSizeSpin_ = new QSpinBox();
    metadataQueueSizeSpin_->setRange(rats::common::kMinMetadataQueueSize, rats::common::kMaxMetadataQueueSize);
    perfLayout->addRow(tr("Source queue size:"), metadataQueueSizeSpin_);

    spiderPoolSizeSpin_ = new QSpinBox();
    spiderPoolSizeSpin_->setRange(rats::common::kMinSpiderPoolSize, rats::common::kMaxSpiderPoolSize);
    spiderPoolSizeSpin_->setSingleStep(500);
    spiderPoolSizeSpin_->setToolTip(tr("Maximum number of DHT contacts retained by the spider per address family. Default: 2000."));
    perfLayout->addRow(tr("Spider pool size:"), spiderPoolSizeSpin_);

    QLabel* perfHint = new QLabel(tr("* Lower walk interval = faster indexing but higher CPU usage"));
    perfHint->setObjectName("hintLabel");
    perfHint->setWordWrap(true);
    perfLayout->addRow(perfHint);

    tabLayout->addWidget(perfGroup);

    tabLayout->addStretch();
    return wrapInScrollArea(tab);
}

// =============================================================================
// Tab: Filters
// =============================================================================
QWidget* SettingsDialog::createFiltersTab()
{
    QWidget* tab = new QWidget();
    QVBoxLayout* tabLayout = new QVBoxLayout(tab);
    tabLayout->setSpacing(16);
    tabLayout->setContentsMargins(12, 12, 12, 12);

    // --- Name Filters ---
    QGroupBox* nameGroup = new QGroupBox(tr("Name Filters"));
    QVBoxLayout* nameLayout = new QVBoxLayout(nameGroup);
    nameLayout->setSpacing(10);

    QHBoxLayout* regexRow = new QHBoxLayout();
    QLabel* regexLabel = new QLabel(tr("Name filter (regex):"));
    regexEdit_ = new QLineEdit();
    regexEdit_->setPlaceholderText(tr("Regular expression pattern..."));

    QComboBox* regexExamples = new QComboBox();
    regexExamples->addItem(tr("Examples..."), "");
    regexExamples->addItem(tr("Russian + English only"),
        rats::common::russianEnglishRegex());
    regexExamples->addItem(tr("Cyrillic + English"), rats::common::cyrillicEnglishRegex());
    regexExamples->addItem(tr("English only"), rats::common::englishRegex());
    regexExamples->addItem(tr("Ignore 'badword'"), R"(^((?!badword).)*$)");

    connect(regexExamples, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, regexExamples](int index) {
        QString example = regexExamples->itemData(index).toString();
        if (!example.isEmpty()) {
            regexEdit_->setText(example);
        }
    });

    regexRow->addWidget(regexLabel);
    regexRow->addWidget(regexEdit_, 1);
    regexRow->addWidget(regexExamples);
    nameLayout->addLayout(regexRow);

    regexNegativeCheck_ = new QCheckBox(tr("Negative regex filter (reject matches)"));
    regexNegativeCheck_->setToolTip(tr("When enabled, torrents matching the regex will be rejected"));
    nameLayout->addWidget(regexNegativeCheck_);

    QLabel* regexHint = new QLabel(tr("* Empty string = Disabled"));
    regexHint->setObjectName("hintLabel");
    nameLayout->addWidget(regexHint);

    adultFilterCheck_ = new QCheckBox(tr("Adult content filter (ignore XXX content)"));
    adultFilterCheck_->setToolTip(tr("When enabled, adult content will be filtered out"));
    nameLayout->addWidget(adultFilterCheck_);

    tabLayout->addWidget(nameGroup);

    // --- Size & File Limits ---
    QGroupBox* sizeGroup = new QGroupBox(tr("Size && File Limits"));
    QVBoxLayout* sizeGroupLayout = new QVBoxLayout(sizeGroup);
    sizeGroupLayout->setSpacing(10);

    // Max files per torrent
    QHBoxLayout* maxFilesRow = new QHBoxLayout();
    QLabel* maxFilesLabel = new QLabel(tr("Max files per torrent:"));
    maxFilesLabel->setToolTip(tr("Maximum number of files in a torrent (0 = disabled)"));

    maxFilesSlider_ = new QSlider(Qt::Horizontal);
    maxFilesSlider_->setRange(0, 50000);

    maxFilesSpin_ = new QSpinBox();
    maxFilesSpin_->setRange(0, 50000);
    maxFilesSpin_->setMinimumWidth(80);

    connect(maxFilesSlider_, &QSlider::valueChanged, maxFilesSpin_, &QSpinBox::setValue);
    connect(maxFilesSpin_, QOverload<int>::of(&QSpinBox::valueChanged), maxFilesSlider_, &QSlider::setValue);

    maxFilesRow->addWidget(maxFilesLabel);
    maxFilesRow->addWidget(maxFilesSlider_, 1);
    maxFilesRow->addWidget(maxFilesSpin_);
    sizeGroupLayout->addLayout(maxFilesRow);

    QLabel* maxFilesHint = new QLabel(tr("* 0 = Disabled (no limit)"));
    maxFilesHint->setObjectName("hintLabel");
    sizeGroupLayout->addWidget(maxFilesHint);

    // Size filter
    QFormLayout* sizeLayout = new QFormLayout();
    sizeLayout->setSpacing(8);

    sizeMinSpin_ = new QSpinBox();
    sizeMinSpin_->setRange(0, 999999);
    sizeMinSpin_->setSuffix(" MB");
    sizeMinSpin_->setToolTip(tr("Minimum torrent size (0 = no minimum)"));
    sizeLayout->addRow(tr("Minimum size:"), sizeMinSpin_);

    sizeMaxSpin_ = new QSpinBox();
    sizeMaxSpin_->setRange(0, 999999);
    sizeMaxSpin_->setSuffix(" MB");
    sizeMaxSpin_->setToolTip(tr("Maximum torrent size (0 = no maximum)"));
    sizeLayout->addRow(tr("Maximum size:"), sizeMaxSpin_);

    sizeGroupLayout->addLayout(sizeLayout);
    tabLayout->addWidget(sizeGroup);

    // --- Content Type Filter ---
    QGroupBox* contentTypeBox = new QGroupBox(tr("Content Type Filter"));
    QVBoxLayout* contentTypeLayout = new QVBoxLayout(contentTypeBox);

    QLabel* contentTypeHint = new QLabel(tr("Uncheck to disable specific content types:"));
    contentTypeHint->setObjectName("hintLabel");
    contentTypeLayout->addWidget(contentTypeHint);

    QGridLayout* typeGrid = new QGridLayout();
    videoCheck_ = new QCheckBox(tr("Video"));
    audioCheck_ = new QCheckBox(tr("Audio/Music"));
    picturesCheck_ = new QCheckBox(tr("Pictures/Images"));
    booksCheck_ = new QCheckBox(tr("Books"));
    appsCheck_ = new QCheckBox(tr("Apps/Games"));
    archivesCheck_ = new QCheckBox(tr("Archives"));
    discsCheck_ = new QCheckBox(tr("Discs/ISO"));

    typeGrid->addWidget(videoCheck_, 0, 0);
    typeGrid->addWidget(audioCheck_, 0, 1);
    typeGrid->addWidget(picturesCheck_, 1, 0);
    typeGrid->addWidget(booksCheck_, 1, 1);
    typeGrid->addWidget(appsCheck_, 2, 0);
    typeGrid->addWidget(archivesCheck_, 2, 1);
    typeGrid->addWidget(discsCheck_, 3, 0);

    contentTypeLayout->addLayout(typeGrid);
    tabLayout->addWidget(contentTypeBox);

    tabLayout->addStretch();
    return wrapInScrollArea(tab);
}

// =============================================================================
// Tab: Storage
// =============================================================================
QWidget* SettingsDialog::createStorageTab()
{
    QWidget* tab = new QWidget();
    QVBoxLayout* tabLayout = new QVBoxLayout(tab);
    tabLayout->setSpacing(16);
    tabLayout->setContentsMargins(12, 12, 12, 12);

    // --- Downloads ---
    QGroupBox* downloadGroup = new QGroupBox(tr("Downloads"));
    QFormLayout* downloadLayout = new QFormLayout(downloadGroup);
    downloadLayout->setSpacing(10);

    QHBoxLayout* downloadPathLayout = new QHBoxLayout();
    downloadPathEdit_ = new QLineEdit();
    QPushButton* browseDownloadBtn = new QPushButton(tr("Browse..."));
    browseDownloadBtn->setObjectName("secondaryButton");
    connect(browseDownloadBtn, &QPushButton::clicked, this, [this]() {
        QString dir
            = QFileDialog::getExistingDirectory(this, tr("Select Download Directory"), downloadPathEdit_->text());
        if (!dir.isEmpty()) {
            downloadPathEdit_->setText(dir);
        }
    });
    downloadPathLayout->addWidget(downloadPathEdit_);
    downloadPathLayout->addWidget(browseDownloadBtn);
    downloadLayout->addRow(tr("Default directory:"), downloadPathLayout);

    QLabel* downloadPathHint = new QLabel(tr("* Default location for downloaded torrents"));
    downloadPathHint->setObjectName("hintLabel");
    downloadLayout->addRow(downloadPathHint);

    tabLayout->addWidget(downloadGroup);

    // --- Data Directory ---
    QGroupBox* dbGroup = new QGroupBox(tr("Data Directory"));
    QFormLayout* dbLayout = new QFormLayout(dbGroup);
    dbLayout->setSpacing(10);

    QHBoxLayout* pathLayout = new QHBoxLayout();
    dataPathEdit_ = new QLineEdit();
    QPushButton* browseBtn = new QPushButton(tr("Browse..."));
    browseBtn->setObjectName("secondaryButton");
    connect(browseBtn, &QPushButton::clicked, this, &SettingsDialog::onBrowseDataPath);
    pathLayout->addWidget(dataPathEdit_);
    pathLayout->addWidget(browseBtn);
    dbLayout->addRow(tr("Path:"), pathLayout);

    QLabel* dataPathHint = new QLabel(tr("* Database and configuration storage. Changing requires restart."));
    dataPathHint->setObjectName("hintLabel");
    dataPathHint->setWordWrap(true);
    dbLayout->addRow(dataPathHint);

    tabLayout->addWidget(dbGroup);

    // --- Logging ---
    QGroupBox* logGroup = new QGroupBox(tr("Logging"));
    QFormLayout* logLayout = new QFormLayout(logGroup);
    logLayout->setSpacing(10);

    logMaxSizeSpin_ = new QSpinBox();
    logMaxSizeSpin_->setRange(rats::common::kMinLogMaxSizeMb, rats::common::kMaxLogMaxSizeMb);
    logMaxSizeSpin_->setSingleStep(10);
    logMaxSizeSpin_->setSuffix(tr(" MB"));
    logMaxSizeSpin_->setToolTip(tr("Total disk space used by the log file and its rotated copies"));
    logLayout->addRow(tr("Maximum log size:"), logMaxSizeSpin_);

    QLabel* logHint
        = new QLabel(tr("* Shared by %1 and its rotated copies (.1 - .%2). Once the limit is reached the oldest "
                        "entries are dropped. Applies immediately.")
                .arg(QDir::toNativeSeparators(dataDirectory_ + QStringLiteral("/rats-search.log")))
                .arg(rats::common::kLogRetentionCount));
    logHint->setObjectName("hintLabel");
    logHint->setWordWrap(true);
    logLayout->addRow(logHint);

    tabLayout->addWidget(logGroup);

    // --- Database Cleanup ---
    QGroupBox* cleanupBox = new QGroupBox(tr("Database Cleanup"));
    QVBoxLayout* cleanupLayout = new QVBoxLayout(cleanupBox);
    cleanupLayout->setSpacing(10);

    QLabel* cleanupDesc = new QLabel(tr("Check and remove torrents that don't match the current filters:"));
    cleanupDesc->setWordWrap(true);
    cleanupLayout->addWidget(cleanupDesc);

    cleanupProgress_ = new QLabel("");
    cleanupProgress_->setObjectName("cleanupProgressLabel");
    cleanupLayout->addWidget(cleanupProgress_);

    cleanupProgressBar_ = new QProgressBar();
    cleanupProgressBar_->setVisible(false);
    cleanupProgressBar_->setRange(0, 100);
    cleanupLayout->addWidget(cleanupProgressBar_);

    QHBoxLayout* cleanupBtnRow = new QHBoxLayout();
    checkTorrentsBtn_ = new QPushButton(tr("Check Torrents"));
    checkTorrentsBtn_->setToolTip(tr("Count how many torrents would be removed (dry run)"));
    checkTorrentsBtn_->setObjectName("secondaryButton");
    connect(checkTorrentsBtn_, &QPushButton::clicked, this, &SettingsDialog::onCheckTorrentsClicked);

    cleanTorrentsBtn_ = new QPushButton(tr("Clean Torrents"));
    cleanTorrentsBtn_->setToolTip(tr("Remove torrents that don't match the current filters"));
    cleanTorrentsBtn_->setObjectName("dangerButton");
    connect(cleanTorrentsBtn_, &QPushButton::clicked, this, &SettingsDialog::onCleanTorrentsClicked);

    cleanupBtnRow->addWidget(checkTorrentsBtn_);
    cleanupBtnRow->addWidget(cleanTorrentsBtn_);
    cleanupBtnRow->addStretch();
    cleanupLayout->addLayout(cleanupBtnRow);

    tabLayout->addWidget(cleanupBox);

    tabLayout->addStretch();
    return wrapInScrollArea(tab);
}

// Label the clear button with how many queries are stored, and disable it when
// there is nothing to clear.
void SettingsDialog::updateSearchHistoryButton()
{
    const int count = app_ && app_->searchHistory() ? app_->searchHistory()->size() : 0;
    clearSearchHistoryButton_->setEnabled(count > 0);
    clearSearchHistoryButton_->setText(
        count > 0 ? tr("Clear search history (%1)").arg(count) : tr("Clear search history"));
}

// =============================================================================
// Load / Save
// =============================================================================

QWidget* SettingsDialog::createBackupTab()
{
    auto* tab = new QWidget;
    auto* layout = new QFormLayout(tab);
    backupEnabled_ = new QCheckBox(tr("Automatically create verified index backups"));
    backupInterval_ = new QComboBox;
    backupInterval_->addItem(tr("At every startup"),0);
    backupInterval_->addItem(tr("8 hours"),8);
    backupInterval_->addItem(tr("36 hours"),36);
    backupInterval_->addItem(tr("7 days"),168);
    backupInterval_->addItem(tr("14 days"),336);
    backupRetention_ = new QComboBox;
    for (int n : {3,5,10}) backupRetention_->addItem(QString::number(n),n);
    backupRetention_->addItem(tr("Keep all automatic backups"),0);
    backupPath_ = new QLineEdit;
    backupPath_->setPlaceholderText(QDir::toNativeSeparators(QDir(dataDirectory_).filePath("backups")));
    auto* browse = new QPushButton(tr("Browse..."));
    auto* pathRow = new QHBoxLayout;
    pathRow->addWidget(backupPath_,1);
    pathRow->addWidget(browse);
    connect(browse,&QPushButton::clicked,this,[this]() {
        const auto path=QFileDialog::getExistingDirectory(this,tr("Backup directory"),
            backupPath_->text().isEmpty()?dataDirectory_:backupPath_->text());
        if (!path.isEmpty()) backupPath_->setText(path);
    });
    backupLast_ = new QLabel;
    backupLast_->setWordWrap(true);
    backupRequested_ = new QCheckBox(tr("Create a backup at the next startup"));
    auto* restore = new QPushButton(tr("Verify and import backup..."));
    connect(restore,&QPushButton::clicked,this,&SettingsDialog::importVerifiedBackup);
    auto* hint = new QLabel(tr("Intervals are measured from the last successful backup, including time while the application is closed. "
        "To avoid inconsistent snapshots, backups run before background writers start, not while indexing. "
        "Save this setting and restart to create a backup manually. Existing manual copies are never rotated."));
    hint->setWordWrap(true);
    layout->addRow(backupEnabled_);
    layout->addRow(tr("Backup interval:"),backupInterval_);
    layout->addRow(tr("Automatic copies to keep:"),backupRetention_);
    layout->addRow(tr("Backup directory:"),pathRow);
    layout->addRow(tr("Last successful backup:"),backupLast_);
    layout->addRow(backupRequested_);
    layout->addRow(hint);
    layout->addRow(restore);
    connect(backupEnabled_,&QCheckBox::toggled,backupInterval_,&QWidget::setEnabled);
    return wrapInScrollArea(tab);
}

void SettingsDialog::importVerifiedBackup()
{
    if (!app_ || !app_->databaseHealthy() || !app_->databaseSync()) {
        QMessageBox::warning(this,tr("Database backup"),tr("Local database query failed"));
        return;
    }
    const QString path=QFileDialog::getOpenFileName(this,tr("Verify and import backup..."),
        backupPath_->text().isEmpty()?QDir(dataDirectory_).filePath("backups"):backupPath_->text(),
        tr("Database dump (*.ratsdb)"));
    if (path.isEmpty()) return;
    if (QMessageBox::question(this,tr("Database backup"),
        tr("Verify and merge this backup into the current database without applying content filters? "
           "No current table or backup will be deleted. For recovery from damage, use a separate empty data directory and preserve the original."),
        QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
    QString error;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool verified=rats::service::DatabaseBackup::verify(path,&error);
    QApplication::restoreOverrideCursor();
    if (!verified) {
        QMessageBox::warning(this,tr("Database backup"),tr("Backup verification failed: %1").arg(error));
        return;
    }
    rats::service::DatabaseSyncService::ImportOptions options;
    options.applyFilters=false;
    options.resume=false;
    options.removeWhenDone=false;
    if (!app_->databaseSync()->importFromFile(path,options,&error))
        QMessageBox::warning(this,tr("Database backup"),error);
    else
        QMessageBox::information(this,tr("Database backup"),tr("Verified backup import started. Progress is displayed in the main window."));
}

void SettingsDialog::loadSettings()
{
    if (!app_ || !app_->config())
        return;
    auto* config_ = app_->config();

    // General
    QString currentLang = config_->language();
    for (int i = 0; i < languageCombo_->count(); ++i) {
        if (languageCombo_->itemData(i).toString() == currentLang) {
            languageCombo_->setCurrentIndex(i);
            break;
        }
    }
    darkModeCheck_->setChecked(config_->darkMode());
    const QString fontFamily = config_->uiFontFamily();
    int fontIndex = fontFamily.isEmpty() ? 0 : fontFamilyCombo_->findData(fontFamily);
    if (fontIndex < 0) {
        // Not installed here (a config carried over from another machine): keep
        // it selectable, so saving the dialog does not quietly drop it.
        fontFamilyCombo_->addItem(fontFamily, fontFamily);
        fontIndex = fontFamilyCombo_->count() - 1;
    }
    fontFamilyCombo_->setCurrentIndex(fontIndex);
    fontScaleSpin_->setValue(config_->uiFontScale());
    autoStartCheck_->setChecked(AutoStartManager::isEnabled());
    startMinimizedCheck_->setChecked(config_->startMinimized());
    minimizeToTrayCheck_->setChecked(config_->trayOnMinimize());
    closeToTrayCheck_->setChecked(config_->trayOnClose());
    confirmExitCheck_->setChecked(config_->confirmExit());
    checkUpdatesCheck_->setChecked(config_->checkUpdatesOnStartup());
    safeSearchCheck_->setChecked(config_->safeSearch());
    searchTransliterationCheck_->setChecked(config_->searchTransliterationEnabled());
    searchHistoryCheck_->setChecked(config_->searchHistoryEnabled());
    updateSearchHistoryButton();

    // Network
    p2pPortSpin_->setValue(config_->p2pPort());
    dhtPortSpin_->setValue(config_->dhtPort());
    httpPortSpin_->setValue(config_->httpPort());
    restApiCheck_->setChecked(config_->restApiEnabled());
    ratsP2pCheck_->setChecked(config_->ratsP2pEnabled());
    p2pConnectionsSpin_->setValue(config_->p2pConnections());
    p2pReplicationCheck_->setChecked(config_->p2pReplication());
    p2pReplicationServerCheck_->setChecked(config_->p2pReplicationServer());
    databaseSharingCheck_->setChecked(config_->databaseSharing());

    // Indexer
    indexerCheck_->setChecked(config_->indexerEnabled());
    announceDiscoveryCheck_->setChecked(config_->announceDiscoveryEnabled());
    getPeersDiscoveryCheck_->setChecked(config_->getPeersDiscoveryEnabled());
    for (auto* check : {announceDiscoveryCheck_, getPeersDiscoveryCheck_, bep51Check_})
        check->setEnabled(indexerCheck_->isChecked());
    bep33Check_->setChecked(config_->bep33Enabled());
    bep51Check_->setChecked(config_->bep51Enabled());
    trackersCheck_->setChecked(config_->trackersEnabled());
    trackerInfoCheck_->setChecked(config_->trackerInfoEnabled());
    peerFeedCheck_->setChecked(config_->peerFeedEnabled());
    peerAnnouncementsCheck_->setChecked(config_->peerAnnouncementsEnabled());
    walkIntervalSpin_->setValue(config_->spiderWalkInterval());
    metadataGetPeersTimeoutSpin_->setValue(config_->spiderMetadataGetPeersTimeoutSecs());
    metadataAnnounceSampleTimeoutSpin_->setValue(config_->spiderMetadataAnnounceSampleTimeoutSecs());
    metadataConcurrencySpin_->setValue(config_->spiderMetadataConcurrency());
    metadataQueueSizeSpin_->setValue(config_->spiderMetadataQueueSize());
    spiderPoolSizeSpin_->setValue(config_->spiderPoolSize());

    // Filters
    maxFilesSpin_->setValue(config_->filtersMaxFiles());
    maxFilesSlider_->setValue(config_->filtersMaxFiles());
    regexEdit_->setText(config_->filtersNamingRegExp());
    regexNegativeCheck_->setChecked(config_->filtersNamingRegExpNegative());
    adultFilterCheck_->setChecked(config_->filtersAdultFilter());
    sizeMinSpin_->setValue(static_cast<int>(config_->filtersSizeMin() / (1024 * 1024)));
    sizeMaxSpin_->setValue(static_cast<int>(config_->filtersSizeMax() / (1024 * 1024)));

    // Content types
    QString currentContentTypes = config_->filtersContentType();
    QStringList enabledTypes = currentContentTypes.isEmpty()
        ? QStringList { "video", "audio", "pictures", "books", "application", "archive", "disc" }
        : currentContentTypes.split(",", Qt::SkipEmptyParts);

    videoCheck_->setChecked(enabledTypes.contains("video"));
    audioCheck_->setChecked(enabledTypes.contains("audio"));
    picturesCheck_->setChecked(enabledTypes.contains("pictures"));
    booksCheck_->setChecked(enabledTypes.contains("books"));
    appsCheck_->setChecked(enabledTypes.contains("application"));
    archivesCheck_->setChecked(enabledTypes.contains("archive"));
    discsCheck_->setChecked(enabledTypes.contains("disc"));

    // Private backups, independent of P2P database sharing.
    backupEnabled_->setChecked(config_->backupEnabled());
    backupInterval_->setEnabled(config_->backupEnabled());
    backupInterval_->setCurrentIndex(backupInterval_->findData(config_->backupIntervalHours()));
    backupRetention_->setCurrentIndex(backupRetention_->findData(config_->backupRetention()));
    backupPath_->setText(config_->backupDirectory());
    backupRequested_->setChecked(config_->backupRequested());
    rats::service::DatabaseBackup::Options backupOptions;
    backupOptions.dataDirectory=dataDirectory_;
    backupOptions.directory=config_->backupDirectory();
    const auto last=rats::service::DatabaseBackup::lastSuccessful(backupOptions);
    backupLast_->setText(last.isValid()?last.toLocalTime().toString(Qt::ISODate):tr("No verified backup yet"));

    // Storage
    downloadPathEdit_->setText(config_->downloadPath());
    logMaxSizeSpin_->setValue(config_->logMaxSizeMb());

    // Database - QSettings is the source of truth for the data directory (it has
    // to be readable before rats.json, which lives inside it, can be loaded).
    QSettings settings("RatsSearch", "RatsSearch");
    QString savedDataDir = settings.value("dataDirectory").toString();
    if (savedDataDir.isEmpty()) {
        savedDataDir = dataDirectory_; // Use runtime directory if not saved
    }
    dataPathEdit_->setText(savedDataDir);
}

void SettingsDialog::saveSettings()
{
    if (!app_ || !app_->config())
        return;
    auto* config_ = app_->config();

    QSettings settings("RatsSearch", "RatsSearch");

    // Track what changed for restart notification
    bool oldRatsP2p = config_->ratsP2pEnabled();
    int oldP2pPort = config_->p2pPort();
    int oldDhtPort = config_->dhtPort();
    int oldHttpPort = config_->httpPort();
    bool oldRestApi = config_->restApiEnabled();
    QString oldDataDir = settings.value("dataDirectory").toString();

    // Save General
    config_->setLanguage(languageCombo_->currentData().toString());
    config_->setDarkMode(darkModeCheck_->isChecked());
    config_->setUiFontFamily(fontFamilyCombo_->currentData().toString());
    config_->setUiFontScale(fontScaleSpin_->value());
    config_->setStartMinimized(startMinimizedCheck_->isChecked());
    config_->setTrayOnMinimize(minimizeToTrayCheck_->isChecked());
    config_->setTrayOnClose(closeToTrayCheck_->isChecked());
    config_->setConfirmExit(confirmExitCheck_->isChecked());
    config_->setCheckUpdatesOnStartup(checkUpdatesCheck_->isChecked());
    config_->setSafeSearch(safeSearchCheck_->isChecked());
    config_->setSearchTransliterationEnabled(searchTransliterationCheck_->isChecked());
    config_->setSearchHistoryEnabled(searchHistoryCheck_->isChecked());

    // Autostart lives in the OS (registry / .desktop / launch agent), which is its
    // only source of truth — loadSettings() reads it back from AutoStartManager.
    bool autoStartEnabled = autoStartCheck_->isChecked();
    if (autoStartEnabled != AutoStartManager::isEnabled()) {
        if (!AutoStartManager::setEnabled(autoStartEnabled)) {
            qWarning() << "Failed to" << (autoStartEnabled ? "enable" : "disable") << "autostart";
        }
    }

    // Save Network
    config_->setP2pPort(p2pPortSpin_->value());
    config_->setDhtPort(dhtPortSpin_->value());
    config_->setHttpPort(httpPortSpin_->value());
    config_->setRestApiEnabled(restApiCheck_->isChecked());
    config_->setRatsP2pEnabled(ratsP2pCheck_->isChecked());
    config_->setP2pConnections(p2pConnectionsSpin_->value());
    config_->setP2pReplication(p2pReplicationCheck_->isChecked());
    config_->setP2pReplicationServer(p2pReplicationServerCheck_->isChecked());
    config_->setDatabaseSharing(databaseSharingCheck_->isChecked());

    // Save Indexer
    config_->fromJson(QJsonObject{
        {"indexer", indexerCheck_->isChecked()},
        {"announceDiscoveryEnabled", announceDiscoveryCheck_->isChecked()},
        {"getPeersDiscoveryEnabled", getPeersDiscoveryCheck_->isChecked()},
        {"bep51Enabled", bep51Check_->isChecked()},
        {"spider.metadataGetPeersTimeoutSecs", metadataGetPeersTimeoutSpin_->value()},
        {"spider.metadataAnnounceSampleTimeoutSecs", metadataAnnounceSampleTimeoutSpin_->value()},
        {"spider.metadataConcurrency", metadataConcurrencySpin_->value()},
        {"spider.metadataQueueSize", metadataQueueSizeSpin_->value()},
        {"spider.poolSize", spiderPoolSizeSpin_->value()}
    });
    config_->setBep33Enabled(bep33Check_->isChecked());
    config_->setTrackersEnabled(trackersCheck_->isChecked());
    config_->setTrackerInfoEnabled(trackerInfoCheck_->isChecked());
    config_->setPeerFeedEnabled(peerFeedCheck_->isChecked());
    config_->setPeerAnnouncementsEnabled(peerAnnouncementsCheck_->isChecked());
    config_->setSpiderWalkInterval(walkIntervalSpin_->value());

    // Save Filters
    config_->setFiltersMaxFiles(maxFilesSpin_->value());
    config_->setFiltersNamingRegExp(regexEdit_->text());
    config_->setFiltersNamingRegExpNegative(regexNegativeCheck_->isChecked());
    config_->setFiltersAdultFilter(adultFilterCheck_->isChecked());
    config_->setFiltersSizeMin(static_cast<qint64>(sizeMinSpin_->value()) * 1024 * 1024);
    config_->setFiltersSizeMax(static_cast<qint64>(sizeMaxSpin_->value()) * 1024 * 1024);

    config_->setFiltersContentType(selectedContentTypes());

    config_->setLogMaxSizeMb(logMaxSizeSpin_->value());
    config_->setValue("backupEnabled",backupEnabled_->isChecked());
    config_->setValue("backupIntervalHours",backupInterval_->currentData());
    config_->setValue("backupRetention",backupRetention_->currentData());
    config_->setValue("backupDirectory",backupPath_->text().trimmed());
    config_->setBackupRequested(backupRequested_->isChecked());

    // Save Download Path
    QString newDownloadPath = downloadPathEdit_->text();
    if (!newDownloadPath.isEmpty()) {
        config_->setDownloadPath(newDownloadPath);
    }

    // Save Data Directory to QSettings, where main.cpp reads it at startup.
    QString newDataDir = dataPathEdit_->text();
    if (!newDataDir.isEmpty()) {
        settings.setValue("dataDirectory", newDataDir);
    }

    // Check if restart needed (only for settings that can't be applied at
    // runtime)
    needsRestart_ = (ratsP2pCheck_->isChecked() != oldRatsP2p) || (p2pPortSpin_->value() != oldP2pPort) || (dhtPortSpin_->value() != oldDhtPort)
        || (httpPortSpin_->value() != oldHttpPort) || (restApiCheck_->isChecked() != oldRestApi)
        || (newDataDir != oldDataDir && !newDataDir.isEmpty());

    // Save config to file
    config_->save();
}

QString SettingsDialog::selectedContentTypes() const
{
    QStringList contentTypes;
    if (videoCheck_->isChecked())
        contentTypes << "video";
    if (audioCheck_->isChecked())
        contentTypes << "audio";
    if (picturesCheck_->isChecked())
        contentTypes << "pictures";
    if (booksCheck_->isChecked())
        contentTypes << "books";
    if (appsCheck_->isChecked())
        contentTypes << "application";
    if (archivesCheck_->isChecked())
        contentTypes << "archive";
    if (discsCheck_->isChecked())
        contentTypes << "disc";

    // Every box ticked means "no type filter" — the same as none at all.
    return contentTypes.size() == 7 ? QString() : contentTypes.join(QLatin1Char(','));
}

QJsonObject SettingsDialog::currentFilters() const
{
    return QJsonObject { { "maxFiles", maxFilesSpin_->value() }, { "namingRegExp", regexEdit_->text() },
        { "namingRegExpNegative", regexNegativeCheck_->isChecked() }, { "adultFilter", adultFilterCheck_->isChecked() },
        { "sizeMin", static_cast<double>(static_cast<qint64>(sizeMinSpin_->value()) * 1024 * 1024) },
        { "sizeMax", static_cast<double>(static_cast<qint64>(sizeMaxSpin_->value()) * 1024 * 1024) },
        { "contentType", selectedContentTypes() } };
}

// =============================================================================
// Slots
// =============================================================================

void SettingsDialog::runCleanup(bool dryRun)
{
    const QString regexError = rats::common::nameRegexError(regexEdit_->text());
    if (!regexError.isEmpty()) {
        QMessageBox::warning(this, tr("Invalid name filter"), tr("Correct the regular expression before continuing:\n%1").arg(regexError));
        regexEdit_->setFocus();
        return;
    }
    cleanupProgressBar_->setVisible(false);
    cleanupProgress_->setObjectName("cleanupProgressLabel");
    cleanupProgress_->setText(dryRun ? tr("Checking torrents against filters...") : tr("Cleaning torrents..."));
    QApplication::processEvents(); // paint the status before the synchronous
                                   // sweep

    app_->api()->call(QStringLiteral("torrent.cleanup"), { { "dryRun", dryRun }, { "filters", currentFilters() } },
        [this, dryRun](const rats::Result& r) {
            if (!r.ok()) {
                cleanupProgress_->setText(tr("Cleanup failed: %1").arg(r.error()));
                return;
            }
            const QJsonObject data = r.data().toObject();
            const int matched = data["matched"].toInt();
            const int scanned = data["scanned"].toInt();
            cleanupProgress_->setText(dryRun
                    ? tr("%n of %1 torrent(s) don't match the current filters.", nullptr, matched).arg(scanned)
                    : tr("Removed %n torrent(s) that didn't match the filters.", nullptr, matched));
        });
}

void SettingsDialog::onCheckTorrentsClicked()
{
    runCleanup(/*dryRun*/ true);
}

void SettingsDialog::onCleanTorrentsClicked()
{
    runCleanup(/*dryRun*/ false);
}

void SettingsDialog::onBrowseDataPath()
{
    QString dir = QFileDialog::getExistingDirectory(this, tr("Select Data Directory"), dataDirectory_);
    if (!dir.isEmpty()) {
        dataPathEdit_->setText(dir);
    }
}

void SettingsDialog::onAccepted()
{
    if (!backupPath_->text().trimmed().isEmpty() && !QDir::isAbsolutePath(backupPath_->text().trimmed())) {
        QMessageBox::warning(this,tr("Database backup"),tr("Choose an absolute backup directory."));
        return;
    }
    const QString regexError = rats::common::nameRegexError(regexEdit_->text());
    if (!regexError.isEmpty()) {
        QMessageBox::warning(this, tr("Invalid name filter"), tr("Correct the regular expression before continuing:\n%1").arg(regexError));
        regexEdit_->setFocus();
        return;
    }
    saveSettings();
    accept();
}
