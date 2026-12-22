API Reference
#############

The public interface is declared in ``src/I2C_microSD_Expansion.h``. Include it
as ``#include <I2C_microSD_Expansion.h>``.

Main class
----------

.. cpp:class:: I2CmicroSD

   One instance per module on the I²C bus. The sketch owns the ``Wire`` bus;
   configure its clock once (with :cpp:func:`I2CmicroSD::configureBus` or
   ``Wire.setClock``) before detecting modules.

   The I²C clock is a property of the controller, not of a module: one
   ``setClock()`` changes the timing of every device on the bus. Configure it
   once with :cpp:func:`I2CmicroSD::configureBus` when several devices share
   the bus, then call the one-argument ``begin()`` for each module. Timeout
   scaling reads the shared rate, so instances cannot disagree about it.

   .. cpp:function:: I2CmicroSD()

   .. cpp:function:: static void configureBus(uint32_t clockHz)

      Set the I²C clock for the whole bus and remember it for timeout scaling.
      Safe before ``Wire.begin()``: ``begin()`` re-applies the stored rate once
      the bus is up. Calling it again changes the speed for every device.

   .. cpp:function:: static uint32_t busClockHz()

      Clock last configured through this library; ``0`` means none has been
      configured yet.

   .. cpp:function:: bool begin(uint8_t address = I2CMICROSD_DEFAULT_ADDRESS)

      Probe the module at ``address`` (default ``0x6E``). Keeps the bus clock
      already set by :cpp:func:`I2CmicroSD::configureBus`, or applies 400 kHz
      when no clock has been configured yet. Returns ``true`` when the module
      answers STATUS.

   .. cpp:function:: bool begin(uint8_t address, uint32_t clockHz)

      Probe the module and set the shared bus clock to ``clockHz``. Every
      device on the bus is affected; prefer ``configureBus()`` plus the
      one-argument ``begin()`` when more than one module is attached.

   .. cpp:function:: uint8_t address() const

      Address actually bound by :cpp:func:`I2CmicroSD::begin`, including any
      fallback.

   .. cpp:function:: void setPollInterval(uint16_t ms)

      Set the STATUS poll pause. Lower values trade bus traffic for latency.

   .. cpp:function:: void setReadChunkBytes(size_t n)
   .. cpp:function:: size_t readChunkBytes() const

      Bytes requested per READ drain, clamped to ``1..I2CMICROSD_READ_CHUNK_MAX``.
      Raise to 256 only after enlarging the host ``Wire`` receive buffer
      (for example ``Wire.setBufferSize(256)`` before ``Wire.begin()``) and
      only when the caller's buffer holds a full chunk.

Low-level transport (advanced)
------------------------------

.. cpp:function:: void I2CmicroSD::recoverBus()

   Best-effort recovery for a stuck bus: nine general-call writes to address
   ``0x00``. Not called by :cpp:func:`I2CmicroSD::begin`; call only when you
   know the bus is stuck. Cores that reject ``0x00`` simply report errors.

.. cpp:function:: bool I2CmicroSD::readStatus(StatusFrame &out)

   One STATUS frame from ``CMD_STATUS`` (``0x20``): the revision byte the
   diagnostics report prints as "Protocol version", the operation counter, the
   result latch and the error code. Most sketches never call this - the
   high-level API polls STATUS for you.
.. cpp:function:: int I2CmicroSD::waitForOpComplete(uint8_t doneBefore, uint32_t timeoutMs = I2CMICROSD_OP_TIMEOUT_MS)
.. cpp:function:: bool I2CmicroSD::waitForCommitted(uint32_t target, uint32_t timeoutMs = I2CMICROSD_COMMIT_TIMEOUT_MS)

File API
--------

.. cpp:function:: bool I2CmicroSD::openWrite(const char *path)
.. cpp:function:: bool I2CmicroSD::openRead(const char *path)
.. cpp:function:: bool I2CmicroSD::openReadWrite(const char *path)
.. cpp:function:: bool I2CmicroSD::openAppend(const char *path)

   Create/truncate, open for reading, open read/write without truncating, or
   open for append. ``openReadWrite`` resumes the module's preserved cursor
   when the path matches the previous file (clamped to the file size) and needs
   firmware with the ``SEEK`` capability bit. ``openRead`` and ``openReadWrite``
   prime the read stream on the first ``read()``, so ``seek()`` may run right
   after the open. Append mode commits each 64 B chunk as an independent APPEND
   operation on the module and needs no close. A call that spans several chunks
   is not transactional: a failure returns ``false`` with the earlier chunks
   already committed.

.. cpp:function:: bool I2CmicroSD::seek(uint64_t offset, uint8_t origin = MICROSDEXP_SEEK_ORIGIN_START)

   Move the open file's cursor to ``offset`` bytes from the start. Only origin
   ``0`` is defined; other origins fail with ``MICROSDEXP_INVALID`` before bus
   traffic. A read handle may seek past EOF (the next ``read()`` returns 0
   bytes); a write or read/write handle may seek at most to the file size.

.. cpp:function:: bool I2CmicroSD::tell(uint64_t *cursor)
.. cpp:function:: uint64_t I2CmicroSD::position()

   ``tell`` reads the module's 64-bit cursor (``CMD_TELL``) and updates the
   cache; ``position`` returns the cached value and refreshes it with ``TELL``
   when the cache is invalid or older than 5 s. The cursor advances by bytes
   written and by read prefetch, so ``TELL`` is authoritative after reads.

.. cpp:function:: size_t I2CmicroSD::write(const uint8_t *buf, size_t len)
.. cpp:function:: size_t I2CmicroSD::read(uint8_t *buf, size_t len)

   Flow-paced transfers. ``read`` returns ``0`` at EOF.

.. cpp:function:: bool I2CmicroSD::sync()

   Wait until all writes are committed to the card.

.. cpp:function:: bool I2CmicroSD::close()

   Close the open file. For append handles this is a no-op: each chunk was
   already committed and closed on the module.

One-shot helpers
~~~~~~~~~~~~~~~~

.. cpp:function:: bool I2CmicroSD::writeText(const char *path, const char *text)
.. cpp:function:: bool I2CmicroSD::writeFile(const char *path, const uint8_t *data, size_t len)
.. cpp:function:: bool I2CmicroSD::appendText(const char *path, const char *text)
.. cpp:function:: bool I2CmicroSD::appendFile(const char *path, const uint8_t *data, size_t len)

   Create/truncate or append, write, wait for commit, and close in one call.
   The ``Text`` forms take a NUL-terminated string, so no length argument is
   needed. Use the streaming API above for large files or incremental writes.

   For the append forms, only the per-chunk commits are defined: a payload
   larger than one 64 B chunk can be left partially appended when a call fails.
   The return value reports the failure; use ``write()`` if you need the number
   of bytes accepted.

.. cpp:function:: MicroSDExpFile *I2CmicroSD::activeFile()

   Advanced: return this instance's active file handle (the one ``openFile()``
   fills). The handle is opaque - pass it back to the C-style helpers, never
   read its fields or delete it. ``isOpen()``, ``lastError()`` and ``length()``
   are the only supported way to look at it. Each instance owns its handle and
   I/O buffer, so multiple modules on the bus stay independent; define
   ``I2CMICROSD_GLOBAL_STATE=1`` to use one shared handle/buffer for the
   smallest RAM footprint (single instance only).

   The physical bus is still shared: one controller and one clock for all
   instances, and the library has no locks. Per-instance state separates
   modules, not concurrent or nested calls.

.. cpp:function:: bool I2CmicroSD::fileOpen() const

Directories and queries
-----------------------

.. cpp:function:: bool I2CmicroSD::mkdir(const char *path)
.. cpp:function:: bool I2CmicroSD::rmdir(const char *path)
.. cpp:function:: bool I2CmicroSD::remove(const char *path)

   Create a directory, remove an empty directory, or delete a file. Not
   available in ``I2CSDMODULE_MINIMAL`` builds.

.. cpp:function:: bool I2CmicroSD::exists(const char *path)
.. cpp:function:: uint32_t I2CmicroSD::fileSize(const char *path)
.. cpp:function:: bool I2CmicroSD::fileSize64(const char *path, uint64_t *out)
.. cpp:function:: uint64_t I2CmicroSD::fileSize64(const char *path)
.. cpp:function:: bool I2CmicroSD::isDirectory(const char *path)

   ``fileSize64`` reads the 64-bit size through ``CMD_FILE_SIZE64`` (``0x3F``),
   authoritative for files at or above 4 GiB; a missing file reports 0 with a
   successful return. ``fileSize`` stays as the deprecated 32-bit query.

.. cpp:function:: uint8_t I2CmicroSD::listDir(const char *path, DirEntry *out, uint8_t outCap)

   Fill ``out`` with up to ``outCap`` entries. A return value equal to
   ``outCap`` means **possibly truncated**, not an exact fit: raise the cap
   or page through the directory when the distinction matters.

Card and module information
---------------------------

.. cpp:function:: void I2CmicroSD::diagnostics(Print &out)

   Print a one-page health report in this exact field order: module detection,
   current date/time (``YYYY-MM-DD HH:MM:SS`` or ``n/a``), protocol version,
   the full three-line firmware banner, card detection,
   filesystem, volume name, capacity and free space, I²C address/speed, module
   clock, the six pin modes (labelled with the board's names from
   ``CAPABILITIES``), and a communication verdict. Any ``Print`` stream
   works; there is no ``String``/``Serial`` dependency. Safe before ``begin()``
   (unreadable fields show as ``n/a``). In ``I2CSDMODULE_MINIMAL`` builds the
   new fields (including the date/time row) print ``n/a (build flavor)``; the
   ``Tinyi2cStorage`` flavor does not compile the report at all.

.. cpp:function:: uint8_t I2CmicroSD::version(char *buf, uint8_t buflen)

   Read the whole CMD_VERSION identification banner (current firmware) into
   ``buf`` as a NUL-terminated three-line string and return its length::

      v<version>
      I2C microSD Expansion
      Copyright (C) 2026 I2C microSD Expansion contributors

   There is no clock in the answer. The name is kept for source compatibility;
   callers that previously expected a dotted version token should use the
   first line. Returns ``0`` with ``MICROSDEXP_INVALID`` when ``buflen`` cannot
   hold the whole banner (use 96 bytes).

.. cpp:function:: uint8_t I2CmicroSD::firmwareBanner(char *buf, uint8_t buflen)

   The full CMD_VERSION answer as text, truncated to ``buflen - 1`` bytes and
   always NUL-terminated. Unlike ``version()``, a short buffer is not an error.

.. cpp:function:: uint32_t I2CmicroSD::moduleClockHz()

   Measured CPU clock in Hz from ``CMD_MODULE_CLOCK`` (``0x1B``), four raw LE
   bytes. Returns ``0`` on a bus/read error.

.. cpp:function:: uint32_t I2CmicroSD::firmwareClockHz()

   Deprecated alias of ``moduleClockHz()``. Older firmware put the clock in the
   CMD_VERSION banner; it now lives in its own command.

.. cpp:function:: bool I2CmicroSD::volumeName(char *buf, uint8_t buflen)

   Read the NUL-terminated FAT volume label from ``CMD_VOLUME_NAME`` (``0x1F``).
   Copies at most ``buflen - 1`` characters. Returns ``false`` on a bus error.

.. cpp:function:: bool I2CmicroSD::cardPresent()

   ``true`` while a card is inserted; a convenient guard before file I/O.

.. cpp:function:: bool I2CmicroSD::cardInfo(CardInfo *out)

   Card/volume snapshot (mounted state, FAT type, sector count, card SPI
   clock). ``CardInfo`` is an alias of ``CardInfoFrame``.

.. cpp:function:: uint16_t I2CmicroSD::temperatureK()
.. cpp:function:: uint16_t I2CmicroSD::adcPA5()
.. cpp:function:: uint16_t I2CmicroSD::adcPin(uint8_t pin)

   Whole kelvin and raw 12-bit ADC. ``adcPin()`` accepts PA5 (ID 5) and PA4
   (ID 4), the two pins with an ADC read command; it checks the pin's
   ``CAPABILITIES`` analog-input bit first. All three return ``0xFFFF`` on any
   failure or unavailable channel.

.. cpp:function:: bool I2CmicroSD::setClock(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute, uint8_t second)
.. cpp:function:: bool I2CmicroSD::readClock(uint16_t *year, uint8_t *month, uint8_t *day, uint8_t *hour, uint8_t *minute, uint8_t *second)

   A software RTC used for FAT file timestamps; it keeps advancing once set.
   ``CMD_CLOCK`` (``0x0E``) carries six bytes
   ``[year-2000, month, day, hour, minute, second]``; ``setClock()`` writes
   and applies them on STOP, while ``readClock()`` reads the same six bytes
   and converts the year back to a full year. It defaults to
   ``2026-11-01 00:00:00`` on boot.

   ``setClock()`` returns ``false`` with ``MICROSDEXP_INVALID`` for a year
   outside ``2000..2255``. ``readClock()`` returns ``false`` with
   ``MICROSDEXP_INVALID`` on a short frame; ``NULL`` output pointers are
   skipped. Both are full-build only (not available in ``I2CSDMODULE_MINIMAL``
   or ``Tinyi2cStorage`` builds). See ``examples/SetClock``.

.. cpp:function:: void I2CmicroSD::setClockTime(uint8_t y, uint8_t mo, uint8_t d, uint8_t h, uint8_t mi, uint8_t s)

   Legacy two-digit-year setter for the same clock, with no read-back.

.. cpp:function:: void I2CmicroSD::reboot()
.. cpp:function:: bool I2CmicroSD::format(uint8_t mode = 0)

   ``format()`` is destructive: ``0`` chooses FAT16/FAT32 on cards up to
   32 GiB and exFAT above 32 GiB, ``1`` forces FAT and ``2`` forces exFAT.
   Other values are rejected locally with ``MICROSDEXP_INVALID`` and no bus
   traffic. Mode ``2`` needs firmware with exFAT support (``CAPABILITIES``
   bitmap B bit 8) and a card of at least 512 MiB.

Expansion pins and bit-bang
---------------------------

.. cpp:function:: bool I2CmicroSD::setPinMode(uint8_t pin, uint8_t mode)
.. cpp:function:: bool I2CmicroSD::writePin(uint8_t pin, uint8_t value)
.. cpp:function:: bool I2CmicroSD::pwmWrite(uint8_t pin, uint8_t duty)

   Mode ``0`` is digital output; a nonzero ``writePin`` value means high.
   The valid modes are board-specific and come from the ``CAPABILITIES`` frame
   (bytes 23–29; a zero-mask block falls back to the six-pin table when the
   count is 6, and reports every pin absent for any other count).
   On the six-pin layout PA5 and PA4 support all five modes, PA6 and PA7
   support digital and analog input but no PWM, PA0 is digital-only and PA1
   supports digital and PWM. Mode
   ``1`` is PWM output; after selecting it, call ``pwmWrite()`` with a duty of
   ``0..255``. The value is sent through as the raw Control byte. The library
   rejects an absent pin or unsupported mode with ``MICROSDEXP_INVALID``
   before any bus traffic. Redundant calls with the same mode are a
   library-side no-op.

   In the ``Tinyi2cStorage`` flavor these calls are opt-in with
   ``-DI2CMICROSD_TINY_PINS=1``, and the bit-bang calls are not available.

.. cpp:function:: bool I2CmicroSD::readPinMode(uint8_t pin, uint8_t *mode)
.. cpp:function:: bool I2CmicroSD::readAllPinModes(uint8_t modes[6])

   ``CMD_PIN_MODE_READ`` (``0x1E``) returns six bytes in wire-slot order
   (PA5, ID 2, ID 3, PA0, PA1, PA4). Each byte is a mode (``0`` digital output,
   ``1`` PWM output, ``2`` digital input, ``3`` input pull-up, ``4`` analog
   input) or ``0xFF`` when the pin is absent on the board. ``readPinMode()``
   maps the logical pin ID to its slot; an unknown pin returns ``false`` and
   sets ``*mode`` to ``0xFF``. Both return ``false`` on a bus/read error. Use
   ``pinName()`` for the board labels of logical IDs 2 and 3 (PA6/PA7 or
   PA6/PA7).

.. cpp:function:: void I2CmicroSD::savePINMode()

   Persist pin modes and I²C address to module EEPROM. Explicit-only; a
   redundant call is a no-op if nothing changed.

.. cpp:function:: bool I2CmicroSD::bitbangSetMode(uint8_t pin)
.. cpp:function:: bool I2CmicroSD::bitbangBuffer(uint16_t offset, const uint8_t *data, uint8_t len)
.. cpp:function:: bool I2CmicroSD::bitbangExecute(uint8_t profile)
.. cpp:function:: void I2CmicroSD::bitbangClear()

   The module-side bit-bang workspace is 256 bytes; bytes addressed past it
   are dropped, so a NeoPixel frame is at most 255 bytes (85 pixels).

.. cpp:function:: bool I2CmicroSD::showNeoPixels(uint8_t pin, const uint8_t *grb, uint16_t pixelCount)

   Push a whole GRB frame and latch it in one call. GRB, three bytes per pixel,
   green first.

Error handling
--------------

.. cpp:function:: MicroSDExpError I2CmicroSD::lastError() const

   Result of the most recent call. Internal calls can overwrite it.

.. cpp:function:: MicroSDExpError I2CmicroSD::stickyError() const
.. cpp:function:: void I2CmicroSD::clearError()

   ``stickyError()`` is the first failure since ``clearError()`` and cannot be
   hidden by internal traffic.

.. cpp:enum:: MicroSDExpError

   .. cpp:enumerator:: MICROSDEXP_OK = 0

      No error.

   .. cpp:enumerator:: MICROSDEXP_NO_MODULE

      Module not responding on I²C.

   .. cpp:enumerator:: MICROSDEXP_NO_FILE

      No file open for read/write.

   .. cpp:enumerator:: MICROSDEXP_OPEN_FAIL

      File open was rejected.

   .. cpp:enumerator:: MICROSDEXP_CARD_ERR

      SD card or filesystem error.

   .. cpp:enumerator:: MICROSDEXP_QUEUE_FULL

      Module request queue full.

   .. cpp:enumerator:: MICROSDEXP_INVALID

      Invalid argument, such as a bad path or too-small version buffer.

   .. cpp:enumerator:: MICROSDEXP_OVERFLOW

      Module RX buffers full.

   .. cpp:enumerator:: MICROSDEXP_TIMEOUT

      Operation timed out.

   .. cpp:enumerator:: MICROSDEXP_NO_CARD

      No card inserted - the module rejects card commands until one is.

   .. cpp:enumerator:: MICROSDEXP_UNSUPPORTED

      The module does not implement the command. Older firmware reports this
      for capability discovery instead of failing the whole ``begin()``.

C-style file handle
-------------------

.. cpp:struct:: MicroSDExpFile

   Opaque. Returned by :cpp:func:`openFile` and accepted by the helpers below;
   its layout is private (``src/detail/MicroSDExpFile.h``) and may change in any
   release. Read it only through ``isOpen()``, ``lastError()`` and ``length()``.
   The instance owns the handle, so never delete it and never keep it past
   ``fileClose()``, the next ``openFile()`` on that instance or ``begin()``.

.. cpp:function:: bool MicroSDExpFile::isOpen() const
.. cpp:function:: uint8_t MicroSDExpFile::lastError() const
.. cpp:function:: uint32_t MicroSDExpFile::length() const

   Read-only view: is a file open through this handle, what module error did the
   last ``file*()`` call report (0 = none), and how many bytes moved through it.
   ``length()`` counts accepted writes plus received reads since the handle was
   opened, and it is 32-bit, so it does not wrap inside a card-sized file.

.. cpp:function:: MicroSDExpFile *openFile(I2CmicroSD *b, const char *path, const char *mode)

   ``mode`` is ``"r"``, ``"w"`` or ``"a"`` (case-insensitive, first character
   only). Returns ``nullptr`` on failure, and a failed open marks the handle
   closed. A successful second ``openFile()`` on the same instance replaces the
   first file at the module and rebinds the one handle, so a pointer taken
   before that call now names the new file: treat it as invalid. Any other mode
   returns ``nullptr`` with ``lastError() = MICROSDEXP_INVALID``.

.. cpp:function:: size_t fileWrite(MicroSDExpFile *f, const uint8_t *buf, size_t len)
.. cpp:function:: size_t fileRead(MicroSDExpFile *f, uint8_t *buf, size_t len)
.. cpp:function:: bool fileSync(MicroSDExpFile *f)
.. cpp:function:: bool fileClose(MicroSDExpFile *f)

Capability discovery
--------------------

Not every module firmware supports every command. ``begin()`` asks once and
caches the answer, so a sketch can adapt instead of failing.

.. cpp:function:: bool I2CmicroSD::capabilities(Capabilities *out)

   Read the 32-byte capability frame: protocol revision, firmware version
   fields, two feature bitmaps, maximum path and block sizes, expansion-pin
   count, card-detect presence, maximum open files, storage mode, the
   per-component filename limit, ``pinNameScheme`` (byte 23) and
   ``pinValidModes[6]`` (bytes 24–29). ``pinNameScheme`` is always ``1``
   and names the logical IDs 0=PA0, 1=PA1, 2=PA6, 3=PA7, 4=PA4, 5=PA5; any
   other scheme value is normalized to ``1``.
   ``pinValidModes[]`` is in ``PIN_MODE_READ`` wire order (PA5, PA6, PA7,
   PA0, PA1, PA4); bit ``m`` (0..4) means mode ``m`` is valid for that pin,
   and ``0`` means the pin is absent. If all six masks are zero
   (pre-extension firmware), the host uses the six-pin fallback for count 6
   (scheme ``1``, masks ``1F 1D 1D 0D 0F 1F``) and reports every pin absent
   for any other count. A missing or invalid capability frame uses scheme
   ``1`` with mask ``1F`` on every slot. Any non-zero mask block is
   authoritative for all six slots. ``currentStorageMode`` is capability byte 21:
   ``0`` = file mode, ``1`` = raw block mode. While raw mode is active the
   module file API is disabled and the host owns the card; only one side owns
   the filesystem at a time. Raw mode persists in EEPROM; restore file mode
   only after unmounting and syncing any host filesystem, or when none was
   mounted. Returns ``false`` with ``MICROSDEXP_UNSUPPORTED`` when the module
   does not implement the command - that is not an error for the rest of the
   API.

.. cpp:function:: bool I2CmicroSD::supports(uint32_t featureBit) const

   Legacy mask helper: ``true`` when the cached capability frame advertises
   that feature. Masks below ``1 << 16`` test bitmap A (``MICROSDEXP_CAP_*``);
   masks at or above ``1 << 16`` test bitmap B shifted down by 16
   (``MICROSDEXP_CAPB_*``; bitmap B bit N is ``1UL << (16 + N)``). It cannot
   address bitmap A bits 16..31 because they collide with bitmap B bits 0..15.
   Always ``false`` before ``begin()`` or when the module did not answer.

.. cpp:function:: bool I2CmicroSD::supportsA(CapABit bit) const
.. cpp:function:: bool I2CmicroSD::supportsB(CapBBit bit) const

   Test one bit in one bitmap with its wire bit number. ``CapABit`` names
   bitmap A bits 16..31 (``CARD_PRESENT``, ``FILE_CRC32_BEGIN``,
   ``FILE_CRC32_RESULT``, ``COPY_PROGRESS``); ``CapBBit`` names bitmap B bits
   (``PKT_CRC16``, ``FILE_CRC32``, ``BLOCK_MODE_PERSIST``,
   ``BLOCK_ERASE_IOCTL``, ``UTF8_NAMES``, ``TWO_OPEN_FILES``, ``EXFAT``,
   ``NEO_LOOP``). The scoped enumerations make a wrong pairing a compile
   error: a ``CapBBit`` value cannot reach ``supports()`` or ``supportsA()``,
   and a shifted ``MICROSDEXP_CAPB_*`` mask cannot reach ``supportsB()``.
   Wire numbering applies here, so ``supportsB(CapBBit::EXFAT)`` tests bitmap B
   bit 8 and ``supportsB(CapBBit::BLOCK_MODE_PERSIST)`` tests bit 4. Reserved
   bits read 0 and must be ignored; always ``false`` before ``begin()`` or when
   the module did not answer.

.. cpp:function:: bool I2CmicroSD::pinName(uint8_t pin, char *buf, uint8_t buflen)

   Resolve a logical pin ID to its name in ``buf`` (at least 4 bytes):
   0=PA0, 1=PA1, 2=PA6, 3=PA7, 4=PA4, 5=PA5. Returns ``false`` with
   ``MICROSDEXP_INVALID`` for an unknown pin or a buffer shorter than 4 bytes.

.. cpp:function:: uint8_t I2CmicroSD::pinModeMask(uint8_t pin) const
.. cpp:function:: bool I2CmicroSD::pinSupportsMode(uint8_t pin, uint8_t mode) const

   Return the resolved valid-mode bitmask for a pin and test one mode against
   it. The mask comes from ``CAPABILITIES`` bytes 24–29 when advertised, or
   from the pin-count fallback when those bytes are zero. ``pinModeMask()``
   returns ``0`` for an absent or unknown pin; ``pinSupportsMode()`` returns
   ``false`` for an out-of-range mode or a mode the pin does not advertise.
   Any non-zero mask block is authoritative; a zero-mask block with six pins
   uses ``1F 1D 1D 0D 0F 1F`` and any other count reports every pin absent.
   Without a valid capability frame, scheme 1 and mask ``1F`` for every slot
   allow modes 0..4 locally.

Non-blocking API
----------------

For sketches that must not wait for the card (sensor loops, display refresh,
network servers), the submit/poll calls do one I2C transaction each and never
sleep.

.. cpp:function:: bool I2CmicroSD::beginOpenWrite(const char *path, MicroSDExpOp &op)
.. cpp:function:: bool I2CmicroSD::beginOpenRead(const char *path, MicroSDExpOp &op)
.. cpp:function:: bool I2CmicroSD::beginClose(MicroSDExpOp &op)
.. cpp:function:: bool I2CmicroSD::beginFormat(uint8_t mode, MicroSDExpOp &op)
.. cpp:function:: bool I2CmicroSD::beginQuery(uint8_t cmd, const char *path, MicroSDExpOp &op)

   Submit one operation and return immediately with a token. Only one async
   operation may be pending at a time. While an async operation is pending,
   synchronous queries and ``listDir()`` are refused locally with
   ``MICROSDEXP_INVALID`` and send no bus traffic.

.. cpp:class:: MicroSDExpOp

   The token a ``begin*()`` call fills. Only the library writes it: a sketch
   declares one (outside ``loop()``), passes it by reference and reads
   :cpp:func:`MicroSDExpOp::kind`. It is not a handle to forge or retarget.
   A finished token is latched: ``pollOp()`` stores the result on the token and
   later polls return it without another STATUS read.

.. cpp:function:: MicroSDExpOpKind MicroSDExpOp::kind() const

   Operation the token names: ``MICROSDEXP_OP_OPEN_WRITE``,
   ``MICROSDEXP_OP_OPEN_READ``, ``MICROSDEXP_OP_CLOSE``,
   ``MICROSDEXP_OP_FORMAT``, ``MICROSDEXP_OP_QUERY`` or ``MICROSDEXP_OP_NONE``.
   Informational only; ``pollOp()`` acts on the token itself.

.. cpp:function:: MicroSDExpOpStatus I2CmicroSD::pollOp(MicroSDExpOp &op)

   Poll the operation the token names; it never sleeps. While the operation
   runs, each call does one STATUS read. A finished token is latched: later
   polls return the same result and read no further STATUS frame, so a later
   operation's frame cannot answer an earlier token. A failed STATUS read
   answers ``IoError`` and leaves the operation pending. The result type keeps
   the two categories apart:

   * ``MicroSDExpOpStatus::Busy`` (-1) - still running, poll again later.
   * ``MicroSDExpOpStatus::IoError`` (-2) - the STATUS read failed (the module
     did not answer), or a finished ``beginOpenRead()`` could not prime the
     stream. The handle is then closed and ``lastError()`` stays ``NO_FILE``.
   * ``MicroSDExpOpStatus::Ok`` (0) - the operation finished well.
   * ``MicroSDExpOpStatus::Failed`` (1) - the operation finished with an error;
     ``lastError()`` holds the mapped code (``OPEN_FAIL``, ``CARD_ERR``, ...).

   A module error code is never returned as a number, so a cast to ``int`` is a
   compile error rather than a silent mix of categories. The older names
   ``MICROSDEXP_ASYNC_BUSY``, ``MICROSDEXP_ASYNC_OK``, ``MICROSDEXP_ASYNC_IOERR``
   and ``MICROSDEXP_ASYNC_FAILED`` alias these enumerators, so earlier sketches
   still compile.

   A finished token keeps its ``Ok`` or ``Failed`` result across later calls.
   Polling it again never repeats or restarts the operation.

   A read open is only ``Ok`` when its first ``READ`` prime reached the module.
   A NACKed prime sends ``CLOSE_FLUSH`` and reports ``IoError``, so a later
   ``read()`` never drains an unprimed stream into a timeout.

.. cpp:enum:: MicroSDExpOpStatus

   Result of :cpp:func:`I2CmicroSD::pollOp`. The poll outcome and the operation
   outcome are separate enumerators, never a bare module error code.

   .. cpp:enumerator:: Busy = -1

      Still running. Call ``pollOp()`` again on a later pass.

   .. cpp:enumerator:: IoError = -2

      The STATUS read failed; the module did not answer.

   .. cpp:enumerator:: Ok = 0

      The operation finished and the module reported success.

   .. cpp:enumerator:: Failed = 1

      The operation finished with an error. ``lastError()`` carries the mapped
      code.

.. cpp:function:: size_t I2CmicroSD::writeNow(const uint8_t *buf, size_t len)
.. cpp:function:: size_t I2CmicroSD::readNow(uint8_t *buf, size_t len)

   Move only the bytes that fit right now and return the count. ``0`` means
   "would block", not failure - keep the remainder and try on the next pass.

.. cpp:function:: uint32_t I2CmicroSD::committedBytes()

   The module's committed-byte counter from one STATUS read. Compare it with
   the number of bytes you pushed to know when the data is really on the card.

The non-blocking API is present in full builds and compiled out of
``I2CSDMODULE_MINIMAL`` to save flash; override with ``-DI2CMICROSD_NO_ASYNC=0``
or ``=1``. The ``Tinyi2cStorage`` flavor does not have it.

Write pacing counters
---------------------

.. cpp:function:: uint32_t I2CmicroSD::writePushes() const
.. cpp:function:: uint32_t I2CmicroSD::writeNacks() const

   Count the WRITE pushes made by streamed ``write()`` calls since the most
   recent ``begin()``. One push carries one chunk (``I2CMICROSD_CHUNK_BYTES``),
   so ``writePushes()`` counts chunks, not ``write()`` calls. Append-mode
   writes use the legacy APPEND command and are not counted.
   ``writeNacks()`` counts pushes the module NACKed; each one is retried, so
   the byte count never changes and the pacing cost is visible here. Both
   counters reset to ``0`` in ``begin()``, so a re-begin starts a new session;
   the adaptive pacing wait is kept across a reconnect. The ``Tinyi2cStorage``
   flavor does not pace its pushes and returns ``0`` for both.

Build flavors
-------------

* Default build: full API.
* ``I2CSDMODULE_MINIMAL``: keeps only ``begin``, the file core and directory
  queries with a small RAM footprint.
* ``Tinyi2cStorage``: uses ``TinyWireM`` on the ATtiny85/84 USI parts, or
  ``Wire`` when built with ``-DI2CMICROSD_TINY_TRANSPORT_WIRE=1`` on a board
  without USI (Nano/Uno, ESP8266, ESP32), and builds a separate reduced
  implementation
  (``src/I2C_microSD_Expansion_Tiny.cpp``) with the file core only: ``begin``,
  ``openWrite``/``openRead``/``openAppend``, ``write``/``read``,
  ``sync``/``close``, ``exists``/``fileSize``/``remove``, the one-shot helpers,
  ``lastError``/``stickyError``/``clearError``, ``fileOpen``/``activeFile`` and
  the C-style file API. Define the flavor for the whole build
  (``-DTinyi2cStorage``) as a build property, not with a ``#define`` in the
  sketch: the sketch and each library ``.cpp`` are compiled as separate
  translation units, so a sketch-only define still leaves the library sources
  built as the full core. The link succeeds anyway, because the tiny class is a
  subset of the full one, and nothing warns; ``examples/Tiny85_16B`` measures
  7650 bytes of flash and 172 bytes of SRAM that way, against 4818 / 148 with
  the flag in the build.

Tiny switches
~~~~~~~~~~~~~

Three settings change what the tiny flavor compiles or which transport object
it drives. All go in the same build property as the flavor flag, for example
``-DTinyi2cStorage -DI2CMICROSD_TINY_PINS=1``:

.. list-table::
   :header-rows: 1

   * - Switch
     - Default
     - Effect
   * - ``I2CMICROSD_TINY_APPEND``
     - 1
     - set ``0`` to drop ``openAppend()``, ``appendFile()``, ``appendText()``
       and the 25-byte saved append path
   * - ``I2CMICROSD_TINY_PINS``
     - 0
     - set ``1`` to add ``setPinMode()``, ``writePin()``, ``pwmWrite()``,
       ``savePINMode()``
   * - ``I2CMICROSD_TINY_TRANSPORT_WIRE``
     - 0
     - set ``1`` to run the tiny file core on ``Wire`` instead of
       ``TinyWireM`` (Nano/Uno, ESP8266, ESP32, anything without a USI)

A call to a dropped function is a compile error, never a silent stub. These
settings exist only in the tiny flavor; a full or minimal build always has the
whole API and ignores a value set on the command line. Defining the flavor on a
target without USI, with no transport override, stops the build with an
``#error`` naming ``I2CMICROSD_TINY_TRANSPORT_WIRE``. Measured on an ATtiny85
at 8 MHz internal: ``-DI2CMICROSD_TINY_APPEND=0`` takes
``examples/Tiny85_16B`` from 4818 to 4588 bytes of flash and from 148 to 123
bytes of SRAM, and the pin group costs 284 bytes in a sketch that uses all four
calls. On an ESP8266 ESP-01s the tiny core on ``Wire`` passes the same 64-byte
write, read-back and remove sequence, with ``Wire.begin(0, 2)`` called before
``begin()``.


Ownership and concurrency
-------------------------

Multiple modules at different addresses on one bus are supported with separate ``I2CmicroSD`` instances. One active host controller owns each module/address; one active file session and one async operation are allowed per module. The library supplies no shared-bus lock across instances: serialize bus access across tasks/threads, never call from an ISR, and do not make concurrent or reentrant calls on the same instance. See the shared contract in ``docs/concurrency-and-ownership.md``.
