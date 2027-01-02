#pragma once

// Private to the export check (exportcheckdialog.cpp) and its tests: one run of the dialog. It lives in a header so the tests can drive it
// without showing a window.

#include "curvy/base/utf8.h"
#include "curvy/io/fileformat.h"
#include "curvy/ui/dialogs/exportcheckdialog.h"

#include <newui/controls.h>
#include <newui/dialogs.h>
#include <newui/models.h>
#include <newui/rootview.h>

#include <functional>
#include <string>

namespace curvy::exportcheckdialog {

    // @reflect ignore=true
    // @ui role=session: holds the export check's controls for one run of the modal dialog, on the stack beside it
    class Session {
    public:
        Session(newui::RootView& root, const std::string& format, const std::string& target, const DrawnPictures& pictures, int resolution)
            : root_(root), pictures_(pictures) {
            choice_.resolution = resolution;
            list_ = find<newui::ListView>("checkList");
            resolution_ = find<newui::TextField>("checkResolution");
            hint_ = find<newui::Label>("checkHint");
            show_ = find<newui::Button>("checkShow");
            export_ = find<newui::Button>("checkExport");
            cancel_ = find<newui::Button>("checkCancel");
            const std::size_t objects = pictures.objectCount();
            if (auto* title = find<newui::Label>("checkTitle")) {
                title->setText((objects == 0   ? std::string("The splats will be a picture")
                                : objects == 1 ? std::string("1 object will be a picture")
                                               : std::to_string(objects) + " objects will be pictures") +
                               " in " + target);
            }
            if (auto* why = find<newui::Label>("checkWhy")) {
                why->setText(format + " has nothing for what is listed here. It looks the same as a picture, but gets blurred when enlarged and cannot be "
                                      "edited as a shape.");
            }
            if (hint_ != nullptr) {
                hint_->setText(range());
            }
            if (resolution_ != nullptr) {
                resolution_->setText(utf8ToUtf16(std::to_string(resolution)));
            }
            if (list_ != nullptr) {
                auto* rows = new newui::StringListModel();
                for (const DrawnPictures::Entry& entry : pictures.entries()) {
                    rows->addItem(DrawnPictures::textOf(entry));
                }
                list_->setModel(rows);
                list_->setSelectedIndex(std::size_t(0));
            }
            follow();
        }

        // Hooks the controls; `closeWith` ends the dialog. Export closes it only when the resolution reads.
        void wire(const std::function<void(newui::DialogResult)>& closeWith) {
            if (list_ != nullptr) {
                list_->onSelectionChanged += [this](newui::ListView&) {
                    follow();
                    return newui::SyncReturn::Handled;
                };
            }
            if (export_ != nullptr) {
                export_->onClick += [this, closeWith](newui::Control&) {
                    if (accept()) {
                        closeWith(newui::DialogResult::Ok);
                    }
                    return newui::SyncReturn::Handled;
                };
            }
            if (show_ != nullptr) {
                show_->onClick += [this, closeWith](newui::Control&) {
                    if (canShow()) {
                        choice_.answer = Answer::Show;
                        choice_.shown = *list_->selectedIndex();
                        closeWith(newui::DialogResult::Ok);
                    }
                    return newui::SyncReturn::Handled;
                };
            }
            if (cancel_ != nullptr) {
                cancel_->onClick += [closeWith](newui::Control&) {
                    closeWith(newui::DialogResult::Cancel);
                    return newui::SyncReturn::Handled;
                };
            }
        }

        const Choice& choice() const { return choice_; }

    private:
        template <typename T>
        T* find(const char* name) const {
            return dynamic_cast<T*>(root_.findView(name));
        }

        static std::string range() {
            return "From " + std::to_string(Exporter::kLeastResolution) + " to " + std::to_string(Exporter::kMostResolution) + ".";
        }

        // Reads the resolution. False, with what is wrong said in the hint, when it cannot be used.
        bool accept() {
            const FormatOption number{"", "", "", OptionValue(0), {}};
            OptionValue value;
            if (resolution_ != nullptr) {
                const bool reads = parseOptionValue(number, utf16ToUtf8(resolution_->text()), value);
                const int given = reads ? std::get<int>(value) : 0;
                if (given < Exporter::kLeastResolution || given > Exporter::kMostResolution) {
                    if (hint_ != nullptr) {
                        hint_->setText("The pixels to the inch are a whole number. " + range());
                    }
                    return false;
                }
                choice_.resolution = given;
            }
            choice_.answer = Answer::Export;
            return true;
        }

        bool canShow() const {
            const std::optional<std::size_t> row = list_ != nullptr ? list_->selectedIndex() : std::nullopt;
            return row && *row < pictures_.entries().size() && !pictures_.entries()[*row].key.empty();
        }

        // The splats are of no one object.
        void follow() {
            if (show_ != nullptr) {
                show_->setEnabled(canShow());
            }
        }

        newui::RootView& root_;
        const DrawnPictures& pictures_;
        newui::ListView* list_ = nullptr;
        newui::TextField* resolution_ = nullptr;
        newui::Label* hint_ = nullptr;
        newui::Button* show_ = nullptr;
        newui::Button* export_ = nullptr;
        newui::Button* cancel_ = nullptr;
        Choice choice_;
    };

}
