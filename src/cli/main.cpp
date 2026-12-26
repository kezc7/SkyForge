// SPDX-License-Identifier: GPL-3.0-or-later
#include "SkyForge/AssetInspector.hpp"
#include "SkyForge/BsaParser.hpp"
#include "SkyForge/ConflictAnalyzer.hpp"
#include "SkyForge/DemoWorkspace.hpp"
#include "SkyForge/LoadOrder.hpp"
#include "SkyForge/PatchBuilder.hpp"
#include "SkyForge/PluginParser.hpp"
#include "SkyForge/ReportGenerator.hpp"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>

namespace
{
	void PrintUsage()
	{
		std::cout << R"(SkyForge v2.0.0 — Parallel Skyrim SE/AE/VR Load-Order, BSA, Asset & Auto-Patch Engine
License: GPL-3.0-or-later (100% clean-room C++23, zero external runtime dependencies)
Safety : 100% READ-ONLY against your modlist! Reports/patches write ONLY to --out.

Usage:
  SkyForge scan <MO2InstanceOrProfileOrDataDir> [options]
    --profile <Name>    Select a specific MO2 profile (defaults to active profile)
    --mods <Dir>        Override MO2 mods directory
    --out <Dir>         Output folder for report/patch (default: .\skyforge_out)
    --patch             Optionally write SkyForge_Patch.esp into --out (off by default)
    --no-assets         Skip DDS/NIF binary checks for fastest possible scan
    --max-assets <N>    Max loose DDS/NIF files to inspect (default: 25000)
    --threads <N>       Worker threads (default: auto)

  SkyForge list-profiles <MO2InstanceDir>
  SkyForge demo [--out <OutDir>]
  SkyForge inspect-plugin <Plugin.esp/.esm/.esl>
  SkyForge inspect-bsa <Archive.bsa>
  SkyForge inspect-asset <Asset.dds/.nif>
  SkyForge --version | --help
)";
	}

	void PrintReportSummary(const SkyForge::AnalysisReport& r)
	{
		std::cout << "\n=== SkyForge v2.0.0 Analysis Complete (READ-ONLY) ===\n"
		          << "  Mode / Profile : " << r.mode << (r.profileName.empty() ? "" : (" / " + r.profileName)) << "\n"
		          << "  Target         : " << r.targetPath << "\n"
		          << "  Elapsed        : " << r.elapsedMs << " ms (" << r.threadsUsed << " thread(s))\n"
		          << "  Mods / Slots   : " << r.enabledModsCount << " VFS roots | "
		          << r.fullSlotCount << " full / " << r.eslSlotCount << " ESL\n"
		          << "  ESL Savings    : " << r.directFlaggableCount << " direct flaggable | "
		          << r.compactableCount << " compactable\n"
		          << "  Records        : " << r.totalRecordsParsed << " parsed | " << r.conflicts.size() << " conflicting\n"
		          << "  BSAs / VFS     : " << r.totalBsaFiles << " BSAs | " << r.totalVfsFiles
		          << " files (" << r.totalVfsOverrides << " overrides)\n"
		          << "  Shadowed Mods  : " << r.shadowedMods.size() << " heavily/fully overwritten\n"
		          << "  Diagnostics    : " << r.diagnostics.size() << " | Asset Findings: "
		          << r.assetFindings.size() << " (" << r.assetsScanned << " DDS/NIF checked)\n"
		          << "  Health Score   : " << r.healthScore << " / 100\n";
		if (r.patch.generated) {
			std::cout << "  Auto-Patch     : " << r.patch.outputPath.string()
			          << " (LVLI=" << r.patch.mergedLvliCount
			          << ", KWDA=" << r.patch.mergedKeywordCount
			          << ", CNTO=" << r.patch.mergedCntoCount
			          << ", Total=" << r.patch.totalPatchedRecords << ")\n";
		}
		std::cout << "\n";
	}
}

int main(int argc, char** argv)
try
{
	if (argc < 2) {
		PrintUsage();
		return 1;
	}

	const std::string_view cmd = argv[1];
	if (cmd == "--help" || cmd == "-h") {
		PrintUsage();
		return 0;
	}
	if (cmd == "--version" || cmd == "-v") {
		std::cout << "SkyForge 2.0.0\n";
		return 0;
	}

	if (cmd == "list-profiles") {
		if (argc < 3) {
			std::cerr << "Error: Missing MO2 instance directory.\n";
			return 1;
		}
		const auto info = SkyForge::ListMo2Profiles(argv[2]);
		std::cout << "SELECTED=" << info.selectedProfile << "\n"
		          << "GAMEPATH=" << info.gamePath << "\n";
		for (const auto& p : info.profiles) {
			std::cout << "PROFILE=" << p << "\n";
		}
		return 0;
	}

	if (cmd == "inspect-plugin") {
		if (argc < 3) {
			std::cerr << "Error: Missing plugin path.\n";
			return 1;
		}
		const auto p = SkyForge::ParsePluginFile(argv[2]);
		if (!p.parseError.empty()) {
			std::cerr << "Error: " << p.parseError << "\n";
			return 1;
		}
		std::cout << "Plugin: " << p.filename << " (" << p.fileSizeBytes << " bytes)\n"
		          << "  Form Version : " << p.formVersion << " | HEDR: " << p.hedrVersion << "\n"
		          << "  Flags        : " << (p.isMaster ? "ESM " : "") << (p.isEsl ? "ESL" : "FULL") << "\n"
		          << "  Records      : " << p.totalRecords << " (" << p.newRecords << " new, "
		          << p.overrideRecords << " overrides, " << p.compressedRecords << " compressed)\n"
		          << "  ESL Advisor  : " << SkyForge::EslStatusLabel(p.eslStatus) << " — " << p.eslReason << "\n"
		          << "  Masters (" << p.masters.size() << "): ";
		for (std::size_t i = 0; i < p.masters.size(); ++i) {
			if (i > 0) std::cout << ", ";
			std::cout << p.masters[i];
		}
		std::cout << "\n";
		return 0;
	}

	if (cmd == "inspect-bsa") {
		if (argc < 3) {
			std::cerr << "Error: Missing BSA path.\n";
			return 1;
		}
		const auto info = SkyForge::InspectBsaArchive(argv[2]);
		if (!info.isValid) {
			std::cerr << "Error: " << info.error << "\n";
			return 1;
		}
		std::cout << "BSA: " << info.filename << " (v" << info.version << ", " << info.folderCount
		          << " folders, " << info.fileCount << " files, " << info.fileSizeBytes << " bytes)\n";
		if (info.version == 104u) {
			std::cout << "  [CRITICAL] Oldrim LE v104 archive — causes startup CTD on Skyrim SE/AE!\n";
		}
		return 0;
	}

	if (cmd == "inspect-asset") {
		if (argc < 3) {
			std::cerr << "Error: Missing asset path.\n";
			return 1;
		}
		const auto findings = SkyForge::InspectAssetFile(argv[2], "CLI");
		if (findings.empty()) {
			std::cout << "OK: No SSE compatibility issues found in " << argv[2] << "\n";
			return 0;
		}
		for (const auto& f : findings) {
			std::cout << "[" << SkyForge::SeverityLabel(f.severity) << "] " << f.category << ": " << f.message << "\n";
		}
		return 0;
	}

	if (cmd == "demo") {
		std::filesystem::path outDir = "skyforge_demo";
		for (int i = 2; i < argc; ++i) {
			if (std::string_view(argv[i]) == "--out" && i + 1 < argc) {
				outDir = argv[++i];
			}
		}
		const auto dataDir = outDir / "Data";
		SkyForge::GenerateDemoWorkspace(dataDir);
		const auto env = SkyForge::DiscoverDataDirectory(dataDir);
		auto       ws = SkyForge::AnalyzeEnvironment(env);
		ws.report.mode = "Demo";
		ws.report.patch = SkyForge::SynthesizeConflictPatch(ws, outDir / "SkyForge_Patch.esp");
		SkyForge::WriteHtmlAtlasReport(ws.report, outDir / "SkyForge_Report.html");
		SkyForge::WriteJsonReport(ws.report, outDir / "SkyForge_Report.json");
		PrintReportSummary(ws.report);
		std::cout << "  HTML Atlas     : " << (outDir / "SkyForge_Report.html").string() << "\n"
		          << "  JSON Report    : " << (outDir / "SkyForge_Report.json").string() << "\n";
		return 0;
	}

	if (cmd == "scan") {
		if (argc < 3) {
			std::cerr << "Error: Missing MO2 instance, profile, or Data directory.\n";
			return 1;
		}
		const std::filesystem::path targetDir = argv[2];
		std::string                 profileName;
		std::filesystem::path       modsDir;
		std::filesystem::path       outDir = "skyforge_out";
		bool                        makePatch = false;  // Read-only by default!
		SkyForge::AnalyzeOptions    opts{};
		opts.maxAssetChecks = 25000;

		for (int i = 3; i < argc; ++i) {
			const std::string_view arg = argv[i];
			if (arg == "--profile" && i + 1 < argc) {
				profileName = argv[++i];
			} else if (arg == "--mods" && i + 1 < argc) {
				modsDir = argv[++i];
			} else if (arg == "--out" && i + 1 < argc) {
				outDir = argv[++i];
			} else if (arg == "--patch") {
				makePatch = true;
			} else if (arg == "--no-assets") {
				opts.scanAssets = false;
			} else if (arg == "--max-assets" && i + 1 < argc) {
				opts.maxAssetChecks = static_cast<std::uint32_t>(std::strtoul(argv[++i], nullptr, 10));
			} else if (arg == "--threads" && i + 1 < argc) {
				opts.maxThreads = static_cast<std::uint32_t>(std::strtoul(argv[++i], nullptr, 10));
			}
		}

		std::cout << "[SkyForge] Discovering '" << targetDir.string() << "' (read-only)..." << std::endl;
		const auto env = SkyForge::DiscoverAuto(targetDir, profileName, modsDir);
		std::cout << "[SkyForge] Found " << env.plugins.size() << " plugins, "
		          << env.vfsRoots.size() << " VFS roots, " << env.bsas.size() << " BSAs. Analyzing..." << std::endl;

		auto ws = SkyForge::AnalyzeEnvironment(env, opts);
		if (makePatch) {
			ws.report.patch = SkyForge::SynthesizeConflictPatch(ws, outDir / "SkyForge_Patch.esp");
		}
		SkyForge::WriteHtmlAtlasReport(ws.report, outDir / "SkyForge_Report.html");
		SkyForge::WriteJsonReport(ws.report, outDir / "SkyForge_Report.json");
		PrintReportSummary(ws.report);
		std::cout << "  HTML Atlas     : " << (outDir / "SkyForge_Report.html").string() << "\n"
		          << "  JSON Report    : " << (outDir / "SkyForge_Report.json").string() << "\n";
		return 0;
	}

	std::cerr << "Unknown command: " << cmd << "\n";
	PrintUsage();
	return 1;
}
catch (const std::exception& e)
{
	std::cerr << "[SkyForge FATAL] " << e.what() << std::endl;
	return 2;
}
