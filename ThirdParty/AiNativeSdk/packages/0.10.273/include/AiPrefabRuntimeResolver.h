#pragma once

#include <filesystem>
#include <cstdint>
#include <string>

struct AiPrefabRuntimeResolutionResult {
	bool recognized = false;
	std::string commandId;
	std::string correlationId;
	std::string commandName;
	std::string executionStatus;
	std::string resolutionVerdict;
	std::string errorCode;
	std::string message;
	std::string closedReason;
	std::string catalogVersion;
	std::string catalogSha256;
	uint32_t catalogEntryCount = 0;
	std::string resultJson;
	std::string traceJson;
};

// Executes the single PR6-B formal command. The function is validate-only:
// it reads the canonical catalog, resolves semantic candidates, and returns
// JSON evidence without instantiating prefabs or mutating any scene.
AiPrefabRuntimeResolutionResult ExecuteAiPrefabValidateOnlyCommand(
	const std::string& rawJson,
	const std::filesystem::path& projectRoot);
