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

#ifndef PLUGINS_SAMPLESOURCE_RFNMINPUT_RFNMINPUTGUI_H_
#define PLUGINS_SAMPLESOURCE_RFNMINPUT_RFNMINPUTGUI_H_

#include <QTimer>
#include <QWidget>

#include "device/devicegui.h"
#include "util/messagequeue.h"

#include "rfnminput.h"

class DeviceUISet;

namespace Ui {
    class RFNMInputGui;
}

class RFNMInputGui : public DeviceGUI {
    Q_OBJECT

public:
    explicit RFNMInputGui(DeviceUISet *deviceUISet, QWidget* parent = nullptr);
    virtual ~RFNMInputGui();
    virtual void destroy();

    void resetToDefaults();
    QByteArray serialize() const;
    bool deserialize(const QByteArray& data);
    virtual MessageQueue* getInputMessageQueue() { return &m_inputMessageQueue; }

private:
    Ui::RFNMInputGui* ui;

    bool m_doApplySettings;
    bool m_forceSettings;
    RFNMInputSettings m_settings;
    QList<QString> m_settingsKeys;
    QTimer m_updateTimer;
    QTimer m_statusTimer;
    RFNMInput* m_sampleSource;
    int m_sampleRate;
    quint64 m_deviceCenterFrequency; //!< Center frequency in device
    int m_lastEngineState;
    int m_statusCounter;
    quint64 m_lastPacketsDropped;
    MessageQueue m_inputMessageQueue;

    void blockApplySettings(bool block) { m_doApplySettings = !block; }
    void displaySettings();
    void displayLpfBW();
    void sendSettings();
    void updateSampleRateAndFrequency();
    void updateFrequencyLimits();
    void updateGainRange();
    bool handleMessage(const Message& message);
    void makeUIConnections();

private slots:
    void on_startStop_toggled(bool checked);
    void on_centerFrequency_changed(quint64 value);
    void on_antenna_currentIndexChanged(int index);
    void on_fmNotch_toggled(bool checked);
    void on_biasTee_toggled(bool checked);
    void on_sampleRate_changed(quint64 value);
    void on_swDecim_currentIndexChanged(int index);
    void on_gain_valueChanged(int value);
    void on_autoDCOffset_toggled(bool checked);
    void on_dcOffset_toggled(bool checked);
    void on_iqImbalance_toggled(bool checked);
    void on_lpfAuto_toggled(bool checked);
    void on_lpf_changed(quint64 value);
    void updateHardware();
    void updateStatus();
    void handleInputMessages();
    void openDeviceSettingsDialog(const QPoint& p);
};

#endif /* PLUGINS_SAMPLESOURCE_RFNMINPUT_RFNMINPUTGUI_H_ */
