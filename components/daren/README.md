# daren

RS485 bus for Daren / BASEN LiFePO4 BMS (for example DR48100, DR-JC03), used with
[`daren_bms`](../daren_bms/README.md), one entry per pack.

The protocol is **not Modbus**: it is a YD/T1363.3 style ASCII protocol
(`~22014A42E00201FD28\r`). Reference: https://github.com/cpttinkering/daren-485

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

| Option | Default | Description |
|---|---|---|
| `flow_control_pin` | none | DE/RE pin, only for transceivers without automatic direction |
| `response_timeout` | `500ms` | Maximum wait for a reply |

## Wiring

RJ45 port of the pack (from the manual, check before connecting): RS485 B on pin 1 (or 3),
RS485 A on pin 7.

## Only one master

The ESP32 is a bus master. A pack set as *master* by its DIP switches polls the other
packs on the same RS485 bus, which would collide with the ESP32. This component does not
have a listen-only mode.

## Tests

`test_daren_default.yaml` (one pack) and `test_daren_2packs.yaml`.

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
