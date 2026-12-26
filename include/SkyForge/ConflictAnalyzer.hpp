// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SkyForge/LoadOrder.hpp"
#include "SkyForge/Types.hpp"

#include <cstdint>
#include <unordered_map>

namespace SkyForge
{
	struct AnalyzeOptions
	{
		std::uint32_t maxThreads{ 0 };
		bool          scanAssets{ true };
		std::uint32_t maxAssetChecks{ 20000 };
	};

	struct AnalyzedWorkspace
	{
		AnalysisReport                                report;
		std::unordered_map<std::string, VfsEntry>     vfs;
		// Canonical FormKey -> ordered list of record pointers (pointing into report.plugins[i].records)
		std::unordered_map<FormKey, std::vector<const ParsedRecord*>, FormKeyHash> recordStacks;
	};

	[[nodiscard]] AnalyzedWorkspace AnalyzeEnvironment(
		const DiscoveredEnvironment& a_env,
		const AnalyzeOptions&        a_opts = {});
}
