// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace SkyForge
{
	struct FormKey
	{
		std::string   master;    // Lowercase canonical defining plugin filename (e.g. "skyrim.esm")
		std::uint32_t localId{ 0 };  // Lower 24 bits (or 12 bits for ESL)

		bool operator==(const FormKey& a_other) const noexcept
		{
			return localId == a_other.localId && master == a_other.master;
		}

		bool operator<(const FormKey& a_other) const noexcept
		{
			if (master != a_other.master) {
				return master < a_other.master;
			}
			return localId < a_other.localId;
		}
	};

	struct FormKeyHash
	{
		std::size_t operator()(const FormKey& a_k) const noexcept
		{
			const std::size_t h1 = std::hash<std::string>{}(a_k.master);
			const std::size_t h2 = std::hash<std::uint32_t>{}(a_k.localId);
			return h1 ^ (h2 + 0x9e3779b97f4a7c15ull + (h1 << 6) + (h1 >> 2));
		}
	};

	enum class Severity : std::uint8_t
	{
		Info = 0,
		Warning,
		Error,
		Critical
	};

	enum class EslStatus : std::uint8_t
	{
		AlreadyEsl = 0,
		DirectFlaggable,
		CompactableCandidate,
		IneligibleTooManyRecords,
		IneligibleNoHeader
	};

	struct SubrecordRaw
	{
		std::string               sig;
		std::vector<std::uint8_t> data;
	};

	struct LvloEntry
	{
		std::uint16_t level{ 1 };
		FormKey       item;
		std::uint16_t count{ 1 };
		std::uint8_t  rawTail[4]{};

		bool operator==(const LvloEntry& a_o) const noexcept
		{
			return level == a_o.level && item == a_o.item && count == a_o.count;
		}
	};

	struct CntoEntry
	{
		FormKey      item;
		std::int32_t count{ 1 };

		bool operator==(const CntoEntry& a_o) const noexcept
		{
			return item == a_o.item && count == a_o.count;
		}
	};

	// Lightweight Pass-1 record summary (raw subrecords are lazily re-read only during PatchBuilder Pass 2).
	struct ParsedRecord
	{
		std::string              sig;
		FormKey                  key;
		std::string              editorId;
		std::string              fullName;
		std::uint32_t            flags{ 0 };
		std::uint16_t            formVersion{ 44 };
		bool                     wasCompressed{ false };
		std::uint64_t            recordFileOffset{ 0 };  // Offset to payload bytes in source plugin
		std::uint32_t            recordRawSize{ 0 };     // Payload byte size on disk
		std::string              sourcePlugin;           // Lowercase filename
		std::uint32_t            loadOrderIndex{ 0 };

		std::vector<LvloEntry>   lvloEntries;
		std::vector<FormKey>     keywords;
		std::vector<CntoEntry>   cntoEntries;
		std::vector<std::string> assetPaths;
	};

	struct PluginSummary
	{
		std::string                          filename;
		std::string                          filenameLower;
		std::string                          ownerMod;       // MO2 mod folder name or "Base Game"
		std::filesystem::path                path;
		std::uint32_t                        loadIndex{ 0 };
		bool                                 enabled{ true };
		bool                                 isMaster{ false };
		bool                                 isEsl{ false };
		std::uint16_t                        formVersion{ 0 };
		float                                hedrVersion{ 0.0f };
		std::vector<std::string>             masters;
		std::vector<std::string>             mastersLower;
		std::uint32_t                        totalRecords{ 0 };
		std::uint32_t                        newRecords{ 0 };
		std::uint32_t                        overrideRecords{ 0 };
		std::uint32_t                        compressedRecords{ 0 };
		std::uint32_t                        minNewLocalId{ 0xFFFFFFFFu };
		std::uint32_t                        maxNewLocalId{ 0 };
		std::uint64_t                        fileSizeBytes{ 0 };
		EslStatus                            eslStatus{ EslStatus::IneligibleNoHeader };
		std::string                          eslReason;
		std::string                          parseError;
		std::vector<ParsedRecord>            records;
		std::map<std::string, std::uint32_t> sigCounts;
	};

	struct VfsSource
	{
		std::string           owner;       // Mod folder name, BSA filename, or "Base Game"
		std::filesystem::path diskPath;
		bool                  isBsa{ false };
		std::uint32_t         priority{ 0 };
		std::uint64_t         sizeBytes{ 0 };
	};

	struct VfsEntry
	{
		std::string            normalizedPath; // lowercase backslash path relative to Data/
		VfsSource              winner;
		std::vector<VfsSource> losers;
	};

	struct ShadowedModInfo
	{
		std::string   modName;
		std::uint32_t totalLooseFiles{ 0 };
		std::uint32_t overwrittenFiles{ 0 };
		float         shadowedPct{ 0.0f };
		bool          hasPlugins{ false };
	};

	struct BsaArchiveInfo
	{
		std::string              filename;
		std::string              ownerMod;
		std::filesystem::path    path;
		std::uint32_t            version{ 0 };
		std::uint32_t            archiveFlags{ 0 };
		std::uint32_t            folderCount{ 0 };
		std::uint32_t            fileCount{ 0 };
		std::uint64_t            fileSizeBytes{ 0 };
		std::uint32_t            priority{ 0 };
		bool                     isValid{ false };
		std::string              error;
		std::vector<std::string> filePaths;
	};

	struct AssetFinding
	{
		Severity    severity{ Severity::Info };
		std::string category;  // "DDS", "NIF", "BSA", "MISSING"
		std::string assetPath;
		std::string owner;
		std::string message;
	};

	struct ConflictRecord
	{
		FormKey                  key;
		std::string              sig;
		std::string              editorId;
		std::string              fullName;
		std::vector<std::string> plugins;
		bool                     mergeableLvli{ false };
		bool                     mergeableKeywords{ false };
		bool                     mergeableCnto{ false };
		std::string              summary;
	};

	struct DiagnosticFinding
	{
		Severity    severity{ Severity::Info };
		std::string category;
		std::string subject;
		std::string message;
	};

	struct PatchSummary
	{
		bool                     generated{ false };
		std::filesystem::path    outputPath;
		std::vector<std::string> masters;
		std::uint32_t            mergedLvliCount{ 0 };
		std::uint32_t            mergedKeywordCount{ 0 };
		std::uint32_t            mergedCntoCount{ 0 };
		std::uint32_t            totalPatchedRecords{ 0 };
		std::uint64_t            fileSizeBytes{ 0 };
	};

	struct AnalysisReport
	{
		std::string                                                     targetPath;
		std::string                                                     profileName;
		std::string                                                     mode;
		double                                                          elapsedMs{ 0.0 };
		std::uint32_t                                                   threadsUsed{ 1 };
		std::uint32_t                                                   enabledModsCount{ 0 };
		std::uint32_t                                                   fullSlotCount{ 0 };
		std::uint32_t                                                   eslSlotCount{ 0 };
		std::uint32_t                                                   directFlaggableCount{ 0 };
		std::uint32_t                                                   compactableCount{ 0 };
		std::uint32_t                                                   totalRecordsParsed{ 0 };
		std::uint32_t                                                   totalBsaFiles{ 0 };
		std::uint32_t                                                   totalVfsFiles{ 0 };
		std::uint32_t                                                   totalVfsOverrides{ 0 };
		std::uint32_t                                                   assetsScanned{ 0 };
		std::uint32_t                                                   healthScore{ 100 };
		std::vector<PluginSummary>                                      plugins;
		std::vector<BsaArchiveInfo>                                     bsas;
		std::vector<ShadowedModInfo>                                    shadowedMods;
		std::vector<ConflictRecord>                                     conflicts;
		std::vector<DiagnosticFinding>                                  diagnostics;
		std::vector<AssetFinding>                                       assetFindings;
		std::vector<std::pair<std::string, std::vector<std::uint32_t>>> conflictMatrix;
		PatchSummary                                                    patch;
	};

	[[nodiscard]] std::string ToLowerAscii(std::string_view a_s);
	[[nodiscard]] std::string SafePathUtf8(const std::filesystem::path& a_p);
	[[nodiscard]] std::string NormalizeAssetPath(std::string_view a_s);
	[[nodiscard]] std::string FormatFormIdHex(std::uint32_t a_id);
	[[nodiscard]] std::string FormatFormKey(const FormKey& a_key);
	[[nodiscard]] std::string EslStatusLabel(EslStatus a_status);
	[[nodiscard]] std::string SeverityLabel(Severity a_sev);
}
