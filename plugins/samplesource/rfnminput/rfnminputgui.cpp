///////////////////////////////////////////////////////////////////////////////////
// Copyright (C) 2026 RFNM <noreply@rfnm.com>                                    //
//                                                                               //
// This program is free software; you can redistribute it and/or modify          //
// it under the terms of the GNU General Public License as published by          //
// the Free Software Foundation as version 3 of the License, or                  //
// (at your option) any later version.                                           //
//                                                                               //
// This program is distributed in the hope that it will be useful,               //
// but WITHOUT ANY WARRANTY; without even the implied warranty of                //
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the                  //
// GNU General Public License V3 for more details.                               //
//                                                                               //
// You should have received a copy of the GNU General Public License             //
// along with this program. If not, see <http://www.gnu.org/licenses/>.          //
///////////////////////////////////////////////////////////////////////////////////

#include <QDebug>
#include <QMessageBox>

#include "device/deviceapi.h"
#include "device/deviceuiset.h"
#include "gui/colormapper.h"
#include "gui/glspectrum.h"
#include "gui/basicdevicesettingsdialog.h"
#include "gui/dialogpositioner.h"
#include "mainspectrum/mainspectrumgui.h"
#include "dsp/dspcommands.h"

#include "ui_rfnminputgui.h"
#include "rfnminputgui.h"

RFNMInputGui::RFNMInputGui(DeviceUISet *deviceUISet, QWidget* parent) :
    DeviceGUI(parent),
    ui(new Ui::RFNMInputGui),
    m_doApplySettings(true),
    m_forceSettings(true),
    m_settings(),
    m_sampleSource(nullptr),
    m_sampleRate(0),
    m_deviceCenterFrequency(0),
    m_lastEngineState(DeviceAPI::StNotStarted),
    m_statusCounter(0),
    m_lastPacketsDropped(0)
{
    m_deviceUISet = deviceUISet;
    setAttribute(Qt::WA_DeleteOnClose, true);
    m_sampleSource = (RFNMInput*) m_deviceUISet->m_deviceAPI->getSampleSource();

    ui->setupUi(getContents());
    sizeToContents();
    getContents()->setStyleSheet("#RFNMInputGui { background-color: rgb(64, 64, 64); }");
    m_helpURL = "plugins/samplesource/rfnminput/readme.md";

    ui->centerFrequency->setColorMapper(ColorMapper(ColorMapper::GrayGold));
    updateFrequencyLimits();

    quint64 sampleRateMin;
    quint64 sampleRateMax;
    m_sampleSource->getSampleRateRange(sampleRateMin, sampleRateMax);
    ui->sampleRate->setColorMapper(ColorMapper(ColorMapper::GrayGreenYellow));
    ui->sampleRate->setValueRange(9, (uint32_t) sampleRateMin, (uint32_t) sampleRateMax);

    ui->lpf->setColorMapper(ColorMapper(ColorMapper::GrayYellow));
    ui->lpf->setValueRange(6, 1000U, 160000U); // RFIC LPF bandwidth in kHz

    ui->antenna->blockSignals(true);
    ui->antenna->clear();
    ui->antenna->addItems(m_sampleSource->getAntennaPaths());
    ui->antenna->blockSignals(false);
    updateGainRange();

    // The transport is fixed by the enumerated device (or its settings override)
    QStringList serialParts = m_deviceUISet->m_deviceAPI->getSamplingDeviceSerial().split(':');
    ui->transportText->setText(serialParts.size() >= 2 ? serialParts[1] : "?");

    connect(&m_updateTimer, SIGNAL(timeout()), this, SLOT(updateHardware()));
    connect(&m_statusTimer, SIGNAL(timeout()), this, SLOT(updateStatus()));
    m_statusTimer.start(500);

    connect(this, SIGNAL(customContextMenuRequested(const QPoint &)), this, SLOT(openDeviceSettingsDialog(const QPoint &)));

    displaySettings();

    connect(&m_inputMessageQueue, SIGNAL(messageEnqueued()), this, SLOT(handleInputMessages()), Qt::QueuedConnection);
    m_sampleSource->setMessageQueueToGUI(&m_inputMessageQueue);

    sendSettings();
    makeUIConnections();
    m_resizer.enableChildMouseTracking();
}

RFNMInputGui::~RFNMInputGui()
{
    m_statusTimer.stop();
    m_updateTimer.stop();
    delete ui;
}

void RFNMInputGui::destroy()
{
    delete this;
}

void RFNMInputGui::resetToDefaults()
{
    m_settings.resetToDefaults();
    displaySettings();
    m_forceSettings = true;
    sendSettings();
}

QByteArray RFNMInputGui::serialize() const
{
    return m_settings.serialize();
}

bool RFNMInputGui::deserialize(const QByteArray& data)
{
    if (m_settings.deserialize(data))
    {
        displaySettings();
        m_forceSettings = true;
        sendSettings();
        return true;
    }
    else
    {
        resetToDefaults();
        return false;
    }
}

bool RFNMInputGui::handleMessage(const Message& message)
{
    if (RFNMInput::MsgConfigureRFNMInput::match(message))
    {
        const RFNMInput::MsgConfigureRFNMInput& cfg = (RFNMInput::MsgConfigureRFNMInput&) message;

        if (cfg.getForce()) {
            m_settings = cfg.getSettings();
        } else {
            m_settings.applySettings(cfg.getSettingsKeys(), cfg.getSettings());
        }

        blockApplySettings(true);
        displaySettings();
        blockApplySettings(false);
        return true;
    }
    else if (RFNMInput::MsgStartStop::match(message))
    {
        RFNMInput::MsgStartStop& notif = (RFNMInput::MsgStartStop&) message;
        blockApplySettings(true);
        ui->startStop->setChecked(notif.getStartStop());
        blockApplySettings(false);

        return true;
    }
    else if (RFNMInput::MsgReportStreamInfo::match(message))
    {
        RFNMInput::MsgReportStreamInfo& report = (RFNMInput::MsgReportStreamInfo&) message;

        if (report.getSuccess())
        {
            ui->streamStatusLabel->setStyleSheet("QLabel { background-color : green; }");
            ui->dropsText->setText(QString("%1").arg(report.getPacketsDropped()));

            if (report.getPacketsDropped() > m_lastPacketsDropped) {
                ui->dropsText->setStyleSheet("QLabel { color : red; }");
            } else {
                ui->dropsText->setStyleSheet("QLabel { color : white; }");
            }

            m_lastPacketsDropped = report.getPacketsDropped();
        }
        else
        {
            ui->streamStatusLabel->setStyleSheet("QLabel { background:rgb(79,79,79); }");
        }

        return true;
    }
    else
    {
        return false;
    }
}

void RFNMInputGui::handleInputMessages()
{
    Message* message;

    while ((message = m_inputMessageQueue.pop()) != 0)
    {
        if (DSPSignalNotification::match(*message))
        {
            DSPSignalNotification* notif = (DSPSignalNotification*) message;
            m_sampleRate = notif->getSampleRate();
            m_deviceCenterFrequency = notif->getCenterFrequency();
            qDebug("RFNMInputGui::handleInputMessages: DSPSignalNotification: SampleRate:%d, CenterFrequency:%llu", notif->getSampleRate(), notif->getCenterFrequency());
            updateSampleRateAndFrequency();

            delete message;
        }
        else
        {
            if (handleMessage(*message)) {
                delete message;
            }
        }
    }
}

void RFNMInputGui::updateSampleRateAndFrequency()
{
    m_deviceUISet->getSpectrum()->setSampleRate(m_sampleRate);
    m_deviceUISet->getSpectrum()->setCenterFrequency(m_deviceCenterFrequency);
    ui->deviceRateText->setText(tr("%1k").arg((float)m_sampleRate / 1000));
}

void RFNMInputGui::updateFrequencyLimits()
{
    qint64 minLimit;
    qint64 maxLimit;
    m_sampleSource->getFrequencyRange(minLimit, maxLimit);

    minLimit = minLimit / 1000;
    maxLimit = maxLimit / 1000;
    minLimit = minLimit < 0 ? 0 : minLimit > 99999999 ? 99999999 : minLimit;
    maxLimit = maxLimit < 0 ? 0 : maxLimit > 99999999 ? 99999999 : maxLimit;

    ui->centerFrequency->setValueRange(8, minLimit, maxLimit); // frequency dial is in kHz

    qDebug("RFNMInputGui::updateFrequencyLimits: min: %lld max: %lld", minLimit, maxLimit);
}

void RFNMInputGui::updateGainRange()
{
    qint32 minGain;
    qint32 maxGain;
    m_sampleSource->getGainRange(minGain, maxGain);
    ui->gain->setMinimum(minGain);
    ui->gain->setMaximum(maxGain);
}

void RFNMInputGui::displaySettings()
{
    blockApplySettings(true);

    setTitle(m_settings.m_title);
    getDeviceUISet()->m_mainSpectrumGUI->setTitle(m_settings.m_title);

    updateFrequencyLimits();
    ui->centerFrequency->setValue(m_settings.m_centerFrequency / 1000);
    ui->sampleRate->setValue(m_settings.m_devSampleRate);
    ui->swDecim->setCurrentIndex(m_settings.m_log2Decim);

    if (!m_settings.m_antennaPath.isEmpty()) {
        ui->antenna->setCurrentIndex(ui->antenna->findText(m_settings.m_antennaPath));
    }

    updateGainRange();
    ui->gain->setValue(m_settings.m_gain);
    ui->gainText->setText(tr("%1").arg(m_settings.m_gain));

    ui->fmNotch->setChecked(m_settings.m_fmNotch);
    ui->biasTee->setChecked(m_settings.m_biasTee);
    ui->autoDCOffset->setChecked(m_settings.m_autoDCOffset);
    ui->dcOffset->setChecked(m_settings.m_dcBlock);
    ui->iqImbalance->setChecked(m_settings.m_iqCorrection);

    displayLpfBW();

    blockApplySettings(false);
}

void RFNMInputGui::displayLpfBW()
{
    bool automatic = (m_settings.m_lpfBW == 0);
    qint32 lpfBW = automatic ? m_sampleSource->getSuggestedLpfBW(m_settings.m_devSampleRate) : m_settings.m_lpfBW;

    ui->lpfAuto->setChecked(automatic);
    ui->lpf->blockSignals(true);
    ui->lpf->setValue(lpfBW / 1000);
    ui->lpf->blockSignals(false);
    ui->lpf->setEnabled(!automatic);
}

void RFNMInputGui::sendSettings()
{
    if (!m_updateTimer.isActive()) {
        m_updateTimer.start(100);
    }
}

void RFNMInputGui::on_startStop_toggled(bool checked)
{
    if (m_doApplySettings)
    {
        RFNMInput::MsgStartStop *message = RFNMInput::MsgStartStop::create(checked);
        m_sampleSource->getInputMessageQueue()->push(message);
    }
}

void RFNMInputGui::on_centerFrequency_changed(quint64 value)
{
    m_settings.m_centerFrequency = value * 1000;
    m_settingsKeys.append("centerFrequency");
    sendSettings();
}

void RFNMInputGui::on_antenna_currentIndexChanged(int index)
{
    (void) index;
    m_settings.m_antennaPath = ui->antenna->currentText();
    m_settingsKeys.append("antennaPath");

    // The antenna path selects the RX channel so the ranges can move with it
    updateFrequencyLimits();
    updateGainRange();

    sendSettings();
}

void RFNMInputGui::on_fmNotch_toggled(bool checked)
{
    m_settings.m_fmNotch = checked;
    m_settingsKeys.append("fmNotch");
    sendSettings();
}

void RFNMInputGui::on_biasTee_toggled(bool checked)
{
    m_settings.m_biasTee = checked;
    m_settingsKeys.append("biasTee");
    sendSettings();
}

void RFNMInputGui::on_sampleRate_changed(quint64 value)
{
    m_settings.m_devSampleRate = value;
    m_settingsKeys.append("devSampleRate");

    if (m_settings.m_lpfBW == 0) {
        displayLpfBW(); // the automatic filter tracks the sample rate
    }

    sendSettings();
}

void RFNMInputGui::on_swDecim_currentIndexChanged(int index)
{
    if ((index < 0) || (index > 6)) {
        return;
    }

    m_settings.m_log2Decim = index;
    m_settingsKeys.append("log2Decim");
    sendSettings();
}

void RFNMInputGui::on_gain_valueChanged(int value)
{
    m_settings.m_gain = value;
    ui->gainText->setText(tr("%1").arg(m_settings.m_gain));
    m_settingsKeys.append("gain");
    sendSettings();
}

void RFNMInputGui::on_autoDCOffset_toggled(bool checked)
{
    m_settings.m_autoDCOffset = checked;
    m_settingsKeys.append("autoDCOffset");
    sendSettings();
}

void RFNMInputGui::on_dcOffset_toggled(bool checked)
{
    m_settings.m_dcBlock = checked;
    m_settingsKeys.append("dcBlock");
    sendSettings();
}

void RFNMInputGui::on_iqImbalance_toggled(bool checked)
{
    m_settings.m_iqCorrection = checked;
    m_settingsKeys.append("iqCorrection");
    sendSettings();
}

void RFNMInputGui::on_lpfAuto_toggled(bool checked)
{
    if (checked) {
        m_settings.m_lpfBW = 0;
    } else {
        m_settings.m_lpfBW = ui->lpf->getValueNew() * 1000;
    }

    displayLpfBW();
    m_settingsKeys.append("lpfBW");
    sendSettings();
}

void RFNMInputGui::on_lpf_changed(quint64 value)
{
    m_settings.m_lpfBW = value * 1000;
    m_settingsKeys.append("lpfBW");
    sendSettings();
}

void RFNMInputGui::updateHardware()
{
    if (m_doApplySettings)
    {
        qDebug() << "RFNMInputGui::updateHardware";
        RFNMInput::MsgConfigureRFNMInput* message = RFNMInput::MsgConfigureRFNMInput::create(m_settings, m_settingsKeys, m_forceSettings);
        m_sampleSource->getInputMessageQueue()->push(message);
        m_settingsKeys.clear();
        m_forceSettings = false;
        m_updateTimer.stop();
    }
}

void RFNMInputGui::updateStatus()
{
    int state = m_deviceUISet->m_deviceAPI->state();

    if (m_lastEngineState != state)
    {
        switch(state)
        {
            case DeviceAPI::StNotStarted:
                ui->startStop->setStyleSheet("QToolButton { background:rgb(79,79,79); }");
                break;
            case DeviceAPI::StIdle:
                ui->startStop->setStyleSheet("QToolButton { background-color : blue; }");
                break;
            case DeviceAPI::StRunning:
                ui->startStop->setStyleSheet("QToolButton { background-color : green; }");
                break;
            case DeviceAPI::StError:
                ui->startStop->setStyleSheet("QToolButton { background-color : red; }");
                QMessageBox::information(this, tr("Message"), m_deviceUISet->m_deviceAPI->errorMessage());
                break;
            default:
                break;
        }

        m_lastEngineState = state;
    }

    if (m_statusCounter < 1)
    {
        m_statusCounter++;
    }
    else
    {
        RFNMInput::MsgGetStreamInfo* message = RFNMInput::MsgGetStreamInfo::create();
        m_sampleSource->getInputMessageQueue()->push(message);
        m_statusCounter = 0;
    }
}

void RFNMInputGui::openDeviceSettingsDialog(const QPoint& p)
{
    if (m_contextMenuType == ContextMenuDeviceSettings)
    {
        BasicDeviceSettingsDialog dialog(this);
        dialog.setUseReverseAPI(m_settings.m_useReverseAPI);
        dialog.setReverseAPIAddress(m_settings.m_reverseAPIAddress);
        dialog.setReverseAPIPort(m_settings.m_reverseAPIPort);
        dialog.setReverseAPIDeviceIndex(m_settings.m_reverseAPIDeviceIndex);
        dialog.setTitle(m_settings.m_title);
        dialog.setDefaultTitle(getDefaultTitle());

        dialog.move(p);
        new DialogPositioner(&dialog, false);
        dialog.exec();

        if (dialog.result() == QDialog::Accepted)
        {
            m_settings.m_title = dialog.getTitle();
            setTitle(m_settings.m_title);
            getDeviceUISet()->m_mainSpectrumGUI->setTitle(m_settings.m_title);
            m_settings.m_useReverseAPI = dialog.useReverseAPI();
            m_settings.m_reverseAPIAddress = dialog.getReverseAPIAddress();
            m_settings.m_reverseAPIPort = dialog.getReverseAPIPort();
            m_settings.m_reverseAPIDeviceIndex = dialog.getReverseAPIDeviceIndex();
            m_settingsKeys.append("title");
            m_settingsKeys.append("useReverseAPI");
            m_settingsKeys.append("reverseAPIAddress");
            m_settingsKeys.append("reverseAPIPort");
            m_settingsKeys.append("reverseAPIDeviceIndex");

            sendSettings();
        }
    }

    resetContextMenuType();
}

void RFNMInputGui::makeUIConnections()
{
    QObject::connect(ui->startStop, &ButtonSwitch::toggled, this, &RFNMInputGui::on_startStop_toggled);
    QObject::connect(ui->centerFrequency, &ValueDial::changed, this, &RFNMInputGui::on_centerFrequency_changed);
    QObject::connect(ui->antenna, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &RFNMInputGui::on_antenna_currentIndexChanged);
    QObject::connect(ui->fmNotch, &ButtonSwitch::toggled, this, &RFNMInputGui::on_fmNotch_toggled);
    QObject::connect(ui->biasTee, &ButtonSwitch::toggled, this, &RFNMInputGui::on_biasTee_toggled);
    QObject::connect(ui->sampleRate, &ValueDial::changed, this, &RFNMInputGui::on_sampleRate_changed);
    QObject::connect(ui->swDecim, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &RFNMInputGui::on_swDecim_currentIndexChanged);
    QObject::connect(ui->gain, &QSlider::valueChanged, this, &RFNMInputGui::on_gain_valueChanged);
    QObject::connect(ui->autoDCOffset, &ButtonSwitch::toggled, this, &RFNMInputGui::on_autoDCOffset_toggled);
    QObject::connect(ui->dcOffset, &ButtonSwitch::toggled, this, &RFNMInputGui::on_dcOffset_toggled);
    QObject::connect(ui->iqImbalance, &ButtonSwitch::toggled, this, &RFNMInputGui::on_iqImbalance_toggled);
    QObject::connect(ui->lpfAuto, &ButtonSwitch::toggled, this, &RFNMInputGui::on_lpfAuto_toggled);
    QObject::connect(ui->lpf, &ValueDial::changed, this, &RFNMInputGui::on_lpf_changed);
}
