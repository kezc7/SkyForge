// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SkyForge/Types.hpp"

#include <filesystem>

namespace SkyForge
{
	// Parses Bethesda BSA archives (v105 SSE, v104 Oldrim LE, v103 Oblivion) natively.
	[[nodiscard]] BsaArchiveInfo InspectBsaArchive(const std::filesystem::path& a_path);
}
