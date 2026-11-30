// The choice of the processors the engines may use (fastchess-gui #181): New tournament › Concurrency › Cores, and
// Settings › Cores outside tournaments.

#include <imgui.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <set>

#include <fmt/include/fmt/format.h>

#include "app.hpp"
#include "cores.hpp"
#include "i18n.hpp"
#include "ui.hpp"

namespace fcg {

namespace {

#ifdef __APPLE__
constexpr bool MAC = true;
#else
constexpr bool MAC = false;
#endif

const ImVec4 WARN_COLOR(0.95f, 0.65f, 0.3f, 1);
const ImVec4 P_CHOSEN(0.24f, 0.42f, 0.59f, 1);  // a P-core (or a core of one kind) in the map
const ImVec4 E_CHOSEN(0.30f, 0.48f, 0.32f, 1);  // an E-core

const char* choiceLabel(CoreChoice choice) {
    switch (choice) {
        case CoreChoice::Performance:
            return TR("P-cores");
        case CoreChoice::Efficiency:
            return TR("E-cores");
        case CoreChoice::Chosen:
            return TR("Chosen…");
        case CoreChoice::All:
            break;
    }
    return TR("All cores");
}

std::set<int> processorsOf(const CpuTopology& topology, CoreClass kind) {
    std::set<int> out;
    for (const auto& c : topology.cores) {
        if (c.kind == kind) out.insert(c.processors.begin(), c.processors.end());
    }
    return out;
}

// What the choice gives here, in a line.
std::string choiceLine(const CpuTopology& topology, CoreChoice choice, const CoreSet& set) {
    switch (choice) {
        case CoreChoice::All:
            return MAC ? TR("Every core, as macOS chooses.") : TR("Every processor, as the system chooses.");
        case CoreChoice::Performance:
            return trf("The P-cores, processors {}: the fastest, all at the same speed.",
                       processorList(processorsOf(topology, CoreClass::Performance)));
        case CoreChoice::Efficiency:
            if (MAC)
                return TR(
                    "In the background, on the E-cores: cooler and longer on battery, slower when the Mac is busy.");
            return trf("The E-cores, processors {}: slower, cooler, all at the same speed.",
                       processorList(processorsOf(topology, CoreClass::Efficiency)));
        case CoreChoice::Chosen:
            break;
    }
    return trf("Processors: {} · cores: {}.", set.threads, set.cores);
}

bool listField(const char* id, std::string& value, float width) {
    char buffer[512];
    const auto n = std::min(value.size(), sizeof(buffer) - 1);
    std::memcpy(buffer, value.data(), n);
    buffer[n] = 0;
    ImGui::SetNextItemWidth(width);
    if (ImGui::InputTextWithHint(id, "0-7,16-23", buffer, sizeof(buffer))) {
        value = buffer;
        return true;
    }
    return false;
}

}  // namespace

bool App::drawCoreChoice(const char* id, std::string& kind, std::string& list) {
    ImGui::PushID(id);
    bool changed = false;
    auto choice  = coreChoiceFrom(kind);

    // What this machine has: P-cores and E-cores where it has both; macOS keeps no program on given cores, only
    // on its efficiency cores through the background policy.
    std::vector<CoreChoice> options{CoreChoice::All};
    if (topology_.hybrid() && !MAC) options.push_back(CoreChoice::Performance);
    if (topology_.hybrid()) options.push_back(CoreChoice::Efficiency);
    if (!MAC) options.push_back(CoreChoice::Chosen);
    // A choice made on another computer stays, shown with what it gives here.
    if (std::find(options.begin(), options.end(), choice) == options.end()) options.push_back(choice);

    ImGui::BeginGroup();
    for (std::size_t i = 0; i < options.size(); ++i) {
        if (i > 0) ImGui::SameLine();
        if (ImGui::RadioButton(choiceLabel(options[i]), choice == options[i]) && choice != options[i]) {
            // Chosen… starts from what was chosen before, when nothing was listed yet.
            if (options[i] == CoreChoice::Chosen && parseProcessorList(list).processors.empty()) {
                const auto before = resolveCores(topology_, choice, list);
                const auto all    = topology_.processors();
                list = processorList(before.whole ? std::set<int>(all.begin(), all.end())
                                                  : std::set<int>(before.processors.begin(), before.processors.end()));
            }
            choice  = options[i];
            changed = true;
        }
    }
    ImGui::SameLine();
    ui::help(MAC ? TR("E-cores: the engines run in the background, as taskpolicy -b does: macOS keeps them on its "
                      "efficiency cores. Cooler, longer on battery; slower when the Mac is busy.")
                 : TR("Which processors the engines may use, as taskset -c (Linux) or start /affinity (Windows) set "
                      "them. P-cores and E-cores: the performance and efficiency cores of Intel and Apple. With CPU "
                      "affinity, each game also gets a core of its own among them."));
    kind = coreChoiceName(choice);

    const auto set = resolveCores(topology_, choice, list);
    ImGui::PushTextWrapPos(0);
    if (!set.note.empty() && choice != CoreChoice::Chosen) {
        ImGui::TextColored(WARN_COLOR, "%s", set.note.c_str());
    } else {
        ImGui::TextDisabled("%s", choiceLine(topology_, choice, set).c_str());
    }
    ImGui::PopTextWrapPos();

    if (choice == CoreChoice::Chosen) {
        changed |= listField("##list", list, ImGui::GetFontSize() * 12);
        ImGui::SameLine();
        ImGui::TextDisabled("%s", TR("processor numbers, as taskset -c writes them"));

        // The map: the cores by the cache they share, or by their kind; a click on a core takes it in or out, on a
        // group's name chooses the group alone.
        const auto parsed = parseProcessorList(list);
        std::set<int> chosen(parsed.processors);
        std::map<int, std::vector<const CpuCore*>> groups;
        const bool by_cache = topology_.caches.size() > 1;
        for (const auto& c : topology_.cores) {
            if (c.processors.empty()) continue;
            groups[by_cache ? c.cache : topology_.hybrid() ? static_cast<int>(c.kind) : 0].push_back(&c);
        }
        const float cell = ImGui::GetFontSize() * 3.2f;
        for (const auto& [group, cores] : groups) {
            std::set<int> in_group;
            for (const auto* c : cores) in_group.insert(c->processors.begin(), c->processors.end());
            const std::string name =
                by_cache ? topology_.caches[static_cast<std::size_t>(group)] + " · " + processorList(in_group)
                : topology_.hybrid()
                    ? std::string(group == static_cast<int>(CoreClass::Performance) ? TR("P-cores") : TR("E-cores"))
                    : std::string(TR("Cores"));
            ImGui::PushID(group);
            if (ImGui::SmallButton((name + " ›").c_str())) {
                chosen  = in_group;
                list    = processorList(chosen);
                changed = true;
            }
            ImGui::SetItemTooltip("%s", TR("Choose this group alone"));
            const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
            for (std::size_t i = 0; i < cores.size(); ++i) {
                const auto& c = *cores[i];
                const auto in =
                    std::count_if(c.processors.begin(), c.processors.end(), [&](int p) { return chosen.count(p) > 0; });
                if (i > 0 && ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + cell < right) {
                    ImGui::SameLine();
                }
                std::string text;
                for (const int p : c.processors) text += (text.empty() ? "" : " ") + std::to_string(p);
                const bool full = in == static_cast<long>(c.processors.size());
                if (in > 0) {
                    auto color = c.kind == CoreClass::Efficiency ? E_CHOSEN : P_CHOSEN;
                    if (!full) color.w = 0.45f;  // one thread of the core only
                    ImGui::PushStyleColor(ImGuiCol_Button, color);
                }
                ImGui::PushID(c.processors.front());
                if (ImGui::Button(text.c_str(), ImVec2(cell, 0))) {
                    for (const int p : c.processors) {
                        if (full)
                            chosen.erase(p);
                        else
                            chosen.insert(p);
                    }
                    list    = processorList(chosen);
                    changed = true;
                }
                ImGui::PopID();
                if (in > 0) ImGui::PopStyleColor();
                ImGui::SetItemTooltip("%s", (full || in == 0 ? trf("Processors {}", text)
                                                             : trf("Processors {}: one thread of this core only", text))
                                                .c_str());
            }
            ImGui::PopID();
        }
        if (!set.note.empty()) {
            ImGui::PushTextWrapPos(0);
            ImGui::TextColored(WARN_COLOR, "%s", set.note.c_str());
            ImGui::PopTextWrapPos();
        }
    }
    ImGui::EndGroup();
    ImGui::PopID();
    return changed;
}

void App::applyOutsideCores() {
    setOutsideCores(
        resolveCores(topology_, coreChoiceFrom(budget_setting_.outside_cores), budget_setting_.outside_cores_list));
}

}  // namespace fcg
