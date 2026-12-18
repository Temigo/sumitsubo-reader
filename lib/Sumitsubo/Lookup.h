#pragma once
// The reader's Dictionary: finding a word by the kana typed so far.
//
// The desktop program writes /sumitsubo/lookup/readings.tsv: every reading in its dictionary with
// the written forms it can have, a line each ("reading<TAB>form"), sorted by the bytes of the
// reading, common words first within a reading. The file is some 13 MB, so it is searched where it
// lies: by halving for where a prefix begins, then reading on from there.
#include <string>
#include <vector>

#include "Store.h"

namespace sumitsubo::lookup {

constexpr const char* READINGS_FILE = "/sumitsubo/lookup/readings.tsv";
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
