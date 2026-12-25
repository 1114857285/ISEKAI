#pragma once

#include <DirectXMath.h>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

struct AiCompoundPrimitiveMaterial {
	std::string slotId;
	std::string paletteEntryId;
	std::string semanticMaterial;
	DirectX::XMFLOAT4 baseColor = { 1.0f, 1.0f, 1.0f, 1.0f };
	float roughness = 1.0f;
	float metallic = 0.0f;
	bool themeOverrideApplied = false;
};

struct AiCompoundPrimitivePart {
	std::string partId;
	std::string localTransformSpace;
	std::string logicalParentPartId;
	std::string primitiveKind;
	DirectX::XMFLOAT3 localPosition = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 localRotationQuaternion = { 0.0f, 0.0f, 0.0f, 1.0f };
	DirectX::XMFLOAT3 localScale = { 1.0f, 1.0f, 1.0f };
	std::string materialSlot;
	std::string semanticRole;
	std::string collisionPolicy;
	std::string interactionRole;
};

struct AiCompoundPrimitiveSocket {
	std::string socketId;
	std::string localTransformSpace;
	std::string logicalParentPartId;
	std::string semanticRole;
	DirectX::XMFLOAT3 localPosition = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 localRotationQuaternion = { 0.0f, 0.0f, 0.0f, 1.0f };
	DirectX::XMFLOAT3 localScale = { 1.0f, 1.0f, 1.0f };
	std::vector<std::string> compatibilityTags;
};

struct AiCompoundPrimitiveAsset {
	std::string assetId;
	std::string assetVersion;
	std::vector<std::string> functionalRoles;
	DirectX::XMFLOAT3 rootBoundsCenter = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 rootBoundsExtents = { 0.0f, 0.0f, 0.0f };
	std::uint32_t supportFootprintSizeCellsX = 0;
	std::uint32_t supportFootprintSizeCellsZ = 0;
	bool requiresSupport = false;
	std::vector<AiCompoundPrimitiveMaterial> materials;
	std::vector<AiCompoundPrimitivePart> parts;
	std::vector<AiCompoundPrimitiveSocket> sockets;
};

struct AiCompoundPrimitiveThemeModule {
	std::string themeId;
	std::string themeVersion;
	std::string moduleId;
	std::string assemblyAssetId;
	std::string structuralRole;
	std::string collisionPolicy;
	std::string variantGroup;
	std::map<std::string, std::string> materialOverrides;
};

struct AiCompoundPrimitiveCatalogResolution {
	bool valid = false;
	std::string errorCode;
	std::string message;
	std::string compoundCatalogId;
	std::string compoundCatalogSha256;
	std::string themeCatalogId;
	std::string themeCatalogSha256;
	std::string coordinateSystem;
	float unitMeters = 1.0f;
	std::string materialResolutionSignatureAlgorithmId;
	std::string materialResolutionCanonical;
	std::string materialResolutionSignatureSha256;
	AiCompoundPrimitiveThemeModule module;
	AiCompoundPrimitiveAsset asset;
};

const char* AiCompoundPrimitiveFixedCatalogId();
const char* AiCompoundPrimitiveFixedCatalogSha256();
const char* AiCompoundPrimitiveFixedThemeCatalogId();
const char* AiCompoundPrimitiveFixedThemeCatalogSha256();

// Loads only the project-owned, hash-pinned catalogs. Callers cannot provide
// paths, raw assets, material payloads, or world transforms.
AiCompoundPrimitiveCatalogResolution
AiResolveFixedCompoundPrimitiveThemeModule(
	const std::string& themeId,
	const std::string& moduleId);
