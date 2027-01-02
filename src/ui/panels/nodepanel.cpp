#include "curvy/ui/panels/nodepanel.h"

#include <jitnodes/graph/instanceNode.h>
#include <jitnodes/graph/network.h>

#include <pyPythonNode.h>

#include "curvy/base/utf8.h"
#include "curvy/document/appearancenode.h"
#include "curvy/document/rendernode.h"
#include "curvy/ui/scripting/pythonhighlight.h"
#include "curvy/document/renderjob.h"
#include "curvy/document/scrubtags.h"
#include "curvy/ui/widgets/referencemenu.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/document/functionpaint.h"
#include "curvy/io/pdf/pdfcalculator.h"
#include "curvy/scripting/wranglecheck.h"
#include "curvy/ui/scripting/wranglehighlight.h"

#include <newui/bundle.h>
#include "curvy/document/textnode.h"

#include <newui/cursor.h>
#include <newui/models.h>
#include <newui/mouse_constants.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    SubView& NodePanel::loadContent() {
        View* loaded = Bundle::instance().loadView("nodePanel");
        auto* content = dynamic_cast<SubView*>(loaded);
        if (content == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("NodePanel: Resources/nodePanel.newui did not load");
        }
        body().addChild(content);
        return *content;
    }

    // What the content needs besides the parameter rows: every other section's own desired height, read from the loaded view.
    float NodePanel::fixedContentHeight() const {
        float height = 0.0f;
        for (const SubView* child : root_.childViews()) {
            if (child != scroll_ && child->isVisible()) {
                height += child->desiredSize().height;
            }
        }
        return height;
    }

    float NodePanel::paramRowHeight() {
        return FontManager::getSystemFont(SystemUIFont::Message).controlHeight();
    }

    float NodePanel::contentHeightFor(std::size_t paramRows) const {
        return fixedContentHeight() + float(paramRows) * paramRowHeight();
    }

    float NodePanel::preferredHeight() const {
        constexpr float pathRow = 28.0f;   // of the points section, which comes and goes with the selection
        return contentHeightFor(kPreferredParamRows) + (pointsSection_ != nullptr && pointsSection_->isVisible() ? 0.0f : pathRow);
    }

    float NodePanel::contentBottom() const {
        float bottom = 0.0f;
        for (const SubView* child : root_.childViews()) {
            if (child->isVisible()) {
                bottom = (std::max)(bottom, child->bounds().top() + child->bounds().height());
            }
        }
        return bottom;
    }

    // The body shows the whole content when it can; a shorter body scrolls it.
    void NodePanel::layoutContent() {
        const Rect own = body().bounds();
        const float height = (std::max)(own.height(), contentHeightFor(kLeastParamRows));
        const float bar = height > own.height() ? body().vBar()->bounds().width() : 0.0f;   // the scroll bar covers that much
        const float width = (std::max)(0.0f, own.width() - bar);
        root_.setBounds(Rect(0.0f, 0.0f, width, height));
        body().setContentSize(Size(width, height));
        if (scroll_ != nullptr) {
            // The list is as tall as its rows (up to the room there is), so Inputs and Used by follow it instead of sitting at the bottom of a gap.
            const float room = (std::max)(paramRowHeight(), height - fixedContentHeight());
            const float wanted = (std::max)(paramRowHeight(), paramRowHeight() * float(entries_.size()));
            scroll_->setLayoutParams(std::make_unique<FlexLayoutParams>(0.0f));
            scroll_->setDesiredSize(Size(width, (std::min)(room, wanted)));
        }
        root_.updateLayout();
        style().markDirty();
    }

    NodePanel::NodePanel(SketchDocument& document, SubView& pickerHost) : Panel("node", "Node"), root_(loadContent()), pickerHost_(pickerHost), document_(document) {
        scroll_ = dynamic_cast<ScrollView*>(root_.findView("graphParamScroll"));   // needed now: the preferred height leaves its rows out
        renderRow_ = dynamic_cast<SubView*>(root_.findView("graphRenderRow"));
        if (renderRow_ != nullptr) {
            renderRow_->setVisible(false);
        }
        setPreferredBodyHeight(preferredHeight());
        body().onSizeChanged += [this](View&, const Size&) {
            layoutContent();
            return SyncReturn::Handled;
        };
        layoutContent();
        for (const char* id : {"graphNameField", "graphTagsField"}) {
            if (auto* f = field(id)) {
                f->caret().setColor(Theme::current().textColor());
            }
        }
        if (auto* name = field("graphNameField")) {
            name->onReturnPressed += [this](TextField&) {
                commitName();
                return SyncReturn::Handled;
            };
        }
        if (auto* tags = field("graphTagsField")) {
            tags->onReturnPressed += [this](TextField&) {
                commitTags();
                return SyncReturn::Handled;
            };
        }
        buildCodeSection();
        buildTextSection();
        buildImageSection();
        buildPointsSection();
        buildSymbolSection();
        buildGradientSection();
        makePicker();
        scroll_ =dynamic_cast<ScrollView*>(root_.findView("graphParamScroll"));
        viewport_ = dynamic_cast<SubView*>(root_.findView("graphParamViewport"));
        if (scroll_ != nullptr) {
            scroll_->onSizeChanged += [this](View&, const Size&) {
                layoutRows();
                return SyncReturn::Handled;
            };
        }
        if (auto* render = dynamic_cast<Button*>(root_.findView("graphRenderButton"))) {
            render->onClick += [this](Control&) {
                if (rendersToDisk()) {
                    onRenderOutput(*this, node_);
                }
                return SyncReturn::Handled;
            };
        }
        const std::pair<const char*, const char*> buttons[] = {{"graphDisplayButton", "graph.display"}, {"graphBypassButton", "graph.bypass"}, {"graphFreezeButton", "graph.freeze"}};
        for (const auto& [id, command] : buttons) {
            if (auto* button = dynamic_cast<Button*>(root_.findView(id))) {
                button->onClick += [this, command = std::string(command)](Control&) {
                    onCommand(*this, command);
                    return SyncReturn::Handled;
                };
            }
        }
        show(NodeRef());
    }

    // One child of the content, placed after the data button.
    void NodePanel::buildTextSection() {
        textSection_ = new TextSection(document_);
        root_.addChild(textSection_);
        const auto& children = root_.childViews();
        for (std::size_t i = 0; i < children.size(); ++i) {
            if (children[i]->name() == "graphDataRow") {
                root_.reorderChild(textSection_, i + 1);
                break;
            }
        }
        connect(textSection_->onEdited, [this](TextSection&) {
            onEdited(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(textSection_->onRefused, [this](TextSection&, const std::string& why) {
            onRefused(*this, why);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(document_.afterEdit, [this](GraphDocument&, const std::string&) {
            followTextEdit();
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    void NodePanel::placeAfterData(SubView* section) {
        root_.addChild(section);
        const auto& children = root_.childViews();
        for (std::size_t i = 0; i < children.size(); ++i) {
            if (children[i]->name() == "graphDataRow") {
                root_.reorderChild(section, i + 1);
                break;
            }
        }
    }

    void NodePanel::buildPointsSection() {
        pointsSection_ = new PointsSection(document_);
        placeAfterData(pointsSection_);
        connect(pointsSection_->onEdited, [this](PointsSection&) {
            onEdited(*this);
            return SyncReturn(SyncReturn::Handled);
        });
    }

    void NodePanel::buildSymbolSection() {
        symbolSection_ = new SymbolSection(document_);
        placeAfterData(symbolSection_);
        connect(symbolSection_->onEdited, [this](SymbolSection&) {
            onEdited(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(symbolSection_->onRefused, [this](SymbolSection&, const std::string& why) {
            onRefused(*this, why);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(symbolSection_->onColourRequested, [this](SymbolSection&, const SketchDocument::InstanceParam& param) {
            Entry entry;
            entry.name = param.name;
            entry.kind = jitnodes::ParamKind::color;
            entry.r = param.params.at(0);
            entry.g = param.params.at(1);
            entry.b = param.params.at(2);
            entry.a = param.params.size() > 3 ? param.params[3] : std::string();
            openColorPicker(param.node, entry);
            return SyncReturn(SyncReturn::Handled);
        });
    }

    void NodePanel::buildGradientSection() {
        gradientSection_ = new GradientSection();
        placeAfterData(gradientSection_);
        connect(gradientSection_->onEdited, [this](GradientSection& section) {
            onEdited(*this);
            if (!section.bar().dragging() && !pickerBefore_) {
                show(node_);   // the kind decides which rows there are
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(gradientSection_->onRefused, [this](GradientSection&, const std::string& why) {
            onRefused(*this, why);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(gradientSection_->onColourRequested, [this](GradientSection&) {
            toggleStopPicker();
            return SyncReturn(SyncReturn::Handled);
        });
        connect(gradientSection_->onStopShown, [this](GradientSection&) {
            if (pickerStop_ && !pickerBefore_) {
                syncPicker();
            }
            return SyncReturn(SyncReturn::Handled);
        });
    }

    std::vector<std::string> NodePanel::shownLookNames(const jitnodes::Node& node, bool ofText, std::vector<std::string> names) {
        std::set<std::string> hidden = {"paint"};   // the gradient section shows it
        if (!ofText) {
            hidden.insert("perLetter");
        }
        if (!dynamic_cast<const AppearanceNode&>(node).hasGradient()) {
            hidden.insert(AppearanceNode::gradientParams().begin(), AppearanceNode::gradientParams().end());
        } else {
            hidden.insert({"r", "g", "b", "alpha"});
            const bool byAngle = std::lround(node.getFloat("axis")) == long(Gradient::Axis::Angle);
            hidden.insert(byAngle ? std::initializer_list<std::string>{"startX", "startY", "endX", "endY"} : std::initializer_list<std::string>{"angle"});
            if (std::lround(node.getFloat("paint")) == long(Gradient::Kind::Points)) {   // it has places, no axis
                hidden.insert({"spread", "axis", "startX", "startY", "endX", "endY", "angle", "aspect", "skew", "focusX", "focusY", "alongStroke"});
            }
            if (std::lround(node.getFloat("paint")) == long(Gradient::Kind::Conic)) {
                hidden.insert({"spread", "aspect", "focusX", "focusY"});
            }
            if (std::lround(node.getFloat("paint")) == long(Gradient::Kind::Function)) {   // the starting colour and alpha are what it reads
                for (const char* name : {"r", "g", "b", "alpha"}) {
                    hidden.erase(name);
                }
                hidden.insert({"spread", "colorSpace", "startX", "startY", "endX", "endY", "angle", "aspect", "skew", "focusX", "focusY", "alongStroke", AppearanceNode::stopsKeyParam});
            } else {
                hidden.insert(std::begin(AppearanceNode::numberParams), std::end(AppearanceNode::numberParams));
            }
            if (std::lround(node.getFloat("paint")) == long(Gradient::Kind::Linear)) {
                hidden.insert({"aspect", "focusX", "focusY"});
            }
        }
        names.erase(std::remove_if(names.begin(), names.end(), [&hidden](const std::string& name) { return hidden.count(name) != 0; }), names.end());
        return names;
    }

    void NodePanel::buildImageSection() {
        imageSection_ = new ImageSection(document_);
        placeAfterData(imageSection_);
        connect(imageSection_->onEdited, [this](ImageSection&) {
            onEdited(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(imageSection_->onRefused, [this](ImageSection&, const std::string& why) {
            onRefused(*this, why);
            return SyncReturn(SyncReturn::Handled);
        });
    }

    void NodePanel::updateText(const NodeRef& node) {
        const std::vector<NodeRef> texts = node.valid() && graph_ == nullptr ? document_.textsAmong({node}) : std::vector<NodeRef>();
        const bool wasShown = textSection_->isVisible();
        const float height = textSection_->desiredSize().height;
        textSection_->show(texts.empty() ? kNoNode : texts.front());
        const std::vector<NodeRef> images = node.valid() && graph_ == nullptr ? document_.imagesAmong({node}) : std::vector<NodeRef>();
        const bool imageShown = imageSection_->isVisible();
        const float imageHeight = imageSection_->desiredSize().height;
        imageSection_->show(images.empty() ? kNoNode : images.front());
        const bool pointsShown = pointsSection_->isVisible();
        const float pointsHeight = pointsSection_->desiredSize().height;
        pointsSection_->show(graph_ == nullptr ? node : kNoNode);
        const bool symbolShown = symbolSection_->isVisible();
        const float symbolHeight = symbolSection_->desiredSize().height;
        symbolSection_->show(graph_ == nullptr ? node : kNoNode);
        const bool gradientShown = gradientSection_->isVisible();
        const float gradientHeight = gradientSection_->desiredSize().height;
        gradientSection_->show(graph(), node);
        if (gradientShown != gradientSection_->isVisible() || gradientHeight != gradientSection_->desiredSize().height || symbolShown != symbolSection_->isVisible() || symbolHeight != symbolSection_->desiredSize().height || pointsShown != pointsSection_->isVisible() || pointsHeight != pointsSection_->desiredSize().height || wasShown != textSection_->isVisible() || height != textSection_->desiredSize().height || imageShown != imageSection_->isVisible() ||
            imageHeight != imageSection_->desiredSize().height) {
            layoutContent();
        }
    }

    void NodePanel::followTextEdit() {
        if ((!textSection_->isVisible() && !imageSection_->isVisible() && !pointsSection_->isVisible() && !symbolSection_->isVisible() && !gradientSection_->isVisible()) || !node_.valid() || !graph().hasNode(node_) || sliding_ || scrubBefore_ || pickerBefore_) {
            return;
        }
        updateText(node_);
        if (!textSection_->isVisible() && !imageSection_->isVisible() && !symbolSection_->isVisible()) {
            return;
        }
        for (std::size_t row = 0; row < rows_.size() && row < entries_.size(); ++row) {
            if (!entries_[row].isRamp() && !rows_[row].field->isFocused()) {
                fillRow(row);
            }
        }
        root_.style().markDirty();
    }

    // The fragment is one child of the content, placed after the data button: a row with the toggle, then the editor section when open.
    void NodePanel::buildCodeSection() {
        View* loaded = Bundle::instance().loadView("nodePanelCode");
        auto* section = dynamic_cast<SubView*>(loaded);
        if (section == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("NodePanel: Resources/nodePanelCode.newui did not load");
        }
        root_.addChild(section);
        std::size_t after = 0;
        const auto& children = root_.childViews();
        for (std::size_t i = 0; i < children.size(); ++i) {
            if (children[i]->name() == "graphDataRow") {
                after = i + 1;
            }
        }
        root_.reorderChild(section, after);

        codeRow_ = section;
        codeSection_ = dynamic_cast<SubView*>(section->findView("wrangleCode"));
        editorHost_ = dynamic_cast<SubView*>(section->findView("wrangleEditorHost"));
        codeToggle_ = dynamic_cast<Button*>(section->findView("wrangleCodeToggle"));
        classButton_ = dynamic_cast<Button*>(section->findView("wrangleClassButton"));
        classLabel_ = section->findView("wrangleClassLabel");
        cookErrorLabel_ = dynamic_cast<Label*>(section->findView("wrangleProblem"));
        allowButton_ = dynamic_cast<Button*>(section->findView("wrangleAllow"));
        auto* commit = dynamic_cast<Button*>(section->findView("wrangleCommit"));
        auto* revert = dynamic_cast<Button*>(section->findView("wrangleRevert"));
        if (codeSection_ == nullptr || editorHost_ == nullptr || codeToggle_ == nullptr || classButton_ == nullptr || classLabel_ == nullptr || cookErrorLabel_ == nullptr || allowButton_ == nullptr || commit == nullptr ||
            revert == nullptr) {
            throw std::runtime_error("NodePanel: Resources/nodePanelCode.newui lacks a view");
        }
        cookErrorLabel_->setText("");
        allowButton_->setVisible(false);
        allowButton_->onClick += [this](Control&) {
            allowCode();
            return SyncReturn::Handled;
        };
        codeSection_->setLayoutParams(std::make_unique<FlexLayoutParams>(0.0f));
        codeSection_->setVisible(false);

        // Two editors share the host, one per language (a view's language is fixed when it is made); the one for the node on show is visible.
        const auto makeEditor = [this](std::shared_ptr<const CodeLanguage> language, const char* name) {
            auto* editor = new CodeEditorView(std::move(language), name);
            editorHost_->addChild(editor);
            connect(editor->onExecuteKey, [this](CodeEditorView&) {
                commitCode();
                return SyncReturn::Handled;
            });
            connect(editor->onHistoryChanged, [this](CodeEditorView&) {
                layoutCode();
                return SyncReturn::Ignored;
            });
            return editor;
        };
        wrangleEditor_ = makeEditor(WrangleLanguage::instance(), "wrangleEditor");
        connect(wrangleEditor_->onCheckSyntax, [this](CodeEditorView&, const std::string& code, std::optional<SyntaxProblem>& problem) {
            const bool paint = node_.valid() && graph().hasNode(node_) && dynamic_cast<const AppearanceNode*>(&graph().node(node_)) != nullptr;
            problem = paint ? FunctionPaint(code).problem() : checkWrangle(code);
            return SyncReturn(SyncReturn::Handled);
        });
        pythonEditor_ = makeEditor(PythonLanguage::instance(), "pythonNodeEditor");
        connect(pythonEditor_->onCheckSyntax, [this](CodeEditorView&, const std::string& code, std::optional<SyntaxProblem>& problem) {
            return onCheckPython.syncCallFirst(*this, code, problem);
        });
        editor_ = wrangleEditor_;
        useEditor(wrangleEditor_);
        editorHost_->onSizeChanged += [this](View&, const Size& size) {
            for (CodeEditorView* editor : {wrangleEditor_, pythonEditor_}) {
                editor->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
                editor->layoutParts();
            }
            return SyncReturn::Handled;
        };

        codeToggle_->onClick += [this](Control&) {
            setCodeOpen(!codeOpen_);
            return SyncReturn::Handled;
        };
        classButton_->onClick += [this](Control&) {
            setCodeClass(codeClass() == "primitive" ? "point" : "primitive");
            return SyncReturn::Handled;
        };
        commit->onClick += [this](Control&) {
            commitCode();
            return SyncReturn::Handled;
        };
        revert->onClick += [this](Control&) {
            revertCode();
            return SyncReturn::Handled;
        };
        section->setVisible(false);
    }

    // The row's own height plus the section's when it is open; the content's layout reads this as the section's desired height.
    void NodePanel::layoutCode() {
        if (codeRow_ == nullptr) {
            return;
        }
        float rowHeight = 0.0f;
        for (const SubView* child : codeRow_->childViews()) {
            if (child != codeSection_) {
                rowHeight += child->desiredSize().height;
            }
        }
        float sectionHeight = 0.0f;
        for (const SubView* child : codeSection_->childViews()) {
            sectionHeight += child->desiredSize().height;
        }
        const bool open = codeOpen_ && codeRow_->isVisible();
        codeSection_->setVisible(open);
        codeRow_->setDesiredSize(Size(codeRow_->bounds().width(), rowHeight + (open ? sectionHeight : 0.0f)));
    }

    bool NodePanel::codeShown() const {
        return codeRow_ != nullptr && codeRow_->isVisible();
    }

    void NodePanel::setCodeOpen(bool open) {
        if (open == codeOpen_) {
            return;
        }
        codeOpen_ = open;
        if (codeToggle_ != nullptr) {
            codeToggle_->setText(open ? "Code (open)" : "Code");
        }
        layoutCode();
        setPreferredBodyHeight(preferredHeight());
        layoutContent();
        onCodeToggled(*this, open);
    }

    void NodePanel::useEditor(CodeEditorView* editor) {
        editor_ = editor;
        pythonShown_ = editor == pythonEditor_;
        wrangleEditor_->setVisible(editor == wrangleEditor_);
        pythonEditor_->setVisible(editor == pythonEditor_);
        classButton_->setVisible(!pythonShown_);   // a python node has no point/primitive class
        classLabel_->setVisible(!pythonShown_);
    }

    bool NodePanel::hasCode(const jitnodes::Node* node) {
        return node != nullptr && (node->typeName() == "wrangle" || node->typeName() == "python" || paintsByCode(*node));
    }

    bool NodePanel::paintsByCode(const jitnodes::Node& node) {
        const auto* look = dynamic_cast<const AppearanceNode*>(&node);
        return look != nullptr && look->hasFunction();
    }

    std::string NodePanel::codeParam(const jitnodes::Node& node) {
        return paintsByCode(node) ? AppearanceNode::functionParam : "code";
    }

    std::string NodePanel::committedCode() const {
        if (node_.valid() && graph().hasNode(node_) && hasCode(&graph().node(node_))) {
            return graph().node(node_).getString(codeParam(graph().node(node_)));
        }
        return "";
    }

    std::string NodePanel::codeText() const {
        return editor_ != nullptr ? editor_->text() : "";
    }

    void NodePanel::setCodeText(const std::string& text) {
        if (editor_ != nullptr) {
            editor_->setText(text);
            editor_->markClean();
        }
    }

    bool NodePanel::codeModified() const {
        return editor_ != nullptr && codeShown() && editor_->text() != committedCode();
    }

    void NodePanel::commitCode() {
        if (!codeShown() || !node_.valid() || !graph().hasNode(node_)) {
            return;
        }
        const std::string text = editor_->text();
        if (text != committedCode()) {
            if (pythonShown_) {
                onPythonCodeCommitted(*this, text);   // before the edit, whose cook would otherwise ask whether this code may run
            }
            try {
                graph().setGraphString(node_, codeParam(graph().node(node_)), text);
            } catch (const std::exception& error) {
                onRefused(*this, error.what());
                return;
            }
            onEdited(*this);
        }
        editor_->markClean();
        loadedCode_ = text;
        show(node_);
    }

    void NodePanel::revertCode() {
        if (codeShown()) {
            loadedCode_ = committedCode();
            editor_->setText(loadedCode_);
        }
        show(node_);
    }

    bool NodePanel::allowShown() const {
        return allowButton_ != nullptr && allowButton_->isVisible();
    }

    void NodePanel::allowCode() {
        if (!allowShown() || !node_.valid() || !graph().hasNode(node_)) {
            return;
        }
        onPythonCodeAllowed(*this, committedCode());
        onEdited(*this);   // the views cook again
        show(node_);
    }

    void NodePanel::setCodeClass(const std::string& value) {
        if (!codeShown() || !node_.valid() || !graph().hasNode(node_) || value == codeClass()) {
            return;
        }
        graph().setGraphString(node_, "class", value);
        onEdited(*this);
        show(node_);
    }

    bool NodePanel::rendersToDisk() const {
        const bool documentGraph = &graph() == static_cast<const GraphDocument*>(&document_);
        return documentGraph && node_.valid() && node_.scope == 0 && graph().hasNode(node_) && graph().node(node_).typeName() == imageOutNodeType;
    }

    std::string NodePanel::codeClass() const {
        if (node_.valid() && graph().hasNode(node_) && graph().node(node_).typeName() == "wrangle") {
            return graph().node(node_).getString("class");
        }
        return "";
    }

    std::string NodePanel::cookError() const {
        return cookErrorLabel_ != nullptr ? cookErrorLabel_->text() : "";
    }

    std::string NodePanel::codeProblem() const {
        return editor_ != nullptr ? editor_->problemText() : "";
    }

    // Shows or hides the section for the node, loads its text when it is another node (or the editor holds nothing unsaved), and reports
    // the cook's error.
    void NodePanel::updateCode(const jitnodes::Node* shown, bool nodeChanged) {
        const bool hasCodeSection = hasCode(shown);
        codeRow_->setVisible(hasCodeSection);
        if (hasCodeSection) {
            CodeEditorView* wanted = shown->typeName() == "python" ? pythonEditor_ : wrangleEditor_;
            if (wanted != editor_) {
                useEditor(wanted);
                nodeChanged = true;
            }
            if (nodeChanged || editor_->text() == loadedCode_) {
                loadedCode_ = shown->getString(codeParam(*shown));
                setCodeText(loadedCode_);
            }
            const bool paint = paintsByCode(*shown);
            classButton_->setVisible(!pythonShown_ && !paint);
            classLabel_->setVisible(!pythonShown_ && !paint);
            if (!pythonShown_ && !paint) {
                classButton_->setText(shown->getString("class") == "primitive" ? "Primitives" : "Points");
            }
            std::string error;
            try {
                graph().cook(node_);
            } catch (const std::exception& caught) {
                error = caught.what();
            }
            if (paint && error.empty()) {
                if (const std::string& program = shown->getString(AppearanceNode::functionParam); program != notedProgram_) {
                    notedProgram_ = program;
                    programNote_ = pdf::Calculator::noteOf(program);
                }
                error = programNote_;
            }
            if (pythonShown_) {
                // pybind's message is the exception line followed by "At:" and the frames; the first line is the one worth showing.
                const std::size_t end = error.find('\n');
                error = error.substr(0, end);
            }
            cookErrorLabel_->setText(error);
            allowButton_->setVisible(pythonShown_ && error.rfind(jitnodes::python::pythonNodeNotAllowedMessage, 0) == 0);
        } else {
            cookErrorLabel_->setText("");
            allowButton_->setVisible(false);
        }
        layoutCode();
        layoutContent();
    }

    Label* NodePanel::label(const std::string& name) const {
        return dynamic_cast<Label*>(root_.findView(name));
    }

    TextField* NodePanel::field(const std::string& name) const {
        return dynamic_cast<TextField*>(root_.findView(name));
    }

    void NodePanel::show(const NodeRef& node) {
        const bool nodeChanged = !(node == node_);
        if (nodeChanged) {
            finishSlide();
            closeColorPicker();
            closeRampEditor();
            lastFieldRow_ = static_cast<std::size_t>(-1);
        }
        node_ = node;
        const bool have = node.valid() && graph().hasNode(node);
        const jitnodes::Node* shown = have ? &graph().node(node) : nullptr;
        updateText(have ? node : kNoNode);
        const auto set = [&](const char* labelName, const std::string& text) {
            if (Label* l = label(labelName)) {
                l->setText(text);
            }
        };
        set("graphPropsTitle", shown != nullptr ? shown->name() : "Nothing selected");
        set("graphPropsKind", shown != nullptr ? shown->typeName() : "");
        if (TextField* name = field("graphNameField")) {
            name->setText(utf8ToUtf16(shown != nullptr ? shown->name() : ""));
            name->setEnabled(shown != nullptr);
        }
        if (TextField* tags = field("graphTagsField")) {
            std::string text;
            if (shown != nullptr) {
                for (const std::string& tag : shown->tags()) {
                    if (!graph().isInternalTag(node, tag)) {
                        text += (text.empty() ? "" : " ") + tag;
                    }
                }
                for (const std::string& param : shown->floatNames()) {
                    for (const std::string& tag : shown->userParamTags(param)) {
                        if (!graph().isInternalTag(node, tag, param)) {
                            text += (text.empty() ? "" : " ") + param + "." + tag;
                        }
                    }
                }
            }
            tags->setText(utf8ToUtf16(text));
            tags->setEnabled(shown != nullptr);
        }
        const auto flag = [&](const char* id, const std::string& text) {
            if (auto* button = dynamic_cast<Button*>(root_.findView(id))) {
                button->setText(text);
                button->setEnabled(shown != nullptr);
            }
        };
        if (renderRow_ != nullptr && renderRow_->isVisible() != rendersToDisk()) {
            renderRow_->setVisible(rendersToDisk());
            layoutContent();
        }
        const bool displayed = have && node.scope == 0 && (graph().network().displayNode() == node.id || graph().network().imageDisplayNode() == node.id);
        flag("graphDisplayButton", displayed ? "Displayed" : "Display");
        flag("graphBypassButton", shown != nullptr && shown->bypassed() ? "Enable" : "Bypass");
        flag("graphFreezeButton", shown != nullptr && shown->frozen() ? "Unfreeze" : "Freeze");

        entries_.clear();
        if (shown != nullptr) {
            std::vector<std::string> names = shown->floatNames();
            if (graph_ == nullptr && shown->typeName() == jitnodes::instanceNodeType) {   // the symbol section shows these
                std::set<std::string> there{"timeMode", "timeOffset", "timeSpeed", "timeFrame"};
                for (const SketchDocument::InstanceParam& param : document_.instanceParams(node)) {
                    there.insert(param.params.begin(), param.params.end());
                }
                names.erase(std::remove_if(names.begin(), names.end(), [&there](const std::string& name) { return there.count(name) != 0; }), names.end());
            }
            if (!RenderNode::drawsFloat() && dynamic_cast<const RenderNode*>(shown) != nullptr) {
                names.erase(std::remove(names.begin(), names.end(), "renderer"), names.end());
            }
            if (dynamic_cast<const AppearanceNode*>(shown) != nullptr) {
                const jitnodes::Network& net = document_.networkOf(node.scope);
                bool ofText = false;
                for (jitnodes::NodeId id = net.inputOf(node.id, 0); !ofText && net.hasNode(id);) {
                    ofText = net.node(id).typeName() == glyphsNodeType;
                    id = net.node(id).inputCount() > 0 ? net.inputOf(id, 0) : jitnodes::NodeId();
                }
                names = shownLookNames(*shown, ofText, std::move(names));
            }
            std::sort(names.begin(), names.end());
            for (const std::string& n : shown->rampNames()) {
                Entry ramp;
                ramp.name = n;
                ramp.kind = shown->paramKind(n);
                entries_.push_back(ramp);
            }
            std::vector<Entry> colors, plain;
            const auto addPlain = [&](const std::string& n) {
                Entry entry;
                entry.name = n;
                entry.kind = shown->paramKind(n);
                if (entry.kind == jitnodes::ParamKind::color) {
                    entry.kind = jitnodes::ParamKind::scalar;   // a channel of an incomplete colour is shown as a plain number
                }
                if (const auto unit = shown->paramTagValue(n, "unit")) {
                    entry.unit = std::strtod(unit->c_str(), nullptr);
                }
                if (!(entry.unit > 0.0)) {
                    entry.unit = 1.0;
                }
                if (const auto quantity = shown->paramTagValue(n, "quantity")) {
                    entry.quantity = units::quantityFromName(*quantity);
                }
                if (const auto low = shown->paramTagValue(n, "min")) {
                    entry.minimum = std::strtod(low->c_str(), nullptr);
                }
                if (const auto high = shown->paramTagValue(n, "max")) {
                    entry.maximum = std::strtod(high->c_str(), nullptr);
                }
                if (const auto choices = shown->paramTagValue(n, "choices")) {
                    std::istringstream in(*choices);
                    for (std::string word; std::getline(in, word, ',');) {
                        entry.choices.push_back(word);
                    }
                }
                float limit = 0.0f;
                if (!entry.minimum && shown->floatMinimum(n, limit)) {
                    entry.minimum = double(limit);
                }
                if (!entry.maximum && shown->floatMaximum(n, limit)) {
                    entry.maximum = double(limit);
                }
                plain.push_back(entry);
            };
            for (const std::string& n : names) {
                if (shown->paramTagValue(n, "kind").value_or("") == "pose") {
                    continue;   // its keys are poses, not numbers (PointsSection)
                }
                const auto group = shown->paramTagValue(n, "group");
                if (!group || shown->paramTagValue(n, "kind").value_or("") != "color") {
                    addPlain(n);
                    continue;
                }
                auto at = std::find_if(colors.begin(), colors.end(), [&](const Entry& e) { return e.name == *group; });
                if (at == colors.end()) {
                    Entry color;
                    color.name = *group;
                    color.kind = jitnodes::ParamKind::color;
                    colors.push_back(color);
                    at = colors.end() - 1;
                }
                const std::string channel = shown->paramTagValue(n, "channel").value_or("");
                (channel == "r" ? at->r : channel == "g" ? at->g : channel == "b" ? at->b : at->a) = n;
            }
            // A colour needs all of r, g and b; the parameters of one that does not are shown as plain numbers.
            for (const Entry& color : colors) {
                if (!color.r.empty() && !color.g.empty() && !color.b.empty()) {
                    entries_.push_back(color);
                } else {
                    for (const std::string& n : {color.r, color.g, color.b, color.a}) {
                        if (!n.empty()) {
                            addPlain(n);
                        }
                    }
                }
            }
            if (shown->typeName() == "wrangle") {
                std::stable_partition(plain.begin(), plain.end(), [&](const Entry& entry) { return shown->isSpare(entry.name); });
            }
            entries_.insert(entries_.end(), plain.begin(), plain.end());
        }
        while (viewport_ != nullptr && rows_.size() < entries_.size()) {
            makeRow();
        }
        for (std::size_t row = 0; row < rows_.size(); ++row) {
            fillRow(row);
        }
        layoutRows();
        syncPicker();
        syncRampEditor();
        updateCode(shown, nodeChanged);

        const jitnodes::Network* net = have ? graph().findNetwork(node.scope) : nullptr;
        const auto link = [&](const char* id, const std::string& text) {
            if (Label* l = label(id)) {
                l->setText(text);
            }
        };
        // What feeds each input, and what this node feeds. The input's number is only said when the node has more than one (a bare "0" read like a count).
        std::vector<std::string> inputs, users;
        if (net != nullptr) {
            for (int i = 0; i < shown->inputCount(); ++i) {
                const jitnodes::NodeId from = net->inputOf(node.id, i);
                const std::string source = from == jitnodes::invalidNodeId ? "(nothing wired)" : net->node(from).name();
                inputs.push_back(shown->inputCount() > 1 ? "input " + std::to_string(i) + ": " + source : source);
            }
            for (const jitnodes::NodeId id : net->nodeIds()) {
                for (int i = 0; i < net->node(id).inputCount(); ++i) {
                    if (net->inputOf(id, i) == node.id) {
                        users.push_back(net->node(id).inputCount() > 1 ? net->node(id).name() + " (input " + std::to_string(i) + ")" : net->node(id).name());
                    }
                }
            }
        }
        std::string usedBy;
        if (net != nullptr) {
            usedBy = users.empty() ? "(not used)" : users[0] + (users.size() > 1 ? "  and " + std::to_string(users.size() - 1) + " more" : "");
        }
        link("graphInput0", inputs.size() > 0 ? inputs[0] : "");
        link("graphInput1", inputs.size() > 1 ? inputs[1] : "");
        link("graphUsed0", usedBy);
        root_.style().markDirty();
    }

    void NodePanel::followTime() {
        if (!node_.valid() || !graph().hasNode(node_) || sliding_ || scrubBefore_ || pickerBefore_) {
            return;
        }
        symbolSection_->followTime();
        gradientSection_->followTime();
        jitnodes::Network& net = graph().networkOf(node_.scope);
        const jitnodes::Node& shown = net.node(node_.id);
        bool followed = false;
        for (std::size_t row = 0; row < rows_.size() && row < entries_.size(); ++row) {
            const Entry& entry = entries_[row];
            if (entry.isRamp()) {
                continue;
            }
            bool animated = false;
            for (const std::string& name : entry.isColor() ? std::vector<std::string>{entry.r, entry.g, entry.b, entry.a} : std::vector<std::string>{entry.name}) {
                if (name.empty() || !shown.isAnimated(name)) {
                    continue;
                }
                animated = true;
                try {
                    net.paramValue(node_.id, name);   // getFloat holds the value of the last evaluation
                } catch (const std::exception&) {   // a bad expression: the cook reports it
                }
            }
            if (animated && !rows_[row].field->isFocused()) {
                fillRow(row);
                followed = true;
            }
        }
        if (followed) {
            syncPicker();
            root_.style().markDirty();
        }
    }

    void NodePanel::focusName() {
        if (TextField* name = field("graphNameField")) {
            if (RootView* rootView = name->rootView()) {
                rootView->setFocusedSubView(name);
            }
        }
    }

    NodePanel::~NodePanel() {
        closeColorPicker();   // the cards lie in the picker host, which outlives the panel
        closeRampEditor();
    }

    void NodePanel::setGraphDocument(GraphDocument* graph) {
        closeColorPicker();
        graph_ = graph;
        show(NodeRef());
    }

    void NodePanel::commitName() {
        if (TextField* name = field("graphNameField")) {
            rename(utf16ToUtf8(name->text()));
        }
    }

    void NodePanel::commitTags() {
        if (TextField* tags = field("graphTagsField")) {
            retag(utf16ToUtf8(tags->text()));
        }
    }

    void NodePanel::retag(const std::string& text) {
        if (!node_.valid() || !graph().hasNode(node_)) {
            show(node_);
            return;
        }
        const jitnodes::Node& shown = graph().node(node_);
        std::vector<std::string> words;
        std::map<std::string, std::vector<std::string>> paramTags;
        const auto keep = [](std::vector<std::string>& into, const std::string& tag) {
            if (!tag.empty() && std::find(into.begin(), into.end(), tag) == into.end()) {
                into.push_back(tag);
            }
        };
        std::istringstream in(text);
        for (std::string word; in >> word;) {
            const std::size_t dot = word.find('.');
            const std::size_t colon = word.find(':');
            const std::size_t comma = word.find(',');
            const bool forParam = dot != std::string::npos && dot > 0 && dot + 1 < word.size() && (colon == std::string::npos || dot < colon) &&
                                  (comma == std::string::npos || dot < comma) && shown.hasFloat(word.substr(0, dot));
            if (forParam) {
                keep(paramTags[word.substr(0, dot)], word.substr(dot + 1));   // keeps its commas: snaps:1,2,4
                continue;
            }
            std::istringstream parts(word);
            for (std::string part; std::getline(parts, part, ',');) {
                keep(words, part);
            }
        }
        // The program's own tags are not in the field: they stay, before the others, and are not to be typed.
        const auto withHidden = [&](const std::vector<std::string>& now, std::vector<std::string>& typed, const std::string& param) {
            std::vector<std::string> all;
            for (const std::string& tag : now) {
                if (graph().isInternalTag(node_, tag, param) || std::find(typed.begin(), typed.end(), tag) != typed.end()) {
                    all.push_back(tag);
                }
            }
            for (const std::string& tag : typed) {
                if (std::find(all.begin(), all.end(), tag) != all.end()) {
                    continue;
                }
                if (graph().isInternalTag(node_, tag, param)) {
                    return (param.empty() ? std::string() : param + ".") + tag;
                }
                all.push_back(tag);
            }
            typed = std::move(all);
            return std::string();
        };
        std::string refused = withHidden(shown.tags(), words, std::string());
        for (const std::string& param : shown.floatNames()) {
            const std::vector<std::string> now = shown.userParamTags(param);
            if (!now.empty() || paramTags.count(param) != 0) {
                std::vector<std::string>& typed = paramTags[param];
                refused = refused.empty() ? withHidden(now, typed, param) : refused;
                if (typed.empty()) {
                    paramTags.erase(param);
                }
            }
        }
        if (!refused.empty()) {
            onRefused(*this, "'" + refused + "' is a tag the program keeps for itself");
            show(node_);
            return;
        }
        try {
            graph().setGraphTags(node_, words, paramTags);
            onEdited(*this);
        } catch (const std::exception& error) {
            onRefused(*this, error.what());
        }
        show(node_);
    }

    void NodePanel::rename(const std::string& text) {
        if (!node_.valid() || !graph().hasNode(node_) || text.empty() || text == graph().node(node_).name()) {
            show(node_);
            return;
        }
        try {
            graph().renameGraphNode(node_, text);
            onEdited(*this);
        } catch (const std::exception& error) {
            onRefused(*this, error.what());
        }
        show(node_);
    }

    void NodePanel::makeRow() {
        if (viewport_ == nullptr) {
            return;
        }
        const std::size_t index = rows_.size();
        Row row;
        row.key = new KeyDiamond();
        row.key->setName("nodeKey" + std::to_string(index));
        row.key->setVisible(false);
        row.key->onClicked += [this, index](KeyDiamond&) {
            toggleParamKey(index);
            return SyncReturn::Handled;
        };
        viewport_->addChild(row.key);
        row.caption = new Label();
        row.caption->setTextAlignment(TextAlignment::Left);
        row.caption->setName("nodeCaption" + std::to_string(index));
        viewport_->addChild(row.caption);
        row.field = new TextField();
        row.field->setName("nodeField" + std::to_string(index));
        row.field->caret().setColor(Theme::current().textColor());
        viewport_->addChild(row.field);
        row.swatch = new SubView();
        row.swatch->setName("nodeSwatch" + std::to_string(index));
        row.swatch->setVisible(false);
        row.swatch->setCursor(Cursor(CursorKind::Hand));
        row.swatch->onMouseDown += [this, index](View&, const Point&, std::uint32_t buttons, std::uint32_t) {
            if ((buttons & mbmLeftButton) == 0) {
                return SyncReturn(SyncReturn::Ignored);
            }
            toggleColorPicker(index);
            return SyncReturn(SyncReturn::Handled);
        };
        viewport_->addChild(row.swatch);
        row.thumb = new RampThumbView();
        row.thumb->setName("nodeRampThumb" + std::to_string(index));
        row.thumb->setVisible(false);
        row.thumb->onClicked += [this, index](RampThumbView&) {
            toggleRampEditor(index);
            return SyncReturn::Handled;
        };
        viewport_->addChild(row.thumb);
        row.rampCount = new Label();
        row.rampCount->setName("nodeRampCount" + std::to_string(index));
        row.rampCount->setTextAlignment(TextAlignment::Left);
        row.rampCount->setVisible(false);
        viewport_->addChild(row.rampCount);
        row.rampEdit = new Button();
        row.rampEdit->setName("nodeRampEdit" + std::to_string(index));
        row.rampEdit->setText("Edit");
        row.rampEdit->setVisible(false);
        row.rampEdit->onClick += [this, index](Control&) {
            toggleRampEditor(index);
            return SyncReturn::Handled;
        };
        viewport_->addChild(row.rampEdit);
        row.rampPromote = new Button();
        row.rampPromote->setName("nodeRampPromote" + std::to_string(index));
        row.rampPromote->setText("Promote");
        row.rampPromote->setVisible(false);
        row.rampPromote->onClick += [this, index](Control&) {
            promoteRamp(index);
            return SyncReturn::Handled;
        };
        viewport_->addChild(row.rampPromote);
        row.slider = new Slider();
        row.slider->setName("nodeSlider" + std::to_string(index));
        row.slider->setVisible(false);
        row.slider->onValueChanged += [this, index](Slider&) {
            sliderChanged(index);
            return SyncReturn::Handled;
        };
        // A drag that starts on the thumb sends its mouse events to the thumb, not the slider, so both end the gesture.
        const auto released = [this](View&, const Point&, std::uint32_t, std::uint32_t) {
            finishSlide();
            return SyncReturn(SyncReturn::Ignored);
        };
        row.slider->onMouseUp += released;
        if (row.slider->thumb() != nullptr) {
            row.slider->thumb()->onMouseUp += released;
        }
        viewport_->addChild(row.slider);
        row.choice = new DropDownList();
        row.choice->setName("nodeChoice" + std::to_string(index));
        row.choice->setVisible(false);
        row.choice->onSelectionChanged += [this, index](DropDownList& list) {
            if (!updatingChoice_ && list.selectedIndex().has_value()) {
                chooseParam(index, *list.selectedIndex());
            }
            return SyncReturn::Handled;
        };
        viewport_->addChild(row.choice);
        row.goes = new Label();
        row.goes->setName("nodeGoes" + std::to_string(index));
        row.goes->setTextAlignment(TextAlignment::Left);
        row.goes->setVisible(false);
        viewport_->addChild(row.goes);
        row.scrubKey = new TextField();
        row.scrubKey->setName("nodeScrubKey" + std::to_string(index));
        row.scrubKey->setPlaceholder("key");
        row.scrubKey->setVisible(false);
        row.scrubKey->caret().setColor(Theme::current().textColor());
        viewport_->addChild(row.scrubKey);
        connect(row.scrubKey->onReturnPressed, [this, index](TextField& field) {
            setParamScrubKeys(index, utf16ToUtf8(field.text()));
            return SyncReturn::Handled;
        });
        connect(row.scrubKey->onLostFocus, [this, index](View&) {
            if (index < rows_.size() && hasScrubKey(index) && utf16ToUtf8(rows_[index].scrubKey->text()) != paramScrubKeys(index)) {
                setParamScrubKeys(index, utf16ToUtf8(rows_[index].scrubKey->text()));
            }
            return SyncReturn::Handled;
        });

        row.field->onReturnPressed += [this, index](TextField&) {
            commitParam(index);
            return SyncReturn::Handled;
        };
        connect(row.field->onGotFocus, [this, index](View&) {
            lastFieldRow_ = index;
            onFieldFocused(*this);
            return SyncReturn::Handled;
        });
        connect(row.field->onMouseDown, [this, index](View& field, const Point&, std::uint32_t buttons, std::uint32_t) {
            if ((buttons & mbmRightButton) == 0 || !referenceRow(index)) {
                return SyncReturn(SyncReturn::Ignored);
            }
            lastFieldRow_ = index;
            ReferenceMenu menu;
            menu.copy = [this, index] { copyReference(index); };
            menu.paste = [this, index] { pasteReference(index, false); };
            menu.pasteAbsolute = [this, index] { pasteReference(index, true); };
            menu.canPaste = SketchDocument::isParameterReference(clipboardText());
            showReferenceMenu(field, menu);
            return SyncReturn(SyncReturn::Handled);
        });
        row.scrubber = NumberScrubber::attach(*row.caption, 1.0, -1e9, 1e9);
        row.scrubber->onBegin += [this, index](NumberScrubber&, double& value) {
            if (!paramDraggable(index)) {
                return SyncReturn(SyncReturn::Ignored);
            }
            scrubBefore_ = graph().snapshotGraph();
            value = units::toDisplay(double(graph().node(node_).getFloat(entries_[index].name)), entries_[index].quantity, document_.units(), double(document_.ppi()));
            return SyncReturn(SyncReturn::Handled);
        };
        row.scrubber->onChange += [this, index](NumberScrubber&, double value) {
            if (paramDraggable(index)) {
                const double stored = value / units::displayScale(entries_[index].quantity, document_.units(), double(document_.ppi()));
                graph().setGraphFloatLive(node_, entries_[index].name, float(clampTo(entries_[index], stored)));
                fillRow(index);
                onEdited(*this);
            }
            return SyncReturn::Handled;
        };
        row.scrubber->onEnd += [this, index](NumberScrubber&, bool changed) {
            if (changed && scrubBefore_ && index < entries_.size()) {
                graph().commitGraphEdit(*scrubBefore_, "Change " + entries_[index].name);
            }
            scrubBefore_.reset();
            return SyncReturn::Handled;
        };
        row.scrubber->onUnit += [this, index](NumberScrubber&, double& unit) {
            if (index >= entries_.size()) {
                return SyncReturn(SyncReturn::Ignored);
            }
            unit = entries_[index].unit;
            return SyncReturn(SyncReturn::Handled);
        };
        rows_.push_back(row);
    }

    bool NodePanel::referenceRow(std::size_t row) const {
        return graph_ == nullptr && row < entries_.size() && entries_[row].kind == jitnodes::ParamKind::scalar && entries_[row].choices.empty() && node_.valid() &&
               graph().hasNode(node_) && graph().node(node_).hasFloat(entries_[row].name);
    }

    std::string NodePanel::clipboardText() {
        std::string text;
        if (!getClipboard.syncCallFirst(*this, text).handled()) {
            text = systemClipboardText();
        }
        return text;
    }

    void NodePanel::copyReference(std::size_t row) {
        if (!referenceRow(row)) {
            return;
        }
        const std::string reference = document_.parameterReference(node_, entries_[row].name);
        if (!setClipboard.syncCallFirst(*this, reference).handled()) {
            setSystemClipboardText(reference);
        }
        onMessage(*this, "Copied the reference " + reference);
    }

    void NodePanel::pasteReference(std::size_t row, bool absolute) {
        if (!referenceRow(row)) {
            return;
        }
        const std::string name = entries_[row].name;
        const std::string refused = document_.pasteReference(node_, name, clipboardText(), absolute);
        if (!refused.empty()) {
            onRefused(*this, "Could not paste the reference: " + refused);
            return;
        }
        fillRow(row);
        onEdited(*this);
        onMessage(*this, name + " now reads " + graph().node(node_).expression(name));
    }

    bool NodePanel::paramIsChoice(std::size_t row) const {
        return row < entries_.size() && row < rows_.size() && rows_[row].choice->isVisible();
    }

    std::string NodePanel::paramChoice(std::size_t row) const {
        if (!paramIsChoice(row) || !rows_[row].choice->selectedIndex().has_value()) {
            return "";
        }
        return entries_[row].choices.at(*rows_[row].choice->selectedIndex());
    }

    void NodePanel::chooseParam(std::size_t row, std::size_t index) {
        if (row >= entries_.size() || index >= entries_[row].choices.size() || !node_.valid() || !graph().hasNode(node_)) {
            return;
        }
        try {
            graph().setGraphParam(node_, entries_[row].name, float(index));
        } catch (const LayerRefusal&) {
            show(node_);   // the document reported it
            return;
        }
        onEdited(*this);
        show(node_);
    }

    bool NodePanel::paramHasSlider(std::size_t row) const {
        return row < entries_.size() && row < rows_.size() && rows_[row].slider->isVisible();
    }

    void NodePanel::finishSlide() {
        if (sliding_ && sliderBefore_) {
            graph().commitGraphEdit(*sliderBefore_, "Change " + sliderName_);
        }
        sliding_ = false;
        sliderBefore_.reset();
    }

    void NodePanel::sliderChanged(std::size_t row) {
        if (updatingSlider_ || row >= rows_.size() || !paramDraggable(row)) {
            return;
        }
        const Entry& entry = entries_[row];
        const float value = float(clampTo(entry, double(rows_[row].slider->value())));
        // The first change of a gesture takes the snapshot (a click on the track changes the value before any press handler could run); the
        // mouse release records the whole gesture as one undo step.
        if (!sliding_) {
            sliding_ = true;
            sliderBefore_ = graph().snapshotGraph();
        }
        sliderName_ = entry.name;
        graph().setGraphFloatLive(node_, entry.name, value);
        rows_[row].field->setText(utf8ToUtf16(displayText(entry, double(value))));
        onEdited(*this);
    }

    void NodePanel::fillRow(std::size_t index) {
        const bool goesWasShown = rows_[index].goes->isVisible();
        fillRowParts(index);
        if (rows_[index].goes->isVisible() != goesWasShown) {
            layoutRows();
        }
    }

    void NodePanel::fillRowParts(std::size_t index) {
        Row& row = rows_[index];
        const bool used = index < entries_.size() && node_.valid() && graph().hasNode(node_);
        if (used && paramDraggable(index)) {
            showKeyState(*row.key, graph(), node_, entries_[index].name);
            showEditTarget(*row.key, row.goes, graph(), node_, entries_[index].name);
        } else {
            row.key->setVisible(false);
            row.goes->setVisible(false);
        }
        row.caption->setVisible(used);
        row.field->setVisible(used);
        row.scrubKey->setVisible(used && hasScrubKey(index));
        if (row.scrubKey->isVisible()) {
            row.scrubKey->setText(utf8ToUtf16(paramScrubKeys(index)));
        }
        row.swatch->setVisible(used && entries_[index].isColor());
        const bool rampRow = used && entries_[index].isRamp();
        row.thumb->setVisible(rampRow);
        row.rampCount->setVisible(rampRow);
        row.rampEdit->setVisible(rampRow);
        row.rampPromote->setVisible(rampRow && graph().canPromoteRamp(node_, entries_[index].name));
        if (rampRow) {
            const std::string text = graph().node(node_).getString(entries_[index].name);
            const bool follows = !jitnodes::Ramp::parentReference(text).empty();
            std::string curve = text;
            try {
                curve = graph().node(node_).rampText(entries_[index].name);
            } catch (const std::exception&) {   // no such parent ramp: the cook reports it, the thumbnail shows what an unreadable text shows
            }
            row.thumb->model().load(curve);
            row.rampCount->setText(std::to_string(row.thumb->model().size()) + " pts");
            row.rampEdit->setEnabled(!follows);
            row.caption->setText(entries_[index].name);
            row.caption->setCursor(Cursor(CursorKind::Arrow));
            row.field->setText(utf8ToUtf16(text));
            row.choice->setVisible(false);
            row.slider->setVisible(false);
            return;
        }
        const bool choiceRow = used && entries_[index].kind == jitnodes::ParamKind::choice && !entries_[index].choices.empty();
        row.choice->setVisible(choiceRow);
        if (choiceRow) {
            row.field->setVisible(false);
        }
        const bool sliderRow = used && paramDraggable(index) && entries_[index].minimum && entries_[index].maximum && *entries_[index].maximum > *entries_[index].minimum;
        row.slider->setVisible(sliderRow);
        if (!used) {
            return;
        }
        if (choiceRow) {
            updatingChoice_ = true;
            auto* model = new StringListModel();
            for (const std::string& name : entries_[index].choices) {
                model->addItem(name);
            }
            row.choice->setModel(model);
            const long chosen = std::lround(graph().node(node_).getFloat(entries_[index].name));
            row.choice->setSelectedIndex(std::size_t(std::clamp<long>(chosen, 0, long(entries_[index].choices.size()) - 1)));
            updatingChoice_ = false;
        }
        if (sliderRow) {
            updatingSlider_ = true;
            row.slider->setRange(float(*entries_[index].minimum), float(*entries_[index].maximum));
            row.slider->setValue(graph().node(node_).getFloat(entries_[index].name));
            updatingSlider_ = false;
        }
        const Entry& entry = entries_[index];
        const jitnodes::Node& shown = graph().node(node_);
        row.caption->setText(entry.name);
        row.caption->setCursor(Cursor(paramDraggable(index) ? CursorKind::SizeWE : CursorKind::Arrow));
        if (entry.isColor()) {
            const float r = shown.getFloat(entry.r), g = shown.getFloat(entry.g), b = shown.getFloat(entry.b);
            row.field->setText(utf8ToUtf16(entry.a.empty() ? colorText(r, g, b) : colorText(r, g, b, shown.getFloat(entry.a))));
            const auto byte = [](float v) { return std::uint32_t(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
            row.swatch->style().setBackgroundColor(BLRgba32(0xFF000000u | (byte(r) << 16) | (byte(g) << 8) | byte(b)));
        } else if (paramDraggable(index)) {
            row.field->setText(utf8ToUtf16(paramFieldText(graph(), node_, entry.name, [this, &entry](double value) { return displayText(entry, value); })));
        } else {
            row.field->setText(utf8ToUtf16(displayText(entry, double(shown.getFloat(entry.name)))));
        }
        colourParamField(*row.field, paramDraggable(index) ? driveOf(graph(), node_, entry.name) : ParamDrive::Plain);
    }

    std::string NodePanel::displayText(const Entry& entry, double stored) const {
        char text[48];
        std::snprintf(text, sizeof(text), "%g", units::toDisplay(stored, entry.quantity, document_.units(), double(document_.ppi())));
        return text;
    }

    void NodePanel::layoutRows() {
        if (viewport_ == nullptr || scroll_ == nullptr) {
            return;
        }
        constexpr float margin = 8.0f, keyWidth = KeyDiamond::kWidth + 2.0f, captionWidth = 90.0f, swatchWidth = 22.0f, scrollBar = 16.0f;
        const float rowHeight = paramRowHeight();
        const float width = (std::max)(120.0f, scroll_->getClientBounds().width() - scrollBar);
        const float height = (std::max)(rowHeight, rowHeight * float(entries_.size()));
        viewport_->setBounds(Rect(0.0f, 0.0f, width, height));
        scroll_->setContentSize(Size(width, height));
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            const float y = rowHeight * float(i);
            Row& row = rows_[i];
            // A row with a scrub key field keeps its right end for it.
            float right = width - margin;
            if (row.scrubKey->isVisible()) {
                right -= kScrubKeyWidth;
                row.scrubKey->setBounds(Rect(right, y + 2.0f, kScrubKeyWidth, 20.0f));
                right -= 4.0f;
            }
            if (row.goes->isVisible()) {
                right -= kEditTargetWidth;
                row.goes->setBounds(Rect(right, y + 3.0f, kEditTargetWidth, 18.0f));
                right -= 4.0f;
            }
            row.key->setBounds(Rect(margin, y + 2.0f, KeyDiamond::kWidth, 20.0f));
            row.caption->setBounds(Rect(margin + keyWidth, y + 3.0f, captionWidth, 18.0f));
            float fieldLeft = margin + keyWidth + captionWidth + 6.0f;
            if (i < entries_.size() && entries_[i].isColor()) {
                row.swatch->setBounds(Rect(fieldLeft, y + 4.0f, swatchWidth, 16.0f));
                fieldLeft += swatchWidth + 6.0f;
            }
            if (i < entries_.size() && entries_[i].isRamp()) {
                // The buttons stay in view: a narrow panel drops the point count first, then narrows the thumbnail.
                const float buttons = 36.0f + 6.0f + (row.rampPromote->isVisible() ? 52.0f : 0.0f);
                const float room = width - fieldLeft - buttons;
                const bool counted = room >= 56.0f + 4.0f + 40.0f + 2.0f;
                const float thumbWidth = counted ? 56.0f : (std::clamp)(room - margin - 4.0f, 24.0f, 56.0f);
                row.thumb->setBounds(Rect(fieldLeft, y + 2.0f, thumbWidth, 20.0f));
                fieldLeft += thumbWidth + 4.0f;
                row.rampCount->setVisible(counted);
                if (counted) {
                    row.rampCount->setBounds(Rect(fieldLeft, y + 3.0f, 40.0f, 18.0f));
                    fieldLeft += 40.0f + 2.0f;
                }
                const float buttonHeight = row.rampEdit->desiredSize().height;
                const float buttonTop = y + (rowHeight - buttonHeight) * 0.5f;
                row.rampEdit->setBounds(Rect(fieldLeft, buttonTop, 36.0f, buttonHeight));
                fieldLeft += 36.0f + 6.0f;
                if (row.rampPromote->isVisible()) {
                    row.rampPromote->setBounds(Rect(fieldLeft - 4.0f, buttonTop, 56.0f, buttonHeight));
                    fieldLeft += 56.0f + 2.0f;
                }
            }
            if (row.choice->isVisible()) {
                row.choice->setBounds(Rect(fieldLeft, y + 2.0f, (std::max)(40.0f, right - fieldLeft), 20.0f));
                continue;
            }
            if (row.slider->isVisible()) {
                constexpr float numberWidth = 56.0f;
                row.slider->setBounds(Rect(fieldLeft, y + 4.0f, (std::max)(40.0f, right - fieldLeft - numberWidth - 6.0f), 16.0f));
                fieldLeft = right - numberWidth;
                row.field->setBounds(Rect(fieldLeft, y + 2.0f, numberWidth, 20.0f));
                continue;
            }
            row.field->setBounds(Rect(fieldLeft, y + 2.0f, (std::max)(40.0f, right - fieldLeft), 20.0f));
        }
        scroll_->updateLayout();
        scroll_->style().markDirty();
    }

    double NodePanel::clampTo(const Entry& entry, double value) {
        if (entry.minimum && value < *entry.minimum) {
            return *entry.minimum;
        }
        if (entry.maximum && value > *entry.maximum) {
            return *entry.maximum;
        }
        return value;
    }

    std::string NodePanel::limitText(const Entry& entry) {
        char low[32], high[32];
        std::snprintf(low, sizeof(low), "%g", entry.minimum.value_or(0.0));
        std::snprintf(high, sizeof(high), "%g", entry.maximum.value_or(0.0));
        if (entry.minimum && entry.maximum) {
            return std::string(low) + " to " + high;
        }
        return entry.minimum ? "at least " + std::string(low) : "at most " + std::string(high);
    }

    // The card lies over the canvas, at its top right next to the dock, so it never covers the panel it was opened from.
    void NodePanel::makePicker() {
        SubView* nodes = &pickerHost_;
        picker_ = new ColorPickerCard();
        picker_->setHexVisible(false);   // the colour row already shows the hex
        picker_->setVisible(false);
        nodes->addChild(picker_);
        connect(picker_->onDragStarted, [this](ColorPickerCard&) {
            pickerBefore_ = graph().snapshotGraph();
            return SyncReturn::Handled;
        });
        connect(picker_->onChanged, [this](ColorPickerCard&) {
            applyPicker();
            swatches_->setCurrent(Swatch{float(picker_->red()), float(picker_->green()), float(picker_->blue()), float(picker_->alpha()), ""});
            return SyncReturn::Handled;
        });
        connect(picker_->onDragFinished, [this](ColorPickerCard&) {
            if (pickerBefore_) {
                graph().commitGraphEdit(*pickerBefore_, "Change " + pickerEntry_.name);
            }
            pickerBefore_.reset();
            document_.noteRecentColor(Swatch{float(picker_->red()), float(picker_->green()), float(picker_->blue()), float(picker_->alpha()), ""});
            return SyncReturn::Handled;
        });

        picker_->setSwatchesVisible(true);
        swatches_ = picker_->createOwned<SwatchPaletteController>(document_, picker_->swatchStrip());
        connect(swatches_->onUse, [this](SwatchPaletteController&, const Swatch& swatch) {
            if (swatch.gradient) {
                onRefused(*this, "A gradient swatch paints a whole fill or stroke: use it from the colour card or the Swatches tab");
            } else if (swatch.link != 0 && graph_ == nullptr) {
                useLinkedSwatch(swatch);
            } else {
                picker_->applyColor(swatch.r, swatch.g, swatch.b, swatch.a);
            }
            return SyncReturn::Handled;
        });
        connect(swatches_->onMessage, [this](SwatchPaletteController&, const std::string& message) {
            onRefused(*this, message);
            return SyncReturn::Handled;
        });
    }

    bool NodePanel::colorPickerOpen() const {
        return picker_ != nullptr && picker_->isVisible();
    }

    bool NodePanel::useRecentColor(std::size_t index) {
        const std::vector<Swatch>& recent = document_.recentColors();
        if (!colorPickerOpen() || index >= recent.size()) {
            return false;
        }
        const Swatch swatch = recent[index];   // applying it reorders the list
        picker_->applyColor(swatch.r, swatch.g, swatch.b, swatch.a);
        return true;
    }

    void NodePanel::closeColorPicker() {
        if (picker_ != nullptr && picker_->isVisible()) {
            picker_->setVisible(false);
            if (View* parent = picker_->parent()) {
                parent->style().markDirty();
            }
        }
        pickerBefore_.reset();
    }

    void NodePanel::toggleColorPicker(std::size_t row) {
        if (row < entries_.size() && entries_[row].isColor()) {
            openColorPicker(node_, entries_[row]);
        }
    }

    bool NodePanel::pickerValid() const {
        if (!pickerNode_.valid() || !graph().hasNode(pickerNode_)) {
            return false;
        }
        if (pickerStop_) {
            return pickerNode_ == node_ && gradientSection_->gradientShown();
        }
        const jitnodes::Node& shown = graph().node(pickerNode_);
        return shown.hasFloat(pickerEntry_.r) && shown.hasFloat(pickerEntry_.g) && shown.hasFloat(pickerEntry_.b);
    }

    void NodePanel::showPicked() {
        if (pickerStop_) {
            return;   // the section shows it
        }
        for (std::size_t row = 0; pickerNode_ == node_ && row < entries_.size(); ++row) {
            if (entries_[row].isColor() && entries_[row].name == pickerEntry_.name) {
                fillRow(row);
                return;
            }
        }
        symbolSection_->show(graph_ == nullptr ? node_ : kNoNode);
    }

    void NodePanel::openColorPicker(const NodeRef& node, const Entry& entry) {
        if (picker_ == nullptr || !node.valid() || !graph().hasNode(node)) {
            return;
        }
        if (colorPickerOpen() && !pickerStop_ && pickerNode_ == node && pickerEntry_.name == entry.name) {
            closeColorPicker();
            return;
        }
        pickerNode_ = node;
        pickerEntry_ = entry;
        pickerStop_ = false;
        showPicker();
    }

    void NodePanel::toggleStopPicker() {
        if (picker_ == nullptr || !gradientSection_->gradientShown()) {
            return;
        }
        if (colorPickerOpen() && pickerStop_) {
            closeColorPicker();
            return;
        }
        pickerNode_ = node_;
        pickerEntry_ = Entry();
        pickerEntry_.name = "Gradient";
        pickerStop_ = true;
        showPicker();
    }

    void NodePanel::showPicker() {
        if (View* parent = picker_->parent()) {
            const Rect bounds = picker_->bounds();
            picker_->setBounds(Rect((std::max)(10.0f, parent->bounds().width() - bounds.width() - 10.0f), 10.0f, bounds.width(), bounds.height()));
            parent->style().markDirty();
        }
        picker_->setVisible(true);
        swatches_->refresh();   // New and Open change the palettes without telling the strip
        syncPicker();
    }

    void NodePanel::syncPicker() {
        if (!colorPickerOpen()) {
            return;
        }
        if (!pickerValid()) {
            closeColorPicker();
            return;
        }
        if (pickerStop_) {
            const GradientStop& stop = gradientSection_->stop();
            picker_->setColor(stop.r, stop.g, stop.b, stop.a, true);
            swatches_->setCurrent(Swatch{stop.r, stop.g, stop.b, stop.a, ""});
            return;
        }
        const Entry& entry = pickerEntry_;
        const jitnodes::Node& shown = graph().node(pickerNode_);
        const bool hasAlpha = !entry.a.empty();
        picker_->setColor(shown.getFloat(entry.r), shown.getFloat(entry.g), shown.getFloat(entry.b), hasAlpha ? shown.getFloat(entry.a) : 1.0, hasAlpha);
        swatches_->setCurrent(Swatch{float(picker_->red()), float(picker_->green()), float(picker_->blue()), float(picker_->alpha()), ""});
    }

    void NodePanel::makeRampEditor() {
        rampCard_ = new RampEditorCard();
        pickerHost_.addChild(rampCard_);
        connect(rampCard_->onGestureStarted, [this](RampEditorCard&) {
            rampBefore_ = graph().snapshotGraph();
            return SyncReturn::Handled;
        });
        connect(rampCard_->onChanged, [this](RampEditorCard&, const std::string& text) {
            if (rampRow_ < entries_.size() && entries_[rampRow_].isRamp() &&node_.valid() && graph().hasNode(node_)) {
                graph().setGraphStringLive(node_, entries_[rampRow_].name, text);
                fillRow(rampRow_);
                onEdited(*this);
            }
            return SyncReturn::Handled;
        });
        connect(rampCard_->onGestureFinished, [this](RampEditorCard&) {
            if (rampBefore_ && rampRow_ < entries_.size()) {
                graph().commitGraphEdit(*rampBefore_, "Change " + entries_[rampRow_].name);
            }
            rampBefore_.reset();
            return SyncReturn::Handled;
        });
    }

    void NodePanel::closeRampEditor() {
        if (rampCard_ != nullptr) {
            rampCard_->close();
        }
        rampBefore_.reset();
    }

    void NodePanel::toggleRampEditor(std::size_t row) {
        if (row >= entries_.size() || !entries_[row].isRamp() ||!node_.valid() || !graph().hasNode(node_)) {
            return;
        }
        if (rampEditorOpen() && rampRow_ == row) {
            closeRampEditor();
            return;
        }
        const std::string& stored = graph().node(node_).getString(entries_[row].name);
        if (!jitnodes::Ramp::parentReference(stored).empty()) {
            closeRampEditor();
            onRefused(*this, entries_[row].name + " follows " + stored + "; edit that ramp on the node around this one");
            return;
        }
        if (rampCard_ == nullptr) {
            makeRampEditor();
        }
        rampRow_ = row;
        rampCard_->open(graph().node(node_).name() + " / " + entries_[row].name, graph().node(node_).getString(entries_[row].name));
        rampCard_->setGhost(rampGhost());
        const Rect size = rampCard_->bounds();
        const float hostWidth = pickerHost_.bounds().width();
        rampCard_->moveTo((std::max)(10.0f, hostWidth - size.width() - 10.0f), 10.0f);
    }

    void NodePanel::syncRampEditor() {
        if (!rampEditorOpen()) {
            return;
        }
        if (rampRow_ >= entries_.size() || !entries_[rampRow_].isRamp() || !node_.valid() || !graph().hasNode(node_) ||
            !jitnodes::Ramp::parentReference(graph().node(node_).getString(entries_[rampRow_].name)).empty()) {
            closeRampEditor();
            return;
        }
        rampCard_->showText(graph().node(node_).getString(entries_[rampRow_].name));
        rampCard_->setGhost(rampGhost());
    }

    bool NodePanel::promoteShown(std::size_t row) const {
        return row < entries_.size() && row < rows_.size() && rows_[row].rampPromote->isVisible();
    }

    void NodePanel::promoteRamp(std::size_t row) {
        if (!promoteShown(row)) {
            return;
        }
        closeRampEditor();
        try {
            graph().promoteRamp(node_, entries_[row].name);
            onEdited(*this);
        } catch (const std::exception& error) {
            onRefused(*this, error.what());
        }
        show(node_);
    }

    std::vector<double> NodePanel::rampGhost() const {
        std::vector<double> positions;
        if (!node_.valid() || !graph().hasNode(node_)) {
            return positions;
        }
        const jitnodes::Node& shown = graph().node(node_);
        if (shown.typeName() != "remap") {
            return positions;
        }
        const jitnodes::Network* net = graph().findNetwork(node_.scope);
        if (net == nullptr) {
            return positions;
        }
        const jitnodes::NodeId source = net->inputOf(node_.id, 0);
        const float inMin = shown.getFloat("inMin"), inMax = shown.getFloat("inMax");
        if (source == jitnodes::invalidNodeId || !(inMax != inMin)) {
            return positions;
        }
        try {
            const jitnodes::GeometryHandle geometry = const_cast<NodePanel*>(this)->graph().cook(NodeRef{node_.scope, source});
            const jitnodes::AlignedArray<float>* values = geometry ? geometry->findPointAttrib(shown.getString("attribute")) : nullptr;
            if (values == nullptr || geometry->primitiveCount() == 0) {
                return positions;
            }
            const jitnodes::PrimPoints last = geometry->primPoints(geometry->primitives().back());
            const std::uint32_t step = std::max<std::uint32_t>(1, last.size() / 200);
            for (std::uint32_t i = 0; i < last.size(); i += step) {
                positions.push_back(double((*values)[last[i]] - inMin) / double(inMax - inMin));
            }
            if ((last.size() - 1) % step != 0) {
                positions.push_back(double((*values)[last.back()] - inMin) / double(inMax - inMin));
            }
        } catch (const std::exception&) {
            positions.clear();
        }
        return positions;
    }

    void NodePanel::commitRamp(std::size_t row, const std::string& text) {
        const std::string problem = jitnodes::Ramp::parentReference(text).empty() ? jitnodes::Ramp::check(text) : std::string();
        if (!problem.empty()) {
            onRefused(*this, problem);
            show(node_);
            return;
        }
        if (text != graph().node(node_).getString(entries_[row].name)) {
            graph().setGraphString(node_, entries_[row].name, text);
        }
        onEdited(*this);
        show(node_);
    }

    void NodePanel::applyPicker() {
        if (!pickerValid()) {
            return;
        }
        if (pickerStop_) {
            gradientSection_->setStopColorLive(Color(float(picker_->red()), float(picker_->green()), float(picker_->blue()), float(picker_->alpha())));
            return;
        }
        const Entry& entry = pickerEntry_;
        swatchlinks::untie(graph().node(pickerNode_), entry.name);   // a linked swatch's use ties the colour again when the gesture ends
        graph().setGraphFloatLive(pickerNode_, entry.r, float(picker_->red()));
        graph().setGraphFloatLive(pickerNode_, entry.g, float(picker_->green()));
        graph().setGraphFloatLive(pickerNode_, entry.b, float(picker_->blue()));
        if (!entry.a.empty()) {
            graph().setGraphFloatLive(pickerNode_, entry.a, float(picker_->alpha()));
        }
        showPicked();
        onEdited(*this);
    }

    // A linked swatch ties the row as plain values (SketchDocument::tieSwatch), never as keys; an animated row asks first.
    void NodePanel::useLinkedSwatch(const Swatch& swatch) {
        if (!pickerValid()) {
            return;
        }
        if (pickerStop_) {
            try {
                document_.tieStopSwatch(pickerNode_, gradientSection_->bar().selected(), swatch.link);
            } catch (const std::exception& error) {
                onRefused(*this, error.what());
                return;
            }
            document_.noteRecentColor(Swatch{swatch.r, swatch.g, swatch.b, swatch.a, ""});
            onEdited(*this);
            show(node_);
            return;
        }
        const Entry& entry = pickerEntry_;
        const jitnodes::Node& target = document_.node(pickerNode_);
        const bool animated = swatchlinks::animated(target, entry.name);
        if (animated) {
            bool clear = false;
            const std::string row = target.name() + "'s " + entry.name;
            onAskClearAnimation.syncCallFirst(*this, row + " has keys or an expression. Tying it to the swatch " +
                                                         (swatch.name.empty() ? std::string() : "\"" + swatch.name + "\" ") +
                                                         "clears them.\n\nClear the animation and tie it?", clear);
            if (!clear) {
                return;
            }
        }
        try {
            document_.tieSwatch(pickerNode_, entry.name, swatch.link, animated);
        } catch (const std::exception& error) {
            onRefused(*this, error.what());
            return;
        }
        picker_->setColor(swatch.r, swatch.g, swatch.b, swatch.a, !entry.a.empty());
        swatches_->setCurrent(swatch);
        document_.noteRecentColor(Swatch{swatch.r, swatch.g, swatch.b, swatch.a, ""});
        showPicked();
        onEdited(*this);
    }

    std::string NodePanel::colorText(float r, float g, float b) {
        const auto byte = [](float v) { return unsigned(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
        char text[16];
        std::snprintf(text, sizeof(text), "#%02X%02X%02X", byte(r), byte(g), byte(b));
        return text;
    }

    std::string NodePanel::colorText(float r, float g, float b, float a) {
        const auto byte = [](float v) { return unsigned(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
        char text[16];
        std::snprintf(text, sizeof(text), "#%02X%02X%02X%02X", byte(r), byte(g), byte(b), byte(a));
        return text;
    }

    bool NodePanel::parseColor(const std::string& text, float& r, float& g, float& b, float& a, bool& hasAlpha) {
        std::string digits = text;
        digits.erase(std::remove_if(digits.begin(), digits.end(), [](unsigned char c) { return std::isspace(c) != 0; }), digits.end());
        if (!digits.empty() && digits[0] == '#') {
            digits.erase(0, 1);
        }
        if ((digits.size() != 6 && digits.size() != 8) || !std::all_of(digits.begin(), digits.end(), [](unsigned char c) { return std::isxdigit(c) != 0; })) {
            return false;
        }
        hasAlpha = digits.size() == 8;
        const unsigned long value = std::strtoul(digits.c_str(), nullptr, 16);
        const unsigned long rgb = hasAlpha ? value >> 8 : value;
        r = float((rgb >> 16) & 0xFFu) / 255.0f;
        g = float((rgb >> 8) & 0xFFu) / 255.0f;
        b = float(rgb & 0xFFu) / 255.0f;
        if (hasAlpha) {
            a = float(value & 0xFFu) / 255.0f;
        }
        return true;
    }

    void NodePanel::setParam(std::size_t row, const std::string& text) {
        if (row < rows_.size()) {
            rows_[row].field->setText(utf8ToUtf16(text));
        }
        commitParam(row);
    }

    void NodePanel::themeChanged() {
        Panel::themeChanged();
        for (std::size_t row = 0; row < rows_.size() && row < entries_.size(); ++row) {
            const bool keyable = node_.valid() && graph().hasNode(node_) && paramDraggable(row);
            colourParamField(*rows_[row].field, keyable ? driveOf(graph(), node_, entries_[row].name) : ParamDrive::Plain);
        }
    }

    void NodePanel::toggleParamKey(std::size_t row) {
        if (row >= entries_.size() || !paramDraggable(row) || !keyStateOf(graph(), node_, entries_[row].name).has_value()) {
            return;
        }
        try {
            graph().toggleGraphKey(node_, entries_[row].name);
            onEdited(*this);
        } catch (const std::exception& error) {
            onRefused(*this, error.what());
        }
        show(node_);
    }

    bool NodePanel::hasScrubKey(std::size_t row) const {
        if (row >= entries_.size()) {
            return false;
        }
        const Entry& entry = entries_[row];
        return entry.isColor() || (entry.kind == jitnodes::ParamKind::scalar && entry.choices.empty());
    }

    std::string NodePanel::paramScrubKeys(std::size_t row) const {
        if (!hasScrubKey(row) || !node_.valid() || !graph().hasNode(node_)) {
            return std::string();
        }
        return ownScrubKeys(graph().node(node_), entries_[row].name);
    }

    void NodePanel::setParamScrubKeys(std::size_t row, const std::string& keys) {
        if (!hasScrubKey(row) || !node_.valid() || !graph().hasNode(node_)) {
            return;
        }
        const std::string before = paramScrubKeys(row);
        const std::string why = setOwnScrubKeys(graph(), node_, entries_[row].name, keys);
        if (!why.empty()) {
            onRefused(*this, why);
        } else if (paramScrubKeys(row) != before) {
            onEdited(*this);
        }
        show(node_);
    }

    void NodePanel::commitParam(std::size_t row) {
        if (row >= rows_.size() || row >= entries_.size() || !node_.valid() || !graph().hasNode(node_)) {
            return;
        }
        const std::string text = utf16ToUtf8(rows_[row].field->text());
        if (entries_[row].isRamp()) {
            commitRamp(row, text);
            return;
        }
        if (entries_[row].isColor()) {
            const Entry& entry = entries_[row];
            float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
            bool hasAlpha = false;
            if (!parseColor(text, r, g, b, a, hasAlpha)) {
                onRefused(*this, "'" + text + "' is not a colour (use #RRGGBB or #RRGGBBAA)");
                show(node_);
                return;
            }
            std::map<std::string, float> values = {{entry.r, r}, {entry.g, g}, {entry.b, b}};
            if (hasAlpha && !entry.a.empty()) {
                values[entry.a] = a;
            }
            const jitnodes::GraphSnapshot before = graph().snapshotGraph();
            for (const auto& [name, value] : values) {
                graph().setGraphFloatLive(node_, name, value);
            }
            swatchlinks::untie(graph().node(node_), entry.name);   // a colour typed by hand is no longer the swatch's
            graph().commitGraphEdit(before, "Change " + entry.name);
        } else if (paramDraggable(row)) {
            const Entry& entry = entries_[row];
            if (text == paramFieldText(graph(), node_, entry.name, [this, &entry](double value) { return displayText(entry, value); })) {
                show(node_);   // the text is what the row already shows; parsing it back would round the stored value
                return;
            }
            const auto parse = [this, &entry](const std::string& typed, double& number) {
                if (!units::parseQuantity(typed, entry.quantity, document_.units(), double(document_.ppi()), number)) {
                    return false;
                }
                const double limited = clampTo(entry, number);
                if (limited != number) {
                    onRefused(*this, entry.name + " is limited to " + limitText(entry));
                    number = limited;
                }
                return true;
            };
            const std::string refused = applyParamText(graph(), node_, entry.name, text, parse);
            if (!refused.empty()) {
                onRefused(*this, refused);
                show(node_);
                return;
            }
        } else {
            if (text == displayText(entries_[row], double(graph().node(node_).getFloat(entries_[row].name)))) {
                show(node_);   // the text is what the row already shows; parsing it back would round the stored value
                return;
            }
            double number = 0.0;
            if (!units::parseQuantity(text, entries_[row].quantity, document_.units(), double(document_.ppi()), number)) {
                onRefused(*this, "'" + text + "' is not a number");
                show(node_);
                return;
            }
            const double limited = clampTo(entries_[row], number);
            if (limited != number) {
                onRefused(*this, entries_[row].name + " is limited to " + limitText(entries_[row]));
            }
            try {
                graph().setGraphParam(node_, entries_[row].name, float(limited));
            } catch (const LayerRefusal&) {
                show(node_);   // the document reported it
                return;
            }
        }
        onEdited(*this);
        show(node_);
    }

    std::string NodePanel::title() const {
        const Label* l = label("graphPropsTitle");
        return l != nullptr ? l->text() : "";
    }

    std::string NodePanel::kind() const {
        const Label* l = label("graphPropsKind");
        return l != nullptr ? l->text() : "";
    }

    std::string NodePanel::name() const {
        const TextField* f = field("graphNameField");
        return f != nullptr ? utf16ToUtf8(f->text()) : "";
    }

    std::string NodePanel::tagsText() const {
        const TextField* f = field("graphTagsField");
        return f != nullptr ? utf16ToUtf8(f->text()) : "";
    }

    std::string NodePanel::paramCaption(std::size_t row) const {
        return row < entries_.size() ? entries_[row].name : "";
    }

    std::string NodePanel::paramValue(std::size_t row) const {
        return row < entries_.size() && row < rows_.size() ? utf16ToUtf8(rows_[row].field->text()) : "";
    }

    bool NodePanel::paramDraggable(std::size_t row) const {
        return row < entries_.size() && entries_[row].kind == jitnodes::ParamKind::scalar && node_.valid() && graph().hasNode(node_) &&
               graph().node(node_).hasFloat(entries_[row].name);
    }

    bool NodePanel::paramShown(std::size_t row) const {
        return row < entries_.size() && row < rows_.size() && (rows_[row].field->isVisible() || rows_[row].choice->isVisible());
    }

}
