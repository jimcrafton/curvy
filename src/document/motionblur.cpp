#include "curvy/document/motionblur.h"

#include "curvy/document/artworkpainter.h"
#include "curvy/document/pagecopy.h"
#include "curvy/document/rendernode.h"

#include <jitnodes/core/threadPool.h>
#include <jitnodes/geo/floatImage.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <utility>

namespace curvy {

    namespace {

        // Everything a picture is drawn from.
        struct Moment {
            jitnodes::GeometryHandle geometry;
            Camera camera;
            ArtworkPainter::EffectMap effects;
            HighlightBoost boost;
        };

        bool sameEffects(const ArtworkPainter::EffectMap& a, const ArtworkPainter::EffectMap& b) {
            return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const auto& left, const auto& right) {
                       return left.first == right.first && left.second.opacity == right.second.opacity && left.second.blend == right.second.blend;
                   });
        }

        bool sameMoment(const Moment& a, const Moment& b) {
            const bool geometry = a.geometry == b.geometry ||
                                  (a.geometry != nullptr && b.geometry != nullptr && jitnodes::sameGeometry(*a.geometry, *b.geometry));
            return geometry && a.camera == b.camera && a.boost == b.boost && sameEffects(a.effects, b.effects);
        }

        Moment momentOf(jitnodes::Network& root, const motionblur::Shot& shot) {
            Moment moment;
            if (shot.displayed) {
                moment.geometry = pageGeometryOf(root);
            } else if (const jitnodes::NodeId source = root.inputOf(shot.render, 0); source != jitnodes::invalidNodeId) {
                moment.geometry = root.cook(source);
            }
            moment.camera = cameras::read(root, shot.camera);
            moment.camera.shutter = CameraShutter();   // how the frame is exposed, not what is seen
            moment.effects = ArtworkPainter::effectsOf(root);
            moment.boost = highlightBoostOf(root, shot.render);
            return moment;
        }

        void addTo(jitnodes::FloatImage& sum, const jitnodes::RenderResult& picture, float weight, jitnodes::ThreadPool* pool) {
            jitnodes::FloatImage pixels;
            const auto* drawn = dynamic_cast<const BlendRenderResult*>(&picture);
            if (!(drawn != nullptr ? drawn->readLinearPixels(pixels, pool) : picture.readFloatPixels(pixels))) {
                throw std::runtime_error("motion blur: a picture cannot be read");
            }
            pixels.convert(true, pool);
            if (sum.empty()) {
                sum.width = pixels.width;
                sum.height = pixels.height;
                sum.linear = true;
                sum.rgba.assign(pixels.rgba.size(), 0.0f);
            }
            const std::size_t stride = std::size_t(pixels.width) * 4u;
            const auto row = [&](std::size_t y) {
                float* to = sum.rgba.data() + y * stride;
                const float* from = pixels.rgba.data() + y * stride;
                for (std::size_t i = 0; i < stride; ++i) {
                    to[i] += from[i] * weight;
                }
            };
            if (pool != nullptr) {
                pool->parallelFor(std::size_t(pixels.height), row);
                return;
            }
            for (std::size_t y = 0; y < std::size_t(pixels.height); ++y) {
                row(y);
            }
        }

        struct TimeKeeper {
            jitnodes::Network& root;
            double time;
            explicit TimeKeeper(jitnodes::Network& network) : root(network), time(network.time()) {}
            TimeKeeper(const TimeKeeper&) = delete;
            TimeKeeper& operator=(const TimeKeeper&) = delete;
            ~TimeKeeper() { root.setTime(time); }
        };

    }

    std::vector<double> motionblur::timesOf(const CameraShutter& shutter, double time, double fps) {
        const double open = shutter.angle / 360.0 / (fps > 0.0 ? fps : 24.0);
        const int count = (std::max)(shutter.samples, 1);
        std::vector<double> times;
        for (int i = 0; i < count; ++i) {
            times.push_back(time + (shutter.phase - 0.5 + (double(i) + 0.5) / double(count)) * open);
        }
        return times;
    }

    motionblur::Exposure motionblur::expose(jitnodes::Network& root, const Shot& shot, const CameraShutter& shutter, const Progress& progress) {
        const auto* renderer = root.hasNode(shot.render) ? dynamic_cast<const RenderNode*>(&root.node(shot.render)) : nullptr;
        if (renderer == nullptr) {
            throw std::runtime_error("motion blur: there is no render node");
        }
        const TimeKeeper keeper(root);
        const std::vector<double> times = timesOf(shutter, keeper.time, root.fps());
        const int total = int(times.size());

        Exposure exposure;
        Moment last;
        jitnodes::ImageHandle picture;
        jitnodes::FloatImage sum;
        std::vector<jitnodes::SceneLight> lights;
        int waiting = 0;   // samples `picture` stands for that are not in the sum yet
        for (int i = 0; i < total; ++i) {
            if (progress && !progress(i, total)) {
                return Exposure();
            }
            root.setTime(times[std::size_t(i)]);
            Moment moment = momentOf(root, shot);
            if (picture == nullptr || !sameMoment(moment, last)) {
                if (picture != nullptr) {
                    addTo(sum, *picture, float(waiting) / float(total), root.pool());
                }
                picture = renderer->renderCamera(moment.geometry, moment.camera, shot.width, shot.height, &root, shot.isolated, true, shot.pixels);
                ++exposure.drawn;
                waiting = 0;
                last = std::move(moment);
            }
            ++waiting;
            if (i == total / 2) {
                lights = picture->lights();
            }
        }
        if (exposure.drawn <= 1) {
            exposure.picture = picture;
            return exposure;
        }
        addTo(sum, *picture, float(waiting) / float(total), root.pool());
        exposure.picture = std::make_shared<jitnodes::FloatImageResult>(picture->drawnAt(), std::move(sum), std::move(lights));
        return exposure;
    }

}
