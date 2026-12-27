// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2014-2026 James Dooley (aka formuls)

/*
 * FormulsEngine.cpp -- see FormulsEngine.h for an overview.
 */

#include "FormulsEngine.h"
#include "OpenStageControlProcess.h"   // patchOscPort

#include <cstdlib>    // getenv, for the recording-tap switch
#include <string>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <dlfcn.h>
#endif

namespace formuls
{

// How often (ms) queued messages from the patch are pumped to the GUI thread.
static constexpr int messagePumpIntervalMs = 30;

// Buffer size requested from the device. If the device cannot do it,
// whatever it *can* do is used instead (the sample rate is chosen by the
// user and passed into start(); libpd is initialised to match whatever the
// device actually provides).
static constexpr int preferredBufferSize = 512;

FormulsEngine::~FormulsEngine()
{
    stop();
}

//==============================================================================
juce::Result FormulsEngine::start (juce::AudioDeviceManager& deviceManager,
                                   const juce::String& outputDeviceName,
                                   const juce::String& outputDeviceType,
                                   int numOutputChannels,
                                   double sampleRate,
                                   const juce::File& resourceRoot,
                                   int enginePatchChannels)
{
    if (running)
        return juce::Result::ok();

    auto patchDir = resourceRoot.getChildFile ("pd");

    if (! patchDir.getChildFile ("_main.pd").existsAsFile())
        return juce::Result::fail ("Could not find pd/_main.pd in "
                                   + resourceRoot.getFullPathName());

    // ----------------------------------------------------------- open device
    // A device name is only ever matched against the CURRENT device type, so
    // select the type the name came from first. Without this, a name from a
    // different type cannot be found, and because initialise() is called with
    // selectDefaultDeviceOnFailure it would silently open the default device
    // and still report success. Only matters where more than one type exists
    // (Linux: ALSA and JACK); macOS has CoreAudio alone.
    if (outputDeviceType.isNotEmpty()
        && deviceManager.getCurrentAudioDeviceType() != outputDeviceType)
        deviceManager.setCurrentAudioDeviceType (outputDeviceType, true);

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    setup.outputDeviceName = outputDeviceName;
    setup.inputDeviceName.clear();                       // output only
    setup.sampleRate = sampleRate;
    setup.bufferSize = preferredBufferSize;
    setup.useDefaultOutputChannels = false;
    setup.outputChannels.setRange (0, numOutputChannels, true);
    setup.useDefaultInputChannels = false;

    auto error = deviceManager.initialise (0, numOutputChannels, nullptr,
                                           true, outputDeviceName, &setup);
    if (error.isNotEmpty())
        return juce::Result::fail ("Could not open audio device: " + error);

    auto* device = deviceManager.getCurrentAudioDevice();

    if (device == nullptr)
        return juce::Result::fail ("Could not open audio device \""
                                   + outputDeviceName + "\"");

   #if JUCE_MAC || JUCE_WINDOWS
    // Two workers for the six synths (synth-workers.h reads this when the patch
    // first loads), if the machine has the cores for them. Nobody sets
    // environment variables for a desktop app, so it is on unless FORMULS_SYNTH_THREADS says
    // otherwise (0 = off). A plugin does it differently: see startHosted().
    if (juce::SystemStats::getNumPhysicalCpus() >= 4)
    {
       #if JUCE_WINDOWS
        if (juce::SystemStats::getEnvironmentVariable ("FORMULS_SYNTH_THREADS", {}).isEmpty())
            _putenv_s ("FORMULS_SYNTH_THREADS", "2");
       #else
        setenv ("FORMULS_SYNTH_THREADS", "2", 0);
       #endif
    }

    juce::Logger::writeToLog ("synth workers: " + juce::SystemStats::getEnvironmentVariable (
                                  "FORMULS_SYNTH_THREADS", "0"));
   #endif

    // libpd runs at the rate the device *actually* opened at, which may
    // differ from the rate requested above if the device can't provide it.
    // The device opens with what the player chose; the patch may render more
    // than that, so the individual synth and bus outs exist for the spectral
    // analyser even when only the stereo master reaches the speakers. The
    // extra channels are de-interleaved in render() and go nowhere else.
    deviceOutputChannels = numOutputChannels;
    const auto patchChannels = juce::jmax (numOutputChannels, enginePatchChannels);

    if (auto result = bootPd (patchChannels, device->getCurrentSampleRate(), patchDir);
        result.failed())
    {
        deviceManager.closeAudioDevice();
        return result;
    }

    // -------------------------------------------------------------- go live
    deviceManager.addAudioCallback (this);
    activeDeviceManager = &deviceManager;
    running = true;

    juce::Logger::writeToLog ("formuls engine started: \"" + device->getName()
                              + "\", " + juce::String (numOutputChannels)
                              + " channels @ " + juce::String ((int) actualSampleRate)
                              + " Hz");
    return juce::Result::ok();
}

juce::Result FormulsEngine::startHosted (int numOutputChannels, double sampleRate,
                                         int maxBlockSize, const juce::File& resourceRoot)
{
    if (running)
        return juce::Result::ok();

    auto patchDir = resourceRoot.getChildFile ("pd");

    if (! patchDir.getChildFile ("_main.pd").existsAsFile())
        return juce::Result::fail ("Could not find pd/_main.pd in "
                                   + resourceRoot.getFullPathName());

    if (auto result = bootPd (numOutputChannels, sampleRate, patchDir); result.failed())
        return result;

    // Two workers for the six synths, as in the apps. Asked for with a call:
    // the environment is the host's, and changing it while other threads read
    // it can crash them. FORMULS_SYNTH_THREADS still decides if it is set.
    // They end when stop() closes the patch.
    using Start = int (*) (int);
    if (const auto startWorkers = (Start) findInSynth ("formuls_synth_workers_start"))
        synthWorkers = startWorkers (juce::SystemStats::getNumPhysicalCpus() >= 4 ? 2 : 0);

    juce::Logger::writeToLog ("synth workers: " + juce::String (synthWorkers));
   #if JUCE_MAC
    joinSynthWorkersToWorkgroup();   // the host's, if it gave one before a restart
   #endif

    prepareRender (maxBlockSize);
    running = true;

    juce::Logger::writeToLog ("formuls engine started in a plugin host: "
                              + juce::String (numOutputChannels) + " channels @ "
                              + juce::String ((int) actualSampleRate) + " Hz");
    return juce::Result::ok();
}

void FormulsEngine::processHosted (float* const* outputChannelData, int numOutputChannels, int numSamples)
{
    if (running)
        render (outputChannelData, numOutputChannels, numSamples);
}

juce::Result FormulsEngine::bootPd (int numOutputChannels, double sampleRate, const juce::File& patchDir)
{
    // queued = true: patch -> app messages go through a lock-free ring buffer
    // and are delivered on the message thread by timerCallback().
    actualSampleRate = sampleRate;

    if (! pd.init (0, numOutputChannels, (int) actualSampleRate, true))
        return juce::Result::fail ("Could not initialise libpd");

    pdOutputChannels = numOutputChannels;
    patchFolder = patchDir;
    noteFifo.reset();   // nothing renders yet: notes from before a restart are stale

    pd.setReceiver (this);

    // Bind the GUI sender before the patch opens; the patch switches over to it
    // once told to, below. If it can't start, the patch keeps its [netsend].
    oscOut.setPacketSink (directGuiSink);
    const bool appSendsOsc = oscOut.start (OpenStageControlProcess::guiPort);
    if (! appSendsOsc)
        juce::Logger::writeToLog ("OSC out: could not open a UDP socket; the patch sends to the GUI itself");
    pd.subscribe (quitReceiverName);   // lets the patch quit the app
    pd.subscribe (resetReceiverName);  // tells a plugin when start-up reset is done
    pd.computeAudio (true);

    patch = pd.openPatch ("_main.pd", patchDir.getFullPathName().toStdString());

    if (! patch.isValid())
    {
        oscOut.stop();   // its receiver must not outlive the Pd it is bound in
        pd.clear();
        return juce::Result::fail ("libpd could not open "
                                   + patchDir.getChildFile ("_main.pd").getFullPathName());
    }

    // Log what the patch printed while loading (externals, errors) now,
    // rather than at the first timer tick: a plugin host may never run one
    // before rendering, and a missing external should show up straight away.
    pd.receiveMessages();

    // From here on the patch hands its GUI-bound OSC to oscOut rather than
    // sending it from inside Pd (_main.pd, O-S-C_&_FORMULS_SEND).
    if (appSendsOsc)
        pd.sendFloat ("formuls-app-osc", 1.0f);

    // Forward the bridge's power-off interception to this engine's hook.
    oscBridge.onPowerOffRequested = [this]
    {
        if (onPowerOffRequested != nullptr)
            onPowerOffRequested();
    };

    // And the INSTALL button's hold.
    oscBridge.onInstallHeld = [this] (int heldMs)
    {
        if (onInstallHeld != nullptr)
            onInstallHeld (heldMs);
    };

    // Same for the record button.
    oscBridge.onRecordRequested = [this] (bool shouldRecord)
    {
        if (onRecordRequested != nullptr)
            onRecordRequested (shouldRecord);
    };

    // Listen for the GUI's OSC before going live. A failure here is not
    // fatal -- the engine still makes sound, it just cannot be driven from
    // the GUI -- so it is reported rather than aborting the start.
    if (directGuiSink)
        oscBridge.startDirect (pd, pdLock);
    else if (auto oscResult = oscBridge.start (pd, pdLock, OpenStageControlProcess::patchOscPort);
             oscResult.failed())
        juce::Logger::writeToLog (oscResult.getErrorMessage());

    startTimer (messagePumpIntervalMs);
    return juce::Result::ok();
}

void FormulsEngine::stop()
{
    if (! running)
        return;

    running = false;
    deviceOutputChannels = 0;

    if (activeDeviceManager != nullptr)
        activeDeviceManager->removeAudioCallback (this);

    stopTimer();

    // Before the patch closes: the bridge sends into libpd, so it must not
    // be able to fire once there is nothing left to send to.
    oscBridge.stop();
    oscOut.stop();   // unbinds its receiver while Pd is still there

    if (patch.isValid())
    {
        pd.closePatch (patch);
        patch.clear();
    }

    pd.clear();   // stops DSP, detaches hooks, unsubscribes all receivers
    synthWorkers = 0;   // they ended with the patch

    if (activeDeviceManager != nullptr)
    {
        activeDeviceManager->closeAudioDevice();
        activeDeviceManager = nullptr;
    }

    actualSampleRate = 0;

    juce::Logger::writeToLog ("formuls engine stopped");
}

//==============================================================================
// A function of the formuls~ that this engine's patch uses. By file first: a
// host can have several formuls plugins loaded, each with its own. If this
// one's was never loaded, Pd already had a formuls~ from another copy and used
// that, so then look for it by name.
void* FormulsEngine::findInSynth (const char* functionName) const
{
    const auto externals = patchFolder.getChildFile ("externals");

   #if JUCE_WINDOWS
    auto module = GetModuleHandleW (externals.getChildFile ("formuls~.dll")
                                        .getFullPathName().toWideCharPointer());
    if (module == nullptr)
        module = GetModuleHandleW (L"formuls~.dll");

    return module != nullptr ? (void*) GetProcAddress (module, functionName) : nullptr;
   #else
   #if JUCE_MAC
    const auto file = externals.getChildFile ("formuls~.pd_darwin");
   #else
    const auto file = externals.getChildFile ("formuls~.pd_linux");
   #endif

    // Pd never unloads an external, so the address outlives this handle.
    const auto handle = dlopen (file.getFullPathName().toRawUTF8(), RTLD_NOW | RTLD_NOLOAD);
    if (handle == nullptr)
        return dlsym (RTLD_DEFAULT, functionName);

    const auto function = dlsym (handle, functionName);
    dlclose (handle);
    return function;
   #endif
}

#if JUCE_MAC
void FormulsEngine::setAudioWorkgroup (const juce::AudioWorkgroup& group)
{
    {
        const juce::ScopedLock sl (workgroupLock);
        workgroup = group;
    }

    joinSynthWorkersToWorkgroup();
}

// Puts the synth workers in the audio device's workgroup, so macOS schedules
// them, and picks the clock speed, for one shared deadline. Without it the
// split work looks like less work, and the slowest callbacks get slower.
void FormulsEngine::joinSynthWorkersToWorkgroup()
{
    using Call = void (*) (void (*) (void*), void*);
    const auto call = (Call) findInSynth ("formuls_synth_workers_call");

    if (call == nullptr)
        return;

    // The workers end when stop() closes the patch, so this engine outlives
    // them, and so does the code below.
    call ([] (void* context)
    {
        // Leaves the previous group first, if there was one, and the last one
        // when the thread ends.
        thread_local juce::WorkgroupToken token;
        auto& engine = *static_cast<FormulsEngine*> (context);
        const juce::ScopedLock sl (engine.workgroupLock);
        engine.workgroup.join (token);
    }, this);
}
#endif

void FormulsEngine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
   #if JUCE_MAC
    if (device != nullptr)
        setAudioWorkgroup (device->getWorkgroup());
   #endif

    const auto bufferSize = device != nullptr ? device->getCurrentBufferSizeSamples() : 0;
    prepareRender (bufferSize);
    audioThread.prepare (actualSampleRate > 0 ? 1000.0 * bufferSize / actualSampleRate : 0.0);
}

void FormulsEngine::prepareRender (int maxBlockSize)
{
    const auto blockSize = libpd_blocksize();   // always 64 frames

    pdInputBuffer.assign ((size_t) blockSize, 0.0f);   // no input channels used
    pdOutputBuffer.assign ((size_t) (blockSize * juce::jmax (1, pdOutputChannels)), 0.0f);
    samplesLeftInTick = 0;

    // Allocate the recording tap here, not on the audio thread, generously
    // enough that a buffer size change still fits without the audio callback
    // ever having to allocate.
    recordChannels.assign ((size_t) juce::jmax (1, pdOutputChannels), nullptr);
    recordSilence.assign ((size_t) juce::jmax (8192, maxBlockSize * 4), 0.0f);

    // One libpd tick, de-interleaved, for the spectral analyser. Sized here
    // so the audio thread never allocates; the pointers are stable for as
    // long as the engine runs.
    analysisScratch.assign ((size_t) (blockSize * juce::jmax (1, pdOutputChannels)), 0.0f);
    analysisChannels.resize ((size_t) juce::jmax (1, pdOutputChannels));

    for (int ch = 0; ch < pdOutputChannels; ++ch)
        analysisChannels[(size_t) ch] = analysisScratch.data() + ch * blockSize;

    // Where the recorder takes its copy from. Pre-limiter by default: the file
    // then holds the engine's own output, overshoot and all, which 32-bit float
    // stores exactly (see AudioRecorder.h). Only an explicit 0/off/false moves
    // the tap after the limiter, on the same reasoning as the limiter's own
    // environment parsing -- a mistyped variable must not silently change what
    // a take contains.
    recordPreLimiter = true;

    if (const auto* post = std::getenv ("FORMULS_RECORD_PRE_LIMITER"))
    {
        const std::string value (post);
        if (value == "0" || value == "off" || value == "false")
            recordPreLimiter = false;
    }

    preLimiterCapacity = recordPreLimiter ? (int) recordSilence.size() : 0;
    preLimiterStore.assign ((size_t) preLimiterCapacity
                                * (size_t) juce::jmax (1, pdOutputChannels), 0.0f);

    // bootPd() has already set actualSampleRate, so the limiter's release
    // rate is derived from the rate the device really opened at.
    const auto limiterConfig = SafetyLimiter::configFromEnvironment();
    limiter.prepare (limiterConfig, pdOutputChannels, actualSampleRate);

    if (limiter.isEnabled())
        juce::Logger::writeToLog ("safety limiter: ceiling "
                                  + juce::String (20.0f * std::log10 (limiter.getCeiling()), 2)
                                  + " dBFS, release "
                                  + juce::String (limiterConfig.releaseDbPerSecond, 0)
                                  + " dB/s, latency "
                                  + juce::String (limiter.getLatencySamples()) + " samples");
    else
        juce::Logger::writeToLog ("safety limiter: OFF (FORMULS_LIMITER) -- the engine"
                                  " can clip the device");

    juce::Logger::writeToLog (recordPreLimiter
                                  ? "recording tap: BEFORE the limiter -- takes hold the engine's"
                                    " own output and may exceed 0 dBFS (32-bit float stores it;"
                                    " reduce the gain in post)"
                                  : "recording tap: AFTER the limiter (FORMULS_RECORD_PRE_LIMITER=0)"
                                    " -- takes cannot exceed the ceiling");
}

void FormulsEngine::audioDeviceIOCallbackWithContext (const float* const*, int,
                                                      float* const* outputChannelData,
                                                      int numOutputChannels,
                                                      int numSamples,
                                                      const juce::AudioIODeviceCallbackContext&)
{
    audioThread.callbackStarted();
    render (outputChannelData, numOutputChannels, numSamples);
    audioThread.callbackFinished();
}

void FormulsEngine::queueNoteOn (int channel, int note, int velocity) noexcept
{
    const juce::SpinLock::ScopedLockType sl (notePushLock);
    const auto scope = noteFifo.write (1);
    if (scope.blockSize1 > 0)
        noteQueue[(size_t) scope.startIndex1] = { channel, note, velocity };
    // A full queue drops the note: 256 notes waiting is far more than any player.
}

void FormulsEngine::sendNextQueuedNote()
{
    const auto scope = noteFifo.read (1);
    if (scope.blockSize1 > 0)
    {
        const auto& n = noteQueue[(size_t) scope.startIndex1];
        const PdLock::ScopedLockType sl (pdLock);
        pd.sendNoteOn (n.channel, n.note, n.velocity);
    }
}

void FormulsEngine::render (float* const* outputChannelData, int numOutputChannels, int numSamples)
{
    const auto blockSize = libpd_blocksize();

    // libpd renders in fixed 64-frame "ticks" of interleaved audio, while the
    // device may ask for any buffer size. Render one tick at a time into
    // pdOutputBuffer and de-interleave it into JUCE's per-channel buffers,
    // carrying leftover frames across callbacks when sizes don't line up.
    int sampleIndex = 0;

    while (sampleIndex < numSamples)
    {
        if (samplesLeftInTick == 0)
        {
            sendNextQueuedNote();
            {
                // Per tick, so that a GUI message can get in between.
                const PdLock::ScopedLockType sl (pdLock);
                pd.processFloat (1, pdInputBuffer.data(), pdOutputBuffer.data());
            }
            samplesLeftInTick = blockSize;
        }

        const int tickOffset = blockSize - samplesLeftInTick;
        const int numToCopy  = juce::jmin (samplesLeftInTick, numSamples - sampleIndex);

        for (int ch = 0; ch < numOutputChannels; ++ch)
        {
            auto* dest = outputChannelData[ch];

            if (dest == nullptr)
                continue;

            if (ch < pdOutputChannels)
            {
                const auto* src = pdOutputBuffer.data() + tickOffset * pdOutputChannels + ch;

                for (int i = 0; i < numToCopy; ++i)
                    dest[sampleIndex + i] = src[i * pdOutputChannels];
            }
            else
            {
                // device channel with no matching Pd channel: silence
                juce::FloatVectorOperations::clear (dest + sampleIndex, numToCopy);
            }
        }

        // The analyser sees every channel the patch renders, not just the
        // ones the device took: with the patch on 14 and the device on 2, the
        // player hears stereo while each synth and bus is measured. Done per
        // tick, straight out of the interleaved buffer, into scratch that was
        // allocated at boot.
        if (analyser != nullptr && (int) analysisChannels.size() >= pdOutputChannels)
        {
            for (int ch = 0; ch < pdOutputChannels; ++ch)
            {
                const auto* src = pdOutputBuffer.data() + tickOffset * pdOutputChannels + ch;
                auto* dest = analysisChannels[(size_t) ch];

                for (int i = 0; i < numToCopy; ++i)
                    dest[i] = src[i * pdOutputChannels];
            }

            analyser->pushBlock (analysisChannels.data(), pdOutputChannels, numToCopy);
        }

        samplesLeftInTick -= numToCopy;
        sampleIndex += numToCopy;
    }

    // The recording tap, when it is set before the limiter: copy the block as
    // the patch produced it, because limiter.process() below works in place on
    // these very buffers. Only while a take is actually running -- recorder is
    // null otherwise, so this costs nothing the rest of the time. If the block
    // is somehow larger than prepareRender() allowed for, fall through to the
    // post-limiter pointers rather than writing past the buffer.
    // Either recorder being live is enough: the participant's take and the
    // study's session take must come from the same side of the limiter, or two
    // files of the same performance would disagree about what was played.
    const bool tapPreLimiter = recordPreLimiter
                               && (recorder != nullptr || sessionRecorder != nullptr)
                               && pdOutputChannels > 0
                               && numSamples <= preLimiterCapacity;

    if (tapPreLimiter)
    {
        for (int ch = 0; ch < pdOutputChannels; ++ch)
        {
            auto* dest = preLimiterStore.data() + (size_t) ch * (size_t) preLimiterCapacity;

            if (ch < numOutputChannels && outputChannelData[ch] != nullptr)
                juce::FloatVectorOperations::copy (dest, outputChannelData[ch], numSamples);
            else
                juce::FloatVectorOperations::clear (dest, numSamples);
        }
    }

    // Last stage before the device: nothing above the ceiling reaches the
    // speakers or the meters. The patch has no limiter of its own and a chord
    // on one instance sums past 0 dBFS -- see SafetyLimiter.h and
    // docs/headroom/README.md. In place, on the device's own buffers.
    limiter.process (outputChannelData, numOutputChannels, numSamples);

    // Compute peak levels for the first two channels (VU meter source).
    for (int ch = 0; ch < 2 && ch < numOutputChannels; ++ch)
    {
        if (outputChannelData[ch] != nullptr)
        {
            float peak = 0.0f;
            for (int i = 0; i < numSamples; ++i)
                peak = juce::jmax (peak, std::abs (outputChannelData[ch][i]));
            peakLevels[(size_t) ch].store (peak, std::memory_order_relaxed);
        }
    }

    // The whole block is now rendered, so the recorder can take it in one
    // go. Device channels JUCE gave us as null are recorded as silence, so
    // the file always has exactly the engine's channel count.
    // What is recorded is what the device is running, not what the patch
    // renders: a session take stays stereo when the player chose stereo, even
    // though the patch is rendering 14 channels for the analyser. Device
    // channels JUCE gave us as null are recorded as silence, so the file
    // always has exactly that channel count.
    const auto channelsToRecord = juce::jmin (deviceOutputChannels > 0 ? deviceOutputChannels
                                                                       : pdOutputChannels,
                                              pdOutputChannels);

    if ((recorder != nullptr || sessionRecorder != nullptr)
        && channelsToRecord > 0
        && (int) recordChannels.size() >= channelsToRecord
        && (size_t) numSamples <= recordSilence.size())
    {
        for (int ch = 0; ch < channelsToRecord; ++ch)
        {
            // channelsToRecord <= pdOutputChannels, and preLimiterStore holds
            // one stride per Pd channel, so a stereo take reads the first two
            // strides of a 14-channel copy.
            if (tapPreLimiter)
                recordChannels[(size_t) ch] = preLimiterStore.data()
                                              + (size_t) ch * (size_t) preLimiterCapacity;
            else
                recordChannels[(size_t) ch] = (ch < numOutputChannels && outputChannelData[ch] != nullptr)
                                                ? outputChannelData[ch]
                                                : recordSilence.data();
        }

        // Both takes are offered the same block, from the one set of channel
        // pointers. Each recorder ignores it unless it is running, so the
        // participant's take and the study's session take start and stop
        // independently and neither can end the other.
        if (recorder != nullptr)
            recorder->write (recordChannels.data(), channelsToRecord, numSamples);

        if (sessionRecorder != nullptr)
            sessionRecorder->write (recordChannels.data(), channelsToRecord, numSamples);
    }

}

void FormulsEngine::audioDeviceStopped()
{
    samplesLeftInTick = 0;
    peakLevels[0].store (0.0f, std::memory_order_relaxed);
    peakLevels[1].store (0.0f, std::memory_order_relaxed);
}

//==============================================================================
void FormulsEngine::timerCallback()
{
    // Runs on the message thread: moves queued patch messages out of libpd's
    // ring buffer and into the receive* callbacks below.
    pd.receiveMessages();
    audioThread.report();
}

void FormulsEngine::handleQuitRequest()
{
    juce::Logger::writeToLog ("quit requested by the Pd patch");

    if (onQuitRequested != nullptr)
        onQuitRequested();
}

void FormulsEngine::print (const std::string& message)
{
    // Pd [print] output ends up in the app's log / console.
    juce::Logger::writeToLog ("pd: " + juce::String (message));
}

void FormulsEngine::receiveBang (const std::string& dest)
{
    if (dest == quitReceiverName)
        handleQuitRequest();
}

void FormulsEngine::receiveFloat (const std::string& dest, float value)
{
    if (dest == quitReceiverName)
        handleQuitRequest();
    else if (dest == resetReceiverName && onGlobalReset != nullptr)
        onGlobalReset (value);
}

void FormulsEngine::receiveSymbol (const std::string& dest, const std::string&)
{
    if (dest == quitReceiverName)
        handleQuitRequest();
}

void FormulsEngine::receiveList (const std::string& dest, const pd::List&)
{
    if (dest == quitReceiverName)
        handleQuitRequest();
}

void FormulsEngine::receiveMessage (const std::string& dest, const std::string&,
                                    const pd::List&)
{
    if (dest == quitReceiverName)
        handleQuitRequest();
}

} // namespace formuls
