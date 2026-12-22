#pragma once
// The grammar list of a source: the patterns of written and formal Japanese it uses, the most
// used first, each with a line of explanation and one or two of the source's own sentences. The
// desktop program writes one file a source, /sumitsubo/deck/grammar/<source id>.tsv, a pattern a
// line (see device.py). Nothing is kept in memory but the rows on the screen.
#include <string>
#include <vector>

#include "Store.h"

namespace sumitsubo {
struct GrammarRow {
  std::string shown;                   // the pattern, as 〜において / 〜における
  std::string reg;                     // written, formal, spoken, keigo or neutral
  std::string text;                    // what it means
  int count = 0;                       // times the source uses it
  std::vector<std::string> sentences;  // of the source, the pattern between \x01 and \x02 (parseSentence, without a source)
  std::string id;                      // the pattern's id, to ask for a card of it (decks from desktop 0.19.0; else empty)
  bool pinned = false;                 // it has a card
};

// A set phrase of talks, from /sumitsubo/deck/phrases.tsv: under a line for each job
// ("@", its name, what a "say it" card asks with), a line a phrase: id, the phrase, how often
// your sources use it, 1 when it is marked as one to say, a sentence of yours that uses it.
struct PhraseRow {
  std::string id, shown, job, prompt, sentence;
  int count = 0;
  bool said = false;
};
int phraseCount(Store& store);
std::vector<PhraseRow> phrasePage(Store& store, int first, int n);

// What your own grammar dictionaries say about a pattern, as plain text (decks from desktop
// 0.19.0, when you have such a dictionary): /sumitsubo/deck/grammar/e/<pattern id>.entry (from desktop 0.20.0;
// not .txt, which the Library of a reader before this change lists as a book).
std::string grammarEntryPath(const std::string& id);

std::string grammarPath(int source);
// How many patterns the source's list has; 0 when it has none or the deck is from before these lists.
int grammarCount(Store& store, int source);
// The rows `first` to `first + n - 1` of the list (fewer at its end).
std::vector<GrammarRow> grammarPage(Store& store, int source, int first, int n);
}  // namespace sumitsubo
