#
# A build file to help using sfizz as a static library from GNU Make
# ------------------------------------------------------------------
# Delegates compilation and dependency bundling to CMake.

SFIZZ_DIR := $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))
SFIZZ_BUILD_DIR ?= $(SFIZZ_DIR)/generic-build
ifneq ($(strip $(PKG_CONFIG)),)
SFIZZ_PKG_CONFIG ?= $(PKG_CONFIG)
endif

include $(SFIZZ_DIR)/cmake/MakefileShim.mk

SFIZZ_LINK_FLAGS ?= $(SFIZZ_BASE_LINK_FLAGS)

all: lib

lib: $(SFIZZ_TARGET)

clean:
	rm -rf "$(SFIZZ_BUILD_DIR)"

.PHONY: all lib clean
