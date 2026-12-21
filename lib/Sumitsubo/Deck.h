#pragma once
// The deck written by the desktop program (`sumitsubo deck`): see sumitsubo/device.py there.
// The two must change together; FORMAT is checked on load.
#include <cstdint>
#include <string>
#include <vector>

namespace sumitsubo {

constexpr int DECK_FORMAT = 3;  // 3: the index carries each card's present state and the order of new cards
constexpr const char* DECK_DIR = "/sumitsubo/deck";
// Every verdict and mark, appended in the order they happened. The desktop reads this file.
constexpr const char* LOG_FILE = "/sumitsubo/log/events.csv";
constexpr const char* INDEX_FILE = "/sumitsubo/deck/index.bin";  // a fixed record per card, to schedule from
constexpr const char* OCC_FILE = "/sumitsubo/deck/occ.bin";      // per card: its occurrences, a contrast card's members
constexpr const char* STATE_FILE = "/sumitsubo/log/state.bin";   // where every card stands: a fixed record per card, changed in place
// What the reviews since the last sync changed for the reader: written by Study, read by ReaderLink.
// First line "1 <tab> deck signature"; then "B <tab> source <tab> readable %", "N <tab> a written
// form that is no longer new", "K <tab> base <tab> reading" for furigana no longer needed.
constexpr const char* LIVE_FILE = "/sumitsubo/log/live.tsv";
constexpr const char* FORMS_FILE = "/sumitsubo/deck/forms.tsv";  // from the desktop: see device.py, write_reader_link
constexpr size_t MAX_LIVE_BYTES = 8 * 1024;  // the reader holds its lists in memory while a book is open

// Produce is the "say it" card: a sentence with the word left out and its meaning, asking for the word.
// The numbers are those of index.bin (device.py, KIND_CODE); a kind this reader does not know is Unknown.
// Grammar is a pattern you pinned on the desktop (〜ものの): shown in a sentence, explained on the back.
enum class Kind : uint8_t { Word, Kanji, Colloc, Contrast, Listen, Produce, Grammar, Unknown };
constexpr int KINDS = 7;  // the kinds that are counted

// A stretch of a sentence drawn one way: plain, the tested part, or a word with furigana.
struct Run {
  std::string text;
  std::string ruby;
  bool target = false;
};
struct Sentence {
  int source = 0;
  std::string place;
  std::vector<Run> runs;
  bool empty() const { return runs.empty(); }
};
struct Word {  // on a kanji card: a word that uses the reading
  std::string word, reading, gloss;
};
struct Member {  // on a contrast card
  std::string head, word, reading, gloss, role;
  Sentence sentence;
};
// One card's text, read from the deck when it is shown.
struct Card {
  Kind kind = Kind::Unknown;
  std::string id, head, reading, gloss, extra;
  // What the dictionary says about the head (decks from desktop 0.15.0; empty before).
  std::string wordClass, kinds;      // word, collocation, listening: "godan verb, transitive"; "four-character word"
  std::string ons, kuns;             // kanji: every reading it has, as KANJIDIC writes them (ドウ; おな.じ)
  int strokes = 0;                   // kanji
  std::string family;                // its word family, as "〜率: 透過率 吸収率" (decks from desktop 0.16.0)
  bool say = false;                  // the word is marked as one to say (the desktop made, or will make, a "say it" card)
  std::vector<Sentence> sentences;  // word, collocation, say it, grammar
  std::vector<Word> words;          // kanji
  std::vector<Member> members;      // contrast
  Sentence sentence;                // kanji: one sentence with its first word
};
struct Source {
  int id = 0;
  int priority = 2;
  std::string title;
  uint32_t total = 0;      // running words
  float fixed = 0;         // of those, expected readable from words with no card here
  float addedPct = 0;      // readable when the source was added
  int startedBefore = 0;   // new words already started when the deck was written
  int newTotal = 0;
  std::vector<std::string> tags;  // as on the desktop, e.g. "physics/remote sensing"
  std::string series;
};
struct Settings {
  int format = 0;
  int writtenDay = 0;
  int cards = 0;
  int logLines = 0;        // lines of this device's log the desktop had read when it wrote the deck
  int dailyNew = 15;
  int moreCount = 5;
  std::string moreNew = "once";  // never, once, free
  std::string contrastWhen = "mixup";
  double retention = 0.9;
};

std::vector<std::string> split(const std::string& s, char sep);
Sentence parseSentence(const std::string& packed, bool withSource);
Kind kindOf(const std::string& code);
bool parseCard(const std::string& line, Card& out);
uint64_t parseId(const std::string& hex);
// What a "say it" card asks with: the first two senses of a meaning, three wordings of each
// ("proofreading; correction of press / calibration"). As say.prompt on the desktop.
std::string sayPrompt(const std::string& gloss);
// The first character of a reading: the hint a "say it" card can give.
std::string firstChar(const std::string& s);

}  // namespace sumitsubo
