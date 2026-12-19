/* Shared app-level declarations: paths, config, progress markers. */
#ifndef N3DSRP_APP_H
#define N3DSRP_APP_H

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Share saved consoles and settings with the direct 3DSRP client. */
#ifndef RP_ROOT
#define RP_ROOT    "sdmc:/3ds/n3ds-remoteplay/"
#endif
#define RP_CONSOLE_IP "192.168.0.21"
#define RP_CONSOLE_ID "020000000001"
#define RP_CONSOLE_NAME "PS5-Example"
#ifndef RP_ATTEMPT_MS
#define RP_ATTEMPT_MS 0u /* No app-imposed live-session deadline by default. */
#endif
#define RP_CONSOLES_FILE RP_ROOT "consoles.bin"

/* Preserve the proven 360p/recorded480p envelope. The only larger shape
 * admitted is the exact hardware-accepted 960x540 / coded960x544 probe format.
 * 720p remains refused before any MVD call. */
#define RP_ENV_MAX_MBS_DEFAULT   1700u
#define RP_ENV_MAX_DPB_DEFAULT   (6u * 1024u * 1024u)
#define RP_ENV_MAX_LEVEL_DEFAULT 31u
#define RP_ENV_540_MAX_MBS       2040u
#define RP_ENV_540_MAX_DPB       7050240u
#define RP_ENV_540_MAX_LEVEL     32u

/* Decodes a PSN account id as typed on the 3DS or as written in chiaki's own
 * config: 12-character Base64 or 16 hex characters. */
bool cfg_decode_account(const char *text, uint8_t out[8]);

#endif
