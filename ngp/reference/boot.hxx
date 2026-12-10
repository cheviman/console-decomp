/**
 *    Name:        boot.hxx
 *    Description: ngpref's --boot: the BIOS's boot in C (ngp/bios.h) put in place of the BIOS's at the hand-over
 *    Version:     0.2.0
 *    Created:     27-11-2026
 *    Modified:    10-12-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    At the hand-over (handover.hxx's: the first instruction at the cartridge's entry) the boot in C runs, with
 *    what a host gives it taken from the BIOS's run: whether the NVRAM was loaded, the frames since the last
 *    battery reading (6C18), the language (6F87) and the date the BIOS wrote at 091-097. The palette it puts in
 *    008380-0083FF is its own constants (ngp_bios_mono_palette), checked once against the dump's 16 bytes at
 *    FF50B5 (NGP_BIOS_MONO_PALETTE): a difference stops ngpref. Its writes are put in
 *    place of what the BIOS left: the work RAM as it was at power on, the I/O at 000080-0000BF as at power on and
 *    the K2GE's 16 KB as its reset leaves them (ngp_k2ge_reset), each with the boot's writes; the K2GE's status
 *    at 010 is the chip's timing and is kept. The rest of the console goes on as the BIOS left it, and the boot
 *    is compared with it instead: the CPU's registers, the TMP95C061's own registers (its chip keeps running:
 *    the boot's writes against the BIOS's last ones), and the time, the Z80 and the sound chips, which are kept.
 *
 *    The file says each way the boot differs from the BIOS (an `unlike` line): a CPU register; a TMP95C061
 *    register the BIOS wrote and the boot did not, or with another value, or the other way round; a byte of the
 *    I/O, put in place, unlike the BIOS's, but for the sound side's ports the boot leaves out (A0, A1 and BA,
 *    listed apart); an I/O or K2GE register the BIOS wrote and the boot did not; a byte of the RAM or the K2GE
 *    the boot wrote with another value than the BIOS left; a write outside those; and, at the end of the run,
 *    each byte the program read before writing it that the BIOS had set in the RAM and the boot did not write.
 *    The run goes on with the boot's console, so that its pictures, its sound and the program's bus
 *    (--bus-hashes) can be compared with a run without it.
 */

bool g_boot = false;                  // --boot
bool g_boot_restart = false;          // the NVRAM was loaded (MAME's restart at FF1800)

namespace
{

bool g_boot_done = false;
ngp_boot g_boot_settings = {};
ngp_boot_cpu g_boot_cpu = {};
std::vector<std::pair<uint32_t, uint8_t>> g_boot_writes;
std::vector<uint8_t> g_boot_wrote;    // 000000-00BFFF: the boot wrote it
std::vector<std::string> g_boot_unlike;
std::vector<std::string> g_boot_sound;
uint64_t g_boot_ram_changed = 0, g_boot_k2ge_changed = 0;

// The sound side's ports: the T6W28's (A0, A1) and the Z80's NMI (BA)
bool boot_sound_port(uint32_t address)
{
	return address == 0xA0 || address == 0xA1 || address == 0xBA;
}

void boot_write(uint32_t address, uint8_t data)
{
	g_boot_writes.push_back({ address & 0x00FFFFFF, data });
}

void boot_note(const char *kind, uint32_t address, int bios, int boot)
{
	char bios_text[3] = "--", boot_text[3] = "--";
	if (bios >= 0)
		std::snprintf(bios_text, sizeof(bios_text), "%02X", bios);
	if (boot >= 0)
		std::snprintf(boot_text, sizeof(boot_text), "%02X", boot);
	char line[64];
	std::snprintf(line, sizeof(line), "unlike %s %06X %s %s", kind, address, bios_text, boot_text);
	g_boot_unlike.push_back(line);
}

// The boot's CPU registers in handover.hxx's order (g_handover_registers)
void boot_cpu_registers(uint32_t *values)
{
	const ngp_boot_cpu &cpu = g_boot_cpu;
	uint32_t index = 0;
	values[index++] = cpu.pc;
	values[index++] = cpu.sr;
	for (uint32_t bank = 0; bank < 4; bank++)
	{
		values[index++] = cpu.xwa[bank];
		values[index++] = cpu.xbc[bank];
		values[index++] = cpu.xde[bank];
		values[index++] = cpu.xhl[bank];
	}
	values[index++] = cpu.xix;
	values[index++] = cpu.xiy;
	values[index++] = cpu.xiz;
	values[index++] = cpu.xnsp;
	values[index++] = cpu.xssp;
	for (uint32_t channel = 0; channel < 4; channel++)
		values[index++] = cpu.dmas[channel];
	for (uint32_t channel = 0; channel < 4; channel++)
		values[index++] = cpu.dmad[channel];
	for (uint32_t channel = 0; channel < 4; channel++)
		values[index++] = cpu.dmac[channel];
	for (uint32_t channel = 0; channel < 4; channel++)
		values[index++] = cpu.dmam[channel];
}

const char *const kBootRegisterNames[39] =
{
	"PC", "SR", "XWA0", "XBC0", "XDE0", "XHL0", "XWA1", "XBC1", "XDE1", "XHL1", "XWA2", "XBC2", "XDE2", "XHL2",
	"XWA3", "XBC3", "XDE3", "XHL3", "XIX", "XIY", "XIZ", "XNSP", "XSSP", "DMAS0", "DMAS1", "DMAS2", "DMAS3",
	"DMAD0", "DMAD1", "DMAD2", "DMAD3", "DMAC0", "DMAC1", "DMAC2", "DMAC3", "DMAM0", "DMAM1", "DMAM2", "DMAM3"
};

} // namespace

// After handover_instruction: at the hand-over, the boot in C put in place of the BIOS's and compared with it
void boot_instruction()
{
	if (!g_boot || g_boot_done || !g_handover_done)
		return;
	g_boot_done = true;

	// What the host gives the boot, as the BIOS's run left it
	g_boot_settings.restart = g_boot_restart;
	g_boot_settings.ad_frames = uint16_t(g_handover_main_ram[0x2C18] | (g_handover_main_ram[0x2C19] << 8));
	g_boot_settings.language = g_handover_main_ram[0x2F87];
	for (uint32_t index = 0; index < 7; index++)
		g_boot_settings.date[index] = g_bios_last[0x91 + index];
	// The boot's palette is constants: they must be the dump's own 16 bytes at FF50B5
	if (std::memcmp(ngp_bios_mono_palette, ngp_board.bios + (NGP_BIOS_MONO_PALETTE - 0xFF0000u),
			NGP_BIOS_MONO_PALETTE_SIZE) != 0)
	{
		std::fprintf(stderr, "ngpref --boot: the boot's palette constants are not the BIOS's bytes at %06X:", (unsigned)NGP_BIOS_MONO_PALETTE);
		std::fprintf(stderr, "\n  boot's:");
		for (uint32_t index = 0; index < NGP_BIOS_MONO_PALETTE_SIZE; index++)
			std::fprintf(stderr, " %02X", ngp_bios_mono_palette[index]);
		std::fprintf(stderr, "\n  BIOS's:");
		for (uint32_t index = 0; index < NGP_BIOS_MONO_PALETTE_SIZE; index++)
			std::fprintf(stderr, " %02X", ngp_board.bios[NGP_BIOS_MONO_PALETTE - 0xFF0000u + index]);
		std::fprintf(stderr, "\n");
		std::exit(1);
	}
	ngp_bios_boot(&g_boot_settings, g_handover_entry, boot_write, &g_boot_cpu);

	// The boot's console: the RAM and the I/O from power on, the K2GE from its reset, with the boot's writes
	uint8_t k2ge[NGP_K2GE_SIZE];
	ngp_k2ge_reset(k2ge);
	std::memcpy(ngp_board.main_ram, g_power_main_ram, sizeof(ngp_board.main_ram));
	std::memcpy(ngp_board.io, g_power_io, sizeof(ngp_board.io));
	uint8_t internal[0x80] = {};
	g_boot_wrote.assign(0xC000, 0);
	for (const auto &[address, data] : g_boot_writes)
	{
		if (address < 0x80)
			internal[address] = data;
		else if (address < 0xC0)
			ngp_board.io[address - 0x80] = data;
		else if (address >= 0x4000 && address < 0x7000)
			ngp_board.main_ram[address - 0x4000] = data;
		else if (address >= 0x8000 && address < 0xC000)
			ngp_k2ge_write(k2ge, address - 0x8000, data);
		else
		{
			boot_note("outside", address, -1, data);
			continue;
		}
		g_boot_wrote[address] = 1;
	}
	k2ge[0x010] = nv_memory()[0x010];
	nv_load(k2ge);
	std::memcpy(g_runtime_k2ge, k2ge, NGP_K2GE_SIZE);

	// The CPU's registers
	uint32_t registers[39];
	boot_cpu_registers(registers);
	for (uint32_t index = 0; index < 39; index++)
		if (registers[index] != g_handover_registers[index])
		{
			char line[64];
			std::snprintf(line, sizeof(line), "unlike cpu %s %08X %08X", kBootRegisterNames[index],
				g_handover_registers[index], registers[index]);
			g_boot_unlike.push_back(line);
		}

	// The TMP95C061's own registers: the BIOS's last writes
	for (uint32_t address = 0; address < 0x80; address++)
	{
		const bool bios = g_bios_count[address] != 0, boot = g_boot_wrote[address] != 0;
		if (bios != boot || (bios && g_bios_last[address] != internal[address]))
			boot_note("internal", address, bios ? g_bios_last[address] : -1, boot ? internal[address] : -1);
	}

	// The I/O, as the program finds it
	for (uint32_t address = 0x80; address < 0xC0; address++)
	{
		const bool bios = g_bios_count[address] != 0, boot = g_boot_wrote[address] != 0;
		if (boot_sound_port(address))
		{
			if (bios)
			{
				char line[32];
				std::snprintf(line, sizeof(line), "sound %06X %02X", address, g_bios_last[address]);
				g_boot_sound.push_back(line);
			}
			if (!boot)
				continue;
		}
		const uint8_t bios_byte = g_handover_io[address - 0x80], boot_byte = ngp_board.io[address - 0x80];
		if (bios_byte != boot_byte || (bios && !boot))
			boot_note("io", address, bios_byte, boot ? boot_byte : -1);
	}

	// The RAM's bytes the boot wrote, and how many it left unlike the BIOS's
	for (uint32_t index = 0; index < 0x3000; index++)
	{
		const uint32_t address = 0x4000 + index;
		const uint8_t bios_byte = g_handover_main_ram[index], boot_byte = ngp_board.main_ram[index];
		if (g_boot_wrote[address] && bios_byte != boot_byte)
			boot_note("ram", address, bios_byte, boot_byte);
		else if (bios_byte != boot_byte)
			g_boot_ram_changed++;
	}

	// The K2GE: the registers the BIOS wrote, the bytes the boot wrote, and how many it left unlike the BIOS's
	for (uint32_t offset = 0; offset < NGP_K2GE_SIZE; offset++)
	{
		const uint32_t address = 0x8000 + offset;
		const bool bios = offset < 0x800 && g_bios_count[0x100 + offset] != 0, boot = g_boot_wrote[address] != 0;
		const uint8_t bios_byte = g_handover_k2ge[offset], boot_byte = k2ge[offset];
		if ((boot && bios_byte != boot_byte) || (bios && !boot))
			boot_note("k2ge", address, bios_byte, boot ? boot_byte : -1);
		else if (bios_byte != boot_byte)
			g_boot_k2ge_changed++;
	}
}

bool boot_write_file(const std::string &path)
{
	std::ofstream file(path);
	if (!file)
		return false;
	file << "# The BIOS's boot in C (ngp/bios.h) put in place of the BIOS's at the hand-over, by ngpref's --boot\n";
	if (!g_boot_done)
	{
		file << "boot none\n";
		return bool(file);
	}
	// The bytes the program read before writing them that the BIOS had set in the RAM and the boot did not write
	for (const handover_byte &byte : g_handover_bytes)
		if (byte.set && byte.address >= 0x4000 && byte.address < 0x7000 && !g_boot_wrote[byte.address])
			boot_note("read", byte.address, byte.hand_over, -1);

	char line[160];
	std::snprintf(line, sizeof(line), "boot frame %" PRIu64 " restart %d ad_frames %04X language %02X date",
		g_handover_frame, g_boot_settings.restart, g_boot_settings.ad_frames, g_boot_settings.language);
	file << line;
	for (uint8_t byte : g_boot_settings.date)
	{
		std::snprintf(line, sizeof(line), " %02X", byte);
		file << line;
	}
	uint64_t writes[4] = {};
	for (const auto &write : g_boot_writes)
		writes[write.first < 0x80 ? 0 : write.first < 0xC0 ? 1 : write.first < 0x8000 ? 2 : 3]++;
	std::snprintf(line, sizeof(line), "\nwrites %zu: internal %" PRIu64 ", io %" PRIu64 ", ram %" PRIu64 ", k2ge %" PRIu64 "\n",
		g_boot_writes.size(), writes[0], writes[1], writes[2], writes[3]);
	file << line;
	file << "# How the boot differs from the BIOS: unlike KIND ADDRESS BIOS BOOT (-- not written; cpu: the register)\n";
	for (const std::string &text : g_boot_unlike)
		file << text << '\n';
	file << "# The BIOS's writes to the sound side's ports, which the boot leaves out: sound ADDRESS LAST\n";
	for (const std::string &text : g_boot_sound)
		file << text << '\n';
	file << "# The bytes the boot left unlike the BIOS's and did not write (the program reads none of them before"
		" writing it, or a `read` line above says so)\n";
	std::snprintf(line, sizeof(line), "changed ram %" PRIu64 "\nchanged k2ge %" PRIu64 "\nunlike %zu\n",
		g_boot_ram_changed, g_boot_k2ge_changed, g_boot_unlike.size());
	file << line;
	return bool(file);
}
