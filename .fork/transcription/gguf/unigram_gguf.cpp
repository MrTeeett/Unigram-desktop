#include "unigram_gguf.h"

#include <transcribe.h>
#include <transcribe/whisper.h>
#include "transcribe-model.h"
#include <ggml-cpu.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>

struct UnigramGgufContext {
	std::unique_ptr<transcribe_model, decltype(&transcribe_model_free)> model{
		nullptr, &transcribe_model_free };
	std::unique_ptr<transcribe_session, decltype(&transcribe_session_free)> session{
		nullptr, &transcribe_session_free };
	int threads = 0;
};

namespace {

int Status(transcribe_status status) {
	switch (status) {
	case TRANSCRIBE_OK: return UnigramGgufOk;
	case TRANSCRIBE_ERR_OOM: return UnigramGgufNoMemory;
	case TRANSCRIBE_ERR_UNSUPPORTED_LANGUAGE: return UnigramGgufLanguageInvalid;
	case TRANSCRIBE_ERR_ABORTED: return UnigramGgufCancelled;
	default: return UnigramGgufError;
	}
}

} // namespace

int unigram_gguf_create(const char *path, UnigramGgufContext **context) {
	if (!context) return UnigramGgufError;
	*context = nullptr;
	if (!path || !*path) return UnigramGgufError;
	try {
		static auto initialized = std::once_flag();
		std::call_once(initialized, [] { transcribe_log_set(nullptr, nullptr); });
		auto result = std::make_unique<UnigramGgufContext>();
		auto params = transcribe_model_load_params();
		transcribe_model_load_params_init(&params);
		params.backend = TRANSCRIBE_BACKEND_CPU;
		auto model = static_cast<transcribe_model*>(nullptr);
		const auto status = transcribe_model_load_file(path, &params, &model);
		result->model.reset(model);
		if (status != TRANSCRIBE_OK) return Status(status);
		*context = result.release();
		return UnigramGgufOk;
	} catch (const std::bad_alloc &) {
		return UnigramGgufNoMemory;
	} catch (...) {
		return UnigramGgufError;
	}
}

void unigram_gguf_free(UnigramGgufContext *context) {
	delete context;
}

int unigram_gguf_run(
		UnigramGgufContext *context,
		const float *samples,
		int count,
		const char *language,
		int threads,
		int quality,
		UnigramGgufAbort abort,
		void *abortData,
		const char **text) {
	if (!text) return UnigramGgufError;
	*text = nullptr;
	if (!context || !samples || count <= 0) return UnigramGgufError;
	if (abort && abort(abortData)) return UnigramGgufCancelled;
	try {
		threads = std::clamp(threads, 1, 16);
		if (!context->session || context->threads != threads) {
			context->session.reset();
			auto params = transcribe_session_params();
			transcribe_session_params_init(&params);
			params.n_threads = threads;
			auto session = static_cast<transcribe_session*>(nullptr);
			const auto status = transcribe_session_init(context->model.get(), &params, &session);
			context->session.reset(session);
			if (status != TRANSCRIBE_OK) return Status(status);
			context->threads = threads;
		}
		auto params = transcribe_run_params();
		transcribe_run_params_init(&params);
		params.timestamps = TRANSCRIBE_TIMESTAMPS_NONE;
		params.language = language && *language && std::strcmp(language, "auto")
			? language : nullptr;
		auto capabilities = transcribe_capabilities();
		transcribe_capabilities_init(&capabilities);
		const auto capabilityStatus = transcribe_model_get_capabilities(context->model.get(), &capabilities);
		if (capabilityStatus != TRANSCRIBE_OK) return Status(capabilityStatus);
		if (!params.language && !capabilities.supports_language_detect
			&& capabilities.n_languages == 1) {
			params.language = capabilities.languages[0];
		}
		if (params.language) {
			const auto length = std::strlen(params.language);
			for (auto i = 0; i != capabilities.n_languages; ++i) {
				const auto candidate = capabilities.languages[i];
				if (std::strcmp(candidate, params.language) == 0) break;
				if (std::strncmp(candidate, params.language, length) == 0
					&& candidate[length] == '-') {
					params.language = candidate;
					break;
				}
			}
		}
		auto whisper = transcribe_whisper_run_ext();
		if (transcribe_model_accepts_ext_kind(context->model.get(), TRANSCRIBE_EXT_SLOT_RUN,
				TRANSCRIBE_EXT_KIND_WHISPER_RUN)) {
			transcribe_whisper_run_ext_init(&whisper);
			whisper.condition_on_prev_tokens = false;
			if (quality == 0) whisper.temperature_inc = 0.f;
			params.family = &whisper.ext;
		}
		const auto session = context->session.get();
		transcribe_set_abort_callback(session, abort, abortData);
		const auto backend = context->model->primary_backend;
		if (backend && ggml_backend_is_cpu(backend)) {
			ggml_backend_cpu_set_abort_callback(backend, abort, abortData);
		}
		struct ClearAbort {
			transcribe_session *session;
			ggml_backend_t backend;
			~ClearAbort() {
				transcribe_set_abort_callback(session, nullptr, nullptr);
				if (backend && ggml_backend_is_cpu(backend)) {
					ggml_backend_cpu_set_abort_callback(backend, nullptr, nullptr);
				}
			}
		} clearAbort{ session, backend };
		const auto status = transcribe_run(session, samples, count, &params);
		if (abort && abort(abortData)) return UnigramGgufCancelled;
		if (status != TRANSCRIBE_OK) return Status(status);
		*text = transcribe_full_text(session);
		return UnigramGgufOk;
	} catch (const std::bad_alloc &) {
		return UnigramGgufNoMemory;
	} catch (...) {
		return UnigramGgufError;
	}
}
