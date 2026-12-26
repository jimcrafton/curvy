#include "curvy/ui/scripting/wranglehighlight.h"

#include "curvy/ui/scripting/pythonhighlight.h"
#include "curvy/scripting/wranglecheck.h"

#include <algorithm>
#include <cwctype>
#include <set>
#include <string>

namespace curvy {

    namespace {

        bool isIdentifierStart(char16_t c) {
            return c == u'_' || (c < 128 && std::iswalpha(static_cast<wint_t>(c)) != 0);
        }

        bool isIdentifierPart(char16_t c) {
            return isIdentifierStart(c) || (c >= u'0' && c <= u'9');
        }

        bool isDigit(char16_t c) {
            return c >= u'0' && c <= u'9';
        }

        bool isSpace(char16_t c) {
            return c == u' ' || c == u'\t' || c == u'\n' || c == u'\r';
        }

        bool isFunction(const std::u16string& word) {
            for (const WrangleFunction& function : wrangleFunctions()) {
                if (word == std::u16string(function.name, function.name + std::char_traits<char>::length(function.name))) {
                    return true;
                }
            }
            return false;
        }

        // The first character after whitespace and comments from `at`, or 0 at the end.
        char16_t nextSignificant(const std::u16string& text, std::size_t at) {
            while (at < text.size()) {
                if (isSpace(text[at])) {
                    ++at;
                } else if (text[at] == u'#') {
                    while (at < text.size() && text[at] != u'\n') {
                        ++at;
                    }
                } else {
                    return text[at];
                }
            }
            return 0;
        }

    }

    std::vector<newui::text::TextStyleRange> wrangleStyleRanges(const std::u16string& text) {
        std::vector<newui::text::TextStyleRange> ranges;
        const auto add = [&ranges](std::size_t start, std::size_t length, const char* style) {
            ranges.push_back({start, length, style, ""});
        };
        std::set<std::u16string> declared;
        std::set<std::u16string> ramps;    // declared as name = ramp(...): called like a function
        std::u16string lastDeclared;
        bool atStatementStart = true;
        bool assigned = false;           // an assignment was seen: a '|' after it is not a declaration
        bool inDeclaration = false;      // between the bars of | name = value(min, max), ... |
        bool expectDeclaredName = false;
        int parenDepth = 0;              // inside the limits of one declaration
        std::size_t i = 0;
        const std::size_t size = text.size();
        while (i < size) {
            const char16_t c = text[i];
            if (isSpace(c)) {
                ++i;
                continue;
            }
            if (c == u'#') {
                std::size_t end = i;
                while (end < size && text[end] != u'\n') {
                    ++end;
                }
                add(i, end - i, "comment");
                i = end;
                continue;
            }
            const bool startedStatement = atStatementStart;
            atStatementStart = false;
            if (startedStatement && !assigned && c == u'|') {
                inDeclaration = true;
                expectDeclaredName = true;
                parenDepth = 0;
                add(i, 1, "keyword");
                ++i;
                continue;
            }
            if (inDeclaration && c == u'|') {
                inDeclaration = false;
                expectDeclaredName = false;
                atStatementStart = true;   // another list may follow, until the first assignment
                add(i, 1, "keyword");
                ++i;
                continue;
            }
            if (startedStatement) {
                assigned = true;
            }
            if (c == u'"') {
                std::size_t end = i + 1;
                bool closed = false;
                while (end < size && text[end] != u'\n') {
                    if (text[end] == u'\\' && end + 1 < size && (text[end + 1] == u'"' || text[end + 1] == u'\\')) {
                        end += 2;
                        continue;
                    }
                    if (text[end] == u'"') {
                        closed = true;
                        ++end;
                        break;
                    }
                    ++end;
                }
                add(i, end - i, "string");
                if (!closed) {
                    add(i, end - i, "problem");
                }
                i = end;
                continue;
            }
            if (isDigit(c) || c == u'.') {
                std::size_t end = i;
                while (end < size && isDigit(text[end])) {
                    ++end;
                }
                if (end < size && text[end] == u'.') {
                    ++end;
                    while (end < size && isDigit(text[end])) {
                        ++end;
                    }
                }
                if (end < size && (text[end] == u'e' || text[end] == u'E')) {
                    std::size_t exponent = end + 1;
                    if (exponent < size && (text[exponent] == u'+' || text[exponent] == u'-')) {
                        ++exponent;
                    }
                    if (exponent < size && isDigit(text[exponent])) {
                        while (exponent < size && isDigit(text[exponent])) {
                            ++exponent;
                        }
                        end = exponent;
                    }
                }
                if (end == i + 1 && c == u'.') {
                    add(i, 1, "problem");   // a lone dot is not a number
                    i = end;
                    continue;
                }
                add(i, end - i, "number");
                if (end < size && isIdentifierStart(text[end])) {
                    std::size_t suffix = end;
                    while (suffix < size && isIdentifierPart(text[suffix])) {
                        ++suffix;
                    }
                    add(end, suffix - end, "problem");   // 1.5f: the language has no suffixes
                    end = suffix;
                }
                i = end;
                continue;
            }
            if (isIdentifierStart(c)) {
                std::size_t end = i + 1;
                while (end < size) {
                    if (isIdentifierPart(text[end])) {
                        ++end;
                    } else if (text[end] == u'.' && end + 1 < size && isIdentifierStart(text[end + 1]) && text[end + 1] != u'_') {
                        ++end;   // N.x, group.top: one name, the way the parser reads it
                    } else {
                        break;
                    }
                }
                const std::u16string word = text.substr(i, end - i);
                const char16_t after = nextSignificant(text, end);
                if (inDeclaration && expectDeclaredName && parenDepth == 0) {
                    expectDeclaredName = false;
                    declared.insert(word);
                    lastDeclared = word;
                    add(i, end - i, "constant");
                } else if (inDeclaration && parenDepth == 0 && word == u"ramp" && after == u'(') {
                    ramps.insert(lastDeclared);
                    add(i, end - i, "definition");
                } else if (after == u'(') {
                    add(i, end - i, "definition");
                    if (!isFunction(word) && ramps.count(word) == 0) {
                        add(i, end - i, "problem");   // unknown function
                    }
                } else if (word == u"a" || word == u"b" || word == u"c" || word == u"d" || word == u"sampleIndex" || declared.count(word) != 0) {
                    add(i, end - i, "constant");
                } else {
                    add(i, end - i, "identifier");
                }
                i = end;
                continue;
            }
            // Operators; a doubled one is a single token.
            const char16_t next = i + 1 < size ? text[i + 1] : 0;
            if ((c == u'=' || c == u'!' || c == u'<' || c == u'>') && next == u'=') {
                add(i, 2, "operator");
                i += 2;
                continue;
            }
            if ((c == u'&' && next == u'&') || (c == u'|' && next == u'|')) {
                add(i, 2, "operator");
                i += 2;
                continue;
            }
            if (c == u'=' || c == u'<' || c == u'>' || c == u'!' || c == u'?' || c == u':' || c == u'+' || c == u'-' || c == u'*' || c == u'/') {
                add(i, 1, "operator");
            } else if (c == u'(' || c == u')' || c == u',') {
                if (inDeclaration) {
                    if (c == u'(') {
                        ++parenDepth;
                    } else if (c == u')' && parenDepth > 0) {
                        --parenDepth;
                    } else if (c == u',' && parenDepth == 0) {
                        expectDeclaredName = true;   // the next name is another declaration
                    }
                }
                add(i, 1, "punctuation");
            } else if (c == u';') {
                add(i, 1, "punctuation");
                atStatementStart = true;
                expectDeclaredName = false;
            } else {
                add(i, 1, "problem");
            }
            ++i;
        }
        return ranges;
    }

    std::shared_ptr<const CodeLanguage> WrangleLanguage::instance() {
        static const std::shared_ptr<const CodeLanguage> language = std::make_shared<const WrangleLanguage>();
        return language;
    }

    newui::TextStyleSheet* WrangleLanguage::styleSheet(bool dark, const std::map<std::string, std::uint32_t>& colors) const {
        return pythonStyleSheet(dark, colors);   // the same style names, so the same colours and the user's overrides
    }

    std::vector<newui::text::TextStyleRange> WrangleLanguage::styleRanges(const std::u16string& text) const {
        return wrangleStyleRanges(text);
    }

}
