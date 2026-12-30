#pragma once

// POSIX, single-profile Sign in with ChatGPT for open-source clients.
// https://developers.openai.com/siwc/token-sharing-open-source/sign-in
#include <nxt/unique-fd.hpp>
#include <nxtai/responses_transport.hpp>
#include <nxtrt/arch.hpp>
#include <jwt-cpp/traits/nlohmann-json/defaults.h>

#include <filesystem>
#include <fcntl.h>
#include <fstream>
#include <sstream>
#include <sys/file.h>
#include <sys/stat.h>

namespace nxtai::chatgpt {
using json = nlohmann::json;
using namespace std::chrono_literals;

inline void require(bool ok, const char * message)
{
    if (!ok)
        throw std::runtime_error(message);
}

inline std::string encode(std::string_view value)
{
    constexpr auto hex = "0123456789ABCDEF";
    std::string result;
    for (unsigned char c : value) {
        if (std::string_view(
                "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~")
                .contains(c))
            result += c;
        else {
            result += '%';
            result += hex[c >> 4];
            result += hex[c & 15];
        }
    }
    return result;
}

// Run on a dedicated thread, never the frame loop. No app runtime, signal
// handlers, subprocesses or terminal UI are needed for a single root task.
template<class T>
T run(nxtrt::task<T> work, std::chrono::seconds timeout = 12s)
{
    nxtrt::arch::wand wand;
    nxtrt::deck deck{&wand};
    auto root = nxtrt::root_task{
        deck,
        [&] { return nxtrt::with_timeout(timeout, std::move(work)); }};
    root.start();
    wand.run_until_done(deck, root.inner());
    return std::move(root.inner()).result();
}

inline nxtrt::task<json> auth_request(std::string form = {})
{
    const std::string host = "auth.openai.com";
    auto request = nxt::http::request{
        .method = form.empty() ? "GET" : "POST",
        .target = form.empty() ? "/.well-known/jwks.json"
                               : "/api/accounts/oauth/token",
        .host = host,
        .headers =
            {{"Connection", "close"},
             {"Content-Type", "application/x-www-form-urlencoded"}},
        .body = std::move(form)};
    std::array<std::byte, 16384> tx{}, rx{};
    std::array<std::byte, 65536> buf{};
    auto socket = nxtrt::net::socket{
        co_await nxtrt::net::connect_tcp(host, "443"), tx, rx};
    auto tls = nxtrt::tls::tls13_client_session{socket, buf};
    co_await tls.handshake(host, {});
    auto wire = nxt::http::serialize(request);
    co_await tls.write_all(wire);
    auto head = co_await nxtrt::http::read_response_head(tls);
    require(head.status == 200, "ChatGPT authorization failed");
    auto body = nxtrt::http::response_body_decoding_reader{tls, head};
    std::string data;
    while (auto chunk = co_await body.take_some(8192)) {
        require(
            data.size() + chunk->size() <= 262144,
            "oversized account response");
        data.append(
            reinterpret_cast<const char *>(chunk->data()), chunk->size());
    }
    co_return json::parse(data);
}

inline bool authorized(const std::string & scopes)
{
    std::istringstream words(scopes);
    bool invoke = false, plan = false;
    for (std::string word; words >> word;) {
        invoke |= word == "resource.invoke";
        plan |= word == "chatgpt.tokens.use.direct";
    }
    return invoke && plan;
}

inline std::string identity(
    const json & keys,
    const std::string & token,
    const std::string & client,
    const std::string & nonce)
{
    auto id = jwt::decode(token);
    for (const auto & key : keys.at("keys")) {
        if (key.at("kid") != id.get_key_id() || key.at("kty") != "RSA"
            || key.value("use", "sig") != "sig"
            || key.value("alg", "RS256") != "RS256")
            continue;
        auto pem = jwt::helper::create_public_key_from_rsa_components(
            key.at("n").get<std::string>(), key.at("e").get<std::string>());
        jwt::verify()
            .allow_algorithm(jwt::algorithm::rs256{pem})
            .with_issuer("https://auth.openai.com")
            .with_audience(client)
            .verify(id);
        require(
            id.has_expires_at() && !id.get_subject().empty(),
            "missing ID claims");
        if (!nonce.empty())
            require(
                id.get_payload_claim("nonce").as_string() == nonce,
                "wrong nonce");
        return id.get_subject();
    }
    throw std::runtime_error("unknown OpenAI signing key");
}

// Keep the lock on a separate inode across atomic replacements, including
// the refresh request itself. Never let two processes rotate the same
// token.
class session
{
    std::filesystem::path dir;
    nxt::unique_fd lock;
    json record = json::object();

    void save()
    {
        auto temp = dir / "session.new";
        ::unlink(temp.c_str());
        nxt::unique_fd fd{::open(
            temp.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600)};
        auto bytes = record.dump();
        require(
            fd.get() >= 0
                && ::write(fd.get(), bytes.data(), bytes.size())
                       == ssize_t(bytes.size())
                && ::fsync(fd.get()) == 0
                && ::rename(temp.c_str(), (dir / "session.json").c_str())
                       == 0,
            "cannot save ChatGPT session");
    }

public:
    explicit session(std::filesystem::path directory)
        : dir(std::move(directory))
    {
        std::filesystem::create_directories(dir.parent_path());
        ::mkdir(dir.c_str(), 0700);
        struct stat st{};
        require(
            !::lstat(dir.c_str(), &st) && S_ISDIR(st.st_mode)
                && st.st_uid == ::geteuid() && !(st.st_mode & 077),
            "unsafe ChatGPT directory");
        lock.reset(
            ::open(
                (dir / "lock").c_str(),
                O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW,
                0600));
        require(
            lock.get() >= 0 && !::flock(lock.get(), LOCK_EX | LOCK_NB),
            "ChatGPT session busy");
        auto path = dir / "session.json";
        if (::lstat(path.c_str(), &st) == 0) {
            require(
                S_ISREG(st.st_mode) && st.st_uid == ::geteuid()
                    && !(st.st_mode & 077),
                "unsafe ChatGPT credentials");
            std::ifstream(path) >> record;
        } else
            require(errno == ENOENT, "cannot read ChatGPT session");
    }

    std::string host_id()
    {
        if (!record.contains("host")) {
            auto bytes = nxt::crypto::random(16);
            bytes[6] = (bytes[6] & std::byte{15}) | std::byte{64};
            bytes[8] = (bytes[8] & std::byte{63}) | std::byte{128};
            std::string id = "urn:uuid:";
            for (unsigned i = 0; i < bytes.size(); ++i) {
                if (i == 4 || i == 6 || i == 8 || i == 10)
                    id += '-';
                auto b = std::to_integer<unsigned>(bytes[i]);
                id += "0123456789abcdef"[b >> 4];
                id += "0123456789abcdef"[b & 15];
            }
            record["host"] = id;
            save();
        }
        return record.at("host");
    }

    std::string client_id() const
    {
        return record.value("client_id", "");
    }

    void registration(const std::string & id)
    {
        require(
            !id.empty() && id != "dynamic_agent_client"
                && (client_id().empty() || id == client_id()),
            "wrong client ID");
        record["client_id"] = id;
        save();
    }

    nxtrt::task<std::string>
    access_token(std::string grant = {}, std::string nonce = {})
    {
        require(!client_id().empty(), "sign in first");
        const bool refresh = grant.empty();
        if (refresh) {
            require(
                authorized(record.at("scope")),
                "ChatGPT plan not authorized");
            if (record.at("expires").get<int64_t>()
                > std::time(nullptr) + 90)
                co_return record.at("access_token").get<std::string>();
            grant = "grant_type=refresh_token&refresh_token="
                    + encode(record.at("refresh_token").get<std::string>());
        } else
            require(!nonce.empty(), "missing nonce");
        // A rotation consumes the old refresh token. If JWKS retrieval
        // fails, resume validation rather than replaying the spent grant.
        json data;
        if (refresh && record.contains("pending")) {
            data = record.at("pending");
        } else {
            data = co_await auth_request(
                grant + "&client_id=" + encode(client_id())
                + "&resource=https%3A%2F%2Fapi.openai.com%2Fv1");
            data["received"] = std::time(nullptr);
            if (refresh && data.contains("id_token")) {
                record["pending"] = data;
                save();
            }
        }
        auto scope = data.value(
            "scope", refresh ? record.value("scope", "") : std::string{});
        require(
            authorized(scope)
                && nxtrt::http::iequals(
                    data.at("token_type").get<std::string>(), "Bearer"),
            "ChatGPT plan not authorized");
        if (!refresh || data.contains("id_token")) {
            auto keys = co_await auth_request();
            auto sub =
                identity(keys, data.at("id_token"), client_id(), nonce);
            require(
                record.value("sub", sub) == sub,
                "different ChatGPT account");
            record["sub"] = sub;
            record["id_token"] = data.at("id_token");
        }
        auto access = data.at("access_token").get<std::string>();
        auto next = data.at("refresh_token").get<std::string>();
        auto ttl = data.at("expires_in").get<int64_t>();
        require(
            !access.empty() && !next.empty() && ttl > 0 && ttl < 31536000,
            "invalid ChatGPT tokens");
        record["scope"] = scope;
        record["access_token"] = access;
        record["refresh_token"] = next;
        record["expires"] = data.at("received").get<int64_t>() + ttl;
        record.erase("pending");
        save();
        require(
            record.at("expires").get<int64_t>() > std::time(nullptr),
            "expired ChatGPT access token");
        co_return access;
    }
};

inline std::string base64url(std::span<const std::byte> bytes)
{
    using alphabet = jwt::alphabet::base64url;
    return jwt::base::trim<alphabet>(
        jwt::base::encode<alphabet>(std::string(
            reinterpret_cast<const char *>(bytes.data()), bytes.size())));
}

inline std::string decode(std::string_view input)
{
    std::string result;
    while (!input.empty()) {
        if (input.front() == '%') {
            require(input.size() >= 3, "short escape");
            unsigned value;
            auto [end, error] = std::from_chars(
                input.data() + 1, input.data() + 3, value, 16);
            require(
                error == std::errc{} && end == input.data() + 3,
                "invalid escape");
            result += static_cast<char>(value);
            input.remove_prefix(3);
        } else {
            result += input.front() == '+' ? ' ' : input.front();
            input.remove_prefix(1);
        }
    }
    return result;
}

template<class OpenBrowser>
nxtrt::task<void>
sign_in(session & account, std::string app_name, OpenBrowser open)
{
    auto listener = nxtrt::net::listen_tcp_loopback();
    auto port = ntohs(nxtrt::net::socket_address(listener.get()).sin_port);
    auto redirect =
        "http://127.0.0.1:" + std::to_string(port) + "/auth/callback";
    auto state = base64url(nxt::crypto::random(32));
    auto nonce = base64url(nxt::crypto::random(32));
    auto verifier = base64url(nxt::crypto::random(32));
    auto challenge =
        base64url(nxt::crypto::sha256(std::as_bytes(std::span{verifier})));
    auto client = account.client_id();
    open("https://auth.openai.com/api/accounts/authorize?client_id="
        + (client.empty() ? "dynamic_agent_client&agent_name_hint=" + encode(app_name) : encode(client))
        + "&ext_agent_host_id=" + encode(account.host_id())
        + "&response_type=code&redirect_uri=" + encode(redirect)
        + "&scope=openid%20profile%20email%20offline_access%20resource.invoke%20chatgpt.tokens.use.direct"
          "&resource=https%3A%2F%2Fapi.openai.com%2Fv1&state=" + state + "&nonce=" + nonce
        + "&code_challenge_method=S256&code_challenge=" + challenge);
    std::array<std::byte, 4096> tx{}, rx{};
    for (;;) {
        auto connection = nxtrt::net::socket{
            co_await nxtrt::net::accept(listener.get()), tx, rx};
        std::string request;
        while (!request.contains("\r\n\r\n") && request.size() < 16384) {
            auto chunk = co_await connection.input().take_some(4096);
            if (!chunk)
                break;
            request.append(
                reinterpret_cast<const char *>(chunk->data()),
                chunk->size());
        }
        constexpr std::string_view path = "GET /auth/callback?";
        if (!request.starts_with(path) || !request.contains("\r\n\r\n"))
            continue;
        auto query = std::string_view(request).substr(path.size());
        query = query.substr(0, query.find(' '));
        std::map<std::string, std::string> fields;
        while (!query.empty()) {
            auto pair = query.substr(0, query.find('&'));
            auto at = pair.find('=');
            require(
                at != pair.npos
                    && fields
                           .emplace(
                               decode(pair.substr(0, at)),
                               decode(pair.substr(at + 1)))
                           .second,
                "invalid callback");
            query.remove_prefix(std::min(pair.size() + 1, query.size()));
        }
        if (fields["state"] != state)
            continue;
        co_await nxtrt::write_all(
            connection.output(),
            "HTTP/1.1 200 OK\r\nConnection: close\r\nCache-Control: no-store\r\n"
            "Content-Type: text/plain\r\n\r\nReturn to the app to check sign-in.");
        require(
            !fields.contains("error") && !fields["code"].empty(),
            "authorization denied");
        account.registration(
            fields.contains("client_id") ? fields.at("client_id") : client);
        co_await account.access_token(
            "grant_type=authorization_code&code="
                + encode(fields.at("code")) + "&code_verifier=" + verifier
                + "&redirect_uri=" + encode(redirect),
            nonce);
        co_return;
    }
}
} // namespace nxtai::chatgpt
