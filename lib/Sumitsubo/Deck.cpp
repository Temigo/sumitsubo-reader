#include "Deck.h"

#include <cstdlib>

namespace sumitsubo {

std::vector<std::string> split(const std::string& s, const char sep) {
  std::vector<std::string> out;
  size_t start = 0;
  for (;;) {
    const size_t end = s.find(sep, start);
    out.emplace_back(s.substr(start, end == std::string::npos ? std::string::npos : end - start));
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return out;
}

uint64_t parseId(const std::string& hex) { return std::strtoull(hex.c_str(), nullptr, 16); }

Kind kindOf(const std::string& c) {
  if (c == "W") return Kind::Word;
  if (c == "K") return Kind::Kanji;
  if (c == "C") return Kind::Colloc;
  if (c == "X") return Kind::Contrast;
  if (c == "L") return Kind::Listen;
  if (c == "P") return Kind::Produce;
  if (c == "G") return Kind::Grammar;
  return Kind::Unknown;
}

// \x01 tested \x02, \x03 base \x04 reading \x05 (see device.py on the desktop).
static void parseRuns(const std::string& text, std::vector<Run>& runs) {
  Run cur;
  bool target = false;
  auto flush = [&] {
    if (!cur.text.empty()) runs.push_back(cur);
    cur = Run{};
    cur.target = target;
  };
  for (size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (c == '\x01' || c == '\x02') {
      flush();
      target = c == '\x01';
      cur.target = target;
    } else if (c == '\x03') {
      flush();
      const size_t mid = text.find('\x04', i), end = text.find('\x05', i);
      if (mid == std::string::npos || end == std::string::npos || mid > end) continue;
      Run r;
      r.text = text.substr(i + 1, mid - i - 1);
      r.ruby = text.substr(mid + 1, end - mid - 1);
      r.target = target;
      runs.push_back(r);
      i = end;
    } else if (static_cast<unsigned char>(c) >= 0x20) {
      cur.text += c;
    }
  }
  flush();
}

Sentence parseSentence(const std::string& packed, const bool withSource) {
  Sentence s;
  if (packed.empty()) return s;
  std::string text = packed;
  if (withSource) {
    const size_t a = packed.find('~'), b = a == std::string::npos ? a : packed.find('~', a + 1);
    if (b == std::string::npos) return s;
    s.source = std::atoi(packed.substr(0, a).c_str());
    s.place = packed.substr(a + 1, b - a - 1);
    text = packed.substr(b + 1);
  }
  parseRuns(text, s.runs);
  return s;
}

std::string sayPrompt(const std::string& gloss) {
  std::string out;
  size_t start = 0;
  for (int sense = 0; sense < 2 && start <= gloss.size(); ++sense) {
    const size_t bar = gloss.find(" | ", start);
    const std::string one = gloss.substr(start, bar == std::string::npos ? std::string::npos : bar - start);
    std::string kept;
    size_t at = 0;
    for (int n = 0; n < 3 && at <= one.size(); ++n) {
      const size_t semi = one.find(';', at);
      std::string term = one.substr(at, semi == std::string::npos ? std::string::npos : semi - at);
      const size_t a = term.find_first_not_of(' '), b = term.find_last_not_of(' ');
      if (a != std::string::npos) {
        if (!kept.empty()) kept += "; ";
        kept += term.substr(a, b - a + 1);
      }
      if (semi == std::string::npos) break;
      at = semi + 1;
    }
    if (!kept.empty()) {
      if (!out.empty()) out += " / ";
      out += kept;
    }
    if (bar == std::string::npos) break;
    start = bar + 3;
  }
  return out;
}

std::string firstChar(const std::string& s) {
  if (s.empty()) return s;
  const auto c = static_cast<unsigned char>(s[0]);
  const size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
  return s.substr(0, n);
}

bool parseCard(const std::string& line, Card& out) {
  const auto col = split(line, '\t');
  if (col.size() < 12) return false;
  out = Card{};
  out.id = col[0];
  out.kind = kindOf(col[1]);
  out.head = col[7];
  out.reading = col[8];
  out.gloss = col[10];
  out.extra = col[11];
  const auto about = col.size() > 13 && !col[13].empty() ? split(col[13], '\x1f') : std::vector<std::string>{};
  auto part = [&](const size_t i) { return i < about.size() ? about[i] : std::string(); };
  if (out.kind == Kind::Kanji) {
    out.ons = part(0);
    out.kuns = part(1);
    out.strokes = std::atoi(part(2).c_str());
    out.family = part(3);
  } else {
    out.wordClass = part(0);
    out.kinds = part(1);
    out.family = part(2);
  }
  out.say = col.size() > 12 && col[12].find('s') != std::string::npos;
  const auto items = col[9].empty() ? std::vector<std::string>{} : split(col[9], '\x1f');
  switch (out.kind) {
    case Kind::Word:
    case Kind::Colloc:
    case Kind::Listen:
    case Kind::Produce:
    case Kind::Grammar:
      for (const auto& it : items) {
        Sentence s = parseSentence(it, true);
        if (!s.empty()) out.sentences.push_back(std::move(s));
      }
      break;
    case Kind::Kanji:
      for (const auto& it : items) {
        const auto f = split(it, '~');
        if (f.size() >= 3) out.words.push_back({f[0], f[1], f[2]});
      }
      out.sentence = parseSentence(col[11], true);
      out.extra.clear();
      break;
    case Kind::Contrast:
      for (const auto& it : items) {
        const auto f = split(it, '~');
        if (f.size() < 5) continue;
        Member m{f[0], f[1], f[2], f[3], f[4], {}};
        if (f.size() >= 6) m.sentence = parseSentence(f[5], false);
        out.members.push_back(std::move(m));
      }
      break;
    default:
      return false;
  }
  return true;
}

}  // namespace sumitsubo
