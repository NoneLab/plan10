LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)

LOCAL_MODULE := ksh
LOCAL_TARGET := userspace

LOCAL_OBJ_DIR := $(BUILD_DIR)/obj/ksh

LOCAL_SRC_FILES := \
    alloc.c \
    c_ksh.c \
    c_sh.c \
    c_test.c \
    c_ulimit.c \
    edit.c \
    eval.c \
    exec.c \
    expr.c \
    history.c \
    io.c \
    jobs.c \
    lex.c \
    mail.c \
    main.c \
    misc.c \
    path.c \
    shf.c \
    syn.c \
    table.c \
    trap.c \
    tree.c \
    tty.c \
    var.c \
    version.c

LOCAL_C_INCLUDES := \
    $(LOCAL_PATH) \
    $(LOCAL_PATH)/../../lib10c/openbsd/gen

# Keep ksh within the current KFS host builder single-indirect limit.
LOCAL_CFLAGS := \
    $(BOOT64_USER_CFLAGS) \
    -Os \
    -DSMALL \
    -nostdlibinc \
    -std=gnu17

LOCAL_CRT := crt0-lib10c-amd64
LOCAL_SYSTEM_STATIC_LIBRARIES := lib10c

LOCAL_INSTALL_IMAGE := kfs
LOCAL_INSTALL_PATH := /bin

include $(BUILD_USER_EXECUTABLE)

.PHONY: ksh
ksh: $(LOCAL_BUILT_MODULE)
