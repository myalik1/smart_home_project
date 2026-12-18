#include "widgets/AddRuleDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDateTimeEdit>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTime>
#include <QTimeEdit>
#include <QVBoxLayout>

#include <cmath>

namespace smarthome::ui {
namespace {

QVector<smarthome::net::DeviceStatus> buildDevicesFromNames(const QStringList &deviceNames) {
    QVector<smarthome::net::DeviceStatus> devices;
    devices.reserve(deviceNames.size());
    for (const QString &name : deviceNames) {
        const QString trimmed = name.trimmed();
        if (trimmed.isEmpty()) {
            continue;
        }
        smarthome::net::DeviceStatus status;
        status.deviceName = trimmed;
        status.deviceType = AddRuleDialog::inferDeviceType(trimmed);
        devices.append(status);
    }
    return devices;
}

QVector<smarthome::net::DeviceStatus> defaultControllableDevices() {
    return buildDevicesFromNames({
        QStringLiteral("Lamp1"),
        QStringLiteral("Plug1"),
        QStringLiteral("Rad1"),
        QStringLiteral("Therm1"),
    });
}

QString normalizeDeviceType(const QString &rawType, const QString &deviceName) {
    const QString cleaned = rawType.trimmed();
    if (cleaned.isEmpty() || cleaned.compare(QStringLiteral("Unknown"), Qt::CaseInsensitive) == 0) {
        return AddRuleDialog::inferDeviceType(deviceName);
    }
    return cleaned;
}

} // namespace

QString AddRuleDialog::inferDeviceType(const QString &deviceName) {
    const QString lower = deviceName.trimmed().toLower();
    if (lower.startsWith(QStringLiteral("lamp"))) {
        return QStringLiteral("Lamp");
    }
    if (lower.startsWith(QStringLiteral("plug"))) {
        return QStringLiteral("Plug");
    }
    if (lower.startsWith(QStringLiteral("rad"))) {
        return QStringLiteral("Radiator");
    }
    if (lower.startsWith(QStringLiteral("therm"))) {
        return QStringLiteral("Thermostat");
    }
    if (lower.startsWith(QStringLiteral("hygro"))) {
        return QStringLiteral("Hygrometer");
    }
    return QStringLiteral("Unknown");
}

bool AddRuleDialog::isControllableDeviceType(const QString &deviceType) {
    return deviceType.trimmed().compare(QStringLiteral("Hygrometer"), Qt::CaseInsensitive) != 0;
}

QStringList AddRuleDialog::allowedCommandsForDeviceType(const QString &deviceType) {
    const QString normalized = deviceType.trimmed().toLower();
    if (normalized == QStringLiteral("lamp")) {
        return {
            QStringLiteral("ON"),
            QStringLiteral("OFF"),
            QStringLiteral("SET_BRIGHTNESS"),
        };
    }
    if (normalized == QStringLiteral("plug")) {
        return {
            QStringLiteral("ON"),
            QStringLiteral("OFF"),
        };
    }
    if (normalized == QStringLiteral("radiator")) {
        return {
            QStringLiteral("ON"),
            QStringLiteral("OFF"),
            QStringLiteral("SET_VALVE_LEVEL"),
        };
    }
    if (normalized == QStringLiteral("thermostat")) {
        return {
            QStringLiteral("SET_MODE"),
            QStringLiteral("SET_TEMPERATURE"),
        };
    }
    if (normalized == QStringLiteral("hygrometer")) {
        return {};
    }
    return {
        QStringLiteral("ON"),
        QStringLiteral("OFF"),
    };
}

AddRuleDialog::AddRuleDialog(const QStringList &deviceNames, QWidget *parent)
    : AddRuleDialog(buildDevicesFromNames(deviceNames), parent) {}

AddRuleDialog::AddRuleDialog(const QVector<smarthome::net::DeviceStatus> &devices, QWidget *parent)
    : QDialog(parent)
    , idEdit_(new QLineEdit(this))
    , typeCombo_(new QComboBox(this))
    , enabledCheck_(new QCheckBox(tr("Правило активно сразу после создания"), this))
    , scheduleStack_(new QStackedWidget(this))
    , pointTimeEdit_(new QTimeEdit(QTime(19, 0, 0), this))
    , repeatDailyCheck_(new QCheckBox(tr("Повторять ежедневно"), this))
    , startTimeEdit_(new QTimeEdit(QTime(7, 0, 0), this))
    , endTimeEdit_(new QTimeEdit(QTime(9, 0, 0), this))
    , windowRepeatDailyCheck_(new QCheckBox(tr("Повторять ежедневно"), this))
    , maintainStateCheck_(new QCheckBox(tr("Поддерживать состояние внутри окна"), this))
    , endActionContainer_(new QWidget(this))
    , endCommandCombo_(new QComboBox(endActionContainer_))
    , endValueLabel_(new QLabel(tr("Значение (конец):"), endActionContainer_))
    , endValueSpin_(new QDoubleSpinBox(endActionContainer_))
    , endModeLabel_(new QLabel(tr("Режим (конец):"), endActionContainer_))
    , endModeCombo_(new QComboBox(endActionContainer_))
    , intervalSecondsSpin_(new QSpinBox(this))
    , maxTicksSpin_(new QSpinBox(this))
    , timestampEdit_(new QDateTimeEdit(QDateTime::currentDateTime().addSecs(300), this))
    , deviceCombo_(new QComboBox(this))
    , commandCombo_(new QComboBox(this))
    , valueLabel_(new QLabel(tr("Значение:"), this))
    , valueSpin_(new QDoubleSpinBox(this))
    , modeLabel_(new QLabel(tr("Режим:"), this))
    , modeCombo_(new QComboBox(this))
    , errorLabel_(new QLabel(this))
    , createButton_(new QPushButton(tr("Создать"), this))
    , cancelButton_(new QPushButton(tr("Отмена"), this)) {
    setObjectName(QStringLiteral("addRuleDialog"));
    setWindowTitle(tr("Добавить правило автоматизации"));
    setModal(true);
    setMinimumWidth(480);

    idEdit_->setObjectName(QStringLiteral("addRuleIdEdit"));
    idEdit_->setPlaceholderText(tr("Например: evening_lamp_on"));

    typeCombo_->setObjectName(QStringLiteral("addRuleTypeCombo"));
    typeCombo_->addItems({
        QStringLiteral("point"),
        QStringLiteral("time_window"),
        QStringLiteral("periodic"),
        QStringLiteral("timestamp"),
    });

    enabledCheck_->setChecked(true);

    // Page 0: point
    auto *pointPage = new QWidget(this);
    auto *pointForm = new QFormLayout(pointPage);
    pointForm->setContentsMargins(0, 0, 0, 0);
    pointTimeEdit_->setDisplayFormat(QStringLiteral("HH:mm:ss"));
    repeatDailyCheck_->setChecked(true);
    pointForm->addRow(tr("Время (HH:MM:SS):"), pointTimeEdit_);
    pointForm->addRow(QString(), repeatDailyCheck_);
    scheduleStack_->addWidget(pointPage);

    // Page 1: time_window
    auto *windowPage = new QWidget(this);
    auto *windowForm = new QFormLayout(windowPage);
    windowForm->setContentsMargins(0, 0, 0, 0);
    startTimeEdit_->setDisplayFormat(QStringLiteral("HH:mm:ss"));
    endTimeEdit_->setDisplayFormat(QStringLiteral("HH:mm:ss"));
    windowRepeatDailyCheck_->setChecked(true);
    maintainStateCheck_->setObjectName(QStringLiteral("addRuleMaintainStateCheck"));
    maintainStateCheck_->setChecked(false);
    endCommandCombo_->setObjectName(QStringLiteral("addRuleEndCommandCombo"));
    endValueSpin_->setObjectName(QStringLiteral("addRuleEndValueSpin"));
    endValueSpin_->setRange(0.0, 100.0);
    endValueSpin_->setDecimals(1);
    endValueSpin_->setValue(0.0);
    endModeCombo_->setObjectName(QStringLiteral("addRuleEndModeCombo"));
    endModeCombo_->addItems({QStringLiteral("OFF"), QStringLiteral("HEAT"), QStringLiteral("COOL")});

    windowForm->addRow(tr("Начало окна:"), startTimeEdit_);
    windowForm->addRow(tr("Конец окна:"), endTimeEdit_);
    windowForm->addRow(QString(), windowRepeatDailyCheck_);
    windowForm->addRow(QString(), maintainStateCheck_);
    scheduleStack_->addWidget(windowPage);

    endActionContainer_->setObjectName(QStringLiteral("addRuleEndActionContainer"));
    auto *endActionForm = new QFormLayout(endActionContainer_);
    endActionForm->setContentsMargins(0, 0, 0, 0);
    endActionForm->setSpacing(10);
    endActionForm->addRow(tr("Действие в конце:"), endCommandCombo_);
    endActionForm->addRow(endValueLabel_, endValueSpin_);
    endActionForm->addRow(endModeLabel_, endModeCombo_);

    // Page 2: periodic
    auto *periodicPage = new QWidget(this);
    auto *periodicForm = new QFormLayout(periodicPage);
    periodicForm->setContentsMargins(0, 0, 0, 0);
    intervalSecondsSpin_->setRange(1, 86400);
    intervalSecondsSpin_->setValue(60);
    intervalSecondsSpin_->setSuffix(tr(" сек"));
    maxTicksSpin_->setRange(0, 100000);
    maxTicksSpin_->setValue(0);
    maxTicksSpin_->setSpecialValueText(tr("Без лимита (0)"));
    periodicForm->addRow(tr("Интервал:"), intervalSecondsSpin_);
    periodicForm->addRow(tr("Макс. срабатываний:"), maxTicksSpin_);
    scheduleStack_->addWidget(periodicPage);

    // Page 3: timestamp
    auto *tsPage = new QWidget(this);
    auto *tsForm = new QFormLayout(tsPage);
    tsForm->setContentsMargins(0, 0, 0, 0);
    timestampEdit_->setDisplayFormat(QStringLiteral("dd.MM.yyyy HH:mm:ss"));
    timestampEdit_->setCalendarPopup(true);
    tsForm->addRow(tr("Дата и время:"), timestampEdit_);
    scheduleStack_->addWidget(tsPage);

    deviceCombo_->setObjectName(QStringLiteral("addRuleDeviceCombo"));
    const QVector<smarthome::net::DeviceStatus> sourceDevices =
        devices.isEmpty() ? defaultControllableDevices() : devices;
    for (const auto &dev : sourceDevices) {
        const QString name = dev.deviceName.trimmed();
        if (name.isEmpty() || deviceTypes_.contains(name)) {
            continue;
        }
        const QString resolvedType = normalizeDeviceType(dev.deviceType, name);
        if (!isControllableDeviceType(resolvedType)) {
            continue;
        }
        deviceTypes_.insert(name, resolvedType);
        deviceCombo_->addItem(name, resolvedType);
    }

    commandCombo_->setObjectName(QStringLiteral("addRuleCommandCombo"));

    valueSpin_->setRange(0.0, 100.0);
    valueSpin_->setDecimals(1);
    valueSpin_->setValue(50.0);

    modeCombo_->addItems({QStringLiteral("HEAT"), QStringLiteral("COOL"), QStringLiteral("OFF")});

    errorLabel_->setObjectName(QStringLiteral("addRuleErrorLabel"));
    errorLabel_->setWordWrap(true);
    errorLabel_->hide();

    createButton_->setObjectName(QStringLiteral("addRuleCreateButton"));
    createButton_->setDefault(true);
    createButton_->setCursor(Qt::PointingHandCursor);
    cancelButton_->setObjectName(QStringLiteral("addRuleCancelButton"));
    cancelButton_->setCursor(Qt::PointingHandCursor);

    auto *form = new QFormLayout();
    form->setSpacing(10);
    form->addRow(tr("ID правила*:"), idEdit_);
    form->addRow(tr("Тип таймера:"), typeCombo_);
    form->addRow(QString(), enabledCheck_);
    form->addRow(tr("Расписание:"), scheduleStack_);
    form->addRow(tr("Устройство:"), deviceCombo_);
    form->addRow(tr("Команда:"), commandCombo_);
    form->addRow(valueLabel_, valueSpin_);
    form->addRow(modeLabel_, modeCombo_);

    auto *buttonsLayout = new QHBoxLayout();
    buttonsLayout->addStretch(1);
    buttonsLayout->addWidget(cancelButton_);
    buttonsLayout->addWidget(createButton_);

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(20, 20, 20, 20);
    rootLayout->setSpacing(14);
    rootLayout->addLayout(form);
    rootLayout->addWidget(endActionContainer_);
    rootLayout->addWidget(errorLabel_);
    rootLayout->addLayout(buttonsLayout);

    connect(typeCombo_, &QComboBox::currentTextChanged, this, &AddRuleDialog::onTypeChanged);
    connect(deviceCombo_, &QComboBox::currentTextChanged, this, &AddRuleDialog::onDeviceChanged);
    connect(commandCombo_, &QComboBox::currentTextChanged, this, &AddRuleDialog::onCommandChanged);
    connect(endCommandCombo_, &QComboBox::currentTextChanged, this, &AddRuleDialog::onEndCommandChanged);
    connect(createButton_, &QPushButton::clicked, this, &AddRuleDialog::onSubmitClicked);
    connect(cancelButton_, &QPushButton::clicked, this, &QDialog::reject);

    onTypeChanged(typeCombo_->currentText());
    onDeviceChanged(deviceCombo_->currentText());
}

void AddRuleDialog::onTypeChanged(const QString &type) {
    int targetIndex = 3;
    if (type == QStringLiteral("point")) {
        targetIndex = 0;
    } else if (type == QStringLiteral("time_window")) {
        targetIndex = 1;
    } else if (type == QStringLiteral("periodic")) {
        targetIndex = 2;
    }

    for (int i = 0; i < scheduleStack_->count(); ++i) {
        if (QWidget *page = scheduleStack_->widget(i)) {
            page->setSizePolicy(
                QSizePolicy::Preferred,
                i == targetIndex ? QSizePolicy::Preferred : QSizePolicy::Ignored);
        }
    }
    scheduleStack_->setCurrentIndex(targetIndex);
    scheduleStack_->updateGeometry();
    endActionContainer_->setVisible(type == QStringLiteral("time_window"));
}

void AddRuleDialog::onDeviceChanged(const QString &deviceName) {
    const QString trimmedName = deviceName.trimmed();
    QString resolvedType;
    QStringList allowed;
    if (deviceCombo_->count() > 0 && !trimmedName.isEmpty()) {
        resolvedType = deviceTypes_.value(trimmedName, inferDeviceType(trimmedName));
        allowed = allowedCommandsForDeviceType(resolvedType);
    }
    const bool hasControllable = (deviceCombo_->count() > 0 && !allowed.isEmpty());

    {
        const QSignalBlocker cmdBlocker(commandCombo_);
        commandCombo_->clear();
        commandCombo_->addItems(allowed);
    }

    {
        const QSignalBlocker endCmdBlocker(endCommandCombo_);
        endCommandCombo_->clear();
        endCommandCombo_->addItems(allowed);
        const int offIdx = endCommandCombo_->findText(QStringLiteral("OFF"));
        if (offIdx >= 0) {
            endCommandCombo_->setCurrentIndex(offIdx);
        } else if (resolvedType.compare(QStringLiteral("Thermostat"), Qt::CaseInsensitive) == 0) {
            const int setModeIdx = endCommandCombo_->findText(QStringLiteral("SET_MODE"));
            if (setModeIdx >= 0) {
                endCommandCombo_->setCurrentIndex(setModeIdx);
            }
            const int offModeIdx = endModeCombo_->findText(QStringLiteral("OFF"));
            if (offModeIdx >= 0) {
                endModeCombo_->setCurrentIndex(offModeIdx);
            }
        }
    }

    deviceCombo_->setEnabled(deviceCombo_->count() > 0);
    commandCombo_->setEnabled(hasControllable);
    endCommandCombo_->setEnabled(hasControllable);
    createButton_->setEnabled(hasControllable);

    onCommandChanged(commandCombo_->currentText());
    onEndCommandChanged(endCommandCombo_->currentText());

    if (!hasControllable) {
        showInlineError(tr("Нет доступных управляемых устройств для создания правила."));
    } else {
        errorLabel_->hide();
    }
}

void AddRuleDialog::updateCommandControls(const QString &command,
                                          QLabel *valueLabel,
                                          QDoubleSpinBox *valueSpin,
                                          QLabel *modeLabel,
                                          QComboBox *modeCombo,
                                          double defaultNonTempValue,
                                          double defaultTempValue) const {
    const bool needsValue = (command == QStringLiteral("SET_BRIGHTNESS")
                             || command == QStringLiteral("SET_VALVE_LEVEL")
                             || command == QStringLiteral("SET_TEMPERATURE"));
    const bool needsMode = (command == QStringLiteral("SET_MODE"));

    valueLabel->setVisible(needsValue);
    valueSpin->setVisible(needsValue);
    modeLabel->setVisible(needsMode);
    modeCombo->setVisible(needsMode);

    if (command == QStringLiteral("SET_TEMPERATURE")) {
        valueSpin->setDecimals(1);
        valueSpin->setRange(10.0, 35.0);
        valueSpin->setSingleStep(0.5);
        valueSpin->setValue(defaultTempValue);
    } else if (needsValue) {
        valueSpin->setDecimals(0);
        valueSpin->setRange(0.0, 100.0);
        valueSpin->setSingleStep(5.0);
        valueSpin->setValue(defaultNonTempValue);
    }
}

void AddRuleDialog::onCommandChanged(const QString &command) {
    updateCommandControls(command, valueLabel_, valueSpin_, modeLabel_, modeCombo_, 50.0, 22.0);
}

void AddRuleDialog::onEndCommandChanged(const QString &command) {
    updateCommandControls(
        command, endValueLabel_, endValueSpin_, endModeLabel_, endModeCombo_, 0.0, 20.0);
}

QJsonObject AddRuleDialog::buildCommandJson(const QComboBox *cmdCombo,
                                            const QDoubleSpinBox *valSpin,
                                            const QComboBox *modeCombo) const {
    const QString cmd = cmdCombo->currentText();
    QJsonObject obj;
    obj.insert(QStringLiteral("command"), cmd);
    if (cmd == QStringLiteral("SET_MODE")) {
        obj.insert(QStringLiteral("mode"), modeCombo->currentText());
    } else if (cmd == QStringLiteral("SET_BRIGHTNESS")
               || cmd == QStringLiteral("SET_VALVE_LEVEL")) {
        obj.insert(QStringLiteral("value"), static_cast<int>(std::lround(valSpin->value())));
    } else if (cmd == QStringLiteral("SET_TEMPERATURE")) {
        obj.insert(QStringLiteral("value"), valSpin->value());
    }
    return obj;
}

QJsonObject AddRuleDialog::buildActionCommandJson() const {
    return buildCommandJson(commandCombo_, valueSpin_, modeCombo_);
}

QJsonObject AddRuleDialog::buildEndActionCommandJson() const {
    return buildCommandJson(endCommandCombo_, endValueSpin_, endModeCombo_);
}

smarthome::net::RuleItem AddRuleDialog::buildRuleItem() const {
    smarthome::net::RuleItem rule;
    rule.id = idEdit_->text().trimmed();
    rule.type = typeCombo_->currentText();
    rule.enabled = enabledCheck_->isChecked();

    smarthome::net::RuleAction mainAction;
    mainAction.device = deviceCombo_->currentText().trimmed();
    mainAction.command = buildActionCommandJson();

    if (rule.type == QStringLiteral("point")) {
        rule.time = pointTimeEdit_->time().toString(QStringLiteral("HH:mm:ss"));
        rule.repeatDaily = repeatDailyCheck_->isChecked();
        rule.action = mainAction;
    } else if (rule.type == QStringLiteral("time_window")) {
        rule.startTime = startTimeEdit_->time().toString(QStringLiteral("HH:mm:ss"));
        rule.endTime = endTimeEdit_->time().toString(QStringLiteral("HH:mm:ss"));
        rule.repeatDaily = windowRepeatDailyCheck_->isChecked();
        rule.maintainState = maintainStateCheck_->isChecked();
        rule.startAction = mainAction;

        smarthome::net::RuleAction endAct;
        endAct.device = mainAction.device;
        endAct.command = buildEndActionCommandJson();
        rule.endAction = endAct;
    } else if (rule.type == QStringLiteral("periodic")) {
        rule.intervalSeconds = intervalSecondsSpin_->value();
        rule.maxTicks = maxTicksSpin_->value();
        rule.action = mainAction;
    } else if (rule.type == QStringLiteral("timestamp")) {
        rule.timestamp = timestampEdit_->dateTime().toSecsSinceEpoch();
        rule.action = mainAction;
    }

    return rule;
}

void AddRuleDialog::onSubmitClicked() {
    if (deviceCombo_->count() == 0 || commandCombo_->count() == 0) {
        showInlineError(tr("Нет доступных управляемых устройств для создания правила."));
        return;
    }

    const QString id = idEdit_->text().trimmed();
    if (id.isEmpty()) {
        showInlineError(tr("Введите уникальный идентификатор правила (ID)."));
        idEdit_->setFocus();
        return;
    }

    errorLabel_->hide();
    createButton_->setEnabled(false);
    emit ruleSubmitted(buildRuleItem());
}

void AddRuleDialog::handleSubmitSuccess() {
    createButton_->setEnabled(true);
    accept();
}

void AddRuleDialog::handleSubmitError(int httpStatus, const QString &message) {
    createButton_->setEnabled(deviceCombo_->count() > 0 && commandCombo_->count() > 0);
    if (httpStatus == 409) {
        showInlineError(tr("Конфликт (409): правило с ID '%1' уже существует. Укажите другой ID.")
                            .arg(idEdit_->text().trimmed()));
        idEdit_->setFocus();
        idEdit_->selectAll();
        return;
    }
    showInlineError(tr("Не удалось создать правило (%1): %2").arg(httpStatus).arg(message));
}

void AddRuleDialog::showInlineError(const QString &message) {
    errorLabel_->setText(message);
    errorLabel_->show();
}

} // namespace smarthome::ui
