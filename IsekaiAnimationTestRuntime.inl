// Isekai's isolated asset lane. A session owns either CubeRig or one approved target skin.
namespace IsekaiAnimationTest {
constexpr double kStepSeconds = 1.0 / 60.0;
constexpr uint64_t kMaxTick = 360;
constexpr const char* kScene = "Isekai.CubeRigAnimationTest";
using Bone = CubeRigV2BattlefieldNode;
constexpr const char* kBoneNames[] = {
    "Hips", "Spine", "Chest", "Neck", "Head",
    "LeftClavicle", "LeftShoulder", "LeftElbow", "LeftWrist",
    "RightClavicle", "RightShoulder", "RightElbow", "RightWrist",
    "LeftHip", "LeftKnee", "LeftAnkle", "LeftFoot",
    "RightHip", "RightKnee", "RightAnkle", "RightFoot", "WeaponGrip", "ShieldGrip"
};
constexpr int kBoneParents[] = {
    -1, 0, 1, 2, 3, 2, 5, 6, 7, 2, 9, 10, 11, 0, 13, 14, 15, 0, 17, 18, 19, 12, 8
};
static_assert(std::size(kBoneNames) == static_cast<size_t>(Bone::Count));
static_assert(std::size(kBoneParents) == std::size(kBoneNames));
struct Draw {
    CubeRigV2BattlefieldPose pose;
    std::vector<std::pair<std::string,DirectX::XMFLOAT4X4>> authoredJoints;
    std::vector<std::pair<uint32_t,DirectX::XMFLOAT4X4>> authoredEquipment;
    DirectX::XMFLOAT4X4 root{}, cameraView{};
    DirectX::XMFLOAT3 eye{}, target{};
    uint64_t frame = 0, partHash = 0;
    size_t parts = 0, bones = 0;
    size_t skinMatrices = 0;
    bool authoredSubmitted = false;
};
struct State {
    EcsEntity actor{};
    std::filesystem::path requestPath, statusPath;
    std::ofstream trace;
    std::string scope, failure, command;
    const char* reason = "";
    const char* caseId = "walk";
    const char* view = "left";
    const char* phase = "starting";
    uint64_t epoch = 0, tick = 0, sequence = 0, limit = kMaxTick;
    uint64_t present = 0, presentQpc = 0, frequency = 0, statusAt = 0, startupAt = 0;
    const char* startupPresentIssue = "native_present_callback_missing";
    double elapsed = 0.0;
    float sample = 0.f, duration = 0.f, speed = 1.f;
    const char* clipPath = "", *sourceFbx = "", *clipName = "";
    CubeRigV2BattlefieldPose pose{};
    CubeRigNearDigits digits{};
    DirectX::XMFLOAT3 actorPosition{}, cameraTarget{};
    Draw draw{};
    bool grounded = false, accepted = false, overlay = false, tracing = false, closed = false;
    bool running = false, step = false, stopping = false;
};
static State s;

struct AssetCase {
    const char* name;
    const char* clip;
    bool nia;
    bool loop;
    uint32_t equipment = 0; // Older sword/shield and Nia cases keep their original gear.
    bool tnt = false;
};
namespace Weapon {
constexpr auto Spear = isekai::character::longhaft::PatrolSpearBit;
constexpr auto Staff = isekai::character::longhaft::MoonStaffBit;
constexpr auto FreeSword = 1u | isekai::character::closearms::FordSwordBit;
constexpr auto Knife = isekai::character::closearms::MainKnifeBit;
constexpr auto DualKnife = Knife | isekai::character::closearms::OffKnifeBit;
constexpr auto Axe = isekai::character::closearms::TrailAxeBit;
constexpr auto GreatSword = isekai::character::heavyarms::GreatSwordCode;
constexpr auto Halberd = isekai::character::heavyarms::HalberdCode;
constexpr auto Maul = isekai::character::heavyarms::WarMaulCode;
constexpr auto Crossbow = isekai::character::compactarms::CrossbowCode;
constexpr auto Focus = isekai::character::compactarms::FocusCode;
constexpr auto Bow = 4u;
}
static constexpr AssetCase kAuthoredCases[]{
    {"hero-idle","SwordShieldIdle",false,true},
    {"hero-walk","SwordShieldWalk",false,true},
    {"hero-run","SwordShieldRun",false,true},
    {"hero-guard","SwordShieldGuard",false,false},
    {"hero-sword-light","SwordShieldLight",false,false},
    {"hero-sword-light2","SwordShieldLight2",false,false},
    {"hero-sword-heavy","SwordShieldHeavy",false,false},
    {"hero-shield-shove","SwordShieldShove",false,false},
    {"hero-sword-thrust","SwordShieldThrust",false,false},
    {"hero-pair-ready","SwordShieldPairReady",false,false},
    {"hero-hit","SwordShieldHit",false,false},
    {"hero-dodge","SwordShieldDodge",false,false},
    {"nia-idle","BowIdle",true,true},
    {"nia-draw","BowDraw",true,false},
    {"nia-release","BowRelease",true,false},
    {"nia-aim-walk","BowAimWalk",true,true},
    {"nia-overdraw","BowOverdraw",true,false},
    {"nia-hit","BowHit",true,false},
    {"nia-run","BowRun",true,true},
    {"tnt-idle","TntIdle",false,true,0,true},
    {"tnt-walk","TntWalk",false,true,0,true},
    {"tnt-run","TntRun",false,true,0,true},
    {"tnt-cast","TntCast",false,false,0,true},
    {"tnt-hit","TntHit",false,false,0,true},
    {"tnt-turn","TntTurn",false,true,0,true},
#define ISEKAI_WEAPON_CASE(name,clip,gear,loop) {name,clip,false,loop,Weapon::gear},
#include "IsekaiAnimationTestWeaponCases.inc"
#undef ISEKAI_WEAPON_CASE
};
static const AssetCase* FindAuthoredCase(std::string_view name) {
    for (const auto& c : kAuthoredCases) if (name==c.name) return &c;
    return nullptr;
}
static const AssetCase* AuthoredCase() { return FindAuthoredCase(s.caseId); }
static const char* RigId() {
    if (const auto* c=AuthoredCase()) return c->tnt ? "isekai-gltf-tnt" : c->nia ? "isekai-gltf-nia" : "isekai-gltf-wayfarer";
    return "isekai-cuberig-v2";
}
static const char* ActorName() {
    if (const auto* c=AuthoredCase()) return c->tnt ? "TntPractice.Mage" : c->nia ? "Nia.Rainpaw.ApprovedSkin" : "Player.Wayfarer.ApprovedSkin";
    return "Player.Sandbox.CubeRig";
}

static bool Enabled() {
    static const bool enabled = GetEnvironmentFlag(L"DX12_AI_ANIMATION_TEST", false);
    return enabled;
}

static uint64_t Now() {
    LARGE_INTEGER time{};
    QueryPerformanceCounter(&time);
    return time.QuadPart;
}

static bool WindowVisible() {
    DWORD owner = 0;
    return gMainWindowHwnd && IsWindowVisible(gMainWindowHwnd) && !IsIconic(gMainWindowHwnd) &&
        GetWindowThreadProcessId(gMainWindowHwnd, &owner) && owner == GetCurrentProcessId();
}

static bool Current() {
    return WindowVisible() && s.frequency && s.presentQpc && Now() - s.presentQpc <= s.frequency;
}

static const char* Overlay() { return s.overlay ? "bones" : "none"; }

static void Status(bool force = false) {
    if (s.statusPath.empty()) return;
    const auto now = Now();
    if (!force && now - s.statusAt < s.frequency / 15) return;
    const auto temporary = s.statusPath.wstring() + L".tmp";
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out << "{\"schema\":\"ai.native.animation_test.status.v1\",\"scopeId\":\"" << s.scope
        << "\",\"presentFrameId\":" << s.present << ",\"presentQpc\":" << s.presentQpc
        << ",\"qpcFrequency\":" << s.frequency << ",\"sequence\":" << s.sequence
        << ",\"command\":\"" << s.command << "\",\"accepted\":" << (s.accepted ? "true" : "false")
        << ",\"reason\":\"" << s.reason << "\",\"firstFailure\":\"" << s.failure
        << "\",\"mode\":\"asset\",\"caseId\":\"" << s.caseId << "\",\"speed\":" << s.speed
        << ",\"rigId\":\"" << RigId() << '"'
        << ",\"view\":\"" << s.view << "\",\"overlay\":\"" << Overlay()
        << "\",\"tick\":" << s.tick << ",\"epoch\":" << s.epoch
        << ",\"targetId\":0,\"actorId\":" << s.actor.id
        << ",\"clean\":" << (s.overlay ? "false" : "true")
        << ",\"phase\":\"" << s.phase << "\",\"sessionClosed\":" << (s.closed ? "true" : "false")
        << ",\"temporaryEntityCount\":" << gGameWorld.GetAliveEntityCount()
        << ",\"stopAtTick\":" << s.limit << "}\n";
    out.close();
    if (out && MoveFileExW(temporary.c_str(), s.statusPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        s.statusAt = now;
}

static std::ostringstream Row(const char* kind) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.precision(9);
    out << "{\"kind\":\"" << kind << "\",\"sessionId\":\"" << s.scope << "\",\"epoch\":" << s.epoch;
    return out;
}

static void Fail(const char* reason);

static bool Append(std::ostringstream out) {
    if (!s.trace) return false;
    s.trace << out.str() << "}\n";
    s.trace.flush();
    if (s.trace) return true;
    Fail("trace_write_failed");
    return false;
}

static void Fail(const char* reason) {
    const bool first = s.failure.empty();
    if (first) s.failure = reason;
    s.running = s.step = false;
    s.phase = "failed";
    if (first && s.tracing && s.trace) {
        auto row = Row("diagnostic");
        row << ",\"tick\":" << s.tick << ",\"firstFailure\":\"" << reason << '"';
        Append(std::move(row));
    }
    if (first) {
        std::printf("[IsekaiAnimationTest] first failure: %s\n", reason);
        std::fflush(stdout);
    }
    Status(true);
}

static void AppendVector(std::ostream& out, const DirectX::XMFLOAT3& point) {
    out << '[' << point.x << ',' << point.y << ',' << point.z << ']';
}

static void AppendMatrix(std::ostream& out, const DirectX::XMFLOAT4X4& matrix) {
    out << '[';
    for (size_t r = 0; r < 4; ++r)
        for (size_t c = 0; c < 4; ++c) {
            if (r || c) out << ',';
            out << matrix.m[r][c];
        }
    out << ']';
}

static void AppendJoints(std::ostream& out, const CubeRigV2BattlefieldPose& pose) {
    out << '{';
    bool first = true;
    for (size_t i = 0; i < std::size(kBoneNames); ++i) {
        if (!pose.nodes[i].valid) continue;
        if (!first) out << ',';
        first = false;
        const auto& matrix = pose.nodes[i].modelMatrix;
        out << '"' << kBoneNames[i] << "\":";
        AppendVector(out, {matrix._41, matrix._42, matrix._43});
    }
    out << '}';
}

static bool Sample() {
    if (const auto* c=AuthoredCase()) {
        s.sample=static_cast<float>(s.tick*kStepSeconds);
        s.clipName=c->clip;
        return true;
    }
    const bool run = std::string_view(s.caseId) == "run";
    if (!SampleIsekaiAmbientLocomotionClip(run, s.tick * kStepSeconds, s.pose, s.digits,
            s.sample, s.duration, s.clipName, s.clipPath, s.sourceFbx)) {
        Fail("native_cube_rig_sample_unavailable");
        return false;
    }
    return true;
}

static void StepSnapshot() {
    if (!Sample()) return;
    auto row = Row("step");
    row << ",\"tick\":" << s.tick << ",\"fixedDt\":" << kStepSeconds
        << ",\"simTime\":" << s.tick * kStepSeconds
        << ",\"initializedSnapshot\":" << (s.tick ? "false" : "true")
        << ",\"actorId\":" << s.actor.id << ",\"targetId\":null,\"health\":null"
        << ",\"clipHint\":\"" << s.caseId << "\",\"clipStateTime\":" << s.sample
        << ",\"actorPosition\":";
    AppendVector(row, s.actorPosition);
    row << ",\"grounded\":" << (s.grounded ? "true" : "false")
        << ",\"groundY\":0,\"turnYaw\":0,\"blendWeight\":1";
    Append(std::move(row));
}

static void CaseHeader(bool reset) {
    auto row = Row(reset ? "reset" : "session");
    if (!reset) {
        row << ",\"schema\":\"ai.native.animation_test.v1\",\"processId\":" << GetCurrentProcessId()
            << ",\"rigId\":\"" << RigId() << "\",\"tickHz\":60,\"qpcFrequency\":" << s.frequency;
    }
    row << ",\"mode\":\"asset\",\"caseId\":\"" << s.caseId << "\",\"actorId\":" << s.actor.id
        << ",\"actorGeneration\":" << s.actor.generation << ",\"targetId\":null,\"actorName\":\"" << ActorName() << '"';
    Append(std::move(row));
}

static bool Select(std::string_view name) {
    if (name == "walk") s.caseId = "walk";
    else if (name == "run") s.caseId = "run";
    else if (const auto* c=FindAuthoredCase(name)) s.caseId=c->name;
    else return false;
    return true;
}

static void Initialize(const GameplayTestLevelAssets& assets) {
    LARGE_INTEGER freq{};
    QueryPerformanceFrequency(&freq);
    s.frequency = freq.QuadPart;
    s.scope = "isekai_animation_test_" + std::to_string(GetCurrentProcessId()) + "_" + std::to_string(Now());
    const std::filesystem::path tracePath = GetEnvironmentPath(L"DX12_AI_ANIMATION_TEST_TRACE");
    s.requestPath = GetEnvironmentPath(L"DX12_AI_ANIMATION_TEST_REQUEST");
    s.statusPath = GetEnvironmentPath(L"DX12_AI_ANIMATION_TEST_STATUS");
    if (!tracePath.is_absolute() || !s.requestPath.is_absolute() || !s.statusPath.is_absolute() ||
        tracePath.parent_path() != s.requestPath.parent_path() || tracePath.parent_path() != s.statusPath.parent_path() ||
        tracePath == s.requestPath || tracePath == s.statusPath || s.requestPath == s.statusPath ||
        std::filesystem::exists(tracePath)) {
        Fail("invalid_session_paths");
        return;
    }
    const auto selected = GetEnvironmentPath(L"DX12_AI_ANIMATION_TEST_CASE");
    std::string caseName;
    for (const auto character : selected) {
        if (character > 127u) { Fail("invalid_animation_case"); return; }
        caseName.push_back(static_cast<char>(character));
    }
    if (!caseName.empty() && !Select(caseName)) {
        Fail("invalid_animation_case");
        return;
    }

    GameplayTestLevelDesc stage;
    stage.name = kScene;
    stage.voxelSandboxPlayer = true;
    stage.spawnNpc = stage.spawnGirlDisplay = stage.spawnDefaultTrainingActors = false;
    stage.spawnDefaultGeometry = stage.spawnVerticalSliceGeometry = stage.spawnLevelFlow = false;
    GameplayLevelPrimitiveDesc floor;
    floor.name = "CubeRigStage.Floor";
    floor.position = {0.f, -.12f, 0.f};
    floor.scale = {12.f, .24f, 12.f};
    floor.color = {.28f, .34f, .38f, 1.f};
    floor.colliderRole = PhysicsColliderRole::Ground;
    stage.primitives.push_back(floor);
    for (int i = -5; i <= 5; ++i) {
        for (bool alongX : {false, true}) {
            GameplayLevelPrimitiveDesc mark;
            mark.name = "CubeRigStage.MeterMarks";
            // The strips cross at different heights, avoiding coplanar faces.
            const float m = static_cast<float>(i);
            mark.position = alongX ? DirectX::XMFLOAT3{0.f, .003f, m} : DirectX::XMFLOAT3{m, .001f, 0.f};
            mark.scale = alongX ? DirectX::XMFLOAT3{11.f, .002f, .017f} : DirectX::XMFLOAT3{.017f, .002f, 11.f};
            mark.color = i ? DirectX::XMFLOAT4{.37f,.43f,.46f,1.f} : DirectX::XMFLOAT4{.51f,.63f,.65f,1.f};
            mark.hasCollider = false;
            stage.primitives.push_back(mark);
        }
    }
    const auto spawned = SpawnGameplayTestLevel(gGameWorld, assets, stage);
    s.actor = gGameplayPlayerEntity = spawned.player;
    const auto* transform = gGameWorld.GetTransform(s.actor);
    const auto* grounding = gGameWorld.GetGrounding(s.actor);
    if (!transform) { Fail("native_cube_rig_player_transform_unavailable"); return; }
    if (!grounding) { Fail("native_cube_rig_player_grounding_unavailable"); return; }
    // The normal prefab receives its authored body after origin selection.
    // Bind the same real human repair-shop body without loading a profile/save.
    ApplyIsekaiPlayerOriginVisual(s.actor, "repair_shop_tinkerer", EcsVoxelSpecies::Human);
    if (!gGameWorld.GetBattlefieldVoxelVisual(s.actor)) {
        Fail("native_cube_rig_player_visual_unavailable");
        return;
    }
    s.actorPosition = transform->position;
    s.grounded = grounding->grounded;
    s.trace.open(tracePath, std::ios::out | std::ios::binary);
    if (!s.trace) {
        Fail("trace_open_failed");
        return;
    }
    s.tracing = true;
    s.startupAt = Now();
    s.phase = "paused";
    CaseHeader(false);
    StepSnapshot();
    Status(true);
}

static void Control() {
    if (!s.tracing || s.stopping) return;
    if (!s.present && s.failure.empty() && Now() - s.startupAt > 10 * s.frequency) {
        Fail(s.startupPresentIssue);
    }
    if ((s.running || s.step) && !Current()) Fail("visible_present_expired");
    std::ifstream input(s.requestPath, std::ios::binary);
    char line[256]{};
    if (!input.getline(line, sizeof(line)) || input.eof() || input.peek() != EOF) return;
    std::istringstream fields(line);
    std::string number, command, argument;
    if (!std::getline(fields, number, '\t') || !std::getline(fields, command, '\t')) return;
    std::getline(fields, argument);
    if (!argument.empty() && argument.back() == '\r') argument.pop_back();
    if (number.empty() || number.size() > 17 || number.find_first_not_of("0123456789") != std::string::npos ||
        command.empty() || command.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != std::string::npos ||
        argument.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-") != std::string::npos ||
        std::stoull(number) != s.sequence + 1) return;
    ++s.sequence;
    s.command = command;
    s.accepted = false;
    s.reason = "unsupported_command_or_argument";
    if (command == "status" && argument.empty()) s.accepted = true;
    else if (command == "stop" && argument.empty()) {
        s.accepted = s.stopping = true;
        s.running = s.step = false;
        s.phase = "stopping";
    } else if (!s.failure.empty()) s.reason = "session_inactive";
    else if (!Current()) s.reason = "visible_present_unavailable";
    else if (command == "pause" && argument.empty()) {
        s.running = s.step = false;
        s.elapsed = 0.0;
        s.phase = "paused";
        s.accepted = true;
    } else if ((command == "reset" && argument.empty()) || command == "prepare") {
        if (s.running || s.step) s.reason = "pause_required";
        else if (command == "prepare") {
            const auto* current=AuthoredCase();
            const auto* next=FindAuthoredCase(argument);
            if ((current || next) && (!current || !next || current->nia!=next->nia || current->tnt!=next->tnt))
                s.reason="fresh_session_required_for_rig";
            else if (Select(argument)) s.accepted=true;
        } else {
            s.accepted=true;
        }
        if (s.accepted) {
            ++s.epoch;
            s.tick = 0;
            s.elapsed = 0.0;
            s.limit = kMaxTick;
            CaseHeader(true);
            StepSnapshot();
            s.accepted = s.failure.empty();
        }
    } else if ((command == "step" || command == "play") && argument.empty()) {
        if (s.tick >= kMaxTick) s.reason = "reset_required";
        else if (s.running || s.step) s.reason = "pause_required";
        else {
            s.limit = kMaxTick;
            s.running = command == "play";
            s.step = command == "step";
            s.phase = s.running ? "playing" : "paused";
            s.accepted = true;
        }
    } else if (command == "advance" && !argument.empty() && argument.size() <= 3 &&
        argument.find_first_not_of("0123456789") == std::string::npos) {
        const auto goal = std::stoull(argument);
        if (s.running || s.step) s.reason = "pause_required";
        else if (goal <= s.tick || goal > kMaxTick) s.reason = "advance_target_out_of_range";
        else {
            s.limit = goal;
            s.running = s.accepted = true;
            s.phase = "playing";
        }
    } else if (command == "view") {
        for (const char* view : {"front", "back", "left", "right"})
            if (argument == view) { s.view = view; s.accepted = true; break; }
    } else if (command == "overlay" && (argument == "bones" || argument == "none")) {
        s.overlay = argument == "bones";
        s.accepted = true;
    } else if (command == "speed" && (argument == "1" || argument == "0.25")) {
        s.speed = argument == "1" ? 1.f : .25f;
        s.accepted = true;
    }
    if (s.accepted) s.reason = "";
    auto row = Row("control");
    row << ",\"tick\":" << s.tick << ",\"sequence\":" << s.sequence << ",\"command\":\""
        << command << "\",\"argument\":\"" << argument << "\",\"accepted\":" << (s.accepted ? "true" : "false")
        << ",\"reason\":\"" << s.reason << '"';
    Append(std::move(row));
    Status(true);
    if (s.stopping && gMainWindowHwnd) PostMessageW(gMainWindowHwnd, WM_CLOSE, 0, 0);
}

static void Tick(double wallSeconds) {
    if (!s.tracing || !s.failure.empty() || s.stopping || (!s.running && !s.step)) return;
    if (!Current()) { Fail("visible_present_expired"); return; }
    s.elapsed += s.step ? kStepSeconds : (std::min)(wallSeconds, .10) * s.speed;
    bool advanced = false;
    while (s.elapsed + 1e-8 >= kStepSeconds && s.tick < s.limit && (s.running || s.step)) {
        advanced = true;
        s.elapsed = (std::max)(0.0, s.elapsed - kStepSeconds);
        ++s.tick;
        StepSnapshot();
        s.step = false;
        if (s.tick == s.limit) {
            s.running = false;
            s.elapsed = 0.0;
            s.phase = "paused";
        }
    }
    if (advanced) Status(true);
}

static void ApplyCamera() {
    using namespace DirectX;
    const std::string_view view(s.view);
    XMVECTOR direction = XMVectorSet(0.f, -.10f, view == "front" ? -1.f : 1.f, 0.f);
    if (view == "left" || view == "right")
        direction = XMVectorSet(view == "left" ? 1.f : -1.f, -.10f, 0.f, 0.f);
    s.cameraTarget = {.0f, .95f, .0f};
    gMainCamera.Update(XMLoadFloat3(&s.cameraTarget), 3.7f, XMVector3Normalize(direction));
    s.draw = {};
}

static bool Owns(EcsEntity actor) {
    return Enabled() && s.tracing && !AuthoredCase() && s.pose.valid &&
        actor.id == s.actor.id && actor.generation == s.actor.generation;
}

static bool AssetPreview(EcsEntity actor, bool& nia, const char*& clip, float& seconds, float& window, bool& loop) {
    const auto* c=AuthoredCase();
    if (!Enabled() || !s.tracing || !c || !actor.IsValid() ||
        actor.id!=s.actor.id || actor.generation!=s.actor.generation) return false;
    nia=c->nia;
    clip=c->clip;
    seconds=static_cast<float>(s.tick*kStepSeconds);
    window=0.f;
    // Leave the last source key inspectable instead of silently replacing it
    // with the first key of the next cycle when the bench reaches 100%.
    loop=c->loop && seconds < s.duration - 1.e-6f;
    return true;
}

static void ObservePose(uint64_t frame, DirectX::FXMMATRIX root, const CubeRigV2BattlefieldPose& display) {
    s.draw.frame = frame;
    s.draw.pose = display;
    DirectX::XMStoreFloat4x4(&s.draw.root, root);
    DirectX::XMStoreFloat4x4(&s.draw.cameraView, gMainCamera.mViewMatrix);
    DirectX::XMStoreFloat3(&s.draw.eye, gMainCamera.mPosition);
    s.draw.target = s.cameraTarget;
}

static void HashWitness(const void* data, size_t size) {
    if (!s.draw.partHash) s.draw.partHash=14695981039346656037ull;
    for (size_t i=0;i<size;++i) {
        s.draw.partHash ^= static_cast<const unsigned char*>(data)[i];
        s.draw.partHash *= 1099511628211ull;
    }
}

static void ObserveAuthoredPose(uint64_t frame, DirectX::FXMMATRIX root, const char* clip,
    float sampleTime, float duration,
    const std::vector<std::pair<std::string,DirectX::XMFLOAT4X4>>& joints) {
    const auto* c=AuthoredCase();
    if (!c || !s.tracing || !clip || std::string_view(clip)!=c->clip ||
        !(duration>0.f) || !std::isfinite(duration) || !std::isfinite(sampleTime) ||
        joints.size()!=(c->tnt ? 41u : c->nia ? 32u : 29u)) return;
    for (const auto& [name,matrix] : joints) {
        const auto m=DirectX::XMLoadFloat4x4(&matrix);
        if (name.empty() || name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_")!=std::string::npos ||
            DirectX::XMMatrixIsNaN(m) || DirectX::XMMatrixIsInfinite(m)) return;
    }
    s.draw.frame=frame;
    s.draw.authoredJoints=joints;
    s.draw.authoredSubmitted=true;
    s.clipName=c->clip;
    s.sample=sampleTime;
    s.duration=duration;
    DirectX::XMStoreFloat4x4(&s.draw.root,root);
    DirectX::XMStoreFloat4x4(&s.draw.cameraView,gMainCamera.mViewMatrix);
    DirectX::XMStoreFloat3(&s.draw.eye,gMainCamera.mPosition);
    s.draw.target=s.cameraTarget;
    for (const auto& [name,matrix] : joints) {
        HashWitness(name.data(),name.size());
        HashWitness(&matrix,sizeof(matrix));
    }
}

static void ObserveDraw(const PrimitiveDirectInstanceDesc* instances, size_t count) {
    if (!s.draw.frame) return;
    for (size_t i = 0; i < count; ++i) {
        const auto& part = instances[i];
        if (part.entityId != s.actor.id) continue;
        ++s.draw.parts;
        if (s.draw.authoredSubmitted) s.draw.authoredEquipment.emplace_back(part.partId,part.world);
        HashWitness(&part.partId,sizeof(part.partId));
        HashWitness(&part.world,sizeof(part.world));
    }
}

static void ObserveGltfEquipment(uint64_t frame, uint32_t id, const DirectX::XMFLOAT4X4& world) {
    if (!s.draw.authoredSubmitted || s.draw.frame != frame) return;
    ++s.draw.parts;
    s.draw.authoredEquipment.emplace_back(id,world);
    HashWitness(&id,sizeof(id));
    HashWitness(&world,sizeof(world));
}

static void ObserveUnarmedSkin(uint64_t frame, const std::vector<std::vector<DirectX::XMFLOAT4X4>>& skin) {
    const auto* c=AuthoredCase();
    if (!c || !c->tnt || !s.draw.authoredSubmitted || frame!=s.draw.frame ||
        skin.size()!=1 || skin.front().size()!=s.draw.authoredJoints.size()) return;
    for (const auto& matrix:skin.front()) {
        const auto m=DirectX::XMLoadFloat4x4(&matrix);
        if (DirectX::XMMatrixIsNaN(m) || DirectX::XMMatrixIsInfinite(m)) return;
        HashWitness(&matrix,sizeof(matrix));
    }
    s.draw.skinMatrices=skin.front().size();
}
static bool HasSubmittedParts() {
    const auto* c=AuthoredCase();
    return c && c->tnt ? s.draw.skinMatrices==41 && s.draw.parts==0 && s.draw.authoredEquipment.empty() : s.draw.parts>0;
}

static void DrawSkeleton() {
    if (!s.overlay || !s.draw.frame) return;
    using namespace DirectX;
    if (s.draw.authoredSubmitted) {
        static constexpr const char* links[][2] = {
            {"Root","Hips"},{"Hips","Spine"},{"Spine","Chest"},{"Chest","Neck"},{"Neck","Head"},
            {"Chest","LeftClavicle"},{"LeftClavicle","LeftShoulder"},{"LeftShoulder","LeftElbow"},
            {"LeftElbow","LeftWrist"},{"LeftWrist","LeftHandSocket"},
            {"Chest","RightClavicle"},{"RightClavicle","RightShoulder"},{"RightShoulder","RightElbow"},
            {"RightElbow","RightWrist"},{"RightWrist","RightHandSocket"},
            {"Hips","LeftHip"},{"LeftHip","LeftKnee"},{"LeftKnee","LeftAnkle"},{"LeftAnkle","LeftFootSocket"},
            {"Hips","RightHip"},{"RightHip","RightKnee"},{"RightKnee","RightAnkle"},{"RightAnkle","RightFootSocket"},
            {"Hips","Tail01"},{"Tail01","Tail02"},{"Tail02","Tail03"},
            {"Head","LeftCurl1"},{"LeftCurl1","LeftCurl2"},{"LeftCurl2","LeftCurl3"},{"LeftCurl3","LeftCurl4"},
            {"Head","RightCurl1"},{"RightCurl1","RightCurl2"},{"RightCurl2","RightCurl3"},{"RightCurl3","RightCurl4"},
            {"Head","LeftDrop"},{"Head","RightDrop"},{"Hips","Skirt"},{"Chest","BackSocket"}
        };
        const auto joint=[&](const char* name)->const XMFLOAT4X4* {
            for (const auto& [n,m] : s.draw.authoredJoints) if (n==name) return &m;
            return nullptr;
        };
        const auto worldPoint=[&](const XMFLOAT4X4& m) {
            XMFLOAT3 p{};
            XMStoreFloat3(&p,XMVector3TransformCoord(XMVectorSet(m._41,m._42,m._43,1.f),XMLoadFloat4x4(&s.draw.root)));
            return p;
        };
        for (const auto& pair : links) {
            const auto* a=joint(pair[0]);
            const auto* b=joint(pair[1]);
            if (!a || !b) continue;
            gDebugDrawSystem.DrawLine(worldPoint(*a),worldPoint(*b),{.15f,.98f,.90f,1.f},DebugDrawCategory::Animation,
                DebugDrawDepthMode::XRay,s.actor.id);
        }
        return;
    }
    auto worldPoint = [](size_t index) {
        const auto& matrix = s.draw.pose.nodes[index].modelMatrix;
        XMFLOAT3 point;
        XMStoreFloat3(&point, XMVector3TransformCoord(XMVectorSet(matrix._41, matrix._42, matrix._43, 1.f),
            XMLoadFloat4x4(&s.draw.root)));
        return point;
    };
    // Grip sockets are reported numerically. The visible overlay is the 21-joint body.
    for (size_t i = 1; i < static_cast<size_t>(Bone::WeaponGrip); ++i) {
        const auto p = static_cast<size_t>(kBoneParents[i]);
        if (!s.draw.pose.nodes[p].valid || !s.draw.pose.nodes[i].valid) continue;
        const DirectX::XMFLOAT4 color = i >= 13 && i <= 16 || i >= 5 && i <= 8
            ? XMFLOAT4{.15f,.98f,.90f,1.f} : XMFLOAT4{1.f,.54f,.12f,1.f};
        gDebugDrawSystem.DrawLine(worldPoint(p), worldPoint(i), color, DebugDrawCategory::Animation,
            DebugDrawDepthMode::XRay, s.actor.id);
    }
}

static std::string Source(uint64_t frame) {
    if (!Enabled() || s.draw.frame != frame || !HasSubmittedParts() ||
        (AuthoredCase() && !s.draw.authoredSubmitted)) return {};
    std::ostringstream row;
    row << "{\"schema\":\"ai.native.animation_test_source_frame.v1\",\"scene\":\"" << kScene
        << "\",\"sessionId\":\"" << s.scope << "\",\"frameId\":" << frame << ",\"epoch\":" << s.epoch
        << ",\"tick\":" << s.tick << ",\"view\":\"" << s.view << "\",\"actorId\":" << s.actor.id
        << ",\"overlay\":\"" << Overlay() << "\",\"rigId\":\"" << RigId()
        << "\",\"poseHash\":\"" << s.draw.partHash << "\"}";
    return row.str();
}

static void Present(bool rendered, uint64_t frame) {
    if (!Enabled() || !s.tracing || s.stopping) return;
    if (!rendered || !WindowVisible()) {
        s.startupPresentIssue = rendered ? "native_present_window_not_visible" : "native_swapchain_present_unconfirmed";
        if (s.running || s.step) Fail("visible_present_lost");
        return;
    }
    if (s.draw.frame != frame || !HasSubmittedParts() || (s.overlay && !s.draw.bones)
        || (AuthoredCase() && !s.draw.authoredSubmitted)) {
        if (!s.present && s.draw.authoredSubmitted && AuthoredCase() && AuthoredCase()->tnt && !HasSubmittedParts()) {
            static bool emitted=false;
            if (!emitted) {
                std::printf("[TntSkinWitness] actor=%u matrices=%zu joints=%zu parts=%zu ids=",s.actor.id,
                    s.draw.skinMatrices,s.draw.authoredJoints.size(),s.draw.parts);
                for (const auto& p:s.draw.authoredEquipment) std::printf("%u,",p.first);
                std::printf("\n");
                std::fflush(stdout);
                emitted=true;
            }
        }
        if (AuthoredCase()) s.startupPresentIssue = !s.draw.authoredSubmitted || s.draw.frame!=frame
            ? "native_authored_skin_submission_missing" : !HasSubmittedParts()
            ? (AuthoredCase()->tnt ? "native_authored_unarmed_palette_mismatch" : "native_authored_equipment_submission_missing")
            : "native_authored_skeleton_submission_missing";
        else s.startupPresentIssue = s.draw.frame != frame ? "native_cube_rig_pose_witness_missing"
            : !s.draw.parts ? "native_cube_rig_instance_submission_missing" : "native_cube_rig_skeleton_submission_missing";
        if (s.present) Fail(s.startupPresentIssue);
        return;
    }
    s.present = frame;
    s.presentQpc = Now();
    auto row = Row("present");
    row << ",\"frameId\":" << frame << ",\"tick\":" << s.tick << ",\"qpc\":" << s.presentQpc
        << ",\"view\":\"" << s.view << "\",\"clean\":" << (s.overlay ? "false" : "true")
        << ",\"overlay\":\"" << Overlay() << "\",\"clipId\":\"" << s.clipName << "\",\"clipName\":\""
        << s.clipName << "\",\"clipDuration\":" << s.duration << ",\"clipSampleTime\":" << s.sample
        << ",\"paletteHash\":\"" << s.draw.partHash << '"';
    if (s.draw.authoredSubmitted)
        row << ",\"authoredSkinPose\":{\"rigId\":\"" << RigId()
            << "\",\"sampleSeconds\":" << s.sample
            << ",\"space\":\"target_gltf_model_meters\",\"submittedEquipmentParts\":" << s.draw.parts
            << ",\"unarmedSkinMatrices\":" << s.draw.skinMatrices
            << ",\"skeletonLines\":" << s.draw.bones << ",\"rootMatrix\":";
    else row << ",\"cubeRigPose\":{\"clipPath\":\"" << s.clipPath
            << "\",\"sourceFbx\":\"" << s.sourceFbx << "\",\"sampleSeconds\":" << s.sample
            << ",\"space\":\"root_local_model_meters_horizontal_root_removed\",\"submittedMatrices\":" << s.draw.parts
            << ",\"skeletonLines\":" << s.draw.bones << ",\"rootMatrix\":";
    AppendMatrix(row, s.draw.root);
    row << ",\"cameraView\":";
    AppendMatrix(row, s.draw.cameraView);
    row << ",\"cameraEye\":";
    AppendVector(row, s.draw.eye);
    row << ",\"cameraTarget\":";
    AppendVector(row, s.draw.target);
    if (s.draw.authoredSubmitted) {
        row << ",\"submittedJointMatrices\":{";
        bool first=true;
        for (const auto& [name,matrix] : s.draw.authoredJoints) {
            if (!first) row << ',';
            row << '"' << name << "\":";
            AppendMatrix(row,matrix);
            first=false;
        }
        row << "},\"equipmentWorldMatrices\":[";
        first=true;
        for (const auto& [id,matrix] : s.draw.authoredEquipment) {
            if (!first) row << ',';
            row << "{\"partId\":" << id << ",\"world\":";
            AppendMatrix(row,matrix);
            row << '}';
            first=false;
        }
        row << ']';
    } else {
        row << ",\"rawJoints\":";
        AppendJoints(row,s.pose);
        row << ",\"displayJoints\":";
        AppendJoints(row,s.draw.pose);
    }
    row << '}';
    Append(std::move(row));
    Status();
    if (frame % 15 == 0 && gMainWindowHwnd) {
        std::wostringstream title;
        const std::string_view caseName(s.caseId);
        title << L"Isekai  |  Animation Test  |  " << std::wstring(caseName.begin(),caseName.end())
            << L"  |  60 Hz step " << s.tick
            << L"  |  " << (s.failure.empty() ? (s.running ? L"Playing" : L"Paused") : L"Observation stopped")
            << L"  |  " << (s.overlay ? L"Skeleton" : L"Clean view");
        SetWindowTextW(gMainWindowHwnd, title.str().c_str());
    }
}

static void Seal() {
    if (!Enabled() || !s.tracing || s.closed) return;
    s.closed = true;
    s.phase = "stopped";
    auto row = Row("stopped");
    const char* reason = !s.failure.empty() ? s.failure.c_str() : s.stopping ? "requested_stop" : "window_closed";
    row << ",\"tick\":" << s.tick << ",\"reason\":\"" << reason
        << "\",\"sessionClosed\":true,\"temporaryEntityCount\":" << gGameWorld.GetAliveEntityCount()
        << ",\"physicsBodyCount\":" << gPhysicsWorld.GetStats().bodies;
    Append(std::move(row));
    s.trace.close();
    Status(true);
}
} // namespace IsekaiAnimationTest

