#pragma once

#include <string>

#include "provisioning_validation.h"

namespace provisioning {

struct WeatherServiceConfig {
    std::string api_key;
    std::string api_host;

    bool configured() const { return !api_key.empty() && !api_host.empty(); }
};

struct MemosServiceConfig {
    std::string base_url;
    std::string access_token;

    bool configured() const { return !base_url.empty() && !access_token.empty(); }
};

enum class UpdateStage {
    Validate,
    Save,
};

// Reads the complete, validated NVS pair. Missing or invalid NVS data is
// returned as unconfigured; there is no compile-time credential fallback.
WeatherServiceConfig LoadWeatherServiceConfig();
MemosServiceConfig LoadMemosServiceConfig();

// Validate never writes. Save repeats validation and atomically (with
// rollback on failure) updates only provider groups with non-blank input.
// error_code is a stable identifier safe to return to the browser.
bool ApplyServiceUpdate(const ServiceUpdate& update, UpdateStage stage,
                        std::string& error_code);

// Registers the board's provisioning handler with WifiManager and tells the
// copied Wi-Fi configuration component to restart after a successful exit.
void RegisterProvisioningService();

}  // namespace provisioning
