// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Compares the equal-power width stage (pan table lookups) with the linear one.

#include "Panning.h"
#include <benchmark/benchmark.h>
#include <random>
#include <vector>
#include <algorithm>

class WidthFixture : public benchmark::Fixture {
public:
    void SetUp(const ::benchmark::State& state)
    {
        const auto size = static_cast<size_t>(state.range(0));
        std::mt19937 gen { 42 };
        std::uniform_real_distribution<float> dist { -1.0f, 1.0f };
        envelope.resize(size);
        left.resize(size);
        right.resize(size);
        std::generate(envelope.begin(), envelope.end(), [&]() { return dist(gen); });
        std::generate(left.begin(), left.end(), [&]() { return dist(gen); });
        std::generate(right.begin(), right.end(), [&]() { return dist(gen); });
    }

    void TearDown(const ::benchmark::State& /* state */) {}

    std::vector<float> envelope;
    std::vector<float> left;
    std::vector<float> right;
};

BENCHMARK_DEFINE_F(WidthFixture, EqualPower)(benchmark::State& state)
{
    for (auto _ : state) {
        sfz::width(envelope, absl::MakeSpan(left), absl::MakeSpan(right));
        benchmark::DoNotOptimize(left.data());
        benchmark::DoNotOptimize(right.data());
    }
    state.SetItemsProcessed(state.iterations() * state.range(0));
}

BENCHMARK_DEFINE_F(WidthFixture, Linear)(benchmark::State& state)
{
    for (auto _ : state) {
        sfz::widthLinear(envelope, absl::MakeSpan(left), absl::MakeSpan(right));
        benchmark::DoNotOptimize(left.data());
        benchmark::DoNotOptimize(right.data());
    }
    state.SetItemsProcessed(state.iterations() * state.range(0));
}

BENCHMARK_REGISTER_F(WidthFixture, EqualPower)->RangeMultiplier(4)->Range(1 << 6, 1 << 12);
BENCHMARK_REGISTER_F(WidthFixture, Linear)->RangeMultiplier(4)->Range(1 << 6, 1 << 12);
BENCHMARK_MAIN();
