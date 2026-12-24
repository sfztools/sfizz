// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/utility/Handoff.h"
#include "Catch.h"
#include <atomic>
#include <memory>
#include <thread>

namespace {

struct Counted {
    Counted(int value, std::atomic<int>& alive) : value(value), alive(alive) { ++alive; }
    ~Counted() { --alive; }
    int value;
    std::atomic<int>& alive;
};

} // namespace

TEST_CASE("[Handoff] Only the last published object is taken")
{
    std::atomic<int> alive { 0 };
    sfz::Handoff<Counted> handoff;
    REQUIRE(handoff.take() == nullptr);

    handoff.publish(std::make_unique<Counted>(1, alive));
    handoff.publish(std::make_unique<Counted>(2, alive));
    REQUIRE(alive == 1);

    Counted* taken = handoff.take();
    REQUIRE(taken != nullptr);
    REQUIRE(taken->value == 2);
    REQUIRE(handoff.take() == nullptr);

    // Only the control thread deletes it
    handoff.giveBack(taken);
    REQUIRE(alive == 1);
    handoff.deleteReturned();
    REQUIRE(alive == 0);
}

TEST_CASE("[Handoff] The control thread withdraws what was not taken")
{
    std::atomic<int> alive { 0 };
    sfz::Handoff<Counted> handoff;
    REQUIRE(handoff.withdraw() == nullptr);

    handoff.publish(std::make_unique<Counted>(1, alive));
    std::unique_ptr<Counted> object = handoff.withdraw();
    REQUIRE(object);
    REQUIRE(object->value == 1);
    REQUIRE(handoff.take() == nullptr);
}

TEST_CASE("[Handoff] The destructor deletes the published and the returned objects")
{
    std::atomic<int> alive { 0 };
    {
        sfz::Handoff<Counted> handoff;
        handoff.publish(std::make_unique<Counted>(1, alive));
        handoff.giveBack(handoff.take());
        handoff.publish(std::make_unique<Counted>(2, alive));
        handoff.giveBack(handoff.take());
        handoff.publish(std::make_unique<Counted>(3, alive));
        // Publishing deleted the ones given back
        REQUIRE(alive == 1);
        handoff.giveBack(handoff.take());
        REQUIRE(alive == 1);
    }
    REQUIRE(alive == 0);
}

TEST_CASE("[Handoff] Objects go back and forth between two threads")
{
    constexpr int last = 20000;
    std::atomic<int> alive { 0 };
    std::atomic<bool> ordered { true };
    {
        sfz::Handoff<Counted> handoff;
        std::thread audio([&]() {
            Counted* current = nullptr;
            while (!current || current->value != last) {
                Counted* next = handoff.take();
                if (!next) {
                    std::this_thread::yield();
                    continue;
                }

                if (current) {
                    if (next->value <= current->value)
                        ordered = false;

                    handoff.giveBack(current);
                }
                current = next;
            }
            handoff.giveBack(current);
        });

        for (int i = 1; i <= last; ++i)
            handoff.publish(std::make_unique<Counted>(i, alive));

        audio.join();
    }
    REQUIRE(ordered);
    REQUIRE(alive == 0);
}
