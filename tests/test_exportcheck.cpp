#include "curvy/ui/dialogs/exportcheckdialogsession.h"

#include "testsupport.h"

#include <newui/bundle.h>

#include <memory>

// PN-17: the export check (Resources/exportCheck.newui), driven without showing it.

using curvy::DrawnPictures;
using curvy::exportcheckdialog::Answer;
using curvy::exportcheckdialog::Session;

namespace {

    class ExportCheckDialogTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            dialog_.setName("exportCheck");
            ASSERT_TRUE(newui::Bundle::instance().loadDialog(dialog_));
        }

        void TearDown() override {
            session_.reset();
            WorkspaceTest::TearDown();
        }

        // A conic gradient on a rectangle, and splats.
        void open() {
            curvy::SketchDocument& document = window().document();
            const curvy::NodeRef made = document.addShape(document.addLayer(), "rect", {{"x", 10.0f}, {"y", 10.0f}, {"width", 20.0f}, {"height", 20.0f}}, curvy::SketchDocument::PathLook());
            const curvy::NodeRef object = document.itemOf(made);
            document.renameObject(object, "Halo");
            pictures_.add(DrawnPictures::Kind::ConicGradient, DrawnPictures::Part::Fill, {&document.node(object)}, document.shapeKeyOf(made));
            pictures_.addSplats();
            openAgain();
        }
        void openAgain() {
            session_ = std::make_unique<Session>(dialog_.rootView(), "SVG", "sky.svg", pictures_, 144);
            session_->wire([this](newui::DialogResult result) { result_ = result; });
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

        newui::Dialog dialog_;
        DrawnPictures pictures_;
        std::unique_ptr<Session> session_;
        newui::DialogResult result_ = newui::DialogResult::None;
    };

}

TEST_F(ExportCheckDialogTest, ItListsWhatIsAPictureAndShowsTheChosenObject) {
    open();
    EXPECT_EQ("1 object will be a picture in sky.svg", find<newui::Label>("checkTitle")->text());
    auto* list = find<newui::ListView>("checkList");
    ASSERT_NE(nullptr, list);
    auto* rows = dynamic_cast<newui::StringListModel*>(list->model());
    ASSERT_NE(nullptr, rows);
    EXPECT_EQ((std::vector<std::string>{"Halo: conic gradient (fill)", "All splats on the artboard"}), rows->items());
    EXPECT_TRUE(find<newui::Button>("checkShow")->isEnabled());

    list->setSelectedIndex(std::size_t(1));
    EXPECT_FALSE(find<newui::Button>("checkShow")->isEnabled()) << "the splats are of no one object";
    click("checkShow");
    EXPECT_EQ(newui::DialogResult::None, result_);

    list->setSelectedIndex(std::size_t(0));
    click("checkShow");
    EXPECT_EQ(newui::DialogResult::Ok, result_);
    EXPECT_EQ(Answer::Show, session_->choice().answer);
    EXPECT_EQ(0u, session_->choice().shown);
}

TEST_F(ExportCheckDialogTest, ExportTakesTheResolutionWhenItReads) {
    open();
    auto* field = find<newui::TextField>("checkResolution");
    ASSERT_NE(nullptr, field);
    EXPECT_EQ(u"144", field->text());
    for (const char16_t* wrong : {u"many", u"10", u"5000", u""}) {
        field->setText(wrong);
        click("checkExport");
        EXPECT_EQ(newui::DialogResult::None, result_);
    }
    EXPECT_EQ("The pixels to the inch are a whole number. From 36 to 1200.", find<newui::Label>("checkHint")->text());
    field->setText(u"300");
    click("checkExport");
    EXPECT_EQ(newui::DialogResult::Ok, result_);
    EXPECT_EQ(Answer::Export, session_->choice().answer);
    EXPECT_EQ(300, session_->choice().resolution);
}

TEST_F(ExportCheckDialogTest, CancelChoosesNothing) {
    open();
    click("checkCancel");
    EXPECT_EQ(newui::DialogResult::Cancel, result_);
    EXPECT_EQ(Answer::Cancel, session_->choice().answer);
}
