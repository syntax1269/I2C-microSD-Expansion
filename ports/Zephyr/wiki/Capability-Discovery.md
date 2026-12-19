# Capability discovery

`microsdexp_capabilities(&sd, &caps)` reads the module's capability frame;
`microsdexp_supports(bit)` tests a feature bit. The frame is cached at
initialisation, and a module that does not implement it is not an error: the
driver reports `MICROSDEXP_UNSUPPORTED` and the rest of the API keeps working.

## `struct microsdexp_caps`

| Field | Meaning |
|---|---|
| `rev`, `fw_major`, `fw_minor`, `fw_patch` | Protocol revision and module firmware identification |
| `features_a`, `features_b` | Command and algorithm/mode bitmaps |
| `max_path` | Maximum path length the module accepts |
| `rx_block_bytes`, `tx_block_bytes` | Write and read block sizes |
| `expansion_pin_count` | Number of usable expansion pins |
| `card_detect_present` | Whether a card-detect input exists |
| `max_open_files` | Module-side open-file limit |
| `current_storage_mode` | 0 = file mode, 1 = raw block mode |
| `max_file_name` | Per-component file-name limit |
| `pin_name_scheme` | 0 = slots named PA5, PB2, PB3, PA0, PA1, PA4; 1 = slots named PA5, PA6, PA7, PA0, PA1, PA4 |
| `pin_valid_modes[6]` | Valid-mode bitmask per wire slot (PA5, ID 2, ID 3, PA0, PA1, PA4); bits 0..4 = modes 0..4, 0 = absent |

`current_storage_mode` is capability byte 21. While raw block mode is active
the module file API is disabled (`WRONG_MODE`) and the host owns the card; only
one side owns the filesystem at a time. Raw mode persists in EEPROM; switch
back to file mode only after unmounting and syncing any host filesystem, or
when none was mounted.

Use the reported limits to size your buffers rather than hard-coding numbers
from this page; they can grow between module revisions.

## Pin names and valid modes

`pin_name_scheme` (byte 23) labels the six `PIN_MODE_READ` wire slots. Scheme
`0` names ID 2 and ID 3 `PB2` and `PB3`; scheme `1` names them `PA6` and `PA7`.
`pin_valid_modes[0..5]` (bytes 24–29) are bitmasks: bit 0 digital output, bit 1
PWM output, bit 2 digital input, bit 3 input pull-up, bit 4 analog input. Bits
5–7 are reserved, and `0x00` means the pin is absent.

If all six masks are zero (pre-extension firmware), the driver falls back by
`expansion_pin_count`: 6 pins uses scheme `1` with masks `1F 1D 1D 0D 0F 1F`;
3 pins uses scheme `0` with masks `1F 0F 0F 00 00 00`; any other count uses
scheme `0` and all masks `00` (every slot absent). Without a valid capability
frame, scheme `0` and mask `1F` for every slot allow modes 0..4 locally, and
the module remains the authority.

Helpers:

- `microsdexp_pin_name(&sd, pin)` — static board name (`"PA5"`, `"PA6"`, `"PB2"`, …)
  or `""` for an unknown ID;
- `microsdexp_pin_valid_modes(&sd, pin)` — the pin's mask, or `0` for an
  unknown ID; without a valid capability frame, every known ID returns mask
  `1F`;
- `microsdexp_pin_mode_supported(&sd, pin, mode)` — true when the mode is
  advertised.

`microsdexp_set_pin_mode()`, `microsdexp_pwm_write()` and
`microsdexp_adc_pin()` reject a pin or mode the capability data does not allow
with `MICROSDEXP_INVALID`, before sending a command:

| Layout | Pins and valid modes |
|---|---|
| Three-pin | PA5 all five modes + ADC read; PB2 digital + PWM; PB3 digital + PWM (threshold-only); other slots absent |
| Six-pin | PA5 all five modes + ADC read; PA6/PA7 digital + analog input, no PWM and no ADC read command; PA0 digital only; PA1 digital + PWM; PA4 all five modes + ADC read |

`max_open_files` is informational: this driver keeps one active file per
instance by design.

## Feature bits

Command bits: `MICROSDEXP_CAP_RENAME`, `MICROSDEXP_CAP_ATOMIC_REPLACE`,
`MICROSDEXP_CAP_SEEK`, `MICROSDEXP_CAP_TELL`, `MICROSDEXP_CAP_CRC16`, and -
for bitmap A bits 16 and above - `MICROSDEXP_CAPA_CARD_PRESENT`,
`MICROSDEXP_CAPA_FILE_CRC32_BEGIN`, `MICROSDEXP_CAPA_FILE_CRC32_RESULT`,
`MICROSDEXP_CAPA_COPY_PROGRESS`.

Algorithm and mode bits (wire bit numbers): `MICROSDEXP_CAPB_PKT_CRC16`
(B0), `MICROSDEXP_CAPB_FILE_CRC32` (B1), `MICROSDEXP_CAPB_BLOCK_MODE_PERSIST`
(B4), `MICROSDEXP_CAPB_BLOCK_ERASE_IOCTL` (B5, not advertised),
`MICROSDEXP_CAPB_UTF8_NAMES` (B6, reserved), `MICROSDEXP_CAPB_TWO_OPEN_FILES`
(B7), `MICROSDEXP_CAPB_EXFAT` (B8), `MICROSDEXP_CAPB_NEO_LOOP` (B10).

`CAPABILITIES` bitmap B bit 8 (`MICROSDEXP_CAPB_EXFAT`) also gates `FORMAT`
mode `2` (force exFAT). `FORMAT` mode `0` is automatic, mode `1` forces FAT
and mode `2` forces exFAT; the driver rejects any other mode before bus
traffic.

Bitmap B bit N is `1 << N` in `features_b`. The `MICROSDEXP_CAPB_*` macros
carry the legacy `1 << (16 + N)` shift for `microsdexp_supports()`, whose
argument maps masks below `1 << 16` to bitmap A and masks at or above it to
bitmap B shifted down by 16. Bitmap A's bits 24-27 are numerically bitmap B's
8-11, so a plain mask cannot express them: use `microsdexp_supports_a()` with
the `MICROSDEXP_CAPA_*` names for those, and `microsdexp_supports_b()` with a
wire mask below `1 << 16` for bitmap B (for example `1UL << 8` for exFAT).
