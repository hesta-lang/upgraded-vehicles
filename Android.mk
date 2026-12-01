LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_CPP_EXTENSION := .cpp .cc
LOCAL_MODULE := UpgradedVehicles
LOCAL_SRC_FILES := src/main.cpp src/vehicle_physics.cpp AML/mod/logger.cpp AML/mod/config.cpp
LOCAL_C_INCLUDES := $(LOCAL_PATH)/AML $(LOCAL_PATH)/aml-psdk
LOCAL_CFLAGS += -O2 -DNDEBUG
LOCAL_CPPFLAGS += -std=c++17 -O2 -fexceptions -frtti
LOCAL_LDLIBS += -llog -ldl
include $(BUILD_SHARED_LIBRARY)
