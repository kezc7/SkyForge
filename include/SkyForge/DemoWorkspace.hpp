// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <filesystem>

namespace SkyForge
{
	// Creates a realistic synthetic Skyrim Data/ stress workspace demonstrating
	// every SkyForge capability: LVLI/KWDA/CNTO conflicts, Dark-Face NPC_ mismatch,
	// missing mesh reference, Form 43 warning, Oldrim v104 BSA, Oldrim NIF,
	// forbidden R5G6B5 DDS, valid DXT5 DDS & SSE v105 BSA, and ESL-eligible plugins.
	void GenerateDemoWorkspace(const std::filesystem::path& a_rootDir);
}
