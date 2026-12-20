#include "curvy/document/sketchdocument.h"

#include <jitnodes/graph/network.h>
#include <jitnodes/graph/paramPath.h>
#include <jitnodes/graph/pathLinks.h>

#include <cctype>
#include <optional>
#include <stdexcept>
#include <string>

namespace curvy {

    namespace {

        const std::string kOpen = "ch(\"";
        const std::string kClose = "\")";

        std::string trimmed(const std::string& text) {
            std::size_t begin = 0;
            std::size_t end = text.size();
            while (begin < end && std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
                ++begin;
            }
            while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
                --end;
            }
            return text.substr(begin, end - begin);
        }

        // The absolute path a parameterReference text holds.
        std::optional<jitnodes::ParamPath> referencedPath(const std::string& text) {
            const std::string body = trimmed(text);
            if (body.size() <= kOpen.size() + kClose.size() || body.compare(0, kOpen.size(), kOpen) != 0 ||
                body.compare(body.size() - kClose.size(), kClose.size(), kClose) != 0) {
                return std::nullopt;
            }
            std::optional<jitnodes::ParamPath> path = jitnodes::parseParamPath(body.substr(kOpen.size(), body.size() - kOpen.size() - kClose.size()));
            if (!path || !path->absolute) {
                return std::nullopt;
            }
            return path;
        }

    }  // namespace

    std::string SketchDocument::parameterReference(const NodeRef& node, const std::string& param) const {
        if (!hasNode(node)) {
            throw std::runtime_error("the node is gone");
        }
        if (!this->node(node).hasFloat(param)) {
            throw std::runtime_error("'" + this->node(node).name() + "' has no number parameter '" + param + "'");
        }
        jitnodes::ParamPath path;
        path.absolute = true;
        path.nodes = jitnodes::nodeChain(networkOf(node.scope), node.id);
        path.param = param;
        return kOpen + jitnodes::paramPathText(path) + kClose;
    }

    bool SketchDocument::isParameterReference(const std::string& text) { return referencedPath(text).has_value(); }

    std::string SketchDocument::referenceFrom(const NodeRef& reader, const std::string& reference, bool absolute) {
        const std::optional<jitnodes::ParamPath> path = referencedPath(reference);
        if (!path) {
            throw std::runtime_error("that is no parameter reference: copy one with Copy reference");
        }
        if (!hasNode(reader)) {
            throw std::runtime_error("the node is gone");
        }
        const std::pair<jitnodes::Network*, jitnodes::NodeId> target = jitnodes::findChain(network(), path->nodes);
        if (target.first == nullptr || !target.first->node(target.second).hasFloat(path->param)) {
            throw std::runtime_error("the referenced parameter " + jitnodes::paramPathText(*path) + " is not in this document");
        }
        const jitnodes::NodeChain from = jitnodes::nodeChain(networkOf(reader.scope), reader.id);
        return kOpen + jitnodes::paramPathText(jitnodes::pathBetween(from, path->nodes, path->param, absolute)) + kClose;
    }

    std::string SketchDocument::pasteReference(const NodeRef& reader, const std::string& param, const std::string& reference, bool absolute) {
        if (!hasNode(reader) || !node(reader).hasFloat(param)) {
            return "there is no number parameter to paste the reference into";
        }
        std::string expression;
        try {
            expression = referenceFrom(reader, reference, absolute);
        } catch (const std::runtime_error& problem) {
            return problem.what();
        }
        if (referenceFrom(reader, reference, true) == parameterReference(reader, param)) {
            return "a parameter cannot read itself";
        }
        const std::size_t mark = undoStack().depth();
        const std::string refused = setGraphExpression(reader, param, expression);
        if (!refused.empty()) {
            return refused;
        }
        if (undoStack().depth() > mark) {
            undoStack().mergeSince(mark, "Paste Reference");
        }
        return {};
    }

}
