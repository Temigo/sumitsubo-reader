#pragma once
// The reader's Dictionary: finding a word by the kana typed so far.
//
// The desktop program writes /sumitsubo/lookup/readings.tsv: every reading in its dictionary with
// the written forms it can have, a line each ("reading<TAB>form"), sorted by the bytes of the
// reading, common words first within a reading. The file is some 13 MB, so it is searched where it
// lies: by halving for where a prefix begins, then reading on from there.
#include <cstdint>
#include <string>
#include <vector>

#include "Store.h"

namespace sumitsubo::lookup {

constexpr const char* READINGS_FILE = "/sumitsubo/lookup/readings.tsv";
constexpr const char* KANJI_FILE = "/sumitsubo/lookup/kanji.tsv";  // "kanji<TAB>form<TAB>reading", sorted by kanji
constexpr const char* PARTS_FILE = "/sumitsubo/lookup/parts.bin";  // the parts kanji are made of: see Parts below
constexpr const char* LISTS_FILE = "/sumitsubo/deck/lists.tsv";
constexpr const char* RECENT_FILE = "/sumitsubo/lookup/recent.tsv";
constexpr const char* DEFAULT_LIST = "Looked up";
constexpr size_t RECENT_KEPT = 12;

struct Match {
  std::string reading, form;
};

// Up to `max` entries whose reading starts with `prefix`, after the first `skip` of them. `more`:
// there are further ones. False when there is no index on the card.
bool search(Store& store, const std::string& prefix, size_t skip, size_t max, std::vector<Match>& out, bool& more);
// The commonest words written with a kanji, from kanji.tsv, in the same way.
bool wordsWith(Store& store, const std::string& kanji, size_t skip, size_t max, std::vector<Match>& out, bool& more);

// What the dictionary says of a kanji itself (KANJIDIC2). level: JLPT, 5 = N5 .. 1 = N1, 0 = none;
// grade: the school year it is taught in, 8 = secondary school, 9 and 10 = for names, 0 = none.
struct KanjiInfo {
  std::string ons, kuns, meaning;
  int level = 0, grade = 0, strokes = 0;
};
constexpr const char* KANJI_INFO_FILE = "/sumitsubo/lookup/kanjiinfo.tsv";  // "kanji<TAB>on<TAB>kun<TAB>meanings<TAB>level<TAB>grade<TAB>strokes"
bool kanjiInfo(Store& store, const std::string& kanji, KanjiInfo& out);

std::string utf8(uint32_t codepoint);

// Finding a kanji by the parts one recognises in it. parts.bin is the desktop's (device.py,
// _write_parts): the kanji in order of how common they are, the parts in order of strokes with a
// small picture each, and for each part the kanji that have it. Nothing of it is kept in memory
// but the answer to the question in hand.
// The data is KRADFILE and RADKFILE, (c) the Electronic Dictionary Research and Development Group,
// used under CC BY-SA 4.0: https://www.edrdg.org/edrdg/licence.html
class Parts {
 public:
  struct Part {
    uint32_t shape = 0;  // the character that shows it
    uint8_t strokes = 0;
    bool pictured = false;
    uint16_t kanji = 0;  // how many kanji have it
  };
  bool open(Store& store);  // false when the file is not on the card
  bool ready() const { return count_ > 0; }
  int count() const { return count_; }
  int pictureSize() const { return px_; }  // square, one bit a pixel, set = ink, rows from the top
  bool part(int index, Part& p) const;
  bool pictures(int first, int n, std::vector<uint8_t>& out) const;  // n pictures, one after another
  // The kanji that have every one of the chosen parts, the commonest first: up to `max` of them
  // after the first `skip`, and how many there are in all.
  bool kanjiWith(const std::vector<int>& chosen, size_t skip, size_t max, std::vector<uint32_t>& out, size_t& total) const;

 private:
  Store* store_ = nullptr;
  int count_ = 0, kanji_ = 0, px_ = 0;
  uint32_t partsAt() const { return 12 + 4u * static_cast<uint32_t>(kanji_); }
  uint32_t picturesAt() const { return partsAt() + 12u * static_cast<uint32_t>(count_); }
  uint32_t listsAt() const { return picturesAt() + static_cast<uint32_t>(count_) * static_cast<uint32_t>(px_ * px_ / 8); }
  bool list(int file, int index, std::vector<uint16_t>& out) const;
};

// Typing: the two keys that change the last kana. か -> が, は -> ば -> ぱ -> は; つ -> っ, や -> ゃ.
// The text comes back unchanged when its last character has no such form.
std::string voiced(const std::string& kana);
std::string small(const std::string& kana);
std::string withoutLast(const std::string& text);  // one character shorter

// The word lists a looked-up word can be saved to: the desktop's, or the one default list.
std::vector<std::string> lists(Store& store);

// The words last opened, newest first, as "reading<TAB>form" lines.
std::vector<Match> recent(Store& store);
void remember(Store& store, const Match& m);

}  // namespace sumitsubo::lookup
