API Reference
#############

The public interface is declared in
``i2c_microsd_expansion/include/I2C_microSD_Expansion.h``. Include it as
``#include "I2C_microSD_Expansion.h"``; the component's CMake file exports the
``include`` directory, so no extra path is needed.

Protocol constants and frame types live in ``protocol.h``; build-time limits live in
``I2C_microSD_Expansion_Config.h``.

Main class
----------

.. cpp:class:: I2CmicroSD

   One instance per module on the I²C bus. By default each instance owns its
   active-file handle and its I/O buffer, so two modules can be used at the same
   time. Define ``I2CMICROSD_GLOBAL_STATE=1`` for the legacy single shared
   handle/buffer (smallest RAM, single-instance builds only).

   The physical bus remains shared: one controller and one clock for all
   devices, with no locking in the library. Per-instance state separates
   modules, not concurrent or nested calls; the component is not thread-safe.

   .. cpp:function:: I2CmicroSD()
   .. cpp:function:: ~I2CmicroSD()

      The destructor calls :cpp:func:`I2CmicroSD::end`.

   .. cpp:function:: bool begin(int sdaPin, int sclPin, uint8_t address = 0x6E, uint32_t clockHz = 400000)

      Create an I²C master bus on ``sdaPin``/``sclPin``, add the module as a
      device and probe STATUS. The instance owns the bus and frees it in
      :cpp:func:`I2CmicroSD::end`.

      Returns ``false`` if a bus is already bound (call ``end()`` first), if the
      bus cannot be created, or if no module answers.

   .. cpp:function:: bool begin(i2c_master_bus_handle_t bus, uint8_t address = 0x6E, uint32_t clockHz = 400000)

      Add the module to a bus the application already owns. The component adds
      and removes only its own device; the bus itself stays the application's.

   Both overloads first try ``address`` (default ``0x6E``), then probe
   ``0x6A``–``0x6F`` for a module whose address was changed earlier. A candidate
   must return a plausible STATUS frame **and** a readable identification banner
   before it is accepted, so an unrelated device at one of those addresses is not
   mistaken for the module.

   .. cpp:function:: void end()

      Remove the device, and delete the bus if this instance created it. Safe to
      call more than once. Call it before re-binding an instance (for example
      after :cpp:func:`I2CmicroSD::reboot`).

   .. cpp:function:: uint8_t address() const

      Address actually bound by ``begin()``, including any fallback.

   .. cpp:function:: void setPollInterval(uint16_t ms)
   .. cpp:function:: void setReadChunkBytes(size_t n)
   .. cpp:function:: size_t readChunkBytes() const

      Tuning knobs for polling and bulk reads. The poll interval is the pause
      between STATUS reads while an operation is in flight. The read chunk is
      clamped to ``1..I2CMICROSD_READ_CHUNK_MAX`` (256); raise it only when the
      caller's buffer holds a full chunk. Defaults come from
      ``I2C_microSD_Expansion_Config.h``.

Transport and status (advanced)
-------------------------------

.. cpp:function:: bool I2CmicroSD::readStatus(StatusFrame &out)

   Read the 12-byte STATUS frame: ``rev``, ``state``, ``opDone``, ``error``,
   ``rxFree`` (2 bytes LE), ``txAvail`` (2 bytes LE) and ``result`` (4 bytes LE).
   This is the frame every wait loop polls.

.. cpp:function:: void I2CmicroSD::recoverBus()

   Best-effort recovery for a wedged bus: removes and re-adds the device handle.
   It does not generate the nine-clock sequence (that needs raw SDA/SCL control
   the IDF master driver does not expose), so use it only when you know the bus
   is stuck.

.. cpp:function:: int I2CmicroSD::waitForOpComplete(uint8_t doneBefore, uint32_t timeoutMs = 15000, bool scale = true)
.. cpp:function:: bool I2CmicroSD::waitForCommitted(uint32_t target, uint32_t timeoutMs = 30000)

   Wait for the module's ``opDone`` counter to advance, or for the committed-byte
   counter to reach ``target``. Both return ``0``/``true`` on success. Timeouts
   scale with the bus clock unless ``scale`` is false — which is how
   :cpp:func:`I2CmicroSD::format` gets its unscaled 300 s budget.

   :cpp:func:`I2CmicroSD::sync` waits for committed bytes without closing. With a
   writable streaming handle and zero bytes written in the session, it returns
   ``true`` without polling and keeps a latched error. While an async operation
   is pending, ``sync()`` refuses locally with ``MICROSDEXP_INVALID`` and sends no
   transaction. In revision 2, ``exists()``, ``isDirectory()``, ``fileSize()``
   and ``fileSize64()`` refuse locally with ``MICROSDEXP_INVALID`` and no bus
   traffic while a writable streaming handle is open so they cannot replace the
   commit counter in ``STATUS.result``. Read-only and append handles may query;
   queries leave the file cursor and read stream intact.

.. cpp:function:: bool I2CmicroSD::cardPresentRaw()

   Raw card-detect query used internally to classify a failed command. It does
   not touch ``lastError()``, so it cannot recurse through the command path.

Capability discovery
--------------------

.. cpp:struct:: Capabilities

   Parsed from the capability frame's bytes 0..29 (the last two bytes are a
   CRC-16). Fields: ``rev``, ``fwMajor``, ``fwMinor``, ``fwPatch``,
   ``featuresA``, ``featuresB``, ``maxPath``, ``rxBlockBytes``,
   ``txBlockBytes``, ``expansionPinCount``, ``cardDetectPresent``,
   ``maxOpenFiles``, ``currentStorageMode``, ``maxFileName``,
   ``pinNameScheme`` and ``pinValidModes[6]``.

   ``currentStorageMode`` is capability byte 21: ``0`` = file mode, ``1`` =
   raw block mode. While raw mode is active the module file API is disabled
   and the host owns the card; only one side owns the filesystem at a time.
   Raw mode persists in EEPROM; restore file mode only after unmounting and
   syncing any host filesystem, or when none was mounted.

   ``pinNameScheme`` is byte 23 and is always ``1`` (logical IDs 0=PA0,
   1=PA1, 2=PA6, 3=PA7, 4=PA4, 5=PA5); any other value is normalized to
   ``1``. The six ``pinValidModes`` bytes are offsets 24..29 in ````PIN_MODE_READ````
   wire order (PA5, PA6, PA7, PA0, PA1, PA4). Bit ``m`` is set when mode ``m``
   is valid for that pin; zero means absent. Any non-zero mask block is
   authoritative for all six slots. A frame that leaves these bytes zero uses
   the six-pin fallback for count 6 (masks ``1F 1D 1D 0D 0F 1F``) and reports
   scheme ``1`` with all masks ``0x00`` for any other count. A missing or
   invalid capability frame uses scheme ``1`` with mask ``1F`` on every slot.

   Feature bits are exposed as enumerators such as
   ``MICROSDEXP_CAP_RENAME``, ``MICROSDEXP_CAP_CRC32`` and the legacy shifted
   ``MICROSDEXP_CAPB_EXFAT``. Bits beginning ``CAP`` are wire commands;
   ``CAPB`` bits describe algorithms and modes and carry the ``1 << (16 + N)``
   shift for the legacy :cpp:func:`I2CmicroSD::supports` helper. New code uses
   the typed ``CapABit`` / ``CapBBit`` enumerations with
   :cpp:func:`I2CmicroSD::supportsA` and :cpp:func:`I2CmicroSD::supportsB`.

.. cpp:function:: bool I2CmicroSD::capabilities(Capabilities *out)

   Read and cache the capability frame. Cached by ``begin()``. A module that
   predates the frame returns ``false`` with ``MICROSDEXP_UNSUPPORTED`` — not
   ``MICROSDEXP_INVALID`` — and the rest of the API keeps working.

.. cpp:function:: bool I2CmicroSD::supports(uint32_t featureBit) const

   Legacy mask helper answering from the cached frame. Masks below ``1 << 16``
   test bitmap A; masks at or above ``1 << 16`` test bitmap B shifted down by
   16 (the ``MICROSDEXP_CAPB_*`` constants carry that offset). It cannot
   address bitmap A bits 16..31. Safe on modules without the frame (returns
   ``false``).

.. cpp:function:: bool I2CmicroSD::supportsA(CapABit bit) const
.. cpp:function:: bool I2CmicroSD::supportsB(CapBBit bit) const

   Test one bitmap bit with its wire bit number. ``CapABit`` names bitmap A
   bits 16..31 (``CARD_PRESENT``, ``FILE_CRC32_BEGIN``, ``FILE_CRC32_RESULT``,
   ``COPY_PROGRESS``); ``CapBBit`` names bitmap B bits (``PKT_CRC16``,
   ``FILE_CRC32``, ``BLOCK_MODE_PERSIST``, ``BLOCK_ERASE_IOCTL``,
   ``UTF8_NAMES``, ``TWO_OPEN_FILES``, ``EXFAT``, ``NEO_LOOP``). The scoped
   enumerations reject wrong pairings at compile time: a ``CapBBit`` value
   cannot reach ``supports()`` or ``supportsA()``, and a shifted
   ``MICROSDEXP_CAPB_*`` mask cannot reach ``supportsB()``. For example,
   ``supportsB(CapBBit::EXFAT)`` tests bitmap B bit 8. Safe on modules without
   the frame (returns ``false``).

.. cpp:function:: const char *I2CmicroSD::pinSlotName(uint8_t slot) const
.. cpp:function:: const char *I2CmicroSD::pinName(uint8_t pin) const
.. cpp:function:: uint8_t I2CmicroSD::pinModeMask(uint8_t pin) const
.. cpp:function:: bool I2CmicroSD::pinSupportsMode(uint8_t pin, uint8_t mode) const

   Resolve the pin layout from ``Capabilities``. ``pinSlotName()`` names wire
   slot 0..5; ``pinName()`` takes a logical pin ID (``MICROSDEXP_PIN_*``).
   ``pinModeMask()`` returns the effective valid-mode bitmask for a logical pin,
   and ``pinSupportsMode()`` tests whether a mode is valid. They return
   ``nullptr`` / ``0`` / ``false`` for an unknown slot or pin. Logical IDs map
   0=PA0, 1=PA1, 2=PA6, 3=PA7, 4=PA4, 5=PA5; scheme is always 1. Without a
   valid capability frame, scheme 1 names and mask ``1F`` on every slot allow
   modes 0..4 locally.

File API
--------

.. cpp:function:: bool I2CmicroSD::openWrite(const char *path)
.. cpp:function:: bool I2CmicroSD::openRead(const char *path)
.. cpp:function:: bool I2CmicroSD::openReadWrite(const char *path)
.. cpp:function:: bool I2CmicroSD::openAppend(const char *path)

   Create/truncate and open for writing; open for reading; open read/write
   without truncating (creating a missing file); open for appending. Only one
   file may be open per instance. Append mode commits each 64 B chunk as an
   independent APPEND operation and needs no close. A call spanning several
   chunks is not transactional: a failure returns ``false`` with the earlier
   chunks already committed. ``openRead()`` and ``openReadWrite()`` do not
   send ``READ`` until the first read call, so ``seek()`` can be called between
   open and read. A read handle may only be read; a read/write handle accepts
   both, and ``openReadWrite()`` restores the saved cursor when it reopens the
   same path (clamped to the file size).

.. cpp:function:: size_t I2CmicroSD::write(const uint8_t *buf, size_t len)
.. cpp:function:: size_t I2CmicroSD::read(uint8_t *buf, size_t len)

   Flow-paced transfers. ``write()`` waits while the module's buffers are full
   instead of dropping bytes; a short return means the transfer stopped, and
   ``lastError()`` explains why. ``read()`` returns ``0`` at end of file (and on
   error).

.. cpp:function:: bool I2CmicroSD::sync()

   Wait until every byte written so far is committed to the card, leaving the
   file open.

.. cpp:function:: bool I2CmicroSD::close()

   Flush, wait for the commit and close. For an append handle this is a no-op:
   each chunk was already committed and closed on the module.

.. cpp:function:: bool I2CmicroSD::fileOpen() const
.. cpp:function:: MicroSDExpFile *I2CmicroSD::activeFile()

   Whether a file is open, and the handle owned by this instance. The C-style
   ``openFile()`` helpers fill that handle.

Positioning and 64-bit size
~~~~~~~~~~~~~~~~~~~~~~~~~~~

Requires firmware v19.12 or newer (capability bitmap A bits 2 and 3).

.. cpp:function:: bool I2CmicroSD::seek(uint64_t offset, uint8_t origin = 0)

   Move the cursor to ``offset`` from the start of the active file. Only
   origin ``0`` is defined; other values fail locally with
   ``MICROSDEXP_INVALID``. A closed handle fails locally with
   ``MICROSDEXP_NO_FILE`` and an append handle with ``MICROSDEXP_INVALID``.
   The module refuses a seek while a read stream is active and a seek past EOF
   on a write or read/write handle; a read handle may seek past EOF and the
   next read then returns 0 bytes.

.. cpp:function:: bool I2CmicroSD::tell(uint64_t *cursor)

   Read the module's cursor (8 bytes, little-endian). Always queries the bus;
   valid with no file open (returns the last cursor).

.. cpp:function:: uint64_t I2CmicroSD::position()

   Cached cursor. Returns it without bus traffic while the cache is fresh
   (at most 5 s old); otherwise refreshes with ``tell()``. Returns 0 if the
   cursor is unknown.

.. cpp:function:: uint64_t I2CmicroSD::fileSize64(const char *path)
.. cpp:function:: bool I2CmicroSD::fileSize64(const char *path, uint64_t *out)

   64-bit size query (``FILE_SIZE64``, 0x3F); 0 when the file is missing. The
   checked form returns ``true`` only when the module answered.
   ``fileSize()`` (0x05) remains as a deprecated 32-bit query.

One-shot helpers
~~~~~~~~~~~~~~~~

.. cpp:function:: bool I2CmicroSD::writeText(const char *path, const char *text)
.. cpp:function:: bool I2CmicroSD::writeFile(const char *path, const uint8_t *data, size_t len)
.. cpp:function:: bool I2CmicroSD::appendText(const char *path, const char *text)
.. cpp:function:: bool I2CmicroSD::appendFile(const char *path, const uint8_t *data, size_t len)

   Open, write, wait for the commit and close in one call. The ``Text`` forms
   take a NUL-terminated string; the others take a length so binary payloads
   keep their zero bytes. Use the streaming API above for large files or
   incremental writes.

   For the append forms, only the per-chunk commits are defined: a payload
   larger than one 64 B chunk can be left partially appended when a call fails.
   The return value reports the failure; use ``write()`` if you need the number
   of bytes accepted.

C-style file handle
-------------------

.. cpp:struct:: MicroSDExpFile

   File handle returned by :cpp:func:`openFile`. Fields include ``open``,
   ``error``, ``mode`` (0 = read, 1 = write, 2 = append) and the owning
   ``I2CmicroSD *``. One handle per instance.

.. cpp:function:: MicroSDExpFile *openFile(I2CmicroSD *b, const char *path, const char *mode)

   Open ``path`` with mode ``"r"``, ``"w"`` or ``"a"``. Returns ``nullptr`` when
   the open fails (see the instance's ``lastError()``).

.. cpp:function:: size_t fileWrite(MicroSDExpFile *f, const uint8_t *buf, size_t len)
.. cpp:function:: size_t fileRead(MicroSDExpFile *f, uint8_t *buf, size_t len)
.. cpp:function:: bool fileSync(MicroSDExpFile *f)
.. cpp:function:: bool fileClose(MicroSDExpFile *f)

   The same operations as the methods, in the ``FILE *`` style.

Directories and queries
-----------------------

.. cpp:function:: bool I2CmicroSD::mkdir(const char *path)
.. cpp:function:: bool I2CmicroSD::rmdir(const char *path)
.. cpp:function:: bool I2CmicroSD::remove(const char *path)

   Create a directory (one level at a time), remove an empty directory, or
   delete a file.

.. cpp:function:: bool I2CmicroSD::exists(const char *path)
.. cpp:function:: uint32_t I2CmicroSD::fileSize(const char *path)
.. cpp:function:: bool I2CmicroSD::isDirectory(const char *path)

   Sentinel forms: ``false`` / ``0`` can mean "no" **or** "the query failed".
   Convenient for a UI, wrong for control logic.

.. cpp:function:: bool I2CmicroSD::exists(const char *path, bool *out)
.. cpp:function:: bool I2CmicroSD::fileSize(const char *path, uint32_t *out)
.. cpp:function:: bool I2CmicroSD::isDirectory(const char *path, bool *out)

   Checked forms: return ``true`` only when the module answered, and write the
   answer through ``out``. Use these when "missing" and "unreachable" lead to
   different behaviour.

.. cpp:function:: uint8_t I2CmicroSD::listDir(const char *path, DirEntry *out, uint8_t outCap)

   Fill ``out`` with up to ``outCap`` entries (``isDir``, ``name``, ``size``).
   A return value equal to ``outCap`` means **possibly truncated**, not an exact
   fit: raise the cap or page through the directory when the distinction
   matters. Names are capped at 63 characters.

Card and module information
---------------------------

.. cpp:function:: uint8_t I2CmicroSD::version(char *buf, uint8_t buflen)
.. cpp:function:: uint8_t I2CmicroSD::firmwareBanner(char *buf, uint8_t buflen)

   Read the three-line identification banner and return its length. It is
   NUL-terminated and contains no clock::

      v<version>
      I2C microSD Expansion
      Copyright (C) 2026 syntax1269@gmail.com

   ``version()`` needs a buffer large enough for the whole banner (96 bytes is
   comfortable) and returns ``0`` with ``MICROSDEXP_INVALID`` rather than
   truncating. ``firmwareBanner()`` deliberately truncates to ``buflen - 1`` and
   always NUL-terminates.

.. cpp:function:: uint32_t I2CmicroSD::moduleClockHz()
.. cpp:function:: uint32_t I2CmicroSD::firmwareClockHz()

   Measured module CPU clock in Hz (four raw little-endian bytes). Returns ``0``
   on error. ``firmwareClockHz()`` is a deprecated alias kept for source
   compatibility with code that parsed the clock out of the old banner.

.. cpp:function:: bool I2CmicroSD::volumeName(char *buf, uint8_t buflen)

   Copy the NUL-terminated FAT volume label, at most ``buflen - 1`` characters.
   ``false`` on a bus error.

.. cpp:function:: bool I2CmicroSD::cardPresent()

   ``true`` while a card is inserted. A useful guard before file I/O; the module
   also refuses card commands itself when no card is present.

.. cpp:function:: bool I2CmicroSD::cardInfo(CardInfo *out)

   Card/volume snapshot: mounted state, FAT type, sector count and the
   negotiated card SPI clock. ``CardInfo`` is an alias of ``CardInfoFrame``.

.. cpp:function:: uint16_t I2CmicroSD::temperatureK()

   Module die temperature as a 2-byte little-endian integer in kelvin, rounded
   to whole K (``294`` ≈ 21 °C). Returns ``0xFFFF`` on any failure.

.. cpp:function:: uint16_t I2CmicroSD::adcPA5()
.. cpp:function:: uint16_t I2CmicroSD::adcPin(uint8_t pin)

   Raw 12-bit ADC reading. ``adcPA5()`` is the common case; ``adcPin()`` accepts
   a logical pin ID and answers ``0xFFFF`` for pins without an ADC read command
   (PA5 and PA4 are the two readable channels). A pin whose capability mask
   lacks analog input, or that is absent, returns ``0xFFFF`` with
   ``MICROSDEXP_INVALID`` without bus traffic. Both return ``0xFFFF`` on error.

.. cpp:function:: bool I2CmicroSD::setClock(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute, uint8_t second)
.. cpp:function:: bool I2CmicroSD::readClock(uint16_t *year, uint8_t *month, uint8_t *day, uint8_t *hour, uint8_t *minute, uint8_t *second)
.. cpp:function:: void I2CmicroSD::setClockTime(uint8_t y, uint8_t mo, uint8_t d, uint8_t h, uint8_t mi, uint8_t s)

   The software RTC used for FAT file timestamps. It keeps advancing once set and
   starts at a default date on every boot, so set it from a real time source at
   startup. ``setClock()`` rejects years outside 2000..2255 with
   ``MICROSDEXP_INVALID``; ``readClock()`` returns ``false`` on a short frame and
   skips ``nullptr`` output pointers. ``setClockTime()`` is the legacy
   two-digit-year setter with no read-back.

.. cpp:function:: void I2CmicroSD::reboot()

   Ask the module to reset itself. The module's open file, queues and STRAM state
   are lost, so call :cpp:func:`I2CmicroSD::end` and ``begin()`` again on the host
   side. Use it as a last resort for a module latched by out-of-order traffic.

.. cpp:function:: bool I2CmicroSD::format(uint8_t mode = 0)

   Rebuild the filesystem. **Destructive.** ``0`` is automatic: FAT16/FAT32
   on cards up to 32 GiB and exFAT above 32 GiB. ``1`` forces FAT; ``2``
   forces exFAT (needs a card of at least 512 MiB and firmware with the exFAT
   capability bit). Any other mode returns ``false`` with
   ``MICROSDEXP_INVALID`` before bus traffic. Uses a dedicated unscaled 300 s
   budget because a large card genuinely takes tens of seconds.

Expansion pins and bit-bang
---------------------------

.. cpp:function:: bool I2CmicroSD::setPinMode(uint8_t pin, uint8_t mode)
.. cpp:function:: bool I2CmicroSD::writePin(uint8_t pin, uint8_t value)
.. cpp:function:: bool I2CmicroSD::pwmWrite(uint8_t pin, uint8_t duty)

   Mode ``0`` is digital output, ``1`` PWM output, ``2`` digital input, ``3``
   input with pull-up, ``4`` analog input. A nonzero ``writePin`` value means
   high. After selecting PWM, call ``pwmWrite()`` with a duty of ``0..255``.

   Pin IDs are ``MICROSDEXP_PIN_PA5`` (5), ID 2 = PA6, ID 3 = PA7,
   ``PA0`` (0), ``PA1`` (1) and ``PA4`` (4); ID 7 is reserved. The six-pin
   layout is the only supported layout; modes and names come from the
   capability frame:

   * PA5 and PA4 accept all five modes and have ADC read commands.
   * PA6 and PA7 accept digital and analog input but no PWM (no ADC read
     command).
   * PA0 is digital only; PA1 accepts digital and PWM.

   The library validates the mode against ``pinSupportsMode()`` and rejects an
   absent pin or unsupported mode locally with ``MICROSDEXP_INVALID``.
   ``pwmWrite()`` therefore rejects PA6, PA7 and PA0.
   Modes apply in module RAM immediately. Repeating the same mode is a
   library-side no-op: no bus transaction, no EEPROM write.

.. cpp:function:: bool I2CmicroSD::readPinMode(uint8_t pin, uint8_t *mode)
.. cpp:function:: bool I2CmicroSD::readAllPinModes(uint8_t modes[6])

   Read the current modes. ``readAllPinModes()`` answers six bytes in wire-slot
   order: PA5, PA6, PA7, PA0, PA1, PA4. ID 2 and ID 3 are PA6 and PA7; use
   ``pinSlotName()`` for the resolved names.
   ``0xFF`` means the pin is absent on this board. ``readPinMode()`` maps a
   logical pin ID to its slot and sets ``*mode`` to ``0xFF`` for an unknown
   pin.

.. cpp:function:: void I2CmicroSD::savePINMode()

   Persist pin modes and the I²C address to module EEPROM. Explicit only: the
   library never writes EEPROM on its own, which is what keeps the cell healthy
   during development. A redundant call is a no-op.

.. cpp:function:: bool I2CmicroSD::bitbangSetMode(uint8_t pin)
.. cpp:function:: bool I2CmicroSD::bitbangBuffer(uint16_t offset, const uint8_t *data, uint8_t len)
.. cpp:function:: bool I2CmicroSD::bitbangExecute(uint8_t profile)
.. cpp:function:: void I2CmicroSD::bitbangClear()

   The module-side bit-bang engine. The workspace is 256 bytes; bytes addressed
   past it are dropped, so a NeoPixel frame is at most 255 bytes (85 pixels).
   Profiles are ``MICROSDEXP_BITBANG_PROFILE_NEOPIXEL`` (``0x01``) and
   ``MICROSDEXP_BITBANG_PROFILE_SCRIPT`` (``0x02``).

   Script tokens are variable length: ``0x01`` set high and ``0x02`` set low
   (one byte each), ``0x04 <ms>`` delay (two bytes), ``0x05 <offset> <passes>``
   loop (three bytes).

.. cpp:function:: bool I2CmicroSD::showNeoPixels(uint8_t pin, const uint8_t *grb, uint16_t pixelCount)

   Push a complete GRB frame and latch it in one call: three bytes per pixel,
   green first. The pin must already be a digital output and selected with
   ``bitbangSetMode()``.

Error handling
--------------

.. cpp:function:: MicroSDExpError I2CmicroSD::lastError() const

   Result of the most recent call. Internal calls can overwrite it.

.. cpp:function:: bool I2CmicroSD::lastCallOk() const

   Shorthand for ``lastError() == MICROSDEXP_OK``.

.. cpp:function:: MicroSDExpError I2CmicroSD::stickyError() const
.. cpp:function:: void I2CmicroSD::clearError()

   The first failure since ``clearError()``. Internal traffic cannot hide it, so
   this is the one to check after a sequence of operations.

.. cpp:enum:: MicroSDExpError

   .. cpp:enumerator:: MICROSDEXP_OK = 0
   .. cpp:enumerator:: MICROSDEXP_NO_MODULE
   .. cpp:enumerator:: MICROSDEXP_NO_FILE
   .. cpp:enumerator:: MICROSDEXP_OPEN_FAIL
   .. cpp:enumerator:: MICROSDEXP_CARD_ERR
   .. cpp:enumerator:: MICROSDEXP_QUEUE_FULL
   .. cpp:enumerator:: MICROSDEXP_INVALID
   .. cpp:enumerator:: MICROSDEXP_OVERFLOW
   .. cpp:enumerator:: MICROSDEXP_TIMEOUT
   .. cpp:enumerator:: MICROSDEXP_NO_CARD
   .. cpp:enumerator:: MICROSDEXP_UNSUPPORTED

Diagnostics
-----------

.. cpp:function:: size_t I2CmicroSD::diagnostics(char *buf, size_t len)
.. cpp:function:: void I2CmicroSD::logDiagnostics()

   Write a one-page health report: module detection, date/time, protocol
   revision, the identification banner, card detection, filesystem, volume name,
   capacity and free space, address and bus speed, module clock, the six pin
   modes with names from the capability frame, and a communication verdict.

   ``diagnostics()`` writes into a caller-owned buffer (768 bytes is
   comfortable), NUL-terminates and returns the number of characters written, or
   ``0`` if the buffer is too small. ``logDiagnostics()`` sends the same text
   through ``ESP_LOGI`` with the tag ``i2c_microsd``. Neither allocates. Both are
   safe before a successful ``begin()``; unreadable fields print ``n/a``.

Non-blocking API
----------------

.. cpp:struct:: MicroSDExpOp

   Token returned by a ``begin*()`` call and passed to ``pollOp()``. Treat it as
   opaque. A finished token is latched: ``pollOp()`` records the result on the
   token and later polls return it without another STATUS read.

.. cpp:function:: bool I2CmicroSD::beginOpenWrite(const char *path, MicroSDExpOp &op)
.. cpp:function:: bool I2CmicroSD::beginOpenRead(const char *path, MicroSDExpOp &op)
.. cpp:function:: bool I2CmicroSD::beginClose(MicroSDExpOp &op)
.. cpp:function:: bool I2CmicroSD::beginFormat(uint8_t mode, MicroSDExpOp &op)
.. cpp:function:: bool I2CmicroSD::beginQuery(uint8_t cmd, const char *path, MicroSDExpOp &op)

   Submit one command and return immediately. Only one asynchronous operation
   may be pending at a time. While an async operation is pending, synchronous
   queries and ``listDir()`` are refused locally with ``MICROSDEXP_INVALID`` and
   send no bus traffic. ``beginFormat()`` accepts the same modes as
   :cpp:func:`I2CmicroSD::format`: ``0`` auto, ``1`` force FAT, ``2`` force
   exFAT; other values are rejected locally.

.. cpp:function:: int I2CmicroSD::pollOp(MicroSDExpOp &op)

   Poll the operation the token names; it never sleeps. While the operation runs,
   each call performs exactly one STATUS read. Returns ``MICROSDEXP_ASYNC_BUSY``
   (-1) while it is in flight, ``MICROSDEXP_ASYNC_OK`` (0) when it completed, a
   module error code (1..6), or ``MICROSDEXP_ASYNC_IOERR`` (-2) when the STATUS
   read itself failed; a failed read leaves the operation pending. A finished
   token is latched: later polls return the same result without another STATUS
   read, so a later operation's frame cannot answer an earlier token. A finished
   read open answers ``MICROSDEXP_ASYNC_IOERR`` too when its first ``READ`` prime
   is NACKed: the file is closed and ``lastError()`` stays ``NO_FILE``.

.. cpp:function:: size_t I2CmicroSD::writeNow(const uint8_t *buf, size_t len)
.. cpp:function:: size_t I2CmicroSD::readNow(uint8_t *buf, size_t len)

   Move only what the module can accept right now. A return of ``0`` means
   "would block — try again", not "failed".

.. cpp:function:: uint32_t I2CmicroSD::committedBytes()

   Committed-byte counter from one STATUS read. Compare it with the number of
   bytes you pushed before closing.

Compile-time options
--------------------

Defined in ``I2C_microSD_Expansion_Config.h`` unless noted:

* ``I2CMICROSD_DEFAULT_ADDRESS`` — default ``0x6E``.
* ``I2CMICROSD_NO_ASYNC`` — set to ``1`` to compile out the non-blocking API.
* ``I2CMICROSD_GLOBAL_STATE`` — set to ``1`` for one shared handle/buffer
  (single-instance builds only).
* ``I2CMICROSD_OP_TIMEOUT_MS`` / ``I2CMICROSD_COMMIT_TIMEOUT_MS`` — operation
  and commit budgets; both scale with the bus clock (capped at 120 s).
* ``I2CMICROSD_FORMAT_TIMEOUT_MS`` — 300 s, unscaled, used only by ``format()``.
* ``I2CMICROSD_CHUNK_BYTES`` — write payload per command (64 by default).
* ``I2CMICROSD_READ_CHUNK_BYTES`` / ``I2CMICROSD_READ_CHUNK_MAX`` — bulk-read
  chunk size (128 default, 256 maximum).
* ``I2CMICROSD_PATH_MAX`` — 260-byte path buffer (259 characters plus NUL).

The source also keeps a few ``Tinyi2cStorage`` / ``I2CSDMODULE_MINIMAL`` guards
for source compatibility with the small-host ports. Neither is ever defined in
an ESP-IDF build, so the full API is what you get; they only affect the
compatibility no-op fallbacks if you define them yourself.


Ownership and concurrency
-------------------------

Multiple modules at different addresses on one bus are supported with separate driver instances. One active host controller owns each module/address; one active file session and one async operation are allowed per module. Two instances can share a bus, but their independence is state, not concurrency. The library is not reentrant, interrupt-safe or thread-safe and supplies no shared-bus lock: serialize bus access across tasks, never call from an ISR, and do not make concurrent calls on the same instance. See the shared contract in ``docs/concurrency-and-ownership.md``.
