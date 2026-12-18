# SetClock

Sets the module's software RTC date/time at startup with `setClock()`, verifies it
with `readClock()`, then writes a file so its FAT timestamp uses that date/time.
Both write and read are available in the current firmware. Full build only: `setClock()` / `readClock()` are compiled out in
`I2CSDMODULE_MINIMAL` and `Tinyi2cStorage` builds.

```cpp
microSDexp.setClock(2026, 11, 22, 9, 30, 0);
uint16_t year;
uint8_t month, day, hour, minute, second;
if (microSDexp.readClock(&year, &month, &day, &hour, &minute, &second)) {
  // year == 2026, month == 11, ... (the wire byte is year-2000)
}
```

The clock is a software RTC used for FAT file timestamps; it keeps advancing
once set. The module uses it when creating files,
so set it once at boot from a real time source if you need correct timestamps.
On boot the module defaults to `2026-11-01 00:00:00`.

Typical Serial output:

```text
SetClock: date/time written
SetClock: readClock() -> 2026-11-22 09:30:00
SetClock: wrote CLOCK.TXT
I2C microSD Expansion
---------------------
Module detected:   yes
Current Date/Time: 2026-11-22 09:30:00
Protocol version:  2
...
```

`diagnostics()` prints the same date/time as a `Current Date/Time` row
immediately after `Module detected:`.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
