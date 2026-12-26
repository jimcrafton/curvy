#pragma once

// Private to the page dialog (pdfpagesdialog.cpp) and its tests: one run of the dialog. It lives in a header so the tests can drive it
// without showing a window.

#include "curvy/base/utf8.h"
#include "curvy/ui/dialogs/pdfpagesdialog.h"

#include <newui/controls.h>
#include <newui/dialogs.h>
#include <newui/models.h>
#include <newui/rootview.h>

#include <functional>
#include <string>
#include <vector>

namespace curvy::pdfpagesdialog {

    // @reflect ignore=true
    // @ui role=session: holds the page dialog's controls for one run of the modal dialog, on the stack beside it
    class Session {
    public:
        Session(newui::RootView& root, const std::string& fileName, std::size_t pageCount) : root_(root), pageCount_(pageCount) {
            mode_ = find<newui::DropDownList>("pagesModeCombo");
            value_ = find<newui::TextField>("pagesValueField");
            caption_ = find<newui::Label>("pagesValueCaption");
            hint_ = find<newui::Label>("pagesHint");
            import_ = find<newui::Button>("pagesImportButton");
            cancel_ = find<newui::Button>("pagesCancelButton");
            if (auto* name = find<newui::Label>("pagesFileLabel")) {
                name->setText(fileName);
            }
            if (auto* count = find<newui::Label>("pagesCountLabel")) {
                count->setText(std::to_string(pageCount));
            }
            if (mode_ != nullptr) {
                auto* items = new newui::StringListModel();
                for (const char* item : {"All pages", "First pages", "Specific pages"}) {
                    items->addItem(item);
                }
                mode_->setModel(items);
                mode_->setSelectedIndex(std::size_t(0));
            }
            follow();
        }

        // Hooks the controls; `closeWith` ends the dialog. Import closes it only when the field reads.
        void wire(const std::function<void(newui::DialogResult)>& closeWith) {
            if (mode_ != nullptr) {
                mode_->onSelectionChanged += [this](newui::DropDownList&) {
                    follow();
                    return newui::SyncReturn::Handled;
                };
            }
            if (import_ != nullptr) {
                import_->onClick += [this, closeWith](newui::Control&) {
                    if (accept()) {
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

        Mode mode() const {
            const std::size_t index = mode_ != nullptr ? mode_->selectedIndex().value_or(0) : 0;
            return index == 1 ? Mode::first : index == 2 ? Mode::listed : Mode::all;
        }

        // The page numbers chosen, empty for all pages; valid once accept() returned true.
        const std::vector<int>& pages() const { return pages_; }

        // Reads the choice into pages(). False, with what is wrong said in the hint, when the field cannot be used.
        bool accept() {
            std::string problem;
            if (pagesFor(mode(), value_ != nullptr ? utf16ToUtf8(value_->text()) : std::string(), pageCount_, pages_, problem)) {
                return true;
            }
            if (hint_ != nullptr) {
                hint_->setText(problem);
            }
            return false;
        }

    private:
        template <typename T>
        T* find(const char* name) const {
            return dynamic_cast<T*>(root_.findView(name));
        }

        // The caption, the field and the hint say what the chosen mode asks for.
        void follow() {
            const Mode chosen = mode();
            if (caption_ != nullptr) {
                caption_->setText(chosen == Mode::listed ? "Pages" : "Number of pages");
            }
            if (value_ != nullptr) {
                value_->setEnabled(chosen != Mode::all);
                if (chosen == Mode::first && utf16ToUtf8(value_->text()).find_first_not_of("0123456789") != std::string::npos) {
                    value_->setText(u"1");
                }
            }
            if (hint_ != nullptr) {
                hint_->setText(chosen == Mode::all     ? "Every page of the file becomes a layer."
                               : chosen == Mode::first ? "The first pages of the file, from page 1."
                                                       : "List page numbers and ranges: 1,5,10 or 2-4,9.");
            }
        }

        newui::RootView& root_;
        std::size_t pageCount_;
        newui::DropDownList* mode_ = nullptr;
        newui::TextField* value_ = nullptr;
        newui::Label* caption_ = nullptr;
        newui::Label* hint_ = nullptr;
        newui::Button* import_ = nullptr;
        newui::Button* cancel_ = nullptr;
        std::vector<int> pages_;
    };

}
