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

Use the reported limits to size your buffers rather than hard-coding numbers
from this page; they can grow between module revisions.

`max_open_files` is informational: this driver keeps one active file per
instance by design.

## Feature bits

Command bits: `MICROSDEXP_CAP_RENAME`, `MICROSDEXP_CAP_ATOMIC_REPLACE`,
`MICROSDEXP_CAP_SEEK`, `MICROSDEXP_CAP_TELL`, `MICROSDEXP_CAP_CRC16`,
`MICROSDEXP_CAP_CRC32`, `MICROSDEXP_CAP_COPY_PROGRESS`.

Algorithm and mode bits: `MICROSDEXP_CAPB_PKT_CRC16`,
`MICROSDEXP_CAPB_FILE_CRC32`, `MICROSDEXP_CAPB_TWO_OPEN_FILES`,
`MICROSDEXP_CAPB_EXFAT`.

The two bitmaps are offset from each other; `microsdexp_supports()` routes a bit
to the correct bitmap, so always test through it rather than shifting bits
yourself.
