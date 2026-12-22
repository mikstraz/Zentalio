#pragma once

#include <cstdint>
#include <string>

struct RecentBook;

// Cover thumbs for the cover views, cached beside each book's other cache files.
namespace bookThumbs {

// True when making this book's cover failed earlier this boot; it is not tried again.
bool failed(const std::string& bookPath);

// Sets book.coverBmpPath to the book's thumb path template when it is empty.
// Looks up the book's cache folder on the SD card; parses and decodes nothing.
void resolvePath(RecentBook& book);

// Makes the book's cover thumb at height (logical pixels) unless it exists, and sets
// book.coverBmpPath to the book's thumb path template ([HEIGHT] left in). The path
// stays set while a thumb file is there: a cover, the cover the book had before a
// failed attempt, or the empty file that stands for "no cover" (it draws nothing).
// It is cleared when there is no file. onSlowWork(user) runs once, just before a
// thumb is decoded, so the caller can show progress. True when a decode ran (it may
// have failed), so the caller knows the screen needs another paint.
bool ensure(RecentBook& book, int height, void (*onSlowWork)(void* user) = nullptr, void* user = nullptr);

// True when the thumb at book.coverBmpPath is the book's final one at this height:
// nothing more will be made for it. Two lookups on the SD card.
bool coverIsFinal(const RecentBook& book, int height);

#if CROSSPOINT_MODERN_THEME
// What tells one state of the library from the next, from its index header.
struct LibraryState {
  uint16_t bookCount;
  uint16_t nextFirstSeen;
  uint32_t indexSize;
};

// The Library goes through every book once and makes the covers ahead. One
// bit per index record says that the book's cover at this height is final, so
// a pass that was cut short goes on where it stopped. The bits are kept in
// /.crosspoint/covers.done for this state of the library and these cover
// rules. They only spare the pass its work: a cover that is missing when its
// book comes on screen is made then, whatever its bit says.

// Loads the bits of this library state (one small file read, once per state).
// True when the pass has nothing to do: every bit is set, or a pass reached
// the end of the whole library earlier this boot.
bool passDone(const LibraryState& library, int height);
// record: the book's place in the index, as LibraryIndexFile::ordinalForRow
// gives it. A value outside the library is never settled.
bool coverSettled(uint16_t record);
void noteCoverSettled(uint16_t record);
// A pass reached the end of the whole library: it is not repeated this boot.
void notePassEnded();
// Writes the bits to the SD card when some were set since the last write.
void savePass();
// Book caches were removed: no bit holds any more.
void forgetPass();
#endif

}  // namespace bookThumbs
