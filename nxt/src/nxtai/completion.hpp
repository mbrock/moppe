#pragma once

#ifndef NXT_AMP_ONLY
#include <nxtai/chatgpt.hpp>
#include <nxtai/responses_transport.hpp>
#endif

#include <nlohmann/json.hpp>

#include <cstdio>
#include <filesystem>
#include <signal.h>
#ifdef __APPLE__
#include <crt_externs.h>
#endif
#include <fcntl.h>
#include <functional>
#include <memory>
#include <spawn.h>
#include <stop_token>
#include <thread>
#include <sys/wait.h>
#include <unistd.h>

namespace nxtai {

// A blocking, single-turn text request for applications with their own worker.
// The caller owns the login location and the choice of model.
struct completion {
    std::string instructions, input, model;
};

struct completion_result {
    std::string text, thread;
};

#ifndef NXT_AMP_ONLY
inline nxtrt::task<completion_result>
complete_chatgpt(completion turn, chatgpt::session& account)
{
    responses::openai_responses_request request;
    request.api_key = co_await account.access_token();
    request.model = std::move(turn.model);
    request.instructions = std::move(turn.instructions);
    request.input_items.push_back(responses::message_item({"user", turn.input}));
    responses::final_text_observer observer;
    responses_transport transport;
    auto result = co_await transport(std::move(request), observer);
    auto text = co_await responses::final_text(result);
    co_return completion_result{std::move(text), {}};
}

inline completion_result complete(completion turn, chatgpt::session& account)
{
    return chatgpt::run(complete_chatgpt(std::move(turn), account), std::chrono::seconds(90));
}

#endif

// Keep prompts and recordings out of argv. Anonymous files also avoid pipe
// deadlocks if the program writes before it finishes reading its input.
inline std::string run_filter(std::vector<std::string> args, std::string_view input,
    std::function<void(std::string_view)> on_line = {}, std::stop_token stop = {})
{
    using file = std::unique_ptr<FILE, decltype(&fclose)>;
    file in(tmpfile(), fclose), out(tmpfile(), fclose);
    if (!in || !out || fwrite(input.data(), 1, input.size(), in.get()) != input.size()
        || fseek(in.get(), 0, SEEK_SET))
        throw std::runtime_error("filter input");
#ifdef __APPLE__
    auto environ = *_NSGetEnviron();
    if (args.front() == "amp" && getenv("HOME")) {
        auto local = std::filesystem::path(getenv("HOME")) / ".local/bin/amp";
        if (access(local.c_str(), X_OK) == 0) args.front() = local.string();
    }
#endif
    std::vector<char*> argv;
    for (auto& arg : args)
        argv.push_back(arg.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions))
        throw std::runtime_error("filter setup");
    pid_t pid;
    auto failed = posix_spawn_file_actions_adddup2(&actions, fileno(in.get()), 0)
        || posix_spawn_file_actions_adddup2(&actions, fileno(out.get()), 1)
        || posix_spawn_file_actions_addopen(&actions, 2, "/dev/null", O_WRONLY, 0)
        || posix_spawnp(&pid, argv.front(), &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    if (failed)
        throw std::runtime_error("filter launch");
    int status;
    off_t offset = 0;
    std::string pending;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::hours(1);
    bool stopping = false;
    for (;;) {
        auto done = waitpid(pid, &status, on_line ? WNOHANG : 0);
        if (done < 0) {
            if (errno == EINTR) continue;
            throw std::runtime_error("filter wait");
        }
        if (on_line) {
            // pread leaves the child's shared write position untouched.
            char buf[16384];
            for (;;) {
                auto n = pread(fileno(out.get()), buf, sizeof buf, offset);
                if (n < 0 && errno == EINTR) continue;
                if (n <= 0) break;
                offset += n;
                pending.append(buf, n);
                for (auto end = pending.find('\n'); end != std::string::npos; end = pending.find('\n')) {
                    on_line(std::string_view(pending).substr(0, end));
                    pending.erase(0, end + 1);
                }
            }
            if (done && !pending.empty()) on_line(pending);
        }
        if (done) break;
        auto now = std::chrono::steady_clock::now();
        if (!stopping && (stop.stop_requested() || now >= deadline)) {
            kill(pid, SIGTERM);
            stopping = true;
            deadline = now + std::chrono::seconds(5);
        } else if (stopping && now >= deadline) kill(pid, SIGKILL);
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) || fseek(out.get(), 0, SEEK_END))
        throw std::runtime_error("filter failed (" + std::to_string(
            WIFEXITED(status) ? WEXITSTATUS(status) : -1) + ")");
    if (on_line) return {};
    auto size = ftell(out.get());
    if (size < 0 || size > 8 * 1024 * 1024)
        throw std::runtime_error("filter output size");
    rewind(out.get());
    std::string text(size, '\0');
    if (fread(text.data(), 1, size, out.get()) != text.size())
        throw std::runtime_error("filter output");
    return text;
}

struct amp_cli {
    std::string project, thread, space, runner;
    std::vector<std::filesystem::path> attachments;
    std::function<void(const nlohmann::json&)> progress;
    std::stop_token stop;
};

inline completion_result complete(completion turn, const amp_cli& amp)
{
    std::vector<std::string> args{"amp"};
    const bool start_runner = amp.thread.empty() && !amp.runner.empty();
    if (start_runner)
        args.insert(args.end(), {"--executor", "runner:" + amp.runner});
    else if (amp.thread.empty())
        args.insert(args.end(), {"--visibility", "private", "--project", amp.project});
    else
        args.insert(args.end(), {"threads", "continue", amp.thread});
    if (!amp.space.empty() && amp.thread.empty())
        args.insert(args.end(), {"--space", amp.space});
    for (const auto& path : amp.attachments)
        args.insert(args.end(), {"--attach", path.string()});
    if (!turn.model.empty() && amp.thread.empty())
        args.insert(args.end(), {"--model", turn.model});
    args.insert(args.end(), {"--no-archive-after-execute", start_runner ? "-x" : "-ox", "--stream-json"});
    completion_result result;
    run_filter(args, turn.instructions + "\n\n" + turn.input, [&](std::string_view line) {
        auto event = nlohmann::json::parse(line, nullptr, false);
        if (!event.is_object()) return;
        try {
            if (event.value("type", "") == "system" && event.value("subtype", "") == "init")
                result.thread = event.value("session_id", "");
            if (event.value("type", "") == "result" && !event.value("is_error", true)) {
                result.text = event.value("result", "");
                if (result.thread.empty()) result.thread = event.value("session_id", "");
            }
            if (amp.progress) amp.progress(event);
        } catch (const nlohmann::json::exception&) {
            // Ignore malformed events, but keep draining and reap the CLI.
        }
    }, amp.stop);
    if (result.text.empty()) throw std::runtime_error("missing Amp result");
    return result;
}

}
