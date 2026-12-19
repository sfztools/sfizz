// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <stdint.h>
#include <stdbool.h>

#if defined SFIZZ_EXPORT_SYMBOLS
  #if defined _WIN32
    #define SFIZZ_EXPORTED_API __declspec(dllexport)
  #else
    #define SFIZZ_EXPORTED_API __attribute__ ((visibility ("default")))
  #endif
#else
  #define SFIZZ_EXPORTED_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @addtogroup Messaging
 * @{
 */

/**
 * @brief Representation of a binary blob in OSC format
 * @since 1.0.0
 */
typedef struct {
    const uint8_t* data; /**< Pointer to the data */
    uint32_t size; /**< Data size */
} sfizz_blob_t;

/**
 * @brief Representation of an argument of variant type in OSC format as a union
 * @since 1.0.0
 */
typedef union {
    int32_t i; /**< int32_t union value */
    int64_t h; /**< int64_t union value */
    float f; /**< float union value */
    double d; /**< double union value */
    const char* s; /**< char* union value */
    const sfizz_blob_t* b; /**< blob union value */
    uint8_t m[4]; /**< 4-byte midi message union value */
} sfizz_arg_t;

/**
 * @brief Generic message receiving function
 * @since 1.0.0
 */
typedef void (sfizz_receive_t)(void* data, int delay, const char* path, const char* sig, const sfizz_arg_t* args);

/// @brief Well-known paths for the log/trace/event messages emitted by the synth engine.
/// @since 1.3.0
///
/// The messages are split in three namespaces, by audience:
/// - /log: human-readable text, for consoles and log files.
/// - /trace: engine diagnostics, for debugging tools and visualizers. Traces
///   can be sent for every note or every block, and their arguments refer to
///   engine internals (voice ids, region indices) whose meaning may change
///   between versions.
/// - /event: engine state changes a host or UI reacts to, e.g. to refresh its
///   display. Events are rare and form a stable interface: an argument that
///   also has a read path in sfizz_send_message() carries the same value
///   (e.g. "/sw/last/current" or "/num_regions"), and a client can query the
///   rest of the engine state in response.
/// A new message whose subscribers would mostly be hosts goes under /event;
/// one that exposes engine internals or is sent at audio rate goes under /trace.
///
/// Text log messages live under /log and carry two strings ("ss"):
/// - SFIZZ_PATH_LOG_DEBUG/INFO/WARNING/ERROR: "ss" (text, source), where the
///   source names the emitting component (e.g. "filepool") and is the empty
///   string for untagged messages. The signature is always "ss".
///
/// Typed engine trace events live under /trace and carry OSC arguments:
/// - SFIZZ_PATH_TRACE_VOICE_STARTED: "iiifi" (voice id, region index, note,
///   velocity, trigger). The trigger is 0 for a note-on, 1 for a note-off (the
///   release regions) and 2 for a CC, in which case the note is the
///   pitch_keycenter of the region.
/// - SFIZZ_PATH_TRACE_VOICE_ENDED: "i" (voice id)
/// - SFIZZ_PATH_TRACE_VOICE_RELEASED: "i" (voice id), sent once when the voice
///   enters its release: note-off, pedal up, off_by or stealing. A voice may end
///   without it, e.g. at the end of its sample.
/// - SFIZZ_PATH_TRACE_VOICE_RELEASE_CANCELLED: "i" (voice id), the sustain pedal
///   brought a released voice back (hint_sustain_cancels_release); it may be
///   released again later.
/// - SFIZZ_PATH_TRACE_VOICE_STOLEN: "i" (stolen voice id)
/// - SFIZZ_PATH_TRACE_VOICE_PARAMS: "ifff" (voice id, gain in dB, pitch ratio, base frequency in Hz)
///
/// Engine state changes live under /event and carry OSC arguments:
/// - SFIZZ_PATH_EVENT_LOADED: "si" (SFZ file path, number of regions), sent
///   from the control thread after a file or string was loaded (or reloaded)
///   successfully.
/// - SFIZZ_PATH_EVENT_KEYSWITCH: "i" (new current keyswitch, as read by
///   "/sw/last/current"), sent from the real-time thread when an incoming note
///   changes the current sw_last keyswitch.
/// - SFIZZ_PATH_EVENT_REGION_REMOVED: "i" (index of the removed region, as in
///   "/region<N>"), sent from the thread that removed the region, which is
///   the real-time thread when removing through "/region<N>/removed".
/// - SFIZZ_PATH_EVENT_REGIONS_ADDED: "ii" (index of the first added region,
///   number of added regions), sent from the real-time thread at the start of
///   the block where regions added with sfizz_add_string() start playing.
///
/// OSC wildcard subscriptions are supported:
/// - A trailing "/*" matches direct children (OSC 1.0), e.g. "/log/*" for all
///   text logs or "/trace/voice/*" for all voice events.
/// - A trailing "//*" matches the whole subtree at any depth (OSC 1.1), e.g.
///   "/trace//*" for all trace events or "//*" for everything.
///
/// Subscribing to these paths with sfizz_subscribe() replaces the former
/// broadcast callback (sfizz_set_broadcast_callback()), which is deprecated.
#define SFIZZ_PATH_LOG_DEBUG                     "/log/debug"
#define SFIZZ_PATH_LOG_INFO                      "/log/info"
#define SFIZZ_PATH_LOG_WARNING                   "/log/warning"
#define SFIZZ_PATH_LOG_ERROR                     "/log/error"
#define SFIZZ_PATH_TRACE_VOICE_STARTED           "/trace/voice/started"
#define SFIZZ_PATH_TRACE_VOICE_ENDED             "/trace/voice/ended"
#define SFIZZ_PATH_TRACE_VOICE_RELEASED          "/trace/voice/released"
#define SFIZZ_PATH_TRACE_VOICE_RELEASE_CANCELLED "/trace/voice/release_cancelled"
#define SFIZZ_PATH_TRACE_VOICE_STOLEN            "/trace/voice/stolen"
#define SFIZZ_PATH_TRACE_VOICE_PARAMS            "/trace/voice/params"
#define SFIZZ_PATH_EVENT_LOADED                  "/event/loaded"
#define SFIZZ_PATH_EVENT_KEYSWITCH               "/event/keyswitch"
#define SFIZZ_PATH_EVENT_REGION_REMOVED          "/event/region_removed"
#define SFIZZ_PATH_EVENT_REGIONS_ADDED           "/event/regions_added"

/**
 * @brief Severity level of a text log record
 * @since 1.3.0
 */
typedef enum sfizz_log_level {
    SFIZZ_LOG_DEBUG = 0, /**< Debug message */
    SFIZZ_LOG_INFO,      /**< Informational message */
    SFIZZ_LOG_WARNING,   /**< Warning message */
    SFIZZ_LOG_ERROR      /**< Error message */
} sfizz_log_level_t;

/**
 * @brief A buffered text log record, as pumped by sfizz_pump_log()
 * @since 1.3.0
 */
typedef struct sfizz_log_record {
    int delay;                  /**< The delay of the message in the block, in samples */
    sfizz_log_level_t level;    /**< The severity level */
    uint32_t length;            /**< The length of the text, excluding the terminating null */
    const char* text;           /**< The text; only valid during the sink call */
    const char* source;         /**< The emitting component (e.g. "filepool"), or NULL if untagged; static storage */
} sfizz_log_record_t;

/**
 * @brief Function receiving buffered log records from sfizz_pump_log()
 * @since 1.3.0
 */
typedef void (sfizz_log_sink_t)(void* data, const sfizz_log_record_t* record);

/**
 * @brief Convert the message to OSC using the provided output buffer
 * @since 1.0.0
 *
 * @param buffer        The output buffer
 * @param capacity      The capacity of the buffer
 * @param path          The path
 * @param sig           The signature
 * @param args          The arguments
 * @return              The size necessary to store the converted message in
 *                      entirety, <= capacity if the written message is valid.
 */
SFIZZ_EXPORTED_API uint32_t sfizz_prepare_message(
    void* buffer, uint32_t capacity,
    const char* path, const char* sig, const sfizz_arg_t* args);

/**
 * @brief Extract the contents of an OSC message
 * @since 1.0.0
 *
 * @param srcBuffer     The data of the OSC message
 * @param srcCapacity   The size of the OSC message
 * @param argsBuffer    A buffer where the function can allocate the arguments
 * @param argsCapacity  The capacity of the argument buffer
 * @param outPath       A pointer to the variable which receives the path
 * @param outSig        A pointer to the variable which receives the signature
 * @param outArgs       A pointer to the variable which receives the arguments
 * @return              On success, this is the number of bytes read.
 *                      On failure, it is 0 if the OSC message is invalid,
 *                      -1 if there was not enough buffer for the arguments.
 */
SFIZZ_EXPORTED_API int32_t sfizz_extract_message(
    const void* srcBuffer, uint32_t srcCapacity,
    void* argsBuffer, uint32_t argsCapacity,
    const char** outPath, const char** outSig, const sfizz_arg_t** outArgs);

/**
 * @}
 */

#ifdef __cplusplus
} // extern "C"
#endif
