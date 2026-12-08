#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

struct GoogleCalEventRaw {
    std::wstring summary;
    std::wstring location;
    std::wstring joinUrl;
    int64_t startEpochSec = 0; // Local-equivalent seconds since 1601 (matches CalendarEvent)
    int64_t endEpochSec = 0;
    bool allDay = false;
};

class GoogleCalendarClient {
public:
    GoogleCalendarClient();

    // True if %LOCALAPPDATA%\Viz-Notch\google_oauth.json exists and contains client_id + client_secret.
    bool hasClientConfig() const;

    // True if an encrypted refresh token is saved on disk.
    bool isSignedIn() const;

    // Runs interactive browser OAuth 2.0 (Loopback + PKCE). Call from a background thread.
    // Returns true on success; populates outError on failure.
    bool signInInteractive(std::wstring& outError, std::atomic<bool>& cancelFlag);

    // Deletes saved encrypted refresh token and clears cached access token.
    void signOut();

    // Fetches upcoming events for the next 7 days (recurring events already expanded by Google).
    // Automatically refreshes the access token if needed. Call from a background thread.
    bool fetchUpcomingEvents(std::vector<GoogleCalEventRaw>& outEvents, std::wstring& outError);

    std::wstring getOAuthConfigPath() const { return m_oauthJsonPath; }

private:
    struct OAuthConfig {
        std::string clientId;
        std::string clientSecret;
    };

    bool loadOAuthConfig(OAuthConfig& outCfg) const;
    bool loadRefreshToken(std::string& outToken) const;
    bool saveRefreshToken(const std::string& token) const;
    bool ensureAccessToken(const OAuthConfig& cfg, std::wstring& outError);

    std::wstring m_oauthJsonPath;
    std::wstring m_tokenBinPath;

    std::string m_accessToken;
    uint64_t m_accessTokenExpiryMs = 0;
};