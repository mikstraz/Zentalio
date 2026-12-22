#pragma once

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
// book.coverBmpPath to the book's thumb path template ([HEIGHT] left in). Clears it
// when the book has no usable cover. onSlowWork(user) runs once, just before a thumb
// is decoded, so the caller can show progress. True when a decode ran (it may have
// failed), so the caller knows the screen needs another paint.
bool ensure(RecentBook& book, int height, void (*onSlowWork)(void* user) = nullptr, void* user = nullptr);

}  // namespace bookThumbs
