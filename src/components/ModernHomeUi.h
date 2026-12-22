#pragma once

#include "CrossPointSettings.h"

#if CROSSPOINT_MODERN_THEME

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "RecentBooksStore.h"
#include "clippings/HighlightListCore.h"
#if CROSSPOINT_CHESS
#include "components/themes/modern/ModernChess.h"
#endif
#include "meditation/MeditationLogCore.h"
#include "stats/ReadingStatsCore.h"

class GfxRenderer;
class MappedInputManager;

// The Modern theme's home: pages swiped left and right (Today, Highlights, Goals,
// Reading time, Meditate, and Chess in builds with CROSSPOINT_CHESS) over a tab bar.
// Laid out in panel pixels for a 684 px wide portrait screen.
class ModernHomeUi {
 public:
  enum class Action : uint8_t {
    None,
    OpenBook,           // the book to continue
    OpenHighlightBook,  // the book of the shown highlight: highlightBookPath()
    Highlights,         // the list of every highlight of the recent books
    ReadAloud,
    Library,
    Files,
    Transfer,
    Slot,  // the tab bar's optional tab: Plugins or OPDS
    Settings,
    EditGoals,
    Meditate,  // start a session with the choices in CrossPointState
    Chess      // open the game at the level in CrossPointState
  };
  // Logical heights the cover thumbs are made at: 420 and 90 panel pixels.
  static constexpr int COVER_THUMB_HEIGHT = 280;
  static constexpr int HIGHLIGHT_THUMB_HEIGHT = 60;
  static constexpr int PAGE_CHESS = 5;  // after Meditate, the last page without chess
  static constexpr int PAGE_COUNT = CROSSPOINT_CHESS ? 6 : 5;

  explicit ModernHomeUi(GfxRenderer& renderer) : renderer(renderer) {}

  const std::string& highlightBookPath() const { return highlight.bookPath; }
  // Sets the highlight book's cover path once Home has made its thumb; true when it changed.
  bool setHighlightCover(const std::string& coverBmpPath);
  // True while the Highlights page shows a highlight.
  bool showsHighlight() const { return page == 1 && highlight.present; }
  // The books whose highlights the Highlights page shows, and the number of highlights
  // of each book (highlightList::Index). HighlightsActivity lists the same highlights.
  const std::vector<RecentBook>& highlightSources() const { return highlightBooks; }
  const highlightList::Index& highlightCounts() const { return highlightIndex; }
  // Makes the Highlights page show the highlight at `entry` of that list; no change when
  // the list has no such entry. Reads the SD card and measures text: call with the
  // render lock held.
  void showHighlightAt(size_t entry);

  // Only portrait screens of the design width use this home.
  static bool fits(const GfxRenderer& renderer);

  // Reads the statistics and picks a highlight from books (most recent first).
  // Reads the SD card and measures text: call with the render lock held.
  void refresh(const std::vector<RecentBook>& books);
  // Checked about once a minute: true when the day or the greeting changed, after
  // refreshing; the caller then redraws.
  bool refreshIfStale(const std::vector<RecentBook>& books);

  // book: the book to continue, or nullptr. progressPercent: -1 when unknown.
  void render(const RecentBook* book, int progressPercent) const;
  // Touch, swipes and buttons. Sets redraw when the page needs drawing again.
  // Measures text: call with the render lock held.
  Action handleInput(MappedInputManager& input, const RecentBook* book, bool& redraw);
  // True when this frame holds an input handleInput reads, or the minute check is
  // due. Needs no lock: the caller takes the lock only then.
  bool hasWork(const MappedInputManager& input) const;

 private:
  struct Highlight {
    std::string bookPath;
    std::string bookTitle;
    std::string coverBmpPath;
    std::string where;
    std::vector<std::string> lines;
    bool present = false;
  };

  // A random place in the list of highlights; SIZE_MAX when there is none.
  // another: not the highlight shown, when there is another one.
  size_t randomHighlight(bool another) const;
  // Loads the highlight at `entry` of the list. When the list has no such entry, or the
  // entry has no readable text, the page has no highlight.
  void loadHighlight(size_t entry);
  void wrapHighlight(const std::string& text);
  int visibleQuoteLines() const;

  void drawStatusRow() const;
  void drawPageDots() const;
  void drawToday(const RecentBook* book, int progressPercent) const;
  void drawHighlight() const;
  void drawGoals() const;
  void drawReadingTime() const;
  void drawMeditate() const;
#if CROSSPOINT_CHESS
  void drawChess() const;
  // Reads the saved game for the Chess page.
  void loadChess();
#endif
  void drawNoClock(int top) const;

  GfxRenderer& renderer;
  readingstats::Summary stats;
  meditationlog::Summary meditation;
#if CROSSPOINT_CHESS
  modernChess::PageState chessPage;
#endif
  Highlight highlight;
  std::string highlightText;  // unwrapped, kept to re-wrap after a font change
  std::vector<RecentBook> highlightBooks;
  std::vector<std::string> highlightPaths;
  // Counted when highlightBooks is set, and kept: no screen over Home saves or deletes
  // a clipping. One that does must count again.
  highlightList::Index highlightIndex;
  size_t highlightPick = SIZE_MAX;  // place of the shown highlight in the list
  int page = 0;
  int quoteScroll = 0;  // first visible line
  bool showMonth = false;
  int32_t statsDay = 0;
  uint8_t greetingPart = 0;
  unsigned long lastStaleCheck = 0;
};

#endif  // CROSSPOINT_MODERN_THEME
