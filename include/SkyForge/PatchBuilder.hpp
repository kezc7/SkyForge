// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SkyForge/ConflictAnalyzer.hpp"

#include <filesystem>

namespace SkyForge
{
	// Synthesizes a minimal-master, ESL-flagged Form Version 44 conflict-resolution
	// plugin (SkyForge_Patch.esp) that auto-merges LVLI/LVLN/LVSP leveled lists,
	// KWDA/KSIZ keywords, and CNTO/COCT container/NPC entries across conflicting mods.
	[[nodiscard]] PatchSummary SynthesizeConflictPatch(
		const AnalyzedWorkspace&     a_workspace,
		const std::filesystem::path& a_outputPath);
}
