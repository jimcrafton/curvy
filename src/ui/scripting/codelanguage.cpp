#include "curvy/ui/scripting/codelanguage.h"

namespace curvy {

    newui::TextStyleSheet* CodeLanguage::styleSheet(bool, const std::map<std::string, std::uint32_t>&) const {
        return nullptr;
    }

    std::vector<newui::text::TextStyleRange> CodeLanguage::styleRanges(const std::u16string&) const {
        return {};
    }

    std::u16string CodeLanguage::newLineIndent(const std::u16string& lineBeforeCaret, std::size_t) const {
        const std::size_t first = lineBeforeCaret.find_first_not_of(u" \t");
        return lineBeforeCaret.substr(0, first == std::u16string::npos ? lineBeforeCaret.size() : first);
    }

    std::vector<newui::text::TextFold> CodeLanguage::folds(const std::u16string&) const {
        return {};
    }

}
