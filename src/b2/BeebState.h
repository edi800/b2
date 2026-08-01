#ifndef HEADER_C78B7626FF9A46FB958FE3B842FD9554 // -*- mode:c++ -*-
#define HEADER_C78B7626FF9A46FB958FE3B842FD9554

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

#include <time.h>
#include <string>
#include <memory>
#include <beeb/BBCMicroState.h>

class Messages;

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

class BeebState : public BBCMicroUniqueState {
  public:
    // Creation time.
    const struct tm creation_time;

    // State name.
    std::string name;

    BeebState(const BBCMicroUniqueState &src);

    // Used when loading a state back off disc, so that the state keeps the
    // time it was originally created rather than the time it was reloaded.
    BeebState(const BBCMicroUniqueState &src, const struct tm &creation_time);

    // Write this state to PATH. Returns false on failure, having reported the
    // problem via MESSAGES.
    bool SaveToFile(const std::string &path, Messages *messages) const;

    // Read a state previously written by SaveToFile. Returns null on failure,
    // having reported the problem via MESSAGES.
    static std::shared_ptr<BeebState> LoadFromFile(const std::string &path, Messages *messages);

  protected:
  private:
};

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

// File extension and dialog filter for saved state files, so that the various
// bits of UI agree with each other.
extern const char BEEB_STATE_FILE_EXTENSION[];
extern const char BEEB_STATE_FILE_FILTER_NAME[];

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

#endif
