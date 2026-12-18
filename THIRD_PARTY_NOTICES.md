# Third-party notices

The original TikDo firmware, FlipDoCore and USB helper use [GPL-3.0-only](LICENSE). Keep the license, attribution and warranty notices. Mark changes and their dates when distributing modified GPL sources. The font data below retains its own terms. The [license directory](licenses/) contains reference copies. Follow the terms in the exact files you use.

## Included font resource

**TikDo Display Glyphs** is the name of the converted monochrome resource in this project. The two generated tables are derived from [Lato Medium](https://github.com/google/fonts/tree/main/ofl/lato) by tyPoland Lukasz Dziedzic. The original font is not bundled. Its SHA-256 is `d3ac182a6833e005745dd75679fbad081c0b12535df4e93ad8ed57817a31a338`. See the table headers and generation scripts.

Keep the [copyright and SIL Open Font License 1.1](firmware/licenses/Lato-OFL.txt) with the tables. The reserved name **Lato** identifies the original font. References in the file names and implementation identify provenance. Do not use the reserved name to brand a modified font, sell the font on its own or restrict extraction or modification. See the [OFL FAQ, section 1.21](https://openfontlicense.org/ofl-faq/).

## Downloaded dependencies

These are build dependencies for the Feather configuration. The source snapshot contains no vendor SDK, static archives, linked firmware or bootloader. Archive inclusion does not imply that a particular radio feature is enabled.

| Component and origin | Terms and practical obligations when redistributing |
| --- | --- |
| [GxEPD2 1.6.4](https://github.com/ZinggJM/GxEPD2), Jean-Marc Zingg, based on Good Display examples | [GPLv3](LICENSE). Preserve credits, provide corresponding source for covered binaries and mark changes. |
| [Adafruit GFX 2.0.0](https://github.com/adafruit/Adafruit-GFX-Library) and [BusIO 1.17.4](https://github.com/adafruit/Adafruit_BusIO) | [BSD-2-Clause](licenses/Adafruit-GFX.txt) and [MIT](licenses/Adafruit-BusIO.txt). Keep copyright, terms and disclaimers with copies, including documentation for binaries. BusIO is a build dependency. |
| [Arduino-ESP32 3.3.12](https://github.com/espressif/arduino-esp32/tree/3.3.12) including WiFi, WebServer, DNSServer, AsyncUDP, Network, SPI, Wire and Preferences | [LGPL 2.1](licenses/Arduino-LGPL-2.1.txt) with later-version options where stated and Apache-2.0 files. Respect per-file terms. Preserve library source, notices and modification and relinking rights where required. |
| [ESP-IDF 5.5.5](https://github.com/espressif/esp-idf/tree/v5.5.5), [esp_diagnostics 1.3.4](https://github.com/espressif/esp-insights/tree/9974c9ce2d9726e23e35c93eebbef2a7b9d49eed/components/esp_diagnostics), [network_provisioning 1.0.2](https://github.com/espressif/idf-extra-components/tree/7ab0bd2d3dc3a9ea564aa86b3d49f08e86fbfc31/network_provisioning) | [Apache 2.0](licenses/ESP-IDF-Apache-2.0.txt) with [IDF component exceptions](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32s3/COPYRIGHT.html). Retain notices, reproduce applicable NOTICE content and identify changes. |
| ESP32-S3 [Wi-Fi](https://github.com/espressif/esp32-wifi-lib/tree/22bb3517b08760ed43b889013f8a122db0d46da0/esp32s3), [PHY](https://github.com/espressif/esp-phy-lib/tree/59c1234e929212aec0fdda75769b759951235536/esp32s3) and [coexistence](https://github.com/espressif/esp-coex-lib/tree/79e618f033e926d134decc6d95bb1b1850bd032c/esp32s3) | The upstream repositories carry Apache-2.0 license texts. The matched files are precompiled archives. See the binary distribution issue below. |
| SDK networking, crypto and OS | [lwIP](licenses/lwIP-2.txt) and [wpa_supplicant](licenses/wpa.txt) BSD, [FreeRTOS](licenses/FreeRTOS.txt) and [TinyUSB](licenses/TinyUSB-ESP.txt) MIT, [Mbed TLS 3.6.6](licenses/MbedTLS-3.6.6.txt) Apache-2.0 option for crypto. Preserve applicable credits and terms. |
| SDK runtime and supporting libraries | [Newlib 4.3.0](licenses/Newlib.txt) per-file terms, [GCC 14.2 runtime exception](licenses/GCC-exception.txt) subject to eligibility, [cJSON 1.7.19](licenses/cJSON.txt) MIT. Keep applicable notices. The [protobuf-c](licenses/protobuf-c-idf.txt) BSD text is included for reference. |

PlatformIO Core 6.2.0, Espressif32 8.0.0, Python, Node and esptool 5.4.0 are development or installation tools. A first installation uses separate board support assets including TinyUF2.

## Before sharing a compiled image

Building locally for your own use is different from distributing the linked app. The reference build links precompiled radio code and [Xtensa HAL](https://github.com/espressif/esp-idf/tree/v5.5.5/components/xtensa/esp32s3). We have not established that all required corresponding source is available or that an exception applies. Archive downloads and license texts alone do not satisfy the source requirement. This project therefore supplies source only. Review [GPLv3 sections 1, 6 and 7](LICENSE), library relinking requirements, installation information where applicable and all component licenses before distributing builds, including preflashed devices.
