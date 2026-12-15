#pragma once
#include "absl/types/span.h"
#include "MathHelpers.h"

namespace sfz
{

/**
* @brief Lookup a value from the pan table
*        No check is done on the range, needs to be capped
*        between 0 and panSize.
*
* @param pan
* @return float
*/
float panLookup(float pan);


/**
 * @brief Pans a mono signal left or right
 *
 * @param panEnvelope
 * @param leftBuffer
 * @param rightBuffer
 * @param size
 */
void pan(const float* panEnvelope, float* leftBuffer, float* rightBuffer, unsigned size) noexcept;
inline void pan(absl::Span<const float> panEnvelope, absl::Span<float> leftBuffer, absl::Span<float> rightBuffer) noexcept
{
    CHECK_SPAN_SIZES(panEnvelope, leftBuffer, rightBuffer);
    pan(panEnvelope.data(), leftBuffer.data(), rightBuffer.data(), minSpanSize(panEnvelope, leftBuffer, rightBuffer));
}

/**
 * @brief Same as pan(), for a pan value which is constant over the buffers.
 */
void panConstant(float panValue, absl::Span<float> leftBuffer, absl::Span<float> rightBuffer) noexcept;

/**
 * @brief Same as pan(), using panConstant() when the envelope is constant,
 *        as it is when nothing modulates the pan or the modulation doesn't
 *        move during the block.
 */
void applyPan(absl::Span<const float> panEnvelope, absl::Span<float> leftBuffer, absl::Span<float> rightBuffer) noexcept;

/**
 * @brief Controls the width of a stereo signal, setting it to mono when width = 0 and inverting the channels
 * when width = -1. Width = 1 has no effect.
 *
 * @param widthEnvelope
 * @param leftBuffer
 * @param rightBuffer
 * @param size
 */
void width(const float* widthEnvelope, float* leftBuffer, float* rightBuffer, unsigned size) noexcept;
inline void width(absl::Span<const float> widthEnvelope, absl::Span<float> leftBuffer, absl::Span<float> rightBuffer) noexcept
{
    CHECK_SPAN_SIZES(widthEnvelope, leftBuffer, rightBuffer);
    width(widthEnvelope.data(), leftBuffer.data(), rightBuffer.data(), minSpanSize(widthEnvelope, leftBuffer, rightBuffer));
}

/**
 * @brief Same as width(), but mixes the channels linearly: (1 + width) / 2 of
 * the channel and (1 - width) / 2 of the other one. Identical channels keep
 * their level at every width. The width is not clamped, so values beyond
 * +/-100% widen the stereo image.
 *
 * @param widthEnvelope
 * @param leftBuffer
 * @param rightBuffer
 * @param size
 */
void widthLinear(const float* widthEnvelope, float* leftBuffer, float* rightBuffer, unsigned size) noexcept;
inline void widthLinear(absl::Span<const float> widthEnvelope, absl::Span<float> leftBuffer, absl::Span<float> rightBuffer) noexcept
{
    CHECK_SPAN_SIZES(widthEnvelope, leftBuffer, rightBuffer);
    widthLinear(widthEnvelope.data(), leftBuffer.data(), rightBuffer.data(), minSpanSize(widthEnvelope, leftBuffer, rightBuffer));
}

/**
 * @brief Pans with a balance law (pan_law=balance): unity at center, and the
 * channel opposite to the pan direction is attenuated linearly.
 *
 * @param panEnvelope
 * @param leftBuffer
 * @param rightBuffer
 * @param size
 */
void panBalance(const float* panEnvelope, float* leftBuffer, float* rightBuffer, unsigned size) noexcept;
inline void panBalance(absl::Span<const float> panEnvelope, absl::Span<float> leftBuffer, absl::Span<float> rightBuffer) noexcept
{
    CHECK_SPAN_SIZES(panEnvelope, leftBuffer, rightBuffer);
    panBalance(panEnvelope.data(), leftBuffer.data(), rightBuffer.data(), minSpanSize(panEnvelope, leftBuffer, rightBuffer));
}

}
