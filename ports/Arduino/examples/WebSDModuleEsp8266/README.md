# WebSDModuleEsp8266

A slim Wi-Fi file browser for the ESP8266 (including the ESP-01S with its
limited pins and flash).

> **Security:** this demo has no authentication and is intended for a
> trusted LAN only. Dynamic filenames and `DIR` arguments are HTML-, URL-
> and JSON-escaped before rendering, but the endpoints themselves are open.

Edit the Wi-Fi credentials at the top of the sketch, select your ESP8266 board
and speed in PlatformIO (80 MHz or 160 MHz CPU options are provided), build and
upload. The serial console prints the board's address once it joins the network.

The browser lists files, uploads new ones, and downloads or deletes existing
ones. A page shows `MAX_ENTRIES` (16) entries and says on the page when a folder
has more, because the module's `listDir()` reports "possibly truncated" rather
than an exact fit; raise `MAX_ENTRIES` to show more in one page. Every page is
streamed a line at a time, so a longer folder costs no extra RAM.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
