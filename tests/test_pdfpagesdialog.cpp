#include "curvy/ui/dialogs/pdfpagesdialogsession.h"

#include "testsupport.h"

#include <newui/bundle.h>

#include <memory>
#include <string>
#include <vector>

// EX-16: the page dialog asked before a file with several pages is read (Resources/pdfpagesdialog.newui), driven without showing it.

using curvy::pdfpagesdialog::Mode;
using curvy::pdfpagesdialog::pagesFor;
using curvy::pdfpagesdialog::Session;
using Pages = std::vector<int>;

namespace {

    class PdfPagesDialogTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            dialog_.setName("pdfpagesdialog");
            ASSERT_TRUE(newui::Bundle::instance().loadDialog(dialog_));
            dialog_.rootView().updateLayout();
            session_ = std::make_unique<Session>(dialog_.rootView(), "sample.pdf", 20);
            session_->wire([this](newui::DialogResult result) { result_ = result; });
        }

        void TearDown() override {
            session_.reset();
            WorkspaceTest::TearDown();
        }

        template <typename T>
        T& find(const char* name) {
            T* found = dynamic_cast<T*>(dialog_.rootView().findView(name));
            if (found == nullptr) {
                throw std::runtime_error(std::string("the dialog has no ") + name);
            }
            return *found;
        }
        void click(const char* name) {
            newui::Button& button = find<newui::Button>(name);
            button.onClick(button);
        }

        newui::Dialog dialog_;
        std::unique_ptr<Session> session_;
        newui::DialogResult result_ = newui::DialogResult::None;
    };

}

TEST(PdfPages, AChoiceBecomesPageNumbersOrSaysWhyNot) {
    Pages pages{9};
    std::string problem;
    EXPECT_TRUE(pagesFor(Mode::all, "junk", 20, pages, problem));
    EXPECT_EQ(Pages(), pages);
    EXPECT_TRUE(pagesFor(Mode::first, " 3 ", 20, pages, problem));
    EXPECT_EQ(Pages({1, 2, 3}), pages);
    EXPECT_TRUE(pagesFor(Mode::listed, "9, 2-4, 3", 20, pages, problem));
    EXPECT_EQ(Pages({2, 3, 4, 9}), pages);

    for (const char* text : {"", "abc", "1-3"}) {
        EXPECT_FALSE(pagesFor(Mode::first, text, 20, pages, problem)) << text;
        EXPECT_EQ("Enter how many pages to import, for example 5.", problem) << text;
    }
    for (const char* text : {"0", "21", "2 3"}) {
        EXPECT_FALSE(pagesFor(Mode::first, text, 20, pages, problem)) << text;
        EXPECT_EQ("The file has 20 pages; enter a number from 1 to 20.", problem) << text;
    }
    for (const char* text : {"", "21", "2-", "x"}) {
        EXPECT_FALSE(pagesFor(Mode::listed, text, 20, pages, problem)) << text;
        EXPECT_FALSE(problem.empty()) << text;
    }
    EXPECT_EQ(Pages({2, 3, 4, 9}), pages) << "a refused choice leaves the pages alone";
}

TEST_F(PdfPagesDialogTest, ItOpensOnAllPagesWithTheFieldOff) {
    EXPECT_EQ("sample.pdf", find<newui::Label>("pagesFileLabel").text());
    EXPECT_EQ("20", find<newui::Label>("pagesCountLabel").text());
    EXPECT_FALSE(find<newui::TextField>("pagesValueField").isEnabled());
    click("pagesImportButton");
    EXPECT_EQ(newui::DialogResult::Ok, result_);
    EXPECT_EQ(Pages(), session_->pages());
}

TEST_F(PdfPagesDialogTest, TheFieldFollowsTheChoiceAndABadListKeepsItOpen) {
    find<newui::DropDownList>("pagesModeCombo").setSelectedIndex(std::size_t(2));
    newui::TextField& field = find<newui::TextField>("pagesValueField");
    EXPECT_TRUE(field.isEnabled());
    EXPECT_EQ("Pages", find<newui::Label>("pagesValueCaption").text());
    field.setText(L"99");
    click("pagesImportButton");
    EXPECT_EQ(newui::DialogResult::None, result_);
    EXPECT_NE(std::string::npos, find<newui::Label>("pagesHint").text().find("page 99"));

    field.setText(L"2, 7-8");
    click("pagesImportButton");
    EXPECT_EQ(newui::DialogResult::Ok, result_);
    EXPECT_EQ(Pages({2, 7, 8}), session_->pages());

    find<newui::DropDownList>("pagesModeCombo").setSelectedIndex(std::size_t(1));
    EXPECT_EQ(L"1", field.text()) << "a list is not a number of pages";
    EXPECT_EQ("Number of pages", find<newui::Label>("pagesValueCaption").text());
    click("pagesCancelButton");
    EXPECT_EQ(newui::DialogResult::Cancel, result_);
}
