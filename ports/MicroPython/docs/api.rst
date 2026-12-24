API Reference
#############

Import the driver with ``from i2c_microsd import I2CmicroSD``.

Main class
----------

.. class:: I2CmicroSD(i2c, address=0x6E, poll_ms=10)

   One instance per module. ``i2c`` is any object implementing MicroPython's
   I²C interface (``writeto``, ``readfrom`` / ``readfrom_into`` and preferably
   ``readfrom_mem``). ``address`` defaults to ``0x6E``; modules may be
   re-addressed to ``0x6A``–``0x6F``. ``poll_ms`` is the pause between STATUS
   reads while waiting for an operation.

   .. method:: begin()

      Probe STATUS and query the capability frame. Returns ``True`` when the
      module answers. A module without the capability command still passes:
      the NACK is non-fatal and other calls work normally.

   .. method:: read_status()

      Return a :class:`StatusFrame`, or ``None`` when the frame cannot be read.

   .. method:: capabilities()

      Return a :class:`Capabilities` object, or ``None`` when the module does
      not implement the capability command or the frame fails validation. The
      CRC over bytes 0..29 is checked before the frame is parsed.

   .. method:: supports(bit)

      Legacy mask helper: ``True`` when a feature bit is set. Values below
      ``1 << 16`` test bitmap A (commands); larger values test bitmap B
      (algorithms and modes) with the bit index shifted down by 16.
      Consequently ``1 << 24`` tests B8, not A24.

   .. method:: supports_a(bit)

      ``True`` when bitmap A bit ``bit`` is set, in wire numbering
      (``supports_a(1 << 24)`` tests ``CARD_PRESENT``). Use this for bitmap A
      bits 16..31, which ``supports()`` cannot address.

   .. method:: supports_b(bit)

      ``True`` when bitmap B bit ``bit`` is set, in wire numbering
      (``supports_b(1 << 8)`` tests ``EXFAT``; ``supports_b(1 << 4)`` tests
      ``BLOCK_MODE_PERSIST``). Masks at or above ``1 << 16`` return ``False``,
      so a shifted ``supports()`` mask cannot silently test a reserved bit.

   .. method:: version()

      The full identification banner as a string, or ``""`` on error. The
      banner is three lines: version, product name, copyright.

   .. method:: firmware_banner()

      The banner without the completeness check applied by :meth:`version`.
      Useful when a module reports only part of the expected text.

   .. method:: card_present()

      ``True`` while a card is inserted, on modules that have card detect.
      Check ``capabilities().card_detect_present`` first: modules without the
      pin do not implement the command.

   .. method:: open_write(path)
   .. method:: open_read(path)
   .. method:: open_append(path)

      Open the single streaming handle. Paths are limited to ``PATH_MAX`` bytes
      and are rejected locally. A rejected open is cleaned up by the driver
      (it sends CLOSE), so the next open works without a manual recovery step.
      Append mode commits and closes each chunk on the module, so no
      ``close()`` is needed after appends. ``open_read()`` completes without
      sending ``READ``; the first ``read()`` primes the stream, so ``seek()``
      may run before it. A NACKed prime releases the handle with ``NO_FILE``.

   .. method:: write(data)

      Flow-paced write. Returns the number of bytes accepted into module RAM,
      which may be less than ``len(data)``; retry the remainder.

   .. method:: read(n)

      Return up to ``n`` bytes, or ``b""`` at end of file.

   .. method:: sync()

      Wait until every accepted byte is committed to the card without closing.
      With a writable streaming handle and zero bytes written in this session,
      returns ``True`` without polling and keeps a latched error. While an async
      operation is pending, returns ``False`` with ``INVALID`` and sends no
      transaction.

   .. method:: close()

      Flush and close the open file.

   .. method:: write_text(path, text) / write_file(path, data)
   .. method:: append_text(path, text) / append_file(path, data)

      One-shot helpers: open, write, commit and close in one call. The ``text``
      forms take a string; the other forms take a bytes-like object.

   .. method:: reboot()

      Reboot the module. The capability cache and any open file are invalidated;
      call :meth:`begin` again afterwards.

   .. attribute:: last_error

      Normalised result of the most recent call (a :class:`MicroSDExpError`
      value).

   .. attribute:: sticky_error

      The first error since :meth:`clear_error`, or ``OK`` when nothing failed.
      Internal calls may overwrite ``last_error`` but cannot hide a fault here.

   .. method:: clear_error()

      Reset both ``last_error`` and ``sticky_error`` to ``OK``.

   .. method:: last_ok()

      ``True`` when the most recent call completed without error.

   .. method:: file_open()

      ``True`` while a file handle is open.

   .. method:: set_poll_interval(ms)

      Change the STATUS poll pause (the constructor's ``poll_ms``).

   .. method:: valid_path(path)

      Length gate only; performs no I²C traffic. The module owns the remaining
      path rules.

   .. method:: mkdir(path) / rmdir(path) / remove(path)

      Directory operations. Return ``True`` on acknowledgement.

   .. method:: exists_checked(path) / file_size_checked(path) / is_directory_checked(path)

      Return ``(ok, value)`` so a failed transaction is distinguishable from a
      negative answer. In revision 2 these metadata queries, and
      ``file_size64_checked()``, refuse locally with ``INVALID`` and no I²C
      traffic while a writable streaming handle is open so they cannot replace
      the commit counter in ``STATUS.result``. Read-only and append handles may
      query; queries leave the file cursor and read stream intact.

   .. method:: exists(path) / file_size(path) / is_directory(path)

      Convenience forms that return the value and leave the verdict in
      ``last_ok``.

   .. method:: list_dir(path, max_entries=64)

      Enumerate a directory and return a list of :class:`DirEntry`.

   .. method:: module_clock_hz() / firmware_clock_hz()

      Measured module clock in Hz; ``0`` on error. ``firmware_clock_hz`` is a
      deprecated alias.

   .. method:: pin_mode(pin_id) / pin_modes()

      Current mode of one or all expansion pins. ``0xFF`` means the pin is
      absent on this module. ``pin_modes()`` keys use the fixed six-pin wire
      order: PA5, PA6, PA7, PA0, PA1, PA4.

   .. method:: pin_names() / pin_name(pin_id)
   .. method:: pin_mode_mask(pin_id) / pin_supports_mode(pin_id, mode)

      Resolve the pin metadata from the capability frame (bytes 23–29).
      ``pin_name_scheme`` is always ``1`` and the names are fixed.
      ``pin_mode_mask()`` returns the five-bit valid-mode mask for a logical
      pin ID; ``pin_supports_mode()`` is true when that bit is set. A
      pre-extension frame with all masks zero falls back by
      ``expansion_pin_count``: 6 uses the six-pin masks and any other count
      reports every pin absent. Without a valid capability frame, scheme 1 and
      mask ``1F`` for every slot allow modes 0..4 locally.

   .. method:: volume_name()

      NUL-terminated FAT volume label, or ``""``.

   .. method:: temperature_k() / adc_pin(pin) / adc_pa5()

      Die temperature in whole kelvin and raw 12-bit ADC words. Both use
      ``0xFFFF`` as their error sentinel. ``adc_pin()`` accepts PA5 and PA4,
      only when the pin advertises analog input and the module supports the
      read command; PA6 and PA7 accept analog input mode on a six-pin board but
      have no ADC read command in this protocol.

   .. method:: card_info()

      Return a :class:`CardInfo` snapshot, or ``None`` on error.

   .. method:: diagnostics()

      Return a one-page health report as a string.

   .. method:: set_clock(year, month, day, hour, minute, second)
   .. method:: read_clock()
   .. method:: set_clock_time(year, month, day, hour, minute, second)

      Software RTC used for FAT file timestamps. ``set_clock`` rejects years
      outside ``2000..2255`` and out-of-range fields locally with ``INVALID``.
      ``read_clock`` returns a six-tuple or ``None``. ``set_clock_time`` is a
      deprecated alias.

   .. method:: set_address(addr) / change_address(addr)

      Point the instance at a different address without bus traffic.
      ``change_address`` is an alias.

   .. method:: format(mode=0)

      Format the card. Mode ``0`` is automatic (FAT16/FAT32 on cards up to
      32 GiB, exFAT above 32 GiB); ``1`` forces FAT; ``2`` forces exFAT (needs
      firmware with exFAT support and a card of at least 512 MiB). Any other
      value is rejected locally with ``INVALID``. Destructive, takes tens of
      seconds, and uses its own 300 s timeout budget.

   See the `raw block mode guide <https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/raw-block-mode.md>`__ for the mode-switch contract, destructive-write warnings and recovery.

   .. method:: set_block_mode(mode) / set_storage_mode(mode)

      Switch between file mode (``0``) and raw block mode (``1``) with
      ``BLOCK_MODE`` (``0x53``). Requires the capability bits ``BLOCK_MODE``
      (A23) and ``BLOCK_MODE_PERSIST`` (B4). Any open file is closed before a
      real switch; a call with the module already in the requested mode is a
      no-op and leaves an open file open. The module flushes, persists the
      mode in EEPROM, rebuilds the capability frame and reboots. The call
      waits for the reboot, refreshes the cached capability frame and returns
      ``True`` when byte 21
      (``current_storage_mode``) equals ``mode``. The setting persists across
      power cycles. While raw mode is active the module file API is disabled
      (file calls fail with ``WRONG_MODE``) and the host owns the card; only
      one side owns the filesystem at a time. Never use the module file API and
      a host-mounted filesystem concurrently. Call ``set_block_mode(0)`` only
      after unmounting and syncing any host filesystem, or when none was
      mounted; do not switch while a host filesystem is mounted.

   .. method:: raw_read_sector(lba) / raw_write_sector(lba, data)

      Read or write one 512-byte raw sector in raw block mode. ``raw_read_sector``
      returns ``bytes`` or ``None``; ``raw_write_sector`` returns ``True`` or
      ``False``. LBAs are zero-based and must be below the card's sector count.
      Both require capability byte 21 to report raw mode and the matching raw
      feature bit; otherwise they refuse with ``WRONG_MODE`` or ``UNSUPPORTED``
      before any bus traffic.

      An I²C ``OSError`` during a raw command leaves ``last_error == NO_MODULE``;
      invalid LBAs or payloads and an unsupported or non-raw mode refuse locally
      with ``INVALID``, ``UNSUPPORTED`` or ``WRONG_MODE`` and send no traffic.
      ``set_block_mode()`` keeps ``NO_MODULE`` when its ``BLOCK_MODE`` write fails.

   .. method:: set_pin_mode(pin, mode) / write_pin(pin, value)
   .. method:: pwm_write(pin, duty) / save_pin_mode()

      Expansion-pin control. Modes are ``0`` digital output, ``1`` PWM output,
      ``2`` digital input, ``3`` input with pull-up and ``4`` analog input.
      ``set_pin_mode``, ``pwm_write`` and ``adc_pin`` validate the pin and mode
      against the capability frame before any bus traffic. ``pwm_write`` sends
      duty ``0..255``; ``write_pin`` passes its value through unchanged, so in
      PWM mode the two are equivalent. ``save_pin_mode`` persists modes and
      address to EEPROM — call it once when the configuration is final.

      Pin modes on the six-pin layout:

      * PA5 and PA4 accept all five modes and have ADC read commands.
      * PA6 and PA7 accept digital and analog input modes but no PWM.
      * PA0 is digital-only; PA1 accepts digital and PWM modes.

      Pre-extension frames with bytes 23–29 zero fall back by
      ``expansion_pin_count``: 6 uses the six-pin masks and any other count
      reports every pin absent.

   .. method:: bitbang_set_mode(pin) / bitbang_buffer(offset, data, length=None)
   .. method:: bitbang_execute(profile) / bitbang_clear()
   .. method:: show_neopixels(pin, grb, pixel_count=None)

      Module-side bit-bang engine: a WS2812B frame (GRB bytes, three per pixel)
      or a token script. The workspace is 256 bytes, so one frame is at most
      85 pixels.

   .. method:: begin_open_write(path, op) / begin_open_read(path, op)
   .. method:: begin_close(op) / begin_format(mode, op)
   .. method:: begin_query(cmd, path, op)

      Submit a command without waiting; :meth:`poll_op` follows up.
      ``begin_format(mode, op)`` accepts the same modes ``0``/``1``/``2`` as
      :meth:`format`.

   .. method:: poll_op(op)

      One STATUS read: ``ASYNC_BUSY``, ``ASYNC_OK``, ``ASYNC_IOERR`` or a
      module error code. An ``OP_OPEN_READ`` completion leaves the read stream
      unprimed so ``seek()`` can run before the first read; ``read()`` or
      ``read_now()`` primes it, and a NACKed prime releases the handle with
      ``NO_FILE``.

   .. method:: write_now(data) / read_now(n) / committed_bytes() / committed_bytes_checked()

      Non-blocking moves for the async file core. A return of ``0`` means
      "would block", not failure. While an async operation is pending,
      synchronous queries and ``list_dir()`` are refused locally with
      ``INVALID`` and send no bus traffic.

      ``committed_bytes_checked()`` returns ``(ok, count)`` from one STATUS
      read; ``ok`` is ``False`` and ``last_error`` is ``NO_MODULE`` when the
      read fails or returns a short frame. ``committed_bytes()`` returns ``0``
      on the same failure and keeps its return type for compatibility.

   .. method:: open(path, mode="r")

      Return a :class:`MicroSDExpFile` handle, or ``None``. Modes are ``"r"``,
      ``"w"`` and ``"a"``.

   .. method:: set_read_chunk_bytes(n) / read_chunk_bytes()
   .. method:: set_write_chunk_bytes(n) / write_chunk_bytes()

      Bytes requested per READ drain, clamped to 1..``READ_CHUNK_MAX`` (1024),
      and payload bytes per WRITE transaction, clamped to 1..``WRITE_CHUNK_MAX``
      (512). Unless set explicitly, both auto-size from the capability frame:
      the read chunk to ``min(READ_CHUNK_MAX, 2 * tx_block_bytes)`` and the
      write chunk to ``min(WRITE_CHUNK_MAX, rx_block_bytes)``.

Blocking behaviour
------------------

High-level methods are synchronous: they poll STATUS in a short sleep loop
until the operation finishes or a host-side timeout expires.

.. list-table::
   :header-rows: 1

   * - Method
     - Host-side budget
   * - ``begin()``
     - STATUS probe plus one capability query
   * - ``open_write()`` / ``open_read()`` / ``close()``
     - 5 s operation wait
   * - ``write()``
     - up to 400 STATUS retries per write chunk (1200 below 50 kHz)
   * - ``read()``
     - 5 s drain
   * - ``sync()``
     - 15 s commit wait
   * - ``format()``
     - its own 300 s budget
   * - ``read_status()`` / ``version()`` / ``capabilities()``
     - one or two I²C transactions

The module also flushes and closes a file after five seconds of I²C silence; see
``examples/ex9_idle_recovery.py``.

Value objects
-------------

.. class:: StatusFrame

   ``rev``, ``state``, ``op_done``, ``error``, ``rx_free``, ``tx_avail``,
   ``result``.

.. class:: Capabilities

   ``rev``, ``fw_major``, ``fw_minor``, ``fw_patch``, ``features_a``,
   ``features_b``, ``max_path``, ``rx_block_bytes``, ``tx_block_bytes``,
   ``expansion_pin_count``, ``card_detect_present``, ``max_open_files``,
   ``current_storage_mode``, ``max_file_name``, ``pin_name_scheme`` and
   ``pin_valid_modes`` (six masks in ``PIN_MODE_READ`` wire order).
   ``current_storage_mode`` is capability byte 21: 0 = file mode, 1 = raw
   block mode. ``pin_name_scheme`` is always 1 for the six-pin names PA5, PA6,
   PA7, PA0, PA1, PA4. Each mask bit 0..4 enables the matching mode
   (digital output, PWM, digital input, input pull-up, analog input).
   Helpers: ``pin_names()``, ``pin_name(pin_id)``, ``pin_mode_mask(pin_id)``
   and ``pin_supports_mode(pin_id, mode)``.

.. class:: MicroSDExpError

   ``OK=0``, ``NO_MODULE=1``, ``NO_FILE=2``, ``OPEN_FAIL=3``, ``CARD_ERR=4``,
   ``QUEUE_FULL=5``, ``INVALID=6``, ``OVERFLOW=7``, ``TIMEOUT=8``,
   ``NO_CARD=9``, ``UNSUPPORTED=10``, ``WRONG_MODE=11``.

.. class:: CardInfo

   ``mounted``, ``fat_type`` (0 unmounted, 12/16/32 for FAT12/16/32, 64 for
   exFAT), ``card_type``, ``sector_count``, ``free_clusters``,
   ``cluster_count``, ``sck_hz`` (negotiated card SPI clock), ``err_code``,
   ``err_data``.

.. class:: DirEntry

   ``is_dir``, ``name``, ``size`` (0 for directories).

.. class:: AsyncOp

   Token from ``begin_*()``: ``done_before`` and ``kind``.

.. class:: MicroSDExpFile

   Handle from :meth:`I2CmicroSD.open`: ``write()``, ``read()``, ``sync()``,
   ``close()``, ``is_open``, ``microSDexp``.

.. function:: open_file(microSDexp, path, mode="r")

   Module-level helper that mirrors ``openFile()`` on the other ports.

.. class:: I2CmicroSDVfs(microsd_dev)

   **VFS support table**

   ======================================  ==========================================
   Operation                               Contract
   ======================================  ==========================================
   ``mount(readonly=False, mkfs=False)``   ``mkfs`` -> ``ENOTSUP``; open file -> ``EMFILE``; raw mode -> ``EINVAL``
   ``umount()``                            closes an open handle and releases the guard
   ``open(path, mode)``                    ``r/rb/w/wb/a/ab``; other -> ``EINVAL``; read-only write -> ``EROFS``; second open -> ``EMFILE``; raw mode -> ``EINVAL``
   ``ilistdir`` / ``listdir``              supported; raw mode -> ``EINVAL``
   ``stat`` / ``statvfs``                  supported; missing -> ``ENOENT``; unmounted -> ``EIO``; raw mode -> ``EINVAL``
   ``mkdir`` / ``remove`` / ``rmdir``      supported; raw mode -> ``EINVAL``
   ``rename``                              always ``ENOTSUP``
   ``sync``                                syncs write-open handle; failure -> ``EIO``; raw mode -> ``EINVAL``
   ``ioctl(1/2/3)``                        mode check / unmount / sync; other -> ``ENOTSUP``
   File handle                             ``read``, ``readinto``, ``write``, ``flush``, ``close``, context manager; one open file
   ======================================  ==========================================

   While a writable streaming handle is open (including a read/write handle
   after a read starts), ``stat()`` on a path other than ``/`` raises ``EIO``
   without bus traffic; ``ilistdir()`` and ``listdir()`` remain available.

   Exception mapping: ``ENOENT`` missing file/no card, ``EROFS`` read-only
   mount, ``EMFILE`` second open/busy, ``ENOTSUP`` rename/mkfs/ioctl, ``EIO``
   driver/bus/query/sync/flush/close failure, ``EINVAL`` raw mode/invalid mode/path.
   A failed ``flush`` or ``close`` raises ``EIO``, marks the handle closed and
   releases the host guard; data beyond the committed prefix is not guaranteed,
   so reopen and verify before retrying. ``VFS.sync()`` only syncs write-open
   handles; append ``flush()`` is a no-op because append chunks commit
   independently. Stream ``ioctl`` supports 1 (flush), 3 (poll), 4 (close) and
   11 (buffer size); facade ``ioctl`` supports 1, 2 and 3. The facade can be
   mounted with ``vfs.mount()`` or called directly. See the
   `shared VFS facade contract <https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/vfs-facade.md>`_.

   VFS-style facade over an ``I2CmicroSD`` instance. It provides
   ``mount(readonly=False, mkfs=False)``, ``umount()``, ``open(path, mode)``
   (``r``/``rb``/``w``/``wb``/``a``/``ab``), ``ilistdir()``, ``listdir()``,
   ``stat()``, ``statvfs()``, ``mkdir()``, ``remove()``, ``rmdir()``,
   ``rename()``, ``sync()`` and ``ioctl()``. File handles are context managers
   and implement ``read()``, ``readinto()``, ``write()``, ``flush()`` and
   ``close()``. The facade keeps the module's single-open-file rule, maps
   driver errors to ``OSError`` and rejects file operations unless capability
   byte 21 reports file mode. It can be mounted with ``vfs.mount()`` or called
   directly. ``mkfs`` and ``rename`` raise ``ENOTSUP``; only file mode is
   supported.

.. class:: I2CSDBlockDev(microsd_dev, start_block=0, block_count=None)

   Block device over the raw sector interface for use with ``VfsFat``,
   ``VfsLfs2`` or direct ``readblocks()`` / ``writeblocks()`` calls. The
   default window is the whole card; ``start_block`` and ``block_count`` expose
   a bounded partition or scratch window. ``readblocks(block_num, buf, offset=0)``
   and ``writeblocks(block_num, buf, offset=None)`` return ``None`` on success
   or a negative error code (``-22`` invalid or wrong mode, ``-5`` card/bus
   failure). ``ioctl()`` supports init/deinit (``1``/``2``), sync (``3``),
   block count (``4``), block size (``5``) and erase (``6``); ``sync()`` returns
   ``None`` on success and ``-1`` on failure. All calls require raw mode and the
   matching raw feature bit. While raw mode is active the module file API is
   disabled (``WRONG_MODE``) and the host owns the card; only one side owns the
   filesystem at a time. Never use the module file API and a host-mounted
   filesystem concurrently. Unmount and sync a host filesystem before calling
   ``set_block_mode(0)``.

Module constants
----------------

.. list-table::
   :header-rows: 1

   * - Name
     - Value / meaning
   * - ``__version__``
     - Driver version string.
   * - ``DEFAULT_ADDRESS``
     - ``0x6E`` (valid module range ``0x6A``–``0x6F``).
   * - ``PATH_MAX``
     - ``259`` bytes, NUL not counted; a longer path is rejected with
       ``INVALID`` before any I²C traffic rather than truncated.
   * - ``CHUNK``
     - ``64`` bytes, the fallback starting WRITE chunk. After capabilities are
       read the write chunk becomes ``min(WRITE_CHUNK_MAX, rxBlockBytes)``
       unless set explicitly.
   * - ``WRITE_CHUNK_MAX`` / ``READ_CHUNK_MAX`` / ``RAW_SECTOR_SIZE``
     - ``512`` / ``1024`` / ``512`` bytes.
   * - ``FLOW_POLL_MS`` / ``READ_POLL_MS``
     - ``1`` ms defaults for write-flow and read-staging pauses.
   * - ``OP_TIMEOUT_MS`` / ``COMMIT_TIMEOUT_MS`` / ``FORMAT_TIMEOUT_MS``
     - ``15000`` / ``30000`` / ``300000`` ms host budgets.
   * - ``BITBANG_WORKSPACE_SIZE``
     - ``256`` bytes; maximum frame 255 bytes (85 pixels).
   * - ``CMD_STATUS``
     - ``0x20``
   * - ``CMD_VERSION``
     - ``0x0F``
   * - ``CMD_OPEN_WRITE``
     - ``0x21``
   * - ``CMD_WRITE``
     - ``0x22``
   * - ``CMD_READ``
     - ``0x23``
   * - ``CMD_CLOSE_FLUSH``
     - ``0x24``
   * - ``CMD_OPEN_READ``
     - ``0x25``
   * - ``CMD_CARD_PRESENT``
     - ``0x39``
   * - ``CMD_CAPABILITIES``
     - ``0x45`` (capability frame)
   * - ``CMD_RAW_READ_SECTOR`` / ``CMD_RAW_WRITE_SECTOR`` / ``CMD_BLOCK_MODE``
     - ``0x50`` / ``0x51`` / ``0x53``.
   * - ``CAP_FEAT_RAW_READ`` / ``CAP_FEAT_RAW_WRITE`` / ``CAP_FEAT_BLOCK_MODE``
     - Bitmap A bits ``1 << 20`` / ``1 << 21`` / ``1 << 23``.
   * - ``CAP_FEAT_BLOCK_MODE_PERSIST``
     - Bitmap B bit ``1 << 4``.
   * - ``ST_IDLE`` … ``ST_OVERFLOW``
     - STATUS.state values 0–7.
   * - ``ST_ERR_NONE`` … ``ST_ERR_OVERFLOW``
     - STATUS.error values 0–6.

The remaining ``CMD_*`` constants name wire commands that this driver does not
wrap; they are provided for direct-I²C work and for reading the protocol
reference.


Ownership and concurrency
-------------------------

Multiple modules at different addresses on one bus are supported with separate ``I2CmicroSD`` instances. One active host controller owns each module/address; one active file session and one async operation are allowed per module. The library supplies no shared-bus lock across instances: serialize bus access across tasks/threads and IRQ handlers, never call from an ISR, and do not make concurrent or reentrant calls on the same instance. See the shared contract in ``docs/concurrency-and-ownership.md``.
