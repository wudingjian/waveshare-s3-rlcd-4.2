#include "provisioning_validation.h"

#include <iostream>
#include <string>

using namespace provisioning;

namespace {

int failures = 0;
int checks = 0;

void Expect(bool condition, const char* name) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << name << "\n";
    }
}

void ExpectError(const ServiceUpdate& update, const StoredServiceConfig& stored,
                 const char* expected, const char* name) {
    const ValidationOutcome result = ValidateServiceUpdate(update, stored);
    Expect(!result.ok && std::string(result.error_code) == expected, name);
}

StoredServiceConfig ValidStored() {
    StoredServiceConfig stored;
    stored.weather_api_key = "weather-key";
    stored.weather_api_host = "weather.example.test";
    stored.memos_base_url = "https://memos.example.test:8443/base";
    stored.memos_access_token = "memos-token";
    return stored;
}

}  // namespace

int main() {
    const StoredServiceConfig empty;
    const StoredServiceConfig stored = ValidStored();

    {
        ServiceUpdate update;
        const ValidationOutcome result = ValidateServiceUpdate(update, stored);
        Expect(result.ok && !result.config.update_weather &&
                   !result.config.update_memos,
               "WiFi-only update leaves service groups untouched");
    }
    {
        ServiceUpdate update;
        update.weather_api_key = "  new-key  ";
        update.weather_api_host = "New.Example.Test.";
        const ValidationOutcome result = ValidateServiceUpdate(update, stored);
        Expect(result.ok && result.config.update_weather &&
                   result.config.weather_api_key == "new-key" &&
                   result.config.weather_api_host == "new.example.test",
               "Weather key rotation with normalized equivalent host");
    }
    {
        ServiceUpdate update;
        update.weather_api_key = "new-key";
        update.weather_api_host = "new.example.test";
        update.memos_access_token = "new-token";
        const ValidationOutcome result = ValidateServiceUpdate(update, stored);
        Expect(result.ok && result.config.update_weather &&
                   result.config.update_memos &&
                   result.config.memos_base_url == stored.memos_base_url &&
                   result.config.memos_access_token == "new-token",
               "Token-only update keeps the saved Memos URL");
    }
    {
        ServiceUpdate update;
        update.weather_api_key = "new-key";
        const ValidationOutcome result = ValidateServiceUpdate(update, empty);
        Expect(!result.ok && std::string(result.error_code) == "weather_incomplete",
               "Initial weather setup requires a host");
    }
    {
        ServiceUpdate update;
        update.weather_api_host = "another.example.test";
        ExpectError(update, stored, "weather_new_key_required",
                    "Changing the host cannot reuse the saved key");
    }
    {
        ServiceUpdate update;
        update.weather_api_host = "another.example.test";
        update.weather_api_key = "replacement-key";
        const ValidationOutcome result = ValidateServiceUpdate(update, stored);
        Expect(result.ok && result.config.weather_api_host == "another.example.test" &&
                   result.config.weather_api_key == "replacement-key",
               "Changing the host with a new key is accepted");
    }
    {
        ServiceUpdate update;
        update.weather_api_host = "weather.example.test";
        const ValidationOutcome result = ValidateServiceUpdate(update, stored);
        Expect(result.ok, "Re-submitting the same host does not require a new key");
    }
    {
        ServiceUpdate update;
        update.weather_api_key = "new-key";
        update.weather_api_host = "https://weather.example.test/path";
        ExpectError(update, stored, "weather_api_host_invalid",
                    "Weather host rejects schemes and paths");
    }
    {
        ServiceUpdate update;
        update.weather_api_key = "key with spaces";
        update.weather_api_host = "weather.example.test";
        ExpectError(update, stored, "weather_api_key_invalid",
                    "Weather key rejects whitespace");
    }
    {
        ServiceUpdate update;
        update.weather_api_key = "your_qweather_api_key_here";
        update.weather_api_host = "weather.example.test";
        ExpectError(update, stored, "weather_api_key_invalid",
                    "Weather placeholder is rejected");
    }
    {
        ServiceUpdate update;
        update.weather_api_key = std::string(kWeatherKeyMax + 1, 'a');
        update.weather_api_host = "weather.example.test";
        ExpectError(update, stored, "weather_api_key_invalid",
                    "Oversized weather key is rejected");
    }
    {
        ServiceUpdate update;
        update.weather_api_key = "new-key";
        update.weather_api_host = std::string(kWeatherHostMax + 1, 'a');
        ExpectError(update, stored, "weather_api_host_invalid",
                    "Oversized weather host is rejected");
    }
    {
        ServiceUpdate update;
        update.weather_api_key = "new-key";
        update.weather_api_host = std::string(64, 'a') + ".test";
        ExpectError(update, stored, "weather_api_host_invalid",
                    "Weather host rejects a >63 character DNS label");
    }
    {
        ServiceUpdate update;
        update.memos_base_url = "http://memos.example.test";
        update.memos_access_token = "new-token";
        ExpectError(update, stored, "memos_url_invalid",
                    "Memos URL rejects plaintext HTTP");
    }
    {
        ServiceUpdate update;
        update.memos_access_token = "replacement-token";
        const ValidationOutcome result = ValidateServiceUpdate(update, stored);
        Expect(result.ok && result.config.update_memos, "Token-only rotation is accepted");
    }
    {
        ServiceUpdate update;
        update.memos_base_url = "https://other.example.test";
        ExpectError(update, stored, "memos_new_token_required",
                    "Changing the Memos URL cannot reuse the saved token");
    }
    {
        ServiceUpdate update;
        update.memos_base_url = "https://other.example.test";
        update.memos_access_token = "replacement-token";
        const ValidationOutcome result = ValidateServiceUpdate(update, stored);
        Expect(result.ok && result.config.memos_base_url == "https://other.example.test",
               "Changing the Memos URL with a new token is accepted");
    }
    {
        ServiceUpdate update;
        update.memos_base_url = "https://MEMOS.example.test:8443/base/";
        const ValidationOutcome result = ValidateServiceUpdate(update, stored);
        Expect(result.ok && result.config.memos_base_url ==
                                "https://memos.example.test:8443/base",
               "Equivalent Memos URL does not require a new token");
    }
    {
        ServiceUpdate update;
        update.memos_base_url = "https://memos.example.test/base?x=1";
        update.memos_access_token = "new-token";
        ExpectError(update, stored, "memos_url_invalid",
                    "Memos URL rejects query strings");
    }
    {
        ServiceUpdate update;
        update.memos_base_url = "https://user@memos.example.test/base";
        update.memos_access_token = "new-token";
        ExpectError(update, stored, "memos_url_invalid",
                    "Memos URL rejects user information");
    }
    {
        ServiceUpdate update;
        update.memos_base_url = "https://memos.example.test/base";
        update.memos_access_token = "bad token";
        ExpectError(update, stored, "memos_access_token_invalid",
                    "Memos token rejects whitespace");
    }
    {
        ServiceUpdate update;
        update.memos_base_url = "https://memos.example.test/base";
        update.memos_access_token = "bad\r\nheader";
        ExpectError(update, stored, "memos_access_token_invalid",
                    "Memos token rejects header control characters");
    }
    {
        ServiceUpdate update;
        update.memos_base_url = "https://memos.example.test/base";
        update.memos_access_token = std::string(kMemosTokenMax + 1, 't');
        ExpectError(update, stored, "memos_access_token_invalid",
                    "Oversized Memos token is rejected");
    }
    {
        ServiceUpdate update;
        update.memos_base_url = "https://memos.example.test/base";
        const StoredServiceConfig partial = SanitizeStoredMemos(
            "https://memos.example.test/base", "memos-token");
        const ValidationOutcome result = ValidateServiceUpdate(update, partial);
        Expect(result.ok, "Valid stored Memos pair sanitizes as configured");
    }
    {
        const StoredServiceConfig invalid =
            SanitizeStoredWeather("weather-key", "https://bad-host/path");
        Expect(invalid.weather_api_key.empty() && invalid.weather_api_host.empty(),
               "Invalid stored weather pair is discarded");
    }
    {
        const StoredServiceConfig invalid =
            SanitizeStoredMemos("http://memos.example.test", "token");
        Expect(invalid.memos_base_url.empty() && invalid.memos_access_token.empty(),
               "Invalid stored Memos pair is discarded");
    }
    {
        ServiceUpdate update;
        update.memos_base_url = "https://memos.example.test:0/base";
        update.memos_access_token = "new-token";
        ExpectError(update, stored, "memos_url_invalid", "Memos URL rejects port zero");
    }
    {
        ServiceUpdate update;
        update.memos_base_url = "https://memos.example.test:65536/base";
        update.memos_access_token = "new-token";
        ExpectError(update, stored, "memos_url_invalid", "Memos URL rejects an invalid port");
    }

    std::cout << (checks - failures) << "/" << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
