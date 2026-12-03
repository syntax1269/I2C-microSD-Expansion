# ex13_one_shot_files.py -- write and append a file without managing a handle.
#
# WHAT YOU WILL LEARN
#   * write_text() and write_file() open, write, commit and close in one call;
#   * append_text() and append_file() append in committed chunks and need no
#     close(); the commit is per chunk, not a transaction for the whole call;
#   * when the streaming API (open_write/write/sync/close) is the better choice.
#
# WHAT YOU NEED
#   * the module with a FAT-formatted card; the example creates /ONESHOT.TXT.
#
# WHAT YOU SHOULD SEE
#   A file containing a header, three raw bytes and then one CSV row per
#   second. Stop the program with Ctrl-C when you have seen enough.
#
# WHY THE ONE-SHOT HELPERS EXIST
#   Most logging code has the same shape: take a value, add one line, make it
#   durable. Doing that with open/write/sync/close is four calls and three
#   chances to forget a step. The one-shot helpers make the common case one
#   call and leave the streaming API for large or incremental transfers.
#
# TRY NEXT
#   ex1_file_write_read.py shows the streaming form, which you need for files
#   larger than a single buffer.

import time

from i2c_microsd import I2CmicroSD
from machine import I2C, Pin

SCL_PIN = 22
SDA_PIN = 21

i2c = I2C(0, scl=Pin(SCL_PIN), sda=Pin(SDA_PIN), freq=400000)
microSDexp = I2CmicroSD(i2c)
if not microSDexp.begin():
    raise SystemExit("Module did not answer. Check the wiring and I2C address.")

# --- Create or truncate ----------------------------------------------------
# write_text() takes a string; it opens the path, writes the bytes, waits for
# the commit and closes. False means one of those steps failed -- check
# last_error before retrying, because a full card and a bad path need
# different fixes.
if not microSDexp.write_text("ONESHOT.TXT", "header\n"):
    raise SystemExit("write_text failed (error %d)" % microSDexp.last_error)

# --- Append binary data ----------------------------------------------------
# append_file() takes a bytes-like object, so use it for sensor records that
# are not text. Each chunk is committed before the next is sent, so a reader
# never sees a partial chunk; a call larger than one chunk can still stop at a
# chunk boundary and leave the earlier chunks in the file.
if not microSDexp.append_file("ONESHOT.TXT", bytes([1, 2, 3])):
    raise SystemExit("append_file failed (error %d)" % microSDexp.last_error)

# --- Append text, forever --------------------------------------------------
# The module commits and closes each append chunk, so this loop needs no
# sync() and no close(). Ctrl-C stops it; the file on the card is valid up to
# the last successful call.
line = 0
while True:
    if not microSDexp.append_text("ONESHOT.TXT", "%d,%d\n" % (line, line * 2)):
        raise SystemExit("append_text failed (error %d)" % microSDexp.last_error)
    line += 1
    time.sleep_ms(1000)
