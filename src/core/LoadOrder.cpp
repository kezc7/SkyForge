// SPDX-License-Identifier: GPL-3.0-or-later
#include "SkyForge/LoadOrder.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <unordered_map>
#include <unordered_set>

namespace SkyForge
{
	namespace
	{
		[[nodiscard]] std::string Trim(std::string_view a_s)
		{
			while (!a_s.empty() && std::isspace(static_cast<unsigned char>(a_s.front()))) {
				a_s.remove_prefix(1);
			}
			while (!a_s.empty() && std::isspace(static_cast<unsigned char>(a_s.back()))) {
				a_s.remove_suffix(1);
			}
			return std::string{ a_s };
		}

		[[nodiscard]] bool IsPluginExt(const std::filesystem::path& a_p)
		{
			const auto ext = ToLowerAscii(SafePathUtf8(a_p.extension()));
			return ext == ".esm" || ext == ".esp" || ext == ".esl";
		}

		[[nodiscard]] bool IsBsaExt(const std::filesystem::path& a_p)
		{
			return ToLowerAscii(SafePathUtf8(a_p.extension())) == ".bsa";
		}

		[[nodiscard]] std::string UnwrapQtByteArray(std::string a_val)
		{
			a_val = Trim(a_val);
			if (a_val.starts_with("@ByteArray(") && a_val.ends_with(")")) {
				a_val = a_val.substr(11, a_val.size() - 12);
			}
			std::string unescaped;
			unescaped.reserve(a_val.size());
			for (std::size_t i = 0; i < a_val.size(); ++i) {
				if (a_val[i] == '\\' && i + 1 < a_val.size() && a_val[i + 1] == '\\') {
					unescaped.push_back('\\');
					++i;
				} else {
					unescaped.push_back(a_val[i]);
				}
			}
			return unescaped;
		}

		[[nodiscard]] std::unordered_set<std::string> BuildForceEnabledSet(const std::filesystem::path& a_gameDataDir)
		{
			std::unordered_set<std::string> set = {
				"skyrim.esm",
				"update.esm",
				"dawnguard.esm",
				"hearthfires.esm",
				"dragonborn.esm"
			};
			if (a_gameDataDir.empty()) {
				return set;
			}
			const auto cccPath = a_gameDataDir.parent_path() / "Skyrim.ccc";
			if (std::filesystem::is_regular_file(cccPath)) {
				std::ifstream in(cccPath);
				std::string   line;
				while (std::getline(in, line)) {
					line = Trim(line);
					if (!line.empty() && line.front() != '#') {
						set.insert(ToLowerAscii(line));
					}
				}
			}
			return set;
		}

		void CollectPluginsAndBsas(
			const std::filesystem::path& a_dir,
			const std::string&           a_owner,
			std::uint32_t                a_priority,
			bool&                        a_outHasPlugins,
			std::unordered_map<std::string, std::pair<std::filesystem::path, std::string>>& a_plugins,
			std::vector<DiscoveredBsa>&  a_bsas)
		{
			std::error_code ec;
			if (!std::filesystem::is_directory(a_dir, ec)) {
				return;
			}
			for (const auto& entry : std::filesystem::directory_iterator(a_dir, ec)) {
				if (ec || !entry.is_regular_file(ec)) {
					continue;
				}
				if (IsPluginExt(entry.path())) {
					a_outHasPlugins = true;
					a_plugins[ToLowerAscii(SafePathUtf8(entry.path().filename()))] = { entry.path(), a_owner };
				} else if (IsBsaExt(entry.path())) {
					a_bsas.push_back(DiscoveredBsa{ entry.path(), a_owner, a_priority });
				}
			}
		}
	}

	std::string ToLowerAscii(std::string_view a_s)
	{
		std::string out;
		out.reserve(a_s.size());
		for (char c : a_s) {
			out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
		}
		return out;
	}

	std::string SafePathUtf8(const std::filesystem::path& a_p)
	{
		try {
			const auto u8 = a_p.u8string();
			return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
		} catch (...) {
			return "<unrepresentable-path>";
		}
	}

	std::string NormalizeAssetPath(std::string_view a_s)
	{
		std::string out;
		out.reserve(a_s.size());
		for (char c : a_s) {
			if (c == '/') {
				out.push_back('\\');
			} else {
				out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
			}
		}
		while (!out.empty() && out.front() == '\\') {
			out.erase(out.begin());
		}
		return out;
	}

	std::string FormatFormIdHex(std::uint32_t a_id)
	{
		char buf[16]{};
		std::snprintf(buf, sizeof(buf), "%08X", a_id);
		return std::string{ buf };
	}

	std::string FormatFormKey(const FormKey& a_key)
	{
		return a_key.master + "|" + FormatFormIdHex(a_key.localId);
	}

	std::string EslStatusLabel(EslStatus a_status)
	{
		switch (a_status) {
		case EslStatus::AlreadyEsl:
			return "Already ESL";
		case EslStatus::DirectFlaggable:
			return "Direct ESL-Flaggable";
		case EslStatus::CompactableCandidate:
			return "Compactable ESL";
		case EslStatus::IneligibleTooManyRecords:
			return "Ineligible (>max records)";
		default:
			return "Unknown";
		}
	}

	std::string SeverityLabel(Severity a_sev)
	{
		switch (a_sev) {
		case Severity::Info:
			return "INFO";
		case Severity::Warning:
			return "WARN";
		case Severity::Error:
			return "ERROR";
		case Severity::Critical:
			return "CRITICAL";
		default:
			return "INFO";
		}
	}

	Mo2ProfileList ListMo2Profiles(const std::filesystem::path& a_mo2Dir)
	{
		Mo2ProfileList out{};
		const auto iniPath = a_mo2Dir / "ModOrganizer.ini";
		if (std::filesystem::is_regular_file(iniPath)) {
			std::ifstream in(iniPath);
			std::string   line;
			std::string   section;
			while (std::getline(in, line)) {
				line = Trim(line);
				if (line.empty() || line.front() == ';' || line.front() == '#') {
					continue;
				}
				if (line.front() == '[' && line.back() == ']') {
					section = ToLowerAscii(Trim(line.substr(1, line.size() - 2)));
					continue;
				}
				if (section != "general") {
					continue;
				}
				const auto eq = line.find('=');
				if (eq == std::string::npos) {
					continue;
				}
				const auto key = ToLowerAscii(Trim(line.substr(0, eq)));
				const auto val = UnwrapQtByteArray(line.substr(eq + 1));
				if (key == "selected_profile") {
					out.selectedProfile = val;
				} else if (key == "gamepath") {
					out.gamePath = val;
				}
			}
		}

		const auto profilesDir = a_mo2Dir / "profiles";
		std::error_code ec;
		if (std::filesystem::is_directory(profilesDir, ec)) {
			for (const auto& entry : std::filesystem::directory_iterator(profilesDir, ec)) {
				if (entry.is_directory(ec)) {
					out.profiles.push_back(entry.path().filename().string());
				}
			}
			std::sort(out.profiles.begin(), out.profiles.end());
		}
		return out;
	}

	DiscoveredEnvironment DiscoverDataDirectory(const std::filesystem::path& a_dataDir)
	{
		DiscoveredEnvironment env{};
		env.mode = "Data";
		env.rootPath = a_dataDir;
		env.gameDataPath = a_dataDir;

		bool hasPlugs = false;
		std::unordered_map<std::string, std::pair<std::filesystem::path, std::string>> diskPlugins;
		CollectPluginsAndBsas(a_dataDir, "Data", 100, hasPlugs, diskPlugins, env.bsas);
		std::sort(env.bsas.begin(), env.bsas.end(), [](const auto& a, const auto& b) {
			return ToLowerAscii(a.path.filename().string()) < ToLowerAscii(b.path.filename().string());
		});
		env.vfsRoots.push_back(ModSourceRoot{ "Data", a_dataDir, 100, hasPlugs });

		const auto forceEnabled = BuildForceEnabledSet(a_dataDir);
		std::unordered_set<std::string> added;

		const auto pluginsTxt = a_dataDir / "plugins.txt";
		if (std::filesystem::is_regular_file(pluginsTxt)) {
			std::ifstream in(pluginsTxt);
			std::string   line;
			while (std::getline(in, line)) {
				line = Trim(line);
				if (line.empty() || line.front() == '#') {
					continue;
				}
				bool enabled = true;
				if (line.front() == '*') {
					line.erase(line.begin());
				} else {
					enabled = false;
				}
				const auto key = ToLowerAscii(line);
				if (forceEnabled.contains(key)) {
					enabled = true;
				}
				if (auto it = diskPlugins.find(key); it != diskPlugins.end() && added.insert(key).second) {
					env.plugins.push_back(LoadOrderEntry{ it->second.first.filename().string(), it->second.second, it->second.first, enabled });
				}
			}
		}

		std::vector<std::pair<std::filesystem::path, std::string>> remaining;
		for (const auto& [key, pair] : diskPlugins) {
			if (!added.contains(key)) {
				remaining.push_back(pair);
			}
		}
		std::sort(remaining.begin(), remaining.end(), [](const auto& a_a, const auto& a_b) {
			auto rank = [](const std::filesystem::path& a_p) {
				const auto e = ToLowerAscii(a_p.extension().string());
				if (e == ".esm") return 0;
				if (e == ".esl") return 1;
				return 2;
			};
			if (rank(a_a.first) != rank(a_b.first)) {
				return rank(a_a.first) < rank(a_b.first);
			}
			return ToLowerAscii(a_a.first.filename().string()) < ToLowerAscii(a_b.first.filename().string());
		});
		for (const auto& [p, owner] : remaining) {
			env.plugins.push_back(LoadOrderEntry{ p.filename().string(), owner, p, true });
		}
		return env;
	}

	DiscoveredEnvironment DiscoverMo2Profile(
		const std::filesystem::path& a_profileDir,
		const std::filesystem::path& a_modsDir,
		const std::filesystem::path& a_gameDataDir)
	{
		DiscoveredEnvironment env{};
		env.mode = "MO2";
		env.profileName = a_profileDir.filename().string();
		env.rootPath = a_profileDir;
		env.gameDataPath = a_gameDataDir;

		std::unordered_map<std::string, std::pair<std::filesystem::path, std::string>> virtualPlugins;
		std::uint32_t prio = 0;

		// 1. Lowest priority: Base Game Data (Skyrim.esm, CC, vanilla BSAs)
		if (!a_gameDataDir.empty() && std::filesystem::is_directory(a_gameDataDir)) {
			bool baseHasPlugins = false;
			CollectPluginsAndBsas(a_gameDataDir, "Base Game", prio, baseHasPlugins, virtualPlugins, env.bsas);
			env.vfsRoots.push_back(ModSourceRoot{ "Base Game", a_gameDataDir, prio, baseHasPlugins });
			++prio;
		}

		// 2. Enabled MO2 mods (modlist.txt is highest priority first, so reverse it!)
		std::vector<std::string> enabledModsHighToLow;
		if (const auto modlistPath = a_profileDir / "modlist.txt"; std::filesystem::is_regular_file(modlistPath)) {
			std::ifstream in(modlistPath);
			std::string   line;
			while (std::getline(in, line)) {
				line = Trim(line);
				if (line.empty() || line.front() == '#' || line.front() == '*') {
					continue;
				}
				if (line.front() == '+') {
					enabledModsHighToLow.push_back(line.substr(1));
				}
			}
		}

		std::reverse(enabledModsHighToLow.begin(), enabledModsHighToLow.end());
		std::error_code ec;
		for (const auto& modName : enabledModsHighToLow) {
			const auto modPath = a_modsDir / modName;
			if (!std::filesystem::is_directory(modPath, ec)) {
				continue;
			}
			bool modHasPlugins = false;
			CollectPluginsAndBsas(modPath, modName, prio, modHasPlugins, virtualPlugins, env.bsas);
			env.vfsRoots.push_back(ModSourceRoot{ modName, modPath, prio, modHasPlugins });
			++prio;
		}

		// 3. Highest priority: MO2 overwrite folder (if sibling of mods/)
		const auto overwriteDir = a_modsDir.parent_path() / "overwrite";
		if (std::filesystem::is_directory(overwriteDir, ec)) {
			bool owHasPlugins = false;
			CollectPluginsAndBsas(overwriteDir, "Overwrite", prio, owHasPlugins, virtualPlugins, env.bsas);
			env.vfsRoots.push_back(ModSourceRoot{ "Overwrite", overwriteDir, prio, owHasPlugins });
		}

		// 4. Build enabled plugin map (plugins.txt + Skyrim.ccc + core Bethesda ESMs)
		const auto forceEnabled = BuildForceEnabledSet(a_gameDataDir);
		std::unordered_map<std::string, bool> enabledMap;
		if (const auto pluginsTxt = a_profileDir / "plugins.txt"; std::filesystem::is_regular_file(pluginsTxt)) {
			std::ifstream in(pluginsTxt);
			std::string   line;
			while (std::getline(in, line)) {
				line = Trim(line);
				if (line.empty() || line.front() == '#') {
					continue;
				}
				if (line.front() == '*') {
					enabledMap[ToLowerAscii(line.substr(1))] = true;
				} else {
					enabledMap[ToLowerAscii(line)] = false;
				}
			}
		}

		const auto loadOrderTxt = a_profileDir / "loadorder.txt";
		const auto orderSource = std::filesystem::is_regular_file(loadOrderTxt) ? loadOrderTxt : (a_profileDir / "plugins.txt");
		std::unordered_set<std::string> added;
		if (std::filesystem::is_regular_file(orderSource)) {
			std::ifstream in(orderSource);
			std::string   line;
			while (std::getline(in, line)) {
				line = Trim(line);
				if (line.empty() || line.front() == '#') {
					continue;
				}
				if (line.front() == '*') {
					line.erase(line.begin());
				}
				const auto key = ToLowerAscii(line);
				if (auto it = virtualPlugins.find(key); it != virtualPlugins.end() && added.insert(key).second) {
					bool enabled = false;
					if (forceEnabled.contains(key)) {
						enabled = true;
					} else if (auto eit = enabledMap.find(key); eit != enabledMap.end()) {
						enabled = eit->second;
					}
					env.plugins.push_back(LoadOrderEntry{ SafePathUtf8(it->second.first.filename()), it->second.second, it->second.first, enabled });
				}
			}
		}
		return env;
	}

	DiscoveredEnvironment DiscoverMo2Instance(
		const std::filesystem::path& a_mo2Dir,
		const std::string&           a_profileOverride,
		const std::filesystem::path& a_modsDirOverride)
	{
		const auto info = ListMo2Profiles(a_mo2Dir);
		std::string profile = a_profileOverride;
		if (profile.empty()) {
			profile = !info.selectedProfile.empty()
			              ? info.selectedProfile
			              : (!info.profiles.empty() ? info.profiles.front() : "Default");
		}
		const auto profileDir = a_mo2Dir / "profiles" / profile;
		const auto modsDir = !a_modsDirOverride.empty() ? a_modsDirOverride : (a_mo2Dir / "mods");
		std::filesystem::path gameData;
		if (!info.gamePath.empty()) {
			gameData = std::filesystem::path{ info.gamePath } / "Data";
		} else if (std::filesystem::is_directory(a_mo2Dir / "Stock Game" / "Data")) {
			gameData = a_mo2Dir / "Stock Game" / "Data";
		}
		return DiscoverMo2Profile(profileDir, modsDir, gameData);
	}

	DiscoveredEnvironment DiscoverAuto(
		const std::filesystem::path& a_inputDir,
		const std::string&           a_profileOverride,
		const std::filesystem::path& a_modsDirOverride)
	{
		if (std::filesystem::is_regular_file(a_inputDir / "ModOrganizer.ini")) {
			return DiscoverMo2Instance(a_inputDir, a_profileOverride, a_modsDirOverride);
		}
		if (std::filesystem::is_regular_file(a_inputDir / "modlist.txt")) {
			const auto mo2Root = a_inputDir.parent_path().parent_path();
			const auto modsDir = !a_modsDirOverride.empty() ? a_modsDirOverride : (mo2Root / "mods");
			std::filesystem::path gameData;
			if (std::filesystem::is_regular_file(mo2Root / "ModOrganizer.ini")) {
				const auto info = ListMo2Profiles(mo2Root);
				if (!info.gamePath.empty()) {
					gameData = std::filesystem::path{ info.gamePath } / "Data";
				}
			}
			return DiscoverMo2Profile(a_inputDir, modsDir, gameData);
		}
		return DiscoverDataDirectory(a_inputDir);
	}
}
