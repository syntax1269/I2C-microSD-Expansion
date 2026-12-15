// =============================================================================
// FileSizeCheck — ask how big a file is, then read exactly that many bytes
// =============================================================================
// What it shows: the read-side pattern every serious logger needs. Query the
// size first, then drain exactly that many bytes so the caller can bound its
// work (and its memory) before touching the bus.
//
// The subtle part: fileSize() has a sentinel form and a checked overload.
//   uint32_t fileSize(path)              -> 0 means "not found" OR "bus error"
//   bool fileSize(path, uint32_t *out)   -> false means the query itself failed
// Use the checked form whenever "missing" and "unreachable" lead to different
// behaviour, which for a control loop they almost always do.
//
// Hardware: module + FAT16/FAT32/exFAT card; SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V.
// Expected output: the size, then how many bytes were actually read.
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "filesizecheck";

static constexpr int kPinSda = 21;
static constexpr int kPinScl = 22;
// Read in small blocks so the example works unchanged on a target with very
// little free RAM.
static constexpr size_t kReadBlock = 64;

static I2CmicroSD microSDexp;

// Probe the module once and report a failure in terms the user can act on.
// begin() creates the bus, adds the device and falls back to 0x6A..0x6F for
// a module that was re-addressed earlier; lastError() says which step failed.
static bool open_module() {
  if (!microSDexp.begin(kPinSda, kPinScl, 0x6E, 400000)) {
    ESP_LOGE(TAG, "module not found (error %d)", (int)microSDexp.lastError());
    return false;
  }
  return true;
}

extern "C" void app_main(void) {
  if (!open_module()) {
    return;
  }

  // Stage a small file so the example is self-contained and repeatable.
  if (!microSDexp.writeText("HELLO.TXT", "hello world\n")) {
    ESP_LOGE(TAG, "stage file failed (%d)", (int)microSDexp.lastError());
    return;
  }

  // Checked query: the boolean is "did the command succeed", and the size is
  // written through the pointer. A missing file also returns false, with
  // lastError() telling you which case you hit.
  uint32_t size = 0;
  if (!microSDexp.fileSize("HELLO.TXT", &size)) {
    ESP_LOGE(TAG, "fileSize failed (%d)", (int)microSDexp.lastError());
    return;
  }
  ESP_LOGI(TAG, "HELLO.TXT is %u bytes", (unsigned)size);

  // An empty file is a valid answer, not an error: open it, read nothing,
  // close it. Guarding this case keeps the drain loop honest.
  if (size == 0) {
    ESP_LOGI(TAG, "file is empty; nothing to read");
    return;
  }

  if (!microSDexp.openRead("HELLO.TXT")) {
    ESP_LOGE(TAG, "openRead failed (%d)", (int)microSDexp.lastError());
    return;
  }

  uint8_t buf[kReadBlock];
  uint32_t remaining = size;
  uint32_t total = 0;
  while (remaining > 0) {
    size_t want = remaining > sizeof(buf) ? sizeof(buf) : remaining;
    size_t got = microSDexp.read(buf, want);
    if (got == 0) {
      // End of file before the announced size is a real fault (card removed,
      // file changed under us, bus error). Report it rather than looping.
      ESP_LOGE(TAG, "short read with %u bytes outstanding (%d)",
               (unsigned)remaining, (int)microSDexp.lastError());
      break;
    }
    remaining -= got;
    total += got;
  }
  microSDexp.close();

  ESP_LOGI(TAG, "read %u bytes (%s)", (unsigned)total,
           remaining == 0 ? "PASS" : "FAIL");
}
