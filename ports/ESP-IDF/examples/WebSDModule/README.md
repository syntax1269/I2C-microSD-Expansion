# WebSDModule — ESP-IDF example

A complete browser file manager: browse, upload, download, delete, mkdir,
rmdir, append, plus a small JSON API.

**What you will learn**
- serving a full UI from `esp_http_server` with no assets on disk
- streamed multipart upload in fixed buffers
- station mode with an access-point fallback

**Hardware:** I²C microSD Expansion module with a FAT16/FAT32/exFAT-formatted microSD card;
SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V (or 5 V, never both). Change the pin
constants at the top of `main/app_main.cpp` if your board is wired differently.

**Run**

```sh
idf.py set-target esp32        # or esp32s3 / esp32c3
idf.py build flash monitor
```

**Expected output:** a URL on the serial console; open it in a browser.
Set the Wi-Fi SSID/password in `idf.py menuconfig` (section "I²C microSD
Expansion web demo"). With no SSID, the example starts the access point
`microsd-expansion` / `microsd-demo` at `192.168.4.1`.

The component is referenced from `../../i2c_microsd_expansion`, so the example
builds from this source tree. A project that installs the component from the
ESP Component Registry uses the managed copy instead and does not need that
line.

See the [component README](../../README.md) and the
[example index](../README.md) for the rest of the set.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
