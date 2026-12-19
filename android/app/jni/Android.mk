# Meritous for Android: SDL2, SDL2_image, SDL2_mixer (with libxmp for the
# tracker music) and the game itself, all built from source with ndk-build.
JNI_ROOT := $(call my-dir)
DEPS := $(JNI_ROOT)/../../deps

# SDL2_mixer: WAV + tracker modules (libxmp) are all the game needs
SUPPORT_WAV := true
SUPPORT_MOD_XMP := true
SUPPORT_WAVPACK := false
SUPPORT_FLAC_DRFLAC := false
SUPPORT_FLAC_LIBFLAC := false
SUPPORT_OGG_STB := false
SUPPORT_OGG := false
SUPPORT_MP3_MINIMP3 := false
SUPPORT_MP3_MPG123 := false
SUPPORT_GME := false
SUPPORT_MID_TIMIDITY := false

# SDL2_image: PNG through the built-in stb_image
USE_STBIMAGE := true
SUPPORT_AVIF := false
SUPPORT_JPG := false
SUPPORT_JXL := false
SUPPORT_PNG := false
SUPPORT_WEBP := false

include $(DEPS)/SDL2-2.32.10/Android.mk
include $(DEPS)/SDL2_image-2.8.12/Android.mk
include $(DEPS)/SDL2_mixer-2.8.2/Android.mk
include $(JNI_ROOT)/src/Android.mk
