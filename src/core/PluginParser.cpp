// SPDX-License-Identifier: GPL-3.0-or-later
#include "SkyForge/PluginParser.hpp"

#include "SkyForge/ZlibInflate.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <fstream>
#include <thread>

namespace SkyForge
{
	namespace
	{
		constexpr std::uint32_t kFlagCompressed = 0x00040000u;
		constexpr std::uint32_t kFlagEsl = 0x00000200u;
		constexpr std::uint32_t kFlagMaster = 0x00000001u;

		[[nodiscard]] std::uint16_t ReadU16(const std::uint8_t* a_p) noexcept
		{
			std::uint16_t v = 0;
			std::memcpy(&v, a_p, sizeof(v));
			return v;
		}

		[[nodiscard]] std::uint32_t ReadU32(const std::uint8_t* a_p) noexcept
		{
			std::uint32_t v = 0;
			std::memcpy(&v, a_p, sizeof(v));
			return v;
		}

		[[nodiscard]] float ReadF32(const std::uint8_t* a_p) noexcept
		{
			float v = 0.0f;
			std::memcpy(&v, a_p, sizeof(v));
			return v;
		}

		[[nodiscard]] std::int32_t ReadI32(const std::uint8_t* a_p) noexcept
		{
			std::int32_t v = 0;
			std::memcpy(&v, a_p, sizeof(v));
			return v;
		}

		[[nodiscard]] std::string ReadZString(const std::uint8_t* a_ptr, std::size_t a_size)
		{
			if (a_size == 0) {
				return {};
			}
			std::size_t len = a_size;
			if (a_ptr[len - 1] == 0) {
				--len;
			}
			return std::string(reinterpret_cast<const char*>(a_ptr), len);
		}

		[[nodiscard]] FormKey ResolveFormKey(
			std::uint32_t                   a_rawFormId,
			const std::vector<std::string>& a_mastersLower,
			const std::string&              a_selfLower)
		{
			if (a_rawFormId == 0) {
				return FormKey{ "", 0 };
			}
			const std::uint32_t modIdx = (a_rawFormId >> 24) & 0xFFu;
			const std::uint32_t local = a_rawFormId & 0x00FFFFFFu;
			if (modIdx < a_mastersLower.size()) {
				return FormKey{ a_mastersLower[modIdx], local };
			}
			return FormKey{ a_selfLower, local };
		}

		void ParseSubrecordsLight(
			const std::uint8_t*             a_data,
			std::size_t                     a_size,
			const std::vector<std::string>& a_mastersLower,
			const std::string&              a_selfLower,
			ParsedRecord&                   a_rec)
		{
			std::size_t   pos = 0;
			std::uint32_t pendingSize = 0;
			bool          hasPendingSize = false;

			while (pos + 6 <= a_size) {
				const char*   sp = reinterpret_cast<const char*>(a_data + pos);
				std::uint32_t ssz = ReadU16(a_data + pos + 4);
				pos += 6;

				if (std::memcmp(sp, "XXXX", 4) == 0 && ssz == 4 && pos + 4 <= a_size) {
					pendingSize = ReadU32(a_data + pos);
					hasPendingSize = true;
					pos += 4;
					continue;
				}
				if (hasPendingSize) {
					ssz = pendingSize;
					hasPendingSize = false;
				}
				if (pos + ssz > a_size) {
					break;
				}

				const std::uint8_t* sdata = a_data + pos;
				pos += ssz;

				if (std::memcmp(sp, "EDID", 4) == 0) {
					a_rec.editorId = ReadZString(sdata, ssz);
				} else if (std::memcmp(sp, "FULL", 4) == 0 && ssz <= 128) {
					a_rec.fullName = ReadZString(sdata, ssz);
				} else if (std::memcmp(sp, "LVLO", 4) == 0 && (ssz == 12 || ssz == 8)) {
					LvloEntry e{};
					e.level = ReadU16(sdata);
					e.item = ResolveFormKey(ReadU32(sdata + 4), a_mastersLower, a_selfLower);
					if (ssz >= 12) {
						e.count = ReadU16(sdata + 8);
						std::memcpy(e.rawTail, sdata + 10, 2);
					}
					a_rec.lvloEntries.push_back(std::move(e));
				} else if (std::memcmp(sp, "KWDA", 4) == 0 && (ssz % 4u == 0)) {
					for (std::size_t k = 0; k + 4 <= ssz; k += 4) {
						a_rec.keywords.push_back(ResolveFormKey(ReadU32(sdata + k), a_mastersLower, a_selfLower));
					}
				} else if (std::memcmp(sp, "CNTO", 4) == 0 && ssz == 8) {
					CntoEntry e{};
					e.item = ResolveFormKey(ReadU32(sdata), a_mastersLower, a_selfLower);
					e.count = ReadI32(sdata + 4);
					a_rec.cntoEntries.push_back(std::move(e));
				} else if ((std::memcmp(sp, "MODL", 4) == 0 || std::memcmp(sp, "MOD2", 4) == 0 || std::memcmp(sp, "MOD3", 4) == 0) &&
				           (a_rec.sig == "ARMO" || a_rec.sig == "ARMA" || a_rec.sig == "WEAP" || a_rec.sig == "STAT" || a_rec.sig == "MISC" || a_rec.sig == "BOOK")) {
					const auto rawPath = ReadZString(sdata, ssz);
					if (!rawPath.empty()) {
						auto norm = NormalizeAssetPath(rawPath);
						if (!norm.starts_with("meshes\\")) {
							norm = "meshes\\" + norm;
						}
						a_rec.assetPaths.push_back(std::move(norm));
					}
				} else if (a_rec.sig == "TXST" && sp[0] == 'T' && sp[1] == 'X' && sp[2] == '0') {
					const auto rawPath = ReadZString(sdata, ssz);
					if (!rawPath.empty()) {
						auto norm = NormalizeAssetPath(rawPath);
						if (!norm.starts_with("textures\\")) {
							norm = "textures\\" + norm;
						}
						a_rec.assetPaths.push_back(std::move(norm));
					}
				}
			}
		}

		[[nodiscard]] bool NeedsSubrecordParse(const std::string& a_sig) noexcept
		{
			return a_sig == "LVLI" || a_sig == "LVLN" || a_sig == "LVSP" ||
			       a_sig == "ARMO" || a_sig == "ARMA" || a_sig == "WEAP" ||
			       a_sig == "NPC_" || a_sig == "CONT" || a_sig == "TXST";
		}

		void WalkGroup(
			const std::uint8_t*             a_raw,
			std::size_t                     a_start,
			std::size_t                     a_end,
			const std::vector<std::string>& a_mastersLower,
			PluginSummary&                  a_summary)
		{
			std::size_t pos = a_start;
			while (pos + 24 <= a_end) {
				const char*         sigPtr = reinterpret_cast<const char*>(a_raw + pos);
				const std::uint32_t size = ReadU32(a_raw + pos + 4);
				if (std::memcmp(sigPtr, "GRUP", 4) == 0) {
					if (size < 24 || pos + size > a_end) {
						a_summary.parseError = "Malformed nested GRUP header";
						return;
					}
					WalkGroup(a_raw, pos + 24, pos + size, a_mastersLower, a_summary);
					pos += size;
					continue;
				}

				const std::string   sig(sigPtr, 4);
				const std::uint32_t flags = ReadU32(a_raw + pos + 8);
				const std::uint32_t rawFid = ReadU32(a_raw + pos + 12);
				const std::uint16_t fver = ReadU16(a_raw + pos + 20);
				pos += 24;
				if (pos + size > a_end) {
					a_summary.parseError = "Truncated record payload for " + sig;
					return;
				}

				const std::uint32_t modIdx = (rawFid >> 24) & 0xFFu;
				const std::uint32_t localId = rawFid & 0x00FFFFFFu;
				const bool isNew = (modIdx >= a_mastersLower.size());

				++a_summary.totalRecords;
				++a_summary.sigCounts[sig];
				if (isNew) {
					++a_summary.newRecords;
					a_summary.minNewLocalId = std::min(a_summary.minNewLocalId, localId);
					a_summary.maxNewLocalId = std::max(a_summary.maxNewLocalId, localId);
				} else {
					++a_summary.overrideRecords;
				}

				const bool isCompressed = (flags & kFlagCompressed) != 0;
				if (isCompressed) {
					++a_summary.compressedRecords;
				}

				// Keep records in memory only for conflict/merge/NPC/asset-relevant types (cuts RAM >10x on JOJ!)
				if (NeedsSubrecordParse(sig)) {
					ParsedRecord rec{};
					rec.sig = sig;
					rec.key = ResolveFormKey(rawFid, a_mastersLower, a_summary.filenameLower);
					rec.flags = flags;
					rec.formVersion = fver;
					rec.wasCompressed = isCompressed;
					rec.recordFileOffset = static_cast<std::uint64_t>(pos);
					rec.recordRawSize = size;
					rec.sourcePlugin = a_summary.filenameLower;
					rec.loadOrderIndex = a_summary.loadIndex;

					const std::uint8_t*       payloadPtr = a_raw + pos;
					std::size_t               payloadSize = size;
					std::vector<std::uint8_t> inflatedBuf;

					if (isCompressed && size >= 4) {
						const std::uint32_t expectedSz = ReadU32(payloadPtr);
						const auto inf = InflateZlib(payloadPtr + 4, size - 4, expectedSz);
						if (inf.ok) {
							inflatedBuf = std::move(inf.data);
							payloadPtr = inflatedBuf.data();
							payloadSize = inflatedBuf.size();
						} else {
							payloadSize = 0;
						}
					}

					if (payloadSize >= 6) {
						ParseSubrecordsLight(payloadPtr, payloadSize, a_mastersLower, a_summary.filenameLower, rec);
					}
					a_summary.records.push_back(std::move(rec));
				}

				pos += size;
			}
		}

		void EvaluateEslEligibility(PluginSummary& a_s)
		{
			if (a_s.hedrVersion <= 0.0f) {
				a_s.eslStatus = EslStatus::IneligibleNoHeader;
				a_s.eslReason = "Missing HEDR subrecord";
				return;
			}
			const auto ext = ToLowerAscii(a_s.path.extension().string());
			if (a_s.isEsl || ext == ".esl") {
				a_s.eslStatus = EslStatus::AlreadyEsl;
				a_s.eslReason = "Plugin already carries ESL flag (0x0200)";
				return;
			}
			const bool          isAeExtended = (a_s.hedrVersion >= 1.709f);
			const std::uint32_t minRange = isAeExtended ? 0x000u : 0x800u;
			const std::uint32_t maxCount = isAeExtended ? 4096u : 2048u;

			if (a_s.newRecords == 0) {
				a_s.eslStatus = EslStatus::DirectFlaggable;
				a_s.eslReason = "Override-only plugin (0 new records) — safe to ESL-flag immediately";
			} else if (a_s.minNewLocalId >= minRange && a_s.maxNewLocalId <= 0xFFFu) {
				a_s.eslStatus = EslStatus::DirectFlaggable;
				a_s.eslReason = "All new FormIDs already inside ESL range — safe to ESL-flag without compacting";
			} else if (a_s.newRecords <= maxCount) {
				a_s.eslStatus = EslStatus::CompactableCandidate;
				a_s.eslReason = std::to_string(a_s.newRecords) + " new records (<=" + std::to_string(maxCount) + ") — compact FormIDs first, then ESL-flag";
			} else {
				a_s.eslStatus = EslStatus::IneligibleTooManyRecords;
				a_s.eslReason = std::to_string(a_s.newRecords) + " new records exceeds ESL limit (" + std::to_string(maxCount) + ")";
			}
		}
	}

	PluginSummary ParsePluginFile(
		const std::filesystem::path& a_path,
		std::uint32_t                a_loadIndex,
		bool                         a_enabled,
		const std::string&           a_ownerMod)
	{
		PluginSummary summary{};
		summary.filename = SafePathUtf8(a_path.filename());
		summary.filenameLower = ToLowerAscii(summary.filename);
		summary.ownerMod = a_ownerMod;
		summary.path = a_path;
		summary.loadIndex = a_loadIndex;
		summary.enabled = a_enabled;

		std::vector<std::uint8_t> raw;
		{
			std::ifstream in(a_path, std::ios::binary | std::ios::ate);
			if (!in) {
				summary.parseError = "Unable to open plugin file";
				return summary;
			}
			const auto sz = in.tellg();
			if (sz < 24) {
				summary.parseError = "Plugin smaller than 24-byte TES4 header";
				return summary;
			}
			summary.fileSizeBytes = static_cast<std::uint64_t>(sz);
			raw.resize(static_cast<std::size_t>(sz));
			in.seekg(0, std::ios::beg);
			in.read(reinterpret_cast<char*>(raw.data()), sz);
		}

		if (std::memcmp(raw.data(), "TES4", 4) != 0) {
			summary.parseError = "Missing TES4 header signature";
			return summary;
		}
		const std::uint32_t tes4Size = ReadU32(raw.data() + 4);
		const std::uint32_t tes4Flags = ReadU32(raw.data() + 8);
		summary.formVersion = ReadU16(raw.data() + 20);
		summary.isEsl = (tes4Flags & kFlagEsl) != 0;
		summary.isMaster = (tes4Flags & kFlagMaster) != 0 || ToLowerAscii(a_path.extension().string()) == ".esm";

		std::size_t pos = 24;
		if (pos + tes4Size > raw.size()) {
			summary.parseError = "Truncated TES4 header payload";
			return summary;
		}
		const std::size_t tes4End = pos + tes4Size;
		while (pos + 6 <= tes4End) {
			const std::string   ssig(reinterpret_cast<const char*>(raw.data() + pos), 4);
			const std::uint16_t ssz = ReadU16(raw.data() + pos + 4);
			pos += 6;
			if (pos + ssz > tes4End) {
				summary.parseError = "Truncated TES4 subrecord";
				return summary;
			}
			if (ssig == "HEDR" && ssz >= 12) {
				summary.hedrVersion = ReadF32(raw.data() + pos);
			} else if (ssig == "MAST" && ssz > 0) {
				std::string m = ReadZString(raw.data() + pos, ssz);
				summary.mastersLower.push_back(ToLowerAscii(m));
				summary.masters.push_back(std::move(m));
			}
			pos += ssz;
		}

		WalkGroup(raw.data(), tes4End, raw.size(), summary.mastersLower, summary);
		EvaluateEslEligibility(summary);
		return summary;
	}

	std::vector<PluginSummary> ParsePluginsParallel(
		const std::vector<LoadOrderEntry>& a_entries,
		std::uint32_t                      a_maxThreads)
	{
		std::vector<PluginSummary> results(a_entries.size());
		if (a_entries.empty()) {
			return results;
		}

		const std::uint32_t hw = std::max(1u, std::thread::hardware_concurrency());
		const std::uint32_t threadCount = std::min<std::uint32_t>(
			static_cast<std::uint32_t>(a_entries.size()),
			(a_maxThreads > 0) ? a_maxThreads : hw);

		if (threadCount <= 1) {
			for (std::size_t i = 0; i < a_entries.size(); ++i) {
				results[i] = ParsePluginFile(a_entries[i].diskPath, static_cast<std::uint32_t>(i), a_entries[i].enabled, a_entries[i].ownerMod);
			}
			return results;
		}

		std::atomic<std::size_t> nextIdx{ 0 };
		std::vector<std::thread> workers;
		workers.reserve(threadCount);
		for (std::uint32_t t = 0; t < threadCount; ++t) {
			workers.emplace_back([&]() {
				while (true) {
					const std::size_t idx = nextIdx.fetch_add(1, std::memory_order_relaxed);
					if (idx >= a_entries.size()) {
						break;
					}
					try {
						results[idx] = ParsePluginFile(
							a_entries[idx].diskPath,
							static_cast<std::uint32_t>(idx),
							a_entries[idx].enabled,
							a_entries[idx].ownerMod);
					} catch (const std::exception& e) {
						results[idx].filename = a_entries[idx].filename;
						results[idx].filenameLower = ToLowerAscii(a_entries[idx].filename);
						results[idx].parseError = e.what();
					}
				}
			});
		}
		for (auto& w : workers) {
			w.join();
		}
		return results;
	}

	std::vector<SubrecordRaw> ReadRecordSubrecordsOnDemand(
		const std::filesystem::path& a_pluginPath,
		std::uint64_t                a_payloadOffset,
		std::uint32_t                a_rawSize,
		bool                         a_wasCompressed)
	{
		std::vector<SubrecordRaw> out;
		if (a_rawSize == 0) {
			return out;
		}

		std::vector<std::uint8_t> buf(a_rawSize);
		{
			std::ifstream in(a_pluginPath, std::ios::binary);
			if (!in) {
				return out;
			}
			in.seekg(static_cast<std::streamoff>(a_payloadOffset), std::ios::beg);
			in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(a_rawSize));
			if (static_cast<std::uint32_t>(in.gcount()) != a_rawSize) {
				return out;
			}
		}

		const std::uint8_t*       ptr = buf.data();
		std::size_t               sz = buf.size();
		std::vector<std::uint8_t> inflated;

		if (a_wasCompressed) {
			if (sz < 4) {
				return out;
			}
			const std::uint32_t expectedSz = ReadU32(ptr);
			auto inf = InflateZlib(ptr + 4, sz - 4, expectedSz);
			if (!inf.ok) {
				return out;
			}
			inflated = std::move(inf.data);
			ptr = inflated.data();
			sz = inflated.size();
		}

		std::size_t   pos = 0;
		std::uint32_t pendingSize = 0;
		bool          hasPendingSize = false;
		while (pos + 6 <= sz) {
			std::string   ssig(reinterpret_cast<const char*>(ptr + pos), 4);
			std::uint32_t ssz = ReadU16(ptr + pos + 4);
			pos += 6;
			if (ssig == "XXXX" && ssz == 4 && pos + 4 <= sz) {
				pendingSize = ReadU32(ptr + pos);
				hasPendingSize = true;
				pos += 4;
				continue;
			}
			if (hasPendingSize) {
				ssz = pendingSize;
				hasPendingSize = false;
			}
			if (pos + ssz > sz) {
				break;
			}
			SubrecordRaw sub;
			sub.sig = std::move(ssig);
			sub.data.assign(ptr + pos, ptr + pos + ssz);
			out.push_back(std::move(sub));
			pos += ssz;
		}
		return out;
	}
}
