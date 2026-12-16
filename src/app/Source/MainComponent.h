// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2014-2026 James Dooley (aka formuls)

/*
 * MainComponent.h
 *
 * The contents of the main formuls window, styled like the plugin's
 * (src/plugin/Source/PluginEditor.cpp): a "formuls" title, then
 *
 *   - a combo box listing the available audio output devices,
 *   - a combo box for the number of output channels (2 = stereo master mix,
 *     14 = individual synth/bus outputs -- see kChannelChoices in
 *     MainComponent.cpp to add other counts),
 *   - a combo box for the sample rate (see kSampleRateChoices in
 *     MainComponent.cpp; 48 kHz default). If the chosen device cannot run
 *     at the chosen rate, the engine opens it at the nearest rate the
 *     device supports and says so in the status line,
 *   - a Start/Stop button that boots (or shuts down) the formuls engine
 *     (libpd, see FormulsEngine.h) and the Open Stage Control server
 *     (see OpenStageControlProcess.h) together,
 *   - a Record button to the right of Start/Stop, enabled while the engine
 *     is running. The first press starts recording the engine's output to a
 *     WAV file at the rate the device is running at, with one channel per
 *     selected output channel (2 -> stereo, 14 -> a 14-channel file). The
 *     next press stops the take and opens a "save as" dialog. See
 *     AudioRecorder.h for where the audio is written while recording, and
 *     what happens if the dialog is cancelled,
 *   - (not shown) Take Screenshot, Save Preset and Load Preset buttons. They
 *     were added in haste and how they should work is unsettled, so they are
 *     never put on screen; their code is kept for when it is. Screenshot
 *     captured the control GUI's pages with Playwright; the presets asked the
 *     connected browsers to write or read a .state file,
 *   - horizontal stereo VU meters monitoring the first two output channels,
 *     with peak hold and a green-yellow-red gradient,
 *   - a read-only panel listing the web addresses the control GUI can be
 *     opened at once it is running: the loopback address for a browser on
 *     this machine, plus this machine's address on each network it is
 *     attached to, for a tablet or phone on the same network. The text can
 *     be selected and copied, but not edited.
 *   - a status line reporting what is going on.
 *
 * Stopping keeps the app (and this window) alive so a different device or
 * channel count can be chosen and the engine started again.
 *
 * Layout metrics and all colours/fonts live in FormulsLookAndFeel.h.
 */

#pragma once

#include <JuceHeader.h>
#include "AudioRecorder.h"
#include "FormulsEngine.h"
#include "OpenStageControlProcess.h"
#include "EmbeddedGuiServer.h"
#include "SessionReplayer.h"
#include "ResourceLocator.h"
#include "StereoMeter.h"
#include "SpectralAnalyser.h"

namespace formuls
{

class MainComponent : public juce::Component,
                      private juce::MidiInputCallback
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

    /** Starts the engine and GUI server as if Start had been pressed, on the
        selected (system default) output device, falling back to the first
        one. Logs the GUI addresses and the status line to the console.
        If the engine does not come up -- no audio device on a headless box,
        or a device that will not open -- the app quits with exit status 1
        rather than sitting at a window nobody can see.
        Used by the --start command-line option (see Main.cpp). */
    void startOnLaunch();

private:
    void populateDeviceList();
    void startStopClicked();
    void startEverything();

    /** Stops the o-s-c server and the engine, finishing any recording first.
        @param offerToSaveRecording  true from the Stop button (a take in
                                     progress is finished and the save dialog
                                     opened); false when the app is shutting
                                     down, where a modal dialog is not an
                                     option -- the finished file is simply
                                     left where it was recorded. */
    void stopEverything (bool offerToSaveRecording);

    void recordClicked();
    void startRecording();

    /** Finishes the take, then (unless the app is closing) asks where to
        keep the file and moves it there. */
    void finishRecording (bool offerToSaveRecording);

    /** Called while a take runs: stops it cleanly if the destination is
        about to run out of space. On the appliance that destination can be
        the root filesystem, so this protects the machine and not just the
        recording -- see RecordingLocation.h. */
    void checkRecordingSpace();

    /** Enables/disables and re-labels every button whose availability depends
        on the engine or the recorder: record, screenshot and the two preset
        buttons. */
    void updateButtonStates();

    /** UX-logging builds only: records the whole session to Ogg Vorbis next
        to the gesture log, and logs a rec-start event to align the two. */
    void startSessionRecording();

    /** Writes one JSON event into the UX log, via the GUI server. */
    void sendUxLogEvent (const juce::var& event);

    /** The session log o-s-c is writing *for this run*, or a null File
        before it has opened one. Its existence is the real signal that the
        log server is up: the custom module creates it as it loads.

        Logs from earlier runs are ignored. The appliance accumulates them,
        and an old one answers "yes, already logged" to anything that is not
        unique to this session -- which silently stopped spec-start being
        announced at all, with no send and no give-up to show for it. */
    juce::File newestUxLog() const;

    /** True when this run's session log already contains `marker`. */
    bool uxLogContains (const juce::String& marker) const;

    /** Set just before o-s-c is launched; nothing older than this is a log
        belonging to this run. */
    juce::Time uxLogSince;

    /** Sends a one-off session-log event until it is actually in the log.

        A datagram sent before o-s-c has opened its .jsonl is simply lost,
        and the fixed 1500 ms delay this replaces was only a guess at how
        long that takes. On the appliance the log can open 13 s after the
        engine starts, and both announcements were lost every time: a
        session with 1601 spectral frames and no spec-start describing them,
        and no rec-start, which is what findSessionAudio() needs to replay
        the session's audio at all.

        So rather than guess, send and then check: the event counts as made
        only once it appears in the log. makeEvent returns a void var when
        the thing being announced has gone away, which abandons the attempt. */
    void announceUxLogEvent (juce::String marker,
                             std::function<juce::var()> makeEvent,
                             int sendsLeft,
                             int ticksUntilSend = 0);

    static constexpr int uxLogAnnounceSends = 6;      // sends, not ticks
    static constexpr int uxLogAnnounceGapTicks = 10;  // ~10 s between sends


    /** Replay mode (UX-logging builds): pick a session log, then play its
        audio while the GUI replays the session. See SessionReplayer.h. */
    void replayClicked();
    void beginReplay (const juce::File& sessionLog);
    void stopReplay();
    void replayTimerCallback();

    /** Sends one "spec" frame -- every engine channel's level and spectral
        descriptors -- to the session log. Runs at FORMULS_UXLOG_SPEC_HZ. */
    void spectralTimerCallback();

    /** Starts/stops the spectral logging timer and its analyser tap. Only a
        UX-logging build calls these; stopping is safe when not started. */
    void startSpectralLogging (int numChannels, double sampleRate);
    void stopSpectralLogging();

    /** The uxaudio file a session log's rec-start event names, or {} . */
    static juce::File findSessionAudio (const juce::File& sessionLog);

    void screenshotClicked();

    void savePresetClicked();
    void loadPresetClicked();

    /** Asks before replacing an existing preset, in the one case the file
        dialog's own warning cannot cover -- see savePresetClicked(). */
    void confirmOverwriteThenSave (const juce::File& file);

    /** Sends /STATE/SAVE, then hands over to awaitPresetSave(). */
    void sendPresetSave (const juce::File& file);

    /** Polls for the preset file to be written and reports what actually
        happened, retrying every kPresetPollIntervalMs until attemptsLeft runs
        out. Open Stage Control sends back nothing at all, so a file newer than
        `before` is the only evidence a save worked. */
    void awaitPresetSave (const juce::File& file, juce::Time before, int attemptsLeft);

    /** Checks the file is present and parses, then sends /STATE/OPEN. */
    void sendPresetLoad (const juce::File& file);

    /** ~/Documents/formuls/presets -- where both preset dialogs start. */
    static juce::File presetDirectory();

    /** Sends a one-string OSC message to the Open Stage Control server.
        @returns false if the socket could not be bound or the whole message
                 could not be written. A true return means the datagram left
                 this machine, not that anything acted on it. */
    bool sendOscToOsc (const juce::String& address, const juce::String& value);

    /** The same, with a numeric argument -- what a GUI widget's value has to
        be. Used to keep the tablet's record button showing what the recorder
        is actually doing. */
    bool sendOscFloatToOsc (const juce::String& address, float value);

    /** Tells the tablet whether a take is running, so its button matches the
        recorder however the take was started -- including from the Record
        button in this window, and including a start that failed. */
    void publishRecordingStateToGui();

    void setStatus (const juce::String& message);

    /** Fills the address panel: the GUI's web addresses when the server is
        running, or a short hint when it is not. */
    void updateAddressPanel (bool guiIsRunning);

    juce::AudioDeviceManager deviceManager;

    // MIDI keyboards: every MIDI input is listened to, including ones plugged
    // in later. Note-ons go to the engine; the synths with MIDI IN switched
    // on play them (by default none do).
    void enableAllMidiInputs();
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    juce::MidiDeviceListConnection midiDeviceListConnection;

    // Serves the GUI from inside the app instead of node + Open Stage Control
    // (ws-prototype), wired to the engine in-process: no OSC ports. Set
    // FORMULS_NODE_GUI=1 in the environment to go back to node and UDP.
    // Declared before the engine so it outlives it: the engine's PdOscOut
    // thread hands it packets until the engine stops.
    // A FORMULS_UXLOG=1 build always uses node: the session logger and Replay
    // mode are Open Stage Control custom modules (src/tools/uxlog/).
    const bool useNodeGui = juce::SystemStats::getEnvironmentVariable ("FORMULS_NODE_GUI", {}) == "1"
                         || OpenStageControlProcess::isUxLogBuild (findResourceRoot());
    EmbeddedGuiServer embeddedGui;

    // Declared before the engine so it outlives the engine's recording tap.
    AudioRecorder recorder;

    // The UX study's own take, running from Start to Stop alongside whatever
    // the participant records. Separate from `recorder` so that the two
    // cannot end one another: this is the take that cannot be redone.
    AudioRecorder sessionRecorder;

    // Polls the destination's free space while a take runs. Declared after
    // the recorder so it stops before the recorder it reads from is
    // destroyed.
    juce::TimedCallback diskGuard { [this] { checkRecordingSpace(); } };

    // INSTALL (live USB stick only, see InstallToDisk.h). Whether an install
    // has been asked for and not yet failed, and the last status line relayed
    // to the GUI, so the poll only sends when it changes.
    bool installRequested = false;
    juce::String lastInstallStatus;
    void handleInstallHold (int heldMs);
    void relayInstallStatus();
    juce::TimedCallback installStatusPoll { [this] { relayInstallStatus(); } };

    FormulsEngine engine;
    OpenStageControlProcess openStageControl;

    juce::Label titleLabel;
    juce::ComboBox audioDeviceBox;
    juce::ComboBox channelsBox;
    juce::ComboBox sampleRateBox;
    juce::TextButton startStopButton;
    juce::TextButton recordButton;
    juce::TextButton screenshotButton;
    juce::TextButton savePresetButton;
    juce::TextButton loadPresetButton;

    SessionReplayer replayer;
    bool replayAvailable = false;
    juce::TextButton replayButton;
    juce::TextButton playPauseButton;
    juce::Slider positionSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::Label replayTimeLabel;
    std::unique_ptr<juce::FileChooser> replayChooser;
    juce::TimedCallback replayTick { [this] { replayTimerCallback(); } };

    // Spectral descriptors per engine channel, written to the session log by
    // a UX-logging build only (SpectralAnalyser.h, docs/uxlog-spectral/).
    SpectralAnalyser spectral;
    juce::TimedCallback spectralTick { [this] { spectralTimerCallback(); } };
    juce::TextEditor addressPanel;
    StereoMeter vuMeter;
    juce::Label statusLabel;

    // Index-aligned: outputDeviceTypes[i] is the AudioIODeviceType that
    // reported outputDeviceNames[i]. Both are rebuilt by populateDeviceList().
    juce::StringArray outputDeviceNames;
    juce::StringArray outputDeviceTypes;

    // Kept alive while the (asynchronous, non-modal) save dialog is open.
    std::unique_ptr<juce::FileChooser> saveChooser;
    std::unique_ptr<juce::FileChooser> screenshotChooser;
    std::unique_ptr<juce::FileChooser> presetSaveChooser;
    std::unique_ptr<juce::FileChooser> presetLoadChooser;
    std::unique_ptr<juce::ChildProcess> screenshotProc;

    // True while either preset dialog is open. Both buttons check it, because
    // replacing a chooser while its dialog is showing destroys a live one.
    bool presetDialogOpen = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

} // namespace formuls
