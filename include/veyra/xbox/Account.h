// SPDX-License-Identifier: GPL-3.0-only
// Signing in to Xbox for home streaming, the way Greenlight does it (unknownskl/greenlight, MIT, via
// xal-node's MSAL flow): a Microsoft device-code sign-in with the xbox.com web client id, then Xbox Live
// user and XSTS tokens, then a streaming token for the "xhome" offering. The user signs in on Microsoft's
// own page (microsoft.com/link); this program never sees the password. Only the refresh token is kept,
// DPAPI-protected, under %LOCALAPPDATA%\Veyra\xbox.
//
// Unofficial: the client id is Microsoft's, borrowed as every open-source client does; Microsoft can
// change or block this at any time.
#pragma once
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "veyra/xbox/Https.h"

namespace veyra::xbox {

inline constexpr const char* kMsalClientId = "1f907974-e22b-4810-a9de-d9647380c97e";

struct DeviceCode {
    std::string userCode;          // shown to the user
    std::string deviceCode;        // secret, polled with
    std::string verificationUri;   // https://www.microsoft.com/link
    int expiresInSeconds = 900;
    int intervalSeconds = 5;
};

enum class SignInPoll { Pending, SlowDown, Done, Expired, Declined, Failed };

struct StreamingAccess {
    std::string host;              // region host of the xhome offering, without scheme
    std::string gsToken;           // bearer token for the streaming API
    std::string regionName;
    int64_t expiresAt = 0;         // unix seconds
};

// The persisted part of a sign-in.
struct SavedTokens {
    std::string refreshToken;
    std::string accessToken;
    int64_t accessExpiresAt = 0;
    std::string userHash;          // uhs, for display / diagnostics only
};

std::filesystem::path dataDirectory();   // %LOCALAPPDATA%\Veyra\xbox (VEYRA_XBOX_DATA overrides, for tests)
std::optional<SavedTokens> loadTokens(const std::filesystem::path& file);
bool saveTokens(const std::filesystem::path& file, const SavedTokens& tokens);

// The XErr codes Xbox Live answers sign-in problems with, as a sentence for the user (empty if unknown).
std::wstring describeXboxError(const std::string& responseBody);

class Account {
public:
    Account(std::shared_ptr<HttpsTransport> transport, std::filesystem::path tokenFile);

    bool signedIn() const;
    void signOut();

    // Device-code sign-in: show userCode and verificationUri, then poll every intervalSeconds.
    DeviceCode beginSignIn();
    SignInPoll pollSignIn(const DeviceCode& code, std::string* detail = nullptr);

    // A streaming token for the home (console) offering. Refreshes everything that has expired.
    // Throws ServiceError / NetworkError / std::runtime_error.
    StreamingAccess streamingAccess();
    // Drops the cached streaming token and signs in to the offering again (mid-session 401/403).
    StreamingAccess refreshStreamingAccess();
    // Use the session transport to renew its lease. An account operation in
    // progress defers renewal to the next keepalive. A valid replacement can be reused.
    std::optional<StreamingAccess> tryRenewStreamingAccess(std::string_view previousToken, HttpsTransport& transport);
    // The token the session's /connect step wants (MSAL "console transfer" token).
    std::string transferToken();

    // Clock injection for tests (unix seconds).
    void setClock(std::function<int64_t()> clock) { clock_ = std::move(clock); }

private:
    std::string userAccessToken(HttpsTransport& transport);
    std::string xstsUserToken(HttpsTransport& transport);
    StreamingAccess fetchStreamingAccess(HttpsTransport& transport);
    void store();

    std::shared_ptr<HttpsTransport> http_;
    std::filesystem::path file_;
    mutable std::mutex mutex_;
    std::optional<SavedTokens> tokens_;
    std::atomic<bool> signedIn_{false};
    std::string userToken_;          // user.auth.xboxlive.com
    int64_t userTokenExpiresAt_ = 0;
    std::optional<StreamingAccess> streaming_;
    std::function<int64_t()> clock_;
};

} // namespace veyra::xbox
