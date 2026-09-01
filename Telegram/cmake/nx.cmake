nice_target_sources(Telegram ${src_loc}
PRIVATE
    nx/contracts/nx_capability_id.h
    nx/contracts/nx_capability_resolution.h
    nx/contracts/nx_network_decision.h
    nx/contracts/nx_network_policy.h
    nx/contracts/nx_network_purpose.h
    nx/contracts/nx_telemetry_category.h
    nx/settings/nx_settings.cpp
    nx/settings/nx_settings.h
    nx/capability.cpp
    nx/capability.h
    nx/network_gateway.cpp
    nx/network_gateway.h
    nx/privacy_policy.cpp
    nx/privacy_policy.h
)
