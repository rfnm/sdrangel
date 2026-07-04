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

#ifndef PLUGINS_SAMPLESOURCE_RFNMINPUT_RFNMINPUTSETTINGS_H_
#define PLUGINS_SAMPLESOURCE_RFNMINPUT_RFNMINPUTSETTINGS_H_

#include <QString>
#include <QStringList>

struct RFNMInputSettings
{
    QString m_title;
    quint64 m_centerFrequency;
    qint32  m_devSampleRate;  //!< Device sample rate in S/s (free value, the device synthesizes in 1 kHz steps)
    quint32 m_log2Decim;      //!< Software decimation
    qint32  m_lpfBW;          //!< RFIC low pass filter bandwidth in Hz. 0 means automatic (tracks the sample rate)
    qint32  m_gain;           //!< Channel gain in dB
    QString m_antennaPath;    //!< librfnm RF path name. Empty means the channel preferred path
    bool    m_fmNotch;        //!< FM broadcast band notch filter
    bool    m_biasTee;        //!< Antenna bias tee
    bool    m_autoDCOffset;   //!< librfnm stream automatic DC offset removal
    bool    m_dcBlock;        //!< Software DC blocker
    bool    m_iqCorrection;   //!< Software IQ imbalance correction
    QString m_transport;      //!< Transport override: "auto", "usb", "eth" or "local". "auto" uses the enumerated device
    QString m_address;        //!< Device address when the transport is overridden: USB serial or TCP IPv4 address
    bool     m_useReverseAPI;
    QString  m_reverseAPIAddress;
    uint16_t m_reverseAPIPort;
    uint16_t m_reverseAPIDeviceIndex;

    RFNMInputSettings();
    void resetToDefaults();
    QByteArray serialize() const;
    bool deserialize(const QByteArray& data);
    void applySettings(const QStringList& settingsKeys, const RFNMInputSettings& settings);
    QString getDebugString(const QStringList& settingsKeys, bool force=false) const;
};

#endif /* PLUGINS_SAMPLESOURCE_RFNMINPUT_RFNMINPUTSETTINGS_H_ */
