#pragma once

// "Search inside": looks for a text in the files of some folders while the user waits for it. Nothing is indexed or kept: a
// project is read in a blink, and what was saved a moment ago is found.

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "core/disk_search.h"
#include "core/ignore.h"

namespace kamil {

struct TextSearchRequest {
    std::wstring text;        // a line has all of its words; in quotation marks: exactly as it is written
    bool match_case = false;  // without it: as Kamil compares everywhere ("sicaklik" finds "Sıcaklık")
    bool whole_word = false;
    struct Root {
        std::wstring path;
        bool one_of_many = false;  // all projects are searched: this one's name is something that `ignore` may name
    };
    std::vector<Root> roots;         // in this order
    std::vector<std::wstring> skip;  // folders that are never entered, folded globs: build outputs, node_modules
    IgnoreRules ignore;              // the user's list: searched after everything else
    bool gitignore = true;           // neither what .gitignore files name is searched, nor build folders of CMake
    size_t limit = 2000;             // lines; as many again in what `ignore` names
    size_t per_file = 100;
    uint64_t max_bytes = 8u << 20;   // larger files are not read
    size_t threads = 4;
};

struct TextHit {
    int line = 0, column = 0;         // from 1
    std::wstring text;                // the line without its indentation; a long one is cut around the first match
    std::vector<uint16_t> positions;  // of what was found, in `text`
    bool phrase = true;               // the text as it was typed; false: its words, each somewhere in the line
};

struct TextFile {
    std::wstring path;
    size_t root = 0;
    bool ignored = false;       // by TextSearchRequest::ignore
    std::vector<TextHit> hits;  // the first ones
    size_t lines = 0;           // all
};

// A file that is called like the text.
struct TextName {
    std::wstring path;
    size_t root = 0;
    int score = 0;
};

struct TextBatch {
    std::vector<TextFile> files;  // new ones: code before documents and data, both in the order of the folders; ignored ones last
    std::vector<TextName> names;  // the best ones so far, all of them each time
    size_t read = 0;              // files looked into so far
    size_t large = 0;             // ... and left out because of their size
    bool main_done = false;       // what comes from now on is ignored (TextFile::ignored)
    bool done = false;            // nothing more comes
    bool full = false;            // because the limit was reached
};

// The disk, or what a test puts in its place.
struct TextSource {
    ListFolder list;
    enum class Read : uint8_t { Ok, Large, Failed };
    std::function<Read(const std::wstring& path, uint64_t max_bytes, std::string& bytes)> read;
};

// `report` is called by the calling thread, a few times a second with what is new and a last time when it is done. Returns
// early, without that, once `cancel` is true.
void search_text(const TextSearchRequest& request, const TextSource& source, const std::atomic<bool>& cancel, const std::function<void(TextBatch&& batch)>& report);

// Source code, as opposed to documents, data and lists. `name`: folded.
bool is_code_file(std::wstring_view name);

// Parts of it, for the tests and for the preview of a hit.
// The file as UTF-8, whatever it was (UTF-8, UTF-16 with a mark, else Windows-1254); false: it is no text.
bool text_as_utf8(std::string& bytes);
// Folded as fold() does it, byte for byte; false: no UTF-8.
bool fold_utf8(std::string_view text, std::string& folded);
// The lines around `line` of a text (UTF-8), for the preview: `first` receives the number of the first one.
std::vector<std::wstring> lines_around(std::string_view utf8, int line, int before, int after, int* first);

}  // namespace kamil
