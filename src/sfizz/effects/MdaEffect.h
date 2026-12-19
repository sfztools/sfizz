// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Effects.h"
#include "Opcode.h"
#include "absl/memory/memory.h"
#include "absl/strings/numbers.h"
#include <memory>

namespace sfz {
namespace fx {

    /**
     * @brief Generic wrapper for MDA DSP processors behind the Effect interface.
     *
     * Maps ARIA-style parameter CCs to MDA processor parameters using
     * `param_offset`: parameter `i` of the processor is controlled by
     * CC `param_offset + i`. CC values are normalized [0, 1] and passed
     * directly to the processor's `setParameter`.
     *
     * @tparam Dsp the MDA DSP processor class (e.g. `mda::Limiter`)
     */
    template <class Dsp>
    class MdaEffect : public Effect {
    public:
        MdaEffect()
            : _dsp(new Dsp)
        {
        }

        void setSampleRate(double sampleRate) override
        {
            _dsp->setSampleRate(static_cast<float>(sampleRate));
            clear();
        }

        void setSamplesPerBlock(int samplesPerBlock) override
        {
            (void)samplesPerBlock;
        }

        void clear() override
        {
            _dsp->clear();
        }

        void process(const float* const inputs[], float* const outputs[], unsigned nframes) override
        {
            _dsp->processReplacing(inputs[0], inputs[1], outputs[0], outputs[1], static_cast<int>(nframes));
        }

        void setCC(int ccNumber, float normValue) override
        {
            const int paramIndex = ccNumber - _paramOffset;
            if (paramIndex >= 0 && paramIndex < _dsp->getNumParameters())
                _dsp->setParameter(externalToDspIndexImpl(_dsp.get(), paramIndex, 0), normValue);
        }

        int getLatency() const override
        {
            return getLatencyImpl(_dsp.get(), 0);
        }

        int paramOffset() const override { return _paramOffset; }

        int numParams() const override { return _dsp->getNumParameters(); }

        /**
         * @brief Instantiates given the contents of the <effect> block.
         * Reads `param_offset` from the opcodes to configure CC mapping.
         */
        static std::unique_ptr<Effect> makeInstance(absl::Span<const Opcode> members)
        {
            auto fx = absl::make_unique<MdaEffect>();

            for (const Opcode& opc : members) {
                if (opc.lettersOnlyHash == hash("param_offset")) {
                    int offset = 0;
                    if (absl::SimpleAtoi(opc.value, &offset) && offset >= 0)
                        fx->_paramOffset = offset;
                }
            }

            return fx;
        }

        /**
         * @brief Access the wrapped DSP processor (for tests).
         */
        const Dsp* dsp() const { return _dsp.get(); }

    private:
        template <class T>
        static auto getLatencyImpl(const T* dsp, int) -> decltype(dsp->getLatency())
        {
            return dsp->getLatency();
        }

        template <class T>
        static int getLatencyImpl(const T*, long)
        {
            return 0;
        }

        template <class T>
        static auto externalToDspIndexImpl(const T* dsp, int index, int) -> decltype(dsp->externalToDspIndex(index))
        {
            return dsp->externalToDspIndex(index);
        }

        template <class T>
        static int externalToDspIndexImpl(const T*, int index, long)
        {
            return index;
        }

        std::unique_ptr<Dsp> _dsp;
        int _paramOffset { 0 };
    };

} // namespace fx
} // namespace sfz
