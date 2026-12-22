#include "BookThumbs.h"

#include <Epub.h>
#include <FsHelpers.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <Txt.h>
#include <Xtc.h>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "RecentBooksStore.h"
#include "components/UITheme.h"

namespace {
// Path hashes (FNV-1a) of the books whose cover could not be made this boot. Capped:
// a book past the cap is simply tried again.
std::vector<uint32_t> failures;
constexpr size_t MAX_FAILURES = 512;

uint32_t pathHash(const std::string& path) {
  uint32_t hash = 2166136261u;
  for (const char c : path) hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
  return hash;
}

void rememberFailure(const std::string& bookPath) {
  if (failures.size() < MAX_FAILURES && !bookThumbs::failed(bookPath)) failures.push_back(pathHash(bookPath));
}
}  // namespace

bool bookThumbs::failed(const std::string& bookPath) {
  return std::find(failures.begin(), failures.end(), pathHash(bookPath)) != failures.end();
}

void bookThumbs::resolvePath(RecentBook& book) {
  if (!book.coverBmpPath.empty()) return;
  // Constructors only derive cache paths; keep the large objects off the task stack.
  if (FsHelpers::hasReflowableBookExtension(book.path)) {
    auto epub = makeUniqueNoThrow<Epub>(book.path, "/.crosspoint");
    if (!epub) {
      LOG_ERR("THUMB", "OOM: EPUB thumbnail path");
      return;
    }
    book.coverBmpPath = epub->getThumbBmpPath();
  } else if (FsHelpers::hasXtcExtension(book.path)) {
    auto xtc = makeUniqueNoThrow<Xtc>(book.path, "/.crosspoint");
    if (!xtc) {
      LOG_ERR("THUMB", "OOM: XTC thumbnail path");
      return;
    }
    book.coverBmpPath = xtc->getThumbBmpPath();
  }
}

bool bookThumbs::ensure(RecentBook& book, const int height, void (*onSlowWork)(void* user), void* user) {
  if (failed(book.path)) {
    book.coverBmpPath.clear();
    return false;
  }
  if (!book.coverBmpPath.empty() && Storage.exists(UITheme::getCoverThumbPath(book.coverBmpPath, height).c_str()))
    return false;

  bool slowWork = false;
  const auto beginSlowWork = [&] {
    if (slowWork) return;
    slowWork = true;
    if (onSlowWork) onSlowWork(user);
  };

  // Only one parser lives at a time; EPUB/XTC objects exceed the stack budget.
  if (FsHelpers::hasReflowableBookExtension(book.path)) {
    auto epub = makeUniqueNoThrow<Epub>(book.path, "/.crosspoint");
    if (!epub) {
      LOG_ERR("THUMB", "OOM: cover EPUB");
      return false;
    }
    book.coverBmpPath = epub->getThumbBmpPath();
    const auto thumbPath = epub->getThumbBmpPath(UITheme::coverThumbPixels(height));
    if (Storage.exists(thumbPath.c_str())) return false;

    const bool isTextBook = Txt::isTxtOrMd(book.path);
    const auto companionCover = isTextBook ? Txt::findCompanionCoverImage(book.path) : std::string();
    if (isTextBook && companionCover.empty()) {
      rememberFailure(book.path);
      book.coverBmpPath.clear();
      return false;
    }

    beginSlowWork();
    if (isTextBook) {
      epub->setupCacheDir();
      if (Txt::convertCoverImageToBmp(companionCover, thumbPath, UITheme::coverThumbPixels(height))) return true;
    } else if (epub->generateThumbBmpFromSource(UITheme::coverThumbPixels(height))) {
      return true;
    }
  } else if (FsHelpers::hasXtcExtension(book.path)) {
    auto xtc = makeUniqueNoThrow<Xtc>(book.path, "/.crosspoint");
    if (!xtc) {
      LOG_ERR("THUMB", "OOM: cover XTC");
      return false;
    }
    book.coverBmpPath = xtc->getThumbBmpPath();
    if (Storage.exists(xtc->getThumbBmpPath(UITheme::coverThumbPixels(height)).c_str())) return false;
    if (xtc->load()) {
      beginSlowWork();
      if (xtc->generateThumbBmp(UITheme::coverThumbPixels(height))) return true;
    }
  }
  rememberFailure(book.path);
  book.coverBmpPath.clear();
  return slowWork;
}
