#include "Lookup.h"

#include <cstdlib>
#include <algorithm>
#include <cstring>
#include <iterator>

#include "Deck.h"

namespace sumitsubo::lookup {
namespace {
constexpr size_t LINE_MAX = 512;  // longer than any line the desktop writes
constexpr uint32_t CLOSE_ENOUGH = 4096;

// The line that starts at `at`: its reading and form, and where the next line starts. False at the end.
bool lineAt(Store& store, const int file, const uint32_t at, Match& m, uint32_t& next) {
  char buf[LINE_MAX];
  const size_t got = store.readFile(file, at, buf, sizeof buf);
  if (!got) return false;
  const char* end = static_cast<const char*>(std::memchr(buf, '\n', got));
  const size_t len = end ? static_cast<size_t>(end - buf) : got;
  next = at + static_cast<uint32_t>(len) + 1;
  const char* tab = static_cast<const char*>(std::memchr(buf, '\t', len));
  if (!tab) {
    m.reading.assign(buf, len);
    m.form.clear();
    return true;
  }
  m.reading.assign(buf, static_cast<size_t>(tab - buf));
  m.form.assign(tab + 1, len - static_cast<size_t>(tab - buf) - 1);
  return true;
}

// The start of the first line that begins at or after `at`.
uint32_t lineStartFrom(Store& store, const int file, const uint32_t at, const uint32_t size) {
  if (at == 0) return 0;
  char buf[LINE_MAX];
  uint32_t pos = at - 1;
  while (pos < size) {
    const size_t got = store.readFile(file, pos, buf, sizeof buf);
    if (!got) break;
    if (const char* nl = static_cast<const char*>(std::memchr(buf, '\n', got))) return pos + static_cast<uint32_t>(nl - buf) + 1;
    pos += static_cast<uint32_t>(got);
  }
  return size;
}

bool startsWith(const std::string& s, const std::string& prefix) { return s.compare(0, prefix.size(), prefix) == 0; }

// Pairs and triples of kana that the voicing key steps through, and pairs for the small key.
const char* const VOICED[] = {"かが", "きぎ", "くぐ", "けげ", "こご", "さざ", "しじ", "すず", "せぜ", "そぞ", "ただ", "ちぢ", "つづ",
                              "てで", "とど", "はばぱ", "ひびぴ", "ふぶぷ", "へべぺ", "ほぼぽ", "うゔ"};
const char* const SMALL[] = {"あぁ", "いぃ", "うぅ", "えぇ", "おぉ", "つっ", "やゃ", "ゆゅ", "よょ", "わゎ"};

size_t lastCharStart(const std::string& s) {
  size_t i = s.size();
  while (i > 0 && (static_cast<unsigned char>(s[i - 1]) & 0xC0) == 0x80) --i;
  return i > 0 ? i - 1 : 0;
}

template <size_t N>
std::string stepped(const std::string& text, const char* const (&cycles)[N]) {
  if (text.empty()) return text;
  const size_t at = lastCharStart(text);
  const std::string last = text.substr(at);
  for (const char* cycle : cycles) {
    const std::string all = cycle;
    for (size_t i = 0; i + last.size() <= all.size(); i += last.size()) {  // every kana here is three bytes
      if (all.compare(i, last.size(), last) != 0) continue;
      const size_t nextAt = i + last.size() < all.size() ? i + last.size() : 0;
      return text.substr(0, at) + all.substr(nextAt, last.size());
    }
  }
  return text;
}
}  // namespace

namespace {
// Lines of a file sorted by its first column whose first column starts with `prefix`.
bool searchIn(Store& store, const char* path, const std::string& prefix, const size_t skip, const size_t max, std::vector<Match>& out, bool& more) {
  out.clear();
  more = false;
  const uint32_t size = store.size(path);
  const int file = store.openFile(path, false);
  if (file < 0 || size == 0) {
    if (file >= 0) store.closeFile(file);
    return false;
  }
  // `lo` is the start of a line whose reading comes before the prefix (or the file's start); the
  // first match is at or before `hi`.
  uint32_t lo = 0, hi = size;
  Match m;
  uint32_t next = 0;
  while (hi - lo > CLOSE_ENOUGH) {
    const uint32_t at = lineStartFrom(store, file, lo + (hi - lo) / 2, size);
    if (at <= lo || at >= hi || !lineAt(store, file, at, m, next)) break;
    if (m.reading < prefix) lo = at;
    else hi = at;
  }
  uint32_t at = lo;
  size_t seen = 0;
  while (at < size && lineAt(store, file, at, m, next)) {
    at = next;
    if (m.reading < prefix && !startsWith(m.reading, prefix)) continue;
    if (!startsWith(m.reading, prefix)) break;  // past the last one
    if (m.form.empty()) continue;
    if (seen++ < skip) continue;
    if (out.size() >= max) {
      more = true;
      break;
    }
    out.push_back(m);
  }
  store.closeFile(file);
  return true;
}
uint32_t u32at(const uint8_t* p) { return p[0] | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24; }
}  // namespace

bool search(Store& store, const std::string& prefix, const size_t skip, const size_t max, std::vector<Match>& out, bool& more) {
  return searchIn(store, READINGS_FILE, prefix, skip, max, out, more);
}

bool wordsWith(Store& store, const std::string& kanji, const size_t skip, const size_t max, std::vector<Match>& out, bool& more) {
  if (!searchIn(store, KANJI_FILE, kanji, skip, max, out, more)) return false;
  for (auto& m : out) {  // the rest of the line is "form<TAB>reading"
    const size_t tab = m.form.find('\t');
    m.reading = tab == std::string::npos ? std::string() : m.form.substr(tab + 1);
    if (tab != std::string::npos) m.form.resize(tab);
  }
  return true;
}

bool kanjiInfo(Store& store, const std::string& kanji, KanjiInfo& out) {
  out = KanjiInfo();
  std::vector<Match> found;
  bool more = false;
  if (!searchIn(store, KANJI_INFO_FILE, kanji, 0, 1, found, more) || found.empty() || found[0].reading != kanji) return false;
  std::string field[6];
  size_t at = 0;
  const std::string& rest = found[0].form;
  for (auto& f : field) {
    const size_t tab = rest.find('\t', at);
    f = rest.substr(at, tab == std::string::npos ? std::string::npos : tab - at);
    if (tab == std::string::npos) break;
    at = tab + 1;
  }
  out.ons = field[0];
  out.kuns = field[1];
  out.meaning = field[2];
  out.level = std::atoi(field[3].c_str());
  out.grade = std::atoi(field[4].c_str());
  out.strokes = std::atoi(field[5].c_str());
  return true;
}

std::string utf8(const uint32_t cp) {
  std::string s;
  if (cp < 0x80) {
    s += static_cast<char>(cp);
  } else if (cp < 0x800) {
    s += static_cast<char>(0xC0 | (cp >> 6));
    s += static_cast<char>(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    s += static_cast<char>(0xE0 | (cp >> 12));
    s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    s += static_cast<char>(0x80 | (cp & 0x3F));
  } else {
    s += static_cast<char>(0xF0 | (cp >> 18));
    s += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
    s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    s += static_cast<char>(0x80 | (cp & 0x3F));
  }
  return s;
}

// ---- kanji by their parts ------------------------------------------------------------------------------
bool Parts::open(Store& store) {
  store_ = &store;
  count_ = kanji_ = px_ = 0;
  std::string head;
  if (!store.readAt(PARTS_FILE, 0, 12, head) || head.compare(0, 4, "SPT1") != 0) return false;
  const auto* p = reinterpret_cast<const uint8_t*>(head.data());
  const int parts = p[4] | p[5] << 8, kanji = p[6] | p[7] << 8, px = p[8] | p[9] << 8;
  if (parts <= 0 || kanji <= 0 || px <= 0 || px > 64 || px % 8) return false;
  count_ = parts;
  kanji_ = kanji;
  px_ = px;
  if (store.size(PARTS_FILE) < listsAt()) count_ = 0;
  return count_ > 0;
}

bool Parts::part(const int index, Part& p) const {
  std::string rec;
  if (!ready() || index < 0 || index >= count_ || !store_->readAt(PARTS_FILE, partsAt() + 12u * static_cast<uint32_t>(index), 12, rec)) return false;
  const auto* b = reinterpret_cast<const uint8_t*>(rec.data());
  p.shape = u32at(b);
  p.strokes = b[4];
  p.pictured = b[5] & 1;
  p.kanji = static_cast<uint16_t>(b[6] | b[7] << 8);
  return true;
}

bool Parts::pictures(const int first, const int n, std::vector<uint8_t>& out) const {
  out.clear();
  if (!ready() || first < 0 || n <= 0 || first + n > count_) return false;
  const size_t each = static_cast<size_t>(px_ * px_ / 8);
  out.resize(each * static_cast<size_t>(n));
  const int file = store_->openFile(PARTS_FILE, false);
  if (file < 0) return false;
  const bool ok = store_->readFile(file, picturesAt() + static_cast<uint32_t>(first) * static_cast<uint32_t>(each), out.data(), out.size()) == out.size();
  store_->closeFile(file);
  return ok;
}

bool Parts::list(const int file, const int index, std::vector<uint16_t>& out) const {
  uint8_t rec[12];
  out.clear();
  if (index < 0 || index >= count_ || store_->readFile(file, partsAt() + 12u * static_cast<uint32_t>(index), rec, 12) != 12) return false;
  const size_t n = static_cast<size_t>(rec[6] | rec[7] << 8);
  out.resize(n);  // at most a few thousand
  return n == 0 || store_->readFile(file, listsAt() + u32at(rec + 8), out.data(), n * 2) == n * 2;
}

bool Parts::kanjiWith(const std::vector<int>& chosen, const size_t skip, const size_t max, std::vector<uint32_t>& out, size_t& total) const {
  out.clear();
  total = 0;
  if (!ready() || chosen.empty()) return false;
  const int file = store_->openFile(PARTS_FILE, false);
  if (file < 0) return false;
  std::vector<uint16_t> have, next;
  bool ok = list(file, chosen[0], have);
  for (size_t i = 1; ok && i < chosen.size() && !have.empty(); ++i) {
    ok = list(file, chosen[i], next);
    std::vector<uint16_t> both;
    std::set_intersection(have.begin(), have.end(), next.begin(), next.end(), std::back_inserter(both));
    have.swap(both);
  }
  if (ok) {
    total = have.size();
    for (size_t i = skip; i < have.size() && out.size() < max; ++i) {
      uint8_t cp[4];
      if (store_->readFile(file, 12 + 4u * have[i], cp, 4) != 4) break;
      out.push_back(u32at(cp));
    }
  }
  store_->closeFile(file);
  return ok;
}

std::string voiced(const std::string& kana) { return stepped(kana, VOICED); }
std::string small(const std::string& kana) { return stepped(kana, SMALL); }
std::string withoutLast(const std::string& text) { return text.empty() ? text : text.substr(0, lastCharStart(text)); }

std::vector<std::string> lists(Store& store) {
  std::vector<std::string> out;
  store.lines(LISTS_FILE, [&](uint32_t, const std::string& line) {
    if (!line.empty() && out.size() < 24) out.push_back(line);
    return true;
  });
  if (out.empty()) out.push_back(DEFAULT_LIST);
  return out;
}

std::vector<Match> recent(Store& store) {
  std::vector<Match> out;
  store.lines(RECENT_FILE, [&](uint32_t, const std::string& line) {
    const size_t tab = line.find('\t');
    if (tab != std::string::npos && out.size() < RECENT_KEPT) out.push_back(Match{line.substr(0, tab), line.substr(tab + 1)});
    return true;
  });
  return out;
}

void remember(Store& store, const Match& m) {
  std::string text = m.reading + "\t" + m.form + "\n";
  size_t kept = 1;
  for (const auto& old : recent(store)) {
    if (old.form == m.form && old.reading == m.reading) continue;
    if (kept++ >= RECENT_KEPT) break;
    text += old.reading + "\t" + old.form + "\n";
  }
  store.write(RECENT_FILE, text);
}

}  // namespace sumitsubo::lookup
