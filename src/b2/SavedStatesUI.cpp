#include <shared/system.h>
#include "SavedStatesUI.h"
#include "dear_imgui.h"
#include "SettingsUI.h"
#include "BeebWindows.h"
#include "ThumbnailsUI.h"
#include "BeebState.h"
#include <beeb/DiscImage.h>
#include "BeebWindow.h"
#include "BeebThread.h"
#include "native_ui.h"
#include "Messages.h"
#include <shared/path.h>

////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////

static const Guid SAVED_STATE_SAVE_SELECTOR_GUID = {0x2F, 0x7A, 0x91, 0xC4, 0x6B, 0x0D, 0x4E, 0x11, 0xA3, 0x58, 0x9C, 0x2D, 0x74, 0xE8, 0x5B, 0x36};
static const Guid SAVED_STATE_LOAD_SELECTOR_GUID = {0x8D, 0x14, 0x3E, 0xB7, 0xC5, 0x92, 0x4A, 0x60, 0xB8, 0x71, 0x0E, 0x6F, 0x23, 0xD9, 0x47, 0xAC};

////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////

class SavedStatesUI : public SettingsUI {
  public:
    explicit SavedStatesUI(BeebWindow *beeb_window,
                           SDL_Renderer *renderer)
        : m_beeb_window(beeb_window)
        , m_thumbnails(renderer) {
        this->SetDefaultSize(ImVec2(350, 400));
    }

    void DoImGui() override {
        const std::shared_ptr<BeebThread> &beeb_thread = m_beeb_window->GetBeebThread();

        BeebThreadTimelineState timeline_state;
        beeb_thread->GetTimelineState(&timeline_state);

        // not too concerned about overflow here.
        int num_states = (int)BeebWindows::GetNumSavedStates();

        bool can_load = timeline_state.mode == BeebThreadTimelineMode_None;

        // Buttons
        // Name
        // Drive 0:
        // Drive 1:
        // <<Image>>

        float row_height = (2 + NUM_DRIVES) * ImGui::GetTextLineHeight() + m_thumbnails.GetThumbnailSize().y + 25;

        ImGui::Text("%d saved states", num_states);

        ImGui::SameLine();

        if (ImGui::Button("Load from file...")) {
            this->LoadStateFromFile();
        }

        ImGui::BeginChild("saved_states_container", ImVec2(0, 0), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
        {
            ImGui::BeginChild("saved_states", ImVec2(0, num_states * row_height), false, 0);
            {
                if (num_states > 0) {
                    ImGuiListClipper clipper;
                    clipper.Begin(num_states, row_height);
                    while (clipper.Step()) {
                        ASSERT(clipper.DisplayStart >= 0);
                        ASSERT(clipper.DisplayEnd >= clipper.DisplayStart);

                        std::vector<std::shared_ptr<const BeebState>> saved_states = BeebWindows::GetSavedStates((size_t)clipper.DisplayStart, (size_t)clipper.DisplayEnd);
                        for (size_t i = 0; i < saved_states.size(); ++i) {
                            const std::shared_ptr<const BeebState> &s = saved_states[i];
                            ImGuiIDPusher id_pusher(s.get());

                            int row = clipper.DisplayStart + (int)i;
                            ImGui::SetCursorPos(ImVec2(0.f, row * row_height));

                            // Buttons
                            if (ImGuiConfirmButton("Delete")) {
                                BeebWindows::DeleteSavedState(s);
                            }

                            ImGui::SameLine();

                            if (can_load) {
                                if (ImGuiConfirmButton("Load")) {
                                    beeb_thread->Send(std::make_shared<BeebThread::LoadStateMessage>(s, true));
                                }
                            } else {
                                ImGuiStyleColourPusher colour_pusher;
                                colour_pusher.PushDisabledButtonColours();
                                ImGui::Button("Load");
                            }

                            ImGui::SameLine();

                            if (ImGui::Button("Save to file...")) {
                                this->SaveStateToFile(s);
                            }

                            // Name
                            if (s->name.empty()) {
                                ImGui::TextUnformatted("(no name)");
                            } else {
                                ImGui::Text("Name: %s",
                                            s->name.c_str());
                            }

                            // Drives
                            for (int drive = 0; drive < NUM_DRIVES; ++drive) {
                                const std::shared_ptr<const DiscImage> &di = s->GetDiscImage(drive);
                                if (!di) {
                                    ImGui::Text("Drive %d: *empty*",
                                                drive);
                                } else {
                                    ImGui::Text("Drive %d: %s (%s)",
                                                drive,
                                                di->GetName().c_str(),
                                                di->GetLoadMethod().c_str());
                                }
                            }

                            // Thumbnail
                            m_thumbnails.Thumbnail(s);
                        }
                    }
                }
            }
            ImGui::EndChild();
        }
        ImGui::EndChild();
    }

    bool OnClose() override {
        return false;
    }

  protected:
  private:
    BeebWindow *m_beeb_window = nullptr;
    ThumbnailsUI m_thumbnails;

    void SaveStateToFile(const std::shared_ptr<const BeebState> &state) {
        SaveFileDialog fd(SAVED_STATE_SAVE_SELECTOR_GUID, m_beeb_window->GetAppHandler());
        fd.AddFilter(BEEB_STATE_FILE_FILTER_NAME, {BEEB_STATE_FILE_EXTENSION});
        fd.AddAllFilesFilter();

        if (!state->name.empty()) {
            fd.SetSuggestedName(state->name + BEEB_STATE_FILE_EXTENSION);
        }

        std::string path;
        if (!fd.Open(m_beeb_window->GetSDLWindow(), &path)) {
            return;
        }

        if (PathGetExtension(path).empty()) {
            path += BEEB_STATE_FILE_EXTENSION;
        }

        Messages msg(m_beeb_window->GetMessageList());
        if (state->SaveToFile(path, &msg)) {
            msg.i.f("saved state: %s\n", path.c_str());
        }
    }

    void LoadStateFromFile() {
        OpenFileDialog fd(SAVED_STATE_LOAD_SELECTOR_GUID, m_beeb_window->GetAppHandler());
        fd.AddFilter(BEEB_STATE_FILE_FILTER_NAME, {BEEB_STATE_FILE_EXTENSION});
        fd.AddAllFilesFilter();

        std::string path;
        if (!fd.Open(m_beeb_window->GetSDLWindow(), &path)) {
            return;
        }

        Messages msg(m_beeb_window->GetMessageList());
        std::shared_ptr<BeebState> state = BeebState::LoadFromFile(path, &msg);
        if (!state) {
            return;
        }

        // The state joins the in-memory list, rather than being loaded into the
        // emulator straight away - same as one saved with File > Save state.
        // Use Load to actually switch to it.
        BeebWindows::AddSavedState(state);

        msg.i.f("loaded state: %s\n", path.c_str());
    }
};

////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////

std::unique_ptr<SettingsUI> CreateSavedStatesUI(BeebWindow *beeb_window, SDL_Renderer *renderer) {
    return std::make_unique<SavedStatesUI>(beeb_window, renderer);
}
