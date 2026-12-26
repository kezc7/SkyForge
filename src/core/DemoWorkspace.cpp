// SPDX-License-Identifier: GPL-3.0-or-later
#include "SkyForge/DemoWorkspace.hpp"

#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace SkyForge
{
	namespace
	{
		void PutU16(std::vector<std::uint8_t>& b, std::uint16_t v)
		{
			const auto* p = reinterpret_cast<const std::uint8_t*>(&v);
			b.insert(b.end(), p, p + 2);
		}
		void PutU32(std::vector<std::uint8_t>& b, std::uint32_t v)
		{
			const auto* p = reinterpret_cast<const std::uint8_t*>(&v);
			b.insert(b.end(), p, p + 4);
		}
		void PutF32(std::vector<std::uint8_t>& b, float v)
		{
			const auto* p = reinterpret_cast<const std::uint8_t*>(&v);
			b.insert(b.end(), p, p + 4);
		}
		void PutTag(std::vector<std::uint8_t>& b, const char t[4])
		{
			b.insert(b.end(), t, t + 4);
		}
		std::vector<std::uint8_t> Sub(const char t[4], const std::vector<std::uint8_t>& d)
		{
			std::vector<std::uint8_t> s;
			PutTag(s, t);
			PutU16(s, static_cast<std::uint16_t>(d.size()));
			s.insert(s.end(), d.begin(), d.end());
			return s;
		}
		std::vector<std::uint8_t> SubZ(const char t[4], const std::string& z)
		{
			std::vector<std::uint8_t> d(z.begin(), z.end());
			d.push_back(0);
			return Sub(t, d);
		}
		std::vector<std::uint8_t> SubU32(const char t[4], std::uint32_t v)
		{
			std::vector<std::uint8_t> d;
			PutU32(d, v);
			return Sub(t, d);
		}
		std::vector<std::uint8_t> SubLvlo(std::uint16_t lvl, std::uint32_t fid, std::uint16_t cnt)
		{
			std::vector<std::uint8_t> d;
			PutU16(d, lvl);
			PutU16(d, 0);
			PutU32(d, fid);
			PutU16(d, cnt);
			PutU16(d, 0);
			return Sub("LVLO", d);
		}
		std::vector<std::uint8_t> SubCnto(std::uint32_t fid, std::int32_t cnt)
		{
			std::vector<std::uint8_t> d;
			PutU32(d, fid);
			PutU32(d, static_cast<std::uint32_t>(cnt));
			return Sub("CNTO", d);
		}
		std::vector<std::uint8_t> SubKwda(const std::vector<std::uint32_t>& kws)
		{
			std::vector<std::uint8_t> d;
			for (auto k : kws) PutU32(d, k);
			return Sub("KWDA", d);
		}
		std::vector<std::uint8_t> Rec(const char t[4], std::uint32_t fid, std::uint16_t fver,
			const std::vector<std::vector<std::uint8_t>>& subs, std::uint32_t flags = 0)
		{
			std::vector<std::uint8_t> pay;
			for (const auto& s : subs) pay.insert(pay.end(), s.begin(), s.end());
			std::vector<std::uint8_t> r;
			PutTag(r, t);
			PutU32(r, static_cast<std::uint32_t>(pay.size()));
			PutU32(r, flags);
			PutU32(r, fid);
			PutU32(r, 0);
			PutU16(r, fver);
			PutU16(r, 0);
			r.insert(r.end(), pay.begin(), pay.end());
			return r;
		}
		std::vector<std::uint8_t> Grup(const char label[4], const std::vector<std::vector<std::uint8_t>>& recs)
		{
			std::vector<std::uint8_t> body;
			for (const auto& r : recs) body.insert(body.end(), r.begin(), r.end());
			std::vector<std::uint8_t> g;
			PutTag(g, "GRUP");
			PutU32(g, static_cast<std::uint32_t>(24 + body.size()));
			PutTag(g, label);
			PutU32(g, 0); PutU32(g, 0); PutU32(g, 0);
			g.insert(g.end(), body.begin(), body.end());
			return g;
		}
		void WriteBytes(const std::filesystem::path& p, const std::vector<std::uint8_t>& b)
		{
			std::filesystem::create_directories(p.parent_path());
			std::ofstream o(p, std::ios::binary | std::ios::trunc);
			o.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
		}
		void WritePlugin(const std::filesystem::path& p, std::uint16_t fver, std::uint32_t tes4Flags,
			const std::vector<std::string>& masters, const std::vector<std::vector<std::uint8_t>>& groups)
		{
			std::vector<std::uint8_t> hedr;
			PutF32(hedr, 1.70f);
			PutU32(hedr, static_cast<std::uint32_t>(groups.size()));
			PutU32(hedr, 0x850u);
			std::vector<std::vector<std::uint8_t>> tsubs{ Sub("HEDR", hedr) };
			for (const auto& m : masters) {
				tsubs.push_back(SubZ("MAST", m));
				tsubs.push_back(Sub("DATA", std::vector<std::uint8_t>(8, 0)));
			}
			auto file = Rec("TES4", 0, fver, tsubs, tes4Flags);
			for (const auto& g : groups) file.insert(file.end(), g.begin(), g.end());
			WriteBytes(p, file);
		}
		void WriteMinimalBsa(const std::filesystem::path& p, std::uint32_t version, const std::string& folder, const std::string& fname)
		{
			std::vector<std::uint8_t> b;
			PutTag(b, "BSA\0");
			PutU32(b, version);
			PutU32(b, 36);
			PutU32(b, 0x03u);  // includeDirNames | includeFileNames
			PutU32(b, 1);      // folderCount
			PutU32(b, 1);      // fileCount
			PutU32(b, static_cast<std::uint32_t>(folder.size() + 2));
			PutU32(b, static_cast<std::uint32_t>(fname.size() + 1));
			PutU32(b, 0);      // fileFlags

			// Folder record (24 bytes for v105, 16 bytes for v104)
			PutU32(b, 0); PutU32(b, 0);  // hash
			PutU32(b, 1);                // count
			PutU32(b, 0);                // offset/pad
			if (version >= 105) { PutU32(b, 0); PutU32(b, 0); }

			b.push_back(static_cast<std::uint8_t>(folder.size() + 1));
			b.insert(b.end(), folder.begin(), folder.end());
			b.push_back(0);
			// File record (16 bytes)
			for (int i = 0; i < 4; ++i) PutU32(b, 0);
			b.insert(b.end(), fname.begin(), fname.end());
			b.push_back(0);
			WriteBytes(p, b);
		}
		void WriteDds(const std::filesystem::path& p, bool forbiddenR5G6B5)
		{
			std::vector<std::uint8_t> d(128 + 16, 0);
			std::memcpy(d.data(), "DDS ", 4);
			std::uint32_t dwSize = 124, h = 4, w = 4, mips = 1;
			std::memcpy(d.data() + 4, &dwSize, 4);
			std::memcpy(d.data() + 12, &h, 4);
			std::memcpy(d.data() + 16, &w, 4);
			std::memcpy(d.data() + 28, &mips, 4);
			std::uint32_t pfSz = 32;
			std::memcpy(d.data() + 76, &pfSz, 4);
			if (forbiddenR5G6B5) {
				std::uint32_t pfFlags = 0x40u, bc = 16, rm = 0xF800u, gm = 0x07E0u, bm = 0x001Fu;
				std::memcpy(d.data() + 80, &pfFlags, 4);
				std::memcpy(d.data() + 88, &bc, 4);
				std::memcpy(d.data() + 92, &rm, 4);
				std::memcpy(d.data() + 96, &gm, 4);
				std::memcpy(d.data() + 100, &bm, 4);
			} else {
				std::uint32_t pfFlags = 0x4u;
				std::memcpy(d.data() + 80, &pfFlags, 4);
				std::memcpy(d.data() + 84, "DXT5", 4);
			}
			WriteBytes(p, d);
		}
		void WriteNif(const std::filesystem::path& p, std::uint32_t userVer2)
		{
			std::vector<std::uint8_t> n;
			const std::string hdr = "Gamebryo File Format, Version 20.2.0.7\n";
			n.insert(n.end(), hdr.begin(), hdr.end());
			PutU32(n, 0x14020007u);
			n.push_back(1);
			PutU32(n, 12);        // userVersion
			PutU32(n, 1);         // numBlocks
			PutU32(n, userVer2);  // 100=SSE, 83=LE
			WriteBytes(p, n);
		}
	}

	void GenerateDemoWorkspace(const std::filesystem::path& a_rootDir)
	{
		std::filesystem::create_directories(a_rootDir);

		// 1. Skyrim.esm (base LVLI, ARMO, CONT, NPC_, KWDA keywords, items)
		WritePlugin(a_rootDir / "Skyrim.esm", 44, 0x01u, {}, {
			Grup("LVLI", {
				Rec("LVLI", 0x00010010u, 44, { SubZ("EDID", "LItemBanditWeapons"), SubLvlo(1, 0x00020001u, 1) })
			}),
			Grup("ARMO", {
				Rec("ARMO", 0x00010020u, 44, {
					SubZ("EDID", "ArmorNordicCuirass"),
					SubU32("KSIZ", 1),
					SubKwda({ 0x00030001u })
				})
			}),
			Grup("CONT", {
				Rec("CONT", 0x00010030u, 44, {
					SubZ("EDID", "ChestBossNordic"),
					SubU32("COCT", 1),
					SubCnto(0x00020001u, 1)
				})
			}),
			Grup("NPC_", {
				Rec("NPC_", 0x00010040u, 44, { SubZ("EDID", "HuldaInnkeeper") })
			})
		});

		// 2. VendorLoot.esp (adds weapon to LVLI, keyword to ARMO, gold to CONT, overrides NPC_)
		WritePlugin(a_rootDir / "VendorLoot.esp", 44, 0, { "Skyrim.esm" }, {
			Grup("LVLI", {
				Rec("LVLI", 0x00010010u, 44, {
					SubZ("EDID", "LItemBanditWeapons"),
					SubLvlo(1, 0x00020001u, 1),
					SubLvlo(5, 0x01000801u, 1)
				})
			}),
			Grup("ARMO", {
				Rec("ARMO", 0x00010020u, 44, {
					SubZ("EDID", "ArmorNordicCuirass"),
					SubU32("KSIZ", 2),
					SubKwda({ 0x00030001u, 0x01000810u })
				})
			}),
			Grup("CONT", {
				Rec("CONT", 0x00010030u, 44, {
					SubZ("EDID", "ChestBossNordic"),
					SubU32("COCT", 2),
					SubCnto(0x00020001u, 1),
					SubCnto(0x01000802u, 250)
				})
			}),
			Grup("NPC_", {
				Rec("NPC_", 0x00010040u, 44, { SubZ("EDID", "HuldaInnkeeper") })
			}),
			Grup("WEAP", {
				Rec("WEAP", 0x01000801u, 44, { SubZ("EDID", "VendorBlade"), SubZ("MODL", "weapons\\missing_blade.nif") })
			})
		});

		// 3. ArmoryOverhaul.esp (clobbers VendorLoot's LVLI, ARMO keyword, CONT loot!)
		WritePlugin(a_rootDir / "ArmoryOverhaul.esp", 44, 0, { "Skyrim.esm" }, {
			Grup("LVLI", {
				Rec("LVLI", 0x00010010u, 44, {
					SubZ("EDID", "LItemBanditWeapons"),
					SubLvlo(1, 0x00020001u, 1),
					SubLvlo(8, 0x01000805u, 1)
				})
			}),
			Grup("ARMO", {
				Rec("ARMO", 0x00010020u, 44, {
					SubZ("EDID", "ArmorNordicCuirass"),
					SubU32("KSIZ", 2),
					SubKwda({ 0x00030001u, 0x01000815u })
				})
			}),
			Grup("CONT", {
				Rec("CONT", 0x00010030u, 44, {
					SubZ("EDID", "ChestBossNordic"),
					SubU32("COCT", 2),
					SubCnto(0x00020001u, 1),
					SubCnto(0x01000806u, 1)
				})
			}),
			Grup("WEAP", {
				Rec("WEAP", 0x01000805u, 44, { SubZ("EDID", "ArmoryAxe") })
			})
		});

		// 4. OldrimRelic.esp (Form Version 43 warning!)
		WritePlugin(a_rootDir / "OldrimRelic.esp", 43, 0, { "Skyrim.esm" }, {
			Grup("MISC", {
				Rec("MISC", 0x01000820u, 43, { SubZ("EDID", "OldrimGoblet") })
			})
		});

		// 5. BSAs (valid SSE v105 + Oldrim LE v104 CTD hazard)
		WriteMinimalBsa(a_rootDir / "ValidPack.bsa", 105, "textures\\demo", "valid_shield.dds");
		WriteMinimalBsa(a_rootDir / "LegacyOldrim.bsa", 104, "meshes\\demo", "old_helm.nif");

		// 6. Loose DDS/NIF assets (valid + broken SSE hazards)
		WriteDds(a_rootDir / "textures" / "demo" / "ok_armor.dds", false);
		WriteDds(a_rootDir / "textures" / "demo" / "bad_r5g6b5.dds", true);
		WriteNif(a_rootDir / "meshes" / "demo" / "ok_sse.nif", 100);
		WriteNif(a_rootDir / "meshes" / "demo" / "bad_oldrim.nif", 83);

		// plugins.txt so load order is deterministic
		std::ofstream pt(a_rootDir / "plugins.txt", std::ios::trunc);
		pt << "*Skyrim.esm\n*VendorLoot.esp\n*ArmoryOverhaul.esp\n*OldrimRelic.esp\n";
	}
}
