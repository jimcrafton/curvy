#include "curvy/ui/dialogs/paletteimagemodel.h"

#include <algorithm>
#include <filesystem>

namespace curvy {

    void PaletteImageModel::assign(const PaletteImageModel& other) {
        path_ = other.path_;
        image_ = other.image_;
        error_ = other.error_;
        count_ = other.count_;
        order_ = other.order_;
        merge_ = other.merge_;
        skip_ = other.skip_;
        name_ = other.name_;
        nameTyped_ = other.nameTyped_;
        found_ = other.found_;
        changed();
    }

    void PaletteImageModel::changed() {
        onChanged(*this);
    }

    bool PaletteImageModel::load(const std::string& path) {
        PaletteExtract::Image image;
        std::string problem;
        if (!PaletteExtract::load(path, image, &problem)) {
            error_ = problem;
            changed();
            return false;
        }
        path_ = path;
        image_ = std::move(image);
        if (!nameTyped_) {
            name_ = std::filesystem::u8path(path).stem().u8string();
        }
        recompute();
        return true;
    }

    std::string PaletteImageModel::fileName() const {
        return path_.empty() ? std::string() : std::filesystem::u8path(path_).filename().u8string();
    }

    void PaletteImageModel::setCount(int count) {
        count_ = std::clamp(count, kMinCount, kMaxCount);
        recompute();
    }

    void PaletteImageModel::setOrder(PaletteExtractOptions::Order order) {
        order_ = order;
        recompute();
    }

    void PaletteImageModel::setMergeNearDuplicates(bool merge) {
        merge_ = merge;
        recompute();
    }

    void PaletteImageModel::setIgnoreNearWhiteAndBlack(bool skip) {
        skip_ = skip;
        recompute();
    }

    void PaletteImageModel::setName(const std::string& name) {
        name_ = name;
        nameTyped_ = true;
        changed();
    }

    void PaletteImageModel::recompute() {
        found_.clear();
        if (image_.width > 0) {
            PaletteExtractOptions options;
            options.count = count_;
            options.order = order_;
            options.mergeNearDuplicates = merge_;
            options.ignoreNearWhiteAndBlack = skip_;
            found_ = PaletteExtract::fromImage(image_, options);
            error_ = found_.empty() ? "the image has no colours to take" : std::string();
        }
        changed();
    }

}
