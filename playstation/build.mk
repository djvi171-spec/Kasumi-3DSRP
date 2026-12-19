# Keep the 3DSRP socket shims, decoder symbols and app.h local to Remote Play.
CHIAKI := $(TOPDIR)/build-chiaki/chiaki-ng
CHI_BUILD := $(CHIAKI)/build-3ds
RP := $(TOPDIR)/playstation
RP_LIBS := $(CHI_BUILD)/lib/libchiaki.a $(CHI_BUILD)/third-party/nanopb/libprotobuf-nanopb.a \
           $(CHI_BUILD)/third-party/libjerasure.a $(CHI_BUILD)/third-party/libgf_complete.a
RP_CFLAGS := -g -Wall -Werror -O2 -mword-relocations -ffunction-sections -fdata-sections $(ARCH) \
             -D__3DS__ -DCHIAKI_LIB_ENABLE_MBEDTLS -DN3DS_GPU_BILINEAR \
             -I$(RP)/include -I$(TOPDIR)/include -I$(PORTLIBS)/include -I$(CTRULIB)/include \
             -I$(CHIAKI)/lib/include -I$(CHI_BUILD)/lib/include -I$(CHI_BUILD)/lib/protobuf \
             -I$(CHIAKI)/third-party/nanopb -include $(CHIAKI)/lib/src/3ds_compat.h \
             -include $(RP)/include/mvd_namespace.h
RP_OBJECTS := rp_remote_play.o $(patsubst %.c,rp_%.o,$(notdir $(wildcard $(RP)/source/*.c)))
