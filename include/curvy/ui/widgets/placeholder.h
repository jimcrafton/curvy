#pragma once

#include <newui/subview.h>

namespace curvy {

    // Puts `replacement` where `placeholder` (a view loaded from a .newui) is among its parent's children, with the placeholder's name,
    // bounds, desired size, visibility, background role, FlexLayout and FlexLayoutParams settings and all of its children, then frees the
    // placeholder. A view class that is part of a loaded document (a page, a row) uses it to become that part. Returns false, changing
    // nothing, when the placeholder has no parent.
    bool takePlaceOf(newui::SubView& placeholder, newui::SubView& replacement);

}
