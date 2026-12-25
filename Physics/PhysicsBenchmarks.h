#pragma once
// AI_NAV_PHYSICS_BENCHMARKS
// Benchmark scenes. Each has a rational check (a number against a
// published reference) and a perceptual check (a question the player
// answers by watching). The project is a portfolio piece: a perceptual
// pass with a rational miss is recorded honestly, not hidden, and a
// failed attempt is still kept as evidence.
//
// Reference values come from PhysicsFormulas.h so the test and the game
// can never disagree about what "correct" means.
//
// AI_NAV_PHYSICS_EXTEND: add a scene by appending one row. Implement its
// scenario in Tests/PhysicsPileBench.cpp (or the solver's own bench) and
// report the measured value under the same id.

namespace Phys {

enum class Layer : unsigned char { Blocks, Granular, Structure, Fracture, Water, Render, Ai };
enum class Stage : unsigned char { Now, Phase2, Phase3, Phase4, Phase5 };

struct Benchmark {
    const char* id;          // Stable key used in bench output files.
    const char* title;       // Chinese title for reports.
    Layer layer;
    Stage measurableFrom;    // Earliest phase whose solver can run it.
    const char* metric;
    const char* reference;   // How the reference value is obtained.
    const char* source;
    const char* perceptual;  // Question for the player.
};

inline constexpr Benchmark kBenchmarks[] = {
    {"pile.step_time", "碎块堆单步耗时", Layer::Blocks, Stage::Now,
     "median and P95 ms per 1/120 s step, N boxes in one island",
     "baseline: current Jolt world; target: 60 FPS frame budget",
     "Docs/IsekaiSandbox/CrownCity/PERFORMANCE_CN.md livepile01",
     "主殿废墟堆上满蓄力重击，画面是否连续、碎块能否再次飞起？"},
    {"pile.repose", "休止角", Layer::Granular, Stage::Now,
     "slope angle of a pile poured from a point, degrees",
     "Granular::ReposeAngleDeg(material friction angle)",
     "dry granular mechanics; Material::frictionAngleDeg",
     "碎石堆的坡度看起来像真实的碎石堆吗？"},
    {"runout.hl", "崩塌体积与运动距离", Layer::Granular, Stage::Phase3,
     "H/L of the collapse front for volumes 1e3..1e7 m^3",
     "Runout::ApparentFriction(volume)",
     "Scheidegger 1973; Heim 1932",
     "山体崩塌时，体量越大是否冲得越远、越有压迫感？"},
    {"fragment.distribution", "块度分布", Layer::Fracture, Stage::Phase4,
     "x50 and uniformity of fragment sizes after one impact",
     "Fragmentation::MedianSize / PassingFraction",
     "Kuz-Ram (Cunningham 1983, 2005 review); Swebrec",
     "一发能量弹打碎宫殿后，大块和碎块的比例是否可信？"},
    {"beam.bend", "梁的弯曲与断裂", Layer::Structure, Stage::Phase4,
     "midspan deflection and failure load of a timber beam",
     "Beam::MidspanDeflection / LoadAtStress",
     "Euler-Bernoulli beam theory",
     "木梁是先弯再断，石梁是突然断开吗？"},
    {"water.dambreak", "溃坝", Layer::Water, Stage::Phase5,
     "front position and depth profile vs time",
     "DamBreak::Ritter(h0, x, t)",
     "Ritter 1892; UK EA 2D benchmark Test 6; Martin & Moyce 1952",
     "洪水冲进城市时，水头的速度和冲击感是否震撼？"},
    {"water.wall_load", "水冲墙体", Layer::Water, Stage::Phase5,
     "force on a wall vs depth and velocity",
     "FloodLoad::Drag / HydrostaticPerWidth",
     "FEMA P-2345 (2024), ASCE 7-22 Supplement 2",
     "水能不能真的把楼冲倒？"},
    {"render.ruins", "看废墟的渲染开销", Layer::Render, Stage::Now,
     "GPU ms per pass, ruins on screen vs off screen",
     "Tools/Capture-CrownFrameTiming.ps1 light vs heavy quarter",
     "PERFORMANCE_CN.md 2026-12-18 render diagnosis",
     "看着废墟转镜头时还流畅吗？"},
    {"ai.inference", "AI 推理耗时", Layer::Ai, Stage::Now,
     "ms per GNS step for N nodes on RTX 4060 Laptop; max error vs Python",
     "Tools/PhysicsAI reference outputs",
     "Sanchez-Gonzalez 2020 (GNS)",
     "画面外交给 AI 后，转回来时废墟是否自然？"},
};

} // namespace Phys
