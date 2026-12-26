// SPDX-License-Identifier: GPL-3.0-or-later
#include "SkyForge/ZlibInflate.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace SkyForge
{
	namespace
	{
		constexpr std::size_t kMaxBits = 15;

		class BitReader
		{
		public:
			BitReader(const std::uint8_t* a_data, std::size_t a_size) noexcept :
				data_(a_data),
				size_(a_size)
			{}

			[[nodiscard]] bool ReadBits(std::size_t a_count, std::uint32_t& a_out) noexcept
			{
				while (bitCount_ < a_count) {
					if (bytePos_ >= size_) {
						return false;
					}
					bitBuf_ |= static_cast<std::uint64_t>(data_[bytePos_++]) << bitCount_;
					bitCount_ += 8;
				}
				const std::uint64_t mask = (a_count == 64) ? ~0ull : ((1ull << a_count) - 1ull);
				a_out = static_cast<std::uint32_t>(bitBuf_ & mask);
				bitBuf_ >>= a_count;
				bitCount_ -= a_count;
				return true;
			}

			void AlignToByte() noexcept
			{
				const std::size_t drop = bitCount_ & 7u;
				bitBuf_ >>= drop;
				bitCount_ -= drop;
			}

			[[nodiscard]] bool ReadBytes(std::uint8_t* a_dst, std::size_t a_count) noexcept
			{
				for (std::size_t i = 0; i < a_count; ++i) {
					std::uint32_t b = 0;
					if (!ReadBits(8, b)) {
						return false;
					}
					a_dst[i] = static_cast<std::uint8_t>(b);
				}
				return true;
			}

			[[nodiscard]] std::size_t RemainingBytes() const noexcept
			{
				return (size_ - bytePos_) + (bitCount_ / 8u);
			}

			[[nodiscard]] bool ReadRemainingBytes(std::uint8_t* a_dst, std::size_t a_count) noexcept
			{
				return ReadBytes(a_dst, a_count);
			}

		private:
			const std::uint8_t* data_{ nullptr };
			std::size_t         size_{ 0 };
			std::size_t         bytePos_{ 0 };
			std::uint64_t       bitBuf_{ 0 };
			std::size_t         bitCount_{ 0 };
		};

		struct HuffmanTable
		{
			std::array<std::uint16_t, kMaxBits + 1> count{};
			std::vector<std::uint16_t>              symbols;
			bool                                    valid{ false };

			bool Build(const std::uint8_t* a_lengths, std::size_t a_numSymbols)
			{
				count.fill(0);
				for (std::size_t i = 0; i < a_numSymbols; ++i) {
					if (a_lengths[i] > kMaxBits) {
						return false;
					}
					++count[a_lengths[i]];
				}
				if (count[0] == a_numSymbols) {
					// Empty tree (valid for unused distance tables in dynamic blocks)
					symbols.clear();
					valid = true;
					return true;
				}

				int left = 1;
				for (std::size_t len = 1; len <= kMaxBits; ++len) {
					left <<= 1;
					left -= count[len];
					if (left < 0) {
						return false;
					}
				}

				std::array<std::uint16_t, kMaxBits + 1> offsets{};
				for (std::size_t len = 1; len < kMaxBits; ++len) {
					offsets[len + 1] = static_cast<std::uint16_t>(offsets[len] + count[len]);
				}

				symbols.assign(a_numSymbols, 0);
				for (std::size_t sym = 0; sym < a_numSymbols; ++sym) {
					const auto len = a_lengths[sym];
					if (len != 0) {
						symbols[offsets[len]++] = static_cast<std::uint16_t>(sym);
					}
				}
				valid = true;
				return true;
			}

			[[nodiscard]] bool Decode(BitReader& a_br, std::uint16_t& a_sym) const noexcept
			{
				if (!valid || symbols.empty()) {
					return false;
				}
				int         code = 0;
				int         first = 0;
				std::size_t index = 0;
				for (std::size_t len = 1; len <= kMaxBits; ++len) {
					std::uint32_t bit = 0;
					if (!a_br.ReadBits(1, bit)) {
						return false;
					}
					code |= static_cast<int>(bit);
					const int cnt = count[len];
					if (code - cnt < first) {
						a_sym = symbols[index + static_cast<std::size_t>(code - first)];
						return true;
					}
					index += static_cast<std::size_t>(cnt);
					first += cnt;
					first <<= 1;
					code <<= 1;
				}
				return false;
			}
		};

		constexpr std::array<std::uint16_t, 29> kLenBase = {
			3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
			35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
		};
		constexpr std::array<std::uint8_t, 29> kLenExtra = {
			0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
			3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
		};
		constexpr std::array<std::uint16_t, 30> kDistBase = {
			1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
			257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577
		};
		constexpr std::array<std::uint8_t, 30> kDistExtra = {
			0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
			7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
		};
		constexpr std::array<std::uint8_t, 19> kCodeLenOrder = {
			16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
		};

		bool DecodeCodes(
			BitReader&                 a_br,
			const HuffmanTable&        a_litLen,
			const HuffmanTable&        a_dist,
			std::vector<std::uint8_t>& a_out,
			std::size_t                a_maxOut,
			std::string&               a_err)
		{
			while (true) {
				std::uint16_t sym = 0;
				if (!a_litLen.Decode(a_br, sym)) {
					a_err = "Invalid literal/length Huffman code";
					return false;
				}
				if (sym < 256) {
					if (a_out.size() >= a_maxOut) {
						a_err = "Decompressed output exceeded safety limit";
						return false;
					}
					a_out.push_back(static_cast<std::uint8_t>(sym));
				} else if (sym == 256) {
					return true;
				} else if (sym <= 285) {
					const std::size_t lenIdx = static_cast<std::size_t>(sym - 257);
					std::uint32_t     extra = 0;
					if (kLenExtra[lenIdx] > 0 && !a_br.ReadBits(kLenExtra[lenIdx], extra)) {
						a_err = "Truncated length extra bits";
						return false;
					}
					const std::size_t length = kLenBase[lenIdx] + extra;

					std::uint16_t distSym = 0;
					if (!a_dist.Decode(a_br, distSym) || distSym >= 30) {
						a_err = "Invalid distance Huffman code";
						return false;
					}
					std::uint32_t distExtra = 0;
					if (kDistExtra[distSym] > 0 && !a_br.ReadBits(kDistExtra[distSym], distExtra)) {
						a_err = "Truncated distance extra bits";
						return false;
					}
					const std::size_t distance = kDistBase[distSym] + distExtra;
					if (distance == 0 || distance > a_out.size()) {
						a_err = "Invalid LZ77 back-reference distance";
						return false;
					}
					if (a_out.size() + length > a_maxOut) {
						a_err = "Decompressed output exceeded safety limit";
						return false;
					}
					for (std::size_t i = 0; i < length; ++i) {
						a_out.push_back(a_out[a_out.size() - distance]);
					}
				} else {
					a_err = "Reserved literal/length symbol encountered";
					return false;
				}
			}
		}

		bool BuildFixedTables(HuffmanTable& a_litLen, HuffmanTable& a_dist)
		{
			std::array<std::uint8_t, 288> litLens{};
			for (std::size_t i = 0; i <= 143; ++i) litLens[i] = 8;
			for (std::size_t i = 144; i <= 255; ++i) litLens[i] = 9;
			for (std::size_t i = 256; i <= 279; ++i) litLens[i] = 7;
			for (std::size_t i = 280; i <= 287; ++i) litLens[i] = 8;
			std::array<std::uint8_t, 32> distLens{};
			distLens.fill(5);
			return a_litLen.Build(litLens.data(), litLens.size()) && a_dist.Build(distLens.data(), distLens.size());
		}

		bool BuildDynamicTables(BitReader& a_br, HuffmanTable& a_litLen, HuffmanTable& a_dist, std::string& a_err)
		{
			std::uint32_t hlit = 0, hdist = 0, hclen = 0;
			if (!a_br.ReadBits(5, hlit) || !a_br.ReadBits(5, hdist) || !a_br.ReadBits(4, hclen)) {
				a_err = "Truncated dynamic Huffman header";
				return false;
			}
			const std::size_t nlen = hlit + 257;
			const std::size_t ndist = hdist + 1;
			const std::size_t ncode = hclen + 4;
			if (nlen > 286 || ndist > 30) {
				a_err = "Dynamic Huffman symbol counts out of range";
				return false;
			}

			std::array<std::uint8_t, 19> clLens{};
			for (std::size_t i = 0; i < ncode; ++i) {
				std::uint32_t v = 0;
				if (!a_br.ReadBits(3, v)) {
					a_err = "Truncated code-length table";
					return false;
				}
				clLens[kCodeLenOrder[i]] = static_cast<std::uint8_t>(v);
			}

			HuffmanTable clTable;
			if (!clTable.Build(clLens.data(), clLens.size())) {
				a_err = "Invalid code-length Huffman tree";
				return false;
			}

			std::vector<std::uint8_t> lengths(nlen + ndist, 0);
			std::size_t               idx = 0;
			while (idx < lengths.size()) {
				std::uint16_t sym = 0;
				if (!clTable.Decode(a_br, sym)) {
					a_err = "Failed to decode dynamic Huffman code length";
					return false;
				}
				if (sym < 16) {
					lengths[idx++] = static_cast<std::uint8_t>(sym);
				} else {
					std::uint8_t  val = 0;
					std::size_t   repeat = 0;
					std::uint32_t extra = 0;
					if (sym == 16) {
						if (idx == 0 || !a_br.ReadBits(2, extra)) {
							a_err = "Invalid repeat-previous code length";
							return false;
						}
						val = lengths[idx - 1];
						repeat = 3 + extra;
					} else if (sym == 17) {
						if (!a_br.ReadBits(3, extra)) {
							a_err = "Truncated repeat-zero (17)";
							return false;
						}
						repeat = 3 + extra;
					} else {
						if (!a_br.ReadBits(7, extra)) {
							a_err = "Truncated repeat-zero (18)";
							return false;
						}
						repeat = 11 + extra;
					}
					if (idx + repeat > lengths.size()) {
						a_err = "Dynamic Huffman code lengths overflow";
						return false;
					}
					for (std::size_t r = 0; r < repeat; ++r) {
						lengths[idx++] = val;
					}
				}
			}

			if (!a_litLen.Build(lengths.data(), nlen) || !a_dist.Build(lengths.data() + nlen, ndist)) {
				a_err = "Failed to build dynamic literal/distance Huffman trees";
				return false;
			}
			return true;
		}
	}

	std::uint32_t ComputeAdler32(const std::uint8_t* a_data, std::size_t a_size) noexcept
	{
		std::uint32_t s1 = 1;
		std::uint32_t s2 = 0;
		for (std::size_t i = 0; i < a_size; ++i) {
			s1 = (s1 + a_data[i]) % 65521u;
			s2 = (s2 + s1) % 65521u;
		}
		return (s2 << 16) | s1;
	}

	InflateResult InflateZlib(
		const std::uint8_t* a_src,
		std::size_t         a_srcSize,
		std::size_t         a_expectedSize)
	{
		InflateResult res{};
		if (!a_src || a_srcSize < 6) {
			res.error = "Zlib stream too short";
			return res;
		}

		const std::uint8_t cmf = a_src[0];
		const std::uint8_t flg = a_src[1];
		if ((cmf & 0x0Fu) != 8u || (((static_cast<std::uint16_t>(cmf) << 8) | flg) % 31u) != 0) {
			res.error = "Invalid zlib header";
			return res;
		}
		if ((flg & 0x20u) != 0) {
			res.error = "Preset zlib dictionaries are unsupported";
			return res;
		}

		const std::size_t maxOut = (a_expectedSize > 0)
		                               ? std::max<std::size_t>(a_expectedSize, 64u)
		                               : (64u * 1024u * 1024u);
		if (a_expectedSize > 0 && a_expectedSize <= maxOut) {
			res.data.reserve(a_expectedSize);
		}

		BitReader br(a_src + 2, a_srcSize - 6);
		bool      isFinal = false;
		while (!isFinal) {
			std::uint32_t bfinal = 0, btype = 0;
			if (!br.ReadBits(1, bfinal) || !br.ReadBits(2, btype)) {
				res.error = "Truncated DEFLATE block header";
				return res;
			}
			isFinal = (bfinal != 0);

			if (btype == 0) {
				br.AlignToByte();
				std::uint8_t hdr[4]{};
				if (!br.ReadBytes(hdr, 4)) {
					res.error = "Truncated stored block length";
					return res;
				}
				const std::uint16_t len = static_cast<std::uint16_t>(hdr[0] | (hdr[1] << 8));
				const std::uint16_t nlen = static_cast<std::uint16_t>(hdr[2] | (hdr[3] << 8));
				if (static_cast<std::uint16_t>(len ^ nlen) != 0xFFFFu) {
					res.error = "Stored block length complement mismatch";
					return res;
				}
				if (res.data.size() + len > maxOut) {
					res.error = "Stored block exceeds output limit";
					return res;
				}
				const std::size_t oldSz = res.data.size();
				res.data.resize(oldSz + len);
				if (!br.ReadBytes(res.data.data() + oldSz, len)) {
					res.error = "Truncated stored block payload";
					return res;
				}
			} else if (btype == 1) {
				HuffmanTable litLen, dist;
				if (!BuildFixedTables(litLen, dist) || !DecodeCodes(br, litLen, dist, res.data, maxOut, res.error)) {
					if (res.error.empty()) {
						res.error = "Fixed Huffman decode failure";
					}
					return res;
				}
			} else if (btype == 2) {
				HuffmanTable litLen, dist;
				if (!BuildDynamicTables(br, litLen, dist, res.error) ||
					!DecodeCodes(br, litLen, dist, res.data, maxOut, res.error)) {
					return res;
				}
			} else {
				res.error = "Reserved DEFLATE block type (3)";
				return res;
			}
		}

		const std::uint32_t expectedAdler =
			(static_cast<std::uint32_t>(a_src[a_srcSize - 4]) << 24) |
			(static_cast<std::uint32_t>(a_src[a_srcSize - 3]) << 16) |
			(static_cast<std::uint32_t>(a_src[a_srcSize - 2]) << 8) |
			static_cast<std::uint32_t>(a_src[a_srcSize - 1]);
		const std::uint32_t actualAdler = ComputeAdler32(res.data.data(), res.data.size());
		if (actualAdler != expectedAdler) {
			res.error = "Zlib Adler-32 checksum mismatch";
			return res;
		}

		res.ok = true;
		return res;
	}
}
