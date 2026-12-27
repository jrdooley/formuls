// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2014-2026 James Dooley (aka formuls)

/*
 * FormulsEngine.h
 *
 * The formuls audio engine: an instance of libpd running the _main.pd patch,
 * wired directly into JUCE's audio device system.
 *
 * This replaces the old standalone "formulsengine" binary (RtAudio + libpd,
 * launched as a child process by the Python front end). Running libpd inside
 * the app means:
 *
 *   - the audio output device / channel count is chosen with JUCE's
 *     AudioDeviceManager (by name, instead of the old fragile device index),
 *   - the Pd patch can talk to the application directly. In particular the
 *     patch can QUIT THE APP by sending a message to the receive symbol
 *     "formuls-quit", e.g. with a message box containing:
 *
 *         ; formuls-quit bang
 *
 *     (see quitReceiverName below and _main.pd, which does exactly this when
 *     the Open Stage Control GUI requests a shutdown).
 *
 * Threading model
 * ---------------
 * libpd's DSP runs on the audio device thread (audioDeviceIOCallbackWithContext).
 * Messages coming *out* of the patch are queued by libpd in a lock-free ring
 * buffer (PdBase::init(..., queued = true)); a juce::Timer on the message
 * thread drains that queue (pd.receiveMessages()), so PdReceiver callbacks --
 * including the quit request -- arrive safely on the GUI thread.
 * All other libpd calls (init, openPatch, closePatch) are made from the
 * message thread while the audio callback is *not* attached, so no extra
 * locking is required.
 *
 * If a recorder has been attached with setRecorder() or setSessionRecorder(),
 * every block the engine
 * renders is also handed to it, straight from the audio callback (see
 * AudioRecorder.h -- the recorder ignores blocks until the user starts a
 * take, so this costs nothing while not recording).
 *
 * Every block passes through a SafetyLimiter on its way to the DEVICE, so
 * nothing above its ceiling ever reaches the speakers -- the patch has no
 * limiter of its own and sums past 0 dBFS on a chord. See SafetyLimiter.h; it
 * adds a constant 128 samples of latency when enabled.
 *
 * The recording tap is taken BEFORE the limiter by default, so a take is the
 * engine's own output, limiter included or not. Because the file is 32-bit
 * float (AudioRecorder.h) samples above 1.0 are stored exactly rather than
 * clipped, so the overshoot survives into post and can be scaled down there
 * without distortion. Set FORMULS_RECORD_PRE_LIMITER=0 to record what the
 * device hears instead -- limited, never above the ceiling, and sample-aligned
 * with the speakers rather than the limiter's 128 samples ahead of them.
 */

#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include "PdBase.hpp"
#include "AudioRecorder.h"
#include "SafetyLimiter.h"
#include "AudioThread.h"
#include "OscBridge.h"
#include "PdOscOut.h"
#include "SpectralAnalyser.h"

namespace formuls
{

class FormulsEngine : private juce::AudioIODeviceCallback,
                      private juce::Timer,
                      private pd::PdReceiver
{
public:
    FormulsEngine() = default;
    ~FormulsEngine() override;

    /** Receive symbol the Pd patch sends to when it wants the app to quit. */
    static constexpr const char* quitReceiverName = "formuls-quit";

    /** Called on the message thread when the patch sends to "formuls-quit". */
    std::function<void()> onQuitRequested;

    /** Called on the message thread when the GUI sends /poweroff -- the
        RESET tab's modal. Distinct from onQuitRequested because the app
        quitting and the machine powering down are different things: a
        development build wants the first and not the second. The handler is
        expected to ask the system to power off and then quit cleanly, in
        that order, so the recording and the logs are flushed by the normal
        shutdown path rather than by anything new. */
    std::function<void()> onPowerOffRequested;

    /** Called on the message thread when the GUI's record button is pressed,
        with true to start a take and false to finish it. The appliance runs
        headless, so this is the only way to record on it; on a desktop it
        does the same as the Record button in the window. Left null where
        nothing can record (the plugin), and the GUI server hides the button
        in that case -- see RecordingLocation.h. */
    std::function<void (bool)> onRecordRequested;

    /** Called on the message thread when the GUI's INSTALL button is
        released, with how long it was held (timed on arrival, see
        OscBridge::onInstallHeld). Only wired on the live USB stick -- see
        InstallToDisk.h. */
    std::function<void (int heldMs)> onInstallHeld;

    /** The patch's global reset (_main.pd: [s resetglobal-in]). Its
        INIT_PARAMETER_SET subpatch pulses it 1 then 0, 5 s after loading, and
        the GUI's Global Reset does the same; every parameter goes back to its
        default. Anything sent to the patch before the start-up pulse is lost. */
    static constexpr const char* resetReceiverName = "resetglobal-in";

    /** Called on the message thread with each value sent to resetglobal-in. */
    std::function<void (float)> onGlobalReset;

    /** Opens the requested output device, boots libpd and loads pd/_main.pd
        from the given resource root. Returns Result::ok() or a failure with a
        user-displayable message.

        @param deviceManager     the app's (shared) AudioDeviceManager
        @param outputDeviceName  device name as reported by JUCE
        @param outputDeviceType  name of the AudioIODeviceType that reported
                                 outputDeviceName ("CoreAudio", "ALSA",
                                 "JACK"...). A device name only resolves
                                 against the current type, so this is
                                 selected first; pass an empty string to
                                 leave the current type alone.
        @param numOutputChannels number of output channels to open (2 or 14)
        @param enginePatchChannels boot libpd with at least this many output
                                 channels, whatever the device opens. The
                                 channels past the device's go nowhere except
                                 the spectral analyser, which is the point:
                                 the individual synth and bus outs can be
                                 measured while the player hears plain stereo.
                                 0 (the default) means "same as the device".
        @param sampleRate        requested sample rate in Hz. If the device
                                 cannot run at this rate, whatever rate it
                                 does open at is used instead, and libpd is
                                 always initialised at the device's actual
                                 rate so the two never disagree.
        @param resourceRoot      folder containing pd/_main.pd (see ResourceLocator.h)
    */
    juce::Result start (juce::AudioDeviceManager& deviceManager,
                        const juce::String& outputDeviceName,
                        const juce::String& outputDeviceType,
                        int numOutputChannels,
                        double sampleRate,
                        const juce::File& resourceRoot,
                        int enginePatchChannels = 0);

    /** Boots libpd and loads pd/_main.pd without opening an audio device,
        for a plugin: the host then drives the audio through processHosted().
        maxBlockSize is the most frames one processHosted() call will ask for. */
    juce::Result startHosted (int numOutputChannels, double sampleRate,
                              int maxBlockSize, const juce::File& resourceRoot);

    /** Audio thread, after startHosted(). Renders numSamples frames of the
        patch into the host's buffers (any block size; libpd's 64-frame ticks
        are carried across calls). Does nothing when not running, so the
        caller clears the buffers first. */
    void processHosted (float* const* outputChannelData, int numOutputChannels, int numSamples);

    /** Attaches the recorder that each rendered block is copied to, or
        nullptr to detach. Call this from the message thread while the engine
        is stopped (MainComponent does it once, at construction); the
        recorder itself decides when a block is actually written. */
    void setRecorder (AudioRecorder* recorderToUse) noexcept  { recorder = recorderToUse; }

    /** Attaches a second recorder fed the same blocks, or nullptr.

        A UX-logging build runs two takes at once: the study's session take,
        which runs from Start to Stop, and the participant's own take, which
        they start and stop from the GUI. They are separate recorders so that
        neither can end the other -- a tablet press used to stop the study's
        capture, which is the one take that cannot be redone.

        Set once before the device starts and cleared on the way down, like
        setRecorder(): the audio thread reads these pointers every block and
        they are not meant to change underneath it. */
    void setSessionRecorder (AudioRecorder* recorderToUse) noexcept  { sessionRecorder = recorderToUse; }

    /** Attaches the spectral analyser every rendered block is handed to, or
        nullptr to detach. Message thread, engine stopped. Only a UX-logging
        build attaches one; pushBlock() does no transform, so an attached
        analyser costs the audio thread one copy per channel. */
    void setSpectralAnalyser (SpectralAnalyser* analyserToUse) noexcept  { analyser = analyserToUse; }

    /** The number of output channels the device is running with (0 when
        stopped). This is what a recording should have: the patch may be
        rendering more (see enginePatchChannels), but those never leave the
        app. */
    int getNumOutputChannels() const noexcept   { return running ? deviceOutputChannels : 0; }

    /** How many channels the patch is actually rendering (0 when stopped).
        Equal to getNumOutputChannels() unless start() was given
        enginePatchChannels. This is what the spectral analyser sees. */
    int getNumPatchChannels() const noexcept    { return running ? pdOutputChannels : 0; }

    /** The sample rate the audio device actually opened at (0 when stopped).
        May differ from the rate passed to start() if the device could not
        provide it. */
    double getActualSampleRate() const noexcept   { return actualSampleRate; }

    /** Connects the patch to an in-process GUI server instead of UDP: the
        patch's GUI-bound OSC packets go to `sink` (called on PdOscOut's
        background thread), and messages for the patch come in through
        sendToPatch(). Pass nullptr for the UDP ports o-s-c uses. Call while
        stopped; it takes effect at the next start(). */
    void setDirectGui (PdOscOut::PacketSink sink)   { directGuiSink = std::move (sink); }

    /** Thread-safe. Queues a GUI message for the patch (direct mode); it is
        delivered on the message thread, as OscBridge delivers UDP ones. */
    void sendToPatch (const juce::OSCMessage& message)   { oscBridge.post (message); }

    /** Stops audio, closes the patch and releases the audio device.
        Safe to call when not running. */
    void stop();

    bool isRunning() const noexcept   { return running; }

    /** Any thread. Queues a MIDI note-on for the patch's [notein], which the
        synths with MIDI IN switched on play (see f.util.oscinparse,
        MIDI_KEYBOARD). Notes reach Pd at most one per 64-frame tick: a synth
        trigger is a toggle that Faust reads once per tick, so two in one
        tick would cancel out and a chord would not sound. A chord is
        therefore spread over a few ticks (1.3 ms each at 48 kHz). Note-offs
        are not queued: a triggered note plays its own envelope. */
    void queueNoteOn (int channel, int note, int velocity) noexcept;

    /** Peak levels for the first two output channels, updated on the audio
        thread. These are read AFTER the safety limiter, so the meters show
        what actually leaves the engine. */
    std::array<std::atomic<float>, 2> peakLevels {{ 0.0f, 0.0f }};

    /** Latency the safety limiter adds, in samples: 0 when it is switched
        off. Constant while running, so a plugin host can compensate for it. */
    int getLimiterLatencySamples() const noexcept   { return limiter.getLatencySamples(); }

    /** Latency of computing the synths on worker threads, in samples: one Pd
        tick, or 0 when they are computed in place. Set by startHosted(). */
    int getSynthLatencySamples() const noexcept   { return synthWorkers > 0 ? pd::PdBase::blockSize() : 0; }

   #if JUCE_MAC
    /** The workgroup of the audio thread, for the synth workers to join. The
        app's comes from the device, a plugin's from its host. */
    void setAudioWorkgroup (const juce::AudioWorkgroup&);
   #endif

    /** Deepest gain reduction the limiter has applied since this was last
        called, in dB (0 if it has not engaged). Reading it clears it. */
    float takeLimiterReductionDb() noexcept         { return limiter.takeMaxReductionDb(); }

    /** Non-finite samples the limiter has replaced with silence. Should stay
        at zero; anything else is a fault in the patch or a Faust external. */
    long long getNonFiniteSampleCount() const noexcept { return limiter.getNonFiniteCount(); }

private:
    // juce::AudioIODeviceCallback
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                           int numInputChannels,
                                           float* const* outputChannelData,
                                           int numOutputChannels,
                                           int numSamples,
                                           const juce::AudioIODeviceCallbackContext& context) override;
    void audioDeviceStopped() override;

    // juce::Timer -- drains libpd's queued messages on the message thread
    void timerCallback() override;

    // pd::PdReceiver -- callbacks from the patch (via the queued ring buffer)
    void print (const std::string& message) override;
    void receiveBang (const std::string& dest) override;
    void receiveFloat (const std::string& dest, float value) override;
    void receiveSymbol (const std::string& dest, const std::string& symbol) override;
    void receiveList (const std::string& dest, const pd::List& list) override;
    void receiveMessage (const std::string& dest, const std::string& msg,
                         const pd::List& list) override;

    void handleQuitRequest();

    // Shared by start() and startHosted().
    juce::Result bootPd (int numOutputChannels, double sampleRate, const juce::File& patchDir);
    void prepareRender (int maxBlockSize);   // not on the audio thread
    void render (float* const* outputChannelData, int numOutputChannels, int numSamples);

    // Around every use of pd that can happen while audio runs: the ticks and
    // notes on the audio thread, the GUI's messages in OscBridge.
    PdLock pdLock;
    AudioThread audioThread;   // the device's own thread; unused in a plugin

    pd::PdBase pd;
    pd::Patch patch;

    // Receives the control GUI's OSC and feeds it to the patch on the
    // message thread. Declared after pd so it is destroyed first -- it holds
    // a pointer to pd for as long as it is listening. See OscBridge.h for
    // why the patch no longer does this itself.
    OscBridge oscBridge;

    // Sends the patch's OSC to the GUI from a background thread, outside Pd's
    // lock (the patch's own [netsend] made one system call per message while
    // holding it). Declared after pd so it is destroyed first: it has a
    // receiver bound inside Pd. See PdOscOut.h.
    PdOscOut oscOut;
    PdOscOut::PacketSink directGuiSink;
    juce::AudioDeviceManager* activeDeviceManager = nullptr;

    int pdOutputChannels = 0;               // channels libpd was initialised with
    double actualSampleRate = 0;            // rate the device really opened at
    std::vector<float> pdInputBuffer;       // dummy interleaved input (0 channels)
    std::vector<float> pdOutputBuffer;      // one Pd tick of interleaved output
    int samplesLeftInTick = 0;              // unconsumed frames in pdOutputBuffer

    // Note-ons waiting for the next tick (queueNoteOn). Several MIDI inputs
    // may push at once, so pushes take the spin lock; only the audio thread
    // pops.
    struct NoteOn { int channel, note, velocity; };
    static constexpr int noteQueueSize = 256;
    juce::AbstractFifo noteFifo { noteQueueSize };
    std::array<NoteOn, noteQueueSize> noteQueue {};
    juce::SpinLock notePushLock;
    void sendNextQueuedNote();   // audio thread, before each tick

    // Recording tap. recordChannels/recordSilence are sized in
    // audioDeviceAboutToStart() so the audio callback never allocates;
    // recordSilence stands in for any device channel JUCE hands us as null.
    AudioRecorder* recorder = nullptr;
    AudioRecorder* sessionRecorder = nullptr;

    // Spectral analysis tap, for UX-logging builds (SpectralAnalyser.h).
    // analysisScratch de-interleaves one libpd tick for it, and is sized once
    // at boot so the audio thread never allocates. analysisChannels points
    // into it, one pointer per patch channel.
    SpectralAnalyser* analyser = nullptr;
    std::vector<float> analysisScratch;
    std::vector<float*> analysisChannels;

    // What the device opened with, which is what the player hears and what a
    // recording gets. pdOutputChannels can be larger.
    int deviceOutputChannels = 0;
    std::vector<const float*> recordChannels;
    std::vector<float> recordSilence;

    // Pre-limiter recording tap (the default). preLimiterStore holds one
    // de-interleaved copy of the block as the patch produced it, taken before
    // limiter.process() overwrites the device buffers in place; it is sized in
    // prepareRender() alongside recordSilence so the audio callback never
    // allocates. recordPreLimiter is read from FORMULS_RECORD_PRE_LIMITER once,
    // in prepareRender(), not per block.
    bool recordPreLimiter = true;
    std::vector<float> preLimiterStore;
    int preLimiterCapacity = 0;         // samples per channel in preLimiterStore

    // Last stage before the device and the recorder. Sized in prepareRender()
    // so the audio callback never allocates. See SafetyLimiter.h.
    SafetyLimiter limiter;

    // The synth workers, in the formuls~ external (src/faust/synth-workers.h).
    void* findInSynth (const char* functionName) const;
    juce::File patchFolder;
    int synthWorkers = 0;   // in a plugin only

   #if JUCE_MAC
    void joinSynthWorkersToWorkgroup();
    juce::CriticalSection workgroupLock;
    juce::AudioWorkgroup workgroup;
   #endif

    bool running = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FormulsEngine)
};

} // namespace formuls
