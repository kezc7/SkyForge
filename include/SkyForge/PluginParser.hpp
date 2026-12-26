// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SkyForge/LoadOrder.hpp"
#include "SkyForge/Types.hpp"

#include <cstdint>
#include <filesystem>
#include <vector>

namespace SkyForge
{
	[[nodiscard]] PluginSummary ParsePluginFile(
		const std::filesystem::path& a_path,
		std::uint32_t                a_loadIndex = 0,
		bool                         a_enabled = true,
		const std::string&           a_ownerMod = {});

	[[nodiscard]] std::vector<PluginSummary> ParsePluginsParallel(
		const std::vector<LoadOrderEntry>& a_entries,
		std::uint32_t                      a_maxThreads = 0);

	// Pass-2 on-demand subrecord reader used by PatchBuilder to avoid holding
	// megabytes/gigabytes of raw subrecord bytes in RAM during Pass-1 scanning.
	[[nodiscard]] std::vector<SubrecordRaw> ReadRecordSubrecordsOnDemand(
		const std::filesystem::path& a_pluginPath,
		std::uint64_t                a_payloadOffset,
		std::uint32_t                a_rawSize,
		bool                         a_wasCompressed);
}
