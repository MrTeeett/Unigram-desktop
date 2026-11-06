#include "unigram_gguf.h"
#include <cpu_runtime.h>
#include <cstdio>

extern "C" {
int unigram_gguf_baseline_create(const char *, UnigramGgufContext **);
void unigram_gguf_baseline_free(UnigramGgufContext *);
int unigram_gguf_baseline_run(UnigramGgufContext *, const float *, int, const char *, int, int,
	UnigramGgufAbort, void *, const char **);
}

namespace {
struct Api {
	decltype(&unigram_gguf_create) create = &unigram_gguf_baseline_create;
	decltype(&unigram_gguf_free) free = &unigram_gguf_baseline_free;
	decltype(&unigram_gguf_run) run = &unigram_gguf_baseline_run;
	const char *profile = UNIGRAM_GGUF_CPU_PROFILE;
};

const Api &Backend() {
	static const auto result = [] {
		auto api = Api();
#ifdef UNIGRAM_GGUF_RUNTIME_DISPATCH
		try {
			if (Unigram::Inference::Avx2Available()) {
				auto library = Unigram::Inference::SiblingLibrary(
					reinterpret_cast<const void*>(&unigram_gguf_cpu_profile), UNIGRAM_GGUF_AVX2_LIBRARY);
				auto candidate = Api();
				candidate.create = library.resolve<decltype(candidate.create)>("unigram_gguf_create");
				candidate.free = library.resolve<decltype(candidate.free)>("unigram_gguf_free");
				candidate.run = library.resolve<decltype(candidate.run)>("unigram_gguf_run");
				const auto profile = library.resolve<decltype(&unigram_gguf_cpu_profile)>("unigram_gguf_cpu_profile");
				const auto name = profile ? profile() : nullptr;
				if (candidate.create && candidate.free && candidate.run && name
					&& !std::strcmp(name, "avx2")) {
					candidate.profile = "avx2";
					api = candidate;
					library.keepLoaded();
				}
			}
		} catch (...) {
			// Preserve the C adapter's error handling if optional loading fails.
		}
		std::fprintf(stderr, "Unigram GGUF CPU profile: %s\n", api.profile);
#endif
		return api;
	}();
	return result;
}
} // namespace

int unigram_gguf_create(const char *path, UnigramGgufContext **context) { return Backend().create(path, context); }
void unigram_gguf_free(UnigramGgufContext *context) { Backend().free(context); }
int unigram_gguf_run(UnigramGgufContext *context, const float *samples, int count,
		const char *language, int threads, int quality, UnigramGgufAbort abort,
		void *abortData, const char **text) {
	return Backend().run(context, samples, count, language, threads, quality, abort, abortData, text);
}
const char *unigram_gguf_cpu_profile() { return Backend().profile; }
