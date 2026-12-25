#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include "IsekaiUeNaniteReferenceArchive.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>
#pragma comment(lib, "bcrypt.lib")

namespace N = IsekaiNanite;
namespace {
bool Sha1(N::Bytes bytes, N::Bytes compare)
{
    std::array<std::byte, 20> digest{};
    return compare.size() == digest.size()
        && BCryptHash(BCRYPT_SHA1_ALG_HANDLE, nullptr, 0,
            reinterpret_cast<PUCHAR>(const_cast<std::byte*>(bytes.data())),
            static_cast<ULONG>(bytes.size()), reinterpret_cast<PUCHAR>(digest.data()),
            static_cast<ULONG>(digest.size())) == 0
        && std::memcmp(digest.data(), compare.data(), digest.size()) == 0;
}
bool CopyDigest(std::vector<std::byte>& file)
{
    return BCryptHash(BCRYPT_SHA1_ALG_HANDLE, nullptr, 0,
        reinterpret_cast<PUCHAR>(file.data() + N::HeaderBytes),
        static_cast<ULONG>(file.size() - N::HeaderBytes),
        reinterpret_cast<PUCHAR>(file.data() + 36), 20) == 0;
}
void Put32(std::vector<std::byte>& file, std::size_t at, std::uint32_t v)
{
    for (int i = 0; i < 4; ++i) file[at+i] = static_cast<std::byte>((v >> (8*i)) & 255);
}
}

int wmain(int argc, wchar_t** argv)
{
    if (argc != 2) return 1;
    std::ifstream input(std::filesystem::path(argv[1]), std::ios::binary | std::ios::ate);
    const std::streamoff length = input.tellg();
    if (!input || length < static_cast<std::streamoff>(N::HeaderBytes)
        || length > static_cast<std::streamoff>(N::MaxArchiveBytes)) return 2;
    std::vector<std::byte> contents(static_cast<std::size_t>(length));
    if (!input.seekg(0).read(reinterpret_cast<char*>(contents.data()), length)) return 2;
    N::Archive arch;
    const auto verdict = N::ReadArchive(contents, arch, Sha1);
    if (verdict != N::Reject::None) {
        std::fprintf(stderr, "Cooked archive was rejected: %d\n", static_cast<int>(verdict));
        return 3;
    }
    const auto roots = arch.rootPages;
    const auto pages = arch.PageCount();
    const auto triangles = arch.inputTriangles;
    const auto hierarchy = arch.Get(N::Chunk::Hierarchy).size() / N::NodeStride;
    const auto streamedBytes = arch.Get(N::Chunk::Stream).size();
    const auto pageStart = static_cast<std::size_t>(arch.Get(N::Chunk::PageTable).data() - contents.data());
    for (std::uint32_t i = 0; i < arch.PageCount(); ++i)
        if (arch.PageBytes(i).size() != arch.ReadPage(i).bulkSize) return 4;
    const auto rejects = [&](N::Bytes bytes, N::Reject expected) {
        const auto result = N::ReadArchive(bytes, arch, Sha1);
        if (result != expected || arch.PageCount() != 0) {
            std::fprintf(stderr,"Unexpected reject code %d, wanted %d\n",
                static_cast<int>(result),static_cast<int>(expected));
            return false;
        }
        return true;
    };
    auto bad = contents;
    bad[0] ^= std::byte{1};
    if (!rejects(bad, N::Reject::Magic)) return 5;
    bad = contents;
    Put32(bad, 8, N::LayoutVersion + 1);
    if (!rejects(bad, N::Reject::Layout)) return 6;
    bad = contents;
    Put32(bad, 12, N::EngineChangelist + 1);
    if (!rejects(bad, N::Reject::EngineVersion)) return 7;
    bad = contents;
    bad.back() ^= std::byte{1};
    if (!rejects(bad, N::Reject::Digest)) return 8;
    if (!rejects(N::Bytes(contents).first(contents.size()-1), N::Reject::Size)) return 9;
    bad = contents;
    Put32(bad, pageStart, 1); // structurally invalid even with a rewritten digest
    if (!CopyDigest(bad) || !rejects(bad, N::Reject::PageRange)) return 10;
    bad = contents;
    Put32(bad, pageStart+12, UINT32_MAX);
    if (!CopyDigest(bad) || !rejects(bad, N::Reject::PageDependency)) return 11;
    std::printf("{\"triangles\":%u,\"hierarchyNodes\":%zu,\"rootPages\":%u,\"streamPages\":%u,\"streamedBytes\":%zu,\"negativeCases\":7}\n",
        triangles, hierarchy, roots, pages-roots, streamedBytes);
    return 0;
}
