#pragma once

/* Runs on the main thread with SOC and both screens owned by Kasumi.
 * BACK and ERROR return to the hub. EXIT means APT requested shutdown. */
enum { PLAYSTATION_BACK, PLAYSTATION_ERROR, PLAYSTATION_EXIT };
int playstation_run(void);
int playstation_open(void);
