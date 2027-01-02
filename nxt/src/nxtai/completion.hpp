#pragma once

#include <nxtai/chatgpt.hpp>
#include <nxtai/responses_transport.hpp>

#include <nlohmann/json.hpp>

#include <cstdio>
#include <fcntl.h>
#include <memory>
#include <spawn.h>
#include <sstream>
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

// Keep prompts and recordings out of argv. Anonymous files also avoid pipe
// deadlocks if the program writes before it finishes reading its input.
inline std::string run_filter(std::vector<std::string> args, std::string_view input)
{
    using file = std::unique_ptr<FILE, decltype(&fclose)>;
    file in(tmpfile(), fclose), out(tmpfile(), fclose);
    if (!in || !out || fwrite(input.data(), 1, input.size(), in.get()) != input.size()
        || fseek(in.get(), 0, SEEK_SET))
        throw std::runtime_error("filter input");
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
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR)
            throw std::runtime_error("filter wait");
    if (!WIFEXITED(status) || WEXITSTATUS(status) || fseek(out.get(), 0, SEEK_END))
        throw std::runtime_error("filter failed");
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
    std::filesystem::path settings;
    std::filesystem::path attachment{};
};

inline completion_result complete(completion turn, const amp_cli& amp)
{
    std::vector<std::string> args{"timeout", "120", "amp",
        "--visibility", "private", "--no-archive-after-execute",
        "--stream-json"};
    if (amp.attachment.empty())
        args.insert(args.end(), {"--settings-file", amp.settings.string()});
    else
        args.insert(args.end(), {"--attach", amp.attachment.string()});
    if (!turn.model.empty())
        args.insert(args.end(), {"--model", turn.model});
    args.push_back(amp.attachment.empty() ? "-x" : "-ox");
    std::istringstream stream(run_filter(args, turn.instructions + "\n\n" + turn.input));
    for (std::string line; std::getline(stream, line);) {
        auto event = nlohmann::json::parse(line);
        if (event.at("type") == "result" && !event.at("is_error").get<bool>())
            return {event.at("result").get<std::string>(), event.value("session_id", "")};
    }
    throw std::runtime_error("missing Amp result");
}

}
