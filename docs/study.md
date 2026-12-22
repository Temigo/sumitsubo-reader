# Study

Study reviews the cards the [Sumitsubo desktop program](https://github.com/OWNER/sumitsubo) makes
from your own Japanese material. This page covers the device side: setting up, reviewing, and what
changes in the reader. Everything else about the device is in Matcha's [User Guide](../USER_GUIDE.md).

- [Setting up](#setting-up)
- [A session](#a-session)
- [Buttons](#buttons)
- [The cards](#the-cards)
- [Options](#options)
- [In the reader](#in-the-reader)
- [Syncing](#syncing)
- [Trying it without a device](#trying-it-without-a-device)
- [If something is wrong](#if-something-is-wrong)

## Setting up

1. Install the desktop program and add at least one source.
2. Flash this firmware (see the [README](../README.md#getting-started)).
3. With the SD card in a card reader, run `sumitsubo card-setup /path/to/card` once. It puts
   Matcha's Japanese dictionary and fonts on the card (225 MB) and writes your deck.
4. Put the card in the device and open **Study** on the Home screen. In the Today layout it is
   the card at the top; in the Cover Grid layout it is the last tab.

The first time, Study may ask you to confirm the date. Reviews are scheduled by day, and the
device only knows the date after it has been on Wi-Fi once.

## The Today home

<p align="center">
  <img src="images/sumitsubo/home-today.png" width="230" alt="Home: the day's cards, the book being read, four tiles">
</p>

A new card starts on this Home layout; on a reader set up before it, choose **Today** under
*Settings, Display, UI Theme*. It shows three things:

- **Today's cards**: how many are due and new, about how long they will take at your own pace,
  what kinds they are, and how many days in a row you have studied. Confirm opens Study.
- **The book you are reading**: its cover, the chapter you are in, how far you are, and how much
  of it you can read as of the last sync. Confirm opens it where you stopped.
- **Library, Dictionary, Insights, Settings.** Browse Files and File Transfer are under
  *Settings, Connectivity*.

Left and Right (or the side buttons) move from one to the next; on a touch reader, tap.

The numbers are the ones Study counted the last time it was open. On a later day they are worked
out from those: the reviews that have fallen due since, and a day's new cards. Then the row under
the number shows *due* and *new* in place of the kinds, until Study is opened. After a week
without Study, or before its first session, the card says *Study* and no number.

## A session

<p align="center">
  <img src="images/sumitsubo/study-today.png" width="230" alt="Today: reviews due and new cards">
  <img src="images/sumitsubo/study-sources.png" width="230" alt="Sources">
</p>

**Today** shows how many reviews are due and how many new cards today holds. Start from there, or
open **Sources** to see each source (how readable it is now, how many of its new words you have
started) and study one source only.

Beside the list of sources there are two more pages, reached with **Left** and **Right**: **By
tag** and **By series**. Each row takes together the sources that carry a tag, or belong to a
series, as set in the desktop program: how readable they are as a whole, and today's cards. A
source with several tags is in each of them. **Confirm** studies the whole group.

New cards come in the order the desktop program gives them: first the words that the sources
marked First need, the most frequent in those sources first, then the other sources in turn, a
card from each at a time. The number per day and the retention you aim for are set there too
(Reader, Study settings).

A card shows its front; you recall the answer; you show it and say how it went. A card you
answered Again comes back later in the same session, twice at most. When the queue is empty,
**Done** offers more new cards or, if you studied one source, the rest.

Leave at any time. What you did is saved after every answer.

## Buttons

| Screen | Buttons |
| --- | --- |
| Today | **Confirm** or **Right**: start. **Left**: Sources. **Side Down**: the phrases to say. Hold **Confirm**: Options. **Back**: Home |
| Card, front | **Confirm**, **Left** or **Right**: show the answer. **Side Up / Down**: another sentence. On a "say it" card **Left** first gives a hint: the kana the answer starts with |
| Card, answer | **Right**: Good. **Left**: Again. **Side Up**: Easy. **Side Down**: Hard. **Confirm**: all senses, when the definition did not fit |
| Card, either side | **Back**: take back the last answer, or leave when there is none to take back. Hold **Back**: bad sentence. Hold **Confirm**: card menu. Hold **Side Down**: hide or show the button hints |
| All senses | **Right** or **Side Down**: more. **Left** or **Side Up**: back to the first. **Confirm** or **Back**: the card |
| Sources | **Side Up / Down**: move. **Confirm**: study that source, tag or series. Hold **Confirm**: the source's grammar list. **Left / Right**: Sources, By tag, By series. **Back**: Today |
| Grammar list | **Side Up / Down**: move. **Confirm**: open the pattern. **Left / Right**: page. **Back**: Sources |
| A pattern | **Left**: make a card of it, or remove the card. **Right**: what your grammar dictionaries say, when the desktop sent it. **Side Up / Down**: previous, next. **Confirm** or **Back**: the list |
| Phrases | **Side Up / Down**: move. **Confirm**: tick or untick. **Left / Right**: page. **Back**: Today |
| Done | **Right**: more new cards, or carry on into the other sources. **Left**: Sources. **Confirm** or **Back**: Home |
| Options | **Side Up / Down**: move. **Confirm**: change. **Back**: Today |

Right is Good because it is the way you turn a page forward.

**Tilt.** With tilt page turn on in Matcha's Settings, a flick answers a card: the flick that
turns a page forward is Good, back is Again, up Easy, down Hard. Switch it off in Options if you
would rather not.

**Bad sentence** (hold Back). The sentence on the card is no good: cut off, misread, or just
unhelpful. The card comes straight back with its next sentence. If it has no other, it steps
aside for today, and the next sync finds it a new one or retires the card.

**Card menu** (hold Confirm): bad sentence, suspend this card, I know this well, leave Study.

### On a reader with a touch screen

The Seeed Sticky has three buttons (Confirm, and the two page buttons, which are Side Up and Side
Down here), so the rest is touch:

- **The labels along the foot are the buttons.** Tap **Again**, **Good**, **Sources**, **Leave**.
  The hints above them work the same way: tap **Easy**, **Hard** or **bad sentence**.
- **Tap a card** to show its answer. On a "say it" card, tap **Hint** for the kana it starts with.
- **Menu** and **Options** are a tap, since Confirm is also the power button there and cannot be held.
- **Back** is also a swipe in from the left edge.
- In lists, tap a row. In the Dictionary, tap the kana keys, a word, a part or a kanji directly.

## The cards

The answer shows the word large, with its reading smaller beside it; a word written in kana has no
reading beside it, since that would only repeat it. Under it stand its class (noun, godan verb...)
and, in a frame, whether it is a four-character word, a proverb or an idiom. A kanji card lists
every reading of the kanji, on then kun, with the one the card asks for in bold and framed, and
its number of strokes. (Class, kinds, readings and strokes need a deck from desktop 0.15.0 or
later, after `sumitsubo setup` has been run once more there.)

<p align="center">
  <img src="images/sumitsubo/card-word-front.png" width="230" alt="Word card, front">
  <img src="images/sumitsubo/card-word-answer.png" width="230" alt="Word card, answer">
  <img src="images/sumitsubo/card-kanji-answer.png" width="230" alt="Kanji card, answer">
</p>

| Card | Front | Answer |
| --- | --- | --- |
| **Word** | A sentence from your source, the word marked, furigana on the other words you have not learned | Reading and meaning |
| **Kanji** | A word that uses the kanji, shown large with the kanji marked, and a sentence | That reading of the kanji, and the words of yours that use it |
| **Collocation** | A sentence with the verb left blank | The verb that goes with that noun |
| **Contrast** | Two or three items you could mix up: look-alike kanji, same-sounding words, plain and honorific forms | Each one's reading and meaning |
| **Say it** | A sentence with the word or phrase left out, and its meaning or its job in a frame | The word or phrase, to be said aloud before you turn the card; others that would also answer are listed |
| **Grammar** | A sentence with a pattern marked, for a pattern you pinned on the desktop | The pattern, its register, and what it means |

A word with several sentences shows a different one each time it comes round; Side Up / Down
steps through them. The line under the sentence says which source it is from and where.

Listening cards need sound and are not shown on devices without it.

### Words you need to say

Reading a word and saying it are learned apart. For the words you need to say, in a talk for
instance, there is a second card that asks the other way round: it shows a sentence with the word
left out and the meaning, and you say the Japanese aloud, then turn the card and judge yourself.

<p align="center">
  <img src="images/sumitsubo/card-say-front.png" width="230" alt="Say it card, front, with the hint">
  <img src="images/sumitsubo/card-say-answer.png" width="230" alt="Say it card, answer">
</p>

- **To ask for one**, open the menu on a word card (hold **Confirm**) and choose **I need to say
  this**. The card arrives with the next sync, once the word's reading card is under way. Words
  can also be marked in the desktop program, which marks every word of a talk you will give.
- **To let one go**, choose **No need to say this** in the menu of the "say it" card, or of the
  word card.
- A "say it" card is left for another day when its word's reading card is due: that card would
  show the answer.
- The desktop holds these cards back so that only so many are being learned at one time.

A set phrase of talks can be asked the same way. The frame then holds the job the phrase does
("Say what remains to be done."), and any phrase that does the job is a right answer; the back
lists the others. Phrases are marked in the desktop program, under *Phrases*.

<p align="center">
  <img src="images/sumitsubo/card-phrase-front.png" width="230" alt="Say it card for a set phrase">
</p>

**The phrases to say.** From *Today*, **Side Down** (on a touch reader, tap *Side Down: phrases
to say* at the foot) lists the set phrases of talks under the job each does, with how often your
sources use each. **Confirm** ticks the one you need (tap its row twice on a touch reader); its
Say it card arrives with the next sync. The line at the top is what the card will ask.

<p align="center">
  <img src="images/sumitsubo/phrase-list.png" width="230" alt="The phrases of talks, two ticked">
</p>

### Grammar

**The grammar list of a source.** On the *Sources* page, hold **Confirm** on a source (on a touch
reader, tap *Hold Confirm: its grammar* at the foot). The list gives the patterns of written and
formal Japanese the source uses, the most used first, with how often and a line on what each
means. **Confirm** opens one in full, with sentences of the source that use it.

On a pattern, **Left** makes a card of it (*Make a card*; a small *card* box then marks it in the
list) or takes the card away again. The card itself arrives with the next sync, when the desktop
program reads what you asked for. **Right** (*Dictionary*) opens what your own grammar
dictionaries say about the pattern, a page at a time; the button is there when you have loaded a
dictionary on the desktop and it has an entry for the pattern.

<p align="center">
  <img src="images/sumitsubo/grammar-list.png" width="230" alt="The grammar list of a source">
  <img src="images/sumitsubo/grammar-entry.png" width="230" alt="One pattern, with a sentence of the source">
</p>

**Grammar cards.** A pattern you made a card of, here or in the desktop program (the source's
*Grammar* tab, *Make a card*), is reviewed like any other card: a sentence of yours with the pattern marked on the
front, the pattern and its explanation on the back.

<p align="center">
  <img src="images/sumitsubo/card-grammar-answer.png" width="230" alt="Grammar card, answer">
</p>

The lists and these cards need a deck from desktop 0.17.0 or later.

### Word families

When a word is built on a block that other words of yours share, the answer names the block and
the others: under 検出器, "〜器: 体温器 保育器 中継器". New words of one family are introduced close
together. (Families and "say it" cards need a deck from desktop 0.16.0 or later. An older reader
shows such a deck as before, without them.)

## Options

Hold Confirm on Today.

<p align="center"><img src="images/sumitsubo/study-options.png" width="230" alt="Options"></p>

| Option | What it does |
| --- | --- |
| Button hints on cards | The two lines of hints at the foot of a card. Also switched by holding Side Down on a card |
| Books: mark new words | In books the desktop program sent, a thin line by each word that is still new to you |
| Books: furigana only where needed | Furigana is left off words you know well |
| Tilt to answer a card | See Tilt above |
| Cards: smooth letters | Grey at the edges of letters, as in books. Each card takes one more pass of the screen; switch it off if cards feel slow or leave traces |
| Cards: the tested word | How the word stands out in its sentence: a grey ground, a box, or a heavy underline |

## In the reader

For books the desktop program sent to the device:

- The reader menu's first line starts with **Readable: 86%**: the share of the book's words you
  can expect to read today.
- With **Books: mark new words** on, words you have not started yet have a thin line beside them
  (vertical text) or under them (horizontal text).

For any Japanese book:

- With **Books: furigana only where needed** on, furigana disappears from words you know well.
- In word lookup, a word that already has a card shows **In Study** where Save was. Any other
  word is saved as in Matcha, and becomes a card at the next sync, ahead of all other new cards.

Readable, the marks and the furigana follow the reviews you do, without waiting for a sync.
"In Study" goes by the last sync. The word lists the reader uses are compact and can be wrong
about one word in a few thousand.

## The Dictionary

<img src="images/sumitsubo/dictionary.png" width="230" alt="The Dictionary: kana keys and the words that match">

**Dictionary**, on the Home screen under Study, looks a word up with no book open: for a word met
on paper. Type its reading on the kana keys and the words that begin so are listed below, common
ones first. Open one to see its entry, in the same panel as a lookup in a book.

| | |
|---|---|
| The keys | **Left / Right** and **Side Up / Down**: move. **Confirm**: type. **Back**: delete; with nothing typed, Home |
| ゛゜ and 小 | change the last kana: か to が, は to ば to ぱ; つ to っ, や to ゃ |
| The words | **Side Down** from the last row of keys goes into them. **Confirm** or **Right**: open. **Back**: the keys |
| In an entry | **Confirm**: save the word. **Back**: close |
| List | the word list a saved word goes to: one of yours, or a new one |

A saved word goes to a **word list**: "Looked up" unless you choose another, for example one per
paper book. Lists are made here (List, A new list) or in the desktop program (Add a source). At
the next sync each list becomes a source of its own, and its words get cards ahead of other new
cards. A card made this way has no sentence: the word stands alone.

With nothing typed, the words you opened last are listed.

### A kanji you cannot read

<img src="images/sumitsubo/parts.png" width="230" alt="Parts: the parts chosen and the kanji that have them">

<img src="images/sumitsubo/kanji.png" width="230" alt="A kanji: its readings, meanings and the words written with it">

**Parts**, on the last row of keys, finds a kanji from what you can see in it. Choose the parts
you recognise, fewest strokes first in the grid; the kanji that have all of them are listed
underneath, common ones first. Pick the kanji to see it: its on and kun readings, its meanings,
its JLPT level and school year, and under them the words written with it. **Left** saves the kanji
itself to the word list; a word is opened and saved as above.

| | |
|---|---|
| The parts | **Left / Right** and **Side Up / Down**: move. **Confirm**: choose, or let go. **Back**: undo the last one; with none chosen, the kana keys |
| The kanji found | **Side Down** from the last row of parts, or **hold Confirm**, goes into them. **Confirm**: its words. **Back**: the parts |
| The kanji and its words | **Left**: save the kanji. **Confirm** or **Right**: open a word. **Back**: the kanji found |

A part is a shape, not always the dictionary's radical: 化 has ⺅ and 匕. The 6,355 kanji of the
JIS X 0208 standard are covered.

## Syncing

On the computer, with the card in a card reader:

```bash
sumitsubo sync /path/to/card
```

or over Wi-Fi: open **File Transfer** on the device, join your network, then

```bash
sumitsubo sync                          # looks for http://sumitsubo.local
sumitsubo sync http://192.168.1.23      # or the address the device shows
```

**Two readers on one network.** A deck written from a named profile of the desktop program
(`sumitsubo --profile anna sync ...`) gives the reader that name: it answers at
`http://sumitsubo-anna.local`, and `sumitsubo --profile anna sync` looks for it there. The name
takes effect the next time File Transfer is opened after a sync. A reader will not accept
another profile's sync by accident: the desktop program refuses, and says whose reader it is.

The desktop program's Reader page has a Sync button that does the same.

A sync takes in your reviews, bad-sentence marks, suspensions and saved words, then sends the
deck and any books marked for the reader. Sync as often or as rarely as you like; the only cost
of waiting is that new sources and replaced sentences arrive later.

## Trying it without a device

Matcha's [simulator](https://github.com/eszter007/crosspoint-simulator-ios) builds this firmware
for a desktop window (Linux or macOS; it needs SDL2, curl and OpenSSL development files).

```bash
git clone https://github.com/eszter007/crosspoint-simulator-ios.git simulator
cd simulator
git apply /path/to/sumitsubo-reader/test/sumitsubo/simulator-tilt.patch
cmake -S ios -B build-x3 -DCROSSPOINT_FIRMWARE_ROOT=/absolute/path/to/sumitsubo-reader -DSIMULATOR_DEVICE=x3
cmake --build build-x3 -j
mkdir -p ~/sumitsubo-card && sumitsubo card-setup ~/sumitsubo-card
CROSSPOINT_SIM_SD=~/sumitsubo-card build-x3/crosspoint_simulator
```

Keys: Return is Confirm, Esc is Back, the arrow keys are Left / Right and the side buttons, P is
Power. Sync with the folder (`sumitsubo sync ~/sumitsubo-card`) or, with the simulator on File
Transfer, with `sumitsubo sync http://127.0.0.1:8080`.

## If something is wrong

- **The Dictionary says there is no word index.** It is written by the desktop program (0.11.0 or
  later) at the next sync: about 15 MB, once.
- **A kanji shows "No kanji details on the card yet".** Sync with the desktop program 0.13.0 or later.
- **Parts says there are no kanji parts on the card.** On the desktop (0.12.0 or later) run
  `sumitsubo setup` once more, then sync.
- **"No deck on the card."** Run `sumitsubo card-setup` or `sumitsubo sync` with the card in the computer.
- **"This deck is from an older desktop program."** Update the desktop program (0.10.0 or later), then sync again.
- **"Reading your deck..." stays for a while.** After a sync the device prepares its own record of
  where each card stands; with a deck of ten thousand cards this takes some seconds, once.
- **Kanji show as boxes.** The fonts are missing from the card: run `sumitsubo card-setup` again.
- **Everything is due at once, or nothing is.** The device's date is wrong. Join Wi-Fi once from
  File Transfer so it can set its clock, then reopen Study.
- **The large word on a kanji card looks ragged.** The desktop program found no Japanese font to
  draw it with. Install Noto Serif CJK JP on the computer and sync again.
- **Cards are slow or leave grey traces.** Switch off "Cards: smooth letters" in Options.
- **A sentence is garbage.** Hold Back on the card. The desktop program also filters these when it
  reads a source; see its README.
