#include "menu.hpp"

#include <array>
#include <cmath>
#include <span>
#include <string>
#include <string_view>

#include "HMUI/ViewController.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Transform.hpp"
#include "bsml/shared/BSML-Lite.hpp"
#include "bsml/shared/BSML.hpp"

namespace AvatarExtender {
    static std::array<std::string_view, 3> Ways{"From height", "Arm length", "Arm span"};
    /// The rows that only count with some choices
    static SafePtrUnity<UnityEngine::GameObject> body[3], arms[2];

    template <typename F> static void With(F&& change) { Settings chosen = Chosen(); change(chosen); Choose(chosen); }

    static void Show() {
        auto const& now = Chosen();
        for (auto& row : body) if (row) row->SetActive(now.fit);
        if (arms[0]) arms[0]->SetActive(now.fit && now.arms == ArmsBy::Length);
        if (arms[1]) arms[1]->SetActive(now.fit && now.arms == ArmsBy::Span);
    }

    /// Centimeters, and feet and inches for those who measure in them
    static StringW Size(float cm, bool feet) {
        int const inches = int(std::lround(cm / 2.54f));
        return feet ? StringW(fmt::format("{:.0f} cm ({}'{}\")", cm, inches / 12, inches % 12)) : StringW(fmt::format("{:.0f} cm ({:.1f}\")", cm, cm / 2.54f));
    }

    static UnityEngine::GameObject* Length(UnityEngine::Transform* parent, char const* name, char const* hint, Range range, bool feet, float Settings::*which) {
        auto* made = BSML::Lite::CreateIncrementSetting(parent, name, 0, 1, Chosen().*which, range.least, range.most, [which](float value) { With([&](Settings& s) { s.*which = value; }); });
        made->formatter = [feet](float value) { return Size(value, feet); };
        made->UpdateState();
        BSML::Lite::AddHoverHint(made, hint);
        return made->get_gameObject().ptr();
    }

    void AddMenu() {
        BSML::Init();
        BSML::Register::RegisterSettingsMenu("AvatarExtender", [](HMUI::ViewController* self, bool first, bool, bool) {
            if (first) {
                auto* rows = BSML::Lite::CreateScrollableSettingsContainer(self->get_transform())->get_transform().ptr();
                auto* hands = BSML::Lite::CreateToggle(rows, "Hand correction", Chosen().hands, [](bool on) { With([&](Settings& s) { s.hands = on; }); });
                BSML::Lite::AddHoverHint(hands, "Closes the avatar's hands around the saber handles, the way HighSaber's replay viewer does");
                auto* fit = BSML::Lite::CreateToggle(rows, "Scale avatar to my body", Chosen().fit, [](bool on) { With([&](Settings& s) { s.fit = on; }); Show(); });
                BSML::Lite::AddHoverHint(fit, "Makes the avatar your size, so its hands reach your sabers when your arms are fully extended");
                body[0] = Length(rows, "Height", "Your height without shoes", HeightRange, true, &Settings::height);
                body[1] = Length(rows, "Waist width", "Straight across from side to side, not around", WaistRange, false, &Settings::waist);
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
                arms[0] = Length(rows, "Arm length", "From your shoulder to your wrist", ArmRange, false, &Settings::arm);
                arms[1] = Length(rows, "Arm span", "Fingertip to fingertip with both arms straight out to the sides", SpanRange, true, &Settings::span);
            }
            Show();
        }, false);
    }
}
