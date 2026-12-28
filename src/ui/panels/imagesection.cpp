#include "curvy/ui/panels/imagesection.h"

#include <newui/bundle.h>

#include <cmath>
#include <exception>
#include <filesystem>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {

        template <typename T>
        T* need(SubView& root, const std::string& name) {
            T* found = dynamic_cast<T*>(root.findView(name));
            if (found == nullptr) {
                throw std::runtime_error("the image section has no view named \"" + name + "\"");
            }
            return found;
        }

        // The Image node's parameter and the undo step's name for each ImageSection::Value.
        const char* const kParams[] = {"opacity", "cropLeft", "cropTop", "cropRight", "cropBottom"};
        const char* const kSteps[] = {"Set Opacity", "Crop", "Crop", "Crop", "Crop"};

    }

    ImageSection::ImageSection(SketchDocument& document) : document_(document) {
        setName("nodePanelImageSection");
        View* loaded = Bundle::instance().loadView("nodePanelImage");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("Resources/nodePanelImage.newui did not load");
        }
        addChild(content_);
        file_ = need<Label>(*content_, "imageFile");
        store_ = need<Label>(*content_, "imageStore");
        missingRow_ = need<View>(*content_, "imageMissingRow");
        missing_ = need<Label>(*content_, "imageMissing");
        replace_ = need<Button>(*content_, "imageReplace");
        embed_ = need<Button>(*content_, "imageEmbed");
        relink_ = need<Button>(*content_, "imageRelink");
        smooth_ = need<SegmentedControl>(*content_, "imageSmooth");
        smooth_->setSegments({"Pixels", "Smooth"});
        connect(replace_->onClick, [this](Control&) {
            onReplaceRequested(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(embed_->onClick, [this](Control&) {
            onEmbedRequested(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(relink_->onClick, [this](Control&) {
            onRelinkRequested(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(smooth_->onSelectionChanged, [this](SegmentedControl& control) {
            if (!updating_) {
                setSmoothing(control.selectedIndex() == 1);
            }
            return SyncReturn(SyncReturn::Handled);
        });
        // A drag that starts on the thumb sends its mouse events to the thumb, not the slider, so both end it.
        const auto released = [this](View&, const Point&, std::uint32_t, std::uint32_t) {
            finishSlide();
            return SyncReturn(SyncReturn::Ignored);
        };
        for (std::size_t i = 0; i < kValues; ++i) {
            sliders_[i] = need<Slider>(*content_, "imageSlider" + std::to_string(i));
            values_[i] = need<Label>(*content_, "imageValue" + std::to_string(i));
            sliders_[i]->setRange(0.0f, 100.0f);
            connect(sliders_[i]->onValueChanged, [this, i](Slider& slider) {
                if (!updating_) {
                    slide(Value(i), double(slider.value()));
                }
                return SyncReturn(SyncReturn::Handled);
            });
            connect(sliders_[i]->onMouseUp, released);
            if (sliders_[i]->thumb() != nullptr) {
                connect(sliders_[i]->thumb()->onMouseUp, released);
            }
            connect(sliders_[i]->onKeyUp, [this](View&, std::uint32_t, int, int, std::uint32_t) {
                finishSlide();
                return SyncReturn(SyncReturn::Ignored);
            });
        }
        connect(onSizeChanged, [this](View&, const Size& size) {
            content_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            content_->updateLayout();
            return SyncReturn(SyncReturn::Ignored);
        });
        show(kNoNode);
    }

    void ImageSection::fitHeight() {
        float height = 0.0f;
        for (const SubView* row : content_->childViews()) {
            if (row->isVisible()) {
                height += row->desiredSize().height;
            }
        }
        setDesiredSize(Size(content_->desiredSize().width, height));
        content_->updateLayout();
    }

    void ImageSection::showValue(Value which, double percent) {
        values_[which]->setText(std::to_string(std::lround(percent)) + "%");
    }

    void ImageSection::show(const NodeRef& image) {
        if (slideBefore_ && !(image == image_)) {
            finishSlide();
        }
        image_ = image.valid() && document_.isImage(image) ? image : kNoNode;
        setVisible(image_.valid());
        if (!image_.valid()) {
            return;
        }
        const NodeRef inner = document_.imageNodeOf(image_);
        const PictureHandle picture = document_.pictureOf(image_);
        const std::string& linked = document_.node(inner).getString("file");
        const std::string missing = document_.missingPictureOf(image_);
        file_->setText(picture != nullptr ? picture->name() : linked.empty() ? std::string("none") : std::filesystem::u8path(linked).filename().u8string());
        const std::string size = picture != nullptr ? std::to_string(picture->width()) + " \xC3\x97 " + std::to_string(picture->height()) + ", " : std::string();
        store_->setText(size + (linked.empty() ? "embedded" : "linked"));
        embed_->setEnabled(!linked.empty() && picture != nullptr);
        missingRow_->setVisible(!missing.empty());
        missing_->setText(linked.empty() ? "The picture is missing" : "The file is missing");
        updating_ = true;
        const auto value = [&](const char* name) { return double(document_.networkOf(inner.scope).paramValueQuiet(inner.id, name)); };
        smooth_->setSelectedIndex(value("smoothing") >= 0.5 ? 1u : 0u);
        if (!slideBefore_) {   // a slider that moves is not set by what it sets
            for (std::size_t i = 0; i < kValues; ++i) {
                const double percent = value(kParams[i]) * 100.0;
                sliders_[i]->setValue(float(percent));
                showValue(Value(i), percent);
            }
        }
        updating_ = false;
        fitHeight();
    }

    void ImageSection::slide(Value which, double percent) {
        if (!image_.valid() || !document_.isImage(image_)) {
            return;
        }
        if (!slideBefore_) {
            slideBefore_ = document_.snapshotGraph();
        }
        slideName_ = kSteps[which];
        document_.setGraphFloatLive(document_.imageNodeOf(image_), kParams[which], float(percent / 100.0));
        showValue(which, percent);
    }

    void ImageSection::finishSlide() {
        if (!slideBefore_) {
            return;
        }
        const jitnodes::GraphSnapshot before = std::move(*slideBefore_);
        slideBefore_.reset();
        document_.commitGraphEdit(before, slideName_);
        show(image_);
        onEdited(*this);
    }

    void ImageSection::setSmoothing(bool on) {
        if (!image_.valid() || !document_.isImage(image_)) {
            return;
        }
        std::string refused;
        try {
            document_.setGraphFloats(document_.imageNodeOf(image_), {{"smoothing", on ? 1.0f : 0.0f}}, "Set Smoothing");
        } catch (const std::exception& problem) {
            refused = problem.what();
        }
        show(image_);
        if (refused.empty()) {
            onEdited(*this);
        } else {
            onRefused(*this, refused);
        }
    }

}
