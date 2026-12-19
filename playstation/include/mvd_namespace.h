#ifndef KASUMI_RP_MVD_NAMESPACE_H
#define KASUMI_RP_MVD_NAMESPACE_H

/* Force-include only for the PlayStation sources, before any libctru
 * declarations. 3DSRP's MVD driver includes its own handle and polling
 * logic. Keep Kasumi's other decoders linked to the SDK implementation. */
#define mvdstdHandle                rp_mvdstdHandle
#define mvdstdInit                  rp_mvdstdInit
#define mvdstdExit                  rp_mvdstdExit
#define mvdstdCalculateBufferSize   rp_mvdstdCalculateBufferSize
#define mvdstdGenerateDefaultConfig rp_mvdstdGenerateDefaultConfig
#define mvdstdConvertImage          rp_mvdstdConvertImage
#define mvdstdProcessVideoFrame     rp_mvdstdProcessVideoFrame
#define mvdstdRenderVideoFrame      rp_mvdstdRenderVideoFrame
#define MVDSTD_SetConfig            rp_MVDSTD_SetConfig
#define mvdstdSetupOutputBuffers    rp_mvdstdSetupOutputBuffers
#define mvdstdOverrideOutputBuffers rp_mvdstdOverrideOutputBuffers

#endif
