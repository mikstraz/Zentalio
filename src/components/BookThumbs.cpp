#include "BookThumbs.h"

#include <Epub.h>
#include <FsHelpers.h>
#include <HalStorage.h>
#include <LibraryFormat.h>
#include <Logging.h>
#include <Memory.h>
#include <Txt.h>
#include <Xtc.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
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

#if CROSSPOINT_MODERN_THEME
// See BookThumbs.h: the bits of the Library's pass, and what they belong to.
constexpr char PASS_PATH[] = "/.crosspoint/covers.done";
constexpr uint8_t PASS_FORMAT = 2;
// The digit of the tag is the version of the cover rules.
static_assert(sizeof(Epub::THUMB_RULES_TAG) == 4, "THUMB_RULES_TAG is a dot, a letter and one digit");
#pragma pack(push, 1)
struct PassKey {
  uint8_t format;  // 0: nothing loaded
  char coverRules;
  uint16_t thumbPixels;
  bookThumbs::LibraryState library;
};
#pragma pack(pop)
PassKey passKey{};
uint8_t settledBits[library::CLIX_MAX_RECORDS / 8];
uint16_t settledCount = 0;
uint16_t unsavedCount = 0;
bool passEndedThisBoot = false;
// A write to the SD card for every book would be too many; a reset loses at
// most this many bits, and those books are only looked at again.
constexpr uint16_t SAVE_EVERY = 16;

bool sameKey(const PassKey& a, const PassKey& b) { return memcmp(&a, &b, sizeof(a)) == 0; }
size_t bitBytes(const PassKey& key) { return (static_cast<size_t>(key.library.bookCount) + 7) / 8; }
bool inLibrary(const uint16_t record) {
  return record < passKey.library.bookCount && record < library::CLIX_MAX_RECORDS;
}

void loadPass(const PassKey& wanted) {
  passKey = wanted;
  memset(settledBits, 0, sizeof(settledBits));
  settledCount = 0;
  unsavedCount = 0;
  passEndedThisBoot = false;
  if (wanted.library.bookCount > library::CLIX_MAX_RECORDS) return;
  HalFile file;
  if (!Storage.exists(PASS_PATH) || !Storage.openFileForRead("THUMB", PASS_PATH, file)) return;
  PassKey stored{};
  const int bytes = static_cast<int>(bitBytes(wanted));
  const bool read = file.read(&stored, sizeof(stored)) == static_cast<int>(sizeof(stored)) && sameKey(stored, wanted) &&
                    file.read(settledBits, bytes) == bytes;
  file.close();
  if (!read) {
    memset(settledBits, 0, sizeof(settledBits));
    return;
  }
  for (uint16_t record = 0; record < wanted.library.bookCount; ++record) {
    if (bookThumbs::coverSettled(record)) ++settledCount;
  }
}
#endif
}  // namespace

#if CROSSPOINT_MODERN_THEME
bool bookThumbs::passDone(const LibraryState& library, const int height) {
  const PassKey wanted{PASS_FORMAT, Epub::THUMB_RULES_TAG[2], static_cast<uint16_t>(UITheme::coverThumbPixels(height)),
                       library};
  if (!sameKey(wanted, passKey)) loadPass(wanted);
  return passEndedThisBoot || settledCount >= library.bookCount;
}

bool bookThumbs::coverSettled(const uint16_t record) {
  return inLibrary(record) && ((settledBits[record / 8] >> (record % 8)) & 1) != 0;
}

void bookThumbs::noteCoverSettled(const uint16_t record) {
  if (!inLibrary(record) || coverSettled(record)) return;
  settledBits[record / 8] |= static_cast<uint8_t>(1u << (record % 8));
  ++settledCount;
  if (++unsavedCount >= SAVE_EVERY) savePass();
}

void bookThumbs::notePassEnded() { passEndedThisBoot = true; }

void bookThumbs::savePass() {
  if (unsavedCount == 0 || passKey.format == 0) return;
  HalFile file;
  if (!Storage.openFileForWrite("THUMB", PASS_PATH, file)) return;
  const size_t bytes = bitBytes(passKey);
  const bool written = file.write(reinterpret_cast<const uint8_t*>(&passKey), sizeof(passKey)) == sizeof(passKey) &&
                       file.write(settledBits, bytes) == bytes;
  file.close();
  // A short file is read as "no bits": nothing wrong can come of it.
  if (written) unsavedCount = 0;
}

void bookThumbs::forgetPass() {
  memset(settledBits, 0, sizeof(settledBits));
  settledCount = 0;
  unsavedCount = 0;
  passEndedThisBoot = false;
  Storage.remove(PASS_PATH);
}
#endif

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

bool bookThumbs::coverIsFinal(const RecentBook& book, const int height) {
  if (book.coverBmpPath.empty()) return false;
  // Only reflowable books follow the cover rules that can make a thumb stale.
  const auto thumbPath = UITheme::getCoverThumbPath(book.coverBmpPath, height);
  return FsHelpers::hasReflowableBookExtension(book.path) ? Epub::thumbFileIsFinal(thumbPath)
                                                          : Storage.exists(thumbPath.c_str());
}

bool bookThumbs::ensure(RecentBook& book, const int height, void (*onSlowWork)(void* user), void* user) {
  if (failed(book.path)) {
    // The cover it had before, if any, is still shown.
    if (!book.coverBmpPath.empty() && !Storage.exists(UITheme::getCoverThumbPath(book.coverBmpPath, height).c_str())) {
      book.coverBmpPath.clear();
    }
    return false;
  }
  if (coverIsFinal(book, height)) return false;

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
    if (Epub::thumbFileIsFinal(thumbPath)) return false;

    const bool isTextBook = Txt::isTxtOrMd(book.path);
    const auto companionCover = isTextBook ? Txt::findCompanionCoverImage(book.path) : std::string();
    if (isTextBook && companionCover.empty()) {
      rememberFailure(book.path);
      book.coverBmpPath.clear();
      return false;
    }

    beginSlowWork();
    if (epub->generateThumbBmpFromSource(UITheme::coverThumbPixels(height))) return true;
    // A thumb file is still there: the cover the book had before a failed
    // attempt (not tried again this boot), or the final "no cover" file.
    if (Storage.exists(thumbPath.c_str())) {
      if (!Epub::thumbFileIsFinal(thumbPath)) rememberFailure(book.path);
      return slowWork;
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
