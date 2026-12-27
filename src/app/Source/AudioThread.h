// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2014-2026 James Dooley (aka formuls)

#pragma once

/*
 * AudioThread.h -- keeps the audio thread on time (Linux), and says when it
 * was not.
 *
 * On Linux JUCE's ALSA thread runs at ordinary priority: Priority::high maps
 * onto SCHED_OTHER, which has no priorities. Any other process can then delay
 * it. promote() asks for SCHED_RR for that one thread, from inside its own
 * callback. macOS and Windows already do this for audio threads, so there it
 * does nothing. Without the right to ask (RLIMIT_RTPRIO, which the appliance's
 * formuls.service grants) audio carries on at ordinary priority.
 *
 * Real-time priority needs PdLock with it. The GUI's messages hold Pd's lock
 * on the message thread, and with a plain lock a real-time audio thread would
 * wait for as long as anything else kept that ordinary thread off the CPU.
 * PdLock is taken around every use of Pd that can coincide with audio, and
 * inherits priority: whoever holds it runs at the audio thread's priority for
 * as long as audio is waiting, and the unlock hands it straight to audio.
 * So audio waits for one message at the most, never for a queue of them.
 */

#include <juce_core/juce_core.h>

#include <atomic>
#include <cstdlib>

#if JUCE_LINUX
 #include <pthread.h>
 #include <sched.h>
#endif

namespace formuls
{

class PdLock
{
public:
   #if JUCE_LINUX
    PdLock()
    {
        pthread_mutexattr_t attr;
        pthread_mutexattr_init (&attr);
        pthread_mutexattr_setprotocol (&attr, PTHREAD_PRIO_INHERIT);
        pthread_mutex_init (&mutex, &attr);
        pthread_mutexattr_destroy (&attr);
    }

    ~PdLock()                       { pthread_mutex_destroy (&mutex); }
    void enter() const noexcept     { pthread_mutex_lock (&mutex); }
    void exit() const noexcept      { pthread_mutex_unlock (&mutex); }

private:
    mutable pthread_mutex_t mutex;
   #else
    PdLock() = default;
    void enter() const noexcept     {}   // Pd's own lock is enough
    void exit() const noexcept      {}
   #endif

public:
    using ScopedLockType = juce::GenericScopedLock<PdLock>;

private:
    JUCE_DECLARE_NON_COPYABLE (PdLock)
};

class AudioThread
{
public:
    /** Message thread, before the callbacks start. */
    void prepare (double periodMs)
    {
        deadlineMs = periodMs;
        promoted = false;
    }

    /** Audio thread, first thing in every callback. */
    void callbackStarted() noexcept
    {
        startTicks = juce::Time::getHighResolutionTicks();

        if (! promoted)
        {
            promoted = true;
            promote();
        }
    }

    /** Audio thread, last thing in every callback. */
    void callbackFinished() noexcept
    {
        const auto ms = 1000.0f * (float) juce::Time::highResolutionTicksToSeconds (
                                       juce::Time::getHighResolutionTicks() - startTicks);

        if (deadlineMs > 0 && ms > (float) deadlineMs)
        {
            lateCallbacks.fetch_add (1, std::memory_order_relaxed);

            if (ms > worstMs.load (std::memory_order_relaxed))
                worstMs.store (ms, std::memory_order_relaxed);
        }
    }

    /** Message thread, regularly: logs what the audio thread cannot. */
    void report()
    {
        if (const auto result = promotion.exchange (notTried); result != notTried)
            juce::Logger::writeToLog (result > 0
                ? "audio thread: real-time priority " + juce::String (result)
                : "audio thread: ordinary priority (" + juce::String (result == switchedOff
                      ? "FORMULS_RT_PRIORITY=0" : "no permission for real-time") + ")");

        const auto now = juce::Time::getMillisecondCounter();

        if (now - lastReport < 10000)
            return;

        lastReport = now;

        // A late callback eats into the device's buffer; it is only heard if
        // several come close together.
        if (const auto late = lateCallbacks.exchange (0); late > 0)
            juce::Logger::writeToLog ("possible dropout: " + juce::String (late)
                + " audio callback(s) took longer than " + juce::String (deadlineMs, 1)
                + " ms (longest " + juce::String (worstMs.exchange (0.0f), 1) + " ms)");
    }

private:
    enum { notTried = 0, switchedOff = -1, refused = -2 };

    void promote() noexcept
    {
       #if JUCE_LINUX
        const auto* setting = std::getenv ("FORMULS_RT_PRIORITY");
        const auto priority = setting != nullptr ? std::atoi (setting) : defaultPriority;

        if (priority <= 0)
        {
            promotion = switchedOff;
            return;
        }

        sched_param param {};
        param.sched_priority = juce::jlimit (sched_get_priority_min (SCHED_RR),
                                             sched_get_priority_max (SCHED_RR), priority);

        promotion = pthread_setschedparam (pthread_self(), SCHED_RR, &param) == 0
                        ? param.sched_priority : (int) refused;
       #endif
    }

    // Above ordinary work, below the kernel's own real-time threads (99).
    static constexpr int defaultPriority = 60;

    double deadlineMs = 0;
    bool promoted = false;          // audio thread only, once callbacks run
    juce::int64 startTicks = 0;     // audio thread only
    std::atomic<int> promotion { notTried };
    std::atomic<int> lateCallbacks { 0 };
    std::atomic<float> worstMs { 0.0f };
    juce::uint32 lastReport = 0;    // message thread only
};

} // namespace formuls
