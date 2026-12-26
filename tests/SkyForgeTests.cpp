// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>

#include "SkyForge/AssetInspector.hpp"
#include "SkyForge/ConflictAnalyzer.hpp"
#include "SkyForge/DemoWorkspace.hpp"
#include "SkyForge/LoadOrder.hpp"
#include "SkyForge/PatchBuilder.hpp"
#include "SkyForge/PluginParser.hpp"
#include "SkyForge/ReportGenerator.hpp"
#include "SkyForge/ZlibInflate.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace
{
	std::vector<std::uint8_t> MakeStoredZlib(const std::string& a_text)
	{
		std::vector<std::uint8_t> out;
		out.push_back(0x78);
		out.push_back(0x01);
		out.push_back(0x01);
		const std::uint16_t len = static_cast<std::uint16_t>(a_text.size());
		const std::uint16_t nlen = static_cast<std::uint16_t>(~len);
		out.push_back(static_cast<std::uint8_t>(len & 0xFF));
		out.push_back(static_cast<std::uint8_t>((len >> 8) & 0xFF));
		out.push_back(static_cast<std::uint8_t>(nlen & 0xFF));
		out.push_back(static_cast<std::uint8_t>((nlen >> 8) & 0xFF));
		out.insert(out.end(), a_text.begin(), a_text.end());
		const auto adler = SkyForge::ComputeAdler32(reinterpret_cast<const std::uint8_t*>(a_text.data()), a_text.size());
		out.push_back(static_cast<std::uint8_t>((adler >> 24) & 0xFF));
		out.push_back(static_cast<std::uint8_t>((adler >> 16) & 0xFF));
		out.push_back(static_cast<std::uint8_t>((adler >> 8) & 0xFF));
		out.push_back(static_cast<std::uint8_t>(adler & 0xFF));
		return out;
	}
}

TEST_CASE("ZlibInflate handles stored blocks and detects bad Adler-32", "[zlib]")
{
	const std::string msg = "SkyForge v2.0.0 clean-room RFC 1950/1951 DEFLATE test!";
	auto              stream = MakeStoredZlib(msg);
	const auto        ok = SkyForge::InflateZlib(stream.data(), stream.size(), msg.size());
	REQUIRE(ok.ok);
	REQUIRE(std::string(ok.data.begin(), ok.data.end()) == msg);

	stream.back() ^= 0xFF;
	const auto bad = SkyForge::InflateZlib(stream.data(), stream.size(), msg.size());
	REQUIRE_FALSE(bad.ok);
}

TEST_CASE("ZlibInflate decodes fixed Huffman stream", "[zlib]")
{
	const std::vector<std::uint8_t> stream = {
		0x78, 0x9C, 0xCB, 0x48, 0xCD, 0xC9, 0xC9, 0x07, 0x00, 0x06, 0x2C, 0x02, 0x15
	};
	const auto res = SkyForge::InflateZlib(stream.data(), stream.size(), 5);
	INFO(res.error);
	REQUIRE(res.ok);
	REQUIRE(std::string(res.data.begin(), res.data.end()) == "hello");
}

TEST_CASE("MO2 instance discovery unwraps Qt ByteArray, Skyrim.ccc, and detects shadowed mods", "[mo2]")
{
	const auto tmp = std::filesystem::temp_directory_path() / "skyforge_v2_mo2_test";
	std::filesystem::remove_all(tmp);

	const auto gameData = tmp / "Stock Game" / "Data";
	const auto profile = tmp / "profiles" / "TestProfile";
	const auto modLow = tmp / "mods" / "LowMod";
	const auto modHigh = tmp / "mods" / "HighMod";
	std::filesystem::create_directories(gameData);
	std::filesystem::create_directories(profile);
	std::filesystem::create_directories(modLow / "textures");
	std::filesystem::create_directories(modHigh / "textures");

	{
		std::ofstream ini(tmp / "ModOrganizer.ini");
		ini << "[General]\n"
		    << "selected_profile=@ByteArray(TestProfile)\n"
		    << "gamePath=@ByteArray(" << (tmp / "Stock Game").string() << ")\n";
	}
	{
		std::ofstream ccc(tmp / "Stock Game" / "Skyrim.ccc");
		ccc << "ccBGSSSE001-Fish.esm\n";
	}
	{
		std::ofstream ml(profile / "modlist.txt");
		ml << "+HighMod\n+LowMod\n";
	}
	{
		std::ofstream lo(profile / "loadorder.txt");
		lo << "ccBGSSSE001-Fish.esm\n";
	}
	{
		std::ofstream pt(profile / "plugins.txt");
		pt << "# no asterisk on CC ESM\n";
	}
	// Dummy CC file & shadowed texture
	{ std::ofstream f(gameData / "ccBGSSSE001-Fish.esm", std::ios::binary); f << "XXXX"; }
	{ std::ofstream f(modLow / "textures" / "shared.dds", std::ios::binary); f << "LOW"; }
	{ std::ofstream f(modHigh / "textures" / "shared.dds", std::ios::binary); f << "HIGH"; }

	const auto env = SkyForge::DiscoverAuto(tmp);
	REQUIRE(env.mode == "MO2");
	REQUIRE(env.profileName == "TestProfile");
	REQUIRE(env.plugins.size() == 1);
	REQUIRE(env.plugins[0].enabled);  // Force-enabled via Skyrim.ccc!

	auto opts = SkyForge::AnalyzeOptions{};
	opts.scanAssets = false;
	const auto ws = SkyForge::AnalyzeEnvironment(env, opts);
	REQUIRE(ws.report.shadowedMods.size() == 1);
	REQUIRE(ws.report.shadowedMods[0].modName == "LowMod");
	REQUIRE(ws.report.shadowedMods[0].shadowedPct == 100.0f);

	std::filesystem::remove_all(tmp);
}

TEST_CASE("Two-pass SkyForge demo detects hazards and synthesizes verified ESL patch", "[e2e]")
{
	const auto tmp = std::filesystem::temp_directory_path() / "skyforge_v2_e2e";
	std::filesystem::remove_all(tmp);

	const auto dataDir = tmp / "Data";
	SkyForge::GenerateDemoWorkspace(dataDir);

	const auto env = SkyForge::DiscoverDataDirectory(dataDir);
	auto       ws = SkyForge::AnalyzeEnvironment(env);

	auto hasDiag = [&](const std::string& cat) {
		return std::any_of(ws.report.diagnostics.begin(), ws.report.diagnostics.end(),
			[&](const auto& d) { return d.category == cat; });
	};
	auto hasAsset = [&](const std::string& cat) {
		return std::any_of(ws.report.assetFindings.begin(), ws.report.assetFindings.end(),
			[&](const auto& f) { return f.category == cat; });
	};

	REQUIRE(hasDiag("FORM43"));
	REQUIRE(hasDiag("BSA"));
	REQUIRE(hasDiag("DARKFACE"));
	REQUIRE(hasAsset("DDS"));
	REQUIRE(hasAsset("NIF"));
	REQUIRE(hasAsset("MISSING"));

	const auto patchPath = tmp / "SkyForge_Patch.esp";
	ws.report.patch = SkyForge::SynthesizeConflictPatch(ws, patchPath);
	REQUIRE(ws.report.patch.generated);
	REQUIRE(ws.report.patch.totalPatchedRecords == 3);

	const auto reparsed = SkyForge::ParsePluginFile(patchPath);
	INFO(reparsed.parseError);
	REQUIRE(reparsed.parseError.empty());
	REQUIRE(reparsed.isEsl);
	REQUIRE(reparsed.formVersion == 44);
	for (const auto& rec : reparsed.records) {
		if (rec.sig == "LVLI") REQUIRE(rec.lvloEntries.size() == 3);
		if (rec.sig == "ARMO") REQUIRE(rec.keywords.size() == 3);
		if (rec.sig == "CONT") REQUIRE(rec.cntoEntries.size() == 3);
	}

	const auto htmlPath = tmp / "SkyForge_Report.html";
	const auto jsonPath = tmp / "SkyForge_Report.json";
	REQUIRE(SkyForge::WriteHtmlAtlasReport(ws.report, htmlPath));
	REQUIRE(SkyForge::WriteJsonReport(ws.report, jsonPath));
	REQUIRE(std::filesystem::file_size(htmlPath) > 3000);
	REQUIRE(std::filesystem::file_size(jsonPath) > 200);

	std::filesystem::remove_all(tmp);
}
