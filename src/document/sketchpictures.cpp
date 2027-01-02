#include "curvy/document/sketchdocument.h"

#include "curvy/document/imagenode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/pathediting.h"

#include <jitnodes/geo/topology.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <stdexcept>

namespace curvy {

    using jitnodes::NodeId;

    namespace {

        const ImageNode& asImage(const jitnodes::Node& node) {
            return static_cast<const ImageNode&>(node);
        }

        // The node's own, or for an embedded one that was missing the one that came into use since.
        PictureHandle shownBy(const ImageNode& node) {
            return node.picture() != nullptr || !node.file().empty() ? node.picture() : pictures::find(node.getString("picture"));
        }

    }

    NodeRef SketchDocument::imageNodeOf(const NodeRef& object) const {
        const ObjectNode* shape = hasNode(object) ? objecttree::asShapeObject(node(object)) : nullptr;
        if (shape != nullptr) {
            for (const NodeId id : shape->network().nodeIds()) {
                if (shape->network().node(id).typeName() == imageNodeType) {
                    return NodeRef(scopeOfSubnet(object), id);
                }
            }
        }
        return kNoNode;
    }

    std::vector<NodeRef> SketchDocument::images() {
        std::vector<NodeRef> found;
        const std::function<void(const NodeRef&)> walk = [&](const NodeRef& parent) {
            for (const NodeRef& item : itemsOf(parent)) {
                if (isImage(item)) {
                    found.push_back(item);
                } else if (objecttree::asContainer(node(item)) != nullptr) {
                    walk(item);
                }
            }
        };
        for (const NodeRef& layer : childrenOf()) {
            walk(layer);
        }
        for (const NodeRef& symbol : symbols()) {
            walk(symbol);
        }
        return found;
    }

    std::vector<NodeRef> SketchDocument::imagesAmong(const std::vector<NodeRef>& nodes) {
        std::vector<NodeRef> found;
        for (const NodeRef& each : nodes) {
            const NodeRef object = isImage(each) ? each : each.valid() ? itemOf(each) : kNoNode;
            if (object.valid() && isImage(object) && std::find(found.begin(), found.end(), object) == found.end()) {
                found.push_back(object);
            }
        }
        return found;
    }

    PictureHandle SketchDocument::pictureOf(const NodeRef& object) const {
        const NodeRef inner = imageNodeOf(object);
        return inner.valid() ? shownBy(asImage(node(inner))) : nullptr;
    }

    BLRect SketchDocument::placedPictureBox(const Picture& picture, const BLPoint& centre) const {
        const double room = 0.9, width = double(picture.width()), height = double(picture.height());
        const double fit = (std::min)({1.0, room * double(pageWidth()) / width, room * double(pageHeight()) / height});
        const double scale = std::isfinite(fit) && fit > 0.0 ? fit : 1.0;
        return BLRect(centre.x - width * scale * 0.5, centre.y - height * scale * 0.5, width * scale, height * scale);
    }

    NodeRef SketchDocument::addImage(const NodeRef& object, const PictureHandle& picture, const BLRect& box, const std::string& label,
                                     const std::string& description) {
        requireUnlocked();
        ObjectNode* owner = hasNode(object) ? objecttree::asContainer(node(object)) : nullptr;
        if (owner == nullptr) {
            throw std::runtime_error("an image goes into a layer or a group");
        }
        if (picture == nullptr) {
            throw std::runtime_error("there is no picture to add");
        }
        if (!std::isfinite(box.x) || !std::isfinite(box.y) || !std::isfinite(box.w) || !std::isfinite(box.h) || !(box.w > 0.0) || !(box.h > 0.0)) {
            throw std::runtime_error("an image's place is finite and its width and height are above 0");
        }
        std::string text = trimmedLabel(!label.empty() ? label : std::filesystem::u8path(picture->name()).stem().u8string());
        if (text.empty()) {
            text = "Image";
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        ObjectNode& holder = objecttree::addShapeObject(owner->network(), owner->mergeId(), identifierOf(text));
        if (text != holder.name()) {
            holder.addTag(std::string(labelTagKey) + ":" + text);
        }
        jitnodes::Network& chain = holder.network();
        const NodeId id = chain.addNode(imageNodeType, objecttree::geometryNameOf(holder));
        auto& inner = static_cast<ImageNode&>(chain.node(id));
        inner.setPicture(picture);
        inner.setFloat("x", float(box.x));
        inner.setFloat("y", float(box.y));
        inner.setFloat("width", float(box.w));
        inner.setFloat("height", float(box.h));
        chain.setDisplayNode(id);
        const NodeRef made(scopeOfSubnet(object), holder.id());
        commitGraphEdit(before, description);
        return made;
    }

    NodeRef SketchDocument::imageFromTrace(std::size_t index, const NodeRef& object) {
        requireUnlocked();
        if (index >= trace_.images().size()) {
            throw std::runtime_error("no such trace image");
        }
        if (trace_.locked()) {
            throw std::runtime_error("the trace layer is locked");
        }
        const TraceImage from = trace_.images()[index];
        std::string problem;
        const PictureHandle picture = pictures::embed(from.path, &problem);
        if (picture == nullptr) {
            throw std::runtime_error(problem);
        }
        BLRect box(from.x, from.y, from.width, from.height);
        // The trace layer shows a photo as it is stored, an image turns it as its EXIF orientation says: then the box turns about its middle.
        if (picture->width() != picture->height() && picture->width() == from.pixelHeight && picture->height() == from.pixelWidth) {
            box = BLRect(box.x + (box.w - box.h) * 0.5, box.y + (box.h - box.w) * 0.5, box.h, box.w);
        }
        const std::string description = "Trace Image to Image";
        const std::size_t mark = undoStack().depth();
        try {
            const NodeRef made = addImage(object, picture, box, std::string(), description);
            const jitnodes::Matrix2D parent = contentToDocument(object);
            if (parent.invertible()) {
                transformItems({made}, parent.inverse(), description);
            }
            removeTraceImage(index);
            undoStack().mergeSince(mark, description);
            return made;
        } catch (...) {
            undoStack().rollbackTo(mark);
            throw;
        }
    }

    void SketchDocument::setImagePicture(const std::vector<NodeRef>& objects, const PictureHandle& picture, const std::string& description) {
        requireUnlocked();
        if (picture == nullptr) {
            throw std::runtime_error("there is no picture to show");
        }
        std::vector<NodeRef> nodes;
        for (const NodeRef& object : objects) {
            const NodeRef inner = imageNodeOf(object);
            if (!inner.valid()) {
                throw std::runtime_error("that is not an image");
            }
            nodes.push_back(inner);
        }
        if (nodes.empty()) {
            return;
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        for (const NodeRef& inner : nodes) {
            auto& image = static_cast<ImageNode&>(node(inner));
            const PictureHandle was = shownBy(image);
            image.setPicture(picture);
            if (was == nullptr || double(was->width()) * picture->height() == double(was->height()) * picture->width()) {
                continue;
            }
            const auto value = [&](const char* name) { return double(networkOf(inner.scope).paramValueQuiet(inner.id, name)); };
            const double width = value("width"), height = value("height");
            const double across = double(picture->width()) / was->width(), down = double(picture->height()) / was->height();
            const double fit = 1.0 / (std::max)(across, down);
            writeGraphFloat(inner, "x", float(value("x") + width * (1.0 - across * fit) * 0.5));
            writeGraphFloat(inner, "y", float(value("y") + height * (1.0 - down * fit) * 0.5));
            writeGraphFloat(inner, "width", float(width * across * fit));
            writeGraphFloat(inner, "height", float(height * down * fit));
        }
        commitGraphEdit(before, description);
    }

    std::size_t SketchDocument::relinkImages(const std::string& was, const PictureHandle& picture) {
        std::vector<NodeRef> linked;
        for (const NodeRef& object : images()) {
            if (!was.empty() && asImage(node(imageNodeOf(object))).file() == was) {
                linked.push_back(object);
            }
        }
        setImagePicture(linked, picture, "Relink");
        return linked.size();
    }

    std::size_t SketchDocument::embedImages(const std::vector<NodeRef>& objects) {
        requireUnlocked();
        std::vector<std::pair<NodeRef, PictureHandle>> taken;
        for (const NodeRef& object : objects) {
            const PictureHandle picture = pictureOf(object);
            if (picture == nullptr || picture->path().empty()) {
                continue;
            }
            if (PictureHandle own = pictures::add(picture->bytes(), picture->name(), picture->width(), picture->height())) {
                taken.emplace_back(imageNodeOf(object), std::move(own));
            }
        }
        if (taken.empty()) {
            return 0;
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        for (const auto& [inner, picture] : taken) {
            static_cast<ImageNode&>(node(inner)).setPicture(picture);
        }
        commitGraphEdit(before, taken.size() == 1 ? "Embed Image" : "Embed " + std::to_string(taken.size()) + " Images");
        return taken.size();
    }

    std::string SketchDocument::missingPictureOf(const NodeRef& object) const {
        const NodeRef inner = imageNodeOf(object);
        if (!inner.valid() || shownBy(asImage(node(inner))) != nullptr) {
            return std::string();
        }
        const std::string& file = asImage(node(inner)).file();
        return file.empty() ? "an embedded picture" : file;
    }

    std::string SketchDocument::missingPictureHint(const NodeRef& ref) {
        const NodeRef object = ref.valid() ? itemOf(ref) : kNoNode;
        const std::string missing = object.valid() ? missingPictureOf(object) : std::string();
        return missing.empty() ? missing : "The picture of " + itemLabel(object) + " is missing: " + missing;
    }

    std::string SketchDocument::missingHint(const NodeRef& ref) {
        const std::string font = missingFontHint(ref);
        std::string found = font.empty() ? missingPictureHint(ref) : font;
        found = found.empty() ? pointEditHint(*this, ref) : found;
        return found.empty() ? meshHint(ref) : found;
    }

    std::string SketchDocument::meshHint(const NodeRef& ref) {
        const NodeRef shape = ref.valid() && hasNode(ref) ? pointsNodeOf(*this, ref) : kNoNode;
        try {
            const jitnodes::GeometryHandle made = shape.valid() ? cook(shape) : nullptr;
            if (made != nullptr && jitnodes::hasMeshes(*made)) {
                return itemLabel(ref) + " has a mesh: it shows as an outline here, and renders and exports leave it out";
            }
        } catch (const std::exception&) {
            return std::string();   // the node that fails says so itself
        }
        return std::string();
    }

    std::vector<std::string> SketchDocument::missingPictures() const {
        std::set<std::string> missing;
        forEachImageNode([&](const NodeRef& image) {
            const ImageNode& each = asImage(node(image));
            if (!each.file().empty() && each.picture() == nullptr) {
                missing.insert(each.file());
            }
        });
        return {missing.begin(), missing.end()};
    }

    void SketchDocument::setPictureStorage(PictureStorage storage) {
        if (storage != pictureStorage_) {
            pictureStorage_ = storage;
            markModified();
        }
    }

    std::string SketchDocument::pictureFolderOf(const std::string& path) {
        std::filesystem::path folder = std::filesystem::u8path(path);
        folder.replace_extension(".assets");
        return folder.u8string();
    }

    void SketchDocument::forEachImageNode(const std::function<void(const NodeRef& node)>& visit) const {
        const std::function<void(const jitnodes::Network&, std::uint32_t)> walk = [&](const jitnodes::Network& network, std::uint32_t scope) {
            for (const NodeId id : network.nodeIds()) {
                const jitnodes::Node& each = network.node(id);
                if (each.typeName() == imageNodeType) {
                    visit(NodeRef(scope, id));
                }
                if (const jitnodes::Network* inner = contentsOf(each)) {
                    walk(*inner, scopeOfSubnet(NodeRef(scope, id)));
                }
            }
        };
        walk(network(), 0);
    }

    std::map<std::string, PictureHandle> SketchDocument::embeddedPictures(const std::function<bool(const NodeRef& node)>& among) const {
        std::map<std::string, PictureHandle> found;
        forEachImageNode([&](const NodeRef& image) {
            const ImageNode& each = asImage(node(image));
            const std::string& key = each.getString("picture");
            if (each.file().empty() && !key.empty() && (among == nullptr || among(image))) {
                found[key] = shownBy(each);
            }
        });
        return found;
    }

    void SketchDocument::writePictureFolder(const std::string& path) const {
        const std::filesystem::path folder = std::filesystem::u8path(pictureFolderOf(path));
        for (const auto& [key, picture] : embeddedPictures()) {
            if (picture == nullptr) {
                continue;
            }
            std::filesystem::create_directories(folder);
            const std::filesystem::path file = folder / (key + "." + picture->extension());
            std::error_code problem;
            if (std::filesystem::file_size(file, problem) == picture->bytes().size() && !problem) {
                continue;   // the name is the hash of what is in it
            }
            std::filesystem::path temporary = file;
            temporary += ".tmp";
            {
                std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
                out.write(picture->bytes().data(), std::streamsize(picture->bytes().size()));
                out.flush();
                if (!out) {
                    out.close();
                    std::filesystem::remove(temporary, problem);
                    throw std::runtime_error("the pictures could not be written to " + folder.u8string());
                }
            }
            std::filesystem::rename(temporary, file);
        }
    }

}
