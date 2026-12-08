#
# A build file to help using sfizz with the DISTRHO Plugin Framework (DPF)
# ------------------------------------------------------------------------
# Delegates compilation and dependency bundling to CMake.
#
# Usage:
#   1. Top-level Makefile:
#        include <path-to-sfizz>/dpf.mk
#        libs: sfizz-lib
#        clean: sfizz-clean
#   2. Plugin Makefile (after Makefile.plugins.mk):
#        include <path-to-sfizz>/dpf.mk
#        BUILD_C_FLAGS += $(SFIZZ_C_FLAGS)
#        BUILD_CXX_FLAGS += $(SFIZZ_CXX_FLAGS)
#        LINK_FLAGS += $(SFIZZ_LINK_FLAGS)

SFIZZ_DIR := $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))
SFIZZ_BUILD_DIR ?= $(SFIZZ_DIR)/dpf-build
ifneq ($(strip $(PKG_CONFIG)),)
SFIZZ_PKG_CONFIG ?= $(PKG_CONFIG)
endif

include $(SFIZZ_DIR)/cmake/MakefileShim.mk

SFIZZ_LINK_FLAGS := $(SFIZZ_TARGET) $(SFIZZ_BASE_LINK_FLAGS)

sfizz-all: sfizz-lib

sfizz-lib: $(SFIZZ_TARGET)

sfizz-clean:
	rm -rf "$(SFIZZ_BUILD_DIR)"

.PHONY: sfizz-all sfizz-lib sfizz-clean
