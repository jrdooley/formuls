// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2014-2026 James Dooley (aka formuls)

/*
 * synth-workers.h -- runs each formuls~ on a worker thread.
 *
 * Pd computes its whole DSP graph on one thread, so six synths queue up behind
 * each other on one core. This wraps the class Faust generates (formuls_core)
 * in one that Pd's Faust wrapper uses in its place (formuls). At every tick it
 *
 *   1. collects the block it handed over one tick ago,
 *   2. copies in the new input and the current control values,
 *   3. hands the next block over, and returns.
 *
 * So the synths run at the same time as each other and as the rest of Pd, and
 * come out one tick (64 samples, 1.3 ms at 48 kHz) late. Pd itself stays
 * single-threaded: a worker only ever touches one formuls_core and that job's
 * own buffers. Pd's messages write to stand-in control values ("shadows"),
 * copied across in step 2, so a worker never sees one change mid-block.
 *
 * Off by default. FORMULS_SYNTH_THREADS=<n> in the environment starts n
 * workers; without it the synth is computed in place, with no added latency.
 * The Mac and Windows apps set it for themselves (FormulsEngine::start). The
 * plugins must not change their host's environment, so they call
 * formuls_synth_workers_start instead; the environment, if set, still wins.
 *
 * The workers run only while there is a formuls~: they start with the first
 * and have ended when the last one's destructor returns. So once a plugin has
 * closed its patch, nothing of it is left running in the host.
 *
 * The Pd thread never waits on work nobody has started: it runs the block
 * itself. Workers take on the scheduling policy and priority of the thread
 * that feeds them (on macOS its time constraint), so real-time audio is not
 * left waiting on an ordinary thread. On Windows they register as "Pro Audio"
 * with the system's multimedia scheduler, as JUCE's WASAPI thread does.
 *
 * The build scripts include it into Faust's puredata.cpp, just after the
 * generated class. Compile with
 * -Dmydsp=formuls_core -DSYNTH_WORKERS_CLASS=formuls: the first names the
 * generated class, the second the Pd object. (Not faust's -cn, which renames
 * the Pd object too.)
 */

#pragma once

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <avrt.h>
 #pragma comment (lib, "avrt.lib")
#else
 #include <pthread.h>
 #include <sched.h>
#endif

#if defined(__APPLE__)
 #include <dispatch/dispatch.h>
 #include <mach/mach.h>
 #include <mach/thread_policy.h>
#elif ! defined(_WIN32)
 #include <semaphore.h>
#endif

#if defined(__x86_64__) || defined(_M_X64)
 #define SYNTH_WORKERS_X64 1
 #include <immintrin.h>
#endif

namespace synth_workers
{

inline void cpuRelax()
{
   #if SYNTH_WORKERS_X64
    _mm_pause();
   #elif defined(__aarch64__)
    __asm__ __volatile__ ("yield");
   #endif
}

// Lets another thread that is ready have this CPU.
inline void yieldCpu()
{
   #if defined(_WIN32)
    SwitchToThread();
   #else
    sched_yield();
   #endif
}

// The process's own environment on Windows: a DLL has a separate C runtime,
// and with it a separate getenv.
inline int threadsFromEnvironment()   // -1: not set
{
   #if defined(_WIN32)
    char setting[16] = {};
    const auto length = GetEnvironmentVariableA ("FORMULS_SYNTH_THREADS", setting, sizeof (setting));
    return length > 0 && length < sizeof (setting) ? std::atoi (setting) : -1;
   #else
    const char* setting = std::getenv ("FORMULS_SYNTH_THREADS");
    return setting != nullptr && *setting != 0 ? std::atoi (setting) : -1;
   #endif
}

// Per thread, so every worker needs it: without it a decaying tail turns into
// denormals and costs many times more.
inline void flushDenormals()
{
   #if SYNTH_WORKERS_X64
    _mm_setcsr (_mm_getcsr() | 0x8040);
   #elif defined(__aarch64__)
    unsigned long long fpcr;
    __asm__ __volatile__ ("mrs %0, fpcr" : "=r" (fpcr));
    __asm__ __volatile__ ("msr fpcr, %0" : : "r" (fpcr | (1ull << 24)));
   #endif
}

class Semaphore
{
public:
   #if defined(__APPLE__)
    Semaphore() : sem (dispatch_semaphore_create (0)) {}
    void post() { dispatch_semaphore_signal (sem); }
    void wait() { dispatch_semaphore_wait (sem, DISPATCH_TIME_FOREVER); }
    bool tryWait() { return dispatch_semaphore_wait (sem, DISPATCH_TIME_NOW) == 0; }
private:
    dispatch_semaphore_t sem;
   #elif defined(_WIN32)
    Semaphore() : sem (CreateSemaphoreW (nullptr, 0, 0x7fffffff, nullptr)) {}
    void post() { ReleaseSemaphore (sem, 1, nullptr); }
    void wait() { WaitForSingleObject (sem, INFINITE); }
    bool tryWait() { return WaitForSingleObject (sem, 0) == WAIT_OBJECT_0; }
private:
    HANDLE sem;
   #else
    Semaphore() { sem_init (&sem, 0, 0); }
    void post() { sem_post (&sem); }
    void wait() { while (sem_wait (&sem) != 0) {} }   // EINTR: wait again
    bool tryWait() { return sem_trywait (&sem) == 0; }
private:
    sem_t sem;
   #endif
};

struct Job
{
    enum State { idle, queued, running, done };

    std::atomic<int>    state { idle };
    std::atomic<bool>   used { false };
    dsp*                core = nullptr;
    int                 frames = 0;
    std::vector<float>  inData, outData;
    std::vector<float*> in, out;
};

class Pool
{
public:
    // Never destroyed: workers may still be running when the process exits.
    static Pool& get()
    {
        static Pool* pool = new Pool();
        return *pool;
    }

    int numThreads() const { return threadsRunning.load (std::memory_order_acquire); }

    // Asks for this many workers, unless the environment has said how many.
    // Returns how many run. Not while audio is running.
    int start (int count)
    {
        const std::lock_guard<std::mutex> lock (lifetime);

        if (threadsFromEnvironment() < 0)
            wanted = count;

        if (synths > 0 && numThreads() == 0)
            startThreads();

        return numThreads();
    }

    // Has every worker call fn (context), soon and once. See
    // formuls_synth_workers_call.
    void callOnEach (void (*fn) (void*), void* context)
    {
        const std::lock_guard<std::mutex> lock (lifetime);   // not while they end

        if (numThreads() == 0)
            return;

        visitContext.store (context);
        visit.store (fn);
        visitNumber.fetch_add (1);

        for (int n = sleeping.load(); n > 0;)
            if (sleeping.compare_exchange_weak (n, n - 1))
                wake.post();
    }

    // A synth is born. Null when all slots are taken; it then computes in place.
    Job* acquire (dsp* core)
    {
        const std::lock_guard<std::mutex> lock (lifetime);

        for (auto& job : jobs)
        {
            bool expected = false;

            if (job.used.compare_exchange_strong (expected, true))
            {
                job.core = core;
                job.frames = 0;

                if (++synths == 1)
                    startThreads();

                return &job;
            }
        }

        return nullptr;
    }

    // A synth is gone; its job must be idle (see finish). Ends the workers if
    // it was the last.
    void release (Job& job)
    {
        const std::lock_guard<std::mutex> lock (lifetime);
        job.core = nullptr;
        job.used.store (false);

        if (--synths == 0)
            stopThreads();
    }

    void submit (Job& job)
    {
        matchPriority();
        job.state.store (Job::queued, std::memory_order_release);
        pending.fetch_add (1);

        // Only wake a worker that is asleep; an awake one sees `pending`.
        for (int n = sleeping.load(); n > 0;)
        {
            if (sleeping.compare_exchange_weak (n, n - 1))
            {
                wake.post();
                break;
            }
        }
    }

    // Returns once the job is idle, running it here if no worker has begun.
    void finish (Job& job)
    {
        if (job.state.load (std::memory_order_acquire) == Job::idle)
            return;

        if (! tryRun (job))
        {
            for (int spins = 1; job.state.load (std::memory_order_acquire) != Job::done; ++spins)
            {
                cpuRelax();

                // At equal real-time priority a yield lets the worker have
                // this CPU, should there be no other for it.
                if ((spins & 1023) == 0)
                    yieldCpu();
            }
        }

        job.state.store (Job::idle, std::memory_order_relaxed);
    }

private:
    Pool() : wanted (threadsFromEnvironment()) {}

    void startThreads()
    {
        for (int i = 0; i < wanted && i < 16; ++i)
        {
           #if defined(_WIN32)
            const auto thread = CreateThread (nullptr, 0, [] (void* pool) -> DWORD
                                              { static_cast<Pool*> (pool)->work(); return 0; }, this, 0, nullptr);

            if (thread == nullptr)
                break;

           #else
            pthread_t thread;

            if (pthread_create (&thread, nullptr, [] (void* pool) -> void*
                                { static_cast<Pool*> (pool)->work(); return nullptr; }, this) != 0)
                break;

           #if defined(__linux__)
            pthread_setname_np (thread, ("formuls-synth" + std::to_string (i + 1)).c_str());
           #endif
           #endif
            workers.push_back (thread);
        }

        threadsRunning.store ((int) workers.size(), std::memory_order_release);
    }

    // Every job is idle by now, so the workers are asleep or about to be.
    void stopThreads()
    {
        if (workers.empty())
            return;

        quitting.store (true);

        for (size_t i = 0; i < workers.size(); ++i)
            wake.post();

        for (auto thread : workers)
        {
           #if defined(_WIN32)
            WaitForSingleObject (thread, INFINITE);
            CloseHandle (thread);
           #else
            pthread_join (thread, nullptr);
           #endif
        }

        workers.clear();
        threadsRunning.store (0);

        // As new, for the next patch. Above all, forget the function to call:
        // it may be in a plugin that is about to be unloaded.
        while (wake.tryWait()) {}
        sleeping.store (0);
        visitNumber.store (0);
        visit.store (nullptr);
        visitContext.store (nullptr);
       #if ! defined(_WIN32)
        feederKnown.store (false);
       #endif
       #if defined(__APPLE__)
        applied = {};
       #endif
        quitting.store (false);
    }

    bool tryRun (Job& job)
    {
        int expected = Job::queued;

        if (! job.state.compare_exchange_strong (expected, Job::running, std::memory_order_acq_rel))
            return false;

        pending.fetch_sub (1);
        job.core->compute (job.frames, job.in.data(), job.out.data());
        job.state.store (Job::done, std::memory_order_release);
        return true;
    }

    bool runAny()
    {
        for (auto& job : jobs)
            if (job.state.load (std::memory_order_relaxed) == Job::queued && tryRun (job))
                return true;

        return false;
    }

    void work()
    {
       #if defined(__APPLE__)
        pthread_set_qos_class_self_np (QOS_CLASS_USER_INTERACTIVE, 0);
       #elif defined(_WIN32)
        const auto mmcss = joinProAudio();
       #endif
        flushDenormals();
        int visitsMade = 0;

        while (! quitting.load())
        {
            if (const int n = visitNumber.load(); n != visitsMade)
            {
                visitsMade = n;
                visit.load() (visitContext.load());
            }

            if (runAny())
                continue;

            // The next synth usually hands over within microseconds, so look
            // for a moment before paying for a sleep and a wake.
            const auto giveUp = std::chrono::steady_clock::now() + std::chrono::microseconds (50);

            while (pending.load() <= 0 && std::chrono::steady_clock::now() < giveUp)
                for (int i = 0; i < 16; ++i)
                    cpuRelax();

            if (pending.load() > 0)
                continue;

            sleeping.fetch_add (1);

            // Handed over between the look and the sleep: take the sleep back,
            // unless a wake is already on its way, which has to be used up.
            if (pending.load() > 0)
            {
                bool takenBack = false;

                for (int n = sleeping.load(); n > 0 && ! takenBack;)
                    takenBack = sleeping.compare_exchange_weak (n, n - 1);

                if (takenBack)
                    continue;
            }

            wake.wait();
        }

       #if defined(_WIN32)
        if (mmcss != nullptr)
            AvRevertMmThreadCharacteristics (mmcss);
       #endif
    }

   #if defined(_WIN32)
    // Asks for the task and priority of JUCE's WASAPI thread. Only the thread
    // itself can ask, so this is not done in matchPriority.
    //
    // The first request after Windows has started also starts its scheduler
    // (MMCSS). Another thread asking at that moment can be told yes, with -1
    // for a handle and no error, and get nothing. So the workers ask one at a
    // time, and look at what they got, since others may be asking too.
    HANDLE joinProAudio()
    {
        const std::lock_guard<std::mutex> lock (joining);

        for (int attempt = 0; attempt < 50; ++attempt)
        {
            DWORD task = 0;
            const auto mmcss = AvSetMmThreadCharacteristicsW (L"Pro Audio", &task);

            if (mmcss != nullptr)
                AvSetMmThreadPriority (mmcss, AVRT_PRIORITY_NORMAL);

            if (GetThreadPriority (GetCurrentThread()) >= THREAD_PRIORITY_TIME_CRITICAL)
                return mmcss;

            if (mmcss != nullptr)
                AvRevertMmThreadCharacteristics (mmcss);

            Sleep (10);
        }

        SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        return nullptr;
    }

    std::mutex joining;
   #endif

    // Gives the workers the feeding thread's policy and priority. Costs a
    // thread-id comparison, except when the audio thread is a new one. Some
    // plugin hosts use another of their threads for every block, so then the
    // workers are only touched if the new one's scheduling differs.
    void matchPriority()
    {
       #if ! defined(_WIN32)   // there each worker sees to itself, in work()
        const auto self = pthread_self();

        if (feederKnown.load (std::memory_order_relaxed)
            && pthread_equal (feeder.load (std::memory_order_relaxed), self))
            return;

        feeder.store (self);
        feederKnown.store (true);

       #if defined(__APPLE__)
        // Core Audio's thread has a time constraint ("this much work in every
        // period"), which pthread_getschedparam does not show.
        thread_time_constraint_policy_data_t constraint {};
        mach_msg_type_number_t count = THREAD_TIME_CONSTRAINT_POLICY_COUNT;
        boolean_t isDefault = FALSE;   // comes back TRUE if the thread has none

        const bool realtime = thread_policy_get (pthread_mach_thread_np (self), THREAD_TIME_CONSTRAINT_POLICY,
                                                 (thread_policy_t) &constraint, &count, &isDefault) == KERN_SUCCESS
                              && ! isDefault && constraint.computation > 0;

        if (realtime && std::memcmp (&constraint, &applied, sizeof (constraint)) != 0)
        {
            applied = constraint;

            for (auto& worker : workers)
                thread_policy_set (pthread_mach_thread_np (worker), THREAD_TIME_CONSTRAINT_POLICY,
                                   (thread_policy_t) &constraint, THREAD_TIME_CONSTRAINT_POLICY_COUNT);
        }
       #else
        int policy = SCHED_OTHER;
        sched_param param {};

        if (pthread_getschedparam (self, &policy, &param) == 0)
        {
            for (auto& worker : workers)
            {
                int current = SCHED_OTHER;
                sched_param now {};

                if (pthread_getschedparam (worker, &current, &now) != 0
                    || current != policy || now.sched_priority != param.sched_priority)
                    pthread_setschedparam (worker, policy, &param);
            }
        }
       #endif
       #endif
    }

    Job                    jobs[32];
    std::mutex             lifetime;       // the four below; not taken in compute()
    int                    wanted = 0, synths = 0;
   #if defined(_WIN32)
    std::vector<HANDLE>    workers;
   #else
    std::vector<pthread_t> workers;
   #endif
    std::atomic<int>       threadsRunning { 0 };
    std::atomic<bool>      quitting { false };
    std::atomic<int>       pending { 0 }, sleeping { 0 };
    Semaphore              wake;
    std::atomic<void (*) (void*)> visit { nullptr };
    std::atomic<void*>     visitContext { nullptr };
    std::atomic<int>       visitNumber { 0 };
   #if ! defined(_WIN32)
    std::atomic<pthread_t> feeder { pthread_t() };
    std::atomic<bool>      feederKnown { false };
   #endif
   #if defined(__APPLE__)
    thread_time_constraint_policy_data_t applied {};   // what the workers have
   #endif
};

/*  A Faust UI that gives the real UI a stand-in for every control. */
class ShadowUI : public UI
{
public:
    struct Control { float shadow; float* real; bool isOutput; };

    explicit ShadowUI (std::deque<Control>& c) : controls (c) {}

    UI* target = nullptr;

    void openTabBox (const char* l) override        { target->openTabBox (l); }
    void openHorizontalBox (const char* l) override { target->openHorizontalBox (l); }
    void openVerticalBox (const char* l) override   { target->openVerticalBox (l); }
    void closeBox() override                        { target->closeBox(); }

    void addButton (const char* l, float* z) override      { target->addButton (l, shadowOf (z, false)); }
    void addCheckButton (const char* l, float* z) override { target->addCheckButton (l, shadowOf (z, false)); }

    void addVerticalSlider (const char* l, float* z, float i, float lo, float hi, float s) override
    { target->addVerticalSlider (l, shadowOf (z, false), i, lo, hi, s); }
    void addHorizontalSlider (const char* l, float* z, float i, float lo, float hi, float s) override
    { target->addHorizontalSlider (l, shadowOf (z, false), i, lo, hi, s); }
    void addNumEntry (const char* l, float* z, float i, float lo, float hi, float s) override
    { target->addNumEntry (l, shadowOf (z, false), i, lo, hi, s); }
    void addHorizontalBargraph (const char* l, float* z, float lo, float hi) override
    { target->addHorizontalBargraph (l, shadowOf (z, true), lo, hi); }
    void addVerticalBargraph (const char* l, float* z, float lo, float hi) override
    { target->addVerticalBargraph (l, shadowOf (z, true), lo, hi); }

    void addSoundfile (const char* l, const char* f, Soundfile** z) override { target->addSoundfile (l, f, z); }

    void declare (float* z, const char* key, const char* value) override
    { target->declare (z != nullptr ? shadowOf (z, false) : nullptr, key, value); }

private:
    float* shadowOf (float* real, bool isOutput)
    {
        for (auto& c : controls)
        {
            if (c.real == real)
            {
                c.isOutput = c.isOutput || isOutput;
                return &c.shadow;
            }
        }

        controls.push_back ({ *real, real, isOutput });   // a deque: addresses stay put
        return &controls.back().shadow;
    }

    std::deque<Control>& controls;
};

} // namespace synth_workers

#if defined(_WIN32)
 #define SYNTH_WORKERS_EXPORT extern "C" __declspec (dllexport)
#else
 #define SYNTH_WORKERS_EXPORT extern "C" __attribute__ ((visibility ("default"), used))
#endif

// For FormulsEngine, which looks these up once the patch has loaded formuls~.

// Starts this many workers, unless FORMULS_SYNTH_THREADS has decided. Returns
// how many run. Call it before audio does.
SYNTH_WORKERS_EXPORT int formuls_synth_workers_start (int count)
{
    return synth_workers::Pool::get().start (count);
}

// Each worker calls fn (context) on its own thread. On the Mac this puts the
// workers in the audio device's workgroup, which only the thread itself can
// do. Both must stay valid until the last formuls~ has gone.
SYNTH_WORKERS_EXPORT void formuls_synth_workers_call (void (*fn) (void*), void* context)
{
    synth_workers::Pool::get().callOnEach (fn, context);
}

typedef mydsp SynthCore;   // the class Faust generated
#undef mydsp
#define mydsp SYNTH_WORKERS_CLASS

/*  What Pd's Faust wrapper sees as the synth, from here on. */
class mydsp : public dsp
{
public:
    mydsp() : core (new SynthCore())
    {
        job = synth_workers::Pool::get().acquire (core);
    }

    ~mydsp() override
    {
        if (job != nullptr)
        {
            synth_workers::Pool::get().finish (*job);
            synth_workers::Pool::get().release (*job);
        }

        delete core;
    }

    mydsp (const mydsp&) = delete;
    mydsp& operator= (const mydsp&) = delete;

    static void classInit (int rate)   { SynthCore::classInit (rate); }
    void metadata (Meta* m) override   { core->metadata (m); }

    int  getNumInputs() override       { return core->getNumInputs(); }
    int  getNumOutputs() override      { return core->getNumOutputs(); }
    int  getSampleRate() override      { return core->getSampleRate(); }
    dsp* clone() override              { return new mydsp(); }

    void buildUserInterface (UI* ui) override
    {
        settle();
        synth_workers::ShadowUI shadow (controls);
        shadow.target = ui;
        core->buildUserInterface (&shadow);
    }

    void init (int rate) override                     { settle(); core->init (rate); pullControls(); }
    void instanceInit (int rate) override             { settle(); core->instanceInit (rate); pullControls(); }
    void instanceConstants (int rate) override        { settle(); core->instanceConstants (rate); }
    void instanceResetUserInterface() override        { settle(); core->instanceResetUserInterface(); pullControls(); }
    void instanceClear() override                     { settle(); core->instanceClear(); }

    void compute (int frames, float** in, float** out) override
    {
        if (job == nullptr || synth_workers::Pool::get().numThreads() == 0)
        {
            pushControls();
            core->compute (frames, in, out);
            pullOutputs();
            return;
        }

        settle();
        pullOutputs();

        if (job->frames != frames)
            resize (frames);

        const auto bytes = (size_t) frames * sizeof (float);

        for (size_t i = 0; i < job->in.size(); ++i)
            std::memcpy (job->in[i], in[i], bytes);

        for (size_t i = 0; i < job->out.size(); ++i)
            std::memcpy (out[i], job->out[i], bytes);

        pushControls();
        synth_workers::Pool::get().submit (*job);
    }

private:
    void settle()
    {
        if (job != nullptr)
            synth_workers::Pool::get().finish (*job);
    }

    // First block, or a new block size: starts from one block of silence.
    void resize (int frames)
    {
        const auto n = (size_t) frames;
        job->in.resize ((size_t) core->getNumInputs());
        job->out.resize ((size_t) core->getNumOutputs());
        job->inData.assign (n * job->in.size(), 0.0f);
        job->outData.assign (n * job->out.size(), 0.0f);

        for (size_t i = 0; i < job->in.size(); ++i)   job->in[i]  = job->inData.data() + i * n;
        for (size_t i = 0; i < job->out.size(); ++i)  job->out[i] = job->outData.data() + i * n;

        job->frames = frames;
    }

    void pushControls() { for (auto& c : controls) if (! c.isOutput) *c.real = c.shadow; }
    void pullOutputs()  { for (auto& c : controls) if (c.isOutput)   c.shadow = *c.real; }
    void pullControls() { for (auto& c : controls)                   c.shadow = *c.real; }

    dsp* core;
    synth_workers::Job* job = nullptr;
    std::deque<synth_workers::ShadowUI::Control> controls;
};
