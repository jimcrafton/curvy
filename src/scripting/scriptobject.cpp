#include "scriptmoduleinternal.h"

#include "curvy/document/blendmodes.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/textnode.h"

#include <algorithm>
#include <array>
#include <cctype>

namespace curvy {

    namespace scripting::detail {

        void ScriptLight::set(const std::map<std::string, float>& values) const {
            for (const auto& [name, value] : values) {
                if (!std::isfinite(value)) {
                    throw py::value_error("a light's values are finite numbers");
                }
            }
            const NodeRef inner = document().lightNodeOf(liveNode());
            if (!inner.valid()) {
                throw std::runtime_error("the light no longer exists");
            }
            document().setGraphFloats(inner, values, "Edit Light");
        }

        NodeRef ScriptImage::inner() const {
            (void)node();
            const NodeRef found = document().imageNodeOf(ref());
            if (!found.valid()) {
                throw std::runtime_error("the object is no longer an image");
            }
            return found;
        }

        void ScriptImage::set(const std::map<std::string, float>& values, const std::string& description) const {
            for (const auto& [name, value] : values) {
                if (!std::isfinite(value)) {
                    throw py::value_error("an image's values are finite numbers");
                }
            }
            document().setGraphFloats(inner(), values, description);
        }

        void ScriptImage::setFile(const std::string& path, bool linked) const {
            (void)inner();
            document().setImagePicture({ref()}, pictureFrom(path, linked));
        }

        NodeRef ScriptText::inner() const {
            (void)node();
            const NodeRef found = document().textNodeOf(ref());
            if (!found.valid()) {
                throw std::runtime_error("the text no longer exists");
            }
            return found;
        }

        void ScriptText::setFloat(const std::string& name, float value) const {
            if (!std::isfinite(value)) {
                throw py::value_error("a text's values are finite numbers");
            }
            document().setGraphFloats(inner(), {{name, value}}, "Edit Text");
        }

        void ScriptText::setString(const std::string& name, const std::string& value) const {
            document().setGraphString(inner(), name, value);
        }

        void ScriptText::setReveal(const std::optional<float>& amount) const {
            if (!amount.has_value()) {
                setFloat("revealBy", kRevealAll);
                return;
            }
            if (!std::isfinite(*amount) || *amount < 0.0f) {
                throw py::value_error("how much of a text shows is 0 or more, or None for all of it");
            }
            const float by = textNode().getFloat("revealBy");
            document().setGraphFloats(inner(), {{"revealBy", by != kRevealAll ? by : kRevealCharacters}, {"reveal", *amount}}, "Edit Text");
        }

        void ScriptText::setBox(const std::optional<std::pair<float, float>>& box) const {
            if (!box.has_value()) {
                if (document().isAreaText(ref())) {
                    setFloat("kind", kPointKind);
                }
                return;
            }
            if (document().isPathText(ref())) {
                throw py::value_error("a text is in a box or on a path, not both: set its path to None first");
            }
            if (!std::isfinite(box->first) || !std::isfinite(box->second) || box->first <= 0.0f || box->second <= 0.0f) {
                throw py::value_error("the sides of a text's box are above 0");
            }
            document().setGraphFloats(inner(), {{"kind", kAreaKind}, {"width", box->first}, {"height", box->second}}, "Edit Text");
        }

        namespace {

            // The place at the start of the object that a script gave as a text's path.
            SketchDocument::TextOnPath pathOf(const ScriptObject& text, const py::object& curve) {
                if (!py::isinstance<ScriptObject>(curve)) {
                    throw py::type_error("a text's path is a shape object, or None");
                }
                const ScriptObject& object = curve.cast<const ScriptObject&>();
                if (object.guard() != text.guard()) {
                    throw py::value_error("a text and its path are in the same document");
                }
                SketchDocument::TextOnPath path;
                path.curve = object.liveRef();
                return path;
            }

            const std::array<const char*, 4> kAlignNames = {"left", "centre", "right", "justify"};

            const std::array<const char*, 3> kRevealNames = {"characters", "words", "lines"};   // the Text node's revealBy, from 1

            float revealUnit(const std::string& name) {
                const auto found = std::find(kRevealNames.begin(), kRevealNames.end(), name);
                if (found == kRevealNames.end()) {
                    throw py::value_error("a text is revealed by 'characters', 'words' or 'lines'");
                }
                return float(found - kRevealNames.begin() + 1);
            }

            py::list nodesOf(const ScriptText& text, const std::vector<NodeRef>& refs) {
                py::list nodes;
                for (const NodeRef& ref : refs) {
                    nodes.append(wrapNode(text.document(), ref));
                }
                return nodes;
            }

            void bindImage(py::module_& module) {
                const auto number = [](const char* name) { return [name](const ScriptImage& image) { return image.imageNode().getFloat(name); }; };
                const auto setNumber = [](const char* name) { return [name](const ScriptImage& image, float value) { image.set({{name, value}}, "Edit Image"); }; };
                const auto setSide = [](const char* name) {
                    return [name](const ScriptImage& image, float value) {
                        if (!(value > 0.0f)) {
                            throw py::value_error("an image's width and height are above 0");
                        }
                        image.set({{name, value}}, "Edit Image");
                    };
                };
                py::class_<ScriptImage, ScriptObject>(module, "Image",
                                                      "A picture in a layer or group: a shape object of one Image node. Setting a value is one undo step.")
                    .def_property("x", number("x"), setNumber("x"), "The left side of the whole picture, in points, in the layer or group it is in.")
                    .def_property("y", number("y"), setNumber("y"), "The top of the whole picture, in points, in the layer or group it is in.")
                    .def_property("width", number("width"), setSide("width"), "The width of the whole picture, crop included, in points.")
                    .def_property("height", number("height"), setSide("height"), "The height of the whole picture, crop included, in points.")
                    .def_property("opacity", number("opacity"),
                                  [](const ScriptImage& image, float value) { image.set({{"opacity", std::isfinite(value) ? std::clamp(value, 0.0f, 1.0f) : value}}, "Set Opacity"); },
                                  "0 to 1.")
                    .def_property("smoothing", [](const ScriptImage& image) { return image.imageNode().getFloat("smoothing") >= 0.5f; },
                                  [](const ScriptImage& image, bool on) { image.set({{"smoothing", on ? 1.0f : 0.0f}}, "Set Smoothing"); },
                                  "True: scaled smoothly; False: its pixels stay squares.")
                    .def_property("crop",
                                  [](const ScriptImage& image) {
                                      const jitnodes::Node& node = image.imageNode();
                                      return py::make_tuple(node.getFloat("cropLeft"), node.getFloat("cropTop"), node.getFloat("cropRight"), node.getFloat("cropBottom"));
                                  },
                                  [](const ScriptImage& image, const std::tuple<float, float, float, float>& crop) {
                                      const auto [left, top, right, bottom] = crop;
                                      if (!(left >= 0.0f && top >= 0.0f && right >= 0.0f && bottom >= 0.0f && left + right < 1.0f && top + bottom < 1.0f)) {
                                          throw py::value_error("crop is (left, top, right, bottom), shares of the picture that leave some of it");
                                      }
                                      image.set({{"cropLeft", left}, {"cropTop", top}, {"cropRight", right}, {"cropBottom", bottom}}, "Crop");
                                  },
                                  "(left, top, right, bottom): the share of the picture cut from each side, 0 to 1. What is left stays where it is.")
                    .def_property_readonly("file",
                                           [](const ScriptImage& image) -> py::object {
                                               const std::string& file = image.imageNode().getString("file");
                                               return file.empty() ? py::object(py::none()) : py::object(py::str(file));
                                           },
                                           "The file it is linked to, or None when its picture is embedded in the document.")
                    .def_property_readonly("pixel_size",
                                           [](const ScriptImage& image) -> py::object {
                                               (void)image.imageNode();
                                               const PictureHandle picture = image.document().pictureOf(image.ref());
                                               return picture == nullptr ? py::object(py::none()) : py::object(py::make_tuple(picture->width(), picture->height()));
                                           },
                                           "(width, height) of the picture in pixels, or None while it is missing.")
                    .def_property_readonly("missing",
                                           [](const ScriptImage& image) {
                                               (void)image.imageNode();
                                               return !image.document().missingPictureOf(image.ref()).empty();
                                           },
                                           "True when its linked file is gone or its embedded picture is lost; it is drawn as a crossed box until then.")
                    .def("set_file", &ScriptImage::setFile, py::arg("path"), py::arg("linked") = false,
                         "Shows the picture of another file, embedded, or linked to it. One of other proportions is fitted in the middle of the old box.")
                    .def("embed", [](const ScriptImage& image) {
                             (void)image.imageNode();
                             return image.document().embedImages({image.ref()}) > 0;
                         }, "Takes the linked file's bytes into the document. False when it was embedded already or is missing.")
                    .def("__repr__", [](const ScriptImage& image) {
                        SketchDocument& doc = image.guard()->get();
                        return !image.stale() && doc.hasNode(image.ref()) ? "Image('" + doc.node(image.ref()).name() + "')" : std::string("Image(<gone>)");
                    });
            }

            void bindText(py::module_& module) {
                const auto number = [](const char* name) { return [name](const ScriptText& text) { return text.textNode().getFloat(name); }; };
                const auto setNumber = [](const char* name) { return [name](const ScriptText& text, float value) { text.setFloat(name, value); }; };
                const auto flag = [](const char* name) { return [name](const ScriptText& text) { return text.textNode().getFloat(name) >= 0.5f; }; };
                const auto setFlag = [](const char* name) { return [name](const ScriptText& text, bool on) { text.setFloat(name, on ? 1.0f : 0.0f); }; };
                const auto words = [](const char* name) { return [name](const ScriptText& text) { return text.textNode().getString(name); }; };
                const auto setWords = [](const char* name) { return [name](const ScriptText& text, const std::string& value) { text.setString(name, value); }; };
                py::class_<ScriptText, ScriptObject>(module, "Text",
                                                     "A text in a layer or group: a shape object of a Text node, a Glyphs node and its look. Setting a value is one undo step.")
                    .def_property("text", words("text"), setWords("text"), "What it says; \\n starts a new line.")
                    .def_property("font", words("font"), setWords("font"),
                                  "The font family's name. One that is not installed is kept, and drawn in a substitute (Document.missing_fonts).")
                    .def_property("size", number("size"),
                                  [](const ScriptText& text, float size) {
                                      if (!(size > 0.0f)) {
                                          throw py::value_error("a text's size is above 0");
                                      }
                                      text.setFloat("size", size);
                                  },
                                  "In points.")
                    .def_property("bold", flag("bold"), setFlag("bold"), "The family's bold face, where it has one.")
                    .def_property("italic", flag("italic"), setFlag("italic"), "The family's italic face, where it has one.")
                    .def_property("weight", number("weight"), setNumber("weight"),
                                  "How heavy a variable font is drawn, 1 to 1000 (400), kept in the font's range. Bold makes it at least 700; other fonts take no notice.")
                    .def_property("font_width", number("fontWidth"), setNumber("fontWidth"), "How wide a variable font is drawn, in percent (100).")
                    .def_property("slant", number("slant"), setNumber("slant"), "How far a variable font leans, in degrees (0); most lean right below 0.")
                    .def_property("optical_size", number("opticalSize"), setNumber("opticalSize"),
                                  "The size in points a variable font is drawn as made for; 0 leaves the font's own.")
                    .def_property("axes",
                                  [](const ScriptText& text) {
                                      py::dict values;
                                      for (const auto& [tag, value] : axisValuesFromText(text.textNode().getString("axes"))) {
                                          values[py::str(tag)] = value;
                                      }
                                      return values;
                                  },
                                  [](const ScriptText& text, const std::map<std::string, double>& values) {
                                      for (const auto& [tag, value] : values) {
                                          if (tag.size() != 4 || tag.find_first_of(":,") != std::string::npos) {
                                              throw py::value_error("an axis is named by its tag of four characters, such as 'GRAD'");
                                          }
                                          if (tag == "wght" || tag == "wdth" || tag == "slnt" || tag == "opsz") {
                                              throw py::value_error("weight, font_width, slant and optical_size set the axes wght, wdth, slnt and opsz");
                                          }
                                      }
                                      text.setString("axes", axisValuesToText(AxisValues(values.begin(), values.end())));
                                  },
                                  "The values of a variable font's own axes: {tag: value}, such as {'GRAD': 80}. {} for none.")
                    .def_property_readonly("font_axes",
                                           [](const ScriptText& text) {
                                               py::list axes;
                                               for (const TextAxis& axis : textfonts::axes(textStyleOf(text.textNode()))) {
                                                   py::dict entry;
                                                   entry["tag"] = axis.tag;
                                                   entry["name"] = axis.name;
                                                   entry["minimum"] = axis.lowest;
                                                   entry["default"] = axis.standard;
                                                   entry["maximum"] = axis.highest;
                                                   axes.append(entry);
                                               }
                                               return axes;
                                           },
                                           "The axes its font can be set to: a list of dicts (tag, name, minimum, default, maximum), empty when it is no variable font.")
                    .def_property("tracking", number("tracking"), setNumber("tracking"), "Extra space between letters, in 1/1000 of the size (0).")
                    .def_property("leading", number("leading"), setNumber("leading"), "From one baseline to the next, times the size (1.2).")
                    .def_property("baseline", number("baseline"), setNumber("baseline"), "How far the letters are raised above their lines, in points (0).")
                    .def_property("kerning",
                                  [](const ScriptText& text) {
                                      py::dict pairs;
                                      for (const auto& [character, amount] : text.document().textKerning(text.ref())) {
                                          pairs[py::int_(character)] = amount;
                                      }
                                      return pairs;
                                  },
                                  [](const ScriptText& text, const std::map<std::size_t, double>& pairs) {
                                      KerningOverrides kerning;
                                      for (const auto& [character, amount] : pairs) {
                                          if (!(amount >= kLowestKerning && amount <= kHighestKerning)) {
                                              throw py::value_error("kerning is from -500 to 1000, in 1/1000 of the size");
                                          }
                                          kerning = kerningWith(kerning, character, amount);
                                      }
                                      text.document().setTextKerning(text.ref(), kerning);
                                  },
                                  "The pairs kerned by hand: {character: amount}, the amount in 1/1000 of the size added in the gap before that character of the "
                                  "text (0 is the first). {} for none; 0 takes a pair out.")
                    .def_property("align",
                                  [](const ScriptText& text) {
                                      return std::string(kAlignNames[std::size_t(std::clamp(std::lround(text.textNode().getFloat("align")), 0L, 3L))]);
                                  },
                                  [](const ScriptText& text, const std::string& align) {
                                      const auto found = std::find(kAlignNames.begin(), kAlignNames.end(), align);
                                      if (found == kAlignNames.end()) {
                                          throw py::value_error("a text is aligned 'left', 'centre', 'right' or 'justify'");
                                      }
                                      text.setFloat("align", float(found - kAlignNames.begin()));
                                  },
                                  "'left', 'centre' or 'right' of its x, or in its box; 'justify' spreads the wrapped lines to the box's width (left without a box).")
                    .def_property("box",
                                  [](const ScriptText& text) {
                                      const jitnodes::Node& inner = text.textNode();
                                      return textStyleOf(inner).area ? std::optional<std::pair<float, float>>({inner.getFloat("width"), inner.getFloat("height")})
                                                                            : std::nullopt;
                                  },
                                  [](const ScriptText& text, const std::optional<std::pair<float, float>>& box) { text.setBox(box); },
                                  "(width, height) of the box it wraps in, its top left corner at the text's x and y; None for text that only breaks at \\n.")
                    .def_property("path",
                                  [](const ScriptText& text) -> py::object {
                                      const NodeRef curve = text.document().textCurveOf(text.ref());
                                      return curve.valid() ? wrapObject(text.guard(), curve) : py::object(py::none());
                                  },
                                  [](const ScriptText& text, const py::object& curve) {
                                      if (curve.is_none()) {
                                          text.document().detachTexts({text.ref()});
                                          return;
                                      }
                                      const jitnodes::Node& inner = text.textNode();
                                      SketchDocument::TextOnPath path = pathOf(text, curve);
                                      path.offset = inner.getFloat("pathOffset");
                                      path.below = inner.getFloat("side") >= 0.5f;
                                      path.reverse = inner.getFloat("reverse") >= 0.5f;
                                      text.document().putTextOnPath(text.ref(), path);
                                  },
                                  "The shape object whose outline it runs along, or None. The shape stays its own, and the text follows it. Setting None detaches "
                                  "the text: it stays where it starts, straight. Deleting the shape does the same.")
                    .def_property("path_offset", number("pathOffset"), setNumber("pathOffset"),
                                  "Where on its path it starts (its middle or end when aligned so), in percent of the path's length (0). Past an end it goes on straight.")
                    .def_property("path_side", [](const ScriptText& text) { return std::string(text.textNode().getFloat("side") >= 0.5f ? "below" : "above"); },
                                  [](const ScriptText& text, const std::string& side) {
                                      if (side != "above" && side != "below") {
                                          throw py::value_error("a text is 'above' or 'below' its path");
                                      }
                                      text.setFloat("side", side == "below" ? 1.0f : 0.0f);
                                  },
                                  "'above' stands on its path, 'below' hangs under it.")
                    .def_property("path_reverse", flag("reverse"), setFlag("reverse"), "Whether it reads from its path's end to its start (False).")
                    .def_property_readonly("overflows", [](const ScriptText& text) { return textLayoutOf(text.textNode()).overflows(); },
                                           "Whether some of its lines do not fit the box, and are not drawn.")
                    .def_property("auto_kern", flag("autoKern"), setFlag("autoKern"), "Whether the font's own pair kerning is used (True).")
                    .def_property("reveal",
                                  [](const ScriptText& text) {
                                      const jitnodes::Node& inner = text.textNode();
                                      return inner.getFloat("revealBy") != kRevealAll ? std::optional<float>(inner.getFloat("reveal")) : std::nullopt;
                                  },
                                  [](const ScriptText& text, const std::optional<float>& amount) { text.setReveal(amount); },
                                  "How much of it shows, in reveal_by's units: 0 to reveal_count(), a fraction fading the next one in; None (the default) for all of "
                                  "it. What is not shown keeps its place. Keyable as the Text node's 'reveal'.")
                    .def_property("reveal_by",
                                  [](const ScriptText& text) {
                                      const long by = std::lround(text.textNode().getFloat("revealBy"));
                                      return std::string(kRevealNames[std::size_t(std::clamp(by - 1, 0L, 2L))]);
                                  },
                                  [](const ScriptText& text, const std::string& unit) { text.setFloat("revealBy", revealUnit(unit)); },
                                  "What reveal counts: 'characters', 'words' or 'lines'. Setting it on a text that shows all makes `reveal` count from now on.")
                    .def("reveal_count",
                         [](const ScriptText& text, const std::string& unit) { return revealCount(text.textNode(), revealUnit(unit)); },
                         py::arg("by") = "characters", "How many 'characters' (line breaks do not count), 'words' or 'lines' it has to reveal.")
                    .def_property("cursor", flag("cursor"), setFlag("cursor"), "Whether a bar stands after the last letter that shows (False).")
                    .def_property("cursor_blink", number("cursorBlink"), setNumber("cursorBlink"),
                                  "How many frames the cursor shows, and then does not (12); 0 for one that stays.")
                    .def("add_animator",
                         [](const ScriptText& text, const std::string& preset, const std::optional<double>& start, const std::optional<double>& duration) {
                             const double rate = text.document().frameRate();
                             const auto seconds = [rate](const std::optional<double>& frames) { return frames ? std::optional<double>(*frames / rate) : std::nullopt; };
                             (void)text.textNode();
                             return nodesOf(text, text.document().animateTexts({text.ref()}, preset, seconds(start), seconds(duration)));
                         },
                         py::arg("preset") = "", py::arg("start") = py::none(), py::arg("duration") = py::none(),
                         "Animates it with a preset: 'fade', 'wave', 'typewriter', 'bounce' or 'scramble', keyed from the frame `start` (now) for `duration` "
                         "frames (by the preset and the text's length); '' adds a text animator (curvyTextAnimator) that changes nothing yet. One undo step. "
                         "Returns the nodes made, in the order they work; for 'typewriter', which keys `reveal`, the Text node. RuntimeError for another name.")
                    .def_property_readonly("animators",
                                           [](const ScriptText& text) {
                                               (void)text.textNode();
                                               return nodesOf(text, text.document().textAnimatorsOf(text.ref()));
                                           },
                                           "Its text animators (nodes), in the order they work.")
                    .def("__repr__", [](const ScriptText& text) {
                        SketchDocument& doc = text.guard()->get();
                        return !text.stale() && doc.hasNode(text.ref()) ? "Text('" + doc.node(text.ref()).name() + "')" : std::string("Text(<gone>)");
                    });
            }

        }

        void bindObject(py::module_& module) {
            py::class_<ScriptObject>(module, "Object", "A layer, a group or a shape object (is_shape). Edits are undo steps of the document.")
                .def_property("name", [](const ScriptObject& o) { return o.node().name(); },
                              [](const ScriptObject& o, const std::string& name) { o.document().renameGraphNode(o.ref(), name); },
                              "The node name: an identifier, unique among its siblings, what expressions use.")
                .def_property("label", [](const ScriptObject& o) { return objectLabel(o.node()); },
                              [](const ScriptObject& o, const std::string& label) {
                                  try {
                                      o.document().renameObject(o.ref(), label);
                                  } catch (const std::runtime_error& error) {
                                      throw py::value_error(error.what());
                                  }
                              },
                              "What the Outline, the graph view and the timeline show ('Rectangle 1'); the name when it has none of its own. "
                              "Setting it renames the object as the Outline does: the name becomes the label made into an identifier, made unique, "
                              "and expressions follow. One undo step.")
                .def_property_readonly("id", [](const ScriptObject& o) { return o.ref().id; })
                .def_property("opacity", [](const ScriptObject& o) { return o.node().getFloat("opacity"); },
                              [](const ScriptObject& o, float opacity) { o.document().setGraphParam(o.ref(), "opacity", std::clamp(opacity, 0.0f, 1.0f)); },
                              "0 to 1; the object's shapes fade together.")
                .def_property("depth", [](const ScriptObject& o) { return o.node().getFloat("depth"); },
                              [](const ScriptObject& o, float depth) {
                                  if (!std::isfinite(depth)) {
                                      throw py::value_error("a depth is a finite number");
                                  }
                                  o.document().setGraphParam(o.ref(), "depth", depth);
                              },
                              "How far it lies behind the artboard, in points: above 0 farther from a camera, below 0 nearer. Counts from the object "
                              "it is in. Only what a camera sees shows it.")
                .def_property("brightness", [](const ScriptObject& o) { return o.node().getFloat("brightness"); },
                              [](const ScriptObject& o, float brightness) {
                                  if (!std::isfinite(brightness)) {
                                      throw py::value_error("a brightness is a finite number");
                                  }
                                  o.document().setGraphParam(o.ref(), "brightness", std::clamp(brightness, -10.0f, 10.0f));
                              },
                              "How much brighter a camera sees it, in stops (0; -10 to 10): 1 doubles its light, which may go above white. Adds to that of "
                              "the object it is in.")
                .def_property("blend", [](const ScriptObject& o) {
                                  const auto& names = blendmodes::names();
                                  const long index = std::lround(o.node().getFloat("blend"));
                                  return names[std::size_t(std::clamp<long>(index, 0, long(names.size()) - 1))];
                              },
                              [](const ScriptObject& o, const std::string& name) {
                                  const auto& names = blendmodes::names();
                                  const auto found = std::find_if(names.begin(), names.end(), [&](const std::string& candidate) {
                                      return candidate.size() == name.size() &&
                                             std::equal(candidate.begin(), candidate.end(), name.begin(), [](char a, char b) { return std::tolower(a) == std::tolower(b); });
                                  });
                                  if (found == names.end()) {
                                      throw py::value_error("unknown blend mode '" + name + "'; see curvy.blend_modes()");
                                  }
                                  o.document().setGraphParam(o.ref(), "blend", float(found - names.begin()));
                              },
                              "The blend mode's name, one of curvy.blend_modes() (case does not matter).")
                .def_property_readonly("is_layer", [](const ScriptObject& o) {
                    const auto& tags = o.node().tags();
                    return std::find(tags.begin(), tags.end(), std::string(layerTag)) != tags.end();
                })
                .def_property_readonly("is_shape", [](const ScriptObject& o) { return o.node().hasTag(shapeTag); },
                                       "A shape object: one shape's chain (its generator, local transform and looks) inside an object of its own.")
                .def_property_readonly("network", [](const ScriptObject& o) {
                    SketchDocument& doc = o.document();
                    (void)o.node();
                    doc.showTexts();
                    return jitnodes::python::wrapNetwork(doc.networkOf(doc.scopeOfSubnet(o.ref())));
                }, "The graph inside the object, as a jitnodes network.")
                .def_property_readonly("node", [](const ScriptObject& o) {
                    SketchDocument& doc = o.document();
                    (void)o.node();
                    doc.showTexts();
                    return jitnodes::python::wrapNetwork(doc.networkOf(o.ref().scope)).attr("node")(o.ref().id);
                }, "The object's own node in the graph around it, as a jitnodes node; its transform is its parameters tx ty rot sx sy skew px py.")
                .def_property_readonly("groups", [](const ScriptObject& o) {
                    return wrapObjects(o.guard(), o.document().childrenOf(o.ref()));
                }, "The groups directly inside, bottom first.")
                .def_property_readonly("items", [](const ScriptObject& o) {
                    py::list result;
                    for (const NodeRef& item : o.document().itemsOf(o.ref())) {
                        if (dynamic_cast<const ObjectNode*>(&o.document().node(item)) != nullptr) {
                            result.append(wrapObject(o.guard(), item));
                        } else {
                            result.append(wrapNode(o.document(), item));
                        }
                    }
                    return result;
                }, "Everything directly inside, bottom first, as Object: groups and shape objects (a hand-built bare chain is its last node).")
                .def_property("visible", [](const ScriptObject& o) { return o.document().objectVisible(o.ref()); },
                              [](const ScriptObject& o, bool visible) { o.document().setObjectVisible(o.ref(), visible); },
                              "False hides it (the object is bypassed, so nothing in it is drawn or picked); setting it is one undo step.")
                .def_property("locked", [](const ScriptObject& o) { return o.document().objectLocked(o.ref()); },
                              [](const ScriptObject& o, bool locked) { o.document().setObjectLocked(o.ref(), locked); },
                              "True keeps a click or a marquee on the canvas from picking its shapes; setting it is one undo step.")
                .def("add_group", [](const ScriptObject& o, const std::string& name) {
                         return wrapObject(o.guard(), o.document().addGroup(o.ref(), name));
                     }, py::arg("name") = "")
                .def("add_circle", [](const ScriptObject& o, float cx, float cy, float radius, const Rgba& fill) {
                         return wrapNode(o.document(), o.document().addCircle(o.ref(), cx, cy, radius, colorOf(fill)));
                     }, py::arg("cx"), py::arg("cy"), py::arg("radius"), py::arg("fill") = Rgba(0.0f, 0.0f, 0.0f, 1.0f),
                     "Adds a filled circle on top and returns its fill node.")
                .def("add_light", [](const ScriptObject& o, double x, double y, const Rgba& colour, double brightness, double depth, const std::string& name) {
                         Light light;
                         light.x = x;
                         light.y = y;
                         light.depth = depth;
                         light.colour = newui::Color(std::get<0>(colour), std::get<1>(colour), std::get<2>(colour), 1.0f);
                         light.brightness = brightness;
                         return wrapObject(o.guard(), o.document().addLight(o.liveRef(), light, name));
                     }, py::arg("x"), py::arg("y"), py::arg("colour") = Rgba(1.0f, 0.95f, 0.85f, 1.0f), py::arg("brightness") = 0.0, py::arg("depth") = 0.0,
                     py::arg("name") = "",
                     "Adds a light on top of a layer or group and returns it (a Light). It draws nothing itself: a lens flare (the image node "
                     "'curvyFlare') shows it. name is its label ('Light 1' and so on without one).")
                .def("add_instance", [](const ScriptObject& o, const py::object& symbol, float x, float y) {
                         SketchDocument& doc = o.document();
                         return wrapObject(o.guard(), doc.addInstance(refOf(doc, symbol), o.liveRef(), x, y));
                     }, py::arg("symbol"), py::arg("x") = 0.0f, py::arg("y") = 0.0f,
                     "Adds an instance of a symbol on top of a layer, a group or another symbol, the symbol's origin at (x, y), and returns it (an "
                     "Instance). RuntimeError where the symbol would contain itself.")
                .def("add_image", [](const ScriptObject& o, const std::string& path, float x, float y, const std::optional<float>& width,
                                     const std::optional<float>& height, bool linked, const std::string& name) {
                         const NodeRef parent = o.liveRef();
                         const PictureHandle picture = pictureFrom(path, linked);
                         const double across = picture->width(), down = picture->height();
                         const double w = width ? double(*width) : height ? double(*height) * across / down : across;
                         const double h = height ? double(*height) : width ? double(*width) * down / across : down;
                         return wrapObject(o.guard(), o.document().addImage(parent, picture, BLRect(x, y, w, h), name));
                     }, py::arg("path"), py::arg("x") = 0.0f, py::arg("y") = 0.0f, py::arg("width") = py::none(), py::arg("height") = py::none(),
                     py::arg("linked") = false, py::arg("name") = "",
                     "Adds a picture file (PNG, JPEG, WebP, TIFF, BMP) on top with its top left corner at (x, y) and returns it (an Image). Without a "
                     "width or height a pixel is a point; with one of them the other keeps the proportions. Its bytes are embedded in the document; "
                     "linked=True keeps only the path. name is its label (the file's name without one).")
                .def("add_text", [](const ScriptObject& o, const std::string& text, float x, float y, const std::string& font, float size, const OptionalRgba& fill,
                                    const OptionalRgba& stroke, float strokeWidth, const std::string& name, const std::optional<std::pair<float, float>>& box, const py::object& path, float pathOffset) {
                         std::optional<SketchDocument::TextOnPath> along;
                         if (!path.is_none()) {
                             if (box.has_value()) {
                                 throw py::value_error("a text is in a box or on a path, not both");
                             }
                             along = pathOf(o, path);
                             along->offset = pathOffset;
                         }
                         return wrapObject(o.guard(), o.document().addText(o.liveRef(), text, x, y, font, size, lookOf(fill, stroke, strokeWidth), name,
                                                                          box ? std::optional<BLSize>(BLSize(box->first, box->second)) : std::nullopt, along));
                     }, py::arg("text"), py::arg("x") = 0.0f, py::arg("y") = 0.0f, py::arg("font") = "", py::arg("size") = 48.0f,
                     py::arg("fill") = OptionalRgba(Rgba(0.0f, 0.0f, 0.0f, 1.0f)), py::arg("stroke") = py::none(), py::arg("stroke_width") = 1.0f,
                     py::arg("name") = "", py::arg("box") = py::none(), py::arg("path") = py::none(), py::arg("path_offset") = 0.0f,
                     "Adds a text on top of a layer or group and returns it (a Text). (x, y) is where its first baseline starts, size is in points, "
                     "font a family's name (empty: the system's font). With box, a (width, height), it wraps in that box, whose top left corner is (x, y). "
                     "With path, a shape object, it runs along its outline from path_offset percent of its length, and x and y are not used.")
                .def("add_path", [](const ScriptObject& o, const PointList& points, bool closed, bool curve, const OptionalRgba& fill,
                                    const OptionalRgba& stroke, float strokeWidth, const std::string& name) {
                         return wrapNode(o.document(), o.document().addPath(o.ref(), pathPointsOf(points), closed, curve, lookOf(fill, stroke, strokeWidth), name));
                     }, py::arg("points"), py::arg("closed") = false, py::arg("curve") = false, py::arg("fill") = py::none(),
                     py::arg("stroke") = OptionalRgba(Rgba(0.0f, 0.0f, 0.0f, 1.0f)), py::arg("stroke_width") = 1.0f, py::arg("name") = "",
                     "Adds a path through (x, y) points on top and returns the last node of its chain (stroke, else fill, else the points node). "
                     "With curve=True the points are Bezier control points in SVG order: anchor, out handle, in handle, anchor ... "
                     "(3n+1 points open, 3n closed). fill and stroke are (r, g, b, a) or None.")
                .def("add_stroke", [](const ScriptObject& o, const ScriptStroke& stroke, const std::string& asset, float width, const Rgba& fill, const std::string& name) {
                         if (!asset.empty() && !jitnodes::NodeRegistry::instance().has(asset)) {
                             throw std::invalid_argument("the input asset '" + asset + "' is not installed");
                         }
                         SketchDocument::PathLook look;
                         look.hasFill = true;
                         look.fill = colorOf(fill);
                         look.hasStroke = false;
                         look.calligraphy = true;
                         look.nibWidth = width;
                         look.nibAngle = 0.0f;
                         look.nibRoundness = 100.0f;
                         look.inputAsset = asset;
                         return wrapNode(o.document(), o.document().addStroke(o.ref(), strokeForDocument(stroke, !asset.empty()), look, name));
                     }, py::arg("stroke"), py::arg("asset") = "", py::arg("width") = 2.0f, py::arg("fill") = Rgba(0.0f, 0.0f, 0.0f, 1.0f), py::arg("name") = "",
                     "Adds a curvy.input.Stroke as a path drawn by a round nib whose width follows the stroke's `w` attribute, and returns the last node of its chain. "
                     "With `asset` (an input asset's node type, see curvy.input.assets()) the raw samples go through an instance of it in the graph; "
                     "with none, a stroke that went through curvy.input.process is added as it came out. ValueError for fewer than two samples or an asset that is not installed.")
                .def("add_line", [](const ScriptObject& o, float x1, float y1, float x2, float y2, const OptionalRgba& stroke, float strokeWidth,
                                    const std::string& name) {
                         return addShapeTo(o, "line", {{"x1", x1}, {"y1", y1}, {"x2", x2}, {"y2", y2}}, std::nullopt, stroke, strokeWidth, name);
                     }, py::arg("x1"), py::arg("y1"), py::arg("x2"), py::arg("y2"), py::arg("stroke") = OptionalRgba(Rgba(0.0f, 0.0f, 0.0f, 1.0f)),
                     py::arg("stroke_width") = 1.0f, py::arg("name") = "",
                     "Adds a straight line from (x1, y1) to (x2, y2) as a `line` generator (its ends stay editable values; its `count` puts more points "
                     "along it), stroked, never filled. doc.to_path makes its points editable. Returns the last node of its chain.")
                .def("add_rect", [](const ScriptObject& o, float x, float y, float width, float height, float radius, const OptionalRgba& fill,
                                    const OptionalRgba& stroke, float strokeWidth, float rotation, const std::string& name) {
                         return addShapeTo(o, "rect", {{"x", x}, {"y", y}, {"width", width}, {"height", height}, {"radius", radius}, {"rotation", rotation}},
                                           fill, stroke, strokeWidth, name);
                     }, py::arg("x"), py::arg("y"), py::arg("width"), py::arg("height"), py::arg("radius") = 0.0f,
                     py::arg("fill") = OptionalRgba(Rgba(0.0f, 0.0f, 0.0f, 1.0f)), py::arg("stroke") = py::none(), py::arg("stroke_width") = 1.0f,
                     py::arg("rotation") = 0.0f, py::arg("name") = "",
                     "Adds a rectangle as a `rect` generator (its values stay editable): x, y its top-left corner, corner radius (clamped to half the "
                     "shorter side), rotation in degrees about its centre. Returns the last node of its chain.")
                .def("add_ellipse", [](const ScriptObject& o, float cx, float cy, float rx, float ry, const OptionalRgba& fill,
                                       const OptionalRgba& stroke, float strokeWidth, float rotation, const std::string& name) {
                         return addShapeTo(o, "ellipse", {{"cx", cx}, {"cy", cy}, {"rx", rx}, {"ry", ry}, {"rotation", rotation}}, fill, stroke, strokeWidth, name);
                     }, py::arg("cx"), py::arg("cy"), py::arg("rx"), py::arg("ry"),
                     py::arg("fill") = OptionalRgba(Rgba(0.0f, 0.0f, 0.0f, 1.0f)), py::arg("stroke") = py::none(), py::arg("stroke_width") = 1.0f,
                     py::arg("rotation") = 0.0f, py::arg("name") = "", "Adds an ellipse as an `ellipse` generator (four cubic arcs). Returns the last node of its chain.")
                .def("add_polygon", [](const ScriptObject& o, float cx, float cy, float radius, int sides, float rotation, const OptionalRgba& fill,
                                       const OptionalRgba& stroke, float strokeWidth, float cornerRadius, const std::string& name) {
                         if (sides < 3 || sides > 64) {
                             throw std::invalid_argument("a polygon has 3 to 64 sides");
                         }
                         return addShapeTo(o, "polygon", {{"cx", cx}, {"cy", cy}, {"radius", radius}, {"sides", float(sides)}, {"rotation", rotation + 90.0f},
                                                          {"cornerRadius", cornerRadius}}, fill, stroke, strokeWidth, name);
                     }, py::arg("cx"), py::arg("cy"), py::arg("radius"), py::arg("sides"), py::arg("rotation") = -90.0f,
                     py::arg("fill") = OptionalRgba(Rgba(0.0f, 0.0f, 0.0f, 1.0f)), py::arg("stroke") = py::none(), py::arg("stroke_width") = 1.0f,
                     py::arg("corner_radius") = 0.0f, py::arg("name") = "",
                     "Adds a regular polygon as a `polygon` generator; rotation is the first vertex's angle in degrees (-90 is straight up; the "
                     "generator's own `rotation` is this plus 90).")
                .def("add_star", [](const ScriptObject& o, float cx, float cy, float outer, float inner, int points, float rotation, const OptionalRgba& fill,
                                    const OptionalRgba& stroke, float strokeWidth, float cornerRadius, const std::string& name) {
                         if (points < 3 || points > 64 || inner <= 0.0f) {
                             throw std::invalid_argument("a star needs 3 to 64 points and an inner radius above 0");
                         }
                         return addShapeTo(o, "star", {{"cx", cx}, {"cy", cy}, {"outer", outer}, {"inner", inner}, {"points", float(points)},
                                                       {"rotation", rotation + 90.0f}, {"cornerRadius", cornerRadius}}, fill, stroke, strokeWidth, name);
                     }, py::arg("cx"), py::arg("cy"), py::arg("outer"), py::arg("inner"), py::arg("points") = 5, py::arg("rotation") = -90.0f,
                     py::arg("fill") = OptionalRgba(Rgba(0.0f, 0.0f, 0.0f, 1.0f)), py::arg("stroke") = py::none(), py::arg("stroke_width") = 1.0f,
                     py::arg("corner_radius") = 0.0f, py::arg("name") = "",
                     "Adds a star as a `star` generator; rotation is the first tip's angle in degrees (-90 is straight up).")
                .def("add_shape", [](const ScriptObject& o, const std::string& type, const OptionalRgba& fill, const OptionalRgba& stroke, float strokeWidth,
                                     const std::string& name, const py::kwargs& values) {
                         std::map<std::string, float> params;
                         for (const auto& entry : values) {
                             params[entry.first.cast<std::string>()] = entry.second.cast<float>();
                         }
                         return addShapeTo(o, type, params, fill, stroke, strokeWidth, name);
                     }, py::arg("type"), py::arg("fill") = OptionalRgba(Rgba(0.0f, 0.0f, 0.0f, 1.0f)), py::arg("stroke") = py::none(),
                     py::arg("stroke_width") = 1.0f, py::arg("name") = "",
                     "Adds a generator shape of curvy.shape_types() with its parameters as keywords, e.g. add_shape('star', cx=50, cy=50, points=7). "
                     "One undo step; returns the last node of its chain. RuntimeError for another type or an unknown parameter.")
                .def_property_readonly("transform", [](const ScriptObject& o) { return o.document().objectTransform(o.ref()); },
                                       "The object's transform as a dict: tx ty rot sx sy skew px py (degrees; pivot in the object's space).")
                .def("set_transform", [](const ScriptObject& o, const py::kwargs& values) {
                         std::map<std::string, float> changes;
                         for (const auto& entry : values) {
                             changes[entry.first.cast<std::string>()] = entry.second.cast<float>();
                         }
                         o.document().setObjectTransform(o.ref(), changes);
                     }, "Sets the named transform parameters, e.g. set_transform(tx=10, rot=45); the others keep their values. One undo step.")
                .def("translate", [](const ScriptObject& o, float dx, float dy) {
                         auto t = o.document().objectTransform(o.ref());
                         o.document().setObjectTransform(o.ref(), {{"tx", t["tx"] + dx}, {"ty", t["ty"] + dy}});
                     }, py::arg("dx"), py::arg("dy"), "Moves the whole object by (dx, dy) on top of its current transform.")
                .def("rotate", [](const ScriptObject& o, float degrees, const std::optional<float>& pivotX, const std::optional<float>& pivotY) {
                         auto t = o.document().objectTransform(o.ref());
                         std::map<std::string, float> changes{{"rot", t["rot"] + degrees}};
                         if (pivotX) {
                             changes["px"] = *pivotX;
                         }
                         if (pivotY) {
                             changes["py"] = *pivotY;
                         }
                         o.document().setObjectTransform(o.ref(), changes);
                     }, py::arg("degrees"), py::arg("px") = py::none(), py::arg("py") = py::none(),
                     "Adds to the rotation. px, py move the pivot (object space), which also moves the result if the object already has a transform.")
                .def("scale", [](const ScriptObject& o, float sx, const std::optional<float>& sy) {
                         auto t = o.document().objectTransform(o.ref());
                         o.document().setObjectTransform(o.ref(), {{"sx", t["sx"] * sx}, {"sy", t["sy"] * sy.value_or(sx)}});
                     }, py::arg("sx"), py::arg("sy") = py::none(), "Multiplies the scale (sy defaults to sx).")
                .def("reset_transform", [](const ScriptObject& o) {
                    o.document().setObjectTransform(o.ref(), {{"tx", 0.0f}, {"ty", 0.0f}, {"rot", 0.0f}, {"sx", 1.0f}, {"sy", 1.0f}, {"skew", 0.0f}, {"px", 0.0f}, {"py", 0.0f}});
                })
                .def("reorder_groups", [](const ScriptObject& o, const py::sequence& order) {
                    o.document().reorderChildren(o.ref(), refsOf(o.document(), order));
                })
                .def("move_to", [](const ScriptObject& o, const py::object& parent, std::size_t index) {
                         return wrapObject(o.guard(), o.document().moveGroup(o.ref(), refOf(o.document(), parent), index));
                     }, py::arg("parent"), py::arg("index") = std::size_t(-1),
                     "Moves a group under another layer or group; the object gets a new id, so keep the returned one.")
                .def("group", [](const ScriptObject& o) { return wrapObject(o.guard(), o.document().groupNode(o.ref())); })
                .def("ungroup", [](const ScriptObject& o) {
                         SketchDocument& doc = o.document();
                         py::list released;
                         for (const NodeRef& item : doc.ungroup(o.ref())) {
                             if (dynamic_cast<const ObjectNode*>(&doc.node(item)) != nullptr) {
                                 released.append(wrapObject(o.guard(), item));
                             } else {
                                 released.append(wrapNode(doc, item));
                             }
                         }
                         return released;
                     },
                     "The group gives way to its items, which keep what they draw (its transform goes into their offsets, an animated one "
                     "rewrites their values). One undo step. Returns the items (an Object for a shape object or group, a bare chain's last node), bottom first. "
                     "RuntimeError with the reason when it cannot (an expression would break, an item cannot keep its place).")
                .def("remove", [](const ScriptObject& o) { o.document().removeGraphNode(o.ref()); })
                .def("__eq__", [](const ScriptObject& a, const ScriptObject& b) { return a.ref() == b.ref(); })
                .def("__repr__", [](const ScriptObject& o) {
                    SketchDocument& doc = o.guard()->get();
                    return !o.stale() && doc.hasNode(o.ref()) ? "Object('" + doc.node(o.ref()).name() + "')" : std::string("Object(<gone>)");
                });

            const auto value = [](const char* name) {
                return [name](const ScriptLight& light, float value) { light.set({{name, value}}); };
            };
            py::class_<ScriptLight, ScriptObject>(module, "Light",
                                                  "A point of light in a layer or group, for lens flares; it draws nothing itself. depth is that of any object.")
                .def_property("x", [](const ScriptLight& light) { return light.values().x; }, value("x"), "In points, in the layer or group it is in.")
                .def_property("y", [](const ScriptLight& light) { return light.values().y; }, value("y"), "In points, in the layer or group it is in.")
                .def_property("colour", [](const ScriptLight& light) {
                                  const newui::Color colour = light.values().colour;
                                  return Rgba(colour.r, colour.g, colour.b, 1.0f);
                              },
                              [](const ScriptLight& light, const Rgba& colour) {
                                  light.set({{"r", std::get<0>(colour)}, {"g", std::get<1>(colour)}, {"b", std::get<2>(colour)}});
                              },
                              "(r, g, b, a), each 0 to 1; the alpha is always 1.")
                .def_property("brightness", [](const ScriptLight& light) { return light.values().brightness; },
                              [](const ScriptLight& light, float stops) { light.set({{"brightness", std::isfinite(stops) ? std::clamp(stops, -10.0f, 10.0f) : stops}}); },
                              "In stops (0; -10 to 10): 1 doubles its light. That of the objects around it adds to it.")
                .def("__repr__", [](const ScriptLight& light) {
                    SketchDocument& doc = light.guard()->get();
                    return !light.stale() && doc.hasNode(light.ref()) ? "Light('" + doc.node(light.ref()).name() + "')" : std::string("Light(<gone>)");
                });
            bindText(module);
            bindImage(module);
            bindPath(module);
            bindSymbols(module);
        }

    }

}
