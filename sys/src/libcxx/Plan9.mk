LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)

LOCAL_MODULE := libcxx
LOCAL_TARGET := userspace

LOCAL_SRC_FILES :=  \
    src/new.cc      \
    src/string.cc   \
    src/cxa_virtual.cc \
    src/verbose_abort.cc 

LOCAL_OBJ_DIR := $(BUILD_DIR)/obj/libcxx

LOCAL_STATIC_LIBRARIES := lib10c

LOCAL_CXXFLAGS :=   $(BOOT64_USER_CXXFLAGS) \
                    -D_LIBCPP_BUILDING_LIBRARY

LOCAL_EXPORT_C_INCLUDE_DIRS := 	$(LOCAL_PATH)/include/c++/v1

include $(BUILD_STATIC_LIBRARY)
