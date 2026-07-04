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

#ifndef PLUGINS_SAMPLESOURCE_RFNMINPUT_RFNMINPUT_H_
#define PLUGINS_SAMPLESOURCE_RFNMINPUT_RFNMINPUT_H_

#include <QString>
#include <QByteArray>
#include <QMutex>
#include <QNetworkRequest>

#include <librfnm/device.h>
#include <librfnm/rx_stream.h>

#include "dsp/devicesamplesource.h"

#include "rfnminputsettings.h"

class QNetworkAccessManager;
class QNetworkReply;
class DeviceAPI;
class RFNMInputThread;

class RFNMInput : public DeviceSampleSource {
    Q_OBJECT
public:
    class MsgConfigureRFNMInput : public Message {
        MESSAGE_CLASS_DECLARATION

    public:
        const RFNMInputSettings& getSettings() const { return m_settings; }
        const QList<QString>& getSettingsKeys() const { return m_settingsKeys; }
        bool getForce() const { return m_force; }

        static MsgConfigureRFNMInput* create(const RFNMInputSettings& settings, const QList<QString>& settingsKeys, bool force)
        {
            return new MsgConfigureRFNMInput(settings, settingsKeys, force);
        }

    private:
        RFNMInputSettings m_settings;
        QList<QString> m_settingsKeys;
        bool m_force;

        MsgConfigureRFNMInput(const RFNMInputSettings& settings, const QList<QString>& settingsKeys, bool force) :
            Message(),
            m_settings(settings),
            m_settingsKeys(settingsKeys),
            m_force(force)
        { }
    };

    class MsgStartStop : public Message {
        MESSAGE_CLASS_DECLARATION

    public:
        bool getStartStop() const { return m_startStop; }

        static MsgStartStop* create(bool startStop) {
            return new MsgStartStop(startStop);
        }

    protected:
        bool m_startStop;

        MsgStartStop(bool startStop) :
            Message(),
            m_startStop(startStop)
        { }
    };

    class MsgGetStreamInfo : public Message {
        MESSAGE_CLASS_DECLARATION

    public:
        static MsgGetStreamInfo* create() {
            return new MsgGetStreamInfo();
        }

    private:
        MsgGetStreamInfo() :
            Message()
        { }
    };

    class MsgReportStreamInfo : public Message {
        MESSAGE_CLASS_DECLARATION

    public:
        bool     getSuccess() const { return m_success; }
        quint64  getPacketsOK() const { return m_packetsOK; }
        quint64  getPacketsDropped() const { return m_packetsDropped; }

        static MsgReportStreamInfo* create(bool success, quint64 packetsOK, quint64 packetsDropped)
        {
            return new MsgReportStreamInfo(success, packetsOK, packetsDropped);
        }

    private:
        bool     m_success;
        quint64  m_packetsOK;      //!< Cumulative count of stream packets received
        quint64  m_packetsDropped; //!< Cumulative count of stream packets dropped by the transport

        MsgReportStreamInfo(bool success, quint64 packetsOK, quint64 packetsDropped) :
            Message(),
            m_success(success),
            m_packetsOK(packetsOK),
            m_packetsDropped(packetsDropped)
        { }
    };

    RFNMInput(DeviceAPI *deviceAPI);
    virtual ~RFNMInput();
    virtual void destroy();

    virtual void init();
    virtual bool start();
    virtual void stop();

    virtual QByteArray serialize() const;
    virtual bool deserialize(const QByteArray& data);

    virtual void setMessageQueueToGUI(MessageQueue *queue) { m_guiMessageQueue = queue; }
    virtual const QString& getDeviceDescription() const;
    virtual int getSampleRate() const;
    virtual void setSampleRate(int sampleRate) { (void) sampleRate; }
    virtual quint64 getCenterFrequency() const;
    virtual void setCenterFrequency(qint64 centerFrequency);

    virtual bool handleMessage(const Message& message);

    virtual int webapiSettingsGet(
                SWGSDRangel::SWGDeviceSettings& response,
                QString& errorMessage);

    virtual int webapiSettingsPutPatch(
                bool force,
                const QStringList& deviceSettingsKeys,
                SWGSDRangel::SWGDeviceSettings& response, // query + response
                QString& errorMessage);

    virtual int webapiReportGet(
            SWGSDRangel::SWGDeviceReport& response,
            QString& errorMessage);

    virtual int webapiRunGet(
            SWGSDRangel::SWGDeviceState& response,
            QString& errorMessage);

    virtual int webapiRun(
            bool run,
            SWGSDRangel::SWGDeviceState& response,
            QString& errorMessage);

    static void webapiFormatDeviceSettings(
            SWGSDRangel::SWGDeviceSettings& response,
            const RFNMInputSettings& settings);

    static void webapiUpdateDeviceSettings(
            RFNMInputSettings& settings,
            const QStringList& deviceSettingsKeys,
            SWGSDRangel::SWGDeviceSettings& response);

    void getSampleRateRange(quint64& min, quint64& max) const;
    QStringList getAntennaPaths() const;
    void getGainRange(qint32& min, qint32& max) const { getGainRange(min, max, getChannelIndex(m_settings.m_antennaPath)); }
    void getFrequencyRange(qint64& min, qint64& max) const { getFrequencyRange(min, max, getChannelIndex(m_settings.m_antennaPath)); }
    qint32 getSuggestedLpfBW(qint32 devSampleRate) const;

private:
    //! One selectable antenna path and the RX channel that provides it
    struct AntennaPath
    {
        QString m_name;
        rfnm_rf_path m_path;
        int m_channel;
    };

    DeviceAPI *m_deviceAPI;
    QRecursiveMutex m_mutex;
    RFNMInputSettings m_settings;
    rfnm::device* m_dev;
    rfnm::rx_stream* m_rxStream;
    RFNMInputThread* m_rfnmInputThread;
    QString m_deviceDescription;
    QList<AntennaPath> m_antennaPaths;
    bool m_running;
    QNetworkAccessManager *m_networkManager;
    QNetworkRequest m_networkRequest;

    bool openDevice();
    void closeDevice();
    bool startStream();
    void stopStream();
    bool restartStream();
    bool applySettings(const RFNMInputSettings& settings, const QList<QString>& settingsKeys, bool force);
    void stageChannelSettings(int channel, const RFNMInputSettings& settings);
    int getChannelIndex(const QString& antennaPath) const;
    rfnm_rf_path getRFPath(const QString& antennaPath) const;
    void getGainRange(qint32& min, qint32& max, int channel) const;
    void getFrequencyRange(qint64& min, qint64& max, int channel) const;
    qint32 getLpfBwMHz(const RFNMInputSettings& settings) const;
    void webapiFormatDeviceReport(SWGSDRangel::SWGDeviceReport& response);
    void webapiReverseSendSettings(const QList<QString>& deviceSettingsKeys, const RFNMInputSettings& settings, bool force);
    void webapiReverseSendStartStop(bool start);

private slots:
    void networkManagerFinished(QNetworkReply *reply);
};

#endif /* PLUGINS_SAMPLESOURCE_RFNMINPUT_RFNMINPUT_H_ */
