# I²C microSD Expansion — Arduino Library

**Add FAT16, FAT32 and exFAT file storage to any Arduino board with just two wires.**

The [I²C microSD Expansion](https://github.com/syntax1269/I2C-microSD-Expansion) module owns
the SD card and the FAT16/FAT32/exFAT filesystem. Your sketch talks to it over plain I²C: open a
file, write bytes, read them back, list a directory — without an SD library, SPI
bus, level shifter, or a FAT/exFAT stack in your sketch. The same module also exposes
spare expansion pins and an on-board bit-bang engine that can drive a
WS2812B strip or play a timed pin script by itself.

This is the **Arduino host library**. There are also
[CircuitPython](https://github.com/syntax1269/I2C_microSD_Expansion_CircuitPython)
and [Qwiic Python](https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py)
ports with the same API and the same `microSDexp` instance name. The
[MicroPython](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython),
[ESP-IDF](https://github.com/syntax1269/I2C_microSD_Expansion_ESP-IDF) and
[Zephyr](https://github.com/syntax1269/I2C_microSD_Expansion_Zephyr) and
[ESPHome](https://github.com/syntax1269/I2C-microSD-Expansion_ESPHome) ports
expose the same wire protocol.
Source and issue tracker: [I2C-microSD-Expansion_Arduino](https://github.com/syntax1269/I2C-microSD-Expansion_Arduino).

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.

---

## Why use this module?

| Task | Without the module | With the module |
|---|---|---|
| Write a data file | SD library + SPI + 4+ pins + level shifting | `writeText("log.csv", row)` |
| Read a config file | Same, plus FAT/exFAT parsing and RAM buffers | `openRead("config.txt")` → `read()` |
| List a directory | Write your own FAT/exFAT directory parser | `listDir("/")` returns ready-to-use entries |
| Check card health | Inspect the volume and card | `cardInfo()` returns capacity, FAT type, SPI clock |
| Long filenames | LFN support costs code size | Works out of the box (paths up to 259 chars) |
| Drive a WS2812B strip | LED library + RMT/SPI + extra pins | `showNeoPixels(pin, grb, count)` |
| Pulse a spare pin | Another GPIO and a timer | `setPinMode()` / `pwmWrite()` |

One file is open per module at a time, by design. `close()` and `sync()` are a
**committed-data barrier**: they return after the module reports the bytes
written to the card (and, for `close()`, the file closed), so a clean restart
sees them. `sync()` waits without closing; with a writable streaming handle and
zero bytes written in the session, it returns `true` without polling and keeps a
latched error, and while an async operation is pending it refuses locally with
`MICROSDEXP_INVALID`. In revision 2, `exists()`, `isDirectory()`, `fileSize()`
and `fileSize64()` refuse locally with `MICROSDEXP_INVALID` and no bus traffic
while a writable streaming handle is open so they cannot replace the commit
counter in `STATUS.result`; read-only and append handles may query, and queries
leave the cursor and read stream intact. They are **not** a power-failure
transaction guarantee. The SD card may still be finishing internal flash work,
and a cut during a directory or FAT metadata update can damage the filesystem
and may require filesystem repair or a reformat. Use the staged, checksummed
pattern in `ConfigSaveLoad` for settings that must survive an unclean cut.

State is **per instance** by default: each `I2CmicroSD` object owns its own
active-file handle and fixed I/O buffer, so one object per module keeps several
modules independent. Define `I2CMICROSD_GLOBAL_STATE=1` for the legacy single
shared handle/buffer — smallest RAM, but safe for exactly one instance only.

What is still shared is the **physical I²C bus**: one `Wire` controller, one set
of pins and one clock for every module on it. Configure the clock once with
`I2CmicroSD::configureBus()` and call `begin(address)` for each module.

The library is not reentrant, interrupt-safe or thread-safe. Do not call it from
an ISR, and serialize access if more than one task can reach the same instance
or the bus; per-instance buffers protect modules from each other, not calls from
each other.

---

## Requirements

- **Arduino-compatible board** with an I²C (Wire) peripheral — Uno/Nano, Mega,
  ESP32, ESP8266, RP2040, SAMD, ATtiny (via TinyWireM), and others.
- **I²C microSD Expansion module** with a microSD card (FAT16, FAT32 or exFAT; the module can format an unformatted or unknown card in place with mode 0 auto, mode 1 force FAT or mode 2 force exFAT — no PC needed).
- Call `version()` at startup to read the module's three-line identification
  banner. `diagnostics()` also prints the protocol revision, the module's
  measured clock and the card's negotiated SPI clock.

---

## Wiring

Four wires connect the host to the module:

| Host | Module |
|---|---|
| SDA | SDA |
| SCL | SCL |
| GND | GND |
| 3.3 V **or** 5 V | Power (choose one — never both) |

- **I²C level translation:** SDA/SCL pass through an on-module level
  translator. The external side is referenced to VIN (3.3 V or 5 V), so 3.3 V
  and 5 V host logic is accepted and no external shifter is needed on the bus.
  The MCU side runs at 3.3 V.
- **Pull-ups:** 3.3 kΩ are fitted on the module. If your host already supplies
  pull-ups, remove the module's via the underside trace cut. 3.3 kΩ is chosen
  over 4.7 kΩ so 1 MHz (Fm+) works reliably.
- **Power: 5 V *or* 3.3 V — pick one.** Never tie both supplies to the module.
- **Expansion pins are direct 3.3 V MCU pins and are not 5 V tolerant.** The
  absolute maximum is VDD + 0.3 V (3.6 V at VDD = 3.3 V). The board exposes
  PA5, PA6, PA7, PA0, PA1 and PA4. A 5 V WS2812B strip needs a level shifter
  on its DIN.

On boards where Wire does not default to the pins you want, call
`Wire.begin(sda, scl)` **before** `microSDexp.begin()`. On boards with default
pins, a plain `Wire.begin()` is enough. The library never reconfigures your pins.

See [docs/wiring.md](docs/wiring.md) for the pinout and board-specific notes.

---

## Install

**Arduino IDE — Library Manager:** Sketch → Include Library → Manage Libraries →
search for `I2C_microSD_Expansion` → Install.

**Arduino IDE — from source:** copy this folder into your sketchbook's
`libraries/` directory (keep the folder name) and restart the IDE.

**PlatformIO:** add the library to `lib_deps`, or drop this folder into your
project's `lib/` directory.

---

## Quick start

```cpp
#include <I2C_microSD_Expansion.h>
#include <Wire.h>

I2CmicroSD microSDexp;

void setup() {
  Serial.begin(115200);
  Wire.begin();                       // or Wire.begin(sda, scl) on custom boards

  if (!microSDexp.begin(0x6E, 400000)) {
    Serial.println(F("microSD expansion not found"));
    return;
  }

  char ver[96];                       // full 3-line banner needs ~72 bytes + NUL
  microSDexp.version(ver, sizeof(ver));
  Serial.print(F("module firmware: "));
  Serial.println(ver);                // "v<version>\nI2C microSD Expansion\n..."

  // Write a file
  if (microSDexp.openWrite("HELLO.TXT")) {
    microSDexp.write((const uint8_t *)"HELLO-WORLD", 11);
    microSDexp.close();               // returns once bytes are on the card
  }

  // Read it back
  if (microSDexp.openRead("HELLO.TXT")) {
    uint8_t buf[32] = {0};
    size_t n = microSDexp.read(buf, sizeof(buf));
    Serial.printf("read %u bytes: %s\r\n", (unsigned)n, (const char *)buf);
    microSDexp.close();
  }
}

void loop() {}
```

The default address is `0x6E` and the default bus speed is 400 kHz. Speeds of
100 kHz, 400 kHz, and 1 MHz are supported.

The clock belongs to the I²C controller, not to a module: `begin(addr, hz)` calls
`Wire.setClock(hz)` for the whole bus, so it changes the timing of every device
on it. With more than one module, configure the bus once and use the
one-argument form:

```cpp
I2CmicroSD::configureBus(400000);   // shared by every device on the bus
moduleA.begin(0x6E);
moduleB.begin(0x6C);
```

`configureBus()` records the rate, so every instance scales its timeouts from
the clock actually in use. Calling `begin(addr, hz)` later reconfigures the bus
for all devices; use it for a single module, or when you deliberately want to
change speed at runtime. `microSDexp.address()` returns the address `begin()`
actually bound, so you can detect a validated fallback from a re-addressed
module.

---

## Using the library

### Writing and reading files

For a single string or buffer, use the one-shot helpers — they open the file,
write it, wait for the bytes to commit, and close it for you:

```cpp
// Create or truncate, write, commit, close
microSDexp.writeText("data.log", "a,b,c\n");

// Append: committed per 64 B chunk, already closed on the module
const char row[] = "1,2,3\n";
microSDexp.appendText("log.csv", row);

// Binary buffers take a length (no strlen needed for text)
uint8_t sample[3] = {0x01, 0x02, 0x03};
microSDexp.appendFile("raw.bin", sample, sizeof(sample));
```

Append durability is per chunk, not per call. Each 64 B chunk is sent as its
own APPEND operation and is on the card before the next one starts, so append
mode needs no `sync()` or `close()`. A call that spans several chunks is **not
transactional**: if the bus, card or power fails part-way, `appendFile()`
returns `false` and the chunks already committed stay in the file. Treat the
result as a committed prefix, not an all-or-nothing write. Keep one record within
one chunk, or add a length/checksum and validate on read (see
`ConfigSaveLoad`).

For large files or incremental writes, keep the file open explicitly:

```cpp
microSDexp.openWrite("data.log");
microSDexp.write((const uint8_t *)"a,b,c\n", 6);
microSDexp.sync();                    // optional: commit without closing
microSDexp.close();                   // call close() when you are done writing

microSDexp.openRead("data.log");
uint8_t buf[64];
size_t got;
while ((got = microSDexp.read(buf, sizeof(buf))) > 0) {
  Serial.write(buf, got);
}
microSDexp.close();
```

`write()` flow-paces automatically: if the module's buffers fill, it waits and
retries instead of dropping bytes. `writePushes()` and `writeNacks()` report
the streamed-write push count and NACK count since the most recent `begin()`;
append-mode writes use APPEND and are not counted. Both counters reset in
`begin()`. `read()` returns `0` at end of file.
`close()` on an append handle is a no-op — the module commits and closes each
append chunk as it arrives.

**C-style file API** (useful when you want a file handle):

```cpp
MicroSDExpFile *f = openFile(&microSDexp, "TEST.TXT", "w");
fileWrite(f, buf, len);
fileClose(f);
```

### Directories and queries

```cpp
microSDexp.mkdir("logs");
microSDexp.remove("old.tmp");
microSDexp.rmdir("empty");

if (microSDexp.exists("data.bin")) {
  uint32_t size = microSDexp.fileSize("data.bin");
  bool dir = microSDexp.isDirectory("data.bin");
}

DirEntry entries[16];
uint8_t n = microSDexp.listDir("/", entries, 16);
for (uint8_t i = 0; i < n; i++) {
  Serial.printf("%c %s (%u bytes)\r\n",
                entries[i].isDir ? 'D' : 'F', entries[i].name,
                (unsigned)entries[i].size);
}
```

`n == maxEntries` means **possibly truncated**, not an exact fit. The listing
may contain more entries than the array holds; the return value is capped at
`outCap`. Raise the cap or page through the directory when the distinction
matters.

### Card and module information

```cpp
CardInfo info;
if (microSDexp.cardInfo(&info)) {
  Serial.printf("mounted=%d fatType=%d sectors=%lu sck=%lu Hz\r\n",
                info.mounted, info.fatType,
                (unsigned long)info.sectorCount, (unsigned long)info.sckHz);
}

char v[96];
microSDexp.version(v, sizeof(v));        // full 3-line banner, NUL-terminated
uint32_t hz = microSDexp.moduleClockHz();// measured CPU clock (CMD 0x1B)
char label[16];
microSDexp.volumeName(label, sizeof(label)); // FAT volume label (CMD 0x1F)
uint8_t mode;
microSDexp.readPinMode(MICROSDEXP_PIN_PA5, &mode); // 0..4, 0xFF = absent
uint16_t t = microSDexp.temperatureK();  // whole kelvin; 0xFFFF on error
uint16_t a = microSDexp.adcPA5();        // 0xFFFF on error/unavailable
```

`cardPresent()` returns `true` while a card is inserted — use it as a guard
before sending data, or to trigger your own logic. The module also rejects card
commands itself while no card is inserted, so a stray write cannot start a
doomed operation.

`cardInfo().sckHz` is the negotiated card SPI clock; it is the best predictor of
throughput (see [Performance tips](#performance-tips)).

`temperatureK()` returns the module die temperature as a 2-byte little-endian
**integer in kelvin**, rounded to whole K (for example `294` ≈ 21 °C). It is not an
ADC count and has no fractional scaling; subtract 273.15 to get °C.
Both `temperatureK()` and `adcPA5()` return `0xFFFF` on any failure —
bus error, short read, or unavailable ADC channel — so check for it.

### Date/time (FAT file timestamps)

```cpp
// The module's software RTC can be written and read.
// It keeps advancing once set; set it at boot for correct FAT timestamps.
if (!microSDexp.setClock(2026, 11, 22, 9, 30, 0)) {
  // bad year (outside 2000..2255) or I2C error: check lastError()
}

uint16_t year = 0;
uint8_t month = 0, day = 0, hour = 0, minute = 0, second = 0;
if (microSDexp.readClock(&year, &month, &day, &hour, &minute, &second)) {
  Serial.printf("clock: %04u-%02u-%02u %02u:%02u:%02u\r\n",
                year, month, day, hour, minute, second);
}
```

`CMD_CLOCK` (`0x0E`) carries six bytes `[year-2000, month, day, hour, minute,
second]`. Writing them applies the date/time on STOP; reading the command byte
alone returns the same six bytes. This is a software RTC value used for the FAT timestamps of newly created
files; it keeps advancing once set. On boot the module starts at
`2026-11-01 00:00:00`. `setClock()` rejects years outside `2000..2255` with
`MICROSDEXP_INVALID`; `readClock()` returns `false` with `MICROSDEXP_INVALID`
on a short frame. Both are full-build only (compiled out in minimal/Tiny
builds). See `examples/SetClock/`.

### Expansion pins

```cpp
#include <I2C_microSD_Expansion.h>
// Logical IDs: 0=PA0, 1=PA1, 2=PA6, 3=PA7, 4=PA4, 5=PA5 (ID 6 absent, ID 7 reserved)
// Commissioned layout: six pins PA5, PA6, PA7, PA0, PA1, PA4.

microSDexp.setPinMode(MICROSDEXP_PIN_PA6, 0);  // mode 0 = digital output
microSDexp.writePin(MICROSDEXP_PIN_PA6, 1);    // level 1 = high
microSDexp.writePin(MICROSDEXP_PIN_PA6, 0);    // level 0 = low

// PWM: select mode 1, then send a duty of 0..255
microSDexp.setPinMode(MICROSDEXP_PIN_PA1, 1);  // 1 = PWM output
microSDexp.pwmWrite(MICROSDEXP_PIN_PA1, 128);  // 50% duty

uint16_t adc = microSDexp.adcPA5();            // PA5's 12-bit ADC input
uint16_t adc4 = microSDexp.adcPin(MICROSDEXP_PIN_PA4);  // PA4 ADC
```

The six-pin layout is the only supported layout. Logical IDs map to pins as
`0`=PA0, `1`=PA1, `2`=PA6, `3`=PA7, `4`=PA4, `5`=PA5; the `PIN_MODE_READ`
wire slots are `0..5` = PA5, PA6, PA7, PA0, PA1, PA4.

| Pin | Valid modes |
|---|---|
| PA5 | all five modes + ADC read (`0x18`) |
| PA6 | digital + analog input; no PWM, no ADC read command |
| PA7 | digital + analog input; no PWM, no ADC read command |
| PA0 | digital only |
| PA1 | digital + PWM |
| PA4 | all five modes + ADC read (`0x34`) |

Modes are `0` digital output, `1` PWM output, `2` digital input, `3` input with
pull-up and `4` analog input. ADC read commands exist only for PA5 and PA4.
The `CAPABILITIES` frame reports `pinNameScheme` (always `1`) and
`pinValidModes[6]`; the library normalizes any other scheme value to `1` and
validates `setPinMode()`, `pwmWrite()` and `adcPin()` against those masks
before sending a command. `pinName()`, `pinModeMask()` and `pinSupportsMode()`
expose the resolved values; a zero-mask block with six pins uses
`1F 1D 1D 0D 0F 1F`, a zero-mask block with any other count reports everything
absent, and a missing or invalid capability frame uses scheme `1` with mask
`1F` on every slot and the module remains the authority. Any non-zero mask
block is authoritative for all six slots.

`PA6_SET_MODE` / `PA7_SET_MODE` are command names for logical IDs 2 and 3
(PA6 and PA7). ID `7` is reserved.

Pin IDs have named aliases; the mode, level and format values below are raw
module protocol values and have no named aliases:

| Call | Value | Meaning |
|---|---|---|
| `setPinMode(pin, 0)` | `0` | Digital output |
| `setPinMode(pin, 1)` | `1` | PWM output where the pin advertises PWM |
| `writePin(pin, 0/1)` | `0`/`1` | Digital output low / high (any nonzero means high) |
| `pwmWrite(pin, duty)` | `0..255` | PWM duty; use after `setPinMode(pin, 1)` |
| `format(0)` | `0` | **Automatic** — FAT16/FAT32 up to 32 GiB, exFAT above 32 GiB |
| `format(1)` | `1` | Force FAT (FAT16/FAT32) |
| `format(2)` | `2` | Force exFAT (card must be at least 512 MiB) |

Modes apply **immediately in RAM** and the module never writes EEPROM on a mode
change. When your configuration is final, persist it once:

```cpp
microSDexp.savePINMode();   // writes modes + I²C address to EEPROM
```

### WS2812B (NeoPixel) strips

```cpp
uint8_t strip[8 * 3] = {0};
strip[0] = 0;    // G
strip[1] = 40;   // R
strip[2] = 0;    // B

microSDexp.setPinMode(MICROSDEXP_PIN_PA5, 0);  // 0 = digital output (required)
microSDexp.bitbangClear();                     // clear any longer earlier frame
microSDexp.showNeoPixels(MICROSDEXP_PIN_PA5, strip, 8);
delay(3);                                      // keep the bus quiet while it latches
```

Pass raw **GRB** bytes, three per pixel. The workspace is 256 bytes, so a frame
is at most 255 bytes = **85 pixels**. Always clear the workspace before a shorter
frame, and do not send any I²C command until the frame has been clocked out
(≈30 µs/pixel plus the latch reset). See `examples/NeoPixelBlit/`.

### Timed pin scripts

```cpp
static const uint8_t blink[] = {
  0x01, 0x04, 200,   // SET_HIGH, DELAY_MS 200
  0x02, 0x04, 200,   // SET_LOW,  DELAY_MS 200
  0x05, 0x00, 5,     // LOOP_GOTO offset 0, 5 passes
};
microSDexp.bitbangSetMode(MICROSDEXP_PIN_PA5);
microSDexp.bitbangBuffer(0, blink, sizeof(blink));
microSDexp.bitbangExecute(MICROSDEXP_BITBANG_PROFILE_SCRIPT);
delay(2100);         // module is playing it: keep the bus quiet
```

Scripts run on the module — see
[docs/protocol.md](docs/protocol.md) and `examples/BitBangScript/` for the token
set (`SET_HIGH`, `SET_LOW`, `DELAY_US`, `DELAY_MS`, `LOOP_GOTO`).

### Housekeeping

```cpp
microSDexp.setClock(2026, 11, 22, 9, 30, 0); // checked, full-year date/time
microSDexp.setClockTime(26, 11, 18, 12, 0, 0);  // legacy 2-digit-year setter
microSDexp.format(0 /* automatic */);               // DESTRUCTIVE: full card format
microSDexp.reboot();                               // reboot the module
```

`format()` rebuilds the filesystem and can take tens of seconds; it uses its
own 300 s unscaled budget, not the 15 s operation timeout (and not the 120 s
ceiling that applies to other waits). Mode `0` is automatic: FAT16/FAT32 on
cards up to 32 GiB and exFAT above 32 GiB. Mode `1` forces FAT and mode `2`
forces exFAT (requires firmware with exFAT support and a card of at least
512 MiB). Any other mode is rejected locally with `MICROSDEXP_INVALID`.

### Error handling

```cpp
if (microSDexp.lastError() != MICROSDEXP_OK) {
  Serial.printf("error %d\r\n", (int)microSDexp.lastError());
}
if (microSDexp.fileOpen()) microSDexp.close();
if (microSDexp.stickyError() != MICROSDEXP_OK) { /* real fault */ }
microSDexp.clearError();   // start a fresh error window
```

`lastError()` is the result of the *most recent* call and may be overwritten by
internal calls (for example, a `listDir()` drain). Use `stickyError()` for the
first failure since `clearError()` when you need an error that internal traffic
cannot hide. `version()` returns the whole three-line identification banner and
its length; it returns `0` with `MICROSDEXP_INVALID` when the caller's buffer is
too small to hold it (use 96 bytes). On AVR, `Wire` caps a single
`requestFrom()` at its 32-byte receive buffer, so no read can return more than
32 bytes in one transfer; firmware v18.12.80's banner is exactly 32 bytes
including its final newline, so it arrives complete, and a longer banner would
need the chunked read that the `Tinyi2cStorage` build already performs.
`firmwareBanner()` does the same read but truncates to fit. The clock is no
longer in the banner — use `moduleClockHz()`
(or its deprecated alias `firmwareClockHz()`).


| Code | Meaning |
|---|---|
| `MICROSDEXP_OK` | No error |
| `MICROSDEXP_NO_MODULE` | Module not responding |
| `MICROSDEXP_NO_FILE` | No file open |
| `MICROSDEXP_OPEN_FAIL` | Open rejected (bad path) |
| `MICROSDEXP_CARD_ERR` | Card / filesystem error |
| `MICROSDEXP_QUEUE_FULL` | Module queue full |
| `MICROSDEXP_INVALID` | Bad argument |
| `MICROSDEXP_OVERFLOW` | Module buffers full |
| `MICROSDEXP_TIMEOUT` | Operation timed out |

---

## Performance tips

Typical sustained rates at a 1 MHz I²C bus and a card negotiating 10 MHz SPI are
around **30 KiB/s write / 30 KiB/s read** with the polled flow path; cards limited
to 1 MHz SPI sit near 18 KiB/s. The negotiated card clock (`cardInfo().sckHz`)
matters more than the card's capacity or FAT type.

- Use 1 MHz if your wiring supports it; 400 kHz is a safe default.
- For faster reads on ESP32, enlarge Wire's buffer and use the 256-byte drain:

  ```cpp
  Wire.setBufferSize(256);      // before Wire.begin()
  Wire.begin();
  microSDexp.begin(0x6E, 1000000);
  microSDexp.setReadChunkBytes(256);
  ```

  The default 128-byte chunk is safe on every board; 256 halves the number of
  STATUS polls during a bulk read.
- Small transfers are latency-bound; write in larger blocks when you can.
- The first file written after a module reset is slower while the card re-trains.

---

## Build flavors

| Flavor | How | What you get |
|---|---|---|
| Full (default) | — | Complete API; 64 B write chunks, 259-char paths |
| Minimal | `-DI2CSDMODULE_MINIMAL` | Core I/O + exists/fileSize/isDirectory; 16 B chunks, 31-char paths — fits an Uno/Nano (ATmega328P) |
| Tiny | `-DTinyi2cStorage` | ATtiny85/84 via TinyWireM, or any `Wire` board with `-DI2CMICROSD_TINY_TRANSPORT_WIRE=1`; own reduced file core, 8.3 filenames, 16 B chunks |

In the full and minimal flavors the pin and bit-bang API is compiled in; only
the bytes per workspace write change with the host's I²C buffer
(`I2CMICROSD_BITBANG_MAX`: 12 B TinyWireM / 26 B AVR Wire / 120 B elsewhere).
The Tiny flavor is the file core alone, and takes expansion-pin control as an
opt-in switch (below).

### Tiny build switches

The Tiny flavor is a separate implementation
(`src/I2C_microSD_Expansion_Tiny.cpp`) rather than the full core with pieces
switched off. It keeps `begin()`, `openWrite()`, `openRead()`, `openAppend()`,
`write()`, `read()`, `sync()`, `close()`, `exists()`, `fileSize()`, `remove()`,
the one-shot helpers, `lastError()`/`stickyError()`/`clearError()`,
`fileOpen()`/`activeFile()` and the C-style file API. Capability discovery,
directory listing, `diagnostics()`, the clock, `version()`, `format()`,
`reboot()`, the ADC/temperature queries, bit-bang and the non-blocking API are
not part of it.

Three settings change what it compiles or which transport object it uses. All
go in the same build property as the flavor flag, e.g.
`-DTinyi2cStorage -DI2CMICROSD_TINY_PINS=1`:

| Switch | Default | Effect |
|---|---|---|
| `I2CMICROSD_TINY_APPEND` | 1 | set `0` to drop `openAppend()`, `appendFile()`, `appendText()` and the 25-byte saved append path |
| `I2CMICROSD_TINY_PINS` | 0 | set `1` to **add** `setPinMode()`, `writePin()`, `pwmWrite()`, `savePINMode()` |
| `I2CMICROSD_TINY_TRANSPORT_WIRE` | 0 | set `1` to run the tiny core on `Wire` instead of `TinyWireM` (Nano/Uno, ESP8266, ESP32, anything without a USI) |

`I2CMICROSD_TINY_TRANSPORT_WIRE` changes the transport, not the feature set: the
same reduced file core, 8.3 names and 16-byte chunks run on `Wire`, which is what
a board with no USI has. The header picks the include and the implementation
picks the object, so nothing in the sketch changes. Built that way for an Uno,
`Tiny85_16B` measures 7204 bytes of flash and 342 bytes of SRAM; the full and
minimal builds remain the usual choice there, because the tiny core is for when
flash and SRAM matter more than the rest of the API.

The same build is verified on an ESP8266 ESP-01s (1 MB): 243,780 bytes of flash,
and the 64-byte write, read-back and remove sequence passes with SDA on GPIO0
and SCL on GPIO2. Where the core lets you choose the pins, start the bus from the
sketch before `begin()` — `Wire.begin(0, 2)` on an ESP-01s, whose only spare pins
those are. The core keeps the pins it was given, so the library's own `begin()`
re-opens the same two lines.

A call to a dropped function is a compile error, never a silent stub. All three
switches exist only in the Tiny flavor: a full or minimal build always has the
whole API and ignores a value set on the command line.

Measured on an ATtiny85 at 8 MHz internal: `-DI2CMICROSD_TINY_APPEND=0` takes
the `Tiny85_16B` example from 4818 to 4588 bytes of flash and from 148 to
123 bytes of SRAM; the pin group costs 284 bytes in a sketch that sets a mode,
drives a pin, writes a PWM duty and saves the configuration (1262 → 1546 bytes),
and nothing when it is left off. `examples/Tiny85_16B` ships with the defaults.

#### Defining the flavor for the whole build

The flavor must be defined for every file in the build (`-DTinyi2cStorage`), not
only in the sketch. Arduino compiles the `.ino` and each library `.cpp` as
separate translation units, and a `#define` at the top of the sketch reaches the
sketch's own file only. The result is not one flavor but two: the sketch sees
the reduced tiny class, while `I2C_microSD_Expansion.cpp` is compiled without
the define, so it still builds the full protocol core and takes `<Wire.h>` from
the header's `#else`; `I2C_microSD_Expansion_Tiny.cpp` compiles to an object
with no code in it.

The link then succeeds, because the tiny class is a subset of the full one:
every call a tiny sketch can make is already defined by the full core. Nothing
fails, nothing warns, and the build is the `Wire` one. That is what "silently
links the `Wire` implementation" means — not that the library reaches for
`Wire` by itself. The flag picks the transport, and the library follows it:

- with `-DTinyi2cStorage` and no override, every translation unit includes
  `<TinyWireM.h>` and
  compiles `src/I2C_microSD_Expansion_Tiny.cpp`;
- without it, every translation unit includes `<Wire.h>` and the full core is
  the only implementation built.
- with `-DTinyi2cStorage -DI2CMICROSD_TINY_TRANSPORT_WIRE=1`, every translation
  unit includes `<Wire.h>` and still compiles the tiny core.

No sketch needs its own `#include <Wire.h>` for either case: the library header
names the transport it was compiled against, which is also what makes the
builder compile that driver. On AVR, `Wire` is part of the core, so nothing
extra is installed either way; what changes is which implementation of the
library ends up in the image.

A mismatched pairing stops the build at the include: with
`-DTinyi2cStorage` on a board that has no USI (Nano, ESP8266, ESP32) and no
override, the header raises an `#error` that names `I2CMICROSD_TINY_TRANSPORT_WIRE`,
instead of a missing `TinyWireM.h` that reads like a library bug. It is an
error, never a silent fallback to the other transport. On a USI part without
TinyWireM installed, the compiler reports the missing header itself.

Measured on an ATtiny85 at 8 MHz internal with `examples/Tiny85_16B`:

| `Tinyi2cStorage` defined | Flash | SRAM | Driver in the image |
|---|---|---|---|
| for the whole build (`--build-property`) | 4818 B (58%) | 148 B | TinyWireM (`USI_TWI`) |
| in the sketch only | 7650 B (93%) | 172 B | `Wire` (`TwoWire`) |

The sketch-only image also contains `I2CmicroSD::readCapabilitiesRaw()` and the
rest of the full core and calls `TwoWire`; the whole-build image contains
neither a `TwoWire` symbol nor the decoder. On an 8 KB part that is 91% of the
flash instead of 57%, for a sketch that never asks for the extra API.

Put the define where it reaches the library, and give it to every file the same
way:

```sh
arduino-cli compile -b ATTinyCore:avr:attinyx5:chip=85,clock=8internal \
  --build-property "compiler.cpp.extra_flags=-DTinyi2cStorage" \
  --library <path-to-this-port> examples/Tiny85_16B
```

A `build_opt.h` in the sketch folder is not a substitute: it is applied to the
sketch's translation unit and produces the same 7650-byte `Wire` build. The
define has to reach `I2C_microSD_Expansion.cpp` and
`I2C_microSD_Expansion_Tiny.cpp` as well as the `.ino`.

---

## Examples

| Example | Shows |
|---|---|
| `QuickStart` | Write a file and read it back — start here |
| `OneShotFiles` | `writeText` / `appendText` / `appendFile` — no manual close |
| `BasicReadWrite` | 64 KB round trip with CRC32 verification |
| `FileSizeCheck` | Query size and read exactly that many bytes |
| `FilePosition` | `openReadWrite` / `seek` / `tell` / `position` / `fileSize64` and the storage-mode check |
| `LongFileName` | Long filenames and nested directories |
| `AbruptRecovery` | Recover after an interrupted write, plus a directory/FAT metadata check and power-cut matrix |
| `NeoPixelBlit` | WS2812B strip via the bit-bang engine |
| `BitBangScript` | Token scripts for timed pin edges |
| `WebSDModule` | ESP32 Wi-Fi file explorer (synchronous) |
| `WebSDModuleAsync` | ESP32 Wi-Fi file explorer (asynchronous) |
| `WebSDModuleEsp8266` | ESP8266 slim web file browser |
| `NanoMinimal` | Minimal build on Arduino Nano/Uno |
| `Tiny85_16B` | ATtiny85 with Tinyi2cStorage |
| `Diagnostics` | One-page health report on Serial |
| `AsyncWrite` | Non-blocking submit/poll write |
| `SensorRingLogger` | 500 Hz sampling with an SRAM ring buffer |
| `ConfigSaveLoad` | Checked queries and staged settings updates |
| `DualModuleMirror` | Two modules, one bus, `stickyError()` failover |
| `ThresholdBitbangAlert` | CSV logging + module-side strobe alert |
| `CheckedQueries` | Checked `exists` / `fileSize` / `isDirectory` overloads |
| `PwmFade` | PWM dimming on an expansion pin |
| `TwoInstances` | Two modules on one bus with independent state |
| `SetClock` | Set/read the software clock so new files get the right FAT timestamp |

Open any example from **File → Examples → I2C_microSD_Expansion** in the IDE.

---

## Troubleshooting

| Symptom | Likely cause | Fix |
|---|---|---|
| `begin()` returns false | Wrong address, no common GND, or mixed power | Scan for `0x6E`; common GND; power from 3.3 V **or** 5 V |
| Small file OK, large file truncates | Brown-out under SD write load | One power source only; short, decoupled wiring |
| `TIMEOUT` | Bus too slow for the operation | Try 100/400 kHz; timeouts scale with the clock |
| Short reads / NACKs on a Raspberry Pi (Pi 4 or earlier) | Broadcom BSC silicon bug with clock stretching | Add `dtoverlay=i2c-gpio` to `/boot/config.txt`, or use a Pi 5 |
| `OVERFLOW` | Writing faster than the module commits | Slow down; the library flow-paces automatically |
| Card not mounted | Unformatted or unknown filesystem | Call `format()` once — mode `0` auto, `1` force FAT or `2` force exFAT; no PC needed |
| `MICROSDEXP_NO_CARD` | No card inserted | Insert a card; `cardPresent()` reports the state |
| Strip stays dark | Pin not an output, or wrong data pin | `setPinMode(pin, 0)` first; check the strip DIN |
| Last pixels show an old colour | I²C reached the module mid-frame | Wait a frame time after `showNeoPixels()` |
| Stuck in `ERROR` / `BUSY_SD` after a host bug | Malformed or out-of-order traffic latched the module state — it did not crash | **Last resort:** `reboot()` (a `0x2F` write; the module self-resets). Retrying alone will not clear it |

More detail in the [wiki](wiki/Home.md), especially
[Status and Polling](wiki/Status-and-Polling.md) and
[Direct I²C Guide](wiki/Direct-I2C-Guide.md). For the Broadcom host bug and its
workaround, see
[Clock stretching and Raspberry Pi hosts](wiki/Protocol-Reference.md#clock-stretching-and-raspberry-pi-hosts).

---

## Multiple modules / instance independence

Each `I2CmicroSD` object owns its active file handle and I/O buffer, so
you can drive more than one module on the same bus without cross-talk. The
instances still share the physical controller, so configure its clock once:

```cpp
I2CmicroSD moduleA, moduleB;
Wire.begin();
I2CmicroSD::configureBus(400000);   // shared by every module on this bus
moduleA.begin(0x6E);
moduleB.begin(0x6C);

MicroSDExpFile *fa = openFile(&moduleA, "A.TXT", "w");
MicroSDExpFile *fb = openFile(&moduleB, "B.TXT", "w");
// fa and fb are distinct; each stays bound to its own module.
```

This independence is about state, not concurrency: the library has no locks, so
keep both instances on one call site/task (see the intro note above).

`activeFile()` returns the handle owned by an instance. The handle is opaque:
its layout lives in `src/detail/MicroSDExpFile.h`, the instance owns it, and
`isOpen()`, `lastError()` and `length()` are the only supported reads.
`length()` reports the bytes the handle moved — accepted writes plus received
reads — as a 32-bit count. There is one handle per instance: a second
`openFile()` on the same instance closes the first file at the module and
rebinds that handle, so treat a pointer taken before the call as invalid. A
failed `openFile()` marks the handle closed.

For memory-constrained single-instance AVR builds, define
`I2CMICROSD_GLOBAL_STATE=1` before including the library (or pass
`-DI2CMICROSD_GLOBAL_STATE=1`). That restores the legacy single shared handle
and I/O buffer. Only use it when your sketch has exactly one
`I2CmicroSD` instance.

## Blocking behavior (important)

Most high-level methods are **synchronous**: they poll the module's STATUS
frame in a `delay()` loop until the operation completes or a timeout expires.
They do not sleep the whole time (the I²C bus stays responsive at the protocol
level), but your sketch/application **is blocked** for the duration. Plan for
this with timeouts, real-time loops, cooperative schedulers and ESP32 tasks.

Timeouts scale up on slow buses (`base × 100000 / I2C_Hz`, floor `base`, 2× below
50 kHz) and are **capped at 120 s** by the host. `format()` is the exception: it
uses an unscaled 300 s budget. The scaling uses the shared bus clock set by
`configureBus()` / `begin(addr, hz)`, so multiple instances cannot disagree
about it. The diagnostics report prints that shared rate.

| Method | Typical wait | Worst case |
|---|---|---|
| `begin()` | ~1.5 s | 10 mount attempts × 150 ms + STATUS probes |
| `readStatus()` | one I²C transaction | no loop |
| `waitForOpComplete()` | 15 s | 120 s cap |
| `waitForCommitted()` | 30 s | 120 s cap |
| `openWrite()` / `openRead()` | one op wait | up to 6 × (close-flush barrier + op wait + 200 ms) — potentially minutes |
| `openAppend()` | none | local state only |
| `write()` | ~0.8 s per 64 B block (flow poll) | 400 attempts × 2 ms per block; append adds one op wait per chunk |
| `read()` | until bytes arrive | 30 s, up to 120 s cap |
| `sync()` | until bytes commit | 30 s, up to 120 s cap |
| `close()` | sync + one op wait | ~45 s typical, up to two capped waits |
| `writeText()` / `writeFile()` | open + write + commit + close | same as `write()` + `close()` |
| `appendText()` / `appendFile()` | one append per 64 B chunk | same as `write()` in append mode |
| `format()` | destructive, long | 300 s (unscaled; not subject to the 120 s cap) |
| `mkdir/rmdir/remove/exists/isDirectory/fileSize/version/firmwareBanner/moduleClockHz/readPinMode/readAllPinModes/volumeName/cardInfo/listDir` | one op wait | 15 s, up to 120 s cap |
| `setClock()` / `readClock()` | one I²C transaction | no wait loops (short frame → `INVALID`) |
| `bitbang*()` / `showNeoPixels()` / `savePINMode()` | one I²C transaction | module-side execution is not awaited |
| `diagnostics()` | a few STATUS reads | no wait loops |

If your host resets on long calls, reset it around `format()` and the open/write/sync/close
group. If you cannot afford to block, use the Arduino non-blocking API below.

## Non-blocking API (Arduino)

For applications that cannot block — timeout-driven loops, RTOS tasks, sensor
sampling — the library offers submit/poll primitives. They never sleep: each
`begin*()` submits one command, and while the operation is pending each
`pollOp()` call performs a single STATUS read. A finished token is latched, so
later polls return its result without touching the bus. Only one async
operation may be pending at a time. While an async operation is pending,
synchronous queries and `listDir()` are refused locally with
`MICROSDEXP_INVALID` and send no bus traffic.

```cpp
I2CmicroSD microSDexp;
MicroSDExpOp op;

void setup() {
  Serial.begin(115200);
  Wire.begin();
  microSDexp.begin(0x6E, 400000);
  microSDexp.beginOpenWrite("ASYNC.TXT", op);
}

void loop() {
  static bool opened = false;
  if (!opened) {
    MicroSDExpOpStatus r = microSDexp.pollOp(op);
    if (r == MICROSDEXP_ASYNC_BUSY) return;   // try again next pass
    if (r != MICROSDEXP_ASYNC_OK) { /* handle error: lastError() */ }
    opened = true;
  }
  // Move only what the module can accept right now (0 = try again later).
  size_t n = microSDexp.writeNow(data, len);
  ...
}
```

`pollOp()` returns a `MicroSDExpOpStatus`, not an `int`: `Busy`, `IoError`,
`Ok` or `Failed`. The token and the poll result keep their categories apart, so
a module error code cannot be mistaken for "busy". After `Failed`, read
`lastError()` for the code. The older `MICROSDEXP_ASYNC_*` names still work and
alias the same values.

`MicroSDExpOp` is a token the library fills: declare it once, pass it by
reference, and read `op.kind()` if you want to know which operation it names.
A finished token is latched: polling it again returns the same `Ok` or `Failed`
result and reads no further STATUS frame, so a later operation's frame cannot
answer an earlier token. A failed STATUS read leaves the operation pending.

`writeNow()` / `readNow()` return the bytes actually moved in this call — zero
means "would block", not failure. Use `committedBytes()` to know when pushed
bytes are on the card, then `beginClose(op)` and `pollOp(op)` to finish.

Available calls: `beginOpenWrite`, `beginOpenRead`, `beginClose`, `beginFormat`,
`beginQuery`, `pollOp`, `writeNow`, `readNow`, `committedBytes`.

The API is **included by default on full builds** and **excluded by default on
`I2CSDMODULE_MINIMAL`** to save flash; override explicitly with
`-DI2CMICROSD_NO_ASYNC=0` or `=1`. The `Tinyi2cStorage` flavor does not have it.
See `examples/AsyncWrite`.

## Checked queries (return semantics)

`exists()` and `fileSize()` must return a value even when the I²C command
fails, so `false` / `0` can mean either "no such file" or "communication
error". Use the checked overloads when that distinction matters — they return
`true` only when the command succeeded and write the answer through `out`:

```cpp
bool present = false;
if (microSDexp.exists("A.TXT", &present)) {
  // present is meaningful
} else {
  // I2C/card/path error: inspect lastError()
}

uint32_t size = 0;
if (microSDexp.fileSize("A.TXT", &size)) { /* size is valid */ }

bool dir = false;
if (microSDexp.isDirectory("DIR", &dir)) { /* dir is valid */ }
```

This matches `cardInfo(CardInfo *out)`, which already uses the same shape.
`lastCallOk()` is a shorthand for `lastError() == MICROSDEXP_OK`. The original
one-argument forms are unchanged and remain the convenient choice when a
failed query can simply be treated as "no".

## Diagnostics

`diagnostics()` prints a one-page health report to any `Print` stream — handy
for customer troubleshooting:

```cpp
#include <Wire.h>
#include <I2C_microSD_Expansion.h>
I2CmicroSD microSDexp;

void setup() {
  Serial.begin(115200);
  Wire.begin();
  microSDexp.begin(0x6E, 400000);
  microSDexp.diagnostics(Serial);
}
void loop() {}
```

```text
I2C microSD Expansion
---------------------
Module detected:   yes
Current Date/Time: 2026-11-22 09:30:00
Protocol version:  2
Firmware version:  v<version>
I2C microSD Expansion
Copyright (C) 2026 syntax1269@gmail.com
SD card detected:  yes
Filesystem:        FAT32
Volume Name:       <label or (none)>
Capacity:          3810.0 MiB / 3.72 GiB
Free space:        3801.9 MiB / 3.71 GiB
I2C address:       0x6E
I2C speed:         400 kHz (shared bus)
Module Clock:      20000000 Hz
PIN PA5:           DIGITAL_OUTPUT
PIN PA6:           DIGITAL_OUTPUT
PIN PA7:           DIGITAL_OUTPUT
PIN PA0:           absent
PIN PA1:           absent
PIN PA4:           absent
Communication:     OK
```

The three banner lines are printed verbatim, one per row, with no extra prefix.
`Current Date/Time` is the module's software RTC (see above) printed as
`YYYY-MM-DD HH:MM:SS`, or `n/a` when the read fails; `0xFF` pin modes print as
`absent`. A six-pin board prints `PA5`, `PA6`, `PA7`, `PA0`, `PA1` and `PA4`. In `I2CSDMODULE_MINIMAL` builds the new fields print
`n/a (build flavor)`; the `Tinyi2cStorage` flavor does not compile
`diagnostics()` at all. It is safe to call when `begin()` failed; unreadable
fields show as `n/a`.

## Raw block mode

This port has no raw-sector API. When the cached capability frame reports raw block mode (`storage_mode == 1`), file, directory, query, format and positioning calls are refused locally with `MICROSDEXP_WRONG_MODE` (`11`) before bus traffic. See the [raw block mode guide](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/raw-block-mode.md) for the mode contract and warnings.

## Documentation

Full API documentation is published at https://i2c-microsd-expansion-arduino.readthedocs.io/ and can be built locally with [Sphinx](https://www.sphinx-doc.org/) from `docs/`. The documented contract, build-only CI coverage and pending bench checks for `close()`, `sync()`, append chunking, two-instance state, shared-bus clock ownership and non-reentrancy are listed in [docs/verification.md](docs/verification.md).

Host-side file API tests (27 cases, including all 22 shared conformance
scenarios) and Tiny sync/query tests compile off-target with a C++17 compiler
and scripted `Arduino.h`/`Wire.h` stubs; see
[tests/host/README.md](tests/host/README.md) for the two commands and expected
output.

---

## Ownership

This port is owned and maintained solely by [syntax1269](https://github.com/syntax1269).

## License

MIT. See [LICENSE](LICENSE). Not affiliated with the SD Association.


## Ownership and concurrency

Multiple modules at different addresses on one bus are supported with separate `I2CmicroSD` instances. One active host controller owns each module/address; one active file session and one async operation are allowed per module. The library supplies no shared-bus lock across instances: serialize bus access across tasks/threads, never call from an ISR, and do not make concurrent or reentrant calls on the same instance. See the [central contract](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/concurrency-and-ownership.md) for the per-port matrix.
