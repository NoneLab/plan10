# Plan 9 module: tests/amd64
# Loaded by the root build; paths are relative to the repository root.
# Module declarations, object lists, and owned targets live here.

# Track ABI test headers, including generated dependencies.
# Compile-time native ABI test uses the same declarative object rules.
# Plan 9 source-owned module definitions (Plan9.mk-style, GNU Make backend).
# Parsed by GNU Make; not compatible with AOSP build/core or Kati.
LOCAL_PATH := $(call my-dir)

# pc64-abi-test
include $(CLEAR_VARS)
LOCAL_MODULE := pc64-abi-test
LOCAL_OBJ_DIR := $(BUILD_DIR)/obj
LOCAL_SRC_FILES := \
    abi.c
LOCAL_CFLAGS := $(ARCH_CFLAGS) $(ARCH_CPPFLAGS)
include $(BUILD_OBJECTS)

abi-check: $(BUILD_DIR)/obj/abi.o
	@echo "AMD64 ABI compile-time checks: PASS"

# Native pc64 execution/format tests
# On-disk 6.out decoding is checked against native and malformed headers.
$(BUILD_DIR)/tests/exec64: tests/amd64/exec64.c sys/src/9/pc64/exec64.c
	@mkdir -p "$(dir $@)"
	$(CLANG) -std=gnu11 -O2 -Isys/include -Iamd64/include -Isys/src/9/pc64 $^ -o "$@"

.PHONY: exec64-check
exec64-check: $(BUILD_DIR)/tests/exec64
	$(BUILD_DIR)/tests/exec64

check: exec64-check

# Host tests use the same implementation files with a substitute physical
# page allocator; they never run privileged CPU instructions from userspace.
HOST_TEST_FLAGS := \
    -std=gnu11 \
    -O2 \
    -ffreestanding \
    -fno-builtin \
    -fno-stack-protector \
    -fno-pic \
    -mno-red-zone \
    -Wno-comment \
    -no-pie \
    $(ARCH_INCLUDES)

$(BUILD_DIR)/tests/mmu: tests/amd64/mmu.c sys/src/9/pc64/mmu.c
	@mkdir -p "$(dir $@)"
	$(CLANG) $(HOST_TEST_FLAGS) $^ -o "$@"

$(BUILD_DIR)/tests/label: tests/amd64/label.c sys/src/9/pc64/lowlevel.S
	@mkdir -p "$(dir $@)"
	$(CLANG) $(HOST_TEST_FLAGS) $^ -o "$@"

$(BUILD_DIR)/tests/atomic: tests/amd64/atomic.c sys/src/9/pc64/atomic.S
	@mkdir -p "$(dir $@)"
	$(CLANG) -std=gnu11 -O2 -no-pie $^ -o "$@"

boot-entry-check: $(BUILD_DIR)/obj/pc64/entry.o
	$(PYTHON) tests/amd64/boot_entry.py "$<"

machine-unit-tests: $(BUILD_DIR)/tests/mmu $(BUILD_DIR)/tests/label $(BUILD_DIR)/tests/atomic
	$(BUILD_DIR)/tests/mmu
	$(BUILD_DIR)/tests/label
	$(BUILD_DIR)/tests/atomic
	@echo "MMU, Label and atomic CPU ABI tests: PASS"

# Host-only format tests do not embed a placeholder executable.
.PHONY: boot6-format-check
boot6-format-check:
	$(PYTHON) tests/amd64/boot6_pipeline.py

check: boot6-format-check

# User syscall entry and return ABI
.PHONY: user-abi-check
user-abi-check: $(USER_SYSCALL_OBJ) $(BUILD_DIR)/obj/pc64/useriret.o $(BUILD_DIR)/obj/pc64/syscall64.o $(BUILD_DIR)/obj/abi.o
	$(PYTHON) tests/amd64/user_abi.py \
		"$(USER_SYSCALL_OBJ)" \
		"$(BUILD_DIR)/obj/pc64/useriret.o" \
		"$(BUILD_DIR)/obj/pc64/syscall64.o"

# Native VM regression executable. Build here, run inside the guest.
.PHONY: vm-native-build
vm-native-build: $(BUILD_DIR)/tests/vm-native.6.out

$(BUILD_DIR)/tests/vm-native.o: tests/amd64/vm_native.c sys/src/libc/9syscall/sys.h sys/src/libc/9syscall/vm.h sys/src/libc/amd64/syscall.h
	@mkdir -p "$(dir $@)"
	$(CLANG) $(BOOT64_USER_COMMON_FLAGS) -std=gnu11 -c "$<" -o "$@"

$(BUILD_DIR)/tests/vm-native.elf: $(BUILD_DIR)/tests/vm-native.o sys/src/libc/amd64/crt0.S sys/src/libc/amd64/syscall.S sys/src/9/pc64/boot6.ld
	$(CLANG) --target=$(TARGET_TRIPLE) -c sys/src/libc/amd64/crt0.S -o $(BUILD_DIR)/tests/vm-native-crt0.o
	$(CLANG) --target=$(TARGET_TRIPLE) -c sys/src/libc/amd64/syscall.S -o $(BUILD_DIR)/tests/vm-native-syscall.o
	$(LLD) -m elf_x86_64 -nostdlib -z max-page-size=0x1000 --build-id=none -T sys/src/9/pc64/boot6.ld $(BUILD_DIR)/tests/vm-native-crt0.o $< $(BUILD_DIR)/tests/vm-native-syscall.o -o "$@"

$(BUILD_DIR)/tests/vm-native.6.out: $(BUILD_DIR)/tests/vm-native.elf tools/pc64/elf26out.py
	$(PYTHON) tools/pc64/elf26out.py "$<" "$@"

# OpenBSD allocator integration test (native guest, not host libc).
include $(CLEAR_VARS)
LOCAL_MODULE := vm-malloc
LOCAL_TARGET := userspace
LOCAL_SRC_FILES := vm_malloc.c
LOCAL_OBJ_DIR := $(BUILD_DIR)/obj/vm-malloc
LOCAL_CFLAGS := $(BOOT64_USER_CFLAGS) -nostdlibinc
LOCAL_CRT := crt0-lib10c-amd64
LOCAL_SYSTEM_STATIC_LIBRARIES := lib10c
ifeq ($(VM_MALLOC_TEST),1)
LOCAL_INSTALL_IMAGE := kfs
LOCAL_INSTALL_PATH := /bin
endif
include $(BUILD_USER_EXECUTABLE)

.PHONY: vm-malloc-build
vm-malloc-build: $(LOCAL_BUILT_MODULE)

# Dynamic VM map guest regression.
include $(CLEAR_VARS)
LOCAL_MODULE := vm-map
LOCAL_TARGET := userspace
LOCAL_SRC_FILES := vm_map.c
LOCAL_OBJ_DIR := $(BUILD_DIR)/obj/vm-map
LOCAL_CFLAGS := $(BOOT64_USER_COMMON_FLAGS) -std=gnu11
LOCAL_CRT := crt0-amd64
LOCAL_OBJECT_LIBRARIES := amd64-syscall
LOCAL_SYSTEM_STATIC_LIBRARIES :=
ifeq ($(VM_MAP_TEST),1)
LOCAL_INSTALL_IMAGE := kfs
LOCAL_INSTALL_PATH := /bin
endif
include $(BUILD_USER_EXECUTABLE)

.PHONY: vm-map-build
vm-map-build: $(LOCAL_BUILT_MODULE)

# Host-only exercise of the ordered map's genuine kernel implementation.
$(BUILD_DIR)/tests/vmmap-host: tests/amd64/vmmap_host.c sys/src/9/port/vmmap.c sys/src/9/port/portdat.h sys/src/9/port/portfns.h
	@mkdir -p "$(dir $@)"
	$(CLANG) $(HOST_TEST_FLAGS) -Isys/src/9/pc64 tests/amd64/vmmap_host.c sys/src/9/port/vmmap.c -o "$@"

.PHONY: vmmap-check
vmmap-check: $(BUILD_DIR)/tests/vmmap-host
	$(BUILD_DIR)/tests/vmmap-host
	@echo "Dynamic VM map host test: PASS"

check: vmmap-check

# VM backing object guest regression.
include $(CLEAR_VARS)
LOCAL_MODULE := vm-object
LOCAL_TARGET := userspace
LOCAL_SRC_FILES := vm_object.c
LOCAL_OBJ_DIR := $(BUILD_DIR)/obj/vm-object
LOCAL_CFLAGS := $(BOOT64_USER_COMMON_FLAGS) -std=gnu11
LOCAL_CRT := crt0-amd64
LOCAL_OBJECT_LIBRARIES := amd64-syscall
LOCAL_SYSTEM_STATIC_LIBRARIES :=
ifeq ($(VM_OBJECT_TEST),1)
LOCAL_INSTALL_IMAGE := kfs
LOCAL_INSTALL_PATH := /bin
endif
include $(BUILD_USER_EXECUTABLE)

.PHONY: vm-object-build
vm-object-build: $(LOCAL_BUILT_MODULE)

# Test real object lifetime code with mock pages and kernel allocation.
$(BUILD_DIR)/tests/vmobject-host: tests/amd64/vmobject_host.c sys/src/9/port/vmobject.c sys/src/9/port/vmpager.c sys/src/9/port/portdat.h sys/src/9/port/portfns.h
	@mkdir -p "$(dir $@)"
	$(CLANG) $(HOST_TEST_FLAGS) -Isys/src/9/pc64 -Dmalloc=testmalloc -Dfree=testfree tests/amd64/vmobject_host.c sys/src/9/port/vmobject.c sys/src/9/port/vmpager.c -o "$@"

.PHONY: vmobject-check
vmobject-check: $(BUILD_DIR)/tests/vmobject-host
	$(BUILD_DIR)/tests/vmobject-host
	@echo "VM object host test: PASS"

check: vmobject-check

# POSIX FD, directory, and clock regression (run inside the guest).
include $(CLEAR_VARS)
LOCAL_MODULE := posix-io
LOCAL_TARGET := userspace
LOCAL_SRC_FILES := lib10c_posix_io.c
LOCAL_OBJ_DIR := $(BUILD_DIR)/obj/posix-io
LOCAL_CFLAGS := $(BOOT64_USER_CFLAGS) -nostdlibinc
LOCAL_CRT := crt0-lib10c-amd64
LOCAL_SYSTEM_STATIC_LIBRARIES := lib10c
ifeq ($(POSIX_IO_TEST),1)
LOCAL_INSTALL_IMAGE := kfs
LOCAL_INSTALL_PATH := /bin
endif
include $(BUILD_USER_EXECUTABLE)

.PHONY: posix-io-build
posix-io-build: $(LOCAL_BUILT_MODULE)

# Exec/environment regression; also works without the ksh module.
include $(CLEAR_VARS)
LOCAL_MODULE := posix-exec
LOCAL_TARGET := userspace
LOCAL_SRC_FILES := lib10c_posix_exec.c
LOCAL_OBJ_DIR := $(BUILD_DIR)/obj/posix-exec
LOCAL_CFLAGS := $(BOOT64_USER_CFLAGS) -nostdlibinc
LOCAL_CRT := crt0-lib10c-amd64
LOCAL_SYSTEM_STATIC_LIBRARIES := lib10c
ifeq ($(POSIX_EXEC_TEST),1)
LOCAL_INSTALL_IMAGE := kfs
LOCAL_INSTALL_PATH := /bin
endif
include $(BUILD_USER_EXECUTABLE)

.PHONY: posix-exec-build
posix-exec-build: $(LOCAL_BUILT_MODULE)

# POSIX signal disposition/mask regression (Phase 3.1).
include $(CLEAR_VARS)
LOCAL_MODULE := posix-signal
LOCAL_TARGET := userspace
LOCAL_SRC_FILES := lib10c_posix_signal.c
LOCAL_OBJ_DIR := $(BUILD_DIR)/obj/posix-signal
LOCAL_CFLAGS := $(BOOT64_USER_CFLAGS) -nostdlibinc
LOCAL_CRT := crt0-lib10c-amd64
LOCAL_SYSTEM_STATIC_LIBRARIES := lib10c
ifeq ($(POSIX_SIGNAL_TEST),1)
LOCAL_INSTALL_IMAGE := kfs
LOCAL_INSTALL_PATH := /bin
endif
include $(BUILD_USER_EXECUTABLE)

.PHONY: posix-signal-build
posix-signal-build: $(LOCAL_BUILT_MODULE)

$(BUILD_DIR)/tests/posixsignal-host: tests/amd64/posixsignal_host.c sys/src/9/port/posixgroup.c sys/src/9/port/posixsignal.c sys/src/9/pc64/sigframe64.c sys/src/9/port/portdat.h sys/src/libc/9syscall/posixsignal.h sys/src/9/pc64/fpcontext.h
	@mkdir -p "$(dir $@)"
	$(CLANG) $(HOST_TEST_FLAGS) tests/amd64/posixsignal_host.c sys/src/9/port/posixgroup.c sys/src/9/port/posixsignal.c sys/src/9/pc64/sigframe64.c -o "$@"

.PHONY: posixsignal-check
posixsignal-check: $(BUILD_DIR)/tests/posixsignal-host
	$(BUILD_DIR)/tests/posixsignal-host
	@echo "POSIX signal state/delivery host test: PASS"

check: posixsignal-check

# POSIX signal posting, delivery and return regression (Phase 3.2).
include $(CLEAR_VARS)
LOCAL_MODULE := posix-delivery
LOCAL_TARGET := userspace
LOCAL_SRC_FILES := lib10c_posix_delivery.c
LOCAL_OBJ_DIR := $(BUILD_DIR)/obj/posix-delivery
LOCAL_CFLAGS := $(BOOT64_USER_CFLAGS) -nostdlibinc
LOCAL_CRT := crt0-lib10c-amd64
LOCAL_SYSTEM_STATIC_LIBRARIES := lib10c
ifeq ($(POSIX_DELIVERY_TEST),1)
LOCAL_INSTALL_IMAGE := kfs
LOCAL_INSTALL_PATH := /bin
endif
include $(BUILD_USER_EXECUTABLE)

.PHONY: posix-delivery-build
posix-delivery-build: $(LOCAL_BUILT_MODULE)

# POSIX child notification, suspend and wait regression (Phase 3.3).
include $(CLEAR_VARS)
LOCAL_MODULE := posix-sigwait
LOCAL_TARGET := userspace
LOCAL_SRC_FILES := lib10c_posix_sigwait.c
LOCAL_OBJ_DIR := $(BUILD_DIR)/obj/posix-sigwait
LOCAL_CFLAGS := $(BOOT64_USER_CFLAGS) -nostdlibinc
LOCAL_CRT := crt0-lib10c-amd64
LOCAL_SYSTEM_STATIC_LIBRARIES := lib10c
ifeq ($(POSIX_SIGWAIT_TEST),1)
LOCAL_INSTALL_IMAGE := kfs
LOCAL_INSTALL_PATH := /bin
endif
include $(BUILD_USER_EXECUTABLE)

.PHONY: posix-sigwait-build
posix-sigwait-build: $(LOCAL_BUILT_MODULE)

# POSIX alarm regression (Phase 3.4).
include $(CLEAR_VARS)
LOCAL_MODULE := posix-alarm
LOCAL_TARGET := userspace
LOCAL_SRC_FILES := lib10c_posix_alarm.c
LOCAL_OBJ_DIR := $(BUILD_DIR)/obj/posix-alarm
LOCAL_CFLAGS := $(BOOT64_USER_CFLAGS) -nostdlibinc
LOCAL_CRT := crt0-lib10c-amd64
LOCAL_SYSTEM_STATIC_LIBRARIES := lib10c
ifeq ($(POSIX_ALARM_TEST),1)
LOCAL_INSTALL_IMAGE := kfs
LOCAL_INSTALL_PATH := /bin
endif
include $(BUILD_USER_EXECUTABLE)

.PHONY: posix-alarm-build
posix-alarm-build: $(LOCAL_BUILT_MODULE)

# The harness includes alarm.c to drive its private worker deterministically.
$(BUILD_DIR)/tests/alarm-host: tests/amd64/alarm_host.c sys/src/9/port/alarm.c sys/src/9/port/portdat.h sys/src/libc/9syscall/posixsignal.h
	@mkdir -p "$(dir $@)"
	$(CLANG) $(HOST_TEST_FLAGS) tests/amd64/alarm_host.c -o "$@"

.PHONY: alarm-check
alarm-check: $(BUILD_DIR)/tests/alarm-host
	$(BUILD_DIR)/tests/alarm-host
	@echo "Native/POSIX alarm queue host test: PASS"

check: alarm-check

# POSIX identity / credential policy and resource accounting (Phase 4).
include $(CLEAR_VARS)
LOCAL_MODULE := posix-identity
LOCAL_TARGET := userspace
LOCAL_SRC_FILES := lib10c_posix_identity.c
LOCAL_OBJ_DIR := $(BUILD_DIR)/obj/posix-identity
LOCAL_CFLAGS := $(BOOT64_USER_CFLAGS) -nostdlibinc
LOCAL_CRT := crt0-lib10c-amd64
LOCAL_SYSTEM_STATIC_LIBRARIES := lib10c
ifeq ($(POSIX_IDENTITY_TEST),1)
LOCAL_INSTALL_IMAGE := kfs
LOCAL_INSTALL_PATH := /bin
endif
include $(BUILD_USER_EXECUTABLE)

.PHONY: posix-identity-build
posix-identity-build: $(LOCAL_BUILT_MODULE)

include $(CLEAR_VARS)
LOCAL_MODULE := posix-resource
LOCAL_TARGET := userspace
LOCAL_SRC_FILES := lib10c_posix_resource.c
LOCAL_OBJ_DIR := $(BUILD_DIR)/obj/posix-resource
LOCAL_CFLAGS := $(BOOT64_USER_CFLAGS) -nostdlibinc
LOCAL_CRT := crt0-lib10c-amd64
LOCAL_SYSTEM_STATIC_LIBRARIES := lib10c
ifeq ($(POSIX_RESOURCE_TEST),1)
LOCAL_INSTALL_IMAGE := kfs
LOCAL_INSTALL_PATH := /bin
endif
include $(BUILD_USER_EXECUTABLE)

.PHONY: posix-resource-build
posix-resource-build: $(LOCAL_BUILT_MODULE)

$(BUILD_DIR)/tests/posixidmap-host: tests/amd64/posixidmap_host.c sys/src/lib10c/src/native_idmap.h
	@mkdir -p "$(dir $@)"
	$(CLANG) -std=c11 -O2 -Wall -Wextra "$<" -o "$@"

$(BUILD_DIR)/tests/posixresource-host: tests/amd64/posixresource_host.c sys/src/9/port/posixresource.c sys/src/9/port/portdat.h sys/src/libc/9syscall/posixresource.h
	@mkdir -p "$(dir $@)"
	$(CLANG) $(HOST_TEST_FLAGS) "$<" -o "$@"

.PHONY: posixidentity-check posixresource-check
posixidentity-check: $(BUILD_DIR)/tests/posixidmap-host
	$(BUILD_DIR)/tests/posixidmap-host

posixresource-check: $(BUILD_DIR)/tests/posixresource-host
	$(BUILD_DIR)/tests/posixresource-host
	@echo "POSIX resource host test: PASS"

check: posixidentity-check posixresource-check

# POSIX process group regression (Phase 5.1).
include $(CLEAR_VARS)
LOCAL_MODULE := posix-group
LOCAL_TARGET := userspace
LOCAL_SRC_FILES := lib10c_posix_group.c
LOCAL_OBJ_DIR := $(BUILD_DIR)/obj/posix-group
LOCAL_CFLAGS := $(BOOT64_USER_CFLAGS) -nostdlibinc
LOCAL_CRT := crt0-lib10c-amd64
LOCAL_SYSTEM_STATIC_LIBRARIES := lib10c
ifeq ($(POSIX_GROUP_TEST),1)
LOCAL_INSTALL_IMAGE := kfs
LOCAL_INSTALL_PATH := /bin
endif
include $(BUILD_USER_EXECUTABLE)

.PHONY: posix-group-build
posix-group-build: $(LOCAL_BUILT_MODULE)

# POSIX stopped-child and continuation regression.
include $(CLEAR_VARS)
LOCAL_MODULE := posix-job
LOCAL_TARGET := userspace
LOCAL_SRC_FILES := lib10c_posix_job.c
LOCAL_OBJ_DIR := $(BUILD_DIR)/obj/posix-job
LOCAL_CFLAGS := $(BOOT64_USER_CFLAGS) -nostdlibinc
LOCAL_CRT := crt0-lib10c-amd64
LOCAL_SYSTEM_STATIC_LIBRARIES := lib10c
ifeq ($(POSIX_JOB_TEST),1)
LOCAL_INSTALL_IMAGE := kfs
LOCAL_INSTALL_PATH := /bin
endif
include $(BUILD_USER_EXECUTABLE)

.PHONY: posix-job-build
posix-job-build: $(LOCAL_BUILT_MODULE)

# POSIX local terminal and foreground group regression.
include $(CLEAR_VARS)
LOCAL_MODULE := posix-tty
LOCAL_TARGET := userspace
LOCAL_SRC_FILES := lib10c_posix_tty.c
LOCAL_OBJ_DIR := $(BUILD_DIR)/obj/posix-tty
LOCAL_CFLAGS := $(BOOT64_USER_CFLAGS) -nostdlibinc
LOCAL_CRT := crt0-lib10c-amd64
LOCAL_SYSTEM_STATIC_LIBRARIES := lib10c
ifeq ($(POSIX_TTY_TEST),1)
LOCAL_INSTALL_IMAGE := kfs
LOCAL_INSTALL_PATH := /bin
endif
include $(BUILD_USER_EXECUTABLE)

.PHONY: posix-tty-build
posix-tty-build: $(LOCAL_BUILT_MODULE)

$(BUILD_DIR)/tests/posixtty-host: tests/amd64/posixtty_host.c sys/src/9/port/posixtty.c sys/src/libc/9syscall/posixtty.h sys/src/9/port/portdat.h
	@mkdir -p "$(dir $@)"
	$(CLANG) $(HOST_TEST_FLAGS) -ffunction-sections -fdata-sections -Wl,--gc-sections "$<" -o "$@"

.PHONY: posixtty-check
posixtty-check: $(BUILD_DIR)/tests/posixtty-host
	$(BUILD_DIR)/tests/posixtty-host
	@echo "POSIX terminal line discipline host test: PASS"

check: posixtty-check
