#include <shared/system.h>
#include <shared/testing.h>
#include <shared/file_io.h>
#include <shared/path.h>
#include <beeb/BBCMicro.h>
#include <beeb/BBCMicroState.h>
#include <beeb/StateSerialiser.h>
#include <beeb/type.h>
#include <beeb/scsi.h>
#include <beeb/video.h>
#include <beeb/sound.h>
#include <beeb/DiscInterface.h>
#include <beeb/MemoryDiscImage.h>
#include <beeb/DiscGeometry.h>
#include <vector>
#include <memory>
#include <string.h>

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

// Compiling isn't much of a test for a serialiser: leaving a field out
// produces something that saves and loads perfectly happily, and then behaves
// subtly differently afterwards.
//
// So the test here is a divergence test. Run a machine, save it, then keep
// running. Separately, load the saved state into a fresh machine and run that
// for the same number of cycles. If everything that affects execution made it
// into the state, the two machines end up identical; if anything was missed,
// they drift apart, and the states they save no longer match.
//
// Running for long enough for interrupts, the CRTC and the VIA timers to be in
// mid-flight matters - a state saved at an uninteresting moment would hide
// most of the ways this can go wrong.

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

static std::shared_ptr<const std::array<uint8_t, 16384>> LoadROM(const std::string &name) {
    std::string path = PathJoined(b2_SOURCE_DIR, "etc/roms", name);

    std::vector<uint8_t> data;
    TEST_TRUE(LoadFile(&data, path, nullptr));

    auto rom = std::make_shared<std::array<uint8_t, 16384>>();
    TEST_LE_UU(data.size(), rom->size());
    memcpy(rom->data(), data.data(), data.size());

    return rom;
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

static std::shared_ptr<const std::vector<uint8_t>> LoadSideways(const std::string &name) {
    std::shared_ptr<const std::array<uint8_t, 16384>> rom = LoadROM(name);
    return std::make_shared<std::vector<uint8_t>>(rom->begin(), rom->end());
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

// The Master's NVRAM has to be plausible or the MOS sits in a configuration
// error rather than getting on with running.
static std::vector<uint8_t> GetMasterNVRAM() {
    std::vector<uint8_t> nvram(50);

    nvram[5] = 0xC9;        //LANG 12; FS 9
    nvram[6] = 0xFF;        //INSERT 0...7
    nvram[7] = 0xFF;        //INSERT 8...15
    nvram[10] = 0x17;       //MODE 7; SHADOW 0; TV 0 1
    nvram[11] = 0x80;       //FLOPPY
    nvram[12] = 55;         //DELAY 55
    nvram[13] = 0x03;       //REPEAT 3
    nvram[15] = 1 << 5 | 1; //PRINT 1; TUBE

    return nvram;
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

// A disc image with nothing meaningful on it. The contents don't matter - what
// matters is that a disc image is present, so the drive and the 1770 have
// something to do and the image itself has to survive the round trip.
static std::shared_ptr<DiscImage> CreateTestDiscImage() {
    std::vector<uint8_t> data(SSD_GEOMETRY.GetTotalNumBytes());
    for (size_t i = 0; i < data.size(); ++i) {
        data[i] = (uint8_t)(i * 7 + 1);
    }

    return MemoryDiscImage::LoadFromBuffer("test.ssd",
                                           "test",
                                           data.data(),
                                           data.size(),
                                           SSD_GEOMETRY,
                                           nullptr);
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

struct TestConfig {
    const char *name = nullptr;
    BBCMicroTypeID type_id = BBCMicroTypeID_B;
    const char *os_rom = nullptr;

    // bank -> rom file, or null.
    const char *sideways_roms[16] = {};

    // banks to fit as sideways RAM.
    bool sideways_ram[16] = {};

    const DiscInterface *disc_interface = nullptr;
    bool disc_image = false;

    BBCMicroParasiteType parasite_type = BBCMicroParasiteType_None;
    const char *parasite_os_rom = nullptr;

    bool nvram = false;
};

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

static std::unique_ptr<BBCMicro> CreateMachine(const TestConfig &config) {
    ROMType rom_types[16];
    for (ROMType &rom_type : rom_types) {
        rom_type = ROMType_16KB;
    }

    HardDiskImageSet no_hard_disks;

    auto beeb = std::make_unique<BBCMicro>(CreateBBCMicroType(config.type_id, rom_types, BBCMicroTypeFlag_ROMBoard),
                                           config.disc_interface,
                                           config.parasite_type,
                                           config.nvram ? GetMasterNVRAM() : std::vector<uint8_t>(),
                                           nullptr,
                                           0,
                                           nullptr,
                                           no_hard_disks,
                                           "",
                                           CycleCount{0});

    beeb->SetOSROM(LoadROM(config.os_rom));

    for (uint8_t bank = 0; bank < 16; ++bank) {
        if (config.sideways_roms[bank]) {
            beeb->SetSidewaysROM(bank, LoadSideways(config.sideways_roms[bank]), ROMType_16KB);
        } else if (config.sideways_ram[bank]) {
            beeb->SetSidewaysRAM(bank, nullptr);
        }
    }

    if (config.parasite_os_rom) {
        std::string path = PathJoined(b2_SOURCE_DIR, "etc/roms", config.parasite_os_rom);

        std::vector<uint8_t> data;
        TEST_TRUE(LoadFile(&data, path, nullptr));

        auto rom = std::make_shared<std::array<uint8_t, 4096>>();
        TEST_LE_UU(data.size(), rom->size());
        memcpy(rom->data(), data.data(), data.size());

        beeb->SetParasiteOS(rom);
    }

    if (config.disc_image) {
        beeb->SetDiscImage(0, CreateTestDiscImage());
    }

    return beeb;
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

static void Run(BBCMicro *beeb, uint64_t num_cycles) {
    VideoDataUnit video_unit;
    SoundDataUnit sound_unit;

    CycleCount start = *beeb->GetCycleCountPtr();

    while (beeb->GetCycleCountPtr()->n - start.n < num_cycles) {
        beeb->Update(&video_unit, &sound_unit);
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

static std::vector<uint8_t> SaveState(const BBCMicro *beeb) {
    const BBCMicroUniqueState *state = beeb->GetCloneableUniqueState();
    TEST_NON_NULL(state);

    std::vector<uint8_t> data;
    StateSerialiser s(&data);
    s.Header();
    state->Save(&s);

    if (!s.IsOK()) {
        printf("FATAL: save failed: %s\n", s.GetError().c_str());
    }
    TEST_TRUE(s.IsOK());

    return data;
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

static std::unique_ptr<BBCMicro> LoadState(const std::vector<uint8_t> &data) {
    StateSerialiser s(data.data(), data.size());
    s.Header();

    std::unique_ptr<BBCMicroUniqueState> state = BBCMicroUniqueState::Load(&s);

    if (!s.IsOK()) {
        printf("FATAL: load failed: %s\n", s.GetError().c_str());
    }
    TEST_TRUE(s.IsOK());
    TEST_NON_NULL(state);

    // The whole buffer should have been consumed.
    TEST_EQ_UU(s.GetOffset(), data.size());

    return std::make_unique<BBCMicro>(*state);
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

static void CompareStates(const std::vector<uint8_t> &a,
                          const std::vector<uint8_t> &b,
                          const char *what) {
    if (a == b) {
        return;
    }

    printf("FATAL: %s: states differ\n", what);
    printf("  sizes: %zu vs %zu\n", a.size(), b.size());

    for (size_t i = 0; i < a.size() && i < b.size(); ++i) {
        if (a[i] != b[i]) {
            printf("  first difference at offset %zu: 0x%02x vs 0x%02x\n", i, a[i], b[i]);
            break;
        }
    }

    TEST_TRUE(false);
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

// The bytes have to survive an actual trip through a file, not just a buffer.
static void TestFileRoundTrip(const TestConfig &config) {
    std::unique_ptr<BBCMicro> beeb = CreateMachine(config);
    Run(beeb.get(), 2000000);

    std::vector<uint8_t> saved = SaveState(beeb.get());

    std::string path = PathJoined(TEST_OUTPUT_FOLDER, "test_state_serialisation.b2state");
    TEST_TRUE(SaveFile(saved, path, nullptr, SaveFlag_CreateFolder));

    std::vector<uint8_t> reloaded;
    TEST_TRUE(LoadFile(&reloaded, path, nullptr));

    CompareStates(saved, reloaded, "file round trip");

    // And it must still load into a working machine from there.
    std::unique_ptr<BBCMicro> loaded = LoadState(reloaded);
    std::vector<uint8_t> resaved = SaveState(loaded.get());
    CompareStates(saved, resaved, "file round trip resave");

    printf("  %s: file round trip passed\n", config.name);
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

// A state written, read back and written again must produce identical bytes.
// This catches the save and load paths disagreeing about the layout.
static void TestResaveMatches(const TestConfig &config) {
    std::unique_ptr<BBCMicro> beeb = CreateMachine(config);
    Run(beeb.get(), 2000000);

    std::vector<uint8_t> saved = SaveState(beeb.get());

    std::unique_ptr<BBCMicro> loaded = LoadState(saved);
    std::vector<uint8_t> resaved = SaveState(loaded.get());

    CompareStates(saved, resaved, "resave");

    printf("  %s: resave passed (%zu byte state)\n", config.name, saved.size());
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

// The real test: a loaded machine must carry on exactly as the original would
// have.
static void TestDivergence(const TestConfig &config, uint64_t warmup_cycles, uint64_t run_on_cycles, bool paste = false) {
    std::unique_ptr<BBCMicro> original = CreateMachine(config);
    Run(original.get(), warmup_cycles);

    if (paste) {
        original->StartPaste("PRINT 12345\r");
        // Save while the delay before the fake keypress is still in progress.
        Run(original.get(), 1234);
    }

    std::vector<uint8_t> saved = SaveState(original.get());

    // Carry on with the original.
    Run(original.get(), run_on_cycles);
    std::vector<uint8_t> expected = SaveState(original.get());

    // And with a machine restored from the saved state.
    std::unique_ptr<BBCMicro> restored = LoadState(saved);
    Run(restored.get(), run_on_cycles);
    std::vector<uint8_t> actual = SaveState(restored.get());

    CompareStates(expected, actual, "divergence");

    printf("  %s: divergence passed (warmup %llu, run on %llu%s)\n",
           config.name,
           (unsigned long long)warmup_cycles,
           (unsigned long long)run_on_cycles,
           paste ? ", paste in progress" : "");
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

int main() {
    std::vector<TestConfig> configs;

    {
        TestConfig config;
        config.name = "Model B";
        config.type_id = BBCMicroTypeID_B;
        config.os_rom = "OS12.ROM";
        config.sideways_roms[15] = "BASIC2.ROM";
        configs.push_back(config);

        // Sideways RAM is a separate set of buffers from sideways ROM, and is
        // writable, so it needs covering too.
        config.name = "Model B + sideways RAM";
        config.sideways_ram[4] = true;
        config.sideways_ram[5] = true;
        configs.push_back(config);
    }

    {
        // Exercises the 1770, the drives, and the disc image itself.
        TestConfig config;
        config.name = "Model B + Acorn 1770 + disc";
        config.type_id = BBCMicroTypeID_B;
        config.os_rom = "OS12.ROM";
        config.sideways_roms[15] = "BASIC2.ROM";
        config.sideways_roms[14] = "acorn/DFS-2.26.rom";
        config.disc_interface = &DISC_INTERFACE_ACORN_1770;
        config.disc_image = true;
        configs.push_back(config);
    }

    {
        // Exercises the tube and the parasite 6502, including its own
        // mid-instruction state.
        TestConfig config;
        config.name = "Model B + 6502 second processor";
        config.type_id = BBCMicroTypeID_B;
        config.os_rom = "OS12.ROM";
        config.sideways_roms[15] = "BASIC2.ROM";
        config.parasite_type = BBCMicroParasiteType_External3MHz6502;
        config.parasite_os_rom = "TUBE110.rom";
        configs.push_back(config);
    }

    {
        // Shadow RAM and the B+ paging arrangement.
        TestConfig config;
        config.name = "B+";
        config.type_id = BBCMicroTypeID_BPlus;
        config.os_rom = "B+MOS.rom";
        config.sideways_roms[15] = "BASIC2.ROM";
        configs.push_back(config);
    }

    {
        // The Master brings in the MC146818 RTC and ACCCON.
        TestConfig config;
        config.name = "Master 128";
        config.type_id = BBCMicroTypeID_Master;
        config.os_rom = "M128/3.20/mos.rom";
        config.sideways_roms[12] = "M128/3.20/basic4.rom";
        config.sideways_roms[13] = "M128/3.20/adfs.rom";
        config.sideways_roms[14] = "M128/3.20/dfs.rom";
        config.disc_interface = &DISC_INTERFACE_MASTER128;
        config.nvram = true;
        configs.push_back(config);
    }

    {
        // And the Compact brings in the PCD8572 EEPROM.
        TestConfig config;
        config.name = "Master Compact";
        config.type_id = BBCMicroTypeID_MasterCompact;
        config.os_rom = "MCompact/5.00/mos.rom";
        config.sideways_roms[13] = "MCompact/5.00/basic4.rom";
        config.sideways_roms[14] = "MCompact/5.00/adfs.rom";
        config.disc_interface = &DISC_INTERFACE_MASTER128;
        configs.push_back(config);
    }

    for (const TestConfig &config : configs) {
        printf("%s:\n", config.name);

        TestResaveMatches(config);
        TestFileRoundTrip(config);

        // A few different save points, so the state gets caught at different
        // places in the frame and in the middle of different instructions.
        TestDivergence(config, 2000000, 500000);
        TestDivergence(config, 2000001, 500000);
        TestDivergence(config, 2000037, 1000000);
        TestDivergence(config, 3333333, 777777);
        TestDivergence(config, 2000000, 500000, true);
    }

    printf("All tests passed.\n");
    return 0;
}
