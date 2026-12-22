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
    if (col.size() > 5) r.id = col[5];
    if (col.size() > 6) r.pinned = col[6] == "1";
    out.push_back(std::move(r));
    return static_cast<int>(out.size()) < n;
  });
  return out;
}
std::string grammarEntryPath(const std::string& id) { return "/sumitsubo/deck/grammar/e/" + id + ".entry"; }

namespace {
constexpr const char* PHRASES_FILE = "/sumitsubo/deck/phrases.tsv";
}

int phraseCount(Store& store) {
  if (!store.size(PHRASES_FILE)) return 0;
  int n = 0;
  store.lines(PHRASES_FILE, [&](uint32_t, const std::string& line) {
    n += !line.empty() && line[0] != '@';
    return true;
  });
  return n;
}

std::vector<PhraseRow> phrasePage(Store& store, const int first, const int n) {
  std::vector<PhraseRow> out;
  if (n <= 0 || !store.size(PHRASES_FILE)) return out;
  std::string job, prompt;
  int at = 0;
  store.lines(PHRASES_FILE, [&](uint32_t, const std::string& line) {
    if (line.empty()) return true;
    const auto col = split(line, '\t');
    if (col[0] == "@") {
      job = col.size() > 1 ? col[1] : "";
      prompt = col.size() > 2 ? col[2] : "";
      return true;
    }
    if (at++ < first) return true;
    PhraseRow r;
    r.id = col[0];
    r.job = job;
    r.prompt = prompt;
    if (col.size() > 1) r.shown = col[1];
    if (col.size() > 2) r.count = std::atoi(col[2].c_str());
    if (col.size() > 3) r.said = col[3] == "1";
    if (col.size() > 4) r.sentence = col[4];
    out.push_back(std::move(r));
    return static_cast<int>(out.size()) < n;
  });
  return out;
}
}  // namespace sumitsubo
