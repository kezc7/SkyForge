// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace SkyForge
{
	struct InflateResult
	{
		bool                      ok{ false };
		std::string               error;
		std::vector<std::uint8_t> data;
	};

	// Clean-room RFC 1950 (zlib) + RFC 1951 (DEFLATE) inflater supporting stored,
	// fixed Huffman, and dynamic Huffman blocks with Adler-32 integrity validation.
	[[nodiscard]] InflateResult InflateZlib(
		const std::uint8_t* a_src,
		std::size_t         a_srcSize,
		std::size_t         a_expectedSize = 0);

	// Helper for computing Adler-32 checksums (used by tests & verification).
	[[nodiscard]] std::uint32_t ComputeAdler32(const std::uint8_t* a_data, std::size_t a_size) noexcept;
}
