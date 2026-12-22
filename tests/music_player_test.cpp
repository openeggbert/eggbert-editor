// SPDX-License-Identifier: GPL-3.0-only
//
// The music player starts and stops an external MIDI player. The test uses
// a stand-in command; no sound is produced and no game file is used.

#include "app/music_player.hpp"

#include "base/files.hpp"

#include "check.hpp"
#include "desk.hpp"
#include "fixture.hpp"
#include "generated_game.hpp"

using namespace eggbert;
using namespace eggbert::test;

int main() {
    Desk desk("music-player");


    const TemporaryDirectory dir;
    Game game;
    game.root = dir.filePath("game");
    files::createDirectories(game.root);
    addMusic(game);
    const auto midi = game.root + "/SOUND/MUSIC000.BLP";
    const auto notMidi = game.root + "/SOUND/MUSIC001.BLP";
    const auto digest = directoryDigest(game.root);

    // Command lines.
    {
        const auto backend = MusicPlayer::backendFromCommand("  myplayer -q \"two words\" %f ");
        CHECK(backend.has_value());
        CHECK_EQ(backend->program, std::string("myplayer"));
        CHECK((backend->arguments == StringList{"-q", "two words", "%f"}));
        // Without a place for the file it goes last.
        CHECK((MusicPlayer::backendFromCommand("p -x")->arguments == StringList{"-x", "%f"}));
        CHECK(!MusicPlayer::backendFromCommand("   ").has_value());
        // The user's command takes precedence over anything installed.
        settings::setText("music/command", "/bin/echo %f");
        CHECK(MusicPlayer::detectBackend().has_value());
        CHECK_EQ(MusicPlayer::detectBackend()->program, std::string("/bin/echo"));
        settings::remove("music/command");
    }

    MusicPlayer player;
    int changes = 0;
    player.stateChanged.connect([&] { ++changes; });

    // No player at all.
    player.setBackend(std::nullopt);
    CHECK(!player.available());
    CHECK(!player.play(midi, 1));
    CHECK(!player.isPlaying());
    CHECK(player.statusText().contains("No MIDI player"));

    // A stand-in player that keeps running until it is stopped. It receives
    // a copy with a .mid name, never the game's own file.
    const auto log = dir.filePath("played.txt");
    player.setBackend(
        MusicPlayer::Backend{EGGBERT_STANDIN_PLAYER, {"--log", log, "%f"}, "Stand-in"});
    CHECK(player.available());
    CHECK(player.play(midi, 1));
    CHECK(player.isPlaying());
    CHECK_EQ(player.playingNumber(), 1);
    CHECK(player.statusText().contains("Playing music 1 with Stand-in"));
    CHECK(desk.waitFor([&] { return files::exists(log); }, 3000));
    const auto playedPath = text::trimmed(files::read(log).value_or(std::string()));
    CHECK(playedPath.ends_with(".mid"));
    CHECK(!files::same(playedPath, midi));
    CHECK(files::exists(playedPath));

    // Starting another one stops the first; stopping ends it.
    CHECK(player.play(midi, 3));
    CHECK_EQ(player.playingNumber(), 3);
    player.stop();
    CHECK(!player.isPlaying());
    CHECK_EQ(player.playingNumber(), 0);
    CHECK(!files::exists(playedPath)); // the temporary copy is gone
    CHECK(changes > 0);

    // Without a MIDI player the editor renders the music itself: the player
    // then receives a WAV file made by the editor's own synthesizer.
    {
        const std::string tune("MThd\0\0\0\x06\0\0\0\x01\x01\xE0MTrk\0\0\0\x0D"
                              "\0\x90\x3C\x50\x83\x60\x80\x3C\0\0\xFF\x2F\0",
                              35);
        const auto tunePath = dir.filePath("tune.blp");
        CHECK(files::write(tunePath, tune));
        CHECK(MusicPlayer::durationSeconds(tunePath) == 1); // half a second, rounded
        CHECK(!MusicPlayer::durationSeconds(notMidi).has_value());
        CHECK(!MusicPlayer::durationSeconds(dir.filePath("missing.blp")).has_value());

        const auto waveLog = dir.filePath("played-wave.txt");
        MusicPlayer::Backend own{EGGBERT_STANDIN_PLAYER, {"--log", waveLog, "%f"}, "Own"};
        own.rendersSound = true;
        player.setBackend(own);
        CHECK(player.play(tunePath, 2));
        CHECK(player.isPlaying());
        CHECK(desk.waitFor([&] { return files::exists(waveLog); }, 3000));
        const auto wavePath = text::trimmed(files::read(waveLog).value_or(std::string()));
        CHECK(wavePath.ends_with(".wav"));
        const auto sound = files::read(wavePath).value_or(std::string());
        CHECK(sound.starts_with("RIFF") && sound.substr(8, 4) == "WAVE");
        // Half a second of note and the tail, 22,050 samples a second.
        CHECK(sound.size() > 44 + 2 * 22'050 / 2);
        CHECK(std::ranges::any_of(sound.substr(44), [](char each) { return each != '\0'; }));
        player.stop();
        CHECK(!player.isPlaying());
        CHECK(!files::exists(wavePath));
        // A file that begins like MIDI but is damaged is refused with the reason.
        const auto brokenPath = dir.filePath("broken.blp");
        CHECK(files::write(brokenPath, tune.substr(0, 30)));
        CHECK(!player.play(brokenPath, 5));
        CHECK(player.lastError().contains("Music 5 cannot be played"));
        player.setBackend(
            MusicPlayer::Backend{EGGBERT_STANDIN_PLAYER, {"--log", log, "%f"}, "Stand-in"});
    }

    // Files that are missing or not MIDI are refused before anything runs.
    CHECK(!player.play(notMidi, 2));
    CHECK(player.lastError().contains("not a MIDI file"));
    CHECK(!player.play(game.root + "/SOUND/MUSIC009.BLP", 10));
    CHECK(player.lastError().contains("not found"));
    CHECK(!player.play(std::string(), 4));
    CHECK(!player.isPlaying());

    // A player that fails at once reports what it said.
    player.setBackend(MusicPlayer::Backend{EGGBERT_STANDIN_PLAYER, {"--fail", "%f"}, "Broken"});
    CHECK(player.play(midi, 1));
    CHECK(desk.waitFor([&] { return !player.isPlaying(); }, 3000));
    CHECK(player.statusText().contains("Broken stopped with an error"));
    CHECK(player.statusText().contains("no sound set"));

    // A program that does not exist.
    player.setBackend(MusicPlayer::Backend{dir.filePath("no-such-player"), {"%f"}, "Missing"});
    CHECK(!player.play(midi, 1));
    CHECK(player.lastError().contains("could not be started"));

    CHECK(directoryDigest(game.root) == digest);
    return test::finish("music_player");
}
