// Кодировка: Юникод (UTF-8, с сигнатурой) - кодовая страница 65001

/**
 * @file d2d_console_search.hpp
 * @if LANG_RU
 * @brief Автономный header-only оверлей поиска для ::D2DConsole на базе Direct2D + DirectWrite.
 *
 * Реализует всплывающую панель поиска в стиле Visual Studio с поддержкой:
 * - горячих клавиш (`Ctrl+F`, `F3`, `Shift+F3`, `Esc`, `Enter`);
 * - учёта регистра (`Aa`), поиска слова целиком (`[ab]`), регулярных выражений `std::wregex` (`.*`);
 * - переключения области поиска между всем журналом (`All`) и выделенным фрагментом (`Sel`);
 * - выделения текста мышью (протягивание, двойной и тройной клик), буфера обмена и контекстного меню;
 * - кастомных всплывающих подсказок Direct2D с автоматической подстройкой под тёмную и светлую темы.
 * @endif
 * @if LANG_EN
 * @brief Standalone header-only search overlay for ::D2DConsole powered by Direct2D + DirectWrite.
 *
 * Implements a Visual Studio-style floating search bar featuring:
 * - keyboard shortcuts (`Ctrl+F`, `F3`, `Shift+F3`, `Esc`, `Enter`);
 * - case sensitivity (`Aa`), whole word matching (`[ab]`), and `std::wregex` regular expressions (`.*`);
 * - scope toggling between the entire log (`All`) and the active selection (`Sel`);
 * - mouse text selection (drag, double-click, triple-click), clipboard operations, and context menu;
 * - custom Direct2D tooltips automatically adapting to dark and light console themes.
 * @endif
 *
 * @author Andrey Moskvin (@moskvin73)
 * @copyright (c) 2026 Andrey Moskvin. MIT License.
 */

#pragma once

#include "d2d_console.hpp"

#include <regex>
#include <cwctype>

/**
 * @if LANG_RU
 * @brief Интерактивная панель поиска по содержимому ::D2DConsole.
 *
 * Подключается к существующему экземпляру ::D2DConsole через композицию и перехватывает
 * события клавиатуры (`Ctrl+F`, `F3`, `Esc`), изменения размеров и смены цветовой темы.
 * @endif
 * @if LANG_EN
 * @brief Interactive search bar overlay attached to a ::D2DConsole instance.
 *
 * Integrates via composition with an existing ::D2DConsole and hooks keyboard shortcuts
 * (`Ctrl+F`, `F3`, `Esc`), window resize events, and theme changes.
 * @endif
 */
class D2DConsoleSearch {
public:
    /**
     * @if LANG_RU
     * @brief Связывает оверлей поиска с экземпляром ::D2DConsole и устанавливает необходимые хуки.
     * @param[in,out] console Ссылка на целевую консоль.
     * @endif
     * @if LANG_EN
     * @brief Attaches the search overlay to a ::D2DConsole instance and registers event hooks.
     * @param[in,out] console Reference to the target console.
     * @endif
     */
    explicit D2DConsoleSearch(D2DConsole& console)
        : console_(console) {
        console_.setOnKeyDown([this](WPARAM key, bool ctrl, bool shift) -> bool {
            if (ctrl && key == 'F') {
                open();
                return true;
            }
            if (key == VK_F3 && isOpen()) {
                if (shift) findPrevious();
                else findNext();
                return true;
            }
            if (key == VK_ESCAPE && isOpen()) {
                close();
                return true;
            }
            return false;
            });

        console_.setOnResize([this]() {
            hideTooltip();
            repositionOverlay();
            });

        console_.setOnThemeChanged([this](ConsoleThemeMode mode) {
            themeMode_ = mode;
            discardDeviceResources();
            if (overlayHwnd_) {
                InvalidateRect(overlayHwnd_, nullptr, FALSE);
            }
            if (tooltipHwnd_ && IsWindowVisible(tooltipHwnd_)) {
                InvalidateRect(tooltipHwnd_, nullptr, FALSE);
            }
            });
    }

    ~D2DConsoleSearch() {
        close();
    }

    D2DConsoleSearch(const D2DConsoleSearch&) = delete;
    D2DConsoleSearch& operator=(const D2DConsoleSearch&) = delete;

    /**
     * @if LANG_RU @brief Возвращает `true`, если панель поиска в данный момент открыта и видима. @endif
     * @if LANG_EN @brief Returns `true` if the search overlay is currently open and visible. @endif
     */
    bool isOpen() const noexcept {
        return overlayHwnd_ != nullptr && IsWindowVisible(overlayHwnd_);
    }

    /**
     * @if LANG_RU
     * @brief Открывает панель поиска, переводит фокус в поле ввода и подставляет текущее выделение консоли.
     *
     * Если в консоли выделен однострочный фрагмент (до 80 символов), он автоматически копируется
     * в строку поиска; если выделен многострочный блок — активируется режим поиска «В выделении» (`Sel`).
     * @endif
     * @if LANG_EN
     * @brief Opens the search bar, focuses the input box, and populates it from the current console selection.
     *
     * If a single-line snippet (up to 80 characters) is selected in the console, it is copied into
     * the search query; if a multi-line block is selected, "In Selection" (`Sel`) scope is activated.
     * @endif
     */
    void open() {
        HWND parent = console_.handle();
        if (!parent) return;

        themeMode_ = console_.theme();

        size_t s0 = 0, s1 = 0;
        console_.getSelectionRange(s0, s1);
        if (s1 > s0) {
            console_.withVisibleBuffer([&](std::wstring_view buf) {
                if (s1 <= buf.size()) {
                    std::wstring_view sel = buf.substr(s0, s1 - s0);
                    if (sel.find(L'\n') == std::wstring_view::npos && sel.size() <= 80) {
                        query_ = std::wstring(sel);
                        caretPos_ = query_.size();
                        selStart_ = 0;
                        selEnd_ = query_.size();
                        inSelectionOnly_ = false;
                    }
                    else {
                        inSelectionOnly_ = true;
                        selectionScopeStart_ = s0;
                        selectionScopeEnd_ = s1;
                    }
                }
                });
        }
        else {
            inSelectionOnly_ = false;
        }

        if (!overlayHwnd_) {
            if (!registerOverlayClass()) return;
            overlayHwnd_ = CreateWindowExW(
                0,
                kOverlayClassName,
                L"",
                WS_CHILD | WS_CLIPSIBLINGS,
                0, 0, kBarWidth, kBarHeight,
                parent,
                nullptr,
                GetModuleHandleW(nullptr),
                this
            );
        }

        if (overlayHwnd_) {
            repositionOverlay();
            ShowWindow(overlayHwnd_, SW_SHOW);
            SetWindowPos(overlayHwnd_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
            SetFocus(overlayHwnd_);
            executeSearch(true);
            InvalidateRect(overlayHwnd_, nullptr, FALSE);
        }
    }
    /**
     * @if LANG_RU
     * @brief Закрывает панель поиска, снимает подсветку совпадений и возвращает фокус в консоль.
     * @endif
     * @if LANG_EN
     * @brief Closes the search overlay, clears match highlights, and restores focus to the console.
     * @endif
     */
    void close() {
        hideTooltip();
        if (tooltipHwnd_) {
            HWND th = tooltipHwnd_;
            tooltipHwnd_ = nullptr;
            DestroyWindow(th);
        }
        tooltipRenderTarget_.Reset();

        console_.clearSearchHighlights();
        if (overlayHwnd_) {
            HWND h = overlayHwnd_;
            overlayHwnd_ = nullptr;
            DestroyWindow(h);
        }
        HWND parent = console_.handle();
        if (parent) {
            SetFocus(parent);
        }
    }

    /**
     * @if LANG_RU
     * @brief Переходит к следующему совпадению по кругу (горячая клавиша `F3` или `Enter`).
     * @endif
     * @if LANG_EN
     * @brief Advances to the next match cyclically (`F3` or `Enter` shortcut).
     * @endif
     */
    void findNext() {
        if (matches_.empty()) {
            executeSearch(true);
            return;
        }
        currentMatchIndex_ = (currentMatchIndex_ + 1) % matches_.size();
        navigateToCurrentMatch();
    }

    /**
     * @if LANG_RU
     * @brief Переходит к предыдущему совпадению по кругу (горячая клавиша `Shift+F3` или `Shift+Enter`).
     * @endif
     * @if LANG_EN
     * @brief Moves to the previous match cyclically (`Shift+F3` or `Shift+Enter` shortcut).
     * @endif
     */
    void findPrevious() {
        if (matches_.empty()) {
            executeSearch(true);
            return;
        }
        currentMatchIndex_ = (currentMatchIndex_ == 0) ? (matches_.size() - 1) : (currentMatchIndex_ - 1);
        navigateToCurrentMatch();
    }

private:
    static constexpr wchar_t kOverlayClassName[] = L"D2DConsoleSearchOverlayClass";
    static constexpr wchar_t kTooltipClassName[] = L"D2DConsoleSearchTooltipClass";
    static constexpr int kBarWidth = 450;
    static constexpr int kBarHeight = 36;
    static constexpr UINT_PTR kTooltipTimerId = 101;
    static constexpr UINT kTooltipDelayMs = 450;

    enum : UINT {
        kCmdEditCut = 40001,
        kCmdEditCopy = 40002,
        kCmdEditPaste = 40003,
        kCmdEditDelete = 40004,
        kCmdEditSelectAll = 40005
    };

    struct SearchMatch {
        bool isVisibleBufRange = false;
        size_t entryIndex = 0;
        size_t startOffset = 0;
        size_t length = 0;
    };

    enum class HitZone {
        None = 0,
        TextBox,
        BtnCase,
        BtnWholeWord,
        BtnRegex,
        BtnScope,
        BtnPrev,
        BtnNext,
        BtnClose
    };

    struct OverlayPalette {
        D2D1_COLOR_F bg;
        D2D1_COLOR_F border;
        D2D1_COLOR_F inputBg;
        D2D1_COLOR_F inputBorder;
        D2D1_COLOR_F text;
        D2D1_COLOR_F mutedText;
        D2D1_COLOR_F errorText;
        D2D1_COLOR_F btnHover;
        D2D1_COLOR_F btnActiveBg;
        D2D1_COLOR_F btnActiveBorder;
        D2D1_COLOR_F selection;
        D2D1_COLOR_F tooltipBg;
        D2D1_COLOR_F tooltipBorder;
    };

    static OverlayPalette getPalette(ConsoleThemeMode mode) {
        if (mode == ConsoleThemeMode::Light) {
            return OverlayPalette{
                D2D1::ColorF(0.95f, 0.96f, 0.98f, 1.0f),
                D2D1::ColorF(0.75f, 0.78f, 0.84f, 1.0f),
                D2D1::ColorF(1.00f, 1.00f, 1.00f, 1.0f),
                D2D1::ColorF(0.68f, 0.72f, 0.80f, 1.0f),
                D2D1::ColorF(0.10f, 0.12f, 0.15f, 1.0f),
                D2D1::ColorF(0.45f, 0.50f, 0.58f, 1.0f),
                D2D1::ColorF(0.82f, 0.14f, 0.14f, 1.0f),
                D2D1::ColorF(0.86f, 0.89f, 0.94f, 1.0f),
                D2D1::ColorF(0.20f, 0.50f, 0.90f, 0.22f),
                D2D1::ColorF(0.15f, 0.45f, 0.85f, 0.90f),
                D2D1::ColorF(0.20f, 0.50f, 0.90f, 0.32f),
                D2D1::ColorF(0.98f, 0.98f, 0.99f, 1.0f),
                D2D1::ColorF(0.70f, 0.74f, 0.80f, 1.0f)
            };
        }
        return OverlayPalette{
            D2D1::ColorF(0.14f, 0.15f, 0.19f, 1.0f),
            D2D1::ColorF(0.28f, 0.31f, 0.38f, 1.0f),
            D2D1::ColorF(0.09f, 0.10f, 0.13f, 1.0f),
            D2D1::ColorF(0.25f, 0.28f, 0.35f, 1.0f),
            D2D1::ColorF(0.92f, 0.94f, 0.97f, 1.0f),
            D2D1::ColorF(0.55f, 0.59f, 0.67f, 1.0f),
            D2D1::ColorF(0.96f, 0.38f, 0.38f, 1.0f),
            D2D1::ColorF(0.22f, 0.24f, 0.30f, 1.0f),
            D2D1::ColorF(0.22f, 0.52f, 0.92f, 0.32f),
            D2D1::ColorF(0.35f, 0.65f, 1.00f, 0.95f),
            D2D1::ColorF(0.22f, 0.48f, 0.85f, 0.45f),
            D2D1::ColorF(0.17f, 0.18f, 0.22f, 1.0f),
            D2D1::ColorF(0.34f, 0.37f, 0.44f, 1.0f)
        };
    }
    D2DConsole& console_;
    HWND overlayHwnd_ = nullptr;
    HWND tooltipHwnd_ = nullptr;
    ConsoleThemeMode themeMode_ = ConsoleThemeMode::Dark;

    std::wstring query_;
    size_t caretPos_ = 0;
    size_t selStart_ = 0;
    size_t selEnd_ = 0;
    float textScrollOffset_ = 0.0f;
    bool isSelectingText_ = false;
    bool hasCaret_ = false;
    DWORD lastDblClickTime_ = 0;
    POINT lastDblClickPt_{};

    bool matchCase_ = false;
    bool wholeWord_ = false;
    bool useRegex_ = false;
    bool inSelectionOnly_ = false;
    bool regexInvalid_ = false;

    size_t selectionScopeStart_ = 0;
    size_t selectionScopeEnd_ = 0;

    std::vector<SearchMatch> matches_;
    size_t currentMatchIndex_ = 0;
    HitZone hoveredZone_ = HitZone::None;
    HitZone tooltipZone_ = HitZone::None;
    std::wstring tooltipText_;

    Microsoft::WRL::ComPtr<ID2D1Factory> d2dFactory_;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> renderTarget_;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> tooltipRenderTarget_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwriteFactory_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> uiFont_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> smallFont_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> tooltipFont_;

    static bool isWordChar(wchar_t ch) noexcept {
        return std::iswalnum(ch) || ch == L'_';
    }

    static bool checkWholeWordBounds(std::wstring_view text, size_t pos, size_t len) noexcept {
        if (pos > 0 && isWordChar(text[pos - 1])) return false;
        if (pos + len < text.size() && isWordChar(text[pos + len])) return false;
        return true;
    }

    static bool charEqual(wchar_t a, wchar_t b, bool caseSensitive) noexcept {
        if (caseSensitive) return a == b;
        return std::towlower(a) == std::towlower(b);
    }

    /**
     * @if LANG_RU
     * @brief Выполняет поиск совпадений по текущему запросу с учётом флагов (`Aa`, `[ab]`, `.*`, `All/Sel`).
     * @param[in] jumpToFirst Если `true`, автоматически переходит к первому найденному совпадению.
     * @endif
     * @if LANG_EN
     * @brief Executes a search for the current query applying active flags (`Aa`, `[ab]`, `.*`, `All/Sel`).
     * @param[in] jumpToFirst If `true`, automatically scrolls to the first match found.
     * @endif
     */
    void executeSearch(bool jumpToFirst) {
        matches_.clear();
        currentMatchIndex_ = 0;
        regexInvalid_ = false;

        if (query_.empty()) {
            console_.clearSearchHighlights();
            if (overlayHwnd_) InvalidateRect(overlayHwnd_, nullptr, FALSE);
            return;
        }

        std::wregex rx;
        if (useRegex_) {
            try {
                auto flags = std::regex_constants::ECMAScript | std::regex_constants::optimize;
                if (!matchCase_) flags |= std::regex_constants::icase;
                std::wstring pattern = wholeWord_ ? (L"\\b(?:" + query_ + L")\\b") : query_;
                rx.assign(pattern, flags);
            }
            catch (const std::regex_error&) {
                regexInvalid_ = true;
                console_.clearSearchHighlights();
                if (overlayHwnd_) InvalidateRect(overlayHwnd_, nullptr, FALSE);
                return;
            }
        }

        auto scanText = [&](std::wstring_view text, size_t baseOffset, bool isVisBuf, size_t entryIdx) {
            if (text.empty()) return;
            if (useRegex_) {
                using Iter = std::regex_iterator<std::wstring_view::const_iterator>;
                Iter it(text.begin(), text.end(), rx);
                Iter end;
                for (; it != end; ++it) {
                    size_t len = static_cast<size_t>(it->length(0));
                    if (len == 0) continue;
                    size_t pos = static_cast<size_t>(it->position(0));
                    matches_.push_back(SearchMatch{ isVisBuf, entryIdx, baseOffset + pos, len });
                }
            }
            else {
                const size_t qLen = query_.size();
                if (qLen > text.size()) return;
                for (size_t i = 0; i + qLen <= text.size(); ) {
                    bool ok = true;
                    for (size_t j = 0; j < qLen; ++j) {
                        if (!charEqual(text[i + j], query_[j], matchCase_)) {
                            ok = false;
                            break;
                        }
                    }
                    if (ok && (!wholeWord_ || checkWholeWordBounds(text, i, qLen))) {
                        matches_.push_back(SearchMatch{ isVisBuf, entryIdx, baseOffset + i, qLen });
                        i += qLen;
                    }
                    else {
                        ++i;
                    }
                }
            }
            };

        if (inSelectionOnly_) {
            console_.withVisibleBuffer([&](std::wstring_view buf) {
                size_t s0 = std::min(selectionScopeStart_, buf.size());
                size_t s1 = std::min(selectionScopeEnd_, buf.size());
                if (s1 > s0) {
                    scanText(buf.substr(s0, s1 - s0), s0, true, 0);
                }
                });
        }
        else {
            console_.forEachEntry([&](size_t entryIdx, std::wstring_view lineText, bool /*isHeader*/) {
                scanText(lineText, 0, false, entryIdx);
                });
        }

        if (!matches_.empty() && jumpToFirst) {
            navigateToCurrentMatch();
        }
        else {
            syncHighlightsToConsole();
        }

        if (overlayHwnd_) InvalidateRect(overlayHwnd_, nullptr, FALSE);
    }

    /**
     * @if LANG_RU @brief Передаёт диапазоны найденных совпадений в ::D2DConsole для фоновой подсветки. @endif
     * @if LANG_EN @brief Pushes matched character ranges to ::D2DConsole for background highlighting. @endif
     */
    void syncHighlightsToConsole() {
        if (!inSelectionOnly_) {
            std::vector<std::pair<size_t, size_t>> visRanges;
            if (!query_.empty() && !regexInvalid_) {
                console_.withVisibleBuffer([&](std::wstring_view buf) {
                    if (useRegex_) {
                        try {
                            auto flags = std::regex_constants::ECMAScript;
                            if (!matchCase_) flags |= std::regex_constants::icase;
                            std::wstring pattern = wholeWord_ ? (L"\\b(?:" + query_ + L")\\b") : query_;
                            std::wregex rx(pattern, flags);
                            using Iter = std::regex_iterator<std::wstring_view::const_iterator>;
                            for (Iter it(buf.begin(), buf.end(), rx), end; it != end; ++it) {
                                size_t len = static_cast<size_t>(it->length(0));
                                if (len > 0) {
                                    visRanges.emplace_back(static_cast<size_t>(it->position(0)), len);
                                }
                            }
                        }
                        catch (...) {}
                    }
                    else {
                        const size_t qLen = query_.size();
                        for (size_t i = 0; i + qLen <= buf.size(); ) {
                            bool ok = true;
                            for (size_t j = 0; j < qLen; ++j) {
                                if (!charEqual(buf[i + j], query_[j], matchCase_)) { ok = false; break; }
                            }
                            if (ok && (!wholeWord_ || checkWholeWordBounds(buf, i, qLen))) {
                                visRanges.emplace_back(i, qLen);
                                i += qLen;
                            }
                            else {
                                ++i;
                            }
                        }
                    }
                    });
            }
            console_.setSearchHighlights(std::move(visRanges), static_cast<size_t>(-1));
            return;
        }

        std::vector<std::pair<size_t, size_t>> ranges;
        ranges.reserve(matches_.size());
        for (const auto& m : matches_) {
            ranges.emplace_back(m.startOffset, m.length);
        }
        size_t activeIdx = matches_.empty() ? static_cast<size_t>(-1) : currentMatchIndex_;
        console_.setSearchHighlights(std::move(ranges), activeIdx);
    }

    /**
     * @if LANG_RU @brief Прокручивает консоль к текущему активному совпадению и обновляет подсветку. @endif
     * @if LANG_EN @brief Scrolls the console to the currently active match and updates highlights. @endif
     */
    void navigateToCurrentMatch() {
        if (matches_.empty() || currentMatchIndex_ >= matches_.size()) return;
        const auto& m = matches_[currentMatchIndex_];

        if (m.isVisibleBufRange) {
            console_.scrollToVisibleRange(m.startOffset, m.length, /*selectMatch=*/false);
        }
        else {
            console_.scrollToEntry(m.entryIndex, /*expandParents=*/true, /*selectLine=*/true);
        }
        syncHighlightsToConsole();
        if (overlayHwnd_) InvalidateRect(overlayHwnd_, nullptr, FALSE);
    }

    /**
     * @if LANG_RU @brief Позиционирует панель поиска в правом верхнем углу клиентской области консоли. @endif
     * @if LANG_EN @brief Positions the search bar in the top-right corner of the console client area. @endif
     */
    void repositionOverlay() {
        HWND parent = console_.handle();
        if (!parent || !overlayHwnd_) return;

        RECT rc{};
        GetClientRect(parent, &rc);
        int clientW = rc.right - rc.left;
        int x = std::max(8, clientW - kBarWidth - 14);
        int y = 8;

        SetWindowPos(overlayHwnd_, HWND_TOP, x, y, kBarWidth, kBarHeight, SWP_NOACTIVATE);
        if (renderTarget_) {
            renderTarget_->Resize(D2D1::SizeU(kBarWidth, kBarHeight));
        }
    }

    D2D1_RECT_F getZoneRect(HitZone zone) const noexcept {
        switch (zone) {
        case HitZone::TextBox:      return D2D1::RectF(6.0f, 5.0f, 196.0f, 31.0f);
        case HitZone::BtnCase:      return D2D1::RectF(255.0f, 6.0f, 279.0f, 30.0f);
        case HitZone::BtnWholeWord: return D2D1::RectF(281.0f, 6.0f, 307.0f, 30.0f);
        case HitZone::BtnRegex:     return D2D1::RectF(309.0f, 6.0f, 333.0f, 30.0f);
        case HitZone::BtnScope:     return D2D1::RectF(335.0f, 6.0f, 359.0f, 30.0f);
        case HitZone::BtnPrev:      return D2D1::RectF(366.0f, 6.0f, 390.0f, 30.0f);
        case HitZone::BtnNext:      return D2D1::RectF(392.0f, 6.0f, 416.0f, 30.0f);
        case HitZone::BtnClose:     return D2D1::RectF(420.0f, 6.0f, 444.0f, 30.0f);
        default:                    return D2D1::RectF(0, 0, 0, 0);
        }
    }

    HitZone hitTestZone(int x, int y) const noexcept {
        float fx = static_cast<float>(x);
        float fy = static_cast<float>(y);
        const HitZone zones[] = {
            HitZone::TextBox, HitZone::BtnCase, HitZone::BtnWholeWord,
            HitZone::BtnRegex, HitZone::BtnScope, HitZone::BtnPrev,
            HitZone::BtnNext, HitZone::BtnClose
        };
        for (HitZone z : zones) {
            D2D1_RECT_F r = getZoneRect(z);
            if (fx >= r.left && fx <= r.right && fy >= r.top && fy <= r.bottom) {
                return z;
            }
        }
        return HitZone::None;
    }

    /**
     * @if LANG_RU @brief Вычисляет индекс символа в строке запроса `query_` по координате X клика мыши. @endif
     * @if LANG_EN @brief Computes the character index in `query_` corresponding to a mouse click X coordinate. @endif
     */
    size_t hitTestQueryPosition(int clientX) {
        if (query_.empty() || !dwriteFactory_ || !uiFont_) return 0;

        D2D1_RECT_F inputRc = getZoneRect(HitZone::TextBox);
        float textLeft = inputRc.left + 5.0f;
        float relX = static_cast<float>(clientX) - textLeft + textScrollOffset_;
        if (relX <= 0.0f) return 0;

        Microsoft::WRL::ComPtr<IDWriteTextLayout> qLayout;
        if (FAILED(dwriteFactory_->CreateTextLayout(
            query_.c_str(), static_cast<UINT32>(query_.size()), uiFont_.Get(), 10000.0f, 24.0f, qLayout.GetAddressOf()))) {
            return query_.size();
        }

        BOOL isTrailingHit = FALSE;
        BOOL isInside = FALSE;
        DWRITE_HIT_TEST_METRICS metrics{};
        if (FAILED(qLayout->HitTestPoint(relX, 10.0f, &isTrailingHit, &isInside, &metrics))) {
            return query_.size();
        }

        size_t pos = static_cast<size_t>(metrics.textPosition) + (isTrailingHit ? 1 : 0);
        return std::min(pos, query_.size());
    }
    /**
     * @if LANG_RU @brief Выделяет слово целиком вокруг указанной позиции символа в поле поиска. @endif
     * @if LANG_EN @brief Selects the entire word surrounding the given character index in the search input box. @endif
     */
    void selectWordAt(size_t pos) {
        if (query_.empty()) return;
        size_t idx = (pos >= query_.size()) ? (query_.size() - 1) : pos;
        size_t left = idx;
        size_t right = idx;

        if (isWordChar(query_[idx])) {
            while (left > 0 && isWordChar(query_[left - 1])) --left;
            while (right < query_.size() && isWordChar(query_[right])) ++right;
        }
        else {
            while (left > 0 && !isWordChar(query_[left - 1]) && !std::iswspace(query_[left - 1])) --left;
            while (right < query_.size() && !isWordChar(query_[right]) && !std::iswspace(query_[right])) ++right;
            if (left == right && right < query_.size()) ++right;
        }

        selStart_ = left;
        selEnd_ = right;
        caretPos_ = right;
    }

    bool ensureRenderResources(HWND hwnd) {
        if (!d2dFactory_) {
            if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2dFactory_.GetAddressOf()))) return false;
        }
        if (!dwriteFactory_) {
            if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                reinterpret_cast<IUnknown**>(dwriteFactory_.GetAddressOf())))) return false;
        }
        if (!uiFont_) {
            dwriteFactory_->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13.0f, L"", uiFont_.GetAddressOf());
            if (uiFont_) {
                uiFont_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                uiFont_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        }
        if (!smallFont_) {
            dwriteFactory_->CreateTextFormat(L"Consolas", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 11.5f, L"", smallFont_.GetAddressOf());
            if (smallFont_) {
                smallFont_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                smallFont_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                smallFont_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        }
        if (!tooltipFont_) {
            dwriteFactory_->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"", tooltipFont_.GetAddressOf());
            if (tooltipFont_) {
                tooltipFont_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                tooltipFont_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                tooltipFont_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        }
        if (!renderTarget_) {
            HRESULT hr = d2dFactory_->CreateHwndRenderTarget(
                D2D1::RenderTargetProperties(),
                D2D1::HwndRenderTargetProperties(hwnd, D2D1::SizeU(kBarWidth, kBarHeight)),
                renderTarget_.GetAddressOf()
            );
            if (FAILED(hr)) return false;
            renderTarget_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
        }
        return true;
    }

    void discardDeviceResources() {
        renderTarget_.Reset();
        tooltipRenderTarget_.Reset();
    }

    /**
     * @if LANG_RU @brief Отрисовывает панель поиска, поле ввода, выделение, счётчик совпадений и кнопки режимов. @endif
     * @if LANG_EN @brief Renders the search bar, input box, selection highlight, match counter, and mode buttons. @endif
     */
    void onPaint(HWND hwnd) {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);

        if (!ensureRenderResources(hwnd)) {
            EndPaint(hwnd, &ps);
            return;
        }

        OverlayPalette pal = getPalette(themeMode_);
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
        renderTarget_->CreateSolidColorBrush(pal.bg, brush.GetAddressOf());

        renderTarget_->BeginDraw();
        renderTarget_->Clear(pal.bg);

        brush->SetColor(pal.border);
        renderTarget_->DrawRectangle(D2D1::RectF(0.5f, 0.5f, kBarWidth - 0.5f, kBarHeight - 0.5f), brush.Get(), 1.0f);

        D2D1_RECT_F inputRc = getZoneRect(HitZone::TextBox);
        brush->SetColor(pal.inputBg);
        renderTarget_->FillRectangle(inputRc, brush.Get());
        brush->SetColor(regexInvalid_ ? pal.errorText : pal.inputBorder);
        renderTarget_->DrawRectangle(inputRc, brush.Get(), 1.0f);

        D2D1_RECT_F textClip = D2D1::RectF(inputRc.left + 5.0f, inputRc.top + 1.0f, inputRc.right - 5.0f, inputRc.bottom - 1.0f);
        renderTarget_->PushAxisAlignedClip(textClip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

        if (uiFont_) {
            if (query_.empty()) {
                textScrollOffset_ = 0.0f;
                brush->SetColor(pal.mutedText);
                renderTarget_->DrawTextW(L"Поиск...", 8, uiFont_.Get(), textClip, brush.Get());
            }
            else {
                Microsoft::WRL::ComPtr<IDWriteTextLayout> qLayout;
                if (SUCCEEDED(dwriteFactory_->CreateTextLayout(
                    query_.c_str(), static_cast<UINT32>(query_.size()), uiFont_.Get(), 10000.0f, 24.0f, qLayout.GetAddressOf()))) {

                    float caretX = 0.0f, caretY = 0.0f;
                    DWRITE_HIT_TEST_METRICS cm{};
                    qLayout->HitTestTextPosition(static_cast<UINT32>(std::min(caretPos_, query_.size())), FALSE, &caretX, &caretY, &cm);

                    float boxInnerW = (textClip.right - textClip.left);
                    if (caretX - textScrollOffset_ > boxInnerW - 4.0f) {
                        textScrollOffset_ = caretX - boxInnerW + 8.0f;
                    }
                    else if (caretX - textScrollOffset_ < 0.0f) {
                        textScrollOffset_ = std::max(0.0f, caretX - 8.0f);
                    }

                    size_t a = std::min(selStart_, selEnd_);
                    size_t b = std::max(selStart_, selEnd_);
                    if (b > a) {
                        UINT32 cnt = 0;
                        qLayout->HitTestTextRange(static_cast<UINT32>(a), static_cast<UINT32>(b - a), 0, 0, nullptr, 0, &cnt);
                        if (cnt > 0) {
                            std::vector<DWRITE_HIT_TEST_METRICS> hits(cnt);
                            qLayout->HitTestTextRange(static_cast<UINT32>(a), static_cast<UINT32>(b - a), 0, 0, hits.data(), cnt, &cnt);
                            brush->SetColor(pal.selection);
                            for (const auto& m : hits) {
                                renderTarget_->FillRectangle(D2D1::RectF(
                                    textClip.left + m.left - textScrollOffset_, textClip.top + 2.0f,
                                    textClip.left + m.left + m.width - textScrollOffset_, textClip.bottom - 2.0f), brush.Get());
                            }
                        }
                    }

                    brush->SetColor(pal.text);
                    renderTarget_->DrawTextLayout(
                        D2D1::Point2F(textClip.left - textScrollOffset_, textClip.top),
                        qLayout.Get(), brush.Get());

                    if (hasCaret_) {
                        SetCaretPos(static_cast<int>(textClip.left + caretX - textScrollOffset_), static_cast<int>(textClip.top + 3.0f));
                    }
                }
            }
        }
        renderTarget_->PopAxisAlignedClip();
        if (hasCaret_ && query_.empty()) {
            SetCaretPos(static_cast<int>(textClip.left), static_cast<int>(textClip.top + 3.0f));
        }

        if (smallFont_) {
            std::wstring statusText;
            if (regexInvalid_) {
                statusText = L"Regex!";
                brush->SetColor(pal.errorText);
            }
            else if (query_.empty()) {
                statusText = L"";
                brush->SetColor(pal.mutedText);
            }
            else if (matches_.empty()) {
                statusText = L"0/0";
                brush->SetColor(pal.errorText);
            }
            else {
                statusText = std::to_wstring(currentMatchIndex_ + 1) + L"/" + std::to_wstring(matches_.size());
                brush->SetColor(pal.mutedText);
            }
            if (!statusText.empty()) {
                renderTarget_->DrawTextW(statusText.c_str(), static_cast<UINT32>(statusText.size()),
                    smallFont_.Get(), D2D1::RectF(198.0f, 5.0f, 253.0f, 31.0f), brush.Get());
            }
        }

        auto drawButton = [&](HitZone zone, const wchar_t* label, bool isActive) {
            D2D1_RECT_F r = getZoneRect(zone);
            if (isActive) {
                brush->SetColor(pal.btnActiveBg);
                renderTarget_->FillRectangle(r, brush.Get());
                brush->SetColor(pal.btnActiveBorder);
                renderTarget_->DrawRectangle(r, brush.Get(), 1.0f);
            }
            else if (hoveredZone_ == zone) {
                brush->SetColor(pal.btnHover);
                renderTarget_->FillRectangle(r, brush.Get());
            }

            if (smallFont_) {
                brush->SetColor(isActive ? pal.btnActiveBorder : pal.text);
                renderTarget_->DrawTextW(label, static_cast<UINT32>(wcslen(label)),
                    smallFont_.Get(), r, brush.Get());
            }
            };

        drawButton(HitZone::BtnCase, L"Aa", matchCase_);
        drawButton(HitZone::BtnWholeWord, L"[ab]", wholeWord_);
        drawButton(HitZone::BtnRegex, L".*", useRegex_);
        drawButton(HitZone::BtnScope, inSelectionOnly_ ? L"Sel" : L"All", inSelectionOnly_);
        drawButton(HitZone::BtnPrev, L"↑", false);
        drawButton(HitZone::BtnNext, L"↓", false);
        drawButton(HitZone::BtnClose, L"✕", false);

        if (renderTarget_->EndDraw() == D2DERR_RECREATE_TARGET) {
            discardDeviceResources();
        }
        EndPaint(hwnd, &ps);
    }

    void deleteSelection() {
        size_t a = std::min(selStart_, selEnd_);
        size_t b = std::max(selStart_, selEnd_);
        if (b > a && b <= query_.size()) {
            query_.erase(a, b - a);
            caretPos_ = a;
            selStart_ = selEnd_ = a;
        }
    }

    void insertText(std::wstring_view str) {
        deleteSelection();
        caretPos_ = std::min(caretPos_, query_.size());
        query_.insert(caretPos_, str);
        caretPos_ += str.size();
        selStart_ = selEnd_ = caretPos_;
        executeSearch(true);
    }

    /**
     * @if LANG_RU @brief Копирует выделенный фрагмент поискового запроса в буфер обмена Windows (`CF_UNICODETEXT`). @endif
     * @if LANG_EN @brief Copies the selected portion of the search query to the Windows clipboard (`CF_UNICODETEXT`). @endif
     */
    void copyQueryToClipboard(HWND hwnd) {
        size_t a = std::min(selStart_, selEnd_);
        size_t b = std::max(selStart_, selEnd_);
        if (b <= a || b > query_.size()) return;
        std::wstring sub = query_.substr(a, b - a);

        if (!OpenClipboard(hwnd)) return;
        EmptyClipboard();
        size_t bytes = (sub.size() + 1) * sizeof(wchar_t);
        HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (hMem) {
            void* ptr = GlobalLock(hMem);
            if (ptr) {
                memcpy(ptr, sub.c_str(), bytes);
                GlobalUnlock(hMem);
                SetClipboardData(CF_UNICODETEXT, hMem);
            }
            else {
                GlobalFree(hMem);
            }
        }
        CloseClipboard();
    }

    /**
     * @if LANG_RU @brief Вставляет однострочный текст из буфера обмена Windows в поле поиска, удаляя символы переноса строки. @endif
     * @if LANG_EN @brief Pastes single-line text from the Windows clipboard into the search input box, stripping line breaks. @endif
     */
    void pasteQueryFromClipboard(HWND hwnd) {
        if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(hwnd)) return;
        HANDLE hData = GetClipboardData(CF_UNICODETEXT);
        if (hData) {
            const wchar_t* wstr = static_cast<const wchar_t*>(GlobalLock(hData));
            if (wstr) {
                std::wstring clean;
                for (const wchar_t* p = wstr; *p; ++p) {
                    if (*p != L'\r' && *p != L'\n') clean.push_back(*p);
                }
                GlobalUnlock(hData);
                if (!clean.empty()) insertText(clean);
            }
        }
        CloseClipboard();
    }
    /**
     * @if LANG_RU @brief Возвращает текст всплывающей подсказки для указанной зоны кнопки или `nullptr`. @endif
     * @if LANG_EN @brief Returns the tooltip string for the specified button hit-zone, or `nullptr`. @endif
     */
    static const wchar_t* getTooltipText(HitZone zone, bool inSelectionOnly) noexcept {
        switch (zone) {
        case HitZone::BtnCase:      return L"Учитывать регистр (Aa)";
        case HitZone::BtnWholeWord: return L"Слово целиком ([ab])";
        case HitZone::BtnRegex:     return L"Регулярное выражение (.*)";
        case HitZone::BtnScope:     return inSelectionOnly ? L"Область: В выделении (переключить на весь лог)"
            : L"Область: Весь лог (переключить на выделение)";
        case HitZone::BtnPrev:      return L"Предыдущее совпадение (Shift+F3)";
        case HitZone::BtnNext:      return L"Следующее совпадение (F3 / Enter)";
        case HitZone::BtnClose:     return L"Закрыть поиск (Esc)";
        default:                    return nullptr;
        }
    }

    /**
     * @if LANG_RU @brief Останавливает таймер подсказки и скрывает всплывающее окно тултипа. @endif
     * @if LANG_EN @brief Stops the tooltip delay timer and hides the popup tooltip window. @endif
     */
    void hideTooltip() {
        if (overlayHwnd_) {
            KillTimer(overlayHwnd_, kTooltipTimerId);
        }
        tooltipZone_ = HitZone::None;
        if (tooltipHwnd_ && IsWindowVisible(tooltipHwnd_)) {
            ShowWindow(tooltipHwnd_, SW_HIDE);
        }
    }

    /**
     * @if LANG_RU
     * @brief Вычисляет габариты и отображает кастомный D2D-тултип рядом с наведённой кнопкой в границах монитора.
     * @endif
     * @if LANG_EN
     * @brief Measures and displays a custom Direct2D tooltip near the hovered button clamped to monitor bounds.
     * @endif
     */
    void showTooltipForZone(HitZone zone) {
        const wchar_t* text = getTooltipText(zone, inSelectionOnly_);
        if (!text || !overlayHwnd_ || !dwriteFactory_ || !tooltipFont_) {
            hideTooltip();
            return;
        }

        tooltipZone_ = zone;
        tooltipText_ = text;

        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        if (FAILED(dwriteFactory_->CreateTextLayout(
            tooltipText_.c_str(), static_cast<UINT32>(tooltipText_.size()),
            tooltipFont_.Get(), 1000.0f, 30.0f, layout.GetAddressOf()))) {
            return;
        }

        DWRITE_TEXT_METRICS tm{};
        layout->GetMetrics(&tm);
        int tipW = static_cast<int>(std::ceil(tm.width)) + 16;
        int tipH = 24;

        D2D1_RECT_F zr = getZoneRect(zone);
        POINT pt{ static_cast<LONG>((zr.left + zr.right) * 0.5f) - tipW / 2, static_cast<LONG>(zr.bottom) + 5 };
        ClientToScreen(overlayHwnd_, &pt);

        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{ sizeof(MONITORINFO) };
        if (GetMonitorInfoW(mon, &mi)) {
            if (pt.x + tipW > mi.rcWork.right - 4) pt.x = mi.rcWork.right - tipW - 4;
            if (pt.x < mi.rcWork.left + 4) pt.x = mi.rcWork.left + 4;
            if (pt.y + tipH > mi.rcWork.bottom - 4) {
                POINT topPt{ 0, static_cast<LONG>(zr.top) };
                ClientToScreen(overlayHwnd_, &topPt);
                pt.y = topPt.y - tipH - 5;
            }
        }

        if (!tooltipHwnd_) {
            if (!registerTooltipClass()) return;
            tooltipHwnd_ = CreateWindowExW(
                WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                kTooltipClassName,
                L"",
                WS_POPUP,
                pt.x, pt.y, tipW, tipH,
                overlayHwnd_,
                nullptr,
                GetModuleHandleW(nullptr),
                this
            );
        }

        if (tooltipHwnd_) {
            tooltipRenderTarget_.Reset();
            SetWindowPos(tooltipHwnd_, HWND_TOPMOST, pt.x, pt.y, tipW, tipH, SWP_NOACTIVATE | SWP_SHOWWINDOW);
            InvalidateRect(tooltipHwnd_, nullptr, FALSE);
        }
    }

    /**
     * @if LANG_RU @brief Отрисовывает окно всплывающей подсказки с учётом текущей цветовой темы консоли. @endif
     * @if LANG_EN @brief Renders the popup tooltip window styled according to the active console theme. @endif
     */
    void onTooltipPaint(HWND hwnd) {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);

        if (!d2dFactory_ || !tooltipFont_) {
            EndPaint(hwnd, &ps);
            return;
        }

        RECT rc{};
        GetClientRect(hwnd, &rc);
        UINT32 w = static_cast<UINT32>(std::max<LONG>(1, rc.right - rc.left));
        UINT32 h = static_cast<UINT32>(std::max<LONG>(1, rc.bottom - rc.top));

        if (!tooltipRenderTarget_) {
            if (FAILED(d2dFactory_->CreateHwndRenderTarget(
                D2D1::RenderTargetProperties(),
                D2D1::HwndRenderTargetProperties(hwnd, D2D1::SizeU(w, h)),
                tooltipRenderTarget_.GetAddressOf()))) {
                EndPaint(hwnd, &ps);
                return;
            }
            tooltipRenderTarget_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
        }

        OverlayPalette pal = getPalette(themeMode_);
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
        tooltipRenderTarget_->CreateSolidColorBrush(pal.tooltipBg, brush.GetAddressOf());

        tooltipRenderTarget_->BeginDraw();
        tooltipRenderTarget_->Clear(pal.tooltipBg);

        brush->SetColor(pal.tooltipBorder);
        tooltipRenderTarget_->DrawRectangle(
            D2D1::RectF(0.5f, 0.5f, static_cast<float>(w) - 0.5f, static_cast<float>(h) - 0.5f),
            brush.Get(), 1.0f);

        if (!tooltipText_.empty()) {
            brush->SetColor(pal.text);
            tooltipRenderTarget_->DrawTextW(
                tooltipText_.c_str(), static_cast<UINT32>(tooltipText_.size()),
                tooltipFont_.Get(),
                D2D1::RectF(4.0f, 0.0f, static_cast<float>(w) - 4.0f, static_cast<float>(h)),
                brush.Get());
        }

        if (tooltipRenderTarget_->EndDraw() == D2DERR_RECREATE_TARGET) {
            tooltipRenderTarget_.Reset();
        }
        EndPaint(hwnd, &ps);
    }

    static bool registerOverlayClass() {
        static bool registered = []() {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(WNDCLASSEXW);
            wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
            wc.lpfnWndProc = &D2DConsoleSearch::StaticOverlayWndProc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.lpszClassName = kOverlayClassName;
            return RegisterClassExW(&wc) != 0;
            }();
            return registered;
    }

    static bool registerTooltipClass() {
        static bool registered = []() {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(WNDCLASSEXW);
            wc.style = CS_HREDRAW | CS_VREDRAW;
            wc.lpfnWndProc = &D2DConsoleSearch::StaticTooltipWndProc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.lpszClassName = kTooltipClassName;
            return RegisterClassExW(&wc) != 0;
            }();
            return registered;
    }

    static LRESULT CALLBACK StaticTooltipWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        D2DConsoleSearch* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            self = static_cast<D2DConsoleSearch*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        else {
            self = reinterpret_cast<D2DConsoleSearch*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (self) {
            if (msg == WM_ERASEBKGND) return 1;
            if (msg == WM_PAINT) {
                self->onTooltipPaint(hwnd);
                return 0;
            }
            if (msg == WM_DESTROY) {
                self->tooltipRenderTarget_.Reset();
                self->tooltipHwnd_ = nullptr;
                return 0;
            }
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    static LRESULT CALLBACK StaticOverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        D2DConsoleSearch* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            self = static_cast<D2DConsoleSearch*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        else {
            self = reinterpret_cast<D2DConsoleSearch*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (self) {
            try {
                return self->overlayWndProc(hwnd, msg, wParam, lParam);
            }
            catch (...) {
                return 0;
            }
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    /**
     * @if LANG_RU @brief Отображает стандартное контекстное меню редактирования (Вырезать, Копировать, Вставить, Удалить, Выделить всё) для поля поиска. @endif
     * @if LANG_EN @brief Displays the standard edit context menu (Cut, Copy, Paste, Delete, Select All) for the search input box. @endif
     */
    void showEditContextMenu(HWND hwnd, int screenX, int screenY) {
        HMENU menu = CreatePopupMenu();
        if (!menu) return;

        bool hasSel = (selStart_ != selEnd_);
        bool hasText = !query_.empty();
        bool canPaste = IsClipboardFormatAvailable(CF_UNICODETEXT) != FALSE;

        AppendMenuW(menu, MF_STRING | (hasSel ? MF_ENABLED : MF_GRAYED), kCmdEditCut, L"Вырезать\tCtrl+X");
        AppendMenuW(menu, MF_STRING | (hasSel ? MF_ENABLED : MF_GRAYED), kCmdEditCopy, L"Копировать\tCtrl+C");
        AppendMenuW(menu, MF_STRING | (canPaste ? MF_ENABLED : MF_GRAYED), kCmdEditPaste, L"Вставить\tCtrl+V");
        AppendMenuW(menu, MF_STRING | (hasSel ? MF_ENABLED : MF_GRAYED), kCmdEditDelete, L"Удалить\tDel");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING | (hasText ? MF_ENABLED : MF_GRAYED), kCmdEditSelectAll, L"Выделить всё\tCtrl+A");

        UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenX, screenY, 0, hwnd, nullptr);
        DestroyMenu(menu);

        switch (cmd) {
        case kCmdEditCut:
            copyQueryToClipboard(hwnd);
            deleteSelection();
            executeSearch(true);
            break;
        case kCmdEditCopy:
            copyQueryToClipboard(hwnd);
            break;
        case kCmdEditPaste:
            pasteQueryFromClipboard(hwnd);
            break;
        case kCmdEditDelete:
            deleteSelection();
            executeSearch(true);
            break;
        case kCmdEditSelectAll:
            selStart_ = 0;
            selEnd_ = query_.size();
            caretPos_ = query_.size();
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        default:
            break;
        }
    }

    void handleOverlayKeyDown(HWND hwnd, WPARAM wParam) {
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

        if (wParam == VK_ESCAPE) {
            close();
            return;
        }
        if (wParam == VK_RETURN || wParam == VK_F3) {
            if (shift) findPrevious();
            else findNext();
            return;
        }
        if (ctrl && (wParam == 'F' || wParam == 'A')) {
            selStart_ = 0;
            selEnd_ = query_.size();
            caretPos_ = query_.size();
            InvalidateRect(hwnd, nullptr, FALSE);
            return;
        }
        if ((ctrl && wParam == 'C') || (ctrl && wParam == VK_INSERT)) {
            copyQueryToClipboard(hwnd);
            return;
        }
        if ((ctrl && wParam == 'X') || (shift && wParam == VK_DELETE)) {
            copyQueryToClipboard(hwnd);
            deleteSelection();
            executeSearch(true);
            return;
        }
        if ((ctrl && wParam == 'V') || (shift && wParam == VK_INSERT)) {
            pasteQueryFromClipboard(hwnd);
            return;
        }

        switch (wParam) {
        case VK_BACK:
            if (selStart_ != selEnd_) {
                deleteSelection();
                executeSearch(true);
            }
            else if (caretPos_ > 0) {
                query_.erase(caretPos_ - 1, 1);
                --caretPos_;
                selStart_ = selEnd_ = caretPos_;
                executeSearch(true);
            }
            break;
        case VK_DELETE:
            if (selStart_ != selEnd_) {
                deleteSelection();
                executeSearch(true);
            }
            else if (caretPos_ < query_.size()) {
                query_.erase(caretPos_, 1);
                executeSearch(true);
            }
            break;
        case VK_LEFT:
            if (caretPos_ > 0) --caretPos_;
            if (!shift) selStart_ = selEnd_ = caretPos_;
            else selEnd_ = caretPos_;
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case VK_RIGHT:
            if (caretPos_ < query_.size()) ++caretPos_;
            if (!shift) selStart_ = selEnd_ = caretPos_;
            else selEnd_ = caretPos_;
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case VK_HOME:
            caretPos_ = 0;
            if (!shift) selStart_ = selEnd_ = caretPos_;
            else selEnd_ = caretPos_;
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case VK_END:
            caretPos_ = query_.size();
            if (!shift) selStart_ = selEnd_ = caretPos_;
            else selEnd_ = caretPos_;
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        default:
            break;
        }
    }

    LRESULT overlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT:
            onPaint(hwnd);
            return 0;

        case WM_SETFOCUS:
            CreateCaret(hwnd, nullptr, 1, 18);
            hasCaret_ = true;
            ShowCaret(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;

        case WM_KILLFOCUS:
            if (isSelectingText_) {
                isSelectingText_ = false;
                ReleaseCapture();
            }
            if (hasCaret_) {
                HideCaret(hwnd);
                DestroyCaret();
                hasCaret_ = false;
            }
            return 0;

        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT) {
                POINT pt{};
                GetCursorPos(&pt);
                ScreenToClient(hwnd, &pt);
                HitZone z = hitTestZone(pt.x, pt.y);
                SetCursor(LoadCursorW(nullptr, (z == HitZone::TextBox) ? IDC_IBEAM : IDC_HAND));
                return TRUE;
            }
            break;
        }

        case WM_MOUSEMOVE: {
            int mx = GET_X_LPARAM(lParam);
            int my = GET_Y_LPARAM(lParam);

            if (isSelectingText_) {
                size_t pos = hitTestQueryPosition(mx);
                caretPos_ = pos;
                selEnd_ = pos;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }

            HitZone z = hitTestZone(mx, my);
            if (z != hoveredZone_) {
                hoveredZone_ = z;
                InvalidateRect(hwnd, nullptr, FALSE);

                if (getTooltipText(z, inSelectionOnly_) != nullptr) {
                    if (tooltipHwnd_ && IsWindowVisible(tooltipHwnd_)) {
                        showTooltipForZone(z);
                    }
                    else {
                        SetTimer(hwnd, kTooltipTimerId, kTooltipDelayMs, nullptr);
                    }
                }
                else {
                    hideTooltip();
                }
            }
            TRACKMOUSEEVENT tme{ sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
            return 0;
        }

        case WM_TIMER:
            if (wParam == kTooltipTimerId) {
                KillTimer(hwnd, kTooltipTimerId);
                if (hoveredZone_ != HitZone::None) {
                    showTooltipForZone(hoveredZone_);
                }
                return 0;
            }
            break;

        case WM_MOUSELEAVE:
            if (hoveredZone_ != HitZone::None) {
                hoveredZone_ = HitZone::None;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            hideTooltip();
            return 0;

        case WM_LBUTTONDBLCLK: {
            hideTooltip();
            SetFocus(hwnd);
            int mx = GET_X_LPARAM(lParam);
            int my = GET_Y_LPARAM(lParam);
            if (hitTestZone(mx, my) == HitZone::TextBox) {
                lastDblClickTime_ = GetTickCount();
                lastDblClickPt_ = POINT{ mx, my };
                size_t pos = hitTestQueryPosition(mx);
                selectWordAt(pos);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }

        case WM_LBUTTONDOWN: {
            hideTooltip();
            SetFocus(hwnd);
            int mx = GET_X_LPARAM(lParam);
            int my = GET_Y_LPARAM(lParam);
            HitZone z = hitTestZone(mx, my);
            switch (z) {
            case HitZone::TextBox: {
                DWORD now = GetTickCount();
                int dx = std::abs(mx - lastDblClickPt_.x);
                int dy = std::abs(my - lastDblClickPt_.y);
                if (lastDblClickTime_ != 0 && (now - lastDblClickTime_) <= GetDoubleClickTime() &&
                    dx <= GetSystemMetrics(SM_CXDOUBLECLK) && dy <= GetSystemMetrics(SM_CYDOUBLECLK)) {
                    // Тройной клик — выделить всю строку
                    lastDblClickTime_ = 0;
                    selStart_ = 0;
                    selEnd_ = query_.size();
                    caretPos_ = query_.size();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    break;
                }

                size_t pos = hitTestQueryPosition(mx);
                bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                caretPos_ = pos;
                if (!shift) {
                    selStart_ = pos;
                }
                selEnd_ = pos;
                isSelectingText_ = true;
                SetCapture(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
                break;
            }
            case HitZone::BtnCase:
                matchCase_ = !matchCase_;
                executeSearch(true);
                break;
            case HitZone::BtnWholeWord:
                wholeWord_ = !wholeWord_;
                executeSearch(true);
                break;
            case HitZone::BtnRegex:
                useRegex_ = !useRegex_;
                executeSearch(true);
                break;
            case HitZone::BtnScope:
                if (!inSelectionOnly_) {
                    size_t s0 = 0, s1 = 0;
                    console_.getSelectionRange(s0, s1);
                    if (s1 > s0) {
                        selectionScopeStart_ = s0;
                        selectionScopeEnd_ = s1;
                        inSelectionOnly_ = true;
                    }
                }
                else {
                    inSelectionOnly_ = false;
                }
                executeSearch(true);
                break;
            case HitZone::BtnPrev:
                findPrevious();
                break;
            case HitZone::BtnNext:
                findNext();
                break;
            case HitZone::BtnClose:
                close();
                break;
            default:
                break;
            }
            return 0;
        }

        case WM_LBUTTONUP:
            if (isSelectingText_) {
                isSelectingText_ = false;
                ReleaseCapture();
            }
            return 0;

        case WM_CONTEXTMENU: {
            hideTooltip();
            SetFocus(hwnd);
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            POINT clientPt = pt;
            if (pt.x == -1 && pt.y == -1) {
                D2D1_RECT_F r = getZoneRect(HitZone::TextBox);
                clientPt = POINT{ static_cast<LONG>(r.left + 12.0f), static_cast<LONG>(r.bottom) };
                pt = clientPt;
                ClientToScreen(hwnd, &pt);
            }
            else {
                ScreenToClient(hwnd, &clientPt);
            }
            if (hitTestZone(clientPt.x, clientPt.y) == HitZone::TextBox) {
                showEditContextMenu(hwnd, pt.x, pt.y);
            }
            return 0;
        }

        case WM_KEYDOWN:
            hideTooltip();
            handleOverlayKeyDown(hwnd, wParam);
            return 0;

         case WM_CHAR: {
            wchar_t ch = static_cast<wchar_t>(wParam);
            if (ch >= 32 && ch != 127) {
                insertText(std::wstring_view(&ch, 1));
            }
            return 0;
        }

        case WM_DESTROY:
            hideTooltip();
            discardDeviceResources();
            overlayHwnd_ = nullptr;
            return 0;
        }

        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
};
