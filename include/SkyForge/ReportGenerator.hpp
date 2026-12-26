// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SkyForge/Types.hpp"

#include <filesystem>

namespace SkyForge
{
	bool WriteHtmlAtlasReport(const AnalysisReport& a_report, const std::filesystem::path& a_outputPath);
	bool WriteJsonReport(const AnalysisReport& a_report, const std::filesystem::path& a_outputPath);
}
