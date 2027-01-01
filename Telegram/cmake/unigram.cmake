set(UNIGRAM_BUILD "" CACHE STRING "Monotonic Unigram build number")
set(UNIGRAM_UPDATE_KEYS "" CACHE PATH "Directory containing public Unigram update keys")
if (NOT UNIGRAM_BUILD STREQUAL "")
    if (NOT UNIGRAM_BUILD MATCHES "^[1-9][0-9]*$" OR UNIGRAM_BUILD LESS 1017 OR UNIGRAM_BUILD GREATER 999999999)
        message(FATAL_ERROR "UNIGRAM_BUILD must be an integer in [1017, 999999999]")
    endif()
    target_compile_definitions(Telegram PRIVATE UNIGRAM_BUILD=${UNIGRAM_BUILD})
endif()
if (UNIGRAM_UPDATE_KEYS)
    if (DESKTOP_APP_DISABLE_AUTOUPDATE OR build_macstore OR build_winstore)
        message(FATAL_ERROR "Unigram signed updates require a standalone build with DESKTOP_APP_DISABLE_AUTOUPDATE=OFF")
    endif()
    foreach (name root-public.pem manifest.min.json manifest.sig)
        if (NOT EXISTS "${UNIGRAM_UPDATE_KEYS}/${name}")
            message(FATAL_ERROR "Missing Unigram public update file: ${name}")
        endif()
    endforeach()
    file(SHA256 "${res_loc}/update/root-public.pem" telegram_root)
    file(SHA256 "${UNIGRAM_UPDATE_KEYS}/root-public.pem" unigram_root)
    if (telegram_root STREQUAL unigram_root)
        message(FATAL_ERROR "Use a dedicated Unigram signing root")
    endif()
    target_compile_definitions(Telegram PRIVATE UNIGRAM_SIGNED_UPDATES)
endif()

nice_target_sources(Telegram ${src_loc}
PRIVATE
    core/update_unigram.h
    unigram/settings/app_updates.cpp
    unigram/settings/app_updates.h
    unigram/proxy/xray.cpp
    unigram/proxy/xray.h
    unigram/proxy/xray_config.cpp
    unigram/proxy/xray_config.h
    unigram/proxy/xray_settings.cpp
    unigram/proxy/xray_settings.h
    unigram/profile/working_directory.cpp
    unigram/profile/working_directory.h
    unigram/profile/device_profile.cpp
    unigram/profile/device_profile.h
    unigram/settings/security_settings_section.cpp
    unigram/settings/security_settings_section.h
    unigram/settings/local_premium.cpp
    unigram/settings/local_premium.h
    unigram/settings/local_folders.cpp
    unigram/settings/local_folders.h
    unigram/settings/message_formatting.cpp
    unigram/settings/message_formatting.h
    unigram/contracts/unigram_message_table.h
    unigram/contracts/unigram_local_folders.h
    unigram/settings/premium_settings_section.cpp
    unigram/settings/premium_settings_section.h
    unigram/settings/quick_replies_box.cpp
    unigram/settings/quick_replies_box.h
    unigram/contracts/unigram_quick_reply.h
    unigram/settings/ghost_mode.cpp
    unigram/settings/ghost_mode.h
    unigram/settings/ghost_requests.cpp
    unigram/settings/ghost_requests.h
    unigram/settings/ghost_settings_section.cpp
    unigram/settings/ghost_settings_section.h
    unigram/settings/ghost_ui.cpp
    unigram/settings/ghost_ui.h
    unigram/contracts/unigram_ghost_mode.h
    unigram/history/history_archive.h
    unigram/history/message_history.cpp
    unigram/history/message_history.h
    unigram/history/delete_own_messages.cpp
    unigram/transcription/local_transcriber.cpp
    unigram/transcription/local_transcriber.h
    unigram/transcription/whisper_runtime.cpp
    unigram/transcription/whisper_runtime.h
    unigram/transcription/loading_animation.h
    unigram/transcription/model_manager.cpp
    unigram/transcription/model_manager.h
    unigram/transcription/models_box.cpp
    unigram/transcription/models_box.h
    unigram/contracts/unigram_local_transcription.h
    unigram/contracts/unigram_capability_id.h
    unigram/contracts/unigram_capability_resolution.h
    unigram/contracts/unigram_connection_ledger_entry.h
    unigram/contracts/unigram_network_decision.h
    unigram/contracts/unigram_network_policy.h
    unigram/contracts/unigram_settings_sync.h
    unigram/contracts/unigram_settings_file.h
    unigram/contracts/unigram_network_purpose.h
    unigram/contracts/unigram_telemetry_category.h
    unigram/contracts/unigram_translation_provider.h
    unigram/contracts/unigram_nagram_translation.h
    unigram/settings/unigram_settings.cpp
    unigram/settings/unigram_settings.h
    unigram/settings/server_setup.cpp
    unigram/settings/server_setup.h
    unigram/settings/server_sync.cpp
    unigram/settings/server_sync.h
    unigram/settings/bot_sync.cpp
    unigram/settings/bot_sync.h
    unigram/settings/bot_sync_section.cpp
    unigram/settings/bot_sync_section.h
    unigram/settings/cloud_sync_settings.cpp
    unigram/settings/cloud_sync_settings.h
    unigram/settings/cloud_sync_box.cpp
    unigram/settings/cloud_sync_box.h
    unigram/settings/server_sync_pairing.cpp
    unigram/settings/server_sync_pairing.h
    unigram/settings/server_sync_pairing_code.h
    unigram/settings/server_sync_wire.cpp
    unigram/settings/server_sync_wire.h
    unigram/settings/server_sync_resume.cpp
    unigram/settings/server_sync_resume.h
    unigram/settings/server_sync_http.cpp
    unigram/settings/server_sync_http.h
    unigram/settings/server_sync_recovery.cpp
    unigram/settings/server_sync_recovery.h
    unigram/settings/server_sync_tls.cpp
    unigram/settings/server_sync_tls.h
    unigram/settings/server_sync_section.cpp
    unigram/settings/server_sync_section.h
    unigram/settings/settings_transfer.cpp
    unigram/settings/settings_transfer.h
    unigram/settings/settings_transfer_state.h
    unigram/settings/settings_transfer_selection.h
    unigram/settings/settings_transfer_section.cpp
    unigram/settings/settings_transfer_section.h
    unigram/contracts/unigram_nagram_general.h
    unigram/settings/download_folders.cpp
    unigram/settings/download_folders.h
    unigram/settings/dns_resolver.cpp
    unigram/settings/dns_resolver.h
    unigram/settings/chat_filters.h
    unigram/settings/map_preview.h
    unigram/settings/mtproto_metadata.h
    unigram/settings/general_settings.cpp
    unigram/settings/chat_formatting.cpp
    unigram/settings/chat_formatting.h
    unigram/settings/chat_forward.cpp
    unigram/settings/chat_forward.h
    unigram/settings/chat_media.cpp
    unigram/settings/chat_media.h
    unigram/settings/chat_presence.cpp
    unigram/settings/chat_presence.h
    unigram/settings/chat_presence_color.h
    unigram/settings/chat_qr.cpp
    unigram/settings/chat_qr.h
    unigram/settings/chat_text.h
    unigram/settings/chat_settings.cpp
    unigram/settings/chat_settings.h
    unigram/settings/chat_settings_section.cpp
    unigram/settings/chat_settings_section.h
    unigram/contracts/unigram_nagram_chats.h
    unigram/settings/general_settings.h
    unigram/settings/general_settings_section.cpp
    unigram/settings/general_settings_section.h
    unigram/settings/settings_row.cpp
    unigram/settings/settings_row.h
    unigram/settings/translation_settings_box.cpp
    unigram/settings/translation_settings_box.h
    unigram/settings/translation_model_box.cpp
    unigram/settings/translation_model_box.h
    unigram/secrets/secret_store.cpp
    unigram/secrets/secret_store.h
    unigram/translation/automatic_translation_consent.cpp
    unigram/translation/automatic_translation_consent.h
    unigram/translation/cloud_translate_provider.cpp
    unigram/translation/cloud_translate_provider.h
    unigram/translation/article_translation.h
    unigram/translation/article_translation.cpp
    unigram/translation/input_translation.h
    unigram/translation/input_translation.cpp
    unigram/translation/message_translation.h
    unigram/translation/message_translation.cpp
    unigram/translation/translation_loading.h
    unigram/translation/translation_loading.cpp
    unigram/translation/rich_translation.h
    unigram/translation/rich_translation.cpp
    unigram/translation/donor_protocol.h
    unigram/translation/donor_protocol.cpp
    unigram/translation/translation_entities.h
    unigram/translation/translation_entities.cpp
    unigram/translation/translation_http.h
    unigram/translation/translation_http.cpp
    unigram/translation/translation_provider.cpp
    unigram/translation/translation_provider.h
    unigram/translation/translation_settings.cpp
    unigram/translation/translation_settings.h
    unigram/capability.cpp
    unigram/capability.h
    unigram/connection_ledger.cpp
    unigram/connection_ledger.h
    unigram/network_gateway.cpp
    unigram/network_gateway.h
    unigram/privacy_policy.cpp
    unigram/privacy_policy.h
)

set(unigram_quirc_dir ${src_loc}/../ThirdParty/unigram_quirc/lib)
add_library(unigram_quirc STATIC
    ${unigram_quirc_dir}/quirc.c
    ${unigram_quirc_dir}/identify.c
    ${unigram_quirc_dir}/decode.c
    ${unigram_quirc_dir}/version_db.c
)
set_target_properties(unigram_quirc PROPERTIES C_STANDARD 99 POSITION_INDEPENDENT_CODE ON)
target_include_directories(unigram_quirc PRIVATE ${unigram_quirc_dir})
set_source_files_properties(${src_loc}/unigram/settings/chat_qr.cpp PROPERTIES INCLUDE_DIRECTORIES ${unigram_quirc_dir})
if (NOT WIN32)
    target_link_libraries(unigram_quirc PUBLIC m)
endif()
target_link_libraries(Telegram PRIVATE unigram_quirc)

if (WIN32)
    nice_target_sources(Telegram ${src_loc}
    PRIVATE
        unigram/secrets/secret_store_win.cpp
    )
    target_link_libraries(Telegram PRIVATE advapi32 dnsapi)
elseif (APPLE)
    target_link_libraries(Telegram PRIVATE "-framework Security")
    nice_target_sources(Telegram ${src_loc}
    PRIVATE
        unigram/secrets/secret_store_mac.mm
    )
else()
    target_link_libraries(Telegram PRIVATE Qt6::DBus)
    nice_target_sources(Telegram ${src_loc}
    PRIVATE
        unigram/secrets/secret_store_linux.cpp
    )
endif()

include(${CMAKE_CURRENT_LIST_DIR}/unigram_whisper.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/unigram_xray.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/unigram_windows_portable.cmake)

add_subdirectory(${src_loc}/../ThirdParty/unigram_settings_file ${CMAKE_CURRENT_BINARY_DIR}/unigram_settings_file)
target_link_libraries(Telegram PRIVATE unigram_settings_file_crypto)
cmake_language(DEFER CALL target_link_libraries td_iv PRIVATE unigram_settings_file_crypto)
