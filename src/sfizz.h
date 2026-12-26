// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

/**
 * @file
 * @brief sfizz public C API.
 *
 * sfizz is a synthesizer for SFZ instruments.
 *
 * The synthesizer must be operated under indicated constraints in order to
 * guarantee thread-safety.
 *
 * At any given time, no more than 2 tasks must interact in parallel with this
 * library:
 * - a processing tasks @b RT for audio and MIDI, which can be real-time
 * - a Control tasks @b CT
 *
 * The tasks RT and CT can be assumed by different threads over the lifetime, as
 * long as the switch is adequately synchronized. If real-time processing is not
 * required, it's acceptable for the 2 tasks can be assumed by a single thread.
 *
 * Where one or more following items are indicated on a function, the constraints apply.
 * - @b RT: the function must be invoked from the Real-time thread
 * - @b CT: the function must be invoked from the Control thread
 * - @b OFF: the function cannot be invoked while a thread is calling @b RT functions
 */

#pragma once
#include "sfizz_message.h"
#include <stddef.h>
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

//! @cond Doxygen_Suppress
#if defined _WIN32
  #define SFIZZ_DEPRECATED_API __declspec(deprecated)
#else
  #define SFIZZ_DEPRECATED_API __attribute__ ((deprecated))
#endif
//! @endcond

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Synth handle.
 * @since 0.2.0
 */
typedef struct sfizz_synth_t sfizz_synth_t;

/**
 * @brief Oversampling factor
 * @since 0.2.0
 */
typedef enum {
    SFIZZ_OVERSAMPLING_X1 = 1,
    SFIZZ_OVERSAMPLING_X2 = 2,
    SFIZZ_OVERSAMPLING_X4 = 4,
    SFIZZ_OVERSAMPLING_X8 = 8
} sfizz_oversampling_factor_t;

/**
 * @brief Processing mode
 * @since 0.5.0
 */
typedef enum {
    SFIZZ_PROCESS_LIVE,
    SFIZZ_PROCESS_FREEWHEELING,
} sfizz_process_mode_t;

/**
 * @brief How sfizz_save_file() lays out the headers of the saved file.
 * @since 1.3.0
 */
typedef enum {
    //! Only <region> headers, each with all of its opcodes. The polyphony
    //! limits of <global>, <master> and <group> headers are lost.
    SFIZZ_EXPORT_FLAT,
    //! A <group> for each loaded group, holding the opcodes all of its
    //! regions share. <global> and <master> are only written to keep their
    //! polyphony limits.
    SFIZZ_EXPORT_GROUPS_ONLY,
    //! The loaded <global>, <master> and <group> headers, each holding the
    //! opcodes that all of the regions below it share.
    SFIZZ_EXPORT_ORIGINAL_STRUCTURE,
} sfizz_export_mode_t;

/**
 * @brief Creates a sfizz synth.
 *
 * This object has to be freed by the caller using sfizz_free().
 * The synth by default is set at 48 kHz and a maximum block size of 1024.
 * You should change these values if they are not correct for your application.
 * @since 0.2.0
 */
SFIZZ_EXPORTED_API sfizz_synth_t* sfizz_create_synth();

/**
 * @brief Frees an existing sfizz synth.
 * @since 0.2.0
 *
 * @param synth  The synth to destroy.
 */
SFIZZ_EXPORTED_API void sfizz_free(sfizz_synth_t* synth);

/**
 * @brief Adds a reference to an existing sfizz synth.
 * @since 1.0.0
 *
 * @param synth  The synth to reference.
 */
SFIZZ_EXPORTED_API void sfizz_add_ref(sfizz_synth_t* synth);

/**
 * @brief Loads an SFZ file.
 *
 * The file path can be absolute or relative. All file operations for this SFZ
 * file will be relative to the parent directory of the SFZ file.
 *
 * The notes that play keep playing on the previous instrument until they end,
 * and its effects ring out; new notes play on the new instrument. Up to 4
 * previous instruments play out at once by default (OSC
 * /retiring/instruments); past that, the switch stops the oldest one.
 *
 * The load runs while the audio thread plays: the synth switches to the new
 * instrument at the next @b RT call, and the getters show it at once. The MIDI
 * state the instrument sets (set_ccN) and its hints take effect at the switch.
 *
 * Loading the path of the previous load again keeps the CCs that the host sent,
 * the keyswitch that the player chose if the file still has it, and the round
 * robin positions. Replacing it by another path sets all the CCs to the defaults
 * of the new file, so send the ones to restore after the load, and starts from
 * its sw_default.
 * @since 0.2.0
 *
 * @param synth  The synth.
 * @param path   A null-terminated string representing a path to an SFZ file.
 *
 * @return @true when file loading went OK,
 *         @false if some error occured while loading.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API bool sfizz_load_file(sfizz_synth_t* synth, const char* path);

/**
 * @brief Loads an SFZ file from textual data.
 *
 * This accepts a virtual path name for the imaginary sfz file, which is not
 * required to exist on disk. The purpose of the virtual path is to locate
 * samples with relative paths. It switches instruments as
 * sfizz_load_file() does.
 * @since 0.4.0
 *
 * @param synth  The synth.
 * @param path   The virtual path of the SFZ file.
 * @param text   The contents of the virtual SFZ file.
 *
 * @return @true when file loading went OK,
 *         @false if some error occured while loading.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API bool sfizz_load_string(sfizz_synth_t* synth, const char* path, const char* text);

/**
 * @brief Files that the host gives to the synth, where the synth cannot open
 *        them by path.
 * @since 1.3.0
 */
typedef struct sfizz_file_source_t sfizz_file_source_t;

/**
 * @brief How the synth reads the files of the host: the SFZ file, the files
 *        that it includes and its samples.
 * @since 1.3.0
 *
 * The paths that the synth asks for start from the path given to
 * sfizz_load_file_from_source() or sfizz_load_string_from_source(). When loading
 * "Piano/main.sfz", its sample "../Samples/a.wav" is asked for as
 * "Samples/a.wav". They are in UTF-8 and separated by slashes, and they are not
 * URLs. The current directory plays no part.
 *
 * The synth calls resolve on the control thread, in the functions which load an
 * SFZ file and in sfizz_set_preload_size(). It calls the functions about the
 * open files there and on its background threads too, possibly several at once,
 * as long as an instrument loaded from the source plays: the samples stream from
 * their files, which are opened again when needed. When freewheeling, the thread
 * which renders can also do it. The audio thread never does it in live mode.
 * Each open file is used by one thread at a time.
 *
 * If synths with different control threads share a source, they can also call
 * resolve at the same time.
 *
 * These functions must not call the synth. All of them are required, except
 * release.
 */
typedef struct {
    /**
     * Finds a file from its path, or returns false if there is no such file. It
     * is called several times for the same file, so it should be fast.
     *
     * - id is what to give to open for this file. It is the path, unless this
     *   function changes it to another string. The synth copies that string as
     *   soon as this function returns, and never frees it. It must then belong to
     *   the host, for instance in data, and not be a local variable. The id must
     *   be the same each time, and tell the files apart. For samples it should end
     *   with the file name: the headerless formats are only known by it.
     * - version is a number that changes with the content of the file, such as a
     *   modification time. It is 0 unless this function changes it. A load does
     *   not read a sample again if it is still in memory with the same number, so
     *   with a constant number it can miss a change of the file.
     */
    bool (*resolve)(void* data, const char* path, const char** id, int64_t* version);
    //! Opens a file by its id and returns a handle, or NULL if it cannot be read.
    void* (*open)(void* data, const char* id);
    //! Reads up to count bytes from offset, which may be past the end. Returns
    //! the number of bytes read, which can be less than asked for, 0 at the end
    //! of the file, or -1 on error.
    int64_t (*read)(void* data, void* file, uint64_t offset, void* buffer, size_t count);
    //! Returns the size of the file in bytes, or -1 on error.
    int64_t (*size)(void* data, void* file);
    //! Closes a file.
    void (*close)(void* data, void* file);
    //! Called once when nothing uses the source anymore, or NULL. This can be on
    //! the thread which frees the source, loads or frees the synth, or on a
    //! background thread of the synth. No other function is called after it.
    void (*release)(void* data);
} sfizz_file_callbacks_t;

/**
 * @brief Creates a source which reads the files through functions of the host.
 * @since 1.3.0
 *
 * @param callbacks  The functions, which are copied.
 * @param data       The opaque data pointer which is passed to the functions.
 *
 * @return The source, to free with sfizz_free_file_source(), or NULL if a
 *         required function is missing. In that case release is not called.
 */
SFIZZ_EXPORTED_API sfizz_file_source_t* sfizz_create_file_source(const sfizz_file_callbacks_t* callbacks, void* data);

/**
 * @brief Creates a source which reads files from memory.
 * @since 1.3.0
 *
 * The files are found with another casing if the exact path does not exist, as
 * they are in the file system.
 *
 * @return The source, to free with sfizz_free_file_source().
 */
SFIZZ_EXPORTED_API sfizz_file_source_t* sfizz_create_memory_file_source(void);

/**
 * @brief Adds a file to a source in memory, or replaces the one with the same
 *        path.
 * @since 1.3.0
 *
 * Load the instrument again after replacing one of its files: until then, its
 * samples can stream from the new file.
 *
 * This can be called from any thread, including while an instrument plays from
 * the source.
 *
 * @param source  A source from sfizz_create_memory_file_source().
 * @param path    The path of the file, in UTF-8.
 * @param data    The content of the file, which is copied.
 * @param size    The size of the content in bytes.
 *
 * @return @false if the source is not one in memory, or an argument is invalid.
 */
SFIZZ_EXPORTED_API bool sfizz_add_memory_file(sfizz_file_source_t* source, const char* path, const void* data, size_t size);

/**
 * @brief Removes a file from a source in memory. The samples that stream from it
 *        then only play what is already loaded.
 * @since 1.3.0
 *
 * This can be called from any thread, including while an instrument plays from
 * the source.
 *
 * @param source  A source from sfizz_create_memory_file_source().
 * @param path    The path of the file, as it was added.
 *
 * @return @false if there is no such file, or the source is not one in memory.
 */
SFIZZ_EXPORTED_API bool sfizz_remove_memory_file(sfizz_file_source_t* source, const char* path);

/**
 * @brief Frees the handle of a source.
 * @since 1.3.0
 *
 * This can be done right after a load. The synth keeps what it needs of the
 * source as long as it uses it.
 *
 * @param source  The source, which can be NULL.
 */
SFIZZ_EXPORTED_API void sfizz_free_file_source(sfizz_file_source_t* source);

/**
 * @brief Loads an SFZ file from the files of the host.
 * @since 1.3.0
 *
 * This is similar to sfizz_load_file(), but the SFZ file, the files that it
 * includes and its samples all come from the source. Two loads from the same
 * source share the samples that they have in common.
 * sfizz_should_reload_file() does not see the changes of these files.
 *
 * @param synth   The synth.
 * @param path    The path of the SFZ file in the source.
 * @param source  Where to read the files from.
 *
 * @return @true when file loading went OK,
 *         @false if some error occured while loading.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API bool sfizz_load_file_from_source(sfizz_synth_t* synth, const char* path, sfizz_file_source_t* source);

/**
 * @brief Loads an SFZ file from textual data, whose included files and samples
 *        come from the files of the host.
 * @since 1.3.0
 *
 * @param synth   The synth.
 * @param path    The virtual path of the SFZ file in the source, where it is not
 *                required to exist.
 * @param text    The contents of the virtual SFZ file.
 * @param source  Where to read the other files from.
 *
 * @return @true when file loading went OK,
 *         @false if some error occured while loading.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API bool sfizz_load_string_from_source(sfizz_synth_t* synth, const char* path, const char* text, sfizz_file_source_t* source);

/**
 * @brief Saves the loaded instrument to an SFZ file.
 *
 * The file is written from the regions as they are now, including the changes
 * made after loading. It is a single file without #define or #include, and
 * opcodes left at their default value are not written. Sample and image
 * paths are written relative to the saved file. Loading the saved file gives
 * back the same instrument.
 * @since 1.3.0
 *
 * @param synth  The synth.
 * @param path   A null-terminated string representing the path of the file to write.
 * @param mode   How the <global>, <master> and <group> headers are laid out.
 *               SFIZZ_EXPORT_GROUPS_ONLY is a good default.
 *
 * @return @true when the file was written,
 *         @false if it could not be written.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 * - @b OFF: the function cannot be invoked while a thread is calling @b RT functions
 */
SFIZZ_EXPORTED_API bool sfizz_save_file(sfizz_synth_t* synth, const char* path, sfizz_export_mode_t mode);

/**
 * @brief Writes the loaded instrument as SFZ text, like sfizz_save_file(),
 *        for callers that store the text themselves.
 * @since 1.3.0
 *
 * @param synth  The synth.
 * @param path   A null-terminated string representing the path the text will
 *               be saved to, which does not need to exist. Sample and image
 *               paths are written relative to its directory, as
 *               sfizz_load_string() reads them.
 * @param mode   How the <global>, <master> and <group> headers are laid out.
 *               SFIZZ_EXPORT_GROUPS_ONLY is a good default.
 *
 * @return A newly allocated string, which must be freed after use using
 *         sfizz_free_memory(), or NULL if an argument is invalid.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 * - @b OFF: the function cannot be invoked while a thread is calling @b RT functions
 */
SFIZZ_EXPORTED_API char* sfizz_export_string(sfizz_synth_t* synth, const char* path, sfizz_export_mode_t mode);

/**
 * @brief Sets the tuning from a Scala file loaded from the file system.
 *
 * It can run while the audio thread renders. The new notes use the tuning
 * from the next @b RT call, and the notes that play keep their pitch.
 * @since 0.4.0
 *
 * @param synth  The synth.
 * @param path   The path to the file in Scala format.
 *
 * @return @true when tuning scale loaded OK,
 *         @false if some error occurred.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API bool sfizz_load_scala_file(sfizz_synth_t* synth, const char* path);

/**
 * @brief Sets the tuning from a Scala file loaded from memory.
 *
 * It can run while the audio thread renders. The new notes use the tuning
 * from the next @b RT call, and the notes that play keep their pitch.
 * @since 0.4.0
 *
 * @param synth  The synth.
 * @param text   The contents of the file in Scala format.
 *
 * @return @true when tuning scale loaded OK,
 *         @false if some error occurred.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API bool sfizz_load_scala_string(sfizz_synth_t* synth, const char* text);

/**
 * @brief Sets the keyboard mapping from a KBM file loaded from the file system.
 *
 * It can run while the audio thread renders. The new notes use the tuning
 * from the next @b RT call, and the notes that play keep their pitch.
 *
 * @param synth  The synth.
 * @param path   The path to the file in KBM format.
 *
 * @return @true when keyboard mapping loaded OK,
 *         @false if some error occurred.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API bool sfizz_load_kbm_file(sfizz_synth_t* synth, const char* path);

/**
 * @brief Sets the keyboard mapping from a KBM file loaded from memory.
 *
 * It can run while the audio thread renders. The new notes use the tuning
 * from the next @b RT call, and the notes that play keep their pitch.
 *
 * @param synth  The synth.
 * @param text   The contents of the file in KBM format.
 *
 * @return @true when keyboard mapping loaded OK,
 *         @false if some error occurred.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API bool sfizz_load_kbm_string(sfizz_synth_t* synth, const char* text);

/**
 * @brief Sets the scala root key.
 * @since 0.4.0
 *
 * @param synth     The synth.
 * @param root_key  The MIDI number of the Scala root key (default 60 for C4).
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_set_scala_root_key(sfizz_synth_t* synth, int root_key);

/**
 * @brief Gets the scala root key.
 * @since 0.4.0
 *
 * @param synth  The synth.
 *
 * @return The MIDI number of the Scala root key (default 60 for C4).
 */
SFIZZ_EXPORTED_API int sfizz_get_scala_root_key(sfizz_synth_t* synth);

/**
 * @brief Sets the reference tuning frequency.
 * @since 0.4.0
 *
 * @param synth      The synth.
 * @param frequency  The frequency which indicates where standard tuning A4 is (default 440 Hz).
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_set_tuning_frequency(sfizz_synth_t* synth, float frequency);

/**
 * @brief Gets the reference tuning frequency.
 * @since 0.4.0
 *
 * @param synth  The synth.
 *
 * @return The frequency which indicates where standard tuning A4 is (default 440 Hz).
 */
SFIZZ_EXPORTED_API float sfizz_get_tuning_frequency(sfizz_synth_t* synth);

/**
 * @brief Configure stretch tuning using a predefined parametric Railsback curve.
 *
 * A ratio 1/2 is supposed to match the average piano; 0 disables (the default).
 * @since 0.4.0
 *
 * @param synth  The synth.
 * @param ratio  The parameter in domain 0-1.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_load_stretch_tuning_by_ratio(sfizz_synth_t* synth, float ratio);

/**
 * @brief Return the number of regions in the currently loaded SFZ file.
 *
 * This counts every `<region>` of the file, and the N in the `/regionN/...`
 * messages is its 0-based position in the file. A region whose sample is
 * missing or unreadable keeps its number but never plays, and
 * `/regionN/enabled` replies false for it.
 * @since 0.2.0
 *
 * @param synth  The synth.
 */
SFIZZ_EXPORTED_API int sfizz_get_num_regions(sfizz_synth_t* synth);

/**
 * @brief Return the number of groups in the currently loaded SFZ file.
 * @since 0.2.0
 *
 * @param synth  The synth.
 */
SFIZZ_EXPORTED_API int sfizz_get_num_groups(sfizz_synth_t* synth);

/**
 * @brief Return the number of masters in the currently loaded SFZ file.
 * @since 0.2.0
 *
 * @param synth  The synth.
 */
SFIZZ_EXPORTED_API int sfizz_get_num_masters(sfizz_synth_t* synth);

/**
 * @brief Return the number of curves in the currently loaded SFZ file.
 * @since 0.2.0
 *
 * @param synth  The synth.
 */
SFIZZ_EXPORTED_API int sfizz_get_num_curves(sfizz_synth_t* synth);

/**
 * @brief Return the number of preloaded samples for the current SFZ file.
 * @since 0.2.0
 *
 * @param synth  The synth.
 */
SFIZZ_EXPORTED_API size_t sfizz_get_num_preloaded_samples(sfizz_synth_t* synth);

/**
 * @brief Return the number of active voices.
 *
 * Note that this function is a basic indicator and does not aim to be perfect.
 * In particular, it runs on the calling thread so voices may well start or stop
 * while the function is checking which voice is active. The count includes
 * the voices of the previous instruments that still play out after a load,
 * so it can exceed sfizz_get_num_voices().
 * @since 0.2.0
 *
 * @param synth  The synth.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread, or while
 *   no thread calls @b RT functions, since the audio thread switches and
 *   frees instruments
 */
SFIZZ_EXPORTED_API int sfizz_get_num_active_voices(sfizz_synth_t* synth);

/**
 * @brief Set the expected number of samples per block.
 *
 * If unsure, give an upper bound since right now ugly things may happen if you
 * go over this number.
 *
 * Another thread can load a file, or change the number of voices or the preload
 * size, at the same time: this does not wait for it.
 * @since 0.2.0
 *
 * @param synth              The synth.
 * @param samples_per_block  The number of samples per block.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 * - @b OFF: the function cannot be invoked while a thread is calling @b RT functions
 */
SFIZZ_EXPORTED_API void sfizz_set_samples_per_block(sfizz_synth_t* synth, int samples_per_block);

/**
 * @brief Set the sample rate for the synth.
 *
 * This is the output sample rate. This setting does not affect the internal processing.
 *
 * Another thread can load a file, or change the number of voices or the preload
 * size, at the same time: this does not wait for it.
 * @since 0.2.0
 *
 * @param synth        The synth
 * @param sample_rate  The sample rate.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 * - @b OFF: the function cannot be invoked while a thread is calling @b RT functions
 */
SFIZZ_EXPORTED_API void sfizz_set_sample_rate(sfizz_synth_t* synth, float sample_rate);

/**
 * @brief Send a note on event to the synth.
 * @since 0.2.0
 *
 * This command should be delay-ordered with all other midi-type events
 * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
 * synth is undefined.
 *
 * @param synth        The synth.
 * @param delay        The delay of the event in the block, in samples.
 * @param note_number  The MIDI note number, in domain 0 to 127.
 * @param velocity     The MIDI velocity, in domain 0 to 127.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_note_on(sfizz_synth_t* synth, int delay, int note_number, int velocity);

/**
 * @brief Send a high-precision on event to the synth.
 * @since 1.0.0
 *
 * This command should be delay-ordered with all other midi-type events
 * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
 * synth is undefined.
 *
 * @param synth        The synth.
 * @param delay        The delay of the event in the block, in samples.
 * @param note_number  The MIDI note number, in domain 0 to 127.
 * @param velocity     The normalized MIDI velocity, in domain 0 to 1.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_hd_note_on(sfizz_synth_t* synth, int delay, int note_number, float velocity);

/**
 * @brief Send a note off event to the synth.
 * @since 0.2.0
 *
 * This command should be delay-ordered with all other midi-type events
 * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
 * synth is undefined.
 *
 * As per the SFZ spec the velocity of note-off events is usually replaced by
 * the note-on velocity.
 *
 * @param synth        The synth.
 * @param delay        The delay of the event in the block, in samples.
 * @param note_number  The MIDI note number, in domain 0 to 127.
 * @param velocity     The MIDI velocity, in domain 0 to 127.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_note_off(sfizz_synth_t* synth, int delay, int note_number, int velocity);

/**
 * @brief Send a high-precision note off event to the synth.
 * @since 1.0.0
 *
 * This command should be delay-ordered with all other midi-type events
 * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
 * synth is undefined.
 *
 * As per the SFZ spec the velocity of note-off events is usually replaced by
 * the note-on velocity.
 *
 * @param synth        The synth.
 * @param delay        The delay of the event in the block, in samples.
 * @param note_number  The MIDI note number, in domain 0 to 127.
 * @param velocity     The normalized MIDI velocity, in domain 0 to 1.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_hd_note_off(sfizz_synth_t* synth, int delay, int note_number, float velocity);

/**
 * @brief Send a CC event to the synth.
 * @since 0.2.0
 *
 * This command should be delay-ordered with all other midi-type events
 * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
 * synth is undefined.
 *
 * @param synth      The synth.
 * @param delay      The delay of the event in the block, in samples.
 * @param cc_number  The MIDI CC number, in domain 0 to 127.
 * @param cc_value   The MIDI CC value, in domain 0 to 127.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_cc(sfizz_synth_t* synth, int delay, int cc_number, int cc_value);

/**
 * @brief Send a high precision CC event to the synth.
 * @since 0.4.0
 *
 * This command should be delay-ordered with all other midi-type events
 * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
 * synth is undefined.
 *
 * @param synth       The synth.
 * @param delay       The delay of the event in the block, in samples.
 * @param cc_number   The MIDI CC number, in domain 0 to 127.
 * @param norm_value  The normalized CC value, in domain 0 to 1.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_hdcc(sfizz_synth_t* synth, int delay, int cc_number, float norm_value);

/**
 * @brief Send a program change event to the synth.
 * @since 1.2.0
 *
 * This command should be delay-ordered with all other midi-type events
 * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
 * synth is undefined.
 *
 * @param synth      The synth.
 * @param delay      The delay of the event in the block, in samples.
 * @param program    The program number, in domain 0 to 127.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_program_change(sfizz_synth_t* synth, int delay, int program);

/**
 * @brief Send a high precision CC automation to the synth.
 * @since 1.0.0
 *
 * This updates the CC value known to the synth, but without performing
 * additional MIDI-specific interpretations. (eg. the CC 120 and up)
 *
 * This command should be delay-ordered with all other midi-type events
 * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
 * synth is undefined.
 *
 * @param synth       The synth.
 * @param delay       The delay of the event in the block, in samples.
 * @param cc_number   The MIDI CC number, in domain 0 to 127.
 * @param norm_value  The normalized CC value, in domain 0 to 1.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_automate_hdcc(sfizz_synth_t* synth, int delay, int cc_number, float norm_value);

/**
 * @brief Send a pitch wheel event.
 * @since 0.2.0
 *
 * This command should be delay-ordered with all other midi-type events
 * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
 * synth is undefined.
 *
 * @param synth  The synth.
 * @param delay  The delay.
 * @param pitch  The pitch.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_pitch_wheel(sfizz_synth_t* synth, int delay, int pitch);

/**
 * @brief Send a high-precision pitch wheel event.
 * @since 1.0.0
 *
 * This command should be delay-ordered with all other midi-type events
 * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
 * synth is undefined.
 *
 * @param synth  The synth.
 * @param delay  The delay.
 * @param pitch  The normalized pitch, in domain -1 to 1.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_hd_pitch_wheel(sfizz_synth_t* synth, int delay, float pitch);

/**
 * @brief Send an aftertouch event.
 * @since 0.2.0
 *
 * This command should be delay-ordered with all other midi-type events
 * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
 * synth is undefined.
 *
 * @param synth      The synth.
 * @param delay      The delay at which the event occurs; this should be lower
 *                   than the size of the block in the next call to sfizz_render_block().
 * @param aftertouch The aftertouch value, in domain 0 to 127.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API SFIZZ_DEPRECATED_API void sfizz_send_aftertouch(sfizz_synth_t* synth, int delay, int aftertouch);

/**
 * @brief Send a channel aftertouch (channel pressure) event.
 * @since 1.0.0
 *
 * This command should be delay-ordered with all other midi-type events
 * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
 * synth is undefined.
 *
 * @param synth      The synth.
 * @param delay      The delay at which the event occurs; this should be lower
 *                   than the size of the block in the next call to sfizz_render_block().
 * @param aftertouch The aftertouch value, in domain 0 to 127.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_channel_aftertouch(sfizz_synth_t* synth, int delay, int aftertouch);

/**
 * @brief Send a high-precision aftertouch event.
 * @since 1.0.0
 *
 * This command should be delay-ordered with all other midi-type events
 * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
 * synth is undefined.
 *
 * @param synth      The synth.
 * @param delay      The delay at which the event occurs; this should be lower
 *                   than the size of the block in the next call to sfizz_render_block().
 * @param aftertouch The normalized aftertouch value, in domain 0 to 1.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_hd_channel_aftertouch(sfizz_synth_t* synth, int delay, float aftertouch);

/**
 * @brief Send a polyphonic aftertouch event.
 *      This feature is experimental and needs more testing in the internal engine.
 * @since 1.0.0
 *
 * This command should be delay-ordered with all other midi-type events
 * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
 * synth is undefined.
 *
 * @param synth         The synth.
 * @param delay         The delay at which the event occurs; this should be lower
 *                      than the size of the block in the next call to sfizz_render_block().
 * @param note_number   The note number, in domain 0 to 127.
 * @param aftertouch    The aftertouch value, in domain 0 to 127.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_poly_aftertouch(sfizz_synth_t* synth, int delay, int note_number, int aftertouch);

/**
 * @brief Send a high-precision polyphonic aftertouch event.
 *        This feature is experimental and needs more testing in the internal engine.
 * @since 1.0.0
 *
 * This command should be delay-ordered with all other midi-type events
 * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
 * synth is undefined.
 *
 * @param synth         The synth.
 * @param delay         The delay at which the event occurs; this should be lower
 *                      than the size of the block in the next call to sfizz_render_block().
 * @param note_number   The note number, in domain 0 to 127.
 * @param aftertouch    The normalized aftertouch value, in domain 0 to 1.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_hd_poly_aftertouch(sfizz_synth_t* synth, int delay, int note_number, float aftertouch);

/**
 * @brief Send a tempo event.
 *
 * This command should be delay-ordered with all other time/signature commands, namely
 * sfizz_send_tempo(), sfizz_send_time_signature(), sfizz_send_time_position(),
 * and sfizz_send_playback_state(), otherwise the behavior of the synth is undefined.
 *
 * @since 0.2.0
 *
 * @param synth             The synth.
 * @param delay             The delay.
 * @param seconds_per_beat  The seconds per beat.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API SFIZZ_DEPRECATED_API void sfizz_send_tempo(sfizz_synth_t* synth, int delay, float seconds_per_beat);

/**
 * @brief Send a tempo event.
 *
 * This command should be delay-ordered with all other time/signature commands, namely
 * sfizz_send_tempo(), sfizz_send_time_signature(), sfizz_send_time_position(),
 * and sfizz_send_playback_state(), otherwise the behavior of the synth is undefined.
 *
 * @since 1.0.0
 *
 * @param synth             The synth.
 * @param delay             The delay.
 * @param beats_per_minute  The new tempo, in beats per minute.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_bpm_tempo(sfizz_synth_t* synth, int delay, float beats_per_minute);

/**
 * @brief Send the time signature.
 *
 * This command should be delay-ordered with all other time/signature commands, namely
 * sfizz_send_tempo(), sfizz_send_time_signature(), sfizz_send_time_position(),
 * and sfizz_send_playback_state(), otherwise the behavior of the synth is undefined.
 *
 * @since 0.5.0
 *
 * @param synth          The synth.
 * @param delay          The delay.
 * @param beats_per_bar  The number of beats per bar, or time signature numerator.
 * @param beat_unit      The note corresponding to one beat, or time signature denominator.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_time_signature(sfizz_synth_t* synth, int delay, int beats_per_bar, int beat_unit);

/**
 * @brief Send the time position.
 *
 * This command should be delay-ordered with all other time/signature commands, namely
 * sfizz_send_tempo(), sfizz_send_time_signature(), sfizz_send_time_position(),
 * and sfizz_send_playback_state(), otherwise the behavior of the synth is undefined.
 *
 * @since 0.5.0
 *
 * @param synth     The synth.
 * @param delay     The delay.
 * @param bar       The current bar.
 * @param bar_beat  The fractional position of the current beat within the bar.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_time_position(sfizz_synth_t* synth, int delay, int bar, double bar_beat);

/**
 * @brief Send the playback state.
 *
 * This command should be delay-ordered with all other time/signature commands, namely
 * sfizz_send_tempo(), sfizz_send_time_signature(), sfizz_send_time_position(),
 * and sfizz_send_playback_state(), otherwise the behavior of the synth is undefined.
 *
 * @since 0.5.0
 *
 * @param synth           The synth.
 * @param delay           The delay.
 * @param playback_state  The playback state, 1 if playing, 0 if stopped.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_playback_state(sfizz_synth_t* synth, int delay, int playback_state);

/**
 * @brief Render a block audio data into a stereo channel.
 *
 * No other channel configuration is supported. The synth will gracefully ignore
 * your request if you provide a value. You should pass all the relevant events
 * for the block (midi notes, CCs, ...) before rendering each block.
 * The synth will memorize the inputs and render sample accurates envelopes
 * depending on the input events passed to it.
 *
 * @since 0.2.0
 *
 * @param synth         The synth.
 * @param channels      Pointers to the left and right channel of the output.
 * @param num_channels  Number of output channels; should be a multiple of 2 as
 *                      sfizz only handles stereo outputs.
 * @param num_frames    Number of frames to fill. This should be less than
 *                      or equal to the expected samples_per_block.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_render_block(sfizz_synth_t* synth, float** channels, int num_channels, int num_frames);

/**
 * @brief Get the size of the preloaded data.
 *
 * This returns the number of floats used in the preloading buffers.
 * @since 0.2.0
 *
 * @param synth  The synth.
 */
SFIZZ_EXPORTED_API unsigned int sfizz_get_preload_size(sfizz_synth_t* synth);

/**
 * @brief Set the size of the preloaded data in number of floats (not bytes).
 *
 * This reads the start of the samples again, and can take a long time to
 * return, unless the new preload size is the same as the current one. The notes
 * that play go on, and the notes started after the next @b RT call use the
 * new data.
 * @since 0.2.0
 *
 * @param      synth         The synth.
 * @param[in]  preload_size  The preload size.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API void sfizz_set_preload_size(sfizz_synth_t* synth, unsigned int preload_size);

/**
 * @brief Get the internal oversampling rate.
 *
 * @deprecated Since 1.0 this does nothing and is kept for API/ABI compatibility.
 *
 * @since 0.2.0
 *
 * @param synth  The synth.
 */
SFIZZ_EXPORTED_API SFIZZ_DEPRECATED_API sfizz_oversampling_factor_t sfizz_get_oversampling_factor(sfizz_synth_t* synth);

/**
 * @brief Set the internal oversampling rate.
 *
 * @deprecated Since 1.0 this does nothing and is kept for API/ABI compatibility.
 * @since 0.2.0
 *
 * @param      synth         The synth.
 * @param[in]  oversampling  The oversampling factor.
 *
 * @return @true if the oversampling factor was correct, @false otherwise.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 * - @b OFF: the function cannot be invoked while a thread is calling @b RT functions
 */
SFIZZ_EXPORTED_API SFIZZ_DEPRECATED_API bool sfizz_set_oversampling_factor(sfizz_synth_t* synth, sfizz_oversampling_factor_t oversampling);

/**
 * @brief Get the default resampling quality.
 *
 * This is the quality setting which the engine uses when the instrument
 * does not use the opcode `sample_quality`. The engine uses distinct
 * default quality settings for live mode and freewheeling mode,
 * which both can be accessed by the means of this function.
 * @since 0.4.0
 *
 * @param      synth  The synth.
 * @param[in]  mode   The processing mode.
 *
 * @return The sample quality for the given mode, in the range 0 to 10.
 */
SFIZZ_EXPORTED_API int sfizz_get_sample_quality(sfizz_synth_t* synth, sfizz_process_mode_t mode);

/**
 * @brief Set the default resampling quality.
 *
 * This is the quality setting which the engine uses when the instrument
 * does not use the opcode `sample_quality`. The engine uses distinct
 * default quality settings for live mode and freewheeling mode,
 * which both can be accessed by the means of this function.
 * @since 0.4.0
 *
 * @param      synth    The synth.
 * @param[in]  mode     The processing mode.
 * @param[in]  quality  The desired sample quality, in the range 0 to 10.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_set_sample_quality(sfizz_synth_t* synth, sfizz_process_mode_t mode, int quality);

/**
 * @brief Get the default oscillator quality.
 *
 * This is the quality setting which the engine uses when the instrument
 * does not use the opcode `oscillator_quality`. The engine uses distinct
 * default quality settings for live mode and freewheeling mode,
 * which both can be accessed by the means of this function.
 * @since 1.0.0
 *
 * @param      synth  The synth.
 * @param[in]  mode   The processing mode.
 *
 * @return The oscillator quality for the given mode, in the range 0 to 10.
 */
SFIZZ_EXPORTED_API int sfizz_get_oscillator_quality(sfizz_synth_t* synth, sfizz_process_mode_t mode);

/**
 * @brief Set the default oscillator quality.
 *
 * This is the quality setting which the engine uses when the instrument
 * does not use the opcode `oscillator_quality`. The engine uses distinct
 * default quality settings for live mode and freewheeling mode,
 * which both can be accessed by the means of this function.
 * @since 1.0.0
 *
 * @param      synth    The synth.
 * @param[in]  mode     The processing mode.
 * @param[in]  quality  The desired oscillator quality, in the range 0 to 10.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_set_oscillator_quality(sfizz_synth_t* synth, sfizz_process_mode_t mode, int quality);

/**
 * @brief Set whether pressing the sustain pedal cancels the release stage.
 * It can be called while the audio thread renders; the audio thread applies
 * it at its next call.
 * @since 1.2.0
 *
 * @param      synth    The synth.
 * @param value
*/
SFIZZ_EXPORTED_API void sfizz_set_sustain_cancels_release(sfizz_synth_t* synth, bool value);

/**
 * @brief Use the levels of sfizz 1.2 and earlier: +3dB make-up gain per pan
 * stage, equal-power width, CC11 connected to amplitude by default, and CC7 and
 * CC10 controlling the volume and the pan unless a region uses them. The CC
 * connections change on the next file load. Hosts can turn it on for projects
 * saved with older versions.
 * It can be called while the audio thread renders; the audio thread applies
 * it at its next call.
 * @since 1.3.0
 *
 * @param      synth    The synth.
 * @param value
*/
SFIZZ_EXPORTED_API void sfizz_set_legacy_levels(sfizz_synth_t* synth, bool value);

/**
 * @brief Whether the levels of sfizz 1.2 and earlier are used
 * @since 1.3.0
 *
 * @param      synth    The synth.
*/
SFIZZ_EXPORTED_API bool sfizz_get_legacy_levels(sfizz_synth_t* synth);

/**
 * @brief Set the minimum duration of a note, in seconds. A note released
 * earlier has its release postponed until it has played this long, so very
 * short notes from pads or sequencers stay audible. 0 (the default) disables it.
 * @since 1.3.0
 *
 * @param      synth     The synth.
 * @param      duration  The duration in seconds, between 0 and 10.
*/
SFIZZ_EXPORTED_API void sfizz_set_minimum_note_duration(sfizz_synth_t* synth, float duration);

/**
 * @brief Get the minimum duration of a note, in seconds.
 * @since 1.3.0
 *
 * @param      synth    The synth.
*/
SFIZZ_EXPORTED_API float sfizz_get_minimum_note_duration(sfizz_synth_t* synth);

/**
 * @brief Set the global instrument volume.
 * @since 0.2.0
 *
 * @param synth   The synth.
 * @param volume  The new volume.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_set_volume(sfizz_synth_t* synth, float volume);

/**
 * @brief Return the global instrument volume.
 * @since 0.2.0
 *
 * @param synth  The synth.
 */
SFIZZ_EXPORTED_API float sfizz_get_volume(sfizz_synth_t* synth);

/**
 * @brief Set the number of voices used by the synth.
 *
 * The change applies at the next @b RT call, and the notes that play go on:
 * with a lower number, they can exceed it until they end.
 * @since 0.2.0
 *
 * @param synth       The synth.
 * @param num_voices  The number of voices.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API void sfizz_set_num_voices(sfizz_synth_t* synth, int num_voices);

/**
 * @brief Return the number of voices.
 * @since 0.2.0
 *
 * @param synth  The synth.
 */
SFIZZ_EXPORTED_API int sfizz_get_num_voices(sfizz_synth_t* synth);

/**
 * @brief Return the number of allocated buffers from the synth.
 * @since 0.2.0
 *
 * @param synth  The synth.
 */
SFIZZ_EXPORTED_API int sfizz_get_num_buffers(sfizz_synth_t* synth);

/**
 * @brief Get the number of bytes allocated from the synth.
 *
 * Note that this value can be less than the actual memory usage since it only
 * counts the buffer objects managed by sfizz.
 * @since 0.2.0
 *
 * @param synth  The synth.
 */
SFIZZ_EXPORTED_API int sfizz_get_num_bytes(sfizz_synth_t* synth);

/**
 * @brief Enable freewheeling on the synth.
 * @since 0.2.0
 *
 * @param synth  The synth.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_enable_freewheeling(sfizz_synth_t* synth);

/**
 * @brief Disable freewheeling on the synth.
 * @since 0.2.0
 *
 * @param synth  The synth.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_disable_freewheeling(sfizz_synth_t* synth);

/**
 * @brief Return a comma separated list of unknown opcodes.
 *
 * The caller has to free() the string returned. This function allocates memory,
 * do not call on the audio thread.
 * @since 0.2.0
 *
 * @param synth  The synth.
 */
SFIZZ_EXPORTED_API char* sfizz_get_unknown_opcodes(sfizz_synth_t* synth);

/**
 * @brief Get the number of files that the last load did not find.
 *
 * These are the SFZ file itself, the files that it includes and the samples of
 * its regions, each one once. A load which fails also sets them. The samples can
 * change once a missing included file is there, since it can define their folder
 * or more regions. After a load from a source, the paths are those that the
 * source is asked for.
 * @since 1.3.0
 *
 * @param synth  The synth.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API unsigned int sfizz_get_num_missing_files(sfizz_synth_t* synth);

/**
 * @brief Get the path of a file that the last load did not find.
 * @since 1.3.0
 *
 * The text belongs to the synth, and is valid until the next call that loads an
 * SFZ file or string, even if that load fails, or until the synth is freed.
 *
 * @param synth       The synth.
 * @param file_index  The index of the file.
 *
 * @returns the path in UTF-8, or @null if the index is out of bounds.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API const char * sfizz_get_missing_file(sfizz_synth_t* synth, int file_index);

/**
 * @brief Check if the SFZ should be reloaded.
 *
 * Depending on the platform this can create file descriptors.
 * @since 0.2.0
 *
 * @param synth  The synth.
 *
 * @return @true if any included files (including the root file)
 *         have been modified since the sfz file was loaded, @false otherwise.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API bool sfizz_should_reload_file(sfizz_synth_t* synth);

/**
 * @brief Check if the scala file should be reloaded.
 *
 * Depending on the platform this can create file descriptors.
 * @since 0.4.0
 *
 * @param synth  The synth.
 *
 * @return @true if the scala file has been modified since loading.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API bool sfizz_should_reload_scala(sfizz_synth_t* synth);

/**
 * @brief Check if the KBM file should be reloaded.
 *
 * Depending on the platform this can create file descriptors.
 *
 * @param synth  The synth.
 *
 * @return @true if the KBM file has been modified since loading.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API bool sfizz_should_reload_kbm(sfizz_synth_t* synth);

/**
 * @brief Enable logging of timings to sidecar CSV files.
 * @since 0.3.0
 *
 * @note This can produce many outputs so use with caution.
 *  Deprecated since 1.2.0.
 *
 * @param synth  The synth.
 * @param prefix The prefix.
 *
 * @par Thread-safety constraints
 * - TBD ?
 */
SFIZZ_EXPORTED_API SFIZZ_DEPRECATED_API void sfizz_enable_logging(sfizz_synth_t* synth, const char* prefix);

/**
 * @brief Disable logging.
 * @since 0.3.0
 *
 * @param synth  The synth.
 *  Deprecated since 1.2.0.
 *
 * @par Thread-safety constraints
 * - TBD ?
 */
SFIZZ_EXPORTED_API SFIZZ_DEPRECATED_API void sfizz_disable_logging(sfizz_synth_t* synth);

/**
 * @brief Enable logging of timings to sidecar CSV files.
 * @since 0.3.2
 *
 * @note This can produce many outputs so use with caution.
 *  Deprecated since 1.2.0.
 *
 * @param synth  The synth.
 * @param prefix The prefix.
 *
 * @par Thread-safety constraints
 * - TBD ?
 */
SFIZZ_EXPORTED_API SFIZZ_DEPRECATED_API void sfizz_set_logging_prefix(sfizz_synth_t* synth, const char* prefix);

/**
 * @brief The callback breakdown structure.
 * @note Times are in seconds.
 */
typedef struct
{
    double dispatch;
    double renderMethod;
    double data;
    double amplitude;
    double filters;
    double panning; /**< Always 0: the panning is timed with the amplitude. */
    double effects;
} sfizz_callback_breakdown_t;

/**
 * @brief Get the last callback breakdown. Call after a render method.
 *
 * @since 1.2.0
 *
 * @param synth
 * @param breakdown
 *
 * @return CallbackBreakdown
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_get_callback_breakdown(sfizz_synth_t* synth, sfizz_callback_breakdown_t* breakdown);

/**
 * @brief Shuts down the current processing, clear buffers and reset the voices.
 * @since 0.3.2
 *
 * @param synth  The synth.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_all_sound_off(sfizz_synth_t* synth);

/**
 * @brief Add external definitions prior to loading.
 * @since 0.4.0
 *
 * @note  These do not get reset by loading or resetting the synth.
 *        You need to call sfizz_clear_external_definitions() to erase them.
 *
 * @param synth  The synth.
 * @param id     The definition variable name.
 * @param value  The definition value.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API void sfizz_add_external_definitions(sfizz_synth_t* synth, const char* id, const char* value);

/**
 * @brief Clears external definitions for the next file loading.
 * @since 0.4.0
 *
 * @param synth  The synth.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API void sfizz_clear_external_definitions(sfizz_synth_t* synth);

/**
 * @brief Index out of bound error for the requested CC/key label.
 * @since 0.4.0
 */
#define SFIZZ_OUT_OF_BOUNDS_LABEL_INDEX (-1)

/**
 * @brief Get the number of key labels registered in the current sfz file.
 * @since 0.4.0
 *
 * @param synth  The synth.
 */
SFIZZ_EXPORTED_API unsigned int sfizz_get_num_key_labels(sfizz_synth_t* synth);

/**
 * @brief Get the key number for the label registered at index label_index.
 * @since 0.4.0
 *
 * @param synth        The synth.
 * @param label_index  The label index.
 *
 * @returns the number or SFIZZ_OUT_OF_BOUNDS_LABEL_INDEX if the index is out of bounds.
 */
SFIZZ_EXPORTED_API int sfizz_get_key_label_number(sfizz_synth_t* synth, int label_index);

/**
 * @brief Get the key text for the label registered at index label_index.
 * @since 0.4.0
 *
 * The text belongs to the synth, and is valid until the next call that loads an
 * SFZ file or string, even if that load fails, or until the synth is freed.
 *
 * @param synth        The synth.
 * @param label_index  The label index.
 *
 * @returns the label or @null if the index is out of bounds.
 */
SFIZZ_EXPORTED_API const char * sfizz_get_key_label_text(sfizz_synth_t* synth, int label_index);

/**
 * @brief Get the number of CC labels registered in the current sfz file
 * @since 0.4.0
 *
 * @param synth  The synth.
 */
SFIZZ_EXPORTED_API unsigned int sfizz_get_num_cc_labels(sfizz_synth_t* synth);

/**
 * @brief Get the CC number for the label registered at index label_index.
 * @since 0.4.0
 *
 * @param synth        The synth.
 * @param label_index  The label index.
 *
 * @returns the number or SFIZZ_OUT_OF_BOUNDS_LABEL_INDEX if the index is out of bounds.
 */
SFIZZ_EXPORTED_API int sfizz_get_cc_label_number(sfizz_synth_t* synth, int label_index);

/**
 * @brief Get the CC text for the label registered at index label_index.
 * @since 0.4.0
 *
 * The text belongs to the synth, and is valid until the next call that loads an
 * SFZ file or string, even if that load fails, or until the synth is freed.
 *
 * @param synth        The synth.
 * @param label_index  The label index.
 *
 * @returns the label or @null if the index is out of bounds.
 */
SFIZZ_EXPORTED_API const char * sfizz_get_cc_label_text(sfizz_synth_t* synth, int label_index);

/**
 * @brief Free a block of memory allocated by the library.
 * @brief 1.0.0
 *
 * @param ptr        The address of the memory to free.
 */
SFIZZ_EXPORTED_API void sfizz_free_memory(void* ptr);

/**
 * @addtogroup Messaging
 * @{
 */

/**
 * @brief Client for communicating with the synth engine in either direction
 * @since 1.0.0
 */
typedef struct sfizz_client_t sfizz_client_t;

/**
 * @brief Create a new messaging client
 * @since 1.0.0
 *
 * @param data         The opaque data pointer which is passed to the receiver.
 * @return             The new client.
 */
SFIZZ_EXPORTED_API sfizz_client_t* sfizz_create_client(void* data);

/**
 * @brief Destroy a messaging client
 * @since 1.0.0
 *
 * @param client       The client.
 */
SFIZZ_EXPORTED_API void sfizz_delete_client(sfizz_client_t* client);

/**
 * @brief Get the client data
 * @since 1.0.0
 *
 * @param client       The client.
 * @return             The client data.
 */
SFIZZ_EXPORTED_API void* sfizz_get_client_data(sfizz_client_t* client);

/**
 * @brief Set the function which receives reply messages from the synth engine.
 * @since 1.0.0
 *
 * @param client       The client.
 * @param receive      The pointer to the receiving function.
 */
SFIZZ_EXPORTED_API void sfizz_set_receive_callback(sfizz_client_t* client, sfizz_receive_t* receive);

/**
 * @brief Send a message to the synth engine
 * @since 1.0.0
 *
 * The messages under /regionN change the values which the region already has. They
 * can't add a CC, a filter, an EQ or an envelope to it, nor change its keys,
 * keyswitches, trigger, pedal CCs or group: change the SFZ text and load it again
 * for that. A value for a CC or an envelope that the region doesn't have is
 * ignored, with a warning in the log.
 *
 * @param synth        The synth.
 * @param client       The client sending the message.
 * @param delay        The delay of the message in the block, in samples.
 * @param path         The OSC address pattern.
 * @param sig          The OSC type tag string.
 * @param args         The OSC arguments, whose number and format is determined the type tag string.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_message(sfizz_synth_t* synth, sfizz_client_t* client, int delay, const char* path, const char* sig, const sfizz_arg_t* args);

/**
 * @brief Set the function which receives broadcast messages from the synth engine.
 * @since 1.0.0
 * @deprecated since 1.3.0: the engine never sent broadcast messages, and this
 * function has no effect. Subscribe a client to the engine events instead with
 * sfizz_subscribe(), e.g. to SFIZZ_PATH_EVENT_LOADED, SFIZZ_PATH_EVENT_KEYSWITCH,
 * or all paths under "/event/".
 *
 * @param synth        The synth.
 * @param broadcast    The pointer to the receiving function.
 * @param data         The opaque data pointer which is passed to the receiver.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API SFIZZ_DEPRECATED_API void sfizz_set_broadcast_callback(sfizz_synth_t* synth, sfizz_receive_t* broadcast, void* data);

/// @brief Subscribe a client to a log, trace or event path (see SFIZZ_PATH_LOG_*,
/// SFIZZ_PATH_TRACE_* and SFIZZ_PATH_EVENT_*).
/// @since 1.3.0
///
/// The client's receive callback is invoked synchronously from whichever thread
/// emits the message, and must therefore be real-time safe (no allocation, no
/// locks, no I/O). Trace events under "/trace/*" are emitted on the real-time
/// thread; text log messages under "/log/*" may be emitted concurrently from
/// the real-time thread, background sample-loading threads, or the control
/// thread, so live subscribers to "/log/*" must also be thread-safe. Engine
/// events under "/event/*" are emitted on the thread that caused the change:
/// SFIZZ_PATH_EVENT_LOADED on the control thread that loaded the file, and
/// SFIZZ_PATH_EVENT_KEYSWITCH on the real-time thread. The path
/// may end in "/*" to match direct children (OSC 1.0) or "//*" to match a whole
/// subtree at any depth (OSC 1.1).
/// Subscribing is what enables the corresponding messages; without a subscriber
/// the log calls have no effect.
///
/// There are two API surfaces, for two usage patterns:
///
/// 1. Live events (voice start/end/stolen, trace parameters) via subscribe().
///    The callback runs on the RT thread, so it should only copy the arguments
///    into its own lock-free structure:
///
///    @code
///    void onMessage(void* data, int delay, const char* path, const char* sig, const sfizz_arg_t* args)
///    {
///        if (!strcmp(path, SFIZZ_PATH_TRACE_VOICE_STARTED) && !strcmp(sig, "iiifi")) {
///            int32_t voiceId = args[0].i;
///            int32_t regionIndex = args[1].i;
///            int32_t note = args[2].i;
///            float velocity = args[3].f;
///            int32_t trigger = args[4].i; // 0: note-on, 1: note-off, 2: CC
///            pushToRtSafeQueue(data, delay, voiceId, regionIndex, note, velocity, trigger);
///        }
///    }
///    sfizz_client_t* client = sfizz_create_client(myData);
///    sfizz_set_receive_callback(client, &onMessage);
///    sfizz_subscribe(synth, "/trace/voice/*", client); // all voice events
///    @endcode
///
/// 2. Text log messages (/log/debug, /log/info, ...) via buffering: enable
///    sfizz_set_log_buffering_enabled(), then call sfizz_pump_log() from the
///    control thread (e.g. a timer or idle callback) to write them to a file
///    or console. This is the pattern used by the sfizz_render offline renderer;
///    the JACK client additionally subscribes to voice events and counts them on
///    the RT thread:
///
///    @code
///    void onLogRecord(void* data, const sfizz_log_record_t* record)
///    {
///        fprintf(stderr, "[%d] %.*s\n", record->delay, (int)record->length, record->text);
///    }
///    sfizz_set_log_buffering_enabled(synth, true);
///    // ... later, from the control thread:
///    sfizz_pump_log(synth, &onLogRecord, NULL);
///    @endcode
///
/// @param synth        The synth.
/// @param path         The log/trace/event path, e.g. SFIZZ_PATH_TRACE_VOICE_STARTED, "/trace/voice/*", "/event/*", or "/trace//*".
/// @param client       The client receiving the messages.
///
/// @par Thread-safety constraints
/// - @b CT: the function must be invoked from the Control thread
SFIZZ_EXPORTED_API void sfizz_subscribe(sfizz_synth_t* synth, const char* path, sfizz_client_t* client);

/**
 * @brief Unsubscribe a client from a log, trace or event path.
 * @since 1.3.0
 *
 * @param synth        The synth.
 * @param path         The log/trace/event path to unsubscribe from.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API void sfizz_unsubscribe(sfizz_synth_t* synth, const char* path);

/**
 * @brief Enable or disable buffering of text log messages (/log/debug, /log/info, ...).
 * @since 1.3.0
 *
 * When enabled and no client is subscribed to a text path, the messages are
 * buffered in a lock-free queue instead of being delivered live, and can be
 * retrieved from the control thread with sfizz_pump_log(). Buffering is
 * disabled by default.
 *
 * @param synth        The synth.
 * @param enabled      Whether to buffer text log messages.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API void sfizz_set_log_buffering_enabled(sfizz_synth_t* synth, bool enabled);

/**
 * @brief Pump the buffered text log messages to a sink.
 * @since 1.3.0
 *
 * Pops all currently buffered log records and passes them to the sink. The
 * record text is only valid during the sink call.
 *
 * @param synth        The synth.
 * @param sink         The function receiving the log records.
 * @param data         The opaque data pointer passed to the sink.
 * @return             The number of records pumped.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API int sfizz_pump_log(sfizz_synth_t* synth, sfizz_log_sink_t* sink, void* data);

/**
 * @brief Get the number of log records dropped because the buffer was full.
 * @since 1.3.0
 *
 * @param synth        The synth.
 * @return             The number of dropped log records since the synth was created.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API uint64_t sfizz_get_dropped_log_count(sfizz_synth_t* synth);

/**
 * @}
 */

#ifdef __cplusplus
}
#endif
