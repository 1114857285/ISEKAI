// Authoring only. Sample the same composition/palette as the title without
// duplicating choreography in the DCC. The file is a local Blender handoff.
#include "../Canvas.h"
#include <fstream>

int main() {
    using namespace isekai::dawn;
    try {
        check(CoInitializeEx(nullptr,COINIT_MULTITHREADED),"COM");
        const auto work = fs::canonical(".codex-work/gy31-dawn");
        if(work != fs::canonical(".") / ".codex-work" / "gy31-dawn" ||
           work.root_name() != L"D:" || !fs::exists("GY31/Company.ibf"))
            throw std::runtime_error("Run at the D: project root");
        auto dest = work / "relay-keys.bin";
        if (fs::exists(dest) && fs::is_symlink(dest)) throw std::runtime_error("Invalid destination");
        Company cast;
        cast.load("GY31/Company.ibf");
        std::ofstream data(dest,std::ios::binary);
        data.exceptions(std::ios::failbit|std::ios::badbit);
        auto save=[&](const auto& value){
            data.write(reinterpret_cast<const char*>(&value),sizeof(value));
        };
        constexpr uint32_t count = uint32_t(showcase*30+0.999f);
        save(std::array<uint32_t,4>{CompanyHeader{}.version,count,CostumeJoints,cast.pair.take.joints});
        for(uint32_t i=0;i<count;i++) {
            const float sec=entrance+float(i)/30;
            auto c=frameAt(sec);
            if(c.theatre<0)throw std::runtime_error("Missing director");
            Frame f{};
            compose(f,c,sec,1920,1200);
            cast.place(f);
            for(auto v:{f.eyeTime,f.right,f.up,f.forward,f.theatre,f.drift,
                        f.steel,f.nock,f.strike,f.palm,f.flare})save(v);
            save(f.bones);
        }
        data.close();
        printf("%u frames / %u pair / %u mage; floor %.3f\n",count,
               cast.pair.take.joints,cast.leap.take.joints,cast.floorOffset);
        CoUninitialize();
        return 0;
    }catch(std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
}
