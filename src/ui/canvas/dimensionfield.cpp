#include "curvy/ui/canvas/dimensionfield.h"

#include "curvy/base/utf8.h"

#include <newui/keyboard_constants.h>
#include <newui/rootview.h>

#include <algorithm>

namespace curvy {

    using namespace newui;

    DimensionField::DimensionField(const std::string& name) {
        setName(name);
        setTextRole("ControlText");
        setVisible(false);
        connect(onReturnPressed, [this](TextField&) {
            if (open_) {
                onCommit.syncCall(*this, utf16ToUtf8(text()));
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(onLostFocus, [this](View&) {
            if (open_) {
                dismiss();
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(onKeyDown, [this](View&, std::uint32_t, int, int, std::uint32_t vk) {
            if (open_ && vk == vkEscape) {
                dismiss();
                return SyncReturn(SyncReturn::Handled);
            }
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    void DimensionField::open(const std::string& typed, const Rect& label) {
        setText(utf8ToUtf16(typed));
        setBounds(Rect(label.left() - 12.0f, label.top() - 2.0f, (std::max)(label.width() + 24.0f, 96.0f), 22.0f));
        setVisible(true);
        open_ = true;
        if (RootView* root = rootView()) {
            root->setFocusedSubView(this);
        }
        selectAll();
    }

    void DimensionField::close() {
        open_ = false;
        setVisible(false);
    }

    void DimensionField::dismiss() {
        close();
        onClosed.syncCall(*this);
    }

}
