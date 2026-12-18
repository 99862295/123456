TARGET := iphone:clang:latest:15.0
ARCHS := arm64 arm64e
INSTALL_TARGET_PROCESSES = WeChat

include $(THEOS)/makefiles/common.mk

TWEAK_NAME = WXGate
WXGate_FILES = WXGate.c
WXGate_FRAMEWORKS = Foundation UIKit
WXGate_CFLAGS = -Wno-deprecated-declarations -Wno-incompatible-library-redeclaration

include $(THEOS_MAKE_PATH)/tweak.mk