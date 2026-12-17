#include "widgets/DashboardWidget.h"
#include "widgets/DeviceCardWidget.h"

#include <QColor>
#include <QDateTime>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayoutItem>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace smarthome::ui {

namespace {
constexpr int kLogicalGridColumns = 6;

int canonicalRank(const QString &name) {
    if (name == QStringLiteral("Lamp1")) {
        return 0;
    }
    if (name == QStringLiteral("Therm1")) {
        return 1;
    }
    if (name == QStringLiteral("Plug1")) {
        return 2;
    }
    if (name == QStringLiteral("Rad1")) {
        return 3;
    }
    if (name == QStringLiteral("Hygro1")) {
        return 4;
    }
    return 100;
}

QPushButton *createScenarioButton(const QString &text, const QString &objectName, QWidget *parent) {
    auto *btn = new QPushButton(text, parent);
    btn->setObjectName(objectName);
    btn->setCursor(Qt::PointingHandCursor);
    return btn;
}
} // namespace

DashboardWidget::DashboardWidget(QWidget *parent)
    : QWidget(parent)
    , summaryLabel_(new QLabel(tr("Устройства: 0 | Онлайн: 0"), this))
    , refreshButton_(new QPushButton(tr("Обновить"), this))
    , gridHost_(new QWidget(this))
    , cardsGrid_(new QGridLayout())
    , onlineTimeoutTimer_(new QTimer(this)) {
    summaryLabel_->setObjectName(QStringLiteral("dashboardSummary"));
    refreshButton_->setObjectName(QStringLiteral("refreshDevicesButton"));
    refreshButton_->setCursor(Qt::PointingHandCursor);
    gridHost_->setObjectName(QStringLiteral("dashboardGridHost"));

    connect(refreshButton_, &QPushButton::clicked, this, &DashboardWidget::refreshRequested);
    onlineTimeoutTimer_->setInterval(1000);
    connect(onlineTimeoutTimer_, &QTimer::timeout, this, &DashboardWidget::checkDeviceTimeouts);
    onlineTimeoutTimer_->start();

    QFrame *heroBanner = createHeroBanner();

    auto *toolbarLayout = new QHBoxLayout();
    toolbarLayout->setContentsMargins(4, 0, 4, 0);
    toolbarLayout->addWidget(summaryLabel_);
    toolbarLayout->addStretch(1);
    toolbarLayout->addWidget(refreshButton_);

    cardsGrid_->setContentsMargins(4, 4, 4, 12);
    cardsGrid_->setSpacing(16);
    cardsGrid_->setAlignment(Qt::AlignTop);

    auto *hostLayout = new QVBoxLayout(gridHost_);
    hostLayout->setContentsMargins(8, 4, 8, 12);
    hostLayout->setSpacing(16);
    hostLayout->addWidget(heroBanner);
    hostLayout->addLayout(toolbarLayout);
    hostLayout->addLayout(cardsGrid_, 1);

    auto *scrollArea = new QScrollArea(this);
    scrollArea->setObjectName(QStringLiteral("dashboardScrollArea"));
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setWidget(gridHost_);

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);
    rootLayout->addWidget(scrollArea, 1);

    updateHeroSummary();
}

QFrame *DashboardWidget::createHeroBanner() {
    auto *banner = new QFrame(gridHost_);
    banner->setObjectName(QStringLiteral("dashboardHeroBanner"));
    banner->setMinimumHeight(168);

    auto *shadow = new QGraphicsDropShadowEffect(banner);
    shadow->setBlurRadius(24);
    shadow->setOffset(0, 4);
    shadow->setColor(QColor(24, 24, 27, 18));
    banner->setGraphicsEffect(shadow);

    auto *titleLabel = new QLabel(tr("Мой умный дом"), banner);
    titleLabel->setObjectName(QStringLiteral("heroTitleLabel"));

    heroStatsLabel_ = new QLabel(banner);
    heroStatsLabel_->setObjectName(QStringLiteral("heroSubtitleLabel"));
    heroStatsLabel_->setWordWrap(true);

    auto *morningBtn = createScenarioButton(tr("☀ Утро"), QStringLiteral("scenarioMorningBtn"), banner);
    auto *cozyBtn = createScenarioButton(tr("🛋 Уют"), QStringLiteral("scenarioCozyBtn"), banner);
    auto *nightBtn = createScenarioButton(tr("🌙 Ночь"), QStringLiteral("scenarioNightBtn"), banner);

    connect(morningBtn, &QPushButton::clicked, this, [this]() {
        emit commandRequested(QStringLiteral("Lamp1"), smarthome::net::CommandRequest{
            QStringLiteral("ON"), std::nullopt, std::nullopt});
        emit commandRequested(QStringLiteral("Lamp1"), smarthome::net::CommandRequest{
            QStringLiteral("SET_BRIGHTNESS"), 80.0, std::nullopt});
        emit commandRequested(QStringLiteral("Therm1"), smarthome::net::CommandRequest{
            QStringLiteral("SET_MODE"), std::nullopt, QStringLiteral("HEAT")});
        emit commandRequested(QStringLiteral("Therm1"), smarthome::net::CommandRequest{
            QStringLiteral("SET_TEMPERATURE"), 22.0, std::nullopt});
    });

    connect(cozyBtn, &QPushButton::clicked, this, [this]() {
        emit commandRequested(QStringLiteral("Lamp1"), smarthome::net::CommandRequest{
            QStringLiteral("ON"), std::nullopt, std::nullopt});
        emit commandRequested(QStringLiteral("Lamp1"), smarthome::net::CommandRequest{
            QStringLiteral("SET_BRIGHTNESS"), 40.0, std::nullopt});
        emit commandRequested(QStringLiteral("Therm1"), smarthome::net::CommandRequest{
            QStringLiteral("SET_MODE"), std::nullopt, QStringLiteral("HEAT")});
        emit commandRequested(QStringLiteral("Therm1"), smarthome::net::CommandRequest{
            QStringLiteral("SET_TEMPERATURE"), 23.5, std::nullopt});
    });

    connect(nightBtn, &QPushButton::clicked, this, [this]() {
        emit commandRequested(QStringLiteral("Lamp1"), smarthome::net::CommandRequest{
            QStringLiteral("OFF"), std::nullopt, std::nullopt});
        emit commandRequested(QStringLiteral("Plug1"), smarthome::net::CommandRequest{
            QStringLiteral("OFF"), std::nullopt, std::nullopt});
    });

    auto *scenariosRow = new QHBoxLayout();
    scenariosRow->setSpacing(10);
    scenariosRow->addWidget(morningBtn);
    scenariosRow->addWidget(cozyBtn);
    scenariosRow->addWidget(nightBtn);
    scenariosRow->addStretch(1);

    auto *leftCol = new QVBoxLayout();
    leftCol->setContentsMargins(26, 20, 0, 20);
    leftCol->setSpacing(8);
    leftCol->addStretch(1);
    leftCol->addWidget(titleLabel);
    leftCol->addWidget(heroStatsLabel_);
    leftCol->addSpacing(6);
    leftCol->addLayout(scenariosRow);
    leftCol->addStretch(1);

    auto *roomImageLabel = new QLabel(banner);
    roomImageLabel->setObjectName(QStringLiteral("heroRoomImage"));
    roomImageLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    const QPixmap roomPix(QStringLiteral(":/icons/hero_room.png"));
    if (!roomPix.isNull()) {
        roomImageLabel->setPixmap(roomPix.scaledToHeight(176, Qt::SmoothTransformation));
    }

    auto *bannerLayout = new QHBoxLayout(banner);
    bannerLayout->setContentsMargins(0, 0, 0, 0);
    bannerLayout->setSpacing(12);
    bannerLayout->addLayout(leftCol, 1);
    bannerLayout->addWidget(roomImageLabel, 0, Qt::AlignRight | Qt::AlignVCenter);

    return banner;
}

int DashboardWidget::onlineCount() const {
    int count = 0;
    for (auto it = cardsByName_.cbegin(); it != cardsByName_.cend(); ++it) {
        if (it.value()->isOnline()) {
            ++count;
        }
    }
    return count;
}

DeviceCardWidget *DashboardWidget::cardForDevice(const QString &deviceName) const {
    return cardsByName_.value(deviceName, nullptr);
}

QString DashboardWidget::summaryText() const {
    return summaryLabel_->text();
}

void DashboardWidget::setDevices(const QVector<smarthome::net::DeviceStatus> &devices) {
    bool layoutChanged = false;
    for (const auto &status : devices) {
        if (status.deviceName.isEmpty()) {
            continue;
        }
        const bool existed = cardsByName_.contains(status.deviceName);
        DeviceCardWidget *card = getOrCreateCard(status.deviceName, status.deviceType);
        card->updateFromStatus(status);
        if (status.telemetry.has_value()) {
            trackEnvironmentMetrics(*status.telemetry);
        }
        if (!existed) {
            layoutChanged = true;
        }
    }

    if (layoutChanged) {
        relayoutCards();
    }
    updateSummary();
}

void DashboardWidget::setOnlineTimeoutMs(qint64 timeoutMs) {
    onlineTimeoutMs_ = qMax<qint64>(100, timeoutMs);
    onlineTimeoutTimer_->setInterval(
        static_cast<int>(qBound(qint64{50}, onlineTimeoutMs_ / 4, qint64{1000})));
}

void DashboardWidget::syncOnlineDevices(const QStringList &onlineDevices) {
    bool changed = false;
    for (auto it = cardsByName_.begin(); it != cardsByName_.end(); ++it) {
        DeviceCardWidget *card = it.value();
        const bool shouldBeOnline = onlineDevices.contains(it.key());
        if (card->isOnline() != shouldBeOnline) {
            card->setOnline(shouldBeOnline);
            changed = true;
        }
    }
    if (changed) {
        updateSummary();
    }
}

void DashboardWidget::checkDeviceTimeouts() {
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    bool changed = false;
    for (auto it = cardsByName_.begin(); it != cardsByName_.end(); ++it) {
        DeviceCardWidget *card = it.value();
        if (!card->isOnline()) {
            continue;
        }
        const qint64 lastMs = card->lastOnlineActivityMs();
        if (lastMs > 0 && (nowMs - lastMs) > onlineTimeoutMs_) {
            card->setOnline(false);
            changed = true;
        }
    }
    if (changed) {
        updateSummary();
    }
}

void DashboardWidget::updateTelemetry(const smarthome::net::DeviceTelemetry &telemetry) {
    if (telemetry.deviceName.isEmpty()) {
        return;
    }

    const bool existed = cardsByName_.contains(telemetry.deviceName);
    DeviceCardWidget *card = getOrCreateCard(telemetry.deviceName, telemetry.deviceType);
    card->applyLiveTelemetry(telemetry, onlineTimeoutMs_);
    trackEnvironmentMetrics(telemetry);

    if (!existed) {
        relayoutCards();
    }
    updateSummary();
}

void DashboardWidget::trackEnvironmentMetrics(const smarthome::net::DeviceTelemetry &telemetry) {
    if (telemetry.deviceType == QStringLiteral("Thermostat")) {
        latestThermTemp_ = telemetry.currentTemperature;
    } else if (telemetry.deviceType == QStringLiteral("Hygrometer")) {
        latestHygroHumidity_ = telemetry.currentHumidity;
    }
}

DeviceCardWidget *DashboardWidget::getOrCreateCard(const QString &deviceName, const QString &deviceType) {
    if (DeviceCardWidget *existing = cardsByName_.value(deviceName, nullptr)) {
        return existing;
    }
    auto *card = new DeviceCardWidget(deviceName, deviceType, gridHost_);
    connect(card, &DeviceCardWidget::commandRequested,
            this, &DashboardWidget::commandRequested);
    cardsByName_.insert(deviceName, card);
    return card;
}

void DashboardWidget::relayoutCards() {
    while (QLayoutItem *item = cardsGrid_->takeAt(0)) {
        delete item;
    }

    const QStringList names = orderedDeviceNames(cardsByName_);
    if (names.size() == 5) {
        for (int i = 0; i < 3; ++i) {
            cardsGrid_->addWidget(cardsByName_.value(names.at(i)), 0, i * 2, 1, 2);
        }
        for (int i = 3; i < 5; ++i) {
            cardsGrid_->addWidget(cardsByName_.value(names.at(i)), 1, (i - 3) * 3, 1, 3);
        }
    } else {
        int index = 0;
        for (const QString &name : names) {
            DeviceCardWidget *card = cardsByName_.value(name);
            const int row = index / 3;
            const int col = (index % 3) * 2;
            cardsGrid_->addWidget(card, row, col, 1, 2);
            ++index;
        }
    }

    for (int col = 0; col < kLogicalGridColumns; ++col) {
        cardsGrid_->setColumnStretch(col, 1);
    }
}

void DashboardWidget::updateSummary() {
    summaryLabel_->setText(
        tr("Устройства: %1 | Онлайн: %2").arg(cardsByName_.size()).arg(onlineCount()));
    updateHeroSummary();
}

void DashboardWidget::updateHeroSummary() {
    if (heroStatsLabel_ == nullptr) {
        return;
    }
    QStringList parts;
    if (latestThermTemp_.has_value()) {
        parts.append(QStringLiteral("%1 °C").arg(*latestThermTemp_, 0, 'f', 1));
    }
    if (latestHygroHumidity_.has_value()) {
        parts.append(tr("%1 % влажность").arg(*latestHygroHumidity_, 0, 'f', 1));
    }
    parts.append(tr("Онлайн: %1 из %2").arg(onlineCount()).arg(cardsByName_.size()));
    if (!latestThermTemp_.has_value() && !latestHygroHumidity_.has_value() && cardsByName_.isEmpty()) {
        parts.append(tr("Ожидание данных"));
    }
    heroStatsLabel_->setText(parts.join(QStringLiteral("  ·  ")));
}

QStringList DashboardWidget::orderedDeviceNames(const QHash<QString, DeviceCardWidget *> &cards) {
    QStringList names = cards.keys();
    std::sort(names.begin(), names.end(), [](const QString &a, const QString &b) {
        const int rankA = canonicalRank(a);
        const int rankB = canonicalRank(b);
        if (rankA != rankB) {
            return rankA < rankB;
        }
        return a < b;
    });
    return names;
}

} // namespace smarthome::ui
