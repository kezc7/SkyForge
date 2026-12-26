// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SkyForge/Types.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace SkyForge
{
	struct LoadOrderEntry
	{
		std::string           filename;
		std::string           ownerMod;
		std::filesystem::path diskPath;
		bool                  enabled{ true };
	};

	struct ModSourceRoot
	{
		std::string           name;
		std::filesystem::path rootPath;
		std::uint32_t         priority{ 0 };
		bool                  hasPlugins{ false };
	};

	struct DiscoveredBsa
	{
		std::filesystem::path path;
		std::string           ownerMod;
		std::uint32_t         priority{ 0 };
	};

	struct Mo2ProfileList
	{
		std::string              selectedProfile;
		std::string              gamePath;
		std::vector<std::string> profiles;
	};

	struct DiscoveredEnvironment
	{
		std::string                 mode;         // "MO2" or "Data"
		std::string                 profileName;
		std::filesystem::path       rootPath;
		std::filesystem::path       gameDataPath;
		std::vector<LoadOrderEntry> plugins;
		std::vector<ModSourceRoot>  vfsRoots;     // Sorted low -> high priority
		std::vector<DiscoveredBsa>  bsas;         // Sorted low -> high priority
	};

	[[nodiscard]] Mo2ProfileList        ListMo2Profiles(const std::filesystem::path& a_mo2Dir);
	[[nodiscard]] DiscoveredEnvironment DiscoverDataDirectory(const std::filesystem::path& a_dataDir);
	[[nodiscard]] DiscoveredEnvironment DiscoverMo2Instance(
		const std::filesystem::path& a_mo2Dir,
		const std::string&           a_profileOverride = {},
		const std::filesystem::path& a_modsDirOverride = {});
	[[nodiscard]] DiscoveredEnvironment DiscoverMo2Profile(
		const std::filesystem::path& a_profileDir,
		const std::filesystem::path& a_modsDir,
		const std::filesystem::path& a_gameDataDir = {});
	[[nodiscard]] DiscoveredEnvironment DiscoverAuto(
		const std::filesystem::path& a_inputDir,
		const std::string&           a_profileOverride = {},
		const std::filesystem::path& a_modsDirOverride = {});
}
