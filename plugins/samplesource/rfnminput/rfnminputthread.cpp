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

#include "rfnminputthread.h"

RFNMInputThread::RFNMInputThread(rfnm::rx_stream* rxStream, uint32_t blockSizeSamples, SampleSinkFifo* sampleFifo, QObject* parent) :
    QThread(parent),
    m_running(false),
    m_rxStream(rxStream),
    m_blockSizeSamples(blockSizeSamples),
    m_convertBuffer(blockSizeSamples),
    m_sampleFifo(sampleFifo),
    m_log2Decim(0)
{
    m_buf = new qint16[blockSizeSamples*2]; // (I,Q) -> 2 * int16_t
}

RFNMInputThread::~RFNMInputThread()
{
    stopWork();
    delete[] m_buf;
}

void RFNMInputThread::startWork()
{
    if (m_running) return; // return if running already

    m_startWaitMutex.lock();
    start();
    while(!m_running)
        m_startWaiter.wait(&m_startWaitMutex, 100);
    m_startWaitMutex.unlock();
}

void RFNMInputThread::stopWork()
{
    if (!m_running) return; // return if not running

    m_running = false;
    wait();
}

void RFNMInputThread::setLog2Decimation(unsigned int log2_decim)
{
    m_log2Decim = log2_decim;
}

void RFNMInputThread::run()
{
    m_running = true;
    m_startWaiter.wakeAll();

    while (m_running)
    {
        void* buffs[1] = { m_buf };
        size_t elemsRead = 0;
        uint64_t timestampNs = 0;

        rfnm_api_failcode rc = m_rxStream->read(buffs, m_blockSizeSamples, elemsRead, timestampNs, 100000);

        if (elemsRead > 0) {
            convert(m_buf, 2*elemsRead); // size given in number of int16_t (I and Q interleaved)
        }

        // Timeouts and dry dequeues are normal at stream rampup (the DCS reclock takes
        // seconds to settle after a sample rate change), anything else is fatal
        if ((rc == RFNM_API_OK) || (rc == RFNM_API_TIMEOUT) || (rc == RFNM_API_DQBUF_NO_DATA)) {
            continue;
        }

        qCritical("RFNMInputThread::run: stream error: %s", rfnm::device::failcode_to_string(rc));
        break;
    }

    m_running = false;
}

//  Decimate according to specified log2 (ex: log2=4 => decim=16)
void RFNMInputThread::convert(const qint16* buf, qint32 len)
{
    SampleVector::iterator it = m_convertBuffer.begin();

    switch (m_log2Decim)
    {
    case 0:
        m_decimators.decimate1(&it, buf, len);
        break;
    case 1:
        m_decimators.decimate2_cen(&it, buf, len);
        break;
    case 2:
        m_decimators.decimate4_cen(&it, buf, len);
        break;
    case 3:
        m_decimators.decimate8_cen(&it, buf, len);
        break;
    case 4:
        m_decimators.decimate16_cen(&it, buf, len);
        break;
    case 5:
        m_decimators.decimate32_cen(&it, buf, len);
        break;
    case 6:
        m_decimators.decimate64_cen(&it, buf, len);
        break;
    default:
        break;
    }

    m_sampleFifo->write(m_convertBuffer.begin(), it);
}
