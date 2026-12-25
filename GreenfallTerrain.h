#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string_view>
struct PhysicsTerrainDesc;
struct ID3D12GraphicsCommandList;
struct TerrainRendererLightingResources;
struct ForwardRenderTargetLayout;
struct RenderFrameContext;
struct ShadowRenderContext;
namespace DirectX { struct XMFLOAT3; }
class TerrainRenderer;
namespace GreenfallTerrain {
	inline constexpr uint64_t OwnerKey = 0x4752464c54524e31ull; // GRFLTRN1
	inline constexpr uint64_t StreetOwnerKey = 0x4752464c44425231ull; // GRFLDBR1
	inline constexpr uint64_t WholeTownOwnerKey = 0x4752464c44425232ull; // GRFLDBR2
	inline constexpr float StreetSeamX = 465.375f;
	struct DrawStats { std::size_t drawCalls = 0, drawnIndexCount = 0; };
	bool Prepare(ID3D12GraphicsCommandList*, const TerrainRendererLightingResources&, const ForwardRenderTargetLayout&);
	bool PrepareStreet(ID3D12GraphicsCommandList*, const TerrainRendererLightingResources&, const ForwardRenderTargetLayout&,
		const std::filesystem::path& pinnedPath, std::string_view pinnedSha256);
	void EnablePreparedStreet(bool enabled);
	bool PrepareWholeTown(ID3D12GraphicsCommandList*, const TerrainRendererLightingResources&, const ForwardRenderTargetLayout&,
		const std::filesystem::path& root, const std::filesystem::path& relativeTerrainPath, std::string_view pinnedSha256);
	void EnablePreparedWholeTown(bool enabled);
	bool WholeTownActive();
	bool Ready();
	bool SampleWorldHeight(float worldX, float worldZ, float& outY);
	// Authored arrivals specify foot positions; never start underneath the
	// receiving surface. Keep locations above it (decks, stairs, etc.) intact.
	bool RaiseArrivalToSurface(DirectX::XMFLOAT3& position);
	const PhysicsTerrainDesc* PhysicsSurface(); // nullptr until CPU and GPU preparations both succeeded
	const PhysicsTerrainDesc* PhysicsSurfaceAt(float worldX, float worldZ);
	const char* SourceSha256();
	const char* SourceSha256At(float worldX, float worldZ);
	// Both colour and shadow draw the same complementary cells independently
	// of the player position. Tile selection below is not a render decision.
	DrawStats Draw(const RenderFrameContext&);
	std::size_t DrawShadow(const ShadowRenderContext&);
	TerrainRenderer& Renderer();
	// Null for the legacy two-tile layout; no single renderer owns that draw.
	TerrainRenderer* SingleDrawRenderer();
	TerrainRenderer& RendererAt(float worldX, float worldZ);
	void Release();
}
