#pragma once

#include "curvy/document/noderef.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/transformtarget.h"

#include <newui/color.h>

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace jitnodes {
    class Node;
}

namespace curvy {

    class GraphDocument;

    // One number a held key scrubs (docs/shell-plan.md S5), read from a `scrub:<key>` parameter tag. Values are in the unit shown to the
    // person (a 0..1 parameter as percent, a hue in degrees); `scale` turns a stored value into a shown one. The tags:
    //   scrub:<key>              the key, one letter or digit. On the r, g or b channel of a kind:color group, scrub:H / S / B is the group's
    //                            hue, saturation or brightness; on its alpha channel the key scrubs alpha.
    //   scrubName:<label>        what the chip and the card call it (default: the parameter's name, capitalised).
    //   scrubRange:<lo>,<hi>     the range a scrub keeps to (either side may be empty); default min: / max: tags, then floatMinimum / floatMaximum.
    //   scrubRate:<step>         how much one pixel of travel changes the stored value; default the unit:<step> tag, then 1.
    //   snaps:<a>,<b>,...        what Shift snaps to, stored values.
    // Where an entry shows. Default: as the chain gives it (defaultScrubParts). Gap, Glyph and Text (both of those) are a text's.
    enum class ScrubParts { Default, Outline, Fill, Both, Gap, Glyph, Text };

    // A stroke node's entries show on the outline, a fill node's on the fill, a Text node's on its gaps and letters, the other nodes' on both.
    ScrubParts defaultScrubParts(const std::string& nodeType);
    // A letter is filled, so what shows on a fill (or on both) shows on it too; a gap shows only what names it.
    bool scrubShowsOn(ScrubParts shows, ShapePart part);
    // Whether some part shows both.
    bool scrubPartsMeet(ScrubParts a, ScrubParts b);
    // "outline", "fill", "both", "gap", "glyph", "text"; "" for Default.
    const char* scrubPartsName(ScrubParts parts);
    std::optional<ScrubParts> scrubPartsNamed(const std::string& name);

    // @reflect ignore=true
    struct ScrubEntry {
        // Kerning and Font are what a Text node's `kerning` and `font` give, Stop (a gradient stop's offset) what a fill's or stroke's `stops`
        // gives; a template names them as Value.
        enum class Channel { Value, Hue, Saturation, Brightness, Kerning, Font, Stop };

        char key = 0;
        std::string label;
        NodeRef node;
        std::string param;   // Value: the parameter; a colour channel: the group (as in group:<name>)
        Channel channel = Channel::Value;
        std::optional<double> minimum;
        std::optional<double> maximum;
        double rate = 1.0;   // shown units per pixel
        double scale = 1.0;
        std::string unit;    // " pt", "%", "\xC2\xB0" or empty
        int digits = 0;
        std::vector<double> snaps;
        bool expression = false;   // an expression drives it, so a scrub would not stick: not scrubbed
        ScrubParts part = ScrubParts::Default;
        // DG-45: a move, rotate or scale parameter (transformParamNames) of a transform: which one it writes (the chip shows it); None for
        // any other parameter.
        enum class Transform { None, Local, Object };
        Transform transform = Transform::None;
        std::optional<std::size_t> character;   // Kerning: whose gap (TextCarets::Gap::character); without it there is nothing to write
        std::size_t stop = 0;                   // Stop: which one (chooseStop)
        std::vector<std::string> choices;       // Font: the families; the value is an index
        std::string refusal;                    // why it cannot be scrubbed now ("Leading needs two lines"); empty when it can

        bool isColor() const { return channel == Channel::Hue || channel == Channel::Saturation || channel == Channel::Brightness; }
        // Stop: the one to scrub, or the last when there are fewer; it keeps between its neighbours.
        void chooseStop(const GraphDocument& document, std::size_t index);
        // The value kept in range and, when `snap`, moved to the nearest snap.
        double fit(double value, bool snap) const;
        // "2.5 pt", "40%".
        std::string format(double value) const;
    };

    // One entry of a node type in a scrub set (Resources/scrubs.json5, docs/scrub-designer-plan.md 4.2): what a scrub:<key> tag with its
    // scrubName, scrubRange, scrubRate and snaps tags says, for every node of the type. Values are stored values, as in the tags; a field left
    // out falls back as the tags do (name from the parameter, range from min: / max: then floatMinimum / floatMaximum, rate from unit:).
    // @reflect ignore=true
    struct ScrubTemplate {
        char key = 0;        // 0: kept, but its key taken away, so it is not offered
        std::string param;   // Value: the parameter; a colour channel: the group (as in group:<name>)
        ScrubEntry::Channel channel = ScrubEntry::Channel::Value;
        std::optional<std::string> name;
        bool hasRange = false;   // low and high given (either may be open), in place of min: / max:
        std::optional<double> low;
        std::optional<double> high;
        std::optional<double> rate;
        std::optional<double> scale;
        std::optional<std::string> unit;
        std::optional<int> digits;
        std::optional<std::vector<double>> snaps;
        ScrubParts part = ScrubParts::Default;

        // What an override names it by: the parameter, or the group and channel ("color_hue": json5 keys are identifiers).
        std::string id() const;
    };

    // The parameters that are not numbers and can still be scrubbed: a Text node's `kerning` and `font`, a fill's or stroke's `stops`.
    std::vector<std::string> scrubStringParams(const jitnodes::Node& node);

    // Node type (jitnodes' Node::typeName()) -> its entries in chip order.
    using ScrubTypes = std::map<std::string, std::vector<ScrubTemplate>>;

    // What a template gives on `node` (a node of its type): the entry the chip and the card use, with the fields the template leaves out
    // taken from the parameter's tags. The entry names no node. `node` must have what the template names (a ScrubSet only keeps such).
    ScrubEntry scrubEntryFrom(const jitnodes::Node& node, const ScrubTemplate& t);

    // The entries of one node: its own parameter tags first (scrub:<key> declared or added by a person), in parameter order, then its type's
    // entries from the document's scrub types (GraphDocument::scrubTypes); an own tag with the same key as a type's entry takes its place.
    std::vector<ScrubEntry> scrubEntriesOf(const GraphDocument& document, const NodeRef& node);

    // What a part of the shape that `node` belongs to scrubs, in chain order: the stroke nodes' entries for the outline, the fill nodes' for the
    // fill, and the shape's other nodes (generator, transforms) for both. Of two entries with one key, the one later in the chain wins. On a
    // letter of a text without a visible fill the stroke's entries take the fill's place.
    std::vector<ScrubEntry> scrubEntries(const GraphDocument& document, const NodeRef& node, ShapePart part);
    // DG-45: the same, for the Select tool's mode. Local: as above, the entries on the shape's transform node marked Transform::Local. Object:
    // the transform entries (move, rotate, scale: transformParamNames) write the object transform the handles write (transformObjectOf: the
    // shape object, a group, a layer, an asset instance) instead of the local transform: the object's own transform entries, then the local
    // transform's keys, then the `transform` type's (Resources/scrubs.json5), each on the object's parameter of the same name (its keys,
    // auto-key and expression as that parameter's), marked Transform::Object and placed last (the object transform comes after the look, so
    // a look's entry with the same key gives way). No object (refused): the transform entries go. Other entries are as in Local mode.
    std::vector<ScrubEntry> scrubEntries(const GraphDocument& document, const NodeRef& node, ShapePart part, TransformMode mode);

    // A node's own scrub keys (the Node panel's key field, docs/scrub-designer-plan.md stage 4). `name` is a float parameter, or a kind:color
    // group: a parameter has at most one key (a letter or digit), a group any of H, S and B (its hue, saturation, brightness), in that order.
    std::string ownScrubKeys(const jitnodes::Node& node, const std::string& name);
    // Makes `keys` (case ignored; "" takes them away) the scrub:<key> tags of the parameter, or of the group (kept on its r channel, taken off
    // g and b), keeping the node's other tags; one undo step (GraphDocument::setGraphTags), saved with the document. Returns why it refused,
    // changing nothing: no such parameter or group, a key that is not one letter or digit (H, S, B for a group), or a key another parameter of
    // the node already has as its own.
    std::string setOwnScrubKeys(GraphDocument& document, const NodeRef& node, const std::string& name, const std::string& keys);
    // The entries the own scrub tags of the nodes in `shape`'s chain give (SelectionModel::chainOf, in flow order): what one shape adds to its
    // types' keys. Empty for an object or a node the document does not have.
    std::vector<ScrubEntry> ownScrubEntries(const GraphDocument& document, const NodeRef& shape);

    // The entry's value now (at the document's current time), in shown units. For a colour channel: that channel of the colour's HSB.
    double scrubValue(GraphDocument& document, const ScrubEntry& entry);
    // The colour of a colour entry's group now, from its r, g, b (and alpha).
    newui::Color scrubColor(GraphDocument& document, const ScrubEntry& entry);
    // Writes a shown value through GraphDocument::writeGraphFloat (a keyed parameter, or any while auto-key is on, gets a key at the current
    // time), without an undo step or an onGraphChanged. A colour channel changes `start`'s hue, saturation or brightness only and writes r, g, b
    // together (so a grey keeps its hue while it is scrubbed through), and unties the group from a linked swatch.
    void writeScrubValue(GraphDocument& document, const ScrubEntry& entry, double value, const newui::HSVColor& start);

}
