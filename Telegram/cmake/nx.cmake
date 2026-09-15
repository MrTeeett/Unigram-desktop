nice_target_sources(Telegram ${src_loc}
PRIVATE
    nx/contracts/nx_capability_id.h
    nx/contracts/nx_capability_resolution.h
    nx/contracts/nx_connection_ledger_entry.h
    nx/contracts/nx_network_decision.h
    nx/contracts/nx_network_policy.h
    nx/contracts/nx_network_purpose.h
    nx/contracts/nx_telemetry_category.h
    nx/contracts/nx_translation_provider.h
    nx/contracts/nx_nagram_translation.h
    nx/settings/nx_settings.cpp
    nx/settings/nx_settings.h
    nx/contracts/nx_nagram_general.h
    nx/settings/download_folders.cpp
    nx/settings/download_folders.h
    nx/settings/dns_resolver.cpp
    nx/settings/dns_resolver.h
    nx/settings/chat_filters.h
    nx/settings/map_preview.h
    nx/settings/mtproto_metadata.h
    nx/settings/general_settings.cpp
    nx/settings/general_settings.h
    nx/settings/general_settings_section.cpp
    nx/settings/general_settings_section.h
    nx/settings/translation_settings_box.cpp
    nx/settings/translation_settings_box.h
    nx/settings/translation_model_box.cpp
    nx/settings/translation_model_box.h
    nx/secrets/secret_store.cpp
    nx/secrets/secret_store.h
    nx/translation/automatic_translation_consent.cpp
    nx/translation/automatic_translation_consent.h
    nx/translation/cloud_translate_provider.cpp
    nx/translation/cloud_translate_provider.h
    nx/translation/article_translation.h
    nx/translation/article_translation.cpp
    nx/translation/input_translation.h
    nx/translation/input_translation.cpp
    nx/translation/message_translation.h
    nx/translation/message_translation.cpp
    nx/translation/rich_translation.h
    nx/translation/rich_translation.cpp
    nx/translation/donor_protocol.h
    nx/translation/donor_protocol.cpp
    nx/translation/translation_entities.h
    nx/translation/translation_entities.cpp
    nx/translation/translation_http.h
    nx/translation/translation_http.cpp
    nx/translation/translation_provider.cpp
    nx/translation/translation_provider.h
    nx/translation/translation_settings.cpp
    nx/translation/translation_settings.h
    nx/capability.cpp
    nx/capability.h
    nx/connection_ledger.cpp
    nx/connection_ledger.h
    nx/network_gateway.cpp
    nx/network_gateway.h
    nx/privacy_policy.cpp
    nx/privacy_policy.h
)

if (WIN32)
    nice_target_sources(Telegram ${src_loc}
    PRIVATE
        nx/secrets/secret_store_win.cpp
    )
    target_link_libraries(Telegram PRIVATE advapi32)
elseif (APPLE)
    target_link_libraries(Telegram PRIVATE "-framework Security")
    nice_target_sources(Telegram ${src_loc}
    PRIVATE
        nx/secrets/secret_store_mac.mm
    )
else()
    target_link_libraries(Telegram PRIVATE Qt6::DBus)
    nice_target_sources(Telegram ${src_loc}
    PRIVATE
        nx/secrets/secret_store_linux.cpp
    )
endif()
