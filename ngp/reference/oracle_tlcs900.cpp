/**
 *    Name:        oracle_tlcs900.cpp
 *    Description: runs MAME's own TLCS-900/H disassembler (dasm900) over an image, one line per offset
 *    Version:     0.1.0
 *    Created:     27-11-2026
 *    Modified:    27-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    Usage: oracle_tlcs900 <image.bin> <base> <first offset> <end offset> <output.txt> [none|tmp95c061]
 *    Output: "AAAAAA LEN TEXT" per offset, AAAAAA the address (base + offset), the format
 *    compare_tlcs900_with_mame.py writes. The image sits at 'base' and is read as the CPU would read it
 *    there: MAME gets base + offset as pc and reads the bytes that follow it through a mask of the image's
 *    size, so the base is a multiple of the size (the cartridge's 2 MB at 200000, the BIOS's 64 KB at
 *    FF0000) and the reads past the end wrap to its start. MAME uses pc for the targets of the relative
 *    jumps, which it masks to 24 bits, and of the PC-relative memory form, which it does not. 'none' is
 *    dasm900 with no names (tlcs900_disassembler()); 'tmp95c061', the default, is the TMP95C061's (its
 *    create_disassembler: the names of the registers at 000000-00007F, for an 8- or 16-bit address or
 *    immediate, and of the micro DMA's control registers for LDC), the one ngpref's --log writes.
 */
#include "emu.h"
#include "tmp95c061.h"
#include "dasm900.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <new>
#include <sstream>
#include <vector>

namespace
{

// MAME's TMP95C061, only to reach its create_disassembler: built in zeroed memory, as test_tmp95c061 builds
// it, and never started
class oracle_cpu : public tmp95c061_device
{
public:
	explicit oracle_cpu(const machine_config &config)
		: tmp95c061_device(config, "maincpu", nullptr, 6144000)
	{
	}

	std::unique_ptr<util::disasm_interface> disassembler() { return create_disassembler(); }
};

std::unique_ptr<util::disasm_interface> tmp95c061_disassembler()
{
	alignas(oracle_cpu) static unsigned char buffer[sizeof(oracle_cpu)];
	std::memset(buffer, 0, sizeof(buffer));
	oracle_cpu *cpu = new (buffer) oracle_cpu(machine_config());
	return cpu->disassembler();
}

}

int main(int argc, char **argv)
{
	if (argc != 6 && argc != 7)
	{
		std::fprintf(stderr,
			"Usage: oracle_tlcs900 <image.bin> <base> <first offset> <end offset> <output.txt> [none|tmp95c061]\n");
		return 1;
	}

	std::ifstream input(argv[1], std::ios::binary);
	std::vector<u8> image((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
	if (image.empty() || (image.size() & (image.size() - 1)) != 0)
	{
		std::fprintf(stderr, "The image must be a non-empty power-of-two size\n");
		return 1;
	}
	const u32 base = u32(std::strtoul(argv[2], nullptr, 0));
	const u32 first = u32(std::strtoul(argv[3], nullptr, 0));
	const u32 end = u32(std::strtoul(argv[4], nullptr, 0));
	if ((base & u32(image.size() - 1)) != 0 || base > 0xFFFFFF || end > image.size() || first > end)
	{
		std::fprintf(stderr, "The base must be a multiple of the image's size, the offsets inside it\n");
		return 1;
	}

	const char *names = argc == 7 ? argv[6] : "tmp95c061";
	std::unique_ptr<util::disasm_interface> disassembler;
	if (std::strcmp(names, "tmp95c061") == 0)
		disassembler = tmp95c061_disassembler();
	else if (std::strcmp(names, "none") == 0)
		disassembler = std::make_unique<tlcs900_disassembler>();
	else
	{
		std::fprintf(stderr, "The names are 'none' or 'tmp95c061', not '%s'\n", names);
		return 1;
	}

	const util::disasm_interface::data_buffer buffer(image.data(), u32(image.size() - 1));
	std::ofstream output(argv[5], std::ios::binary);
	if (!output)
	{
		std::fprintf(stderr, "%s could not be written\n", argv[5]);
		return 1;
	}
	char prefix[32];
	for (u32 offset = first; offset < end; offset++)
	{
		std::ostringstream text;
		const u32 result = disassembler->disassemble(text, base + offset, buffer, buffer);
		std::snprintf(prefix, sizeof(prefix), "%06X %u ", base + offset, result & util::disasm_interface::LENGTHMASK);
		output << prefix << text.str() << '\n';
	}
	return 0;
}
