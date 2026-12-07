LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)

LOCAL_MODULE := libf
LOCAL_TARGET := userspace

LOCAL_SRC_FILES := \
    src/fileserver.cc

LOCAL_OBJ_DIR := $(BUILD_DIR)/obj/libf

LOCAL_STATIC_LIBRARIES := libcxx lib9c lib10c

LOCAL_CXXFLAGS := $(BOOT64_USER_CXXFLAGS) 

LOCAL_EXPORT_C_INCLUDE_DIRS := 	$(LOCAL_PATH)/include/

include $(BUILD_STATIC_LIBRARY)
