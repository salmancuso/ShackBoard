# pngle (MIT, (c) kikuchan): streaming PNG decoder. Its bundled miniz is not
# vendored: the ESP32-S3 ROM already provides tinfl_decompress, and ESP-IDF's
# esp_rom component supplies the matching miniz.h.
idf_component_register(SRCS "pngle.c" INCLUDE_DIRS "." REQUIRES esp_rom)
target_compile_definitions(${COMPONENT_LIB} PRIVATE PNGLE_NO_GAMMA_CORRECTION)
