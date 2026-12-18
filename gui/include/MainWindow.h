#ifndef SMARTHOME_GUI_MAINWINDOW_H
#define SMARTHOME_GUI_MAINWINDOW_H

#include "net/DtoModels.h"

#include <QMainWindow>
#include <QPair>
#include <QUrl>

class QButtonGroup;
class QFrame;
class QLabel;
class QPushButton;
class QTimer;

namespace smarthome::net {
class ApiClient;
class WsClient;
} // namespace smarthome::net

namespace smarthome::ui {
class AnalyticsWidget;
class DashboardWidget;
class RulesAndSettingsWidget;
} // namespace smarthome::ui

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

/**
 * @brief Main desktop window for the Smart Home Qt 6 client.
 */
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    MainWindow(const QUrl &restBaseUrl,
               const QUrl &wsUrl,
               int healthPollIntervalMs = 5000,
               QWidget *parent = nullptr);
    ~MainWindow() override;

    smarthome::ui::DashboardWidget *dashboardWidget() const { return dashboardWidget_; }
    smarthome::ui::AnalyticsWidget *analyticsWidget() const { return analyticsWidget_; }
    smarthome::ui::RulesAndSettingsWidget *rulesAndSettingsWidget() const { return rulesSettingsWidget_; }
    smarthome::net::WsClient *wsClient() const { return wsClient_; }
    QString gatewayStatusText() const;
    QString mqttStatusText() const;
    QString wsStatusText() const;
    bool isAlertBannerVisible() const;
    QString alertBannerText() const;

    static QPair<QUrl, QUrl> buildGatewayEndpoints(const QUrl &gatewayOrigin);

private slots:
    void onHealthReceived(const smarthome::net::HealthStatus &health);
    void onCommandSent(const smarthome::net::CommandResult &result);
    void onApiRequestFailed(const QString &endpoint, int httpStatus, const QString &errorMessage);
    void onGatewayUrlApplyRequested(const QUrl &gatewayOrigin);
    void onWsConnected();
    void onWsDisconnected();
    void onWsReconnecting(int attempt, int delayMs);

private:
    MainWindow(const QPair<QUrl, QUrl> &endpoints,
               int healthPollIntervalMs,
               QWidget *parent);
    void setupSidebar();
    void setupAlertBanner();
    void setupDashboardTab();
    void setupAnalyticsTab();
    void setupRulesSettingsTab();
    void setupStatusBarIndicators();
    void setupConnections();
    void startGatewaySync();
    void showAlertBanner(const QString &message);
    void hideAlertBanner();
    void loadStylesheet();

    static void updateBadgeState(QLabel *label, const QString &text, const QString &state);

    Ui::MainWindow *ui;
    smarthome::net::ApiClient *apiClient_;
    smarthome::net::WsClient *wsClient_;
    smarthome::ui::DashboardWidget *dashboardWidget_;
    smarthome::ui::AnalyticsWidget *analyticsWidget_;
    smarthome::ui::RulesAndSettingsWidget *rulesSettingsWidget_;
    QTimer *healthPollTimer_;

    QButtonGroup *navGroup_ = nullptr;
    QPushButton *navDashboardBtn_ = nullptr;
    QPushButton *navAnalyticsBtn_ = nullptr;
    QPushButton *navRulesBtn_ = nullptr;

    QFrame *alertBanner_;
    QLabel *alertLabel_;
    QPushButton *alertCloseButton_;

    QLabel *gatewayStatusLabel_;
    QLabel *mqttStatusLabel_;
    QLabel *wsStatusLabel_;

    int healthPollIntervalMs_ = 5000;
    bool gatewayOnline_ = false;
    bool persistGatewayUrl_ = false;
};

#endif // SMARTHOME_GUI_MAINWINDOW_H
