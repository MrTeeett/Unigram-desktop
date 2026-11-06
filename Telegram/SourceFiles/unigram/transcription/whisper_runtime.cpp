#include "unigram/transcription/whisper_runtime.h"

#include <cpu_runtime.h>
#include <cstdio>

namespace Unigram::Transcription {

const UnigramWhisperApi &WhisperRuntime() {
	static const auto result = [] {
		auto api = UnigramWhisperLinkedApi();
		auto profile = "portable";
#ifdef UNIGRAM_WHISPER_FIXED_AVX2
		profile = "avx2";
#endif
#ifdef UNIGRAM_WHISPER_RUNTIME_DISPATCH
		try {
			if (Inference::Avx2Available()) {
				auto library = Inference::SiblingLibrary(
					reinterpret_cast<const void*>(&WhisperRuntime), UNIGRAM_WHISPER_AVX2_LIBRARY);
				const auto get = library.resolve<UnigramWhisperGetApi>("unigram_whisper_get_api");
				const auto candidate = get ? get(UnigramWhisperApiVersion, sizeof(UnigramWhisperApi)) : nullptr;
				if (candidate && UnigramWhisperApiValid(*candidate)) {
					api = *candidate;
					profile = "avx2";
					library.keepLoaded();
				}
			}
		} catch (...) {
			// Optional acceleration must not prevent use of the linked runtime.
		}
#endif
		std::fprintf(stderr, "Unigram Whisper CPU profile: %s\n", profile);
		return api;
	}();
	return result;
}

} // namespace Unigram::Transcription
