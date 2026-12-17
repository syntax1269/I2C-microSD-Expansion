#ifndef MICROSDEXP_INTERNAL_H
#define MICROSDEXP_INTERNAL_H
// Wire command constants and internal helpers. Shared with the host ports;
// the public header intentionally does not expose these numbers.

#include <stddef.h>
#include <stdint.h>

#define CMD_FILENAME     0x01
#define CMD_WRITE_FILE   0x02
#define CMD_READ_FILE    0x03
#define CMD_APPEND_FILE  0x04
#define CMD_FILE_SIZE    0x05
#define CMD_FILE_EXISTS  0x06
#define CMD_IS_DIRECTORY 0x07
#define CMD_LIST_DIR     0x08
#define CMD_MAKE_DIR     0x09
#define CMD_REMOVE_DIR   0x0A
#define CMD_REMOVE_FILE  0x0B
#define CMD_CLOCK_SET    0x0E
#define CMD_CLOCK        0x0E
#define CMD_VERSION      0x0F

#define CMD_PA5_SET_MODE 0x10
#define CMD_PA5_CONTROL  0x11
#define CMD_PB2_SET_MODE 0x12
#define CMD_PB2_CONTROL  0x13
#define CMD_PB3_SET_MODE 0x14
#define CMD_PB3_CONTROL  0x15
#define CMD_I2C_SET_ADDR 0x16
#define CMD_TEMP_READ    0x17
#define CMD_ADC_READ_PA5 0x18
#define CMD_ADC_READ_PB3 0x19  // always 0xFF: no ADC read command for ID 3
#define CMD_SAVE_EEPROM  0x1A
#define CMD_MODULE_CLOCK 0x1B
#define CMD_PIN_STATE_READ 0x1C
#define CMD_PIN_MODE_READ  0x1E  // wire order: PA5, ID2, ID3, PA0, PA1, PA4
#define CMD_VOLUME_NAME    0x1F

#define CMD_STATUS         0x20
#define CMD_OPEN_WRITE     0x21
#define CMD_WRITE          0x22
#define CMD_READ           0x23
#define CMD_CLOSE_FLUSH    0x24
#define CMD_OPEN_READ      0x25
#define CMD_FORMAT         0x28  // 1 B mode: 0=auto, 1=force FAT, 2=force exFAT
#define CMD_CARD_INFO      0x29
#define CMD_BITBANG_SET_MODE 0x2B
#define CMD_BITBANG_BUFFER   0x2C
#define CMD_BITBANG_EXECUTE  0x2D
#define CMD_BITBANG_CLEAR    0x2E
#define CMD_REBOOT           0x2F
#define CMD_CARD_PRESENT     0x39
#define CMD_SEEK             0x3C  // write: 8 B LE offset + 1 B origin (0 = start); STOP enqueues
#define CMD_TELL             0x3D  // read: 8 B LE cursor position
#define CMD_OPEN_RDWR        0x3E  // write: filename bytes; STOP enqueues OPEN (read/write, no truncate)
#define CMD_FILE_SIZE64      0x3F  // write: filename bytes; STOP enqueues query, then read 8 B LE
#define CMD_CAPABILITIES     0x45

#define CMD_PA0_SET_MODE 0x32
#define CMD_PA0_CONTROL  0x33
#define CMD_ADC_READ_PA4 0x34
#define CMD_PA1_SET_MODE 0x35
#define CMD_PA1_CONTROL  0x36
#define CMD_PA4_SET_MODE 0x37
#define CMD_PA4_CONTROL  0x38

#endif // MICROSDEXP_INTERNAL_H
