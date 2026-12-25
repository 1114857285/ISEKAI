#include "Direct3D12.h"
#include "IsekaiVirtualGeometryStream.h"
#include "IsekaiVirtualGeometryFile.h"
#include "IsekaiVirtualGeometryGpuPool.h"
#include "IsekaiVirtualGeometryVisibility.h"
#include "IsekaiVirtualGeometryOpaqueWalls.h"

#include <chrono>
#include <future>
#include <set>
#include <variant>

namespace IsekaiVirtualGeometry {

namespace {
struct Opened {
    std::shared_ptr<GeometryArchiveFile> file;
    std::vector<std::uint32_t> hierarchy,maxCut;
    std::vector<OpaqueWall> opaqueWalls;
    bool leafOnly{};
};
struct ReadPageResult { PageReadTicket ticket; std::vector<std::uint8_t> verified; };
struct StreamWork {
    std::uint64_t asset{};
    std::future<std::variant<Opened,std::vector<ReadPageResult>>> result;
    std::vector<PageReadTicket> tickets; // lets the owner fail closed on a worker exception
};
struct Archive {
    StreamState state=StreamState::DirectoryPending;
    std::filesystem::path path;
    GeometryDigest digest{};
    std::uint32_t materials{},nextPinned{};
    bool allowFullyResident{};
    bool findOpaqueWalls{};
    bool leafOnly{};
    std::shared_ptr<GeometryArchiveFile> file;
    std::vector<std::uint32_t> hierarchy;
    std::vector<std::uint32_t> maxCut;
    std::vector<OpaqueWall> opaqueWalls;
    std::set<std::uint32_t> requests;
    std::vector<std::uint32_t> fineDemand;
    std::uint64_t demandSerial{},uploadsRecorded{};
};
}

struct GeometryStream::Impl {
    GeometryGpuPool pool;
    std::map<std::uint64_t,Archive> archives;
    StreamWork worker;
    std::vector<ReadPageResult> ready;
    std::uint64_t nextAsset{},servicedSerial{};
    std::uint32_t pinnedLimit{},pinnedTotal{},copiesPerFrame{},requestLimit{};
    bool indexedWork{};

    void Reject(std::uint64_t asset,Archive& a) {
        if (a.file) pinnedTotal-=a.file->Directory().pinnedPages;
        a.file.reset();a.hierarchy={};a.maxCut={};a.opaqueWalls={};a.requests.clear();a.fineDemand.clear();a.state=StreamState::Rejected;
        pool.RetireAsset(asset);
    }

    void Poll() {
        if (!worker.result.valid() || worker.result.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
        const auto asset=worker.asset;
        const auto it=archives.find(asset);
        if (it==archives.end()) {
            // The async function owns its file until it exits. Never let a
            // completion reconnect a retired archive to a GPU slot.
            worker={};
            return;
        }
        auto& archive=it->second;
        try {
            auto result=worker.result.get();
            if (std::holds_alternative<Opened>(result)) {
                auto opened=std::move(std::get<Opened>(result));
                auto file=std::move(opened.file);
                if (!file || file->Directory().pinnedPages>pinnedLimit-pinnedTotal ||
                    (!archive.allowFullyResident && file->Directory().pinnedPages==file->Directory().pages.size())) Reject(asset,archive);
                else {
                    pinnedTotal+=file->Directory().pinnedPages;
                    archive.file=std::move(file);archive.hierarchy=std::move(opened.hierarchy);
                    archive.maxCut=std::move(opened.maxCut);archive.state=StreamState::CoarsePending;
                    archive.leafOnly=opened.leafOnly;
                    archive.opaqueWalls=std::move(opened.opaqueWalls);
                }
            } else {
                ready=std::move(std::get<std::vector<ReadPageResult>>(result));
            }
        } catch (...) {
            for (auto ticket:worker.tickets) pool.CancelRead(ticket);
            Reject(asset,archive);
        }
        worker={};
    }

    void LaunchRead(std::uint64_t asset,Archive& a,std::vector<PageReadTicket> tickets) {
        if (tickets.empty()) return;
        try {
            worker.tickets=tickets;
            worker.result=std::async(std::launch::async,[file=a.file, requests=std::move(tickets)]()
                ->std::variant<Opened,std::vector<ReadPageResult>> {
                std::vector<ReadPageResult> out;
                out.reserve(requests.size());
                for (const auto& r:requests) {
                    ReadPageResult row{r,{}};
                    if (file->ReadPage(r.key.page,row.verified)!=GeometryPageError::None) row.verified.clear();
                    out.push_back(std::move(row));
                }
                return out;
            });
            worker.asset=asset;
        } catch (...) {
            // A failed worker launch must not strand pinned slots or advance
            // this asset to ready. Reject() also cancels any reserved tickets.
            Reject(asset,a);
            worker={};
        }
    }

    void Schedule() {
        if (worker.result.valid() || !ready.empty()) return;
        for (auto& [id,a]:archives) if (!a.file&&a.state==StreamState::DirectoryPending) {
            try {
                worker.result=std::async(std::launch::async,[path=a.path,digest=a.digest,materials=a.materials,indexed=indexedWork,findWalls=a.findOpaqueWalls]()
                    ->std::variant<Opened,std::vector<ReadPageResult>> {
                    auto file=std::make_shared<GeometryArchiveFile>();
                    Opened opened;
                    if (file->Open(path,digest,materials)==GeometryPageError::None && PackVisibilityGeometry(file->Directory(),opened.hierarchy,indexed)) {
                        const auto& d=file->Directory();
                        // One node replaces all descendants. Do not budget the sum
                        // of every LOD when no valid cut can ever emit that sum.
                        std::vector<std::uint32_t> largest(d.nodes.size());
                        opened.leafOnly=true;
                        for (std::size_t i=0;i<largest.size();++i) {
                            const auto& n=d.nodes[i];
                            opened.leafOnly&=!n.childCount||!n.blockCount;
                            std::uint32_t finer=0;
                            for (std::uint32_t c=0;c<n.childCount;++c) finer+=largest[d.children[n.firstChild+c]];
                            largest[i]=(std::max)(finer,n.blockCount);
                        }
                        opened.maxCut.resize(materials);
                        for (auto root:d.roots) opened.maxCut[d.nodes[root].material]+=largest[root];
                        if (findWalls&&opened.leafOnly) {
                            try { if (!BuildOpaqueWalls(*file,opened.opaqueWalls)) opened.opaqueWalls.clear(); }
                            catch (...) { opened.opaqueWalls.clear(); } // optional; safe ordinary clip
                        }
                        opened.file=std::move(file);
                    }
                    return opened;
                });
                worker.asset=id;
            } catch (...) { Reject(id,a); }
            return;
        }
        for (auto& [id,a]:archives) if (a.file) {
            const auto& d=a.file->Directory();
            if (a.nextPinned>=d.pinnedPages) continue;
            std::vector<PageReadTicket> tickets;
            for (;tickets.size()<copiesPerFrame && a.nextPinned<d.pinnedPages;++a.nextPinned) {
                auto ticket=pool.Reserve(id,d,a.nextPinned);
                if (!ticket) break; // do not skip an unfunded coarse page
                tickets.push_back(ticket);
            }
            if (!tickets.empty()) { LaunchRead(id,a,std::move(tickets));return; }
        }
        for (auto& [id,a]:archives) if (a.file&&a.state==StreamState::Ready&&(a.demandSerial||!a.requests.empty())) {
            std::vector<PageReadTicket> tickets;
            const auto& d=a.file->Directory();
            if (a.demandSerial) {
                if (!pool.CanAdmitUnprotectedPage()) continue; // retain the current covered cut
                for (const auto page:a.fineDemand) {
                    if (pool.Contains({id,page})) continue;
                    auto ticket=pool.Reserve(id,d,page);
                    if (!ticket) break; // budget/fence unavailable, not a request to cycle the live cut
                    tickets.push_back(ticket);
                    if (tickets.size()>=copiesPerFrame) break;
                }
            } else for (auto it=a.requests.begin();it!=a.requests.end()&&tickets.size()<copiesPerFrame;) {
                const auto page=*it;
                it=a.requests.erase(it);
                if (auto ticket=pool.Reserve(id,d,page)) tickets.push_back(ticket);
                // If already resident or there are no replaceable slots,
                // subsequent GPU feedback may request it again. Never wait.
            }
            if (!tickets.empty()) { LaunchRead(id,a,std::move(tickets));return; }
        }
    }
};

GeometryStream::GeometryStream():m(std::make_unique<Impl>()) {}
GeometryStream::~GeometryStream()=default;

bool GeometryStream::Create(std::uint64_t budget,std::uint32_t pinnedLimit,std::uint32_t copiesPerFrame,std::uint64_t indexBudget) {
    if (!copiesPerFrame||copiesPerFrame>64||pinnedLimit>=budget/GeometryPageBytes||!m->pool.Create(budget,pinnedLimit,indexBudget)) return false;
    m->indexedWork=indexBudget!=0;
    m->pinnedLimit=pinnedLimit;m->copiesPerFrame=copiesPerFrame;
    m->requestLimit=static_cast<std::uint32_t>(budget/GeometryPageBytes);
    return true;
}

std::uint64_t GeometryStream::OpenArchive(const wchar_t* path,const std::array<std::uint8_t,32>& digest,
    std::uint32_t materials,bool allowFullyResident,bool findOpaqueWalls) {
    if (!m->copiesPerFrame||!path||!*path||!PageDetail::ValidDigest(digest)||!materials||m->archives.size()>=64||
        m->nextAsset==std::numeric_limits<std::uint64_t>::max()) return 0;
    Archive a;
    a.path=path;a.digest=digest;a.materials=materials;a.allowFullyResident=allowFullyResident;
    a.findOpaqueWalls=findOpaqueWalls&&m->indexedWork&&allowFullyResident;
    if (a.path.extension()!=L".ivg") return 0;
    const auto id=++m->nextAsset;
    m->archives.emplace(id,std::move(a));
    return id;
}

void GeometryStream::Retire(std::uint64_t asset) {
    const auto it=m->archives.find(asset);
    if (it==m->archives.end()) return;
    m->Reject(asset,it->second);
    m->archives.erase(it);
}

StreamState GeometryStream::State(std::uint64_t asset) const {
    const auto it=m->archives.find(asset);
    return it==m->archives.end()?StreamState::Missing:it->second.state;
}

StreamHierarchy GeometryStream::Hierarchy(std::uint64_t asset) const {
    const auto it=m->archives.find(asset);
    if (it==m->archives.end()||it->second.hierarchy.empty()) return {};
    return {it->second.hierarchy.data(),it->second.hierarchy.size(),asset,it->second.materials,it->second.maxCut.data(),it->second.leafOnly,
        {it->second.opaqueWalls.data(),it->second.opaqueWalls.size()}};
}

void GeometryStream::RequestFine(std::uint64_t asset,const std::uint32_t* pages,std::size_t count) {
    const auto it=m->archives.find(asset);
    if (it==m->archives.end()||!it->second.file||!pages) return;
    auto& a=it->second;
    const auto& directory=a.file->Directory();
    count=(std::min)(count,static_cast<std::size_t>(m->requestLimit));
    for (std::size_t i=0;i<count&&a.requests.size()<m->requestLimit;++i)
        if (pages[i]>=directory.pinnedPages&&pages[i]<directory.pages.size()) a.requests.insert(pages[i]);
}

void GeometryStream::SetFineDemand(std::uint64_t asset,std::uint64_t recording,const std::uint32_t* pages,std::size_t count) {
    const auto it=m->archives.find(asset);
    if (it==m->archives.end()||!it->second.file||(!pages&&count)||recording<=it->second.demandSerial) return;
    auto& a=it->second;
    const auto& directory=a.file->Directory();
    if (count>directory.pages.size()||(count&&!std::is_sorted(pages,pages+count))) return;
    a.demandSerial=recording;
    a.fineDemand.clear();
    for (std::size_t i=0;i<count;++i)
        if (pages[i]>=directory.pinnedPages&&pages[i]<directory.pages.size()&&
            (a.fineDemand.empty()||a.fineDemand.back()!=pages[i])) a.fineDemand.push_back(pages[i]);
}

bool GeometryStream::Service(ID3D12GraphicsCommandList* cmd) {
    if (!cmd||!m->pool.BeginRecording(cmd)) return false;
    const auto serial=GetD3D12CommandRecordingSerial();
    if (m->servicedSerial==serial) return true;
    m->servicedSerial=serial;
    m->Poll();
    for (auto it=m->ready.begin();it!=m->ready.end();) {
        const auto asset=it->ticket.key.asset;
        const auto archive=m->archives.find(asset);
        if (archive==m->archives.end()||!archive->second.file) {it=m->ready.erase(it);continue;}
        auto& a=archive->second;
        if (a.demandSerial&&it->ticket.key.page>=a.file->Directory().pinnedPages&&
            !std::binary_search(a.fineDemand.begin(),a.fineDemand.end(),it->ticket.key.page)) {
            m->pool.CancelRead(it->ticket);it=m->ready.erase(it);continue;
        }
        if (it->verified.empty()) {
            // A corrupt fine page must not enter feedback/retry forever. Fall
            // back to the original asset for this archive generation.
            m->Reject(asset,a);
        } else if (!m->pool.RecordUpload(cmd,a.file->Directory(),it->ticket,it->verified)) {
            // Transient upload allocation pressure: retry a later frame.
            ++it;continue;
        } else ++a.uploadsRecorded;
        it=m->ready.erase(it);
    }
    for (const auto& [id,a]:m->archives) {
        if (a.demandSerial) m->pool.ProtectDemand(id,a.fineDemand);
        else for (const auto page:a.requests) m->pool.Touch({id,page});
    }
    m->Schedule();
    return true;
}

StreamFrameView GeometryStream::Snapshot(ID3D12GraphicsCommandList* cmd,std::uint64_t asset,bool countResidents) {
    const auto it=m->archives.find(asset);
    if (it==m->archives.end()||!it->second.file) return {};
    auto& a=it->second;
    if (a.nextPinned<a.file->Directory().pinnedPages) return {};
    const auto view=m->pool.Snapshot(cmd,asset,a.file->Directory(),countResidents);
    if (!view) return {};
    a.state=StreamState::Ready;
    return {view.storage,view.pageTable,view.pageCount,view.recording,asset,this,view.residentPages,view.pinnedPages,a.uploadsRecorded,view.blockOffsets};
}
}
