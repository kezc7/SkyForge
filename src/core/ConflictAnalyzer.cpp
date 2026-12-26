// SPDX-License-Identifier: GPL-3.0-or-later
#include "SkyForge/ConflictAnalyzer.hpp"

#include "SkyForge/AssetInspector.hpp"
#include "SkyForge/BsaParser.hpp"
#include "SkyForge/PluginParser.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <functional>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace SkyForge
{
	namespace
	{
		struct LooseFileItem
		{
			std::string           normPath;
			std::filesystem::path diskPath;
			std::uint64_t         sizeBytes{ 0 };
			bool                  isInspectable{ false };
		};

		[[nodiscard]] std::string FormatFaceGenHex(std::uint32_t a_localId)
		{
			char buf[16]{};
			std::snprintf(buf, sizeof(buf), "%08x", a_localId);
			return std::string{ buf };
		}

		[[nodiscard]] bool IsVanillaMasterName(const std::string& a_lower) noexcept
		{
			return a_lower == "skyrim.esm" || a_lower == "update.esm" ||
			       a_lower == "dawnguard.esm" || a_lower == "hearthfires.esm" ||
			       a_lower == "dragonborn.esm" || a_lower.starts_with("cc");
		}

		void DetectMasterCycles(
			const std::vector<PluginSummary>& a_plugins,
			std::vector<DiagnosticFinding>&   a_diags)
		{
			std::unordered_map<std::string, const PluginSummary*> byName;
			for (const auto& p : a_plugins) {
				if (p.enabled) {
					byName[p.filenameLower] = &p;
				}
			}

			std::unordered_map<std::string, int> state;
			std::function<bool(const std::string&)> dfs = [&](const std::string& a_node) -> bool {
				state[a_node] = 1;
				auto it = byName.find(a_node);
				if (it != byName.end()) {
					for (const auto& master : it->second->mastersLower) {
						if (!byName.contains(master)) {
							continue;
						}
						if (state[master] == 1) {
							a_diags.push_back({ Severity::Critical, "CYCLE", it->second->filename,
								"Circular master dependency involving '" + master + "'." });
							return true;
						}
						if (state[master] == 0 && dfs(master)) {
							return true;
						}
					}
				}
				state[a_node] = 2;
				return false;
			};

			for (const auto& p : a_plugins) {
				if (p.enabled && state[p.filenameLower] == 0) {
					(void)dfs(p.filenameLower);
				}
			}
		}

		void IndexVfsParallel(
			const DiscoveredEnvironment&               a_env,
			std::uint32_t                              a_threads,
			std::vector<BsaArchiveInfo>&               a_bsas,
			std::unordered_map<std::string, VfsEntry>& a_vfs,
			std::vector<ShadowedModInfo>&              a_shadowedMods,
			std::vector<DiagnosticFinding>&            a_diags,
			std::vector<AssetFinding>&                 a_assetFindings,
			std::uint32_t&                             a_assetsScanned,
			const AnalyzeOptions&                      a_opts)
		{
			// 1. Parallel BSA parsing
			a_bsas.resize(a_env.bsas.size());
			if (!a_env.bsas.empty()) {
				std::atomic<std::size_t> nextBsa{ 0 };
				const std::uint32_t tCount = std::min<std::uint32_t>(a_threads, static_cast<std::uint32_t>(a_env.bsas.size()));
				std::vector<std::thread> workers;
				workers.reserve(tCount);
				for (std::uint32_t t = 0; t < tCount; ++t) {
					workers.emplace_back([&]() {
						while (true) {
							const std::size_t i = nextBsa.fetch_add(1, std::memory_order_relaxed);
							if (i >= a_env.bsas.size()) break;
							try {
								auto info = InspectBsaArchive(a_env.bsas[i].path);
								info.ownerMod = a_env.bsas[i].ownerMod;
								info.priority = a_env.bsas[i].priority;
								a_bsas[i] = std::move(info);
							} catch (const std::exception& e) {
								a_bsas[i].filename = SafePathUtf8(a_env.bsas[i].path.filename());
								a_bsas[i].error = e.what();
							}
						}
					});
				}
				for (auto& w : workers) w.join();
			}

			for (const auto& info : a_bsas) {
				if (!info.isValid) {
					a_diags.push_back({ Severity::Error, "BSA", info.filename, "Invalid BSA archive: " + info.error });
					continue;
				}
				if (info.version == 104u) {
					a_diags.push_back({ Severity::Critical, "BSA", info.filename,
						"Oldrim LE BSA (v104) detected in '" + info.ownerMod + "' — causes startup CTD on Skyrim SE/AE. Repack to v105!" });
					a_assetFindings.push_back({ Severity::Critical, "BSA", SafePathUtf8(info.path), info.ownerMod,
						"Legacy BSA v104 format (must be v105 for SSE/AE)." });
				}
				for (const auto& fpath : info.filePaths) {
					VfsSource src{ info.ownerMod, info.path, true, info.priority, 0 };
					auto& entry = a_vfs[fpath];
					if (entry.normalizedPath.empty()) {
						entry.normalizedPath = fpath;
						entry.winner = std::move(src);
					} else {
						entry.losers.push_back(std::move(entry.winner));
						entry.winner = std::move(src);
					}
				}
			}

			// 2. Parallel MO2 mod directory scanning (collect file lists per mod, then merge sequentially by priority)
			std::vector<std::vector<LooseFileItem>> perModFiles(a_env.vfsRoots.size());
			if (!a_env.vfsRoots.empty()) {
				std::atomic<std::size_t> nextMod{ 0 };
				const std::uint32_t tCount = std::min<std::uint32_t>(a_threads, static_cast<std::uint32_t>(a_env.vfsRoots.size()));
				std::vector<std::thread> workers;
				workers.reserve(tCount);
				for (std::uint32_t t = 0; t < tCount; ++t) {
					workers.emplace_back([&]() {
						while (true) {
							const std::size_t i = nextMod.fetch_add(1, std::memory_order_relaxed);
							if (i >= a_env.vfsRoots.size()) break;
							const auto& root = a_env.vfsRoots[i];
							std::error_code ec;
							if (!std::filesystem::is_directory(root.rootPath, ec)) continue;
							auto& outVec = perModFiles[i];
							try {
								std::filesystem::recursive_directory_iterator it(
									root.rootPath,
									std::filesystem::directory_options::skip_permission_denied,
									ec);
								const std::filesystem::recursive_directory_iterator end;
								while (!ec && it != end) {
									std::error_code itemEc;
									if (it->is_regular_file(itemEc) && !itemEc) {
										const auto ext = ToLowerAscii(SafePathUtf8(it->path().extension()));
										if (ext == ".dds" || ext == ".nif" || ext == ".pex" || ext == ".hkx" ||
										    ext == ".tri" || ext == ".wav" || ext == ".fuz" || ext == ".swf") {
											const auto rel = std::filesystem::relative(it->path(), root.rootPath, itemEc);
											if (!itemEc) {
												outVec.push_back(LooseFileItem{
													NormalizeAssetPath(SafePathUtf8(rel)),
													it->path(),
													it->file_size(itemEc),
													(ext == ".dds" || ext == ".nif")
												});
											}
										}
									}
									it.increment(ec);
									if (ec) {
										ec.clear();
										break;
									}
								}
							} catch (...) {
							}
						}
					});
				}
				for (auto& w : workers) w.join();
			}

			// Sequential priority merge (exact MO2 USVFS winning order)
			std::unordered_map<std::string, std::uint32_t> modTotalFiles;
			for (std::size_t i = 0; i < a_env.vfsRoots.size(); ++i) {
				const auto& root = a_env.vfsRoots[i];
				modTotalFiles[root.name] = static_cast<std::uint32_t>(perModFiles[i].size());
				for (const auto& item : perModFiles[i]) {
					VfsSource src{ root.name, item.diskPath, false, 100000u + root.priority, item.sizeBytes };
					auto& slot = a_vfs[item.normPath];
					if (slot.normalizedPath.empty()) {
						slot.normalizedPath = item.normPath;
						slot.winner = std::move(src);
					} else {
						slot.losers.push_back(std::move(slot.winner));
						slot.winner = std::move(src);
					}
				}
			}

			// Compute shadowed / 100% overwritten MO2 mods
			std::unordered_map<std::string, std::uint32_t> modWinningFiles;
			for (const auto& [_, entry] : a_vfs) {
				if (!entry.winner.isBsa) {
					++modWinningFiles[entry.winner.owner];
				}
			}
			for (const auto& root : a_env.vfsRoots) {
				if (root.name == "Base Game" || root.name == "Data" || root.name == "Overwrite") {
					continue;
				}
				const std::uint32_t total = modTotalFiles[root.name];
				if (total == 0) {
					continue;
				}
				const std::uint32_t won = modWinningFiles.contains(root.name) ? modWinningFiles[root.name] : 0u;
				const std::uint32_t lost = (total > won) ? (total - won) : 0u;
				if (lost > 0) {
					const float pct = (static_cast<float>(lost) / static_cast<float>(total)) * 100.0f;
					if (pct >= 99.9f || lost >= 25u) {
						a_shadowedMods.push_back(ShadowedModInfo{ root.name, total, lost, pct, root.hasPlugins });
					}
				}
			}
			std::sort(a_shadowedMods.begin(), a_shadowedMods.end(), [](const auto& a, const auto& b) {
				if (a.shadowedPct != b.shadowedPct) return a.shadowedPct > b.shadowedPct;
				return a.overwrittenFiles > b.overwrittenFiles;
			});

			// 3. Parallel DDS / NIF inspection on winning loose assets (capped cleanly for huge modlists)
			if (a_opts.scanAssets && a_opts.maxAssetChecks > 0) {
				std::vector<const VfsEntry*> toCheck;
				toCheck.reserve(std::min<std::size_t>(a_vfs.size(), a_opts.maxAssetChecks));
				for (const auto& [_, entry] : a_vfs) {
					if (entry.winner.isBsa) continue;
					const auto& p = entry.normalizedPath;
					if (p.ends_with(".dds") || p.ends_with(".nif")) {
						toCheck.push_back(&entry);
						if (toCheck.size() >= a_opts.maxAssetChecks) break;
					}
				}
				a_assetsScanned = static_cast<std::uint32_t>(toCheck.size());

				if (!toCheck.empty()) {
					std::atomic<std::size_t> nextAsset{ 0 };
					std::mutex               findMutex;
					const std::uint32_t tCount = std::min<std::uint32_t>(a_threads, static_cast<std::uint32_t>(toCheck.size()));
					std::vector<std::thread> workers;
					workers.reserve(tCount);
					for (std::uint32_t t = 0; t < tCount; ++t) {
						workers.emplace_back([&]() {
							std::vector<AssetFinding> local;
							while (true) {
								const std::size_t idx = nextAsset.fetch_add(1, std::memory_order_relaxed);
								if (idx >= toCheck.size()) break;
								try {
									auto f = InspectAssetFile(toCheck[idx]->winner.diskPath, toCheck[idx]->winner.owner);
									for (auto& item : f) {
										item.assetPath = toCheck[idx]->normalizedPath;
										local.push_back(std::move(item));
									}
								} catch (...) {
								}
							}
							if (!local.empty()) {
								std::lock_guard<std::mutex> lock(findMutex);
								for (auto& item : local) {
									a_assetFindings.push_back(std::move(item));
								}
							}
						});
					}
					for (auto& w : workers) w.join();
				}
			}
		}

		[[nodiscard]] std::uint32_t ComputeHealthScore(const AnalysisReport& a_report) noexcept
		{
			int crit = 0, err = 0, warn = 0;
			for (const auto& d : a_report.diagnostics) {
				if (d.severity == Severity::Critical) ++crit;
				else if (d.severity == Severity::Error) ++err;
				else if (d.severity == Severity::Warning) ++warn;
			}
			for (const auto& f : a_report.assetFindings) {
				if (f.severity == Severity::Critical) ++crit;
				else if (f.severity == Severity::Error) ++err;
				else if (f.severity == Severity::Warning) ++warn;
			}
			// Bounded deduction curve so mega-lists still differentiate cleanly (0..100)
			const int penalty =
				std::min(60, crit * 12) +
				std::min(25, err * 3) +
				std::min(15, warn);
			return static_cast<std::uint32_t>(std::clamp(100 - penalty, 0, 100));
		}
	}

	AnalyzedWorkspace AnalyzeEnvironment(
		const DiscoveredEnvironment& a_env,
		const AnalyzeOptions&        a_opts)
	{
		const auto t0 = std::chrono::steady_clock::now();

		AnalyzedWorkspace ws{};
		auto& rep = ws.report;
		rep.targetPath = SafePathUtf8(a_env.rootPath);
		rep.profileName = a_env.profileName;
		rep.mode = a_env.mode;
		rep.enabledModsCount = static_cast<std::uint32_t>(a_env.vfsRoots.size());

		const std::uint32_t hw = std::max(1u, std::thread::hardware_concurrency());
		rep.threadsUsed = (a_opts.maxThreads > 0) ? a_opts.maxThreads : hw;

		// 1. Parallel TES5 plugin parsing (Pass 1 lightweight)
		rep.plugins = ParsePluginsParallel(a_env.plugins, rep.threadsUsed);

		// 2. Parallel BSA + Loose VFS indexing & parallel asset forensics
		IndexVfsParallel(
			a_env,
			rep.threadsUsed,
			rep.bsas,
			ws.vfs,
			rep.shadowedMods,
			rep.diagnostics,
			rep.assetFindings,
			rep.assetsScanned,
			a_opts);

		rep.totalBsaFiles = static_cast<std::uint32_t>(rep.bsas.size());
		rep.totalVfsFiles = static_cast<std::uint32_t>(ws.vfs.size());
		for (const auto& [_, entry] : ws.vfs) {
			if (!entry.losers.empty()) {
				++rep.totalVfsOverrides;
			}
		}

		// 3. Load-order master validation & ESL slot savings
		std::unordered_map<std::string, std::uint32_t> enabledIndex;
		std::unordered_map<std::string, std::string>   pluginOwner;
		for (const auto& p : rep.plugins) {
			pluginOwner[p.filenameLower] = p.ownerMod;
			if (!p.enabled) continue;
			if (p.isEsl) {
				++rep.eslSlotCount;
			} else {
				++rep.fullSlotCount;
				if (p.eslStatus == EslStatus::DirectFlaggable) {
					++rep.directFlaggableCount;
				} else if (p.eslStatus == EslStatus::CompactableCandidate) {
					++rep.compactableCount;
				}
			}
			enabledIndex[p.filenameLower] = p.loadIndex;
		}
		if (rep.fullSlotCount > 254u) {
			rep.diagnostics.push_back({ Severity::Critical, "SLOTS", "Load Order",
				"Exceeded 254 full plugin limit (" + std::to_string(rep.fullSlotCount) + "). " +
				std::to_string(rep.directFlaggableCount) + " are directly ESL-flaggable!" });
		}
		if (rep.eslSlotCount > 4096u) {
			rep.diagnostics.push_back({ Severity::Critical, "SLOTS", "Load Order",
				"Exceeded 4096 ESL light plugin limit (" + std::to_string(rep.eslSlotCount) + ")." });
		}

		for (const auto& p : rep.plugins) {
			if (!p.enabled) continue;
			if (!p.parseError.empty()) {
				rep.diagnostics.push_back({ Severity::Error, "PLUGIN", p.filename, p.parseError });
			}
			if (p.formVersion > 0 && p.formVersion < 44) {
				rep.diagnostics.push_back({ Severity::Warning, "FORM43", p.filename,
					"Oldrim Form Version " + std::to_string(p.formVersion) + " (SSE/AE expects 44). Owner mod: " + p.ownerMod });
			}
			for (const auto& m : p.masters) {
				const auto mlow = ToLowerAscii(m);
				auto it = enabledIndex.find(mlow);
				if (it == enabledIndex.end()) {
					rep.diagnostics.push_back({ Severity::Critical, "MASTER", p.filename,
						"Missing required master '" + m + "'." });
				} else if (it->second > p.loadIndex) {
					rep.diagnostics.push_back({ Severity::Critical, "MASTER", p.filename,
						"Master '" + m + "' loads AFTER dependent plugin '" + p.filename + "'." });
				}
			}
		}
		DetectMasterCycles(rep.plugins, rep.diagnostics);

		// 4. Canonical record conflict stacks
		for (const auto& p : rep.plugins) {
			if (!p.enabled) continue;
			rep.totalRecordsParsed += p.totalRecords;
			for (const auto& rec : p.records) {
				if (rec.sig == "TES4" || rec.key.master.empty()) continue;
				ws.recordStacks[rec.key].push_back(&rec);
			}
		}

		// Track pairwise conflict counts across plugins (then project top 20 into SVG matrix)
		std::unordered_map<std::string, std::uint32_t> totalConflictsByPlugin;
		std::unordered_map<std::string, std::unordered_map<std::string, std::uint32_t>> pairCounts;
		std::unordered_set<std::string> reportedMissingAssets;

		for (const auto& [key, stack] : ws.recordStacks) {
			if (stack.empty()) continue;
			const auto* winner = stack.back();

			if (stack.size() >= 2) {
				ConflictRecord cr{};
				cr.key = key;
				cr.sig = winner->sig;
				cr.editorId = winner->editorId;
				cr.fullName = winner->fullName;
				for (const auto* r : stack) {
					cr.plugins.push_back(r->sourcePlugin);
					++totalConflictsByPlugin[r->sourcePlugin];
				}

				if (winner->sig == "LVLI" || winner->sig == "LVLN" || winner->sig == "LVSP") {
					std::set<std::string> uniq;
					for (const auto* r : stack) {
						for (const auto& e : r->lvloEntries) {
							uniq.insert(FormatFormKey(e.item) + ":" + std::to_string(e.level));
						}
					}
					if (uniq.size() > winner->lvloEntries.size()) {
						cr.mergeableLvli = true;
						cr.summary = "Leveled list drops earlier entries — mergeable in SkyForge_Patch.esp.";
					}
				}
				if (winner->sig == "ARMO" || winner->sig == "WEAP" || winner->sig == "NPC_") {
					std::set<FormKey> uniqKw;
					for (const auto* r : stack) {
						for (const auto& kw : r->keywords) uniqKw.insert(kw);
					}
					if (uniqKw.size() > winner->keywords.size()) {
						cr.mergeableKeywords = true;
						cr.summary += (cr.summary.empty() ? "" : " ") +
							std::string("Keyword loss — mergeable in SkyForge_Patch.esp.");
					}
				}
				if (winner->sig == "CONT" || winner->sig == "NPC_") {
					std::set<std::string> uniqItems;
					for (const auto* r : stack) {
						for (const auto& c : r->cntoEntries) {
							uniqItems.insert(FormatFormKey(c.item) + ":" + std::to_string(c.count));
						}
					}
					if (uniqItems.size() > winner->cntoEntries.size()) {
						cr.mergeableCnto = true;
						cr.summary += (cr.summary.empty() ? "" : " ") +
							std::string("Inventory/container entry dropped — mergeable in SkyForge_Patch.esp.");
					}
				}
				if (cr.summary.empty()) {
					cr.summary = std::to_string(stack.size()) + " plugins modify (winner: " + winner->sourcePlugin + ").";
				}

				for (std::size_t a = 0; a < stack.size(); ++a) {
					for (std::size_t b = a + 1; b < stack.size(); ++b) {
						const auto& pa = stack[a]->sourcePlugin;
						const auto& pb = stack[b]->sourcePlugin;
						if (pa == pb) continue;
						++pairCounts[pa][pb];
						++pairCounts[pb][pa];
					}
				}
				rep.conflicts.push_back(std::move(cr));
			}

			// Dark-Face / Black-Face Predictor for non-vanilla NPC_ winners
			if (winner->sig == "NPC_" && stack.size() >= 2 && !IsVanillaMasterName(winner->sourcePlugin)) {
				const std::string hex = FormatFaceGenHex(key.localId);
				const std::string fgNif = NormalizeAssetPath("meshes\\actors\\character\\facegendata\\facegeom\\" + key.master + "\\" + hex + ".nif");
				const std::string fgDds = NormalizeAssetPath("textures\\actors\\character\\facegendata\\facetint\\" + key.master + "\\" + hex + ".dds");
				auto nifIt = ws.vfs.find(fgNif);
				auto ddsIt = ws.vfs.find(fgDds);
				const std::string winOwner = ToLowerAscii(pluginOwner[winner->sourcePlugin]);
				const std::string winStem = ToLowerAscii(winner->sourcePlugin.substr(0, winner->sourcePlugin.find_last_of('.')));

				if (nifIt != ws.vfs.end()) {
					const std::string nifOwner = ToLowerAscii(nifIt->second.winner.owner);
					const bool matchesOwner = (!winOwner.empty() && nifOwner == winOwner) ||
					                          nifOwner.contains(winStem) ||
					                          nifOwner == "base game" || nifOwner == "data";
					if (!matchesOwner) {
						rep.diagnostics.push_back({ Severity::Warning, "DARKFACE",
							winner->editorId.empty() ? FormatFormKey(key) : winner->editorId,
							"NPC winner '" + winner->sourcePlugin + "' (" + pluginOwner[winner->sourcePlugin] +
							") differs from FaceGen mesh owner '" + nifIt->second.winner.owner + "'." });
					}
				} else if (ddsIt == ws.vfs.end()) {
					rep.diagnostics.push_back({ Severity::Warning, "DARKFACE",
						winner->editorId.empty() ? FormatFormKey(key) : winner->editorId,
						"Overridden NPC_ has no FaceGen NIF/DDS in VFS (" + fgNif + ")." });
				}
			}

			// Dangling asset reference tracer (non-vanilla plugin winners)
			if (!IsVanillaMasterName(winner->sourcePlugin)) {
				for (const auto& apath : winner->assetPaths) {
					if (ws.vfs.contains(apath) || reportedMissingAssets.contains(apath)) continue;
					reportedMissingAssets.insert(apath);
					rep.assetFindings.push_back({ Severity::Error, "MISSING", apath, winner->sourcePlugin,
						"Referenced by " + winner->sig + " " + FormatFormKey(key) + " but missing from Loose + BSA VFS." });
				}
			}
		}

		// Sort conflicts so auto-mergeable & multi-way conflicts come first in reports
		std::sort(rep.conflicts.begin(), rep.conflicts.end(), [](const auto& a, const auto& b) {
			const int ma = (a.mergeableLvli || a.mergeableKeywords || a.mergeableCnto) ? 1 : 0;
			const int mb = (b.mergeableLvli || b.mergeableKeywords || b.mergeableCnto) ? 1 : 0;
			if (ma != mb) return ma > mb;
			return a.plugins.size() > b.plugins.size();
		});

		// Sort diagnostics & asset findings by severity descending
		std::sort(rep.diagnostics.begin(), rep.diagnostics.end(), [](const auto& a, const auto& b) {
			return static_cast<int>(a.severity) > static_cast<int>(b.severity);
		});
		std::sort(rep.assetFindings.begin(), rep.assetFindings.end(), [](const auto& a, const auto& b) {
			return static_cast<int>(a.severity) > static_cast<int>(b.severity);
		});

		// Build Top-20 most-conflicting plugins SVG heatmap matrix
		std::vector<std::pair<std::string, std::uint32_t>> ranked(totalConflictsByPlugin.begin(), totalConflictsByPlugin.end());
		std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
			return a.second > b.second;
		});
		const std::size_t matN = std::min<std::size_t>(ranked.size(), 20);
		rep.conflictMatrix.reserve(matN);
		for (std::size_t i = 0; i < matN; ++i) {
			std::vector<std::uint32_t> row(matN, 0);
			auto pit = pairCounts.find(ranked[i].first);
			if (pit != pairCounts.end()) {
				for (std::size_t j = 0; j < matN; ++j) {
					if (auto jit = pit->second.find(ranked[j].first); jit != pit->second.end()) {
						row[j] = jit->second;
					}
				}
			}
			rep.conflictMatrix.emplace_back(ranked[i].first, std::move(row));
		}

		rep.healthScore = ComputeHealthScore(rep);
		const auto t1 = std::chrono::steady_clock::now();
		rep.elapsedMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
		return ws;
	}
}
