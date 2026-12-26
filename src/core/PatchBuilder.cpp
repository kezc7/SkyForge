// SPDX-License-Identifier: GPL-3.0-or-later
#include "SkyForge/PatchBuilder.hpp"

#include "SkyForge/PluginParser.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <unordered_map>

namespace SkyForge
{
	namespace
	{
		void AppendU16(std::vector<std::uint8_t>& a_buf, std::uint16_t a_v)
		{
			const auto* p = reinterpret_cast<const std::uint8_t*>(&a_v);
			a_buf.insert(a_buf.end(), p, p + 2);
		}

		void AppendU32(std::vector<std::uint8_t>& a_buf, std::uint32_t a_v)
		{
			const auto* p = reinterpret_cast<const std::uint8_t*>(&a_v);
			a_buf.insert(a_buf.end(), p, p + 4);
		}

		void AppendI32(std::vector<std::uint8_t>& a_buf, std::int32_t a_v)
		{
			const auto* p = reinterpret_cast<const std::uint8_t*>(&a_v);
			a_buf.insert(a_buf.end(), p, p + 4);
		}

		void AppendF32(std::vector<std::uint8_t>& a_buf, float a_v)
		{
			const auto* p = reinterpret_cast<const std::uint8_t*>(&a_v);
			a_buf.insert(a_buf.end(), p, p + 4);
		}

		void AppendTag(std::vector<std::uint8_t>& a_buf, const char a_tag[4])
		{
			a_buf.insert(a_buf.end(), a_tag, a_tag + 4);
		}

		void AppendSubrecord(std::vector<std::uint8_t>& a_buf, const std::string& a_sig, const std::vector<std::uint8_t>& a_data)
		{
			AppendTag(a_buf, a_sig.c_str());
			AppendU16(a_buf, static_cast<std::uint16_t>(a_data.size()));
			a_buf.insert(a_buf.end(), a_data.begin(), a_data.end());
		}

		void AppendSubrecordZStr(std::vector<std::uint8_t>& a_buf, const char a_sig[4], const std::string& a_s)
		{
			std::vector<std::uint8_t> d(a_s.begin(), a_s.end());
			d.push_back(0);
			AppendSubrecord(a_buf, a_sig, d);
		}

		[[nodiscard]] std::uint32_t EncodeFormKey(
			const FormKey&                                  a_key,
			std::vector<std::string>&                       a_mastersOrdered,
			std::unordered_map<std::string, std::uint32_t>& a_masterIndex)
		{
			if (a_key.master.empty()) {
				return 0;
			}
			auto it = a_masterIndex.find(a_key.master);
			if (it == a_masterIndex.end()) {
				const auto idx = static_cast<std::uint32_t>(a_mastersOrdered.size());
				a_mastersOrdered.push_back(a_key.master);
				it = a_masterIndex.emplace(a_key.master, idx).first;
			}
			return ((it->second & 0xFFu) << 24) | (a_key.localId & 0x00FFFFFFu);
		}

		[[nodiscard]] std::vector<std::uint8_t> BuildRecordBytes(
			const std::string&               a_sig,
			std::uint32_t                    a_formId,
			std::uint32_t                    a_flags,
			const std::vector<std::uint8_t>& a_payload)
		{
			std::vector<std::uint8_t> out;
			out.reserve(24 + a_payload.size());
			AppendTag(out, a_sig.c_str());
			AppendU32(out, static_cast<std::uint32_t>(a_payload.size()));
			AppendU32(out, a_flags & ~0x00040000u);
			AppendU32(out, a_formId);
			AppendU32(out, 0);
			AppendU16(out, 44);
			AppendU16(out, 0);
			out.insert(out.end(), a_payload.begin(), a_payload.end());
			return out;
		}
	}

	PatchSummary SynthesizeConflictPatch(
		const AnalyzedWorkspace&     a_workspace,
		const std::filesystem::path& a_outputPath)
	{
		PatchSummary summary{};
		summary.outputPath = a_outputPath;

		std::unordered_map<std::string, std::string>           niceNames;
		std::unordered_map<std::string, std::filesystem::path> pluginPaths;
		for (const auto& p : a_workspace.report.plugins) {
			niceNames[p.filenameLower] = p.filename;
			pluginPaths[p.filenameLower] = p.path;
		}

		std::vector<std::string>                                      mastersLower;
		std::unordered_map<std::string, std::uint32_t>                masterIdx;
		std::map<std::string, std::vector<std::vector<std::uint8_t>>> groups;

		for (const auto& conflict : a_workspace.report.conflicts) {
			if (!conflict.mergeableLvli && !conflict.mergeableKeywords && !conflict.mergeableCnto) {
				continue;
			}
			auto sit = a_workspace.recordStacks.find(conflict.key);
			if (sit == a_workspace.recordStacks.end() || sit->second.size() < 2) {
				continue;
			}
			const auto& stack = sit->second;
			const auto* winner = stack.back();

			// Pass-2 on-demand read of winning record's subrecords (strictly read-only!)
			auto ppIt = pluginPaths.find(winner->sourcePlugin);
			if (ppIt == pluginPaths.end()) {
				continue;
			}
			const auto winnerSubs = ReadRecordSubrecordsOnDemand(
				ppIt->second,
				winner->recordFileOffset,
				winner->recordRawSize,
				winner->wasCompressed);

			std::vector<std::uint8_t> payload;
			for (const auto& sub : winnerSubs) {
				if (conflict.mergeableLvli && (sub.sig == "LVLO" || sub.sig == "LLCT")) continue;
				if (conflict.mergeableKeywords && (sub.sig == "KWDA" || sub.sig == "KSIZ")) continue;
				if (conflict.mergeableCnto && (sub.sig == "CNTO" || sub.sig == "COCT")) continue;
				AppendSubrecord(payload, sub.sig, sub.data);
			}

			if (conflict.mergeableLvli) {
				std::vector<LvloEntry> merged;
				std::set<std::string>  seen;
				for (const auto* r : stack) {
					for (const auto& e : r->lvloEntries) {
						const auto k = FormatFormKey(e.item) + ":" + std::to_string(e.level);
						if (seen.insert(k).second) {
							merged.push_back(e);
						}
					}
				}
				std::vector<std::uint8_t> llctData{ static_cast<std::uint8_t>(std::min<std::size_t>(merged.size(), 255)) };
				AppendSubrecord(payload, "LLCT", llctData);
				for (const auto& e : merged) {
					std::vector<std::uint8_t> d;
					AppendU16(d, e.level);
					AppendU16(d, 0);
					AppendU32(d, EncodeFormKey(e.item, mastersLower, masterIdx));
					AppendU16(d, e.count);
					d.push_back(e.rawTail[0]);
					d.push_back(e.rawTail[1]);
					AppendSubrecord(payload, "LVLO", d);
				}
				++summary.mergedLvliCount;
			}

			if (conflict.mergeableKeywords) {
				std::vector<FormKey> mergedKw;
				std::set<FormKey>    seenKw;
				for (const auto* r : stack) {
					for (const auto& kw : r->keywords) {
						if (seenKw.insert(kw).second) {
							mergedKw.push_back(kw);
						}
					}
				}
				std::vector<std::uint8_t> ksizData;
				AppendU32(ksizData, static_cast<std::uint32_t>(mergedKw.size()));
				AppendSubrecord(payload, "KSIZ", ksizData);

				std::vector<std::uint8_t> kwdaData;
				for (const auto& kw : mergedKw) {
					AppendU32(kwdaData, EncodeFormKey(kw, mastersLower, masterIdx));
				}
				AppendSubrecord(payload, "KWDA", kwdaData);
				++summary.mergedKeywordCount;
			}

			if (conflict.mergeableCnto) {
				std::vector<CntoEntry> mergedItems;
				std::set<std::string>  seenItems;
				for (const auto* r : stack) {
					for (const auto& c : r->cntoEntries) {
						const auto k = FormatFormKey(c.item) + ":" + std::to_string(c.count);
						if (seenItems.insert(k).second) {
							mergedItems.push_back(c);
						}
					}
				}
				std::vector<std::uint8_t> coctData;
				AppendU32(coctData, static_cast<std::uint32_t>(mergedItems.size()));
				AppendSubrecord(payload, "COCT", coctData);

				for (const auto& c : mergedItems) {
					std::vector<std::uint8_t> d;
					AppendU32(d, EncodeFormKey(c.item, mastersLower, masterIdx));
					AppendI32(d, c.count);
					AppendSubrecord(payload, "CNTO", d);
				}
				++summary.mergedCntoCount;
			}

			const std::uint32_t outFormId = EncodeFormKey(conflict.key, mastersLower, masterIdx);
			groups[winner->sig].push_back(BuildRecordBytes(winner->sig, outFormId, winner->flags, payload));
			++summary.totalPatchedRecords;
		}

		for (const auto& ml : mastersLower) {
			if (auto it = niceNames.find(ml); it != niceNames.end()) {
				summary.masters.push_back(it->second);
			} else {
				summary.masters.push_back(ml);
			}
		}

		const std::uint32_t numRecsAndGroups = static_cast<std::uint32_t>(groups.size()) + summary.totalPatchedRecords;
		std::vector<std::uint8_t> tes4Payload;
		std::vector<std::uint8_t> hedr;
		AppendF32(hedr, 1.70f);
		AppendU32(hedr, numRecsAndGroups);
		AppendU32(hedr, 0x00000800u);
		AppendSubrecord(tes4Payload, "HEDR", hedr);
		AppendSubrecordZStr(tes4Payload, "CNAM", "SkyForge v2.0.0 Auto-Patcher");
		AppendSubrecordZStr(tes4Payload, "SNAM", "Synthesized ESL conflict-resolution patch (LVLI, KWDA, CNTO).");
		for (const auto& m : summary.masters) {
			AppendSubrecordZStr(tes4Payload, "MAST", m);
			AppendSubrecord(tes4Payload, "DATA", std::vector<std::uint8_t>(8, 0));
		}

		std::vector<std::uint8_t> outFile = BuildRecordBytes("TES4", 0, 0x00000200u, tes4Payload);

		for (const auto& [sig, recs] : groups) {
			std::size_t bodySize = 0;
			for (const auto& r : recs) bodySize += r.size();
			AppendTag(outFile, "GRUP");
			AppendU32(outFile, static_cast<std::uint32_t>(24 + bodySize));
			AppendTag(outFile, sig.c_str());
			AppendU32(outFile, 0);
			AppendU32(outFile, 0);
			AppendU32(outFile, 0);
			for (const auto& r : recs) outFile.insert(outFile.end(), r.begin(), r.end());
		}

		std::filesystem::create_directories(a_outputPath.parent_path());
		{
			std::ofstream out(a_outputPath, std::ios::binary | std::ios::trunc);
			if (!out) {
				return summary;
			}
			out.write(reinterpret_cast<const char*>(outFile.data()), static_cast<std::streamsize>(outFile.size()));
		}
		summary.generated = true;
		summary.fileSizeBytes = outFile.size();
		return summary;
	}
}
