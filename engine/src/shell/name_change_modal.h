#pragma once

#include "shell/screen.h"
#include "ui/editbox.h"

namespace cwg2 {

// Dialog 124. The battle screen applies text() only on confirmation.
class NameChangeModal {
public:
    explicit NameChangeModal(std::string initial);
    NameChangeModal(const NameChangeModal&) = delete;
    NameChangeModal& operator=(const NameChangeModal&) = delete;

    void handleEvent(const UiEvent&);
    void render(AppContext&, IndexedFramebuffer&, const WidgetStyle&, uint8_t ink) const;
    bool dismissed() const { return dismissed_; }
    bool confirmed() const { return confirmed_; }
    const std::string& text() const { return field_->text(); }

private:
    void choose(bool confirm);
    WidgetGroup widgets_;
    EditBox* field_;
    bool dismissed_ = false;
    bool confirmed_ = false;
};

}  // namespace cwg2
