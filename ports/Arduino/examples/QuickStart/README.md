# QuickStart

The smallest useful sketch: write a file to the card, then read it back.

## What you need

* an I2C microSD Expansion module with a formatted microSD card (FAT16, FAT32 or exFAT),
* an Arduino-compatible board with an I2C (Wire) bus,
* four wires: SDA, SCL, GND and power (3.3 V **or** 5 V, one only).

## Run it

Open `QuickStart.ino` from **File > Examples > I2C_microSD_Expansion > QuickStart**
and open the Serial Monitor at 115200 baud.

## What you should see

```
module found
wrote 33 bytes
read back: Hello from I2C microSD Expansion!
```

* `module found` means `begin()` received a STATUS answer from the module.
* `wrote 33 bytes` is the length reported by `fileWrite()`, not an assumption.
* The file is closed once and then reopened for reading, exactly as the card
  would be used by a real program.
* `read back` is the same text you wrote, read from the card in a fresh handle.

If the first line does not appear, check power (one source only), common GND,
and that SDA/SCL are not swapped before changing anything in the sketch.

## Where to go next

* `OneShotFiles` — store a log line with a single call, no manual `close()`.
* `BasicReadWrite` — stream a large file and verify it with a CRC32.
* `Diagnostics` — print a one-page health report for the module and card.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
