#pragma once

#include <functional>
#include <optional>

#include "assets/indexed_image.h"
#include "shell/prefs.h"
#include "shell/screen.h"
#include "ui/button.h"
#include "ui/checkbox.h"
#include "ui/dialog_units.h"
#include "ui/radiogroup.h"
#include "ui/scrollbar.h"
#include "ui/widget.h"

namespace cwg2 {

class FontAtlas;

// GamePhase::Options — the one genuine Win95-chrome screen in the shell
// (re/notes/shellflow.md row 7; ui_OptionsDlgProc 004d3150, template 0xbe). A
// centered dialog laid out from the template's dialog-unit
// coordinates (re/export-resources/dialog_190.txt) over the select-screen
// parchment. Reached by requestPhase(Options) from either select screen's
// OPTIONS button; Confirm (or Escape) returns to whichever one opened it via
// ScreenManager::previousPhase().
//
// The dialog edits a LOCAL copy of Prefs; Confirm commits it into ctx.prefs and
// saves to ctx.prefsPath, Escape discards (the local copy is dropped with the
// screen). Line of Sight is available only with Full Visibility off.
// In battle the dialog sits over the live map. Its callbacks keep music
// and dismissal local to that battle, without requesting a phase change.
class OptionsScreen : public Screen {
public:
    struct Battle {
        bool fullVisibility;
        bool lineOfSight;
        std::function<void(AppContext&)> musicChanged;
        std::function<void()> close;
    };
    OptionsScreen() = default;
    explicit OptionsScreen(Battle battle) : battle_(std::move(battle)) {}
    GamePhase phase() const override { return GamePhase::Options; }
    void enter(AppContext&) override;
    void handleEvent(AppContext&, const UiEvent&) override;
    void render(AppContext&, IndexedFramebuffer&) override;

    // --- Test seams --------------------------------------------------------
    // Total widgets built (radios/checks/sliders/button) — the manual smoke
    // count. Interactive controls only; drawn chrome (group boxes, labels,
    // dividers) is not a widget.
    int controlCount() const;
    const Prefs& working() const { return work_; }  // the local, uncommitted copy
    // Whether a group's widgets were constructed disabled (greyed pre-battle).
    bool lineOfSightEnabled() const;
    bool timeLimitEnabled() const;
    bool turnSeparatorsEnabled() const;
    // Raw radio-group views (GH #24 regression guard: options_screen_test.cpp
    // asserts every option in every group carries real label text, not the ""
    // every addRadio call used to pass).
    const RadioGroup* difficultyGroup() const { return difficulty_; }
    const RadioGroup* timeLimitGroup() const { return timeLimit_; }
    const RadioGroup* musicGroup() const { return music_; }
    const RadioGroup* combatGroup() const { return combat_; }

private:
    // Screen rect of a control given its template dialog-unit rect. Adds the
    // centered dialog origin and converts through DialogUnits (bases 6/13).
    Rect du(int x, int y, int w, int h) const;
    void build(AppContext&);
    void commit(AppContext&);   // read widgets -> work_ -> ctx.prefs + save
    void drawChrome(const Win95Style&, const FontAtlas*, IndexedFramebuffer&) const;
    // The font this screen draws its own text with -- menuFont first (see
    // its own citation in options_screen.cpp: kSmallFontSpec's 'c' glyph is a
    // baked original-asset defect on this screen's font row).
    static const FontAtlas* chromeFont(AppContext&);

    std::optional<Battle> battle_;
    Prefs work_;                 // local working copy; committed only on Confirm
    bool confirmRequested_ = false;

    DialogUnits units_;          // bases 6/13
    int originX_ = 0, originY_ = 0;   // client-area top-left (below the caption)

    IndexedImage backdrop_;      // parchment behind the dialog; may be absent
    bool backdropLoaded_ = false;

    WidgetGroup widgets_;
    // Raw views into widgets_ (owned there) so commit() can read their state.
    RadioGroup* difficulty_ = nullptr;
    RadioGroup* timeLimit_ = nullptr;
    RadioGroup* music_ = nullptr;
    RadioGroup* combat_ = nullptr;
    Checkbox* fullVis_ = nullptr;
    Checkbox* lineOfSight_ = nullptr;
    Checkbox* lineOfFire_ = nullptr;
    Checkbox* soundFx_ = nullptr;
    Checkbox* videoClips_ = nullptr;
    Checkbox* turnSeparators_ = nullptr;
    Checkbox* autoSelect_ = nullptr;
    Checkbox* autoResolution_ = nullptr;
    ScrollBar* scrollSpeed_ = nullptr;
    ScrollBar* moveSpeed_ = nullptr;
    Button* confirm_ = nullptr;
};

}  // namespace cwg2
