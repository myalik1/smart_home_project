#include "MainWindow.h"
#include "ui_MainWindow.h"

#include "net/ApiClient.h"
#include "net/WsClient.h"
#include "widgets/AnalyticsWidget.h"
#include "widgets/DashboardWidget.h"
#include "widgets/RulesAndSettingsWidget.h"

#include <QApplication>
#include <QButtonGroup>
#include <QColor>
#include <QFile>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

namespace {

QUrl loadSavedGatewayOrigin() {
    QSettings settings(QStringLiteral("SmartHome"), QStringLiteral("SmartHomeGui"));
    const QString saved = settings.value(
        QStringLiteral("gateway/url"),
        QStringLiteral("http://127.0.0.1:8001")).toString().trimmed();
    return QUrl(saved.isEmpty() ? QStringLiteral("http://127.0.0.1:8001") : saved);
}

QPushButton *createNavButton(const QString &text, QWidget *parent) {
    auto *btn = new QPushButton(text, parent);
    btn->setObjectName(QStringLiteral("sidebarNavButton"));
    btn->setCheckable(true);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setMinimumHeight(42);
    return btn;
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : MainWindow(buildGatewayEndpoints(loadSavedGatewayOrigin()), 5000, parent) {
    persistGatewayUrl_ = true;
}

MainWindow::MainWindow(const QPair<QUrl, QUrl> &endpoints,
                       int healthPollIntervalMs,
                       QWidget *parent)
    : MainWindow(endpoints.first, endpoints.second, healthPollIntervalMs, parent) {}

MainWindow::MainWindow(const QUrl &restBaseUrl,
                       const QUrl &wsUrl,
                       int healthPollIntervalMs,
                       QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , apiClient_(new smarthome::net::ApiClient(restBaseUrl, this))
    , wsClient_(new smarthome::net::WsClient(wsUrl, this))
    , dashboardWidget_(new smarthome::ui::DashboardWidget(this))
    , analyticsWidget_(new smarthome::ui::AnalyticsWidget(this))
    , rulesSettingsWidget_(new smarthome::ui::RulesAndSettingsWidget(restBaseUrl, this))
    , healthPollTimer_(new QTimer(this))
    , alertBanner_(new QFrame(this))
    , alertLabel_(new QLabel(alertBanner_))
    , alertCloseButton_(new QPushButton(tr("Закрыть"), alertBanner_))
    , gatewayStatusLabel_(new QLabel(this))
    , mqttStatusLabel_(new QLabel(this))
    , wsStatusLabel_(new QLabel(this))
    , healthPollIntervalMs_(qMax(500, healthPollIntervalMs)) {
    ui->setupUi(this);
    if (qApp != nullptr && qApp->windowIcon().isNull()) {
        qApp->setWindowIcon(QIcon(QStringLiteral(":/icons/app_logo.png")));
    }
    loadStylesheet();
    setupSidebar();
    setupAlertBanner();
    setupDashboardTab();
    setupAnalyticsTab();
    setupRulesSettingsTab();
    setupStatusBarIndicators();
    setupConnections();
    startGatewaySync();
}

MainWindow::~MainWindow() {
    delete ui;
}

QString MainWindow::gatewayStatusText() const {
    return gatewayStatusLabel_->text();
}

QString MainWindow::mqttStatusText() const {
    return mqttStatusLabel_->text();
}

QString MainWindow::wsStatusText() const {
    return wsStatusLabel_->text();
}

bool MainWindow::isAlertBannerVisible() const {
    return !alertBanner_->isHidden();
}

QString MainWindow::alertBannerText() const {
    return alertLabel_->text();
}

void MainWindow::setupSidebar() {
    auto *shadow = new QGraphicsDropShadowEffect(ui->sidebarFrame);
    shadow->setBlurRadius(24);
    shadow->setOffset(0, 4);
    shadow->setColor(QColor(24, 24, 27, 18));
    ui->sidebarFrame->setGraphicsEffect(shadow);

    auto *brandLayout = new QHBoxLayout();
    brandLayout->setSpacing(10);
    brandLayout->setContentsMargins(4, 0, 4, 10);

    auto *logoIcon = new QLabel(ui->sidebarFrame);
    logoIcon->setObjectName(QStringLiteral("sidebarLogoIcon"));
    logoIcon->setFixedSize(36, 36);
    logoIcon->setAlignment(Qt::AlignCenter);
    const QPixmap logoPix(QStringLiteral(":/icons/app_logo.png"));
    if (!logoPix.isNull()) {
        logoIcon->setPixmap(logoPix.scaled(36, 36, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }

    auto *brandTitle = new QLabel(tr("Умный дом"), ui->sidebarFrame);
    brandTitle->setObjectName(QStringLiteral("sidebarTitle"));

    brandLayout->addWidget(logoIcon);
    brandLayout->addWidget(brandTitle, 1);
    ui->sidebarLayout->addLayout(brandLayout);

    navGroup_ = new QButtonGroup(this);
    navGroup_->setExclusive(true);

    navDashboardBtn_ = createNavButton(tr("Мой дом"), ui->sidebarFrame);
    navAnalyticsBtn_ = createNavButton(tr("Аналитика"), ui->sidebarFrame);
    navRulesBtn_ = createNavButton(tr("Правила и настройки"), ui->sidebarFrame);
    navDashboardBtn_->setChecked(true);

    navGroup_->addButton(navDashboardBtn_, 0);
    navGroup_->addButton(navAnalyticsBtn_, 1);
    navGroup_->addButton(navRulesBtn_, 2);

    ui->sidebarLayout->addWidget(navDashboardBtn_);
    ui->sidebarLayout->addWidget(navAnalyticsBtn_);
    ui->sidebarLayout->addWidget(navRulesBtn_);
    ui->sidebarLayout->addStretch(1);

    auto *divider = new QFrame(ui->sidebarFrame);
    divider->setObjectName(QStringLiteral("sidebarDivider"));
    divider->setFrameShape(QFrame::HLine);
    divider->setFixedHeight(1);
    ui->sidebarLayout->addWidget(divider);

    auto *statusHeader = new QLabel(tr("ПОДКЛЮЧЕНИЯ"), ui->sidebarFrame);
    statusHeader->setObjectName(QStringLiteral("sidebarStatusTitle"));
    ui->sidebarLayout->addWidget(statusHeader);

    auto *statusListLayout = new QVBoxLayout();
    statusListLayout->setSpacing(6);
    statusListLayout->setContentsMargins(0, 2, 0, 0);
    statusListLayout->addWidget(gatewayStatusLabel_);
    statusListLayout->addWidget(mqttStatusLabel_);
    statusListLayout->addWidget(wsStatusLabel_);
    ui->sidebarLayout->addLayout(statusListLayout);
}

void MainWindow::setupAlertBanner() {
    alertBanner_->setObjectName(QStringLiteral("alertBanner"));
    alertLabel_->setObjectName(QStringLiteral("alertBannerLabel"));
    alertLabel_->setWordWrap(true);
    alertCloseButton_->setObjectName(QStringLiteral("alertBannerClose"));
    alertCloseButton_->setCursor(Qt::PointingHandCursor);

    auto *bannerLayout = new QHBoxLayout(alertBanner_);
    bannerLayout->setContentsMargins(16, 10, 14, 10);
    bannerLayout->addWidget(alertLabel_, 1);
    bannerLayout->addWidget(alertCloseButton_);

    connect(alertCloseButton_, &QPushButton::clicked, this, &MainWindow::hideAlertBanner);

    alertBanner_->hide();
    ui->contentLayout->insertWidget(0, alertBanner_);
}

void MainWindow::setupDashboardTab() {
    ui->dashboardPageLayout->addWidget(dashboardWidget_);
}

void MainWindow::setupAnalyticsTab() {
    ui->analyticsPageLayout->addWidget(analyticsWidget_);
}

void MainWindow::setupRulesSettingsTab() {
    ui->rulesSettingsPageLayout->addWidget(rulesSettingsWidget_);
}

void MainWindow::setupStatusBarIndicators() {
    gatewayStatusLabel_->setObjectName(QStringLiteral("statusBadge"));
    mqttStatusLabel_->setObjectName(QStringLiteral("statusBadge"));
    wsStatusLabel_->setObjectName(QStringLiteral("statusBadge"));

    gatewayStatusLabel_->setWordWrap(false);
    mqttStatusLabel_->setWordWrap(false);
    wsStatusLabel_->setWordWrap(false);

    updateBadgeState(gatewayStatusLabel_, tr("● Шлюз: проверка..."), QStringLiteral("warn"));
    updateBadgeState(mqttStatusLabel_, tr("● MQTT: —"), QStringLiteral("warn"));
    updateBadgeState(wsStatusLabel_, tr("● WS: подключение..."), QStringLiteral("warn"));
}

void MainWindow::setupConnections() {
    connect(apiClient_, &smarthome::net::ApiClient::devicesReceived,
            dashboardWidget_, &smarthome::ui::DashboardWidget::setDevices);
    connect(apiClient_, &smarthome::net::ApiClient::devicesReceived,
            analyticsWidget_, &smarthome::ui::AnalyticsWidget::setAvailableDevices);
    connect(apiClient_, &smarthome::net::ApiClient::devicesReceived,
            rulesSettingsWidget_, &smarthome::ui::RulesAndSettingsWidget::setAvailableDevices);
    connect(apiClient_, &smarthome::net::ApiClient::deviceHistoryReceived,
            analyticsWidget_, &smarthome::ui::AnalyticsWidget::setDeviceHistory);
    connect(apiClient_, &smarthome::net::ApiClient::allHistoryReceived,
            analyticsWidget_, &smarthome::ui::AnalyticsWidget::setAllHistory);

    connect(apiClient_, &smarthome::net::ApiClient::rulesReceived,
            rulesSettingsWidget_, &smarthome::ui::RulesAndSettingsWidget::setRules);
    connect(apiClient_, &smarthome::net::ApiClient::ruleAdded,
            this, [this](const smarthome::net::RuleItem &rule) {
                rulesSettingsWidget_->onRuleAdded(rule);
                statusBar()->showMessage(tr("Правило '%1' добавлено").arg(rule.id), 3000);
            });
    connect(apiClient_, &smarthome::net::ApiClient::ruleToggled,
            this, [this](const smarthome::net::RuleItem &rule) {
                rulesSettingsWidget_->onRuleToggled(rule);
                statusBar()->showMessage(
                    tr("Правило '%1' %2").arg(rule.id, rule.enabled ? tr("включено") : tr("выключено")), 3000);
            });
    connect(apiClient_, &smarthome::net::ApiClient::ruleDeleted,
            this, [this](const QString &ruleId, const QVector<smarthome::net::RuleItem> &remaining) {
                rulesSettingsWidget_->onRuleDeleted(ruleId, remaining);
                statusBar()->showMessage(tr("Правило '%1' удалено").arg(ruleId), 3000);
            });

    connect(apiClient_, &smarthome::net::ApiClient::healthReceived,
            this, &MainWindow::onHealthReceived);
    connect(apiClient_, &smarthome::net::ApiClient::commandSent,
            this, &MainWindow::onCommandSent);
    connect(apiClient_, &smarthome::net::ApiClient::requestFailed,
            this, &MainWindow::onApiRequestFailed);

    connect(dashboardWidget_, &smarthome::ui::DashboardWidget::refreshRequested,
            apiClient_, &smarthome::net::ApiClient::getDevices);
    connect(dashboardWidget_, &smarthome::ui::DashboardWidget::commandRequested,
            apiClient_, &smarthome::net::ApiClient::sendCommand);

    connect(analyticsWidget_, &smarthome::ui::AnalyticsWidget::deviceHistoryRequested,
            this, [this](const QString &deviceName, qint64 startTsMs, qint64 endTsMs, int limit) {
                apiClient_->getDeviceHistory(deviceName, limit, startTsMs, endTsMs);
            });
    connect(analyticsWidget_, &smarthome::ui::AnalyticsWidget::allHistoryRequested,
            apiClient_, &smarthome::net::ApiClient::getAllHistory);

    connect(rulesSettingsWidget_, &smarthome::ui::RulesAndSettingsWidget::refreshRulesRequested,
            apiClient_, &smarthome::net::ApiClient::getRules);
    connect(rulesSettingsWidget_, &smarthome::ui::RulesAndSettingsWidget::addRuleRequested,
            apiClient_, &smarthome::net::ApiClient::addRule);
    connect(rulesSettingsWidget_, &smarthome::ui::RulesAndSettingsWidget::toggleRuleRequested,
            apiClient_, &smarthome::net::ApiClient::toggleRule);
    connect(rulesSettingsWidget_, &smarthome::ui::RulesAndSettingsWidget::deleteRuleRequested,
            apiClient_, &smarthome::net::ApiClient::deleteRule);
    connect(rulesSettingsWidget_, &smarthome::ui::RulesAndSettingsWidget::gatewayUrlApplyRequested,
            this, &MainWindow::onGatewayUrlApplyRequested);
    connect(rulesSettingsWidget_, &smarthome::ui::RulesAndSettingsWidget::invalidGatewayUrlEntered,
            this, [this](const QString &msg) {
                showAlertBanner(msg);
                statusBar()->showMessage(msg, 5000);
            });

    connect(navGroup_, &QButtonGroup::idClicked, this, [this](int id) {
        ui->mainStackedWidget->setCurrentIndex(id);
    });

    connect(ui->mainStackedWidget, &QStackedWidget::currentChanged, this, [this](int idx) {
        QWidget *page = ui->mainStackedWidget->widget(idx);
        if (page == ui->analyticsPage) {
            analyticsWidget_->requestRefresh();
        } else if (page == ui->rulesSettingsPage) {
            apiClient_->getRules();
            apiClient_->getHealth();
        }
    });

    connect(wsClient_, &smarthome::net::WsClient::telemetryReceived,
            dashboardWidget_, &smarthome::ui::DashboardWidget::updateTelemetry);
    connect(wsClient_, &smarthome::net::WsClient::telemetryReceived,
            analyticsWidget_, &smarthome::ui::AnalyticsWidget::appendLiveTelemetry);
    connect(wsClient_, &smarthome::net::WsClient::connected,
            this, &MainWindow::onWsConnected);
    connect(wsClient_, &smarthome::net::WsClient::disconnected,
            this, &MainWindow::onWsDisconnected);
    connect(wsClient_, &smarthome::net::WsClient::reconnecting,
            this, &MainWindow::onWsReconnecting);

    connect(healthPollTimer_, &QTimer::timeout,
            apiClient_, &smarthome::net::ApiClient::getHealth);
}

void MainWindow::startGatewaySync() {
    apiClient_->getDevices();
    apiClient_->getHealth();
    apiClient_->getRules();
    analyticsWidget_->requestRefresh();
    healthPollTimer_->start(healthPollIntervalMs_);
    wsClient_->connectToGateway();
}

QPair<QUrl, QUrl> MainWindow::buildGatewayEndpoints(const QUrl &gatewayOrigin) {
    QUrl base = gatewayOrigin;
    base.setQuery(QString());
    base.setFragment(QString());
    if (base.scheme().isEmpty()) {
        base = QUrl(QStringLiteral("http://") + gatewayOrigin.toString());
    }

    QString path = base.path();
    while (path.endsWith(QLatin1Char('/'))) {
        path.chop(1);
    }
    if (path.endsWith(QStringLiteral("/api/v1"), Qt::CaseInsensitive)) {
        path.chop(QStringLiteral("/api/v1").size());
    }
    while (path.endsWith(QLatin1Char('/'))) {
        path.chop(1);
    }

    QUrl restUrl = base;
    restUrl.setPath(path + QStringLiteral("/api/v1"));

    QUrl wsUrl = base;
    wsUrl.setScheme(base.scheme().toLower() == QStringLiteral("https")
                        ? QStringLiteral("wss")
                        : QStringLiteral("ws"));
    wsUrl.setPath(path + QStringLiteral("/ws/telemetry"));

    return qMakePair(restUrl, wsUrl);
}

void MainWindow::onGatewayUrlApplyRequested(const QUrl &gatewayOrigin) {
    const auto endpoints = buildGatewayEndpoints(gatewayOrigin);
    if (persistGatewayUrl_) {
        QUrl originToSave = endpoints.first;
        QString basePath = originToSave.path();
        if (basePath.endsWith(QStringLiteral("/api/v1"), Qt::CaseInsensitive)) {
            basePath.chop(QStringLiteral("/api/v1").size());
        }
        originToSave.setPath(basePath);
        QSettings settings(QStringLiteral("SmartHome"), QStringLiteral("SmartHomeGui"));
        settings.setValue(QStringLiteral("gateway/url"), originToSave.toString());
    }

    hideAlertBanner();
    gatewayOnline_ = false;
    apiClient_->setBaseUrl(endpoints.first);
    wsClient_->connectToGateway(endpoints.second);

    apiClient_->getDevices();
    apiClient_->getHealth();
    apiClient_->getRules();
    analyticsWidget_->requestRefresh();

    statusBar()->showMessage(tr("URL шлюза обновлён: %1").arg(endpoints.first.toString()), 4000);
}

void MainWindow::onHealthReceived(const smarthome::net::HealthStatus &health) {
    const bool recovered = !gatewayOnline_;
    gatewayOnline_ = true;

    const QString gwText = health.version.isEmpty()
        ? tr("● Шлюз: Online")
        : tr("● Шлюз: Online (v%1)").arg(health.version);
    updateBadgeState(gatewayStatusLabel_, gwText, QStringLiteral("ok"));

    if (health.mqttConnected) {
        updateBadgeState(mqttStatusLabel_, tr("● MQTT: Подключён"), QStringLiteral("ok"));
        hideAlertBanner();
    } else {
        updateBadgeState(mqttStatusLabel_, tr("● MQTT: Отключён"), QStringLiteral("error"));
    }

    if (health.registeredDevicesCount > 0) {
        dashboardWidget_->syncOnlineDevices(health.onlineDevices);
    }

    rulesSettingsWidget_->setHealthStatus(health);

    if (recovered) {
        apiClient_->getDevices();
        apiClient_->getRules();
        analyticsWidget_->requestRefresh();
    }
}

void MainWindow::onCommandSent(const smarthome::net::CommandResult &result) {
    hideAlertBanner();
    const QString cmd = result.payload.value(QStringLiteral("command")).toString();
    statusBar()->showMessage(
        tr("Команда %1 отправлена на %2").arg(cmd, result.deviceName), 3000);
}

void MainWindow::onApiRequestFailed(const QString &endpoint, int httpStatus, const QString &errorMessage) {
    rulesSettingsWidget_->onApiError(endpoint, httpStatus, errorMessage);

    if (httpStatus == 503) {
        const QString msg = tr("Нет связи с MQTT-брокером: команда не доставлена");
        showAlertBanner(msg);
        statusBar()->showMessage(msg, 6000);
        if (endpoint != QStringLiteral("/health")) {
            updateBadgeState(mqttStatusLabel_, tr("● MQTT: Отключён"), QStringLiteral("error"));
            return;
        }
    }

    if (endpoint == QStringLiteral("/health") || httpStatus == 0) {
        gatewayOnline_ = false;
        updateBadgeState(gatewayStatusLabel_, tr("● Шлюз: Offline"), QStringLiteral("error"));
        updateBadgeState(mqttStatusLabel_, tr("● MQTT: Неизвестно"), QStringLiteral("warn"));
        rulesSettingsWidget_->setGatewayOffline();
    }
    statusBar()->showMessage(tr("Ошибка %1: %2").arg(endpoint, errorMessage), 5000);
}

void MainWindow::onWsConnected() {
    updateBadgeState(wsStatusLabel_, tr("● WS: Подключён"), QStringLiteral("ok"));
    if (dashboardWidget_->deviceCount() == 0) {
        apiClient_->getDevices();
    }
}

void MainWindow::onWsDisconnected() {
    updateBadgeState(wsStatusLabel_, tr("● WS: Отключён"), QStringLiteral("error"));
}

void MainWindow::onWsReconnecting(int attempt, int /*delayMs*/) {
    updateBadgeState(wsStatusLabel_, tr("● WS: Повтор #%1").arg(attempt), QStringLiteral("warn"));
}

void MainWindow::showAlertBanner(const QString &message) {
    alertLabel_->setText(message);
    alertBanner_->show();
}

void MainWindow::hideAlertBanner() {
    if (!alertBanner_->isHidden()) {
        alertBanner_->hide();
    }
}

void MainWindow::updateBadgeState(QLabel *label, const QString &text, const QString &state) {
    label->setText(text);
    label->setProperty("statusState", state);
    label->style()->unpolish(label);
    label->style()->polish(label);
    label->update();
}

void MainWindow::loadStylesheet() {
    QFile styleFile(QStringLiteral(":/styles/app.qss"));
    if (styleFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        setStyleSheet(QString::fromUtf8(styleFile.readAll()));
    }
}
