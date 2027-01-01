#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

#ifdef _WIN32
#include <windows.h>
#include <intrin.h>
#else
#include <dlfcn.h>
#include <limits.h>
#if defined(__i386__) || defined(__x86_64__)
#include <cpuid.h>
#endif
#endif

namespace Unigram::Inference {

// AVX needs both CPU instructions and OS-managed XMM/YMM register state.
constexpr bool SupportsAvx2(uint32_t leaf1, uint32_t leaf7, uint64_t xcr0) {
	constexpr auto required = (1U << 12) | (1U << 20) | (1U << 26)
		| (1U << 27) | (1U << 28) | (1U << 29);
	return (leaf1 & required) == required
		&& (leaf7 & ((1U << 5) | (1U << 8))) == ((1U << 5) | (1U << 8))
		&& (xcr0 & 6) == 6;
}

inline bool Avx2Available() {
	// A diagnostic escape hatch can only disable acceleration, never enable it.
#ifdef _WIN32
	wchar_t forced[2] = {};
	if (GetEnvironmentVariableW(L"UNIGRAM_INFERENCE_FORCE_PORTABLE", forced, 2) == 1
			&& forced[0] == L'1') {
		return false;
	}
#else
	const auto forced = std::getenv("UNIGRAM_INFERENCE_FORCE_PORTABLE");
	if (forced && !std::strcmp(forced, "1")) return false;
#endif
#if defined(_M_IX86) || defined(_M_X64)
	int data[4] = {};
	__cpuid(data, 0);
	if (data[0] < 7) return false;
	__cpuidex(data, 1, 0);
	const auto leaf1 = uint32_t(data[2]);
	if ((leaf1 & ((1U << 26) | (1U << 27))) != ((1U << 26) | (1U << 27))) return false;
	// Keep the detector compilable without /arch:AVX. Windows reports the
	// vector state it actually enables, including on older supported systems.
	using EnabledState = DWORD64 (WINAPI *)();
	const auto state = reinterpret_cast<EnabledState>(GetProcAddress(
		GetModuleHandleW(L"kernel32.dll"), "GetEnabledXStateFeatures"));
	if (!state) return false;
	const auto xcr0 = state();
	__cpuidex(data, 7, 0);
	return SupportsAvx2(leaf1, uint32_t(data[1]), xcr0);
#elif defined(__i386__) || defined(__x86_64__)
	if (__get_cpuid_max(0, nullptr) < 7) return false;
	unsigned eax, ebx, ecx, edx;
	__cpuid_count(1, 0, eax, ebx, ecx, edx);
	const auto leaf1 = ecx;
	if ((leaf1 & ((1U << 26) | (1U << 27))) != ((1U << 26) | (1U << 27))) return false;
	unsigned low, high;
	__asm__ volatile("xgetbv" : "=a"(low), "=d"(high) : "c"(0));
	__cpuid_count(7, 0, eax, ebx, ecx, edx);
	return SupportsAvx2(leaf1, ebx, (uint64_t(high) << 32) | low);
#else
	return false;
#endif
}

// Load only a named sibling of the module containing anchor. Never search the
// working directory, PATH or GGML's global backend paths. Accepted modules stay
// loaded for the process lifetime: contexts and backend threads may outlive UI.
class SiblingLibrary {
public:
	SiblingLibrary(const void *anchor, const char *name) {
#ifdef _WIN32
		HMODULE module = nullptr;
		if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
			| GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			reinterpret_cast<LPCWSTR>(anchor), &module)) return;
		std::wstring path(32768, L'\0');
		const auto size = GetModuleFileNameW(module, path.data(), DWORD(path.size()));
		if (!size || size >= path.size()) return;
		path.resize(size);
		const auto slash = path.find_last_of(L"\\/");
		if (slash == std::wstring::npos) return;
		path.resize(slash + 1);
		while (*name) path.push_back(wchar_t(*name++));
		_handle = LoadLibraryExW(path.c_str(), nullptr,
			LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
#else
		Dl_info info = {};
		if (!dladdr(anchor, &info) || !info.dli_fname) return;
		char resolved[PATH_MAX];
		if (!realpath(info.dli_fname, resolved)) return;
		auto path = std::string(resolved);
		const auto slash = path.find_last_of('/');
		if (slash == std::string::npos) return;
		path.resize(slash + 1);
		_handle = dlopen((path + name).c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
	}
	SiblingLibrary(const SiblingLibrary&) = delete;
	SiblingLibrary &operator=(const SiblingLibrary&) = delete;
	~SiblingLibrary() {
		if (!_handle) return;
#ifdef _WIN32
		FreeLibrary(_handle);
#else
		dlclose(_handle);
#endif
	}
	template <typename Function> Function resolve(const char *name) const {
		if (!_handle) return nullptr;
#ifdef _WIN32
		return reinterpret_cast<Function>(GetProcAddress(_handle, name));
#else
		return reinterpret_cast<Function>(dlsym(_handle, name));
#endif
	}
	void keepLoaded() { _handle = nullptr; }
private:
#ifdef _WIN32
	HMODULE _handle = nullptr;
#else
	void *_handle = nullptr;
#endif

};

} // namespace Unigram::Inference
