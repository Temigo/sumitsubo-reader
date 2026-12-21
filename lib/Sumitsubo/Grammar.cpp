#include "Grammar.h"

#include <cstdlib>

#include "Deck.h"

namespace sumitsubo {
std::string grammarPath(const int source) { return "/sumitsubo/deck/grammar/" + std::to_string(source) + ".tsv"; }

int grammarCount(Store& store, const int source) {
  const std::string path = grammarPath(source);
  if (!store.size(path)) return 0;
  int n = 0;
  store.lines(path, [&](uint32_t, const std::string& line) {
    n += !line.empty();
    return true;
  });
  return n;
}

std::vector<GrammarRow> grammarPage(Store& store, const int source, const int first, const int n) {
  std::vector<GrammarRow> out;
  const std::string path = grammarPath(source);
  if (n <= 0 || !store.size(path)) return out;
  int at = 0;
  store.lines(path, [&](uint32_t, const std::string& line) {
    if (line.empty()) return true;
    if (at++ < first) return true;
    const auto col = split(line, '\t');
    GrammarRow r;
    r.shown = col[0];
    if (col.size() > 1) r.count = std::atoi(col[1].c_str());
    if (col.size() > 2) r.reg = col[2];
    if (col.size() > 3) r.text = col[3];
    if (col.size() > 4 && !col[4].empty()) r.sentences = split(col[4], '\x1f');
    out.push_back(std::move(r));
    return static_cast<int>(out.size()) < n;
  });
  return out;
}
}  // namespace sumitsubo
