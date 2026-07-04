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

#include <string.h>

#include <QDebug>
#include <QNetworkReply>
#include <QBuffer>

#include "SWGDeviceSettings.h"
#include "SWGDeviceState.h"
#include "SWGDeviceReport.h"
#include "SWGRFNMInputReport.h"

#include "device/deviceapi.h"
#include "dsp/dspcommands.h"

#include "rfnminput.h"
#include "rfnminputthread.h"

MESSAGE_CLASS_DEFINITION(RFNMInput::MsgConfigureRFNMInput, Message)
MESSAGE_CLASS_DEFINITION(RFNMInput::MsgStartStop, Message)
MESSAGE_CLASS_DEFINITION(RFNMInput::MsgGetStreamInfo, Message)
MESSAGE_CLASS_DEFINITION(RFNMInput::MsgReportStreamInfo, Message)

RFNMInput::RFNMInput(DeviceAPI *deviceAPI) :
    m_deviceAPI(deviceAPI),
    m_settings(),
    m_dev(nullptr),
    m_rxStream(nullptr),
    m_rfnmInputThread(nullptr),
    m_deviceDescription("RFNM"),
    m_running(false)
{
    m_sampleFifo.setLabel(m_deviceDescription);
    openDevice();
    m_deviceAPI->setNbSourceStreams(1);
    m_networkManager = new QNetworkAccessManager();
    QObject::connect(
        m_networkManager,
        &QNetworkAccessManager::finished,
        this,
        &RFNMInput::networkManagerFinished
    );
}

RFNMInput::~RFNMInput()
{
    QObject::disconnect(
        m_networkManager,
        &QNetworkAccessManager::finished,
        this,
        &RFNMInput::networkManagerFinished
    );
    delete m_networkManager;

    if (m_running) {
        stop();
    }

    closeDevice();
}

void RFNMInput::destroy()
{
    delete this;
}

bool RFNMInput::openDevice()
{
    if (m_dev) {
        closeDevice();
    }

    if (!m_sampleFifo.setSize(1<<19))
    {
        qCritical("RFNMInput::openDevice: could not allocate SampleFifo");
        return false;
    }

    // The enumerated serial carries the transport: "<serial>:usb", "<serial>:eth:<ipv4>"
    // or "<serial>:local". The transport/address settings override it so that a remote
    // instance can be reached even when broadcast discovery cannot see it.
    enum rfnm::transport transport = rfnm::TRANSPORT_FIND;
    std::string address;
    QString serialStr = m_deviceAPI->getSamplingDeviceSerial();
    QStringList serialParts = serialStr.split(':');

    if (m_settings.m_transport == "usb")
    {
        transport = rfnm::TRANSPORT_USB;
        address = m_settings.m_address.toStdString();
    }
    else if ((m_settings.m_transport == "eth") || (m_settings.m_transport == "tcp"))
    {
        transport = rfnm::TRANSPORT_TCP;
        address = m_settings.m_address.toStdString();
    }
    else if (m_settings.m_transport == "local")
    {
        transport = rfnm::TRANSPORT_LOCAL;
    }
    else if (serialParts.size() >= 2)
    {
        if (serialParts[1] == "usb")
        {
            transport = rfnm::TRANSPORT_USB;
            address = serialParts[0].toStdString();
        }
        else if ((serialParts[1] == "eth") && (serialParts.size() >= 3))
        {
            transport = rfnm::TRANSPORT_TCP;
            address = serialParts[2].toStdString();
        }
        else if (serialParts[1] == "local")
        {
            transport = rfnm::TRANSPORT_LOCAL;
        }
    }

    try
    {
        m_dev = new rfnm::device(transport, address);
    }
    catch (const std::exception& e)
    {
        qCritical("RFNMInput::openDevice: could not open RFNM %s: %s", qPrintable(serialStr), e.what());
        m_dev = nullptr;
        return false;
    }

    qDebug("RFNMInput::openDevice: opened RFNM %s", qPrintable(serialStr));

    const struct rfnm_dev_hwinfo *hwInfo = m_dev->get_hwinfo();
    m_deviceDescription = QString::fromLatin1(
        reinterpret_cast<const char*>(hwInfo->motherboard.user_readable_name),
        strnlen(reinterpret_cast<const char*>(hwInfo->motherboard.user_readable_name), sizeof(hwInfo->motherboard.user_readable_name)));

    // Map each antenna path to a channel that provides it, preferring the channel that
    // reports it as preferred. The antenna path therefore selects the RX channel.
    m_antennaPaths.clear();
    uint32_t rxChannelCount = m_dev->get_rx_channel_count();

    for (uint32_t i = 0; i < rxChannelCount; i++)
    {
        const struct rfnm_api_rx_ch *ch = m_dev->get_rx_channel(i);

        for (unsigned int j = 0; j < sizeof(ch->path_possible)/sizeof(ch->path_possible[0]); j++)
        {
            rfnm_rf_path path = ch->path_possible[j];

            if (path == RFNM_PATH_NULL) {
                continue;
            }

            QString name = QString::fromStdString(rfnm::device::rf_path_to_string(path));
            bool alreadyListed = false;

            for (const auto& antennaPath : m_antennaPaths)
            {
                if (antennaPath.m_name == name)
                {
                    alreadyListed = true;
                    break;
                }
            }

            if (!alreadyListed) {
                m_antennaPaths.append(AntennaPath{name, path, (int) i});
            }
        }
    }

    for (uint32_t i = 0; i < rxChannelCount; i++)
    {
        const struct rfnm_api_rx_ch *ch = m_dev->get_rx_channel(i);
        QString preferredName = QString::fromStdString(rfnm::device::rf_path_to_string(ch->path_preferred));

        for (auto& antennaPath : m_antennaPaths)
        {
            if (antennaPath.m_name == preferredName)
            {
                antennaPath.m_path = ch->path_preferred;
                antennaPath.m_channel = i;
                break;
            }
        }
    }

    if (m_antennaPaths.size() == 0)
    {
        qCritical("RFNMInput::openDevice: device has no RX antenna path");
        closeDevice();
        return false;
    }

    return true;
}

void RFNMInput::closeDevice()
{
    if (m_rxStream)
    {
        m_rxStream->stop();
        delete m_rxStream;
        m_rxStream = nullptr;
    }

    if (m_dev)
    {
        delete m_dev;
        m_dev = nullptr;
    }

    m_deviceDescription = "RFNM";
}

void RFNMInput::init()
{
    applySettings(m_settings, QList<QString>(), true);
}

bool RFNMInput::startStream()
{
    int channel = getChannelIndex(m_settings.m_antennaPath);

    rfnm_api_failcode rc = m_dev->set_stream_format(rfnm::STREAM_FORMAT_CS16);

    if (rc != RFNM_API_OK)
    {
        qCritical("RFNMInput::startStream: could not set stream format: %s", rfnm::device::failcode_to_string(rc));
        return false;
    }

    rc = m_dev->set_samp_rate(m_settings.m_devSampleRate, 2000000);

    if (rc != RFNM_API_OK)
    {
        qCritical("RFNMInput::startStream: could not set sample rate to %d S/s: %s", m_settings.m_devSampleRate, rfnm::device::failcode_to_string(rc));
        return false;
    }

    // Channels left enabled by a previous session block stream creation, so force
    // everything off first. The full configuration is applied right after anyway.
    uint16_t applyMask = 0;

    for (uint32_t i = 0; i < m_dev->get_rx_channel_count(); i++)
    {
        if (m_dev->get_rx_channel(i)->enable != RFNM_CH_RF_OFF)
        {
            m_dev->set_rx_channel_status(i, RFNM_CH_RF_OFF, RFNM_CH_STREAM_AUTO, false);
            applyMask |= rfnm::rx_channel_apply_flags[i];
        }
    }

    if (applyMask) {
        m_dev->apply(applyMask, true, 20000000);
    }

    stageChannelSettings(channel, m_settings);

    // A sample rate change makes this apply retune the DCS, which is a multi-second
    // full reset of the baseband processor - give it time instead of failing
    rc = m_dev->apply(rfnm::rx_channel_apply_flags[channel], true, 20000000);

    if (rc != RFNM_API_OK)
    {
        qCritical("RFNMInput::startStream: could not configure channel %d: %s", channel, rfnm::device::failcode_to_string(rc));
        return false;
    }

    // Create and start the stream (this enables the channel)
    m_rxStream = m_dev->rx_stream_create(rfnm::channel_flags[channel]);
    m_rxStream->set_auto_dc_offset(m_settings.m_autoDCOffset);
    rc = m_rxStream->start();

    if (rc != RFNM_API_OK)
    {
        qCritical("RFNMInput::startStream: could not start stream: %s", rfnm::device::failcode_to_string(rc));
        delete m_rxStream;
        m_rxStream = nullptr;
        return false;
    }

    // Read chunks of ~5 ms to strike a balance between latency and overhead
    uint32_t blockSizeSamples = m_settings.m_devSampleRate / 200;
    blockSizeSamples = blockSizeSamples < 4096 ? 4096 : blockSizeSamples > 1048576 ? 1048576 : blockSizeSamples;

    m_rfnmInputThread = new RFNMInputThread(m_rxStream, blockSizeSamples, &m_sampleFifo);
    m_rfnmInputThread->setLog2Decimation(m_settings.m_log2Decim);
    m_rfnmInputThread->startWork();

    return true;
}

void RFNMInput::stopStream()
{
    if (m_rfnmInputThread)
    {
        m_rfnmInputThread->stopWork();
        delete m_rfnmInputThread;
        m_rfnmInputThread = nullptr;
    }

    if (m_rxStream)
    {
        m_rxStream->stop(); // this disables the channel
        delete m_rxStream;
        m_rxStream = nullptr;
    }
}

bool RFNMInput::restartStream()
{
    stopStream();
    return startStream();
}

bool RFNMInput::start()
{
    QMutexLocker mutexLocker(&m_mutex);

    if (m_running) {
        return true;
    }

    if (!m_dev)
    {
        if (!openDevice()) {
            return false;
        }
    }

    if (!startStream()) {
        return false;
    }

    m_running = true;

    qDebug("RFNMInput::start: started");

    int sampleRate = m_settings.m_devSampleRate / (1<<m_settings.m_log2Decim);
    DSPSignalNotification *notif = new DSPSignalNotification(sampleRate, m_settings.m_centerFrequency);
    m_deviceAPI->getDeviceEngineInputMessageQueue()->push(notif);

    return m_running;
}

void RFNMInput::stop()
{
    QMutexLocker mutexLocker(&m_mutex);

    if (!m_running) {
        return;
    }

    qDebug("RFNMInput::stop");
    m_running = false;

    stopStream();
}

QByteArray RFNMInput::serialize() const
{
    return m_settings.serialize();
}

bool RFNMInput::deserialize(const QByteArray& data)
{
    bool success = true;

    if (!m_settings.deserialize(data))
    {
        m_settings.resetToDefaults();
        success = false;
    }

    MsgConfigureRFNMInput* message = MsgConfigureRFNMInput::create(m_settings, QList<QString>(), true);
    m_inputMessageQueue.push(message);

    if (m_guiMessageQueue)
    {
        MsgConfigureRFNMInput* messageToGUI = MsgConfigureRFNMInput::create(m_settings, QList<QString>(), true);
        m_guiMessageQueue->push(messageToGUI);
    }

    return success;
}

const QString& RFNMInput::getDeviceDescription() const
{
    return m_deviceDescription;
}

int RFNMInput::getSampleRate() const
{
    return m_settings.m_devSampleRate / (1<<m_settings.m_log2Decim);
}

quint64 RFNMInput::getCenterFrequency() const
{
    return m_settings.m_centerFrequency;
}

void RFNMInput::setCenterFrequency(qint64 centerFrequency)
{
    RFNMInputSettings settings = m_settings;
    settings.m_centerFrequency = centerFrequency;

    MsgConfigureRFNMInput* message = MsgConfigureRFNMInput::create(settings, QList<QString>{"centerFrequency"}, false);
    m_inputMessageQueue.push(message);

    if (m_guiMessageQueue)
    {
        MsgConfigureRFNMInput* messageToGUI = MsgConfigureRFNMInput::create(settings, QList<QString>{"centerFrequency"}, false);
        m_guiMessageQueue->push(messageToGUI);
    }
}

void RFNMInput::getSampleRateRange(quint64& min, quint64& max) const
{
    if (m_dev)
    {
        min = m_dev->get_hwinfo()->clock.samp_rate_min;
        max = m_dev->get_hwinfo()->clock.samp_rate_max;
    }
    else
    {
        min = 195313;
        max = 160000000;
    }
}

QStringList RFNMInput::getAntennaPaths() const
{
    QStringList paths;

    for (const auto& antennaPath : m_antennaPaths) {
        paths.append(antennaPath.m_name);
    }

    return paths;
}

qint32 RFNMInput::getSuggestedLpfBW(qint32 devSampleRate) const
{
    const struct rfnm_dev_hwinfo_clock *clock = m_dev ? &m_dev->get_hwinfo()->clock : nullptr;
    return ((qint32) rfnm::device::suggested_lpf_bw(devSampleRate, clock)) * 1000000;
}

int RFNMInput::getChannelIndex(const QString& antennaPath) const
{
    for (const auto& path : m_antennaPaths)
    {
        if (path.m_name == antennaPath) {
            return path.m_channel;
        }
    }

    return m_antennaPaths.size() > 0 ? m_antennaPaths.front().m_channel : 0;
}

rfnm_rf_path RFNMInput::getRFPath(const QString& antennaPath) const
{
    for (const auto& path : m_antennaPaths)
    {
        if (path.m_name == antennaPath) {
            return path.m_path;
        }
    }

    return m_antennaPaths.size() > 0 ? m_antennaPaths.front().m_path : RFNM_PATH_NULL;
}

void RFNMInput::getGainRange(qint32& min, qint32& max, int channel) const
{
    if (m_dev && ((uint32_t) channel < m_dev->get_rx_channel_count()))
    {
        // GCC cannot pass references to values in packed structs, so copy to the stack
        struct rfnm_range_8b gainRange = m_dev->get_rx_channel(channel)->gain_range;
        min = gainRange.min;
        max = gainRange.max;
    }
    else
    {
        min = -100;
        max = 100;
    }
}

void RFNMInput::getFrequencyRange(qint64& min, qint64& max, int channel) const
{
    if (m_dev && ((uint32_t) channel < m_dev->get_rx_channel_count()))
    {
        min = m_dev->get_rx_channel(channel)->freq_min;
        max = m_dev->get_rx_channel(channel)->freq_max;
    }
    else
    {
        min = 10000000LL;
        max = 7200000000LL;
    }
}

qint32 RFNMInput::getLpfBwMHz(const RFNMInputSettings& settings) const
{
    // Zero means automatic: the filter tracks the sample rate
    if (settings.m_lpfBW == 0)
    {
        const struct rfnm_dev_hwinfo_clock *clock = m_dev ? &m_dev->get_hwinfo()->clock : nullptr;
        return rfnm::device::suggested_lpf_bw(settings.m_devSampleRate, clock);
    }

    qint32 mhz = settings.m_lpfBW / 1000000;
    return mhz < 1 ? 1 : mhz > 160 ? 160 : mhz;
}

void RFNMInput::stageChannelSettings(int channel, const RFNMInputSettings& settings)
{
    m_dev->set_rx_channel_status(channel, RFNM_CH_RF_OFF, RFNM_CH_STREAM_AUTO, false);
    m_dev->set_rx_channel_freq(channel, settings.m_centerFrequency, false);
    m_dev->set_rx_channel_gain(channel, settings.m_gain, false);
    m_dev->set_rx_channel_rfic_lpf_bw(channel, getLpfBwMHz(settings), false);
    m_dev->set_rx_channel_fm_notch(channel, settings.m_fmNotch ? RFNM_FM_NOTCH_ON : RFNM_FM_NOTCH_OFF, false);
    m_dev->set_rx_channel_bias_tee(channel, settings.m_biasTee ? RFNM_BIAS_TEE_ON : RFNM_BIAS_TEE_OFF, false);
    m_dev->set_rx_channel_path(channel, getRFPath(settings.m_antennaPath), false);
}

bool RFNMInput::handleMessage(const Message& message)
{
    if (MsgConfigureRFNMInput::match(message))
    {
        MsgConfigureRFNMInput& conf = (MsgConfigureRFNMInput&) message;
        qDebug() << "RFNMInput::handleMessage: MsgConfigureRFNMInput";

        bool success = applySettings(conf.getSettings(), conf.getSettingsKeys(), conf.getForce());

        if (!success) {
            qDebug("RFNMInput::handleMessage: RFNM config error");
        }

        return true;
    }
    else if (MsgStartStop::match(message))
    {
        MsgStartStop& cmd = (MsgStartStop&) message;
        qDebug() << "RFNMInput::handleMessage: MsgStartStop: " << (cmd.getStartStop() ? "start" : "stop");

        if (cmd.getStartStop())
        {
            if (m_deviceAPI->initDeviceEngine()) {
                m_deviceAPI->startDeviceEngine();
            }
        }
        else
        {
            m_deviceAPI->stopDeviceEngine();
        }

        if (m_settings.m_useReverseAPI) {
            webapiReverseSendStartStop(cmd.getStartStop());
        }

        return true;
    }
    else if (MsgGetStreamInfo::match(message))
    {
        if (m_deviceAPI->getSamplingDeviceGUIMessageQueue())
        {
            if (m_dev && m_running)
            {
                uint64_t ok;
                uint64_t dropped;
                m_dev->get_rx_stream_stats(ok, dropped);
                MsgReportStreamInfo *report = MsgReportStreamInfo::create(true, ok, dropped);
                m_deviceAPI->getSamplingDeviceGUIMessageQueue()->push(report);
            }
            else
            {
                MsgReportStreamInfo *report = MsgReportStreamInfo::create(false, 0, 0);
                m_deviceAPI->getSamplingDeviceGUIMessageQueue()->push(report);
            }
        }

        return true;
    }
    else
    {
        return false;
    }
}

bool RFNMInput::applySettings(const RFNMInputSettings& settings, const QList<QString>& settingsKeys, bool force)
{
    qDebug() << "RFNMInput::applySettings: "
        << " force: " << force
        << settings.getDebugString(settingsKeys, force);

    QMutexLocker mutexLocker(&m_mutex);

    bool forwardChange = false;
    bool reopenDevice = false;
    bool restart = false;
    uint16_t applyMask = 0;
    int channel = getChannelIndex(settings.m_antennaPath);

    if (settingsKeys.contains("dcBlock") || settingsKeys.contains("iqCorrection") || force) {
        m_deviceAPI->configureCorrections(settings.m_dcBlock, settings.m_iqCorrection);
    }

    if (settingsKeys.contains("transport") || settingsKeys.contains("address")) {
        reopenDevice = true;
    }

    if (settingsKeys.contains("devSampleRate") || force)
    {
        forwardChange = true;

        // The rate is only committed by the next channel apply and a live stream keeps
        // flowing at the old rate, so quiesce and restart the stream around it
        if (m_running && (settings.m_devSampleRate != m_settings.m_devSampleRate)) {
            restart = true;
        }
    }

    if (settingsKeys.contains("log2Decim") || force)
    {
        forwardChange = true;

        if (m_rfnmInputThread)
        {
            m_rfnmInputThread->setLog2Decimation(settings.m_log2Decim);
            qDebug() << "RFNMInput::applySettings: set decimation to " << (1<<settings.m_log2Decim);
        }
    }

    if (settingsKeys.contains("antennaPath") || force)
    {
        // The antenna path selects the RX channel, so moving to a path served by
        // another channel means recreating the stream on that channel
        if (m_running && (channel != getChannelIndex(m_settings.m_antennaPath))) {
            restart = true;
        } else if (m_dev && m_running) {
            m_dev->set_rx_channel_path(channel, getRFPath(settings.m_antennaPath), false);
            applyMask |= rfnm::rx_channel_apply_flags[channel];
        }
    }

    if (settingsKeys.contains("centerFrequency") || force)
    {
        forwardChange = true;

        if (m_dev && m_running)
        {
            m_dev->set_rx_channel_freq(channel, settings.m_centerFrequency, false);
            applyMask |= rfnm::rx_channel_apply_flags[channel];
        }
    }

    if (settingsKeys.contains("gain") || force)
    {
        if (m_dev && m_running)
        {
            m_dev->set_rx_channel_gain(channel, settings.m_gain, false);
            applyMask |= rfnm::rx_channel_apply_flags[channel];
        }
    }

    if (settingsKeys.contains("lpfBW") || settingsKeys.contains("devSampleRate") || force)
    {
        if (m_dev && m_running && !restart)
        {
            m_dev->set_rx_channel_rfic_lpf_bw(channel, getLpfBwMHz(settings), false);
            applyMask |= rfnm::rx_channel_apply_flags[channel];
        }
    }

    if (settingsKeys.contains("fmNotch") || force)
    {
        if (m_dev && m_running)
        {
            m_dev->set_rx_channel_fm_notch(channel, settings.m_fmNotch ? RFNM_FM_NOTCH_ON : RFNM_FM_NOTCH_OFF, false);
            applyMask |= rfnm::rx_channel_apply_flags[channel];
        }
    }

    if (settingsKeys.contains("biasTee") || force)
    {
        if (m_dev && m_running)
        {
            m_dev->set_rx_channel_bias_tee(channel, settings.m_biasTee ? RFNM_BIAS_TEE_ON : RFNM_BIAS_TEE_OFF, false);
            applyMask |= rfnm::rx_channel_apply_flags[channel];
        }
    }

    if (settingsKeys.contains("autoDCOffset") || force)
    {
        if (m_rxStream) {
            m_rxStream->set_auto_dc_offset(settings.m_autoDCOffset);
        }
    }

    if (settings.m_useReverseAPI)
    {
        bool fullUpdate = (settingsKeys.contains("useReverseAPI") && settings.m_useReverseAPI) ||
            settingsKeys.contains("reverseAPIAddress") ||
            settingsKeys.contains("reverseAPIPort") ||
            settingsKeys.contains("reverseAPIDeviceIndex");
        webapiReverseSendSettings(settingsKeys, settings, fullUpdate || force);
    }

    if (force) {
        m_settings = settings;
    } else {
        m_settings.applySettings(settingsKeys, settings);
    }

    if (reopenDevice && !m_running)
    {
        closeDevice();
        openDevice();
    }

    if (restart)
    {
        if (!restartStream()) {
            qCritical("RFNMInput::applySettings: could not restart the stream");
        }
    }
    else if (applyMask && m_dev && m_running)
    {
        rfnm_api_failcode rc = m_dev->apply(applyMask, true, 20000000);

        if (rc != RFNM_API_OK) {
            qCritical("RFNMInput::applySettings: could not apply channel settings: %s", rfnm::device::failcode_to_string(rc));
        }
    }

    if (forwardChange)
    {
        int sampleRate = m_settings.m_devSampleRate / (1<<m_settings.m_log2Decim);
        DSPSignalNotification *notif = new DSPSignalNotification(sampleRate, m_settings.m_centerFrequency);
        m_deviceAPI->getDeviceEngineInputMessageQueue()->push(notif);
    }

    return true;
}

int RFNMInput::webapiSettingsGet(
                SWGSDRangel::SWGDeviceSettings& response,
                QString& errorMessage)
{
    (void) errorMessage;
    response.setRfnmInputSettings(new SWGSDRangel::SWGRFNMInputSettings());
    response.getRfnmInputSettings()->init();
    webapiFormatDeviceSettings(response, m_settings);
    return 200;
}

int RFNMInput::webapiSettingsPutPatch(
                bool force,
                const QStringList& deviceSettingsKeys,
                SWGSDRangel::SWGDeviceSettings& response, // query + response
                QString& errorMessage)
{
    (void) errorMessage;
    RFNMInputSettings settings = m_settings;
    webapiUpdateDeviceSettings(settings, deviceSettingsKeys, response);

    MsgConfigureRFNMInput *msg = MsgConfigureRFNMInput::create(settings, deviceSettingsKeys, force);
    m_inputMessageQueue.push(msg);

    if (m_guiMessageQueue) // forward to GUI if any
    {
        MsgConfigureRFNMInput *msgToGUI = MsgConfigureRFNMInput::create(settings, deviceSettingsKeys, force);
        m_guiMessageQueue->push(msgToGUI);
    }

    webapiFormatDeviceSettings(response, settings);
    return 200;
}

void RFNMInput::webapiUpdateDeviceSettings(
        RFNMInputSettings& settings,
        const QStringList& deviceSettingsKeys,
        SWGSDRangel::SWGDeviceSettings& response)
{
    if (deviceSettingsKeys.contains("title")) {
        settings.m_title = *response.getRfnmInputSettings()->getTitle();
    }
    if (deviceSettingsKeys.contains("centerFrequency")) {
        settings.m_centerFrequency = response.getRfnmInputSettings()->getCenterFrequency();
    }
    if (deviceSettingsKeys.contains("devSampleRate")) {
        settings.m_devSampleRate = response.getRfnmInputSettings()->getDevSampleRate();
    }
    if (deviceSettingsKeys.contains("log2Decim")) {
        settings.m_log2Decim = response.getRfnmInputSettings()->getLog2Decim();
    }
    if (deviceSettingsKeys.contains("lpfBW")) {
        settings.m_lpfBW = response.getRfnmInputSettings()->getLpfBw();
    }
    if (deviceSettingsKeys.contains("gain")) {
        settings.m_gain = response.getRfnmInputSettings()->getGain();
    }
    if (deviceSettingsKeys.contains("antennaPath")) {
        settings.m_antennaPath = *response.getRfnmInputSettings()->getAntennaPath();
    }
    if (deviceSettingsKeys.contains("fmNotch")) {
        settings.m_fmNotch = response.getRfnmInputSettings()->getFmNotch() != 0;
    }
    if (deviceSettingsKeys.contains("biasTee")) {
        settings.m_biasTee = response.getRfnmInputSettings()->getBiasTee() != 0;
    }
    if (deviceSettingsKeys.contains("autoDCOffset")) {
        settings.m_autoDCOffset = response.getRfnmInputSettings()->getAutoDcOffset() != 0;
    }
    if (deviceSettingsKeys.contains("dcBlock")) {
        settings.m_dcBlock = response.getRfnmInputSettings()->getDcBlock() != 0;
    }
    if (deviceSettingsKeys.contains("iqCorrection")) {
        settings.m_iqCorrection = response.getRfnmInputSettings()->getIqCorrection() != 0;
    }
    if (deviceSettingsKeys.contains("transport")) {
        settings.m_transport = *response.getRfnmInputSettings()->getTransport();
    }
    if (deviceSettingsKeys.contains("address")) {
        settings.m_address = *response.getRfnmInputSettings()->getAddress();
    }
    if (deviceSettingsKeys.contains("useReverseAPI")) {
        settings.m_useReverseAPI = response.getRfnmInputSettings()->getUseReverseApi() != 0;
    }
    if (deviceSettingsKeys.contains("reverseAPIAddress")) {
        settings.m_reverseAPIAddress = *response.getRfnmInputSettings()->getReverseApiAddress();
    }
    if (deviceSettingsKeys.contains("reverseAPIPort")) {
        settings.m_reverseAPIPort = response.getRfnmInputSettings()->getReverseApiPort();
    }
    if (deviceSettingsKeys.contains("reverseAPIDeviceIndex")) {
        settings.m_reverseAPIDeviceIndex = response.getRfnmInputSettings()->getReverseApiDeviceIndex();
    }
}

void RFNMInput::webapiFormatDeviceSettings(SWGSDRangel::SWGDeviceSettings& response, const RFNMInputSettings& settings)
{
    if (response.getRfnmInputSettings()->getTitle()) {
        *response.getRfnmInputSettings()->getTitle() = settings.m_title;
    } else {
        response.getRfnmInputSettings()->setTitle(new QString(settings.m_title));
    }

    response.getRfnmInputSettings()->setCenterFrequency(settings.m_centerFrequency);
    response.getRfnmInputSettings()->setDevSampleRate(settings.m_devSampleRate);
    response.getRfnmInputSettings()->setLog2Decim(settings.m_log2Decim);
    response.getRfnmInputSettings()->setLpfBw(settings.m_lpfBW);
    response.getRfnmInputSettings()->setGain(settings.m_gain);

    if (response.getRfnmInputSettings()->getAntennaPath()) {
        *response.getRfnmInputSettings()->getAntennaPath() = settings.m_antennaPath;
    } else {
        response.getRfnmInputSettings()->setAntennaPath(new QString(settings.m_antennaPath));
    }

    response.getRfnmInputSettings()->setFmNotch(settings.m_fmNotch ? 1 : 0);
    response.getRfnmInputSettings()->setBiasTee(settings.m_biasTee ? 1 : 0);
    response.getRfnmInputSettings()->setAutoDcOffset(settings.m_autoDCOffset ? 1 : 0);
    response.getRfnmInputSettings()->setDcBlock(settings.m_dcBlock ? 1 : 0);
    response.getRfnmInputSettings()->setIqCorrection(settings.m_iqCorrection ? 1 : 0);

    if (response.getRfnmInputSettings()->getTransport()) {
        *response.getRfnmInputSettings()->getTransport() = settings.m_transport;
    } else {
        response.getRfnmInputSettings()->setTransport(new QString(settings.m_transport));
    }

    if (response.getRfnmInputSettings()->getAddress()) {
        *response.getRfnmInputSettings()->getAddress() = settings.m_address;
    } else {
        response.getRfnmInputSettings()->setAddress(new QString(settings.m_address));
    }

    response.getRfnmInputSettings()->setUseReverseApi(settings.m_useReverseAPI ? 1 : 0);

    if (response.getRfnmInputSettings()->getReverseApiAddress()) {
        *response.getRfnmInputSettings()->getReverseApiAddress() = settings.m_reverseAPIAddress;
    } else {
        response.getRfnmInputSettings()->setReverseApiAddress(new QString(settings.m_reverseAPIAddress));
    }

    response.getRfnmInputSettings()->setReverseApiPort(settings.m_reverseAPIPort);
    response.getRfnmInputSettings()->setReverseApiDeviceIndex(settings.m_reverseAPIDeviceIndex);
}

void RFNMInput::webapiFormatDeviceReport(SWGSDRangel::SWGDeviceReport& response)
{
    bool success = false;
    quint64 packetsOK = 0;
    quint64 packetsDropped = 0;
    quint64 sampleRateMin = 0;
    quint64 sampleRateMax = 0;

    getSampleRateRange(sampleRateMin, sampleRateMax);

    if (m_dev)
    {
        uint64_t ok;
        uint64_t dropped;
        m_dev->get_rx_stream_stats(ok, dropped);
        packetsOK = ok;
        packetsDropped = dropped;
        success = true;
    }

    response.getRfnmInputReport()->setSuccess(success ? 1 : 0);
    response.getRfnmInputReport()->setStreamActive(m_running ? 1 : 0);
    response.getRfnmInputReport()->setPacketsOk(packetsOK);
    response.getRfnmInputReport()->setPacketsDropped(packetsDropped);
    response.getRfnmInputReport()->setSampleRateMin(sampleRateMin);
    response.getRfnmInputReport()->setSampleRateMax(sampleRateMax);

    response.getRfnmInputReport()->setAntennaPaths(new QList<QString*>);

    for (const auto& antennaPath : m_antennaPaths) {
        response.getRfnmInputReport()->getAntennaPaths()->append(new QString(antennaPath.m_name));
    }
}

int RFNMInput::webapiReportGet(
        SWGSDRangel::SWGDeviceReport& response,
        QString& errorMessage)
{
    (void) errorMessage;
    response.setRfnmInputReport(new SWGSDRangel::SWGRFNMInputReport());
    response.getRfnmInputReport()->init();
    webapiFormatDeviceReport(response);
    return 200;
}

int RFNMInput::webapiRunGet(
        SWGSDRangel::SWGDeviceState& response,
        QString& errorMessage)
{
    (void) errorMessage;
    m_deviceAPI->getDeviceEngineStateStr(*response.getState());
    return 200;
}

int RFNMInput::webapiRun(
        bool run,
        SWGSDRangel::SWGDeviceState& response,
        QString& errorMessage)
{
    (void) errorMessage;
    m_deviceAPI->getDeviceEngineStateStr(*response.getState());
    MsgStartStop *message = MsgStartStop::create(run);
    m_inputMessageQueue.push(message);

    if (m_guiMessageQueue) // forward to GUI if any
    {
        MsgStartStop *msgToGUI = MsgStartStop::create(run);
        m_guiMessageQueue->push(msgToGUI);
    }

    return 200;
}

void RFNMInput::webapiReverseSendSettings(const QList<QString>& deviceSettingsKeys, const RFNMInputSettings& settings, bool force)
{
    SWGSDRangel::SWGDeviceSettings *swgDeviceSettings = new SWGSDRangel::SWGDeviceSettings();
    swgDeviceSettings->setDirection(0); // single Rx
    swgDeviceSettings->setOriginatorIndex(m_deviceAPI->getDeviceSetIndex());
    swgDeviceSettings->setDeviceHwType(new QString("RFNM"));
    swgDeviceSettings->setRfnmInputSettings(new SWGSDRangel::SWGRFNMInputSettings());
    SWGSDRangel::SWGRFNMInputSettings *swgRFNMInputSettings = swgDeviceSettings->getRfnmInputSettings();

    // transfer data that has been modified. When force is on transfer all data except reverse API data

    if (deviceSettingsKeys.contains("title") || force) {
        swgRFNMInputSettings->setTitle(new QString(settings.m_title));
    }
    if (deviceSettingsKeys.contains("centerFrequency") || force) {
        swgRFNMInputSettings->setCenterFrequency(settings.m_centerFrequency);
    }
    if (deviceSettingsKeys.contains("devSampleRate") || force) {
        swgRFNMInputSettings->setDevSampleRate(settings.m_devSampleRate);
    }
    if (deviceSettingsKeys.contains("log2Decim") || force) {
        swgRFNMInputSettings->setLog2Decim(settings.m_log2Decim);
    }
    if (deviceSettingsKeys.contains("lpfBW") || force) {
        swgRFNMInputSettings->setLpfBw(settings.m_lpfBW);
    }
    if (deviceSettingsKeys.contains("gain") || force) {
        swgRFNMInputSettings->setGain(settings.m_gain);
    }
    if (deviceSettingsKeys.contains("antennaPath") || force) {
        swgRFNMInputSettings->setAntennaPath(new QString(settings.m_antennaPath));
    }
    if (deviceSettingsKeys.contains("fmNotch") || force) {
        swgRFNMInputSettings->setFmNotch(settings.m_fmNotch ? 1 : 0);
    }
    if (deviceSettingsKeys.contains("biasTee") || force) {
        swgRFNMInputSettings->setBiasTee(settings.m_biasTee ? 1 : 0);
    }
    if (deviceSettingsKeys.contains("autoDCOffset") || force) {
        swgRFNMInputSettings->setAutoDcOffset(settings.m_autoDCOffset ? 1 : 0);
    }
    if (deviceSettingsKeys.contains("dcBlock") || force) {
        swgRFNMInputSettings->setDcBlock(settings.m_dcBlock ? 1 : 0);
    }
    if (deviceSettingsKeys.contains("iqCorrection") || force) {
        swgRFNMInputSettings->setIqCorrection(settings.m_iqCorrection ? 1 : 0);
    }
    if (deviceSettingsKeys.contains("transport") || force) {
        swgRFNMInputSettings->setTransport(new QString(settings.m_transport));
    }
    if (deviceSettingsKeys.contains("address") || force) {
        swgRFNMInputSettings->setAddress(new QString(settings.m_address));
    }

    QString deviceSettingsURL = QString("http://%1:%2/sdrangel/deviceset/%3/device/settings")
            .arg(settings.m_reverseAPIAddress)
            .arg(settings.m_reverseAPIPort)
            .arg(settings.m_reverseAPIDeviceIndex);
    m_networkRequest.setUrl(QUrl(deviceSettingsURL));
    m_networkRequest.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    QBuffer *buffer = new QBuffer();
    buffer->open((QBuffer::ReadWrite));
    buffer->write(swgDeviceSettings->asJson().toUtf8());
    buffer->seek(0);

    // Always use PATCH to avoid passing reverse API settings
    QNetworkReply *reply = m_networkManager->sendCustomRequest(m_networkRequest, "PATCH", buffer);
    buffer->setParent(reply);

    delete swgDeviceSettings;
}

void RFNMInput::webapiReverseSendStartStop(bool start)
{
    SWGSDRangel::SWGDeviceSettings *swgDeviceSettings = new SWGSDRangel::SWGDeviceSettings();
    swgDeviceSettings->setDirection(0); // single Rx
    swgDeviceSettings->setOriginatorIndex(m_deviceAPI->getDeviceSetIndex());
    swgDeviceSettings->setDeviceHwType(new QString("RFNM"));

    QString deviceSettingsURL = QString("http://%1:%2/sdrangel/deviceset/%3/device/run")
            .arg(m_settings.m_reverseAPIAddress)
            .arg(m_settings.m_reverseAPIPort)
            .arg(m_settings.m_reverseAPIDeviceIndex);
    m_networkRequest.setUrl(QUrl(deviceSettingsURL));
    m_networkRequest.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    QBuffer *buffer = new QBuffer();
    buffer->open((QBuffer::ReadWrite));
    buffer->write(swgDeviceSettings->asJson().toUtf8());
    buffer->seek(0);
    QNetworkReply *reply;

    if (start) {
        reply = m_networkManager->sendCustomRequest(m_networkRequest, "POST", buffer);
    } else {
        reply = m_networkManager->sendCustomRequest(m_networkRequest, "DELETE", buffer);
    }

    buffer->setParent(reply);
    delete swgDeviceSettings;
}

void RFNMInput::networkManagerFinished(QNetworkReply *reply)
{
    QNetworkReply::NetworkError replyError = reply->error();

    if (replyError)
    {
        qWarning() << "RFNMInput::networkManagerFinished:"
                << " error(" << (int) replyError
                << "): " << replyError
                << ": " << reply->errorString();
    }
    else
    {
        QString answer = reply->readAll();
        answer.chop(1); // remove last \n
        qDebug("RFNMInput::networkManagerFinished: reply:\n%s", answer.toStdString().c_str());
    }

    reply->deleteLater();
}
