// SPDX-License-Identifier: GPL-3.0-only
//
// The small helpers under everything: texts, numbered places, files,
// settings in the form earlier versions wrote them, XML, hashes, time and
// programs started by the editor.

#include "base/files.hpp"
#include "base/hash.hpp"
#include "base/process.hpp"
#include "base/settings.hpp"
#include "base/text.hpp"
#include "base/time.hpp"
#include "base/xml.hpp"

#include <chrono>
#include <cstdlib>
#include <thread>

#include "check.hpp"
#include "hidden_file.hpp"

using namespace eggbert;

namespace {

void texts() {
    // Numbered places: the lowest ones first, in any order in the text.
    CHECK_EQ(Phrase("%2 of %1").arg("a").arg("b"), std::string("b of a"));
    CHECK_EQ(Phrase("%1 and %2").arg("%2", "x"), std::string("%2 and x"));
    CHECK_EQ(Phrase("%1%").arg(50), std::string("50%"));
    CHECK_EQ(Phrase("%1 %1 %3").arg(1).arg(2), std::string("1 1 2"));
    CHECK_EQ(text::filled("%1-%2-%3", {"a", "b"}), std::string("a-b-"));

    CHECK_EQ(text::trimmed(" \t a b \n"), std::string("a b"));
    CHECK_EQ(text::simplified("  a \n\t b "), std::string("a b"));
    CHECK(text::split("a,,b", ',') == (StringList{"a", "", "b"}));
    CHECK(text::split("a,,b,", ',', true) == (StringList{"a", "b"}));
    CHECK(text::split("", ',') == (StringList{""}));
    CHECK_EQ(text::replaced("aaa", "a", "aa"), std::string("aaaaaa"));
    CHECK_EQ(text::before("key=a=b", "="), std::string("key"));
    CHECK_EQ(text::before("key", "="), std::string("key"));
    CHECK_EQ((StringList{"a", "b"}).join(", "), std::string("a, b"));

    // Letters with diacritics count as one character and have a lower case.
    CHECK_EQ(text::length("Žluťoučký"), std::size_t{9});
    CHECK_EQ(text::left("Žluť", 2), std::string("Žl"));
    CHECK_EQ(text::right("Žluť", 1), std::string("ť"));
    CHECK_EQ(text::lower("ŽLUŤ Ďábel"), std::string("žluť ďábel"));
    CHECK(text::equalsIgnoringCase("Řeka", "řEKA"));
    CHECK(text::containsIgnoringCase("WORLD001.BLP", "world"));
    CHECK(text::endsWithIgnoringCase("WORLD001.BLP", ".blp"));
    CHECK(!text::endsWithIgnoringCase("p", ".blp"));
    CHECK_EQ(text::fromLatin1("Caf\xe9"), std::string("Café"));
    CHECK_EQ(text::toLatin1("Café Č"), std::string("Caf\xe9 ?"));
    // Damaged bytes become a mark; nothing is read behind the end.
    CHECK_EQ(text::length("a\xc5"), std::size_t{2});
    CHECK_EQ(text::encode(text::decode("a\xffz")), std::string("a\xef\xbf\xbdz"));

    CHECK(text::toInteger(" 42 ") == 42);
    CHECK(text::toInteger("-7") == -7);
    CHECK(text::toInteger("ff", 16) == 255);
    CHECK(!text::toInteger("4x") && !text::toInteger("") && !text::toInteger("1 2"));
    CHECK(!text::toInt("99999999999"));
    CHECK_EQ(text::padded(7, 3), std::string("007"));
    CHECK_EQ(text::padded(255, 4, '0', 16), std::string("00ff"));
    CHECK_EQ(text::grouped(1234567), std::string("1,234,567"));
    CHECK_EQ(text::grouped(999), std::string("999"));
    CHECK_EQ(text::fixed(2.5, 2), std::string("2.50"));
    CHECK_EQ(text::toHex(std::string_view("\x00\xff", 2)), std::string("00ff"));
    CHECK_EQ(text::fromHex("0a ff"), std::string("\x0a\xff"));
    CHECK_EQ(text::toBase64("a") + text::toBase64("ab") + text::toBase64("abc"),
             std::string("YQ==YWI=YWJj"));
    CHECK_EQ(text::toHex(sha1("abc")), std::string("a9993e364706816aba3e25717850c26c9cd0d89d"));
    CHECK_EQ(text::toHex(sha256("abc")),
             std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
}

void paths() {
    const TemporaryDirectory dir;
    CHECK(dir.isValid());
    CHECK_EQ(files::name("/a/b.c.blp"), std::string("b.c.blp"));
    CHECK_EQ(files::baseName("/a/b.c.blp"), std::string("b.c"));
    CHECK_EQ(files::extension("/a/b.c.blp"), std::string("blp"));
    CHECK_EQ(files::extension("/a.b/c"), std::string());
    CHECK_EQ(files::join("/a", "b"), std::string("/a/b"));
#ifdef _WIN32
    const std::string root = "C:/";
#else
    const std::string root = "/";
#endif
    CHECK_EQ(files::join(root + "a", root + "b"), root + "b");
    CHECK_EQ(files::absolute(root + "a/./b/../c"), root + "a/c");

    const auto path = dir.filePath("Žába 1.txt");
    CHECK(files::write(path, "one"));
    CHECK(files::isFile(path) && !files::isDirectory(path));
    CHECK_EQ(files::size(path), std::int64_t{3});
    CHECK(files::read(path) == "one");
    std::string error;
    CHECK(!files::read(path, 2, &error) && !error.empty());
    CHECK(!files::read(dir.filePath("none"), 10, &error));
    CHECK(!files::write(dir.filePath("none/file"), "x", &error) && !error.empty());

    // Replacing a file is all or nothing.
    {
        AtomicFile file(path);
        CHECK(file.open() && file.write("two"));
    }
    CHECK(files::read(path) == "one");
    {
        AtomicFile file(path);
        CHECK(file.open() && file.write("two") && file.commit());
    }
    CHECK(files::read(path) == "two");
    CHECK_EQ(files::list(dir.path(), files::Kind::files, true).size(), std::size_t{1});

    // A name in use is not taken over.
    CHECK(files::write(dir.filePath("b.BLP"), ""));
    CHECK(!files::rename(path, dir.filePath("b.BLP")));
    CHECK(files::rename(path, dir.filePath("a.txt")));
    CHECK(files::write(dir.filePath(".hidden"), "") && test::hide(dir.filePath(".hidden")));
    CHECK(files::createDirectories(dir.filePath("C/deep")));
    CHECK(files::list(dir.path(), files::Kind::files) == (StringList{"a.txt", "b.BLP"}));
    CHECK(files::list(dir.path(), files::Kind::files, false, {"blp"}) == (StringList{"b.BLP"}));
    CHECK(files::list(dir.path(), files::Kind::directories) == (StringList{"C"}));
    CHECK(files::same(dir.filePath("a.txt"), dir.filePath("C/../a.txt")));
    CHECK_EQ(files::canonical(dir.filePath("gone")), std::string());
    CHECK(files::removeTree(dir.filePath("C")) && !files::exists(dir.filePath("C")));
}

void preferences() {
    // Written by QSettings of Qt 6, which versions up to 0.2.0 used.
    const std::string_view earlier = "[General]\n"
                                     "top=5\n"
                                     "\n"
                                     "[%General]\n"
                                     "x=in general\n"
                                     "\n"
                                     "[key%20with%20space]\n"
                                     "%U017E\\%U0100%20b=v\n"
                                     "\n"
                                     "[text]\n"
                                     "at=@@home\n"
                                     "empty=\n"
                                     "equals=\"a=b\"\n"
                                     "hex=\\x1\\x66\n"
                                     "lines=a\\nb\\tc\\\\d\n"
                                     "plain=word\n"
                                     "spaces=\" x \"\n"
                                     "\n"
                                     "[view]\n"
                                     "grid=true\n"
                                     "\n"
                                     "[window]\n"
                                     "none=@Invalid()\n"
                                     "one=single\n"
                                     "recent=/a b/x.blp, \"/c,d/\\\"q\\\".blp\", \"/ž/ř;s.blp\"\n";
    const std::pair<const char *, StringList> values[] = {
        {"top", {"5"}},
        {"General/x", {"in general"}},
        {"key with space/ž/Ā b", {"v"}},
        {"text/at", {"@home"}},
        {"text/empty", {""}},
        {"text/equals", {"a=b"}},
        {"text/hex", {"\x01" "f"}},
        {"text/lines", {"a\nb\tc\\d"}},
        {"text/plain", {"word"}},
        {"text/spaces", {" x "}},
        {"view/grid", {"true"}},
        {"window/none", {}},
        {"window/one", {"single"}},
        {"window/recent", {"/a b/x.blp", "/c,d/\"q\".blp", "/ž/ř;s.blp"}},
    };
    const IniDocument read(earlier);
    IniDocument written;
    for (const auto &[key, value] : values) {
        const auto *raw = read.raw(key);
        CHECK(raw != nullptr);
        if (raw != nullptr && IniDocument::decode(*raw) != value) {
            std::cerr << key << " reads as " << IniDocument::decode(*raw).join("|") << '\n';
        }
        CHECK(raw != nullptr && IniDocument::decode(*raw) == value);
        written.setRaw(key, IniDocument::encode(value, value.size() != 1));
    }
    // The very same file, and reading it changes nothing.
    CHECK_EQ(read.contents(), std::string(earlier));
    CHECK_EQ(written.contents(), std::string(earlier));
    if (written.contents() != earlier) {
        std::cerr << written.contents();
    }
    IniDocument changed(earlier);
    changed.remove("text/lines");
    CHECK(changed.raw("text/lines") == nullptr && changed.raw("text/plain") != nullptr);
    // Damaged files give what can be read.
    CHECK(IniDocument("[a\nb\n=c\n[x]\ny=1").raw("x/y") != nullptr);

#if !defined(_WIN32) && !defined(__APPLE__)
    // The settings themselves, with what another program added. The other
    // systems keep them in a place of their own, not in a file.
    const TemporaryDirectory home;
    setenv("XDG_CONFIG_HOME", home.path().c_str(), 1);
    files::setProgramName("base-test", "Settings");
    const auto file = home.filePath("base-test/Settings.conf");
    CHECK(files::createDirectories(home.filePath("base-test")));
    CHECK(files::write(file, "[other]\nkeep=@ByteArray(x)\n"));
    CHECK(!settings::contains("view/grid") && settings::flag("view/grid", true));
    settings::setFlag("view/grid", false);
    settings::setNumber("view/size", -3);
    settings::setText("view/name", "a, b");
    settings::setList("view/list", {"x", "a, b"});
    CHECK(!settings::flag("view/grid", true));
    CHECK_EQ(settings::number("view/size", 0), -3);
    CHECK_EQ(settings::number("view/name", 9), 9);
    CHECK_EQ(settings::text("view/name"), std::string("a, b"));
    CHECK(settings::list("view/list") == (StringList{"x", "a, b"}));
    settings::setList("view/list", {});
    CHECK(settings::list("view/list").empty());
    settings::remove("view/size");
    CHECK(!settings::contains("view/size"));
    CHECK(files::read(file).value_or("").find("keep=@ByteArray(x)") != std::string::npos);
#endif
}

void documents() {
    XmlReader xml("<?xml version=\"1.0\"?><!DOCTYPE TS><!-- c --><a x='1 &amp; 2'>t&lt;<b/>&#381;</a>");
    CHECK(xml.next() == XmlReader::Token::start && xml.name() == "a");
    CHECK_EQ(xml.attribute("x"), std::string("1 & 2"));
    CHECK_EQ(xml.elementText(), std::string("t<Ž"));
    CHECK(!xml.failed() && xml.next() == XmlReader::Token::finished);
    for (const auto *broken : {"", "text", "<a>", "<a></b>", "<a", "<a x=1/>", "<a>&nope;</a>"}) {
        XmlReader reader(broken);
        auto token = reader.next();
        for (int step = 0; step < 10 && token != XmlReader::Token::error &&
                           token != XmlReader::Token::finished; ++step) {
            token = reader.next();
        }
        if (token != XmlReader::Token::error) {
            std::cerr << "accepted: " << broken << '\n';
        }
        CHECK(token == XmlReader::Token::error);
    }
    CHECK_EQ(xmlEscaped("<a & \"b\">"), std::string("&lt;a &amp; &quot;b&quot;&gt;"));

    const auto moment = fromIso("2026-11-22T10:15:30.123Z");
    CHECK(moment && toIso(*moment) == "2026-11-22T10:15:30.123Z");
    CHECK(!fromIso("yesterday") && !fromIso("2026-13-01T00:00:00Z"));
}

void programs() {
    CHECK(splitCommand("a  \"b c\" d") == (StringList{"a", "b c", "d"}));
    CHECK(splitCommand("\"\"\"q\"\"\"") == (StringList{"\"q\""}));
    CHECK(splitCommand("").empty());
#if !defined(_WIN32)
    const auto ended = [](ChildProcess &process) {
        for (int step = 0; step < 500 && process.poll(); ++step) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return !process.poll();
    };
    CHECK(files::findProgram("sh").ends_with("/sh"));
    CHECK(files::findProgram("no-such-program-here").empty());
    ChildProcess process;
    CHECK(process.start("sh", {"-c", "echo \"$1\" >&2; exit 3", "sh", "a b"}));
    CHECK(ended(process) && !process.succeeded());
    CHECK(process.output().find("a b") != std::string::npos);
    CHECK(process.start("sh", {"-c", "exit 0"}) && ended(process) && process.succeeded());
    CHECK(process.start("sleep", {"30"}) && process.poll());
    process.stop();
    CHECK(!process.poll());
    CHECK(!process.start("no-such-program-here", {}));
#endif
}

} // namespace

int main() {
    texts();
    paths();
    preferences();
    documents();
    programs();
    return test::finish("base");
}
