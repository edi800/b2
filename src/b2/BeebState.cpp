#include <shared/system.h>
#include "BeebState.h"
#include "misc.h"
#include "Messages.h"
#include <beeb/StateSerialiser.h>
#include <shared/file_io.h>
#include <shared/log.h>
#include <type_traits>
#include <vector>

////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////

static_assert(!std::is_convertible<BBCMicroState, BeebState>::value);
static_assert(!std::is_convertible<BBCMicroReadOnlyState, BeebState>::value);
static_assert(std::is_convertible<BBCMicroUniqueState, BeebState>::value);

////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////

const char BEEB_STATE_FILE_EXTENSION[] = ".b2state";
const char BEEB_STATE_FILE_FILTER_NAME[] = "b2 saved state";

////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////

BeebState::BeebState(const BBCMicroUniqueState &src)
    : BBCMicroUniqueState(src)
    , creation_time(GetUTCTimeNow()) {
}

////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////

BeebState::BeebState(const BBCMicroUniqueState &src, const struct tm &creation_time_)
    : BBCMicroUniqueState(src)
    , creation_time(creation_time_) {
}

////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////

bool BeebState::SaveToFile(const std::string &path, Messages *messages) const {
    std::vector<uint8_t> data;

    StateSerialiser s(&data);

    s.Header();

    {
        StateSerialiserChunk chunk(&s, "meta", 1);

        // Neither is modified when saving.
        auto self = const_cast<BeebState *>(this);
        s.String(&self->name);
        s.Time(const_cast<struct tm *>(&this->creation_time));
    }

    this->Save(&s);

    if (!s.IsOK()) {
        messages->e.f("failed to save state: %s\n", s.GetError().c_str());
        return false;
    }

    if (!SaveFile(data, path, messages)) {
        return false;
    }

    return true;
}

////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////

std::shared_ptr<BeebState> BeebState::LoadFromFile(const std::string &path, Messages *messages) {
    std::vector<uint8_t> data;
    if (!LoadFile(&data, path, messages)) {
        return nullptr;
    }

    StateSerialiser s(data.data(), data.size());

    s.Header();

    std::string name;
    struct tm creation_time = {};

    {
        StateSerialiserChunk chunk(&s, "meta", 1);

        s.String(&name);
        s.Time(&creation_time);
    }

    std::unique_ptr<BBCMicroUniqueState> state;
    if (s.IsOK()) {
        state = BBCMicroUniqueState::Load(&s);
    }

    if (!state) {
        messages->e.f("failed to load state: %s: %s\n",
                      path.c_str(),
                      s.IsOK() ? "unknown error" : s.GetError().c_str());
        return nullptr;
    }

    auto beeb_state = std::make_shared<BeebState>(*state, creation_time);
    beeb_state->name = std::move(name);

    return beeb_state;
}

////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////
