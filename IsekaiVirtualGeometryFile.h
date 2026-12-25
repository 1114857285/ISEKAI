#pragma once

#include "IsekaiVirtualGeometryPages.h"
#include <filesystem>
#include <fstream>

namespace IsekaiVirtualGeometry {

// Disk range reader. Keep one reader on an I/O worker, never call ReadPage on
// the render thread. Only a directory and the requested page are read; the
// caller owns the validated bytes until an upload reservation retires.
class GeometryArchiveFile {
public:
    GeometryPageError Open(const std::filesystem::path& path,const GeometryDigest& source,std::uint32_t materials) {
        mDirectory={};
        mFile=std::ifstream(path,std::ios::binary|std::ios::ate);
        const auto fileBytes=mFile.tellg();
        if (!mFile||fileBytes<0) return RejectOpen(GeometryPageError::BadDirectory);
        std::array<std::uint8_t,PageDetail::HeaderBytes> header{};
        if (!ReadRange(0,header)) return RejectOpen(GeometryPageError::BadDirectory);
        std::uint32_t size=0;
        if (const auto result=GeometryDirectorySize(header,static_cast<std::uint64_t>(fileBytes),size);
            result!=GeometryPageError::None) return RejectOpen(result);
        std::vector<std::uint8_t> bytes(size);
        if (!ReadRange(0,bytes)) return RejectOpen(GeometryPageError::BadDirectory);
        const auto result=ReadGeometryDirectory(bytes,static_cast<std::uint64_t>(fileBytes),source,materials,mDirectory);
        return result==GeometryPageError::None?result:RejectOpen(result);
    }

    const GeometryDirectory& Directory() const noexcept { return mDirectory; }

    GeometryPageError ReadPage(std::uint32_t id,std::vector<std::uint8_t>& validated) {
        validated.clear();
        if (id>=mDirectory.pages.size()) return GeometryPageError::BadPage;
        const auto& e=mDirectory.pages[id];
        std::vector<std::uint8_t> raw(e.bytes);
        if (!ReadRange(e.offset,raw)) return GeometryPageError::BadPage;
        std::vector<GeometryBlockView> blocks;
        const auto result=ReadGeometryPage(mDirectory,id,raw,blocks);
        if (result==GeometryPageError::None) validated=std::move(raw);
        return result;
    }

private:
    bool ReadRange(std::uint64_t offset,std::span<std::uint8_t> range) {
        // A failed range must not poison all later reads from the same file.
        mFile.clear();
        return bool(mFile.seekg(static_cast<std::streamoff>(offset)).read(reinterpret_cast<char*>(range.data()),
            static_cast<std::streamsize>(range.size())));
    }

    GeometryPageError RejectOpen(GeometryPageError result) { mFile.close();return result; }
    std::ifstream mFile;
    GeometryDirectory mDirectory{};
};
}
