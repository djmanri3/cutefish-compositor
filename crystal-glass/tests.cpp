// SPDX-License-Identifier: BSD-3-Clause
#include "settings.h"
#include "base/event_loop.h"
#include "scene/scene.h"
#include "scene/surface_node.h"
#include "render/egl_renderer.h"
#include "render/egl_dmabuf_importer.h"
#include <GLES2/gl2ext.h>
#include <drm_fourcc.h>
#include "compositor/compositor.h"
#include "compositor/surface.h"
#include "compositor/shm_pool.h"
#include "wm/window_manager.h"
#include "wm/window.h"
#include "wm/window_visual_controller.h"
#include <GLES3/gl3.h>
#include <sys/mman.h>
#include <unistd.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace cutefish;
static void check(bool value, const char *what) { if (!value) throw std::runtime_error(what); }
int main(int argc, char **argv) {
    base::EventLoop loop;
    auto &s = crystal::Settings::instance();
    if (argc > 1 && std::string(argv[1]) == "--serve") {
        crystal::Service service; check(service.publish(), "D-Bus publish");
        std::cout << "READY" << std::endl;
        return loop.run();
    }
    try {
        if (argc > 1 && std::string(argv[1]) == "--check-defaults") {
            check(s.values() == crystal::defaults(), "missing/corrupt config fallback"); return 0;
        }
        check(s.reset(), "reset");
        check(!s.update("{broken"), "reject invalid JSON");
        for (const auto &p : crystal::parameters) {
            for (double value : {-1., 101.})
                check(!s.update(crystal::Value::object({{p.key, value}}).serialize()), "range validation");
            check(s.update(crystal::Value::object({{p.key, 0}}).serialize()), "zero accepted");
            check(s.update(crystal::Value::object({{p.key, 100}}).serialize()), "100 accepted");
        }
        check(!s.update("{\"blur\":true}"), "wrong type");
        check(!s.update("{\"bogus\":1}"), "unknown key");
        check(!s.update("{\"excludedApplications\":[12]}"), "invalid IDs");
        check(!s.update("{\"backgroundOnly\":5}"), "selective mode boolean validation");
        check(s.reset(), "defaults restored");
        scene::Scene scene; scene.setSize({128, 128});
        compositor::Compositor compositor(scene.root());
        wm::WindowManager manager(&compositor, nullptr);
        manager.setOutputBounds({0, 0, 128, 128});
        auto surface = compositor.createSurface();
        int fd = memfd_create("crystal-test", MFD_CLOEXEC);
        check(fd >= 0 && ftruncate(fd, 64 * 64 * 4) == 0, "shm");
        auto pool = compositor::ShmPool::create(fd, 64 * 64 * 4);
        auto buffer = pool->createBuffer({64,64}, 0, 256, render::PixelFormat::Rgba8888, nullptr);
        surface->attach(buffer, {}); surface->damage({0,0,64,64}); surface->commit();
        auto *window = manager.createWindow(surface.get(), {.requestedSize = {64,64}});
        auto *node = surface->node();
        check(node->forcedGlass(), "new normal window forced glass");
        check(node->glass().enabled && node->alpha() == .75f, "default material and alpha");
        node->setBackgroundBlur({1,1,10,10}, 2, {});
        check(node->backgroundBlurRect() == base::Rect(0,0,64,64), "custom overrides native blur");
        node->setOpaque(true); check(!node->isOpaque(), "custom alpha blocks opaque classification");
        node->setAlpha(.8f); check(std::abs(node->alpha() - .6f) < .001f, "client alpha multiplied");
        node->setAlpha(1);
        auto *child = static_cast<scene::SurfaceNode *>(node->addChild(std::make_unique<scene::SurfaceNode>()));
        child->setOpaque(true);
        check(child->alpha() == .75f && !child->isOpaque(), "subsurface transparency");
        auto revision = node->revision();
        check(s.update("{\"transparency\":50,\"rounding\":80}"), "live update");
        check(node->revision() > revision && node->alpha() == .5f, "existing window damage");
        check(wm::WindowVisualController::evaluate(*window).shape.radius == 32, "live corner radius");
        window->setApplicationId("test.App");
        check(s.update("{\"excludedApplications\":[\"test.App\"]}"), "exclusion");
        check(!node->forcedGlass() && node->alpha() == 1, "live exclusion restores alpha");
        check(node->backgroundBlurRect() == base::Rect(1,1,10,10), "native blur restored");
        window->setApplicationId("other.App"); check(node->forcedGlass(), "app ID change");
        for (auto role : {wm::WindowRole::Desktop, wm::WindowRole::Dock, wm::WindowRole::Panel,
                           wm::WindowRole::Notification, wm::WindowRole::Picker}) {
            window->setRole(role); check(!node->forcedGlass(), "excluded shell role");
        }
        window->setRole(wm::WindowRole::Normal); check(node->forcedGlass(), "normal role restored");
        window->setFullscreen(true); check(!node->forcedGlass(), "fullscreen excluded");
        window->setFullscreen(false); check(node->forcedGlass(), "fullscreen exit restores effect");
        check(s.update("{\"enabled\":false}"), "disable");
        check(!node->forcedGlass() && node->alpha() == 1 && child->alpha() == 1, "disable restores opacity");
        node->setOpaque(true); check(node->isOpaque(), "opaque classification after disable");
        check(s.reset(), "reset updates existing windows"); check(node->forcedGlass(), "reset live");
        check(s.update("{\"material\":false}"), "plain blur switch");
        check(node->forcedGlass() && !node->glass().enabled, "plain blur retains custom priority");
        auto smaller = pool->createBuffer({32,32}, 0, 128, render::PixelFormat::Rgba8888, nullptr);
        surface->attach(smaller, {}); surface->damage({0,0,32,32}); surface->commit();
        check(node->backgroundBlurRect() == base::Rect(0,0,32,32), "geometry commit updates forced rect");
        auto popupSurface = compositor.createSurface();
        popupSurface->attach(smaller, {}); popupSurface->commit();
        auto *popup = manager.createWindow(popupSurface.get(), {.type = wm::WindowType::Popup, .requestedSize = {32,32}});
        check(!popupSurface->node()->forcedGlass(), "popup excluded");
        manager.destroyWindow(popup);
        auto futureSurface = compositor.createSurface();
        futureSurface->attach(smaller, {}); futureSurface->commit();
        auto *future = manager.createWindow(futureSurface.get(), {.requestedSize = {32,32}});
        check(futureSurface->node()->forcedGlass() && !futureSurface->node()->glass().enabled,
              "future windows inherit current settings");
        manager.destroyWindow(future);
        check(s.reset(), "restore material before pixels");
        check(node->selectiveGlass() && child->selectiveGlass(), "selective default and subsurface inheritance");
        revision = node->revision();
        check(s.update("{\"textProtection\":75,\"imageProtection\":90,\"maskSmoothing\":65}"), "live mask controls");
        check(node->revision() > revision, "mask-only settings invalidate existing windows");
        check(s.reset(), "restore mask defaults");
        revision = node->revision();
        surface->damage({1,1,1,1}); surface->commit();
        check(node->revision() > revision, "neighbour sampling invalidates entire surface on damage");
        check(s.update("{\"backgroundOnly\":false}"), "uniform mode switch");
        check(!node->selectiveGlass() && !child->selectiveGlass(), "live selective mode disable");
        check(s.update("{\"backgroundOnly\":true}"), "selective mode switch");
        check(node->selectiveGlass(), "live selective mode enable");
        // Pixel check uses the exact surfaceless EGL path retained by remote.patch.
        auto renderer = render::EglRenderer::createSurfaceless(); check(bool(renderer), "surfaceless EGL");
        auto target = render::EglRenderTarget::createPbuffer(renderer->eglDisplay(), renderer->eglConfig(), {128,128});
        check(bool(target), "pbuffer");
        render::OutputRenderContext context;
        context.outputId = "test"; context.logicalViewport = {0,0,128,128}; context.nativeTargetSize = {128,128};
        renderer->setOutputContext(context);
        check(renderer->beginFrame(target.get()), "begin frame");
        renderer->clear({0,0,1,1});
        std::vector<unsigned char> pixels(64 * 64 * 4, 255);
        auto texture = renderer->createTexture({64,64}, pixels.data(), 256, render::PixelFormat::Rgba8888);
        scene::SurfaceNode painted;
        painted.setGeometry({16,16,64,64}); painted.setTexture(std::move(texture)); painted.setOpaque(true);
        painted.setForcedGlass({0,0,64,64}, 0, s.glass(), .5f);
        painted.render(*renderer);
        unsigned char pixel[4]; glReadPixels(40, 128-40, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
        check(pixel[0] > 100 && pixel[0] < 220 && pixel[2] > 230, "opaque client visibly transparent over native glass");
        // A flat neutral background alongside colour and greyscale detail.
        for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
            auto *p = pixels.data() + (y * 64 + x) * 4;
            if (x >= 4 && x < 24 && y >= 4 && y < 24) {
                p[0] = 255; p[1] = 0; p[2] = 0;
            } else if (x >= 32) {
                p[0] = p[1] = p[2] = ((x / 3 + y / 3) % 2) ? 0 : 255;
            }
        }
        check(renderer->updateTexture(painted.texture(), pixels.data(), 256, render::PixelFormat::Rgba8888),
              "selective test texture upload");
        const auto read = [&](int x, int y) {
            std::array<unsigned char, 4> result;
            glReadPixels(16 + x, 127 - (16 + y), 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
            return result;
        };
        renderer->clear({0,0,1,1});
        painted.setForcedGlass({0,0,64,64}, 0, s.glass(), .5f, true);
        painted.render(*renderer);
        auto flat = read(8,50), color = read(14,14), detail = read(45,30);
        check(flat[0] > 100 && flat[0] < 220 && flat[2] > 230, "neutral flat background becomes translucent");
        check(color[0] > 250 && color[1] < 3 && color[2] < 3, "chromatic image pixels remain opaque");
        check(detail[0] < 3 && detail[1] < 3 && detail[2] < 3, "greyscale dark detail remains opaque");
        auto lightDetail = read(48,30);
        check(lightDetail[0] > 240, "greyscale light detail remains protected");
        check(renderer->crystalBackgroundOpacity == 1
              && renderer->crystalDetection == render::BackgroundDetection{}
              && renderer->crystalBackgroundBounds == base::RectF(0,0,1,1), "selective shader state does not leak");
        renderer->clear({0,0,1,1});
        painted.setForcedGlass({0,0,64,64}, 0, s.glass(), .5f, false);
        painted.render(*renderer); color = read(14,14);
        check(color[0] > 100 && color[0] < 220 && color[2] > 80, "uniform fallback also fades media");
        renderer->clear({0,0,1,1});
        painted.setForcedGlass({0,0,64,64}, 0, s.glass(), 0, true);
        painted.render(*renderer); color = read(14,14);
        check(painted.alpha() == 0 && painted.contentAlpha() == 1 && !painted.isOpaque(),
              "100 percent background transparency keeps conservative classification");
        check(color[0] > 250 && color[2] < 3, "media visible at 100 percent background transparency");
        renderer->clear({0,0,1,1});
        painted.setAlpha(.5f); painted.render(*renderer); color = read(14,14);
        check(color[0] > 100 && color[0] < 150 && color[2] > 100,
              "client opacity still applies to protected content");
        // A neutral ramp is image detail, not evidence of a uniform background.
        painted.setAlpha(1);
        render::GlassParams plain;
        plain.enabled = false; plain.plainSigma = 0; plain.ignoresOpaqueBackdrop = true;
        for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
            auto *p = pixels.data() + (y * 64 + x) * 4;
            p[0] = p[1] = p[2] = (x / 4) * 17; p[3] = 255;
            if ((x < 8 || x >= 56) && (y < 8 || y >= 56)) {
                p[0] = 255; p[1] = p[2] = 0;
            }
        }
        check(renderer->updateTexture(painted.texture(), pixels.data(), 256, render::PixelFormat::Rgba8888),
              "neutral ramp upload");
        painted.setForcedGlass({0,0,64,64}, 0, plain, .5f, true);
        const auto checkRamp = [&] {
            for (int x = 2; x < 64; x += 4) {
                auto gray = read(x,40);
                check(std::abs(int(gray[2]) - int(gray[0])) < 3,
                      "neutral image ramp stays opaque despite its low saturation");
            }
            auto red = read(4,4);
            check(red[0] > 250 && red[2] < 3, "coloured image corner remains opaque");
        };
        renderer->clear({0,0,1,1}); painted.render(*renderer); checkRamp();
        check(render::isYuvVideoFormat(DRM_FORMAT_NV12) && render::isYuvVideoFormat(DRM_FORMAT_P010),
              "separate YUV video formats recognised");
        check(!render::isYuvVideoFormat(DRM_FORMAT_ARGB8888)
              && !render::isYuvVideoFormat(DRM_FORMAT_XRGB2101010),
              "accelerated RGB application buffers are not mistaken for video");
        // Use a real external EGLImage: all DMA-BUF imports use this sampler,
        // including full application windows, so skipping it broke gray backgrounds.
        auto source = painted.takeTexture();
        auto *glSource = dynamic_cast<render::GlTexture *>(source.get());
        auto createImage = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(eglGetProcAddress("eglCreateImageKHR"));
        auto bindImage = reinterpret_cast<PFNGLEGLIMAGETARGETTEXTURE2DOESPROC>(eglGetProcAddress("glEGLImageTargetTexture2DOES"));
        check(glSource && createImage && bindImage, "external texture test support");
        const EGLint attributes[] = {EGL_GL_TEXTURE_LEVEL_KHR, 0, EGL_NONE};
        auto image = createImage(renderer->eglDisplay(), eglGetCurrentContext(), EGL_GL_TEXTURE_2D_KHR,
                                 reinterpret_cast<EGLClientBuffer>(uintptr_t(glSource->name())), attributes);
        check(image != EGL_NO_IMAGE_KHR, "create real EGLImage");
        GLuint externalName; glGenTextures(1, &externalName);
        glBindTexture(GL_TEXTURE_EXTERNAL_OES, externalName);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        bindImage(GL_TEXTURE_EXTERNAL_OES, image);
        glBindTexture(GL_TEXTURE_EXTERNAL_OES, 0);
        check(glGetError() == GL_NO_ERROR, "external EGLImage binding");
        auto external = std::make_shared<render::EglImageTexture>(glSource->context(), image,
                                    externalName, base::Size(64,64), render::PixelFormat::Rgba8888);
        painted.setTexture(external);
        renderer->clear({0,0,1,1}); painted.render(*renderer); checkRamp();
        external->videoContent = true;
        renderer->clear({0,0,1,1}); painted.render(*renderer);
        auto videoGray = read(30,40);
        check(std::abs(int(videoGray[0]) - int(videoGray[2])) < 3,
              "identified separate video stays opaque even when grey");
        // Test flat backgrounds across light/dark themes, then compare every
        // protected text/icon pixel with the exact source (including AA shades).
        external->videoContent = false;
        for (bool useExternal : {false, true}) {
            painted.setTexture(useExternal ? external : source);
            for (int level : {0, 24, 80, 128, 200, 255}) {
                for (size_t i = 0; i < pixels.size(); i += 4) {
                    pixels[i] = pixels[i+1] = pixels[i+2] = level; pixels[i+3] = 255;
                }
                check(renderer->updateTexture(source.get(), pixels.data(), 256, render::PixelFormat::Rgba8888), "flat upload");
                renderer->clear({0,0,1,1}); painted.render(*renderer);
                auto bg = read(30,30);
                check(std::abs(int(bg[0]) - level / 2) <= 2 && int(bg[2]) - int(bg[0]) > 120,
                      "uniform light/dark neutral regions become translucent");
            }
            for (int background : {24, 240}) {
                for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
                    auto *p = pixels.data() + (y * 64 + x) * 4;
                    int value = background;
                    // Thin glyphs with low-contrast AA and an enclosed
                    // flat greyscale icon with a broad interior.
                    if (y >= 12 && y < 45 && x >= 12 && x <= 16)
                        value = x == 12 || x == 16 ? background + (background < 128 ? 2 : -2)
                                                  : 255 - background;
                    if (x >= 32 && x < 54 && y >= 20 && y < 44) value = 96;
                    p[0] = p[1] = p[2] = value; p[3] = 255;
                }
                check(renderer->updateTexture(source.get(), pixels.data(), 256, render::PixelFormat::Rgba8888), "text/icon upload");
                renderer->clear({0,0,1,1}); painted.render(*renderer);
                for (int y = 12; y < 45; ++y) for (int x = 12; x <= 16; ++x) {
                    auto p = read(x,y); int value = pixels[(y*64+x)*4];
                    if (x == 12 || x == 16) {
                        const float coverage = 2.0f / std::abs((255-background)-background);
                        const float expectedRed = value - background * (1-coverage) * .5f;
                        const float expectedBlue = expectedRed + 127.5f * (1-coverage);
                        check(std::abs(int(p[0])-expectedRed) <= 2 && std::abs(int(p[2])-expectedBlue) <= 2,
                              "antialiasing keeps foreground coverage without the original background fringe");
                    } else {
                        check(std::abs(int(p[0])-value) <= 1 && std::abs(int(p[2])-value) <= 1,
                              "foreground text cores keep their exact original colour");
                    }
                }
                // Pure background immediately beside the glyph must not retain
                // an opaque dark/light collar when the rest is transparent.
                auto besideText = read(11,28);
                check(std::abs(int(besideText[0])-background/2) <= 1
                      && std::abs(int(besideText[2])-(background/2+128)) <= 2,
                      "confirmed background reaches text contour without an opaque collar");
                auto icon = read(42,32);
                check(std::abs(int(icon[0])-96) <= 1 && std::abs(int(icon[2])-96) <= 1,
                      "enclosed uniform greyscale icon interior stays opaque");
            }
            // A 50% coverage stroke has a visible baked background fringe.
            // Compare against its analytic foreground/background composition,
            // then verify exact identity with background attenuation disabled.
            for (int background : {0, 255}) {
                for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
                    auto *p = pixels.data() + (y * 64 + x) * 4;
                    int value = background;
                    if (y >= 8 && y < 56 && x >= 30 && x <= 34)
                        value = x == 30 || x == 34 ? 128 : 255-background;
                    p[0] = p[1] = p[2] = value; p[3] = 255;
                }
                check(renderer->updateTexture(source.get(), pixels.data(), 256, render::PixelFormat::Rgba8888), "coverage fixture upload");
                for (float opacity : {0.5f, 0.0f, 1.0f}) {
                    painted.setForcedGlass({0,0,64,64}, 0, plain, opacity, true);
                    renderer->clear({0,0,1,1}); painted.render(*renderer);
                    auto edge = read(30,32), core = read(32,32);
                    const float coverage = background == 0 ? 128.f/255.f : 127.f/255.f;
                    const float bgRemoved = (1-coverage) * (1-opacity);
                    const float red = 128 - background * bgRemoved;
                    const float blue = red + 255 * bgRemoved;
                    check(std::abs(int(edge[0])-red) <= 2 && std::abs(int(edge[2])-blue) <= 2,
                          "AA coverage composes correctly at zero, half and full background opacity");
                    check(core[0] == 255-background && core[2] == 255-background,
                          "AA correction preserves original opaque foreground cores");
                }
                painted.setForcedGlass({0,0,64,64}, 0, plain, .5f, true);
            }
            // Web panels can differ from their border palette by one 8-bit
            // shade while sharing the same uniform background and font colour.
            for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
                auto *p = pixels.data() + (y * 64 + x) * 4;
                int value = x >= 10 && x < 54 && y >= 10 && y < 54 ? 25 : 24;
                if (y >= 16 && y < 48 && x >= 29 && x <= 33)
                    value = x == 29 || x == 33 ? 27 : 231;
                p[0] = p[1] = p[2] = value; p[3] = 255;
            }
            check(renderer->updateTexture(source.get(), pixels.data(), 256, render::PixelFormat::Rgba8888), "web panel coverage upload");
            renderer->clear({0,0,1,1}); painted.render(*renderer);
            auto webEdge = read(29,32);
            const float webCoverage = 2.f/206.f;
            const float webRed = 27 - 25*(1-webCoverage)*.5f;
            check(std::abs(int(webEdge[0])-webRed) <= 2
                  && std::abs(int(webEdge[2])-(webRed+127.5f*(1-webCoverage))) <= 2,
                  "small web panel shade differences do not retain an opaque antialias fringe");
            auto webAdjacent = read(28,32);
            check(std::abs(int(webAdjacent[2])-140) <= 2,
                  "one-level panel background stays transparent beside the stroke");
            // The navigation plate has a shallow trough between a bright rim
            // and its lower highlight. A one-level match along that trough
            // must not punch a horizontal slit through the two segments.
            for (int background : {28, 245}) {
                painted.setForcedGlass({0,0,64,64}, 0, plain, .5f, true, {1,1,1,.55f,1});
                for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
                    auto *p = pixels.data() + (y * 64 + x) * 4;
                    int value = background;
                    if (x >= 10 && x < 54 && y >= 16 && y < 40) {
                        value += std::min(10, 1 + std::max(0, std::abs(y-23)-1));
                        if (x == 32 || std::abs(x-20) == std::abs(y-27))
                            value = 128;
                    }
                    p[0] = p[1] = p[2] = value;
                    p[3] = 255;
                }
                check(renderer->updateTexture(source.get(), pixels.data(), 256, render::PixelFormat::Rgba8888),
                      "navigation gradient upload");
                renderer->clear({0,0,1,1}); painted.render(*renderer);
                for (int x = 12; x < 52; ++x) {
                    auto plate = read(x,23);
                    check(std::abs(int(plate[2])-int(plate[0])) <= 2,
                          "navigation plate keeps a continuous fill beneath both arrows");
                }
                auto outside = read(30,48);
                check(int(outside[2])-int(outside[0]) >= 125, "background outside plate remains transparent");
            }
            painted.setForcedGlass({0,0,64,64}, 0, plain, .5f, true);
            // Soft, baked-in button shadows move across both themes.
            // A small shade change must not switch the whole fringe to opaque.
            for (int background : {32, 230}) for (int offset : {0, 1, 3}) {
                const int alpha = offset == 1 ? 240 : 255;
                painted.setOpaque(alpha == 255);
                for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
                    auto *p = pixels.data() + (y * 64 + x) * 4;
                    int distance = std::max(std::abs(x-30-offset), std::abs(y-32)) - 10;
                    int shadow = std::max(0, 7-distance);
                    if (offset == 3 && distance > 0 && distance < 7)
                        shadow += (x+y) % 2; // Quantized shadow between controls.
                    int value = distance <= 0 ? background + 19 : background * alpha / 255 - shadow;
                    p[0] = p[1] = p[2] = value;
                    p[3] = distance <= 0 ? 255 : alpha;
                }
                check(renderer->updateTexture(source.get(), pixels.data(), 256, render::PixelFormat::Rgba8888),
                      "button shadow upload");
                renderer->clear({0,0,1,1}); painted.render(*renderer);
                for (int x = 41; x <= 48; ++x) {
                    auto fringe = read(x+offset,32);
                    check(std::abs(int(fringe[0])-background*alpha/510) <= 8
                          && std::abs(int(fringe[2])-int(fringe[0])-(255-alpha/2)) <= 2,
                          "soft button shadow does not create an opaque ring");
                }
                auto fill = read(30+offset,32);
                check(fill[0] == background+19 && fill[2] == background+19, "moving button keeps its opaque fill");
            }
            // Regression from the live settings window: distant text, a slider
            // and nonmatching edges must not cast stripes across flat regions.
            for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
                auto *p = pixels.data() + (y * 64 + x) * 4;
                int value = 24;
                if (y < 4 || x >= 60) value = 96;
                if ((y >= 12 && y <= 14 && x >= 12 && x <= 28)
                    || (y >= 40 && y <= 42 && x >= 10 && x < 60)) value = 200;
                p[0] = p[1] = p[2] = value; p[3] = 255;
            }
            check(renderer->updateTexture(source.get(), pixels.data(), 256, render::PixelFormat::Rgba8888), "distant content upload");
            renderer->clear({0,0,1,1}); painted.render(*renderer);
            for (int y = 10; y <= 30; ++y) for (int x = 36; x <= 54; ++x) {
                auto bg = read(x,y);
                check(std::abs(int(bg[0])-12) <= 1 && std::abs(int(bg[2])-140) <= 1,
                      "distant text and controls do not project bands into uniform background");
            }
            // Native translucent backgrounds participate in detection too.
            // The effect scales original premultiplied RGB and alpha together.
            painted.setOpaque(false);
            for (size_t i = 0; i < pixels.size(); i += 4) {
                pixels[i] = pixels[i+1] = pixels[i+2] = 40; pixels[i+3] = 128;
            }
            check(renderer->updateTexture(source.get(), pixels.data(), 256, render::PixelFormat::Rgba8888), "premultiplied upload");
            renderer->clear({0,0,1,1}); painted.render(*renderer);
            auto rgba = read(30,30);
            check(std::abs(int(rgba[0])-20) <= 1 && std::abs(int(rgba[2])-211) <= 1,
                  "native translucent background retains premultiplication when faded");
            // An embedded translucent icon has different RGB/alpha evidence and
            // keeps its original pixels, including its partially covered edges.
            for (int y = 16; y < 48; ++y) for (int x = 16; x < 48; ++x) {
                auto *p = pixels.data() + (y * 64 + x) * 4;
                p[0] = p[1] = p[2] = 60; p[3] = 96;
            }
            check(renderer->updateTexture(source.get(), pixels.data(), 256, render::PixelFormat::Rgba8888), "translucent icon upload");
            renderer->clear({0,0,1,1}); painted.render(*renderer);
            auto translucentIcon = read(30,30), translucentBackground = read(8,50);
            check(std::abs(int(translucentIcon[0])-60) <= 1 && std::abs(int(translucentIcon[2])-219) <= 1,
                  "translucent icon keeps its original alpha and colour");
            check(std::abs(int(translucentBackground[0])-20) <= 1,
                  "protecting translucent content does not veto its whole background");
            // Explicit application blur bounds outrank inferred background regions.
            painted.setOpaque(true);
            std::fill(pixels.begin(), pixels.end(), 255);
            check(renderer->updateTexture(source.get(), pixels.data(), 256, render::PixelFormat::Rgba8888), "semantic upload");
            painted.setBackgroundBlur({20,20,24,24}, 0);
            renderer->clear({0,0,1,1}); painted.render(*renderer);
            auto inside = read(30,30), outside = read(10,30);
            check(inside[0] < 140 && outside[0] < 140,
                  "native blur region does not veto other confidently detected backgrounds");
            ui::Path hint; hint.addRect({20,20,8,8});
            painted.setBackgroundBlur({20,20,24,24}, 0, {}, hint);
            renderer->clear({0,0,1,1}); painted.render(*renderer);
            check(read(30,30)[0] < 140,
                  "complex native hint does not disable background detection for the entire surface");
            painted.setBackgroundBlur({20,20,24,24}, 8);
            renderer->clear({0,0,1,1}); painted.render(*renderer);
            check(read(30,30)[0] < 140 && read(10,30)[0] < 140,
                  "rounded native hint does not disable other neutral panels");
            // A full-window native blur request is not a background semantic
            // mask. Large opaque grey buttons inside it keep their own fill.
            for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
                auto *p = pixels.data() + (y * 64 + x) * 4;
                int value = x >= 18 && x < 46 && y >= 18 && y < 46 ? 96 : 24;
                p[0] = p[1] = p[2] = value; p[3] = 255;
            }
            check(renderer->updateTexture(source.get(), pixels.data(), 256, render::PixelFormat::Rgba8888), "native blur button upload");
            painted.setBackgroundBlur({0,0,64,64}, 0);
            renderer->clear({0,0,1,1}); painted.render(*renderer);
            auto buttonFill = read(30,30), buttonBackground = read(8,50);
            check(buttonFill[0] == 96 && buttonFill[2] == 96,
                  "native blur request keeps the original opaque grey control fill");
            check(std::abs(int(buttonBackground[0])-12) <= 1,
                  "protecting a grey control keeps the surrounding background translucent");
            // A client shadow is excluded from evidence when its body is known.
            for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
                auto *p = pixels.data() + (y * 64 + x) * 4;
                const bool body = x >= 10 && x < 54 && y >= 10 && y < 54;
                p[0] = p[1] = p[2] = body ? 40 : 0; p[3] = body ? 128 : 0;
            }
            painted.setOpaque(false); painted.setBackgroundBlur({}, 0);
            check(renderer->updateTexture(source.get(), pixels.data(), 256, render::PixelFormat::Rgba8888), "client shadow upload");
            painted.setForcedGlass({0,0,64,64}, 0, plain, .5f, true, {}, {10,10,44,44});
            renderer->clear({0,0,1,1}); painted.render(*renderer);
            auto bodyPixel = read(30,30), shadowPixel = read(5,30);
            check(std::abs(int(bodyPixel[0])-20) <= 1 && std::abs(int(bodyPixel[2])-211) <= 1,
                  "transparent client shadow margins do not hide the background palette");
            check(shadowPixel[0] == 0 && shadowPixel[2] == 255,
                  "transparent padding keeps its native zero alpha");
            painted.setForcedGlass({0,0,64,64}, 0, plain, .5f, true);
            painted.setOpaque(true);
            painted.setBackgroundBlur({}, 0);
            // File-manager style side/body panels remain eligible independently,
            // including a native translucent sidebar beside an opaque body.
            for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
                auto *p = pixels.data() + (y * 64 + x) * 4;
                p[0] = p[1] = p[2] = x < 24 ? 40 : 80;
                p[3] = x < 24 ? 128 : 255;
            }
            painted.setOpaque(false);
            check(renderer->updateTexture(source.get(), pixels.data(), 256, render::PixelFormat::Rgba8888), "two panel upload");
            renderer->clear({0,0,1,1}); painted.render(*renderer);
            auto sidebar = read(12,50), body = read(50,50);
            check(std::abs(int(sidebar[0])-20) <= 1 && std::abs(int(body[0])-40) <= 1,
                  "preserving opaque controls does not disable neutral application panels");
            painted.setOpaque(true);
        }
        check(glGetError() == GL_NO_ERROR, "no GPU errors");
        renderer->endFrame();
        painted.setTexture({}); external.reset(); source.reset(); renderer->releaseTarget(target.get());
        std::cout << "Crystal Glass: configuration, live window policy, damage, subsurfaces and EGL pixels passed\n";
    } catch (const std::exception &e) { std::cerr << e.what() << '\n'; return 1; }
}
