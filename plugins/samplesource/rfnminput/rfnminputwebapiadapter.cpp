///////////////////////////////////////////////////////////////////////////////////
// Copyright (C) 2026 RFNM <noreply@rfnm.com>                                    //
//                                                                               //
// Implementation of static web API adapters used for preset serialization and   //
// deserialization                                                               //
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

#include "SWGDeviceSettings.h"
#include "rfnminput.h"
#include "rfnminputwebapiadapter.h"

RFNMInputWebAPIAdapter::RFNMInputWebAPIAdapter()
{}

RFNMInputWebAPIAdapter::~RFNMInputWebAPIAdapter()
{}

int RFNMInputWebAPIAdapter::webapiSettingsGet(
        SWGSDRangel::SWGDeviceSettings& response,
        QString& errorMessage)
{
    (void) errorMessage;
    response.setRfnmInputSettings(new SWGSDRangel::SWGRFNMInputSettings());
    response.getRfnmInputSettings()->init();
    RFNMInput::webapiFormatDeviceSettings(response, m_settings);
    return 200;
}

int RFNMInputWebAPIAdapter::webapiSettingsPutPatch(
        bool force,
        const QStringList& deviceSettingsKeys,
        SWGSDRangel::SWGDeviceSettings& response, // query + response
        QString& errorMessage)
{
    (void) force; // no action
    (void) errorMessage;
    RFNMInput::webapiUpdateDeviceSettings(m_settings, deviceSettingsKeys, response);
    return 200;
}
