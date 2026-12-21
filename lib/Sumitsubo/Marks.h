#pragma once
// What you asked for on the reader that the desktop has to act on: a grammar pattern to be made a
// card (or no longer), a set phrase you need to say (or no longer). Each is a line of
// /sumitsubo/log/marks.csv: day,kind,id,1 or 0 (kind g: a pattern, p: a phrase). The desktop reads
// the file at a sync, makes or removes the cards, and writes into deck.ini how many lines it has
// read (marks_lines); the deck's own lists then say what is so. Until then the lines it has not
// read are laid over what the deck says, so that a mark shows as soon as it is made.
#include <string>
#include <vector>

#include "Store.h"

namespace sumitsubo {
constexpr const char* MARKS_FILE = "/sumitsubo/log/marks.csv";

class Marks {
 public:
  void load(Store& store);  // the lines the deck does not yet answer for
  // Is it marked? `deckSays` is what the deck's list has; a later mark made here outranks it.
  bool is(char kind, const std::string& id, bool deckSays) const;
  void set(Store& store, int32_t day, char kind, const std::string& id, bool on);
  size_t pending() const { return recent.size(); }

 private:
  struct Mark {
    char kind;
    std::string id;
    bool on;
  };
  std::vector<Mark> recent;
};
}  // namespace sumitsubo
