#include "unigram_gguf.h"

int unigram_gguf_create(const char *, UnigramGgufContext **context) {
	if (context) *context = nullptr;
	return UnigramGgufError;
}

void unigram_gguf_free(UnigramGgufContext *) {
}

int unigram_gguf_run(
		UnigramGgufContext *, const float *, int, const char *, int, int,
		UnigramGgufAbort, void *, const char **text) {
	if (text) *text = nullptr;
	return UnigramGgufError;
}

const char *unigram_gguf_cpu_profile() { return "unavailable"; }
