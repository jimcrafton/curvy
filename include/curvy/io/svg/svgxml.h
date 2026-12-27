#pragma once

// The XML an SVG file is made of (ported from v1's sketchsvg.cpp, docs/io-plan.md IO-4a): elements, attributes and their text, and the
// simple <style> rules folded into each element's style="".

#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace curvy::svg {

    // One element. Its name has no namespace prefix (svg:rect is "rect"; the prefix is kept apart); attribute names are as written
    // (inkscape:label, xlink:href).
    // @reflect ignore=true
    struct XmlNode {
        std::string name;
        std::string prefix;
        std::map<std::string, std::string> attrs;
        std::vector<std::unique_ptr<XmlNode>> children;
        std::string text;   // its own character data (entities decoded, CDATA kept), not its children's
        std::vector<std::size_t> childAt;   // how much of `text` is before each child

        const std::string* attr(const std::string& key) const {
            auto found = attrs.find(key);
            return found == attrs.end() ? nullptr : &found->second;
        }
        // Its text and its children's, in order.
        std::string allText() const;
        // The first child called `name`, or null.
        const XmlNode* child(const std::string& name) const;
    };

    // The root element of `text`, or null when it is not well-formed (an element is not closed, an attribute has no quoted value).
    // Comments, processing instructions and the DOCTYPE are skipped.
    std::unique_ptr<XmlNode> parseXml(std::string_view text);

    // "&amp;" and the others, and numeric references (as UTF-8).
    std::string unescapeXml(std::string_view text);

    // Folds the rules of every <style> element under `root` that have a simple selector (tag, .class, #id, a mix of those, or a comma list)
    // into each matching element's style="", before the element's own declarations so those win. Returns how many selectors were skipped
    // (descendant, child, attribute and pseudo selectors, at-rules).
    std::size_t applyStyleRules(XmlNode& root);

}
