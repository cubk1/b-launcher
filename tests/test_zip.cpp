#include <core/base/strings.hpp>
#include <core/base/zip.hpp>

#include <nlohmann/json.hpp>
#include <zlib.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace blb = b_launcher_base;

namespace {

    int failures = 0;

    void check(bool condition, const char* label) {
        if (!condition) {
            std::fprintf(stderr, "FAIL [%s]\n", label);
            ++failures;
        }
    }

    void checkEq(const std::string& got, const std::string& want, const char* label) {
        if (got != want) {
            std::fprintf(stderr, "FAIL [%s]: got='%s', want='%s'\n", label, got.c_str(), want.c_str());
            ++failures;
        }
    }

    void appendU16(std::string& out, std::uint16_t v) {
        out.push_back(static_cast<char>(v & 0xFF));
        out.push_back(static_cast<char>((v >> 8) & 0xFF));
    }

    void appendU32(std::string& out, std::uint32_t v) {
        out.push_back(static_cast<char>(v & 0xFF));
        out.push_back(static_cast<char>((v >> 8) & 0xFF));
        out.push_back(static_cast<char>((v >> 16) & 0xFF));
        out.push_back(static_cast<char>((v >> 24) & 0xFF));
    }

    // Build a minimal valid STORED ZIP archive in memory with arbitrary raw filename bytes and flag bits.
    std::string buildRawZip(std::string_view rawName, std::string_view body, std::uint16_t flags,
                            std::string_view extra = {}) {
        const auto bodyCrc = static_cast<std::uint32_t>(
                crc32(0, reinterpret_cast<const Bytef*>(body.data()), static_cast<uInt>(body.size())));
        const auto nameLen = static_cast<std::uint16_t>(rawName.size());
        const auto extraLen = static_cast<std::uint16_t>(extra.size());
        const auto bodyLen = static_cast<std::uint32_t>(body.size());

        std::string zip;
        // Local file header
        zip.append("PK\x03\x04", 4);
        appendU16(zip, 20);
        appendU16(zip, flags);
        appendU16(zip, 0); // STORE
        appendU16(zip, 0);
        appendU16(zip, 0);
        appendU32(zip, bodyCrc);
        appendU32(zip, bodyLen);
        appendU32(zip, bodyLen);
        appendU16(zip, nameLen);
        appendU16(zip, extraLen);
        zip.append(rawName);
        zip.append(extra);
        zip.append(body);

        const auto cdOffset = static_cast<std::uint32_t>(zip.size());
        // Central directory header
        zip.append("PK\x01\x02", 4);
        appendU16(zip, 20);
        appendU16(zip, 20);
        appendU16(zip, flags);
        appendU16(zip, 0); // STORE
        appendU16(zip, 0);
        appendU16(zip, 0);
        appendU32(zip, bodyCrc);
        appendU32(zip, bodyLen);
        appendU32(zip, bodyLen);
        appendU16(zip, nameLen);
        appendU16(zip, extraLen);
        appendU16(zip, 0);
        appendU16(zip, 0);
        appendU16(zip, 0);
        appendU32(zip, 0);
        appendU32(zip, 0);
        zip.append(rawName);
        zip.append(extra);

        const auto cdSize = static_cast<std::uint32_t>(zip.size() - cdOffset);
        // End of central directory
        zip.append("PK\x05\x06", 4);
        appendU16(zip, 0);
        appendU16(zip, 0);
        appendU16(zip, 1);
        appendU16(zip, 1);
        appendU32(zip, cdSize);
        appendU32(zip, cdOffset);
        appendU16(zip, 0);
        return zip;
    }

    std::string buildUnicodePathExtra(std::string_view rawName, std::string_view utf8Name, std::uint32_t crcOverride) {
        std::string extra;
        appendU16(extra, 0x7075);
        appendU16(extra, static_cast<std::uint16_t>(5 + utf8Name.size()));
        extra.push_back(1);
        const std::uint32_t nameCrc = crcOverride != 0
                ? crcOverride
                : static_cast<std::uint32_t>(
                          crc32(0, reinterpret_cast<const Bytef*>(rawName.data()), static_cast<uInt>(rawName.size())));
        appendU32(extra, nameCrc);
        extra.append(utf8Name);
        return extra;
    }

    bool jsonStrictOk(const std::string& text) {
        try {
            nlohmann::json obj = {{"path", text}};
            (void) obj.dump();
            return true;
        } catch (const nlohmann::json::exception&) {
            return false;
        }
    }

    void testDecodeZipName() {
        checkEq(blb::decode_zip_name("overrides/config/test.json", 0), "overrides/config/test.json", "ascii");

        const std::string utf8 = "overrides/\xE6\x96\xB0\xE7\x9A\x84\xE4\xB8\x96\xE7\x95\x8C/a.json";
        checkEq(blb::decode_zip_name(utf8, 0x0800), utf8, "utf8_flagged");
        checkEq(blb::decode_zip_name(utf8, 0), utf8, "utf8_unflagged");

        // Info-ZIP Unicode Path extra field (0x7075) overrides legacy raw bytes when CRC matches.
        const std::string rawLegacy = "overrides/\xB5\xA5\xBA\xCB/a.json";
        const std::string upath = buildUnicodePathExtra(rawLegacy, utf8, 0);
        checkEq(blb::decode_zip_name(rawLegacy, 0, upath), utf8, "unicode_path_extra");

        // Mismatched CRC in 0x7075 must be ignored.
        const std::string badUpath = buildUnicodePathExtra(rawLegacy, utf8, 0x12345678u);
        const std::string decodedMismatch = blb::decode_zip_name(rawLegacy, 0, badUpath);
        check(decodedMismatch != utf8, "unicode_path_bad_crc_ignored");
        check(jsonStrictOk(decodedMismatch), "unicode_path_bad_crc_valid_utf8");

        // GBK bytes matching the TrialEssential reproducer:
        // "overrides/config/inventoryprofilesnext/单核20k贝场/villager.json"
        const std::string gbk = "overrides/config/inventoryprofilesnext/\xB5\xA5\xBA\xCB"
                                "20k\xB1\xB4\xB3\xA1/villager.json";
        const std::string wantUtf8 = "overrides/config/inventoryprofilesnext/"
                                     "\xE5\x8D\x95\xE6\xA0\xB8"
                                     "20k\xE8\xB4\x9D\xE5\x9C\xBA/villager.json";
        const std::string decoded = blb::decode_zip_name(gbk, 0x0008);
        check(jsonStrictOk(decoded), "gbk_valid_utf8");
        checkEq(decoded, wantUtf8, "gbk_to_utf8");

        // Western European CP1252 filenames with isolated accented characters should not be garbled as GBK.
        checkEq(blb::decode_zip_name("overrides/Pok\xE9mon.json", 0), "overrides/Pok\xC3\xA9mon.json", "cp1252_pokemon");
        checkEq(blb::decode_zip_name("overrides/\xDC" "ber.txt", 0), "overrides/\xC3\x9C" "ber.txt", "cp1252_uber");
        checkEq(blb::decode_zip_name("overrides/Caf\xE9.txt", 0), "overrides/Caf\xC3\xA9.txt", "cp1252_cafe");

        // Arbitrary broken UTF-8 must still produce valid UTF-8 even if UTF-8 flag is falsely set.
        const std::string broken = "bad/\xFF\xFE\x80/file.txt";
        check(jsonStrictOk(blb::decode_zip_name(broken, 0x0800)), "broken_utf8_sanitized");
    }

    void testGbkZipReader() {
        // GBK: "overrides/新的世界/villager.json"
        const std::string gbkName = "overrides/\xD0\xC2\xB5\xC4\xCA\xC0\xBD\xE7/villager.json";
        const std::string utf8Name = "overrides/\xE6\x96\xB0\xE7\x9A\x84\xE4\xB8\x96\xE7\x95\x8C/villager.json";
        const std::string payload = R"({"ok":true})";
        const std::string bytes = buildRawZip(gbkName, payload, 0x0008);

        auto opened = blb::zip_reader::open_memory(bytes);
        check(opened.has_value(), "open_memory_gbk");
        if (!opened) {
            return;
        }
        auto entries = opened->entries();
        check(entries.has_value() && entries->size() == 1, "entries_count");
        if (entries && entries->size() == 1) {
            checkEq((*entries)[0].name, utf8Name, "entry_name_utf8");
            check(jsonStrictOk((*entries)[0].name), "entry_name_json_ok");
        }
        check(opened->contains(utf8Name), "contains_decoded_utf8_name");
        auto content = opened->read(utf8Name);
        check(content.has_value(), "read_decoded_utf8_name");
        if (content) {
            checkEq(*content, payload, "read_payload_matches");
        }
    }

    void testArchiveArg(const char* path) {
        auto opened = blb::zip_reader::open(blb::path_from_utf8(path));
        check(opened.has_value(), "open_archive_arg");
        if (!opened) {
            std::fprintf(stderr, "open error: %s\n", opened.err().message.c_str());
            return;
        }
        auto entries = opened->entries();
        check(entries.has_value(), "entries_archive_arg");
        if (!entries) {
            return;
        }
        nlohmann::json files = nlohmann::json::object();
        int nonAscii = 0;
        for (const blb::zip_entry& e : *entries) {
            check(jsonStrictOk(e.name), "archive_entry_valid_utf8");
            bool hasNonAscii = false;
            for (unsigned char c : e.name) {
                if (c >= 0x80) {
                    hasNonAscii = true;
                    break;
                }
            }
            if (hasNonAscii) {
                ++nonAscii;
                check(opened->contains(e.name), "archive_contains_non_ascii");
                auto data = opened->read(e.name);
                check(data.has_value() && data->size() == e.size, "archive_read_non_ascii");
                std::printf("  decoded: %s (%llu bytes)\n", e.name.c_str(),
                            static_cast<unsigned long long>(e.size));
            }
            files[e.name] = {{"size", e.size}, {"crc", e.crc}};
        }
        try {
            std::string dumped = nlohmann::json({{"files", std::move(files)}}).dump(2);
            check(!dumped.empty(), "archive_dump_non_empty");
        } catch (const nlohmann::json::exception& e) {
            std::fprintf(stderr, "FAIL [archive_json_dump]: %s\n", e.what());
            ++failures;
        }
        std::printf("Verified %zu entries (%d non-ASCII)\n", entries->size(), nonAscii);
    }
}

int main(int argc, char** argv) {
    testDecodeZipName();
    testGbkZipReader();
    if (argc > 1) {
        testArchiveArg(argv[1]);
    }
    if (failures != 0) {
        std::fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    std::printf("All zip tests passed.\n");
    return 0;
}
