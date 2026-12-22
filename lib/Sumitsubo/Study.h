#pragma once
// A study session: what is due, in what order, what a verdict does, and the log it leaves.
// Nothing here knows about the screen or the hardware; see Store.h for the one thing it needs.
//
// Memory does not grow with the deck. A reader has about 100 KB free, and a deck of 12,000 cards
// would need several times that for even a small record per card. So:
//   - what the desktop knows of each card is index.bin and occ.bin, read a block at a time;
//   - where each card stands is state.bin on the card, one fixed record per card, changed in
//     place after every verdict;
//   - memory holds the cards of the session in hand (at most SESSION_DUE + SESSION_NEW) and a few
//     totals. A day with more reviews than that is studied in several batches, one after another.
// The log stays the truth: state.bin is rebuilt from the deck's starting states and the log
// whenever it does not fit the deck, and a power cut loses at most the card on screen.
#include <cstdint>
#include <string>
#include <vector>

#include "Deck.h"
#include "Fsrs.h"
#include "Store.h"

namespace sumitsubo {

constexpr int ALL_SOURCES = 0;
constexpr int MATURE_DAYS = 21;

struct Counts {
  int reviews = 0;  // due today
  int fresh = 0;    // new cards that would be introduced today
  int byKind[KINDS] = {};  // reviews, by Kind
  int freshByKind[KINDS] = {};  // the new cards, by Kind
};
// What the coming days hold if nothing is studied meanwhile: for the Home screen, which shows the
// day's cards without reading the deck (see Home.h).
constexpr int AHEAD_DAYS = 6;
struct Ahead {
  int later[AHEAD_DAYS] = {};  // reviews that fall due 1, 2, ... days from today
  int newWaiting = 0;          // new cards beyond the ones counted for today
};
struct Summary {
  int cards = 0, again = 0, hard = 0, good = 0, easy = 0, started = 0;
  int dueTomorrow = 0;
  int leftElsewhere = 0, newElsewhere = 0;  // after a one-source session
};
struct SourceStats {
  Source source;       // for a group: its name as the title, id 0
  uint32_t mask = 0;   // for a group: its sources, a bit each in the order of sources.tsv
  int readablePct = 0;
  int started = 0, newTotal = 0;
  int reviewsToday = 0, newToday = 0;
  int lastNewDay = 0;  // day by which its last new word is introduced; 0 = all started
};
struct Totals {
  int mature = 0, young = 0, fresh = 0;  // word cards
};

constexpr size_t SESSION_DUE = 64;  // reviews held at once; more are fetched when these are done
constexpr size_t SESSION_NEW = 32;  // new cards held at once, and so the most new cards in one batch

class Study {
 public:
  explicit Study(Store& store) : store(store) {}

  // Reads the deck and brings state.bin up to the log. False with `error` set when there is no usable deck.
  bool load(int32_t today);
  const std::string& error() const { return err; }
  const Settings& settings() const { return cfg; }
  int32_t day() const { return today; }
  int32_t lastReviewDay() const { return lastLogDay; }
  size_t size() const { return count; }
  std::string sourceTitle(int source) const;  // from memory: safe to ask while drawing

  // These go through the deck once when something has changed since they were last asked.
  Counts counts(int source = ALL_SOURCES);
  std::vector<SourceStats> sources();
  // The same figures for sources taken together: one row per tag, or per series. A source with
  // several tags is in each of them. Only the first 32 sources of the deck can be in a group.
  enum class Group { Tag, Series };
  std::vector<SourceStats> groups(Group by);
  Totals totals();
  Ahead ahead();

  // A session over everything, or over the cards whose word occurs in one source.
  void start(int source = ALL_SOURCES);
  void startGroup(uint32_t mask);  // the cards whose word occurs in any of these sources
  bool partial() const { return filter != ALL_SOURCES || filterMask != 0; }  // the session is not over everything
  bool finished() const { return pos >= queue.size() && moreDue == 0; }
  int position() const { return static_cast<int>(doneBefore + pos) + 1; }
  int length() const { return static_cast<int>(doneBefore + queue.size()) + moreDue; }
  int sessionSource() const { return filter; }
  // The card to show now; its text is read from the deck. sentenceStep moves through its sentences.
  bool current(Card& card);
  int sentenceIndex() const { return sentence; }
  void stepSentence(int by);
  Memory currentMemory() const;
  bool currentIsYoung() const;  // new or not yet mature: the collocation hint is shown

  void answer(Rating rating);
  bool canUndo() const { return hasUndo; }
  void undo();
  // Say and Unsay: the word of this card is one you need to say, or no longer is. The desktop makes
  // its "say it" card at the next sync, or takes it away. On a "say it" card Unsay puts the card aside at once.
  enum class Mark { Suspend, Known, BadSentence, Say, Unsay };
  void mark(Mark m);
  // Is the current card's word marked as one to say? `deckSays` is what the deck has (Card::say);
  // a mark made here since the last sync outranks it.
  bool currentSay(bool deckSays) const;
  bool addNew(int n);  // "more new cards" after the session; false when there are none
  // Notes how far into the log state.bin is, and tells the reader what the reviews changed.
  // Called when a session ends and when Study is left.
  void checkpoint();
  bool resumed() const { return fromState; }  // the last load() found a state.bin that fitted the deck
  uint64_t digest();  // one number for the state of every card: equal after any two routes to the same state

  Summary summary();

 private:
  // One card in index.bin, as the desktop wrote it (sumitsubo/device.py, write_index). Little-endian.
  struct Fixed {
    uint64_t id = 0;
    uint32_t offset = 0;  // of its line in cards.tsv
    int32_t item = 0;
    Memory seed;  // where the card stands after the lines of the log the deck answers for
    uint16_t rank = 0, firstSource = 0;
    uint8_t kind = 0, flags = 0, occCount = 0, memberCount = 0;
    int32_t lastAgainDay = 0, startedDay = 0;
    uint32_t order = 0;  // its place among the new cards, from 1; 0 = not new when the deck was written
    uint8_t againRecent = 0, spare[3] = {0, 0, 0};
  };
  // One card in state.bin.
  struct State {
    Memory mem;
    int32_t lastAgainDay = 0;
    int32_t startedDay = 0;  // first review on this device; 0 = not started here
    uint32_t applied = 0;    // one more than the last line of the log this record includes
    uint8_t againRecent = 0, bad = 0, flags = 0, pad = 0;  // bad: bit per unusable sentence
  };
  // A card of the session in hand.
  struct Entry {
    uint64_t id = 0;
    uint32_t index = 0, offset = 0;
    int32_t item = 0;
    uint32_t sources = 0;  // bit per source it occurs in, in the order of sources.tsv (the first 32)
    uint32_t order = 0;    // among the new cards
    Kind kind = Kind::Unknown;
    bool seeded = false, first = false;
    State st;
  };
  struct Step {  // what answer() changed, for undo
    size_t slot = 0, queueSize = 0;
    State before;
    Summary sum;
  };
  struct PerSource {
    int started = 0, remaining = 0, reviewsToday = 0, newToday = 0;
    uint32_t lastOrder = 0;  // the place of its last new card
    double expected = 0;
  };
  struct GroupDef {
    Group by;
    std::string name;
    uint32_t mask = 0;
  };
  struct Scan;
  struct Header;

  Store& store;
  Settings cfg;
  std::vector<Source> srcs;
  uint32_t count = 0, maxItem = 0, stateLines = 0;
  int32_t seenLines = 0;  // lines of this log the deck already answers for (see load)

  std::vector<Entry> entries;   // the cards of the session in hand
  std::vector<uint16_t> queue;  // places in `entries`, in the order they are shown; a missed card appears again
  std::vector<uint8_t> repeats; // per queue slot: times this card was re-queued
  size_t pos = 0, doneBefore = 0;
  int moreDue = 0;  // reviews due beyond the ones held
  int32_t today = 0, lastLogDay = 0;
  int filter = ALL_SOURCES, sentence = 0, startedToday = 0, startedSince = 0;
  uint32_t filterMask = 0;
  std::vector<GroupDef> groupDefs;
  std::vector<PerSource> perGroup;
  Summary sum;
  Step last;
  bool hasUndo = false, fromState = false, dirty = false;
  uint32_t logLine = 0;  // lines in the log
  std::string err;

  // What the last pass over the whole deck found; `upToDate` says it still holds.
  bool upToDate = false;
  Counts all;
  Ahead next;
  Totals tot;
  int dueTomorrow = 0;
  std::vector<PerSource> per;
  std::vector<Entry> ready;  // today's cards over all sources, kept for start()
  int readyMore = 0;

  bool readHeader(Header& h);
  bool writeHeader(const Header& h);
  bool rebuild();
  bool replayTail();
  bool scan(Scan& s);
  void choose(Scan& s, int newLimit, std::vector<Entry>& out, Counts& c, int& more);
  void refresh();
  bool refill();
  void take(std::vector<Entry>& chosen, int more);
  void session(Scan& s) const;
  void begin();
  int lastNewDay(const PerSource& p) const;
  bool save(const Entry& e);
  int slotOf(int source) const;
  int priorityOf(int source) const;
  void apply(State& st, bool seeded, Rating rating, int32_t day, uint32_t line);
  void event(State& st, const Fixed& fx, const std::vector<std::string>& c, uint32_t line);
  void touch(State& st, uint32_t line);
  void writeLive();
  void log(const std::string& line);
};

}  // namespace sumitsubo
