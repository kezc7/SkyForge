// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SkyForge/Types.hpp"

#include <filesystem>
#include <vector>

namespace SkyForge
{
	[[nodiscard]] std::vector<AssetFinding> InspectDdsAsset(
		const std::filesystem::path& a_path,
		const std::string&           a_owner = {});

	[[nodiscard]] std::vector<AssetFinding> InspectNifAsset(
		const std::filesystem::path& a_path,
		const std::string&           a_owner = {});

	[[nodiscard]] std::vector<AssetFinding> InspectAssetFile(
		const std::filesystem::path& a_path,
		const std::string&           a_owner = {});
}
