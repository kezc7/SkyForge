// SPDX-License-Identifier: GPL-3.0-or-later
#include "SkyForge/ReportGenerator.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace SkyForge
{
	namespace
	{
		constexpr std::size_t kMaxTableRows = 600;

		[[nodiscard]] std::string EscapeHtml(std::string_view a_s)
		{
			std::string out;
			out.reserve(a_s.size());
			for (char c : a_s) {
				switch (c) {
				case '&': out += "&amp;"; break;
				case '<': out += "&lt;"; break;
				case '>': out += "&gt;"; break;
				case '"': out += "&quot;"; break;
				case '\'': out += "&#39;"; break;
				default: out.push_back(c); break;
				}
			}
			return out;
		}

		[[nodiscard]] std::string EscapeJson(std::string_view a_s)
		{
			std::string out;
			out.reserve(a_s.size());
			for (unsigned char c : a_s) {
				switch (c) {
				case '\\': out += "\\\\"; break;
				case '"':  out += "\\\""; break;
				case '\n': out += "\\n"; break;
				case '\r': out += "\\r"; break;
				case '\t': out += "\\t"; break;
				default:
					if (c < 0x20) {
						char buf[8]{};
						std::snprintf(buf, sizeof(buf), "\\u%04x", c);
						out += buf;
					} else {
						out.push_back(static_cast<char>(c));
					}
					break;
				}
			}
			return out;
		}

		[[nodiscard]] std::string SeverityClass(Severity a_sev)
		{
			switch (a_sev) {
			case Severity::Critical: return "crit";
			case Severity::Error:    return "err";
			case Severity::Warning:  return "warn";
			default:                 return "info";
			}
		}

		[[nodiscard]] std::string BuildSvgMatrix(const AnalysisReport& a_r)
		{
			const std::size_t n = std::min<std::size_t>(a_r.conflictMatrix.size(), 20);
			if (n == 0) {
				return "<p class=\"muted\">No multi-plugin conflicts detected.</p>";
			}
			const int cell = 28;
			const int labelW = 210;
			const int labelH = 155;
			const int w = labelW + static_cast<int>(n) * cell + 24;
			const int h = labelH + static_cast<int>(n) * cell + 24;

			std::uint32_t maxVal = 1;
			for (std::size_t i = 0; i < n; ++i) {
				for (std::size_t j = 0; j < n; ++j) {
					if (j < a_r.conflictMatrix[i].second.size()) {
						maxVal = std::max(maxVal, a_r.conflictMatrix[i].second[j]);
					}
				}
			}

			std::ostringstream svg;
			svg << "<svg viewBox=\"0 0 " << w << " " << h << "\" class=\"matrix-svg\" xmlns=\"http://www.w3.org/2000/svg\">";
			for (std::size_t j = 0; j < n; ++j) {
				const int x = labelW + static_cast<int>(j) * cell + 14;
				const int y = labelH - 8;
				svg << "<text x=\"" << x << "\" y=\"" << y << "\" transform=\"rotate(-45 " << x << " " << y
				    << ")\" fill=\"#9fb0c8\" font-size=\"10\" font-family=\"Consolas,monospace\">"
				    << EscapeHtml(a_r.conflictMatrix[j].first) << "</text>";
			}
			for (std::size_t i = 0; i < n; ++i) {
				const int y = labelH + static_cast<int>(i) * cell;
				svg << "<text x=\"" << (labelW - 8) << "\" y=\"" << (y + 18)
				    << "\" text-anchor=\"end\" fill=\"#cbd5e1\" font-size=\"10\" font-family=\"Consolas,monospace\">"
				    << EscapeHtml(a_r.conflictMatrix[i].first) << "</text>";
				for (std::size_t j = 0; j < n; ++j) {
					const std::uint32_t v = (j < a_r.conflictMatrix[i].second.size()) ? a_r.conflictMatrix[i].second[j] : 0;
					const int x = labelW + static_cast<int>(j) * cell;
					std::string fill = "#162033";
					if (i == j) {
						fill = "#0f172a";
					} else if (v > 0) {
						const double ratio = static_cast<double>(v) / static_cast<double>(maxVal);
						if (ratio > 0.66) fill = "#e05a47";
						else if (ratio > 0.33) fill = "#d99b26";
						else fill = "#2c7da0";
					}
					svg << "<rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << (cell - 2) << "\" height=\"" << (cell - 2)
					    << "\" rx=\"4\" fill=\"" << fill << "\"><title>"
					    << EscapeHtml(a_r.conflictMatrix[i].first) << " vs " << EscapeHtml(a_r.conflictMatrix[j].first)
					    << ": " << v << " shared override(s)</title></rect>";
					if (v > 0 && i != j && v < 1000) {
						svg << "<text x=\"" << (x + 13) << "\" y=\"" << (y + 18)
						    << "\" text-anchor=\"middle\" fill=\"#f8fafc\" font-size=\"9\" font-weight=\"700\">" << v << "</text>";
					}
				}
			}
			svg << "</svg>";
			return svg.str();
		}

		void WriteCapNote(std::ofstream& out, std::size_t shown, std::size_t total)
		{
			if (total > shown) {
				out << "<p class=\"muted\">Showing top <b>" << shown << "</b> of <b>" << total
				    << "</b> entries — complete dataset saved in <code>SkyForge_Report.json</code>.</p>";
			}
		}
	}

	bool WriteHtmlAtlasReport(const AnalysisReport& a_report, const std::filesystem::path& a_outputPath)
	{
		std::filesystem::create_directories(a_outputPath.parent_path());
		std::ofstream out(a_outputPath, std::ios::binary | std::ios::trunc);
		if (!out) {
			return false;
		}

		const std::string healthColor = (a_report.healthScore >= 85) ? "#34d399"
		                              : (a_report.healthScore >= 60) ? "#f59e0b"
		                                                             : "#f87171";

		out << R"(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>SkyForge v2.0.0 Load-Order &amp; Asset Atlas</title>
<style>
  :root {
    --bg: #0b1120; --panel: #111b2e; --card: #162238; --line: #233350;
    --text: #e6edf7; --muted: #8fa3c0; --gold: #e6b85c; --cyan: #38bdf8;
  }
  * { box-sizing: border-box; }
  body { margin: 0; font-family: "Segoe UI", system-ui, sans-serif; background: radial-gradient(circle at top, #17243d, var(--bg) 55%); color: var(--text); }
  header { padding: 24px 32px; border-bottom: 1px solid var(--line); display: flex; flex-wrap: wrap; align-items: center; justify-content: space-between; gap: 16px; }
  h1 { margin: 0; font-size: 24px; letter-spacing: .04em; color: var(--gold); }
  .sub { color: var(--muted); font-size: 13px; margin-top: 4px; }
  .score-ring { background: var(--card); border: 1px solid var(--line); border-radius: 12px; padding: 10px 18px; text-align: center; }
  .score-num { font-size: 28px; font-weight: 800; color: )" << healthColor << R"(; }
  .wrap { max-width: 1440px; margin: 0 auto; padding: 20px 28px 60px; }
  .kpis { display: grid; grid-template-columns: repeat(auto-fit, minmax(155px, 1fr)); gap: 12px; margin-bottom: 16px; }
  .kpi { background: var(--panel); border: 1px solid var(--line); border-radius: 12px; padding: 14px 16px; }
  .kpi .lbl { font-size: 11px; text-transform: uppercase; letter-spacing: .08em; color: var(--muted); }
  .kpi .val { font-size: 22px; font-weight: 700; margin-top: 4px; color: var(--text); }
  .banner { background: rgba(52,211,153,.10); border: 1px solid rgba(52,211,153,.35); border-radius: 10px; padding: 10px 14px; font-size: 13px; color: #a7f3d0; margin-bottom: 16px; }
  .tabs { display: flex; flex-wrap: wrap; gap: 8px; margin-bottom: 16px; align-items: center; }
  .tab { background: var(--panel); color: var(--muted); border: 1px solid var(--line); border-radius: 8px; padding: 8px 13px; cursor: pointer; font-weight: 600; font-size: 12px; }
  .tab.active { background: var(--gold); color: #0b1120; border-color: var(--gold); }
  .search { margin-left: auto; background: var(--panel); border: 1px solid var(--line); border-radius: 8px; color: var(--text); padding: 8px 12px; min-width: 240px; }
  section.pane { display: none; background: var(--panel); border: 1px solid var(--line); border-radius: 12px; padding: 18px; overflow-x: auto; }
  section.pane.active { display: block; }
  table { width: 100%; border-collapse: collapse; font-size: 12.5px; }
  th, td { text-align: left; padding: 8px 10px; border-bottom: 1px solid var(--line); vertical-align: top; }
  th { color: var(--gold); font-size: 11px; text-transform: uppercase; letter-spacing: .06em; position: sticky; top: 0; background: var(--panel); }
  code { font-family: Consolas, ui-monospace, monospace; font-size: 11.5px; color: #cbd5e1; }
  .badge { display: inline-block; padding: 2px 8px; border-radius: 999px; font-size: 10.5px; font-weight: 700; text-transform: uppercase; }
  .crit { background: rgba(239,68,68,.18); color: #fca5a5; border: 1px solid rgba(239,68,68,.4); }
  .err { background: rgba(249,115,22,.18); color: #fdba74; border: 1px solid rgba(249,115,22,.4); }
  .warn { background: rgba(234,179,8,.18); color: #fde047; border: 1px solid rgba(234,179,8,.4); }
  .info { background: rgba(56,189,248,.16); color: #7dd3fc; border: 1px solid rgba(56,189,248,.35); }
  .ok { background: rgba(52,211,153,.16); color: #6ee7b7; border: 1px solid rgba(52,211,153,.35); }
  .matrix-svg { max-width: 100%; height: auto; display: block; margin: 8px auto; }
  .muted { color: var(--muted); font-size: 12.5px; }
</style>
</head>
<body>
<header>
  <div>
    <h1>SKYFORGE v2.0.0 — LOAD-ORDER &amp; ASSET ATLAS</h1>
    <div class="sub">Mode: )" << EscapeHtml(a_report.mode)
		    << (a_report.profileName.empty() ? "" : (" · Profile: <b>" + EscapeHtml(a_report.profileName) + "</b>"))
		    << " · Target: <code>" << EscapeHtml(a_report.targetPath)
		    << "</code> · Analyzed in <b>" << a_report.elapsedMs << " ms</b> across " << a_report.threadsUsed << R"( thread(s) · <b>Read-Only Audit</b></div>
  </div>
  <div class="score-ring">
    <div class="score-num">)" << a_report.healthScore << R"(</div>
    <div style="font-size:11px;color:#8fa3c0">HEALTH SCORE</div>
  </div>
</header>
<div class="wrap">
  <div class="kpis">
    <div class="kpi"><div class="lbl">Enabled Mods</div><div class="val">)" << a_report.enabledModsCount << R"(</div></div>
    <div class="kpi"><div class="lbl">Full / ESL Slots</div><div class="val">)" << a_report.fullSlotCount << " / " << a_report.eslSlotCount << R"(</div></div>
    <div class="kpi"><div class="lbl">Records Parsed</div><div class="val">)" << a_report.totalRecordsParsed << R"(</div></div>
    <div class="kpi"><div class="lbl">Record Conflicts</div><div class="val">)" << a_report.conflicts.size() << R"(</div></div>
    <div class="kpi"><div class="lbl">BSAs / VFS Files</div><div class="val">)" << a_report.totalBsaFiles << " / " << a_report.totalVfsFiles << R"(</div></div>
    <div class="kpi"><div class="lbl">VFS Overrides</div><div class="val">)" << a_report.totalVfsOverrides << R"(</div></div>
    <div class="kpi"><div class="lbl">Shadowed Mods</div><div class="val">)" << a_report.shadowedMods.size() << R"(</div></div>
    <div class="kpi"><div class="lbl">Asset Issues</div><div class="val">)" << a_report.assetFindings.size() << R"(</div></div>
  </div>
  <div class="banner"><b>ESL Slot Savings Advisor:</b> )" << a_report.directFlaggableCount
		    << " full-slot plugin(s) are <b>directly ESL-flaggable</b> without compacting, and <b>"
		    << a_report.compactableCount << "</b> more are compactable ESL candidates. "
		    << "<i>(" << a_report.assetsScanned << " loose DDS/NIF files inspected; zero files modified in your modlist.)</i></div>"
		    << R"(
  <div class="tabs">
    <button class="tab active" data-tab="overview">Conflict Matrix</button>
    <button class="tab" data-tab="diagnostics">Diagnostics ()" << a_report.diagnostics.size() << R"()</button>
    <button class="tab" data-tab="conflicts">Record Conflicts ()" << a_report.conflicts.size() << R"()</button>
    <button class="tab" data-tab="shadowed">Shadowed Mods ()" << a_report.shadowedMods.size() << R"()</button>
    <button class="tab" data-tab="assets">Assets &amp; Missing ()" << a_report.assetFindings.size() << R"()</button>
    <button class="tab" data-tab="bsas">BSA Archives ()" << a_report.bsas.size() << R"()</button>
    <button class="tab" data-tab="esl">ESL Advisor ()" << a_report.plugins.size() << R"()</button>
    <button class="tab" data-tab="patch">Auto-Patch</button>
    <input class="search" id="filterBox" placeholder="Filter visible rows...">
  </div>

  <section class="pane active" id="overview">
    <h3 style="margin-top:0;color:#e6b85c">Top-20 Most Conflicting Plugins (Heatmap Matrix)</h3>
    <p class="muted">Hover any cell to see exact shared override counts between two plugins.</p>
    )" << BuildSvgMatrix(a_report) << R"(
  </section>

  <section class="pane" id="diagnostics">)";
		const std::size_t dShow = std::min(a_report.diagnostics.size(), kMaxTableRows);
		WriteCapNote(out, dShow, a_report.diagnostics.size());
		out << "<table><thead><tr><th>Severity</th><th>Category</th><th>Subject</th><th>Details</th></tr></thead><tbody>";
		for (std::size_t i = 0; i < dShow; ++i) {
			const auto& d = a_report.diagnostics[i];
			out << "<tr class=\"searchable\"><td><span class=\"badge " << SeverityClass(d.severity) << "\">"
			    << SeverityLabel(d.severity) << "</span></td><td><code>" << EscapeHtml(d.category)
			    << "</code></td><td><code>" << EscapeHtml(d.subject) << "</code></td><td>"
			    << EscapeHtml(d.message) << "</td></tr>";
		}
		out << "</tbody></table></section><section class=\"pane\" id=\"conflicts\">";
		const std::size_t cShow = std::min(a_report.conflicts.size(), kMaxTableRows);
		WriteCapNote(out, cShow, a_report.conflicts.size());
		out << "<table><thead><tr><th>Type</th><th>FormKey</th><th>Editor ID</th><th>Plugins (Load Order &rarr; Winner)</th><th>Analysis</th></tr></thead><tbody>";
		for (std::size_t i = 0; i < cShow; ++i) {
			const auto& c = a_report.conflicts[i];
			out << "<tr class=\"searchable\"><td><code>" << EscapeHtml(c.sig) << "</code></td><td><code>"
			    << EscapeHtml(FormatFormKey(c.key)) << "</code></td><td>" << EscapeHtml(c.editorId) << "</td><td>";
			for (std::size_t k = 0; k < c.plugins.size(); ++k) {
				if (k > 0) out << " &rarr; ";
				out << "<code>" << EscapeHtml(c.plugins[k]) << "</code>";
			}
			out << "</td><td>" << EscapeHtml(c.summary) << "</td></tr>";
		}
		out << "</tbody></table></section><section class=\"pane\" id=\"shadowed\">";
		const std::size_t sShow = std::min(a_report.shadowedMods.size(), kMaxTableRows);
		WriteCapNote(out, sShow, a_report.shadowedMods.size());
		out << "<table><thead><tr><th>MO2 Mod</th><th>Overwritten / Total Loose</th><th>Shadowed %</th><th>Has Plugins?</th></tr></thead><tbody>";
		for (std::size_t i = 0; i < sShow; ++i) {
			const auto& s = a_report.shadowedMods[i];
			const char* bcls = (s.shadowedPct >= 99.9f && !s.hasPlugins) ? "warn" : "info";
			out << "<tr class=\"searchable\"><td>" << EscapeHtml(s.modName) << "</td><td>"
			    << s.overwrittenFiles << " / " << s.totalLooseFiles << "</td><td><span class=\"badge " << bcls << "\">"
			    << static_cast<int>(s.shadowedPct + 0.5f) << "%</span></td><td>"
			    << (s.hasPlugins ? "Yes" : "No") << "</td></tr>";
		}
		out << "</tbody></table></section><section class=\"pane\" id=\"assets\">";
		const std::size_t aShow = std::min(a_report.assetFindings.size(), kMaxTableRows);
		WriteCapNote(out, aShow, a_report.assetFindings.size());
		out << "<table><thead><tr><th>Severity</th><th>Category</th><th>Owner</th><th>Asset Path</th><th>Finding</th></tr></thead><tbody>";
		for (std::size_t i = 0; i < aShow; ++i) {
			const auto& f = a_report.assetFindings[i];
			out << "<tr class=\"searchable\"><td><span class=\"badge " << SeverityClass(f.severity) << "\">"
			    << SeverityLabel(f.severity) << "</span></td><td><code>" << EscapeHtml(f.category)
			    << "</code></td><td>" << EscapeHtml(f.owner) << "</td><td><code>" << EscapeHtml(f.assetPath)
			    << "</code></td><td>" << EscapeHtml(f.message) << "</td></tr>";
		}
		out << "</tbody></table></section><section class=\"pane\" id=\"bsas\">";
		const std::size_t bShow = std::min(a_report.bsas.size(), kMaxTableRows);
		WriteCapNote(out, bShow, a_report.bsas.size());
		out << "<table><thead><tr><th>Archive</th><th>Owner Mod</th><th>Version</th><th>Files</th><th>Size (KB)</th></tr></thead><tbody>";
		for (std::size_t i = 0; i < bShow; ++i) {
			const auto& b = a_report.bsas[i];
			const char* bcls = (b.version == 104u || !b.isValid) ? "crit" : "ok";
			out << "<tr class=\"searchable\"><td><code>" << EscapeHtml(b.filename) << "</code></td><td>"
			    << EscapeHtml(b.ownerMod) << "</td><td><span class=\"badge " << bcls << "\">v"
			    << b.version << "</span></td><td>" << b.fileCount << "</td><td>" << (b.fileSizeBytes / 1024ull) << "</td></tr>";
		}
		out << "</tbody></table></section><section class=\"pane\" id=\"esl\">";
		// Show ESL-actionable non-ESL plugins first
		std::vector<const PluginSummary*> sortedPlugins;
		sortedPlugins.reserve(a_report.plugins.size());
		for (const auto& p : a_report.plugins) sortedPlugins.push_back(&p);
		std::sort(sortedPlugins.begin(), sortedPlugins.end(), [](const auto* a, const auto* b) {
			auto r = [](EslStatus s) {
				if (s == EslStatus::DirectFlaggable) return 0;
				if (s == EslStatus::CompactableCandidate) return 1;
				if (s == EslStatus::IneligibleTooManyRecords) return 2;
				return 3;
			};
			if (r(a->eslStatus) != r(b->eslStatus)) return r(a->eslStatus) < r(b->eslStatus);
			return a->loadIndex < b->loadIndex;
		});
		const std::size_t pShow = std::min(sortedPlugins.size(), kMaxTableRows);
		WriteCapNote(out, pShow, sortedPlugins.size());
		out << "<table><thead><tr><th>Idx</th><th>Plugin</th><th>Owner Mod</th><th>FV / HEDR</th><th>New / Ovrd</th><th>ESL Status</th><th>Guidance</th></tr></thead><tbody>";
		for (std::size_t i = 0; i < pShow; ++i) {
			const auto& p = *sortedPlugins[i];
			const char* bcls = (p.eslStatus == EslStatus::AlreadyEsl || p.eslStatus == EslStatus::DirectFlaggable) ? "ok"
			                 : (p.eslStatus == EslStatus::CompactableCandidate) ? "warn" : "info";
			out << "<tr class=\"searchable\"><td>" << p.loadIndex << "</td><td><code>" << EscapeHtml(p.filename)
			    << "</code></td><td>" << EscapeHtml(p.ownerMod) << "</td><td>FV" << p.formVersion << " / " << p.hedrVersion
			    << "</td><td>" << p.newRecords << " / " << p.overrideRecords << "</td><td><span class=\"badge " << bcls << "\">"
			    << EscapeHtml(EslStatusLabel(p.eslStatus)) << "</span></td><td>" << EscapeHtml(p.eslReason) << "</td></tr>";
		}
		out << R"(</tbody></table></section><section class="pane" id="patch">
    <h3 style="margin-top:0;color:#e6b85c">SkyForge_Patch.esp Summary</h3>)";
		if (a_report.patch.generated) {
			out << "<p><span class=\"badge ok\">Generated</span> <code>" << EscapeHtml(a_report.patch.outputPath.string())
			    << "</code> (" << a_report.patch.fileSizeBytes << " bytes)</p>"
			    << "<ul><li>Merged Leveled Lists (<code>LVLI/LVLN/LVSP</code>): <b>" << a_report.patch.mergedLvliCount << "</b></li>"
			    << "<li>Merged Keywords (<code>KWDA/KSIZ</code>): <b>" << a_report.patch.mergedKeywordCount << "</b></li>"
			    << "<li>Merged Container/NPC Loot (<code>CNTO/COCT</code>): <b>" << a_report.patch.mergedCntoCount << "</b></li>"
			    << "<li>Total Patched Records: <b>" << a_report.patch.totalPatchedRecords << "</b></li></ul>";
		} else {
			out << "<p class=\"muted\">Read-only audit mode (no patch written). Re-run with <code>--patch</code> (or tick the checkbox in the GUI) to generate an optional <code>SkyForge_Patch.esp</code> strictly inside your chosen Output Folder.</p>";
		}
		out << R"(</section>
</div>
<script>
const tabs = document.querySelectorAll('.tab');
const panes = document.querySelectorAll('section.pane');
tabs.forEach(t => t.addEventListener('click', () => {
  tabs.forEach(x => x.classList.remove('active'));
  panes.forEach(x => x.classList.remove('active'));
  t.classList.add('active');
  document.getElementById(t.dataset.tab).classList.add('active');
}));
document.getElementById('filterBox').addEventListener('input', e => {
  const q = e.target.value.toLowerCase();
  document.querySelectorAll('tr.searchable').forEach(tr => {
    tr.style.display = tr.innerText.toLowerCase().includes(q) ? '' : 'none';
  });
});
</script>
</body></html>)";
		return out.good();
	}

	bool WriteJsonReport(const AnalysisReport& a_report, const std::filesystem::path& a_outputPath)
	{
		std::filesystem::create_directories(a_outputPath.parent_path());
		std::ofstream out(a_outputPath, std::ios::binary | std::ios::trunc);
		if (!out) {
			return false;
		}
		out << "{\n"
		    << "  \"tool\": \"SkyForge\",\n"
		    << "  \"version\": \"2.0.0\",\n"
		    << "  \"mode\": \"" << EscapeJson(a_report.mode) << "\",\n"
		    << "  \"profileName\": \"" << EscapeJson(a_report.profileName) << "\",\n"
		    << "  \"targetPath\": \"" << EscapeJson(a_report.targetPath) << "\",\n"
		    << "  \"elapsedMs\": " << a_report.elapsedMs << ",\n"
		    << "  \"threadsUsed\": " << a_report.threadsUsed << ",\n"
		    << "  \"enabledMods\": " << a_report.enabledModsCount << ",\n"
		    << "  \"healthScore\": " << a_report.healthScore << ",\n"
		    << "  \"fullSlots\": " << a_report.fullSlotCount << ",\n"
		    << "  \"eslSlots\": " << a_report.eslSlotCount << ",\n"
		    << "  \"directFlaggableCount\": " << a_report.directFlaggableCount << ",\n"
		    << "  \"compactableCount\": " << a_report.compactableCount << ",\n"
		    << "  \"recordsParsed\": " << a_report.totalRecordsParsed << ",\n"
		    << "  \"bsaCount\": " << a_report.totalBsaFiles << ",\n"
		    << "  \"vfsFiles\": " << a_report.totalVfsFiles << ",\n"
		    << "  \"vfsOverrides\": " << a_report.totalVfsOverrides << ",\n"
		    << "  \"assetsScanned\": " << a_report.assetsScanned << ",\n"
		    << "  \"conflictCount\": " << a_report.conflicts.size() << ",\n"
		    << "  \"shadowedModCount\": " << a_report.shadowedMods.size() << ",\n"
		    << "  \"assetFindingCount\": " << a_report.assetFindings.size() << ",\n"
		    << "  \"diagnostics\": [\n";
		for (std::size_t i = 0; i < a_report.diagnostics.size(); ++i) {
			const auto& d = a_report.diagnostics[i];
			out << "    {\"severity\":\"" << SeverityLabel(d.severity) << "\",\"category\":\"" << EscapeJson(d.category)
			    << "\",\"subject\":\"" << EscapeJson(d.subject) << "\",\"message\":\"" << EscapeJson(d.message) << "\"}"
			    << ((i + 1 < a_report.diagnostics.size()) ? "," : "") << "\n";
		}
		out << "  ],\n"
		    << "  \"patch\": {\"generated\":" << (a_report.patch.generated ? "true" : "false")
		    << ",\"mergedLvli\":" << a_report.patch.mergedLvliCount
		    << ",\"mergedKeywords\":" << a_report.patch.mergedKeywordCount
		    << ",\"mergedCnto\":" << a_report.patch.mergedCntoCount
		    << ",\"totalPatched\":" << a_report.patch.totalPatchedRecords << "}\n"
		    << "}\n";
		return out.good();
	}
}
