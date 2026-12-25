// Included only by the isolated authoring build. The ordinary binary never
// collects a pose or changes culling. One fixed, new output in the build dir.
namespace DawnAcquisition {
using namespace DawnSource;
struct Take {
    HANDLE stream=INVALID_HANDLE_VALUE;
    uint64_t visit=0,sequence=0;
    double clock=0;
    uint32_t samples=420;
    bool ended=false,city=false;
    HANDLE stage=INVALID_HANDLE_VALUE;
    std::vector<Actor> actors;
    std::vector<Part> parts;
    std::vector<Arrow> shots;
    std::vector<Contact> contacts;
    ~Take(){close();}
    void close(){
        if(stream!=INVALID_HANDLE_VALUE)CloseHandle(stream);
        stream=INVALID_HANDLE_VALUE;
        if(stage!=INVALID_HANDLE_VALUE)CloseHandle(stage);
        stage=INVALID_HANDLE_VALUE;
        ended=true;
    }
    void open(){
        if(GetEnvironmentFlag(L"DX12_ISEKAI_SESSION_SAVE",true)||
            GetEnvironmentFlag(L"DX12_ISEKAI_LEGION_GPU_VISUAL",false))return close();
        if(city){
            if(!GetEnvironmentFlag(L"DX12_ISEKAI_ARENA_AUTOMATION_INPUT_ONLY",false))return close();
            samples=15*20;
        } else if(!GetEnvironmentFlag(L"DX12_ISEKAI_ARCANE_BATTLEFIELD_AUTO_START",false)||
            GetEnvironmentInt(L"DX12_ISEKAI_ARCANE_BATTLEFIELD_PARTICIPANTS_PER_SIDE",0)!=500||
            GetEnvironmentFlag(L"DX12_AI_BRIDGE",true))return close();
        wchar_t imagePath[4096]{};
        auto size=GetModuleFileNameW(nullptr,imagePath,4096);
        if(size==0||size>=4096)return close();
        const auto dir=std::filesystem::path(imagePath).parent_path();
        const auto expected=std::filesystem::current_path()/L".codex-work"/L"gy31-dawn"/L"field";
        const auto executable=city?std::filesystem::current_path()/L"x64"/L"GY31CityReview":expected;
        if(_wcsicmp(dir.c_str(),executable.c_str())!=0||_wcsicmp(dir.root_name().c_str(),L"C:")==0)return close();
        for(auto path=expected;path!=dir.root_path();path=path.parent_path())
            if(GetFileAttributesW(path.c_str())&FILE_ATTRIBUTE_REPARSE_POINT)return close();
        stream=CreateFileW((expected/(city?L"city-v1.source":L"front-v3.source")).c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,
            FILE_ATTRIBUTE_NORMAL|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
        if(stream==INVALID_HANDLE_VALUE)return close();
        if(city){
            stage=CreateFileW((expected/L"city-v1.placements").c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,
                FILE_ATTRIBUTE_NORMAL|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
            if(stage==INVALID_HANDLE_VALUE)return close();
        }
        visit=gScenePhysics.visit;
    }
    bool active(){
        if(ended)return false;
        bool siege=IsCloudbreakCastleActive()&&gCloudbreakCastle.Phase()==IsekaiCastleBattle::VisitPhase::Fighting
            &&gCloudbreakTravel.siegeMap==IsekaiSiegeTestMaps::Map::City;
        if(!siege&&!IsBattlefieldLegionVisualActive())return false;
        if(visit&&siege!=city){close();return false;}
        city=siege;
        if(!visit)open();
        if(visit!=gScenePhysics.visit||clock>(city?63:56))close();
        return !ended;
    }
    void write(const void* src,size_t size){
        if(!size||ended)return;
        DWORD written=0;
        if(size>MAXDWORD||!WriteFile(stream,src,DWORD(size),&written,nullptr)||written!=size)close();
    }
    bool recording() const {return !ended && visit && clock>=(city?19.6:27.6);}
    void locations(float seconds){
        RenderScene view;
        if(auto* layer=gCloudbreakCastle.ActiveStaticLayer())layer->Submit(view);
        SubmitCloudbreakSupplementalVisuals(view);
        std::vector<SetPiece> places;
        for(const auto& item:view.GetSubmissions()){
            if(!item.visible)continue;
            auto& p=item.primitive;
            SetPiece piece{item.worldTransform,p.baseColor,p.size,uint32_t(p.kind),item.instanceKey};
            if(item.kind==RenderObjectKind::GltfPreview){
                piece.shape=UINT32_MAX;
                auto* slot=FindEditorGltfModelSlotByAsset(item.asset);
                if(slot&&slot->sourcePath.size()<std::size(piece.source))
                    wcscpy_s(piece.source,slot->sourcePath.c_str());
                else swprintf_s(piece.source,L"#%u:%hs",item.asset.id,item.debugName?item.debugName:"unknown");
            } else if(item.kind!=RenderObjectKind::PrimitiveMesh||!p.visible)continue;
            places.push_back(piece);
        }
        uint32_t count=uint32_t(places.size());
        std::swap(stage,stream);
        write(&seconds,sizeof(seconds));write(&count,sizeof(count));
        write(places.data(),places.size()*sizeof(SetPiece));
        std::swap(stage,stream);
    }
    void record(){
        if(!active()||clock*15.<samples)return;
        const auto& battle=gIsekaiRoamingEncounterRuntime;
        if(!city&&(battle.activeAllies.size()!=500||battle.activeEnemies.size()!=500))return close();
        Sample header;
        header.seconds=float(clock);
        actors.clear();parts.clear();shots.clear();contacts.clear();
        auto roster=[&](const auto& units){
            auto before=actors.size();
            for(auto handle:units){
                const auto* p=gGameWorld.GetTransform(handle);
                const auto* stats=gGameWorld.GetCombatStats(handle);
                const auto* tactic=gGameWorld.GetBattlefieldTactic(handle);
                if(p)actors.push_back({handle.id,tactic?uint32_t(tactic->role):0u,p->position,stats?stats->health:0.f});
            }
            return uint32_t(actors.size()-before);
        };
        if(city){
            const auto& cast=gCloudbreakCastle.Actors().Actors();
            if(roster(cast)!=IsekaiCastleBattle::kRosterSize)return close();
            header.allies=uint32_t(IsekaiCastleBattle::kAttackerCount);
            header.enemies=uint32_t(IsekaiCastleBattle::kDefenderCount);
            if(samples%15==0)locations(header.seconds);
        } else {
            header.allies=roster(battle.activeAllies);
            header.enemies=roster(battle.activeEnemies);
        }
        for(const auto& item:gBattlefieldVoxelRigInstances)
            parts.push_back({item.entityId,item.partId,uint32_t(item.kind),item.color,item.world,
                item.materialFlags,item.roughness,item.metallic,item.surfaceStain});
        for(auto entity:gGameWorld.QueryProjectileEntities()){
            const auto* m=gGameWorld.GetProjectile(entity);
            const auto* p=gGameWorld.GetTransform(entity);
            if(m&&p)shots.push_back({entity.id,m->owner.id,uint32_t(m->kind),p->position,m->velocity,m->visualScale});
        }
        for(const auto& e:gGameWorld.GetCombatPresentationEventsAfter(sequence)){
            sequence=(std::max)(sequence,e.sequence);
            using Event=EcsCombatPresentationEventKind;
            if(e.kind==Event::Hit||e.kind==Event::HeavyHit||e.kind==Event::Death||
                e.kind==Event::ProjectileImpact||e.kind==Event::ShieldContact)
                contacts.push_back({e.actor.id,e.target.id,uint32_t(e.kind),e.position,e.direction,e.value,e.effectRadius});
        }
        header.parts=uint32_t(parts.size());
        header.shots=uint32_t(shots.size());
        header.contacts=uint32_t(contacts.size());
        write(&header,sizeof(header));
        write(actors.data(),actors.size()*sizeof(Actor));
        write(parts.data(),parts.size()*sizeof(Part));
        write(shots.data(),shots.size()*sizeof(Arrow));
        write(contacts.data(),contacts.size()*sizeof(Contact));
        if(samples%30==0)std::printf("[Dawn.Take] visit=%llu sec=%.3f sides=%u/%u parts=%u flights=%u contacts=%u written=%d\n",
            static_cast<unsigned long long>(visit),clock,header.allies,header.enemies,header.parts,header.shots,header.contacts,!ended);
        ++samples;
    }
};
static Take take;
} // namespace DawnAcquisition
