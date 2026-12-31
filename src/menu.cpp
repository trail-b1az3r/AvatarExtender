#include "menu.hpp"

#include <array>
#include <cmath>
#include <span>
#include <string>
#include <string_view>

#include "HMUI/CurvedTextMeshPro.hpp"
#include "HMUI/SimpleTextDropdown.hpp"
#include "HMUI/ViewController.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/UI/Button.hpp"
#include "bsml/shared/BSML-Lite.hpp"
#include "bsml/shared/BSML.hpp"

namespace AvatarExtender {
    static std::array<std::string_view, 3> Ways{"From height", "Arm length", "Arm span"};
    /// The rows that only count with some choices
    static SafePtrUnity<UnityEngine::GameObject> body[4], arms[2];
    static SafePtrUnity<HMUI::CurvedTextMeshPro> status, calibrated;
    static SafePtrUnity<BSML::IncrementSetting> lengths[2];
    static SafePtrUnity<BSML::DropdownListSetting> ways;

    template <typename F> static void With(F&& change) { Settings chosen = Chosen(); change(chosen); Choose(chosen); }

    static void Show() {
        auto const& now = Chosen();
        for (auto& row : body) if (row) row->SetActive(now.fit);
        if (arms[0]) arms[0]->SetActive(now.fit && now.arms == ArmsBy::Length);
        if (arms[1]) arms[1]->SetActive(now.fit && now.arms == ArmsBy::Span);
    }

    void ShowState() {
        if (!status || !status->get_gameObject()->get_activeInHierarchy()) return;
        status->set_text(Status());
        auto const& now = Chosen();
        if (calibrated) calibrated->set_text(now.fit ? Calibrated() : "");
        // A calibration may have changed these
        float const values[2] = {now.arm, now.span};
        for (int i = 0; i < 2; i++) if (lengths[i] && lengths[i]->currentValue != values[i]) { lengths[i]->currentValue = values[i]; lengths[i]->UpdateState(); }
        if (ways && ways->dropdown && ways->index != int(now.arms)) { ways->index = int(now.arms); ways->dropdown->SelectCellWithIdx(int(now.arms)); }
        Show();
    }

    /// Centimeters, and feet and inches for those who measure in them
    static StringW Size(float cm, bool feet) {
        int const inches = int(std::lround(cm / 2.54f));
        return feet ? StringW(fmt::format("{:.0f} cm ({}'{}\")", cm, inches / 12, inches % 12)) : StringW(fmt::format("{:.0f} cm ({:.1f}\")", cm, cm / 2.54f));
    }

    static BSML::IncrementSetting* Length(UnityEngine::Transform* parent, char const* name, char const* hint, Range range, bool feet, float Settings::*which) {
        auto* made = BSML::Lite::CreateIncrementSetting(parent, name, 0, 1, Chosen().*which, range.least, range.most, [which](float value) { With([&](Settings& s) { s.*which = value; }); });
        made->formatter = [feet](float value) { return Size(value, feet); };
        made->UpdateState();
        BSML::Lite::AddHoverHint(made, hint);
        return made;
    }

    void AddMenu() {
        BSML::Init();
        BSML::Register::RegisterSettingsMenu("AvatarExtender", [](HMUI::ViewController* self, bool first, bool, bool) {
            if (first) {
                auto* rows = BSML::Lite::CreateScrollableSettingsContainer(self->get_transform())->get_transform().ptr();
                auto* share = BSML::Lite::CreateToggle(rows, "Share avatars in multiplayer", Chosen().share, [](bool on) { With([&](Settings& s) { s.share = on; }); });
                BSML::Lite::AddHoverHint(share, "Sends your avatar to other players with AvatarExtender, and shows theirs instead of the game's figures");
                auto* hands = BSML::Lite::CreateToggle(rows, "Hand correction", Chosen().hands, [](bool on) { With([&](Settings& s) { s.hands = on; }); });
                BSML::Lite::AddHoverHint(hands, "Closes the avatar's hands around the saber handles, the way HighSaber's replay viewer does");
                auto* fit = BSML::Lite::CreateToggle(rows, "Scale avatar to my body", Chosen().fit, [](bool on) { With([&](Settings& s) { s.fit = on; }); Show(); });
                BSML::Lite::AddHoverHint(fit, "Makes the avatar your size, so its hands reach your sabers when your arms are fully extended");
                body[0] = Length(rows, "Height", "Your height without shoes", HeightRange, true, &Settings::height)->get_gameObject().ptr();
                body[1] = Length(rows, "Waist", "All the way around your waist, as a tape measures it", WaistRange, false, &Settings::waist)->get_gameObject().ptr();
                auto* by = BSML::Lite::CreateDropdown(rows, "Arm size", StringW(Ways[int(Chosen().arms)]), std::span<std::string_view>(Ways), [](StringW chosen) {
                    std::string const name(chosen);
                    With([&](Settings& s) { for (size_t i = 0; i < Ways.size(); i++) if (name == Ways[i]) s.arms = ArmsBy(i); });
                    Show();
                });
                BSML::Lite::AddHoverHint(by, "Estimate your arms from your height, or enter their length or span");
                // The dropdown is inside of its row
                auto* row = by->get_transform().ptr();
                while (row->get_parent() && row->get_parent().ptr() != rows) row = row->get_parent().ptr();
                body[2] = row->get_gameObject().ptr();
                lengths[0] = Length(rows, "Arm length", "From your shoulder to your wrist", ArmRange, false, &Settings::arm);
                lengths[1] = Length(rows, "Arm span", "Fingertip to fingertip with both arms straight out to the sides", SpanRange, true, &Settings::span);
                for (int i = 0; i < 2; i++) arms[i] = lengths[i]->get_gameObject().ptr();
                ways = by;
                auto* measure = BSML::Lite::CreateUIButton(rows, "Calibrate arm length", [] { Calibrate(); });
                BSML::Lite::AddHoverHint(measure, "Measures your arms with the controllers. Stretch both arms straight out to the sides and hold them there");
                body[3] = measure->get_gameObject().ptr();
                calibrated = BSML::Lite::CreateText(rows, "", 3.5f);
                status = BSML::Lite::CreateText(rows, "", 3.5f);
            }
            Show();
            ShowState();
        }, false);
    }
}
