#include <shared/system.h>
#include <shared/debug.h>
#include <beeb/BBCMicroState.h>
#include <beeb/StateSerialiser.h>
#include <beeb/M6502Serialiser.h>
#include <beeb/DiscImage.h>
#include <beeb/MemoryDiscImage.h>
#include <beeb/DiscInterface.h>
#include <beeb/type.h>
#include <beeb/scsi.h>
#include <beeb/MMFS.h>
#include <string.h>

// Declarations only - the enum name tables are defined in BBCMicroState.cpp,
// and defining them again here would give duplicate symbols at link time.
#include <shared/enum_decl.h>
#include "BBCMicro_private.inl" //we're all friends here
#include <shared/enum_end.h>

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

// Tags for the kinds of disc image that can appear in a drive. Save states are
// only available when every loaded disc image is an in-memory one, so those are
// the only ones that ever need writing out - but the tag is stored anyway, so
// that a state containing something else fails cleanly.
static const char DISC_IMAGE_TAG_NONE[] = "none";
static const char DISC_IMAGE_TAG_MEMORY[] = "mem ";

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

static void VisitDiscImage(std::shared_ptr<DiscImage> *disc_image_ptr, StateSerialiser *s) {
    char tag[5] = {};

    if (s->IsSaving()) {
        const std::shared_ptr<DiscImage> &disc_image = *disc_image_ptr;

        if (!disc_image) {
            memcpy(tag, DISC_IMAGE_TAG_NONE, 4);
        } else if (dynamic_cast<const MemoryDiscImage *>(disc_image.get())) {
            memcpy(tag, DISC_IMAGE_TAG_MEMORY, 4);
        } else {
            s->SetError("disc image '" + disc_image->GetName() +
                        "' isn't an in-memory image, so it can't be saved");
            return;
        }
    }

    s->Bytes(tag, 4);

    if (!s->IsOK()) {
        return;
    }

    if (memcmp(tag, DISC_IMAGE_TAG_NONE, 4) == 0) {
        if (s->IsLoading()) {
            disc_image_ptr->reset();
        }
        return;
    }

    if (memcmp(tag, DISC_IMAGE_TAG_MEMORY, 4) != 0) {
        s->SetError("saved state contains an unsupported kind of disc image");
        return;
    }

    if (s->IsSaving()) {
        auto memory_disc_image = std::static_pointer_cast<const MemoryDiscImage>(*disc_image_ptr);
        memory_disc_image->SaveToSerialiser(s);
    } else {
        *disc_image_ptr = MemoryDiscImage::CreateFromSerialiser(s);
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

static void VisitCRTCOutput(CRTC::Output *output, StateSerialiser *s) {
    // Bitfields, so they need unpacking into something with an address.
    uint8_t hsync = 0, vsync = 0, display = 0, cudisp = 0, raster = 0;
    uint16_t address = 0;

    if (s->IsSaving()) {
        hsync = (uint8_t)output->hsync;
        vsync = (uint8_t)output->vsync;
        display = (uint8_t)output->display;
        cudisp = (uint8_t)output->cudisp;
        address = (uint16_t)output->address;
        raster = (uint8_t)output->raster;
    }

    s->U8(&hsync);
    s->U8(&vsync);
    s->U8(&display);
    s->U8(&cudisp);
    s->U16(&address);
    s->U8(&raster);

    if (s->IsLoading()) {
        output->hsync = hsync;
        output->vsync = vsync;
        output->display = display;
        output->cudisp = cudisp;
        output->address = address;
        output->raster = raster;
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

// The construction-time fields: the ones that are const in BBCMicroState, plus
// the handful the constructor needs in order to build the right shape of
// machine. Read before the state exists, written first so they can be.
struct MachineSetup {
    BBCMicroTypeID type_id = BBCMicroTypeID_B;
    uint32_t type_flags = 0;
    ROMType rom_types[16] = {};
    std::string disc_interface_config_name;
    BBCMicroParasiteType parasite_type = BBCMicroParasiteType_None;
    uint32_t init_flags = 0;
    std::string mmfs_image_path;
};

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

static void VisitMachineSetup(MachineSetup *setup, StateSerialiser *s) {
    StateSerialiserChunk chunk(s, "mach", 1);

    s->Enum32(&setup->type_id);
    s->U32(&setup->type_flags);

    for (ROMType &rom_type : setup->rom_types) {
        s->Enum32(&rom_type);
    }

    s->String(&setup->disc_interface_config_name);
    s->Enum32(&setup->parasite_type);
    s->U32(&setup->init_flags);
    s->String(&setup->mmfs_image_path);
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void BBCMicroUniqueState::Save(StateSerialiser *s) const {
    ASSERT(s->IsSaving());

    MachineSetup setup;
    setup.type_id = this->type->type_id;
    setup.type_flags = this->type->flags;
    memcpy(setup.rom_types, this->type->rom_types, sizeof setup.rom_types);
    setup.disc_interface_config_name = this->disc_interface ? this->disc_interface->config_name : std::string();
    setup.parasite_type = this->parasite_type;
    setup.init_flags = this->init_flags;
    setup.mmfs_image_path = this->mmfs ? this->mmfs->GetImagePath() : std::string();

    VisitMachineSetup(&setup, s);

    // Visit is shared between saving and loading, so it can't be const. When
    // saving it only reads.
    const_cast<BBCMicroUniqueState *>(this)->Visit(s);
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

std::unique_ptr<BBCMicroUniqueState> BBCMicroUniqueState::Load(StateSerialiser *s) {
    ASSERT(s->IsLoading());

    MachineSetup setup;
    VisitMachineSetup(&setup, s);

    if (!s->IsOK()) {
        return nullptr;
    }

    std::shared_ptr<const BBCMicroType> type = CreateBBCMicroType(setup.type_id,
                                                                 setup.rom_types,
                                                                 setup.type_flags);
    if (!type) {
        s->SetError("saved state has an unknown machine type");
        return nullptr;
    }

    const DiscInterface *disc_interface = nullptr;
    if (!setup.disc_interface_config_name.empty()) {
        disc_interface = FindDiscInterfaceByConfigName(setup.disc_interface_config_name.c_str());
        if (!disc_interface) {
            s->SetError("saved state has an unknown disc interface: " +
                        setup.disc_interface_config_name);
            return nullptr;
        }
    }

    // The NVRAM contents and RTC time are part of the state proper, and get
    // restored by the visitor, so there's nothing useful to pass in here. Save
    // states are only available with hard disc emulation disabled, so the
    // image set is always empty.
    std::vector<uint8_t> no_nvram;
    HardDiskImageSet no_hard_disks;

    auto state = std::unique_ptr<BBCMicroUniqueState>(new BBCMicroUniqueState(std::move(type),
                                                                             disc_interface,
                                                                             setup.parasite_type,
                                                                             no_nvram,
                                                                             setup.init_flags,
                                                                             nullptr,
                                                                             no_hard_disks,
                                                                             setup.mmfs_image_path,
                                                                             CycleCount{0}));

    state->Visit(s);

    if (!s->IsOK()) {
        return nullptr;
    }

    return state;
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void BBCMicroUniqueState::Visit(StateSerialiser *s) {
    StateSerialiserChunk chunk(s, "beeb", 2);

    // Video.
    this->crtc.Visit(s);
    VisitCRTCOutput(&this->crtc_last_output, s);
    this->video_ula.Visit(s);
    this->saa5050.Visit(s);

    s->U8(&this->ic15_byte);
    s->U8(&this->last_fetched_video_byte);

    // The debug memory fault masks only exist in debug builds, but they're
    // always in the file, so states move between build configurations.
    uint8_t ram_and = 0xff, ram_or = 0x00;
#if BBCMICRO_DEBUGGER
    ram_and = this->ram_and;
    ram_or = this->ram_or;
#endif
    s->U8(&ram_and);
    s->U8(&ram_or);
#if BBCMICRO_DEBUGGER
    this->ram_and = ram_and;
    this->ram_or = ram_or;
#endif

    s->U16(&this->shadow_select_mask);

    // Sound.
    this->sn76489.Visit(s);

    // Timing.
    s->U64(&this->cycle_count.n);
    s->U64(&this->last_vsync_cycle_count.n);
    s->U64(&this->last_frame_cycle_count.n);

    // Latch.
    s->U8(&this->addressable_latch.value);
    s->U8(&this->old_addressable_latch.value);

    // Host CPU.
    VisitM6502(&this->cpu, s);
    s->U8(&this->stretch);
    s->Bool(&this->resetting);

    // VIAs.
    this->system_via.Visit(s);
    s->U8(&this->old_system_via_pb.value);
    s->U8(&this->system_via_irq_pending);

    this->user_via.Visit(s);
    s->U8(&this->user_via_irq_pending);

    // Paging.
    s->U8(&this->paging.romsel.value);
    s->U8(&this->paging.acccon.value);
    s->Bytes(this->paging.rom_regions, sizeof this->paging.rom_regions);

    for (BBCMicroUpdateROMType &update_rom_type : this->update_rom_types) {
        s->Enum8(&update_rom_type);
    }

    // Keyboard.
    s->Bytes(this->key_columns, sizeof this->key_columns);
    s->U8(&this->key_scan_column);
    s->S32(&this->num_keys_down);

    // Discs.
    this->fdc.Visit(s);

    s->S8(&this->disc_control.drive);
    s->U8(&this->disc_control.dden);
    s->U8(&this->disc_control.side);
    s->U8(&this->disc_control.reset);

    for (DiscDrive &drive : this->drives) {
        s->Bool(&drive.motor);
        s->U8(&drive.track);
        s->S32(&drive.step_sound_index);
        s->Enum32(&drive.seek_sound);
        s->SizeT(&drive.seek_sound_index);
        s->Enum32(&drive.spin_sound);
        s->SizeT(&drive.spin_sound_index);
        s->F32(&drive.noise);
        s->Bool(&drive.is_write_protected);
        VisitDiscImage(&drive.disc_image, s);
    }

    // The extra hardware object is created by the constructor, from the disc
    // interface, so by here it either exists or it doesn't. Only its contents
    // need restoring.
    if (this->disc_interface_extra_hardware) {
        this->disc_interface_extra_hardware->Visit(s);
    }

    // RTC/EEPROM/ADC.
    this->rtc.Visit(s);
    VisitPCD8572(&this->eeprom, s);
    this->adc.Visit(s);

    // Joysticks and mouse.
    s->U8(&this->digital_joystick_state.value);
    s->U8(&this->mouse_data.value);
    s->U8(&this->mouse_signal_x);
    s->U8(&this->mouse_signal_y);
    s->S32(&this->mouse_dx);
    s->S32(&this->mouse_dy);
    s->U8(&this->not_joystick_buttons);

    for (uint16_t &value : this->analogue_channel_values) {
        s->U16(&value);
    }

    // Printer.
    s->Bool(&this->printer_enabled);
    s->U16(&this->printer_busy_counter);

    // 1MHz bus RAM.
    this->ext_mem.Visit(s);

    // Memory.
    s->ByteVectorPtr(&this->ram_buffer);
    s->ConstByteArrayPtr(&this->os_buffer);

    for (SidewaysROM &sideways_rom : this->sideways_roms) {
        s->ConstByteVectorPtr(&sideways_rom.data);
        s->Enum32(&sideways_rom.type);
    }

    for (std::shared_ptr<std::array<uint8_t, 16384>> &buffer : this->sideways_ram_buffers) {
        s->ByteArrayPtr(&buffer);
    }

    s->U32(&this->hack_flags);

    // Paste.
    s->Enum32(&this->paste_state);
    s->SizeT(&this->paste_index);
    if (s->GetChunkVersion() < 2) {
        // Version 1 stored an unused deadline and used value 1 for Wait,
        // after the fake keypress had already been pressed.
        uint64_t paste_wait_end = 0;
        s->U64(&paste_wait_end);
        this->paste_delay_cycles = 0;
        if ((uint32_t)this->paste_state == 1) {
            this->paste_state = BBCMicroPasteState_WaitForFirstOSRDCH;
        }
    } else {
        s->U32(&this->paste_delay_cycles);
    }

    {
        bool has_paste_text = !!this->paste_text;
        s->Bool(&has_paste_text);

        if (has_paste_text) {
            std::string paste_text = this->paste_text ? *this->paste_text : std::string();
            s->String(&paste_text);
            if (s->IsLoading()) {
                this->paste_text = std::make_shared<const std::string>(std::move(paste_text));
            }
        } else if (s->IsLoading()) {
            this->paste_text.reset();
        }
    }

    // Parasite.
    s->Bool(&this->parasite_accessible);
    s->U8(&this->parasite_itu);
    s->Bool(&this->parasite_boot_mode);

    if (this->parasite_type != BBCMicroParasiteType_None) {
        VisitM6502(&this->parasite_cpu, s);
        VisitTube(&this->parasite_tube, s);
        s->ConstByteArrayPtr(&this->parasite_rom_buffer);
        s->ByteVectorPtr(&this->parasite_ram_buffer);
    }

    // SCSI. Save states are only available with hard disc emulation disabled,
    // so there's never anything here worth storing - but the flag is written
    // so that a state from a build with a different configuration is spotted
    // rather than silently misread.
    {
        bool has_scsi = false;
#if ENABLE_SCSI
        has_scsi = !!this->scsi;
#endif
        s->Bool(&has_scsi);
    }

    // MMFS. The card image is a file on disc, referred to by path; only the
    // interface state is part of the saved state.
    {
        bool has_mmfs = !!this->mmfs;
        s->Bool(&has_mmfs);

        if (s->IsLoading() && has_mmfs != !!this->mmfs) {
            s->SetError("saved state and machine disagree about MMFS");
            return;
        }

        if (this->mmfs) {
            this->mmfs->Visit(s);
        }
    }

    // Serial.
    this->serproc.Visit(s);
    this->acia.Visit(s);
    s->U8(&this->serproc_update_counter);
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////
