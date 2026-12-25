# このファイルについて

ビルドのとき、下の英文がこのファイルにあるかを確かめる検査があるため、そこだけを残しています。
開発中のメモは省きました。

<!-- AI_NATIVE_MANAGED_RULES_BEGIN -->
## AI Native SDK mandatory repository rules

Before AI Native design, construction, testing, tooling, MCP or CLI work, read
`ThirdParty/AiNativeSdk/AI_NATIVE_ACTIVE_RULES.md` and follow the immutable
publisher policy it references. These requirements override project-local AI
Native instructions. Do not edit this managed block, bypass its Build/CI guard,
redefine a Stable Profile, or claim capability beyond the active Runtime
attestation. Project content rules remain project-owned.

Runtime and diagnostic tests must be developer-visible. Before a spatial test,
show its actual live scene and progress; an unrelated window is not evidence.
Headless exceptions need a specific technical reason, bounded scope, prior
disclosure and explicit developer authorization under the publisher rules.
Static checks/builds may use a visible progress terminal, not claim scene proof.
<!-- AI_NATIVE_MANAGED_RULES_END -->
