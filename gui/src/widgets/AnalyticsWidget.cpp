#include "widgets/AnalyticsWidget.h"

#include <QAbstractItemView>
#include <QBrush>
#include <QChart>
#include <QChartView>
#include <QColor>
#include <QComboBox>
#include <QCursor>
#include <QDateTime>
#include <QDateTimeAxis>
#include <QDateTimeEdit>
#include <QFont>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPen>
#include <QPushButton>
#include <QSet>
#include <QSplineSeries>
#include <QSplitter>
#include <QStyle>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QToolTip>
#include <QVBoxLayout>
#include <QValueAxis>

#include <algorithm>
#include <limits>

namespace smarthome::ui {

namespace {
constexpr int kHistoryChartLimit = 1000;
constexpr int kHistoryTableLimit = 100;
constexpr int kPreset15Min = 15;
constexpr int kPreset1Hour = 60;
constexpr int kPreset24Hours = 24 * 60;
constexpr int kPresetCustom = -1;

struct SeriesSpec {
    QString yAxisTitle;
    QString primaryLabel;
    QString secondaryLabel;
    QString unitSuffix;
    bool hasSecondary = false;
};

SeriesSpec chartSpecForType(const QString &deviceType) {
    if (deviceType == QStringLiteral("Thermostat")) {
        return {QStringLiteral("Температура (°C)"),
                QStringLiteral("Текущая температура (°C)"),
                QStringLiteral("Целевая температура (°C)"),
                QStringLiteral(" °C"),
                true};
    }
    if (deviceType == QStringLiteral("Hygrometer")) {
        return {QStringLiteral("Влажность (%)"),
                QStringLiteral("Влажность (%)"),
                {},
                QStringLiteral(" %"),
                false};
    }
    if (deviceType == QStringLiteral("Plug")) {
        return {QStringLiteral("Мощность (Вт)"),
                QStringLiteral("Потребляемая мощность (Вт)"),
                {},
                QStringLiteral(" Вт"),
                false};
    }
    if (deviceType == QStringLiteral("Radiator")) {
        return {QStringLiteral("Клапан (%)"),
                QStringLiteral("Уровень клапана (%)"),
                {},
                QStringLiteral(" %"),
                false};
    }
    if (deviceType == QStringLiteral("Lamp")) {
        return {QStringLiteral("Яркость (%)"),
                QStringLiteral("Яркость (%)"),
                {},
                QStringLiteral(" %"),
                false};
    }
    return {QStringLiteral("Значение"), QStringLiteral("Значение"), {}, QString(), false};
}

double extractPrimaryMetric(const QString &deviceType, const smarthome::net::DeviceTelemetry &t) {
    if (deviceType == QStringLiteral("Thermostat")) {
        return t.currentTemperature;
    }
    if (deviceType == QStringLiteral("Hygrometer")) {
        return t.currentHumidity;
    }
    if (deviceType == QStringLiteral("Plug")) {
        return t.currentPower;
    }
    if (deviceType == QStringLiteral("Radiator")) {
        return static_cast<double>(t.currentValveLevel);
    }
    if (deviceType == QStringLiteral("Lamp")) {
        return static_cast<double>(t.brightness);
    }
    return t.isOn ? 1.0 : 0.0;
}

double extractSecondaryMetric(const QString &deviceType, const smarthome::net::DeviceTelemetry &t) {
    if (deviceType == QStringLiteral("Thermostat")) {
        return t.targetTemperature;
    }
    return 0.0;
}

void applySoftCardShadow(QWidget *card) {
    auto *shadow = new QGraphicsDropShadowEffect(card);
    shadow->setBlurRadius(20);
    shadow->setOffset(0, 4);
    shadow->setColor(QColor(24, 24, 27, 18));
    card->setGraphicsEffect(shadow);
}

QPushButton *createPresetPillButton(const QString &text, QWidget *parent) {
    auto *btn = new QPushButton(text, parent);
    btn->setObjectName(QStringLiteral("presetPillButton"));
    btn->setCursor(Qt::PointingHandCursor);
    return btn;
}
} // namespace

AnalyticsWidget::AnalyticsWidget(QWidget *parent)
    : QWidget(parent)
    , deviceCombo_(new QComboBox(this))
    , presetCombo_(new QComboBox(this))
    , startDateTimeEdit_(new QDateTimeEdit(this))
    , endDateTimeEdit_(new QDateTimeEdit(this))
    , refreshButton_(new QPushButton(tr("Обновить"), this))
    , chartStatusLabel_(new QLabel(tr("Выберите устройство и интервал"), this))
    , chart_(new QChart())
    , chartView_(new QChartView(chart_, this))
    , eventsTable_(new QTableWidget(this)) {
    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(8, 4, 8, 8);
    rootLayout->setSpacing(14);

    setupHeader(rootLayout);
    setupFilterBar(rootLayout);
    setupChartAndTable(rootLayout);

    applyPresetRange(kPreset1Hour);
    syncPresetPillStates(kPreset1Hour);
    renderDeviceChart();
}

void AnalyticsWidget::setupHeader(QVBoxLayout *rootLayout) {
    auto *headerLayout = new QVBoxLayout();
    headerLayout->setContentsMargins(4, 0, 4, 0);
    headerLayout->setSpacing(2);

    auto *title = new QLabel(tr("Аналитика и история"), this);
    title->setObjectName(QStringLiteral("pageTitleLabel"));

    auto *subtitle = new QLabel(tr("Графики датчиков и журнал событий"), this);
    subtitle->setObjectName(QStringLiteral("pageSubtitleLabel"));

    headerLayout->addWidget(title);
    headerLayout->addWidget(subtitle);
    rootLayout->addLayout(headerLayout);
}

void AnalyticsWidget::setupFilterBar(QVBoxLayout *rootLayout) {
    auto *filterCard = new QFrame(this);
    filterCard->setObjectName(QStringLiteral("analyticsFilterCard"));
    applySoftCardShadow(filterCard);

    deviceCombo_->setObjectName(QStringLiteral("analyticsDeviceCombo"));
    deviceCombo_->addItems({
        QStringLiteral("Therm1"),
        QStringLiteral("Hygro1"),
        QStringLiteral("Plug1"),
        QStringLiteral("Rad1"),
        QStringLiteral("Lamp1"),
    });

    presetCombo_->setObjectName(QStringLiteral("analyticsPresetCombo"));
    presetCombo_->addItem(tr("Последние 15 мин"), kPreset15Min);
    presetCombo_->addItem(tr("Последний 1 час"), kPreset1Hour);
    presetCombo_->addItem(tr("Последние 24 часа"), kPreset24Hours);
    presetCombo_->addItem(tr("Произвольный интервал"), kPresetCustom);
    presetCombo_->setCurrentIndex(1);

    preset15mBtn_ = createPresetPillButton(tr("15 мин"), filterCard);
    preset1hBtn_ = createPresetPillButton(tr("1 час"), filterCard);
    preset24hBtn_ = createPresetPillButton(tr("24 часа"), filterCard);

    auto *pillsFrame = new QFrame(filterCard);
    pillsFrame->setObjectName(QStringLiteral("presetPillsContainer"));
    auto *pillsLayout = new QHBoxLayout(pillsFrame);
    pillsLayout->setContentsMargins(4, 4, 4, 4);
    pillsLayout->setSpacing(4);
    pillsLayout->addWidget(preset15mBtn_);
    pillsLayout->addWidget(preset1hBtn_);
    pillsLayout->addWidget(preset24hBtn_);

    startDateTimeEdit_->setObjectName(QStringLiteral("analyticsStartDateTime"));
    startDateTimeEdit_->setDisplayFormat(QStringLiteral("dd.MM.yyyy HH:mm:ss"));
    startDateTimeEdit_->setCalendarPopup(true);

    endDateTimeEdit_->setObjectName(QStringLiteral("analyticsEndDateTime"));
    endDateTimeEdit_->setDisplayFormat(QStringLiteral("dd.MM.yyyy HH:mm:ss"));
    endDateTimeEdit_->setCalendarPopup(true);

    refreshButton_->setObjectName(QStringLiteral("analyticsRefreshButton"));
    refreshButton_->setCursor(Qt::PointingHandCursor);

    auto *topRow = new QHBoxLayout();
    topRow->setSpacing(10);
    auto *devLabel = new QLabel(tr("Устройство:"), filterCard);
    devLabel->setObjectName(QStringLiteral("filterFieldLabel"));
    topRow->addWidget(devLabel);
    topRow->addWidget(deviceCombo_);
    topRow->addWidget(pillsFrame);
    topRow->addStretch(1);
    topRow->addWidget(refreshButton_);

    auto *bottomRow = new QHBoxLayout();
    bottomRow->setSpacing(10);
    auto *presetLabel = new QLabel(tr("Интервал:"), filterCard);
    presetLabel->setObjectName(QStringLiteral("filterFieldLabel"));
    auto *fromLabel = new QLabel(tr("С:"), filterCard);
    fromLabel->setObjectName(QStringLiteral("filterFieldLabel"));
    auto *toLabel = new QLabel(tr("По:"), filterCard);
    toLabel->setObjectName(QStringLiteral("filterFieldLabel"));

    bottomRow->addWidget(presetLabel);
    bottomRow->addWidget(presetCombo_);
    bottomRow->addWidget(fromLabel);
    bottomRow->addWidget(startDateTimeEdit_);
    bottomRow->addWidget(toLabel);
    bottomRow->addWidget(endDateTimeEdit_);
    bottomRow->addStretch(1);

    auto *cardLayout = new QVBoxLayout(filterCard);
    cardLayout->setContentsMargins(16, 14, 16, 14);
    cardLayout->setSpacing(10);
    cardLayout->addLayout(topRow);
    cardLayout->addLayout(bottomRow);

    rootLayout->addWidget(filterCard);

    connect(preset15mBtn_, &QPushButton::clicked, this, [this]() { selectPresetMinutes(kPreset15Min); });
    connect(preset1hBtn_, &QPushButton::clicked, this, [this]() { selectPresetMinutes(kPreset1Hour); });
    connect(preset24hBtn_, &QPushButton::clicked, this, [this]() { selectPresetMinutes(kPreset24Hours); });

    connect(presetCombo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (updatingRange_) {
            return;
        }
        const int minutes = presetCombo_->itemData(idx).toInt();
        syncPresetPillStates(minutes);
        if (minutes > 0) {
            applyPresetRange(minutes);
            requestRefresh();
        }
    });

    auto onManualDateChanged = [this]() {
        if (updatingRange_) {
            return;
        }
        updatingRange_ = true;
        const int customIdx = presetCombo_->findData(kPresetCustom);
        if (customIdx >= 0) {
            presetCombo_->setCurrentIndex(customIdx);
        }
        syncPresetPillStates(kPresetCustom);
        updatingRange_ = false;
    };
    connect(startDateTimeEdit_, &QDateTimeEdit::dateTimeChanged, this, onManualDateChanged);
    connect(endDateTimeEdit_, &QDateTimeEdit::dateTimeChanged, this, onManualDateChanged);

    connect(deviceCombo_, &QComboBox::currentTextChanged, this, [this](const QString &) {
        requestRefresh();
    });
    connect(refreshButton_, &QPushButton::clicked, this, &AnalyticsWidget::requestRefresh);
}

void AnalyticsWidget::setupChartAndTable(QVBoxLayout *rootLayout) {
    chartStatusLabel_->setObjectName(QStringLiteral("analyticsChartStatus"));
    kpiLabel_ = new QLabel(tr("Нет данных"), this);
    kpiLabel_->setObjectName(QStringLiteral("analyticsKpiLabel"));

    chart_->setTitle(tr("История телеметрии"));
    QFont titleFont = chart_->titleFont();
    titleFont.setPointSize(11);
    titleFont.setBold(true);
    chart_->setTitleFont(titleFont);
    chart_->setTitleBrush(QBrush(QColor(0x18, 0x18, 0x1b)));
    chart_->setBackgroundVisible(false);
    chart_->setMargins(QMargins(6, 4, 6, 4));
    chart_->legend()->setVisible(true);
    chart_->legend()->setAlignment(Qt::AlignTop);
    chart_->legend()->setLabelColor(QColor(0x4b, 0x55, 0x63));

    chartView_->setObjectName(QStringLiteral("analyticsChartView"));
    chartView_->setFrameShape(QFrame::NoFrame);
    chartView_->setRenderHint(QPainter::Antialiasing);
    chartView_->setMinimumHeight(240);

    auto *chartCard = new QFrame(this);
    chartCard->setObjectName(QStringLiteral("analyticsChartCard"));
    applySoftCardShadow(chartCard);

    auto *chartHeader = new QHBoxLayout();
    chartHeader->setSpacing(10);
    chartHeader->addWidget(chartStatusLabel_, 1);
    chartHeader->addWidget(kpiLabel_, 0, Qt::AlignRight);

    auto *chartCardLayout = new QVBoxLayout(chartCard);
    chartCardLayout->setContentsMargins(16, 14, 16, 12);
    chartCardLayout->setSpacing(6);
    chartCardLayout->addLayout(chartHeader);
    chartCardLayout->addWidget(chartView_, 1);

    eventsTable_->setObjectName(QStringLiteral("analyticsEventsTable"));
    eventsTable_->setColumnCount(5);
    eventsTable_->setHorizontalHeaderLabels({
        tr("Время"),
        tr("Устройство"),
        tr("Тип"),
        tr("Состояние"),
        tr("Показатели"),
    });
    eventsTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    eventsTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    eventsTable_->setAlternatingRowColors(true);
    eventsTable_->setShowGrid(false);
    eventsTable_->setFrameShape(QFrame::NoFrame);
    eventsTable_->verticalHeader()->setVisible(false);
    eventsTable_->verticalHeader()->setDefaultSectionSize(38);
    eventsTable_->horizontalHeader()->setStretchLastSection(true);
    eventsTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    eventsTable_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    eventsTable_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    eventsTable_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);

    auto *tableCard = new QFrame(this);
    tableCard->setObjectName(QStringLiteral("analyticsTableCard"));
    applySoftCardShadow(tableCard);

    auto *tableLayout = new QVBoxLayout(tableCard);
    tableLayout->setContentsMargins(16, 14, 16, 14);
    tableLayout->setSpacing(10);
    auto *tableTitle = new QLabel(tr("Журнал последних событий"), tableCard);
    tableTitle->setObjectName(QStringLiteral("analyticsTableTitle"));
    tableLayout->addWidget(tableTitle);
    tableLayout->addWidget(eventsTable_, 1);

    auto *splitter = new QSplitter(Qt::Vertical, this);
    splitter->setObjectName(QStringLiteral("analyticsSplitter"));
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(10);
    splitter->addWidget(chartCard);
    splitter->addWidget(tableCard);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);

    rootLayout->addWidget(splitter, 1);
}

QString AnalyticsWidget::selectedDeviceName() const {
    return deviceCombo_->currentText();
}

qint64 AnalyticsWidget::startTimestampMs() const {
    return startDateTimeEdit_->dateTime().toMSecsSinceEpoch();
}

qint64 AnalyticsWidget::endTimestampMs() const {
    return endDateTimeEdit_->dateTime().toMSecsSinceEpoch();
}

void AnalyticsWidget::applyPresetRange(int presetMinutes) {
    updatingRange_ = true;
    const QDateTime now = QDateTime::currentDateTime();
    endDateTimeEdit_->setDateTime(now);
    startDateTimeEdit_->setDateTime(now.addSecs(-static_cast<qint64>(presetMinutes) * 60));
    updatingRange_ = false;
}

void AnalyticsWidget::syncPresetPillStates(int presetMinutes) {
    auto updatePill = [](QPushButton *btn, bool active) {
        if (btn == nullptr) {
            return;
        }
        btn->setProperty("activePreset", active);
        btn->style()->unpolish(btn);
        btn->style()->polish(btn);
        btn->update();
    };
    updatePill(preset15mBtn_, presetMinutes == kPreset15Min);
    updatePill(preset1hBtn_, presetMinutes == kPreset1Hour);
    updatePill(preset24hBtn_, presetMinutes == kPreset24Hours);
}

void AnalyticsWidget::selectPresetMinutes(int presetMinutes) {
    const int idx = presetCombo_->findData(presetMinutes);
    if (idx >= 0) {
        presetCombo_->setCurrentIndex(idx);
    }
}

void AnalyticsWidget::setAvailableDevices(const QVector<smarthome::net::DeviceStatus> &devices) {
    const QString previous = deviceCombo_->currentText();
    QStringList names;
    names.reserve(devices.size());
    for (const auto &dev : devices) {
        if (!dev.deviceName.isEmpty() && !names.contains(dev.deviceName)) {
            names.append(dev.deviceName);
        }
    }
    if (names.isEmpty()) {
        return;
    }

    const bool blocked = deviceCombo_->blockSignals(true);
    deviceCombo_->clear();
    deviceCombo_->addItems(names);
    const int prevIdx = deviceCombo_->findText(previous);
    if (prevIdx >= 0) {
        deviceCombo_->setCurrentIndex(prevIdx);
    }
    deviceCombo_->blockSignals(blocked);
}

void AnalyticsWidget::requestRefresh() {
    const QString deviceName = selectedDeviceName();
    if (deviceName.isEmpty()) {
        return;
    }

    const int presetMinutes = presetCombo_->currentData().toInt();
    if (presetMinutes > 0) {
        applyPresetRange(presetMinutes);
    }

    qint64 startTs = startTimestampMs();
    qint64 endTs = endTimestampMs();
    if (startTs > endTs) {
        startTs = endTs;
        updatingRange_ = true;
        startDateTimeEdit_->setDateTime(QDateTime::fromMSecsSinceEpoch(startTs));
        updatingRange_ = false;
    }

    emit deviceHistoryRequested(deviceName, startTs, endTs, kHistoryChartLimit);
    emit allHistoryRequested(kHistoryTableLimit);
}

void AnalyticsWidget::setDeviceHistory(const QString &deviceName,
                                       const QVector<smarthome::net::DeviceTelemetry> &history) {
    if (deviceName != selectedDeviceName()) {
        return;
    }

    currentDbDeviceName_ = deviceName;
    dbDeviceHistory_ = history;
    renderDeviceChart();
}

void AnalyticsWidget::setAllHistory(const QVector<smarthome::net::DeviceTelemetry> &history) {
    dbAllHistory_ = history;
    renderEventsTable();
}

void AnalyticsWidget::appendLiveTelemetry(const smarthome::net::DeviceTelemetry &telemetry) {
    if (telemetry.deviceName.isEmpty() || telemetry.timestamp <= 0) {
        return;
    }

    auto &devicePoints = liveHistoryByDevice_[telemetry.deviceName];
    if (!devicePoints.isEmpty() && devicePoints.last().timestamp == telemetry.timestamp) {
        devicePoints.last() = telemetry;
    } else {
        devicePoints.append(telemetry);
        if (devicePoints.size() > kHistoryChartLimit) {
            devicePoints.remove(0, devicePoints.size() - kHistoryChartLimit);
        }
    }

    bool updatedExistingFeed = false;
    for (int i = 0; i < liveEventsFeed_.size(); ++i) {
        if (liveEventsFeed_[i].deviceName == telemetry.deviceName
            && liveEventsFeed_[i].timestamp == telemetry.timestamp) {
            liveEventsFeed_[i] = telemetry;
            updatedExistingFeed = true;
            break;
        }
    }
    if (!updatedExistingFeed) {
        liveEventsFeed_.prepend(telemetry);
        if (liveEventsFeed_.size() > kHistoryTableLimit) {
            liveEventsFeed_.resize(kHistoryTableLimit);
        }
    }

    if (telemetry.deviceName == selectedDeviceName()) {
        const int presetMinutes = presetCombo_->currentData().toInt();
        if (presetMinutes > 0) {
            applyPresetRange(presetMinutes);
            renderDeviceChart();
        }
    }
    renderEventsTable();
}

void AnalyticsWidget::renderDeviceChart() {
    const QString deviceName = selectedDeviceName();
    chart_->removeAllSeries();
    const auto oldAxes = chart_->axes();
    for (QAbstractAxis *axis : oldAxes) {
        chart_->removeAxis(axis);
        delete axis;
    }

    QVector<smarthome::net::DeviceTelemetry> merged;
    QSet<qint64> seenTimestamps;

    int dbCount = 0;
    if (currentDbDeviceName_ == deviceName) {
        for (const auto &pt : dbDeviceHistory_) {
            if (pt.timestamp > 0 && !seenTimestamps.contains(pt.timestamp)) {
                seenTimestamps.insert(pt.timestamp);
                merged.append(pt);
                ++dbCount;
            }
        }
    }

    const qint64 startTs = startTimestampMs();
    const qint64 endTs = endTimestampMs();
    const int presetMinutes = presetCombo_->currentData().toInt();

    int liveCount = 0;
    if (presetMinutes > 0) {
        const auto &livePoints = liveHistoryByDevice_.value(deviceName);
        for (const auto &pt : livePoints) {
            if (pt.timestamp <= 0 || seenTimestamps.contains(pt.timestamp)) {
                continue;
            }
            if (pt.timestamp >= startTs) {
                seenTimestamps.insert(pt.timestamp);
                merged.append(pt);
                ++liveCount;
            }
        }
    }

    std::sort(merged.begin(), merged.end(), [](const auto &a, const auto &b) {
        return a.timestamp < b.timestamp;
    });

    const QString devType = inferDeviceType(deviceName, merged);
    const SeriesSpec spec = chartSpecForType(devType);

    if (merged.isEmpty()) {
        chart_->setTitle(tr("%1 — ожидание данных за выбранный интервал").arg(deviceName));
        chartStatusLabel_->setText(tr("Точек на графике: 0 (%1) — SQLite пуст, ожидаются live-пакеты").arg(deviceName));
        updateKpiLabel(devType, nullptr);
        updateChartAxes(startTs, qMax(startTs + 60000, endTs), 0.0, 100.0, spec.yAxisTitle);
        return;
    }

    auto *primarySeries = new QSplineSeries(chart_);
    primarySeries->setName(spec.primaryLabel);
    QPen primaryPen(QColor(QStringLiteral("#F97316")));
    primaryPen.setWidthF(2.5);
    primarySeries->setPen(primaryPen);

    QSplineSeries *secondarySeries = nullptr;
    if (spec.hasSecondary) {
        secondarySeries = new QSplineSeries(chart_);
        secondarySeries->setName(spec.secondaryLabel);
        QPen secondaryPen(QColor(QStringLiteral("#7C5CFF")));
        secondaryPen.setWidthF(2.0);
        secondaryPen.setStyle(Qt::DashLine);
        secondarySeries->setPen(secondaryPen);
    }

    qint64 minTs = std::numeric_limits<qint64>::max();
    qint64 maxTs = std::numeric_limits<qint64>::min();
    double minVal = std::numeric_limits<double>::max();
    double maxVal = std::numeric_limits<double>::lowest();

    for (const auto &point : merged) {
        const qreal x = static_cast<qreal>(point.timestamp);
        const double y1 = extractPrimaryMetric(devType, point);
        primarySeries->append(x, y1);
        minTs = qMin(minTs, point.timestamp);
        maxTs = qMax(maxTs, point.timestamp);
        minVal = qMin(minVal, y1);
        maxVal = qMax(maxVal, y1);

        if (secondarySeries != nullptr) {
            const double y2 = extractSecondaryMetric(devType, point);
            secondarySeries->append(x, y2);
            minVal = qMin(minVal, y2);
            maxVal = qMax(maxVal, y2);
        }
    }

    auto attachHoverTooltip = [suffix = spec.unitSuffix](QSplineSeries *series, const QString &prefix) {
        connect(series, &QXYSeries::hovered, series, [prefix, suffix](const QPointF &pt, bool state) {
            if (!state) {
                QToolTip::hideText();
                return;
            }
            const QString timeStr = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(pt.x()))
                                        .toLocalTime()
                                        .toString(QStringLiteral("HH:mm:ss"));
            QToolTip::showText(
                QCursor::pos(),
                QStringLiteral("%1\n%2 · %3%4")
                    .arg(prefix, timeStr)
                    .arg(pt.y(), 0, 'f', 1)
                    .arg(suffix));
        });
    };

    attachHoverTooltip(primarySeries, spec.primaryLabel);
    chart_->addSeries(primarySeries);

    if (secondarySeries != nullptr) {
        attachHoverTooltip(secondarySeries, spec.secondaryLabel);
        chart_->addSeries(secondarySeries);
    }

    chart_->setTitle(tr("%1 (%2)").arg(deviceName, devType));
    chartStatusLabel_->setText(
        tr("Точек на графике: %1 (%2; SQLite: %3, Live WS: %4)")
            .arg(primarySeries->count())
            .arg(deviceName)
            .arg(dbCount)
            .arg(liveCount));
    updateKpiLabel(devType, &merged.constLast());

    updateChartAxes(minTs, maxTs, minVal, maxVal, spec.yAxisTitle);
}

void AnalyticsWidget::updateKpiLabel(const QString &devType, const smarthome::net::DeviceTelemetry *latest) {
    if (kpiLabel_ == nullptr) {
        return;
    }
    if (latest == nullptr) {
        kpiLabel_->setText(tr("Ожидание данных"));
        return;
    }
    if (devType == QStringLiteral("Thermostat")) {
        const QString mode = latest->mode.isEmpty() ? QStringLiteral("OFF") : latest->mode;
        kpiLabel_->setText(
            tr("Текущая: %1 °C  ·  Цель: %2 °C  ·  Режим: %3")
                .arg(latest->currentTemperature, 0, 'f', 1)
                .arg(latest->targetTemperature, 0, 'f', 1)
                .arg(mode));
        return;
    }
    if (devType == QStringLiteral("Hygrometer")) {
        kpiLabel_->setText(tr("Влажность: %1 %").arg(latest->currentHumidity, 0, 'f', 1));
        return;
    }
    if (devType == QStringLiteral("Plug")) {
        kpiLabel_->setText(tr("Мощность: %1 Вт").arg(latest->currentPower, 0, 'f', 1));
        return;
    }
    if (devType == QStringLiteral("Radiator")) {
        kpiLabel_->setText(tr("Клапан: %1 %").arg(latest->currentValveLevel));
        return;
    }
    if (devType == QStringLiteral("Lamp")) {
        kpiLabel_->setText(tr("Яркость: %1 %").arg(latest->brightness));
        return;
    }
    kpiLabel_->setText(formatStateSummary(*latest));
}

void AnalyticsWidget::updateChartAxes(qint64 minTsMs,
                                      qint64 maxTsMs,
                                      double minVal,
                                      double maxVal,
                                      const QString &yTitle) {
    const QColor gridColor(QStringLiteral("#EFECE6"));
    const QColor axisTextColor(QStringLiteral("#6B7280"));
    const QColor axisLineColor(QStringLiteral("#E5E7EB"));

    auto *xAxis = new QDateTimeAxis(chart_);
    const qint64 spanMs = maxTsMs - minTsMs;
    xAxis->setFormat(spanMs > 12LL * 3600LL * 1000LL
                         ? QStringLiteral("dd.MM HH:mm")
                         : QStringLiteral("HH:mm:ss"));
    xAxis->setTitleText(tr("Время"));
    xAxis->setTitleBrush(QBrush(axisTextColor));
    xAxis->setLabelsBrush(QBrush(axisTextColor));
    xAxis->setGridLinePen(QPen(gridColor, 1));
    xAxis->setLinePen(QPen(axisLineColor, 1));
    xAxis->setTickCount(6);
    if (minTsMs == maxTsMs) {
        xAxis->setRange(QDateTime::fromMSecsSinceEpoch(minTsMs - 30000),
                        QDateTime::fromMSecsSinceEpoch(maxTsMs + 30000));
    } else {
        xAxis->setRange(QDateTime::fromMSecsSinceEpoch(minTsMs),
                        QDateTime::fromMSecsSinceEpoch(maxTsMs));
    }

    auto *yAxis = new QValueAxis(chart_);
    yAxis->setTitleText(yTitle);
    yAxis->setTitleBrush(QBrush(axisTextColor));
    yAxis->setLabelsBrush(QBrush(axisTextColor));
    yAxis->setGridLinePen(QPen(gridColor, 1));
    yAxis->setLinePen(QPen(axisLineColor, 1));
    if (qFuzzyCompare(minVal, maxVal)) {
        yAxis->setRange(minVal - 1.0, maxVal + 1.0);
    } else {
        const double pad = (maxVal - minVal) * 0.1;
        yAxis->setRange(minVal - pad, maxVal + pad);
    }

    chart_->addAxis(xAxis, Qt::AlignBottom);
    chart_->addAxis(yAxis, Qt::AlignLeft);
    for (QAbstractSeries *series : chart_->series()) {
        series->attachAxis(xAxis);
        series->attachAxis(yAxis);
    }
}

void AnalyticsWidget::renderEventsTable() {
    QVector<smarthome::net::DeviceTelemetry> combined;
    QSet<QString> seenKeys;

    auto appendUnique = [&](const QVector<smarthome::net::DeviceTelemetry> &source) {
        for (const auto &item : source) {
            const QString key = QStringLiteral("%1:%2").arg(item.deviceName).arg(item.timestamp);
            if (!seenKeys.contains(key)) {
                seenKeys.insert(key);
                combined.append(item);
            }
        }
    };

    appendUnique(liveEventsFeed_);
    appendUnique(dbAllHistory_);

    std::sort(combined.begin(), combined.end(), [](const auto &a, const auto &b) {
        return a.timestamp > b.timestamp;
    });
    if (combined.size() > kHistoryTableLimit) {
        combined.resize(kHistoryTableLimit);
    }

    eventsTable_->setRowCount(0);
    eventsTable_->setRowCount(combined.size());

    for (int row = 0; row < combined.size(); ++row) {
        const auto &item = combined.at(row);
        eventsTable_->setItem(row, 0, new QTableWidgetItem(formatTimestamp(item)));
        eventsTable_->setItem(row, 1, new QTableWidgetItem(item.deviceName));
        eventsTable_->setItem(row, 2, new QTableWidgetItem(item.deviceType));
        eventsTable_->setItem(row, 3, new QTableWidgetItem(formatStateSummary(item)));
        eventsTable_->setItem(row, 4, new QTableWidgetItem(formatMetricsSummary(item)));
    }
}

QString AnalyticsWidget::inferDeviceType(const QString &deviceName,
                                         const QVector<smarthome::net::DeviceTelemetry> &history) {
    for (const auto &item : history) {
        if (!item.deviceType.isEmpty() && item.deviceType != QStringLiteral("Unknown")) {
            return item.deviceType;
        }
    }
    if (deviceName.startsWith(QStringLiteral("Therm"))) {
        return QStringLiteral("Thermostat");
    }
    if (deviceName.startsWith(QStringLiteral("Hygro"))) {
        return QStringLiteral("Hygrometer");
    }
    if (deviceName.startsWith(QStringLiteral("Plug"))) {
        return QStringLiteral("Plug");
    }
    if (deviceName.startsWith(QStringLiteral("Rad"))) {
        return QStringLiteral("Radiator");
    }
    if (deviceName.startsWith(QStringLiteral("Lamp"))) {
        return QStringLiteral("Lamp");
    }
    return QStringLiteral("Unknown");
}

QString AnalyticsWidget::formatStateSummary(const smarthome::net::DeviceTelemetry &item) {
    QString devType = item.deviceType;
    if (devType.isEmpty() || devType == QStringLiteral("Unknown")) {
        devType = inferDeviceType(item.deviceName, {});
    }

    if (devType == QStringLiteral("Hygrometer")) {
        return QStringLiteral("—");
    }
    if (devType == QStringLiteral("Thermostat")) {
        const QString mode = item.mode.trimmed().toUpper();
        const bool isActive = !mode.isEmpty() && mode != QStringLiteral("OFF");
        return isActive ? tr("ВКЛ") : tr("ВЫКЛ");
    }
    return item.isOn ? tr("ВКЛ") : tr("ВЫКЛ");
}

QString AnalyticsWidget::formatMetricsSummary(const smarthome::net::DeviceTelemetry &item) {
    if (item.deviceType == QStringLiteral("Thermostat")) {
        return QStringLiteral("%1 °C -> %2 °C (%3)")
            .arg(item.currentTemperature, 0, 'f', 1)
            .arg(item.targetTemperature, 0, 'f', 1)
            .arg(item.mode);
    }
    if (item.deviceType == QStringLiteral("Hygrometer")) {
        return QStringLiteral("Влажность %1 %").arg(item.currentHumidity, 0, 'f', 1);
    }
    if (item.deviceType == QStringLiteral("Plug")) {
        return QStringLiteral("Мощность %1 Вт").arg(item.currentPower, 0, 'f', 1);
    }
    if (item.deviceType == QStringLiteral("Radiator")) {
        return QStringLiteral("Клапан %1 %").arg(item.currentValveLevel);
    }
    if (item.deviceType == QStringLiteral("Lamp")) {
        return QStringLiteral("Яркость %1 %").arg(item.brightness);
    }
    return QStringLiteral("-");
}

QString AnalyticsWidget::formatTimestamp(const smarthome::net::DeviceTelemetry &item) {
    if (!item.timestampIso.trimmed().isEmpty()) {
        const QDateTime dt = QDateTime::fromString(item.timestampIso.trimmed(), Qt::ISODateWithMs);
        if (dt.isValid()) {
            return dt.toLocalTime().toString(QStringLiteral("dd.MM.yyyy HH:mm:ss"));
        }
        return item.timestampIso.trimmed();
    }
    if (item.timestamp > 0) {
        return QDateTime::fromMSecsSinceEpoch(item.timestamp)
            .toLocalTime()
            .toString(QStringLiteral("dd.MM.yyyy HH:mm:ss"));
    }
    return QStringLiteral("-");
}

} // namespace smarthome::ui
