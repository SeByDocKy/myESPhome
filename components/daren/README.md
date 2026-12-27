# daren

RS485 bus for Daren / BASEN LiFePO4 BMS (for example DR48100, DR-JC03). Each battery pack is declared with
[`daren_bms`](../daren_bms/README.md), which provides all the entities.

The hub owns the UART, sends one request at a time, polls the packs in turn and checks every reply
(address, return code, length, checksum).

## Configuration

```yaml
external_components:
  - source: github://SeByDocKy/myESPhome@main
    components: [daren, daren_bms]
    refresh: 10s

uart:
  id: uart_daren
  tx_pin: GPIO17
  rx_pin: GPIO18
  baud_rate: 19200
  rx_buffer_size: 512

daren:
  id: daren_bus
  uart_id: uart_daren
  response_timeout: 500ms
```

| Option | Type / unit | Default | Description |
|---|---|---|---|
| `id` | ID | generated | ID used by `daren_bms` (`daren_id`) |
| `uart_id` | ID | the only UART | UART wired to the RS485 transceiver |
| `flow_control_pin` | GPIO | none | DE and /RE pin, only for transceivers without automatic direction |
| `response_timeout` | time (ms) | `500ms` | Maximum wait for a complete reply |

## UART settings

| Setting | Value |
|---|---|
| Baud rate | 19200 bit/s (the BASEN document also mentions 9600) |
| Format | 8 data bits, no parity, 1 stop bit |
| `rx_buffer_size` | 512 bytes (replies reach 256 bytes) |
| Gap between two exchanges | 50 ms |

## Wiring

RJ45 port of the pack, from the manufacturer manual (check with a multimeter before connecting):

| RJ45 pin | Signal |
|---|---|
| 1 (or 3) | RS485 B |
| 7 | RS485 A |

Pins 4 and 5 are CAN H and CAN L: do not connect the RS485 transceiver there.

## Only one master

The ESP32 is a bus master. A pack set as *master* by its DIP switches polls the other packs on the same RS485
bus, which would collide with the ESP32. This component has no listen-only mode.

## Protocol

It is **not Modbus**: ASCII frames in the style of YD/T1363.3, every byte sent as two hexadecimal characters.

```
~ 22 01 4A 42 E002 01 FD28 \r
  VER ADR CID1 CID2 LENGTH INFO CHKSUM
```

| Service (CID2) | Request INFO (pack 1) | Content |
|---|---|---|
| `0x42` | `01` | Live values and status words |
| `0x51` | empty | Hardware type, product and project codes, software version |
| `0x83` | `0101` | Protection counters |
| `0xB0` module 3 | `010103FF00` | Serial number |
| `0xB0` module 4 | `010104FF00` | Capacity and energy totals |

Raw frames are logged as `TX` / `RX` with `logger: level: VERBOSE`.

Reference: https://github.com/cpttinkering/daren-485

## Test files

| File | Content |
|---|---|
| `test_daren_default.yaml` | One pack, all entities |
| `test_daren_2packs.yaml` | Two packs, addresses 1 and 2 |

## License

MIT License

Copyright (c) 2026 e-2-nomy

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
