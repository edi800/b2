#include <shared/system.h>
#include <shared/debug.h>
#include <shared/load_store.h>
#include <beeb/StateSerialiser.h>
#include <string.h>

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

// "b2st", then a byte that's deliberately not valid UTF-8 and a CRLF/LF pair,
// so the usual accidental-text-mode mangling shows up as a bad magic number
// rather than as a subtly corrupt state.
static const uint8_t MAGIC[8] = {'b', '2', 's', 't', 0x1a, 0xff, 0x0d, 0x0a};

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

StateSerialiser::StateSerialiser(std::vector<uint8_t> *data)
    : m_saving(true)
    , m_dest(data) {
    ASSERT(data);

    // Offsets are absolute within *data, so that chunk sizes can be backfilled
    // even if the caller passed in a vector that already had something in it.
    m_offset = data->size();
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

StateSerialiser::StateSerialiser(const void *data, size_t data_size)
    : m_saving(false)
    , m_src((const uint8_t *)data)
    , m_src_size(data_size) {
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::SetError(std::string error) {
    if (m_ok) {
        m_ok = false;
        m_error = std::move(error);
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

bool StateSerialiser::CheckAvailable(size_t size) {
    if (!m_ok) {
        return false;
    }

    if (m_saving) {
        return true;
    }

    if (size > m_src_size - m_offset) {
        this->SetError("file is truncated");
        return false;
    }

    // Reading past the end of the enclosing chunk means the chunk is shorter
    // than the visitor expects - which is what happens when a file written by
    // an older b2 is missing fields the chunk version claimed it had.
    if (!m_chunk_stack.empty()) {
        if (m_offset + size > m_chunk_stack.back().offset) {
            this->SetError("chunk is truncated");
            return false;
        }
    }

    return true;
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::Raw(void *data, size_t size) {
    if (!this->CheckAvailable(size)) {
        return;
    }

    if (m_saving) {
        const uint8_t *src = (const uint8_t *)data;
        m_dest->insert(m_dest->end(), src, src + size);
        m_offset += size;
    } else {
        memcpy(data, m_src + m_offset, size);
        m_offset += size;
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::Header() {
    if (m_saving) {
        this->Bytes((void *)MAGIC, sizeof MAGIC);

        uint32_t version = CURRENT_FILE_VERSION;
        this->U32(&version);
    } else {
        uint8_t magic[sizeof MAGIC];
        this->Bytes(magic, sizeof magic);
        if (!m_ok) {
            return;
        }

        if (memcmp(magic, MAGIC, sizeof MAGIC) != 0) {
            this->SetError("not a b2 saved state file");
            return;
        }

        this->U32(&m_file_version);
        if (!m_ok) {
            return;
        }

        if (m_file_version < MIN_READABLE_FILE_VERSION) {
            this->SetError("saved state is too old for this version of b2");
        } else if (m_file_version > CURRENT_FILE_VERSION) {
            this->SetError("saved state was written by a newer version of b2");
        }
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::BeginChunk(const char *id, uint16_t version) {
    ASSERT(strlen(id) == 4);

    if (!m_ok) {
        // Still push something, so the EndChunk calls stay balanced.
        m_chunk_stack.push_back(ChunkState{});
        return;
    }

    ChunkState chunk;

    if (m_saving) {
        this->Bytes((void *)id, 4);
        this->U16(&version);

        chunk.offset = m_offset;
        chunk.version = version;

        uint32_t size = 0;
        this->U32(&size);
    } else {
        char file_id[5] = {};
        this->Bytes(file_id, 4);

        uint16_t file_version = 0;
        this->U16(&file_version);

        uint32_t size = 0;
        this->U32(&size);

        if (!m_ok) {
            m_chunk_stack.push_back(ChunkState{});
            return;
        }

        if (memcmp(file_id, id, 4) != 0) {
            this->SetError(std::string("expected '") + id + "' chunk, found '" + file_id + "'");
            m_chunk_stack.push_back(ChunkState{});
            return;
        }

        if (file_version > version) {
            this->SetError(std::string("'") + id + "' chunk was written by a newer version of b2");
            m_chunk_stack.push_back(ChunkState{});
            return;
        }

        if (size > m_src_size - m_offset) {
            this->SetError(std::string("'") + id + "' chunk is truncated");
            m_chunk_stack.push_back(ChunkState{});
            return;
        }

        chunk.offset = m_offset + size;
        chunk.version = file_version;
    }

    m_chunk_version = chunk.version;
    m_chunk_stack.push_back(chunk);
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::EndChunk() {
    ASSERT(!m_chunk_stack.empty());
    if (m_chunk_stack.empty()) {
        return;
    }

    ChunkState chunk = m_chunk_stack.back();
    m_chunk_stack.pop_back();

    m_chunk_version = m_chunk_stack.empty() ? 0 : m_chunk_stack.back().version;

    if (!m_ok) {
        return;
    }

    if (m_saving) {
        // Backfill the size now the body has been written.
        ASSERT(m_offset >= chunk.offset + 4);
        size_t size = m_offset - (chunk.offset + 4);
        if (size > UINT32_MAX) {
            this->SetError("chunk is too big");
            return;
        }

        ASSERT(m_dest->size() >= chunk.offset + 4);
        Store32LE((unsigned char *)m_dest->data() + chunk.offset, (uint32_t)size);
    } else {
        // Skip anything a newer b2 appended to this chunk.
        ASSERT(m_offset <= chunk.offset);
        m_offset = chunk.offset;
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::Bool(bool *value) {
    uint8_t tmp = m_saving ? (*value ? 1 : 0) : 0;
    this->U8(&tmp);
    if (!m_saving) {
        *value = tmp != 0;
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::U8(uint8_t *value) {
    this->Raw(value, 1);
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::U16(uint16_t *value) {
    if (!this->CheckAvailable(2)) {
        return;
    }

    unsigned char tmp[2];
    if (m_saving) {
        Store16LE(tmp, *value);
        this->Raw(tmp, 2);
    } else {
        this->Raw(tmp, 2);
        *value = Load16LE(tmp);
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::U32(uint32_t *value) {
    if (!this->CheckAvailable(4)) {
        return;
    }

    unsigned char tmp[4];
    if (m_saving) {
        Store32LE(tmp, *value);
        this->Raw(tmp, 4);
    } else {
        this->Raw(tmp, 4);
        *value = Load32LE(tmp);
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::U64(uint64_t *value) {
    if (!this->CheckAvailable(8)) {
        return;
    }

    unsigned char tmp[8];
    if (m_saving) {
        Store64LE(tmp, *value);
        this->Raw(tmp, 8);
    } else {
        this->Raw(tmp, 8);
        *value = Load64LE(tmp);
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::S8(int8_t *value) {
    uint8_t tmp = m_saving ? (uint8_t)*value : 0;
    this->U8(&tmp);
    if (!m_saving) {
        *value = (int8_t)tmp;
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::S16(int16_t *value) {
    uint16_t tmp = m_saving ? (uint16_t)*value : 0;
    this->U16(&tmp);
    if (!m_saving) {
        *value = (int16_t)tmp;
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::S32(int32_t *value) {
    uint32_t tmp = m_saving ? (uint32_t)*value : 0;
    this->U32(&tmp);
    if (!m_saving) {
        *value = (int32_t)tmp;
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::S64(int64_t *value) {
    uint64_t tmp = m_saving ? (uint64_t)*value : 0;
    this->U64(&tmp);
    if (!m_saving) {
        *value = (int64_t)tmp;
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::F32(float *value) {
    static_assert(sizeof(float) == 4, "float must be 32 bits");

    uint32_t tmp = 0;
    if (m_saving) {
        memcpy(&tmp, value, 4);
    }

    this->U32(&tmp);

    if (!m_saving) {
        memcpy(value, &tmp, 4);
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::SizeT(size_t *value) {
    // Always 64 bits in the file, so states move between 32- and 64-bit builds.
    uint64_t tmp = m_saving ? (uint64_t)*value : 0;
    this->U64(&tmp);

    if (!m_saving) {
#if SIZE_MAX < UINT64_MAX
        if (tmp > SIZE_MAX) {
            this->SetError("value is too large for this build");
            return;
        }
#endif

        *value = (size_t)tmp;
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::Bytes(void *data, size_t size) {
    this->Raw(data, size);
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::String(std::string *value) {
    uint64_t size = m_saving ? (uint64_t)value->size() : 0;
    this->U64(&size);

    if (!this->CheckAvailable((size_t)size)) {
        return;
    }

    if (m_saving) {
        this->Raw((void *)value->data(), (size_t)size);
    } else {
        value->resize((size_t)size);
        if (size > 0) {
            this->Raw(&(*value)[0], (size_t)size);
        }
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::Time(struct tm *value) {
    // Field by field, rather than as a time_t, because a tm can hold values a
    // time_t can't represent, and because time_t's size is platform-dependent.
    int32_t fields[9];

    if (m_saving) {
        fields[0] = value->tm_sec;
        fields[1] = value->tm_min;
        fields[2] = value->tm_hour;
        fields[3] = value->tm_mday;
        fields[4] = value->tm_mon;
        fields[5] = value->tm_year;
        fields[6] = value->tm_wday;
        fields[7] = value->tm_yday;
        fields[8] = value->tm_isdst;
    }

    for (int32_t &field : fields) {
        this->S32(&field);
    }

    if (!m_saving) {
        memset(value, 0, sizeof *value);
        value->tm_sec = fields[0];
        value->tm_min = fields[1];
        value->tm_hour = fields[2];
        value->tm_mday = fields[3];
        value->tm_mon = fields[4];
        value->tm_year = fields[5];
        value->tm_wday = fields[6];
        value->tm_yday = fields[7];
        value->tm_isdst = fields[8];
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::ByteVectorPtr(std::shared_ptr<std::vector<uint8_t>> *ptr) {
    bool present = m_saving ? !!*ptr : false;
    this->Bool(&present);

    if (!present) {
        if (!m_saving) {
            ptr->reset();
        }
        return;
    }

    uint64_t size = m_saving ? (uint64_t)(*ptr)->size() : 0;
    this->U64(&size);

    if (!this->CheckAvailable((size_t)size)) {
        return;
    }

    if (!m_saving) {
        *ptr = std::make_shared<std::vector<uint8_t>>((size_t)size);
    }

    if (size > 0) {
        this->Raw((*ptr)->data(), (size_t)size);
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void StateSerialiser::ConstByteVectorPtr(std::shared_ptr<const std::vector<uint8_t>> *ptr) {
    auto tmp = std::const_pointer_cast<std::vector<uint8_t>>(*ptr);
    this->ByteVectorPtr(&tmp);
    if (!m_saving) {
        *ptr = tmp;
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////
