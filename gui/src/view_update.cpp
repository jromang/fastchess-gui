// A new version of fastchess-gui: the notice on the home page (offered,
// downloading, ready, installed, and what goes wrong), the version in Settings. The work is
// self_update.hpp's: the version is prepared in the background here, and exchanged by main() once the window is closed.

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <future>

#include <SDL3/SDL.h>
#include <imgui.h>

#include "app.hpp"
#include "console.hpp"
#include "i18n.hpp"
#include "machines.hpp"
#include "ui.hpp"
#include "update_ui.hpp"

namespace fcg {

namespace {

using update::Mode;
using update::Prepared;
using Refusal = update::Place::Refusal;

float px(float at16) { return at16 * ImGui::GetFontSize() / 16.0f; }

// On the line of the item before, or on the next one when `width` more does not fit there.
void beside(float width) {
    const auto& style = ImGui::GetStyle();
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    if (ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <= right) ImGui::SameLine();
}

bool link(const char* label) {
    beside(ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2);
    return ImGui::SmallButton(label);
}

bool mainButton(const std::string& label) {
    beside(ImGui::CalcTextSize(label.c_str(), nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2);
    return ImGui::Button(label.c_str());
}

double seconds() { return ImGui::GetTime(); }

// The text of a notice, wrapped before its buttons.
void say(const std::string& text, ImU32 tone = 0) {
    if (tone) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(tone));
    ImGui::AlignTextToFramePadding();
    ImGui::TextWrapped("%s", text.c_str());
    if (tone) ImGui::PopStyleColor();
}

}  // namespace

ProgramUpdate::~ProgramUpdate() {
    cancel = true;
    if (job.valid()) job.wait();
    if (forget) update::discard(place);
}

void App::startUpdates() {
    updates_                = storage_.updateSettings();
    program_update_         = std::make_unique<ProgramUpdate>();
    program_update_->place  = update::placeOf(options_.program);
    program_update_->state  = update::stateOf(program_update_->place);
    program_update_->in_use = options_.in_use;
    if (const auto& s = program_update_->state; !s.error.empty())
        Console::instance().add(trf("The new version could not be installed: {}", s.error), true);
    if (updates_.mode != Mode::Never && !options_.scripted && update::checkDue(updates_.checked, std::time(nullptr)))
        startUpdateCheck(false);
}

void App::startUpdateCheck(bool asked) {
    if (update_checker_.running()) return;
    update_asked_ = asked;
    update_status_.clear();
    update_checker_.start();
}

void App::pollUpdateCheck() {
    if (const auto answer = update_checker_.poll(); answer && (update_asked_ || updates_.mode != Mode::Never)) {
        // Silent unless asked for: the log tells what happened.
        updates_.checked = std::time(nullptr);
        if (answer->release) {
            updates_.latest = answer->release;
            if (update_asked_) updates_.dismissed.clear();  // looked for: told again
            Console::instance().add(
                trf("Latest version on GitHub: {} (this is {})", answer->release->version, FCG_VERSION));
            const auto* newer = update::notice(updates_, FCG_VERSION);
            if (update_asked_)
                update_status_ =
                    newer ? trf("fastchess-gui {} is out.", newer->version) : TR("This is the latest version.");
        } else {
            Console::instance().add(trf("Could not check for a new version: {}", answer->error));
            if (update_asked_) update_status_ = trf("Could not check: {}", answer->error);
        }

        storage_.setUpdateSettings(updates_);
    }

    auto& u = *program_update_;
    if (u.job.valid() && u.job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const auto result = u.job.get();
        u.state           = update::stateOf(u.place);
        if (std::exchange(u.forget, false)) {
            update::discard(u.place);
            u.state = update::stateOf(u.place);
        } else if (result.fault != Prepared::Fault::Cancelled) {
            if (result.ok()) {
                Console::instance().add(trf("fastchess-gui {} is downloaded and checked.", u.state.ready));
            } else {
                u.failed = result;
                Console::instance().add(trf("fastchess-gui {} could not be downloaded: {}", u.version, result.detail),
                                        true);
            }
        }
    }
    if (!u.job.valid() && !u.failed && updateStage() == UpdateStage::Offered && u.place.ok() && !options_.scripted &&
        updates_.mode == Mode::Install && !u.by_hand)
        prepareUpdate();
}

UpdateStage App::updateStage() const {
    const auto& u       = *program_update_;
    const auto* release = update::notice(updates_, FCG_VERSION);
    if (u.job.valid()) return u.forget ? UpdateStage::None : UpdateStage::Downloading;
    if (!u.state.ready.empty() && update::compareVersions(u.state.ready, FCG_VERSION) > 0 &&
        (!release || update::compareVersions(release->version, u.state.ready) <= 0))
        return UpdateStage::Ready;
    if (release && u.failed) return UpdateStage::Failed;
    if (!u.state.error.empty()) return UpdateStage::NotInstalled;
    if (release) return UpdateStage::Offered;
    if (!u.state.installed.empty() && u.state.installed == FCG_VERSION &&
        update::compareVersions(u.state.previous, FCG_VERSION) < 0)  // not after "Go back"
        return UpdateStage::Installed;
    return UpdateStage::None;
}

void App::prepareUpdate() {
    auto& u             = *program_update_;
    const auto* release = update::notice(updates_, FCG_VERSION);
    if (!release || u.job.valid() || !u.place.ok()) return;
    u.failed.reset();
    if (!u.state.error.empty()) {
        update::acknowledge(u.place);
        u.state.error.clear();
    }
    u.cancel         = false;
    u.forget         = false;
    u.version        = release->version;
    u.progress.bytes = 0;
    u.progress.size  = 0;
    u.job            = std::async(std::launch::async, [&u, place = u.place, release = *release] {
        try {
            return update::prepare(place, release, &u.progress, &u.cancel);
        } catch (const std::exception& e) {
            return Prepared{Prepared::Fault::Disk, {}, e.what()};
        }
    });
}

void App::cancelUpdate() {
    auto& u = *program_update_;
    u.failed.reset();
    if (u.job.valid()) {
        u.cancel = true;
        u.forget = true;
    } else {
        update::discard(u.place);
        u.state = update::stateOf(u.place);
    }
    u.by_hand = true;  // not begun again by itself: "Update" is still there
}

// Why the version that is ready waits, said in the notice; empty when a restart installs it.
std::string App::updateWaits() {
    std::vector<std::string> playing;
    for (const auto& r : runs_)
        if (r.run->running()) playing.push_back(r.run->info().name);
    const auto& ready = program_update_->state.ready;
    if (playing.size() == 1)
        return trf(
            "fastchess-gui {} is ready. It will be installed after the tournament “{}”, when the program closes.",
            ready, playing.front());
    if (!playing.empty())
        return trf(
            "fastchess-gui {} is ready. It will be installed after the tournaments running, when the program closes.",
            ready);
    auto& u = *program_update_;
    if (u.in_use && seconds() >= u.alone_next) {
        u.alone      = u.in_use->alone();
        u.alone_next = seconds() + 2.0;
    }
    if (!u.alone)
        return trf(
            "fastchess-gui {} is ready. It will be installed once the other windows of fastchess-gui are closed, and "
            "the tournaments they left playing are over.",
            ready);
    return {};
}

void App::restartForUpdate() {
    program_update_->at_quit.install = true;
    program_update_->at_quit.restart = true;
    requestQuit();
}

void App::goBackVersion() {
    updates_.dismissed = FCG_VERSION;  // this one is no longer told, the next one will be
    storage_.setUpdateSettings(updates_);
    program_update_->at_quit.back    = true;
    program_update_->at_quit.restart = true;
    requestQuit();
}

UpdateAtQuit App::updateAtQuit() {
    auto out  = program_update_->at_quit;
    out.place = program_update_->place;
    // The version that is ready, even when a newer one is out since: that one comes after it.
    const auto& ready = program_update_->state.ready;
    out.install = !out.back && !ready.empty() && update::compareVersions(ready, FCG_VERSION) > 0 && !options_.scripted;
    if (!quit_ || program_update_->forget) out = {};
    return out;
}

void App::setUpdateMode(Mode mode) {
    if (mode == Mode::Tell && updates_.mode == Mode::Install) cancelUpdate();
    if (mode == Mode::Install) program_update_->by_hand = false;
    updates_.mode   = mode;
    updates_.chosen = true;
    if (mode == Mode::Never) {
        cancelUpdate();
        updates_.latest.reset();
        update_status_.clear();
        update_asked_ = false;
    }
    storage_.setUpdateSettings(updates_);
    if (mode != Mode::Never && !options_.scripted) {
        if (update::checkDue(updates_.checked, std::time(nullptr)) || !updates_.latest) startUpdateCheck(false);
    }
}

void App::drawUpdateNotes() {
    if (!program_update_->notes_open || !updates_.latest || updates_.latest->notes.empty()) return;
    ImGui::BeginChild("##update_notes", ImVec2(0, px(220)), ImGuiChildFlags_Borders);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(updates_.latest->notes.c_str());
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
}

// The notice, on the home pages and at the top of Settings.
void App::drawUpdateNotice() {
    const auto stage = updateStage();
    if (stage == UpdateStage::None) return;
    auto& u             = *program_update_;
    const auto* release = update::notice(updates_, FCG_VERSION);
    const auto page     = [&] {
        const auto url = updates_.latest ? updates_.latest->url : std::string(update::RELEASES_PAGE);
        if (link(TR("Download page"))) SDL_OpenURL(url.c_str());
        ImGui::SetItemTooltip("%s", url.c_str());
    };
    const auto notes = [&] {
        if (updates_.latest && !updates_.latest->notes.empty() && link(TR("What's new"))) u.notes_open = !u.notes_open;
    };
    const auto hide = [&] {
        if (link(TR("Hide##update"))) {
            if (release) {
                updates_.dismissed = release->version;
                storage_.setUpdateSettings(updates_);
            }
            u.failed.reset();
            u.notes_open = false;
            update::acknowledge(u.place);
            u.state = update::stateOf(u.place);
        }
        if (stage != UpdateStage::Installed) ImGui::SetItemTooltip("%s", TR("Until the next version."));
    };

    ui::beginCard("update_notice");
    switch (stage) {
        case UpdateStage::None:
            break;
        case UpdateStage::Offered:
            if (u.place.refusal == Refusal::NotWritable) {
                say(trf("fastchess-gui {} is out. It cannot replace itself in {}: this folder is protected.",
                        release->version, u.place.folder.string()));
                page();
            } else if (u.place.refusal == Refusal::Translocated) {
                say(
                    trf("fastchess-gui {} is out. To let it update itself, close it and move fastchess-gui to the "
                        "Applications folder: macOS runs it from a temporary place for now.",
                        release->version));
                page();
            } else {
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(
                    trf("fastchess-gui {} is out (this is {}).", release->version, FCG_VERSION).c_str());
                if (u.place.ok()) {
                    uint64_t size   = 0;
                    const auto name = update::archiveName(release->version);
                    for (const auto& a : release->assets)
                        if (a.name == name) size = a.size;
                    const auto label =
                        size ? trf("Update · {}", formatBytes(size)) : std::string(TR("Update###update"));
                    if (mainButton(label)) prepareUpdate();
                    ImGui::SetItemTooltip("%s", TR("Downloaded from GitHub in the background, checked, then installed "
                                                   "when fastchess-gui closes."));
                } else {
                    page();
                }
            }
            notes();
            hide();
            break;
        case UpdateStage::Downloading: {
            const uint64_t size = u.progress.size, bytes = std::min<uint64_t>(u.progress.bytes, size);
            ImGui::AlignTextToFramePadding();
            if (size > 0 && bytes >= size) {
                ImGui::TextUnformatted(trf("fastchess-gui {}: checking and unpacking…", u.version).c_str());
            } else {
                ImGui::TextUnformatted(trf("Downloading fastchess-gui {}", u.version).c_str());
                ImGui::SameLine();
                ImGui::ProgressBar(size ? static_cast<float>(bytes) / static_cast<float>(size) : 0.0f,
                                   ImVec2(px(240), 0), "");
                ImGui::SameLine();
                if (size) ImGui::TextUnformatted(trf("{} of {}", formatBytes(bytes), formatBytes(size)).c_str());
            }
            if (link(TR("Cancel##update"))) cancelUpdate();
            break;
        }
        case UpdateStage::Failed: {
            using Fault   = Prepared::Fault;
            const auto& f = *u.failed;
            if (f.fault == Fault::Network) {
                say(trf("fastchess-gui {} is not downloaded yet: {}.", u.version, describe(f.net)), ui::WARN);
                if (link(TR("Resume##update"))) prepareUpdate();
                ImGui::SetItemTooltip("%s", TR("It goes on from where it stopped."));
                if (link(TR("Cancel##update"))) cancelUpdate();
                break;
            }
            say(f.fault == Fault::Signature
                    ? std::string(TR("The file downloaded is not signed by fastchess-gui. It was deleted, and nothing "
                                     "was installed."))
                : f.fault == Fault::Damaged
                    ? std::string(TR("The file downloaded is damaged. It was deleted, and nothing was installed."))
                : f.fault == Fault::NoFile
                    ? trf("fastchess-gui {} has no signed file for this system.", u.version)
                    : trf("fastchess-gui {} could not be written on the disk: {}", u.version, f.detail),
                ui::WARN);
            if (link(TR("Try again##update"))) prepareUpdate();
            page();
            hide();
            break;
        }
        case UpdateStage::Ready: {
            const auto waits = updateWaits();
            say(waits.empty()
                    ? trf("fastchess-gui {} is ready. It will be installed when you close the program.", u.state.ready)
                    : waits);
            if (waits.empty() && mainButton(TR("Restart now"))) restartForUpdate();
            if (link(TR("Cancel##update"))) cancelUpdate();
            notes();
            break;
        }
        case UpdateStage::Installed:
            say(trf("fastchess-gui is up to date: {}.", FCG_VERSION), ui::GOOD);
            if (updates_.latest && updates_.latest->version == FCG_VERSION) notes();
            hide();
            break;
        case UpdateStage::NotInstalled:
            say(trf("The new version could not be installed, and nothing changed: {}", u.state.error), ui::WARN);
            if (release && u.place.ok() && link(TR("Try again##update"))) prepareUpdate();
            page();
            hide();
            break;
    }
    drawUpdateNotes();
    ui::endCard();
}

void App::drawVersionSettings() {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("fastchess-gui " FCG_VERSION);
    ImGui::SameLine();
    if (ImGui::Button(TR("Copy##version"))) copyVersion();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", TR("The version and the system, for a bug report."));
    ImGui::SameLine();
    reportButton("report_settings");
    ImGui::BeginDisabled(update_checker_.running());
    if (ImGui::Button(TR("Look for a new version"))) startUpdateCheck(true);
    ImGui::EndDisabled();

    auto& u  = *program_update_;
    int mode = static_cast<int>(updates_.mode);
    bool set = ImGui::RadioButton(TR("Never look for new versions"), &mode, static_cast<int>(Mode::Never));
    set |= ImGui::RadioButton(TR("Tell me when a new version is out"), &mode, static_cast<int>(Mode::Tell));
    ImGui::BeginDisabled(!u.place.ok());
    set |= ImGui::RadioButton(TR("Download the new versions and install them when I quit"), &mode,
                              static_cast<int>(Mode::Install));
    ImGui::EndDisabled();
    if (!u.place.ok() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip(
            "%s",
            u.place.refusal == Refusal::NotWritable
                ? trf("fastchess-gui cannot replace itself in {}: this folder is protected.", u.place.folder.string())
                      .c_str()
            : u.place.refusal == Refusal::Translocated
                ? TR("Move fastchess-gui to the Applications folder first.")
                : TR("This fastchess-gui does not come from an archive of its releases: it is updated the way it was "
                     "installed."));
    }
    if (set) setUpdateMode(static_cast<Mode>(mode));
    ImGui::TextDisabled("%s", TR("One question to GitHub a day at most; nothing else is sent."));

    if (update_checker_.running()) {
        ImGui::TextDisabled("%s", TR("Checking…"));
    } else if (!update_status_.empty()) {
        say(update_status_);
    }
    drawUpdateNotice();

    if (!u.place.ok() || u.state.previous.empty() || update::compareVersions(u.state.previous, FCG_VERSION) >= 0)
        return;
    const bool asked = seconds() < u.back_until;
    const auto label = asked ? trf("Confirm: go back to {}", u.state.previous) : trf("Go back to {}", u.state.previous);
    const bool can   = runsPlaying() == 0 && updateWaits().empty() && !u.job.valid();
    ImGui::BeginDisabled(!can);
    if (ImGui::Button(label.c_str())) {
        if (asked)
            goBackVersion();
        else
            u.back_until = seconds() + 6.0;
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", TR("fastchess-gui restarts with the version before. Your profile is not touched, and "
                                   "this version is no longer proposed."));
    ImGui::SameLine();
    ImGui::TextDisabled("%s", TR("Kept until the next update."));
}

}  // namespace fcg
