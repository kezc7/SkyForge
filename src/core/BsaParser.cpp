// SPDX-License-Identifier: GPL-3.0-or-later
#include "SkyForge/BsaParser.hpp"

#include <cstring>
#include <fstream>
#include <vector>

namespace SkyForge
{
	namespace
	{
		[[nodiscard]] std::uint32_t ReadU32(const std::uint8_t* a_p) noexcept
		{
			std::uint32_t v = 0;
			std::memcpy(&v, a_p, sizeof(v));
			return v;
		}

		[[nodiscard]] std::uint64_t ReadU64(const std::uint8_t* a_p) noexcept
		{
			std::uint64_t v = 0;
			std::memcpy(&v, a_p, sizeof(v));
			return v;
		}
	}

	BsaArchiveInfo InspectBsaArchive(const std::filesystem::path& a_path)
	{
		BsaArchiveInfo info{};
		info.filename = SafePathUtf8(a_path.filename());
		info.path = a_path;

		std::error_code ec;
		info.fileSizeBytes = std::filesystem::file_size(a_path, ec);
		if (ec) {
			info.error = "Unable to stat BSA file";
			return info;
		}

		std::ifstream in(a_path, std::ios::binary);
		if (!in) {
			info.error = "Unable to open BSA file";
			return info;
		}

		std::uint8_t hdr[36]{};
		in.read(reinterpret_cast<char*>(hdr), sizeof(hdr));
		if (in.gcount() != sizeof(hdr)) {
			info.error = "BSA smaller than 36-byte header";
			return info;
		}
		if (std::memcmp(hdr, "BSA\0", 4) != 0) {
			info.error = "Invalid BSA magic bytes";
			return info;
		}

		info.version = ReadU32(hdr + 4);
		const std::uint32_t offset = ReadU32(hdr + 8);
		info.archiveFlags = ReadU32(hdr + 12);
		info.folderCount = ReadU32(hdr + 16);
		info.fileCount = ReadU32(hdr + 20);
		const std::uint32_t totalFolderNameLen = ReadU32(hdr + 24);
		const std::uint32_t totalFileNameLen = ReadU32(hdr + 28);

		if (offset < 36 || info.folderCount > 200000u || info.fileCount > 1000000u) {
			info.error = "Suspicious BSA header counts/offset";
			return info;
		}

		const bool includeDirNames = (info.archiveFlags & 0x0001u) != 0;
		const bool includeFileNames = (info.archiveFlags & 0x0002u) != 0;

		in.seekg(offset, std::ios::beg);
		const std::size_t folderRecSize = (info.version >= 105u) ? 24u : 16u;
		std::vector<std::uint32_t> folderFileCounts(info.folderCount, 0);
		for (std::uint32_t f = 0; f < info.folderCount; ++f) {
			std::uint8_t frec[24]{};
			in.read(reinterpret_cast<char*>(frec), static_cast<std::streamsize>(folderRecSize));
			if (in.gcount() != static_cast<std::streamsize>(folderRecSize)) {
				info.error = "Truncated BSA folder record table";
				return info;
			}
			(void)ReadU64(frec);
			folderFileCounts[f] = ReadU32(frec + 8);
		}

		if (includeDirNames && includeFileNames && totalFolderNameLen < 64u * 1024u * 1024u && totalFileNameLen < 128u * 1024u * 1024u) {
			std::vector<std::pair<std::string, std::uint32_t>> folderEntries;
			folderEntries.reserve(info.folderCount);

			for (std::uint32_t f = 0; f < info.folderCount; ++f) {
				std::uint8_t nameLen = 0;
				if (!in.read(reinterpret_cast<char*>(&nameLen), 1)) {
					info.error = "Truncated BSA folder name length";
					return info;
				}
				std::string folderName(nameLen, '\0');
				if (nameLen > 0 && !in.read(folderName.data(), nameLen)) {
					info.error = "Truncated BSA folder name";
					return info;
				}
				if (!folderName.empty() && folderName.back() == '\0') {
					folderName.pop_back();
				}
				// Skip file records (16 bytes each: hash64 + size32 + offset32)
				in.seekg(static_cast<std::streamoff>(folderFileCounts[f]) * 16ll, std::ios::cur);
				folderEntries.emplace_back(NormalizeAssetPath(folderName), folderFileCounts[f]);
			}

			std::vector<char> nameBlock(totalFileNameLen);
			if (totalFileNameLen > 0) {
				in.read(nameBlock.data(), static_cast<std::streamsize>(totalFileNameLen));
			}

			std::size_t cursor = 0;
			info.filePaths.reserve(info.fileCount);
			for (const auto& [folderName, fcount] : folderEntries) {
				for (std::uint32_t i = 0; i < fcount && cursor < nameBlock.size(); ++i) {
					const char* start = nameBlock.data() + cursor;
					const char* nul = static_cast<const char*>(std::memchr(start, '\0', nameBlock.size() - cursor));
					if (!nul) {
						break;
					}
					const std::string_view fname(start, static_cast<std::size_t>(nul - start));
					cursor = static_cast<std::size_t>((nul - nameBlock.data()) + 1);
					if (folderName.empty()) {
						info.filePaths.push_back(NormalizeAssetPath(fname));
					} else {
						info.filePaths.push_back(folderName + "\\" + NormalizeAssetPath(fname));
					}
				}
			}
		}

		info.isValid = true;
		return info;
	}
}
