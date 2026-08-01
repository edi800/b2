#ifndef HEADER_9E3C1A64B7F04D5E9A2F86C1D0B7E543 // -*- mode:c++ -*-
#define HEADER_9E3C1A64B7F04D5E9A2F86C1D0B7E543

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

// Serialisation for saved states written to disk.
//
// A StateSerialiser is either saving or loading, and the same visitor code is
// used for both. Each class that forms part of the emulated machine state has a
// Visit function that runs through its fields; running it against a saving
// serialiser writes them out, and running it against a loading serialiser reads
// them back. There's deliberately no separate save path and load path, because
// the two would drift apart.
//
// The data is stored as a sequence of chunks, each with a 4-character id, a
// version, and a size. The size means a chunk written by a newer version of b2,
// with extra fields on the end, can still be read by an older one; the version
// means a chunk written by an older version of b2 can be read by a newer one,
// by checking GetChunkVersion. Fields must therefore only ever be added to the
// end of a chunk. Anything more drastic needs a new chunk version, handled in
// the visitor.
//
// Once an error occurs, every subsequent operation is a no-op, so the visitors
// don't have to check after every field - it's enough to check IsOK when
// finished.

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

#include <vector>
#include <string>
#include <memory>
#include <array>
#include <stdint.h>
#include <stddef.h>
#include <time.h>

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

class StateSerialiser {
  public:
    // Bumped when the overall file layout changes in a way that isn't covered
    // by the per-chunk versioning.
    static constexpr uint32_t CURRENT_FILE_VERSION = 1;

    // Oldest file version this build can still read.
    static constexpr uint32_t MIN_READABLE_FILE_VERSION = 1;

    // Create a serialiser that appends to *data.
    explicit StateSerialiser(std::vector<uint8_t> *data);

    // Create a serialiser that reads from the given buffer. The buffer must
    // outlive the serialiser.
    StateSerialiser(const void *data, size_t data_size);

    StateSerialiser(const StateSerialiser &) = delete;
    StateSerialiser &operator=(const StateSerialiser &) = delete;
    StateSerialiser(StateSerialiser &&) = delete;
    StateSerialiser &operator=(StateSerialiser &&) = delete;

    bool IsSaving() const {
        return m_saving;
    }

    bool IsLoading() const {
        return !m_saving;
    }

    // False once something has gone wrong. GetError says what.
    bool IsOK() const {
        return m_ok;
    }

    const std::string &GetError() const {
        return m_error;
    }

    // Flags the serialiser as failed. The first error is the one kept, since
    // later ones are usually just fallout from it.
    void SetError(std::string error);

    // File version being read, or CURRENT_FILE_VERSION when saving.
    uint32_t GetFileVersion() const {
        return m_file_version;
    }

    // Reads/writes the file header. Fails on a bad magic number, or a file
    // version this build can't handle.
    void Header();

    // Version of the chunk currently being visited.
    uint16_t GetChunkVersion() const {
        return m_chunk_version;
    }

    // ID must be exactly 4 characters. When saving, the chunk is written with
    // version VERSION; when loading, the chunk is checked to have the expected
    // id and a version no greater than VERSION.
    //
    // Prefer StateSerialiserChunk over calling these directly.
    void BeginChunk(const char *id, uint16_t version);
    void EndChunk();

    void Bool(bool *value);
    void U8(uint8_t *value);
    void U16(uint16_t *value);
    void U32(uint32_t *value);
    void U64(uint64_t *value);
    void S8(int8_t *value);
    void S16(int16_t *value);
    void S32(int32_t *value);
    void S64(int64_t *value);
    void F32(float *value);
    void SizeT(size_t *value);
    void Bytes(void *data, size_t size);
    void String(std::string *value);
    void Time(struct tm *value);

    // Convenience for the many enums stored as a byte.
    template <class T>
    void Enum8(T *value) {
        uint8_t tmp = m_saving ? (uint8_t)*value : 0;
        this->U8(&tmp);
        if (!m_saving) {
            *value = (T)tmp;
        }
    }

    template <class T>
    void Enum32(T *value) {
        uint32_t tmp = m_saving ? (uint32_t)*value : 0;
        this->U32(&tmp);
        if (!m_saving) {
            *value = (T)tmp;
        }
    }

    // A byte buffer that may be null. The null-ness is part of the state - an
    // absent sideways ROM is not the same thing as an empty one.
    void ByteVectorPtr(std::shared_ptr<std::vector<uint8_t>> *ptr);
    void ConstByteVectorPtr(std::shared_ptr<const std::vector<uint8_t>> *ptr);

    // Fixed-size buffer that may be null.
    template <size_t N>
    void ByteArrayPtr(std::shared_ptr<std::array<uint8_t, N>> *ptr) {
        bool present = m_saving ? !!*ptr : false;
        this->Bool(&present);

        if (!present) {
            if (!m_saving) {
                ptr->reset();
            }
            return;
        }

        if (!m_saving) {
            *ptr = std::make_shared<std::array<uint8_t, N>>();
        }

        if (*ptr) {
            this->Bytes((*ptr)->data(), N);
        }
    }

    template <size_t N>
    void ConstByteArrayPtr(std::shared_ptr<const std::array<uint8_t, N>> *ptr) {
        auto tmp = std::const_pointer_cast<std::array<uint8_t, N>>(*ptr);
        this->ByteArrayPtr(&tmp);
        if (!m_saving) {
            *ptr = tmp;
        }
    }

    // Number of bytes consumed so far when loading, or produced so far when
    // saving.
    size_t GetOffset() const {
        return m_offset;
    }

  protected:
  private:
    bool m_saving = false;
    bool m_ok = true;
    std::string m_error;

    uint32_t m_file_version = CURRENT_FILE_VERSION;
    uint16_t m_chunk_version = 0;

    // Saving.
    std::vector<uint8_t> *m_dest = nullptr;

    // Loading.
    const uint8_t *m_src = nullptr;
    size_t m_src_size = 0;
    size_t m_offset = 0;

    struct ChunkState {
        // Saving: offset of the size field, to backfill. Loading: offset one
        // past the end of the chunk body.
        size_t offset = 0;
        uint16_t version = 0;
    };
    std::vector<ChunkState> m_chunk_stack;

    // Returns false (and sets the error) if there aren't SIZE bytes left.
    bool CheckAvailable(size_t size);

    void Raw(void *data, size_t size);
};

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

// RAII wrapper for BeginChunk/EndChunk.
class StateSerialiserChunk {
  public:
    StateSerialiserChunk(StateSerialiser *s, const char *id, uint16_t version)
        : m_s(s) {
        m_s->BeginChunk(id, version);
    }

    ~StateSerialiserChunk() {
        m_s->EndChunk();
    }

    StateSerialiserChunk(const StateSerialiserChunk &) = delete;
    StateSerialiserChunk &operator=(const StateSerialiserChunk &) = delete;
    StateSerialiserChunk(StateSerialiserChunk &&) = delete;
    StateSerialiserChunk &operator=(StateSerialiserChunk &&) = delete;

  protected:
  private:
    StateSerialiser *m_s = nullptr;
};

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

#endif
