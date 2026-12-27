#include "curvy/io/svg/svgxml.h"

#include <cctype>
#include <cstdlib>

namespace curvy::svg {

    namespace {

        bool space(char c) {
            return std::isspace(static_cast<unsigned char>(c)) != 0;
        }

        std::string trimmed(const std::string& text) {
            std::size_t first = 0, last = text.size();
            while (first < last && space(text[first])) {
                ++first;
            }
            while (last > first && space(text[last - 1])) {
                --last;
            }
            return text.substr(first, last - first);
        }

        void appendUtf8(std::string& out, unsigned long code) {
            if (code < 0x80) {
                out += char(code);
            } else if (code < 0x800) {
                out += char(0xC0 | (code >> 6));
                out += char(0x80 | (code & 0x3F));
            } else if (code < 0x10000) {
                out += char(0xE0 | (code >> 12));
                out += char(0x80 | ((code >> 6) & 0x3F));
                out += char(0x80 | (code & 0x3F));
            } else {
                out += char(0xF0 | (code >> 18));
                out += char(0x80 | ((code >> 12) & 0x3F));
                out += char(0x80 | ((code >> 6) & 0x3F));
                out += char(0x80 | (code & 0x3F));
            }
        }

        // Elements, attributes and text; comments, declarations and the DOCTYPE are skipped.
        class XmlParser {
        public:
            explicit XmlParser(std::string_view text) : s_(text) {}

            std::unique_ptr<XmlNode> parseDocument() {
                skipMisc();
                if (pos_ >= s_.size() || s_[pos_] != '<') {
                    return nullptr;
                }
                return parseElement(0);
            }

        private:
            bool startsWith(const char* prefix) const {
                const std::size_t length = std::char_traits<char>::length(prefix);
                return s_.compare(pos_, length, prefix) == 0;
            }

            void skipSpaces() {
                while (pos_ < s_.size() && space(s_[pos_])) {
                    ++pos_;
                }
            }

            void skipTo(const char* end) {
                const std::size_t found = s_.find(end, pos_);
                pos_ = found == std::string_view::npos ? s_.size() : found + std::char_traits<char>::length(end);
            }

            // Whitespace, comments, <?...?> and <!DOCTYPE ...> (with an internal [ ... ] subset) before the root element.
            void skipMisc() {
                for (;;) {
                    skipSpaces();
                    if (startsWith("<!--")) {
                        skipTo("-->");
                    } else if (startsWith("<?")) {
                        skipTo("?>");
                    } else if (startsWith("<!")) {
                        int depth = 0;
                        while (pos_ < s_.size()) {
                            const char c = s_[pos_++];
                            if (c == '[') {
                                ++depth;
                            } else if (c == ']') {
                                --depth;
                            } else if (c == '>' && depth <= 0) {
                                break;
                            }
                        }
                    } else if (pos_ < s_.size() && s_[pos_] != '<') {
                        ++pos_;   // a byte order mark or stray text before the root
                    } else {
                        return;
                    }
                }
            }

            static bool nameChar(char c) {
                return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == ':' || c == '.' ||
                       static_cast<unsigned char>(c) >= 0x80;
            }

            std::string readName() {
                std::string name;
                while (pos_ < s_.size() && nameChar(s_[pos_])) {
                    name += s_[pos_++];
                }
                return name;
            }

            std::unique_ptr<XmlNode> parseElement(int depth) {
                if (depth > 256) {
                    return nullptr;
                }
                ++pos_;   // '<'
                auto node = std::make_unique<XmlNode>();
                const std::string qualified = readName();
                if (qualified.empty()) {
                    return nullptr;
                }
                const std::size_t colon = qualified.find(':');
                if (colon != std::string::npos) {
                    node->prefix = qualified.substr(0, colon);
                    node->name = qualified.substr(colon + 1);
                } else {
                    node->name = qualified;
                }
                for (;;) {
                    skipSpaces();
                    if (pos_ >= s_.size()) {
                        return nullptr;
                    }
                    if (s_[pos_] == '/') {
                        if (pos_ + 1 < s_.size() && s_[pos_ + 1] == '>') {
                            pos_ += 2;
                            return node;
                        }
                        return nullptr;
                    }
                    if (s_[pos_] == '>') {
                        ++pos_;
                        break;
                    }
                    const std::string key = readName();
                    if (key.empty()) {
                        return nullptr;
                    }
                    skipSpaces();
                    if (pos_ >= s_.size() || s_[pos_] != '=') {
                        return nullptr;
                    }
                    ++pos_;
                    skipSpaces();
                    if (pos_ >= s_.size() || (s_[pos_] != '"' && s_[pos_] != '\'')) {
                        return nullptr;
                    }
                    const char quote = s_[pos_++];
                    const std::size_t end = s_.find(quote, pos_);
                    if (end == std::string_view::npos) {
                        return nullptr;
                    }
                    node->attrs[key] = unescapeXml(s_.substr(pos_, end - pos_));
                    pos_ = end + 1;
                }
                for (;;) {
                    const std::size_t lt = s_.find('<', pos_);
                    if (lt == std::string_view::npos) {
                        return nullptr;
                    }
                    node->text += unescapeXml(s_.substr(pos_, lt - pos_));
                    pos_ = lt;
                    if (startsWith("<![CDATA[")) {
                        const std::size_t end = s_.find("]]>", pos_ + 9);
                        if (end == std::string_view::npos) {
                            return nullptr;
                        }
                        node->text += std::string(s_.substr(pos_ + 9, end - pos_ - 9));
                        pos_ = end + 3;
                    } else if (startsWith("<!--")) {
                        skipTo("-->");
                    } else if (startsWith("<?")) {
                        skipTo("?>");
                    } else if (startsWith("</")) {
                        pos_ += 2;
                        const std::string closing = readName();
                        skipSpaces();
                        if (closing != qualified || pos_ >= s_.size() || s_[pos_] != '>') {
                            return nullptr;
                        }
                        ++pos_;
                        return node;
                    } else {
                        std::unique_ptr<XmlNode> child = parseElement(depth + 1);
                        if (!child) {
                            return nullptr;
                        }
                        node->childAt.push_back(node->text.size());
                        node->children.push_back(std::move(child));
                    }
                }
            }

            std::string_view s_;
            std::size_t pos_ = 0;
        };

        struct CssRule {
            std::string tag, id, cls;   // a simple selector; an empty part matches anything
            std::string body;
        };

        void collectCss(const XmlNode& node, std::string& out) {
            if (node.name == "style") {
                out += node.text;
                out += '\n';
            }
            for (const auto& child : node.children) {
                collectCss(*child, out);
            }
        }

        std::vector<CssRule> parseCss(std::string css, std::size_t& skipped) {
            for (std::size_t at = css.find("/*"); at != std::string::npos; at = css.find("/*")) {
                const std::size_t end = css.find("*/", at + 2);
                css.erase(at, end == std::string::npos ? std::string::npos : end + 2 - at);
            }
            std::vector<CssRule> rules;
            std::size_t pos = 0;
            while (pos < css.size()) {
                const std::size_t open = css.find('{', pos);
                if (open == std::string::npos) {
                    break;
                }
                const std::size_t close = css.find('}', open);
                if (close == std::string::npos) {
                    break;
                }
                const std::string selectors = css.substr(pos, open - pos);
                const std::string body = trimmed(css.substr(open + 1, close - open - 1));
                pos = close + 1;
                if (selectors.find('@') != std::string::npos) {
                    ++skipped;
                    continue;
                }
                std::size_t from = 0;
                while (from <= selectors.size()) {
                    std::size_t comma = selectors.find(',', from);
                    if (comma == std::string::npos) {
                        comma = selectors.size();
                    }
                    const std::string selector = trimmed(selectors.substr(from, comma - from));
                    from = comma + 1;
                    if (selector.empty()) {
                        continue;
                    }
                    if (selector.find_first_of(" >+~[:") != std::string::npos) {
                        ++skipped;
                        continue;
                    }
                    CssRule rule;
                    rule.body = body;
                    std::string* part = &rule.tag;
                    for (const char c : selector) {
                        if (c == '.') {
                            part = &rule.cls;
                        } else if (c == '#') {
                            part = &rule.id;
                        } else if (c != '*') {
                            *part += c;
                        }
                    }
                    rules.push_back(rule);
                }
            }
            return rules;
        }

        bool hasClass(const XmlNode& node, const std::string& wanted) {
            const std::string* list = node.attr("class");
            if (list == nullptr) {
                return false;
            }
            std::size_t at = 0;
            while (at < list->size()) {
                const std::size_t end = list->find_first_of(" \t\r\n", at);
                const std::size_t stop = end == std::string::npos ? list->size() : end;
                if (stop > at && list->compare(at, stop - at, wanted) == 0) {
                    return true;
                }
                at = stop + 1;
            }
            return false;
        }

        void applyRules(XmlNode& node, const std::vector<CssRule>& rules) {
            std::string css;
            const std::string* id = node.attr("id");
            for (const CssRule& rule : rules) {
                if ((rule.tag.empty() || rule.tag == node.name) && (rule.id.empty() || (id != nullptr && *id == rule.id)) &&
                    (rule.cls.empty() || hasClass(node, rule.cls))) {
                    css += rule.body + ";";
                }
            }
            if (!css.empty()) {
                if (const std::string* own = node.attr("style")) {
                    css += *own;
                }
                node.attrs["style"] = css;
            }
            for (auto& child : node.children) {
                applyRules(*child, rules);
            }
        }

    }

    std::string XmlNode::allText() const {
        std::string out;
        std::size_t done = 0;
        for (std::size_t i = 0; i < children.size(); ++i) {
            out += text.substr(done, childAt[i] - done) + children[i]->allText();
            done = childAt[i];
        }
        return out + text.substr(done);
    }

    const XmlNode* XmlNode::child(const std::string& wanted) const {
        for (const auto& entry : children) {
            if (entry->name == wanted) {
                return entry.get();
            }
        }
        return nullptr;
    }

    std::unique_ptr<XmlNode> parseXml(std::string_view text) {
        return XmlParser(text).parseDocument();
    }

    std::string unescapeXml(std::string_view text) {
        std::string out;
        out.reserve(text.size());
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] != '&') {
                out += text[i];
                continue;
            }
            const std::size_t end = text.find(';', i);
            if (end == std::string_view::npos || end - i > 10) {
                out += text[i];
                continue;
            }
            const std::string entity(text.substr(i + 1, end - i - 1));
            if (entity == "amp") {
                out += '&';
            } else if (entity == "lt") {
                out += '<';
            } else if (entity == "gt") {
                out += '>';
            } else if (entity == "quot") {
                out += '"';
            } else if (entity == "apos") {
                out += '\'';
            } else if (entity.size() > 1 && entity[0] == '#') {
                const bool hex = entity[1] == 'x' || entity[1] == 'X';
                const unsigned long code = std::strtoul(entity.c_str() + (hex ? 2 : 1), nullptr, hex ? 16 : 10);
                appendUtf8(out, code);
            } else {
                out += std::string(text.substr(i, end - i + 1));
            }
            i = end;
        }
        return out;
    }

    std::size_t applyStyleRules(XmlNode& root) {
        std::string css;
        collectCss(root, css);
        std::size_t skipped = 0;
        if (css.find('{') == std::string::npos) {
            return skipped;
        }
        const std::vector<CssRule> rules = parseCss(css, skipped);
        if (!rules.empty()) {
            applyRules(root, rules);
        }
        return skipped;
    }

}
