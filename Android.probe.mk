LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_CPP_EXTENSION := .cpp .cc
LOCAL_MODULE := AMLLoadProbe
LOCAL_SRC_FILES := src/aml_load_probe.cpp
LOCAL_C_INCLUDES := $(LOCAL_PATH)/AML
LOCAL_CPPFLAGS += -std=c++17 -O2 -fexceptions -frtti
LOCAL_LDLIBS += -llog
include $(BUILD_SHARED_LIBRARY)
