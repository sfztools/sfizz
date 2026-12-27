// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

/**
  @file
  @brief sfizz public C++ API.
*/

#pragma once
#include "sfizz_message.h"
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <memory>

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

struct sfizz_synth_t;

namespace sfz
{
class Client;

namespace detail {
inline bool unpackMessageArg(char tag, const sfizz_arg_t& arg, int32_t& out) noexcept
{
    if (tag != 'i' && tag != 'c' && tag != 'r')
        return false;

    out = arg.i;
    return true;
}
inline bool unpackMessageArg(char tag, const sfizz_arg_t& arg, int64_t& out) noexcept
{
    if (tag != 'h')
        return false;

    out = arg.h;
    return true;
}
inline bool unpackMessageArg(char tag, const sfizz_arg_t& arg, float& out) noexcept
{
    if (tag != 'f')
        return false;

    out = arg.f;
    return true;
}
inline bool unpackMessageArg(char tag, const sfizz_arg_t& arg, double& out) noexcept
{
    if (tag != 'd')
        return false;

    out = arg.d;
    return true;
}
inline bool unpackMessageArg(char tag, const sfizz_arg_t& arg, const char*& out) noexcept
{
    if (tag != 's' && tag != 'S')
        return false;

    out = arg.s;
    return true;
}
inline bool unpackMessageArg(char tag, const sfizz_arg_t&, bool& out) noexcept
{
    if (tag == 'T') {
        out = true;
        return true;
    }
    if (tag == 'F') {
        out = false;
        return true;
    }
    return false;
}
inline bool unpackMessageArgsRec(const char*& sig, const sfizz_arg_t*&) noexcept
{
    return *sig == '\0';
}
template <class T, class... Rest>
bool unpackMessageArgsRec(const char*& sig, const sfizz_arg_t*& args, T& out, Rest&... rest) noexcept
{
    if (*sig == '\0' || args == nullptr)
        return false;

    if (!unpackMessageArg(*sig++, *args++, out))
        return false;

    return unpackMessageArgsRec(sig, args, rest...);
}
} // namespace detail

/**
 * @brief Unpack OSC message arguments into typed references, following the type tag string.
 * @since 1.3.0
 *
 * Supported target types: int32_t ('i','c','r'), int64_t ('h'), float ('f'),
 * double ('d'), const char* ('s','S'), bool ('T','F').
 *
 * @param sig          The OSC type tag string of the message.
 * @param args         The OSC arguments of the message.
 * @param out          The references receiving the unpacked values.
 * @return             True if all arguments were unpacked and the sig was fully consumed.
 *
 * @code
 * void onMessage(int delay, const char* path, const char* sig, const sfizz_arg_t* args)
 * {
 *     if (std::string_view(path) == SFIZZ_PATH_TRACE_VOICE_STARTED) {
 *         int32_t voiceId, regionIndex, note, trigger; float velocity;
 *         if (sfz::unpackMessageArgs(sig, args, voiceId, regionIndex, note, velocity, trigger))
 *             ...
 *     }
 * }
 * @endcode
 */
template <class... T>
bool unpackMessageArgs(const char* sig, const sfizz_arg_t* args, T&... out) noexcept
{
    if (sig == nullptr)
        return false;

    const char* s = sig;
    const sfizz_arg_t* a = args;
    return detail::unpackMessageArgsRec(s, a, out...);
}
/**
 * @brief An open file of a HostFileSource. Used by one thread at a time.
 * @since 1.3.0
 */
class SFIZZ_EXPORTED_API HostFile
{
public:
    virtual ~HostFile() = default;

    /**
     * @brief Read up to @p count bytes from @p offset, which may be past the end.
     *
     * @return The number of bytes read, which can be less than asked for, 0 at
     *         the end of the file, or -1 on error.
     */
    virtual int64_t read(uint64_t offset, void* buffer, size_t count) = 0;

    /**
     * @brief Get the size in bytes, or -1 on error.
     */
    virtual int64_t size() = 0;
};

/**
 * @brief Files that the host gives to the synth, where the synth cannot open
 * them by path: the SFZ file, the files that it includes and its samples.
 * @since 1.3.0
 *
 * The paths that the synth asks for start from the path given to
 * Sfizz::loadSfzFile() or Sfizz::loadSfzString(). When loading "Piano/main.sfz",
 * its sample "../Samples/a.wav" is asked for as "Samples/a.wav". They are in
 * UTF-8 and separated by slashes, and they are not URLs. The current directory
 * plays no part.
 *
 * The synth calls resolve() on the control thread, in the functions which load
 * an SFZ file and in Sfizz::setPreloadSize(). It calls open() and uses the files
 * there and on its background threads too, possibly several at once, as long as
 * an instrument loaded from the source plays: the samples stream from their
 * files, which are opened again when needed. When freewheeling, the thread which
 * renders can also do it. The audio thread never does it in live mode. If synths
 * with different control threads share a source, they can also call resolve() at
 * the same time.
 *
 * These functions must not throw, nor call the synth.
 *
 * The synth keeps the source while it needs it, and may release it on one of
 * its background threads, some time after the instrument was replaced. Two loads
 * from the same source share the samples that they have in common.
 */
class SFIZZ_EXPORTED_API HostFileSource
{
public:
    virtual ~HostFileSource() = default;

    /**
     * @brief Find a file from its path. It is called several times for the same
     * file, so it should be fast.
     *
     * @param path    The path of the file, as described above.
     * @param id      What to give to open() for this file, which is the path
     *                unless this function changes it. It must be the same each
     *                time, and tell the files apart. For samples it should end
     *                with the file name: the headerless formats are only known
     *                by it.
     * @param version A number that changes with the content of the file, such
     *                as a modification time, or 0 if this is not known. A load
     *                does not read a sample again if it is still in memory with
     *                the same number, so with a constant number it can miss a
     *                change of the file.
     *
     * @return @false if there is no such file.
     */
    virtual bool resolve(const std::string& path, std::string& id, int64_t& version) = 0;

    /**
     * @brief Open a file, or return null if it cannot be read.
     *
     * @param id The identifier given by resolve().
     */
    virtual std::unique_ptr<HostFile> open(const std::string& id) = 0;
};

/**
 * @brief Files in memory, to load an instrument from.
 * @since 1.3.0
 *
 * The files are found with another casing if the exact path does not exist, as
 * they are in the file system.
 *
 * The functions can be called from any thread, including while an instrument
 * plays from these files.
 */
class SFIZZ_EXPORTED_API MemoryFileSource : public HostFileSource
{
public:
    MemoryFileSource();
    ~MemoryFileSource() override;
    MemoryFileSource(const MemoryFileSource&) = delete;
    MemoryFileSource& operator=(const MemoryFileSource&) = delete;

    /**
     * @brief Add a file, or replace the one with the same path. Load the
     * instrument again after replacing one of its files: until then, its
     * samples can stream from the new file.
     *
     * @param path The path of the file, in UTF-8.
     * @param data The content of the file, which is copied.
     * @param size The size of the content in bytes.
     */
    void addFile(const std::string& path, const void* data, size_t size);

    /**
     * @brief Remove a file. The samples that stream from it then only play
     * what is already loaded.
     *
     * @return @false if there is no file with this exact path.
     */
    bool removeFile(const std::string& path);

    bool resolve(const std::string& path, std::string& id, int64_t& version) override;
    std::unique_ptr<HostFile> open(const std::string& id) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

/**
 * @brief Synthesizer for SFZ instruments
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
class SFIZZ_EXPORTED_API Sfizz
{
public:
    /**
     * @brief Construct a new Sfizz object.
     *
     * The synth by default is set at 48 kHz and a block size of 1024.
     * You should change these values if they are not suited to your application.
     */
    Sfizz();
    ~Sfizz();

    /**
     * @brief Move constructor.
     */
    Sfizz(Sfizz&& other) noexcept;

    /**
     * @brief Move assignment operator.
     */
    Sfizz& operator=(Sfizz&& other) noexcept;

    Sfizz(const Sfizz& other) = delete;
    Sfizz& operator=(const Sfizz& other) = delete;

    /**
     * @brief Reference an existing synth handle.
     */
    explicit Sfizz(sfizz_synth_t* synth);

    /**
     * @brief Get the synth handle.
     */
    sfizz_synth_t* handle() const noexcept { return synth; }

    /**
     * @brief Processing mode.
     * @since 0.4.0
     */
    enum ProcessMode {
        ProcessLive,
        ProcessFreewheeling,
    };

    /**
     * @brief Replace the current instrument with a new SFZ file.
     *
     * The notes that play keep playing on the previous instrument until they
     * end, and its effects ring out; new notes play on the new instrument.
     * Up to 4 previous instruments play out at once by default (OSC
     * /retiring/instruments); past that, the switch stops the oldest one.
     *
     * The load runs while the audio thread plays: the synth switches to the
     * new instrument at the next @b RT call, and the getters show it at once.
     * The MIDI state the instrument sets (set_ccN) and its hints take effect
     * at the switch.
     *
     * Loading the path of the previous load again keeps the CCs that the host
     * sent, the keyswitch that the player chose if the file still has it, and
     * the round robin positions. Replacing it by another path sets all the CCs
     * to the defaults of the new file, so send the ones to restore after the
     * load, and starts from its sw_default.
     *
     * @since 0.2.0
     *
     * @param path The path to the file to load, as string.
     *
     * @return @false if the file was not found or no regions were loaded,
     *         @true otherwise.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    bool loadSfzFile(const std::string& path);

    /**
     * @brief Replace the current instrument with an SFZ document from memory.
     *
     * This is similar to loadSfzFile() in functionality.
     * This accepts a virtual path name for the imaginary sfz file, which is not
     * required to exist on disk. The purpose of the virtual path is to locate
     * samples with relative paths.
     *
     * @since 0.4.0
     *
     * @param path The virtual path of the SFZ file, as string.
     * @param text The contents of the virtual SFZ file.
     *
     * @return @false if no regions were loaded, @true otherwise.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    bool loadSfzString(const std::string& path, const std::string& text);

    /**
     * @brief Replace the current instrument with a new SFZ file, read from the
     * files of the host.
     *
     * This is similar to loadSfzFile() without a source, but the SFZ file, the
     * files that it includes and its samples all come from the source.
     * shouldReloadFile() does not see the changes of these files.
     *
     * @since 1.3.0
     *
     * @param path   The path of the SFZ file in the source.
     * @param source Where to read the files from.
     *
     * @return @false if the file was not found, no regions were loaded, or the
     *         source is null, @true otherwise.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    bool loadSfzFile(const std::string& path, std::shared_ptr<HostFileSource> source);

    /**
     * @brief Replace the current instrument with an SFZ document from memory,
     * whose included files and samples are read from the files of the host.
     *
     * @since 1.3.0
     *
     * @param path   The virtual path of the SFZ file in the source, where it is
     *               not required to exist.
     * @param text   The contents of the virtual SFZ file.
     * @param source Where to read the other files from.
     *
     * @return @false if no regions were loaded or the source is null, @true
     *         otherwise.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    bool loadSfzString(const std::string& path, const std::string& text, std::shared_ptr<HostFileSource> source);

    /**
     * @brief How saveSfzFile() lays out the headers of the saved file.
     * @since 1.3.0
     */
    enum class ExportMode {
        //! Only <region> headers, each with all of its opcodes. The polyphony
        //! limits of <global>, <master> and <group> headers are lost.
        Flat,
        //! A <group> for each loaded group, holding the opcodes all of its
        //! regions share. <global> and <master> are only written to keep
        //! their polyphony limits.
        GroupsOnly,
        //! The loaded <global>, <master> and <group> headers, each holding
        //! the opcodes that all of the regions below it share.
        OriginalStructure,
    };

    /**
     * @brief Saves the loaded instrument to an SFZ file.
     *
     * The file is written from the regions as they are now, including the
     * changes made after loading. It is a single file without #define or
     * #include, and opcodes left at their default value are not written.
     * Sample and image paths are written relative to the saved file. Loading
     * the saved file gives back the same instrument.
     *
     * @since 1.3.0
     *
     * @param path The path of the file to write, as string.
     * @param mode How the <global>, <master> and <group> headers are laid out.
     *
     * @return @true when the file was written,
     *         @false if it could not be written.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     * - @b OFF: the function cannot be invoked while a thread is calling @b RT functions
     */
    bool saveSfzFile(const std::string& path, ExportMode mode = ExportMode::GroupsOnly) const;

    /**
     * @brief Writes the loaded instrument as SFZ text, like saveSfzFile(),
     *        for callers that store the text themselves.
     *
     * @since 1.3.0
     *
     * @param path The path the text will be saved to, which does not need to
     *             exist. Sample and image paths are written relative to its
     *             directory, as loadSfzString() reads them.
     * @param mode How the <global>, <master> and <group> headers are laid out.
     *
     * @return The SFZ text.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     * - @b OFF: the function cannot be invoked while a thread is calling @b RT functions
     */
    std::string exportSfzString(const std::string& path, ExportMode mode = ExportMode::GroupsOnly) const;

    /**
     * @brief Sets the tuning from a Scala file loaded from the file system.
     *
     * It can run while the audio thread renders. The new notes use the tuning
     * from the next @b RT call, and the notes that play keep their pitch.
     *
     * @since 0.4.0
     *
     * @param path The path to the file in Scala format.
     *
     * @return @true when tuning scale loaded OK,
     *         @false if some error occurred.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    bool loadScalaFile(const std::string& path);

    /**
     * @brief Sets the tuning from a Scala file loaded from memory.
     *
     * It can run while the audio thread renders. The new notes use the tuning
     * from the next @b RT call, and the notes that play keep their pitch.
     *
     * @since 0.4.0
     *
     * @param text The contents of the file in Scala format.
     *
     * @return @true when tuning scale loaded OK,
     *         @false if some error occurred.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    bool loadScalaString(const std::string& text);

    /**
     * @brief Sets the keyboard mapping from a KBM file loaded from the file system.
     *
     * It can run while the audio thread renders. The new notes use the tuning
     * from the next @b RT call, and the notes that play keep their pitch.
     *
     * @param path The path to the file in KBM format.
     *
     * @return @true when keyboard mapping loaded OK,
     *         @false if some error occurred.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    bool loadKbmFile(const std::string& path);

    /**
     * @brief Sets the keyboard mapping from a KBM file loaded from memory.
     *
     * It can run while the audio thread renders. The new notes use the tuning
     * from the next @b RT call, and the notes that play keep their pitch.
     *
     * @param text The contents of the file in KBM format.
     *
     * @return @true when keyboard mapping loaded OK,
     *         @false if some error occurred.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    bool loadKbmString(const std::string& text);

    /**
     * @brief Sets the scala root key.
     *
     * @since 0.4.0
     *
     * @param rootKey The MIDI number of the Scala root key (default 60 for C4).
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void setScalaRootKey(int rootKey);

    /**
     * @brief Gets the scala root key.
     * @since 0.4.0
     *
     * @return The MIDI number of the Scala root key (default 60 for C4).
     */
    int getScalaRootKey() const;

    /**
     * @brief Sets the reference tuning frequency.
     *
     * @since 0.4.0
     *
     * @param frequency The frequency which indicates where standard tuning A4 is (default 440 Hz).
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void setTuningFrequency(float frequency);

    /**
     * @brief Gets the reference tuning frequency.
     * @since 0.4.0
     *
     * @return The frequency which indicates where standard tuning A4 is (default 440 Hz).
     */
    float getTuningFrequency() const;

    /**
     * @brief Configure stretch tuning using a predefined parametric Railsback curve.
     *
     * A ratio 1/2 is supposed to match the average piano; 0 disables (the default).
     *
     * @since 0.4.0
     *
     * @param ratio The parameter in domain 0-1.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void loadStretchTuningByRatio(float ratio);

    /**
     * @brief Return the current number of regions loaded.
     *
     * This counts every `<region>` of the file, and the N in the `/regionN/...`
     * messages is its 0-based position in the file. A region whose sample is
     * missing or unreadable keeps its number but never plays, and
     * `/regionN/enabled` replies false for it.
     * @since 0.2.0
     */
    int getNumRegions() const noexcept;

    /**
     * @brief Return the current number of groups loaded.
     * @since 0.2.0
     */
    int getNumGroups() const noexcept;

    /**
     * @brief Return the current number of masters loaded.
     * @since 0.2.0
     */
    int getNumMasters() const noexcept;

    /**
     * @brief Return the current number of curves loaded.
     * @since 0.2.0
     */
    int getNumCurves() const noexcept;

    /**
     * @brief Return a list of unsupported opcodes, if any.
     * @since 0.2.0
     */
    const std::vector<std::string>& getUnknownOpcodes() const noexcept;

    /**
     * @brief Return the paths of the files that the last load did not find.
     *
     * These are the SFZ file itself, the files that it includes and the samples
     * of its regions, each one once. A load which fails also sets them. The
     * samples can change once a missing included file is there, since it can
     * define their folder or more regions. After a load from a source, the
     * paths are those that the source is asked for.
     *
     * The list is valid until the next call that loads an SFZ file or string.
     *
     * @since 1.3.0
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    const std::vector<std::string>& getMissingFiles() const noexcept;

    /**
     * @brief Return the number of preloaded samples in the synth.
     * @since 0.2.0
     */
    size_t getNumPreloadedSamples() const noexcept;

    /**
     * @brief Set the maximum size of the blocks for the callback.
     *
     * The actual size can be lower in each callback but should not be larger
     * than this value.
     *
     * Another thread can load a file, or change the number of voices or the
     * preload size, at the same time: this does not wait for it.
     *
     * @since 0.2.0
     *
     * @param samplesPerBlock The number of samples per block.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     * - @b OFF: the function cannot be invoked while a thread is calling @b RT functions
     */
    void setSamplesPerBlock(int samplesPerBlock) noexcept;

    /**
     * @brief Set the sample rate.
     *
     * If you do not call it it is initialized to `sfz::config::defaultSampleRate`.
     *
     * Another thread can load a file, or change the number of voices or the
     * preload size, at the same time: this does not wait for it.
     *
     * @since 0.2.0
     *
     * @param sampleRate The sample rate.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     * - @b OFF: the function cannot be invoked while a thread is calling @b RT functions
     */
    void setSampleRate(float sampleRate) noexcept;

    /**
     * @brief Get the default resampling quality.
     *
     * This is the quality setting which the engine uses when the instrument
     * does not use the opcode `sample_quality`. The engine uses distinct
     * default quality settings for live mode and freewheeling mode,
     * which both can be accessed by the means of this function.
     * @since 0.4.0
     *
     * @param[in] mode  The processing mode.
     *
     * @return The sample quality for the given mode, in the range 0 to 10.
     */
    int getSampleQuality(ProcessMode mode);

    /**
     * @brief Set the default resampling quality.
     *
     * This is the quality setting which the engine uses when the instrument
     * does not use the opcode `sample_quality`. The engine uses distinct
     * default quality settings for live mode and freewheeling mode,
     * which both can be accessed by the means of this function.
     *
     * @since 0.4.0
     *
     * @param[in] mode    The processing mode.
     * @param[in] quality The desired sample quality, in the range 0 to 10.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void setSampleQuality(ProcessMode mode, int quality);

    /**
     * @brief Get the default oscillator quality.
     *
     * This is the quality setting which the engine uses when the instrument
     * does not use the opcode `oscillator_quality`. The engine uses distinct
     * default quality settings for live mode and freewheeling mode,
     * which both can be accessed by the means of this function.
     * @since 1.0.0
     *
     * @param[in] mode  The processing mode.
     *
     * @return The oscillator quality for the given mode, in the range 0 to 3.
     */
    int getOscillatorQuality(ProcessMode mode);

    /**
     * @brief Set the default oscillator quality.
     *
     * This is the quality setting which the engine uses when the instrument
     * does not use the opcode `oscillator_quality`. The engine uses distinct
     * default quality settings for live mode and freewheeling mode,
     * which both can be accessed by the means of this function.
     *
     * @since 1.0.0
     *
     * @param[in] mode    The processing mode.
     * @param[in] quality The desired oscillator quality, in the range 0 to 3.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void setOscillatorQuality(ProcessMode mode, int quality);

    /**
     * @brief Set whether pressing the sustain pedal cancels the release stage.
     * It can be called while the audio thread renders; the audio thread
     * applies it at its next call.
     *
     * @since 1.2.0
     *
     * @param value
     */
    void setSustainCancelsRelease(bool value);

    /**
     * @brief Use the levels of sfizz 1.2 and earlier: +3dB make-up gain per
     * pan stage, equal-power width, CC11 connected to amplitude by default,
     * and CC7 and CC10 controlling the volume and the pan unless a region
     * uses them. The CC connections change on the next file load. Hosts can
     * turn it on for projects saved with older versions.
     * It can be called while the audio thread renders; the audio thread
     * applies it at its next call.
     *
     * @since 1.3.0
     *
     * @param value
     */
    void setLegacyLevels(bool value);

    /**
     * @brief Whether the levels of sfizz 1.2 and earlier are used
     *
     * @since 1.3.0
     */
    bool getLegacyLevels() const noexcept;

    /**
     * @brief Set the minimum duration of a note, in seconds. A note released
     * earlier has its release postponed until it has played this long, so
     * very short notes from pads or sequencers stay audible. 0 (the default)
     * disables it.
     *
     * @since 1.3.0
     *
     * @param duration the duration in seconds, between 0 and 10.
     */
    void setMinimumNoteDuration(float duration) noexcept;

    /**
     * @brief Get the minimum duration of a note, in seconds.
     *
     * @since 1.3.0
     */
    float getMinimumNoteDuration() const noexcept;

    /**
     * @brief Return the current value for the volume, in dB.
     * @since 0.2.0
     */
    float getVolume() const noexcept;

     /**
     * @brief Set the value for the volume.
     *
     * This value will be clamped within `sfz::default::volumeRange`.
     *
     * @since 0.2.0
     *
     * @param volume The new volume.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void setVolume(float volume) noexcept;

    /**
     * @brief Send a note on event to the synth.
     * @since 0.2.0
     *
     * This command should be delay-ordered with all other midi-type events
     * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
     * synth is undefined.
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param noteNumber the midi note number, in domain 0 to 127.
     * @param velocity the midi note velocity, in domain 0 to 127.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void noteOn(int delay, int noteNumber, int velocity) noexcept;

    /**
     * @brief Send a high-precision note on event to the synth.
     * @since 1.0.0
     *
     * This command should be delay-ordered with all other midi-type events
     * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
     * synth is undefined.
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param noteNumber the midi note number, in domain 0 to 127.
     * @param velocity the normalized midi note velocity, in domain 0 to 1.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void hdNoteOn(int delay, int noteNumber, float velocity) noexcept;

    /**
     * @brief Send a note off event to the synth.
     * @since 0.2.0
     *
     * This command should be delay-ordered with all other midi-type events
     * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
     * synth is undefined.
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param noteNumber the midi note number, in domain 0 to 127.
     * @param velocity the midi note velocity, in domain 0 to 127.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void noteOff(int delay, int noteNumber, int velocity) noexcept;

    /**
     * @brief Send a note off event to the synth.
     * @since 1.0.0
     *
     * This command should be delay-ordered with all other midi-type events
     * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
     * synth is undefined.
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param noteNumber the midi note number, in domain 0 to 127.
     * @param velocity the normalized midi note velocity, in domain 0 to 1.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void hdNoteOff(int delay, int noteNumber, float velocity) noexcept;

    /**
     * @brief Send a CC event to the synth
     * @since 0.2.0
     *
     * This command should be delay-ordered with all other midi-type events
     * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
     * synth is undefined.
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param ccNumber the cc number, in domain 0 to 127.
     * @param ccValue the cc value, in domain 0 to 127.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void cc(int delay, int ccNumber, int ccValue) noexcept;

    /**
     * @brief Send a high precision CC event to the synth
     * @since 0.4.0
     *
     * This command should be delay-ordered with all other midi-type events
     * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
     * synth is undefined.
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param ccNumber the cc number, in domain 0 to 127.
     * @param normValue the normalized cc value, in domain 0 to 1.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void hdcc(int delay, int ccNumber, float normValue) noexcept;

    /**
     * @brief Send a program change event to the synth
     * @since 1.2.0
     *
     * This command should be delay-ordered with all other midi-type events
     * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
     * synth is undefined.
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param program the cc number, in domain 0 to 127.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void programChange(int delay, int program) noexcept;

    /**
     * @brief Send a high precision CC automation to the synth
     *
     * This updates the CC value known to the synth, but without performing
     * additional MIDI-specific interpretations. (eg. the CC 120 and up)
     *
     * This command should be delay-ordered with all other midi-type events
     * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
     * synth is undefined.
     *
     * @since 1.0.0
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param ccNumber the cc number, in domain 0 to 127.
     * @param normValue the normalized cc value, in domain 0 to 1.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void automateHdcc(int delay, int ccNumber, float normValue) noexcept;

    /**
     * @brief Send a pitch bend event to the synth
     *
     * This command should be delay-ordered with all other midi-type events
     * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
     * synth is undefined.
     *
     * @since 0.2.0
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param pitch the pitch value centered between -8192 and 8192.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void pitchWheel(int delay, int pitch) noexcept;

    /**
     * @brief Send a high-precision pitch bend event to the synth
     *
     * This command should be delay-ordered with all other midi-type events
     * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
     * synth is undefined.
     *
     * @since 1.0.0
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param pitch the normalized pitch, in domain -1 to 1.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void hdPitchWheel(int delay, float pitch) noexcept;

    /**
     * @brief Send an aftertouch event to the synth.
     *
     * This command should be delay-ordered with all other midi-type events
     * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
     * synth is undefined.
     *
     * @since 0.2.0
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param aftertouch the aftertouch value, in domain 0 to 127.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    SFIZZ_DEPRECATED_API void aftertouch(int delay, int aftertouch) noexcept;

    /**
     * @brief Send a channel aftertouch (channel pressure) event to the synth.
     *
     * This command should be delay-ordered with all other midi-type events
     * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
     * synth is undefined.
     *
     * @since 0.2.0
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param aftertouch the aftertouch value, in domain 0 to 127.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void channelAftertouch(int delay, int aftertouch) noexcept;

    /**
     * @brief Send a high-precision aftertouch event to the synth.
     *
     * This command should be delay-ordered with all other midi-type events
     * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
     * synth is undefined.
     *
     * @since 1.0.0
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param aftertouch the normalized aftertouch value, in domain 0 to 1.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void hdChannelAftertouch(int delay, float aftertouch) noexcept;

    /**
     * @brief Send a polyphonic aftertouch event to the synth.
     *        This feature is experimental and needs more testing in the internal engine.
     *
     * This command should be delay-ordered with all other midi-type events
     * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
     * synth is undefined.
     *
     * @since 1.0.0
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param noteNumber the note number, in domain 0 to 127.
     * @param aftertouch the aftertouch value, in domain 0 to 127.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void polyAftertouch(int delay, int noteNumber, int aftertouch) noexcept;

    /**
     * @brief Send a high-precision polyphonic aftertouch event to the synth.
     *        This feature is experimental and needs more testing in the internal engine.
     *
     * This command should be delay-ordered with all other midi-type events
     * (notes, CCs, aftertouch and pitch-wheel), otherwise the behavior of the
     * synth is undefined.
     *
     * @since 1.0.0
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param noteNumber the note number, in domain 0 to 127.
     * @param aftertouch the normalized aftertouch value, in domain 0 to 1.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void hdPolyAftertouch(int delay, int noteNumber, float aftertouch) noexcept;

    /**
     * @brief Send a tempo event to the synth.
     *
     * This command should be delay-ordered with all other time/signature commands, namely
     * tempo(), timeSignature(), timePosition(), and playbackState(), otherwise the behavior
     * of the synth is undefined.
     *
     * @since 0.2.0
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param secondsPerBeat the new period of the beat.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    SFIZZ_DEPRECATED_API void tempo(int delay, float secondsPerBeat) noexcept;

    /**
     * @brief Send a tempo event to the synth.
     *
     * This command should be delay-ordered with all other time/signature commands, namely
     * tempo(), timeSignature(), timePosition(), and playbackState(), otherwise the behavior
     * of the synth is undefined.
     *
     * @since 1.0.0
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param beatsPerMinute the new tempo, in beats per minute.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void bpmTempo(int delay, float beatsPerMinute) noexcept;

    /**
     * @brief Send the time signature.
     *
     * This command should be delay-ordered with all other time/signature commands, namely
     * tempo(), timeSignature(), timePosition(), and playbackState(), otherwise the behavior
     * of the synth is undefined.
     *
     * @since 0.5.0
     *
     * @param delay       The delay.
     * @param beatsPerBar The number of beats per bar, or time signature numerator.
     * @param beatUnit    The note corresponding to one beat, or time signature denominator.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void timeSignature(int delay, int beatsPerBar, int beatUnit);

    /**
     * @brief Send the time position.
     *
     * This command should be delay-ordered with all other time/signature commands, namely
     * tempo(), timeSignature(), timePosition(), and playbackState(), otherwise the behavior
     * of the synth is undefined.
     *
     * @since 0.5.0
     *
     * @param delay   The delay.
     * @param bar     The current bar.
     * @param barBeat The fractional position of the current beat within the bar.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void timePosition(int delay, int bar, double barBeat);

    /**
     * @brief Send the playback state.
     *
     * This command should be delay-ordered with all other time/signature commands, namely
     * tempo(), timeSignature(), timePosition(), and playbackState(), otherwise the behavior
     * of the synth is undefined.
     *
     * @since 0.5.0
     *
     * @param delay         The delay.
     * @param playbackState The playback state, 1 if playing, 0 if stopped.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void playbackState(int delay, int playbackState);

    /**
     * @brief Render an block of audio data in the buffer.
     *
     * This call will reset the synth in its waiting state for the next batch
     * of events. The buffers must be float[numSamples][numOutputs * 2].
     *
     * @since 0.2.0
     *
     * @param buffers the buffers to write the next block into.
     * @param numFrames the number of stereo frames in the block.
     * @param numOutputs the number of stereo outputs.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void renderBlock(float** buffers, size_t numFrames, int numOutputs = 1) noexcept;

    /**
     * @brief Return the number of active voices.
     *
     * The count includes the voices of the previous instruments that
     * still play out after a load, so it can exceed getNumVoices().
     * @since 0.2.0
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread, or
     *   while no thread calls @b RT functions
     */
    int getNumActiveVoices() const noexcept;

    /**
     * @brief Return the total number of voices in the synth (the polyphony).
     * @since 0.2.0
     */
    int getNumVoices() const noexcept;

    /**
     * @brief Change the number of voices (the polyphony).
     *
     * The change applies at the next @b RT call, and the notes that play go
     * on: with a lower number, they can exceed it until they end.
     * @since 0.2.0
     *
     * @param numVoices The number of voices.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    void setNumVoices(int numVoices) noexcept;

    /**
     * @brief Set the oversampling factor to a new value.
     *
     * @deprecated Since 1.0 this does nothing and is kept for API/ABI compatibility.
     *
     *
     * @since 0.2.0
     *
     * @param factor The oversampling factor.
     *
     * @return @true if the factor did indeed change, @false otherwise.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     * - @b OFF: the function cannot be invoked while a thread is calling @b RT functions
     */
    SFIZZ_DEPRECATED_API bool setOversamplingFactor(int factor) noexcept;

    /**
     * @brief Return the current oversampling factor.
     * @since 0.2.0
     *
     * @deprecated Since 1.0 this does nothing and is kept for API/ABI compatibility.
     *
     */
    SFIZZ_DEPRECATED_API int getOversamplingFactor() const noexcept;

    /**
     * @brief Set the preloaded file size.
     *
     * This reads the start of the samples again, and can take a long time to
     * return. The notes that play go on, and the notes started after the next
     * @b RT call use the new data.
     * @since 0.2.0
     *
     * @param preloadSize  The preload size.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    void setPreloadSize(uint32_t preloadSize) noexcept;

    /**
     * @brief Return the current preloaded file size.
     * @since 0.2.0
     */
    uint32_t getPreloadSize() const noexcept;

    /**
     * @brief Return the number of allocated buffers.
     * @since 0.2.0
     */
    int getAllocatedBuffers() const noexcept;

    /**
     * @brief Return the number of bytes allocated through the buffers.
     * @since 0.2.0
     */
    int getAllocatedBytes() const noexcept;

    /**
     * @brief Enable freewheeling on the synth.
     *
     * This will wait for background loaded files to finish loading
     * before each render callback to ensure that there will be no dropouts.
     *
     * @since 0.2.0
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void enableFreeWheeling() noexcept;

    /**
     * @brief Disable freewheeling on the synth.
     *
     * You should disable freewheeling before live use of the plugin
     * otherwise the audio thread will lock.
     *
     * @since 0.2.0
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void disableFreeWheeling() noexcept;

    /**
     * @brief Check if the SFZ should be reloaded.
     *
     * Depending on the platform this can create file descriptors.
     *
     * @since 0.2.0
     *
     * @return @true if any included files (including the root file) have
     *         been modified since the sfz file was loaded, @false otherwise.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    bool shouldReloadFile();

    /**
     * @brief Check if the tuning (scala) file should be reloaded.
     *
     * Depending on the platform this can create file descriptors.
     *
     * @since 0.4.0
     *
     * @return @true if a scala file has been loaded and has changed, @false otherwise.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    bool shouldReloadScala();

    /**
     * @brief Check if the keyboard mapping (KBM) file should be reloaded.
     *
     * Depending on the platform this can create file descriptors.
     *
     * @return @true if a KBM file has been loaded and has changed, @false otherwise.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    bool shouldReloadKbm();

    /**
     * @brief Enable logging of timings to sidecar CSV files.
     * @since 0.3.0
     *
     * @note This can produce many outputs so use with caution.
     *
     * @param prefix the file prefix to use for logging.
     *
     * @par Thread-safety constraints
     * - TBD ?
     */
    SFIZZ_DEPRECATED_API void enableLogging() noexcept;

    /**
     * @brief Enable logging of timings to sidecar CSV files.
     *
     * @since 0.3.2
     *
     * @note This can produce many outputs so use with caution.
     * Deprecated since 1.2.0
     *
     * @param prefix the file prefix to use for logging.
     *
     * @par Thread-safety constraints
     * - TBD ?
     */
    SFIZZ_DEPRECATED_API void enableLogging(const std::string& prefix) noexcept;

    /**
     * @brief Set the logging prefix.
     *
     * @since 0.3.2
     * @note Deprecated since 1.2.0
     *
     * @param prefix
     *
     *
     * @par Thread-safety constraints
     * - TBD ?
     */
    SFIZZ_DEPRECATED_API void setLoggingPrefix(const std::string& prefix) noexcept;

    /**
     * @brief Disable logging of timings to sidecar CSV files.
     *
     * @since 0.3.0
     * @note Deprecated since 1.2.0
     *
     * @par Thread-safety constraints
     * - TBD ?
     */
    SFIZZ_DEPRECATED_API void disableLogging() noexcept;

    struct CallbackBreakdown
    {
        double dispatch;
        double renderMethod;
        double data;
        double amplitude;
        double filters;
        double panning; //!< Always 0: the panning is timed with the amplitude.
        double effects;
    };

    /**
     * @brief Get the last callback breakdown. Call after a render method.
     *
     * @since 1.2.0
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     *
     * @return CallbackBreakdown
     */
    CallbackBreakdown getCallbackBreakdown() noexcept;

    /**
     * @brief Shuts down the current processing, clear buffers and reset the voices.
     *
     * @since 0.3.2
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void allSoundOff() noexcept;

    /**
     * @brief Add external definitions prior to loading.
     *
     * @since 0.4.0
     *
     * @note These do not get reset by loading or resetting the synth.
     * You need to call clearExternalDefintions() to erase them.
     *
     * @param id    The definition variable name.
     * @param value The definition value.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    void addExternalDefinition(const std::string& id, const std::string& value);

    /**
     * @brief Clears external definitions for the next file loading.
     *
     * @since 0.4.0
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    void clearExternalDefinitions();

    /**
     * @brief Get the key labels, if any.
     * @since 0.4.0
     */
    const std::vector<std::pair<uint8_t, std::string>>& getKeyLabels() const noexcept;

    /**
     * @brief Get the CC labels, if any.
     * @since 0.4.0
     */
    const std::vector<std::pair<uint16_t, std::string>>& getCCLabels() const noexcept;

    /**
     * @addtogroup Messaging
     * @{
     */

private:
    struct ClientDeleter {
        void operator()(Client *client) const noexcept;
    };

public:
//! @cond Doxygen_Suppress
    using ClientPtr = std::unique_ptr<Client, ClientDeleter>;
//! @endcond

    /**
     * @brief Create a new messaging client
     * @since 1.0.0
     *
     * @param data         The opaque data pointer which is passed to the receiver.
     * @return             The new client.
     */
    static ClientPtr createClient(void* data);

    /**
     * @brief Get the client data
     * @since 1.0.0
     *
     * @param client       The client.
     * @return             The client data.
     */
    static void* getClientData(Client& client);

    /**
     * @brief Set the function which receives reply messages from the synth engine.
     * @since 1.0.0
     *
     * @param client       The client.
     * @param receive      The pointer to the receiving function.
     */
    static void setReceiveCallback(Client& client, sfizz_receive_t* receive);

    /**
     * @brief Send a message to the synth engine
     *
     * The messages under /regionN change the values which the region already has.
     * They can't add a CC, a filter, an EQ or an envelope to it, nor change its
     * keys, keyswitches, trigger, pedal CCs or group: change the SFZ text and load
     * it again for that. A value for a CC or an envelope that the region doesn't
     * have is ignored, with a warning in the log.
     *
     * @since 1.0.0
     *
     * @param client       The client sending the message.
     * @param delay        The delay of the message in the block, in samples.
     * @param path         The OSC address pattern.
     * @param sig          The OSC type tag string.
     * @param args         The OSC arguments, whose number and format is determined the type tag string.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    void sendMessage(Client& client, int delay, const char* path, const char* sig, const sfizz_arg_t* args);

    /**
     * @brief Set the function which receives broadcast messages from the synth engine.
     *
     * @since 1.0.0
     *
     * @deprecated since 1.3.0: the engine never sent broadcast messages, and
     * this function has no effect. Subscribe a client to the engine events
     * instead with subscribe(), e.g. to SFIZZ_PATH_EVENT_LOADED,
     * SFIZZ_PATH_EVENT_KEYSWITCH, or all paths under "/event/".
     *
     * @param broadcast    The pointer to the receiving function.
     * @param data         The opaque data pointer which is passed to the receiver.
     *
     * @par Thread-safety constraints
     * - @b RT: the function must be invoked from the Real-time thread
     */
    SFIZZ_DEPRECATED_API void setBroadcastCallback(sfizz_receive_t* broadcast, void* data);

    /// @brief Subscribe a client to a log, trace or event path (e.g. SFIZZ_PATH_TRACE_VOICE_STARTED,
    /// SFIZZ_PATH_EVENT_LOADED, "/trace/voice/*" for direct children, or "/trace//*" for the whole subtree).
    ///
    /// The client's receive callback is invoked synchronously from whichever
    /// thread emits the message and must be real-time safe. Trace events under
    /// "/trace/*" run on the real-time thread; live subscribers to "/log/*" may
    /// be called concurrently from the real-time, background loading, or control
    /// threads. Engine events under "/event/*" run on the thread that caused
    /// the change: SFIZZ_PATH_EVENT_LOADED on the control thread that loaded
    /// the file, SFIZZ_PATH_EVENT_KEYSWITCH on the real-time thread.
    /// Subscribing enables the corresponding messages.
    /// @since 1.3.0
    ///
    /// @param path         The log/trace/event path.
    /// @param client       The client receiving the messages.
    ///
    /// @par Thread-safety constraints
    /// - @b CT: the function must be invoked from the Control thread
    void subscribe(std::string_view path, Client& client);

    /**
     * @brief Unsubscribe from a log or trace path.
     * @since 1.3.0
     *
     * @param path         The log/trace path.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    void unsubscribe(std::string_view path);

    /**
     * @brief Enable or disable buffering of text log messages for pumpLog().
     * @since 1.3.0
     *
     * @param enabled      Whether to buffer text log messages.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    void setLogBufferingEnabled(bool enabled);

    /**
     * @brief Pump the buffered text log records to a sink.
     * @since 1.3.0
     *
     * @param sink         The function receiving the log records.
     * @param data         The opaque data pointer passed to the sink.
     * @return             The number of records pumped.
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    int pumpLog(sfizz_log_sink_t* sink, void* data);

    /**
     * @brief Get the number of log records dropped because the buffer was full.
     * @since 1.3.0
     *
     * @par Thread-safety constraints
     * - @b CT: the function must be invoked from the Control thread
     */
    uint64_t droppedLogCount() const;

    /**
     * @}
     */

private:
    sfizz_synth_t* synth {};
};
//! @cond Doxygen_Suppress
using ClientPtr = Sfizz::ClientPtr;
//! @endcond
}
