#include <catch2/catch_test_macros.hpp>

#include "ui/editbox.h"

using namespace cwg2;

TEST_CASE("typing inserts at caret; backspace/delete edit") {
    EditBox eb({0, 0, 100, 18});
    eb.focused = true;
    for (char c : std::string("abc")) eb.handleEvent(UiEvent::text(c));
    REQUIRE(eb.text() == "abc");
    eb.handleEvent(UiEvent::key(UiKey::Left));
    eb.handleEvent(UiEvent::text('X'));
    REQUIRE(eb.text() == "abXc");
    eb.handleEvent(UiEvent::key(UiKey::Backspace));
    REQUIRE(eb.text() == "abc");
    eb.handleEvent(UiEvent::key(UiKey::Home));
    eb.handleEvent(UiEvent::key(UiKey::Delete));
    REQUIRE(eb.text() == "bc");
}

TEST_CASE("maxLength stops input; setText clamps caret") {
    EditBox eb({0, 0, 100, 18});
    eb.setMaxLength(3);
    eb.focused = true;
    for (char c : std::string("abcdef")) eb.handleEvent(UiEvent::text(c));
    REQUIRE(eb.text() == "abc");
    eb.setText("xy");
    eb.handleEvent(UiEvent::key(UiKey::End));
    eb.handleEvent(UiEvent::text('z'));
    REQUIRE(eb.text() == "xyz");
}

TEST_CASE("setMaxLength truncates existing text and clamps caret") {
    EditBox eb({0, 0, 100, 18});
    eb.setText("abcdef");
    eb.setMaxLength(3);
    REQUIRE(eb.text() == "abc");
    eb.focused = true;
    eb.handleEvent(UiEvent::text('z'));   // already full: no change
    REQUIRE(eb.text() == "abc");
}

TEST_CASE("disabled EditBox ignores typing and edits") {
    EditBox eb({0, 0, 100, 18});
    eb.setText("hi");
    eb.focused = true;
    eb.enabled = false;   // disabling a focused widget does not clear focus
    eb.handleEvent(UiEvent::text('x'));
    eb.handleEvent(UiEvent::key(UiKey::Backspace));
    REQUIRE(eb.text() == "hi");
}

TEST_CASE("non-printable characters are filtered out") {
    EditBox eb({0, 0, 100, 18});
    eb.focused = true;
    eb.handleEvent(UiEvent::text('a'));
    eb.handleEvent(UiEvent::text('\t'));   // control char, ignored
    eb.handleEvent(UiEvent::text('\x7f'));  // DEL, ignored
    eb.handleEvent(UiEvent::text('b'));
    REQUIRE(eb.text() == "ab");
}

TEST_CASE("readOnly ignores edits but stays focusable") {
    EditBox eb({0, 0, 100, 18});
    eb.setText("locked");
    eb.setReadOnly(true);
    eb.focused = true;
    eb.handleEvent(UiEvent::text('x'));
    eb.handleEvent(UiEvent::key(UiKey::Home));
    eb.handleEvent(UiEvent::key(UiKey::Delete));
    eb.handleEvent(UiEvent::key(UiKey::Backspace));
    REQUIRE(eb.text() == "locked");
    REQUIRE(eb.focusable());
}

TEST_CASE("onChange fires only when text changes") {
    EditBox eb({0, 0, 100, 18});
    eb.focused = true;
    int changes = 0;
    eb.onChange = [&](const std::string&) { ++changes; };
    eb.handleEvent(UiEvent::text('a'));
    REQUIRE(changes == 1);
    eb.handleEvent(UiEvent::key(UiKey::Left));   // caret move: no text change
    REQUIRE(changes == 1);
    eb.handleEvent(UiEvent::key(UiKey::Delete));  // caret at 0, deletes 'a'
    REQUIRE(changes == 2);
    eb.handleEvent(UiEvent::key(UiKey::Backspace));  // empty: no change
    REQUIRE(changes == 2);
}
