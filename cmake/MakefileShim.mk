# Shared GNU Make -> CMake delegation shim for generic.mk, dpf.mk, and rack.mk.
# Produces a self-contained static archive at $(SFIZZ_BUILD_DIR)/libsfizz.a.

ifndef SFIZZ_DIR
$(error sfizz: SFIZZ_DIR must be set before including MakefileShim.mk)
endif
ifndef SFIZZ_BUILD_DIR
$(error sfizz: SFIZZ_BUILD_DIR must be set before including MakefileShim.mk)
endif

SFIZZ_CMAKE ?= cmake
SFIZZ_PKG_CONFIG ?= pkg-config
SFIZZ_BUILD_TYPE ?= Release
SFIZZ_USE_SNDFILE ?= 0

SFIZZ_TARGET := $(SFIZZ_BUILD_DIR)/libsfizz.a
SFIZZ_C_FLAGS := -I$(SFIZZ_DIR)/src
SFIZZ_CXX_FLAGS := $(SFIZZ_C_FLAGS)
SFIZZ_BASE_LINK_FLAGS :=

SFIZZ_MACHINE := $(shell $(CC) -dumpmachine 2>/dev/null)
ifneq (,$(findstring linux,$(SFIZZ_MACHINE)))
SFIZZ_BASE_LINK_FLAGS += -pthread -lm
endif
ifneq (,$(findstring mingw,$(SFIZZ_MACHINE)))
SFIZZ_BASE_LINK_FLAGS += -ldbghelp
endif

ifeq ($(SFIZZ_USE_SNDFILE),1)
SFIZZ_SNDFILE_C_FLAGS ?= $(shell $(SFIZZ_PKG_CONFIG) --cflags sndfile)
SFIZZ_SNDFILE_CXX_FLAGS ?= $(SFIZZ_SNDFILE_C_FLAGS)
SFIZZ_SNDFILE_LINK_FLAGS ?= $(shell $(SFIZZ_PKG_CONFIG) --libs sndfile)
SFIZZ_C_FLAGS += $(SFIZZ_SNDFILE_C_FLAGS) -DSFIZZ_USE_SNDFILE=1
SFIZZ_CXX_FLAGS += $(SFIZZ_SNDFILE_CXX_FLAGS) -DSFIZZ_USE_SNDFILE=1
SFIZZ_BASE_LINK_FLAGS += $(SFIZZ_SNDFILE_LINK_FLAGS)
SFIZZ_CMAKE_SNDFILE := ON
else
SFIZZ_CMAKE_SNDFILE := OFF
endif

SFIZZ_CMAKE_BUILD_DIR := $(SFIZZ_BUILD_DIR)/cmake-build

# Force rebuild check on Phony delegate while keeping $(SFIZZ_TARGET) usable as a file prerequisite
.PHONY: _sfizz_cmake_force
$(SFIZZ_TARGET): _sfizz_cmake_force
	@mkdir -p "$(SFIZZ_CMAKE_BUILD_DIR)"
	@if [ ! -f "$(SFIZZ_CMAKE_BUILD_DIR)/CMakeCache.txt" ]; then \
		"$(SFIZZ_CMAKE)" -G "Unix Makefiles" \
			-S "$(SFIZZ_DIR)" \
			-B "$(SFIZZ_CMAKE_BUILD_DIR)" \
			-DCMAKE_BUILD_TYPE="$(SFIZZ_BUILD_TYPE)" \
			$(if $(filter-out default undefined,$(origin CC)),-DCMAKE_C_COMPILER="$(CC)") \
			$(if $(filter-out default undefined,$(origin CXX)),-DCMAKE_CXX_COMPILER="$(CXX)") \
			-DCMAKE_ARCHIVE_OUTPUT_DIRECTORY="$(abspath $(SFIZZ_BUILD_DIR))" \
			-DSFIZZ_SHARED=OFF \
			-DSFIZZ_STATIC=ON \
			-DSFIZZ_BUNDLED_STATIC=ON \
			-DSFIZZ_INSTALL=OFF \
			-DSFIZZ_JACK=OFF \
			-DSFIZZ_RENDER=OFF \
			-DSFIZZ_TESTS=OFF \
			-DSFIZZ_BENCHMARKS=OFF \
			-DSFIZZ_DEMOS=OFF \
			-DSFIZZ_DEVTOOLS=OFF \
			-DSFIZZ_USE_SNDFILE="$(SFIZZ_CMAKE_SNDFILE)" \
			$(SFIZZ_CMAKE_FLAGS); \
	fi
	+$(MAKE) -C "$(SFIZZ_CMAKE_BUILD_DIR)" sfizz_static
