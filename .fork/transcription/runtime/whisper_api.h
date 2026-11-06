#pragma once

#include <whisper.h>
#include <ggml-backend.h>
#include <cstdint>

// One versioned entry point keeps this GGML independent of the GGUF runtime.
struct UnigramWhisperApi {
	decltype(&whisper_free) free;
	decltype(&whisper_lang_id) lang_id;
	decltype(&whisper_log_set) log_set;
	decltype(&whisper_context_default_params) context_default_params;
	decltype(&whisper_init_with_params) init_with_params;
	decltype(&whisper_ctx_uses_gpu) ctx_uses_gpu;
	decltype(&whisper_full_default_params) full_default_params;
	decltype(&whisper_full) full;
	decltype(&whisper_full_n_segments) full_n_segments;
	decltype(&whisper_full_get_segment_text) full_get_segment_text;
	bool (*has_gpu)();
};

inline UnigramWhisperApi UnigramWhisperLinkedApi() {
	return { &whisper_free, &whisper_lang_id, &whisper_log_set,
		&whisper_context_default_params, &whisper_init_with_params,
		&whisper_ctx_uses_gpu, &whisper_full_default_params, &whisper_full,
		&whisper_full_n_segments, &whisper_full_get_segment_text, [] {
			for (size_t i = 0; i != ggml_backend_dev_count(); ++i) {
				const auto type = ggml_backend_dev_type(ggml_backend_dev_get(i));
				if (type == GGML_BACKEND_DEVICE_TYPE_GPU || type == GGML_BACKEND_DEVICE_TYPE_IGPU) return true;
			}
			return false;
		} };
}

inline bool UnigramWhisperApiValid(const UnigramWhisperApi &api) {
	return api.free && api.lang_id && api.log_set && api.context_default_params
		&& api.init_with_params && api.ctx_uses_gpu && api.full_default_params
		&& api.full && api.full_n_segments && api.full_get_segment_text && api.has_gpu;
}

inline constexpr uint32_t UnigramWhisperApiVersion = 1;
using UnigramWhisperGetApi = const UnigramWhisperApi *(*)(uint32_t, uint32_t);
