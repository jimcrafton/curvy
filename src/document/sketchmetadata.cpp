#include "curvy/document/sketchdocument.h"

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace curvy {

    namespace {

        std::vector<std::string> withoutEmpty(const std::vector<std::string>& names) {
            std::vector<std::string> out;
            for (const std::string& name : names) {
                if (name.find_first_not_of(" \t\r\n") != std::string::npos) {
                    out.push_back(name);
                }
            }
            return out;
        }

    }

    void SketchDocument::editMetadata(const std::string& description, const DocumentMetadata& after) {
        requireUnlocked();
        DocumentMetadata target = after;
        target.created = metadata_.created;
        target.modified = metadata_.modified;
        if (target == metadata_) {
            return;
        }
        const auto apply = [this](const DocumentMetadata& value) {
            const std::string created = metadata_.created, modified = metadata_.modified;
            metadata_ = value;
            metadata_.created = created;
            metadata_.modified = modified;
            changed();
            onMetadataChanged(*this);
        };
        const auto before = std::make_shared<const DocumentMetadata>(metadata_);
        const auto next = std::make_shared<const DocumentMetadata>(target);
        undoStack_.push({description, [apply, next]() { apply(*next); }, [apply, before]() { apply(*before); }});
    }

    void SketchDocument::setMetadataText(MetadataText field, const std::string& value) {
        DocumentMetadata after = metadata_;
        switch (field) {
            case MetadataText::Title:
                after.title = value;
                editMetadata("Change Title", after);
                return;
            case MetadataText::Description:
                after.description = value;
                editMetadata("Change Description", after);
                return;
            case MetadataText::Copyright:
                after.copyright = value;
                editMetadata("Change Copyright", after);
                return;
            case MetadataText::Licence:
                after.licence = value;
                editMetadata("Change Licence", after);
                return;
        }
    }

    void SketchDocument::setAuthors(const std::vector<std::string>& authors) {
        DocumentMetadata after = metadata_;
        after.authors = withoutEmpty(authors);
        editMetadata("Change Authors", after);
    }

    void SketchDocument::setKeywords(const std::vector<std::string>& keywords) {
        DocumentMetadata after = metadata_;
        after.keywords = withoutEmpty(keywords);
        editMetadata("Change Keywords", after);
    }

    void SketchDocument::setCustomField(const std::string& name, MetadataFieldType type, const std::string& value) {
        if (name.find_first_not_of(" \t\r\n") == std::string::npos) {
            throw std::invalid_argument("a custom field needs a name");
        }
        const std::optional<std::string> stored = normalisedFieldValue(type, value);
        if (!stored) {
            throw std::invalid_argument("\"" + value + "\" is not a " + fieldTypeName(type) + " value");
        }
        DocumentMetadata after = metadata_;
        const MetadataField field{name, type, *stored};
        const auto existing = std::find_if(after.custom.begin(), after.custom.end(), [&](const MetadataField& entry) { return entry.name == name; });
        if (existing != after.custom.end()) {
            *existing = field;
        } else {
            after.custom.push_back(field);
        }
        editMetadata("Change Field " + name, after);
    }

    void SketchDocument::removeCustomField(const std::string& name) {
        DocumentMetadata after = metadata_;
        const auto existing = std::find_if(after.custom.begin(), after.custom.end(), [&](const MetadataField& entry) { return entry.name == name; });
        if (existing == after.custom.end()) {
            throw std::invalid_argument("there is no custom field \"" + name + "\"");
        }
        after.custom.erase(existing);
        editMetadata("Remove Field " + name, after);
    }

    void SketchDocument::setLocation(const std::optional<GeoLocation>& location) {
        if (location) {
            const std::string problem = locationProblem(*location);
            if (!problem.empty()) {
                throw std::invalid_argument(problem);
            }
        }
        DocumentMetadata after = metadata_;
        after.location = location;
        editMetadata(location ? "Change Location" : "Clear Location", after);
    }

    void SketchDocument::installMetadata(const DocumentMetadata& metadata) {
        requireUnlocked();
        DocumentMetadata clean = metadata;
        clean.authors = withoutEmpty(metadata.authors);
        clean.keywords = withoutEmpty(metadata.keywords);
        if (clean.location && !locationProblem(*clean.location).empty()) {
            clean.location.reset();
        }
        if (clean == metadata_) {
            return;
        }
        metadata_ = clean;
        changed();
        onMetadataChanged(*this);
    }

    bool SketchDocument::save(const std::string& path) {
        stampingSave_ = true;
        const bool ok = newui::Document::save(path);
        stampingSave_ = false;
        return ok;
    }

}
