Examples
########

Every example is a standalone sketch, written to be read as much as run: each
one opens with what you will learn, what you need and what you should see, and
the code is commented with the reasoning rather than a restatement of the line.

Open any of them from **File > Examples > I2C_microSD_Expansion** in the
Arduino IDE, or copy the folder into your sketchbook. Start with **QuickStart**
and work down; the list is ordered from first steps to full applications.

First steps
-----------

QuickStart — write a file, read it back
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The shortest working sketch. Start here if you have never used the module.

.. literalinclude:: ../examples/QuickStart/QuickStart.ino
    :caption: examples/QuickStart/QuickStart.ino
    :language: cpp
    :linenos:

OneShotFiles — a log line per second, one call each
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``writeText()`` / ``appendText()`` when you do not want to manage a file handle.

.. literalinclude:: ../examples/OneShotFiles/OneShotFiles.ino
    :caption: examples/OneShotFiles/OneShotFiles.ino
    :language: cpp
    :linenos:

CheckedQueries — "no" versus "could not ask"
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The checked overloads of ``exists()``, ``fileSize()`` and ``isDirectory()``.

.. literalinclude:: ../examples/CheckedQueries/CheckedQueries.ino
    :caption: examples/CheckedQueries/CheckedQueries.ino
    :language: cpp
    :linenos:

Diagnostics — one page of health information
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

What to run first when something does not work, and what each field means.

.. literalinclude:: ../examples/Diagnostics/Diagnostics.ino
    :caption: examples/Diagnostics/Diagnostics.ino
    :language: cpp
    :linenos:

Working with files
------------------

BasicReadWrite — 64 KB streamed and verified
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Large transfers, flow control, and a CRC-32 that proves every byte.

.. literalinclude:: ../examples/BasicReadWrite/BasicReadWrite.ino
    :caption: examples/BasicReadWrite/BasicReadWrite.ino
    :language: cpp
    :linenos:

FileSizeCheck — size first, then read exactly that much
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Query the size the module reports, then read the file without guessing.

.. literalinclude:: ../examples/FileSizeCheck/FileSizeCheck.ino
    :caption: examples/FileSizeCheck/FileSizeCheck.ino
    :language: cpp
    :linenos:

FilePosition — seek, tell, resume-open and 64-bit size
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Open without truncating, seek to an offset, overwrite in place, ask the module
for the cursor and read the 64-bit size. Also checks capability byte 21;
raw storage mode makes every file call fail with ``MICROSDEXP_WRONG_MODE`` (11)
before bus traffic.

.. literalinclude:: ../examples/FilePosition/FilePosition.ino
    :caption: examples/FilePosition/FilePosition.ino
    :language: cpp
    :linenos:

LongFileName — long names and nested folders
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Three levels of long directory names, five files, and a directory listing.

.. literalinclude:: ../examples/LongFileName/LongFileName.ino
    :caption: examples/LongFileName/LongFileName.ino
    :language: cpp
    :linenos:

AbruptRecovery — the host goes quiet mid-write
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

What the module does after five seconds of silence: which bytes are committed,
what recovery costs, and why directory/FAT metadata needs its own power-cut
test. The sketch also verifies metadata operations after recovery, and the
example README carries the manual power-cut matrix.

.. literalinclude:: ../examples/AbruptRecovery/AbruptRecovery.ino
    :caption: examples/AbruptRecovery/AbruptRecovery.ino
    :language: cpp
    :linenos:

AsyncWrite — never block your loop
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The submit/poll pattern: ``beginOpenWrite()``, ``pollOp()``, ``writeNow()``.

.. literalinclude:: ../examples/AsyncWrite/AsyncWrite.ino
    :caption: examples/AsyncWrite/AsyncWrite.ino
    :language: cpp
    :linenos:

SensorRingLogger — 500 Hz logging with a ring buffer
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

A producer/consumer loop that absorbs card stalls instead of losing samples.

.. literalinclude:: ../examples/SensorRingLogger/SensorRingLogger.ino
    :caption: examples/SensorRingLogger/SensorRingLogger.ino
    :language: cpp
    :linenos:

ConfigSaveLoad — settings that survive a reboot
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

A checksummed config file and a staged update that detects an incomplete file
on boot and falls back to defaults.

.. literalinclude:: ../examples/ConfigSaveLoad/ConfigSaveLoad.ino
    :caption: examples/ConfigSaveLoad/ConfigSaveLoad.ino
    :language: cpp
    :linenos:

Expansion pins and the bit-bang engine
--------------------------------------

PwmFade — dim an LED from the module
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Select PWM mode once, then send a duty value; no PWM pin needed on the host.

.. literalinclude:: ../examples/PwmFade/PwmFade.ino
    :caption: examples/PwmFade/PwmFade.ino
    :language: cpp
    :linenos:

NeoPixelBlit — a WS2812B strip on one pin
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Raw GRB frames pushed into the module's 256-byte workspace.

.. literalinclude:: ../examples/NeoPixelBlit/NeoPixelBlit.ino
    :caption: examples/NeoPixelBlit/NeoPixelBlit.ino
    :language: cpp
    :linenos:

BitBangScript — timed edges the module plays itself
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The token script language: set, clear, microsecond and millisecond delays,
and loops.

.. literalinclude:: ../examples/BitBangScript/BitBangScript.ino
    :caption: examples/BitBangScript/BitBangScript.ino
    :language: cpp
    :linenos:

ThresholdBitbangAlert — log a sensor, strobe an alarm
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

CSV logging plus a module-played pulse train when the ADC crosses a threshold.

.. literalinclude:: ../examples/ThresholdBitbangAlert/ThresholdBitbangAlert.ino
    :caption: examples/ThresholdBitbangAlert/ThresholdBitbangAlert.ino
    :language: cpp
    :linenos:

Two modules
-----------

TwoInstances — two modules, independent state
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

One object per module, each with its own handle, on one bus.

.. literalinclude:: ../examples/TwoInstances/TwoInstances.ino
    :caption: examples/TwoInstances/TwoInstances.ino
    :language: cpp
    :linenos:

DualModuleMirror — mirrored logging with failover
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Two cards, every record on both, ``stickyError()`` to switch away from a
failing card.

.. literalinclude:: ../examples/DualModuleMirror/DualModuleMirror.ino
    :caption: examples/DualModuleMirror/DualModuleMirror.ino
    :language: cpp
    :linenos:

Small boards
------------

NanoMinimal — the small-footprint build on an Uno/Nano
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

What ``I2CSDMODULE_MINIMAL`` keeps and drops, on a 2 KB-RAM board.

.. literalinclude:: ../examples/NanoMinimal/NanoMinimal.ino
    :caption: examples/NanoMinimal/NanoMinimal.ino
    :language: cpp
    :linenos:

Tiny85_16B — the smallest host
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The ``Tinyi2cStorage`` flavor on an ATtiny85, with an LED as the console: 8.3
names, 16-byte chunks and the reduced file core. The sketch header lists the two
build switches that tune the flavor.

.. literalinclude:: ../examples/Tiny85_16B/Tiny85_16B.ino
    :caption: examples/Tiny85_16B/Tiny85_16B.ino
    :language: cpp
    :linenos:

Network file explorers
----------------------

WebSDModule — browse the card from a browser (ESP32)
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

A complete little file manager: listing, upload, download, delete, plus JSON
routes for scripting.

.. literalinclude:: ../examples/WebSDModule/WebSDModule.ino
    :caption: examples/WebSDModule/WebSDModule.ino
    :language: cpp
    :linenos:

WebSDModuleAsync — the same explorer on AsyncWebServer
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Non-blocking web server on ESP32, with the same routes and UI.

.. literalinclude:: ../examples/WebSDModuleAsync/WebSDModuleAsync.ino
    :caption: examples/WebSDModuleAsync/WebSDModuleAsync.ino
    :language: cpp
    :linenos:

WebSDModuleEsp8266 — the explorer on an ESP01-S
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

A DRAM-tight version that streams the page in 512-byte chunks.

.. literalinclude:: ../examples/WebSDModuleEsp8266/WebSDModuleEsp8266.ino
    :caption: examples/WebSDModuleEsp8266/WebSDModuleEsp8266.ino
    :language: cpp
    :linenos:

Date and time
-------------

SetClock — correct dates on new files
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Set the module's software clock so a PC shows the right timestamp.

.. literalinclude:: ../examples/SetClock/SetClock.ino
    :caption: examples/SetClock/SetClock.ino
    :language: cpp
    :linenos:
