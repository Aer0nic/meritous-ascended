LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)

LOCAL_MODULE := main

GAME_SRC := $(LOCAL_PATH)/../../../../src
DEPS := $(LOCAL_PATH)/../../../deps

LOCAL_C_INCLUDES := $(DEPS)/SDL2-2.32.10/include \
                    $(DEPS)/SDL2_image-2.8.12/include \
                    $(DEPS)/SDL2_mixer-2.8.2/include \
                    $(GAME_SRC)

LOCAL_SRC_FILES := $(wildcard $(GAME_SRC)/*.c)

LOCAL_CFLAGS := -O2 -Wno-unused-but-set-variable -Wno-format-security -Wno-implicit-function-declaration

LOCAL_SHARED_LIBRARIES := SDL2 SDL2_image SDL2_mixer

LOCAL_LDLIBS := -lGLESv3 -lEGL -llog -landroid -lz -lm

include $(BUILD_SHARED_LIBRARY)
