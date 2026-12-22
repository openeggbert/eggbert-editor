// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// Generates a stand-in for a game directory for tests: sprite sheets drawn
// here (solid colours on the transparent blue), saved as bitmaps under the
// games' file names, and an "executable" holding the matching sprite
// tables between unrelated bytes. Nothing in it comes from a game.

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include "base/files.hpp"
#include "base/hash.hpp"
#include "base/text.hpp"
#include "world/atlas_table.hpp"

#include "check.hpp"
#include "image.hpp"

namespace eggbert::test {

inline const Colour blue{0, 0, 255};

inline Colour colour(int red, int green, int blue) {
    return {static_cast<std::uint8_t>(red), static_cast<std::uint8_t>(green),
            static_cast<std::uint8_t>(blue)};
}

// Colour of generated sprite `index` of a sheet; never pure blue.
inline Colour spriteColor(int sheet, int index) {
    return colour(40 + (index * 37) % 200, 30 + (index * 61 + sheet * 40) % 200,
                  (index * 13 + sheet * 70) % 200);
}

struct GeneratedSheet {
    Image image;
    std::vector<SpriteRect> sprites;
};

// A sheet of `count` sprites on a grid of `cellSize` cells. Sprite 5 is
// trimmed (smaller than its cell, with an offset) and sprite 6 has a blue
// hole in its middle, to exercise offsets and the transparent colour.
inline GeneratedSheet generateSheet(int sheetId, int count, int cellSize, int columns) {
    GeneratedSheet sheet;
    const int rows = (count + columns - 1) / columns;
    sheet.image = Image(columns * cellSize, rows * cellSize, blue);
    for (int index = 0; index < count; ++index) {
        SpriteRect sprite;
        const int cellX = (index % columns) * cellSize;
        const int cellY = (index / columns) * cellSize;
        if (index == 5) {
            sprite = {static_cast<std::int16_t>(cellX + 4), static_cast<std::int16_t>(cellY + 6),
                      12, 34, 40, 20};
        } else {
            sprite = {static_cast<std::int16_t>(cellX), static_cast<std::int16_t>(cellY), 0, 0,
                      static_cast<std::int16_t>(cellSize), static_cast<std::int16_t>(cellSize)};
        }
        sheet.image.fillRect(sprite.srcX, sprite.srcY, sprite.width, sprite.height,
                         spriteColor(sheetId, index));
        if (index == 6) {
            sheet.image.fillRect(sprite.srcX + 20, sprite.srcY + 20, 10, 10, blue);
        }
        sheet.sprites.push_back(sprite);
    }
    return sheet;
}

inline void appendTable(std::string &bytes, const std::vector<SpriteRect> &sprites) {
    const auto put = [&](int value) {
        bytes += (static_cast<char>(value & 0xFF));
        bytes += (static_cast<char>((value >> 8) & 0xFF));
    };
    put(static_cast<int>(sprites.size()));
    for (const auto &sprite : sprites) {
        put(sprite.srcX);
        put(sprite.srcY);
        put(sprite.offsetX);
        put(sprite.offsetY);
        put(sprite.width);
        put(sprite.height);
    }
}

inline void write(const std::string &path, const std::string &bytes) {
    CHECK(files::write(path, bytes));
}

// As a bitmap under the games' .blp name.
inline void saveBitmap(const Image &image, const std::string &path) { write(path, image.bmp()); }

// Digest of every file name and content below a directory.
inline std::string directoryDigest(const std::string &directory) {
    std::vector<std::string> paths;
    for (const auto &entry :
         std::filesystem::recursive_directory_iterator(files::native(directory))) {
        if (entry.is_regular_file()) {
            paths.push_back(files::fromNative(entry.path()));
        }
    }
    std::ranges::sort(paths);
    std::string all;
    for (const auto &path : paths) {
        const auto content = files::read(path);
        CHECK(content.has_value());
        all += path + '\0' + content.value_or(std::string());
    }
    return sha256(all);
}

struct Game {
    std::string root;
    GeneratedSheet tiles;
    GeneratedSheet elements;
    GeneratedSheet bigDecor;
    GeneratedSheet players;
};

// A generated stand-in for a first-game directory: upper-case names, sheets
// saved as bitmaps, and an "executable" holding the four sprite tables
// between unrelated bytes.
// With `lookAlikeHeight` the player table's sprite 10 gets that height in
// its record, so the bytes that follow it read as a table of that many
// sprites (what happens in a real executable when sheets are of similar
// size).
inline Game makeGame(const std::string &root, bool secondGame = false, int lookAlikeHeight = 0) {
    Game game;
    game.root = root;
    files::createDirectories(root + "/IMAGE08");
    files::createDirectories(root + "/DATA");
    write(root + (secondGame ? "/DATA/DEMO300.BLP" : "/DATA/DEMO200.BLP"), "recording");
    game.tiles = generateSheet(0, secondGame ? 441 : 246, 64, 16);
    game.elements = generateSheet(1, secondGame ? 289 : 187, 60, 16);
    game.bigDecor = generateSheet(2, secondGame ? 100 : 54, 128, 8);
    game.players = generateSheet(3, secondGame ? 336 : 291, 60, 16);
    if (lookAlikeHeight != 0) {
        game.players.sprites[10].height = static_cast<std::int16_t>(lookAlikeHeight);
    }
    saveBitmap(game.tiles.image, root + "/IMAGE08/OBJECT.BLP");
    saveBitmap(game.elements.image, root + "/IMAGE08/ELEMENT.BLP");
    // One sheet as an 8-bit palette bitmap, as the original IMAGE08 files are.
    write(root + "/IMAGE08/EXPLO.BLP", game.bigDecor.image.paletteBmp());
    for (int index = 0; index < 4; ++index) {
        saveBitmap(game.players.image, root + "/IMAGE08/BLUPI00" + std::to_string(index) + ".BLP");
    }
    std::string executable(5000, '\xEE');
    appendTable(executable, game.players.sprites);
    executable.append(std::string(333, '\xF1'));
    appendTable(executable, game.tiles.sprites);
    executable.append(std::string(1000, '\xE7'));
    appendTable(executable, game.elements.sprites);
    appendTable(executable, game.bigDecor.sprites);
    executable.append(std::string(2000, '\xFA'));
    write(root + "/GAME.EXE", executable);
    return game;
}

// Colours of the generated backdrop of a region: its left and right halves.
inline Colour backdropColor(int region, bool rightHalf) {
    return colour(20 + region * 30, rightHalf ? 90 : 40, rightHalf ? 60 : 120);
}

// Adds backdrop pictures decor000..decor00N (640 x 480, two coloured halves)
// to a generated game directory.
inline void addBackdrops(const Game &game, int count) {
    for (int region = 0; region < count; ++region) {
        Image image(640, 480, backdropColor(region, false));
        image.fillRect(320, 0, 320, 480, backdropColor(region, true));
        saveBitmap(image, game.root + "/IMAGE08/DECOR" + text::padded(region, 3) + ".BLP");
    }
}

// Adds music files: music 1 is a (silent, empty) standard MIDI file under
// the games' name, music 2 is a file that is not MIDI.
inline void addMusic(const Game &game) {
    files::createDirectories(game.root + "/SOUND");
    write(game.root + "/SOUND/MUSIC000.BLP",
          text::fromHex("4d546864000000060000000100604d54726b0000000400ff2f00"));
    write(game.root + "/SOUND/MUSIC001.BLP", "not a midi file");
}

} // namespace eggbert::test
