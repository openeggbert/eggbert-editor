// SPDX-License-Identifier: GPL-3.0-only
#include <algorithm>
#include <cstdio>
#include <exception>
#include <iostream>
#include <memory>

#include "CNAUI/application/Application.hpp"
#include "CNAUI/application/Platform.hpp"

#include "app/cli.hpp"
#include "app/main_window.hpp"
#include "app/smoke_test.hpp"
#include "base/files.hpp"
#include "base/settings.hpp"
#include "base/system.hpp"
#include "base/text.hpp"
#include "base/translation.hpp"

#ifdef EGGBERT_SECOND_RENDERER
#include <array>

#include "CNA/GraphicsRendererSelection.hpp"
#endif

namespace {

using eggbert::StringList;

StringList programArguments;

class Editor final : public cnaui::application::Application {
public:
    void start(cnaui::stage::Stage &stage) override {
        window_ = std::make_unique<eggbert::MainWindow>(stage);
        // The other windows, like panels that float, go with the main one.
        stage.addEventHandler(cnaui::stage::WindowEvent::WINDOW_HIDDEN,
                              [](cnaui::stage::WindowEvent &) {
                                  cnaui::application::Platform::exit();
                              });
        window_->show();
        // When the window is there, as all of this may ask something.
        cnaui::application::Platform::runLater([this] {
            // Files named on the command line open in tabs.
            for (const auto &argument : programArguments) {
                if (!argument.starts_with("--")) {
                    window_->openPath(argument);
                }
            }
            // Unsaved changes kept from a session that did not end normally.
            window_->checkRecovery();
        });
    }
    void stop() override { window_.reset(); }

private:
    std::unique_ptr<eggbert::MainWindow> window_;
};

} // namespace

int main(int argc, char **argv) {
    programArguments = eggbert::argumentsOf(argc, argv);
    const auto &arguments = programArguments;
    for (const auto &argument : arguments) {
        if (argument == "--version") {
            std::printf("Eggbert Editor %s\n", EGGBERT_EDITOR_VERSION);
            return 0;
        }
        if (argument == "--help") {
            std::printf("Usage: eggbert-editor [world files...]\n"
                        "       eggbert-editor --version\n"
                        "       eggbert-editor --smoke-test   (self check, needs no game data)\n"
                        "       eggbert-editor --smoke-test --game-data DIR\n"
                        "                      (self check that also draws with the game in DIR;\n"
                        "                       DIR is only read)\n\n%s",
                        eggbert::commandLineUsage().c_str());
            return 0;
        }
    }
    // Headless commands: neither a window nor a display.
    if (!arguments.empty() && eggbert::isCommandLineCommand(arguments.front())) {
        return eggbert::runCommandLine(arguments, std::cout, std::cerr);
    }
    if (const auto option = std::ranges::find(arguments, "--smoke-test");
        option != arguments.end()) {
        // Keep the self check away from the user's settings.
        eggbert::files::setProgramName("eggbert-editor-smoke-test", "Eggbert Editor");
        const auto data = std::ranges::find(arguments, "--game-data");
        if (data != arguments.end() && data + 1 == arguments.end()) {
            std::fprintf(stderr, "--game-data needs a directory\n");
            return 2;
        }
        return eggbert::runSmokeTest(data != arguments.end() ? *(data + 1) : std::string());
    }

    eggbert::files::setProgramName("openeggbert", "Eggbert Editor");
    // The interface language: the preference, else the system's, else
    // English. Untranslated texts stay English.
    const auto language = eggbert::resolveLanguage(
        eggbert::settings::text("appearance/language", "system"), eggbert::systemLanguage());
    if (eggbert::Catalog catalog; language != "en" && catalog.loadLanguage(language)) {
        eggbert::installCatalog(std::move(catalog));
    }
    try {
#ifdef EGGBERT_SECOND_RENDERER
        // The first that this machine can use.
        constexpr std::array renderers{CNA::GraphicsRendererType::OpenGL33,
                                       CNA::GraphicsRendererType::SdlGpu};
        CNA::GraphicsRendererSelection::SetFallbackChain(renderers);
#endif
        return cnaui::application::Application::launch<Editor>(argc, argv);
    } catch (const std::exception &error) {
        // Above all when nothing can draw the window.
        eggbert::showFatalError(
            "Eggbert Editor",
            eggbert::translate("Start", "The editor could not be started. If its window did not "
                                        "appear, a newer driver of the graphics card may help.") +
                "\n\n" + error.what());
        return 1;
    }
}
