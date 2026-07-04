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

#ifndef PLUGINS_SAMPLESOURCE_RFNMINPUT_RFNMINPUTTHREAD_H_
#define PLUGINS_SAMPLESOURCE_RFNMINPUT_RFNMINPUTTHREAD_H_

#include <QThread>
#include <QMutex>
#include <QWaitCondition>

#include <librfnm/device.h>
#include <librfnm/rx_stream.h>

#include "dsp/samplesinkfifo.h"
#include "dsp/decimators.h"

class RFNMInputThread : public QThread
{
    Q_OBJECT

public:
    RFNMInputThread(rfnm::rx_stream* rxStream, uint32_t blockSizeSamples, SampleSinkFifo* sampleFifo, QObject* parent = nullptr);
    ~RFNMInputThread();

    void startWork();
    void stopWork();
    bool isRunning() const { return m_running; }
    void setLog2Decimation(unsigned int log2_decim);

private:
    QMutex m_startWaitMutex;
    QWaitCondition m_startWaiter;
    bool m_running;

    rfnm::rx_stream* m_rxStream;
    qint16 *m_buf;                //!< holds I+Q values of each CS16 sample read from the stream
    uint32_t m_blockSizeSamples;  //!< read chunk size in number of (I,Q) samples
    SampleVector m_convertBuffer; //!< vector of (I,Q) samples used for decimation and scaling conversion
    SampleSinkFifo* m_sampleFifo; //!< DSP sample FIFO (I,Q)

    unsigned int m_log2Decim; // soft decimation

    Decimators<qint32, qint16, SDR_RX_SAMP_SZ, 16, true> m_decimators;

    void run();
    void convert(const qint16* buf, qint32 len);
};

#endif /* PLUGINS_SAMPLESOURCE_RFNMINPUT_RFNMINPUTTHREAD_H_ */
