# ryuw122

Native ESPHome component for the REYAX **RYUW122** UWB (ultra-wideband) ranging module, driven over UART with AT commands.
The module runs as an **ANCHOR** (outputs the distance to a TAG) or as a **TAG** (answers the anchors); data can travel in both directions.

All settings are pushed to the module at boot, one AT command at a time (waiting for `+OK`, with up to 3 attempts per command), so the module's small UART buffer is never flooded.

## Hardware notes

| RYUW122 pin | ESP32 | Notes |
|---|---|---|
| VDD | 3V3 | 2.4 - 3.6 V. The bare module has no regulator: never use 5 V. |
| GND | GND | Common ground. |
| TXD | UART RX pin | Replies and distances. |
| RXD | UART TX pin | AT commands. |
| NRST | any GPIO | Active low. **Use `reset_pin`**: on ESP32 the module may stay silent without a reset pulse at boot. |
| PA7 | - | Output: high while the TAG radio is enabled (`AT+TAGD`). Can be left unconnected. |

### Example pinout (ESP32-S3-DevKitC-1)

This is the wiring used by [test_ryuw122_esp32s3.yaml](test_ryuw122_esp32s3.yaml):

| RYUW122 pin | ESP32-S3 pin | YAML option |
|---|---|---|
| VDD | 3V3 | - |
| GND | GND | - |
| TXD | GPIO16 | `uart: rx_pin` (with `mode: INPUT_PULLUP`) |
| RXD | GPIO17 | `uart: tx_pin` |
| NRST | GPIO5 | `ryuw122: reset_pin` |
| PA7 | not connected | - |

Cross the data wires (ESP TX to module RXD, ESP RX to module TXD). The pin order on small breakout boards may be mirrored between the two faces: check the silkscreen.
An unconnected or unpowered TXD line floats and produces random bytes on the ESP RX pin; enabling the internal pull-up on `rx_pin` makes the line idle high and the noise disappear.

## Installation

```yaml
external_components:
  - source: github://SeByDocKy/myESPhome
    components: [ryuw122]
```

## Configuration

```yaml
uart:
  id: uart_uwb
  tx_pin: GPIO17
  rx_pin:
    number: GPIO16
    mode: INPUT_PULLUP
  baud_rate: 115200

ryuw122:
  id: uwb
  uart_id: uart_uwb
  reset_pin: GPIO5
  mode: ANCHOR
  network_id: "REYAX123"
  address: "ANCHOR01"
  password: "FABC0002EEDCAA90FABC0002EEDCAA90"
```

| Option | Type | Default | Description |
|---|---|---|---|
| `mode` | `TAG`, `ANCHOR`, `SLEEP` | `TAG` | `AT+MODE` (0 = TAG, 1 = ANCHOR, 2 = sleep). |
| `network_id` | string | `REYAX123` | `AT+NETWORKID`, 1-8 ASCII characters. Only modules with the same ID talk to each other. |
| `address` | string | `DAVID123` | `AT+ADDRESS`, 1-8 ASCII characters, unique per module. |
| `password` | string | none | `AT+CPIN`, 32 hexadecimal characters (AES128 key), identical on all modules of the network. |
| `channel` | `5`, `9` | `5` | `AT+CHANNEL`: 5 = 6489.6 MHz, 9 = 7987.2 MHz. |
| `bandwidth` | `850KBPS`, `6.8MBPS` | `850KBPS` | `AT+BANDWIDTH`, data rate. |
| `tx_power` | 0 - 5 | `5` | `AT+CRFOP`: 5 = -32 dBm (maximum, best range) ... 0 = -65 dBm. |
| `calibration` | -100 - 100 | `0` | `AT+CAL`, distance correction in cm. |
| `rssi_enable` | boolean | `true` | `AT+RSSI`, append the RSSI to received frames. |
| `tag_rf_enable_ms` | 0 - 28000 | `0` | `AT+TAGD`, RF-on time of a TAG (0 = always on). Only sent in TAG mode. |
| `tag_rf_disable_ms` | 0 - 28000 | `0` | `AT+TAGD`, RF-off time of a TAG. The ANCHOR must send during the TAG RF-on windows. |
| `reset_pin` | pin | none | GPIO wired to NRST. Pulsed low at boot. |
| `reset_duration` | time | `100ms` | Length of the low pulse on `reset_pin`. |
| `boot_delay` | time | `1s` | Wait after the reset pulse before the first AT command. |

Settings are stored in the module flash by the AT commands; they are re-applied at every boot.

## Sensors

| Key | Unit | Description |
|---|---|---|
| `distance` | cm | Distance to the TAG, updated on every `+ANCHOR_RCV` (ANCHOR only). |
| `rssi` | dBm | Signal strength of the last received frame (needs `rssi_enable: true`). |

```yaml
sensor:
  - platform: ryuw122
    ryuw122_id: uwb
    distance:
      name: ${name}_distance
    rssi:
      name: ${name}_rssi
```

## Text sensors

| Key | Description |
|---|---|
| `last_data` | Last ASCII payload received. |

```yaml
text_sensor:
  - platform: ryuw122
    ryuw122_id: uwb
    last_data:
      name: ${name}_last_data
```

## Triggers

| Trigger | Variables | Description |
|---|---|---|
| `on_anchor_rcv` | `tag_address` (string), `payload` (string), `distance` (float, cm), `rssi` (int, dBm) | ANCHOR received a frame from a TAG. |
| `on_tag_rcv` | `payload` (string), `rssi` (int, dBm) | TAG received a frame from an ANCHOR. |

## Actions

| Action | Description |
|---|---|
| `ryuw122.anchor_send` | `AT+ANCHOR_SEND`: send a payload to a TAG (`tag_address`, `payload`). The TAG answers and the ANCHOR computes the distance. |
| `ryuw122.tag_send` | `AT+TAG_SEND`: store a payload in the TAG, to be read by the ANCHOR. |

```yaml
interval:
  - interval: 1s
    then:
      - ryuw122.anchor_send:
          id: uwb
          tag_address: "TAG00001"
          payload: "PING"
```

The payload is ASCII, 12 bytes maximum. The payload length of the ANCHOR and of the TAG must not differ by more than 3 bytes, otherwise the distance may not be computed (pad with null bytes if needed).
Sends are ignored until the module configuration is finished, and at most 4 commands are queued.

## Examples

Complete, ready to flash examples on an ESP32-S3:

- [test_ryuw122_esp32s3.yaml](test_ryuw122_esp32s3.yaml): ANCHOR that polls a TAG and publishes distance, RSSI and last payload (the TAG variant is given as comments).
- [test_ryuw122_esp32s3_tag.yaml](test_ryuw122_esp32s3_tag.yaml): the matching TAG (stores a payload with `tag_send` and answers the ANCHOR). Flash it on a second board.

## Troubleshooting

At the end of the boot configuration, a summary of every step is logged once at `INFO` level:

```
[I][ryuw122]: Initialization complete: 10/10 steps OK
[I][ryuw122]:   [OK]     AT
[I][ryuw122]:   [OK]     AT+MODE=1
[I][ryuw122]:   [OK]     AT+NETWORKID=REYAX123
...
```

If a step fails, the summary is logged as a warning and the failed steps are marked `[FAILED]`.

| Log | Meaning |
|---|---|
| `Timeout waiting for response to: AT` | The module does not answer. Check power, wiring, baud rate and `reset_pin`. |
| `RX buffer overflow ... (first bytes: 00:00:...)` | Only noise on the RX line: floating or wrong RX pin, or wrong baud rate. |
| `module configuration not finished, command dropped` | A send was requested before the boot configuration ended. |

## License

MIT License

Copyright (c) e-2-nomy

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
