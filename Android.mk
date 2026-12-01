LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_MODULE := UpgradedVehicles64
LOCAL_SRC_FILES := src/main.cpp src/vehicle_physics.cpp AML/mod/logger.cpp AML/mod/config.cpp
LOCAL_C_INCLUDES := $(LOCAL_PATH)/AML/include $(LOCAL_PATH)/aml-psdk
LOCAL_CPPFLAGS += -std=c++17 -O2 -fexceptions -frtti
LOCAL_LDLIBS += -llog -ldl
include $(BUILD_SHARED_LIBRARY)
