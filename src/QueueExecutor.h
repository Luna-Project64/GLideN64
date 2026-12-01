#pragma once

// This is an elaborate implementation of macOS dispatch queue
// It always persists the 'thread' that is executing
// That means that 'sync' is always executing on either created thread or in current thread
// Similarly to macOS impl 'async' always ex

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

class QueueExecutor {
public:
    using Task = std::function<void()>;
    using TaskStart = std::function<bool()>;
    QueueExecutor() = default;
    // Normally stop() has joined the thread by now. If the host never closed the ROM (e.g. it
    // killed its emulation thread and then called ExitProcess), this runs from the static
    // PluginAPI destructor during DLL_PROCESS_DETACH, where the executor thread is already gone
    // and joining or locking mutex_ is unsafe. A joinable std::thread would call std::terminate,
    // so let it go instead.
    ~QueueExecutor()
    {
        if (executor_.joinable())
            executor_.detach();
    }

    void start(TaskStart fn);
    template<typename Fn>
    bool sync(Fn fn)
    {
        bool notify;
        bool executeNow = false;
        std::atomic<bool> finished{ false };

        {
            std::lock_guard lck(mutex_);
            if (!canSubmit_)
                return false;

            if (allowSameThreadExec_ && !hasPendingTasks())
            {
                executeNow = true;
                busy_ = true;
            }
            else
            {
                // either busy or tasks are present, defer to thread
                executeNow = false;
                notify = !hasPendingTasks();
                tasks_.emplace_back([&finished, afn{ std::move(fn) }]()
                    {
                        afn();
                        finished.store(true);
                        finished.notify_one();
                    });
            }
        }

        if (executeNow)
        {
            // we are executing the task on the same thread
            fn();
            {
                // we are done executing stolen task, unbusy and maybe wakeup the thread
                std::lock_guard lck(mutex_);
                if (!canSubmit_)
                    return false;

                busy_ = false;
                notify = !tasks_.empty();
            }

            if (notify)
            {
                cv_.notify_one();
            }
        }
        else
        {
            // just notify the thread and wait for execution to be done similarly to 'async'
            if (notify)
            {
                cv_.notify_one();
            }

            finished.wait(false);
        }

        return true;
    }

    bool async(Task);
    void stop(Task = {});

    bool stopAsync(Task = {});
    void stopWait();

private:
    // currently there is a task that is being executed, either in sync thread or in executor thread
    bool hasPendingTasks() const
    {
        return busy_ || !tasks_.empty();
    }

    // called by executor to check if there is anything it needs to execute
    bool hasPendingTasksForExecutor() const
    {
        return !busy_ && !tasks_.empty();
    }

    // OpenGL will be unhappy if different thread will attempt to execute the code related to it
    // This flag will force execution on 'executor' even if current thread can be used instead
    bool allowSameThreadExec_ = false;

    // Lots of shimes needed for the tasks queue, built around condvar + deque
    std::condition_variable cv_;
    std::mutex mutex_;
    std::deque<Task> tasks_;
    bool running_ = false;
    bool busy_ = false;
    bool canSubmit_ = false;

    // The Executor as it goes
    std::thread executor_;

    void loop();
};
