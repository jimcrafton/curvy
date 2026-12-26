#include "curvy/ui/scripting/pythonhighlight.h"
#include "testowner.h"

#include <newui/textstyle.h>

#include <gtest/gtest.h>

namespace {

    // The name of the last range covering the character at `offset` ("" when none).
    std::string styleAt(const std::vector<newui::text::TextStyleRange>& ranges, std::size_t offset) {
        std::string found;
        for (const auto& range : ranges) {
            if (offset >= range.start && offset < range.start + range.length) {
                found = range.style;
            }
        }
        return found;
    }

    std::string styleOf(const std::u16string& text, const std::u16string& word, std::size_t occurrence = 0) {
        std::size_t at = 0;
        for (std::size_t i = 0; i <= occurrence; ++i) {
            at = text.find(word, i == 0 ? 0 : at + 1);
            if (at == std::u16string::npos) {
                return "<not found>";
            }
        }
        return styleAt(curvy::pythonStyleRanges(text), at);
    }

}

TEST(PythonHighlight, keywordsNamesStringsNumbersAndComments) {
    const std::u16string text = u"def run(x):\n    return \"hi\" + 42  # note\n";
    EXPECT_EQ(styleOf(text, u"def"), "keyword");
    EXPECT_EQ(styleOf(text, u"run"), "definition");
    EXPECT_EQ(styleOf(text, u"x"), "identifier");
    EXPECT_EQ(styleOf(text, u"return"), "keyword");
    EXPECT_EQ(styleOf(text, u"\"hi\""), "string");
    EXPECT_EQ(styleOf(text, u"42"), "number");
    EXPECT_EQ(styleOf(text, u"# note"), "comment");
}

TEST(PythonHighlight, constantsDecoratorsAndClassNames) {
    const std::u16string text = u"@staticmethod\nclass Shape:\n    ok = True or None\n";
    EXPECT_EQ(styleOf(text, u"@staticmethod"), "decorator");
    EXPECT_EQ(styleOf(text, u"Shape"), "definition");
    EXPECT_EQ(styleOf(text, u"True"), "constant");
    EXPECT_EQ(styleOf(text, u"None"), "constant");
    EXPECT_EQ(styleOf(text, u"or"), "keyword");
}

TEST(PythonHighlight, aTripleQuotedStringCarriesAcrossLines) {
    const std::u16string text = u"s = \"\"\"first\nsecond def\n\"\"\"\nx = 1\n";
    EXPECT_EQ(styleOf(text, u"first"), "string");
    EXPECT_EQ(styleOf(text, u"second"), "string");
    EXPECT_EQ(styleOf(text, u"def"), "string");   // a word inside the string is not a keyword
    EXPECT_EQ(styleOf(text, u"x"), "identifier");
}

TEST(PythonHighlight, stringPrefixesAndEscapes) {
    const std::u16string text = u"a = rb'\\' q'\n";
    EXPECT_EQ(styleOf(text, u"rb"), "string");   // the prefix belongs to the string
    const std::u16string escaped = u"s = 'it\\'s' + tail\n";
    EXPECT_EQ(styleOf(escaped, u"s'"), "string");   // the escaped quote does not end it
    EXPECT_EQ(styleOf(escaped, u"tail"), "identifier");
}

TEST(PythonHighlight, aStringContinuedByABackslashKeepsGoing) {
    const std::u16string text = u"s = 'one \\\ntwo'\nx = 1\n";
    EXPECT_EQ(styleOf(text, u"two"), "string");
    EXPECT_EQ(styleOf(text, u"x"), "identifier");
}

TEST(PythonHighlight, anUnterminatedStringGetsASquiggleAndEndsAtTheLine) {
    const std::u16string text = u"s = 'oops\nx = 1\n";
    const auto ranges = curvy::pythonStyleRanges(text);
    bool problem = false;
    for (const auto& range : ranges) {
        problem = problem || range.style == "problem";
    }
    EXPECT_TRUE(problem);
    EXPECT_EQ(styleOf(text, u"x"), "identifier");
}

TEST(PythonHighlight, numbersInTheirForms) {
    const std::u16string text = u"a = 0x1F + 1_000 + 3.14e-2 + 2j + .5 + 0b101\n";
    for (const char16_t* number : {u"0x1F", u"1_000", u"3.14e-2", u"2j", u".5", u"0b101"}) {
        EXPECT_EQ(styleOf(text, number), "number");
    }
}

TEST(PythonHighlight, emptyTextHasNothing) {
    EXPECT_TRUE(curvy::pythonStyleRanges(u"").empty());
    EXPECT_TRUE(curvy::pythonFolds(u"").empty());
}

TEST(PythonIndent, aColonAddsALevelAndOtherLinesKeepTheirs) {
    EXPECT_EQ(curvy::pythonNewLineIndent(u"def f():"), u"    ");
    EXPECT_EQ(curvy::pythonNewLineIndent(u"    if x:  # note"), u"        ");
    EXPECT_EQ(curvy::pythonNewLineIndent(u"    x = 1"), u"    ");
    EXPECT_EQ(curvy::pythonNewLineIndent(u"\tfoo:"), u"\t    ");
    EXPECT_EQ(curvy::pythonNewLineIndent(u""), u"");
}

TEST(PythonIndent, aColonInsideAStringOrCommentIsNotABlock) {
    EXPECT_EQ(curvy::pythonNewLineIndent(u"s = 'a:'"), u"");
    EXPECT_EQ(curvy::pythonNewLineIndent(u"x = 1  # why:"), u"");
    EXPECT_EQ(curvy::pythonNewLineIndent(u"d = {'a':"), u"");   // a dictionary entry, but it is brackets that continue it, not a block
}

TEST(PythonIndent, aLineThatLeavesTheBlockOutdentsTheNextOne) {
    EXPECT_EQ(curvy::pythonNewLineIndent(u"        return x"), u"    ");
    EXPECT_EQ(curvy::pythonNewLineIndent(u"    pass"), u"");
    EXPECT_EQ(curvy::pythonNewLineIndent(u"    raise ValueError()"), u"");
    EXPECT_EQ(curvy::pythonNewLineIndent(u"return"), u"");   // already at the left edge
    EXPECT_EQ(curvy::pythonNewLineIndent(u"    if x: return 1"), u"    ");   // does not start with return
}

TEST(PythonIndent, theIndentWidthIsTheCallers) {
    EXPECT_EQ(curvy::pythonNewLineIndent(u"def f():", 2), u"  ");
    EXPECT_EQ(curvy::pythonNewLineIndent(u"    if x:", 8), u"            ");
    EXPECT_EQ(curvy::pythonNewLineIndent(u"    return 1", 2), u"  ");
}

TEST(PythonStyles, everyListedSyntaxStyleHasAColourInBothLooks) {
    ASSERT_EQ(10u, curvy::pythonSyntaxStyles().size());
    for (const auto& style : curvy::pythonSyntaxStyles()) {
        EXPECT_NE(0u, curvy::pythonDefaultColor(style.name, true)) << style.name;   // none of the dark look's colours is black
    }
    EXPECT_NE(0u, curvy::pythonDefaultColor("keyword", false));
    EXPECT_EQ(0u, curvy::pythonDefaultColor("operator", false)) << "black is a real colour, so 0 does not mean 'no such style' in the light look";
    EXPECT_EQ(0u, curvy::pythonDefaultColor("nonsense", true));
    EXPECT_NE(curvy::pythonDefaultColor("background", true), curvy::pythonDefaultColor("background", false));
}

TEST(PythonStyles, theSheetHasTheLooksColoursExceptWhereTheUserChoseOne) {
    TestOwner owner;
    newui::TextStyleSheet* plain = curvy::pythonStyleSheet(true);
    owner.component().addComponent(plain);
    newui::TextStyleSheet* custom = curvy::pythonStyleSheet(true, {{"keyword", 0xFF8800}});
    owner.component().addComponent(custom);
    ASSERT_NE(nullptr, plain->style("keyword"));
    ASSERT_NE(nullptr, custom->style("keyword"));
    EXPECT_NE(plain->style("keyword")->color(), custom->style("keyword")->color());
    EXPECT_EQ(plain->style("string")->color(), custom->style("string")->color());
    EXPECT_NE(nullptr, custom->style("problem")) << "the squiggle style is always there";
}

TEST(PythonFolds, aBlockFoldsFromItsHeaderToItsLastLine) {
    const std::u16string text = u"def f(a):\n    if a:\n        return 1\n    return 2\n\nx = 1\n";
    const auto folds = curvy::pythonFolds(text);
    ASSERT_EQ(folds.size(), 2u);
    const std::size_t headerEnd = text.find(u"\n");
    EXPECT_EQ(folds[0].start, headerEnd);
    EXPECT_EQ(folds[0].end(), text.find(u"return 2") + 8);
    EXPECT_EQ(folds[1].start, text.find(u"if a:") + 5);
    EXPECT_EQ(folds[1].end(), text.find(u"return 1") + 8);
    EXPECT_FALSE(folds[0].collapsed);
}

TEST(PythonFolds, anElseStartsItsOwnBlock) {
    const std::u16string text = u"if a:\n    b\nelse:\n    c\n";
    EXPECT_EQ(curvy::pythonFolds(text).size(), 2u);
}

TEST(PythonFolds, aDocstringLineAtColumnZeroDoesNotEndTheBlock) {
    const std::u16string text = u"def f():\n    \"\"\"doc\ntext at column zero\n    \"\"\"\n    return 1\n";
    const auto folds = curvy::pythonFolds(text);
    ASSERT_EQ(folds.size(), 1u);
    EXPECT_EQ(folds[0].end(), text.find(u"return 1") + 8);
}

TEST(PythonFolds, bracketContinuationLinesAreNotBlocks) {
    const std::u16string text = u"x = foo(\n1,\n2)\ndef g():\n    pass\n";
    const auto folds = curvy::pythonFolds(text);
    ASSERT_EQ(folds.size(), 1u);
    EXPECT_EQ(folds[0].start, text.find(u"def g():") + 8);
}

TEST(PythonFolds, anEmptyOrOneLineBlockHasNoFold) {
    EXPECT_TRUE(curvy::pythonFolds(u"def f():\nx = 1\n").empty());
    EXPECT_TRUE(curvy::pythonFolds(u"if a: pass\n").empty());
}

TEST(PythonFolds, trailingBlankLinesAndCommentsAreOutsideTheBlock) {
    const std::u16string text = u"def f():\n    return 1\n\n# after\nx = 2\n";
    const auto folds = curvy::pythonFolds(text);
    ASSERT_EQ(folds.size(), 1u);
    EXPECT_EQ(folds[0].end(), text.find(u"return 1") + 8);
}
