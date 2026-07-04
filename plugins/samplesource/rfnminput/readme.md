<h1>RFNM input plugin</h1>

<h2>Introduction</h2>

This plugin supports input from [RFNM](https://rfnm.com/) devices using librfnm v2. Devices are reachable over USB, Ethernet (TCP) or, when SDRangel runs on the RFNM itself, the local transport. A device reachable over several transports is enumerated once per transport with the transport shown in the device label, e.g. `RFNM 9KC55SRN (usb)`.

The device synthesizes any sample rate in 1 kHz steps within the range it reports (typically 195.313 kS/s to 160 MS/s). Changing the sample rate reclocks the baseband processor which is a multi second operation: expect the stream to take a few seconds to (re)start after a rate change.

<h2>Interface</h2>

The top and bottom bars of the device window are described [here](../../../sdrgui/device/readme.md)

<h3>1: Start/Stop</h3>

Device start / stop button.

  - Blue triangle icon: device is ready and can be started
  - Green square icon: device is running and can be stopped
  - Magenta (or pink) square icon: an error occurred. The device may need to be closed and re-opened.

<h3>2: Baseband sample rate</h3>

Baseband I/Q sample rate in kS/s. This is the device sample rate (5) divided by the software decimation factor (6).

<h3>3: Frequency</h3>

This is the center frequency of reception in kHz. The limits are the ones reported by the RX channel serving the selected antenna path.

<h3>4: Antenna path</h3>

Select the antenna path among the paths reported by the device. The antenna path also selects the RX channel that provides it: when a path is served by a different channel the stream is moved to that channel.

The **FM** button toggles the FM broadcast band notch filter and the **T** button toggles the antenna bias tee.

The label on the right shows the transport used to reach the device (`usb`, `eth` or `local`).

<h3>5: Device sample rate</h3>

Device sample rate in S/s. Any value in 1 kHz steps within the range reported by the device. A change is applied by quiescing and restarting the stream, which takes a few seconds (baseband processor reclock).

<h3>6: Software decimation</h3>

Decimation factor applied in software to the stream coming from the device: 1 (no decimation), 2, 4, 8, 16, 32, 64. Because the device synthesizes arbitrary rates this is mostly useful to lower the host load without touching the device rate (and thus without the multi second reclock).

<h3>7: Gain</h3>

Channel gain in dB. The range is the one reported by the RX channel serving the selected antenna path.

<h3>8: DC and IQ correction</h3>

  - **DCC**: librfnm stream automatic DC offset removal (device side, ADC interleaving aware). On by default.
  - **DC**: software DC offset removal
  - **IQ**: software IQ imbalance correction

<h3>9: RFIC low pass filter</h3>

RFIC low pass filter bandwidth in kHz (1 to 160 MHz). With **Auto** engaged the bandwidth tracks the sample rate using the value suggested by librfnm. Disengage **Auto** to set it manually.

<h3>10: Stream status</h3>

The stream indicator turns green while the stream is delivering data. The counter on its right is the cumulative number of stream packets dropped by the transport and turns red when drops occurred in the last period: a rising count means the transport cannot sustain the configured sample rate.
