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
 *
 * The functions which send an event, such as a note, a CC or a tempo, take its
 * delay: its frame in the block of the next call to sfizz_render_block(),
 * starting from 0. Send the events in the order of their delays. The synth
 * applies them in the order of the calls, so an event sent after a later one
 * does not change what that one did, and can replace it.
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

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Synth handle.
 * @since 0.2.0
 */
typedef struct sfizz_synth_t sfizz_synth_t;

/**
 * @brief How sfizz_save_file() lays out the headers of the saved file.
 * @since 2.0.0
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
SFIZZ_EXPORTED_API sfizz_synth_t* sfizz_create_synth(void);

/**
 * @brief Frees an existing sfizz synth.
 * @since 0.2.0
 *
 * @param synth  The synth to destroy.
 */
SFIZZ_EXPORTED_API void sfizz_free(sfizz_synth_t* synth);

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
 * @since 2.0.0
 */
typedef struct sfizz_file_source_t sfizz_file_source_t;

/**
 * @brief How the synth reads the files of the host: the SFZ file, the files
 *        that it includes and its samples.
 * @since 2.0.0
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
 * @since 2.0.0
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
 * @since 2.0.0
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
 * @since 2.0.0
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
 * @since 2.0.0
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
 * @since 2.0.0
 *
 * This can be done right after a load. The synth keeps what it needs of the
 * source as long as it uses it.
 *
 * @param source  The source, which can be NULL.
 */
SFIZZ_EXPORTED_API void sfizz_free_file_source(sfizz_file_source_t* source);

/**
 * @brief Loads an SFZ file from the files of the host.
 * @since 2.0.0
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
 * @since 2.0.0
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
 * @since 2.0.0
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
 * @since 2.0.0
 *
 * @param synth  The synth.
 * @param path   A null-terminated string representing the path the text will
 *               be saved to, which does not need to exist. Sample and image
 *               paths are written relative to its directory, as
 *               sfizz_load_string() reads them.
 * @param mode   How the <global>, <master> and <group> headers are laid out.
 *               SFIZZ_EXPORT_GROUPS_ONLY is a good default.
 *
 * @return The text, or NULL if an argument is invalid. It belongs to the
 *         synth, and is valid until the next call to this function.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 * - @b OFF: the function cannot be invoked while a thread is calling @b RT functions
 */
SFIZZ_EXPORTED_API const char* sfizz_export_string(sfizz_synth_t* synth, const char* path, sfizz_export_mode_t mode);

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
 * @since 2.0.0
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
 * @since 2.0.0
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
 * @brief Return the number of active voices.
 *
 * Note that this function is a basic indicator and does not aim to be perfect.
 * In particular, it runs on the calling thread so voices may well start or stop
 * while the function is checking which voice is active. The count includes
 * the voices of the previous instruments that still play out after a load,
 * so it can exceed the number given to sfizz_set_num_voices().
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
 * @param synth  The synth.
 * @param delay  The delay.
 * @param pitch  The normalized pitch, in domain -1 to 1.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_hd_pitch_wheel(sfizz_synth_t* synth, int delay, float pitch);

/**
 * @brief Send a channel aftertouch (channel pressure) event.
 * @since 1.0.0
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
 * @brief Send a high-precision note on event, with a pitch that does not come
 *        from the note number.
 * @since 2.0.0
 *
 * The note number only identifies the note for the other events, such as its
 * note off. The regions are the ones of the key nearest to the pitch. The Scala
 * tuning, the tuning frequency and the stretch tuning do not apply to the note.
 *
 * @param synth         The synth.
 * @param delay         The delay at which the event occurs; this should be lower
 *                      than the size of the block in the next call to sfizz_render_block().
 * @param note_number   The note number, in domain 0 to 127.
 * @param base_pitch    The pitch in fractional MIDI keys, such as 60.5 for a
 *                      quarter tone above the middle C.
 * @param velocity      The normalized note velocity, in domain 0 to 1.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_hd_note_on_with_pitch(sfizz_synth_t* synth, int delay, int note_number, float base_pitch, float velocity);

/**
 * @brief Change the pitch of a note which plays.
 * @since 2.0.0
 *
 * The note can come from any note on function. The note keeps its regions. The
 * pitch lasts until the next note on with the same number.
 *
 * @param synth         The synth.
 * @param delay         The delay at which the event occurs; this should be lower
 *                      than the size of the block in the next call to sfizz_render_block().
 * @param note_number   The note number, in domain 0 to 127.
 * @param base_pitch    The pitch in fractional MIDI keys.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_hd_note_base_pitch(sfizz_synth_t* synth, int delay, int note_number, float base_pitch);

/**
 * @brief Send a high-precision pitch bend event to a single note.
 * @since 2.0.0
 *
 * It adds to the bend of sfizz_send_hd_pitch_wheel(), and uses the bend range of
 * the regions. It lasts over the next notes with the same number, see
 * sfizz_manage_per_note_state().
 *
 * @param synth         The synth.
 * @param delay         The delay at which the event occurs; this should be lower
 *                      than the size of the block in the next call to sfizz_render_block().
 * @param note_number   The note number, in domain 0 to 127.
 * @param pitch         The normalized pitch bend value, in domain -1 to 1.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_hd_per_note_pitch_wheel(sfizz_synth_t* synth, int delay, int note_number, float pitch);

/**
 * @brief Send a high-precision CC event to a single note.
 * @since 2.0.0
 *
 * What it does to a modulation adds to what the same CC from sfizz_send_hdcc()
 * does, or multiplies it for an amplitude. It does not switch or trigger regions, and
 * smoothccN does not apply. It lasts over the next notes with the same number, see
 * sfizz_manage_per_note_state(). Each note can have up to 16 different CCs.
 *
 * @param synth         The synth.
 * @param delay         The delay at which the event occurs; this should be lower
 *                      than the size of the block in the next call to sfizz_render_block().
 * @param note_number   The note number, in domain 0 to 127.
 * @param cc_number     The CC number.
 * @param norm_value    The normalized CC value, in domain 0 to 1.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_send_hd_per_note_hdcc(sfizz_synth_t* synth, int delay, int note_number, int cc_number, float norm_value);

/**
 * @brief Manage the CCs and the pitch bend of a single note.
 * @since 2.0.0
 *
 * @param synth         The synth.
 * @param note_number   The note number, in domain 0 to 127.
 * @param manage_flags  0x2 forgets the CCs and the pitch bend of the note, right
 *                      away. The other bits are ignored.
 *
 * @par Thread-safety constraints
 * - @b RT: the function must be invoked from the Real-time thread
 */
SFIZZ_EXPORTED_API void sfizz_manage_per_note_state(sfizz_synth_t* synth, int note_number, int manage_flags);

/**
 * @brief Send a tempo event.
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
 * @brief Set an engine option.
 *
 * The audio thread applies the value at its next call. A value out of the range
 * of the option moves to its closest bound. The options keep their values when
 * another file is loaded. Build @p value with sfizz_value_float(),
 * sfizz_value_int() or sfizz_value_bool() to match the type of the option. The
 * same paths and types work with sfizz_send_message() on the audio thread.
 *
 * | Path                               | Type      | Range         | Default | Meaning |
 * |------------------------------------|-----------|---------------|---------|---------|
 * | `/volume`                          | `f`       | -144 to 48    | 0       | Volume of the synth, in dB |
 * | `/tuning_frequency`                | `f`       | 1 to 20000    | 440     | Frequency of A4, in Hz; replaces the loaded keyboard mapping |
 * | `/scala_root_key`                  | `i`       | 0 to 127      | 60      | MIDI key of the first note of the scale; replaces the loaded keyboard mapping |
 * | `/stretch_tuning`                  | `f`       | 0 to 1        | 0       | Amount of stretch tuning, along a Railsback curve |
 * | `/sample_quality`                  | `i`       | 0 to 10       | 2       | Resampling quality |
 * | `/freewheeling_sample_quality`     | `i`       | 0 to 10       | 10      | Resampling quality when freewheeling |
 * | `/oscillator_quality`              | `i`       | 0 to 3        | 1       | Oscillator quality |
 * | `/freewheeling_oscillator_quality` | `i`       | 0 to 3        | 3       | Oscillator quality when freewheeling |
 * | `/sustain_cancels_release`         | `T`, `F`  | false or true | false   | Whether pressing the sustain pedal holds again the notes in their release; a file can replace it with `hint_sustain_cancels_release` |
 * | `/note_off_releases_oldest`        | `T`, `F`  | false or true | false   | Whether a note-off releases only the oldest held note of its key, when the key was struck again before it, instead of all of them. The note-off of a note which already ended, by itself or stolen, releases the next one. A file can replace the option with `hint_note_off_releases_oldest` |
 * | `/minimum_note_duration`           | `f`       | 0 to 10       | 0       | A note released earlier than this, in seconds, is released when it has played this long |
 * | `/legacy_levels`                   | `T`, `F`  | false or true | false   | Whether to use the levels of sfizz 1.2 and earlier; reload the file for the CC connections to change |
 * | `/retiring/instruments`            | `i`       | 0 to 8        | 4       | How many replaced instruments can play out at once after a load; 0 stops the notes on a load |
 * | `/retiring/silence_level`          | `f`       | -160 to 0     | -90     | Level, in dB, under which the effects of a replaced instrument count as silent |
 * | `/retiring/silence_time`           | `f`       | 0 to 60       | 1       | How long they stay silent, in seconds, before the replaced instrument stops |
 * | `/retiring/max_tail`               | `f`       | 0 to 600      | 30      | Longest time, in seconds, that the effects of a replaced instrument ring out |
 * | `/random_seed`                     | `i`       | 0 to 2147483647 | random  | Seed of the random values and of the noise; each synth picks one, and setting it, even to the same value, restarts the sequence |
 *
 * A new `/random_seed` is for what starts after it: the voices which already
 * sound keep their random values, and their noises and sample-and-hold LFOs go
 * on with their own sequences.
 *
 * @since 2.0.0
 *
 * @param synth  The synth.
 * @param path   The path of the option.
 * @param value  The typed value, matching the option's type.
 *
 * @return @false if this version has no such option, if the value has the wrong
 *         type, or if a float value is not a number. A host can use it to check
 *         for an option.
 *
 * @par Thread-safety constraints
 * - Any thread can call this function
 */
SFIZZ_EXPORTED_API bool sfizz_set_option(sfizz_synth_t* synth, const char* path, sfizz_value_t value);

/**
 * @brief Get the value of an engine option.
 *
 * This is the last value that the host set, or the default, even if the audio
 * thread did not apply it yet, or if the file replaces it with a hint. Loading a
 * keyboard mapping changes `/tuning_frequency` and `/scala_root_key`.
 *
 * Besides the paths of sfizz_set_option(), this reads `/num_voices` (`i`) and
 * `/preload_size` (`h`), which sfizz_set_num_voices() and
 * sfizz_set_preload_size() set.
 *
 * @since 2.0.0
 *
 * @param      synth  The synth.
 * @param      path   The path of the option.
 * @param[out] value  The typed value; unchanged if this version has no such option.
 *
 * @return @false if this version has no such option.
 *
 * @par Thread-safety constraints
 * - Any thread can call this function
 */
SFIZZ_EXPORTED_API bool sfizz_get_option(sfizz_synth_t* synth, const char* path, sfizz_value_t* value);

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
 * @since 2.0.0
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
 * @brief Ask for information about the last loaded instrument.
 *
 * The answer is written to @p value on the calling thread without allocating.
 * Any returned string (@c s) or blob data (@c b) belongs to the synth and is
 * valid until the next call that loads an SFZ file or string (even if that load
 * fails), or until the synth is freed.
 *
 * It only covers what does not change after the load; use sfizz_send_message()
 * on the audio thread for the rest, such as `/region&/...`. All paths below
 * except `/num_missing_files` and `/missing_file&` work with
 * sfizz_send_message() too.
 *
 * In these paths, `&` stands for a number, such as `/cc74/label`.
 *
 * | Path                          | Type     | Meaning |
 * |-------------------------------|----------|---------|
 * | `/num_regions`                | `i`      | Number of regions, see below |
 * | `/num_groups`                 | `i`      | Number of groups |
 * | `/num_masters`                | `i`      | Number of masters |
 * | `/num_curves`                 | `i`      | Number of curves |
 * | `/num_samples`                | `i`      | Number of preloaded samples |
 * | `/num_outputs`                | `i`      | Number of stereo outputs |
 * | `/key/slots`                  | `b`      | Keys that play a region, one bit for each key |
 * | `/key&/label`                 | `s`, `N` | Label of a key, or nothing |
 * | `/sw/last/slots`              | `b`      | Keyswitches, one bit for each key |
 * | `/sw/last/&/label`            | `s`, `N` | Label of a keyswitch, or nothing |
 * | `/octave_offset`              | `i`      | Value of `octave_offset` |
 * | `/note_offset`                | `i`      | Value of `note_offset` |
 * | `/cc/slots`                   | `b`      | CCs that the instrument uses, effects included, one bit for each CC |
 * | `/cc&/label`                  | `s`, `N` | Label of a CC, or nothing |
 * | `/cc&/default`                | `f`      | Default value of a CC, from 0 to 1 |
 * | `/sustain_or_sostenuto/slots` | `b`      | CCs used as sustain or sostenuto pedals, one bit for each CC |
 * | `/root_path`                  | `s`      | Directory of the file |
 * | `/image`                      | `s`      | Background image |
 * | `/image_controls`             | `s`      | Image of the controls |
 * | `/num_unknown_opcodes`        | `i`      | Number of unknown opcodes in the file |
 * | `/unknown_opcode&`            | `s`      | Name of an unknown opcode |
 * | `/num_missing_files`          | `i`      | Number of files that the last load did not find, see below |
 * | `/missing_file&`              | `s`      | Path of a missing file, in UTF-8 |
 *
 * The regions are all the `<region>` of the file, and the N of the
 * `/regionN/...` messages is the position in the file, starting at 0. A region
 * whose sample is missing or unreadable keeps its number but never plays, and
 * `/regionN/enabled` replies false for it.
 *
 * The missing files are the SFZ file itself, the files that it includes and the
 * samples of its regions, each one once. A load which fails also sets them. The
 * samples can change once a missing included file is there, since it can define
 * their folder or more regions: load again until nothing is missing. After a load
 * from a source, the paths are those that the source is asked for.
 *
 * @since 2.0.0
 *
 * @param      synth  The synth.
 * @param      path   The path to read.
 * @param[out] value  The typed value; unchanged if there is no answer.
 *
 * @return @false if there is no answer: this is another path, or its number is
 *         out of range.
 *
 * @par Thread-safety constraints
 * - @b CT: the function must be invoked from the Control thread
 */
SFIZZ_EXPORTED_API bool sfizz_query_instrument(sfizz_synth_t* synth, const char* path, sfizz_value_t* value);

/// @brief Subscribe a client to a log, trace or event path (see SFIZZ_PATH_LOG_*,
/// SFIZZ_PATH_TRACE_* and SFIZZ_PATH_EVENT_*).
/// @since 2.0.0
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
 * @since 2.0.0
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
 * @since 2.0.0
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
 * @since 2.0.0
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
 * @since 2.0.0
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
