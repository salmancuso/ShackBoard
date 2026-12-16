// ShackBoard: puts screen.c on the panel.  (ADDED: new file, 2026-12-16)
#pragma once
#include <stdbool.h>

// Starts the screen task. Returns false if there is no room for its drawing buffer (1.2 MB of PSRAM),
// in which case main.c falls back to the plain splash.
bool screen_start(void);
