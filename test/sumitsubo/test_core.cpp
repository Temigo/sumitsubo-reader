// Host tests for lib/Sumitsubo. Build and run:  test/sumitsubo/run.sh
// Arguments: the FSRS vectors file, and a folder holding a card's contents (with sumitsubo/deck).
#include <cassert>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <cstdlib>
#include <new>
#include <unordered_map>

#include "Grammar.h"
#include "Home.h"
#include "Marks.h"
#include "Study.h"
#include "Lookup.h"
#include "ReaderLink.h"
using namespace sumitsubo;
namespace fs = std::filesystem;

// Every allocation is counted, so a test can say how much memory the core held at its worst.
// The device has about 100 KB free in all: see the note at the top of Study.h.
static size_t heapNow = 0, heapPeak = 0;
void* operator new(const size_t n) {
  auto* p = static_cast<size_t*>(std::malloc(n + 16));
  if (!p) throw std::bad_alloc();
  *p = n;
  heapNow += n;
  if (heapNow > heapPeak) heapPeak = heapNow;
  return reinterpret_cast<char*>(p) + 16;
}
void operator delete(void* v) noexcept {
  if (!v) return;
  auto* p = reinterpret_cast<size_t*>(static_cast<char*>(v) - 16);
  heapNow -= *p;
  std::free(p);
}
void operator delete(void* v, size_t) noexcept { operator delete(v); }

struct DirStore : Store {
  std::string root;
  explicit DirStore(std::string r) : root(std::move(r)) {}
  bool read(const std::string& path, std::string& out) override {
    std::ifstream f(root + path, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
  }
  bool append(const std::string& path, const std::string& text) override {
    fs::create_directories(fs::path(root + path).parent_path());
    std::ofstream f(root + path, std::ios::binary | std::ios::app);
    f << text;
    return static_cast<bool>(f);
  }
  bool write(const std::string& path, const std::string& text) override {
    fs::create_directories(fs::path(root + path).parent_path());
    std::ofstream f(root + path, std::ios::binary | std::ios::trunc);
    f << text;
    return static_cast<bool>(f);
  }
  uint32_t size(const std::string& path) override {
    std::error_code ec;
    const auto n = fs::file_size(root + path, ec);
    return ec ? 0 : static_cast<uint32_t>(n);
  }
  bool lines(const std::string& path, const std::function<bool(uint32_t, const std::string&)>& each, uint32_t from = 0) override {
    std::ifstream f(root + path, std::ios::binary);
    if (!f) return false;
    f.seekg(from);
    std::string line;
    for (;;) {
      const auto at = static_cast<uint32_t>(f.tellg());
      if (!std::getline(f, line)) break;
      if (!each(at, line)) break;
    }
    return true;
  }
  bool lineAt(const std::string& path, uint32_t offset, std::string& out) override {
    std::ifstream f(root + path, std::ios::binary);
    if (!f) return false;
    f.seekg(offset);
    return static_cast<bool>(std::getline(f, out));
  }
  bool readAt(const std::string& path, uint32_t offset, size_t n, std::string& out) override {
    std::ifstream f(root + path, std::ios::binary);
    if (!f) return false;
    f.seekg(offset);
    out.resize(n);
    f.read(&out[0], static_cast<std::streamsize>(n));
    return static_cast<size_t>(f.gcount()) == n;
  }
  // Open files are C streams here, so that nothing is allocated per block read.
  FILE* open_[4] = {nullptr, nullptr, nullptr, nullptr};
  int openFile(const std::string& path, bool forWriting) override {
    for (int h = 0; h < 4; ++h) {
      if (open_[h]) continue;
      const std::string full = root + path;
      if (forWriting) {
        fs::create_directories(fs::path(full).parent_path());
        open_[h] = std::fopen(full.c_str(), "r+b");
        if (!open_[h]) open_[h] = std::fopen(full.c_str(), "w+b");
      } else {
        open_[h] = std::fopen(full.c_str(), "rb");
      }
      if (open_[h]) std::setvbuf(open_[h], nullptr, _IONBF, 0);
      return open_[h] ? h : -1;
    }
    return -1;
  }
  size_t readFile(int h, uint32_t offset, void* into, size_t n) override {
    if (h < 0 || h >= 4 || !open_[h] || std::fseek(open_[h], offset, SEEK_SET)) return 0;
    return std::fread(into, 1, n, open_[h]);
  }
  bool writeFile(int h, uint32_t offset, const void* from, size_t n) override {
    if (h < 0 || h >= 4 || !open_[h] || std::fseek(open_[h], offset, SEEK_SET)) return false;
    return std::fwrite(from, 1, n, open_[h]) == n;
  }
  void closeFile(int h) override {
    if (h < 0 || h >= 4 || !open_[h]) return;
    std::fclose(open_[h]);
    open_[h] = nullptr;
  }
  void remove(const std::string& path) override { fs::remove(root + path); }
};

#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); ++failures; } } while (0)
static int failures = 0;

static void testFsrs(const std::string& file, const double aim) {
  fsrs::setRetention(aim);
  std::ifstream f(file);
  std::string line;
  int steps = 0, bad = 0;
  while (std::getline(f, line)) {
    std::stringstream ss(line);
    std::string part;
    std::getline(ss, part, ';');
    Memory m;
    while (std::getline(ss, part, ';')) {
      int day, rating, due;
      double s, d;
      std::sscanf(part.c_str(), "%d %d %lf %lf %d", &day, &rating, &s, &d, &due);
      m = fsrs::review(m, static_cast<Rating>(rating), day);
      ++steps;
      if (std::fabs(m.stability - s) / s > 1e-3 || std::fabs(m.difficulty - d) > 1e-3 || m.dueDay != due) ++bad;
    }
  }
  std::printf("fsrs at %.0f%%: %d reviews compared with py-fsrs, %d disagree\n", aim * 100, steps, bad);
  CHECK(steps > 1500 && bad == 0);
  fsrs::setRetention(0.9);
}

int main(int argc, char** argv) {
  assert(argc >= 3);
  testFsrs(argv[1], 0.9);
  {  // another aim than the usual: the file beside the first
    std::string other = argv[1];
    other.insert(other.rfind('.'), "_80");
    testFsrs(other, 0.8);
    CHECK(fsrs::retention() == 0.9 && fsrs::interval(10.0f) == 10);
    fsrs::setRetention(0.8);
    CHECK(fsrs::interval(10.0f) > 20);
    fsrs::setRetention(0.9);
  }
  const std::string card = argv[2];
  fs::remove_all(card + "/sumitsubo/log");
  DirStore store(card);
  int day = 0;
  {
    std::string deck;
    store.read("/sumitsubo/deck/deck.ini", deck);
    day = std::atoi(deck.substr(deck.find("written_day=") + 12).c_str());
  }
  // Memory: loading, the figures, a session and its end, within what a reader can spare. The deck
  // may be of any size; run this with one of 10,000 cards or more for it to mean something.
  {
    const size_t before = heapNow;
    heapPeak = heapNow;
    size_t cards = 0;
    {
      Study m(store);
      CHECK(m.load(day));
      cards = m.size();
      m.counts();
      m.sources();
      m.start();
      Card k;
      for (int n = 0; n < 8 && m.current(k); ++n) m.answer(n % 3 ? Rating::Good : Rating::Again);
      m.undo();
      m.summary();
      m.checkpoint();
      Study again(store);
      CHECK(again.load(day));
    }
    const size_t peak = heapPeak - before;
    std::printf("memory: %zu cards, at most %zu bytes held at once\n", cards, peak);
    CHECK(peak < 40 * 1024);
    CHECK(heapNow == before);
    fs::remove_all(card + "/sumitsubo/log");
  }
  // The Dictionary: typing kana, and finding a prefix in the desktop's index of readings.
  {
    using namespace lookup;
    CHECK(voiced("か") == "が" && voiced("が") == "か" && voiced("は") == "ば" && voiced("ば") == "ぱ" && voiced("ぱ") == "は");
    CHECK(voiced("あ") == "あ" && voiced("") == "" && voiced("とうき") == "とうぎ" && voiced("う") == "ゔ");
    CHECK(small("つ") == "っ" && small("っ") == "つ" && small("きや") == "きゃ" && small("か") == "か");
    CHECK(withoutLast("けんしゅ") == "けんし" && withoutLast("あ") == "" && withoutLast("") == "");
    CHECK(lists(store).size() >= 1);
    std::vector<Match> got;
    bool more = false;
    if (!search(store, "けんしゅつ", 0, 6, got, more)) {
      std::printf("no word index on this card (sumitsubo sync writes one): the search checks were skipped\n");
    } else {
      CHECK(!got.empty() && got[0].reading == "けんしゅつ");
      bool exact = false;
      for (const auto& m : got) {
        CHECK(m.reading.compare(0, 15, "けんしゅつ") == 0 && !m.form.empty());
        exact |= m.form == "検出";
      }
      CHECK(exact);
      // every entry of a prefix, a page at a time, is what reading the whole file gives
      std::vector<std::string> all, paged;
      store.lines(READINGS_FILE, [&](uint32_t, const std::string& line) {
        if (line.compare(0, 6, "かん") == 0 && line.find('\t') != std::string::npos) all.push_back(line);
        return true;
      });
      for (size_t skip = 0;; skip += 50) {
        CHECK(search(store, "かん", skip, 50, got, more));
        for (const auto& m : got) paged.push_back(m.reading + "\t" + m.form);
        if (!more) break;
      }
      std::printf("lookup: %zu readings begin with かん\n", all.size());
      CHECK(all.size() > 100 && all == paged);
      CHECK(search(store, "あ", 0, 3, got, more) && got.size() == 3 && more && got[0].reading == "あ");   // the file's first lines
      CHECK(search(store, "ん", 0, 500, got, more) && !got.empty());                                       // and its last
      CHECK(search(store, "んんんん", 0, 5, got, more) && got.empty() && !more);
      CHECK(search(store, "けんしゅつきのこうせいをじどうか", 0, 5, got, more) && got.empty());
      // from a kanji to the words written with it, the commonest first
      CHECK(wordsWith(store, "較", 0, 8, got, more) && !got.empty());
      bool compare = false;
      for (const auto& m : got) {
        CHECK(m.form.find("較") != std::string::npos && !m.reading.empty() && m.reading.find('\t') == std::string::npos);
        compare |= m.form == "比較" && m.reading == "ひかく";
      }
      CHECK(compare && wordsWith(store, "〓", 0, 8, got, more) && got.empty());
      CHECK(utf8(0x8F03) == "較" && utf8(0x41) == "A" && utf8(0x201A2).size() == 4);
      // the kanji itself
      KanjiInfo info;
      if (store.size(KANJI_INFO_FILE) == 0) {
        std::printf("no kanji details on this card: those checks were skipped\n");
      } else {
        CHECK(kanjiInfo(store, "較", info) && info.ons == "カク コウ" && info.kuns == "くら.べる" && info.meaning.find("compare") != std::string::npos);
        CHECK(info.level == 1 && info.grade == 8 && (info.strokes == 13 || info.strokes == 0));   // 0: a card written before 0.15.0
        CHECK(kanjiInfo(store, "同", info) && info.level == 4 && info.grade == 2);
        CHECK(!kanjiInfo(store, "〓", info) && info.ons.empty() && !kanjiInfo(store, "あ", info));
      }
      // a kanji by its parts: 較 is 車 + 父 + 亠
      Parts parts;
      if (!parts.open(store)) {
        std::printf("no kanji parts on this card: those checks were skipped\n");
      } else {
        CHECK(parts.count() > 200 && parts.pictureSize() == 32);
        int car = -1, father = -1, lid = -1, strokesBefore = 0;
        for (int i = 0; i < parts.count(); ++i) {
          Parts::Part p;
          CHECK(parts.part(i, p) && p.strokes >= strokesBefore && p.kanji > 0);   // in order of strokes
          strokesBefore = p.strokes;
          if (p.shape == 0x8ECA) car = i;
          if (p.shape == 0x7236) father = i;
          if (p.shape == 0x4EA0) lid = i;
        }
        CHECK(car >= 0 && father >= 0 && lid >= 0);
        std::vector<uint32_t> kanji;
        size_t total = 0, wide = 0;
        CHECK(parts.kanjiWith({car}, 0, 400, kanji, wide) && wide > 20 && kanji.size() == wide);
        CHECK(std::find(kanji.begin(), kanji.end(), 0x8F03u) != kanji.end() && std::find(kanji.begin(), kanji.end(), 0x8ECAu) != kanji.end());   // 較, and 車 itself
        CHECK(parts.kanjiWith({car, father, lid}, 0, 10, kanji, total) && total >= 1 && total < wide);
        CHECK(std::find(kanji.begin(), kanji.end(), 0x8F03u) != kanji.end());
        std::vector<uint32_t> tail;
        CHECK(parts.kanjiWith({car}, 5, 3, tail, total) && total == wide && tail.size() == 3);
        CHECK(parts.kanjiWith({car}, 0, 400, kanji, total) && tail[0] == kanji[5] && tail[2] == kanji[7]);
        std::vector<uint8_t> pics;
        CHECK(parts.pictures(car, 2, pics) && pics.size() == 2 * 128);
        int ink = 0;
        for (size_t i = 0; i < 128; ++i) ink += __builtin_popcount(pics[i]);
        CHECK(ink > 60 && ink < 600 && !parts.pictures(parts.count() - 1, 2, pics));
        std::printf("parts: %d of them; %zu kanji have 車\n", parts.count(), wide);
      }
      remember(store, Match{"けんしゅつ", "検出"});
      remember(store, Match{"こうせい", "較正"});
      remember(store, Match{"けんしゅつ", "検出"});
      const auto r = recent(store);
      CHECK(r.size() == 2 && r[0].form == "検出" && r[1].form == "較正");
      store.remove(RECENT_FILE);
    }
  }
  Study st(store);
  CHECK(st.load(day));
  const Counts c = st.counts();
  std::printf("deck: %zu cards; today %d reviews, %d new\n", st.size(), c.reviews, c.fresh);
  CHECK(st.size() > 100 && c.fresh == st.settings().dailyNew);

  // every supported kind parses, and the tested part is marked
  int kinds[KINDS] = {}, marked = 0, ruby = 0, families = 0, toSay = 0, gapped = 0;
  store.lines("/sumitsubo/deck/cards.tsv", [&](uint32_t, const std::string& line) {
    Card k;
    if (parseCard(line, k)) {
      ++kinds[static_cast<int>(k.kind)];
      for (const auto& s : k.sentences)
        for (const auto& r : s.runs) {
          marked += r.target;
          ruby += !r.ruby.empty();
        }
      if (k.kind == Kind::Kanji) CHECK(!k.words.empty());
      if (k.kind == Kind::Contrast) CHECK(k.members.size() >= 2);
      families += !k.family.empty();
      toSay += k.kind == Kind::Word && k.say;
      if (!k.family.empty()) CHECK(k.family.find(": ") != std::string::npos && k.family.find('\x1f') == std::string::npos);
      if (k.kind == Kind::Grammar) {  // a pinned pattern: named, explained, and marked in each of its sentences
        CHECK(!k.head.empty() && !k.gloss.empty() && !k.sentences.empty() && k.reading.empty());
        for (const auto& s : k.sentences) {
          int targets = 0;
          for (const auto& r : s.runs) targets += r.target;
          CHECK(targets >= 1);
          gapped += targets > 1;
        }
      }
      if (k.kind == Kind::Produce) {  // a "say it" card: its word is marked, it has a meaning to ask with, a sentence marks where the word goes
        CHECK(k.say && !k.head.empty() && !sayPrompt(k.gloss).empty());
        for (const auto& s : k.sentences) {
          int targets = 0;
          for (const auto& r : s.runs) targets += r.target;
          CHECK(targets >= 1);
        }
      }
    }
    return true;
  });
  std::printf("kinds: %d word, %d kanji, %d collocation, %d contrast, %d say it; %d marked spans, %d furigana; %d cards in a family, %d words to say\n", kinds[0],
              kinds[1], kinds[2], kinds[3], kinds[5], marked, ruby, families, toSay);
  std::printf("%d grammar cards, %d of their sentences with a pattern in two parts\n", kinds[6], gapped);
  CHECK(sayPrompt("proofreading; correction of press | calibration | third") == "proofreading; correction of press / calibration");
  CHECK(sayPrompt("a; b; c; d") == "a; b; c" && sayPrompt("") == "" && sayPrompt("to think, feel, etc.") == "to think, feel, etc.");
  CHECK(firstChar("けんしゅつ") == "け" && firstChar("abc") == "a" && firstChar("") == "");
  CHECK(kinds[0] > 50 && kinds[1] > 50 && kinds[3] > 5 && marked > 50 && ruby > 0);

  // a session: Good for most, Again for every fifth, one undo
  st.start();
  const int planned = st.length();
  Card k;
  int shown = 0, missed = 0;
  CHECK(st.current(k) && !k.id.empty());
  const std::string first = k.id;
  st.answer(Rating::Again);
  CHECK(st.canUndo() && st.length() == planned + 1);
  st.undo();
  CHECK(st.length() == planned && st.current(k) && k.id == first && st.currentMemory().isNew() == st.currentMemory().isNew());
  while (st.current(k)) {
    ++shown;
    if (shown % 5 == 0) {
      ++missed;
      st.answer(Rating::Again);
    } else {
      st.answer(shown % 7 == 0 ? Rating::Easy : Rating::Good);
    }
    CHECK(shown < 10000);
  }
  const Summary s = st.summary();
  std::printf("session: %d planned, %d shown, %d cards counted, %d again, %d started, %d due tomorrow\n", planned, shown, s.cards, s.again, s.started, s.dueTomorrow);
  CHECK(s.cards == planned && shown > planned && s.started == st.settings().dailyNew && s.good + s.easy + s.again + s.hard == s.cards);
  CHECK(st.counts().fresh == 0 && st.counts().reviews == 0);   // nothing more today

  // the log rebuilds the same state
  Study again(store);
  CHECK(again.load(day));
  CHECK(again.counts().reviews == 0 && again.counts().fresh == 0 && again.lastReviewDay() == day);
  Study next(store);
  CHECK(next.load(day + 1));
  std::printf("next day: %d reviews, %d new\n", next.counts().reviews, next.counts().fresh);
  CHECK(next.counts().reviews >= s.dueTomorrow && next.counts().fresh == next.settings().dailyNew);

  // one source only: a subset, and the rest is still there
  const auto src = next.sources();
  CHECK(!src.empty());
  int best = 0;
  for (const auto& x : src) {
    std::printf("  source %d %-14.14s readable %d%% (was %.0f%%) started %d/%d today %d+%d\n", x.source.id, x.source.title.c_str(), x.readablePct,
                x.source.addedPct, x.started, x.newTotal, x.reviewsToday, x.newToday);
    CHECK(x.readablePct >= 0 && x.readablePct <= 100);
    if (x.reviewsToday + x.newToday > 0 && !best) best = x.source.id;
  }
  CHECK(best != 0);
  // sources taken together: by tag and by series. A group is studied like one source.
  {
    const auto tags = next.groups(Study::Group::Tag), series = next.groups(Study::Group::Series);
    std::printf("groups: %zu tags, %zu series\n", tags.size(), series.size());
    uint32_t biggest = 0;
    int most = 0;
    for (const auto& g : tags) {
      std::printf("  tag %-24.24s readable %d%% started %d/%d today %d+%d\n", g.source.title.c_str(), g.readablePct, g.started, g.newTotal, g.reviewsToday, g.newToday);
      CHECK(g.mask != 0 && g.readablePct >= 0 && g.readablePct <= 100 && !g.source.title.empty());
      int members = 0, reviews = 0;
      for (const auto& x : src)
        if (g.mask & x.mask) {
          ++members;
          reviews += x.reviewsToday;
        }
      CHECK(members >= 1 && g.reviewsToday <= reviews && (members > 1 || g.reviewsToday == reviews));   // a card in two of its sources counts once
      if (g.reviewsToday + g.newToday > most) most = g.reviewsToday + g.newToday, biggest = g.mask;
    }
    if (biggest) {
      Study grp(store);
      CHECK(grp.load(day + 1));
      grp.startGroup(biggest);
      CHECK(grp.partial() && grp.length() > 0 && grp.length() <= grp.counts().reviews + grp.counts().fresh + 0);
      Card c;
      CHECK(grp.current(c));
    } else {
      std::printf("no tags in this deck: the group checks were skipped\n");
    }
  }
  next.start(best);
  const int part = next.length();
  CHECK(part > 0 && part <= next.counts().reviews + next.counts().fresh);
  while (next.current(k)) next.answer(Rating::Good);
  CHECK(next.summary().leftElsewhere + next.summary().newElsewhere >= 0);
  next.start();
  // marks: a suspended card does not come back
  if (next.current(k)) {
    const std::string gone = k.id;
    next.mark(Study::Mark::Suspend);
    Study later(store);
    CHECK(later.load(day + 1));
    later.start();
    bool seen = false;
    while (later.current(k)) {
      seen |= k.id == gone;
      later.answer(Rating::Good);
    }
    CHECK(!seen);
  }
  // the saved state is a shortcut and nothing more: the same cards as replaying the whole log
  {
    fs::remove(card + "/sumitsubo/log/state.bin");
    Study full(store);
    CHECK(full.load(day + 1) && !full.resumed());
    full.checkpoint();
    CHECK(fs::exists(card + "/sumitsubo/log/state.bin"));
    Study quick(store);
    CHECK(quick.load(day + 1) && quick.resumed() && quick.digest() == full.digest());
    CHECK(quick.counts().reviews == full.counts().reviews && quick.counts().fresh == full.counts().fresh);
    quick.addNew(3);                       // more reviews after the state was written, with an undo and a mark among them
    int n = 0;
    while (quick.current(k) && n < 3) {
      quick.answer(n == 1 ? Rating::Again : Rating::Hard);
      if (n == 0) quick.undo();
      ++n;
    }
    if (quick.current(k)) quick.mark(Study::Mark::Known);
    Study tail(store);                     // state file plus what the log gained since
    CHECK(tail.load(day + 1) && tail.resumed());
    fs::remove(card + "/sumitsubo/log/state.bin");
    Study whole(store);                    // the log alone
    CHECK(whole.load(day + 1) && !whole.resumed());
    CHECK(tail.digest() == whole.digest() && tail.digest() == quick.digest());
    Study other(store);                    // a state file from another day's view of the log still fits
    tail.checkpoint();
    CHECK(other.load(day + 3) && other.resumed());
    Study plain(store);
    fs::remove(card + "/sumitsubo/log/state.bin");
    CHECK(plain.load(day + 3) && plain.digest() == other.digest());
    store.write("/sumitsubo/log/state.bin", "SST1 this is not the state of this deck");   // a state for another deck is ignored
    Study strict(store);
    CHECK(strict.load(day + 3) && !strict.resumed() && strict.digest() == plain.digest());
  }

  // what the reader is told: the filters the desktop wrote, read with the same hash
  {
    CHECK(WordFilter::hash("sumitsubo") == 0x772513cfea6e9aeeULL && WordFilter::hash("私\tわたくし") == 0xb2433f15a26ff9c4ULL);
    CHECK(readerNameFor("") == "sumitsubo" && readerNameFor("guest") == "sumitsubo-guest" && readerNameFor(" Bob_2-\r") == "sumitsubo-bob2");
    CHECK(readerNameFor("-x") == "sumitsubo-x" && readerNameFor("abcdefghijklmnopqrstuvwxyz").size() == 9 + 1 + 20);
    CHECK(readerName(store).compare(0, 9, "sumitsubo") == 0);
    CHECK(hiragana("カンガ") == "かんが" && hiragana("わたくし") == "わたくし" && hiragana("ヴァー") == "ゔぁー");
    std::string wordsFile, aWord;
    CHECK(store.read("/sumitsubo/deck/words.bloom", wordsFile));
    WordFilter words;
    CHECK(words.parse(wordsFile) && !words.parse("nonsense"));
    CHECK(words.parse(wordsFile));
    int in = 0, total = 0, stray = 0;
    store.lines("/sumitsubo/deck/cards.tsv", [&](uint32_t, const std::string& line) {
      Card c;
      if (parseCard(line, c) && c.kind == Kind::Word) {
        ++total;
        in += words.has(c.head);
        stray += words.has(c.head + "\x01not a word");
        if (aWord.empty()) aWord = c.head;
      }
      return true;
    });
    std::printf("filters: %d of %d card words found, %d strays\n", in, total, stray);
    CHECK(total > 50 && in == total && stray * 100 <= total);
    CHECK(link::inStudy(store, aWord) && !link::inStudy(store, "") && !link::inStudy(store, "zzzz-not-a-word"));
    std::string books, name;
    if (store.read("/sumitsubo/deck/books.tsv", books) && !books.empty()) {
      name = books.substr(0, books.find('\t'));
      store.write("/sumitsubo/prefs.ini", "hints=0\nmark_new=1\nfurigana_needed=1\n");
      const Prefs p = Prefs::load(store);
      CHECK(!p.hints && p.markNew && p.furiganaNeeded && p.tilt);
      link::open(store, "/Books/" + name);
      CHECK(link::known() && link::readablePercent() >= 0 && link::readablePercent() <= 100 && link::marking());
      std::printf("book %s: readable %d%%, %d new words, longest marked %zu bytes\n", name.c_str(), link::readablePercent(), link::newWords(), link::maxWordBytes());
      CHECK(!link::isNewWord("zzzz") && !link::hideFurigana("", "x"));
      link::open(store, "/Books/not-from-the-desktop.epub");
      CHECK(!link::known() && link::readablePercent() == -1 && !link::marking());
      Prefs q = p;
      q.markNew = false;
      CHECK(q.save(store) && !Prefs::load(store).markNew && Prefs::load(store).furiganaNeeded);
      link::open(store, "/Books/" + name);
      CHECK(link::known() && !link::marking());
      link::close();
      CHECK(!link::known());

      // The reader follows the reviews made since the sync: a word started here is no longer
      // marked as new, one marked known loses its furigana, and the book's figure is today's.
      std::string formsFile;
      if (store.read("/sumitsubo/deck/forms.tsv", formsFile) && !formsFile.empty()) {
        std::unordered_map<uint64_t, std::vector<std::string>> forms, keys;
        for (const auto& line : split(formsFile, '\n')) {
          const auto c = split(line, '\t');
          if (c.size() < 3) continue;
          for (const auto& f : split(c[1], '\x1f')) if (!f.empty()) forms[parseId(c[0])].push_back(f);
          for (auto key : split(c[2], '\x1f')) if (key.find('\x1e') != std::string::npos) { key[key.find('\x1e')] = '\t'; keys[parseId(c[0])].push_back(key); }
        }
        store.write("/sumitsubo/prefs.ini", "mark_new=1\nfurigana_needed=1\n");
        Study live(store);
        CHECK(live.load(day + 4));
        std::string learned, known, untouched;
        int n = 0;
        Card c;
        while (n < 600 && (live.current(c) || (live.addNew(40) && live.current(c)))) {
          const uint64_t id = parseId(c.id);
          if (known.empty() && keys.count(id)) {
            known = keys[id][0];
            live.mark(Study::Mark::Known);
          } else {
            if (learned.empty() && forms.count(id)) learned = forms[id][0];
            live.answer(Rating::Good);
          }
          ++n;
        }
        live.checkpoint();
        std::string liveFile;
        CHECK(store.read("/sumitsubo/log/live.tsv", liveFile) && liveFile.compare(0, 2, "1\t") == 0 && liveFile.find("\nB\t") != std::string::npos);
        std::printf("live: %zu bytes; learned '%s', known '%s'\n", liveFile.size(), learned.c_str(), known.c_str());
        link::open(store, "/Books/" + name);
        int pct = -1;
        for (const auto& x : live.sources()) if (liveFile.find("B\t" + std::to_string(x.source.id) + "\t" + std::to_string(x.readablePct) + "\n") == std::string::npos) pct = -2;
        CHECK(pct == -1 && link::readablePercent() >= 0);
        if (!learned.empty()) {
          CHECK(liveFile.find("N\t" + learned + "\n") != std::string::npos && !link::isNewWord(learned));
        }
        if (!known.empty()) {
          const size_t tab = known.find('\t');
          CHECK(liveFile.find("K\t" + known + "\n") != std::string::npos && link::hideFurigana(known.substr(0, tab), known.substr(tab + 1)));
        }
        CHECK(!learned.empty() || !known.empty());
        // written for another deck: not believed
        store.write("/sumitsubo/log/live.tsv", "1\tnot-this-deck\n" + liveFile.substr(liveFile.find('\n') + 1));
        link::open(store, "/Books/" + name);
        if (!learned.empty()) CHECK(link::isNewWord(learned));
        link::close();
      } else {
        std::printf("no forms.tsv in this deck: the live checks were skipped\n");
      }
    } else {
      std::printf("no book in this deck: the book checks were skipped\n");
    }
  }
  // The grammar list of a source: counted, read a page at a time, the most used pattern first.
  {
    int lists = 0, patterns = 0;
    for (int source = 0; source < 200; ++source) {
      const int n = grammarCount(store, source);
      if (!n) {
        CHECK(grammarPage(store, source, 0, 7).empty());
        continue;
      }
      ++lists;
      patterns += n;
      std::vector<GrammarRow> all;
      for (int first = 0; first < n; first += 7) {
        const auto page = grammarPage(store, source, first, 7);
        CHECK(static_cast<int>(page.size()) == std::min(7, n - first));
        all.insert(all.end(), page.begin(), page.end());
      }
      CHECK(static_cast<int>(all.size()) == n && grammarPage(store, source, n, 7).empty());
      for (size_t i = 0; i < all.size(); ++i) {
        const auto& r = all[i];
        CHECK(!r.shown.empty() && !r.text.empty() && !r.reg.empty() && r.count >= 1 && r.sentences.size() <= 2);
        if (i) CHECK(all[i - 1].count >= r.count);
        for (const auto& packed : r.sentences) {
          const Sentence s = parseSentence(packed, false);
          int targets = 0;
          for (const auto& run : s.runs) targets += run.target;
          CHECK(!s.empty() && targets >= 1);
        }
      }
    }
    std::printf("grammar lists: %d sources, %d patterns in all%s\n", lists, patterns, lists ? "" : " (a deck from before these lists)");
  }
  // Asked for on the reader: a pattern to be a card, a phrase to say. A mark shows at once, laid
  // over what the deck says; the last mark of a thing wins; lines the deck answers for are dropped.
  {
    int withId = 0, pinned = 0, entries = 0;
    for (int source = 0; source < 200; ++source) {
      for (const auto& r : grammarPage(store, source, 0, 500)) {
        withId += !r.id.empty();
        pinned += r.pinned;
        CHECK(!r.pinned || !r.id.empty());
        if (!r.id.empty() && store.size(grammarEntryPath(r.id)) > 0) ++entries;
      }
    }
    const int n = phraseCount(store);
    int said = 0, used = 0;
    std::vector<PhraseRow> all;
    for (int first = 0; first < n; first += 7) {
      const auto page = phrasePage(store, first, 7);
      CHECK(static_cast<int>(page.size()) == std::min(7, n - first));
      all.insert(all.end(), page.begin(), page.end());
    }
    CHECK(phrasePage(store, n, 7).empty());
    for (const auto& r : all) {
      CHECK(!r.id.empty() && !r.shown.empty() && !r.job.empty() && !r.prompt.empty() && r.count >= 0);
      said += r.said;
      used += r.count > 0;
      if (!r.sentence.empty()) CHECK(!parseSentence(r.sentence, false).empty());
    }
    std::printf("patterns with an id: %d (%d with a card, %d with a dictionary entry); phrases: %d (%d to say, %d in your sources)%s\n", withId, pinned,
                entries, n, said, used, n ? "" : " (a deck from before the phrase list)");
    store.remove(MARKS_FILE);
    Marks m;
    m.load(store);
    CHECK(m.pending() == 0 && m.is('g', "monono", true) && !m.is('g', "monono", false));
    m.set(store, day, 'g', "monono", true);
    m.set(store, day, 'p', "next_tsugini", true);
    CHECK(m.is('g', "monono", false) && m.is('p', "next_tsugini", false) && !m.is('p', "monono", false) && !m.is('g', "other", false));
    m.set(store, day, 'g', "monono", false);
    CHECK(!m.is('g', "monono", true) && m.pending() == 3);
    Marks again;  // as after the screen was left and opened again
    again.load(store);
    CHECK(again.pending() == 3 && !again.is('g', "monono", true) && again.is('p', "next_tsugini", false));
    std::string text;
    CHECK(store.read(MARKS_FILE, text));
    std::ostringstream want;
    want << day << ",g,monono,1\n" << day << ",p,next_tsugini,1\n" << day << ",g,monono,0\n";
    CHECK(text == want.str());
    // The desktop has read two of the three lines: only the third is still laid over the deck.
    std::string ini, kept;
    CHECK(store.read("/sumitsubo/deck/deck.ini", ini));
    kept = ini;
    const size_t at = ini.find("marks_lines=");
    if (at != std::string::npos) ini.erase(at, ini.find('\n', at) - at + 1);
    CHECK(store.write("/sumitsubo/deck/deck.ini", ini + "marks_lines=2\n"));
    Marks later;
    later.load(store);
    CHECK(later.pending() == 1 && !later.is('g', "monono", true) && !later.is('p', "next_tsugini", false) && later.is('p', "next_tsugini", true));
    // A file shorter than the deck says was read is a new one: all of it counts.
    CHECK(store.write("/sumitsubo/deck/deck.ini", ini + "marks_lines=9\n"));
    Marks fresh;
    fresh.load(store);
    CHECK(fresh.pending() == 3);
    CHECK(store.write("/sumitsubo/deck/deck.ini", kept));
    store.remove(MARKS_FILE);
  }
  // What Home shows of Study, from the small file Study leaves and never from the deck: exact on
  // the day it was written, worked out for the days after, nothing beyond those; the run of days
  // studied, carried from day to day and broken by a day without a review; the pace of the cards.
  {
    fs::remove_all(card + "/sumitsubo/log");
    HomeSummary none;
    CHECK(!none.load(store) && !none.on(day).known && none.on(day).streak == 0);
    Study h(store);
    CHECK(h.load(day));
    const Counts c = h.counts();
    const Ahead a = h.ahead();
    int kindsSum = 0;
    for (int k = 0; k < KINDS; ++k) kindsSum += c.byKind[k] + c.freshByKind[k];
    CHECK(kindsSum == c.reviews + c.fresh && a.newWaiting >= 0);
    HomeSummary::note(store, day, c, a, h.settings().dailyNew, h.lastReviewDay(), 0, 0);
    HomeSummary s;
    CHECK(s.load(store) && s.day == day && s.reviews == c.reviews && s.fresh == c.fresh && s.streak == 0 && s.secsPerCard == 0);
    const auto today = s.on(day);
    CHECK(today.known && today.exact && today.due == c.reviews && today.fresh == c.fresh && today.streak == 0);
    CHECK(today.minutes == ((c.reviews + c.fresh) * DEFAULT_SECS_PER_CARD + 59) / 60);
    int shown = 0;
    for (int k = 0; k < KINDS; ++k) shown += today.kinds[k];
    CHECK(shown == c.reviews + c.fresh);
    // The days after, with nothing studied: the reviews that fall due are added, the new cards are a day's worth.
    int due = c.reviews;
    for (int d = 1; d <= AHEAD_DAYS; ++d) {
      due += a.later[d - 1];
      const auto v = s.on(day + d);
      CHECK(v.known && !v.exact && v.due == due && v.fresh == std::min(h.settings().dailyNew, c.fresh + a.newWaiting));
      Study then(store);  // and that is what Study itself counts on that day
      CHECK(then.load(day + d));
      CHECK(then.counts().reviews == v.due);
    }
    CHECK(!s.on(day + AHEAD_DAYS + 1).known);
    CHECK(s.on(day - 3).known && s.on(day - 3).exact);  // a clock that fell behind: the file's own day
    // Studying: a review today starts a run of one day; ten cards in fifty seconds are five seconds a card.
    Study go(store);
    CHECK(go.load(day));
    go.start();
    Card k;
    int answered = 0;
    while (answered < 10 && go.current(k)) {
      go.answer(Rating::Good);
      ++answered;
    }
    go.checkpoint();
    if (answered == 10) {
      HomeSummary::note(store, day, go.counts(), go.ahead(), go.settings().dailyNew, go.lastReviewDay(), 50, answered);
      CHECK(s.load(store) && s.streak == 1 && s.lastStudyDay == day && s.secsPerCard == 5);
      CHECK(s.on(day).streak == 1 && s.on(day + 1).streak == 1 && s.on(day + 2).streak == 0);
      CHECK(s.reviews + s.fresh == c.reviews + c.fresh - answered || go.counts().reviews + go.counts().fresh == s.reviews + s.fresh);
      // The next day, studied again: two days in a row. Two cards say too little about the pace to change it.
      Study next(store);
      CHECK(next.load(day + 1));
      next.start();
      CHECK(next.current(k));
      next.answer(Rating::Good);
      next.checkpoint();
      HomeSummary::note(store, day + 1, next.counts(), next.ahead(), next.settings().dailyNew, next.lastReviewDay(), 300, 1);
      CHECK(s.load(store) && s.streak == 2 && s.lastStudyDay == day + 1 && s.secsPerCard == 5);
      // Three days on, a day was missed: the run starts again at one.
      Study later(store);
      CHECK(later.load(day + 4));
      later.start();
      CHECK(later.current(k));
      later.answer(Rating::Good);
      later.checkpoint();
      HomeSummary::note(store, day + 4, later.counts(), later.ahead(), later.settings().dailyNew, later.lastReviewDay(), 200, 10);
      CHECK(s.load(store) && s.streak == 1 && s.secsPerCard == (5 * 2 + 20 + 1) / 3);
      // Without the file, the run is read from the log: its last day, and one day (day + 1 was three days before).
      store.remove(HOME_FILE);
      HomeSummary::note(store, day + 4, later.counts(), later.ahead(), later.settings().dailyNew, later.lastReviewDay(), 0, 0);
      CHECK(s.load(store) && s.lastStudyDay == day + 4 && s.streak == 1);
    }
    std::printf("home: %d due, %d new today; %d reviews fall due in the next %d days\n", c.reviews, c.fresh, due - c.reviews, AHEAD_DAYS);
    // How much of a book can be read, from the desktop's list alone.
    std::string books;
    if (store.read(BOOKS_FILE, books) && !books.empty()) {
      const auto first = split(books.substr(0, books.find('\n')), '\t');
      CHECK(first.size() >= 3);
      const int pct = bookReadable(store, "/Books/" + first[0]);
      CHECK(pct == (std::atoi(first[2].c_str()) + 5) / 10 && pct >= 0 && pct <= 100);
    }
    CHECK(bookReadable(store, "/Books/no such book.epub") == -1);
    CHECK(dayOf(0) == 0 || dayOf(0) == -1 || dayOf(0) == 1);  // the first day, in any time zone
  }
  // Words to say. A word card's word can be marked and the mark taken back; the card stays. A
  // "say it" card can only be let go, and then it is gone for good.
  {
    fs::remove_all(card + "/sumitsubo/log");
    auto logText = [&] {
      std::string t;
      store.read("/sumitsubo/log/events.csv", t);
      return t;
    };
    Study say(store);
    CHECK(say.load(day));
    say.start();
    Card k;
    bool word = false, produce = false;
    std::string wordId, sayId;
    for (int n = 0; n < 200 && say.current(k) && !(word && (produce || !kinds[5])); ++n) {
      if (k.kind == Kind::Word && !word) {
        word = true;
        wordId = k.id;
        const bool was = say.currentSay(k.say);
        CHECK(was == k.say);
        say.mark(was ? Study::Mark::Unsay : Study::Mark::Say);
        Card same;
        CHECK(say.current(same) && same.id == k.id && say.currentSay(same.say) == !was);   // the card stays, and knows
        CHECK(logText().find("," + k.id + (was ? ",unsay" : ",say") + "\n") != std::string::npos);
        say.mark(was ? Study::Mark::Say : Study::Mark::Unsay);                             // and back
        CHECK(say.currentSay(same.say) == was);
        say.mark(was ? Study::Mark::Unsay : Study::Mark::Say);
      } else if (k.kind == Kind::Produce && !produce) {
        produce = true;
        sayId = k.id;
        CHECK(say.currentSay(k.say));
        say.mark(Study::Mark::Unsay);
        Card next;
        CHECK(!say.current(next) || next.id != k.id);                                      // it left
        CHECK(logText().find("," + k.id + ",unsay\n") != std::string::npos);
        continue;
      }
      say.answer(Rating::Good);
    }
    CHECK(word);
    if (kinds[5]) CHECK(produce);
    else std::printf("no \"say it\" card in this deck: those checks were skipped\n");
    const uint64_t before = say.digest();
    say.checkpoint();
    // from the log alone, the same: the word still marked, the "say it" card still gone
    fs::remove(card + "/sumitsubo/log/state.bin");
    Study again(store);
    CHECK(again.load(day) && again.digest() == before);
    again.start();
    bool sawSay = false;
    for (int n = 0; n < 400 && again.current(k); ++n) {
      sawSay |= k.id == sayId;
      again.answer(Rating::Good);
    }
    CHECK(!sawSay);
    std::printf("say: marked on %s%s\n", wordId.c_str(), produce ? (", let go of " + sayId).c_str() : "");
    fs::remove_all(card + "/sumitsubo/log");
  }
  std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
  return failures != 0;
}
