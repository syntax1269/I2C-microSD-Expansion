// main.cpp — weak setup()/loop() stubs so the library alone can be built and
// linked in a library-only PlatformIO project (which otherwise has no main).
// Every sketch, including all examples/, defines its own strong setup() and
// loop(); a strong definition overrides these weak ones, so nothing is
// duplicated and a real sketch always wins. Part of the I²C microSD Expansion
// host library.
#include <Arduino.h>
#include <I2C_microSD_Expansion.h>

__attribute__((weak)) void setup() {
  // header linkage only (real flow in examples/ sketches).
}

__attribute__((weak)) void loop() {
}



