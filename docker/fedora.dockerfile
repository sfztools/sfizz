FROM fedora:45 AS base
RUN dnf install -y \
        ca-certificates \
        cmake \
        gcc-c++ \
        git \
        ninja-build \
        pkgconf-pkg-config \
    && dnf clean all

FROM base AS ci
RUN dnf install -y \
        abseil-cpp-devel \
        catch2-devel \
        cxxopts-devel \
        libsndfile-devel \
        pipewire-jack-audio-connection-kit-devel \
        pugixml-devel \
        simde-devel \
        wavpack-devel \
    && dnf clean all

FROM ci AS packaging
RUN dnf install -y \
        rpm-build \
        rpmdevtools \
    && dnf clean all
