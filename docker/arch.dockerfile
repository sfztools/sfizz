FROM archlinux:base AS base
RUN pacman -Syu --noconfirm \
        ca-certificates \
        cmake \
        gcc \
        gcc-libs \
        git \
        glibc \
        ninja \
        pkgconf \
    && rm -rf /var/cache/pacman/pkg/*

FROM base AS ci
RUN pacman -S --noconfirm \
        abseil-cpp \
        catch2 \
        cxxopts \
        jack2 \
        libsndfile \
        pugixml \
        simde \
        wavpack \
    && rm -rf /var/cache/pacman/pkg/*

FROM ci AS packaging
RUN pacman -S --noconfirm \
        base-devel \
    && rm -rf /var/cache/pacman/pkg/*
