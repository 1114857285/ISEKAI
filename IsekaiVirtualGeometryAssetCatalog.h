#pragma once

#include <filesystem>
#include <limits>
#include <system_error>

#ifdef _WIN32
#include <Windows.h>
#endif

namespace IsekaiIvgAssetCatalog {
namespace Detail {
namespace Fs = std::filesystem;
using Path = Fs::path;

inline bool EqualComponent(const Path& a, const Path& b) noexcept {
#ifdef _WIN32
	const auto& lhs = a.native();
	const auto& rhs = b.native();
	const auto maxLength = static_cast<std::size_t>((std::numeric_limits<int>::max)());
	if (lhs.empty() || rhs.empty()) return lhs.empty() && rhs.empty();
	return lhs.size() <= maxLength && rhs.size() <= maxLength &&
		CompareStringOrdinal(lhs.data(), static_cast<int>(lhs.size()), rhs.data(), static_cast<int>(rhs.size()), TRUE) == CSTR_EQUAL;
#else
	return a == b;
#endif
}

inline bool ValidAbsolute(const Path& path) {
	if (!path.is_absolute()) return false;
#ifdef _WIN32
	const auto drive = path.root_name().native();
	// The staged catalog belongs to a local, explicitly named project drive.
	// Do not accept a device/UNC namespace or the C: drive.
	if (drive.size() != 2 || drive[1] != L':' || drive[0] == L'C' || drive[0] == L'c' ||
		!((drive[0] >= L'A' && drive[0] <= L'Z') || (drive[0] >= L'a' && drive[0] <= L'z'))) return false;
#endif
	return true;
}

inline Path AbsoluteInput(const Path& base, const Path& path) {
	if (path.empty() || path.native().find(Path::value_type{}) != Path::string_type::npos ||
		(!path.is_absolute() && (path.has_root_name() || path.has_root_directory()))) return {};
	for (const auto& part : path.relative_path()) {
		if (part == "..") return {};
#ifdef _WIN32
		const auto& component = part.native();
		// Win32 can resolve trailing dot/space aliases and NTFS stream names
		// differently from the path lexer's view of the containment boundary.
		if (!component.empty() && part != "." &&
			(component.back() == L'.' || component.back() == L' ' || component.find(L':') != Path::string_type::npos)) return {};
#endif
	}
	auto result = (path.is_absolute() ? path : base / path).lexically_normal();
	if (result != result.root_path() && !result.has_filename()) result = result.parent_path();
	return ValidAbsolute(result) ? result : Path{};
}

// Use path components, not string prefixes. The optional filesystem identity
// check also rejects a case-distinct sibling on case-sensitive Windows dirs.
inline Path RelativeUnder(const Path& path, const Path& parent, bool verifyIdentity) {
	auto it = path.begin();
	Path matched;
	for (const auto& part : parent) {
		if (it == path.end() || !EqualComponent(*it, part)) return {};
		matched /= *it++;
	}
	if (it == path.end()) return {};
	if (verifyIdentity) {
		std::error_code ec;
		if (!Fs::equivalent(matched, parent, ec) || ec) return {};
	}
	Path relative;
	for (; it != path.end(); ++it) relative /= *it;
	return relative;
}

inline bool IsPlainPath(const Path& absolute, Fs::file_type lastType) {
	if (!ValidAbsolute(absolute)) return false;
	std::error_code ec;
	Path prefix = absolute.root_path();
	const auto simple = [&](const Path& path, Fs::file_type expected) {
		if (Fs::symlink_status(path, ec).type() != expected || ec) return false;
#ifdef _WIN32
		const auto attributes = GetFileAttributesW(path.c_str());
		if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
#endif
		return true;
	};
	const Path tail = absolute.relative_path();
	if (!simple(prefix, tail.empty() ? lastType : Fs::file_type::directory)) return false;
	for (auto it = tail.begin(); it != tail.end();) {
		prefix /= *it++;
		if (!simple(prefix, it == tail.end() ? lastType : Fs::file_type::directory)) return false;
	}
	return true;
}

inline Path CanonicalPlain(const Path& path, Fs::file_type type) {
	std::error_code ec;
	if (!IsPlainPath(path, type)) return {};
	const auto canonical = Fs::canonical(path, ec);
	if (ec || !ValidAbsolute(canonical) || !EqualComponent(path.root_name(), canonical.root_name()) ||
		!IsPlainPath(canonical, type)) return {};
	return canonical;
}
} // namespace Detail

// Explicit catalog selection only. Archive format, source SHA and material
// compatibility are verified by the renderer, not by path selection.
inline std::filesystem::path Resolve(const std::filesystem::path& projectRoot,
	const std::filesystem::path& configuredCatalog, const std::filesystem::path& source) {
	using namespace Detail;
	try {
		const auto rootInput = AbsoluteInput({}, projectRoot);
		const auto root = CanonicalPlain(rootInput, Fs::file_type::directory);
		if (root.empty()) return {};
		const auto resInput = rootInput / "Res";
		const auto stageInput = rootInput / ".codex-work";
		const auto sourceInput = AbsoluteInput(rootInput, source);
		const auto catalogInput = AbsoluteInput(rootInput, configuredCatalog);
		if (RelativeUnder(sourceInput, resInput, false).empty() ||
			RelativeUnder(catalogInput, stageInput, false).empty() || !EqualComponent(sourceInput.extension(), ".glb")) return {};
		const auto res = CanonicalPlain(root / "Res", Fs::file_type::directory);
		const auto stage = CanonicalPlain(root / ".codex-work", Fs::file_type::directory);
		const auto original = CanonicalPlain(sourceInput, Fs::file_type::regular);
		const auto catalog = CanonicalPlain(catalogInput, Fs::file_type::directory);
		if (res.empty() || stage.empty() || original.empty() || catalog.empty() ||
			!EqualComponent(original.extension(), ".glb") || RelativeUnder(catalog, stage, true).empty()) return {};
		auto relative = RelativeUnder(original, res, true);
		if (relative.empty()) return {};
		relative.replace_extension(".ivg");
		const auto archive = CanonicalPlain(catalog / relative, Fs::file_type::regular);
		if (archive.empty() || RelativeUnder(archive, catalog, true).empty() || !EqualComponent(archive.extension(), ".ivg")) return {};
		return archive;
	} catch (const Fs::filesystem_error&) {
		return {};
	}
}
} // namespace IsekaiIvgAssetCatalog
