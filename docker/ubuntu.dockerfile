FROM ubuntu:26.04 AS base
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        ca-certificates \
        cmake \
        g++ \
        git \
        ninja-build \
        pkg-config \
    && rm -rf /var/lib/apt/lists/*

FROM base AS ci
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        libabsl-dev \
        libcatch2-dev \
        libcxxopts-dev \
        libjack-jackd2-dev \
        libpugixml-dev \
        libsimde-dev \
        libsndfile1-dev \
        libwavpack-dev \
    && rm -rf /var/lib/apt/lists/*

FROM ci AS packaging
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        debhelper \
        dpkg-dev \
        fakeroot \
    && rm -rf /var/lib/apt/lists/*
