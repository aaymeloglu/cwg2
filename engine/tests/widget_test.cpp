#include <catch2/catch_test_macros.hpp>

#include <memory>

#include "ui/button.h"
#include "ui/widget.h"

using namespace cwg2;

namespace {
struct RecorderWidget : Widget {
    int downs = 0, ups = 0, moves = 0, keys = 0, wheels = 0;
    bool wantFocus;
    explicit RecorderWidget(Rect r, bool focusable = true) : wantFocus(focusable) { bounds = r; }
    bool focusable() const override { return wantFocus && enabled && visible; }
    void render(IndexedFramebuffer&, const WidgetStyle&, const FontAtlas&) const override {}
    bool handleEvent(const UiEvent& e) override {
        if (e.type == UiEvent::MouseDown) { ++downs; return true; }
        if (e.type == UiEvent::MouseUp)   { ++ups; return true; }
        if (e.type == UiEvent::MouseMove) { ++moves; return true; }
        if (e.type == UiEvent::MouseWheel){ ++wheels; return true; }
        if (e.type == UiEvent::KeyDown)   { ++keys; return true; }
        return false;
    }
};

// A minimal modal widget: opens on a mouse-down inside it, and while open reports
// isModal() so the group must route everything to it; the next mouse-down closes
// it (mimicking ComboBox's open/close arc without the drawing).
struct ModalWidget : Widget {
    bool open = false;
    int events = 0;
    explicit ModalWidget(Rect r) { bounds = r; }
    bool isModal() const override { return open; }
    void render(IndexedFramebuffer&, const WidgetStyle&, const FontAtlas&) const override {}
    bool handleEvent(const UiEvent& e) override {
        ++events;
        if (e.type == UiEvent::MouseDown) { open = !open; return true; }
        return false;
    }
};

// Becomes modal after handling a key press (a keyboard-opened overlay), to prove
// the group polls isModal() on the focused-widget branch, not only on MouseDown.
struct KeyModalWidget : Widget {
    bool open = false;
    explicit KeyModalWidget(Rect r) { bounds = r; }
    bool focusable() const override { return enabled && visible; }
    bool isModal() const override { return open; }
    void render(IndexedFramebuffer&, const WidgetStyle&, const FontAtlas&) const override {}
    bool handleEvent(const UiEvent& e) override {
        if (e.type == UiEvent::KeyDown) { open = true; return true; }
        return false;
    }
};
}  // namespace

TEST_CASE("a zero-size Rect contains nothing, not even its own origin") {
    Rect r{10, 20, 0, 0};
    REQUIRE_FALSE(r.contains(10, 20));
}

TEST_CASE("Rect::contains is inclusive on left/top, exclusive on right/bottom") {
    Rect r{10, 20, 30, 40};      // covers x in [10,40), y in [20,60)
    REQUIRE(r.contains(10, 20));
    REQUIRE(r.contains(39, 59));
    REQUIRE_FALSE(r.contains(40, 30));   // right edge excluded
    REQUIRE_FALSE(r.contains(20, 60));   // bottom edge excluded
    REQUIRE_FALSE(r.contains(9, 30));    // left of the rect
    REQUIRE_FALSE(r.contains(20, 19));   // above the rect
}

TEST_CASE("mouse events route to the widget under the cursor") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}));
    auto* b = g.add(std::make_unique<RecorderWidget>(Rect{20, 0, 10, 10}));
    g.handleEvent(UiEvent::mouseDown(25, 5));
    REQUIRE(a->downs == 0);
    REQUIRE(b->downs == 1);
}

TEST_CASE("right-click MouseDown is not dispatched to widgets") {
    // Stage 5 Task 12: right-clicks route to the screen (battlefield.md's
    // selection gesture), never to widget focus/capture.
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}));
    bool consumed = g.handleEvent(UiEvent::mouseDown(5, 5, /*right=*/true));
    REQUIRE(a->downs == 0);
    REQUIRE_FALSE(consumed);
    REQUIRE(g.focused() == nullptr);

    // A plain left-click at the same point still reaches the widget.
    g.handleEvent(UiEvent::mouseDown(5, 5));
    REQUIRE(a->downs == 1);
}

TEST_CASE("Stage 52 #271: a right release during a left hold keeps the capture; the left release still fires",
          "[stage52]") {
    WidgetGroup g;
    int clicks = 0;
    auto* b = g.add(std::make_unique<Button>(Rect{0, 0, 10, 10}, "x", [&] { ++clicks; }));
    REQUIRE(g.handleEvent(UiEvent::mouseDown(5, 5)));
    REQUIRE(b->pressed());
    CHECK_FALSE(g.handleEvent(UiEvent::mouseDown(5, 5, /*right=*/true)));
    CHECK_FALSE(g.handleEvent(UiEvent::mouseUp(5, 5, /*right=*/true)));
    CHECK(b->pressed());  // still held: 00447d60 acts on 0x202 only
    CHECK(clicks == 0);
    CHECK(g.handleEvent(UiEvent::mouseUp(5, 5)));
    CHECK_FALSE(b->pressed());
    CHECK(clicks == 1);
}

TEST_CASE("topmost widget wins when two overlap") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 20, 20}));
    auto* b = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 20, 20}));  // added later = on top
    g.handleEvent(UiEvent::mouseDown(5, 5));
    REQUIRE(a->downs == 0);
    REQUIRE(b->downs == 1);
}

TEST_CASE("invisible widgets are skipped by hit-testing") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 20, 20}));
    auto* b = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 20, 20}));
    b->visible = false;
    g.handleEvent(UiEvent::mouseDown(5, 5));
    REQUIRE(b->downs == 0);
    REQUIRE(a->downs == 1);   // falls through to the visible one below
}

TEST_CASE("disabled widgets are skipped by hit-testing") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 20, 20}));
    auto* b = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 20, 20}));
    b->enabled = false;
    g.handleEvent(UiEvent::mouseDown(5, 5));
    REQUIRE(b->downs == 0);
    REQUIRE(a->downs == 1);
}

TEST_CASE("mouse capture: up goes to the widget that got the down") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}));
    g.handleEvent(UiEvent::mouseDown(5, 5));
    g.handleEvent(UiEvent::mouseUp(300, 300));
    REQUIRE(a->ups == 1);
}

TEST_CASE("mouse move routes to the captured widget") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}));
    auto* b = g.add(std::make_unique<RecorderWidget>(Rect{20, 0, 10, 10}));
    g.handleEvent(UiEvent::mouseDown(5, 5));       // a captures
    g.handleEvent(UiEvent::mouseMove(25, 5));      // over b, but a holds capture
    REQUIRE(a->moves == 1);
    REQUIRE(b->moves == 0);
}

TEST_CASE("capture releases after the up so later moves hit-test again") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}));
    auto* b = g.add(std::make_unique<RecorderWidget>(Rect{20, 0, 10, 10}));
    g.handleEvent(UiEvent::mouseDown(5, 5));       // a captures
    g.handleEvent(UiEvent::mouseUp(5, 5));         // a releases
    g.handleEvent(UiEvent::mouseMove(25, 5));      // now free to hit-test b
    REQUIRE(b->moves == 1);
    REQUIRE(a->moves == 0);
}

TEST_CASE("mouse wheel routes to the widget under the cursor, not the captured one") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}));
    auto* b = g.add(std::make_unique<RecorderWidget>(Rect{20, 0, 10, 10}));
    // A press captures `a`, but the wheel is position-routed, so a wheel over `b`
    // still goes to `b` (it is not bound to the captured or focused widget).
    g.handleEvent(UiEvent::mouseDown(5, 5));
    REQUIRE(g.handleEvent(UiEvent::mouseWheel(25, 5, -1)));
    REQUIRE(b->wheels == 1);
    REQUIRE(a->wheels == 0);
    // A wheel over empty space is an unconsumed no-op.
    REQUIRE_FALSE(g.handleEvent(UiEvent::mouseWheel(200, 200, -1)));
}

TEST_CASE("mouse down sets focus on focusable widgets") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}));
    auto* b = g.add(std::make_unique<RecorderWidget>(Rect{20, 0, 10, 10}));
    g.handleEvent(UiEvent::mouseDown(5, 5));
    REQUIRE(g.focused() == a);
    g.handleEvent(UiEvent::mouseDown(25, 5));
    REQUIRE(g.focused() == b);
}

TEST_CASE("mouse down on a non-focusable widget leaves focus unchanged") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}));
    auto* b = g.add(std::make_unique<RecorderWidget>(Rect{20, 0, 10, 10}, /*focusable=*/false));
    g.handleEvent(UiEvent::mouseDown(5, 5));
    REQUIRE(g.focused() == a);
    g.handleEvent(UiEvent::mouseDown(25, 5));   // b is not focusable
    REQUIRE(g.focused() == a);
    REQUIRE(a->focused);
    REQUIRE_FALSE(b->focused);
}

TEST_CASE("mouse down on empty space keeps the existing focus") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}));
    g.handleEvent(UiEvent::mouseDown(5, 5));
    REQUIRE(g.focused() == a);
    g.handleEvent(UiEvent::mouseDown(300, 300));   // hits nothing
    REQUIRE(g.focused() == a);
}

TEST_CASE("Tab with no focusable widgets returns without hanging") {
    WidgetGroup g;
    g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}, /*focusable=*/false));
    g.add(std::make_unique<RecorderWidget>(Rect{20, 0, 10, 10}, /*focusable=*/false));
    g.handleEvent(UiEvent::key(UiKey::Tab));
    REQUIRE(g.focused() == nullptr);
}

TEST_CASE("Tab cycles focus, Shift-Tab reverses, disabled/invisible skipped") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}));
    auto* b = g.add(std::make_unique<RecorderWidget>(Rect{20, 0, 10, 10}));
    auto* c = g.add(std::make_unique<RecorderWidget>(Rect{40, 0, 10, 10}));
    b->enabled = false;
    g.handleEvent(UiEvent::key(UiKey::Tab));
    REQUIRE(g.focused() == a);
    g.handleEvent(UiEvent::key(UiKey::Tab));
    REQUIRE(g.focused() == c);               // b skipped
    g.handleEvent(UiEvent::key(UiKey::Tab));
    REQUIRE(g.focused() == a);               // wraps
    g.handleEvent(UiEvent::key(UiKey::Tab, /*shift=*/true));
    REQUIRE(g.focused() == c);
}

TEST_CASE("key events go to the focused widget only") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}));
    auto* b = g.add(std::make_unique<RecorderWidget>(Rect{20, 0, 10, 10}));
    g.handleEvent(UiEvent::mouseDown(25, 5));
    g.handleEvent(UiEvent::key(UiKey::Left));
    REQUIRE(a->keys == 0);
    REQUIRE(b->keys == 1);
}

TEST_CASE("find by id") {
    WidgetGroup g;
    auto w = std::make_unique<RecorderWidget>(Rect{0, 0, 1, 1});
    w->id = 42;
    g.add(std::move(w));
    REQUIRE(g.find(42) != nullptr);
    REQUIRE(g.find(99) == nullptr);
}

TEST_CASE("setFocus bypasses focusable() — the programmatic default-focus path") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}, /*focusable=*/false));
    REQUIRE_FALSE(a->focusable());
    g.setFocus(a);
    REQUIRE(g.focused() == a);
    REQUIRE(a->focused);
}

TEST_CASE("capture survives the captured widget being hidden mid-drag") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}));
    g.handleEvent(UiEvent::mouseDown(5, 5));   // a captures
    a->visible = false;                        // hidden while the button is held
    g.handleEvent(UiEvent::mouseUp(5, 5));     // still lands on a (Win32 SetCapture)
    REQUIRE(a->ups == 1);
}

TEST_CASE("an open modal widget captures every event until it closes") {
    WidgetGroup g;
    auto* m = g.add(std::make_unique<ModalWidget>(Rect{0, 0, 10, 10}));
    auto* sib = g.add(std::make_unique<RecorderWidget>(Rect{100, 100, 10, 10}));
    g.handleEvent(UiEvent::mouseDown(5, 5));          // opens the modal
    REQUIRE(m->open);
    // A click far outside the modal's bounds still routes to the modal (closing
    // it) and never reaches the sibling underneath.
    g.handleEvent(UiEvent::mouseDown(105, 105));
    REQUIRE_FALSE(m->open);
    REQUIRE(sib->downs == 0);
}

TEST_CASE("after a modal closes, events route normally again") {
    WidgetGroup g;
    auto* m = g.add(std::make_unique<ModalWidget>(Rect{0, 0, 10, 10}));
    auto* sib = g.add(std::make_unique<RecorderWidget>(Rect{100, 100, 10, 10}));
    g.handleEvent(UiEvent::mouseDown(5, 5));           // open
    g.handleEvent(UiEvent::mouseDown(105, 105));       // close (swallowed)
    g.handleEvent(UiEvent::mouseDown(105, 105));       // now reaches the sibling
    REQUIRE(sib->downs == 1);
}

TEST_CASE("a modal widget receives events landing outside its own bounds") {
    WidgetGroup g;
    auto* m = g.add(std::make_unique<ModalWidget>(Rect{0, 0, 10, 10}));
    g.handleEvent(UiEvent::mouseDown(5, 5));           // open
    int before = m->events;
    g.handleEvent(UiEvent::mouseMove(500, 500));       // way outside bounds
    REQUIRE(m->events == before + 1);                  // still delivered to modal
}

TEST_CASE("a widget that becomes modal on a key press gains modal routing") {
    WidgetGroup g;
    auto* m = g.add(std::make_unique<KeyModalWidget>(Rect{0, 0, 10, 10}));
    auto* sib = g.add(std::make_unique<RecorderWidget>(Rect{100, 100, 10, 10}));
    g.setFocus(m);
    g.handleEvent(UiEvent::key(UiKey::Space));  // key press opens the overlay
    REQUIRE(m->open);
    // The group polled isModal() after the focused dispatch, so the next event
    // routes to the modal widget instead of the sibling it lands on.
    g.handleEvent(UiEvent::mouseDown(105, 105));
    REQUIRE(sib->downs == 0);
}

TEST_CASE("setFocus(nullptr) clears focus and the widget's flag") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}));
    g.setFocus(a);
    REQUIRE(g.focused() == a);
    REQUIRE(a->focused);
    g.setFocus(nullptr);
    REQUIRE(g.focused() == nullptr);
    REQUIRE_FALSE(a->focused);
}
