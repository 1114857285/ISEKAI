#include "../../IsekaiVirtualGeometryAssetCatalog.h"

#include <chrono>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using IsekaiIvgAssetCatalog::Resolve;

namespace {
class TestFiles {
public:
	~TestFiles() {
		// Exact paths created by this executable only. Never recurse or follow a link.
		for (auto it = mOwned.rbegin(); it != mOwned.rend(); ++it) {
			std::error_code ec;
			fs::remove(*it, ec);
		}
	}
	bool Directory(const fs::path& path) {
		std::error_code ec;
		if (!fs::create_directory(path, ec) || ec) return false;
		mOwned.push_back(path);
		return true;
	}
	bool File(const fs::path& path) {
		if (fs::exists(path)) return false;
		std::ofstream out(path, std::ios::binary | std::ios::trunc);
		if (!out) return false;
		mOwned.push_back(path);
		out.put('\0');
		return !!out;
	}
	bool Link(const fs::path& target, const fs::path& path, bool directory) {
		std::error_code ec;
		if (directory) fs::create_directory_symlink(target, path, ec);
		else fs::create_symlink(target, path, ec);
		if (ec) return false;
		mOwned.push_back(path);
		return true;
	}
private:
	std::vector<fs::path> mOwned;
};
}

// Run from the real project's root, or pass that absolute root explicitly.
// All test files are temporary children of its existing .codex-work directory.
int main(int argc, char** argv) {
	std::error_code ec;
	const auto host = argc > 1 ? fs::path(argv[1]) : fs::current_path(ec);
	const auto parent = IsekaiIvgAssetCatalog::Detail::CanonicalPlain(host / ".codex-work", fs::file_type::directory);
	if (ec || parent.empty()) {
		std::cerr << "Existing non-C project .codex-work is required.\n";
		return 2;
	}
	TestFiles owned;
	const auto timestamp = std::chrono::steady_clock::now().time_since_epoch().count();
	const auto root = parent / ("ivg-catalog-test-" + std::to_string(timestamp));
	const auto res = root / "Res";
	const auto work = root / ".codex-work";
	const auto staged = work / "ivt";
	const auto source = res / "structures" / "wall.glb";
	const auto archive = staged / "structures" / "wall.ivg";
	const auto altSource = res / "props" / "wall.glb";
	const auto wrong = root / ".codex-work-old";
	if (!owned.Directory(root) || !owned.Directory(res) || !owned.Directory(work) || !owned.Directory(staged) ||
		!owned.Directory(source.parent_path()) || !owned.Directory(archive.parent_path()) || !owned.Directory(altSource.parent_path()) ||
		!owned.Directory(wrong) || !owned.Directory(wrong / "structures") ||
		!owned.File(source) || !owned.File(archive) || !owned.File(altSource) || !owned.File(wrong / "structures" / "wall.ivg") ||
		!owned.File(res / "structures" / "wall.obj") || !owned.File(root / "wall.glb")) {
		std::cerr << "Could not form unique fixtures.\n";
		return 2;
	}
	int checks = 0, failures = 0;
	const auto check = [&](bool result, const char* label) {
		++checks;
		if (!result) { ++failures; std::cerr << "FAIL " << label << '\n'; }
	};
	const auto resolves = [&](const fs::path& catalog, const fs::path& asset) {
		const auto path = Resolve(root, catalog, asset);
		std::error_code same;
		return !path.empty() && fs::equivalent(path, archive, same) && !same;
	};
	check(resolves(staged, source), "absolute natural key");
	check(resolves(".codex-work/ivt", "Res/structures/wall.glb"), "relative natural key");
	check(resolves(".codex-work/ivt/", "./Res/structures/wall.glb"), "relative dot and trailing slash");
	check(Resolve(root, staged, altSource).empty(), "same basename is not same asset");
	check(Resolve(root, staged, "Res/structures/absent.glb").empty(), "absent source");
	check(Resolve(root, "", source).empty(), "no auto-discovery");
	check(Resolve(root, work / "missing", source).empty(), "absent staging directory");
	check(Resolve(root, wrong, source).empty(), "staging prefix sibling");
	check(Resolve(root, res, source).empty(), "not an output in Res");
	check(Resolve(root, work, source).empty(), "dedicated catalog directory required");
	check(Resolve(root, archive, source).empty(), "catalog must be a directory");
	check(Resolve(root, staged, root / "wall.glb").empty(), "source must be in original Res");
	check(Resolve(root, staged, "Res/structures/wall.obj").empty(), "source extension");
	check(Resolve(root, staged, "Res/../wall.glb").empty(), "reject parent traversal");
	check(Resolve(root / "missing", staged, source).empty(), "invalid project root");
	check(Resolve(host, staged, source).empty(), "paths do not belong to selected project");
#ifdef _WIN32
	check(Resolve(root, staged, L"C:\\Windows\\example.glb").empty(), "no C: source");
	check(Resolve(root, L"D:relative", source).empty(), "no drive-relative staging");
	check(Resolve(root, staged, L"Res/structures/wall.glb:example").empty(), "no alternate streams");
#endif
	int linkCases = 0;
	if (owned.Link(source, res / "structures" / "linked.glb", false)) {
		if (!owned.File(staged / "structures" / "linked.ivg")) return 2;
		check(Resolve(root, staged, res / "structures" / "linked.glb").empty(), "reject source reparse even within Res");
		++linkCases;
	}
	if (owned.Link(staged, work / "alias", true)) {
		check(Resolve(root, work / "alias", source).empty(), "reject catalog reparse even within staging");
		++linkCases;
	}
	if (owned.Directory(staged / "props") && owned.Link(archive, staged / "props" / "wall.ivg", false)) {
		check(Resolve(root, staged, altSource).empty(), "reject archive reparse even within catalog");
		++linkCases;
	}
	std::cout << "IVG catalog path checks " << checks - failures << '/' << checks << ", reparse fixtures " << linkCases << "/3\n";
	return failures ? 1 : 0;
}
