#ifndef I2C_MICROSD_EXPANSION_DETAIL_FILE_H
#define I2C_MICROSD_EXPANSION_DETAIL_FILE_H
// detail/MicroSDExpFile.h — private layout of the C-style file handle.
//
// This header is not part of the public API. A sketch gets a MicroSDExpFile*
// from openFile() and passes it back to fileWrite()/fileRead()/fileSync()/
// fileClose(); it never reads or writes the fields. The layout, the field
// order and the size may change in any release. Use isOpen(), lastError() and
// length() for a read-only view, or the I2CmicroSD calls for everything else.
//
// The handle lives inside its I2CmicroSD instance (or in the shared slot in
// I2CMICROSD_GLOBAL_STATE builds), so the library never allocates on the heap.
// One handle per instance: openFile() fills it, the next successful open on
// that instance rebinds it to the new file, and a failed open marks it closed.

#include <stdint.h>

class I2CmicroSD;

struct MicroSDExpFile {
  // ---- Read-only view (safe for sketches) ----
  bool isOpen() const { return open_ != 0; }
  // Module error code of the last file*() call on this handle (0 = none).
  uint8_t lastError() const { return error_; }
  // Bytes moved through this handle since it was bound: accepted writes plus
  // received reads. 32-bit, so it does not wrap inside a card-sized file.
  uint32_t length() const { return len_; }

  // ---- Library use only ----
  void reset();
  void bind(I2CmicroSD *owner, uint8_t mode);
  void markClosed() { open_ = 0; }
  void setError(uint8_t e) { error_ = e; }
  void addLength(uint32_t n) { len_ += n; }
  I2CmicroSD *owner() const { return owner_; }
  uint8_t mode() const { return mode_; }

 private:
  friend class I2CmicroSD;
  uint8_t open_;      // 1 while a file is open through this handle
  uint8_t error_;     // module error code of the last file*() call
  uint8_t mode_;      // 0 = "r", 1 = "w", 2 = "a"
  uint32_t len_;      // bytes moved through this handle
  I2CmicroSD *owner_; // instance bound by openFile()
};

#endif  // I2C_MICROSD_EXPANSION_DETAIL_FILE_H
