#pragma once

#include <cstddef>
#include <cstdint>

// The highlights of several books as one list: the first book's highlights in saved
// order, then the second book's, and so on. Home's Highlights page counts the Index and
// the Highlights screen gets a copy, so a place in the list means the same on both.
// A highlight is a saved clipping (ClippingStore); the Zentalio screens call it a highlight.
namespace highlightList {

// As many books as the reader keeps as recent (RecentBooksStore::MAX_RECENT_BOOKS).
constexpr size_t MAX_BOOKS = 10;

struct Index {
  uint16_t counts[MAX_BOOKS] = {};  // highlights of each book
  size_t total = 0;

  void setCount(const size_t book, const uint16_t count) {
    if (book >= MAX_BOOKS) return;
    total = total - counts[book] + count;
    counts[book] = count;
  }

  // Finds the list's entry: its book, and its place among that book's highlights.
  // False when the list has no such entry.
  bool locate(size_t entry, size_t& book, size_t& clippingIndex) const {
    for (size_t i = 0; i < MAX_BOOKS; ++i) {
      if (entry < counts[i]) {
        book = i;
        clippingIndex = entry;
        return true;
      }
      entry -= counts[i];
    }
    return false;
  }
};

}  // namespace highlightList
