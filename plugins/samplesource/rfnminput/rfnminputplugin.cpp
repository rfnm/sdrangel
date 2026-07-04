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

#include <QtPlugin>

#include <librfnm/device.h>

#include "plugin/pluginapi.h"
#include "rfnminputplugin.h"
#include "rfnminputwebapiadapter.h"
#ifdef SERVER_MODE
#include "rfnminput.h"
#else
#include "rfnminputgui.h"
#endif

const PluginDescriptor RFNMInputPlugin::m_pluginDescriptor = {
    QStringLiteral("RFNM"),
    QStringLiteral("RFNM Input"),
    QStringLiteral("7.22.1"),
    QStringLiteral("(c) RFNM"),
    QStringLiteral("https://github.com/f4exb/sdrangel"),
    true,
    QStringLiteral("https://github.com/f4exb/sdrangel")
};

static constexpr const char* const m_hardwareID = "RFNM";
static constexpr const char* const m_deviceTypeID = RFNMINPUT_DEVICE_TYPE_ID;

RFNMInputPlugin::RFNMInputPlugin(QObject* parent) :
    QObject(parent)
{
}

const PluginDescriptor& RFNMInputPlugin::getPluginDescriptor() const
{
    return m_pluginDescriptor;
}

void RFNMInputPlugin::initPlugin(PluginAPI* pluginAPI)
{
    pluginAPI->registerSampleSource(m_deviceTypeID, this);
}

void RFNMInputPlugin::enumOriginDevices(QStringList& listedHwIds, OriginDevices& originDevices)
{
    if (listedHwIds.contains(m_hardwareID)) { // check if it was done
        return;
    }

    // Discover devices on all transports. A device reachable over several transports
    // is enumerated once per transport.
    std::vector<struct rfnm::dev_info> devices;

    try
    {
        devices = rfnm::device::find(rfnm::TRANSPORT_FIND);
    }
    catch (const std::exception& e)
    {
        qCritical("RFNMInputPlugin::enumOriginDevices: failed to list RFNM devices: %s", e.what());
    }

    int deviceIndex = 0;

    for (const auto& device : devices)
    {
        const char *hwSerialChars = reinterpret_cast<const char*>(device.hwinfo.motherboard.serial_number);
        QString hwSerial = QString::fromLatin1(hwSerialChars, strnlen(hwSerialChars, sizeof(device.hwinfo.motherboard.serial_number)));
        QString transport;
        QString serial;

        switch (device.transport)
        {
        case rfnm::TRANSPORT_USB:
            transport = "usb";
            serial = QString("%1:usb").arg(hwSerial);
            break;
        case rfnm::TRANSPORT_TCP:
            transport = "eth";
            serial = QString("%1:eth:%2").arg(hwSerial).arg(QString::fromStdString(device.address));
            break;
        case rfnm::TRANSPORT_LOCAL:
            transport = "local";
            serial = QString("%1:local").arg(hwSerial);
            break;
        default:
            continue;
        }

        QString displayableName(QString("RFNM %1 (%2)").arg(hwSerial).arg(transport));

        originDevices.append(OriginDevice(
            displayableName,
            m_hardwareID,
            serial,
            deviceIndex,
            1, // nb Rx
            0  // nb Tx
        ));

        qDebug("RFNMInputPlugin::enumOriginDevices: enumerated RFNM device %s", qPrintable(serial));
        deviceIndex++;
    }

    listedHwIds.append(m_hardwareID);
}

PluginInterface::SamplingDevices RFNMInputPlugin::enumSampleSources(const OriginDevices& originDevices)
{
    SamplingDevices result;

    for (OriginDevices::const_iterator it = originDevices.begin(); it != originDevices.end(); ++it)
    {
        if (it->hardwareId == m_hardwareID)
        {
            result.append(SamplingDevice(
                it->displayableName,
                m_hardwareID,
                m_deviceTypeID,
                it->serial,
                it->sequence,
                PluginInterface::SamplingDevice::PhysicalDevice,
                PluginInterface::SamplingDevice::StreamSingleRx,
                1,
                0
            ));
            qDebug("RFNMInputPlugin::enumSampleSources: enumerated RFNM device #%d", it->sequence);
        }
    }

    return result;
}

#ifdef SERVER_MODE
DeviceGUI* RFNMInputPlugin::createSampleSourcePluginInstanceGUI(
        const QString& sourceId,
        QWidget **widget,
        DeviceUISet *deviceUISet)
{
    (void) sourceId;
    (void) widget;
    (void) deviceUISet;
    return nullptr;
}
#else
DeviceGUI* RFNMInputPlugin::createSampleSourcePluginInstanceGUI(
        const QString& sourceId,
        QWidget **widget,
        DeviceUISet *deviceUISet)
{
    if (sourceId == m_deviceTypeID)
    {
        RFNMInputGui* gui = new RFNMInputGui(deviceUISet);
        *widget = gui;
        return gui;
    }
    else
    {
        return nullptr;
    }
}
#endif

DeviceSampleSource *RFNMInputPlugin::createSampleSourcePluginInstance(const QString& sourceId, DeviceAPI *deviceAPI)
{
    if (sourceId == m_deviceTypeID)
    {
        RFNMInput* input = new RFNMInput(deviceAPI);
        return input;
    }
    else
    {
        return nullptr;
    }
}

DeviceWebAPIAdapter *RFNMInputPlugin::createDeviceWebAPIAdapter() const
{
    return new RFNMInputWebAPIAdapter();
}
