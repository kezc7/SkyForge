// SPDX-License-Identifier: GPL-3.0-or-later
#include "SkyForge/AssetInspector.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <string>

namespace SkyForge
{
	namespace
	{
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

		[[nodiscard]] bool IsPowerOfTwo(std::uint32_t a_v) noexcept
		{
			return a_v != 0 && (a_v & (a_v - 1u)) == 0;
		}
	}

	std::vector<AssetFinding> InspectDdsAsset(const std::filesystem::path& a_path, const std::string& a_owner)
	{
		std::vector<AssetFinding> findings;
		const std::string         disp = SafePathUtf8(a_path);

		std::error_code ec;
		const auto      fileSize = std::filesystem::file_size(a_path, ec);
		if (ec || fileSize < 128) {
			findings.push_back({ Severity::Error, "DDS", disp, a_owner, "File missing or smaller than 128-byte DDS header." });
			return findings;
		}

		std::uint8_t hdr[148]{};
		std::size_t  got = 0;
		{
			std::ifstream in(a_path, std::ios::binary);
			if (!in) {
				findings.push_back({ Severity::Error, "DDS", disp, a_owner, "Unable to open DDS file." });
				return findings;
			}
			in.read(reinterpret_cast<char*>(hdr), sizeof(hdr));
			got = static_cast<std::size_t>(in.gcount());
		}

		if (std::memcmp(hdr, "DDS ", 4) != 0) {
			findings.push_back({ Severity::Error, "DDS", disp, a_owner, "Missing DDS magic bytes." });
			return findings;
		}

		const std::uint32_t height = ReadU32(hdr + 12);
		const std::uint32_t width = ReadU32(hdr + 16);
		const std::uint32_t mipCount = std::max(1u, ReadU32(hdr + 28));
		const std::uint32_t pfFlags = ReadU32(hdr + 80);
		const std::string   fourCC(reinterpret_cast<const char*>(hdr + 84), 4);
		const std::uint32_t bitCount = ReadU32(hdr + 88);
		const std::uint32_t rMask = ReadU32(hdr + 92);
		const std::uint32_t gMask = ReadU32(hdr + 96);
		const std::uint32_t bMask = ReadU32(hdr + 100);
		const std::uint32_t aMask = ReadU32(hdr + 104);

		// Forbidden SSE formats flagged by NifScan
		if ((pfFlags & 0x40u) != 0 && bitCount == 16) {
			const bool isR5G6B5 = (rMask == 0xF800u && gMask == 0x07E0u && bMask == 0x001Fu);
			const bool isX1R5G5B5 = (rMask == 0x7C00u && gMask == 0x03E0u && bMask == 0x001Fu && aMask == 0);
			if (isR5G6B5 || isX1R5G5B5) {
				findings.push_back({ Severity::Critical, "DDS", disp, a_owner,
					"Unsupported 16-bit DDS format (R5G6B5/X1R5G5B5) — causes CTD/corruption in Skyrim SE/AE." });
			}
		}

		if ((pfFlags & 0x4u) != 0) {
			const bool isDx10 = (fourCC == "DX10");
			std::uint32_t blockBytes = 0;
			if (fourCC == "DXT1" || fourCC == "ATI1") {
				blockBytes = 8;
			} else if (fourCC == "DXT3" || fourCC == "DXT5" || fourCC == "ATI2" || fourCC == "BC4U" || fourCC == "BC5U") {
				blockBytes = 16;
			} else if (isDx10 && got >= 148) {
				const std::uint32_t dxgiFmt = ReadU32(hdr + 128);
				// BC1/BC4 = 8 bytes, BC2/BC3/BC5/BC6H/BC7 = 16 bytes
				if (dxgiFmt >= 70 && dxgiFmt <= 72) blockBytes = 8;
				else if (dxgiFmt >= 73 && dxgiFmt <= 99) blockBytes = 16;
			}

			if (blockBytes > 0 && (!IsPowerOfTwo(width) || !IsPowerOfTwo(height))) {
				findings.push_back({ Severity::Warning, "DDS", disp, a_owner,
					"Block-compressed texture has non-power-of-two dimensions (" + std::to_string(width) + "x" + std::to_string(height) + ")." });
			}

			if (blockBytes > 0) {
				std::uint64_t expected = isDx10 ? 148ull : 128ull;
				for (std::uint32_t lvl = 0; lvl < mipCount; ++lvl) {
					const std::uint32_t mw = std::max(1u, width >> lvl);
					const std::uint32_t mh = std::max(1u, height >> lvl);
					expected += static_cast<std::uint64_t>(std::max(1u, (mw + 3u) / 4u)) *
					            static_cast<std::uint64_t>(std::max(1u, (mh + 3u) / 4u)) * blockBytes;
				}
				if (fileSize < expected) {
					findings.push_back({ Severity::Error, "DDS", disp, a_owner,
						"Truncated DDS mipmap chain (size " + std::to_string(fileSize) + " < expected " + std::to_string(expected) + ")." });
				}
			}
		}

		return findings;
	}

	std::vector<AssetFinding> InspectNifAsset(const std::filesystem::path& a_path, const std::string& a_owner)
	{
		std::vector<AssetFinding> findings;
		const std::string         disp = SafePathUtf8(a_path);

		std::ifstream in(a_path, std::ios::binary);
		if (!in) {
			findings.push_back({ Severity::Error, "NIF", disp, a_owner, "Unable to open NIF file." });
			return findings;
		}

		std::string headerLine;
		if (!std::getline(in, headerLine)) {
			findings.push_back({ Severity::Error, "NIF", disp, a_owner, "Empty NIF file." });
			return findings;
		}
		if (!headerLine.starts_with("Gamebryo File Format")) {
			findings.push_back({ Severity::Error, "NIF", disp, a_owner, "Unrecognized NIF header signature." });
			return findings;
		}

		std::uint8_t meta[14]{};
		in.read(reinterpret_cast<char*>(meta), sizeof(meta));
		if (in.gcount() != sizeof(meta)) {
			findings.push_back({ Severity::Error, "NIF", disp, a_owner, "Truncated NIF metadata header." });
			return findings;
		}

		// Layout after newline: version(4), endian(1), userVersion(4), numBlocks(4), userVersion2(4)?
		// Read exact 17 bytes cleanly.
		in.seekg(static_cast<std::streamoff>(headerLine.size()) + 1, std::ios::beg);
		std::uint8_t m17[17]{};
		in.read(reinterpret_cast<char*>(m17), sizeof(m17));
		if (in.gcount() != sizeof(m17)) {
			findings.push_back({ Severity::Error, "NIF", disp, a_owner, "Truncated NIF version block." });
			return findings;
		}

		const std::uint32_t userVer = ReadU32(m17 + 5);
		const std::uint32_t numBlocks = ReadU32(m17 + 9);
		const std::uint32_t userVer2 = ReadU32(m17 + 13);

		if (userVer == 12 && userVer2 == 83) {
			findings.push_back({ Severity::Critical, "NIF", disp, a_owner,
				"Oldrim LE NIF (userVersion2=83) detected — must be converted to SSE (userVersion2=100) via CAO to prevent CTD." });
		} else if (userVer == 12 && userVer2 != 100) {
			findings.push_back({ Severity::Warning, "NIF", disp, a_owner,
				"Unusual NIF userVersion2=" + std::to_string(userVer2) + " (expected 100 for Skyrim SE/AE)." });
		}

		// Skip export info strings (3 length-prefixed uint8 strings) if present and inspect block types
		for (int i = 0; i < 3; ++i) {
			std::uint8_t len = 0;
			if (!in.read(reinterpret_cast<char*>(&len), 1)) {
				return findings;
			}
			in.seekg(len, std::ios::cur);
		}
		std::uint8_t numTypesBuf[2]{};
		if (!in.read(reinterpret_cast<char*>(numTypesBuf), 2)) {
			return findings;
		}
		const std::uint16_t numTypes = ReadU16(numTypesBuf);
		if (numTypes > 512 || numBlocks > 500000u) {
			return findings;
		}
		for (std::uint16_t t = 0; t < numTypes; ++t) {
			std::uint8_t slenBuf[4]{};
			if (!in.read(reinterpret_cast<char*>(slenBuf), 4)) {
				break;
			}
			const std::uint32_t slen = ReadU32(slenBuf);
			if (slen > 128) {
				break;
			}
			std::string typeName(slen, '\0');
			if (!in.read(typeName.data(), slen)) {
				break;
			}
			if (typeName == "NiTriShape" || typeName == "NiTriStrips") {
				findings.push_back({ Severity::Warning, "NIF", disp, a_owner,
					"Contains legacy " + typeName + " block (SSE prefers BSTriShape)." });
			}
		}

		return findings;
	}

	std::vector<AssetFinding> InspectAssetFile(const std::filesystem::path& a_path, const std::string& a_owner)
	{
		const auto ext = ToLowerAscii(SafePathUtf8(a_path.extension()));
		if (ext == ".dds") {
			return InspectDdsAsset(a_path, a_owner);
		}
		if (ext == ".nif") {
			return InspectNifAsset(a_path, a_owner);
		}
		return {};
	}
}
