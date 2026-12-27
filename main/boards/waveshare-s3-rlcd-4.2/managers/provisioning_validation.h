#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

// Pure provisioning input validation. This header deliberately has no
// ESP-IDF dependencies so it can be tested on a host compiler.
namespace provisioning {

constexpr std::size_t kWeatherKeyMax = 256;
constexpr std::size_t kWeatherHostMax = 253;
constexpr std::size_t kMemosUrlMax = 512;
constexpr std::size_t kMemosTokenMax = 1024;

struct ServiceUpdate {
    std::string weather_api_key;
    std::string weather_api_host;
    std::string memos_base_url;
    std::string memos_access_token;
};

struct StoredServiceConfig {
    std::string weather_api_key;
    std::string weather_api_host;
    std::string memos_base_url;
    std::string memos_access_token;
};

struct ValidatedServiceUpdate {
    bool update_weather = false;
    std::string weather_api_key;
    std::string weather_api_host;
    bool update_memos = false;
    std::string memos_base_url;
    std::string memos_access_token;
};

struct ValidationOutcome {
    bool ok = true;
    const char* error_code = "";
    ValidatedServiceUpdate config;
};

inline std::string TrimAscii(const std::string& value) {
    std::size_t begin = 0;
    std::size_t end = value.size();
    while (begin < end &&
           (value[begin] == ' ' || value[begin] == '\t' ||
            value[begin] == '\r' || value[begin] == '\n')) {
        ++begin;
    }
    while (end > begin &&
           (value[end - 1] == ' ' || value[end - 1] == '\t' ||
            value[end - 1] == '\r' || value[end - 1] == '\n')) {
        --end;
    }
    return value.substr(begin, end - begin);
}

inline char AsciiLower(char ch) {
    if (ch >= 'A' && ch <= 'Z') return static_cast<char>(ch - 'A' + 'a');
    return ch;
}

inline std::string AsciiLowerCopy(const std::string& value) {
    std::string result(value);
    for (char& ch : result) ch = AsciiLower(ch);
    return result;
}

inline bool IsVisibleAscii(const std::string& value, std::size_t max_length) {
    if (value.empty() || value.size() > max_length) return false;
    for (unsigned char ch : value) {
        if (ch < 0x21 || ch > 0x7E) return false;
    }
    return true;
}

inline bool IsPlaceholder(const std::string& value) {
    const std::string lowered = AsciiLowerCopy(value);
    return lowered == "your_qweather_api_key_here" ||
           lowered == "your_host.re.qweatherapi.com" ||
           lowered == "your_memos_pat_here";
}

inline bool IsValidSecret(const std::string& value, std::size_t max_length) {
    return IsVisibleAscii(value, max_length) && !IsPlaceholder(value);
}

inline bool IsValidWeatherKey(const std::string& value) {
    return IsValidSecret(value, kWeatherKeyMax);
}

inline bool IsValidMemosToken(const std::string& value) {
    return IsValidSecret(value, kMemosTokenMax);
}

// Returns the canonical lowercase hostname, or an empty string if invalid.
// Only DNS-style ASCII names and IPv4 literals are accepted; schemes, paths
// and ports are rejected because the weather manager prepends https://.
inline std::string NormalizeWeatherHost(const std::string& value) {
    if (value.empty() || value.size() > kWeatherHostMax) return {};
    std::string host = AsciiLowerCopy(value);
    if (host.back() == '.') {
        host.pop_back();
    }
    if (host.empty() || host.size() > kWeatherHostMax) return {};
    if (IsPlaceholder(host)) return {};

    std::size_t label_start = 0;
    while (label_start <= host.size()) {
        const std::size_t dot = host.find('.', label_start);
        const std::size_t label_end =
            dot == std::string::npos ? host.size() : dot;
        const std::size_t length = label_end - label_start;
        if (length == 0 || length > 63) return {};
        if (host[label_start] == '-' || host[label_end - 1] == '-') return {};
        for (std::size_t i = label_start; i < label_end; ++i) {
            const char ch = host[i];
            const bool alpha = (ch >= 'a' && ch <= 'z');
            const bool digit = (ch >= '0' && ch <= '9');
            if (!alpha && !digit && ch != '-') return {};
        }
        if (dot == std::string::npos) break;
        label_start = dot + 1;
    }
    return host;
}

// Validates and canonicalizes an HTTPS base URL. Query strings, fragments,
// user information, whitespace/control characters and backslashes are
// rejected. A path is allowed because Memos can be mounted below a prefix.
inline bool NormalizeMemosBaseUrl(const std::string& value,
                                  std::string* normalized) {
    if (!normalized) return false;
    const std::string trimmed = TrimAscii(value);
    if (trimmed.empty() || trimmed.size() > kMemosUrlMax) return false;
    for (unsigned char ch : trimmed) {
        if (ch < 0x21 || ch > 0x7E || ch == '\\' || ch == '?' || ch == '#') {
            return false;
        }
    }
    if (trimmed.size() < 9) return false;
    const std::string prefix = AsciiLowerCopy(trimmed.substr(0, 8));
    if (prefix != "https://") return false;

    const std::string rest = trimmed.substr(8);
    const std::size_t slash = rest.find('/');
    const std::string authority =
        slash == std::string::npos ? rest : rest.substr(0, slash);
    std::string path = slash == std::string::npos ? "" : rest.substr(slash);
    if (authority.empty() || authority.size() > kWeatherHostMax + 6) {
        return false;
    }
    if (authority.find('@') != std::string::npos ||
        authority.find('[') != std::string::npos ||
        authority.find(']') != std::string::npos) {
        return false;
    }

    std::string host = authority;
    std::string port;
    const std::size_t colon = authority.rfind(':');
    if (colon != std::string::npos) {
        if (authority.find(':') != colon) return false;
        host = authority.substr(0, colon);
        port = authority.substr(colon + 1);
        if (port.empty() || port.size() > 5) return false;
        uint32_t port_value = 0;
        for (char ch : port) {
            if (ch < '0' || ch > '9') return false;
            port_value = port_value * 10u + static_cast<uint32_t>(ch - '0');
        }
        if (port_value == 0 || port_value > 65535u) return false;
        port = ":" + std::to_string(port_value);
    }

    const std::string canonical_host = NormalizeWeatherHost(host);
    if (canonical_host.empty()) return false;

    // Strip trailing slashes from the mount path so the API path is appended
    // without producing a double slash. The bare root becomes empty.
    while (!path.empty() && path.back() == '/') path.pop_back();
    if (!path.empty() && path.front() != '/') return false;

    *normalized = "https://" + canonical_host + port + path;
    return true;
}

// Validates an update against the currently stored NVS values. Unchanged
// fields are carried forward. Only groups with at least one non-blank input
// are validated, so a WiFi-only submission never requires service settings.
inline ValidationOutcome ValidateServiceUpdate(
    const ServiceUpdate& raw, const StoredServiceConfig& stored) {
    ValidationOutcome outcome;

    const std::string weather_key = TrimAscii(raw.weather_api_key);
    const std::string weather_host = TrimAscii(raw.weather_api_host);
    const std::string memos_url = TrimAscii(raw.memos_base_url);
    const std::string memos_token = TrimAscii(raw.memos_access_token);

    if (!weather_key.empty() || !weather_host.empty()) {
        const std::string old_host =
            NormalizeWeatherHost(TrimAscii(stored.weather_api_host));
        const bool host_supplied = !weather_host.empty();
        std::string requested_host;
        if (host_supplied) {
            requested_host = NormalizeWeatherHost(weather_host);
            if (requested_host.empty()) {
                outcome.ok = false;
                outcome.error_code = "weather_api_host_invalid";
                return outcome;
            }
        }
        const std::string new_host =
            host_supplied ? requested_host : old_host;
        const std::string new_key =
            weather_key.empty() ? TrimAscii(stored.weather_api_key) : weather_key;

        if (host_supplied && new_host != old_host && weather_key.empty()) {
            outcome.ok = false;
            outcome.error_code = "weather_new_key_required";
            return outcome;
        }
        if (new_key.empty() || new_host.empty()) {
            outcome.ok = false;
            outcome.error_code = "weather_incomplete";
            return outcome;
        }
        if (!IsValidWeatherKey(new_key)) {
            outcome.ok = false;
            outcome.error_code = "weather_api_key_invalid";
            return outcome;
        }
        outcome.config.update_weather = true;
        outcome.config.weather_api_key = new_key;
        outcome.config.weather_api_host = new_host;
    }

    if (!memos_url.empty() || !memos_token.empty()) {
        std::string old_url;
        NormalizeMemosBaseUrl(TrimAscii(stored.memos_base_url), &old_url);
        std::string new_url;
        if (memos_url.empty()) {
            new_url = old_url;
        } else if (!NormalizeMemosBaseUrl(memos_url, &new_url)) {
            outcome.ok = false;
            outcome.error_code = "memos_url_invalid";
            return outcome;
        }
        const std::string new_token = memos_token.empty()
                                          ? TrimAscii(stored.memos_access_token)
                                          : memos_token;

        if (!memos_url.empty() && new_url != old_url && memos_token.empty()) {
            outcome.ok = false;
            outcome.error_code = "memos_new_token_required";
            return outcome;
        }
        if (new_url.empty() || new_token.empty()) {
            outcome.ok = false;
            outcome.error_code = "memos_incomplete";
            return outcome;
        }
        if (!IsValidMemosToken(new_token)) {
            outcome.ok = false;
            outcome.error_code = "memos_access_token_invalid";
            return outcome;
        }
        outcome.config.update_memos = true;
        outcome.config.memos_base_url = new_url;
        outcome.config.memos_access_token = new_token;
    }

    return outcome;
}

// Returns only a complete, valid stored pair. Invalid or partial NVS data is
// treated as unconfigured and is never used to make a network request.
inline StoredServiceConfig SanitizeStoredWeather(const std::string& key,
                                                 const std::string& host) {
    StoredServiceConfig stored;
    ServiceUpdate update;
    update.weather_api_key = key;
    update.weather_api_host = host;
    const ValidationOutcome outcome = ValidateServiceUpdate(update, stored);
    if (outcome.ok && outcome.config.update_weather) {
        stored.weather_api_key = outcome.config.weather_api_key;
        stored.weather_api_host = outcome.config.weather_api_host;
    }
    return stored;
}

inline StoredServiceConfig SanitizeStoredMemos(const std::string& url,
                                               const std::string& token) {
    StoredServiceConfig stored;
    ServiceUpdate update;
    update.memos_base_url = url;
    update.memos_access_token = token;
    const ValidationOutcome outcome = ValidateServiceUpdate(update, stored);
    if (outcome.ok && outcome.config.update_memos) {
        stored.memos_base_url = outcome.config.memos_base_url;
        stored.memos_access_token = outcome.config.memos_access_token;
    }
    return stored;
}

}  // namespace provisioning
