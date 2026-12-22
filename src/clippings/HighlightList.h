#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

#include "ClippingStore.h"
#include "RecentBooksStore.h"
#include "clippings/HighlightListCore.h"

namespace highlightList {

static_assert(MAX_BOOKS >= static_cast<size_t>(RecentBooksStore::MAX_RECENT_BOOKS));
static_assert(CLIPPING_MAX_PER_BOOK <= UINT16_MAX);  // Index::counts

// Loads a book's highlights into CLIPPINGS; the caller unloads them. Call from the
// main loop, with no book open.
inline bool load(const RecentBook& book) { return CLIPPINGS.loadForBook(book.path, book.title, book.author, "epub"); }

// Counts the highlights of each of the first MAX_BOOKS books. Loads one book's
// highlights after the other and leaves CLIPPINGS unloaded.
inline Index count(const std::vector<RecentBook>& books) {
  Index index;
  const size_t bookCount = std::min(books.size(), MAX_BOOKS);
  for (size_t i = 0; i < bookCount; ++i) {
    if (load(books[i])) index.setCount(i, static_cast<uint16_t>(CLIPPINGS.clippingCount()));
    CLIPPINGS.unload();
  }
  return index;
}

}  // namespace highlightList
