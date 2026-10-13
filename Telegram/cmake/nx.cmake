nice_target_sources(Telegram ${src_loc}
PRIVATE
    nx/profile/device_profile.cpp
    nx/profile/device_profile.h
    nx/settings/security_settings_section.cpp
    nx/settings/security_settings_section.h
    nx/history/history_archive.h
    nx/history/message_history.cpp
    nx/history/message_history.h
    nx/history/delete_own_messages.cpp
    nx/transcription/local_transcriber.cpp
    nx/transcription/local_transcriber.h
    nx/transcription/model_manager.cpp
    nx/transcription/model_manager.h
    nx/transcription/models_box.cpp
    nx/transcription/models_box.h
    nx/contracts/nx_local_transcription.h
    nx/contracts/nx_capability_id.h
    nx/contracts/nx_capability_resolution.h
    nx/contracts/nx_connection_ledger_entry.h
    nx/contracts/nx_network_decision.h
    nx/contracts/nx_network_policy.h
    nx/contracts/nx_settings_sync.h
    nx/contracts/nx_settings_file.h
    nx/contracts/nx_network_purpose.h
    nx/contracts/nx_telemetry_category.h
    nx/contracts/nx_translation_provider.h
    nx/contracts/nx_nagram_translation.h
    nx/settings/nx_settings.cpp
    nx/settings/nx_settings.h
    nx/settings/server_setup.cpp
    nx/settings/server_setup.h
    nx/settings/server_sync.cpp
    nx/settings/server_sync.h
    nx/settings/bot_sync.cpp
    nx/settings/bot_sync.h
    nx/settings/bot_sync_section.cpp
    nx/settings/bot_sync_section.h
    nx/settings/cloud_sync_settings.cpp
    nx/settings/cloud_sync_settings.h
    nx/settings/cloud_sync_box.cpp
    nx/settings/cloud_sync_box.h
    nx/settings/server_sync_pairing.cpp
    nx/settings/server_sync_pairing.h
    nx/settings/server_sync_wire.cpp
    nx/settings/server_sync_wire.h
    nx/settings/server_sync_http.cpp
    nx/settings/server_sync_http.h
    nx/settings/server_sync_section.cpp
    nx/settings/server_sync_section.h
    nx/settings/settings_transfer.cpp
    nx/settings/settings_transfer.h
    nx/settings/settings_transfer_state.h
    nx/settings/settings_transfer_selection.h
    nx/settings/settings_transfer_section.cpp
    nx/settings/settings_transfer_section.h
    nx/contracts/nx_nagram_general.h
    nx/settings/download_folders.cpp
    nx/settings/download_folders.h
    nx/settings/dns_resolver.cpp
    nx/settings/dns_resolver.h
    nx/settings/chat_filters.h
    nx/settings/map_preview.h
    nx/settings/mtproto_metadata.h
    nx/settings/general_settings.cpp
    nx/settings/chat_formatting.cpp
    nx/settings/chat_formatting.h
    nx/settings/chat_forward.cpp
    nx/settings/chat_forward.h
    nx/settings/chat_media.cpp
    nx/settings/chat_media.h
    nx/settings/chat_presence.cpp
    nx/settings/chat_presence.h
    nx/settings/chat_presence_color.h
    nx/settings/chat_qr.cpp
    nx/settings/chat_qr.h
    nx/settings/chat_text.h
    nx/settings/chat_settings.cpp
    nx/settings/chat_settings.h
    nx/settings/chat_settings_section.cpp
    nx/settings/chat_settings_section.h
    nx/contracts/nx_nagram_chats.h
    nx/settings/general_settings.h
    nx/settings/general_settings_section.cpp
    nx/settings/general_settings_section.h
    nx/settings/settings_row.cpp
    nx/settings/settings_row.h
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
    nx/translation/translation_loading.h
    nx/translation/translation_loading.cpp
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

set(nx_quirc_dir ${src_loc}/../ThirdParty/nx_quirc/lib)
add_library(nx_quirc STATIC
    ${nx_quirc_dir}/quirc.c
    ${nx_quirc_dir}/identify.c
    ${nx_quirc_dir}/decode.c
    ${nx_quirc_dir}/version_db.c
)
set_target_properties(nx_quirc PROPERTIES C_STANDARD 99 POSITION_INDEPENDENT_CODE ON)
target_include_directories(nx_quirc PRIVATE ${nx_quirc_dir})
set_source_files_properties(${src_loc}/nx/settings/chat_qr.cpp PROPERTIES INCLUDE_DIRECTORIES ${nx_quirc_dir})
if (NOT WIN32)
    target_link_libraries(nx_quirc PUBLIC m)
endif()
target_link_libraries(Telegram PRIVATE nx_quirc)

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

include(${CMAKE_CURRENT_LIST_DIR}/nx_whisper.cmake)

add_subdirectory(${src_loc}/../ThirdParty/nx_settings_file ${CMAKE_CURRENT_BINARY_DIR}/nx_settings_file)
target_link_libraries(Telegram PRIVATE nx_settings_file_crypto)
