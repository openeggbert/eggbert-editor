// SPDX-License-Identifier: GPL-3.0-only
#include "app/cli.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <optional>
#include <set>

#include "app/document_file.hpp"
#include "app/game_assets.hpp"
#include "app/png_export.hpp"
#include "app/probe_report.hpp"
#include "app/svg_export.hpp"
#include "base/files.hpp"
#include "world/doctor.hpp"
#include "world/game_convert.hpp"
#include "world/hex_model.hpp"
#include "world/merge.hpp"
#include "world/new_world.hpp"
#include "world/offset_map.hpp"
#include "world/demo_recording.hpp"
#include "world/revision_convert.hpp"
#include "world/scenario.hpp"
#include "world/text_world.hpp"

namespace eggbert {

namespace {

constexpr int exitOk = 0;
constexpr int exitFound = 1;
constexpr int exitUsage = 2;

std::optional<GameProfile> parseGame(const std::string &value) {
    if (value == "1") {
        return GameProfile::speedyBlupi1;
    }
    if (value == "2") {
        return GameProfile::speedyBlupi2;
    }
    return std::nullopt;
}

// The game a loaded world is read under. A Mobile Eggbert text world is
// always that game; --game chooses between the Windows games for the rest.
std::optional<GameProfile> gameOf(const DocumentFile &file, const std::string &option,
                                  std::ostream &err) {
    if (file.isTextWorld()) {
        if (!option.empty()) {
            err << file.path() << ": a Mobile Eggbert text world takes no --game\n";
            return std::nullopt;
        }
        return GameProfile::mobileEggbert;
    }
    if (option.empty()) {
        return GameProfile::unknown;
    }
    const auto game = parseGame(option);
    if (!game) {
        err << "eggbert-editor: --game takes 1 or 2\n";
    }
    return game;
}

// Splits arguments into positional ones and options; an option that takes a
// value consumes the next argument. Unknown options are an error.
struct Parsed {
    StringList positional;
    std::map<std::string, std::string, std::less<>> values;
    std::set<std::string, std::less<>> flags;
    std::string error;

    [[nodiscard]] std::string value(std::string_view option, const char *otherwise = "") const {
        const auto found = values.find(option);
        return found == values.end() ? otherwise : found->second;
    }
};

Parsed parse(const StringList &arguments, const StringList &valueOptions,
             const StringList &flagOptions) {
    Parsed parsed;
    for (std::size_t index = 0; index < arguments.size(); ++index) {
        const auto &argument = arguments[index];
        if (!argument.starts_with("--")) {
            parsed.positional << argument;
        } else if (valueOptions.contains(argument)) {
            if (index + 1 >= arguments.size()) {
                parsed.error = Phrase("%1 needs a value").arg(argument);
                return parsed;
            }
            parsed.values.insert_or_assign(argument, arguments[++index]);
        } else if (flagOptions.contains(argument)) {
            parsed.flags.insert(argument);
        } else {
            parsed.error = Phrase("unknown option %1").arg(argument);
            return parsed;
        }
    }
    return parsed;
}

// Set by usageError: export-batch tells a wrong option (exit 2, once) from
// a world that cannot be drawn (the batch goes on, exit 1).
bool usageErrorReported = false;

int usageError(std::ostream &err, const std::string &message) {
    usageErrorReported = true;
    err << "eggbert-editor: " << message << "\n" << commandLineUsage();
    return exitUsage;
}

std::optional<std::string> readFile(const std::string &path) {
    return files::read(path, DocumentFile::maximumBytes);
}

int info(const StringList &arguments, std::ostream &out, std::ostream &err) {
    const auto parsed = parse(arguments, {}, {"--events"});
    if (!parsed.error.empty() || parsed.positional.size() != 1) {
        return usageError(err, parsed.error.empty() ? "info needs one file"
                                                      : parsed.error);
    }
    // A Mobile Eggbert text world is another kind of file: described, never
    // treated as BLP.
    const auto bytes = readFile(parsed.positional[0]);
    if (bytes && bytes->size() <= 4 * 1024 * 1024 && looksLikeTextWorld(*bytes)) {
        out << files::name(parsed.positional[0]) << "\n" << TextWorld::parse(*bytes).describe();
        return exitOk;
    }
    // So is a demo recording of the games, which starts with the same four
    // bytes as a revision 1.0 world.
    if (bytes) {
        const auto raw = bytesOf(*bytes);
        if (looksLikeDemoRecording(raw)) {
            const auto recording = *DemoRecording::parse(raw);
            out << files::name(parsed.positional[0]) << "\n"
                << bytes->size() << " bytes\n"
                << recording.describe();
            if (parsed.flags.contains("--events")) {
                for (const auto &event : recording.events) {
                    out << "step " << event.time << ": "
                        << demoInputName(event.input) << "\n";
                }
            }
            return exitOk;
        }
    }
    auto loaded = DocumentFile::load(parsed.positional[0]);
    if (!loaded) {
        err << parsed.positional[0] << ": " << loaded.error().detail << "\n";
        return exitUsage;
    }
    const auto &document = loaded.value()->document();
    out << formatProbeReport(files::name(parsed.positional[0]), document.probe()) << "\n";
    out << formatWorldSummary(document.view()) << "\n";
    return exitOk;
}

int validate(const StringList &arguments, std::ostream &out, std::ostream &err) {
    const auto parsed = parse(arguments, {"--game"}, {});
    if (!parsed.error.empty() || parsed.positional.size() != 1) {
        return usageError(err, parsed.error.empty() ? "validate needs one file"
                                                      : parsed.error);
    }
    if (parsed.values.contains("--game") &&
        !parseGame(parsed.value("--game"))) {
        return usageError(err, "--game takes 1 or 2");
    }
    auto loaded = DocumentFile::load(parsed.positional[0]);
    if (!loaded) {
        err << parsed.positional[0] << ": " << loaded.error().detail << "\n";
        return exitUsage;
    }
    const auto game = gameOf(*loaded.value(), parsed.value("--game"), err);
    if (!game) {
        return exitUsage;
    }
    const auto profile = *game;
    const auto report = runDoctor(loaded.value()->document().view(), profile);
    for (const auto &finding : report.findings) {
        out << "[" << severityName(finding.severity) << "] "
            << finding.ruleId
            << " @" << finding.range.offset << "+" << finding.range.size << ": "
            << finding.message << "\n";
    }
    out << report.count(Severity::error) << " error(s), " << report.count(Severity::warning)
        << " warning(s), " << report.count(Severity::note) << " note(s)\n";
    return report.count(Severity::error) == 0 ? exitOk : exitFound;
}

int diff(const StringList &arguments, std::ostream &out, std::ostream &err) {
    const auto parsed = parse(arguments, {}, {});
    if (!parsed.error.empty() || parsed.positional.size() != 2) {
        return usageError(err, parsed.error.empty() ? "diff needs two files"
                                                      : parsed.error);
    }
    const auto left = readFile(parsed.positional[0]);
    const auto right = readFile(parsed.positional[1]);
    if (!left || !right) {
        err << (left ? parsed.positional[1] : parsed.positional[0]) << ": cannot be read\n";
        return exitUsage;
    }
    const auto common = std::min(left->size(), right->size());
    const auto ranges = differingRanges(bytesOf(*left).first(static_cast<std::size_t>(common)),
                                        bytesOf(*right).first(static_cast<std::size_t>(common)));
    // Offsets are named by the first file's layout.
    const auto probe = probeWorld(bytesOf(*left));
    std::size_t total = 0;
    const std::size_t listLimit = 500;
    std::size_t listed = 0;
    for (const auto &range : ranges) {
        total += range.size;
        if (listed++ >= listLimit) {
            continue;
        }
        const auto shown = std::min<std::size_t>(range.size, 16);
        out << "offset " << range.offset << ", " << range.size << " byte(s), "
            << offsetLabel(probe, range.offset) << ": "
            << formatHex(bytesOf(*left).subspan(range.offset, shown))
            << (shown < range.size ? " ..." : "") << " -> "
            << formatHex(bytesOf(*right).subspan(range.offset, shown))
            << (shown < range.size ? " ..." : "") << "\n";
    }
    if (ranges.size() > listLimit) {
        out << "... and " << ranges.size() - listLimit << " more range(s)\n";
    }
    if (left->size() != right->size()) {
        out << "sizes differ: " << left->size() << " and " << right->size() << " bytes\n";
    }
    const bool equal = ranges.empty() && left->size() == right->size();
    out << (equal ? std::string("identical\n")
                  : std::string(Phrase("%1 byte(s) in %2 range(s) differ\n").arg(total).arg(ranges.size())));
    return equal ? exitOk : exitFound;
}

std::shared_ptr<const GameAssets> exportArtwork(const std::string &directory, const DocumentFile &file,
                                                GameProfile &profile, std::ostream &err) {
    const auto found = detectGameProfile(directory).profile;
    // The pictures of the port are laid out for its text worlds only,
    // and those of the Windows games for theirs.
    if (found != GameProfile::unknown &&
        (found == GameProfile::mobileEggbert) != file.isTextWorld()) {
        err << directory << ": "
            << (file.isTextWorld()
                    ? "a Mobile Eggbert text world is drawn with the pictures of Mobile "
                      "Eggbert\n"
                    : "the pictures of Mobile Eggbert are for its text worlds\n");
        return nullptr;
    }
    if (profile == GameProfile::unknown) {
        profile = found;
    }
    if (profile == GameProfile::unknown) {
        err << directory << ": the game was not recognised; say --game 1 or --game 2\n";
        return nullptr;
    }
    const auto assets = GameAssets::load(directory, profile);
    if (!assets->usable()) {
        err << directory << ": its tiles cannot be drawn\n";
        for (const auto &line : assets->report()) {
            err << "  " << line << "\n";
        }
        return nullptr;
    }
    return assets;
}

int exportPng(const StringList &arguments, std::ostream &out, std::ostream &err) {
    const StringList off{"--no-foreground", "--no-bigdecor",
                          "--no-objects",    "--no-starts",
                          "--no-paths",      "--no-backdrop"};
    const StringList on{"--grid", "--labels",
                         "--transparent"};
    const auto parsed = parse(arguments,
                              {"--scale", "--crop",
                               "--game", "--game-data"},
                              off + on);
    if (!parsed.error.empty() || parsed.positional.size() != 2) {
        return usageError(err, parsed.error.empty()
                                   ? "export-png needs a world file and an output file"
                                   : parsed.error);
    }
    if (files::same(parsed.positional[0], parsed.positional[1])) {
        return usageError(err, "An image cannot replace its source world.");
    }
    PngExportOptions options;
    options.render.showLabels = parsed.flags.contains("--labels");
    options.render.showGrid = parsed.flags.contains("--grid");
    options.render.transparentBackground = parsed.flags.contains("--transparent");
    options.render.showForeground = !parsed.flags.contains("--no-foreground");
    options.render.showBigDecor = !parsed.flags.contains("--no-bigdecor");
    options.render.showObjects = !parsed.flags.contains("--no-objects");
    options.render.showStarts = !parsed.flags.contains("--no-starts");
    options.render.showPaths = !parsed.flags.contains("--no-paths");
    options.render.showBackdrop = !parsed.flags.contains("--no-backdrop");
    if (parsed.values.contains("--scale")) {
        options.pixelsPerCell = text::toInt(parsed.value("--scale")).value_or(0);
        if (options.pixelsPerCell < 1 || options.pixelsPerCell > 64) {
            return usageError(err, "--scale takes pixels per cell, 1 to 64");
        }
    }
    if (parsed.values.contains("--crop")) {
        const auto parts = text::split(parsed.value("--crop"), ',');
        bool ok = parts.size() == 4;
        std::array<int, 4> numbers{};
        for (std::size_t index = 0; ok && index < 4; ++index) {
            const auto number = text::toInt(parts[index]);
            ok = number.has_value();
            numbers[index] = number.value_or(0);
        }
        if (!ok || numbers[0] < 0 || numbers[1] < 0 || numbers[2] < 1 || numbers[3] < 1 ||
            numbers[0] > 99 || numbers[1] > 99 || numbers[0] + numbers[2] > 100 ||
            numbers[1] + numbers[3] > 100) {
            return usageError(err, "--crop takes x,y,width,height in cells inside "
                                                  "the 100 x 100 map");
        }
        options.crop = CellRect{{static_cast<std::size_t>(numbers[0]),
                                 static_cast<std::size_t>(numbers[1])},
                                {static_cast<std::size_t>(numbers[0] + numbers[2] - 1),
                                 static_cast<std::size_t>(numbers[1] + numbers[3] - 1)}};
    }
    if (parsed.values.contains("--game") &&
        !parseGame(parsed.value("--game"))) {
        return usageError(err, "--game takes 1 or 2");
    }
    auto loaded = DocumentFile::load(parsed.positional[0]);
    if (!loaded) {
        err << parsed.positional[0] << ": " << loaded.error().detail << "\n";
        return exitUsage;
    }
    const auto game = gameOf(*loaded.value(), parsed.value("--game"), err);
    if (!game) {
        return exitUsage;
    }
    auto profile = *game;
    if (parsed.values.contains("--game-data")) {
        const auto directory = parsed.value("--game-data");
        options.render.artwork = exportArtwork(directory, *loaded.value(), profile, err);
        if (!options.render.artwork) {
            return exitUsage;
        }
    }
    options.render.profile = profile;
    const auto result =
        exportWorldPng(loaded.value()->document().view(), profile, options, parsed.positional[1]);
    if (!result.ok) {
        err << parsed.positional[1] << ": " << result.error << "\n";
        return exitUsage;
    }
    out << parsed.positional[1] << ": " << result.width << " x " << result.height << " pixels\n";
    return exitOk;
}

bool writeNewFile(const std::string &path, std::span<const std::byte> bytes) {
    return files::write(path, stringOf(bytes));
}

int create(const StringList &arguments, std::ostream &out, std::ostream &err) {
    const auto parsed = parse(arguments, {"--game"}, {});
    auto game = GameProfile::unknown;
    if (parsed.values.contains("--game")) {
        const auto wanted = parsed.value("--game");
        game = wanted == "mobile"
                   ? GameProfile::mobileEggbert
                   : parseGame(wanted).value_or(GameProfile::unknown);
    }
    if (!parsed.error.empty() || parsed.positional.size() != 1 ||
        game == GameProfile::unknown) {
        return usageError(err,
                          parsed.error.empty()
                              ? "new needs an output file and --game 1|2|mobile"
                              : parsed.error);
    }
    const auto &path = parsed.positional[0];
    if (files::exists(path)) {
        err << path << ": already exists; new never overwrites a file\n";
        return exitUsage;
    }
    if (game == GameProfile::mobileEggbert) {
        const auto text = newTextWorld();
        if (!files::write(path, text)) {
            err << path << ": cannot be written\n";
            return exitUsage;
        }
        out << path << ": new Mobile Eggbert text world, " << text.size() << " bytes\n";
        return exitOk;
    }
    const auto bytes = newWorld(game);
    if (!writeNewFile(path, bytes)) {
        err << path << ": cannot be written\n";
        return exitUsage;
    }
    const auto &revision = *findRevision(newWorldRevision(game));
    out << path << ": new world, revision " << revision.major << "." << revision.minor << ", "
        << bytes.size() << " bytes\n";
    return exitOk;
}

int convert(const StringList &arguments, std::ostream &out, std::ostream &err) {
    const auto parsed = parse(arguments, {"--to"}, {"--allow-loss"});
    if (!parsed.error.empty() || parsed.positional.size() != 2 ||
        !parsed.values.contains("--to")) {
        return usageError(err, parsed.error.empty()
                                   ? "convert needs a world file, an output file "
                                                    "and --to 1.0|1.1|1.2|1.3"
                                   : parsed.error);
    }
    const auto wanted = parsed.value("--to");
    auto target = FormatRevision::unknown;
    for (const auto &revision : knownRevisions) {
        if (wanted == Phrase("%1.%2").arg(revision.major).arg(revision.minor)) {
            target = revision.revision;
        }
    }
    if (target == FormatRevision::unknown) {
        return usageError(err, "--to takes 1.0, 1.1, 1.2 or 1.3");
    }
    const auto source = readFile(parsed.positional[0]);
    if (!source) {
        err << parsed.positional[0] << ": cannot be read\n";
        return exitUsage;
    }
    if (files::exists(parsed.positional[1])) {
        err << parsed.positional[1] << ": already exists; convert never overwrites a file\n";
        return exitUsage;
    }
    const auto converted = convertRevision(
        bytesOf(*source),
        target, parsed.flags.contains("--allow-loss"));
    if (!converted) {
        err << parsed.positional[0] << ": " << converted.error().detail
            << (converted.error().error == ConversionError::wouldLoseData
                    ? " Use --allow-loss to convert anyway.\n"
                    : "\n");
        return converted.error().error == ConversionError::wouldLoseData ? exitFound : exitUsage;
    }
    if (!writeNewFile(parsed.positional[1], converted->bytes)) {
        err << parsed.positional[1] << ": cannot be written\n";
        return exitUsage;
    }
    out << parsed.positional[1] << ": revision " << wanted << ", " << converted->bytes.size()
        << " bytes\n";
    for (const auto &note : converted->notes) {
        out << "  " << note << "\n";
    }
    return exitOk;
}

std::string itemName(GameItem item) {
    switch (item) {
    case GameItem::foregroundTile:
        return "foreground tile";
    case GameItem::bigDecorTile:
        return "bigDecor tile";
    case GameItem::objectType:
        return "object type";
    case GameItem::objectIcon:
        return "object picture";
    case GameItem::region:
        return "region";
    }
    return {};
}

} // namespace

std::string describeGameNote(const GameConversionNote &note) {
    auto where = std::string();
    if (note.firstCell) {
        where = Phrase(", first at cell %1,%2").arg(note.firstCell->x).arg(note.firstCell->y);
    } else if (note.firstSlot) {
        where = Phrase(", first in slot %1").arg(*note.firstSlot);
    }
    return Phrase("[%1] %2 %3 (%4 place(s)%5): %6")
        .arg(note.kind == CarryKind::unknownToTarget ? "unknown"
                                                     : "differs",
             itemName(note.item))
        .arg(note.value)
        .arg(note.count)
        .arg(where, note.text);
}

namespace {

int convertGameCommand(const StringList &arguments, std::ostream &out, std::ostream &err) {
    const auto parsed = parse(arguments,
                              {"--from", "--to",
                               "--unknown"},
                              {});
    const auto game = [&](const std::string &option) {
        return parsed.values.contains(option)
                   ? parseGame(parsed.value(option)).value_or(GameProfile::unknown)
                   : GameProfile::unknown;
    };
    const auto from = game("--from");
    const auto to = game("--to");
    auto policy = UnknownPolicy::refuse;
    const auto wanted = parsed.value("--unknown", "refuse");
    if (wanted == "keep") {
        policy = UnknownPolicy::keep;
    } else if (wanted == "remove") {
        policy = UnknownPolicy::remove;
    } else if (wanted != "refuse") {
        return usageError(err, "--unknown takes refuse, keep or remove");
    }
    if (!parsed.error.empty() || parsed.positional.size() != 2 ||
        from == GameProfile::unknown || to == GameProfile::unknown || from == to) {
        return usageError(err, parsed.error.empty()
                                   ? "convert-game needs a world file, an output "
                                                    "file, --from 1|2 and --to with the other "
                                                    "game"
                                   : parsed.error);
    }
    const auto source = readFile(parsed.positional[0]);
    if (!source) {
        err << parsed.positional[0] << ": cannot be read\n";
        return exitUsage;
    }
    if (files::exists(parsed.positional[1])) {
        err << parsed.positional[1] << ": already exists; convert-game never overwrites a file\n";
        return exitUsage;
    }
    const auto bytes = bytesOf(*source);
    const auto converted = convertGame(bytes, from, to, policy);
    if (!converted) {
        err << parsed.positional[0] << ": " << converted.error().detail
            << "\n";
        if (converted.error().error != ConversionError::wouldLoseData) {
            return exitUsage;
        }
        // Say what they are, so the choice between keep and remove is informed.
        if (const auto kept = convertGame(bytes, from, to, UnknownPolicy::keep)) {
            for (const auto &note : kept->notes) {
                err << "  " << describeGameNote(note) << "\n";
            }
        }
        err << "Use --unknown keep to leave them stored or --unknown remove to clear them.\n";
        return exitFound;
    }
    if (!writeNewFile(parsed.positional[1], converted->bytes)) {
        err << parsed.positional[1] << ": cannot be written\n";
        return exitUsage;
    }
    out << parsed.positional[1] << ": for game " << (to == GameProfile::speedyBlupi1 ? 1 : 2)
        << ", " << converted->bytes.size() << " bytes";
    if (converted->removedCount != 0) {
        out << ", " << converted->removedCount << " place(s) cleared";
    }
    out << "\n";
    for (const auto &note : converted->revisionNotes) {
        out << "  " << note << "\n";
    }
    for (const auto &note : converted->notes) {
        out << "  " << describeGameNote(note) << "\n";
    }
    return exitOk;
}

// The facts of a world file for the scenario commands; the game profile
// matters for what World Doctor reports.
std::optional<std::vector<WorldFact>> scenarioFacts(const Parsed &parsed, std::ostream &err,
                                                    int &code) {
    if (parsed.values.contains("--game") &&
        !parseGame(parsed.value("--game"))) {
        code = usageError(err, "--game takes 1 or 2");
        return std::nullopt;
    }
    auto loaded = DocumentFile::load(parsed.positional[0]);
    if (!loaded) {
        err << parsed.positional[0] << ": " << loaded.error().detail << "\n";
        code = exitUsage;
        return std::nullopt;
    }
    const auto game = gameOf(*loaded.value(), parsed.value("--game"), err);
    if (!game) {
        code = exitUsage;
        return std::nullopt;
    }
    return worldFacts(loaded.value()->document().view(), *game);
}

int scenarioRecord(const StringList &arguments, std::ostream &out, std::ostream &err) {
    const auto parsed = parse(arguments, {"--game"}, {});
    if (!parsed.error.empty() || parsed.positional.size() != 2) {
        return usageError(err, parsed.error.empty()
                                   ? "scenario-record needs a world file and an "
                                                    "output file"
                                   : parsed.error);
    }
    const auto &path = parsed.positional[1];
    if (files::exists(path)) {
        err << path << ": already exists; scenario-record never overwrites a file\n";
        return exitUsage;
    }
    int code = exitUsage;
    const auto facts = scenarioFacts(parsed, err, code);
    if (!facts) {
        return code;
    }
    const auto text = recordScenario(*facts);
    if (!files::write(path, text)) {
        err << path << ": cannot be written\n";
        return exitUsage;
    }
    out << path << ": " << facts->size() << " expectation(s) recorded\n";
    return exitOk;
}

int scenarioCheck(const StringList &arguments, std::ostream &out, std::ostream &err) {
    const auto parsed = parse(arguments, {"--game"}, {});
    if (!parsed.error.empty() || parsed.positional.size() != 2) {
        return usageError(err, parsed.error.empty()
                                   ? "scenario-check needs a world file and a "
                                                    "scenario file"
                                   : parsed.error);
    }
    const auto scenario = readFile(parsed.positional[1]);
    if (!scenario) {
        err << parsed.positional[1] << ": cannot be read\n";
        return exitUsage;
    }
    int code = exitUsage;
    const auto facts = scenarioFacts(parsed, err, code);
    if (!facts) {
        return code;
    }
    const auto result = checkScenario(
        *scenario,
        *facts);
    if (!result) {
        err << parsed.positional[1] << ": " << result.error() << "\n";
        return exitUsage;
    }
    for (const auto &failure : result->failures) {
        out << failure << "\n";
    }
    out << result->checked << " expectation(s) checked, " << result->failures.size()
        << " failed\n";
    return result->failures.empty() ? exitOk : exitFound;
}

int exportSvg(const StringList &arguments, std::ostream &out, std::ostream &err) {
    const StringList off{"--no-foreground", "--no-bigdecor",
                          "--no-objects", "--no-starts",
                          "--schematic"};
    const auto parsed = parse(arguments, {"--scale", "--game",
                                          "--game-data"}, off);
    if (!parsed.error.empty() || parsed.positional.size() != 2) {
        return usageError(err, parsed.error.empty()
                                   ? "export-svg needs a world file and an output "
                                                    "file"
                                   : parsed.error);
    }
    if (files::same(parsed.positional[0], parsed.positional[1])) {
        return usageError(err, "An image cannot replace its source world.");
    }
    SvgExportOptions options;
    if (parsed.values.contains("--scale")) {
        options.cellSize = text::toInt(parsed.value("--scale")).value_or(0);
        if (options.cellSize < 1 || options.cellSize > 64) {
            return usageError(err, "--scale takes 1 to 64");
        }
    }
    options.showForeground = !parsed.flags.contains("--no-foreground");
    options.showBigDecor = !parsed.flags.contains("--no-bigdecor");
    options.showObjects = !parsed.flags.contains("--no-objects");
    options.showStarts = !parsed.flags.contains("--no-starts");
    auto loaded = DocumentFile::load(parsed.positional[0]);
    if (!loaded) {
        err << parsed.positional[0] << ": " << loaded.error().detail << "\n";
        return exitUsage;
    }
    const auto &documentFile = *loaded.value();
    if (!documentFile.document().view().foreground()) {
        return usageError(err, "The world has no complete tile layer.");
    }
    auto profile = gameOf(documentFile, parsed.value("--game"), err);
    if (!profile) {
        return exitUsage;
    }
    std::string directory = parsed.value("--game-data");
    if (parsed.flags.contains("--schematic")) {
        if (!directory.empty()) {
            return usageError(err, "Choose either --schematic or --game-data.");
        }
    } else {
        if (directory.empty()) {
            auto folder = files::parent(files::absolute(documentFile.path()));
            if (documentFile.isTextWorld()) {
                for (int level = 0; level < 3; ++level) {
                    if (!GameAssets::mobileContentDirectory(folder).empty()) {
                        directory = folder;
                        break;
                    }
                    folder = files::parent(folder);
                }
            } else if (text::equalsIgnoringCase(files::name(folder), "DATA")) {
                directory = files::parent(folder);
            }
        }
        if (directory.empty()) {
            return usageError(err, "Supply the installation with --game-data DIR "
                                                  "or use --schematic for a diagram.");
        }
        options.artwork = exportArtwork(directory, documentFile, *profile, err);
        if (!options.artwork) {
            return exitUsage;
        }
    }
    const auto svg = renderWorldSvg(loaded.value()->document().view(), options);
    if (svg.empty()) {
        err << parsed.positional[0] << ": could not render the SVG\n";
        return exitUsage;
    }
    if (!files::write(parsed.positional[1], svg)) {
        err << parsed.positional[1] << ": cannot be written\n";
        return exitUsage;
    }
    out << parsed.positional[1] << (options.artwork ? ": artwork SVG, " : ": schematic SVG, ") << svg.size() << " bytes\n";
    return exitOk;
}

// export-png for several worlds: OUTDIR, then the files; every option of
// export-png applies to each.
int exportBatch(const StringList &arguments, std::ostream &out, std::ostream &err) {
    StringList options;
    StringList positional;
    static const StringList withValue{"--scale", "--crop",
                                       "--game", "--game-data"};
    for (std::size_t index = 0; index < arguments.size(); ++index) {
        if (arguments[index].starts_with("--")) {
            options << arguments[index];
            if (withValue.contains(arguments[index]) && index + 1 < arguments.size()) {
                options << arguments[++index];
            }
        } else {
            positional << arguments[index];
        }
    }
    if (positional.size() < 2) {
        return usageError(err, "export-batch needs an output directory and at "
                                              "least one world file");
    }
    const auto directory = positional.front();
    positional.erase(positional.begin());
    if (!files::isDirectory(directory)) {
        err << directory << ": not an existing directory\n";
        return exitUsage;
    }
    // Two inputs must not write the same picture.
    std::set<std::string> names;
    for (const auto &path : positional) {
        const auto name = text::lower(files::baseName(path));
        if (names.contains(name)) {
            err << path << ": another input has the same name; nothing was written\n";
            return exitUsage;
        }
        const auto target = files::join(directory, files::baseName(path) + ".png");
        for (const auto &source : positional) {
            if (files::same(source, target)) {
                return usageError(err, "An image cannot replace an input world.");
            }
        }
        names.insert(name);
    }
    std::size_t failed = 0;
    for (const auto &path : positional) {
        const auto target =
            files::join(directory, files::baseName(path) + ".png");
        usageErrorReported = false;
        if (exportPng(StringList{path, target} + options, out, err) != exitOk) {
            if (usageErrorReported) {
                // The options are the same for every world: nothing to go on with.
                return exitUsage;
            }
            ++failed;
        }
    }
    out << positional.size() - failed << " of " << positional.size() << " picture(s) written to "
        << directory << "\n";
    return failed == 0 ? exitOk : exitFound;
}

int merge(const StringList &arguments, std::ostream &out, std::ostream &err) {
    const auto parsed = parse(arguments, {"--prefer"}, {});
    auto preference = MergePreference::none;
    const auto wanted = parsed.value("--prefer");
    if (wanted == "mine") {
        preference = MergePreference::mine;
    } else if (wanted == "theirs") {
        preference = MergePreference::theirs;
    } else if (!wanted.empty()) {
        return usageError(err, "--prefer takes mine or theirs");
    }
    if (!parsed.error.empty() || parsed.positional.size() != 4) {
        return usageError(err, parsed.error.empty()
                                   ? "merge needs BASE, MINE, THEIRS and an "
                                                    "output file"
                                   : parsed.error);
    }
    std::optional<std::string> inputs[3];
    for (std::size_t index = 0; index < 3; ++index) {
        inputs[index] = readFile(parsed.positional[index]);
        if (!inputs[index]) {
            err << parsed.positional[index] << ": cannot be read\n";
            return exitUsage;
        }
    }
    const auto &target = parsed.positional[3];
    if (files::exists(target)) {
        err << target << ": already exists; merge never overwrites a file\n";
        return exitUsage;
    }
    // Mobile Eggbert text worlds are merged value by value like the rest,
    // on the layout the editor holds them in, and the result is MINE's text
    // with the merged values.
    std::unique_ptr<DocumentFile> textMine;
    std::vector<std::byte> images[3];
    std::span<const std::byte> sides[3] = {bytesOf(*inputs[0]), bytesOf(*inputs[1]),
                                           bytesOf(*inputs[2])};
    if (looksLikeTextWorld(*inputs[1])) {
        auto loaded = DocumentFile::load(parsed.positional[1]);
        if (!loaded) {
            err << parsed.positional[1] << ": " << loaded.error().detail << "\n";
            return exitUsage;
        }
        textMine = std::move(loaded.value());
        for (std::size_t index = 0; index < 3; ++index) {
            auto image = textMine->documentBytesOf(*inputs[index]);
            if (!image) {
                err << parsed.positional[index] << ": " << image.error() << "\n";
                return exitUsage;
            }
            images[index] = std::move(*image);
            sides[index] = images[index];
        }
    }
    const auto merged = mergeWorlds(sides[0], sides[1], sides[2], preference);
    if (!merged) {
        err << merged.error() << "\n";
        return exitUsage;
    }
    const auto probe = probeWorld(sides[0]);
    auto &list = merged->conflicts.empty() || preference != MergePreference::none ? out : err;
    for (const auto &conflict : merged->conflicts) {
        const auto shown = std::min<std::size_t>(conflict.range.size, 16);
        const auto hex = [&](std::span<const std::byte> side) {
            return formatHex(side.subspan(conflict.range.offset, shown)) +
                   (shown < conflict.range.size ? " ..." : std::string());
        };
        list << "conflict at offset " << conflict.range.offset << ", " << conflict.range.size
             << " byte(s), " << offsetLabel(probe, conflict.range.offset)
             << ": base " << hex(sides[0]) << " | mine " << hex(sides[1]) << " | theirs "
             << hex(sides[2]) << "\n";
    }
    if (!merged->conflicts.empty() && preference == MergePreference::none) {
        err << merged->conflicts.size()
            << " conflict(s); nothing was written. Use --prefer mine or --prefer theirs to "
               "take one side for them.\n";
        return exitFound;
    }
    if (textMine) {
        auto wanted = merged->bytes;
        mirrorTextWorldStart(wanted);
        // What the editor preserves keeps MINE's values, as in its window.
        for (const auto &range : textMine->document().protectedRanges()) {
            std::copy_n(sides[1].begin() + static_cast<std::ptrdiff_t>(range.offset), range.size,
                        wanted.begin() + static_cast<std::ptrdiff_t>(range.offset));
        }
        EditBuilder builder(textMine->document());
        for (const auto &range : differingRanges(sides[1], wanted)) {
            builder.setBytes(range.offset,
                             std::span<const std::byte>(wanted).subspan(range.offset, range.size));
        }
        if (builder.hasChanges() && !textMine->document().apply(builder.build("Merge"))) {
            err << target << ": the merged world cannot be written as text\n";
            return exitUsage;
        }
        if (const auto saved = textMine->saveAs(target, false); !saved.ok()) {
            err << target << ": cannot be written"
                << (saved.detail.empty() ? std::string() : ": " + saved.detail)
                << "\n";
            return exitUsage;
        }
    } else if (!writeNewFile(target, merged->bytes)) {
        err << target << ": cannot be written\n";
        return exitUsage;
    }
    out << target << ": " << merged->fromMine << " element(s) from mine, " << merged->fromTheirs
        << " from theirs, " << merged->agreed << " changed alike, " << merged->conflicts.size()
        << " conflict(s)"
        << (merged->conflicts.empty()
                ? ""
                : preference == MergePreference::mine ? " resolved for mine" : " resolved for theirs")
        << "\n";
    return exitOk;
}

} // namespace

bool isCommandLineCommand(const std::string &name) {
    return name == "info" || name == "validate" ||
           name == "diff" || name == "export-png" ||
           name == "convert" || name == "new" ||
           name == "convert-game" || name == "merge" ||
           name == "export-svg" || name == "export-batch" ||
           name == "scenario-record" || name == "scenario-check";
}

std::string commandLineUsage() {
    return "Commands (read-only; no window is opened):\n"
        "  eggbert-editor info FILE [--events]\n"
        "      structural report and decoded summary of a world file; a Mobile\n"
        "      Eggbert text world is described instead, and so is a demo recording of\n"
        "      the games (its keys, with --events every recorded event)\n"
        "  eggbert-editor validate FILE [--game 1|2]\n"
        "      World Doctor findings; exit 1 when there are errors\n"
        "  eggbert-editor diff FILE OTHER\n"
        "      differing byte ranges with their structural names; exit 1 when different\n"
        "  eggbert-editor export-png FILE OUT.png [--scale 1..64] [--crop x,y,w,h]\n"
        "      [--game 1|2] [--game-data DIR] [--no-foreground] [--no-bigdecor]\n"
        "      [--no-objects] [--no-starts] [--no-paths] [--no-backdrop] [--grid]\n"
        "      [--labels] [--transparent]\n"
        "      picture of the world, or of a crop given in cells\n"
        "  eggbert-editor export-batch OUTDIR FILE... [options of export-png]\n"
        "      one picture per world, named after it, in an existing directory; exit 1\n"
        "      when some could not be written\n"
        "  eggbert-editor export-svg FILE OUT.svg [--scale 1..64] [--no-foreground]\n"
        "      [--no-bigdecor] [--no-objects] [--no-starts]\n"
        "      [--game 1|2] [--game-data DIR | --schematic]\n"
        "      embeds native-resolution game artwork or writes a labelled schematic\n"
        "  eggbert-editor convert FILE OUT --to 1.0|1.1|1.2|1.3 [--allow-loss]\n"
        "      a copy of the world in another revision; OUT must not exist; exit 1 when\n"
        "      the target cannot store everything and --allow-loss is not given\n"
        "  eggbert-editor convert-game FILE OUT --from 1|2 --to 2|1\n"
        "      [--unknown refuse|keep|remove]\n"
        "      a copy for the other game, with every value that game does not know or\n"
        "      treats differently listed; OUT must not exist; exit 1 when values the\n"
        "      game does not know exist and neither keep nor remove was chosen\n"
        "  eggbert-editor merge BASE MINE THEIRS OUT [--prefer mine|theirs]\n"
        "      combines the changes two worlds made to a common base, element by\n"
        "      element; exit 1 and nothing written when both changed the same element\n"
        "      differently and no side is preferred\n"
        "  eggbert-editor new OUT --game 1|2|mobile\n"
        "      the world the game's own editor starts with; OUT must not exist; for\n"
        "      mobile a Mobile Eggbert text world\n"
        "  eggbert-editor scenario-record FILE OUT.txt [--game 1|2]\n"
        "      writes what is true of a world now (counts of tiles and objects, header\n"
        "      values, World Doctor findings) as expectations; OUT must not exist\n"
        "  eggbert-editor scenario-check FILE SCENARIO.txt [--game 1|2]\n"
        "      checks a world against recorded expectations; exit 1 when some fail\n"
        "A Mobile Eggbert text world is taken by validate, the export commands,\n"
        "merge and the scenario commands under its own game: --game is not given,\n"
        "--game-data is the port's folder, and merge writes text. convert and\n"
        "convert-game are for .blp worlds only.\n"
        "Exit codes: 0 success, 1 findings, differences, refused loss, merge\n"
        "conflicts, pictures that could not be written or failed expectations,\n"
        "2 usage or file error.\n";
}

int runCommandLine(const StringList &arguments, std::ostream &out, std::ostream &err) {
    if (arguments.empty() || !isCommandLineCommand(arguments[0])) {
        return usageError(err, "unknown command");
    }
    const StringList rest(arguments.begin() + 1, arguments.end());
    int code = exitUsage;
    if (arguments[0] == "info") {
        code = info(rest, out, err);
    } else if (arguments[0] == "validate") {
        code = validate(rest, out, err);
    } else if (arguments[0] == "diff") {
        code = diff(rest, out, err);
    } else if (arguments[0] == "convert") {
        code = convert(rest, out, err);
    } else if (arguments[0] == "new") {
        code = create(rest, out, err);
    } else if (arguments[0] == "convert-game") {
        code = convertGameCommand(rest, out, err);
    } else if (arguments[0] == "merge") {
        code = merge(rest, out, err);
    } else if (arguments[0] == "export-svg") {
        code = exportSvg(rest, out, err);
    } else if (arguments[0] == "export-batch") {
        code = exportBatch(rest, out, err);
    } else if (arguments[0] == "scenario-record") {
        code = scenarioRecord(rest, out, err);
    } else if (arguments[0] == "scenario-check") {
        code = scenarioCheck(rest, out, err);
    } else {
        code = exportPng(rest, out, err);
    }
    out.flush();
    err.flush();
    return code;
}

} // namespace eggbert
