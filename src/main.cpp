#include "platform.h"
#include "shared.h"
#include "proclaunch.h"

#include <atomic>
#include <thread>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <cstdarg>
#include <cerrno>
#include <csignal>

static std::atomic<bool> stop_program{false};

static pl_process children[2]{};
static bool child_running[2] = {false, false};

static std::string executable_path;

static void on_sigint(int)
{
    stop_program = true;
}

static void log_line(const char* format, ...)
{
    FILE* file = std::fopen("lab3.log", "a");

    if (!file)
        return;

    std::fprintf(
        file,
        "[%s] PID=%ld ",
        time_string().c_str(),
        get_pid()
    );

    va_list args;
    va_start(args, format);
    std::vfprintf(file, format, args);
    va_end(args);

    std::fprintf(
        file,
        " counter=%lld\n",
        static_cast<long long>(shared_data()->counter)
    );

    std::fflush(file);
    std::fclose(file);
}

static void reap_children()
{
    for (int i = 0; i < 2; ++i)
    {
        if (!child_running[i])
            continue;

        int code = 0;
        int result = pl_poll(&children[i], &code);

        if (result == 1)
        {
            child_running[i] = false;

            shared_lock();
            log_line(
                "copy %d finished, exit code=%d",
                i + 1,
                code
            );
            shared_unlock();
        }
    }
}

static void start_children()
{
    for (int i = 0; i < 2; ++i)
    {
        if (child_running[i])
        {
            int code = 0;
            int result = pl_poll(&children[i], &code);

            if (result == 0)
            {
                shared_lock();
                log_line(
                    "copy %d (pid %ld) is still running, not started",
                    i + 1,
                    children[i].pid
                );
                shared_unlock();

                continue;
            }

            if (result == 1)
                child_running[i] = false;
        }

        const char* args[] = {
            executable_path.c_str(),
            i == 0 ? "--copy1" : "--copy2",
            nullptr
        };

        if (pl_start(args, &children[i]) == 0)
        {
            child_running[i] = true;

            shared_lock();
            log_line(
                "started copy %d, child PID=%ld",
                i + 1,
                children[i].pid
            );
            shared_unlock();
        }
        else
        {
            shared_lock();
            log_line("failed to start copy %d", i + 1);
            shared_unlock();
        }
    }
}

static int run_copy1()
{
    shared_lock();

    log_line("copy 1 started");

    shared_data()->counter += 10;

    log_line("copy 1 added 10 and exits");

    shared_unlock();

    return 0;
}

static int run_copy2()
{
    shared_lock();

    log_line("copy 2 started");

    shared_data()->counter *= 2;

    log_line("copy 2 multiplied counter by 2");

    shared_unlock();

    sleep_ms(2000);

    shared_lock();

    shared_data()->counter /= 2;

    log_line("copy 2 divided counter by 2 and exits");

    shared_unlock();

    return 0;
}

static void timer_thread()
{
    int64_t next_tick = mono_ms() + 300;

    int64_t next_log = mono_ms() + 1000;
    int64_t next_spawn = mono_ms() + 3000;

    while (!stop_program)
    {
        int64_t now = mono_ms();

        int64_t left = next_tick - now;

        if (left > 0)
        {
            sleep_ms(left);
            continue;
        }

        next_tick += 300;

        shared_lock();

        SharedData* d = shared_data();

        d->counter++;

        now = mono_ms();

        if (d->leader_pid == get_pid())
        {
            d->leader_beat = now;
        }
        else if (
            d->leader_pid == 0 ||
            now - d->leader_beat > 1000
        )
        {
            d->leader_pid = get_pid();
            d->leader_beat = now;

            log_line("became the leader");

            next_log = now + 1000;
            next_spawn = now + 3000;
        }

        bool leader = (d->leader_pid == get_pid());

        shared_unlock();

        reap_children();

        if (!leader)
            continue;

        now = mono_ms();

        if (now >= next_log)
        {
            shared_lock();

            log_line(
                "counter update"
            );

            shared_unlock();

            next_log += 1000;
        }

        if (now >= next_spawn)
        {
            start_children();
            next_spawn += 3000;
        }
    }
}

int main(int argc, char* argv[])
{
    if (!shared_open("lab3"))
    {
        std::fprintf(stderr, "Cannot open shared memory\n");
        return 1;
    }

    executable_path = self_path();

    if (executable_path.empty())
    {
        std::fprintf(stderr, "Cannot get executable path\n");
        shared_close();
        return 1;
    }

    if (argc >= 2 && std::strcmp(argv[1], "--copy1") == 0)
    {
        int result = run_copy1();
        shared_close();
        return result;
    }

    if (argc >= 2 && std::strcmp(argv[1], "--copy2") == 0)
    {
        int result = run_copy2();
        shared_close();
        return result;
    }

    std::signal(SIGINT, on_sigint);

    shared_lock();
    log_line("program started");
    shared_unlock();

    std::thread timer(timer_thread);

    std::printf("Shared counter started.\n");
    std::printf("Enter a number to set counter.\n");
    std::printf("Enter q to quit.\n");

    char input[128];

    while (!stop_program)
    {
        if (!std::fgets(input, sizeof(input), stdin))
        {
            if (std::feof(stdin))
                break;

            if (errno == EINTR)
            {
                clearerr(stdin);
                continue;
            }

            break;
        }

        if (input[0] == 'q' || input[0] == 'Q')
            break;

        char* end = nullptr;

        errno = 0;
        long long value = std::strtoll(input, &end, 10);

        if (end == input || errno == ERANGE)
        {
            std::printf("Enter a valid number or q.\n");
            continue;
        }

        shared_lock();

        shared_data()->counter = value;

        log_line("counter changed by user");

        shared_unlock();

        std::printf("Counter updated.\n");
    }

    stop_program = true;

    if (timer.joinable())
        timer.join();

    shared_lock();

    if (shared_data()->leader_pid == get_pid())
    {
        shared_data()->leader_pid = 0;
        shared_data()->leader_beat = 0;
    }

    log_line("program exiting");

    shared_unlock();

    for (int i = 0; i < 2; ++i)
    {
        if (child_running[i])
        {
            int code = 0;
            pl_wait(&children[i], &code);
            child_running[i] = false;
        }
    }

    shared_close();

    return 0;
}
