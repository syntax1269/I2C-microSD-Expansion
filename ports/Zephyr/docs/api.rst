C API guide
===========

Every function takes a caller-owned ``struct microsdexp_dev *`` as its first
argument. All mutable state — bus spec, mutex, scratch buffer, open-file
handle, caches and error slots — lives in that struct. There is no heap
allocation and no global mutable state.

Conventions
-----------

* **Return values:** ``bool`` for operations that succeed or fail, ``size_t``
  for byte counts, ``int`` for setup (negative errno) and async polling.
* **Errors:** ``microsdexp_last_error()`` reports the most recent call;
  ``microsdexp_sticky_error()`` keeps the first failure since
  ``microsdexp_clear_error()``. ``microsdexp_last_call_ok()`` is shorthand for
  checking the last result.
* **File handle:** exactly one active file per device. The pointer returned by
  ``microsdexp_open_file()`` points inside the context and must not be freed.
* **Durability:** an I²C ACK is not a commit. ``microsdexp_sync()`` waits for
  the committed byte counter without closing; ``microsdexp_close()`` syncs
  before issuing the close command. With a writable streaming handle and zero
  bytes written in the session, ``microsdexp_sync()`` returns ``true`` without
  polling and keeps a latched error. While an async operation is pending,
  ``microsdexp_sync()`` refuses locally with ``MICROSDEXP_INVALID``. Append mode
  commits each chunk independently; a call that spans several chunks is not
  transactional and can leave a committed prefix.
* **Metadata queries:** in revision 2, ``microsdexp_exists()``,
  ``microsdexp_is_directory()``, ``microsdexp_file_size()`` and
  ``microsdexp_file_size64()`` refuse locally with ``MICROSDEXP_INVALID`` and no
  bus traffic while a writable streaming handle is open so they cannot replace
  the commit counter in ``STATUS.result``. Read-only and append handles may
  query; queries leave the file cursor and read stream intact.
* **Thread safety:** with ``CONFIG_MICROSDEXP_THREAD_SAFE=y`` each public
  function locks the instance mutex for the whole call. Disable it only for
  single-threaded applications.

Setup and configuration
-----------------------

``microsdexp_init_from_dt(dev, node)``
   Initialise from a devicetree node. The macro takes the bus device, the
   ``reg`` address and the bus clock frequency, so the application never
   hard-codes pins or an address.

``microsdexp_init(dev, bus)`` / ``microsdexp_init_with_speed(dev, bus, scl_hz)``
   Initialise from an ``i2c_dt_spec`` when you already have one, optionally
   setting the clock used for timeout scaling. ``scl_hz`` does not change the
   bus: the controller's speed comes from devicetree (``clock-frequency``) or
   your own ``i2c_configure()``. Keep the two equal, especially with several
   modules on one bus.

``microsdexp_init_bus(dev, bus_device, addr, scl_hz)``
   Initialise from a bus device, address and timeout-scaling clock. As above,
   the bus speed itself belongs to the controller.

Initialisation verifies that the bus device is ready, reads a STATUS frame and
queries capabilities. A module that does not answer makes initialisation fail
with ``-ENODEV``; a module without a capability frame still initialises.

``microsdexp_is_ready(dev)``
   True once initialisation succeeded and the module answered.

``microsdexp_address(dev)``
   The address bound by initialisation.

``microsdexp_set_poll_interval(dev, ms)`` / ``microsdexp_set_read_chunk(dev, n)``
   Adjust the STATUS poll interval and the bytes requested per read drain.
   Reads are clamped to what the module has staged.

``microsdexp_read_chunk(dev)``
   The configured read chunk size.

``microsdexp_recover_bus(dev)``
   Best-effort recovery for a stuck bus. Send nine general-call writes to
   address ``0x00``; cores that reject that address simply report an error.
   Not called by initialisation — use it only when you know the bus is stuck.

Status and discovery
--------------------

``microsdexp_status(dev, out)``
   Read the STATUS frame: ``rev``, ``state``, ``op_done``, ``error``,
   ``rx_free``, ``tx_avail`` and ``result``.

``microsdexp_capabilities(dev, out)``
   Read and cache the capability frame: protocol revision, firmware version
   fields, feature bitmaps, path and block sizes, pin count, card-detect
   presence, open-file limit, file-name limit, pin-name scheme and the six
   per-pin valid-mode masks. Reports ``MICROSDEXP_UNSUPPORTED`` on modules that
   do not implement it. A pre-extension frame with zero masks falls back by pin
   count; see ``wiki/Capability-Discovery.md``.

``microsdexp_supports(dev, feature_bit)``
   Legacy mask helper: below ``1 << 16`` it tests bitmap A at those bit
   numbers, at or above ``1 << 16`` it tests bitmap B at bit
   ``feature_bit >> 16``. The ``MICROSDEXP_CAPB_*`` macros carry that
   ``1 << (16 + N)`` shift and are valid here only. It cannot address bitmap
   A bits 16..31.

``microsdexp_supports_a(dev, a_bit)`` / ``microsdexp_supports_b(dev, b_bit)``
   Test one bitmap bit by its wire bit number. Bitmap A bits 16..31 are named
   by ``MICROSDEXP_CAPA_*``; bitmap B bits use their wire masks
   (``microsdexp_supports_b(&sd, 1UL << 8)`` tests exFAT and ``1UL << 10``
   tests NEO_LOOP). Bitmap B masks at or above ``1 << 16`` return ``false``,
   so a shifted ``MICROSDEXP_CAPB_*`` value cannot silently test another bit.

``microsdexp_card_present(dev)``
   True while a card is inserted. On modules without a hardware detect pin the
   driver falls back to the mounted flag.

``microsdexp_card_info(dev, out)``
   Card and volume snapshot: mounted, FAT type, card type, sector count, free
   clusters, error fields and the negotiated card SPI clock.

``microsdexp_volume_name(dev, buf, len)``
   NUL-terminated FAT volume label.

``microsdexp_version(dev, buf, len)``
   Full three-line identification banner. Needs a buffer of about 96 bytes;
   returns ``0`` with ``MICROSDEXP_INVALID`` if the buffer is too small.

``microsdexp_firmware_banner(dev, buf, len)``
   The same read, truncated to fit.

``microsdexp_module_clock_hz(dev)``
   Measured module CPU clock in Hz, ``0`` on error.

``microsdexp_temperature_k(dev)``
   Module die temperature as a whole number of kelvin; ``0xFFFF`` on error.

``microsdexp_adc_pin(dev, pin)`` / ``microsdexp_adc_pa5(dev)``
   Raw ADC counts for PA5 (``0x18``) or PA4 (``0x34``); ``0xFFFF`` on error or
   when the channel is unavailable. PA6 and PA7 accept analog-input mode on the
   six-pin layout but have no ADC read command in this protocol.

``microsdexp_committed_bytes(dev)``
   Committed byte counter from one STATUS read.

``microsdexp_wait_for_op(dev, done_before, timeout_ms, scale)``
   Wait for the module's operation counter to change. ``scale`` follows the
   configured bus clock; pass ``false`` for an unscaled budget.

``microsdexp_wait_for_committed(dev, target, timeout_ms)``
   Wait until at least ``target`` bytes are committed.

Files
-----

``microsdexp_open_write(dev, path)`` / ``microsdexp_open_read(dev, path)`` / ``microsdexp_open_read_write(dev, path)`` / ``microsdexp_open_append(dev, path)``
   Open the single active file. Append mode commits each chunk as it arrives.
   ``open_read_write()`` opens read/write without truncating (creating a
   missing file) and resumes the saved cursor when it reopens the same path.
   Read handles do not send ``READ`` until the first read call, so
   ``microsdexp_seek()`` can be called between open and read.

``microsdexp_write(dev, buf, len)`` / ``microsdexp_read(dev, buf, len)``
   Stream bytes. ``write()`` returns the bytes accepted and flow-paces
   automatically; ``read()`` returns the bytes moved this call and ``0`` at end
   of file.

``microsdexp_sync(dev)``
   Wait until all written bytes are committed to the card.

``microsdexp_close(dev)``
   Sync, then close the file.

Positioning and 64-bit size (firmware v19.12+)
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``microsdexp_seek(dev, offset, origin)``
   Move the cursor to ``offset`` from the start of the active file. Only
   origin ``MICROSDEXP_SEEK_ORIGIN_START`` (0) is defined; other values fail
   locally with ``MICROSDEXP_INVALID``. A closed handle fails locally with
   ``MICROSDEXP_NO_FILE`` and an append handle with ``MICROSDEXP_INVALID``.
   The module refuses a seek while a read stream is active and a seek past EOF
   on a write or read/write handle; a read handle may seek past EOF and the
   next read then returns 0 bytes.

``microsdexp_tell(dev, cursor)``
   Read the module's 8-byte little-endian cursor into ``cursor``. Always
   queries the bus; valid with no file open (returns the last cursor).

``microsdexp_position(dev)``
   Cached cursor. Returns it without bus traffic while the cache is fresh (at
   most 5 s old); otherwise refreshes with ``microsdexp_tell()``. Returns 0 if
   the cursor is unknown.

``microsdexp_file_size64(dev, path, out)``
   64-bit size query (``FILE_SIZE64``, 0x3F); 0 for a missing file. Returns
   ``true`` only when the query completed. ``microsdexp_file_size()`` (0x05)
   remains as a deprecated 32-bit query.

``microsdexp_write_text(dev, path, text)`` / ``microsdexp_write_file(dev, path, data, len)``
   Create or truncate, write, commit and close in one call.

``microsdexp_append_text(dev, path, text)`` / ``microsdexp_append_file(dev, path, data, len)``
   Append in committed chunks; no manual close needed. Whole-call atomicity is
   not defined: a payload larger than one chunk can be left partially
   appended when the call fails.

``microsdexp_open_file(dev, path, mode)``
   C-style handle for ``"r"``, ``"w"`` or ``"a"``. Returns a pointer into the
   context, or ``NULL`` on failure.

``microsdexp_file_write(file, buf, len)`` / ``microsdexp_file_read(file, buf, len)`` / ``microsdexp_file_sync(file)`` / ``microsdexp_file_close(file)``
   Handle-based equivalents of the streaming calls.

Directory and queries
---------------------

``microsdexp_mkdir(dev, path)`` / ``microsdexp_rmdir(dev, path)`` / ``microsdexp_remove(dev, path)``
   Create, remove an empty directory, or delete a file.

``microsdexp_exists(dev, path, out)`` / ``microsdexp_is_directory(dev, path, out)`` / ``microsdexp_file_size(dev, path, out)`` / ``microsdexp_file_size64(dev, path, out)``
   Checked queries. They return ``true`` only when the command succeeded and
   write the answer through ``out``, so "not found" is distinct from a bus or
   card error.

``microsdexp_list_dir(dev, path, out, out_cap)``
   Fill up to ``out_cap`` entries. A return value equal to ``out_cap`` may mean
   truncation rather than an exact fit.

Expansion pins, PWM and bit-bang
--------------------------------

``microsdexp_set_pin_mode(dev, pin, mode)``
   Apply a mode in RAM immediately: digital output, PWM output, digital input,
   input with pull-up, or analog input. The pin and mode must be advertised by
   the capability frame (or its fallback table; 6 pins use the six-pin layout,
   any other count is absent, and a missing or invalid frame allows 0..4 on
   every slot with scheme 1);
   otherwise the call fails with
   ``MICROSDEXP_INVALID`` and sends no frame. Redundant applies are local
   no-ops, so they cost no bus transaction.

``microsdexp_write_pin(dev, pin, value)``
   Drive a digital output. An absent pin is rejected with
   ``MICROSDEXP_INVALID`` before bus traffic.

``microsdexp_pwm_write(dev, pin, duty)``
   Send a PWM duty of 0..255 after selecting ``MICROSDEXP_PIN_MODE_PWM_OUTPUT``.
   The capability mask rejects PA0 and the six-pin PA6/PA7 before bus traffic.

``microsdexp_pin_name(dev, pin)``
   Resolve a logical pin ID to its board name: 0=PA0, 1=PA1, 2=PA6, 3=PA7,
   4=PA4, 5=PA5. ``pin_name_scheme`` is always 1; any other value is
   normalized to 1. Returns a static string, or ``""`` for an unknown pin ID.

``microsdexp_pin_valid_modes(dev, pin)``
   Return the pin's valid-mode bitmask from ``pin_valid_modes[]`` (bits 0..4
   map to modes 0..4, in wire order PA5, PA6, PA7, PA0, PA1, PA4). Returns
   ``0`` for an unknown pin. A non-zero mask block is authoritative; without a
   valid capability frame, scheme 1 and mask ``1F`` on every slot allow modes
   0..4 locally.

``microsdexp_pin_mode_supported(dev, pin, mode)``
   True when the pin advertises the mode and the mode is in range 0..4.

``microsdexp_save_pin_modes(dev)``
   Persist current pin modes and the module's address to its EEPROM. The only
   call that writes EEPROM; call it once when configuration is final.

``microsdexp_read_pin_mode(dev, pin, out)`` / ``microsdexp_read_all_pin_modes(dev, modes)``
   Read the current modes. Each byte is a mode value or
   ``MICROSDEXP_PIN_MODE_INVALID`` (``0xFF``) when the pin is absent.

``microsdexp_bitbang_set_mode(dev, pin)``
   Select the bit-bang data pin.

``microsdexp_bitbang_buffer(dev, offset, data, len)``
   Write bytes into the module's 256-byte bit-bang workspace.

``microsdexp_bitbang_execute(dev, profile)``
   Execute ``MICROSDEXP_BITBANG_PROFILE_NEOPIXEL`` or
   ``MICROSDEXP_BITBANG_PROFILE_SCRIPT``.

``microsdexp_bitbang_clear(dev)``
   Clear the workspace before a shorter frame.

``microsdexp_show_neopixels(dev, pin, grb, pixel_count)``
   Push a whole GRB frame and latch it in one call. A frame is at most 255
   bytes (85 pixels).

RTC, reboot, format and diagnostics
-----------------------------------

``microsdexp_set_clock(dev, year, month, day, hour, minute, second)``
   Set the software RTC used for FAT timestamps. Years outside 2000..2255 are
   rejected with ``MICROSDEXP_INVALID``.

``microsdexp_read_clock(dev, year, month, day, hour, minute, second)``
   Read the same fields. NULL output pointers are skipped.

``microsdexp_reboot(dev)``
   Reboot the module.

``microsdexp_format(dev, mode)``
   Rebuild the card filesystem. Destructive, and it uses a dedicated long
   timeout. Mode ``0`` is automatic (FAT16/FAT32 up to 32 GiB, exFAT above
   32 GiB); mode ``1`` forces FAT; mode ``2`` forces exFAT. Mode ``2`` needs
   firmware with exFAT support and a card of at least 512 MiB. Other modes are
   rejected with ``MICROSDEXP_INVALID``.

``microsdexp_diagnostics(dev, buf, len)``
   Write a one-page health report into the caller's buffer and log its length.
   Safe to call when initialisation failed: unreadable fields show as ``n/a``.

Non-blocking API
----------------

Available with ``CONFIG_MICROSDEXP_ASYNC=y``:

``microsdexp_begin_open_write()``, ``microsdexp_begin_open_read()``,
``microsdexp_begin_close()``, ``microsdexp_begin_format()`` and
``microsdexp_begin_query()`` submit one command and return an opaque
``struct microsdexp_op`` token.

``microsdexp_poll_op(dev, op)`` reads STATUS while the operation runs and returns
``MICROSDEXP_ASYNC_BUSY``, ``MICROSDEXP_ASYNC_OK``, ``MICROSDEXP_ASYNC_IOERR``
or a module error code. A failed STATUS read leaves the operation pending. A
finished token is latched: later polls return the same result without another
STATUS read, so a later operation's frame cannot answer an earlier token. A
finished read open answers ``MICROSDEXP_ASYNC_IOERR`` when its first ``READ``
prime is NACKed: the file is closed and the error stays ``MICROSDEXP_NO_FILE``.

``microsdexp_write_now(dev, buf, len)`` and ``microsdexp_read_now(dev, buf, len)``
move only what fits right now. Zero means "try again later", not failure.

Only one async operation may be pending at a time. While an async operation is
pending, synchronous queries and ``microsdexp_list_dir()`` are refused locally
with ``MICROSDEXP_INVALID`` and send no bus traffic.

Structures
----------

``struct microsdexp_status``
   ``rev``, ``state``, ``op_done``, ``error``, ``rx_free``, ``tx_avail``,
   ``result``.

``struct microsdexp_card_info``
   ``mounted``, ``fat_type``, ``card_type``, ``sector_count``, ``free_clusters``,
   ``err_code``, ``err_data``, ``cluster_count``, ``sck_hz``.

``struct microsdexp_caps``
   ``rev``, ``fw_major``/``fw_minor``/``fw_patch``, ``features_a``,
   ``features_b``, ``max_path``, ``rx_block_bytes``, ``tx_block_bytes``,
   ``expansion_pin_count``, ``card_detect_present``, ``max_open_files``,
   ``current_storage_mode``, ``max_file_name``, ``pin_name_scheme`` and
   ``pin_valid_modes[6]``. ``current_storage_mode`` is capability byte 21:
   ``0`` = file mode, ``1`` = raw block mode. While raw mode is active the
   module file API is disabled and the host owns the card; only one side owns
   the filesystem at a time. Raw mode persists in EEPROM; switch back to file
   mode only after unmounting and syncing any host filesystem, or when none was
   mounted.

Pin layouts
-----------

**Six-pin layout (PA5, PA6, PA7, PA0, PA1, PA4):**

- PA5: all five modes and ADC read.
- PA6 and PA7: digital + analog input, no PWM and no ADC read command.
- PA0: digital only.
- PA1: digital + PWM.
- PA4: all five modes and ADC read.

Use the helper calls or inspect ``pin_name_scheme`` and ``pin_valid_modes[]``
rather than assuming a fixed pin table.

``struct microsdexp_dir_entry``
   ``is_dir``, ``size`` and a 64-byte ``name``.

``struct microsdexp_op``
   ``done_before``, ``kind``, ``complete`` and ``result``; treat it as opaque.
   A finished token latches ``result`` and returns it without another STATUS
   read.

Error codes
-----------

``MICROSDEXP_OK``, ``MICROSDEXP_NO_MODULE``, ``MICROSDEXP_NO_FILE``,
``MICROSDEXP_OPEN_FAIL``, ``MICROSDEXP_CARD_ERR``, ``MICROSDEXP_QUEUE_FULL``,
``MICROSDEXP_INVALID``, ``MICROSDEXP_OVERFLOW``, ``MICROSDEXP_TIMEOUT``,
``MICROSDEXP_NO_CARD``, ``MICROSDEXP_UNSUPPORTED``.

See ``wiki/Error-Codes.md`` for the meaning of each code.


Ownership and concurrency
-------------------------

Multiple modules at different addresses on one bus are supported with separate ``struct microsdexp_dev`` instances. One active host controller owns each module/address; one active file session and one async operation are allowed per module. ``CONFIG_MICROSDEXP_THREAD_SAFE=y`` (default) locks each public call per instance for the whole call, costs one ``k_mutex`` per instance, and is not an ISR lock; it does not lock another instance's bus transactions. ``=n`` removes the mutex for single-threaded use. Serialize shared-bus access across instances, never call from an ISR, and do not make concurrent calls on the same instance. See the shared contract in ``docs/concurrency-and-ownership.md``.
