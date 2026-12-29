#include "curvy/io/svg/svgformat.h"
#include "curvy/ui/dialogs/exportoptionsdialogsession.h"

#include "testsupport.h"

#include <newui/bundle.h>

// IO-2: the export options dialog, one for every format, a row per FormatOption (Resources/exportOptions.newui), driven without showing it.

using curvy::FormatOption;
using curvy::FormatOptions;
using curvy::exportoptionsdialog::Session;

namespace {

    class ExportOptionsDialogTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            dialog_.setName("exportOptions");
            ASSERT_TRUE(newui::Bundle::instance().loadDialog(dialog_));
        }

        void TearDown() override {
            session_.reset();
            WorkspaceTest::TearDown();
        }

        void open(const FormatOptions& start = FormatOptions()) {
            dialog_.rootView().updateLayout();
            session_ = std::make_unique<Session>(dialog_.rootView(), format_.exportOptions(), start);
            session_->wire([this](newui::DialogResult result) { result_ = result; });
            session_->start("SVG options", "drawing.svg");
        }

        template <typename T>
        T* find(const char* name) {
            return dynamic_cast<T*>(dialog_.rootView().findView(name));
        }
        void click(const char* name) {
            auto* button = find<newui::Button>(name);
            ASSERT_NE(button, nullptr) << name;
            button->onClick(*button);
        }

        curvy::SvgFormat format_;
        newui::Dialog dialog_;
        std::unique_ptr<Session> session_;
        newui::DialogResult result_ = newui::DialogResult::None;
    };

}

TEST(FormatOptionText, ValuesReadAndWriteAsTheyAreTyped) {
    const FormatOption number{"frame", "Frame", "", curvy::OptionValue(-1), {}};
    const FormatOption scale{"scale", "Scale", "", curvy::OptionValue(1.0), {}};
    const FormatOption flag{"metadata", "Metadata", "", curvy::OptionValue(true), {}};
    const FormatOption choice{"structure", "Structure", "", curvy::OptionValue(std::string("layers")), {"layers", "flat"}};
    const FormatOption text{"title", "Title", "", curvy::OptionValue(std::string()), {}};
    const FormatOption pages{"pages", "Pages", "", curvy::OptionValue(std::vector<int>{}), {}};
    curvy::OptionValue value;
    EXPECT_TRUE(curvy::parseOptionValue(number, " 12 ", value));
    EXPECT_EQ(12, std::get<int>(value));
    EXPECT_FALSE(curvy::parseOptionValue(number, "1.5", value));
    EXPECT_FALSE(curvy::parseOptionValue(number, "", value));
    EXPECT_TRUE(curvy::parseOptionValue(scale, "2.5", value));
    EXPECT_DOUBLE_EQ(2.5, std::get<double>(value));
    EXPECT_FALSE(curvy::parseOptionValue(scale, "x", value));
    EXPECT_TRUE(curvy::parseOptionValue(flag, "No", value));
    EXPECT_FALSE(std::get<bool>(value));
    EXPECT_FALSE(curvy::parseOptionValue(flag, "maybe", value));
    EXPECT_TRUE(curvy::parseOptionValue(choice, "flat", value));
    EXPECT_EQ("flat", std::get<std::string>(value));
    EXPECT_FALSE(curvy::parseOptionValue(choice, "tree", value));
    EXPECT_TRUE(curvy::parseOptionValue(text, "  my title ", value));
    EXPECT_EQ("  my title ", std::get<std::string>(value)) << "free text is kept as typed";
    EXPECT_TRUE(curvy::parseOptionValue(pages, "1, 3 4", value));
    EXPECT_EQ((std::vector<int>{1, 3, 4}), std::get<std::vector<int>>(value));
    EXPECT_FALSE(curvy::parseOptionValue(pages, "0", value));
    EXPECT_TRUE(curvy::parseOptionValue(pages, "1,3-5", value));
    EXPECT_EQ((std::vector<int>{1, 3, 4, 5}), std::get<std::vector<int>>(value));
    EXPECT_FALSE(curvy::parseOptionValue(pages, "1-", value));
    EXPECT_TRUE(curvy::parseOptionValue(pages, "", value));
    EXPECT_TRUE(std::get<std::vector<int>>(value).empty()) << "no list: every page";

    EXPECT_EQ("true", curvy::optionValueText(curvy::OptionValue(true)));
    EXPECT_EQ("-1", curvy::optionValueText(curvy::OptionValue(-1)));
    EXPECT_EQ("2.5", curvy::optionValueText(curvy::OptionValue(2.5)));
    EXPECT_EQ("1, 3, 4", curvy::optionValueText(curvy::OptionValue(std::vector<int>{1, 3, 4})));
}

TEST_F(ExportOptionsDialogTest, EveryOptionGetsARowOfItsKindShowingItsDefault) {
    open();
    EXPECT_EQ(10u, session_->rowCount());
    ASSERT_NE(nullptr, session_->field("fileName"));
    EXPECT_EQ(u"{doc}-{artboard}", session_->field("fileName")->text());
    EXPECT_EQ(nullptr, find<newui::View>("sampleFrame")) << "the mockup's sample rows are replaced";
    EXPECT_EQ("SVG options", find<newui::Label>("dialogTitle")->text());
    EXPECT_EQ("drawing.svg", find<newui::Label>("target")->text());
    ASSERT_NE(nullptr, session_->field("frame"));
    EXPECT_EQ(u"-1", session_->field("frame")->text());
    ASSERT_NE(nullptr, session_->choices("structure"));
    EXPECT_EQ(0u, session_->choices("structure")->selectedIndex().value_or(9));
    ASSERT_NE(nullptr, session_->toggle("metadata"));
    EXPECT_TRUE(session_->toggle("metadata")->isChecked());
    ASSERT_NE(nullptr, session_->toggle("includeLocation"));
    EXPECT_FALSE(session_->toggle("includeLocation")->isChecked());
    EXPECT_EQ(u"3", session_->field("precision")->text());
    EXPECT_EQ(session_->toggle("metadata"), find<newui::Toggle>("option_metadata")) << "a GUI test finds a row's control by its key";
    const float grow = session_->overflow();
    EXPECT_LT(grow, 100.0f);
    EXPECT_FLOAT_EQ(grow + 39.0f, session_->overflow(39.0f)) << "the title bar takes its height from the rows";
    const newui::Rect bounds = dialog_.rootView().bounds();
    dialog_.rootView().setBounds(newui::Rect(bounds.left(), bounds.top(), bounds.width(), bounds.height() + grow));   // as run() grows it
    dialog_.rootView().updateLayout();
    EXPECT_FLOAT_EQ(0.0f, session_->overflow()) << "the SVG options fit the dialog";
}

TEST_F(ExportOptionsDialogTest, AChoiceShowsItsLabelsAndReadsBackItsValue) {
    open();
    auto* structure = dynamic_cast<newui::StringListModel*>(session_->choices("structure")->model());
    ASSERT_NE(nullptr, structure);
    EXPECT_EQ((std::vector<std::string>{"Keep layers and groups", "Flatten"}), structure->items());
    auto* effects = dynamic_cast<newui::StringListModel*>(session_->choices("effects")->model());
    ASSERT_NE(nullptr, effects);
    EXPECT_EQ((std::vector<std::string>{"Draw splats as a picture", "Leave splats out"}), effects->items());
    session_->choices("structure")->setSelectedIndex(std::size_t(1));
    click("ok");
    EXPECT_EQ("flat", session_->values().get<std::string>("structure", "")) << "the value is stored, not the label";
}

TEST(FormatOptionText, AChoiceWithoutLabelsShowsItsValue) {
    const FormatOption labelled{"structure", "Structure", "", curvy::OptionValue(std::string("layers")), {"layers", "flat"}, {"Keep", "Flatten"}};
    EXPECT_EQ("Flatten", curvy::choiceLabel(labelled, "flat"));
    EXPECT_EQ("other", curvy::choiceLabel(labelled, "other"));
    const FormatOption plain{"mode", "Mode", "", curvy::OptionValue(std::string("a")), {"a", "b"}};
    EXPECT_EQ("b", curvy::choiceLabel(plain, "b"));
}

TEST_F(ExportOptionsDialogTest, TheValuesGivenAreShownAndTheEditsReadBack) {
    FormatOptions start;
    start.set("structure", std::string("flat"));
    start.set("precision", 5);
    open(start);
    EXPECT_EQ(1u, session_->choices("structure")->selectedIndex().value_or(9));
    EXPECT_EQ(u"5", session_->field("precision")->text());

    session_->field("frame")->setText(u"12");
    session_->toggle("includeLocation")->setChecked(true);
    session_->choices("effects")->setSelectedIndex(std::size_t(1));
    click("ok");
    EXPECT_EQ(newui::DialogResult::Ok, result_);
    const FormatOptions& values = session_->values();
    EXPECT_EQ(12, values.get<int>("frame", 0));
    EXPECT_EQ("flat", values.get<std::string>("structure", ""));
    EXPECT_EQ("omit", values.get<std::string>("effects", ""));
    EXPECT_TRUE(values.get<bool>("metadata", false));
    EXPECT_TRUE(values.get<bool>("includeLocation", false));
    EXPECT_EQ(5, values.get<int>("precision", 0));
    EXPECT_EQ(10u, values.values().size()) << "every option is given, so the export does what the dialog showed";
}

TEST_F(ExportOptionsDialogTest, ANumberThatDoesNotReadKeepsTheDialogOpenAndSaysWhy) {
    open();
    session_->field("precision")->setText(u"three");
    click("ok");
    EXPECT_EQ(newui::DialogResult::None, result_);
    EXPECT_EQ("Precision: needs a whole number", session_->problem());
    EXPECT_EQ("drawing.svg - Precision: needs a whole number", find<newui::Label>("target")->text());
    session_->field("precision")->setText(u"2");
    click("ok");
    EXPECT_EQ(newui::DialogResult::Ok, result_);
    EXPECT_TRUE(session_->problem().empty());
}

TEST_F(ExportOptionsDialogTest, CancelEndsWithoutTakingTheEdits) {
    FormatOptions start;
    start.set("precision", 4);
    open(start);
    session_->field("precision")->setText(u"1");
    click("cancel");
    EXPECT_EQ(newui::DialogResult::Cancel, result_);
    EXPECT_EQ(4, session_->values().get<int>("precision", 0));
}
