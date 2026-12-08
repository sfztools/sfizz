#
# A build file to help using sfizz with the VCV Rack SDK
# ------------------------------------------------------
# Delegates compilation and dependency bundling to CMake.
#
# Usage in plugin Makefile:
#   include dep/sfizz/rack.mk
#   CFLAGS += $(SFIZZ_C_FLAGS)
#   CXXFLAGS += $(SFIZZ_CXX_FLAGS)
#   LDFLAGS += $(SFIZZ_LINK_FLAGS)
#   $(TARGET): $(SFIZZ_TARGET)

ifndef RACK_DIR
$(error sfizz: We are not invoked from the Rack SDK)
endif

SFIZZ_DIR := $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))
SFIZZ_RACK_PLUGIN_DIR ?= .
ifneq ($(shell test -f "$(SFIZZ_RACK_PLUGIN_DIR)/plugin.json" && echo 1),1)
$(error sfizz: This is not a Rack plugin directory)
endif
SFIZZ_BUILD_DIR ?= $(SFIZZ_RACK_PLUGIN_DIR)/build/sfizz

include $(SFIZZ_DIR)/cmake/MakefileShim.mk

SFIZZ_LINK_FLAGS := $(SFIZZ_BASE_LINK_FLAGS)
