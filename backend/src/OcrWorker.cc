/*
This file runs the PaddleOCR Python worker (paddle_ocr/ocr_server.py) as a long-lived
child process and matches its JSON-line replies to waiting requests by id.

Process model: one child at a time, spawned lazily with stdin/stdout/stderr piped.
A reader thread parses stdout, a second thread drains stderr (PaddleOCR logs a lot
there, and a full pipe would freeze the child). If stdout reaches EOF, every waiting
request fails and the singleton is cleared so the next request spawns a fresh child.
*/

#include "moneymate/OcrWorker.h"

#ifdef _WIN32
#error "OcrWorker uses POSIX process APIs. On Windows, run the backend in Docker (see backend/Dockerfile)."
#endif

#include <drogon/drogon.h>
#include <json/json.h>
#include <trantor/utils/Logger.h>

#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <utility>

extern char** environ;

namespace moneymate
{
    namespace
    {
        // One request; `settle` lets exactly one of reply / error / timeout reach the caller.
        struct Request
        {
            std::string id;
            std::string image_path;
            OcrWorker::ExtractCallback callback;
            std::atomic<bool> settled{false};

            void settle(std::optional<std::vector<OcrBox>> boxes, std::string error)
            {
                if (!settled.exchange(true))
                    callback(std::move(boxes), std::move(error));
            }
        };

        std::string trimLine(std::string line)
        {
            while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
                line.pop_back();
            return line;
        }

        void makePipe(int fds[2])
        {
            if (::pipe(fds) != 0)
                throw std::runtime_error(std::string("pipe failed: ") + std::strerror(errno));
            // Our ends must not leak into other children; the child's copies are made by dup2,
            // which clears FD_CLOEXEC on the new descriptor.
            ::fcntl(fds[0], F_SETFD, FD_CLOEXEC);
            ::fcntl(fds[1], F_SETFD, FD_CLOEXEC);
        }

        std::vector<OcrBox> parseBoxes(const Json::Value &boxes)
        {
            std::vector<OcrBox> result;
            if (!boxes.isArray())
                return result;
            result.reserve(boxes.size());
            for (const auto &item : boxes)
            {
                OcrBox box;
                box.text = item.get("text", "").asString();
                box.score = item.get("score", 0.0).asDouble();
                box.x0 = item.get("x0", 0.0).asDouble();
                box.x1 = item.get("x1", 0.0).asDouble();
                box.y0 = item.get("y0", 0.0).asDouble();
                box.y1 = item.get("y1", 0.0).asDouble();
                result.push_back(std::move(box));
            }
            return result;
        }

        class Process;

        // Heap-allocated and never freed so detached worker threads can still use them
        // while static destructors run at process exit.
        std::mutex &singletonMutex()
        {
            static auto *mutex = new std::mutex;
            return *mutex;
        }
        std::shared_ptr<Process> &currentProcess()
        {
            static auto *current = new std::shared_ptr<Process>;
            return *current;
        }
        std::filesystem::path &paddleOcrDir()
        {
            static auto *dir = new std::filesystem::path("paddle_ocr");
            return *dir;
        }
        std::atomic<std::uint64_t> next_request_id{0};

        class Process : public std::enable_shared_from_this<Process>
        {
          public:
            static std::shared_ptr<Process> spawn(const std::filesystem::path &dir);

            ~Process()
            {
                closeFd(stdin_fd_);
                closeFd(stdout_fd_);
                closeFd(stderr_fd_);
            }

            void submit(const std::shared_ptr<Request> &request)
            {
                std::unique_lock lock(state_mutex_);
                if (dead_)
                {
                    const auto error = dead_error_;
                    lock.unlock();
                    request->settle(std::nullopt, error);
                    return;
                }
                if (!ready_)
                {
                    // Sent once the worker prints {"ready": true}.
                    waiting_.push_back(request);
                    return;
                }
                pending_[request->id] = request;
                lock.unlock();
                send(request);
            }

            void onReady(OcrWorker::ReadyCallback callback)
            {
                std::unique_lock lock(state_mutex_);
                if (ready_ || dead_)
                {
                    const auto error = dead_ ? dead_error_ : std::string();
                    lock.unlock();
                    callback(error);
                    return;
                }
                ready_listeners_.push_back(std::move(callback));
            }

          private:
            Process() = default;

            static void closeFd(int &fd)
            {
                if (fd >= 0)
                {
                    ::close(fd);
                    fd = -1;
                }
            }

            void start()
            {
                auto self = shared_from_this();
                std::thread([self] { self->readStdout(); }).detach();
                std::thread([self] { self->drainStderr(); }).detach();
            }

            void send(const std::shared_ptr<Request> &request)
            {
                // The timeout covers this request's turn at the worker, not model loading.
                std::weak_ptr<Process> weak = shared_from_this();
                drogon::app().getLoop()->runAfter(OcrWorker::kRequestTimeoutSeconds, [weak, request] {
                    if (auto self = weak.lock())
                        self->erasePending(request->id);
                    request->settle(std::nullopt, "PaddleOCR worker timed out");
                });

                Json::Value message;
                message["id"] = request->id;
                message["image_path"] = request->image_path;
                Json::StreamWriterBuilder builder;
                builder["indentation"] = "";
                const auto line = Json::writeString(builder, message) + "\n";

                std::lock_guard write_lock(write_mutex_);
                std::size_t written = 0;
                while (written < line.size())
                {
                    const auto n = ::write(stdin_fd_, line.data() + written, line.size() - written);
                    if (n < 0 && errno == EINTR)
                        continue;
                    if (n <= 0)
                    {
                        // The child is gone; the stdout EOF path will report why. Fail this
                        // request now in case that already happened.
                        erasePending(request->id);
                        request->settle(std::nullopt,
                                        std::string("PaddleOCR worker stdin write failed: ") +
                                            std::strerror(errno));
                        return;
                    }
                    written += static_cast<std::size_t>(n);
                }
            }

            void erasePending(const std::string &id)
            {
                std::lock_guard lock(state_mutex_);
                pending_.erase(id);
            }

            void readStdout()
            {
                std::string buffer;
                char chunk[4096];
                while (true)
                {
                    const auto n = ::read(stdout_fd_, chunk, sizeof(chunk));
                    if (n < 0 && errno == EINTR)
                        continue;
                    if (n <= 0)
                        break;
                    buffer.append(chunk, static_cast<std::size_t>(n));
                    std::size_t newline;
                    while ((newline = buffer.find('\n')) != std::string::npos)
                    {
                        handleLine(trimLine(buffer.substr(0, newline)));
                        buffer.erase(0, newline + 1);
                    }
                }

                // EOF: make sure the child is gone, then collect its exit status.
                ::kill(pid_, SIGKILL);
                int status = 0;
                while (::waitpid(pid_, &status, 0) < 0 && errno == EINTR)
                {
                }
                std::string code;
                if (WIFEXITED(status))
                    code = "code " + std::to_string(WEXITSTATUS(status));
                else if (WIFSIGNALED(status))
                    code = "signal " + std::to_string(WTERMSIG(status));
                else
                    code = "code unknown";
                logStderrTail();
                failAll("PaddleOCR worker exited unexpectedly (" + code + ")");
            }

            void handleLine(const std::string &line)
            {
                Json::Value message;
                Json::CharReaderBuilder builder;
                std::string parse_error;
                std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
                // Non-JSON lines (stray native log output) are ignored.
                if (line.empty() ||
                    !reader->parse(line.data(), line.data() + line.size(), &message, &parse_error))
                    return;

                std::unique_lock lock(state_mutex_);
                if (!ready_)
                {
                    if (message.isObject() && message["ready"].isBool() && message["ready"].asBool())
                    {
                        ready_ = true;
                        auto waiting = std::move(waiting_);
                        waiting_.clear();
                        for (const auto &request : waiting)
                            pending_[request->id] = request;
                        auto listeners = std::move(ready_listeners_);
                        ready_listeners_.clear();
                        lock.unlock();
                        LOG_INFO << "PaddleOCR worker ready (pid " << pid_ << ")";
                        for (const auto &request : waiting)
                            send(request);
                        for (const auto &listener : listeners)
                            listener("");
                    }
                    else
                    {
                        lock.unlock();
                        failAll("PaddleOCR worker sent an unexpected startup message");
                        ::kill(pid_, SIGKILL);
                    }
                    return;
                }

                if (!message.isObject() || !message["id"].isString())
                    return;
                const auto found = pending_.find(message["id"].asString());
                if (found == pending_.end())
                    return; // timed out already
                auto request = found->second;
                pending_.erase(found);
                lock.unlock();

                if (message.isMember("error"))
                    request->settle(std::nullopt, "PaddleOCR worker error: " + message["error"].asString());
                else
                    request->settle(parseBoxes(message["boxes"]), "");
            }

            void drainStderr()
            {
                std::string buffer;
                char chunk[4096];
                while (true)
                {
                    const auto n = ::read(stderr_fd_, chunk, sizeof(chunk));
                    if (n < 0 && errno == EINTR)
                        continue;
                    if (n <= 0)
                        break;
                    buffer.append(chunk, static_cast<std::size_t>(n));
                    std::size_t newline;
                    while ((newline = buffer.find('\n')) != std::string::npos)
                    {
                        rememberStderr(trimLine(buffer.substr(0, newline)));
                        buffer.erase(0, newline + 1);
                    }
                }
            }

            // Keep only the last few lines; they are logged if the worker dies (e.g. a
            // Python traceback), and otherwise only at DEBUG level.
            void rememberStderr(std::string line)
            {
                if (line.empty())
                    return;
                LOG_DEBUG << "[paddleocr] " << line;
                std::lock_guard lock(stderr_mutex_);
                stderr_tail_.push_back(std::move(line));
                if (stderr_tail_.size() > 20)
                    stderr_tail_.pop_front();
            }

            void logStderrTail()
            {
                std::lock_guard lock(stderr_mutex_);
                for (const auto &line : stderr_tail_)
                    LOG_WARN << "[paddleocr] " << line;
            }

            void failAll(const std::string &error)
            {
                std::unique_lock lock(state_mutex_);
                if (!dead_)
                {
                    dead_ = true;
                    dead_error_ = error;
                }
                std::vector<std::shared_ptr<Request>> failed(waiting_.begin(), waiting_.end());
                for (auto &[id, request] : pending_)
                    failed.push_back(request);
                waiting_.clear();
                pending_.clear();
                auto listeners = std::move(ready_listeners_);
                ready_listeners_.clear();
                lock.unlock();

                {
                    // The next extract()/warmUp() spawns a new worker.
                    std::lock_guard singleton_lock(singletonMutex());
                    if (currentProcess().get() == this)
                        currentProcess().reset();
                }
                LOG_WARN << error;
                for (const auto &request : failed)
                    request->settle(std::nullopt, error);
                for (const auto &listener : listeners)
                    listener(error);
            }

            pid_t pid_ = -1;
            int stdin_fd_ = -1;
            int stdout_fd_ = -1;
            int stderr_fd_ = -1;

            std::mutex write_mutex_;
            std::mutex state_mutex_;
            bool ready_ = false;
            bool dead_ = false;
            std::string dead_error_;
            std::vector<std::shared_ptr<Request>> waiting_;
            std::unordered_map<std::string, std::shared_ptr<Request>> pending_;
            std::vector<OcrWorker::ReadyCallback> ready_listeners_;

            std::mutex stderr_mutex_;
            std::deque<std::string> stderr_tail_;
        };

        std::filesystem::path pythonExecutable(const std::filesystem::path &dir)
        {
            const char *configured = std::getenv("PADDLE_OCR_PYTHON");
            if (configured && *configured)
                return configured;
            return dir / ".venv_paddleocr" / "bin" / "python";
        }

        std::shared_ptr<Process> Process::spawn(const std::filesystem::path &dir)
        {
            // Writing to the pipe of a dead child must return EPIPE, not kill the server.
            static std::once_flag ignore_sigpipe;
            std::call_once(ignore_sigpipe, [] { ::signal(SIGPIPE, SIG_IGN); });

            const auto absolute_dir = std::filesystem::absolute(dir);
            auto python = pythonExecutable(absolute_dir);
            // The child chdirs before exec, so a relative path like "venv/bin/python" must be
            // made absolute here; a bare name like "python3" is looked up on PATH.
            const bool search_path = python.native().find('/') == std::string::npos;
            if (!search_path)
                python = std::filesystem::absolute(python);

            int in[2], out[2], err[2];
            makePipe(in);
            makePipe(out);
            makePipe(err);

            posix_spawn_file_actions_t actions;
            posix_spawn_file_actions_init(&actions);
            posix_spawn_file_actions_adddup2(&actions, in[0], STDIN_FILENO);
            posix_spawn_file_actions_adddup2(&actions, out[1], STDOUT_FILENO);
            posix_spawn_file_actions_adddup2(&actions, err[1], STDERR_FILENO);
            posix_spawn_file_actions_addchdir_np(&actions, absolute_dir.c_str());

            const std::string python_str = python.string();
            std::string script = "ocr_server.py";
            char *argv[] = {const_cast<char *>(python_str.c_str()), script.data(), nullptr};

            pid_t pid = -1;
            const int rc = search_path
                               ? ::posix_spawnp(&pid, python_str.c_str(), &actions, nullptr, argv, environ)
                               : ::posix_spawn(&pid, python_str.c_str(), &actions, nullptr, argv, environ);
            posix_spawn_file_actions_destroy(&actions);
            ::close(in[0]);
            ::close(out[1]);
            ::close(err[1]);
            if (rc != 0)
            {
                ::close(in[1]);
                ::close(out[0]);
                ::close(err[0]);
                throw std::runtime_error("could not start " + python_str + " ocr_server.py in " +
                                         absolute_dir.string() + ": " + std::strerror(rc));
            }

            std::shared_ptr<Process> process(new Process());
            process->pid_ = pid;
            process->stdin_fd_ = in[1];
            process->stdout_fd_ = out[0];
            process->stderr_fd_ = err[0];
            process->start();
            LOG_INFO << "Started PaddleOCR worker (pid " << pid << "), loading models";
            return process;
        }

        std::shared_ptr<Process> processOrSpawn()
        {
            std::lock_guard lock(singletonMutex());
            auto &current = currentProcess();
            if (!current)
                current = Process::spawn(paddleOcrDir());
            return current;
        }

    } // namespace

    void OcrWorker::configure(const std::filesystem::path &paddle_ocr_dir)
    {
        std::lock_guard lock(singletonMutex());
        paddleOcrDir() = paddle_ocr_dir;
    }

    void OcrWorker::warmUp(ReadyCallback on_done)
    {
        if (!on_done)
            on_done = [](const std::string &) {};
        std::shared_ptr<Process> process;
        try
        {
            process = processOrSpawn();
        }
        catch (const std::exception &error)
        {
            on_done(std::string("Failed to start PaddleOCR worker: ") + error.what());
            return;
        }
        process->onReady(std::move(on_done));
    }

    void OcrWorker::extract(const std::string &image_path, ExtractCallback callback)
    {
        auto request = std::make_shared<Request>();
        request->id = std::to_string(++next_request_id);
        request->image_path = image_path;
        request->callback = std::move(callback);

        std::shared_ptr<Process> process;
        try
        {
            process = processOrSpawn();
        }
        catch (const std::exception &error)
        {
            request->settle(std::nullopt, std::string("Failed to start PaddleOCR worker: ") + error.what());
            return;
        }
        process->submit(request);
    }

} // namespace moneymate
