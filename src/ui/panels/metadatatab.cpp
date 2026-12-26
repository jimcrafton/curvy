#include "curvy/ui/panels/metadatatab.h"

#include "curvy/base/geocoordinates.h"
#include "curvy/base/utf8.h"

#include <newui/bundle.h>
#include <newui/models.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr float kRowHeight = 26.0f;
        constexpr float kRowGap = 4.0f;
        constexpr float kCaption = 76.0f;
        constexpr float kGap = 6.0f;
        constexpr float kRemove = 26.0f;
        constexpr float kPad = 8.0f;

        const char* const kTextFields[] = {"metaTitle", "metaAuthors", "metaDescription", "metaKeywords", "metaCopyright", "metaLicence",
                                           "metaCoordinates", "metaAltitude", "metaPlace"};
        const char* const kTypeNames[] = {"Text", "Number", "Date", "Colour"};

        std::string trimmed(const std::string& text) {
            const auto begin = text.find_first_not_of(" \t\r\n");
            if (begin == std::string::npos) {
                return std::string();
            }
            const auto end = text.find_last_not_of(" \t\r\n");
            return text.substr(begin, end - begin + 1);
        }

        std::vector<std::string> commaList(const std::string& text) {
            std::vector<std::string> items;
            std::size_t start = 0;
            while (start <= text.size()) {
                const std::size_t comma = text.find(',', start);
                const std::string item = trimmed(text.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
                if (!item.empty()) {
                    items.push_back(item);
                }
                if (comma == std::string::npos) {
                    break;
                }
                start = comma + 1;
            }
            return items;
        }

        std::string joined(const std::vector<std::string>& items) {
            std::string text;
            for (const std::string& item : items) {
                text += (text.empty() ? "" : ", ") + item;
            }
            return text;
        }

        // "2026-12-20T14:05:33Z" as "2026-12-20 14:05 UTC"; a date alone as it is.
        std::string shownDate(const std::string& iso) {
            if (iso.empty()) {
                return "not saved yet";
            }
            if (iso.size() >= 16 && iso[10] == 'T') {
                return iso.substr(0, 10) + " " + iso.substr(11, 5) + " UTC";
            }
            return iso;
        }

        std::string typeProblem(MetadataFieldType type) {
            switch (type) {
                case MetadataFieldType::Number:
                    return "needs a number";
                case MetadataFieldType::Date:
                    return "needs a date such as 2026-12-20";
                case MetadataFieldType::Color:
                    return "needs a colour such as #ff8800";
                case MetadataFieldType::Text:
                    break;
            }
            return "cannot be read";
        }

        std::string altitudeText(const std::optional<double>& altitude) {
            if (!altitude) {
                return std::string();
            }
            char text[32];
            std::snprintf(text, sizeof text, "%g", *altitude);
            return text;
        }
    }

    MetadataTab::MetadataTab(SketchDocument& document) : document_(document) {
        setName("metadataTab");
        setVisible(true);
        View* loaded = Bundle::instance().loadView("documentMetadata");
        root_ = dynamic_cast<SubView*>(loaded);
        if (root_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("MetadataTab: Resources/documentMetadata.newui did not load");
        }
        root_->setVisible(true);
        scroll_ = new ScrollView();
        scroll_->setName("metadataScroll");
        addChild(scroll_);
        scroll_->addChild(root_);
        form_ = dynamic_cast<SubView*>(root_->findView("metadataForm"));
        customArea_ = dynamic_cast<SubView*>(root_->findView("metaCustomRows"));
        if (form_ == nullptr || customArea_ == nullptr) {
            throw std::runtime_error("MetadataTab: Resources/documentMetadata.newui has no metadataForm or metaCustomRows");
        }
        customArea_->setLayout(nullptr);   // its rows are made and placed in code
        for (SubView* sample : std::vector<SubView*>(customArea_->childViews())) {
            sample->free();
        }
        newType_ = dynamic_cast<DropDownList*>(root_->findView("metaNewType"));
        if (newType_ != nullptr) {
            auto* types = new StringListModel();
            for (const char* name : kTypeNames) {
                types->addItem(name);
            }
            newType_->setModel(types);
            newType_->setSelectedIndex(std::size_t(0));
        }
        for (const char* name : kTextFields) {
            wireField(name);
        }
        if (auto* add = dynamic_cast<Button*>(root_->findView("metaAddField"))) {
            connect(add->onClick, [this](Control&) {
                addField();
                return SyncReturn::Handled;
            });
        }
        if (auto* newValue = dynamic_cast<TextField*>(root_->findView("metaNewValue"))) {
            connect(newValue->onReturnPressed, [this](TextField&) {
                addField();
                return SyncReturn::Handled;
            });
        }
        if (auto* clear = dynamic_cast<Button*>(root_->findView("metaClearLocation"))) {
            connect(clear->onClick, [this](Control&) {
                clearLocation();
                return SyncReturn::Handled;
            });
        }
        connect(document_.onMetadataChanged, [this](SketchDocument&) {
            refresh();
            return SyncReturn::Handled;
        });
        refresh();
    }

    void MetadataTab::wireField(const char* name) {
        View* view = root_->findView(name);
        if (view == nullptr) {
            return;
        }
        const std::string key = name;
        if (auto* field = dynamic_cast<TextField*>(view)) {
            connect(field->onReturnPressed, [this, key](TextField&) {
                commit(key);
                return SyncReturn::Handled;
            });
        }
        connect(view->onLostFocus, [this, key](View&) {
            commit(key);
            return SyncReturn::Handled;
        });
    }

    std::string MetadataTab::textOf(const std::string& name) const {
        View* view = root_->findView(name);
        if (auto* field = dynamic_cast<TextField*>(view)) {
            return utf16ToUtf8(field->text());
        }
        if (auto* area = dynamic_cast<TextControl*>(view)) {
            return utf16ToUtf8(area->text());
        }
        return std::string();
    }

    void MetadataTab::setText(const char* name, const std::string& text) {
        View* view = root_->findView(name);
        if (auto* field = dynamic_cast<TextField*>(view)) {
            if (utf16ToUtf8(field->text()) != text) {
                field->setText(utf8ToUtf16(text));
            }
        } else if (auto* area = dynamic_cast<TextControl*>(view)) {
            if (utf16ToUtf8(area->text()) != text) {
                area->setText(utf8ToUtf16(text));
            }
        } else if (auto* label = dynamic_cast<Label*>(view)) {
            label->setText(text);
        }
    }

    void MetadataTab::setNote(const char* name, const std::string& text) {
        if (auto* label = dynamic_cast<Label*>(root_->findView(name))) {
            label->setText(text);
        }
    }

    std::string MetadataTab::customNote() const {
        auto* label = dynamic_cast<Label*>(root_->findView("metaCustomNote"));
        return label != nullptr ? label->text() : std::string();
    }

    std::string MetadataTab::locationNote() const {
        auto* label = dynamic_cast<Label*>(root_->findView("metaLocationNote"));
        return label != nullptr ? label->text() : std::string();
    }

    void MetadataTab::refresh() {
        refreshing_ = true;
        const DocumentMetadata& meta = document_.metadata();
        setText("metaTitle", meta.title);
        setText("metaAuthors", joined(meta.authors));
        setText("metaDescription", meta.description);
        setText("metaKeywords", joined(meta.keywords));
        setText("metaCopyright", meta.copyright);
        setText("metaLicence", meta.licence);
        setText("metaCreated", shownDate(meta.created));
        setText("metaModified", shownDate(meta.modified));
        if (meta.location) {
            setText("metaCoordinates", coordinatesText(meta.location->latitude, meta.location->longitude));
            setText("metaAltitude", altitudeText(meta.location->altitude));
            setText("metaPlace", meta.location->placeName);
        } else {
            setText("metaCoordinates", "");
            setText("metaAltitude", "");
            setText("metaPlace", "");
        }
        const int version = document_.savedFormatVersion();
        setText("metaFormatVersion", version > 0 ? "version " + std::to_string(version) : "not saved yet");
        const std::string& app = document_.savedAppVersion();
        setText("metaSavedBy", !app.empty() ? "curvy " + app : version > 0 ? "not recorded" : "not saved yet");
        buildCustomRows();
        refreshing_ = false;
        if (width_ > 0.0f) {
            layoutFor(width_, height_);
        }
    }

    void MetadataTab::buildCustomRows() {
        // Rows are kept and hidden rather than freed: a row's remove button is still handling its click when the removal reads back here.
        const std::vector<MetadataField>& fields = document_.metadata().custom;
        for (std::size_t i = customRows_.size(); i < fields.size(); ++i) {
            CustomRow row;
            row.holder = new SubView();
            row.holder->setName("metaCustomRow" + std::to_string(i));
            row.holder->setVisible(true);
            customArea_->addChild(row.holder);
            row.name = new Label();
            row.name->setName("metaCustomName" + std::to_string(i));
            row.name->setTextAlignment(TextAlignment::Left);
            row.name->setTextRole("MutedText");
            row.holder->addChild(row.name);
            row.value = new TextField();
            row.value->setName("metaCustomValue" + std::to_string(i));
            row.holder->addChild(row.value);
            row.remove = new Button();
            row.remove->setName("metaCustomRemove" + std::to_string(i));
            row.remove->setText("x");
            row.holder->addChild(row.remove);
            const std::string key = "metaCustomValue" + std::to_string(i);
            connect(row.value->onReturnPressed, [this, key](TextField&) {
                commit(key);
                return SyncReturn::Handled;
            });
            connect(row.value->onLostFocus, [this, key](View&) {
                commit(key);
                return SyncReturn::Handled;
            });
            connect(row.remove->onClick, [this, i](Control&) {
                removeField(i);
                return SyncReturn::Handled;
            });
            customRows_.push_back(row);
        }
        for (std::size_t i = 0; i < customRows_.size(); ++i) {
            CustomRow& row = customRows_[i];
            const bool used = i < fields.size();
            for (View* view : std::initializer_list<View*>{row.holder, row.name, row.value, row.remove}) {
                view->setVisible(used);
            }
            if (used) {
                row.name->setText(fields[i].name);
                if (utf16ToUtf8(row.value->text()) != fields[i].value) {
                    row.value->setText(utf8ToUtf16(fields[i].value));
                }
            }
        }
        shownRows_ = fields.size();
        const float height = shownRows_ == 0 ? 0.0f : float(shownRows_) * (kRowHeight + kRowGap) - kRowGap;
        customArea_->setDesiredSize(Size((std::max)(customArea_->bounds().width(), 1.0f), height));
    }

    void MetadataTab::layoutCustomRows() {
        const float width = customArea_->bounds().width();
        float y = 0.0f;
        for (std::size_t i = 0; i < shownRows_; ++i) {
            CustomRow& row = customRows_[i];
            row.holder->setBounds(Rect(0.0f, y, width, kRowHeight));
            row.name->setBounds(Rect(0.0f, 4.0f, kCaption, 17.0f));
            const float valueWidth = (std::max)(20.0f, width - kCaption - 2.0f * kGap - kRemove);
            row.value->setBounds(Rect(kCaption + kGap, 1.0f, valueWidth, kRowHeight - 2.0f));
            row.remove->setBounds(Rect(width - kRemove, 0.0f, kRemove, kRowHeight));
            y += kRowHeight + kRowGap;
        }
    }

    void MetadataTab::measure() {
        float bottom = 0.0f;
        for (View* child : form_->childViews()) {
            if (child->isVisible()) {
                bottom = (std::max)(bottom, child->bounds().bottom());
            }
        }
        contentHeight_ = std::ceil(form_->bounds().top() + bottom + kPad);
    }

    void MetadataTab::layoutFor(float width, float height) {
        width_ = width;
        height_ = height;
        const float before = contentHeight_;
        setBounds(Rect(0.0f, 0.0f, width, height));
        scroll_->setBounds(Rect(0.0f, 0.0f, width, height));
        root_->setBounds(Rect(0.0f, 0.0f, width, 4000.0f));   // tall enough for every row, then cut to what they take
        root_->updateLayout();
        measure();
        root_->setBounds(Rect(0.0f, 0.0f, width, (std::max)(contentHeight_, height)));
        root_->updateLayout();
        layoutCustomRows();
        scroll_->setContentSize(Size(width, (std::max)(contentHeight_, height)));
        if (contentHeight_ != before) {
            onContentHeightChanged.syncCall(*this);
        }
    }

    void MetadataTab::commit(const std::string& fieldName) {
        if (refreshing_) {
            return;
        }
        const std::string text = textOf(fieldName);
        const DocumentMetadata& meta = document_.metadata();
        using Text = SketchDocument::MetadataText;
        if (fieldName == "metaTitle") {
            document_.setMetadataText(Text::Title, text);
        } else if (fieldName == "metaDescription") {
            document_.setMetadataText(Text::Description, text);
        } else if (fieldName == "metaCopyright") {
            document_.setMetadataText(Text::Copyright, text);
        } else if (fieldName == "metaLicence") {
            document_.setMetadataText(Text::Licence, text);
        } else if (fieldName == "metaAuthors") {
            document_.setAuthors(commaList(text));
        } else if (fieldName == "metaKeywords") {
            document_.setKeywords(commaList(text));
        } else if (fieldName == "metaCoordinates") {
            const std::string typed = trimmed(text);
            if (meta.location && typed == coordinatesText(meta.location->latitude, meta.location->longitude)) {
                return;   // the field as it was shown: reading it back would round the stored values
            }
            if (typed.empty()) {
                setNote("metaLocationNote", "");
                document_.setLocation(std::nullopt);
            } else if (const std::optional<GeoCoordinates> read = parseCoordinates(typed)) {
                GeoLocation location = meta.location.value_or(GeoLocation());
                location.latitude = read->latitude;
                location.longitude = read->longitude;
                setNote("metaLocationNote", "");
                document_.setLocation(location);
            } else {
                setNote("metaLocationNote", "Could not read those coordinates: try 48.8584, 2.2945, 48\xC2\xB0" "51'30\"N 2\xC2\xB0" "17'40\"E or a map link");
                return;
            }
        } else if (fieldName == "metaAltitude" || fieldName == "metaPlace") {
            const std::string typed = trimmed(text);
            if (!meta.location) {
                if (!typed.empty()) {
                    setNote("metaLocationNote", "Give the coordinates first");
                }
                return;
            }
            GeoLocation location = *meta.location;
            if (fieldName == "metaAltitude" && typed == altitudeText(location.altitude)) {
                return;
            }
            if (fieldName == "metaPlace") {
                location.placeName = typed;
            } else if (typed.empty()) {
                location.altitude.reset();
            } else {
                char* end = nullptr;
                const double metres = std::strtod(typed.c_str(), &end);
                if (end == typed.c_str() || *end != '\0' || !std::isfinite(metres)) {
                    setNote("metaLocationNote", "Altitude needs a number of metres");
                    return;
                }
                location.altitude = metres;
            }
            setNote("metaLocationNote", "");
            document_.setLocation(location);
        } else if (fieldName.rfind("metaCustomValue", 0) == 0) {
            const std::size_t row = std::size_t(std::strtoul(fieldName.c_str() + 15, nullptr, 10));
            if (row >= meta.custom.size()) {
                return;
            }
            const MetadataField field = meta.custom[row];
            try {
                document_.setCustomField(field.name, field.type, text);
                setNote("metaCustomNote", "");
            } catch (const std::invalid_argument&) {
                setNote("metaCustomNote", field.name + ": " + typeProblem(field.type));
            }
        }
    }

    void MetadataTab::addField() {
        const std::string name = trimmed(textOf("metaNewName"));
        const std::string value = textOf("metaNewValue");
        const auto type = MetadataFieldType(newType_ != nullptr ? newType_->selectedIndex().value_or(0) : 0);
        if (name.empty()) {
            setNote("metaCustomNote", "Give the new field a name");
            return;
        }
        if (document_.metadata().field(name) != nullptr) {
            setNote("metaCustomNote", "There is already a field called " + name);
            return;
        }
        try {
            document_.setCustomField(name, type, value);
        } catch (const std::invalid_argument&) {
            setNote("metaCustomNote", name + ": " + typeProblem(type));
            return;
        }
        setNote("metaCustomNote", "");
        refreshing_ = true;
        setText("metaNewName", "");
        setText("metaNewValue", "");
        refreshing_ = false;
    }

    void MetadataTab::removeField(std::size_t row) {
        const std::vector<MetadataField>& custom = document_.metadata().custom;
        if (row < custom.size()) {
            setNote("metaCustomNote", "");
            document_.removeCustomField(custom[row].name);
        }
    }

    void MetadataTab::clearLocation() {
        setNote("metaLocationNote", "");
        document_.setLocation(std::nullopt);
    }

}
