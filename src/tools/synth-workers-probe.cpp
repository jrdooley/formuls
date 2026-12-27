// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2014-2026 James Dooley (aka formuls)

// Checks the synth workers (src/faust/synth-workers.h) in a built app's patch:
// the sound must be the same with them as without, one tick (64 samples)
// later. See src/tools/README.md.
//
//   synth-workers-probe render <libpd> <pd folder> <workers> <out.raw>
//       <workers>: 0, 2, ... through the environment, as in the apps, or
//       call:2 through formuls_synth_workers_start, as in the plugins
//   synth-workers-probe compare <off.raw> <on.raw>
//
// libpd is loaded at run time, so nothing needs to be linked.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
 #define NOMINMAX
 #include <windows.h>
 #include <tlhelp32.h>
#else
 #include <dirent.h>
 #include <dlfcn.h>
#endif

#ifdef __APPLE__
 #include <mach/mach.h>
#endif

static constexpr int rate = 48000, tick = 64, ticksPerCallback = 8, channels = 2;
static constexpr double notesAt = 7.0, measureFrom = 8.0, seconds = 14.0;

template <typename Fn>
static Fn* find (void* library, const char* name)
{
   #ifdef _WIN32
    auto* p = (void*) GetProcAddress ((HMODULE) library, name);
   #else
    auto* p = dlsym (library, name);
   #endif

    if (p == nullptr)
    {
        std::printf ("libpd has no %s\n", name);
        std::exit (1);
    }

    return (Fn*) p;
}

static void printHook (const char* s)
{
    if (std::strstr (s, "error") || std::strstr (s, "couldn"))
        std::fputs (s, stdout);
}

#ifdef _WIN32
// Which base priorities Windows gives the workers: the threads that are ever
// above the ordinary range. "Pro Audio" is 24 or so. Windows lowers such a
// thread for a moment when they leave too little CPU for everything else, so
// one look is not enough: this counts what many looks find.
struct WorkerPriorities
{
    std::map<DWORD, std::map<long, int>> seen;   // thread, priority, times

    void look()
    {
        auto snapshot = CreateToolhelp32Snapshot (TH32CS_SNAPTHREAD, 0);
        THREADENTRY32 t {};
        t.dwSize = sizeof (t);

        for (auto more = Thread32First (snapshot, &t); more; more = Thread32Next (snapshot, &t))
            if (t.th32OwnerProcessID == GetCurrentProcessId() && t.th32ThreadID != GetCurrentThreadId())
                ++seen[t.th32ThreadID][t.tpBasePri];

        CloseHandle (snapshot);
    }

    // Returns how many workers ever had real-time priority.
    int print (const char* when)
    {
        int realtime = 0;

        for (const auto& [thread, priorities] : seen)
        {
            if (priorities.rbegin()->first < 15)
                continue;

            std::printf ("%s, worker %lu, priority x times seen:", when, thread);
            for (const auto& [priority, times] : priorities) std::printf (" %ldx%d", priority, times);
            std::printf ("\n");
            ++realtime;
        }

        seen.clear();
        return realtime;
    }
};
#endif

static int countThreads()
{
    int count = 0;
   #if defined(_WIN32)
    auto snapshot = CreateToolhelp32Snapshot (TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 t {};
    t.dwSize = sizeof (t);

    for (auto more = Thread32First (snapshot, &t); more; more = Thread32Next (snapshot, &t))
        count += t.th32OwnerProcessID == GetCurrentProcessId() ? 1 : 0;

    CloseHandle (snapshot);
   #elif defined(__APPLE__)
    thread_act_array_t threads;
    mach_msg_type_number_t n = 0;

    if (task_threads (mach_task_self(), &threads, &n) == KERN_SUCCESS)
        vm_deallocate (mach_task_self(), (vm_address_t) threads, n * sizeof (thread_act_t));

    count = (int) n;
   #else
    if (auto* tasks = opendir ("/proc/self/task"))
    {
        while (auto* entry = readdir (tasks))
            count += entry->d_name[0] != '.' ? 1 : 0;

        closedir (tasks);
    }
   #endif
    return count;
}

// The formuls~ that Pd has loaded, found as FormulsEngine::findInSynth does.
static void* findSynth (const std::string& patchFolder)
{
   #if defined(_WIN32)
    return (void*) GetModuleHandleA ((patchFolder + "\\externals\\formuls~.dll").c_str());
   #elif defined(__APPLE__)
    return dlopen ((patchFolder + "/externals/formuls~.pd_darwin").c_str(), RTLD_NOW | RTLD_NOLOAD);
   #else
    return dlopen ((patchFolder + "/externals/formuls~.pd_linux").c_str(), RTLD_NOW | RTLD_NOLOAD);
   #endif
}

static int render (const char* libpdPath, const char* patchFolder, const char* workersWanted, const char* outPath)
{
    const bool byCall = std::strncmp (workersWanted, "call:", 5) == 0;
    const char* workers = byCall ? workersWanted + 5 : workersWanted;
   #ifdef _WIN32
    _putenv_s ("FORMULS_SYNTH_THREADS", byCall ? "" : workers);   // as FormulsEngine::start does
    SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    void* pd = (void*) LoadLibraryExA (libpdPath, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
   #else
    if (byCall) unsetenv ("FORMULS_SYNTH_THREADS");
    else        setenv ("FORMULS_SYNTH_THREADS", workers, 1);
    void* pd = dlopen (libpdPath, RTLD_NOW | RTLD_GLOBAL);
   #endif

    if (pd == nullptr)
    {
        std::printf ("could not load %s\n", libpdPath);
        return 1;
    }

    find<void (void (*) (const char*))> (pd, "libpd_set_printhook") (printHook);
    find<int()> (pd, "libpd_init")();
    find<int (int, int, int)> (pd, "libpd_init_audio") (0, channels, rate);

    auto* startMessage  = find<int (int)> (pd, "libpd_start_message");
    auto* addFloat      = find<void (float)> (pd, "libpd_add_float");
    auto* finishMessage = find<int (const char*, const char*)> (pd, "libpd_finish_message");
    auto* process       = find<int (int, const float*, float*)> (pd, "libpd_process_float");

    startMessage (1);
    addFloat (1.0f);
    finishMessage ("pd", "dsp");

    void* patch = nullptr;
    const auto open = [&]
    {
        patch = find<void* (const char*, const char*)> (pd, "libpd_openfile") ("_main.pd", patchFolder);

        if (patch == nullptr)
        {
            std::printf ("could not open _main.pd in %s\n", patchFolder);
            return false;
        }

        if (! byCall)
            return true;

        auto* synth = findSynth (patchFolder);
        const int running = synth != nullptr ? find<int (int)> (synth, "formuls_synth_workers_start") (std::atoi (workers)) : -1;

        if (running != std::atoi (workers))
            std::printf ("FAIL: asked for %s workers, got %d\n", workers, running);

        return running == std::atoi (workers);
    };

    if (! open())
        return 1;

    find<int (const char*, float)> (pd, "libpd_float") ("formuls-app-osc", 1.0f);

    const auto send = [&] (const std::string& address, std::initializer_list<float> values)
    {
        startMessage ((int) values.size());
        for (auto v : values) addFloat (v);
        finishMessage ("formuls-osc-in", address.c_str());
    };

    std::FILE* out = std::fopen (outPath, "wb");

    if (out == nullptr)
    {
        std::printf ("could not write %s\n", outPath);
        return 1;
    }

    using Clock = std::chrono::steady_clock;
    const float in[tick * channels] {};
    float block[tick * channels];
    std::vector<double> times;
    const double period = (double) (tick * ticksPerCallback) / rate;
    const int callbacks = (int) (seconds / period);
    bool playing = false;
    auto next = Clock::now();
   #ifdef _WIN32
    WorkerPriorities priorities;
   #endif

    for (int n = 0; n < callbacks; ++n)
    {
        if (! playing && n * period >= notesAt)
        {
            playing = true;
            send ("volumemaster", { 1 });
            send ("masteramp", { 1 });
            send ("mutemaster", { 0 });

            for (int s = 1; s <= 6; ++s)
            {
                const auto id = std::to_string (s);
                send ("adsron" + id, { 0 });
                send ("volume" + id, { 0.7f });
                send ("oscfreqwave" + id, { 0.2f + 0.1f * (float) s, 0.1f * (float) s });
                send ("panning" + id, { 0.1f + 0.1f * (float) s });
            }
        }

        // One callback per period, so the workers sleep and wake as they do
        // behind a sound card.
        std::this_thread::sleep_until (next);
        next = std::max (next + std::chrono::duration_cast<Clock::duration> (std::chrono::duration<double> (period)),
                         Clock::now() - std::chrono::milliseconds (50));
        const auto start = Clock::now();

        for (int t = 0; t < ticksPerCallback; ++t)
        {
            process (1, in, block);
            std::fwrite (block, sizeof (float), tick * channels, out);
        }

        if (n * period >= measureFrom)
            times.push_back (std::chrono::duration<double, std::milli> (Clock::now() - start).count());

       #ifdef _WIN32
        if (n % 10 == 0)
            priorities.look();
       #endif
    }

    std::fclose (out);
    std::sort (times.begin(), times.end());
    double sum = 0;
    for (auto t : times) sum += t;
    std::printf ("%s workers: %d callbacks of %.2f ms, average %.2f ms, 99th percentile %.2f, longest %.2f\n",
                 workers, (int) times.size(), period * 1000.0, sum / (double) times.size(),
                 times[times.size() * 99 / 100], times.back());
   #ifdef _WIN32
    priorities.print ("full load");

    // Again with a pause of three times as long as the work took.
    for (int n = 0; n < 200; ++n)
    {
        const auto start = Clock::now();
        for (int t = 0; t < ticksPerCallback; ++t) process (1, in, block);
        priorities.look();
        std::this_thread::sleep_for (3 * (Clock::now() - start));
    }

    if (priorities.print ("quarter load") != std::atoi (workers))
    {
        std::printf ("FAIL: a worker did not get real-time priority\n");
        return 1;
    }
   #endif

    // Closing the patch must end the workers, or a plugin would leave them
    // behind in its host; opening it again must bring them back. Asking for 0
    // only changes what the next patch gets, so it is a way to ask how many run.
    auto* close = find<void (void*)> (pd, "libpd_closefile");
    auto* running = find<int (int)> (findSynth (patchFolder), "formuls_synth_workers_start");
    const int before = running (0), threadsBefore = countThreads();
    close (patch);
    const int closed = running (0), threadsClosed = countThreads();

    if (! open())
        return 1;

    for (int t = 0; t < 1000; ++t)
        process (1, in, block);

    const int reopened = running (0);
    close (patch);
    const int closedAgain = running (0);
    std::printf ("workers: %d playing, %d closed, %d reopened, %d closed (all threads: %d, then %d)\n",
                 before, closed, reopened, closedAgain, threadsBefore, threadsClosed);

    if (before != std::atoi (workers) || reopened != before || closed != 0 || closedAgain != 0)
    {
        std::printf ("FAIL: the workers did not start and end with the patch\n");
        return 1;
    }

    std::fflush (stdout);
    return 0;
}

static std::vector<float> load (const char* path)
{
    std::vector<float> samples ((size_t) (seconds * rate) * channels);
    std::FILE* f = std::fopen (path, "rb");
    samples.resize (f != nullptr ? std::fread (samples.data(), sizeof (float), samples.size(), f) : 0);
    if (f != nullptr) std::fclose (f);
    return samples;
}

static int compare (const char* offPath, const char* onPath)
{
    const auto off = load (offPath), on = load (onPath);
    const auto from = (size_t) (measureFrom * rate) * channels;
    const auto late = (size_t) tick * channels;
    const auto to = std::min (off.size(), on.size());

    if (to < from + rate)
    {
        std::printf ("FAIL: a recording is missing or too short\n");
        return 1;
    }

    // How far `on`, `shift` samples later, is from `off`, in dB below `off`.
    const auto difference = [&] (size_t shift)
    {
        double signal = 0, error = 0;

        for (size_t i = from; i + shift < to; ++i)
        {
            const double e = (double) on[i + shift] - off[i];
            signal += (double) off[i] * off[i];
            error += e * e;
        }

        return std::make_pair (std::sqrt (signal / (double) (to - from)),
                               10.0 * std::log10 (std::max (error, 1e-30) / std::max (signal, 1e-30)));
    };

    const auto [level, inPlace] = difference (0);
    const double shifted = difference (late).second;
    std::printf ("level %.4f, difference %.1f dB in place, %.1f dB one tick later\n", level, inPlace, shifted);

    if (level < 0.001)   { std::printf ("FAIL: silent, so this proves nothing\n"); return 1; }
    if (shifted > -100)  { std::printf ("FAIL: the workers change the sound\n"); return 1; }
    if (inPlace < -100)  { std::printf ("FAIL: not one tick late, so the workers did not run\n"); return 1; }

    std::printf ("ok: same sound, one tick later\n");
    return 0;
}

int main (int argc, char** argv)
{
    if (argc == 6 && std::string (argv[1]) == "render")
    {
        // Straight out: libpd stays open, as it does in the app.
        const int result = render (argv[2], argv[3], argv[4], argv[5]);
        std::fflush (stdout);
        return result;
    }

    if (argc == 4 && std::string (argv[1]) == "compare")
        return compare (argv[2], argv[3]);

    std::printf ("usage: synth-workers-probe render <libpd> <pd folder> <workers> <out.raw>\n"
                 "       synth-workers-probe compare <off.raw> <on.raw>\n");
    return 2;
}
