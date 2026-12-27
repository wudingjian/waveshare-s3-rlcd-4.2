#pragma once

#include <functional>
#include <string>

// Board-supplied extension for the optional service configuration fields on
// the main provisioning form. The component never stores or returns these
// values itself; the board decides how to validate and persist them.
struct WifiProvisioningFields {
    std::string weather_api_key;
    std::string weather_api_host;
    std::string memos_base_url;
    std::string memos_access_token;
};

enum class WifiProvisioningAction {
    Validate,
    Commit,
};

// Return false with a stable error_code on failure. Validate must not write.
using WifiProvisioningHandler = std::function<bool(
    const WifiProvisioningFields&, WifiProvisioningAction, std::string&)>;

struct WifiProvisioningCapabilities {
    bool service_config = false;
    bool restart_on_exit = false;
};
