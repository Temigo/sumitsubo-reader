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
};

std::string grammarPath(int source);
// How many patterns the source's list has; 0 when it has none or the deck is from before these lists.
int grammarCount(Store& store, int source);
// The rows `first` to `first + n - 1` of the list (fewer at its end).
std::vector<GrammarRow> grammarPage(Store& store, int source, int first, int n);
}  // namespace sumitsubo
