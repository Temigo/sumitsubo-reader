#include "Marks.h"

#include <cstdlib>

#include "Deck.h"

namespace sumitsubo {
void Marks::load(Store& store) {
  recent.clear();
  int answered = 0;  // deck.ini: marks_lines
  std::string ini;
  if (store.read("/sumitsubo/deck/deck.ini", ini)) {
    for (const auto& line : split(ini, '\n')) {
      if (line.compare(0, 12, "marks_lines=") == 0) answered = std::atoi(line.c_str() + 12);
    }
  }
  if (!store.size(MARKS_FILE)) return;
  int n = 0;
  store.lines(MARKS_FILE, [&](uint32_t, const std::string& line) {
    const auto c = split(line, ',');
    if (c.size() >= 4 && !c[1].empty() && !c[2].empty()) {
      if (n >= answered) recent.push_back({c[1][0], c[2], c[3] == "1"});
    }
    ++n;
    return true;
  });
  if (n < answered) {  // a shorter file than the deck has read: another card's deck, so every line counts
    recent.clear();
    store.lines(MARKS_FILE, [&](uint32_t, const std::string& line) {
      const auto c = split(line, ',');
      if (c.size() >= 4 && !c[1].empty() && !c[2].empty()) recent.push_back({c[1][0], c[2], c[3] == "1"});
      return true;
    });
  }
}

bool Marks::is(const char kind, const std::string& id, const bool deckSays) const {
  for (auto it = recent.rbegin(); it != recent.rend(); ++it)
    if (it->kind == kind && it->id == id) return it->on;
  return deckSays;
}

void Marks::set(Store& store, const int32_t day, const char kind, const std::string& id, const bool on) {
  if (id.empty() || id.find(',') != std::string::npos) return;
  store.append(MARKS_FILE, std::to_string(day) + "," + kind + "," + id + "," + (on ? "1" : "0") + "\n");
  recent.push_back({kind, id, on});
}
}  // namespace sumitsubo
