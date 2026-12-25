#include "../../IsekaiRegionalSettlementContent.h"
#include "../../IsekaiRegionalSettlementPortals.h"
#include <iomanip>
#include <iostream>
#include <limits>

using namespace IsekaiRegionalSettlement;
int main() {
    std::cout << std::unitbuf;
    std::cout << std::setprecision(std::numeric_limits<float>::max_digits10);
    for(const auto& node:Locations) {
        NativeContent content;std::string error;
        if(!ReadNativeContent(node,content,error)){std::cerr<<node.node<<": "<<error<<"\n";return 1;}
        std::cout<<"node\t"<<node.node<<'\t'<<content.sha256<<'\t'<<content.parts.size()<<'\t'<<content.thresholds.size()<<"\n";
        for(const auto& p:content.parts) {
            std::cout<<"part\t"<<node.node<<'\t'<<p.id<<'\t'<<p.level<<'\t'<<p.room<<'\t'<<p.source<<'\t'<<p.role<<'\t'<<p.collider<<
                '\t'<<p.position.x<<'\t'<<p.position.y<<'\t'<<p.position.z<<'\t'<<p.size.x<<'\t'<<p.size.y<<'\t'<<p.size.z<<
                '\t'<<p.rotation.x<<'\t'<<p.rotation.y<<'\t'<<p.rotation.z<<"\n";
        }
    }
    const std::string sample=R"({"partId":"p-01","levelId":"l-ground","roomId":"r-test","sourceId":"r-test","semanticRole":"floor_slab","colliderRequested":true,"position":[0,0,0],"size":[4,1,4]})";
    const auto blob=[](const std::string& parts,const std::string& portals=""){return std::string("{\"valid\":true,\"error\":\"\",\"parts\":[")+parts+"],\"terrainPortals\":["+portals+"]}";};
    int negatives=0;
    for(const auto& invalid:{std::string("not JSON"),blob(""),blob(sample+","+sample),blob(sample.substr(0,sample.size()-1)+",\"rotationEulerRadians\":[0,0.4,0]}"),
        blob(sample.substr(0,sample.size()-1)+",\"rotation\":[0,1,0]}"),blob(sample,R"({"portalId":"p-x","roomId":"r-test","center":[0,0,0],"outwardNormal":[1,0,0],"width":3,"floorSupportPartIds":["absent"]})")}) {
        NativeContent content;std::string error;content.sha256="stale prior identity";
        if(DecodeNativeContent(invalid,content,error) || error.empty() || !content.parts.empty() || !content.sha256.empty()){std::cerr<<"negative accepted\n";return 2;}
        ++negatives;
    }
    std::cout<<"negative\t"<<negatives<<"\n";
    // This probes admission and file I/O only. No game, scene or fabricated
    // simulation. Negative lookup cases use the actual file reader, counted.
    int reads=0,cases=0;
    auto counted=[&](const Location& p,NativeContent& c,std::string& e){++reads;return ReadNativeContent(p,c,e);};
    auto deny=[&](const auto& reviews,const Location& p,int expectedReads,const char* expectedError){
        NativeContent c;c.sha256="prior";c.parts.emplace_back();
        std::string e="prior error";int before=reads;
        if(ReadReviewedGeometry(reviews,p,counted,c,e)!=nullptr || reads-before!=expectedReads ||
           !c.parts.empty() || !c.thresholds.empty() || !c.sha256.empty() || e!=expectedError)return false;
        ++cases;return true;
    };
    for(const auto& p:Locations) if(!deny(AcceptedMaps,p,0,""))return 3;
    const auto& first=Locations.front();
    const std::string wrongDigest(64,'0');
    Admission candidate{first.node,wrongDigest,"unit-only, not an admission",{},{}};
    if(!deny(std::array{candidate},Locations[1],0,""))return 4;
    if(!deny(std::array{candidate,candidate},first,0,""))return 5;
    auto missing=candidate;missing.hostReceipt={};if(!deny(std::array{missing},first,0,""))return 6;
    auto invalid=candidate;invalid.geometrySha256="not SHA";if(!deny(std::array{invalid},first,0,""))return 7;
    if(!deny(std::array{candidate},first,1,"reviewed geometry hash mismatch"))return 8;
    const auto copied=first;if(!deny(std::array{candidate},copied,0,""))return 9;
    NativeContent source;std::string e;if(!ReadNativeContent(first,source,e))return 10;
    auto noPortal=candidate;noPortal.geometrySha256=source.sha256;
    if(!deny(std::array{noPortal},first,1,"reviewed native entrance or structure missing"))return 11;
    std::cout<<"admission\t"<<cases<<'\t'<<reads<<"\n";
}
