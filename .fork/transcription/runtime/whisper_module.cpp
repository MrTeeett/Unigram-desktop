#include "whisper_api.h"

#ifdef _WIN32
#define UNIGRAM_WHISPER_EXPORT __declspec(dllexport)
#else
#define UNIGRAM_WHISPER_EXPORT __attribute__((visibility("default")))
#endif

extern "C" UNIGRAM_WHISPER_EXPORT const UnigramWhisperApi *unigram_whisper_get_api(uint32_t version, uint32_t size) {
	if (version != UnigramWhisperApiVersion || size != sizeof(UnigramWhisperApi)) return nullptr;
	static const auto api = UnigramWhisperLinkedApi();
	return &api;
}
