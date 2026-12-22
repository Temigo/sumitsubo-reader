#include "Study.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace sumitsubo {
namespace {
const std::string CARDS = std::string(DECK_DIR) + "/cards.tsv";
constexpr int REQUEUE_AFTER = 5;  // a missed card comes back after at least this many others
constexpr int MAX_REPEATS = 2;
constexpr int MIXUP_WINDOW = 30, MIXUP_MISSES = 2;

constexpr uint32_t INDEX_HEAD = 20, INDEX_REC = 56;
constexpr uint32_t STATE_HEAD = 64, STATE_REC = 32;
constexpr uint8_t FX_SEEDED = 1, FX_FIRST = 2;                               // Fixed::flags
constexpr uint8_t ST_SUSPENDED = 1, ST_TOUCHED = 2, ST_RECENT = 4, ST_STARTED = 8;  // State::flags
constexpr uint8_t ST_SAY = 16, ST_UNSAY = 32;  // marked as a word to say, or no longer, since the last sync
// RECENT: changed by a line of the log the deck does not answer for yet (a review since the sync).
// STARTED: its first review was such a line.

constexpr size_t REPLAY_IDS = 96;     // cards brought up to the log in one pass over the index
constexpr size_t TAKEN_MAX = 600;     // items already reviewed today that are remembered
constexpr size_t MIXED_MAX = 256;     // items recently mixed up, for contrast cards
constexpr size_t MET_BYTES = 8192;    // a bit per item, for the contrast settings that need "met"
constexpr size_t LIVE_IDS = 256;      // cards the reader is told about after a session
constexpr int NEW_MARGIN = 16;        // spare new cards kept in a pass, for the ones dropped afterwards

std::string hex(const uint64_t id) {
  char buf[20];
  std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(id));
  return buf;
}
uint32_t u32(const uint8_t* p) { return p[0] | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24; }
void put32(uint8_t* p, const uint32_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
  p[2] = static_cast<uint8_t>(v >> 16);
  p[3] = static_cast<uint8_t>(v >> 24);
}

// A file read forwards through a small buffer.
class Reader {
 public:
  Reader(Store& s, const std::string& path, const uint32_t from) : store(s), at(from), buf(new uint8_t[SIZE]) { h = s.openFile(path, false); }
  ~Reader() {
    if (h >= 0) store.closeFile(h);
  }
  Reader(const Reader&) = delete;
  Reader& operator=(const Reader&) = delete;
  bool ok() const { return h >= 0; }
  bool take(void* out, size_t n) {
    auto* o = static_cast<uint8_t*>(out);
    while (n) {
      if (used == have) {
        have = store.readFile(h, at, buf.get(), SIZE);
        used = 0;
        at += static_cast<uint32_t>(have);
        if (!have) return false;
      }
      const size_t k = std::min(n, have - used);
      if (o) {
        std::memcpy(o, buf.get() + used, k);
        o += k;
      }
      used += k;
      n -= k;
    }
    return true;
  }

 private:
  static constexpr size_t SIZE = 1024;
  Store& store;
  int h = -1;
  uint32_t at;
  size_t have = 0, used = 0;
  std::unique_ptr<uint8_t[]> buf;
};
}  // namespace

static_assert(sizeof(Memory) == 16, "Memory is part of two file formats");

// state.bin: this header, then one State per card in the order of index.bin.
struct Study::Header {
  int32_t writtenDay = 0, cards = 0, logLines = 0;  // the deck it was made for
  uint32_t count = 0;
  uint32_t logBytes = 0, logLine = 0;  // how far into the log every record is brought
  int32_t lastLogDay = 0;
  int32_t seenLines = 0;
};

// What one pass over the deck collects.
struct Study::Scan {
  int source = ALL_SOURCES;
  uint32_t mask = 0;  // or: any of these sources (a group)
  size_t newCap = 0;  // new cards to keep (the best by order of introduction)
  bool live = false;  // also collect what the reader is told
  std::vector<Entry> due, fresh;
  std::vector<int32_t> taken;  // items reviewed today
  int dueTotal = 0, byKind[KINDS] = {};
  int freshTotal = 0;  // new cards that could be introduced, however many are kept
  int later[AHEAD_DAYS] = {};
  std::vector<uint64_t> started, mature;
};

int Study::slotOf(const int source) const {
  for (size_t i = 0; i < srcs.size(); ++i)
    if (srcs[i].id == source) return static_cast<int>(i);
  return -1;
}

std::string Study::sourceTitle(const int source) const {
  const int s = slotOf(source);
  return s < 0 ? std::string() : srcs[static_cast<size_t>(s)].title;
}

int Study::priorityOf(const int source) const {
  const int s = slotOf(source);
  return s < 0 ? 2 : srcs[static_cast<size_t>(s)].priority;
}

// ---- loading ------------------------------------------------------------------------------------------
bool Study::load(const int32_t day) {
  today = day;
  srcs.clear();
  groupDefs.clear();
  filter = ALL_SOURCES;
  filterMask = 0;
  entries.clear();
  queue.clear();
  repeats.clear();
  ready.clear();
  pos = doneBefore = 0;
  moreDue = 0;
  upToDate = hasUndo = false;
  err.clear();
  cfg = Settings{};
  std::string text;
  if (!store.read(std::string(DECK_DIR) + "/deck.ini", text)) {
    err = "No deck on the card. Write one with the desktop program: sumitsubo deck";
    return false;
  }
  for (const auto& line : split(text, '\n')) {
    const size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
    if (k == "format") cfg.format = std::atoi(v.c_str());
    else if (k == "written_day") cfg.writtenDay = std::atoi(v.c_str());
    else if (k == "cards") cfg.cards = std::atoi(v.c_str());
    else if (k == "log_lines") cfg.logLines = std::atoi(v.c_str());
    else if (k == "daily_new") cfg.dailyNew = std::atoi(v.c_str());
    else if (k == "more_count") cfg.moreCount = std::atoi(v.c_str());
    else if (k == "more_new") cfg.moreNew = v;
    else if (k == "contrast_when") cfg.contrastWhen = v;
    else if (k == "retention") cfg.retention = std::atof(v.c_str());
  }
  fsrs::setRetention(cfg.retention > 0 ? cfg.retention : 0.9);
  if (cfg.format != DECK_FORMAT) {
    err = cfg.format < DECK_FORMAT ? "This deck is from an older desktop program. Update it, then sync again."
                                   : "This deck was written for a newer firmware. Update this firmware.";
    return false;
  }
  store.lines(std::string(DECK_DIR) + "/sources.tsv", [&](uint32_t, const std::string& line) {
    const auto c = split(line, '\t');
    if (c.size() >= 8) {
      Source s;
      s.id = std::atoi(c[0].c_str());
      s.priority = std::atoi(c[1].c_str());
      s.title = c[2];
      s.total = static_cast<uint32_t>(std::atoi(c[3].c_str()));
      s.fixed = std::atoi(c[4].c_str()) / 1000.0f;
      s.addedPct = std::atoi(c[5].c_str()) / 10.0f;
      s.startedBefore = std::atoi(c[6].c_str());
      s.newTotal = std::atoi(c[7].c_str());
      if (c.size() > 8)
        for (const auto& tag : split(c[8], '\x1f'))
          if (!tag.empty()) s.tags.push_back(tag);
      if (c.size() > 9) s.series = c[9];
      srcs.push_back(s);
    }
    return true;
  });
  for (size_t i = 0; i < srcs.size() && i < 32; ++i) {  // the groups the sources fall into
    const auto join = [&](const Group by, const std::string& name) {
      for (auto& g : groupDefs)
        if (g.by == by && g.name == name) {
          g.mask |= 1u << i;
          return;
        }
      groupDefs.push_back(GroupDef{by, name, 1u << i});
    };
    for (const auto& tag : srcs[i].tags) join(Group::Tag, tag);
    if (!srcs[i].series.empty()) join(Group::Series, srcs[i].series);
  }
  std::sort(groupDefs.begin(), groupDefs.end(), [](const GroupDef& a, const GroupDef& b) { return a.name < b.name; });
  std::string head;
  if (!store.readAt(INDEX_FILE, 0, INDEX_HEAD, head) || head.compare(0, 4, "SIX1") != 0 ||
      u32(reinterpret_cast<const uint8_t*>(head.data()) + 8) != INDEX_REC) {
    err = "The deck on the card is incomplete. Sync again with the desktop program.";
    return false;
  }
  const auto* hp = reinterpret_cast<const uint8_t*>(head.data());
  count = u32(hp + 4);
  stateLines = u32(hp + 12);
  maxItem = u32(hp + 16);
  if (count == 0 || store.size(INDEX_FILE) < INDEX_HEAD + count * INDEX_REC) {
    err = count ? "The deck on the card is incomplete. Sync again with the desktop program." : "The deck on the card has no cards.";
    return false;
  }
  Header h;
  fromState = readHeader(h);
  if (!fromState && !rebuild()) {
    err = "The card could not be written to. Is it full?";
    return false;
  }
  if (!replayTail()) {
    err = "The card could not be written to. Is it full?";
    return false;
  }
  dirty = false;
  return true;
}

bool Study::readHeader(Header& h) {
  std::string b;
  if (!store.readAt(STATE_FILE, 0, STATE_HEAD, b) || b.compare(0, 4, "SST1") != 0) return false;
  const auto* p = reinterpret_cast<const uint8_t*>(b.data());
  h.writtenDay = static_cast<int32_t>(u32(p + 4));
  h.cards = static_cast<int32_t>(u32(p + 8));
  h.logLines = static_cast<int32_t>(u32(p + 12));
  h.count = u32(p + 16);
  h.logBytes = u32(p + 20);
  h.logLine = u32(p + 24);
  h.lastLogDay = static_cast<int32_t>(u32(p + 28));
  h.seenLines = static_cast<int32_t>(u32(p + 32));
  if (h.writtenDay != cfg.writtenDay || h.cards != cfg.cards || h.logLines != cfg.logLines || h.count != count) return false;
  if (store.size(STATE_FILE) != STATE_HEAD + count * STATE_REC) return false;
  if (h.logBytes > store.size(LOG_FILE)) return false;  // the log is shorter than the state claims: not this log
  lastLogDay = h.lastLogDay;
  logLine = h.logLine;
  seenLines = h.seenLines;
  return true;
}

bool Study::writeHeader(const Header& h) {
  uint8_t b[STATE_HEAD] = {'S', 'S', 'T', '1'};
  put32(b + 4, static_cast<uint32_t>(h.writtenDay));
  put32(b + 8, static_cast<uint32_t>(h.cards));
  put32(b + 12, static_cast<uint32_t>(h.logLines));
  put32(b + 16, h.count);
  put32(b + 20, h.logBytes);
  put32(b + 24, h.logLine);
  put32(b + 28, static_cast<uint32_t>(h.lastLogDay));
  put32(b + 32, static_cast<uint32_t>(h.seenLines));
  const int f = store.openFile(STATE_FILE, true);
  if (f < 0) return false;
  const bool ok = store.writeFile(f, 0, b, sizeof b);
  store.closeFile(f);
  return ok;
}

// state.bin from the deck's starting states. The log is then replayed onto it.
bool Study::rebuild() {
  static_assert(sizeof(Fixed) == INDEX_REC && sizeof(State) == STATE_REC, "the records are file formats");
  // The deck says how many lines of the log the desktop had read. A log shorter than that is another
  // log (a new card), and nothing in it has been seen.
  uint32_t lines = 0;
  store.lines(LOG_FILE, [&](uint32_t, const std::string&) {
    ++lines;
    return true;
  });
  seenLines = lines >= static_cast<uint32_t>(cfg.logLines) ? cfg.logLines : 0;
  store.remove(STATE_FILE);
  Header h;
  h.writtenDay = cfg.writtenDay;
  h.cards = cfg.cards;
  h.logLines = cfg.logLines;
  h.count = count;
  h.seenLines = seenLines;
  uint32_t skip = 0;  // the starting states may already include the first lines of the log
  if (stateLines && stateLines <= lines) {
    uint32_t n = 0;
    store.lines(LOG_FILE, [&](const uint32_t at, const std::string&) {
      if (n == stateLines) {
        skip = at;
        return false;
      }
      ++n;
      return true;
    });
    if (n < stateLines) skip = store.size(LOG_FILE);
    h.logLine = stateLines;
    h.logBytes = skip;
  }
  if (!writeHeader(h)) return false;
  Reader in(store, INDEX_FILE, INDEX_HEAD);
  const int out = store.openFile(STATE_FILE, true);
  if (!in.ok() || out < 0) {
    if (out >= 0) store.closeFile(out);
    return false;
  }
  constexpr size_t BATCH = 32;
  State block[BATCH];
  bool ok = true;
  for (uint32_t i = 0; i < count && ok;) {
    size_t n = 0;
    for (; n < BATCH && i < count; ++n, ++i) {
      Fixed fx;
      if (!in.take(&fx, sizeof fx)) {
        ok = false;
        break;
      }
      block[n] = State{};
      block[n].mem = fx.seed;  // where the lines of the log counted in the deck have brought it
      block[n].lastAgainDay = fx.lastAgainDay;
      block[n].startedDay = fx.startedDay;
      block[n].againRecent = fx.againRecent;
    }
    if (ok && n) ok = store.writeFile(out, STATE_HEAD + static_cast<uint32_t>(i - n) * STATE_REC, block, n * sizeof(State));
  }
  store.closeFile(out);
  lastLogDay = 0;
  logLine = h.logLine;
  return ok;
}

void Study::touch(State& st, const uint32_t line) {
  st.applied = line + 1;
  st.flags |= ST_TOUCHED;
  if (line >= static_cast<uint32_t>(seenLines)) st.flags |= ST_RECENT;
}

void Study::apply(State& st, const bool seeded, const Rating rating, const int32_t day, const uint32_t line) {
  if (st.startedDay == 0 && !seeded && st.mem.isNew()) {
    st.startedDay = day;
    if (line >= static_cast<uint32_t>(seenLines)) st.flags |= ST_STARTED;
  }
  if (rating == Rating::Again) {
    if (day - st.lastAgainDay > MIXUP_WINDOW) st.againRecent = 0;
    if (st.againRecent < 255) ++st.againRecent;
    st.lastAgainDay = day;
  }
  st.mem = fsrs::review(st.mem, rating, day);
}

// One line of events.csv onto one card: day,id,rating  or  day,id,mark[,...]
void Study::event(State& st, const Fixed& fx, const std::vector<std::string>& c, const uint32_t line) {
  const int32_t day = std::atoi(c[0].c_str());
  touch(st, line);
  const int rating = std::atoi(c[2].c_str());
  if (rating >= 1 && rating <= 4) {
    apply(st, fx.flags & FX_SEEDED, static_cast<Rating>(rating), day, line);
    lastLogDay = std::max(lastLogDay, day);
  } else if (c[2] == "suspend") {
    st.flags |= ST_SUSPENDED;
  } else if (c[2] == "say") {
    // Like a mark on a sentence: once the desktop has read it, the deck itself says so.
    if (line >= static_cast<uint32_t>(seenLines)) st.flags = static_cast<uint8_t>((st.flags | ST_SAY) & ~ST_UNSAY);
  } else if (c[2] == "unsay") {
    if (fx.kind == static_cast<uint8_t>(Kind::Produce)) st.flags |= ST_SUSPENDED;  // the card itself goes
    else if (line >= static_cast<uint32_t>(seenLines)) st.flags = static_cast<uint8_t>((st.flags | ST_UNSAY) & ~ST_SAY);
  } else if (c[2] == "bad" && c.size() >= 4) {
    // A mark names a sentence by its place on the card. Once the desktop has read the mark, the
    // deck no longer has that sentence, so the mark must not fall on the one now in its place.
    if (line >= static_cast<uint32_t>(seenLines)) st.bad |= static_cast<uint8_t>(1u << (std::atoi(c[3].c_str()) & 7));
  } else if (c[2] == "known") {
    st.mem = Memory{365.0f, 5.0f, day, day + 240 + static_cast<int32_t>(fx.id % 241)};
  } else if (c[2] == "undo" && c.size() >= 9) {  // the state to restore travels with the line
    const bool wasStarted = !st.mem.isNew();
    st.mem = Memory{static_cast<float>(std::atof(c[3].c_str())), static_cast<float>(std::atof(c[4].c_str())), std::atoi(c[5].c_str()),
                    std::atoi(c[6].c_str())};
    st.againRecent = static_cast<uint8_t>(std::atoi(c[7].c_str()));
    st.lastAgainDay = std::atoi(c[8].c_str());
    if (wasStarted && st.mem.isNew()) {
      st.startedDay = 0;
      st.flags &= static_cast<uint8_t>(~ST_STARTED);
    }
  }
}

// Brings state.bin up to the end of the log, a stretch of lines at a time: the cards a stretch
// names are found in one pass over the index, read, changed and written back. A record notes the
// last line it includes, so a line is never counted twice, whatever was written before a power cut.
bool Study::replayTail() {
  Header h;
  if (!readHeader(h)) return false;
  const uint32_t end = store.size(LOG_FILE);
  struct Pending {
    uint64_t id = 0;
    uint32_t index = 0;
    bool found = false;
    Fixed fx;
    State st;
  };
  std::vector<Pending> cards;
  while (h.logBytes < end) {
    // which cards the next stretch names
    cards.clear();
    uint32_t stop = end, linesIn = 0;
    store.lines(LOG_FILE, [&](const uint32_t at, const std::string& line) {
      const size_t a = line.find(','), b = a == std::string::npos ? a : line.find(',', a + 1);
      if (b != std::string::npos) {
        const uint64_t id = parseId(line.substr(a + 1, b - a - 1));
        bool have = false;
        for (const auto& p : cards) have |= p.id == id;
        if (!have) {
          if (cards.size() >= REPLAY_IDS) {
            stop = at;
            return false;
          }
          Pending p;
          p.id = id;
          cards.push_back(p);
        }
      }
      ++linesIn;
      return true;
    }, h.logBytes);
    if (!linesIn) break;
    std::sort(cards.begin(), cards.end(), [](const Pending& x, const Pending& y) { return x.id < y.id; });
    {
      Reader in(store, INDEX_FILE, INDEX_HEAD);
      if (!in.ok()) return false;
      size_t left = cards.size();
      for (uint32_t i = 0; i < count && left; ++i) {
        Fixed fx;
        if (!in.take(&fx, sizeof fx)) break;
        auto it = std::lower_bound(cards.begin(), cards.end(), fx.id, [](const Pending& p, const uint64_t id) { return p.id < id; });
        if (it == cards.end() || it->id != fx.id || it->found) continue;
        it->found = true;
        it->index = i;
        it->fx = fx;
        --left;
      }
    }
    const int f = store.openFile(STATE_FILE, true);
    if (f < 0) return false;
    for (auto& p : cards)
      if (p.found && store.readFile(f, STATE_HEAD + p.index * STATE_REC, &p.st, sizeof p.st) != sizeof p.st) p.found = false;
    uint32_t number = h.logLine;
    store.lines(LOG_FILE, [&](const uint32_t at, const std::string& line) {
      if (at >= stop) return false;
      const uint32_t n = number++;
      const auto c = split(line, ',');
      if (c.size() < 3 || std::atoi(c[0].c_str()) <= 0) return true;
      const uint64_t id = parseId(c[1]);
      auto it = std::lower_bound(cards.begin(), cards.end(), id, [](const Pending& p, const uint64_t v) { return p.id < v; });
      if (it == cards.end() || it->id != id || !it->found) return true;
      if (it->st.applied > n) {  // already in its record: only the day of the last review is taken from it
        const int rating = std::atoi(c[2].c_str());
        if (rating >= 1 && rating <= 4) lastLogDay = std::max<int32_t>(lastLogDay, std::atoi(c[0].c_str()));
        return true;
      }
      event(it->st, it->fx, c, n);
      return true;
    }, h.logBytes);
    bool ok = true;
    for (const auto& p : cards)
      if (p.found) ok &= store.writeFile(f, STATE_HEAD + p.index * STATE_REC, &p.st, sizeof p.st);
    store.closeFile(f);
    if (!ok) return false;
    h.logBytes = stop;
    h.logLine = number;
    h.lastLogDay = lastLogDay;
    if (!writeHeader(h)) return false;
  }
  logLine = h.logLine;
  upToDate = false;
  return true;
}

// ---- a pass over the deck -----------------------------------------------------------------------------
bool Study::scan(Scan& s) {
  per.assign(srcs.size(), PerSource{});
  perGroup.assign(groupDefs.size(), PerSource{});
  tot = Totals{};
  dueTomorrow = 0;
  startedToday = 0;
  startedSince = 0;
  Reader index(store, INDEX_FILE, INDEX_HEAD), state(store, STATE_FILE, STATE_HEAD), occ(store, OCC_FILE, 4);
  if (!index.ok() || !state.ok() || !occ.ok()) return false;
  const bool needMet = cfg.contrastWhen == "all" || cfg.contrastWhen == "most" || cfg.contrastWhen == "one";
  const size_t metBytes = needMet ? std::min<size_t>(MET_BYTES, maxItem / 8 + 1) : 0;
  std::vector<uint8_t> met(metBytes, 0);
  // A bit per word whose reading card is due or was reviewed today. Its "say it" card, which the
  // deck lists after every word card, is then left for another day: the reading card shows the
  // answer. Decided here, in the pass, so that what a session is said to hold is what it holds.
  std::vector<uint8_t> readToday(std::min<size_t>(MET_BYTES, maxItem / 8 + 1), 0);
  std::vector<int32_t> mixed;
  const int filterSlot = s.source == ALL_SOURCES ? -1 : slotOf(s.source);
  // The cards kept are the best so far: the longest overdue, and the first to be introduced.
  const auto dueLess = [](const Entry& a, const Entry& b) {
    return a.st.mem.dueDay != b.st.mem.dueDay ? a.st.mem.dueDay < b.st.mem.dueDay : a.index < b.index;
  };
  // The order of new cards is the desktop's: what the sources marked First need, then the others in turn.
  const auto newLess = [](const Entry& x, const Entry& y) {
    if (x.first != y.first) return x.first;  // saved in the reader: before everything else
    const uint32_t ox = x.order ? x.order : UINT32_MAX, oy = y.order ? y.order : UINT32_MAX;
    return ox != oy ? ox < oy : x.index < y.index;
  };
  const auto keep = [](std::vector<Entry>& heap, const size_t cap, const Entry& e, const auto& less) {
    if (!cap) return;
    if (heap.size() < cap) {
      heap.push_back(e);
      std::push_heap(heap.begin(), heap.end(), less);
    } else if (less(e, heap.front())) {
      std::pop_heap(heap.begin(), heap.end(), less);
      heap.back() = e;
      std::push_heap(heap.begin(), heap.end(), less);
    }
  };
  s.due.reserve(SESSION_DUE + s.newCap);  // choose() adds the new cards to this list
  s.fresh.reserve(s.newCap);
  const std::unique_ptr<uint16_t[]> pairs(new uint16_t[255 * 2]);
  const std::unique_ptr<uint32_t[]> members(new uint32_t[255]);
  for (uint32_t i = 0; i < count; ++i) {
    Fixed fx;
    State st;
    if (!index.take(&fx, sizeof fx) || !state.take(&st, sizeof st)) return false;
    if (fx.occCount && !occ.take(pairs.get(), fx.occCount * 4u)) return false;
    if (fx.memberCount && !occ.take(members.get(), fx.memberCount * 4u)) return false;
    const Kind kind = fx.kind <= static_cast<uint8_t>(Kind::Grammar) ? static_cast<Kind>(fx.kind) : Kind::Unknown;
    const bool seeded = fx.flags & FX_SEEDED, isNew = st.mem.isNew();
    if (st.startedDay == today && !seeded) ++startedToday;  // new cards begun today count against today's number
    if (st.flags & ST_STARTED) ++startedSince;
    if (st.flags & ST_SUSPENDED) continue;
    const bool supported = kind != Kind::Listen && kind != Kind::Unknown;
    const bool wordLike = kind == Kind::Word || kind == Kind::Colloc;
    const int firstSlot = slotOf(fx.firstSource);
    uint32_t in = firstSlot >= 0 && firstSlot < 32 ? 1u << firstSlot : 0;
    bool inFilter = (s.source == ALL_SOURCES && !s.mask) || (s.source != ALL_SOURCES && fx.firstSource == s.source);
    const float recall = kind == Kind::Word && !isNew ? fsrs::recall(st.mem, today) : 0;
    for (int k = 0; k < fx.occCount; ++k) {
      const int slot = slotOf(pairs[k * 2]);
      if (slot < 0) continue;
      if (slot < 32) in |= 1u << slot;
      if (slot == filterSlot) inFilter = true;
      if (kind == Kind::Word && !isNew) per[static_cast<size_t>(slot)].expected += pairs[k * 2 + 1] * static_cast<double>(recall);
    }
    if (s.mask && (in & s.mask)) inFilter = true;
    if (wordLike && firstSlot >= 0) {
      const auto count = [&](PerSource& p) {
        if (st.flags & ST_STARTED) ++p.started;
        if (isNew) {
          ++p.remaining;
          p.lastOrder = std::max(p.lastOrder, fx.order);
        }
      };
      count(per[static_cast<size_t>(firstSlot)]);
      if (firstSlot < 32)
        for (size_t g = 0; g < groupDefs.size(); ++g)
          if (groupDefs[g].mask >> firstSlot & 1) count(perGroup[g]);
    }
    if (kind == Kind::Word) {
      if (isNew) ++tot.fresh;
      else if (st.mem.dueDay - st.mem.lastDay >= MATURE_DAYS) ++tot.mature;
      else ++tot.young;
    }
    if (kind == Kind::Word || kind == Kind::Kanji) {
      const auto item = static_cast<uint32_t>(fx.item);
      if (!isNew && item / 8 < met.size()) met[item / 8] |= static_cast<uint8_t>(1u << (item & 7));
      if (st.againRecent >= MIXUP_MISSES && today - st.lastAgainDay <= MIXUP_WINDOW && mixed.size() < MIXED_MAX) mixed.push_back(fx.item);
    }
    if (!isNew && st.mem.lastDay == today && kind != Kind::Contrast && s.taken.size() < TAKEN_MAX) s.taken.push_back(fx.item);
    if (s.live && (st.flags & ST_RECENT) && wordLike && !isNew) {
      if (st.startedDay > 0 && s.started.size() < LIVE_IDS) s.started.push_back(fx.id);
      if (st.mem.dueDay - st.mem.lastDay >= MATURE_DAYS && s.mature.size() < LIVE_IDS) s.mature.push_back(fx.id);
    }
    if (!supported) continue;
    {
      const auto item = static_cast<uint32_t>(fx.item);
      if (wordLike && !isNew && (st.mem.dueDay <= today || st.mem.lastDay == today) && item / 8 < readToday.size())
        readToday[item / 8] |= static_cast<uint8_t>(1u << (item & 7));
      if (kind == Kind::Produce && item / 8 < readToday.size() && (readToday[item / 8] >> (item & 7) & 1)) continue;
    }
    if (!isNew && st.mem.dueDay == today + 1) ++dueTomorrow;
    if (!isNew && st.mem.dueDay > today && st.mem.dueDay <= today + AHEAD_DAYS) ++s.later[st.mem.dueDay - today - 1];
    const bool isDue = !isNew && st.mem.dueDay <= today;
    if (isDue) {
      for (size_t slot = 0; slot < per.size() && slot < 32; ++slot)
        if (in >> slot & 1) ++per[slot].reviewsToday;
      for (size_t g = 0; g < groupDefs.size(); ++g)
        if (in & groupDefs[g].mask) ++perGroup[g].reviewsToday;
    }
    if (!inFilter || (!isDue && !isNew)) continue;
    if (isNew && kind == Kind::Contrast) {  // a contrast card waits until its members call for it
      if (cfg.contrastWhen == "never") continue;
      int metN = 0, mixedN = 0;
      for (int k = 0; k < fx.memberCount; ++k) {
        const uint32_t item = members[k];
        if (item / 8 < met.size() && (met[item / 8] >> (item & 7) & 1)) ++metN;
        if (std::find(mixed.begin(), mixed.end(), static_cast<int32_t>(item)) != mixed.end()) ++mixedN;
      }
      const int n = fx.memberCount;
      const bool readyNow = cfg.contrastWhen == "all"    ? metN == n
                            : cfg.contrastWhen == "most" ? metN * 3 >= n * 2
                            : cfg.contrastWhen == "one"  ? metN >= 1
                                                         : mixedN >= 2;  // mixup
      if (!readyNow) continue;
    }
    Entry e;
    e.id = fx.id;
    e.index = i;
    e.offset = fx.offset;
    e.item = fx.item;
    e.sources = in;
    e.order = fx.order;
    e.kind = kind;
    e.seeded = seeded;
    e.first = fx.flags & FX_FIRST;
    e.st = st;
    if (isDue) {
      ++s.dueTotal;
      ++s.byKind[static_cast<int>(kind)];
      keep(s.due, SESSION_DUE, e, dueLess);
    } else {
      ++s.freshTotal;
      keep(s.fresh, s.newCap, e, newLess);
    }
  }
  std::sort(s.due.begin(), s.due.end(), dueLess);
  std::sort(s.fresh.begin(), s.fresh.end(), newLess);
  std::sort(s.taken.begin(), s.taken.end());
  return true;
}

// From what a pass kept: today's cards in order, one card per item per day. The pass's own list
// becomes the result, so the cards are never held twice.
void Study::choose(Scan& s, const int newLimit, std::vector<Entry>& out, Counts& c, int& more) {
  c = Counts{};
  std::vector<int32_t> now;  // items of the cards chosen
  const auto isTaken = [&](const int32_t item) {
    return std::binary_search(s.taken.begin(), s.taken.end(), item) || std::find(now.begin(), now.end(), item) != now.end();
  };
  int dropped = 0;
  size_t kept = 0;
  for (size_t i = 0; i < s.due.size(); ++i) {
    const Entry& e = s.due[i];
    if (e.kind != Kind::Contrast) {
      if (isTaken(e.item)) {
        ++dropped;
        --s.byKind[static_cast<int>(e.kind)];
        continue;
      }
      now.push_back(e.item);
    }
    if (kept != i) s.due[kept] = e;
    ++kept;
  }
  s.due.resize(kept);
  c.reviews = s.dueTotal - dropped;
  for (int k = 0; k < KINDS; ++k) c.byKind[k] = s.byKind[k];
  more = c.reviews - static_cast<int>(kept);
  for (const auto& e : s.fresh) {
    if (c.fresh >= newLimit) break;
    if (e.kind != Kind::Contrast) {
      if (isTaken(e.item)) continue;
      now.push_back(e.item);
    }
    s.due.push_back(e);  // room for these was set aside by the pass
    ++c.fresh;
    ++c.freshByKind[static_cast<int>(e.kind)];
  }
  std::vector<Entry>().swap(s.fresh);
  out.swap(s.due);
  std::vector<Entry>().swap(s.due);
}

// The figures for the whole deck, and today's cards over all sources.
void Study::refresh() {
  if (upToDate) return;
  Scan s;
  s.newCap = std::min<size_t>(SESSION_NEW, static_cast<size_t>(std::max(0, cfg.dailyNew)) + NEW_MARGIN);
  ready.clear();
  all = Counts{};
  readyMore = 0;
  next = Ahead{};
  if (!scan(s)) return;
  choose(s, std::min<int>(SESSION_NEW, std::max(0, cfg.dailyNew - startedToday)), ready, all, readyMore);
  for (int d = 0; d < AHEAD_DAYS; ++d) next.later[d] = s.later[d];
  next.newWaiting = std::max(0, s.freshTotal - all.fresh);
  for (const auto& e : ready) {
    if (!e.st.mem.isNew()) continue;
    for (size_t slot = 0; slot < per.size() && slot < 32; ++slot)
      if (e.sources >> slot & 1) ++per[slot].newToday;
    for (size_t g = 0; g < groupDefs.size(); ++g)
      if (e.sources & groupDefs[g].mask) ++perGroup[g].newToday;
  }
  upToDate = true;
}

Counts Study::counts(const int source) {
  if (source == ALL_SOURCES) {
    refresh();
    return all;
  }
  Scan s;
  s.source = source;
  s.newCap = std::min<size_t>(SESSION_NEW, static_cast<size_t>(std::max(0, cfg.dailyNew)) + NEW_MARGIN);
  Counts c;
  std::vector<Entry> out;
  int more = 0;
  if (scan(s)) choose(s, std::min<int>(SESSION_NEW, std::max(0, cfg.dailyNew - startedToday)), out, c, more);
  upToDate = false;  // the pass counted this source's new cards, not everyone's
  ready.clear();
  return c;
}

Ahead Study::ahead() {
  refresh();
  return next;
}

void Study::take(std::vector<Entry>& chosen, const int more) {
  doneBefore += queue.size();
  entries.swap(chosen);
  chosen.clear();
  queue.resize(entries.size());
  for (size_t i = 0; i < entries.size(); ++i) queue[i] = static_cast<uint16_t>(i);
  repeats.assign(queue.size(), 0);
  pos = 0;
  moreDue = std::max(0, more);
  sentence = 0;
  hasUndo = false;
}

void Study::session(Scan& s) const {
  s.source = filter;
  s.mask = filterMask;
  s.newCap = std::min<size_t>(SESSION_NEW, static_cast<size_t>(std::max(0, cfg.dailyNew)) + NEW_MARGIN);
}

void Study::start(const int source) {
  filter = source;
  filterMask = 0;
  begin();
}

void Study::startGroup(const uint32_t mask) {
  filter = ALL_SOURCES;
  filterMask = mask;
  begin();
}

void Study::begin() {
  sum = Summary{};
  queue.clear();
  doneBefore = 0;
  if (!partial()) {
    refresh();
    take(ready, readyMore);
    return;
  }
  ready.clear();
  std::vector<Entry>().swap(ready);
  Scan s;
  session(s);
  std::vector<Entry> out;
  Counts c;
  int more = 0;
  if (scan(s)) choose(s, std::min<int>(SESSION_NEW, std::max(0, cfg.dailyNew - startedToday)), out, c, more);
  upToDate = false;  // the pass kept this session's cards, not everyone's
  take(out, more);
}

// The cards held are done and more are due: the next batch.
bool Study::refill() {
  Scan s;
  session(s);
  std::vector<Entry> out;
  Counts c;
  int more = 0;
  entries.clear();
  ready.clear();
  if (!scan(s)) {
    moreDue = 0;
    return false;
  }
  choose(s, std::min<int>(SESSION_NEW, std::max(0, cfg.dailyNew - startedToday)), out, c, more);
  upToDate = false;
  const bool any = !out.empty();
  take(out, more);
  return any;
}

bool Study::addNew(const int n) {
  Scan s;
  session(s);
  s.newCap = std::min<size_t>(SESSION_NEW, static_cast<size_t>(std::max(0, n)) + NEW_MARGIN);
  if (pos >= queue.size()) {  // the cards held are done: let them go before the pass
    doneBefore += queue.size();
    entries.clear();
    queue.clear();
    repeats.clear();
    pos = 0;
  }
  ready.clear();
  if (!scan(s)) return false;
  upToDate = false;
  std::vector<Entry> out;
  Counts c;
  int more = 0;
  s.due.clear();  // only the new ones are wanted
  s.dueTotal = 0;
  choose(s, std::min<int>(SESSION_NEW, n), out, c, more);
  size_t added = 0;
  for (const auto& e : out) {
    bool held = false;
    for (const auto& x : entries) held |= x.index == e.index;
    if (held || entries.size() >= 2 * (SESSION_DUE + SESSION_NEW)) continue;
    entries.push_back(e);
    queue.push_back(static_cast<uint16_t>(entries.size() - 1));
    repeats.push_back(0);
    ++added;
  }
  hasUndo = false;
  return added > 0;
}

// ---- the card in hand ---------------------------------------------------------------------------------
bool Study::current(Card& card) {
  for (;;) {
    if (pos >= queue.size()) {
      if (moreDue > 0 && refill()) continue;
      moreDue = 0;
      return false;
    }
    Entry& r = entries[queue[pos]];
    std::string line;
    if (store.lineAt(CARDS, r.offset, line) && parseCard(line, card)) {
      if (!card.sentences.empty()) {
        // Show the next usable sentence each time the card comes round.
        const int n = static_cast<int>(card.sentences.size());
        int reviews = 0;
        if (!r.st.mem.isNew()) reviews = (r.st.mem.lastDay + r.st.mem.dueDay) % n;
        for (int k = 0; k < n; ++k) {
          const int idx = ((reviews + sentence + k) % n + n) % n;
          if (!(r.st.bad & (1u << (idx & 7)))) {
            sentence = ((idx - reviews) % n + n) % n;
            std::swap(card.sentences[0], card.sentences[static_cast<size_t>(idx)]);
            break;
          }
        }
      }
      return true;
    }
    ++pos;  // unreadable: skip it
  }
}

void Study::stepSentence(const int by) { sentence += by; }

Memory Study::currentMemory() const { return pos >= queue.size() ? Memory{} : entries[queue[pos]].st.mem; }

bool Study::currentSay(const bool deckSays) const {
  if (pos >= queue.size()) return false;
  const uint8_t flags = entries[queue[pos]].st.flags;
  return flags & ST_SAY ? true : flags & ST_UNSAY ? false : deckSays;
}

bool Study::currentIsYoung() const {
  if (pos >= queue.size()) return false;
  const Memory& m = entries[queue[pos]].st.mem;
  return m.isNew() || m.dueDay - m.lastDay < MATURE_DAYS;
}

void Study::log(const std::string& line) {
  store.append(LOG_FILE, line + "\n");
  ++logLine;
  dirty = true;
  upToDate = false;
}

bool Study::save(const Entry& e) {
  const int f = store.openFile(STATE_FILE, true);
  if (f < 0) return false;
  const bool ok = store.writeFile(f, STATE_HEAD + e.index * STATE_REC, &e.st, sizeof e.st);
  store.closeFile(f);
  return ok;
}

void Study::answer(const Rating rating) {
  if (pos >= queue.size()) return;
  const uint16_t slot = queue[pos];
  Entry& r = entries[slot];
  last = Step{slot, queue.size(), r.st, sum};
  hasUndo = true;
  const bool wasNew = r.st.mem.isNew();
  touch(r.st, logLine);
  apply(r.st, r.seeded, rating, today, logLine);
  log(std::to_string(today) + "," + hex(r.id) + "," + std::to_string(static_cast<int>(rating)));
  save(r);
  lastLogDay = today;
  if (repeats[pos] == 0) {  // a card counts once, however often it came back
    ++sum.cards;
    if (wasNew) {
      ++sum.started;
      ++startedToday;
    }
    switch (rating) {
      case Rating::Again: ++sum.again; break;
      case Rating::Hard: ++sum.hard; break;
      case Rating::Good: ++sum.good; break;
      case Rating::Easy: ++sum.easy; break;
    }
  }
  if (rating == Rating::Again && repeats[pos] < MAX_REPEATS) {
    const size_t at = std::min(queue.size(), pos + 1 + REQUEUE_AFTER);
    queue.insert(queue.begin() + static_cast<long>(at), slot);
    repeats.insert(repeats.begin() + static_cast<long>(at), static_cast<uint8_t>(repeats[pos] + 1));
  }
  ++pos;
  sentence = 0;
}

void Study::undo() {
  if (!hasUndo || pos == 0) return;
  --pos;
  if (queue.size() > last.queueSize) {  // take the re-queued copy back out
    const size_t at = std::min(queue.size() - 1, pos + 1 + REQUEUE_AFTER);
    queue.erase(queue.begin() + static_cast<long>(at));
    repeats.erase(repeats.begin() + static_cast<long>(at));
  }
  Entry& r = entries[last.slot];
  if (r.st.startedDay == today && last.before.mem.isNew() && startedToday > 0) --startedToday;
  const uint8_t flags = r.st.flags;
  r.st = last.before;
  r.st.flags = static_cast<uint8_t>((last.before.flags & (ST_SUSPENDED | ST_STARTED)) | (flags & (ST_TOUCHED | ST_RECENT | ST_SAY | ST_UNSAY)));
  touch(r.st, logLine);
  sum = last.sum;
  char buf[128];
  std::snprintf(buf, sizeof buf, "%d,%s,undo,%.9g,%.9g,%d,%d,%d,%d", static_cast<int>(today), hex(r.id).c_str(),
                static_cast<double>(r.st.mem.stability), static_cast<double>(r.st.mem.difficulty), static_cast<int>(r.st.mem.lastDay),
                static_cast<int>(r.st.mem.dueDay), static_cast<int>(r.st.againRecent), static_cast<int>(r.st.lastAgainDay));
  log(buf);
  save(r);
  hasUndo = false;
  sentence = 0;
}

void Study::mark(const Mark m) {
  if (pos >= queue.size()) return;
  Entry& r = entries[queue[pos]];
  const std::string head = std::to_string(today) + "," + hex(r.id) + ",";
  touch(r.st, logLine);
  if (m == Mark::BadSentence) {
    Card card;
    std::string line;
    int n = 1, reviews = 0;
    if (store.lineAt(CARDS, r.offset, line) && parseCard(line, card)) n = std::max<int>(1, static_cast<int>(card.sentences.size()));
    if (!r.st.mem.isNew()) reviews = (r.st.mem.lastDay + r.st.mem.dueDay) % n;
    const int idx = ((reviews + sentence) % n + n) % n;
    r.st.bad |= static_cast<uint8_t>(1u << (idx & 7));
    log(head + "bad," + std::to_string(idx));
    save(r);
    sentence = 0;
    bool left = false;
    for (int k = 0; k < n && k < 8; ++k) left |= !(r.st.bad & (1u << k));
    if (!left) ++pos;  // it was the last one: the card waits, unanswered, for the sync to give it new sentences
    return;  // otherwise the card stays, with its next sentence
  }
  if (m == Mark::Say || (m == Mark::Unsay && r.kind != Kind::Produce)) {  // the card stays: only its word is marked
    r.st.flags = static_cast<uint8_t>((r.st.flags & ~(ST_SAY | ST_UNSAY)) | (m == Mark::Say ? ST_SAY : ST_UNSAY));
    log(head + (m == Mark::Say ? "say" : "unsay"));
    save(r);
    return;
  }
  if (m == Mark::Unsay) {
    r.st.flags |= ST_SUSPENDED;
    log(head + "unsay");
  } else if (m == Mark::Suspend) {
    r.st.flags |= ST_SUSPENDED;
    log(head + "suspend");
  } else {
    r.st.mem = Memory{365.0f, 5.0f, today, today + 240 + static_cast<int32_t>(r.id % 241)};
    log(head + "known");
  }
  save(r);
  hasUndo = false;
  ++pos;
  sentence = 0;
}

// ---- figures ------------------------------------------------------------------------------------------
Summary Study::summary() {
  refresh();
  Summary s = sum;
  s.dueTomorrow = dueTomorrow;
  if (partial()) {
    s.leftElsewhere = all.reviews;
    s.newElsewhere = all.fresh;
  }
  return s;
}

Totals Study::totals() {
  refresh();
  return tot;
}

// The day by which the last new card counted in `p` is introduced, at today's pace; 0 when none is left.
// A card's place is among the cards that were new when the deck was written; those started since
// are no longer ahead of it.
int Study::lastNewDay(const PerSource& p) const {
  if (!p.remaining || cfg.dailyNew <= 0) return 0;
  const int ahead = std::max(1, static_cast<int>(p.lastOrder) - startedSince);
  return today + (ahead + cfg.dailyNew - 1) / cfg.dailyNew - 1;
}

std::vector<SourceStats> Study::sources() {
  refresh();
  std::vector<SourceStats> out;
  std::vector<size_t> order(srcs.size());
  for (size_t i = 0; i < order.size(); ++i) order[i] = i;
  std::stable_sort(order.begin(), order.end(), [&](const size_t a, const size_t b) { return srcs[a].priority < srcs[b].priority; });
  for (const size_t i : order) {
    const Source& s = srcs[i];
    const PerSource p = i < per.size() ? per[i] : PerSource{};
    SourceStats st;
    st.source = s;
    st.mask = i < 32 ? 1u << i : 0;
    st.started = p.started + s.startedBefore;
    st.newTotal = s.newTotal;
    st.readablePct = s.total ? static_cast<int>(100.0 * (s.fixed + p.expected) / s.total + 0.5) : 0;
    st.reviewsToday = p.reviewsToday;
    st.newToday = p.newToday;
    st.lastNewDay = lastNewDay(p);
    out.push_back(st);
  }
  return out;
}

std::vector<SourceStats> Study::groups(const Group by) {
  refresh();
  std::vector<SourceStats> out;
  for (size_t g = 0; g < groupDefs.size(); ++g) {
    const GroupDef& def = groupDefs[g];
    if (def.by != by) continue;
    const PerSource p = g < perGroup.size() ? perGroup[g] : PerSource{};
    SourceStats st;
    st.source.title = def.name;
    st.mask = def.mask;
    double total = 0, readable = 0, added = 0;
    int best = 3;
    for (size_t i = 0; i < srcs.size() && i < 32; ++i) {
      if (!(def.mask >> i & 1)) continue;
      const Source& s = srcs[i];
      total += s.total;
      readable += s.fixed + (i < per.size() ? per[i].expected : 0);
      added += s.addedPct * s.total;
      st.started += s.startedBefore;
      st.newTotal += s.newTotal;
      best = std::min(best, s.priority);
    }
    st.source.priority = best;
    st.source.total = static_cast<uint32_t>(total);
    st.source.addedPct = total > 0 ? static_cast<float>(added / total) : 0;
    st.readablePct = total > 0 ? static_cast<int>(100.0 * readable / total + 0.5) : 0;
    st.started += p.started;
    st.reviewsToday = p.reviewsToday;
    st.newToday = p.newToday;
    st.lastNewDay = lastNewDay(p);
    out.push_back(st);
  }
  return out;
}

uint64_t Study::digest() {
  uint64_t h = 0xcbf29ce484222325ULL;
  auto mix = [&h](const void* p, const size_t n) {
    for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const unsigned char*>(p)[i]) * 0x100000001b3ULL;
  };
  Reader index(store, INDEX_FILE, INDEX_HEAD), state(store, STATE_FILE, STATE_HEAD);
  int startedNow = 0;
  for (uint32_t i = 0; i < count && index.ok() && state.ok(); ++i) {
    Fixed fx;
    State st;
    if (!index.take(&fx, sizeof fx) || !state.take(&st, sizeof st)) break;
    if (st.startedDay == today && !(fx.flags & FX_SEEDED)) ++startedNow;
    const int32_t v[6] = {st.mem.lastDay, st.mem.dueDay, st.lastAgainDay, st.startedDay, st.againRecent | (st.bad << 8),
                          st.flags & ST_SUSPENDED ? 1 : 0};
    mix(&fx.id, sizeof fx.id);
    mix(&st.mem.stability, sizeof st.mem.stability);
    mix(&st.mem.difficulty, sizeof st.mem.difficulty);
    mix(v, sizeof v);
  }
  const int32_t tail[2] = {lastLogDay, startedNow};
  mix(tail, sizeof tail);
  return h;
}

// ---- when a session ends ------------------------------------------------------------------------------
void Study::checkpoint() {
  if (!dirty && fromState) return;
  Header h;
  h.writtenDay = cfg.writtenDay;
  h.cards = cfg.cards;
  h.logLines = cfg.logLines;
  h.count = count;
  h.logBytes = store.size(LOG_FILE);
  h.logLine = logLine;
  h.lastLogDay = lastLogDay;
  h.seenLines = seenLines;
  if (writeHeader(h)) dirty = false, fromState = true;
  writeLive();
}

// The reader's figures follow the reviews, not the last sync: how readable each source is now,
// which written forms are no longer new (their card was started here), and which readings no
// longer need furigana (their card became mature here, or was marked known). Only what changed
// since the sync is told: the deck's own files answer for the rest.
void Study::writeLive() {
  Scan s;
  s.live = true;
  s.newCap = std::min<size_t>(SESSION_NEW, static_cast<size_t>(std::max(0, cfg.dailyNew)) + NEW_MARGIN);
  ready.clear();
  all = Counts{};
  readyMore = 0;
  upToDate = false;
  if (!scan(s)) return;
  choose(s, std::min<int>(SESSION_NEW, std::max(0, cfg.dailyNew - startedToday)), ready, all, readyMore);
  for (const auto& e : ready) {
    if (!e.st.mem.isNew()) continue;
    for (size_t slot = 0; slot < per.size() && slot < 32; ++slot)
      if (e.sources >> slot & 1) ++per[slot].newToday;
    for (size_t g = 0; g < groupDefs.size(); ++g)
      if (e.sources & groupDefs[g].mask) ++perGroup[g].newToday;
  }
  upToDate = true;
  std::vector<uint64_t> started, mature;
  started.swap(s.started);
  mature.swap(s.mature);
  s = Scan{};
  std::sort(started.begin(), started.end());
  std::sort(mature.begin(), mature.end());
  std::string out;
  out.reserve(1024);
  out = "1\t" + std::to_string(cfg.writtenDay) + ":" + std::to_string(cfg.cards) + ":" + std::to_string(cfg.logLines) + "\n";
  for (const SourceStats& st : sources()) out += "B\t" + std::to_string(st.source.id) + "\t" + std::to_string(st.readablePct) + "\n";
  if (!started.empty() || !mature.empty()) {
    store.lines(FORMS_FILE, [&](uint32_t, const std::string& line) {
      const size_t tab = line.find('\t');
      if (tab == std::string::npos) return true;
      const uint64_t id = parseId(line.substr(0, tab));
      const bool isStarted = std::binary_search(started.begin(), started.end(), id), isMature = std::binary_search(mature.begin(), mature.end(), id);
      if (!isStarted && !isMature) return true;
      const auto c = split(line, '\t');
      if (c.size() < 3) return true;
      if (isStarted)
        for (const auto& form : split(c[1], '\x1f'))
          if (!form.empty()) out += "N\t" + form + "\n";
      if (isMature)
        for (auto key : split(c[2], '\x1f')) {
          const size_t sep = key.find('\x1e');
          if (sep == std::string::npos) continue;
          key[sep] = '\t';
          out += "K\t" + key + "\n";
        }
      return out.size() < MAX_LIVE_BYTES;
    });
  }
  store.write(LIVE_FILE, out);
}

}  // namespace sumitsubo
