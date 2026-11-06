#pragma once

#ifdef UNIGRAM_GGUF_STATIC
#define UNIGRAM_GGUF_API
#elif defined(_WIN32)
#ifdef UNIGRAM_GGUF_BUILD
#define UNIGRAM_GGUF_API __declspec(dllexport)
#else
#define UNIGRAM_GGUF_API __declspec(dllimport)
#endif
#else
#define UNIGRAM_GGUF_API __attribute__((visibility("default")))
#endif

struct UnigramGgufContext;
using UnigramGgufAbort = bool (*)(void *);

enum UnigramGgufStatus {
	UnigramGgufOk = 0,
	UnigramGgufError = 1,
	UnigramGgufNoMemory = 2,
	UnigramGgufLanguageInvalid = 3,
	UnigramGgufCancelled = 4,
};

extern "C" {
// Selected once per process; modules and contexts stay in the same runtime.
UNIGRAM_GGUF_API const char *unigram_gguf_cpu_profile();
UNIGRAM_GGUF_API int unigram_gguf_create(const char *path, UnigramGgufContext **context);
UNIGRAM_GGUF_API void unigram_gguf_free(UnigramGgufContext *context);
// The caller serializes all access to a context, including release.
// On success, text is borrowed until the next run or context release.
UNIGRAM_GGUF_API int unigram_gguf_run(
	UnigramGgufContext *context,
	const float *samples,
	int count,
	const char *language,
	int threads,
	int quality,
	UnigramGgufAbort abort,
	void *abortData,
	const char **text);
}
