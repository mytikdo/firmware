# Reference hardware

Adafruit Feather ESP32-S3 **#5477** with 4 MB flash and 2 MB PSRAM. Use the [Feather pinout](https://learn.adafruit.com/adafruit-esp32-s3-feather/pinouts) and GPIO numbers below. Wire with power removed. Use 3.3 V logic and a shared ground.

| Connection | ESP32-S3 GPIO |
| --- | --- |
| Task buttons 1 through 6, pads A0 through A5 | 18, 17, 16, 15, 14, 8 respectively |
| Separate Setup button | 12 |
| Display power enable, CS, DC | 11, 10, 9 |
| Display reset, BUSY | 6, 5 |
| Display clock, data in (MOSI) | 36, 35 |
| On-board I²C power, SDA, SCL | 7, 3, 4 |

Connect each normally open momentary switch independently between its input and ground. Ignore the BOOT hint on the final setup screen. To reopen setup, hold the separate GPIO 12 button for three to under six seconds and release. DFU/BOOT is for entering download mode during recovery. Connect the display HAT supply to 3.3 V and GND. PWR is an enable signal.

The reference Waveshare 7.5-inch monochrome V2 e-paper HAT is 800 × 480, drawn in portrait (rotation 3). The selected GxEPD2 driver is `GxEPD2_750_GDEY075T7` (UC8179). The panel marking has not been independently confirmed. Do not infer support for other panels or colour models.

Use USB for service and a compatible single-cell LiPo with the Feather's specified connector polarity for battery operation. Follow [Adafruit's power guidance](https://learn.adafruit.com/adafruit-esp32-s3-feather/power-management). The on-board MAX17048 at 0x36 reports voltage and estimated state of charge. It does not measure charging current. A short Setup press requests a reading. The alpha can display `?` and `-- %` when the gauge reports an implausible estimate, including near full charge. This indicates an unknown percentage. Holding Setup for six seconds or more enters service mode on release. Use `sleep on` at 115200 baud and disconnect USB to allow normal sleep.
